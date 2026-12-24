#include "Geometry.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Navigation {
int Geometry::SurfaceCell(float coordinate, float origin, int tile) const {
    const float local = std::clamp((coordinate - origin) / tileWidth - tile, 0.f, 1.f);
    return std::min(int(local * surfaceDivisions), surfaceDivisions - 1);
}

void Geometry::IndexSurfaceCells() {
    surfaceCells.clear();
    for (const auto& [tile, candidates] : surfaceTriangles) {
        if (candidates.size() < 64) continue;
        SurfaceCells cells;
        std::size_t references = 0;
        for (const auto index : candidates) {
            const auto& t = ground[index];
            // Largest quarter-cell tolerance in the supported ground profiles.
            // Pad in the same XY space as Address, then convert Y to nav Z.
            constexpr float margin = .3f * .25f;
            const auto x0 = SurfaceCell(std::min({t.a.x,t.b.x,t.c.x}) - margin, minimum.x, tile.first);
            const auto x1 = SurfaceCell(std::max({t.a.x,t.b.x,t.c.x}) + margin, minimum.x, tile.first);
            const auto z0 = SurfaceCell(-(std::max({t.a.y,t.b.y,t.c.y}) + margin), minimum.z, tile.second);
            const auto z1 = SurfaceCell(-(std::min({t.a.y,t.b.y,t.c.y}) - margin), minimum.z, tile.second);
            references += (x1 - x0 + 1) * (z1 - z0 + 1);
            // Very large overlapping faces benefit little from subdivision.
            if (references > 4 * candidates.size()) break;
            for (int z = z0; z <= z1; ++z)
                for (int x = x0; x <= x1; ++x)
                    cells[z * surfaceDivisions + x].push_back(index);
        }
        if (references <= 4 * candidates.size()) surfaceCells.emplace(tile, std::move(cells));
    }
}

const std::vector<std::uint32_t>* Geometry::SurfaceCandidates(Point navPoint) const {
    const int x = int(std::floor((navPoint.x - minimum.x) / tileWidth));
    const int z = int(std::floor((navPoint.z - minimum.z) / tileWidth));
    const auto fine = surfaceCells.find({x,z});
    if (fine != surfaceCells.end())
        return &fine->second[SurfaceCell(navPoint.z, minimum.z, z) * surfaceDivisions +
                             SurfaceCell(navPoint.x, minimum.x, x)];
    const auto coarse = surfaceTriangles.find({x,z});
    return coarse == surfaceTriangles.end() ? nullptr : &coarse->second;
}

void Geometry::Bounds() {
    if(ground.empty()) throw std::runtime_error("Nav64: MPR contains no ground triangles");
    minimum=maximum=ToNav(ground.front().a);
    auto add=[&](Point p) {
        if(!Finite(p)) throw std::runtime_error("Nav64: non-finite source geometry");
        p=ToNav(p);
        minimum.x=std::min(minimum.x,p.x); minimum.y=std::min(minimum.y,p.y); minimum.z=std::min(minimum.z,p.z);
        maximum.x=std::max(maximum.x,p.x); maximum.y=std::max(maximum.y,p.y); maximum.z=std::max(maximum.z,p.z);
    };
    for(size_t i=0;i<ground.size();++i) {
        const auto& t=ground[i];
        if(!Finite(t.a)||!Finite(t.b)||!Finite(t.c)) {
            auto source=groundSources.upper_bound(i);
            std::string name="unknown sector";size_t first=0;
            if(source!=groundSources.begin()){--source;name=source->second;first=source->first;}
            throw std::runtime_error("Nav64: non-finite surface geometry source="+name+" triangle="+std::to_string(i-first));
        }
        add(t.a);add(t.b);add(t.c);
        if(!Finite(t.waterDepth)||t.waterDepth.x<0||t.waterDepth.y<0||t.waterDepth.z<0)
            throw std::runtime_error("Nav64: invalid MPR water depth");
        add({t.a.x,t.a.y,t.a.z+t.waterDepth.x});
        add({t.b.x,t.b.y,t.b.z+t.waterDepth.y});
        add({t.c.x,t.c.y,t.c.z+t.waterDepth.z});
    }
    for(const auto& box:flightBoxes) {
        if(!Finite(box.minimum)||!Finite(box.maximum))throw std::runtime_error("Nav64: non-finite flight bounds");
        maximum.y=std::max(maximum.y,box.maximum.z+.6f);
    }
    for(const auto& s:solids) {
        if(!s.error.empty())throw std::runtime_error(s.error);
        for(auto p:s.corners)add(p);
    }
}
std::vector<float> Footprint(const Solid& solid,float& low,float& high) {
    std::vector<Point> p;
    low=1.e30f;high=-1.e30f;
    for(auto v:solid.corners) {v=ToNav(v);p.push_back(v);low=std::min(low,v.y);high=std::max(high,v.y);}
    std::sort(p.begin(),p.end(),[](Point a,Point b){return a.x<b.x || (a.x==b.x && a.z<b.z);});
    p.erase(std::unique(p.begin(),p.end(),[](Point a,Point b){return a.x==b.x && a.z==b.z;}),p.end());
    auto cross=[](Point a,Point b,Point c){return (b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x);};
    std::vector<Point> hull;
    for(auto v:p) {while(hull.size()>1 && cross(hull[hull.size()-2],hull.back(),v)<=0)hull.pop_back();hull.push_back(v);}
    const auto lower=hull.size();
    for(int i=int(p.size())-2;i>=0;--i) {while(hull.size()>lower && cross(hull[hull.size()-2],hull.back(),p[i])<=0)hull.pop_back();hull.push_back(p[i]);}
    if(!hull.empty())hull.pop_back();
    std::vector<float> result;
    for(auto v:hull) {result.push_back(v.x);result.push_back(0);result.push_back(v.z);}
    return result;
}
bool DeckLid(const std::string& resourceName,Point minimum,Point maximum,std::array<Point,4>& corners) {
    if(resourceName!="stbr3")return false;
    // Shares of the deck: the ring takes 41-63% of its length, the lid stays off the broken edges.
    const float width=maximum.x-minimum.x,length=maximum.y-minimum.y;
    const float x0=minimum.x+.24f*width,x1=minimum.x+.78f*width,y0=minimum.y+.4f*length,y1=minimum.y+.64f*length;
    corners={{{x0,y0,maximum.z},{x1,y0,maximum.z},{x1,y1,maximum.z},{x0,y1,maximum.z}}};
    return true;
}
std::vector<Triangle> FacingSeams(const std::vector<Triangle>& ground) {
    struct Edge { Point a,b; size_t triangle=0; unsigned count=0; };
    using Vertex=std::array<float,3>;
    using EdgeKey=std::pair<Vertex,Vertex>;
    std::map<std::uint64_t,std::map<EdgeKey,Edge>> boundaries;
    const float slopeCos=std::cos(40.f*3.14159265f/180.f),gapLimit=.1f,climb=.35f;
    for(size_t i=0;i<ground.size();++i) {
        const auto& t=ground[i];if(t.terrain||!t.area||t.surface<=1)continue;
        const auto a=t.a,b=t.b,c=t.c;
        const float nx=(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y),
            ny=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z),
            nz=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        if(nz<=1.e-8f||nz/std::sqrt(nx*nx+ny*ny+nz*nz)<=slopeCos)continue;
        auto& group=boundaries[t.surface];
        for(auto edge:std::array<std::pair<Point,Point>,3>{{{a,b},{b,c},{c,a}}}) {
            Vertex va{edge.first.x,edge.first.y,edge.first.z},vb{edge.second.x,edge.second.y,edge.second.z};
            const EdgeKey key=va<vb?EdgeKey{va,vb}:EdgeKey{vb,va};
            auto inserted=group.emplace(key,Edge{edge.first,edge.second,i,0});++inserted.first->second.count;
        }
    }
    std::vector<Triangle> seams;
    auto plane=[](const Triangle& t,Point p) {
        const float ax=t.b.x-t.a.x,ay=t.b.y-t.a.y,bx=t.c.x-t.a.x,by=t.c.y-t.a.y,det=ax*by-ay*bx;
        const float u=((p.x-t.a.x)*by-(p.y-t.a.y)*bx)/det,v=(ax*(p.y-t.a.y)-ay*(p.x-t.a.x))/det;
        p.z=t.a.z+u*(t.b.z-t.a.z)+v*(t.c.z-t.a.z);return p;
    };
    constexpr float edgeBin=4.f;
    std::vector<Edge> edges;std::map<std::pair<int,int>,std::vector<size_t>> edgeBins;
    auto lowBin=[&](const Edge& e){return std::make_pair(int(std::floor((std::min(e.a.x,e.b.x)-gapLimit)/edgeBin)),int(std::floor((std::min(e.a.y,e.b.y)-gapLimit)/edgeBin)));};
    for(const auto& group:boundaries)for(const auto& entry:group.second)if(entry.second.count==1) {
        const auto& e=entry.second;const auto low=lowBin(e);const size_t index=edges.size();edges.push_back(e);
        const int x1=int(std::floor((std::max(e.a.x,e.b.x)+gapLimit)/edgeBin)),y1=int(std::floor((std::max(e.a.y,e.b.y)+gapLimit)/edgeBin));
        for(int y=low.second;y<=y1;++y)for(int x=low.first;x<=x1;++x)edgeBins[{x,y}].push_back(index);
    }
    for(const auto& bin:edgeBins) {
        const auto& candidates=bin.second;
        for(size_t i=0;i<candidates.size();++i)for(size_t j=i+1;j<candidates.size();++j) {
            const auto a=edges[candidates[i]],b=edges[candidates[j]];
            // Two states of one drawbridge never exist together.
            const int first=ground[a.triangle].object,second=ground[b.triangle].object;
            if(IsBridgeObject(first)&&IsBridgeObject(second)&&BridgeOwner(first)==BridgeOwner(second))continue;
            const auto alow=lowBin(a),blow=lowBin(b);
            if(bin.first!=std::make_pair(std::max(alow.first,blow.first),std::max(alow.second,blow.second)))continue;
            const float length=std::hypot(a.b.x-a.a.x,a.b.y-a.a.y),other=std::hypot(b.b.x-b.a.x,b.b.y-b.a.y);
            if(length<.001f||other<.001f)continue;
            const float dx=(a.b.x-a.a.x)/length,dy=(a.b.y-a.a.y)/length,
                vx=b.b.x-b.a.x,vy=b.b.y-b.a.y,dot=dx*vx+dy*vy;
            if(dot>-.98f*other)continue;
            const float d0=dx*(b.a.y-a.a.y)-dy*(b.a.x-a.a.x),d1=dx*(b.b.y-a.a.y)-dy*(b.b.x-a.a.x);
            if(d0>=-.0001f||d1>=-.0001f||d0< -gapLimit||d1< -gapLimit)continue;
            const float t0=dx*(b.a.x-a.a.x)+dy*(b.a.y-a.a.y),t1=t0+dot,
                lo=std::max(0.f,t1),hi=std::min(length,t0);
            if(hi-lo<.001f)continue;
            Point ap{a.a.x+dx*lo,a.a.y+dy*lo,0},aq{a.a.x+dx*hi,a.a.y+dy*hi,0},
                bp{b.a.x+vx*((lo-t0)/dot),b.a.y+vy*((lo-t0)/dot),0},
                bq{b.a.x+vx*((hi-t0)/dot),b.a.y+vy*((hi-t0)/dot),0},
                mp{(ap.x+bp.x)*.5f,(ap.y+bp.y)*.5f,0},mq{(aq.x+bq.x)*.5f,(aq.y+bq.y)*.5f,0};
            const auto& ta=ground[a.triangle];const auto& tb=ground[b.triangle];
            if(std::abs(plane(ta,mp).z-plane(tb,mp).z)>climb||std::abs(plane(ta,mq).z-plane(tb,mq).z)>climb)continue;
            auto add=[&](const Triangle& source,Point p,Point q,Point v) {
                Triangle t=source;t.a=plane(source,p);t.b=plane(source,q);t.c=plane(source,v);
                if((t.b.x-t.a.x)*(t.c.y-t.a.y)-(t.b.y-t.a.y)*(t.c.x-t.a.x)<0)std::swap(t.b,t.c);
                seams.push_back(t);
            };
            add(ta,ap,mp,mq);add(ta,ap,mq,aq);add(tb,mp,bp,bq);add(tb,mp,bq,mq);
        }
    }
    return seams;
}
}
