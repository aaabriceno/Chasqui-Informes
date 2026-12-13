#include "informes/latex.hpp"

namespace informes {

std::string latex_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + text.size() / 8);
    for (char c : text) {
        switch (c) {
        case '\\': out += "\\textbackslash{}"; break;
        case '&':  out += "\\&"; break;
        case '%':  out += "\\%"; break;
        case '$':  out += "\\$"; break;
        case '#':  out += "\\#"; break;
        case '_':  out += "\\_"; break;
        case '{':  out += "\\{"; break;
        case '}':  out += "\\}"; break;
        case '~':  out += "\\textasciitilde{}"; break;
        case '^':  out += "\\textasciicircum{}"; break;
        case '\r': break;
        case '\0': break;
        default:   out += c; break;
        }
    }
    return out;
}

} // namespace informes
