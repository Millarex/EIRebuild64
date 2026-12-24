#pragma once
#include <cstdint>

namespace OwnedRender {
// Renderer load-reveal requests use the game's existing combat-pause command.
// A request belongs to one local mission epoch, never to a saved/new world.
class LoadRevealPause {
    std::uint64_t decided = 0, owner = 0, lastCompletion = 0;
    unsigned stalledDraws = 0;
    std::uint64_t releasing = 0, settled = ~std::uint64_t(0);
    unsigned releaseDraws = 0;
public:
    enum class Event { none, paused, already_paused, resumed, retry_resume };
    // The picture is gone and the game has seen our pause end. A modal window opened
    // earlier would remember that pause as the player's own and keep it on closing.
    bool Settled(std::uint64_t epoch) const { return settled == epoch; }
    template<class SetPause>
    Event Update(std::uint64_t completed, std::uint64_t epoch, bool hold,
                 bool localMission, bool paused, SetPause&& set) {
        const Event event = Step(completed, epoch, hold, localMission, paused, set);
        if (event == Event::resumed) { releasing = epoch; releaseDraws = 0; }
        else if (releasing && releasing != epoch) releasing = 0;
        else if (releasing) {
            // The player may pause at the same moment: do not wait for ever.
            if (!paused || ++releaseDraws >= 60) { releasing = 0; settled = epoch; }
        } else if (!hold && !owner) settled = epoch;
        return event;
    }
private:
    template<class SetPause>
    Event Step(std::uint64_t completed, std::uint64_t epoch, bool hold,
                 bool localMission, bool paused, SetPause&& set) {
        if (!localMission || !epoch) { owner = 0; return Event::none; }
        if (owner && owner != epoch) owner = 0;
        // A slow GPU can keep making progress for much longer than six seconds.
        stalledDraws = owner && completed == lastCompletion ? stalledDraws + 1 : 0;
        lastCompletion = completed;
        if (stalledDraws >= 30) hold = false;
        if (hold && epoch != decided) {
            if (paused) { decided = epoch; return Event::already_paused; }
            if (set(true)) { decided = owner = epoch; return Event::paused; }
            return Event::none; // Missing player: retry when the source is ready.
        }
        if (!hold && owner == epoch) {
            // Commands are asynchronous. Send the cancellation even if the
            // client has not observed the initial pause yet; retry on failure.
            if (!set(false)) return Event::retry_resume;
            owner = 0; return Event::resumed;
        }
        return Event::none;
    }
};
using SetLoadPause = bool (*)(void*, bool);
bool E2LoadRevealHeld(std::uint64_t epoch) noexcept;
// Игровой поток: картинка загрузки ушла, и пауза, которую она держала, снята.
bool E2LoadRevealSettled(std::uint64_t epoch) noexcept;
void E2LoadRevealFrame(std::uint64_t epoch, bool localMission, bool paused,
                      SetLoadPause set, void* context) noexcept;
}
