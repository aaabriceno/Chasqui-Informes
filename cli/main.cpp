#include "informes/barrido.hpp"
#include "informes/compiler.hpp"
#include "informes/csv.hpp"
#include "informes/expr.hpp"
#include "informes/hardware.hpp"
#include "informes/informe.hpp"
#include "informes/logos.hpp"
#include "informes/output_parser.hpp"
#include "informes/process.hpp"
#include "informes/proyecto.hpp"
#include "informes/stats.hpp"
#include "informes/units.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace informes;

namespace {

void usage() {
    std::puts(
        "informes - pruebas automáticas de rendimiento\n\n"
        "Uso:\n"
        "  informes hw\n"
        "      Muestra CPU, RAM, GPU y sistema operativo.\n"
        "  informes eval \"expresión\" [variable=valor ...]\n"
        "      Evalúa una métrica. Ej: informes eval \"2*n^3/t/1e9\" n=1024 t=0.8\n"
        "  informes compilers\n"
        "      Lista los compiladores encontrados (gcc, g++, clang, cl, nvcc).\n"
        "  informes compile archivo.{c,cpp,cu} [--out RUTA] [--cc COMPILADOR] [--flag F ...]\n"
        "      Compila un programa. Sin --flag se usan flags por defecto (-O2, C++17...).\n"
        "  informes sweep proyecto.json [--out RUTA]\n"
        "      Recorre todas las combinaciones de parámetros y variantes, calcula speedup,\n"
        "      eficiencia y métricas propias, y guarda un CSV por experimento.\n"
        "      --out es el CSV, o una carpeta si el proyecto tiene varios experimentos.\n"
        "      OJO: ejecuta los programas indicados en el proyecto; use solo proyectos de confianza.\n"
        "  informes logos [búsqueda] | informes logos --descargar SIGLA\n"
        "      Lista universidades del catálogo y descarga el logo de una.\n"
        "  informes report informe.json [--out CARPETA] [--logo IMAGEN|uni:SIGLA] [--solo-tex]\n"
        "      Genera el informe en LaTeX (A4) y su PDF a partir de los CSV de sweep.\n"
        "  informes run [opciones] -- programa [argumentos...]\n"
        "      Ejecuta el programa varias veces y resume tiempos y métricas.\n\n"
        "Opciones de run:\n"
        "  --source ARCHIVO    compila ARCHIVO antes y ejecuta el binario resultante;\n"
        "                      lo que va después de -- son los argumentos del programa\n"
        "  --cc NOMBRE         compilador a usar con --source\n"
        "  --flag F            flag de compilación (se puede repetir)\n"
        "  --reps N            repeticiones (por defecto 5)\n"
        "  --unit s|ms|us|ns   unidad para mostrar el tiempo (por defecto ms)\n"
        "  --timeout S         segundos máximos por ejecución (por defecto 60)\n"
        "  --var nombre=valor  variable disponible en las métricas (se puede repetir)\n"
        "  --metric nombre=expr  métrica propia (se puede repetir); variables: t (mediana\n"
        "                      del tiempo en segundos), lo que imprima el programa como\n"
        "                      clave=valor, las --var y las métricas anteriores\n");
}

bool parse_double(const std::string& s, double& out) {
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && p == s.data() + s.size();
}

bool parse_assign(const std::string& s, std::string& name, std::string& value) {
    auto eq = s.find('=');
    if (eq == std::string::npos || eq == 0) return false;
    name = s.substr(0, eq);
    value = s.substr(eq + 1);
    return true;
}

int cmd_hw() {
    HardwareInfo hw = detect_hardware();
    std::printf("SO:      %s\n", hw.os.c_str());
    std::printf("CPU:     %s\n", hw.cpu_model.c_str());
    if (hw.physical_cores) std::printf("Núcleos: %u\n", hw.physical_cores);
    std::printf("Hilos:   %u\n", hw.logical_cores);
    for (const auto& c : hw.caches)
        std::printf("Caché:   L%d %s: %s\n", c.nivel, c.tipo.c_str(), describir_cache(c).c_str());
    std::printf("RAM:     %.1f GiB\n", static_cast<double>(hw.ram_bytes) / (1024.0 * 1024 * 1024));
    if (hw.gpus.empty()) std::puts("GPU:     (no se detectó NVIDIA / nvidia-smi)");
    for (const auto& g : hw.gpus) std::printf("GPU:     %s\n", g.c_str());
    return 0;
}

int cmd_eval(const std::vector<std::string>& args) {
    if (args.empty()) { usage(); return 2; }
    std::map<std::string, double> vars;
    for (std::size_t i = 1; i < args.size(); ++i) {
        std::string n, v;
        double d = 0;
        if (!parse_assign(args[i], n, v) || !parse_double(v, d)) {
            std::fprintf(stderr, "variable inválida: %s (use nombre=valor)\n", args[i].c_str());
            return 2;
        }
        vars[n] = d;
    }
    try {
        std::printf("%.10g\n", Expression::parse(args[0]).evaluate(vars));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}

int cmd_compilers() {
    auto list = detect_compilers();
    if (list.empty()) { std::puts("No se encontró ningún compilador en el PATH."); return 1; }
    for (const auto& c : list)
        std::printf("%-8s %-6s %s\n", c.name.c_str(), language_name(c.language).c_str(), c.exe.string().c_str());
    return 0;
}

void print_compile_failure(const CompileResult& r) {
    std::fprintf(stderr, "error de compilación: %s\n", r.error.c_str());
    if (!r.log.empty()) std::fprintf(stderr, "%s\n", r.log.c_str());
}

int cmd_compile(const std::vector<std::string>& args) {
    CompileOptions opt;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto value = [&]() -> const std::string* {
            if (i + 1 >= args.size()) { std::fprintf(stderr, "%s necesita un valor\n", a.c_str()); return nullptr; }
            return &args[++i];
        };
        if (a == "--out") { auto v = value(); if (!v) return 2; opt.output = *v; }
        else if (a == "--cc") { auto v = value(); if (!v) return 2; opt.compiler = *v; }
        else if (a == "--flag") { auto v = value(); if (!v) return 2; opt.flags.push_back(*v); }
        else if (!a.empty() && a[0] == '-') { std::fprintf(stderr, "opción desconocida: %s\n", a.c_str()); return 2; }
        else if (opt.source.empty()) opt.source = a;
        else { std::fputs("solo se puede compilar un archivo a la vez\n", stderr); return 2; }
    }
    if (opt.source.empty()) { usage(); return 2; }
    CompileResult r = compile(opt);
    if (!r.ok) { print_compile_failure(r); return 1; }
    std::string cmdline;
    for (const auto& c : r.command) cmdline += (cmdline.empty() ? "" : " ") + c;
    std::printf("Compilado con %s en %.2f s\n  %s\n  -> %s\n", r.compiler.c_str(), r.seconds, cmdline.c_str(),
                r.output.string().c_str());
    if (!r.log.empty()) std::printf("\nSalida del compilador:\n%s\n", r.log.c_str());
    return 0;
}

int ejecutar_experimento(const ConfigBarrido& config, const std::filesystem::path& salida) {
    namespace fs = std::filesystem;
    std::printf("\nExperimento '%s': %zu combinaciones x %d repeticiones\n", config.nombre.c_str(),
                planificar(config).size(), config.repeticiones);
    for (std::size_t i = 0; i < std::max<std::size_t>(config.variantes.size(), 1); ++i) {
        const ConfigBarrido e = config_de_variante(config, i);
        const std::string v = config.variantes.empty() ? "" : " [" + config.variantes[i].nombre + "]";
        if (!e.fuente.empty()) std::printf("  compila%s: %s\n", v.c_str(), e.fuente.string().c_str());
        else std::printf("  ejecuta%s: %s\n", v.c_str(), e.programa.c_str());
    }

    ResultadoBarrido res;
    try {
        res = ejecutar_barrido(config, [&](std::size_t hecho, std::size_t n, const Fila& f) {
            std::string etiqueta = f.variante.empty() ? "" : f.variante + " ";
            for (const auto& par : config.parametros) {
                auto it = f.punto.find(par.nombre);
                if (it != f.punto.end()) etiqueta += par.nombre + "=" + csv_numero(it->second) + " ";
            }
            if (!f.error.empty()) {
                std::printf("  [%zu/%zu] %sERROR: %s\n", hecho, n, etiqueta.c_str(), f.error.c_str());
                return;
            }
            std::printf("  [%zu/%zu] %s%.4f %s\n", hecho, n, etiqueta.c_str(),
                        seconds_to_unit(f.tiempo.median, config.unidad), time_unit_name(config.unidad).c_str());
        });
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }

    std::error_code ec;
    if (salida.has_parent_path()) fs::create_directories(salida.parent_path(), ec);
    std::ofstream out(salida, std::ios::binary);
    if (!out) { std::fprintf(stderr, "no se pudo escribir %s\n", salida.string().c_str()); return 1; }
    out << barrido_a_csv(config, res);
    out.close();
    if (!out) { std::fprintf(stderr, "error al escribir %s\n", salida.string().c_str()); return 1; }

    for (const auto& a : res.advertencias) std::fprintf(stderr, "aviso: %s\n", a.c_str());
    std::size_t fallidos = 0;
    for (const auto& f : res.filas) fallidos += f.error.empty() ? 0 : 1;
    std::printf("CSV guardado en %s\n", salida.string().c_str());
    if (fallidos) std::printf("%zu punto(s) fallaron (ver columna 'error')\n", fallidos);
    return fallidos ? 1 : 0;
}

int cmd_sweep(const std::vector<std::string>& args) {
    namespace fs = std::filesystem;
    fs::path proyecto, salida;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--out") {
            if (i + 1 >= args.size()) { std::fputs("--out necesita una ruta\n", stderr); return 2; }
            salida = args[++i];
        } else if (!args[i].empty() && args[i][0] == '-') {
            std::fprintf(stderr, "opción desconocida: %s\n", args[i].c_str());
            return 2;
        } else if (proyecto.empty()) {
            proyecto = args[i];
        } else {
            std::fputs("solo se puede indicar un proyecto\n", stderr);
            return 2;
        }
    }
    if (proyecto.empty()) { usage(); return 2; }

    Proyecto p;
    try {
        p = cargar_proyecto(proyecto);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "proyecto inválido: %s\n", e.what());
        return 1;
    }

    // Un experimento: un archivo CSV. Varios: una carpeta con un CSV por experimento.
    int estado = 0;
    for (const auto& config : p.experimentos) {
        fs::path destino = ruta_resultado(p, config, proyecto.parent_path());
        if (!salida.empty()) destino = p.varios ? salida / (config.nombre + ".csv") : salida;
        if (ejecutar_experimento(config, destino) != 0) estado = 1;   // los demás se ejecutan igual
    }
    return estado;
}

int cmd_logos(const std::vector<std::string>& args) {
    if (!args.empty() && args[0] == "--descargar") {
        if (args.size() != 2) { std::fputs("uso: informes logos --descargar SIGLA\n", stderr); return 2; }
        try {
            const auto p = obtener_logo(args[1], carpeta_logos_por_defecto());
            std::printf("Logo disponible en %s\nÚselo con: --logo uni:%s\n", p.string().c_str(), args[1].c_str());
        } catch (const std::exception& e) {
            std::fprintf(stderr, "error: %s\n", e.what());
            return 1;
        }
        return 0;
    }
    std::string consulta;
    for (const auto& a : args) consulta += (consulta.empty() ? "" : " ") + a;
    const auto lista = buscar_universidades(consulta);
    for (const auto* u : lista) std::printf("%-7s %s (%s)\n", u->sigla, u->nombre, u->ciudad);
    if (lista.empty()) std::puts("No está en el catálogo. Use --logo con su propia imagen (png o jpg).");
    return lista.empty() ? 1 : 0;
}

int cmd_report(const std::vector<std::string>& args) {
    namespace fs = std::filesystem;
    fs::path informe, salida;
    OpcionesInforme op;
    bool solo_tex = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--out" || a == "--logo") {
            if (i + 1 >= args.size()) { std::fprintf(stderr, "%s necesita una ruta\n", a.c_str()); return 2; }
            (a == "--out" ? salida : op.logo) = args[++i];
        } else if (a == "--solo-tex") {
            solo_tex = true;
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "opción desconocida: %s\n", a.c_str());
            return 2;
        } else if (informe.empty()) {
            informe = a;
        } else {
            std::fputs("solo se puede indicar un informe\n", stderr);
            return 2;
        }
    }
    if (informe.empty()) { usage(); return 2; }
    if (salida.empty()) salida = informe.parent_path() / "informes_pdf" / informe.stem();
    op.hardware = detect_hardware();

    try {
        ResultadoInforme r = generar_informe(informe, salida, op);
        for (const auto& a : r.advertencias) std::fprintf(stderr, "aviso: %s\n", a.c_str());
        std::printf("LaTeX generado: %s\n", r.tex.string().c_str());
        if (solo_tex) return 0;
        std::puts("Compilando el PDF...");
        std::fflush(stdout);
        ResultadoPdf pdf = compilar_latex(r.tex);
        if (!pdf.ok) { std::fprintf(stderr, "error: %s\n", pdf.error.c_str()); return 1; }
        for (const auto& a : pdf.advertencias) std::fprintf(stderr, "aviso: %s\n", a.c_str());
        std::printf("PDF: %s\n", pdf.pdf.string().c_str());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}

int cmd_run(const std::vector<std::string>& args) {
    int reps = 5;
    int timeout_s = 60;
    TimeUnit unit = TimeUnit::Milliseconds;
    std::map<std::string, double> user_vars;
    std::vector<std::pair<std::string, std::string>> metrics;
    std::vector<std::string> command;
    CompileOptions copt;
    bool compile_first = false;

    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto need = [&](const char* what) -> const std::string* {
            if (i + 1 >= args.size()) { std::fprintf(stderr, "%s necesita un valor (%s)\n", a.c_str(), what); return nullptr; }
            return &args[++i];
        };
        if (a == "--") {
            command.assign(args.begin() + static_cast<long>(i) + 1, args.end());
            break;
        } else if (a == "--source") {
            auto v = need("archivo"); if (!v) return 2;
            copt.source = *v;
            compile_first = true;
        } else if (a == "--cc") {
            auto v = need("compilador"); if (!v) return 2;
            copt.compiler = *v;
        } else if (a == "--flag") {
            auto v = need("flag"); if (!v) return 2;
            copt.flags.push_back(*v);
        } else if (a == "--reps") {
            auto v = need("número"); if (!v) return 2;
            double d = 0;
            if (!parse_double(*v, d) || d < 1 || d > 100000) { std::fputs("--reps inválido (1..100000)\n", stderr); return 2; }
            reps = static_cast<int>(d);
        } else if (a == "--timeout") {
            auto v = need("segundos"); if (!v) return 2;
            double d = 0;
            if (!parse_double(*v, d) || d < 1 || d > 86400) { std::fputs("--timeout inválido (1..86400)\n", stderr); return 2; }
            timeout_s = static_cast<int>(d);
        } else if (a == "--unit") {
            auto v = need("s|ms|us|ns"); if (!v) return 2;
            auto u = parse_time_unit(*v);
            if (!u) { std::fputs("unidad desconocida (use s, ms, us o ns)\n", stderr); return 2; }
            unit = *u;
        } else if (a == "--var") {
            auto v = need("nombre=valor"); if (!v) return 2;
            std::string n, s; double d = 0;
            if (!parse_assign(*v, n, s) || !parse_double(s, d)) { std::fputs("--var inválido\n", stderr); return 2; }
            user_vars[n] = d;
        } else if (a == "--metric") {
            auto v = need("nombre=expresión"); if (!v) return 2;
            std::string n, e;
            if (!parse_assign(*v, n, e)) { std::fputs("--metric inválido\n", stderr); return 2; }
            metrics.emplace_back(n, e);
        } else {
            std::fprintf(stderr, "opción desconocida: %s\n", a.c_str());
            return 2;
        }
    }
    if (!compile_first && command.empty()) { std::fputs("falta el programa a ejecutar (después de --)\n", stderr); return 2; }
    if (compile_first) {
        CompileResult cr = compile(copt);
        if (!cr.ok) { print_compile_failure(cr); return 1; }
        std::printf("Compilado con %s en %.2f s\n\n", cr.compiler.c_str(), cr.seconds);
        command.insert(command.begin(), cr.output.string());
    }

    // Se validan las métricas antes de gastar tiempo ejecutando.
    std::vector<std::pair<std::string, Expression>> parsed;
    try {
        for (auto& [n, e] : metrics) parsed.emplace_back(n, Expression::parse(e));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }

    RunOptions opt;
    opt.argv = command;
    opt.timeout = std::chrono::seconds(timeout_s);

    std::vector<double> times;
    std::map<std::string, std::vector<double>> found;
    for (int r = 1; r <= reps; ++r) {
        RunResult res = run_process(opt);
        if (!res.started) { std::fprintf(stderr, "error: %s\n", res.error.c_str()); return 1; }
        if (res.timed_out) { std::fprintf(stderr, "ejecución %d: se agotó el tiempo (%d s)\n", r, timeout_s); return 1; }
        if (res.exit_code != 0) {
            std::fprintf(stderr, "ejecución %d: terminó con código %d\n%s\n", r, res.exit_code, res.output.c_str());
            return 1;
        }
        times.push_back(res.wall_seconds);
        for (const auto& [k, v] : parse_key_values(res.output)) found[k].push_back(v);
        std::printf("  [%d/%d] %.4f %s\n", r, reps, seconds_to_unit(res.wall_seconds, unit), time_unit_name(unit).c_str());
    }

    const std::string u = time_unit_name(unit);
    Summary t = summarize(times);
    std::printf("\nTiempo de pared (%s): mediana %.4f | media %.4f | desv %.4f | min %.4f | max %.4f\n", u.c_str(),
                seconds_to_unit(t.median, unit), seconds_to_unit(t.mean, unit), seconds_to_unit(t.stddev, unit),
                seconds_to_unit(t.min, unit), seconds_to_unit(t.max, unit));

    std::map<std::string, double> vars = user_vars;
    vars["t"] = t.median;
    for (const auto& [k, values] : found) {
        Summary s = summarize(values);
        std::printf("%-16s mediana %.6g | media %.6g | desv %.6g\n", k.c_str(), s.median, s.mean, s.stddev);
        vars[k] = s.median;
    }
    for (const auto& [n, e] : parsed) {
        try {
            double v = e.evaluate(vars);
            vars[n] = v;
            std::printf("%-16s = %.6g\n", n.c_str(), v);
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "métrica '%s': %s\n", n.c_str(), ex.what());
            return 1;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty() || args[0] == "-h" || args[0] == "--help" || args[0] == "help") { usage(); return args.empty() ? 2 : 0; }
    std::string cmd = args[0];
    args.erase(args.begin());
    if (cmd == "hw") return cmd_hw();
    if (cmd == "eval") return cmd_eval(args);
    if (cmd == "run") return cmd_run(args);
    if (cmd == "sweep") return cmd_sweep(args);
    if (cmd == "report") return cmd_report(args);
    if (cmd == "logos") return cmd_logos(args);
    if (cmd == "compilers") return cmd_compilers();
    if (cmd == "compile") return cmd_compile(args);
    std::fprintf(stderr, "comando desconocido: %s\n\n", cmd.c_str());
    usage();
    return 2;
}
