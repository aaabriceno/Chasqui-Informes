#include "chasqui/parametros.hpp"


#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>

namespace chasqui {

bool nombre_valido(std::string_view nombre) {
    if (nombre.empty() || nombre.size() > 64) return false;
    auto inicio = static_cast<unsigned char>(nombre[0]);
    if (!(std::isalpha(inicio) || inicio == '_')) return false;
    for (char c : nombre) {
        auto u = static_cast<unsigned char>(c);
        if (!(std::isalnum(u) || u == '_')) return false;
    }
    return true;
}

std::vector<Punto> expandir(const std::vector<Parametro>& parametros, std::size_t max_puntos) {
    std::set<std::string> vistos;
    std::size_t total = 1;
    for (const auto& p : parametros) {
        if (!nombre_valido(p.nombre))
            throw std::invalid_argument("nombre de parámetro inválido: '" + p.nombre + "'");
        if (!vistos.insert(p.nombre).second)
            throw std::invalid_argument("parámetro repetido: '" + p.nombre + "'");
        if (p.valores.empty())
            throw std::invalid_argument("el parámetro '" + p.nombre + "' no tiene valores");
        for (double v : p.valores)
            if (!std::isfinite(v))
                throw std::invalid_argument("el parámetro '" + p.nombre + "' tiene un valor no finito");
        // Comprobación sin desbordar: total * n > max  <=>  total > max / n
        if (total > max_puntos / p.valores.size())
            throw std::invalid_argument("demasiadas combinaciones (máximo " + std::to_string(max_puntos) + ")");
        total *= p.valores.size();
    }

    std::vector<Punto> puntos;
    puntos.reserve(total);
    std::vector<std::size_t> indice(parametros.size(), 0);
    for (std::size_t k = 0; k < total; ++k) {
        Punto punto;
        for (std::size_t i = 0; i < parametros.size(); ++i)
            punto[parametros[i].nombre] = parametros[i].valores[indice[i]];
        puntos.push_back(std::move(punto));
        // Contador tipo odómetro: el último parámetro cambia más rápido.
        for (std::size_t i = parametros.size(); i-- > 0;) {
            if (++indice[i] < parametros[i].valores.size()) break;
            indice[i] = 0;
        }
    }
    return puntos;
}

namespace {

// Los programas suelen leer con atoi/atoll, que de "1e+06" solo toman el 1. Por eso los
// argumentos se escriben siempre en notación normal: "1000000", "0.0000001".
std::string numero_para_argumento(double v) {
    std::array<char, 400> buf;   // 1e308 en notación normal ocupa 309 caracteres
    const auto [fin, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), v, std::chars_format::fixed);
    if (ec != std::errc()) throw std::invalid_argument("valor de parámetro no representable");
    return std::string(buf.data(), fin);
}

} // namespace

std::string sustituir_plantilla(std::string_view plantilla, const Punto& punto) {
    std::string salida;
    salida.reserve(plantilla.size());
    for (std::size_t i = 0; i < plantilla.size(); ++i) {
        char c = plantilla[i];
        if (c == '{') {
            if (i + 1 < plantilla.size() && plantilla[i + 1] == '{') { salida += '{'; ++i; continue; }
            std::size_t cierre = plantilla.find('}', i + 1);
            if (cierre == std::string_view::npos)
                throw std::invalid_argument("falta cerrar '{' en la plantilla: " + std::string(plantilla));
            std::string nombre(plantilla.substr(i + 1, cierre - i - 1));
            auto it = punto.find(nombre);
            if (it == punto.end())
                throw std::invalid_argument("la plantilla usa '{" + nombre + "}' pero no existe ese parámetro");
            salida += numero_para_argumento(it->second);
            i = cierre;
        } else if (c == '}') {
            if (i + 1 < plantilla.size() && plantilla[i + 1] == '}') { salida += '}'; ++i; continue; }
            throw std::invalid_argument("sobra '}' en la plantilla: " + std::string(plantilla));
        } else {
            salida += c;
        }
    }
    return salida;
}

} // namespace chasqui
