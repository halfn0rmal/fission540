#pragma once

#include "fission/sketch/Sketch.h"

#include <optional>
#include <vector>

namespace fission::sketch {

// Compound sketch shapes and modify operations, as Fusion's sketch tools build them:
// geometry plus the constraints that keep the shape's character. Constraints that would
// be redundant or conflict are skipped. Callers re-solve (addConstraint already does).

struct RectangleShape {
    int lines[4] = {-1, -1, -1, -1}; // bottom, right, top, left (for an axis-aligned one)
    int centre = -1;                 // construction point at the middle (centre rectangle)
};

// A rectangle from its centre and a corner: four lines, horizontal/vertical, and a
// construction diagonal whose midpoint is a construction point at `centre`.
RectangleShape addCenterRectangle(Sketch& sketch, Vec2 centre, Vec2 corner);

struct PolygonShape {
    int circle = -1; // construction circle through the vertices; its centre is the middle
    std::vector<int> lines;
};

// A regular polygon inscribed in a construction circle: `sides` equal lines whose corners
// lie on the circle, the first corner at `vertex`.
PolygonShape addPolygon(Sketch& sketch, Vec2 centre, Vec2 vertex, int sides);

struct SlotShape {
    int arcs[2] = {-1, -1};  // around `a` and around `b`
    int lines[2] = {-1, -1}; // the straight sides
    int axis = -1;           // construction line from a to b (the arcs' centres)
};

// A centre-to-centre slot: two half circles of diameter `width` joined by tangent lines.
SlotShape addSlot(Sketch& sketch, Vec2 a, Vec2 b, double width);

// The two lines meeting at a corner: a line end `corner` and the end of another line at
// the same place. Empty if there is no such pair.
std::optional<std::pair<Ref, Ref>> lineCorner(const Sketch& sketch, Vec2 at, double tolerance);

// Rounds the corner between two lines that share an end (Fusion's sketch Fillet): the
// lines are shortened, a tangent arc of `radius` joins them and gets a radius dimension.
// Returns the arc, or nothing if the radius does not fit.
std::optional<int> filletCorner(Sketch& sketch, Ref endA, Ref endB, double radius);

// Mirrors geometry across a line: reflected copies tied to the originals by symmetry
// constraints (equal radii for circles and arcs), with the coincidences between the
// mirrored pieces copied. Returns the new geometry.
std::vector<int> mirror(Sketch& sketch, const std::vector<int>& geometries, int mirrorLine);

} // namespace fission::sketch
