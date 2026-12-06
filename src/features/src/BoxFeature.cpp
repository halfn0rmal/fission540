#include "fission/features/BoxFeature.h"

namespace fission::features {

BoxFeature::BoxFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(params) {}

kernel::Shape BoxFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    const kernel::Shape box = kernel::makeBox(m_params.dx, m_params.dy, m_params.dz, m_params.origin);
    return applyOperation(input, box, m_params.operation);
}

} // namespace fission::features
