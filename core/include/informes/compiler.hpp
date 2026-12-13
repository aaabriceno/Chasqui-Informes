#pragma once
// Detección de compiladores y compilación de programas de prueba (.c, .cpp, .cu).
// Los compiladores se ejecutan con lista de argumentos (sin shell); los flags del
// usuario nunca pasan por un intérprete de comandos.

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace informes {

enum class Language { C, Cpp, Cuda, Unknown };

std::string language_name(Language lang);
// Por extensión: .c -> C, .cpp/.cc/.cxx -> C++, .cu -> CUDA.
Language detect_language(const std::filesystem::path& source);

// Busca un ejecutable en el PATH (en Windows prueba también la extensión .exe).
std::optional<std::filesystem::path> find_in_path(const std::string& name);

struct Compiler {
    std::string name;             // "g++", "nvcc", "cl", ...
    std::filesystem::path exe;
    Language language;            // lenguaje para el que se ofrece (cl aparece para C y C++)
};

// Compiladores encontrados en el PATH, en orden de preferencia por lenguaje.
std::vector<Compiler> detect_compilers();

// Flags por defecto razonables (optimización, estándar) para ese compilador y lenguaje.
std::vector<std::string> default_flags(const std::string& compiler_name, Language lang);

struct CompileOptions {
    std::filesystem::path source;
    std::filesystem::path output;      // vacío: <carpeta del fuente>/informes_build/<nombre>
    std::string compiler;              // vacío: el primero disponible para el lenguaje
    std::vector<std::string> flags;    // vacío: default_flags(); si no, reemplazan a los de por defecto
    std::chrono::seconds timeout{300};
};

struct CompileResult {
    bool ok = false;
    std::string error;                 // motivo si no se pudo ni intentar compilar
    std::string compiler;              // compilador usado
    std::vector<std::string> command;  // línea de comandos ejecutada (para el informe)
    std::filesystem::path output;
    std::string log;                   // salida del compilador (avisos/errores)
    double seconds = 0;
};

CompileResult compile(const CompileOptions& options);

} // namespace informes
