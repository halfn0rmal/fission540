#include "fission/kernel/Planar.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>

using namespace fission::kernel;
using Catch::Matchers::WithinRel;

namespace {

PlanarCurve line(double x0, double y0, double x1, double y1) {
    PlanarCurve c;
    c.kind = PlanarCurve::Kind::Line;
    c.x0 = x0;
    c.y0 = y0;
    c.x1 = x1;
    c.y1 = y1;
    return c;
}

PlanarCurve circle(double cx, double cy, double r) {
    PlanarCurve c;
    c.kind = PlanarCurve::Kind::Circle;
    c.cx = cx;
    c.cy = cy;
    c.r = r;
    return c;
}

std::vector<PlanarCurve> rectangle(double w, double h) {
    return {line(0, 0, w, 0), line(w, 0, w, h), line(w, h, 0, h), line(0, h, 0, 0)};
}

} // namespace

TEST_CASE("Rectangle gives one profile", "[kernel][planar]") {
    const auto profiles = buildProfiles(Plane::xy(), rectangle(40, 20));
    REQUIRE(profiles.size() == 1);
    CHECK_THAT(profiles[0].area, WithinRel(800.0, 1e-9));
    CHECK(findProfile(Plane::xy(), profiles, profiles[0].u, profiles[0].v) == 0);
    CHECK(findProfile(Plane::xy(), profiles, 50.0, 5.0) == -1);
}

TEST_CASE("A single circle is a profile, on an offset plane too", "[kernel][planar]") {
    Plane raised = Plane::xy();
    raised.origin = {0.0, 0.0, 15.0};
    const auto profiles = buildProfiles(raised, {circle(40, 12.5, 4)});
    REQUIRE(profiles.size() == 1);
    CHECK_THAT(profiles[0].area, WithinRel(std::numbers::pi * 16.0, 1e-6));
    CHECK(findProfile(raised, profiles, 40.0, 12.5) == 0);
}

TEST_CASE("Circle inside rectangle gives disc and holed plate", "[kernel][planar]") {
    auto curves = rectangle(40, 20);
    curves.push_back(circle(20, 10, 5));
    const auto profiles = buildProfiles(Plane::xy(), curves);
    REQUIRE(profiles.size() == 2);
    const double disc = std::numbers::pi * 25.0;
    CHECK_THAT(profiles[0].area, WithinRel(800.0 - disc, 1e-6));
    CHECK_THAT(profiles[1].area, WithinRel(disc, 1e-6));
    CHECK(findProfile(Plane::xy(), profiles, 20.0, 10.0) == 1);
    CHECK(findProfile(Plane::xy(), profiles, 2.0, 2.0) == 0);
}

TEST_CASE("Overlapping circles give three regions; dangling lines are ignored", "[kernel][planar]") {
    std::vector<PlanarCurve> curves{circle(0, 0, 10), circle(10, 0, 10), line(30, 0, 50, 0)};
    const auto profiles = buildProfiles(Plane::xy(), curves);
    REQUIRE(profiles.size() == 3);
    double total = 0.0;
    for (const Profile& p : profiles) {
        total += p.area;
    }
    // Union of two r=10 circles 10 apart.
    const double lens = 2 * 100 * std::acos(0.5) - 5 * std::sqrt(400 - 100);
    CHECK_THAT(total, WithinRel(2 * std::numbers::pi * 100 - lens, 1e-5));
}

TEST_CASE("Extrude profiles on each origin plane", "[kernel][planar]") {
    for (const Plane& plane : {Plane::xy(), Plane::xz(), Plane::yz()}) {
        auto curves = rectangle(40, 20);
        curves.push_back(circle(20, 10, 5));
        const auto profiles = buildProfiles(plane, curves);
        REQUIRE(profiles.size() == 2);

        const Shape plate = extrude({profiles[0].face}, plane.normal, 0.0, 10.0);
        CHECK(isValid(plate));
        CHECK_THAT(volume(plate), WithinRel((800.0 - std::numbers::pi * 25.0) * 10.0, 1e-6));

        // Both profiles together, symmetric: one solid block with the seam merged.
        const Shape block = extrude({profiles[0].face, profiles[1].face}, plane.normal, -5.0, 5.0);
        CHECK(isValid(block));
        CHECK(solidCount(block) == 1);
        CHECK_THAT(volume(block), WithinRel(8000.0, 1e-6));
        CHECK(faceCount(block) == 6);
    }
}

TEST_CASE("Arc closes a profile", "[kernel][planar]") {
    // A slot-like D shape: line across the bottom, half-circle arc over the top.
    PlanarCurve arc;
    arc.kind = PlanarCurve::Kind::Arc;
    arc.cx = 0;
    arc.cy = 0;
    arc.r = 10;
    arc.x0 = 10;
    arc.y0 = 0;
    arc.x1 = -10;
    arc.y1 = 0;
    const auto profiles = buildProfiles(Plane::xy(), {line(-10, 0, 10, 0), arc});
    REQUIRE(profiles.size() == 1);
    CHECK_THAT(profiles[0].area, WithinRel(std::numbers::pi * 50.0, 1e-6));
    CHECK(profiles[0].v > 0.0);
}

TEST_CASE("Project a holed plate's faces onto a sketch plane", "[kernel][planar]") {
    auto curves = rectangle(40, 20);
    curves.push_back(circle(20, 10, 5));
    const auto profiles = buildProfiles(Plane::xy(), curves);
    const Shape plate = extrude({profiles[0].face}, Plane::xy().normal, 0.0, 10.0);

    // Everything, onto a plane raised above it: 8 lines and 2 circles; the 4 vertical edges
    // and the hole's seam are seen end-on and skipped.
    Plane above = Plane::xy();
    above.origin = {0, 0, 30};
    const Projection all = projectOntoPlane(above, plate);
    int lines = 0;
    int circles = 0;
    for (const PlanarCurve& c : all.curves) {
        lines += c.kind == PlanarCurve::Kind::Line ? 1 : 0;
        circles += c.kind == PlanarCurve::Kind::Circle ? 1 : 0;
    }
    CHECK(lines == 8);
    CHECK(circles == 2);
    CHECK(all.skipped == 5);

    // The projected outline and hole bound the same profile again.
    std::vector<PlanarCurve> top;
    for (const PlanarCurve& c : all.curves) {
        top.push_back(c);
    }
    const auto again = buildProfiles(above, top);
    REQUIRE(again.size() == 2);
    CHECK_THAT(again[0].area, WithinRel(800.0 - std::numbers::pi * 25.0, 1e-6));
}

TEST_CASE("An ellipse is a profile, whichever axis is longer", "[kernel][planar]") {
    PlanarCurve e;
    e.kind = PlanarCurve::Kind::Ellipse;
    e.cx = 10.0;
    e.cy = 5.0;
    // Major axis tilted 30 degrees, 20 long; minor radius 8.
    e.x0 = 10.0 + 20.0 * std::cos(std::numbers::pi / 6.0);
    e.y0 = 5.0 + 20.0 * std::sin(std::numbers::pi / 6.0);
    e.r = 8.0;
    auto profiles = buildProfiles(Plane::xy(), {e});
    REQUIRE(profiles.size() == 1);
    CHECK_THAT(profiles[0].area, WithinRel(std::numbers::pi * 20.0 * 8.0, 1e-6));
    // A point along the tilted major axis is inside; one along the untilted x axis at 19 is not.
    CHECK(findProfile(Plane::xy(), profiles, 10.0 + 18.0 * std::cos(std::numbers::pi / 6.0),
                      5.0 + 18.0 * std::sin(std::numbers::pi / 6.0)) == 0);
    CHECK(findProfile(Plane::xy(), profiles, 10.0, 5.0 + 19.0) == -1);

    // The "minor" radius larger than the axis: the axes swap but the shape is the same.
    e.x0 = 10.0 + 8.0;
    e.y0 = 5.0;
    e.r = 20.0;
    profiles = buildProfiles(Plane::xy(), {e});
    REQUIRE(profiles.size() == 1);
    CHECK_THAT(profiles[0].area, WithinRel(std::numbers::pi * 20.0 * 8.0, 1e-6));
    CHECK(findProfile(Plane::xy(), profiles, 10.0, 5.0 + 19.0) == 0);
}
