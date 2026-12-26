#pragma once
// Связь расчёта нового боя с игрой: собирает удар и цель из юнитов сервера.
#include "NewCombat.h"
#include "NewCombatSettings.h"

class CUnit;
class CUnitServer;
class CItemWeapon;
struct SRPGUnitStats;
struct SIDBMaterial;

namespace NewCombat {

inline bool Enabled() { return State().enabled.load(std::memory_order_relaxed); }

// Всё, что нужно удару и его прогнозу. hand: левая рука пары.
// rested: без ран, оглушения и заклинаний, только то, чем юнит владеет постоянно.
Strike StrikeOf(const Settings& s, CUnitServer& attacker, bool leftHand, bool rested = false);
Target TargetOf(const Settings& s, CUnitServer& victim, bool rested = false);
bool Predict(const Settings& s, CUnitServer& attacker, CUnitServer& victim, bool aimed, int part, Forecast& result);

// Подробности героя для окна характеристик. Считаются теми же функциями, что и удар.
struct WeaponSheet {
    bool known = false;
    int skill = 0, recommended = 0;
    float accuracy = 0, parry = 0;
    Damage damage;
    int type = Crushing;
    float critChance = 0, critPower = 0; // прибавка крита к урону
};
struct HeroStats { float strength = 25, dexterity = 25; int melee = 0, archery = 0; };
HeroStats StatsOf(const SRPGUnitStats& stats);
WeaponSheet SheetOf(const Settings& s, const HeroStats& hero, CItemWeapon* weapon, CItemWeapon* other);
// Посохи пока считает мод (пачка 10), их урон для показа тоже берётся у него.
bool OldDamage(CItemWeapon* weapon);
Worn WornOf(CUnit& unit);

// Насколько опасен враг: доля полного здоровья героя, которую в среднем отнимет бой один на один.
// Оба считаются здоровыми и без заклинаний: меняют ответ только оружие, броня, груз и навыки. Слово для неё даёт ThreatOf.
// casts: у врага есть хоть одно заклинание, любое. Урон боевых посчитан с маной и временем чтения, ослабление и оглушение нет.
struct Duel { float lostShare = 0; bool casts = false; };
bool Consider(const Settings& s, CUnitServer& hero, CUnitServer& enemy, Duel& duel);

// Рекомендованное мастерство оружия этого вида из этого материала. -1: оружие из него не считается.
int RecommendedFor(const Settings& s, const SIDBMaterial& material, int weaponType);

// Наибольшее действие заклинания на юните.
float Effect(const CUnit& unit, int spell);

} // namespace NewCombat
