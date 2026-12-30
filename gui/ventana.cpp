#include "ventana.hpp"

#include "grafica.hpp"

#include "chasqui/compiler.hpp"
#include "chasqui/csv.hpp"
#include "chasqui/expr.hpp"
#include "chasqui/hardware.hpp"
#include "chasqui/informe.hpp"
#include "chasqui/logos.hpp"

#include <nlohmann/json.hpp>

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QAbstractItemModel>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QFrame>
#include <QFontDatabase>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;
using namespace chasqui;

namespace {

fs::path aRuta(const QString& s) { return fs::path(s.toStdU16String()); }
QString aTexto(const fs::path& p) { return QString::fromStdU16String(p.u16string()); }
QString q(const std::string& s) { return QString::fromStdString(s); }

std::string utf8(const fs::path& p) {
    const auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

std::string leerTodo(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("no se pudo leer " + utf8(p));
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

void escribirTodo(const fs::path& p, const std::string& texto) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary);
    out << texto;
    out.close();
    if (!out) throw std::runtime_error("no se pudo escribir " + utf8(p));
}

// Nombre de archivo admitido por el formato de proyecto.
std::string nombreSeguro(const fs::path& p) {
    std::string n;
    for (char c : utf8(p.stem()))
        n += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') ? c : '_';
    if (n.size() > 60) n.resize(60);
    return n.empty() ? "experimento" : n;
}

QString celda(const QTableWidget* t, int fila, int col) {
    const auto* item = t->item(fila, col);
    return item ? item->text().trimmed() : QString();
}

QWidget* tablaEditable(QTableWidget*& tabla, const QStringList& columnas, const char* nombre, const QString& agregar) {
    auto* caja = new QWidget;
    auto* v = new QVBoxLayout(caja);
    v->setContentsMargins(0, 0, 0, 0);
    tabla = new QTableWidget(0, static_cast<int>(columnas.size()));
    tabla->setObjectName(nombre);
    tabla->setHorizontalHeaderLabels(columnas);
    tabla->horizontalHeader()->setStretchLastSection(true);
    tabla->setColumnWidth(0, 190);
    tabla->verticalHeader()->setVisible(false);
    tabla->setMinimumHeight(130);
    v->addWidget(tabla);
    auto* h = new QHBoxLayout;
    auto* mas = new QPushButton(agregar);
    auto* menos = new QPushButton("Quitar la fila elegida");
    h->addWidget(mas);
    h->addWidget(menos);
    h->addStretch();
    v->addLayout(h);
    QTableWidget* t = tabla;
    QObject::connect(mas, &QPushButton::clicked, t, [t] {
        t->insertRow(t->rowCount());
        t->setCurrentCell(t->rowCount() - 1, 0);
        t->setItem(t->rowCount() - 1, 0, new QTableWidgetItem);
        t->editItem(t->item(t->rowCount() - 1, 0));
    });
    QObject::connect(menos, &QPushButton::clicked, t, [t] {
        if (t->currentRow() >= 0) t->removeRow(t->currentRow());
    });
    return caja;
}

QLineEdit* campo(QFormLayout* f, const QString& etiqueta, const char* nombre, const QString& ayuda = {}) {
    auto* e = new QLineEdit;
    e->setObjectName(nombre);
    e->setPlaceholderText(ayuda);
    f->addRow(etiqueta, e);
    return e;
}

QLabel* etiqueta(const QString& texto, const char* estilo) {
    auto* l = new QLabel(texto);
    l->setObjectName(estilo);
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    // Solo tamaños y marcos: los colores son los del sistema (claro u oscuro).
    const QString tipo(estilo);
    QFont f = l->font();
    if (tipo == "titulo" || tipo == "marca") {
        f.setPointSizeF(f.pointSizeF() * (tipo == "marca" ? 2.0 : 1.6));
        f.setBold(true);
        l->setFont(f);
    } else if (tipo == "plan" || tipo == "aviso") {
        l->setFrameShape(QFrame::StyledPanel);
        l->setMargin(8);
    }
    return l;
}

// Título y explicación que abren cada paso.
void encabezado(QVBoxLayout* v, const QString& titulo, const QString& explicacion) {
    v->addWidget(etiqueta(titulo, "titulo"));
    v->addWidget(etiqueta(explicacion, "explicacion"));
}

// Caja de texto con su rótulo y una frase de ayuda encima.
QPlainTextEdit* areaTexto(QVBoxLayout* v, const QString& rotulo, const char* nombre, const QString& ayuda, int alto) {
    auto* caja = new QGroupBox(rotulo);
    auto* c = new QVBoxLayout(caja);
    c->addWidget(etiqueta(ayuda, "nota"));
    auto* e = new QPlainTextEdit;
    e->setObjectName(nombre);
    e->setMinimumHeight(alto);
    e->setTabChangesFocus(true);
    c->addWidget(e);
    v->addWidget(caja);
    return e;
}

QPushButton* boton(const QString& texto, const char* nombre, bool principal = false) {
    auto* b = new QPushButton(texto);
    b->setObjectName(nombre);
    if (principal) {
        QFont f = b->font();
        f.setBold(true);
        b->setFont(f);
    }
    return b;
}

QPushButton* tarjeta(const QString& texto, const char* nombre, bool principal = false) {
    auto* b = boton(texto, nombre, principal);
    b->setMinimumHeight(58);
    return b;
}

QScrollArea* conDesplazamiento(QWidget* contenido) {
    auto* a = new QScrollArea;
    a->setWidgetResizable(true);
    a->setFrameShape(QFrame::NoFrame);
    a->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    a->setWidget(contenido);
    return a;
}

const char* const kEjemplo = R"CPP(// Ejemplo de Chasqui: aproxima pi repartiendo el trabajo entre varios hilos.
// Uso: ejemplo_pi <pasos> <hilos>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) { std::puts("uso: ejemplo_pi <pasos> <hilos>"); return 2; }
    const long long pasos = std::atoll(argv[1]);
    const int hilos = std::atoi(argv[2]);
    if (pasos < 1 || hilos < 1 || hilos > 256) return 2;

    const auto inicio = std::chrono::steady_clock::now();
    std::vector<double> parcial(static_cast<std::size_t>(hilos), 0.0);
    std::vector<std::thread> equipo;
    for (int h = 0; h < hilos; ++h)
        equipo.emplace_back([&, h] {
            double suma = 0;   // variable propia de cada hilo: no se estorban entre sí
            for (long long i = h; i < pasos; i += hilos) {
                const double x = (static_cast<double>(i) + 0.5) / static_cast<double>(pasos);
                suma += 4.0 / (1.0 + x * x);
            }
            parcial[static_cast<std::size_t>(h)] = suma;
        });
    for (auto& t : equipo) t.join();

    double pi = 0;
    for (double s : parcial) pi += s / static_cast<double>(pasos);
    const double segundos = std::chrono::duration<double>(std::chrono::steady_clock::now() - inicio).count();

    // Chasqui lee las líneas "clave=valor". "tiempo_s" es el tiempo que se compara.
    std::printf("tiempo_s=%.9f\npi=%.10f\n", segundos, pi);
}
)CPP";

const char* const kComoDebeSer =
    "Recibe sus valores como argumentos, en el mismo orden en que los pongas en el paso 2:\n"
    "    int n = std::atoi(argv[1]);      // primera fila\n"
    "    int hilos = std::atoi(argv[2]);  // segunda fila\n\n"
    "Y, al terminar, imprime cuánto tardó la parte que quieres medir (en segundos):\n"
    "    std::printf(\"tiempo_s=%f\\n\", segundos);\n\n"
    "Si no imprime nada, se mide el programa completo.";

// Lo escrito por la persona -> nombre de archivo válido (sin carpetas ni caracteres prohibidos).
QString limpiarNombre(QString n) {
    static const QRegularExpression prohibidos(R"([<>:"/\\|?*\x00-\x1f])");
    n = n.trimmed();
    if (n.endsWith(".pdf", Qt::CaseInsensitive)) n.chop(4);
    n.replace(prohibidos, "_");
    while (n.endsWith('.') || n.endsWith(' ')) n.chop(1);
    return n.left(100);
}

QString carpetaInformePorDefecto() {
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Chasqui";
}

// "Pregunta" en la primera línea, la respuesta debajo; una línea en blanco separa preguntas.
json leerPreguntas(const QString& texto) {
    json lista = json::array();
    static const QRegularExpression separador("\\n\\s*\\n");
    for (const QString& bloque : texto.split(separador, Qt::SkipEmptyParts)) {
        QStringList lineas = bloque.trimmed().split('\n');
        if (lineas.isEmpty() || lineas.first().isEmpty()) continue;
        const QString pregunta = lineas.takeFirst();
        lista.push_back({{"pregunta", pregunta.toStdString()}, {"respuesta", lineas.join('\n').toStdString()}});
    }
    return lista;
}

} // namespace

Ventana::Ventana() {
    setWindowTitle("Chasqui - informes de rendimiento");
    auto* central = new QWidget;
    auto* h = new QHBoxLayout(central);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);

    auto* lateral = new QWidget;
    lateral->setFixedWidth(210);
    auto* vl = new QVBoxLayout(lateral);
    vl->setContentsMargins(12, 20, 12, 12);
    vl->addWidget(etiqueta("Chasqui", "marca"));
    vl->addWidget(etiqueta("Mide tu código, entrega tu informe.", "lema"));
    vl->addSpacing(18);
    pasos_ = new QListWidget;
    pasos_->setObjectName("pasos");
    pasos_->addItems({"1.  Programa", "2.  Pruebas", "3.  Resultados", "4.  Informe", "Mi equipo"});
    for (int i = 0; i < pasos_->count(); ++i) pasos_->item(i)->setSizeHint(QSize(0, 38));
    vl->addWidget(pasos_, 1);
    h->addWidget(lateral);

    auto* derecha = new QWidget;
    auto* v = new QVBoxLayout(derecha);
    v->setContentsMargins(22, 16, 22, 14);

    // Lo que falte instalar se dice al abrir, no cuando ya falló algo.
    QStringList faltan;
    if (detect_compilers().empty()) faltan << "un compilador (g++)";
    if (!find_in_path("xelatex") && !find_in_path("lualatex")) faltan << "LaTeX (MiKTeX) para crear el PDF";
    if (!faltan.isEmpty()) {
        auto* fila = new QHBoxLayout;
        fila->addWidget(etiqueta("Falta instalar " + faltan.join(" y ") + ".", "aviso"), 1);
        auto* como = boton("Cómo instalarlo", "comoInstalar");
        fila->addWidget(como);
        v->addLayout(fila);
        connect(como, &QPushButton::clicked, this, [this] {
            QMessageBox::information(
                this, "Cómo instalar lo que falta",
                "Compilador g++:\n1. Instala MSYS2 (https://www.msys2.org).\n"
                "2. En su terminal ejecuta:  pacman -S mingw-w64-x86_64-gcc\n"
                "3. Añade C:\\msys64\\mingw64\\bin a la variable de entorno PATH.\n\n"
                "LaTeX:\nInstala MiKTeX (https://miktex.org/download).\n\n"
                "Después cierra Chasqui y vuelve a abrirlo.");
        });
    }

    paginas_ = new QStackedWidget;
    paginas_->setObjectName("paginas");
    // El orden debe coincidir con el enum Paso. Resultados e informe se crean antes de conectar
    // la vista previa porque esta escribe en ellos.
    QWidget* programa = crearPasoPrograma();
    QWidget* pruebas = crearPasoPruebas();
    QWidget* resultados = crearPasoResultados();
    QWidget* informe = crearPasoInforme();
    for (QWidget* w : {programa, pruebas, resultados, informe, crearPaginaEquipo()}) paginas_->addWidget(w);
    v->addWidget(paginas_, 1);

    auto* nav = new QHBoxLayout;
    atras_ = boton("Atrás", "atras");
    siguiente_ = boton("Siguiente", "siguiente", true);
    nav->addWidget(atras_);
    nav->addStretch();
    nav->addWidget(siguiente_);
    v->addLayout(nav);
    h->addWidget(derecha, 1);
    setCentralWidget(central);

    connect(pasos_, &QListWidget::currentRowChanged, this, [this](int i) {
        paginas_->setCurrentIndex(i);
        atras_->setVisible(i > PasoPrograma && i <= PasoInforme);
        siguiente_->setVisible(i < PasoInforme);
        actualizarPlan();
    });
    connect(atras_, &QPushButton::clicked, this, [this] { irAPaso(paginas_->currentIndex() - 1); });
    connect(siguiente_, &QPushButton::clicked, this, [this] {
        if (paginas_->currentIndex() == PasoPrograma && proyectoAbierto_.empty() && fuente_->text().trimmed().isEmpty()) {
            origen_->setText("Primero elige una de las tres opciones de arriba.");
            return;
        }
        irAPaso(paginas_->currentIndex() + 1);
    });

    irAPaso(PasoPrograma);
    resize(1100, 780);
}

void Ventana::irAPaso(int paso) { pasos_->setCurrentRow(std::clamp(paso, 0, static_cast<int>(PaginaEquipo))); }

Ventana::~Ventana() {
    cancelado_ = true;
    if (hilo_.joinable()) hilo_.join();
}

void Ventana::closeEvent(QCloseEvent* evento) {
    if (!ocupado_) {
        evento->accept();
        return;
    }
    // No se abandona un programa en marcha: se cancela y se cierra cuando termine.
    cancelado_ = true;
    cerrarAlTerminar_ = true;
    registrar("Cerrando en cuanto termine la ejecución actual...");
    evento->ignore();
}

// --- Páginas ----------------------------------------------------------------------------

QWidget* Ventana::crearPasoPrograma() {
    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(10);
    encabezado(v, "¿Qué programa quieres medir?",
               "Chasqui lo compila, lo ejecuta muchas veces y arma tu informe. Elige cómo empezar:");

    auto* ejemplo = tarjeta("Probar con un ejemplo\nRecorre todos los pasos con un programa ya hecho",
                            "ejemplo", true);
    auto* elegir = tarjeta("Elegir mi programa\nUn archivo .c, .cpp o .cu", "elegir");
    auto* abrir = tarjeta("Abrir un proyecto guardado\nUn archivo .json creado antes", "abrirProyecto");
    auto* carpeta = tarjeta("Abrir una carpeta\nBusca proyectos guardados dentro de ella", "abrirCarpeta");
    for (auto* b : {ejemplo, elegir, abrir, carpeta}) v->addWidget(b);

    cajaRecientes_ = new QGroupBox("Proyectos recientes");
    auto* vr = new QVBoxLayout(cajaRecientes_);
    recientes_ = new QListWidget;
    recientes_->setObjectName("recientes");
    recientes_->setMaximumHeight(150);
    vr->addWidget(recientes_);
    auto* olvidar = boton("Borrar la lista", "olvidarRecientes");
    auto* filaOlvidar = new QHBoxLayout;
    filaOlvidar->addWidget(olvidar);
    filaOlvidar->addStretch();
    vr->addLayout(filaOlvidar);
    v->addWidget(cajaRecientes_);
    connect(recientes_, &QListWidget::itemClicked, this,
            [this](QListWidgetItem* item) { abrirProyecto(item->data(Qt::UserRole).toString()); });
    connect(olvidar, &QPushButton::clicked, this, [this] {
        QSettings().remove("recientes");
        refrescarRecientes();
    });
    connect(carpeta, &QPushButton::clicked, this, [this] {
        const QString c = QFileDialog::getExistingDirectory(this, "Abrir carpeta");
        if (!c.isEmpty()) abrirCarpeta(c);
    });
    refrescarRecientes();

    auto* caja = new QGroupBox("Programa elegido");
    auto* vc = new QVBoxLayout(caja);
    fuente_ = new QLineEdit;
    fuente_->setObjectName("fuente");
    fuente_->setPlaceholderText("Todavía no has elegido ninguno");
    vc->addWidget(fuente_);
    origen_ = etiqueta("", "nota");
    origen_->setObjectName("nota");
    vc->addWidget(origen_);
    v->addWidget(caja);

    auto* ayuda = new QGroupBox("¿Cómo debe ser mi programa?");
    auto* va = new QVBoxLayout(ayuda);
    auto* texto = etiqueta(kComoDebeSer, "nota");
    texto->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    texto->setTextInteractionFlags(Qt::TextSelectableByMouse);
    va->addWidget(texto);
    v->addWidget(ayuda);
    v->addStretch();

    connect(ejemplo, &QPushButton::clicked, this, [this] {
        const QString documentos = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        cargarEjemplo(documentos + "/Chasqui/ejemplo");
    });
    connect(elegir, &QPushButton::clicked, this, [this] { elegirFuente(); });
    connect(abrir, &QPushButton::clicked, this, [this] {
        const QString a = QFileDialog::getOpenFileName(this, "Abrir proyecto", {}, "Proyectos (*.json)");
        if (!a.isEmpty()) abrirProyecto(a);
    });
    return conDesplazamiento(pagina);
}

QWidget* Ventana::crearPasoPruebas() {
    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(10);
    encabezado(v, "¿Qué quieres variar?",
               "Cada fila es un valor que tu programa recibe al ejecutarse, en el mismo orden. "
               "Chasqui probará todas las combinaciones.");

    auto* proyecto = new QHBoxLayout;
    avisoProyecto_ = etiqueta("", "aviso");
    volver_ = boton("Volver al formulario", "volver");
    proyecto->addWidget(avisoProyecto_, 1);
    proyecto->addWidget(volver_);
    v->addLayout(proyecto);
    avisoProyecto_->setVisible(false);
    volver_->setVisible(false);

    formulario_ = new QWidget;
    auto* vf = new QVBoxLayout(formulario_);
    vf->setContentsMargins(0, 0, 0, 0);
    vf->setSpacing(10);

    auto* variables = new QGroupBox("Variables");
    auto* vv = new QVBoxLayout(variables);
    vv->addWidget(etiqueta("Ejemplo:  nombre \"n\", valores \"1000, 2000\"   ·   nombre \"hilos\", valores \"1, 2, 4, 8\"",
                           "nota"));
    vv->addWidget(tablaEditable(parametros_, {"Nombre", "Valores que quieres probar (separados por comas)"},
                                "parametros", "+  Agregar variable"));
    vf->addWidget(variables);

    auto* versiones = new QGroupBox("Comparar versiones (opcional)");
    auto* vver = new QVBoxLayout(versiones);
    vver->addWidget(etiqueta(
        "Úsalo para comparar formas de resolver lo mismo: CPU y GPU, recorrer por filas o por columnas, "
        "secuencial y paralelo. Cada versión usa el programa del paso 1 y las opciones de arriba, salvo lo que "
        "completes en su fila. En «No usa» pon las variables que esa versión no recibe (p. ej. hilos, en la secuencial).",
        "nota"));
    vver->addWidget(tablaEditable(variantes_, {"Nombre", "Programa", "Flags", "Argumentos", "No usa"},
                                  "variantes", "+  Agregar versión"));
    for (auto [col, ancho] : {std::pair{0, 130}, {1, 230}, {2, 130}, {3, 150}})
        variantes_->setColumnWidth(col, ancho);
    variantes_->setMinimumHeight(110);
    variantes_->horizontalHeaderItem(1)->setToolTip("Otro programa para esta versión (vacío: el del paso 1)");
    variantes_->horizontalHeaderItem(2)->setToolTip("Flags de compilación propios (vacío: los de arriba)");
    variantes_->horizontalHeaderItem(3)->setToolTip("Argumentos propios (vacío: las variables en orden)");
    variantes_->horizontalHeaderItem(4)->setToolTip("Variables que esta versión no recibe, separadas por comas");
    auto* atajos = new QHBoxLayout;
    auto* cpuGpu = boton("+  CPU y GPU", "atajoCpuGpu");
    auto* filasColumnas = boton("+  Filas y columnas", "atajoFilasColumnas");
    auto* programaPropio = boton("Elegir programa de la fila...", "programaVariante");
    atajos->addWidget(cpuGpu);
    atajos->addWidget(filasColumnas);
    atajos->addWidget(programaPropio);
    atajos->addStretch();
    vver->addLayout(atajos);
    vf->addWidget(versiones);
    connect(cpuGpu, &QPushButton::clicked, this, [this] { agregarVariantes({"cpu", "gpu"}); });
    connect(filasColumnas, &QPushButton::clicked, this, [this] { agregarVariantes({"filas", "columnas"}); });
    connect(programaPropio, &QPushButton::clicked, this, [this] { elegirProgramaDeVariante(); });

    auto* medir = new QGroupBox("Cómo medir");
    auto* fm = new QFormLayout(medir);
    escala_ = new QComboBox;
    escala_->setObjectName("escala");
    escala_->setMinimumWidth(230);
    auto* filaEscala = new QHBoxLayout;
    filaEscala->addWidget(escala_);
    filaEscala->addWidget(etiqueta("Elige la de hilos o procesos para saber cuántas veces más rápido va.", "nota"), 1);
    fm->addRow("Calcular speedup según", filaEscala);
    referencia_ = new QComboBox;
    referencia_->setObjectName("referencia");
    referencia_->setMinimumWidth(230);
    auto* filaReferencia = new QHBoxLayout;
    filaReferencia->addWidget(referencia_);
    filaReferencia->addWidget(etiqueta("Solo si agregaste versiones: la más lenta o la de partida.", "nota"), 1);
    fm->addRow("Speedup respecto a", filaReferencia);
    repeticiones_ = new QSpinBox;
    repeticiones_->setObjectName("repeticiones");
    repeticiones_->setRange(1, 100000);
    repeticiones_->setValue(5);
    repeticiones_->setMinimumWidth(90);
    auto* filaReps = new QHBoxLayout;
    filaReps->addWidget(repeticiones_);
    filaReps->addWidget(etiqueta("veces cada prueba; se usa la mediana.", "nota"), 1);
    fm->addRow("Repetir", filaReps);
    vf->addWidget(medir);

    auto* verAvanzado = boton("Mostrar opciones avanzadas", "verAvanzado");
    verAvanzado->setCheckable(true);
    auto* filaAvanzado = new QHBoxLayout;
    filaAvanzado->addWidget(verAvanzado);
    filaAvanzado->addStretch();
    vf->addLayout(filaAvanzado);

    auto* avanzado = new QGroupBox("Opciones avanzadas");
    auto* fa = new QFormLayout(avanzado);
    args_ = campo(fa, "Argumentos", "args", "automáticos: las variables en orden; p. ej.  --n {n} --t {hilos}");
    flags_ = campo(fa, "Flags de compilación", "flags", "automáticos; p. ej.  -O2 -fopenmp");
    auto numero = [&](const QString& rotulo, QSpinBox*& s, const char* nombre, int min, int max, int valor) {
        s = new QSpinBox;
        s->setObjectName(nombre);
        s->setRange(min, max);
        s->setValue(valor);
        s->setMaximumWidth(130);
        fa->addRow(rotulo, s);
    };
    numero("Ejecuciones de calentamiento", calentamiento_, "calentamiento", 0, 100, 1);
    numero("Tiempo máximo por ejecución (s)", timeout_, "timeout", 1, 86400, 60);
    unidad_ = new QComboBox;
    unidad_->setObjectName("unidad");
    unidad_->addItems({"s", "ms", "us", "ns"});
    unidad_->setCurrentText("ms");
    unidad_->setMaximumWidth(130);
    fa->addRow("Unidad de tiempo", unidad_);
    base_ = campo(fa, "Valor base del speedup", "base", "automático: el primer valor de la variable");
    fa->addRow(etiqueta("Métricas propias: ecuaciones que usan las variables y  t  (tiempo en segundos). "
                        "Ejemplo:  gflops = 2*n^3/t/1e9", "nota"));
    fa->addRow(tablaEditable(metricas_, {"Nombre", "Ecuación"}, "metricas", "+  Agregar métrica"));
    auto* guardar = boton("Guardar como proyecto...", "guardarProyecto");
    auto* filaGuardar = new QHBoxLayout;
    filaGuardar->addWidget(guardar);
    filaGuardar->addStretch();
    fa->addRow(filaGuardar);
    avanzado->setVisible(false);
    vf->addWidget(avanzado);
    v->addWidget(formulario_);

    plan_ = etiqueta("", "plan");
    plan_->setObjectName("plan");
    v->addWidget(plan_);
    v->addStretch();

    connect(verAvanzado, &QPushButton::toggled, this, [verAvanzado, avanzado](bool abierto) {
        avanzado->setVisible(abierto);
        verAvanzado->setText(abierto ? "Ocultar opciones avanzadas" : "Mostrar opciones avanzadas");
    });
    connect(guardar, &QPushButton::clicked, this, [this] { guardarProyecto(); });
    connect(volver_, &QPushButton::clicked, this, [this] { volverAlFormulario(); });
    return conDesplazamiento(pagina);
}

QWidget* Ventana::crearPasoResultados() {
    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(10);
    encabezado(v, "Ejecuta las pruebas",
               "Antes de empezar verás qué se va a ejecutar. Cierra otros programas pesados para medir mejor.");
    planEjecutar_ = etiqueta("", "plan");
    planEjecutar_->setObjectName("plan");
    v->addWidget(planEjecutar_);

    auto* control = new QHBoxLayout;
    ejecutar_ = boton("Ejecutar pruebas", "ejecutar", true);
    cancelar_ = boton("Cancelar", "cancelar");
    cancelar_->setEnabled(false);
    progreso_ = new QProgressBar;
    progreso_->setValue(0);
    control->addWidget(ejecutar_);
    control->addWidget(cancelar_);
    control->addWidget(progreso_, 1);
    v->addLayout(control);

    auto* estado = new QHBoxLayout;
    estadoEjecucion_ = etiqueta("Todavía no has ejecutado las pruebas.", "nota");
    estadoEjecucion_->setObjectName("nota");
    abrirResultados_ = boton("Abrir carpeta de resultados", "abrirResultados");
    abrirResultados_->setVisible(false);
    estado->addWidget(estadoEjecucion_, 1);
    estado->addWidget(abrirResultados_);
    v->addLayout(estado);

    resultados_ = new QTabWidget;
    resultados_->setObjectName("resultados");
    registro_ = new QPlainTextEdit;
    registro_->setReadOnly(true);
    registro_->setMaximumBlockCount(5000);
    resultados_->addTab(registro_, "Detalle");
    v->addWidget(resultados_, 1);

    connect(ejecutar_, &QPushButton::clicked, this, [this] { ejecutar(); });
    connect(cancelar_, &QPushButton::clicked, this, [this] {
        cancelado_ = true;
        registrar("Cancelando: se detendrá al terminar el punto actual...");
    });
    connect(abrirResultados_, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(aTexto(carpetaResultados_))); });

    // Todo lo que cambia el plan actualiza las dos vistas previas.
    auto plan = [this] { actualizarPlan(); };
    auto variables = [this] {
        actualizarEscala();
        actualizarPlan();
    };
    connect(fuente_, &QLineEdit::textChanged, this, plan);
    connect(args_, &QLineEdit::textChanged, this, plan);
    connect(base_, &QLineEdit::textChanged, this, plan);
    connect(repeticiones_, &QSpinBox::valueChanged, this, plan);
    connect(calentamiento_, &QSpinBox::valueChanged, this, plan);
    connect(parametros_, &QTableWidget::cellChanged, this, variables);
    connect(parametros_->model(), &QAbstractItemModel::rowsRemoved, this, variables);
    connect(metricas_, &QTableWidget::cellChanged, this, plan);
    connect(escala_, &QComboBox::currentIndexChanged, this, plan);
    connect(escala_, &QComboBox::activated, this, [this] { escalaElegida_ = true; });
    connect(variantes_, &QTableWidget::cellChanged, this, [this] {
        actualizarReferencia();
        actualizarPlan();
    });
    connect(variantes_->model(), &QAbstractItemModel::rowsRemoved, this, [this] {
        actualizarReferencia();
        actualizarPlan();
    });
    connect(referencia_, &QComboBox::currentIndexChanged, this, plan);
    connect(referencia_, &QComboBox::activated, this, [this] { referenciaElegida_ = true; });
    actualizarEscala();
    actualizarReferencia();
    return pagina;
}

QWidget* Ventana::crearPasoInforme() {
    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    encabezado(v, "Crea tu informe",
               "Completa lo que quieras: lo que dejes vacío no aparece. Las tablas, las gráficas, tu código y "
               "los datos de tu equipo se ponen solos.");
    auto* partes = new QTabWidget;
    v->addWidget(partes, 1);

    // --- Portada
    auto* portada = new QWidget;
    auto* vp = new QVBoxLayout(portada);
    auto* datos = new QGroupBox("Datos de la portada");
    auto* f = new QFormLayout(datos);
    curso_ = campo(f, "Curso", "curso", "p. ej. Computación Paralela y Distribuida");
    laboratorio_ = campo(f, "Laboratorio", "laboratorio", "p. ej. Laboratorio 2");
    titulo_ = campo(f, "Título", "titulo", "p. ej. ¿La memoria importa?");
    integrantes_ = new QPlainTextEdit;
    integrantes_->setObjectName("integrantes");
    integrantes_->setPlaceholderText("Un nombre por línea");
    integrantes_->setFixedHeight(80);
    integrantes_->setTabChangesFocus(true);
    f->addRow("Integrantes", integrantes_);
    docente_ = campo(f, "Docente", "docente");
    semestre_ = campo(f, "Semestre", "semestre", "p. ej. 2026-2");
    vp->addWidget(datos);

    auto* uni = new QGroupBox("Logo de tu universidad");
    auto* hu = new QHBoxLayout(uni);
    auto* lista = new QVBoxLayout;
    buscador_ = new QLineEdit;
    buscador_->setObjectName("buscador");
    buscador_->setClearButtonEnabled(true);
    buscador_->setPlaceholderText("Escribe la sigla, el nombre o la ciudad...");
    universidades_ = new QListWidget;
    universidades_->setObjectName("universidades");
    universidades_->setMinimumHeight(150);
    lista->addWidget(buscador_);
    lista->addWidget(universidades_);
    auto* propio = new QHBoxLayout;
    logoPropio_ = new QLineEdit;
    logoPropio_->setObjectName("logoPropio");
    logoPropio_->setPlaceholderText("¿No está? Usa tu propia imagen");
    logoPropio_->setClearButtonEnabled(true);
    auto* elegirImagen = boton("Elegir imagen...", "elegirImagen");
    propio->addWidget(logoPropio_);
    propio->addWidget(elegirImagen);
    lista->addLayout(propio);
    hu->addLayout(lista, 1);
    auto* vista = new QVBoxLayout;
    vistaLogo_ = new QLabel("Sin logo");
    vistaLogo_->setObjectName("vistaLogo");
    vistaLogo_->setAlignment(Qt::AlignCenter);
    vistaLogo_->setFixedSize(180, 160);
    vistaLogo_->setFrameShape(QFrame::StyledPanel);
    auto* ver = boton("Ver logo", "verLogo");
    ver->setToolTip("Descarga el logo elegido desde internet");
    vista->addWidget(vistaLogo_);
    vista->addWidget(ver);
    vista->addStretch();
    hu->addLayout(vista);
    vp->addWidget(uni);
    vp->addStretch();
    partes->addTab(conDesplazamiento(portada), "Portada");

    // --- Textos
    auto* textos = new QWidget;
    auto* vt = new QVBoxLayout(textos);
    introduccion_ = areaTexto(vt, "Introducción", "introduccion",
                              "¿De qué trata? Las líneas que empiezan con \"- \" forman una lista.", 80);
    desarrollo_ = areaTexto(vt, "Desarrollo", "desarrollo", "¿Cómo resolviste el problema y cómo lo paralelizaste?", 80);
    preguntas_ = areaTexto(vt, "Preguntas", "preguntas",
                           "La pregunta en una línea y la respuesta debajo. Deja una línea en blanco entre preguntas.", 110);
    conclusiones_ = areaTexto(vt, "Conclusiones", "conclusiones", "¿Qué aprendiste de los resultados?", 80);
    vt->addStretch();
    partes->addTab(conDesplazamiento(textos), "Textos");

    // --- Avanzado
    auto* avanzado = new QWidget;
    auto* va = new QVBoxLayout(avanzado);
    auto* archivo = new QGroupBox("Usar un informe escrito a mano (.json)");
    auto* vx = new QVBoxLayout(archivo);
    vx->addWidget(etiqueta("Si eliges un archivo, se usa en lugar de lo escrito en Portada y Textos.", "nota"));
    auto* externo = new QHBoxLayout;
    informeExterno_ = new QLineEdit;
    informeExterno_->setObjectName("informeExterno");
    informeExterno_->setReadOnly(true);
    auto* abrir = boton("Abrir informe...", "abrirInforme");
    auto* quitar = boton("Quitar", "quitarInforme");
    externo->addWidget(informeExterno_);
    externo->addWidget(abrir);
    externo->addWidget(quitar);
    vx->addLayout(externo);
    va->addWidget(archivo);
    compilarPdf_ = new QCheckBox("Compilar el PDF (si lo desmarcas, solo se genera el archivo LaTeX)");
    compilarPdf_->setObjectName("compilarPdf");
    compilarPdf_->setChecked(true);
    va->addWidget(compilarPdf_);
    va->addStretch();
    partes->addTab(avanzado, "Avanzado");

    auto* destino = new QGroupBox("¿Dónde guardar el informe?");
    auto* fd = new QFormLayout(destino);
    auto* filaCarpeta = new QHBoxLayout;
    carpetaInforme_ = new QLineEdit;
    carpetaInforme_->setObjectName("carpetaInforme");
    carpetaInforme_->setReadOnly(true);
    carpetaInforme_->setText(QDir::toNativeSeparators(
        QSettings().value("informe/carpeta", carpetaInformePorDefecto()).toString()));
    auto* elegirCarpeta = boton("Elegir carpeta...", "elegirCarpeta");
    filaCarpeta->addWidget(carpetaInforme_);
    filaCarpeta->addWidget(elegirCarpeta);
    fd->addRow("Carpeta", filaCarpeta);
    nombreInforme_ = campo(fd, "Nombre del archivo", "nombreInforme", "automático, según el laboratorio");
    v->addWidget(destino);

    auto* control = new QHBoxLayout;
    generar_ = boton("Crear mi informe (PDF)", "generar", true);
    abrirPdf_ = boton("Abrir PDF", "abrirPdf");
    abrirPdf_->setEnabled(false);
    estadoInforme_ = etiqueta("", "nota");
    estadoInforme_->setObjectName("estadoInforme");
    estadoInforme_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    control->addWidget(generar_);
    control->addWidget(abrirPdf_);
    abrirCarpetaInforme_ = boton("Abrir carpeta", "abrirCarpetaInforme");
    abrirCarpetaInforme_->setEnabled(false);
    control->addWidget(abrirCarpetaInforme_);
    control->addWidget(estadoInforme_, 1);
    v->addLayout(control);

    connect(universidades_, &QListWidget::currentItemChanged, this, [this] {
        // Si el logo ya se descargó antes, se muestra sin volver a pedirlo.
        const QString logo = logoElegido();
        vistaLogo_->setText(logo.isEmpty() ? "Sin logo" : "Pulsa «Ver logo»");
        if (!logo.startsWith("uni:")) return;
        for (const char* ext : {".png", ".jpg"}) {
            const fs::path p = carpeta_logos_por_defecto() / (logo.mid(4).toStdString() + ext);
            if (fs::exists(p)) mostrarImagenLogo(p);
        }
    });
    filtrarUniversidades({});
    connect(buscador_, &QLineEdit::textChanged, this, [this](const QString& t) { filtrarUniversidades(t); });
    connect(elegirImagen, &QPushButton::clicked, this, [this] {
        const QString a = QFileDialog::getOpenFileName(this, "Elegir logo", {}, "Imágenes (*.png *.jpg *.jpeg *.pdf)");
        if (a.isEmpty()) return;
        logoPropio_->setText(a);
        mostrarImagenLogo(aRuta(a));
    });
    connect(ver, &QPushButton::clicked, this, [this] { verLogo(); });
    connect(abrir, &QPushButton::clicked, this, [this] { abrirInforme(); });
    connect(quitar, &QPushButton::clicked, this, [this] { informeExterno_->clear(); });
    connect(generar_, &QPushButton::clicked, this, [this] { generarInforme(); });
    connect(elegirCarpeta, &QPushButton::clicked, this, [this] { elegirCarpetaInforme(); });
    connect(abrirCarpetaInforme_, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(carpetaInforme_->text()));
    });
    connect(laboratorio_, &QLineEdit::textChanged, this, [this](const QString& lab) {
        const QString n = limpiarNombre(lab);
        nombreInforme_->setPlaceholderText(n.isEmpty() ? "automático, según el laboratorio"
                                                       : "automático: Informe - " + n);
    });
    connect(abrirPdf_, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(aTexto(pdf_))); });
    return pagina;
}

QWidget* Ventana::crearPaginaEquipo() {
    const HardwareInfo hw = detect_hardware();
    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);
    v->setContentsMargins(0, 0, 8, 0);
    encabezado(v, "Mi equipo", "Estos datos aparecen en la sección \"Entorno de ejecución\" del informe.");
    auto* caja = new QGroupBox("Hardware");
    auto* f = new QFormLayout(caja);
    auto fila = [&](const QString& nombre, const QString& valor) {
        auto* l = new QLabel(valor);
        l->setTextFormat(Qt::PlainText);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        f->addRow(nombre + ":", l);
    };
    fila("Sistema operativo", q(hw.os));
    fila("Procesador", q(hw.cpu_model));
    if (hw.physical_cores) fila("Núcleos físicos", QString::number(hw.physical_cores));
    fila("Procesadores lógicos", QString::number(hw.logical_cores));
    for (const auto& c : hw.caches)
        fila(QString("Caché L%1 (%2)").arg(c.nivel).arg(q(c.tipo)), q(describir_cache(c)));
    fila("Memoria RAM", QString::number(static_cast<double>(hw.ram_bytes) / (1024.0 * 1024 * 1024), 'f', 1) + " GiB");
    if (hw.gpus.empty()) fila("GPU", "no se detectó NVIDIA (nvidia-smi)");
    for (const auto& g : hw.gpus) fila("GPU", q(g));
    v->addWidget(caja);
    v->addStretch();
    return conDesplazamiento(pagina);
}

// --- Vista previa ------------------------------------------------------------------------

void Ventana::actualizarEscala() {
    const QString actual = escala_->currentData().toString();
    const QSignalBlocker sinSenales(escala_);
    escala_->clear();
    escala_->addItem("No calcular speedup", QString());
    for (int i = 0; i < parametros_->rowCount(); ++i) {
        const QString n = celda(parametros_, i, 0);
        if (!n.isEmpty()) escala_->addItem(n, n);
    }
    int elegido = escala_->findData(actual);
    if (!escalaElegida_) {   // nombres habituales: se eligen solos
        for (const char* n : {"hilos", "threads", "procesos", "p"}) {
            const int i = escala_->findData(QString(n));
            if (i >= 0) {
                elegido = i;
                break;
            }
        }
    }
    escala_->setCurrentIndex(std::max(elegido, 0));
}

void Ventana::actualizarReferencia() {
    const QString actual = referencia_->currentData().toString();
    const QSignalBlocker sinSenales(referencia_);
    referencia_->clear();
    referencia_->addItem("La misma versión con el valor base", QString());
    for (int i = 0; i < variantes_->rowCount(); ++i) {
        const QString n = celda(variantes_, i, 0);
        if (!n.isEmpty()) referencia_->addItem(n, n);
    }
    int elegido = referencia_->findData(actual);
    // Al agregar versiones, la primera queda de referencia salvo que la persona elija otra cosa.
    if (!referenciaElegida_ && referencia_->count() > 1) elegido = 1;
    referencia_->setCurrentIndex(std::max(elegido, 0));
    referencia_->setEnabled(referencia_->count() > 1);
}

void Ventana::agregarVariantes(const QStringList& nombres) {
    for (const QString& n : nombres) {
        bool existe = false;
        for (int i = 0; i < variantes_->rowCount(); ++i) existe = existe || celda(variantes_, i, 0) == n;
        if (existe) continue;
        const int i = variantes_->rowCount();
        variantes_->insertRow(i);
        variantes_->setItem(i, 0, new QTableWidgetItem(n));
    }
    actualizarReferencia();
    actualizarPlan();
}

void Ventana::elegirProgramaDeVariante() {
    const int fila = variantes_->currentRow();
    if (fila < 0) {
        error("Primero elige la fila de la versión en la tabla.");
        return;
    }
    const QString a = QFileDialog::getOpenFileName(this, "Programa de la versión", {}, "Código (*.c *.cpp *.cc *.cxx *.cu)");
    if (a.isEmpty()) return;
    if (!variantes_->item(fila, 1)) variantes_->setItem(fila, 1, new QTableWidgetItem);
    variantes_->item(fila, 1)->setText(a);
}

void Ventana::actualizarPlan() {
    if (!plan_ || !planEjecutar_) return;
    QString texto;
    try {
        if (proyectoAbierto_.empty() && fuente_->text().trimmed().isEmpty()) {
            texto = "Primero elige un programa en el paso 1.";
        } else {
            fs::path carpeta;
            const Proyecto p = proyectoActual(carpeta);
            std::size_t combinaciones = 0, ejecuciones = 0;
            for (const auto& c : p.experimentos) {
                const std::size_t n = planificar(c).size();
                combinaciones += n;
                ejecuciones += n * static_cast<std::size_t>(c.repeticiones + c.calentamiento);
            }
            const ConfigBarrido& c = p.experimentos.front();
            const ConfigBarrido e = config_de_variante(c, 0);
            QString orden = e.fuente.empty() ? q(e.programa) : aTexto(e.fuente.stem());
            const Punto primero = planificar(c).front().punto;
            for (const auto& a : e.args) orden += " " + q(sustituir_plantilla(a, primero));
            texto = QString("La primera prueba será:   %1\n%2 combinaciones · %3 ejecuciones en total")
                        .arg(orden)
                        .arg(combinaciones)
                        .arg(ejecuciones);
        }
    } catch (const std::exception& ex) {
        texto = "Revisa el paso 2: " + q(ex.what());
    }
    plan_->setText(texto);
    planEjecutar_->setText(texto);
}

// --- Proyecto ---------------------------------------------------------------------------

std::string Ventana::proyectoDelFormulario() const {
    const fs::path fuente = aRuta(fuente_->text().trimmed());
    if (fuente.empty()) throw std::invalid_argument("elija el programa (.c, .cpp o .cu)");

    json j;
    j["nombre"] = nombreSeguro(fuente);
    j["fuente"] = utf8(fuente.filename());
    auto trocear = [](const QString& s) {
        json lista = json::array();
        for (const QString& t : QProcess::splitCommand(s)) lista.push_back(t.toStdString());
        return lista;
    };
    if (!flags_->text().trimmed().isEmpty()) j["flags"] = trocear(flags_->text());
    json parametros = json::object();
    static const QRegularExpression separador("[,;\\s]+");
    for (int i = 0; i < parametros_->rowCount(); ++i) {
        const std::string nombre = celda(parametros_, i, 0).toStdString();
        const QString valores = celda(parametros_, i, 1);
        if (nombre.empty() && valores.isEmpty()) continue;
        if (parametros.contains(nombre)) throw std::invalid_argument("parámetro repetido: " + nombre);
        json lista = json::array();
        for (const QString& v : valores.split(separador, Qt::SkipEmptyParts))
            lista.push_back(Expression::parse(v.toStdString()).evaluate({}));
        parametros[nombre] = lista;
    }
    j["parametros"] = parametros;
    // Sin argumentos escritos a mano, cada variable se pasa en el orden de la tabla.
    if (args_->text().trimmed().isEmpty()) {
        json automaticos = json::array();
        for (auto it = parametros.begin(); it != parametros.end(); ++it) automaticos.push_back("{" + it.key() + "}");
        j["args"] = automaticos;
    } else {
        j["args"] = trocear(args_->text());
    }

    // Versiones: lo que se deja en blanco se hereda de arriba.
    json versiones = json::object();
    const fs::path carpetaFuente = fs::absolute(fuente).parent_path();
    for (int i = 0; i < variantes_->rowCount(); ++i) {
        const std::string nombre = celda(variantes_, i, 0).toStdString();
        const QString programa = celda(variantes_, i, 1), flags = celda(variantes_, i, 2),
                      args = celda(variantes_, i, 3), omite = celda(variantes_, i, 4);
        if (nombre.empty() && programa.isEmpty() && flags.isEmpty() && args.isEmpty() && omite.isEmpty()) continue;
        if (nombre.empty()) throw std::invalid_argument("hay una versión sin nombre");
        if (versiones.contains(nombre)) throw std::invalid_argument("versión repetida: " + nombre);
        json v = json::object();
        bool otroLenguaje = false;
        if (!programa.isEmpty()) {
            const fs::path propio = fs::absolute(aRuta(programa));
            v["fuente"] = fs::equivalent(propio.parent_path(), carpetaFuente) ? utf8(propio.filename()) : utf8(propio);
            otroLenguaje = propio.extension() != fuente.extension();
        }
        if (!flags.isEmpty()) v["flags"] = trocear(flags);
        else if (otroLenguaje) v["flags"] = json::array();   // otro compilador: sus flags por defecto
        json omitidas = json::array();
        for (const QString& o : omite.split(separador, Qt::SkipEmptyParts)) omitidas.push_back(o.toStdString());
        if (!omitidas.empty()) v["omite"] = omitidas;
        if (!args.isEmpty()) {
            v["args"] = trocear(args);
        } else if (!omitidas.empty() && args_->text().trimmed().isEmpty()) {
            json propios = json::array();   // los automáticos, sin lo que esta versión no usa
            for (auto it = parametros.begin(); it != parametros.end(); ++it)
                if (std::find(omitidas.begin(), omitidas.end(), it.key()) == omitidas.end())
                    propios.push_back("{" + it.key() + "}");
            v["args"] = propios;
        }
        versiones[nombre] = v;
    }
    if (!versiones.empty()) {
        j["variantes"] = versiones;
        const std::string ref = referencia_->currentData().toString().toStdString();
        if (!ref.empty() && versiones.contains(ref)) j["referencia"] = ref;
    }
    j["repeticiones"] = repeticiones_->value();
    j["calentamiento"] = calentamiento_->value();
    j["timeout_s"] = timeout_->value();
    j["unidad"] = unidad_->currentText().toStdString();

    const std::string escala = escala_->currentData().toString().toStdString();
    if (!escala.empty() && parametros.contains(escala) && !parametros[escala].empty()) {
        const double base = base_->text().trimmed().isEmpty()
                                ? parametros[escala].front().get<double>()
                                : Expression::parse(base_->text().toStdString()).evaluate({});
        j["escala"] = {{"parametro", escala}, {"base", base}};
    }

    json metricas = json::object();
    for (int i = 0; i < metricas_->rowCount(); ++i) {
        const std::string nombre = celda(metricas_, i, 0).toStdString();
        const std::string ecuacion = celda(metricas_, i, 1).toStdString();
        if (nombre.empty() && ecuacion.empty()) continue;
        if (metricas.contains(nombre)) throw std::invalid_argument("métrica repetida: " + nombre);
        metricas[nombre] = ecuacion;
    }
    if (!metricas.empty()) j["metricas"] = metricas;
    return j.dump(2) + "\n";
}

Proyecto Ventana::proyectoActual(fs::path& carpeta) const {
    if (!proyectoAbierto_.empty()) {
        carpeta = proyectoAbierto_.parent_path();
        return cargar_proyecto(proyectoAbierto_);
    }
    const std::string texto = proyectoDelFormulario();
    carpeta = fs::absolute(aRuta(fuente_->text().trimmed())).parent_path();
    return proyecto_desde_texto(texto, carpeta);
}

void Ventana::elegirFuente() {
    const QString a = QFileDialog::getOpenFileName(this, "Elegir programa", {}, "Código (*.c *.cpp *.cc *.cxx *.cu)");
    if (a.isEmpty()) return;
    if (!proyectoAbierto_.empty()) volverAlFormulario();
    fuente_->setText(a);
    origen_->setText("Listo. Pulsa «Siguiente» para decir qué quieres variar.");
}

bool Ventana::cargarEjemplo(const QString& carpeta) {
    try {
        const fs::path fuente = aRuta(carpeta) / "ejemplo_pi.cpp";
        if (!fs::exists(fuente)) escribirTodo(fuente, kEjemplo);
        if (!proyectoAbierto_.empty()) volverAlFormulario();

        parametros_->setRowCount(0);
        metricas_->setRowCount(0);
        variantes_->setRowCount(0);
        escalaElegida_ = false;
        referenciaElegida_ = false;
        auto variable = [&](const QString& nombre, const QString& valores) {
            const int i = parametros_->rowCount();
            parametros_->insertRow(i);
            parametros_->setItem(i, 0, new QTableWidgetItem(nombre));
            parametros_->setItem(i, 1, new QTableWidgetItem(valores));
        };
        fuente_->setText(aTexto(fuente));
        args_->clear();
        base_->clear();
        flags_->setText("-O2 -std=c++17 -pthread");
        variable("pasos", "10000000, 40000000");
        variable("hilos", "1, 2, 4, 8");
        repeticiones_->setValue(3);

        // Textos de muestra, solo donde no haya nada escrito.
        auto proponer = [](QLineEdit* e, const QString& t) { if (e->text().isEmpty()) e->setText(t); };
        auto proponerTexto = [](QPlainTextEdit* e, const QString& t) { if (e->toPlainText().isEmpty()) e->setPlainText(t); };
        proponer(curso_, "Computación Paralela y Distribuida");
        proponer(laboratorio_, "Ejemplo");
        proponer(titulo_, "Cálculo de π con varios hilos");
        proponerTexto(integrantes_, "Tu nombre");
        proponerTexto(introduccion_, "Se aproxima π con el método del punto medio y se mide cuánto mejora al usar más hilos.");
        proponerTexto(preguntas_, "¿El speedup crece igual que la cantidad de hilos?\nEscribe aquí tu respuesta.");

        origen_->setText("Ejemplo cargado en " + aTexto(fuente) + ". Puedes abrirlo y modificarlo.");
        irAPaso(PasoPruebas);
        return true;
    } catch (const std::exception& e) {
        error(q(e.what()));
        return false;
    }
}

void Ventana::recordarProyecto(const fs::path& archivo) {
    QSettings ajustes;
    const QString ruta = aTexto(fs::absolute(archivo));
    QStringList lista = ajustes.value("recientes").toStringList();
    lista.removeAll(ruta);
    lista.prepend(ruta);
    while (lista.size() > 8) lista.removeLast();
    ajustes.setValue("recientes", lista);
    refrescarRecientes();
}

void Ventana::refrescarRecientes() {
    if (!recientes_) return;
    QSettings ajustes;
    QStringList vigentes;
    recientes_->clear();
    for (const QString& ruta : ajustes.value("recientes").toStringList()) {
        std::error_code ec;
        if (!fs::is_regular_file(aRuta(ruta), ec)) continue;   // el archivo ya no existe
        vigentes << ruta;
        const fs::path r = aRuta(ruta);
        auto* item = new QListWidgetItem(aTexto(r.filename()) + "    —    " + aTexto(r.parent_path()), recientes_);
        item->setData(Qt::UserRole, ruta);
        item->setToolTip(ruta);
    }
    ajustes.setValue("recientes", vigentes);
    cajaRecientes_->setVisible(!vigentes.isEmpty());
}

bool Ventana::abrirCarpeta(const QString& carpeta) {
    std::error_code ec;
    QStringList validos;
    for (const auto& e : fs::directory_iterator(aRuta(carpeta), ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".json") continue;
        if (e.file_size() > kMaxTamanoProyecto) continue;
        try {
            cargar_proyecto(e.path());   // solo cuentan los archivos que son proyectos de verdad
            validos << aTexto(e.path());
        } catch (const std::exception&) {
        }
    }
    if (ec) {
        error("No se pudo leer la carpeta " + carpeta);
        return false;
    }
    validos.sort();
    if (validos.isEmpty()) {
        error("En esa carpeta no hay proyectos de Chasqui (archivos .json).");
        return false;
    }
    QString elegido = validos.front();
    if (validos.size() > 1) {
        QStringList nombres;
        for (const QString& v : validos) nombres << aTexto(aRuta(v).filename());
        bool ok = false;
        const QString nombre = QInputDialog::getItem(this, "Abrir carpeta", "Proyecto a abrir:", nombres, 0, false, &ok);
        if (!ok) return false;
        elegido = validos.at(nombres.indexOf(nombre));
    }
    return abrirProyecto(elegido);
}

bool Ventana::abrirProyecto(const QString& archivo) {
    try {
        const fs::path ruta = fs::absolute(aRuta(archivo));
        const Proyecto p = cargar_proyecto(ruta);
        proyectoAbierto_ = ruta;
        formulario_->setVisible(false);
        volver_->setVisible(true);
        avisoProyecto_->setText(QString("Abriste el proyecto %1 (%2 experimento(s)): se ejecuta tal como está escrito.")
                                    .arg(aTexto(ruta.filename()))
                                    .arg(p.experimentos.size()));
        avisoProyecto_->setVisible(true);
        fuente_->setEnabled(false);
        origen_->setText("Proyecto abierto: " + aTexto(ruta));
        const fs::path informe = ruta.parent_path() / (p.nombre + ".informe_gui.json");
        if (fs::exists(informe)) restaurarInforme(informe);
        recordarProyecto(ruta);
        irAPaso(PasoResultados);
        actualizarPlan();
        return true;
    } catch (const std::exception& e) {
        error(q(e.what()));
        return false;
    }
}

void Ventana::volverAlFormulario() {
    proyectoAbierto_.clear();
    formulario_->setVisible(true);
    volver_->setVisible(false);
    avisoProyecto_->setVisible(false);
    fuente_->setEnabled(true);
    origen_->clear();
    actualizarPlan();
}

void Ventana::guardarProyecto() {
    try {
        if (!proyectoAbierto_.empty()) throw std::invalid_argument("el proyecto abierto ya está en un archivo");
        fs::path carpeta;
        proyectoActual(carpeta);   // valida antes de guardar
        const std::string texto = proyectoDelFormulario();
        const QString sugerido = aTexto(carpeta / (nombreSeguro(aRuta(fuente_->text())) + ".json"));
        const QString a = QFileDialog::getSaveFileName(this, "Guardar proyecto", sugerido, "Proyectos (*.json)");
        if (a.isEmpty()) return;
        // Las rutas del proyecto son relativas: debe quedar junto al programa.
        if (!fs::equivalent(aRuta(a).parent_path(), carpeta))
            throw std::invalid_argument("guarde el proyecto en la misma carpeta que el programa");
        escribirTodo(aRuta(a), texto);
        recordarProyecto(aRuta(a));
        registrar("Proyecto guardado en " + a);
    } catch (const std::exception& e) {
        error(q(e.what()));
    }
}

void Ventana::ejecutar() {
    if (ocupado_) return;
    Proyecto p;
    fs::path carpeta;
    try {
        p = proyectoActual(carpeta);
    } catch (const std::exception& e) {
        error(q(e.what()));
        return;
    }

    // Antes de ejecutar nada se muestra qué se va a ejecutar.
    QStringList plan;
    std::size_t total = 0;
    for (const auto& c : p.experimentos) {
        total += planificar(c).size();
        for (std::size_t i = 0; i < std::max<std::size_t>(c.variantes.size(), 1); ++i) {
            const ConfigBarrido e = config_de_variante(c, i);
            QString linea = e.fuente.empty() ? "ejecutar " + q(e.programa) : "compilar " + aTexto(e.fuente);
            if (!e.fuente.empty()) {
                linea += " con " + (e.compilador.empty() ? QString("el compilador automático") : q(e.compilador));
                for (const auto& fl : e.flags) linea += " " + q(fl);
            }
            linea += "   argumentos:";
            for (const auto& a : e.args) linea += " " + q(a);
            if (!plan.contains(linea)) plan << linea;
        }
    }
    QMessageBox confirmar(QMessageBox::Question, "Confirmar ejecución",
                          QString("Se van a ejecutar %1 combinaciones. Se hará lo siguiente:\n\n%2\n\n"
                                  "Los programas se ejecutan con sus permisos de usuario. "
                                  "Continúe solo si confía en ellos.")
                              .arg(total)
                              .arg(plan.join('\n')),
                          QMessageBox::Yes | QMessageBox::Cancel, this);
    confirmar.setTextFormat(Qt::PlainText);
    if (confirmar.exec() != QMessageBox::Yes) return;

    while (resultados_->count() > 1) delete resultados_->widget(1);
    resultados_->tabBar()->setMinimumWidth(0);
    estadoEjecucion_->setText("Ejecutando...");
    carpetaResultados_ = ruta_resultado(p, p.experimentos.front(), carpeta).parent_path();
    resultados_->setCurrentIndex(0);
    progreso_->setRange(0, static_cast<int>(total));
    progreso_->setValue(0);
    cancelar_->setEnabled(true);

    auto escritos = std::make_shared<std::vector<std::pair<fs::path, std::string>>>();
    auto fallos = std::make_shared<int>(0);
    enSegundoPlano(
        [this, p, carpeta, escritos, fallos] {
            int hechos = 0;
            auto avisar = [this](const QString& linea, int valor) {
                QMetaObject::invokeMethod(this, [this, linea, valor] {
                    registrar(linea);
                    if (valor >= 0) progreso_->setValue(valor);
                }, Qt::QueuedConnection);
            };
            for (const auto& c : p.experimentos) {
                if (cancelado_) break;
                avisar("Experimento " + q(c.nombre), -1);
                try {
                    const ResultadoBarrido r = ejecutar_barrido(c, [&](std::size_t, std::size_t, const Fila& f) {
                        QString linea = "  " + (f.variante.empty() ? QString() : q(f.variante) + " ");
                        for (const auto& [k, v] : f.punto) linea += q(k + "=" + csv_numero(v) + " ");
                        linea += f.error.empty()
                                     ? QString::number(seconds_to_unit(f.tiempo.median, c.unidad), 'g', 6) + " " +
                                           q(time_unit_name(c.unidad))
                                     : "ERROR: " + q(f.error);
                        avisar(linea, ++hechos);
                    }, &cancelado_);
                    const fs::path destino = ruta_resultado(p, c, carpeta);
                    escribirTodo(destino, barrido_a_csv(c, r));
                    escritos->emplace_back(destino, c.nombre);
                    for (const auto& f : r.filas) *fallos += f.error.empty() ? 0 : 1;
                    for (const auto& a : r.advertencias) avisar("  aviso: " + q(a), -1);
                    avisar("  CSV: " + aTexto(destino), -1);
                } catch (const std::exception& e) {
                    ++*fallos;
                    avisar("  error: " + q(e.what()), -1);
                }
            }
        },
        [this, escritos, fallos] {
            cancelar_->setEnabled(false);
            for (const auto& [csv, nombre] : *escritos) mostrarResultados(csv, nombre);
            abrirResultados_->setVisible(!escritos->empty());
            if (cancelado_) {
                estadoEjecucion_->setText("Cancelado.");
            } else if (*fallos > 0) {
                estadoEjecucion_->setText("Algo falló: revisa la pestaña «Detalle».");
                resultados_->setCurrentIndex(0);
            } else {
                estadoEjecucion_->setText("Listo. Pulsa «Siguiente» para crear tu informe.");
            }
        });
}

void Ventana::mostrarResultados(const fs::path& csv, const std::string& nombre) {
    try {
        const TablaCsv t = leer_csv(leerTodo(csv));
        auto* tabla = new QTableWidget(static_cast<int>(t.filas.size()), static_cast<int>(t.cabecera.size()));
        for (std::size_t j = 0; j < t.cabecera.size(); ++j)
            tabla->setHorizontalHeaderItem(static_cast<int>(j), new QTableWidgetItem(q(t.cabecera[j])));
        for (std::size_t i = 0; i < t.filas.size(); ++i)
            for (std::size_t j = 0; j < t.cabecera.size(); ++j) {
                QString texto = q(t.filas[i][j]);
                bool esNumero = false;
                const double valor = texto.toDouble(&esNumero);
                if (esNumero) {
                    const bool entero = valor == std::floor(valor) && std::fabs(valor) < 1e15;
                    texto = entero ? QString::number(valor, 'f', 0) : QString::number(valor, 'g', 6);
                }
                tabla->setItem(static_cast<int>(i), static_cast<int>(j), new QTableWidgetItem(texto));
            }
        for (std::size_t j = 0; j < t.cabecera.size(); ++j) {
            const std::string& c = t.cabecera[j];
            const int col = static_cast<int>(j);
            bool conDatos = false;
            for (const auto& fila : t.filas) conDatos = conDatos || !fila[j].empty();
            const bool secundaria = c.rfind("t_media_", 0) == 0 || c.rfind("t_desv_", 0) == 0 ||
                                    c.rfind("t_min_", 0) == 0 || c.rfind("t_max_", 0) == 0 || c == "fuente_tiempo" ||
                                    (c == "error" && !conDatos);
            tabla->setColumnHidden(col, secundaria);
            tabla->horizontalHeaderItem(col)->setText(titulo_columna(c));
        }
        tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tabla->setAlternatingRowColors(true);
        tabla->verticalHeader()->setVisible(false);
        tabla->resizeColumnsToContents();
        // Cada experimento: la tabla y, si hay qué dibujar, su gráfica.
        auto* contenido = new QTabWidget;
        contenido->addTab(tabla, "Tabla");
        if (QWidget* grafica = crear_vista_grafica(t)) contenido->addTab(grafica, "Gráfica");
        resultados_->addTab(contenido, q(nombre));
        resultados_->setCurrentWidget(contenido);
        // Con el estilo de Windows 11, Qt deja la barra más estrecha que sus pestañas y recorta
        // el último nombre: se le exige el ancho que necesita.
        QTabBar* barra = resultados_->tabBar();
        barra->setMinimumWidth(barra->sizeHint().width());
    } catch (const std::exception& e) {
        registrar("No se pudo mostrar " + aTexto(csv) + ": " + q(e.what()));
    }
}

// --- Informe ----------------------------------------------------------------------------

void Ventana::filtrarUniversidades(const QString& texto) {
    const QString elegida = universidades_->currentItem()
                                ? universidades_->currentItem()->data(Qt::UserRole).toString()
                                : QString();
    universidades_->clear();
    auto agregar = [&](const QString& etiqueta, const QString& sigla) {
        auto* item = new QListWidgetItem(etiqueta, universidades_);
        item->setData(Qt::UserRole, sigla);
        if (sigla == elegida) universidades_->setCurrentItem(item);
    };
    if (texto.trimmed().isEmpty()) agregar("Sin logo", "");
    for (const auto* u : buscar_universidades(texto.trimmed().toStdString()))
        agregar(q(std::string(u->sigla) + " — " + u->nombre + " (" + u->ciudad + ")"), q(u->sigla));
    if (!universidades_->currentItem() && universidades_->count() > 0) {
        // Al buscar, la primera coincidencia queda elegida.
        if (!texto.trimmed().isEmpty()) universidades_->setCurrentRow(0);
    }
}

QString Ventana::logoElegido() const {
    if (!logoPropio_->text().trimmed().isEmpty()) return logoPropio_->text().trimmed();
    const auto* item = universidades_->currentItem();
    const QString sigla = item ? item->data(Qt::UserRole).toString() : QString();
    return sigla.isEmpty() ? QString() : "uni:" + sigla;
}

void Ventana::verLogo() {
    if (ocupado_) return;
    const QString logo = logoElegido();
    if (logo.isEmpty()) {
        vistaLogo_->setText("Sin logo");
        return;
    }
    auto ruta = std::make_shared<fs::path>();
    auto fallo = std::make_shared<std::string>();
    vistaLogo_->setText("Descargando...");
    enSegundoPlano(
        [logo, ruta, fallo] {
            try {
                *ruta = logo.startsWith("uni:")
                            ? obtener_logo(logo.mid(4).toStdString(), carpeta_logos_por_defecto())
                            : aRuta(logo);
            } catch (const std::exception& e) {
                *fallo = e.what();
            }
        },
        [this, ruta, fallo] {
            if (!fallo->empty()) {
                vistaLogo_->setText("No disponible");
                estadoInforme_->setText(q(*fallo));
            } else {
                mostrarImagenLogo(*ruta);
            }
        });
}

void Ventana::mostrarImagenLogo(const fs::path& ruta) {
    const QPixmap imagen(aTexto(ruta));
    if (imagen.isNull()) {
        vistaLogo_->setText("Sin vista previa\n(se incluirá igual)");
        return;
    }
    vistaLogo_->setPixmap(imagen.scaled(vistaLogo_->size() - QSize(8, 8), Qt::KeepAspectRatio,
                                        Qt::SmoothTransformation));
}

std::string Ventana::informeDelFormulario(const Proyecto& p, const fs::path& carpeta, QStringList& avisos) const {
    json portada;
    auto poner = [&](const char* clave, const QLineEdit* e) {
        if (!e->text().trimmed().isEmpty()) portada[clave] = e->text().trimmed().toStdString();
    };
    poner("curso", curso_);
    poner("laboratorio", laboratorio_);
    poner("titulo", titulo_);
    poner("docente", docente_);
    poner("semestre", semestre_);
    portada["fecha"] = "auto";
    json integrantes = json::array();
    for (const QString& l : integrantes_->toPlainText().split('\n', Qt::SkipEmptyParts))
        if (!l.trimmed().isEmpty()) integrantes.push_back(l.trimmed().toStdString());
    portada["integrantes"] = integrantes;

    json codigo = json::array(), resultados = json::array();
    std::set<std::string> fuentes;
    for (const auto& c : p.experimentos) {
        for (std::size_t i = 0; i < std::max<std::size_t>(c.variantes.size(), 1); ++i) {
            const ConfigBarrido e = config_de_variante(c, i);
            if (e.fuente.empty()) continue;
            const std::string rel = utf8(e.fuente.lexically_relative(carpeta));
            if (rel.empty() || rel.rfind("..", 0) == 0)
                avisos << "no se incluye el código fuera de la carpeta del proyecto: " + aTexto(e.fuente);
            else if (fuentes.insert(rel).second)
                codigo.push_back({{"tipo", "codigo"}, {"archivo", rel}});
        }
        const fs::path csv = ruta_resultado(p, c, carpeta);
        if (!fs::exists(csv)) {
            avisos << "sin resultados de '" + q(c.nombre) + "': ejecútelo primero";
            continue;
        }
        for (const auto& b : json::parse(bloques_de_resultados(c, utf8(csv.lexically_relative(carpeta)))))
            resultados.push_back(b);
    }

    auto texto = [](const QPlainTextEdit* e) {
        json lista = json::array();
        if (!e->toPlainText().trimmed().isEmpty()) lista.push_back(e->toPlainText().toStdString());
        return lista;
    };
    json preguntas = json::array();
    const json lista = leerPreguntas(preguntas_->toPlainText());
    if (!lista.empty()) preguntas.push_back({{"tipo", "preguntas"}, {"lista", lista}});

    const json secciones = json::array({
        {{"id", "introduccion"}, {"titulo", "Introducción"}},
        {{"id", "entorno"}, {"titulo", "Entorno de ejecución"}, {"bloques", json::array({{{"tipo", "hardware"}}})}},
        {{"id", "desarrollo"}, {"titulo", "Desarrollo"}},
        {{"id", "codigo"}, {"titulo", "Código fuente"}},
        {{"id", "resultados"}, {"titulo", "Resultados"}},
        {{"id", "preguntas"}, {"titulo", "Preguntas de análisis"}},
        {{"id", "conclusiones"}, {"titulo", "Conclusiones"}},
    });
    json j;
    j["portada"] = portada;
    j["secciones"] = secciones;
    j["contenido"] = {{"introduccion", texto(introduccion_)}, {"desarrollo", texto(desarrollo_)},
                      {"codigo", codigo},                     {"resultados", resultados},
                      {"preguntas", preguntas},               {"conclusiones", texto(conclusiones_)}};
    return j.dump(2) + "\n";
}

void Ventana::abrirInforme() {
    const QString a = QFileDialog::getOpenFileName(this, "Abrir informe", {}, "Informes (*.json)");
    if (a.isEmpty()) return;
    if (a.endsWith(".informe_gui.json")) restaurarInforme(aRuta(a));   // hecho aquí: se puede editar
    else informeExterno_->setText(a);
}

void Ventana::restaurarInforme(const fs::path& archivo) {
    try {
        const json j = json::parse(leerTodo(archivo));
        const json portada = j.value("portada", json::object());
        auto poner = [&](const char* clave, QLineEdit* e) { e->setText(q(portada.value(clave, std::string()))); };
        poner("curso", curso_);
        poner("laboratorio", laboratorio_);
        poner("titulo", titulo_);
        poner("docente", docente_);
        poner("semestre", semestre_);
        QStringList nombres;
        for (const auto& i : portada.value("integrantes", json::array())) nombres << q(i.get<std::string>());
        integrantes_->setPlainText(nombres.join('\n'));

        const json contenido = j.value("contenido", json::object());
        auto texto = [&](const char* id, QPlainTextEdit* e) {
            const json lista = contenido.value(id, json::array());
            e->setPlainText(!lista.empty() && lista[0].is_string() ? q(lista[0].get<std::string>()) : QString());
        };
        texto("introduccion", introduccion_);
        texto("desarrollo", desarrollo_);
        texto("conclusiones", conclusiones_);
        QStringList bloques;
        const json preguntas = contenido.value("preguntas", json::array());
        if (!preguntas.empty())
            for (const auto& p : preguntas[0].value("lista", json::array())) {
                const QString r = q(p.value("respuesta", std::string()));
                bloques << q(p.value("pregunta", std::string())) + (r.isEmpty() ? "" : "\n" + r);
            }
        preguntas_->setPlainText(bloques.join("\n\n"));
        informeExterno_->clear();
    } catch (const std::exception& e) {
        error("No se pudo leer el informe: " + q(e.what()));
    }
}

void Ventana::elegirCarpetaInforme() {
    const QString a = QFileDialog::getExistingDirectory(this, "¿Dónde guardar el informe?", carpetaInforme_->text());
    if (a.isEmpty()) return;
    carpetaInforme_->setText(QDir::toNativeSeparators(a));
    QSettings().setValue("informe/carpeta", a);
}

void Ventana::generarInforme() {
    if (ocupado_) return;
    fs::path archivo;
    QStringList avisos;
    OpcionesInforme op;
    QString automatico;   // nombre del PDF si la persona no escribe uno
    try {
        if (!informeExterno_->text().isEmpty()) {
            archivo = aRuta(informeExterno_->text());
            // En un informe hecho a mano, lo elegido aquí reemplaza su logo.
            op.logo = aRuta(logoElegido());
            automatico = aTexto(archivo.stem());
        } else {
            fs::path carpeta;
            const Proyecto p = proyectoActual(carpeta);
            archivo = carpeta / (p.nombre + ".informe_gui.json");
            const QString lab = limpiarNombre(laboratorio_->text());
            automatico = lab.isEmpty() ? "informe_" + q(p.nombre) : "Informe - " + lab;
            std::string texto = informeDelFormulario(p, carpeta, avisos);
            const QString logo = logoElegido();
            if (logo.startsWith("uni:")) {
                json j = json::parse(texto);
                j["portada"]["logo"] = logo.toStdString();
                texto = j.dump(2) + "\n";
            } else {
                op.logo = aRuta(logo);
            }
            escribirTodo(archivo, texto);
        }
    } catch (const std::exception& e) {
        error(q(e.what()));
        return;
    }

    const bool compilar = compilarPdf_->isChecked();
    QString nombre = limpiarNombre(nombreInforme_->text());
    if (nombre.isEmpty()) nombre = limpiarNombre(automatico);
    if (nombre.isEmpty()) nombre = "informe";
    const QString carpeta = carpetaInforme_->text().isEmpty() ? carpetaInformePorDefecto() : carpetaInforme_->text();
    // El PDF es un archivo; sin compilar se guarda la carpeta con las fuentes de LaTeX.
    const fs::path destino = aRuta(carpeta) / aRuta(compilar ? nombre + ".pdf" : nombre + "_latex");
    std::error_code existe;
    if (fs::exists(destino, existe)) {
        QMessageBox reemplazar(QMessageBox::Question, "Reemplazar informe",
                               "Ya existe " + QDir::toNativeSeparators(aTexto(destino)) + ".\n¿Quieres reemplazarlo?",
                               QMessageBox::Yes | QMessageBox::Cancel, this);
        reemplazar.setTextFormat(Qt::PlainText);
        if (reemplazar.exec() != QMessageBox::Yes) return;
    }
    QSettings().setValue("informe/carpeta", carpeta);
    abrirPdf_->setEnabled(false);
    estadoInforme_->setText("Creando el informe... la primera vez puede tardar un poco.");
    auto mensajes = std::make_shared<QStringList>(avisos);
    auto resultado = std::make_shared<QString>();
    auto pdf = std::make_shared<fs::path>();
    enSegundoPlano(
        [archivo, op, compilar, destino, mensajes, resultado, pdf]() mutable {
            try {
                op.hardware = detect_hardware();
                const fs::path salida = archivo.parent_path() / "informes_pdf" / archivo.stem();
                const ResultadoInforme r = generar_informe(archivo, salida, op);
                for (const auto& a : r.advertencias) *mensajes << q(a);
                std::error_code ec;
                fs::create_directories(compilar ? destino.parent_path() : destino, ec);
                if (ec) throw std::runtime_error("no se puede usar la carpeta elegida: " + ec.message());
                if (!compilar) {
                    for (const auto& entrada : fs::directory_iterator(salida)) {
                        const std::string n = utf8(entrada.path().filename());
                        if (n == "informe.tex" || n.rfind("img", 0) == 0 || n.rfind("cod", 0) == 0)
                            fs::copy_file(entrada.path(), destino / entrada.path().filename(),
                                          fs::copy_options::overwrite_existing);
                    }
                    *resultado = "Archivos LaTeX guardados en " + QDir::toNativeSeparators(aTexto(destino));
                    return;
                }
                const ResultadoPdf c = compilar_latex(r.tex);
                for (const auto& a : c.advertencias) *mensajes << q(a);
                if (c.ok) {
                    // A la carpeta elegida va solo el PDF; lo intermedio queda junto al programa.
                    fs::copy_file(c.pdf, destino, fs::copy_options::overwrite_existing, ec);
                    if (ec) {
                        *resultado = "Error: no se pudo guardar en " + QDir::toNativeSeparators(aTexto(destino)) +
                                     ". Si ese PDF está abierto, ciérralo y vuelve a intentarlo.";
                    } else {
                        *pdf = destino;
                        *resultado = "Informe guardado en " + QDir::toNativeSeparators(aTexto(destino));
                    }
                } else {
                    *resultado = "Error: " + q(c.error);
                }
            } catch (const std::exception& e) {
                *resultado = "Error: " + q(e.what());
            }
        },
        [this, mensajes, resultado, pdf] {
            pdf_ = *pdf;
            abrirPdf_->setEnabled(!pdf_.empty());
            abrirCarpetaInforme_->setEnabled(!resultado->startsWith("Error"));
            QString texto = *resultado;
            // Dejar una sección vacía es válido: no se avisa.
            mensajes->erase(std::remove_if(mensajes->begin(), mensajes->end(),
                                           [](const QString& m) { return m.startsWith("sección sin contenido"); }),
                            mensajes->end());
            if (!mensajes->isEmpty())
                texto += QString("\n%1 aviso(s): %2").arg(mensajes->size()).arg(mensajes->join(" · "));
            estadoInforme_->setText(texto);
        });
}

// --- Utilidades -------------------------------------------------------------------------

void Ventana::enSegundoPlano(std::function<void()> trabajo, std::function<void()> alTerminar) {
    if (hilo_.joinable()) hilo_.join();
    ocupado_ = true;
    cancelado_ = false;
    ejecutar_->setEnabled(false);
    generar_->setEnabled(false);
    hilo_ = std::thread([this, trabajo = std::move(trabajo), alTerminar = std::move(alTerminar)]() mutable {
        trabajo();
        QMetaObject::invokeMethod(this, [this, alTerminar = std::move(alTerminar)] {
            ocupado_ = false;
            ejecutar_->setEnabled(true);
            generar_->setEnabled(true);
            alTerminar();
            if (cerrarAlTerminar_) close();
        }, Qt::QueuedConnection);
    });
}

void Ventana::registrar(const QString& linea) { registro_->appendPlainText(linea); }

void Ventana::error(const QString& mensaje) {
    QMessageBox caja(QMessageBox::Warning, "No se puede continuar", mensaje, QMessageBox::Ok, this);
    caja.setTextFormat(Qt::PlainText);   // los mensajes pueden traer texto del usuario
    caja.exec();
}
