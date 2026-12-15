#pragma once

#include "fission/kernel/Primitives.h"
#include "fission/kernel/Shape.h"

#include <optional>

namespace fission::kernel {

double volume(const Shape& shape);
double surfaceArea(const Shape& shape);
int faceCount(const Shape& shape);
int solidCount(const Shape& shape);

// Length of the bounding box diagonal (0 for a null shape).
double boundingSize(const Shape& shape);

// Total length of the edges in a shape.
double edgeLength(const Shape& shape);

// The nearest points of two shapes and how far apart they are.
struct Closest {
    double distance = 0.0;
    Point3 a;
    Point3 b;
};
Closest closest(const Shape& a, const Shape& b);

// The angle (radians, 0..pi/2) between two flat faces or two straight edges, or between a
// straight edge and a flat face; nothing for other pairs.
std::optional<double> angleBetween(const Shape& a, const Shape& b);

// True if the shape passes OCCT topology/geometry checks.
bool isValid(const Shape& shape);

} // namespace fission::kernel
