#pragma once

// The words over the head after a surprise attack. The game's atlas ("numbers") has them painted as
// "from behind", which is wrong for a bow, and the atlas belongs to the mod, so the renderer draws its own
// picture in the same manner: white serif capitals with a black outline that the text colour tints.
// Two rows, because one is unreadable in the width of the other labels. Pure geometry, covered by unit tests.

#include "combat_icons.h"

#include <string_view>

namespace owned {

constexpr int kCombatLabelWidth = 160, kCombatLabelHeight = 50; // pixels of combat_label_pixels
constexpr int kCombatLabelRows = 2;

namespace combat_label_detail {
using combat_icon_detail::Point;
using combat_icon_detail::polygon;
constexpr float kLetterWidth = 22, kLetterHeight = 32, kLetterStep = 27.5f; // a row is 256 x 40
constexpr float kFar = 1e9f;

inline float box(Point p, float left, float top, float right, float bottom) {
    const float x = (std::max)(left - p.x, p.x - right), y = (std::max)(top - p.y, p.y - bottom);
    return x > 0 && y > 0 ? std::hypot(x, y) : (std::max)(x, y);
}
// A vertical stroke with a serif at each end.
inline float stem(Point p, float left) {
    return (std::min)(box(p, left, 0, left + 6, 32),
        (std::min)(box(p, left - 2, 0, left + 8, 2.5f), box(p, left - 2, 29.5f, left + 8, 32)));
}
// The right half of an oval ring between two heights, thin at the ends and thick in the middle.
inline float bowl(Point p, float left, float top, float bottom, float right) {
    const float middle = (top + bottom) * .5f, half = (bottom - top) * .5f, width = right - left;
    const auto oval = [&](float a, float b) {
        const float x = (p.x - left) / a, y = (p.y - middle) / b, r = std::hypot(x, y);
        return r < 1e-3f ? -(std::min)(a, b) : (r - 1) * r / std::hypot(x / a, y / b);
    };
    return (std::max)((std::max)(oval(width, half), -oval(width - 6, half - 3)), left - p.x);
}
inline float letter(char32_t code, Point p) {
    const auto join = [](auto... parts) { float d = kFar; ((d = (std::min)(d, float(parts))), ...); return d; };
    switch (code) {
    case U'\u0410': {
        static constexpr Point left[] = {{9.5f, 0}, {12, 0}, {12, 6}, {4.5f, 31}, {1.5f, 31}};
        static constexpr Point right[] = {{9.5f, 0}, {13, 0}, {21, 31}, {14.5f, 31}, {8.5f, 7}};
        return join(polygon(p, left), polygon(p, right), box(p, 5, 19.5f, 17, 22.5f),
            box(p, -1, 29.5f, 7, 32), box(p, 12, 29.5f, 23, 32));
    }
    case U'\u0412': return join(stem(p, 2), box(p, 6, 0, 11, 3), box(p, 6, 14, 12, 17), box(p, 6, 29, 12, 32),
        bowl(p, 11, 0, 17, 20), bowl(p, 12, 14, 32, 22));
    case U'\u0415': return join(stem(p, 2), box(p, 6, 0, 20, 3), box(p, 17.5f, 0, 20, 8), box(p, 6, 14, 15, 17),
        box(p, 13, 11, 15.5f, 20), box(p, 6, 29, 21, 32), box(p, 18.5f, 23, 21, 32));
    case U'\u0417': return join(bowl(p, 9, 0, 17, 20), bowl(p, 9, 14, 32, 22), box(p, 6, 14, 10, 17), box(p, 3, 0, 10, 3),
        box(p, 1.5f, 0, 4.5f, 9), box(p, 3, 29, 10, 32), box(p, .5f, 22, 3.5f, 32));
    case U'\u041a': {
        static constexpr Point upper[] = {{16.5f, 1}, {20.5f, 1}, {10.5f, 17}, {7, 17}};
        static constexpr Point lower[] = {{8, 15}, {13, 11.5f}, {22, 31}, {15.5f, 31}};
        return join(stem(p, 2), polygon(p, upper), polygon(p, lower), box(p, 14, 0, 22, 2.5f), box(p, 14, 29.5f, 23.5f, 32));
    }
    case U'\u041d': return join(stem(p, 1), stem(p, 15), box(p, 6, 14.5f, 16, 17.5f));
    case U'\u041f': return join(stem(p, 1), stem(p, 15), box(p, 1, 0, 21, 3));
    case U'\u0422': return join(stem(p, 8), box(p, 1, 0, 21, 3), box(p, 0, 0, 2.5f, 9), box(p, 19.5f, 0, 22, 9));
    case U'\u042f': {
        static constexpr Point leg[] = {{8, 17}, {13, 17}, {6, 31}, {0, 31}};
        return join(stem(p, 14), box(p, 10, 0, 16, 3), box(p, 9, 15, 16, 18), bowl({22 - p.x, p.y}, 11, 0, 18, 21),
            polygon(p, leg), box(p, -1.5f, 29.5f, 5.5f, 32));
    }
    default: return kFar;
    }
}
} // namespace combat_label_detail

// B, G, R, A bytes, straight alpha, the top row first, the same as combat_icon_pixels.
inline std::vector<std::uint8_t> combat_label_pixels() {
    using namespace combat_label_detail;
    // The two words of "surprise attack" in Russian.
    static constexpr std::u32string_view rows[kCombatLabelRows] = {U"\u0412\u041d\u0415\u0417\u0410\u041f\u041d\u0410\u042f", U"\u0410\u0422\u0410\u041a\u0410"};
    constexpr float unit = 256.f / kCombatLabelWidth;
    constexpr int row_height = kCombatLabelHeight / kCombatLabelRows;
    const auto cover = [unit](float distance) { return std::clamp(.5f - distance / unit, 0.f, 1.f); };
    std::vector<std::uint8_t> pixels(std::size_t(kCombatLabelWidth) * kCombatLabelHeight * 4);
    for (int y = 0; y < kCombatLabelHeight; ++y) for (int x = 0; x < kCombatLabelWidth; ++x) {
        const auto& row = rows[y / row_height];
        const float start = (256 - (float(row.size() - 1) * kLetterStep + kLetterWidth)) * .5f;
        const Point p{(x + .5f) * unit - start, (y % row_height + .5f) * unit - (40 - kLetterHeight) * .5f};
        // The outline of the next letter reaches into this one's step.
        const int nearest = int(std::floor(p.x / kLetterStep));
        float distance = kFar;
        for (int i = (std::max)(nearest - 1, 0); i <= nearest + 1 && i < int(row.size()); ++i)
            distance = (std::min)(distance, letter(row[std::size_t(i)], {p.x - float(i) * kLetterStep, p.y}));
        auto* pixel = &pixels[(std::size_t(y) * kCombatLabelWidth + x) * 4];
        pixel[0] = pixel[1] = pixel[2] = static_cast<std::uint8_t>(cover(distance) * 255.f + .5f);
        pixel[3] = static_cast<std::uint8_t>(cover(distance - 2.6f) * 255.f + .5f);
    }
    return pixels;
}

} // namespace owned
