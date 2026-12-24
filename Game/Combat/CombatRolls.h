#pragma once
#include "CombatReport.h"
#include <cstddef>
#include <deque>

// A roll waits here between DetermineHit and the delivery of the blow: normally a moment,
// for a weapon skill or an arrow a few seconds. Pure logic, covered by tests/unit/CombatReportTests.cpp.
namespace CombatRolls {

class List {
    struct Entry {
        int attacker = 0, victim = 0;
        unsigned tick = 0;
        CombatReport::Roll roll;
        bool taken = false;
        int aimed = 0;     // of the blow that took the roll
        float damage = 0;
    };
    std::deque<Entry> entries;
public:
    static constexpr std::size_t kMaximum = 256;
    static constexpr unsigned kTicks = 90;

    std::size_t Size() const { return entries.size(); }
    void Add(int attacker, int victim, unsigned tick, const CombatReport::Roll& roll) {
        while (!entries.empty() && (entries.size() >= kMaximum || tick - entries.front().tick > kTicks)) entries.pop_front();
        entries.push_back({attacker, victim, tick, roll});
    }
    // The newest roll of this pair. A second arrow is a copy of the first one with the same roll and
    // the same damage, so a weapon blow without a roll of its own shares that of its twin.
    const CombatReport::Roll* Take(int attacker, int victim, unsigned tick, int aimed, float damage, bool weapon) {
        const auto find = [&](auto match) -> Entry* {
            for (auto it = entries.rbegin(); it != entries.rend(); ++it)
                if (it->attacker == attacker && it->victim == victim && tick - it->tick <= kTicks && match(*it)) return &*it;
            return nullptr;
        };
        if (Entry* fresh = find([](const Entry& entry) { return !entry.taken; })) {
            fresh->taken = true; fresh->aimed = aimed; fresh->damage = damage;
            return &fresh->roll;
        }
        if (!weapon) return nullptr;
        Entry* twin = find([&](const Entry& entry) { return entry.aimed == aimed && entry.damage == damage; });
        return twin ? &twin->roll : nullptr;
    }
};

} // namespace CombatRolls
