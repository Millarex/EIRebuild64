#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// What the loading screen shows at a given moment. No windows, threads or
// decoder here, so tests/unit runs this code without the game.
namespace Loading {
enum class Kind { Start, Menu, NewGame, Zone, Save };
enum class Stage { Prepare, Server, Client, FirstFrame, Reveal, Done };
constexpr std::size_t kStages = std::size_t(Stage::Done);

inline const char* Name(Kind kind) {
    constexpr const char* names[] = {"start", "menu", "new_game", "zone", "save"};
    return names[std::size_t(kind)];
}
inline const char* Name(Stage stage) {
    constexpr const char* names[] = {"prepare", "server", "client", "first_frame", "reveal", "done"};
    return names[std::size_t(stage)];
}
// Seconds a stage usually takes. Only the pace of the text depends on them.
// Save: journal of 23.12.2026, zone gz3g, 18 s in all.
inline std::array<float, kStages> Expected(Kind kind) {
    switch (kind) {
    case Kind::Start: return {3.f, 2.f, 1.f, 1.f, 1.f};
    case Kind::Menu: return {.5f, 2.f, 1.f, 1.f, 1.f};
    case Kind::Save: return {6.3f, .5f, 2.4f, 5.3f, 4.f};
    case Kind::NewGame:
    case Kind::Zone: break;
    }
    return {1.f, 3.f, 2.4f, 5.3f, 4.f};
}

// Rare notifications in, a value that never stops or goes back out.
class Progress {
    std::array<float, kStages> expected;
    float total = 0, begin = 0, target = 0, shown = 0;
    double entered = 0, last = 0;
    Stage stage = Stage::Prepare;
public:
    explicit Progress(Kind kind, double now = 0) : expected(Expected(kind)), entered(now), last(now) {
        for (float seconds : expected) total += seconds;
    }
    Stage Current() const { return stage; }
    // Stages may be skipped, a late notification of an earlier one is ignored.
    void Enter(Stage next, double now) {
        if (next <= stage) return;
        for (; stage < next; stage = Stage(int(stage) + 1)) begin += expected[std::size_t(stage)] / total;
        entered = now;
    }
    float Update(double now) {
        if (stage == Stage::Done) target = 1;
        else {
            const float seconds = expected[std::size_t(stage)];
            // Four fifths of the stage by its usual end, then ever slower.
            const float part = 1 - std::exp(-1.6f * float((std::max)(0., now - entered)) / seconds);
            target = (std::max)(target, begin + seconds / total * part);
        }
        const float step = 1 - std::exp(-float((std::max)(0., now - last)) / .4f);
        last = (std::max)(last, now);
        return shown = (std::min)(1.f, shown + (target - shown) * step);
    }
};

// Two neighbouring frames and how far the second has replaced the first.
struct Blend { unsigned first = 0, second = 0; float amount = 0; };
inline Blend At(float position, unsigned count) {
    if (count < 2) return {};
    position = (std::max)(0.f, (std::min)(position, float(count - 1)));
    const unsigned first = (std::min)(unsigned(position), count - 2);
    return {first, first + 1, position - float(first)};
}
// Forward and back, because the last frame need not continue into the first.
constexpr float kSwaySecondsPerFrame = .15f;
inline Blend Sway(double seconds, unsigned count) {
    if (count < 2) return {};
    const double last = count - 1;
    const double position = std::fmod((std::max)(0., seconds) / kSwaySecondsPerFrame, 2 * last);
    return At(float(position <= last ? position : 2 * last - position), count);
}

// Progress movies hold 10-12 frames: a living picture with the line "wait,
// loading" lit up letter by letter. Anything longer is an ordinary video.
constexpr unsigned kMaxProgressFrames = 24;
inline bool IsProgressMovie(unsigned frames) { return frames && frames <= kMaxProgressFrames; }

struct Rect { unsigned left = 0, top = 0, width = 0, height = 0; };
// Where the line stands in all 24 progress movies of the mod.
inline Rect TextBand(unsigned width, unsigned height) {
    const unsigned left = unsigned(width * .24f), top = unsigned(height * .85f);
    return {left, top, unsigned(width * .80f) - left, unsigned(height * .945f) - top};
}
// Part of the band covered by golden letters.
inline float LitText(const std::uint8_t* bgra, std::size_t stride, Rect band) {
    std::size_t lit = 0;
    for (unsigned y = 0; y < band.height; ++y) {
        const auto* pixel = bgra + (band.top + y) * stride + std::size_t(band.left) * 4;
        for (unsigned x = 0; x < band.width; ++x, pixel += 4)
            if (pixel[2] > 150 && pixel[2] - pixel[0] > 70) ++lit;
    }
    return band.width && band.height ? float(lit) / (float(band.width) * float(band.height)) : 0;
}
// The mod's movies gain from .06 to .37 between the first and the last frame.
inline bool HasTextBand(float litFirst, float litLast) { return litLast - litFirst > .03f; }

// Opacity (0-255) of a band pixel: soft edges hide the seam with the picture.
inline unsigned BandAlpha(unsigned x, unsigned y, Rect band) {
    const unsigned feather = (std::max)(1u, band.height * 3 / 10);
    const unsigned edge = (std::min)((std::min)(x, band.width - 1 - x), (std::min)(y, band.height - 1 - y));
    return (std::min)(255u, edge * 255 / feather);
}

// Largest rectangle with the movie's proportions, centred.
struct Placement { float x = 0, y = 0, scale = 1; };
inline Placement Fit(unsigned width, unsigned height, unsigned clientWidth, unsigned clientHeight) {
    if (!width || !height) return {};
    const float scale = (std::min)(float(clientWidth) / width, float(clientHeight) / height);
    return {(clientWidth - width * scale) / 2, (clientHeight - height * scale) / 2, scale};
}

// Whether the picture really is on the screen. Windows reports success for a
// layer that shows nothing, so a coarse copy of the screen is compared with it.
enum class Seen { Unknown, No, Yes };
constexpr unsigned kLookWidth = 32, kLookHeight = 18;
using Look = std::array<float, kLookWidth * kLookHeight>; // mean brightness, 0-255
inline Look LookOf(const std::uint8_t* bgra, std::size_t stride, unsigned width, unsigned height) {
    Look look{};
    constexpr unsigned kSamples = 8; // per side of a cell
    for (unsigned y = 0; y < kLookHeight * kSamples; ++y) {
        const auto* row = bgra + std::size_t((y * 2 + 1) * std::uint64_t(height) / (kLookHeight * kSamples * 2)) * stride;
        for (unsigned x = 0; x < kLookWidth * kSamples; ++x) {
            const auto* pixel = row + std::size_t((x * 2 + 1) * std::uint64_t(width) / (kLookWidth * kSamples * 2)) * 4;
            look[y / kSamples * kLookWidth + x / kSamples] += (pixel[0] + pixel[1] * 2 + pixel[2]) / (4.f * kSamples * kSamples);
        }
    }
    return look;
}
// Correlation, because HDR or a night mode changes brightness but not the
// drawing. The movement of the characters is small beside it.
inline Seen Compare(const Look& wanted, const Look& seen) {
    constexpr float cells = float(kLookWidth * kLookHeight);
    float meanWanted = 0, meanSeen = 0;
    for (std::size_t i = 0; i < wanted.size(); ++i) { meanWanted += wanted[i]; meanSeen += seen[i]; }
    meanWanted /= cells; meanSeen /= cells;
    float both = 0, varWanted = 0, varSeen = 0;
    for (std::size_t i = 0; i < wanted.size(); ++i) {
        const float a = wanted[i] - meanWanted, b = seen[i] - meanSeen;
        both += a * b; varWanted += a * a; varSeen += b * b;
    }
    // A nearly even picture tells nothing.
    if (varWanted < 9.f * cells) return Seen::Unknown;
    if (varSeen < cells) return Seen::No;
    return both > .5f * std::sqrt(varWanted) * std::sqrt(varSeen) ? Seen::Yes : Seen::No;
}

// When the opened screen may replace the loading picture. Called once for
// every frame the game has presented after the screen was opened.
class RevealGate {
    unsigned presented = 0, withoutWorld = 0;
    std::uint64_t worldDraws = 0;
public:
    // held: the renderer still covers the world with its own copy of the picture.
    bool Presented(bool held, std::uint64_t draws) {
        withoutWorld = presented && draws == worldDraws ? withoutWorld + 1 : 0;
        worldDraws = draws;
        ++presented;
        if (presented < 2) return false;
        // The global map draws no world, its hold would never be released. The
        // last limit only guards against a hold that is never reported as over.
        return !held || withoutWorld >= 5 || presented >= 1200;
    }
};
}
