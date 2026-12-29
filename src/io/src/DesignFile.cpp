#include "fission/io/DesignFile.h"

#include "fission/core/Json.h"
#include "fission/features/PrimitiveFeature.h"
#include "fission/features/ConstructionAxisFeature.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/features/DressUpFeature.h"
#include "fission/features/HoleFeature.h"
#include "fission/features/PatternFeature.h"
#include "fission/features/BodyFeatures.h"
#include "fission/features/SweepLoftFeatures.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/RevolveFeature.h"
#include "fission/features/ImportedBodyFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/kernel/Brep.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace fission::io {

using core::Json;

namespace {

constexpr const char* kFormat = "fission540-design";
constexpr int kVersion = 1;

// Enum <-> name tables. Names are what files contain; never renumber, only add.
template <class E, std::size_t N> struct Names {
    std::array<std::pair<E, const char*>, N> table;

    [[nodiscard]] const char* name(E e) const {
        for (const auto& [v, n] : table) {
            if (v == e) {
                return n;
            }
        }
        throw std::runtime_error("unnamed enum value");
    }
    [[nodiscard]] E value(const std::string& s) const {
        for (const auto& [v, n] : table) {
            if (s == n) {
                return v;
            }
        }
        throw std::runtime_error("unknown value '" + s + "'");
    }
};

using sketch::ConstraintType;
using sketch::GeomType;
using sketch::Role;

constexpr Names<GeomType, 7> kGeomTypes{{{
    {GeomType::Point, "point"},
    {GeomType::Line, "line"},
    {GeomType::Circle, "circle"},
    {GeomType::Arc, "arc"},
    {GeomType::Spline, "spline"},
    {GeomType::Ellipse, "ellipse"},
    {GeomType::EllipticalArc, "ellipticalArc"},
}}};

constexpr Names<Role, 4> kRoles{{{
    {Role::Edge, "edge"},
    {Role::Start, "start"},
    {Role::End, "end"},
    {Role::Center, "center"},
}}};

constexpr Names<ConstraintType, 21> kConstraintTypes{{{
    {ConstraintType::Coincident, "coincident"},
    {ConstraintType::PointOnObject, "pointOnObject"},
    {ConstraintType::Horizontal, "horizontal"},
    {ConstraintType::Vertical, "vertical"},
    {ConstraintType::Parallel, "parallel"},
    {ConstraintType::Perpendicular, "perpendicular"},
    {ConstraintType::Tangent, "tangent"},
    {ConstraintType::Equal, "equal"},
    {ConstraintType::Midpoint, "midpoint"},
    {ConstraintType::Concentric, "concentric"},
    {ConstraintType::Collinear, "collinear"},
    {ConstraintType::Symmetric, "symmetric"},
    {ConstraintType::Fix, "fix"},
    {ConstraintType::Pattern, "pattern"},
    {ConstraintType::Distance, "distance"},
    {ConstraintType::DistanceX, "distanceX"},
    {ConstraintType::DistanceY, "distanceY"},
    {ConstraintType::Radius, "radius"},
    {ConstraintType::Diameter, "diameter"},
    {ConstraintType::Angle, "angle"},
    {ConstraintType::Offset, "offset"},
}}};

constexpr Names<features::BodyOperation, 4> kOperations{{{
    {features::BodyOperation::Join, "join"},
    {features::BodyOperation::Cut, "cut"},
    {features::BodyOperation::Intersect, "intersect"},
    {features::BodyOperation::NewBody, "newBody"},
}}};

constexpr Names<features::ExtrudeFeature::Extent, 3> kExtents{{{
    {features::ExtrudeFeature::Extent::OneSide, "oneSide"},
    {features::ExtrudeFeature::Extent::Symmetric, "symmetric"},
    {features::ExtrudeFeature::Extent::TwoSides, "twoSides"},
}}};

constexpr Names<features::ExtrudeFeature::ExtentType, 3> kExtentTypes{{{
    {features::ExtrudeFeature::ExtentType::Distance, "distance"},
    {features::ExtrudeFeature::ExtentType::ToObject, "toObject"},
    {features::ExtrudeFeature::ExtentType::All, "all"},
}}};

constexpr Names<features::ExtrudeFeature::ThinSide, 3> kThinSides{{{
    {features::ExtrudeFeature::ThinSide::Inside, "inside"},
    {features::ExtrudeFeature::ThinSide::Outside, "outside"},
    {features::ExtrudeFeature::ThinSide::Center, "center"},
}}};

constexpr Names<features::RevolveFeature::Axis, 4> kAxes{{{
    {features::RevolveFeature::Axis::SketchLine, "sketchLine"},
    {features::RevolveFeature::Axis::X, "x"},
    {features::RevolveFeature::Axis::Y, "y"},
    {features::RevolveFeature::Axis::Z, "z"},
}}};

constexpr Names<features::DressUpFeature::Kind, 3> kDressUps{{{
    {features::DressUpFeature::Kind::Fillet, "fillet"},
    {features::DressUpFeature::Kind::Chamfer, "chamfer"},
    {features::DressUpFeature::Kind::Shell, "shell"},
}}};

constexpr Names<features::HoleFeature::Kind, 3> kHoleKinds{{{
    {features::HoleFeature::Kind::Simple, "simple"},
    {features::HoleFeature::Kind::Counterbore, "counterbore"},
    {features::HoleFeature::Kind::Countersink, "countersink"},
}}};

constexpr Names<features::PatternFeature::Kind, 2> kPatternKinds{{{
    {features::PatternFeature::Kind::Rectangular, "rectangular"},
    {features::PatternFeature::Kind::Circular, "circular"},
}}};

constexpr Names<features::PatternFeature::Axis, 3> kPatternAxes{{{
    {features::PatternFeature::Axis::X, "x"},
    {features::PatternFeature::Axis::Y, "y"},
    {features::PatternFeature::Axis::Z, "z"},
}}};

Json vec2(sketch::Vec2 v) {
    Json a = Json::array();
    a.push(v.x);
    a.push(v.y);
    return a;
}

sketch::Vec2 readVec2(const Json& j) {
    const auto& items = j.items();
    if (items.size() != 2) {
        throw std::runtime_error("expected [x, y]");
    }
    return {items[0].number(), items[1].number()};
}

Json vec3(double x, double y, double z) {
    Json a = Json::array();
    a.push(x);
    a.push(y);
    a.push(z);
    return a;
}

std::array<double, 3> readVec3(const Json& j) {
    const auto& items = j.items();
    if (items.size() != 3) {
        throw std::runtime_error("expected [x, y, z]");
    }
    return {items[0].number(), items[1].number(), items[2].number()};
}

Json ref(sketch::Ref r) {
    Json j = Json::object();
    j["geom"] = r.geom;
    j["role"] = kRoles.name(r.role);
    return j;
}

sketch::Ref readRef(const Json& j) {
    if (j.isNull()) {
        return {};
    }
    return {j.at("geom").integer(), kRoles.value(j.at("role").string())};
}

Json writeSketch(const features::SketchFeature& f) {
    Json j = Json::object();
    const kernel::Plane& p = f.plane();
    Json plane = Json::object();
    plane["name"] = f.planeName();
    plane["origin"] = vec3(p.origin.x, p.origin.y, p.origin.z);
    plane["xDir"] = vec3(p.xDir.x, p.xDir.y, p.xDir.z);
    plane["normal"] = vec3(p.normal.x, p.normal.y, p.normal.z);
    j["plane"] = plane;
    if (!f.planeFeatureId().empty()) {
        j["planeFeature"] = f.planeFeatureId();
    }
    j["visible"] = f.isVisible();

    Json geoms = Json::array();
    for (const sketch::Geometry& g : f.sketch().geometries()) {
        Json gj = Json::object();
        gj["type"] = kGeomTypes.name(g.type);
        switch (g.type) {
        case GeomType::Point:
            gj["a"] = vec2(g.a);
            break;
        case GeomType::Line:
            gj["a"] = vec2(g.a);
            gj["b"] = vec2(g.b);
            break;
        case GeomType::Circle:
            gj["c"] = vec2(g.c);
            gj["r"] = g.r;
            break;
        case GeomType::Arc:
            gj["c"] = vec2(g.c);
            gj["a"] = vec2(g.a);
            gj["b"] = vec2(g.b);
            break;
        case GeomType::Ellipse:
            gj["c"] = vec2(g.c);
            gj["a"] = vec2(g.a);
            gj["r"] = g.r;
            break;
        case GeomType::EllipticalArc:
            gj["c"] = vec2(g.c);
            gj["major"] = vec2(g.major);
            gj["r"] = g.r;
            gj["a"] = vec2(g.a);
            gj["b"] = vec2(g.b);
            break;
        case GeomType::Spline: {
            gj["a"] = vec2(g.a);
            gj["b"] = vec2(g.b);
            Json fit = Json::array();
            for (const sketch::Vec2& fp : g.fit) {
                fit.push(vec2(fp));
            }
            gj["fit"] = fit;
            if (g.closed) {
                gj["closed"] = true;
            }
            break;
        }
        }
        if (g.construction) {
            gj["construction"] = true;
        }
        if (g.external) {
            gj["external"] = true;
        }
        geoms.push(gj);
    }
    j["geometry"] = geoms;

    Json cons = Json::array();
    for (const sketch::Constraint& c : f.sketch().constraints()) {
        Json cj = Json::object();
        cj["type"] = kConstraintTypes.name(c.type);
        cj["a"] = ref(c.a);
        if (c.b.valid()) {
            cj["b"] = ref(c.b);
        }
        if (c.c.valid()) {
            cj["c"] = ref(c.c);
        }
        if (c.value != 0.0) {
            cj["value"] = c.value;
        }
        if (c.value2 != 0.0) {
            cj["value2"] = c.value2;
        }
        if (!c.driving) {
            cj["driving"] = false;
        }
        if (c.group != 0) {
            cj["group"] = c.group;
        }
        if (!c.expression.empty()) {
            cj["expression"] = c.expression;
        }
        if (c.labelOffset.x != 0.0 || c.labelOffset.y != 0.0) {
            cj["labelOffset"] = vec2(c.labelOffset);
        }
        cons.push(cj);
    }
    j["constraints"] = cons;
    return j;
}

std::unique_ptr<core::Feature> readSketch(const std::string& id, const std::string& name, const Json& j) {
    const Json& pj = j.at("plane");
    kernel::Plane plane;
    const auto o = readVec3(pj.at("origin"));
    const auto x = readVec3(pj.at("xDir"));
    const auto n = readVec3(pj.at("normal"));
    plane.origin = {o[0], o[1], o[2]};
    plane.xDir = {x[0], x[1], x[2]};
    plane.normal = {n[0], n[1], n[2]};
    auto f = std::make_unique<features::SketchFeature>(id, name, plane, pj.string("name", ""));
    f->setVisible(j.boolean("visible", true));
    f->setPlaneFeatureId(j.string("planeFeature", ""));

    sketch::Sketch s;
    s.geometries().clear(); // the file lists every geometry, the origin included
    for (const Json& gj : j.at("geometry").items()) {
        sketch::Geometry g;
        g.type = kGeomTypes.value(gj.at("type").string());
        if (gj.has("a")) {
            g.a = readVec2(gj.at("a"));
        }
        if (gj.has("b")) {
            g.b = readVec2(gj.at("b"));
        }
        if (gj.has("c")) {
            g.c = readVec2(gj.at("c"));
        }
        if (gj.has("major")) {
            g.major = readVec2(gj.at("major"));
        }
        g.r = gj.number("r", 0.0);
        if (gj.has("fit")) {
            for (const Json& p : gj.at("fit").items()) {
                g.fit.push_back(readVec2(p));
            }
        }
        g.closed = gj.boolean("closed", false);
        g.construction = gj.boolean("construction", false);
        g.external = gj.boolean("external", false);
        s.addGeometry(g);
    }
    for (const Json& cj : j.at("constraints").items()) {
        sketch::Constraint c;
        c.type = kConstraintTypes.value(cj.at("type").string());
        c.a = readRef(cj.at("a"));
        if (cj.has("b")) {
            c.b = readRef(cj.at("b"));
        }
        if (cj.has("c")) {
            c.c = readRef(cj.at("c"));
        }
        c.value = cj.number("value", 0.0);
        c.value2 = cj.number("value2", 0.0);
        c.driving = cj.boolean("driving", true);
        c.group = cj.has("group") ? cj.at("group").integer() : 0;
        c.expression = cj.string("expression", "");
        if (cj.has("labelOffset")) {
            c.labelOffset = readVec2(cj.at("labelOffset"));
        }
        const auto check = [&](sketch::Ref r) {
            if (r.valid() && r.geom >= s.geometryCount()) {
                throw std::runtime_error("constraint refers to missing geometry " + std::to_string(r.geom));
            }
        };
        check(c.a);
        check(c.b);
        check(c.c);
        s.addConstraint(c);
    }
    f->setSketch(std::move(s));
    return f;
}

Json writeExtrude(const features::ExtrudeFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["sketch"] = p.sketchId;
    Json profiles = Json::array();
    for (const auto& r : p.profiles) {
        profiles.push(vec2({r.u, r.v}));
    }
    j["profiles"] = profiles;
    j["extent"] = kExtents.name(p.extent);
    j["distance"] = p.distance;
    j["distance2"] = p.distance2;
    j["operation"] = kOperations.name(p.operation);
    // Options newer than the first format; left out when unused, so older files stay the same.
    if (p.extentType != features::ExtrudeFeature::ExtentType::Distance) {
        j["extentType"] = kExtentTypes.name(p.extentType);
    }
    if (!p.toPlaneId.empty()) {
        j["toPlane"] = p.toPlaneId;
    }
    if (p.toFace) {
        j["toFace"] = vec3(p.toFace->x, p.toFace->y, p.toFace->z);
    }
    if (p.taper != 0.0) {
        j["taper"] = p.taper;
    }
    if (p.thin) {
        j["thin"] = true;
        j["thickness"] = p.thickness;
        j["thinSide"] = kThinSides.name(p.thinSide);
    }
    return j;
}

std::unique_ptr<core::Feature> readExtrude(const std::string& id, const std::string& name, const Json& j) {
    features::ExtrudeFeature::Params p;
    p.sketchId = j.at("sketch").string();
    for (const Json& r : j.at("profiles").items()) {
        const sketch::Vec2 v = readVec2(r);
        p.profiles.push_back({v.x, v.y});
    }
    p.extent = kExtents.value(j.at("extent").string());
    p.distance = j.at("distance").number();
    p.distance2 = j.number("distance2", 10.0);
    p.operation = kOperations.value(j.at("operation").string());
    if (j.has("extentType")) {
        p.extentType = kExtentTypes.value(j.at("extentType").string());
    }
    p.toPlaneId = j.string("toPlane", "");
    if (j.has("toFace")) {
        const auto v = readVec3(j.at("toFace"));
        p.toFace = kernel::Point3{v[0], v[1], v[2]};
    }
    p.taper = j.number("taper", 0.0);
    p.thin = j.boolean("thin", false);
    p.thickness = j.number("thickness", p.thickness);
    if (j.has("thinSide")) {
        p.thinSide = kThinSides.value(j.at("thinSide").string());
    }
    return std::make_unique<features::ExtrudeFeature>(id, name, p);
}

Json writeRevolve(const features::RevolveFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["sketch"] = p.sketchId;
    Json profiles = Json::array();
    for (const auto& r : p.profiles) {
        profiles.push(vec2({r.u, r.v}));
    }
    j["profiles"] = profiles;
    j["axis"] = kAxes.name(p.axis);
    j["axisLine"] = p.axisLine;
    if (!p.axisFeatureId.empty()) {
        j["axisFeature"] = p.axisFeatureId;
    }
    j["angle"] = p.angle;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readRevolve(const std::string& id, const std::string& name, const Json& j) {
    features::RevolveFeature::Params p;
    p.sketchId = j.at("sketch").string();
    for (const Json& r : j.at("profiles").items()) {
        const sketch::Vec2 v = readVec2(r);
        p.profiles.push_back({v.x, v.y});
    }
    p.axis = kAxes.value(j.at("axis").string());
    p.axisLine = static_cast<int>(j.number("axisLine", -1.0));
    p.axisFeatureId = j.string("axisFeature", "");
    p.angle = j.at("angle").number();
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::RevolveFeature>(id, name, p);
}

Json writeDressUp(const features::DressUpFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["kind"] = kDressUps.name(p.kind);
    Json refs = Json::array();
    for (const auto& r : p.refs) {
        refs.push(vec3(r.x, r.y, r.z));
    }
    j["refs"] = refs;
    j["size"] = p.size;
    return j;
}

std::unique_ptr<core::Feature> readDressUp(const std::string& id, const std::string& name, const Json& j) {
    features::DressUpFeature::Params p;
    p.kind = kDressUps.value(j.at("kind").string());
    for (const Json& r : j.at("refs").items()) {
        const auto v = readVec3(r);
        p.refs.push_back({v[0], v[1], v[2]});
    }
    p.size = j.at("size").number();
    return std::make_unique<features::DressUpFeature>(id, name, p);
}

Json planeJson(const kernel::Plane& p) {
    Json j = Json::object();
    j["origin"] = vec3(p.origin.x, p.origin.y, p.origin.z);
    j["xDir"] = vec3(p.xDir.x, p.xDir.y, p.xDir.z);
    j["normal"] = vec3(p.normal.x, p.normal.y, p.normal.z);
    return j;
}

kernel::Plane readPlane(const Json& j) {
    kernel::Plane plane;
    const auto o = readVec3(j.at("origin"));
    const auto x = readVec3(j.at("xDir"));
    const auto n = readVec3(j.at("normal"));
    plane.origin = {o[0], o[1], o[2]};
    plane.xDir = {x[0], x[1], x[2]};
    plane.normal = {n[0], n[1], n[2]};
    return plane;
}

Json pointsJson(const std::vector<kernel::Point3>& points);
std::vector<kernel::Point3> readPoints(const Json& j);

constexpr Names<features::ConstructionPlaneFeature::Kind, 5> kPlaneKinds{{{
    {features::ConstructionPlaneFeature::Kind::Offset, "offset"},
    {features::ConstructionPlaneFeature::Kind::Angle, "angle"},
    {features::ConstructionPlaneFeature::Kind::Midplane, "midplane"},
    {features::ConstructionPlaneFeature::Kind::ThreePoints, "threePoints"},
    {features::ConstructionPlaneFeature::Kind::Tangent, "tangent"},
}}};

Json writePlane(const features::ConstructionPlaneFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["kind"] = kPlaneKinds.name(p.kind);
    j["base"] = p.baseName;
    j["basePlane"] = planeJson(p.base);
    j["offset"] = p.offset;
    if (p.base2) {
        j["base2"] = p.base2Name;
        j["base2Plane"] = planeJson(*p.base2);
    }
    if (p.axisOrigin) {
        j["axisOrigin"] = pointsJson({*p.axisOrigin});
        j["axisDirection"] = vec3(p.axisDirection.x, p.axisDirection.y, p.axisDirection.z);
    }
    j["radius"] = p.radius;
    j["angle"] = p.angle;
    j["points"] = pointsJson(p.points);
    j["visible"] = f.isVisible();
    return j;
}

std::unique_ptr<core::Feature> readPlaneFeature(const std::string& id, const std::string& name, const Json& j) {
    features::ConstructionPlaneFeature::Params p;
    if (j.has("kind")) {
        p.kind = kPlaneKinds.value(j.at("kind").string());
    }
    p.baseName = j.string("base", "XY");
    p.base = readPlane(j.at("basePlane"));
    p.offset = j.at("offset").number();
    if (j.has("base2Plane")) {
        p.base2Name = j.string("base2", "");
        p.base2 = readPlane(j.at("base2Plane"));
    }
    if (j.has("axisOrigin")) {
        const auto o = readPoints(j.at("axisOrigin"));
        if (o.size() == 1) {
            p.axisOrigin = o[0];
        }
        const auto d = readVec3(j.at("axisDirection"));
        p.axisDirection = {d[0], d[1], d[2]};
    }
    if (j.has("radius")) {
        p.radius = j.at("radius").number();
    }
    if (j.has("angle")) {
        p.angle = j.at("angle").number();
    }
    if (j.has("points")) {
        p.points = readPoints(j.at("points"));
    }
    auto f = std::make_unique<features::ConstructionPlaneFeature>(id, name, p);
    f->setVisible(j.boolean("visible", true));
    return f;
}

constexpr Names<features::ConstructionAxisFeature::Kind, 3> kAxisKinds{{{
    {features::ConstructionAxisFeature::Kind::Cylinder, "cylinder"},
    {features::ConstructionAxisFeature::Kind::TwoPoints, "twoPoints"},
    {features::ConstructionAxisFeature::Kind::Edge, "edge"},
}}};

Json writeAxis(const features::ConstructionAxisFeature& f) {
    Json j = Json::object();
    j["kind"] = kAxisKinds.name(f.params().kind);
    j["points"] = pointsJson(f.params().points);
    j["visible"] = f.isVisible();
    return j;
}

std::unique_ptr<core::Feature> readAxisFeature(const std::string& id, const std::string& name, const Json& j) {
    features::ConstructionAxisFeature::Params p;
    p.kind = kAxisKinds.value(j.at("kind").string());
    p.points = readPoints(j.at("points"));
    auto f = std::make_unique<features::ConstructionAxisFeature>(id, name, p);
    f->setVisible(j.boolean("visible", true));
    return f;
}

Json writeHole(const features::HoleFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["sketch"] = p.sketchId;
    j["kind"] = kHoleKinds.name(p.kind);
    j["diameter"] = p.diameter;
    j["depth"] = p.depth;
    j["throughAll"] = p.throughAll;
    j["tipAngle"] = p.tipAngle;
    j["boreDiameter"] = p.boreDiameter;
    j["boreDepth"] = p.boreDepth;
    j["sinkDiameter"] = p.sinkDiameter;
    j["sinkAngle"] = p.sinkAngle;
    if (!p.points.empty()) {
        Json pts = Json::array();
        for (int i : p.points) {
            pts.push(i);
        }
        j["points"] = pts;
    }
    return j;
}

std::unique_ptr<core::Feature> readHole(const std::string& id, const std::string& name, const Json& j) {
    features::HoleFeature::Params p;
    p.sketchId = j.at("sketch").string();
    p.kind = kHoleKinds.value(j.at("kind").string());
    p.diameter = j.at("diameter").number();
    p.depth = j.at("depth").number();
    p.throughAll = j.boolean("throughAll", false);
    p.tipAngle = j.number("tipAngle", 118.0);
    p.boreDiameter = j.number("boreDiameter", p.boreDiameter);
    p.boreDepth = j.number("boreDepth", p.boreDepth);
    p.sinkDiameter = j.number("sinkDiameter", p.sinkDiameter);
    p.sinkAngle = j.number("sinkAngle", p.sinkAngle);
    if (j.has("points")) {
        for (const Json& i : j.at("points").items()) {
            p.points.push_back(i.integer());
        }
    }
    return std::make_unique<features::HoleFeature>(id, name, p);
}

Json writePattern(const features::PatternFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["kind"] = kPatternKinds.name(p.kind);
    Json ids = Json::array();
    for (const auto& id : p.features) {
        ids.push(id);
    }
    j["features"] = ids;
    if (p.objects == features::PatternFeature::Objects::Bodies) {
        j["objects"] = "bodies";
        j["bodies"] = pointsJson(p.bodies);
    }
    j["direction1"] = kPatternAxes.name(p.direction1);
    j["count1"] = p.count1;
    j["spacing1"] = p.spacing1;
    j["direction2"] = kPatternAxes.name(p.direction2);
    j["count2"] = p.count2;
    j["spacing2"] = p.spacing2;
    j["axis"] = kPatternAxes.name(p.axis);
    if (!p.axisFeatureId.empty()) {
        j["axisFeature"] = p.axisFeatureId;
    }
    if (!p.direction1FeatureId.empty()) {
        j["direction1Feature"] = p.direction1FeatureId;
    }
    if (!p.direction2FeatureId.empty()) {
        j["direction2Feature"] = p.direction2FeatureId;
    }
    j["count"] = p.count;
    j["angle"] = p.angle;
    return j;
}

std::unique_ptr<core::Feature> readPattern(const std::string& id, const std::string& name, const Json& j) {
    features::PatternFeature::Params p;
    p.kind = kPatternKinds.value(j.at("kind").string());
    for (const Json& f : j.at("features").items()) {
        p.features.push_back(f.string());
    }
    if (j.string("objects", "features") == "bodies") {
        p.objects = features::PatternFeature::Objects::Bodies;
        p.bodies = readPoints(j.at("bodies"));
    }
    p.direction1 = kPatternAxes.value(j.at("direction1").string());
    p.count1 = j.at("count1").integer();
    p.spacing1 = j.at("spacing1").number();
    p.direction2 = kPatternAxes.value(j.at("direction2").string());
    p.count2 = j.at("count2").integer();
    p.spacing2 = j.at("spacing2").number();
    p.axis = kPatternAxes.value(j.at("axis").string());
    p.axisFeatureId = j.string("axisFeature", "");
    p.direction1FeatureId = j.string("direction1Feature", "");
    p.direction2FeatureId = j.string("direction2Feature", "");
    p.count = j.at("count").integer();
    p.angle = j.at("angle").number();
    return std::make_unique<features::PatternFeature>(id, name, p);
}

Json pointsJson(const std::vector<kernel::Point3>& points) {
    Json a = Json::array();
    for (const auto& r : points) {
        a.push(vec3(r.x, r.y, r.z));
    }
    return a;
}

std::vector<kernel::Point3> readPoints(const Json& j) {
    std::vector<kernel::Point3> out;
    for (const Json& r : j.items()) {
        const auto v = readVec3(r);
        out.push_back({v[0], v[1], v[2]});
    }
    return out;
}

Json profileRefJson(const features::SketchProfileRef& r) {
    Json j = Json::object();
    j["sketch"] = r.sketchId;
    j["at"] = vec2({r.u, r.v});
    return j;
}

features::SketchProfileRef readProfileRef(const Json& j) {
    const sketch::Vec2 at = readVec2(j.at("at"));
    return {j.at("sketch").string(), at.x, at.y};
}

Json writeLoft(const features::LoftFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    Json sections = Json::array();
    for (const auto& r : p.sections) {
        sections.push(profileRefJson(r));
    }
    j["sections"] = sections;
    j["ruled"] = p.ruled;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readLoft(const std::string& id, const std::string& name, const Json& j) {
    features::LoftFeature::Params p;
    for (const Json& r : j.at("sections").items()) {
        p.sections.push_back(readProfileRef(r));
    }
    p.ruled = j.boolean("ruled", false);
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::LoftFeature>(id, name, p);
}

Json writeSweep(const features::SweepFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["profile"] = profileRefJson(p.profile);
    j["pathSketch"] = p.pathSketchId;
    j["pathCurve"] = p.pathCurve;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readSweep(const std::string& id, const std::string& name, const Json& j) {
    features::SweepFeature::Params p;
    p.profile = readProfileRef(j.at("profile"));
    p.pathSketchId = j.at("pathSketch").string();
    p.pathCurve = j.at("pathCurve").integer();
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::SweepFeature>(id, name, p);
}

constexpr Names<features::CombineFeature::Operation, 3> kCombineOps{{{
    {features::CombineFeature::Operation::Join, "join"},
    {features::CombineFeature::Operation::Cut, "cut"},
    {features::CombineFeature::Operation::Intersect, "intersect"},
}}};

Json writeRib(const features::RibFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["kind"] = p.kind == features::RibFeature::Kind::Web ? "web" : "rib";
    j["sketch"] = p.sketchId;
    Json curves = Json::array();
    for (int c : p.curves) {
        curves.push(c);
    }
    j["curves"] = curves;
    j["thickness"] = p.thickness;
    j["symmetric"] = p.symmetric;
    j["depth"] = p.depth;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readRib(const std::string& id, const std::string& name, const Json& j) {
    features::RibFeature::Params p;
    p.kind = j.string("kind", "rib") == "web" ? features::RibFeature::Kind::Web : features::RibFeature::Kind::Rib;
    p.sketchId = j.at("sketch").string();
    for (const Json& c : j.at("curves").items()) {
        p.curves.push_back(c.integer());
    }
    p.thickness = j.at("thickness").number();
    p.symmetric = j.boolean("symmetric", true);
    p.depth = j.number("depth", 10.0);
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::RibFeature>(id, name, p);
}

Json writePipe(const features::PipeFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["pathSketch"] = p.pathSketchId;
    j["pathCurve"] = p.pathCurve;
    j["diameter"] = p.diameter;
    j["wall"] = p.wall;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readPipe(const std::string& id, const std::string& name, const Json& j) {
    features::PipeFeature::Params p;
    p.pathSketchId = j.at("pathSketch").string();
    p.pathCurve = j.at("pathCurve").integer();
    p.diameter = j.at("diameter").number();
    p.wall = j.number("wall", 0.0);
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::PipeFeature>(id, name, p);
}

Json writeCoil(const features::CoilFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["sketch"] = p.sketchId;
    j["circle"] = p.circle;
    j["turns"] = p.turns;
    j["height"] = p.height;
    j["section"] = p.section;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readCoil(const std::string& id, const std::string& name, const Json& j) {
    features::CoilFeature::Params p;
    p.sketchId = j.at("sketch").string();
    p.circle = j.at("circle").integer();
    p.turns = j.at("turns").number();
    p.height = j.at("height").number();
    p.section = j.at("section").number();
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::CoilFeature>(id, name, p);
}

constexpr Names<features::MoveFeature::Axis, 3> kMoveAxes{{{
    {features::MoveFeature::Axis::X, "x"},
    {features::MoveFeature::Axis::Y, "y"},
    {features::MoveFeature::Axis::Z, "z"},
}}};

Json writeMove(const features::MoveFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["bodies"] = pointsJson(p.bodies);
    j["translate"] = vec3(p.dx, p.dy, p.dz);
    j["axis"] = kMoveAxes.name(p.axis);
    j["angle"] = p.angle;
    j["copy"] = p.copy;
    return j;
}

std::unique_ptr<core::Feature> readMove(const std::string& id, const std::string& name, const Json& j) {
    features::MoveFeature::Params p;
    p.bodies = readPoints(j.at("bodies"));
    const auto t = readVec3(j.at("translate"));
    p.dx = t[0];
    p.dy = t[1];
    p.dz = t[2];
    p.axis = kMoveAxes.value(j.at("axis").string());
    p.angle = j.number("angle", 0.0);
    p.copy = j.boolean("copy", false);
    return std::make_unique<features::MoveFeature>(id, name, p);
}

Json writeMirror(const features::MirrorFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["bodies"] = pointsJson(p.bodies);
    j["planeName"] = p.planeName;
    j["plane"] = planeJson(p.plane);
    j["join"] = p.join;
    return j;
}

std::unique_ptr<core::Feature> readMirror(const std::string& id, const std::string& name, const Json& j) {
    features::MirrorFeature::Params p;
    p.bodies = readPoints(j.at("bodies"));
    p.planeName = j.string("planeName", "Plane");
    p.plane = readPlane(j.at("plane"));
    p.join = j.boolean("join", true);
    return std::make_unique<features::MirrorFeature>(id, name, p);
}

Json writePressPull(const features::PressPullFeature& f) {
    Json j = Json::object();
    j["faces"] = pointsJson(f.params().faces);
    j["distance"] = f.params().distance;
    return j;
}

std::unique_ptr<core::Feature> readPressPull(const std::string& id, const std::string& name, const Json& j) {
    features::PressPullFeature::Params p;
    p.faces = readPoints(j.at("faces"));
    p.distance = j.at("distance").number();
    return std::make_unique<features::PressPullFeature>(id, name, p);
}

Json writeThicken(const features::ThickenFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["faces"] = pointsJson(p.faces);
    j["thickness"] = p.thickness;
    j["symmetric"] = p.symmetric;
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readThicken(const std::string& id, const std::string& name, const Json& j) {
    features::ThickenFeature::Params p;
    p.faces = readPoints(j.at("faces"));
    p.thickness = j.at("thickness").number();
    p.symmetric = j.boolean("symmetric", false);
    p.operation = kOperations.value(j.at("operation").string());
    return std::make_unique<features::ThickenFeature>(id, name, p);
}

Json writeThread(const features::ThreadFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["face"] = pointsJson({p.face});
    j["pitch"] = p.pitch;
    j["length"] = p.length;
    return j;
}

std::unique_ptr<core::Feature> readThread(const std::string& id, const std::string& name, const Json& j) {
    features::ThreadFeature::Params p;
    const auto face = readPoints(j.at("face"));
    if (face.size() != 1) {
        throw std::runtime_error("A thread needs one face");
    }
    p.face = face.front();
    p.pitch = j.at("pitch").number();
    p.length = j.number("length", 0.0);
    return std::make_unique<features::ThreadFeature>(id, name, p);
}

Json writeDraft(const features::DraftFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["faces"] = pointsJson(p.faces);
    j["planeName"] = p.planeName;
    j["plane"] = planeJson(p.plane);
    j["angle"] = p.angle;
    return j;
}

std::unique_ptr<core::Feature> readDraft(const std::string& id, const std::string& name, const Json& j) {
    features::DraftFeature::Params p;
    p.faces = readPoints(j.at("faces"));
    p.planeName = j.string("planeName", "Plane");
    p.plane = readPlane(j.at("plane"));
    p.angle = j.at("angle").number();
    return std::make_unique<features::DraftFeature>(id, name, p);
}

Json writeCombine(const features::CombineFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["target"] = vec3(p.target.x, p.target.y, p.target.z);
    j["tools"] = pointsJson(p.tools);
    j["operation"] = kCombineOps.name(p.operation);
    j["keepTools"] = p.keepTools;
    return j;
}

std::unique_ptr<core::Feature> readCombine(const std::string& id, const std::string& name, const Json& j) {
    features::CombineFeature::Params p;
    const auto t = readVec3(j.at("target"));
    p.target = {t[0], t[1], t[2]};
    p.tools = readPoints(j.at("tools"));
    p.operation = kCombineOps.value(j.at("operation").string());
    p.keepTools = j.boolean("keepTools", false);
    return std::make_unique<features::CombineFeature>(id, name, p);
}

Json writeSplit(const features::SplitBodyFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["bodies"] = pointsJson(p.bodies);
    j["planeName"] = p.planeName;
    j["plane"] = planeJson(p.plane);
    return j;
}

std::unique_ptr<core::Feature> readSplit(const std::string& id, const std::string& name, const Json& j) {
    features::SplitBodyFeature::Params p;
    p.bodies = readPoints(j.at("bodies"));
    p.planeName = j.string("planeName", "Plane");
    p.plane = readPlane(j.at("plane"));
    return std::make_unique<features::SplitBodyFeature>(id, name, p);
}

Json writeScale(const features::ScaleFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["bodies"] = pointsJson(p.bodies);
    j["factor"] = p.factor;
    j["aboutOrigin"] = p.aboutOrigin;
    return j;
}

std::unique_ptr<core::Feature> readScale(const std::string& id, const std::string& name, const Json& j) {
    features::ScaleFeature::Params p;
    p.bodies = readPoints(j.at("bodies"));
    p.factor = j.at("factor").number();
    p.aboutOrigin = j.boolean("aboutOrigin", false);
    return std::make_unique<features::ScaleFeature>(id, name, p);
}

constexpr Names<features::PrimitiveFeature::Kind, 4> kPrimitiveKinds{{{
    {features::PrimitiveFeature::Kind::Box, "box"},
    {features::PrimitiveFeature::Kind::Cylinder, "cylinder"},
    {features::PrimitiveFeature::Kind::Sphere, "sphere"},
    {features::PrimitiveFeature::Kind::Torus, "torus"},
}}};

// Every primitive is stored under "box" (the only kind older files have).
Json writeBox(const features::PrimitiveFeature& f) {
    const auto& p = f.params();
    Json j = Json::object();
    j["kind"] = kPrimitiveKinds.name(p.kind);
    j["size"] = vec3(p.dx, p.dy, p.dz);
    j["diameter"] = p.diameter;
    j["height"] = p.height;
    j["tubeDiameter"] = p.tubeDiameter;
    j["origin"] = vec3(p.origin.x, p.origin.y, p.origin.z);
    j["up"] = vec3(p.up.x, p.up.y, p.up.z);
    j["operation"] = kOperations.name(p.operation);
    return j;
}

std::unique_ptr<core::Feature> readBox(const std::string& id, const std::string& name, const Json& j) {
    features::PrimitiveFeature::Params p;
    const auto size = readVec3(j.at("size"));
    const auto origin = readVec3(j.at("origin"));
    p.dx = size[0];
    p.dy = size[1];
    p.dz = size[2];
    p.origin = {origin[0], origin[1], origin[2]};
    p.operation = kOperations.value(j.at("operation").string());
    if (j.has("kind")) {
        p.kind = kPrimitiveKinds.value(j.at("kind").string());
        p.diameter = j.at("diameter").number();
        p.height = j.at("height").number();
        p.tubeDiameter = j.at("tubeDiameter").number();
        const auto up = readVec3(j.at("up"));
        p.up = {up[0], up[1], up[2]};
    }
    return std::make_unique<features::PrimitiveFeature>(id, name, p);
}

} // namespace

std::string designToJson(const core::Document& document) {
    Json root = Json::object();
    root["format"] = kFormat;
    root["version"] = kVersion;
    root["nextId"] = document.idCounter();
    const core::Timeline& timeline = document.timeline();
    root["marker"] = static_cast<int>(timeline.marker());

    Json list = Json::array();
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        const core::Feature& f = timeline.at(i);
        Json fj = Json::object();
        fj["id"] = f.id();
        fj["name"] = f.name();
        if (f.isSuppressed()) {
            fj["suppressed"] = true;
        }
        if (!f.expressions().empty()) {
            Json ex = Json::object();
            for (const auto& [field, text] : f.expressions()) {
                ex[field] = text;
            }
            fj["expressions"] = ex;
        }
        if (const auto* s = dynamic_cast<const features::SketchFeature*>(&f)) {
            fj["type"] = "sketch";
            fj["sketch"] = writeSketch(*s);
        } else if (const auto* e = dynamic_cast<const features::ExtrudeFeature*>(&f)) {
            fj["type"] = "extrude";
            fj["extrude"] = writeExtrude(*e);
        } else if (const auto* r = dynamic_cast<const features::RevolveFeature*>(&f)) {
            fj["type"] = "revolve";
            fj["revolve"] = writeRevolve(*r);
        } else if (const auto* d = dynamic_cast<const features::DressUpFeature*>(&f)) {
            fj["type"] = "dressUp";
            fj["dressUp"] = writeDressUp(*d);
        } else if (const auto* ca = dynamic_cast<const features::ConstructionAxisFeature*>(&f)) {
            fj["type"] = "axis";
            fj["axis"] = writeAxis(*ca);
        } else if (const auto* cp = dynamic_cast<const features::ConstructionPlaneFeature*>(&f)) {
            fj["type"] = "plane";
            fj["plane"] = writePlane(*cp);
        } else if (const auto* h = dynamic_cast<const features::HoleFeature*>(&f)) {
            fj["type"] = "hole";
            fj["hole"] = writeHole(*h);
        } else if (const auto* pt = dynamic_cast<const features::PatternFeature*>(&f)) {
            fj["type"] = "pattern";
            fj["pattern"] = writePattern(*pt);
        } else if (const auto* rb = dynamic_cast<const features::RibFeature*>(&f)) {
            fj["type"] = "rib";
            fj["rib"] = writeRib(*rb);
        } else if (const auto* pi = dynamic_cast<const features::PipeFeature*>(&f)) {
            fj["type"] = "pipe";
            fj["pipe"] = writePipe(*pi);
        } else if (const auto* co = dynamic_cast<const features::CoilFeature*>(&f)) {
            fj["type"] = "coil";
            fj["coil"] = writeCoil(*co);
        } else if (const auto* lo = dynamic_cast<const features::LoftFeature*>(&f)) {
            fj["type"] = "loft";
            fj["loft"] = writeLoft(*lo);
        } else if (const auto* sw = dynamic_cast<const features::SweepFeature*>(&f)) {
            fj["type"] = "sweep";
            fj["sweep"] = writeSweep(*sw);
        } else if (const auto* df = dynamic_cast<const features::DraftFeature*>(&f)) {
            fj["type"] = "draft";
            fj["draft"] = writeDraft(*df);
        } else if (const auto* th = dynamic_cast<const features::ThreadFeature*>(&f)) {
            fj["type"] = "thread";
            fj["thread"] = writeThread(*th);
        } else if (const auto* cb = dynamic_cast<const features::CombineFeature*>(&f)) {
            fj["type"] = "combine";
            fj["combine"] = writeCombine(*cb);
        } else if (const auto* spf = dynamic_cast<const features::SplitBodyFeature*>(&f)) {
            fj["type"] = "splitBody";
            fj["splitBody"] = writeSplit(*spf);
        } else if (const auto* scf = dynamic_cast<const features::ScaleFeature*>(&f)) {
            fj["type"] = "scale";
            fj["scale"] = writeScale(*scf);
        } else if (const auto* mv = dynamic_cast<const features::MoveFeature*>(&f)) {
            fj["type"] = "move";
            fj["move"] = writeMove(*mv);
        } else if (const auto* mi = dynamic_cast<const features::MirrorFeature*>(&f)) {
            fj["type"] = "mirror";
            fj["mirror"] = writeMirror(*mi);
        } else if (const auto* tk = dynamic_cast<const features::ThickenFeature*>(&f)) {
            fj["type"] = "thicken";
            fj["thicken"] = writeThicken(*tk);
        } else if (const auto* pp = dynamic_cast<const features::PressPullFeature*>(&f)) {
            fj["type"] = "pressPull";
            fj["pressPull"] = writePressPull(*pp);
        } else if (const auto* b = dynamic_cast<const features::PrimitiveFeature*>(&f)) {
            fj["type"] = "box";
            fj["box"] = writeBox(*b);
        } else if (const auto* imp = dynamic_cast<const features::ImportedBodyFeature*>(&f)) {
            fj["type"] = "import";
            Json ij = Json::object();
            ij["source"] = imp->source();
            ij["brep"] = kernel::toBrep(imp->shape());
            fj["import"] = ij;
        } else {
            throw std::runtime_error("cannot save a " + f.typeName() + " feature");
        }
        list.push(fj);
    }
    root["features"] = list;
    if (!document.appearances().empty()) {
        Json looks = Json::array();
        for (const auto& a : document.appearances()) {
            Json aj = Json::object();
            aj["at"] = vec3(a.at.x, a.at.y, a.at.z);
            aj["material"] = a.material;
            looks.push(aj);
        }
        root["appearances"] = looks;
    }
    if (!document.parameters().list().empty()) {
        Json params = Json::array();
        for (const core::Parameter& p : document.parameters().list()) {
            Json pj = Json::object();
            pj["name"] = p.name;
            pj["expression"] = p.expression;
            if (!p.comment.empty()) {
                pj["comment"] = p.comment;
            }
            params.push(pj);
        }
        root["parameters"] = params;
    }
    return root.dump();
}

void designFromJson(const std::string& text, core::Document& document) {
    if (document.timeline().size() != 0) {
        throw std::logic_error("designFromJson: document is not empty");
    }
    const Json root = Json::parse(text);
    if (root.string("format", "") != kFormat) {
        throw std::runtime_error("not a Fission540 design file");
    }
    const int version = root.at("version").integer();
    if (version > kVersion) {
        throw std::runtime_error("this design was saved by a newer Fission540 (file version " +
                                 std::to_string(version) + ")");
    }
    if (root.has("appearances")) {
        for (const Json& aj : root.at("appearances").items()) {
            const auto v = readVec3(aj.at("at"));
            document.appearances().push_back({{v[0], v[1], v[2]}, aj.at("material").string()});
        }
    }
    if (root.has("parameters")) {
        std::vector<core::Parameter> params;
        for (const Json& pj : root.at("parameters").items()) {
            core::Parameter p;
            p.name = pj.at("name").string();
            p.expression = pj.at("expression").string();
            p.comment = pj.string("comment", "");
            params.push_back(p);
        }
        document.parameters().setList(std::move(params));
    }
    core::Timeline& timeline = document.timeline();
    for (const Json& fj : root.at("features").items()) {
        const std::string type = fj.at("type").string();
        const std::string id = fj.at("id").string();
        const std::string name = fj.at("name").string();
        std::unique_ptr<core::Feature> f;
        try {
            if (type == "sketch") {
                f = readSketch(id, name, fj.at("sketch"));
            } else if (type == "extrude") {
                f = readExtrude(id, name, fj.at("extrude"));
            } else if (type == "revolve") {
                f = readRevolve(id, name, fj.at("revolve"));
            } else if (type == "dressUp") {
                f = readDressUp(id, name, fj.at("dressUp"));
            } else if (type == "axis") {
                f = readAxisFeature(id, name, fj.at("axis"));
            } else if (type == "plane") {
                f = readPlaneFeature(id, name, fj.at("plane"));
            } else if (type == "hole") {
                f = readHole(id, name, fj.at("hole"));
            } else if (type == "pattern") {
                f = readPattern(id, name, fj.at("pattern"));
            } else if (type == "rib") {
                f = readRib(id, name, fj.at("rib"));
            } else if (type == "pipe") {
                f = readPipe(id, name, fj.at("pipe"));
            } else if (type == "coil") {
                f = readCoil(id, name, fj.at("coil"));
            } else if (type == "loft") {
                f = readLoft(id, name, fj.at("loft"));
            } else if (type == "sweep") {
                f = readSweep(id, name, fj.at("sweep"));
            } else if (type == "draft") {
                f = readDraft(id, name, fj.at("draft"));
            } else if (type == "thread") {
                f = readThread(id, name, fj.at("thread"));
            } else if (type == "combine") {
                f = readCombine(id, name, fj.at("combine"));
            } else if (type == "splitBody") {
                f = readSplit(id, name, fj.at("splitBody"));
            } else if (type == "scale") {
                f = readScale(id, name, fj.at("scale"));
            } else if (type == "move") {
                f = readMove(id, name, fj.at("move"));
            } else if (type == "mirror") {
                f = readMirror(id, name, fj.at("mirror"));
            } else if (type == "thicken") {
                f = readThicken(id, name, fj.at("thicken"));
            } else if (type == "pressPull") {
                f = readPressPull(id, name, fj.at("pressPull"));
            } else if (type == "box") {
                f = readBox(id, name, fj.at("box"));
            } else if (type == "import") {
                const Json& ij = fj.at("import");
                f = std::make_unique<features::ImportedBodyFeature>(id, name, kernel::fromBrep(ij.at("brep").string()),
                                                                    ij.string("source", ""));
            } else {
                throw std::runtime_error("unknown feature type '" + type + "'");
            }
        } catch (const std::exception& e) {
            throw std::runtime_error(name + ": " + e.what());
        }
        f->setSuppressed(fj.boolean("suppressed", false));
        if (fj.has("expressions")) {
            const Json& ex = fj.at("expressions");
            std::map<std::string, std::string> expressions;
            for (const std::string& field : ex.keys()) {
                expressions[field] = ex.at(field).string();
            }
            f->setExpressions(std::move(expressions));
        }
        timeline.insert(std::move(f));
    }
    timeline.setMarker(static_cast<std::size_t>(root.number("marker", static_cast<double>(timeline.size()))));
    document.setIdCounter(root.at("nextId").integer());
}

void saveDesign(const core::Document& document, const std::string& path) {
    const std::string text = designToJson(document);
    // Write beside the target, then replace it, so a failed save keeps the old file.
    const std::string temp = path + ".saving";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("cannot write " + temp);
        }
        out << text;
        if (!out) {
            throw std::runtime_error("write failed: " + temp);
        }
    }
    if (std::rename(temp.c_str(), path.c_str()) != 0) {
        std::remove(temp.c_str());
        throw std::runtime_error("cannot replace " + path);
    }
}

void loadDesign(const std::string& path, core::Document& document) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + path);
    }
    std::ostringstream text;
    text << in.rdbuf();
    designFromJson(text.str(), document);
}

} // namespace fission::io
