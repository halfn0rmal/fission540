#include "fission/core/Feature.h"

#include "fission/core/Expression.h"

#include <exception>
#include <stdexcept>

namespace fission::core {

Feature::Feature(std::string id, std::string name) : m_id(std::move(id)), m_name(std::move(name)) {}

kernel::Shape Feature::compute(const kernel::Shape& input, const ComputeContext& context) {
    try {
        const ValueLookup lookup = [&context](const std::string& name) { return context.parameter(name); };
        for (const auto& [field, text] : m_expressions) {
            std::string why;
            const auto value = evaluate(text, lookup, &why);
            if (!value) {
                throw std::runtime_error(field + ": cannot evaluate '" + text + "'" + (why.empty() ? "" : ": " + why));
            }
            setNumber(field, *value);
        }
        kernel::Shape result = execute(input, context);
        m_state = FeatureState::Ok;
        m_error.clear();
        return result;
    } catch (const std::exception& e) {
        m_state = FeatureState::Error;
        m_error = e.what();
        return input;
    }
}

} // namespace fission::core
