#include "doctest/doctest.h"
#include "Game/World/LootRules.h"

namespace {
using LootRules::Loot;
using LootRules::Piece;

Piece Gear(const char* form, const char* material, int units, bool known) { return {form, material, units, true, known}; }
Piece Raw(const char* material, int units) { return {"", material, units, true, false}; }
Piece Other(const char* form) { return {form, "", 0, false, false}; }

// Любой исход случая должен уложиться в правило, поэтому каждый набор прогоняется много раз.
template <class Check>
void EveryTime(const std::vector<Piece>& pieces, const LootRules::Rule& rule, Check check)
{
    for (int roll = 1; roll <= 300; ++roll) check(LootRules::Choose(pieces, rule, LootRules::Stream(roll, LootRules::Purpose::Items)));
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
    const Loot loot = LootRules::Choose(pieces, {0, 7}, [](int) { return 0; });
    CHECK(loot.whole == std::vector<int>{0, 1, 2});
    CHECK(loot.materials.empty());
    CHECK(loot.debt == 7);
}

TEST_CASE("Норма набирается целыми вещами, россыпью идёт только остаток")
{
    const std::vector<Piece> pieces{Gear("stone sword", "granite", 2, true), Gear("bone shield", "burned bones", 2, true),
        Gear("lfh", "wolf hide", 3, true), Raw("thin", 4)};
    EveryTime(pieces, {3}, [&](const Loot& loot) {
        CHECK(loot.whole.size() == 1);
        CHECK(Spent(pieces, loot) == 3);
    });
    EveryTime(pieces, {7}, [&](const Loot& loot) {
        CHECK(loot.whole.size() == 3);
        CHECK(loot.materials.empty());
    });
}

TEST_CASE("Незнакомые вещи идут раньше знакомых, вторая такая же уже знакома")
{
    const std::vector<Piece> pieces{Gear("bone sword", "decayed bones", 2, true), Gear("vlfsh", "wolf hide", 1, false),
        Gear("vlfpt", "wolf hide", 1, false), Gear("vlfpt", "wolf hide", 1, false)};
    EveryTime(pieces, {2}, [&](const Loot& loot) {
        REQUIRE(loot.whole.size() == 2);
        CHECK(loot.whole[0] == 1);
        CHECK(loot.whole[1] >= 2);
        CHECK(loot.debt == 0);
    });
}

TEST_CASE("Незнакомая вещь дороже нормы достаётся в долг")
{
    const std::vector<Piece> pieces{Gear("stone sword", "granite", 2, true), Gear("stone battle hammer", "granite", 6, false)};
    EveryTime(pieces, {3}, [&](const Loot& loot) {
        CHECK(loot.whole == std::vector<int>{1});
        CHECK(loot.materials.empty());
        CHECK(loot.debt == 3);
    });
    EveryTime(pieces, {3, 0, 50}, [&](const Loot& loot) { CHECK(loot.debt == 2); });
    EveryTime(pieces, {3, 0, 0}, [&](const Loot& loot) { CHECK(loot.debt == 0); });
}

TEST_CASE("Долг отдают враги в снаряжении, но единицу тело даёт всегда")
{
    const std::vector<Piece> orc{Gear("stone sword", "granite", 2, true), Gear("lfh", "wolf hide", 1, true)};
    EveryTime(orc, {3, 1}, [&](const Loot& loot) {
        CHECK(Spent(orc, loot) == 2);
        CHECK(loot.debt == 0);
    });
    EveryTime(orc, {3, 10}, [&](const Loot& loot) {
        CHECK(Spent(orc, loot) == 1);
        CHECK(loot.debt == 8);
    });
    const std::vector<Piece> wolf{Raw("wolf hide", 3), Raw("decayed bones", 6)};
    EveryTime(wolf, {3, 10}, [&](const Loot& loot) {
        CHECK(Spent(wolf, loot) == 3);
        CHECK(loot.debt == 10);
    });
}

TEST_CASE("Один и тот же враг всегда даёт одно и то же")
{
    const std::vector<Piece> pieces{Gear("a", "granite", 1, true), Gear("b", "granite", 1, true), Gear("c", "granite", 1, true), Raw("thin", 9)};
    const auto drop = [&](const char* key) { return LootRules::Choose(pieces, {2}, LootRules::Stream(LootRules::Roll(key), LootRules::Purpose::Items)); };
    CHECK(drop("5|loot.again.zone1.7|0").whole == drop("5|loot.again.zone1.7|0").whole);
    int differ = 0;
    for (int visit = 1; visit <= 20; ++visit)
        differ += drop(("5|loot.again.zone1.7|" + std::to_string(visit)).c_str()).whole != drop("5|loot.again.zone1.7|0").whole;
    CHECK(differ > 5); // вернувшийся враг и сосед дают своё
}

TEST_CASE("Постоянное число помещается во float и не бывает нулём")
{
    for (int i = 0; i < 2000; ++i) {
        const int roll = LootRules::Roll("17|loot.again.zone1." + std::to_string(i) + "|0");
        CHECK(roll > 0);
        CHECK(int(float(roll)) == roll);
    }
}

TEST_CASE("Прочность: ползунок задаёт середину, сотня значит как новая")
{
    CHECK(LootRules::Quality(50, 0) == doctest::Approx(.3));
    CHECK(LootRules::Quality(50, 1) == doctest::Approx(.7));
    CHECK(LootRules::Quality(100, .3f) == doctest::Approx(1));
    CHECK(LootRules::Quality(90, 1) == doctest::Approx(1));
    CHECK(LootRules::Quality(10, 0) >= 0);
}

TEST_CASE("Знакомая вещь дороже нормы разбирается на материал")
{
    const std::vector<Piece> pieces{Gear("stone battle hammer", "granite", 6, true)};
    EveryTime(pieces, {3}, [&](const Loot& loot) {
        CHECK(loot.whole.empty());
        REQUIRE(loot.materials.size() == 1);
        CHECK(loot.materials[0].first == "granite");
        CHECK(loot.materials[0].second == 3);
    });
}

TEST_CASE("Обсидиан идёт за три единицы")
{
    const std::vector<Piece> pieces{Raw("malachite", 8)};
    EveryTime(pieces, {5}, [&](const Loot& loot) { CHECK(loot.materials[0].second == 1); });
    EveryTime(pieces, {10}, [&](const Loot& loot) { CHECK(loot.materials[0].second == 3); });
    EveryTime(pieces, {2}, [&](const Loot& loot) { CHECK(loot.materials.empty()); });
}

TEST_CASE("Мясо, зелья и неразборные вещи норма не трогает")
{
    const std::vector<Piece> pieces{Other("boarmeat"), Gear("stone sword", "rock", 2, true), Other("unique")};
    EveryTime(pieces, {3}, [&](const Loot& loot) { CHECK(loot.whole == std::vector<int>{0, 1, 2}); });
}

TEST_CASE("Зверь с малой добычей отдаёт её всю")
{
    const std::vector<Piece> pieces{Raw("thin", 1), Raw("decayed bones", 2)};
    EveryTime(pieces, {5}, [&](const Loot& loot) { CHECK(Spent(pieces, loot) == 3); });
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
