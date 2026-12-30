#include "chasqui/informe.hpp"

#include "chasqui/compiler.hpp"
#include "chasqui/csv.hpp"
#include "chasqui/latex.hpp"
#include "chasqui/logos.hpp"
#include "chasqui/process.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <ctime>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

namespace chasqui {

namespace {

constexpr std::uintmax_t kMaxTexto = 1u << 20;        // 1 MiB por archivo de texto
constexpr std::uintmax_t kMaxImagen = 20u << 20;      // 20 MiB
constexpr std::size_t kMaxBloques = 500;

[[noreturn]] void fallo(const std::string& msg) { throw std::invalid_argument(msg); }

std::string utf8(const fs::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

fs::path desde_utf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

// --- lectura de JSON ----------------------------------------------------------------------

void solo_claves(const json& j, const std::set<std::string>& permitidas, const std::string& donde) {
    if (!j.is_object()) fallo("'" + donde + "' debe ser un objeto");
    for (auto it = j.begin(); it != j.end(); ++it)
        if (!permitidas.count(it.key())) fallo("clave desconocida en " + donde + ": '" + it.key() + "'");
}

std::string como_texto(const json& v, const std::string& donde) {
    if (!v.is_string()) fallo("'" + donde + "' debe ser un texto");
    return v.get<std::string>();
}

std::string texto_de(const json& j, const char* clave, const std::string& por_defecto = "") {
    return j.contains(clave) ? como_texto(j.at(clave), clave) : por_defecto;
}

std::string requerido(const json& j, const char* clave, const std::string& donde) {
    if (!j.contains(clave)) fallo(donde + " necesita '" + clave + "'");
    return como_texto(j.at(clave), donde + "." + clave);
}

const json& lista_de(const json& j, const char* clave, const char* donde) {
    if (!j.contains(clave) || !j.at(clave).is_array()) fallo(std::string(donde) + " necesita la lista '" + clave + "'");
    return j.at(clave);
}

bool logico(const json& j, const char* clave) {
    if (!j.contains(clave)) return false;
    if (!j.at(clave).is_boolean()) fallo(std::string("'") + clave + "' debe ser true o false");
    return j.at(clave).get<bool>();
}

// --- archivos -----------------------------------------------------------------------------

std::string leer_archivo(const fs::path& p, std::uintmax_t max) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) throw std::runtime_error("no existe el archivo: " + utf8(p));
    if (fs::file_size(p, ec) > max || ec) throw std::runtime_error("archivo demasiado grande: " + utf8(p));
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("no se pudo abrir: " + utf8(p));
    std::ostringstream buf;
    buf << in.rdbuf();
    return buf.str();
}

json leer_json(const fs::path& p) {
    const std::string texto = leer_archivo(p, kMaxTexto);
    try {
        return json::parse(texto);
    } catch (const json::exception& e) {
        throw std::runtime_error("JSON mal formado en " + utf8(p.filename()) + ": " + e.what());
    }
}

// --- números ------------------------------------------------------------------------------

std::optional<double> a_numero(const std::string& s) {
    double d = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), d);
    if (s.empty() || ec != std::errc() || p != s.data() + s.size() || !std::isfinite(d)) return std::nullopt;
    return d;
}

// Enteros tal cual; el resto con 4 cifras significativas.
std::string formato_numero(double d) {
    char buf[64];
    std::to_chars_result r{};
    if (d == std::floor(d) && std::fabs(d) < 1e15) {
        r = std::to_chars(buf, buf + sizeof buf, d, std::chars_format::fixed, 0);
    } else if (std::fabs(d) < 1e-4 || std::fabs(d) >= 1e15) {
        r = std::to_chars(buf, buf + sizeof buf, d, std::chars_format::scientific, 3);
    } else {
        const int magnitud = static_cast<int>(std::floor(std::log10(std::fabs(d))));
        r = std::to_chars(buf, buf + sizeof buf, d, std::chars_format::fixed, std::max(0, 3 - magnitud));
    }
    return std::string(buf, r.ptr);
}

std::string celda_latex(const std::string& s) {
    auto n = a_numero(s);
    return n ? formato_numero(*n) : texto_latex(s);
}

// --- generación ---------------------------------------------------------------------------

class Generador {
public:
    Generador(fs::path base, fs::path salida, const OpcionesInforme& op, std::vector<std::string>& avisos)
        : base_(std::move(base)), salida_(std::move(salida)), op_(op), avisos_(avisos) {}

    // Ruta dentro de la carpeta del informe: un informe ajeno no puede leer otros archivos.
    fs::path dentro(const std::string& relativa) const {
        std::error_code ec;
        const fs::path raiz = fs::weakly_canonical(base_, ec);
        const fs::path p = fs::weakly_canonical(raiz / desde_utf8(relativa), ec);
        const fs::path rel = p.lexically_relative(raiz);
        if (rel.empty() || *rel.begin() == "..")
            fallo("el archivo '" + relativa + "' está fuera de la carpeta del informe");
        return p;
    }

    std::string copiar_imagen(const fs::path& origen) {
        std::string ext = utf8(origen.extension());
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".pdf")
            fallo("imagen no soportada (use png, jpg o pdf): " + utf8(origen.filename()));
        std::error_code ec;
        if (!fs::is_regular_file(origen, ec)) throw std::runtime_error("no existe la imagen: " + utf8(origen));
        if (fs::file_size(origen, ec) > kMaxImagen) throw std::runtime_error("imagen demasiado grande");
        const std::string nombre = "img" + std::to_string(++imagenes_) + ext;
        fs::copy_file(origen, salida_ / nombre, fs::copy_options::overwrite_existing, ec);
        if (ec) throw std::runtime_error("no se pudo copiar la imagen: " + ec.message());
        return nombre;
    }

    std::string verbatim(const std::string& contenido, const std::string& titulo, bool numeros) {
        const std::string nombre = "cod" + std::to_string(++textos_) + ".txt";
        std::ofstream out(salida_ / nombre, std::ios::binary);
        out << contenido;
        if (!out) throw std::runtime_error("no se pudo escribir " + nombre);
        std::string s;
        if (!titulo.empty()) s += "\\noindent\\textbf{" + texto_latex(titulo) + "}\n";
        s += "\\VerbatimInput[fontsize=\\footnotesize,frame=single,breaklines,breakanywhere,tabsize=4";
        if (numeros) s += ",numbers=left";
        return s + "]{" + nombre + "}\n\n";
    }

    // Párrafos separados por línea en blanco; las líneas "- " forman una lista.
    static std::string parrafos(const std::string& texto) {
        std::istringstream in(texto);
        std::string linea, s;
        bool en_lista = false;
        auto cerrar = [&] {
            if (en_lista) s += "\\end{itemize}\n";
            en_lista = false;
        };
        while (std::getline(in, linea)) {
            if (!linea.empty() && linea.back() == '\r') linea.pop_back();
            if (linea.rfind("- ", 0) == 0) {
                if (!en_lista) s += "\\begin{itemize}\n";
                en_lista = true;
                s += "\\item{} " + texto_latex(linea.substr(2)) + "\n";
            } else {
                cerrar();
                s += texto_latex(linea) + "\n";
            }
        }
        cerrar();
        return s + "\n";
    }

    static std::string tabla(const std::string& titulo, const std::vector<std::string>& cabecera,
                             const std::vector<std::vector<std::string>>& filas) {
        if (cabecera.empty() || cabecera.size() > 20) fallo("una tabla necesita entre 1 y 20 columnas");
        const std::string formato(cabecera.size(), 'r');

        std::string cab;
        for (std::size_t i = 0; i < cabecera.size(); ++i)
            cab += (i ? " & " : "{}") + std::string("\\textbf{") + texto_latex(cabecera[i]) + "}";
        std::string cuerpo;
        for (const auto& f : filas) {
            for (std::size_t i = 0; i < f.size(); ++i) cuerpo += (i ? " & " : "{}") + celda_latex(f[i]);
            cuerpo += " \\\\\n";
        }
        const std::string cap = titulo.empty() ? "" : "\\caption{" + texto_latex(titulo) + "}";

        if (filas.size() > 35) {   // puede ocupar varias páginas
            return "\\begin{longtable}{" + formato + "}\n" + (cap.empty() ? "" : cap + "\\\\\n") +
                   "\\toprule\n" + cab + " \\\\\n\\midrule\n\\endhead\n" + cuerpo + "\\bottomrule\n\\end{longtable}\n\n";
        }
        std::string tab = "\\begin{tabular}{" + formato + "}\n\\toprule\n" + cab + " \\\\\n\\midrule\n" + cuerpo +
                          "\\bottomrule\n\\end{tabular}";
        if (cabecera.size() > 6) tab = "\\resizebox{\\linewidth}{!}{%\n" + tab + "}";
        return "\\begin{table}[H]\n\\centering\n" + cap + "\n" + tab + "\n\\end{table}\n\n";
    }

    const TablaCsv& csv(const std::string& archivo) {
        auto it = csvs_.find(archivo);
        if (it == csvs_.end()) it = csvs_.emplace(archivo, leer_csv(leer_archivo(dentro(archivo), kMaxTexto * 8))).first;
        return it->second;
    }

    static std::size_t columna(const TablaCsv& t, const std::string& nombre, const std::string& archivo) {
        for (std::size_t i = 0; i < t.cabecera.size(); ++i)
            if (t.cabecera[i] == nombre) return i;
        fallo("la columna '" + nombre + "' no existe en " + archivo);
    }

    // "donde": {"variante": "filas", "hilos": 4}
    static bool cumple(const TablaCsv& t, const std::vector<std::string>& fila, const json& j,
                       const std::string& archivo) {
        if (!j.contains("donde")) return true;
        const json& d = j.at("donde");
        if (!d.is_object()) fallo("'donde' debe ser un objeto: { \"columna\": valor }");
        for (auto it = d.begin(); it != d.end(); ++it) {
            const std::string& celda = fila[columna(t, it.key(), archivo)];
            if (it.value().is_number()) {
                auto n = a_numero(celda);
                if (!n || *n != it.value().get<double>()) return false;
            } else if (celda != como_texto(it.value(), "donde." + it.key())) {
                return false;
            }
        }
        return true;
    }

    void avisar_fallidos(const TablaCsv& t, const std::string& archivo) {
        for (std::size_t i = 0; i < t.cabecera.size(); ++i) {
            if (t.cabecera[i] != "error") continue;
            std::size_t n = 0;
            for (const auto& f : t.filas) n += f[i].empty() ? 0 : 1;
            if (n && avisados_.insert(archivo).second)
                avisos_.push_back(archivo + ": " + std::to_string(n) + " medición(es) fallida(s); salen vacías");
        }
    }

    std::string tabla_csv(const json& b) {
        solo_claves(b, {"tipo", "archivo", "titulo", "columnas", "clave", "donde"}, "tabla_csv");
        const std::string archivo = requerido(b, "archivo", "tabla_csv");
        const TablaCsv& t = csv(archivo);
        avisar_fallidos(t, archivo);

        std::vector<const std::vector<std::string>*> filas;
        for (const auto& f : t.filas)
            if (cumple(t, f, b, archivo)) filas.push_back(&f);
        if (filas.empty()) fallo("tabla_csv: ninguna fila de " + archivo + " cumple el filtro");

        std::vector<json> columnas;
        if (b.contains("columnas")) {
            for (const auto& c : lista_de(b, "columnas", "tabla_csv")) {
                solo_claves(c, {"de", "titulo", "donde"}, "columnas");
                columnas.push_back(c);
            }
        } else {
            for (const auto& n : t.cabecera) columnas.push_back(json{{"de", n}});
        }

        std::vector<std::string> cabecera;
        for (const auto& c : columnas) cabecera.push_back(texto_de(c, "titulo", requerido(c, "de", "columnas")));

        std::vector<std::vector<std::string>> salida;
        const std::string clave = texto_de(b, "clave");
        if (clave.empty()) {
            for (const auto* f : filas) {
                std::vector<std::string> linea;
                for (const auto& c : columnas)
                    linea.push_back(cumple(t, *f, c, archivo) ? (*f)[columna(t, c.at("de"), archivo)] : "");
                salida.push_back(std::move(linea));
            }
        } else {
            // Una fila por valor de la clave; cada columna elige su medición con "donde".
            const std::size_t k = columna(t, clave, archivo);
            std::vector<std::string> valores;
            for (const auto* f : filas)
                if (std::find(valores.begin(), valores.end(), (*f)[k]) == valores.end()) valores.push_back((*f)[k]);
            for (const auto& v : valores) {
                std::vector<std::string> linea;
                for (const auto& c : columnas) {
                    const std::size_t de = columna(t, c.at("de"), archivo);
                    std::optional<std::string> hallado;
                    for (const auto* f : filas) {
                        if ((*f)[k] != v || !cumple(t, *f, c, archivo)) continue;
                        if (hallado && *hallado != (*f)[de])
                            fallo("tabla_csv: la columna '" + t.cabecera[de] + "' es ambigua para " + clave + "=" + v +
                                  "; añada 'donde'");
                        hallado = (*f)[de];
                    }
                    linea.push_back(hallado.value_or(""));
                }
                salida.push_back(std::move(linea));
            }
        }
        return tabla(texto_de(b, "titulo"), cabecera, salida);
    }

    std::string grafica(const json& b) {
        solo_claves(b, {"tipo", "archivo", "titulo", "x", "y", "series", "donde", "ejex", "ejey", "logx", "logy"},
                    "grafica");
        const std::string archivo = requerido(b, "archivo", "grafica");
        const std::string nx = requerido(b, "x", "grafica"), ny = requerido(b, "y", "grafica");
        const std::string ns = texto_de(b, "series");
        const TablaCsv& t = csv(archivo);
        avisar_fallidos(t, archivo);
        const std::size_t ix = columna(t, nx, archivo), iy = columna(t, ny, archivo);
        const bool hay_series = !ns.empty();
        const std::size_t is = hay_series ? columna(t, ns, archivo) : 0;

        std::vector<std::pair<std::string, std::vector<std::pair<double, double>>>> series;
        std::size_t omitidos = 0;
        for (const auto& f : t.filas) {
            if (!cumple(t, f, b, archivo)) continue;
            auto x = a_numero(f[ix]), y = a_numero(f[iy]);
            if (!x || !y) { ++omitidos; continue; }
            // "n = 1024" se entiende; en la columna "variante" basta el nombre.
            const std::string etiqueta = !hay_series ? "" : ns == "variante" ? f[is] : ns + " = " + f[is];
            auto it = std::find_if(series.begin(), series.end(), [&](const auto& s) { return s.first == etiqueta; });
            if (it == series.end()) it = series.insert(series.end(), {etiqueta, {}});
            for (const auto& p : it->second)
                if (p.first == *x) fallo("grafica: hay varios puntos con " + nx + "=" + f[ix] + "; use 'series' o 'donde'");
            it->second.emplace_back(*x, *y);
        }
        if (series.empty()) fallo("grafica: no hay datos numéricos para " + nx + " / " + ny + " en " + archivo);
        if (series.size() > 8) fallo("grafica: demasiadas series (máximo 8); use 'donde' para filtrar");
        if (omitidos) avisos_.push_back(archivo + ": " + std::to_string(omitidos) + " punto(s) sin valor no se dibujan");

        const bool logx = logico(b, "logx"), logy = logico(b, "logy");
        std::string s = "\\begin{figure}[H]\n\\centering\n\\begin{tikzpicture}\n\\begin{axis}[width=0.85\\linewidth,"
                        "height=7cm,grid=major,legend style={at={(0.5,1.03)},anchor=south},legend columns=4,cycle list name=color list,\n  xlabel={" +
                        texto_latex(texto_de(b, "ejex", nx)) + "},ylabel={" + texto_latex(texto_de(b, "ejey", ny)) + "}";
        if (logx) s += ",xmode=log";
        if (logy) s += ",ymode=log";
        s += "]\n";
        for (auto& [etiqueta, puntos] : series) {
            std::sort(puntos.begin(), puntos.end());
            s += "\\addplot+[mark=*,thick] coordinates {";
            for (const auto& [x, y] : puntos) {
                if ((logx && x <= 0) || (logy && y <= 0)) fallo("grafica: la escala logarítmica exige valores positivos");
                s += "(" + csv_numero(x) + "," + csv_numero(y) + ")";
            }
            s += "};\n";
            if (hay_series) s += "\\addlegendentry{" + texto_latex(etiqueta) + "}\n";
        }
        s += "\\end{axis}\n\\end{tikzpicture}\n";
        const std::string titulo = texto_de(b, "titulo");
        if (!titulo.empty()) s += "\\caption{" + texto_latex(titulo) + "}\n";
        return s + "\\end{figure}\n\n";
    }

    std::string hardware() const {
        const HardwareInfo& h = op_.hardware;
        std::vector<std::vector<std::string>> filas{{"Sistema operativo", h.os},
                                                    {"Procesador", h.cpu_model},
                                                    {"Procesadores lógicos", std::to_string(h.logical_cores)}};
        if (h.physical_cores) filas.insert(filas.end() - 1, {"Núcleos físicos", std::to_string(h.physical_cores)});
        for (const auto& c : h.caches)
            filas.push_back({"Caché L" + std::to_string(c.nivel) + (c.nivel == 1 ? " (" + c.tipo + ")" : ""),
                             describir_cache(c)});
        char ram[32];
        auto r = std::to_chars(ram, ram + sizeof ram, static_cast<double>(h.ram_bytes) / (1024.0 * 1024 * 1024),
                               std::chars_format::fixed, 1);
        filas.push_back({"Memoria RAM", std::string(ram, r.ptr) + " GiB"});
        for (const auto& g : h.gpus) filas.push_back({"GPU", g});
        std::string s = "\\begin{center}\n\\begin{tabular}{lp{0.65\\linewidth}}\n\\toprule\n";
        for (const auto& f : filas) s += "{}" + texto_latex(f[0]) + " & " + texto_latex(f[1]) + " \\\\\n";
        return s + "\\bottomrule\n\\end{tabular}\n\\end{center}\n\n";
    }

    std::string bloque(const json& b) {
        if (++bloques_ > kMaxBloques) fallo("demasiados bloques");
        if (b.is_string()) return parrafos(b.get<std::string>());
        if (!b.is_object()) fallo("cada bloque debe ser un texto o un objeto con 'tipo'");
        const std::string tipo = requerido(b, "tipo", "bloque");

        if (tipo == "texto") {
            solo_claves(b, {"tipo", "texto", "archivo"}, tipo);
            if (b.contains("archivo"))
                return parrafos(leer_archivo(dentro(requerido(b, "archivo", tipo)), kMaxTexto));
            return parrafos(requerido(b, "texto", tipo));
        }
        if (tipo == "subtitulo") {
            solo_claves(b, {"tipo", "texto"}, tipo);
            return "\\subsection{" + texto_latex(requerido(b, "texto", tipo)) + "}\n";
        }
        if (tipo == "preguntas") {
            solo_claves(b, {"tipo", "lista"}, tipo);
            std::string s = "\\begin{enumerate}\n";
            for (const auto& q : lista_de(b, "lista", "preguntas")) {
                solo_claves(q, {"pregunta", "respuesta"}, "preguntas");
                const std::string r = texto_de(q, "respuesta");
                if (r.empty()) avisos_.push_back("pregunta sin responder: " + requerido(q, "pregunta", tipo));
                s += "\\item{} \\textbf{" + texto_latex(requerido(q, "pregunta", tipo)) + "}\\par\n" + parrafos(r);
            }
            return s + "\\end{enumerate}\n\n";
        }
        if (tipo == "codigo" || tipo == "salida") {
            solo_claves(b, {"tipo", "archivo", "texto", "titulo"}, tipo);
            const bool codigo = tipo == "codigo";
            const std::string contenido = b.contains("archivo") || codigo
                                              ? leer_archivo(dentro(requerido(b, "archivo", tipo)), kMaxTexto)
                                              : requerido(b, "texto", tipo);
            const std::string titulo = texto_de(b, "titulo", codigo ? requerido(b, "archivo", tipo) : "");
            return verbatim(contenido, titulo, codigo);
        }
        if (tipo == "hardware") {
            solo_claves(b, {"tipo"}, tipo);
            return hardware();
        }
        if (tipo == "tabla") {
            solo_claves(b, {"tipo", "titulo", "columnas", "filas"}, tipo);
            std::vector<std::string> cabecera;
            for (const auto& c : lista_de(b, "columnas", "tabla")) cabecera.push_back(como_texto(c, "columnas"));
            std::vector<std::vector<std::string>> filas;
            for (const auto& f : lista_de(b, "filas", "tabla")) {
                if (!f.is_array() || f.size() != cabecera.size()) fallo("tabla: cada fila debe tener una celda por columna");
                std::vector<std::string> linea;
                for (const auto& v : f)
                    linea.push_back(v.is_number() ? csv_numero(v.get<double>()) : como_texto(v, "filas"));
                filas.push_back(std::move(linea));
            }
            return tabla(texto_de(b, "titulo"), cabecera, filas);
        }
        if (tipo == "tabla_csv") return tabla_csv(b);
        if (tipo == "grafica") return grafica(b);
        if (tipo == "imagen") {
            solo_claves(b, {"tipo", "archivo", "titulo", "ancho"}, tipo);
            double ancho = 0.8;
            if (b.contains("ancho")) {
                if (!b.at("ancho").is_number()) fallo("'ancho' debe ser un número entre 0.1 y 1");
                ancho = b.at("ancho").get<double>();
                if (!(ancho >= 0.1 && ancho <= 1)) fallo("'ancho' debe ser un número entre 0.1 y 1");
            }
            const std::string nombre = copiar_imagen(dentro(requerido(b, "archivo", tipo)));
            std::string s = "\\begin{figure}[H]\n\\centering\n\\includegraphics[width=" + csv_numero(ancho) +
                            "\\linewidth,height=0.8\\textheight,keepaspectratio]{" + nombre + "}\n";
            const std::string titulo = texto_de(b, "titulo");
            if (!titulo.empty()) s += "\\caption{" + texto_latex(titulo) + "}\n";
            return s + "\\end{figure}\n\n";
        }
        fallo("tipo de bloque desconocido: '" + tipo + "'");
    }

    std::string portada(const json& p) {
        solo_claves(p, {"universidad", "curso", "laboratorio", "titulo", "integrantes", "docente", "semestre",
                        "fecha", "logo"}, "portada");
        // La portada son grupos (encabezado, título, personas, fecha) separados por \vfill:
        // el espacio libre se reparte por igual y no queda un hueco grande en un solo sitio.
        auto linea = [&](const std::string& texto, const std::string& estilo, const std::string& espacio) {
            return texto.empty() ? std::string()
                                 : "{" + estilo + " " + texto_latex(texto) + "\\par}\\vspace{" + espacio + "}\n";
        };
        std::vector<std::string> grupos;

        // Lo que elige el usuario al generar tiene prioridad sobre "portada.logo".
        const std::string pedido = op_.logo.empty() ? texto_de(p, "logo") : utf8(op_.logo);
        std::string universidad = texto_de(p, "universidad");
        fs::path logo;
        if (pedido.rfind("uni:", 0) == 0) {   // logo del catálogo
            const std::string sigla = pedido.substr(4);
            const fs::path carpeta = op_.carpeta_logos.empty() ? carpeta_logos_por_defecto() : op_.carpeta_logos;
            bool descargado = false;
            logo = obtener_logo(sigla, carpeta, &descargado);
            if (descargado) avisos_.push_back("logo de " + sigla + " descargado en " + utf8(logo));
            if (universidad.empty())
                for (const auto* u : buscar_universidades(""))
                    if (utf8(logo.stem()) == u->sigla) universidad = u->nombre;
        } else if (!pedido.empty()) {
            logo = op_.logo.empty() ? dentro(pedido) : op_.logo;
        }
        std::string encabezado = linea(universidad, "\\Large\\bfseries", "0.3cm") +
                                 linea(texto_de(p, "curso"), "\\Large\\scshape", "0.3cm");
        if (!logo.empty())
            encabezado += "\\vspace{0.6cm}\n\\includegraphics[width=0.45\\linewidth,height=4.5cm,keepaspectratio]{" +
                          copiar_imagen(logo) + "}\\par\n";
        grupos.push_back(encabezado);

        grupos.push_back(linea(texto_de(p, "laboratorio"), "\\LARGE\\bfseries", "0.5cm") +
                         linea(texto_de(p, "titulo"), "\\Large", "0cm"));

        std::string personas;
        if (p.contains("integrantes")) {
            const json& is = lista_de(p, "integrantes", "portada");
            if (is.size() > 20) fallo("demasiados integrantes");
            if (!is.empty()) personas += "{\\large\\bfseries Integrantes\\par}\\vspace{0.3cm}\n";
            for (const auto& i : is) personas += linea(como_texto(i, "integrantes"), "\\large", "0.1cm");
        }
        const std::string docente = texto_de(p, "docente");
        if (!docente.empty())
            personas += "\\vspace{0.8cm}\n{\\large\\bfseries Docente\\par}\\vspace{0.3cm}\n" +
                        linea(docente, "\\large", "0cm");
        grupos.push_back(personas);

        const std::string semestre = texto_de(p, "semestre");
        std::string fecha = texto_de(p, "fecha", "auto");
        if (fecha == "auto") fecha = op_.fecha.empty() ? fecha_de_hoy() : op_.fecha;
        grupos.push_back(linea(semestre.empty() ? "" : "Semestre " + semestre, "\\large", "0.2cm") +
                         linea(fecha, "\\large", "0cm"));

        std::string s = "\\begin{titlepage}\n\\centering\n";
        bool primero = true;
        for (const auto& g : grupos) {
            if (g.empty()) continue;
            if (!primero) s += "\\vfill\n";
            s += g;
            primero = false;
        }
        return s + "\\end{titlepage}\n\n";
    }

private:
    fs::path base_, salida_;
    const OpcionesInforme& op_;
    std::vector<std::string>& avisos_;
    std::map<std::string, TablaCsv> csvs_;
    std::set<std::string> avisados_;
    std::size_t bloques_ = 0;
    int imagenes_ = 0, textos_ = 0;
};

const char* const kPreambulo = R"(\documentclass[11pt,a4paper]{article}
\usepackage{fontspec}
\usepackage[spanish,es-noshorthands,es-nodecimaldot,es-tabla]{babel}
\usepackage[margin=2.5cm]{geometry}
\usepackage{amssymb,graphicx,booktabs,longtable,float,caption}
\usepackage{fvextra}
\usepackage{pgfplots}
\pgfplotsset{compat=1.16}
\setlength{\parskip}{0.5em}
\setlength{\parindent}{0pt}
\emergencystretch=3em
\begin{document}
)";

std::vector<json> leer_secciones(const json& j) {
    std::vector<json> out;
    std::set<std::string> ids;
    for (const auto& s : lista_de(j, "secciones", "informe")) {
        solo_claves(s, {"id", "titulo", "bloques"}, "secciones");
        const std::string id = requerido(s, "id", "sección");
        requerido(s, "titulo", "sección");
        if (!ids.insert(id).second) fallo("sección repetida: '" + id + "'");
        out.push_back(s);
    }
    return out;
}

} // namespace

std::string texto_latex(std::string_view texto) {
    std::string limpio;
    limpio.reserve(texto.size());
    for (char c : texto)
        if (static_cast<unsigned char>(c) >= 0x20 || c == '\n' || c == '\t') limpio += c;

    std::string s = latex_escape(limpio);
    // Símbolos frecuentes en informes que la fuente de texto no trae.
    static const std::pair<const char*, const char*> kSimbolos[] = {
        {"π", "$\\pi$"},        {"Σ", "$\\Sigma$"},      {"Δ", "$\\Delta$"},     {"λ", "$\\lambda$"},
        {"≈", "$\\approx$"},    {"≤", "$\\leq$"},        {"≥", "$\\geq$"},       {"≠", "$\\neq$"},
        {"→", "$\\rightarrow$"},{"←", "$\\leftarrow$"},  {"−", "$-$"},           {"…", "\\dots{}"},
        {"₀", "$_0$"},          {"₁", "$_1$"},           {"₂", "$_2$"},          {"ₚ", "$_p$"},           {"×", "$\\times$"},
    };
    for (const auto& [de, a] : kSimbolos) {
        const std::size_t n = std::char_traits<char>::length(de);
        for (std::size_t i = s.find(de); i != std::string::npos; i = s.find(de, i)) {
            s.replace(i, n, a);
            i += std::char_traits<char>::length(a);
        }
    }
    return s;
}

std::string bloques_de_resultados(const ConfigBarrido& c, const std::string& csv) {
    const std::string u = time_unit_name(c.unidad);
    const std::string tiempo = "t_mediana_" + u;
    json bloques = json::array();
    bloques.push_back({{"tipo", "subtitulo"}, {"texto", c.nombre}});

    json columnas = json::array();
    if (!c.variantes.empty()) columnas.push_back({{"de", "variante"}, {"titulo", "Variante"}});
    for (const auto& p : c.parametros) columnas.push_back({{"de", p.nombre}});
    columnas.push_back({{"de", tiempo}, {"titulo", "Tiempo (" + u + ")"}});
    if (!c.param_escala.empty() || !c.referencia.empty()) columnas.push_back({{"de", "speedup"}, {"titulo", "Speedup"}});
    if (!c.param_escala.empty()) columnas.push_back({{"de", "eficiencia"}, {"titulo", "Eficiencia"}});
    for (const auto& m : c.metricas) columnas.push_back({{"de", m.first}});
    bloques.push_back({{"tipo", "tabla_csv"}, {"archivo", csv}, {"titulo", "Resultados de " + c.nombre},
                       {"columnas", columnas}});

    // Gráfica: el eje X es el parámetro de escala (o el primero); una línea por variante o
    // por el otro parámetro. Con más dimensiones no hay una gráfica obvia: solo la tabla.
    if (c.parametros.empty()) return bloques.dump();
    std::string x = c.param_escala.empty() ? c.parametros.front().nombre : c.param_escala;
    std::vector<std::string> otros;
    for (const auto& p : c.parametros)
        if (p.nombre != x && p.valores.size() > 1) otros.push_back(p.nombre);
    const std::size_t dimensiones = otros.size() + (c.variantes.empty() ? 0 : 1);
    if (dimensiones > 1) return bloques.dump();

    std::size_t puntos = 0;
    for (const auto& p : c.parametros)
        if (p.nombre == x) puntos = p.valores.size();
    if (puntos < 2) return bloques.dump();

    auto grafica = [&](const std::string& y, const std::string& ejey) {
        json g{{"tipo", "grafica"}, {"archivo", csv}, {"x", x}, {"y", y}, {"ejey", ejey},
               {"titulo", ejey + " en función de " + x}};
        if (!c.variantes.empty()) g["series"] = "variante";
        else if (!otros.empty()) g["series"] = otros.front();
        bloques.push_back(g);
    };
    grafica(tiempo, "Tiempo (" + u + ")");
    // Con variantes, las que no usan el parámetro no tienen speedup dibujable.
    if (!c.param_escala.empty() && c.variantes.empty()) grafica("speedup", "Speedup");
    return bloques.dump();
}

std::string fecha_de_hoy() {
    static const char* const kMeses[] = {"enero", "febrero", "marzo",      "abril",   "mayo",      "junio",
                                         "julio", "agosto",  "septiembre", "octubre", "noviembre", "diciembre"};
    const std::time_t ahora = std::time(nullptr);
    const std::tm* t = std::localtime(&ahora);
    if (!t) return "";
    return std::to_string(t->tm_mday) + " de " + kMeses[t->tm_mon] + " de " + std::to_string(t->tm_year + 1900);
}

ResultadoInforme generar_informe(const fs::path& archivo, const fs::path& salida, const OpcionesInforme& op) {
    const json informe = leer_json(archivo);
    solo_claves(informe, {"plantilla", "portada", "contenido", "secciones"}, "el informe");
    const fs::path base = fs::absolute(archivo).parent_path();

    ResultadoInforme res;
    std::error_code ec;
    fs::create_directories(salida, ec);
    if (ec) throw std::runtime_error("no se pudo crear la carpeta de salida: " + ec.message());
    Generador gen(base, fs::absolute(salida), op, res.advertencias);

    json portada = json::object();
    std::vector<json> secciones;
    if (informe.contains("plantilla")) {
        fs::path p = desde_utf8(requerido(informe, "plantilla", "informe"));
        const json plantilla = leer_json(p.is_absolute() ? p : base / p);
        solo_claves(plantilla, {"portada", "secciones"}, "la plantilla");
        if (plantilla.contains("portada")) portada = plantilla.at("portada");
        if (plantilla.contains("secciones")) secciones = leer_secciones(plantilla);
    }
    if (informe.contains("portada")) {
        if (!informe.at("portada").is_object() || !portada.is_object()) fallo("'portada' debe ser un objeto");
        for (auto it = informe.at("portada").begin(); it != informe.at("portada").end(); ++it)
            portada[it.key()] = it.value();
    }
    if (informe.contains("secciones")) secciones = leer_secciones(informe);
    if (secciones.empty()) fallo("el informe no tiene secciones (ni propias ni de la plantilla)");

    const json contenido = informe.contains("contenido") ? informe.at("contenido") : json::object();
    std::set<std::string> ids;
    for (const auto& s : secciones) ids.insert(s.at("id").get<std::string>());
    solo_claves(contenido, ids, "'contenido' (no hay una sección con ese id)");

    std::string tex = kPreambulo + gen.portada(portada);
    for (const auto& s : secciones) {
        const std::string id = s.at("id"), titulo = s.at("titulo");
        const json bloques = contenido.contains(id) ? contenido.at(id)
                             : s.contains("bloques") ? s.at("bloques") : json::array();
        if (!bloques.is_array()) fallo("la sección '" + id + "' debe ser una lista de bloques");
        if (bloques.empty()) {
            res.advertencias.push_back("sección sin contenido (no se incluye): " + titulo);
            continue;
        }
        tex += "\\section{" + texto_latex(titulo) + "}\n";
        for (const auto& b : bloques) tex += gen.bloque(b);
    }
    tex += "\\end{document}\n";

    res.tex = fs::absolute(salida) / "informe.tex";
    std::ofstream out(res.tex, std::ios::binary);
    out << tex;
    out.close();
    if (!out) throw std::runtime_error("no se pudo escribir " + utf8(res.tex));
    return res;
}

ResultadoPdf compilar_latex(const fs::path& tex) {
    ResultadoPdf res;
    std::optional<fs::path> motor = find_in_path("xelatex");
    if (!motor) motor = find_in_path("lualatex");
    if (!motor) {
        res.error = "no se encontró xelatex ni lualatex (instale MiKTeX o TeX Live)";
        return res;
    }

    const fs::path carpeta = tex.parent_path();
    fs::path pdf = tex, log = tex;
    pdf.replace_extension(".pdf");
    log.replace_extension(".log");
    std::error_code ec;
    fs::remove(pdf, ec);   // que un PDF antiguo no pase por nuevo

    RunOptions opt;
    opt.argv = {utf8(*motor), "-no-shell-escape", "-interaction=nonstopmode", "-halt-on-error",
                utf8(tex.filename())};
    opt.workdir = carpeta;
    opt.timeout = std::chrono::minutes(10);   // la primera vez pueden instalarse paquetes

    for (int pasada = 0; pasada < 2; ++pasada) {   // dos pasadas: tablas largas y referencias
        RunResult r = run_process(opt);
        if (!r.started) { res.error = r.error; return res; }
        if (r.timed_out) { res.error = "LaTeX excedió el tiempo límite"; return res; }
        if (r.exit_code != 0) {
            res.error = "LaTeX falló (ver " + utf8(log) + ")";
            std::istringstream in(r.output);
            std::string linea;
            int extra = 0;
            while (std::getline(in, linea)) {
                if (!linea.empty() && linea[0] == '!') extra = 4;
                if (extra > 0) { res.error += "\n" + linea; --extra; }
            }
            return res;
        }
    }

    std::ifstream in(log, std::ios::binary);
    std::string linea;
    std::set<std::string> faltan;
    while (std::getline(in, linea))
        if (linea.rfind("Missing character", 0) == 0 && faltan.size() < 10) faltan.insert(linea);
    res.advertencias.assign(faltan.begin(), faltan.end());

    res.ok = fs::exists(pdf, ec);
    res.pdf = pdf;
    if (!res.ok) res.error = "LaTeX terminó sin generar el PDF";
    return res;
}

} // namespace chasqui
