#include "doctest/doctest.h"
#include "Game/World/LootRules.h"
#include <random>

namespace {
using LootRules::Loot;
using LootRules::Piece;

Piece Gear(const char* form, const char* material, int units, bool known) { return {form, material, units, true, known}; }
Piece Raw(const char* material, int units) { return {"", material, units, true, false}; }
Piece Other(const char* form) { return {form, "", 0, false, false}; }

// Любой исход случая должен уложиться в правило, поэтому каждый набор прогоняется много раз.
template <class Check>
void EveryTime(const std::vector<Piece>& pieces, int norm, Check check)
{
    std::mt19937 engine{7};
    for (int i = 0; i < 300; ++i) check(LootRules::Choose(pieces, norm, [&](int n) { return int(engine() % unsigned(n)); }));
}
int Spent(const std::vector<Piece>& pieces, const Loot& loot)
{
    int spent = 0;
    for (int i : loot.whole) if (pieces[i].limited) spent += pieces[i].units * LootRules::Weight(pieces[i].material);
    for (const auto& entry : loot.materials) spent += entry.second * LootRules::Weight(entry.first);
    return spent;
}
}

TEST_SUITE_BEGIN("Норма добычи");

TEST_CASE("Без нормы выпадает всё, как в моде")
{
    const std::vector<Piece> pieces{Gear("stone spear", "rock", 2, false), Raw("thin", 5), Other("boarmeat")};
    const Loot loot = LootRules::Choose(pieces, 0, [](int) { return 0; });
    CHECK(loot.whole == std::vector<int>{0, 1, 2});
    CHECK(loot.materials.empty());
}

TEST_CASE("Целой остаётся одна вещь, материала не больше нормы")
{
    const std::vector<Piece> pieces{Gear("stone sword", "granite", 2, true), Gear("bone shield", "burned bones", 2, true),
        Gear("lfh", "wolf hide", 3, true), Raw("thin", 4)};
    for (int norm : {3, 5, 10}) EveryTime(pieces, norm, [&](const Loot& loot) {
        CHECK(loot.whole.size() == 1);
        CHECK(Spent(pieces, loot) == norm);
    });
}

TEST_CASE("Сначала достаётся форма, которой ещё не видели, даже если она дороже нормы")
{
    const std::vector<Piece> pieces{Gear("stone sword", "granite", 2, true), Gear("stone battle hammer", "granite", 6, false)};
    EveryTime(pieces, 3, [&](const Loot& loot) {
        CHECK(loot.whole == std::vector<int>{1});
        CHECK(loot.materials.empty());
    });
}

TEST_CASE("Знакомая вещь дороже нормы разбирается на материал")
{
    const std::vector<Piece> pieces{Gear("stone battle hammer", "granite", 6, true)};
    EveryTime(pieces, 3, [&](const Loot& loot) {
        CHECK(loot.whole.empty());
        REQUIRE(loot.materials.size() == 1);
        CHECK(loot.materials[0].first == "granite");
        CHECK(loot.materials[0].second == 3);
    });
}

TEST_CASE("Обсидиан идёт за три единицы")
{
    const std::vector<Piece> pieces{Raw("malachite", 8)};
    EveryTime(pieces, 5, [&](const Loot& loot) { CHECK(loot.materials[0].second == 1); });
    EveryTime(pieces, 10, [&](const Loot& loot) { CHECK(loot.materials[0].second == 3); });
    EveryTime(pieces, 2, [&](const Loot& loot) { CHECK(loot.materials.empty()); });
}

TEST_CASE("Мясо, зелья и неразборные вещи норма не трогает")
{
    const std::vector<Piece> pieces{Other("boarmeat"), Gear("stone sword", "rock", 2, true), Other("unique")};
    EveryTime(pieces, 3, [&](const Loot& loot) { CHECK(loot.whole == std::vector<int>{0, 1, 2}); });
}

TEST_CASE("Зверь с малой добычей отдаёт её всю")
{
    const std::vector<Piece> pieces{Raw("thin", 1), Raw("decayed bones", 2)};
    EveryTime(pieces, 5, [&](const Loot& loot) { CHECK(Spent(pieces, loot) == 3); });
}

TEST_CASE("Ползунок меняет норму, но не опускает её до нуля")
{
    CHECK(LootRules::Scaled(3, 100) == 3);
    CHECK(LootRules::Scaled(5, 150) == 8);
    CHECK(LootRules::Scaled(3, 10) == 1);
    CHECK(LootRules::Scaled(3, 0) == 0);
    CHECK(LootRules::Scaled(0, 200) == 0);
}

TEST_CASE("Монеты с тела считаются долей от наибольшего")
{
    CHECK(LootRules::Coins(10, 110, 15) == 25);
    CHECK(LootRules::Coins(10, 110, 0) == 10);
    CHECK(LootRules::Coins(10, 110, 100) == 110);
    CHECK(LootRules::Coins(10, 5, 50) == 10);
}

TEST_SUITE_END();
