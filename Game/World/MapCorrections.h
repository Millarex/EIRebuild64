#pragma once
#include <cmath>
#include <cstring>

// Fixes for objects that a mod map misplaces. The map files are not ours, so the object is corrected
// while the MOB is read, equally for the game and for the navigation bake. A correction applies only to
// the exact object at the exact old place: once the map itself is changed, nothing happens.
namespace MapCorrections {
struct Height {
    int id;
    const char* model;
    float x, y, oldZ, newZ; // z is above the terrain
};
constexpr Height heights[] = {
    // zone1 with basecam.mob or dj_babur_scene.mob: a footbridge hangs 1.2 m above the only path to the
    // dragon's lair, too high to step on and too low to pass under. Lowered, it meets the path at both ends.
    {926, "stbr6", 116.246f, 220.368f, 1.207f, .1f},
};
// Returns true and the new z if the object needs a correction.
inline bool Correct(int id, const char* model, float x, float y, float& z) {
    for (const auto& fix : heights)
        if (id == fix.id && model && !std::strcmp(model, fix.model) && std::fabs(x - fix.x) < .01f &&
            std::fabs(y - fix.y) < .01f && std::fabs(z - fix.oldZ) < .01f) {
            z = fix.newZ;
            return true;
        }
    return false;
}
}
