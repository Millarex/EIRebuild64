#include "../../Game/Diagnostics/GameMemorySnapshot.h"
#include <limits>

int main()
{
    unsigned long previous = 100;
    if (GameJournal::MemoryTimerDue(false, 300100, previous) || previous != 100)
        return 1;
    if (GameJournal::MemoryTimerDue(false, 600100, previous) || previous != 100)
        return 2;
    if (GameJournal::MemoryTimerDue(true, 300099, previous) || previous != 100)
        return 3;
    if (!GameJournal::MemoryTimerDue(true, 300100, previous) || previous != 300100)
        return 4;
    if (GameJournal::MemoryTimerDue(true, 300100, previous))
        return 5;
    previous = (std::numeric_limits<unsigned long>::max)() - 99;
    if (GameJournal::MemoryTimerDue(true, 299899, previous))
        return 6;
    if (!GameJournal::MemoryTimerDue(true, 299900, previous) || previous != 299900)
        return 7;
    // The slow scan froze the game: only a failure or the end of a session may start it.
    for (const char *reason : { "periodic", "session_start", "zone_unload", "zone_loaded", "world_retired" })
        if (GameJournal::MemoryScanDue(reason))
            return 8;
    if (!GameJournal::MemoryScanDue("alloc_failure") || !GameJournal::MemoryScanDue("session_end"))
        return 9;
}
