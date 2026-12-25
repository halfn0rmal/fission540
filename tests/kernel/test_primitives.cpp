#include "fission/kernel/Booleans.h"
#include "fission/kernel/Brep.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Primitives.h"
#include "fission/kernel/Properties.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace fission::kernel;
using Catch::Matchers::WithinRel;

TEST_CASE("Box has expected volume, area and faces", "[kernel]") {
    const Shape box = makeBox(10.0, 20.0, 30.0);
    REQUIRE_FALSE(box.isNull());
    CHECK_THAT(volume(box), WithinRel(6000.0, 1e-9));
    CHECK_THAT(surfaceArea(box), WithinRel(2.0 * (200.0 + 300.0 + 600.0), 1e-9));
    CHECK(faceCount(box) == 6);
}

TEST_CASE("Box rejects non-positive dimensions", "[kernel]") {
    CHECK_THROWS_AS(makeBox(0.0, 1.0, 1.0), KernelError);
    CHECK_THROWS_AS(makeBox(1.0, -1.0, 1.0), KernelError);
}

TEST_CASE("Boolean operations on overlapping boxes", "[kernel]") {
    // Two 10 mm cubes overlapping by 5 mm in X: overlap volume 500.
    const Shape a = makeBox(10.0, 10.0, 10.0);
    const Shape b = makeBox(10.0, 10.0, 10.0, {5.0, 0.0, 0.0});

    CHECK_THAT(volume(fuse(a, b)), WithinRel(1500.0, 1e-9));
    CHECK_THAT(volume(cut(a, b)), WithinRel(500.0, 1e-9));
    CHECK_THAT(volume(common(a, b)), WithinRel(500.0, 1e-9));
}

TEST_CASE("Null shape properties are zero", "[kernel]") {
    const Shape empty;
    CHECK(empty.isNull());
    CHECK(volume(empty) == 0.0);
    CHECK(faceCount(empty) == 0);
    CHECK_THROWS_AS(fuse(empty, makeBox(1.0, 1.0, 1.0)), KernelError);
}

TEST_CASE("Saving a shape gives the same text whatever has looked at it", "[kernel]") {
    // Checking a shape marks it as checked; some OCCT versions wrote that mark out.
    const fission::kernel::Shape box = fission::kernel::makeBox(10, 20, 30);
    const std::string before = fission::kernel::toBrep(box);
    CHECK(fission::kernel::isValid(box));
    CHECK(fission::kernel::toBrep(box) == before);
    CHECK(fission::kernel::toBrep(fission::kernel::fromBrep(before)) == before);
}

TEST_CASE("Cylinders, spheres, tori and boxes stand on any plane", "[kernel]") {
    constexpr double pi = 3.14159265358979323846;
    const Shape cylinder = makeCylinder({1.0, 2.0, 3.0}, {0.0, 0.0, 1.0}, 5.0, 10.0);
    CHECK_THAT(volume(cylinder), WithinRel(pi * 25.0 * 10.0, 1e-9));
    CHECK(faceCount(cylinder) == 3);
    const MassProperties c = massProperties(cylinder);
    CHECK_THAT(c.centre.z, WithinRel(8.0, 1e-9));
    // Standing on XZ (normal -Y) it rises towards -Y.
    const MassProperties front = massProperties(makeCylinder({}, {0.0, -1.0, 0.0}, 5.0, 10.0));
    CHECK_THAT(front.centre.y, WithinRel(-5.0, 1e-9));

    CHECK_THAT(volume(makeSphere({0.0, 0.0, 0.0}, 3.0)), WithinRel(4.0 / 3.0 * pi * 27.0, 1e-9));
    CHECK_THAT(volume(makeTorus({}, {1.0, 0.0, 0.0}, 10.0, 2.0)), WithinRel(2.0 * pi * pi * 10.0 * 4.0, 1e-9));
    CHECK_THROWS_AS(makeTorus({}, {0.0, 0.0, 1.0}, 2.0, 3.0), KernelError);
    CHECK_THROWS_AS(makeSphere({}, 0.0), KernelError);
    CHECK_THROWS_AS(makeCylinder({}, {0.0, 0.0, 0.0}, 1.0, 1.0), KernelError);

    // Upright, the oriented box is the axis-aligned one; on YZ its height runs along +X.
    const MassProperties upright = massProperties(makeBox(10.0, 20.0, 30.0, {}, {0.0, 0.0, 1.0}));
    CHECK_THAT(upright.centre.x, WithinRel(5.0, 1e-9));
    CHECK_THAT(upright.centre.y, WithinRel(10.0, 1e-9));
    CHECK_THAT(upright.centre.z, WithinRel(15.0, 1e-9));
    const MassProperties side = massProperties(makeBox(10.0, 20.0, 30.0, {}, {1.0, 0.0, 0.0}));
    CHECK_THAT(side.centre.x, WithinRel(15.0, 1e-9));
    CHECK_THAT(side.centre.y, WithinRel(5.0, 1e-9));
}
