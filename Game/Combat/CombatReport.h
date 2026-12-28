#pragma once
#include "NewCombat.h"
#include "Danger.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

// One processed blow and how it reads to the player and in the journal.
// Pure data and text: no game types, no random numbers, nothing here can change a fight.
// Texts are UTF-8 (u8 literals); ToCp1251 converts what the game itself draws.
namespace CombatReport {

enum class Outcome { Miss, Avoid, Parry, Block, Armor, Hit, Effect }; // Effect: a spell without damage, only a log line
enum class Kind { Weapon, Magic, Other };
enum class Tool { Unknown, Blade, Arrow, Spell, Armor }; // the sign between the two names
enum class Forced { None, Miss, Hit };
enum class Sign { None, Miss, Armor };
constexpr int kTypes = 7;      // RPG_NUM_ATTACK_TYPES
constexpr int kPhysical = 3;   // the first types are stopped by armour, the others by resistance
constexpr int kAllParts = 6;   // RPGHL_ALL

struct Side {
    int id = -1;
    std::string name;      // UTF-8, what the player sees
    std::string prototype; // CP1251, as stored in the game data
    bool squad = false;
    float stamina = 0, staminaMax = 0;
    unsigned lostParts = 0; // bit per body part that is out of action
};

// Everything DetermineHit used. Known only for a physical attack.
struct Roll {
    bool known = false;
    int attack = 0, defense = 0;
    float spread = 0, jitter = 0, distance = 0, weight = 0; // distance is subtracted, weight is added
    float place = 0, bonus = 0;                             // aimed body part (usually negative), skill bonus
    float score = 0;                                        // compared with defense
    float damageMin = 0, damageMax = 0;                     // the attacker's damage range after skills
    float chance = -1;                                      // percent, -1 when unknown
    bool avoided = false;
    // The new combat: chance = accuracy + bonus + place - dodge, score is the roll from 0 to 100.
    bool modern = false;
    float accuracy = 0, dodge = 0;
};

struct Strike {
    unsigned number = 0, tick = 0;
    Kind kind = Kind::Other;
    Outcome outcome = Outcome::Miss;
    Side attacker, victim;
    Tool tool = Tool::Unknown;
    bool enchant = false;   // the spell of the weapon, not cast by the attacker
    std::string note;       // UTF-8, Outcome::Effect: what the spell did
    bool friendly = false;  // Outcome::Effect: help, not harm
    std::string weapon; // CP1251 item name from the game data
    float weaponMin = 0, weaponMax = 0;
    bool left = false, skill = false, area = false;
    Roll roll;
    Forced forced = Forced::None;
    int hitsBefore = 0, missesBefore = 0, hitsAfter = 0, missesAfter = 0; // the series of the attacker
    int aimed = kAllParts, landed = kAllParts;
    bool called = false;
    float backstab = 1;
    std::string talents;    // UTF-8, умения героев, которые изменили этот удар
    // Damage. incoming = general + blocked + layers + dealt, all in the same units.
    bool detailed = false; // the parts below were measured
    float rolled = 0;      // damage of the blow before the victim's modifiers
    float multiplier = 1;
    float general = 0, blocked = 0, layers = 0;
    float dealt[kTypes] = {};
    float share[kTypes] = {};    // of the damage types in the blow
    float incoming[kTypes] = {}; // the same in damage, all zero when only the total was measured
    float warded = 0;            // the part of layers stopped by resistance, not by armour
    float health = 1;            // health lost for one point of dealt: a head costs more than a body
    float block = 0, parryChance = 0, overload = 1;
    bool parry = false;
    bool modern = false; // the new combat, NewCombat.h
    float blockChance = 0, armorValue = 0;
    int critical = -1;
    bool glance = false; // the blow slid: part of its strength, never critical
    float hpBefore = 0, hpAfter = 0, hpMax = 0;
    bool killed = false;
    unsigned newlyLost = 0; // body parts this blow put out of action
    unsigned merged = 1;    // area damage: how many ticks are summed here

    float Dealt() const { float sum = 0; for (float part : dealt) sum += part; return sum; }
    float Armor() const { return general + layers; }
    float Incoming() const { return Armor() + blocked + Dealt(); }
    float Lost() const { return (std::max)(0.f, hpBefore - hpAfter); }
    bool Squad() const { return attacker.squad || victim.squad; }
    // What to show over the head besides the number and the icons the game has itself:
    // it draws crossed swords for a parry and a shield whenever a block took part.
    Sign Overhead() const {
        if (!Squad()) return Sign::None;
        if (outcome == Outcome::Miss) return Sign::Miss;
        const bool shield = !area && (parry || block > .01f);
        return outcome == Outcome::Armor && !shield && Incoming() >= .05f ? Sign::Armor : Sign::None;
    }
    // Fire on the ground and similar effects strike many times a second.
    bool SameSource(const Strike& other) const {
        return area && other.area && enchant == other.enchant && attacker.id == other.attacker.id && victim.id == other.victim.id;
    }
    void Accumulate(const Strike& next) {
        general += next.general; blocked += next.blocked; layers += next.layers;
        warded += next.warded;
        for (int i = 0; i < kTypes; ++i) { dealt[i] += next.dealt[i]; incoming[i] += next.incoming[i]; }
        hpAfter = next.hpAfter; hpMax = next.hpMax; killed = killed || next.killed;
        newlyLost |= next.newlyLost; merged += next.merged;
        if (next.outcome == Outcome::Hit) outcome = Outcome::Hit;
    }
};

// What stopped a blow that did reach the target but did no damage.
inline Outcome Stopped(const Strike& strike) {
    if (strike.parry) return Outcome::Parry;
    return strike.blocked > 0 && strike.blocked >= strike.Armor() ? Outcome::Block : Outcome::Armor;
}

inline std::string Format(const char* format, ...) {
    char text[512];
    va_list args; va_start(args, format);
    const int length = std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return length > 0 ? std::string(text) : std::string();
}
// Whole numbers read faster in a fight; a small but real value must not look like zero.
inline std::string Number(float value) {
    return value > 0 && value < 1 ? Format("%.1f", (std::max)(.1f, value)) : Format("%.0f", value);
}

// "в голову". Animals keep their front legs in the hand slots, so the wording fits both.
inline const char* PartTo(int part) {
    static const char* const names[] = {u8"в голову", u8"в тело", u8"в левую руку", u8"в правую руку",
        u8"в левую ногу", u8"в правую ногу"};
    return part >= 0 && part < kAllParts ? names[part] : "";
}
inline const char* PartName(int part) {
    static const char* const names[] = {u8"голова", u8"тело", u8"левая рука", u8"правая рука",
        u8"левая нога", u8"правая нога"};
    return part >= 0 && part < kAllParts ? names[part] : "";
}

// "30 – броня 12 – блок 4 = 14 в голову". Without protection only the result is left.
// The parts are rounded so that the visible arithmetic adds up.
inline std::string Arithmetic(const Strike& strike, bool ascii) {
    const char* minus = ascii ? "-" : u8"–";
    const float dealt = strike.Dealt(), armor = strike.Armor(), blocked = strike.blocked;
    std::string text;
    if (armor >= .5f || blocked >= .5f) {
        const int a = int(std::lround(armor)), b = int(std::lround(blocked)), d = int(std::lround(dealt));
        text = dealt > 0 && dealt < 1 ? Format("%.1f", double(a + b + dealt)) : Format("%d", a + b + d);
        if (a) text += Format(u8" %s броня %d", minus, a);
        if (b) text += Format(strike.parry ? u8" %s парировано %d" : u8" %s блок %d", minus, b);
        text += " = ";
    }
    text += Number(dealt);
    if (strike.landed != kAllParts) { text += ' '; text += PartTo(strike.landed); }
    return text;
}

// "15–20", or one number when both ends look the same.
inline std::string Range(float low, float high) {
    const std::string from = Number(low), to = Number(high);
    return from == to ? to : from + u8"–" + to;
}
// Next to the cursor: "50% 15–20".
inline std::string ForecastText(float chance, float low, float high) {
    return Format("%.0f%% ", double(chance)) + Range(low, high);
}

// «Опасность: высокая». Числа здесь нет намеренно: слово не обещает исход боя.
constexpr const char* kCasts = u8"колдует";
// casts: у врага есть хоть одно заклинание.
inline std::string ThreatText(NewCombat::Threat threat, bool casts = false) {
    static const char* const words[] = {u8"низкая", u8"средняя", u8"высокая", u8"очень высокая", u8"смертельная"};
    return std::string(u8"Опасность: ") + words[int(threat)] + (casts ? std::string(", ") + kCasts : std::string());
}

// Картинки типов урона, которые есть в самом шрифте игры. ToCp1251 знает их коды.
// Порядок ERPGAttackTypes: колющий, рубящий, дробящий, огонь, кислота, молния.
constexpr const char* kTypeSigns[kTypes] = {u8"\u2020", u8"\u2021", u8"\u2022", u8"\u00B5", u8"\u00B6", u8"\u00B7", ""};
constexpr const char* kWardSign = u8"\u2026"; // сопротивление

// Строки окна юнита, одни и те же для своих и чужих.
// Урон бывает смешанным: змея колет и жжёт кислотой.
inline std::string DamageLine(const NewCombat::Strike& blow) {
    std::string damage;
    for (int type = 0; type < NewCombat::DamageTypeCount; ++type)
        if (blow.share[type] > 0)
            damage += (damage.empty() ? "" : " + ") + std::string(kTypeSigns[type]) +
                Range(blow.damage.low * blow.share[type], blow.damage.high * blow.share[type]);
    return u8"Урон: " + (damage.empty() ? std::string("0") : damage);
}
inline std::string CriticalLine(const NewCombat::Settings& rules, const NewCombat::Strike& blow) {
    const float power = NewCombat::DamageMultiplier(rules, blow, true, false);
    return Format(u8"Крит %.0f%%: ", double(blow.critChance)) + Range(blow.damage.low * power, blow.damage.high * power);
}
// По три типа в строке: оружие, потом магия.
inline std::string ArmorLine(const float* armor, int first) {
    std::string line = u8"Броня: ";
    for (int type = first; type < first + 3; ++type)
        line += (type > first ? "|" : "") + std::string(kTypeSigns[type]) + Format("%d", int(armor[type]));
    return line;
}

struct Caption {
    std::string brief, full; // UTF-8; an empty text is not drawn
};
// Damage itself already flies up as a number, the caption tells why it is that number.
inline Caption Describe(const Strike& strike) {
    Caption result;
    switch (strike.outcome) {
    case Outcome::Miss:
        result.brief = result.full = u8"промах";
        if (strike.forced == Forced::Miss) result.full += u8" (серия)";
        else if (strike.roll.modern) result.full += Format(u8", шанс %.0f%%", double(strike.roll.chance));
        else if (strike.roll.known) result.full += Format(" %.0f < %d", double(std::floor(strike.roll.score)), strike.roll.defense);
        break;
    case Outcome::Avoid: result.brief = result.full = u8"уклонение"; break;
    case Outcome::Effect: break;
    case Outcome::Parry:
        result.brief = result.full = u8"парирование";
        if (strike.blocked >= .5f) result.full += Format(u8" –%s", Number(strike.blocked).c_str());
        break;
    case Outcome::Block:
        result.brief = result.full = u8"блок";
        if (strike.detailed) result.full += Format(u8" –%s", Number(strike.Incoming()).c_str());
        break;
    case Outcome::Armor:
        if (strike.Incoming() < .05f) { result.brief = result.full = u8"без урона"; break; }
        result.brief = strike.modern ? u8"поглощено" : u8"броня";
        result.full = strike.modern ? u8"поглощено" : strike.kind == Kind::Magic ? u8"защита от магии" : u8"броня";
        if (strike.detailed) result.full += Format(u8" –%s", Number(strike.Incoming()).c_str());
        break;
    case Outcome::Hit: {
        if (strike.critical == 1) { result.brief = u8"крит"; result.full = u8"крит: "; }
        const float saved = strike.Armor() + strike.blocked;
        if (strike.detailed && saved >= .5f) {
            if (!result.brief.empty()) result.brief += ", ";
            result.brief += Format(strike.blocked > strike.Armor() ? u8"блок –%s" : u8"броня –%s", Number(saved).c_str());
        }
        if (strike.detailed) result.full += Arithmetic(strike, false);
        else result.full = result.brief;
        if (strike.glance) result.full += u8", скользящий";
        if (strike.backstab > 1) result.full += u8", внезапная атака";
        break;
    }
    }
    return result;
}

// What a spell without damage did, for Strike::note.
inline std::string HarmNote(const char* name, float seconds) {
    return seconds >= .5f ? Format(u8"%s %.0f сек", name, double(seconds)) : std::string(name);
}
inline std::string HealNote(float restored, float now, float maximum) {
    return Format(u8"лечение +%s HP (%.0f/%.0f)", Number(restored).c_str(), double(std::ceil(now)), double(maximum));
}

// Чтение заклинания: началось и не дочитано, по любой причине.
inline std::string ReadingNote(const std::string& spell) { return u8"читает: " + spell; }
inline std::string BrokenNote(const std::string& spell) { return u8"чтение прервано: " + spell; }

// Что на бойце: оружие в руках и надетые вещи, имена в UTF-8.
struct Outfit {
    std::string weapon; // пусто: безоружен
    std::vector<std::string> worn;
};
// Пустая строка: ничего не сменилось.
inline std::string WeaponNote(const Outfit& before, const Outfit& now) {
    if (before.weapon == now.weapon) return {};
    const auto name = [](const std::string& weapon) { return weapon.empty() ? std::string(u8"ничего") : weapon; };
    return u8"в руках: " + name(now.weapon) + u8", до этого: " + name(before.weapon);
}
inline std::string ArmorNote(const Outfit& before, const Outfit& now) {
    const auto extra = [](const std::vector<std::string>& from, std::vector<std::string> without) {
        std::string names;
        for (const auto& item : from) {
            const auto same = std::find(without.begin(), without.end(), item);
            if (same != without.end()) without.erase(same);
            else names += (names.empty() ? "" : ", ") + item;
        }
        return names;
    };
    const std::string on = extra(now.worn, before.worn), off = extra(before.worn, now.worn);
    std::string text = on.empty() ? on : u8"надето: " + on;
    if (!off.empty()) text += (text.empty() ? u8"снято: " : u8"; снято: ") + off;
    return text;
}

// Signs inside a line of the tab, the numbers of owned::CombatIcon (combat_icons.h) counted from the character '0'.
// The panel draws \aI<n> as a picture in the colour of the line (CI3DScrollText).
constexpr const char* kIconMiss = "\aI0", *kIconArmor = "\aI1", *kIconCritical = "\aI2", *kIconParry = "\aI3", *kIconBlock = "\aI4";
constexpr const char* kIconBlade = "\aI5", *kIconLeftBlade = "\aI6", *kIconArrow = "\aI7", *kIconSpell = "\aI8";
constexpr const char* kIconBack = "\aI9", *kIconIndent = "\aI:";
constexpr char kFirstPartIcon = ';'; // seven little men, one for every body part and the last for the whole body
// Marks for the panel text: the number of a critical blow is golden. CombatCaptions::Log turns them into colours.
constexpr char kGold = '\x01', kPlain = '\x02';

inline const char* ToolIcon(const Strike& strike) {
    switch (strike.tool) {
    case Tool::Arrow: return kIconArrow;
    case Tool::Spell: return kIconSpell;
    case Tool::Armor: return kIconArmor;
    case Tool::Blade: return strike.left ? kIconLeftBlade : kIconBlade;
    default: return strike.kind == Kind::Weapon ? strike.left ? kIconLeftBlade : kIconBlade : kIconSpell;
    }
}

// "[back][crit][pierce]30 - [armor]4 [man]x1.3 = -34 HP (56/90)". The incoming number takes the rounding.
inline std::string Formula(const Strike& strike) {
    float in[kTypes] = {}, total = 0;
    int main = 0;
    for (int i = 0; i < kTypes; ++i) total += strike.incoming[i];
    for (int i = 0; i < kTypes; ++i) {
        in[i] = total > 0 ? strike.incoming[i] : strike.Incoming() * strike.share[i];
        if (in[i] > in[main]) main = i;
    }
    const float ward = strike.modern ? strike.warded : main >= kPhysical && main < kTypes - 1 ? strike.Armor() : 0;
    const int warded = int(std::lround(ward)), armor = int(std::lround(strike.Armor() - ward)), blocked = int(std::lround(strike.blocked));
    const float dealt = strike.Dealt();
    const bool fraction = dealt > 0 && dealt < 1;
    float rest = float(warded + armor + blocked) + (fraction ? dealt : std::round(dealt));

    std::string text;
    if (strike.critical == 1 || strike.backstab > 1) text += kGold;
    if (strike.backstab > 1) text += kIconBack;
    if (strike.critical == 1) text += kIconCritical;
    if (strike.glance) text += kIconMiss;
    std::string others;
    for (int i = 0; i < kTypes; ++i) {
        const float value = std::round(in[i]);
        if (i == main || value < 1 || value > rest) continue;
        others += Format(" + %s%.0f", kTypeSigns[i], double(value));
        rest -= value;
    }
    text += kTypeSigns[main] + Format(fraction ? "%.1f" : "%.0f", double(rest)) + others;
    if (strike.critical == 1 || strike.backstab > 1) text += kPlain;
    if (blocked) text += Format(" - %s%d", strike.parry ? kIconParry : kIconBlock, blocked);
    if (armor) text += Format(" - %s%d", kIconArmor, armor);
    if (warded) text += Format(" - %s%d", kWardSign, warded);
    if (strike.outcome != Outcome::Hit) return text + " = 0";
    text += std::string(" \aI") + char(kFirstPartIcon + (std::max)(0, (std::min)(strike.landed, kAllParts)));
    if (std::fabs(strike.health - 1) >= .05f) text += Format("x%.1f", double(strike.health));
    return text + " = ";
}

// One line of the "crossed swords" tab, without colour and line end. Every character exists in CP1251.
// follows: the spell of the weapon right after its blow, the names are in the line above.
inline std::string LogLine(const Strike& strike, bool follows = false) {
    const auto who = [](const Side& side) {
        return !side.name.empty() ? side.name : side.id > 0 ? std::string(u8"Неизвестный") : std::string();
    };
    // A script kills with damage of an astronomical size, its digits say nothing.
    const bool measured = strike.detailed && strike.Incoming() < 1e6f;
    std::string text;
    if (strike.enchant) text += std::string(kIconIndent) + ' ';
    if (!follows) {
        // A spell cast on oneself needs one name.
        const std::string attacker = strike.attacker.id != strike.victim.id ? who(strike.attacker) : std::string();
        if (!attacker.empty()) text += attacker + ' ';
        if (!attacker.empty() || measured || strike.outcome == Outcome::Effect) text += std::string(ToolIcon(strike)) + ' ';
        text += who(strike.victim) + ": ";
    } else text += std::string(ToolIcon(strike)) + ' ';
    switch (strike.outcome) {
    case Outcome::Miss:
        // Сам бросок только в файле журнала: игроку хватает шанса.
        text += kIconMiss;
        text += strike.roll.chance >= 0 ? Format(u8" шанс %.0f%%", double(strike.roll.chance)) : std::string(u8" промах");
        if (strike.forced == Forced::Miss) text += u8", после 8 попаданий";
        break;
    case Outcome::Avoid: text += kIconMiss; text += u8" уклонение"; break;
    case Outcome::Effect: text += strike.note; break;
    case Outcome::Parry: case Outcome::Block: case Outcome::Armor:
        if (measured && strike.Incoming() >= .5f) text += Formula(strike);
        else {
            text += strike.outcome == Outcome::Parry ? kIconParry : strike.outcome == Outcome::Block ? kIconBlock : kIconArmor;
            text += u8" без урона";
        }
        break;
    case Outcome::Hit:
        if (measured) text += Formula(strike);
        else text += strike.kind == Kind::Other && strike.talents.empty() ? u8"урон не от удара, " : "";
        text += strike.killed ? std::string(u8"смерть")
            : Format("-%s HP (%.0f/%.0f)", Number(strike.Lost()).c_str(), double(std::ceil((std::max)(0.f, strike.hpAfter))), double(strike.hpMax));
        break;
    }
    if (strike.forced == Forced::Hit) text += u8", после серии промахов";
    if (strike.glance) text += u8", скользящий";
    if (strike.merged > 1) text += Format(u8", ударов: %u", strike.merged);
    if (!strike.talents.empty()) text += ", " + strike.talents;
    for (int part = 0; part < kAllParts; ++part)
        if (!strike.killed && (strike.newlyLost & (1u << part))) text += part < 2 ? Format(u8", травма: %s", PartName(part)) : part < 4 ? u8", рука травмирована" : u8", нога травмирована";
    return text;
}

inline const char* OutcomeKey(Outcome outcome) {
    static const char* const keys[] = {"miss", "avoid", "parry", "block", "armor", "hit", "effect"};
    return keys[int(outcome)];
}
// Fields of one COMBAT/strike journal line. quote is GameJournal::Quote (CP1251 in, UTF-8 out).
template <class Quote> std::string JournalLine(const Strike& s, Quote quote) {
    static const char* const parts[] = {"head", "body", "lhand", "rhand", "lleg", "rleg", "all"};
    static const char* const types[kTypes] = {"pierce", "slash", "crush", "thermal", "chemical", "electric", "general"};
    static const char* const kinds[] = {"weapon", "magic", "other"};
    static const char* const force[] = {"none", "miss", "hit"};
    const auto part = [&](int value) { return parts[(std::max)(0, (std::min)(value, kAllParts))]; };
    std::string text = Format("n=%u tick=%u attacker=%d", s.number, s.tick, s.attacker.id);
    text += " attacker_prototype=" + quote(s.attacker.prototype.c_str());
    text += Format(" attacker_squad=%d target=%d", s.attacker.squad ? 1 : 0, s.victim.id);
    text += " target_prototype=" + quote(s.victim.prototype.c_str());
    text += Format(" target_squad=%d kind=%s outcome=%s", s.victim.squad ? 1 : 0, kinds[int(s.kind)], OutcomeKey(s.outcome));
    if (s.kind == Kind::Weapon)
        text += " weapon=" + quote(s.weapon.c_str()) + Format(" hand=%s weapon_damage=%.4g..%.4g", s.left ? "left" : "right", double(s.weaponMin), double(s.weaponMax));
    if (s.enchant) text += " enchant=1";
    text += Format(" skill=%d area=%d aimed=%s landed=%s called=%d backstab=%.4g", s.skill ? 1 : 0, s.area ? 1 : 0,
        part(s.aimed), part(s.landed), s.called ? 1 : 0, double(s.backstab));
    text += Format(" model=%s", s.modern || s.roll.modern ? "new" : "old");
    if (s.roll.modern)
        text += Format(" accuracy=%.4g bonus=%.4g dodge=%.4g place=%.4g chance=%.4g dice=%.4g", double(s.roll.accuracy), double(s.roll.bonus),
            double(s.roll.dodge), double(s.roll.place), double(s.roll.chance), double(s.roll.score));
    else if (s.roll.known)
        text += Format(" attack=%d spread=%.4g jitter=%.4g distance=%.4g weight=%.4g place=%.4g bonus=%.4g score=%.5g defense=%d chance=%.4g",
            s.roll.attack, double(s.roll.spread), double(s.roll.jitter), double(-s.roll.distance), double(s.roll.weight),
            double(s.roll.place), double(s.roll.bonus), double(s.roll.score), s.roll.defense, double(s.roll.chance)) +
            Format(" attack_damage=%.4g..%.4g", double(s.roll.damageMin), double(s.roll.damageMax));
    text += Format(" series_hits=%d>%d series_misses=%d>%d forced=%s", s.hitsBefore, s.hitsAfter, s.missesBefore, s.missesAfter, force[int(s.forced)]);
    text += Format(" rolled=%.5g", double(s.rolled));
    if (s.detailed) {
        text += Format(" multiplier=%.4g incoming=%.5g general=%.5g blocked=%.5g layers=%.5g dealt=%.5g block=%.4g parry=%d parry_chance=%.4g overload=%.4g",
            double(s.multiplier), double(s.Incoming()), double(s.general), double(s.blocked), double(s.layers), double(s.Dealt()),
            double(s.block), s.parry ? 1 : 0, double(s.parryChance), double(s.overload));
        if (s.modern) text += Format(" glance=%d block_chance=%.4g armor=%.4g warded=%.4g health=%.4g", s.glance ? 1 : 0, double(s.blockChance), double(s.armorValue), double(s.warded), double(s.health));
        for (int i = 0; i < kTypes; ++i) if (s.dealt[i] > 0) text += Format(" %s=%.5g", types[i], double(s.dealt[i]));
    }
    text += Format(" critical=%d hp=%.5g>%.5g/%.5g", s.critical, double(s.hpBefore), double(s.hpAfter), double(s.hpMax));
    text += Format(" target_stamina=%.4g/%.4g attacker_stamina=%.4g/%.4g target_lost=%02x attacker_lost=%02x newly_lost=%02x killed=%d",
        double(s.victim.stamina), double(s.victim.staminaMax), double(s.attacker.stamina), double(s.attacker.staminaMax),
        s.victim.lostParts, s.attacker.lostParts, s.newlyLost, s.killed ? 1 : 0);
    return text;
}

// Enough of CP1251 for the texts above and for unit names: ASCII, Cyrillic and a few signs.
inline std::string ToCp1251(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        const int extra = lead < 0x80 ? 0 : lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3;
        unsigned code = extra == 0 ? lead : lead & (0x3Fu >> extra);
        for (int k = 1; k <= extra && i + k < text.size(); ++k) code = code << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
        i += std::size_t(extra) + 1;
        if (code < 0x80) out += char(code);
        else if (code >= 0x410 && code <= 0x44F) out += char(static_cast<unsigned char>(code - 0x410 + 0xC0));
        else if (code == 0x401) out += char(static_cast<unsigned char>(0xA8));
        else if (code == 0x451) out += char(static_cast<unsigned char>(0xB8));
        else if (code == 0xAB || code == 0xBB) out += char(static_cast<unsigned char>(code)); // кавычки
        else if (code == 0x2013) out += '-';
        // Places of the game font that hold pictures: damage types and the resistance star.
        else if (code >= 0x2020 && code <= 0x2022) out += char(static_cast<unsigned char>(code == 0x2020 ? 0x86 : code == 0x2021 ? 0x87 : 0x95));
        else if (code >= 0xB5 && code <= 0xB7) out += char(static_cast<unsigned char>(code));
        else if (code == 0x2026) out += char(static_cast<unsigned char>(0x85));
        else out += '?';
    }
    return out;
}
inline std::string FromCp1251(const char* text) {
    std::string out;
    for (; text && *text; ++text) {
        const unsigned char c = static_cast<unsigned char>(*text);
        unsigned code = c < 0x80 ? c : c >= 0xC0 ? 0x410u + (c - 0xC0u) : c == 0xA8 ? 0x401u : c == 0xB8 ? 0x451u : unsigned('?');
        if (code < 0x20) continue; // colour codes and line ends do not belong in a name
        if (code < 0x80) out += char(code);
        else { out += char(0xC0 | (code >> 6)); out += char(0x80 | (code & 0x3F)); }
    }
    return out;
}

} // namespace CombatReport
