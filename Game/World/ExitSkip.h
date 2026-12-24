#pragma once
// Peaceful zones: the X key sends the hero running to the exit, the second press
// skips the run. The physical key is checked, so the keyboard layout does not matter.
namespace ExitSkip
{
constexpr unsigned KeyScanCode = 0x2D; // X
constexpr float EnemyRadius = 40.0f;

struct Conditions
{
    bool screenFree = false;    // no dialogue, topic list or scripted walk
    bool heroFree = false;      // alive, not blocked by a script or a cage
    bool exitOpen = false;      // the zone behind the exit is available
    bool peaceful = false;      // no fight and no enemy near the hero or the exit
    bool nobodyApproaches = false; // no character is on the way to talk to the hero
    bool reachable = false;     // the exit can be reached on foot right now
    bool alreadyWalking = false; // the hero is on the way to this exit
};
enum class Action { None, Run, Leave };

inline Action Decide(const Conditions &c)
{
    if (!c.screenFree || !c.heroFree || !c.exitOpen ||
        !c.peaceful || !c.nobodyApproaches || !c.reachable)
        return Action::None;
    return c.alreadyWalking ? Action::Leave : Action::Run;
}
}
