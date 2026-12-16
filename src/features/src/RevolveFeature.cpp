#include "fission/features/RevolveFeature.h"

#include "fission/features/ConstructionAxisFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"

#include <numbers>

namespace fission::features {

RevolveFeature::RevolveFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape RevolveFeature::buildTool(const SketchFeature& sketch, const Params& params,
                                        const std::optional<kernel::Line3>& axis) {
    const auto faces = ExtrudeFeature::profileFaces(sketch, params.profiles);
    if (!params.axisFeatureId.empty()) {
        if (!axis) {
            throw kernel::KernelError("Its axis is missing, suppressed or later in the timeline");
        }
        return kernel::revolve(faces, axis->origin, axis->direction, params.angle * std::numbers::pi / 180.0);
    }
    kernel::Point3 origin{};
    kernel::Vec3 dir{};
    switch (params.axis) {
    case Axis::X:
        dir = {1.0, 0.0, 0.0};
        break;
    case Axis::Y:
        dir = {0.0, 1.0, 0.0};
        break;
    case Axis::Z:
        dir = {0.0, 0.0, 1.0};
        break;
    case Axis::SketchLine: {
        const auto& geoms = sketch.sketch().geometries();
        if (params.axisLine < 0 || params.axisLine >= static_cast<int>(geoms.size()) ||
            geoms[static_cast<std::size_t>(params.axisLine)].type != sketch::GeomType::Line) {
            throw kernel::KernelError("Pick a line of the sketch as the axis");
        }
        const sketch::Geometry& g = geoms[static_cast<std::size_t>(params.axisLine)];
        origin = sketch.plane().toWorld(g.a.x, g.a.y);
        const kernel::Point3 end = sketch.plane().toWorld(g.b.x, g.b.y);
        dir = {end.x - origin.x, end.y - origin.y, end.z - origin.z};
        break;
    }
    }
    return kernel::revolve(faces, origin, dir, params.angle * std::numbers::pi / 180.0);
}

kernel::Shape RevolveFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    const auto* sketch = dynamic_cast<const SketchFeature*>(context.earlier(m_params.sketchId));
    if (sketch == nullptr) {
        throw kernel::KernelError("Its sketch is missing, suppressed or later in the timeline");
    }
    std::optional<kernel::Line3> axis;
    if (!m_params.axisFeatureId.empty()) {
        if (const auto* f = dynamic_cast<const ConstructionAxisFeature*>(context.earlier(m_params.axisFeatureId))) {
            axis = f->axis();
        }
    }
    return buildTool(*sketch, m_params, axis);
}

bool RevolveFeature::setNumber(const std::string& field, double value) {
    if (field == "Angle") {
        m_params.angle = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
