#include "fission/core/Document.h"
#include "fission/features/BoxFeature.h"
#include "fission/features/DressUpFeature.h"
#include "fission/features/RevolveFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Primitives.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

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
    features::BoxFeature::Params box;
    box.dx = 20;
    box.dy = 10;
    box.dz = 5;
    doc.timeline().insert(std::make_unique<features::BoxFeature>("b", "Box1", box));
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
    doc.timeline().insert(std::make_unique<features::BoxFeature>("b", "Box1", features::BoxFeature::Params{}));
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
