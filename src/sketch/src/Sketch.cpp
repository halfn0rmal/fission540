#include "fission/sketch/Sketch.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace fission::sketch {

double length(Vec2 v) { return std::hypot(v.x, v.y); }

std::vector<Vec2> Geometry::splinePoints() const {
    std::vector<Vec2> pts{a};
    pts.insert(pts.end(), fit.begin(), fit.end());
    if (!closed) {
        pts.push_back(b);
    }
    return pts;
}

std::vector<Vec2> sampleEllipse(Vec2 c, Vec2 a, double r, int count) {
    const Vec2 major = a - c;
    const double big = length(major);
    const Vec2 u = big > 0.0 ? major * (1.0 / big) : Vec2{1.0, 0.0};
    const Vec2 v{-u.y, u.x};
    std::vector<Vec2> out;
    for (int i = 0; i <= count; ++i) {
        const double t = 2.0 * 3.14159265358979323846 * i / count;
        out.push_back(c + u * (big * std::cos(t)) + v * (r * std::sin(t)));
    }
    return out;
}

std::vector<Vec2> sampleSpline(const std::vector<Vec2>& points, bool closed, int perSpan) {
    const auto n = static_cast<int>(points.size());
    if (n < 2) {
        return points;
    }
    auto at = [&](int i) {
        if (closed) {
            return points[static_cast<std::size_t>(((i % n) + n) % n)];
        }
        // Open ends: mirror the neighbour so the curve starts and ends naturally.
        if (i < 0) {
            return points[0] * 2.0 - points[1];
        }
        if (i >= n) {
            return points[static_cast<std::size_t>(n - 1)] * 2.0 - points[static_cast<std::size_t>(n - 2)];
        }
        return points[static_cast<std::size_t>(i)];
    };
    std::vector<Vec2> out;
    const int spans = closed ? n : n - 1;
    for (int i = 0; i < spans; ++i) {
        const Vec2 p0 = at(i - 1);
        const Vec2 p1 = at(i);
        const Vec2 p2 = at(i + 1);
        const Vec2 p3 = at(i + 2);
        // Centripetal parametrisation: no cusps or loops between close points.
        auto knot = [](double t, Vec2 x, Vec2 y) { return t + std::sqrt(std::max(length(y - x), 1e-12)); };
        const double t0 = 0.0;
        const double t1 = knot(t0, p0, p1);
        const double t2 = knot(t1, p1, p2);
        const double t3 = knot(t2, p2, p3);
        for (int k = 0; k < perSpan; ++k) {
            const double t = t1 + (t2 - t1) * k / perSpan;
            const Vec2 a1 = p0 * ((t1 - t) / (t1 - t0)) + p1 * ((t - t0) / (t1 - t0));
            const Vec2 a2 = p1 * ((t2 - t) / (t2 - t1)) + p2 * ((t - t1) / (t2 - t1));
            const Vec2 a3 = p2 * ((t3 - t) / (t3 - t2)) + p3 * ((t - t2) / (t3 - t2));
            const Vec2 b1 = a1 * ((t2 - t) / (t2 - t0)) + a2 * ((t - t0) / (t2 - t0));
            const Vec2 b2 = a2 * ((t3 - t) / (t3 - t1)) + a3 * ((t - t1) / (t3 - t1));
            out.push_back(b1 * ((t2 - t) / (t2 - t1)) + b2 * ((t - t1) / (t2 - t1)));
        }
    }
    out.push_back(closed ? points.front() : points.back());
    return out;
}

double Geometry::ellipseAngle(Vec2 p) const {
    const Vec2 m = majorEnd() - c;
    const double big = length(m);
    if (big <= 0.0 || r <= 0.0) {
        return 0.0;
    }
    const Vec2 e = p - c;
    const double x = (m.x * e.x + m.y * e.y) / (big * big);
    const double y = (m.x * e.y - m.y * e.x) / (big * r);
    const double t = std::atan2(y, x);
    return t < 0.0 ? t + 2.0 * std::numbers::pi : t;
}

Vec2 Geometry::ellipsePoint(double angle) const {
    const Vec2 m = majorEnd() - c;
    const double big = length(m);
    const Vec2 u = big > 0.0 ? m * (1.0 / big) : Vec2{1.0, 0.0};
    const Vec2 v{-u.y, u.x};
    return c + u * (big * std::cos(angle)) + v * (r * std::sin(angle));
}

std::vector<Vec2> samplePath(const Geometry& g, int count) {
    constexpr double twoPi = 2.0 * std::numbers::pi;
    switch (g.type) {
    case GeomType::Point:
        return {g.a};
    case GeomType::Line:
        return {g.a, g.b};
    case GeomType::Circle:
    case GeomType::Arc: {
        const double r = g.radius();
        const double a0 = g.type == GeomType::Circle ? 0.0 : std::atan2(g.a.y - g.c.y, g.a.x - g.c.x);
        double sweep = twoPi;
        if (g.type == GeomType::Arc) {
            sweep = std::fmod(std::atan2(g.b.y - g.c.y, g.b.x - g.c.x) - a0 + 2.0 * twoPi, twoPi);
            if (sweep <= 1e-12) {
                sweep = twoPi;
            }
        }
        const int n = std::max(2, static_cast<int>(std::ceil(count * sweep / twoPi)));
        std::vector<Vec2> out;
        for (int i = 0; i <= n; ++i) {
            const double t = a0 + sweep * i / n;
            out.push_back({g.c.x + r * std::cos(t), g.c.y + r * std::sin(t)});
        }
        return out;
    }
    case GeomType::Ellipse:
        return sampleEllipse(g.c, g.a, g.r, count);
    case GeomType::EllipticalArc: {
        const double t0 = g.ellipseAngle(g.a);
        double sweep = std::fmod(g.ellipseAngle(g.b) - t0 + twoPi, twoPi);
        if (sweep <= 1e-12) {
            sweep = twoPi;
        }
        const int n = std::max(2, static_cast<int>(std::ceil(count * sweep / twoPi)));
        std::vector<Vec2> out;
        for (int i = 0; i <= n; ++i) {
            out.push_back(g.ellipsePoint(t0 + sweep * i / n));
        }
        out.front() = g.a;
        out.back() = g.b;
        return out;
    }
    case GeomType::Spline:
        return sampleSpline(g.splinePoints(), g.closed, std::max(4, count / 6));
    }
    return {};
}

double Geometry::radius() const {
    switch (type) {
    case GeomType::Circle:
    case GeomType::Ellipse:
    case GeomType::EllipticalArc:
        return r;
    case GeomType::Arc:
        return length(a - c);
    default:
        return 0.0;
    }
}

bool isDimension(ConstraintType type) {
    switch (type) {
    case ConstraintType::Distance:
    case ConstraintType::DistanceX:
    case ConstraintType::DistanceY:
    case ConstraintType::Radius:
    case ConstraintType::Diameter:
    case ConstraintType::Angle:
    case ConstraintType::Offset:
        return true;
    default:
        return false;
    }
}

Sketch::Sketch() {
    Geometry origin;
    origin.type = GeomType::Point;
    origin.construction = true;
    origin.external = true;
    m_geometries.push_back(origin);
}

const Geometry& Sketch::geometry(int index) const {
    return m_geometries.at(static_cast<std::size_t>(index));
}

Geometry& Sketch::geometry(int index) { return m_geometries.at(static_cast<std::size_t>(index)); }

int Sketch::addSpline(const std::vector<Vec2>& points, bool closed, bool construction) {
    if (points.size() < (closed ? 3U : 2U)) {
        throw std::invalid_argument("addSpline: too few points");
    }
    Geometry g;
    g.type = GeomType::Spline;
    g.closed = closed;
    g.a = points.front();
    g.b = closed ? points.front() : points.back();
    g.fit.assign(points.begin() + 1, closed ? points.end() : points.end() - 1);
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addEllipse(Vec2 centre, Vec2 majorEnd, double minorRadius, bool construction) {
    Geometry g;
    g.type = GeomType::Ellipse;
    g.c = centre;
    g.a = majorEnd;
    g.r = minorRadius;
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addGeometry(const Geometry& geometry) {
    m_geometries.push_back(geometry);
    return geometryCount() - 1;
}

int Sketch::addPoint(Vec2 p, bool construction) {
    Geometry g;
    g.type = GeomType::Point;
    g.a = p;
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addEllipticalArc(Vec2 centre, Vec2 majorEnd, double minorRadius, Vec2 start, Vec2 end,
                             bool construction) {
    Geometry g;
    g.type = GeomType::EllipticalArc;
    g.c = centre;
    g.major = majorEnd;
    g.r = minorRadius;
    g.a = g.ellipsePoint(g.ellipseAngle(start));
    g.b = g.ellipsePoint(g.ellipseAngle(end));
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addLine(Vec2 a, Vec2 b, bool construction) {
    Geometry g;
    g.type = GeomType::Line;
    g.a = a;
    g.b = b;
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addCircle(Vec2 centre, double radius, bool construction) {
    Geometry g;
    g.type = GeomType::Circle;
    g.c = centre;
    g.r = radius;
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addArc(Vec2 centre, Vec2 start, Vec2 end, bool construction) {
    Geometry g;
    g.type = GeomType::Arc;
    g.c = centre;
    g.a = start;
    const double r = length(start - centre);
    const Vec2 d = end - centre;
    const double len = length(d);
    g.b = len > 0.0 ? centre + d * (r / len) : start;
    g.construction = construction;
    return addGeometry(g);
}

int Sketch::addConstraint(const Constraint& constraint) {
    m_constraints.push_back(constraint);
    return static_cast<int>(m_constraints.size()) - 1;
}

void Sketch::removeGeometries(std::vector<int> indices) {
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    // Geometry 0 is the projected origin and always stays.
    std::erase_if(indices, [this](int i) { return i <= 0 || i >= geometryCount(); });
    if (indices.empty()) {
        return;
    }

    // New index for each old one; -1 if removed.
    std::vector<int> remap(m_geometries.size(), -1);
    std::vector<Geometry> kept;
    std::size_t next = 0;
    for (std::size_t i = 0; i < m_geometries.size(); ++i) {
        if (next < indices.size() && static_cast<std::size_t>(indices[next]) == i) {
            ++next;
            continue;
        }
        remap[i] = static_cast<int>(kept.size());
        kept.push_back(m_geometries[i]);
    }
    m_geometries = std::move(kept);

    auto fix = [&remap](Ref& ref) {
        if (!ref.valid()) {
            return true;
        }
        ref.geom = remap[static_cast<std::size_t>(ref.geom)];
        return ref.valid();
    };
    std::vector<Constraint> constraints;
    for (Constraint c : m_constraints) {
        const bool hadB = c.b.valid();
        const bool hadC = c.c.valid();
        if (fix(c.a) && fix(c.b) && fix(c.c) && (c.b.valid() == hadB) && (c.c.valid() == hadC)) {
            constraints.push_back(c);
        }
    }
    m_constraints = std::move(constraints);
}

void Sketch::removeConstraints(std::vector<int> indices) {
    std::sort(indices.begin(), indices.end(), std::greater<>());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    for (int i : indices) {
        if (i >= 0 && i < static_cast<int>(m_constraints.size())) {
            m_constraints.erase(m_constraints.begin() + i);
        }
    }
}

Vec2 Sketch::point(Ref ref) const {
    const Geometry& g = geometry(ref.geom);
    switch (g.type) {
    case GeomType::Point:
        return g.a;
    case GeomType::Line:
        if (ref.role == Role::Start) {
            return g.a;
        }
        if (ref.role == Role::End) {
            return g.b;
        }
        return (g.a + g.b) * 0.5;
    case GeomType::Circle:
        return g.c;
    case GeomType::Arc:
        if (ref.role == Role::Start) {
            return g.a;
        }
        if (ref.role == Role::End) {
            return g.b;
        }
        return g.c;
    case GeomType::Ellipse:
        return ref.role == Role::Start ? g.a : g.c;
    case GeomType::EllipticalArc:
        if (ref.role == Role::Start) {
            return g.a;
        }
        if (ref.role == Role::End) {
            return g.b;
        }
        return g.c;
    case GeomType::Spline:
        if (ref.role == Role::End) {
            return g.b;
        }
        if (ref.role == Role::Edge && !g.fit.empty()) {
            return g.fit[g.fit.size() / 2];
        }
        return g.a;
    }
    throw std::logic_error("Sketch::point: bad geometry");
}

void Sketch::setPoint(Ref ref, Vec2 p) {
    Geometry& g = geometry(ref.geom);
    switch (g.type) {
    case GeomType::Point:
        g.a = p;
        return;
    case GeomType::Line:
        (ref.role == Role::End ? g.b : g.a) = p;
        return;
    case GeomType::Circle:
        g.c = p;
        return;
    case GeomType::Arc:
        if (ref.role == Role::Start) {
            g.a = p;
        } else if (ref.role == Role::End) {
            g.b = p;
        } else {
            g.c = p;
        }
        return;
    case GeomType::Ellipse:
        if (ref.role == Role::Start) {
            g.a = p;
        } else {
            g.a = g.a + (p - g.c);
            g.c = p;
        }
        return;
    case GeomType::EllipticalArc:
        if (ref.role == Role::Start) {
            g.a = p;
        } else if (ref.role == Role::End) {
            g.b = p;
        } else {
            const Vec2 d = p - g.c;
            g.a = g.a + d;
            g.b = g.b + d;
            g.major = g.major + d;
            g.c = p;
        }
        return;
    case GeomType::Spline:
        if (ref.role == Role::End && !g.closed) {
            g.b = p;
        } else {
            g.a = p;
            if (g.closed) {
                g.b = p;
            }
        }
        return;
    }
}

std::vector<Role> Sketch::pointRoles(GeomType type) {
    switch (type) {
    case GeomType::Point:
        return {Role::Start};
    case GeomType::Line:
        return {Role::Start, Role::End};
    case GeomType::Circle:
        return {Role::Center};
    case GeomType::Arc:
        return {Role::Center, Role::Start, Role::End};
    case GeomType::Spline:
        return {Role::Start, Role::End};
    case GeomType::Ellipse:
        return {Role::Center, Role::Start};
    case GeomType::EllipticalArc:
        return {Role::Center, Role::Start, Role::End};
    }
    return {};
}

} // namespace fission::sketch
