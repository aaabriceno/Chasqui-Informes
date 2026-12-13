#include "ventana.hpp"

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
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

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

QWidget* tablaEditable(QTableWidget*& tabla, const QStringList& columnas, const char* nombre) {
    auto* caja = new QWidget;
    auto* v = new QVBoxLayout(caja);
    v->setContentsMargins(0, 0, 0, 0);
    tabla = new QTableWidget(0, static_cast<int>(columnas.size()));
    tabla->setObjectName(nombre);
    tabla->setHorizontalHeaderLabels(columnas);
    tabla->horizontalHeader()->setStretchLastSection(true);
    tabla->setMinimumHeight(90);
    v->addWidget(tabla);
    auto* h = new QHBoxLayout;
    auto* mas = new QPushButton("Agregar");
    auto* menos = new QPushButton("Quitar seleccionado");
    h->addWidget(mas);
    h->addWidget(menos);
    h->addStretch();
    v->addLayout(h);
    QTableWidget* t = tabla;
    QObject::connect(mas, &QPushButton::clicked, t, [t] {
        t->insertRow(t->rowCount());
        t->setCurrentCell(t->rowCount() - 1, 0);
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

QPlainTextEdit* areaTexto(QFormLayout* f, const QString& etiqueta, const char* nombre, const QString& ayuda, int alto) {
    auto* e = new QPlainTextEdit;
    e->setObjectName(nombre);
    e->setPlaceholderText(ayuda);
    e->setMinimumHeight(alto);
    f->addRow(etiqueta, e);
    return e;
}

QPushButton* boton(const QString& texto, const char* nombre) {
    auto* b = new QPushButton(texto);
    b->setObjectName(nombre);
    return b;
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
    auto* pestanas = new QTabWidget;
    pestanas->setObjectName("pestanas");
    pestanas->addTab(crearPestanaExperimento(), "1. Experimento");
    pestanas->addTab(crearPestanaInforme(), "2. Informe");
    pestanas->addTab(crearPestanaEquipo(), "Equipo");
    setCentralWidget(pestanas);
    resize(1100, 800);
}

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

// --- Pestañas ---------------------------------------------------------------------------

QWidget* Ventana::crearPestanaExperimento() {
    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);

    auto* barra = new QHBoxLayout;
    auto* abrir = boton("Abrir proyecto...", "abrirProyecto");
    auto* guardar = boton("Guardar proyecto...", "guardarProyecto");
    volver_ = boton("Volver al formulario", "volver");
    volver_->setVisible(false);
    origen_ = new QLabel("Complete el formulario o abra un proyecto .json");
    barra->addWidget(abrir);
    barra->addWidget(guardar);
    barra->addWidget(volver_);
    barra->addWidget(origen_, 1);
    v->addLayout(barra);

    formulario_ = new QWidget;
    auto* f = new QFormLayout(formulario_);
    auto* filaFuente = new QHBoxLayout;
    fuente_ = new QLineEdit;
    fuente_->setObjectName("fuente");
    fuente_->setPlaceholderText("programa.c, .cpp o .cu");
    auto* buscar = new QPushButton("Elegir...");
    filaFuente->addWidget(fuente_);
    filaFuente->addWidget(buscar);
    f->addRow("Programa", filaFuente);
    args_ = campo(f, "Argumentos", "args", "p. ej.  {n} {hilos}");
    flags_ = campo(f, "Flags de compilación", "flags", "vacío = automáticos; p. ej.  -O2 -fopenmp");
    f->addRow("Parámetros", tablaEditable(parametros_, {"Nombre", "Valores (separados por comas; admite 2^16, 1e6)"},
                                          "parametros"));

    auto* medicion = new QHBoxLayout;
    auto numero = [&](const QString& etiqueta, QSpinBox*& s, const char* nombre, int min, int max, int valor) {
        s = new QSpinBox;
        s->setObjectName(nombre);
        s->setRange(min, max);
        s->setValue(valor);
        medicion->addWidget(new QLabel(etiqueta));
        medicion->addWidget(s);
    };
    numero("Repeticiones", repeticiones_, "repeticiones", 1, 100000, 5);
    numero("Calentamiento", calentamiento_, "calentamiento", 0, 100, 1);
    numero("Tiempo máx. (s)", timeout_, "timeout", 1, 86400, 60);
    unidad_ = new QComboBox;
    unidad_->setObjectName("unidad");
    unidad_->addItems({"s", "ms", "us", "ns"});
    unidad_->setCurrentText("ms");
    medicion->addWidget(new QLabel("Unidad"));
    medicion->addWidget(unidad_);
    medicion->addStretch();
    f->addRow("Medición", medicion);

    auto* escalado = new QHBoxLayout;
    escala_ = new QComboBox;
    escala_->setObjectName("escala");
    escala_->setEditable(true);
    escala_->setMinimumWidth(150);
    base_ = new QLineEdit("1");
    base_->setObjectName("base");
    base_->setMaximumWidth(80);
    escalado->addWidget(escala_);
    escalado->addWidget(new QLabel("valor base"));
    escalado->addWidget(base_);
    escalado->addWidget(new QLabel("(vacío = sin speedup)"));
    escalado->addStretch();
    f->addRow("Speedup según", escalado);
    f->addRow("Métricas propias", tablaEditable(metricas_, {"Nombre", "Ecuación (t = tiempo en segundos)"}, "metricas"));

    auto* desplazable = new QScrollArea;
    desplazable->setWidgetResizable(true);
    desplazable->setWidget(formulario_);

    auto* abajo = new QWidget;
    auto* va = new QVBoxLayout(abajo);
    va->setContentsMargins(0, 0, 0, 0);
    auto* control = new QHBoxLayout;
    ejecutar_ = boton("Ejecutar", "ejecutar");
    cancelar_ = boton("Cancelar", "cancelar");
    cancelar_->setEnabled(false);
    progreso_ = new QProgressBar;
    progreso_->setValue(0);
    control->addWidget(ejecutar_);
    control->addWidget(cancelar_);
    control->addWidget(progreso_, 1);
    va->addLayout(control);
    resultados_ = new QTabWidget;
    resultados_->setObjectName("resultados");
    registro_ = new QPlainTextEdit;
    registro_->setReadOnly(true);
    registro_->setMaximumBlockCount(5000);
    resultados_->addTab(registro_, "Registro");
    va->addWidget(resultados_);

    auto* division = new QSplitter(Qt::Vertical);
    division->addWidget(desplazable);
    division->addWidget(abajo);
    division->setStretchFactor(0, 3);
    division->setStretchFactor(1, 2);
    v->addWidget(division, 1);

    connect(buscar, &QPushButton::clicked, this, [this] { elegirFuente(); });
    connect(abrir, &QPushButton::clicked, this, [this] {
        const QString a = QFileDialog::getOpenFileName(this, "Abrir proyecto", {}, "Proyectos (*.json)");
        if (!a.isEmpty()) abrirProyecto(a);
    });
    connect(guardar, &QPushButton::clicked, this, [this] { guardarProyecto(); });
    connect(volver_, &QPushButton::clicked, this, [this] { volverAlFormulario(); });
    connect(ejecutar_, &QPushButton::clicked, this, [this] { ejecutar(); });
    connect(cancelar_, &QPushButton::clicked, this, [this] {
        cancelado_ = true;
        registrar("Cancelando: se detendrá al terminar el punto actual...");
    });
    // La lista de "Speedup según" sigue a los nombres de la tabla de parámetros.
    connect(parametros_, &QTableWidget::cellChanged, this, [this](int, int col) {
        if (col != 0) return;
        const QString actual = escala_->currentText();
        escala_->clear();
        escala_->addItem("");
        for (int i = 0; i < parametros_->rowCount(); ++i)
            if (!celda(parametros_, i, 0).isEmpty()) escala_->addItem(celda(parametros_, i, 0));
        escala_->setCurrentText(actual);
    });
    return pagina;
}

QWidget* Ventana::crearPestanaInforme() {
    auto* contenido = new QWidget;
    auto* f = new QFormLayout(contenido);

    auto* uni = new QGroupBox("Logo de la universidad");
    auto* hu = new QHBoxLayout(uni);
    auto* lista = new QVBoxLayout;
    buscador_ = new QLineEdit;
    buscador_->setObjectName("buscador");
    buscador_->setClearButtonEnabled(true);
    buscador_->setPlaceholderText("Buscar por sigla, nombre o ciudad...");
    universidades_ = new QListWidget;
    universidades_->setObjectName("universidades");
    universidades_->setMinimumHeight(140);
    lista->addWidget(buscador_);
    lista->addWidget(universidades_);
    auto* propio = new QHBoxLayout;
    logoPropio_ = new QLineEdit;
    logoPropio_->setObjectName("logoPropio");
    logoPropio_->setPlaceholderText("o su propia imagen (png, jpg, pdf)");
    logoPropio_->setClearButtonEnabled(true);
    auto* elegirImagen = new QPushButton("Elegir...");
    propio->addWidget(logoPropio_);
    propio->addWidget(elegirImagen);
    lista->addLayout(propio);
    hu->addLayout(lista, 1);
    auto* vista = new QVBoxLayout;
    vistaLogo_ = new QLabel("Sin vista previa");
    vistaLogo_->setObjectName("vistaLogo");
    vistaLogo_->setAlignment(Qt::AlignCenter);
    vistaLogo_->setFixedSize(190, 170);
    vistaLogo_->setFrameShape(QFrame::StyledPanel);
    auto* ver = boton("Ver logo (lo descarga)", "verLogo");
    vista->addWidget(vistaLogo_);
    vista->addWidget(ver);
    vista->addStretch();
    hu->addLayout(vista);
    f->addRow(uni);

    curso_ = campo(f, "Curso", "curso", "Computación Paralela y Distribuida");
    laboratorio_ = campo(f, "Laboratorio", "laboratorio", "Laboratorio 2");
    titulo_ = campo(f, "Título", "titulo");
    integrantes_ = areaTexto(f, "Integrantes", "integrantes", "uno por línea", 70);
    docente_ = campo(f, "Docente", "docente");
    semestre_ = campo(f, "Semestre", "semestre", "2026-2");
    introduccion_ = areaTexto(f, "Introducción", "introduccion", "Las líneas que empiezan con \"- \" forman una lista", 80);
    desarrollo_ = areaTexto(f, "Desarrollo", "desarrollo", "", 80);
    preguntas_ = areaTexto(f, "Preguntas", "preguntas",
                           "Pregunta en una línea, respuesta debajo.\nLínea en blanco entre preguntas.", 100);
    conclusiones_ = areaTexto(f, "Conclusiones", "conclusiones", "", 80);

    auto* externo = new QHBoxLayout;
    informeExterno_ = new QLineEdit;
    informeExterno_->setObjectName("informeExterno");
    informeExterno_->setReadOnly(true);
    informeExterno_->setClearButtonEnabled(true);
    informeExterno_->setPlaceholderText("opcional: informe .json hecho a mano (se usa en lugar del formulario)");
    auto* abrir = new QPushButton("Abrir informe...");
    auto* quitar = new QPushButton("Usar formulario");
    externo->addWidget(informeExterno_);
    externo->addWidget(abrir);
    externo->addWidget(quitar);
    f->addRow("Archivo", externo);

    auto* desplazable = new QScrollArea;
    desplazable->setWidgetResizable(true);
    desplazable->setWidget(contenido);

    auto* pagina = new QWidget;
    auto* v = new QVBoxLayout(pagina);
    v->addWidget(desplazable, 1);
    auto* control = new QHBoxLayout;
    generar_ = boton("Generar informe", "generar");
    compilarPdf_ = new QCheckBox("Compilar PDF");
    compilarPdf_->setObjectName("compilarPdf");
    compilarPdf_->setChecked(true);
    abrirPdf_ = boton("Abrir PDF", "abrirPdf");
    abrirPdf_->setEnabled(false);
    estadoInforme_ = new QLabel;
    estadoInforme_->setObjectName("estadoInforme");
    estadoInforme_->setWordWrap(true);
    estadoInforme_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    control->addWidget(generar_);
    control->addWidget(compilarPdf_);
    control->addWidget(abrirPdf_);
    control->addWidget(estadoInforme_, 1);
    v->addLayout(control);

    filtrarUniversidades({});
    connect(buscador_, &QLineEdit::textChanged, this, [this](const QString& t) { filtrarUniversidades(t); });
    connect(elegirImagen, &QPushButton::clicked, this, [this] {
        const QString a = QFileDialog::getOpenFileName(this, "Elegir logo", {}, "Imágenes (*.png *.jpg *.jpeg *.pdf)");
        if (!a.isEmpty()) logoPropio_->setText(a);
    });
    connect(ver, &QPushButton::clicked, this, [this] { verLogo(); });
    connect(abrir, &QPushButton::clicked, this, [this] { abrirInforme(); });
    connect(quitar, &QPushButton::clicked, this, [this] { informeExterno_->clear(); });
    connect(generar_, &QPushButton::clicked, this, [this] { generarInforme(); });
    connect(abrirPdf_, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(aTexto(pdf_))); });
    return pagina;
}

QWidget* Ventana::crearPestanaEquipo() {
    const HardwareInfo hw = detect_hardware();
    auto* pagina = new QWidget;
    auto* f = new QFormLayout(pagina);
    auto fila = [&](const QString& nombre, const QString& valor) {
        auto* l = new QLabel(valor);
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
    return pagina;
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
    j["args"] = trocear(args_->text());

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
    j["repeticiones"] = repeticiones_->value();
    j["calentamiento"] = calentamiento_->value();
    j["timeout_s"] = timeout_->value();
    j["unidad"] = unidad_->currentText().toStdString();

    const std::string escala = escala_->currentText().trimmed().toStdString();
    if (!escala.empty())
        j["escala"] = {{"parametro", escala}, {"base", Expression::parse(base_->text().toStdString()).evaluate({})}};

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
    if (!a.isEmpty()) fuente_->setText(a);
}

bool Ventana::abrirProyecto(const QString& archivo) {
    try {
        const fs::path ruta = fs::absolute(aRuta(archivo));
        const Proyecto p = cargar_proyecto(ruta);
        proyectoAbierto_ = ruta;
        formulario_->setEnabled(false);
        volver_->setVisible(true);
        origen_->setText(QString("Proyecto abierto: %1 (%2 experimento(s)). El formulario no se usa.")
                             .arg(aTexto(ruta.filename()))
                             .arg(p.experimentos.size()));
        const fs::path informe = ruta.parent_path() / (p.nombre + ".informe_gui.json");
        if (fs::exists(informe)) restaurarInforme(informe);
        return true;
    } catch (const std::exception& e) {
        error(q(e.what()));
        return false;
    }
}

void Ventana::volverAlFormulario() {
    proyectoAbierto_.clear();
    formulario_->setEnabled(true);
    volver_->setVisible(false);
    origen_->setText("Complete el formulario o abra un proyecto .json");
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
    resultados_->setCurrentIndex(0);
    progreso_->setRange(0, static_cast<int>(total));
    progreso_->setValue(0);
    cancelar_->setEnabled(true);

    auto escritos = std::make_shared<std::vector<std::pair<fs::path, std::string>>>();
    enSegundoPlano(
        [this, p, carpeta, escritos] {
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
                    for (const auto& a : r.advertencias) avisar("  aviso: " + q(a), -1);
                    avisar("  CSV: " + aTexto(destino), -1);
                } catch (const std::exception& e) {
                    avisar("  error: " + q(e.what()), -1);
                }
            }
        },
        [this, escritos] {
            cancelar_->setEnabled(false);
            for (const auto& [csv, nombre] : *escritos) mostrarResultados(csv, nombre);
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
                if (esNumero) texto = QString::number(valor, 'g', 6);
                tabla->setItem(static_cast<int>(i), static_cast<int>(j), new QTableWidgetItem(texto));
            }
        tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tabla->resizeColumnsToContents();
        resultados_->addTab(tabla, q(nombre));
        resultados_->setCurrentWidget(tabla);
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
    if (texto.trimmed().isEmpty()) agregar("(sin logo)", "");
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
            const QPixmap imagen(aTexto(*ruta));
            if (!fallo->empty()) {
                vistaLogo_->setText("No disponible");
                estadoInforme_->setText(q(*fallo));
            } else if (imagen.isNull()) {
                vistaLogo_->setText("Sin vista previa\n(se incluirá igual)");
            } else {
                vistaLogo_->setPixmap(imagen.scaled(vistaLogo_->size() - QSize(8, 8), Qt::KeepAspectRatio,
                                                    Qt::SmoothTransformation));
            }
        });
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

void Ventana::generarInforme() {
    if (ocupado_) return;
    fs::path archivo;
    QStringList avisos;
    OpcionesInforme op;
    try {
        if (!informeExterno_->text().isEmpty()) {
            archivo = aRuta(informeExterno_->text());
            // En un informe hecho a mano, lo elegido aquí reemplaza su logo.
            op.logo = aRuta(logoElegido());
        } else {
            fs::path carpeta;
            const Proyecto p = proyectoActual(carpeta);
            archivo = carpeta / (p.nombre + ".informe_gui.json");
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
    abrirPdf_->setEnabled(false);
    estadoInforme_->setText("Generando...");
    auto mensajes = std::make_shared<QStringList>(avisos);
    auto resultado = std::make_shared<QString>();
    auto pdf = std::make_shared<fs::path>();
    enSegundoPlano(
        [archivo, op, compilar, mensajes, resultado, pdf]() mutable {
            try {
                op.hardware = detect_hardware();
                const fs::path salida = archivo.parent_path() / "informes_pdf" / archivo.stem();
                const ResultadoInforme r = generar_informe(archivo, salida, op);
                for (const auto& a : r.advertencias) *mensajes << q(a);
                if (!compilar) {
                    *resultado = "LaTeX generado en " + aTexto(r.tex);
                    return;
                }
                const ResultadoPdf c = compilar_latex(r.tex);
                for (const auto& a : c.advertencias) *mensajes << q(a);
                if (c.ok) {
                    *pdf = c.pdf;
                    *resultado = "PDF listo: " + aTexto(c.pdf);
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
            QString texto = *resultado;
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
