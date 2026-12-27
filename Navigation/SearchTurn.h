#pragma once
#include "Types.h"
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

inline bool KeepFormationOffset(Status status) {
    return status==Status::Complete || status==Status::Updating;
}

struct PositionCursor {
    int target = -1;
    Point source{}, center{}, candidate{};
    unsigned index = 0;
    bool Matches(int id, Point from, Point goal) const {
        return target==id && Distance(source,from)<.001f && Distance(center,goal)<.001f;
    }
};

class SearchTurn {
    struct Entry { int id; unsigned seen; };
    std::deque<Entry> pending;
    unsigned tick = 0;
    bool used = false;
public:
    bool Take(int id, unsigned now) {
        if (now < tick) pending.clear();
        if (now != tick) { tick = now; used = false; }
        // Give the head one full tick to return before dropping a stale request.
        while (!pending.empty() && now - pending.front().seen > 1) pending.pop_front();
        if (!used && (pending.empty() || pending.front().id == id)) {
            if (!pending.empty()) pending.pop_front();
            used = true;
            return true;
        }
        for (auto& entry : pending) if (entry.id == id) { entry.seen = now; return false; }
        pending.push_back({id,now});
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
    bool Full(int id, SearchTurn& turns) {
        if (!Due() || !turns.Take(id,last)) return false;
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
