#pragma once

namespace MeleePursuit {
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
}
