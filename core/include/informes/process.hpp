#pragma once
// Ejecución segura de programas externos:
//  - sin shell: los argumentos se pasan como lista, nunca se interpretan (sin inyección);
//  - con timeout: al vencer se mata todo el árbol de procesos;
//  - con límite de salida capturada;
//  - sin privilegios extra: el hijo hereda los del usuario actual.

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace informes {

struct RunOptions {
    std::vector<std::string> argv;           // argv[0] = programa
    std::filesystem::path workdir;           // vacío = directorio actual
    std::chrono::milliseconds timeout{60000};
    std::size_t max_output = 1u << 20;       // bytes de stdout+stderr que se conservan
};

struct RunResult {
    bool started = false;      // false si no se pudo lanzar (ver error)
    int exit_code = -1;
    bool timed_out = false;
    bool truncated = false;
    double wall_seconds = 0;   // tiempo de pared, incluye el arranque del proceso
    std::string output;        // stdout y stderr mezclados
    std::string error;         // motivo si started == false
};

RunResult run_process(const RunOptions& options);

} // namespace informes
