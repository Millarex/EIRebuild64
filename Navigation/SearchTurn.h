#pragma once
#include "Types.h"
#include <algorithm>
#include <cmath>
#include <deque>

namespace Navigation {
inline bool StationaryPair(Point a, Point b, Point from, Point target) {
    return Distance(a,from)<.001f && Distance(b,target)<.001f;
}
inline bool SameApproach(Point previous, Point oldTarget, Point current, Point target) {
    return Distance({previous.x-oldTarget.x,previous.y-oldTarget.y,previous.z-oldTarget.z},
                    {current.x-target.x,current.y-target.y,current.z-target.z}) <= 1.f;
}
struct YieldFailure {
    Point from, blocker;
    unsigned tick;
    bool Active(Point a, Point b, unsigned now) const {
        return now-tick<15 && Distance(a,from)<.001f && Distance(b,blocker)<.001f;
    }
};

enum class ApproachWait { Blocked, Queue, Updating };

inline bool CanRestInChase(float currentSquared,float nextSquared,float reachSquared) {
    return nextSquared<currentSquared || (currentSquared<=reachSquared && nextSquared<=reachSquared);
}

// At the edge of reach the plain rule changes its mind several times a second.
// Whoever is still running stops only if the target stays close for a while.
constexpr int ChaseRestTicks = 10;
inline bool CanSettleInChase(bool resting,float currentSquared,float nextSquared,float laterSquared,float reachSquared) {
    if(resting)return CanRestInChase(currentSquared,nextSquared,reachSquared);
    return laterSquared<currentSquared || (currentSquared<=reachSquared && laterSquared<=reachSquared);
}
// How far ahead to aim behind a runner. Two ticks end the route every few steps,
// but a faster pursuer must not be sent through the runner's body.
inline int ChaseLead(float distance,float bodies,float closing) {
    if(closing<=0)return 16;
    return int(std::clamp((distance-bodies)/closing,2.f,16.f));
}

inline bool ResumeChase(bool finished,bool moving,float currentSquared,float nextSquared,float reachSquared) {
    return finished && moving && !CanRestInChase(currentSquared,nextSquared,reachSquared);
}

inline bool KeepFormationOffset(Status status) {
    return status==Status::Complete || status==Status::Updating;
}

// Remembers which attack position to try next. The place is kept relative to the
// target, so a chase goes through every position instead of repeating the first.
struct PositionCursor {
    static constexpr unsigned MaxAge = 15;
    int target = -1;
    Point source{}, center{};
    unsigned index = 0, tick = 0;
    bool Matches(int id, Point from, Point goal, unsigned now) const {
        return target==id && now-tick<=MaxAge && SameApproach(source,center,from,goal);
    }
    // A long queue must not make the unit start over, but an abandoned search expires.
    void KeepAlive(unsigned now) { if(now-tick<=MaxAge)tick=now; }
};

// The party waits for bodies to clear an attack position, but not forever.
// The count belongs to one approach: a target that moves away starts a new one.
struct BlockedApproach {
    static constexpr unsigned Limit = 3;
    int target = -1;
    Point source{}, center{};
    unsigned attempts = 0;
    bool Wait(int id, Point from, Point goal) {
        if(target!=id || !SameApproach(source,center,from,goal))*this={id,from,goal,0};
        if(attempts>=Limit)return false;
        ++attempts;
        return true;
    }
};

// An ally makes way in small steps, not in one jump.
struct CrowdSlide {
    static constexpr float Step = .05f; // metres per game tick
    static constexpr unsigned Limit = 40;
    Location goal;
    unsigned left = 0;
    bool Active() const { return left>0; }
    void Begin(const Location& to) { goal=to; left=Limit; }
    void Stop() { left=0; }
    // The next point; the last step ends exactly at the goal.
    Point Next(Point from) {
        const float x=goal.position.x-from.x,y=goal.position.y-from.y,length=std::hypot(x,y);
        if(length<=Step){left=0;return goal.position;}
        --left;
        return {from.x+x*Step/length,from.y+y*Step/length,from.z};
    }
};

struct QueueWait {
    std::uint64_t total=0, count=0;
    unsigned worst=0;
    void Add(unsigned steps) {
        total+=steps;
        ++count;
        if(steps>worst)worst=steps;
    }
    double Mean() const { return count?double(total)/count:0.; }
};

class SearchTurn {
    struct Entry { int id; unsigned seen, first; };
    std::deque<Entry> party, enemies;
    unsigned tick = 0;
    bool used = false, lastParty = false;
public:
    QueueWait partyWait, enemyWait;
    unsigned routes=0, grants=0, yieldFailures=0;
    void EndTick() { routes=grants=yieldFailures=0; }
    bool Take(int id, unsigned now, bool hero=false) {
        if (now < tick) { party.clear(); enemies.clear(); lastParty=false; }
        if (now != tick) { tick = now; used = false; }
        for(auto* queue : {&party,&enemies})
            while(!queue->empty() && now-queue->front().seen>1) queue->pop_front();
        auto& own=hero?party:enemies;
        const bool priority=hero ? (!lastParty || enemies.empty()) : (lastParty || party.empty());
        if (!used && priority && (own.empty() || own.front().id == id)) {
            (hero?partyWait:enemyWait).Add(own.empty()?0:now-own.front().first);
            ++grants;
            if (!own.empty()) own.pop_front();
            used = true;
            lastParty = hero;
            return true;
        }
        for (auto& entry : own) if (entry.id == id) { entry.seen = now; return false; }
        own.push_back({id,now,now});
        return false;
    }
};

inline float RetreatScanRadius(float length) {
    return 10.f + length*1.001f + .01f;
}

struct RetreatRoute {
    std::vector<Location> points;
    std::uint64_t generation=0;
    bool Valid(Point from, Point goal, std::uint64_t current) const {
        return generation==current && points.size()>1 &&
               Distance(points.front().position,from)<.001f &&
               std::hypot(points.back().position.x-goal.x,points.back().position.y-goal.y)<.001f;
    }
};

struct RetreatProbe {
    unsigned direction = 0, last = 0, full = 0, attempts = 0;
    bool started = false, searched = false;
    bool Begin(unsigned tick) {
        if (started && last == tick) return false;
        started = true;
        last = tick;
        return true;
    }
    Point Next(float x, float y) {
        const float length = std::hypot(x,y);
        if (length > 0) { x /= length; y /= length; }
        else { x = 1; y = 0; }
        constexpr float d = .70710678f;
        constexpr Point turns[] = {{1,0},{d,d},{d,-d},{0,1},{0,-1}};
        const auto turn = turns[direction++ % 5];
        return {x*turn.x-y*turn.y,y*turn.x+x*turn.y};
    }
    bool Due() const { return !searched || last-full >= 15; }
    bool Full(int id, SearchTurn& turns,bool hero=false) {
        if (!Due() || !turns.Take(id,last,hero)) return false;
        searched = true;
        full = last;
        return true;
    }
    float Side() {
        constexpr float offsets[] = {0,3,-3};
        return offsets[attempts++ % 3];
    }
};
}
