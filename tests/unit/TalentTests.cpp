#include "doctest/doctest.h"
#include "Game/Combat/TalentState.h"
#include "Game/Combat/CombatReport.h"
#include "Game/Rpg/Talents.h"
#include "Game/Units/CastRhythm.h"
#include "Game/UI/TalentWindow.h"
#include "external/owned-renderer/Source/combat_icons.h"

#include <filesystem>
#include <fstream>
#include <sstream>

const Talents::PriceTable& Talents::Prices()
{
    static const PriceTable prices = [] {
        auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
        std::ifstream input(root / "Assets/rules/talent-prices.txt");
        return ReadPrices(input);
    }();
    return prices;
}

using namespace Talents;
TEST_SUITE_BEGIN("Новая прокачка");

TEST_CASE("Таблица цен не допускает неполные данные и переполнение при удвоении")
{
    std::istringstream missing("specializations 100 200");
    CHECK_THROWS_AS(ReadPrices(missing), std::runtime_error);
    std::istringstream overflow("specializations 1 2 skills 1 2 3 4 5 32768 upgrades 1 2");
    CHECK_THROWS_AS(ReadPrices(overflow), std::runtime_error);
    CHECK(SkillPrice(100) == 524288000);
}

namespace {
struct Hero {
    unsigned char cTalents[24] = {};
    float fSpentExp = 0;
    struct { float fpBaseValue = 25; } psStrength, psDexterity, psIntelligence;
};
}

TEST_CASE("Первая специализация стоит 150, следующие 500, каждая даёт +1")
{
    Hero hero;
    CHECK_FALSE(Buy(hero, Strength, 149));
    REQUIRE(Buy(hero, Strength, 150));
    CHECK(hero.fSpentExp == 150);
    CHECK(hero.psStrength.fpBaseValue == 26);
    CHECK(Price(hero, Dexterity) == 500);
    REQUIRE(Buy(hero, Dexterity, 500));
    REQUIRE(Buy(hero, Intelligence, 500));
    CHECK(hero.fSpentExp == 1150);
    CHECK(hero.psDexterity.fpBaseValue == 26);
    CHECK(hero.psIntelligence.fpBaseValue == 26);
    CHECK(Price(hero, Strength) == 80000); // второй уровень виден с ценой, но не продаётся
    CHECK_FALSE(Buy(hero, Strength, 1e9f));
    CHECK(SkillPrice(SkillsBought(hero)) == 500); // специализации цену умений не поднимают
}

TEST_CASE("Умения дорожают от числа купленных: шесть своих цен, дальше вдвое")
{
    const int expected[] = {500, 1050, 2000, 3500, 5500, 8000, 16000, 32000, 64000, 128000};
    for (int i = 0; i < 10; ++i) CHECK(SkillPrice(i) == expected[i]);
    Hero hero;
    for (int spec = 0; spec < SpecCount; ++spec) Set(hero, spec, 1);
    int bought = 0;
    for (int id = SpecCount; id < Count; ++id, ++bought) {
        CHECK(Price(hero, id) == SkillPrice(bought));
        REQUIRE(Buy(hero, id, 2e9f));
    }
    CHECK(SkillsBought(hero) == 18);
    CHECK(SkillPrice(16) > 0); // самая дорогая ещё помещается в число
}

TEST_CASE("Второй и третий уровни видны с ценой, но не продаются")
{
    Hero hero;
    Set(hero, Strength, 1);
    Set(hero, Riposte, 1);
    CHECK(Price(hero, Riposte) == 80000);
    CHECK_FALSE(Buy(hero, Riposte, 1e9f));
    hero.cTalents[Riposte] = 2;
    CHECK(Price(hero, Riposte) == 3500000);
    CHECK_FALSE(CanBuy(hero, Riposte, 1e9f));
}

TEST_CASE("Умение открывает своя ветка, гибриду нужны обе или любая")
{
    Hero hero;
    CHECK_FALSE(CanBuy(hero, Reap, 1e6f));
    CHECK(Missing(hero, Reap) == Strength);
    CHECK_FALSE(Open(hero, Hunter));
    Set(hero, Dexterity, 1);
    CHECK(Open(hero, Hunter));
    CHECK(Open(hero, Surgeon));
    CHECK_FALSE(Open(hero, SecondSkin));
    CHECK(Missing(hero, SecondSkin) == Strength);
    CHECK(Missing(hero, BladeMagic) == Intelligence);
    Set(hero, Strength, 1);
    CHECK(Open(hero, SecondSkin));
    CHECK(Open(hero, Ambidexter));
    CHECK_FALSE(Open(hero, IronWill));
    CHECK(Missing(hero, Ambidexter) == -1);
}

TEST_CASE("Отмена и сброс возвращают характеристику, повторная запись её не портит")
{
    Hero hero;
    const unsigned char nothing[24] = {};
    Set(hero, Strength, 1);
    Set(hero, Strength, 1);
    CHECK(hero.psStrength.fpBaseValue == 26);
    Assign(hero, nothing);
    CHECK(hero.psStrength.fpBaseValue == 25);
    CHECK_FALSE(Has(hero, Strength));
}

TEST_CASE("Тексты: у каждого умения есть описание с числами из F10, всё читается в CP1251")
{
    NewCombat::Settings s;
    CHECK(Describe(Riposte, s).find("50%") != std::string::npos);
    s.riposteDamage = 65;
    CHECK(Describe(Riposte, s).find("65%") != std::string::npos);
    for (int id = 0; id < Count; ++id) {
        CAPTURE(id);
        CHECK(Describe(id, s).size() > 10);
        CHECK(CombatReport::ToCp1251(Describe(id, s) + Of(id).name + Of(id).next + Branch(id)).find('?') == std::string::npos);
        CHECK((Of(id).glyph[0] != 0) != (Of(id).icon >= 0));
    }
    CHECK(Branch(SecondSkin) == u8"Сила + Ловкость");
    CHECK(Branch(Hunter) == u8"Ловкость или Разум");
    CHECK(Spaced(80000) == "80 000");
    CHECK(Spaced(3500000) == "3 500 000");
    CHECK(Spaced(500) == "500");
}

TEST_CASE("Цена на кнопке не длиннее четырёх знаков")
{
    CHECK(Short(500) == "500");
    CHECK(Short(8000) == "8000");
    CHECK(Short(16000) == "16k");
    CHECK(Short(128000) == "128k");
    CHECK(Short(1024000) == "1m");
    CHECK(Short(3500000) == "3.5m");
    CHECK(Short(16384000) == "16m");
    for (int bought = 0; bought < Count; ++bought) CHECK(Short(SkillPrice(bought)).size() <= 4);
    CHECK(TalentWindow::kPips + 3 * TalentWindow::kPipStep <= TalentWindow::kButtonLeft);
}

TEST_CASE("Значки умений совпадают с рисунками журнала")
{
    using owned::CombatIcon;
    CHECK(kIconMiss == int(CombatIcon::miss));
    CHECK(kIconArmor == int(CombatIcon::armor));
    CHECK(kIconArrow == int(CombatIcon::arrow));
    CHECK(kIconBack == int(CombatIcon::back));
    CHECK(kIconFull == int(CombatIcon::diamond));
    CHECK(kIconEmpty == int(CombatIcon::diamond_empty));
    CHECK(kIconSource == int(CombatIcon::source));
    CHECK(kIconHands == int(CombatIcon::hands));
    CHECK(kIconBladeMagic == int(CombatIcon::blade_magic));
}

TEST_CASE("Окно умений: каждое умение один раз, строки не перекрываются и влезают без прокрутки")
{
    int seen[Count] = {};
    for (int row = 0; row < TalentWindow::kRowCount; ++row) {
        if (TalentWindow::TalentAt(row) >= 0) ++seen[TalentWindow::TalentAt(row)];
        if (row) CHECK(TalentWindow::Top(row) - TalentWindow::Top(row - 1) >= TalentWindow::kRowHeight);
    }
    for (int count : seen) CHECK(count == 1);
    CHECK(TalentWindow::Top(TalentWindow::kRowCount - 1) + TalentWindow::kRowHeight <= 380);
    CHECK(TalentWindow::kRowCount <= 23); // столько областей щелчка в окне
    CHECK(TalentWindow::TalentAt(99) == -1);
    CHECK(TalentWindow::kPips + 3 * TalentWindow::kPipStep <= 350); // дальше кнопка с ценой
}

TEST_CASE("Экспертные умения: влезают в левую рамку, тексты читаются в CP1251")
{
    CHECK(TalentWindow::kExpertFirst + kExpertCount <= TalentWindow::kLeftRows);
    CHECK(TalentWindow::ExpertAt(TalentWindow::kExpertTitle) == -1);
    for (int i = 0; i < kExpertCount; ++i) {
        CHECK(TalentWindow::ExpertAt(TalentWindow::kExpertFirst + i) == i);
        CHECK(CombatReport::ToCp1251(kExperts[i].name).find('?') == std::string::npos);
        CHECK(CombatReport::ToCp1251(kExperts[i].text).find('?') == std::string::npos);
    }
    CHECK(TalentWindow::ExpertAt(TalentWindow::kExpertFirst + kExpertCount) == -1);
}

TEST_CASE("«Зуб за зуб» и «Убийца» умножают готовый удар, «Убийца» только из скрытности")
{
    const NewCombat::Settings s;
    NewCombat::Strike strike;
    strike.share[0] = 0;
    strike.share[NewCombat::Slashing] = 1;
    strike.ambush = Faster(s.assassinDamage);
    CHECK(NewCombat::DamageMultiplier(s, strike, false, false) == doctest::Approx(1));
    CHECK(NewCombat::DamageMultiplier(s, strike, false, true) == doctest::Approx(1.5f * 1.6f));
    strike.power = Faster(s.riposteDamage);
    CHECK(NewCombat::DamageMultiplier(s, strike, false, false) == doctest::Approx(1.5f));
    CHECK(NewCombat::DamageMultiplier(s, strike, true, false) == doctest::Approx(2.25f));
}

TEST_CASE("Готовность тратится один раз и не живёт вечно")
{
    const NewCombat::Settings s;
    State state;
    CHECK_FALSE(State::Ready(state.riposte, 0));
    state.moment = State::After(100, kReadySeconds);
    CHECK(state.AttackSpeed(s, 101, false) == doctest::Approx(1.33f));
    CHECK(state.AttackSpeed(s, 101, true) == doctest::Approx(1.33f));
    CHECK(state.AttackSpeed(s, 102, true) == doctest::Approx(1));
    state.riposte = State::After(100, kReadySeconds);
    CHECK_FALSE(State::Take(state.riposte, 100 + kReadySeconds * 15));
}

TEST_CASE("«Кровавый раж» ускоряет всё пять секунд, «Меч и магия» одно заклинание")
{
    const NewCombat::Settings s;
    State state;
    state.rage = State::After(0, s.rageSeconds);
    CHECK(state.AttackSpeed(s, 74, true) == doctest::Approx(1.33f));
    CHECK(state.CastSpeed(s, 74) == doctest::Approx(1.33f));
    CHECK(state.AttackSpeed(s, 75, true) == doctest::Approx(1));
    state.ambush = State::After(100, kReadySeconds);
    CHECK(state.CastSpeed(s, 110) == doctest::Approx(1.3f));
    CHECK(state.AttackSpeed(s, 110, false) == doctest::Approx(1));
    state.BeginReading();
    CHECK(state.CastSpeed(s, 111) == doctest::Approx(1.f));
    CHECK(60.f / Talents::Faster(s.weaveSpeed) == doctest::Approx(50.f));
    CHECK(s.elementSkill == 15);
}

TEST_CASE("«Железная воля»: минус 10% цены за пропущенный удар, не больше половины")
{
    const NewCombat::Settings s;
    State state;
    state.BeginReading();
    CHECK(state.Cost(s) == doctest::Approx(1));
    state.endured = 3;
    CHECK(state.Cost(s) == doctest::Approx(.7f));
    state.endured = 9;
    CHECK(state.Cost(s) == doctest::Approx(.5f));
    state.BeginReading();
    CHECK(state.Cost(s) == doctest::Approx(1));
}

TEST_CASE("«Хирург»: рана на треть действует как на половину, лечение её снимает")
{
    const NewCombat::Settings s;
    CHECK(WoundShare(s, 20, 30, 0) == doctest::Approx(20 / 30.f));
    CHECK(WoundShare(s, 20, 30, 10) == doctest::Approx(.5f));
    CHECK(HandSpeed(WoundShare(s, 20, 30, 10)) == doctest::Approx(.75f)); // на четверть медленнее
    CHECK(WoundShare(s, 30, 30, 10) == doctest::Approx(1));
    CHECK(WoundShare(s, 0, 30, 30) == doctest::Approx(0));
    CHECK(WoundShare(s, 5, 0, 0) == doctest::Approx(1));
}

TEST_CASE("Хромота: скорость падает ровно вместе с ногой, до 40% у выбитой")
{
    const NewCombat::Settings s;
    CHECK(LegSpeed(1, s.lameSpeed) == doctest::Approx(1));
    CHECK(LegSpeed(.5f, s.lameSpeed) == doctest::Approx(.7f));
    CHECK(LegSpeed(0, s.lameSpeed) == doctest::Approx(.4f));
    CHECK(s.lameSpeed == kModLameSpeed); // начальное значение не меняет скорость, посчитанную модом
    CHECK(LegSpeed(.5f, 100) == doctest::Approx(1));
}

TEST_CASE("Цена щита: лёгкий до 15, тяжёлый от 18, между ними ровно")
{
    const NewCombat::Settings s;
    CHECK(NewCombat::ShieldDodge(s, 10) == doctest::Approx(3));
    CHECK(NewCombat::ShieldDodge(s, 15) == doctest::Approx(3));
    CHECK(NewCombat::ShieldDodge(s, 16.5f) == doctest::Approx(5));
    CHECK(NewCombat::ShieldDodge(s, 23) == doctest::Approx(7));
    CHECK(NewCombat::ShieldNoise(s, 11) == doctest::Approx(10));
    CHECK(NewCombat::ShieldNoise(s, 23) == doctest::Approx(25));
}

TEST_CASE("«Вторая кожа»: доспех на ступень легче, легче лёгкого не бывает")
{
    using NewCombat::ArmorClass;
    CHECK(NewCombat::Lighter(ArmorClass::SuperHeavy) == ArmorClass::Heavy);
    CHECK(NewCombat::Lighter(ArmorClass::Medium) == ArmorClass::Light);
    CHECK(NewCombat::Lighter(ArmorClass::Light) == ArmorClass::Light);
}

TEST_CASE("Чтение: общее время прежнее, выпуск ближе к концу, ускорение действует и на простые")
{
    const auto total = [](const CastRhythm::Plan& plan) { return plan.Release() + plan.ending; };
    const auto simple = CastRhythm::Make(20, 48, 14, 1); // короче движения чтения не бывает
    CHECK(total(simple) == 48);
    CHECK(simple.Release() == 38);
    const auto arrow = CastRhythm::Make(124, 48, 14, 1);
    CHECK(total(arrow) == 124);
    CHECK(arrow.Release() == 114);
    CHECK(arrow.raise == 14);
    const auto quick = CastRhythm::Make(20, 48, 14, 1.2f);
    CHECK(total(quick) == 40);
    CHECK(quick.Release() == 30);
    const auto extreme = CastRhythm::Make(1, 48, 14, 8);
    CHECK(total(extreme) == 6);
    CHECK(extreme.Release() >= 1);
}

TEST_CASE("«Железная воля» снимает долю прошедшего урона")
{
    NewCombat::Settings s;
    NewCombat::Strike strike;
    NewCombat::Target target;
    const float whole = NewCombat::Pass(s, strike, target, 1, 20, 0, false);
    target.guard = .75f;
    CHECK(NewCombat::Pass(s, strike, target, 1, 20, 0, false) == doctest::Approx(whole * .75f));
}

TEST_CASE("«Глаза хищника»: на три метра дальше и днём, и в полной темноте")
{
    const float sight = 20, night = 40, gain = 3, widened = Talents::NightSight(sight, night, gain);
    CHECK((sight + gain) * widened * .01f == doctest::Approx(sight * night * .01f + gain));
    CHECK(Talents::NightSight(20, 100, 3) == doctest::Approx(100));
    CHECK(Talents::NightSight(0, 0, 0) == 0);
}
