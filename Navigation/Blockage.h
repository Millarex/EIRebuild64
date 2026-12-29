#pragma once
#include "Build.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

// What leaves a body no room at one point. For the journal only: refusals are decided by the baked mesh.
namespace Navigation {
struct Blockage {
    int object = 0;     // whatever is not a crown: a wall, a stone, a trunk; 0 if nothing
    float gap = 0;      // free height under it, metres
    int crown = 0;      // the lowest foliage over the body
    float crownGap = 0;
    bool forbidden = false; // terrain this body may not enter, usually water
    float slope = 0;    // degrees
};

// Lowest and highest point of the triangle inside the square around `at`.
inline bool HeightsNear(const Triangle& t,Point at,float radius,float& low,float& high) {
    if((std::max)({t.a.x,t.b.x,t.c.x})<at.x-radius||(std::min)({t.a.x,t.b.x,t.c.x})>at.x+radius||
       (std::max)({t.a.y,t.b.y,t.c.y})<at.y-radius||(std::min)({t.a.y,t.b.y,t.c.y})>at.y+radius)return false;
    std::vector<Point> shape={t.a,t.b,t.c},cut;
    const auto clip=[&](auto inside) { // positive value: the point is inside
        cut.clear();
        for(size_t i=0;i<shape.size();++i) {
            const Point a=shape[i],b=shape[(i+1)%shape.size()];const float da=inside(a),db=inside(b);
            if(da>=0)cut.push_back(a);
            if((da>=0)!=(db>=0)) {
                const float f=da/(da-db);
                cut.push_back({a.x+(b.x-a.x)*f,a.y+(b.y-a.y)*f,a.z+(b.z-a.z)*f});
            }
        }
        shape.swap(cut);
    };
    clip([&](Point p){return p.x-at.x+radius;});clip([&](Point p){return at.x+radius-p.x;});
    clip([&](Point p){return p.y-at.y+radius;});clip([&](Point p){return at.y+radius-p.y;});
    if(shape.empty())return false;
    low=1.e30f;high=-1.e30f;
    for(auto p:shape){low=(std::min)(low,p.z);high=(std::max)(high,p.z);}
    return true;
}

inline Blockage FindBlockage(const Geometry& g,const std::set<int>& excluded,const Profile& profile,unsigned bodyClass,
                             Point at,float radius,float height) {
    Blockage found;found.gap=found.crownGap=height;
    for(const auto& c:g.ceilings) {
        const int x0=(std::max)(0,int(std::floor((at.x-radius)/.3f))-c.x),x1=(std::min)(int(c.width)-1,int(std::floor((at.x+radius)/.3f))-c.x),
            y0=(std::max)(0,int(std::floor((at.y-radius)/.3f))-c.y),y1=(std::min)(int(c.height)-1,int(std::floor((at.y+radius)/.3f))-c.y);
        if(x0>x1||y0>y1||excluded.count(c.object))continue;
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
            const auto h=c.heights[size_t(y)*c.width+x];if(h==0xffff)continue;
            const float gap=c.base+h*.05f-at.z;
            if(gap>=0&&gap<found.crownGap){found.crownGap=gap;found.crown=c.object;}
        }
    }
    std::set<std::uint32_t> nearby;
    if(g.tileWidth>0)for(float dy:{-radius,0.f,radius})for(float dx:{-radius,0.f,radius})
        if(const auto* some=g.SurfaceCandidates(ToNav({at.x+dx,at.y+dy,at.z})))nearby.insert(some->begin(),some->end());
    float ground=-1.e30f;
    for(auto i:nearby) {
        const auto& t=g.ground[i];float low,high;
        if(excluded.count(t.object))continue;
        if(!t.terrain) {
            // What the body steps over or stands on does not block it.
            if(!HeightsNear(t,at,radius,low,high)||high<=at.z+profile.climb||low>=at.z+found.gap)continue;
            found.gap=(std::max)(0.f,low-at.z);found.object=t.object;
        } else if(HeightsNear(t,at,.001f,low,high)&&high>ground&&high<=at.z+height) {
            ground=high;
            found.forbidden=!t.classAreas[(std::min)(bodyClass,7u)];
            const float ax=t.b.x-t.a.x,ay=t.b.y-t.a.y,az=t.b.z-t.a.z,bx=t.c.x-t.a.x,by=t.c.y-t.a.y,bz=t.c.z-t.a.z;
            const float x=ay*bz-az*by,y=az*bx-ax*bz,z=ax*by-ay*bx,length=std::sqrt(x*x+y*y+z*z);
            if(length>0)found.slope=std::acos((std::min)(1.f,std::abs(z)/length))*180.f/3.14159265f;
        }
    }
    return found;
}

// One word for the journal. A crown is named only if nothing else would stop the body there.
inline const char* Cause(const Blockage& b,const Profile& profile) {
    return b.object?"object":b.forbidden?"terrain":b.slope>profile.slope?"slope":b.crown?"crown":"unknown";
}

// The place where a route of a lower body becomes too low for a taller one.
inline bool FirstLowPlace(const Mesh& mesh,const std::vector<std::uint64_t>& corridor,Point from,float height,Point& place) {
    const auto mask=ClearanceMask(mesh.profile,height);
    const auto nav=ToNav(from);float last[]={nav.x,nav.y,nav.z};
    for(auto ref:corridor) {
        float next[3];unsigned short flags=0;
        if(!mesh.query||dtStatusFailed(mesh.query->closestPointOnPoly(ref,last,next,nullptr))||dtStatusFailed(mesh.data->getPolyFlags(ref,&flags)))return false;
        std::copy(next,next+3,last);
        if(!(flags&mask)){place=FromNav({last[0],last[1],last[2]});return true;}
    }
    return false;
}
}
