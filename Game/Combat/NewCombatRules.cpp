#include "StdAfx.h"
#include "NewCombatRules.h"
#include "../Core/Difficulty.h"
#include "../Core/GeneralSettings.h"
#include "../AI/aiSettings.h"
#include "../Items/Item.h"
#include "../Items/ItemDatabase.h"
#include "../Modding/ModPackage.h"
#include "../Magic/ModTacticalSpells.h"
#include "../Modding/ModRuntime.h"
#include "../Rpg/ModStatRules.h"
#include "../Rpg/Talents.h"
#include "../Units/Unit.h"
#include "../Units/UnitDatabase.h"
#include "../Units/UnitServer.h"
#include "../World/WorldServer.h"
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

int Recommended(const Settings& s, const HeroStats& hero, CItemWeapon* weapon, bool pair)
{
    const auto* material = weapon ? MaterialOf(weapon) : nullptr;
    return (material ? RecommendedFor(s, *material, *weapon->GetShapeEntry()) : 0) +
        (pair ? int(hero.ambidexter ? s.ambidexterMastery : s.pairMastery) : 0);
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
    result.ambidexter = Talents::Has(stats, Talents::Ambidexter);
    result.secondSkin = Talents::Has(stats, Talents::SecondSkin);
    return result;
}
// Числа лежат в Assets/items: поле mastery у материала и у формы.
int MaterialMastery(const SIDBMaterial& material)
{
    const auto* mod = ModRuntime::Current();
    return mod ? mod->MaterialMastery(material.szName) : 0;
}
int RecommendedFor(const Settings& s, const SIDBMaterial& material, const SIDBItemGeneralShape& shape)
{
    const auto* mod = ModRuntime::Current();
    const int form = mod ? mod->WeaponMastery(shape.szName) : 0;
    return (std::max)(0, MaterialMastery(material) + form + (IsShooter(ERPGWeaponTypes(shape.dwTypeID)) ? int(s.bowMastery) : 0));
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
float PartHealth(const Settings& s, const SRPGUnitStats& stats, ERPGHitLocationTypes type)
{
    float share = 1;
    for (const auto& part : stats.hls)
        if (part.state != RPGALS_NOTUSED && part.hlt == type && part.fpMaxHP > 0)
            share = (std::min)(share, Talents::WoundShare(s, part.fpHP, part.fpMaxHP, part.fpSurgeon));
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

bool TwoHandedMelee(CItemWeapon* weapon) { return weapon && IsTwoHanded(weapon->GetWeaponType()) && !IsStaff(weapon->GetWeaponType()); }
bool Shoots(CItemWeapon* weapon) { return weapon && (IsShooter(weapon->GetWeaponType()) || IsStaff(weapon->GetWeaponType())); }

CItemWeapon* ShieldInHand(const CUnit& unit)
{
    int slot = -1;
    CItemWeapon* left = OtherWeapon(unit, slot);
    if (IsShield(unit.GetCurrentQWeapon())) return unit.GetCurrentQWeapon(); // дерётся одним щитом
    return unit.GetCurrentQWeapon() && left != unit.GetCurrentQWeapon() && IsShield(left) ? left : nullptr;
}

namespace {

// Родное оружие дальше этого расстояния стреляет или плюёт: праща, дротик, стихия. Ближнее в Assets/units не дальше 2 метров, дальнее от 4.
constexpr float kShotRange = 3;

// Рана корпуса, усиление и ослабление меняют силу удара одинаково у героя и врага.
float Shape(const Settings& s, const CUnit& unit, const SRPGUnitStats& stats, bool rested)
{
    return (rested ? 1 : (std::max)(.1f, 1 + (Effect(unit, SPELL_ID_STRENGTHEN) - Effect(unit, SPELL_ID_WEAKEN)) * .003f))
        * (.8f + .2f * PartHealth(s, stats, RPGHLT_BODY));
}
Damage Scaled(const Damage& damage, float share) { return {damage.low * share, damage.high * share}; }

} // namespace

float GearDodge(const Settings& s, const HeroStats& hero, CUnit& unit, CItemWeapon* shield)
{
    const Worn worn = WornOf(unit);
    return ArmorDodge(s, hero.secondSkin ? Lighter(worn) : worn) - (shield ? ShieldDodge(s, shield->CItem::GetWeight()) : 0);
}

WeaponSheet SheetOf(const Settings& s, const HeroStats& hero, CItemWeapon* weapon, CItemWeapon* other)
{
    WeaponSheet sheet;
    const bool pair = weapon && other && !IsShield(other);
    sheet.known = true;
    sheet.skill = Skill(hero, weapon);
    sheet.recommended = Recommended(s, hero, weapon, pair);
    const float surplus = float(sheet.skill - sheet.recommended);
    sheet.accuracy = HeroAccuracy(s, surplus);
    if (!weapon) return sheet;
    const auto type = weapon->GetWeaponType();
    sheet.type = WeaponType(ShapeName(weapon), CItemWeapon::GetAttackType(weapon->GetSubtypeID()));
    sheet.critChance = WeaponCrit(s, weapon, sheet.type);
    sheet.critPower = (DamageMultiplier(s, sheet.type, true, false) - 1) * 100;
    const float bow = IsShooter(type) ? s.bowDamage * .01f : 1;
    sheet.damage = DamageRange(s, {weapon->GetDamageMin() * bow, weapon->GetDamageMax() * bow},
        Strength(s, hero.strength, !IsShooter(type)), surplus, type == RPGWST_CROSSBOW);
    sheet.parry = Parry(s, ParryNumber(weapon), surplus);
    if (pair) sheet.parry = ParryBoth(s, sheet.parry, Parry(s, ParryNumber(other), float(Skill(hero, other) - Recommended(s, hero, other, true))));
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
        if (!weapon)
            sheet.damage = DamageRange(s, {stats.fpNAWDamageMin, stats.fpNAWDamageMin + stats.fpNAWDamageRnd},
                Strength(s, own.strength, true), 0, true);
        strike.damage = Scaled(sheet.damage, Shape(s, unit, stats, rested) * Difficulty::HeroDamage(theSettings.nDifficultyLevel));
        if (weapon && IsStaff(type) && mod) { // посохи пока по правилам мода, пачка 10
            strike.damage.low = mod->ModifiedDamage(stats, unit, weapon->GetDamageMin(), -1, leftSlot, leftHand, rested);
            strike.damage.high = mod->ModifiedDamage(stats, unit, weapon->GetDamageMax(), -1, leftSlot, leftHand, rested);
        }
    } else {
        SAttackParams params = {};
        if (mod) mod->AttackParams(stats, unit, params, -1, rested);
        // Рана руки в новом бою режет только скорость, возвращаем снятую модом атаку.
        strike.accuracy = EnemyAccuracy(s, params.nAttack + 5 * (1 - PartHealth(s, stats, RPGHLT_HAND)));
        const char* prototype = unit.GetPrototype()->szName;
        if (mod && mod->IsLayered(prototype)) {
            // Враг из слоёв бьёт той же вещью так же, как герой. Родной урон записан уже с силой. Нехватку мастерства не даёт сборщик.
            const Damage own = weapon ? DamageRange(s, {weapon->GetDamageMin(), weapon->GetDamageMax()},
                    Strength(s, stats.psStrength.fpEffectiveValue, !IsShooter(type)), 0, true)
                : Damage{stats.fpNAWDamageMin, stats.fpNAWDamageMin + stats.fpNAWDamageRnd};
            strike.damage = Scaled(own, Shape(s, unit, stats, rested));
        } else {
            // Ещё не собран из слоёв: удар по формуле мода и общая доля из Assets/rules/enemies.json.
            strike.damage = {params.fDamageMin, params.fDamageMax};
            if (weapon && mod) {
                strike.damage.low = mod->ModifiedDamage(stats, unit, weapon->GetDamageMin(), -1, leftSlot, leftHand, rested);
                strike.damage.high = mod->ModifiedDamage(stats, unit, weapon->GetDamageMax(), -1, leftSlot, leftHand, rested);
            }
            if (mod) strike.damage = Scaled(strike.damage, mod->EnemyDamage(prototype));
        }
    }
    // Умения есть только у купивших их, у врагов эти ячейки пусты.
    if (!rested && Talents::State::Ready(attacker.talents.riposte, theWorldServer.GetSegmentTimeCounter()))
        strike.power = Talents::Faster(s.riposteDamage);
    if (type == RPGWST_DAGGER && Talents::Has(stats, Talents::Assassin)) strike.ambush = Talents::Faster(s.assassinDamage);
    strike.surgeon = Talents::Has(stats, Talents::Surgeon) && !Shoots(weapon);
    strike.steady = Talents::Has(stats, Talents::SteadyHand) && weapon && IsShooter(type);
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
        (!weapon && stats.fpNAWRange >= kShotRange);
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
    const float legs = PartHealth(s, stats, RPGHLT_LEG), grace = rested ? 0 : Effect(unit, SPELL_ID_SHRINK);
    int leftSlot = -1;
    CItemWeapon* right = unit.GetCurrentQWeapon();
    CItemWeapon* left = OtherWeapon(unit, leftSlot);

    if (hero) {
        const HeroStats own = StatsOf(stats);
        const float load = stats.fpMaxEncumbrance > 0 ? float(unit.GetItemsWeight()) / stats.fpMaxEncumbrance : 0;
        target.dodge = HeroDodge(s, own.dexterity, GearDodge(s, own, unit, ShieldInHand(unit)), load, legs, grace);
        if (right) target.parry = SheetOf(s, own, right, left).parry;
    } else {
        SAttackParams params = {};
        if (mod) mod->AttackParams(stats, unit, params, -1, rested);
        // Рану ноги считает EnemyDodge, поэтому снятая модом защита возвращается.
        CItemWeapon* shield = ShieldInHand(unit);
        target.dodge = EnemyDodge(s, params.nDefense + 6 * (1 - legs), GearBurden(s, WornOf(unit), shield ? ShieldDodge(s, shield->CItem::GetWeight()) : 0),
            legs, grace);
        if (right) target.parry = Parry(s, ParryNumber(right), 0);
        if (right && left && !IsShield(left)) target.parry = ParryBoth(s, target.parry, Parry(s, ParryNumber(left), 0));
    }
    if (CItemWeapon* shield = ShieldInHand(unit)) {
        target.blockChance = Clamp(WeaponNumber(shield, 2, 4), 0, 100);
        target.block = WeaponNumber(shield, 3, 5);
    }
    if (!rested) target.guard = victim.ReadingGuard();
    // Только те, кто не в отряде, как у урона врагов.
    if (!hero && !unit.GetOwner()) target.guard *= 100 / (std::max)(1.f, s.enemyHealth);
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

namespace {

// Урон магии идёт мимо попадания: сила заклинания, общая защита цели, щит, затем доспех каждой части тела
// (SRPGUnitStats::ProcessModAttackPortion). Делится по телу так же, как там.
float SpellDamage(CUnitServer& caster, CUnitServer& victim, const Target& target, const SRPGAttackPortion& portion)
{
    CUnit& unit = *victim.GetUnit();
    const SRPGCommonStats& common = *victim.GetMapObjectServer()->GetRPGStats();
    const float damage = portion.fpDamage * ModRuntime::Current()->MagicMultiplier(*caster.GetUnit(), portion);
    float armor[PartCount][DamageTypeCount] = {};
    WornArmor(unit, armor);
    float result = 0;
    for (int type = PhysicalCount; type < DamageTypeCount; ++type) {
        if (portion.fpAttacks[type] <= 0) continue;
        const float natural = (common.psAbsorbtions[type].fpEffectiveValue - SpellArmor(unit, type)) * portion.fpDamagePercentage;
        const float shield = target.blockChance * .01f * (std::min)(damage, target.block * .5f);
        const float passed = Elemental(damage * portion.fpAttacks[type], natural) - shield;
        float weights = 0, wounds = 0;
        for (int part = 0; part < PartCount; ++part) {
            const auto& place = victim.GetRPGStats()->hls[part];
            if (place.state == RPGALS_NOTUSED) continue;
            weights += place.fpVitality;
            wounds += place.fpVitality * Elemental(passed, armor[part][type] * portion.fpDamagePercentage);
        }
        if (weights > 0) result += wounds / weights;
    }
    return result;
}

// Один тик или один удар заклинания, как в CEffectSpell::CreateAttackPortion.
bool PortionOf(const CSpell& spell, bool lasting, SRPGAttackPortion& portion)
{
    const int id = int(spell.GetSubtypeID() >> 16);
    if (ModSpells::ExtendedElementalPortion(id, spell.GetPower(), spell.GetDuration(), portion, spell.GetMagicSubtype()))
        return portion.fpDamage > 0;
    portion.Clear();
    portion.hl = RPGHL_ALL;
    portion.fpAttacks[spell.GetAttackType()] = 1;
    portion.fpDamage = spell.GetPower();
    if (spell.GetDuration() > 1) {
        const auto& addon = ModRuntime::Current()->SpellAddon();
        using Key = ModSpellAddon::ScalarKey;
        const float fraction = !lasting || addon.Feature26() != 2 ? 4.f / float(spell.GetDuration())
            : addon.Scalar(id == SPELL_ID_FIREWALL ? Key::gameplay_firepercentagevalue
                : id == SPELL_ID_WALL_LGHTNG ? Key::gameplay_lightningpercentagevalue : Key::gameplay_acidpercentagevalue);
        portion.fpDamagePercentage = fraction;
        portion.fpDamage *= fraction;
    }
    return portion.fpDamage > 0;
}

// Боевые заклинания врага, которые ИИ умеет выбирать. true: у врага есть хоть одно заклинание, любое.
bool SpellActs(CUnitServer& enemy, CUnitServer& hero, const Target& target, float pool, std::vector<Act>& acts)
{
    auto* mod = ModRuntime::Current();
    CUnit& unit = *enemy.GetUnit();
    const SRPGUnitStats stats = Rested(unit, *enemy.GetRPGStats());
    const auto& addon = mod->SpellAddon();
    const int mask = addon.Feature25() == 1 ? addon.Byte(ModSpellAddon::ByteKey::gameplay_frequencyvalue) : 3;
    bool casts = false;
    for (int slot = 0; slot < int(unit.GetSpellSlotCount()); ++slot) {
        CSpell* spell = unit.GetQSpell(slot);
        ModSkills::Config skill;
        if (!spell || mod->SkillConfig(spell, skill)) continue;
        casts = true;
        const auto type = ModTactical::SpellType(spell);
        const bool harms = type == ModTactical::Direct || type == ModTactical::Area || type == ModTactical::Continuous;
        if (!harms) continue;
        Act act;
        act.spell = true;
        // Существа с магией вместо оружия ману не тратят (CUnitServer::UseSpell).
        if (stats.rpgNAWWeaponType != RPGWST_MAGIC)
            act.mana = (std::max)(0.f, spell->GetManaCost() *
                (addon.Feature18() == 4 ? stats.GetSpellAddonManaBonusMultiplier() : stats.GetManaBonusMultiplier()));
        if (!(act.mana <= pool)) continue; // не хватит и полного запаса
        SRPGAttackPortion portion;
        const bool lasting = type == ModTactical::Continuous;
        if (!PortionOf(*spell, lasting, portion)) continue;
        act.damage = SpellDamage(enemy, hero, target, portion);
        act.seen = Elemental(spell->GetPower(), hero.GetMapObjectServer()->GetRPGStats()->psAbsorbtions[spell->GetAttackType()].fpEffectiveValue
            - SpellArmor(*hero.GetUnit(), spell->GetAttackType()));
        if (lasting) {
            // Из облака и стены герой уходит: как и ИИ, считаем половину срока.
            act.damage *= (float(spell->GetDuration()) / float(mask + 1)) * .5f;
            act.seen *= float(spell->GetDuration() / 4 / 2);
        }
        act.time = float(mod->CombatSetting("UsePrototypeActionsForMobCast")
            ? ModSpells::CastTime(stats, spell, unit.GetOwner() != nullptr, theSettings.nDifficultyLevel)
            : Float2Int(spell->GetActionPoints() * 15 / stats.action.fpEffectiveValue));
        acts.push_back(act);
    }
    return casts;
}

Taste TasteOf(const CModPackage& mod)
{
    using Key = ModSpellAddon::ScalarKey;
    const auto& addon = mod.SpellAddon();
    if (addon.Feature20() != 1) return {};
    return {addon.Scalar(Key::gameplay_damagemult), addon.Scalar(Key::gameplay_magicdamagemult),
        addon.Scalar(Key::gameplay_magicattack), addon.Scalar(Key::gameplay_kickprice)};
}

} // namespace

namespace {
// Боец здоровый и без заклинаний, чтобы слово не менялось по ходу боя.
Fighter FighterOf(const Settings& s, CUnitServer& server, const Target& target)
{
    CUnit& unit = *server.GetUnit();
    const SRPGUnitStats stats = Rested(unit, *server.GetRPGStats());
    Fighter result;
    result.strike = StrikeOf(s, server, false, true);
    result.target = target;
    result.frame.health = RestedHealthOf(server);
    const float whole = server.GetMapObjectServer()->GetRPGStats()->ssHP.fpMax;
    for (int part = 0; part < PartCount; ++part) {
        const auto& place = stats.hls[part];
        const bool used = place.state != RPGALS_NOTUSED && whole > 0;
        result.frame.part[part] = used ? place.fpMaxHP * result.frame.health / whole : 0;
        result.frame.vitality[part] = used ? place.fpVitality : 0;
    }
    result.period = float(ModRuntime::Current()->AttackCycle(stats, unit, true));
    return result;
}
// Стрелок бьёт, пока враг пробегает это расстояние, в метрах.
constexpr float kShotAhead = 15;
} // namespace

bool Consider(const Settings& s, CUnitServer& hero, CUnitServer& enemy, Duel& duel)
{
    duel = {};
    auto* mod = ModRuntime::Current();
    if (!mod) return false;
    const Target heroTarget = TargetOf(s, hero, true);
    const Fighter ours = FighterOf(s, hero, heroTarget);
    Fighter theirs = FighterOf(s, enemy, TargetOf(s, enemy, true));
    if (ours.frame.health <= 0 || theirs.frame.health <= 0) return false;
    theirs.fear = mod->DeathFearShare(*enemy.GetUnit());

    const SRPGCommonStats& common = *enemy.GetMapObjectServer()->GetRPGStats();
    Moves& moves = theirs.moves;
    moves.mana = common.ssMP.fpMax;
    // Мана возвращается раз в секунду долей от запаса (RegenerateMpJmv в main.lua).
    moves.manaPerTick = moves.mana * common.ssMP.fpRegenerate * (1 + enemy.GetRPGStats()->GetPerkModifier(RPGPRK_SPIRIT) * .01f) / 15;
    moves.taste = TasteOf(*mod);
    duel.casts = SpellActs(enemy, hero, heroTarget, moves.mana, moves.acts);
    // Оружия нет в выборе ИИ только у существ, чьё оружие и есть магия.
    const bool armed = theirs.period > 0 && (moves.acts.empty() || enemy.GetNativeWeaponType() != RPGWST_MAGIC);
    const Forecast weapon = Predict(s, theirs.strike, heroTarget);
    if (armed) {
        Act act;
        act.seen = (weapon.low + weapon.high) * .5f;
        act.time = theirs.period;
        moves.acts.push_back(act);
    }
    bool harmless = true;
    for (const Act& act : moves.acts) harmless = harmless && (act.spell ? act.damage : act.seen) <= 0;
    if (harmless) return true;
    if (ours.period <= 0) { duel.threat = Threat::Deadly; return true; }

    CItemWeapon* held = hero.GetUnit()->GetCurrentQWeapon();
    Tricks tricks;
    tricks.surprise = true;
    tricks.heals = 2;
    if (Shoots(held)) tricks.freeTime = kShotAhead / (std::max)(.05f, enemy.GetRPGStats()->fpSpeeds[0]);
    duel.threat = Judge(s, ours, theirs, tricks);
    return true;
}

} // namespace NewCombat

namespace Talents {
namespace {
template <class Stats> float LighterArmor(const Stats& stats)
{
    return Has(stats, SecondSkin) ? 1 - NewCombat::Clamp(NewCombat::Current().skinWeight, 0, 100) * .01f : 1;
}
} // namespace
float ArmorWeight(const SRPGUserUnitStats& stats) { return LighterArmor(stats); }
float ArmorWeight(const SRPGUnitStats& stats) { return LighterArmor(stats); }
float StaffSpeed(const SRPGUnitStats& stats, CItemWeapon* weapon)
{
    return NewCombat::OldDamage(weapon) && Has(stats, Weave) ? Faster(NewCombat::Current().weaveSpeed) : 1;
}
} // namespace Talents
