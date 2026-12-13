#pragma once
// Catálogo de logos de universidades peruanas.
//
// El repositorio NO incluye las imágenes (los logos son marcas de cada universidad): solo sus
// direcciones. Se descarga únicamente el que el usuario pide, con curl, por HTTPS y sin shell.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace informes {

struct Universidad {
    const char* sigla;
    const char* nombre;
    const char* ciudad;
    const char* url;      // imagen PNG o JPG
};

const std::vector<Universidad>& catalogo_universidades();

// Busca en sigla, nombre y ciudad sin distinguir mayúsculas ni tildes. Vacío = todas.
std::vector<const Universidad*> buscar_universidades(std::string_view texto);

// Carpeta del usuario donde quedan los logos ya descargados (no requiere privilegios).
std::filesystem::path carpeta_logos_por_defecto();

// Devuelve el logo ya descargado o lo descarga. `descargado` indica si hubo que usar la red.
// Lanza std::invalid_argument (sigla desconocida) o std::runtime_error (descarga fallida).
std::filesystem::path obtener_logo(std::string_view sigla, const std::filesystem::path& carpeta,
                                   bool* descargado = nullptr);

} // namespace informes
