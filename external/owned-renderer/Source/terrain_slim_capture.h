#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace owned {
struct TerrainSlimCapture
{
    enum Reason : std::uint32_t
    {
        disabled = 1u << 0,
        cache_off = 1u << 1,
        composited = 1u << 2,
        hit_test = 1u << 3,
        deferred = 1u << 4,
        low_pixels = 1u << 5,
        miss_buffers = 1u << 6,
        miss_mask = 1u << 7,
        slim_program = 1u << 8,
        flat_program = 1u << 9,
        compact_program = 1u << 10,
        prepass = 1u << 11,
        miss_slot = 1u << 12,
        trail_split = 1u << 13
    };
    struct Batch
    {
        std::size_t layout{}, flush{}, index{}, draws{};
        unsigned layout_triangles{}, region_capacity{}, cover_prepasses{}, phase{}, prepassed{},
            contact_map{};
        std::uint32_t reasons{};
        const char *decision = "not_reached";
        const char *path = "none";
        std::array<char, 64> program{};
        unsigned submitted{}, pending{}, failed{};
        bool replay{}, has_miss_slot{}, miss_lists{};
    };
    std::array<Batch, 512> batches;
    std::uint64_t engine_frame{}, presentation_frame{}, world_epoch{};
    std::size_t written{}, dropped{}, flushes{};
    unsigned cover_prepasses{};
    int ground_cover{}, terrain_slim{};
    bool available{};

    void reset(std::uint64_t frame) noexcept
    {
        engine_frame = frame;
        written = dropped = flushes = cover_prepasses = 0;
        available = false;
    }

    Batch *append() noexcept
    {
        if (written == batches.size())
        {
            ++dropped;
            return nullptr;
        }
        auto &batch = batches[written++];
        batch = {};
        batch.cover_prepasses = cover_prepasses;
        return &batch;
    }
};
} // namespace owned
