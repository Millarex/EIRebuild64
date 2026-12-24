#pragma once
#include "CombatReport.h"
#include "NewCombatSettings.h"
#include <cstdint>
#include <list>
#include <vector>

// Which captions are over whose head right now. Keeps crowds readable: repeated results
// of one target become "промах x3", ticks of an area spell add up, and both a unit and
// the screen have a limit. Placing texts next to each other is the renderer's job
// (combat_caption_layout.h). Pure logic, covered by tests/unit/CombatReportTests.cpp.
namespace CombatCaptions {

constexpr std::uint32_t kLife = 2600;      // ms of game time on the screen
constexpr std::uint32_t kMergeWindow = 900;
constexpr std::size_t kPerUnit = 4, kTotal = 24;

struct Item {
    CombatReport::Strike strike;
    CombatReport::Caption text;
    unsigned count = 1;
    std::uint32_t born = 0, touched = 0;
    std::uint64_t order = 0; // stays with the caption, so its place in the stack is stable
};

class List {
    std::list<Item> items;
    std::uint64_t next = 0;

    static bool Repeats(const Item& item, const CombatReport::Strike& strike) {
        return strike.outcome != CombatReport::Outcome::Hit && item.strike.outcome == strike.outcome &&
            item.strike.victim.id == strike.victim.id && !strike.area && !item.strike.area;
    }
public:
    const std::list<Item>& Items() const { return items; }
    void Clear() { items.clear(); }
    void Expire(std::uint32_t now) {
        // Signed distance: a loaded save can move the game clock back.
        items.remove_if([now](const Item& item) {
            const auto age = std::int32_t(now - item.touched);
            return age < 0 || age > std::int32_t(kLife);
        });
    }
    void Add(const CombatReport::Strike& strike, std::uint32_t now) {
        Expire(now);
        if (!strike.Squad() || strike.outcome == CombatReport::Outcome::Effect) return; // other fights keep the plain numbers
        for (auto& item : items) {
            if (now - item.touched > kMergeWindow) continue;
            if (item.strike.SameSource(strike)) {
                item.strike.Accumulate(strike); item.text = Describe(item.strike); item.touched = now;
                return;
            }
            if (Repeats(item, strike)) { ++item.count; item.strike = strike; item.text = Describe(strike); item.touched = now; return; }
        }
        Item item; item.strike = strike; item.text = Describe(strike);
        if (item.text.full.empty()) return;
        item.born = item.touched = now; item.order = next++;
        std::size_t onUnit = 0;
        for (const auto& other : items) onUnit += other.strike.victim.id == strike.victim.id;
        if (onUnit >= kPerUnit) RemoveOldest([&](const Item& other) { return other.strike.victim.id == strike.victim.id; });
        // A full screen first loses blows that did nothing.
        if (items.size() >= kTotal && !RemoveOldest([](const Item& other) { return other.strike.outcome != CombatReport::Outcome::Hit; }))
            RemoveOldest([](const Item&) { return true; });
        items.push_back(std::move(item));
    }
    static std::string Text(const Item& item, bool full) {
        if (item.count > 1) return item.text.brief + CombatReport::Format(u8" x%u", item.count);
        return full ? item.text.full : item.text.brief;
    }
private:
    template <class Match> bool RemoveOldest(Match match) {
        for (auto it = items.begin(); it != items.end(); ++it) if (match(*it)) { items.erase(it); return true; }
        return false;
    }
};

// Text of the "crossed swords" tab: the last blows of the squad, oldest first.
class Log {
    std::string text;      // CP1251 with the game's colour codes
    std::size_t lines = 0;
    std::uint32_t revision = 0, trims = 0;
    CombatReport::Strike pending; // area damage still adding up
    std::uint32_t since = 0;
    bool waiting = false;

    int lastAttacker = -1, lastVictim = -1; // names of the last line

    static const char* Colour(const CombatReport::Strike& strike) {
        const bool effect = strike.outcome == CombatReport::Outcome::Effect;
        if (!effect && strike.outcome != CombatReport::Outcome::Hit) return "\aC\xA8\xA8\xA8";
        return strike.victim.squad && !(effect && strike.friendly) ? "\aC\xFF\x84\x68" : "\aC\x9A\xDC\x82";
    }
    void Write(const CombatReport::Strike& strike) {
        // The spell of a weapon needs no names right under its blow. After somebody else's line it does.
        const bool follows = strike.enchant && strike.attacker.id == lastAttacker && strike.victim.id == lastVictim;
        lastAttacker = strike.attacker.id; lastVictim = strike.victim.id;
        const char* colour = Colour(strike);
        text += colour;
        for (const char c : CombatReport::ToCp1251(LogLine(strike, follows))) {
            if (c == CombatReport::kGold) text += "\aC\xFF\xD6\x54";
            else if (c == CombatReport::kPlain) text += colour;
            else text += c;
        }
        text += '\n';
        ++lines; ++revision;
        if (lines <= kMaximum) return;
        // Trim in large steps: every trim makes the panel lay out the whole text again.
        std::size_t cut = 0;
        for (std::size_t i = 0; i < kMaximum / 2; ++i) cut = text.find('\n', cut) + 1;
        text.erase(0, cut); lines -= kMaximum / 2; ++trims;
    }
public:
    static constexpr std::size_t kMaximum = 200;
    static constexpr std::uint32_t kAreaWindow = 1000;
    void Add(const CombatReport::Strike& strike, std::uint32_t now) {
        if (!strike.Squad()) return;
        Update(now);
        if (waiting && pending.SameSource(strike)) { pending.Accumulate(strike); return; }
        Finish();
        if (strike.area) { pending = strike; since = now; waiting = true; }
        else Write(strike);
    }
    void Update(std::uint32_t now) { if (waiting && now - since >= kAreaWindow) Finish(); }
    void Finish() { if (waiting) { waiting = false; Write(pending); } }
    void Clear() { text.clear(); lines = 0; lastAttacker = lastVictim = -1; waiting = false; ++revision; ++trims; }
    const std::string& Text() const { return text; }
    std::size_t Lines() const { return lines; }
    // Revision changes with every line, Trims when the beginning of the text went away.
    std::uint32_t Revision() const { return revision; }
    std::uint32_t Trims() const { return trims; }
};

} // namespace CombatCaptions
