#include "doctest/doctest.h"
#include "Game/Items/ModCampItemPrice.h"
#include "Game/Items/ModCampRepair.h"
#include "Game/AI/SocialStealthRules.h"
#include "Game/Rpg/ProgressReset.h"

TEST_SUITE_BEGIN("Лагерь и маскировка");

TEST_CASE("Цена ремонта растёт вместе с повреждением")
{
    // price 1000, coefficient 0.5
    CHECK(ModCampRepair::Price(1000, .5f, 50, 100) == 249); // the fraction is dropped
    CHECK(ModCampRepair::Price(1000, .5f, 0, 100) == 499);
    CHECK(ModCampRepair::Price(1000, .5f, 75, 100) < ModCampRepair::Price(1000, .5f, 25, 100));
}

TEST_CASE("Самый дешёвый ремонт стоит одну монету")
{
    CHECK(ModCampRepair::Price(10, .1f, 99, 100) == 1);
    CHECK(ModCampRepair::Price(1000, 0, 50, 100) == 0); // free repair stays free
}

TEST_CASE("Отрицательная прочность считается нулевой")
{
    CHECK(ModCampRepair::Price(1000, .5f, -30, 100) == ModCampRepair::Price(1000, .5f, 0, 100));
}

TEST_CASE("Сломанная вещь продаётся дешевле на цену ремонта")
{
    CHECK(ModCampItemPrice::WeaponArmor(1000, .5f, .2f, 100, 100) == 500);
    CHECK(ModCampItemPrice::WeaponArmor(1000, .5f, .2f, 50, 100) == 401);
}

TEST_CASE("Маскировка требует нужного числа вещей и ни одной чужой")
{
    SocialStealth::Profile profile;
    SocialStealth::Compile(profile, {2, {"goblin helm", "goblin plate"}}, {{"goblin helm", 1}, {"goblin plate", 2}, {"human boots", 3}});
    REQUIRE(profile.valid);
    using Armor = std::array<int, SocialStealth::ArmorSlots>;

    CHECK(SocialStealth::Evaluate(profile, Armor{1, 2, -1, -1, -1, -1, -1}).matches);
    CHECK_FALSE(SocialStealth::Evaluate(profile, Armor{1, -1, -1, -1, -1, -1, -1}).matches);

    const auto foreign = SocialStealth::Evaluate(profile, Armor{1, 2, -1, -1, -1, 3, -1});
    CHECK_FALSE(foreign.matches);
    CHECK(foreign.foreignSlot == 5);
}

TEST_CASE("Маскировка с неизвестной вещью в настройках отключается")
{
    SocialStealth::Profile profile;
    SocialStealth::Compile(profile, {1, {"no such armor"}}, {{"goblin helm", 1}});
    CHECK_FALSE(profile.valid);
    CHECK(profile.error.find("no such armor") != std::string::npos);
}

namespace {
struct Progress {
    int cAutoSkills[6] = {}, cManualSkills[1] = {}, cPerks[32] = {};
    float fpExperience = 0, fSpentExp = 0;
};
}

TEST_CASE("Сброс прокачки возвращает весь потраченный опыт и не трогает полученный")
{
    Progress start, hero;
    start.cAutoSkills[0] = start.cManualSkills[0] = 5;
    start.fSpentExp = start.fpExperience = 3800;
    hero = start;
    hero.cAutoSkills[0] = 40;
    hero.cManualSkills[0] = 12;
    hero.cPerks[1] = 2;
    hero.fpExperience = 30000;
    hero.fSpentExp = 29000;
    const float returned = ModProgression::Reset(hero, start);
    CHECK(returned == 25200);
    CHECK(hero.fpExperience - hero.fSpentExp == 26200);
    CHECK(hero.fpExperience == 30000);
    CHECK(hero.cAutoSkills[0] == 5);
    CHECK(hero.cManualSkills[0] == 5);
    CHECK(hero.cPerks[1] == 0);
}

TEST_CASE("Сброс дорожает с героем, а у новичка сбрасывать нечего")
{
    CHECK(ModProgression::ResetPrice(0) == 0);
    CHECK(ModProgression::ResetPrice(150) == 100);
    CHECK(ModProgression::ResetPrice(25200) == 2520);
}

TEST_SUITE_END();
