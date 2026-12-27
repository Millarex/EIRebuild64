#include "doctest/doctest.h"
#include "Game/Combat/MeleeOverlap.h"
#include "Game/Combat/ModHitHistory.h"
#include "Game/Combat/ModPhysicalHitChance.h"
#include "Game/Items/ModEquipmentSwitch.h"

TEST_SUITE_BEGIN("Бой");

TEST_CASE("Враг вырос и задел героя: герой бьёт с места, глубоко зашедшие тела расходятся")
{
    // Людоед первой локации: 2.364 м до героя, после увеличения нужно было 2.512.
    CHECK(MeleeOverlap::CanStay(2.364f, 2.512f));
    CHECK(MeleeOverlap::CanStay(3.f, 2.5f));
    CHECK_FALSE(MeleeOverlap::CanStay(1.2f, 2.5f));
    CHECK_FALSE(MeleeOverlap::CanStay(0.f, 2.5f));
}

TEST_CASE("Девятое попадание подряд превращается в промах")
{
    ModHitHistory::Ledger history;
    auto noPerk = [] { return 0.f; };
    // attacker 10, victim 20, attack 100 against defense 50
    auto hit = [&] { return history.Observe(true, true, 10, 20, false, 100.f, 50, noPerk); };

    for (int i = 1; i <= 8; ++i)
        CHECK(hit().score == 100.f);
    CHECK(hit().score == 0.f);
    CHECK(hit().score == 100.f); // counting starts again
}

TEST_CASE("Девятый промах подряд превращается в попадание")
{
    ModHitHistory::Ledger history;
    auto noPerk = [] { return 0.f; };
    auto miss = [&] { return history.Observe(true, true, 10, 20, false, 1.f, 50, noPerk); };

    for (int i = 1; i <= 8; ++i)
        CHECK(miss().score == 1.f);
    CHECK(miss().score == 255.f);
}

TEST_CASE("Смена цели обнуляет серию попаданий")
{
    ModHitHistory::Ledger history;
    auto noPerk = [] { return 0.f; };
    auto hit = [&](int victim) { return history.Observe(true, true, 10, victim, false, 100.f, 50, noPerk); };

    for (int i = 1; i <= 8; ++i)
        hit(20);
    CHECK(hit(30).score == 100.f);
    CHECK(history.Find(10)->hits == 1);
}

TEST_CASE("Без разброса исход удара решает сравнение атаки с защитой")
{
    struct Row { int attack, defense; double percent; };
    for (const Row& row : {Row{60, 50, 100}, Row{50, 50, 100}, Row{49, 50, 0}})
    {
        CAPTURE(row.attack);
        CAPTURE(row.defense);
        CHECK(PhysicalHitChance::Percent(row.attack, row.defense, 0, 0, 0, 0, false) == doctest::Approx(row.percent));
    }
}

TEST_CASE("С разбросом шанс попасть равен доле удачных бросков")
{
    // spread 10: the bonus is 2 * roll - 11 for rolls 0..10, equal scores of 50 need roll >= 6
    CHECK(PhysicalHitChance::Percent(50, 50, 10, 10, 0, 0, false) == doctest::Approx(100.0 * 5 / 11));
}

TEST_CASE("Оглушённая цель не уклоняется")
{
    CHECK(PhysicalHitChance::Percent(60, 50, 0, 0, 0, 100, false) == doctest::Approx(0));
    CHECK(PhysicalHitChance::Percent(60, 50, 0, 0, 0, 100, true) == doctest::Approx(100));
}

TEST_CASE("Смена оружия задерживает удар на 46 шагов")
{
    ModEquipmentSwitch::Cache cache;
    ModEquipmentSwitch::AfterLoad(cache, 1, true);
    auto mayChange = [&] { return ModEquipmentSwitch::BeforeAttack(cache, 1, 5, 6, true, false); };

    int waited = 0;
    while (waited < 1000 && !mayChange())
        ++waited;
    CHECK(waited == 46);
}

TEST_SUITE_END();
