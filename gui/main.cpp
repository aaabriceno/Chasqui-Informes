#include "ventana.hpp"

#include <QApplication>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("Chasqui");   // donde se recuerda la carpeta de los informes
    app.setApplicationName("Chasqui");
    Ventana ventana;
    ventana.show();
    const QStringList args = app.arguments();   // chasqui-gui [proyecto.json]
    if (args.size() > 1) ventana.abrirProyecto(args.at(1));
    return app.exec();
}
