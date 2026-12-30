// Prueba de la interfaz: rellena el formulario como lo haría una persona, ejecuta un barrido
// y genera el informe. Con CHASQUI_CAPTURAS=<carpeta> guarda imágenes de cada pestaña.
#include "ventana.hpp"
#include "grafica.hpp"

#include "chasqui/compiler.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cmath>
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
    const QString capturas = qEnvironmentVariable("CHASQUI_CAPTURAS");

    // Los ajustes de la prueba van a una carpeta temporal, no a los de la persona.
    QCoreApplication::setOrganizationName("ChasquiPruebas");
    QCoreApplication::setApplicationName("ChasquiPruebas");
    QTemporaryDir ajustes;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ajustes.path());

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

    // Funciones de la gráfica que no necesitan ventana.
    CHECK(etiqueta_numero(1000000) == "1M" && etiqueta_numero(40000000) == "40M");
    CHECK(etiqueta_numero(100000) == "100k" && etiqueta_numero(2048) == "2048" && etiqueta_numero(0.25) == "0.25");
    CHECK(titulo_columna("t_mediana_ms") == "Tiempo (ms)" && titulo_columna("gflops") == "gflops");
    {
        const auto t = chasqui::leer_csv("variante,n,hilos,t_mediana_ms,speedup,error\n"
                                         "a,10,2,5,2,\n" "a,10,1,10,1,\n" "b,10,1,8,1,\n" "b,10,2,,,fallo\n");
        const auto series = series_de_tabla(t, "hilos", "speedup");
        CHECK(series.size() == 2);                                    // a y b (n = 10 va en el nombre)
        CHECK(series.size() == 2 && series[0].puntos.size() == 2 && series[1].puntos.size() == 1);
        CHECK(series.size() == 2 && series[0].puntos[0].x() == 1 && series[0].puntos[1].x() == 2);   // ordenado por x
        CHECK(series_de_tabla(t, "no_existe", "speedup").empty());
    }

    Ventana v;
    auto captura = [&](int pestana, const char* nombre) {
        if (capturas.isEmpty()) return;
        v.irAPaso(pestana);
        QCoreApplication::processEvents();
        v.grab().save(capturas + "/" + nombre + ".png");
    };

    CHECK(hijo<QStackedWidget>(v, "paginas")->currentIndex() == Ventana::PasoPrograma);
    captura(Ventana::PasoPrograma, "paso1");
    // "Siguiente" sin programa no avanza.
    hijo<QPushButton>(v, "siguiente")->click();
    CHECK(hijo<QStackedWidget>(v, "paginas")->currentIndex() == Ventana::PasoPrograma);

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

    if (chasqui::find_in_path("g++")) {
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
        auto* tabla = resultados->widget(1)->findChild<QTableWidget*>();
        CHECK(tabla && tabla->rowCount() == 6);
        CHECK(QFile::exists(dir.filePath("resultados/suma.csv")));
        captura(Ventana::PasoResultados, "paso3");

        hijo<QLineEdit>(v, "curso")->setText("Computación Paralela y Distribuida");
        hijo<QLineEdit>(v, "laboratorio")->setText("Laboratorio 1");
        hijo<QPlainTextEdit>(v, "integrantes")->setPlainText("Integrante 1\nIntegrante 2");
        hijo<QPlainTextEdit>(v, "preguntas")->setPlainText("¿Escala?\nSí.\n\n¿Por qué?\nPorque sí.");
        lista->setCurrentRow(0);   // sin logo: la prueba no usa la red
        hijo<QCheckBox>(v, "compilarPdf")->setChecked(!capturas.isEmpty());
        // Se guarda donde la persona elija, con un nombre automático.
        QTemporaryDir elegida;
        hijo<QLineEdit>(v, "carpetaInforme")->setText(elegida.path());
        const QString guardado = capturas.isEmpty() ? "Informe - Laboratorio 1_latex/informe.tex"
                                                    : "Informe - Laboratorio 1.pdf";
        hijo<QPushButton>(v, "generar")->click();
        esperar(v);
        CHECK(QFile::exists(elegida.filePath(guardado)));
        CHECK(QSettings().value("informe/carpeta").toString() == elegida.path());

        // Reemplazar un informe existente se pregunta antes.
        const auto preguntas = dialogos.size();
        hijo<QPushButton>(v, "generar")->click();
        esperar(v);
        CHECK(dialogos.size() == preguntas + 1 && dialogos.last().contains("Ya existe"));

        // Un nombre escrito a mano se limpia y no puede salir de la carpeta.
        hijo<QLineEdit>(v, "nombreInforme")->setText("../mi:informe?.pdf");
        hijo<QPushButton>(v, "generar")->click();
        esperar(v);
        CHECK(QFile::exists(elegida.filePath(capturas.isEmpty() ? ".._mi_informe__latex/informe.tex"
                                                                : ".._mi_informe_.pdf")));
        hijo<QLineEdit>(v, "nombreInforme")->clear();
        const QString estado = hijo<QLabel>(v, "estadoInforme")->text();
        CHECK(!estado.startsWith("Error"));
        CHECK(QFile::exists(dir.filePath("informes_pdf/suma.informe_gui/informe.tex")));
        CHECK(QFile::exists(dir.filePath("suma.informe_gui.json")));
        captura(Ventana::PasoInforme, "paso4");
        captura(Ventana::PaginaEquipo, "equipo");

        // Un proyecto escrito a mano, con variantes, se abre y se ejecuta tal cual.
        {
            std::ofstream out(dir.filePath("var.json").toStdWString().c_str());
            out << R"({"nombre":"var","fuente":"suma.cpp","repeticiones":1,"parametros":{"n":[10,20]},
                       "variantes":{"uno":{"args":["{n}","1"]},"dos":{"args":["{n}","2"]}},"referencia":"uno"})";
        }
        CHECK(v.abrirProyecto(dir.filePath("var.json")));
        {   // Recientes: el proyecto abierto queda primero y se puede reabrir con un clic.
            CHECK(QSettings().value("recientes").toStringList().value(0).endsWith("var.json"));
            auto* listaRecientes = hijo<QListWidget>(v, "recientes");
            CHECK(listaRecientes->count() >= 1 && listaRecientes->item(0)->text().startsWith("var.json"));
            QTemporaryDir vacia, unica;
            CHECK(!v.abrirCarpeta(vacia.path()) && dialogos.last().contains("no hay proyectos"));
            QFile::copy(dir.filePath("var.json"), unica.filePath("p.json"));
            { std::ofstream(unica.filePath("notas.json").toStdString()) << "{}"; }   // JSON que no es un proyecto
            CHECK(v.abrirCarpeta(unica.path()));
            CHECK(QSettings().value("recientes").toStringList().value(0).endsWith("p.json"));
            CHECK(QSettings().value("recientes").toStringList().size() == 2);
            hijo<QPushButton>(v, "olvidarRecientes")->click();
            CHECK(QSettings().value("recientes").toStringList().isEmpty() && listaRecientes->count() == 0);
        }
        CHECK(v.abrirProyecto(dir.filePath("var.json")));
        hijo<QPushButton>(v, "ejecutar")->click();
        esperar(v);
        CHECK(resultados->count() == 2);
        tabla = resultados->widget(1)->findChild<QTableWidget*>();
        CHECK(tabla && tabla->rowCount() == 4);
        CHECK(!v.abrirProyecto(dir.filePath("no_existe.json")) && dialogos.last().contains("no se pudo leer"));
        if (!capturas.isEmpty()) {
            std::printf("%s\n", estado.toUtf8().constData());
            QFile::remove(capturas + "/gui_informe.pdf");
            QFile::copy(dir.filePath("informes_pdf/suma.informe_gui/informe.pdf"), capturas + "/gui_informe.pdf");
        }

        // El ejemplo se carga con un clic, se ejecuta tal cual y produce speedup.
        hijo<QPushButton>(v, "volver")->click();
        QTemporaryDir otra;
        CHECK(v.cargarEjemplo(otra.path()));
        CHECK(QFile::exists(otra.filePath("ejemplo_pi.cpp")));
        CHECK(hijo<QStackedWidget>(v, "paginas")->currentIndex() == Ventana::PasoPruebas);
        captura(Ventana::PasoPruebas, "paso2");
        v.irAPaso(Ventana::PasoResultados);
        hijo<QPushButton>(v, "ejecutar")->click();
        esperar(v);
        CHECK(dialogos.last().contains("8 combinaciones"));
        tabla = resultados->widget(resultados->count() - 1)->findChild<QTableWidget*>();
        CHECK(tabla && tabla->rowCount() == 8);
        QStringList columnas;
        for (int i = 0; tabla && i < tabla->columnCount(); ++i)
            if (!tabla->isColumnHidden(i)) columnas << tabla->horizontalHeaderItem(i)->text();
        CHECK(columnas.contains("Speedup") && columnas.contains("Tiempo (ms)"));
        // El programa recibió los números completos: si no, pi no sale.
        for (int j = 0; tabla && j < tabla->columnCount(); ++j) {
            const QString nombre = tabla->horizontalHeaderItem(j)->text();
            for (int i = 0; i < tabla->rowCount(); ++i) {
                const QString valor = tabla->item(i, j)->text();
                if (nombre == "pi") CHECK(std::fabs(valor.toDouble() - 3.14159265) < 1e-3);
                if (nombre == "pasos") CHECK(valor == "10000000" || valor == "40000000");
            }
        }
        CHECK(!columnas.contains("fuente_tiempo") && !columnas.contains("error"));
        captura(Ventana::PasoResultados, "paso3_ejemplo");

        // La gráfica: speedup contra hilos, una serie por cada cantidad de pasos.
        auto* grafica = static_cast<Grafica*>(resultados->widget(resultados->count() - 1)->findChild<QWidget*>("grafica"));
        CHECK(grafica && grafica->cantidadSeries() == 2);
        auto* comboY = resultados->widget(resultados->count() - 1)->findChild<QComboBox*>("graficaY");
        auto* comboX = resultados->widget(resultados->count() - 1)->findChild<QComboBox*>("graficaX");
        CHECK(comboY && comboY->currentText() == "Speedup" && comboX && comboX->currentText() == "hilos");
        if (comboX) comboX->setCurrentIndex(comboX->findText("pasos"));
        CHECK(grafica && grafica->cantidadSeries() == 4);   // una por cada cantidad de hilos
        if (comboX) comboX->setCurrentIndex(comboX->findText("hilos"));
        if (!capturas.isEmpty() && grafica) {
            QWidget* panel = grafica->parentWidget();
            panel->resize(900, 560);
            panel->grab().save(capturas + "/grafica.png", "PNG");
        }

        // Versiones: la secuencial no recibe "hilos"; el speedup de la paralela es contra ella.
        v.irAPaso(Ventana::PasoPruebas);
        hijo<QPushButton>(v, "atajoCpuGpu")->click();
        auto* variantes = hijo<QTableWidget>(v, "variantes");
        CHECK(variantes->rowCount() == 2 && variantes->item(0, 0)->text() == "cpu");
        hijo<QPushButton>(v, "atajoCpuGpu")->click();
        CHECK(variantes->rowCount() == 2);   // el atajo no repite
        variantes->item(0, 0)->setText("secuencial");
        variantes->item(1, 0)->setText("paralela");
        variantes->setItem(0, 3, new QTableWidgetItem("{pasos} 1"));
        variantes->setItem(0, 4, new QTableWidgetItem("hilos"));
        auto* referencia = hijo<QComboBox>(v, "referencia");
        CHECK(referencia->currentText() == "secuencial");   // la primera queda de referencia
        CHECK(hijo<QLabel>(v, "plan")->text().contains("10 combinaciones"));   // 2 + 8
        captura(Ventana::PasoPruebas, "paso2_versiones");
        hijo<QPushButton>(v, "ejecutar")->click();
        esperar(v);
        CHECK(dialogos.last().contains("10 combinaciones"));
        tabla = resultados->widget(resultados->count() - 1)->findChild<QTableWidget*>();
        CHECK(tabla && tabla->rowCount() == 10);
        bool hayVariante = false;
        for (int j = 0; tabla && j < tabla->columnCount(); ++j) {
            if (tabla->horizontalHeaderItem(j)->text() != "variante") continue;
            hayVariante = true;
            for (int i = 0; i < tabla->rowCount(); ++i) {
                const QString nombre = tabla->item(i, j)->text();
                CHECK(nombre == "secuencial" || nombre == "paralela");
            }
        }
        CHECK(hayVariante);
        grafica = static_cast<Grafica*>(resultados->widget(resultados->count() - 1)->findChild<QWidget*>("grafica"));
        CHECK(grafica && grafica->cantidadSeries() >= 2);
    } else {
        std::puts("(sin g++: se omite la ejecución)");
    }

    std::printf("%d/%d comprobaciones correctas (interfaz)\n", g_total - g_failed, g_total);
    return g_failed == 0 ? 0 : 1;
}
