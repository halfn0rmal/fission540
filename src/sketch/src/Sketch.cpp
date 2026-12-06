#include "fission/sketch/Sketch.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fission::sketch {

double length(Vec2 v) { return std::hypot(v.x, v.y); }

double Geometry::radius() const {
    switch (type) {
    case GeomType::Circle:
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
    }
    return {};
}

} // namespace fission::sketch
