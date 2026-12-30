#pragma once

#include <cstdint>

namespace owned {

// The prepared mesh slot, and its generation, that a retained draw record was
// registered with. The colour and the depth record of one source share one mesh
// handle: once the slot was taken back, the pass that draws first registers the
// source anew and moves that handle on. The other pass's record then still
// names the old geometry and world vertices, which may belong to somebody else
// by now, and only this tells it from a current one (journal of 30.12.2026,
// 21:35: holes in the land and triangles stretched across the picture).
struct MeshRegistration {
    std::uint32_t slot = UINT32_MAX;
    std::uint32_t generation = 0;

    constexpr bool current(std::uint32_t mesh_slot, std::uint32_t mesh_generation) const noexcept {
        return slot != UINT32_MAX && slot == mesh_slot && generation == mesh_generation;
    }
};

// When the shared world vertex buffer takes back the copies of what is no
// longer drawn. A copy belongs to an object or a piece of land for as long as
// that lives, and the map's scenery lives as long as the map: everything the
// player had ever walked past kept its vertices, and the buffer doubled from
// 40 to 640 MiB in the first two minutes of a map (journal of 30.12.2026).
struct WorldVertexReclaim {
    static constexpr std::uint64_t kIdleFrames = 600;       // as an unowned mesh slot (get_native_prepared_mesh)
    static constexpr std::uint64_t kSweepFrames = 120;      // between two walks over the slots
    static constexpr std::uint64_t kKeepBytes = 64u << 20;  // a buffer this small is not worth preparing anything again

    std::uint64_t swept_frame = 0;

    // Copies are taken back only when the buffer is about to double.
    static constexpr bool pressed(std::uint64_t used_bytes, std::uint64_t capacity_bytes) noexcept {
        return capacity_bytes >= kKeepBytes && used_bytes >= capacity_bytes / 4 * 3;
    }
    static constexpr bool idle(std::uint64_t frame, std::uint64_t last_used_frame) noexcept {
        return frame > last_used_frame && frame - last_used_frame > kIdleFrames;
    }
    // world_drawn: land was drawn this frame. Behind a full-screen window the
    // world stands still and every copy looks idle; the frame that shows it
    // again marks what is in view before this is asked.
    bool due(std::uint64_t frame, bool world_drawn, std::uint64_t used_bytes, std::uint64_t capacity_bytes) noexcept {
        if (!world_drawn || !pressed(used_bytes, capacity_bytes)) return false;
        if (swept_frame && frame >= swept_frame && frame - swept_frame < kSweepFrames) return false;
        swept_frame = frame;
        return true;
    }
};

} // namespace owned
