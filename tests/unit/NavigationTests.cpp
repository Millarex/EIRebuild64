#include "doctest/doctest.h"
#include "Game/World/UseRing.h"
#include "Navigation/Build.h"
#include "Navigation/Profiles.h"
#include "Navigation/Query.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace {
using namespace Navigation;

// Two flat shelves joined by a straight slope: x 0..8 is low, the slope is 6 m long, then 8 m of the high shelf.
Geometry Hill(float degrees)
{
    const float rise = std::tan(degrees * 3.14159265f / 180.f);
    const auto at = [rise](int x, int y) {
        const float along = std::min(std::max(float(x) - 8.f, 0.f), 6.f);
        return Point{float(x), float(y), along * rise};
    };
    Geometry hill;
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 22; ++x)
        {
            Triangle triangle;
            triangle.terrain = true;
            triangle.a = at(x, y), triangle.b = at(x + 1, y), triangle.c = at(x + 1, y + 1);
            hill.ground.push_back(triangle);
            triangle.b = at(x + 1, y + 1), triangle.c = at(x, y + 1);
            hill.ground.push_back(triangle);
        }
    return hill;
}

// The same order as for a real map: NavigationBake.cpp builds, NavigationWorld.cpp indexes.
std::unique_ptr<Mesh> Bake(Geometry geometry, const Profile& profile)
{
    geometry.Bounds();
    const auto sources = std::make_shared<Geometry>(std::move(geometry));
    IndexSources(*sources, profile.tileCells * profile.cellSize);
    auto mesh = Build(*sources, profile, "unit-test");
    mesh->sources = sources;
    IndexSurfaces(*mesh);
    return mesh;
}

std::string Climb(AgentType agent, float degrees)
{
    const auto& profile = Agents[agent].profile;
    const auto mesh = Bake(Hill(degrees), profile);
    Request request;
    request.source = {3, 6, 0};
    request.goal = {19, 6, 6 * std::tan(degrees * 3.14159265f / 180.f)};
    request.height = profile.height;
    return StatusName(Find(*mesh, request).status);
}

void AddQuad(Geometry& geometry, Point low, Point high, float nearZ, float farZ, bool terrain)
{
    Triangle triangle;
    triangle.terrain = terrain;
    triangle.object = terrain ? 0 : 5;
    triangle.surface = terrain ? 1 : 2;
    triangle.a = {low.x, low.y, nearZ}, triangle.b = {high.x, low.y, farZ}, triangle.c = {high.x, high.y, farZ};
    geometry.ground.push_back(triangle);
    triangle.b = {high.x, high.y, farZ}, triangle.c = {low.x, high.y, nearZ};
    geometry.ground.push_back(triangle);
}

void AddSlab(Geometry& geometry, Point low, Point high)
{
    Solid slab;
    int corner = 0;
    for (float z : {low.z, high.z})
        for (Point at : {Point{low.x, low.y, z}, Point{high.x, low.y, z}, Point{high.x, high.y, z}, Point{low.x, high.y, z}})
            slab.corners[corner++] = at;
    geometry.solids.push_back(slab);
}
}

TEST_SUITE_BEGIN("Навигация");

TEST_CASE("Человек проходит склон 30 градусов и не проходит 50")
{
    CHECK(Climb(Human, 30) == "complete");
    CHECK(Climb(Human, 50) == "no_path");
}

// Bug found on 2026-12-23: the ledge filter for walkers cut flyers off at about 41 degrees,
// the dragon of the first map had to fly around through the goblin valley.
TEST_CASE("Летающие проходят склоны до 60 градусов")
{
    for (float degrees : {30.f, 45.f, 50.f, 55.f})
    {
        CAPTURE(degrees);
        CHECK(Climb(Levitate, degrees) == "complete");
    }
    CHECK(Climb(Levitate, 65) == "no_path");
}

// Bug found on 2026-12-23: Recast heights are unsigned, a negative gap above a low step looked like a huge one.
TEST_CASE("Ступенька под плитой без просвета непроходима")
{
    Geometry geometry;
    AddQuad(geometry, {0, 0}, {20, 20}, 0, 0, true);
    // A stair of 45 degree faces, each 0.25 m high, among slabs that hang 0.1 m above the ground.
    for (int i = 0; i < 12; ++i)
        AddQuad(geometry, {8 + i * .1f, 8}, {8 + (i + 1) * .1f, 9.2f}, .15f, .25f, false);
    AddSlab(geometry, {5, 5, .1f}, {7.99f, 12, .15f});
    AddSlab(geometry, {9.21f, 5, .1f}, {12, 12, .15f});
    AddSlab(geometry, {7.9f, 5, .1f}, {9.3f, 7.99f, .15f});
    AddSlab(geometry, {7.9f, 9.21f, .1f}, {9.3f, 12, .15f});
    const auto mesh = Bake(geometry, Agents[Human].profile);

    int walkable = 0;
    for (int x = 0; x < 12; ++x)
        for (int y = 0; y < 5; ++y)
        {
            const Point at{8.05f + x * .1f, 8.1f + y * .2f, .25f};
            Location found;
            if (Project(*mesh, at, .05f, .12f, found, .4f) && std::abs(found.position.x - at.x) < .05f)
                ++walkable;
        }
    CHECK(walkable == 0);
}

// Bug found on 2026-12-23: a chest without authored use points was approached through its blocked center.
TEST_CASE("К закрытому центру объекта пути нет, а место вокруг него находится")
{
    for (float half : {.4f, .9f, 1.6f})
    {
        CAPTURE(half);
        Geometry geometry;
        AddQuad(geometry, {0, 0}, {20, 20}, 0, 0, true);
        const Point center{10, 10, 0}, hero{4, 6, 0};
        AddSlab(geometry, {center.x - half, center.y - half, 0}, {center.x + half, center.y + half, 1.2f});
        const auto& profile = Agents[Human].profile;
        const auto mesh = Bake(geometry, profile);
        Request request;
        request.source = hero, request.goal = center, request.height = profile.height;
        CHECK(std::string(StatusName(Find(*mesh, request).status)) == "no_goal");

        const float reach = UseRing::Reach(.5f, half * 1.42f + .1f);
        bool reached = false;
        for (const auto& point : UseRing::Points(center, hero, .5f, reach))
        {
            Location place;
            if (!NearestSupport(*mesh, point, .25f, 1.5f, place, profile.height, 0) ||
                std::hypot(place.position.x - center.x, place.position.y - center.y) > reach)
                continue;
            request.goal = place.position;
            reached = std::string(StatusName(Find(*mesh, request).status)) == "complete";
            break;
        }
        CHECK(reached);
    }
}

TEST_SUITE_END();
