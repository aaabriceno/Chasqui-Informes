#include "informes/barrido.hpp"

#include "informes/compiler.hpp"
#include "informes/csv.hpp"
#include "informes/expr.hpp"
#include "informes/output_parser.hpp"
#include "informes/process.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <stdexcept>

namespace fs = std::filesystem;

namespace informes {

namespace {

const char* const kReservadas[] = {"t", "t_base", "speedup", "eficiencia", "variante"};

bool es_reservada(const std::string& nombre) {
    for (const char* r : kReservadas)
        if (nombre == r) return true;
    return false;
}

bool casi_igual(double a, double b) {
    return std::fabs(a - b) <= 1e-9 * std::max({1.0, std::fabs(a), std::fabs(b)});
}

std::string utf8(const fs::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

bool contiene(const std::vector<std::string>& v, const std::string& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

const Variante* buscar_variante(const ConfigBarrido& c, const std::string& nombre) {
    for (const auto& v : c.variantes)
        if (v.nombre == nombre) return &v;
    return nullptr;
}

std::vector<Parametro> parametros_de(const ConfigBarrido& c, std::size_t variante) {
    if (c.variantes.empty()) return c.parametros;
    std::vector<Parametro> out;
    for (const auto& p : c.parametros)
        if (!contiene(c.variantes.at(variante).omite, p.nombre)) out.push_back(p);
    return out;
}

// Clave para emparejar un punto con su base: los parámetros que no cambian entre ambos.
// Sin referencia la base es de la misma variante, así que el nombre forma parte de la clave.
std::string clave_grupo(const ConfigBarrido& c, const Fila& f) {
    const Variante* ref = buscar_variante(c, c.referencia);
    std::string k = ref ? std::string() : f.variante + "|";
    for (const auto& p : c.parametros) {
        if (p.nombre == c.param_escala) continue;
        if (ref && contiene(ref->omite, p.nombre)) continue;
        auto it = f.punto.find(p.nombre);
        k += it == f.punto.end() ? std::string("-") : csv_numero(it->second);
        k += '|';
    }
    return k;
}

bool es_base(const ConfigBarrido& c, const Fila& f) {
    if (!c.referencia.empty() && f.variante != c.referencia) return false;
    if (c.param_escala.empty()) return true;
    auto it = f.punto.find(c.param_escala);
    if (it == f.punto.end()) return !c.referencia.empty();   // la referencia no usa ese parámetro
    return casi_igual(it->second, c.valor_base);
}

bool compara(const ConfigBarrido& c) { return !c.param_escala.empty() || !c.referencia.empty(); }

// Lo que imprime el programa no debe pisar columnas propias del CSV:
// parámetros, nombres reservados (t, speedup...) y métricas del usuario tienen prioridad.
bool nombre_ocupado(const ConfigBarrido& c, const std::string& nombre) {
    if (es_reservada(nombre)) return true;
    for (const auto& p : c.parametros)
        if (p.nombre == nombre) return true;
    for (const auto& m : c.metricas)
        if (m.first == nombre) return true;
    return false;
}

std::string recortar(const std::string& s, std::size_t max) {
    return s.size() <= max ? s : s.substr(0, max) + "...";
}

} // namespace

ConfigBarrido config_de_variante(const ConfigBarrido& c, std::size_t variante) {
    ConfigBarrido e = c;
    if (c.variantes.empty()) return e;
    const Variante& v = c.variantes.at(variante);
    if (!v.fuente.empty() || !v.programa.empty()) {
        e.fuente = v.fuente;
        e.programa = v.programa;
    }
    if (!v.compilador.empty()) e.compilador = v.compilador;
    if (v.flags) e.flags = *v.flags;
    if (v.args) e.args = *v.args;
    return e;
}

std::vector<Ejecucion> planificar(const ConfigBarrido& c) {
    std::vector<Ejecucion> out;
    const std::size_t n = std::max<std::size_t>(c.variantes.size(), 1);
    for (std::size_t v = 0; v < n; ++v) {
        for (auto& punto : expandir(parametros_de(c, v))) out.push_back({v, std::move(punto)});
        if (out.size() > kMaxPuntos) throw std::invalid_argument("demasiadas combinaciones");
    }
    return out;
}

void validar(const ConfigBarrido& c) {
    if (c.variantes.size() > kMaxVariantes) throw std::invalid_argument("demasiadas variantes");
    std::set<std::string> nombres_variantes;
    for (const auto& v : c.variantes) {
        if (!nombre_valido(v.nombre)) throw std::invalid_argument("nombre de variante inválido: '" + v.nombre + "'");
        std::string minusculas = v.nombre;   // los binarios se llaman como la variante
        for (char& ch : minusculas) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (!nombres_variantes.insert(minusculas).second)
            throw std::invalid_argument("variante repetida: '" + v.nombre + "'");
        for (const auto& o : v.omite) {
            bool existe = false;
            for (const auto& p : c.parametros) existe = existe || p.nombre == o;
            if (!existe)
                throw std::invalid_argument("la variante '" + v.nombre + "' omite un parámetro que no existe: '" + o + "'");
        }
    }
    const Variante* ref = buscar_variante(c, c.referencia);
    if (!c.referencia.empty() && !ref)
        throw std::invalid_argument("la referencia '" + c.referencia + "' no es una variante");

    for (const auto& p : c.parametros)
        if (es_reservada(p.nombre)) throw std::invalid_argument("'" + p.nombre + "' es un nombre reservado");

    expandir(c.parametros);  // valida nombres, valores y cantidad
    planificar(c);

    for (std::size_t i = 0; i < std::max<std::size_t>(c.variantes.size(), 1); ++i) {
        const ConfigBarrido e = config_de_variante(c, i);
        const std::string donde = c.variantes.empty() ? "" : "variante '" + c.variantes[i].nombre + "': ";
        if (e.fuente.empty() == e.programa.empty())
            throw std::invalid_argument(donde + "indique exactamente una de las opciones: 'fuente' o 'programa'");
        // Las plantillas se prueban con el primer punto: detecta {nombres} desconocidos u omitidos.
        const auto puntos = expandir(parametros_de(c, i));
        for (const auto& a : e.args) {
            try {
                sustituir_plantilla(a, puntos.front());
            } catch (const std::invalid_argument& ex) {
                throw std::invalid_argument(donde + ex.what());
            }
        }
    }
    if (c.repeticiones < 1 || c.repeticiones > 100000)
        throw std::invalid_argument("'repeticiones' debe estar entre 1 y 100000");
    if (c.calentamiento < 0 || c.calentamiento > 100)
        throw std::invalid_argument("'calentamiento' debe estar entre 0 y 100");
    if (c.timeout.count() < 1 || c.timeout.count() > 86400)
        throw std::invalid_argument("'timeout' debe estar entre 1 y 86400 segundos");
    if (!nombre_valido(c.clave_tiempo))
        throw std::invalid_argument("'clave_tiempo' no es un nombre válido");

    if (!c.param_escala.empty()) {
        const Parametro* escala = nullptr;
        for (const auto& p : c.parametros)
            if (p.nombre == c.param_escala) escala = &p;
        if (!escala) throw std::invalid_argument("el parámetro de escala '" + c.param_escala + "' no existe");
        bool hay_base = false;
        for (double v : escala->valores) hay_base = hay_base || casi_igual(v, c.valor_base);
        const bool base_sin_escala = ref && contiene(ref->omite, c.param_escala);
        if (!hay_base && !base_sin_escala)
            throw std::invalid_argument("el valor base no aparece en los valores de '" + c.param_escala + "'");
        for (double v : escala->valores)
            if (v == 0) throw std::invalid_argument("el parámetro de escala no puede valer 0");
    }

    std::set<std::string> usados;
    for (const auto& p : c.parametros) usados.insert(p.nombre);
    for (const auto& [nombre, expr] : c.metricas) {
        if (!nombre_valido(nombre)) throw std::invalid_argument("nombre de métrica inválido: '" + nombre + "'");
        if (es_reservada(nombre))
            throw std::invalid_argument("'" + nombre + "' es un nombre reservado (t, t_base, speedup, eficiencia, variante)");
        if (!usados.insert(nombre).second)
            throw std::invalid_argument("el nombre '" + nombre + "' ya se usa (parámetro o métrica repetida)");
        try {
            Expression::parse(expr);
        } catch (const std::exception& e) {
            throw std::invalid_argument("métrica '" + nombre + "': " + e.what());
        }
    }
}

Fila ejecutar_punto(const ConfigBarrido& c, const fs::path& binario, const Punto& punto) {
    Fila fila;
    fila.punto = punto;

    RunOptions opt;
    opt.argv.push_back(c.fuente.empty() ? c.programa : utf8(binario));
    try {
        for (const auto& a : c.args) opt.argv.push_back(sustituir_plantilla(a, punto));
    } catch (const std::exception& e) {
        fila.error = e.what();
        return fila;
    }
    opt.workdir = c.directorio_trabajo;
    opt.timeout = std::chrono::duration_cast<std::chrono::milliseconds>(c.timeout);

    std::vector<double> t_programa, t_pared;
    std::map<std::string, std::vector<double>> claves;

    const int total = c.calentamiento + c.repeticiones;
    for (int i = 0; i < total; ++i) {
        RunResult r = run_process(opt);
        if (!r.started) { fila.error = r.error; return fila; }
        if (r.timed_out) {
            fila.error = "tiempo agotado (" + std::to_string(c.timeout.count()) + " s)";
            return fila;
        }
        if (r.exit_code != 0) {
            fila.error = "código de salida " + std::to_string(r.exit_code) + ": " + recortar(r.output, 200);
            return fila;
        }
        if (i < c.calentamiento) continue;  // ejecuciones de calentamiento: se descartan

        auto kv = parse_key_values(r.output);
        t_pared.push_back(r.wall_seconds);
        auto it = kv.find(c.clave_tiempo);
        if (it != kv.end() && it->second >= 0) t_programa.push_back(it->second);
        for (const auto& [k, v] : kv)
            if (k != c.clave_tiempo && !nombre_ocupado(c, k)) claves[k].push_back(v);
    }

    fila.tiempo_del_programa = t_programa.size() == t_pared.size();
    fila.tiempo = summarize(fila.tiempo_del_programa ? t_programa : t_pared);
    for (auto& [k, v] : claves) fila.claves[k] = summarize(v);
    return fila;
}

std::vector<std::string> calcular_metricas(const ConfigBarrido& c, std::vector<Fila>& filas) {
    std::vector<std::string> avisos;
    std::set<std::string> avisadas;
    auto avisar = [&](const std::string& clave, const std::string& texto) {
        if (avisadas.insert(clave).second) avisos.push_back(texto);
    };

    // Tiempo base de cada grupo de puntos comparables.
    std::map<std::string, double> base;
    if (compara(c)) {
        for (const auto& f : filas)
            if (f.error.empty() && es_base(c, f)) base[clave_grupo(c, f)] = f.tiempo.median;
    }

    for (auto& f : filas) {
        f.metricas.clear();
        if (!f.error.empty()) continue;

        std::map<std::string, double> vars;
        for (const auto& [k, s] : f.claves) vars[k] = s.median;   // lo del programa
        for (const auto& [k, v] : f.punto) vars[k] = v;           // los parámetros tienen prioridad
        vars["t"] = f.tiempo.median;

        // Sin referencia, una variante que no usa el parámetro de escala no tiene con qué compararse.
        const bool escala_presente = !c.param_escala.empty() && f.punto.count(c.param_escala) > 0;
        if (!c.referencia.empty() || escala_presente) {
            auto it = base.find(clave_grupo(c, f));
            if (it == base.end()) {
                avisar("base:" + clave_grupo(c, f),
                       "no hay un punto base correcto para algún grupo de puntos; su speedup queda vacío");
            } else {
                f.t_base = it->second;
                f.speedup = f.t_base / f.tiempo.median;
                vars["t_base"] = f.t_base;
                vars["speedup"] = f.speedup;
                if (escala_presente) {
                    f.eficiencia = f.speedup / f.punto.at(c.param_escala);
                    vars["eficiencia"] = f.eficiencia;
                }
            }
        }

        for (const auto& [nombre, texto] : c.metricas) {
            double valor = NAN;
            try {
                valor = Expression::parse(texto).evaluate(vars);
                vars[nombre] = valor;
            } catch (const std::exception& e) {
                avisar("metrica:" + nombre, "métrica '" + nombre + "': " + e.what() + " (queda vacía donde falte)");
            }
            f.metricas.emplace_back(nombre, valor);
        }
    }
    return avisos;
}

ResultadoBarrido ejecutar_barrido(const ConfigBarrido& c, const Progreso& progreso,
                                  const std::atomic<bool>* cancelar) {
    validar(c);
    ResultadoBarrido res;

    // Primero se compila todo: si una variante no compila, no se mide nada.
    const std::size_t n_variantes = std::max<std::size_t>(c.variantes.size(), 1);
    std::vector<ConfigBarrido> efectivas;
    std::vector<fs::path> binarios(n_variantes);
    for (std::size_t i = 0; i < n_variantes; ++i) {
        efectivas.push_back(config_de_variante(c, i));
        const ConfigBarrido& e = efectivas.back();
        if (e.fuente.empty()) continue;
        const std::string nombre = c.variantes.empty() ? std::string() : c.variantes[i].nombre;
        CompileOptions co;
        co.source = e.fuente;
        co.compiler = e.compilador;
        co.flags = e.flags;
        if (!nombre.empty()) {   // cada variante tiene su binario: pueden compartir fuente con otros flags
            co.output = e.fuente.parent_path() / "informes_build" / e.fuente.stem();
            co.output += "_" + nombre;
        }
        CompileResult cr = compile(co);
        if (!cr.ok)
            throw std::runtime_error("falló la compilación" + (nombre.empty() ? "" : " de '" + nombre + "'") + ": " +
                                     cr.error + "\n" + cr.log);
        binarios[i] = cr.output;
        res.compilaciones.push_back({nombre, cr.compiler, cr.command, cr.log});
    }

    const auto plan = planificar(c);
    res.filas.reserve(plan.size());
    for (std::size_t i = 0; i < plan.size(); ++i) {
        if (cancelar && cancelar->load()) throw std::runtime_error("cancelado por el usuario");
        const std::size_t v = plan[i].variante;
        Fila fila = ejecutar_punto(efectivas[v], binarios[v], plan[i].punto);
        if (!c.variantes.empty()) fila.variante = c.variantes[v].nombre;
        res.filas.push_back(std::move(fila));
        if (progreso) progreso(i + 1, plan.size(), res.filas.back());
    }
    res.advertencias = calcular_metricas(c, res.filas);
    return res;
}

std::string barrido_a_csv(const ConfigBarrido& c, const ResultadoBarrido& r) {
    const std::string u = time_unit_name(c.unidad);
    std::set<std::string> nombres_claves;
    for (const auto& f : r.filas)
        for (const auto& [k, s] : f.claves) nombres_claves.insert(k);

    std::vector<std::string> cabecera;
    if (!c.variantes.empty()) cabecera.push_back("variante");
    for (const auto& p : c.parametros) cabecera.push_back(p.nombre);
    for (const char* col : {"t_mediana", "t_media", "t_desv", "t_min", "t_max"}) cabecera.push_back(std::string(col) + "_" + u);
    cabecera.push_back("fuente_tiempo");
    for (const auto& k : nombres_claves) cabecera.push_back(k);
    if (compara(c)) cabecera.push_back("speedup");
    if (!c.param_escala.empty()) cabecera.push_back("eficiencia");
    for (const auto& m : c.metricas) cabecera.push_back(m.first);
    cabecera.push_back("error");

    CsvWriter csv(cabecera);
    for (const auto& f : r.filas) {
        const bool ok = f.error.empty();
        std::vector<std::string> fila;
        if (!c.variantes.empty()) fila.push_back(f.variante);
        for (const auto& p : c.parametros) {
            auto it = f.punto.find(p.nombre);
            fila.push_back(it == f.punto.end() ? "" : csv_numero(it->second));
        }
        for (double s : {f.tiempo.median, f.tiempo.mean, f.tiempo.stddev, f.tiempo.min, f.tiempo.max})
            fila.push_back(ok ? csv_numero(seconds_to_unit(s, c.unidad)) : "");
        fila.push_back(ok ? (f.tiempo_del_programa ? "programa" : "pared") : "");
        for (const auto& k : nombres_claves) {
            auto it = f.claves.find(k);
            fila.push_back(ok && it != f.claves.end() ? csv_numero(it->second.median) : "");
        }
        if (compara(c)) fila.push_back(ok ? csv_numero(f.speedup) : "");
        if (!c.param_escala.empty()) fila.push_back(ok ? csv_numero(f.eficiencia) : "");
        for (std::size_t i = 0; i < c.metricas.size(); ++i)
            fila.push_back(ok && i < f.metricas.size() ? csv_numero(f.metricas[i].second) : "");
        fila.push_back(f.error);
        csv.agregar_fila(fila);
    }
    return csv.str();
}

} // namespace informes
