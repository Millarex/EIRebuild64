#pragma once
#include "CombatReport.h"
#include "../Rpg/RPGSystem.h"
#include <vector>

// Observes blows while the server computes them and hands the finished reports to the
// captions, the "crossed swords" tab and the diagnostic journal. Observation only: it never
// draws random numbers, calls Lua or writes to a unit, so a fight goes the same with or without it.
class CUnit;
class CUnitServer;
class CItemWeapon;
class CMapObject;
class CSpell;
namespace CombatFeed {

// The blow being processed right now, or null (previews and other callers of the same formulas).
CombatReport::Strike* Active() noexcept;

// Called by GetToHit and DetermineHit with the numbers they have just used.
void NoteBase(int attack, float spread, float jitter, float distance, float weight, float damageMin, float damageMax) noexcept;
class RollScope {
    CombatReport::Roll roll;
    int attacker, victim;
public:
    RollScope(const CUnit* attacker, const CUnit* victim) noexcept;
    // Location changes the score between the two calls, bonus is added after them.
    void Place(float before, float after) noexcept { roll.place = after - before; }
    // The new combat (NewCombat.h): one roll from 0 to 100 against the chance.
    void Modern(float accuracy, float bonus, float place, float dodge, float chance, float rolled) noexcept;
    void Finish(bool magic, float bonus, float score, int defense, float avoidance, bool avoidable, bool avoided) noexcept;
};

// One ProcessAttackPortion of a unit. Publishes the report when finished, unless cancelled.
class StrikeScope {
    CombatReport::Strike strike;
    CombatReport::Strike* previous;
    CUnit* victim;
    int states[RPG_NUM_HIT_LOCATIONS];
    bool observed, done = false;
public:
    StrikeScope(CUnit* victim, CUnit* attacker, const SRPGAttackPortion& portion, bool skill) noexcept;
    ~StrikeScope();
    StrikeScope(const StrikeScope&) = delete;
    StrikeScope& operator=(const StrikeScope&) = delete;
    void Weapon(const CItemWeapon* weapon, bool left) noexcept;
    void TakeRoll() noexcept; // after DetermineHit had its chance to run
    void Defense(float block, float parryChance, float multiplier, bool parry, int critical) noexcept;
    // Health already changed and death is decided. reached: the roll succeeded; damaged: something got through.
    void Finish(bool reached, bool damaged) noexcept;
    void Cancel() noexcept { observed = false; }
};

// Scripted damage that skips the attack formula.
void ReportDirect(CUnit* victim, float before, float after, float maximum, CUnit* attacker = nullptr, const char* talent = "") noexcept;

// The spell being delivered now belongs to a weapon.
class EnchantScope {
    bool previous;
public:
    explicit EnchantScope(bool enchant) noexcept;
    ~EnchantScope();
    EnchantScope(const EnchantScope&) = delete;
    EnchantScope& operator=(const EnchantScope&) = delete;
};
// A spell that did no damage: a line of the tab, nothing over the head. note is UTF-8.
void ReportEffect(CUnit* victim, CUnit* caster, const std::string& note, bool friendly) noexcept;

// Свой боец читает заклинание. Только для файла диагностики, во вкладке боя этого нет.
struct Reading {
    std::string code; // CP1251 из данных игры
    int target = -1;
    bool Active() const noexcept { return !code.empty(); }
};
void ReadingStarted(CUnit* caster, CMapObject* target, CSpell* spell, int ticks, Reading& reading) noexcept;
void ReadingFinished(CUnit* caster, Reading& reading, bool cast) noexcept;

// Раз в шаг сервера для каждого бойца: смену оружия и брони видно, чем бы она ни была вызвана:
// клавишей, лагерем или поломкой. Помнит прошлую одежду и между картами. Во вкладку боя идёт только оружие.
void WatchOutfit(CUnit* unit) noexcept;
void ForgetOutfits() noexcept; // загружено сохранение или начата новая игра

// Reports not taken yet. Each consumer has its own queue, both are bounded.
std::vector<CombatReport::Strike> TakeForCaptions();
std::vector<CombatReport::Strike> TakeForLog();
void Clear() noexcept; // another world is about to start

} // namespace CombatFeed
