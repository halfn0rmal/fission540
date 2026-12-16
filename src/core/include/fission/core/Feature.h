#pragma once

#include "fission/kernel/Shape.h"

#include <map>
#include <optional>
#include <string>

namespace fission::core {

class Feature;

// What a feature can see while it computes: the features before it in the timeline.
class ComputeContext {
public:
    virtual ~ComputeContext() = default;
    // An active (computed, not suppressed) feature earlier in the timeline, or null.
    [[nodiscard]] virtual const Feature* earlier(const std::string& id) const = 0;
    // A user parameter's value (mm or degrees), if there is one by that name.
    [[nodiscard]] virtual std::optional<double> parameter(const std::string& /*name*/) const { return std::nullopt; }
};

enum class FeatureState {
    NotComputed,
    Ok,
    Error,
};

// One entry in the design timeline. A feature takes the body produced by the
// features before it and returns the new body.
class Feature {
public:
    Feature(std::string id, std::string name);
    virtual ~Feature() = default;

    Feature(const Feature&) = delete;
    Feature& operator=(const Feature&) = delete;

    [[nodiscard]] const std::string& id() const { return m_id; }
    [[nodiscard]] const std::string& name() const { return m_name; }
    void setName(std::string name) { m_name = std::move(name); }

    // Short type label shown in the timeline, e.g. "Box" or "Extrude".
    [[nodiscard]] virtual std::string typeName() const = 0;

    [[nodiscard]] bool isSuppressed() const { return m_suppressed; }
    void setSuppressed(bool suppressed) { m_suppressed = suppressed; }

    [[nodiscard]] FeatureState state() const { return m_state; }
    [[nodiscard]] const std::string& errorMessage() const { return m_error; }

    // Numeric inputs typed as expressions of user parameters, by field (the panel's label,
    // e.g. "Distance"): they are evaluated again on every recompute, so the feature follows
    // its parameters.
    [[nodiscard]] const std::map<std::string, std::string>& expressions() const { return m_expressions; }
    void setExpressions(std::map<std::string, std::string> expressions) { m_expressions = std::move(expressions); }
    // Sets a numeric input by field (mm, degrees or a plain number). False if there is no
    // such field.
    virtual bool setNumber(const std::string& /*field*/, double /*value*/) { return false; }

    // Runs the feature, recording state and error. Returns the resulting body,
    // or `input` unchanged if the feature failed.
    kernel::Shape compute(const kernel::Shape& input, const ComputeContext& context);

protected:
    // Implementations throw on failure.
    virtual kernel::Shape execute(const kernel::Shape& input, const ComputeContext& context) = 0;

private:
    std::string m_id;
    std::string m_name;
    bool m_suppressed = false;
    FeatureState m_state = FeatureState::NotComputed;
    std::string m_error;
    std::map<std::string, std::string> m_expressions;
};

} // namespace fission::core
