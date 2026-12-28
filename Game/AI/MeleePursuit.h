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
}
