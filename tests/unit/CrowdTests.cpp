#include "doctest/doctest.h"
#include "Navigation/Pinning.h"
#include "Navigation/Places.h"
#include "Navigation/SearchTurn.h"
#include "Navigation/Steering.h"
#include "Game/AI/MeleePursuit.h"
#include <map>
#include <string>
#include <vector>

using namespace Navigation;

// Как бойцы ходят и встают вокруг цели. Описание: docs/engine/crowd.md.
namespace
{
constexpr float Pi = 3.14159265f;
float Flat(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }
bool Anywhere(Point) { return true; }

struct Fighter
{
    Point at;
    int side = 1;
    float radius = .4f, speed = .13f, heading = 0;
    bool still = false;
    // Место: у какой цели, под каким углом и как далеко.
    int target = -1;
    bool taken = false, front = false;
    float angle = 0, distance = 0;
    WalkLine line;
    unsigned age = 0, busy = 0;
    int hits = 0;
};

// Ровное поле с настоящими правилами шага и мест. Удар условный: 25 шагов на месте.
struct Field
{
    std::vector<Fighter> fighters;
    unsigned tick = 0;
    float gap = .15f; // просвет между телами, через который достаёт удар, как в игре

    int Add(Point at, int side, float radius, bool still = false)
    {
        Fighter one;
        one.at = at, one.side = side, one.radius = radius, one.still = still;
        fighters.push_back(one);
        return int(fighters.size()) - 1;
    }
    Point PlaceOf(const Fighter& one) const
    {
        const Point center = fighters[one.target].at;
        return {center.x + one.distance * std::cos(one.angle), center.y + one.distance * std::sin(one.angle), 0};
    }
    std::vector<PlaceBody> Bodies(int id) const
    {
        std::vector<PlaceBody> bodies;
        for (int i = 0; i < int(fighters.size()); ++i)
            if (i != id)
                bodies.push_back({i, fighters[i].at, fighters[i].radius, fighters[i].side == fighters[id].side, fighters[i].busy > 0});
        return bodies;
    }
    std::vector<TakenPlace> Taken(int id) const
    {
        std::vector<TakenPlace> taken;
        for (int i = 0; i < int(fighters.size()); ++i)
            if (i != id && fighters[i].taken && fighters[i].side == fighters[id].side)
                taken.push_back({i, PlaceOf(fighters[i]), fighters[i].radius});
        return taken;
    }
    PlaceAsk Ask(int id, int target) const
    {
        PlaceAsk ask;
        ask.id = id, ask.target = target, ask.from = fighters[id].at, ask.center = fighters[target].at;
        ask.radius = fighters[id].radius, ask.targetRadius = fighters[target].radius;
        ask.reach = ask.radius + ask.targetRadius + gap;
        return ask;
    }
    void Evict(int id, Point at)
    {
        for (int i = 0; i < int(fighters.size()); ++i)
        {
            auto& other = fighters[i];
            if (i != id && other.side == fighters[id].side && other.taken && !Outranks(other.radius, fighters[id].radius) &&
                Flat(PlaceOf(other), at) < other.radius + fighters[id].radius - .02f)
                other.taken = false;
        }
    }
    bool Book(int id, int target, bool front)
    {
        auto ask = Ask(id, target);
        ask.front = front;
        Place place;
        if (!FindPlace(ask, Bodies(id), Taken(id), Anywhere, place))
            return false;
        auto& one = fighters[id];
        one.target = target, one.taken = true, one.front = front, one.angle = place.angle, one.distance = place.distance;
        Evict(id, place.at);
        return true;
    }
    void Think(int id)
    {
        auto& one = fighters[id];
        if (one.taken && one.front && PlaceFree(Ask(id, one.target), PlaceOf(one), Bodies(id), Taken(id)))
            return;
        std::vector<std::pair<float, int>> foes;
        for (int i = 0; i < int(fighters.size()); ++i)
            if (fighters[i].side != one.side)
                foes.push_back({Flat(fighters[i].at, one.at) - (i == one.target ? 6 : 0), i});
        std::sort(foes.begin(), foes.end());
        const bool rests = one.taken;
        one.taken = false;
        for (const auto& foe : foes)
            if (Book(id, foe.second, true))
                return;
        one.taken = rests;
        if (!rests && !foes.empty())
            Book(id, foes.front().second, false);
    }
    bool Claim(int id)
    {
        auto& one = fighters[id];
        const auto ask = Ask(id, one.target);
        if (Flat(one.at, ask.center) > ask.reach)
            return false;
        auto taken = Taken(id);
        taken.erase(std::remove_if(taken.begin(), taken.end(), [&](const TakenPlace& place) { return !Outranks(place.radius, one.radius); }), taken.end());
        if (!PlaceFree(ask, one.at, Bodies(id), taken))
            return false;
        one.taken = one.front = true;
        one.distance = Flat(one.at, ask.center), one.angle = std::atan2(one.at.y - ask.center.y, one.at.x - ask.center.x);
        Evict(id, one.at);
        return true;
    }
    void Walk(int id, Point goal)
    {
        auto& one = fighters[id];
        // Те же правила прихода, что в ApproachBody.
        const auto ask = Ask(id, one.target);
        if (Arrived(one.front, false, Flat(one.at, goal), Flat(one.at, ask.center), ask.reach) != Arrival::Walk)
        {
            one.age = 0;
            return;
        }
        one.line.Clear();
        one.line.Add(one.at, one.speed), one.line.Add(goal, one.speed);
        if (one.line.Empty())
            return;
        std::vector<Body> bodies;
        for (int i = 0; i < int(fighters.size()); ++i)
            if (i != id && Flat(fighters[i].at, one.at) < 4)
                bodies.push_back({fighters[i].at, fighters[i].radius, i, fighters[i].side != one.side, fighters[i].age > 0});
        Stride stride;
        stride.from = one.at, stride.aim = one.line.Aim(), stride.heading = one.heading, stride.speed = one.speed;
        stride.left = one.line.Left(one.at), stride.age = ++one.age, stride.radius = one.radius, stride.id = id;
        Pace behind;
        for (auto manner : {Manner::Easy, Manner::Direct, Manner::Exact})
        {
            const auto pace = Steer(stride, bodies, manner);
            if (pace.follows && !behind.follows)
                behind = pace;
            if (pace.blocker >= 0)
                continue;
            one.at = pace.to, one.heading = pace.heading;
            return;
        }
        if (behind.follows)
            one.at = behind.to, one.heading = behind.heading;
        else
            one.age = 0;
    }
    void Step()
    {
        for (int id = 0; id < int(fighters.size()); ++id)
        {
            auto& one = fighters[id];
            if (one.still)
                continue;
            if (one.busy)
            {
                --one.busy;
                continue;
            }
            if ((tick + id * 3) % 11 == 0)
                Think(id);
            if (one.target < 0)
                continue;
            if (one.front && Claim(id))
            {
                one.busy = 25, one.age = 0;
                ++one.hits;
                continue;
            }
            if (one.taken)
                Walk(id, PlaceOf(one));
        }
        ++tick;
    }
    int Strikers(int target, float from, float to) const
    {
        int count = 0;
        for (const auto& one : fighters)
            count += one.target == target && one.front && one.hits && one.radius >= from && one.radius < to;
        return count;
    }
};

Field Around(std::vector<std::pair<int, float>> groups)
{
    Field field;
    field.Add({}, 0, .65f, true);
    for (const auto& group : groups)
        for (int i = 0; i < group.first; ++i)
        {
            const float angle = .4f + i * 2 * Pi / group.first, away = group.second > 1 ? 6.f : 10.f;
            field.Add({away * std::cos(angle), away * std::sin(angle), 0}, 1, group.second);
        }
    for (int i = 0; i < 600; ++i)
        field.Step();
    return field;
}
} // namespace

TEST_SUITE_BEGIN("Толпа");

TEST_CASE("Вокруг героя помещается столько врагов, сколько позволяет размер")
{
    // Размеры тел из журнала игры, орк принят.
    const auto small = [](int count, float radius) { return Around({{count, radius}}).Strikers(0, 0, 9); };
    const int goblins = small(12, .55f), humans = small(12, .45f), orcs = small(12, .6f), boars = small(10, .7f), ogres = small(7, 1.59f);
    CAPTURE(goblins);
    CAPTURE(humans);
    CAPTURE(orcs);
    CAPTURE(boars);
    CAPTURE(ogres);
    CHECK((goblins >= 5 && goblins <= 6));
    CHECK((humans >= 5 && humans <= 7));
    CHECK((orcs >= 5 && orcs <= 6));
    CHECK((boars >= 4 && boars <= 5));
    CHECK(ogres == 3);
}

TEST_CASE("Мелкие сами уступают место крупному")
{
    const auto one = Around({{8, .6f}, {1, 1.59f}});
    CHECK(one.Strikers(0, 1, 9) == 1);
    const int beside = one.Strikers(0, 0, 1);
    CAPTURE(beside);
    CHECK((beside >= 3 && beside <= 4));
    const auto two = Around({{8, .6f}, {2, 1.59f}});
    CHECK(two.Strikers(0, 1, 9) == 2);
    const int left = two.Strikers(0, 0, 1);
    CAPTURE(left);
    CHECK((left >= 1 && left <= 3)); // двое или трое, смотря как встали людоеды
}

TEST_CASE("Бьющие не стоят друг в друге, лишние ждут вторым рядом")
{
    const auto field = Around({{12, .55f}});
    int resting = 0;
    for (std::size_t i = 1; i < field.fighters.size(); ++i)
    {
        const auto& one = field.fighters[i];
        if (!one.front)
        {
            ++resting;
            CHECK(Flat(one.at, {}) > .65f + .55f + field.gap);
        }
        for (std::size_t j = 1; j < i; ++j)
            if (one.front && field.fighters[j].front)
                CHECK(Flat(one.at, field.fighters[j].at) > .55f * 2 - .05f);
    }
    CHECK(resting >= 6);
}

TEST_CASE("Кому не хватило места у героя, тот бьёт спутника")
{
    Field field;
    field.Add({}, 0, .65f, true);
    field.Add({3.5f, 4.5f, 0}, 0, .45f, true);
    for (int i = 0; i < 12; ++i)
        field.Add({-14.f - i % 4, float(i / 4 - 1), 0}, 1, .55f);
    for (int i = 0; i < 700; ++i)
        field.Step();
    CHECK(field.Strikers(0, 0, 9) >= 4);
    CHECK(field.Strikers(1, 0, 9) >= 4);
}

// Модель 30.12.2026: пара своих три секунды стояла друг в друге и била.
TEST_CASE("В бою 25 на 25 двое своих не бьют из одной точки")
{
    Field field;
    for (int i = 0; i < 50; ++i)
        field.Add({(i % 2 ? 1 : -1) * (8 + (i / 2 / 10) * 1.2f), ((i / 2) % 10 - 4.5f) * 1.2f, 0}, i % 2, .4f);
    std::map<std::pair<int, int>, int> together;
    int longest = 0, hits = 0;
    float pierced = 0;
    for (int step = 0; step < 900; ++step)
    {
        field.Step();
        for (int i = 0; i < 50; ++i)
            for (int j = 0; j < i; ++j)
            {
                const auto &a = field.fighters[i], &b = field.fighters[j];
                const float apart = Flat(a.at, b.at);
                if (a.side != b.side)
                    pierced = std::max(pierced, .8f - apart);
                else if (a.busy && b.busy && apart < .7f)
                    longest = std::max(longest, ++together[{i, j}]);
                else
                    together[{i, j}] = 0;
            }
    }
    for (const auto& one : field.fighters)
        hits += one.hits;
    CAPTURE(longest);
    CHECK(longest <= 1);
    CHECK(pierced < .03f); // чужие друг для друга твёрдые
    CHECK(hits > 300);
}

TEST_CASE("Бегущие следом не слипаются в одного")
{
    Field field;
    const int hero = field.Add({}, 0, .4f, true);
    for (int i = 0; i < 12; ++i)
        field.Add({-6.f - i % 4, float(i / 4 - 1), 0}, 1, .4f);
    int close = 0, pairs = 0;
    for (int step = 0; step < 500; ++step)
    {
        field.fighters[hero].at.x += .12f;
        field.Step();
        for (int i = 1; i <= 12; ++i)
            for (int j = 1; j < i; ++j)
                ++pairs, close += Flat(field.fighters[i].at, field.fighters[j].at) < .4f;
    }
    CAPTURE(close);
    CAPTURE(pairs);
    CHECK(close * 50 < pairs); // меньше двух процентов
}

// Журнал 30.12.2026, 16:03 и 16:08: боец останавливался в 9 см от места, удар не доставал, и оба стояли.
TEST_CASE("Кто дошёл до места, тот достаёт ударом")
{
    for (const float radius : {.45f, .55f, .6f, .7f, 1.59f})
        for (const float gap : {.03f, .15f, .4f, 1.f})
        {
            PlaceAsk ask;
            ask.id = 1, ask.from = {5, 1, 0}, ask.radius = radius, ask.targetRadius = .65f, ask.reach = radius + .65f + gap;
            Place place;
            REQUIRE(FindPlace(ask, {}, {}, Anywhere, place));
            CHECK(place.distance > radius + .65f);
            CHECK(place.distance + .02f <= ask.reach + .01f);
            // Рядом с местом, но удар ещё не достаёт: идти дальше, а не стоять.
            CHECK(Arrived(true, false, .09f, ask.reach + .01f, ask.reach) == Arrival::Walk);
        }
    CHECK(Arrived(true, false, .05f, 1.3f, 1.35f) == Arrival::Here);
    CHECK(Arrived(true, false, .01f, 1.4f, 1.35f) == Arrival::Useless); // место негодное, искать другое
    CHECK(Arrived(true, true, .01f, 1.4f, 1.35f) == Arrival::Here);     // цель уходит, место уйдёт с ней
    CHECK(Arrived(false, false, .09f, 3, 1.35f) == Arrival::Here);      // второй ряд просто ждёт
}

// Журнал 30.12.2026, 16:10: маршрут кончался каждые два шага, герой мелко перебирал ногами.
TEST_CASE("За убегающим бегут ровно, маршрут не кончается через шаг")
{
    CHECK(ChaseLead(0, .13f, .12f) == 14);
    CHECK(ChaseLead(1, .13f, .05f) == 14);
    CHECK(ChaseLead(4, .13f, .1f) == 64);
    CHECK(ChaseLead(4, .1f, .13f) == 64);
    CHECK(ChaseLead(.3f, .13f, -.1f) == 2); // идёт навстречу: далеко вперёд не целимся
    CHECK(ChaseLead(0, .13f, 0) == 2);

    const float speed = .13f, flee = .11f, touch = 1.2f;
    Point foe{1.3f, 0, 0}, at{}, goal{};
    float heading = 0, slowest = 1, widest = 0;
    int stops = 0;
    for (int step = 0; step < 200; ++step)
    {
        foe.x += flee;
        if (step % 9 == 0) // место у цели через ChaseLead шагов, решение раз в 9 шагов
            goal = {foe.x + 14 * flee - touch - .06f, 0, 0};
        Stride stride;
        stride.from = at, stride.aim = goal, stride.left = Flat(at, goal), stride.heading = heading;
        stride.speed = speed, stride.radius = .65f, stride.age = step, stride.chased = 7;
        const std::vector<Body> bodies{{foe, .55f, 7, true, true}};
        Pace pace, behind;
        bool walked = false;
        for (auto manner : {Manner::Easy, Manner::Direct, Manner::Exact})
        {
            pace = Steer(stride, bodies, manner);
            if (pace.follows && !behind.follows)
                behind = pace;
            if (pace.blocker < 0)
            {
                walked = true;
                break;
            }
        }
        if (!walked)
            pace = behind;
        if (!walked && !behind.follows)
        {
            ++stops;
            continue;
        }
        slowest = std::min(slowest, Flat(at, pace.to));
        at = pace.to, heading = pace.heading;
        widest = std::max(widest, std::fabs(at.y));
        CHECK(Flat(at, foe) >= touch - .001f);
    }
    CAPTURE(widest);
    CAPTURE(slowest);
    CHECK(stops == 0);
    CHECK(slowest > flee * .9f);
    CHECK(widest < .01f); // раньше герой вилял за спиной: до полуметра в стороны
}

namespace
{
struct Escape { int blocked = -1, sides = 0, overlaps = 0; float covered = 0; };
// Герой бежит по прямой, за ним гонятся. Правила решений те же, что в ApproachBody.
Escape Chase(int pursuers, float faster, float dash, bool turns = false)
{
    const float hero = .14f, radius = .55f, body = .65f, touch = radius + body;
    std::vector<Fighter> all(1 + pursuers);
    all[0].radius = body, all[0].speed = hero, all[0].side = 0;
    for (int i = 1; i <= pursuers; ++i)
        all[i].at = {-1.5f - .7f * i, (i % 2 ? .5f : -.5f) * i, 0}, all[i].radius = radius, all[i].speed = hero * faster;
    std::vector<Point> goals(all.size());
    std::vector<bool> behind(all.size());
    const auto route = [&](float x) { return Point{x, turns ? 3 * std::sin(x * .15f) : 0, 0}; };
    Pincer pincer;
    Escape result;
    Point last = all[0].at;
    int slow = 0;
    for (unsigned tick = 0; tick < 900; ++tick)
    {
        const auto future = [&](int ticks) { return route(all[0].at.x + hero * ticks); };
        const Point now = future(0), later = future(10);
        const auto runner = Running({all[0].at.x, all[0].at.y, 0}, {all[0].at.x + later.x - now.x, all[0].at.y + later.y - now.y, 0}, 10);
        for (int id = 0; id < int(all.size()); ++id)
        {
            auto& one = all[id];
            float speed = one.speed;
            if (!id)
                goals[0] = route(one.at.x + 1.5f), behind[0] = false;
            else
            {
                bool followed = false;
                for (int i = 1; i < int(all.size()); ++i)
                    followed |= i != id && !pincer.Holds(i, tick) && Flat(all[i].at, all[0].at) < Flat(one.at, all[0].at);
                if (!((tick + id * 3) % 9))
                {
                    const int side = pincer.Take(id, one.at, one.speed, runner, touch, followed, tick);
                    behind[id] = !side;
                    if (side)
                        goals[id] = OvertakeGoal(one.at, one.speed, side, runner, touch, future);
                    else
                    {
                        const Point there = future(14);
                        const float away = Flat(one.at, all[0].at);
                        goals[id] = {there.x + (one.at.x - all[0].at.x) / away * (touch + .06f), there.y + (one.at.y - all[0].at.y) / away * (touch + .06f), 0};
                    }
                }
                if (!behind[id] && BlocksWay(runner, one.at, touch))
                {
                    one.age = 0;
                    continue;
                }
                if (pincer.Dashes(id, tick))
                    speed *= dash;
            }
            std::vector<Body> bodies;
            for (int i = 0; i < int(all.size()); ++i)
                if (i != id && Flat(all[i].at, one.at) < 4)
                    bodies.push_back({all[i].at, all[i].radius, i, all[i].side != one.side, all[i].age > 0});
            Stride stride;
            stride.from = one.at, stride.aim = goals[id], stride.heading = one.heading, stride.speed = speed;
            stride.left = Flat(one.at, goals[id]), stride.age = ++one.age, stride.radius = one.radius, stride.id = id;
            stride.chased = behind[id] ? 0 : -1;
            Pace follow;
            bool walked = false;
            for (auto manner : {Manner::Easy, Manner::Direct, Manner::Exact})
            {
                const auto pace = Steer(stride, bodies, manner);
                if (pace.follows && !follow.follows)
                    follow = pace;
                if (pace.blocker >= 0)
                    continue;
                one.at = pace.to, one.heading = pace.heading, walked = true;
                break;
            }
            if (!walked && follow.follows)
                one.at = follow.to, one.heading = follow.heading;
            else if (!walked)
                one.age = 0;
            if (id && Flat(one.at, all[0].at) < touch - .01f)
                ++result.overlaps;
        }
        slow = all[0].at.x - last.x < hero * .4f ? slow + 1 : 0;
        last = all[0].at;
        if (slow >= 10)
        {
            result.blocked = int(tick);
            for (int id = 1; id < int(all.size()); ++id)
                if (Along(runner, all[id].at) > 0)
                    result.sides |= Aside(runner, all[id].at) > 0 ? 1 : 2;
            break;
        }
    }
    result.covered = all[0].at.x;
    return result;
}
}

// Отзыв 30.12.2026: враги быстрее героя, а спереди не зажимают, все бегут следом.
TEST_CASE("Быстрые враги обгоняют бегущего и закрывают дорогу спереди")
{
    for (float faster : {1.f, 1.03f})
        CHECK(Chase(4, faster, 1).blocked == -1); // не быстрее героя: бегут следом
    CHECK(Chase(1, 1.15f, 1).blocked == -1);      // один бежит следом
    for (bool turns : {false, true})
        for (float faster : {1.07f, 1.1f, 1.15f})
        {
            CAPTURE(turns);
            CAPTURE(faster);
            const auto plain = Chase(4, faster, 1, turns), dash = Chase(4, faster, 1.3f, turns);
            MESSAGE("обогнали за ", plain.blocked * .033f, " с, с рывком 30% за ", dash.blocked * .033f, " с, стороны ", plain.sides);
            CHECK(plain.blocked > 0);
            CHECK(dash.blocked > 0);
            CHECK(dash.blocked <= plain.blocked);
            CHECK(plain.overlaps + dash.overlaps == 0);
        }
}

TEST_CASE("Поворот на ходу плавный: ни остановки на углу, ни рывка")
{
    WalkLine line;
    line.Add({0, 0, 0}, .13f), line.Add({4, 0, 0}, .13f), line.Add({4, 4, 0}, .13f);
    Stride stride;
    stride.speed = .13f, stride.radius = .4f;
    float slowest = 1;
    int steps = 0;
    for (; steps < 200 && Flat(stride.from, line.End()) > .001f; ++steps)
    {
        line.Pass(stride.from);
        stride.aim = line.Aim(), stride.left = line.Left(stride.from), ++stride.age;
        const auto pace = Steer(stride, {}, Manner::Easy);
        CHECK(std::fabs(Turned(stride.heading, pace.heading)) <= stride.turn + .0001f);
        if (stride.left > .3f)
            slowest = std::min(slowest, pace.speed);
        stride.from = pace.to, stride.heading = pace.heading;
    }
    CHECK(steps < 75); // прямой счёт 62 шага
    CHECK(slowest > .05f);
}

TEST_CASE("Линия маршрута знает, где боец окажется, если ему не помешают")
{
    WalkLine line;
    CHECK(line.Empty());
    line.Add({0, 0, 0}, .1f), line.Add({2, 0, 0}, .1f), line.Add({3, 0, 0}, .2f), line.Add({3, 2, 0}, .2f);
    CHECK(line.Left({0, 0, 0}) == doctest::Approx(5));
    CHECK(line.Aim().x == doctest::Approx(3)); // точка на прямой поворотом не считается
    CHECK(line.Aim().y == doctest::Approx(0));
    Point direction;
    const auto later = line.Ahead({0, 0, 0}, 35, direction); // 20 шагов до (2, 0), 10 до (3, 0), ещё 5 вверх
    CHECK(later.x == doctest::Approx(3));
    CHECK(later.y == doctest::Approx(1));
    CHECK(direction.y == doctest::Approx(1));
    line.Pass({2.5f, .3f, 0}); // оттеснили вбок, но точка пройдена
    CHECK(line.Speed() == doctest::Approx(.1f).epsilon(1.1));
    CHECK(line.Left({2.5f, 0, 0}) == doctest::Approx(2.5f));
}

TEST_CASE("Просвет в кольце находится, сплошное кольцо закрыто")
{
    std::vector<Body> ring;
    for (int i = 0; i < 6; ++i)
        ring.push_back({{1.1f * std::cos(i * Pi / 3), 1.1f * std::sin(i * Pi / 3), 0}, .5f, i, true, false});
    float heading = 0;
    CHECK_FALSE(FindGap({}, .45f, 0, ring, heading));
    ring.erase(ring.begin() + 1); // ушёл тот, что стоял под 60 градусов
    REQUIRE(FindGap({}, .45f, 0, ring, heading));
    CHECK(heading == doctest::Approx(Pi / 3).epsilon(.1));
    for (auto& body : ring)
        body.solid = false; // свои дорогу не закрывают
    CHECK(FindGap({}, .45f, 0, ring, heading));
    CHECK(heading == doctest::Approx(0));
}

// Bug found on 2026-12-30 on the bridge at (172, 147): the camp guards talk to the hero and a map script turns him
// back, "to where he was 15 steps ago", every two steps while he is within 5 m of the bridge. The past was taken
// for the present, so he was told to go where he stood and ignored every click until the talk ended.
TEST_CASE("Скрипт отводит героя назад, а не держит на месте")
{
    const Point bridge{0, 0, 0};
    for (bool remembers : {true, false})
    {
        CAPTURE(remembers);
        Trail trail;
        Stride stride;
        stride.from = {-9, 0, 0}, stride.aim = {9, 0, 0}, stride.speed = .14f, stride.radius = .65f;
        unsigned next = 0, inside = 0;
        for (unsigned tick = 0; tick < 300; ++tick)
        {
            trail.Add(tick, stride.from);
            const bool held = Flat(stride.from, bridge) < 5;
            inside += held;
            if (held && tick >= next)
            {
                next = tick + 2;
                Point past = stride.from;
                if (remembers)
                    REQUIRE(trail.Before(15, past));
                stride.aim = past, stride.age = 0;
            }
            stride.left = Flat(stride.from, stride.aim);
            if (stride.left < .001f)
                continue;
            ++stride.age;
            const auto pace = Steer(stride, {}, Manner::Easy);
            stride.from = pace.to, stride.heading = pace.heading;
        }
        if (remembers)
        {
            CHECK(inside < 45); // about a second: he turns round and walks off
            CHECK(Flat(stride.from, bridge) > 5.5f);
        }
        else
            CHECK(inside > 200);
    }
}

TEST_CASE("След бойца обрывается, когда его переставили")
{
    Trail trail;
    Point at;
    CHECK_FALSE(trail.Before(3, at));
    for (unsigned tick = 0; tick < 50; ++tick)
        trail.Add(tick, {tick * .1f, 0, 0});
    REQUIRE(trail.Before(15, at));
    CHECK(at.x == doctest::Approx(3.4f));
    REQUIRE(trail.Before(400, at));
    CHECK(at.x == doctest::Approx(1.8f));
    trail.Add(50, {80, 0, 0});
    REQUIRE(trail.Before(15, at));
    CHECK(at.x == doctest::Approx(80));
}

TEST_CASE("Экран рисует бойца с задержкой в шаг и между шагами")
{
    MotionTrack track;
    CHECK_FALSE(track.Started());
    for (unsigned tick = 10; tick < 20; ++tick)
        track.Add(tick, {{tick * .1f, 0, 0}, 0});
    CHECK(track.At(18.5f).at.x == doctest::Approx(1.75f));
    CHECK(track.Speed(18.5f) == doctest::Approx(.1f));
    CHECK(track.At(25).at.x == doctest::Approx(1.9f)); // дальше последнего шага не выдумываем
    track.Add(20, {{50, 0, 0}, 0});                     // скрипт переставил бойца
    CHECK(track.At(20.5f).at.x == doctest::Approx(50));
}

TEST_CASE("Герой забывает цель через заданное время боя в кольце")
{
    MeleePursuit::Patience patience;
    CHECK_FALSE(patience.Over(100, 300));
    CHECK_FALSE(patience.Over(399, 300));
    CHECK(patience.Over(400, 300));
    patience.Reset(); // снова достал цель: счёт заново
    CHECK_FALSE(patience.Over(500, 300));
    patience.Reset();
    CHECK(patience.Over(600, 0)); // ползунок на нуле: забывает сразу
}

TEST_SUITE_END();
