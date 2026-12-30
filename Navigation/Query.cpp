#include "Query.h"
#ifdef TRACY_ENABLE
#include <tracy/Tracy.hpp>
#include <cstdio>
#endif
#include "LiveQuery.h"
#include "Profiles.h"
#include "../external/recastnavigation/Detour/Include/DetourNavMeshQuery.h"
#include "../external/recastnavigation/Detour/Include/DetourNode.h"
#include <algorithm>
#include <iterator>
#include <unordered_set>
#include <chrono>


namespace Navigation {
const char* StatusName(Status s) {
    switch(s){case Status::Complete:return "complete";case Status::NoMesh:return "no_mesh";case Status::Invalid:return "invalid";case Status::NoStart:return "no_start";case Status::NoGoal:return "no_goal";case Status::NoPath:return "no_path";case Status::Limit:return "search_limit";case Status::TooLong:return "too_long";case Status::Updating:return "updating";}return "invalid";
}
namespace {
constexpr unsigned SmoothingSamples=512;
constexpr unsigned SmoothingMicroseconds=1000;
dtNavMeshQuery* Query(const Mesh& m) {
    return m.query.get();
}
unsigned short ClassFlags(const Mesh& mesh,unsigned short flags) {
    return flags?flags:ExcludeClass(mesh.profile.materialClass);
}
Location Address(const Mesh& m,Point p,dtPolyRef ref,float height,float referenceZ,dtNavMeshQuery* observer=nullptr) {
    Location l;l.position=FromNav(p);l.radius=m.profile.radius;l.height=height;l.polygon=ref;l.generation=m.generation;
    unsigned char area=1;m.data->getPolyArea(ref,&area);l.area=area;
    if(Flies(m.profile)) {
        float point[]={p.x,p.y,p.z},closest[3]{};
        auto* query=observer?observer:m.query.get();
        if(query&&dtStatusSucceed(query->closestPointOnPoly(ref,point,closest,nullptr))&&std::hypot(closest[0]-p.x,closest[2]-p.z)<=.001f){l.position=FromNav({closest[0],closest[1],closest[2]});l.surface=1;}
        return l;
    }
    const dtMeshTile* tile=nullptr;const dtPoly* poly=nullptr;
    if(!m.sources||dtStatusFailed(m.data->getTileAndPolyByRef(ref,&tile,&poly)))return l;
    const auto key=std::make_pair(tile->header->x,tile->header->y);
    const auto identities=m.polygonSurfaces.find(key);
    const auto* triangles = m.sources->SurfaceCandidates(p);
    const size_t index=size_t(poly-tile->polys);
    if(identities==m.polygonSurfaces.end()||index>=identities->second.size()||!triangles)return l;
    const auto& surfaces=identities->second[index];
    float best=1.e30f,terrainZ=-1.e30f;
    std::vector<std::pair<float,std::uint64_t>> heights;std::vector<float> ceilings;
    for(size_t i:*triangles) {
        const auto& original=m.sources->ground[i];
        const auto surface=original.surface;
        // Recast can join a sub-cell seam between imported BASE faces. Only
        // declared connected BASE planes may cover it, never solid BV tops.
        // The spatial catalogue includes the same quarter-cell margin.
        const float tolerance=original.terrain?.0011f:m.profile.cellSize*.25f;
        if(l.position.x<std::min({original.a.x,original.b.x,original.c.x})-tolerance||
            l.position.x>std::max({original.a.x,original.b.x,original.c.x})+tolerance||
            l.position.y<std::min({original.a.y,original.b.y,original.c.y})-tolerance||
            l.position.y>std::max({original.a.y,original.b.y,original.c.y})+tolerance)continue;
        if(m.excludedObjects.count(original.object))continue;
        const auto t=Surface(original,m.profile);if(!t.area)continue;
        const float ax=t.b.x-t.a.x,ay=t.b.y-t.a.y,bx=t.c.x-t.a.x,by=t.c.y-t.a.y,det=ax*by-ay*bx;
        // Walkability is owned by the baked mesh. This function evaluates
        // original support Z, including the sub-cell edge of a terrain triangle.
        if(det<=1.e-8f)continue;
        const float x=l.position.x-t.a.x,y=l.position.y-t.a.y;
        const float u=(x*by-y*bx)/det,v=(ax*y-ay*x)/det;
        // Footprint margins are measured in metres, not barycentric coordinates.
        const float e0=std::max(0.f,-u)*std::abs(det)/std::max(1.e-8f,std::hypot(bx,by));
        const float e1=std::max(0.f,-v)*std::abs(det)/std::max(1.e-8f,std::hypot(ax,ay));
        const float e2=std::max(0.f,u+v-1)*std::abs(det)/std::max(1.e-8f,std::hypot(bx-ax,by-ay));
        if(std::max({e0,e1,e2})>tolerance)continue;
        // The margin widens the footprint, not the height: a steep face at a plank joint,
        // continued 2.5 cm past its edge, stood a metre and a half above the deck.
        const float z=std::clamp(t.a.z+u*(t.b.z-t.a.z)+v*(t.c.z-t.a.z),std::min({t.a.z,t.b.z,t.c.z}),std::max({t.a.z,t.b.z,t.c.z}));
        if(t.terrain) {
            terrainZ=std::max(terrainZ,z);
        }
        if(!t.terrain)ceilings.push_back(z);
        if(std::find(surfaces.begin(),surfaces.end(),surface)!=surfaces.end())
            heights.emplace_back(z,surface);
    }
    // Remove physically unavailable supports before choosing a floor.
    heights.erase(std::remove_if(heights.begin(),heights.end(),[&](const auto& at) {
        if(at.second!=1&&at.first<terrainZ-.015f)return true;
        for(float upper:ceilings)if(upper>at.first+.001f&&upper-at.first<height)return true;
        return false;
    }),heights.end());
    // Connected source IDs may span a bridge and terrain at its end. Use
    // local mesh Z only to distinguish competing levels, never as an absolute
    // admission bound: a lone ground support survives raster/source offsets.
    // Callers may pass body Z, so obtain mesh Z from the polygon itself.
    float input[]={p.x,p.y,p.z},closest[3]{};
    auto* query=observer?observer:m.query.get();
    float floorZ=0;bool floorKnown=false;
    if(!heights.empty()&&query&&dtStatusSucceed(query->closestPointOnPoly(ref,input,closest,nullptr))) {
        const auto floor=std::min_element(heights.begin(),heights.end(),[&](const auto& a,const auto& b) {
            const float da=std::abs(a.first-closest[1]),db=std::abs(b.first-closest[1]);
            return da<db||(da==db&&a.second<b.second);
        });
        floorZ=floor->first;floorKnown=true;
    }
    for(const auto& at:heights) {
        if(floorKnown&&std::abs(at.first-floorZ)>m.profile.climb+m.profile.cellHeight+.001f)continue;
        const float distance=std::abs(at.first-referenceZ);
        // Coplanar BASE overlaps share one stable address, independent of
        // the queried polygon or traversal direction. Sub-millimetre placement
        // noise is not a second floor/ceiling. The source Z is never shifted.
        if(distance<best-.001f||(std::abs(distance-best)<=.001f&&at.second<l.surface)) {
            best=distance;l.surface=at.second;l.position.z=at.first;
        }
    }
    return l;
}
bool Nearest(const Mesh& m,dtNavMeshQuery& q,Point point,float horizontal,float vertical,const dtQueryFilter& filter,dtPolyRef& ref,Point& result,std::uint64_t hint=0,float height=0) {
    if(!Finite(point)||!m.sources||!std::isfinite(horizontal)||horizontal<0||!std::isfinite(vertical)||vertical<=0)return false;
    const auto p=ToNav(point);const auto& g=*m.sources;
    // Enumerate overlapping XY polygons through the whole source height range.
    // Detour's fan Z is neither a floor selector nor an admission threshold.
    const float pos[]={p.x,Flies(m.profile)?0.f:(g.minimum.y+g.maximum.y)*.5f,p.z};
    const float ext[]={horizontal,Flies(m.profile)?1.e6f:(g.maximum.y-g.minimum.y)*.5f+2,horizontal};
    dtPolyRef refs[2048];int count=0;ref=0;
    const auto status=q.queryPolygons(pos,ext,&filter,refs,&count,2048);
    if(dtStatusFailed(status)||dtStatusDetail(status,DT_BUFFER_TOO_SMALL))return false;
    height=height>0?height:m.profile.height;
    std::vector<std::pair<dtPolyRef,Location>> candidates;
    for(int i=0;i<count;++i) {
        const float input[]={p.x,p.y,p.z};float near[3]{};
        if(dtStatusFailed(q.closestPointOnPoly(refs[i],input,near,nullptr)))continue;
        auto at=Address(m,{near[0],near[1],near[2]},refs[i],height,point.z,&q);
        if(!at.surface)continue;
        const float xy=std::hypot(at.position.x-point.x,at.position.y-point.y),dz=std::abs(at.position.z-point.z);
        // The requested horizontal tolerance is the full admission bound.
        // Adding another millimetre made strict 1 mm support queries accept
        // targets that the physical step correctly rejects as outside its mesh.
        if(xy>horizontal||(!Flies(m.profile)&&dz>vertical))continue;
        candidates.emplace_back(refs[i],at);
    }
    float best=1.e30f;bool exact=false;std::uint64_t selectedSurface=0;
    for(const auto& candidate:candidates) {
        const auto& at=candidate.second;bool covered=false;
        for(const auto& upper:candidates)if(std::hypot(at.position.x-upper.second.position.x,at.position.y-upper.second.position.y)<=.001f&&upper.second.position.z>at.position.z+.001f&&upper.second.position.z-at.position.z<height) {covered=true;break;}
        if(covered)continue;
        const float xy=std::hypot(at.position.x-point.x,at.position.y-point.y),dz=std::abs(at.position.z-point.z);
        const bool same=xy<=.001f;if(exact&&!same)continue;
        const float score=xy*xy+dz*dz;
        if((same&&!exact)||score<best-.000001f||
            (same==exact&&std::abs(score-best)<=.000001f&&((at.surface==hint&&selectedSurface!=hint)||(!hint&&at.surface<selectedSurface)))) {
            best=score;ref=candidate.first;result=ToNav(at.position);exact=same;selectedSurface=at.surface;
        }
    }
    return ref!=0;
}
// Geometric distance is measured from the click in map XY, with the
// original support height breaking ties between overlapping floors.
struct ClosestGoalQuery final : dtPolyQuery {
    const Mesh& mesh;dtNavMeshQuery& query;Point target;float height;
    Location best;float bestXY=1.e30f,bestZ=1.e30f;
    float maximumXY,maximumZ;
    std::unordered_set<dtPolyRef> seen;bool limited=false;
    ClosestGoalQuery(const Mesh& m,dtNavMeshQuery& q,Point p,float h,float radius=1.e15f,float vertical=1.e15f)
        :mesh(m),query(q),target(p),height(h),maximumXY(radius*radius),maximumZ(vertical){seen.reserve(256);}
    void Consider(dtPolyRef ref) {
        const auto nav=ToNav(target);const float input[]={nav.x,nav.y,nav.z};float near[3]{};
        if(dtStatusFailed(query.closestPointOnPoly(ref,input,near,nullptr)))return;
        const float dx=near[0]-nav.x,dy=near[2]-nav.z,xy=dx*dx+dy*dy;
        if(xy>maximumXY||xy>bestXY+.000001f)return;
        const auto at=Address(mesh,{near[0],near[1],near[2]},ref,height,target.z);
        if(!at.surface)return;
        const float dz=std::abs(at.position.z-target.z);
        if(dz>maximumZ)return;
        if(!best.polygon||xy<bestXY-.000001f||
           (std::abs(xy-bestXY)<=.000001f&&(dz<bestZ-.001f||
            (std::abs(dz-bestZ)<=.001f&&ref<best.polygon)))) {
            best=at;bestXY=xy;bestZ=dz;
        }
    }
    void process(const dtMeshTile*,dtPoly**,dtPolyRef* refs,int count) override {
        for(int i=0;i<count;++i) {
            if(limited)return;
            if(!seen.insert(refs[i]).second)continue;
            if(seen.size()>65535){limited=true;return;}
            Consider(refs[i]);
        }
    }
};
Status ClosestGoal(const Mesh& mesh,dtNavMeshQuery& query,Point point,
                   const dtQueryFilter& filter,float height,Location& result) {
    if(!mesh.sources)return Status::NoGoal;
    const auto nav=ToNav(point);const auto& g=*mesh.sources;
    const float center[]={nav.x,Flies(mesh.profile)?0.f:(g.minimum.y+g.maximum.y)*.5f,nav.z};
    // A click outside the mesh still has a nearest polygon. Search the map
    // bounds, then let Detour return the reachable part of its corridor.
    const float maximum=std::max({.15f,std::abs(nav.x-g.minimum.x),std::abs(nav.x-g.maximum.x),
                                 std::abs(nav.z-g.minimum.z),std::abs(nav.z-g.maximum.z)})+mesh.profile.cellSize;
    ClosestGoalQuery closest(mesh,query,point,height,maximum);float radius=.15f;
    for(;;) {
        const float extent[]={radius,Flies(mesh.profile)?1.e6f:(g.maximum.y-g.minimum.y)*.5f+2,radius};
        const auto status=query.queryPolygons(center,extent,&filter,&closest);
        if(dtStatusFailed(status)||closest.limited)return Status::Limit;
        // An XY circle inside the queried square proves that no unqueried
        // polygon can be closer. Each polygon is evaluated at most once.
        if(closest.best.polygon&&closest.bestXY<=radius*radius+.000001f) {
            result=closest.best;return Status::Complete;
        }
        if(radius>=maximum)return Status::NoGoal;
        radius=std::min(maximum,radius*2);
    }
}
bool Start(const Mesh& mesh,dtNavMeshQuery& q,Point p,const dtQueryFilter& filter,dtPolyRef& ref,Point& near,Point& actual,bool& ingress,float height,const Location* address=nullptr) {
    ingress=false;
    // Keep the address reached by the previous move. A new nearest-poly
    // search at every edge can choose a different overlapping floor/region.
    if(address&&address->generation==mesh.generation&&q.isValidPolyRef(address->polygon,&filter)) {
        const auto nav=ToNav(p);const float point[]={nav.x,nav.y,nav.z};float closest[3]{};
        if(dtStatusSucceed(q.closestPointOnPoly(address->polygon,point,closest,nullptr))&&
            std::hypot(closest[0]-nav.x,closest[2]-nav.z)<=.001f) {
            const auto at=Address(mesh,{closest[0],closest[1],closest[2]},address->polygon,height,p.z,&q);
            if(at.surface&&std::abs(at.position.z-p.z)<=mesh.profile.climb+.001f) {
                ref=address->polygon;near=ToNav(at.position);actual=at.position;return true;
            }
        }
    }
    if(!Nearest(mesh,q,p,.05f,4.f,filter,ref,near,0,height))return false;
    actual=FromNav(near);
    ingress=std::hypot(actual.x-p.x,actual.y-p.y)>.001f;
    if(ingress) {
        // The existing 5 cm admission margin is an explicit entry segment,
        // never an unreported replacement of the route's physical origin.
        const auto at=Address(mesh,ToNav(p),ref,height,p.z,&q);
        if(!at.surface||std::abs(at.position.z-p.z)>mesh.profile.climb+.001f)return false;
        actual=at.position;
    }
    return true;
}
bool Limited(dtStatus s){return dtStatusDetail(s,DT_OUT_OF_NODES)||dtStatusDetail(s,DT_BUFFER_TOO_SMALL);}
Route FindAround(const Mesh&,const Request&);
}
bool Project(const Mesh& m,Point p,float horizontal,float vertical,Location& result,float height,unsigned short excludedFlags) {
    if(!m.data||!m.tiles)return false;auto* query=Query(m);if(!query)return false;auto& q=*query;
    height=height>0?height:m.profile.height;const auto mask=ClearanceMask(m.profile,height);if(!mask)return false;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(m,excludedFlags));dtPolyRef ref=0;Point near;
    if(!Nearest(m,q,p,horizontal,vertical,filter,ref,near,0,height))return false;
    result=Address(m,near,ref,height,p.z);return true;
}
bool NearestSupport(const Mesh& m,Point p,float horizontal,float vertical,Location& result,float height,unsigned short excludedFlags) {
    if(!m.data||!m.query||!Finite(p))return false;
    const auto mask=ClearanceMask(m.profile,height);if(!mask)return false;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(m,excludedFlags));
    const auto nav=ToNav(p);const float pos[]={nav.x,nav.y,nav.z},ext[]={horizontal,vertical,horizontal};
    dtPolyRef ref=0;float near[3]{};
    if(dtStatusFailed(m.query->findNearestPoly(pos,ext,&filter,&ref,near))||!ref)return false;
    result=Address(m,{near[0],near[1],near[2]},ref,height,p.z);
    return result.surface&&std::hypot(result.position.x-p.x,result.position.y-p.y)<=horizontal&&std::abs(result.position.z-p.z)<=vertical;
}
bool ResolveLocation(const Mesh& m,Point p,const Location* hint,Location& result,float height,unsigned short excludedFlags) {
    if(!m.query||!m.data||!m.tiles)return false;
    const auto mask=ClearanceMask(m.profile,height);if(!mask)return false;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(m,excludedFlags));dtPolyRef ref=0;Point near;
    if(!Nearest(m,*m.query,p,1.f,4.f,filter,ref,near,hint?hint->surface:0,height))return false;
    result=Address(m,near,ref,height,p.z);return result.surface!=0;
}
bool StartLocation(const Mesh& m,Point p,Location& result,float height,unsigned short excludedFlags) {
    if(!m.data||!m.tiles)return false;auto* query=Query(m);if(!query)return false;
    height=height>0?height:m.profile.height;const auto mask=ClearanceMask(m.profile,height);if(!mask)return false;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(m,excludedFlags));dtPolyRef ref=0;Point near,actual;bool ingress=false;
    if(!Start(m,*query,p,filter,ref,near,actual,ingress,height))return false;
    result=Address(m,ingress?ToNav(actual):near,ref,height,p.z);return true;
}
bool ClosestLocation(const Mesh& m,Point point,Location& result,float height,unsigned short excludedFlags) {
    if(!m.query||!m.data||!m.tiles)return false;
    dtQueryFilter filter;filter.setIncludeFlags(ClearanceMask(m.profile,height));filter.setExcludeFlags(ClassFlags(m,excludedFlags));
    return ClosestGoal(m,*m.query,point,filter,height,result)==Status::Complete;
}
Route Find(const Mesh &m, const Request &r, [[maybe_unused]] std::uint32_t traceUnitId)
{
#ifdef TRACY_ENABLE
    ZoneScopedN("Navigation.Find");
#endif
    const auto began=std::chrono::steady_clock::now();
    const auto deadline=began+std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double,std::milli>(r.frameBudgetMs?*r.frameBudgetMs:4.));
    struct ChargeBudget {
        double* budget;std::chrono::steady_clock::time_point began;
        ~ChargeBudget(){if(budget)*budget=std::max(0.,*budget-std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count());}
    } charge{r.frameBudgetMs,began};
    Route result;if(!m.data||!m.tiles){result.status=Status::NoMesh;return result;}
    if(!Finite(r.source)||!Finite(r.goal)||!std::isfinite(r.maxLength)||r.maxLength<0||!std::isfinite(r.goalRadius)||r.goalRadius<0)return result;
    if(r.frameBudgetMs&&*r.frameBudgetMs<=0&&!(r.sliced&&r.ensureProgress)){result.status=Status::Updating;return result;}
    auto* q=Query(m);if(!q){result.status=Status::Limit;return result;}
    const float height=r.height>0?r.height:m.profile.height;const auto mask=ClearanceMask(m.profile,height);if(!mask)return result;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(m,r.excludedFlags));for(int i=1;i<16;++i){if(!(r.areaCosts[i]>0&&std::isfinite(r.areaCosts[i])))return result;filter.setAreaCost(i,r.areaCosts[i]);}
    if(r.obstacles&&!r.obstacles->empty())return FindAround(m,r);
    dtPolyRef from=0,to=0;Point source,goal,actual;bool ingress=false;
    if(!Start(m,*q,r.source,filter,from,source,actual,ingress,height,r.start)){result.status=Status::NoStart;return result;}
    const bool reuseClosestReachable = r.sliced && r.sliced->initialized &&
                                       r.sliced->closestReachableFrom == from &&
                                       r.sliced->closestReachablePolygon;
    if (reuseClosestReachable)
    {
        to = r.sliced->closestReachablePolygon;
        goal = r.sliced->closestReachablePoint;
        result.goalStatus = Status::NoPath;
    }
    else if (!Nearest(m, *q, r.goal, std::max(.15f, r.goalRadius), 4.f, filter, to, goal,
                      r.goalSupport ? r.goalSupport->surface : 0, height))
    {
        if(r.goalPolicy==GoalPolicy::Exact&&m.profile.movement==Movement::Ground){result.status=Status::NoGoal;return result;}
        Location closest;const auto selected=ClosestGoal(m,*q,r.goal,filter,height,closest);
        if(selected!=Status::Complete){result.status=selected;return result;}
        to=closest.polygon;goal=ToNav(closest.position);result.goalStatus=Status::NoGoal;
    }
    const bool disconnected = !reuseClosestReachable && !Connected(m, from, to);
    if(disconnected&&r.goalPolicy==GoalPolicy::ClosestReachable) {
#ifdef TRACY_ENABLE
        ZoneNamedN(scan, "Navigation.ClosestReachable.Scan", true);
        std::size_t componentSize = 0;
        std::size_t scanned = 0;
        std::size_t candidates = 0;
#endif
        ClosestGoalQuery closest(m,*q,r.goal,height);
        auto consider = [&](dtPolyRef ref) {
            if (!q->isValidPolyRef(ref, &filter))
                return;
#ifdef TRACY_ENABLE
            ++candidates;
#endif
            closest.Consider(ref);
        };
        // Connected returns false only when both refs have known, different roots.
        const auto root = m.components.find(from)->second;
        const auto component = m.componentPolygons.find(root);
        if (component != m.componentPolygons.end())
        {
#ifdef TRACY_ENABLE
            componentSize = scanned = component->second.size();
#endif
            for (auto ref : component->second)
                consider(ref);
        }
        else
        {
#ifdef TRACY_ENABLE
            scanned = m.components.size();
#endif
            for (const auto &entry : m.components)
            {
                if (!Connected(m, from, entry.first))
                    continue;
#ifdef TRACY_ENABLE
                ++componentSize;
#endif
                consider(entry.first);
            }
        }
#ifdef TRACY_ENABLE
        if (ZoneIsActiveV(scan))
        {
            char text[512];
            const int size = std::snprintf(
                text, sizeof(text),
                "nav.scan disconnected unit=%u profile=%s from=%llu goal_poly=%llu selected=%llu "
                "source=(%.3f,%.3f,%.3f) goal=(%.3f,%.3f,%.3f) "
                "component_size=%zu scanned=%zu candidates=%zu resumed=%d",
                static_cast<unsigned>(traceUnitId), m.profileId.c_str(),
                static_cast<unsigned long long>(from), static_cast<unsigned long long>(to),
                static_cast<unsigned long long>(closest.best.polygon), r.source.x, r.source.y,
                r.source.z, r.goal.x, r.goal.y, r.goal.z, componentSize, scanned, candidates, r.sliced && r.sliced->initialized ? 1 : 0);
            if (size > 0)
                TracyMessage(text, std::min(static_cast<std::size_t>(size), sizeof(text) - 1));
        }
#endif
        if(!closest.best.polygon){result.status=Status::NoPath;return result;}
        to=closest.best.polygon;goal=ToNav(closest.best.position);result.goalStatus=Status::NoPath;
        if (r.sliced && !r.sliced->initialized)
        {
            r.sliced->closestReachableFrom = from;
            r.sliced->closestReachablePolygon = to;
            r.sliced->closestReachablePoint = goal;
        }
    }
    if(disconnected&&r.goalPolicy==GoalPolicy::Exact){result.status=Status::NoPath;return result;}
    float start[3]={source.x,source.y,source.z},end[3]={goal.x,goal.y,goal.z};
    if(r.sliced&&!r.sliced->query) {
        r.sliced->query.reset(dtAllocNavMeshQuery());
        if(!r.sliced->query||dtStatusFailed(r.sliced->query->init(m.data.get(),65535))){result.status=Status::Limit;return result;}
    }
    if(r.sliced)q=r.sliced->query.get();
    dtStatus status=DT_IN_PROGRESS;
    if(r.sliced) {
        auto& search=*r.sliced;
        if(!search.initialized){search.filter=filter;search.status=q->initSlicedFindPath(from,to,start,end,&search.filter);search.initialized=true;}
        status=search.status;
        bool ensureProgress=r.ensureProgress;
        while(dtStatusInProgress(status)&&(ensureProgress||std::chrono::steady_clock::now()<deadline)) {
            ensureProgress=false;
            int done=0;status=q->updateSlicedFindPath(16,&done);if(!done)break;
        }
        search.status=status;
        // Publish a completed search even if its last batch used the budget.
        if(dtStatusInProgress(status)){result.status=Status::Updating;return result;}
    } else {
        status=q->initSlicedFindPath(from,to,start,end,&filter);
        while(dtStatusInProgress(status)&&std::chrono::steady_clock::now()<deadline){int done=0;status=q->updateSlicedFindPath(64,&done);if(!done)break;}
    }
    const bool limited=dtStatusInProgress(status)||Limited(status);
    if(limited){result.status=Status::Limit;return result;}
    if(dtStatusFailed(status)){result.status=Status::NoPath;return result;}
    const bool reached=from==to||q->isInClosedList(to);
    bool selectedPartial=false;
    if(!reached&&r.goalPolicy==GoalPolicy::ClosestReachable) {
        // Search is exhausted: choose the closest reachable boundary,
        // never an unfinished search prefix. Do not use the heuristic's
        // closest portal midpoint and not the closest point to the unit.
        ClosestGoalQuery closest(m,*q,r.goal,height);
        const auto* pool=q->getNodePool();
        for(int i=1;i<=pool->getNodeCount();++i) {
            const auto* node=pool->getNodeAtIdx(unsigned(i));
            if(node->flags&DT_NODE_CLOSED)closest.Consider(node->id);
        }
        if(!closest.best.polygon)closest.Consider(from);
        if(!closest.best.polygon){result.status=limited?Status::Limit:Status::NoPath;return result;}
        to=closest.best.polygon;goal=ToNav(closest.best.position);
        end[0]=goal.x;end[1]=goal.y;end[2]=goal.z;
        if(result.goalStatus==Status::Complete)result.goalStatus=limited?Status::Limit:Status::NoPath;
        selectedPartial=true;
    }
    auto& corridor=m.scratch.corridor;corridor.resize(8192);int count=0;
    status=selectedPartial?q->finalizeSlicedFindPathPartial(&to,1,corridor.data(),&count,int(corridor.size())):
                           q->finalizeSlicedFindPath(corridor.data(),&count,int(corridor.size()));
    if(Limited(status)){result.status=Status::Limit;return result;}
    if(dtStatusFailed(status)||(!selectedPartial&&dtStatusDetail(status,DT_PARTIAL_RESULT))||!count||corridor[count-1]!=to){result.status=Status::NoPath;return result;}
    corridor.resize(count);
    auto straighten=[&](const std::vector<dtPolyRef>& path,Route& route) {
        auto& points=m.scratch.points;points.resize(8192*3);
        auto& refs=m.scratch.refs;refs.resize(8192);
        auto& flags=m.scratch.flags;flags.resize(8192);int n=0;
        const auto state=q->findStraightPath(start,end,path.data(),int(path.size()),points.data(),flags.data(),refs.data(),&n,8192,DT_STRAIGHTPATH_ALL_CROSSINGS);
        if(Limited(state))return Status::Limit;
        if(dtStatusFailed(state)||n<1||!(flags[n-1]&DT_STRAIGHTPATH_END))return Status::NoPath;
        route.corridor.assign(path.begin(),path.end());
        if(ingress)route.points.push_back(Address(m,ToNav(actual),from,height,r.source.z));
        for(int i=0;i<n;++i) {
            Point p{points[i*3],points[i*3+1],points[i*3+2]};
            auto at=Address(m,p,refs[i]?refs[i]:to,height,route.points.empty()?r.source.z:route.points.back().position.z);
            if(!at.surface)return Status::NoPath;
            if(!route.points.empty()) {
                const auto& previous=route.points.back();const float length=Distance(previous.position,at.position);
                route.length+=length;route.cost+=length*filter.getAreaCost(previous.area);
            }
            route.points.push_back(at);
        }
        return Status::Complete;
    };
    result.status=straighten(corridor,result);
    if(result.status!=Status::Complete){result.points.clear();result.corridor.clear();return result;}
    result.plannedCost=result.cost;
    // The finished search often leaves nothing of the frame budget, and an
    // unsmoothed corridor walks through portal midpoints, up to a third longer
    // than needed. Smoothing runs once per route, so it owns a small slice of
    // time instead of the search's leftovers.
    const auto smoothingDeadline=std::max(deadline,std::chrono::steady_clock::now()+std::chrono::microseconds(SmoothingMicroseconds));
    unsigned smoothingWork=SmoothingSamples;
    if(count>1&&!ingress) {
        // Use the movement portal traversal for visibility too. Detour's float
        // raycast can stop at a shared grid corner although the segment passes
        // through linked polygons, leaving a staircase in an open water field.
        Route candidate;candidate.corridor=result.corridor;
        candidate.points.push_back(result.points.front());
        const auto a=result.points.front().position,b=result.points.back().position;
        const int samples=std::max(1,int(std::ceil(std::hypot(b.x-a.x,b.y-a.y)/m.profile.cellSize)));
        bool clear=unsigned(samples)<=smoothingWork;
        if(clear)smoothingWork-=unsigned(samples);
        for(int i=1;clear&&i<=samples;++i) {
            if((i&15)==1&&std::chrono::steady_clock::now()>=smoothingDeadline){clear=false;break;}
            const float f=float(i)/samples;Location at;
            const auto previous=candidate.points.back();
            clear=Constrain(m,previous.position,{a.x+(b.x-a.x)*f,a.y+(b.y-a.y)*f,a.z+(b.z-a.z)*f},at,height,nullptr,&previous,r.excludedFlags);
            if(!clear)break;
            // Pending scene updates must also see tiles used by this line,
            // which can differ from the original A* corridor.
            if(candidate.corridor.empty()||candidate.corridor.back()!=at.polygon)candidate.corridor.push_back(at.polygon);
            const float length=Distance(previous.position,at.position);
            candidate.length+=length;candidate.cost+=length*filter.getAreaCost(previous.area);
            // Keep material/floor crossings, but no sampling vertices on a
            // straight XY segment. Runtime support still resolves exact Z.
            if(candidate.points.size()>1) {
                const auto& before=candidate.points[candidate.points.size()-2];
                if(before.area==previous.area&&previous.area==at.area)
                    candidate.points.back()=at;
                else candidate.points.push_back(at);
            } else candidate.points.push_back(at);
        }
        if(clear&&candidate.points.back().surface==result.points.back().surface) {
            result.straightCost=candidate.cost;
            const float tolerance=1.e-5f*std::max(1.f,result.cost);
            if(candidate.cost<=result.cost+tolerance) {
                candidate.status=Status::Complete;candidate.goalStatus=result.goalStatus;candidate.plannedCost=result.cost;
                candidate.straightCost=candidate.cost;candidate.straightened=true;
                result=std::move(candidate);
            }
        }
    }
    // A route may turn around land before entering water. Shorten its visible
    // portions too; the source triangle identity is not a raster corner.
    for(size_t i=1;i+1<result.points.size();) {
        if(!smoothingWork||std::chrono::steady_clock::now()>=smoothingDeadline)break;
        const auto a=result.points[i-1],middle=result.points[i],b=result.points[i+1];
        bool clear=a.area==middle.area&&middle.area==b.area;
        const int samples=std::max(1,int(std::ceil(Distance(a.position,b.position)/m.profile.cellSize)));
        clear=clear&&unsigned(samples)<=smoothingWork;
        if(clear)smoothingWork-=unsigned(samples);
        Location previous=a;float cost=0;
        std::vector<dtPolyRef> crossed;
        for(int k=1;clear&&k<=samples;++k) {
            if((k&15)==1&&std::chrono::steady_clock::now()>=smoothingDeadline){clear=false;break;}
            const float f=float(k)/samples;Location at;
            clear=Constrain(m,previous.position,{a.position.x+(b.position.x-a.position.x)*f,a.position.y+(b.position.y-a.position.y)*f,a.position.z+(b.position.z-a.position.z)*f},at,height,nullptr,&previous,r.excludedFlags)&&at.area==a.area;
            if(clear){cost+=Distance(previous.position,at.position)*filter.getAreaCost(previous.area);crossed.push_back(at.polygon);previous=at;}
        }
        const float old=(Distance(a.position,middle.position)+Distance(middle.position,b.position))*filter.getAreaCost(a.area);
        if(clear&&previous.surface==b.surface&&Distance(previous.position,b.position)<.003f&&cost<=old+1.e-5f*std::max(1.f,old)) {
            result.points.erase(result.points.begin()+i);
            result.corridor.insert(result.corridor.end(),crossed.begin(),crossed.end());
            result.straightened=true;if(i>1)--i;
        } else ++i;
    }
    result.length=result.cost=0;
    for(size_t i=1;i<result.points.size();++i) {
        const auto& a=result.points[i-1];const float length=Distance(a.position,result.points[i].position);
        result.length+=length;result.cost+=length*filter.getAreaCost(a.area);
    }
    if(result.straightened)result.straightCost=result.cost;
    if(Flies(m.profile)&&result.points.size()>1) {
        std::vector<Location> sampled;sampled.push_back(result.points.front());result.length=0;
        for(size_t i=1;i<result.points.size();++i) {
            auto a=result.points[i-1].position,b=result.points[i].position;
            const int count=std::max(1,int(std::ceil(std::hypot(b.x-a.x,b.y-a.y)/.25f)));
            if(sampled.size()+count>60000){result.status=Status::Limit;result.points.clear();return result;}
            for(int k=1;k<=count;++k) {
                const float f=float(k)/count;Location at;
                if(!Project(m,{a.x+(b.x-a.x)*f,a.y+(b.y-a.y)*f,a.z+(b.z-a.z)*f},.001f,1.e6f,at,height,r.excludedFlags)){result.status=Status::NoPath;result.points.clear();return result;}
                result.length+=Distance(sampled.back().position,at.position);sampled.push_back(at);
            }
        }
        result.points=std::move(sampled);result.cost=result.length;
    }
    if(result.length>r.maxLength){result.points.clear();result.corridor.clear();result.status=Status::TooLong;return result;}
    result.status=Status::Complete;return result;
}
namespace {
Route FindAround(const Mesh& mesh,const Request& input) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(4);
    const auto exhausted=[&]{return std::chrono::steady_clock::now()>=deadline;};
    auto& scratch=mesh.scratch;auto& obstacles=scratch.obstacles;obstacles=*input.obstacles;
    for(auto& obstacle:obstacles) {
        const float d=std::hypot(input.source.x-obstacle.position.x,input.source.y-obstacle.position.y);
        obstacle.radius+=std::clamp(d-obstacle.radius-.0002f,0.f,.02f);
    }
    Request request=input;request.obstacles=&obstacles;
    Request plain=request;plain.obstacles=nullptr;
    const bool reuse=input.reuseRoute&&!input.reuseRoute->points.empty()&&Distance(input.reuseRoute->points.back().position,input.goal)<.003f;
    auto direct=reuse?*input.reuseRoute:Find(mesh,plain);
    if(direct.status!=Status::Complete||direct.points.empty())return direct;
    auto intersects=[&](Point a,Point b,const Obstacle& obstacle) {
        const float dx=b.x-a.x,dy=b.y-a.y,length=dx*dx+dy*dy;
        const float t=length>0?std::clamp(((obstacle.position.x-a.x)*dx+(obstacle.position.y-a.y)*dy)/length,0.f,1.f):0;
        if(std::abs(a.z+(b.z-a.z)*t-obstacle.position.z)>2.f)return false;
        const float ax=a.x-obstacle.position.x,ay=a.y-obstacle.position.y;
        const float before=ax*ax+ay*ay,after=(ax+dx)*(ax+dx)+(ay+dy)*(ay+dy);
        if(std::hypot(a.x-request.source.x,a.y-request.source.y)<=.001f&&before<obstacle.radius*obstacle.radius&&ax*dx+ay*dy>=0&&after>before+.00001f)return false;
        return std::hypot(a.x+dx*t-obstacle.position.x,a.y+dy*t-obstacle.position.y)+.0001f<obstacle.radius;
    };
    auto clearSegment=[&](Point a,Point b) {for(const auto& o:obstacles)if(intersects(a,b,o))return false;return true;};
    // Bypass only the first blocking cluster. Farther bodies will be observed
    // when the walker reaches them; the already planned far route is retained.
    std::vector<const Obstacle*> rings;
    for(size_t i=1;i<direct.points.size()&&rings.empty();++i) {
        if(Distance(direct.points[i-1].position,request.source)>24.f)break;
        for(const auto& o:obstacles)if(intersects(direct.points[i-1].position,direct.points[i].position,o)){rings.push_back(&o);break;}
    }
    if(rings.empty())return direct;
    // Между телом и краем карты проход бывает уже 5 см, редкие точки его пропускают. Большой толпе хватает редких.
    int around=24;float widen=.991444861f;
    const auto ringRadius=[&](const Obstacle& o){return (o.radius+.01f)/widen;};
    constexpr size_t maxRings=12;
    for(size_t i=0;i<rings.size();++i)for(const auto& o:obstacles) {
        if(std::find(rings.begin(),rings.end(),&o)!=rings.end()||std::abs(o.position.z-rings[i]->position.z)>2.f)continue;
        if(std::hypot(o.position.x-rings[i]->position.x,o.position.y-rings[i]->position.y)>ringRadius(o)+ringRadius(*rings[i]))continue;
        if(rings.size()==maxRings){Route failed;failed.status=Status::Limit;return failed;}
        rings.push_back(&o);
    }
    if(rings.size()>4){around=12;widen=.965925826f;}
    float reach=0;
    for(const auto* o:rings)reach=std::max(reach,std::hypot(o->position.x-request.source.x,o->position.y-request.source.y)+ringRadius(*o)+1.f);
    if(reach>24.f){Route failed;failed.status=Status::Limit;return failed;}
    const float height=request.height>0?request.height:mesh.profile.height;
    if(exhausted()){Route failed;failed.status=Status::Limit;return failed;}
    Location anchor=direct.points.back();size_t tail=direct.points.size();float along=0;
    for(size_t i=1;i<direct.points.size();++i) {
        const auto a=direct.points[i-1].position,b=direct.points[i].position;const float length=std::hypot(b.x-a.x,b.y-a.y);
        if(length>0&&along+length>=reach) {
            const float f=std::clamp((reach-along)/length,0.f,1.f);
            const Point point{a.x+(b.x-a.x)*f,a.y+(b.y-a.y)*f,a.z+(b.z-a.z)*f};
            if(!Project(mesh,point,.001f,4.f,anchor,height,request.excludedFlags)){Route failed;failed.status=Status::NoGoal;return failed;}
            tail=i;break;
        }
        along+=length;
    }
    auto& nodes=scratch.nodes;nodes.clear();Location source;
    if(!StartLocation(mesh,request.source,source,height,request.excludedFlags)){Route failed;failed.status=Status::NoStart;return failed;}
    if(!anchor.polygon&&!Project(mesh,anchor.position,.001f,4.f,anchor,height,request.excludedFlags)){Route failed;failed.status=Status::NoGoal;return failed;}
    nodes.push_back(source);nodes.push_back(anchor);
    // The route already goes around the map's own corners. Beside a totem or a wall
    // no point near the body is in sight, but those corners are.
    for(size_t i=1;i+1<direct.points.size()&&i<tail&&nodes.size()<18;++i) {
        const auto corner=direct.points[i].position;Location at;
        if(Project(mesh,corner,.001f,4.f,at,height,request.excludedFlags)&&clearSegment(at.position,at.position))nodes.push_back(at);
    }
    for(const auto* o:rings)for(int i=0;i<around;++i) {
        if(exhausted()){Route failed;failed.status=Status::Limit;return failed;}
        const float angle=float(i)*6.283185307f/around,radius=ringRadius(*o);Location at;
        const Point p{o->position.x+radius*std::cos(angle),o->position.y+radius*std::sin(angle),o->position.z};
        if(Project(mesh,p,.001f,4.f,at,height,request.excludedFlags)&&clearSegment(at.position,at.position))nodes.push_back(at);
    }
    // Вплотную к телу редкие точки вокруг него не видны: сначала нужен шаг в сторону от него.
    if(std::any_of(rings.begin(),rings.end(),[&](const Obstacle* o){return std::hypot(o->position.x-request.source.x,o->position.y-request.source.y)<ringRadius(*o)+.05f;}))
        for(int i=0;i<16;++i) {
            const float angle=float(i)*6.283185307f/16;Location at;
            const Point p{request.source.x+.35f*std::cos(angle),request.source.y+.35f*std::sin(angle),request.source.z};
            if(Project(mesh,p,.001f,4.f,at,height,request.excludedFlags)&&clearSegment(source.position,at.position))nodes.push_back(at);
        }
    Route edge;
    auto segment=[&](const Location& a,const Location& b) {
        edge.points.clear();edge.corridor.clear();edge.length=edge.cost=0;
        edge.points.push_back(a);Location previous=a;
        const int samples=std::max(1,int(std::ceil(Distance(a.position,b.position)/mesh.profile.cellSize)));
        if(samples>60000)return false;
        for(int i=1;i<=samples;++i) {
            if((i&15)==1&&exhausted())return false;
            const float f=float(i)/samples;Location at;
            const Point point{a.position.x+(b.position.x-a.position.x)*f,a.position.y+(b.position.y-a.position.y)*f,a.position.z+(b.position.z-a.position.z)*f};
            if(!Constrain(mesh,previous.position,point,at,height,nullptr,&previous,request.excludedFlags)||!clearSegment(a.position,at.position))return false;
            const float length=Distance(previous.position,at.position);
            edge.length+=length;edge.cost+=length*request.areaCosts[previous.area];edge.corridor.push_back(at.polygon);
            if(edge.points.size()>1&&edge.points[edge.points.size()-2].area==previous.area&&previous.area==at.area)edge.points.back()=at;
            else edge.points.push_back(at);
            previous=at;
        }
        return Distance(previous.position,b.position)<.003f&&previous.surface==b.surface;
    };
    auto& cost=scratch.cost;auto& length=scratch.length;auto& previous=scratch.previous;auto& closed=scratch.closed;auto& incoming=scratch.incoming;
    cost.assign(nodes.size(),1.e30f);length.assign(nodes.size(),0);previous.assign(nodes.size(),-1);closed.assign(nodes.size(),0);incoming.resize(nodes.size());cost[0]=0;
    const float minimumCost=*std::min_element(std::begin(request.areaCosts),std::end(request.areaCosts));
    for(size_t iteration=0;iteration<nodes.size();++iteration) {
        if(exhausted())break;
        size_t from=nodes.size();float best=1.e30f;
        for(size_t i=0;i<nodes.size();++i)if(!closed[i]){const float estimate=cost[i]+Distance(nodes[i].position,nodes[1].position)*minimumCost;if(estimate<best){best=estimate;from=i;}}
        if(from==nodes.size()||from==1)break;closed[from]=1;
        for(size_t to=1;to<nodes.size();++to) {
            if(exhausted())break;
            if(closed[to]||to==from||cost[from]+Distance(nodes[from].position,nodes[to].position)*minimumCost>=cost[to]||!clearSegment(nodes[from].position,nodes[to].position))continue;
            if(!segment(nodes[from],nodes[to])||length[from]+edge.length>request.maxLength||cost[from]+edge.cost>=cost[to])continue;
            cost[to]=cost[from]+edge.cost;length[to]=length[from]+edge.length;previous[to]=int(from);incoming[to]=edge;
        }
    }
    Route result;result.status=exhausted()?Status::Limit:Status::NoPath;if(previous[1]<0)return result;
    std::vector<int> chain;for(int i=1;i!=0;i=previous[i])chain.push_back(i);std::reverse(chain.begin(),chain.end());
    for(int i:chain)for(const auto& at:incoming[i].points)if(result.points.empty()||Distance(result.points.back().position,at.position)>.00001f)result.points.push_back(at);
    for(int i:chain)result.corridor.insert(result.corridor.end(),incoming[i].corridor.begin(),incoming[i].corridor.end());
    result.corridor.insert(result.corridor.end(),direct.corridor.begin(),direct.corridor.end());
    result.sampledTail=0;
    for(size_t i=tail;i<direct.points.size();++i)if(Distance(result.points.back().position,direct.points[i].position)>.00001f)result.points.push_back(direct.points[i]);
    for(size_t i=1;i<result.points.size();++i){const auto& a=result.points[i-1];const float d=Distance(a.position,result.points[i].position);result.length+=d;result.cost+=d*request.areaCosts[a.area];}
    if(result.length>request.maxLength){result.points.clear();result.status=Status::TooLong;return result;}
    result.plannedCost=result.cost;result.goalStatus=direct.goalStatus;result.status=Status::Complete;return result;
}
}

bool Constrain(const Mesh& m,Point from,Point desired,Location& result,float height,const char** reason,const Location* address,unsigned short excludedFlags) {
    auto reject=[&](const char* text){if(reason)*reason=text;return false;};
    if(reason)*reason="none";
    if(!Finite(from)||!Finite(desired))return reject("non_finite");
    if(!m.data||!m.tiles)return reject("empty_mesh");auto* query=Query(m);if(!query)return reject("no_query");auto& q=*query;
    height=height>0?height:m.profile.height;const auto mask=ClearanceMask(m.profile,height);if(!mask)return false;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(m,excludedFlags));dtPolyRef ref=0;Point near;
    Point actual;bool ingress=false;
    if(!Start(m,q,from,filter,ref,near,actual,ingress,height,address))return reject("no_start");
    if(ingress) {
        const auto entry=FromNav(near);const float dx=entry.x-actual.x,dy=entry.y-actual.y;
        const float length=std::hypot(dx,dy),along=((desired.x-actual.x)*dx+(desired.y-actual.y)*dy)/(length*length);
        if(along<1.f) {
            const float lateral=std::hypot(desired.x-actual.x-dx*along,desired.y-actual.y-dy*along);
            if(along<-.001f/length||lateral>.001f)return reject("ingress_direction");
            auto at=Address(m,ToNav(desired),ref,height,from.z);
            if(!at.surface)return reject("missing_original_support");
            if(std::abs(at.position.z-from.z)>m.profile.climb+.001f)return reject("height_jump");
            result=at;return true;
        }
    }
    auto goal=ToNav(desired);float end[3]={goal.x,goal.y,goal.z};
    // Clip the actual step against convex polygons in double precision. Both
    // Detour local walkers use strict float edge tests; at a funnel corner
    // they can pick an unrelated wall or stop before a valid shared portal.
    // Traverse only linked portals intersected by this segment, in order.
    // The 1 mm margin is solely the existing numerical endpoint allowance.
    constexpr double epsilon=.001;
    const double x=near.x,z=near.z,dx=goal.x-x,dz=goal.z-z;
    auto bound=[](double value,double delta,double minimum,double& lo,double& hi) {
        if(std::abs(delta)<1.e-15)return value>=minimum;
        const double t=(minimum-value)/delta;
        if(delta>0)lo=std::max(lo,t);else hi=std::min(hi,t);
        return lo<=hi+1.e-12;
    };
    auto interval=[&](const dtMeshTile* tile,const dtPoly* poly,double& lo,double& hi) {
        double winding=0;
        for(int i=0;i<poly->vertCount;++i) {
            const float* a=tile->verts+poly->verts[i]*3;const float* b=tile->verts+poly->verts[(i+1)%poly->vertCount]*3;
            winding+=double(a[0])*b[2]-double(b[0])*a[2];
        }
        const double sign=winding>=0?1:-1;
        for(int i=0;i<poly->vertCount;++i) {
            const float* a=tile->verts+poly->verts[i]*3;const float* b=tile->verts+poly->verts[(i+1)%poly->vertCount]*3;
            const double ex=double(b[0])-a[0],ez=double(b[2])-a[2],length=std::hypot(ex,ez);
            if(length<1.e-12)continue;
            if(!bound(sign*(ex*(z-a[2])-ez*(x-a[0])),sign*(ex*dz-ez*dx),-epsilon*length,lo,hi))return false;
        }
        return true;
    };
    struct Reached {dtPolyRef ref;double arrival;};
    std::vector<Reached> reached{{ref,0}};dtPolyRef visited[512];int count=0;
    for(size_t at=0;at<reached.size();++at) {
        if(reached.size()>512)return reject("surface_move_limit");
        const auto node=reached[at];const dtMeshTile* tile=nullptr;const dtPoly* poly=nullptr;
        if(dtStatusFailed(m.data->getTileAndPolyByRef(node.ref,&tile,&poly)))return reject("invalid_polygon");
        double low=node.arrival,high=1;
        if(!interval(tile,poly,low,high))continue;
        if(high>=1.-1.e-12)visited[count++]=node.ref;
        for(auto linkIndex=poly->firstLink;linkIndex!=DT_NULL_LINK;linkIndex=tile->links[linkIndex].next) {
            const auto& link=tile->links[linkIndex];if(!link.ref)continue;
            const dtMeshTile* otherTile=nullptr;const dtPoly* other=nullptr;
            if(dtStatusFailed(m.data->getTileAndPolyByRef(link.ref,&otherTile,&other))||!filter.passFilter(link.ref,otherTile,other))continue;
            const auto* va=tile->verts+poly->verts[link.edge]*3;const auto* vb=tile->verts+poly->verts[(link.edge+1)%poly->vertCount]*3;
            double ax=va[0],az=va[2],bx=vb[0],bz=vb[2];
            if(link.side!=0xff) {
                // bmin/bmax quantize an entire tile edge to 255 intervals.
                // Recover the exact shared slab from the linked polygon edges;
                // a centimetre-sized quantization loss must not close a portal.
                const int axis=(link.side==0||link.side==4)?2:0,across=axis==2?0:2;
                double otherLow=1.e30,otherHigh=-1.e30;
                for(int i=0;i<other->vertCount;++i) {
                    const auto* a=otherTile->verts+other->verts[i]*3;const auto* b=otherTile->verts+other->verts[(i+1)%other->vertCount]*3;
                    if(std::abs(double(a[across])-va[across])>epsilon||std::abs(double(b[across])-va[across])>epsilon)continue;
                    otherLow=std::min({otherLow,double(a[axis]),double(b[axis])});otherHigh=std::max({otherHigh,double(a[axis]),double(b[axis])});
                }
                const double first=std::max(std::min(double(va[axis]),double(vb[axis])),otherLow),last=std::min(std::max(double(va[axis]),double(vb[axis])),otherHigh);
                if(last<first-epsilon||std::abs(double(vb[axis])-va[axis])<1.e-12)continue;
                double f=(first-va[axis])/(double(vb[axis])-va[axis]),g=(last-va[axis])/(double(vb[axis])-va[axis]);
                ax=va[0]+(double(vb[0])-va[0])*f;az=va[2]+(double(vb[2])-va[2])*f;
                bx=va[0]+(double(vb[0])-va[0])*g;bz=va[2]+(double(vb[2])-va[2])*g;
            }
            const double ex=bx-ax,ez=bz-az,length=std::hypot(ex,ez);if(length<1.e-12)continue;
            double enter=low,exit=high;
            const double side=ex*(z-az)-ez*(x-ax),sideDelta=ex*dz-ez*dx;
            const double along=ex*(x-ax)+ez*(z-az),alongDelta=ex*dx+ez*dz;
            if(!bound(side,sideDelta,-epsilon*length,enter,exit)||!bound(-side,-sideDelta,-epsilon*length,enter,exit)||
               !bound(along,alongDelta,-epsilon*length,enter,exit)||!bound(-along,-alongDelta,-length*length-epsilon*length,enter,exit)||
               !interval(otherTile,other,enter,exit))continue;
            auto found=std::find_if(reached.begin(),reached.end(),[&](const Reached& p){return p.ref==link.ref;});
            if(found==reached.end())reached.push_back({link.ref,enter});
            else if(enter<found->arrival-1.e-12){found->arrival=enter;if(size_t(found-reached.begin())<at)reached.push_back({link.ref,enter});}
        }
    }
    if(!count)return reject("blocked_edge");
    // A portal can have a few float ulps of separation (tile-local origins),
    // or the target can lie exactly on a diagonal shared edge. In that case
    // Detour's strict inside test finds no containing polygon and reports an
    // unrelated wall. Project only onto polygons actually reached in this
    // local traversal, with at most 1 mm of numerical correction.
    float best=1.e30f,bestXY=1.e30f;Location selected;const char* failure="blocked_edge";
    const float limit=Flies(m.profile)?1.e30f:m.profile.climb+SteepestRise(m.profile)*std::hypot(desired.x-from.x,desired.y-from.y)+.001f;
    for(int i=0;i<count;++i) {
        float point[3]{};if(dtStatusFailed(q.closestPointOnPoly(visited[i],end,point,nullptr)))continue;
        const float error=std::hypot(point[0]-end[0],point[2]-end[2]);
        if(error>.001f)continue;
        const auto candidate=Address(m,{point[0],point[1],point[2]},visited[i],height,from.z);
        if(!candidate.surface){failure="missing_original_support";continue;}
        if(std::abs(candidate.position.z-from.z)>limit){failure="height_jump";continue;}
        const float score=std::abs(candidate.position.z-from.z);
        const bool upper=selected.surface&&candidate.position.z>selected.position.z+.001f&&candidate.position.z-selected.position.z<height;
        const bool below=selected.surface&&selected.position.z>candidate.position.z+.001f&&selected.position.z-candidate.position.z<height;
        if(!below&&(upper||error<bestXY-.00001f||(std::abs(error-bestXY)<=.00001f&&(score<best-.001f||(std::abs(score-best)<=.001f&&candidate.surface<selected.surface))))){best=score;bestXY=error;selected=candidate;}
    }
    if(!selected.surface)return reject(failure);
    result=selected;return true;
}
bool Follow(const Mesh& mesh,Point from,Point desired,PathView& path,Location& result,float height,const char** reason,const Location* address,unsigned short excludedFlags) {
    auto progress=[&](Point point,float& along) {
        float best=1.e30f,total=0;along=0;
        path.Reset();Point a,b;if(!path.Next(a))return false;
        while(path.Next(b)) {
            const float dx=b.x-a.x,dy=b.y-a.y,len=std::hypot(dx,dy);
            const float f=len>0?std::clamp(((point.x-a.x)*dx+(point.y-a.y)*dy)/(len*len),0.f,1.f):0;
            const float distance=std::hypot(point.x-a.x-dx*f,point.y-a.y-dy*f);
            if(distance<best){best=distance;along=total+len*f;}
            total+=len;a=b;
        }
        return best<=.002f;
    };
    float begin=0,end=0;
    if(!progress(from,begin)||!progress(desired,end)||end+.002f<begin) {
        if(reason)*reason="off_corridor";return false;
    }
    Location at;if(address)at=*address;Point current=from;float total=0;
    path.Reset();Point a,b;path.Next(a);
    while(path.Next(b)) {
        total+=std::hypot(b.x-a.x,b.y-a.y);a=b;
        if(total<=begin+.0001f||total>=end-.0001f)continue;
        Location next;if(!Constrain(mesh,current,b,next,height,reason,at.polygon?&at:nullptr,excludedFlags))return false;
        current=next.position;at=next;
    }
    return Constrain(mesh,current,desired,result,height,reason,at.polygon?&at:nullptr,excludedFlags);
}
bool Follow(const Mesh& mesh,Point from,Point desired,const std::vector<Point>& points,Location& result,float height,const char** reason,const Location* address,unsigned short excludedFlags) {
    struct View final:PathView {
        const std::vector<Point>& points;size_t index=0;
        View(const std::vector<Point>& p):points(p){}
        void Reset() override {index=0;}
        bool Next(Point& p) override {if(index==points.size())return false;p=points[index++];return true;}
    } view(points);
    return Follow(mesh,from,desired,view,result,height,reason,address,excludedFlags);
}
bool RandomReachable(const Mesh &mesh, Point source, Point center, float radius, float height,
                     float (*random)(), Point &result, unsigned short excludedFlags,
                     const Location *address, RandomShape shape, std::uint32_t traceUnitId)
{
#ifdef TRACY_ENABLE
    ZoneScopedN("Navigation.RandomReachable");
#endif
    if(!mesh.query||!mesh.data||!Finite(source)||!Finite(center)||!std::isfinite(radius)||radius<0||!random)return false;
    const auto mask=ClearanceMask(mesh.profile,height);if(!mask)return false;
    dtQueryFilter filter;filter.setIncludeFlags(mask);filter.setExcludeFlags(ClassFlags(mesh,excludedFlags));
    auto accept=[&](dtPolyRef ref,Point point) {
        const auto at=Address(mesh,point,ref,height,source.z);if(!at.surface)return false;
        const auto p=at.position;const float dx=std::abs(p.x-center.x),dy=std::abs(p.y-center.y);
        const float limit=radius==0?.001f:radius;
        if(shape==RandomShape::Square?(dx>limit||dy>limit):(std::hypot(dx,dy)>limit))return false;
        // Reachable graph polygons alone do not prove a complete route: the
        // same query also enforces source support and bounded Detour results.
        Request request;request.source=source;request.start=address;request.goal=p;request.height=height;request.excludedFlags=excludedFlags;
        if (Find(mesh, request, traceUnitId).status != Status::Complete)
            return false;
        result=p;return true;
    };
    if(radius==0) {
        dtPolyRef ref=0;Point point;
        return Nearest(mesh,*mesh.query,center,.001f,4.f,filter,ref,point,0,height)&&accept(ref,point);
    }
    // Seed the requested region from a proven source route. Sampling a circle
    // around the source with radius distance+radius almost never hits a small
    // guard/retreat region when its center is far from the unit.
    Request approach;approach.source=source;approach.start=address;approach.goal=center;
    approach.goal.z=source.z;approach.height=height;approach.excludedFlags=excludedFlags;
    approach.goalPolicy=GoalPolicy::ClosestReachable;
    const auto route = Find(mesh, approach, traceUnitId);
    if(route.status!=Status::Complete||route.points.empty())return false;
    const auto seed=route.points.back();
    const float search=radius*(shape==RandomShape::Square?1.41421356237f:1.f);
    if(std::hypot(seed.position.x-center.x,seed.position.y-center.y)>search+.001f)return false;
    const auto nav=ToNav({center.x,center.y,seed.position.z});
    const float start[]={nav.x,nav.y,nav.z};
    std::vector<dtPolyRef> refs(4096);int count=0;
    const auto status=mesh.query->findPolysAroundCircle(seed.polygon,start,search,&filter,refs.data(),nullptr,nullptr,&count,int(refs.size()));
    if(dtStatusFailed(status)||Limited(status))return false;
    struct Sample {dtPolyRef ref;Point a,b,c;double end;};
    std::vector<Sample> samples;double total=0;
    for(int i=0;i<count;++i) {
        const dtMeshTile* tile=nullptr;const dtPoly* poly=nullptr;
        if(dtStatusFailed(mesh.data->getTileAndPolyByRef(refs[i],&tile,&poly))||poly->getType()!=DT_POLYTYPE_GROUND)continue;
        std::vector<Point> polygon;for(unsigned j=0;j<poly->vertCount;++j){const auto* v=tile->verts+poly->verts[j]*3;polygon.push_back({v[0],v[1],v[2]});}
        auto clip=[&](bool xaxis,float edge,bool greater) {
            std::vector<Point> out;if(polygon.empty())return;
            auto previous=polygon.back();float pv=(xaxis?previous.x:previous.z)-edge;
            for(auto current:polygon) {
                const float cv=(xaxis?current.x:current.z)-edge;
                if((pv>=0)!=(cv>=0)){const float f=pv/(pv-cv);out.push_back({previous.x+(current.x-previous.x)*f,previous.y+(current.y-previous.y)*f,previous.z+(current.z-previous.z)*f});}
                if(greater?cv>=0:cv<=0)out.push_back(current);
                previous=current;pv=cv;
            }
            polygon=std::move(out);
        };
        clip(true,nav.x-radius,true);clip(true,nav.x+radius,false);
        clip(false,nav.z-radius,true);clip(false,nav.z+radius,false);
        for(size_t j=2;j<polygon.size();++j) {
            const auto a=polygon[0],b=polygon[j-1],c=polygon[j];
            const double area=std::abs((double(b.x)-a.x)*(double(c.z)-a.z)-(double(b.z)-a.z)*(double(c.x)-a.x));
            if(area<=1.e-12)continue;
            total+=area;samples.push_back({refs[i],a,b,c,total});
        }
    }
    if(samples.empty())return false;
    auto fraction=[&](){return std::clamp(random(),0.f,1.f);};
    for(int attempt=0;attempt<8;++attempt) {
        // Sample the polygon clipped to the requested box, not the whole
        // Detour polygon (which can be much larger than a small guard area).
        const double chosen=fraction()*total;
        auto selected=std::lower_bound(samples.begin(),samples.end(),chosen,[](const Sample& s,double value){return s.end<value;});
        if(selected==samples.end())selected=std::prev(samples.end());
        const float u=std::sqrt(fraction()),v=fraction();const auto& t=*selected;
        const Point p{(1-u)*t.a.x+u*((1-v)*t.b.x+v*t.c.x),(1-u)*t.a.y+u*((1-v)*t.b.y+v*t.c.y),(1-u)*t.a.z+u*((1-v)*t.b.z+v*t.c.z)};
        if(accept(t.ref,p))return true;
    }
    return false;
}

#include "LiveQuery.inl"

}
