#include "fission/features/HoleFeature.h"

#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"

#include <algorithm>

namespace fission::features {
namespace {

// Hole centres: the chosen points of the sketch (all its own points when none are chosen).
std::vector<sketch::Vec2> holeCentres(const SketchFeature& sketch, const std::vector<int>& chosen) {
    std::vector<sketch::Vec2> out;
    for (int i : HoleFeature::pointIndices(sketch)) {
        if (chosen.empty() || std::find(chosen.begin(), chosen.end(), i) != chosen.end()) {
            out.push_back(sketch.sketch().geometry(i).a);
        }
    }
    return out;
}

} // namespace

HoleFeature::HoleFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::vector<int> HoleFeature::pointIndices(const SketchFeature& sketch) {
    // Its own points: not construction ones or the projected origin.
    std::vector<int> out;
    const auto& geoms = sketch.sketch().geometries();
    for (std::size_t i = 1; i < geoms.size(); ++i) {
        if (geoms[i].type == sketch::GeomType::Point && !geoms[i].construction && !geoms[i].external) {
            out.push_back(static_cast<int>(i));
        }
    }
    return out;
}

int HoleFeature::pointCount(const SketchFeature& sketch) { return static_cast<int>(pointIndices(sketch).size()); }

kernel::Shape HoleFeature::buildTool(const SketchFeature& sketch, const Params& params) {
    const auto centres = holeCentres(sketch, params.points);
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

bool HoleFeature::setNumber(const std::string& field, double value) {
    if (field == "Diameter") {
        m_params.diameter = value;
    } else if (field == "Depth") {
        m_params.depth = value;
    } else if (field == "Drill point") {
        m_params.tipAngle = value;
    } else if (field == "Counterbore diameter") {
        m_params.boreDiameter = value;
    } else if (field == "Counterbore depth") {
        m_params.boreDepth = value;
    } else if (field == "Countersink diameter") {
        m_params.sinkDiameter = value;
    } else if (field == "Countersink angle") {
        m_params.sinkAngle = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
