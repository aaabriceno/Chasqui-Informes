#include "chasqui/csv.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace chasqui {

std::string csv_escapar(std::string_view celda) {
    if (celda.find_first_of(",\"\r\n") == std::string_view::npos)
        return std::string(celda);              // caso común: no hace falta nada

    std::string salida;
    salida.reserve(celda.size() + 2);
    salida += '"';
    for (char c : celda) {
        if (c == '"') salida += '"';            // " -> ""
        salida += c;
    }
    salida += '"';
    return salida;
}

std::string csv_numero(double valor) {
    if (!std::isfinite(valor)) return "";
    std::array<char, 32> buf;
    char* const tope = buf.data() + buf.size();
    const bool entero = valor == std::floor(valor) && std::fabs(valor) < 1e15;
    auto [fin, ec] = entero ? std::to_chars(buf.data(), tope, valor, std::chars_format::fixed)
                            : std::to_chars(buf.data(), tope, valor);
    if (ec != std::errc()) return "";
    return std::string(buf.data(), fin);
}

CsvWriter::CsvWriter(const std::vector<std::string>& cabecera) : columnas_(cabecera.size()) {
    if (cabecera.empty()) throw std::invalid_argument("el CSV necesita al menos una columna");
    agregarAlFinal_Fila(cabecera);
}

void CsvWriter::agregar_fila(const std::vector<std::string>& celdas) {
    if (celdas.size() != columnas_)
        throw std::invalid_argument("la fila tiene " + std::to_string(celdas.size()) +
                                    " celdas y el CSV tiene " + std::to_string(columnas_) + " columnas");
    agregarAlFinal_Fila(celdas);
}

void CsvWriter::agregarAlFinal_Fila(const std::vector<std::string>& celdas) {
    for (std::size_t i = 0; i < celdas.size(); ++i) {
        if (i > 0) texto_ += ',';
        texto_ += csv_escapar(celdas[i]);
    }
    texto_ += '\n';
}

} // namespace chasqui

namespace chasqui {

TablaCsv leer_csv(std::string_view texto) {
    if (texto.substr(0, 3) == "\xEF\xBB\xBF") texto.remove_prefix(3);   // BOM de Excel

    std::vector<std::vector<std::string>> filas;
    std::vector<std::string> fila;
    std::string celda;
    bool entre_comillas = false, hay_algo = false;

    auto cerrar_fila = [&] {
        fila.push_back(celda);
        celda.clear();
        filas.push_back(fila);
        fila.clear();
        hay_algo = false;
    };

    for (std::size_t i = 0; i < texto.size(); ++i) {
        const char c = texto[i];
        if (entre_comillas) {
            if (c != '"') celda += c;
            else if (i + 1 < texto.size() && texto[i + 1] == '"') { celda += '"'; ++i; }
            else entre_comillas = false;
        } else if (c == '"') {
            entre_comillas = true;
            hay_algo = true;
        } else if (c == ',') {
            fila.push_back(celda);
            celda.clear();
            hay_algo = true;
        } else if (c == '\n') {
            cerrar_fila();
        } else if (c != '\r') {
            celda += c;
            hay_algo = true;
        }
    }
    if (entre_comillas) throw std::invalid_argument("CSV: comillas sin cerrar");
    if (hay_algo) cerrar_fila();                 // última línea sin salto
    if (filas.empty()) throw std::invalid_argument("CSV vacío");

    TablaCsv t;
    t.cabecera = filas.front();
    for (std::size_t i = 1; i < filas.size(); ++i) {
        if (filas[i].size() != t.cabecera.size())
            throw std::invalid_argument("CSV: la fila " + std::to_string(i + 1) + " no coincide con la cabecera");
        t.filas.push_back(std::move(filas[i]));
    }
    return t;
}

} // namespace chasqui
