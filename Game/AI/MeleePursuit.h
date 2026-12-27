#pragma once

namespace MeleePursuit {
template<class Unit, class Available, class Attacking>
Unit* Select(Unit* ordered, Unit* automatic, bool otherAttacker, Available available, Attacking attacking)
{
    Unit* target = ordered ? ordered : automatic;
    if (!target || !available(target)) return nullptr;
    if (!ordered && otherAttacker && !attacking(target)) return nullptr;
    return target;
}
}
