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
        case GeomType::Ellipse:
            m.a = reflect(m.a);
            m.c = reflect(m.c);
            break;
        case GeomType::EllipticalArc: {
            const Vec2 a = reflect(m.b);
            const Vec2 b = reflect(m.a);
            m.a = a;
            m.b = b;
            m.c = reflect(m.c);
            m.major = reflect(m.major);
            swapped[g] = true;
            break;
        }
        case GeomType::Spline:
            m.a = reflect(m.a);
            m.b = reflect(m.b);
            for (Vec2& f : m.fit) {
                f = reflect(f);
            }
            break;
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

namespace {

// One pattern instance: a move, or a turn about a centre point.
struct Placement {
    Vec2 offset;
    double angle = 0.0;
};

std::vector<int> pattern(Sketch& s, const std::vector<int>& geometries, const std::vector<Placement>& places,
                         std::optional<Ref> centre) {
    std::vector<int> created;
    std::vector<int> sources;
    for (int g : geometries) {
        if (g >= 0 && g < s.geometryCount() && std::find(sources.begin(), sources.end(), g) == sources.end() &&
            !(centre && centre->geom == g && s.geometry(g).type == GeomType::Point)) {
            sources.push_back(g);
        }
    }
    if (sources.empty()) {
        return created;
    }
    const Vec2 c = centre ? s.point(*centre) : Vec2{};
    for (const Placement& place : places) {
        const double cs = std::cos(place.angle);
        const double sn = std::sin(place.angle);
        auto move = [&](Vec2 p) {
            if (!centre) {
                return p + place.offset;
            }
            const Vec2 d = p - c;
            return c + Vec2{cs * d.x - sn * d.y, sn * d.x + cs * d.y};
        };
        for (int g : sources) {
            Geometry m = s.geometry(g);
            m.external = false;
            m.a = move(m.a);
            m.b = move(m.b);
            m.c = move(m.c);
            m.major = move(m.major);
            for (Vec2& f : m.fit) {
                f = move(f);
            }
            const int copy = s.addGeometry(m);
            created.push_back(copy);
            for (Role role : Sketch::pointRoles(m.type)) {
                Constraint k = make(ConstraintType::Pattern, {g, role}, {copy, role}, centre.value_or(Ref{}));
                k.value = centre ? place.angle : place.offset.x;
                k.value2 = centre ? 0.0 : place.offset.y;
                s.addConstraint(k); // fully determined copies: no need to check each one
            }
            if (m.type == GeomType::Circle) {
                s.addConstraint(make(ConstraintType::Equal, {g, Role::Edge}, {copy, Role::Edge}));
            }
        }
    }
    solve(s);
    return created;
}

} // namespace

std::vector<int> rectangularPattern(Sketch& s, const std::vector<int>& geometries, Vec2 step1, int count1, Vec2 step2,
                                    int count2) {
    std::vector<Placement> places;
    for (int i = 0; i < std::max(1, count1); ++i) {
        for (int j = 0; j < std::max(1, count2); ++j) {
            if (i != 0 || j != 0) {
                places.push_back({step1 * static_cast<double>(i) + step2 * static_cast<double>(j), 0.0});
            }
        }
    }
    return pattern(s, geometries, places, std::nullopt);
}

std::vector<int> circularPattern(Sketch& s, const std::vector<int>& geometries, Ref centre, int count, double angle) {
    if (!centre.valid() || centre.geom >= s.geometryCount()) {
        return {};
    }
    const int n = std::max(1, count);
    const bool full = std::abs(angle) >= 2.0 * std::numbers::pi - 1e-9;
    const double step = full ? angle / n : (n > 1 ? angle / (n - 1) : 0.0);
    std::vector<Placement> places;
    for (int i = 1; i < n; ++i) {
        places.push_back({{}, step * i});
    }
    return pattern(s, geometries, places, centre);
}

} // namespace fission::sketch

// ---------------------------------------------------------------------------
// Offset

namespace fission::sketch {
namespace {

bool isChainCurve(const Geometry& g) {
    return g.type == GeomType::Line || g.type == GeomType::Arc || (g.type == GeomType::Spline && !g.closed);
}

// A chain element walked from `entry` to `exit` (forward: from the geometry's start).
struct Step {
    int geom = -1;
    bool forward = true;
};

std::vector<Step> orient(const Sketch& s, const std::vector<int>& chain, double tol) {
    std::vector<Step> steps;
    for (std::size_t i = 0; i < chain.size(); ++i) {
        const Geometry& g = s.geometry(chain[i]);
        bool forward = true;
        if (i == 0) {
            if (chain.size() > 1) {
                const Geometry& next = s.geometry(chain[1]);
                const bool endTouches = length(g.b - next.a) < tol || length(g.b - next.b) < tol;
                forward = endTouches;
            }
        } else {
            const Step& prev = steps.back();
            const Geometry& pg = s.geometry(prev.geom);
            const Vec2 exit = prev.forward ? pg.b : pg.a;
            forward = length(g.a - exit) < tol;
        }
        steps.push_back({chain[i], forward});
    }
    return steps;
}

Vec2 unitOf(Vec2 v) {
    const double l = length(v);
    return l > 0.0 ? v * (1.0 / l) : Vec2{1.0, 0.0};
}

double crossOf(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
double dotOf(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }

// Intersections of two unbounded offset curves (lines infinite, arcs as circles).
std::vector<Vec2> meet(const Geometry& a, const Geometry& b) {
    auto isLine = [](const Geometry& g) { return g.type == GeomType::Line; };
    if (isLine(a) && isLine(b)) {
        const Vec2 d1 = a.b - a.a;
        const Vec2 d2 = b.b - b.a;
        const double den = crossOf(d1, d2);
        if (std::abs(den) < 1e-12 * length(d1) * length(d2)) {
            return {};
        }
        return {a.a + d1 * (crossOf(b.a - a.a, d2) / den)};
    }
    if (isLine(a) || isLine(b)) {
        const Geometry& line = isLine(a) ? a : b;
        const Geometry& circ = isLine(a) ? b : a;
        const Vec2 u = unitOf(line.b - line.a);
        const Vec2 foot = line.a + u * dotOf(circ.c - line.a, u);
        const double dist = length(circ.c - foot);
        const double r = circ.radius();
        if (dist > r) {
            return {};
        }
        const double half = std::sqrt(r * r - dist * dist);
        return {foot - u * half, foot + u * half};
    }
    const double r1 = a.radius();
    const double r2 = b.radius();
    const Vec2 d = b.c - a.c;
    const double dist = length(d);
    if (dist < 1e-12 || dist > r1 + r2 || dist < std::abs(r1 - r2)) {
        return {};
    }
    const double along = (dist * dist + r1 * r1 - r2 * r2) / (2.0 * dist);
    const double h = std::sqrt(std::max(0.0, r1 * r1 - along * along));
    const Vec2 u = d * (1.0 / dist);
    const Vec2 n{-u.y, u.x};
    const Vec2 base = a.c + u * along;
    return {base + n * h, base - n * h};
}

// Moves the entry (or exit) end of a stepped curve to `p` (on its curve).
void setEnd(Geometry& g, bool forward, bool exit, Vec2 p) {
    const bool atB = forward == exit;
    (atB ? g.b : g.a) = p;
}

} // namespace

std::vector<int> connectedChain(const Sketch& s, int geom, double tol) {
    const Geometry& g0 = s.geometry(geom);
    if (g0.type == GeomType::Circle || (g0.type == GeomType::Spline && g0.closed)) {
        return {geom};
    }
    if (!isChainCurve(g0)) {
        return {};
    }
    std::vector<int> chain{geom};
    auto used = [&](int g) { return std::find(chain.begin(), chain.end(), g) != chain.end(); };
    // Grows the chain from one free end.
    auto grow = [&](Vec2 end, bool atBack) {
        for (;;) {
            int found = -1;
            Vec2 next{};
            for (int g = 0; g < s.geometryCount(); ++g) {
                const Geometry& o = s.geometry(g);
                if (used(g) || !isChainCurve(o) || o.construction != g0.construction) {
                    continue;
                }
                if (length(o.a - end) < tol) {
                    found = g;
                    next = o.b;
                } else if (length(o.b - end) < tol) {
                    found = g;
                    next = o.a;
                }
                if (found >= 0) {
                    break;
                }
            }
            if (found < 0) {
                return;
            }
            if (atBack) {
                chain.push_back(found);
            } else {
                chain.insert(chain.begin(), found);
            }
            end = next;
        }
    };
    grow(g0.b, true);
    // A closed loop has already come round to the start.
    const auto steps = orient(s, chain, tol);
    const Geometry& last = s.geometry(steps.back().geom);
    const Vec2 exit = steps.back().forward ? last.b : last.a;
    if (chain.size() > 1 && length(exit - g0.a) < tol) {
        return chain;
    }
    grow(g0.a, false);
    return chain;
}

int chainSide(const Sketch& s, const std::vector<int>& chain, Vec2 p) {
    const auto steps = orient(s, chain, 1e-6);
    double best = 1e300;
    int side = 1;
    for (const Step& st : steps) {
        const Geometry& g = s.geometry(st.geom);
        Vec2 q;
        Vec2 t;
        if (g.type == GeomType::Line) {
            const Vec2 d = g.b - g.a;
            const double l2 = dotOf(d, d);
            const double k = l2 > 0.0 ? std::clamp(dotOf(p - g.a, d) / l2, 0.0, 1.0) : 0.0;
            q = g.a + d * k;
            t = st.forward ? d : d * -1.0;
        } else if (g.type == GeomType::Arc || g.type == GeomType::Circle) {
            const Vec2 radial = unitOf(p - g.c);
            q = g.c + radial * g.radius();
            t = Vec2{-radial.y, radial.x}; // counter-clockwise
            if (!st.forward) {
                t = t * -1.0;
            }
        } else {
            continue;
        }
        const double dist = length(p - q);
        if (dist < best) {
            best = dist;
            side = crossOf(t, p - q) >= 0.0 ? 1 : -1;
        }
    }
    return side;
}

std::vector<int> offsetChain(Sketch& s, const std::vector<int>& chain, double distance,
                             const std::optional<Vec2>& towards) {
    constexpr double tol = 1e-6;
    if (chain.empty() || std::abs(distance) < 1e-9) {
        return {};
    }
    const int side = towards ? chainSide(s, chain, *towards) : (distance > 0.0 ? 1 : -1);
    const double d = std::abs(distance);
    const auto steps = orient(s, chain, tol);

    // 1. Each curve moved `d` to the chosen side of the walking direction.
    std::vector<Geometry> copies;
    std::vector<double> sides; // value2 of each Offset constraint
    for (const Step& st : steps) {
        Geometry g = s.geometry(st.geom);
        g.external = false;
        if (g.type == GeomType::Line) {
            const Vec2 dir = unitOf(st.forward ? g.b - g.a : g.a - g.b);
            const Vec2 shift = Vec2{-dir.y, dir.x} * (side * d);
            g.a = g.a + shift;
            g.b = g.b + shift;
            sides.push_back(st.forward ? side : -side);
        } else if (g.type == GeomType::Arc || g.type == GeomType::Circle) {
            // Left of a counter-clockwise walk is towards the centre.
            const double r = g.radius();
            const double change = (st.forward ? -side : side) * d;
            const double r2 = r + change;
            if (r2 < 1e-6) {
                return {}; // the offset collapses the curve
            }
            if (g.type == GeomType::Circle) {
                g.r = r2;
            } else {
                g.a = g.c + unitOf(g.a - g.c) * r2;
                g.b = g.c + unitOf(g.b - g.c) * r2;
            }
            sides.push_back(change > 0.0 ? 1.0 : -1.0);
        } else {
            return {};
        }
        copies.push_back(g);
    }

    // 2. Re-join corners where the offsets no longer meet.
    const Geometry& lastOrig = s.geometry(steps.back().geom);
    const Geometry& firstOrig = s.geometry(steps.front().geom);
    const bool closed = steps.size() > 1 && length((steps.back().forward ? lastOrig.b : lastOrig.a) -
                                                   (steps.front().forward ? firstOrig.a : firstOrig.b)) < tol;
    const std::size_t joints = closed ? steps.size() : steps.size() - 1;
    auto exitOf = [&](std::size_t i) { return steps[i].forward ? copies[i].b : copies[i].a; };
    auto entryOf = [&](std::size_t i) { return steps[i].forward ? copies[i].a : copies[i].b; };
    std::vector<std::pair<std::size_t, std::size_t>> gaps;
    for (std::size_t i = 0; i < joints && copies.size() > 1; ++i) {
        const std::size_t j = (i + 1) % steps.size();
        const Vec2 e = exitOf(i);
        const Vec2 n = entryOf(j);
        if (length(e - n) < tol) {
            continue; // smooth joint: the offsets still meet
        }
        const Vec2 mid = (e + n) * 0.5;
        const auto points = meet(copies[i], copies[j]);
        if (points.empty()) {
            gaps.emplace_back(i, j);
            continue;
        }
        Vec2 x = points.front();
        for (const Vec2& q : points) {
            if (length(q - mid) < length(x - mid)) {
                x = q;
            }
        }
        setEnd(copies[i], steps[i].forward, true, x);
        setEnd(copies[j], steps[j].forward, false, x);
    }
    for (const Geometry& g : copies) {
        if (g.type == GeomType::Line && length(g.b - g.a) < 1e-6) {
            return {}; // the offset swallowed a line
        }
    }

    // 3. Add the copies, joined, and tie them to the originals.
    std::vector<int> created;
    for (const Geometry& g : copies) {
        created.push_back(s.addGeometry(g));
    }
    for (const auto& [i, j] : gaps) {
        // The offsets do not meet: bridge the gap with a line.
        const int bridge = s.addLine(exitOf(i), entryOf(j), copies[i].construction);
        tryAdd(s, make(ConstraintType::Coincident, {created[i], steps[i].forward ? Role::End : Role::Start},
                       {bridge, Role::Start}));
        tryAdd(s, make(ConstraintType::Coincident, {bridge, Role::End},
                       {created[j], steps[j].forward ? Role::Start : Role::End}));
        created.push_back(bridge);
    }
    for (std::size_t i = 0; i < joints && copies.size() > 1; ++i) {
        const std::size_t j = (i + 1) % steps.size();
        if (std::any_of(gaps.begin(), gaps.end(), [&](const auto& g) { return g.first == i; })) {
            continue;
        }
        tryAdd(s, make(ConstraintType::Coincident, {created[i], steps[i].forward ? Role::End : Role::Start},
                       {created[j], steps[j].forward ? Role::Start : Role::End}));
    }
    int group = 0;
    for (const Constraint& c : s.constraints()) {
        group = std::max(group, c.group);
    }
    ++group;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const GeomType t = copies[i].type;
        if (t == GeomType::Arc || t == GeomType::Circle) {
            tryAdd(s, make(ConstraintType::Concentric, {steps[i].geom, Role::Edge}, {created[i], Role::Edge}));
        }
        Constraint off = make(ConstraintType::Offset, {steps[i].geom, Role::Edge}, {created[i], Role::Edge});
        off.value = d;
        off.value2 = sides[i];
        off.group = group;
        if (addConstraint(s, off) != AddStatus::Added) {
            off.driving = false; // already fixed by the joints: keep it as a reference
            addConstraint(s, off);
        }
    }
    return created;
}

} // namespace fission::sketch
