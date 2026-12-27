#pragma once
#include "Types.h"

namespace Navigation {
struct ShownPath {
    bool valid = false;
    float x = 0, y = 0;
    bool Matches(float goalX, float goalY) const {
        return valid && x == goalX && y == goalY;
    }
};

struct MarkerNode {
    Point position;
    float speed;
};

// Visual samples only. Turns at the preview's effectively infinite angular speed take no ticks.
class MarkerWalker {
    MarkerNode a, b;
    double start = 0, end = 0;
    void SetEnd() {
        const auto p = a.position, q = b.position;
        end = start + std::hypot(q.x-p.x,q.y-p.y) / a.speed;
    }
public:
    MarkerWalker(MarkerNode first, MarkerNode second) : a(first), b(second) { SetEnd(); }

    // Sample times never decrease. Visit skipped corners so surface tracking follows bends.
    template<class Next, class Corner>
    bool Sample(double time, Point& result, Next next, Corner corner) {
        while (time >= end) {
            a = b;
            if (!next(b)) {
                result = a.position;
                return false;
            }
            corner(a.position);
            start = end;
            SetEnd();
        }
        const float f = float((time-start)/(end-start));
        const auto p = a.position, q = b.position;
        result = {p.x+(q.x-p.x)*f, p.y+(q.y-p.y)*f, p.z+(q.z-p.z)*f};
        return true;
    }
};
}
