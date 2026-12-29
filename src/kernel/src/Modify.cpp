#include "fission/kernel/Modify.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/Planar.h"
#include "fission/kernel/occt/Native.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <gp_Cone.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Torus.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <GCE2d_MakeSegment.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Lin2d.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepOffset_MakeOffset.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRep_Tool.hxx>
#include <Geom2d_Curve.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <BRepTools.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <gp_Pln.hxx>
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
#include <TopoDS_Shell.hxx>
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

std::optional<Point3> findVertex(const Shape& body, Point3 p, double tolerance) {
    const auto v = nearest(body, TopAbs_VERTEX, p, tolerance);
    if (!v) {
        return std::nullopt;
    }
    const gp_Pnt q = BRep_Tool::Pnt(TopoDS::Vertex(occt::native(*v)));
    return Point3{q.X(), q.Y(), q.Z()};
}

std::optional<Line3> lineOfEdge(const Shape& edge) {
    if (edge.isNull() || occt::native(edge).ShapeType() != TopAbs_EDGE) {
        return std::nullopt;
    }
    try {
        const BRepAdaptor_Curve curve(TopoDS::Edge(occt::native(edge)));
        if (curve.GetType() != GeomAbs_Line) {
            return std::nullopt;
        }
        const gp_Lin line = curve.Line();
        const gp_Pnt o = curve.Value(curve.FirstParameter());
        const gp_Dir d = line.Direction();
        return Line3{{o.X(), o.Y(), o.Z()}, {d.X(), d.Y(), d.Z()}};
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

std::optional<Line3> axisOfFace(const Shape& face) {
    if (face.isNull() || occt::native(face).ShapeType() != TopAbs_FACE) {
        return std::nullopt;
    }
    try {
        const BRepAdaptor_Surface surface(TopoDS::Face(occt::native(face)));
        gp_Ax1 axis;
        switch (surface.GetType()) {
        case GeomAbs_Cylinder:
            axis = surface.Cylinder().Axis();
            break;
        case GeomAbs_Cone:
            axis = surface.Cone().Axis();
            break;
        case GeomAbs_Torus:
            axis = surface.Torus().Axis();
            break;
        default:
            return std::nullopt;
        }
        const gp_Pnt o = axis.Location();
        const gp_Dir d = axis.Direction();
        return Line3{{o.X(), o.Y(), o.Z()}, {d.X(), d.Y(), d.Z()}};
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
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

std::vector<Shape> solidsOf(const Shape& shape) {
    std::vector<Shape> out;
    if (shape.isNull()) {
        return out;
    }
    for (TopExp_Explorer ex(occt::native(shape), TopAbs_SOLID); ex.More(); ex.Next()) {
        out.push_back(occt::wrap(ex.Current()));
    }
    return out;
}

std::optional<int> solidAt(const Shape& body, Point3 p, double tolerance) {
    const auto solids = solidsOf(body);
    const gp_Pnt pnt = toPnt(p);
    std::optional<int> found;
    double best = tolerance;
    for (std::size_t i = 0; i < solids.size(); ++i) {
        const double d = distance(occt::native(solids[i]), pnt);
        if (d <= best) {
            best = d;
            found = static_cast<int>(i);
        }
    }
    return found;
}

Point3 boxCentre(const Shape& shape) {
    if (shape.isNull()) {
        return {};
    }
    Bnd_Box box;
    BRepBndLib::Add(occt::native(shape), box);
    if (box.IsVoid()) {
        return {};
    }
    double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
    box.Get(x0, y0, z0, x1, y1, z1);
    return {(x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0};
}

Shape mirrored(const Shape& shape, Point3 origin, Vec3 normal) {
    if (std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z) < 1e-12) {
        throw KernelError("The mirror plane has no direction");
    }
    gp_Trsf t;
    t.SetMirror(gp_Ax2(toPnt(origin), gp_Dir(normal.x, normal.y, normal.z)));
    return occt::wrap(BRepBuilderAPI_Transform(occt::native(shape), t, true).Shape());
}

namespace {

// The outward normal of a planar face (its surface normal, flipped for reversed faces).
std::optional<gp_Dir> outwardNormal(const TopoDS_Face& face) {
    BRepAdaptor_Surface surface(face);
    if (surface.GetType() != GeomAbs_Plane) {
        return std::nullopt;
    }
    gp_Dir n = surface.Plane().Axis().Direction();
    if (face.Orientation() == TopAbs_REVERSED) {
        n.Reverse();
    }
    return n;
}

bool validSolid(const TopoDS_Shape& s) {
    if (s.IsNull()) {
        return false;
    }
    TopExp_Explorer ex(s, TopAbs_SOLID);
    if (!ex.More()) {
        return false;
    }
    GProp_GProps props;
    BRepGProp::VolumeProperties(s, props);
    return props.Mass() > 1e-9 && BRepCheck_Analyzer(s).IsValid();
}

// True offset: the faces move and their neighbours stretch to meet them.
TopoDS_Shape offsetBySurface(const TopoDS_Shape& solid, const std::vector<TopoDS_Shape>& faces, double distance) {
    BRepOffset_MakeOffset make;
    make.Initialize(solid, 0.0, 1e-4, BRepOffset_Skin, false, false, GeomAbs_Intersection, false);
    for (const TopoDS_Shape& f : faces) {
        make.SetOffsetOnFace(TopoDS::Face(f), distance);
    }
    make.MakeOffsetShape();
    if (!make.IsDone()) {
        return {};
    }
    TopoDS_Shape out = make.Shape();
    // The result can come back as a shell; close it into a solid if so.
    if (TopExp_Explorer(out, TopAbs_SOLID).More() == Standard_False) {
        return {};
    }
    return out;
}

// Fallback for flat faces: add (or cut) the slab the face sweeps through.
TopoDS_Shape offsetByPrism(const TopoDS_Shape& solid, const std::vector<TopoDS_Shape>& faces, double distance) {
    TopoDS_Shape result = solid;
    for (const TopoDS_Shape& f : faces) {
        const auto n = outwardNormal(TopoDS::Face(f));
        if (!n) {
            return {};
        }
        const gp_Vec sweep = gp_Vec(*n) * distance;
        const TopoDS_Shape slab = BRepPrimAPI_MakePrism(f, sweep).Shape();
        if (distance > 0.0) {
            BRepAlgoAPI_Fuse op(result, slab);
            if (!op.IsDone() || op.HasErrors()) {
                return {};
            }
            result = op.Shape();
        } else {
            BRepAlgoAPI_Cut op(result, slab);
            if (!op.IsDone() || op.HasErrors()) {
                return {};
            }
            result = op.Shape();
        }
    }
    return occt::native(unifyFaces(occt::wrap(result)));
}

// A big box covering the side of the plane through `origin` (normal `n`) from offset `from`
// to `to` along n; `reach` bounds everything else.
TopoDS_Shape slabBox(const gp_Pnt& origin, const gp_Dir& n, double from, double to, double reach) {
    const gp_Ax2 frame(origin.Translated(gp_Vec(n) * from), n);
    gp_Pnt corner = frame.Location().Translated(-gp_Vec(frame.XDirection()) * reach - gp_Vec(frame.YDirection()) * reach);
    const gp_Ax2 placed(corner, n, frame.XDirection());
    return BRepPrimAPI_MakeBox(placed, 2.0 * reach, 2.0 * reach, to - from).Shape();
}

// Whether `other` meets a flat face (outward normal `n`) smoothly along `edge`: its
// normal there is parallel to the face's, as a round's is.
bool smoothAlong(const TopoDS_Edge& edge, const TopoDS_Face& other, const gp_Dir& n) {
    double first = 0.0;
    double last = 0.0;
    const Handle(Geom2d_Curve) uv = BRep_Tool::CurveOnSurface(edge, other, first, last);
    if (uv.IsNull()) {
        return false;
    }
    const gp_Pnt2d mid = uv->Value((first + last) / 2.0);
    BRepAdaptor_Surface surface(other);
    BRepLProp_SLProps props(surface, mid.X(), mid.Y(), 1, 1e-7);
    if (!props.IsNormalDefined()) {
        return false;
    }
    return std::abs(std::abs(props.Normal().Dot(n)) - 1.0) < 1e-4;
}

// Stretch for a flat face on the outside of the solid whose edges are rounded: cut the solid
// below the rounds, move the top part, and fill (or close) the gap with the cut's prism.
// Keeps the rounds as they were, as Fusion does. Empty if it does not apply.
TopoDS_Shape offsetByStretch(const TopoDS_Shape& solid, const TopoDS_Face& face, double distance) {
    const auto n = outwardNormal(face);
    if (!n) {
        return {};
    }
    const gp_Pnt top = BRepAdaptor_Surface(face).Plane().Location();
    auto level = [&](const gp_Pnt& p) { return gp_Vec(top, p).Dot(gp_Vec(*n)); };
    Bnd_Box box;
    BRepBndLib::Add(solid, box);
    double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
    box.Get(x0, y0, z0, x1, y1, z1);
    const double reach = 4.0 * gp_Pnt(x0, y0, z0).Distance(gp_Pnt(x1, y1, z1)) + 10.0;
    // How deep the non-flat faces next to the face reach below it.
    TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
    TopExp::MapShapesAndAncestors(solid, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
    double depth = 0.0;
    for (TopExp_Explorer e(face, TopAbs_EDGE); e.More(); e.Next()) {
        const int i = edgeFaces.FindIndex(e.Current());
        if (i == 0) {
            continue;
        }
        for (const TopoDS_Shape& other : edgeFaces(i)) {
            if (other.IsSame(face) || BRepAdaptor_Surface(TopoDS::Face(other)).GetType() == GeomAbs_Plane ||
                !smoothAlong(TopoDS::Edge(e.Current()), TopoDS::Face(other), *n)) {
                continue;
            }
            Bnd_Box ob;
            BRepBndLib::Add(other, ob);
            double a0 = 0, b0 = 0, c0 = 0, a1 = 0, b1 = 0, c1 = 0;
            ob.Get(a0, b0, c0, a1, b1, c1);
            for (const gp_Pnt& p : {gp_Pnt(a0, b0, c0), gp_Pnt(a1, b0, c0), gp_Pnt(a0, b1, c0), gp_Pnt(a1, b1, c0),
                                    gp_Pnt(a0, b0, c1), gp_Pnt(a1, b0, c1), gp_Pnt(a0, b1, c1), gp_Pnt(a1, b1, c1)}) {
                depth = std::max(depth, -level(p));
            }
        }
    }
    if (depth <= 0.0) {
        return {}; // no rounds: the plain offset is exact
    }
    const double cut = -(depth * 1.05 + 1e-3); // the cut level, below the rounds
    if (distance < 0.0 && cut + distance < -reach / 4.0) {
        return {};
    }
    // Nothing may stick out past the face.
    BRepAlgoAPI_Common above(solid, slabBox(top, *n, 1e-6, reach, reach));
    if (above.IsDone() && !above.HasErrors()) {
        GProp_GProps props;
        BRepGProp::VolumeProperties(above.Shape(), props);
        if (props.Mass() > 1e-9) {
            return {};
        }
    }
    const TopoDS_Shape lowerBox = slabBox(top, *n, -reach, cut + std::min(distance, 0.0), reach);
    const TopoDS_Shape upperBox = slabBox(top, *n, cut, reach, reach);
    BRepAlgoAPI_Common lower(solid, lowerBox);
    BRepAlgoAPI_Common upper(solid, upperBox);
    if (!lower.IsDone() || lower.HasErrors() || !upper.IsDone() || upper.HasErrors()) {
        return {};
    }
    gp_Trsf move;
    move.SetTranslation(gp_Vec(*n) * distance);
    TopTools_ListOfShape pieces;
    pieces.Append(BRepBuilderAPI_Transform(upper.Shape(), move, true).Shape());
    if (distance > 0.0) {
        // The gap: the upper part's faces on the cut plane, swept up.
        for (TopExp_Explorer f(upper.Shape(), TopAbs_FACE); f.More(); f.Next()) {
            const TopoDS_Face& cf = TopoDS::Face(f.Current());
            BRepAdaptor_Surface surface(cf);
            if (surface.GetType() != GeomAbs_Plane ||
                std::abs(std::abs(surface.Plane().Axis().Direction().Dot(*n)) - 1.0) > 1e-9 ||
                std::abs(level(surface.Plane().Location()) - cut) > 1e-6) {
                continue;
            }
            pieces.Append(BRepPrimAPI_MakePrism(cf, gp_Vec(*n) * distance).Shape());
        }
    }
    TopTools_ListOfShape args;
    args.Append(lower.Shape());
    BRepAlgoAPI_Fuse fuse;
    fuse.SetArguments(args);
    fuse.SetTools(pieces);
    fuse.Build();
    if (!fuse.IsDone() || fuse.HasErrors()) {
        return {};
    }
    int solids = 0;
    for (TopExp_Explorer ex(fuse.Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
        ++solids;
    }
    if (solids != 1) {
        return {}; // the cut went somewhere it should not have
    }
    return occt::native(unifyFaces(occt::wrap(fuse.Shape())));
}

} // namespace

Shape offsetFaces(const Shape& body, const std::vector<Shape>& faces, double distance) {
    if (faces.empty()) {
        throw KernelError("No faces selected");
    }
    if (std::abs(distance) < 1e-9) {
        return body;
    }
    try {
        return perSolid(body, faces, TopAbs_FACE, [distance](const TopoDS_Shape& solid, const auto& mine) {
            TopoDS_Shape out;
            try {
                if (mine.size() == 1 && mine.front().ShapeType() == TopAbs_FACE) {
                    out = offsetByStretch(solid, TopoDS::Face(mine.front()), distance);
                }
                if (!validSolid(out)) {
                    out = offsetBySurface(solid, mine, distance);
                }
            } catch (const Standard_Failure&) {
                out.Nullify();
            }
            if (!validSolid(out)) {
                out = offsetByPrism(solid, mine, distance);
            }
            if (!validSolid(out)) {
                throw KernelError("The faces could not be moved that far");
            }
            return out;
        });
    } catch (const Standard_Failure&) {
        throw KernelError("The faces could not be moved that far");
    }
}

namespace {

TopoDS_Wire outerLoop(const Shape& face) {
    const TopoDS_Shape s = occt::native(face);
    if (s.ShapeType() != TopAbs_FACE) {
        throw KernelError("A loft section is not a profile");
    }
    return BRepTools::OuterWire(TopoDS::Face(s));
}

} // namespace

Shape loft(const std::vector<Shape>& faces, bool ruled) {
    if (faces.size() < 2) {
        throw KernelError("A loft needs at least two profiles");
    }
    try {
        BRepOffsetAPI_ThruSections make(true, ruled, 1e-6);
        make.CheckCompatibility(true); // line up the sections' seams
        for (const Shape& f : faces) {
            make.AddWire(outerLoop(f));
        }
        make.Build();
        if (!make.IsDone()) {
            throw KernelError("The loft could not be made");
        }
        return occt::wrap(make.Shape());
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The loft could not be made: ") + e.GetMessageString());
    }
}

Shape sweep(const Shape& profile, const std::vector<Shape>& pathEdges) {
    if (pathEdges.empty()) {
        throw KernelError("Pick a path to sweep along");
    }
    try {
        BRepBuilderAPI_MakeWire wire;
        for (const Shape& e : pathEdges) {
            wire.Add(TopoDS::Edge(occt::native(e)));
            if (!wire.IsDone()) {
                throw KernelError("The path's curves do not join up end to end");
            }
        }
        BRepOffsetAPI_MakePipe make(wire.Wire(), occt::native(profile), GeomFill_IsCorrectedFrenet);
        make.Build();
        if (!make.IsDone()) {
            throw KernelError("The sweep could not be made");
        }
        TopoDS_Shape out = make.Shape();
        GProp_GProps props;
        BRepGProp::VolumeProperties(out, props);
        if (std::abs(props.Mass()) < 1e-9) {
            throw KernelError("The sweep has no volume; is the profile across the path?");
        }
        return occt::wrap(out);
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The sweep could not be made: ") + e.GetMessageString());
    }
}

Shape scaled(const Shape& shape, Point3 centre, double factor) {
    if (!(std::abs(factor) > 1e-9)) {
        throw KernelError("The scale must not be zero");
    }
    gp_Trsf t;
    t.SetScale(toPnt(centre), factor);
    return occt::wrap(BRepBuilderAPI_Transform(occt::native(shape), t, true).Shape());
}

std::vector<Shape> splitByPlane(const Shape& solid, Point3 origin, Vec3 normal) {
    try {
        Bnd_Box box;
        BRepBndLib::Add(occt::native(solid), box);
        double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
        box.Get(x0, y0, z0, x1, y1, z1);
        const double reach = 2.0 * gp_Pnt(x0, y0, z0).Distance(gp_Pnt(x1, y1, z1)) + 10.0;
        // A square of the plane big enough to cover the solid, centred on the solid's middle
        // (projected onto the plane), wherever the plane's own origin is.
        const gp_Dir n(normal.x, normal.y, normal.z);
        const gp_Pnt middle((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0);
        const gp_Pnt o = toPnt(origin);
        const gp_Pnt centre = middle.Translated(-gp_Vec(n) * gp_Vec(o, middle).Dot(gp_Vec(n)));
        const gp_Pln plane(centre, n);
        const TopoDS_Face cutter = BRepBuilderAPI_MakeFace(plane, -reach, reach, -reach, reach).Face();
        BRepAlgoAPI_Splitter splitter;
        TopTools_ListOfShape args;
        args.Append(occt::native(solid));
        TopTools_ListOfShape tools;
        tools.Append(cutter);
        splitter.SetArguments(args);
        splitter.SetTools(tools);
        splitter.Build();
        if (!splitter.IsDone() || splitter.HasErrors()) {
            throw KernelError("The body could not be split");
        }
        std::vector<Shape> pieces;
        for (TopExp_Explorer ex(splitter.Shape(), TopAbs_SOLID); ex.More(); ex.Next()) {
            pieces.push_back(occt::wrap(ex.Current()));
        }
        return pieces;
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The body could not be split: ") + e.GetMessageString());
    }
}

Shape draft(const Shape& body, const std::vector<Shape>& faces, Point3 origin, Vec3 normal, double angle) {
    if (faces.empty()) {
        throw KernelError("No faces selected");
    }
    if (std::abs(angle) >= std::numbers::pi / 2.0) {
        throw KernelError("The draft angle must be less than 90 degrees");
    }
    try {
        const gp_Dir pull(normal.x, normal.y, normal.z);
        const gp_Pln neutral(toPnt(origin), pull);
        return perSolid(body, faces, TopAbs_FACE, [&](const TopoDS_Shape& solid, const auto& mine) {
            BRepOffsetAPI_DraftAngle make(solid);
            for (const TopoDS_Shape& f : mine) {
                make.Add(TopoDS::Face(f), pull, angle, neutral);
                if (!make.AddDone()) {
                    throw KernelError("A face cannot be drafted from that plane (is it parallel to the pull?)");
                }
            }
            make.Build();
            if (!make.IsDone()) {
                throw KernelError("The draft could not be made");
            }
            return make.Shape();
        });
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The draft could not be made: ") + e.GetMessageString());
    }
}

namespace {

TopoDS_Wire wireOf(const std::vector<Shape>& edges) {
    BRepBuilderAPI_MakeWire wire;
    for (const Shape& e : edges) {
        wire.Add(TopoDS::Edge(occt::native(e)));
        if (!wire.IsDone()) {
            throw KernelError("The path's curves do not join up end to end");
        }
    }
    return wire.Wire();
}

// A flat ring (or disc, inner 0) of circles around `centre` facing `normal`.
TopoDS_Face roundSection(const gp_Pnt& centre, const gp_Dir& normal, double outer, double inner) {
    const gp_Ax2 ax(centre, normal);
    BRepBuilderAPI_MakeFace face(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(ax, outer))).Wire());
    if (inner > 0.0) {
        TopoDS_Wire hole = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(ax, inner))).Wire();
        hole.Reverse();
        face.Add(hole);
    }
    return face.Face();
}

} // namespace

Shape pipe(const std::vector<Shape>& pathEdges, double diameter, double wall) {
    if (pathEdges.empty()) {
        throw KernelError("Pick a path");
    }
    if (!(diameter > 0.0)) {
        throw KernelError("The diameter must be more than zero");
    }
    if (wall > 0.0 && wall * 2.0 >= diameter) {
        throw KernelError("The wall is too thick for the diameter");
    }
    try {
        const TopoDS_Wire spine = wireOf(pathEdges);
        // The section sits at the start of the path, square to it.
        BRepTools_WireExplorer first(spine);
        BRepAdaptor_Curve c(first.Current());
        const bool reversed = first.Current().Orientation() == TopAbs_REVERSED;
        gp_Pnt p;
        gp_Vec t;
        c.D1(reversed ? c.LastParameter() : c.FirstParameter(), p, t);
        if (reversed) {
            t.Reverse();
        }
        const double r = diameter / 2.0;
        const TopoDS_Face section = roundSection(p, gp_Dir(t), r, wall > 0.0 ? r - wall : 0.0);
        BRepOffsetAPI_MakePipe make(spine, section, GeomFill_IsCorrectedFrenet);
        make.Build();
        if (!make.IsDone()) {
            throw KernelError("The pipe could not be made");
        }
        return occt::wrap(make.Shape());
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The pipe could not be made: ") + e.GetMessageString());
    }
}

Shape coil(Point3 centre, Vec3 axis, double radius, double height, double turns, double section) {
    if (!(radius > 0.0) || !(turns > 0.0) || !(section > 0.0)) {
        throw KernelError("The coil needs a diameter, revolutions and a section size");
    }
    if (section / 2.0 >= radius) {
        throw KernelError("The section is too big for the coil's diameter");
    }
    const double pitch = height / turns;
    if (std::abs(pitch) < section * 1.0001) {
        throw KernelError("The turns would overlap: make it taller or the section smaller");
    }
    try {
        const gp_Ax3 frame(toPnt(centre), gp_Dir(axis.x, axis.y, axis.z));
        // The helix: a straight line on the unrolled cylinder.
        Handle(Geom_CylindricalSurface) cylinder = new Geom_CylindricalSurface(frame, radius);
        const double turn = 2.0 * std::numbers::pi;
        const gp_Lin2d line(gp_Pnt2d(0.0, 0.0), gp_Dir2d(turn, pitch));
        const double length = turns * std::hypot(turn, pitch);
        Handle(Geom2d_TrimmedCurve) segment = GCE2d_MakeSegment(line, 0.0, length).Value();
        TopoDS_Edge helix = BRepBuilderAPI_MakeEdge(segment, cylinder).Edge();
        BRepLib::BuildCurves3d(helix);
        const TopoDS_Wire spine = BRepBuilderAPI_MakeWire(helix).Wire();
        // The section: a circle across the helix at its start, in the plane of the axis.
        const gp_Pnt start = frame.Location().Translated(gp_Vec(frame.XDirection()) * radius);
        const gp_Dir across = frame.YDirection(); // the helix starts heading round the axis
        gp_Vec tangent = gp_Vec(across) * (turn * radius) + gp_Vec(frame.Direction()) * pitch;
        const TopoDS_Face circle = roundSection(start, gp_Dir(tangent), section / 2.0, 0.0);
        BRepOffsetAPI_MakePipeShell make(spine);
        make.SetMode(frame.Direction()); // keep the section upright: no twist
        make.Add(BRepBuilderAPI_MakeWire(BRepTools::OuterWire(circle)).Wire());
        make.Build();
        if (!make.IsDone() || !make.MakeSolid()) {
            throw KernelError("The coil could not be made");
        }
        return occt::wrap(make.Shape());
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The coil could not be made: ") + e.GetMessageString());
    }
}

std::optional<CylinderFace> cylinderOf(const Shape& face) {
    const TopoDS_Shape& s = occt::native(face);
    if (s.IsNull() || s.ShapeType() != TopAbs_FACE) {
        return std::nullopt;
    }
    try {
        const TopoDS_Face f = TopoDS::Face(s);
        BRepAdaptor_Surface surface(f);
        if (surface.GetType() != GeomAbs_Cylinder) {
            return std::nullopt;
        }
        double u0 = 0.0;
        double u1 = 0.0;
        double v0 = 0.0;
        double v1 = 0.0;
        BRepTools::UVBounds(f, u0, u1, v0, v1);
        if (u1 - u0 < 2.0 * std::numbers::pi - 1e-6 || !(v1 - v0 > 1e-6)) {
            return std::nullopt; // only whole cylinders are threaded
        }
        const gp_Cylinder cyl = surface.Cylinder();
        const gp_Ax1 axis = cyl.Axis();
        const gp_Pnt base = axis.Location().Translated(gp_Vec(axis.Direction()) * v0);
        // Outward normal against the radial direction: a shaft's points away from the axis.
        BRepLProp_SLProps props(surface, 0.5 * (u0 + u1), 0.5 * (v0 + v1), 1, 1e-7);
        gp_Dir normal = props.Normal();
        if (f.Orientation() == TopAbs_REVERSED) {
            normal.Reverse();
        }
        const gp_Pnt on = props.Value();
        const gp_Pnt foot = axis.Location().Translated(
            gp_Vec(axis.Direction()) * gp_Vec(axis.Location(), on).Dot(gp_Vec(axis.Direction())));
        const gp_Vec radial(foot, on);
        CylinderFace c;
        c.base = {base.X(), base.Y(), base.Z()};
        c.axis = {axis.Direction().X(), axis.Direction().Y(), axis.Direction().Z()};
        c.radius = cyl.Radius();
        c.length = v1 - v0;
        c.external = radial.Dot(gp_Vec(normal)) > 0.0;
        return c;
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

double isoCoarsePitch(double diameter) {
    static constexpr std::pair<double, double> sizes[] = {
        {1.0, 0.25}, {1.2, 0.25}, {1.6, 0.35}, {2.0, 0.4},  {2.5, 0.45}, {3.0, 0.5},  {4.0, 0.7},
        {5.0, 0.8},  {6.0, 1.0},  {8.0, 1.25}, {10.0, 1.5}, {12.0, 1.75}, {14.0, 2.0}, {16.0, 2.0},
        {20.0, 2.5}, {24.0, 3.0}, {30.0, 3.5}, {36.0, 4.0}, {42.0, 4.5}, {48.0, 5.0}, {56.0, 5.5},
        {64.0, 6.0}};
    double best = sizes[0].second;
    double bestGap = 1e300;
    for (const auto& [d, p] : sizes) {
        if (std::abs(d - diameter) < bestGap) {
            bestGap = std::abs(d - diameter);
            best = p;
        }
    }
    return best;
}

Shape thread(const Shape& body, const Shape& face, double pitch, double length, Point3 start) {
    const auto cyl = cylinderOf(face);
    if (!cyl) {
        throw KernelError("Pick a whole cylindrical face");
    }
    if (!(pitch > 0.0)) {
        throw KernelError("The pitch must be more than zero");
    }
    const double R = cyl->radius;
    // ISO basic profile depths (H = 0.866 pitch): 17/24 H on a shaft, 5/8 H in a hole.
    const double depth = cyl->external ? 0.6134 * pitch : 0.5413 * pitch;
    if (cyl->external && depth >= R * 0.9) {
        throw KernelError("The pitch is too coarse for this diameter");
    }
    gp_Pnt base = toPnt(cyl->base);
    gp_Dir dir(cyl->axis.x, cyl->axis.y, cyl->axis.z);
    double span = cyl->length;
    if (length > 0.0 && length < span) {
        // Thread from the end nearest `start`.
        const gp_Pnt top = base.Translated(gp_Vec(dir) * span);
        if (toPnt(start).Distance(top) < toPnt(start).Distance(base)) {
            base = top;
            dir.Reverse();
        }
        span = length;
    }
    try {
        // A helix a turn longer at each end, so the thread runs fully out of both ends.
        const gp_Ax3 frame(base.Translated(-gp_Vec(dir) * pitch), dir);
        Handle(Geom_CylindricalSurface) surface = new Geom_CylindricalSurface(frame, R);
        const double turn = 2.0 * std::numbers::pi;
        const double turns = span / pitch + 2.0;
        // gp_Ax3 is right-handed, so the helix is right-hand whichever way `dir` points.
        // Half a turn per edge: one long helical sweep face defeats the booleans.
        const gp_Lin2d line(gp_Pnt2d(0.0, 0.0), gp_Dir2d(turn, pitch));
        const double perTurn = std::hypot(turn, pitch);
        const int pieces = static_cast<int>(std::ceil(turns * 2.0));
        BRepBuilderAPI_MakeWire wire;
        for (int k = 0; k < pieces; ++k) {
            const double t0 = perTurn * turns * k / pieces;
            const double t1 = perTurn * turns * (k + 1) / pieces;
            Handle(Geom2d_TrimmedCurve) segment = GCE2d_MakeSegment(line, t0, t1).Value();
            TopoDS_Edge helix = BRepBuilderAPI_MakeEdge(segment, surface).Edge();
            BRepLib::BuildCurves3d(helix);
            wire.Add(helix);
        }
        const TopoDS_Wire spine = wire.Wire();

        // The V section in the plane through the axis at the helix start: wide just outside
        // the surface (clear of it), its flat tip `depth` into the material.
        const double clear = 0.1 * pitch;
        const double sideIn = cyl->external ? -1.0 : 1.0; // towards the material
        const double tan30 = std::tan(std::numbers::pi / 6.0);
        const double tipHalf = pitch / 16.0;
        const double baseHalf = tipHalf + (depth + clear) * tan30;
        const gp_Pnt origin = frame.Location();
        const gp_Vec radial(frame.XDirection());
        const gp_Vec along(frame.Direction());
        auto at = [&](double r, double z) { return origin.Translated(radial * r + along * z); };
        const double rBase = R - sideIn * clear;
        const double rTip = R + sideIn * depth;
        BRepBuilderAPI_MakePolygon poly;
        poly.Add(at(rBase, -baseHalf));
        poly.Add(at(rTip, -tipHalf));
        poly.Add(at(rTip, tipHalf));
        poly.Add(at(rBase, baseHalf));
        poly.Close();
        BRepOffsetAPI_MakePipeShell make(spine);
        make.SetMode(frame.Direction());
        make.Add(poly.Wire());
        make.Build();
        if (!make.IsDone() || !make.MakeSolid()) {
            throw KernelError("The thread could not be made");
        }
        // Only the threaded length: clip the sweep to a cylinder over it. Where an end of
        // the face opens onto air the band runs on past it (the thread runs out there and
        // no face lies flush with the clip); against a shoulder it stops exactly.
        const double outer = R + depth + clear + 1.0;
        BRepClass3d_SolidClassifier inside(occt::native(body));
        auto openBeyond = [&](const gp_Pnt& end, const gp_Vec& out) {
            const gp_Pnt probe = end.Translated(out * (0.5 * pitch) + radial * (R + sideIn * 0.5 * depth));
            inside.Perform(probe, 1e-7);
            return inside.State() == TopAbs_OUT;
        };
        const double below = openBeyond(base, -gp_Vec(dir)) ? pitch : 0.0;
        const double above = openBeyond(base.Translated(gp_Vec(dir) * span), gp_Vec(dir)) ? pitch : 0.0;
        const TopoDS_Shape band =
            BRepPrimAPI_MakeCylinder(gp_Ax2(base.Translated(-gp_Vec(dir) * below), dir), outer, span + below + above)
                .Shape();
        BRepAlgoAPI_Common clip(make.Shape(), band);
        if (!clip.IsDone() || clip.HasErrors()) {
            throw KernelError("The thread could not be trimmed to the face");
        }
        TopTools_ListOfShape args;
        args.Append(occt::native(body));
        TopTools_ListOfShape tools;
        tools.Append(clip.Shape());
        BRepAlgoAPI_Cut cut;
        cut.SetArguments(args);
        cut.SetTools(tools);
        // The trimmed ends lie on the face's end planes: a little fuzz keeps them cutting.
        cut.SetFuzzyValue(1e-5);
        cut.Build();
        if (!cut.IsDone() || cut.HasErrors()) {
            throw KernelError("The thread could not be cut");
        }
        return occt::wrap(cut.Shape());
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("The thread could not be made: ") + e.GetMessageString());
    }
}

namespace {

// Faces grouped into patches that share edges.
std::vector<std::vector<TopoDS_Face>> connectedPatches(const std::vector<Shape>& faces) {
    std::vector<TopoDS_Face> all;
    for (const Shape& f : faces) {
        const TopoDS_Shape s = occt::native(f);
        if (s.IsNull() || s.ShapeType() != TopAbs_FACE) {
            throw KernelError("Only faces can be thickened");
        }
        all.push_back(TopoDS::Face(s));
    }
    std::vector<int> group(all.size(), -1);
    std::vector<std::vector<TopoDS_Face>> patches;
    for (std::size_t seed = 0; seed < all.size(); ++seed) {
        if (group[seed] >= 0) {
            continue;
        }
        const int g = static_cast<int>(patches.size());
        patches.emplace_back();
        std::vector<std::size_t> todo{seed};
        group[seed] = g;
        while (!todo.empty()) {
            const std::size_t i = todo.back();
            todo.pop_back();
            patches[static_cast<std::size_t>(g)].push_back(all[i]);
            TopTools_IndexedMapOfShape edges;
            TopExp::MapShapes(all[i], TopAbs_EDGE, edges);
            for (std::size_t j = 0; j < all.size(); ++j) {
                if (group[j] >= 0) {
                    continue;
                }
                for (TopExp_Explorer ex(all[j], TopAbs_EDGE); ex.More(); ex.Next()) {
                    if (edges.Contains(ex.Current())) {
                        group[j] = g;
                        todo.push_back(j);
                        break;
                    }
                }
            }
        }
    }
    return patches;
}

// One side of a thickened patch: the solid between the faces and their offset by `by`.
TopoDS_Shape thickenSide(const std::vector<TopoDS_Face>& patch, double by) {
    BRep_Builder builder;
    TopoDS_Shell shell;
    builder.MakeShell(shell);
    for (const TopoDS_Face& f : patch) {
        builder.Add(shell, f);
    }
    TopoDS_Shape out;
    try {
        BRepOffset_MakeOffset make;
        make.Initialize(shell, by, 1e-4, BRepOffset_Skin, false, false, GeomAbs_Intersection, true);
        make.MakeOffsetShape();
        if (make.IsDone()) {
            out = make.Shape();
        }
    } catch (const Standard_Failure&) {
        out.Nullify();
    }
    if (validSolid(out)) {
        return out;
    }
    // Flat faces can always be swept straight along their normals.
    std::vector<Shape> slabs;
    for (const TopoDS_Face& f : patch) {
        const auto n = outwardNormal(f);
        if (!n) {
            throw KernelError("The faces could not be thickened that much");
        }
        slabs.push_back(occt::wrap(BRepPrimAPI_MakePrism(f, gp_Vec(*n) * by).Shape()));
    }
    return occt::native(fuseAll(slabs));
}

} // namespace

Shape thicken(const std::vector<Shape>& faces, double thickness, bool symmetric) {
    if (faces.empty()) {
        throw KernelError("No faces selected");
    }
    if (std::abs(thickness) < 1e-6) {
        throw KernelError("The thickness must not be zero");
    }
    std::vector<Shape> solids;
    for (const auto& patch : connectedPatches(faces)) {
        if (symmetric) {
            solids.push_back(fuseAll({occt::wrap(thickenSide(patch, thickness / 2.0)),
                                      occt::wrap(thickenSide(patch, -thickness / 2.0))}));
        } else {
            solids.push_back(occt::wrap(thickenSide(patch, thickness)));
        }
    }
    return fuseAll(solids);
}

namespace {

gp_Vec toVec(Vec3 v) { return {v.x, v.y, v.z}; }

// The solid of `pieces` containing `inside`, if any.
std::optional<TopoDS_Shape> pieceAt(const TopoDS_Shape& pieces, const gp_Pnt& inside) {
    for (TopExp_Explorer ex(pieces, TopAbs_SOLID); ex.More(); ex.Next()) {
        BRepClass3d_SolidClassifier c(ex.Current(), inside, 1e-6);
        if (c.State() == TopAbs_IN || c.State() == TopAbs_ON) {
            return ex.Current();
        }
    }
    return std::nullopt;
}

TopoDS_Shape cutShape(const TopoDS_Shape& a, const TopoDS_Shape& body) {
    // Only the solids near the slab matter; the rest of the body could be slow to cut.
    Bnd_Box slabBox;
    BRepBndLib::Add(a, slabBox);
    TopTools_ListOfShape near;
    for (TopExp_Explorer ex(body, TopAbs_SOLID); ex.More(); ex.Next()) {
        Bnd_Box box;
        BRepBndLib::Add(ex.Current(), box);
        if (!box.IsOut(slabBox)) {
            near.Append(ex.Current());
        }
    }
    if (near.IsEmpty()) {
        return a;
    }
    TopTools_ListOfShape args;
    args.Append(a);
    BRepAlgoAPI_Cut op;
    op.SetArguments(args);
    op.SetTools(near);
    op.Build();
    if (!op.IsDone() || op.HasErrors()) {
        throw KernelError("The rib or web could not be fitted to the body");
    }
    return op.Shape();
}

double reach(const Shape& body) {
    Bnd_Box box;
    BRepBndLib::Add(occt::native(body), box);
    return box.IsVoid() ? 100.0 : 4.0 * std::sqrt(box.SquareExtent()) + 10.0;
}

} // namespace

Shape rib(const Shape& body, const Plane& plane, const PlanarCurve& curve, double thickness, bool symmetric) {
    if (body.isNull()) {
        throw KernelError("A rib needs a body to meet");
    }
    if (std::abs(thickness) < 1e-6) {
        throw KernelError("The thickness must not be zero");
    }
    double ax = curve.x0;
    double ay = curve.y0;
    double bx = curve.x1;
    double by = curve.y1;
    if (curve.kind != PlanarCurve::Kind::Line && curve.kind != PlanarCurve::Kind::Arc) {
        throw KernelError("A rib is drawn from a line or an arc");
    }
    const double chord = std::hypot(bx - ax, by - ay);
    if (chord < 1e-9) {
        throw KernelError("The rib curve has no length");
    }
    const double L = reach(body);
    const Vec3 xd = plane.xDir;
    const Vec3 yd = plane.yDir();
    const gp_Vec n = toVec(plane.normal);
    // Square to the chord, in the plane.
    const double mu = -(by - ay) / chord;
    const double mv = (bx - ax) / chord;
    const gp_Vec m(mu * xd.x + mv * yd.x, mu * xd.y + mv * yd.y, mu * xd.z + mv * yd.z);
    const TopoDS_Shape edge = occt::native(makeEdge(plane, curve));
    const gp_Pnt mid = toPnt(edgeMidpoint(occt::wrap(edge)));
    const double lo = symmetric ? -std::abs(thickness) / 2.0 : std::min(0.0, thickness);
    const double hi = symmetric ? std::abs(thickness) / 2.0 : std::max(0.0, thickness);
    std::optional<TopoDS_Shape> best;
    double bestVolume = 0.0;
    try {
        for (const double side : {1.0, -1.0}) {
            const TopoDS_Shape sheet = BRepPrimAPI_MakePrism(edge, m * (side * L)).Shape();
            TopoDS_Shape slab = BRepPrimAPI_MakePrism(sheet, n * (hi - lo)).Shape();
            gp_Trsf shift;
            shift.SetTranslation(n * lo);
            slab = BRepBuilderAPI_Transform(slab, shift, true).Shape();
            const TopoDS_Shape pieces = cutShape(slab, occt::native(body));
            const gp_Pnt inside = mid.Translated(m * (side * 1e-3) + n * ((lo + hi) / 2.0));
            const auto piece = pieceAt(pieces, inside);
            if (!piece) {
                continue;
            }
            // A piece that runs out to the far end never met the body.
            const gp_Pnt far = mid.Translated(m * (side * (L - 1e-3)) + n * ((lo + hi) / 2.0));
            if (pieceAt(*piece, far)) {
                continue;
            }
            GProp_GProps props;
            BRepGProp::VolumeProperties(*piece, props);
            if (props.Mass() > 1e-9 && (!best || props.Mass() < bestVolume)) {
                best = *piece;
                bestVolume = props.Mass();
            }
        }
    } catch (const Standard_Failure&) {
        throw KernelError("The rib could not be fitted to the body");
    }
    if (!best) {
        throw KernelError("The rib curve must face the body: nothing to fill between them");
    }
    return occt::wrap(*best);
}

Shape web(const Shape& body, const Plane& plane, const std::vector<PlanarCurve>& curves, double thickness,
          double depth) {
    if (body.isNull()) {
        throw KernelError("A web needs a body to meet");
    }
    if (curves.empty()) {
        throw KernelError("No curves selected");
    }
    if (!(thickness > 0.0)) {
        throw KernelError("The thickness must be more than zero");
    }
    if (std::abs(depth) < 1e-6) {
        throw KernelError("The depth must not be zero");
    }
    const double L = reach(body);
    const double h = thickness / 2.0;
    const Vec3 dir = depth > 0.0 ? plane.normal : Vec3{-plane.normal.x, -plane.normal.y, -plane.normal.z};
    const gp_Vec along = toVec(dir) * std::abs(depth);
    auto joined = [&](double u, double v, std::size_t self) {
        for (std::size_t k = 0; k < curves.size(); ++k) {
            if (k == self) {
                continue;
            }
            const PlanarCurve& c = curves[k];
            if (std::hypot(c.x0 - u, c.y0 - v) < 1e-6 || std::hypot(c.x1 - u, c.y1 - v) < 1e-6) {
                return true;
            }
        }
        return false;
    };
    // The thick outline of a curve, its ends stretched by `s0` and `s1`.
    auto band = [&](const PlanarCurve& c, double s0, double s1) {
        std::vector<PlanarCurve> loop;
        auto line = [](double x0, double y0, double x1, double y1) {
            PlanarCurve l;
            l.x0 = x0;
            l.y0 = y0;
            l.x1 = x1;
            l.y1 = y1;
            return l;
        };
        if (c.kind == PlanarCurve::Kind::Line) {
            const double len = std::hypot(c.x1 - c.x0, c.y1 - c.y0);
            const double tx = (c.x1 - c.x0) / len;
            const double ty = (c.y1 - c.y0) / len;
            const double ax = c.x0 - tx * s0;
            const double ay = c.y0 - ty * s0;
            const double bx = c.x1 + tx * s1;
            const double by = c.y1 + ty * s1;
            const double nx = -ty * h;
            const double ny = tx * h;
            loop = {line(ax + nx, ay + ny, bx + nx, by + ny), line(bx + nx, by + ny, bx - nx, by - ny),
                    line(bx - nx, by - ny, ax - nx, ay - ny), line(ax - nx, ay - ny, ax + nx, ay + ny)};
        } else if (c.kind == PlanarCurve::Kind::Arc) {
            if (c.r <= h) {
                throw KernelError("The web is thicker than an arc's diameter");
            }
            auto at = [&](double x, double y, double r) {
                const double d = std::hypot(x - c.cx, y - c.cy);
                return std::array<double, 2>{c.cx + (x - c.cx) * r / d, c.cy + (y - c.cy) * r / d};
            };
            const auto o0 = at(c.x0, c.y0, c.r + h);
            const auto o1 = at(c.x1, c.y1, c.r + h);
            const auto i0 = at(c.x0, c.y0, c.r - h);
            const auto i1 = at(c.x1, c.y1, c.r - h);
            PlanarCurve outer = c;
            outer.r = c.r + h;
            outer.x0 = o0[0];
            outer.y0 = o0[1];
            outer.x1 = o1[0];
            outer.y1 = o1[1];
            PlanarCurve inner = outer;
            inner.r = c.r - h;
            inner.x0 = i0[0];
            inner.y0 = i0[1];
            inner.x1 = i1[0];
            inner.y1 = i1[1];
            loop = {outer, inner, line(o0[0], o0[1], i0[0], i0[1]), line(o1[0], o1[1], i1[0], i1[1])};
        } else {
            throw KernelError("A web is drawn from lines and arcs");
        }
        const auto profiles = buildProfiles(plane, loop);
        if (profiles.empty()) {
            throw KernelError("A web curve is too short for its thickness");
        }
        std::vector<Shape> faces;
        for (const Profile& p : profiles) {
            faces.push_back(p.face);
        }
        return occt::native(extrude(faces, dir, 0.0, std::abs(depth)));
    };
    std::vector<Shape> parts;
    try {
        for (std::size_t k = 0; k < curves.size(); ++k) {
            const PlanarCurve& c = curves[k];
            const gp_Pnt mid = toPnt(edgeMidpoint(makeEdge(plane, c))).Translated(along * 0.5);
            const bool line = c.kind == PlanarCurve::Kind::Line;
            double s0 = line && !joined(c.x0, c.y0, k) ? L : 0.0;
            double s1 = line && !joined(c.x1, c.y1, k) ? L : 0.0;
            std::optional<TopoDS_Shape> piece;
            for (int attempt = 0; attempt < 3; ++attempt) {
                piece = pieceAt(cutShape(band(c, s0, s1), occt::native(body)), mid);
                if (!piece || (s0 == 0.0 && s1 == 0.0)) {
                    break;
                }
                // An end stretched out to nothing stays where it was drawn.
                const double len = std::hypot(c.x1 - c.x0, c.y1 - c.y0);
                const double tx = (c.x1 - c.x0) / len;
                const double ty = (c.y1 - c.y0) / len;
                auto reaches = [&](double u, double v) {
                    const Point3 w = plane.toWorld(u, v);
                    return pieceAt(*piece, toPnt(w).Translated(along * 0.5)).has_value();
                };
                const bool free0 = s0 > 0.0 && reaches(c.x0 - tx * (s0 - 1e-3), c.y0 - ty * (s0 - 1e-3));
                const bool free1 = s1 > 0.0 && reaches(c.x1 + tx * (s1 - 1e-3), c.y1 + ty * (s1 - 1e-3));
                if (!free0 && !free1) {
                    break;
                }
                s0 = free0 ? 0.0 : s0;
                s1 = free1 ? 0.0 : s1;
            }
            if (!piece) {
                throw KernelError("A web curve lies inside the body");
            }
            parts.push_back(occt::wrap(*piece));
        }
    } catch (const Standard_Failure&) {
        throw KernelError("The web could not be fitted to the body");
    }
    return fuseAll(parts);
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
