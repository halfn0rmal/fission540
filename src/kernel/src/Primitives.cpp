#include "fission/kernel/Primitives.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/occt/Native.h"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <Standard_Failure.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <cmath>

namespace fission::kernel {
namespace {

Vec3 normalised(Vec3 v) {
    const double l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (l < 1e-12) {
        throw KernelError("A primitive's direction must not be zero");
    }
    return {v.x / l, v.y / l, v.z / l};
}

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

gp_Ax2 axes(Point3 origin, Vec3 up) {
    Vec3 x;
    Vec3 y;
    frameFor(up, x, y);
    const Vec3 n = normalised(up);
    return {gp_Pnt(origin.x, origin.y, origin.z), gp_Dir(n.x, n.y, n.z), gp_Dir(x.x, x.y, x.z)};
}

template <typename F>
Shape build(const char* what, F&& make) {
    try {
        return occt::wrap(make());
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string(what) + ": " + e.GetMessageString());
    }
}

} // namespace

void frameFor(Vec3 up, Vec3& x, Vec3& y) {
    const Vec3 n = normalised(up);
    // The x directions origin planes use, so a primitive on XY, XZ or YZ lines up with them.
    if (std::abs(n.x) < 1e-9 && (std::abs(n.y) < 1e-9 || std::abs(n.z) < 1e-9)) {
        x = {1.0, 0.0, 0.0};
    } else if (std::abs(n.y) < 1e-9 && std::abs(n.z) < 1e-9) {
        x = {0.0, 1.0, 0.0};
    } else {
        const Vec3 helper = std::abs(n.z) < 0.9 ? Vec3{0.0, 0.0, 1.0} : Vec3{1.0, 0.0, 0.0};
        x = normalised(cross(helper, n));
    }
    y = cross(n, x);
}

Shape makeBox(double dx, double dy, double dz, Point3 origin) {
    if (dx <= 0.0 || dy <= 0.0 || dz <= 0.0) {
        throw KernelError("makeBox: dimensions must be positive");
    }
    return build("makeBox", [&] {
        BRepPrimAPI_MakeBox maker(gp_Pnt(origin.x, origin.y, origin.z), dx, dy, dz);
        return maker.Shape();
    });
}

Shape makeBox(double dx, double dy, double dz, Point3 origin, Vec3 up) {
    if (dx <= 0.0 || dy <= 0.0 || dz <= 0.0) {
        throw KernelError("Box: its sizes must be positive");
    }
    return build("Box", [&] {
        BRepPrimAPI_MakeBox maker(axes(origin, up), dx, dy, dz);
        return maker.Shape();
    });
}

Shape makeCylinder(Point3 base, Vec3 up, double radius, double height) {
    if (radius <= 0.0 || height <= 0.0) {
        throw KernelError("Cylinder: its diameter and height must be positive");
    }
    return build("Cylinder", [&] {
        BRepPrimAPI_MakeCylinder maker(axes(base, up), radius, height);
        return maker.Shape();
    });
}

Shape makeSphere(Point3 centre, double radius) {
    if (radius <= 0.0) {
        throw KernelError("Sphere: its diameter must be positive");
    }
    return build("Sphere", [&] {
        BRepPrimAPI_MakeSphere maker(gp_Pnt(centre.x, centre.y, centre.z), radius);
        return maker.Shape();
    });
}

Shape makeTorus(Point3 centre, Vec3 up, double major, double minor) {
    if (minor <= 0.0 || major <= minor) {
        throw KernelError("Torus: its tube must be thinner than the ring is wide");
    }
    return build("Torus", [&] {
        BRepPrimAPI_MakeTorus maker(axes(centre, up), major, minor);
        return maker.Shape();
    });
}

} // namespace fission::kernel
