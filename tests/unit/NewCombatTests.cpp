#include "doctest/doctest.h"
#include "Game/Magic/MagicCatalog.h"

TEST_CASE("Пять чар имеют отдельные рецепты и собственные параметры")
{
    using namespace TrialCharms;
    CHECK(std::size(Recipes) == 5);
    int index = 0;
    for (auto recipe : Recipes) {
        CHECK(MagicCatalog::Act(MagicCatalog::Spells, recipe.code) == (index < 2 ? 1 : 2));
        CHECK(Active(LightStep + index));
        ++index;
    }
    CHECK(Health(32) == doctest::Approx(1.16f));
    CHECK(Movement(1.8f) == doctest::Approx(1 + 1.8f / 23));
    CHECK(Weapon(32, 100, 100) == 1);
    CHECK(Weapon(32, 50, 100) == doctest::Approx(1.048f));
    CHECK(Weapon(32, 0, 100) == doctest::Approx(1.096f));
}
#include "Game/Combat/Danger.h"
#include "Game/Combat/CombatReport.h"
#include "Game/Combat/NewCombatSettings.h"
#include "external/owned-renderer/Source/renderer_ui_ru.h"


TEST_CASE("Каталог магии открывается по актам, высшие руны только в наградах")
{
    using namespace MagicCatalog;
    CHECK(std::size(Spells) == 35);
    CHECK(std::size(Runes) == 35);
    for (int shop = 2; shop <= 5; ++shop) {
        int spells = 0, runes = 0;
        for (auto entry : Spells) spells += Sold(entry.act, shop);
        for (auto entry : Runes) runes += Sold(entry.act, shop);
        CHECK(spells == (shop == 2 ? 15 : shop == 3 ? 26 : 35));
        CHECK(runes == (shop == 2 ? 12 : shop == 3 ? 20 : 28));
    }
    for (auto code : {"fh","fo","fg","fl","fu"}) CHECK(Act(Runes, code) == 0);
    CHECK_FALSE(Sold(Act(Spells, "fireball"), 2));
    CHECK_FALSE(Sold(Act(Spells, "stun"), 2));
    CHECK(12 + Bonus("weak") == 32);
    CHECK(Bonus("shrink") == 0);
    CHECK(Bonus("stench") == 0);
}
#include <random>
#include <set>
#include <string>
#include <vector>

#include "Game/Magic/MagicEffects.h"

TEST_CASE("Немощь снижает удар, Замедление снижает движение")
{
    CHECK(MagicEffects::WeaponAfterWeakness(32) == doctest::Approx(.904f));
    CHECK(MagicEffects::MovementAfterSlow(1.1f) == doctest::Approx(1 - 1.1f / 23));
}

using namespace NewCombat;

TEST_CASE("Сила чар важнее срока, парализация не обновляется")
{
    using MagicEffects::Replace;
    CHECK(Replace(5, 90, 6, 10, false));
    CHECK_FALSE(Replace(6, 10, 5, 90, false));
    CHECK(Replace(6, 10, 6, 90, false));
    CHECK_FALSE(Replace(6, 90, 6, 10, false));
    CHECK_FALSE(Replace(6, 90, 6, 90, false));
    CHECK(Replace(-5, 90, -6, 10, false));
    CHECK_FALSE(Replace(5, 1, 6, 90, true));
    CHECK(Replace(5, 0, 6, 90, true));
    struct Effect { int nSpellID, nDuration; float fpPower; };
    struct Active {
        Effect entries[2];
        int GetSize() const { return 2; }
        const Effect& operator[](int i) const { return entries[i]; }
    };
    const Active active{{{1, 50, 30}, {2, 20, 10}}};
    CHECK(MagicEffects::Accept(active, Effect{2, 5, 15}, false));
    CHECK_FALSE(MagicEffects::Accept(active, Effect{2, 5, 15}, true));
    CHECK_FALSE(MagicEffects::Accept(active, Effect{1, 80, 15}, false));
    CHECK(MagicEffects::Accept(active, Effect{3, 5, 1}, false));
}

TEST_CASE("Стены и туман дают шесть импульсов за 45 шагов")
{
    for (int duration : {1, 8, 9, 45, 48}) {
        int count = 0;
        for (int left = duration; left >= 0; --left)
            if (MagicEffects::Pulse(duration, left)) {
                CHECK(duration - left == count * 8);
                ++count;
            }
        CHECK(count == MagicEffects::Pulses(duration));
        CHECK(count * MagicEffects::Fraction(duration) == doctest::Approx(1));
        if (duration == 45) CHECK(count == 6);
    }
}

TEST_CASE("Руны считаются от чертежа, подавление ограничено половиной надбавки")
{
    RuneTotals r;
    for (int i = 0; i < 2; ++i) r.Add("e0", .25, 8, 12);
    CHECK(r.Power(34, 75) == 51);
    CHECK(r.Mana(28) == 52);
    CHECK(r.Complexity(15) == 31);
    RuneTotals reverse;
    for (int i = 0; i < 4; ++i) reverse.Add("m0", 0, -4, 3);
    CHECK(reverse.Complexity(15) == 15);
    for (int i = 0; i < 4; ++i) {
        reverse.Add("e0", .25, 8, 12);
        if (i < 2) r.Add("e0", .25, 8, 12);
        r.Add("m0", 0, -4, 3);
    }
    CHECK(r.Complexity(15) == 31);
    CHECK(reverse.Complexity(15) == r.Complexity(15));
    CHECK(reverse.Power(34, 75) == r.Power(34, 75));
    RuneTotals item;
    item.Add("it", 1, 5, 5);
    item.Add("ic", 2, 5, 5);
    CHECK(item.Power(100, 75) == 25);
    CHECK(item.Mana(28) == 38);
    item.Add("m3", 0, -16, 12);
    CHECK(item.Complexity(115) == SpellLimit);
    CHECK(item.Complexity(116) > SpellLimit);
    item.Add("im3", 0, 8, -24);
    CHECK(item.Mana(28) == 28);
    item.Add("xa1", 30, 6, 10);
    item.Add("xa2", 60, 12, 20);
    CHECK(item.Actions(190) == 100);
    item.Add("r2", 1.5, 18, 30);
    item.Add("r1", 1, 12, 20);
    CHECK(item.Range(10) == 14);
}

TEST_CASE("Плетение ограничивает силу, скорость и ошибку")
{
    const Settings rules;
    const auto check = [&](float delta, float power, float speed, float error) {
        const auto result = WeaveSpell(rules, delta);
        CHECK(result.power == doctest::Approx(power));
        CHECK(result.speed == doctest::Approx(speed));
        CHECK(result.error == doctest::Approx(error));
        CHECK(result.Result(0) == doctest::Approx(error > 0 ? power / 2 : power));
        CHECK(result.Result(error) == doctest::Approx(power));
    };
    check(5 - SpellLimit, .2f, .8f, 50);
    check(-100, .2f, .8f, 50);
    check(-16, .68f, .96f, 16);
    check(0, 1, 1, 0);
    check(15, 1.0375f, 1.075f, 0);
    check(120, 1.25f, 1.5f, 0);
}

TEST_CASE("Запас концентрации и границы отдыха")
{
    const Settings rules;
    CHECK(Concentration(30000, 25, 1) == doctest::Approx(77.21).epsilon(.0001));
    CHECK(Concentration(30000, 26, 1) == doctest::Approx(80.30).epsilon(.0001));
    CHECK(Concentration(30000, 26, 1.15f) == doctest::Approx(92.34).epsilon(.0001));
    CHECK_FALSE(RestReady(rules, 149));
    CHECK(RestReady(rules, 150));
    CHECK(PreventsRest(rules, 625));
    CHECK_FALSE(PreventsRest(rules, 625.01f));
}

TEST_CASE("Стихия: посох, стрела и импульс используют одну защиту")
{
    Settings s;
    Strike staff;
    staff.share[0] = 0;
    staff.share[PhysicalCount] = 1;
    for (float mixed : {0.f, 7.f}) for (float armor : {0.f, 40.f}) for (float block : {0.f, 8.f}) {
        Target target;
        target.armor[Body][PhysicalCount] = Resistance(mixed, mixed, armor);
        const float d = 20 - block * .5f;
        const float expected = d*d / (d + 2*armor);
        CHECK(Pass(s, staff, target, Body, 20, block, false) == doctest::Approx(expected));
        CHECK(MagicHit(s, 20, armor, block) == doctest::Approx(expected));
        CHECK(MagicHit(s, 2, armor, block, .1f) == doctest::Approx(expected * .1f));
    }
    CHECK(Resistance(-7, 0, 3) == 0);
}
using doctest::Approx;

namespace {

const Settings s;

struct Dice {
    std::mt19937 engine{12345};
    float operator()() { return std::uniform_real_distribution<float>(0, 100)(engine); }
};

struct FightResult { double wins, loss; };

// Герой против нескольких одинаковых врагов вплотную, бьёт одного до конца.
FightResult Fight(const Fighter& hero, const Fighter& enemy, int enemies)
{
    Dice dice;
    const int fights = 4000;
    int wins = 0;
    double loss = 0;
    for (int fight = 0; fight < fights; ++fight) {
        Wounds heroBody(hero.frame);
        std::vector<Wounds> foes(enemies, Wounds(enemy.frame));
        std::vector<float> next(enemies);
        for (float& time : next) time = dice() * .01f * enemy.period;
        float heroNext = dice() * .01f * hero.period;
        std::size_t current = 0;
        while (current < foes.size() && !heroBody.Dead()) {
            std::size_t first = current;
            for (std::size_t i = current; i < foes.size(); ++i) if (next[i] < next[first]) first = i;
            if (heroNext <= next[first]) {
                const Outcome blow = Resolve(s, hero.strike, enemy.target, dice);
                foes[current].Hit(blow.part, blow.damage);
                if (foes[current].Dead()) ++current;
                heroNext += hero.period;
            } else {
                const Outcome blow = Resolve(s, enemy.strike, hero.target, dice);
                heroBody.Hit(blow.part, blow.damage);
                next[first] += enemy.period;
            }
        }
        if (heroBody.Dead()) continue;
        ++wins;
        loss += 100 * (1 - heroBody.Left());
    }
    return {100.0 * wins / fights, wins ? loss / wins : 100};
}

void SetType(Strike& strike, int type)
{
    for (float& share : strike.share) share = 0;
    strike.share[type] = 1;
}

Fighter Enemy(float hp, float period, Damage damage, int type, float crit, float attack, float defense, float armor)
{
    Fighter result;
    result.frame = Frame(hp);
    result.period = period;
    result.strike.accuracy = EnemyAccuracy(s, attack);
    result.strike.damage = damage;
    result.strike.critChance = crit;
    SetType(result.strike, type);
    result.target.dodge = EnemyDodge(s, defense, 0, 1, 0);
    for (auto& part : result.target.armor) for (int i = 0; i < PhysicalCount; ++i) part[i] = armor;
    return result;
}

// Новая игра, нормальная сложность: шерстяная одежда и каменный кинжал, навык 5.
Fighter Novice()
{
    Fighter result;
    result.frame = Frame(48.76f);
    result.period = 3.533f;
    result.strike.accuracy = HeroAccuracy(s, 5.f - 5.f); // навык и мастерство камня
    result.strike.damage = {9.88f, 10.38f};
    result.strike.critChance = CritChance(s, Piercing);
    result.target.dodge = HeroDodge(s, 25, ArmorDodge(s, Worn{}), .1f, 1, 0);
    result.target.parry = Parry(s, 2.34f, 0);
    const float cloth[] = {0, .12f, .19f, .19f, .19f, .19f};
    for (int part = 0; part < PartCount; ++part) for (float& armor : result.target.armor[part]) armor = cloth[part];
    return result;
}

} // namespace

TEST_SUITE_BEGIN("Новый бой");

TEST_CASE("Мастерство: запас, равенство и нехватка")
{
    struct Row { float surplus, percent; };
    for (const Row& row : {Row{0, 0}, Row{10, 5}, Row{20, 10}, Row{60, 10}, Row{-20, -12.5f}, Row{-40, -25}, Row{-50, -35},
                           Row{-75, -60}, Row{-115, -60}})
    {
        CAPTURE(row.surplus);
        CHECK(Mastery(s, row.surplus) == Approx(row.percent));
    }
}

TEST_CASE("Попадание: уворот, часть тела и пределы 5 и 95%")
{
    CHECK(HitChance(s, 100, 15, Body, true, false) == Approx(85));
    CHECK(HitChance(s, 100, 15, Head, true, false) == Approx(65));
    CHECK(HitChance(s, 100, 15, LeftHand, true, false) == Approx(75));
    CHECK(HitChance(s, 100, 15, RightLeg, true, false) == Approx(75));
    CHECK(HitChance(s, 110, 0, Body, false, false) == Approx(95));
    CHECK(HitChance(s, 40, 40, Head, true, false) == Approx(5));
}

TEST_CASE("Курсор-меч бьёт в случайную часть без штрафа")
{
    CHECK(HitChance(s, 100, 15, Head, false, false) == Approx(85));
    int cells[PartCount] = {};
    for (int cell = 0; cell < 20; ++cell) ++cells[RandomPart(cell)];
    CHECK(cells[Body] == 7);
    CHECK(cells[LeftLeg] == 4);
    CHECK(cells[RightLeg] == 3);
    CHECK(cells[Head] == 2);
    CHECK(cells[LeftHand] == 2);
    CHECK(cells[RightHand] == 2);
}

TEST_CASE("Внезапная атака попадает всегда")
{
    CHECK(HitChance(s, 5, 40, Head, true, true) == Approx(100));
    Strike strike;
    strike.accuracy = 0;
    strike.damage = {10, 10};
    strike.backstab = true;
    Target target;
    target.dodge = 40;
    target.parry = 35;
    target.blockChance = 100;
    target.block = 100;
    Dice dice;
    for (int i = 0; i < 1000; ++i) REQUIRE(Resolve(s, strike, target, dice).damage > 0);
}

TEST_CASE("Враг: меткость и уворот из нынешних атаки и защиты")
{
    CHECK(EnemyAccuracy(s, 10) == Approx(81));
    CHECK(EnemyAccuracy(s, 200) == Approx(95));
    CHECK(EnemyDodge(s, 20, 0, 1, 0) == Approx(17));
    CHECK(EnemyDodge(s, 200, 0, 1, 0) == Approx(35));
    CHECK(EnemyDodge(s, 0, 0, 0, 0) == Approx(0));
    // Доспех и щит мешают врагу так же, как герою: лёгкий доспех ничего не отнимает, тяжёлый 10, щит от 3 до 7.
    CHECK(GearBurden(s, Worn{}, 0) == Approx(0));
    CHECK(GearBurden(s, Worn{ArmorClass::Heavy, ArmorClass::Heavy, ArmorClass::Heavy}, ShieldDodge(s, 18)) == Approx(17));
    CHECK(EnemyDodge(s, 200, 10, 1, 0) == Approx(25)); // отнимается от предела, а не от числа до него
}

TEST_CASE("Уворот героя: ловкость, броня, груз, рана ноги и предел 40%")
{
    const auto dodge = [](float dexterity, float armor, float load, float legs, float grace) {
        return HeroDodge(s, dexterity, armor, load, legs, grace);
    };
    CHECK(dodge(25, 10, 0, 1, 0) == Approx(15));
    CHECK(dodge(30, 10, 0, 1, 0) == Approx(20));
    CHECK(dodge(20, 10, 0, 1, 0) == Approx(15));
    CHECK(dodge(25, 10, .7f, 1, 0) == Approx(11));
    CHECK(dodge(25, 10, 0, .5f, 0) == Approx(12));
    CHECK(dodge(25, 10, 0, 1, 12) == Approx(27)); // «Грациозность»
    CHECK(dodge(80, 10, 0, 1, 30) == Approx(40));
    CHECK(dodge(25, -5, 1.5f, 0, 0) == Approx(0));
}

TEST_CASE("Вес брони по названию формы и по весу нагрудника")
{
    CHECK(ArmorClassOf("vlcsh", 0) == ArmorClass::Light);
    CHECK(ArmorClassOf("lfp1", 0) == ArmorClass::Light);
    CHECK(ArmorClassOf("llgipat special highest plate", 0) == ArmorClass::Light);
    CHECK(ArmorClassOf("mlp", 0) == ArmorClass::Medium);
    CHECK(ArmorClassOf("msp", 0) == ArmorClass::Medium);
    CHECK(ArmorClassOf("mmskeleton plate2", 0) == ArmorClass::Medium);
    CHECK(ArmorClassOf("hmp2", 0) == ArmorClass::Heavy);
    CHECK(ArmorClassOf("vhmp", 0) == ArmorClass::SuperHeavy);
    CHECK(ArmorClassOf("VHHL", 0) == ArmorClass::SuperHeavy);
    CHECK(ArmorClassOf("ancient bronze armor", 20) == ArmorClass::Heavy);
    CHECK(ArmorClassOf("", 0) == ArmorClass::Light);
    CHECK(ArmorClassOf("m", 0) == ArmorClass::Light);
    CHECK(ArmorDodge(s, Worn{}) == Approx(10));
    CHECK(ArmorDodge(s, Worn{ArmorClass::SuperHeavy, ArmorClass::SuperHeavy, ArmorClass::SuperHeavy}) == Approx(-5));
    CHECK(ArmorDodge(s, Worn{ArmorClass::Light, ArmorClass::Medium, ArmorClass::Light}) == Approx(7.5));
}

TEST_CASE("Груз сверх половины замедляет удары")
{
    CHECK(SpeedMultiplier(s, .5f) == Approx(1));
    CHECK(SpeedMultiplier(s, .8f) == Approx(.94));
    CHECK(SpeedMultiplier(s, 1.5f) == Approx(.8));
}

TEST_CASE("Парирование: мастерство до 10%, предел 35%, вдвоём общий предел")
{
    CHECK(Parry(s, 12, 0) == Approx(12));
    CHECK(Parry(s, 12, 20) == Approx(22));
    CHECK(Parry(s, 12, -10) == Approx(7));
    CHECK(Parry(s, 5, -40) == Approx(0));
    CHECK(Parry(s, 30, 20) == Approx(35));
    CHECK(Parry(s, 0, 20) == Approx(0));
    CHECK(ParryBoth(s, 10, 10) == Approx(19));
    CHECK(ParryBoth(s, 30, 30) == Approx(35));
}

TEST_CASE("Два оружия бьют на 30% чаще одного")
{
    CHECK(PairPoints(s, 52, 52) == Approx(40));
    CHECK(PairPoints(s, 50, 54) == Approx(40));
}

TEST_CASE("Урон: сила и нехватка мастерства")
{
    CHECK(Strength(s, 35, true) == Approx(1.2));
    CHECK(Strength(s, 20, true) == Approx(.9));
    CHECK(Strength(s, 60, false) == Approx(1));

    const Damage weapon{18, 20};
    CHECK(DamageRange(s, weapon, 1, 10, false).low == Approx(18));
    CHECK(DamageRange(s, weapon, 1, -20, false).low == Approx(14));
    CHECK(DamageRange(s, weapon, 1, -40, false).low == Approx(10));
    CHECK(DamageRange(s, weapon, 1, -90, false).low == Approx(10));
    CHECK(DamageRange(s, weapon, 1.5f, -90, false).high == Approx(30));
    CHECK(DamageRange(s, weapon, 1, -90, true).low == Approx(18)); // арбалет
    CHECK(DamageRange(s, {4, 20}, 1, -90, false).low == Approx(4)); // разброс и так больше половины
}

TEST_CASE("Крит по типу урона складывается с внезапной атакой")
{
    CHECK(CritChance(s, Piercing) == Approx(15));
    CHECK(CritChance(s, Slashing) == Approx(10));
    CHECK(CritChance(s, Crushing) == Approx(5));
    CHECK(DamageMultiplier(s, Slashing, true, false) == Approx(1.5));
    CHECK(DamageMultiplier(s, Piercing, true, false) == Approx(1.25));
    CHECK(DamageMultiplier(s, Piercing, true, true) == Approx(1.75));
    CHECK(DamageMultiplier(s, Slashing, true, true) == Approx(2));
    CHECK(DamageMultiplier(s, Crushing, false, false) == Approx(1));

    Strike back;
    back.backstab = true;
    back.critChance = 15;
    CHECK(CritChance(back) == Approx(0));
    back.backstabCrits = true; // кинжал
    CHECK(CritChance(back) == Approx(100));
}

TEST_CASE("Собственный крит врага: шанс и сила из мода")
{
    Strike snake; // прокол и кислота, 25% на двойной урон
    snake.share[Piercing] = snake.share[4] = .75f;
    OwnCrit(s, snake, 25, 100);
    CHECK(CritChance(snake) == Approx(25));
    CHECK(DamageMultiplier(s, snake, true, false) == Approx(2));
    CHECK(DamageMultiplier(s, snake, true, true) == Approx(2.5)); // с внезапной атакой складывается
    CHECK(DamageMultiplier(s, snake, false, false) == Approx(1));
    CHECK(!CritPierces(snake, true)); // мимо брони бьёт только крит оружия

    Strike armed;
    armed.critChance = 15;
    OwnCrit(s, armed, 8, 66); // реже, чем у оружия: остаётся правило оружия
    CHECK(armed.critChance == Approx(15));
    CHECK(DamageMultiplier(s, armed, true, false) == Approx(1.25));
    CHECK(CritPierces(armed, true));
    OwnCrit(s, armed, 23, 56);
    CHECK(armed.critChance == Approx(23));
    CHECK(DamageMultiplier(s, armed, true, false) == Approx(1.56));

    Settings off;
    off.enemyCrit = 0;
    Strike wolf;
    OwnCrit(off, wolf, 16, 78);
    CHECK(CritChance(wolf) == Approx(0));
    off.enemyCrit = 300;
    OwnCrit(off, wolf, 50, 78);
    CHECK(CritChance(wolf) == Approx(100));
}

TEST_CASE("Броня: прошло = удар² / (удар + 2 × броня)")
{
    CHECK(Physical(s, 20, 0, Slashing, false).damage == Approx(20));
    CHECK(Physical(s, 20, 10, Slashing, false).damage == Approx(10));
    CHECK(Physical(s, 20, 10, Slashing, true).damage == Approx(10));
    CHECK(Physical(s, 20, 10, Crushing, false).damage == Approx(400.0 / 34));
    CHECK(Physical(s, 20, 10, Piercing, true).damage == Approx(400.0 / 30));
    CHECK(Physical(s, 20, 10, Slashing, false).absorbed == Approx(10));
}

TEST_CASE("Меньше единицы броня поглощает целиком")
{
    const Passed passed = Physical(s, 5, 40, Slashing, false);
    CHECK(passed.damage == 0);
    CHECK(passed.absorbed == Approx(5));
    CHECK(Physical(s, -3, 40, Slashing, false).damage == 0);
}

TEST_CASE("Защита от стихии снижает даже слабый удар без полного поглощения")
{
    Strike strike;
    SetType(strike, 4);
    Target target;
    target.armor[Body][4] = 3;
    CHECK(Pass(s, strike, target, Body, 8, 0, false) == Approx(64.f / 14));
    CHECK(Pass(s, strike, target, Body, 8, 4, false) == Approx(3)); // щит держит половину
    target.armor[Body][4] = 10;
    CHECK(Pass(s, strike, target, Body, 8, 0, false) == Approx(64.f / 28));
}

TEST_CASE("Стрела и великан не парируются, щит держит и их")
{
    Strike strike;
    strike.accuracy = 200;
    strike.damage = {10, 10};
    Target target;
    target.parry = 35;
    target.blockChance = 100;
    target.block = 4;
    Dice dice;
    int parried = 0;
    for (int i = 0; i < 2000; ++i) parried += Resolve(s, strike, target, dice).parried;
    CHECK(parried > 500);
    strike.unparried = true;
    for (int i = 0; i < 2000; ++i) {
        const Outcome blow = Resolve(s, strike, target, dice);
        REQUIRE_FALSE(blow.parried);
        if (!blow.glanced) REQUIRE(blow.damage == Approx(6));
    }
}

TEST_CASE("Скользящий удар вместо промаха: доля силы, без крита, та же броня")
{
    Strike strike;
    strike.accuracy = 40;
    strike.damage = {20, 20};
    strike.critChance = 100;
    Target target;
    for (auto& part : target.armor) part[Piercing] = 3;
    Dice dice;
    int glanced = 0;
    for (int i = 0; i < 20000; ++i) {
        const Outcome blow = Resolve(s, strike, target, dice);
        REQUIRE(blow.hit);
        REQUIRE(blow.crit == !blow.glanced);
        if (!blow.glanced) continue;
        ++glanced;
        REQUIRE(blow.raw == Approx(10));
        REQUIRE(blow.damage == Approx(Pass(s, strike, target, blow.part, 10, 0, false)));
    }
    CHECK(glanced / 200.0 == Approx(60).epsilon(.03));

    Settings plain;
    plain.glance = 0; // ползунок на нуле: обычный промах
    for (int i = 0; i < 2000; ++i) {
        const Outcome blow = Resolve(plain, strike, target, dice);
        REQUIRE(blow.hit == !blow.glanced);
        if (!blow.hit) REQUIRE(blow.damage == 0);
    }
}

TEST_CASE("Скрытых серий нет: удары не зависят от прошлых")
{
    Strike strike;
    strike.accuracy = 50;
    strike.damage = {10, 10};
    const Target target;
    Dice dice;
    int run = 0, longest = 0, afterMiss = 0, hitsAfterMiss = 0;
    bool missed = false;
    for (int i = 0; i < 100000; ++i) {
        const bool hit = !Resolve(s, strike, target, dice).glanced;
        if (missed) { ++afterMiss; hitsAfterMiss += hit; }
        missed = !hit;
        run = hit ? 0 : run + 1;
        longest = (std::max)(longest, run);
    }
    CHECK(longest > 10); // старый бой обрывал серию на девятом промахе
    CHECK(100.0 * hitsAfterMiss / afterMiss == Approx(50).epsilon(.02));
}

TEST_CASE("Прогноз под курсором равен ста тысячам настоящих ударов")
{
    Strike strike;
    strike.accuracy = 90;
    strike.accuracyBonus = 5;
    strike.damage = {15, 25};
    strike.critChance = 0; // прогноз показывает урон без крита
    Target target;
    target.dodge = 17;
    target.parry = 12;
    for (int part = 0; part < PartCount; ++part) target.armor[part][Piercing] = float(part * 2);

    for (int aimed = -1; aimed < PartCount; ++aimed) {
        CAPTURE(aimed);
        strike.aimed = aimed >= 0;
        strike.part = aimed >= 0 ? aimed : int(Body);
        const Forecast forecast = Predict(s, strike, target);
        Dice dice;
        const int blows = 100000;
        int landed = 0;
        double sum = 0;
        for (int i = 0; i < blows; ++i) {
            const Outcome blow = Resolve(s, strike, target, dice);
            if (blow.glanced || blow.parried) continue;
            ++landed;
            sum += blow.damage;
        }
        CHECK(100.0 * landed / blows == Approx(forecast.chance).epsilon(.01));
        CHECK(sum / landed == Approx((forecast.low + forecast.high) / 2).epsilon(.02));
    }
}

TEST_CASE("Прогноз внезапной атаки учитывает прибавку и верный крит кинжала")
{
    Strike strike;
    strike.damage = {10, 20};
    strike.backstab = strike.backstabCrits = true;
    const Forecast dagger = Predict(s, strike, Target{});
    CHECK(dagger.chance == Approx(100));
    CHECK(dagger.low == Approx(17.5));
    CHECK(dagger.high == Approx(35));
    strike.backstabCrits = strike.backstabPays = false; // двуручное, лук, посох
    CHECK(Predict(s, strike, Target{}).high == Approx(20));
}

TEST_CASE("Лягушки Развалин не забивают голого новичка")
{
    Fighter naked = Novice();
    for (auto& part : naked.target.armor) for (float& armor : part) armor = 0;
    const FightResult common = Fight(naked, Enemy(34, 3.87f, {6, 6}, 4, 0, 10, 10, 0), 1); // ToadM1
    CHECK(common.wins > 99);
    CHECK(common.loss < 35);
    const FightResult strong = Fight(naked, Enemy(35, 3.87f, {12.32f, 12.32f}, 4, 0, 21, 21, 0), 1); // ToadM4
    CHECK(strong.wins > 30); // взрослая жаба голому новичку уже опасна
}

TEST_CASE("Скользящий удар уходит в корпус, а твёрдая рука держит прицел")
{
    Strike shot;
    shot.accuracy = 40;
    shot.aimed = true;
    shot.part = Head;
    Target target;
    const auto places = [&] {
        FixedDice dice;
        int full = 0, glanced = 0;
        for (int i = 0; i < 2000; ++i) {
            const Outcome blow = Resolve(s, shot, target, dice);
            CHECK(blow.part == LandingPart(shot, Head, blow.glanced));
            (blow.glanced ? glanced : full) += blow.part == Head;
        }
        CHECK(full > 0);
        return glanced;
    };
    CHECK(places() == 0);
    shot.steady = true;
    CHECK(places() > 0);
    shot.aimed = false; // без прицела умение ничего не даёт
    CHECK(LandingPart(shot, Head, true) == Body);
    CHECK(LandingPart(shot, Head, false) == Head);
}

TEST_CASE("Конец первого акта: один орк по силам, два почти смерть")
{
    // Воин: топор из обсидиана, щит, шкура чёрного волка, навык 48.
    Fighter warrior;
    warrior.frame = Frame(73.4f);
    warrior.period = 3.867f;
    const float surplus = 48.f - 45.f; // обсидиан 40, топор 5
    warrior.strike.accuracy = HeroAccuracy(s, surplus);
    warrior.strike.damage = DamageRange(s, {34.4f, 40.f}, Strength(s, 28, true), surplus, false);
    warrior.strike.critChance = CritChance(s, Slashing);
    SetType(warrior.strike, Slashing);
    warrior.target.dodge = HeroDodge(s, 27, ArmorDodge(s, Worn{}), .45f, 1, 0);
    warrior.target.parry = Parry(s, 1.5f, surplus);
    warrior.target.blockChance = 38;
    warrior.target.block = 13.4f;
    const float armor[] = {1.6f, 3.2f, 3.1f, 3.1f, 2.8f, 2.8f};
    for (int part = 0; part < PartCount; ++part) for (int i = 0; i < PhysicalCount; ++i) warrior.target.armor[part][i] = armor[part];

    // Пещерный орк (Урук), собран из слоёв: каменный боевой молот и гранитный доспех, UROrcMaleF6.
    const Fighter orc = Enemy(55, 4.5f, {25.4f, 26}, Crushing, CritChance(s, Crushing), 28, 33, 5.6f);
    const FightResult one = Fight(warrior, orc, 1), two = Fight(warrior, orc, 2);
    MESSAGE("один орк: " << one.wins << "%, -" << one.loss << "; два: " << two.wins << "%");
    CHECK(one.wins > 85);
    CHECK(two.wins < 45);
}

TEST_CASE("Новые ручки сложности по умолчанию ничего не меняют")
{
    CHECK(Settings().enemyDamage == 100);
    CHECK(Settings().bowMastery == 0);
}

TEST_CASE("Ползунки: начальные значения документа внутри границ, имена не повторяются")
{
    const Settings defaults, current = Current();
    std::set<std::string> keys;
    for (const Slider& slider : kSliders) {
        CAPTURE(slider.key);
        CHECK(defaults.*slider.field >= slider.low);
        CHECK(defaults.*slider.field <= slider.high);
        CHECK(current.*slider.field == defaults.*slider.field);
        CHECK(keys.insert(slider.key).second);
        CHECK(std::strlen(slider.help) > 20); // подсказка в F10 есть у каждого ползунка
    }
    CHECK(current.enabled);
}

TEST_CASE("У каждого ползунка боя есть русское название и подсказка")
{
    for (const Slider& slider : kSliders) {
        CAPTURE(slider.key);
        const auto* entry = std::find_if(std::begin(owned::ui_ru::kOptions), std::end(owned::ui_ru::kOptions),
            [&](const owned::ui_ru::KeyEntry& row) { return !std::strcmp(row.key, slider.key); });
        REQUIRE(entry != std::end(owned::ui_ru::kOptions));
        CHECK(entry->label);
        CHECK(entry->description);
    }
}

TEST_CASE("Подпись «Враг»: рана руки, ускорение и Усиление не меняют покой юнита")
{
    // Мод: действия = покой * рана + ускорение - замедление, здоровье = покой * (1 + Усиление * 0,005).
    CHECK(RestedAction(15, 1, 0) == Approx(15));
    CHECK(RestedAction(15 * .6f, .6f, 0) == Approx(15));
    CHECK(RestedAction(15 * .6f + 4, .6f, 4) == Approx(15));
    CHECK(RestedAction(15 - 4, 1, -4) == Approx(15));
    CHECK(RestedAction(1, 0, 0) == Approx(1));
    CHECK(RestedHealth(60, 0) == Approx(60));
    CHECK(RestedHealth(60 * 1.1f, 20) == Approx(60));
    CHECK(RestedHealth(60 * .9f, -20) == Approx(60));
}

TEST_CASE("Сдвинутый ползунок действует со следующего удара")
{
    int index = 0;
    while (index < kSliderCount && kSliders[index].field != &Settings::strengthDamage) ++index;
    REQUIRE(index < kSliderCount);
    std::atomic<float>& strength = State().values[index];
    strength = 4;
    CHECK(Strength(Current(), 35, true) == Approx(1.4));
    strength = 2;
    CHECK(Strength(Current(), 35, true) == Approx(1.2));
}

TEST_SUITE_END();
