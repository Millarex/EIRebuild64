#pragma once

#include "../../Navigation/Types.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Places to stand around a chest, door or lever whose model has no authored use points.
namespace UseRing {
constexpr float Step = .25f;
constexpr int Directions = 16;

// How far from the object's center it may be used. A small object still gets the former half-metre margin.
inline float Reach(float unitDistance, float objectDistance)
{
    const float margin = std::isfinite(objectDistance) ? objectDistance - .1f : 0.f;
    return unitDistance + (std::max)(margin, .5f);
}

// Rings from the closest to the farthest allowed one; inside a ring the points nearest to the walker go first.
inline std::vector<Navigation::Point> Points(Navigation::Point center, Navigation::Point walker, float inner, float outer)
{
    std::vector<Navigation::Point> points;
    if (!Navigation::Finite(center) || !Navigation::Finite(walker) || !std::isfinite(inner) || !std::isfinite(outer) ||
        inner <= 0 || outer < inner)
        return points;
    const float facing = std::atan2(walker.y - center.y, walker.x - center.x);
    const int rings = (std::min)(1 + int((outer - inner) / Step + .001f), 64);
    for (int ring = 0; ring < rings; ++ring)
        for (int i = 0; i < Directions; ++i)
        {
            // 0, +1, -1, +2, -2 ... steps away from the walker's side.
            const int turn = (i + 1) / 2 * (i % 2 ? 1 : -1);
            const float angle = facing + turn * 6.28318531f / Directions;
            const float radius = inner + ring * Step;
            points.push_back({center.x + radius * std::cos(angle), center.y + radius * std::sin(angle), center.z});
        }
    return points;
}
}
