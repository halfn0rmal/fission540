#include "fission/features/SketchFeature.h"

#include "fission/core/Expression.h"

#include <cmath>
#include <numbers>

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
    case sketch::GeomType::Ellipse:
        c.kind = kernel::PlanarCurve::Kind::Ellipse;
        c.cx = g.c.x;
        c.cy = g.c.y;
        c.x0 = g.a.x;
        c.y0 = g.a.y;
        c.r = g.r;
        break;
    case sketch::GeomType::EllipticalArc:
        c.kind = kernel::PlanarCurve::Kind::EllipticalArc;
        c.cx = g.c.x;
        c.cy = g.c.y;
        c.ax = g.major.x;
        c.ay = g.major.y;
        c.r = g.r;
        c.x0 = g.a.x;
        c.y0 = g.a.y;
        c.x1 = g.b.x;
        c.y1 = g.b.y;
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
    // Dimensions driven by parameters take their current values.
    for (sketch::Constraint& c : m_sketch.constraints()) {
        if (c.expression.empty() || !c.driving) {
            continue;
        }
        std::string error;
        const auto v = core::evaluate(c.expression, [&](const std::string& n) { return context.parameter(n); }, &error);
        if (!v) {
            m_profiles = kernel::buildProfiles(m_plane, profileCurves(m_sketch));
            throw kernel::KernelError("Dimension '" + c.expression + "': " + error);
        }
        const double magnitude = c.type == sketch::ConstraintType::Angle ? std::abs(*v) * std::numbers::pi / 180.0
                                                                         : std::abs(*v);
        // Signed dimensions (X / Y distances, angles) keep their direction.
        c.value = c.value < 0.0 ? -magnitude : magnitude;
        if (c.group != 0) {
            for (sketch::Constraint& other : m_sketch.constraints()) {
                if (other.group == c.group && other.driving) {
                    other.value = c.value;
                }
            }
        }
    }
    const bool solved = sketch::solve(m_sketch).converged;
    m_profiles = kernel::buildProfiles(m_plane, profileCurves(m_sketch));
    if (!solved) {
        throw kernel::KernelError("Sketch constraints cannot all be satisfied");
    }
    return input;
}

} // namespace fission::features
