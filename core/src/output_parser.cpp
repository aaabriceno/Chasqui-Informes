#include "informes/output_parser.hpp"

#include <cctype>
#include <charconv>
#include <cmath>

namespace informes {

namespace {
bool is_space(char c) { return c == ' ' || c == '\t'; }
bool is_ident_start(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool is_ident(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
} // namespace

std::map<std::string, double> parse_key_values(std::string_view output) {
    std::map<std::string, double> result;
    std::size_t pos = 0;
    while (pos < output.size()) {
        std::size_t eol = output.find('\n', pos);
        if (eol == std::string_view::npos) eol = output.size();
        std::string_view line = output.substr(pos, eol - pos);
        pos = eol + 1;

        std::size_t i = 0;
        while (i < line.size() && is_space(line[i])) ++i;
        if (i >= line.size() || !is_ident_start(line[i])) continue;
        std::size_t k0 = i;
        while (i < line.size() && is_ident(line[i])) ++i;
        std::string key(line.substr(k0, i - k0));
        while (i < line.size() && is_space(line[i])) ++i;
        if (i >= line.size() || (line[i] != '=' && line[i] != ':')) continue;
        ++i;
        while (i < line.size() && is_space(line[i])) ++i;
        if (i >= line.size()) continue;
        // Evita que "inf"/"nan" se cuelen como valores: exigimos dígito, signo o punto.
        char c = line[i];
        if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '+' || c == '.')) continue;
        if (c == '+') ++i;
        double v = 0;
        auto [ptr, ec] = std::from_chars(line.data() + i, line.data() + line.size(), v);
        if (ec != std::errc() || !std::isfinite(v)) continue;
        std::size_t after = static_cast<std::size_t>(ptr - line.data());
        if (after < line.size() && !is_space(line[after]) && line[after] != '\r') continue;
        result[key] = v;
    }
    return result;
}

} // namespace informes
