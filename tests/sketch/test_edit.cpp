#include "fission/sketch/Edit.h"
#include "fission/sketch/Solver.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <numbers>

using namespace fission::sketch;
using Catch::Matchers::WithinAbs;

namespace {

Constraint make(ConstraintType type, Ref a, double value = 0.0) {
    Constraint c;
    c.type = type;
    c.a = a;
    c.value = value;
    return c;
}

int countType(const Sketch& s, ConstraintType t) {
    int n = 0;
    for (const Constraint& c : s.constraints()) {
        n += c.type == t ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("Intersections of bounded curves", "[sketch][edit]") {
    Sketch s;
    const int l1 = s.addLine({-10, 0}, {10, 0});
    const int l2 = s.addLine({0, -10}, {0, 10});
    const int l3 = s.addLine({20, -10}, {20, 10}); // beyond l1's end
    const int c = s.addCircle({0, 0}, 5);
    const int arc = s.addArc({0, 0}, {5, 0}, {-5, 0}); // upper half
    CHECK(intersections(s.geometry(l1), s.geometry(l2)).size() == 1);
    CHECK(intersections(s.geometry(l1), s.geometry(l3)).empty());
    CHECK(intersections(s.geometry(l1), s.geometry(c)).size() == 2);
    const auto up = intersections(s.geometry(l2), s.geometry(arc));
    REQUIRE(up.size() == 1);
    CHECK_THAT(up[0].y, WithinAbs(5.0, 1e-9));
}

TEST_CASE("Trim the end of a line back to a crossing line", "[sketch][edit]") {
    Sketch s;
    const int h = s.addLine({-10, 0}, {10, 0});
    const int v = s.addLine({0, -10}, {0, 10});
    REQUIRE(addConstraint(s, make(ConstraintType::Horizontal, {h, Role::Edge})) == AddStatus::Added);
    REQUIRE(trim(s, h, {7, 0}));
    CHECK_THAT(s.geometry(h).b.x, WithinAbs(0.0, 1e-7));
    CHECK_THAT(s.geometry(h).a.x, WithinAbs(-10.0, 1e-7));
    CHECK(countType(s, ConstraintType::Horizontal) == 1);
    CHECK(countType(s, ConstraintType::PointOnObject) == 1); // new end held on the vertical line
    (void)v;
}

TEST_CASE("Trim the middle of a line splits it", "[sketch][edit]") {
    Sketch s;
    const int h = s.addLine({-10, 0}, {10, 0});
    s.addLine({-3, -5}, {-3, 5});
    s.addLine({3, -5}, {3, 5});
    REQUIRE(addConstraint(s, make(ConstraintType::Distance, {h, Role::Edge}, 20.0)) == AddStatus::Added);
    REQUIRE(trim(s, h, {0.5, 0}));
    REQUIRE(s.geometryCount() == 5);
    CHECK_THAT(s.geometry(h).b.x, WithinAbs(-3.0, 1e-7));
    CHECK_THAT(s.geometry(4).a.x, WithinAbs(3.0, 1e-7));
    CHECK_THAT(s.geometry(4).b.x, WithinAbs(10.0, 1e-7));
    CHECK(countType(s, ConstraintType::Distance) == 0); // the length dimension went
    CHECK(countType(s, ConstraintType::Collinear) == 1);
}

TEST_CASE("Trim a circle crossed by a line into an arc; trim a lone line away", "[sketch][edit]") {
    Sketch s;
    const int c = s.addCircle({0, 0}, 5);
    const int l = s.addLine({-10, 0}, {10, 0});
    REQUIRE(addConstraint(s, make(ConstraintType::Diameter, {c, Role::Edge}, 10.0)) == AddStatus::Added);
    REQUIRE(trim(s, c, {0, 5})); // remove the upper half
    const Geometry& g = s.geometry(c);
    REQUIRE(g.type == GeomType::Arc);
    CHECK_THAT(g.radius(), WithinAbs(5.0, 1e-7));
    CHECK(g.a.y < 1e-6);
    CHECK((g.a.x - g.b.x) * (g.a.x - g.b.x) > 99.0); // ends at (+-5, 0)
    CHECK(countType(s, ConstraintType::Diameter) == 1);
    for (const Constraint& k : s.constraints()) {
        CHECK(isValid(s, k));
    }

    Sketch lone;
    const int only = lone.addLine({0, 0}, {5, 5});
    REQUIRE(trim(lone, only, {2, 2}));
    CHECK(lone.geometryCount() == 1);
    (void)l;
}

TEST_CASE("Extend a line and an arc to the next curve", "[sketch][edit]") {
    Sketch s;
    const int l = s.addLine({0, 0}, {5, 0});
    s.addLine({20, -10}, {20, 10});
    s.addLine({30, -10}, {30, 10});
    REQUIRE(extend(s, l, {4.5, 0}));
    CHECK_THAT(s.geometry(l).b.x, WithinAbs(20.0, 1e-7));
    CHECK_FALSE(extend(s, l, {0.5, 0})); // nothing behind the start

    Sketch t;
    const int arc = t.addArc({0, 0}, {10, 0}, {0, 10}); // quarter, counter-clockwise
    t.addLine({-20, 0}, {-5, 0});                        // meets the circle at (-10, 0)
    REQUIRE(extend(t, arc, {0.5, 10}));
    CHECK_THAT(t.geometry(arc).b.x, WithinAbs(-10.0, 1e-7));
    CHECK_THAT(t.geometry(arc).b.y, WithinAbs(0.0, 1e-7));
}
