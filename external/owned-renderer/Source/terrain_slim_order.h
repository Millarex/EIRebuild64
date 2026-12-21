#pragma once

namespace owned {
// Reserve an extra flat range before the steep region of each split batch.
// Original slots are monotone across batches. Check before adding any bias.
struct TerrainSlimOrder
{
    static constexpr unsigned limit = 1u << 24;
    unsigned bias = 0;

    bool reserve(unsigned first, unsigned flat, unsigned steep, bool split)
    {
        if (first > limit - bias)
            return false;
        unsigned remaining = limit - bias - first;
        if (flat > remaining || steep > remaining - flat)
            return false;
        if (split)
        {
            if (flat > remaining - flat - steep)
                return false;
            bias += flat;
        }
        return true;
    }

    static constexpr unsigned tail(unsigned original, unsigned offset)
    {
        return (original & 1u) | (offset << 1);
    }
};
} // namespace owned
