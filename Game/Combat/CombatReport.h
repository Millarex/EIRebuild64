#pragma once
#include "NewCombat.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>

// One processed blow and how it reads to the player and in the journal.
// Pure data and text: no game types, no random numbers, nothing here can change a fight.
// Texts are UTF-8 (u8 literals); ToCp1251 converts what the game itself draws.
namespace CombatReport {

enum class Outcome { Miss, Avoid, Parry, Block, Armor, Hit };
enum class Kind { Weapon, Magic, Other };
enum class Forced { None, Miss, Hit };
enum class Sign { None, Miss, Armor };
constexpr int kTypes = 7;      // RPG_NUM_ATTACK_TYPES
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
    std::string weapon; // CP1251 item name from the game data
    float weaponMin = 0, weaponMax = 0;
    bool left = false, skill = false, area = false;
    Roll roll;
    Forced forced = Forced::None;
    int hitsBefore = 0, missesBefore = 0, hitsAfter = 0, missesAfter = 0; // the series of the attacker
    int aimed = kAllParts, landed = kAllParts;
    bool called = false;
    float backstab = 1;
    // Damage. incoming = general + blocked + layers + dealt, all in the same units.
    bool detailed = false; // the parts below were measured
    float rolled = 0;      // damage of the blow before the victim's modifiers
    float multiplier = 1;
    float general = 0, blocked = 0, layers = 0;
    float dealt[kTypes] = {};
    float block = 0, parryChance = 0, overload = 1;
    bool parry = false;
    bool modern = false; // the new combat, NewCombat.h
    float blockChance = 0, armorValue = 0;
    int critical = -1;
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
        return area && other.area && attacker.id == other.attacker.id && victim.id == other.victim.id;
    }
    void Accumulate(const Strike& next) {
        general += next.general; blocked += next.blocked; layers += next.layers;
        for (int i = 0; i < kTypes; ++i) dealt[i] += next.dealt[i];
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

// Next to the cursor: "50% 15–20".
inline std::string ForecastText(float chance, float low, float high) {
    const std::string from = Number(low), to = Number(high);
    return Format("%.0f%% ", double(chance)) + (from == to ? to : from + u8"–" + to);
}

// «посильный, -35% HP»: сколько полного здоровья в среднем стоит победа.
// «опасный маг, ~60% HP»: враг колдует, число приблизительное.
inline std::string ThreatText(NewCombat::Threat threat, float lostShare, bool casts = false) {
    static const char* const words[] = {u8"слабый", u8"посильный", u8"опасный", u8"грозный", u8"смертельный"};
    std::string text = words[int(threat)];
    if (casts) text += u8" маг";
    if (threat != NewCombat::Threat::Deadly)
        text += Format(casts ? u8", ~%d%% HP" : u8", -%d%% HP", (std::max)(1, (std::min)(99, int(std::lround(lostShare * 100)))));
    return text;
}

// "75 - уворот 12 - голова 20": where the chance of the new combat comes from.
inline std::string ChanceParts(const Roll& roll, int aimed) {
    std::string text = Format("%.0f", double(roll.accuracy + roll.bonus));
    if (roll.dodge >= .5f) text += Format(u8" - уворот %.0f", double(roll.dodge));
    if (roll.place <= -.5f && aimed >= 0 && aimed < kAllParts) text += Format(" - %s %.0f", PartName(aimed), double(-roll.place));
    return text;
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
        if (strike.backstab > 1) result.full += u8", в спину";
        break;
    }
    }
    return result;
}

// Signs inside a line of the tab, the numbers of owned::CombatIcon (combat_icons.h).
// The panel draws \aI<n> as a picture in the colour of the line (CI3DScrollText).
constexpr const char* kIconMiss = "\aI0", *kIconArmor = "\aI1", *kIconCritical = "\aI2", *kIconParry = "\aI3", *kIconBlock = "\aI4";

// "30 - [armor]12 - [shield]4 = 18". Always explains a blow that did nothing.
inline std::string LogArithmetic(const Strike& strike) {
    const int a = int(std::lround(strike.Armor())), b = int(std::lround(strike.blocked));
    const float dealt = strike.Dealt();
    std::string text;
    if (a || b) {
        text = dealt > 0 && dealt < 1 ? Format("%.1f", double(a + b + dealt)) : Format("%d", a + b + int(std::lround(dealt)));
        if (a) text += Format(" - %s%d", kIconArmor, a);
        if (b) text += Format(" - %s%d", strike.parry ? kIconParry : kIconBlock, b);
        text += " = ";
    }
    return text + Number(dealt);
}

// One line of the "crossed swords" tab, without colour and line end. Every character exists in CP1251.
// brief: вид нового боя, без арифметики и слагаемых шанса. Они остаются в файле журнала.
inline std::string LogLine(const Strike& strike, bool brief) {
    const auto who = [](const Side& side) {
        return !side.name.empty() ? side.name : side.id > 0 ? std::string(u8"Неизвестный") : std::string();
    };
    std::string text = who(strike.attacker);
    if (!text.empty()) text += " > ";
    text += who(strike.victim) + ": ";
    // A script kills with damage of an astronomical size, its digits say nothing.
    const bool measured = strike.detailed && strike.Incoming() < 1e6f;
    switch (strike.outcome) {
    case Outcome::Miss:
        // Сам бросок только в файле журнала: игроку хватает шанса.
        text += strike.forced == Forced::Miss ? u8"промах после 8 попаданий" : u8"промах";
        if (strike.roll.chance >= 0) text += Format(u8" при шансе %.0f%%", double(strike.roll.chance));
        if (strike.roll.modern && !brief) text += Format(" (%s)", ChanceParts(strike.roll, strike.aimed).c_str());
        break;
    case Outcome::Avoid: text += kIconMiss; text += u8"уклонение"; break;
    case Outcome::Parry: case Outcome::Block: case Outcome::Armor:
        if (brief && measured && strike.Incoming() >= .5f) {
            text += strike.outcome == Outcome::Parry ? kIconParry : strike.outcome == Outcome::Block ? kIconBlock : kIconArmor;
            text += strike.outcome == Outcome::Parry ? u8"парировано " : strike.outcome == Outcome::Block ? u8"блок " : u8"поглощено ";
            text += Number(strike.Incoming());
        }
        else if (measured && strike.Incoming() >= .5f) {
            text += LogArithmetic(strike);
            if (strike.modern && strike.outcome == Outcome::Armor) text += u8", поглощено";
        }
        else {
            text += strike.outcome == Outcome::Parry ? kIconParry : strike.outcome == Outcome::Block ? kIconBlock : kIconArmor;
            text += u8"без урона";
        }
        break;
    case Outcome::Hit:
        if (strike.critical == 1) text += kIconCritical;
        if (brief && measured) {
            // «голова -34 HP (7/60), броня -5»: урон один, тот, что снят со здоровья.
            if (strike.landed != kAllParts) { text += PartName(strike.landed); text += strike.killed ? ", " : " "; }
            text += strike.killed ? std::string(u8"смерть")
                : Format("-%s HP (%.0f/%.0f)", Number(strike.Lost()).c_str(), double(std::ceil((std::max)(0.f, strike.hpAfter))), double(strike.hpMax));
            if (strike.Armor() >= .5f) text += Format(u8", %sброня -%.0f", kIconArmor, double(strike.Armor()));
            if (strike.blocked >= .5f) text += Format(strike.parry ? u8", %sпарировано %.0f" : u8", %sблок -%.0f", strike.parry ? kIconParry : kIconBlock, double(strike.blocked));
            if (strike.backstab > 1) text += u8", со спины";
            break;
        }
        if (measured) {
            text += LogArithmetic(strike);
            if (strike.landed != kAllParts) { text += ' '; text += PartTo(strike.landed); }
        } else text += strike.kind == Kind::Other ? u8"урон не от удара" : u8"попадание";
        if (strike.backstab > 1) text += u8" со спины";
        if (strike.killed) text += u8", смерть";
        else text += Format(u8", -%s HP (%.0f/%.0f)", Number(strike.Lost()).c_str(), double(std::ceil((std::max)(0.f, strike.hpAfter))), double(strike.hpMax));
        break;
    }
    if (strike.forced == Forced::Hit) text += u8", после серии промахов";
    if (strike.merged > 1) text += Format(u8", ударов: %u", strike.merged);
    for (int part = 0; part < kAllParts; ++part)
        if (!strike.killed && (strike.newlyLost & (1u << part))) text += Format(u8", травма: %s", PartName(part));
    return text;
}

inline const char* OutcomeKey(Outcome outcome) {
    static const char* const keys[] = {"miss", "avoid", "parry", "block", "armor", "hit"};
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
        if (s.modern) text += Format(" block_chance=%.4g armor=%.4g", double(s.blockChance), double(s.armorValue));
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
        else if (code == 0x2013) out += '-';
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
