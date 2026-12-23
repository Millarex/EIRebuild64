#include "../../external/owned-renderer/Source/terrain_slim_capture.h"

int main()
{
    owned::TerrainSlimCapture sample;
    sample.reset(41);
    auto *skipped = sample.append();
    if (!skipped || skipped->reasons || skipped->submitted)
        return 1;
    skipped->decision = "skipped_material_phase";
    auto *full = sample.append();
    if (!full || full->cover_prepasses)
        return 2;
    full->decision = "rejected";
    full->reasons = owned::TerrainSlimCapture::deferred | owned::TerrainSlimCapture::prepass;
    full->submitted = 1;
    ++sample.cover_prepasses;
    auto *slim = sample.append();
    if (!slim || slim->cover_prepasses != 1)
        return 3;
    slim->decision = "candidate";
    slim->pending = 1;
    while (sample.written < sample.batches.size())
        if (!sample.append())
            return 4;
    if (sample.append() || sample.dropped != 1 || full->submitted != 1 || slim->submitted)
        return 5;
    sample.reset(42);
    if (sample.engine_frame != 42 || sample.dropped || sample.written || sample.available ||
        sample.cover_prepasses)
        return 6;
    const auto *next = sample.append();
    return !next || next->reasons || next->submitted || next->pending;
}
