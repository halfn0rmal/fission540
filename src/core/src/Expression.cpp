#include "fission/core/Expression.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace fission::core {
namespace {

struct ParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::optional<double> unitScale(const std::string& u) {
    if (u == "mm") {
        return 1.0;
    }
    if (u == "cm") {
        return 10.0;
    }
    if (u == "m") {
        return 1000.0;
    }
    if (u == "in") {
        return 25.4;
    }
    if (u == "ft") {
        return 304.8;
    }
    if (u == "deg") {
        return 1.0;
    }
    if (u == "rad") {
        return 180.0 / std::numbers::pi;
    }
    return std::nullopt;
}

bool isFunction(const std::string& n) {
    static const char* const names[] = {"sqrt", "abs", "sin", "cos", "tan", "min", "max", "round", "floor", "ceil"};
    return std::any_of(std::begin(names), std::end(names), [&](const char* f) { return n == f; });
}

class Parser {
public:
    Parser(const std::string& text, const ValueLookup* lookup, std::vector<std::string>* names)
        : m_text(text), m_lookup(lookup), m_names(names) {}

    double parse() {
        const double v = expression();
        skipSpace();
        if (m_pos != m_text.size()) {
            throw ParseError("Unexpected '" + m_text.substr(m_pos, 1) + "'");
        }
        return v;
    }

private:
    void skipSpace() {
        while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos])) != 0) {
            ++m_pos;
        }
    }
    bool take(char c) {
        skipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == c) {
            ++m_pos;
            return true;
        }
        return false;
    }
    std::string word() {
        skipSpace();
        const std::size_t start = m_pos;
        while (m_pos < m_text.size() &&
               (std::isalnum(static_cast<unsigned char>(m_text[m_pos])) != 0 || m_text[m_pos] == '_')) {
            ++m_pos;
        }
        return m_text.substr(start, m_pos - start);
    }
    bool atWord() {
        skipSpace();
        return m_pos < m_text.size() && (std::isalpha(static_cast<unsigned char>(m_text[m_pos])) != 0 || m_text[m_pos] == '_');
    }
    // A unit straight after a value: "10 mm", "(a + b) in".
    double withUnit(double v) {
        const std::size_t save = m_pos;
        if (atWord()) {
            const std::string u = word();
            if (const auto scale = unitScale(u)) {
                return v * *scale;
            }
        }
        m_pos = save;
        return v;
    }

    double expression() {
        double v = term();
        for (;;) {
            if (take('+')) {
                v += term();
            } else if (take('-')) {
                v -= term();
            } else {
                return v;
            }
        }
    }
    double term() {
        double v = factor();
        for (;;) {
            if (take('*')) {
                v *= factor();
            } else if (take('/')) {
                const double d = factor();
                if (d == 0.0) {
                    throw ParseError("Division by zero");
                }
                v /= d;
            } else {
                return v;
            }
        }
    }
    double factor() {
        if (take('-')) {
            return -factor();
        }
        if (take('+')) {
            return factor();
        }
        const double base = primary();
        if (take('^')) {
            return std::pow(base, factor());
        }
        return base;
    }
    double primary() {
        if (take('(')) {
            const double v = expression();
            if (!take(')')) {
                throw ParseError("Missing ')'");
            }
            return withUnit(v);
        }
        skipSpace();
        if (m_pos < m_text.size() && (std::isdigit(static_cast<unsigned char>(m_text[m_pos])) != 0 || m_text[m_pos] == '.')) {
            const std::size_t start = m_pos;
            while (m_pos < m_text.size() &&
                   (std::isdigit(static_cast<unsigned char>(m_text[m_pos])) != 0 || m_text[m_pos] == '.')) {
                ++m_pos;
            }
            if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E') && m_pos + 1 < m_text.size() &&
                (std::isdigit(static_cast<unsigned char>(m_text[m_pos + 1])) != 0 || m_text[m_pos + 1] == '-' ||
                 m_text[m_pos + 1] == '+')) {
                m_pos += 2;
                while (m_pos < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[m_pos])) != 0) {
                    ++m_pos;
                }
            }
            const std::string number = m_text.substr(start, m_pos - start);
            try {
                std::size_t used = 0;
                const double v = std::stod(number, &used);
                if (used != number.size()) {
                    throw ParseError("Bad number '" + number + "'");
                }
                return withUnit(v);
            } catch (const std::logic_error&) {
                throw ParseError("Bad number '" + number + "'");
            }
        }
        if (atWord()) {
            const std::string name = word();
            if (name == "pi") {
                return withUnit(std::numbers::pi);
            }
            if (isFunction(name)) {
                if (!take('(')) {
                    throw ParseError("'" + name + "' needs (...)");
                }
                std::vector<double> args{expression()};
                while (take(',')) {
                    args.push_back(expression());
                }
                if (!take(')')) {
                    throw ParseError("Missing ')'");
                }
                return call(name, args);
            }
            if (m_names != nullptr) {
                m_names->push_back(name);
            }
            if (m_lookup == nullptr || !*m_lookup) {
                return 0.0;
            }
            const auto v = (*m_lookup)(name);
            if (!v) {
                throw ParseError("Unknown name '" + name + "'");
            }
            return withUnit(*v);
        }
        throw ParseError(m_pos < m_text.size() ? "Unexpected '" + m_text.substr(m_pos, 1) + "'" : "Missing a value");
    }
    static double call(const std::string& f, const std::vector<double>& a) {
        constexpr double toRad = std::numbers::pi / 180.0;
        auto need = [&](std::size_t n) {
            if (a.size() != n) {
                throw ParseError("'" + f + "' takes " + std::to_string(n) + " value(s)");
            }
        };
        if (f == "min" || f == "max") {
            if (a.empty()) {
                throw ParseError("'" + f + "' needs values");
            }
            return f == "min" ? *std::min_element(a.begin(), a.end()) : *std::max_element(a.begin(), a.end());
        }
        need(1);
        const double x = a[0];
        if (f == "sqrt") {
            if (x < 0.0) {
                throw ParseError("Square root of a negative number");
            }
            return std::sqrt(x);
        }
        if (f == "abs") {
            return std::abs(x);
        }
        if (f == "sin") {
            return std::sin(x * toRad);
        }
        if (f == "cos") {
            return std::cos(x * toRad);
        }
        if (f == "tan") {
            return std::tan(x * toRad);
        }
        if (f == "round") {
            return std::round(x);
        }
        if (f == "floor") {
            return std::floor(x);
        }
        return std::ceil(x);
    }

    const std::string& m_text;
    const ValueLookup* m_lookup;
    std::vector<std::string>* m_names;
    std::size_t m_pos = 0;
};

} // namespace

std::optional<double> evaluate(const std::string& text, const ValueLookup& lookup, std::string* error) {
    try {
        const double v = Parser(text, &lookup, nullptr).parse();
        if (!std::isfinite(v)) {
            throw ParseError("The result is not a number");
        }
        return v;
    } catch (const ParseError& e) {
        if (error != nullptr) {
            *error = e.what();
        }
        return std::nullopt;
    }
}

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> names;
    try {
        Parser(text, nullptr, &names).parse();
    } catch (const ParseError&) {
    }
    return names;
}

bool isPlainNumber(const std::string& text) {
    std::string t = text;
    std::erase_if(t, [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; });
    if (t.empty()) {
        return false;
    }
    std::size_t i = (t[0] == '-' || t[0] == '+') ? 1 : 0;
    bool digit = false;
    for (; i < t.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(t[i])) != 0) {
            digit = true;
        } else if (t[i] != '.') {
            return false;
        }
    }
    return digit;
}

bool isValidName(const std::string& name) {
    if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name[0])) != 0 || name[0] == '_')) {
        return false;
    }
    if (!std::all_of(name.begin(), name.end(),
                     [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; })) {
        return false;
    }
    return !unitScale(name) && !isFunction(name) && name != "pi";
}

} // namespace fission::core
