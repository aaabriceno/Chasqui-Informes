#pragma once
// Ventana principal: un asistente de cuatro pasos (programa, pruebas, resultados, informe).
// Sin Q_OBJECT (no necesita moc): las señales se conectan con lambdas.
// El formulario produce el mismo JSON que usa la línea de órdenes, así que las validaciones
// son las del núcleo.

#include "chasqui/proyecto.hpp"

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
class QStackedWidget;
class QTableWidget;
class QTabWidget;
class QGroupBox;

class Ventana : public QMainWindow {
public:
    enum Paso { PasoPrograma, PasoPruebas, PasoResultados, PasoInforme, PaginaEquipo };

    Ventana();
    ~Ventana() override;

    bool ocupado() const { return ocupado_; }
    // Carga un proyecto .json: se ejecuta tal cual (admite variantes y varios experimentos).
    bool abrirProyecto(const QString& archivo);
    // Busca proyectos .json dentro de `carpeta`: abre el único que haya, o pregunta cuál.
    bool abrirCarpeta(const QString& carpeta);
    // Copia el programa de ejemplo a `carpeta` (sin pisar uno modificado) y rellena el formulario.
    bool cargarEjemplo(const QString& carpeta);
    void irAPaso(int paso);

protected:
    void closeEvent(QCloseEvent* evento) override;

private:
    QWidget* crearPasoPrograma();
    QWidget* crearPasoPruebas();
    QWidget* crearPasoResultados();
    QWidget* crearPasoInforme();
    QWidget* crearPaginaEquipo();

    std::string proyectoDelFormulario() const;      // JSON
    chasqui::Proyecto proyectoActual(std::filesystem::path& carpeta) const;
    void actualizarEscala();
    void actualizarReferencia();
    void recordarProyecto(const std::filesystem::path& archivo);
    void refrescarRecientes();
    void agregarVariantes(const QStringList& nombres);
    void elegirProgramaDeVariante();
    void actualizarPlan();                          // vista previa de lo que se va a ejecutar
    void elegirFuente();
    void guardarProyecto();
    void volverAlFormulario();
    void ejecutar();
    void mostrarResultados(const std::filesystem::path& csv, const std::string& nombre);

    void filtrarUniversidades(const QString& texto);
    QString logoElegido() const;
    void verLogo();
    void mostrarImagenLogo(const std::filesystem::path& imagen);
    std::string informeDelFormulario(const chasqui::Proyecto& p, const std::filesystem::path& carpeta,
                                     QStringList& avisos) const;
    void abrirInforme();
    void restaurarInforme(const std::filesystem::path& archivo);
    void generarInforme();
    void elegirCarpetaInforme();

    void enSegundoPlano(std::function<void()> trabajo, std::function<void()> alTerminar);
    void registrar(const QString& linea);
    void error(const QString& mensaje);

    // Navegación
    QListWidget* pasos_ = nullptr;
    QStackedWidget* paginas_ = nullptr;
    QPushButton* atras_ = nullptr;
    QPushButton* siguiente_ = nullptr;

    // Programa y pruebas
    QWidget* formulario_ = nullptr;
    QLabel* origen_ = nullptr;
    QLabel* avisoProyecto_ = nullptr;
    QPushButton* volver_ = nullptr;
    QLineEdit* fuente_ = nullptr;
    QLineEdit* args_ = nullptr;
    QLineEdit* flags_ = nullptr;
    QTableWidget* parametros_ = nullptr;
    QTableWidget* metricas_ = nullptr;
    QTableWidget* variantes_ = nullptr;
    QGroupBox* cajaRecientes_ = nullptr;
    QListWidget* recientes_ = nullptr;
    QComboBox* referencia_ = nullptr;
    bool referenciaElegida_ = false;
    QSpinBox* repeticiones_ = nullptr;
    QSpinBox* calentamiento_ = nullptr;
    QSpinBox* timeout_ = nullptr;
    QComboBox* unidad_ = nullptr;
    QComboBox* escala_ = nullptr;
    QLineEdit* base_ = nullptr;
    QLabel* plan_ = nullptr;
    bool escalaElegida_ = false;   // true: la persona eligió; no se cambia sola

    // Resultados
    QLabel* planEjecutar_ = nullptr;
    QLabel* estadoEjecucion_ = nullptr;
    QPushButton* ejecutar_ = nullptr;
    QPushButton* cancelar_ = nullptr;
    QPushButton* abrirResultados_ = nullptr;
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
    QLineEdit* carpetaInforme_ = nullptr;
    QLineEdit* nombreInforme_ = nullptr;
    QPushButton* abrirCarpetaInforme_ = nullptr;
    QCheckBox* compilarPdf_ = nullptr;
    QPushButton* generar_ = nullptr;
    QPushButton* abrirPdf_ = nullptr;
    QLabel* estadoInforme_ = nullptr;

    std::filesystem::path proyectoAbierto_;   // vacío = se usa el formulario
    std::filesystem::path pdf_;
    std::filesystem::path carpetaResultados_;

    std::thread hilo_;
    std::atomic<bool> cancelado_{false};
    bool ocupado_ = false;
    bool cerrarAlTerminar_ = false;
};
