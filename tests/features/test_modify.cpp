#include "fission/core/Document.h"
#include "fission/features/PrimitiveFeature.h"
#include "fission/features/DressUpFeature.h"
#include "fission/features/RevolveFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Primitives.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <memory>
#include <numbers>

using namespace fission;
using Catch::Matchers::WithinRel;
using features::DressUpFeature;
using features::RevolveFeature;

namespace {

constexpr double pi = std::numbers::pi;

// A 20 x 10 x 5 box at the origin with one dress-up feature after it.
double boxWith(const DressUpFeature::Params& params) {
    core::Document doc;
    features::PrimitiveFeature::Params box;
    box.dx = 20;
    box.dy = 10;
    box.dz = 5;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b", "Box1", box));
    doc.timeline().insert(std::make_unique<DressUpFeature>("d", "D1", params));
    doc.recompute();
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    return kernel::volume(doc.body());
}

} // namespace

TEST_CASE("Fillet rounds the picked edge", "[modify]") {
    // The edge along X at y = 0, z = 5, referred to by a point on it.
    const double v = boxWith({DressUpFeature::Kind::Fillet, {{7.0, 0.0, 5.0}}, 2.0});
    const double removed = (4.0 - pi) * 20.0; // r^2 (1 - pi/4) * length
    CHECK_THAT(v, WithinRel(1000.0 - removed, 1e-6));
}

TEST_CASE("Chamfer bevels several edges", "[modify]") {
    const double v = boxWith({DressUpFeature::Kind::Chamfer, {{7.0, 0.0, 5.0}, {7.0, 10.0, 5.0}}, 1.0});
    CHECK_THAT(v, WithinRel(1000.0 - 2.0 * 0.5 * 20.0, 1e-6));
}

TEST_CASE("Shell hollows the body through the removed face", "[modify]") {
    const double v = boxWith({DressUpFeature::Kind::Shell, {{10.0, 5.0, 5.0}}, 1.0});
    CHECK_THAT(v, WithinRel(1000.0 - 18.0 * 8.0 * 4.0, 1e-6));
}

TEST_CASE("A missing edge reference is an error, not a crash", "[modify]") {
    core::Document doc;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b", "Box1", features::PrimitiveFeature::Params{}));
    doc.timeline().insert(
        std::make_unique<DressUpFeature>("d", "D1", DressUpFeature::Params{DressUpFeature::Kind::Fillet, {{500, 500, 500}}, 1.0}));
    doc.recompute();
    CHECK(doc.timeline().at(1).state() == core::FeatureState::Error);
}

TEST_CASE("Revolve turns a profile about a sketch line or an origin axis", "[modify]") {
    // A 10 x 4 rectangle beside the Y axis on XY, plus the axis line itself.
    core::Document doc;
    auto sketch = std::make_unique<features::SketchFeature>("s", "Sketch1", kernel::Plane::xy(), "XY");
    sketch::Sketch s;
    s.addLine({2, 0}, {6, 0});
    s.addLine({6, 0}, {6, 10});
    s.addLine({6, 10}, {2, 10});
    s.addLine({2, 10}, {2, 0});
    const int axis = s.addLine({0, 0}, {0, 10}, true);
    sketch->setSketch(s);
    doc.timeline().insert(std::move(sketch));

    RevolveFeature::Params p;
    p.sketchId = "s";
    p.profiles = {{4.0, 5.0}};
    p.axisLine = axis;
    p.angle = 360.0;
    doc.timeline().insert(std::make_unique<RevolveFeature>("r", "Revolve1", p));
    doc.recompute();
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    const double tube = pi * (36.0 - 4.0) * 10.0;
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(tube, 1e-6));

    // Half a turn about the origin's Y axis gives half the volume; the file round-trips.
    p.axis = RevolveFeature::Axis::Y;
    p.angle = 180.0;
    static_cast<RevolveFeature&>(doc.timeline().at(1)).setParams(p);
    doc.timeline().insert(std::make_unique<DressUpFeature>(
        "f", "Fillet1", DressUpFeature::Params{DressUpFeature::Kind::Fillet, {kernel::Point3{0.0, 10.0, -6.0}}, 0.5}));
    doc.recompute();
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    const double filleted = kernel::volume(doc.body());
    CHECK(doc.timeline().at(2).state() == core::FeatureState::Ok);
    CHECK(filleted < tube / 2.0);
    CHECK(filleted > tube / 2.0 - 5.0);

    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK_THAT(kernel::volume(copy.body()), WithinRel(filleted, 1e-9));
    CHECK(copy.timeline().at(2).typeName() == "Fillet");
}

#include "fission/features/ConstructionAxisFeature.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/HoleFeature.h"
#include "fission/features/PatternFeature.h"

namespace {

// A 40 x 40 x 10 block, then a sketch on its top face.
void block(core::Document& doc) {
    features::PrimitiveFeature::Params box;
    box.dx = 40;
    box.dy = 40;
    box.dz = 10;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b", "Box1", box));
}

features::SketchFeature& topSketch(core::Document& doc, const std::string& id) {
    kernel::Plane top = kernel::Plane::xy();
    top.origin.z = 10;
    auto f = std::make_unique<features::SketchFeature>(id, "Sketch", top, "Face");
    return static_cast<features::SketchFeature&>(doc.timeline().insert(std::move(f)));
}

} // namespace

TEST_CASE("Holes are drilled at sketch points", "[hole]") {
    core::Document doc;
    block(doc);
    auto& sk = topSketch(doc, "s");
    sketch::Sketch s;
    s.addPoint({10, 10});
    s.addPoint({30, 30});
    s.addPoint({20, 20}, true); // construction points are not holes
    sk.setSketch(s);

    features::HoleFeature::Params p;
    p.sketchId = "s";
    p.diameter = 4;
    p.depth = 6;
    p.tipAngle = 0; // flat bottom: easy volume
    doc.timeline().insert(std::make_unique<features::HoleFeature>("h", "Hole1", p));
    doc.recompute();
    REQUIRE(doc.timeline().at(2).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(16000.0 - 2.0 * pi * 4.0 * 6.0, 1e-6));

    // Counterbored through holes; then the file round-trips.
    p.throughAll = true;
    p.kind = features::HoleFeature::Kind::Counterbore;
    p.boreDiameter = 8;
    p.boreDepth = 3;
    static_cast<features::HoleFeature&>(doc.timeline().at(2)).setParams(p);
    doc.recompute();
    REQUIRE(doc.timeline().at(2).state() == core::FeatureState::Ok);
    const double expected = 16000.0 - 2.0 * (pi * 4.0 * 10.0 + pi * (16.0 - 4.0) * 3.0);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(expected, 1e-6));
    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK_THAT(kernel::volume(copy.body()), WithinRel(expected, 1e-9));
}

TEST_CASE("A drilled hole has a 118 degree tip", "[hole]") {
    core::Document doc;
    block(doc);
    auto& sk = topSketch(doc, "s");
    sketch::Sketch s;
    s.addPoint({20, 20});
    sk.setSketch(s);
    features::HoleFeature::Params p;
    p.sketchId = "s";
    p.diameter = 4;
    p.depth = 5;
    doc.timeline().insert(std::make_unique<features::HoleFeature>("h", "Hole1", p));
    doc.recompute();
    REQUIRE(doc.timeline().at(2).state() == core::FeatureState::Ok);
    const double tip = 2.0 / std::tan(59.0 * pi / 180.0);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(16000.0 - pi * 4.0 * 5.0 - pi * 4.0 * tip / 3.0, 1e-6));
}

TEST_CASE("Patterns repeat a feature's cut", "[pattern]") {
    core::Document doc;
    block(doc);
    auto& sk = topSketch(doc, "s");
    sketch::Sketch s;
    s.addPoint({5, 5});
    sk.setSketch(s);
    features::HoleFeature::Params hole;
    hole.sketchId = "s";
    hole.diameter = 2;
    hole.throughAll = true;
    doc.timeline().insert(std::make_unique<features::HoleFeature>("h", "Hole1", hole));

    features::PatternFeature::Params p;
    p.features = {"h"};
    p.count1 = 4;
    p.spacing1 = 10;
    p.count2 = 3;
    p.spacing2 = 10;
    doc.timeline().insert(std::make_unique<features::PatternFeature>("p", "Pattern1", p));
    doc.recompute();
    REQUIRE(doc.timeline().at(3).state() == core::FeatureState::Ok);
    const double holeVolume = pi * 1.0 * 10.0;
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(16000.0 - 12.0 * holeVolume, 1e-6));

    // Circular: 6 around Z, but the source hole sits at (5, 5), so copies leave the block
    // partly; check instead a hole near the middle of a centred block.
    p.kind = features::PatternFeature::Kind::Circular;
    p.count = 4;
    p.angle = 90.0; // first and last span 90 degrees: (5,5) -> rotations of 30, 60, 90
    static_cast<features::PatternFeature&>(doc.timeline().at(3)).setParams(p);
    doc.recompute();
    REQUIRE(doc.timeline().at(3).state() == core::FeatureState::Ok);
    // Rotating (5, 5) about Z by 30/60/90 degrees: only the 90 degree copy (-5, 5) leaves
    // the block entirely; the others are partly or fully inside, so just check it changed.
    CHECK(kernel::volume(doc.body()) < 16000.0 - holeVolume);

    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK_THAT(kernel::volume(copy.body()), WithinRel(kernel::volume(doc.body()), 1e-9));
}

TEST_CASE("A sketch on an offset plane follows the plane", "[plane]") {
    core::Document doc;
    features::ConstructionPlaneFeature::Params pp;
    pp.offset = 15;
    doc.timeline().insert(std::make_unique<features::ConstructionPlaneFeature>("pl", "Plane1", pp));
    auto f = std::make_unique<features::SketchFeature>("s", "Sketch1", kernel::Plane::xy(), "Plane1");
    f->setPlaneFeatureId("pl");
    sketch::Sketch s;
    s.addCircle({0, 0}, 5);
    f->setSketch(s);
    doc.timeline().insert(std::move(f));
    features::ExtrudeFeature::Params e;
    e.sketchId = "s";
    e.profiles = {{0.0, 0.0}};
    e.distance = 4;
    doc.timeline().insert(std::make_unique<features::ExtrudeFeature>("e", "Extrude1", e));
    doc.recompute();
    REQUIRE(doc.timeline().at(2).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::boundingSize(doc.body()), WithinRel(std::sqrt(10.0 * 10.0 * 2.0 + 16.0), 1e-6));
    CHECK_THAT(static_cast<const features::SketchFeature&>(doc.timeline().at(1)).plane().origin.z, WithinRel(15.0, 1e-12));

    // Move the plane: the sketch and extrusion follow; the file keeps the link.
    pp.offset = 30;
    static_cast<features::ConstructionPlaneFeature&>(doc.timeline().at(0)).setParams(pp);
    doc.recompute();
    CHECK_THAT(static_cast<const features::SketchFeature&>(doc.timeline().at(1)).plane().origin.z, WithinRel(30.0, 1e-12));
    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK_THAT(static_cast<const features::SketchFeature&>(copy.timeline().at(1)).plane().origin.z, WithinRel(30.0, 1e-12));
}

namespace {

// A 20 x 10 rectangle sketch on XY, and an extrude of it with `p` (sketch and profile set).
double extrudeVolume(features::ExtrudeFeature::Params p, double w = 20.0, double h = 10.0) {
    core::Document doc;
    sketch::Sketch s;
    s.addLine({0, 0}, {w, 0});
    s.addLine({w, 0}, {w, h});
    s.addLine({w, h}, {0, h});
    s.addLine({0, h}, {0, 0});
    auto sk = std::make_unique<features::SketchFeature>("s", "Sketch1", kernel::Plane::xy(), "XY");
    sk->setSketch(s);
    doc.timeline().insert(std::move(sk));
    p.sketchId = "s";
    p.profiles = {{w / 2.0, h / 2.0}};
    doc.timeline().insert(std::make_unique<features::ExtrudeFeature>("e", "Extrude1", p));
    doc.recompute();
    INFO(doc.timeline().at(1).errorMessage());
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    return kernel::volume(doc.body());
}

} // namespace

TEST_CASE("Extrude taper: negative narrows, positive widens", "[modify][extrude]") {
    features::ExtrudeFeature::Params p;
    p.distance = 5.0;
    p.taper = -10.0;
    const double k = 5.0 * std::tan(10.0 * pi / 180.0);
    auto frustum = [](double a0, double b0, double a1, double b1, double h) {
        // A prismatoid with rectangular ends: h/6 (A0 + 4 Am + A1).
        return h / 6.0 * (a0 * b0 + 4.0 * ((a0 + a1) / 2.0) * ((b0 + b1) / 2.0) + a1 * b1);
    };
    CHECK_THAT(extrudeVolume(p), WithinRel(frustum(20, 10, 20 - 2 * k, 10 - 2 * k, 5), 1e-6));
    p.taper = 10.0;
    CHECK_THAT(extrudeVolume(p), WithinRel(frustum(20, 10, 20 + 2 * k, 10 + 2 * k, 5), 1e-6));
    p.extent = features::ExtrudeFeature::Extent::Symmetric;
    CHECK_THAT(extrudeVolume(p), WithinRel(2.0 * frustum(20, 10, 20 + 2 * k, 10 + 2 * k, 5), 1e-6));
}

TEST_CASE("Thin extrude: walls inside, outside or centred on the profile", "[modify][extrude]") {
    features::ExtrudeFeature::Params p;
    p.distance = 5.0;
    p.thin = true;
    p.thickness = 1.0;
    p.thinSide = features::ExtrudeFeature::ThinSide::Inside;
    CHECK_THAT(extrudeVolume(p), WithinRel((200.0 - 18.0 * 8.0) * 5.0, 1e-6));
    p.thinSide = features::ExtrudeFeature::ThinSide::Outside;
    CHECK_THAT(extrudeVolume(p), WithinRel((22.0 * 12.0 - 200.0) * 5.0, 1e-6));
    p.thinSide = features::ExtrudeFeature::ThinSide::Center;
    CHECK_THAT(extrudeVolume(p), WithinRel((21.0 * 11.0 - 19.0 * 9.0) * 5.0, 1e-6));
}

TEST_CASE("Extrude To Object and All", "[modify][extrude]") {
    core::Document doc;
    features::PrimitiveFeature::Params box;
    box.dx = 40;
    box.dy = 40;
    box.dz = 30;
    box.origin = {-10, -10, 0};
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b", "Box1", box));
    sketch::Sketch s;
    s.addCircle({10, 5}, 2.0);
    auto sk = std::make_unique<features::SketchFeature>("s", "Sketch1", kernel::Plane::xy(), "XY");
    sk->setSketch(s);
    doc.timeline().insert(std::move(sk));
    // Cut up to the box's top face (z = 30): a hole all the way through.
    features::ExtrudeFeature::Params p;
    p.sketchId = "s";
    p.profiles = {{10, 5}};
    p.operation = features::BodyOperation::Cut;
    p.extentType = features::ExtrudeFeature::ExtentType::ToObject;
    p.toFace = kernel::Point3{0, 0, 30};
    doc.timeline().insert(std::make_unique<features::ExtrudeFeature>("e", "Extrude1", p));
    doc.recompute();
    INFO(doc.timeline().at(2).errorMessage());
    REQUIRE(doc.timeline().at(2).state() == core::FeatureState::Ok);
    const double full = 40.0 * 40.0 * 30.0;
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(full - pi * 4.0 * 30.0, 1e-6));
    // All: the same, without picking anything.
    p.extentType = features::ExtrudeFeature::ExtentType::All;
    p.toFace.reset();
    static_cast<features::ExtrudeFeature&>(doc.timeline().at(2)).setParams(p);
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(full - pi * 4.0 * 30.0, 1e-6));
    // A non-parallel target is an error, not a wrong shape.
    p.extentType = features::ExtrudeFeature::ExtentType::ToObject;
    p.toFace = kernel::Point3{-10, 0, 15};
    static_cast<features::ExtrudeFeature&>(doc.timeline().at(2)).setParams(p);
    doc.recompute();
    CHECK(doc.timeline().at(2).state() == core::FeatureState::Error);
}

TEST_CASE("Hole at chosen points only", "[modify][hole]") {
    core::Document doc;
    features::PrimitiveFeature::Params box;
    box.dx = 40;
    box.dy = 20;
    box.dz = 10;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b", "Box1", box));
    sketch::Sketch s;
    const int p1 = s.addPoint({10, 10});
    s.addPoint({30, 10});
    kernel::Plane top = kernel::Plane::xy();
    top.origin = {0, 0, 10};
    auto sk = std::make_unique<features::SketchFeature>("s", "Sketch1", top, "Face");
    sk->setSketch(s);
    doc.timeline().insert(std::move(sk));
    features::HoleFeature::Params h;
    h.sketchId = "s";
    h.diameter = 4.0;
    h.throughAll = true;
    h.points = {p1};
    doc.timeline().insert(std::make_unique<features::HoleFeature>("h", "Hole1", h));
    doc.recompute();
    REQUIRE(doc.timeline().at(2).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(8000.0 - pi * 4.0 * 10.0, 1e-6));
    h.points.clear(); // all points
    static_cast<features::HoleFeature&>(doc.timeline().at(2)).setParams(h);
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(8000.0 - 2.0 * pi * 4.0 * 10.0, 1e-6));
}

TEST_CASE("Construction planes: at angle, midplane, three points, tangent", "[plane]") {
    using Kind = features::ConstructionPlaneFeature::Kind;
    using features::ConstructionPlaneFeature;
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };

    // At angle: a line along X at 0 degrees is the XY plane; 90 degrees stands it up.
    ConstructionPlaneFeature::Params a;
    a.kind = Kind::Angle;
    a.axisOrigin = kernel::Point3{0, 5, 0};
    a.axisDirection = {1, 0, 0};
    auto pl = ConstructionPlaneFeature::planeFor(a);
    REQUIRE(pl);
    CHECK(near(pl->normal.z, 1.0));
    a.angle = 90;
    pl = ConstructionPlaneFeature::planeFor(a);
    CHECK(near(std::abs(pl->normal.y), 1.0));
    CHECK(near(pl->origin.y, 5.0));

    // Midplane of two opposite faces of a block, and of two faces looking the same way.
    ConstructionPlaneFeature::Params m;
    m.kind = Kind::Midplane;
    CHECK_FALSE(ConstructionPlaneFeature::planeFor(m)); // one plane is not enough
    m.base = kernel::Plane::xy();
    m.base.normal = {0, 0, -1};
    m.base2 = ConstructionPlaneFeature::offsetPlane(kernel::Plane::xy(), 10);
    pl = ConstructionPlaneFeature::planeFor(m);
    REQUIRE(pl);
    CHECK(near(pl->origin.z, 5.0));
    CHECK(near(std::abs(pl->normal.z), 1.0));
    m.base = ConstructionPlaneFeature::offsetPlane(kernel::Plane::xy(), 4);
    pl = ConstructionPlaneFeature::planeFor(m);
    CHECK(near(pl->origin.z, 7.0));
    // Two planes meeting at right angles: the bisector, at 45 degrees.
    m.base = kernel::Plane::xy();
    m.base2 = kernel::Plane::yz();
    pl = ConstructionPlaneFeature::planeFor(m);
    CHECK(near(std::abs(pl->normal.x), std::sqrt(0.5)));
    CHECK(near(std::abs(pl->normal.z), std::sqrt(0.5)));

    // Three points.
    ConstructionPlaneFeature::Params t;
    t.kind = Kind::ThreePoints;
    t.points = {{0, 0, 3}, {10, 0, 3}, {0, 10, 3}};
    pl = ConstructionPlaneFeature::planeFor(t);
    REQUIRE(pl);
    CHECK(near(pl->normal.z, 1.0));
    CHECK(near(pl->origin.z, 3.0));
    t.points[2] = {20, 0, 3}; // in a line: no plane
    CHECK_FALSE(ConstructionPlaneFeature::planeFor(t));

    // Tangent to a cylinder (axis Z, radius 5) where it was clicked; 90 degrees on.
    ConstructionPlaneFeature::Params g;
    g.kind = Kind::Tangent;
    g.axisOrigin = kernel::Point3{0, 0, 0};
    g.radius = 5;
    g.points = {{5, 0, 2}};
    pl = ConstructionPlaneFeature::planeFor(g);
    REQUIRE(pl);
    CHECK(near(pl->origin.x, 5.0));
    CHECK(near(pl->normal.x, 1.0));
    g.angle = 90;
    pl = ConstructionPlaneFeature::planeFor(g);
    CHECK(near(pl->origin.y, 5.0));

    // Saved and read back; an incomplete plane fails its feature.
    core::Document doc;
    doc.timeline().insert(std::make_unique<ConstructionPlaneFeature>("p1", "Plane1", g));
    doc.timeline().insert(std::make_unique<ConstructionPlaneFeature>("p2", "Plane2", m));
    t.points.pop_back();
    doc.timeline().insert(std::make_unique<ConstructionPlaneFeature>("p3", "Plane3", t));
    doc.recompute();
    CHECK(doc.timeline().at(0).state() == core::FeatureState::Ok);
    CHECK(doc.timeline().at(2).state() != core::FeatureState::Ok);
    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    const auto& g2 = static_cast<const ConstructionPlaneFeature&>(copy.timeline().at(0));
    CHECK(g2.params().kind == Kind::Tangent);
    CHECK(near(g2.plane().origin.y, 5.0));
    const auto& m2 = static_cast<const ConstructionPlaneFeature&>(copy.timeline().at(1));
    CHECK(near(std::abs(m2.plane().normal.x), std::sqrt(0.5)));
}

TEST_CASE("Kernel finds vertices and straight edges", "[plane]") {
    const auto box = kernel::makeBox(10, 20, 30);
    const auto v = kernel::findVertex(box, {10.2, 19.9, 0.1}, 0.5);
    REQUIRE(v);
    CHECK(v->x == 10.0);
    CHECK(v->y == 20.0);
    CHECK_FALSE(kernel::findVertex(box, {5, 5, 0}, 0.5));
    const auto edge = kernel::findEdge(box, {5, 0, 0}, 0.1);
    REQUIRE(edge);
    const auto line = kernel::lineOfEdge(*edge);
    REQUIRE(line);
    CHECK(std::abs(std::abs(line->direction.x) - 1.0) < 1e-12);
}

TEST_CASE("Construction axes: patterns and revolves turn about them", "[axis]") {
    using Axis = features::ConstructionAxisFeature;
    core::Document doc;
    block(doc);
    auto& sk = topSketch(doc, "s");
    sketch::Sketch s;
    s.addPoint({5, 5});
    sk.setSketch(s);
    features::HoleFeature::Params hole;
    hole.sketchId = "s";
    hole.diameter = 2;
    hole.throughAll = true;
    doc.timeline().insert(std::make_unique<features::HoleFeature>("h", "Hole1", hole));
    // Up through the middle of the block, and along the hole.
    Axis::Params mid;
    mid.kind = Axis::Kind::TwoPoints;
    mid.points = {{20, 20, 0}, {20, 20, 10}};
    doc.timeline().insert(std::make_unique<Axis>("a", "Axis1", mid));
    Axis::Params along;
    along.kind = Axis::Kind::Cylinder;
    along.points = {{6, 5, 5}}; // on the hole's wall
    doc.timeline().insert(std::make_unique<Axis>("a2", "Axis2", along));
    Axis::Params edge;
    edge.kind = Axis::Kind::Edge;
    edge.points = {{20, 0, 0}};
    doc.timeline().insert(std::make_unique<Axis>("a3", "Axis3", edge));

    features::PatternFeature::Params p;
    p.kind = features::PatternFeature::Kind::Circular;
    p.features = {"h"};
    p.count = 4;
    p.axisFeatureId = "a";
    doc.timeline().insert(std::make_unique<features::PatternFeature>("p", "Pattern1", p));
    doc.recompute();
    for (std::size_t i = 0; i < doc.timeline().size(); ++i) {
        INFO(doc.timeline().at(i).name() << ": " << doc.timeline().at(i).errorMessage());
        REQUIRE(doc.timeline().at(i).state() == core::FeatureState::Ok);
    }
    // Four holes, all inside the block: about its middle, not the origin.
    const double holeVolume = pi * 1.0 * 10.0;
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(16000.0 - 4.0 * holeVolume, 1e-6));
    const auto& a2 = static_cast<const Axis&>(doc.timeline().at(4));
    REQUIRE(a2.axis());
    CHECK(std::abs(std::abs(a2.axis()->direction.z) - 1.0) < 1e-9);
    CHECK(std::abs(a2.axis()->origin.x - 5.0) < 1e-9);
    CHECK(std::abs(a2.axis()->origin.y - 5.0) < 1e-9);
    const auto& a3 = static_cast<const Axis&>(doc.timeline().at(5));
    REQUIRE(a3.axis());
    CHECK(std::abs(std::abs(a3.axis()->direction.x) - 1.0) < 1e-9);

    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK_THAT(kernel::volume(copy.body()), WithinRel(kernel::volume(doc.body()), 1e-9));
    CHECK(static_cast<const features::PatternFeature&>(copy.timeline().at(6)).params().axisFeatureId == "a");

    // Suppressing the axis fails the pattern rather than turning about Z.
    doc.timeline().at(3).setSuppressed(true);
    doc.recompute();
    CHECK(doc.timeline().at(6).state() == core::FeatureState::Error);

    // Revolve: a 2 x 4 rectangle 10 out from an axis along Y, made by two points.
    core::Document rev;
    Axis::Params yAxis;
    yAxis.kind = Axis::Kind::TwoPoints;
    yAxis.points = {{0, 0, 0}, {0, 1, 0}};
    rev.timeline().insert(std::make_unique<Axis>("ay", "Axis1", yAxis));
    sketch::Sketch r;
    r.addLine({10, 0}, {12, 0});
    r.addLine({12, 0}, {12, 4});
    r.addLine({12, 4}, {10, 4});
    r.addLine({10, 4}, {10, 0});
    auto rs = std::make_unique<features::SketchFeature>("rs", "Sketch1", kernel::Plane::xy(), "XY");
    rs->setSketch(r);
    rev.timeline().insert(std::move(rs));
    features::RevolveFeature::Params rp;
    rp.sketchId = "rs";
    rp.profiles = {{11.0, 2.0}};
    rp.axisFeatureId = "ay";
    rev.timeline().insert(std::make_unique<features::RevolveFeature>("r", "Revolve1", rp));
    rev.recompute();
    REQUIRE(rev.timeline().at(2).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::volume(rev.body()), WithinRel(pi * (144.0 - 100.0) * 4.0, 1e-6));
}

TEST_CASE("Mass properties of a box", "[properties]") {
    const auto box = kernel::makeBox(10, 20, 30, {1, 2, 3});
    const auto m = kernel::massProperties(box);
    CHECK_THAT(m.volume, WithinRel(6000.0, 1e-9));
    CHECK_THAT(m.area, WithinRel(2.0 * (200.0 + 300.0 + 600.0), 1e-9));
    CHECK_THAT(m.centre.x, WithinRel(6.0, 1e-9));
    CHECK_THAT(m.centre.y, WithinRel(12.0, 1e-9));
    CHECK_THAT(m.centre.z, WithinRel(18.0, 1e-9));
    CHECK_THAT(m.boxMax.x - m.boxMin.x, WithinRel(10.0, 1e-6));
    CHECK_THAT(m.boxMax.z - m.boxMin.z, WithinRel(30.0, 1e-6));
    // Smallest principal moment: about the long (Z) axis, V (a2 + b2) / 12.
    CHECK_THAT(m.moments[0], WithinRel(6000.0 * (100.0 + 400.0) / 12.0, 1e-9));
}

TEST_CASE("Rectangular pattern along a construction axis", "[axis][pattern]") {
    using Axis = features::ConstructionAxisFeature;
    core::Document doc;
    block(doc);
    auto& sk = topSketch(doc, "s");
    sketch::Sketch s;
    s.addPoint({5, 5});
    sk.setSketch(s);
    features::HoleFeature::Params hole;
    hole.sketchId = "s";
    hole.diameter = 2;
    hole.throughAll = true;
    doc.timeline().insert(std::make_unique<features::HoleFeature>("h", "Hole1", hole));
    Axis::Params diagonal;
    diagonal.kind = Axis::Kind::TwoPoints;
    diagonal.points = {{0, 0, 10}, {40, 40, 10}};
    doc.timeline().insert(std::make_unique<Axis>("a", "Axis1", diagonal));
    features::PatternFeature::Params p;
    p.features = {"h"};
    p.count1 = 3;
    p.spacing1 = 10.0 * std::sqrt(2.0); // (5,5) -> (15,15) -> (25,25)
    p.direction1FeatureId = "a";
    doc.timeline().insert(std::make_unique<features::PatternFeature>("p", "Pattern1", p));
    doc.recompute();
    REQUIRE(doc.timeline().at(4).state() == core::FeatureState::Ok);
    const double holeVolume = pi * 1.0 * 10.0;
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(16000.0 - 3.0 * holeVolume, 1e-6));
    CHECK(kernel::solidAt(doc.body(), {25, 25, 5}, 1e-6) == std::nullopt); // a hole there
    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK_THAT(kernel::volume(copy.body()), WithinRel(kernel::volume(doc.body()), 1e-9));
}

TEST_CASE("Patterns of bodies make new bodies", "[pattern]") {
    core::Document doc;
    block(doc);
    features::PatternFeature::Params p;
    p.objects = features::PatternFeature::Objects::Bodies;
    p.bodies = {{20, 20, 10}};
    p.count1 = 3;
    p.spacing1 = 50.0;
    p.count2 = 2;
    p.spacing2 = 50.0;
    doc.timeline().insert(std::make_unique<features::PatternFeature>("p", "Pattern1", p));
    doc.recompute();
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    CHECK(kernel::solidCount(doc.body()) == 6);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(6.0 * 16000.0, 1e-9));
    CHECK(kernel::solidAt(doc.body(), {120, 70, 5}, 1e-6).has_value()); // the far corner copy

    core::Document copy;
    io::designFromJson(io::designToJson(doc), copy);
    copy.recompute();
    CHECK(kernel::solidCount(copy.body()) == 6);

    core::Document round;
    block(round);
    features::PatternFeature::Params c;
    c.kind = features::PatternFeature::Kind::Circular;
    c.objects = features::PatternFeature::Objects::Bodies;
    c.bodies = {{20, 20, 10}};
    c.count = 4;
    round.timeline().insert(std::make_unique<features::PatternFeature>("p", "Pattern1", c));
    round.recompute();
    REQUIRE(round.timeline().at(1).state() == core::FeatureState::Ok);
    CHECK(kernel::solidCount(round.body()) == 4);
    CHECK(kernel::solidAt(round.body(), {-20, -20, 5}, 1e-6).has_value()); // turned half way round

    // Nothing picked: an error, not a silent no-op.
    c.bodies.clear();
    round.timeline().insert(std::make_unique<features::PatternFeature>("q", "Pattern2", c));
    round.recompute();
    CHECK(round.timeline().at(2).state() == core::FeatureState::Error);
}
