#include "doctest/doctest.h"
#include "Game/Graphics/PoseFade.h"

using namespace PoseFade;

// Плавная смена движений старых моделей. Описание: docs/engine/animation.md.
namespace
{
const int runClip = 0, strikeClip = 0, idleClip = 0;
Moment Run(double time, double phase) { return {&runClip, phase, 12, true, false, time}; }
Moment Strike(double time, double phase) { return {&strikeClip, phase, 20, false, true, time}; }
Moment Idle(double time, double phase) { return {&idleClip, phase, 40, true, false, time}; }
constexpr double Length = kMilliseconds * .015; // в шагах игры

double Angle(const std::array<float, 4>& q) { return 2 * std::acos(std::min(1.f, std::abs(q[0]))); }
double Size(const std::array<float, 4>& q) { return std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]); }
} // namespace

TEST_CASE("Прерванный удар плавно переходит в бег и заканчивается вовремя")
{
    Timer fade;
    CHECK_FALSE(fade.Advance(Strike(10, 7)));
    CHECK_FALSE(fade.Active()); // первый показ, уходить не от чего
    CHECK(fade.Advance(Run(10.25, .25)));
    CHECK(fade.Active());
    float before = fade.Weight();
    CHECK(before > 0);
    CHECK(before < .2f);
    for (double time = 10.5; time < 10 + Length; time += .25) {
        CHECK_FALSE(fade.Advance(Run(time, time - 10)));
        CHECK(fade.Weight() > before);
        before = fade.Weight();
    }
    fade.Advance(Run(10 + Length, Length));
    CHECK_FALSE(fade.Active());
    CHECK(fade.Weight() == 1);
}

TEST_CASE("Два рисования в один миг дают одну и ту же позу")
{
    Timer fade;
    fade.Advance(Idle(0, 5));
    CHECK(fade.Advance(Run(.5, 0)));
    const float weight = fade.Weight();
    CHECK_FALSE(fade.Advance(Run(.5, 0)));
    CHECK(fade.Active());
    CHECK(fade.Weight() == weight);
}

TEST_CASE("Круг бега не считается новым движением, а повтор удара считается")
{
    Timer run, strike, restarted;
    run.Advance(Run(0, 11.9));
    CHECK_FALSE(run.Advance(Run(.25, .15)));
    CHECK_FALSE(run.Active());
    strike.Advance(Strike(0, 20));
    CHECK(strike.Advance(Strike(.25, .2)));
    // Бег оборвали на середине и начали заново.
    restarted.Advance(Run(0, 6));
    CHECK(restarted.Advance(Run(.25, 0)));
}

TEST_CASE("Переход, прерванный новым движением, начинается заново")
{
    Timer fade;
    fade.Advance(Idle(0, 5));
    fade.Advance(Run(.5, 0));
    CHECK(fade.Advance(Strike(1, 0)));
    CHECK(fade.Active());
    CHECK(fade.Weight() < .5f);
}

TEST_CASE("Без перехода: давно не показывали, время назад, нейтральная поза, выключено в F10")
{
    Timer fade;
    fade.Advance(Idle(0, 5));
    CHECK_FALSE(fade.Advance(Run(kForgetTicks + .5, 0)));
    CHECK_FALSE(fade.Advance(Idle(1, 0)));
    CHECK_FALSE(fade.Advance({nullptr, 0, 0, false, false, 1.1}));
    CHECK_FALSE(fade.Advance(Run(1.2, 0)));
    CHECK_FALSE(fade.Active());
    // Стоял на последнем кадре, но был виден: переход нужен.
    fade.Touch(50);
    CHECK(fade.Advance(Idle(50.25, 0)));

    Timer off;
    milliseconds = 0;
    off.Advance(Idle(0, 5));
    CHECK_FALSE(off.Advance(Run(.25, 0)));
    CHECK_FALSE(off.Active());
    CHECK(off.Weight() == 1);
    milliseconds = kMilliseconds;
}

TEST_CASE("Удар входит быстрее бега")
{
    Timer run, strike;
    run.Advance(Idle(0, 5));
    strike.Advance(Idle(0, 5));
    run.Advance(Run(.5, 0));
    strike.Advance(Strike(.5, 0));
    CHECK(strike.Weight() > run.Weight());
}

TEST_CASE("Поворот идёт по короткой дуге и держит размер детали")
{
    const float c = std::cos(.5f), s = std::sin(.5f); // один радиан
    const std::array<float, 4> still{1, 0, 0, 0}, turned{c, s, 0, 0}, same{-c, -s, 0, 0};
    CHECK(Angle(MixRotation(still, turned, .5)) == doctest::Approx(.5));
    CHECK(Angle(MixRotation(still, same, .5)) == doctest::Approx(.5));
    CHECK(Angle(MixRotation(still, turned, 0)) == doctest::Approx(0));
    CHECK(Angle(MixRotation(still, turned, 1)) == doctest::Approx(1));
    CHECK(Size(MixRotation(still, turned, .5)) == doctest::Approx(1));
    const std::array<float, 4> small{.8f, 0, 0, 0}, large{1.2f * c, 1.2f * s, 0, 0};
    CHECK(Size(MixRotation(small, large, .5)) == doctest::Approx(1));
}
