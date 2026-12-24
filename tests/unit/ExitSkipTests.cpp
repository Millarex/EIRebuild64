#include "doctest/doctest.h"
#include "Game/World/ExitSkip.h"
#include <vector>

using namespace ExitSkip;

namespace {
Conditions Allowed()
{
    Conditions c;
    c.screenFree = c.heroFree = c.exitOpen = c.peaceful = c.nobodyApproaches = c.reachable = true;
    return c;
}
}

TEST_SUITE_BEGIN("Пробел в мирной локации");

TEST_CASE("Первое нажатие отправляет к выходу, второе пропускает дорогу")
{
    Conditions c = Allowed();
    CHECK(Decide(c) == Action::Run);
    c.alreadyWalking = true;
    CHECK(Decide(c) == Action::Leave);
}

TEST_CASE("Одного препятствия достаточно, чтобы пробел ничего не сделал")
{
    const std::vector<void (*)(Conditions&)> obstacles = {
        [](Conditions& c) { c.screenFree = false; }, [](Conditions& c) { c.dialogueJustEnded = true; },
        [](Conditions& c) { c.heroFree = false; },   [](Conditions& c) { c.exitOpen = false; },
        [](Conditions& c) { c.peaceful = false; },   [](Conditions& c) { c.nobodyApproaches = false; },
        [](Conditions& c) { c.reachable = false; },
    };
    for (const bool walking : {false, true})
        for (const auto obstacle : obstacles)
        {
            Conditions c = Allowed();
            c.alreadyWalking = walking;
            obstacle(c);
            CHECK(Decide(c) == Action::None);
        }
}

TEST_SUITE_END();
