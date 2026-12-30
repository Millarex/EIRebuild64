#pragma once
#include "Types.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Места вокруг цели. Каждый боец занимает своё место по размеру тела, свои на него не лезут.
// Крупному место достаётся первым: мелкие рядом уступают сами.
namespace Navigation {
struct PlaceBody {
    int id = 0;
    Point at;
    float radius = 0;
    bool ally = false;     // свой: сквозь него ходят, но места его не занимают
    bool standing = false; // стоит и бьёт
};
struct TakenPlace { int id = 0; Point at; float radius = 0; }; // место, к которому свой ещё идёт или где стоит

struct PlaceAsk {
    int id = 0, target = 0;
    Point from, center;
    float radius = 0, targetRadius = 0, reach = 0; // reach: удар достаёт на столько между центрами
    bool front = true;  // место для удара или отдых вторым рядом
    bool avoid = false; // к месту bad недавно не удалось подойти
    Point bad;
};
struct Place { Point at; float angle = 0, distance = 0; };

inline bool Outranks(float mine, float other) { return mine>1.5f*other; }

// Боец пришёл на место? У места для удара недостаточно быть рядом: оттуда должен доставать удар.
enum class Arrival { Walk, Here, Useless }; // Useless: стоит точно на месте, а удар не достаёт
inline Arrival Arrived(bool front, bool chase, float left, float distance, float reach) {
    if(!front||distance<=reach)return left<.1f?Arrival::Here:Arrival::Walk;
    if(left>=.02f)return Arrival::Walk;
    return chase?Arrival::Here:Arrival::Useless;
}

// Бьющему нужно место для замаха: худой занимает рядом со своими не меньше этого.
constexpr float ElbowRoom = .55f;

inline bool PlaceFree(const PlaceAsk& ask, Point at, const std::vector<PlaceBody>& bodies, const std::vector<TakenPlace>& taken) {
    const float least=ask.front?ElbowRoom:0, mine=(std::max)(ask.radius,least);
    for(const auto& body : bodies) {
        if(body.id==ask.id||body.id==ask.target)continue;
        if(body.ally&&(!body.standing||Outranks(ask.radius,body.radius)))continue;
        if(std::hypot(body.at.x-at.x,body.at.y-at.y)<(body.ally?(std::max)(body.radius,least)+mine-.02f:body.radius+ask.radius))return false;
    }
    for(const auto& place : taken) {
        if(place.id==ask.id||Outranks(ask.radius,place.radius))continue;
        if(std::hypot(place.at.x-at.x,place.at.y-at.y)<(std::max)(place.radius,least)+mine+.04f)return false;
    }
    return true;
}

// fits(point) проверяет карту. Она дорогая, поэтому спрашиваем только про лучшие места.
template<class Fits>
bool FindPlace(const PlaceAsk& ask, const std::vector<PlaceBody>& bodies, const std::vector<TakenPlace>& taken, Fits fits, Place& result) {
    constexpr float circle=6.28318530718f;
    struct Candidate { Place place; float cost; };
    std::vector<Candidate> candidates;
    const float mine=std::atan2(ask.from.y-ask.center.y,ask.from.x-ask.center.x), touch=ask.radius+ask.targetRadius;
    if(ask.front&&ask.reach<touch+.02f)return false;
    auto ring=[&](float distance,float step=1.1f) {
        const int count=std::clamp(int(circle*distance/((std::max)(ask.radius,.05f)*step)),8,64);
        for(int i=0;i<count;++i) {
            const float angle=mine+(i%2?-1:1)*((i+1)/2)*circle/count;
            const Point at{ask.center.x+distance*std::cos(angle),ask.center.y+distance*std::sin(angle),ask.center.z};
            if(ask.avoid&&std::hypot(at.x-ask.bad.x,at.y-ask.bad.y)<ask.radius)continue;
            if(PlaceFree(ask,at,bodies,taken))
                candidates.push_back({{at,angle,distance},std::fabs(std::remainder(angle-mine,circle))*distance+distance*2.5f});
        }
    };
    auto choose=[&](unsigned tries) {
        std::stable_sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b){return a.cost<b.cost;});
        for(const auto& candidate : candidates) {
            if(!tries--)break;
            if(fits(candidate.place.at)) { result=candidate.place; return true; }
        }
        candidates.clear();
        return false;
    };
    if(ask.front) {
        // Удар достаёт чуть дальше касания, поэтому место ближе края: дошёл, значит достаёт.
        const float distance=touch+(std::min)((ask.reach-touch)*.4f,.2f);
        ring(distance);
        if(candidates.empty())ring(distance,.2f); // узкое место между своими редкие точки не находят
        return choose(4);
    }
    const float first=(std::max)(touch,ask.reach)+.55f, step=2*ask.radius+.25f;
    for(int i=0;i<5&&candidates.empty();++i)ring(first+i*step);
    if(choose(4))return true;
    for(int i=5;i<11;++i)ring(first+i*step);
    return choose(16);
}
}
