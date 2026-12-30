#pragma once

namespace Navigation {
// Closer to the target than this nobody lines up any more: attackers go around each other and surround it.
constexpr float LineUpDistance = 7.75f;

// Behind an ally who walks and is not slower, a body waits instead of looking for a way around.
// One rule for the enemies and the party, so a pursuit runs in a line.
struct FollowWait {
    static constexpr unsigned Limit = 30; // ticks: a second at normal speed, two thirds at fast
    int ahead = -1;
    unsigned ticks = 0, last = 0;
    bool waiting = false;

    // Called on every blocked tick. A tick without a call means the body has moved on, the count starts anew.
    bool Wait(int blocker, unsigned now, bool going, float mine, float theirs) {
        if (now - last > 1) ticks = 0;
        last = now;
        ahead = blocker;
        // A tenth of the speed is not worth a detour.
        waiting = going && theirs >= mine * .9f && ticks < Limit;
        if (waiting) ++ticks;
        return waiting;
    }
    bool Waiting(unsigned now) const { return waiting && now - last <= 1; }
};

// Whether the line in front of `self` moves. `moving(id)` tells if a body walks now,
// `waitsFor(id)` whom it waits for, or -1. A line that comes back to `self` does not count.
template<class Moving, class WaitsFor>
bool LineMoves(int self, int ahead, Moving moving, WaitsFor waitsFor) {
    for (int links = 0; ahead >= 0 && ahead != self && links < 16; ++links) {
        if (moving(ahead)) return true;
        ahead = waitsFor(ahead);
    }
    return false;
}
}
