#pragma once
// Слово «Опасность»: разыгрывает бой один на один по правилам NewCombat.h и смотрит, как часто герой побеждает.
// Без движка, тесты: tests/unit/DangerTests.cpp. Описание: docs/specs/022-new-combat.md.
#include "NewCombat.h"
#include <cstdint>
#include <limits>
#include <vector>

namespace NewCombat {

// ---------------------------------------------------------------- действия врага

// Одно действие врага: удар оружием или заклинание. Время в тиках игры, их 15 в секунду.
struct Act {
    float damage = 0;      // сколько в среднем снимет у героя, нужно только заклинанию
    float seen = 0;        // урон, по которому выбирает ИИ: без промахов
    float time = 1, mana = 0;
    bool spell = false;
};
// Веса, по которым ИИ врага выбирает действие (CAISpellCaster::CalcAttackCost, в моде раздел gameplay SPELLADDON.INI).
struct Taste { float weapon = 1, spell = 1.3f, magic = 3, kick = 2; };

inline float Appeal(const Taste& taste, const Act& act, float health)
{
    const int seen = int(act.seen);
    return seen * (act.spell ? taste.spell : taste.weapon) + (act.spell ? taste.magic : 0)
        - (seen > 0 ? int(health) / seen : 20) * taste.kick;
}

// Чем враг дерётся. Без маны бьёт оружием или ждёт.
struct Moves {
    std::vector<Act> acts;
    Taste taste;
    float mana = 0, manaPerTick = 0;
};

// Враг начинает с полной маной, берёт самое выгодное действие из доступных и неохотно повторяет одно заклинание подряд
// в первые 91 тик (ModTactical::Score).
class Chooser {
    const Moves& moves;
    float health, mana, strongest = 8, startedAt = 0;
    const Act* last = nullptr;
public:
    // health: здоровье героя, на него смотрит ИИ.
    Chooser(const Moves& source, float heroHealth) : moves(source), health(heroHealth), mana(source.mana)
    {
        for (const Act& act : moves.acts) strongest = (std::max)(strongest, act.seen);
    }
    // Действие, которое враг начинает в тик now, или пусто: ждёт ману. time: когда он освободится, бесконечность: никогда.
    const Act* Next(float now, float& time)
    {
        const Act* best = nullptr;
        float bestAppeal = 0, wait = std::numeric_limits<float>::infinity();
        for (const Act& act : moves.acts) {
            if (act.mana > mana + .0001f) {
                if (moves.manaPerTick > 0 && act.mana <= moves.mana) wait = (std::min)(wait, (act.mana - mana) / moves.manaPerTick);
                continue;
            }
            float appeal = Appeal(moves.taste, act, health);
            if (&act == last && now - startedAt < 91) appeal -= strongest * .45f * (1 - (now - startedAt) / 91);
            if (!best || appeal > bestAppeal) { best = &act; bestAppeal = appeal; }
        }
        time = (std::max)(1.f, best ? best->time : wait);
        if (best) {
            mana -= best->mana;
            if (best->spell) { last = best; startedAt = now; }
        }
        if (std::isfinite(time)) mana = (std::min)(moves.mana, mana + moves.manaPerTick * time);
        return best;
    }
};

// ---------------------------------------------------------------- бой

// Здоровье по частям тела, как в SRPGUnitStats: у части свой запас и доля в общем здоровье.
struct Frame {
    float health = 1;
    float part[PartCount] = {.769f, 1, .7f, .7f, .85f, .85f};
    float vitality[PartCount] = {1.01f, 1.01f, .7f, .7f, .85f, .85f};
    Frame() = default;
    explicit Frame(float value) : health(value) { for (float& each : part) each *= value; }
};

class Wounds {
    const Frame* frame;
    float left[PartCount], magic = 0;
public:
    explicit Wounds(const Frame& whole) : frame(&whole) { std::copy(std::begin(whole.part), std::end(whole.part), left); }
    void Hit(int part, float damage) { left[left[part] > 0 ? part : int(Body)] -= damage; }
    void Burn(float damage) { magic += damage; } // магия бьёт по всему телу
    // Доля оставшегося здоровья.
    float Left() const
    {
        float result = 1 - magic / frame->health;
        for (int i = 0; i < PartCount; ++i)
            if (frame->part[i] > 0) result -= (1 - (std::max)(0.f, left[i]) / frame->part[i]) * frame->vitality[i];
        return result;
    }
    bool Dead() const { return Left() * frame->health < .5f; }
};

struct Fighter {
    Strike strike;
    Target target;
    Frame frame;
    float period = 1; // тиков на удар
    Moves moves;      // только у врага, который умеет не одно оружие
    float fear = 0;   // ниже этой доли здоровья враг в страхе бежит и больше не бьёт: бой выигран
};

// Хитрости: внезапная первая атака, выстрелы, пока враг бежит (тиков), полные лечения.
struct Tricks { bool surprise = false; float freeTime = 0; int heals = 0; };

// wins: доля побед. loss: средняя потеря здоровья героя, смерть это потеря всего.
struct Odds { float wins = 0, loss = 0; };

// Один и тот же бой даёт один и тот же ответ: числа берутся из своего ряда, слово на экране не дрожит.
struct FixedDice {
    std::uint32_t state = 2463534242u;
    float operator()()
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return float(state >> 8) * (100.f / 16777216.f);
    }
};

// Удар с выравниванием. debt: долг бьющего, внутри одного боя пауз нет.
template<class Roll> Outcome Swing(const Settings& s, Strike strike, const Target& target, HitDebt& debt, Roll&& roll)
{
    strike.debt = debt.value;
    const Outcome blow = Resolve(s, strike, target, roll);
    if (!strike.backstab)
        debt.Settle(0, HitChance(s, strike.accuracy + strike.accuracyBonus, target.dodge, blow.part, strike.aimed, false), !blow.glanced);
    return blow;
}

// Когда враг ударит впервые, если герой бьёт в тик 0. Кто опередит, до боя неизвестно: в журналах 27.12.2026 враг опережал героя
// примерно в 3 рукопашных из 10. Поэтому его первый удар приходит от одной пятой его цикла раньше героя до половины цикла позже.
template<class Roll> float FirstAnswer(float period, Roll&& roll) { return (-.2f + .7f * roll() * .01f) * period; }

inline Odds Fight(const Settings& s, const Fighter& hero, const Fighter& enemy, const Tricks& tricks = {}, int fights = 400)
{
    // Бой, который тянется дольше, выигранным не считаем. budget бережёт кадр от сотен таких боёв.
    constexpr int kLongest = 400, kLeast = 20;
    int budget = 40000, fought = 0, wins = 0;
    float loss = 0;
    FixedDice dice;
    while (fought < fights && (budget > 0 || fought < kLeast)) {
        Wounds own(hero.frame), other(enemy.frame);
        Chooser choice(enemy.moves, hero.frame.health);
        HitDebt heroDebt, enemyDebt;
        float heroNext = 0, enemyNext = tricks.freeTime + FirstAnswer(enemy.period, dice);
        bool surprise = tricks.surprise;
        if (surprise) enemyNext = (std::max)(0.f, enemyNext) + enemy.period * .5f; // внезапный удар всегда первый
        int heals = tricks.heals, blows = 0;
        const auto beaten = [&] { return other.Dead() || other.Left() < enemy.fear; };
        while (!own.Dead() && !beaten() && blows < kLongest) {
            --budget;
            if (heroNext <= enemyNext) {
                if (heals > 0 && own.Left() < .45f) {
                    own = Wounds(hero.frame);
                    --heals;
                    heroNext += hero.period * .6f;
                    continue;
                }
                Strike strike = hero.strike;
                strike.backstab = surprise;
                surprise = false;
                const Outcome blow = Swing(s, strike, enemy.target, heroDebt, dice);
                other.Hit(blow.part, blow.damage);
                heroNext += hero.period;
                ++blows;
                continue;
            }
            float time = enemy.period;
            const Act* act = enemy.moves.acts.empty() ? nullptr : choice.Next(enemyNext, time);
            if (act && act->spell) own.Burn(act->damage);
            else if (act || enemy.moves.acts.empty()) {
                const Outcome blow = Swing(s, enemy.strike, hero.target, enemyDebt, dice);
                own.Hit(blow.part, blow.damage);
            }
            enemyNext += time;
        }
        ++fought;
        if (beaten() && !own.Dead()) { ++wins; loss += Clamp(1 - own.Left(), 0, 1); }
        else loss += 1;
    }
    return {float(wins) / float(fought), loss / float(fought)};
}

// ---------------------------------------------------------------- слово

enum class Threat { Weak, Fair, Dangerous, Grave, Deadly };

// Слова описал пользователь 27.12.2026: низкая это пара царапин, средняя равный бой с лечением после, высокая «еле выжил,
// иногда умер», очень высокая почти всегда смерть, смертельная не берётся и хитростью. Границы подобраны под эти описания.
inline Threat ThreatOf(const Odds& open, const Odds& tricked)
{
    if (tricked.wins < .05f) return Threat::Deadly;
    if (open.wins < .5f) return Threat::Grave;
    if (open.wins < .95f || open.loss >= .5f) return Threat::Dangerous;
    return open.loss >= .25f ? Threat::Fair : Threat::Weak;
}

// tricks: лучшее, что герой может с этим оружием. Второй розыгрыш нужен, только если открытый бой почти безнадёжен.
inline Threat Judge(const Settings& s, const Fighter& hero, const Fighter& enemy, const Tricks& tricks)
{
    const Odds open = Fight(s, hero, enemy);
    return ThreatOf(open, open.wins < .05f ? Fight(s, hero, enemy, tricks) : open);
}

} // namespace NewCombat
