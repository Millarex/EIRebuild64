#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace owned {

// Console command "hudbatch". Off: every interface figure draws on its own, as
// before, to compare the speed and the image in one build. Not saved.
inline std::atomic<bool> batch_interface_figures{true};

// Interface figures (HUD meshes) submitted back to back wait in the native
// queue and draw in one flush, in submission order, instead of one flush per
// figure. Any other renderer work ends the run first (E1RendererFacade::Visit).
class EmbeddedFigureRun {
public:
    // What decides whether a figure may wait for its neighbours. Everything
    // else keeps its own flush: it changes per-flush state (lighting), draws
    // into the world, or composes a texture on the GPU between two draws.
    struct Figure {
        bool interface_space = false; // D3D12, after the world was composited
        bool ordered = false;         // draws in submission order
        bool lit = false;
        bool preview = false;
        bool world = false;
        bool second_texture = false;
        bool registry_material = false;
    };
    static bool may_wait(const Figure& figure) noexcept {
        return figure.interface_space && figure.ordered && !figure.lit && !figure.preview &&
               !figure.world && !figure.second_texture && !figure.registry_material;
    }

    bool active() const noexcept { return active_; }

    // A surface's next generation is uploaded into the same GPU texture, so it
    // would also repaint a figure still waiting with the previous one.
    bool accepts(std::uint64_t surface, std::uint64_t generation) const noexcept {
        return !surface || std::none_of(surfaces_.begin(), surfaces_.end(), [&](const Surface& queued) {
            return queued.id == surface && queued.generation != generation;
        });
    }

    // Room for one more figure, taken before it is queued: append cannot fail.
    void reserve() {
        if (surfaces_.size() == surfaces_.capacity())
            surfaces_.reserve((std::max)(std::size_t(64), surfaces_.size() * 2));
    }
    void append(std::uint64_t surface, std::uint64_t generation) noexcept {
        active_ = true;
        if (surface) surfaces_.push_back({surface, generation});
    }
    void clear() noexcept {
        active_ = false;
        surfaces_.clear();
    }

private:
    struct Surface {
        std::uint64_t id, generation;
    };
    std::vector<Surface> surfaces_;
    bool active_ = false;
};

} // namespace owned
