#include "fission/core/Document.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/features/SweepLoftFeatures.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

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
