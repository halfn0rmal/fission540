#include "fission/kernel/Modify.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/Planar.h"
#include "fission/kernel/occt/Native.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <gp_Ax2.hxx>
#include <gp_Trsf.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRep_Builder.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax1.hxx>

#include <cmath>
#include <numbers>

namespace fission::kernel {
namespace {

gp_Pnt toPnt(Point3 p) { return {p.x, p.y, p.z}; }
Point3 fromPnt(const gp_Pnt& p) { return {p.X(), p.Y(), p.Z()}; }

double distance(const TopoDS_Shape& s, const gp_Pnt& p) {
    BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(p).Vertex(), s);
    return d.IsDone() && d.NbSolution() > 0 ? d.Value() : 1e300;
}

std::optional<Shape> nearest(const Shape& body, TopAbs_ShapeEnum type, Point3 p, double tolerance) {
    if (body.isNull()) {
        return std::nullopt;
    }
    TopTools_IndexedMapOfShape map;
    TopExp::MapShapes(occt::native(body), type, map);
    const gp_Pnt pnt = toPnt(p);
    double best = tolerance;
    std::optional<Shape> found;
    for (int i = 1; i <= map.Extent(); ++i) {
        const double d = distance(map(i), pnt);
        if (d <= best) {
            best = d;
            found = occt::wrap(map(i));
        }
    }
    return found;
}

// Applies `op` to each solid of the body that contains any of `parts`, keeping the rest.
template <typename Op>
Shape perSolid(const Shape& body, const std::vector<Shape>& parts, TopAbs_ShapeEnum partType, Op op) {
    BRep_Builder builder;
    TopoDS_Compound result;
    builder.MakeCompound(result);
    int solids = 0;
    TopoDS_Shape single;
    for (TopExp_Explorer ex(occt::native(body), TopAbs_SOLID); ex.More(); ex.Next()) {
        TopTools_IndexedMapOfShape own;
        TopExp::MapShapes(ex.Current(), partType, own);
        std::vector<TopoDS_Shape> mine;
        for (const Shape& part : parts) {
            if (own.Contains(occt::native(part))) {
                mine.push_back(occt::native(part));
            }
        }
        single = mine.empty() ? ex.Current() : op(ex.Current(), mine);
        builder.Add(result, single);
        ++solids;
    }
    if (solids == 0) {
        throw KernelError("There is no solid body to modify");
    }
    return occt::wrap(solids == 1 ? single : TopoDS_Shape(result));
}

} // namespace

Point3 edgeMidpoint(const Shape& edge) {
    BRepAdaptor_Curve curve(TopoDS::Edge(occt::native(edge)));
    return fromPnt(curve.Value((curve.FirstParameter() + curve.LastParameter()) / 2.0));
}

Point3 pointOnFace(const Shape& face, Point3 near) {
    BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(toPnt(near)).Vertex(), occt::native(face));
    if (!d.IsDone() || d.NbSolution() == 0) {
        return near;
    }
    return fromPnt(d.PointOnShape2(1));
}

std::optional<Shape> findEdge(const Shape& body, Point3 p, double tolerance) {
    return nearest(body, TopAbs_EDGE, p, tolerance);
}

std::optional<Shape> findFace(const Shape& body, Point3 p, double tolerance) {
    return nearest(body, TopAbs_FACE, p, tolerance);
}

std::vector<Shape> edgesOf(const Shape& shape) {
    TopTools_IndexedMapOfShape map;
    TopExp::MapShapes(occt::native(shape), TopAbs_EDGE, map);
    std::vector<Shape> out;
    for (int i = 1; i <= map.Extent(); ++i) {
        out.push_back(occt::wrap(map(i)));
    }
    return out;
}

bool sameShape(const Shape& a, const Shape& b) {
    return !a.isNull() && !b.isNull() && occt::native(a).IsSame(occt::native(b));
}

Shape fillet(const Shape& body, const std::vector<Shape>& edges, double radius) {
    if (edges.empty()) {
        throw KernelError("No edges selected");
    }
    if (!(radius > 0.0)) {
        throw KernelError("The radius must be more than zero");
    }
    try {
        return perSolid(body, edges, TopAbs_EDGE, [radius](const TopoDS_Shape& solid, const auto& mine) {
            BRepFilletAPI_MakeFillet make(solid);
            for (const TopoDS_Shape& e : mine) {
                make.Add(radius, TopoDS::Edge(e));
            }
            make.Build();
            if (!make.IsDone()) {
                throw KernelError("The fillet could not be made; try a smaller radius");
            }
            return make.Shape();
        });
    } catch (const Standard_Failure&) {
        throw KernelError("The fillet could not be made; try a smaller radius");
    }
}

Shape chamfer(const Shape& body, const std::vector<Shape>& edges, double distance) {
    if (edges.empty()) {
        throw KernelError("No edges selected");
    }
    if (!(distance > 0.0)) {
        throw KernelError("The distance must be more than zero");
    }
    try {
        return perSolid(body, edges, TopAbs_EDGE, [distance](const TopoDS_Shape& solid, const auto& mine) {
            BRepFilletAPI_MakeChamfer make(solid);
            for (const TopoDS_Shape& e : mine) {
                make.Add(distance, TopoDS::Edge(e));
            }
            make.Build();
            if (!make.IsDone()) {
                throw KernelError("The chamfer could not be made; try a smaller distance");
            }
            return make.Shape();
        });
    } catch (const Standard_Failure&) {
        throw KernelError("The chamfer could not be made; try a smaller distance");
    }
}

Shape shell(const Shape& body, const std::vector<Shape>& removedFaces, double thickness) {
    if (!(thickness > 0.0)) {
        throw KernelError("The thickness must be more than zero");
    }
    auto hollow = [thickness](const TopoDS_Shape& solid, const std::vector<TopoDS_Shape>& faces) {
        TopTools_ListOfShape remove;
        for (const TopoDS_Shape& f : faces) {
            remove.Append(f);
        }
        BRepOffsetAPI_MakeThickSolid make;
        make.MakeThickSolidByJoin(solid, remove, -thickness, 1e-4, BRepOffset_Skin, false, false,
                                  GeomAbs_Intersection);
        if (!make.IsDone()) {
            throw KernelError("The shell could not be made; try a smaller thickness");
        }
        return make.Shape();
    };
    try {
        if (removedFaces.empty()) {
            // Closed hollow: every solid gets an inner void.
            BRep_Builder builder;
            TopoDS_Compound result;
            builder.MakeCompound(result);
            for (TopExp_Explorer ex(occt::native(body), TopAbs_SOLID); ex.More(); ex.Next()) {
                builder.Add(result, hollow(ex.Current(), {}));
            }
            return occt::wrap(result);
        }
        return perSolid(body, removedFaces, TopAbs_FACE, hollow);
    } catch (const Standard_Failure&) {
        throw KernelError("The shell could not be made; try a smaller thickness");
    }
}

Shape revolve(const std::vector<Shape>& faces, Point3 axisOrigin, Vec3 axisDirection, double angle) {
    if (faces.empty()) {
        throw KernelError("No profiles selected");
    }
    if (std::abs(angle) < 1e-9) {
        throw KernelError("The angle must not be zero");
    }
    const double len = std::sqrt(axisDirection.x * axisDirection.x + axisDirection.y * axisDirection.y +
                                 axisDirection.z * axisDirection.z);
    if (len < 1e-12) {
        throw KernelError("The axis has no direction");
    }
    try {
        const gp_Ax1 axis(toPnt(axisOrigin), gp_Dir(axisDirection.x, axisDirection.y, axisDirection.z));
        const bool full = std::abs(angle) >= 2.0 * std::numbers::pi - 1e-9;
        TopTools_ListOfShape solids;
        for (const Shape& f : faces) {
            BRepPrimAPI_MakeRevol make =
                full ? BRepPrimAPI_MakeRevol(occt::native(f), axis) : BRepPrimAPI_MakeRevol(occt::native(f), axis, angle);
            make.Build();
            if (!make.IsDone()) {
                throw KernelError("The revolve failed; does the profile cross the axis?");
            }
            solids.Append(make.Shape());
        }
        if (solids.Size() == 1) {
            return occt::wrap(solids.First());
        }
        TopTools_ListOfShape args;
        args.Append(solids.First());
        TopTools_ListOfShape tools = solids;
        tools.RemoveFirst();
        BRepAlgoAPI_Fuse fuse;
        fuse.SetArguments(args);
        fuse.SetTools(tools);
        fuse.Build();
        if (!fuse.IsDone() || fuse.HasErrors()) {
            throw KernelError("The revolved profiles could not be merged");
        }
        return unifyFaces(occt::wrap(fuse.Shape()));
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The revolve failed: ") + e.GetMessageString());
    }
}

Shape translated(const Shape& shape, const Vec3& by) {
    gp_Trsf t;
    t.SetTranslation(gp_Vec(by.x, by.y, by.z));
    return occt::wrap(BRepBuilderAPI_Transform(occt::native(shape), t, true).Shape());
}

Shape rotated(const Shape& shape, Point3 axisOrigin, Vec3 axisDirection, double angle) {
    gp_Trsf t;
    t.SetRotation(gp_Ax1(toPnt(axisOrigin), gp_Dir(axisDirection.x, axisDirection.y, axisDirection.z)), angle);
    return occt::wrap(BRepBuilderAPI_Transform(occt::native(shape), t, true).Shape());
}

Shape fuseAll(const std::vector<Shape>& shapes) {
    if (shapes.empty()) {
        return {};
    }
    if (shapes.size() == 1) {
        return shapes.front();
    }
    TopTools_ListOfShape args;
    args.Append(occt::native(shapes.front()));
    TopTools_ListOfShape tools;
    for (std::size_t i = 1; i < shapes.size(); ++i) {
        tools.Append(occt::native(shapes[i]));
    }
    BRepAlgoAPI_Fuse fuse;
    fuse.SetArguments(args);
    fuse.SetTools(tools);
    fuse.Build();
    if (!fuse.IsDone() || fuse.HasErrors()) {
        throw KernelError("Could not merge the pieces");
    }
    return unifyFaces(occt::wrap(fuse.Shape()));
}

Shape holeTool(Point3 top, Vec3 direction, const HoleSpec& spec) {
    if (!(spec.diameter > 0.0) || !(spec.depth > 0.0)) {
        throw KernelError("The hole needs a diameter and a depth");
    }
    try {
        const gp_Dir down(direction.x, direction.y, direction.z);
        const gp_Vec step(down);
        // Start a hair above the face so the cut never leaves a skin on coplanar faces.
        const double lead = 1e-3;
        const gp_Pnt start = toPnt(top).Translated(-step * lead);
        std::vector<Shape> pieces;
        const double r = spec.diameter / 2.0;
        pieces.push_back(occt::wrap(BRepPrimAPI_MakeCylinder(gp_Ax2(start, down), r, spec.depth + lead).Shape()));
        if (spec.tipAngle > 0.0 && spec.tipAngle < 180.0) {
            const double tip = r / std::tan(spec.tipAngle * std::numbers::pi / 360.0);
            const gp_Pnt bottom = toPnt(top).Translated(step * spec.depth);
            pieces.push_back(occt::wrap(BRepPrimAPI_MakeCone(gp_Ax2(bottom, down), r, 0.0, tip).Shape()));
        }
        if (spec.boreDiameter > spec.diameter && spec.boreDepth > 0.0) {
            pieces.push_back(occt::wrap(
                BRepPrimAPI_MakeCylinder(gp_Ax2(start, down), spec.boreDiameter / 2.0, spec.boreDepth + lead).Shape()));
        }
        if (spec.sinkDiameter > spec.diameter && spec.sinkAngle > 0.0 && spec.sinkAngle < 180.0) {
            const double R = spec.sinkDiameter / 2.0;
            const double h = (R - r) / std::tan(spec.sinkAngle * std::numbers::pi / 360.0);
            // A short cylinder above the face, then the cone down to the hole's diameter.
            pieces.push_back(occt::wrap(BRepPrimAPI_MakeCylinder(gp_Ax2(start, down), R, lead).Shape()));
            pieces.push_back(occt::wrap(BRepPrimAPI_MakeCone(gp_Ax2(toPnt(top), down), R, r, h).Shape()));
        }
        return fuseAll(pieces);
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The hole could not be made: ") + e.GetMessageString());
    }
}

} // namespace fission::kernel
