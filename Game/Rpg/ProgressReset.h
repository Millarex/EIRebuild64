#pragma once
#include <array>
#include <iterator>
#include <limits>
#include <string>
#include "Talents.h"

// Сброс прокачки в лагере. Без движка, проверяется тестами: tests/unit/CampTests.cpp.
namespace ModProgression {
// Навыки и умения как у нового героя, потраченный на них опыт снова свободен.
// Полученный опыт, долг опыта и характеристики не меняются, кроме +1 от специализаций. Возвращает освобождённый опыт.
template <class Stats> float Reset(Stats& stats, const Stats& initial)
{
    for (std::size_t i = 0; i < std::size(stats.cAutoSkills); ++i)
        if (stats.cAutoSkills[i] > initial.cAutoSkills[i]) stats.cAutoSkills[i] = initial.cAutoSkills[i];
    for (std::size_t i = 0; i < std::size(stats.cManualSkills); ++i)
        if (stats.cManualSkills[i] > initial.cManualSkills[i]) stats.cManualSkills[i] = initial.cManualSkills[i];
    for (std::size_t i = 0; i < std::size(stats.cPerks); ++i) stats.cPerks[i] = initial.cPerks[i];
    Talents::Assign(stats, initial.cTalents);
    const float returned = stats.fSpentExp - initial.fSpentExp;
    stats.fSpentExp = initial.fSpentExp;
    return returned;
}

// Десятая часть возвращённого опыта, но не меньше сотни: цена растёт вместе с героем.
inline int ResetPrice(float returned) { return returned < 1 ? 0 : returned < 1000 ? 100 : int(returned * .1f); }

// Что предлагает значок сброса. price == 0: сбрасывать нечего или сброс уже ждёт подтверждения (pending).
struct ResetOffer {
    int price = 0, returned = 0, pending = 0;
};

// Длинные числа не помещаются в строку под картой навыков: 12.3к, 960к, 1.2м. Округление вниз: лишнего не обещаем.
inline std::string ShortNumber(int value)
{
    const auto tenths = [](int whole, int part) { return std::to_string(whole) + (part ? "." + std::to_string(part) : ""); };
    if (value < 0) return value == (std::numeric_limits<int>::min)() ? std::to_string(value) : "-" + ShortNumber(-value);
    if (value < 10000) return std::to_string(value);
    if (value < 1000000) return tenths(value / 1000, value < 100000 ? value / 100 % 10 : 0) + "\xD0\xBA"; // к
    return tenths(value / 1000000, value / 100000 % 10) + "\xD0\xBC";       // м
}

// Две строки у галочки и крестика, пока сброс ждёт подтверждения: цена и что с опытом.
// bought: опыт, сразу же потраченный на новые навыки.
inline std::array<std::string, 2> ResetSummary(const ResetOffer& offer, int bought)
{
    return {reinterpret_cast<const char*>(u8"Сброс: -") + ShortNumber(offer.pending) + reinterpret_cast<const char*>(u8" монет"),
            bought > 0 ? reinterpret_cast<const char*>(u8"Опыт: +") + ShortNumber(offer.returned) +
                             reinterpret_cast<const char*>(u8", навыки: -") + ShortNumber(bought)
                       : reinterpret_cast<const char*>(u8"Вернулось опыта: +") + ShortNumber(offer.returned)};
}

inline std::string ResetTip(const ResetOffer& offer)
{
    const std::string title = reinterpret_cast<const char*>(u8"Сброс прокачки\n");
    if (offer.pending) return title + reinterpret_cast<const char*>(u8"Подтвердите галочкой внизу");
    if (!offer.price) return title + reinterpret_cast<const char*>(u8"Сбрасывать пока нечего");
    return title + reinterpret_cast<const char*>(u8"Цена: ") + std::to_string(offer.price) +
           reinterpret_cast<const char*>(u8" монет\nВернётся опыта: ") + std::to_string(offer.returned);
}
}
