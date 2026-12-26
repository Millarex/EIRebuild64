// Included by RPGSystem.cpp after ModCombat.inl: shares its sounds, wear and limb rules.
// Новый бой: удар, который попал. Числа считает NewCombat.h, здесь только здоровье, износ, звук и журнал.
#include "NewCombat.h"

BOOL SRPGUnitStats::ProcessNewStrike(CUnit *unit, SRPGCommonStats *common, const SRPGAttackPortion &portion, CItem *weapon,
                                     CUnit *attacker, const NewCombat::Settings &rules, const NewCombat::Strike &blow,
                                     const NewCombat::Target &target, int &critical)
{
    using namespace NewCombat;
    NativeCombatFeedback feedback;
    ValidateModPortion(portion);
    if (portion.fpDamage <= 0 || portion.hl >= RPGHL_ALL) return FALSE;
    // Выбитая часть тела принимать удар не может, он уходит в корпус.
    const ERPGHitLocations part = hls[portion.hl].state < RPGALS_ACTIVE ? RPGHL_BODY : portion.hl;
    SRPGHitLocation &location = hls[part];
    if (location.state < RPGALS_DEAD) return FALSE;

    const Strike &strike = blow; // внезапная атака уже отменена, если цель успела насторожиться: DetermineNewHit
    const bool crit = strike.critRoll < CritChance(strike);
    const bool parried = !strike.unparried && !strike.backstab && random.GetFloat(0, 100) < target.parry;
    const bool blocked = !parried && !strike.backstab && random.GetFloat(0, 100) < target.blockChance;
    const float block = blocked ? target.block : 0;
    const int main = MainType(strike);
    const float raw = portion.fpDamage * DamageMultiplier(rules, strike, crit, strike.backstab);
    if (!std::isfinite(raw)) throw std::runtime_error("New combat damage overflow");
    critical = crit ? 1 : 0;

    auto *report = CombatFeed::Active();
    if (report) {
        report->detailed = report->modern = true;
        report->landed = int(part);
        report->block = block; report->parry = parried; report->parryChance = strike.unparried || strike.backstab ? 0 : target.parry;
        report->blockChance = strike.backstab ? 0 : target.blockChance;
        report->backstab = strike.backstab ? DamageMultiplier(rules, main, false, strike.backstabPays) : 1;
        report->critical = critical; report->multiplier = raw / portion.fpDamage;
        report->armorValue = target.armor[part][main] * portion.fpDamagePercentage;
    }
    if (part == RPGHL_HEAD) bFlags |= RPGSTAT_CRITICAL;
    if (portion.fpAttacks[RPGAT_ELECTRICAL]) bFlags |= RPGSTAT_ELECTRIC;
    if (parried || blocked) ModBlockSound(unit, weapon, main, blocked ? (std::max)(block, 1.01f) : 0, parried, feedback);

    if (weapon) {
        DamageItem(weapon, attacker ? attacker : unit, raw * rules.weaponWear, ACK_HERO_NOTIFY_WEAPON_CRIPPLED, ACK_HERO_NOTIFY_WEAPON_CRITICAL);
        DropBrokenWeapon(weapon, attacker);
    }
    float total = 0;
    if (!parried) for (int type = 0; type < DamageTypeCount; ++type) {
        const float hit = raw * portion.fpAttacks[type];
        if (hit <= 0) continue;
        const bool physical = type < PhysicalCount;
        const float reached = (std::max)(0.f, hit - (physical ? block : block * .5f));
        const float armor = target.armor[part][type] * portion.fpDamagePercentage;
        const float passed = physical ? Physical(rules, reached, armor, type, CritPierces(strike, crit)).damage : Elemental(reached, armor);
        const float absorbed = reached - passed;
        if (hit > reached) {
            const int slot = ModStats::LeftHand(*unit);
            auto *shield = slot >= 0 ? unit->GetQWeapon(slot) : nullptr;
            if (shield && shield->GetWeaponType() == RPGWST_HANDS1)
                DamageItem(shield, unit, (hit - reached) * rules.shieldWear, ACK_HERO_NOTIFY_WEAPON_CRIPPLED, ACK_HERO_NOTIFY_WEAPON_CRITICAL);
        }
        // Износ делят слои доспеха, как они делят защиту. У врагов броня не изнашивается.
        float worn = 0;
        for (const auto &layer : location.layers) if (layer.state >= RPGALS_DEAD) worn += layer.fpAbsorbtions[type];
        if (worn > 0) for (int layer = 1; layer < int(RPG_NUM_ARMOR_LAYERS); ++layer)
            if (location.layers[layer].state >= RPGALS_DEAD)
                ApplyDamageToArmors(unit, part, layer, absorbed * rules.armorWear * location.layers[layer].fpAbsorbtions[type] / worn);
        if (report) { report->blocked += hit - reached; report->layers += absorbed; report->dealt[type] += passed;
            report->incoming[type] += hit; if (!physical) report->warded += absorbed; }
        if (passed <= 0) continue;
        total += passed;
        WoundLocation(unit, location, type, passed);
    }
    else if (report) { report->blocked = raw; for (int type = 0; type < DamageTypeCount; ++type) report->incoming[type] = raw * portion.fpAttacks[type]; }

    if (crit && total >= 1) bFlags |= RPGSTAT_CRIT;
    if (strike.backstab) bFlags |= RPGSTAT_BACKSTAB;
    if (parried) bFlags |= RPGSTAT_PARRY; else if (blocked) bFlags |= RPGSTAT_BLOCK;
    if (total > 0) common->ssHP.fpCurrent = CollectHP(common->ssHP.fpMax);
    if (crit && total > 0) ModCriticalSound(unit, part, feedback, false);
    unit->RemoveCrippledItems();
    if (unit->GetCurrentWeaponSlotIndex() == DWORD(-1) && unit->GetQWeapon(0)) { unit->ChangeWeapon(DWORD(-1)); unit->ChangeWeapon(0); }
    return total > 0;
}
