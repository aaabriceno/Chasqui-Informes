#pragma once
// Generador de informes: archivo JSON (+ plantilla del curso) -> LaTeX -> PDF.
//
// Un informe es una portada y una lista de secciones; cada sección es una lista de bloques.
// El generador NO ejecuta programas: las tablas y gráficas salen de CSV ya generados.
//
// Informe:
//   { "plantilla": "plantillas/paralela.json",
//     "portada": { "curso", "laboratorio", "titulo", "integrantes": [], "docente",
//                  "semestre", "fecha": "auto", "universidad", "logo": "logo.png" | "uni:UNSA" },
//     "contenido": { "<id de sección>": [ bloques ] },
//     "secciones": [ { "id", "titulo", "bloques": [] } ]      // opcional: ignora las de la plantilla
//   }
// Plantilla: { "portada": {...}, "secciones": [ { "id", "titulo", "bloques": [] } ] }
//
// Bloques (un texto suelto equivale a un bloque "texto"):
//   {"tipo":"texto", "texto":"..." | "archivo":"intro.txt"}
//   {"tipo":"subtitulo", "texto":"..."}
//   {"tipo":"preguntas", "lista":[{"pregunta":"...","respuesta":"..."}]}
//   {"tipo":"codigo", "archivo":"main.cpp", "titulo":"..."}
//   {"tipo":"salida", "archivo":"salida.txt" | "texto":"...", "titulo":"..."}
//   {"tipo":"hardware"}
//   {"tipo":"tabla", "titulo":"...", "columnas":["Nodo","IP"], "filas":[["0","10.0.0.1"]]}
//   {"tipo":"tabla_csv", "archivo":"r.csv", "clave":"n",
//     "columnas":[{"de":"n","titulo":"N"},{"de":"t_mediana_ms","donde":{"variante":"filas"},"titulo":"Filas"}]}
//   {"tipo":"grafica", "archivo":"r.csv", "x":"n", "y":"t_mediana_ms", "series":"variante",
//     "donde":{...}, "titulo", "ejex", "ejey", "logx":false, "logy":false}
//   {"tipo":"imagen", "archivo":"captura.png", "titulo":"...", "ancho":0.8}
//
// Seguridad: todo texto se escapa; los archivos deben estar dentro de la carpeta del informe
// (salvo el logo, que el usuario elige) y se copian con nombres propios a la carpeta de salida.

#include "informes/barrido.hpp"
#include "informes/hardware.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace informes {

struct OpcionesInforme {
    std::filesystem::path logo;   // vacío = el de "portada.logo" (si hay). "uni:SIGLA" = catálogo
    std::filesystem::path carpeta_logos;   // vacío = la carpeta del usuario
    std::string fecha;            // usada cuando la portada dice "auto" o no la indica
    HardwareInfo hardware;        // para los bloques "hardware"
};

struct ResultadoInforme {
    std::filesystem::path tex;
    std::vector<std::string> advertencias;
};

// Escribe <carpeta_salida>/informe.tex y copia allí los archivos usados.
// Lanza std::invalid_argument (contenido) o std::runtime_error (lectura/escritura).
ResultadoInforme generar_informe(const std::filesystem::path& archivo_json,
                                 const std::filesystem::path& carpeta_salida,
                                 const OpcionesInforme& opciones);

struct ResultadoPdf {
    bool ok = false;
    std::filesystem::path pdf;
    std::string error;
    std::vector<std::string> advertencias;
};

// Compila con xelatex (o lualatex), siempre con -no-shell-escape.
ResultadoPdf compilar_latex(const std::filesystem::path& tex);

// Bloques (lista JSON en texto) con la tabla y, si se puede deducir, la gráfica de un
// experimento ya ejecutado. `csv` es la ruta del CSV relativa a la carpeta del informe.
std::string bloques_de_resultados(const ConfigBarrido& config, const std::string& csv);

// Texto del usuario -> LaTeX seguro (escapado y con símbolos como π o ≤ en modo matemático).
std::string texto_latex(std::string_view texto);

// Fecha de hoy, p. ej. "12 de diciembre de 2026".
std::string fecha_de_hoy();

} // namespace informes
