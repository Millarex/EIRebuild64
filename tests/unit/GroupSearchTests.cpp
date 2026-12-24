#include "doctest/doctest.h"
#include "Game/ModGroupSearch/GroupSearchExpedition.h"

using namespace GroupSearch;

namespace {
const Identity guard{1, 0}, friendA{2, 0}, friendB{3, 0}, friendC{4, 0};

Coordinator Acquainted()
{
    Coordinator side("gz1g", 7);
    side.Tick(18, true, true, {{guard, {0, 0, 0}}, {friendA, {10, 0, 0}}, {friendB, {12, 0, 0}}, {friendC, {14, 0, 0}}});
    return side;
}

void Wait(Coordinator& side, const std::set<Identity>& asleep)
{
    for (int tick = 0; tick <= MissingTicks; tick += 18)
        side.Tick(18, true, true, {{guard, {0, 0, 0}}}, asleep);
}

Candidate Goblin(int id, float x, float y)
{
    Candidate c;
    c.unit = {id, 0};
    c.side = 7;
    c.active = c.eligible = c.available = true;
    c.position = {x, y, 0};
    return c;
}
}

TEST_SUITE_BEGIN("Групповой поиск");

// Bug found on 2026-12-24: goblins of the first location went looking for comrades who were merely far from the hero.
TEST_CASE("Живой сородич вдали от героя не считается пропавшим")
{
    Coordinator side = Acquainted();
    Wait(side, {friendA, friendB, friendC});
    CHECK(side.Level() == 0);
    CHECK(side.Save().pending.empty());
    CHECK(ValidSnapshot(side.Save()));
}

TEST_CASE("Убитые или пропавшие рядом по-прежнему вызывают поиск")
{
    Coordinator side = Acquainted();
    Wait(side, {friendC});
    CHECK(side.Level() == 2);
    Wait(side, {});
    CHECK(side.Level() == 3);
}

TEST_CASE("Ложная пропажа из старого сейва отменяется")
{
    Coordinator side = Acquainted();
    Wait(side, {});
    REQUIRE(side.Level() == 3);
    side.Tick(18, true, true, {{guard, {0, 0, 0}}}, {friendA, friendB, friendC});
    CHECK(side.Level() == 0);
    CHECK(ValidSnapshot(side.Save()));
}

TEST_CASE("Найденное тело не забывается")
{
    Coordinator side = Acquainted();
    REQUIRE(side.ReportBody(friendA, {10, 0, 0}));
    side.Tick(18, true, true, {{guard, {0, 0, 0}}}, {friendA});
    CHECK(side.Level() == 3);
}

TEST_CASE("Искать идут ближайшие к месту, а не первые по номеру")
{
    Expedition expedition("gz1g", 7);
    std::vector<Observation> seen;
    for (int id = 1; id <= 4; ++id)
        seen.push_back({{id, 0}, {100.f + id, 100, 0}});
    auto& awareness = expedition.Awareness();
    awareness.Tick(18, true, true, seen);
    for (int tick = 0; tick <= MissingTicks; tick += 18)
        awareness.Tick(18, true, true, {{{1, 0}, {101, 100, 0}}});
    REQUIRE(awareness.Level() == 3);

    SUBCASE("рядом двое")
    {
        const auto result = expedition.Step(18, {Goblin(5, 10, 10), Goblin(6, 12, 10), Goblin(20, 110, 100), Goblin(21, 105, 100)}, {});
        CHECK(result.started);
        CHECK(awareness.Save().party == std::vector<Identity>{{21, 0}, {20, 0}});
    }
    SUBCASE("рядом никого")
    {
        const auto result = expedition.Step(18, {Goblin(5, 10, 10), Goblin(6, 12, 10), Goblin(7, 14, 10)}, {});
        CHECK_FALSE(result.started);
        CHECK(awareness.Save().party.empty());
    }
}

TEST_SUITE_END();
