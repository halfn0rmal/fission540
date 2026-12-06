#include "fission/features/ExtrudeFeature.h"

#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Planar.h"

#include <algorithm>

namespace fission::features {

ExtrudeFeature::ExtrudeFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::vector<kernel::Shape> ExtrudeFeature::profileFaces(const SketchFeature& sketch,
                                                       const std::vector<ProfileRef>& refs) {
    if (refs.empty()) {
        throw kernel::KernelError("No profiles selected");
    }
    const auto& profiles = sketch.profiles();
    std::vector<int> used;
    std::vector<kernel::Shape> faces;
    for (const ProfileRef& ref : refs) {
        const int index = kernel::findProfile(sketch.plane(), profiles, ref.u, ref.v);
        if (index < 0) {
            throw kernel::KernelError("A selected profile no longer exists in " + sketch.name());
        }
        if (std::find(used.begin(), used.end(), index) == used.end()) {
            used.push_back(index);
            faces.push_back(profiles[static_cast<std::size_t>(index)].face);
        }
    }
    return faces;
}

kernel::Shape ExtrudeFeature::buildTool(const SketchFeature& sketch, const Params& params) {
    const std::vector<kernel::Shape> faces = profileFaces(sketch, params.profiles);
    double from = 0.0;
    double to = 0.0;
    switch (params.extent) {
    case Extent::OneSide:
        from = std::min(0.0, params.distance);
        to = std::max(0.0, params.distance);
        break;
    case Extent::Symmetric:
        from = -std::abs(params.distance);
        to = std::abs(params.distance);
        break;
    case Extent::TwoSides:
        from = -params.distance2;
        to = params.distance;
        break;
    }
    return kernel::extrude(faces, sketch.plane().normal, from, to);
}

kernel::Shape ExtrudeFeature::execute(const kernel::Shape& input, const core::ComputeContext& context) {
    const auto* sketch = dynamic_cast<const SketchFeature*>(context.earlier(m_params.sketchId));
    if (sketch == nullptr) {
        throw kernel::KernelError("Its sketch is missing, suppressed or later in the timeline");
    }
    return applyOperation(input, buildTool(*sketch, m_params), m_params.operation);
}

} // namespace fission::features
