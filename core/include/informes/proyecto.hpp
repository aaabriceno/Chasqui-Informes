#pragma once
// Hito 6: archivo de proyecto (JSON) -> lista de experimentos (ConfigBarrido).
//
// {
//   "nombre": "matmul_omp",                      // letras, números, _ y - (se usa como nombre de archivo)
//   "fuente": "matmul_omp.cpp",                  // o "programa": "./binario"  (exactamente uno)
//   "compilador": "g++",                         // opcional
//   "flags": ["-O2", "-fopenmp"],                // opcional
//   "args": ["{n}", "{hilos}"],                  // plantillas
//   "parametros": { "n": [512, 1024], "hilos": [1, 2, 4, 8] },
//   "repeticiones": 5, "calentamiento": 1, "timeout_s": 60,
//   "clave_tiempo": "tiempo_s", "unidad": "ms",
//   "escala": { "parametro": "hilos", "base": 1 },
//   "metricas": { "gflops": "2*n^3/t/1e9" }
// }
//
// Variantes (cada una puede cambiar fuente, programa, compilador, flags, args y omitir parámetros):
//   "variantes": { "secuencial": { "args": ["{n}"], "omite": ["hilos"] },
//                  "openmp":     { "flags": ["-O2", "-fopenmp"] } },
//   "referencia": "secuencial"                   // base del speedup
//
// Varios experimentos en un archivo; lo de fuera es común y cada experimento puede cambiarlo:
//   { "nombre": "lab2", "repeticiones": 5,
//     "experimentos": [ { "nombre": "espacial", ... }, { "nombre": "temporal", ... } ] }
//
// Las rutas relativas se resuelven respecto a la carpeta del archivo de proyecto.
// Cualquier clave desconocida es un error (así se detectan los typos).

#include "informes/barrido.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace informes {

constexpr std::size_t kMaxTamanoProyecto = 1u << 20;  // 1 MiB
constexpr std::size_t kMaxExperimentos = 64;

struct Proyecto {
    std::string nombre;
    std::vector<ConfigBarrido> experimentos;   // al menos uno
    bool varios = false;                       // true: el archivo usa la clave "experimentos"
};

// Lanza std::runtime_error (no se pudo leer / JSON mal formado) o
// std::invalid_argument (contenido inválido) con mensajes en español.
Proyecto proyecto_desde_texto(std::string_view json, const std::filesystem::path& carpeta_base);
Proyecto cargar_proyecto(const std::filesystem::path& archivo);

// Dónde se guarda el CSV de un experimento: resultados/<exp>.csv, o
// resultados/<proyecto>/<exp>.csv si el archivo tiene varios experimentos.
std::filesystem::path ruta_resultado(const Proyecto& proyecto, const ConfigBarrido& experimento,
                                     const std::filesystem::path& carpeta_base);

} // namespace informes
