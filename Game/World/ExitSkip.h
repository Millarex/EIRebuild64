#pragma once
// Peaceful zones: the space key sends the hero running to the exit, the second
// press skips the run. The same key turns dialogue pages, so a press which was
// meant for the dialogue must not start a journey.
namespace ExitSkip
{
constexpr unsigned long DialogueGuardMs = 1000;
constexpr float EnemyRadius = 40.0f;

struct Conditions
{
    bool screenFree = false;    // no dialogue, topic list or scripted walk
    bool dialogueJustEnded = false;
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
    if (!c.screenFree || c.dialogueJustEnded || !c.heroFree || !c.exitOpen ||
        !c.peaceful || !c.nobodyApproaches || !c.reachable)
        return Action::None;
    return c.alreadyWalking ? Action::Leave : Action::Run;
}
}
