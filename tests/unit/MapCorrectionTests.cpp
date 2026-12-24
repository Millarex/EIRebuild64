#include "doctest/doctest.h"
#include "Game/World/MapCorrections.h"

TEST_SUITE_BEGIN("Правки карт");

// Bug found on 2026-12-23: the footbridge 1.2 m above the path cut off the dragon's lair on the second visit.
TEST_CASE("Мостик у логова дракона опускается на тропу")
{
    float z = 1.2069917f; // as stored in basecam.mob
    CHECK(MapCorrections::Correct(926, "stbr6", 116.2459183f, 220.3676147f, z));
    CHECK(z == doctest::Approx(.1f));
    // The corrected object is not corrected again.
    CHECK_FALSE(MapCorrections::Correct(926, "stbr6", 116.2459183f, 220.3676147f, z));
}

TEST_CASE("Другой объект и изменённая карта остаются как есть")
{
    const auto untouched = [](int id, const char* model, float x, float y, float z) {
        const float before = z;
        return !MapCorrections::Correct(id, model, x, y, z) && z == before;
    };
    CHECK(untouched(925, "stbr6", 116.246f, 220.368f, 1.207f));
    CHECK(untouched(926, "stbr9", 116.246f, 220.368f, 1.207f));
    CHECK(untouched(926, nullptr, 116.246f, 220.368f, 1.207f));
    CHECK(untouched(926, "stbr6", 118.f, 220.368f, 1.207f));
    CHECK(untouched(926, "stbr6", 116.246f, 220.368f, 0.f));
}

TEST_SUITE_END();
