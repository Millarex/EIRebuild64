#pragma once
#include "Types.h"
#include <array>
#include <map>
#include <set>

namespace Navigation {
struct Triangle {
    Point a,b,c;
    std::uint8_t area = 1;
    // MPR water layer, per vertex, above the original ground. Objects use zero.
    Point waterDepth;
    std::uint8_t levitateArea = 1;
    std::array<std::uint8_t,8> classAreas = {1,1,1,1,1,1,1,1};
    bool terrain = false;
    int object = 0;
    std::uint64_t surface = 1;
};
inline Triangle Surface(Triangle t,const Profile& p) {
    if(t.terrain) {
        t.area=t.classAreas[p.materialClass];
        // Radius profiles are shared by different AI classes. Retain every
        // ground class's floor; eroded polygon flags own class admission.
        if(!Levitates(p)&&!t.area)
            for(unsigned c=1;c<8;++c)if(t.classAreas[c]){t.area=t.classAreas[c];break;}
    }
    if(t.terrain&&Levitates(p)) {t.a.z+=t.waterDepth.x;t.b.z+=t.waterDepth.y;t.c.z+=t.waterDepth.z;t.area=t.levitateArea;}
    return t;
}
struct Solid { std::array<Point,8> corners; std::string error; };
struct Door { int object=0,openState=1; Point minimum,maximum; };
struct OffMesh { Point from,to; float radius=0; std::uint64_t fromSurface=1,toSurface=1; unsigned flags=0; };
// Bottom canopy envelope. Samples cover 0.3 m XY columns; 0xffff is empty.
// Heights use the same outward 5 cm quantization as the offline rasterizer.
struct CeilingGrid {
    int object=0,x=0,y=0;
    unsigned width=0,height=0;
    float base=0;
    std::vector<std::uint16_t> heights;
};
// Visual upper bounds, including non-walkable crowns and ignored collision parts.
struct FlightBox { int object=0; Point minimum,maximum; };
struct Geometry {
    std::vector<FlightBox> flightBoxes;
    std::vector<Triangle> ground;
    std::vector<CeilingGrid> ceilings;
    std::vector<Door> doors;
    std::vector<OffMesh> connections;
    std::map<std::size_t,std::string> groundSources; // First triangle of each source sector, diagnostics only.
    std::vector<Solid> solids;
    std::vector<Solid> flightSolids; // Current visual bounds; dynamic catalogue, not NSRC.
    Point minimum, maximum;
    float tileWidth=0;
    // Offline spatial catalogues shared by all profiles; no runtime binning.
    // NSRC indices are bounded uint32 values, also kept compact in memory.
    std::map<std::pair<int,int>,std::vector<std::uint32_t>> tileTriangles,surfaceTriangles,tileCeilings;
    std::map<int,std::set<std::pair<int,int>>> objectTiles;
    void Bounds();
    void IndexSurfaceCells();
    const std::vector<std::uint32_t>* SurfaceCandidates(Point navPoint) const;

private:
    static constexpr int surfaceDivisions = 4;
    using SurfaceCells = std::array<std::vector<std::uint32_t>, surfaceDivisions * surfaceDivisions>;
    std::map<std::pair<int,int>, SurfaceCells> surfaceCells;
    int SurfaceCell(float coordinate, float origin, int tile) const;
};
// A drawbridge is a lever with walkable parts. Every lever state is baked as a
// separate source object, so moving the bridge only changes which one is excluded.
// Object IDs of the world are positive, these are negative.
constexpr int BridgeStates=8;
// Game models are named by kind, "stbr" is a bridge. Gates, hatches and pedestals also carry
// BASE parts: importing those closes the ground below, as with the shell post of gz4g.
inline bool BridgeModel(const std::string& resourceName) { return resourceName.compare(0,4,"stbr")==0; }
constexpr bool BridgeId(int id) { return id>0&&id<(1<<28); }
constexpr int BridgeObject(int id,int state) { return -(id*BridgeStates+state); }
constexpr bool IsBridgeObject(int object) { return object<0; }
constexpr int BridgeOwner(int object) { return -object/BridgeStates; }
constexpr int BridgeState(int object) { return -object%BridgeStates; }
// The deck of stbr3 is broken in the middle: a carved ring 0.45 m deep, deeper than one step, cuts the
// bridge in two. The original game walks over it. The lid lies level with the deck inside its edges.
// minimum and maximum are the box of the BASE part in model space; false if the model needs no lid.
bool DeckLid(const std::string& resourceName,Point minimum,Point maximum,std::array<Point,4>& corners);
// Closes sub-cell gaps between facing walkable BASE edges, also of neighbouring
// objects. Each half keeps its own plane and source: a step stays a step.
std::vector<Triangle> FacingSeams(const std::vector<Triangle>& ground);
// Convex XZ footprint of an actual transformed solid BV, not its world AABB.
std::vector<float> Footprint(const Solid& solid, float& low, float& high);
}
