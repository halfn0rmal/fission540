#pragma once

#include "fission/sketch/Sketch.h"

#include <vector>

namespace fission::sketch {

// Points where two bounded curves (lines, circles, arcs, ellipses) meet. Points never intersect.
std::vector<Vec2> intersections(const Geometry& a, const Geometry& b);

// Removes the piece of geometry `geom` between the nearest intersections either side of
// `pick` (Fusion's Trim). A line shortens or splits in two, a circle becomes an arc and an
// ellipse an elliptical arc, an arc shortens or splits; a curve with nothing cutting the
// picked piece is deleted. New ends are constrained onto the curves that cut them,
// constraints on removed ends are dropped, and the sketch is re-solved. Returns false if nothing changed (bad index, a point,
// or external geometry).
bool trim(Sketch& sketch, int geom, Vec2 pick);

// Lengthens a line, arc or elliptical arc at the end nearest `pick` up to the next curve it
// meets, and constrains the new end onto that curve. Returns false if there is nothing to reach.
bool extend(Sketch& sketch, int geom, Vec2 pick);

} // namespace fission::sketch
