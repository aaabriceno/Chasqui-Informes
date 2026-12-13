#include "informes/expr.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>

namespace informes {
namespace detail {

struct Node {
    enum class Kind { Number, Variable, Negate, Binary, Call };
    Kind kind = Kind::Number;
    double number = 0;
    std::string name;   // variable o función
    char op = 0;        // + - * / ^
    std::vector<std::shared_ptr<const Node>> args;
};

} // namespace detail

namespace {

using detail::Node;
using NodePtr = std::shared_ptr<const Node>;
using Args = std::vector<double>;

struct Function {
    std::size_t arity;
    std::function<double(const Args&)> fn;
};

const std::map<std::string, Function>& functions() {
    static const std::map<std::string, Function> table = {
        {"sqrt", {1, [](const Args& a) { return std::sqrt(a[0]); }}},
        {"abs", {1, [](const Args& a) { return std::fabs(a[0]); }}},
        {"exp", {1, [](const Args& a) { return std::exp(a[0]); }}},
        {"ln", {1, [](const Args& a) { return std::log(a[0]); }}},
        {"log", {1, [](const Args& a) { return std::log10(a[0]); }}},
        {"log10", {1, [](const Args& a) { return std::log10(a[0]); }}},
        {"log2", {1, [](const Args& a) { return std::log2(a[0]); }}},
        {"sin", {1, [](const Args& a) { return std::sin(a[0]); }}},
        {"cos", {1, [](const Args& a) { return std::cos(a[0]); }}},
        {"ceil", {1, [](const Args& a) { return std::ceil(a[0]); }}},
        {"floor", {1, [](const Args& a) { return std::floor(a[0]); }}},
        {"min", {2, [](const Args& a) { return std::min(a[0], a[1]); }}},
        {"max", {2, [](const Args& a) { return std::max(a[0], a[1]); }}},
        {"pow", {2, [](const Args& a) { return std::pow(a[0], a[1]); }}},
    };
    return table;
}

bool is_constant(const std::string& name, double* value = nullptr) {
    if (name == "pi") { if (value) *value = 3.14159265358979323846; return true; }
    if (name == "e")  { if (value) *value = 2.71828182845904523536; return true; }
    return false;
}

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    NodePtr parse() {
        if (s_.size() > Expression::kMaxLength) fail("la expresión es demasiado larga");
        auto n = expr();
        skip();
        if (pos_ != s_.size()) fail("carácter inesperado");
        return n;
    }

private:
    static constexpr int kMaxDepth = 200;
    std::string_view s_;
    std::size_t pos_ = 0;
    int depth_ = 0;

    struct DepthGuard {
        Parser& p;
        explicit DepthGuard(Parser& parser) : p(parser) {
            if (++p.depth_ > kMaxDepth) p.fail("expresión demasiado anidada");
        }
        ~DepthGuard() { --p.depth_; }
    };

    [[noreturn]] void fail(const std::string& msg) const {
        throw std::invalid_argument("expresión inválida en la posición " +
                                    std::to_string(pos_ + 1) + ": " + msg);
    }

    void skip() { while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_; }
    char peek() { skip(); return pos_ < s_.size() ? s_[pos_] : '\0'; }

    static NodePtr make_binary(char op, NodePtr l, NodePtr r) {
        auto n = std::make_shared<Node>();
        n->kind = Node::Kind::Binary;
        n->op = op;
        n->args = {std::move(l), std::move(r)};
        return n;
    }

    NodePtr expr() {
        DepthGuard g(*this);
        auto left = term();
        for (;;) {
            char c = peek();
            if (c != '+' && c != '-') return left;
            ++pos_;
            left = make_binary(c, left, term());
        }
    }

    NodePtr term() {
        auto left = unary();
        for (;;) {
            char c = peek();
            if (c != '*' && c != '/') return left;
            ++pos_;
            left = make_binary(c, left, unary());
        }
    }

    NodePtr unary() {
        DepthGuard g(*this);
        char c = peek();
        if (c == '-') {
            ++pos_;
            auto n = std::make_shared<Node>();
            n->kind = Node::Kind::Negate;
            n->args = {unary()};
            return n;
        }
        if (c == '+') { ++pos_; return unary(); }
        return power();
    }

    NodePtr power() {
        auto base = primary();
        if (peek() == '^') {
            ++pos_;
            return make_binary('^', base, unary());  // asociativa a la derecha
        }
        return base;
    }

    NodePtr primary() {
        char c = peek();
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') return number();
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') return identifier();
        if (c == '(') {
            ++pos_;
            auto inner = expr();
            if (peek() != ')') fail("falta cerrar el paréntesis");
            ++pos_;
            return inner;
        }
        fail(c == '\0' ? "la expresión terminó antes de lo esperado" : "se esperaba un número, variable o '('");
    }

    NodePtr number() {
        double v = 0;
        const char* begin = s_.data() + pos_;
        const char* end = s_.data() + s_.size();
        auto [ptr, ec] = std::from_chars(begin, end, v);
        if (ec != std::errc() || !std::isfinite(v)) fail("número mal formado");
        pos_ += static_cast<std::size_t>(ptr - begin);
        auto n = std::make_shared<Node>();
        n->number = v;
        return n;
    }

    NodePtr identifier() {
        std::size_t start = pos_;
        while (pos_ < s_.size() && (std::isalnum(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '_')) ++pos_;
        std::string name(s_.substr(start, pos_ - start));
        auto n = std::make_shared<Node>();
        n->name = name;

        if (peek() == '(') {
            auto it = functions().find(name);
            if (it == functions().end()) { pos_ = start; fail("función desconocida '" + name + "'"); }
            ++pos_;
            std::vector<NodePtr> args;
            if (peek() != ')') {
                for (;;) {
                    args.push_back(expr());
                    if (peek() == ',') { ++pos_; continue; }
                    break;
                }
            }
            if (peek() != ')') fail("falta cerrar el paréntesis de la función");
            ++pos_;
            if (args.size() != it->second.arity)
                fail("'" + name + "' espera " + std::to_string(it->second.arity) + " argumento(s)");
            n->kind = Node::Kind::Call;
            n->args = std::move(args);
            return n;
        }
        n->kind = Node::Kind::Variable;
        return n;
    }
};

double eval(const Node& n, const std::map<std::string, double>& vars) {
    switch (n.kind) {
    case Node::Kind::Number:
        return n.number;
    case Node::Kind::Variable: {
        auto it = vars.find(n.name);
        if (it != vars.end()) return it->second;
        double c = 0;
        if (is_constant(n.name, &c)) return c;
        throw std::runtime_error("variable sin valor: '" + n.name + "'");
    }
    case Node::Kind::Negate:
        return -eval(*n.args[0], vars);
    case Node::Kind::Binary: {
        double l = eval(*n.args[0], vars);
        double r = eval(*n.args[1], vars);
        switch (n.op) {
        case '+': return l + r;
        case '-': return l - r;
        case '*': return l * r;
        case '/': return l / r;
        default:  return std::pow(l, r);
        }
    }
    case Node::Kind::Call: {
        Args a;
        a.reserve(n.args.size());
        for (const auto& arg : n.args) a.push_back(eval(*arg, vars));
        return functions().at(n.name).fn(a);
    }
    }
    return 0;
}

void collect(const Node& n, std::set<std::string>& out) {
    if (n.kind == Node::Kind::Variable && !is_constant(n.name)) out.insert(n.name);
    for (const auto& a : n.args) collect(*a, out);
}

} // namespace

Expression Expression::parse(std::string_view source) {
    Expression e;
    e.root_ = Parser(source).parse();
    return e;
}

double Expression::evaluate(const std::map<std::string, double>& vars) const {
    return eval(*root_, vars);
}

std::vector<std::string> Expression::variables() const {
    std::set<std::string> names;
    collect(*root_, names);
    return {names.begin(), names.end()};
}

} // namespace informes
