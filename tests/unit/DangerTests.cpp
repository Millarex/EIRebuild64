#include "doctest/doctest.h"
#include "Game/Combat/Danger.h"
#include "Game/Combat/CombatReport.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace NewCombat;
using doctest::Approx;

namespace {

const Settings s;

struct Enemy {
    const char* game; const char* name;
    int visit;                    // заход в локацию по порядку прохождения
    float health, period, low, high, attack, defense, armor, crit, critPower;
    int type;
    float run;                    // метров за тик
    float fear;                   // ниже скольких процентов здоровья бежит
};
const Enemy kEnemies[] = {
#define ENEMY(...) {__VA_ARGS__},
#define EQUAL_FIGHT(wins)
#define ARMED(...)
#include "act1_enemies.inc"
#undef ARMED
#undef EQUAL_FIGHT
#undef ENEMY
};
// Чем вооружённый враг держит удар.
struct Guard { const char* game; float parry, blockChance, block; };
const Guard kGuards[] = {
#define ENEMY(...)
#define EQUAL_FIGHT(wins)
#define ARMED(...) {__VA_ARGS__},
#include "act1_enemies.inc"
#undef ARMED
#undef EQUAL_FIGHT
#undef ENEMY
};
// Цель равного боя: доля побед автоатакой.
#define ENEMY(...)
#define EQUAL_FIGHT(wins) const float kEqualFight = (wins) * .01f;
#define ARMED(...)
#include "act1_enemies.inc"
#undef ARMED
#undef EQUAL_FIGHT
#undef ENEMY

// Герой первого акта по заходам: навык из прохождения, вещи и здоровье по средней прокачке. Уворот, урон и броня между точками ровные.
struct Step { float skill, damage, armor; };
float Between(float skill, float Step::*field)
{
    static const Step steps[] = {{5, 11, 1}, {9, 12.5f, 1}, {12, 13, 1.5f}, {18, 17, 2}, {25, 20, 2}, {32, 23, 3}, {40, 27, 4}, {48, 32, 6}};
    const Step* step = steps;
    while (step + 2 < std::end(steps) && skill > step[1].skill) ++step;
    const float share = (skill - step->skill) / (step[1].skill - step->skill);
    return step->*field + (step[1].*field - step->*field) * share;
}
float SkillPrice(int level)
{
    return level <= 5 ? 10.f * level : level <= 10 ? 12.f * level : 12 * level * std::pow(1.68f, (level - 1) / 10.f);
}
Fighter Hero(int visit)
{
    static const int skills[] = {5, 5, 6, 10, 13, 16, 16, 20, 21, 23, 25, 27, 30, 30, 31, 33, 34, 36, 38, 40, 41, 41, 42, 43, 43, 44, 45, 46, 46, 47};
    const int skill = skills[visit - 1];
    float spent = 0;
    for (int level = 6; level <= skill; ++level) spent += SkillPrice(level);
    Fighter hero;
    hero.frame = Frame((30 * std::pow((3800 + spent / .7f) / 500, .2f) - 6) * 1.25f);
    hero.period = skill < 16 ? 50.f : 55.f;
    hero.strike.accuracy = HeroAccuracy(s, -8);
    hero.strike.critChance = s.critStarterDagger;
    hero.strike.levelling = s.levelling;
    const float damage = Between(float(skill), &Step::damage) * 1.25f * 1.08f;
    hero.strike.damage = {damage * .91f, damage * 1.09f};
    hero.target.dodge = 15 + (skill - 5) * .12f;
    for (auto& part : hero.target.armor) for (int type = 0; type < PhysicalCount; ++type) part[type] = Between(float(skill), &Step::armor) * .7f;
    return hero;
}
Fighter Foe(const Enemy& enemy)
{
    Fighter foe;
    foe.frame = Frame(enemy.health);
    foe.period = enemy.period;
    foe.fear = enemy.fear * .01f;
    foe.strike.accuracy = EnemyAccuracy(s, enemy.attack);
    foe.strike.damage = {enemy.low, enemy.high};
    foe.strike.critChance = enemy.crit;
    foe.strike.critPower = enemy.critPower;
    foe.strike.levelling = s.levelling;
    foe.strike.share[0] = 0;
    foe.strike.share[enemy.type] = 1;
    foe.target.dodge = EnemyDodge(s, enemy.defense, 1, 0);
    for (auto& part : foe.target.armor) for (int type = 0; type < PhysicalCount; ++type) part[type] = enemy.armor;
    for (const Guard& guard : kGuards) {
        if (std::string(guard.game) != enemy.game) continue;
        foe.target.parry = guard.parry;
        foe.target.blockChance = guard.blockChance;
        foe.target.block = guard.block;
    }
    return foe;
}

// Сколько здоровья стоит победа. Смерть бой не обрывает, иначе разброс у опасных врагов выглядел бы меньше, чем он есть.
struct Price { float mean = 0, spread = 0, wins = 0; };
Price PriceOf(const Fighter& hero, const Fighter& foe)
{
    const int fights = 6000;
    FixedDice dice;
    double sum = 0, squares = 0;
    int wins = 0;
    for (int fight = 0; fight < fights; ++fight) {
        Wounds other(foe.frame);
        HitDebt heroDebt, foeDebt;
        float heroNext = 0, foeNext = FirstAnswer(foe.period, dice), lost = 0;
        while (!other.Dead() && other.Left() >= foe.fear) {
            if (heroNext <= foeNext) {
                const Outcome blow = Swing(s, hero.strike, foe.target, heroDebt, dice);
                other.Hit(blow.part, blow.damage);
                heroNext += hero.period;
            } else {
                const Outcome blow = Swing(s, foe.strike, hero.target, foeDebt, dice);
                lost += blow.damage * hero.frame.vitality[blow.part] / hero.frame.part[blow.part];
                foeNext += foe.period;
            }
        }
        sum += lost;
        squares += double(lost) * lost;
        wins += lost < 1;
    }
    const double mean = sum / fights;
    return {float(mean), float(std::sqrt((std::max)(0., squares / fights - mean * mean))), float(wins) / fights};
}

Threat WordFor(const Enemy& enemy)
{
    Tricks tricks;
    tricks.surprise = true;
    tricks.heals = 2;
    return Judge(s, Hero(enemy.visit), Foe(enemy), tricks);
}

// Урон врага за бой такой длины, если не промахивается.
float Dealt(const Moves& moves, float duration, float heroHealth)
{
    Chooser choice(moves, heroHealth);
    float dealt = 0;
    for (float now = 0, time = 0; now < duration; now += time)
        if (const Act* act = choice.Next(now, time)) dealt += act->damage * (std::min)(1.f, (duration - now) / time);
    return dealt;
}

} // namespace

TEST_SUITE_BEGIN("Опасность и случайность");

TEST_CASE("Выравнивание не меняет среднюю меткость, но режет длинные серии")
{
    for (const float chance : {20.f, 50.f, 67.f, 80.f}) {
        CAPTURE(chance);
        FixedDice dice;
        HitDebt debt;
        const int blows = 200000;
        int hits = 0, row = 0, longest = 0;
        for (int i = 0; i < blows; ++i) {
            const bool hit = dice() < Levelled(s, chance, 50, debt.value);
            debt.Settle(0, chance, hit);
            hits += hit;
            row = hit ? 0 : row + 1;
            longest = (std::max)(longest, row);
        }
        CHECK(std::fabs(100.f * hits / blows - chance) < 1);
        if (chance >= 50) CHECK(longest <= 6); // без выравнивания бывает и пятнадцать
    }
}

TEST_CASE("Долг: промах поднимает следующий шанс, попадание опускает, пауза обнуляет")
{
    HitDebt debt;
    debt.Settle(1000, 60, false);
    CHECK(Levelled(s, 60, 50, debt.Now(1010)) == Approx(90));
    CHECK(Levelled(s, 60, 0, debt.Now(1010)) == Approx(60)); // ползунок на нуле
    debt.Settle(1010, 60, true);
    CHECK(debt.Now(1010) == Approx(20));
    CHECK(debt.Now(1010 + HitDebt::kPause) == Approx(20));
    CHECK(debt.Now(1011 + HitDebt::kPause) == 0);
    for (int i = 0; i < 50; ++i) debt.Settle(1020, 95, false);
    CHECK(debt.value == Approx(100));
    CHECK(Levelled(s, 60, 100, debt.value) == Approx(s.maxHit));
}

TEST_CASE("Прогноз показывает шанс именно следующего удара")
{
    Strike strike;
    strike.accuracy = 75;
    strike.levelling = 50;
    strike.debt = 40;
    Target target;
    target.dodge = 15;
    CHECK(Predict(s, strike, target).hit == Approx(80));
    FixedDice dice;
    int hits = 0;
    for (int i = 0; i < 50000; ++i) hits += !Resolve(s, strike, target, dice).glanced;
    CHECK(hits / 500.f == Approx(80).epsilon(.01));
    strike.backstab = true;
    CHECK(Predict(s, strike, target).hit == Approx(100));
}

// Рамка 25–35% это пожелание пользователя 27.12.2026: меньше скучно, больше непредсказуемо.
TEST_CASE("Случайность боя первого акта от 25 до 35 процентов")
{
    double total = 0;
    int counted = 0;
    for (const Enemy& enemy : kEnemies) {
        const Price price = PriceOf(Hero(enemy.visit), Foe(enemy));
        if (price.wins < .5f) continue; // бой, который почти всегда проигран, рамок не требует
        const float share = std::round(100 * price.spread / price.mean) / 100; // рамка в целых процентах
        INFO(std::string(enemy.name) << ", заход " << enemy.visit << ": потеря " << 100 * price.mean << "%, разброс " << 100 * price.spread << ", доля " << 100 * share
            << "%, побед " << 100 * price.wins);
        MESSAGE(std::string(enemy.name) << ", заход " << enemy.visit << ": потеря " << int(100 * price.mean + .5f) << "%, доля случайности " << int(100 * share + .5f)
            << "%, побед " << int(100 * Fight(s, Hero(enemy.visit), Foe(enemy), {}, 20000).wins + .5f) << "%"); // победы как в слове «Опасность»
        // Дешёвому бою хватает малого разброса в здоровье, дорогому мало доли: у каждого врага своя вторая граница.
        CHECK((share <= .35f || price.spread <= .13f));
        CHECK((share >= .25f || price.spread >= .10f));
        total += share;
        ++counted;
    }
    REQUIRE(counted > 20);
    MESSAGE("В среднем " << 100 * total / counted << "% по " << counted << " врагам");
    CHECK(total / counted >= .25);
    CHECK(total / counted <= .35);
}

// Сила равного врага идёт обратным расчётом от цели equalFight в Assets/rules/enemies.json. Тест сам называет нужную поправку урона.
TEST_CASE("Равный враг: дозорный у входа побеждает автоатаку так часто, как задано целью")
{
    const Enemy* sentry = std::find_if(std::begin(kEnemies), std::end(kEnemies), [](const Enemy& enemy) { return std::string(enemy.game) == "GoblinSentryF1"; });
    REQUIRE(sentry != std::end(kEnemies));
    const Fighter hero = Hero(sentry->visit);
    const auto wins = [&](float share) {
        Fighter foe = Foe(*sentry);
        foe.strike.damage.low *= share;
        foe.strike.damage.high *= share;
        return Fight(s, hero, foe, {}, 4000).wins;
    };
    float weak = .3f, strong = 3; // во сколько раз сменить урон, чтобы выйти на цель
    for (int i = 0; i < 12; ++i) {
        const float middle = (weak + strong) / 2;
        (wins(middle) > kEqualFight ? weak : strong) = middle;
    }
    const float now = wins(1);
    INFO("побед " << 100 * now << "%, цель " << 100 * kEqualFight << "%. Умножьте ownDamage в Assets и урон в act1_enemies.inc на " << weak);
    CHECK(std::fabs(now - kEqualFight) < .03f);
    CHECK(wins(1.3f) < now); // враг сильнее, побед меньше
}

TEST_CASE("Враг, который боится смерти, проигрывает раньше последнего удара")
{
    const Enemy* sentry = std::find_if(std::begin(kEnemies), std::end(kEnemies), [](const Enemy& enemy) { return std::string(enemy.game) == "GoblinSentryF1"; });
    Fighter foe = Foe(*sentry);
    CHECK(foe.fear == Approx(.15f)); // DeathFearConfig.enterHpPercent в main.lua
    const Odds afraid = Fight(s, Hero(sentry->visit), foe, {}, 4000);
    foe.fear = 0;
    const Odds stubborn = Fight(s, Hero(sentry->visit), foe, {}, 4000);
    CHECK(afraid.wins > stubborn.wins + .05f);
    CHECK(afraid.loss < stubborn.loss);
}

// Скользящий удар проходит и при промахе, поэтому штраф головы проверяется ценой боя: прицел не должен быть заметно выгоднее автоатаки.
TEST_CASE("Прицел в голову дозорного не выгоднее автоатаки")
{
    const Enemy* sentry = std::find_if(std::begin(kEnemies), std::end(kEnemies), [](const Enemy& enemy) { return std::string(enemy.game) == "GoblinSentryF1"; });
    REQUIRE(sentry != std::end(kEnemies));
    Fighter hero = Hero(sentry->visit);
    const float random = Fight(s, hero, Foe(*sentry), {}, 20000).wins;
    hero.strike.aimed = true;
    hero.strike.part = Head;
    const float head = Fight(s, hero, Foe(*sentry), {}, 20000).wins;
    MESSAGE("Побед автоатакой " << 100 * random << "%, в голову " << 100 * head << "%");
    CHECK(std::fabs(head - random) < .04f);
}

TEST_CASE("Слово «Опасность» по шансу победы")
{
    CHECK(ThreatOf({1, .1f}, {1, .1f}) == Threat::Weak);
    CHECK(ThreatOf({.97f, .4f}, {.97f, .4f}) == Threat::Fair);
    CHECK(ThreatOf({1, .6f}, {1, .6f}) == Threat::Dangerous);
    CHECK(ThreatOf({.7f, .4f}, {.7f, .4f}) == Threat::Dangerous);
    CHECK(ThreatOf({.3f, .9f}, {.3f, .9f}) == Threat::Grave);
    CHECK(ThreatOf({0, 1}, {.2f, .9f}) == Threat::Grave);
    CHECK(ThreatOf({0, 1}, {.04f, 1}) == Threat::Deadly);
    CHECK(CombatReport::ThreatText(Threat::Weak) == u8"Опасность: низкая");
    CHECK(CombatReport::ThreatText(Threat::Deadly) == u8"Опасность: смертельная");
    CHECK(CombatReport::ThreatText(Threat::Dangerous, true) == u8"Опасность: высокая, колдует");
}

TEST_CASE("Слово «Опасность» у знакомых врагов первого акта")
{
    std::map<std::string, Threat> words;
    for (const Enemy& enemy : kEnemies) {
        const Threat word = WordFor(enemy);
        words[enemy.game + std::string(" ") + std::to_string(enemy.visit)] = word;
        MESSAGE(std::string(enemy.name) << ", заход " << enemy.visit << ": " << CombatReport::ThreatText(word));
    }
    CHECK(words["WolfGreyF1 2"] == Threat::Fair);          // волк у входа в Развалины
    CHECK(words["GoblinSentryF1 2"] == Threat::Dangerous); // дозорный, равный враг
    CHECK(words["WolfTutorWhite 3"] == Threat::Dangerous); // Белый волк
    CHECK(words["SnakeF10 2"] == Threat::Grave);
    CHECK(words["OgreGipatF5 2"] == Threat::Deadly);
    for (const char* cyclops : {"CyclopsA16 1", "CyclopsA16 18", "CyclopsA16 30"}) CHECK(words[cyclops] == Threat::Deadly); // «вернуться позже»
}

TEST_CASE("Один и тот же бой даёт одно и то же слово, а бой без урона не виснет")
{
    const Fighter hero = Hero(2);
    Fighter foe = Foe(kEnemies[0]);
    const Odds first = Fight(s, hero, foe), again = Fight(s, hero, foe);
    CHECK(first.wins == again.wins);
    CHECK(first.loss == again.loss);
    for (auto& part : foe.target.armor) for (float& armor : part) armor = 100000;
    foe.strike.damage = {0, 0};
    CHECK(Fight(s, hero, foe).wins == 0);
}

TEST_CASE("Колдун выбирает действие по мане и времени чтения")
{
    Act claw;
    claw.damage = 3; claw.seen = 5; claw.time = 30;
    Act ray;
    ray.damage = 20; ray.seen = 20; ray.time = 60; ray.mana = 10; ray.spell = true;
    Moves moves;
    moves.taste = {1, 2, 3, 2}; // веса мода 0.12
    const auto dealt = [&](std::vector<Act> acts, float duration, float mana, float perTick) {
        moves.acts = std::move(acts); moves.mana = mana; moves.manaPerTick = perTick;
        return Dealt(moves, duration, 60);
    };

    SUBCASE("Без заклинаний это обычный урон в секунду")
    {
        CHECK(dealt({claw}, 300, 0, 0) == Approx(30));
        CHECK(dealt({claw}, 45, 0, 0) == Approx(4.5));
    }
    SUBCASE("Маны много: колдует весь бой")
    {
        CHECK(dealt({ray, claw}, 300, 1000, 0) == Approx(100));
    }
    SUBCASE("Маны на два луча: потом бьёт когтями")
    {
        CHECK(dealt({ray, claw}, 300, 25, 0) == Approx(2 * 20 + 180 / 30 * 3));
    }
    SUBCASE("Мана возвращается: лучей больше, но не сверх запаса")
    {
        const float some = dealt({ray, claw}, 600, 20, .05f);
        CHECK(some > dealt({ray, claw}, 600, 20, 0));
        CHECK(some < dealt({ray, claw}, 600, 1000, 0));
    }
    SUBCASE("Оружия нет: ждёт ману, без неё не вредит")
    {
        CHECK(dealt({ray}, 300, 10, 0) == Approx(20));
        CHECK(dealt({ray}, 320, 10, .1f) == Approx(20 * (1 + 1 + 1 + 20 / 60.f)));
        ray.mana = 50;
        CHECK(dealt({ray}, 300, 10, .1f) == Approx(0));
    }
    SUBCASE("Слабое заклинание сильному удару не мешает")
    {
        ray.damage = ray.seen = 2;
        claw.damage = claw.seen = 20;
        CHECK(dealt({ray, claw}, 300, 1000, 0) == Approx(200));
    }
    SUBCASE("В бою магия снимает здоровье мимо уворота")
    {
        const Fighter hero = Hero(1);
        Fighter foe = Foe(kEnemies[0]);
        foe.strike.damage = {0, 0};
        const Odds quiet = Fight(s, hero, foe);
        ray.damage = 5;
        foe.moves.acts = {ray};
        foe.moves.mana = 1000;
        const Odds casts = Fight(s, hero, foe);
        CHECK(quiet.loss == Approx(0));
        CHECK(casts.loss > .1f);
    }
}

TEST_SUITE_END();
