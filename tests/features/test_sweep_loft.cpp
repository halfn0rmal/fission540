#include "fission/core/Document.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/features/PrimitiveFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/features/SweepLoftFeatures.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <memory>
#include <numbers>

using namespace fission;
using Catch::Matchers::WithinRel;

namespace {

void square(sketch::Sketch& s, double half) {
    s.addLine({-half, -half}, {half, -half});
    s.addLine({half, -half}, {half, half});
    s.addLine({half, half}, {-half, half});
    s.addLine({-half, half}, {-half, -half});
}

void addSketch(core::Document& doc, const std::string& id, const kernel::Plane& plane, const sketch::Sketch& s) {
    auto f = std::make_unique<features::SketchFeature>(id, id, plane, "XY");
    f->setSketch(s);
    doc.timeline().insert(std::move(f));
}

double bodyVolume(core::Document& doc) {
    doc.recompute();
    for (std::size_t i = 0; i < doc.timeline().size(); ++i) {
        INFO(doc.timeline().at(i).name() << ": " << doc.timeline().at(i).errorMessage());
        REQUIRE(doc.timeline().at(i).state() == core::FeatureState::Ok);
    }
    return kernel::volume(doc.body());
}

} // namespace

TEST_CASE("Loft between a square and a smaller one above it", "[loft]") {
    core::Document doc;
    sketch::Sketch bottom;
    square(bottom, 10.0);
    sketch::Sketch top;
    square(top, 5.0);
    addSketch(doc, "s1", kernel::Plane::xy(), bottom);
    kernel::Plane up = kernel::Plane::xy();
    up.origin = {0, 0, 30};
    addSketch(doc, "s2", up, top);
    features::LoftFeature::Params p;
    p.sections = {{"s1", 0, 0}, {"s2", 0, 0}};
    p.ruled = true;
    doc.timeline().insert(std::make_unique<features::LoftFeature>("l", "Loft1", p));
    // A square frustum: h/3 (A1 + A2 + sqrt(A1 A2)).
    CHECK_THAT(bodyVolume(doc), WithinRel(30.0 / 3.0 * (400.0 + 100.0 + 200.0), 1e-6));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    CHECK_THAT(bodyVolume(loaded), WithinRel(7000.0, 1e-6));
    CHECK(io::designToJson(loaded) == text);
}

TEST_CASE("Sweep a circle up a line and round a bend", "[sweep]") {
    core::Document doc;
    sketch::Sketch profile;
    profile.addCircle({0, 0}, 2.0);
    addSketch(doc, "p", kernel::Plane::xy(), profile);
    // The path on XZ (u = x, v = z): up 20, then a quarter turn of radius 10.
    sketch::Sketch path;
    const int line = path.addLine({0, 0}, {0, 20});
    path.addArc({10, 20}, {10, 30}, {0, 20});
    addSketch(doc, "path", kernel::Plane::xz(), path);
    features::SweepFeature::Params p;
    p.profile = {"p", 0, 0};
    p.pathSketchId = "path";
    p.pathCurve = line;
    doc.timeline().insert(std::make_unique<features::SweepFeature>("w", "Sweep1", p));
    // Pappus: the disc's area times the length its centre travels.
    const double area = std::numbers::pi * 4.0;
    CHECK_THAT(bodyVolume(doc), WithinRel(area * (20.0 + std::numbers::pi * 5.0), 1e-4));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    CHECK(io::designToJson(loaded) == text);
}

TEST_CASE("Pipe along a line and a bend, solid and hollow", "[pipe]") {
    core::Document doc;
    sketch::Sketch path;
    const int line = path.addLine({0, 0}, {0, 20});
    path.addArc({10, 20}, {10, 30}, {0, 20});
    addSketch(doc, "path", kernel::Plane::xz(), path);
    features::PipeFeature::Params p;
    p.pathSketchId = "path";
    p.pathCurve = line;
    p.diameter = 4.0;
    doc.timeline().insert(std::make_unique<features::PipeFeature>("pp", "Pipe1", p));
    const double length = 20.0 + std::numbers::pi * 5.0;
    CHECK_THAT(bodyVolume(doc), WithinRel(std::numbers::pi * 4.0 * length, 1e-4));
    p.wall = 0.5;
    static_cast<features::PipeFeature&>(doc.timeline().at(1)).setParams(p);
    CHECK_THAT(bodyVolume(doc), WithinRel(std::numbers::pi * (4.0 - 2.25) * length, 1e-4));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    CHECK(io::designToJson(loaded) == text);
}

TEST_CASE("Coil around a sketch circle", "[coil]") {
    core::Document doc;
    sketch::Sketch s;
    const int circle = s.addCircle({0, 0}, 10.0);
    addSketch(doc, "s", kernel::Plane::xy(), s);
    features::CoilFeature::Params p;
    p.sketchId = "s";
    p.circle = circle;
    p.turns = 4.0;
    p.height = 20.0;
    p.section = 2.0;
    doc.timeline().insert(std::make_unique<features::CoilFeature>("c", "Coil1", p));
    // Pappus again: the wire's area times the helix length.
    const double helix = 4.0 * std::hypot(2.0 * std::numbers::pi * 10.0, 5.0);
    CHECK_THAT(bodyVolume(doc), WithinRel(std::numbers::pi * helix, 1e-3));
    CHECK(kernel::isValid(doc.body()));
    p.section = 6.0; // the turns would run into each other
    static_cast<features::CoilFeature&>(doc.timeline().at(1)).setParams(p);
    doc.recompute();
    CHECK(doc.timeline().at(1).state() == core::FeatureState::Error);
}

TEST_CASE("Rib fills between a line and an L bracket; Web stretches to the wall", "[rib]") {
    core::Document doc;
    features::PrimitiveFeature::Params base;
    base.dx = 40;
    base.dy = 20;
    base.dz = 5;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b1", "Box1", base));
    features::PrimitiveFeature::Params wall;
    wall.dx = 5;
    wall.dy = 20;
    wall.dz = 40;
    wall.operation = features::BodyOperation::Join;
    doc.timeline().insert(std::make_unique<features::PrimitiveFeature>("b2", "Box2", wall));
    const double bracket = 40.0 * 20.0 * 5.0 + 5.0 * 20.0 * 35.0;
    REQUIRE_THAT(bodyVolume(doc), WithinRel(bracket, 1e-9));

    // On XZ through the middle (u = x, v = z): a diagonal from the wall to the base.
    kernel::Plane mid = kernel::Plane::xz();
    mid.origin = {0.0, 10.0, 0.0};
    sketch::Sketch side;
    const int diagonal = side.addLine({5.0, 25.0}, {25.0, 5.0});
    addSketch(doc, "side", mid, side);
    features::RibFeature::Params r;
    r.sketchId = "side";
    r.curves = {diagonal};
    r.thickness = 2.0;
    doc.timeline().insert(std::make_unique<features::RibFeature>("r", "Rib1", r));
    // The triangle under the diagonal (legs 20), 2 thick.
    CHECK_THAT(bodyVolume(doc), WithinRel(bracket + 200.0 * 2.0, 1e-6));
    CHECK(kernel::solidCount(doc.body()) == 1);

    // On the base's top: a line from x = 10 to 30 along y = 4. Its wall end stretches to
    // the wall at x = 5; its free end stays at 30. 2 wide, 10 up.
    kernel::Plane top = kernel::Plane::xy();
    top.origin = {0.0, 0.0, 5.0};
    sketch::Sketch plan;
    const int line = plan.addLine({10.0, 4.0}, {30.0, 4.0});
    addSketch(doc, "plan", top, plan);
    features::RibFeature::Params w;
    w.kind = features::RibFeature::Kind::Web;
    w.sketchId = "plan";
    w.curves = {line};
    w.thickness = 2.0;
    w.depth = 10.0;
    doc.timeline().insert(std::make_unique<features::RibFeature>("w", "Web1", w));
    CHECK_THAT(bodyVolume(doc), WithinRel(bracket + 400.0 + 25.0 * 2.0 * 10.0, 1e-6));
    CHECK(doc.timeline().at(5).typeName() == "Web");

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    CHECK_THAT(bodyVolume(loaded), WithinRel(bracket + 400.0 + 500.0, 1e-6));
    CHECK(io::designToJson(loaded) == text);

    // A curve facing away from the body is an error.
    sketch::Sketch away;
    const int far = away.addLine({60.0, 60.0}, {70.0, 70.0});
    features::RibFeature::Params bad = r;
    auto* sideSketch = dynamic_cast<features::SketchFeature*>(doc.timeline().find("side"));
    sideSketch->setSketch(away);
    bad.curves = {far};
    static_cast<features::RibFeature&>(doc.timeline().at(3)).setParams(bad);
    doc.recompute();
    CHECK(doc.timeline().at(3).state() == core::FeatureState::Error);
}
