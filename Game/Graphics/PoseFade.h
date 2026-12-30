#pragma once
// Плавный переход между движениями старых моделей: docs/engine/animation.md.
// Одно правило на двух потребителей: рисование (рендер) и скелет игры (точки эффектов, выбор мышью).
// Время в шагах игры, 15 в секунду, как у движений.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace PoseFade {
inline constexpr const char* kKey = "animation_fade_ms"; // имя в Config64\rddraw.ini
inline constexpr float kMilliseconds = 120;
inline std::atomic<float> milliseconds{kMilliseconds}; // F10, 0: движения сменяются рывком, как раньше
// Модель не показывали дольше: старой позы никто не помнит, перехода нет.
inline constexpr double kForgetTicks = 3;
// Замах и начало заклинания короче, чтобы удар не казался вялым.
inline constexpr double kActionShare = 2.0 / 3.0;

struct Moment {
    const void* clip = nullptr; // движение, пусто у нейтральной позы
    double phase = 0, length = 0;
    bool cycled = false, action = false; // action: удар или заклинание
    double time = 0;
};

inline bool Restarted(const Moment& before, const Moment& now)
{
    if (now.phase >= before.phase) return false;
    // Круг бега замкнулся сам: это не новое движение.
    const double passed = before.length - before.phase + now.phase;
    return !now.cycled || passed > (now.time - before.time) * 4 + .5;
}

class Timer {
    Moment last;
    double start = 0, duration = 0;
    bool known = false, active = false;

public:
    // Правда: начался новый переход, исходной служит поза, показанная до этого вызова.
    bool Advance(const Moment& now)
    {
        const double elapsed = now.time - last.time; // отрицательно после загрузки
        if (!known || !now.clip || !last.clip || !(elapsed >= 0 && elapsed <= kForgetTicks)) {
            last = now;
            known = true;
            active = false;
            return false;
        }
        const bool changed = now.clip != last.clip || Restarted(last, now);
        if (changed) {
            start = last.time;
            duration = milliseconds.load(std::memory_order_relaxed) * .015 * (now.action ? kActionShare : 1);
        }
        last = now;
        active = (active || changed) && now.time - start < duration;
        return changed && active;
    }
    // Поза та же, но модель показана: помним, когда.
    void Touch(double time)
    {
        if (known) last.time = time;
    }
    void Forget() { known = active = false; }
    bool Active() const { return active; }
    double Time() const { return last.time; }
    // Доля нового движения.
    float Weight() const
    {
        if (!active) return 1;
        const double t = (std::clamp)((last.time - start) / duration, 0., 1.);
        return float(t * t * (3 - 2 * t));
    }
};

// Поворот по короткой дуге. Длина кватерниона в этих моделях задаёт размер детали, поэтому её ведём отдельно.
inline std::array<float, 4> MixRotation(const std::array<float, 4>& a, const std::array<float, 4>& b, double weight)
{
    double la = 0, lb = 0, dot = 0;
    for (int i = 0; i < 4; ++i) {
        la += double(a[i]) * a[i];
        lb += double(b[i]) * b[i];
        dot += double(a[i]) * b[i];
    }
    la = std::sqrt(la);
    lb = std::sqrt(lb);
    if (!(la > 0) || !(lb > 0)) return b;
    dot /= la * lb;
    const double sign = dot < 0 ? -1 : 1;
    dot = (std::min)(std::abs(dot), 1.); // скобки: windows.h объявляет min макросом
    double left = 1 - weight, right = weight;
    if (1 - dot > 1e-4) {
        const double angle = std::acos(dot), sine = std::sin(angle);
        left = std::sin((1 - weight) * angle) / sine;
        right = std::sin(weight * angle) / sine;
    }
    std::array<float, 4> mixed;
    double norm = 0;
    for (int i = 0; i < 4; ++i) {
        const double value = a[i] / la * left + sign * b[i] / lb * right;
        mixed[i] = float(value);
        norm += value * value;
    }
    const double size = (la + (lb - la) * weight) / std::sqrt(norm);
    for (float& value : mixed) value = float(value * size);
    return mixed;
}
inline float Mix(float a, float b, float weight) { return a + (b - a) * weight; }
} // namespace PoseFade
