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

} // namespace fission::kernel
