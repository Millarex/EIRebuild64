#pragma once
// Ползунки нового боя: описание для вкладки «Бой» в F10 и общий для движка и рендера снимок значений.
#include "NewCombat.h"
#include <atomic>

namespace NewCombat {

struct Slider {
    const char* key;      // имя в Config64\rddraw.ini
    const char* section;
    const char* label;
    float Settings::*field;
    float low, high, step;
    const char* format;   // ImGui
};

inline constexpr const char* kEnabledKey = "combat_new";
inline constexpr const char* kForecastKey = "combat_new_forecast";
inline constexpr const char* kFreeChestsKey = "loot_free_chests";
inline constexpr int kSwitchCount = 3; // переключатели стоят в списке F10 перед ползунками
inline constexpr const char* kLootSection = "Loot and materials";
inline constexpr const char* kOptionGroup = "Battle rules";

// Английские подписи переводит renderer_ui_ru.h, как и весь F10.
inline constexpr Slider kSliders[] = {
    {"combat_new_base_hit", "Hitting", "Hit chance before dodge", &Settings::baseHit, 50, 150, 5, "%.0f%%"},
    {"combat_new_mastery_bonus", "Hitting", "Bonus of 20 spare mastery", &Settings::masteryBonus, 0, 30, 1, "+%.0f%%"},
    {"combat_new_mastery_penalty", "Hitting", "Penalty for 40 missing mastery", &Settings::masteryPenalty, 0, 60, 1, "-%.0f%%"},
    {"combat_new_head_penalty", "Hitting", "Aiming at the head", &Settings::headPenalty, 0, 60, 1, "-%.0f%%"},
    {"combat_new_hand_penalty", "Hitting", "Aiming at an arm", &Settings::handPenalty, 0, 60, 1, "-%.0f%%"},
    {"combat_new_leg_penalty", "Hitting", "Aiming at a leg", &Settings::legPenalty, 0, 60, 1, "-%.0f%%"},
    {"combat_new_bow_mastery", "Hitting", "Bows ask for more mastery", &Settings::bowMastery, 0, 60, 1, "+%.0f"},
    {"combat_new_enemy_hit", "Hitting", "Enemy accuracy with zero attack", &Settings::enemyHit, 20, 95, 1, "%.0f%%"},
    {"combat_new_enemy_hit_step", "Hitting", "Enemy accuracy per attack point", &Settings::enemyHitPerAttack, 0, 1.5f, .05f, "+%.2f%%"},

    {"combat_new_dodge_base", "Dodging", "Dodge of everyone in the squad", &Settings::dodgeBase, 0, 30, 1, "%.0f%%"},
    {"combat_new_dodge_dexterity", "Dodging", "Per dexterity point above 25", &Settings::dodgePerDexterity, 0, 3, .1f, "+%.1f%%"},
    {"combat_new_dodge_light", "Dodging", "Light armour or none", &Settings::dodgeLight, -20, 30, 1, "%+.0f%%"},
    {"combat_new_dodge_medium", "Dodging", "Medium armour", &Settings::dodgeMedium, -20, 30, 1, "%+.0f%%"},
    {"combat_new_dodge_heavy", "Dodging", "Heavy armour", &Settings::dodgeHeavy, -20, 30, 1, "%+.0f%%"},
    {"combat_new_dodge_super", "Dodging", "Very heavy armour", &Settings::dodgeSuperHeavy, -20, 30, 1, "%+.0f%%"},
    {"combat_new_overload", "Dodging", "Every 10% of load above half", &Settings::overloadPenalty, 0, 10, .5f, "-%.1f%%"},
    {"combat_new_dodge_max", "Dodging", "Highest dodge", &Settings::dodgeMax, 0, 90, 1, "%.0f%%"},
    {"combat_new_enemy_dodge", "Dodging", "Enemy dodge with zero defence", &Settings::enemyDodge, 0, 50, 1, "%.0f%%"},
    {"combat_new_enemy_dodge_step", "Dodging", "Enemy dodge per defence point", &Settings::enemyDodgePerDefense, 0, 1.5f, .05f, "+%.2f%%"},

    {"combat_new_parry_mastery", "Parrying", "Change by mastery", &Settings::parryMastery, 0, 30, 1, "+-%.0f%%"},
    {"combat_new_parry_max", "Parrying", "Highest parry", &Settings::parryMax, 0, 90, 1, "%.0f%%"},

    {"combat_new_strength", "Damage", "Per strength point above 25", &Settings::strengthDamage, 0, 6, .1f, "+%.1f%%"},
    {"combat_new_backstab", "Damage", "Surprise attack", &Settings::backstabDamage, 0, 300, 5, "+%.0f%%"},
    {"combat_new_crit_piercing", "Damage", "Critical chance: piercing", &Settings::critPiercing, 0, 60, 1, "%.0f%%"},
    {"combat_new_crit_slashing", "Damage", "Critical chance: slashing", &Settings::critSlashing, 0, 60, 1, "%.0f%%"},
    {"combat_new_crit_crushing", "Damage", "Critical chance: crushing", &Settings::critCrushing, 0, 60, 1, "%.0f%%"},
    {"combat_new_enemy_crit", "Damage", "Enemies' own critical chance", &Settings::enemyCrit, 0, 300, 5, "%.0f%%"},
    {"combat_new_crit_damage", "Damage", "Critical damage", &Settings::critDamage, 0, 300, 5, "+%.0f%%"},
    {"combat_new_crit_piercing_damage", "Damage", "Critical damage: piercing", &Settings::critPiercingDamage, 0, 300, 5, "+%.0f%%"},
    {"combat_new_pair_speed", "Damage", "Two weapons strike more often", &Settings::pairSpeed, 0, 150, 5, "+%.0f%%"},
    {"combat_new_enemy_damage", "Damage", "Enemy damage", &Settings::enemyDamage, 25, 300, 5, "%.0f%%"},
    {"combat_new_enemy_health", "Damage", "Enemy endurance against weapons", &Settings::enemyHealth, 25, 300, 5, "%.0f%%"},
    {"combat_new_bow_damage", "Damage", "Damage of bows and crossbows", &Settings::bowDamage, 25, 300, 5, "%.0f%%"},

    {"combat_new_armor", "Armour and wear", "Strength of armour", &Settings::armorPower, 0, 6, .1f, "x%.1f"},
    {"combat_new_armor_crushing", "Armour and wear", "Armour against crushing blows", &Settings::crushingArmor, 0, 150, 5, "%.0f%%"},
    {"combat_new_armor_critical", "Armour and wear", "Piercing critical ignores armour", &Settings::critPiercingArmor, 0, 100, 5, "%.0f%%"},
    {"combat_new_wear_armor", "Armour and wear", "Armour wear", &Settings::armorWear, 0, 5, .1f, "x%.1f"},
    {"combat_new_wear_shield", "Armour and wear", "Shield wear", &Settings::shieldWear, 0, 20, .5f, "x%.1f"},
    {"combat_new_wear_weapon", "Armour and wear", "Weapon wear", &Settings::weaponWear, 0, 1, .05f, "x%.2f"},

    {"combat_new_shield_light", "Shield", "Light shield weighs up to", &Settings::shieldLight, 0, 40, 1, "%.0f"},
    {"combat_new_shield_heavy", "Shield", "Heavy shield weighs from", &Settings::shieldHeavy, 0, 40, 1, "%.0f"},
    {"combat_new_shield_light_dodge", "Shield", "Dodge with a light shield", &Settings::shieldLightDodge, 0, 30, 1, "-%.0f%%"},
    {"combat_new_shield_heavy_dodge", "Shield", "Dodge with a heavy shield", &Settings::shieldHeavyDodge, 0, 30, 1, "-%.0f%%"},
    {"combat_new_shield_light_noise", "Shield", "Noise of a light shield", &Settings::shieldLightNoise, 0, 100, 5, "+%.0f%%"},
    {"combat_new_shield_heavy_noise", "Shield", "Noise of a heavy shield", &Settings::shieldHeavyNoise, 0, 100, 5, "+%.0f%%"},

    {"combat_new_riposte", "Skills", "Tooth for a tooth: damage", &Settings::riposteDamage, 0, 200, 5, "+%.0f%%"},
    {"combat_new_reap", "Skills", "Harvest: share for the neighbour", &Settings::reapShare, 0, 100, 5, "%.0f%%"},
    {"combat_new_bell", "Skills", "Bell: stun, seconds", &Settings::bellSeconds, 0, 10, .5f, "%.1f"},
    {"combat_new_bell_pause", "Skills", "Bell: pause for one enemy, seconds", &Settings::bellPause, 0, 120, 5, "%.0f"},
    {"combat_new_rage", "Skills", "Blood rage: speed", &Settings::rageSpeed, 0, 100, 1, "+%.0f%%"},
    {"combat_new_rage_seconds", "Skills", "Blood rage: seconds", &Settings::rageSeconds, 0, 30, 1, "%.0f"},
    {"combat_new_surgeon", "Skills", "Surgeon: deeper wounds", &Settings::surgeonDepth, 0, 200, 5, "+%.0f%%"},
    {"combat_new_assassin", "Skills", "Assassin: dagger from stealth", &Settings::assassinDamage, 0, 200, 5, "+%.0f%%"},
    {"combat_new_moment", "Skills", "Seize the moment: speed", &Settings::momentSpeed, 0, 100, 1, "+%.0f%%"},
    {"combat_new_weave", "Skills", "Fluent weaving: speed", &Settings::weaveSpeed, 0, 100, 1, "+%.0f%%"},
    {"combat_new_element", "Skills", "Fire, Water, Air: magic", &Settings::elementSkill, 0, 50, 1, "+%.0f"},
    {"combat_new_source", "Skills", "Source: concentration", &Settings::sourceBonus, 0, 100, 1, "+%.0f%%"},
    {"combat_new_hunter", "Skills", "Predator eyes: metres", &Settings::hunterRange, 0, 15, 1, "+%.0f"},
    {"combat_new_skin", "Skills", "Second skin: lighter armour", &Settings::skinWeight, 0, 75, 5, "-%.0f%%"},
    {"combat_new_ambidexter", "Skills", "Ambidexter: mastery for a pair", &Settings::ambidexterMastery, 0, 15, 1, "+%.0f"},
    {"combat_new_reply", "Skills", "Ambidexter: strength of the reply", &Settings::replyDamage, 0, 100, 5, "%.0f%%"},
    {"combat_new_will", "Skills", "Iron will: damage while casting", &Settings::willGuard, 0, 75, 5, "-%.0f%%"},
    {"combat_new_will_discount", "Skills", "Iron will: cheaper per blow", &Settings::willDiscount, 0, 50, 1, "-%.0f%%"},
    {"combat_new_will_discount_max", "Skills", "Iron will: cheapest", &Settings::willDiscountMax, 0, 100, 5, "-%.0f%%"},
    {"combat_new_ambush", "Skills", "Sword and magic: cast speed", &Settings::ambushCast, 0, 100, 1, "+%.0f%%"},

    {"loot_veins", kLootSection, "Material from veins", &Settings::veinYield, 0, 300, 10, "%.0f%%"},
    {"loot_norm", kLootSection, "Material from enemies, 0 = as in the mod", &Settings::lootNorm, 0, 300, 10, "%.0f%%"},
    {"loot_debt", kLootSection, "New costly item is repaid by next enemies", &Settings::lootDebt, 0, 100, 10, "%.0f%%"},
    {"loot_quality", kLootSection, "Condition of gear from enemies", &Settings::lootQuality, 10, 100, 5, "%.0f%%"},
    {"loot_coins", kLootSection, "Coins from bodies", &Settings::bodyCoins, 0, 100, 5, "%.0f%%"},
    {"loot_dismantle", kLootSection, "Dismantling, share of the item price, 0 = as in the mod", &Settings::dismantlePrice, 0, 500, 10, "%.0f%%"},
};
inline constexpr int kSliderCount = int(sizeof(kSliders) / sizeof(kSliders[0]));

// Рендер пишет, бой читает, в том числе из другого потока. Менять можно на ходу: действует со следующего удара.
struct Shared {
    std::atomic<bool> enabled{true}, forecast{true}, freeChests{true};
    std::atomic<float> values[kSliderCount];
    Shared() { const Settings defaults; for (int i = 0; i < kSliderCount; ++i) values[i] = defaults.*kSliders[i].field; }
};
inline Shared& State() { static Shared state; return state; }

inline Settings Current()
{
    Settings result;
    const Shared& state = State();
    result.enabled = state.enabled.load(std::memory_order_relaxed);
    result.freeChests = state.freeChests.load(std::memory_order_relaxed);
    for (int i = 0; i < kSliderCount; ++i) result.*kSliders[i].field = state.values[i].load(std::memory_order_relaxed);
    return result;
}

} // namespace NewCombat
