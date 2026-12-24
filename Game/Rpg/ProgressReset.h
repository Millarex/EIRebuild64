#pragma once
#include <iterator>

// Сброс прокачки в лагере. Без движка, проверяется тестами: tests/unit/CampTests.cpp.
namespace ModProgression {
// Навыки и умения как у нового героя, потраченный на них опыт снова свободен.
// Полученный опыт, долг опыта и характеристики не меняются. Возвращает освобождённый опыт.
template <class Stats> float Reset(Stats& stats, const Stats& initial)
{
    for (std::size_t i = 0; i < std::size(stats.cAutoSkills); ++i)
        if (stats.cAutoSkills[i] > initial.cAutoSkills[i]) stats.cAutoSkills[i] = initial.cAutoSkills[i];
    for (std::size_t i = 0; i < std::size(stats.cManualSkills); ++i)
        if (stats.cManualSkills[i] > initial.cManualSkills[i]) stats.cManualSkills[i] = initial.cManualSkills[i];
    for (std::size_t i = 0; i < std::size(stats.cPerks); ++i) stats.cPerks[i] = initial.cPerks[i];
    const float returned = stats.fSpentExp - initial.fSpentExp;
    stats.fSpentExp = initial.fSpentExp;
    return returned;
}

// Десятая часть возвращённого опыта, но не меньше сотни: цена растёт вместе с героем.
inline int ResetPrice(float returned) { return returned < 1 ? 0 : returned < 1000 ? 100 : int(returned * .1f); }
}
