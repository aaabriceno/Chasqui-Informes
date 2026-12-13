// Prueba de la interfaz: rellena el formulario como lo haría una persona, ejecuta un barrido
// y genera el informe. Con INFORMES_CAPTURAS=<carpeta> guarda imágenes de cada pestaña.
#include "ventana.hpp"

#include "informes/compiler.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <fstream>

static int g_failed = 0;
static int g_total = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_total;                                                               \
        if (!(cond)) { ++g_failed; std::printf("FALLO %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

template <class T>
static T* hijo(QWidget& w, const char* nombre) {
    T* h = w.findChild<T*>(nombre);
    if (!h) {
        std::printf("no existe el control '%s'\n", nombre);
        std::exit(1);
    }
    return h;
}

static void esperar(Ventana& v, int segundos = 300) {
    QElapsedTimer t;
    t.start();
    while (v.ocupado() && t.elapsed() < segundos * 1000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(20);
    }
    QCoreApplication::processEvents();
}

static void fila(QTableWidget* t, const QString& a, const QString& b) {
    const int i = t->rowCount();
    t->insertRow(i);
    t->setItem(i, 0, new QTableWidgetItem(a));
    t->setItem(i, 1, new QTableWidgetItem(b));
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const QString capturas = qEnvironmentVariable("INFORMES_CAPTURAS");

    // Acepta los diálogos y anota qué decían.
    QStringList dialogos;
    QTimer responder;
    QObject::connect(&responder, &QTimer::timeout, [&] {
        if (auto* caja = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            dialogos << caja->text();
            auto* boton = caja->button(QMessageBox::Yes);
            if (!boton) boton = caja->button(QMessageBox::Ok);
            boton->click();
        }
    });
    responder.start(50);

    Ventana v;
    auto captura = [&](int pestana, const char* nombre) {
        if (capturas.isEmpty()) return;
        hijo<QTabWidget>(v, "pestanas")->setCurrentIndex(pestana);
        QCoreApplication::processEvents();
        v.grab().save(capturas + "/" + nombre + ".png");
    };

    // Buscador de universidades.
    auto* buscador = hijo<QLineEdit>(v, "buscador");
    auto* lista = hijo<QListWidget>(v, "universidades");
    const int todas = lista->count();
    CHECK(todas >= 20);   // "(sin logo)" + catálogo
    buscador->setText("catolica");
    CHECK(lista->count() >= 2 && lista->count() < todas);
    buscador->setText("zzzz");
    CHECK(lista->count() == 0);
    buscador->setText("san agustin");
    CHECK(lista->count() == 1 && lista->currentItem() != nullptr);
    buscador->clear();
    CHECK(lista->count() == todas && lista->currentItem() &&
          lista->currentItem()->data(Qt::UserRole).toString() == "UNSA");   // se conserva la elección

    // Sin programa elegido: mensaje claro y no se ejecuta nada.
    hijo<QPushButton>(v, "ejecutar")->click();
    CHECK(dialogos.size() == 1 && dialogos.last().contains("elija el programa") && !v.ocupado());

    if (informes::find_in_path("g++")) {
        QTemporaryDir dir;
        const QString fuente = dir.filePath("suma.cpp");
        {
            std::ofstream out(fuente.toStdWString().c_str());
            out << "#include <cstdio>\n#include <cstdlib>\n"
                   "int main(int, char** v) { double n = std::atof(v[1]), h = std::atof(v[2]);\n"
                   "  std::printf(\"tiempo_s=%.9f\\n\", n / h / 1e6); }\n";
        }
        hijo<QLineEdit>(v, "fuente")->setText(fuente);
        hijo<QLineEdit>(v, "args")->setText("{n} {hilos}");
        fila(hijo<QTableWidget>(v, "parametros"), "n", "2^10, 2^12");
        fila(hijo<QTableWidget>(v, "parametros"), "hilos", "1, 2, 4");
        fila(hijo<QTableWidget>(v, "metricas"), "trabajo", "n/t/1e6");
        hijo<QSpinBox>(v, "repeticiones")->setValue(2);
        auto* escala = v.findChild<QWidget*>("escala");
        CHECK(escala != nullptr);
        QMetaObject::invokeMethod(escala, "setCurrentText", Q_ARG(QString, "hilos"));

        hijo<QPushButton>(v, "ejecutar")->click();
        esperar(v);
        CHECK(dialogos.last().contains("compilar") && dialogos.last().contains("6 combinaciones"));
        auto* resultados = hijo<QTabWidget>(v, "resultados");
        CHECK(resultados->count() == 2);
        auto* tabla = qobject_cast<QTableWidget*>(resultados->widget(1));
        CHECK(tabla && tabla->rowCount() == 6);
        CHECK(QFile::exists(dir.filePath("resultados/suma.csv")));
        captura(0, "gui_experimento");

        hijo<QLineEdit>(v, "curso")->setText("Computación Paralela y Distribuida");
        hijo<QLineEdit>(v, "laboratorio")->setText("Laboratorio 1");
        hijo<QPlainTextEdit>(v, "integrantes")->setPlainText("Integrante 1\nIntegrante 2");
        hijo<QPlainTextEdit>(v, "preguntas")->setPlainText("¿Escala?\nSí.\n\n¿Por qué?\nPorque sí.");
        lista->setCurrentRow(0);   // sin logo: la prueba no usa la red
        hijo<QCheckBox>(v, "compilarPdf")->setChecked(!capturas.isEmpty());
        hijo<QPushButton>(v, "generar")->click();
        esperar(v);
        const QString estado = hijo<QLabel>(v, "estadoInforme")->text();
        CHECK(!estado.startsWith("Error"));
        CHECK(QFile::exists(dir.filePath("informes_pdf/suma.informe_gui/informe.tex")));
        CHECK(QFile::exists(dir.filePath("suma.informe_gui.json")));
        captura(1, "gui_informe");
        captura(2, "gui_equipo");

        // Un proyecto escrito a mano, con variantes, se abre y se ejecuta tal cual.
        {
            std::ofstream out(dir.filePath("var.json").toStdWString().c_str());
            out << R"({"nombre":"var","fuente":"suma.cpp","repeticiones":1,"parametros":{"n":[10,20]},
                       "variantes":{"uno":{"args":["{n}","1"]},"dos":{"args":["{n}","2"]}},"referencia":"uno"})";
        }
        CHECK(v.abrirProyecto(dir.filePath("var.json")));
        hijo<QPushButton>(v, "ejecutar")->click();
        esperar(v);
        CHECK(resultados->count() == 2);
        tabla = qobject_cast<QTableWidget*>(resultados->widget(1));
        CHECK(tabla && tabla->rowCount() == 4);
        CHECK(!v.abrirProyecto(dir.filePath("no_existe.json")) && dialogos.last().contains("no se pudo leer"));
        if (!capturas.isEmpty()) {
            std::printf("%s\n", estado.toUtf8().constData());
            QFile::remove(capturas + "/gui_informe.pdf");
            QFile::copy(dir.filePath("informes_pdf/suma.informe_gui/informe.pdf"), capturas + "/gui_informe.pdf");
        }
    } else {
        std::puts("(sin g++: se omite la ejecución)");
    }

    std::printf("%d/%d comprobaciones correctas (interfaz)\n", g_total - g_failed, g_total);
    return g_failed == 0 ? 0 : 1;
}
