#pragma once
#include "Types.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Шаг бойца по готовому маршруту: плавный поворот на ходу, лёгкое расталкивание со своими, обход чужих.
// Здесь только расчёт на плоскости, поэтому он проверяется тестами без игры.
// Углы в радианах, расстояния в метрах, скорости в метрах за шаг игры.
namespace Navigation {
inline float Turned(float from, float to) { return std::remainder(to-from, 6.28318530718f); }

struct WalkNode { Point at; float speed = 0; }; // скорость до следующей точки

// Маршрут, который остался. Положение бойца хранит сам боец, а не время в пути.
class WalkLine {
    std::vector<WalkNode> nodes;
    std::size_t leg = 0; // идём от nodes[leg] к nodes[leg+1]
    static float Flat(Point a, Point b) { return std::hypot(b.x-a.x, b.y-a.y); }
public:
    void Clear() { nodes.clear(); leg = 0; }
    bool Empty() const { return nodes.size()<2; }
    void Add(Point at, float speed) {
        if(!nodes.empty() && Flat(nodes.back().at,at)<.00001f) { nodes.back().speed=speed; return; }
        nodes.push_back({at,speed});
    }
    float Speed() const { return Empty() ? 0 : nodes[leg].speed; }
    Point End() const { return nodes.back().at; }
    // Точка пройдена, когда боец поравнялся с ней, даже если его оттеснили вбок.
    std::size_t LegAt(Point from) const {
        std::size_t at=leg;
        for(;at+2<nodes.size();++at) {
            const Point a=nodes[at].at, b=nodes[at+1].at;
            const float dx=b.x-a.x, dy=b.y-a.y, length=std::hypot(dx,dy);
            if(((from.x-a.x)*dx+(from.y-a.y)*dy)/length<length-.002f)break;
        }
        return at;
    }
    void Pass(Point from) { leg=LegAt(from); }
    // Ближайший поворот: точки на прямой хранят только скорость по земле.
    Point Aim() const {
        std::size_t at=leg+1;
        const Point a=nodes[leg].at, b=nodes[at].at;
        const float heading=std::atan2(b.y-a.y,b.x-a.x);
        while(at+1<nodes.size()) {
            const Point p=nodes[at].at, q=nodes[at+1].at;
            if(std::fabs(Turned(heading,std::atan2(q.y-p.y,q.x-p.x)))>.02f)break;
            ++at;
        }
        return nodes[at].at;
    }
    float Left(Point from) const {
        float left=0;
        for(std::size_t i=leg+1;i<nodes.size();++i) { left+=Flat(from,nodes[i].at); from=nodes[i].at; }
        return left;
    }
    // Где боец будет через ticks шагов, если ему не помешают.
    Point Ahead(Point from, float ticks, Point& direction) const {
        direction={};
        for(std::size_t i=LegAt(from);i+1<nodes.size();++i) {
            const Point to=nodes[i+1].at;
            const float length=Flat(from,to), speed=nodes[i].speed;
            if(length>.00001f)direction={(to.x-from.x)/length,(to.y-from.y)/length,0};
            if(speed*ticks<length) {
                const float part=speed*(std::max)(ticks,0.f)/length;
                return {from.x+(to.x-from.x)*part,from.y+(to.y-from.y)*part,from.z+(to.z-from.z)*part};
            }
            if(speed>0)ticks-=length/speed;
            from=to;
        }
        return from;
    }
};

// Соседнее тело глазами того, кто идёт. Мелкую мирную живность сюда не передают.
struct Body {
    Point at;
    float radius = 0;
    int id = 0;
    bool solid = false;  // чужой: сквозь него не пройти
    bool moving = false;
};

struct Stride {
    Point from, aim;          // aim: ближайший поворот маршрута
    float heading = 0;        // куда смотрит боец
    float speed = 0;          // метров за шаг
    float turn = .2f;         // предел поворота за шаг
    float left = 0;           // сколько всего осталось пройти
    unsigned age = 0;         // сколько шагов боец уже идёт
    float radius = 0;
    int id = 0;
    int chased = -1;          // за этим бежим следом, а не в обход
};
struct Pace {
    Point to;
    float heading = 0, speed = 0;
    int blocker = -1;
    bool follows = false; // дорогу закрыл идущий: to это шаг вплотную к нему, а не остановка
};

// Сначала пробуем красиво, потом прямо к повороту в обход чужих, потом точно по маршруту.
enum class Manner { Easy, Direct, Exact };

inline const Body* Touches(Point from, Point to, float radius, const std::vector<Body>& bodies) {
    for(const auto& body : bodies) {
        if(!body.solid)continue;
        const float now=std::hypot(body.at.x-to.x,body.at.y-to.y);
        // Из уже случившегося наложения разрешено только выходить.
        if(now<radius+body.radius && now<std::hypot(body.at.x-from.x,body.at.y-from.y)-.00001f)return &body;
    }
    return nullptr;
}

// Двое стоящих чужих на пути, между которыми не пройти: это стена. Обходить каждого по очереди значит
// качаться между ними на месте.
inline const Body* Gate(const Stride& s, float dx, float dy, float distance, const std::vector<Body>& bodies) {
    const Body* sides[2]={nullptr,nullptr};
    float nearest[2]={0,0};
    for(const auto& body : bodies) {
        if(!body.solid||body.moving)continue;
        const float ox=body.at.x-s.from.x, oy=body.at.y-s.from.y, along=ox*dx+oy*dy, aside=ox*dy-oy*dx, need=s.radius+body.radius;
        if(along<=0||along>=distance||std::fabs(aside)>=need||std::hypot(ox,oy)>=need+.41f)continue;
        const int side=aside>0;
        if(sides[side]&&along>=nearest[side])continue;
        sides[side]=&body; nearest[side]=along;
    }
    if(!sides[0]||!sides[1]||std::hypot(sides[0]->at.x-sides[1]->at.x,sides[0]->at.y-sides[1]->at.y)>=2*s.radius+sides[0]->radius+sides[1]->radius)return nullptr;
    return nearest[0]<nearest[1]?sides[0]:sides[1];
}

// Идёт ли боец на самом деле. Каждый шаг может удаваться, а место оставаться прежним.
class Headway {
    static constexpr unsigned Window = 16; // столько шагов игры даём на разворот и обход
    Point mark;
    unsigned steps = 0;
public:
    void Reset() { steps=0; }
    bool Stuck(Point at, float speed, bool crowded) {
        if(!crowded||!steps) { mark=at; steps=crowded; return false; }
        if(steps++<Window)return false;
        const bool stuck=std::hypot(at.x-mark.x,at.y-mark.y)<.25f*speed*Window;
        mark=at; steps=1;
        return stuck;
    }
};

// Какая часть шага проходит до касания с телом.
inline float UntilTouch(Point from, Point to, float reach, Point body) {
    const float dx=to.x-from.x, dy=to.y-from.y, ox=from.x-body.x, oy=from.y-body.y;
    const float a=dx*dx+dy*dy, b=ox*dx+oy*dy, c=ox*ox+oy*oy-reach*reach, d=b*b-a*c;
    if(a<=0||c<=0||d<=0)return 0;
    return std::clamp((-b-std::sqrt(d))/a,0.f,1.f);
}

inline Pace Steer(const Stride& s, const std::vector<Body>& bodies, Manner manner) {
    float dx=s.aim.x-s.from.x, dy=s.aim.y-s.from.y;
    const float distance=std::hypot(dx,dy);
    Pace pace{s.from,s.heading,0,-1};
    if(distance<.00001f)return pace;
    dx/=distance; dy/=distance;
    if(const auto* gate=Gate(s,dx,dy,distance,bodies)) { pace.blocker=gate->id; return pace; }
    float x=dx, y=dy;
    if(manner==Manner::Easy) {
        // Расталкивание работает только в середине пути: с места и к месту боец идёт точно.
        const float middle=(std::min)({1.f,s.age/12.f,(std::max)(0.f,s.left-.5f)});
        float px=0, py=0;
        if(middle>0)for(const auto& body : bodies) {
            if(body.solid)continue;
            const float ox=s.from.x-body.at.x, oy=s.from.y-body.at.y, gap=std::hypot(ox,oy), need=s.radius+body.radius;
            if(body.moving) {
                if(gap>=need*1.35f)continue;
                const float force=(1-gap/(need*1.35f))*1.5f;
                px+=(gap>.01f?ox/gap:std::cos(s.id*2.4f))*force;
                py+=(gap>.01f?oy/gap:std::sin(s.id*2.4f))*force;
            } else { // стоящего своего обходим, но можно и задеть
                const float ahead=-(ox*dx+oy*dy);
                if(ahead<=0||ahead>=need+1)continue;
                const float sx=ox+dx*ahead, sy=oy+dy*ahead, side=std::hypot(sx,sy);
                if(side>=need)continue;
                const float force=(1-side/need)*.9f, hand=s.id%2?1.f:-1.f;
                px+=(side>.02f?sx/side:-dy*hand)*force;
                py+=(side>.02f?sy/side:dx*hand)*force;
            }
        }
        const float push=std::hypot(px,py);
        if(push>.8f) { px*=.8f/push; py*=.8f/push; }
        x+=px*middle; y+=py*middle;
    }
    if(manner!=Manner::Exact)for(const auto& body : bodies) {
        if(!body.solid||(body.moving&&body.id==s.chased))continue;
        const float ox=body.at.x-s.from.x, oy=body.at.y-s.from.y, gap=std::hypot(ox,oy), need=s.radius+body.radius+.06f;
        // Чужой у самой цели пути не отклоняет: место там уже проверено.
        if(gap>=need+.35f||x*ox+y*oy<=0||distance<=gap-body.radius)continue;
        const float nx=ox/(std::max)(gap,.01f), ny=oy/(std::max)(gap,.01f);
        const float hand=(-ny*x+nx*y)<0?-1.f:1.f, weight=(std::min)(1.f,(need+.35f-gap)/.35f);
        x=x*(1-weight)-ny*hand*weight; y=y*(1-weight)+nx*hand*weight;
        const float length=(std::max)(std::hypot(x,y),.00001f);
        x/=length; y/=length;
    }
    const float wanted=std::atan2(y,x);
    pace.heading=s.heading+std::clamp(Turned(s.heading,wanted),-s.turn,s.turn);
    const float off=std::fabs(Turned(pace.heading,wanted));
    pace.speed=(std::min)(s.speed,distance);
    if(manner==Manner::Easy&&off>.01f&&distance>2*s.speed+.05f) {
        // Идём туда, куда смотрим. На крутом повороте сбавляем ход, назад разворачиваемся на месте.
        if(off<1.5708f)pace.speed=(std::min)(pace.speed,s.turn*distance/(2*std::sin(off)));
        pace.speed*=std::clamp((2.1f-off)/1.05f,0.f,1.f);
        x=std::cos(pace.heading); y=std::sin(pace.heading);
    } else {
        const float length=(std::max)(std::hypot(x,y),.00001f);
        x/=length; y/=length;
    }
    if(manner!=Manner::Exact&&pace.speed<distance-.00001f)pace.to={s.from.x+x*pace.speed,s.from.y+y*pace.speed,s.from.z};
    else {
        const float part=pace.speed/distance;
        pace.to={s.from.x+(s.aim.x-s.from.x)*part,s.from.y+(s.aim.y-s.from.y)*part,s.from.z+(s.aim.z-s.from.z)*part};
    }
    if(const auto* body=Touches(s.from,pace.to,s.radius,bodies)) {
        pace.blocker=body->id;
        // За уходящим идём следом с его скоростью: шаг, стоянка, шаг выглядят как топтание.
        const float part=body->moving?UntilTouch(s.from,pace.to,s.radius+body->radius+.001f,body->at):0;
        pace.speed*=part; pace.follows=pace.speed>.2f*s.speed;
        if(!pace.follows)pace.speed=0;
        const float step=pace.follows?part:0;
        pace.to={s.from.x+(pace.to.x-s.from.x)*step,s.from.y+(pace.to.y-s.from.y)*step,s.from.z+(pace.to.z-s.from.z)*step};
        if(pace.follows)if(const auto* other=Touches(s.from,pace.to,s.radius,bodies)) { pace.blocker=other->id; pace.to=s.from; pace.speed=0; pace.follows=false; }
    }
    return pace;
}

// Просвет в кольце чужих тел, ближайший к нужному направлению.
inline bool FindGap(Point from, float radius, float wanted, const std::vector<Body>& bodies, float& heading) {
    for(int i=0;i<24;++i) {
        const float angle=wanted+(i%2?-1:1)*((i+1)/2)*.261799388f, dx=std::cos(angle), dy=std::sin(angle);
        bool open=true;
        for(const auto& body : bodies) {
            if(!body.solid)continue;
            const float ox=body.at.x-from.x, oy=body.at.y-from.y, along=ox*dx+oy*dy;
            if(along<=0||along>1.8f+body.radius)continue;
            if(std::hypot(ox-dx*along,oy-dy*along)<radius+body.radius-.02f) { open=false; break; }
        }
        if(open) { heading=angle; return true; }
    }
    return false;
}

// Последние положения бойца по шагам игры. Экран рисует кадры между ними с задержкой в один шаг и потому не дёргается.
class MotionTrack {
public:
    struct Mark { Point at; float heading = 0; };
private:
    static constexpr unsigned Size = 8;
    Mark marks[Size];
    unsigned last = 0, count = 0;
    const Mark& Read(unsigned tick) const { return marks[tick%Size]; }
    // Дальше этого за шаг не ходят: бойца переставили.
    static bool Joined(const Mark& a, const Mark& b) { return std::hypot(a.at.x-b.at.x,a.at.y-b.at.y)<1.5f; }
    void Pair(float time, Mark& a, Mark& b, float& part) const {
        const float first=float(last-(count-1)), at=std::clamp(time-1,first,float(last));
        const unsigned low=unsigned(at);
        a=Read(low); b=Read((std::min)(low+1,last)); part=at-float(low);
        if(!Joined(a,b))a=b;
    }
public:
    bool Started() const { return count>0; }
    unsigned Tick() const { return last; }
    const Mark& Now() const { return Read(last); }
    void Clear() { count=0; }
    void Add(unsigned tick, Mark mark) {
        if(count&&tick==last){marks[tick%Size]=mark;return;}
        if(!count||tick!=last+1)count=0;
        marks[tick%Size]=mark; last=tick; count=(std::min)(count+1,Size);
    }
    float Speed(float time) const {
        Mark a,b; float part; Pair(time,a,b,part);
        return std::hypot(b.at.x-a.at.x,b.at.y-a.at.y);
    }
    Mark At(float time) const {
        Mark a,b; float part; Pair(time,a,b,part);
        return {{a.at.x+(b.at.x-a.at.x)*part,a.at.y+(b.at.y-a.at.y)*part,a.at.z+(b.at.z-a.at.z)*part},
                a.heading+Turned(a.heading,b.heading)*part};
    }
};

// Где боец был недавно. Скрипты карт спрашивают прошлое и отводят по нему героя назад.
class Trail {
    static constexpr unsigned Size = 32;
    Point marks[Size];
    unsigned last = 0, count = 0;
public:
    void Add(unsigned tick, Point at) {
        if(count&&tick==last)--count;
        // Пропуск шагов или скачок: бойца переставили, прежних мест у него нет.
        else if(count&&(tick!=last+1||std::hypot(marks[last%Size].x-at.x,marks[last%Size].y-at.y)>1.5f))count=0;
        marks[tick%Size]=at; last=tick; count=(std::min)(count+1,Size);
    }
    // Самое давнее место, если помним меньше.
    bool Before(unsigned ticks, Point& at) const {
        if(!count)return false;
        at=marks[(last-(std::min)(ticks,count-1))%Size];
        return true;
    }
};
}
