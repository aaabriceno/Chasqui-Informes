#include "ventana.hpp"

#include <QApplication>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    Ventana ventana;
    ventana.show();
    const QStringList args = app.arguments();   // informes-gui [proyecto.json]
    if (args.size() > 1) ventana.abrirProyecto(args.at(1));
    return app.exec();
}
