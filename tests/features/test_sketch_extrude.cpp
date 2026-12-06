#include "fission/core/Document.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/kernel/Properties.h"
#include "fission/sketch/Solver.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <memory>
#include <numbers>

using namespace fission;
using Catch::Matchers::WithinRel;
using features::ExtrudeFeature;
using features::SketchFeature;
using sketch::ConstraintType;
using sketch::Ref;
using sketch::Role;

namespace {

sketch::Constraint make(ConstraintType type, Ref a, Ref b = {}, double value = 0.0) {
    sketch::Constraint c;
    c.type = type;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

// A w x h rectangle with its corner on the origin, fully dimensioned. Returns the index of
// the width dimension.
int addRectangle(sketch::Sketch& s, double w, double h) {
    const int l0 = s.addLine({0, 0}, {w, 0});
    const int l1 = s.addLine({w, 0}, {w, h});
    const int l2 = s.addLine({w, h}, {0, h});
    const int l3 = s.addLine({0, h}, {0, 0});
    const int lines[] = {l0, l1, l2, l3};
    for (int i = 0; i < 4; ++i) {
        REQUIRE(sketch::addConstraint(s, make(ConstraintType::Coincident, {lines[i], Role::End},
                                              {lines[(i + 1) % 4], Role::Start})) == sketch::AddStatus::Added);
    }
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Horizontal, {l0, Role::Edge})) == sketch::AddStatus::Added);
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Vertical, {l1, Role::Edge})) == sketch::AddStatus::Added);
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Horizontal, {l2, Role::Edge})) == sketch::AddStatus::Added);
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Vertical, {l3, Role::Edge})) == sketch::AddStatus::Added);
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Coincident, {l0, Role::Start}, {0, Role::Start})) ==
            sketch::AddStatus::Added);
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Distance, {l0, Role::Edge}, {}, w)) == sketch::AddStatus::Added);
    const int width = static_cast<int>(s.constraints().size()) - 1;
    REQUIRE(sketch::addConstraint(s, make(ConstraintType::Distance, {l1, Role::Edge}, {}, h)) == sketch::AddStatus::Added);
    return width;
}

SketchFeature& addSketch(core::Document& doc, sketch::Sketch s, kernel::Plane plane = kernel::Plane::xy()) {
    auto f = std::make_unique<SketchFeature>(doc.nextFeatureId(), "Sketch", plane, "XY");
    f->setSketch(std::move(s));
    return static_cast<SketchFeature&>(doc.timeline().insert(std::move(f)));
}

ExtrudeFeature& addExtrude(core::Document& doc, const SketchFeature& sketch, std::vector<ExtrudeFeature::ProfileRef> refs,
                           double distance, features::BodyOperation op = features::BodyOperation::Join) {
    ExtrudeFeature::Params p;
    p.sketchId = sketch.id();
    p.profiles = std::move(refs);
    p.distance = distance;
    p.operation = op;
    return static_cast<ExtrudeFeature&>(
        doc.timeline().insert(std::make_unique<ExtrudeFeature>(doc.nextFeatureId(), "Extrude", p)));
}

} // namespace

TEST_CASE("Extrude a sketched plate, then edit the sketch", "[features]") {
    core::Document doc;
    sketch::Sketch s;
    const int width = addRectangle(s, 40, 20);
    const int hole = s.addCircle({20, 10}, 5);
    auto& sk = addSketch(doc, s);
    addExtrude(doc, sk, {{2.0, 2.0}}, 10.0); // the plate, not the disc
    doc.recompute();

    REQUIRE(sk.state() == core::FeatureState::Ok);
    REQUIRE(sk.profiles().size() == 2);
    REQUIRE(doc.timeline().at(1).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel((800.0 - std::numbers::pi * 25.0) * 10.0, 1e-6));

    // Widen the plate: the extrude follows.
    sketch::Sketch edited = sk.sketch();
    edited.constraints()[static_cast<std::size_t>(width)].value = 60.0;
    REQUIRE(sketch::solve(edited).converged);
    sk.setSketch(edited);
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel((1200.0 - std::numbers::pi * 25.0) * 10.0, 1e-6));
    (void)hole;
}

TEST_CASE("Cut with a second sketch", "[features]") {
    core::Document doc;
    sketch::Sketch base;
    addRectangle(base, 40, 20);
    auto& sk1 = addSketch(doc, base);
    addExtrude(doc, sk1, {{1.0, 1.0}}, 10.0);

    sketch::Sketch holes;
    holes.addCircle({10, 10}, 3);
    holes.addCircle({30, 10}, 3);
    auto& sk2 = addSketch(doc, holes);
    addExtrude(doc, sk2, {{10.0, 10.0}, {30.0, 10.0}}, 10.0, features::BodyOperation::Cut);
    doc.recompute();

    CHECK(doc.timeline().at(3).state() == core::FeatureState::Ok);
    CHECK_THAT(kernel::volume(doc.body()), WithinRel((800.0 - 2 * std::numbers::pi * 9.0) * 10.0, 1e-6));
    CHECK(kernel::solidCount(doc.body()) == 1);
}

TEST_CASE("Extrude reports a lost profile or a missing sketch", "[features]") {
    core::Document doc;
    sketch::Sketch s;
    addRectangle(s, 40, 20);
    auto& sk = addSketch(doc, s);
    auto& ex = addExtrude(doc, sk, {{100.0, 100.0}}, 10.0);
    doc.recompute();
    CHECK(ex.state() == core::FeatureState::Error);
    CHECK(doc.body().isNull());

    ex.setParams([&] {
        auto p = ex.params();
        p.profiles = {{1.0, 1.0}};
        return p;
    }());
    sk.setSuppressed(true);
    doc.recompute();
    CHECK(ex.state() == core::FeatureState::Error);

    sk.setSuppressed(false);
    doc.recompute();
    CHECK(ex.state() == core::FeatureState::Ok);
}

TEST_CASE("Symmetric and two-sided extents on the XZ plane", "[features]") {
    core::Document doc;
    sketch::Sketch s;
    addRectangle(s, 10, 10);
    auto& sk = addSketch(doc, s, kernel::Plane::xz());
    auto& ex = addExtrude(doc, sk, {{5.0, 5.0}}, 4.0);
    ExtrudeFeature::Params p = ex.params();
    p.extent = ExtrudeFeature::Extent::Symmetric;
    ex.setParams(p);
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(800.0, 1e-9));

    p.extent = ExtrudeFeature::Extent::TwoSides;
    p.distance2 = 1.0;
    ex.setParams(p);
    doc.recompute();
    CHECK_THAT(kernel::volume(doc.body()), WithinRel(500.0, 1e-9));
}
