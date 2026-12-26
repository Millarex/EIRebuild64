#pragma once
// Рисунок чтения заклинания у людей: долгая подготовка, быстрый конец. Время в тиках игры, 15 в секунду.
// Движение длится 48 тиков, и раньше заклинание вылетало на 13-15, а руки опускались ещё 2,2 секунды.
// Проверяется tests/unit/TalentTests.cpp.
#include <algorithm>

namespace CastRhythm {

constexpr int kEnding = 10;     // 0,7 секунды после выпуска
constexpr int kSimple = 48;     // простое заклинание читается не дольше самого движения

struct Plan { int raise = 0, hold = 0, ending = 0; int Release() const { return raise + hold; } };

// length: время чтения, motion: движение целиком, hit: его кадр выпуска, speed: во сколько раз быстрее умения.
// Общее время прежнее: чтение или движение, что дольше.
inline Plan Make(int length, int motion, int hit, float speed)
{
    Plan plan;
    const int total = (std::max)(2, int(float((std::max)(length, motion)) / (std::max)(speed, .01f) + .5f));
    plan.ending = (std::max)(1, (std::min)({kEnding, motion - hit, total - 1}));
    const int release = total - plan.ending;
    plan.raise = (std::min)((std::max)(hit, 1), release);
    plan.hold = release - plan.raise;
    return plan;
}

} // namespace CastRhythm
