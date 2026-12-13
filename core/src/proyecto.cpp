#include "informes/proyecto.hpp"

#include "informes/expr.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;   // conserva el orden de las claves (importa para las columnas)

namespace informes {

namespace {

[[noreturn]] void fallo(const std::string& msg) { throw std::invalid_argument(msg); }

const json& campo(const json& j, const char* clave) { return j.at(clave); }

std::string leer_texto(const json& v, const std::string& donde) {
    if (!v.is_string()) fallo("'" + donde + "' debe ser un texto");
    return v.get<std::string>();
}

double leer_numero(const json& v, const std::string& donde) {
    if (!v.is_number()) fallo("'" + donde + "' debe ser un número");
    double d = v.get<double>();
    if (!std::isfinite(d)) fallo("'" + donde + "' debe ser un número finito");
    return d;
}

int leer_entero(const json& v, const std::string& donde) {
    if (!v.is_number_integer()) fallo("'" + donde + "' debe ser un número entero");
    auto n = v.get<long long>();
    if (n < -1000000 || n > 1000000000) fallo("'" + donde + "' está fuera de rango");
    return static_cast<int>(n);
}

std::vector<std::string> leer_lista_texto(const json& v, const std::string& donde) {
    if (!v.is_array()) fallo("'" + donde + "' debe ser una lista de textos");
    if (v.size() > 256) fallo("'" + donde + "' tiene demasiados elementos");
    std::vector<std::string> out;
    for (const auto& e : v) out.push_back(leer_texto(e, donde));
    return out;
}

void solo_claves(const json& j, const std::set<std::string>& permitidas, const std::string& donde) {
    for (auto it = j.begin(); it != j.end(); ++it)
        if (!permitidas.count(it.key())) fallo("clave desconocida en " + donde + ": '" + it.key() + "'");
}

bool tiene_separador(const std::string& s) { return s.find('/') != std::string::npos || s.find('\\') != std::string::npos; }

fs::path desde_utf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

fs::path leer_fuente(const json& v, const fs::path& base, const std::string& donde) {
    fs::path f = desde_utf8(leer_texto(v, donde));
    return f.is_absolute() ? f : base / f;
}

// Con ruta (./x, bin/x) es relativa al proyecto; sin ruta se busca en el PATH.
std::string leer_programa(const json& v, const fs::path& base, const std::string& donde) {
    std::string p = leer_texto(v, donde);
    if (!tiene_separador(p) || desde_utf8(p).is_absolute()) return p;
    auto u = (base / desde_utf8(p)).u8string();
    return std::string(u.begin(), u.end());
}

// El nombre se usa para carpetas y archivos de resultados.
std::string leer_nombre(const json& v) {
    std::string n = leer_texto(v, "nombre");
    if (n.empty() || n.size() > 64) fallo("'nombre' debe tener entre 1 y 64 caracteres");
    for (char ch : n) {
        bool ok = std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-';
        if (!ok) fallo("'nombre' solo puede tener letras, números, '_' y '-'");
    }
    return n;
}

Variante leer_variante(const std::string& nombre, const json& j, const fs::path& base) {
    const std::string donde = "variantes." + nombre;
    if (!j.is_object()) fallo("'" + donde + "' debe ser un objeto");
    solo_claves(j, {"fuente", "programa", "compilador", "flags", "args", "omite"}, "'" + donde + "'");
    Variante v;
    v.nombre = nombre;
    if (j.contains("fuente")) v.fuente = leer_fuente(j.at("fuente"), base, donde + ".fuente");
    if (j.contains("programa")) v.programa = leer_programa(j.at("programa"), base, donde + ".programa");
    if (j.contains("compilador")) v.compilador = leer_texto(j.at("compilador"), donde + ".compilador");
    if (j.contains("flags")) v.flags = leer_lista_texto(j.at("flags"), donde + ".flags");
    if (j.contains("args")) v.args = leer_lista_texto(j.at("args"), donde + ".args");
    if (j.contains("omite")) v.omite = leer_lista_texto(j.at("omite"), donde + ".omite");
    return v;
}

} // namespace

namespace {

ConfigBarrido leer_experimento(const json& j, const fs::path& base) {
    solo_claves(j, {"nombre", "fuente", "programa", "compilador", "flags", "args", "directorio_trabajo",
                    "parametros", "repeticiones", "calentamiento", "timeout_s", "clave_tiempo", "unidad",
                    "escala", "metricas", "variantes", "referencia"}, "el proyecto");

    ConfigBarrido c;
    if (j.contains("nombre")) c.nombre = leer_nombre(campo(j, "nombre"));
    if (j.contains("fuente")) c.fuente = leer_fuente(campo(j, "fuente"), base, "fuente");
    if (j.contains("programa")) c.programa = leer_programa(campo(j, "programa"), base, "programa");
    if (j.contains("compilador")) c.compilador = leer_texto(campo(j, "compilador"), "compilador");
    if (j.contains("flags")) c.flags = leer_lista_texto(campo(j, "flags"), "flags");
    if (j.contains("args")) c.args = leer_lista_texto(campo(j, "args"), "args");

    if (j.contains("variantes")) {
        const json& vs = campo(j, "variantes");
        if (!vs.is_object()) fallo("'variantes' debe ser un objeto: { \"nombre\": { ... }, ... }");
        if (vs.size() > kMaxVariantes) fallo("demasiadas variantes");
        for (auto it = vs.begin(); it != vs.end(); ++it) c.variantes.push_back(leer_variante(it.key(), it.value(), base));
    }
    if (j.contains("referencia")) c.referencia = leer_texto(campo(j, "referencia"), "referencia");

    c.directorio_trabajo = base;
    if (j.contains("directorio_trabajo")) {
        fs::path d = desde_utf8(leer_texto(campo(j, "directorio_trabajo"), "directorio_trabajo"));
        c.directorio_trabajo = d.is_absolute() ? d : base / d;
    }

    if (j.contains("parametros")) {
        const json& ps = campo(j, "parametros");
        if (!ps.is_object()) fallo("'parametros' debe ser un objeto: { \"n\": [1, 2], ... }");
        for (auto it = ps.begin(); it != ps.end(); ++it) {
            if (!it.value().is_array()) fallo("el parámetro '" + it.key() + "' debe ser una lista de números");
            Parametro p;
            p.nombre = it.key();
            for (const auto& v : it.value()) p.valores.push_back(leer_numero(v, "parametros." + it.key()));
            c.parametros.push_back(std::move(p));
        }
    }

    if (j.contains("repeticiones")) c.repeticiones = leer_entero(campo(j, "repeticiones"), "repeticiones");
    if (j.contains("calentamiento")) c.calentamiento = leer_entero(campo(j, "calentamiento"), "calentamiento");
    if (j.contains("timeout_s")) c.timeout = std::chrono::seconds(leer_entero(campo(j, "timeout_s"), "timeout_s"));
    if (j.contains("clave_tiempo")) c.clave_tiempo = leer_texto(campo(j, "clave_tiempo"), "clave_tiempo");
    if (j.contains("unidad")) {
        auto u = parse_time_unit(leer_texto(campo(j, "unidad"), "unidad"));
        if (!u) fallo("'unidad' debe ser s, ms, us o ns");
        c.unidad = *u;
    }

    if (j.contains("escala")) {
        const json& e = campo(j, "escala");
        if (!e.is_object()) fallo("'escala' debe ser { \"parametro\": \"hilos\", \"base\": 1 }");
        solo_claves(e, {"parametro", "base"}, "'escala'");
        if (!e.contains("parametro")) fallo("'escala' necesita 'parametro'");
        c.param_escala = leer_texto(campo(e, "parametro"), "escala.parametro");
        if (e.contains("base")) c.valor_base = leer_numero(campo(e, "base"), "escala.base");
    }

    if (j.contains("metricas")) {
        const json& ms = campo(j, "metricas");
        if (!ms.is_object()) fallo("'metricas' debe ser un objeto: { \"gflops\": \"2*n^3/t/1e9\" }");
        for (auto it = ms.begin(); it != ms.end(); ++it)
            c.metricas.emplace_back(it.key(), leer_texto(it.value(), "metricas." + it.key()));
    }

    validar(c);   // reglas de negocio: una sola fuente, escala existente, métricas válidas, etc.
    return c;
}

} // namespace

Proyecto proyecto_desde_texto(std::string_view texto, const fs::path& base) {
    if (texto.size() > kMaxTamanoProyecto) throw std::runtime_error("el archivo de proyecto es demasiado grande");

    json j;
    try {
        j = json::parse(texto.begin(), texto.end());
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("JSON mal formado: ") + e.what());
    }
    if (!j.is_object()) fallo("el proyecto debe ser un objeto JSON");

    Proyecto p;
    if (!j.contains("experimentos")) {
        p.experimentos.push_back(leer_experimento(j, base));
        p.nombre = p.experimentos.front().nombre;
        return p;
    }

    p.varios = true;
    p.nombre = j.contains("nombre") ? leer_nombre(j.at("nombre")) : "proyecto";
    const json& lista = j.at("experimentos");
    if (!lista.is_array() || lista.empty()) fallo("'experimentos' debe ser una lista con al menos un experimento");
    if (lista.size() > kMaxExperimentos) fallo("demasiados experimentos");

    json comun = j;
    comun.erase("experimentos");
    comun.erase("nombre");

    std::set<std::string> vistos;
    for (const auto& propio : lista) {
        if (!propio.is_object() || !propio.contains("nombre")) fallo("cada experimento necesita un 'nombre'");
        json unido = comun;
        // Quien elige 'fuente' o 'programa' sustituye lo común, sea cual sea de los dos.
        if (propio.contains("fuente") || propio.contains("programa")) {
            unido.erase("fuente");
            unido.erase("programa");
        }
        for (auto it = propio.begin(); it != propio.end(); ++it) unido[it.key()] = it.value();

        const std::string nombre = leer_nombre(propio.at("nombre"));
        std::string minusculas = nombre;
        for (char& ch : minusculas) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (!vistos.insert(minusculas).second) fallo("experimento repetido: '" + nombre + "'");
        try {
            p.experimentos.push_back(leer_experimento(unido, base));
        } catch (const std::invalid_argument& e) {
            fallo("experimento '" + nombre + "': " + e.what());
        }
    }
    return p;
}

fs::path ruta_resultado(const Proyecto& p, const ConfigBarrido& c, const fs::path& base) {
    fs::path r = base / "resultados";
    if (p.varios) r /= p.nombre;
    return r / (c.nombre + ".csv");
}

Proyecto cargar_proyecto(const fs::path& archivo) {
    std::error_code ec;
    auto tam = fs::file_size(archivo, ec);
    if (ec) throw std::runtime_error("no se pudo leer el archivo de proyecto: " + ec.message());
    if (tam > kMaxTamanoProyecto) throw std::runtime_error("el archivo de proyecto es demasiado grande");

    std::ifstream in(archivo, std::ios::binary);
    if (!in) throw std::runtime_error("no se pudo abrir el archivo de proyecto");
    std::ostringstream buf;
    buf << in.rdbuf();

    fs::path base = fs::absolute(archivo, ec).parent_path();
    return proyecto_desde_texto(buf.str(), base);
}

} // namespace informes
