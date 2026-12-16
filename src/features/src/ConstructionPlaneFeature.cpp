#include "fission/features/ConstructionPlaneFeature.h"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace fission::features {

namespace {

using kernel::Point3;
using kernel::Vec3;

Vec3 sub(Point3 a, Point3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 scale(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
Point3 move(Point3 p, Vec3 v) { return {p.x + v.x, p.y + v.y, p.z + v.z}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 asVec(Point3 p) { return {p.x, p.y, p.z}; }

std::optional<Vec3> unit(Vec3 a) {
    const double l = length(a);
    if (l < 1e-9) {
        return std::nullopt;
    }
    return scale(a, 1.0 / l);
}

// `v` turned by `radians` about the unit axis `axis` (Rodrigues).
Vec3 turned(Vec3 v, Vec3 axis, double radians) {
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    return add(add(scale(v, c), scale(cross(axis, v), s)), scale(axis, dot(axis, v) * (1.0 - c)));
}

// A unit vector at right angles to `n`, preferring `hint` projected onto the plane.
Vec3 perpendicular(Vec3 n, Vec3 hint) {
    if (const auto u = unit(add(hint, scale(n, -dot(hint, n))))) {
        return *u;
    }
    for (const Vec3 axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
        if (const auto u = unit(add(axis, scale(n, -dot(axis, n))))) {
            return *u;
        }
    }
    return {1, 0, 0};
}

kernel::Plane planeThrough(Point3 origin, Vec3 normal, Vec3 xHint) {
    kernel::Plane p;
    p.origin = origin;
    p.normal = normal;
    p.xDir = perpendicular(normal, xHint);
    return p;
}

double radians(double degrees) { return degrees * std::numbers::pi / 180.0; }

} // namespace

ConstructionPlaneFeature::ConstructionPlaneFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Plane ConstructionPlaneFeature::offsetPlane(const kernel::Plane& base, double offset) {
    kernel::Plane p = base;
    p.origin.x += base.normal.x * offset;
    p.origin.y += base.normal.y * offset;
    p.origin.z += base.normal.z * offset;
    return p;
}

std::optional<kernel::Plane> ConstructionPlaneFeature::planeFor(const Params& p) {
    switch (p.kind) {
    case Kind::Offset:
        return offsetPlane(p.base, p.offset);
    case Kind::Angle: {
        if (!p.axisOrigin) {
            return std::nullopt;
        }
        const auto d = unit(p.axisDirection);
        if (!d) {
            return std::nullopt;
        }
        // At 0 degrees the plane's normal is the world axis most square to the line
        // (Z first), so a line along X gives the XY plane.
        Vec3 best{0, 0, 1};
        for (const Vec3 axis : {Vec3{0, 0, 1}, Vec3{0, 1, 0}, Vec3{1, 0, 0}}) {
            if (std::abs(dot(axis, *d)) < std::abs(dot(best, *d)) - 1e-9) {
                best = axis;
            }
        }
        const Vec3 n0 = perpendicular(*d, best);
        const Vec3 n = turned(n0, *d, radians(p.angle));
        kernel::Plane plane;
        plane.origin = *p.axisOrigin;
        plane.xDir = *d;
        plane.normal = n;
        return plane;
    }
    case Kind::Midplane: {
        if (!p.base2) {
            return std::nullopt;
        }
        const kernel::Plane& a = p.base;
        const kernel::Plane& b = *p.base2;
        const double da = dot(a.normal, asVec(a.origin));
        const double db = dot(b.normal, asVec(b.origin));
        // The points as far (signed) from both: n.x = d with n = na - nb. When the
        // normals agree (two faces looking the same way) take the opposite sign.
        Vec3 n = add(a.normal, scale(b.normal, -1.0));
        double d = da - db;
        if (length(n) < 1e-6) {
            n = add(a.normal, b.normal);
            d = da + db;
        }
        const double l = length(n);
        if (l < 1e-9) {
            return std::nullopt;
        }
        n = scale(n, 1.0 / l);
        d /= l;
        // Keep the first plane's facing.
        if (dot(n, a.normal) < 0.0) {
            n = scale(n, -1.0);
            d = -d;
        }
        const Point3 mid{(a.origin.x + b.origin.x) / 2, (a.origin.y + b.origin.y) / 2, (a.origin.z + b.origin.z) / 2};
        const Point3 origin = move(mid, scale(n, d - dot(n, asVec(mid))));
        return planeThrough(origin, n, a.xDir);
    }
    case Kind::ThreePoints: {
        if (p.points.size() < 3) {
            return std::nullopt;
        }
        const Vec3 u = sub(p.points[1], p.points[0]);
        const auto n = unit(cross(u, sub(p.points[2], p.points[0])));
        if (!n) {
            return std::nullopt;
        }
        return planeThrough(p.points[0], *n, u);
    }
    case Kind::Tangent: {
        if (!p.axisOrigin || p.points.empty() || p.radius <= 0.0) {
            return std::nullopt;
        }
        const auto a = unit(p.axisDirection);
        if (!a) {
            return std::nullopt;
        }
        const Vec3 rel = sub(p.points[0], *p.axisOrigin);
        const double along = dot(rel, *a);
        const auto radial = unit(add(rel, scale(*a, -along)));
        if (!radial) {
            return std::nullopt;
        }
        const Vec3 n = turned(*radial, *a, radians(p.angle));
        const Point3 origin = move(move(*p.axisOrigin, scale(*a, along)), scale(n, p.radius));
        return planeThrough(origin, n, *a);
    }
    }
    return std::nullopt;
}

const char* ConstructionPlaneFeature::kindName(Kind kind) {
    switch (kind) {
    case Kind::Offset:
        return "Offset Plane";
    case Kind::Angle:
        return "Plane at Angle";
    case Kind::Midplane:
        return "Midplane";
    case Kind::ThreePoints:
        return "Plane Through Three Points";
    case Kind::Tangent:
        return "Tangent Plane";
    }
    return "Plane";
}

kernel::Shape ConstructionPlaneFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    if (!planeFor(m_params)) {
        throw std::runtime_error(std::string(kindName(m_params.kind)) + ": its references don't define a plane");
    }
    return input;
}

bool ConstructionPlaneFeature::setNumber(const std::string& field, double value) {
    if (field == "Distance") {
        m_params.offset = value;
    } else if (field == "Angle") {
        m_params.angle = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
