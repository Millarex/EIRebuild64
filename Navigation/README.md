# Nav64 X64NAVCORE candidate

The offline baker and game use the same Recast/Detour v1.6.0 source.
The offline baker automatically reuses unchanged tiles. Disposable `.navcache`
and `.navimport` companions bind content SHA-256 signatures to the published
files; missing, incompatible or damaged data causes a full bake. Signatures
cover ordered raster inputs with the profile border and derived flight maxima.
Reused tiles enter a fresh Detour mesh in the same order as a full bake.
An unchanged input/resource set also skips scene import and serialization.
Both companions live only in the cache subdirectory of report-root; old
companions in output-root are ignored. The game ignores both companions;
game file formats and traversal rules are
unchanged. Refresh on mapper save, release with --all and model replacement
with --model NAME.

    EIRebuild64NavBake --game-root DIR --mod DIR --map zone1 --mob zone1 --output-root DIR --report-root PRIVATE_DIR
    EIRebuild64NavBake --game-root DIR --mod DIR --all --output-root DIR --report-root PRIVATE_DIR
    EIRebuild64NavBake --game-root DIR --mod DIR --model NAME --output-root DIR --report-root PRIVATE_DIR

Modes are exclusive; --mob requires --map. Output goes to Maps/Nav64 below
output-root. Report-root is mandatory, outside that directory: all CSVs go
there, never into runtime data or the handoff. The optional offline-only
--tile-cells 32|64|96|128 compares bake layouts; normal release and the game
use 96 cells (9.6 m). Other layouts require a matching profile build and are
rejected by the game loader. Exit codes: 0 complete, 2 arguments, 3 setup,
4 map/build/data failure, 5 missing input. --all continues after map errors.
Consume BODIES, QUALITY, HERO_START, REBUILD, PROFILE, SOURCES, MAP_DONE,
MAP_ERROR/MAP_MISSING and BAKE_DONE. Compilation alone is not a passed pilot.

## Geometry and world changes

Static trees/stones/buildings use actual solid FIG triangles; BASE and
authored parts are walkable. Items, traps, stuff, torches and ordinary levers
are dynamic; the BASE parts of a lever are a drawbridge, see below. Literal RemoveUnitFromServer/SetCP script NIDs are dynamic;
variable references can be marked in navsrc. Newly spawned objects not in
the baked catalogue are dynamic. Their real solid parts become oriented
boxes rasterized as non-walkable prisms; they never supply walkable BV tops.

Recast uses 0.1 m cells, 0.05 m vertical cells, climb 0.35 m, slope 40 degrees,
levitation slope 60 degrees, giants 30 degrees. Six profiles retain four clearance tiers each.
MPR material/water class areas only restrict traversal. The 40/60 degree
slope filter applies to ground and levitation, not flying. Since algorithm 32
terrain is compared with the limit along each map axis, as the original aiMap
did, so a diagonal slope passes up to about 50 (68) degrees. Object faces and
the giant profile keep the full slope: SlopePerAxis, Build.cpp. The height
budget of a step follows the same rule, SteepestRise. Since algorithm 31
the Recast ledge filter applies to ground profiles only: it limits the height
range across two cells to one climb, which cut levitation at about 41 degrees
once its cells grew to 0.2 m. All profiles bake the losslessly decoded
imported source geometry, exactly as runtime support and tile rebuilds do. Ready files
are decoded by the runtime loader before baker quality queries.

No TileCache layers or DetourTileCache dependency remain. Regular Recast
compact fields, monotone regions, contours and polygon meshes produce ready
Detour tiles including multiple elevations. Ground/levitation detail samples
are not stored: Detour triangulates the polygon fan, but their floor queries
use original height. Before contouring, compact spans are attributed to original
walkable triangles and regions are split by terrain/BASE identity. Polygons
retain that identity, with only directly connected source neighbours admitted
at voxel boundaries. Height selects the closest original floor after rejecting
lower skins with insufficient requested body clearance beneath an admitted
upper support. The same rule applies across touching polygon references;
query selection uses the requested pose height, not the profile minimum.
Original triangle interpolation supplies Z; intact terrain hides buried BASE.
Catalogue storage is shared by all profiles. Solid geometry never supplies a
floor ID. Raster area merging cannot promote a nearby non-walkable top.
Movement uses Detour's connected surface traversal (512 visited-polygon
bound), accepts at most 1 mm of endpoint roundoff, then checks original Z
against climb + SteepestRise * horizontal distance. A clipped move is rejected.
Layered tiles keep exact contours: simplifying terrain and BASE boundaries
independently can create overlapping polygons and a funnel shortcut outside
the mesh. Before source serialization, facing boundary edges within one
walkable BASE part close gaps up to one 0.1 m cell. Only upward <=40 degree
source faces participate. Edges must face outwards, be nearly antiparallel,
overlap along their lengths and differ by at most 0.35 m at the seam.
Each half of the gap retains its own exact source plane; a step remains a
step. No convex hull, solid top, terrain, other object or steep riser becomes
a walkable floor. Seam triangles retain the owning part/object for removal.
The declared BASE may interpolate its walkable source plane over at most
0.25 cell (2.5 cm); its source catalogue includes that same margin. Terrain
retains its strict 1 mm footprint. Release support, delta-Z, terrain and
client checks keep their original thresholds and also cover the seam planes.
The local client resolves interpolated XY against the same server-owned mesh;
it never replaces the selected floor with the highest expanded bridge BV.
Contour error is selected from the compact region topology before contouring:
0.25 cell on tiles with holes (Euler characteristic), otherwise one cell.
A one-cell error was observed collapsing a hole and misclassifying its outline.
If this produces multiple outlines for a region, the tile selects monotone
partitioning followed by connected monotone row strips and exact contours
(zero simplification error). Bad/collapsed outlines select the same exact
construction. Surface border vertices are retained to preserve provenance. Recast merges interior regions even with zero
merge area; separate row runs cannot form holes and preserve walkable spans. MONOTONE_TILE lists each selected tile
and profile in the baker log. The same selection runs during worker rebuilds.
Any remaining multiple outline or other Recast error rejects the tile.
No library sources are modified.

### Abutments (algorithm 35)

A deck covers the foot of a bank, and the strip left between deck and land can
be steeper than the limit though it rises a step or two: in the foothills at
(94, 117) this left a hole a metre wide at the end of the bridge. Steep terrain
within BankWidth (0.8 m) of a walkable non-terrain surface and two climbs of its
height counts as a low step, climb at most from a walkable anchor, exactly as
low object faces do. A steep bank without a deck, a higher bank and the giant
profile are unchanged. A face of one climb may take one voxel more: outward
rounding closed single cells at plank joints. FindAround also tries the corners
of the unobstructed route, not only points around the bodies.

### Support height at a seam

`Address` accepts a BASE face up to a quarter of a cell outside its footprint, to cover seams between imported faces.
The height is then clamped to the face itself. Extrapolating a nearly vertical sliver by 2.5 cm put one point of the deck
1.4 m too high and the step was rejected as `height_jump`. Query-time only, baked maps are unchanged.

### Drawbridges (algorithm 32)

A lever that is not a door, has BASE parts and a bridge model (stbr*) is a
drawbridge. Other levers with BASE parts (gates, hatches, the pedestal with the
shell in gz4g) stay as before: a low top would close the ground under it. The baker takes its
shape in every lever state and stores the walkable parts of each state as a
separate source object with a negative ID, BridgeObject(NID, state) in
Geometry.h. Ready tiles contain only the state the map starts with; the other
states wait in navgeom. The catalogue lists bridges with the state count and
the baked state. In the game a state that is not current is an absent static
object, so switching a lever or restoring a save rebuilds only the tiles under
the bridge. Solid non-BASE parts of the lever remain ordinary dynamic boxes. A bridge
moved by a script from its map position supports nobody.
Facing seams also join a bridge with its abutments (the gap in gz5g is
4-10 cm), but never two states of the same bridge.
When a state disappears, units that stood on it move to the nearest support
within 12 m, preferring the bank over the river bed. Journal: NAV
bridge_changed, NAV bridge_left. More than eight states: BRIDGE_SKIPPED in the
baker log, the lever stays impassable as before.

Known misplaced map objects are corrected while the MOB is read, for the game
and the baker alike: Game/World/MapCorrections.h.

The game reads ready tiles and one shared navgeom, indexes source triangles
by tile and static object, and queues affected old/new footprints. A single
worker rebuilds only those tile/profile pairs from retained triangles,
excluding removed static NIDs and rasterizing current oriented dynamic boxes.
Snapshot jobs whose tile was dirtied again are discarded. Worker Recast
state, temporary mesh/query and allocations are destroyed on the worker;
the simulation thread only swaps a preallocated tile, refreshes local door
flags and invalidates references by generation. At most one completed tile
is applied per frame. Actual worst-case frame timing needs gameplay evidence.
On zone load, current dynamic obstacles and absent static objects are applied
before placement. Mesh state and process-local references are not saved.
Loaded positions use the same placement resolver: at most 1 m horizontally,
nearest saved world height, with surface identity used only to break floor ties.
Re-resolve polygon references and actual terrain/BASE height; do not compare
the exact game height with the approximate Detour height as a save-load gate.
Unavailable placement stops the derived move and is journaled, without rejecting
the saved world. The existing serialized address fields remain advisory.

Door material 15 changes flags without rebuilding. Door updates visit only
aperture tiles. Replacements restore current door states and clearance flags.
The baker logs actual worker/apply timing at the zone1 start tile; this does
not establish the worst case for every campaign tile or 100 creatures.

## Movement goals

Ground move orders share ClosestReachable for player clicks, MoveToPoint and
UMSentry. An off-mesh endpoint is sought within 4 m in XY and 4 m in original
support height, with the existing clearance/class filter. If the nearest
polygon is disconnected, the exhausted bounded A* selects the closest point
of the reachable component within those same limits. On-mesh unreachable
goals retain the existing closest-reachable rule. Attacks, placement and
internal visibility edges remain Exact. Bake parameters and formats are unchanged.

В `Find` первичный выбор ближайшего полигона для цели из другой компоненты
использует список полигонов компоненты старта. `IndexConnectivity` строит
такие списки после сжатия корней, в порядке обхода прямого индекса. Этот
порядок влияет на выбор при почти равных расстояниях. Индексы пересчитываются
при `IndexSurfaces` (включая отложенную загрузку Flying) и после
`ReplaceTile`. `PublishSources` заменяет сразу несколько участков, поэтому
передаёт `index=false` и пересчитывает связи один раз для каждой изменённой
сетки, до первого запроса и в том числе после ошибки посередине. Если для списков не хватило памяти, `Find` обходит прямой
индекс целиком. В обоих случаях флаги дверей и исключения применяются при
запросе. Односторонняя связь объединяет полигоны в слабую компоненту.
Если выбранный полигон недостижим в требуемом направлении, Detour по-прежнему
уточняет цель по закрытым узлам.

Из корня репозитория `tests/engine/check-diagnostics-off.ps1 -OutputDirectory <каталог>`
проверяет порядок и покрытие списков, выбор до уточнения цели, полный обход,
продолжение sliced-поиска и обновление индексов при изменении тайла.
Скрипт использует объекты Recast и Detour из `out/obj/x64/Release/EI_Rebuild`
после сборки Release x64. Для отдельной подготовленной рабочей копии укажи
`-PreparedRoot <корень с каталогом out>`. Результаты проверки пиши в отдельный каталог.

The game retains one transient terminal result per unit: a failure from the
same source, or an adjusted endpoint after arrival. Reissuing that ground
order performs no Detour search and adds no repeated NAV result entry. A
changed goal, source, profile, clearance, class or path bound, or a scene/door
generation change, permits a fresh query. Pending geometry and body-detour
queries never reuse it. Unit removal and scene replacement retire the entry.

## Authoring

Optional Maps/<mpr>.navsrc is UTF-8 JSON version 1:

    {"version":1,"dynamic":[10000001],"static":[],"walkable":[{"id":123,"part":"base"}],"doors":[{"id":456,"min":[10,20,0],"max":[11,21,3],"open_state":1}]}

Static/dynamic IDs cannot overlap. Part names are lower case. Explicit
static policy overrides literal script classification. Door apertures are
world-space boxes, open_state is the actual lever state. Authored apertures
override automatic MOB isDoor detection. Doors lacking a solid panel in
their authored state need an explicit aperture. Mapper UI integration is
separate from this baker contract.

## Wire format

- <mpr>--<mob>.<profile>.nav64: container 10, current AlgorithmVersion, Recast 0x010600,
  DT_POLYREF64, names/profile, ready shuffled/LZMS tiles and surface schema.
  In the expanded tile stream, each tile blob is followed by a u32 polygon
  support count (must equal polyCount). Each polygon has u32 source-count and
  that many u64 source IDs (low/high u32), primary first, connected neighbours
  afterwards. These records belong to that tile's polygon order and move with
  tile replacement. Algorithm 26 requires rebaking all six profiles, sources
  and body tables together; 24/25 data cannot be reused with this runtime.
  No layer section exists. Loader validates exact profile, bounds and ABI.
- <mpr>--<mob>.navworld: JSON version 5, baked static NIDs, bridges (id, states, state), ground dynamic boxes and flight_dynamic visual boxes.
- <mpr>--<mob>.navgeom: shared NSRC version 8 (four parallel LZMS blocks), inner section 8,
  original bounds and indexed common float32 XYZ vertices, losslessly stored;
  per-triangle indices, float32 water depths, byte material/class metadata,
  static object and surface IDs. Centimetre rounding is not used: it changes
  thin BASE planes and slope classification. Byte columns encode vertices
  and triangle records, then come
  door apertures and reserved off-mesh endpoint/surface/radius/flag records.
  Includes precomputed triangle/surface/object tile indices. One copy serves
  all profiles. No source import or spatial binning occurs during gameplay.
- Foliage (CROWN parts) is not in the ground sources and stops nobody; trunks and
  stones are. Only flight_boxes keep crowns.
- Surface 1 is terrain. BASE IDs encode (unsigned NID << 32) | (part + 2).
  Placement/step/restore and the local client resolve original terrain/BASE
  triangles through polygon provenance. Gameplay acceptance remains separate.
  Off-mesh records remain reserved, not linked.
- bodies.navbody: BODY version 1, algorithm 26, resource-derived models and
  full morph grids, including non-un* models actually used by MOB creatures.
  Runtime never measures bodies. Save field sizes and movement speeds remain.

## Frozen zone6 set

The lake event replaces zone6 navigation with a second set in
Maps/Nav64/variants/zone6/ice. It keeps the zone6/zone6 identity and adds the
19 static objects of zone6_ice.mob. When --all, --map zone6 or an affected
--model bakes zone6 and the mod has zone6_ice.mob, the baker writes this set
last and checks it through the runtime loader. Its cache and reports carry the
suffix -ice. bodies.navbody stays in the Nav64 root and is shared.

## Acceptance

HERO_START must advance by 0.02 m in shared Project/Find/Constrain code; the
baker fails if it does not. QUALITY preserves total gained_water_m2 and
separately reports gained_forbidden_water_m2 under the original depth rule.
CSV reports include losses, water reasons, BASE connections, placements and
private object/vegetation identity. Zone1 release validation walks complete
paths in 5 cm moves and 17 cm ticks across corners, using the runtime surface
traversal. The original 56 profile/map pairs plus journal-derived ruin-wall,
mountain and NPC-height routes check each accepted step/tick against the
climb/slope height budget, unrounded source support, terrain and client floor.
The six previously rejected support samples and both ramp seam samples are
also checked at their exact XY with the 0.35 m placement height budget.
HEIGHT_CONTINUITY reports counts/errors; a discontinuity prints coordinates
and the independently resolved client floor.
A failed step or discontinuity on a complete route rejects the map. Unreachable
goals remain explicitly reported as no_path. Shared loader time is measured
including reconciliation with the imported live objects, without a game tick.
Runtime performance, save/load, queues/doors, class-policy and random-goal
gameplay acceptance, and in-game client floor acceptance remain
separate acceptance items. See the private REPORT for measured release data.

## Shared-radius classes and AI goals (algorithm 25)

Each ground profile retains the union of terrain admitted by classes 1..7.
The profile's material class still selects its representative cost area;
body radii, pose clearances and movement speeds are unchanged. Bits 0..3
are nested pose permissions; bits 4..11 forbid the corresponding AI class.
No race uses class 4, so it carries the water limit of low bodies (algorithm
33): `NavigationWorld::TerrainClass` maps a class-5 unit lower than 0.8 m to
it. The race table puts mud crabs next to lizardmen, and at 0.35 m tall they
were admitted to water 1.6 m deep.
Terrain exclusions are eroded at the full profile radius independently of
physical clearance. Contours split at class-mask boundaries without consuming
additional Recast area IDs or admitting the terrain policy onto a BASE above
it. Worker rebuilds use the same masks; doors retain them on reopen.
Contour construction temporarily colors adjacent regions so Recast treats
same-material class/floor boundaries as area borders; zero simplification
error alone does not protect those borders. Real materials are restored
before polygon serialization. Recast library sources remain unchanged.
Projection uses its requested horizontal distance as the complete admission
bound, without an extra millimetre. Strict support projection and movement
therefore share the same 1 mm numerical boundary limit.
Find, placement/restore, support, physical steps and random goals use the
unit's current AI-class exclusion, independently of its shared radius profile.
Generic queries without an explicit class use the profile's material class;
the baker's existing quality queries therefore enforce that class as well.

Guard/investigation goals use a circle; both fear/retreat branches use their
original square search region. Candidates come from the source's reachable
mesh region, use its live support address and require a complete exact route.
The requested region is seeded by a proven route from the unit, so a small
region far from its current position is not lost to source-circle sampling.
Reachable polygons are clipped to the requested square before area-weighted
sampling; circles additionally reject points outside their radius. Whole
Detour polygons are never sampled when they exceed the requested region.
Attempts remain bounded to eight; a zero-radius goal resolves only the given
point with the existing 1 mm numerical boundary tolerance. An unavailable region produces no move. Scripted patrol coordinates,
look directions and timing are unchanged.

The baker accepts --replay-input PRIVATE_JSON for journal-derived release inputs.
The same input accepts required `random_goal` records (radius, circle/square
shape) and `class_support` records (class, expected admission). They query the
ready mesh through the production goal/projection API, with no game tick.
Records are an array: scene [mpr,mob], kind (step_rejected/query_failed/walk),
unit, source/goal [x,y,z], optional profile/height/max_length. Required walk
records additionally set name, required=true and optionally neighbour=true.
The private report records Place/Find/Step outcomes and source-floor evidence.
Walk records run CAIMap::NewPath/CalcSpeeds/CreatePathSegment, CRouteWalker and
NavigationWorld::Move shared with L1ExecMove, then the client support resolver.
One iteration is one game tick. Neighbour release records exercise waiting and
bounded avoidance; a route that never encounters the neighbour is a failure.
No scripts, animations, renderer or game session are started.

All emitted polygons must be clockwise and convex in Detour XZ. A tile whose
simplified contour yields an inverted face is partitioned into exact compact
row runs before publication. Invalid output is rejected. Step traversal clips
the actual segment against linked convex polygons and exact cross-tile portal
edges; it retains the 1 mm numerical allowance and original height limits.
The server publishes frozen route clocks during queue waiting so the client
does not keep advancing the old route while the server stands still.

A stationary blocking unit triggers a bypass on the first blocked step.
Moving neighbours retain the bounded 27-tick queue. Circumscribed rings include
connected neighbouring footprints, including bodies outside the original route;
a bypass around one body must also be able to route around its whole group.
Only the first blocking cluster inside 24 m enters the local graph. Visibility
edges use a bounded, class/height-filtered mesh raycast and actual material
crossings, without A*. The already sampled far route and query scratch are
reused. Material costs, max length and physical radii remain unchanged. At most
twelve rings (146 vertices) bound the query; the graph uses an admissible
distance/material-cost bound.
An unavailable/limited bypass fails the movement command and returns control
to its owner; queue_detour records the actual query status and endpoints.
What closed the way is named by `Blockage.h`, for the journal only (docs/engine/navigation-journal.md).

A departing zone snapshot stores the camera view without its removed party
carrier or carrier-dependent FPS flag. Full-slot saves retain the strict map
reference. Both use the same nullable reference field and save schema v4.
Release walk records may set neighbour_distance, release_after_wait (0 keeps
the neighbour standing) and require_detour. Their results include detour_max_ms.


## Five profiles and automatic flight (algorithm 27)

Profiles are human, large, giant, levitate and flying. Tiny bodies use
human; levitating bodies share the 0.5 m levitate profile. Profile
ordinals change, so nav64/navgeom/navbody must be released together. The wire
profile now stores Movement (ground=0, levitate=1, flying=2) after materialClass.
The body table uses ground indices 0..2 and levitate index 3. Horizontal cells
are 0.10 m for human, 0.20 m for large/levitate and 0.30 m for giant/flying;
vertical cells remain 0.05 m. Re-bake the body table and every profile together.
The container layout is unchanged. Geometry conversion and solid footprints are
prepared once per map; raster fields cannot be shared across the current
profiles because their material, slope or movement geometry differs.

One process-wide tile pool uses the CPUs allowed by process affinity. Tile
results are installed in fixed order. Campaign baking overlaps map builds while
keeping world import and release validation on the owning thread; admission
reserves 4 GiB per resident map and 32 MiB per pool worker within half of RAM.
Repeated `--map` arguments select multiple explicit scenes in one invocation.

Database locomotion 1 remains ground, 2 remains levitation, and 3 selects flying
with AI class 0. No species names, database assignments or altitude controls are
introduced. Existing database rows are unchanged. Bindings are an owner step.

Flight bakes a continuous upper envelope of terrain/water, every static visual
part (including crowns and ignored collision parts), doors and full dynamic-part bounds (including passable/ignored crowns).
It covers their footprints with the shared 1 m flight radius and a lattice
margin, then propagates height maxima to form approach/departure ramps. Source
slope, climb, material and walkable-roof flags cannot block this profile. A
0.5 m vertical margin accounts for voxel/detail quantization. This is automatic
flight above obstacles, not free movement in caves or manual altitude selection.
The flight mesh alone retains a sampled detail surface; its height supplies
query/step/render support. Ground and levitation keep original triangle support.
Flight routes sample the detail height every 0.25 m; serialized per-node speeds
account for 3D length while the existing XY walker and commands remain in use.
Crowd and melee admission use actual flight height. Ordinary units keep their
previous rules. Runtime loads and updates flying only for actual consumers.
World changes rebuild affected sky tiles on the existing worker, including
the conservative height-propagation halo; the lattice keeps world alignment.
Inactive changes coalesce in constant storage until a consumer appears.

NavBake validates the released flight detail against original terrain/water and
visual upper bounds, and traces flight over the real gate, forest and mountain.
The profile is deliberately conservative: it goes over a visual part's full XY
bounds, including empty crown gaps. Larger body-clearance policy and in-game
acceptance must be reviewed with the future database bindings.

Dynamic flight geometry retains all transformed part BVs, independently of
ground blocking flags, in navworld flight_dynamic. The live-object diff
compares those bounds too; removing, moving or turning a passable visual part
queues affected sky tiles. Static upper bounds remain measured from FIG.
Ground collision BVs and their tile rebuild policy are unchanged.

A worker/apply failure retains its dirty key and logs profile/tile/stage. Two
delayed retries follow the first attempt; a third failure waits for a new
change, with the task still queued. Replacement is staged through addTile
before the old tile/provenance is removed. The temporary layer uses existing
spare tile capacity, without concurrent queries or a new persisted layer.

NewPath accepts world support separately from command distance. Player clicks,
unit targets and existing route endpoints retain that support; untyped AI
points resolve original mesh support without a legacy tile/bridge height.
The saved fields remain v4. Ground profile/radius policy is unchanged here.
