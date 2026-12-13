#include "informes/compiler.hpp"

#include "informes/process.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <system_error>

namespace fs = std::filesystem;

namespace informes {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Los procesos reciben UTF-8; path::string() en Windows usaría la página de códigos local.
std::string utf8(const fs::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

bool is_msvc(const std::string& name) { return name == "cl" || name == "cl.exe"; }

struct Candidate { const char* name; Language lang; };
const Candidate kCandidates[] = {
    {"gcc", Language::C},       {"clang", Language::C},       {"cl", Language::C},
    {"g++", Language::Cpp},     {"clang++", Language::Cpp},   {"cl", Language::Cpp},
    {"nvcc", Language::Cuda},
};

constexpr std::size_t kMaxFlags = 64;
constexpr std::size_t kMaxFlagLength = 1024;

} // namespace

std::string language_name(Language l) {
    switch (l) {
    case Language::C: return "C";
    case Language::Cpp: return "C++";
    case Language::Cuda: return "CUDA";
    case Language::Unknown: break;
    }
    return "desconocido";
}

Language detect_language(const fs::path& source) {
    std::string ext = lower(utf8(source.extension()));
    if (ext == ".c") return Language::C;
    if (ext == ".cpp" || ext == ".cc" || ext == ".cxx") return Language::Cpp;
    if (ext == ".cu") return Language::Cuda;
    return Language::Unknown;
}

std::optional<fs::path> find_in_path(const std::string& name) {
    if (name.empty()) return std::nullopt;
    std::error_code ec;
    auto usable = [&](const fs::path& p) { return fs::is_regular_file(p, ec) && !ec; };

    std::vector<std::string> names{name};
#ifdef _WIN32
    if (lower(name).size() < 4 || lower(name).substr(lower(name).size() - 4) != ".exe") names.push_back(name + ".exe");
    const char sep = ';';
#else
    const char sep = ':';
#endif

    // Con separadores de ruta se usa tal cual, sin buscar en el PATH.
    if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
        for (const auto& n : names) if (usable(fs::path(n))) return fs::path(n);
        return std::nullopt;
    }

    const char* path_env = std::getenv("PATH");
    if (!path_env) return std::nullopt;
    std::string path_list = path_env;
    std::size_t start = 0;
    while (start <= path_list.size()) {
        std::size_t end = path_list.find(sep, start);
        if (end == std::string::npos) end = path_list.size();
        std::string dir = path_list.substr(start, end - start);
        start = end + 1;
        if (dir.empty()) continue;
        for (const auto& n : names) {
            fs::path candidate = fs::path(dir) / n;
            if (usable(candidate)) return candidate;
        }
    }
    return std::nullopt;
}

std::vector<Compiler> detect_compilers() {
    std::vector<Compiler> found;
    for (const auto& c : kCandidates) {
        if (auto exe = find_in_path(c.name)) found.push_back({c.name, *exe, c.lang});
    }
    return found;
}

std::vector<std::string> default_flags(const std::string& compiler, Language lang) {
    if (is_msvc(compiler)) {
        if (lang == Language::C) return {"/O2"};
        return {"/O2", "/EHsc", "/std:c++17"};
    }
    if (lang == Language::Cpp) return {"-O2", "-std=c++17"};
    return {"-O2"};
}

CompileResult compile(const CompileOptions& opt) {
    CompileResult res;
    std::error_code ec;

    if (!fs::is_regular_file(opt.source, ec)) {
        res.error = "no existe el archivo fuente: " + utf8(opt.source);
        return res;
    }
    const Language lang = detect_language(opt.source);
    if (lang == Language::Unknown) {
        res.error = "extensión no soportada (use .c, .cpp, .cc, .cxx o .cu)";
        return res;
    }

    // Elegir compilador.
    std::string cc_name = opt.compiler;
    fs::path cc_exe;
    if (cc_name.empty()) {
        for (const auto& c : detect_compilers()) {
            if (c.language == lang) { cc_name = c.name; cc_exe = c.exe; break; }
        }
        if (cc_name.empty()) {
            res.error = "no se encontró ningún compilador para " + language_name(lang) +
                        " en el PATH (use --cc para indicar uno)";
            return res;
        }
    } else {
        auto exe = find_in_path(cc_name);
        if (!exe) { res.error = "no se encontró el compilador '" + cc_name + "'"; return res; }
        cc_exe = *exe;
        cc_name = utf8(cc_exe.stem());
    }
    if (lang == Language::Cuda && cc_name != "nvcc") {
        res.error = "los archivos .cu requieren nvcc";
        return res;
    }

    // Validar flags (se pasan como argumentos separados; aquí solo se acotan).
    std::vector<std::string> flags = opt.flags.empty() ? default_flags(cc_name, lang) : opt.flags;
    if (flags.size() > kMaxFlags) { res.error = "demasiados flags"; return res; }
    for (const auto& f : flags) {
        if (f.empty() || f.size() > kMaxFlagLength || f.find('\0') != std::string::npos) {
            res.error = "flag inválido";
            return res;
        }
    }

    // Salida.
    fs::path out = opt.output;
    if (out.empty()) out = opt.source.parent_path() / "informes_build" / opt.source.stem();
#ifdef _WIN32
    if (lower(utf8(out.extension())) != ".exe") out += ".exe";
#endif
    fs::create_directories(out.parent_path(), ec);
    if (ec) { res.error = "no se pudo crear la carpeta de salida: " + ec.message(); return res; }
    out = fs::absolute(out, ec);
    const fs::path source = fs::absolute(opt.source, ec);

    std::vector<std::string> cmd{utf8(cc_exe)};
    if (is_msvc(cc_name)) cmd.push_back("/nologo");
    cmd.insert(cmd.end(), flags.begin(), flags.end());
    cmd.push_back(utf8(source));
    if (is_msvc(cc_name)) {
        cmd.push_back("/Fe:" + utf8(out));
    } else {
        cmd.push_back("-o");
        cmd.push_back(utf8(out));
    }

    RunOptions run;
    run.argv = cmd;
    run.workdir = out.parent_path();   // cl deja los .obj en el directorio actual
    run.timeout = std::chrono::duration_cast<std::chrono::milliseconds>(opt.timeout);
    run.max_output = 256 * 1024;

    RunResult r = run_process(run);
    res.compiler = cc_name;
    res.command = cmd;
    res.log = r.output;
    res.seconds = r.wall_seconds;
    res.output = out;
    if (!r.started) { res.error = r.error; return res; }
    if (r.timed_out) { res.error = "la compilación excedió el tiempo límite"; return res; }
    res.ok = (r.exit_code == 0) && fs::exists(out, ec);
    if (!res.ok && res.error.empty()) res.error = "el compilador terminó con código " + std::to_string(r.exit_code);
    return res;
}

} // namespace informes
