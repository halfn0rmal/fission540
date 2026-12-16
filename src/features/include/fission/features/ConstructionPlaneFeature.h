#pragma once

#include "fission/core/Feature.h"
#include "fission/kernel/Planar.h"

#include <optional>
#include <string>
#include <vector>

namespace fission::features {

// Fusion's construction planes. Add no geometry; sketches can be placed on them.
//   Offset      parallel to an origin plane or a flat face, at a distance along its normal
//   Angle       through a straight edge (or origin axis), turned by an angle about it
//   Midplane    halfway between two planes or flat faces (bisecting them if they meet)
//   ThreePoints through three vertices
//   Tangent     touching a cylindrical face where it was clicked, turned about its axis
class ConstructionPlaneFeature : public core::Feature {
public:
    enum class Kind { Offset, Angle, Midplane, ThreePoints, Tangent };

    struct Params {
        Kind kind = Kind::Offset;
        std::string baseName = "XY"; // "XY", "XZ", "YZ", "Face" or a plane's name
        kernel::Plane base = kernel::Plane::xy();
        double offset = 10.0;
        // Midplane: the second plane.
        std::string base2Name;
        std::optional<kernel::Plane> base2;
        // Angle: the line turned about. Tangent: the cylinder's axis and radius.
        std::optional<kernel::Point3> axisOrigin;
        kernel::Vec3 axisDirection{0.0, 0.0, 1.0};
        double radius = 0.0;
        double angle = 0.0; // degrees
        // ThreePoints: the points. Tangent: points[0] is where the plane touches.
        std::vector<kernel::Point3> points;
    };

    ConstructionPlaneFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Plane"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Plane plane() const { return planeFor(m_params).value_or(m_params.base); }
    static kernel::Plane offsetPlane(const kernel::Plane& base, double offset);
    // The plane the parameters describe, or nothing while their picks are incomplete.
    static std::optional<kernel::Plane> planeFor(const Params& params);
    static const char* kindName(Kind kind);

    [[nodiscard]] bool isVisible() const { return m_visible; }
    void setVisible(bool visible) { m_visible = visible; }

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
    bool m_visible = true;
};

} // namespace fission::features
