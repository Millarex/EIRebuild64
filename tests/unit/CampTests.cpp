#include "doctest/doctest.h"
#include "Game/Items/ModCampItemPrice.h"
#include "Game/Items/ModCampRepair.h"
#include "Game/AI/SocialStealthRules.h"
#include "Game/Rpg/ProgressReset.h"
#include "Game/UI/ResetIcon.h"
#include "Game/World/CampWounds.h"

TEST_SUITE_BEGIN("Лагерь и маскировка");

TEST_CASE("Здоровье выросло в лагере: целый герой выходит целым, раненый с той же долей")
{
    CHECK(CampWounds::Carry(39, 39, 94, 94) == doctest::Approx(94)); // так было с командой give exp
    CHECK(CampWounds::Carry(10, 40, 80, 80) == doctest::Approx(20));
    CHECK(CampWounds::Carry(20, 80, 40, 40) == doctest::Approx(10)); // сняли вещь на здоровье
    CHECK(CampWounds::Carry(15, 40, 40, 32) == doctest::Approx(15));
    CHECK(CampWounds::Carry(-3, 40, 80, 80) == 0); // отбитая часть не лечится
    CHECK(CampWounds::Carry(50, 0, 80, 32) == 32);
}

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
    unsigned char cTalents[Talents::Count] = {};
    struct { float fpBaseValue = 25; } psStrength, psDexterity, psIntelligence;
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

TEST_CASE("Сброс: строки у галочки и подсказка значка")
{
    ModProgression::ResetOffer offer{0, 309, 100};
    auto lines = ModProgression::ResetSummary(offer, 0);
    CHECK(lines[0] == u8"Сброс: -100 монет");
    CHECK(lines[1] == u8"Вернулось опыта: +309");
    CHECK(ModProgression::ResetSummary(offer, 156)[1] == u8"Опыт: +309, навыки: -156");
    offer.pending = 80500;
    offer.returned = 1250000;
    lines = ModProgression::ResetSummary(offer, 0);
    CHECK(lines[0] == u8"Сброс: -80.5к монет");
    CHECK(lines[1] == u8"Вернулось опыта: +1.2м");
    CHECK(ModProgression::ResetTip({100, 309, 0}) == u8"Сброс прокачки\nЦена: 100 монет\nВернётся опыта: 309");
    CHECK(ModProgression::ResetTip({}) == u8"Сброс прокачки\nСбрасывать пока нечего");
}

TEST_CASE("Опыт и цена навыков внизу лагеря пишутся коротко")
{
    using ModProgression::ShortNumber;
    CHECK(ShortNumber(0) == "0");
    CHECK(ShortNumber(9999) == "9999");
    CHECK(ShortNumber(10000) == u8"10к");
    CHECK(ShortNumber(12345) == u8"12.3к");
    CHECK(ShortNumber(99999) == u8"99.9к");
    CHECK(ShortNumber(960400) == u8"960к");
    CHECK(ShortNumber(1419831040) == u8"1419.8м");
    CHECK(ShortNumber(-12345) == u8"-12.3к");
}

TEST_CASE("Значок сброса не выходит за кнопку 40x40 и за атлас")
{
    for (auto part : {ResetIcon::Frame, ResetIcon::Ring, ResetIcon::Head})
    {
        ResetIcon::Mesh mesh;
        part(mesh);
        REQUIRE(mesh.pointCount <= 128);
        REQUIRE(mesh.faceCount <= 384);
        for (int i = 0; i < mesh.pointCount; ++i)
        {
            const auto &point = mesh.points[i];
            CHECK((point.x >= -20.01f && point.x <= 20.01f && point.y >= -20.01f && point.y <= 20.01f));
            CHECK((point.u >= 0 && point.u <= 1024 && point.v >= 0 && point.v <= 1024));
        }
        for (int i = 0; i < mesh.faceCount; ++i)
            CHECK(mesh.faces[i] < mesh.pointCount);
    }
}

TEST_SUITE_END();
