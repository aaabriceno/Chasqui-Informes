#pragma once
// Ventana principal. Sin Q_OBJECT (no necesita moc): las señales se conectan con lambdas.
// El formulario produce el mismo JSON que usa la línea de órdenes, así que las validaciones
// son las del núcleo.

#include "informes/proyecto.hpp"

#include <QMainWindow>
#include <QString>

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;

class Ventana : public QMainWindow {
public:
    Ventana();
    ~Ventana() override;

    bool ocupado() const { return ocupado_; }
    // Carga un proyecto .json: se ejecuta tal cual (admite variantes y varios experimentos).
    bool abrirProyecto(const QString& archivo);

protected:
    void closeEvent(QCloseEvent* evento) override;

private:
    QWidget* crearPestanaExperimento();
    QWidget* crearPestanaInforme();
    QWidget* crearPestanaEquipo();

    std::string proyectoDelFormulario() const;      // JSON
    informes::Proyecto proyectoActual(std::filesystem::path& carpeta) const;
    void elegirFuente();
    void guardarProyecto();
    void volverAlFormulario();
    void ejecutar();
    void mostrarResultados(const std::filesystem::path& csv, const std::string& nombre);

    void filtrarUniversidades(const QString& texto);
    QString logoElegido() const;
    void verLogo();
    std::string informeDelFormulario(const informes::Proyecto& p, const std::filesystem::path& carpeta,
                                     QStringList& avisos) const;
    void abrirInforme();
    void restaurarInforme(const std::filesystem::path& archivo);
    void generarInforme();

    void enSegundoPlano(std::function<void()> trabajo, std::function<void()> alTerminar);
    void registrar(const QString& linea);
    void error(const QString& mensaje);

    // Experimento
    QWidget* formulario_ = nullptr;
    QLabel* origen_ = nullptr;
    QPushButton* volver_ = nullptr;
    QLineEdit* fuente_ = nullptr;
    QLineEdit* args_ = nullptr;
    QLineEdit* flags_ = nullptr;
    QTableWidget* parametros_ = nullptr;
    QTableWidget* metricas_ = nullptr;
    QSpinBox* repeticiones_ = nullptr;
    QSpinBox* calentamiento_ = nullptr;
    QSpinBox* timeout_ = nullptr;
    QComboBox* unidad_ = nullptr;
    QComboBox* escala_ = nullptr;
    QLineEdit* base_ = nullptr;
    QPushButton* ejecutar_ = nullptr;
    QPushButton* cancelar_ = nullptr;
    QProgressBar* progreso_ = nullptr;
    QPlainTextEdit* registro_ = nullptr;
    QTabWidget* resultados_ = nullptr;

    // Informe
    QLineEdit* buscador_ = nullptr;
    QListWidget* universidades_ = nullptr;
    QLineEdit* logoPropio_ = nullptr;
    QLabel* vistaLogo_ = nullptr;
    QLineEdit* curso_ = nullptr;
    QLineEdit* laboratorio_ = nullptr;
    QLineEdit* titulo_ = nullptr;
    QLineEdit* docente_ = nullptr;
    QLineEdit* semestre_ = nullptr;
    QPlainTextEdit* integrantes_ = nullptr;
    QPlainTextEdit* introduccion_ = nullptr;
    QPlainTextEdit* desarrollo_ = nullptr;
    QPlainTextEdit* preguntas_ = nullptr;
    QPlainTextEdit* conclusiones_ = nullptr;
    QLineEdit* informeExterno_ = nullptr;
    QCheckBox* compilarPdf_ = nullptr;
    QPushButton* generar_ = nullptr;
    QPushButton* abrirPdf_ = nullptr;
    QLabel* estadoInforme_ = nullptr;

    std::filesystem::path proyectoAbierto_;   // vacío = se usa el formulario
    std::filesystem::path pdf_;

    std::thread hilo_;
    std::atomic<bool> cancelado_{false};
    bool ocupado_ = false;
    bool cerrarAlTerminar_ = false;
};
