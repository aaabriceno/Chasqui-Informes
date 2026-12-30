#include "grafica.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>

using chasqui::TablaCsv;

namespace {

bool empieza(const std::string& s, const char* prefijo) { return s.rfind(prefijo, 0) == 0; }

bool es_numero(const std::string& s, double* valor = nullptr) {
    bool ok = false;
    const double v = QString::fromStdString(s).toDouble(&ok);   // ignora el idioma del sistema
    if (ok && std::isfinite(v)) {
        if (valor) *valor = v;
        return true;
    }
    return false;
}

// Índice de la primera columna de resultados: lo anterior son entradas (variante y parámetros).
std::size_t primera_medida(const TablaCsv& t) {
    for (std::size_t i = 0; i < t.cabecera.size(); ++i)
        if (empieza(t.cabecera[i], "t_mediana_")) return i;
    return t.cabecera.size();
}

bool es_secundaria(const std::string& c) {
    return empieza(c, "t_media_") || empieza(c, "t_desv_") || empieza(c, "t_min_") || empieza(c, "t_max_") ||
           c == "fuente_tiempo" || c == "error";
}

bool columna_numerica(const TablaCsv& t, std::size_t j) {
    for (const auto& f : t.filas)
        if (es_numero(f[j])) return true;
    return false;
}

// Marcas "bonitas" (1, 2, 5 x 10^k) que cubren [lo, hi].
std::vector<double> marcas_agradables(double lo, double hi, int deseadas = 5) {
    if (!(hi > lo)) hi = lo + 1;
    const double bruto = (hi - lo) / deseadas;
    const double magnitud = std::pow(10.0, std::floor(std::log10(bruto)));
    const double r = bruto / magnitud;
    const double paso = (r <= 1 ? 1 : r <= 2 ? 2 : r <= 5 ? 5 : 10) * magnitud;
    std::vector<double> marcas;
    for (double v = std::floor(lo / paso) * paso; v < hi + paso * 0.999; v += paso)
        marcas.push_back(std::abs(v) < paso * 1e-9 ? 0.0 : v);
    return marcas;
}

const QColor kColores[] = {"#0072B2", "#D55E00", "#009E73", "#CC79A7",
                           "#E69F00", "#56B4E9", "#7F7F7F", "#332288"};

// Nombres de parámetros que significan "cuántas unidades de cómputo": ahí tiene sentido
// comparar contra el speedup ideal.
bool es_escala(const std::string& c) {
    for (const char* n : {"hilos", "threads", "procesos", "p", "np", "nthreads"})
        if (c == n) return true;
    return false;
}

} // namespace

QString titulo_columna(const std::string& c) {
    if (empieza(c, "t_mediana_")) return "Tiempo (" + QString::fromStdString(c.substr(10)) + ")";
    if (c == "speedup") return "Speedup";
    if (c == "eficiencia") return "Eficiencia";
    return QString::fromStdString(c);
}

QString etiqueta_numero(double v) {
    const double a = std::abs(v);
    const bool entero = v == std::floor(v) && a < 1e15;
    if (entero && a >= 1e6 && std::fmod(a, 1e6) == 0) return QString::number(v / 1e6, 'f', 0) + "M";
    if (entero && a >= 1e4 && std::fmod(a, 1e3) == 0) return QString::number(v / 1e3, 'f', 0) + "k";
    if (entero) return QString::number(v, 'f', 0);
    return QString::number(v, 'g', 4);
}

std::vector<SerieGrafica> series_de_tabla(const TablaCsv& t, const std::string& x, const std::string& y) {
    const auto pos = [&](const std::string& c) -> std::size_t {
        const auto it = std::find(t.cabecera.begin(), t.cabecera.end(), c);
        return static_cast<std::size_t>(it - t.cabecera.begin());
    };
    const std::size_t ix = pos(x), iy = pos(y), fin = primera_medida(t);
    std::vector<SerieGrafica> series;
    if (ix >= t.cabecera.size() || iy >= t.cabecera.size()) return series;

    std::map<std::string, std::size_t> indice;
    for (const auto& f : t.filas) {
        double vx = 0, vy = 0;
        if (!es_numero(f[ix], &vx) || !es_numero(f[iy], &vy)) continue;
        std::string nombre;
        for (std::size_t j = 0; j < fin; ++j) {
            if (j == ix) continue;
            if (!nombre.empty()) nombre += ", ";
            nombre += t.cabecera[j] == "variante" ? f[j] : t.cabecera[j] + " = " + f[j];
        }
        auto [it, nueva] = indice.try_emplace(nombre, series.size());
        if (nueva) series.push_back({QString::fromStdString(nombre), {}});
        series[it->second].puntos.emplace_back(vx, vy);
    }
    for (auto& s : series)
        std::sort(s.puntos.begin(), s.puntos.end(), [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });
    return series;
}

Grafica::Grafica(QWidget* padre) : QWidget(padre) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(minimumSizeHint());
}

void Grafica::poner(const QString& ejeX, const QString& ejeY, std::vector<SerieGrafica> series, bool lineaIdeal,
                    bool logX) {
    ejeX_ = ejeX;
    ejeY_ = ejeY;
    series_ = std::move(series);
    ideal_ = lineaIdeal;
    logX_ = logX;
    update();
}

void Grafica::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor fondo = palette().color(QPalette::Base);
    const QColor tinta = palette().color(QPalette::WindowText);
    QColor rejilla = tinta;
    rejilla.setAlpha(40);
    p.fillRect(rect(), fondo);
    const QFontMetrics fm(font());

    if (series_.empty()) {
        p.setPen(tinta);
        p.drawText(rect(), Qt::AlignCenter, "No hay datos para graficar con estas columnas.");
        return;
    }

    // Rangos de los datos.
    double xmin = INFINITY, xmax = -INFINITY, ymin = INFINITY, ymax = -INFINITY;
    std::set<double> xs;
    for (const auto& s : series_)
        for (const auto& q : s.puntos) {
            xmin = std::min(xmin, q.x()); xmax = std::max(xmax, q.x());
            ymin = std::min(ymin, q.y()); ymax = std::max(ymax, q.y());
            xs.insert(q.x());
        }
    const bool log = logX_ && xmin > 0;
    const bool dibujaIdeal = ideal_ && xmin > 0;
    if (dibujaIdeal) ymax = std::max(ymax, xmax);
    if (xmax <= xmin) { xmax = xmin + 1; if (!log) xmin -= 1; }
    const std::vector<double> marcasY = marcas_agradables(ymin >= 0 ? 0.0 : ymin, ymax);
    const double y0 = marcasY.front(), y1 = marcasY.back();
    std::vector<double> marcasX;
    if (xs.size() <= 12) marcasX.assign(xs.begin(), xs.end());
    else marcasX = marcas_agradables(xmin, xmax);

    // Leyenda arriba, con saltos de línea si no cabe.
    const int alto = fm.height();
    int izq = 12 + alto + 8, der = 20, sup = 12, inf = alto * 2 + 14;
    for (double v : marcasY) izq = std::max(izq, 12 + alto + 8 + fm.horizontalAdvance(etiqueta_numero(v)) + 8);
    const bool conLeyenda = series_.size() > 1 || dibujaIdeal;
    std::vector<QRect> cajas;   // posición de cada entrada de leyenda
    int altoLeyenda = 0;
    std::vector<QString> nombres;
    for (const auto& s : series_) nombres.push_back(s.nombre);
    if (dibujaIdeal) nombres.push_back("Ideal");
    if (conLeyenda) {
        int x = izq, fila = 0;
        for (const auto& n : nombres) {
            const int ancho = 28 + fm.horizontalAdvance(n) + 16;
            if (x + ancho > width() - der && x > izq) { x = izq; ++fila; }
            cajas.emplace_back(x, sup + fila * (alto + 6), ancho, alto + 6);
            x += ancho;
        }
        altoLeyenda = (cajas.back().bottom() - sup) + 10;
    }
    const QRectF area(izq, sup + altoLeyenda, std::max(50, width() - izq - der),
                      std::max(50, height() - sup - altoLeyenda - inf));

    const auto fx = [&](double v) { return log ? std::log(v) : v; };
    const double pad = 18;   // píxeles libres a cada lado para no pegar los puntos al eje
    const auto px = [&](double v) {
        const double t = (fx(v) - fx(xmin)) / (fx(xmax) - fx(xmin));
        return area.left() + pad + t * (area.width() - 2 * pad);
    };
    const auto py = [&](double v) { return area.bottom() - (v - y0) / (y1 - y0) * area.height(); };

    // Rejilla y marcas.
    p.setPen(QPen(rejilla, 1));
    for (double v : marcasY) p.drawLine(QPointF(area.left(), py(v)), QPointF(area.right(), py(v)));
    for (double v : marcasX) p.drawLine(QPointF(px(v), area.top()), QPointF(px(v), area.bottom()));
    p.setPen(tinta);
    for (double v : marcasY)
        p.drawText(QRectF(0, py(v) - alto, area.left() - 6, alto * 2), Qt::AlignRight | Qt::AlignVCenter,
                   etiqueta_numero(v));
    for (double v : marcasX)
        p.drawText(QRectF(px(v) - 40, area.bottom() + 4, 80, alto), Qt::AlignHCenter | Qt::AlignTop,
                   etiqueta_numero(v));
    p.drawLine(area.bottomLeft(), area.bottomRight());
    p.drawLine(area.topLeft(), area.bottomLeft());
    p.drawText(QRectF(area.left(), area.bottom() + alto + 8, area.width(), alto + 4), Qt::AlignCenter,
               ejeX_ + (log ? " (escala log)" : ""));
    p.save();
    p.translate(12, area.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-area.height() / 2, -alto, area.height(), alto * 2), Qt::AlignCenter, ejeY_);
    p.restore();

    // Ideal (y = x), series y puntos.
    if (dibujaIdeal) {
        QPen punteada(QColor(127, 127, 127), 1.5, Qt::DashLine);
        p.setPen(punteada);
        p.drawLine(QPointF(px(xmin), py(xmin)), QPointF(px(xmax), py(xmax)));
    }
    for (std::size_t i = 0; i < series_.size(); ++i) {
        const QColor c = kColores[i % std::size(kColores)];
        p.setPen(QPen(c, 2.2));
        QPolygonF linea;
        for (const auto& q : series_[i].puntos) linea << QPointF(px(q.x()), py(q.y()));
        p.drawPolyline(linea);
        p.setBrush(c);
        for (const auto& q : linea) p.drawEllipse(q, 3.6, 3.6);
        p.setBrush(Qt::NoBrush);
    }

    // Leyenda.
    if (conLeyenda) {
        for (std::size_t i = 0; i < nombres.size(); ++i) {
            const QRect& r = cajas[i];
            const bool esIdeal = dibujaIdeal && i == nombres.size() - 1;
            const QColor c = esIdeal ? QColor(127, 127, 127) : kColores[i % std::size(kColores)];
            p.setPen(esIdeal ? QPen(c, 1.5, Qt::DashLine) : QPen(c, 2.2));
            p.drawLine(r.left(), r.center().y(), r.left() + 20, r.center().y());
            p.setPen(tinta);
            p.drawText(QRect(r.left() + 26, r.top(), r.width() - 26, r.height()), Qt::AlignVCenter | Qt::AlignLeft,
                       nombres[i]);
        }
    }
}

QWidget* crear_vista_grafica(const TablaCsv& t) {
    const std::size_t fin = primera_medida(t);
    std::vector<std::string> entradas, salidas;
    for (std::size_t j = 0; j < t.cabecera.size(); ++j) {
        const std::string& c = t.cabecera[j];
        if (j < fin && c != "variante" && columna_numerica(t, j)) entradas.push_back(c);
        if (j >= fin && !es_secundaria(c) && columna_numerica(t, j)) salidas.push_back(c);
    }
    if (entradas.empty() || salidas.empty()) return nullptr;

    // Por defecto: speedup contra la cantidad de hilos/procesos; si no hay, tiempo contra el
    // parámetro con más valores distintos.
    std::string x = entradas.front();
    std::size_t mejor = 0;
    for (const auto& c : entradas) {
        if (es_escala(c)) { x = c; mejor = SIZE_MAX; break; }
        const std::size_t j = static_cast<std::size_t>(std::find(t.cabecera.begin(), t.cabecera.end(), c) - t.cabecera.begin());
        std::set<std::string> distintos;
        for (const auto& f : t.filas) distintos.insert(f[j]);
        if (distintos.size() > mejor) { mejor = distintos.size(); x = c; }
    }
    std::string y = salidas.front();
    if (std::find(salidas.begin(), salidas.end(), "speedup") != salidas.end()) y = "speedup";

    auto* panel = new QWidget;
    auto* cuerpo = new QVBoxLayout(panel);
    auto* fila = new QHBoxLayout;
    auto* comboY = new QComboBox;
    comboY->setObjectName("graficaY");
    for (const auto& c : salidas) comboY->addItem(titulo_columna(c), QString::fromStdString(c));
    comboY->setCurrentIndex(comboY->findData(QString::fromStdString(y)));
    auto* comboX = new QComboBox;
    comboX->setObjectName("graficaX");
    for (const auto& c : entradas) comboX->addItem(titulo_columna(c), QString::fromStdString(c));
    comboX->setCurrentIndex(comboX->findData(QString::fromStdString(x)));
    auto* logX = new QCheckBox("Escala logarítmica en X");
    auto* guardar = new QPushButton("Guardar imagen...");
    fila->addWidget(new QLabel("Mostrar:"));
    fila->addWidget(comboY);
    fila->addWidget(new QLabel("según:"));
    fila->addWidget(comboX);
    fila->addWidget(logX);
    fila->addStretch(1);
    fila->addWidget(guardar);
    auto* grafica = new Grafica;
    grafica->setObjectName("grafica");
    cuerpo->addLayout(fila);
    cuerpo->addWidget(grafica, 1);

    // La tabla se copia para que la gráfica siga funcionando aunque el panel viva más que el llamador.
    auto datos = std::make_shared<TablaCsv>(t);
    auto redibujar = [=] {
        const std::string cx = comboX->currentData().toString().toStdString();
        const std::string cy = comboY->currentData().toString().toStdString();
        auto series = series_de_tabla(*datos, cx, cy);
        if (series.size() == 1 && series[0].nombre.isEmpty()) series[0].nombre = titulo_columna(cy);
        grafica->poner(titulo_columna(cx), titulo_columna(cy), std::move(series),
                       cy == "speedup" && es_escala(cx), logX->isChecked());
    };
    QObject::connect(comboX, &QComboBox::currentIndexChanged, panel, redibujar);
    QObject::connect(comboY, &QComboBox::currentIndexChanged, panel, redibujar);
    QObject::connect(logX, &QCheckBox::toggled, panel, redibujar);
    QObject::connect(guardar, &QPushButton::clicked, panel, [panel, grafica] {
        const QString ruta = QFileDialog::getSaveFileName(panel, "Guardar la gráfica", "grafica.png", "Imagen PNG (*.png)");
        if (ruta.isEmpty()) return;
        if (!grafica->grab().save(ruta, "PNG")) QMessageBox::warning(panel, "Chasqui", "No se pudo guardar la imagen.");
    });
    redibujar();
    return panel;
}
