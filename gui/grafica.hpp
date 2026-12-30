#pragma once
// Gráfica de resultados dibujada con Qt (sin librerías extra) para ver el resultado de un
// experimento sin salir del programa. No usa Q_OBJECT: las señales se conectan con lambdas.

#include "chasqui/csv.hpp"

#include <QPointF>
#include <QString>
#include <QWidget>

#include <string>
#include <vector>

struct SerieGrafica {
    QString nombre;
    std::vector<QPointF> puntos;   // ordenados por x
};

// Nombre legible de una columna del CSV ("t_mediana_ms" -> "Tiempo (ms)").
QString titulo_columna(const std::string& columna);

// Texto corto para un número de un eje: 1000000 -> "1M", 2048 -> "2048", 0.25 -> "0.25".
QString etiqueta_numero(double valor);

// Una serie por cada combinación de las demás columnas de entrada (variante y parámetros).
// Se omiten las filas sin valor numérico (por ejemplo, las que fallaron).
std::vector<SerieGrafica> series_de_tabla(const chasqui::TablaCsv& tabla, const std::string& x,
                                          const std::string& y);

class Grafica : public QWidget {
public:
    explicit Grafica(QWidget* padre = nullptr);
    void poner(const QString& ejeX, const QString& ejeY, std::vector<SerieGrafica> series,
               bool lineaIdeal, bool logX);
    std::size_t cantidadSeries() const { return series_.size(); }

    QSize sizeHint() const override { return {640, 400}; }
    QSize minimumSizeHint() const override { return {320, 240}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString ejeX_, ejeY_;
    std::vector<SerieGrafica> series_;
    bool ideal_ = false;
    bool logX_ = false;
};

// Panel con selectores de ejes y la gráfica. Devuelve nullptr si la tabla no tiene qué graficar.
QWidget* crear_vista_grafica(const chasqui::TablaCsv& tabla);
