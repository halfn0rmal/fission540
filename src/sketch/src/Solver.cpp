#include "fission/sketch/Solver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <stdexcept>

namespace fission::sketch {
namespace {

// ---------------------------------------------------------------------------
// Forward-mode automatic differentiation over the parameters of at most three
// geometries (up to nine parameters each), which is all one constraint can touch.

constexpr int kMaxParams = 9;
constexpr int kMaxLocal = 3 * kMaxParams;

struct Dual {
    double v = 0.0;
    std::array<double, kMaxLocal> d{};

    Dual() = default;
    Dual(double x) : v(x) {} // NOLINT(google-explicit-constructor): mixes with doubles
};

Dual operator+(const Dual& a, const Dual& b) {
    Dual r(a.v + b.v);
    for (int i = 0; i < kMaxLocal; ++i) {
        r.d[i] = a.d[i] + b.d[i];
    }
    return r;
}
Dual operator-(const Dual& a, const Dual& b) {
    Dual r(a.v - b.v);
    for (int i = 0; i < kMaxLocal; ++i) {
        r.d[i] = a.d[i] - b.d[i];
    }
    return r;
}
Dual operator*(const Dual& a, const Dual& b) {
    Dual r(a.v * b.v);
    for (int i = 0; i < kMaxLocal; ++i) {
        r.d[i] = a.d[i] * b.v + a.v * b.d[i];
    }
    return r;
}
Dual operator/(const Dual& a, const Dual& b) {
    Dual r(a.v / b.v);
    const double inv2 = 1.0 / (b.v * b.v);
    for (int i = 0; i < kMaxLocal; ++i) {
        r.d[i] = (a.d[i] * b.v - a.v * b.d[i]) * inv2;
    }
    return r;
}
Dual sqrt(const Dual& a) {
    Dual r(std::sqrt(a.v));
    if (r.v > 1e-300) {
        const double k = 0.5 / r.v;
        for (int i = 0; i < kMaxLocal; ++i) {
            r.d[i] = a.d[i] * k;
        }
    }
    return r;
}
Dual atan2(const Dual& y, const Dual& x) {
    Dual r(std::atan2(y.v, x.v));
    const double den = x.v * x.v + y.v * y.v;
    if (den > 1e-300) {
        for (int i = 0; i < kMaxLocal; ++i) {
            r.d[i] = (x.v * y.d[i] - y.v * x.d[i]) / den;
        }
    }
    return r;
}

double value(double x) { return x; }
double value(const Dual& x) { return x.v; }
using std::atan2;
using std::sqrt;

template <class T> struct P {
    T x{};
    T y{};
};
template <class T> P<T> operator+(const P<T>& a, const P<T>& b) { return {a.x + b.x, a.y + b.y}; }
template <class T> P<T> operator-(const P<T>& a, const P<T>& b) { return {a.x - b.x, a.y - b.y}; }
template <class T> T dot(const P<T>& a, const P<T>& b) { return a.x * b.x + a.y * b.y; }
template <class T> T cross(const P<T>& a, const P<T>& b) { return a.x * b.y - a.y * b.x; }
// Length with a tiny floor, so degenerate geometry does not divide by zero.
template <class T> T len(const P<T>& a) { return sqrt(dot(a, a) + T(1e-24)); }

// A geometry with its parameters as T.
template <class T> struct Local {
    GeomType type = GeomType::Point;
    P<T> a{};
    P<T> b{};
    P<T> c{};
    T r{};
    P<T> m{}; // ellipses: the end of the major axis
};

template <class T> P<T> pointOf(const Local<T>& g, Role role) {
    switch (g.type) {
    case GeomType::Point:
        return g.a;
    case GeomType::Line:
        return role == Role::End ? g.b : g.a;
    case GeomType::Circle:
        return g.c;
    case GeomType::Arc:
        return role == Role::Start ? g.a : (role == Role::End ? g.b : g.c);
    case GeomType::Spline:
        return role == Role::End ? g.b : g.a;
    case GeomType::Ellipse:
        return role == Role::Start ? g.a : g.c;
    case GeomType::EllipticalArc:
        return role == Role::Start ? g.a : (role == Role::End ? g.b : g.c);
    }
    return g.a;
}

int parameterCount(GeomType type) {
    switch (type) {
    case GeomType::Point:
        return 2;
    case GeomType::Line:
        return 4;
    case GeomType::Circle:
        return 3;
    case GeomType::Arc:
        return 6;
    case GeomType::Spline:
        return 4; // its ends; the fit points are not solved for
    case GeomType::Ellipse:
        return 5;
    case GeomType::EllipticalArc:
        return 9;
    }
    return 0;
}

// Pointers to a geometry's parameters, in a fixed order per type.
std::array<double*, kMaxParams> parameterPointers(Geometry& g) {
    switch (g.type) {
    case GeomType::Point:
        return {&g.a.x, &g.a.y};
    case GeomType::Line:
        return {&g.a.x, &g.a.y, &g.b.x, &g.b.y};
    case GeomType::Circle:
        return {&g.c.x, &g.c.y, &g.r};
    case GeomType::Arc:
        return {&g.c.x, &g.c.y, &g.a.x, &g.a.y, &g.b.x, &g.b.y};
    case GeomType::Spline:
        return {&g.a.x, &g.a.y, &g.b.x, &g.b.y};
    case GeomType::Ellipse:
        return {&g.c.x, &g.c.y, &g.a.x, &g.a.y, &g.r};
    case GeomType::EllipticalArc:
        return {&g.c.x, &g.c.y, &g.major.x, &g.major.y, &g.r, &g.a.x, &g.a.y, &g.b.x, &g.b.y};
    }
    return {};
}

template <class T> Local<T> fromParams(GeomType type, const T* p) {
    Local<T> g;
    g.type = type;
    switch (type) {
    case GeomType::Point:
        g.a = {p[0], p[1]};
        break;
    case GeomType::Line:
    case GeomType::Spline:
        g.a = {p[0], p[1]};
        g.b = {p[2], p[3]};
        break;
    case GeomType::Circle:
        g.c = {p[0], p[1]};
        g.r = p[2];
        break;
    case GeomType::Arc:
        g.c = {p[0], p[1]};
        g.a = {p[2], p[3]};
        g.b = {p[4], p[5]};
        g.r = len(g.a - g.c);
        break;
    case GeomType::Ellipse:
        g.c = {p[0], p[1]};
        g.a = {p[2], p[3]};
        g.m = g.a;
        g.r = p[4];
        break;
    case GeomType::EllipticalArc:
        g.c = {p[0], p[1]};
        g.m = {p[2], p[3]};
        g.r = p[4];
        g.a = {p[5], p[6]};
        g.b = {p[7], p[8]};
        break;
    }
    return g;
}

double wrapAngle(double a) {
    constexpr double twoPi = 2.0 * std::numbers::pi;
    return a - twoPi * std::round(a / twoPi);
}

bool isCurve(GeomType t) { return t == GeomType::Circle || t == GeomType::Arc; }
bool isEllipseType(GeomType t) { return t == GeomType::Ellipse || t == GeomType::EllipticalArc; }

// How far p is off an ellipse, measured in its axes squashed along the major axis onto a
// circle of the minor radius.
template <class T> T ellipseResidual(const Local<T>& e, const P<T>& p) {
    const P<T> major = e.m - e.c;
    const T big = len(major);
    const P<T> d = p - e.c;
    const T x = dot(major, d) / big * (e.r / big);
    const T y = cross(major, d) / big;
    return sqrt(x * x + y * y + T(1e-24)) - e.r;
}

// Residuals of one constraint. Returns how many (1 or 2). A, B, C may be null when the
// constraint has no such reference.
template <class T>
int residuals(const Constraint& k, const Local<T>* A, const Local<T>* B, const Local<T>* C,
              std::array<T, 2>& out) {
    using CT = ConstraintType;
    switch (k.type) {
    case CT::Coincident:
    case CT::Concentric: {
        const P<T> p = pointOf(*A, k.type == CT::Concentric ? Role::Center : k.a.role);
        const P<T> q = pointOf(*B, k.type == CT::Concentric ? Role::Center : k.b.role);
        out[0] = p.x - q.x;
        out[1] = p.y - q.y;
        return 2;
    }
    case CT::PointOnObject: {
        const P<T> p = pointOf(*A, k.a.role);
        if (B->type == GeomType::Line) {
            const P<T> d = B->b - B->a;
            out[0] = cross(d, p - B->a) / len(d);
        } else if (isEllipseType(B->type)) {
            out[0] = ellipseResidual(*B, p);
        } else {
            out[0] = len(p - B->c) - B->r;
        }
        return 1;
    }
    case CT::Horizontal:
    case CT::Vertical: {
        P<T> p;
        P<T> q;
        if (k.a.role == Role::Edge) {
            p = A->a;
            q = A->b;
        } else {
            p = pointOf(*A, k.a.role);
            q = pointOf(*B, k.b.role);
        }
        out[0] = k.type == CT::Horizontal ? p.y - q.y : p.x - q.x;
        return 1;
    }
    case CT::Parallel:
    case CT::Perpendicular: {
        const P<T> d1 = A->b - A->a;
        const P<T> d2 = B->b - B->a;
        const T n = len(d1) * len(d2);
        out[0] = (k.type == CT::Parallel ? cross(d1, d2) : dot(d1, d2)) / n;
        return 1;
    }
    case CT::Tangent: {
        if (k.a.role != Role::Edge || k.b.role != Role::Edge) {
            // Tangent at an arc's end (the end sits on the line through a coincidence):
            // the radius to that end is perpendicular to the line. Unlike the distance
            // form, this stays well-conditioned where the two touch.
            const bool arcFirst = k.a.role != Role::Edge;
            const Local<T>* arc = arcFirst ? A : B;
            const Local<T>* line = arcFirst ? B : A;
            const P<T> p = pointOf(*arc, arcFirst ? k.a.role : k.b.role);
            const P<T> d = line->b - line->a;
            out[0] = dot(p - arc->c, d) / len(d);
            return 1;
        }
        const Local<T>* line = A->type == GeomType::Line ? A : (B->type == GeomType::Line ? B : nullptr);
        if (line != nullptr) {
            const Local<T>* circ = line == A ? B : A;
            const P<T> d = line->b - line->a;
            out[0] = cross(d, circ->c - line->a) / len(d) - T(k.value2) * circ->r;
            return 1;
        }
        const T dist = len(A->c - B->c);
        out[0] = k.value2 == 0.0 ? dist - (A->r + B->r) : dist - T(k.value2) * (A->r - B->r);
        return 1;
    }
    case CT::Equal:
        if (A->type == GeomType::Line) {
            out[0] = len(A->b - A->a) - len(B->b - B->a);
        } else {
            out[0] = A->r - B->r;
        }
        return 1;
    case CT::Midpoint: {
        const P<T> p = pointOf(*A, k.a.role);
        out[0] = p.x - (B->a.x + B->b.x) * T(0.5);
        out[1] = p.y - (B->a.y + B->b.y) * T(0.5);
        return 2;
    }
    case CT::Collinear: {
        const P<T> d = A->b - A->a;
        const T n = len(d);
        out[0] = cross(d, B->a - A->a) / n;
        out[1] = cross(d, B->b - A->a) / n;
        return 2;
    }
    case CT::Symmetric: {
        const P<T> p = pointOf(*A, k.a.role);
        const P<T> q = pointOf(*B, k.b.role);
        const P<T> d = C->b - C->a;
        const T n = len(d);
        const P<T> m{(p.x + q.x) * T(0.5), (p.y + q.y) * T(0.5)};
        out[0] = cross(d, m - C->a) / n;
        out[1] = dot(d, q - p) / n;
        return 2;
    }
    case CT::Fix: {
        const P<T> p = pointOf(*A, k.a.role);
        out[0] = p.x - T(k.value);
        out[1] = p.y - T(k.value2);
        return 2;
    }
    case CT::Pattern: {
        const P<T> p = pointOf(*A, k.a.role);
        const P<T> q = pointOf(*B, k.b.role);
        if (C == nullptr) {
            out[0] = q.x - p.x - T(k.value);
            out[1] = q.y - p.y - T(k.value2);
            return 2;
        }
        const P<T> c = pointOf(*C, k.c.role);
        const double cs = std::cos(k.value);
        const double sn = std::sin(k.value);
        const P<T> d = p - c;
        out[0] = q.x - c.x - (T(cs) * d.x - T(sn) * d.y);
        out[1] = q.y - c.y - (T(sn) * d.x + T(cs) * d.y);
        return 2;
    }
    case CT::Distance: {
        if (k.a.role == Role::Edge && B == nullptr) {
            out[0] = len(A->b - A->a) - T(k.value);
            return 1;
        }
        if (k.a.role == Role::Edge && k.b.role == Role::Edge) {
            // Two parallel lines: distance from B's start to line A.
            const P<T> d = A->b - A->a;
            out[0] = T(k.value2) * cross(d, B->a - A->a) / len(d) - T(k.value);
            return 1;
        }
        const P<T> p = pointOf(*A, k.a.role);
        if (k.b.role == Role::Edge) {
            const P<T> d = B->b - B->a;
            out[0] = T(k.value2) * cross(d, p - B->a) / len(d) - T(k.value);
            return 1;
        }
        out[0] = len(pointOf(*B, k.b.role) - p) - T(k.value);
        return 1;
    }
    case CT::DistanceX:
    case CT::DistanceY: {
        P<T> p;
        P<T> q;
        if (k.a.role == Role::Edge) {
            p = A->a;
            q = A->b;
        } else {
            p = pointOf(*A, k.a.role);
            q = pointOf(*B, k.b.role);
        }
        out[0] = (k.type == CT::DistanceX ? q.x - p.x : q.y - p.y) - T(k.value);
        return 1;
    }
    case CT::Radius:
        out[0] = A->r - T(k.value);
        return 1;
    case CT::Offset: {
        if (A->type == GeomType::Line) {
            // Both ends of B at the offset from line A (so B is parallel to it).
            const P<T> d = A->b - A->a;
            out[0] = T(k.value2) * cross(d, B->a - A->a) / len(d) - T(k.value);
            out[1] = T(k.value2) * cross(d, B->b - A->a) / len(d) - T(k.value);
            return 2;
        }
        // Circles and arcs: the radius changes by the offset (a Concentric holds the centre).
        out[0] = T(k.value2) * (B->r - A->r) - T(k.value);
        out[1] = T(0.0);
        return 2;
    }
    case CT::Diameter:
        out[0] = A->r * T(2.0) - T(k.value);
        return 1;
    case CT::Angle: {
        const P<T> d1 = A->b - A->a;
        const P<T> d2 = B->b - B->a;
        const T raw = atan2(cross(d1, d2), dot(d1, d2)) - T(k.value);
        // Shift into (-pi, pi]; a constant does not change the derivative.
        out[0] = raw + T(wrapAngle(value(raw)) - value(raw));
        return 1;
    }
    }
    return 0;
}

// The arc invariant |a - c| == |b - c|.
template <class T> T arcResidual(const Local<T>& g) { return len(g.a - g.c) - len(g.b - g.c); }

// ---------------------------------------------------------------------------
// Dense linear algebra; sketches are small enough.

struct Matrix {
    int rows = 0;
    int cols = 0;
    std::vector<double> v;

    Matrix(int r, int c) : rows(r), cols(c), v(static_cast<std::size_t>(r) * static_cast<std::size_t>(c), 0.0) {}
    double& operator()(int r, int c) { return v[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)]; }
    double operator()(int r, int c) const { return v[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)]; }
};

// Solves A x = b for symmetric positive definite A, in place. False if not SPD.
bool choleskySolve(Matrix a, std::vector<double>& b) {
    const int n = a.rows;
    for (int j = 0; j < n; ++j) {
        double s = a(j, j);
        for (int k = 0; k < j; ++k) {
            s -= a(j, k) * a(j, k);
        }
        if (s <= 0.0 || !std::isfinite(s)) {
            return false;
        }
        a(j, j) = std::sqrt(s);
        for (int i = j + 1; i < n; ++i) {
            double t = a(i, j);
            for (int k = 0; k < j; ++k) {
                t -= a(i, k) * a(j, k);
            }
            a(i, j) = t / a(j, j);
        }
    }
    for (int i = 0; i < n; ++i) {
        double t = b[static_cast<std::size_t>(i)];
        for (int k = 0; k < i; ++k) {
            t -= a(i, k) * b[static_cast<std::size_t>(k)];
        }
        b[static_cast<std::size_t>(i)] = t / a(i, i);
    }
    for (int i = n - 1; i >= 0; --i) {
        double t = b[static_cast<std::size_t>(i)];
        for (int k = i + 1; k < n; ++k) {
            t -= a(k, i) * b[static_cast<std::size_t>(k)];
        }
        b[static_cast<std::size_t>(i)] = t / a(i, i);
    }
    return true;
}

struct Echelon {
    int rank = 0;
    std::vector<int> pivotRowOfCol; // -1 for free columns
    Matrix reduced{0, 0};
};

// Reduced row echelon form with partial pivoting.
Echelon reduce(Matrix m, double tolerance) {
    Echelon e;
    e.pivotRowOfCol.assign(static_cast<std::size_t>(m.cols), -1);
    int row = 0;
    for (int col = 0; col < m.cols && row < m.rows; ++col) {
        int best = row;
        for (int r = row + 1; r < m.rows; ++r) {
            if (std::abs(m(r, col)) > std::abs(m(best, col))) {
                best = r;
            }
        }
        if (std::abs(m(best, col)) <= tolerance) {
            continue;
        }
        if (best != row) {
            for (int c = 0; c < m.cols; ++c) {
                std::swap(m(row, c), m(best, c));
            }
        }
        const double inv = 1.0 / m(row, col);
        for (int c = 0; c < m.cols; ++c) {
            m(row, c) *= inv;
        }
        for (int r = 0; r < m.rows; ++r) {
            if (r == row || m(r, col) == 0.0) {
                continue;
            }
            const double f = m(r, col);
            for (int c = 0; c < m.cols; ++c) {
                m(r, c) -= f * m(row, c);
            }
        }
        e.pivotRowOfCol[static_cast<std::size_t>(col)] = row;
        ++row;
    }
    e.rank = row;
    e.reduced = std::move(m);
    return e;
}

// ---------------------------------------------------------------------------
// The equation system for one sketch.

class System {
public:
    // Builds equations for the sketch's driving constraints plus `extra`; `skip` leaves one
    // constraint of the sketch out (for rank comparisons).
    System(Sketch& sketch, const std::vector<Constraint>& extra, int skip = -1) : m_sketch(sketch) {
        auto& geoms = sketch.geometries();
        m_offset.assign(geoms.size(), -1);
        for (std::size_t i = 0; i < geoms.size(); ++i) {
            if (geoms[i].external) {
                continue;
            }
            m_offset[i] = static_cast<int>(m_params.size());
            const auto ptrs = parameterPointers(geoms[i]);
            for (int k = 0; k < parameterCount(geoms[i].type); ++k) {
                m_params.push_back(ptrs[static_cast<std::size_t>(k)]);
            }
        }
        const auto& cs = sketch.constraints();
        for (std::size_t i = 0; i < cs.size(); ++i) {
            if (cs[i].driving && static_cast<int>(i) != skip) {
                m_equations.push_back(&cs[i]);
            }
        }
        m_extra = extra; // owned: callers may pass a temporary
        for (const Constraint& c : m_extra) {
            m_equations.push_back(&c);
        }
        for (std::size_t i = 0; i < geoms.size(); ++i) {
            if (geoms[i].type == GeomType::Arc && !geoms[i].external) {
                m_arcs.push_back(static_cast<int>(i));
            }
            if (geoms[i].type == GeomType::EllipticalArc && !geoms[i].external) {
                m_ellipticalArcs.push_back(static_cast<int>(i));
            }
        }
        m_rows = static_cast<int>(m_arcs.size() + 2 * m_ellipticalArcs.size());
        for (const Constraint* c : m_equations) {
            m_rows += rowCount(*c);
        }
    }

    [[nodiscard]] int rows() const { return m_rows; }
    [[nodiscard]] int cols() const { return static_cast<int>(m_params.size()); }

    std::vector<double> values() const {
        std::vector<double> x;
        x.reserve(m_params.size());
        for (const double* p : m_params) {
            x.push_back(*p);
        }
        return x;
    }
    void setValues(const std::vector<double>& x) {
        for (std::size_t i = 0; i < m_params.size(); ++i) {
            *m_params[i] = x[i];
        }
        // A closed spline's end is its start.
        for (Geometry& g : m_sketch.geometries()) {
            if (g.type == GeomType::Spline && g.closed) {
                g.b = g.a;
            }
        }
    }

    // Residuals, and the Jacobian if `jacobian` is given. Returns the residual vector.
    std::vector<double> evaluate(Matrix* jacobian) const {
        std::vector<double> f(static_cast<std::size_t>(m_rows), 0.0);
        if (jacobian != nullptr) {
            std::fill(jacobian->v.begin(), jacobian->v.end(), 0.0);
        }
        int row = 0;
        for (int arc : m_arcs) {
            Slots s;
            const int slot = s.add(*this, arc);
            const Dual r = arcResidual(s.locals[static_cast<std::size_t>(slot)]);
            store(row++, r, s, f, jacobian);
        }
        for (int arc : m_ellipticalArcs) {
            Slots s;
            const auto& g = s.locals[static_cast<std::size_t>(s.add(*this, arc))];
            store(row++, ellipseResidual(g, g.a), s, f, jacobian);
            store(row++, ellipseResidual(g, g.b), s, f, jacobian);
        }
        for (const Constraint* c : m_equations) {
            Slots s;
            const int ia = c->a.valid() ? s.add(*this, c->a.geom) : -1;
            const int ib = c->b.valid() ? s.add(*this, c->b.geom) : -1;
            const int ic = c->c.valid() ? s.add(*this, c->c.geom) : -1;
            std::array<Dual, 2> out{};
            const int n = residuals<Dual>(*c, s.at(ia), s.at(ib), s.at(ic), out);
            for (int k = 0; k < n; ++k) {
                store(row++, out[static_cast<std::size_t>(k)], s, f, jacobian);
            }
        }
        return f;
    }

    // Which rows belong to the last `count` equations (the extras, or a new constraint).
    [[nodiscard]] int rowsOfLast(std::size_t count) const {
        int n = 0;
        for (std::size_t i = m_equations.size() - count; i < m_equations.size(); ++i) {
            n += rowCount(*m_equations[i]);
        }
        return n;
    }

    [[nodiscard]] int offset(int geom) const { return m_offset[static_cast<std::size_t>(geom)]; }

private:
    // The distinct geometries one equation touches, with their parameters seeded as duals.
    struct Slots {
        std::array<int, 3> geom{-1, -1, -1};
        std::array<Local<Dual>, 3> locals{};
        std::array<int, kMaxLocal> global{};
        int used = 0;
        int nextLocal = 0;

        int add(const System& sys, int g) {
            for (int i = 0; i < used; ++i) {
                if (geom[static_cast<std::size_t>(i)] == g) {
                    return i;
                }
            }
            Geometry& geo = sys.m_sketch.geometry(g);
            const auto ptrs = parameterPointers(geo);
            const int count = parameterCount(geo.type);
            const int off = sys.m_offset[static_cast<std::size_t>(g)];
            std::array<Dual, kMaxParams> p{};
            for (int k = 0; k < count; ++k) {
                p[static_cast<std::size_t>(k)] = Dual(*ptrs[static_cast<std::size_t>(k)]);
                if (off >= 0) {
                    p[static_cast<std::size_t>(k)].d[static_cast<std::size_t>(nextLocal)] = 1.0;
                    global[static_cast<std::size_t>(nextLocal)] = off + k;
                } else {
                    global[static_cast<std::size_t>(nextLocal)] = -1;
                }
                ++nextLocal;
            }
            locals[static_cast<std::size_t>(used)] = fromParams<Dual>(geo.type, p.data());
            geom[static_cast<std::size_t>(used)] = g;
            return used++;
        }
        [[nodiscard]] const Local<Dual>* at(int slot) const {
            return slot < 0 ? nullptr : &locals[static_cast<std::size_t>(slot)];
        }
    };

    static void store(int row, const Dual& r, const Slots& s, std::vector<double>& f, Matrix* j) {
        f[static_cast<std::size_t>(row)] = r.v;
        if (j == nullptr) {
            return;
        }
        for (int l = 0; l < s.nextLocal; ++l) {
            const int g = s.global[static_cast<std::size_t>(l)];
            if (g >= 0) {
                (*j)(row, g) += r.d[static_cast<std::size_t>(l)];
            }
        }
    }

    static int rowCount(const Constraint& c) {
        switch (c.type) {
        case ConstraintType::Coincident:
        case ConstraintType::Concentric:
        case ConstraintType::Midpoint:
        case ConstraintType::Collinear:
        case ConstraintType::Symmetric:
        case ConstraintType::Fix:
        case ConstraintType::Pattern:
        case ConstraintType::Offset:
            return 2;
        default:
            return 1;
        }
    }

    Sketch& m_sketch;
    std::vector<double*> m_params;
    std::vector<int> m_offset;
    std::vector<const Constraint*> m_equations;
    std::vector<Constraint> m_extra;
    std::vector<int> m_arcs;
    std::vector<int> m_ellipticalArcs;
    int m_rows = 0;
};

double maxAbs(const std::vector<double>& v) {
    double m = 0.0;
    for (double x : v) {
        m = std::max(m, std::abs(x));
    }
    return m;
}

double sumSquares(const std::vector<double>& v) {
    double s = 0.0;
    for (double x : v) {
        s += x * x;
    }
    return s;
}

// Levenberg-Marquardt with minimum-norm steps: dx = -J^T (J J^T + lambda I)^-1 F.
SolveResult runSolver(System& sys, const SolveOptions& options) {
    SolveResult result;
    const int m = sys.rows();
    const int n = sys.cols();
    if (m == 0) {
        result.converged = true;
        return result;
    }
    Matrix j(m, n);
    std::vector<double> x = sys.values();
    std::vector<double> f = sys.evaluate(&j);
    double err = sumSquares(f);
    double lambda = 1e-10;

    for (int it = 0; it < options.maxIterations; ++it) {
        result.iterations = it;
        if (maxAbs(f) < options.tolerance) {
            result.converged = true;
            break;
        }
        if (n == 0) {
            break;
        }
        // J J^T
        Matrix a(m, m);
        for (int r = 0; r < m; ++r) {
            for (int c = r; c < m; ++c) {
                double s = 0.0;
                for (int k = 0; k < n; ++k) {
                    s += j(r, k) * j(c, k);
                }
                a(r, c) = s;
                a(c, r) = s;
            }
        }
        bool accepted = false;
        while (lambda < 1e10) {
            Matrix damped = a;
            for (int r = 0; r < m; ++r) {
                damped(r, r) += lambda;
            }
            std::vector<double> y = f;
            if (!choleskySolve(damped, y)) {
                lambda = std::max(lambda * 10.0, 1e-12);
                continue;
            }
            std::vector<double> trial = x;
            for (int k = 0; k < n; ++k) {
                double s = 0.0;
                for (int r = 0; r < m; ++r) {
                    s += j(r, k) * y[static_cast<std::size_t>(r)];
                }
                trial[static_cast<std::size_t>(k)] -= s;
            }
            sys.setValues(trial);
            std::vector<double> ft = sys.evaluate(nullptr);
            const double errTrial = sumSquares(ft);
            if (std::isfinite(errTrial) && errTrial < err) {
                x = std::move(trial);
                f = sys.evaluate(&j);
                err = errTrial;
                lambda = std::max(lambda * 0.1, 1e-12);
                accepted = true;
                break;
            }
            sys.setValues(x);
            lambda *= 10.0;
        }
        if (!accepted) {
            break;
        }
    }
    sys.setValues(x);
    result.residual = maxAbs(f);
    result.converged = result.residual < options.tolerance;
    return result;
}

int rankOf(System& sys) {
    if (sys.rows() == 0 || sys.cols() == 0) {
        return 0;
    }
    Matrix j(sys.rows(), sys.cols());
    sys.evaluate(&j);
    return reduce(std::move(j), 1e-8).rank;
}

// Geometry tells which side of a line or circle the constraint should keep.
void fillSides(const Sketch& sketch, Constraint& c) {
    auto sign = [](double v) { return v < 0.0 ? -1.0 : 1.0; };
    auto lineSide = [&](const Geometry& line, Vec2 p) {
        const Vec2 d = line.b - line.a;
        const Vec2 q = p - line.a;
        return sign(d.x * q.y - d.y * q.x);
    };
    if (c.type == ConstraintType::Tangent && c.a.role == Role::Edge && c.b.role == Role::Edge) {
        const Geometry& ga = sketch.geometry(c.a.geom);
        const Geometry& gb = sketch.geometry(c.b.geom);
        if (ga.type == GeomType::Line || gb.type == GeomType::Line) {
            const Geometry& line = ga.type == GeomType::Line ? ga : gb;
            const Geometry& circ = ga.type == GeomType::Line ? gb : ga;
            c.value2 = lineSide(line, circ.c);
        } else {
            const double dist = length(ga.c - gb.c);
            const double ext = std::abs(dist - (ga.radius() + gb.radius()));
            const double in = std::abs(dist - std::abs(ga.radius() - gb.radius()));
            c.value2 = ext <= in ? 0.0 : sign(ga.radius() - gb.radius());
        }
    } else if (c.type == ConstraintType::Distance && c.b.valid() && c.b.role == Role::Edge) {
        if (c.a.role == Role::Edge) {
            c.value2 = lineSide(sketch.geometry(c.a.geom), sketch.geometry(c.b.geom).a);
        } else {
            c.value2 = lineSide(sketch.geometry(c.b.geom), sketch.point(c.a));
        }
    }
}

bool isPoint(const Sketch& s, Ref r) {
    if (!r.valid() || r.geom >= s.geometryCount() || r.role == Role::Edge) {
        return false;
    }
    const auto roles = Sketch::pointRoles(s.geometry(r.geom).type);
    return std::find(roles.begin(), roles.end(), r.role) != roles.end();
}

bool isEdge(const Sketch& s, Ref r, bool lines, bool curves) {
    if (!r.valid() || r.geom >= s.geometryCount() || r.role != Role::Edge) {
        return false;
    }
    const GeomType t = s.geometry(r.geom).type;
    return (lines && t == GeomType::Line) || (curves && isCurve(t));
}

bool isEllipseEdge(const Sketch& s, Ref r) {
    return r.valid() && r.geom < s.geometryCount() && r.role == Role::Edge && s.geometry(r.geom).isEllipse();
}

} // namespace

bool isValid(const Sketch& s, const Constraint& c) {
    using CT = ConstraintType;
    const bool noB = !c.b.valid();
    const bool noC = !c.c.valid();
    switch (c.type) {
    case CT::Coincident:
        return isPoint(s, c.a) && isPoint(s, c.b) && c.a != c.b && noC;
    case CT::PointOnObject:
        return isPoint(s, c.a) && (isEdge(s, c.b, true, true) || isEllipseEdge(s, c.b)) &&
               c.a.geom != c.b.geom && noC;
    case CT::Horizontal:
    case CT::Vertical:
        return (isEdge(s, c.a, true, false) && noB && noC) ||
               (isPoint(s, c.a) && isPoint(s, c.b) && c.a != c.b && noC);
    case CT::Parallel:
    case CT::Perpendicular:
    case CT::Collinear:
    case CT::Angle:
        return isEdge(s, c.a, true, false) && isEdge(s, c.b, true, false) && c.a.geom != c.b.geom && noC;
    case CT::Tangent:
        if (c.a.role != Role::Edge || c.b.role != Role::Edge) {
            // At an arc's end: a line edge and the arc's start or end, either order.
            const Ref end = c.a.role != Role::Edge ? c.a : c.b;
            const Ref line = c.a.role != Role::Edge ? c.b : c.a;
            return isPoint(s, end) && s.geometry(end.geom).type == GeomType::Arc && end.role != Role::Center &&
                   isEdge(s, line, true, false) && end.geom != line.geom && noC;
        }
        return isEdge(s, c.a, true, true) && isEdge(s, c.b, true, true) && c.a.geom != c.b.geom &&
               (isEdge(s, c.a, false, true) || isEdge(s, c.b, false, true)) && noC;
    case CT::Equal:
        return ((isEdge(s, c.a, true, false) && isEdge(s, c.b, true, false)) ||
                (isEdge(s, c.a, false, true) && isEdge(s, c.b, false, true))) &&
               c.a.geom != c.b.geom && noC;
    case CT::Midpoint:
        return isPoint(s, c.a) && isEdge(s, c.b, true, false) && c.a.geom != c.b.geom && noC;
    case CT::Concentric:
        return (isEdge(s, c.a, false, true) || isEllipseEdge(s, c.a)) &&
               (isEdge(s, c.b, false, true) || isEllipseEdge(s, c.b)) && c.a.geom != c.b.geom && noC;
    case CT::Symmetric:
        return isPoint(s, c.a) && isPoint(s, c.b) && c.a != c.b && isEdge(s, c.c, true, false);
    case CT::Fix:
        return isPoint(s, c.a) && noB && noC;
    case CT::Pattern:
        return isPoint(s, c.a) && isPoint(s, c.b) && c.a.geom != c.b.geom && (noC || isPoint(s, c.c));
    case CT::Distance:
        if (isEdge(s, c.a, true, false) && noB) {
            return noC;
        }
        if (isEdge(s, c.a, true, false) && isEdge(s, c.b, true, false)) {
            return c.a.geom != c.b.geom && noC;
        }
        return isPoint(s, c.a) && (isPoint(s, c.b) || (isEdge(s, c.b, true, false) && c.a.geom != c.b.geom)) &&
               c.a != c.b && noC;
    case CT::DistanceX:
    case CT::DistanceY:
        return ((isEdge(s, c.a, true, false) && noB) || (isPoint(s, c.a) && isPoint(s, c.b) && c.a != c.b)) &&
               noC;
    case CT::Radius:
    case CT::Diameter:
        // An ellipse's radius is its minor one; its centre to Start sets the major.
        return (isEdge(s, c.a, false, true) || isEllipseEdge(s, c.a)) && noB && noC;
    case CT::Offset:
        return ((isEdge(s, c.a, true, false) && isEdge(s, c.b, true, false)) ||
                (isEdge(s, c.a, false, true) && isEdge(s, c.b, false, true))) &&
               c.a.geom != c.b.geom && noC;
    }
    return false;
}

SolveResult solve(Sketch& sketch, const std::vector<Constraint>& extra, const SolveOptions& options) {
    System sys(sketch, extra);
    SolveResult r = runSolver(sys, options);
    updateDrivenDimensions(sketch);
    return r;
}

bool drag(Sketch& sketch, Ref point, Vec2 target) {
    if (!isPoint(sketch, point) || sketch.geometry(point.geom).external) {
        return false;
    }
    Constraint pull;
    pull.type = ConstraintType::Fix;
    pull.a = point;
    pull.value = target.x;
    pull.value2 = target.y;
    return drag(sketch, std::vector<Constraint>{pull});
}

bool drag(Sketch& sketch, const std::vector<Constraint>& targets) {
    Sketch trial = sketch;
    // Pull towards the targets as far as the constraints allow, then settle back onto them.
    {
        System sys(trial, targets);
        runSolver(sys, {50, 1e-9});
    }
    if (!solve(trial).converged) {
        return false;
    }
    sketch = std::move(trial);
    return true;
}

Analysis analyse(const Sketch& sketch) {
    Analysis a;
    Sketch copy = sketch;
    System sys(copy, {});
    a.fullyConstrained.assign(sketch.geometries().size(), false);
    const int n = sys.cols();
    if (n == 0) {
        std::fill(a.fullyConstrained.begin(), a.fullyConstrained.end(), true);
        return a;
    }
    std::vector<bool> determined(static_cast<std::size_t>(n), false);
    if (sys.rows() > 0) {
        Matrix j(sys.rows(), n);
        sys.evaluate(&j);
        const Echelon e = reduce(std::move(j), 1e-8);
        a.degreesOfFreedom = n - e.rank;
        // A parameter is determined when no null-space direction moves it: it is a pivot
        // column whose row has no weight on any free column.
        for (int col = 0; col < n; ++col) {
            const int row = e.pivotRowOfCol[static_cast<std::size_t>(col)];
            if (row < 0) {
                continue;
            }
            bool fixed = true;
            for (int free = 0; free < n && fixed; ++free) {
                if (e.pivotRowOfCol[static_cast<std::size_t>(free)] < 0 && std::abs(e.reduced(row, free)) > 1e-8) {
                    fixed = false;
                }
            }
            determined[static_cast<std::size_t>(col)] = fixed;
        }
    } else {
        a.degreesOfFreedom = n;
    }
    for (int g = 0; g < sketch.geometryCount(); ++g) {
        const int off = sys.offset(g);
        if (off < 0) {
            a.fullyConstrained[static_cast<std::size_t>(g)] = true;
            continue;
        }
        bool all = true;
        for (int k = 0; k < parameterCount(sketch.geometry(g).type); ++k) {
            all = all && determined[static_cast<std::size_t>(off + k)];
        }
        a.fullyConstrained[static_cast<std::size_t>(g)] = all;
    }
    return a;
}

AddStatus addConstraint(Sketch& sketch, Constraint constraint) {
    if (!isValid(sketch, constraint)) {
        return AddStatus::Invalid;
    }
    fillSides(sketch, constraint);
    Sketch trial = sketch;
    if (!constraint.driving) {
        trial.addConstraint(constraint);
        updateDrivenDimensions(trial);
        sketch = std::move(trial);
        return AddStatus::Added;
    }
    const int index = trial.addConstraint(constraint);
    if (!solve(trial).converged) {
        return AddStatus::Conflicting;
    }
    System with(trial, {});
    System without(trial, {}, index);
    const int added = with.rows() - without.rows();
    if (rankOf(with) - rankOf(without) < added) {
        return AddStatus::Redundant;
    }
    sketch = std::move(trial);
    return AddStatus::Added;
}

double measure(const Sketch& sketch, const Constraint& constraint) {
    if (!isValid(sketch, constraint)) {
        return 0.0;
    }
    Constraint probe = constraint;
    probe.value = 0.0;
    if (probe.value2 == 0.0) {
        probe.value2 = 1.0;
    }
    auto local = [&](Ref r) -> std::optional<Local<double>> {
        if (!r.valid()) {
            return std::nullopt;
        }
        Geometry g = sketch.geometry(r.geom);
        const auto ptrs = parameterPointers(g);
        std::array<double, 6> p{};
        for (int k = 0; k < parameterCount(g.type); ++k) {
            p[static_cast<std::size_t>(k)] = *ptrs[static_cast<std::size_t>(k)];
        }
        return fromParams<double>(g.type, p.data());
    };
    const auto a = local(probe.a);
    const auto b = local(probe.b);
    const auto c = local(probe.c);
    std::array<double, 2> out{};
    residuals<double>(probe, a ? &*a : nullptr, b ? &*b : nullptr, c ? &*c : nullptr, out);
    if (constraint.type == ConstraintType::Distance) {
        return std::abs(out[0]);
    }
    return out[0];
}

void updateDrivenDimensions(Sketch& sketch) {
    for (Constraint& c : sketch.constraints()) {
        if (!c.driving && isDimension(c.type)) {
            c.value = measure(sketch, c);
        }
    }
}

} // namespace fission::sketch
