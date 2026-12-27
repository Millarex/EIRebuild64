#include "doctest/doctest.h"
#include "Game/dx11/ScopedRenderStates.h"
#include "external/owned-renderer/Source/embedded_figure_run.h"

using Run = owned::EmbeddedFigureRun;

TEST_SUITE_BEGIN("Интерфейс");

TEST_CASE("Карточка лагеря возвращает состояния отрисовки как были, незаданное остаётся незаданным")
{
    // 23 is ZFUNC: the game never sets it, and a zero left there took the
    // terrain out of the depth prepass after the first camp.
    std::map<int, unsigned long> states{{7, 0}, {14, 1}};
    const auto before = states;
    {
        const ScopedRenderStates<unsigned long> scope(states, {{7, 1}, {14, 0}, {23, 4}});
        CHECK(states[7] == 1);
        CHECK(states[14] == 0);
        CHECK(states[23] == 4);
    }
    CHECK(states == before);
    CHECK(states.count(23) == 0);
}

// 23.12.2026: каждая фигура интерфейса отправлялась отдельно, это стоило около 4,7 мс на кадр.
TEST_CASE("Обычная фигура интерфейса ждёт соседей, особая рисуется отдельно")
{
    Run::Figure plain;
    plain.interface_space = true;
    plain.ordered = true;
    CHECK(Run::may_wait(plain));

    const auto rejected = [&](auto change) {
        Run::Figure figure = plain;
        change(figure);
        return !Run::may_wait(figure);
    };
    CHECK(rejected([](Run::Figure& figure) { figure.interface_space = false; }));
    CHECK(rejected([](Run::Figure& figure) { figure.ordered = false; }));
    CHECK(rejected([](Run::Figure& figure) { figure.lit = true; }));
    CHECK(rejected([](Run::Figure& figure) { figure.preview = true; }));
    CHECK(rejected([](Run::Figure& figure) { figure.world = true; }));
    CHECK(rejected([](Run::Figure& figure) { figure.second_texture = true; }));
    CHECK(rejected([](Run::Figure& figure) { figure.registry_material = true; }));
}

TEST_CASE("Изменённая картинка не попадает к фигуре, которая ждёт с прежней")
{
    Run run;
    CHECK_FALSE(run.active());
    run.reserve();
    run.append(7, 1);
    CHECK(run.active());
    CHECK(run.accepts(7, 1));
    CHECK_FALSE(run.accepts(7, 2));
    CHECK(run.accepts(8, 2));

    run.clear();
    CHECK_FALSE(run.active());
    CHECK(run.accepts(7, 2));
}

TEST_CASE("Фигура без картинки ждёт вместе со всеми")
{
    Run run;
    run.reserve();
    run.append(0, 0);
    CHECK(run.active());
    CHECK(run.accepts(0, 0));
    CHECK(run.accepts(0, 5));
}

TEST_SUITE_END();
