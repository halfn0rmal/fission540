#include "fission/kernel/Planar.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/occt/Native.h"

#include <BOPAlgo_Builder.hxx>
#include <BOPAlgo_BuilderFace.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <GProp_GProps.hxx>
#include <Poly_Triangulation.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Elips.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <GeomAPI_Interpolate.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepOffsetAPI_MakeOffset.hxx>
#include <BRep_Builder.hxx>
#include <LocOpe_DPrism.hxx>
#include <ShapeFix_Face.hxx>
#include <gp_Pln.hxx>
#include <TColgp_HArray1OfPnt.hxx>

#include <cmath>
#include <map>
#include <numbers>

namespace fission::kernel {
namespace {

constexpr double kTolerance = 1e-7;

gp_Pnt toPnt(const Point3& p) { return {p.x, p.y, p.z}; }
gp_Dir toDir(const Vec3& v) { return {v.x, v.y, v.z}; }

gp_Ax3 frame(const Plane& plane) { return {toPnt(plane.origin), toDir(plane.normal), toDir(plane.xDir)}; }

TopoDS_Edge edgeFor(const Plane& plane, const PlanarCurve& c) {
    switch (c.kind) {
    case PlanarCurve::Kind::Line: {
        const gp_Pnt a = toPnt(plane.toWorld(c.x0, c.y0));
        const gp_Pnt b = toPnt(plane.toWorld(c.x1, c.y1));
        if (a.Distance(b) < kTolerance) {
            return {};
        }
        return BRepBuilderAPI_MakeEdge(a, b).Edge();
    }
    case PlanarCurve::Kind::Circle:
    case PlanarCurve::Kind::Arc: {
        if (c.r < kTolerance) {
            return {};
        }
        const gp_Ax2 axis(toPnt(plane.toWorld(c.cx, c.cy)), toDir(plane.normal), toDir(plane.xDir));
        const gp_Circ circle(axis, c.r);
        if (c.kind == PlanarCurve::Kind::Circle) {
            return BRepBuilderAPI_MakeEdge(circle).Edge();
        }
        double a0 = std::atan2(c.y0 - c.cy, c.x0 - c.cx);
        double a1 = std::atan2(c.y1 - c.cy, c.x1 - c.cx);
        while (a1 <= a0 + 1e-12) {
            a1 += 2.0 * std::numbers::pi;
        }
        return BRepBuilderAPI_MakeEdge(circle, a0, a1).Edge();
    }
    case PlanarCurve::Kind::Spline: {
        // Drop repeated points: the interpolation needs distinct ones.
        std::vector<gp_Pnt> pts;
        for (const auto& uv : c.points) {
            const gp_Pnt p = toPnt(plane.toWorld(uv[0], uv[1]));
            if (pts.empty() || pts.back().Distance(p) > kTolerance) {
                pts.push_back(p);
            }
        }
        if (c.closed && pts.size() > 1 && pts.back().Distance(pts.front()) < kTolerance) {
            pts.pop_back();
        }
        if (pts.size() < (c.closed ? 3U : 2U)) {
            return {};
        }
        Handle(TColgp_HArray1OfPnt) array = new TColgp_HArray1OfPnt(1, static_cast<int>(pts.size()));
        for (std::size_t i = 0; i < pts.size(); ++i) {
            array->SetValue(static_cast<int>(i) + 1, pts[i]);
        }
        GeomAPI_Interpolate interpolate(array, c.closed, kTolerance);
        interpolate.Perform();
        if (!interpolate.IsDone()) {
            return {};
        }
        return BRepBuilderAPI_MakeEdge(interpolate.Curve()).Edge();
    }
    case PlanarCurve::Kind::Ellipse:
    case PlanarCurve::Kind::EllipticalArc: {
        const bool whole = c.kind == PlanarCurve::Kind::Ellipse;
        const double du = (whole ? c.x0 : c.ax) - c.cx;
        const double dv = (whole ? c.y0 : c.ay) - c.cy;
        double major = std::hypot(du, dv);
        double minor = c.r;
        if (major < kTolerance || minor < kTolerance) {
            return {};
        }
        // OCCT wants the major radius the larger; otherwise the axes swap.
        double ux = du / major;
        double uy = dv / major;
        if (minor > major) {
            std::swap(major, minor);
            const double t = ux;
            ux = -uy;
            uy = t;
        }
        const Point3 o = plane.toWorld(0.0, 0.0);
        const Point3 along = plane.toWorld(ux, uy);
        const gp_Dir xDir(along.x - o.x, along.y - o.y, along.z - o.z);
        const gp_Ax2 axis(toPnt(plane.toWorld(c.cx, c.cy)), toDir(plane.normal), xDir);
        if (whole) {
            if (std::abs(major - minor) < kTolerance) {
                return BRepBuilderAPI_MakeEdge(gp_Circ(axis, major)).Edge();
            }
            return BRepBuilderAPI_MakeEdge(gp_Elips(axis, major, minor)).Edge();
        }
        // Counter-clockwise in the sketch is increasing parameter about the plane normal.
        const gp_Pnt p0 = toPnt(plane.toWorld(c.x0, c.y0));
        const gp_Pnt p1 = toPnt(plane.toWorld(c.x1, c.y1));
        if (std::abs(major - minor) < kTolerance) {
            return BRepBuilderAPI_MakeEdge(gp_Circ(axis, major), p0, p1).Edge();
        }
        return BRepBuilderAPI_MakeEdge(gp_Elips(axis, major, minor), p0, p1).Edge();
    }
    }
    return {};
}

// Drops edges with a free end, repeatedly: what is left can only bound closed regions.
TopTools_ListOfShape closedEdges(const TopoDS_Shape& edges) {
    std::vector<TopoDS_Edge> list;
    for (TopExp_Explorer ex(edges, TopAbs_EDGE); ex.More(); ex.Next()) {
        list.push_back(TopoDS::Edge(ex.Current()));
    }
    bool changed = true;
    while (changed) {
        changed = false;
        std::map<const TopoDS_TShape*, int> ends; // vertex -> number of edge ends on it
        auto key = [](const TopoDS_Vertex& v) { return v.TShape().get(); };
        for (const TopoDS_Edge& e : list) {
            TopoDS_Vertex v1;
            TopoDS_Vertex v2;
            TopExp::Vertices(e, v1, v2);
            ++ends[key(v1)];
            ++ends[key(v2)];
        }
        std::vector<TopoDS_Edge> kept;
        for (const TopoDS_Edge& e : list) {
            TopoDS_Vertex v1;
            TopoDS_Vertex v2;
            TopExp::Vertices(e, v1, v2);
            if (ends[key(v1)] < 2 || ends[key(v2)] < 2) {
                changed = true;
            } else {
                kept.push_back(e);
            }
        }
        list = std::move(kept);
    }
    TopTools_ListOfShape result;
    for (const TopoDS_Edge& e : list) {
        result.Append(e);
    }
    return result;
}

// A point well inside a face: the centroid of its largest mesh triangle.
gp_Pnt interiorPoint(const TopoDS_Face& face, double size) {
    BRepMesh_IncrementalMesh mesh(face, std::max(size * 0.01, 1e-3));
    TopLoc_Location loc;
    const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
    if (tri.IsNull() || tri->NbTriangles() == 0) {
        throw KernelError("profile: could not triangulate region");
    }
    double best = -1.0;
    gp_Pnt centroid;
    for (int i = 1; i <= tri->NbTriangles(); ++i) {
        int n1 = 0;
        int n2 = 0;
        int n3 = 0;
        tri->Triangle(i).Get(n1, n2, n3);
        const gp_Pnt p1 = tri->Node(n1).Transformed(loc.Transformation());
        const gp_Pnt p2 = tri->Node(n2).Transformed(loc.Transformation());
        const gp_Pnt p3 = tri->Node(n3).Transformed(loc.Transformation());
        const double area = gp_Vec(p1, p2).Crossed(gp_Vec(p1, p3)).Magnitude();
        if (area > best) {
            best = area;
            centroid = gp_Pnt((p1.XYZ() + p2.XYZ() + p3.XYZ()) / 3.0);
        }
    }
    BRepTools::Clean(face);
    return centroid;
}

} // namespace

Vec3 Plane::yDir() const {
    return {normal.y * xDir.z - normal.z * xDir.y, normal.z * xDir.x - normal.x * xDir.z,
            normal.x * xDir.y - normal.y * xDir.x};
}

Point3 Plane::toWorld(double u, double v) const {
    const Vec3 y = yDir();
    return {origin.x + u * xDir.x + v * y.x, origin.y + u * xDir.y + v * y.y,
            origin.z + u * xDir.z + v * y.z};
}

Plane Plane::xy() { return {}; }
Plane Plane::xz() { return {{}, {1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}}; }
Plane Plane::yz() { return {{}, {0.0, 1.0, 0.0}, {1.0, 0.0, 0.0}}; }

std::vector<Profile> buildProfiles(const Plane& plane, const std::vector<PlanarCurve>& curves) {
    try {
        // 1. Split every curve where it meets the others.
        BOPAlgo_Builder splitter;
        TopoDS_Edge only;
        int count = 0;
        for (const PlanarCurve& c : curves) {
            const TopoDS_Edge e = edgeFor(plane, c);
            if (!e.IsNull()) {
                splitter.AddArgument(e);
                only = e;
                ++count;
            }
        }
        if (count == 0) {
            return {};
        }
        TopoDS_Shape split = only; // the splitter needs at least two arguments
        if (count > 1) {
            splitter.SetFuzzyValue(1e-6);
            splitter.Perform();
            if (splitter.HasErrors()) {
                throw KernelError("profile: could not intersect sketch curves");
            }
            split = splitter.Shape();
        }
        const TopTools_ListOfShape inner = closedEdges(split);
        if (inner.IsEmpty()) {
            return {};
        }

        // 2. Cut a face larger than the sketch into regions along those edges.
        Bnd_Box box;
        for (const TopoDS_Shape& e : inner) {
            BRepBndLib::Add(e, box);
        }
        const gp_Ax3 ax = frame(plane);
        double umin = 1e300;
        double vmin = 1e300;
        double umax = -1e300;
        double vmax = -1e300;
        double xmin = 0;
        double ymin = 0;
        double zmin = 0;
        double xmax = 0;
        double ymax = 0;
        double zmax = 0;
        box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
        const gp_Pln pln(ax);
        for (double x : {xmin, xmax}) {
            for (double y : {ymin, ymax}) {
                for (double z : {zmin, zmax}) {
                    const gp_Vec d(ax.Location(), gp_Pnt(x, y, z));
                    const double u = d.Dot(gp_Vec(ax.XDirection()));
                    const double v = d.Dot(gp_Vec(ax.YDirection()));
                    umin = std::min(umin, u);
                    umax = std::max(umax, u);
                    vmin = std::min(vmin, v);
                    vmax = std::max(vmax, v);
                }
            }
        }
        const double size = std::max(umax - umin, vmax - vmin);
        const double margin = std::max(size, 1.0);
        const TopoDS_Face base =
            BRepBuilderAPI_MakeFace(pln, umin - margin, umax + margin, vmin - margin, vmax + margin).Face();

        TopTools_ListOfShape pieces;
        TopTools_IndexedMapOfShape boundary;
        for (TopExp_Explorer ex(base, TopAbs_EDGE); ex.More(); ex.Next()) {
            pieces.Append(ex.Current());
            boundary.Add(ex.Current());
        }
        for (const TopoDS_Shape& e : inner) {
            pieces.Append(e.Oriented(TopAbs_FORWARD));
            pieces.Append(e.Oriented(TopAbs_REVERSED));
        }
        BOPAlgo_BuilderFace builder;
        builder.SetFace(base);
        builder.SetShapes(pieces);
        builder.Perform();
        if (builder.HasErrors()) {
            throw KernelError("profile: could not build regions");
        }

        // 3. Every region except the one touching the oversized boundary is a profile.
        std::vector<Profile> profiles;
        for (const TopoDS_Shape& s : builder.Areas()) {
            bool outside = false;
            for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More() && !outside; ex.Next()) {
                outside = boundary.Contains(ex.Current());
            }
            if (outside) {
                continue;
            }
            const TopoDS_Face face = TopoDS::Face(s);
            GProp_GProps props;
            BRepGProp::SurfaceProperties(face, props);
            Profile p;
            p.face = occt::wrap(face);
            p.area = std::abs(props.Mass());
            if (p.area < kTolerance) {
                continue;
            }
            const gp_Vec d(ax.Location(), interiorPoint(face, size));
            p.u = d.Dot(gp_Vec(ax.XDirection()));
            p.v = d.Dot(gp_Vec(ax.YDirection()));
            profiles.push_back(p);
        }
        // Stable order: largest first.
        std::stable_sort(profiles.begin(), profiles.end(),
                         [](const Profile& a, const Profile& b) { return a.area > b.area; });
        return profiles;
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("profile: ") + e.GetMessageString());
    }
}

int findProfile(const Plane& plane, const std::vector<Profile>& profiles, double u, double v) {
    const gp_Pnt p = toPnt(plane.toWorld(u, v));
    // Smallest containing region wins, though regions should not overlap.
    int best = -1;
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        BRepClass_FaceClassifier cls(TopoDS::Face(occt::native(profiles[i].face)), p, 1e-6);
        if (cls.State() == TopAbs_IN &&
            (best < 0 || profiles[i].area < profiles[static_cast<std::size_t>(best)].area)) {
            best = static_cast<int>(i);
        }
    }
    return best;
}

Shape makeEdge(const Plane& plane, const PlanarCurve& curve) {
    try {
        const TopoDS_Edge e = edgeFor(plane, curve);
        return e.IsNull() ? Shape() : occt::wrap(e);
    } catch (const Standard_Failure&) {
        return {};
    }
}

std::optional<Plane> planeOfFace(const Shape& face) {
    const TopoDS_Shape& s = occt::native(face);
    if (s.IsNull() || s.ShapeType() != TopAbs_FACE) {
        return std::nullopt;
    }
    try {
        const TopoDS_Face f = TopoDS::Face(s);
        BRepAdaptor_Surface surface(f);
        if (surface.GetType() != GeomAbs_Plane) {
            return std::nullopt;
        }
        const gp_Pln pln = surface.Plane();
        gp_Dir n = pln.Axis().Direction();
        if (f.Orientation() == TopAbs_REVERSED) {
            n.Reverse();
        }
        // Model origin projected onto the plane.
        const gp_Pnt o(0, 0, 0);
        const gp_Vec toPlane(o, pln.Location());
        const gp_Pnt origin = o.Translated(gp_Vec(n) * toPlane.Dot(gp_Vec(n)));
        gp_Dir x;
        bool found = false;
        for (const gp_Dir& axis : {gp_Dir(1, 0, 0), gp_Dir(0, 1, 0)}) {
            const gp_Vec projected = gp_Vec(axis) - gp_Vec(n) * gp_Vec(axis).Dot(gp_Vec(n));
            if (projected.Magnitude() > 1e-6) {
                x = gp_Dir(projected);
                found = true;
                break;
            }
        }
        if (!found) {
            return std::nullopt;
        }
        Plane p;
        p.origin = {origin.X(), origin.Y(), origin.Z()};
        p.normal = {n.X(), n.Y(), n.Z()};
        p.xDir = {x.X(), x.Y(), x.Z()};
        return p;
    } catch (const Standard_Failure&) {
        return std::nullopt;
    }
}

Projection projectOntoPlane(const Plane& plane, const Shape& shape) {
    Projection out;
    const TopoDS_Shape& s = occt::native(shape);
    if (s.IsNull()) {
        return out;
    }
    const gp_Ax3 ax = frame(plane);
    auto uv = [&](const gp_Pnt& p) {
        const gp_Vec d(ax.Location(), p);
        return std::pair{d.Dot(gp_Vec(ax.XDirection())), d.Dot(gp_Vec(ax.YDirection()))};
    };
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(s, TopAbs_EDGE, edges);
    for (int i = 1; i <= edges.Extent(); ++i) {
        const TopoDS_Edge& edge = TopoDS::Edge(edges(i));
        if (BRep_Tool::Degenerated(edge)) {
            continue;
        }
        try {
            BRepAdaptor_Curve curve(edge);
            const double first = curve.FirstParameter();
            const double last = curve.LastParameter();
            if (curve.GetType() == GeomAbs_Line) {
                const auto [x0, y0] = uv(curve.Value(first));
                const auto [x1, y1] = uv(curve.Value(last));
                if (std::hypot(x1 - x0, y1 - y0) < kTolerance) {
                    ++out.skipped; // seen end-on
                    continue;
                }
                PlanarCurve c;
                c.kind = PlanarCurve::Kind::Line;
                c.x0 = x0;
                c.y0 = y0;
                c.x1 = x1;
                c.y1 = y1;
                out.curves.push_back(c);
            } else if (curve.GetType() == GeomAbs_Ellipse ||
                       (curve.GetType() == GeomAbs_Circle &&
                        std::abs(std::abs(curve.Circle().Axis().Direction().Dot(ax.Direction())) - 1.0) > 1e-9)) {
                // A tilted circle or any ellipse: its image is an ellipse, with the images of
                // its axes as conjugate diameters u and v (the point at t is u cos t + v sin t).
                gp_Ax2 position;
                double r1 = 0.0;
                double r2 = 0.0;
                if (curve.GetType() == GeomAbs_Circle) {
                    position = curve.Circle().Position();
                    r1 = r2 = curve.Circle().Radius();
                } else {
                    position = curve.Ellipse().Position();
                    r1 = curve.Ellipse().MajorRadius();
                    r2 = curve.Ellipse().MinorRadius();
                }
                const gp_Pnt centre = position.Location();
                const auto [cx, cy] = uv(centre);
                const auto [ux1, uy1] = uv(centre.Translated(gp_Vec(position.XDirection()) * r1));
                const auto [vx1, vy1] = uv(centre.Translated(gp_Vec(position.YDirection()) * r2));
                const double ux = ux1 - cx;
                const double uy = uy1 - cy;
                const double vx = vx1 - cx;
                const double vy = vy1 - cy;
                const double turn = ux * vy - uy * vx; // positive: counter-clockwise in the sketch
                if (std::abs(turn) < 1e-9 * std::max(r1 * r2, 1e-12)) {
                    ++out.skipped; // seen edge-on
                    continue;
                }
                // The principal axes: where |u cos t + v sin t| is largest, and a quarter on.
                const double t0 = 0.5 * std::atan2(2.0 * (ux * vx + uy * vy), (ux * ux + uy * uy) - (vx * vx + vy * vy));
                const double mx = ux * std::cos(t0) + vx * std::sin(t0);
                const double my = uy * std::cos(t0) + vy * std::sin(t0);
                const double nx = -ux * std::sin(t0) + vx * std::cos(t0);
                const double ny = -uy * std::sin(t0) + vy * std::cos(t0);
                PlanarCurve c;
                c.cx = cx;
                c.cy = cy;
                c.r = std::hypot(nx, ny);
                if (std::abs(last - first - 2.0 * std::numbers::pi) < 1e-9) {
                    c.kind = PlanarCurve::Kind::Ellipse;
                    c.x0 = cx + mx;
                    c.y0 = cy + my;
                } else {
                    auto [x0, y0] = uv(curve.Value(first));
                    auto [x1, y1] = uv(curve.Value(last));
                    if (turn < 0.0) {
                        std::swap(x0, x1);
                        std::swap(y0, y1);
                    }
                    c.kind = PlanarCurve::Kind::EllipticalArc;
                    c.ax = cx + mx;
                    c.ay = cy + my;
                    c.x0 = x0;
                    c.y0 = y0;
                    c.x1 = x1;
                    c.y1 = y1;
                }
                out.curves.push_back(c);
            } else if (curve.GetType() == GeomAbs_Circle) {
                const gp_Circ circ = curve.Circle();
                const double along = circ.Axis().Direction().Dot(ax.Direction());
                PlanarCurve c;
                const auto [cx, cy] = uv(circ.Location());
                c.cx = cx;
                c.cy = cy;
                c.r = circ.Radius();
                if (std::abs(last - first - 2.0 * std::numbers::pi) < 1e-9) {
                    c.kind = PlanarCurve::Kind::Circle;
                } else {
                    // Counter-clockwise about the circle's axis; reversed if that axis faces away.
                    auto [x0, y0] = uv(curve.Value(first));
                    auto [x1, y1] = uv(curve.Value(last));
                    if (along < 0.0) {
                        std::swap(x0, x1);
                        std::swap(y0, y1);
                    }
                    c.kind = PlanarCurve::Kind::Arc;
                    c.x0 = x0;
                    c.y0 = y0;
                    c.x1 = x1;
                    c.y1 = y1;
                }
                out.curves.push_back(c);
            } else {
                ++out.skipped;
            }
        } catch (const Standard_Failure&) {
            ++out.skipped;
        }
    }
    return out;
}

namespace {

// Distance in the plane from (u, v) to a projected curve.
double distanceTo(const PlanarCurve& c, double u, double v) {
    switch (c.kind) {
    case PlanarCurve::Kind::Line: {
        const double dx = c.x1 - c.x0;
        const double dy = c.y1 - c.y0;
        const double l2 = dx * dx + dy * dy;
        const double t = l2 > 0.0 ? std::clamp(((u - c.x0) * dx + (v - c.y0) * dy) / l2, 0.0, 1.0) : 0.0;
        return std::hypot(u - (c.x0 + t * dx), v - (c.y0 + t * dy));
    }
    case PlanarCurve::Kind::Circle:
        return std::abs(std::hypot(u - c.cx, v - c.cy) - c.r);
    case PlanarCurve::Kind::Arc: {
        constexpr double twoPi = 2.0 * std::numbers::pi;
        auto norm = [](double a) {
            a = std::fmod(a, twoPi);
            return a < 0.0 ? a + twoPi : a;
        };
        const double a0 = std::atan2(c.y0 - c.cy, c.x0 - c.cx);
        const double a1 = std::atan2(c.y1 - c.cy, c.x1 - c.cx);
        const double t = std::atan2(v - c.cy, u - c.cx);
        if (norm(t - a0) <= norm(a1 - a0)) {
            return std::abs(std::hypot(u - c.cx, v - c.cy) - c.r);
        }
        return std::min(std::hypot(u - c.x0, v - c.y0), std::hypot(u - c.x1, v - c.y1));
    }
    case PlanarCurve::Kind::Spline: {
        double best = 1e300;
        for (std::size_t i = 0; i + 1 < c.points.size(); ++i) {
            PlanarCurve seg;
            seg.x0 = c.points[i][0];
            seg.y0 = c.points[i][1];
            seg.x1 = c.points[i + 1][0];
            seg.y1 = c.points[i + 1][1];
            best = std::min(best, distanceTo(seg, u, v));
        }
        return best;
    }
    case PlanarCurve::Kind::Ellipse:
    case PlanarCurve::Kind::EllipticalArc: {
        const bool whole = c.kind == PlanarCurve::Kind::Ellipse;
        const double du = (whole ? c.x0 : c.ax) - c.cx;
        const double dv = (whole ? c.y0 : c.ay) - c.cy;
        const double major = std::hypot(du, dv);
        const double nx = major > 0.0 ? -dv / major * c.r : 0.0; // the minor axis
        const double ny = major > 0.0 ? du / major * c.r : 0.0;
        constexpr double twoPi = 2.0 * std::numbers::pi;
        // Eccentric angles of the ends (an arc's), from the major axis end.
        auto angle = [&](double x, double y) {
            const double ex = x - c.cx;
            const double ey = y - c.cy;
            const double t = std::atan2((ex * nx + ey * ny) / std::max(c.r * c.r, 1e-300),
                                        (ex * du + ey * dv) / std::max(major * major, 1e-300));
            return t < 0.0 ? t + twoPi : t;
        };
        const double t0 = whole ? 0.0 : angle(c.x0, c.y0);
        double sweep = whole ? twoPi : std::fmod(angle(c.x1, c.y1) - t0 + twoPi, twoPi);
        if (sweep <= 1e-12) {
            sweep = twoPi;
        }
        double best = 1e300;
        constexpr int n = 96;
        double px = c.cx + du * std::cos(t0) + nx * std::sin(t0);
        double py = c.cy + dv * std::cos(t0) + ny * std::sin(t0);
        for (int i = 1; i <= n; ++i) {
            const double t = t0 + sweep * i / n;
            const double x = c.cx + du * std::cos(t) + nx * std::sin(t);
            const double y = c.cy + dv * std::cos(t) + ny * std::sin(t);
            PlanarCurve seg;
            seg.x0 = px;
            seg.y0 = py;
            seg.x1 = x;
            seg.y1 = y;
            best = std::min(best, distanceTo(seg, u, v));
            px = x;
            py = y;
        }
        return best;
    }
    }
    return 1e300;
}

} // namespace

Shape pickOnPlane(const Shape& shape, const Plane& plane, double u, double v, double tolerance) {
    const TopoDS_Shape& s = occt::native(shape);
    if (s.IsNull()) {
        return {};
    }
    const gp_Ax3 ax = frame(plane);
    const gp_Dir n = ax.Direction();
    try {
        // Edges first: whichever passes closest, the one nearer the viewer on a tie.
        TopTools_IndexedMapOfShape edges;
        TopExp::MapShapes(s, TopAbs_EDGE, edges);
        double bestDist = tolerance;
        double bestHeight = -1e300;
        TopoDS_Shape best;
        for (int i = 1; i <= edges.Extent(); ++i) {
            const Projection p = projectOntoPlane(plane, occt::wrap(edges(i)));
            for (const PlanarCurve& c : p.curves) {
                const double d = distanceTo(c, u, v);
                BRepAdaptor_Curve curve(TopoDS::Edge(edges(i)));
                const gp_Pnt mid = curve.Value(0.5 * (curve.FirstParameter() + curve.LastParameter()));
                const double height = gp_Vec(ax.Location(), mid).Dot(gp_Vec(n));
                if (d < bestDist - 1e-9 || (d < bestDist + 1e-9 && height > bestHeight)) {
                    bestDist = std::min(d, bestDist);
                    bestHeight = height;
                    best = edges(i);
                }
            }
        }
        if (!best.IsNull()) {
            return occt::wrap(best);
        }
        // Then faces: the viewer looks along -normal, so the hit furthest along +normal.
        const Point3 at = plane.toWorld(u, v);
        IntCurvesFace_ShapeIntersector hits;
        hits.Load(s, 1e-7);
        hits.Perform(gp_Lin(toPnt(at), n), -1e12, 1e12);
        if (!hits.IsDone() || hits.NbPnt() == 0) {
            return {};
        }
        int top = 1;
        for (int i = 2; i <= hits.NbPnt(); ++i) {
            if (hits.WParameter(i) > hits.WParameter(top)) {
                top = i;
            }
        }
        return occt::wrap(hits.Face(top));
    } catch (const Standard_Failure&) {
        return {};
    }
}

Shape makePlaneSquare(const Plane& plane, double halfSize) {
    const gp_Pln pln(frame(plane));
    return occt::wrap(BRepBuilderAPI_MakeFace(pln, -halfSize, halfSize, -halfSize, halfSize).Face());
}

Shape makeSegment(const Point3& a, const Point3& b) {
    if (std::hypot(b.x - a.x, b.y - a.y, b.z - a.z) < kTolerance) {
        return makeVertex(a);
    }
    return occt::wrap(BRepBuilderAPI_MakeEdge(toPnt(a), toPnt(b)).Edge());
}

Shape makeVertex(const Point3& point) { return occt::wrap(BRepBuilderAPI_MakeVertex(toPnt(point)).Vertex()); }

Shape extrude(const std::vector<Shape>& faces, const Vec3& direction, double from, double to) {
    if (faces.empty()) {
        throw KernelError("extrude: no profiles");
    }
    if (!(to - from > kTolerance)) {
        throw KernelError("extrude: distance must not be zero");
    }
    try {
        const gp_Vec dir = gp_Vec(toDir(direction));
        TopTools_ListOfShape prisms;
        for (const Shape& f : faces) {
            TopoDS_Shape face = occt::native(f);
            if (std::abs(from) > 0.0) {
                gp_Trsf move;
                move.SetTranslation(dir * from);
                face = BRepBuilderAPI_Transform(face, move, true).Shape();
            }
            BRepPrimAPI_MakePrism prism(face, dir * (to - from));
            if (!prism.IsDone()) {
                throw KernelError("extrude: failed");
            }
            prisms.Append(prism.Shape());
        }
        if (prisms.Size() == 1) {
            return occt::wrap(prisms.First());
        }
        TopTools_ListOfShape args;
        args.Append(prisms.First());
        TopTools_ListOfShape tools = prisms;
        tools.RemoveFirst();
        BRepAlgoAPI_Fuse fuse;
        fuse.SetArguments(args);
        fuse.SetTools(tools);
        fuse.Build();
        if (!fuse.IsDone() || fuse.HasErrors()) {
            throw KernelError("extrude: could not merge profiles");
        }
        return unifyFaces(occt::wrap(fuse.Shape()));
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("extrude: ") + e.GetMessageString());
    }
}

namespace {

// A prism of one face narrowing by `angle` (> 0) from its plane up to `height` along
// `dir` (a unit vector along the face's plane normal, either way). Corners stay sharp.
TopoDS_Shape narrowingPrism(const TopoDS_Face& face, const gp_Dir& dir, double height, double angle) {
    if (height < 1e-3) {
        // OCCT's drafted prism falls over (it can crash) on slivers.
        throw KernelError("extrude: too short to taper");
    }
    // LocOpe_DPrism grows along the surface normal, measuring along the slanted sides.
    const gp_Pln pln = BRepAdaptor_Surface(face).Plane();
    const bool along = pln.Axis().Direction().Dot(dir) > 0.0;
    LocOpe_DPrism prism(face, height / std::cos(angle), angle);
    TopoDS_Shape solid = prism.Shape();
    if (solid.IsNull()) {
        throw KernelError("extrude: the taper could not be made");
    }
    if (!along) {
        gp_Trsf flip;
        flip.SetMirror(gp_Ax2(pln.Location(), pln.Axis().Direction()));
        solid = BRepBuilderAPI_Transform(solid, flip, true).Shape();
    }
    return solid;
}

// Drafted by `taper` (negative narrows). A widening one is made as the narrowing prism
// of the far end coming back, so its corners stay sharp too.
TopoDS_Shape draftedPrism(const TopoDS_Face& face, const gp_Dir& dir, double height, double taper) {
    if (taper < 0.0) {
        return narrowingPrism(face, dir, height, -taper);
    }
    const Shape grown = offsetFace(occt::wrap(face), height * std::tan(taper));
    gp_Trsf move;
    move.SetTranslation(gp_Vec(dir) * height);
    const TopoDS_Face far = TopoDS::Face(BRepBuilderAPI_Transform(occt::native(grown), move, true).Shape());
    return narrowingPrism(far, dir.Reversed(), height, taper);
}

} // namespace

Shape extrudeTapered(const std::vector<Shape>& faces, const Vec3& direction, double from, double to, double taper) {
    if (std::abs(taper) < 1e-12) {
        return extrude(faces, direction, from, to);
    }
    if (faces.empty()) {
        throw KernelError("extrude: no profiles");
    }
    if (!(to - from > kTolerance)) {
        throw KernelError("extrude: distance must not be zero");
    }
    if (std::abs(taper) >= std::numbers::pi / 2.0 - 1e-6) {
        throw KernelError("extrude: the taper must be less than 90 degrees");
    }
    try {
        const gp_Dir dir = toDir(direction);
        TopTools_ListOfShape pieces;
        for (const Shape& f : faces) {
            const TopoDS_Face face = TopoDS::Face(occt::native(f));
            // The taper starts at the sketch plane and runs out to each side.
            if (to > kTolerance) {
                pieces.Append(draftedPrism(face, dir, to, taper));
            }
            if (from < -kTolerance) {
                pieces.Append(draftedPrism(face, dir.Reversed(), -from, taper));
            }
            if (from > kTolerance || to < -kTolerance) {
                throw KernelError("extrude: a tapered extrude starts at the sketch plane");
            }
        }
        if (pieces.Size() == 1) {
            return occt::wrap(pieces.First());
        }
        TopTools_ListOfShape args;
        args.Append(pieces.First());
        TopTools_ListOfShape tools = pieces;
        tools.RemoveFirst();
        BRepAlgoAPI_Fuse fuse;
        fuse.SetArguments(args);
        fuse.SetTools(tools);
        fuse.Build();
        if (!fuse.IsDone() || fuse.HasErrors()) {
            throw KernelError("extrude: could not merge the tapered pieces");
        }
        return unifyFaces(occt::wrap(fuse.Shape()));
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("extrude: ") + e.GetMessageString());
    }
}

Shape offsetFace(const Shape& face, double distance) {
    if (std::abs(distance) < kTolerance) {
        return face;
    }
    try {
        const TopoDS_Face f = TopoDS::Face(occt::native(face));
        BRepOffsetAPI_MakeOffset make(f, GeomAbs_Intersection);
        make.Perform(distance);
        if (!make.IsDone()) {
            throw KernelError("The offset could not be made");
        }
        TopoDS_Face out;
        BRep_Builder builder;
        builder.MakeFace(out, BRep_Tool::Surface(f), kTolerance);
        int wires = 0;
        for (TopExp_Explorer ex(make.Shape(), TopAbs_WIRE); ex.More(); ex.Next()) {
            builder.Add(out, ex.Current());
            ++wires;
        }
        if (wires == 0) {
            throw KernelError("The wall is thicker than the profile");
        }
        ShapeFix_Face fix(out);
        fix.FixOrientation();
        fix.Perform();
        return occt::wrap(fix.Face());
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("offset: ") + e.GetMessageString());
    }
}

Shape unifyFaces(const Shape& shape) {
    if (shape.isNull()) {
        return shape;
    }
    try {
        ShapeUpgrade_UnifySameDomain unify(occt::native(shape), true, true, false);
        unify.Build();
        return occt::wrap(unify.Shape());
    } catch (const Standard_Failure&) {
        return shape;
    }
}

} // namespace fission::kernel
