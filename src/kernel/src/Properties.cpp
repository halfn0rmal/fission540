#include "fission/kernel/Properties.h"

#include "fission/kernel/occt/Native.h"
#include <numbers>
#include "fission/kernel/Error.h"
#include <BRepAdaptor_Surface.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepExtrema_DistShapeShape.hxx>

#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <Bnd_Box.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>

#include <GProp_PrincipalProps.hxx>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace fission::kernel {

double boundingSize(const Shape& shape) {
    if (shape.isNull()) {
        return 0.0;
    }
    Bnd_Box box;
    BRepBndLib::Add(occt::native(shape), box);
    if (box.IsVoid()) {
        return 0.0;
    }
    return std::sqrt(box.SquareExtent());
}

double volume(const Shape& shape) {
    if (shape.isNull()) {
        return 0.0;
    }
    GProp_GProps props;
    BRepGProp::VolumeProperties(occt::native(shape), props);
    return props.Mass();
}

MassProperties massProperties(const Shape& shape) {
    MassProperties m;
    if (shape.isNull()) {
        return m;
    }
    const TopoDS_Shape& s = occt::native(shape);
    GProp_GProps props;
    BRepGProp::VolumeProperties(s, props);
    m.volume = props.Mass();
    const gp_Pnt c = props.CentreOfMass();
    m.centre = {c.X(), c.Y(), c.Z()};
    double moments[3] = {0.0, 0.0, 0.0};
    props.PrincipalProperties().Moments(moments[0], moments[1], moments[2]);
    std::sort(std::begin(moments), std::end(moments));
    std::copy(std::begin(moments), std::end(moments), m.moments);
    m.area = surfaceArea(shape);
    Bnd_Box box;
    BRepBndLib::AddOptimal(s, box, false, false);
    if (!box.IsVoid()) {
        double x0 = 0.0;
        double y0 = 0.0;
        double z0 = 0.0;
        double x1 = 0.0;
        double y1 = 0.0;
        double z1 = 0.0;
        box.Get(x0, y0, z0, x1, y1, z1);
        m.boxMin = {x0, y0, z0};
        m.boxMax = {x1, y1, z1};
    }
    return m;
}

double surfaceArea(const Shape& shape) {
    if (shape.isNull()) {
        return 0.0;
    }
    GProp_GProps props;
    BRepGProp::SurfaceProperties(occt::native(shape), props);
    return props.Mass();
}

int faceCount(const Shape& shape) {
    int count = 0;
    for (TopExp_Explorer it(occt::native(shape), TopAbs_FACE); it.More(); it.Next()) {
        ++count;
    }
    return count;
}

int solidCount(const Shape& shape) {
    int count = 0;
    for (TopExp_Explorer it(occt::native(shape), TopAbs_SOLID); it.More(); it.Next()) {
        ++count;
    }
    return count;
}

bool isValid(const Shape& shape) {
    if (shape.isNull()) {
        return false;
    }
    return BRepCheck_Analyzer(occt::native(shape)).IsValid();
}

double edgeLength(const Shape& shape) {
    if (shape.isNull()) {
        return 0.0;
    }
    GProp_GProps props;
    BRepGProp::LinearProperties(occt::native(shape), props);
    return props.Mass();
}

Closest closest(const Shape& a, const Shape& b) {
    BRepExtrema_DistShapeShape d(occt::native(a), occt::native(b));
    if (!d.IsDone() || d.NbSolution() == 0) {
        throw KernelError("Could not measure between those");
    }
    const gp_Pnt p = d.PointOnShape1(1);
    const gp_Pnt q = d.PointOnShape2(1);
    return {d.Value(), {p.X(), p.Y(), p.Z()}, {q.X(), q.Y(), q.Z()}};
}

namespace {

// The direction of a straight edge, or the normal of a flat face.
std::optional<std::pair<gp_Dir, bool>> directionOf(const Shape& s) {
    const TopoDS_Shape n = occt::native(s);
    if (n.ShapeType() == TopAbs_EDGE) {
        BRepAdaptor_Curve c(TopoDS::Edge(n));
        if (c.GetType() == GeomAbs_Line) {
            return std::pair{c.Line().Direction(), true};
        }
    } else if (n.ShapeType() == TopAbs_FACE) {
        BRepAdaptor_Surface f(TopoDS::Face(n));
        if (f.GetType() == GeomAbs_Plane) {
            return std::pair{f.Plane().Axis().Direction(), false};
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<double> angleBetween(const Shape& a, const Shape& b) {
    const auto da = directionOf(a);
    const auto db = directionOf(b);
    if (!da || !db) {
        return std::nullopt;
    }
    double angle = da->first.Angle(db->first);
    if (angle > std::numbers::pi / 2.0) {
        angle = std::numbers::pi - angle;
    }
    // A line against a plane: the angle to the plane, not to its normal.
    if (da->second != db->second) {
        angle = std::numbers::pi / 2.0 - angle;
    }
    return angle;
}

} // namespace fission::kernel
