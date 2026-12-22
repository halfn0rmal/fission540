#include "fission/core/Document.h"
#include "fission/core/Json.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/ImportedBodyFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Primitives.h"
#include "fission/kernel/Properties.h"
#include "fission/sketch/Edit.h"
#include "fission/sketch/Solver.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <filesystem>
#include <memory>
#include <numbers>

using namespace fission;
using Catch::Matchers::WithinRel;

namespace {

void buildDesign(core::Document& doc) {
    sketch::Sketch s;
    const int l0 = s.addLine({0, 0}, {30, 0});
    const int l1 = s.addLine({30, 0}, {30, 20});
    const int l2 = s.addLine({30, 20}, {0, 20});
    const int l3 = s.addLine({0, 20}, {0, 0});
    const int lines[] = {l0, l1, l2, l3};
    for (int i = 0; i < 4; ++i) {
        sketch::Constraint c;
        c.type = sketch::ConstraintType::Coincident;
        c.a = {lines[i], sketch::Role::End};
        c.b = {lines[(i + 1) % 4], sketch::Role::Start};
        REQUIRE(sketch::addConstraint(s, c) == sketch::AddStatus::Added);
    }
    sketch::Constraint width;
    width.type = sketch::ConstraintType::Distance;
    width.a = {l0, sketch::Role::Edge};
    width.value = 30.0;
    REQUIRE(sketch::addConstraint(s, width) == sketch::AddStatus::Added);
    sketch::Constraint driven;
    driven.type = sketch::ConstraintType::Distance;
    driven.a = {l1, sketch::Role::Edge};
    driven.driving = false;
    REQUIRE(sketch::addConstraint(s, driven) == sketch::AddStatus::Added);
    s.addArc({15, 10}, {20, 10}, {10, 10}, true); // construction arc

    kernel::Plane plane = kernel::Plane::xz();
    plane.origin = {0, 5, 0};
    auto sketchFeature = std::make_unique<features::SketchFeature>(doc.nextFeatureId(), "Sketch1", plane, "XZ");
    sketchFeature->setSketch(s);
    const std::string sketchId = sketchFeature->id();
    doc.timeline().insert(std::move(sketchFeature));

    features::ExtrudeFeature::Params p;
    p.sketchId = sketchId;
    p.profiles = {{5.0, 5.0}};
    p.extent = features::ExtrudeFeature::Extent::Symmetric;
    p.distance = 4.0;
    doc.timeline().insert(std::make_unique<features::ExtrudeFeature>(doc.nextFeatureId(), "Extrude1", p));

    doc.timeline().insert(std::make_unique<features::ImportedBodyFeature>(
        doc.nextFeatureId(), "Imported", kernel::makeBox(2, 2, 2, {100, 0, 0}), "/tmp/x.step"));
    doc.timeline().at(2).setSuppressed(true);
}

} // namespace

TEST_CASE("Design survives a save/load round trip", "[io][design]") {
    core::Document original;
    buildDesign(original);
    original.recompute();
    const double volume = kernel::volume(original.body());
    REQUIRE_THAT(volume, WithinRel(30.0 * 20.0 * 8.0, 1e-9));

    const std::string text = io::designToJson(original);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();

    REQUIRE(loaded.timeline().size() == 3);
    CHECK(loaded.timeline().marker() == original.timeline().marker());
    CHECK(loaded.idCounter() == original.idCounter());
    CHECK(loaded.timeline().at(2).isSuppressed());
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(loaded.timeline().at(i).id() == original.timeline().at(i).id());
        CHECK(loaded.timeline().at(i).name() == original.timeline().at(i).name());
    }
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(volume, 1e-12));

    const auto& a = static_cast<const features::SketchFeature&>(original.timeline().at(0));
    const auto& b = static_cast<const features::SketchFeature&>(loaded.timeline().at(0));
    CHECK(b.planeName() == "XZ");
    CHECK(b.plane().origin.y == 5.0);
    CHECK(b.sketch().geometryCount() == a.sketch().geometryCount());
    CHECK(b.sketch().geometry(0).external);
    CHECK(b.sketch().geometries().back().construction);
    CHECK(b.sketch().constraints().size() == a.sketch().constraints().size());
    CHECK_FALSE(b.sketch().constraints().back().driving);

    // Saving the loaded design gives the same text.
    CHECK(io::designToJson(loaded) == text);

    // Unsuppressing the import shows its geometry came through.
    loaded.timeline().at(2).setSuppressed(false);
    loaded.recompute();
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(volume + 8.0, 1e-9));
}

TEST_CASE("Design files: saving to disk, and bad input", "[io][design]") {
    core::Document original;
    buildDesign(original);
    const auto path = std::filesystem::temp_directory_path() / "fission540-test-design.f540";
    io::saveDesign(original, path.string());
    core::Document loaded;
    io::loadDesign(path.string(), loaded);
    CHECK(loaded.timeline().size() == 3);
    std::filesystem::remove(path);

    core::Document empty;
    CHECK_THROWS(io::designFromJson("{\"format\": \"something-else\"}", empty));
    CHECK_THROWS(io::designFromJson("not json", empty));
    CHECK_THROWS(io::designFromJson(R"({"format": "fission540-design", "version": 99, "features": []})", empty));
    CHECK_THROWS(io::designFromJson(
        R"({"format": "fission540-design", "version": 1, "nextId": 2, "features": [{"type": "wormhole", "id": "f1", "name": "W"}]})",
        empty));
    CHECK_THROWS(io::loadDesign("/nonexistent/path.f540", empty));
}

TEST_CASE("Ellipses are saved, loaded and extruded", "[io][design]") {
    core::Document doc;
    sketch::Sketch s;
    s.addEllipse({0, 0}, {15, 0}, 5);
    auto sketchFeature =
        std::make_unique<features::SketchFeature>(doc.nextFeatureId(), "Sketch1", kernel::Plane::xy(), "XY");
    sketchFeature->setSketch(s);
    const std::string sketchId = sketchFeature->id();
    doc.timeline().insert(std::move(sketchFeature));
    features::ExtrudeFeature::Params p;
    p.sketchId = sketchId;
    p.profiles = {{0.0, 0.0}};
    p.distance = 2.0;
    doc.timeline().insert(std::make_unique<features::ExtrudeFeature>(doc.nextFeatureId(), "Extrude1", p));
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(std::numbers::pi * 15.0 * 5.0 * 2.0, 1e-6));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    const auto& b = static_cast<const features::SketchFeature&>(loaded.timeline().at(0));
    CHECK(b.sketch().geometries().back().type == sketch::GeomType::Ellipse);
    CHECK(b.sketch().geometries().back().r == 5.0);
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(kernel::volume(doc.body()), 1e-12));
}

TEST_CASE("A trimmed ellipse extrudes, saves and loads as an elliptical arc", "[io][design]") {
    core::Document doc;
    sketch::Sketch s;
    const int e = s.addEllipse({0, 0}, {15, 0}, 5);
    const int l = s.addLine({0, -8}, {0, 8});
    REQUIRE(sketch::trim(s, e, {14, 1}));  // keep the left half
    REQUIRE(sketch::trim(s, l, {0, 7}));   // and the line only between the ends
    REQUIRE(sketch::trim(s, l, {0, -7}));
    REQUIRE(s.geometry(e).type == sketch::GeomType::EllipticalArc);
    auto sketchFeature =
        std::make_unique<features::SketchFeature>(doc.nextFeatureId(), "Sketch1", kernel::Plane::xy(), "XY");
    sketchFeature->setSketch(s);
    const std::string sketchId = sketchFeature->id();
    doc.timeline().insert(std::move(sketchFeature));
    features::ExtrudeFeature::Params p;
    p.sketchId = sketchId;
    p.profiles = {{-5.0, 0.0}};
    p.distance = 2.0;
    doc.timeline().insert(std::make_unique<features::ExtrudeFeature>(doc.nextFeatureId(), "Extrude1", p));
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(std::numbers::pi * 15.0 * 5.0, 1e-6));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    const auto& b = static_cast<const features::SketchFeature&>(loaded.timeline().at(0));
    CHECK(b.sketch().geometry(e).type == sketch::GeomType::EllipticalArc);
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinRel(kernel::volume(doc.body()), 1e-12));
}
