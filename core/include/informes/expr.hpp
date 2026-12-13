#pragma once
// Evaluador de expresiones matemáticas para métricas definidas por el usuario.
// Es un parser propio (no ejecuta código ni usa eval): solo números, variables,
// + - * / ^, paréntesis y un conjunto fijo de funciones.
//
// Ejemplo: Expression::parse("2*n^3 / t / 1e9").evaluate({{"n",1024},{"t",0.8}})

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace informes {

namespace detail { struct Node; }

class Expression {
public:
    static constexpr std::size_t kMaxLength = 2000;

    // Lanza std::invalid_argument con un mensaje que indica la posición del error.
    static Expression parse(std::string_view source);

    // Lanza std::runtime_error si falta alguna variable.
    // La división por cero sigue IEEE-754 (inf/nan), no lanza.
    double evaluate(const std::map<std::string, double>& vars = {}) const;

    // Variables que la expresión necesita (sin las constantes pi y e).
    std::vector<std::string> variables() const;

private:
    std::shared_ptr<const detail::Node> root_;
};

} // namespace informes
