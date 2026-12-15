#pragma once

#include <optional>
#include <string>
#include <vector>

namespace fission::core {

// A named user parameter, as in Fusion's Change Parameters: an expression (which may use
// other parameters) and its current value (mm, or degrees for angles).
struct Parameter {
    std::string name;
    std::string expression;
    std::string comment;
    double value = 0.0;
    std::string error; // why the expression does not evaluate, if it does not
};

class Parameters {
public:
    [[nodiscard]] const std::vector<Parameter>& list() const { return m_list; }
    void setList(std::vector<Parameter> list) {
        m_list = std::move(list);
        evaluateAll();
    }
    [[nodiscard]] const Parameter* find(const std::string& name) const;
    // The value of a parameter that evaluates, else nothing.
    [[nodiscard]] std::optional<double> value(const std::string& name) const;
    // Evaluates every expression (in dependency order; cycles are errors). Returns false
    // if any fails.
    bool evaluateAll();

private:
    std::vector<Parameter> m_list;
};

} // namespace fission::core
