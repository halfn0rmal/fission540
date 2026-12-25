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

// Fusion's sketch Rectangular Pattern: copies of the geometry at i * step1 + j * step2 for
// i < count1, j < count2 (the original at 0, 0). Every point of a copy is tied to its
// original by a Pattern constraint (circles also by Equal), so the copies follow when the
// originals move or change. Returns the new geometry.
std::vector<int> rectangularPattern(Sketch& sketch, const std::vector<int>& geometries, Vec2 step1, int count1,
                                    Vec2 step2 = {}, int count2 = 1);

// Fusion's sketch Circular Pattern: `count` instances (the original first) turned about the
// point `centre`, over `angle` radians counter-clockwise; a full turn spaces them evenly,
// less puts the last at `angle`. Tied to the originals like rectangularPattern.
std::vector<int> circularPattern(Sketch& sketch, const std::vector<int>& geometries, Ref centre, int count,
                                 double angle);

// The connected chain of lines and arcs through `geom` (ends meeting within `tolerance`),
// in order; a circle on its own is a chain of one.
std::vector<int> connectedChain(const Sketch& sketch, int geom, double tolerance = 1e-6);

// Fusion's sketch Offset: copies of a chain of lines, arcs and circles, `distance` to one
// side (positive: left of the chain's direction, so outside a counter-clockwise loop;
// `towards`, if given, picks the side it is on instead). Corners are re-joined, and the
// copies are tied to the originals by Offset constraints sharing one new group, so one
// dimension drives them all. Returns the new geometry (empty if the offset collapses).
std::vector<int> offsetChain(Sketch& sketch, const std::vector<int>& chain, double distance,
                             const std::optional<Vec2>& towards = std::nullopt);

// Which side of the chain `p` is on: +1 left of its direction, -1 right.
int chainSide(const Sketch& sketch, const std::vector<int>& chain, Vec2 p);

} // namespace fission::sketch
