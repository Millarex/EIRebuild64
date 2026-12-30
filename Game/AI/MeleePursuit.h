#pragma once

namespace MeleePursuit {
inline bool FollowReplacesAttack(int follower, int leader) {
    return leader>=0 && leader!=follower;
}
template<class Location>
struct Order {
    Location aim;
    bool run;
    void Remember(Location part, bool fast, bool skillOnSameTarget) {
        if (!skillOnSameTarget) { aim=part; run=fast; }
    }
};
template<class Unit, class Available, class Attacking>
Unit* Select(Unit* ordered, Unit* automatic, bool otherAttacker, Available available, Attacking attacking)
{
    Unit* target = ordered ? ordered : automatic;
    if (!target || !available(target)) return nullptr;
    if (!ordered && otherAttacker && !attacking(target)) return nullptr;
    return target;
}

// The way to the chosen target is closed by bodies: strike whoever is beating the
// hero and come back as soon as a place at the target opens.
enum class Detour { None, Keep, Return, Neighbour };
template<class Blocked, class Open, class InReach, class Neighbour>
Detour Surrounded(bool detoured, Blocked blocked, Open open, InReach inReach, Neighbour neighbour)
{
    if (!detoured) return blocked() && neighbour() ? Detour::Neighbour : Detour::None;
    if (open()) return Detour::Return;
    if (inReach()) return Detour::Keep;
    return neighbour() ? Detour::Neighbour : Detour::Return;
}

// How long the hero remembers where he was sent while enemies close the way.
class Patience {
    unsigned since = 0;
    bool started = false;
public:
    void Reset() { started = false; }
    // True once the fight has lasted longer than the limit, in game ticks.
    bool Over(unsigned now, float limit) {
        if (!started) { started = true; since = now; }
        return float(now - since) >= limit;
    }
};
}
