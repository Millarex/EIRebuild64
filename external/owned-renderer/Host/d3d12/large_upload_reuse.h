#pragma once

#include <cstddef>
#include <cstdint>

namespace d3d12 {

// Which finished upload buffer serves the next large allocation, and which
// ones are given back. A video or a full-screen window sends a picture of
// about 14 MB up to twice a frame; with a new buffer each time that was up to
// 1.7 GB of fresh memory a second (journals of 30.12.2026).
// A buffer has bytes, fence (the last frame that used it) and used_frame.
struct LargeUploadReuse {
    static constexpr std::uint64_t kGranularity = 1u << 20;
    static constexpr std::uint64_t kIdleFrames = 120;      // a video's pictures come far more often
    static constexpr std::uint64_t kKeepBytes = 128u << 20;  // two 14 MB pictures a frame for the frames in flight, and room to spare
    static constexpr std::size_t kNone = ~std::size_t(0);

    static constexpr std::uint64_t rounded(std::uint64_t bytes) noexcept {
        return (bytes + kGranularity - 1) / kGranularity * kGranularity;
    }
    // A small picture does not hold a buffer twice its size.
    static constexpr bool fits(std::uint64_t capacity, std::uint64_t bytes) noexcept {
        return capacity >= bytes && capacity <= rounded(bytes) + bytes / 2;
    }
    // The smallest fitting buffer the GPU has finished with; kNone: create one.
    template <class Buffers>
    static std::size_t pick(const Buffers& buffers, std::uint64_t bytes, std::uint64_t completed) noexcept {
        std::size_t best = kNone;
        for (std::size_t index = 0; index < buffers.size(); ++index) {
            const auto& buffer = buffers[index];
            if (buffer.fence > completed || !fits(buffer.bytes, bytes)) continue;
            if (best == kNone || buffer.bytes < buffers[best].bytes) best = index;
        }
        return best;
    }
    // The next buffer to release: one idle for kIdleFrames, or the longest
    // unused one while all together exceed kKeepBytes (a load's many
    // pictures). Never one the GPU may still read. kNone: nothing to release.
    template <class Buffers>
    static std::size_t surplus(const Buffers& buffers, std::uint64_t frame, std::uint64_t completed) noexcept {
        std::uint64_t total = 0;
        std::size_t oldest = kNone;
        for (std::size_t index = 0; index < buffers.size(); ++index) {
            const auto& buffer = buffers[index];
            total += buffer.bytes;
            if (buffer.fence > completed) continue;
            if (oldest == kNone || buffer.used_frame < buffers[oldest].used_frame) oldest = index;
        }
        if (oldest == kNone) return kNone;
        return total > kKeepBytes || buffers[oldest].used_frame + kIdleFrames <= frame ? oldest : kNone;
    }
};

} // namespace d3d12
