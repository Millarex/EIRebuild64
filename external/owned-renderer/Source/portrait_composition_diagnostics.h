#pragma once

#include "d3d12_frame.h"
#include "runtime_diagnostics.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <new>

namespace owned::portrait_composition {

inline bool enabled() noexcept
{
    static const bool active = [] {
        wchar_t value[2]{};
        return RuntimeDiagnostics::Enabled() ||
               (GetEnvironmentVariableW(L"EI_PORTRAIT_COMPOSITION", value, 2) == 1 &&
                value[0] == L'1');
    }();
    return active;
}

inline bool timeline_enabled() noexcept
{
    static const bool active = [] {
        wchar_t value[2]{};
        return enabled() && GetEnvironmentVariableW(L"EI_PORTRAIT_TIMELINE", value, 2) == 1 &&
               value[0] == L'1';
    }();
    return active;
}

inline std::uint64_t qpc() noexcept
{
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return static_cast<std::uint64_t>(value.QuadPart);
}

template <class Row>
class Timeline
{
    static constexpr size_t capacity = 32768;
    std::unique_ptr<Row[]> rows_;
    size_t written_{};

public:
    Timeline() noexcept
    {
        if (timeline_enabled())
            rows_.reset(new (std::nothrow) Row[capacity]);
    }
    void add(const Row &row) noexcept
    {
        if (rows_)
            rows_[written_++ % capacity] = row;
    }
    void write(const char *name, const char *header, bool append = false) const noexcept
    {
        if (!written_)
            return;
        char path[80]{};
        sprintf_s(path, "%s-%lu.csv", name, GetCurrentProcessId());
        FILE *file = nullptr;
        if (fopen_s(&file, path, append ? "ab" : "wb") != 0 || !file)
            return;
        if (fseek(file, 0, SEEK_END) == 0 && ftell(file) == 0)
            std::fputs(header, file);
        const auto first = written_ > capacity ? written_ - capacity : 0;
        for (auto index = first; index < written_; ++index)
        {
            const auto &row = rows_[index % capacity];
            const char *separator = "";
            for (auto value : row)
            {
                std::fprintf(file, "%s%llu", separator, value);
                separator = ",";
            }
            std::fputc('\n', file);
        }
        std::fclose(file);
    }
};

class MissionScope
{
    using Row = std::array<std::uint64_t, 2>;
    struct MissionTimeline : Timeline<Row>
    {
        ~MissionTimeline() { write("portrait-mission", "begin_qpc,end_qpc\n"); }
    };
    std::uint64_t start_ = timeline_enabled() ? qpc() : 0;

public:
    ~MissionScope()
    {
        if (!start_)
            return;
        const auto end = qpc();
        static MissionTimeline timeline;
        timeline.add({ start_, end });
    }
};

// The panel submits synchronously through Visit; scene-thread records have their own scope.
inline thread_local bool drawing_portrait = false;
class PanelScope
{
    bool previous_ = drawing_portrait;

public:
    PanelScope() noexcept { drawing_portrait = true; }
    ~PanelScope() { drawing_portrait = previous_; }
};

enum class Path
{
    figure,
    records
};
enum class Context
{
    world,
    preview,
    portrait
};

struct SurfacePair
{
    std::uint64_t primary, primary_generation, secondary, secondary_generation;
    bool operator==(const SurfacePair &other) const noexcept
    {
        return same_ids(other) && primary_generation == other.primary_generation &&
               secondary_generation == other.secondary_generation;
    }
    bool same_ids(const SurfacePair &other) const noexcept
    {
        return primary == other.primary && secondary == other.secondary;
    }
};

struct Shape
{
    UINT width{}, height{}, levels{};
    DXGI_FORMAT format{};
    bool operator==(const Shape &other) const noexcept
    {
        return width == other.width && height == other.height && levels == other.levels &&
               format == other.format;
    }
};

struct Key
{
    SurfacePair surfaces;
    Shape primary, secondary;
    // Composition always uses RGBA8 and the full compute mip chain (one level at 1x1).
    bool operator==(const Key &other) const noexcept
    {
        return surfaces == other.surfaces && primary == other.primary &&
               secondary == other.secondary;
    }

    std::uint64_t output_bytes() const noexcept
    {
        std::uint64_t bytes = 0;
        UINT width = primary.width, height = primary.height;
        for (;;)
        {
            bytes += std::uint64_t{ width } * height * 4;
            if (width == 1 && height == 1)
                return bytes;
            width = (std::max)(1u, width / 2);
            height = (std::max)(1u, height / 2);
        }
    }
};

inline bool cache_enabled() noexcept
{
    static const bool enabled = [] {
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"EI_PORTRAIT_COMPOSITION_CACHE", value, 2) != 1 ||
               value[0] != L'0';
    }();
    return enabled;
}

inline bool read_shape(D3D12Frame &frame, const D3D12TextureRef &texture, Shape &shape) noexcept
{
    return texture &&
           frame.texture_info(*texture, shape.width, shape.height, shape.levels, shape.format) &&
           shape.width && shape.height && shape.levels && shape.format != DXGI_FORMAT_UNKNOWN;
}

class FrameCache
{
    Key key_{};
    D3D12TextureRef primary_, secondary_, result_;

public:
    void clear() noexcept
    {
        result_.reset();
        primary_.reset();
        secondary_.reset();
    }

    template <class Compose, class Hit>
    HRESULT resolve(const Key *key, const D3D12TextureRef &primary,
                    const D3D12TextureRef &secondary, D3D12TextureRef &output, Compose compose,
                    Hit hit)
    {
        // Holding both inputs prevents address reuse and identifies the actual resolved textures.
        if (key && result_ && primary_ == primary && secondary_ == secondary && key_ == *key)
        {
            output = result_;
            hit();
            return S_OK;
        }
        const HRESULT hr = compose();
        if (key && hr == S_OK && output)
        {
            key_ = *key;
            primary_ = primary;
            secondary_ = secondary;
            result_ = output;
        }
        return hr;
    }
};

using Clock = std::chrono::steady_clock;
inline std::uint64_t ns(Clock::duration time) noexcept
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(time).count());
}

struct Repeats
{
    std::uint64_t same{}, previous{}, same_ns{}, previous_ns{};
    void add(bool same_frame, bool previous_frame, std::uint64_t elapsed) noexcept
    {
        if (same_frame)
        {
            ++same;
            same_ns += elapsed;
        }
        else if (previous_frame)
        {
            ++previous;
            previous_ns += elapsed;
        }
    }
};

struct Counts
{
    std::uint64_t requests{}, unavailable{}, hits{}, ok{}, pending{}, failed{}, other{},
        composition_ns{};
    std::uint64_t overhead_ns{}, unknown_key{}, dropped_keys{}, generation_changes{},
        shape_changes{};
    std::uint64_t peak_keys{}, peak_raw_bytes{};
    std::uint64_t one_entry{}, one_entry_ns{}, entry_peak_raw_bytes{};
    Repeats base, extended;
};

class Sample
{
    static constexpr size_t capacity = 256;
    struct Frame
    {
        std::array<Key, capacity> keys{};
        size_t used{};
        std::uint64_t bytes{};
        Key last_key{};
        bool has_last_key{};
        std::uint64_t largest_output{};
        struct Matches
        {
            bool ids{}, base{}, extended{};
        };

        Matches match(const Key &key) const noexcept
        {
            Matches result{};
            for (size_t i = 0; i < used; ++i)
            {
                if (!keys[i].surfaces.same_ids(key.surfaces))
                    continue;
                result.ids = true;
                if (!(keys[i].surfaces == key.surfaces))
                    continue;
                result.base = true;
                if (keys[i] == key)
                {
                    result.extended = true;
                    break;
                }
            }
            return result;
        }
    };
    struct History
    {
        Frame frames[2];
    };
    Counts counts_[2][3]{};
    History portrait_[2]{};
    size_t current_{};
    std::uint64_t frames_{}, boundary_ns_{}, world_epoch_{};
    using Row = std::array<std::uint64_t, 17>;
    Timeline<Row> timeline_;
    Counts figure_previous_{};
    std::uint64_t begin_qpc_{};

    void record_frame(std::uint64_t end) noexcept
    {
        if (!begin_qpc_)
            return;
        const auto &v = counts_[0][2];
        const auto &prev = figure_previous_;
        const auto &frame = portrait_[0].frames[current_];
        timeline_.add(
            { begin_qpc_, end, v.requests - prev.requests, v.hits - prev.hits, v.ok - prev.ok,
              v.composition_ns - prev.composition_ns, v.extended.same - prev.extended.same,
              v.extended.previous - prev.extended.previous,
              v.extended.same_ns - prev.extended.same_ns, v.one_entry - prev.one_entry,
              v.one_entry_ns - prev.one_entry_ns, v.generation_changes - prev.generation_changes,
              frame.used, frame.bytes, frame.largest_output, v.unknown_key - prev.unknown_key,
              v.dropped_keys - prev.dropped_keys });
        figure_previous_ = v;
    }

public:
    void begin_frame(std::uint64_t world_epoch) noexcept
    {
        const auto start = Clock::now();
        if (timeline_enabled())
        {
            const auto now = qpc();
            record_frame(now);
            begin_qpc_ = now;
        }
        ++frames_;
        current_ ^= 1;
        for (auto &history : portrait_)
        {
            history.frames[current_].used = 0;
            history.frames[current_].bytes = 0;
            history.frames[current_].has_last_key = false;
            history.frames[current_].largest_output = 0;
            if (world_epoch != world_epoch_)
                history.frames[current_ ^ 1].used = 0;
        }
        world_epoch_ = world_epoch;
        boundary_ns_ += ns(Clock::now() - start);
    }

    Counts &counts(Path path, Context context) noexcept
    {
        return counts_[static_cast<size_t>(path)][static_cast<size_t>(context)];
    }

    std::uint64_t frames() const noexcept { return frames_; }

    void successful_composition(Path path, Counts &counts, const Key &key,
                                std::uint64_t elapsed) noexcept
    {
        auto &history = portrait_[static_cast<size_t>(path)];
        auto &frame = history.frames[current_];
        const auto same = frame.match(key);
        const auto previous = history.frames[current_ ^ 1].match(key);
        if (timeline_enabled())
        {
            if (frame.has_last_key && frame.last_key == key)
            {
                ++counts.one_entry;
                counts.one_entry_ns += elapsed;
            }
            else
            {
                frame.last_key = key;
                frame.has_last_key = true;
                const auto bytes = key.output_bytes();
                frame.largest_output = (std::max)(frame.largest_output, bytes);
                counts.entry_peak_raw_bytes = (std::max)(counts.entry_peak_raw_bytes, bytes);
            }
        }
        counts.base.add(same.base, previous.base, elapsed);
        counts.extended.add(same.extended, previous.extended, elapsed);
        if ((same.ids || previous.ids) && !(same.base || previous.base))
            ++counts.generation_changes;
        if ((same.base || previous.base) && !(same.extended || previous.extended))
            ++counts.shape_changes;
        if (same.extended)
            return;
        if (frame.used == capacity)
        {
            ++counts.dropped_keys;
            return;
        }
        frame.keys[frame.used++] = key;
        frame.bytes += key.output_bytes();
        counts.peak_keys = (std::max)(counts.peak_keys, std::uint64_t{ frame.used });
        counts.peak_raw_bytes = (std::max)(counts.peak_raw_bytes, frame.bytes);
    }

    void write() noexcept
    {
        if (begin_qpc_)
        {
            record_frame(qpc());
            timeline_.write(
                "portrait-frames",
                "begin_qpc,end_qpc,requests,hits,ok,composition_ns,same,previous,same_ns,one_entry,"
                "one_entry_ns,"
                "generation_changes,keys,raw_bytes,one_entry_raw_bytes,unknown_key,dropped_keys\n",
                true);
        }
        char path[80]{};
        sprintf_s(path, "portrait-composition-%lu.csv", GetCurrentProcessId());
        FILE *file = nullptr;
        if (fopen_s(&file, path, "ab") != 0 || !file)
            return;
        if (fseek(file, 0, SEEK_END) == 0 && ftell(file) == 0)
            std::fputs("path,context,frames,state_bytes,boundary_ns,requests,unavailable,hits,ok,"
                       "pending,failed,other,"
                       "composition_ns,overhead_ns,unknown_key,dropped_keys,generation_changes,"
                       "shape_changes,peak_keys,peak_raw_bytes,"
                       "base_same,base_previous,base_same_ns,base_previous_ns,extended_same,"
                       "extended_previous,"
                       "extended_same_ns,extended_previous_ns,one_entry,one_entry_ns,one_entry_raw_"
                       "bytes\n",
                       file);
        constexpr const char *paths[] = { "figure", "records" };
        constexpr const char *contexts[] = { "world", "preview", "portrait" };
        for (size_t p = 0; p < 2; ++p)
        {
            for (size_t c = 0; c < 3; ++c)
            {
                const auto &v = counts_[p][c];
                std::fprintf(file, "%s,%s", paths[p], contexts[c]);
                const std::uint64_t values[] = { frames_,
                                                 sizeof(Sample),
                                                 boundary_ns_,
                                                 v.requests,
                                                 v.unavailable,
                                                 v.hits,
                                                 v.ok,
                                                 v.pending,
                                                 v.failed,
                                                 v.other,
                                                 v.composition_ns,
                                                 v.overhead_ns,
                                                 v.unknown_key,
                                                 v.dropped_keys,
                                                 v.generation_changes,
                                                 v.shape_changes,
                                                 v.peak_keys,
                                                 v.peak_raw_bytes,
                                                 v.base.same,
                                                 v.base.previous,
                                                 v.base.same_ns,
                                                 v.base.previous_ns,
                                                 v.extended.same,
                                                 v.extended.previous,
                                                 v.extended.same_ns,
                                                 v.extended.previous_ns,
                                                 v.one_entry,
                                                 v.one_entry_ns,
                                                 v.entry_peak_raw_bytes };
                for (auto value : values)
                    std::fprintf(file, ",%llu", value);
                std::fputc('\n', file);
            }
        }
        std::fclose(file);
    }
};

class Request
{
    Sample *sample_;
    Path path_;
    Context context_;
    Counts *counts_ = nullptr;
    bool finished_{};

public:
    Request(Sample *sample, Path path, bool preview) noexcept
        : sample_(sample)
        , path_(path)
        , context_(Context::world)
    {
        if (sample_)
        {
            const auto start = Clock::now();
            context_ = drawing_portrait ? Context::portrait
                       : preview        ? Context::preview
                                        : Context::world;
            counts_ = &sample_->counts(path_, context_);
            ++counts_->requests;
            counts_->overhead_ns += ns(Clock::now() - start);
        }
    }

    ~Request()
    {
        if (counts_ && !finished_)
            ++counts_->unavailable;
    }

    void stock_hit() noexcept
    {
        finished_ = true;
        if (counts_)
            ++counts_->hits;
    }

    template <class Compose>
    HRESULT compose(D3D12Frame &frame, const SurfacePair &pair, const D3D12TextureRef &primary,
                    const D3D12TextureRef &secondary, Compose run)
    {
        if (!counts_)
            return run();
        const auto start = Clock::now();
        const HRESULT result = run();
        const auto end = Clock::now();
        finished_ = true;
        const auto elapsed = ns(end - start);
        counts_->composition_ns += elapsed;
        if (result == S_OK)
        {
            ++counts_->ok;
            if (context_ == Context::portrait)
            {
                Key key{ pair, {}, {} };
                auto &p = key.primary;
                auto &s = key.secondary;
                if (frame.texture_info(*primary, p.width, p.height, p.levels, p.format) &&
                    frame.texture_info(*secondary, s.width, s.height, s.levels, s.format) &&
                    p.width && p.height && s.width && s.height)
                    sample_->successful_composition(path_, *counts_, key, elapsed);
                else
                    ++counts_->unknown_key;
            }
        }
        else if (result == S_FALSE || result == E_PENDING)
            ++counts_->pending;
        else if (FAILED(result))
            ++counts_->failed;
        else
            ++counts_->other;
        counts_->overhead_ns += ns(Clock::now() - end);
        return result;
    }
};

} // namespace owned::portrait_composition
