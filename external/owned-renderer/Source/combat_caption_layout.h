#pragma once

// Places the texts that explain blows ("30 - armour 12 = 18") next to units without
// overlaps. Pure geometry in pixels, no drawing: covered by the game's unit tests.
// The text ends left of the head, because the flying damage number leaves to the right.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace owned {

struct CombatCaptionBox {
    float anchor_x = 0, anchor_y = 0; // top centre of the unit's head
    float width = 0, height = 0;
    float age = 0;                    // 0..1
    std::uint64_t order = 0;          // creation order, unique
    float left = 0, top = 0;          // result
    bool shown = false;
};

inline void combat_caption_layout(std::vector<CombatCaptionBox>& boxes, float screen_width,
                                  float screen_height, float unit) {
    const float gap = 2.f * unit, rise = 34.f * unit;
    std::vector<std::size_t> sequence(boxes.size());
    for (std::size_t i = 0; i < sequence.size(); ++i) sequence[i] = i;
    // The newest text keeps its place at the head, older ones make room upwards.
    std::sort(sequence.begin(), sequence.end(), [&](std::size_t a, std::size_t b) { return boxes[a].order > boxes[b].order; });
    std::vector<std::size_t> placed;
    placed.reserve(boxes.size());
    for (const auto index : sequence) {
        auto& box = boxes[index];
        box.shown = false;
        if (box.anchor_x < 0 || box.anchor_x > screen_width || box.anchor_y < 0 || box.anchor_y > screen_height ||
            box.width > screen_width) continue;
        box.left = std::clamp(box.anchor_x + 6.f * unit - box.width, 0.f, screen_width - box.width);
        const float wanted = box.anchor_y - box.height - rise * box.age;
        box.top = wanted;
        // Every step moves above at least one placed text, so this ends.
        for (bool moved = true; moved;) {
            moved = false;
            for (const auto other_index : placed) {
                const auto& other = boxes[other_index];
                if (box.left < other.left + other.width + gap && other.left < box.left + box.width + gap &&
                    box.top < other.top + other.height + gap && other.top < box.top + box.height + gap) {
                    box.top = other.top - box.height - gap;
                    moved = true;
                }
            }
        }
        // A text far from its unit misleads more than it tells.
        if (box.top < 0 || wanted - box.top > 6.f * (box.height + gap)) continue;
        box.shown = true;
        placed.push_back(index);
    }
}

} // namespace owned
