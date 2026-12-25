#pragma once

#include "fission/kernel/Shape.h"

namespace fission::kernel {

struct Point3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// Axis-aligned box with its minimum corner at `origin`. Sizes are in mm and must be > 0.
Shape makeBox(double dx, double dy, double dz, Point3 origin = {});

// The same box standing on a plane through `origin` with normal `up`: dz along `up`, dx and
// dy along the plane's x and y, which are world X and Y when `up` is world Z (see frameFor).
Shape makeBox(double dx, double dy, double dz, Point3 origin, Vec3 up);
// A cylinder whose base circle is centred on `base`, rising `height` along `up`.
Shape makeCylinder(Point3 base, Vec3 up, double radius, double height);
Shape makeSphere(Point3 centre, double radius);
// A torus around `up` through `centre`: `major` from the axis to the tube's centre,
// `minor` the tube's radius (less than `major`).
Shape makeTorus(Point3 centre, Vec3 up, double major, double minor);

// x and y directions (y = up x x) of a plane with normal `up`: x is world X when `up` is
// along Z or Y, world Y when along X (as the origin planes have it), otherwise level.
void frameFor(Vec3 up, Vec3& x, Vec3& y);

} // namespace fission::kernel
