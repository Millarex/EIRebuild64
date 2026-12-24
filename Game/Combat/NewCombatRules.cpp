#include "StdAfx.h"
#include "NewCombatRules.h"
#include "NewCombatMastery.h"
#include "ModMonsterProjectiles.h"
#include "../Core/GeneralSettings.h"
#include "../AI/aiSettings.h"
#include "../Items/Item.h"
#include "../Items/ItemDatabase.h"
#include "../Modding/ModPackage.h"
#include "../Modding/ModRuntime.h"
#include "../Rpg/ModStatRules.h"
#include "../Units/Unit.h"
#include "../Units/UnitDatabase.h"
#include "../Units/UnitServer.h"
#include <optional>

namespace NewCombat {
namespace {

bool IsHero(const CUnit& unit)
{
    return IsIDofPersonage(unit.GetID()) && unit.GetTypeID() != MOTID_ANIMAL && unit.GetTypeID() != MOTID_MONSTER;
}

bool IsShield(CItemWeapon* weapon) { return weapon && weapon->GetWeaponType() == RPGWST_HANDS1; }
bool IsStaff(ERPGWeaponTypes type) { return type == RPGWST_HANDS3 || type == RPGWST_HANDS7; }
bool IsShooter(ERPGWeaponTypes type) { return type == RPGWST_BOW || type == RPGWST_CROSSBOW; }
bool IsTwoHanded(ERPGWeaponTypes type)
{
    return type == RPGWST_HANDS2 || type == RPGWST_HANDS4 || type == RPGWST_HANDS5 || type == RPGWST_HANDS6 || type == RPGWST_HANDS7;
}

const char* ShapeName(CItem* item) { return item->GetShapeEntry()->szName; }

const SIDBMaterial* MaterialOf(CItem* item)
{
    const DWORD index = item->GetMaterial();
    return index < DWORD(theItemDatabase.materials.GetNumEntries()) ? theItemDatabase.materials.GetEntry(index) : nullptr;
}

// Число формы, умноженное на число материала, как в таблицах мода WeaponProp и MaterialProp.
float WeaponNumber(CItemWeapon* weapon, int shapeColumn, int materialColumn)
{
    auto* mod = ModRuntime::Current();
    const auto* material = weapon ? MaterialOf(weapon) : nullptr;
    if (!mod || !material) return 0;
    const auto number = [&](const char* table, const char* name, int column) {
        const auto value = mod->Lookup(table, std::string(name), column, 0);
        return value.is_number() ? value.get<float>() : 0.f;
    };
    return number("WeaponProp", ShapeName(weapon), shapeColumn) * number("MaterialProp", material->szName, materialColumn);
}
float ParryNumber(CItemWeapon* weapon) { return weapon && !IsShield(weapon) ? WeaponNumber(weapon, 6, 8) : 0; }

CItemWeapon* OtherWeapon(const CUnit& unit, int& slot)
{
    slot = ModStats::LeftHand(unit);
    return slot >= 0 ? unit.GetQWeapon(slot) : nullptr;
}

int Recommended(const Settings& s, CItemWeapon* weapon, bool pair)
{
    const auto* material = weapon ? MaterialOf(weapon) : nullptr;
    return (material ? RecommendedMastery(material->szName, material->fpDamageModifier) : 0) + (pair ? int(s.pairMastery) : 0) +
        (weapon && IsShooter(weapon->GetWeaponType()) ? int(s.bowMastery) : 0);
}

} // namespace

HeroStats StatsOf(const SRPGUnitStats& stats)
{
    HeroStats result;
    result.strength = stats.psStrength.fpEffectiveValue;
    result.dexterity = stats.psDexterity.fpEffectiveValue;
    // Купленный навык: прибавка от ловкости (GetAutoSkill) в новом бою не считается.
    result.melee = int(stats.GetBaseAutoSkill(RPGASKL_MELEE));
    result.archery = int(stats.GetBaseAutoSkill(RPGASKL_ARCHERY));
    return result;
}
int RecommendedFor(const Settings& s, const SIDBMaterial& material, int weaponType)
{
    const int known = KnownMastery(material.szName);
    return known < 0 ? -1 : known + (weaponType == RPGWST_BOW || weaponType == RPGWST_CROSSBOW ? int(s.bowMastery) : 0);
}
bool OldDamage(CItemWeapon* weapon) { return weapon && IsStaff(weapon->GetWeaponType()); }

namespace {

// Крит даёт оружие: звери и безоружные не критуют. У кинжала избранного шанс свой.
float WeaponCrit(const Settings& s, CItemWeapon* weapon, int type)
{
    return !weapon ? 0 : !std::strcmp(ShapeName(weapon), "cheat dagger") ? s.critStarterDagger : CritChance(s, type);
}

int Skill(const HeroStats& hero, CItemWeapon* weapon)
{
    if (!weapon) return hero.melee;
    const auto type = weapon->GetWeaponType();
    const bool far_ = IsShooter(type) || IsStaff(type);
    return (far_ ? hero.archery : hero.melee) + int(weapon->GetSkillModifier(far_ ? RPGASKL_ARCHERY : RPGASKL_MELEE));
}

// Доля здоровья самой раненой части этого вида, 1 = цела.
float PartHealth(const SRPGUnitStats& stats, ERPGHitLocationTypes type)
{
    float share = 1;
    for (const auto& part : stats.hls)
        if (part.state != RPGALS_NOTUSED && part.hlt == type && part.fpMaxHP > 0) share = (std::min)(share, part.fpHP / part.fpMaxHP);
    return Clamp(share, 0, 1);
}

// Доспех по частям тела, тем же раскладом, что при надевании (SRPGUnitStats::Wear).
void WornArmor(CUnit& unit, float (&armor)[PartCount][DamageTypeCount])
{
    for (int slot = 0; slot < int(RPG_NUM_ARMOR_TYPES); ++slot) {
        const CItemArmor* item = unit.GetQArmor(slot);
        if (!item) continue;
        const auto add = [&](int part, int layer) {
            float values[RPG_NUM_ATTACK_TYPES];
            item->GetAbsorbtions(values, layer);
            for (int type = 0; type < DamageTypeCount; ++type) armor[part][type] += values[type];
        };
        switch (slot) {
        case RPGAST_HELM: add(Head, 0); break;
        case RPGAST_PLATE: case RPGAST_SHIRT: add(Body, 0); add(LeftHand, 1); add(RightHand, 1); break;
        case RPGAST_GLOVES: add(LeftHand, 1); add(RightHand, 1); break;
        case RPGAST_LEGGINGS: case RPGAST_PANTS: case RPGAST_BOOTS: add(LeftLeg, 1); add(RightLeg, 1); break;
        }
    }
}

// Юнит без ран и заклинаний: здоровье частей тела полное, скорость и предел груза без временных прибавок.
SRPGUnitStats Rested(const CUnit& unit, const SRPGUnitStats& stats)
{
    SRPGUnitStats result = stats;
    for (auto& part : result.hls) part.fpHP = part.fpMaxHP;
    result.action.fpEffectiveValue = RestedAction(stats.action.fpEffectiveValue, stats.fpActionDamageModifier,
        Effect(unit, SPELL_ID_SPEED) - Effect(unit, SPELL_ID_SLOW));
    result.fpActionDamageModifier = 1;
    result.fpMaxEncumbrance -= Effect(unit, SPELL_ID_STRENGTHEN) - Effect(unit, SPELL_ID_WEAKEN);
    return result;
}

// Защита, которую мод прибавил к юниту заклинаниями (ApplySpellEffects в main.lua).
float SpellArmor(const CUnit& unit, int type)
{
    switch (type) {
    case RPGAT_IMPALLING: case RPGAT_SLASHING: case RPGAT_CRUSHING: return Effect(unit, SPELL_ID_ENLARGE);
    case RPGAT_TERMICAL: return (std::max)(Effect(unit, SPELL_ID_PROT_FIRE), Effect(unit, SPELL_ID_ANTIMAGIC));
    case RPGAT_CHEMICAL: return (std::max)(Effect(unit, SPELL_ID_PROT_ACID), Effect(unit, SPELL_ID_ANTIMAGIC));
    case RPGAT_ELECTRICAL: return (std::max)(Effect(unit, SPELL_ID_PROT_ELECTRIC), Effect(unit, SPELL_ID_ANTIMAGIC));
    }
    return 0;
}

float RestedHealthOf(CUnitServer& server)
{
    const CUnit& unit = *server.GetUnit();
    return RestedHealth(server.GetMapObjectServer()->GetRPGStats()->ssHP.fpMax,
        Effect(unit, SPELL_ID_STRENGTHEN) - Effect(unit, SPELL_ID_WEAKEN));
}

} // namespace

float Effect(const CUnit& unit, int spell)
{
    float power = 0;
    const auto& effects = unit.GetSpellEffects();
    for (int i = 0; i < effects.GetSize(); ++i)
        if (effects[i].GetEffectType() == spell) power = (std::max)(power, effects[i].GetPower());
    return power;
}

Worn WornOf(CUnit& unit)
{
    Worn worn;
    const auto heavier = [&](ArmorClass& place, int slot) {
        if (CItemArmor* item = unit.GetQArmor(slot))
            place = (std::max)(place, ArmorClassOf(ShapeName(item), item->GetShapeEntry()->fpWeight));
    };
    heavier(worn.head, RPGAST_HELM);
    heavier(worn.body, RPGAST_PLATE); heavier(worn.body, RPGAST_SHIRT);
    heavier(worn.legs, RPGAST_LEGGINGS); heavier(worn.legs, RPGAST_PANTS); heavier(worn.legs, RPGAST_BOOTS);
    return worn;
}

WeaponSheet SheetOf(const Settings& s, const HeroStats& hero, CItemWeapon* weapon, CItemWeapon* other)
{
    WeaponSheet sheet;
    const bool pair = weapon && other && !IsShield(other);
    sheet.known = true;
    sheet.skill = Skill(hero, weapon);
    sheet.recommended = Recommended(s, weapon, pair);
    const float surplus = float(sheet.skill - sheet.recommended);
    sheet.accuracy = HeroAccuracy(s, surplus);
    if (!weapon) return sheet;
    const auto type = weapon->GetWeaponType();
    sheet.type = WeaponType(ShapeName(weapon), CItemWeapon::GetAttackType(weapon->GetSubtypeID()));
    sheet.critChance = WeaponCrit(s, weapon, sheet.type);
    sheet.critPower = (DamageMultiplier(s, sheet.type, true, false) - 1) * 100;
    sheet.damage = DamageRange(s, {weapon->GetDamageMin(), weapon->GetDamageMax()},
        Strength(s, hero.strength, !IsShooter(type)), surplus, type == RPGWST_CROSSBOW);
    sheet.parry = Parry(s, ParryNumber(weapon), surplus);
    if (pair) sheet.parry = ParryBoth(s, sheet.parry, Parry(s, ParryNumber(other), float(Skill(hero, other) - Recommended(s, other, true))));
    return sheet;
}

Strike StrikeOf(const Settings& s, CUnitServer& attacker, bool leftHand, bool rested)
{
    Strike strike;
    CUnit& unit = *attacker.GetUnit();
    std::optional<SRPGUnitStats> calm;
    if (rested) calm = Rested(unit, *attacker.GetRPGStats());
    const SRPGUnitStats& stats = calm ? *calm : *attacker.GetRPGStats();
    auto* mod = ModRuntime::Current();
    const bool hero = IsHero(unit);
    int leftSlot = -1;
    CItemWeapon* right = unit.GetCurrentQWeapon();
    CItemWeapon* left = OtherWeapon(unit, leftSlot);
    const bool pair = right && left && !IsShield(left);
    leftHand = leftHand && pair;
    CItemWeapon* weapon = leftHand ? left : right;
    CItemWeapon* other = leftHand ? right : left;
    const ERPGWeaponTypes type = weapon ? weapon->GetWeaponType() : stats.rpgNAWWeaponType;

    float share[RPG_NUM_ATTACK_TYPES] = {};
    if (weapon) weapon->GetDamageDistribution(share); else memcpy(share, stats.fpNAWAttacks, sizeof(share));
    for (int i = 0; i < DamageTypeCount; ++i) strike.share[i] = 0;
    for (int i = 0; i < DamageTypeCount; ++i) strike.share[weapon ? WeaponType(ShapeName(weapon), i) : i] += share[i];

    if (hero) {
        const HeroStats own = StatsOf(stats);
        WeaponSheet sheet = SheetOf(s, own, weapon, other);
        strike.accuracy = sheet.accuracy;
        // То, что в моде меняет урон кроме силы: сложность, усиление и ослабление, рана корпуса.
        const float common = (1 + theSettings.nDifficultyLevel * .25f)
            * (rested ? 1 : (std::max)(.1f, 1 + (Effect(unit, SPELL_ID_STRENGTHEN) - Effect(unit, SPELL_ID_WEAKEN)) * .003f))
            * (.8f + .2f * PartHealth(stats, RPGHLT_BODY));
        if (!weapon)
            sheet.damage = DamageRange(s, {stats.fpNAWDamageMin, stats.fpNAWDamageMin + stats.fpNAWDamageRnd},
                Strength(s, own.strength, true), 0, true);
        strike.damage = {sheet.damage.low * common, sheet.damage.high * common};
        if (weapon && IsStaff(type) && mod) { // посохи пока по правилам мода, пачка 10
            strike.damage.low = mod->ModifiedDamage(stats, unit, weapon->GetDamageMin(), -1, leftSlot, leftHand, rested);
            strike.damage.high = mod->ModifiedDamage(stats, unit, weapon->GetDamageMax(), -1, leftSlot, leftHand, rested);
        }
    } else {
        SAttackParams params = {};
        if (mod) mod->AttackParams(stats, unit, params, -1, rested);
        // Рана руки в новом бою режет только скорость, возвращаем снятую модом атаку.
        strike.accuracy = EnemyAccuracy(s, params.nAttack + 5 * (1 - PartHealth(stats, RPGHLT_HAND)));
        strike.damage = {params.fDamageMin, params.fDamageMax};
        if (weapon && mod) {
            strike.damage.low = mod->ModifiedDamage(stats, unit, weapon->GetDamageMin(), -1, leftSlot, leftHand, rested);
            strike.damage.high = mod->ModifiedDamage(stats, unit, weapon->GetDamageMax(), -1, leftSlot, leftHand, rested);
        }
    }
    // Только те, кто не в отряде: союзники и вызванные существа бьют как раньше.
    if (!hero && !unit.GetOwner()) { strike.damage.low *= s.enemyDamage * .01f; strike.damage.high *= s.enemyDamage * .01f; }
    strike.damage.high = (std::max)(strike.damage.high, strike.damage.low);

    const int main = MainType(strike);
    strike.critChance = WeaponCrit(s, weapon, main);
    if (!hero && mod) {
        const auto own = mod->UnitCritical(unit);
        OwnCrit(s, strike, own.first, own.second);
    }
    strike.backstabCrits = weapon && type == RPGWST_DAGGER;
    strike.backstabPays = !weapon || !(IsTwoHanded(type) || IsShooter(type) || IsStaff(type));
    const auto* race = unit.GetRaceModel();
    strike.unparried = main >= PhysicalCount || (weapon && (IsShooter(type) || IsStaff(type))) || (race && IsGiant(race->szRace)) ||
        ModMonsterProjectiles::Classify(unit.GetPrototype()->szName).ranged;
    return strike;
}

Target TargetOf(const Settings& s, CUnitServer& victim, bool rested)
{
    Target target;
    CUnit& unit = *victim.GetUnit();
    std::optional<SRPGUnitStats> calm;
    if (rested) calm = Rested(unit, *victim.GetRPGStats());
    const SRPGUnitStats& stats = calm ? *calm : *victim.GetRPGStats();
    const SRPGCommonStats& common = *victim.GetMapObjectServer()->GetRPGStats();
    auto* mod = ModRuntime::Current();
    const bool hero = IsHero(unit), stunned = !rested && unit.HasSpellEffect(SPELL_ID_STUN) != FALSE;
    const float legs = PartHealth(stats, RPGHLT_LEG), grace = rested ? 0 : Effect(unit, SPELL_ID_SHRINK);
    int leftSlot = -1;
    CItemWeapon* right = unit.GetCurrentQWeapon();
    CItemWeapon* left = OtherWeapon(unit, leftSlot);

    if (hero) {
        const HeroStats own = StatsOf(stats);
        const float load = stats.fpMaxEncumbrance > 0 ? float(unit.GetItemsWeight()) / stats.fpMaxEncumbrance : 0;
        target.dodge = HeroDodge(s, own.dexterity, ArmorDodge(s, WornOf(unit)), load, legs, grace);
        if (right) target.parry = SheetOf(s, own, right, left).parry;
    } else {
        SAttackParams params = {};
        if (mod) mod->AttackParams(stats, unit, params, -1, rested);
        // Рану ноги считает EnemyDodge, поэтому снятая модом защита возвращается.
        target.dodge = EnemyDodge(s, params.nDefense + 6 * (1 - legs), legs, grace);
        if (right) target.parry = Parry(s, ParryNumber(right), 0);
        if (right && left && !IsShield(left)) target.parry = ParryBoth(s, target.parry, Parry(s, ParryNumber(left), 0));
    }
    for (int slot = 0; slot < int(QI_MAX_WEAPONS); ++slot) {
        CItemWeapon* shield = unit.GetQWeapon(slot);
        if (!IsShield(shield)) continue;
        target.blockChance = Clamp(WeaponNumber(shield, 2, 4), 0, 100);
        target.block = WeaponNumber(shield, 3, 5);
        break;
    }
    if (stunned) target.dodge = target.parry = target.blockChance = 0;

    // Общая защита юнита без доли доспеха, которую в неё подмешал мод, плюс доспех самой части тела.
    WornArmor(unit, target.armor);
    float mixed[RPG_NUM_ATTACK_TYPES] = {};
    ModStats::WornShare(unit, mod && mod->NpcArmorByParts(), mixed);
    const float level = hero ? 1.f : theAIGeneralSettings.fAbsorptionLevels[theSettings.nDifficultyLevel];
    for (int type = 0; type < DamageTypeCount; ++type) {
        const float natural = common.psAbsorbtions[type].fpEffectiveValue - mixed[type] - (rested ? SpellArmor(unit, type) : 0);
        for (auto& part : target.armor) part[type] = (std::max)(0.f, (part[type] + natural) * level);
    }
    return target;
}

bool Predict(const Settings& s, CUnitServer& attacker, CUnitServer& victim, bool aimed, int part, Forecast& result)
{
    Strike strike = StrikeOf(s, attacker, false);
    strike.aimed = aimed && part >= 0 && part < PartCount;
    strike.part = strike.aimed ? part : int(Body);
    strike.backstab = !victim.IsAggressive() && attacker.GetUnit()->IsBackstab(victim.GetUnit());
    result = Predict(s, strike, TargetOf(s, victim));
    return true;
}

bool Consider(const Settings& s, CUnitServer& hero, CUnitServer& enemy, float& lostShare)
{
    auto* mod = ModRuntime::Current();
    if (!mod) return false;
    // Сколько здоровья в секунду снимает один у другого. Оба целые и без заклинаний, чтобы подпись не менялась по ходу боя.
    const auto pressure = [&](CUnitServer& attacker, CUnitServer& victim) {
        const Strike strike = StrikeOf(s, attacker, false, true);
        const Forecast blow = Predict(s, strike, TargetOf(s, victim, true));
        const float crit = 1 + strike.critChance * (DamageMultiplier(s, strike, true, false) - 1) * .01f;
        const int cycle = mod->AttackCycle(Rested(*attacker.GetUnit(), *attacker.GetRPGStats()), *attacker.GetUnit(), true);
        return cycle > 0 ? blow.chance * .01f * (blow.low + blow.high) * .5f * crit / cycle : 0.f;
    };
    const float ours = pressure(hero, enemy), theirs = pressure(enemy, hero);
    const float ownHealth = RestedHealthOf(hero), enemyHealth = RestedHealthOf(enemy);
    if (ownHealth <= 0 || enemyHealth <= 0) return false;
    lostShare = theirs <= 0 ? 0 : ours <= 0 ? 1000 : enemyHealth / ours * theirs / ownHealth;
    return true;
}

} // namespace NewCombat
