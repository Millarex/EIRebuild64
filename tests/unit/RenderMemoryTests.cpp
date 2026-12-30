#include "doctest/doctest.h"
#include "external/owned-renderer/Host/d3d12/creation_journal.h"

using d3d12::CreationJournal;
using d3d12::CreationTally;

namespace
{
constexpr std::uint64_t MiB = 1u << 20;
}

TEST_SUITE_BEGIN("Видеопамять");

// 30.12.2026, 17:47: кадр 1,7 секунды, память прыгнула на 1,3 ГБ, а журнал не назвал, кто её просил.
TEST_CASE("Крупный или долгий запрос получает свою строку, мелкий быстрый нет")
{
    CreationJournal journal;
    CHECK(journal.add(0, 1810 * MiB, 1650));
    CHECK(journal.add(0, 32 * MiB, 0.1));
    CHECK(journal.add(0, 64 * 1024, 40));
    CHECK_FALSE(journal.add(0, 16 * MiB, 0.4));
}

TEST_CASE("Мелкие запросы за секунду складываются в одну строку, если вместе их много")
{
    CreationJournal journal;
    for (int i = 0; i < 10; ++i)
        journal.add(100 + i, 8 * MiB, 0.2);
    CreationTally sum;
    CHECK_FALSE(journal.close(900, sum));
    REQUIRE(journal.close(1100, sum));
    CHECK(sum.count == 10);
    CHECK(sum.bytes == 80 * MiB);
    CHECK(sum.ms == doctest::Approx(2.0));
    CHECK_FALSE(journal.close(2200, sum));
}

TEST_CASE("Обычная мелочь журнал не засоряет и в следующую секунду не переходит")
{
    CreationJournal journal;
    CreationTally sum;
    journal.add(0, 30 * MiB, 1);
    CHECK_FALSE(journal.close(1000, sum));
    journal.add(1500, 30 * MiB, 1);
    CHECK_FALSE(journal.close(2500, sum));
}

TEST_SUITE_END();
