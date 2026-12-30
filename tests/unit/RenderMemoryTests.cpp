#include "doctest/doctest.h"
#include "external/owned-renderer/Host/d3d12/creation_journal.h"
#include "external/owned-renderer/Source/world_vertex_reclaim.h"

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

// 30.12.2026: кадр начинался в одном потоке, кончался в другом, у каждого был свой счёт, и разница уходила в минус.
TEST_CASE("Счёт запросов кадра один на все потоки, фоновые в него не входят")
{
    CreationJournal journal;
    journal.record(8 * MiB, 2);
    const CreationTally mark = journal.recorded();
    journal.add(0, 64 * MiB, 3);
    journal.record(16 * MiB, 4);
    const CreationTally frame = journal.recorded().since(mark);
    CHECK(frame.count == 1);
    CHECK(frame.bytes == 16 * MiB);
    CHECK(frame.ms == doctest::Approx(4));
}

// 30.12.2026, 20:03: герой прошёл полкарты, и общий буфер вершин вырос с 40 до 640 МБ: всё, мимо чего он прошёл, держало место.
TEST_CASE("Место давно не нарисованного забирают, когда буфер вот-вот удвоится")
{
    owned::WorldVertexReclaim reclaim;
    CHECK_FALSE(reclaim.due(1000, true, 100 * MiB, 160 * MiB));
    CHECK(reclaim.due(1000, true, 130 * MiB, 160 * MiB));
    CHECK_FALSE(reclaim.due(1060, true, 130 * MiB, 160 * MiB));
    CHECK(reclaim.due(1120, true, 130 * MiB, 160 * MiB));
    CHECK_FALSE(reclaim.due(2000, true, 40 * MiB, 40 * MiB));
}

TEST_CASE("Нарисованное недавно остаётся на месте")
{
    CHECK_FALSE(owned::WorldVertexReclaim::idle(5000, 5000));
    CHECK_FALSE(owned::WorldVertexReclaim::idle(5000, 4400));
    CHECK(owned::WorldVertexReclaim::idle(5000, 4399));
    CHECK_FALSE(owned::WorldVertexReclaim::idle(10, 5000));
}

TEST_CASE("За открытым инвентарём мир не рисуется, и его вершины не трогают")
{
    owned::WorldVertexReclaim reclaim;
    CHECK_FALSE(reclaim.due(5000, false, 150 * MiB, 160 * MiB));
    CHECK(reclaim.due(5001, true, 150 * MiB, 160 * MiB));
}

TEST_SUITE_END();
