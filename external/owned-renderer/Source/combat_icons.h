#pragma once

// Two signs the game's combat text atlas ("numbers") does not have: a miss and a blow
// stopped by armour. Drawn here in the same manner, a white shape with a black outline that
// the text colour tints, so no game resource changes. Pure geometry, covered by unit tests.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace owned {

enum class CombatIcon { miss, armor };
constexpr int kCombatIconSize = 48, kCombatIconCount = 2;

namespace combat_icon_detail {
struct Point { float x, y; };
inline float segment(Point p, Point a, Point b) {
    const float bx = b.x - a.x, by = b.y - a.y, px = p.x - a.x, py = p.y - a.y;
    const float t = std::clamp((px * bx + py * by) / (bx * bx + by * by), 0.f, 1.f);
    return std::hypot(px - bx * t, py - by * t);
}
// Signed distance to a closed outline, negative inside.
template <std::size_t N> float polygon(Point p, const Point (&points)[N]) {
    float distance = 1e9f; bool inside = false;
    for (std::size_t i = 0, j = N - 1; i < N; j = i++) {
        const Point a = points[i], b = points[j];
        distance = (std::min)(distance, segment(p, a, b));
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
    }
    return inside ? -distance : distance;
}
struct Sample { float shape, line; }; // distances to the white shape and to the dark lines on it

// A blade that swept past: a short sword and the long trail it left in the air.
inline Sample miss(Point p) {
    static constexpr Point blade[] = {{12, 4}, {16, 10}, {15, 31}, {8, 31}, {8, 10}};
    static constexpr Point guard[] = {{4, 31}, {20, 31}, {20, 35}, {4, 35}};
    float shape = (std::min)(polygon(p, blade), polygon(p, guard));
    shape = (std::min)(shape, segment(p, {11.5f, 35}, {11.5f, 42}) - 2.2f);
    // Thick at the blade, thin at the far end.
    const auto trail = [&](float radius, float width, float from, float to) {
        const float x = p.x - 12, y = p.y - 40, a = std::clamp(std::atan2(-y, x), to, from);
        return std::hypot(x - radius * std::cos(a), y + radius * std::sin(a)) - width * (a - to) / (from - to);
    };
    shape = (std::min)(shape, trail(32, 3.4f, 1.20f, -.05f));
    shape = (std::min)(shape, trail(21, 3.0f, 1.00f, .0f));
    return {shape, 1e9f};
}
// A breastplate with its ridge, chest and belt lines.
inline Sample armor(Point p) {
    p.x = 24 - std::fabs(p.x - 24); // both halves are the same
    static constexpr Point plate[] = {{25, 13}, {20, 11}, {16, 4}, {8, 7}, {5, 15}, {11, 20}, {12, 29}, {14, 35}, {11, 42}, {25, 44}};
    float line = segment(p, {24, 17}, {24, 34});
    line = (std::min)(line, segment(p, {12, 23}, {18, 28}));
    line = (std::min)(line, segment(p, {18, 28}, {24, 26}));
    line = (std::min)(line, segment(p, {13, 35}, {24, 37}));
    return {polygon(p, plate), line - 1.1f};
}
} // namespace combat_icon_detail

// B, G, R, A bytes of all icons side by side, straight alpha, the top row first.
inline std::vector<std::uint8_t> combat_icon_pixels() {
    constexpr int size = kCombatIconSize, width = size * kCombatIconCount;
    std::vector<std::uint8_t> pixels(std::size_t(width) * size * 4);
    const auto cover = [](float distance) { return std::clamp(.5f - distance, 0.f, 1.f); };
    for (int y = 0; y < size; ++y) for (int x = 0; x < width; ++x) {
        const combat_icon_detail::Point p{float(x % size) + .5f, float(y) + .5f};
        const auto sample = x / size == int(CombatIcon::miss) ? combat_icon_detail::miss(p) : combat_icon_detail::armor(p);
        const float white = (std::min)(cover(sample.shape), 1.f - cover(sample.line)), alpha = cover(sample.shape - 2.2f);
        auto* pixel = &pixels[(std::size_t(y) * width + x) * 4];
        pixel[0] = pixel[1] = pixel[2] = static_cast<std::uint8_t>(white * 255.f + .5f);
        pixel[3] = static_cast<std::uint8_t>(alpha * 255.f + .5f);
    }
    return pixels;
}

} // namespace owned
