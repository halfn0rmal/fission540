#include "fission/core/Parameters.h"

#include "fission/core/Expression.h"

namespace fission::core {

const Parameter* Parameters::find(const std::string& name) const {
    for (const Parameter& p : m_list) {
        if (p.name == name) {
            return &p;
        }
    }
    return nullptr;
}

std::optional<double> Parameters::value(const std::string& name) const {
    const Parameter* p = find(name);
    if (p == nullptr || !p->error.empty()) {
        return std::nullopt;
    }
    return p->value;
}

bool Parameters::evaluateAll() {
    // Repeatedly evaluate what can be, until nothing more resolves: what is left depends on
    // a missing name or on itself.
    std::vector<bool> done(m_list.size(), false);
    for (Parameter& p : m_list) {
        p.error.clear();
    }
    bool progress = true;
    while (progress) {
        progress = false;
        for (std::size_t i = 0; i < m_list.size(); ++i) {
            if (done[i]) {
                continue;
            }
            bool ready = true;
            for (const std::string& n : namesIn(m_list[i].expression)) {
                for (std::size_t j = 0; j < m_list.size(); ++j) {
                    if (m_list[j].name == n && !done[j]) {
                        ready = false;
                    }
                }
            }
            if (!ready) {
                continue;
            }
            std::string error;
            const auto v = evaluate(m_list[i].expression, [this](const std::string& n) { return value(n); }, &error);
            m_list[i].value = v.value_or(0.0);
            m_list[i].error = v ? std::string() : (error.empty() ? "Cannot evaluate" : error);
            done[i] = true;
            progress = true;
        }
    }
    bool ok = true;
    for (std::size_t i = 0; i < m_list.size(); ++i) {
        if (!done[i]) {
            m_list[i].error = "Depends on itself";
        }
        ok = ok && m_list[i].error.empty();
    }
    return ok;
}

} // namespace fission::core
