#pragma once

#include "CoreMinimal.h"

#include "Subsystems/WorldSubsystem.h"
#include "VLGrid.generated.h"

class UBodySetup;
class UPrimitiveComponent;
struct FCollisionQueryParams;

/**
 * Where units can walk: the main game's battlefield grid (USRGridSubsystem) reimplemented for the voxel world.
 *
 * The level is sampled once when play starts, on CellSize cells. What is different from the main game is that the
 * voxel world has floors above floors (a bridge over a river bed, ground under an eave or a gate's beam, a tower's
 * platform), so a cell holds a short stack of NODES, one per floor a unit can stand on:
 *  - a floor is found by tracing down through the cell, again and again from under each surface met, until the
 *    terrain (actors tagged Ground) is reached;
 *  - it counts if there is air over it with headroom (a floor inside a solid building has none), if a unit's
 *    capsule fits there clear of everything taller than a step (walls, fences, trunks, the faces of cliffs), and if
 *    it is not under water (the meshes tagged Water are asked where their surface lies);
 *  - nodes of neighbouring cells are joined where the step between them is at most StepHeight (the 50 cm block
 *    of the voxel ground); a diagonal only where both cells beside it are joined too (no cutting corners);
 *  - (2026-12-09) side by side floors of the terrain further apart than a step but within HopHeight (a ledge of two
 *    blocks) are joined by a HOP: the units that jump take it (jumping up, stepping off down), at a cost, the others
 *    do not; a route never straightens across one (the corners either side of it tell the walker where to jump).
 * Everything else is the main game's: regions of connected ground, one search outward from the goal that serves a
 * whole group, routes kept off walls where there is room and pulled straight to a few corners, clicks on a roof /
 * cliff / water taken to the nearest ground the walker can reach, formation slots moved onto standable ground.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLGrid : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLGrid* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/**
	 * The level's collision contract, enforced when play starts (and before the grid samples the level), whatever
	 * the level file says. The builders set these on the placed components, but a static mesh component that still
	 * "uses default collision" takes the mesh asset's BlockAll back when the level is loaded again, which made the
	 * hidden walls stop clicks and arrows:
	 *  - tag Barrier (the builders' hidden walls round the meadows, along the rims, and their "lid" over the forest
	 *    floor): NO collision since batch 4 (the owner, 2026-11-30: no invisible walls in the forests; the only one is
	 *    the water's, BuildWaterWall). vl.Barriers 1 (before the map opens) brings them back: they block pawns only;
	 *  - every other hidden static mesh actor (the walls round the map's edge): block pawns only;
	 *  - tag Water: no collision for anyone (queries on the component itself still work: the grid asks it);
	 *  - tag Backdrop: no collision at all;
	 *  - a forest's crowns and undergrowth: no collision (its trunks keep theirs: units walk between the trees).
	 */
	static void ApplyLevelCollision(UWorld* World);
	/** Is this an actor no click, aim or shot should stop at (a hidden wall, the water, the backdrop)? */
	static bool IsUnseen(const AActor* Actor);

	/** Samples the level (once; Build() again after changing it). False: the level has no ground to sample. */
	bool EnsureBuilt();
	void Build();
	/**
	 * Samples a part of the level again (world XY, cm) after something that stood there has gone (trees cleared for
	 * a building: AVLForest::ClearTrees) or come: the cells' floors, their joins, the regions. Routes planned
	 * afterwards see it; node numbers handed out before stay valid, those of the area itself do not.
	 * Returns the number of cells sampled.
	 */
	int32 RebuildArea(const FBox2D& Area);
	/**
	 * The same for several areas at once (a building laid among trees: where the trunks stood and its own footprint):
	 * every cell of their union is sampled once, and the joins and the regions are worked out once for all of them.
	 */
	int32 RebuildAreas(TConstArrayView<FBox2D> Areas);
	/** Counts up whenever the grid is built or a part of it sampled again (what stands on the ground changed). */
	uint32 GetRevision() const { return Revision; }
	/** A number that is the same for two grids exactly when they are (cells, floors, joins, regions): vl.Opt.GridChecksum. */
	uint64 Checksum() const;
	bool IsBuilt() const { return Nodes.Num() > 0; }

	struct FNode
	{
		float Z = 0.f;
		int32 Cell = 0;
		int32 Region = 0;
		int32 Nb[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
		bool bNearWall = false;
		/** (2026-12-09) Bit n: the join Nb[n] (a side, never a diagonal) is a HOP, a ledge of the terrain higher than a
		 *  step and no higher than HopHeight: jumped up, stepped off down. Only walkers that can jump take it. */
		uint8 HopMask = 0;
	};

	int32 NumNodes() const { return Nodes.Num(); }
	FVector NodePos(int32 Node) const;
	int32 RegionOf(int32 Node) const { return Nodes.IsValidIndex(Node) ? Nodes[Node].Region : 0; }
	/** The biggest piece of connected ground: the town itself (not a roof, a ledge or a walled-in corner). */
	int32 MainRegion() const { return Main; }
	/**
	 * A piece of ground that counts as the map: the main one, and on a map of several lands that only ships join (the
	 * Sundered Isles) each land the level marks with a TargetPoint tagged Landmass. Whoever asks for the main region
	 * (NearestNode(..., MainRegion())) is given the nearest ground of any of them, so troops are trained, buildings are
	 * laid and ships land on every land of the map. A level without such markers: the main region only, as ever.
	 */
	bool IsMajor(int32 Region) const { return Region > 0 && (Region == Main || (Major.IsValidIndex(Region) && Major[Region] != 0)); }
	/** Are the two points on the same piece of ground (the nearest ground of the map to each)? False: only a ship joins them. */
	bool SameLand(const FVector& A, const FVector& B) const;
	/** Does the map have more than one land (Landmass markers on more than one piece of ground)? */
	bool HasSeveralLands() const { return NumMajor > 1; }

	/** The node under a unit's feet: in its cell, the floor nearest in height (within MaxDz). INDEX_NONE: none. */
	int32 NodeAt(const FVector& Feet, float MaxDz = 130.f) const;
	/** The node nearest to a point: its own cell's if it has one (of Region, if given), else ring by ring outward.
	 *  Region the main one: of any land of the map (IsMajor), unless bStrict. */
	int32 NearestNode(const FVector& Point, int32 MaxRing = 16, int32 Region = 0, bool bStrict = false) const;
	/**
	 * A land unit's order point clicked off the playable map (the owner's call, 2026-11-29: the overview zoomed all
	 * the way out frames the sea and the backdrop round the map): the nearest walkable ground of the map to it (a node
	 * of a major region; of From's own land if it stands on one, so the walk can be made). A point on the map, or
	 * within SnapRing cells of its ground (a click on the water off a beach: OrderMove finds the shore itself), is
	 * returned as it is; so is any point when the grid is not built.
	 */
	FVector SnapToLand(const FVector& Point, const FVector* From = nullptr) const;
	static constexpr int32 SnapRing = 60;

	/**
	 * Routes for a group to one goal, as the main game's FindGroupPaths: OutPaths[i] are the corners walker i visits
	 * (the goal itself is not appended: the caller adds each walker's own slot). OutGoals[i] is where its route ends:
	 * the goal, or for a walker cut off from it the nearest point its own ground comes to it.
	 */
	bool FindGroupPaths(const TArray<FVector>& Starts, const FVector& Goal, TArray<TArray<FVector>>& OutPaths, TArray<FVector>* OutGoals = nullptr, bool bHop = true);
	/** One walker's corners, the goal (or the nearest point it can reach) appended. bHop false: a walker that cannot
	 *  jump (the catapult): no hops, and "cut off" means cut off on foot. */
	bool FindPath(const FVector& From, const FVector& Goal, TArray<FVector>& OutPath, bool bHop = true);
	/**
	 * (2026-12-09, "it should know that it can jump") Does this route go up or down a hop (a ledge only a jump
	 * climbs)? Two of its points (From first) a cell or so apart and more than a step apart in height: a route the
	 * grid made for a walker that jumps. AVLKing::FollowPath plans again on foot for one that cannot.
	 */
	bool HasHop(const FVector& From, TConstArrayView<FVector> Points) const;
	/** How many hops the grid has (the joins over ledges of the terrain that only a jump climbs). */
	int32 NumHopJoins() const { return NumHops; }
	/**
	 * (Windows pass, batch 4) Routes that are about to be asked for one after another with FindPath (the commander
	 * weighing the ways round for a raid: a score of searches across the map in one frame), searched now side by side
	 * on worker threads and kept in the route memo, where FindPath then finds them. Each is the search FindPath would
	 * have run (the same nodes, the same corners); pairs that need no search, or are in the memo already, are passed
	 * over. vl.Opt.ParallelRoutes 0: nothing is done here (FindPath searches as it comes to each).
	 */
	void PrewarmRoutes(TConstArrayView<TPair<FVector, FVector>> Pairs);
	/**
	 * (2026-12-02) Where troops coming off a gangplank form up: ground of From's own region reached from From within a
	 * short walk (no longer than the straight line by a third and 2 m: not up a bank by a ramp far off, nor round a
	 * creek), as near Want along Dir as can be and off its line as little, with room round it (none of its
	 * nodes within two cells beside a wall, the water's edge or a drop). False: none (the caller keeps its own).
	 */
	bool GroundAhead(const FVector& From, const FVector2D& Dir, float Want, FVector& Out, bool bRoom = true) const;      // (bRoom false: the node itself off the walls is enough)
	/** (2026-12-02) Is there a node at P (its own cell, the floor nearest its height) that is not beside a wall? */
	bool IsOpenGround(const FVector& P) const;
	/** Formation slots made standable: kept if they can be walked to from the goal nearby, else moved to such ground.
	 *  bOffFootprints (where a group rests or forms up: a move's end, a regroup, a recruit at its rally point): no slot
	 *  on a building's footprint either, a farm's field above all (UVLConstruction::FootprintsIn); one that falls on
	 *  one goes to the nearest open ground round it. Crossing a field on the way is not affected. */
	void FitSlots(const FVector& Goal, const TArray<FVector2D>& Slots, TArray<FVector>& Out, bool bOffFootprints = false) const;
	/** Can a unit walk straight from From to To, over joined floors (bOffWalls: not brushing a wall on the way)? To is
	 *  the floor nearest its height; Out (if given): that floor's point (To with its Z). */
	bool CanWalkStraight(const FVector& From, const FVector& To, bool bOffWalls = true, FVector* Out = nullptr) const;
	/** The water's surface over this point of the map (far below everything where there is none, or no grid). */
	float WaterLevelAt(const FVector& Point) const;
	/** Is this point under water (a unit that fell in is put back on land)? */
	bool Submerged(const FVector& Feet) const;
	/**
	 * (2026-12-09, the owner: wading on the second-generation maps, VLMaps::IsSecondGen; the beds' conventions:
	 * WATER_GEN2.md / the batch's WATER_CONTRACT.md) The deepest water a unit walks in (cm): a floor under no more
	 * water than this is ground like any other (a river's bed from bank to bank, the two columns of shallows off a
	 * beach or a lake's shore), so units are routed and walk through it, and the water wall stands at the far edge of
	 * the shallows, where the bed drops, not at the waterline. 0 on every other map (and with vl.Wade 0): no floor
	 * under water, the wall on every shore, as it always was.
	 */
	float GetWadeMax() const { return WadeMax; }
	/** How deep in water feet at this point stand (cm; the water's surface over them, less their height): 0 on dry
	 *  ground, over the water (a bridge, a deck), and on every map without wading. An array read: cheap enough for
	 *  every unit every frame (AVLKing::GetWadeDepth: the pace in water, the ripples round a wader). */
	float WadeDepthAt(const FVector& Feet) const;

	/**
	 * A dead zone (the audit of 2026-11-30, after the levels' Barrier walls went): a piece of ground that is not the
	 * map (not IsMajor) which a unit standing on the map can get onto by stepping off an edge (a drop of more than a
	 * step, nothing a pawn collides with in the way), and so cannot walk back from: a pit, a terrace under a rim, a
	 * beach under a bank, a pocket behind rocks. bWayOut: it can at least be left by another drop that ends on the map
	 * (a ledge half way down a cliff); false: a true trap.
	 */
	struct FDeadZone
	{
		int32 Region = 0;
		int32 NumNodes = 0;
		FVector Centre = FVector::ZeroVector;       // a node of it near its middle
		FBox Box = FBox(ForceInit);
		TArray<int32> EntryFrom, EntryTo, EntryCell;    // the drops into it: the node stepped off, the node landed on or beside, the cell stepped into
		TArray<float> EntryZ;                       // and the floor each lands on
		float MinDrop = 0.f, MaxDrop = 0.f;
		bool bWayOut = false;
		TArray<int32> ExitFrom, ExitTo, ExitCell;   // the drops that lead off it towards the map (bWayOut)
	};
	/** A drop off the map that ends on a floor with no node of the grid near it (a crevice, a sill on a cliff's face). */
	struct FBlindDrop
	{
		int32 From, Cell;       // the node stepped off, the cell stepped into
		float Z;                // the floor it lands on
	};
	/** Every dead zone of the level as it stands (vl.DeadZones logs them). OutBlind (if given): the drops off the map
	 *  that end on a floor the grid has no node near. Game thread: it sweeps the world (on worker threads). */
	void FindDeadZones(TArray<FDeadZone>& Out, TArray<FBlindDrop>* OutBlind = nullptr) const;
	/** Does a unit with its feet here stand in a trap (a dead zone with no way out, as the level was when the grid was
	 *  built)? The trap wall keeps walkers out; one thrown or jumped in is put back on the map (AVLKing::UpdateSafety). */
	bool InTrap(const FVector& Feet) const;
	/**
	 * How a unit with its feet here stands as to the map: 0 on it (or on no floor of the grid at all); 1 on a ledge
	 * (ground off the map that a drop leads off: routes take it, RouteOff); 2 on ground off the map with no way back:
	 * a trap, but also a pocket between rocks or trunks, a rock's top, a roof. A troop that stays there is put back on
	 * the map (AVLKing::UpdateSafety), so no ground of a level can keep one. 0 always with vl.TrapWall 0.
	 */
	int32 OffMap(const FVector& Feet) const;
	/** Logs the cells of an area (floors, regions, the trap wall's posts) and how the search for dead zones goes over
	 *  each edge of its nodes: vl.DeadZones at X Y [R] (with vl.TrapWall 0 before the map opens: as the level is). */
	void DebugDeadZones(const FBox2D& Area) const;

	/** (2026-12-09) Logs the hops nearest a point (their lower and higher ends, how high): vl.HopList [X Y [N]]. */
	void LogHops(const FVector2D& Near, int32 Max) const;
	/** (2026-12-09, jumpfix) Logs the cells round a point: each floor's height, region, its four sides (the step to the
	 *  neighbour, H a hop, - none), what it stands on; a cell with no floor: what the sampling hit there and what fills
	 *  the capsule: vl.GridCells X Y [R]. */
	void LogCells(const FVector2D& At, int32 R) const;
	/** Draws the nodes round a point for a while (green open, yellow beside a wall, blue a hop's end, a line up each
	 *  hop): vl.Grid. */
	void DebugDraw(const FVector& Around, float Radius, float Seconds) const;
	/**
	 * (2026-12-09, Highcliff's east bridge: troops could not cross it, its island end landing on a terrace boxed in by
	 * a 2 to 4 m rise with no ramp) Is every bridge of the level (an actor tagged Name:Bridge) a way over? For each: the
	 * walk from the ground 8 m past one end to 8 m past the other, against the straight line; a walk more than twice
	 * as long plus 20 m (or none) means an end does not land on the ground round it, and the end whose ground is far
	 * round from the deck is named. Logs a line per bridge (a warning when cut); returns how many are cut. Run when
	 * the grid is built (not in a Shipping build) and by vl.Bridges.
	 */
	int32 CheckBridges();
	/** (2026-12-10) vl.Wade.Audit: the falls the grid fenced (MarkFalls), and every kind of thing a unit can stand on
	 *  OVER the water of a wet cell (a bridge's deck and a pier are meant; rock or ground there is a fault of the map). */
	void LogWaterAudit() const;
	float GetCellSize() const { return Cell; }
	/** The ground the grid covers (the level's terrain), world XY. */
	FBox2D GetBounds() const { return FBox2D(Origin, Origin + FVector2D(float(DimX), float(DimY)) * Cell); }
	/** The bottom of the level's ground (its lowest point, the grid's sampling floor): a unit far under it has fallen
	 *  out of the world (AVLKing::UpdateSafety puts it back). */
	float GetGroundBottom() const { return SampleBottom; }
	/**
	 * (2026-12-09, the camera at the map's edge) How near a point is to a side of the map where the ground runs out to
	 * the side itself (land, with the lands round the map beyond it: not a shore): 1 at such a side and beyond it, down
	 * to 0 from Near to Far cm inside it; 0 at a side of water (an island map everywhere). Each side's lines are land or
	 * not as BuildEdgeWall reads them, blurred 20 m along the side, so a river's mouth is no jump. OutOnEdge: the point
	 * of the map's sides nearest to At (At itself inside the map); OutBeyond: how far At is outside the map (0 inside).
	 */
	float LandEdgeNear(const FVector2D& At, float Near, float Far, FVector2D* OutOnEdge = nullptr, float* OutBeyond = nullptr) const;
	/** The share of land (0 .. 1) at a side of the map (0 Y min, 1 Y max, 2 X min, 3 X max) where At stands along it. */
	float LandAtSide(int32 Side, const FVector2D& At) const;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float CellSize = 50.f;

	/** The tallest step a unit takes (AVLKing's MaxStepHeight). */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float StepHeight = 58.f;

	/** A route pays this much more per cell hard against a wall, so it keeps its distance where there is room. */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float WallPenalty = 1.5f;

	/**
	 * (2026-12-09, the owner on Highcliff: "it should know that it can jump and incorporate that in its pathfinding")
	 * The tallest ledge of the terrain a unit jumps up: two blocks. Two side-by-side floors of the terrain (the
	 * actors tagged Ground; since jumpfix also a broad floor of the map that never moves, as a bridge's deck or a
	 * stair: never a roof, a wall, a side's building, a ship's deck, a fence or a post: HopOk) further apart in height
	 * than a step and no further than this are joined as a HOP, if there is headroom over the lower one for the jump. A hop is jumped up
	 * and stepped off down (AVLKing::AutoSteer), by the units whose jump clears it (AVLKing::CanHop: every troop and
	 * hero, 1.12 m and 1.21 m; not the catapult, which does not jump). vl.Hops 0 (before the map opens): none.
	 */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float HopHeight = 100.f;

	/** What a hop costs a route, in cells of walking, over the cell itself: up (a jump), down (a step off). A way round
	 *  on foot is taken if it is no longer than this. */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float HopUpCost = 8.f;
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float HopDownCost = 4.f;

private:
	/** One cell's floors, found as the class comment says, highest first into OutZ (room for MaxLayers); returns how
	 *  many. Reads the world and this grid only (it runs on worker threads: SampleCells). */
	int32 SampleFloors(UWorld* World, int32 C, const FCollisionQueryParams& Params, const TSet<const UPrimitiveComponent*>& Ground, float* OutZ, int32& Wet, int32& Tight, int32& Inside) const;
	/** The regions of connected ground, numbered from 1 in the order of each one's first node (dead nodes, Region -1,
	 *  stay out), and Main: the biggest. Returns how many; OutMainSize: the main one's nodes. */
	int32 LabelRegions(int32& OutMainSize);
	/** The cells Lo..Hi (those inside one of Only, if given) sampled row by row and their floors appended to Nodes in
	 *  cell order, First and Count set. The rows are sampled side by side on worker threads (vl.Opt.ParallelGrid) and
	 *  put together in order, so the grid is the same as one sampled cell after cell. */
	void SampleCells(UWorld* World, const FIntPoint& Lo, const FIntPoint& Hi, TConstArrayView<FIntRect> Only, const FCollisionQueryParams& Params,
		const TSet<const UPrimitiveComponent*>& Ground, int32& Wet, int32& Tight, int32& Inside);
	float SampleTop = 0.f, SampleBottom = 0.f;      // the heights a cell is traced between (Build's)
	bool ToCell(const FVector2D& P, FIntPoint& Out) const;
	FIntPoint ToCellClamped(const FVector2D& P) const;
	int32 CellIdx(const FIntPoint& C) const { return C.Y * DimX + C.X; }
	FIntPoint CellOf(int32 Node) const { const int32 C = Nodes[Node].Cell; return FIntPoint(C % DimX, C / DimX); }
	FVector2D CellCentre(const FIntPoint& C) const { return Origin + (FVector2D(C) + 0.5f) * Cell; }
	bool InGrid(const FIntPoint& C) const { return C.X >= 0 && C.Y >= 0 && C.X < DimX && C.Y < DimY; }
	bool Flood(TConstArrayView<int32> Goals, const TArray<int32>& Starts, bool bHop = true);
	bool FloodFast(TConstArrayView<int32> Goals, const TArray<int32>& Starts, bool bHop = true);

	// ---- (2026-12-09) hops: the joins over ledges a jump climbs (HopHeight)
	/** Node I's four sides joined: a step to the neighbouring cell's nearest floor (as ever), else a hop to its nearest
	 *  floor of the terrain within HopHeight. A hop is only checked (terrain both ends, headroom: HopOk) from its lower
	 *  end; the higher end takes it on trust, and FixHops drops it there if the lower one did not. Writes node I only. */
	void JoinSides(int32 I, UWorld* World, const FCollisionQueryParams& Params, const TSet<const UPrimitiveComponent*>& Ground, bool bHops);
	/** Node I's diagonals (between two sides joined by steps, never round a hop) and its wall flag. Writes node I only. */
	void JoinDiagonals(int32 I);
	/** Are both floors the terrain, with room over the lower one for the jump? (Scene queries: worker threads too.) */
	bool HopOk(UWorld* World, const FCollisionQueryParams& Params, const TSet<const UPrimitiveComponent*>& Ground, int32 Low, int32 High) const;
	/** Hops that do not go both ways are dropped (the cells Lo..Hi; all of them if Hi.X < 0); NumHops counted afresh,
	 *  and the regions on foot (FootRegion) made again after the caller's LabelRegions. */
	void FixHops(const FIntPoint& Lo, const FIntPoint& Hi, bool bRecountAll = true);
	void LabelFootRegions();
	bool TryUpdateRegionsLocal(int32 Before, const TArray<int32>& Boundary, int32& OutMainSize, const TCHAR*& OutFail);
	bool TryUpdateFootRegionsLocal(int32 Before, const TArray<int32>& Boundary, const TCHAR*& OutFail);
	void SyncSearchArraysIncremental(int32 Before, const FIntPoint& Lo2, const FIntPoint& Hi2);
	/** A node's piece of ground on foot (without hops): FootRegion's, or the region itself when the grid has no hops. */
	int32 FootOf(int32 Node) const { return FootRegion.Num() == Nodes.Num() ? FootRegion[Node] : Nodes[Node].Region; }
	/** NearestNode for a piece of ground on foot (FootOf). */
	int32 NearestFoot(const FVector& Point, int32 MaxRing, int32 Foot) const;
	TArray<int32> FootRegion;  // per node: its piece of ground on foot (empty: the grid has no hops)
	int32 NumHops = 0;
	int32 NumHopEnds = 0;
	int32 MaxRegionId = 0;
	int32 MaxFootRegionId = 0;
	TArray<int32> RegionSizes;     // 1-indexed node counts per region
	TArray<int32> FootRegionSizes; // 1-indexed node counts per foot region
	bool bHopsOn = true;       // vl.Hops, when the grid was built
	void SyncSearchArrays();
	// (Windows pass, batch 1) the last one-walker searches: the corners StringPull gave between two nodes
	struct FRouteMemo
	{
		int32 From = INDEX_NONE, To = INDEX_NONE;
		bool bFound = false;
		bool bHop = true;       // (a route of a walker that jumps)
		TArray<FVector> Corners;
		uint64 Used = 0;
	};
	static constexpr int32 MemoSize = 96;
	TArray<FRouteMemo> Memo;
	uint64 MemoClock = 0;
	const FRouteMemo* FindMemo(int32 From, int32 To, bool bHop = true);
	void AddMemo(int32 From, int32 To, bool bFound, const TArray<FVector>& Corners, bool bHop = true);
	TArray<uint8> NearWall;     // per node: FNode::bNearWall, for the search's inner loop
	TArray<FIntPoint> NodeCellXY;   // per node: its cell's column and row (FNode::Cell % DimX, / DimX), for the heuristic
	TArray<uint32> StartMark;   // per node: a start the running search has still to reach (== Stamp)
	enum class ELineRule : uint8 { Any, Clear, Route };
	bool WalkLine(int32 FromNode, const FVector2D& A, const FVector2D& B, int32 ToNode, ELineRule Rule, const uint32* Marks = nullptr, uint32 MarkStamp = 0) const;
	// (Windows pass, batch 4) one-walker searches run side by side: each worker has its own arrays
	struct FSearchScratch
	{
		TArray<float> Cost;
		TArray<int32> Next;
		TArray<uint32> Seen, Mark;
	};
	bool SearchOne(FSearchScratch& S, uint32 JobStamp, int32 Start, int32 To, TArray<FVector>& OutCorners) const;
	void StringPull(const TArray<int32>& Chain, TArray<FVector>& Out);

	bool bTried = false;
	int32 DimX = 0, DimY = 0;
	float Cell = 50.f;
	FVector2D Origin = FVector2D::ZeroVector;
	TArray<FNode> Nodes;
	TArray<int32> First;       // per cell: its first node (they are stored highest first)
	TArray<uint8> Count;
	TArray<float> WaterZ;      // per cell: the water's surface, or far below
	float WadeMax = 0.f;       // (2026-12-09) GetWadeMax: set when the grid is built
	float WadeTop = 1.e9f;     // (2026-12-10) only water whose surface is at or under this is waded (FVLMap::WadeTop)
	/** How deep units wade in water whose surface is at that height: the wading depth, or none (a river of Highcliff). */
	float WadeFor(float WaterLevel) const { return WaterLevel <= WadeTop ? WadeMax : 0.f; }
	float WetLimitAt(float WaterLevel) const { return FMath::Max(15.f, WadeFor(WaterLevel)); }
	/** How far under the water a floor may lie and still be one: a hand of water, or the wading depth. */
	float WetLimit() const { return FMath::Max(15.f, WadeMax); }
	/**
	 * (2026-12-10, the owner's picture of King David standing on top of Lanternwick Falls' great waterfall: "I would
	 * love for this water to be interactable") The foot of a tall fall, on the second-generation maps: per cell, the
	 * level of the water that falls into it (far below everything: no fall here). A cell of water with water 2 m or
	 * more higher right beside it (the fall's lip), and the lower water within 4.5 m of one through the water (as far
	 * as the drawn sheet comes down: water2_plan.py's RUN_MAX). The water wall looked only 3 m up from the water, so a
	 * 14 m fall had no wall at its lip: the hero waded the upper pool to the lip, stepped out onto the tops of the
	 * rock that faces the fall (they stand up to 45 cm before it, at the upper bed's height, under the falling sheet)
	 * and stood there over the fall, or walked off the drop. Now: no floor there (SampleFloors) and a post in every
	 * such cell beside ground or a waded bed over it (BuildWaterWall), so a unit stops in the upper pool's water at
	 * the lip and on the bank beside the sheet. vl.FallWall 0 (before the map opens): as before.
	 */
	TArray<float> FallTop;
	void MarkFalls();
	int32 Main = 0;
	TArray<uint8> Major;       // per region: 1 it counts as the map (IsMajor)
	int32 NumMajor = 1;
	TArray<FVector> Landmarks; // the level's Landmass markers (Build)
	void MarkMajor(int32 Regions);
	TArray<FVector> Anchors;   // (batch 4) the castles (actors tagged Name:Castle): the main region is the biggest under one
	/** The region of ground of at least MinNodes nodes nearest a point (ring by ring, the floor nearest its height), or 0. */
	int32 RegionNear(const FVector& At, const TArray<int32>& Sizes, int32 MinNodes) const;
	/**
	 * (Batch 4) The wall that keeps troops out of the water (the owner: "the only invisible wall for troops"): a thin
	 * post (UVLWaterWall) in every cell of water too deep to stand in that lies beside ground a unit stands on near the
	 * water's surface, from under the water to over a unit's head. Built once with the grid (the water does not change);
	 * the grid's own sampling never sees it. vl.WaterWall 0 (before the map opens): none.
	 */
	void BuildWaterWall();
	TWeakObjectPtr<AActor> WaterWall;
	/** Posts (Span: bottom and top, where Has) as boxes of UVLWaterWall pieces of the wall's actor, made if there is none. */
	void AddWallPieces(const TArray<FVector2f>& Span, const TArray<uint8>& Has, int32& Boxes, int32& Pieces);
	/**
	 * (2026-11-30, the dead zone audit) What the levels' Barrier walls also did, and nothing more: a post, as the water
	 * wall's, in every cell a unit of the map steps into to drop onto ground with no way out (FindDeadZones: a trap, or
	 * a floor with no node near it), from that floor to over the rim stepped off, so nobody walks, is pushed or jumps
	 * into a trap. Nothing is put round a ledge
	 * (a dead zone with a drop that leads on to the map): its drops are kept (WaysOut) and a walker standing on it is
	 * routed over one (RouteOff). Forests, slopes the grid joins and drops onto the map's own ground stay open.
	 * Built once with the grid, after the water wall; vl.TrapWall 0 (before the map opens): neither.
	 */
	void BuildTrapWall();
	/**
	 * (2026-12-08, "falling off the world") The map's edge: the levels' own edge walls are tagged Barrier and stop
	 * nothing since batch 4, and the scenery beyond the ground has no collision, so a unit could walk over the side of
	 * the ground and fall out of the world. Hidden boxes round the grid's sides, filling the empty cells between each side
	 * and the ground's own edge (from outside the side in to the first cell with ground), from far under its lowest
	 * ground to far over its highest, blocking pawns only (clicks, arrows, the camera pass; ships move without sweeps).
	 * None where water comes first from the side, so a deck's troops on a ship at sea are not pushed off it. Built once
	 * with the grid; vl.EdgeWall 0 (before the map opens): none.
	 */
	void BuildEdgeWall();
	TWeakObjectPtr<AActor> EdgeWall;
	/** Per side (Y min, Y max, X min, X max), per line along it: the share of land at the side there (LandEdgeNear). */
	void BuildEdgeLand();
	TArray<float> EdgeLand[4];
	TBitArray<> TrapNode;      // per node (of Build's): it lies in a trap
	TBitArray<> LedgeNode;     // per node (of Build's): it lies on a ledge (a dead zone with a way out)
	TArray<uint8> TrapPost;    // per cell: a post of the trap wall stands in it
	mutable FBox2D DebugDrops = FBox2D(ForceInit);
	struct FWayOut
	{
		int32 From, To;        // nodes: the edge of a ledge, and where the drop from it lands
		int32 Cell;            // the cell stepped into
	};
	TArray<FWayOut> WaysOut;
	/** The route of a walker standing on a ledge (Node, not of the map) to Goal: to the nearest drop that leads off its
	 *  ground, over it, and on from where it lands. False: no drop leads off that ground. */
	bool RouteOff(const FVector& Start, int32 Node, const FVector& Goal, TArray<FVector>& OutPath, FVector& OutEnd);
	int32 RouteOffDepth = 0;
	uint32 Revision = 0;

	TArray<float> Cost;
	TArray<int32> Next;
	TArray<uint32> Seen;
	uint32 Stamp = 0;
	TArray<uint32> RouteMark;
	uint32 RouteStamp = 0;
};
