#include "doctest/doctest.h"
#include "Game/OwnedRender/E2LoadReveal.h"
#include "Game/Media/LoadingProgress.h"
#include <vector>

using namespace Loading;
TEST_SUITE_BEGIN("Экран загрузки");

// Length of the stages of the save measured on 23.12.2026.
TEST_CASE("Надпись не идёт назад, не прыгает и не застывает")
{
    for (const Kind kind : {Kind::Start, Kind::Menu, Kind::NewGame, Kind::Zone, Kind::Save})
    {
        CAPTURE(Name(kind));
        Progress progress(kind);
        const double ends[] = {6.3, 6.8, 9.2, 14.5, 18};
        float previous = 0, largest = 0;
        for (int tick = 1; tick < 18 * 60; ++tick)
        {
            const double now = tick / 60.;
            for (int stage = 0; stage < 5; ++stage)
                if (now >= ends[stage]) progress.Enter(Stage(stage + 1), now);
            const float value = progress.Update(now);
            CHECK(value >= previous);
            if (kind == Kind::Save) CHECK(value > previous); // the stages of this very load
            largest = std::max(largest, value - previous);
            previous = value;
        }
        CHECK(previous < 1);
        CHECK(largest < .02f); // a jump of a whole frame would be .09
    }
}

TEST_CASE("Этап дольше обычного не доводит надпись до конца")
{
    Progress progress(Kind::Save);
    for (int second = 0; second < 600; ++second) progress.Update(second);
    CHECK(progress.Update(600) < .4f);
}

TEST_CASE("Пропущенные и запоздавшие этапы")
{
    Progress progress(Kind::Save);
    progress.Enter(Stage::Client, 1);
    progress.Enter(Stage::Server, 2);
    CHECK(progress.Current() == Stage::Client);
    progress.Enter(Stage::Done, 3);
    progress.Update(3);
    CHECK(progress.Update(10) == doctest::Approx(1));
}

TEST_CASE("Персонажи качаются без скачка на концах ролика")
{
    const auto position = [](double seconds) { const auto b = Sway(seconds, 12); return b.first + b.amount; };
    float previous = position(0), low = previous, high = previous;
    for (int tick = 1; tick < 60 * 20; ++tick)
    {
        const float now = position(tick / 60.);
        CHECK(std::abs(now - previous) < .12f); // 1/60 s at .15 s per frame
        low = std::min(low, now); high = std::max(high, now);
        previous = now;
    }
    CHECK(low < .1f);
    CHECK(high > 10.9f);
}

TEST_CASE("Кадры не выходят за ролик")
{
    CHECK(At(5, 0).second == 0);
    CHECK(At(5, 1).second == 0);
    const auto end = At(99, 12);
    CHECK(end.first == 10);
    CHECK(end.second == 11);
    CHECK(end.amount == doctest::Approx(1));
    CHECK(Sway(3, 1).second == 0);
}

TEST_CASE("Ролик загрузки отличается от обычного видео")
{
    CHECK(IsProgressMovie(10));
    CHECK(IsProgressMovie(12));
    CHECK_FALSE(IsProgressMovie(0));
    CHECK_FALSE(IsProgressMovie(240));
}

TEST_CASE("Полоса надписи находится по загоревшимся буквам")
{
    const unsigned width = 640, height = 360;
    const Rect band = TextBand(width, height);
    REQUIRE(band.left + band.width <= width);
    REQUIRE(band.top + band.height <= height);
    std::vector<std::uint8_t> dark(width * height * 4, 40), lit = dark;
    for (unsigned y = 10; y < 20; ++y)
        for (unsigned x = 50; x < 250; ++x)
        {
            auto* pixel = &lit[((band.top + y) * width + band.left + x) * 4];
            pixel[0] = 60; pixel[1] = 200; pixel[2] = 240;
        }
    const float before = LitText(dark.data(), width * 4, band), after = LitText(lit.data(), width * 4, band);
    CHECK(HasTextBand(before, after));
    CHECK_FALSE(HasTextBand(before, before));
    CHECK_FALSE(HasTextBand(after, before));
    CHECK(BandAlpha(0, 0, band) == 0);
    CHECK(BandAlpha(band.width - 1, band.height / 2, band) == 0);
    CHECK(BandAlpha(band.width / 2, band.height / 2, band) == 255);
}

TEST_CASE("Картинка вписывается без искажения")
{
    const auto wide = Fit(2560, 1440, 3440, 1440);
    CHECK(wide.scale == doctest::Approx(1));
    CHECK(wide.x == doctest::Approx(440));
    CHECK(wide.y == doctest::Approx(0));
    CHECK(Fit(2560, 1440, 1920, 1080).scale == doctest::Approx(.75));
}

TEST_CASE("Чёрный экран вместо картинки замечен, более тусклая картинка нет")
{
    // Windows accepted the layer on 23.12.2026, but the black bars covered it.
    const unsigned width = 320, height = 180;
    const auto paint = [&](auto brightness) {
        std::vector<std::uint8_t> pixels(width * height * 4);
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x)
                for (int channel = 0; channel < 4; ++channel)
                    pixels[(y * width + x) * 4 + channel] = std::uint8_t(brightness(x, y));
        return LookOf(pixels.data(), width * 4, width, height);
    };
    const auto picture = paint([](unsigned x, unsigned y) { return x / 40 % 2 ? 200 : y; });
    const auto black = paint([](unsigned, unsigned) { return 0; });
    CHECK(Compare(picture, picture) == Seen::Yes);
    CHECK(Compare(picture, black) == Seen::No);
    CHECK(Compare(picture, paint([](unsigned, unsigned y) { return y / 30 % 2 ? 90 : 10; })) == Seen::No);
    CHECK(Compare(picture, paint([](unsigned x, unsigned y) { return (x / 40 % 2 ? 200 : y) / 3 + 5; })) == Seen::Yes);
    CHECK(Compare(black, black) == Seen::Unknown);
}

TEST_CASE("Экран загрузки уходит, когда готов мир")
{
    RevealGate gate;
    for (unsigned frame = 0; frame < 100; ++frame) CHECK_FALSE(gate.Presented(true, frame));
    CHECK(gate.Presented(false, 100));
}

TEST_CASE("На глобальной карте мира нет, экран загрузки всё равно уходит")
{
    RevealGate gate;
    int frames = 0;
    while (!gate.Presented(true, 7) && frames < 100) ++frames;
    CHECK(frames < 10);
}
TEST_CASE("Подсказка миссии ждёт, пока уйдёт картинка загрузки и её пауза")
{
    OwnedRender::LoadRevealPause pause;
    const auto set = [](bool) { return true; };
    unsigned draws = 0;
    const auto frame = [&](std::uint64_t epoch, bool hold, bool paused) {
        pause.Update(++draws, epoch, hold, true, paused, set);
        return pause.Settled(epoch);
    };
    CHECK(!pause.Settled(1));
    CHECK(!frame(1, true, false));  // картинка на экране, просим паузу
    CHECK(!frame(1, true, true));
    CHECK(!frame(1, false, true));  // картинка ушла, пауза ещё не снята
    CHECK(!frame(1, false, true));
    CHECK(frame(1, false, false));
    CHECK(!pause.Settled(2));       // новая загрузка: снова ждать
    CHECK(frame(2, false, false));  // загрузка без картинки ничего не задерживает

    CHECK(!frame(3, true, true));   // игра уже стояла на паузе
    CHECK(frame(3, false, true));

    // Рендер завис: через 30 кадров пауза снимается, и подсказка не теряется.
    bool settled = false;
    const auto stalled = draws + 1;
    for (int i = 0; i < 40; ++i) {
        pause.Update(stalled, 4, true, true, i > 0 && i < 32, set);
        settled = pause.Settled(4);
    }
    CHECK(settled);

    // Игрок сам нажал паузу в тот же миг: ждём не вечно.
    frame(5, true, false);
    for (int i = 0; i < 70; ++i) settled = frame(5, false, true);
    CHECK(settled);
}

TEST_SUITE_END();
