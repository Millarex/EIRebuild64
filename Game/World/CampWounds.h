#pragma once
// Раны, с которыми герой вышел из полевого лагеря. Без движка, проверяется tests/unit/CampTests.cpp.

namespace CampWounds {

// Здоровье части тела после лагеря: та же доля, что до него. oldHero и newHero: полное здоровье героя
// до и после, partMax: полное здоровье этой части теперь.
inline float Carry(float hp, float oldHero, float newHero, float partMax)
{
    if (oldHero > 0 && newHero > 0) hp *= newHero / oldHero;
    return hp < 0 ? 0 : hp > partMax ? partMax : hp;
}

} // namespace CampWounds
