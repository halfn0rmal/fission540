#pragma once

#include <string>
#include <vector>

namespace fission::sketch {

// 2D vector in sketch coordinates (mm).
struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, double s) { return {a.x * s, a.y * s}; }
double length(Vec2 v);

// Points along a smooth curve through `points` (centripetal Catmull-Rom; closed wraps
// around), `perSpan` per gap between neighbours. For drawing and picking.
// Points around an ellipse (centre c, major axis end a, minor radius r), counter-clockwise
// from `a`, closed (the last point repeats the first).
std::vector<Vec2> sampleEllipse(Vec2 c, Vec2 a, double r, int count = 96);
// Points along a geometry, for drawing and picking: a line's two ends, an arc or ellipse
// sampled finely, a spline through its points.
struct Geometry;
std::vector<Vec2> samplePath(const Geometry& g, int count = 96);
std::vector<Vec2> sampleSpline(const std::vector<Vec2>& points, bool closed, int perSpan = 16);

enum class GeomType {
    Point,
    Line,
    Circle,
    Arc,
    Spline,
    Ellipse,
    EllipticalArc,
};

// Which part of a geometry a constraint refers to: the curve itself, or one of its points.
// A Point geometry's position is its Start.
enum class Role {
    Edge,
    Start,
    End,
    Center,
};

struct Geometry {
    GeomType type = GeomType::Point;
    // Point: a.  Line: from a to b.  Circle: centre c, radius r.
    // Arc: centre c, counter-clockwise from a to b; the solver keeps |a - c| == |b - c|.
    // Spline: a smooth curve from a through the `fit` points to b; closed, it runs from a
    // through `fit` back to a (b is kept equal to a). Only a and b take constraints; the
    // fit points stay where they are put, as Fusion's do until constrained.
    // Ellipse: centre c, a the end of its major axis (Start), r the minor radius; the
    // minor axis is perpendicular to the major one.
    // EllipticalArc: part of an ellipse (centre c, major axis ending at `major`, minor
    // radius r), counter-clockwise from a (Start) to b (End); the solver keeps both ends
    // on the ellipse. Trimming an ellipse makes one.
    Vec2 a;
    Vec2 b;
    Vec2 c;
    double r = 0.0;
    Vec2 major;
    std::vector<Vec2> fit;
    bool closed = false;
    // Construction geometry is drawn dashed and never forms profiles.
    bool construction = false;
    // External geometry (the origin, projected model edges) is fixed: the solver never
    // moves it. Projected curves still bound profiles unless marked construction.
    bool external = false;

    [[nodiscard]] double radius() const; // Circle: r; Arc: |a - c|; ellipses: minor radius
    [[nodiscard]] bool isEllipse() const { return type == GeomType::Ellipse || type == GeomType::EllipticalArc; }
    // Ellipses: the end of the major axis (a for a whole ellipse, `major` for an arc).
    [[nodiscard]] Vec2 majorEnd() const { return type == GeomType::Ellipse ? a : major; }
    // Ellipses: the eccentric angle of p (projected onto the ellipse), counter-clockwise
    // from the major axis end, in [0, 2 pi); and the point at an eccentric angle.
    [[nodiscard]] double ellipseAngle(Vec2 p) const;
    [[nodiscard]] Vec2 ellipsePoint(double angle) const;
    // Spline: every point it passes through, in order (a, fit..., then b if open).
    [[nodiscard]] std::vector<Vec2> splinePoints() const;
};

struct Ref {
    int geom = -1;
    Role role = Role::Edge;

    [[nodiscard]] bool valid() const { return geom >= 0; }
    friend bool operator==(const Ref&, const Ref&) = default;
};

enum class ConstraintType {
    // Geometric
    Coincident,    // a, b: points
    PointOnObject, // a: point, b: line / circle / arc edge
    Horizontal,    // a: line edge, or a and b: points
    Vertical,      // a: line edge, or a and b: points
    Parallel,      // a, b: lines
    Perpendicular, // a, b: lines
    Tangent,       // a, b: line / circle / arc edges; value2 records which side
    Equal,         // a, b: two lines (length) or two circles/arcs (radius)
    Midpoint,      // a: point, b: line
    Concentric,    // a, b: circles/arcs
    Collinear,     // a, b: lines
    Symmetric,     // a, b: points, c: line of symmetry
    Fix,           // a: point, held at (value, value2)
    Pattern,       // a, b: points; b is a moved by (value, value2), or with c (a point)
                   // given, a turned `value` radians counter-clockwise about c
    // Dimensions (value is mm or radians)
    Distance,  // a: line edge (length); or a, b: points; or a: point, b: line
    DistanceX, // a, b: points, or a: line edge; signed b.x - a.x
    DistanceY, // a, b: points, or a: line edge; signed b.y - a.y
    Radius,    // a: circle / arc
    Diameter,  // a: circle / arc
    Angle,     // a, b: lines; counter-clockwise from a to b
    Offset,    // a: original line / circle / arc, b: its offset copy, `value` apart on side value2
};

bool isDimension(ConstraintType type);

struct Constraint {
    ConstraintType type = ConstraintType::Coincident;
    Ref a;
    Ref b;
    Ref c;
    double value = 0.0;
    // Fix: y. Tangent: side (line/circle: +1 or -1; two circles: 0 external, +1 or -1 internal).
    // Distance from a point to a line: side (+1 or -1).
    double value2 = 0.0;
    // A driven (reference) dimension only reports its value.
    bool driving = true;
    // Where the UI draws a dimension, relative to its default position.
    Vec2 labelOffset;
    // Offset constraints made together share a group (non-zero) and one value; the UI
    // shows the first of a group and edits them all.
    int group = 0;
    // A dimension driven by an expression of user parameters (as typed, mm or degrees);
    // the sketch feature re-evaluates it when parameters change. Empty: just `value`.
    std::string expression;
};

// A sketch: geometry, and the constraints that tie it together. Plain value type,
// so editors can copy it freely for undo or trial solves.
class Sketch {
public:
    // A new sketch holds one external point: the projected origin (geometry 0).
    Sketch();

    [[nodiscard]] const std::vector<Geometry>& geometries() const { return m_geometries; }
    [[nodiscard]] std::vector<Geometry>& geometries() { return m_geometries; }
    [[nodiscard]] const Geometry& geometry(int index) const;
    [[nodiscard]] Geometry& geometry(int index);
    [[nodiscard]] int geometryCount() const { return static_cast<int>(m_geometries.size()); }

    [[nodiscard]] const std::vector<Constraint>& constraints() const { return m_constraints; }
    [[nodiscard]] std::vector<Constraint>& constraints() { return m_constraints; }

    int addPoint(Vec2 p, bool construction = false);
    int addLine(Vec2 a, Vec2 b, bool construction = false);
    int addCircle(Vec2 centre, double radius, bool construction = false);
    // Counter-clockwise arc around `centre` from `start` to `end`. `end` is moved onto
    // the circle through `start`.
    int addArc(Vec2 centre, Vec2 start, Vec2 end, bool construction = false);
    // A spline through `points` (at least two; three for a closed one).
    int addSpline(const std::vector<Vec2>& points, bool closed = false, bool construction = false);
    // An ellipse around `centre`, its major axis ending at `majorEnd`.
    int addEllipse(Vec2 centre, Vec2 majorEnd, double minorRadius, bool construction = false);
    // Part of that ellipse, counter-clockwise from `start` to `end` (both moved onto it).
    int addEllipticalArc(Vec2 centre, Vec2 majorEnd, double minorRadius, Vec2 start, Vec2 end,
                         bool construction = false);
    int addGeometry(const Geometry& geometry);

    // Appends without checking; see solver.h for checked addition.
    int addConstraint(const Constraint& constraint);

    // Removes geometry (except the origin, geometry 0) and every constraint that refers to it.
    void removeGeometries(std::vector<int> indices);
    void removeConstraints(std::vector<int> indices);

    [[nodiscard]] Vec2 point(Ref ref) const;
    void setPoint(Ref ref, Vec2 p);

    // The points a geometry exposes for snapping and constraints.
    [[nodiscard]] static std::vector<Role> pointRoles(GeomType type);

private:
    std::vector<Geometry> m_geometries;
    std::vector<Constraint> m_constraints;
};

} // namespace fission::sketch
