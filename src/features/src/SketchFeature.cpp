#include "fission/features/SketchFeature.h"

#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/kernel/Error.h"
#include "fission/sketch/Solver.h"

namespace fission::features {

SketchFeature::SketchFeature(std::string id, std::string name, kernel::Plane plane, std::string planeName)
    : core::Feature(std::move(id), std::move(name)), m_plane(plane), m_planeName(std::move(planeName)) {}

kernel::PlanarCurve SketchFeature::toPlanarCurve(const sketch::Geometry& g) {
    kernel::PlanarCurve c;
    switch (g.type) {
    case sketch::GeomType::Line:
        c.kind = kernel::PlanarCurve::Kind::Line;
        c.x0 = g.a.x;
        c.y0 = g.a.y;
        c.x1 = g.b.x;
        c.y1 = g.b.y;
        break;
    case sketch::GeomType::Circle:
        c.kind = kernel::PlanarCurve::Kind::Circle;
        c.cx = g.c.x;
        c.cy = g.c.y;
        c.r = g.r;
        break;
    case sketch::GeomType::Arc:
        c.kind = kernel::PlanarCurve::Kind::Arc;
        c.cx = g.c.x;
        c.cy = g.c.y;
        c.r = g.radius();
        c.x0 = g.a.x;
        c.y0 = g.a.y;
        c.x1 = g.b.x;
        c.y1 = g.b.y;
        break;
    case sketch::GeomType::Spline:
        c.kind = kernel::PlanarCurve::Kind::Spline;
        c.closed = g.closed;
        for (const sketch::Vec2& p : g.splinePoints()) {
            c.points.push_back({p.x, p.y});
        }
        break;
    case sketch::GeomType::Point:
        break;
    }
    return c;
}

std::vector<kernel::PlanarCurve> SketchFeature::profileCurves(const sketch::Sketch& s) {
    std::vector<kernel::PlanarCurve> curves;
    for (const sketch::Geometry& g : s.geometries()) {
        if (g.construction || g.type == sketch::GeomType::Point) {
            continue;
        }
        curves.push_back(toPlanarCurve(g));
    }
    return curves;
}

kernel::Shape SketchFeature::execute(const kernel::Shape& input, const core::ComputeContext& context) {
    if (!m_planeFeatureId.empty()) {
        const auto* plane = dynamic_cast<const ConstructionPlaneFeature*>(context.earlier(m_planeFeatureId));
        if (plane == nullptr) {
            m_profiles.clear();
            throw kernel::KernelError("Its construction plane is missing, suppressed or later in the timeline");
        }
        m_plane = plane->plane();
    }
    const bool solved = sketch::solve(m_sketch).converged;
    m_profiles = kernel::buildProfiles(m_plane, profileCurves(m_sketch));
    if (!solved) {
        throw kernel::KernelError("Sketch constraints cannot all be satisfied");
    }
    return input;
}

} // namespace fission::features
