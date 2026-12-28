#pragma once

// Signs of a blow, white shapes with a black outline that the text colour tints. The first two,
// a miss and a blow stopped by armour, are missing in the game's combat text atlas ("numbers"):
// they go over the head next to its own ones, and no game resource changes. The combat tab draws
// all of them inside its lines, so the three signs of the atlas are repeated here for a small size.
// Pure geometry, covered by unit tests.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

namespace owned {

// indent is empty: it moves a line to the right. The seven after it are one little man with the struck part
// of the body in red, in the order of the game's hit locations: head, body, left arm, right arm, left leg,
// right leg and the whole body. He faces the reader, so his left arm is on the right of the picture.
enum class CombatIcon { miss, armor, critical, parry, block, blade, left_blade, arrow, spell, back, indent,
    man_head, man_body, man_left_arm, man_right_arm, man_left_leg, man_right_leg, man_whole,
    diamond, diamond_empty, source, hands, blade_magic, // the skills window, Game/Rpg/Talents.h
    low_passage, no_way }; // over the cursor, Game/UI/RefusalSign.h
constexpr int kCombatIconSize = 48;
constexpr int kCombatIconCount = 2;     // signs in the texture of combat_icon_pixels
constexpr int kCombatLineIconCount = 25; // signs of combat_line_icon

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
struct Sample { float shape, line; bool red = false; }; // distances to the white shape and to the dark lines on it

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
// The game's critical sign: a sword with a burst behind it.
inline Sample critical(Point p) {
    static constexpr Point burst[] = {{17, 21}, {13, 9}, {23, 14}, {28, 3}, {32, 13}, {45, 14}, {37, 23},
        {45, 34}, {34, 32}, {35, 45}, {27, 35}, {24, 30}};
    static constexpr Point blade[] = {{41, 7}, {38, 15}, {19, 34}, {14, 29}, {33, 10}};
    const float sword = (std::min)(polygon(p, blade), (std::min)(segment(p, {9, 25}, {23, 39}) - 2.4f, segment(p, {15, 33}, {6, 42}) - 2.6f));
    // The gap keeps the sword readable on the burst.
    const float shape = (std::min)(sword, polygon(p, burst));
    return {shape, sword > 0 ? sword - 2.f : 1e9f};
}
// Its parry sign: crossed swords.
inline Sample parry(Point p) {
    const auto sword = [](Point q) {
        static constexpr Point blade[] = {{43, 5}, {40, 14}, {18, 36}, {12, 30}, {34, 8}};
        return (std::min)(polygon(q, blade), (std::min)(segment(q, {8, 26}, {22, 40}) - 2.2f, segment(q, {14, 34}, {6, 42}) - 2.4f));
    };
    const float front = sword(p), back = sword({48 - p.x, p.y});
    return {(std::min)(front, back), front > 0 ? front - 2.f : 1e9f};
}
// Its block sign: a shield with a four-pointed star.
inline Sample block(Point p) {
    p.x = 24 - std::fabs(p.x - 24);
    static constexpr Point shield[] = {{25, 4}, {15, 6}, {8, 9}, {7, 20}, {9, 29}, {15, 38}, {25, 45}};
    static constexpr Point star[] = {{25, 11}, {24, 11}, {21.5f, 19.5f}, {14, 22}, {21.5f, 24.5f}, {24, 34}, {25, 34}};
    return {polygon(p, shield), polygon(p, star)};
}
// What struck: a blade, an arrow or a spell. No dark lines, they must read at 12 pixels.
inline Sample blade(Point p) {
    static constexpr Point edge[] = {{44, 3}, {43, 13}, {20, 35}, {13, 28}, {35, 5}};
    const float hilt = (std::min)(segment(p, {9, 25}, {23, 39}) - 2.3f, segment(p, {15, 33}, {6, 42}) - 2.6f);
    return {(std::min)(polygon(p, edge), hilt), 1e9f};
}
inline Sample arrow(Point p) {
    static constexpr Point tip[] = {{45, 3}, {40, 22}, {33, 15}, {26, 8}};
    float shape = (std::min)(polygon(p, tip), segment(p, {10, 38}, {34, 14}) - 1.9f);
    for (float k : {0.f, 7.f}) {
        shape = (std::min)(shape, segment(p, {8 + k, 40 - k}, {3 + k, 33 - k}) - 1.6f);
        shape = (std::min)(shape, segment(p, {8 + k, 40 - k}, {15 + k, 45 - k}) - 1.6f);
    }
    return {shape, 1e9f};
}
inline Sample spell(Point p) {
    static constexpr Point large[] = {{20, 2}, {24, 18}, {40, 22}, {24, 26}, {20, 45}, {16, 26}, {2, 22}, {16, 18}};
    static constexpr Point little[] = {{39, 29}, {41, 36}, {46, 38}, {41, 40}, {39, 46}, {37, 40}, {31, 38}, {37, 36}};
    return {(std::min)(polygon(p, large), polygon(p, little)), 1e9f};
}
// A dagger in the back of a man.
inline Sample back(Point p) {
    static constexpr Point body[] = {{29, 17}, {41, 17}, {45, 31}, {42, 45}, {28, 45}, {27, 30}};
    static constexpr Point edge[] = {{33, 30}, {26, 34}, {14, 34}, {14, 26}, {26, 26}};
    const float dagger = (std::min)(polygon(p, edge), (std::min)(segment(p, {12, 23}, {12, 37}) - 1.9f, segment(p, {4, 30}, {11, 30}) - 2.1f));
    const float man = (std::min)(polygon(p, body), std::hypot(p.x - 35, p.y - 9) - 6.5f);
    return {(std::min)(dagger, man), dagger > 0 ? dagger - 2.f : 1e9f};
}
inline Sample man(Point p, int struck) {
    static constexpr Point body[] = {{16, 15}, {32, 15}, {30, 31}, {18, 31}};
    const float parts[] = {std::hypot(p.x - 24, p.y - 7.5f) - 6.f, polygon(p, body),
        segment(p, {33, 17}, {42, 30}) - 2.7f, segment(p, {15, 17}, {6, 30}) - 2.7f,
        segment(p, {28, 33}, {34, 44}) - 3.f, segment(p, {20, 33}, {14, 44}) - 3.f};
    const auto nearest = std::min_element(std::begin(parts), std::end(parts));
    return {*nearest, 1e9f, struck == 6 || int(nearest - parts) == struck};
}
// A level of a skill: bought is a full diamond, the next ones are only outlined.
inline Sample diamond(Point p, bool full) {
    const float shape = (std::fabs(p.x - 24) + std::fabs(p.y - 24) - 20) * .7071f;
    return {shape, full ? 1e9f : shape + 7.f};
}
// A drop falling into spreading circles.
inline Sample source(Point p) {
    static constexpr Point tip[] = {{24, 2}, {31.5f, 14}, {16.5f, 14}};
    float shape = (std::min)(polygon(p, tip), std::hypot(p.x - 24, p.y - 17) - 8.f);
    const float x = p.x - 24, y = (p.y - 36) * 2.1f, radius = std::hypot(x, y);
    shape = (std::min)(shape, (std::min)(std::fabs(radius - 20) - 2.6f, radius - 8) * .7f);
    return {shape, 1e9f};
}
// Two raised swords, one in each hand.
inline Sample hands(Point p) {
    p.x = 24 - std::fabs(p.x - 24);
    static constexpr Point edge[] = {{12, 3}, {16, 9}, {16, 30}, {8, 30}, {8, 9}};
    const float guard = segment(p, {5, 32}, {19, 32}) - 2.2f, grip = segment(p, {12, 33}, {12, 43}) - 2.4f;
    return {(std::min)(polygon(p, edge), (std::min)(guard, grip)), 1e9f};
}
// A sword with a spark of a spell beside it.
inline Sample blade_magic(Point p) {
    static constexpr Point edge[] = {{45, 4}, {43, 13}, {21, 35}, {14, 28}, {36, 6}};
    static constexpr Point spark[] = {{13, 2}, {15.5f, 10.5f}, {24, 13}, {15.5f, 15.5f}, {13, 24}, {10.5f, 15.5f}, {2, 13}, {10.5f, 10.5f}};
    static constexpr Point little[] = {{38, 27}, {39.5f, 33.5f}, {46, 35}, {39.5f, 36.5f}, {38, 44}, {36.5f, 36.5f}, {30, 35}, {36.5f, 33.5f}};
    const float hilt = (std::min)(segment(p, {10, 26}, {23, 39}) - 2.3f, segment(p, {16, 33}, {7, 42}) - 2.6f);
    return {(std::min)((std::min)(polygon(p, edge), hilt), (std::min)(polygon(p, spark), polygon(p, little))), 1e9f};
}
// A man under a ceiling that is too low: his head is in it.
inline Sample low_passage(Point p) {
    static constexpr Point ceiling[] = {{2, 2}, {46, 2}, {46, 11}, {34, 11}, {30, 15}, {18, 15}, {14, 11}, {2, 11}};
    const float figure = man({24 + (p.x - 24) / .72f, (p.y - 17) / .66f + 2}, 0).shape * .66f;
    return {(std::min)(polygon(p, ceiling), figure), 1e9f};
}
// The road sign: a crossed circle.
inline Sample no_way(Point p) {
    const float ring = std::fabs(std::hypot(p.x - 24, p.y - 24) - 17.5f) - 3.2f;
    return {(std::min)(ring, segment(p, {12.5f, 12.5f}, {35.5f, 35.5f}) - 3.2f), 1e9f};
}
inline Sample sample(CombatIcon icon, Point p) {
    if (icon >= CombatIcon::man_head && icon <= CombatIcon::man_whole) return man(p, int(icon) - int(CombatIcon::man_head));
    switch (icon) {
    case CombatIcon::blade: return blade(p);
    case CombatIcon::left_blade: return blade({48 - p.x, p.y});
    case CombatIcon::arrow: return arrow(p);
    case CombatIcon::spell: return spell(p);
    case CombatIcon::back: return back(p);
    case CombatIcon::miss: return miss(p);
    case CombatIcon::armor: return armor(p);
    case CombatIcon::critical: return critical(p);
    case CombatIcon::parry: return parry(p);
    case CombatIcon::block: return block(p);
    case CombatIcon::diamond: return diamond(p, true);
    case CombatIcon::diamond_empty: return diamond(p, false);
    case CombatIcon::source: return source(p);
    case CombatIcon::hands: return hands(p);
    case CombatIcon::blade_magic: return blade_magic(p);
    case CombatIcon::low_passage: return low_passage(p);
    case CombatIcon::no_way: return no_way(p);
    default: break; // indent
    }
    return {1e9f, 1e9f};
}
} // namespace combat_icon_detail

// B, G, R, A bytes of all icons side by side, straight alpha, the top row first.
inline std::vector<std::uint8_t> combat_icon_pixels() {
    constexpr int size = kCombatIconSize, width = size * kCombatIconCount;
    std::vector<std::uint8_t> pixels(std::size_t(width) * size * 4);
    const auto cover = [](float distance) { return std::clamp(.5f - distance, 0.f, 1.f); };
    for (int y = 0; y < size; ++y) for (int x = 0; x < width; ++x) {
        const combat_icon_detail::Point p{float(x % size) + .5f, float(y) + .5f};
        const auto sample = combat_icon_detail::sample(CombatIcon(x / size), p);
        const float white = (std::min)(cover(sample.shape), 1.f - cover(sample.line)), alpha = cover(sample.shape - 2.2f);
        auto* pixel = &pixels[(std::size_t(y) * width + x) * 4];
        pixel[0] = pixel[1] = pixel[2] = static_cast<std::uint8_t>(white * 255.f + .5f);
        pixel[3] = static_cast<std::uint8_t>(alpha * 255.f + .5f);
    }
    return pixels;
}

// One sign for a text line, size x size bytes, the top row first: 0 is an empty pixel, otherwise
// 1 (black outline) to 255 (the text colour). No soft outer edge: interface surfaces are colour keyed.
inline std::vector<std::uint8_t> combat_line_icon(CombatIcon icon, int size) {
    std::vector<std::uint8_t> pixels(std::size_t(size) * size);
    const float unit = float(kCombatIconSize) / size, outline = (std::max)(2.2f, unit * .9f);
    const auto cover = [unit](float distance) { return std::clamp(.5f - distance / unit, 0.f, 1.f); };
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        const auto sample = combat_icon_detail::sample(icon, {(x + .5f) * unit, (y + .5f) * unit});
        if (sample.shape >= outline) continue;
        const float white = (std::min)(cover(sample.shape), 1.f - cover(sample.line));
        pixels[std::size_t(y) * size + x] = static_cast<std::uint8_t>(1.5f + white * 254.f);
    }
    return pixels;
}

// The little man has his own two colours, whatever the colour of the line is.
inline bool combat_line_icon_coloured(CombatIcon icon) { return icon >= CombatIcon::man_head && icon <= CombatIcon::man_whole; }
constexpr std::uint8_t kCombatManColour[] = {244, 240, 214}, kCombatWoundColour[] = {255, 34, 34};
// 1 for the pixels of the struck part, the same order as in combat_line_icon.
inline std::vector<std::uint8_t> combat_line_icon_wound(CombatIcon icon, int size) {
    std::vector<std::uint8_t> marks(std::size_t(size) * size);
    const float unit = float(kCombatIconSize) / size;
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x)
        marks[std::size_t(y) * size + x] = combat_icon_detail::sample(icon, {(x + .5f) * unit, (y + .5f) * unit}).red;
    return marks;
}

} // namespace owned
