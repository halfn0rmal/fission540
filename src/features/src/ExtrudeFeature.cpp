#include "fission/features/ExtrudeFeature.h"

#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Planar.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/kernel/Booleans.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Properties.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fission::features {

ExtrudeFeature::ExtrudeFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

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

namespace {

double dotOf(const kernel::Vec3& a, const kernel::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// How far along the sketch normal the To Object target is.
double distanceToObject(const SketchFeature& sketch, const ExtrudeFeature::Params& p, const kernel::Shape& body,
                        const core::ComputeContext* context) {
    std::optional<kernel::Plane> target;
    if (!p.toPlaneId.empty()) {
        const auto* plane = context != nullptr ? dynamic_cast<const ConstructionPlaneFeature*>(context->earlier(p.toPlaneId))
                                               : nullptr;
        if (plane == nullptr) {
            throw kernel::KernelError("The plane to extrude to is missing or later in the timeline");
        }
        target = plane->plane();
    } else if (p.toFace) {
        const double tolerance = 1e-4 + 1e-6 * kernel::boundingSize(body);
        const auto face = kernel::findFace(body, *p.toFace, tolerance);
        if (!face) {
            throw kernel::KernelError("The face to extrude to no longer exists");
        }
        target = kernel::planeOfFace(*face);
        if (!target) {
            throw kernel::KernelError("Extrude To Object needs a flat face");
        }
    } else {
        throw kernel::KernelError("Pick a face or plane to extrude to");
    }
    const kernel::Vec3 n = sketch.plane().normal;
    if (std::abs(std::abs(dotOf(target->normal, n)) - 1.0) > 1e-9) {
        throw kernel::KernelError("Extrude To Object needs a face or plane parallel to the sketch");
    }
    const kernel::Point3 o = sketch.plane().origin;
    const double d = dotOf({target->origin.x - o.x, target->origin.y - o.y, target->origin.z - o.z}, n);
    if (std::abs(d) < 1e-9) {
        throw kernel::KernelError("That face is in the sketch's plane");
    }
    return d;
}

// Far enough to pass through everything from the sketch plane.
double throughAll(const SketchFeature& sketch, const kernel::Shape& body) {
    const kernel::Point3 o = sketch.plane().origin;
    const kernel::Point3 c = kernel::boxCentre(body);
    const double gap = std::hypot(c.x - o.x, c.y - o.y, c.z - o.z);
    return 2.0 * (kernel::boundingSize(body) + gap) + 10.0;
}

} // namespace

kernel::Shape ExtrudeFeature::buildTool(const SketchFeature& sketch, const Params& params, const kernel::Shape& body,
                                        const core::ComputeContext* context) {
    std::vector<kernel::Shape> faces = profileFaces(sketch, params.profiles);
    // The first side's reach.
    double reach = params.distance;
    switch (params.extentType) {
    case ExtentType::Distance:
        break;
    case ExtentType::ToObject:
        reach = distanceToObject(sketch, params, body, context);
        break;
    case ExtentType::All:
        if (body.isNull()) {
            throw kernel::KernelError("There is nothing to extrude through");
        }
        reach = std::copysign(throughAll(sketch, body), params.distance == 0.0 ? 1.0 : params.distance);
        break;
    }
    double from = 0.0;
    double to = 0.0;
    switch (params.extent) {
    case Extent::OneSide:
        from = std::min(0.0, reach);
        to = std::max(0.0, reach);
        break;
    case Extent::Symmetric:
        from = -std::abs(reach);
        to = std::abs(reach);
        break;
    case Extent::TwoSides:
        from = -params.distance2;
        to = reach;
        break;
    }
    const double taper = params.taper * std::numbers::pi / 180.0;
    const kernel::Vec3 n = sketch.plane().normal;
    if (!params.thin) {
        return kernel::extrudeTapered(faces, n, from, to, taper);
    }
    // Thin: the wall between the profile grown and shrunk around its edges.
    const double t = params.thickness;
    if (!(t > 0.0)) {
        throw kernel::KernelError("The wall thickness must be more than zero");
    }
    const double grow = params.thinSide == ThinSide::Outside ? t : params.thinSide == ThinSide::Center ? t / 2.0 : 0.0;
    const double shrink = t - grow;
    std::vector<kernel::Shape> outer;
    std::vector<kernel::Shape> inner;
    for (const kernel::Shape& f : faces) {
        outer.push_back(grow > 0.0 ? kernel::offsetFace(f, grow) : f);
        try {
            inner.push_back(shrink > 0.0 ? kernel::offsetFace(f, -shrink) : f);
        } catch (const kernel::KernelError&) {
            // Thicker than the profile is wide: the wall fills it.
        }
    }
    const kernel::Shape solid = kernel::extrudeTapered(outer, n, from, to, taper);
    if (inner.empty()) {
        return solid;
    }
    // Cut the inside a hair longer so no skins are left at the ends (a tapered cut has to
    // start at the sketch plane, so it shares the end faces instead).
    const double lead = taper == 0.0 ? 1e-3 : 0.0;
    return kernel::cut(solid, kernel::extrudeTapered(inner, n, from - lead, to + lead, taper));
}

kernel::Shape ExtrudeFeature::tool(const core::ComputeContext& context, const kernel::Shape& body) const {
    const auto* sketch = dynamic_cast<const SketchFeature*>(context.earlier(m_params.sketchId));
    if (sketch == nullptr) {
        throw kernel::KernelError("Its sketch is missing, suppressed or later in the timeline");
    }
    return buildTool(*sketch, m_params, body, &context);
}

bool ExtrudeFeature::setNumber(const std::string& field, double value) {
    if (field == "Distance") {
        m_params.distance = value;
    } else if (field == "Distance 2") {
        m_params.distance2 = value;
    } else if (field == "Taper angle") {
        m_params.taper = value;
    } else if (field == "Wall thickness") {
        m_params.thickness = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
