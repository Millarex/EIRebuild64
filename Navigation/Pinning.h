#pragma once
#include "Types.h"
#include <algorithm>
#include <cmath>

// Зажим бегущего: ближайший враг бежит следом, двое других, если они быстрее, обгоняют и встают спереди слева и справа.
// Дорогу перекрывает само тело. Описание: docs/engine/crowd.md.
namespace Navigation {
constexpr float OvertakeFaster = 1.05f; // во столько раз надо быть быстрее, чтобы браться обгонять
constexpr float OvertakeRange = 8.f;    // дальше этого обгонять не берутся
constexpr unsigned OvertakeHold = 45;   // сторона остаётся за бойцом столько шагов после последнего решения
constexpr unsigned DashTicks = 90;      // рывок не дольше этого, один на обгон

// Как бежит цель: откуда, куда и с какой скоростью.
struct Runner {
    Point at, direction;
    float speed = 0;
    bool Runs() const { return speed>.02f; }
};
inline Runner Running(Point now, Point later, int ticks) {
    const float x=later.x-now.x, y=later.y-now.y, length=std::hypot(x,y);
    if(length<.0001f)return {now,{1,0,0},0};
    return {now,{x/length,y/length,0},length/ticks};
}
inline float Along(const Runner& runner, Point at) { return (at.x-runner.at.x)*runner.direction.x+(at.y-runner.at.y)*runner.direction.y; }
inline float Aside(const Runner& runner, Point at) { return (at.y-runner.at.y)*runner.direction.x-(at.x-runner.at.x)*runner.direction.y; }

// Кто с какой стороны обгоняет одну цель.
struct Pincer {
    struct Side { int id=-1; unsigned until=0, since=0; bool failed=false; } sides[2];

    bool Holds(int id, unsigned now) const {
        for(const auto& side : sides)if(side.id==id&&now<side.until)return true;
        return false;
    }
    // Слева 1, справа -1, не обгоняет 0. followed: кто-то ближе уже бежит следом.
    int Take(int id, Point from, float speed, const Runner& runner, float touch, bool followed, unsigned now) {
        if(!runner.Runs())return 0;
        const float distance=std::hypot(from.x-runner.at.x,from.y-runner.at.y);
        for(int i=0;i<2;++i) {
            auto& side=sides[i];
            if(side.id!=id||now>=side.until)continue;
            if(side.failed||distance>OvertakeRange+2)return 0; // сторона освободится сама
            side.until=now+OvertakeHold;
            return i?-1:1;
        }
        if(!followed||distance>OvertakeRange||speed<runner.speed*OvertakeFaster||Along(runner,from)>touch*.5f)return 0;
        const int closer=Aside(runner,from)<0;
        for(int i : {closer,1-closer})if(now>=sides[i].until) {
            sides[i]={id,now+OvertakeHold,now,false};
            return i?-1:1;
        }
        return 0;
    }
    // Там не пройти: до конца срока бежит как все.
    void Fail(int id) { for(auto& side : sides)if(side.id==id)side.failed=true; }
    bool Dashes(int id, unsigned now) const {
        for(const auto& side : sides)if(side.id==id&&now<side.until)return !side.failed&&now-side.since<DashTicks;
        return false;
    }
};

// Опора для точки впереди бегущей цели. Своей высоты у точки нет: будущее место бойца игра считает от земли.
// Поэтому ищем на высоте нынешнего места у цели, а на склоне с поправкой на подъём земли до точки.
template<class Accessible>
bool SupportAhead(Point place, Point goal, float rise, Accessible accessible) {
    goal.z=place.z;
    if(accessible(goal))return true;
    goal.z+=rise;
    return std::fabs(rise)>.1f&&accessible(goal);
}

// Обогнавший стоит на дороге и ждёт, пока цель сама в него упрётся.
inline bool BlocksWay(const Runner& runner, Point at, float touch) {
    return Along(runner,at)>touch*.5f&&std::fabs(Aside(runner,at))<touch*.9f&&
        std::hypot(at.x-runner.at.x,at.y-runner.at.y)<touch+.6f;
}

// Куда бежать обгоняющему. future(n): где цель окажется через n шагов игры.
// Успевает встать на дороге: туда. Не успевает: бежит рядом, не задевая.
template<class Future>
Point OvertakeGoal(Point from, float speed, int side, const Runner& runner, float touch, Future future) {
    constexpr int last=64, step=4;
    Point before=future(0), direction=runner.direction, at=before;
    for(int ticks=step;ticks<=last;ticks+=step) {
        at=future(ticks);
        const float x=at.x-before.x, y=at.y-before.y, length=std::hypot(x,y);
        if(length>.001f)direction={x/length,y/length,0};
        before=at;
        const float ahead=(touch+.05f)*.77f, aside=(touch+.05f)*.64f*side; // 40 градусов от направления бега
        const Point spot{at.x+direction.x*ahead-direction.y*aside,at.y+direction.y*ahead+direction.x*aside,at.z};
        if(std::hypot(spot.x-from.x,spot.y-from.y)<=speed*ticks)return spot;
    }
    const float aside=(touch+.3f)*side;
    return {at.x-direction.y*aside,at.y+direction.x*aside,at.z};
}
}
