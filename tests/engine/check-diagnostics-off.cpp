#define NOMINMAX
#include "../../Game/Core/RuntimeFrame.h"
#include "../../Game/Diagnostics/CorePerf.h"
#include "../../Game/OwnedRender/E1PerfDiagnostics.h"
#include <d3d.h>
#define D3DCOLORVALUE_DEFINED
#include "../../Game/OwnedRender/E2FrameTiming.h"
#include "../../Navigation/PathWorkBudget.h"
#include "../../Navigation/Query.h"
#include "model_preview_clock.h"
#include "../../external/recastnavigation/Detour/Include/DetourAlloc.h"
#include "../../external/recastnavigation/Detour/Include/DetourNavMeshBuilder.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>

// This console check never opens the game or writes a gameplay journal.
namespace GameJournal {
void Event(const char*, const char*, const char*, ...) noexcept {}
std::string Quote(const char* value) noexcept { return value ? value : ""; }
}
static unsigned checks = 0;
static void Require(bool ok, const char* name) {
    ++checks;
    if (!ok) throw std::runtime_error(name);
}
static std::unique_ptr<Navigation::Mesh> Corridor(bool disconnectedGoal = false)
{
    auto geometry = std::make_shared<Navigation::Geometry>();
    Navigation::Triangle a, b;
    a.a = {0,0,0}; a.b = {256,0,0}; a.c = {256,4,0}; a.terrain = true;
    b.a = {0,0,0}; b.b = {256,4,0}; b.c = {0,4,0}; b.terrain = true;
    geometry->ground = { a, b };
    if (disconnectedGoal)
    {
        a.a = { 270, 0, 0 };
        a.b = { 278, 0, 0 };
        a.c = { 278, 4, 0 };
        b.a = { 270, 0, 0 };
        b.b = { 278, 4, 0 };
        b.c = { 270, 4, 0 };
        geometry->ground.push_back(a);
        geometry->ground.push_back(b);
    }
    geometry->Bounds();
    Navigation::Profile profile; profile.cellSize = .2f; profile.tileCells = 32;
    Navigation::IndexSources(*geometry, profile.cellSize * profile.tileCells);
    auto mesh = Navigation::Build(*geometry, profile, "diagnostics-independent-corridor");
    Require(bool(mesh), "synthetic corridor builds");
    mesh->sources = geometry;
    if (disconnectedGoal)
        Navigation::IndexSurfaces(*mesh);
    Require(mesh && mesh->tiles > 16, "long synthetic corridor has enough tiles for sliced work");
    return mesh;
}
static Navigation::Request Request(Navigation::SlicedSearch& search) {
    Navigation::Request request;
    request.source = {1,2,0}; request.goal = {255,2,0};
    request.height = 1.6f; request.maxLength = 1000; request.goalRadius = .25f;
    request.goalPolicy = Navigation::GoalPolicy::Exact; request.sliced = &search;
    return request;
}

static bool SamePoint(Navigation::Point a, Navigation::Point b)
{
    return Navigation::Distance(a, b) <= 1.e-6f;
}

static std::vector<dtPolyRef> FullComponent(const Navigation::Mesh &mesh, dtPolyRef from)
{
    std::vector<dtPolyRef> refs;
    for (const auto &entry : mesh.components)
        if (Navigation::Connected(mesh, from, entry.first))
            refs.push_back(entry.first);
    return refs;
}

static void CheckComponentIndex(const Navigation::Mesh &mesh)
{
    const dtNavMesh &data = *mesh.data;
    std::size_t polygons = 0, indexed = 0;
    for (int i = 0; i < data.getMaxTiles(); ++i)
    {
        const auto *tile = data.getTile(i);
        if (!tile || !tile->header)
            continue;
        const auto base = data.getPolyRefBase(tile);
        for (int j = 0; j < tile->header->polyCount; ++j)
        {
            Require(mesh.components.count(base | static_cast<dtPolyRef>(j)) == 1,
                    "direct index covers live polygon");
            ++polygons;
        }
    }
    for (const auto &entry : mesh.componentPolygons)
    {
        Require(mesh.components.at(entry.first) == entry.first &&
                    entry.second == FullComponent(mesh, entry.first),
                "reverse index preserves full-scan order");
        indexed += entry.second.size();
    }
    Require(polygons == mesh.components.size() && polygons == indexed,
            "each current ref is indexed exactly once");
}

struct ScanChoice
{
    dtPolyRef ref = 0;
    Navigation::Point point; // Detour coordinates, like SlicedSearch::closestReachablePoint.
};

// The old Scan on these flat fixtures. Ground support is at world Z=0;
// Flying uses the closest point on each Detour polygon as its support.
static ScanChoice FullScan(const Navigation::Mesh &mesh, const Navigation::Request &request,
                           const std::vector<dtPolyRef> &refs)
{
    dtQueryFilter filter;
    filter.setIncludeFlags(Navigation::ClearanceMask(mesh.profile, request.height));
    filter.setExcludeFlags(request.excludedFlags
                               ? request.excludedFlags
                               : Navigation::ExcludeClass(mesh.profile.materialClass));
    const auto target = Navigation::ToNav(request.goal);
    const float input[] = { target.x, target.y, target.z };
    float bestXY = 1.e30f, bestZ = 1.e30f;
    ScanChoice best;
    for (auto ref : refs)
    {
        float nearestPoint[3]{};
        if (!mesh.query->isValidPolyRef(ref, &filter) ||
            dtStatusFailed(mesh.query->closestPointOnPoly(ref, input, nearestPoint, nullptr)))
            continue;
        const float dx = nearestPoint[0] - target.x, dy = nearestPoint[2] - target.z;
        const float xy = dx * dx + dy * dy;
        const float y = Navigation::Flies(mesh.profile) ? nearestPoint[1] : 0.f;
        const float dz = std::abs(y - target.y);
        if (xy > bestXY + 1.e-6f)
            continue;
        if (!best.ref || xy < bestXY - 1.e-6f ||
            (std::abs(xy - bestXY) <= 1.e-6f &&
             (dz < bestZ - 1.e-3f || (std::abs(dz - bestZ) <= 1.e-3f && ref < best.ref))))
        {
            best = { ref, { nearestPoint[0], y, nearestPoint[2] } };
            bestXY = xy;
            bestZ = dz;
        }
    }
    return best;
}

static Navigation::Route CheckScan(Navigation::Mesh &mesh, Navigation::Request request,
                                   const ScanChoice &expected, bool mustResume = false)
{
    auto run = [&]() {
        Navigation::SlicedSearch search;
        double budget = 0;
        auto sliced = request;
        sliced.sliced = &search;
        sliced.frameBudgetMs = &budget;
        sliced.ensureProgress = true;
        auto route = Navigation::Find(mesh, sliced);
        Require(expected.ref && search.closestReachablePolygon == expected.ref &&
                    SamePoint(search.closestReachablePoint, expected.point),
                "Scan matches full traversal before closed-node correction");
        Require(route.goalStatus == Navigation::Status::NoPath,
                "Scan records the disconnected goal");
        Require(!mustResume || route.status == Navigation::Status::Updating, "first batch yields");
        for (unsigned i = 0; route.status == Navigation::Status::Updating && i < 128; ++i)
        {
            route = Navigation::Find(mesh, sliced);
            Require(search.closestReachablePolygon == expected.ref &&
                        SamePoint(search.closestReachablePoint, expected.point),
                    "resumed batches keep the Scan selection");
        }
        Require(route.status != Navigation::Status::Updating, "sliced search terminates");
        return route;
    };
    auto route = run();
    decltype(mesh.componentPolygons) saved;
    saved.swap(mesh.componentPolygons);
    const auto fallback = run();
    saved.swap(mesh.componentPolygons);
    Require(route.status == fallback.status && route.goalStatus == fallback.goalStatus &&
                route.corridor == fallback.corridor &&
                route.points.size() == fallback.points.size(),
            "indexed and fallback routes agree");
    for (std::size_t i = 0; i < route.points.size(); ++i)
        Require(route.points[i].polygon == fallback.points[i].polygon &&
                    SamePoint(route.points[i].position, fallback.points[i].position),
                "fallback route coordinates agree");
    return route;
}

enum class TieCase
{
    Equal,
    XYChain,
    ZChain,
    Height
};

// One tile of flat quads. Candidate links lead to the source, so weak
// connectivity admits them into Scan, but the path cannot go back to them.
static std::unique_ptr<Navigation::Mesh> DirectedIsland(TieCase tie)
{
    auto mesh = std::make_unique<Navigation::Mesh>();
    mesh->profile.movement = Navigation::Movement::Flying;
    auto sources = std::make_shared<Navigation::Geometry>();
    sources->tileWidth = 6.f;
    mesh->sources = sources;
    constexpr int count = 5, nvp = 4;
    unsigned short verts[count * nvp * 3]{};
    unsigned short polys[count * nvp * 2]{};
    unsigned short flags[count]{ 15, 15, 15, 15, 15 };
    unsigned char areas[count]{ 1, 1, 1, 1, 1 };
    for (int i = 0; i < count; ++i)
    {
        constexpr unsigned short xChain[] = { 13, 9, 0 };
        constexpr unsigned short zChain[] = { 16, 8, 0 };
        const int offset = i >= 1 && i <= 3 ? i - 1 : 0;
        unsigned short x = 10000, y = 20000;
        if (i == 0)
            x = 40000; // source at world X=3
        if (i == 4)
        {
            x = 9900;
            y = 0;
        } // disconnected goal contains world X=0
        if (i >= 1 && i <= 3)
        {
            if (tie == TieCase::XYChain)
                x += xChain[offset];
            if (tie == TieCase::ZChain)
                y += zChain[offset];
            if (tie == TieCase::Height && i == 1)
                y += 100;
        }
        for (int j = 0; j < nvp; ++j)
        {
            const int vertex = i * nvp + j;
            verts[vertex * 3] = static_cast<unsigned short>(x + (j >= 2 ? 200 : 0));
            verts[vertex * 3 + 1] = y;
            verts[vertex * 3 + 2] = j == 1 || j == 2 ? 10100 : 9900;
            polys[i * nvp * 2 + j] = static_cast<unsigned short>(vertex);
            polys[i * nvp * 2 + nvp + j] = 0xffff;
        }
        if (i >= 1 && i <= 3)
            polys[i * nvp * 2 + nvp] = 0;
    }
    dtNavMeshCreateParams params{};
    params.verts = verts;
    params.vertCount = count * nvp;
    params.polys = polys;
    params.polyFlags = flags;
    params.polyAreas = areas;
    params.polyCount = count;
    params.nvp = nvp;
    params.bmin[0] = params.bmin[2] = -1.f;
    params.bmax[0] = 5.f;
    params.bmax[1] = 3.f;
    params.bmax[2] = 1.f;
    params.cs = params.ch = .0001f;
    params.walkableHeight = mesh->profile.height;
    unsigned char *data = nullptr;
    int size = 0;
    Require(dtCreateNavMeshData(&params, &data, &size), "directed fixture tile data");
    mesh->data.reset(dtAllocNavMesh());
    // Keep ownership until Detour accepts the tile.
    const auto freeData = [](unsigned char *bytes) { dtFree(bytes); };
    std::unique_ptr<unsigned char, decltype(freeData)> buffer(data, freeData);
    Require(mesh->data && dtStatusSucceed(mesh->data->init(data, size, DT_TILE_FREE_DATA)),
            "directed fixture navmesh");
    buffer.release();
    mesh->query.reset(dtAllocNavMeshQuery());
    Require(mesh->query && dtStatusSucceed(mesh->query->init(mesh->data.get(), 128)),
            "directed fixture query");
    mesh->tiles = 1;
    Navigation::IndexSurfaces(*mesh);
    return mesh;
}

static void CheckDirectedIslands()
{
    for (auto tie : { TieCase::Equal, TieCase::XYChain, TieCase::ZChain, TieCase::Height })
    {
        auto mesh = DirectedIsland(tie);
        CheckComponentIndex(*mesh);
        Navigation::Request request;
        request.source = { 3.01f, 0, 2 };
        request.goal = { 0, 0, 0 };
        request.height = 1.6f;
        request.goalPolicy = Navigation::GoalPolicy::ClosestReachable;
        Navigation::Location source, goal;
        Require(Navigation::StartLocation(*mesh, request.source, source, request.height) &&
                    Navigation::StartLocation(*mesh, request.goal, goal, request.height),
                "directed fixture endpoints");
        Require(!Navigation::Connected(*mesh, source.polygon, goal.polygon),
                "goal island is disconnected");
        const auto refs = FullComponent(*mesh, source.polygon);
        Require(refs.size() == 4, "incoming links belong to the weak component");
        const auto expected = FullScan(*mesh, request, refs);
        auto sorted = refs;
        std::sort(sorted.begin(), sorted.end());
        if (tie == TieCase::XYChain || tie == TieCase::ZChain)
        {
            const auto ascending = FullScan(*mesh, request, sorted);
            std::reverse(sorted.begin(), sorted.end());
            const auto descending = FullScan(*mesh, request, sorted);
            Require(ascending.ref && descending.ref && ascending.ref != descending.ref,
                    "near-tie fixture depends on traversal order");
        }
        else
        {
            const auto winner = source.polygon + (tie == TieCase::Equal ? 1 : 2);
            Require(expected.ref == winner, "height then smaller ref breaks XY ties");
        }
        const auto route = CheckScan(*mesh, request, expected);
        Require(route.status == Navigation::Status::Complete && route.corridor.size() == 1 &&
                    route.corridor.back() == source.polygon,
                "closed-node correction keeps the source on the one-way graph");

        if (tie == TieCase::Equal)
        {
            request.excludedFlags = 0x10;
            Require(dtStatusSucceed(mesh->data->setPolyFlags(expected.ref, 0x1f)),
                    "exclude winning polygon dynamically");
            const auto filtered = FullScan(*mesh, request, refs);
            Require(filtered.ref == expected.ref + 1, "next ref wins after filtering");
            CheckScan(*mesh, request, filtered);

            std::swap(request.source, request.goal);
            const auto singleton = FullComponent(*mesh, goal.polygon);
            Require(singleton.size() == 1, "isolated start has one polygon");
            CheckScan(*mesh, request, FullScan(*mesh, request, singleton));
        }
    }
}

static void CheckCorridorTiles(Navigation::Mesh &mesh, Navigation::Request request)
{
    Navigation::Location left, middle, right;
    Require(Navigation::StartLocation(mesh, request.source, left, request.height) &&
                Navigation::StartLocation(mesh, { 129, 2, 0 }, middle, request.height) &&
                Navigation::StartLocation(mesh, { 250, 2, 0 }, right, request.height),
            "corridor endpoints and bridge");
    const dtMeshTile *tile = nullptr;
    const dtPoly *poly = nullptr;
    Require(dtStatusSucceed(mesh.data->getTileAndPolyByRef(middle.polygon, &tile, &poly)),
            "bridge tile address");
    const int x = tile->header->x, z = tile->header->y;
    auto check = [&](bool joined) {
        CheckComponentIndex(mesh);
        Require(Navigation::Connected(mesh, left.polygon, right.polygon) == joined,
                "bridge connectivity");
        const auto expected = FullScan(mesh, request, FullComponent(mesh, left.polygon));
        const auto route = CheckScan(mesh, request, expected, true);
        Require(route.status == Navigation::Status::Complete &&
                    route.goalStatus == Navigation::Status::NoPath && !route.corridor.empty() &&
                    route.corridor.back() == expected.ref,
                "corridor reaches adjusted goal");
    };
    check(true);
    Navigation::Mesh empty;
    Navigation::ReplaceTile(mesh, empty, x, z);
    Require(!mesh.data->isValidPolyRef(middle.polygon) && !mesh.components.count(middle.polygon),
            "removed bridge ref retired");
    check(false);
    auto restored = Navigation::RebuildTile(*mesh.sources, mesh.profile, x, z);
    Navigation::ReplaceTile(mesh, *restored, x, z);
    Require(Navigation::StartLocation(mesh, { 129, 2, 0 }, middle, request.height),
            "bridge restored");
    check(true);
    auto replacement = Navigation::RebuildTile(*mesh.sources, mesh.profile, x, z);
    Navigation::ReplaceTile(mesh, *replacement, x, z);
    Require(!mesh.data->isValidPolyRef(middle.polygon) && !mesh.components.count(middle.polygon),
            "replaced bridge ref retired");
    Require(Navigation::StartLocation(mesh, { 129, 2, 0 }, middle, request.height),
            "replacement bridge is usable");
    check(true);
    // Several replacements share one index, as in NavigationWorld::PublishSources.
    Navigation::Mesh removed;
    Navigation::ReplaceTile(mesh, removed, x, z, false);
    auto batched = Navigation::RebuildTile(*mesh.sources, mesh.profile, x, z);
    Navigation::ReplaceTile(mesh, *batched, x, z, false);
    Navigation::IndexConnectivity(mesh);
    Require(Navigation::StartLocation(mesh, { 129, 2, 0 }, middle, request.height),
            "batched bridge is usable");
    check(true);
}
int main() try {
    const bool diagnostics = RuntimeDiagnostics::Enabled();
    CorePerf::Initialize();
    Require((CorePerf::Main() != nullptr) == diagnostics, "profiling obeys launch policy");
    auto mesh = Corridor();
    if (!diagnostics) {
        // Reproduce the installed defect using its real, disabled CorePerf clock.
        Navigation::SlicedSearch search; auto request = Request(search);
        Navigation::PathProgress progress;
        double exhausted = 0;
        request.frameBudgetMs = &exhausted;
        for (int i = 0; i < 8; ++i) {
            CorePerf::Frame frame;
            request.ensureProgress = progress.FirstBatch(CorePerf::Get().frameNumber);
            Require(Navigation::Find(*mesh, request).status == Navigation::Status::Updating,
                "legacy profiling clock reproduces stalled sliced path");
        }
        Require(CorePerf::Get().frameNumber == 0, "disabled profiling clock does not advance");
    }
    Navigation::SlicedSearch search; auto request = Request(search);
    Navigation::PathWorkBudget budget;
    Navigation::PathProgress progress, otherUnit;
    Navigation::Route route;
    unsigned iterations = 0;
    for (; iterations < 128; ++iterations) {
        RuntimeFrame::Begin();
        CorePerf::Frame profileFrame;
        const auto frame = RuntimeFrame::Current();
        Require(frame > 0, "runtime progresses without diagnostics");
        request.frameBudgetMs = budget.ForFrame(frame);
        Require(*request.frameBudgetMs == 2., "new runtime iteration replenishes path allowance");
        *request.frameBudgetMs = 0; // earlier NPCs have consumed the entire allowance
        Require(*budget.ForFrame(frame) == 0, "same iteration cannot replenish budget twice");
        request.ensureProgress = progress.FirstBatch(frame);
        Require(request.ensureProgress && !progress.FirstBatch(frame), "one guaranteed batch per unit/frame");
        Require(otherUnit.FirstBatch(frame), "later units also receive their bounded batch");
        route = Navigation::Find(*mesh, request);
        if (route.status == Navigation::Status::Complete) break;
        Require(route.status == Navigation::Status::Updating, "sliced search remains resumable");
    }
    Require(iterations > 0 && iterations < 128 && route.status == Navigation::Status::Complete,
        "actual Detour path completes across multiple diagnostic-independent frames");
    Require(route.points.size() >= 2 && route.length > 250, "complete route reaches distant destination");

    auto disconnected = Corridor(true);
    auto fallback = Request(search);
    fallback.goal = { 274, 2, 0 };
    fallback.goalPolicy = Navigation::GoalPolicy::ClosestReachable;
    CheckCorridorTiles(*disconnected, fallback);
    CheckDirectedIslands();

    // Actual preview anchor code: hiding a model for several presents must
    // re-anchor its presentation instead of mistaking it for a same-frame draw.
    RuntimeFrame::Sequence presents;
    owned::ModelPreviewView view;
    owned::RetainedVisualSample sample;
    sample.resource.signed_id = 1; sample.resource.serial = 1;
    sample.selection.neutral = true;
    Require(owned::prepare_model_preview_phase(view, sample, 1, presents.Current(), 10, 0, 1), "first preview");
    presents.Advance();
    Require(owned::prepare_model_preview_phase(view, sample, 1, presents.Current(), 11, 0, 1) && view.anchor_time == 10,
        "consecutive present retains anchor");
    presents.Advance(); presents.Advance(); presents.Advance();
    Require(owned::prepare_model_preview_phase(view, sample, 1, presents.Current(), 20, 0, 1) && view.anchor_time == 20,
        "hidden preview re-anchors after missing presents");

    OwnedRender::E1PerfCounter counter{"off-check"};
    { OwnedRender::E1PerfScope optional(counter); }
    Require(counter.calls == (diagnostics ? 1u : 0u), "optional host timing stays optional");
    OwnedRender::E2FrameTiming gpuTiming;
    const auto attached = gpuTiming.Attach(nullptr, nullptr);
    Require(attached == (diagnostics ? E_INVALIDARG : S_FALSE), "disabled GPU measurements need no device");
    gpuTiming.Begin(); gpuTiming.End(true);
    Require(gpuTiming.Read().completed == (diagnostics ? 1u : 0u), "optional GPU recorder stays inactive when disabled");
    Require(diagnostics || (CorePerf::Get().liveFrameCount == 0 && CorePerf::Get().scopes[CorePerf::IdleFrame].calls == 0),
        "fix does not turn profiling back on");
    std::printf("PASS diagnostics=%u checks=%u path_iterations=%u path_points=%zu length=%.3f preview_resume=ok\n",
        unsigned(diagnostics), checks, iterations + 1, route.points.size(), route.length);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL checks=%u: %s\n", checks, error.what());
    return 1;
}
