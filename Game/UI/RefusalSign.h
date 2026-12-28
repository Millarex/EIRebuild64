#pragma once

// Почему герой отказался идти или бить: маленький значок над курсором.
// Чистая сборка картинки, без игры и рендера; проверяется модульным тестом.

#include "../../external/owned-renderer/Source/combat_icons.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace RefusalSign {
enum class Kind { None, LowPassage, NoWay };
constexpr int kSize = 26, kGap = 3;
constexpr unsigned kShowMs = 1800;

struct Picture {
    int width = 0, height = 0, hotX = 0, hotY = 0;
    std::vector<std::uint32_t> pixels; // RGB, ноль прозрачен, как у курсоров игры
};
// strip это кадры одного курсора слева направо. Возвращает один кадр frame со значком над остриём.
inline Picture Compose(const std::vector<std::uint32_t>& strip, int stripWidth, int frameWidth, int height,
                       int frame, int hotX, int hotY, Kind kind)
{
    const int left = (std::max)(0, kSize / 2 - hotX), top = (std::max)(0, kSize + kGap - hotY);
    Picture result;
    result.hotX = hotX + left;
    result.hotY = hotY + top;
    result.width = (std::max)(left + frameWidth, result.hotX - kSize / 2 + kSize);
    result.height = top + height;
    result.pixels.assign(std::size_t(result.width) * result.height, 0);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < frameWidth; ++x)
            result.pixels[std::size_t(y + top) * result.width + x + left] =
                strip[std::size_t(y) * stripWidth + frame * frameWidth + x];
    const bool low = kind == Kind::LowPassage;
    const auto sign = owned::combat_line_icon(low ? owned::CombatIcon::low_passage : owned::CombatIcon::no_way, kSize);
    const std::uint32_t colour[] = {255u, low ? 214u : 72u, low ? 90u : 56u};
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x)
        {
            const std::uint32_t light = sign[std::size_t(y) * kSize + x];
            if (!light)
                continue;
            const auto channel = [&](int i) { return (std::max)(1u, colour[i] * light / 255); };
            result.pixels[std::size_t(result.hotY - kGap - kSize + y) * result.width + result.hotX - kSize / 2 + x] =
                channel(0) << 16 | channel(1) << 8 | channel(2);
        }
    return result;
}
} // namespace RefusalSign
