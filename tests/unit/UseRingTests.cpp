#include "doctest/doctest.h"
#include "Game/World/UseRing.h"
#include <cmath>
#include <limits>

TEST_SUITE_BEGIN("Сундуки и рычаги");

namespace {
float Flat(Navigation::Point a, Navigation::Point b) { return std::hypot(a.x - b.x, a.y - b.y); }
}

// 23.12.2026: the first location's chest has no authored use points. The hero ignored 16 orders, the order from 0.85 m worked.
TEST_CASE("У сундука первой локации есть место, где герой уже стоял")
{
    const Navigation::Point chest{115.139f, 170.991f, 0}, hero{115.973f, 157.884f, 0};
    const Navigation::Point walkable{115.5f, 170.5f, 0}; // accepted route endpoint in the journal
    const auto points = UseRing::Points(chest, hero, .5f, UseRing::Reach(.5f, .5f));
    REQUIRE(!points.empty());
    float nearest = 1.e9f;
    for (const auto &point : points)
        nearest = std::min(nearest, Flat(point, walkable));
    CHECK(nearest < .25f); // search radius of NavigationWorld::UsePositions
}

TEST_CASE("Ближние места идут раньше дальних и не выходят за дальность")
{
    const Navigation::Point object{10, 10, 2}, walker{20, 10, 2};
    const float reach = UseRing::Reach(.5f, 2.1f);
    CHECK(reach == doctest::Approx(2.5f));
    const auto points = UseRing::Points(object, walker, .5f, reach);
    REQUIRE(points.size() == 9 * UseRing::Directions);
    CHECK(Flat(points.front(), {10.5f, 10, 0}) < .001f); // the walker's side
    float previous = 0;
    for (const auto &point : points)
    {
        const float distance = Flat(point, object);
        CHECK(distance >= previous - .001f);
        CHECK(distance <= reach + .001f);
        CHECK(point.z == object.z);
        previous = distance;
    }
}

TEST_CASE("Точки одного кольца не повторяются")
{
    const auto points = UseRing::Points({0, 0, 0}, {5, 5, 0}, 1.f, 1.f);
    REQUIRE(points.size() == UseRing::Directions);
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = i + 1; j < points.size(); ++j)
            CHECK(Flat(points[i], points[j]) > .3f);
}

TEST_CASE("Маленький объект сохраняет запас, испорченные числа не дают точек")
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(UseRing::Reach(.5f, .1f) == doctest::Approx(1.f));
    CHECK(UseRing::Reach(.5f, nan) == doctest::Approx(1.f));
    CHECK(UseRing::Points({nan, 0, 0}, {1, 0, 0}, .5f, 1.f).empty());
    CHECK(UseRing::Points({0, 0, 0}, {1, 0, 0}, 1.f, .5f).empty());
}

TEST_SUITE_END();
