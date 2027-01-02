#pragma once
#include <cmath>

namespace MagicEffects {
inline float MovementAfterSlow(float power) { return std::fmax(0.f, 1 - power / 23.f); }
inline float WeaponAfterWeakness(float power) { return std::fmax(.1f, 1 - .003f * power); }
inline bool Replace(float active, int remaining, float incoming, int duration, bool paralysis)
{
    if (remaining <= 0) return true;
    if (paralysis) return false;
    return std::abs(incoming) > std::abs(active) ||
        (std::abs(incoming) == std::abs(active) && duration > remaining);
}

template<class Effects, class Effect>
bool Accept(const Effects& active, const Effect& incoming, bool paralysis)
{
    if (incoming.nDuration <= 0) return true;
    for (int i = 0; i < active.GetSize(); ++i) {
        const auto& old = active[i];
        if (old.nSpellID == incoming.nSpellID &&
            !Replace(old.fpPower, old.nDuration, incoming.fpPower, incoming.nDuration, paralysis))
            return false;
    }
    return true;
}

constexpr int Interval = 8;
constexpr bool Pulse(int duration, int left)
{
    return left > 0 && left <= duration && (duration - left) % Interval == 0;
}
constexpr int Pulses(int duration)
{
    return duration > 0 ? 1 + (duration - 1) / Interval : 0;
}
inline float Fraction(int duration)
{
    return duration > 0 ? 1.f / Pulses(duration) : 0.f;
}
} // namespace MagicEffects
