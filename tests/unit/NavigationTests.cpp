#include "doctest/doctest.h"
#include "Game/World/UseRing.h"
#include "Game/AI/MeleePursuit.h"
#include "Navigation/Blockage.h"
#include "Navigation/Build.h"
#include "Navigation/PathWorkBudget.h"
#include "Navigation/PathMarkers.h"
#include "Navigation/Pinning.h"
#include "Navigation/SearchTurn.h"
#include "Navigation/Steering.h"
#include "Navigation/Profiles.h"
#include "Navigation/Query.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace {
using namespace Navigation;

TEST_CASE("Melee recovery follows an escaping target only after impact")
{
    CHECK_FALSE(ResumeChase(false,true,4,5,4));
    CHECK_FALSE(ResumeChase(true,false,5,5,4));
    CHECK(ResumeChase(true,true,4,5,4));
    CHECK(ResumeChase(true,true,5,6,4));
    CHECK(CanRestInChase(6,5,4));
    CHECK(CanRestInChase(3,4,4));
    CHECK_FALSE(CanRestInChase(5,5,4));
}

TEST_CASE("Chase at the edge of reach does not alternate between running and resting")
{
    // A runner pulls away and drops back by a hair around a reach of 2 m.
    const float edge[] = {3.9f,4.1f,3.9f,4.1f,3.9f,4.1f,3.9f};
    int plain = 0, settled = 0;
    bool before = false, resting = false;
    for (int i = 0; i + 1 < 7; ++i) {
        const bool rest = CanRestInChase(edge[i],edge[i+1],4);
        plain += rest!=before; before = rest;
        const bool now = CanSettleInChase(resting,edge[i],edge[i+1],9,4);
        settled += now!=resting; resting = now;
    }
    CHECK(plain>=5);
    CHECK(settled==0);
    CHECK(CanSettleInChase(false,3,3.5f,3.8f,4));
    CHECK(CanSettleInChase(false,16,15,9,4)); // the target comes by itself
    CHECK(CanSettleInChase(true,3,4,9,4));
    CHECK_FALSE(CanSettleInChase(true,4,5,9,4));
}

TEST_CASE("Queue statistics keep scene waits separate across ticks")
{
    SearchTurn turns;
    CHECK(turns.Take(4,8));
    CHECK_FALSE(turns.Take(5,8,true));
    turns.EndTick();
    CHECK(turns.Take(5,9,true));
    CHECK(turns.grants==1);
    CHECK(turns.partyWait.worst==1);
    CHECK(turns.enemyWait.Mean()==0.);
    turns.EndTick();
    CHECK(turns.Take(5,10,true));
    CHECK(turns.partyWait.Mean()==.5);
}

TEST_CASE("Each candidate costs a turn and party alternates with enemies")
{
    SearchTurn turns;
    CHECK(turns.Take(1,0));
    CHECK_FALSE(turns.Take(1,0));
    CHECK_FALSE(turns.Take(2,0,true));
    CHECK_FALSE(turns.Take(1,1));
    CHECK(turns.Take(2,1,true));
    CHECK_FALSE(turns.Take(3,1,true));
    CHECK_FALSE(turns.Take(3,2,true));
    CHECK(turns.Take(1,2));
    CHECK(turns.Take(3,3,true));
}

TEST_CASE("Retreat scan includes the last sample's entire collision neighbourhood")
{
    for(float length : {0.f, 4.f, 100.f})
        CHECK(RetreatScanRadius(length)>10.f+length*1.001f);
}

TEST_CASE("A pending formation probe keeps its requested slot")
{
    CHECK(KeepFormationOffset(Status::Updating));
    CHECK(KeepFormationOffset(Status::Complete));
    CHECK_FALSE(KeepFormationOffset(Status::NoGoal));
    CHECK_FALSE(KeepFormationOffset(Status::NoPath));
}

TEST_CASE("Only a current retreat from the same start to the checked endpoint can be reused")
{
    RetreatRoute path;
    path.points.resize(2);
    path.points.back().position={5,0,1};
    CHECK(path.Valid({},{5,0,0},0));
    CHECK_FALSE(path.Valid({1,0,0},{5,0,0},0));
    CHECK_FALSE(path.Valid({},{5,0,0},1));
    CHECK_FALSE(path.Valid({},{4,0,0},0));
}

TEST_CASE("Only assigning a different leader replaces the attack")
{
    CHECK(MeleePursuit::FollowReplacesAttack(5,7));
    CHECK_FALSE(MeleePursuit::FollowReplacesAttack(5,-1));
    CHECK_FALSE(MeleePursuit::FollowReplacesAttack(5,5));
}

TEST_CASE("A weapon skill leaves the original aim and pace intact")
{
    MeleePursuit::Order<int> order{6,false};
    order.Remember(0,true,false);
    order.Remember(1,false,true);
    CHECK(order.aim==0);
    CHECK(order.run);
    order.Remember(2,false,false);
    CHECK(order.aim==2);
    CHECK_FALSE(order.run);
}

TEST_CASE("A retreat and persistent melee requests share one fair turn per tick")
{
    SearchTurn turns;
    RetreatProbe shooter;
    int counts[5]={};
    for(unsigned tick=0;tick<80;++tick) {
        int grants=0;
        shooter.Begin(tick);
        if(shooter.Full(0,turns)){++counts[0];++grants;}
        for(int id=1;id<=4;++id) if(turns.Take(id,tick)){++counts[id];++grants;}
        CHECK(grants==1);
    }
    for(int count:counts) CHECK(count>=4);
    SearchTurn abandoned;
    CHECK(abandoned.Take(1,0));
    CHECK_FALSE(abandoned.Take(2,0));
    CHECK_FALSE(abandoned.Take(3,1));
    CHECK(abandoned.Take(3,2));
}

TEST_CASE("Retreat rotates five probes and staggers full searches")
{
    RetreatProbe a,b;
    CHECK(a.Side()==0);
    CHECK(a.Side()==3);
    CHECK(a.Side()==-3);
    CHECK(a.Side()==0);
    SearchTurn turns;
    for(unsigned tick=0;tick<31;++tick) {
        REQUIRE(a.Begin(tick));
        CHECK_FALSE(a.Begin(tick));
        const auto p=a.Next(3,0);
        CHECK(std::abs(std::hypot(p.x,p.y)-1)<.001f);
        CHECK(p.x>=0);
        if(tick%5==3) CHECK(p.y==1);
        if(tick%5==4) CHECK(p.y==-1);
        b.Begin(tick);
        CHECK(a.Full(1,turns)==(tick%15==0));
        CHECK(b.Full(2,turns)==(tick%15==1));
    }
}

TEST_CASE("Path markers consume each node once across bends, duplicates and speed changes")
{
    MarkerWalker walker({{0,0,0},2},{{1,0,1},1});
    const MarkerNode tail[] = {{{1,0,1},1},{{1,2,3},2},{{3,2,3},1}};
    int reads=0, corners=0;
    auto next=[&](MarkerNode& node) {
        if(reads==3)return false;
        node=tail[reads++];
        return true;
    };
    auto corner=[&](Point){++corners;};
    Point p;
    CHECK(walker.Sample(0,p,next,corner));
    CHECK(walker.Sample(1,p,next,corner));
    CHECK(p.x==1);
    CHECK(p.y==.5f);
    CHECK(p.z==1.5f);
    CHECK(walker.Sample(3,p,next,corner));
    CHECK(p.x==2);
    CHECK_FALSE(walker.Sample(4,p,next,corner));
    CHECK(p.x==3);
    CHECK(reads==3);
    CHECK(corners==3);
}

TEST_CASE("Suppress only a repeat preview of the same move")
{
    ShownPath shown;
    CHECK_FALSE(shown.Matches(0,0));
    shown={true,3,7};
    CHECK(shown.Matches(3,7));
    CHECK_FALSE(shown.Matches(3,8));
    shown.valid=false;
    CHECK_FALSE(shown.Matches(3,7));
}

TEST_CASE("Running uses the material of shallow water, deep water or the deck above it")
{
    int costs[16] = {};
    costs[0] = -1;
    costs[4] = 614 * 20;
    costs[11] = 819 * 2;
    costs[14] = 1024;
    Location support;
    support.surface = 1;
    support.area = 11; // shallow
    CHECK(CanRunOnSupport(support,costs,12000));
    support.area = 4; // deep
    CHECK_FALSE(CanRunOnSupport(support,costs,12000));
    support.surface = 2;
    support.area = 14; // bridge
    CHECK(CanRunOnSupport(support,costs,12000));
    costs[14] = 12000;
    CHECK_FALSE(CanRunOnSupport(support,costs,12000));
    support.area = 0;
    CHECK_FALSE(CanRunOnSupport(support,costs,12000));
}

TEST_CASE("Player order survives another hit and resumes after casting")
{
    struct Enemy { bool available, attacking; };
    Enemy runner{true,false}, attacker{true,true};
    auto select = [](Enemy* order, Enemy* current, bool hit) {
        return MeleePursuit::Select(order,current,hit,
            [](Enemy* e){return e->available;}, [](Enemy* e){return e->attacking;});
    };
    CHECK(select(&runner,&attacker,true)==&runner);
    CHECK(select(&runner,nullptr,false)==&runner);
    CHECK(select(nullptr,&runner,false)==&runner);
    CHECK(select(nullptr,&runner,true)==nullptr);
    CHECK(select(nullptr,&attacker,true)==&attacker);
    CHECK(select(nullptr,nullptr,false)==nullptr);
    runner.available=false;
    CHECK(select(&runner,&runner,false)==nullptr);
}

TEST_CASE("Surrounded hero strikes a neighbour and returns to the ordered target")
{
    using MeleePursuit::Detour;
    bool blocked=false, open=false, reach=false, neighbour=false;
    int searches=0;
    auto decide = [&](bool detoured) {
        return MeleePursuit::Surrounded(detoured,[&]{return blocked;},[&]{++searches;return open;},
                                        [&]{return reach;},[&]{return neighbour;});
    };
    neighbour=true;
    CHECK(decide(false)==Detour::None); // the way is free, neighbours do not distract
    blocked=true;
    CHECK(decide(false)==Detour::Neighbour);
    neighbour=false;
    CHECK(decide(false)==Detour::None); // nobody beats the hero: keep waiting for a place
    CHECK(searches==0);
    reach=true;
    CHECK(decide(true)==Detour::Keep);
    open=true;
    CHECK(decide(true)==Detour::Return);
    open=reach=false; neighbour=true;
    CHECK(decide(true)==Detour::Neighbour); // the neighbour stepped away, the next one is close
    neighbour=false;
    CHECK(decide(true)==Detour::Return);
}

// Two flat shelves joined by a straight slope: x 0..8 is low, the slope is 6 m long, then 8 m of the high shelf.
Geometry Hill(float degrees)
{
    const float rise = std::tan(degrees * 3.14159265f / 180.f);
    const auto at = [rise](int x, int y) {
        const float along = std::min(std::max(float(x) - 8.f, 0.f), 6.f);
        return Point{float(x), float(y), along * rise};
    };
    Geometry hill;
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 22; ++x)
        {
            Triangle triangle;
            triangle.terrain = true;
            triangle.a = at(x, y), triangle.b = at(x + 1, y), triangle.c = at(x + 1, y + 1);
            hill.ground.push_back(triangle);
            triangle.b = at(x + 1, y + 1), triangle.c = at(x, y + 1);
            hill.ground.push_back(triangle);
        }
    return hill;
}

// The same order as for a real map: NavigationBake.cpp builds, NavigationWorld.cpp indexes.
std::unique_ptr<Mesh> Bake(Geometry geometry, const Profile& profile)
{
    geometry.Bounds();
    const auto sources = std::make_shared<Geometry>(std::move(geometry));
    IndexSources(*sources, profile.tileCells * profile.cellSize);
    auto mesh = Build(*sources, profile, "unit-test");
    mesh->sources = sources;
    IndexSurfaces(*mesh);
    return mesh;
}

std::string Climb(AgentType agent, float degrees)
{
    const auto& profile = Agents[agent].profile;
    const auto mesh = Bake(Hill(degrees), profile);
    Request request;
    request.source = {3, 6, 0};
    request.goal = {19, 6, 6 * std::tan(degrees * 3.14159265f / 180.f)};
    request.height = profile.height;
    return StatusName(Find(*mesh, request).status);
}

void AddQuad(Geometry& geometry, Point low, Point high, float nearZ, float farZ, bool terrain)
{
    Triangle triangle;
    triangle.terrain = terrain;
    triangle.object = terrain ? 0 : 5;
    triangle.surface = terrain ? 1 : 2;
    triangle.a = {low.x, low.y, nearZ}, triangle.b = {high.x, low.y, farZ}, triangle.c = {high.x, high.y, farZ};
    geometry.ground.push_back(triangle);
    triangle.b = {high.x, high.y, farZ}, triangle.c = {low.x, high.y, nearZ};
    geometry.ground.push_back(triangle);
}

void AddSlab(Geometry& geometry, Point low, Point high)
{
    Solid slab;
    int corner = 0;
    for (float z : {low.z, high.z})
        for (Point at : {Point{low.x, low.y, z}, Point{high.x, low.y, z}, Point{high.x, high.y, z}, Point{low.x, high.y, z}})
            slab.corners[corner++] = at;
    geometry.solids.push_back(slab);
}
}

TEST_SUITE_BEGIN("Навигация");

TEST_CASE("Человек проходит склон 30 градусов и не проходит 50")
{
    CHECK(Climb(Human, 30) == "complete");
    CHECK(Climb(Human, 50) == "no_path");
}

// Bug found on 2026-12-23: the ledge filter for walkers cut flyers off at about 41 degrees,
// the dragon of the first map had to fly around through the goblin valley.
TEST_CASE("Летающие проходят склоны до 60 градусов")
{
    for (float degrees : {30.f, 45.f, 50.f, 55.f})
    {
        CAPTURE(degrees);
        CHECK(Climb(Levitate, degrees) == "complete");
    }
    CHECK(Climb(Levitate, 65) == "no_path");
}

// Bug found on 2026-12-23: Recast heights are unsigned, a negative gap above a low step looked like a huge one.
TEST_CASE("Ступенька под плитой без просвета непроходима")
{
    Geometry geometry;
    AddQuad(geometry, {0, 0}, {20, 20}, 0, 0, true);
    // A stair of 45 degree faces, each 0.25 m high, among slabs that hang 0.1 m above the ground.
    for (int i = 0; i < 12; ++i)
        AddQuad(geometry, {8 + i * .1f, 8}, {8 + (i + 1) * .1f, 9.2f}, .15f, .25f, false);
    AddSlab(geometry, {5, 5, .1f}, {7.99f, 12, .15f});
    AddSlab(geometry, {9.21f, 5, .1f}, {12, 12, .15f});
    AddSlab(geometry, {7.9f, 5, .1f}, {9.3f, 7.99f, .15f});
    AddSlab(geometry, {7.9f, 9.21f, .1f}, {9.3f, 12, .15f});
    const auto mesh = Bake(geometry, Agents[Human].profile);

    int walkable = 0;
    for (int x = 0; x < 12; ++x)
        for (int y = 0; y < 5; ++y)
        {
            const Point at{8.05f + x * .1f, 8.1f + y * .2f, .25f};
            Location found;
            if (Project(*mesh, at, .05f, .12f, found, .4f) && std::abs(found.position.x - at.x) < .05f)
                ++walkable;
        }
    CHECK(walkable == 0);
}

// Bug found on 2026-12-30: at the bridge of the foothills (94, 117) the short bank between deck and land
// was steeper than the limit, and a hole a metre wide let one goblin close the whole bridge.
TEST_CASE("С настила моста сходят на берег через короткий крутой край")
{
    const auto cross = [](bool deck, float top) {
        Geometry geometry;
        const float foot = 8.4f - (top + .5f) / std::tan(47.f * 3.14159265f / 180.f);
        AddQuad(geometry, {0, 0}, {foot, 8}, -.5f, -.5f, true);
        AddQuad(geometry, {foot, 0}, {8.4f, 8}, -.5f, top, true);
        AddQuad(geometry, {8.4f, 0}, {16, 8}, top, top, true);
        if (deck)
            AddQuad(geometry, {0, 0}, {8, 8}, 0, 0, false);
        const auto mesh = Bake(geometry, Agents[Human].profile);
        Request request;
        request.source = {4, 4, deck ? 0 : -.5f};
        request.goal = {12, 4, top};
        request.height = 1.6f;
        return std::string(StatusName(Find(*mesh, request).status));
    };
    CHECK(cross(true, .45f) == "complete");
    CHECK(cross(false, .45f) == "no_path"); // the same bank without a bridge stays closed
    CHECK(cross(true, 1.5f) == "no_path");  // and so does a high one
}

// Bug found on 2026-12-30 on the bridge at (172, 147): at the joint of two decks the height came from a steep
// face beside it, continued past its own edge. For one step the deck "rose" by 1.4 m and the patrol stopped.
TEST_CASE("Высота на стыке досок не выше самих досок")
{
    Geometry bridge;
    AddQuad(bridge, {0, 0}, {5, 4}, 1, 1, false);
    AddQuad(bridge, {5, 0}, {10, 4}, 1, 1, false);
    // The end face of a plank: 5 cm high, leaning by a millimetre.
    Triangle face;
    face.a = {5, 4, 1}, face.b = {5, 0, 1}, face.c = {5.001f, 2, 1.05f};
    face.object = 5, face.surface = 2;
    bridge.ground.push_back(face);
    const auto mesh = Bake(bridge, Agents[Human].profile);
    for (float x = 4.9f; x < 5.1f; x += .002f)
    {
        CAPTURE(x);
        Location at;
        REQUIRE(NearestSupport(*mesh, {x, 2, 1}, .1f, 3, at, 1.6f, 0));
        CHECK(at.position.z < 1.06f);
    }
}

// Bug found on 2026-12-30: whoever overtook a runner looked for his spot at height 0, because the game counts
// a unit's future height from the ground. On land higher than 1.5 m every overtaking was cancelled at once.
TEST_CASE("Место впереди бегущего находится на любой высоте земли")
{
    Geometry hills;
    AddQuad(hills, {0, 0}, {30, 10}, 8, 20, true); // rises by 0.4 m per metre
    const auto mesh = Bake(hills, Agents[Human].profile);
    const auto height = [](float x) { return 8 + 12 * x / 30; };
    const auto accessible = [&](Point goal, Location &found) { return NearestSupport(*mesh, goal, .5f, 1.5f, found, 1.6f, 0); };
    for (float ahead : {-9.f, -3.f, 0.f, 3.f, 9.f})
    {
        CAPTURE(ahead);
        const Point place{15, 5, height(15)}, goal{15 + ahead, 5, 0};
        Location found;
        CHECK_FALSE(accessible(goal, found));
        REQUIRE(SupportAhead(place, goal, height(goal.x) - place.z, [&](Point at) { return accessible(at, found); }));
        CHECK(found.position.z == doctest::Approx(height(goal.x)).epsilon(.02));
    }
}

// Bug found on 2026-12-30 in the foothills at (71, 130): two boars stood ahead with a gap narrower than the hero.
// Each step turned him away from one of them, so nothing was "blocked", no detour was asked for and he ran on the spot.
TEST_CASE("Двоих стоящих рядом врагов герой обходит, а не качается между ними")
{
    Geometry field;
    AddQuad(field, {0, 0}, {30, 30}, 0, 0, true);
    const auto mesh = Bake(field, Agents[Human].profile);
    const float hero = .65f, boar = .7f, speed = .14f, degree = 3.14159265f / 180.f;
    int tried = 0, failed = 0, slowest = 0;
    for (int reclick : {0, 10}) // the player keeps clicking: the plain route comes back every ten steps
        for (float distance : {1.36f, 1.5f})
            for (int first = -90; first <= 60; first += 15)
                for (int second = first + 60; second <= 120; second += 15)
                {
                    const Point start{10, 15, 0}, goal{20, 15, 0};
                    std::vector<Body> boars;
                    std::vector<Obstacle> standing;
                    for (int angle : {first, second})
                    {
                        const Point at{start.x + distance * std::cos(angle * degree), start.y + distance * std::sin(angle * degree), 0};
                        boars.push_back({at, boar, int(boars.size()) + 1, true, false});
                        standing.push_back({at, boar + hero, 1.6f, angle});
                    }
                    if (std::hypot(boars[0].at.x - boars[1].at.x, boars[0].at.y - boars[1].at.y) < 2 * boar)
                        continue;
                    ++tried;
                    std::vector<Point> route{start, goal};
                    Point at = start;
                    float heading = 0;
                    unsigned wait = 0;
                    Headway headway;
                    int tick = 0;
                    for (; tick < 400 && std::hypot(goal.x - at.x, goal.y - at.y) > .2f; ++tick)
                    {
                        if (reclick && tick < 60 && tick % reclick == 0)
                            route = {at, goal};
                        while (route.size() > 2 && std::hypot(route[1].x - at.x, route[1].y - at.y) < .02f)
                            route.erase(route.begin());
                        Stride stride;
                        stride.from = at, stride.aim = route[1], stride.heading = heading, stride.speed = speed;
                        stride.left = std::hypot(route[1].x - at.x, route[1].y - at.y), stride.age = tick + 1, stride.radius = hero;
                        for (size_t i = 2; i < route.size(); ++i)
                            stride.left += std::hypot(route[i].x - route[i - 1].x, route[i].y - route[i - 1].y);
                        bool crowded = false, walked = false;
                        for (const auto& body : boars)
                            crowded |= std::hypot(body.at.x - at.x, body.at.y - at.y) < hero + body.radius + .41f;
                        if (headway.Stuck(at, speed, crowded))
                            wait = 4;
                        else
                            for (auto manner : {Manner::Easy, Manner::Direct, Manner::Exact})
                            {
                                const auto pace = Steer(stride, boars, manner);
                                if (pace.blocker >= 0)
                                    continue;
                                at = pace.to, heading = pace.heading, walked = true, wait = 0;
                                break;
                            }
                        if (walked || ++wait < 4)
                            continue;
                        wait = 0;
                        headway.Reset();
                        Request request;
                        request.source = at, request.goal = goal, request.height = 1.6f, request.obstacles = &standing;
                        const auto detour = Find(*mesh, request);
                        if (detour.status != Status::Complete)
                            continue;
                        route.clear();
                        for (const auto& point : detour.points)
                            route.push_back(point.position);
                    }
                    slowest = std::max(slowest, tick);
                    if (tick < 400)
                        continue;
                    ++failed;
                    CAPTURE(distance);
                    CAPTURE(first);
                    CAPTURE(second);
                    CAPTURE(reclick);
                    CAPTURE(at.x);
                    CAPTURE(at.y);
                    CHECK(tick < 400);
                }
    CAPTURE(slowest);
    CHECK(tried > 50);
    CHECK(failed == 0);
    MESSAGE("расстановок ", tried, ", самый долгий путь в 10 м: ", slowest, " шагов");
}

// Bug found on 2026-12-23: a chest without authored use points was approached through its blocked center.
TEST_CASE("К закрытому центру объекта пути нет, а место вокруг него находится")
{
    for (float half : {.4f, .9f, 1.6f})
    {
        CAPTURE(half);
        Geometry geometry;
        AddQuad(geometry, {0, 0}, {20, 20}, 0, 0, true);
        const Point center{10, 10, 0}, hero{4, 6, 0};
        AddSlab(geometry, {center.x - half, center.y - half, 0}, {center.x + half, center.y + half, 1.2f});
        const auto& profile = Agents[Human].profile;
        const auto mesh = Bake(geometry, profile);
        Request request;
        request.source = hero, request.goal = center, request.height = profile.height;
        CHECK(std::string(StatusName(Find(*mesh, request).status)) == "no_goal");

        const float reach = UseRing::Reach(.5f, half * 1.42f + .1f);
        bool reached = false;
        for (const auto& point : UseRing::Points(center, hero, .5f, reach))
        {
            Location place;
            if (!NearestSupport(*mesh, point, .25f, 1.5f, place, profile.height, 0) ||
                std::hypot(place.position.x - center.x, place.position.y - center.y) > reach)
                continue;
            request.goal = place.position;
            reached = std::string(StatusName(Find(*mesh, request).status)) == "complete";
            break;
        }
        CHECK(reached);
    }
}

// Bug found on 2026-12-24: the original game limits the slope along each axis, so a diagonal path may be steeper.
// Measuring the full slope closed the way from the seventh location to the Sands (gz8g).
TEST_CASE("Предел склона считается по осям, как в исходной игре")
{
    const auto climb = [](AgentType agent, float degrees) {
        const float rise = std::tan(degrees * 3.14159265f / 180.f) / std::sqrt(2.f);
        const auto at = [rise](int x, int y) {
            return Point{float(x), float(y), std::min(std::max(float(x + y) - 16.f, 0.f), 8.f) * rise};
        };
        Geometry hill;
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 20; ++x)
            {
                Triangle triangle;
                triangle.terrain = true;
                // Split along the contour lines, so every face of the slope has the same plane.
                triangle.a = at(x, y), triangle.b = at(x + 1, y), triangle.c = at(x, y + 1);
                hill.ground.push_back(triangle);
                triangle.a = at(x + 1, y), triangle.b = at(x + 1, y + 1), triangle.c = at(x, y + 1);
                hill.ground.push_back(triangle);
            }
        const auto mesh = Bake(hill, Agents[agent].profile);
        Request request;
        request.source = {5, 5, 0};
        request.goal = {15, 15, 8 * rise};
        request.height = Agents[agent].profile.height;
        return std::string(StatusName(Find(*mesh, request).status));
    };
    CHECK(climb(Human, 45) == "complete");
    CHECK(climb(Human, 55) == "no_path");
    // The user asked to leave the biggest walkers as they are.
    CHECK(climb(Giant, 45) == "no_path");
}

// Bug found on 2026-12-24: a lowered drawbridge did not reach the walkable map at all.
TEST_CASE("По опущенному мосту можно пройти, по поднятому нельзя")
{
    constexpr int lowered = BridgeObject(7, 0), raised = BridgeObject(7, 1);
    const auto& profile = Agents[Human].profile;
    Geometry geometry;
    AddQuad(geometry, {0, 0}, {8, 12}, 0, 0, false);
    AddQuad(geometry, {14, 0}, {22, 12}, 0, 0, false);
    const auto deck = [&](int object, float nearZ, float farZ) {
        const auto first = geometry.ground.size();
        // The real bridge of gz5g ends 4 to 10 cm short of its abutment.
        AddQuad(geometry, {8.06f, 4}, {13.94f, 8}, nearZ, farZ, false);
        for (auto i = first; i < geometry.ground.size(); ++i)
            geometry.ground[i].object = object, geometry.ground[i].surface = (std::uint64_t(unsigned(object)) << 32) | 2;
    };
    deck(lowered, 0, 0);
    deck(raised, 0, 8);
    const auto seams = FacingSeams(geometry.ground);
    CHECK_FALSE(seams.empty());
    geometry.ground.insert(geometry.ground.end(), seams.begin(), seams.end());
    geometry.Bounds();

    const auto sources = std::make_shared<Geometry>(geometry);
    IndexSources(*sources, profile.tileCells * profile.cellSize);
    const auto without = [&](int object) {
        Geometry world = geometry;
        world.ground.erase(std::remove_if(world.ground.begin(), world.ground.end(),
                               [object](const Triangle& t) { return t.object == object; }),
            world.ground.end());
        return world;
    };
    const auto cross = [&](const Mesh& mesh) {
        Request request;
        request.source = {3, 6, 0};
        request.goal = {19, 6, 0};
        request.height = profile.height;
        return std::string(StatusName(Find(mesh, request).status));
    };
    // The same steps as in the game: build with one state, then replace the tiles when the lever moves.
    const auto mesh = Build(without(lowered), profile, "unit-test");
    const auto publish = [&](int absent) {
        mesh->sources = sources;
        mesh->excludedObjects = {absent};
        const auto world = without(absent);
        const float width = mesh->data->getParams()->tileWidth;
        for (int z = 0; z * width < geometry.maximum.z - geometry.minimum.z; ++z)
            for (int x = 0; x * width < geometry.maximum.x - geometry.minimum.x; ++x)
                ReplaceTile(*mesh, *RebuildTile(world, profile, x, z), x, z);
    };
    mesh->sources = sources;
    mesh->excludedObjects = {lowered};
    IndexSurfaces(*mesh);
    CHECK(cross(*mesh) == "no_path");

    publish(raised);
    CHECK(cross(*mesh) == "complete");
    Location middle;
    REQUIRE(Project(*mesh, {11, 6, 0}, .05f, .3f, middle, profile.height));
    CHECK(int(middle.surface >> 32) == lowered);

    publish(lowered);
    CHECK(cross(*mesh) == "no_path");
    // Whoever stood there is moved to the nearest bank.
    Location bank;
    REQUIRE(NearestSupport(*mesh, middle.position, 4, 1.5f, bank, profile.height, 0));
    CAPTURE(bank.position.x);
    CHECK((bank.position.x < 8.3f || bank.position.x > 13.7f));
}

// Bug found on 2026-12-24: a carved ring in the deck of stbr3 is deeper than a step and cut off the Hermit's yard.
TEST_CASE("Канавка в настиле моста к Отшельнику не разрывает путь")
{
    const auto& profile = Agents[Human].profile;
    const auto cross = [&](bool covered) {
        Geometry geometry;
        AddQuad(geometry, {-1.1f, -5}, {1.1f, -.8f}, 0, 0, false);
        AddQuad(geometry, {-1.1f, -.8f}, {1.1f, 1.2f}, -.45f, -.45f, false);
        AddQuad(geometry, {-1.1f, 1.2f}, {1.1f, 5}, 0, 0, false);
        std::array<Point, 4> lid;
        REQUIRE(DeckLid("stbr3", {-1.137f, -5.027f, -.5f}, {1.137f, 5.027f, 0}, lid));
        if (covered)
            AddQuad(geometry, {lid[0].x, lid[0].y}, {lid[2].x, lid[2].y}, lid[0].z, lid[2].z, false);
        const auto mesh = Bake(geometry, profile);
        Request request;
        request.source = {0, -4, 0};
        request.goal = {0, 4, 0};
        request.height = profile.height;
        return std::string(StatusName(Find(*mesh, request).status));
    };
    CHECK(cross(true) == "complete");
    CHECK(cross(false) != "complete");
    std::array<Point, 4> lid;
    CHECK_FALSE(DeckLid("stbr6", {-1, -5, 0}, {1, 5, 0}, lid));
}

// Found on 2026-12-24 while comparing maps: a pedestal with a walkable top closed the shell lever of gz4g.
TEST_CASE("Мостом считается только модель моста")
{
    for (const char* bridge : {"stbr9", "stbr14", "stbr17"})
        CHECK(BridgeModel(bridge));
    for (const char* other : {"stst145", "stga8", "stbuho48", "st", ""})
        CHECK_FALSE(BridgeModel(other));
}

TEST_CASE("Номер положения моста не пересекается с номерами объектов")
{
    for (int id : {1, 4575, (1 << 28) - 1})
        for (int state = 0; state < BridgeStates; ++state)
        {
            const int object = BridgeObject(id, state);
            CHECK(IsBridgeObject(object));
            CHECK(BridgeOwner(object) == id);
            CHECK(BridgeState(object) == state);
        }
    CHECK_FALSE(BridgeId(0));
    CHECK_FALSE(BridgeId(1 << 28));
}

// Bug found on 2026-12-24: the search used up the frame budget and the hero walked the raw corridor, up to a third longer.
TEST_CASE("Путь спрямляется, даже если поиск исчерпал время кадра")
{
    Geometry field;
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 48; ++x)
            AddQuad(field, {float(x), float(y), 0}, {float(x + 1), float(y + 1), 0}, 0, 0, true);
    AddSlab(field, {20, 14, -1}, {24, 48, 3});
    AddSlab(field, {30, 0, -1}, {33, 30, 3});
    const auto mesh = Bake(field, Agents[Human].profile);

    const auto route = [&](double budget) {
        SlicedSearch search;
        Request request;
        request.source = {3, 40, 0};
        request.goal = {45, 6, 0};
        request.height = 1.6f;
        request.sliced = &search;
        request.ensureProgress = true;
        Route result;
        do
        {
            double left = budget;
            request.frameBudgetMs = &left;
            result = Find(*mesh, request);
        } while (result.status == Status::Updating);
        return result;
    };
    const auto starved = route(1e-6), rich = route(1000);
    REQUIRE(starved.status == Status::Complete);
    CHECK(starved.straightened);
    CHECK(starved.cost == doctest::Approx(rich.cost));
}

TEST_CASE("Журнал называет то, что закрыло проход, и высоту под ним")
{
    Geometry field;
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 24; ++x)
            AddQuad(field, {float(x), float(y), 0}, {float(x + 1), float(y + 1), 0}, 0, 0, true);
    // A shelf of the object 77 hangs 1.2 m above the ground across the whole field.
    AddQuad(field, {12, 0, 1.2f}, {13.2f, 12, 1.2f}, 1.2f, 1.2f, false);
    for (size_t i = field.ground.size() - 2; i < field.ground.size(); ++i)
        field.ground[i].object = 77;
    const auto& profile = Agents[Human].profile;
    const auto mesh = Bake(field, profile);

    Request request;
    request.source = {4, 6, 0};
    request.goal = {20, 6, 0};
    request.height = 1.6f;
    CHECK(Find(*mesh, request).status == Status::NoPath);
    request.height = 1;
    const auto low = Find(*mesh, request);
    REQUIRE(low.status == Status::Complete);

    Point place;
    REQUIRE(FirstLowPlace(*mesh, low.corridor, request.source, 1.6f, place));
    CHECK(place.x > 11);
    CHECK(place.x < 12.1f);
    const float radius = profile.radius + profile.cellSize * 2;
    const auto closed = FindBlockage(*mesh->sources, {}, profile, 3, place, radius, 1.6f);
    CHECK(std::string(Cause(closed, profile)) == "object");
    CHECK(closed.object == 77);
    CHECK(std::abs(closed.gap - 1.2f) < .06f); // the mesh rounds heights to 5 cm
    CHECK(std::string(Cause(FindBlockage(*mesh->sources, {77}, profile, 3, place, radius, 1.6f), profile)) == "unknown");

    // A stone in the same place is the answer, it is lower than the shelf.
    Geometry stone = field;
    AddQuad(stone, {11, 5, 0}, {13, 7, 0}, .5f, 1, false);
    stone.Bounds();
    IndexSources(stone, profile.tileCells * profile.cellSize);
    const auto both = FindBlockage(stone, {}, profile, 3, {12, 6, 0}, radius, 1.6f);
    CHECK(std::string(Cause(both, profile)) == "object");
    CHECK(both.object == 5);
    CHECK(both.gap < 1);
}

TEST_CASE("На боевой паузе поиск пути получает время, чтобы закончить сразу")
{
    PathWorkBudget budget;
    CHECK(*budget.ForFrame(1) == 2.);
    CHECK(*budget.ForFrame(2, true) == PathWorkBudget::PausedAllowanceMs);
    *budget.ForFrame(2, true) = 0;
    CHECK(*budget.ForFrame(2, true) == 0.); // the allowance is shared by one frame
    CHECK(*budget.ForFrame(3) == 2.);
}

TEST_SUITE_END();
