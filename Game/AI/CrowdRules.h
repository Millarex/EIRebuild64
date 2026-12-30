#pragma once
// Правила толпы для вкладки «Бой» в F10. Рендер пишет, игра читает, менять можно на ходу.
#include <atomic>

namespace CrowdRules {
inline constexpr float kForgetSeconds = 10;
inline constexpr float kStrikers = 0;
inline constexpr float kDash = 0;
inline std::atomic<float> forgetSeconds{kForgetSeconds}; // через сколько секунд боя в кольце забыть выбранную цель
inline std::atomic<float> strikers{kStrikers};           // сколько врагов бьют одного бойца отряда разом, 0: сколько поместится
inline std::atomic<float> dash{kDash};                   // рывок обгоняющих, на сколько процентов быстрее, 0: выключен

struct Slider {
    const char* key; // имя в Config64\rddraw.ini
    const char* label;
    std::atomic<float>* value;
    float initial, low, high, step;
    const char* format; // ImGui
    const char* help;
};
inline constexpr const char* kSection = "Crowd";
inline const Slider kSliders[] = {
    {"crowd_forget_seconds", "Forget the chosen goal after a fight of, seconds", &forgetSeconds, kForgetSeconds, 0, 60, 1, "%.0f",
        "When enemies close the way, the hero strikes the nearest one at once and remembers where he was sent. After so many seconds of such a fight he forgets the goal and fights to the end. 0: he forgets it at once."},
    {"crowd_strikers", "Enemies striking one hero at a time, 0 = as many as fit", &strikers, kStrikers, 0, 12, 1, "%.0f",
        "The others wait in the second row. As many fit as their size allows: about 5 or 6 goblins or 3 ogres. Archers and mages do not count."},
    {"crowd_dash", "Dash of overtaking enemies, % faster, 0 = off", &dash, kDash, 0, 60, 5, "%.0f",
        "Enemies faster than the running hero overtake him and close the way in front. With the dash an overtaker runs this much faster for 3 seconds at most, once per overtaking."},
};
inline constexpr int kSliderCount = int(sizeof(kSliders) / sizeof(kSliders[0]));
} // namespace CrowdRules
