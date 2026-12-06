#include "fission/sketch/Shapes.h"

#include "fission/sketch/Solver.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace fission::sketch {
namespace {

double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
Vec2 unit(Vec2 v) {
    const double l = length(v);
    return l > 0.0 ? v * (1.0 / l) : Vec2{1.0, 0.0};
}

Constraint make(ConstraintType type, Ref a, Ref b = {}, Ref c = {}) {
    Constraint k;
    k.type = type;
    k.a = a;
    k.b = b;
    k.c = c;
    return k;
}

void tryAdd(Sketch& s, const Constraint& c) { addConstraint(s, c); }

void chain(Sketch& s, const std::vector<int>& lines) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        tryAdd(s, make(ConstraintType::Coincident, {lines[i], Role::End}, {lines[(i + 1) % lines.size()], Role::Start}));
    }
}

} // namespace

RectangleShape addCenterRectangle(Sketch& s, Vec2 centre, Vec2 corner) {
    RectangleShape r;
    const Vec2 d = corner - centre;
    const Vec2 p0 = centre - d;
    const Vec2 p2 = corner;
    const Vec2 p1{p2.x, p0.y};
    const Vec2 p3{p0.x, p2.y};
    r.lines[0] = s.addLine(p0, p1);
    r.lines[1] = s.addLine(p1, p2);
    r.lines[2] = s.addLine(p2, p3);
    r.lines[3] = s.addLine(p3, p0);
    chain(s, {r.lines[0], r.lines[1], r.lines[2], r.lines[3]});
    for (int i = 0; i < 4; ++i) {
        tryAdd(s, make(i % 2 == 0 ? ConstraintType::Horizontal : ConstraintType::Vertical, {r.lines[i], Role::Edge}));
    }
    const int diagonal = s.addLine(p0, p2, true);
    tryAdd(s, make(ConstraintType::Coincident, {diagonal, Role::Start}, {r.lines[0], Role::Start}));
    tryAdd(s, make(ConstraintType::Coincident, {diagonal, Role::End}, {r.lines[1], Role::End}));
    r.centre = s.addPoint(centre, true);
    tryAdd(s, make(ConstraintType::Midpoint, {r.centre, Role::Start}, {diagonal, Role::Edge}));
    return r;
}

PolygonShape addPolygon(Sketch& s, Vec2 centre, Vec2 vertex, int sides) {
    PolygonShape p;
    sides = std::clamp(sides, 3, 64);
    const double r = length(vertex - centre);
    p.circle = s.addCircle(centre, r, true);
    const double start = std::atan2(vertex.y - centre.y, vertex.x - centre.x);
    std::vector<Vec2> corners;
    for (int i = 0; i < sides; ++i) {
        const double t = start + 2.0 * std::numbers::pi * i / sides;
        corners.push_back(centre + Vec2{std::cos(t), std::sin(t)} * r);
    }
    for (int i = 0; i < sides; ++i) {
        p.lines.push_back(s.addLine(corners[static_cast<std::size_t>(i)],
                                    corners[static_cast<std::size_t>((i + 1) % sides)]));
    }
    chain(s, p.lines);
    for (int line : p.lines) {
        tryAdd(s, make(ConstraintType::PointOnObject, {line, Role::Start}, {p.circle, Role::Edge}));
    }
    for (std::size_t i = 1; i < p.lines.size(); ++i) {
        tryAdd(s, make(ConstraintType::Equal, {p.lines[0], Role::Edge}, {p.lines[i], Role::Edge}));
    }
    return p;
}

SlotShape addSlot(Sketch& s, Vec2 a, Vec2 b, double width) {
    SlotShape slot;
    const double r = std::abs(width) / 2.0;
    const Vec2 d = unit(b - a);
    const Vec2 n{-d.y, d.x};
    slot.axis = s.addLine(a, b, true);
    // Around b: counter-clockwise from the right side to the left side, through the far end.
    slot.arcs[1] = s.addArc(b, b - n * r, b + n * r);
    slot.arcs[0] = s.addArc(a, a + n * r, a - n * r);
    slot.lines[0] = s.addLine(b + n * r, a + n * r); // left side
    slot.lines[1] = s.addLine(a - n * r, b - n * r); // right side
    const auto C = ConstraintType::Coincident;
    tryAdd(s, make(C, {slot.arcs[0], Role::Center}, {slot.axis, Role::Start}));
    tryAdd(s, make(C, {slot.arcs[1], Role::Center}, {slot.axis, Role::End}));
    tryAdd(s, make(C, {slot.arcs[1], Role::End}, {slot.lines[0], Role::Start}));
    tryAdd(s, make(C, {slot.lines[0], Role::End}, {slot.arcs[0], Role::Start}));
    tryAdd(s, make(C, {slot.arcs[0], Role::End}, {slot.lines[1], Role::Start}));
    tryAdd(s, make(C, {slot.lines[1], Role::End}, {slot.arcs[1], Role::Start}));
    // Tangent where each side meets each arc.
    tryAdd(s, make(ConstraintType::Tangent, {slot.lines[0], Role::Edge}, {slot.arcs[1], Role::End}));
    tryAdd(s, make(ConstraintType::Tangent, {slot.lines[0], Role::Edge}, {slot.arcs[0], Role::Start}));
    tryAdd(s, make(ConstraintType::Tangent, {slot.lines[1], Role::Edge}, {slot.arcs[0], Role::End}));
    tryAdd(s, make(ConstraintType::Tangent, {slot.lines[1], Role::Edge}, {slot.arcs[1], Role::Start}));
    tryAdd(s, make(ConstraintType::Equal, {slot.arcs[0], Role::Edge}, {slot.arcs[1], Role::Edge}));
    return slot;
}

std::optional<std::pair<Ref, Ref>> lineCorner(const Sketch& s, Vec2 at, double tolerance) {
    std::vector<std::pair<Ref, double>> ends;
    for (int g = 0; g < s.geometryCount(); ++g) {
        const Geometry& geo = s.geometry(g);
        if (geo.type != GeomType::Line || geo.external || geo.construction) {
            continue;
        }
        for (Role role : {Role::Start, Role::End}) {
            const double d = length(s.point({g, role}) - at);
            if (d <= tolerance) {
                ends.push_back({{g, role}, d});
            }
        }
    }
    std::sort(ends.begin(), ends.end(), [](const auto& x, const auto& y) { return x.second < y.second; });
    for (std::size_t i = 0; i < ends.size(); ++i) {
        for (std::size_t j = i + 1; j < ends.size(); ++j) {
            const Ref a = ends[i].first;
            const Ref b = ends[j].first;
            if (a.geom != b.geom && length(s.point(a) - s.point(b)) < 1e-6) {
                return std::make_pair(a, b);
            }
        }
    }
    return std::nullopt;
}

std::optional<int> filletCorner(Sketch& s, Ref endA, Ref endB, double radius) {
    if (!(radius > 0.0)) {
        return std::nullopt;
    }
    const Vec2 p = s.point(endA);
    auto other = [](Ref r) { return Ref{r.geom, r.role == Role::Start ? Role::End : Role::Start}; };
    const Vec2 a = s.point(other(endA));
    const Vec2 b = s.point(other(endB));
    const Vec2 u1 = unit(a - p);
    const Vec2 u2 = unit(b - p);
    const double angle = std::acos(std::clamp(dot(u1, u2), -1.0, 1.0));
    if (angle < 1e-6 || std::abs(angle - std::numbers::pi) < 1e-6) {
        return std::nullopt; // the lines are in line: nothing to round
    }
    const double t = radius / std::tan(angle / 2.0);
    if (t >= length(a - p) || t >= length(b - p)) {
        return std::nullopt; // would eat a whole line
    }
    const Vec2 t1 = p + u1 * t;
    const Vec2 t2 = p + u2 * t;
    const Vec2 centre = p + unit(u1 + u2) * (radius / std::sin(angle / 2.0));

    // As in Fusion, the sharp corner lives on as a construction point on both lines, and
    // whatever was attached to the corner (dimensions, coincidences) moves onto it.
    const int sharp = s.addPoint(p, true);
    const Ref sharpRef{sharp, Role::Start};
    std::vector<int> drop;
    for (std::size_t i = 0; i < s.constraints().size(); ++i) {
        Constraint& c = s.constraints()[i];
        if (c.type == ConstraintType::Coincident &&
            ((c.a == endA && c.b == endB) || (c.a == endB && c.b == endA))) {
            drop.push_back(static_cast<int>(i));
            continue;
        }
        // A line's own length (or x / y extent) becomes the distance from the sharp.
        const bool lineSize = (c.type == ConstraintType::Distance || c.type == ConstraintType::DistanceX ||
                               c.type == ConstraintType::DistanceY) &&
                              !c.b.valid() && c.a.role == Role::Edge &&
                              (c.a.geom == endA.geom || c.a.geom == endB.geom);
        if (lineSize) {
            const Ref end = c.a.geom == endA.geom ? endA : endB;
            c.a = sharpRef;
            c.b = other(end);
            if (end.role == Role::End && c.type != ConstraintType::Distance) {
                c.value = -c.value; // measured from the other end now
            }
            continue;
        }
        for (Ref* r : {&c.a, &c.b, &c.c}) {
            if (*r == endA || *r == endB) {
                *r = sharpRef;
            }
        }
        if (c.a.valid() && c.a == c.b) {
            drop.push_back(static_cast<int>(i)); // would tie the sharp to itself
        }
    }
    s.removeConstraints(drop);
    s.setPoint(endA, t1);
    s.setPoint(endB, t2);
    // Counter-clockwise from one tangent point to the other, the short way round.
    const bool forward = cross(t1 - centre, t2 - centre) > 0.0;
    const int arc = forward ? s.addArc(centre, t1, t2) : s.addArc(centre, t2, t1);
    const Ref arcA{arc, forward ? Role::Start : Role::End};
    const Ref arcB{arc, forward ? Role::End : Role::Start};
    tryAdd(s, make(ConstraintType::Coincident, endA, arcA));
    tryAdd(s, make(ConstraintType::Coincident, endB, arcB));
    tryAdd(s, make(ConstraintType::Tangent, {endA.geom, Role::Edge}, arcA));
    tryAdd(s, make(ConstraintType::Tangent, {endB.geom, Role::Edge}, arcB));
    tryAdd(s, make(ConstraintType::PointOnObject, sharpRef, {endA.geom, Role::Edge}));
    tryAdd(s, make(ConstraintType::PointOnObject, sharpRef, {endB.geom, Role::Edge}));
    Constraint dim = make(ConstraintType::Radius, {arc, Role::Edge});
    dim.value = radius;
    if (addConstraint(s, dim) != AddStatus::Added) {
        dim.driving = false;
        addConstraint(s, dim);
    }
    return arc;
}

std::vector<int> mirror(Sketch& s, const std::vector<int>& geometries, int mirrorLine) {
    std::vector<int> created;
    if (mirrorLine < 0 || mirrorLine >= s.geometryCount() || s.geometry(mirrorLine).type != GeomType::Line) {
        return created;
    }
    const Geometry axis = s.geometry(mirrorLine);
    const Vec2 o = axis.a;
    const Vec2 d = unit(axis.b - axis.a);
    auto reflect = [&](Vec2 p) {
        const Vec2 v = p - o;
        const Vec2 along = d * dot(v, d);
        return o + along * 2.0 - v;
    };
    auto onAxis = [&](Vec2 p) { return std::abs(cross(d, p - o)) < 1e-9; };

    std::map<int, int> copyOf;
    std::map<int, bool> swapped; // arcs reverse direction in a mirror
    for (int g : geometries) {
        if (g == mirrorLine || g < 0 || g >= s.geometryCount() || copyOf.count(g) != 0) {
            continue;
        }
        Geometry m = s.geometry(g);
        m.external = false;
        switch (m.type) {
        case GeomType::Point:
            m.a = reflect(m.a);
            break;
        case GeomType::Line:
            m.a = reflect(m.a);
            m.b = reflect(m.b);
            break;
        case GeomType::Circle:
            m.c = reflect(m.c);
            break;
        case GeomType::Arc: {
            const Vec2 a = reflect(m.b);
            const Vec2 b = reflect(m.a);
            m.a = a;
            m.b = b;
            m.c = reflect(m.c);
            swapped[g] = true;
            break;
        }
        }
        const int copy = s.addGeometry(m);
        copyOf[g] = copy;
        created.push_back(copy);
    }
    auto mapRef = [&](Ref r) -> std::optional<Ref> {
        const auto it = copyOf.find(r.geom);
        if (it == copyOf.end()) {
            return std::nullopt;
        }
        Role role = r.role;
        if (swapped.count(r.geom) != 0) {
            role = role == Role::Start ? Role::End : role == Role::End ? Role::Start : role;
        }
        return Ref{it->second, role};
    };

    // Copy the coincidences inside the mirrored set (and onto the mirror line).
    const std::vector<Constraint> existing = s.constraints();
    for (const Constraint& c : existing) {
        if (c.type != ConstraintType::Coincident) {
            continue;
        }
        const auto a = mapRef(c.a);
        const auto b = mapRef(c.b);
        if (a && b) {
            tryAdd(s, make(ConstraintType::Coincident, *a, *b));
        }
    }
    // Tie each copy to its original.
    for (const auto& [orig, copy] : copyOf) {
        const Geometry& g = s.geometry(orig);
        for (Role role : Sketch::pointRoles(g.type)) {
            const Ref from{orig, role};
            const Ref to = *mapRef(from);
            if (onAxis(s.point(from))) {
                tryAdd(s, make(ConstraintType::Coincident, from, to));
            } else {
                tryAdd(s, make(ConstraintType::Symmetric, from, to, {mirrorLine, Role::Edge}));
            }
        }
        if (g.type == GeomType::Circle || g.type == GeomType::Arc) {
            tryAdd(s, make(ConstraintType::Equal, {orig, Role::Edge}, {copy, Role::Edge}));
        }
    }
    return created;
}

} // namespace fission::sketch
