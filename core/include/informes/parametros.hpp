#pragma once
// Hito 2 y 3: parámetros de un barrido y plantillas de argumentos.
//
//   parametros = { n: [256, 512], hilos: [1, 2, 4] }   ->  6 combinaciones (puntos)
//   plantilla  = "{n}"  con el punto {n=512, hilos=4}   ->  "512"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace informes {

struct Parametro {
    std::string nombre;           // identificador: [A-Za-z_][A-Za-z0-9_]*
    std::vector<double> valores;  // al menos uno, todos finitos
};

// Una combinación concreta de valores. El orden de las columnas lo da la lista de Parametro.
using Punto = std::map<std::string, double>;

constexpr std::size_t kMaxPuntos = 100000;

bool nombre_valido(std::string_view nombre);

// Producto cartesiano. El primer parámetro varía más lento (queda ordenado en el CSV).
// Sin parámetros devuelve un único punto vacío (una sola ejecución).
// Lanza std::invalid_argument si hay nombres repetidos o inválidos, listas vacías,
// valores no finitos, o más de max_puntos combinaciones.
std::vector<Punto> expandir(const std::vector<Parametro>& parametros, std::size_t max_puntos = kMaxPuntos);

// Sustituye {nombre} por el valor del punto. "{{" y "}}" son llaves literales.
// Lanza std::invalid_argument si el nombre no existe, falta cerrar una llave o sobra una.
std::string sustituir_plantilla(std::string_view plantilla, const Punto& punto);

} // namespace informes
