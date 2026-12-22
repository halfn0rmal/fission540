#pragma once

#include "fission/kernel/Primitives.h"
#include "fission/kernel/Shape.h"

#include <array>
#include <optional>
#include <vector>

namespace fission::kernel {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// A sketch plane: origin plus an orthonormal frame. Sketch (u, v) coordinates map to
// origin + u * xDir + v * yDir(), and yDir() = normal x xDir.
struct Plane {
    Point3 origin{};
    Vec3 xDir{1.0, 0.0, 0.0};
    Vec3 normal{0.0, 0.0, 1.0};

    [[nodiscard]] Vec3 yDir() const;
    [[nodiscard]] Point3 toWorld(double u, double v) const;

    // The origin planes (Z up). XZ looks from the front (-Y), YZ from the right (+X).
    static Plane xy();
    static Plane xz();
    static Plane yz();
};

// One sketch curve, in the plane's (u, v) coordinates.
struct PlanarCurve {
    enum class Kind {
        Line,      // (x0, y0) -> (x1, y1)
        Circle,    // centre (cx, cy), radius r
        Arc,       // centre (cx, cy), radius r, counter-clockwise from (x0, y0) to (x1, y1)
        Spline,    // smooth through `points` (u, v pairs); `closed` joins the last to the first
        Ellipse,   // centre (cx, cy), major axis ending at (x0, y0), minor radius r
        EllipticalArc, // the ellipse centred (cx, cy), major axis ending at (ax, ay), minor
                       // radius r; counter-clockwise from (x0, y0) to (x1, y1)
    };
    Kind kind = Kind::Line;
    double x0 = 0.0;
    double y0 = 0.0;
    double x1 = 0.0;
    double y1 = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    double r = 0.0;
    double ax = 0.0;
    double ay = 0.0;
    std::vector<std::array<double, 2>> points;
    bool closed = false;
};

// A closed region bounded by sketch curves, as Fusion offers them for extrusion: the
// smallest regions the curves divide the plane into (a circle inside a rectangle gives
// two profiles: the disc, and the rectangle with a hole).
struct Profile {
    Shape face;
    double area = 0.0;
    // A point inside the region, in plane coordinates. Features store it to find the
    // same profile again after the sketch changes.
    double u = 0.0;
    double v = 0.0;
};

// Curves that do not close a region (dangling lines) are ignored.
std::vector<Profile> buildProfiles(const Plane& plane, const std::vector<PlanarCurve>& curves);

// The index of the profile containing (u, v), or -1.
int findProfile(const Plane& plane, const std::vector<Profile>& profiles, double u, double v);

// The plane of a planar face, normal pointing out of the solid. Axes follow the model's:
// the origin is the model origin projected onto the plane, and xDir the first model axis
// not parallel to the normal. Empty if the face is not planar.
std::optional<Plane> planeOfFace(const Shape& face);

// Model edges flattened onto a sketch plane, for Project. Lines project to lines; circles
// and arcs whose plane is parallel to the sketch project to circles and arcs, tilted ones
// and ellipses to ellipses and elliptical arcs. Anything else (a circle seen edge-on,
// splines) is counted in `skipped`.
struct Projection {
    std::vector<PlanarCurve> curves;
    int skipped = 0;
};
// `shape`: an edge, a face (all its edges), or any shape.
Projection projectOntoPlane(const Plane& plane, const Shape& shape);

// What of `shape` is under sketch point (u, v) when looking straight at the plane: an
// edge whose projection passes within `tolerance` (the one nearest the viewer if several),
// otherwise the first face a ray along -normal hits. Null if nothing.
Shape pickOnPlane(const Shape& shape, const Plane& plane, double u, double v, double tolerance);

// A square face on `plane`, centred on its origin (for showing origin planes).
Shape makePlaneSquare(const Plane& plane, double halfSize);

// Display geometry.
Shape makeEdge(const Plane& plane, const PlanarCurve& curve);
Shape makeVertex(const Point3& point);
Shape makeSegment(const Point3& a, const Point3& b);

// Sweeps faces along `direction` (any length; normalised) from offset `from` to offset
// `to` (to > from). Several faces give one fused result, with coplanar seams merged.
Shape extrude(const std::vector<Shape>& faces, const Vec3& direction, double from, double to);

// As extrude, with the side faces drafted by `taper` radians from the sketch plane outwards
// (negative narrows), as Fusion's taper angle. Zero is a plain extrude.
Shape extrudeTapered(const std::vector<Shape>& faces, const Vec3& direction, double from, double to, double taper);

// A flat face grown (positive) or shrunk (negative) by `distance` all round, holes
// changing the other way. Throws if it vanishes.
Shape offsetFace(const Shape& face, double distance);

// Merges coplanar / co-cylindrical faces left behind by booleans.
Shape unifyFaces(const Shape& shape);

} // namespace fission::kernel
