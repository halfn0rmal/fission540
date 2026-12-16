#include "fission/core/Document.h"
#include "fission/core/Expression.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/kernel/Properties.h"
#include "fission/io/DesignFile.h"
#include "fission/sketch/Solver.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <memory>

using namespace fission;
using Catch::Matchers::WithinAbs;

TEST_CASE("Expressions: numbers, units, names and functions", "[parameters]") {
    const core::ValueLookup lookup = [](const std::string& n) -> std::optional<double> {
        if (n == "width") {
            return 40.0;
        }
        return std::nullopt;
    };
    auto eval = [&](const char* text) { return core::evaluate(text, lookup); };
    CHECK(*eval("12.5") == 12.5);
    CHECK(*eval("2 * (3 + 4)") == 14.0);
    CHECK(*eval("-width / 4") == -10.0);
    CHECK(*eval("1 in") == 25.4);
    CHECK(*eval("2cm + 5 mm") == 25.0);
    CHECK(*eval("width/2 + 1 in") == 45.4);
    CHECK(*eval("2^3") == 8.0);
    CHECK_THAT(*eval("sqrt(16) + max(1, width, 3) + cos(60)"), WithinAbs(44.5, 1e-12));
    CHECK_THAT(*eval("pi rad"), WithinAbs(180.0, 1e-12));
    std::string error;
    CHECK_FALSE(core::evaluate("height * 2", lookup, &error));
    CHECK(error.find("height") != std::string::npos);
    CHECK_FALSE(eval("2 +"));
    CHECK_FALSE(eval("(1"));
    CHECK_FALSE(eval("1 / 0"));
    CHECK(core::isPlainNumber("-3.5"));
    CHECK_FALSE(core::isPlainNumber("w*2"));
    CHECK(core::isValidName("plate_w2"));
    CHECK_FALSE(core::isValidName("mm"));
    CHECK_FALSE(core::isValidName("2x"));
    CHECK(core::namesIn("a + b*sqrt(c)") == std::vector<std::string>{"a", "b", "c"});
}

TEST_CASE("Parameters evaluate in dependency order; cycles are errors", "[parameters]") {
    core::Parameters ps;
    ps.setList({{"half", "width / 2", "", 0.0, ""}, {"width", "30 + 10", "", 0.0, ""}});
    CHECK(*ps.value("half") == 20.0);
    ps.setList({{"a", "b + 1", "", 0.0, ""}, {"b", "a + 1", "", 0.0, ""}, {"c", "3", "", 0.0, ""}});
    CHECK_FALSE(ps.value("a"));
    CHECK(*ps.value("c") == 3.0);
    CHECK_FALSE(ps.find("a")->error.empty());
}

TEST_CASE("A sketch dimension follows its parameter", "[parameters]") {
    core::Document doc;
    doc.parameters().setList({{"len", "25", "", 0.0, ""}});
    sketch::Sketch s;
    const int line = s.addLine({0, 0}, {10, 0});
    sketch::Constraint d;
    d.type = sketch::ConstraintType::Distance;
    d.a = {line, sketch::Role::Edge};
    d.value = 10.0;
    d.expression = "len * 2";
    REQUIRE(sketch::addConstraint(s, d) == sketch::AddStatus::Added);
    auto sk = std::make_unique<features::SketchFeature>("s", "Sketch1", kernel::Plane::xy(), "XY");
    sk->setSketch(s);
    doc.timeline().insert(std::move(sk));
    doc.recompute();
    auto length = [&] {
        const auto& g = static_cast<const features::SketchFeature&>(doc.timeline().at(0)).sketch().geometry(line);
        return sketch::length(g.b - g.a);
    };
    CHECK_THAT(length(), WithinAbs(50.0, 1e-6));
    doc.parameters().setList({{"len", "7", "", 0.0, ""}});
    doc.recompute();
    CHECK_THAT(length(), WithinAbs(14.0, 1e-6));

    // Saved and loaded with its parameters.
    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    CHECK(loaded.parameters().list().size() == 1);
    CHECK(io::designToJson(loaded) == text);

    // A missing parameter is the sketch's error, not a crash.
    doc.parameters().setList({});
    doc.recompute();
    CHECK(doc.timeline().at(0).state() == core::FeatureState::Error);
}

TEST_CASE("A feature's typed expression follows its parameter", "[parameters]") {
    core::Document doc;
    doc.parameters().setList({{"tall", "4", "", 0.0, ""}});
    sketch::Sketch s;
    s.addLine({0, 0}, {10, 0});
    s.addLine({10, 0}, {10, 5});
    s.addLine({10, 5}, {0, 5});
    s.addLine({0, 5}, {0, 0});
    auto sk = std::make_unique<features::SketchFeature>("s", "Sketch1", kernel::Plane::xy(), "XY");
    sk->setSketch(s);
    doc.timeline().insert(std::move(sk));
    features::ExtrudeFeature::Params p;
    p.sketchId = "s";
    p.profiles = {{5.0, 2.5}};
    p.distance = 1.0; // replaced by the expression
    auto ex = std::make_unique<features::ExtrudeFeature>("e", "Extrude1", p);
    ex->setExpressions({{"Distance", "tall * 2 + 1 mm"}});
    doc.timeline().insert(std::move(ex));
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinAbs(50.0 * 9.0, 1e-6));
    doc.parameters().setList({{"tall", "1", "", 0.0, ""}});
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinAbs(50.0 * 3.0, 1e-6));

    const std::string text = io::designToJson(doc);
    core::Document loaded;
    io::designFromJson(text, loaded);
    loaded.recompute();
    CHECK(loaded.timeline().at(1).expressions().at("Distance") == "tall * 2 + 1 mm");
    CHECK(io::designToJson(loaded) == text);
    CHECK_THAT(kernel::volume(loaded.body()), WithinAbs(150.0, 1e-6));

    // A parameter that has gone is the feature's error.
    doc.parameters().setList({});
    doc.recompute();
    CHECK(doc.timeline().at(1).state() == core::FeatureState::Error);
    CHECK(doc.timeline().at(1).errorMessage().find("Distance") != std::string::npos);
}
