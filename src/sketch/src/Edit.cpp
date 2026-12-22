#include "fission/sketch/Edit.h"

#include "fission/sketch/Solver.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace fission::sketch {
namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kTol = 1e-7;      // mm: points this close count as the same
constexpr double kParamEps = 1e-9; // cuts this close to an end do not cut

double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

double norm2pi(double a) {
    a = std::fmod(a, kTwoPi);
    return a < 0.0 ? a + kTwoPi : a;
}

double angleOf(Vec2 c, Vec2 p) { return std::atan2(p.y - c.y, p.x - c.x); }

// Arcs: the angle at the centre; elliptical arcs: the eccentric angle.
double arcStart(const Geometry& g) {
    return g.type == GeomType::EllipticalArc ? g.ellipseAngle(g.a) : angleOf(g.c, g.a);
}

double arcSweep(const Geometry& g) {
    const double end = g.type == GeomType::EllipticalArc ? g.ellipseAngle(g.b) : angleOf(g.c, g.b);
    const double s = norm2pi(end - arcStart(g));
    return s <= kParamEps ? kTwoPi : s;
}

// Signed distance-like value of p from a curve's (unbounded) carrier: zero on it.
double implicitValue(const Geometry& g, Vec2 p) {
    switch (g.type) {
    case GeomType::Line: {
        const Vec2 d = g.b - g.a;
        const double len = length(d);
        return len > 0.0 ? cross(d, p - g.a) / len : length(p - g.a);
    }
    case GeomType::Circle:
    case GeomType::Arc:
        return length(p - g.c) - g.radius();
    case GeomType::Ellipse:
    case GeomType::EllipticalArc: {
        const Vec2 m = g.majorEnd() - g.c;
        const double big = length(m);
        if (big <= 0.0) {
            return length(p - g.c);
        }
        const Vec2 e = p - g.c;
        const double x = dot(m, e) / big * (g.r / big);
        const double y = cross(m, e) / big;
        return std::hypot(x, y) - g.r;
    }
    case GeomType::Point:
    case GeomType::Spline:
        break;
    }
    return 1.0;
}

// Where a full ellipse meets another curve's carrier: sign changes of the other's
// implicit value around the ellipse, refined by bisection.
std::vector<Vec2> ellipseIntersections(const Geometry& ellipse, const Geometry& other) {
    constexpr int n = 720;
    std::vector<Vec2> out;
    auto f = [&](double t) { return implicitValue(other, ellipse.ellipsePoint(t)); };
    double t0 = 0.0;
    double f0 = f(t0);
    for (int i = 1; i <= n; ++i) {
        const double t1 = kTwoPi * i / n;
        const double f1 = f(t1);
        if (std::abs(f0) < kTol) {
            out.push_back(ellipse.ellipsePoint(t0));
        } else if ((f0 < 0.0) != (f1 < 0.0) && std::abs(f1) >= kTol) {
            double lo = t0;
            double hi = t1;
            double flo = f0;
            for (int k = 0; k < 80; ++k) {
                const double mid = 0.5 * (lo + hi);
                const double fm = f(mid);
                if ((fm < 0.0) == (flo < 0.0)) {
                    lo = mid;
                    flo = fm;
                } else {
                    hi = mid;
                }
            }
            out.push_back(ellipse.ellipsePoint(0.5 * (lo + hi)));
        }
        t0 = t1;
        f0 = f1;
    }
    return out;
}

Vec2 onCircle(Vec2 c, double r, double angle) { return {c.x + r * std::cos(angle), c.y + r * std::sin(angle)}; }


// Whether p (already on the curve's line or circle) lies within the bounded curve.
bool withinBounds(const Geometry& g, Vec2 p) {
    switch (g.type) {
    case GeomType::Line: {
        const Vec2 d = g.b - g.a;
        const double len = length(d);
        if (len < kTol) {
            return false;
        }
        const double t = dot(p - g.a, d) / (len * len);
        const double slack = kTol / len;
        return t >= -slack && t <= 1.0 + slack;
    }
    case GeomType::Circle:
        return true;
    case GeomType::Arc:
    case GeomType::EllipticalArc: {
        const double r = g.radius();
        const double at = g.type == GeomType::Arc ? angleOf(g.c, p) : g.ellipseAngle(p);
        const double s = norm2pi(at - arcStart(g));
        const double slack = r > 0.0 ? kTol / r : 0.0;
        return s <= arcSweep(g) + slack || s >= kTwoPi - slack;
    }
    case GeomType::Ellipse:
        return true;
    case GeomType::Point:
    case GeomType::Spline: // splines are not cut (yet)
        return false;
    }
    return false;
}

// Unbounded intersections (lines infinite, arcs as full circles).
std::vector<Vec2> rawIntersections(const Geometry& a, const Geometry& b) {
    auto uncut = [](GeomType t) { return t == GeomType::Spline || t == GeomType::Point; };
    if (uncut(a.type) || uncut(b.type)) {
        return {};
    }
    if (a.isEllipse()) {
        return ellipseIntersections(a, b);
    }
    if (b.isEllipse()) {
        return ellipseIntersections(b, a);
    }
    if (a.type == GeomType::Line && b.type == GeomType::Line) {
        const Vec2 d1 = a.b - a.a;
        const Vec2 d2 = b.b - b.a;
        const double den = cross(d1, d2);
        if (std::abs(den) < 1e-12 * length(d1) * length(d2)) {
            return {};
        }
        const double t = cross(b.a - a.a, d2) / den;
        return {a.a + d1 * t};
    }
    if (a.type == GeomType::Line || b.type == GeomType::Line) {
        const Geometry& line = a.type == GeomType::Line ? a : b;
        const Geometry& circ = a.type == GeomType::Line ? b : a;
        const Vec2 d = line.b - line.a;
        const double len = length(d);
        if (len < kTol) {
            return {};
        }
        const Vec2 u = d * (1.0 / len);
        const Vec2 foot = line.a + u * dot(circ.c - line.a, u);
        const double dist = length(circ.c - foot);
        const double r = circ.radius();
        if (dist > r + kTol) {
            return {};
        }
        const double half = std::sqrt(std::max(0.0, r * r - dist * dist));
        if (half < kTol) {
            return {foot};
        }
        return {foot - u * half, foot + u * half};
    }
    const double r1 = a.radius();
    const double r2 = b.radius();
    const Vec2 d = b.c - a.c;
    const double dist = length(d);
    if (dist < kTol || dist > r1 + r2 + kTol || dist < std::abs(r1 - r2) - kTol) {
        return {};
    }
    const double along = (dist * dist + r1 * r1 - r2 * r2) / (2.0 * dist);
    const double h = std::sqrt(std::max(0.0, r1 * r1 - along * along));
    const Vec2 u = d * (1.0 / dist);
    const Vec2 base = a.c + u * along;
    const Vec2 n{-u.y, u.x};
    if (h < kTol) {
        return {base};
    }
    return {base + n * h, base - n * h};
}

// A cut of the trimmed curve: where along it, and by which geometry.
struct Cut {
    double param = 0.0;
    Vec2 at;
    int by = -1;
};

double paramOf(const Geometry& g, Vec2 p) {
    switch (g.type) {
    case GeomType::Line: {
        const Vec2 d = g.b - g.a;
        return dot(p - g.a, d) / dot(d, d);
    }
    case GeomType::Circle:
        return norm2pi(angleOf(g.c, p));
    case GeomType::Arc:
        return norm2pi(angleOf(g.c, p) - arcStart(g));
    case GeomType::Ellipse:
        return g.ellipseAngle(p);
    case GeomType::EllipticalArc:
        return norm2pi(g.ellipseAngle(p) - arcStart(g));
    case GeomType::Point:
    case GeomType::Spline:
        break;
    }
    return 0.0;
}

std::vector<Cut> cutsOf(const Sketch& s, int geom) {
    const Geometry& g = s.geometry(geom);
    std::vector<Cut> cuts;
    for (int h = 0; h < s.geometryCount(); ++h) {
        if (h == geom || s.geometry(h).type == GeomType::Point) {
            continue;
        }
        for (Vec2 p : intersections(g, s.geometry(h))) {
            cuts.push_back({paramOf(g, p), p, h});
        }
    }
    std::sort(cuts.begin(), cuts.end(), [](const Cut& x, const Cut& y) { return x.param < y.param; });
    return cuts;
}

// Removes constraints that refer to `ref`, and (for a line) its length dimensions.
void dropConstraints(Sketch& s, Ref ref, bool lengthDims) {
    std::vector<int> drop;
    const auto& cs = s.constraints();
    for (std::size_t i = 0; i < cs.size(); ++i) {
        const Constraint& c = cs[i];
        const bool refers = c.a == ref || c.b == ref || c.c == ref;
        const bool lengthDim = lengthDims &&
                               (c.type == ConstraintType::Distance || c.type == ConstraintType::DistanceX ||
                                c.type == ConstraintType::DistanceY) &&
                               c.a == Ref{ref.geom, Role::Edge} && !c.b.valid();
        if (refers || lengthDim) {
            drop.push_back(static_cast<int>(i));
        }
    }
    s.removeConstraints(drop);
}

// Removes a line's length dimensions only.
void dropLengthDims(Sketch& s, int geom) {
    std::vector<int> drop;
    const auto& cs = s.constraints();
    for (std::size_t i = 0; i < cs.size(); ++i) {
        const Constraint& c = cs[i];
        if ((c.type == ConstraintType::Distance || c.type == ConstraintType::DistanceX ||
             c.type == ConstraintType::DistanceY) &&
            c.a == Ref{geom, Role::Edge} && !c.b.valid()) {
            drop.push_back(static_cast<int>(i));
        }
    }
    s.removeConstraints(drop);
}

void remap(Sketch& s, Ref from, Ref to) {
    for (Constraint& c : s.constraints()) {
        for (Ref* r : {&c.a, &c.b, &c.c}) {
            if (*r == from) {
                *r = to;
            }
        }
    }
}

// Ties a new end point to the curve that cut it: coincident with one of its points if
// it is there, otherwise on its edge.
void attach(Sketch& s, Ref point, int by, Vec2 at) {
    Constraint c;
    c.a = point;
    for (Role role : Sketch::pointRoles(s.geometry(by).type)) {
        if (length(s.point({by, role}) - at) < 1e-6) {
            c.type = ConstraintType::Coincident;
            c.b = {by, role};
            addConstraint(s, c);
            return;
        }
    }
    c.type = ConstraintType::PointOnObject;
    c.b = {by, Role::Edge};
    addConstraint(s, c);
}

void copyLineDirection(Sketch& s, int from, int to) {
    std::vector<Constraint> copies;
    for (const Constraint& c : s.constraints()) {
        if ((c.type == ConstraintType::Horizontal || c.type == ConstraintType::Vertical) &&
            c.a == Ref{from, Role::Edge} && !c.b.valid()) {
            Constraint k = c;
            k.a = {to, Role::Edge};
            copies.push_back(k);
        }
    }
    for (const Constraint& k : copies) {
        s.addConstraint(k);
    }
}

} // namespace

std::vector<Vec2> intersections(const Geometry& a, const Geometry& b) {
    if (a.type == GeomType::Point || b.type == GeomType::Point) {
        return {};
    }
    std::vector<Vec2> out;
    for (Vec2 p : rawIntersections(a, b)) {
        if (!withinBounds(a, p) || !withinBounds(b, p)) {
            continue;
        }
        const bool duplicate =
            std::any_of(out.begin(), out.end(), [&](Vec2 q) { return length(q - p) < kTol; });
        if (!duplicate) {
            out.push_back(p);
        }
    }
    return out;
}

bool trim(Sketch& s, int geom, Vec2 pick) {
    if (geom <= 0 || geom >= s.geometryCount()) {
        return false;
    }
    const Geometry g = s.geometry(geom);
    if (g.external || g.type == GeomType::Point) {
        return false;
    }
    std::vector<Cut> cuts = cutsOf(s, geom);

    if (g.type == GeomType::Circle || g.type == GeomType::Ellipse) {
        if (cuts.size() < 2) {
            s.removeGeometries({geom});
            return true;
        }
        const double p = paramOf(g, pick);
        // The removed piece runs counter-clockwise from `lo` to `hi`; the arc keeps the rest.
        const Cut* lo = &cuts.back();
        const Cut* hi = &cuts.front();
        for (std::size_t i = 0; i < cuts.size(); ++i) {
            if (cuts[i].param > p) {
                hi = &cuts[i];
                lo = i == 0 ? &cuts.back() : &cuts[i - 1];
                break;
            }
        }
        const Cut keepFrom = *hi;
        const Cut keepTo = *lo;
        Geometry& arc = s.geometry(geom);
        if (g.type == GeomType::Circle) {
            arc.type = GeomType::Arc;
            arc.a = onCircle(g.c, g.r, keepFrom.param);
            arc.b = onCircle(g.c, g.r, keepTo.param);
        } else {
            // The ellipse's Start (its major axis end) is gone: drop what held it.
            dropConstraints(s, {geom, Role::Start}, false);
            arc.type = GeomType::EllipticalArc;
            arc.major = g.a;
            arc.a = g.ellipsePoint(keepFrom.param);
            arc.b = g.ellipsePoint(keepTo.param);
        }
        solve(s);
        attach(s, {geom, Role::Start}, keepFrom.by, keepFrom.at);
        attach(s, {geom, Role::End}, keepTo.by, keepTo.at);
        return true;
    }

    if (g.type != GeomType::Line && g.type != GeomType::Arc && g.type != GeomType::EllipticalArc) {
        return false; // splines are not cut (yet)
    }
    // Lines and arcs: a parameter running from the start (0) to the end (1 or the sweep).
    const double endParam = g.type == GeomType::Line ? 1.0 : arcSweep(g);
    std::erase_if(cuts, [&](const Cut& c) { return c.param <= kParamEps || c.param >= endParam - kParamEps; });
    const double p = std::clamp(paramOf(g, pick), 0.0, endParam);
    std::optional<Cut> lo;
    std::optional<Cut> hi;
    for (const Cut& c : cuts) {
        if (c.param < p) {
            lo = c;
        } else if (!hi) {
            hi = c;
        }
    }
    const bool line = g.type == GeomType::Line;
    if (!lo && !hi) {
        s.removeGeometries({geom});
        return true;
    }
    if (!lo) { // remove the start piece
        dropConstraints(s, {geom, Role::Start}, line);
        s.geometry(geom).a = hi->at;
        solve(s);
        attach(s, {geom, Role::Start}, hi->by, hi->at);
        return true;
    }
    if (!hi) { // remove the end piece
        dropConstraints(s, {geom, Role::End}, line);
        s.geometry(geom).b = lo->at;
        solve(s);
        attach(s, {geom, Role::End}, lo->by, lo->at);
        return true;
    }
    // Remove the middle: the geometry keeps start..lo, a new one takes hi..end.
    if (line) {
        dropLengthDims(s, geom); // the length no longer means anything
    }
    Geometry tail = g;
    tail.a = hi->at;
    const int added = s.addGeometry(tail);
    remap(s, {geom, Role::End}, {added, Role::End});
    s.geometry(geom).b = lo->at;
    if (line) {
        copyLineDirection(s, geom, added);
        Constraint k;
        k.type = ConstraintType::Collinear;
        k.a = {geom, Role::Edge};
        k.b = {added, Role::Edge};
        solve(s);
        addConstraint(s, k);
    } else {
        solve(s);
        Constraint k;
        k.type = ConstraintType::Concentric;
        k.a = {geom, Role::Edge};
        k.b = {added, Role::Edge};
        addConstraint(s, k);
        if (g.type == GeomType::Arc) {
            k.type = ConstraintType::Equal;
            addConstraint(s, k);
        }
    }
    attach(s, {geom, Role::End}, lo->by, lo->at);
    attach(s, {added, Role::Start}, hi->by, hi->at);
    return true;
}

bool extend(Sketch& s, int geom, Vec2 pick) {
    if (geom <= 0 || geom >= s.geometryCount()) {
        return false;
    }
    const Geometry g = s.geometry(geom);
    if (g.external || (g.type != GeomType::Line && g.type != GeomType::Arc && g.type != GeomType::EllipticalArc)) {
        return false;
    }
    const bool atEnd = length(pick - g.b) < length(pick - g.a);
    const Role role = atEnd ? Role::End : Role::Start;
    std::optional<Vec2> best;
    int bestBy = -1;
    double bestDist = 1e300;

    if (g.type == GeomType::Line) {
        const Vec2 from = atEnd ? g.b : g.a;
        const Vec2 other = atEnd ? g.a : g.b;
        const double len = length(from - other);
        if (len < kTol) {
            return false;
        }
        const Vec2 dir = (from - other) * (1.0 / len);
        Geometry ray;
        ray.type = GeomType::Line;
        ray.a = from;
        ray.b = from + dir * 1e7;
        for (int h = 0; h < s.geometryCount(); ++h) {
            if (h == geom) {
                continue;
            }
            for (Vec2 p : intersections(ray, s.geometry(h))) {
                const double d = dot(p - from, dir);
                if (d > kTol && d < bestDist) {
                    bestDist = d;
                    best = p;
                    bestBy = h;
                }
            }
        }
    } else {
        // The whole circle or ellipse the arc is part of.
        Geometry circle;
        circle.type = g.type == GeomType::Arc ? GeomType::Circle : GeomType::Ellipse;
        circle.c = g.c;
        circle.r = g.radius();
        circle.a = g.major;
        const bool elliptical = g.type == GeomType::EllipticalArc;
        auto angle = [&](Vec2 p) { return elliptical ? g.ellipseAngle(p) : angleOf(g.c, p); };
        const double gap = kTwoPi - arcSweep(g); // the missing part of the circle
        const double a0 = arcStart(g);
        const double a1 = angle(g.b);
        for (int h = 0; h < s.geometryCount(); ++h) {
            if (h == geom) {
                continue;
            }
            for (Vec2 p : intersections(circle, s.geometry(h))) {
                const double t = angle(p);
                const double d = atEnd ? norm2pi(t - a1) : norm2pi(a0 - t);
                if (d > kParamEps && d < gap - kParamEps && d < bestDist) {
                    bestDist = d;
                    best = p;
                    bestBy = h;
                }
            }
        }
    }
    if (!best) {
        return false;
    }
    dropConstraints(s, {geom, role}, g.type == GeomType::Line);
    s.setPoint({geom, role}, *best);
    solve(s);
    attach(s, {geom, role}, bestBy, *best);
    return true;
}

} // namespace fission::sketch
