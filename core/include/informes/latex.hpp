#pragma once
#include <string>
#include <string_view>

namespace informes {

// Escapa texto del usuario para insertarlo como texto plano en LaTeX.
// Todo texto que venga del usuario o de la salida de un programa debe pasar por aquí:
// evita que un título como "\input{/etc/passwd}" se interprete como comando.
std::string latex_escape(std::string_view text);

} // namespace informes
