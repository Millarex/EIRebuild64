#pragma once
// Недолгие последствия умений новой прокачки: кто что успел в этом бою. Живут на сервере у бойца, в сохранение
// не попадают. Время в тиках игры, их 15 в секунду. Проверяется tests/unit/TalentTests.cpp.
#include "NewCombat.h"
#include <climits>

namespace Talents {

constexpr float kTicks = 15;
// Готовность к «следующему» действию не вечна, иначе удар прошлого боя усилил бы первый удар нового.
constexpr int kReadySeconds = 10;

inline float Faster(float percent) { return 1 + (std::max)(0.f, percent) * .01f; } // во столько раз короче действие

struct State {
    int riposte = INT_MIN, moment = INT_MIN, ambush = INT_MIN, rage = INT_MIN; // до какого тика действует
    int bell = INT_MIN;   // до какого тика этого бойца снова не оглушить
    int endured = 0;      // ударов пропущено за нынешнее чтение

    // Счёт тиков в новой зоне может начаться заново, тогда далёкий срок остался от прежней.
    static bool Ready(int until, int now) { return until > now && until <= now + 3000; }
    static int After(int now, float seconds) { return now + int(seconds * kTicks + .5f); }
    static bool Take(int& until, int now) { const bool ready = Ready(until, now); until = INT_MIN; return ready; }

    // Во сколько раз быстрее следующий удар. take: удар начался, готовность потрачена.
    float AttackSpeed(const NewCombat::Settings& s, int now, bool take)
    {
        float speed = Ready(rage, now) ? Faster(s.rageSpeed) : 1;
        if (Ready(moment, now)) speed *= Faster(s.momentSpeed);
        if (take) moment = INT_MIN;
        return speed;
    }
    // То же для заклинания. weave: «Беглое плетение» и заклинание простое.
    float CastSpeed(const NewCombat::Settings& s, int now, bool weave) const
    {
        float speed = Ready(rage, now) ? Faster(s.rageSpeed) : 1;
        if (Ready(moment, now)) speed *= Faster(s.momentSpeed);
        if (Ready(ambush, now)) speed *= Faster(s.ambushCast);
        if (weave) speed *= Faster(s.weaveSpeed);
        return speed;
    }
    void BeginReading() { moment = ambush = INT_MIN; endured = 0; }
    // Доля цены заклинания, которую ещё надо заплатить.
    float Cost(const NewCombat::Settings& s) const
    {
        return 1 - NewCombat::Clamp((std::min)(float(endured) * s.willDiscount, s.willDiscountMax), 0, 100) * .01f;
    }
};

// Рана глубже настоящей: surgeon, сколько здоровья части тела снял «Хирург». Возвращает долю целого, 1 = невредима.
inline float WoundShare(const NewCombat::Settings& s, float health, float maximum, float surgeon)
{
    if (maximum <= 0) return 1;
    const float lost = NewCombat::Clamp(maximum - health, 0, maximum);
    const float deeper = NewCombat::Clamp(surgeon, 0, lost) * s.surgeonDepth * .01f;
    return NewCombat::Clamp(1 - (lost + deeper) / maximum, 0, 1);
}
// Как рана замедляет, формулы мода (RecalcDamageModifierLS).
// Ночное зрение в процентах обзора, при котором прибавка видна и ночью: дальше ровно на gain в любой темноте.
inline float NightSight(float sight, float night, float gain)
{
    return sight + gain <= 0 ? night : (sight * (std::min)(night, 100.f) * .01f + gain) / (sight + gain) * 100;
}
inline constexpr float kModLameSpeed = 40; // то же число в main.lua мода
inline float LegSpeed(float share, float lameSpeed) { return (lameSpeed + (100 - lameSpeed) * share) * .01f; }
inline float HandSpeed(float share) { return .5f + .5f * share; }

} // namespace Talents
