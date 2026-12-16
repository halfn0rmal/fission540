#include "fission/features/ConstructionPlaneFeature.h"

namespace fission::features {

ConstructionPlaneFeature::ConstructionPlaneFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Plane ConstructionPlaneFeature::offsetPlane(const kernel::Plane& base, double offset) {
    kernel::Plane p = base;
    p.origin.x += base.normal.x * offset;
    p.origin.y += base.normal.y * offset;
    p.origin.z += base.normal.z * offset;
    return p;
}

kernel::Shape ConstructionPlaneFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return input;
}

bool ConstructionPlaneFeature::setNumber(const std::string& field, double value) {
    if (field == "Distance") {
        m_params.offset = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
