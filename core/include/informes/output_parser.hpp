#pragma once
#include <map>
#include <string>
#include <string_view>

namespace informes {

// Extrae valores de la salida de un programa. Reconoce líneas como
//   tiempo_ms=12.3     n: 1024     gflops = 85.2 GFLOP/s
// (clave, '=' o ':', número). Si una clave se repite, gana la última.
std::map<std::string, double> parse_key_values(std::string_view output);

} // namespace informes
