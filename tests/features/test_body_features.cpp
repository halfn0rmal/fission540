#include "fission/core/Document.h"
#include "fission/features/BodyFeatures.h"
#include "fission/features/PrimitiveFeature.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Booleans.h"
#include "fission/kernel/Compound.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Planar.h"
#include "fission/kernel/Primitives.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <memory>
#include <numbers>

using namespace fission;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;
using features::MirrorFeature;
using features::MoveFeature;
using features::PressPullFeature;

namespace {

// A 20 x 10 x 5 box at the origin.
kernel::Shape box() { return kernel::makeBox(20.0, 10.0, 5.0); }

} // namespace

TEST_CASE("Move translates and turns the picked body", "[body]") {
    MoveFeature::Params p;
    p.bodies = {{10.0, 5.0, 5.0}};
    p.dx = 30.0;
    p.axis = MoveFeature::Axis::Z;
    p.angle = 90.0;
    const kernel::Shape out = MoveFeature::apply(box(), p);
    CHECK_THAT(kernel::volume(out), WithinRel(1000.0, 1e-9));
    const kernel::Point3 c = kernel::boxCentre(out);
    CHECK_THAT(c.x, WithinAbs(40.0, 1e-6));
    CHECK_THAT(c.y, WithinAbs(5.0, 1e-6));
    // Turned a quarter: the box is now 10 wide in X.
    CHECK(kernel::solidAt(out, {35.0, 5.0, 2.5}, 1e-6).has_value());
    CHECK_FALSE(kernel::solidAt(out, {31.0, 5.0, 2.5}, 1e-6).has_value());
}

TEST_CASE("Copy keeps the original body", "[body]") {
    MoveFeature::Params p;
    p.bodies = {{0.0, 0.0, 0.0}};
    p.dz = 20.0;
    p.copy = true;
    const kernel::Shape out = MoveFeature::apply(box(), p);
    CHECK(kernel::solidCount(out) == 2);
    CHECK_THAT(kernel::volume(out), WithinRel(2000.0, 1e-9));
}

TEST_CASE("Move only moves the picked one of several bodies", "[body]") {
    const kernel::Shape two = kernel::makeCompound({box(), kernel::translated(box(), {0.0, 0.0, 50.0})});
    MoveFeature::Params p;
    p.bodies = {{10.0, 5.0, 55.0}};
    p.dx = 100.0;
    const kernel::Shape out = MoveFeature::apply(two, p);
    CHECK(kernel::solidCount(out) == 2);
    CHECK(kernel::solidAt(out, {10.0, 5.0, 2.5}, 1e-6).has_value());
    CHECK(kernel::solidAt(out, {110.0, 5.0, 52.5}, 1e-6).has_value());
}

TEST_CASE("A missing body reference is an error", "[body]") {
    MoveFeature::Params p;
    p.bodies = {{500.0, 0.0, 0.0}};
    CHECK_THROWS(MoveFeature::apply(box(), p));
    p.bodies.clear();
    CHECK_THROWS(MoveFeature::apply(box(), p));
}

TEST_CASE("Mirror joins a reflected copy across a plane", "[body]") {
    MirrorFeature::Params p;
    p.bodies = {{10.0, 5.0, 5.0}};
    p.plane = kernel::Plane::yz(); // the box touches it, so the halves join
    const kernel::Shape joined = MirrorFeature::apply(box(), p);
    CHECK(kernel::solidCount(joined) == 1);
    CHECK_THAT(kernel::volume(joined), WithinRel(2000.0, 1e-9));

    p.join = false;
    p.plane = kernel::Plane::xy();
    p.plane.origin = {0.0, 0.0, 10.0};
    const kernel::Shape apart = MirrorFeature::apply(box(), p);
    CHECK(kernel::solidCount(apart) == 2);
    CHECK(kernel::solidAt(apart, {10.0, 5.0, 17.5}, 1e-6).has_value());
}

TEST_CASE("Press Pull moves a flat face out and in", "[body]") {
    PressPullFeature::Params p;
    p.faces = {{10.0, 5.0, 5.0}}; // the top
    p.distance = 3.0;
    CHECK_THAT(kernel::volume(PressPullFeature::apply(box(), p)), WithinRel(20.0 * 10.0 * 8.0, 1e-6));
    p.distance = -2.0;
    const kernel::Shape lower = PressPullFeature::apply(box(), p);
    CHECK_THAT(kernel::volume(lower), WithinRel(20.0 * 10.0 * 3.0, 1e-6));
    CHECK(kernel::isValid(lower));
}

TEST_CASE("Press Pull widens a hole", "[body]") {
    const kernel::Shape drilled = kernel::cut(box(), kernel::holeTool({10.0, 5.0, 5.0}, {0.0, 0.0, -1.0}, {4.0, 5.0, 0.0}));
    const double before = kernel::volume(drilled);
    CHECK_THAT(before, WithinRel(1000.0 - std::numbers::pi * 4.0 * 5.0, 1e-4));
    PressPullFeature::Params p;
    p.faces = {{12.0, 5.0, 2.5}}; // on the hole's wall
    p.distance = -1.0;            // into the material: the hole grows
    const kernel::Shape wider = PressPullFeature::apply(drilled, p);
    CHECK_THAT(kernel::volume(wider), WithinRel(1000.0 - std::numbers::pi * 9.0 * 5.0, 1e-4));
}

TEST_CASE("Body features survive a save/load round trip", "[body][io]") {
    core::Document doc;
    features::PrimitiveFeature::Params b;
    b.dx = 20;
    b.dy = 10;
    b.dz = 5;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>(doc.nextFeatureId(), "Box1", b));
    PressPullFeature::Params pp;
    pp.faces = {{10.0, 5.0, 5.0}};
    pp.distance = 1.0;
    doc.timeline().insert(std::make_unique<PressPullFeature>(doc.nextFeatureId(), "PressPull1", pp));
    MirrorFeature::Params mi;
    mi.bodies = {{10.0, 5.0, 0.0}};
    mi.join = false;
    mi.planeName = "XZ";
    mi.plane = kernel::Plane::xz();
    doc.timeline().insert(std::make_unique<MirrorFeature>(doc.nextFeatureId(), "Mirror1", mi));
    MoveFeature::Params mv;
    mv.bodies = {{10.0, -5.0, 0.0}};
    mv.dz = 30.0;
    mv.angle = 45.0;
    mv.axis = MoveFeature::Axis::X;
    mv.copy = true;
    doc.timeline().insert(std::make_unique<MoveFeature>(doc.nextFeatureId(), "Copy1", mv));
    doc.recompute();
    for (std::size_t i = 0; i < doc.timeline().size(); ++i) {
        INFO(doc.timeline().at(i).name() << ": " << doc.timeline().at(i).errorMessage());
        REQUIRE(doc.timeline().at(i).state() == core::FeatureState::Ok);
    }
    CHECK(kernel::solidCount(doc.body()) == 3);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(3.0 * 20.0 * 10.0 * 6.0, 1e-6));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(kernel::volume(doc.body()), 1e-12));
}

TEST_CASE("Press Pull keeps the rounds along a pulled face", "[body]") {
    // The top edge at x = 0 is rounded: pulling the top up 3 keeps the round (as Fusion
    // does), the end face growing beneath it.
    const kernel::Shape plain = box();
    const kernel::Shape rounded = kernel::fillet(plain, {*kernel::findEdge(plain, {0.0, 5.0, 5.0}, 1e-6)}, 2.0);
    const double roundLoss = (4.0 - std::numbers::pi) * 10.0;
    PressPullFeature::Params p;
    p.faces = {{10.0, 5.0, 5.0}};
    p.distance = 3.0;
    const kernel::Shape up = PressPullFeature::apply(rounded, p);
    CHECK_THAT(kernel::volume(up), WithinRel(20.0 * 10.0 * 8.0 - roundLoss, 1e-6));
    CHECK(kernel::faceCount(up) == 7);
    CHECK(kernel::isValid(up));
    p.distance = -2.0;
    const kernel::Shape down = PressPullFeature::apply(rounded, p);
    CHECK_THAT(kernel::volume(down), WithinRel(20.0 * 10.0 * 3.0 - roundLoss, 1e-6));
    CHECK(kernel::isValid(down));
}

TEST_CASE("Combine joins, cuts and intersects bodies", "[body][combine]") {
    // Two 20 x 10 x 5 boxes overlapping by half their length.
    const kernel::Shape two = kernel::makeCompound({box(), kernel::translated(box(), {10.0, 0.0, 0.0})});
    features::CombineFeature::Params p;
    p.target = {0.0, 5.0, 2.5};
    p.tools = {{30.0, 5.0, 2.5}};
    CHECK_THAT(kernel::volume(features::CombineFeature::apply(two, p)), WithinRel(1500.0, 1e-9));
    CHECK(kernel::solidCount(features::CombineFeature::apply(two, p)) == 1);
    p.operation = features::CombineFeature::Operation::Cut;
    CHECK_THAT(kernel::volume(features::CombineFeature::apply(two, p)), WithinRel(500.0, 1e-9));
    p.keepTools = true;
    CHECK_THAT(kernel::volume(features::CombineFeature::apply(two, p)), WithinRel(1500.0, 1e-9));
    p.keepTools = false;
    p.operation = features::CombineFeature::Operation::Intersect;
    CHECK_THAT(kernel::volume(features::CombineFeature::apply(two, p)), WithinRel(500.0, 1e-9));
    p.tools = {p.target};
    CHECK_THROWS(features::CombineFeature::apply(two, p));
}

TEST_CASE("Split Body cuts a body in two along a plane", "[body][split]") {
    features::SplitBodyFeature::Params p;
    p.bodies = {{10.0, 5.0, 5.0}};
    p.plane = kernel::Plane::yz();
    p.plane.origin = {5.0, 0.0, 0.0};
    const kernel::Shape out = features::SplitBodyFeature::apply(box(), p);
    CHECK(kernel::solidCount(out) == 2);
    CHECK_THAT(kernel::volume(out), WithinRel(1000.0, 1e-9));
    CHECK(kernel::solidAt(out, {2.0, 5.0, 2.5}, 1e-6) != kernel::solidAt(out, {8.0, 5.0, 2.5}, 1e-6));
    p.plane.origin = {50.0, 0.0, 0.0};
    CHECK_THROWS(features::SplitBodyFeature::apply(box(), p));
    // Far from the plane's own origin.
    const kernel::Shape far = kernel::translated(box(), {0.0, 500.0, 0.0});
    p.bodies = {{10.0, 505.0, 5.0}};
    p.plane.origin = {5.0, 0.0, 0.0};
    CHECK(kernel::solidCount(features::SplitBodyFeature::apply(far, p)) == 2);
}

TEST_CASE("Scale about the middle or the origin", "[body][scale]") {
    features::ScaleFeature::Params p;
    p.bodies = {{10.0, 5.0, 5.0}};
    p.factor = 2.0;
    const kernel::Shape mid = features::ScaleFeature::apply(box(), p);
    CHECK_THAT(kernel::volume(mid), WithinRel(8000.0, 1e-9));
    CHECK_THAT(kernel::boxCentre(mid).x, WithinAbs(10.0, 1e-9));
    p.aboutOrigin = true;
    CHECK_THAT(kernel::boxCentre(features::ScaleFeature::apply(box(), p)).x, WithinAbs(20.0, 1e-9));
}

TEST_CASE("Combine, Split and Scale survive a save/load round trip", "[body][io]") {
    core::Document doc;
    features::PrimitiveFeature::Params b;
    b.dx = 20;
    b.dy = 10;
    b.dz = 5;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>(doc.nextFeatureId(), "Box1", b));
    features::SplitBodyFeature::Params sp;
    sp.bodies = {{10.0, 5.0, 5.0}};
    sp.planeName = "YZ";
    sp.plane = kernel::Plane::yz();
    sp.plane.origin = {5.0, 0.0, 0.0};
    doc.timeline().insert(std::make_unique<features::SplitBodyFeature>(doc.nextFeatureId(), "Split1", sp));
    features::ScaleFeature::Params sc;
    sc.bodies = {{2.0, 5.0, 5.0}};
    sc.factor = 0.5;
    doc.timeline().insert(std::make_unique<features::ScaleFeature>(doc.nextFeatureId(), "Scale1", sc));
    features::CombineFeature::Params co;
    co.target = {15.0, 5.0, 5.0};
    co.tools = {{2.5, 5.0, 3.75}};
    co.operation = features::CombineFeature::Operation::Join;
    co.keepTools = true;
    doc.timeline().insert(std::make_unique<features::CombineFeature>(doc.nextFeatureId(), "Combine1", co));
    doc.recompute();
    for (std::size_t i = 0; i < doc.timeline().size(); ++i) {
        INFO(doc.timeline().at(i).name() << ": " << doc.timeline().at(i).errorMessage());
        REQUIRE(doc.timeline().at(i).state() == core::FeatureState::Ok);
    }
    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(kernel::volume(doc.body()), 1e-12));
}

TEST_CASE("Measuring: lengths, areas, distances and angles", "[measure]") {
    const kernel::Shape b = box();
    const auto top = *kernel::findFace(b, {10.0, 5.0, 5.0}, 1e-6);
    const auto bottom = *kernel::findFace(b, {10.0, 5.0, 0.0}, 1e-6);
    const auto side = *kernel::findFace(b, {0.0, 5.0, 2.5}, 1e-6);
    const auto edge = *kernel::findEdge(b, {10.0, 0.0, 5.0}, 1e-6);
    CHECK_THAT(kernel::edgeLength(edge), WithinRel(20.0, 1e-9));
    CHECK_THAT(kernel::surfaceArea(top), WithinRel(200.0, 1e-9));
    CHECK_THAT(kernel::closest(top, bottom).distance, WithinAbs(5.0, 1e-9));
    CHECK_THAT(*kernel::angleBetween(top, bottom), WithinAbs(0.0, 1e-9));
    CHECK_THAT(*kernel::angleBetween(top, side), WithinAbs(std::numbers::pi / 2.0, 1e-9));
    CHECK_THAT(*kernel::angleBetween(edge, top), WithinAbs(0.0, 1e-9)); // the edge lies along the face
    CHECK_THAT(*kernel::angleBetween(edge, side), WithinAbs(std::numbers::pi / 2.0, 1e-9));
}

TEST_CASE("Draft tilts a side face about the neutral plane", "[body][draft]") {
    features::DraftFeature::Params p;
    p.faces = {{20.0, 5.0, 2.5}}; // the end face at x = 20
    p.plane = kernel::Plane::xy(); // hinged at the bottom, pulled up
    p.angle = 5.0;
    const kernel::Shape out = features::DraftFeature::apply(box(), p);
    CHECK(kernel::isValid(out));
    // A wedge of 5 x (5 tan 5deg) / 2 over the 10 mm width comes off (or on).
    const double wedge = 0.5 * 5.0 * 5.0 * std::tan(5.0 * std::numbers::pi / 180.0) * 10.0;
    CHECK_THAT(std::abs(kernel::volume(out) - 1000.0), WithinRel(wedge, 1e-6));
}

TEST_CASE("Thread: a shaft and a hole get modeled threads", "[thread]") {
    using kernel::PlanarCurve;
    auto circle = [](double r) {
        PlanarCurve c;
        c.kind = PlanarCurve::Kind::Circle;
        c.r = r;
        return c;
    };
    // An M10 shaft, 12 long.
    const auto disc = kernel::buildProfiles(kernel::Plane::xy(), {circle(5.0)});
    REQUIRE(disc.size() == 1);
    const kernel::Shape shaft = kernel::extrude({disc[0].face}, {0, 0, 1}, 0.0, 12.0);
    const auto info = kernel::cylinderOf(*kernel::findFace(shaft, {5.0, 0.0, 6.0}, 1e-6));
    REQUIRE(info);
    CHECK(info->external);
    CHECK_THAT(info->radius, WithinRel(5.0, 1e-9));
    CHECK_THAT(info->length, WithinRel(12.0, 1e-9));
    CHECK(kernel::isoCoarsePitch(2.0 * info->radius) == 1.5);
    CHECK(kernel::isoCoarsePitch(6.1) == 1.0);

    features::ThreadFeature::Params p;
    p.face = {5.0, 0.0, 6.0};
    p.pitch = 1.5;
    const kernel::Shape threaded = features::ThreadFeature::apply(shaft, p);
    CHECK(kernel::isValid(threaded));
    const double full = kernel::volume(shaft);
    const double cut = full - kernel::volume(threaded);
    // The groove: a 60 degree V 0.92 deep (tip flat P/16) round the shaft: about 1/3 of
    // the outer ring's cross-section, a few percent of the shaft.
    CHECK(cut > 0.05 * full);
    CHECK(cut < 0.25 * full);

    // Half the length, from the top end: about half as much removed, the bottom untouched.
    p.face = {5.0, 0.0, 11.0};
    p.length = 6.0;
    const kernel::Shape part = features::ThreadFeature::apply(shaft, p);
    const double partCut = full - kernel::volume(part);
    CHECK(partCut > 0.4 * cut);
    CHECK(partCut < 0.6 * cut);
    CHECK(kernel::findFace(part, {5.0, 0.0, 2.0}, 1e-6).has_value());

    // A 10 mm hole through a 20 mm block: threaded outward, so the block loses material.
    std::vector<PlanarCurve> plate;
    for (const auto& [x0, y0, x1, y1] : {std::array{-10.0, -10.0, 10.0, -10.0}, {10.0, -10.0, 10.0, 10.0},
                                         {10.0, 10.0, -10.0, 10.0}, {-10.0, 10.0, -10.0, -10.0}}) {
        PlanarCurve l;
        l.x0 = x0;
        l.y0 = y0;
        l.x1 = x1;
        l.y1 = y1;
        plate.push_back(l);
    }
    plate.push_back(circle(5.0));
    auto regions = kernel::buildProfiles(kernel::Plane::xy(), plate);
    const int holed = kernel::findProfile(kernel::Plane::xy(), regions, 8.0, 8.0);
    REQUIRE(holed >= 0);
    const kernel::Shape block = kernel::extrude({regions[static_cast<std::size_t>(holed)].face}, {0, 0, 1}, 0.0, 8.0);
    const auto hole = kernel::cylinderOf(*kernel::findFace(block, {5.0, 0.0, 4.0}, 1e-6));
    REQUIRE(hole);
    CHECK_FALSE(hole->external);
    p.face = {5.0, 0.0, 4.0};
    p.length = 0.0;
    const kernel::Shape tapped = features::ThreadFeature::apply(block, p);
    CHECK(kernel::isValid(tapped));
    CHECK(kernel::volume(tapped) < kernel::volume(block) - 10.0);

    // Not a cylinder: refused.
    p.face = {0.0, 0.0, 8.0};
    CHECK_THROWS_AS(features::ThreadFeature::apply(block, p), kernel::KernelError);
}

TEST_CASE("Primitives combine with the body and survive a save/load round trip", "[body][io]") {
    using features::PrimitiveFeature;
    core::Document doc;
    PrimitiveFeature::Params box;
    box.dx = 40;
    box.dy = 40;
    box.dz = 10;
    doc.timeline().insert(std::make_unique<PrimitiveFeature>(doc.nextFeatureId(), "Box1", box));
    PrimitiveFeature::Params hole;
    hole.kind = PrimitiveFeature::Kind::Cylinder;
    hole.diameter = 10;
    hole.height = 10;
    hole.origin = {20, 20, 0};
    hole.operation = features::BodyOperation::Cut;
    doc.timeline().insert(std::make_unique<PrimitiveFeature>(doc.nextFeatureId(), "Cylinder1", hole));
    PrimitiveFeature::Params ball;
    ball.kind = PrimitiveFeature::Kind::Sphere;
    ball.diameter = 10;
    ball.origin = {100, 0, 0};
    ball.operation = features::BodyOperation::NewBody;
    doc.timeline().insert(std::make_unique<PrimitiveFeature>(doc.nextFeatureId(), "Sphere1", ball));
    PrimitiveFeature::Params ring;
    ring.kind = PrimitiveFeature::Kind::Torus;
    ring.diameter = 30;
    ring.tubeDiameter = 4;
    ring.origin = {0, 100, 0};
    ring.up = {0, -1, 0};
    ring.operation = features::BodyOperation::NewBody;
    doc.timeline().insert(std::make_unique<PrimitiveFeature>(doc.nextFeatureId(), "Torus1", ring));
    doc.recompute();
    for (std::size_t i = 0; i < doc.timeline().size(); ++i) {
        INFO(doc.timeline().at(i).name() << ": " << doc.timeline().at(i).errorMessage());
        REQUIRE(doc.timeline().at(i).state() == core::FeatureState::Ok);
    }
    CHECK(doc.timeline().at(1).typeName() == "Cylinder");
    CHECK(kernel::solidCount(doc.body()) == 3);
    const double pi = std::numbers::pi;
    const double expected = 40.0 * 40.0 * 10.0 - pi * 25.0 * 10.0 + 4.0 / 3.0 * pi * 125.0 + 2.0 * pi * pi * 15.0 * 4.0;
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(expected, 1e-6));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(expected, 1e-9));
    // Expressions reach the panel's fields by label.
    auto* first = dynamic_cast<PrimitiveFeature*>(&loaded.timeline().at(0));
    REQUIRE(first != nullptr);
    CHECK(first->setNumber("Height", 20.0));
    loaded.recompute();
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(expected + 40.0 * 40.0 * 10.0, 1e-6));
}

TEST_CASE("Thicken gives faces a thickness, flat or curved, and survives a round trip", "[body][io]") {
    // The top of the box, 2 up: a new 20 x 10 x 2 body above it.
    features::ThickenFeature::Params p;
    p.faces = {{10.0, 5.0, 5.0}};
    p.thickness = 2.0;
    const kernel::Shape up = features::ThickenFeature::apply(box(), p);
    CHECK(kernel::solidCount(up) == 2);
    CHECK_THAT(kernel::volume(up), WithinRel(20.0 * 10.0 * 7.0, 1e-6));
    // Two touching faces (top and front) make one bent plate; negative goes into the body.
    p.faces = {{10.0, 5.0, 5.0}, {10.0, 0.0, 2.5}};
    p.thickness = -1.0;
    const kernel::Shape inward = features::ThickenFeature::tool(box(), p);
    CHECK(kernel::solidCount(inward) == 1);
    CHECK_THAT(kernel::volume(inward), WithinRel(20.0 * (10.0 * 1.0 + 4.0 * 1.0), 1e-6));
    // Symmetric: half each side; Join adds only the outer half.
    p.faces = {{10.0, 5.0, 5.0}};
    p.thickness = 2.0;
    p.symmetric = true;
    CHECK_THAT(kernel::volume(features::ThickenFeature::tool(box(), p)), WithinRel(400.0, 1e-6));
    p.operation = features::BodyOperation::Join;
    const kernel::Shape joined = features::ThickenFeature::apply(box(), p);
    CHECK(kernel::solidCount(joined) == 1);
    CHECK_THAT(kernel::volume(joined), WithinRel(20.0 * 10.0 * 6.0, 1e-6));
    // A curved face: a cylinder's side, 1 thick outwards, is a tube.
    const kernel::Shape cyl = kernel::makeCylinder({0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 5.0, 10.0);
    features::ThickenFeature::Params c;
    c.faces = {{5.0, 0.0, 5.0}};
    c.thickness = 1.0;
    CHECK_THAT(kernel::volume(features::ThickenFeature::tool(cyl, c)),
               WithinRel(std::numbers::pi * (36.0 - 25.0) * 10.0, 1e-4));

    core::Document doc;
    features::PrimitiveFeature::Params b;
    b.dx = 20;
    b.dy = 10;
    b.dz = 5;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>(doc.nextFeatureId(), "Box1", b));
    features::ThickenFeature::Params t;
    t.faces = {{10.0, 5.0, 5.0}};
    t.thickness = 3.0;
    t.symmetric = true;
    t.operation = features::BodyOperation::Join;
    doc.timeline().insert(std::make_unique<features::ThickenFeature>(doc.nextFeatureId(), "Thicken1", t));
    doc.recompute();
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(20.0 * 10.0 * 6.5, 1e-6));
    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(kernel::volume(doc.body()), 1e-12));
}
