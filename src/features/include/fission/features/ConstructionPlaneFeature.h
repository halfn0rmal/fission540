#pragma once

#include "fission/core/Feature.h"
#include "fission/kernel/Planar.h"

#include <string>

namespace fission::features {

// Fusion's Offset Plane: a plane parallel to an origin plane or a flat face, at a distance
// along its normal. Adds no geometry; sketches can be placed on it.
class ConstructionPlaneFeature : public core::Feature {
public:
    struct Params {
        std::string baseName = "XY"; // "XY", "XZ", "YZ", or "Face"
        kernel::Plane base = kernel::Plane::xy();
        double offset = 10.0;
    };

    ConstructionPlaneFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Plane"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Plane plane() const { return offsetPlane(m_params.base, m_params.offset); }
    static kernel::Plane offsetPlane(const kernel::Plane& base, double offset);

    [[nodiscard]] bool isVisible() const { return m_visible; }
    void setVisible(bool visible) { m_visible = visible; }

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
    bool m_visible = true;
};

} // namespace fission::features
