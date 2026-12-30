#pragma once
#include "Geometry.h"
#include <algorithm>
#include <cfloat>
#include <climits>
#include <stdexcept>

namespace Navigation {
// Runtime-only rigid placement. Source poses come from the normal MOB reader;
// the lossless navgeom planes remain the only source of walkable geometry.
struct SceneTransform {
    Point origin;
    std::array<Point,3> axis={Point{1,0,0},Point{0,1,0},Point{0,0,1}};
    bool Same(const SceneTransform& other) const {
        if(Distance(origin,other.origin)>.00001f)return false;
        for(unsigned i=0;i<3;++i)if(Distance(axis[i],other.axis[i])>.00001f)return false;
        return true;
    }
    Point From(const SceneTransform& source,Point p) const {
        const Point d{p.x-source.origin.x,p.y-source.origin.y,p.z-source.origin.z};
        float local[3];for(unsigned i=0;i<3;++i)local[i]=d.x*source.axis[i].x+d.y*source.axis[i].y+d.z*source.axis[i].z;
        Point out=origin;for(unsigned i=0;i<3;++i){out.x+=axis[i].x*local[i];out.y+=axis[i].y*local[i];out.z+=axis[i].z*local[i];}
        return out;
    }
};

inline void TransformSource(Geometry& target,const Geometry& original,int id,const SceneTransform& from,const SceneTransform& to) {
    for(size_t i=0;i<original.ground.size();++i)if(original.ground[i].object==id) {
        auto t=original.ground[i];t.a=to.From(from,t.a);t.b=to.From(from,t.b);t.c=to.From(from,t.c);target.ground[i]=t;
    }
    for(size_t i=0;i<original.flightBoxes.size();++i)if(original.flightBoxes[i].object==id) {
        const auto& box=original.flightBoxes[i];auto& out=target.flightBoxes[i];
        out.minimum={FLT_MAX,FLT_MAX,FLT_MAX};out.maximum={-FLT_MAX,-FLT_MAX,-FLT_MAX};
        for(int c=0;c<8;++c) {
            auto p=to.From(from,{(c&1)?box.maximum.x:box.minimum.x,(c&2)?box.maximum.y:box.minimum.y,(c&4)?box.maximum.z:box.minimum.z});
            out.minimum.x=(std::min)(out.minimum.x,p.x);out.minimum.y=(std::min)(out.minimum.y,p.y);out.minimum.z=(std::min)(out.minimum.z,p.z);
            out.maximum.x=(std::max)(out.maximum.x,p.x);out.maximum.y=(std::max)(out.maximum.y,p.y);out.maximum.z=(std::max)(out.maximum.z,p.z);
        }
    }
}
}
