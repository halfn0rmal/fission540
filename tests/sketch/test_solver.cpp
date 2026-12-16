#include "fission/sketch/Solver.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>

using namespace fission::sketch;
using Catch::Matchers::WithinAbs;

namespace {

Constraint make(ConstraintType type, Ref a, Ref b = {}, double value = 0.0) {
    Constraint c;
    c.type = type;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

Ref edge(int g) { return {g, Role::Edge}; }
Ref start(int g) { return {g, Role::Start}; }
Ref end(int g) { return {g, Role::End}; }
Ref centre(int g) { return {g, Role::Center}; }
const Ref origin{0, Role::Start};

// Four lines joined end to end, roughly a rectangle, with horizontal/vertical sides.
std::array<int, 4> addRectangle(Sketch& s, Vec2 p0, Vec2 p2) {
    const Vec2 p1{p2.x, p0.y};
    const Vec2 p3{p0.x, p2.y};
    std::array<int, 4> l{s.addLine(p0, p1), s.addLine(p1, p2), s.addLine(p2, p3), s.addLine(p3, p0)};
    for (int i = 0; i < 4; ++i) {
        REQUIRE(addConstraint(s, make(ConstraintType::Coincident, end(l[i]), start(l[(i + 1) % 4]))) ==
                AddStatus::Added);
    }
    REQUIRE(addConstraint(s, make(ConstraintType::Horizontal, edge(l[0]))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Vertical, edge(l[1]))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Horizontal, edge(l[2]))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Vertical, edge(l[3]))) == AddStatus::Added);
    return l;
}

} // namespace

TEST_CASE("New sketch has only the fixed origin", "[sketch]") {
    Sketch s;
    REQUIRE(s.geometryCount() == 1);
    CHECK(s.geometry(0).external);
    CHECK(analyse(s).degreesOfFreedom == 0);
}

TEST_CASE("Dimensioned rectangle solves and is fully constrained", "[sketch]") {
    Sketch s;
    const auto l = addRectangle(s, {1.0, 2.0}, {31.0, 18.0});
    CHECK(analyse(s).degreesOfFreedom == 4);

    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, start(l[0]), origin)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Distance, edge(l[0]), {}, 40.0)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Distance, edge(l[1]), {}, 25.0)) == AddStatus::Added);

    const Analysis a = analyse(s);
    CHECK(a.degreesOfFreedom == 0);
    for (int i : l) {
        CHECK(a.fullyConstrained[static_cast<std::size_t>(i)]);
    }
    const Vec2 far = s.point(end(l[1]));
    CHECK_THAT(far.x, WithinAbs(40.0, 1e-7));
    CHECK_THAT(far.y, WithinAbs(25.0, 1e-7));
}

TEST_CASE("Redundant and conflicting constraints are rejected", "[sketch]") {
    Sketch s;
    const auto l = addRectangle(s, {0.0, 0.0}, {20.0, 10.0});
    // Opposite sides of a rectangle are already parallel.
    const Sketch before = s;
    CHECK(addConstraint(s, make(ConstraintType::Parallel, edge(l[0]), edge(l[2]))) == AddStatus::Redundant);
    CHECK(s.constraints().size() == before.constraints().size());

    REQUIRE(addConstraint(s, make(ConstraintType::Distance, edge(l[0]), {}, 30.0)) == AddStatus::Added);
    // The opposite side must then also be 30; asking for 12 cannot be satisfied.
    CHECK(addConstraint(s, make(ConstraintType::Distance, edge(l[2]), {}, 12.0)) == AddStatus::Conflicting);
    CHECK_THAT(length(s.point(end(l[0])) - s.point(start(l[0]))), WithinAbs(30.0, 1e-7));
}

TEST_CASE("Circle dimensions, tangency and concentric", "[sketch]") {
    Sketch s;
    const int c1 = s.addCircle({0.5, 0.2}, 9.0);
    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, centre(c1), origin)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Diameter, edge(c1), {}, 20.0)) == AddStatus::Added);
    CHECK_THAT(s.geometry(c1).r, WithinAbs(10.0, 1e-8));
    CHECK(analyse(s).fullyConstrained[static_cast<std::size_t>(c1)]);

    // A horizontal line above the circle, made tangent to it.
    const int l = s.addLine({-20.0, 13.0}, {20.0, 12.0});
    REQUIRE(addConstraint(s, make(ConstraintType::Horizontal, edge(l))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Tangent, edge(l), edge(c1))) == AddStatus::Added);
    CHECK_THAT(s.geometry(l).a.y, WithinAbs(10.0, 1e-7));

    const int c2 = s.addCircle({1.0, -1.0}, 4.0);
    REQUIRE(addConstraint(s, make(ConstraintType::Concentric, edge(c1), edge(c2))) == AddStatus::Added);
    CHECK_THAT(s.geometry(c2).c.x, WithinAbs(0.0, 1e-8));
    CHECK_THAT(s.geometry(c2).r, WithinAbs(4.0, 1e-6)); // radius left alone
}

TEST_CASE("Arc keeps its endpoints on one circle", "[sketch]") {
    Sketch s;
    const int a = s.addArc({0.0, 0.0}, {10.0, 0.0}, {0.0, 7.0});
    CHECK_THAT(length(s.geometry(a).b), WithinAbs(10.0, 1e-12));
    REQUIRE(addConstraint(s, make(ConstraintType::Radius, edge(a), {}, 15.0)) == AddStatus::Added);
    const Geometry& g = s.geometry(a);
    CHECK_THAT(length(g.a - g.c), WithinAbs(15.0, 1e-7));
    CHECK_THAT(length(g.b - g.c), WithinAbs(15.0, 1e-7));
}

TEST_CASE("Angle between lines", "[sketch]") {
    Sketch s;
    const int l1 = s.addLine({0.0, 0.0}, {10.0, 0.0});
    const int l2 = s.addLine({0.0, 0.0}, {5.0, 8.0});
    REQUIRE(addConstraint(s, make(ConstraintType::Horizontal, edge(l1))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, start(l1), start(l2))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Angle, edge(l1), edge(l2), std::numbers::pi / 6.0)) ==
            AddStatus::Added);
    const Geometry& g = s.geometry(l2);
    CHECK_THAT(std::atan2(g.b.y - g.a.y, g.b.x - g.a.x), WithinAbs(std::numbers::pi / 6.0, 1e-8));
}

TEST_CASE("Driven dimensions report without constraining", "[sketch]") {
    Sketch s;
    const int l = s.addLine({0.0, 0.0}, {3.0, 4.0});
    Constraint d = make(ConstraintType::Distance, edge(l));
    d.driving = false;
    REQUIRE(addConstraint(s, d) == AddStatus::Added);
    CHECK_THAT(s.constraints().back().value, WithinAbs(5.0, 1e-12));
    CHECK(analyse(s).degreesOfFreedom == 4);
}

TEST_CASE("Dragging slides along constraints and leaves fixed points", "[sketch]") {
    Sketch s;
    const int c = s.addCircle({0.0, 0.0}, 10.0);
    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, centre(c), origin)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Radius, edge(c), {}, 10.0)) == AddStatus::Added);
    const int p = s.addPoint({10.0, 0.0});
    REQUIRE(addConstraint(s, make(ConstraintType::PointOnObject, start(p), edge(c))) == AddStatus::Added);

    REQUIRE(drag(s, start(p), {0.0, 30.0}));
    const Vec2 moved = s.geometry(p).a;
    CHECK_THAT(length(moved), WithinAbs(10.0, 1e-7));
    CHECK(moved.y > 9.0); // slid round towards the target

    // The circle's centre is fixed through the origin: dragging it changes nothing.
    CHECK(drag(s, centre(c), {5.0, 5.0}));
    CHECK_THAT(s.geometry(c).c.x, WithinAbs(0.0, 1e-9));
    CHECK_THAT(s.geometry(c).c.y, WithinAbs(0.0, 1e-9));
}

TEST_CASE("Removing geometry removes its constraints", "[sketch]") {
    Sketch s;
    const auto l = addRectangle(s, {0.0, 0.0}, {20.0, 10.0});
    const std::size_t before = s.constraints().size();
    s.removeGeometries({l[1]});
    CHECK(s.geometryCount() == 4);
    // Two coincidences and one vertical touched the removed line.
    CHECK(s.constraints().size() == before - 3);
    for (const Constraint& c : s.constraints()) {
        CHECK(isValid(s, c));
    }
    s.removeGeometries({0}); // the origin stays
    CHECK(s.geometry(0).external);
}

TEST_CASE("Ellipse: centre, major axis end and minor radius solve", "[sketch]") {
    Sketch s;
    const int e = s.addEllipse({1.0, -0.5}, {28.0, 2.0}, 9.0);
    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, centre(e), origin)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Horizontal, centre(e), start(e))) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Distance, centre(e), start(e), 30.0)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Radius, edge(e), {}, 12.0)) == AddStatus::Added);
    const Geometry& g = s.geometry(e);
    CHECK_THAT(g.c.x, WithinAbs(0.0, 1e-8));
    CHECK_THAT(g.a.y, WithinAbs(0.0, 1e-8));
    CHECK_THAT(std::abs(g.a.x), WithinAbs(30.0, 1e-7));
    CHECK_THAT(g.r, WithinAbs(12.0, 1e-8));
    CHECK(analyse(s).fullyConstrained[static_cast<std::size_t>(e)]);

    // A point pulled onto it lands on the ellipse; a circle can share its centre.
    const int p = s.addPoint({5.0, 14.0});
    REQUIRE(addConstraint(s, make(ConstraintType::PointOnObject, start(p), edge(e))) == AddStatus::Added);
    const Vec2 q = s.geometry(p).a;
    CHECK_THAT(q.x * q.x / 900.0 + q.y * q.y / 144.0, WithinAbs(1.0, 1e-7));
    const int c = s.addCircle({3.0, 3.0}, 4.0);
    REQUIRE(addConstraint(s, make(ConstraintType::Concentric, edge(e), edge(c))) == AddStatus::Added);
    CHECK_THAT(s.geometry(c).c.y, WithinAbs(0.0, 1e-8));
    // Lines are not ellipses: no tangent/equal yet.
    CHECK_FALSE(isValid(s, make(ConstraintType::Equal, edge(e), edge(c))));
}
