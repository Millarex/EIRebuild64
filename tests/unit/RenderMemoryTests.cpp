#include "doctest/doctest.h"
#include "external/owned-renderer/Host/d3d12/creation_journal.h"
#include "external/owned-renderer/Host/d3d12/large_upload_reuse.h"
#include "external/owned-renderer/Source/world_vertex_reclaim.h"

#include <vector>

using d3d12::CreationJournal;
using d3d12::CreationTally;

namespace
{
constexpr std::uint64_t MiB = 1u << 20;

struct UploadBuffer
{
    std::uint64_t bytes, fence, used_frame;
};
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

// 30.12.2026, 21:35: дыры в земле и вытянутые треугольники. Место забрали, тень завела предмет заново,
// а цвет продолжал рисовать вершины, которые уже отдали другим.
TEST_CASE("После возврата места заново заводятся и цвет, и тень")
{
    std::uint32_t slot = 7, generation = 3; // общая ручка модели у обоих проходов
    owned::MeshRegistration colour{slot, generation}, shadow{slot, generation};
    CHECK(colour.current(slot, generation));

    ++generation; // место забрали
    CHECK_FALSE(shadow.current(slot, generation));
    ++generation; // тень завела предмет заново на том же месте таблицы
    shadow = {slot, generation};
    CHECK(shadow.current(slot, generation));
    CHECK_FALSE(colour.current(slot, generation));

    slot = 8; // предмет мог попасть и на другое место таблицы
    CHECK_FALSE(shadow.current(slot, generation));
    CHECK_FALSE(owned::MeshRegistration{}.current(UINT32_MAX, 0));
}

// 30.12.2026: ролик и окно на весь экран брали новую память под каждую картинку, до 1,7 ГБ в секунду.
TEST_CASE("Ролик обходится несколькими буферами, а после него они отдаются")
{
    using Reuse = d3d12::LargeUploadReuse;
    constexpr std::uint64_t picture = 14 * MiB + 100;
    std::vector<UploadBuffer> buffers;
    int created = 0;
    std::uint64_t frame = 1;
    const auto finish = [&](std::uint64_t completed) {
        for (std::size_t index; (index = Reuse::surplus(buffers, frame, completed)) != Reuse::kNone;)
            buffers.erase(buffers.begin() + std::ptrdiff_t(index));
    };
    for (; frame <= 1000; ++frame)
    {
        const std::uint64_t completed = frame > 3 ? frame - 3 : 0;
        for (int i = 0; i < 2; ++i)
        {
            std::size_t index = Reuse::pick(buffers, picture, completed);
            if (index == Reuse::kNone)
            {
                ++created;
                index = buffers.size();
                buffers.push_back({Reuse::rounded(picture), 0, 0});
            }
            CHECK(buffers[index].fence <= completed);
            buffers[index].fence = buffers[index].used_frame = frame;
        }
        finish(completed);
    }
    CHECK(created == 6);
    for (; frame <= 1000 + Reuse::kIdleFrames; ++frame)
        finish(frame - 3);
    CHECK(buffers.empty());
}

TEST_CASE("Берётся самый тесный свободный буфер, занятый видеокартой и слишком большой не берутся")
{
    using Reuse = d3d12::LargeUploadReuse;
    const std::vector<UploadBuffer> buffers{{8 * MiB, 9, 9}, {10 * MiB, 5, 5}, {9 * MiB, 5, 5}, {64 * MiB, 1, 1}, {6 * MiB, 1, 1}};
    CHECK(Reuse::pick(buffers, 8 * MiB, 5) == 2);
    CHECK(Reuse::pick(buffers, 8 * MiB, 9) == 0);
    CHECK(Reuse::pick(buffers, 20 * MiB, 9) == Reuse::kNone);
}

TEST_CASE("Картинки загрузки не остаются в памяти, но и не отнимаются у видеокарты раньше времени")
{
    using Reuse = d3d12::LargeUploadReuse;
    std::vector<UploadBuffer> buffers(40, UploadBuffer{16 * MiB, 10, 10});
    CHECK(Reuse::surplus(buffers, 11, 9) == Reuse::kNone);
    while (Reuse::surplus(buffers, 12, 10) != Reuse::kNone)
        buffers.pop_back();
    CHECK(buffers.size() * 16 * MiB == Reuse::kKeepBytes);
}

TEST_SUITE_END();
