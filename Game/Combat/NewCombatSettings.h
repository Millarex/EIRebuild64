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
    const char* help;     // всплывающая подсказка: на кого действует, что будет, если больше, пример
};

inline constexpr const char* kEnabledKey = "combat_new";
inline constexpr const char* kForecastKey = "combat_new_forecast";
inline constexpr const char* kFreeChestsKey = "loot_free_chests";
inline constexpr int kSwitchCount = 3; // переключатели стоят в списке F10 перед ползунками
inline constexpr const char* kLootSection = "Loot and materials";
inline constexpr const char* kOptionGroup = "Battle rules";

// Английские подписи переводит renderer_ui_ru.h, как и весь F10.
inline constexpr Slider kSliders[] = {
    {"combat_new_base_hit", "Hitting", "Hero accuracy when mastery just suffices", &Settings::baseHit, 50, 150, 5, "%.0f%%",
        "Heroes only. The chance of a full blow before the enemy's dodge. Example: 100 against a dodge of 10 gives 90 full blows out of 100, the rest glance. Higher: heroes glance less."},
    {"combat_new_mastery_bonus", "Hitting", "Accuracy for 20 spare mastery", &Settings::masteryBonus, 0, 30, 1, "+%.0f%%",
        "Heroes only. How much accuracy a weapon simpler than your skill gives. 20 points above the weapon's mastery give all of it, 10 give half."},
    {"combat_new_mastery_penalty", "Hitting", "Accuracy lost for 40 missing mastery", &Settings::masteryPenalty, 0, 60, 1, "-%.0f%%",
        "Heroes only. How much accuracy a weapon beyond your skill takes away. Example at 25: skill 5, a bow asks for 20, 15 are missing, accuracy is 9 lower. The lowest damage drops too."},
    {"combat_new_head_penalty", "Hitting", "Aiming at the head lowers the chance by", &Settings::headPenalty, 0, 60, 1, "-%.0f%%",
        "Heroes only, when you pick the head yourself. Higher: aimed blows glance more often, and a glancing blow slides to the body. A blow that lands on the head by chance has no penalty."},
    {"combat_new_hand_penalty", "Hitting", "Aiming at an arm lowers the chance by", &Settings::handPenalty, 0, 60, 1, "-%.0f%%",
        "Heroes only, when you pick an arm yourself. A wounded arm strikes slower. Higher: such blows glance more often and slide to the body."},
    {"combat_new_leg_penalty", "Hitting", "Aiming at a leg lowers the chance by", &Settings::legPenalty, 0, 60, 1, "-%.0f%%",
        "Heroes only, when you pick a leg yourself. A wounded leg dodges worse. Higher: such blows glance more often and slide to the body."},
    {"combat_new_bow_mastery", "Hitting", "Bows ask for more mastery", &Settings::bowMastery, 0, 60, 1, "+%.0f",
        "Heroes only. Added to the mastery every bow and crossbow asks for. Example: the first bow asks for 20, with 10 here it asks for 30, so a novice's arrows glance more often."},
    {"combat_new_enemy_hit", "Hitting", "Accuracy of all enemies", &Settings::enemyHit, 20, 95, 1, "%.0f%%",
        "How often any enemy lands a full blow before your dodge is taken off. Example: 75 against a dodge of 15 is about 60 full blows out of 100, the rest glance. Higher: all enemies glance less, weak ones too."},
    {"combat_new_enemy_hit_step", "Hitting", "Extra accuracy of strong enemies", &Settings::enemyHitPerAttack, 0, 1.5f, .05f, "+%.2f%%",
        "Every enemy has an attack value: 3 for the first wolf, 12 for the goblin sentry. Each point adds this much accuracy. Example: 0.6 gives the sentry 7, 1.0 gives 12. Higher: strong enemies land full blows more often, weak ones hardly change."},
    {"combat_new_glance", "Hitting", "Glancing blow instead of a miss", &Settings::glance, 0, 95, 5, "%.0f%%",
        "Everybody, enemies too. A blow that fails its accuracy still slides over the target with this share of its strength, without a critical hit or the spell of the weapon, and slides to the body wherever it was aimed. Accuracy is then the chance of a full blow. Higher: fights go more alike. 0: such a blow misses."},

    {"combat_new_dodge_base", "Dodging", "Dodge of every hero", &Settings::dodgeBase, 0, 30, 1, "%.0f%%",
        "Heroes only. The dodge a hero has before dexterity and armour. Higher: blows of all enemies glance off heroes more often."},
    {"combat_new_dodge_dexterity", "Dodging", "Dodge per dexterity point above 25", &Settings::dodgePerDexterity, 0, 3, .1f, "+%.1f%%",
        "Heroes only. Example: dexterity 35 at a value of 1 adds 10 to the dodge. Higher: nimble heroes are harder to hit."},
    {"combat_new_dodge_light", "Dodging", "Dodge in light armour or none", &Settings::dodgeLight, -20, 30, 1, "%+.0f%%",
        "What cloth, light leather or bare skin adds to the dodge of a hero. An enemy in heavier armour loses the difference with light armour. With mixed armour the chest counts for half, the legs for 35% and the helmet for 15%."},
    {"combat_new_dodge_medium", "Dodging", "Dodge in medium armour", &Settings::dodgeMedium, -20, 30, 1, "%+.0f%%",
        "What medium armour adds to the dodge. Higher: medium armour hinders less."},
    {"combat_new_dodge_heavy", "Dodging", "Dodge in heavy armour", &Settings::dodgeHeavy, -20, 30, 1, "%+.0f%%",
        "What heavy armour adds to the dodge or takes away. It hinders enemies as it hinders heroes. Below zero it lowers the dodge."},
    {"combat_new_dodge_super", "Dodging", "Dodge in very heavy armour", &Settings::dodgeSuperHeavy, -20, 30, 1, "%+.0f%%",
        "What the heaviest plate adds to the dodge or takes away. It hinders enemies as it hinders heroes. Below zero it lowers the dodge."},
    {"combat_new_overload", "Dodging", "Penalty for a heavy load", &Settings::overloadPenalty, 0, 10, .5f, "-%.1f%%",
        "Heroes only. Once the load passes half of the limit, every further 10% takes this much off the dodge and the speed. Example at 2: a load of 80% costs 6."},
    {"combat_new_dodge_max", "Dodging", "Highest dodge", &Settings::dodgeMax, 0, 90, 1, "%.0f%%",
        "The dodge of heroes and enemies never goes above this. Lower: nobody becomes untouchable."},
    {"combat_new_enemy_dodge", "Dodging", "Dodge of all enemies", &Settings::enemyDodge, 0, 50, 1, "%.0f%%",
        "How often any enemy dodges. Armour heavier than light and a shield take away from it. Higher: blows of heroes glance more often, against weak enemies too."},
    {"combat_new_enemy_dodge_step", "Dodging", "Extra dodge of strong enemies", &Settings::enemyDodgePerDefense, 0, 1.5f, .05f, "+%.2f%%",
        "Every enemy has a defence value: 3 for the first wolf, 13 for the goblin sentry. Each point adds this much dodge. Example: 0.6 gives the sentry 8. Higher: strong enemies are harder to hit."},

    {"combat_new_parry_mastery", "Parrying", "Mastery changes the parry by", &Settings::parryMastery, 0, 30, 1, "+-%.0f%%",
        "Heroes only. A skill 20 above the weapon's mastery raises its parry by this much, 20 below lowers it by as much."},
    {"combat_new_parry_max", "Parrying", "Highest parry", &Settings::parryMax, 0, 90, 1, "%.0f%%",
        "The parry of heroes and enemies never goes above this. Arrows, slings and other shots and blows of giants cannot be parried at all."},

    {"combat_new_strength", "Damage", "Damage per strength point above 25", &Settings::strengthDamage, 0, 6, .1f, "+%.1f%%",
        "Heroes and enemies alike, bows and crossbows excepted. Enemies of the later acts still wait for this rule. Example: strength 35 at a value of 2 gives 20% more damage. Higher: strong heroes hit harder."},
    {"combat_new_backstab", "Damage", "Damage of a surprise attack", &Settings::backstabDamage, 0, 300, 5, "+%.0f%%",
        "Everybody. How much harder a blow at someone who has not noticed the attacker is. Two-handed weapons, bows and staves get nothing."},
    {"combat_new_crit_piercing", "Damage", "Critical chance: piercing", &Settings::critPiercing, 0, 60, 1, "%.0f%%",
        "Everybody with a piercing weapon: daggers, spears, bows. How many hits out of 100 are critical."},
    {"combat_new_crit_slashing", "Damage", "Critical chance: slashing", &Settings::critSlashing, 0, 60, 1, "%.0f%%",
        "Everybody with a slashing weapon: swords, axes. How many hits out of 100 are critical."},
    {"combat_new_crit_crushing", "Damage", "Critical chance: crushing", &Settings::critCrushing, 0, 60, 1, "%.0f%%",
        "Everybody with a crushing weapon: clubs, hammers. How many hits out of 100 are critical."},
    {"combat_new_enemy_crit", "Damage", "How often beasts and monsters crit", &Settings::enemyCrit, 0, 300, 5, "%.0f%%",
        "Enemies only. Their critical chance comes from the mod, here it is scaled. 100: as in the mod, 0: beasts never crit, 200: twice as often."},
    {"combat_new_crit_damage", "Damage", "Damage of a critical hit", &Settings::critDamage, 0, 300, 5, "+%.0f%%",
        "Slashing and crushing weapons. How much harder a critical hit is. Example at 50: 10 damage becomes 15."},
    {"combat_new_crit_piercing_damage", "Damage", "Damage of a critical hit: piercing", &Settings::critPiercingDamage, 0, 300, 5, "+%.0f%%",
        "Piercing weapons. Less than for the others because a piercing critical also goes through armour."},
    {"combat_new_pair_speed", "Damage", "Two weapons strike more often", &Settings::pairSpeed, 0, 150, 5, "+%.0f%%",
        "Heroes and enemies alike. How much faster someone with a weapon in each hand strikes than with one."},
    {"combat_new_enemy_damage", "Damage", "Damage of all enemies", &Settings::enemyDamage, 25, 300, 5, "%.0f%%",
        "All damage enemies deal with weapons, teeth and claws. Magic is not changed. 100: our balance. Example at 130: a goblin hits for 13 instead of 10."},
    {"combat_new_enemy_health", "Damage", "Toughness of all enemies", &Settings::enemyHealth, 25, 300, 5, "%.0f%%",
        "How many weapon blows enemies take. 100: our balance. Example at 150: an enemy that fell after 4 blows falls after 6. The health number above it stays the same. Magic is not changed."},
    {"combat_new_lame_speed", "Damage", "Speed with a crippled leg", &Settings::lameSpeed, 20, 100, 5, "%.0f%%",
        "Heroes and enemies alike. How much of the walk and the run is left when a leg has no health at all. In between the speed falls evenly with the leg, nobody loses the ability to run. Example at 40: half of the leg left means 70% of the speed. 100: a wounded leg does not slow anybody."},
    {"combat_new_bow_damage", "Damage", "Damage of the squad's bows and crossbows", &Settings::bowDamage, 25, 300, 5, "%.0f%%",
        "Heroes only. 100: the bow hits as hard as its card says. Below 100 it is weaker."},

    {"combat_magic_resistance", "Magic", "Elemental resistance", &Settings::resistancePower, 0, 6, .1f, "x%.1f",
        "Damage after half shield block: D * D / (D + multiplier * resistance)."},
    {"combat_rest_delay", "Magic", "Rest delay in ticks", &Settings::restDelay, 0, 900, 1, "%.0f", "Ticks after combat before rest starts."},
    {"combat_rest_radius", "Magic", "Rest radius", &Settings::restRadius, 0, 100, 1, "%.0f m", "A hostile within this distance prevents rest."},
    {"combat_magic_weaveLoss", "Magic", "Power loss per missing point", &Settings::weaveLoss, 0, 10, 1, "%.0f%%", "Power loss per missing point for heroes and enemies."},
    {"combat_magic_weaveMin", "Magic", "Minimum spell power percent", &Settings::weaveMin, 0, 100, 1, "%.0f%%", "Minimum spell power percent for heroes and enemies."},
    {"combat_magic_weaveGain", "Magic", "Power per surplus point", &Settings::weaveGain, 0, 10, .05f, "%.2f%%", "Power per surplus point for heroes and enemies."},
    {"combat_magic_weaveMax", "Magic", "Maximum spell power percent", &Settings::weaveMax, 100, 200, 1, "%.0f%%", "Maximum spell power percent for heroes and enemies."},
    {"combat_magic_speedLoss", "Magic", "Speed loss per missing point", &Settings::speedLoss, 0, 10, .05f, "%.2f%%", "Speed loss per missing point for heroes and enemies."},
    {"combat_magic_speedMin", "Magic", "Minimum reading speed percent", &Settings::speedMin, 1, 100, 1, "%.0f%%", "Minimum reading speed percent for heroes and enemies."},
    {"combat_magic_speedGain", "Magic", "Speed per surplus point", &Settings::speedGain, 0, 10, .05f, "%.2f%%", "Speed per surplus point for heroes and enemies."},
    {"combat_magic_speedMax", "Magic", "Maximum reading speed percent", &Settings::speedMax, 100, 200, 1, "%.0f%%", "Maximum reading speed percent for heroes and enemies."},
    {"combat_magic_errorRate", "Magic", "Error chance per missing point", &Settings::errorRate, 0, 10, 1, "%.0f%%", "Error chance per missing point for heroes and enemies."},
    {"combat_magic_errorMax", "Magic", "Maximum reading error chance", &Settings::errorMax, 0, 100, 1, "%.0f%%", "Maximum reading error chance for heroes and enemies."},
    {"combat_magic_arrow", "Magic", "Base arrow casting ticks", &Settings::arrowActions, 1, 300, 1, "%.0f", "Base arrow casting ticks for heroes and enemies."},
    {"combat_magic_item_penalty", "Magic", "Item enchantment penalty", &Settings::runeItemPenalty, 0, 100, 1, "%.0f%%", "Item enchantment penalty for heroes and enemies."},
    {"combat_new_armor", "Armour and wear", "Strength of armour", &Settings::armorPower, 0, 6, .1f, "x%.1f",
        "Everybody. How much the armour value counts. 0: armour does nothing, 2: usual, 4: weak blows hardly get through. Higher: armoured enemies are tougher and so are you."},
    {"combat_new_armor_crushing", "Armour and wear", "Armour against crushing blows", &Settings::crushingArmor, 0, 150, 5, "%.0f%%",
        "Everybody. Which part of the armour works against clubs and hammers. Example at 70: armour 10 counts as 7. Lower: crushing weapons are better against armour."},
    {"combat_new_armor_critical", "Armour and wear", "Piercing critical ignores armour", &Settings::critPiercingArmor, 0, 100, 5, "%.0f%%",
        "Everybody. How much of the armour a critical hit of a dagger, spear or arrow ignores. 100: it does not notice armour."},
    {"combat_new_wear_armor", "Armour and wear", "Armour wear", &Settings::armorWear, 0, 5, .1f, "x%.1f",
        "The faster armour loses durability from blows. 0: it never wears out, 2: twice as fast."},
    {"combat_new_wear_shield", "Armour and wear", "Shield wear", &Settings::shieldWear, 0, 20, .5f, "x%.1f",
        "How fast a shield loses durability when it blocks. 0: it never wears out. Higher: repairs are needed more often."},
    {"combat_new_wear_weapon", "Armour and wear", "Weapon wear", &Settings::weaponWear, 0, 1, .05f, "x%.2f",
        "How fast a weapon loses durability from its own blows. 0: it never wears out. Example: at 0.1 the starting dagger lasts about 400 blows."},

    {"combat_new_shield_light", "Shield", "Light shield weighs up to", &Settings::shieldLight, 0, 40, 1, "%.0f",
        "Shields up to this weight count as light and hinder least. Between light and heavy the penalty grows evenly."},
    {"combat_new_shield_heavy", "Shield", "Heavy shield weighs from", &Settings::shieldHeavy, 0, 40, 1, "%.0f",
        "Shields from this weight on count as heavy and hinder most."},
    {"combat_new_shield_light_dodge", "Shield", "Dodge lost with a light shield", &Settings::shieldLightDodge, 0, 30, 1, "-%.0f%%",
        "Heroes and enemies, while the shield is in hand. Higher: easier to hit, though the shield may still block."},
    {"combat_new_shield_heavy_dodge", "Shield", "Dodge lost with a heavy shield", &Settings::shieldHeavyDodge, 0, 30, 1, "-%.0f%%",
        "Heroes and enemies, while the shield is in hand. Higher: easier to hit, though the shield may still block."},
    {"combat_new_shield_light_noise", "Shield", "Noise of a light shield", &Settings::shieldLightNoise, 0, 100, 5, "+%.0f%%",
        "Heroes only, while the shield is in hand. Higher: enemies hear the hero from further away."},
    {"combat_new_shield_heavy_noise", "Shield", "Noise of a heavy shield", &Settings::shieldHeavyNoise, 0, 100, 5, "+%.0f%%",
        "Heroes only, while the shield is in hand. Higher: enemies hear the hero from further away."},

    {"combat_new_riposte", "Skills", "Tooth for a tooth: damage", &Settings::riposteDamage, 0, 200, 5, "+%.0f%%",
        "For a hero with this skill. After a parry or a block the next blow is this much harder."},
    {"combat_new_reap", "Skills", "Harvest: share for the neighbour", &Settings::reapShare, 0, 100, 5, "%.0f%%",
        "For a hero with this skill. A two-handed weapon also hurts a second enemy nearby for this share of the damage."},
    {"combat_new_bell", "Skills", "Bell: stun, seconds", &Settings::bellSeconds, 0, 10, .5f, "%.1f",
        "For a hero with this skill. How long an enemy is stunned after a crushing blow to the head."},
    {"combat_new_bell_pause", "Skills", "Bell: pause for one enemy, seconds", &Settings::bellPause, 0, 120, 5, "%.0f",
        "For a hero with this skill. How long the same enemy cannot be stunned again. Higher: rarer stuns."},
    {"combat_new_rage", "Skills", "Blood rage: speed", &Settings::rageSpeed, 0, 100, 1, "+%.0f%%",
        "For a hero with this skill. How much faster blows and spells are after a kill."},
    {"combat_new_rage_seconds", "Skills", "Blood rage: seconds", &Settings::rageSeconds, 0, 30, 1, "%.0f",
        "For a hero with this skill. How long the speed lasts after a kill."},
    {"combat_new_surgeon", "Skills", "Surgeon: deeper wounds", &Settings::surgeonDepth, 0, 200, 5, "+%.0f%%",
        "For a hero with this skill, in melee only. How much worse wounds of arms and legs are for the enemy: it runs, strikes and casts slower."},
    {"combat_new_assassin", "Skills", "Assassin: dagger from stealth", &Settings::assassinDamage, 0, 200, 5, "+%.0f%%",
        "For a hero with this skill. How much harder a dagger hits an enemy that has not noticed the hero."},
    {"combat_new_moment", "Skills", "Seize the moment: speed", &Settings::momentSpeed, 0, 100, 1, "+%.0f%%",
        "For a hero with this skill. How much faster the next action is after an enemy's glancing blow or a parry."},
    {"combat_new_weave", "Skills", "Staff master: speed", &Settings::weaveSpeed, 0, 100, 1, "+%.0f%%",
        "For a hero with this skill. How much faster staves strike with normal attacks."},
    {"combat_new_element", "Skills", "Fire, Water, Lightning: weaving", &Settings::elementSkill, 0, 50, 1, "+%.0f",
        "For a hero with one of these skills. How much is added to weaving when casting manually."},
    {"combat_new_source", "Skills", "Source: concentration", &Settings::sourceBonus, 0, 100, 1, "+%.0f%%",
        "For a hero with this skill. Increases maximum concentration only."},
    {"combat_new_hunter", "Skills", "Predator eyes: metres", &Settings::hunterRange, 0, 15, 1, "+%.0f",
        "For a hero with this skill. How many metres further the hero sees, shoots and casts."},
    {"combat_new_skin", "Skills", "Second skin: lighter armour", &Settings::skinWeight, 0, 75, 5, "-%.0f%%",
        "For a hero with this skill. How much lighter worn armour is. It also hinders dodging one step less."},
    {"combat_new_ambidexter", "Skills", "Ambidexter: mastery for a pair", &Settings::ambidexterMastery, 0, 15, 1, "+%.0f",
        "For a hero with this skill. How much extra mastery two weapons ask for. Without the skill it is 15."},
    {"combat_new_reply", "Skills", "Ambidexter: strength of the reply", &Settings::replyDamage, 0, 100, 5, "%.0f%%",
        "For a hero with this skill. After a parry the second hand strikes back at this share of its strength."},
    {"combat_new_will", "Skills", "Iron will: damage while casting", &Settings::willGuard, 0, 75, 5, "-%.0f%%",
        "For a hero with this skill. How much less damage the hero takes while casting."},
    {"combat_new_will_discount", "Skills", "Iron will: cheaper per blow", &Settings::willDiscount, 0, 50, 1, "-%.0f%%",
        "For a hero with this skill. How much cheaper the spell gets for every blow taken while casting."},
    {"combat_new_will_discount_max", "Skills", "Iron will: cheapest", &Settings::willDiscountMax, 0, 100, 5, "-%.0f%%",
        "For a hero with this skill. The blows cannot make the spell cheaper than by this much."},
    {"combat_new_ambush", "Skills", "Sword and magic: cast speed", &Settings::ambushCast, 0, 100, 1, "+%.0f%%",
        "For a hero with this skill. How much faster the next spell is after a surprise attack in melee."},

    {"loot_veins", kLootSection, "Material from veins", &Settings::veinYield, 0, 300, 10, "%.0f%%",
        "How much stone a vein gives. 100: usual, 200: twice as much, 0: veins are plain rocks as in the mod. Applies to maps you enter for the first time."},
    {"loot_norm", kLootSection, "Material from enemies, 0 = as in the mod", &Settings::lootNorm, 0, 300, 10, "%.0f%%",
        "How much material in gear and pieces a killed enemy leaves. 100: usual, 200: twice as much, 0: everything it wore, as in the mod."},
    {"loot_debt", kLootSection, "New costly item is repaid by next enemies", &Settings::lootDebt, 0, 100, 10, "%.0f%%",
        "A whole item you have not seen yet may cost more than the enemy's share. 100: the next enemies in gear give that much less, 0: the excess is a gift."},
    {"loot_quality", kLootSection, "Condition of gear from enemies", &Settings::lootQuality, 10, 100, 5, "%.0f%%",
        "Average durability of gear taken from enemies. Example: 50 gives items from 30 to 70 percent. Lower: more repairs and cheaper sales."},
    {"loot_coins", kLootSection, "Coins from bodies", &Settings::bodyCoins, 0, 100, 5, "%.0f%%",
        "Every enemy has a smallest and a largest sum of coins. 0: always the smallest, 100: always the largest, 15: a little above the smallest."},
    {"loot_dismantle", kLootSection, "Dismantling, share of the item price, 0 = as in the mod", &Settings::dismantlePrice, 0, 500, 10, "%.0f%%",
        "What a smith asks for taking an item apart. Example at 50: an item worth 200 costs 100. 0: the smiths' own prices from the mod."},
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
