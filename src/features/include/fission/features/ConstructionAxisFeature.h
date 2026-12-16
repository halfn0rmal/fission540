#pragma once

#include "fission/core/Feature.h"
#include "fission/kernel/Modify.h"

#include <optional>
#include <string>
#include <vector>

namespace fission::features {

// Fusion's construction axes. Add no geometry; Revolve and Circular Pattern can turn
// about them.
//   Cylinder   the axis of a cylindrical (or conical) face
//   TwoPoints  through two points
//   Edge       along a straight edge
// Faces and edges are found again by a point on them when the body changes.
class ConstructionAxisFeature : public core::Feature {
public:
    enum class Kind { Cylinder, TwoPoints, Edge };

    struct Params {
        Kind kind = Kind::Cylinder;
        // Cylinder: a point on the face. Edge: a point on the edge. TwoPoints: the points.
        std::vector<kernel::Point3> points;
    };

    ConstructionAxisFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Axis"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    // The axis found by the last compute (nothing before it, or if it failed).
    [[nodiscard]] const std::optional<kernel::Line3>& axis() const { return m_axis; }
    // The axis the parameters give on `body`, if they give one.
    static std::optional<kernel::Line3> resolve(const kernel::Shape& body, const Params& params);
    static const char* kindName(Kind kind);

    [[nodiscard]] bool isVisible() const { return m_visible; }
    void setVisible(bool visible) { m_visible = visible; }

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
    std::optional<kernel::Line3> m_axis;
    bool m_visible = true;
};

} // namespace fission::features
