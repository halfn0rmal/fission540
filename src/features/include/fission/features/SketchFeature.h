#pragma once

#include "fission/core/Feature.h"
#include "fission/kernel/Planar.h"
#include "fission/sketch/Sketch.h"

#include <string>
#include <vector>

namespace fission::features {

// A 2D sketch on a plane. It adds no solid itself; it supplies profiles (closed regions)
// to features such as Extrude.
class SketchFeature : public core::Feature {
public:
    SketchFeature(std::string id, std::string name, kernel::Plane plane, std::string planeName);

    [[nodiscard]] std::string typeName() const override { return "Sketch"; }

    [[nodiscard]] const kernel::Plane& plane() const { return m_plane; }
    // Which plane the sketch was placed on, e.g. "XY".
    [[nodiscard]] const std::string& planeName() const { return m_planeName; }

    [[nodiscard]] const sketch::Sketch& sketch() const { return m_sketch; }
    void setSketch(sketch::Sketch sketch) { m_sketch = std::move(sketch); }

    [[nodiscard]] bool isVisible() const { return m_visible; }
    void setVisible(bool visible) { m_visible = visible; }

    // Profiles found by the last compute.
    [[nodiscard]] const std::vector<kernel::Profile>& profiles() const { return m_profiles; }

    // The sketch's profile-forming curves: everything but construction geometry and points.
    static std::vector<kernel::PlanarCurve> profileCurves(const sketch::Sketch& sketch);
    static kernel::PlanarCurve toPlanarCurve(const sketch::Geometry& geometry);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    kernel::Plane m_plane;
    std::string m_planeName;
    sketch::Sketch m_sketch;
    bool m_visible = true;
    std::vector<kernel::Profile> m_profiles;
};

} // namespace fission::features
