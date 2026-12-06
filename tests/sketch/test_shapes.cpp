#include "fission/sketch/Shapes.h"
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

// A fully dimensioned 50 x 30 rectangle with its corner on the origin.
std::array<int, 4> rectangle(Sketch& s) {
    const std::array<int, 4> l{s.addLine({0, 0}, {50, 0}), s.addLine({50, 0}, {50, 30}), s.addLine({50, 30}, {0, 30}),
                               s.addLine({0, 30}, {0, 0})};
    for (int i = 0; i < 4; ++i) {
        REQUIRE(addConstraint(s, make(ConstraintType::Coincident, {l[i], Role::End}, {l[(i + 1) % 4], Role::Start})) ==
                AddStatus::Added);
        REQUIRE(addConstraint(s, make(i % 2 == 0 ? ConstraintType::Horizontal : ConstraintType::Vertical,
                                      {l[i], Role::Edge})) == AddStatus::Added);
    }
    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, {l[0], Role::Start}, {0, Role::Start})) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Distance, {l[0], Role::Edge}, {}, 50)) == AddStatus::Added);
    REQUIRE(addConstraint(s, make(ConstraintType::Distance, {l[1], Role::Edge}, {}, 30)) == AddStatus::Added);
    return l;
}

} // namespace

TEST_CASE("Centre rectangle is symmetric about its centre point", "[shapes]") {
    Sketch s;
    const RectangleShape r = addCenterRectangle(s, {10, 5}, {14, 8});
    REQUIRE(solve(s).converged);
    // Move the centre: the rectangle follows, keeping its size.
    REQUIRE(drag(s, {r.centre, Role::Start}, {0, 0}));
    const Vec2 p0 = s.point({r.lines[0], Role::Start});
    const Vec2 p2 = s.point({r.lines[1], Role::End});
    CHECK_THAT((p0.x + p2.x) / 2.0, WithinAbs(s.point({r.centre, Role::Start}).x, 1e-7));
    CHECK_THAT((p0.y + p2.y) / 2.0, WithinAbs(s.point({r.centre, Role::Start}).y, 1e-7));
    CHECK_THAT(s.point({r.lines[0], Role::End}).y, WithinAbs(p0.y, 1e-9));
}

TEST_CASE("Polygon has equal sides on its circle", "[shapes]") {
    Sketch s;
    const PolygonShape p = addPolygon(s, {0, 0}, {10, 0}, 6);
    REQUIRE(p.lines.size() == 6);
    REQUIRE(solve(s).converged);
    for (int line : p.lines) {
        const Geometry& g = s.geometry(line);
        CHECK_THAT(length(g.b - g.a), WithinAbs(10.0, 1e-6));
    }
    // Resizing the circle keeps it regular.
    Constraint d = make(ConstraintType::Diameter, {p.circle, Role::Edge}, {}, 40.0);
    REQUIRE(addConstraint(s, d) == AddStatus::Added);
    for (int line : p.lines) {
        const Geometry& g = s.geometry(line);
        CHECK_THAT(length(g.b - g.a), WithinAbs(20.0, 1e-6));
    }
}

TEST_CASE("Slot is two tangent arcs and two lines", "[shapes]") {
    Sketch s;
    const SlotShape slot = addSlot(s, {0, 0}, {20, 0}, 8);
    REQUIRE(solve(s).converged);
    CHECK_THAT(s.geometry(slot.arcs[0]).radius(), WithinAbs(4.0, 1e-9));
    CHECK_THAT(s.geometry(slot.arcs[1]).radius(), WithinAbs(4.0, 1e-9));
    CHECK_THAT(s.geometry(slot.lines[0]).a.y, WithinAbs(4.0, 1e-9));
    CHECK_THAT(s.geometry(slot.lines[1]).a.y, WithinAbs(-4.0, 1e-9));
    // The arcs bulge outwards: past the centres along the axis.
    CHECK(s.geometry(slot.arcs[1]).a.x == 20.0);
    // Widening one arc widens the other and keeps the sides tangent.
    REQUIRE(addConstraint(s, make(ConstraintType::Radius, {slot.arcs[0], Role::Edge}, {}, 6.0)) == AddStatus::Added);
    CHECK_THAT(s.geometry(slot.arcs[1]).radius(), WithinAbs(6.0, 1e-6));
    const Geometry& side = s.geometry(slot.lines[0]);
    CHECK_THAT(std::abs(side.a.y - s.geometry(slot.arcs[1]).c.y), WithinAbs(6.0, 1e-6));
}

TEST_CASE("Sketch fillet rounds a dimensioned corner and keeps the sizes", "[shapes]") {
    Sketch s;
    const auto l = rectangle(s);
    REQUIRE(analyse(s).degreesOfFreedom == 0);
    const auto corner = lineCorner(s, {50.1, 0.1}, 0.5);
    REQUIRE(corner);
    const auto arc = filletCorner(s, corner->first, corner->second, 5.0);
    REQUIRE(arc);
    REQUIRE(solve(s).converged);
    CHECK_THAT(s.geometry(*arc).radius(), WithinAbs(5.0, 1e-7));
    // Still 50 wide and fully constrained: the width now runs to the virtual sharp.
    CHECK_THAT(s.geometry(l[1]).a.x, WithinAbs(50.0, 1e-7));
    CHECK_THAT(s.geometry(l[0]).b.x, WithinAbs(45.0, 1e-7));
    CHECK_THAT(s.geometry(l[1]).a.y, WithinAbs(5.0, 1e-7));
    CHECK(analyse(s).degreesOfFreedom == 0);
    // Changing the width still works.
    for (Constraint& c : s.constraints()) {
        if (c.type == ConstraintType::Distance && std::abs(c.value - 50.0) < 1e-9) {
            c.value = 60.0;
        }
    }
    REQUIRE(solve(s).converged);
    CHECK_THAT(s.geometry(l[1]).a.x, WithinAbs(60.0, 1e-7));
    CHECK_THAT(s.geometry(*arc).radius(), WithinAbs(5.0, 1e-7));
}

TEST_CASE("A radius that does not fit is refused", "[shapes]") {
    Sketch s;
    rectangle(s);
    const auto corner = lineCorner(s, {50, 0}, 0.5);
    REQUIRE(corner);
    CHECK_FALSE(filletCorner(s, corner->first, corner->second, 40.0));
}

TEST_CASE("Mirror copies geometry symmetrically across a line", "[shapes]") {
    Sketch s;
    const int axis = s.addLine({0, -10}, {0, 10}, true);
    s.geometry(axis).external = true; // hold the mirror line still
    const int a = s.addLine({2, 1}, {6, 4});
    const int b = s.addLine({6, 4}, {0, 6});
    REQUIRE(addConstraint(s, make(ConstraintType::Coincident, {a, Role::End}, {b, Role::Start})) == AddStatus::Added);
    const int arc = s.addArc({4, -3}, {6, -3}, {2, -3});
    const auto created = mirror(s, {a, b, arc}, axis);
    REQUIRE(created.size() == 3);
    REQUIRE(solve(s).converged);
    CHECK_THAT(s.geometry(created[0]).a.x, WithinAbs(-2.0, 1e-9));
    CHECK_THAT(s.geometry(created[0]).b.y, WithinAbs(4.0, 1e-9));
    CHECK_THAT(s.geometry(created[2]).c.x, WithinAbs(-4.0, 1e-9));
    // Dragging an original moves its mirror image.
    REQUIRE(drag(s, {a, Role::Start}, {3, 1}));
    CHECK_THAT(s.geometry(created[0]).a.x, WithinAbs(-s.geometry(a).a.x, 1e-6));
    CHECK_THAT(s.geometry(created[0]).a.y, WithinAbs(s.geometry(a).a.y, 1e-6));
    // The end on the axis is shared, not mirrored apart.
    CHECK_THAT(s.geometry(created[1]).b.x, WithinAbs(0.0, 1e-6));
}
