#include "fission/features/SweepLoftFeatures.h"

#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"
#include "fission/sketch/Shapes.h"

namespace fission::features {
namespace {

using Finder = std::function<const SketchFeature*(const std::string&)>;

kernel::Shape profileFace(const SketchProfileRef& ref, const Finder& find) {
    const SketchFeature* sketch = find(ref.sketchId);
    if (sketch == nullptr) {
        throw kernel::KernelError("A profile's sketch is missing, suppressed or later in the timeline");
    }
    return ExtrudeFeature::profileFaces(*sketch, {{ref.u, ref.v}}).front();
}

Finder finderFor(const core::ComputeContext& context) {
    return [&context](const std::string& id) { return dynamic_cast<const SketchFeature*>(context.earlier(id)); };
}

} // namespace

LoftFeature::LoftFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape LoftFeature::buildTool(const Params& params, const Finder& find) {
    if (params.sections.size() < 2) {
        throw kernel::KernelError("Pick two or more profiles, in order");
    }
    std::vector<kernel::Shape> faces;
    for (const SketchProfileRef& ref : params.sections) {
        faces.push_back(profileFace(ref, find));
    }
    return kernel::loft(faces, params.ruled);
}

kernel::Shape LoftFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    return buildTool(m_params, finderFor(context));
}

SweepFeature::SweepFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::vector<kernel::Shape> SweepFeature::pathEdges(const SketchFeature& sketch, int curve) {
    const auto& s = sketch.sketch();
    if (curve < 0 || curve >= s.geometryCount() || s.geometry(curve).type == sketch::GeomType::Point) {
        throw kernel::KernelError("Pick a sketch curve as the path");
    }
    std::vector<kernel::Shape> edges;
    for (int g : sketch::connectedChain(s, curve)) {
        edges.push_back(kernel::makeEdge(sketch.plane(), SketchFeature::toPlanarCurve(s.geometry(g))));
    }
    if (edges.empty()) {
        throw kernel::KernelError("That curve cannot be a path");
    }
    return edges;
}

kernel::Shape SweepFeature::buildTool(const Params& params, const Finder& find) {
    const SketchFeature* pathSketch = find(params.pathSketchId);
    if (pathSketch == nullptr) {
        throw kernel::KernelError("Pick a path");
    }
    return kernel::sweep(profileFace(params.profile, find), pathEdges(*pathSketch, params.pathCurve));
}

kernel::Shape SweepFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    return buildTool(m_params, finderFor(context));
}

} // namespace fission::features
