#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace informes {

/*
    Convierte un texto en una celda CSV válida (RFC 4180): si contiene coma,
    comillas o salto de línea, se envuelve en comillas y las comillas internas
    se duplican.
*/
std::string csv_escapar(std::string_view celda);

/*
    Número -> texto, sin depender del idioma del sistema (siempre punto decimal).
    NaN e infinito se escriben como celda vacía.
*/
std::string csv_numero(double valor);

/*
    Acumula filas y comprueba que todas tengan el mismo número de columnas.
    Lanza std::invalid_argument si la cabecera está vacía o si una fila no coincide.
*/

class CsvWriter {
public:
    explicit CsvWriter(const std::vector<std::string>& cabecera);
    void agregar_fila(const std::vector<std::string>& celdas);
    const std::string& str() const { return texto_; }

private:
    void agregarAlFinal_Fila(const std::vector<std::string>& celdas);
    std::size_t columnas_;
    std::string texto_;
};

} // namespace informes

namespace informes {

// Lee un CSV (RFC 4180): primera fila = cabecera. Lanza std::invalid_argument si hay
// comillas sin cerrar o filas con un número de columnas distinto al de la cabecera.
struct TablaCsv {
    std::vector<std::string> cabecera;
    std::vector<std::vector<std::string>> filas;
};
TablaCsv leer_csv(std::string_view texto);

} // namespace informes
