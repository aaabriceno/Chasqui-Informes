// Pruebas sin dependencias externas. Devuelve 0 si todo pasa.
#include "chasqui/barrido.hpp"
#include "chasqui/compiler.hpp"
#include "chasqui/expr.hpp"
#include "chasqui/hardware.hpp"
#include "chasqui/informe.hpp"
#include "chasqui/logos.hpp"
#include "chasqui/latex.hpp"
#include "chasqui/output_parser.hpp"
#include "chasqui/parametros.hpp"
#include "chasqui/process.hpp"
#include "chasqui/proyecto.hpp"
#include "chasqui/stats.hpp"
#include "chasqui/units.hpp"
#include "chasqui/csv.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

static int g_failed = 0;
static int g_total = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_total;                                                               \
        if (!(cond)) { ++g_failed; std::printf("FALLO %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9 * (1 + std::fabs(b)); }

template <class F>
static bool throws(F f) { try { f(); } catch (...) { return true; } return false; }

using namespace chasqui;

static void test_expr() {
    auto ev = [](const char* s, std::map<std::string, double> v = {}) { return Expression::parse(s).evaluate(v); };
    CHECK(near(ev("1+2*3"), 7));
    CHECK(near(ev("(1+2)*3"), 9));
    CHECK(near(ev("2^3^2"), 512));          // asociativa a la derecha
    CHECK(near(ev("-2^2"), -4));
    CHECK(near(ev("10/4"), 2.5));
    CHECK(near(ev("1.5e3 + .5"), 1500.5));
    CHECK(near(ev("2*n^3/t/1e9", {{"n", 1000}, {"t", 2}}), 1.0));
    CHECK(near(ev("speedup/p", {{"speedup", 6}, {"p", 8}}), 0.75));
    CHECK(near(ev("sqrt(16) + max(2,5) + min(2,5)"), 11));
    CHECK(near(ev("log2(1024) + pi - pi"), 10));
    CHECK(std::isinf(ev("1/0")));
    auto vars = Expression::parse("a*b + pi + a").variables();
    CHECK(vars.size() == 2 && vars[0] == "a" && vars[1] == "b");

    CHECK(throws([] { Expression::parse("1 +"); }));
    CHECK(throws([] { Expression::parse("(1+2"); }));
    CHECK(throws([] { Expression::parse("1 2"); }));
    CHECK(throws([] { Expression::parse("system(1)"); }));   // función no permitida
    CHECK(throws([] { Expression::parse("sqrt(1,2)"); }));   // aridad
    CHECK(throws([] { Expression::parse("x $ y"); }));
    CHECK(throws([] { Expression::parse("1e999"); }));
    CHECK(throws([] { Expression::parse("x").evaluate({}); }));          // variable sin valor
    CHECK(throws([] { Expression::parse(std::string(Expression::kMaxLength + 1, '1')); }));
    CHECK(throws([] { Expression::parse(std::string(5000, '(') ); }));
    CHECK(throws([] { Expression::parse(std::string(150, '(') + "1" + std::string(150, ')') + std::string(150, '(')); }));
    // Anidación profunda: debe rechazarse, no desbordar la pila.
    CHECK(throws([] { Expression::parse(std::string(1000, '(') + "1" + std::string(1000, ')')); }));
    CHECK(throws([] { Expression::parse(std::string(1000, '-') + "1"); }));
}

static void test_latex() {
    CHECK(latex_escape("a_b & 50% #1") == "a\\_b \\& 50\\% \\#1");
    CHECK(latex_escape("\\input{x}") == "\\textbackslash{}input\\{x\\}");
    CHECK(latex_escape("$x^2~y$") == "\\$x\\textasciicircum{}2\\textasciitilde{}y\\$");
    CHECK(latex_escape("normal") == "normal");
    CHECK(latex_escape("") == "");
}

static void test_stats_units() {
    Summary s = summarize({4, 1, 3, 2});
    CHECK(s.n == 4 && near(s.mean, 2.5) && near(s.median, 2.5) && s.min == 1 && s.max == 4);
    CHECK(near(s.stddev, std::sqrt(5.0 / 3.0)));
    CHECK(summarize({7}).stddev == 0);
    CHECK(summarize({}).n == 0);

    CHECK(parse_time_unit("ms") == TimeUnit::Milliseconds);
    CHECK(!parse_time_unit("min").has_value());
    CHECK(near(seconds_to_unit(0.5, TimeUnit::Milliseconds), 500));
    CHECK(near(seconds_to_unit(1, TimeUnit::Microseconds), 1e6));
    CHECK(near(unit_to_seconds(250, TimeUnit::Milliseconds), 0.25));
}

static void test_parser() {
    auto m = parse_key_values("hola mundo\n tiempo_ms=12.5\nn: 1024\ngflops = 85.2 GFLOP/s\nx=nan\ny=inf\nz=3abc\nn=2048\n");
    CHECK(m.size() == 3);
    CHECK(near(m["tiempo_ms"], 12.5));
    CHECK(near(m["n"], 2048));          // gana la última
    CHECK(near(m["gflops"], 85.2));
    CHECK(parse_key_values("").empty());
}

static void test_process(const char* self) {
    RunOptions o;
    o.argv = {self, "--child", "hola mundo", "a\"b", "c\\"};
    RunResult r = run_process(o);
    CHECK(r.started && r.exit_code == 0);
    CHECK(r.output.find("hola mundo|a\"b|c\\") != std::string::npos);   // argumentos intactos
    CHECK(r.output.find("valor=1.5") != std::string::npos);

    // Sin shell: los metacaracteres no se interpretan.
    o.argv = {self, "--child", "&& echo INYECTADO"};
    r = run_process(o);
    CHECK(r.output.find("&& echo INYECTADO") != std::string::npos);

    o.argv = {self, "--exit", "3"};
    r = run_process(o);
    CHECK(r.started && r.exit_code == 3);

    o.argv = {self, "--sleep"};
    o.timeout = std::chrono::milliseconds(300);
    r = run_process(o);
    CHECK(r.timed_out && r.wall_seconds < 5);

    o.argv = {self, "--flood"};
    o.timeout = std::chrono::seconds(30);
    o.max_output = 1000;
    r = run_process(o);
    CHECK(r.truncated && r.output.size() == 1000);

    o.argv = {"programa_que_no_existe_xyz"};
    r = run_process(o);
    CHECK(!r.started || r.exit_code != 0);
}

static void write_file(const std::filesystem::path& p, const std::string& text) {
    std::ofstream(p, std::ios::binary) << text;
}

static void test_compiler() {
    namespace fs = std::filesystem;
    CHECK(detect_language("a.c") == Language::C);
    CHECK(detect_language("a.CPP") == Language::Cpp);
    CHECK(detect_language("dir/k.cu") == Language::Cuda);
    CHECK(detect_language("a.py") == Language::Unknown);
    CHECK(!find_in_path("programa_que_no_existe_xyz").has_value());
    CHECK(default_flags("g++", Language::Cpp).size() == 2);

    fs::path dir = fs::temp_directory_path() / "chasqui_test_compiler";
    fs::remove_all(dir);
    fs::create_directories(dir);

    CompileOptions bad;
    bad.source = dir / "no_existe.cpp";
    CHECK(!compile(bad).ok);
    write_file(dir / "x.py", "print(1)");
    bad.source = dir / "x.py";
    CHECK(!compile(bad).ok);

    bool have_gpp = find_in_path("g++").has_value() || find_in_path("clang++").has_value();
    if (!have_gpp) { std::puts("(sin compilador de C++ en el PATH: se omiten las pruebas de compilación)"); fs::remove_all(dir); return; }

    write_file(dir / "ok.cpp",
               "#include <cstdio>\nint main(int argc, char** argv){ std::printf(\"tiempo_ms=%d\\n\", 40 + argc); return 0; }\n");
    CompileOptions o;
    o.source = dir / "ok.cpp";
    CompileResult r = compile(o);
    CHECK(r.ok);
    CHECK(fs::exists(r.output));
    CHECK(!r.command.empty());
    if (r.ok) {
        RunOptions run;
        run.argv = {r.output.string()};
        RunResult rr = run_process(run);
        CHECK(rr.exit_code == 0 && rr.output.find("tiempo_ms=41") != std::string::npos);
    }

    // Un error de sintaxis debe fallar y dejar el mensaje del compilador en el log.
    write_file(dir / "malo.cpp", "int main( { return 0 }\n");
    o.source = dir / "malo.cpp";
    r = compile(o);
    CHECK(!r.ok && !r.log.empty());

    // Los flags son argumentos, no comandos: un metacaracter no se ejecuta.
    o.source = dir / "ok.cpp";
    o.flags = {"-O1", "&& echo INYECTADO"};
    r = compile(o);
    CHECK(!r.ok);
    CHECK(r.log.find("INYECTADO") == std::string::npos || r.log.find("&&") != std::string::npos);

    // .cu sin nvcc debe dar un mensaje claro y no colgarse.
    write_file(dir / "k.cu", "int main(){return 0;}");
    CompileOptions cu;
    cu.source = dir / "k.cu";
    cu.compiler = "g++";
    CHECK(!compile(cu).ok);

    fs::remove_all(dir);
}

static void test_csv() {
    CHECK(csv_escapar("simple") == "simple");
    CHECK(csv_escapar("") == "");
    CHECK(csv_escapar("a,b") == "\"a,b\"");
    CHECK(csv_escapar("di \"hola\"") == "\"di \"\"hola\"\"\"");
    CHECK(csv_escapar("l1\nl2") == "\"l1\nl2\"");

    CHECK(csv_numero(1.5) == "1.5");
    CHECK(csv_numero(1024) == "1024");
    CHECK(csv_numero(-0.25) == "-0.25");
    CHECK(csv_numero(std::nan("")) == "");
    CHECK(csv_numero(INFINITY) == "");

    CsvWriter w({"n", "hilos", "nota"});
    w.agregar_fila({"1024", "4", "ok, rápido"});
    CHECK(w.str() == "n,hilos,nota\n1024,4,\"ok, rápido\"\n");
    CHECK(throws([&] { w.agregar_fila({"solo una"}); }));
    CHECK(throws([] { CsvWriter w2({}); }));
}

static void test_parametros() {
    CHECK(nombre_valido("n") && nombre_valido("_x1") && nombre_valido("hilos_max"));
    CHECK(!nombre_valido("") && !nombre_valido("1n") && !nombre_valido("a-b") && !nombre_valido("a b"));

    auto puntos = expandir({{"n", {256, 512}}, {"hilos", {1, 2, 4}}});
    CHECK(puntos.size() == 6);
    // El primer parámetro varía más lento.
    CHECK(puntos[0].at("n") == 256 && puntos[0].at("hilos") == 1);
    CHECK(puntos[2].at("n") == 256 && puntos[2].at("hilos") == 4);
    CHECK(puntos[3].at("n") == 512 && puntos[3].at("hilos") == 1);
    CHECK(puntos[5].at("n") == 512 && puntos[5].at("hilos") == 4);

    CHECK(expandir({}).size() == 1 && expandir({}).front().empty());
    CHECK(throws([] { expandir({{"n", {}}}); }));
    CHECK(throws([] { expandir({{"n", {1}}, {"n", {2}}}); }));
    CHECK(throws([] { expandir({{"1n", {1}}}); }));
    CHECK(throws([] { expandir({{"n", {NAN}}}); }));
    CHECK(throws([] { expandir({{"a", std::vector<double>(400, 1)}, {"b", std::vector<double>(400, 1)}}, 1000); }));

    Punto p{{"n", 1024}, {"hilos", 4}, {"alfa", 0.5}};
    CHECK(sustituir_plantilla("{n}", p) == "1024");
    CHECK(sustituir_plantilla("--n={n} -t {hilos}", p) == "--n=1024 -t 4");
    CHECK(sustituir_plantilla("{alfa}", p) == "0.5");
    CHECK(sustituir_plantilla("{{n}}", p) == "{n}");
    CHECK(sustituir_plantilla("sin llaves", p) == "sin llaves");
    CHECK(sustituir_plantilla("", p).empty());
    CHECK(throws([&] { sustituir_plantilla("{no_existe}", p); }));
    CHECK(throws([&] { sustituir_plantilla("{n", p); }));
    CHECK(throws([&] { sustituir_plantilla("n}", p); }));
    // Un valor con metacaracteres de shell queda como texto: nunca pasa por un shell.
    CHECK(sustituir_plantilla("a;b", p) == "a;b");
}

static void test_barrido(const char* self) {
    ConfigBarrido c;
    c.programa = self;
    c.args = {"--bench", "{n}", "{hilos}"};
    c.parametros = {{"n", {100, 200}}, {"hilos", {1, 2, 4}}};
    c.repeticiones = 2;
    c.calentamiento = 1;
    c.param_escala = "hilos";
    c.valor_base = 1;
    c.metricas = {{"rendimiento", "n/t"}, {"doble", "rendimiento*2"}};

    ResultadoBarrido r = ejecutar_barrido(c);
    CHECK(r.filas.size() == 6);
    CHECK(r.advertencias.empty());
    // Tiempo simulado: n/hilos/1000 s  ->  speedup = hilos y eficiencia = 1.
    const Fila& f = r.filas[2];  // n=100, hilos=4
    CHECK(f.error.empty() && f.tiempo_del_programa);
    CHECK(near(f.tiempo.median, 0.025));
    CHECK(near(f.t_base, 0.1) && near(f.speedup, 4) && near(f.eficiencia, 1));
    CHECK(near(f.metricas.at(0).second, 4000) && near(f.metricas.at(1).second, 8000));
    CHECK(f.claves.count("ops") == 1 && near(f.claves.at("ops").median, 10000));
    CHECK(near(r.filas[3].speedup, 1) && near(r.filas[5].speedup, 4));   // n=200

    std::string csv = barrido_a_csv(c, r);
    CHECK(csv.rfind("n,hilos,t_mediana_ms,t_media_ms,t_desv_ms,t_min_ms,t_max_ms,fuente_tiempo,ops,speedup,eficiencia,rendimiento,doble,error\n", 0) == 0);
    CHECK(csv.find("100,4,25,") != std::string::npos);   // 0.025 s = 25 ms
    CHECK(f.claves.count("n") == 0 && f.claves.count("speedup") == 0);   // los parámetros y lo reservado ganan
    CHECK(near(f.speedup, 4));                                            // no se pisó con el "speedup=999" del programa

    // Un punto que falla no detiene el barrido ni contamina a los demás.
    ConfigBarrido d = c;
    d.parametros = {{"n", {100}}, {"hilos", {1, 3, 4}}};
    r = ejecutar_barrido(d);
    CHECK(r.filas.size() == 3);
    CHECK(r.filas[0].error.empty() && !r.filas[1].error.empty() && r.filas[2].error.empty());
    CHECK(near(r.filas[2].speedup, 4));
    CHECK(barrido_a_csv(d, r).find("código de salida 1") != std::string::npos);

    // Sin baseline correcto: speedup vacío y aviso (no un error).
    ConfigBarrido e = c;
    e.parametros = {{"n", {100}}, {"hilos", {3, 1}}};   // hilos=3 falla; hilos=1 es el baseline y sí funciona
    e.valor_base = 3;                                    // el baseline falla
    r = ejecutar_barrido(e);
    CHECK(!r.advertencias.empty() && std::isnan(r.filas[1].speedup));

    // Si el programa no imprime la clave de tiempo se usa el tiempo de pared.
    ConfigBarrido g = c;
    g.clave_tiempo = "otra_clave";
    g.parametros = {{"n", {100}}, {"hilos", {1}}};
    r = ejecutar_barrido(g);
    CHECK(!r.filas[0].tiempo_del_programa && r.filas[0].tiempo.median > 0);

    // Configuraciones inválidas.
    auto malo = [&](auto cambio) { ConfigBarrido x = c; cambio(x); return throws([&] { validar(x); }); };
    CHECK(malo([](ConfigBarrido& x) { x.programa.clear(); }));
    CHECK(malo([](ConfigBarrido& x) { x.fuente = "a.cpp"; }));
    CHECK(malo([](ConfigBarrido& x) { x.args = {"{no_existe}"}; }));
    CHECK(malo([](ConfigBarrido& x) { x.repeticiones = 0; }));
    CHECK(malo([](ConfigBarrido& x) { x.param_escala = "nada"; }));
    CHECK(malo([](ConfigBarrido& x) { x.valor_base = 3; }));                   // 3 no está en los valores
    CHECK(malo([](ConfigBarrido& x) { x.metricas = {{"speedup", "1"}}; }));    // nombre reservado
    CHECK(malo([](ConfigBarrido& x) { x.metricas = {{"n", "1"}}; }));          // choca con un parámetro
    CHECK(malo([](ConfigBarrido& x) { x.metricas = {{"m", "1 +"}}; }));       // expresión inválida
}

static void test_variantes(const char* self) {
    ConfigBarrido c;
    c.programa = self;
    c.args = {"--bench", "{n}", "{hilos}"};
    c.parametros = {{"n", {100, 200}}, {"hilos", {1, 2, 4}}};
    c.repeticiones = 1;
    c.param_escala = "hilos";
    Variante sec, par;
    sec.nombre = "secuencial";
    sec.omite = {"hilos"};
    sec.args = std::vector<std::string>{"--bench", "{n}", "0.5"};   // tarda el doble que hilos=1
    par.nombre = "paralela";
    c.variantes = {sec, par};
    c.referencia = "secuencial";
    c.metricas = {{"razon", "t/t_base"}};

    CHECK(planificar(c).size() == 8);   // 2 secuenciales + 2x3 paralelas
    ResultadoBarrido r = ejecutar_barrido(c);
    CHECK(r.filas.size() == 8 && r.advertencias.empty());
    CHECK(r.filas[0].variante == "secuencial" && r.filas[0].punto.count("hilos") == 0);
    CHECK(near(r.filas[0].speedup, 1) && std::isnan(r.filas[0].eficiencia));
    const Fila& f = r.filas[4];          // paralela n=100 hilos=4
    CHECK(f.variante == "paralela" && near(f.speedup, 8) && near(f.eficiencia, 2) && near(f.t_base, 0.2));
    CHECK(near(r.filas[7].t_base, 0.4));                              // cada n con su base
    std::string csv = barrido_a_csv(c, r);
    CHECK(csv.rfind("variante,n,hilos,", 0) == 0);
    CHECK(csv.find("\nsecuencial,100,,200,") != std::string::npos);   // hilos queda vacío

    // Sin referencia: cada variante se compara consigo misma; la que no escala no tiene speedup.
    ConfigBarrido d = c;
    d.referencia.clear();
    d.metricas.clear();
    r = ejecutar_barrido(d);
    CHECK(r.advertencias.empty() && std::isnan(r.filas[0].speedup) && near(r.filas[4].speedup, 4));

    // Referencia sin escala (filas contra columnas): solo speedup.
    ConfigBarrido e = c;
    e.param_escala.clear();
    e.parametros = {{"n", {100}}, {"hilos", {4}}};
    e.variantes[0].omite.clear();
    e.variantes[0].args = std::vector<std::string>{"--bench", "{n}", "1"};
    r = ejecutar_barrido(e);
    CHECK(near(r.filas[1].speedup, 4) && near(r.filas[1].metricas.at(0).second, 0.25));
    CHECK(barrido_a_csv(e, r).find("eficiencia") == std::string::npos);

    auto malo = [&](auto cambio) { ConfigBarrido x = c; cambio(x); return throws([&] { validar(x); }); };
    CHECK(!malo([](ConfigBarrido&) {}));
    CHECK(malo([](ConfigBarrido& x) { x.referencia = "nada"; }));
    CHECK(malo([](ConfigBarrido& x) { x.variantes[1].nombre = "SECUENCIAL"; }));
    CHECK(malo([](ConfigBarrido& x) { x.variantes[1].nombre = "../x"; }));
    CHECK(malo([](ConfigBarrido& x) { x.variantes[0].omite = {"nada"}; }));
    CHECK(malo([](ConfigBarrido& x) { x.variantes[0].args.reset(); }));        // usaría {hilos}, que omite
    CHECK(malo([](ConfigBarrido& x) { x.parametros.push_back({"variante", {1}}); }));
}

static void test_experimentos() {
    const std::filesystem::path base = std::filesystem::path("C:/proyecto");
    Proyecto p = proyecto_desde_texto(R"({
        "nombre": "lab2", "fuente": "a.cpp", "repeticiones": 7,
        "experimentos": [
          { "nombre": "espacial", "parametros": {"n": [1]}, "args": ["{n}"],
            "variantes": { "filas": {}, "columnas": {"flags": ["-O1"]} }, "referencia": "filas" },
          { "nombre": "otro", "programa": "x", "repeticiones": 2 }
        ]})", base);
    CHECK(p.varios && p.nombre == "lab2" && p.experimentos.size() == 2);
    const ConfigBarrido& a = p.experimentos[0];
    CHECK(a.nombre == "espacial" && a.repeticiones == 7 && a.fuente == base / "a.cpp");
    CHECK(a.variantes.size() == 2 && a.variantes[0].nombre == "filas" && a.variantes[1].flags.has_value());
    CHECK(p.experimentos[1].fuente.empty() && p.experimentos[1].programa == "x" && p.experimentos[1].repeticiones == 2);

    auto mal = [&](const std::string& t) { return throws([&] { proyecto_desde_texto(t, base); }); };
    CHECK(mal(R"({"experimentos": []})"));
    CHECK(mal(R"({"experimentos": [{"programa":"x"}]})"));                                  // sin nombre
    CHECK(mal(R"({"experimentos": [{"nombre":"a","programa":"x"},{"nombre":"A","programa":"x"}]})"));
    CHECK(mal(R"({"experimentos": [{"nombre":"a","programa":"x","experimentos":[]}]})"));
    CHECK(mal(R"({"nombre":"../x", "experimentos": [{"nombre":"a","programa":"x"}]})"));
    CHECK(mal(R"({"programa":"x","variantes":{"a":{"typo":1}}})"));
}

static void test_proyecto() {
    namespace fs = std::filesystem;
    const fs::path base = fs::path("C:/proyecto");
    auto cargar = [&](const std::string& t) { return proyecto_desde_texto(t, base).experimentos.at(0); };

    ConfigBarrido c = cargar(R"({
        "nombre": "mi-prueba_1", "programa": "mi_programa", "args": ["{n}", "{hilos}"],
        "parametros": {"n": [512, 1024], "hilos": [1, 2, 4]},
        "repeticiones": 3, "calentamiento": 1, "timeout_s": 30, "unidad": "us",
        "escala": {"parametro": "hilos", "base": 1},
        "metricas": {"gflops": "2*n^3/t/1e9", "otra": "gflops/2"}
    })");
    CHECK(c.nombre == "mi-prueba_1" && c.programa == "mi_programa");
    CHECK(c.parametros.size() == 2 && c.parametros[0].nombre == "n" && c.parametros[1].nombre == "hilos");   // orden conservado
    CHECK(c.parametros[1].valores.size() == 3 && c.repeticiones == 3 && c.calentamiento == 1);
    CHECK(c.timeout.count() == 30 && c.unidad == TimeUnit::Microseconds);
    CHECK(c.param_escala == "hilos" && c.valor_base == 1);
    CHECK(c.metricas.size() == 2 && c.metricas[0].first == "gflops");
    CHECK(c.directorio_trabajo == base);

    // Las rutas relativas cuelgan de la carpeta del proyecto.
    ConfigBarrido d = cargar(R"({"fuente": "src/a.cpp"})");
    CHECK(d.fuente == base / "src/a.cpp");
    ConfigBarrido e = cargar(R"({"programa": "./bin/prueba"})");
    CHECK(e.programa.find("proyecto") != std::string::npos && e.programa.find("prueba") != std::string::npos);

    CHECK(throws([&] { cargar("{ no es json"); }));
    CHECK(throws([&] { cargar("[]"); }));
    CHECK(throws([&] { cargar("{}"); }));                                                // ni fuente ni programa
    CHECK(throws([&] { cargar(R"({"programa":"x","typo":1})"); }));                      // clave desconocida
    CHECK(throws([&] { cargar(R"({"programa":"x","repeticiones":"cinco"})"); }));        // tipo incorrecto
    CHECK(throws([&] { cargar(R"({"programa":"x","repeticiones":2.5})"); }));
    CHECK(throws([&] { cargar(R"({"programa":"x","parametros":{"n":[1,"a"]}})"); }));
    CHECK(throws([&] { cargar(R"({"programa":"x","parametros":{"n":5}})"); }));
    CHECK(throws([&] { cargar(R"({"programa":"x","unidad":"horas"})"); }));
    CHECK(throws([&] { cargar(R"({"programa":"x","nombre":"../escape"})"); }));          // nombre de archivo seguro
    CHECK(throws([&] { cargar(R"({"programa":"x","args":["{no_existe}"]})"); }));
    CHECK(throws([&] { cargar(R"({"programa":"x","escala":{"parametro":"hilos"}})"); }));
    CHECK(throws([&] { cargar(R"({"programa":"x","metricas":{"m":"1 +"}})"); }));
    CHECK(throws([&] { cargar(std::string(kMaxTamanoProyecto + 1, ' ')); }));
    CHECK(throws([&] { cargar(std::string(100000, '[') + std::string(100000, ']')); }));   // anidación profunda
}

static void test_leer_csv() {
    TablaCsv t = leer_csv("a,b\r\n1,\"x,\"\"y\"\"\"\n2,\n");
    CHECK(t.cabecera.size() == 2 && t.filas.size() == 2);
    CHECK(t.filas[0][1] == "x,\"y\"" && t.filas[1][1].empty());
    CHECK(leer_csv("a,b\n1,2").filas.size() == 1);
    CHECK(throws([] { leer_csv(""); }));
    CHECK(throws([] { leer_csv("a,b\n1\n"); }));
    CHECK(throws([] { leer_csv("a\n\"sin cerrar"); }));
}

static void test_informe() {
    namespace fs = std::filesystem;
    CHECK(texto_latex("Sₚ ≤ 2π & más_1") == "S$_p$ $\\leq$ 2$\\pi$ \\& más\\_1");
    CHECK(!fecha_de_hoy().empty());

    const fs::path dir = fs::temp_directory_path() / "chasqui_test_informe";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "curso");
    write_file(dir / "curso" / "r.csv", "variante,n,t,error\nfilas,10,1.5,\nfilas,20,3,\ncol,10,2.25,\ncol,20,9.123456,\n");
    write_file(dir / "curso" / "a.cpp", "int main() {}\n\\end{Verbatim}\n");
    write_file(dir / "curso" / "plantilla.json",
               R"({"portada":{"curso":"Curso A","docente":"D"},
                   "secciones":[{"id":"r","titulo":"Resultados"},{"id":"c","titulo":"Conclusiones"}]})");
    write_file(dir / "secreto.txt", "no debe leerse");

    auto generar = [&](const std::string& contenido, const std::string& portada = "{}") {
        write_file(dir / "curso" / "i.json", "{\"plantilla\":\"plantilla.json\",\"portada\":" + portada +
                                                 ",\"contenido\":" + contenido + "}");
        return generar_informe(dir / "curso" / "i.json", dir / "salida", OpcionesInforme{{}, {}, "hoy", {}});
    };

    ResultadoInforme r = generar(R"({"r":[
        "Texto con \\input{x} y $5",
        {"tipo":"tabla_csv","archivo":"r.csv","clave":"n","columnas":[
            {"de":"n","titulo":"N"},{"de":"t","titulo":"Filas","donde":{"variante":"filas"}},
            {"de":"t","titulo":"Col","donde":{"variante":"col"}}]},
        {"tipo":"grafica","archivo":"r.csv","x":"n","y":"t","series":"variante"},
        {"tipo":"codigo","archivo":"a.cpp"},
        {"tipo":"hardware"}]})", R"({"integrantes":["Ana","Luis"]})");
    std::ifstream in(r.tex, std::ios::binary);
    const std::string tex((std::istreambuf_iterator<char>(in)), {});
    auto tiene = [&](const char* s) { return tex.find(s) != std::string::npos; };
    CHECK(tiene("Curso A") && tiene("Docente\\par") && tiene("Ana") && tiene("hoy"));
    CHECK(tiene("\\textbackslash{}input\\{x\\}") && !tiene("\\input{x}"));
    CHECK(tiene("{}10 & 1.500 & 2.250") && tiene("{}20 & 3 & 9.123"));
    CHECK(tiene("(10,1.5)(20,3)") && tiene("\\addlegendentry{col}"));
    CHECK(tiene("\\VerbatimInput") && fs::exists(dir / "salida" / "cod1.txt"));
    CHECK(r.advertencias.size() == 1);   // "Conclusiones" sin contenido

    CHECK(throws([&] { generar(R"({"r":[{"tipo":"codigo","archivo":"../secreto.txt"}]})"); }));
    CHECK(throws([&] { generar(R"({"r":[{"tipo":"salida","archivo":")" + (dir / "secreto.txt").generic_string() + "\"}]}"); }));
    CHECK(throws([&] { generar(R"({"typo":["x"]})"); }));
    CHECK(throws([&] { generar(R"({"r":[{"tipo":"nada"}]})"); }));
    CHECK(throws([&] { generar(R"({"r":[{"tipo":"tabla_csv","archivo":"r.csv","clave":"n","columnas":[{"de":"t"}]}]})"); }));
    CHECK(throws([&] { generar(R"({"r":[{"tipo":"grafica","archivo":"r.csv","x":"n","y":"t"}]})"); }));   // falta series
    CHECK(throws([&] { generar(R"({"r":[{"tipo":"grafica","archivo":"r.csv","x":"zz","y":"t"}]})"); }));
    CHECK(throws([&] { generar(R"({"r":["x"]})", R"({"logo":"a.cpp"})"); }));   // no es una imagen
    fs::remove_all(dir, ec);
}

static void test_logos_y_caches() {
    namespace fs = std::filesystem;
    CHECK(catalogo_universidades().size() >= 19);
    for (const auto& u : catalogo_universidades()) CHECK(std::string_view(u.url).rfind("https://", 0) == 0);
    CHECK(buscar_universidades("catolica").size() >= 2);          // sin tildes
    CHECK(buscar_universidades("unsa").size() >= 1 && buscar_universidades("zzz").empty());

    const fs::path dir = fs::temp_directory_path() / "chasqui_test_logos";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    write_file(dir / "UNSA.png", "ya descargado");                // sin red: usa la copia local
    bool descargado = true;
    CHECK(obtener_logo("unsa", dir, &descargado) == dir / "UNSA.png" && !descargado);
    CHECK(throws([&] { obtener_logo("../x", dir); }));

    write_file(dir / "i.json", R"({"portada":{"logo":"uni:UNSA"},"secciones":[{"id":"a","titulo":"A","bloques":["x"]}]})");
    OpcionesInforme op;
    op.carpeta_logos = dir;
    ResultadoInforme r = generar_informe(dir / "i.json", dir / "salida", op);
    std::ifstream in(r.tex, std::ios::binary);
    const std::string tex((std::istreambuf_iterator<char>(in)), {});
    CHECK(tex.find("Universidad Nacional de San Agust") != std::string::npos);
    CHECK(tex.find("img1.png") != std::string::npos);
    fs::remove_all(dir, ec);

    CHECK(describir_cache({1, "datos", 32 * 1024, 8}) == "8 × 32 KiB");
    CHECK(describir_cache({3, "unificada", 16 * 1024 * 1024, 1}) == "16 MiB");
    const HardwareInfo hw = detect_hardware();
    CHECK(hw.physical_cores >= 1 && hw.physical_cores <= hw.logical_cores && !hw.caches.empty());
}

// Un número grande debe llegar entero al programa: atoi("1e+06") vale 1.
static void test_numeros_grandes() {
    auto arg = [](double v) { return sustituir_plantilla("{n}", Punto{{"n", v}}); };
    CHECK(arg(100000) == "100000");
    CHECK(arg(1000000) == "1000000");
    CHECK(arg(1e8) == "100000000");
    CHECK(arg(-200000) == "-200000");
    CHECK(arg(0.5) == "0.5");
    CHECK(arg(1e-7) == "0.0000001");
    CHECK(arg(1e20) == "100000000000000000000");
    CHECK(csv_numero(1000000) == "1000000" && csv_numero(2.5) == "2.5");
}

int main(int argc, char** argv) {
    // Modos auxiliares: el test se invoca a sí mismo como "programa hijo".
    if (argc > 1 && std::strcmp(argv[1], "--child") == 0) {
        for (int i = 2; i < argc; ++i) std::printf("%s%s", argv[i], i + 1 < argc ? "|" : "\n");
        std::puts("valor=1.5");
        return 0;
    }
    if (argc > 3 && std::strcmp(argv[1], "--bench") == 0) {
        double n = std::atof(argv[2]);
        double h = std::atof(argv[3]);
        if (h == 3) { std::fputs("simulando un fallo\n", stderr); return 1; }
        // Imprime también "n=" y "speedup=": no deben duplicar ni pisar las columnas del CSV.
        std::printf("tiempo_s = %.9f\nops=%g\nn=%g\nspeedup=999\n", n / h / 1000.0, n * n, n);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[1], "--exit") == 0) return std::atoi(argv[2]);
    if (argc > 1 && std::strcmp(argv[1], "--sleep") == 0) {
        for (;;) { volatile int x = 0; (void)x; }
    }
    if (argc > 1 && std::strcmp(argv[1], "--flood") == 0) {
        for (int i = 0; i < 20000; ++i) std::puts("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
        return 0;
    }

    test_expr();
    test_latex();
    test_stats_units();
    test_parser();
    test_process(argv[0]);
    test_compiler();
    test_csv();
    test_parametros();
    test_numeros_grandes();
    test_barrido(argv[0]);
    test_variantes(argv[0]);
    test_proyecto();
    test_experimentos();
    test_leer_csv();
    test_informe();
    test_logos_y_caches();

    std::printf("%d/%d comprobaciones correctas\n", g_total - g_failed, g_total);
    return g_failed == 0 ? 0 : 1;
}
