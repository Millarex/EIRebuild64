#pragma once
#include "../Math/Plot.h"
#include "../../Navigation/Query.h"
#include "../../Navigation/PathWorkBudget.h"
#include "../../Navigation/SearchTurn.h"
#include "../../Navigation/Places.h"
#include "../../Navigation/Pinning.h"
#include "../../Navigation/Steering.h"
#include "../../Navigation/QueryFailure.h"
#include "../../Navigation/BodyTable.h"
#include "../../Navigation/Profiles.h"
#include "../../Navigation/SceneTransform.h"
#include <filesystem>
#include <future>
#include <deque>
#include "../../Navigation/Authoring.h"

class CMapObject;
class CWorldServer;
class CUnit;
class CAIMap;
class CAIRoute;
class CAIFullRoute;
struct SAIPath;
class NavigationBake;
class CMEBasicObject;
class NavigationWorld {
    std::array<std::unique_ptr<Navigation::Mesh>,Navigation::AgentCount> meshes;
    Navigation::BodyTable bodyTable;
    std::map<Navigation::BodyKey,Navigation::BodySize> bodySizes;
    std::unique_ptr<NavigationBake> baker; // Allocated only in the offline tool.
    std::string mapName,mobName,error;
    std::uint64_t generation=0;
    // Changes whenever a live mesh may have changed. No save data.
    std::uint64_t observerRevision=0;
    unsigned failures=0,stepFailures=0;
    std::uint64_t nextStepLog=0;
    // Independent, transient observers: one noisy NPC cannot hide another.
    enum class AirEvent { Query, RandomGoal, Step };
    struct AirJournal { std::uint64_t next=0; unsigned suppressed=0; };
    std::map<int,std::array<AirJournal,3>> airJournal;
    // One terminal ground-order result per live unit. No saved state or jobs.
    struct GroundGoal {
        Navigation::Point requested,source;Navigation::Location endpoint;
        std::uint64_t generation=0;int profile=0;
        float height=0,radius=0,maxLength=0;
        unsigned short excludedFlags=0;
        Navigation::Status status=Navigation::Status::Invalid,reason=Navigation::Status::Complete;
    };
    std::map<int,GroundGoal> groundGoals;
    struct PathSearch {
        Navigation::SlicedSearch search;
        Navigation::Request request;
        Navigation::Location start,goalSupport;
        const Navigation::Mesh* mesh=nullptr;
        std::uint64_t revision=0,generation=0;
        Navigation::PathProgress progress;
    };
    std::map<int,PathSearch> pathSearches;
    Navigation::PathWorkBudget pathBudget;
    using FailedQuery = Navigation::QueryFailure;
    std::map<int,std::vector<FailedQuery>> failedQueries;
    struct RejectedMove {
        Navigation::Point source,goal;
        std::uint64_t revision=0,after=0;
        int profile=0,aiClass=0;
        float height=0,radius=0;
    };
    std::map<int,RejectedMove> rejectedMoves;
    std::map<int,std::uint64_t> explainedUntil;
    // Место у цели, занятое бойцом: угол и расстояние от цели, поэтому место ходит вместе с ней. В сохранение не идёт.
    struct Booking {
        int target=-1;
        float angle=0,distance=0,radius=0;
        bool taken=false,front=false; // taken: место есть; front: место для удара, иначе отдых вторым рядом
        Navigation::Point bad;        // сюда недавно не удалось подойти
        unsigned badUntil=0;
    };
    std::map<int,Booking> places;
    std::map<int,Navigation::Pincer> pincers; // по номеру бегущей цели: кто её обгоняет
    // Ходьба бойца: сколько шагов идёт и сколько раз искал обход, не продвинувшись.
    struct Walker { unsigned last=0,age=0,detours=0;Navigation::Point mark;Navigation::Headway headway; };
    std::map<int,Walker> walkers;
    std::vector<Navigation::PlaceBody> BodiesNear(CUnit* unit,CUnit* target,Navigation::Point center,float radius);
    std::vector<Navigation::TakenPlace> TakenNear(CUnit* unit,CUnit* target,Navigation::Point center,float radius);
    bool PlacePoint(const Booking& place,Navigation::Point& at);
    bool StrikersLimit(CUnit* unit,CUnit* target);
    void Evict(CUnit* unit,Navigation::Point at);
    bool Detour(CUnit* unit,SAIPath& path,const std::vector<Navigation::Obstacle>& standing,int blocker,Navigation::Point from);
    bool ObserveAir(CUnit* unit,AirEvent event,unsigned& suppressed);
    bool loaded=false;
    bool iceVariant=false;
    Navigation::Authoring authoring;
    std::map<int,std::vector<Navigation::Solid>> liveObjects;
    std::map<int,std::vector<Navigation::Solid>> appliedObjects;
    std::map<int,std::vector<Navigation::Solid>> liveFlightObjects,appliedFlightObjects;

    std::set<int> bakedStatic,dirtyObjects;
    // Levers with a walkable part, by the number of baked states. A state that
    // is not on the map is listed in absentStatic under its BridgeObject ID.
    std::map<int,int> bridges;
    std::set<int> removedBridges;
    void SyncBridge(int id);
    void LeaveRemovedBridges();
    unsigned updateProfile=0;
    std::shared_ptr<Navigation::Geometry> sources;
    std::shared_ptr<const Navigation::Geometry> originalSources;
    CWorldServer* owner=nullptr;
    std::map<int,Navigation::SceneTransform> sourceTransforms,liveTransforms,appliedTransforms;
    std::set<int> detachedObjects;
    std::map<std::tuple<int,int,int>,std::unique_ptr<Navigation::Mesh>> preparedTiles;
    std::set<int> absentStatic;
    std::set<std::tuple<int,int,int>> sourceDirty;
    std::future<std::unique_ptr<Navigation::Mesh>> sourceJob;
    std::tuple<int,int,int> sourceTask;
    bool sourceChanged=false;
    struct Retry {unsigned failures=0;std::uint64_t after=0;};
    std::map<std::tuple<int,int,int>,Retry> sourceRetries;
    std::set<int> flyingUnits;
    std::filesystem::path meshDirectory;
    bool flightDeferred=false;
    Navigation::Point flightLow,flightHigh;
    void FlushFlight();
    void QueueTile(int type,int x,int z);
    void QueueSourceTile(int x,int z);
    void QueueFlightBox(const Navigation::Solid&);
    void LoadFlying();
    std::map<int,int> liveDoors;
    const std::vector<Navigation::Obstacle>* queryObstacles=nullptr;
    const Navigation::Route* queryReuse=nullptr;
    void UpdateSources(bool initial);
    bool Load(const std::filesystem::path& directory, bool synchronize=true);

    void QueueBox(const Navigation::Solid& box);
    bool Dynamic(int id) const { return !bakedStatic.count(id); }
    void SyncObjects(bool initial=false);
    bool Pending(int profile) const;
    bool Pending(int profile,Navigation::Point from,Navigation::Point to) const;
    void PublishSources();
    void SourceMob(const char* name,CAIMap& map);
    std::filesystem::path VariantDirectory(const std::filesystem::path& root) const;
    void CheckVariant() const;
    const Navigation::BodySize& Body(CUnit* unit);
    int TerrainClass(CUnit* unit); // Which terrain permissions of the baked mesh apply.
    int Type(CUnit* unit,int aiClass);
    float Height(CUnit* unit,int aiClass=3);
    Navigation::Mesh* ForUnit(CUnit* unit,int aiClass=3);
public:
    Navigation::SearchTurn searchTurns;
    // Идёт расчёт сетки проходимости, а не игра.
    bool Baking() const { return baker != nullptr; }
    NavigationWorld();
    ~NavigationWorld();
    NavigationWorld& operator=(NavigationWorld&&) = default;
    bool IsIceVariant() const { return iceVariant; }
    std::unique_ptr<NavigationWorld> PrepareVariant(bool ice);
    void CommitVariant(std::unique_ptr<NavigationWorld> candidate, CWorldServer& world);
    Navigation::Geometry* Terrain(); // Null in game sessions.
    void Scene(const char* mpr,const char* mob,CWorldServer& world);
    void SourceObject(const CMEBasicObject& object,CAIMap& map);
    // Service/MOB seam: z is terrain-relative, yaw is radians. Presence controls
    // AI/Nav participation (falling scenery remains a world/render object).
    void TransformObject(int id,Navigation::Point position,float yaw,bool present);
    void TransformObject(int id,Navigation::Point position,const std::array<float,4>& rotation,bool present);
    bool ObjectPresent(int id) const { return !detachedObjects.count(id); }
    void ForgetObject(int id) { detachedObjects.erase(id); }
    void Object(CMapObject* object,bool remove,CAIMap& map);
    // directory is always the Nav64 root; ice selects the frozen zone6 set below it.
    std::uint64_t Bake(const std::filesystem::path& directory,Navigation::Bytes& table,CWorldServer& world,bool ice=false);
    bool Load();
    void Advance();
    std::uint64_t Generation() const { return generation; }
    void RejectMovement(CUnit* unit,Navigation::Point source,Navigation::Point goal);
    void ForgetUnit(int id) {
        pathSearches.erase(id);places.erase(id);pincers.erase(id);walkers.erase(id);flyingUnits.erase(id);airJournal.erase(id);groundGoals.erase(id);failedQueries.erase(id);rejectedMoves.erase(id); }
    bool Goal(CUnit* unit,Navigation::Point reference,Navigation::Location& result);
    float Radius(CUnit* unit) { return (std::max)(.05f,Body(unit).radius); }
    bool RandomGoal(CUnit* unit,Navigation::Point center,float radius,Navigation::Point& goal,Navigation::RandomShape shape=Navigation::RandomShape::Circle);
    bool Place(CUnit* unit,CAIMap& map);
    bool Spawn(CUnit* unit,CAIMap& map); // Exact factory placement, no nearby-floor search.
    const std::string& Error() const { return error; }
    // Read-only: does not lazy-load the flying profile or touch unit queues.
    const Navigation::Mesh* ObserverMesh(int profile) const noexcept {
        return loaded && profile>=0 && profile<Navigation::AgentCount ? meshes[profile].get() : nullptr;
    }
    std::uint64_t ObserverRevision() const noexcept { return observerRevision; }
    bool ObserverUpdating(int profile) const { return Pending(profile); }
    Navigation::Point Position(CUnit* unit,CAIMap& map) const;
    Navigation::StraightResult TraceStraight(CUnit*,const Navigation::StraightRequest&,bool retreat=false);
    Navigation::Route Find(CUnit* unit,Navigation::Point from,Navigation::Point goal,float maxLength,float goalRadius,const float* costs=nullptr,int aiClass=3,Navigation::GoalPolicy goalPolicy=Navigation::GoalPolicy::Exact,const Navigation::Location* goalSupport=nullptr);
    // Passage width and unit-to-unit separation have different footprints.
    float CollisionRadius(CUnit* unit);
    // Тело обходят по-разному: мелкая мирная живность не мешает никому, сквозь своих ходят, чужие твёрдые.
    bool Harmless(CUnit* unit,CUnit* other);
    bool Passes(CUnit* unit,CUnit* other);
    // Стоит ли боец внутри своего, который тоже стоит.
    bool StandsInside(CUnit* unit);
    enum class PlaceKind { None, Front, Rest };
    // Место у цели: сначала для удара, иначе отдых вторым рядом. preview ничего не занимает.
    PlaceKind TakePlace(CUnit* unit,CUnit* target,float reach,Navigation::Location& at,bool preview=false);
    // Боец бьёт с того места, где стоит. Отказ: место занято или обещано тому, кто крупнее.
    bool ClaimPlace(CUnit* unit,CUnit* target,float reach);
    void LeavePlace(int id) { places.erase(id); }
    // Враг обгоняет бегущего бойца отряда: слева 1, справа -1, не обгоняет 0. StopOvertaking: там не пройти.
    int Overtakes(CUnit* unit,CUnit* target,const Navigation::Runner& runner,float touch);
    void StopOvertaking(CUnit* unit,CUnit* target);
    void RejectPlace(CUnit* unit); // к месту не подойти, какое-то время брать другие
    // Есть ли просвет между стоящими чужими в сторону цели.
    bool WayOut(CUnit* unit,Navigation::Point goal);
    // Ближайшая свободная точка около занятой.
    bool FreeNear(CUnit* unit,Navigation::Point center,float outer,Navigation::Location& result);
    bool Reachable(CUnit* unit,CUnit* target,float maxLength,float reach);
    // Free walkable places to use an object from, best first. The object stays on the map.
    std::vector<Navigation::Location> UsePositions(CUnit* unit,CMapObject* object,float inner,float reach);
    // Walkable and on the unit's connected surface. Ignores the path budget, so it answers at once.
    bool Accessible(CUnit* unit,Navigation::Point point,float horizontal,Navigation::Location& result);
    bool AccessibleAhead(CUnit* unit,Navigation::Point place,Navigation::Point goal,Navigation::Location& result);
    // Journal only: names what closed the way. Never changes a decision.
    void ExplainRefusal(CUnit* unit,Navigation::Point from,Navigation::Point goal,float reach,const char* reason,bool step=false,
                        const std::vector<Navigation::Obstacle>* bodies=nullptr);
    // Where the unit is and who sent it, the common tail of refusal lines.
    std::string Whereabouts(CUnit* unit);
    int MovableNear(Navigation::Point at,float radius,float height) const; // a door, a chest, a barrel
    bool CanPlace(CUnit* unit,Navigation::Point point,int aiClass=3);
    bool Support(CUnit* unit,Navigation::Point point,Navigation::Location& result);
    bool RunSupport(CUnit* unit,CAIMap& map,Navigation::Location& result);
    std::vector<CPlot3D> PathMarkers(CUnit*,CAIFullRoute&,float limit);
    bool Step(CUnit* unit,Navigation::Point from,Navigation::Point desired,Navigation::Location& result,const CAIRoute* route=nullptr,bool quiet=false);
    bool Restore(CUnit* unit,CAIMap& map);
    struct Movement {
        Navigation::Location support;
        Navigation::Point desired,direction;
        float speed=0;
        bool rotating=false,finished=false,waiting=false,replanned=false;
        double detourMs=0;
        int blocker=-1;
        unsigned avoidanceAttempts=0;
    };
    // Shared by L1ExecMove and the offline release walker. Time is in game ticks.
    bool Move(CUnit*,SAIPath&,float time,unsigned& wait,Movement&);
    bool GuardTurn(CUnit*,SAIPath&,float time,bool& pending);

};
