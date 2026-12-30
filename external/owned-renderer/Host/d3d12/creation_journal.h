#pragma once
// Which video memory requests deserve a journal line. A single request is
// named when it is large or slow; the small ones are summed, one line for a
// second in which they add up to a large request. No Windows types here: the
// rule is unit tested (tests/unit/RenderMemoryTests.cpp).
#include <cstdint>

namespace d3d12 {

struct CreationTally {
    unsigned count = 0;
    std::uint64_t bytes = 0;
    double ms = 0;

    void add(std::uint64_t request_bytes, double request_ms) noexcept {
        ++count;
        bytes += request_bytes;
        ms += request_ms;
    }
    CreationTally since(const CreationTally& mark) const noexcept { return {count - mark.count, bytes - mark.bytes, ms - mark.ms}; }
};

class CreationJournal {
public:
    static constexpr std::uint64_t kLargeBytes = 32u << 20;
    static constexpr double kSlowMs = 5.0;
    static constexpr double kWindowMs = 1000.0;

    // True: this request gets its own line. Otherwise it joins the window.
    bool add(double now_ms, std::uint64_t bytes, double ms) noexcept {
        if (bytes >= kLargeBytes || ms >= kSlowMs) return true;
        if (!window_.count) window_start_ = now_ms;
        window_.add(bytes, ms);
        return false;
    }

    // The frame's own requests, whichever thread records it: a load records on
    // the game's thread, play on the render thread, and a frame may begin on
    // one and end on the other. Background preparation is not the frame's.
    void record(std::uint64_t bytes, double ms) noexcept { recorded_.add(bytes, ms); }
    const CreationTally& recorded() const noexcept { return recorded_; }

    // Once a frame. True: the window ended and its small requests deserve a line.
    bool close(double now_ms, CreationTally& out) noexcept {
        if (!window_.count || now_ms - window_start_ < kWindowMs) return false;
        out = window_;
        window_ = {};
        return out.bytes >= kLargeBytes || out.ms >= kSlowMs;
    }

private:
    CreationTally window_, recorded_;
    double window_start_ = 0;
};

} // namespace d3d12
