#pragma once
// Рекомендованное мастерство по материалу оружия. Имена как в базе предметов, порядок по силе материала.
#include <cstring>

namespace NewCombat {

struct MaterialMastery { const char* material; int mastery; };

inline const MaterialMastery* MasteryTable(int& count)
{
    static const MaterialMastery table[] = {
        // Первый акт
        {"rock", 5}, {"granite", 15}, {"silicon", 30},            // камень, гранит, кремень
        {"malachite", 45}, {"bronze", 45},                        // в игре malachite это обсидиан
        {"decayed bones", 5}, {"dry bones", 10}, {"burned bones", 15}, {"scrab bones", 25},
        {"dragon green bones", 45},
        // Второй акт
        {"iron", 55}, {"silver", 55}, {"steel", 70}, {"gold", 70},
        {"jadeite", 75}, {"dragon red bones", 75}, {"mithrill", 85}, // jadeite это малахит
        // Третий акт
        {"astral rock", 100}, {"dragon black bones", 100}, {"meteoric", 105}, // astral rock это аметист
        {"adamantium", 110}, {"diamond", 115}, {"astral metall", 120},        // astral metall это демонит
    };
    count = int(sizeof(table) / sizeof(table[0]));
    return table;
}

// -1: материала нет в таблице.
inline int KnownMastery(const char* material)
{
    int count = 0;
    const MaterialMastery* table = MasteryTable(count);
    for (int i = 0; material && i < count; ++i)
        if (!std::strcmp(table[i].material, material)) return table[i].mastery;
    return -1;
}

// Новый материал из будущей версии мода: оценка по его множителю урона.
inline int RecommendedMastery(const char* material, float damageMultiplier)
{
    const int known = KnownMastery(material);
    if (known >= 0) return known;
    int best = 5;
    static const struct { float damage; int mastery; } scale[] = {
        {1.43f, 5}, {1.87f, 15}, {2.43f, 30}, {3.47f, 45}, {3.71f, 55}, {4.82f, 70}, {5.34f, 75},
        {6.27f, 85}, {9.03f, 100}, {9.78f, 105}, {10.59f, 110}, {11.66f, 115}, {12.f, 120}};
    for (const auto& step : scale) if (damageMultiplier >= step.damage - .01f) best = step.mastery;
    return best;
}

} // namespace NewCombat
