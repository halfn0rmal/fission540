#include "fission/features/HoleFeature.h"

#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"

namespace fission::features {
namespace {

// Hole centres: the sketch's own points, not construction ones or the projected origin.
std::vector<sketch::Vec2> holeCentres(const SketchFeature& sketch) {
    std::vector<sketch::Vec2> out;
    const auto& geoms = sketch.sketch().geometries();
    for (std::size_t i = 1; i < geoms.size(); ++i) {
        if (geoms[i].type == sketch::GeomType::Point && !geoms[i].construction && !geoms[i].external) {
            out.push_back(geoms[i].a);
        }
    }
    return out;
}

} // namespace

HoleFeature::HoleFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

int HoleFeature::pointCount(const SketchFeature& sketch) { return static_cast<int>(holeCentres(sketch).size()); }

kernel::Shape HoleFeature::buildTool(const SketchFeature& sketch, const Params& params) {
    const auto centres = holeCentres(sketch);
    if (centres.empty()) {
        throw kernel::KernelError("Place sketch points where the holes go");
    }
    kernel::HoleSpec spec;
    spec.diameter = params.diameter;
    spec.depth = params.throughAll ? 1.0e4 : params.depth;
    spec.tipAngle = params.throughAll ? 0.0 : params.tipAngle;
    if (params.kind == Kind::Counterbore) {
        spec.boreDiameter = params.boreDiameter;
        spec.boreDepth = params.boreDepth;
    } else if (params.kind == Kind::Countersink) {
        spec.sinkDiameter = params.sinkDiameter;
        spec.sinkAngle = params.sinkAngle;
    }
    const kernel::Plane& plane = sketch.plane();
    const kernel::Vec3 down{-plane.normal.x, -plane.normal.y, -plane.normal.z};
    std::vector<kernel::Shape> tools;
    for (const sketch::Vec2& c : centres) {
        tools.push_back(kernel::holeTool(plane.toWorld(c.x, c.y), down, spec));
    }
    return kernel::fuseAll(tools);
}

kernel::Shape HoleFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    const auto* sketch = dynamic_cast<const SketchFeature*>(context.earlier(m_params.sketchId));
    if (sketch == nullptr) {
        throw kernel::KernelError("Its sketch is missing, suppressed or later in the timeline");
    }
    return buildTool(*sketch, m_params);
}

} // namespace fission::features
