#include "fission/features/SketchFeature.h"
#include "fission/kernel/Planar.h"
#include "fission/sketch/Shapes.h"
#include "fission/sketch/Solver.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>

using namespace fission::sketch;
namespace sketch = fission::sketch;
namespace kernel = fission::kernel;
namespace features = fission::features;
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

TEST_CASE("Sketch patterns copy geometry that follows the originals", "[shapes]") {
    Sketch s;
    const int line = s.addLine({10, 0}, {20, 0});
    const int circle = s.addCircle({15, 5}, 2);
    const auto grid = rectangularPattern(s, {line, circle}, {0, 10}, 3, {30, 0}, 2);
    REQUIRE(grid.size() == 2 * 5);
    REQUIRE(solve(s).converged);
    // Instance (i=2, j=1) of the circle: the 5th placement's second geometry.
    CHECK_THAT(s.geometry(grid[9]).c.x, WithinAbs(45.0, 1e-9));
    CHECK_THAT(s.geometry(grid[9]).c.y, WithinAbs(25.0, 1e-9));
    // Dragging the original line drags every copy of it; resizing the circle resizes copies.
    REQUIRE(drag(s, {line, Role::Start}, {8, -1}));
    CHECK_THAT(s.geometry(grid[2]).a.x, WithinAbs(s.geometry(line).a.x, 1e-6)); // placement (1, 0)
    CHECK_THAT(s.geometry(grid[2]).a.y, WithinAbs(s.geometry(line).a.y + 10.0, 1e-6));
    REQUIRE(addConstraint(s, make(ConstraintType::Radius, {circle, Role::Edge}, {}, 3.0)) == AddStatus::Added);
    CHECK_THAT(s.geometry(grid[9]).r, WithinAbs(3.0, 1e-6));
    // The copies are fully placed by their originals: no freedom added.
    Sketch plain;
    plain.addLine({10, 0}, {20, 0});
    plain.addCircle({15, 5}, 2);
    Sketch copied = plain;
    rectangularPattern(copied, {1, 2}, {0, 10}, 3);
    CHECK(analyse(copied).degreesOfFreedom == analyse(plain).degreesOfFreedom);

    // Four slots' worth of arcs around the origin, over a full turn.
    Sketch t;
    const int arc = t.addArc({10, 0}, {12, 0}, {8, 0});
    const auto ring = circularPattern(t, {arc}, {0, Role::Start}, 4, 2.0 * std::numbers::pi);
    REQUIRE(ring.size() == 3);
    CHECK_THAT(t.geometry(ring[0]).c.x, WithinAbs(0.0, 1e-9));
    CHECK_THAT(t.geometry(ring[0]).c.y, WithinAbs(10.0, 1e-9));
    CHECK_THAT(t.geometry(ring[1]).a.x, WithinAbs(-12.0, 1e-9));
    REQUIRE(drag(t, {arc, Role::Center}, {11, 0}));
    CHECK_THAT(t.geometry(ring[2]).c.y, WithinAbs(-t.geometry(arc).c.x, 1e-6));
    // Less than a full turn: the last instance sits at the angle.
    Sketch u;
    const int point = u.addPoint({10, 0});
    const auto fan = circularPattern(u, {point}, {0, Role::Start}, 3, std::numbers::pi / 2.0);
    REQUIRE(fan.size() == 2);
    CHECK_THAT(u.geometry(fan[1]).a.y, WithinAbs(10.0, 1e-9));
    CHECK(circularPattern(u, {point}, {}, 3, 1.0).empty());
}

TEST_CASE("Splines: a closed one is a profile, an open one closes a region", "[sketch][spline]") {
    sketch::Sketch s;
    s.addSpline({{0, 0}, {20, -5}, {30, 10}, {10, 20}}, true);
    auto profiles = kernel::buildProfiles(kernel::Plane::xy(), features::SketchFeature::profileCurves(s));
    REQUIRE(profiles.size() == 1);
    CHECK(profiles[0].area > 300.0);

    // A line with a bulging spline across its ends.
    sketch::Sketch t;
    const int line = t.addLine({0, 0}, {40, 0});
    const int curve = t.addSpline({{40, 0}, {30, 15}, {10, 15}, {0, 0}});
    for (auto [a, b] : {std::pair{sketch::Ref{line, sketch::Role::End}, sketch::Ref{curve, sketch::Role::Start}},
                        std::pair{sketch::Ref{curve, sketch::Role::End}, sketch::Ref{line, sketch::Role::Start}}}) {
        sketch::Constraint c;
        c.type = sketch::ConstraintType::Coincident;
        c.a = a;
        c.b = b;
        REQUIRE(sketch::addConstraint(t, c) == sketch::AddStatus::Added);
    }
    profiles = kernel::buildProfiles(kernel::Plane::xy(), features::SketchFeature::profileCurves(t));
    REQUIRE(profiles.size() == 1);
    // Lengthening the line drags the spline's end with it; its fit points stay.
    sketch::Constraint len;
    len.type = sketch::ConstraintType::Distance;
    len.a = {line, sketch::Role::Edge};
    len.value = 50.0;
    REQUIRE(sketch::addConstraint(t, len) == sketch::AddStatus::Added);
    const auto& g = t.geometry(curve);
    CHECK(sketch::length(g.a - t.geometry(line).b) < 1e-6);
    CHECK(sketch::length(g.b - t.geometry(line).a) < 1e-6);
    CHECK(sketch::length(g.a - g.b) == Catch::Approx(50.0).margin(1e-6));
    CHECK(g.fit.size() == 2);
    CHECK(g.fit[0].x == 30.0);
    // Edge constraints on a spline are refused rather than mis-solved.
    sketch::Constraint bad;
    bad.type = sketch::ConstraintType::Horizontal;
    bad.a = {curve, sketch::Role::Edge};
    CHECK(sketch::addConstraint(t, bad) == sketch::AddStatus::Invalid);
}

namespace {

// A w x h rectangle of joined lines, counter-clockwise from the origin.
std::vector<int> rectangle(Sketch& s, double w, double h) {
    const int l[4] = {s.addLine({0, 0}, {w, 0}), s.addLine({w, 0}, {w, h}), s.addLine({w, h}, {0, h}),
                      s.addLine({0, h}, {0, 0})};
    for (int i = 0; i < 4; ++i) {
        REQUIRE(addConstraint(s, make(ConstraintType::Coincident, {l[i], Role::End}, {l[(i + 1) % 4], Role::Start})) ==
                AddStatus::Added);
    }
    return {l[0], l[1], l[2], l[3]};
}

double profileArea(const Sketch& s, double u, double v) {
    const auto profiles = kernel::buildProfiles(kernel::Plane::xy(), features::SketchFeature::profileCurves(s));
    const int i = kernel::findProfile(kernel::Plane::xy(), profiles, u, v);
    return i < 0 ? 0.0 : profiles[static_cast<std::size_t>(i)].area;
}

} // namespace

TEST_CASE("Offset: a rectangle outwards, joined at its corners and driven by one value", "[sketch][offset]") {
    Sketch s;
    const auto lines = rectangle(s, 40, 20);
    const auto chain = connectedChain(s, lines[2]);
    REQUIRE(chain.size() == 4);
    const auto created = offsetChain(s, chain, 5.0, Vec2{-10, -10}); // outside
    REQUIRE(created.size() == 4);
    // The band between the rectangle and its offset.
    CHECK_THAT(profileArea(s, -2.5, 10), WithinAbs(50.0 * 30.0 - 40.0 * 20.0, 1e-6));
    // Every Offset constraint shares one group and value.
    int offsets = 0;
    int group = -1;
    for (const auto& c : s.constraints()) {
        if (c.type == ConstraintType::Offset) {
            ++offsets;
            CHECK((group < 0 || c.group == group));
            group = c.group;
        }
    }
    CHECK(offsets == 4);
    // Changing the group's value moves the whole offset (the original held in place).
    for (int l : lines) {
        Constraint fix = make(ConstraintType::Fix, {l, Role::Start});
        fix.value = s.geometry(l).a.x;
        fix.value2 = s.geometry(l).a.y;
        REQUIRE(addConstraint(s, fix) == AddStatus::Added);
    }
    for (auto& c : s.constraints()) {
        if (c.type == ConstraintType::Offset) {
            c.value = 2.0;
        }
    }
    REQUIRE(solve(s).converged);
    CHECK_THAT(profileArea(s, -1.0, 10), WithinAbs(44.0 * 24.0 - 40.0 * 20.0, 1e-6));
}

TEST_CASE("Offset: inwards, and a slot keeps its round ends", "[sketch][offset]") {
    Sketch s;
    const auto lines = rectangle(s, 40, 20);
    REQUIRE(offsetChain(s, connectedChain(s, lines[0]), 3.0, Vec2{20, 10}).size() == 4);
    CHECK_THAT(profileArea(s, 20, 10), WithinAbs(34.0 * 14.0, 1e-6));

    Sketch t;
    const SlotShape slot = addSlot(t, {0, 0}, {30, 0}, 10.0);
    const auto chain = connectedChain(t, slot.lines[0]);
    REQUIRE(chain.size() == 4);
    const auto created = offsetChain(t, chain, 2.0, Vec2{15, 20});
    REQUIRE(created.size() == 4);
    const double outer = 30.0 * 14.0 + std::numbers::pi * 49.0;
    const double inner = 30.0 * 10.0 + std::numbers::pi * 25.0;
    CHECK_THAT(profileArea(t, 15, 6), WithinAbs(outer - inner, 1e-4));
}

TEST_CASE("Offset: a circle", "[sketch][offset]") {
    Sketch s;
    const int c = s.addCircle({5, 5}, 10.0);
    const auto created = offsetChain(s, connectedChain(s, c), 4.0, Vec2{5, 5});
    REQUIRE(created.size() == 1);
    CHECK_THAT(s.geometry(created[0]).radius(), WithinAbs(6.0, 1e-9));
    CHECK(offsetChain(s, {c}, 12.0, Vec2{5, 5}).empty()); // would collapse
}
