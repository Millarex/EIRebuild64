#include "doctest/doctest.h"
#include "Game/Combat/NewCombat.h"
#include "Game/Combat/CombatReport.h"
#include "Game/Combat/NewCombatMastery.h"
#include "Game/Combat/NewCombatSettings.h"

#include <random>
#include <set>
#include <string>
#include <vector>

using namespace NewCombat;
using doctest::Approx;

namespace {

const Settings s;

struct Dice {
    std::mt19937 engine{12345};
    float operator()() { return std::uniform_real_distribution<float>(0, 100)(engine); }
};

// Бойцы для проверки боёв из документа: здоровье по частям тела как в RPGSystem.cpp.
struct Fighter {
    float hp = 0, period = 1;
    Strike strike;
    Target target;
};

struct Health {
    float hp, parts[PartCount];
    static float Weight(int part) { static const float w[] = {.769f, 1, .7f, .7f, .85f, .85f}; return w[part]; }
    static float Vitality(int part) { static const float v[] = {1.01f, 1.01f, .7f, .7f, .85f, .85f}; return v[part]; }
    explicit Health(float value) : hp(value) { for (int i = 0; i < PartCount; ++i) parts[i] = hp * Weight(i); }
    float Total() const
    {
        float lost = 0;
        for (int i = 0; i < PartCount; ++i) {
            const float whole = hp * Weight(i);
            lost += (parts[i] >= 0 ? (whole - parts[i]) / whole : 1) * Vitality(i) * hp;
        }
        return hp - lost;
    }
    bool Dead() const { return Total() < .5f; }
    void Hit(int part, float damage) { parts[parts[part] > 0 ? part : int(Body)] -= damage; }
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
        Health heroBody(hero.hp);
        std::vector<Health> foes(enemies, Health(enemy.hp));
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
        loss += 100 * (1 - heroBody.Total() / hero.hp);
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
    result.hp = hp;
    result.period = period;
    result.strike.accuracy = EnemyAccuracy(s, attack);
    result.strike.damage = damage;
    result.strike.critChance = crit;
    SetType(result.strike, type);
    result.target.dodge = EnemyDodge(s, defense, 1, 0);
    for (auto& part : result.target.armor) for (int i = 0; i < PhysicalCount; ++i) part[i] = armor;
    return result;
}

// Новая игра, средняя сложность: шерстяная одежда и каменный кинжал, навык 5.
Fighter Novice()
{
    Fighter result;
    result.hp = 48.76f;
    result.period = 3.533f;
    result.strike.accuracy = HeroAccuracy(s, 5.f - RecommendedMastery("rock", 1.43f));
    result.strike.damage = {9.88f * 1.25f, 10.38f * 1.25f};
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
    CHECK(HitChance(s, 100, 15, RightLeg, true, false) == Approx(80));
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

TEST_CASE("Удар в спину попадает всегда")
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
    CHECK(EnemyAccuracy(s, 10) == Approx(64));
    CHECK(EnemyAccuracy(s, 200) == Approx(95));
    CHECK(EnemyDodge(s, 20, 1, 0) == Approx(15));
    CHECK(EnemyDodge(s, 200, 1, 0) == Approx(35));
    CHECK(EnemyDodge(s, 0, 0, 0) == Approx(0));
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

TEST_CASE("Крит по типу урона складывается с ударом в спину")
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
    CHECK(DamageMultiplier(s, snake, true, true) == Approx(2.5)); // со спины складывается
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

TEST_CASE("Стихии считаются по-старому, вычитанием")
{
    Strike strike;
    SetType(strike, 4);
    Target target;
    target.armor[Body][4] = 3;
    CHECK(Pass(s, strike, target, Body, 8, 0, false) == Approx(5));
    CHECK(Pass(s, strike, target, Body, 8, 4, false) == Approx(3)); // щит держит половину
    target.armor[Body][4] = 10;
    CHECK(Pass(s, strike, target, Body, 8, 0, false) == 0);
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
        if (blow.hit) REQUIRE(blow.damage == Approx(6));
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
        const bool hit = Resolve(s, strike, target, dice).hit;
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
            if (!blow.hit || blow.parried) continue;
            ++landed;
            sum += blow.damage;
        }
        CHECK(100.0 * landed / blows == Approx(forecast.chance).epsilon(.01));
        CHECK(sum / landed == Approx((forecast.low + forecast.high) / 2).epsilon(.02));
    }
}

TEST_CASE("Прогноз в спину учитывает прибавку и верный крит кинжала")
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

TEST_CASE("Рекомендованное мастерство есть у каждого материала оружия мода")
{
    // Материалы с ненулевым множителем урона из базы Дежавю 0.12.
    for (const char* material : {"decayed bones", "dry bones", "burned bones", "scrab bones", "dragon red bones",
             "dragon green bones", "dragon black bones", "rock", "granite", "silicon", "malachite", "bronze", "iron", "steel",
             "mithrill", "adamantium", "meteoric", "diamond", "jadeite", "astral rock", "astral metall"})
    {
        CAPTURE(material);
        CHECK(KnownMastery(material) >= 0);
    }
    CHECK(RecommendedMastery("bronze", 3.5f) == 45);
    CHECK(RecommendedMastery("malachite", 3.47f) == 45);
    CHECK(RecommendedMastery("adamantium", 10.59f) == 110);
    CHECK(RecommendedMastery("новый металл", 5) == 70);
}

TEST_CASE("Бои из документа: новая игра, каменный кинжал")
{
    struct Row { const char* name; Fighter enemy; double loss; };
    const Row rows[] = {
        {"учебный волк", Enemy(41, 4.067f, {6.14f, 7.14f}, Piercing, 0, 3, 3, 1.9f), 21},
        {"учебный кабан", Enemy(64, 4.933f, {6.84f, 8.36f}, Piercing, 0, 2, 2, 3), 34},
        {"гоблин", Enemy(27, 4.133f, {6.83f, 7.54f}, Piercing, 15, 17, 18, 0), 15},
        {"гоблин-часовой", Enemy(35, 4.133f, {9.33f, 10.3f}, Piercing, 15, 28, 29, 0), 30},
    };
    for (const Row& row : rows) {
        CAPTURE(row.name);
        const FightResult result = Fight(Novice(), row.enemy, 1);
        CHECK(result.wins > 98);
        CHECK(std::fabs(result.loss - row.loss) < 5);
    }
}

TEST_CASE("Лягушки Развалин не забивают голого новичка")
{
    Fighter naked = Novice();
    for (auto& part : naked.target.armor) for (float& armor : part) armor = 0;
    const FightResult common = Fight(naked, Enemy(31, 4.6f, {8.41f, 8.41f}, 4, 0, 10, 10, 0), 1);
    CHECK(common.wins > 99);
    CHECK(common.loss < 25);
    const FightResult strong = Fight(naked, Enemy(42, 4.6f, {12.1f, 12.1f}, 4, 0, 21, 21, 0), 1);
    CHECK(strong.wins > 90);
}

TEST_CASE("Конец первого акта: один орк по силам, два почти смерть")
{
    // Воин: топор из обсидиана, щит, шкура чёрного волка, навык 48.
    Fighter warrior;
    warrior.hp = 73.4f;
    warrior.period = 3.867f;
    const float surplus = 48.f - RecommendedMastery("malachite", 3.47f);
    warrior.strike.accuracy = HeroAccuracy(s, surplus);
    warrior.strike.damage = DamageRange(s, {34.4f, 40.f}, Strength(s, 28, true) * 1.25f, surplus, false);
    warrior.strike.critChance = CritChance(s, Slashing);
    SetType(warrior.strike, Slashing);
    warrior.target.dodge = HeroDodge(s, 27, ArmorDodge(s, Worn{}), .45f, 1, 0);
    warrior.target.parry = Parry(s, 1.5f, surplus);
    warrior.target.blockChance = 38;
    warrior.target.block = 13.4f;
    const float armor[] = {1.6f, 3.2f, 3.1f, 3.1f, 2.8f, 2.8f};
    for (int part = 0; part < PartCount; ++part) for (int i = 0; i < PhysicalCount; ++i) warrior.target.armor[part][i] = armor[part];

    // Орк из Тоннеля, два каменных молота: пара бьёт на 30% чаще одного.
    const Fighter orc = Enemy(97, PairPoints(s, 60, 60) / 9.9f, {26.3f, 26.9f}, Crushing, CritChance(s, Crushing), 28, 33, 9.5f);
    const FightResult one = Fight(warrior, orc, 1), two = Fight(warrior, orc, 2);
    MESSAGE("один орк: " << one.wins << "%, -" << one.loss << "; два: " << two.wins << "%");
    CHECK(one.wins > 85);
    CHECK(two.wins < 45);
}

TEST_CASE("Подпись опасности: чем дороже победа, тем страшнее слово")
{
    CHECK(ThreatOf(0) == Threat::Weak);
    CHECK(ThreatOf(.16f) == Threat::Weak);      // учебный волк
    CHECK(ThreatOf(.35f) == Threat::Fair);      // змея
    CHECK(ThreatOf(.6f) == Threat::Dangerous);
    CHECK(ThreatOf(.9f) == Threat::Grave);
    CHECK(ThreatOf(1) == Threat::Deadly);
    CHECK(ThreatOf(1000) == Threat::Deadly);
    CHECK(CombatReport::ThreatText(Threat::Fair, .346f) == u8"посильный, -35% HP");
    CHECK(CombatReport::ThreatText(Threat::Weak, .001f) == u8"слабый, -1% HP");
    CHECK(CombatReport::ThreatText(Threat::Grave, .999f) == u8"грозный, -99% HP");
    CHECK(CombatReport::ThreatText(Threat::Deadly, 3) == u8"смертельный");
    CHECK(CombatReport::ThreatText(Threat::Dangerous, .6f, true) == u8"опасный маг, ~60% HP");
    CHECK(CombatReport::ThreatText(Threat::Deadly, 3, true) == u8"смертельный маг");
}

TEST_CASE("Подпись опасности: бой с колдуном идёт по мане и времени чтения")
{
    const Taste taste{1, 2, 3, 2}; // веса мода 0.12
    Act claw;
    claw.damage = 3; claw.seen = 5; claw.time = 30;
    Act ray;
    ray.damage = 20; ray.seen = 20; ray.time = 60; ray.mana = 10; ray.spell = true;

    SUBCASE("Без заклинаний это обычный урон в секунду")
    {
        CHECK(FightDamage({claw}, taste, 300, 0, 0, 60) == Approx(30));
        CHECK(FightDamage({claw}, taste, 45, 0, 0, 60) == Approx(4.5));
        CHECK(FightDamage({claw}, taste, 60000, 0, 0, 60) == Approx(6000)); // дольше предела шагов
    }
    SUBCASE("Маны много: колдует весь бой")
    {
        CHECK(FightDamage({ray, claw}, taste, 300, 1000, 0, 60) == Approx(100));
    }
    SUBCASE("Маны на два луча: потом бьёт когтями")
    {
        CHECK(FightDamage({ray, claw}, taste, 300, 25, 0, 60) == Approx(2 * 20 + 180 / 30 * 3));
    }
    SUBCASE("Мана возвращается: лучей больше, но не сверх запаса")
    {
        const float some = FightDamage({ray, claw}, taste, 600, 20, .05f, 60);
        CHECK(some > FightDamage({ray, claw}, taste, 600, 20, 0, 60));
        CHECK(some < FightDamage({ray, claw}, taste, 600, 1000, 0, 60));
    }
    SUBCASE("Оружия нет: ждёт ману, без неё не вредит")
    {
        CHECK(FightDamage({ray}, taste, 300, 10, 0, 60) == Approx(20));
        CHECK(FightDamage({ray}, taste, 320, 10, .1f, 60) == Approx(20 * (1 + 1 + 1 + 20 / 60.f)));
        ray.mana = 50;
        CHECK(FightDamage({ray}, taste, 300, 10, .1f, 60) == Approx(0));
    }
    SUBCASE("Слабое заклинание сильному удару не мешает")
    {
        ray.damage = ray.seen = 2;
        claw.damage = claw.seen = 20;
        CHECK(FightDamage({ray, claw}, taste, 300, 1000, 0, 60) == Approx(200));
    }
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
    }
    CHECK(current.enabled);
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
