#include "doctest/doctest.h"
#include "Game/Units/MapDataRefresh.h"

using namespace MapDataRefresh;
using doctest::Approx;

namespace {

// Те же имена, что у SRPGUnitStats: настоящая структура тянет за собой весь движок.
struct Primary { float fpBaseValue = 0, fpEffectiveValue = 0; };
struct Part { int state = 1; float fpHP = 0, fpMaxHP = 0, fpSurgeon = 0; };
struct Stats {
    float fBaseHP = 0, fpNAWRange = 2, fpNAWToHit = 12, fpNAWToHitRandom = 1, fpNAWParry = 13, fpNAWWeight = 1, fpNAWDamageMin = 7, fpNAWDamageRnd = 1;
    float fpNAWActionPoints = 60, fpPeripheral = 3;
    int rpgNAWWeaponType = 0, skill = 40;
    Primary move, senses[6], percepts[6];
    Part hls[3];
};
struct Common { Primary psAbsorbtions[7]; };

// Дозорный с раненой рукой: голова цела, третьей части у него нет.
Stats Sentry()
{
    Stats stats;
    stats.fBaseHP = 40;
    stats.hls[0] = {3, 30, 30, 0};
    stats.hls[1] = {3, 10, 20, 4};
    stats.hls[2] = {0, 0, 0, 0};
    return stats;
}

} // namespace

TEST_SUITE_BEGIN("Команда refresh_map_data");

TEST_CASE("Здоровье берёт новый запас и сохраняет долю ран")
{
    Stats stats = Sentry();
    CHECK(TakeHealth(stats, 35, 60, 0) == Health::Changed);
    CHECK(stats.fBaseHP == 60);
    CHECK(stats.hls[0].fpMaxHP == Approx(45));
    CHECK(stats.hls[0].fpHP >= stats.hls[0].fpMaxHP); // целое останется целым и после округления
    CHECK(stats.hls[1].fpHP == Approx(15));
    CHECK(stats.hls[1].fpMaxHP == Approx(30));
    CHECK(stats.hls[1].fpSurgeon == Approx(6));
    CHECK(stats.hls[2].fpMaxHP == 0);
    CHECK(TakeHealth(stats, 52, 60, 0) == Health::Same); // повтор ничего не меняет
}

TEST_CASE("Команда никого не убивает и не верит битым числам")
{
    Stats stats = Sentry();
    CHECK(TakeHealth(stats, 1.2f, 20, 0) == Health::Refused);
    CHECK(TakeHealth(stats, 35, 0, 0) == Health::Refused);
    CHECK(stats.fBaseHP == 40);
    CHECK(stats.hls[1].fpHP == 10);
    stats.fBaseHP = 0;
    CHECK(TakeHealth(stats, 35, 60, 0) == Health::Refused);
}

TEST_CASE("Числа префаба обновляются, навык и действующие чары нет")
{
    Stats live = Sentry(), fresh;
    live.senses[0] = {10, 14}; // сейчас усилено заклинанием
    fresh.senses[0].fpBaseValue = 12;
    fresh.fpNAWToHit = 20;
    fresh.skill = 5;
    CHECK(TakeNumbers(live, fresh));
    CHECK(live.fpNAWToHit == 20);
    CHECK(live.senses[0].fpBaseValue == 12);
    CHECK(live.senses[0].fpEffectiveValue == 14); // это посчитает пересчёт движка
    CHECK(live.skill == 40);
    CHECK_FALSE(TakeNumbers(live, fresh));

    Common worn, born;
    born.psAbsorbtions[2].fpBaseValue = 3;
    CHECK(TakeArmor(worn, born));
    CHECK(worn.psAbsorbtions[2].fpBaseValue == 3);
    CHECK_FALSE(TakeArmor(worn, born));
}

TEST_SUITE_END();
