#pragma once

#include "fission/kernel/Planar.h"
#include "fission/kernel/Shape.h"

#include <optional>
#include <vector>

namespace fission::kernel {

// Edges and faces are referred to by a point on them, so a feature can find the same
// edge or face again after the features before it are recomputed (as profiles are).
Point3 edgeMidpoint(const Shape& edge);
// The closest point of a face to `near` (a point on the face when `near` is on it).
Point3 pointOnFace(const Shape& face, Point3 near);
// The edge (or face) of `body` nearest to `p`, if it is within `tolerance`.
std::optional<Shape> findEdge(const Shape& body, Point3 p, double tolerance);
std::optional<Shape> findFace(const Shape& body, Point3 p, double tolerance);
std::vector<Shape> edgesOf(const Shape& shape);
// The vertex of `body` nearest to `p`, if it is within `tolerance`.
std::optional<Point3> findVertex(const Shape& body, Point3 p, double tolerance);
// A straight edge as a point on it and its unit direction (nothing for curved edges).
struct Line3 {
    Point3 origin{};
    Vec3 direction{1.0, 0.0, 0.0};
};
std::optional<Line3> lineOfEdge(const Shape& edge);
// The axis of a cylindrical, conical or toroidal face.
std::optional<Line3> axisOfFace(const Shape& face);
// Whether two shapes are the same topological edge or face.
bool sameShape(const Shape& a, const Shape& b);

// Rounds (fillet) or bevels (chamfer, equal distance) the given edges of the body.
Shape fillet(const Shape& body, const std::vector<Shape>& edges, double radius);
Shape chamfer(const Shape& body, const std::vector<Shape>& edges, double distance);
// Hollows the solids the removed faces belong to, keeping `thickness` of material inside
// the original outside. With no faces removed, the solid becomes a closed hollow shell.
Shape shell(const Shape& body, const std::vector<Shape>& removedFaces, double thickness);
// Sweeps faces around an axis by `angle` radians (a full turn at 2 pi or more).
Shape revolve(const std::vector<Shape>& faces, Point3 axisOrigin, Vec3 axisDirection, double angle);

// Rigid copies of a shape.
Shape translated(const Shape& shape, const Vec3& by);
Shape rotated(const Shape& shape, Point3 axisOrigin, Vec3 axisDirection, double angle);

// The solid a drilled hole removes: down `direction` from `top`. `depth` is to the end of
// the full diameter; a positive `tipAngle` (degrees, 118 for a drill) adds a cone below.
// Counterbore: a wider (`boreDiameter`) shallower (`boreDepth`) start; countersink: a cone
// from `sinkDiameter` at the top narrowing at `sinkAngle` degrees.
struct HoleSpec {
    double diameter = 5.0;
    double depth = 10.0;
    double tipAngle = 118.0;
    double boreDiameter = 0.0; // > diameter for a counterbore
    double boreDepth = 0.0;
    double sinkDiameter = 0.0; // > diameter for a countersink
    double sinkAngle = 90.0;
};
Shape holeTool(Point3 top, Vec3 direction, const HoleSpec& spec);

// The solids of a shape, in order, and the index of the one nearest `p` (within `tolerance`).
std::vector<Shape> solidsOf(const Shape& shape);
std::optional<int> solidAt(const Shape& body, Point3 p, double tolerance);
// The middle of a shape's bounding box.
Point3 boxCentre(const Shape& shape);
// A reflected copy, across the plane through `origin` with `normal`.
Shape mirrored(const Shape& shape, Point3 origin, Vec3 normal);
// Moves faces of the body along their normals by `distance` (outwards when positive),
// growing or shrinking the neighbouring faces to meet them: Fusion's Press Pull / Offset Face.
Shape offsetFaces(const Shape& body, const std::vector<Shape>& faces, double distance);

// A solid through the outer loops of flat faces, in order (Fusion's Loft); `ruled` joins
// them with straight sections instead of a smooth skin.
Shape loft(const std::vector<Shape>& faces, bool ruled);
// A flat face swept along a connected chain of edges (Fusion's Sweep). The profile is
// carried along the path as it turns.
Shape sweep(const Shape& profile, const std::vector<Shape>& pathEdges);

// A copy scaled by `factor` about `centre`.
Shape scaled(const Shape& shape, Point3 centre, double factor);
// The pieces of a solid on either side of a plane (one piece if the plane misses it).
std::vector<Shape> splitByPlane(const Shape& solid, Point3 origin, Vec3 normal);

// Tilts faces of the body by `angle` radians about where they cross the neutral plane
// (through `origin`, pull direction `normal`), as Fusion's Draft does for moulded parts.
Shape draft(const Shape& body, const std::vector<Shape>& faces, Point3 origin, Vec3 normal, double angle);

// Fusion's Pipe: a round section of `diameter` swept along connected edges; a positive
// `wall` makes it hollow with that thickness.
Shape pipe(const std::vector<Shape>& pathEdges, double diameter, double wall);
// Fusion's Coil: a round section of `section` diameter wound `turns` times around an axis
// (through `centre` along `axis`) at `radius`, rising `height` in all.
Shape coil(Point3 centre, Vec3 axis, double radius, double height, double turns, double section);

// A whole cylindrical face: its axis from `base` (one end) along `axis` for `length`, its
// radius, and whether it is a shaft (external, material inside) or a hole.
struct CylinderFace {
    Point3 base{};
    Vec3 axis{0.0, 0.0, 1.0};
    double radius = 0.0;
    double length = 0.0;
    bool external = true;
};
std::optional<CylinderFace> cylinderOf(const Shape& face);

// The coarse ISO metric pitch for a thread of this nominal diameter (nearest size).
double isoCoarsePitch(double diameter);

// Fusion's modeled Thread: a 60 degree right-hand thread of `pitch` cut into a cylindrical
// face of the body, over `length` from the face's end nearest `start` (0: the whole face).
// Shafts get the thread cut into them; holes get it cut outward.
Shape thread(const Shape& body, const Shape& face, double pitch, double length, Point3 start);

// Fusion's Thicken: faces given a thickness, each connected patch becoming a solid. Positive
// thickness grows along the faces' outward normals, negative inwards; `symmetric` puts half
// on each side. Throws if the offset fails (too thick for the curvature).
Shape thicken(const std::vector<Shape>& faces, double thickness, bool symmetric);

// Fusion's Rib: a wall of `thickness` grown from an open sketch curve, in the sketch plane
// and square to the curve's chord, until it meets the body (on whichever side it does).
// `symmetric` centres the thickness on the sketch plane; otherwise it goes along the
// plane's normal (negative: against it). Throws if the curve does not face the body.
Shape rib(const Shape& body, const Plane& plane, const PlanarCurve& curve, double thickness, bool symmetric);

// Fusion's Web: open sketch curves thickened in the sketch plane (centred on each curve)
// and extruded `depth` along the plane's normal (negative: against it). Lines are
// stretched at their free ends to meet the body; ends joined to another of the curves stay.
Shape web(const Shape& body, const Plane& plane, const std::vector<PlanarCurve>& curves, double thickness,
          double depth);

// Fuses solids into one shape (a compound of the pieces if they do not touch).
Shape fuseAll(const std::vector<Shape>& shapes);

} // namespace fission::kernel
