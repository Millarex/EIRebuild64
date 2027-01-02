#pragma once
// Связь расчёта нового боя с игрой: собирает удар и цель из юнитов сервера.
#include "NewCombat.h"
#include "Danger.h"
#include "NewCombatSettings.h"

class CUnit;
class CUnitServer;
class CItemWeapon;
struct SRPGUnitStats;
struct SRPGCommonStats;
struct SRPGUserUnitStats;
struct SIDBMaterial;
struct SIDBItemGeneralShape;

namespace NewCombat {

inline bool Enabled() { return State().enabled.load(std::memory_order_relaxed); }

// Всё, что нужно удару и его прогнозу. hand: левая рука пары.
// rested: без ран, оглушения и заклинаний, только то, чем юнит владеет постоянно.
Strike StrikeOf(const Settings& s, CUnitServer& attacker, bool leftHand, bool rested = false);
Target TargetOf(const Settings& s, CUnitServer& victim, bool rested = false);
void ArmorOf(Target& target, CUnit& unit, const SRPGCommonStats& common, bool rested);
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
struct HeroStats {
    float strength = 25, dexterity = 25, intelligence = 25;
    int melee = 0, archery = 0, magicCombat = 0;
    bool ambidexter = false, secondSkin = false; // умения, Rpg/Talents.h
};
HeroStats StatsOf(const SRPGUnitStats& stats);
WeaponSheet SheetOf(const Settings& s, const HeroStats& hero, CItemWeapon* weapon, CItemWeapon* other);
// Посохи пока считает мод (пачка 10), их урон для показа тоже берётся у него.
bool Staff(CItemWeapon* weapon);
Worn WornOf(CUnit& unit);
bool TwoHandedMelee(CItemWeapon* weapon);
bool Shoots(CItemWeapon* weapon);              // лук, арбалет, посох
// Щит в левой руке: мешает уворачиваться, шумит и блокирует. За спиной только весит.
CItemWeapon* ShieldInHand(const CUnit& unit);
// Уворот от надетого: доспех и щит в руке.
float GearDodge(const Settings& s, const HeroStats& hero, CUnit& unit, CItemWeapon* shield);

// Насколько опасен враг в бою один на один, слово даёт Judge из Danger.h.
// Оба считаются здоровыми и без заклинаний: меняют ответ только оружие, броня, груз и навыки.
// casts: у врага есть хоть одно заклинание, любое. Боевые посчитаны с маной и временем чтения, ослабление и оглушение нет.
struct Duel { Threat threat = Threat::Weak; bool casts = false; };
bool Consider(const Settings& s, CUnitServer& hero, CUnitServer& enemy, Duel& duel);

// Рекомендованное мастерство: материал плюс форма оружия. Для материала отдельно, пока формы нет.
int MaterialMastery(const SIDBMaterial& material);
int RecommendedFor(const Settings& s, const SIDBMaterial& material, const SIDBItemGeneralShape& shape);

// Наибольшее действие заклинания на юните.
float Effect(const CUnit& unit, int spell);

} // namespace NewCombat

// Постоянные действия умений (Rpg/Talents.h), которым нужны вещи игры.
namespace Talents {
float ArmorWeight(const SRPGUserUnitStats& stats); // «Вторая кожа»: доля веса доспеха
float ArmorWeight(const SRPGUnitStats& stats);
float StaffSpeed(const SRPGUnitStats& stats, CItemWeapon* weapon); // «Беглое плетение»
} // namespace Talents
