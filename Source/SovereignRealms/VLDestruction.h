#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLDestruction.generated.h"

class AActor;
class UBoxComponent;
class UDecalComponent;
class UGeometryCollection;
class UGeometryCollectionComponent;
class UMaterialInterface;
class UNiagaraComponent;
class UPhysicalMaterial;
class UStaticMesh;
class UStaticMeshComponent;
struct FVLBuildingState;

/**
 * WHAT A BUILDING LOOKS LIKE AS IT IS HURT AND AS IT FALLS (the owner's brief of 2026-12-03; README, "Effects").
 *
 *   struck          an arrow in its wall: a few chips of what it is built of (ArrowHit: NS_Impact_Wood / _Stone, thrown
 *                   off the wall where the arrow went in); a catapult's stone: lumps of masonry and dust where it
 *                   came down on the roof or the wall (StoneHit: NS_Debris_Burst and chips; on open ground clods of
 *                   earth, NS_Impact_Dirt)
 *   damaged         by its health (TickStates, five times a second): whole above 66%; SMOKING below 66% (a
 *                   column of dark smoke from each roof); BURNING below 33%. The fire is ON THE BUILDING'S OWN SURFACE
 *                   (the owner, 2026-12-03: "more spread out, not just like 2 clumps ... it shouldn't just look like
 *                   a gif pasted onto an object"): the mesh is traced once per kind for places on its roofs and walls
 *                   (SurfaceFor), and patches of flame take them one after another, each next to one that burns
 *                   already (it creeps): a big blaze first, smaller licks round it, a big one again every fourth. How
 *                   many: a few at 33%, most of the roof line near collapse, more on a large building (and
 *                   vl.FX.State.MaxPatches in all, the nearest buildings first). Each patch lies along the surface
 *                   (its flames' foot is spread over it and fades softly into it), and the surface chars round it: a
 *                   scorch decal that grows for some seconds, with embers glowing and pulsing in it (M_FX_Scorch).
 *                   Sparks, the smoke, and ONE warm flickering light for the whole fire (UVLFX::AddFireLight). Mended,
 *                   the patches go out last-lit first. One that falls while it burns leaves a small fire and its
 *                   light in the rubble for a few seconds (vl.FX.State.WreckFire). The places come from its sections (the roofs: the
 *                   upper sections; the windows: the long walls of the lower ones), so every building has them
 *   every day       CHIMNEY SMOKE (the owner, 2026-12-03: "make sure smoke is only coming out of places with chimneys"; it
 *                   is "the smoke from chimneys; smoke on a burning building is different"; and "just add a
 *                   white smoke coming out of chimneys for buildings that already have that, that's all"): every
 *                   mesh that has a chimney is in a table with the place of its top (VLDestruction.cpp,
 *                   ChimneyTable: looked at by eye, not found by shape). A building of the game with such a mesh
 *                   sends one quiet white plume from it (NS_Chimney_Smoke) while it stands and is finished, and so
 *                   does every house the level itself places (FindHouses); nothing without a chimney smokes. The
 *                   nearest `vl.FX.Chimneys` (24) to the camera within 300 m. The damage's smoke above is not this
 *                   and is not bound to chimneys.
 *   destroyed       ITS SECTIONS FALL (BeginCollapse, called by UVLBattle::TickCollapse on the collapse's first frame;
 *                   the owner: "define detachable sections for each building model, such as roof sections, walls, or
 *                   towers, then let physics handle their fall"). The building's own mesh is hidden and its sections
 *                   stand in its place, each a rigid body (Chaos) with a box for its shape: the upper ones are thrown
 *                   off first, the lower ones topple a moment later. They strike the ground and each other, never the
 *                   troops; a section that has come to rest (or has had its seconds) sinks into the ground and is
 *                   gone. What does not fall (the yard, the fences, the fields: the section "Base") sinks as the
 *                   whole building did before. Dust rolls out at the foot (NS_Dust_Burst), and a puff where each
 *                   section comes to rest. The footprint is freed by the battle as before, 2.6 s after the fall began
 *
 * The sections: /Game/FX/vfx/Break/<mesh>_Brk1..N and <mesh>_BrkBase, cut from each building's mesh by
 * Tools/fx/building_breaks.py (2 for a small building, 3 or 4 for a large one), in the building's own space. A
 * building with none (a mine: it never falls) slumps into the ground as before.
 *
 * THE BUDGET (a large battle: many buildings falling at once):
 *   vl.FX.Break.MaxCollapses   buildings whose sections are falling at one time (5); one more slumps the old way
 *   vl.FX.Break.MaxBodies      rigid bodies in the world at one time (20)
 *   vl.FX.Break.Distance       a building farther than this from the camera slumps the old way (cm, 30000)
 *   vl.FX.Break.Seconds        the longest a section stays a rigid body (3.2 s); they sleep early (a high sleep
 *                              threshold, damping) and the bodies are recycled (a pool of section actors)
 *   vl.FX.State.MaxBuildings   damaged buildings that smoke or burn at one time (14, the nearest to the camera)
 *   vl.FX.State.Distance       none farther than this from the camera (cm, 40000)
 * and every effect goes through UVLFX (pooled, capped per kind, culled by distance).
 *
 * Multiplayer: nothing here is replicated or needs to be. Each game shows the fall of what its own copy of the battle
 * says has fallen (the joining game's copy collapses by the same UVLBattle::TickCollapse), and the states from its own
 * copy's health. The bodies touch no unit and nothing of the game's rules.
 *
 * Console: `vl.FX` (what is alive, the sections and bodies), `vl.FX play <name> X Y Z`, `vl.FX health <0..1> [enemy|all]`
 * (set every building's health to that share), `vl.FX collapse [n|all] [enemy|mine|any] [X Y]` (the n buildings
 * nearest the camera, or that point, fall; never a castle), `vl.FX list`, `vl.FX arrow X Y Z`, `vl.FX stone X Y Z`.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLDestruction : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLDestruction* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLDestruction, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** The first frame of a building's collapse. True: its sections fall in its place (its own mesh is hidden and
	 *  stays where it stands: the battle only runs its clock). False: the battle slumps it into the ground as before. */
	bool BeginCollapse(const FVLBuildingState& B);
	/** How long the battle's clock of a building's fall runs before its footprint is given back to the troops: 2.6 s,
	 *  and on a second-generation map, for a building whose mesh has grid fragments, vl.FX.Break.Grid.Seconds and
	 *  0.6 more (the rubble lies a moment, then sinks). By the map and the mesh alone: every machine agrees. */
	float CollapseSeconds(const AActor* Building);
	/** Are this building's sections falling in its place (BeginCollapse said so)? */
	bool Owns(const AActor* Building) const;

	/** An arrow went into a building's wall at a point (Normal: out of the wall). */
	static void ArrowHit(const UObject* WorldContext, AActor* Building, const FVector& At, const FVector& Normal);
	/** A catapult's stone came down at a point: on Building (null: open ground). Returns where the burst was put
	 *  (on a building: its roof or wall top over the point). */
	static FVector StoneHit(const UObject* WorldContext, AActor* Building, const FVector& At);

	/** A loose part of a machine destroyed (a catapult's arm, a wheel: UVLCatapultCombat::BreakUp) thrown off as a
	 *  rigid body, as a building's section is: Part's mesh and materials at World, with that velocity (cm/s) and spin
	 *  (degrees a second); it comes to rest, sinks and is gone. The buildings' pool and budget (vl.FX.Break.MaxBodies,
	 *  vl.FX.Break.Distance, vl.FX.Break 0). False: not thrown (the caller leaves the part where it is). */
	bool ThrowPart(const UStaticMeshComponent* Part, const FTransform& World, const FVector& Velocity, const FVector& Spin);

	/** Where a building's first roof is (where its smoke rises); with no sections, where it stands. */
	FVector RoofPoint(const AActor* Building);
	void LogStats() const;
	int32 NumBodies() const;
	int32 NumCollapses() const { return Collapses.Num(); }

private:
	/** A building mesh's sections and the places its smoke and flames come from (the mesh's own space). */
	struct FBreakSet
	{
		TArray<UStaticMesh*> Falling;
		UStaticMesh* Base = nullptr;
		// (2026-12-09, the second-generation maps) the same building cut by rule into grid fragments
		// (Tools/fx/building_grid.py: /Game/FX/vfx/Break/<mesh>_Grd1..N, _GrdBase); empty: it has none, or another map
		TArray<UStaticMesh*> Grid;
		UStaticMesh* GridBase = nullptr;
		// (2026-12-10) the grid fragments as one Chaos Geometry Collection (/Game/FX/vfx/Break/GC_<mesh>, made from them
		// by `vl.FX.Break.Collections` in the editor): what FluidNinja's destructibles reader takes its chunks from
		UGeometryCollection* Collection = nullptr;
		TArray<FVector> Roofs;          // where smoke rises and the roof burns
		TArray<FVector> Windows;        // where flames show in the walls
	};
	/** A section in the world: a box that falls with the section's mesh on it (or, the base, a mesh that sinks). */
	struct FChunk
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UBoxComponent> Box;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		TWeakObjectPtr<AActor> Building;
		bool bFalls = true;
		float Age = 0.f;
		float Delay = 0.f;              // seconds it stands before it is let go
		float Life = 3.f;               // the longest it is a rigid body
		float Sink = -1.f;              // seconds into its sinking; < 0: not yet
		float SinkSeconds = 1.5f;
		float Depth = 300.f;
		FVector SinkFrom = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector Spin = FVector::ZeroVector;
		bool bLoose = false;
		bool bGrid = false;             // a grid fragment: it throws dust where it strikes the ground
		bool bBurning = false;          // of a building that fell while it burned: it feeds the fluid's fire as it falls
		bool bLanded = false;
		float LastVz = 0.f;
		uint8 Dust = 0;                 // what its building is built of (EVLNinjaSurface), for that dust
	};
	struct FCollapse
	{
		TWeakObjectPtr<AActor> Building;
		float Age = 0.f;
	};
	/** One patch of flame on a burning building: its flames, and the charred, glowing scorch spreading round it. */
	struct FPatch
	{
		TWeakObjectPtr<UNiagaraComponent> Fire;
		TWeakObjectPtr<UDecalComponent> Char;
		float Age = 0.f;
		float Size = 150.f;
	};
	struct FBurn
	{
		TWeakObjectPtr<AActor> Building;
		int32 State = 0;
		TArray<TWeakObjectPtr<UNiagaraComponent>> Loops;
		int32 Light = 0;                // its fire's light (UVLFX::AddFireLight), while it burns
		int32 Ninja = 0;                // its fluid smoke and flame (UVLNinja::StartFire: the second-generation maps), while it has one
		TWeakObjectPtr<UNiagaraComponent> FirstSmoke;      // the first roof's sprite column: what it shows while it has no fluid smoke
		FVector SmokeAt = FVector::ZeroVector;             // where that smoke rises (the first roof)
		float SmokeScale = 1.f;
		float NinjaRetry = 0.f;         // seconds until it asks for a simulation again
		FVector FireAt = FVector::ZeroVector;
		// the fire itself: patches of flame on the building's own surface, which creep from one to the next
		TArray<FPatch> Patches;
		TArray<int32> Order;            // the surface points in the order the fire takes them
		int32 Target = 0;               // how many patches it should have now (its size, its health, the budget)
		float Creep = 0.f;              // seconds until the next patch catches
	};
	/** A place on a building mesh's surface where it can burn (the mesh's own space). */
	struct FSurfPoint
	{
		FVector P = FVector::ZeroVector;
		FVector N = FVector::UpVector;
		bool bRoof = true;
	};
	struct FDyingChar
	{
		TWeakObjectPtr<UDecalComponent> Char;
		float Left = 0.f;
	};
	/** What still burns in the rubble of a building that fell while on fire: a small fire and its light, for a while. */
	struct FWreckFire
	{
		TWeakObjectPtr<UNiagaraComponent> Loop;
		int32 Light = 0;
		float Left = 0.f;
	};

	const FBreakSet* SetFor(const UStaticMesh* Mesh);
	/** Asks for a building mesh's sections to be loaded in the background (once), so that no frame waits for them. */
	void Preload(const UStaticMesh* Mesh);
	AActor* TakeChunkActor(UBoxComponent*& OutBox, UStaticMeshComponent*& OutMesh);
	void TickChunks(float Dt);
	void TickStates();
	void StopBurn(FBurn& Burn);
	void StartBurn(FBurn& Burn, int32 State);
	/** Where a building mesh can burn: points on its roofs and walls, found once per mesh by tracing it. */
	const TArray<FSurfPoint>& SurfaceFor(UStaticMeshComponent* Comp);
	void AddPatch(FBurn& Burn);
	void RemovePatch(FBurn& Burn);
	void TickPatches(float Dt);
	/** A mesh's chimney tops (the mesh's own space): from the table of the meshes that have one (VLDestruction.cpp). */
	const TArray<FVector>* ChimneysFor(const UStaticMesh* Mesh);
	/** The chimneys of what the level itself places (its village houses): found once a level. */
	void FindHouses();
	void TickChimneys();

	TMap<FName, FBreakSet> Sets;
	TSet<FName> Preloaded;                              // building meshes whose sections were asked for
	TMap<FName, bool> HasGrid;                          // building meshes: are there grid fragments of it in the project?
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> KeptMeshes;         // (the sections' meshes, kept loaded)
	UPROPERTY()
	TArray<TObjectPtr<AActor>> FreeActors;              // section actors waiting to be used again
	TArray<FChunk> Chunks;
	/** A building that fell as a Geometry Collection: Chaos breaks it, its pieces lie as rubble, then go under. */
	struct FRubble
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UGeometryCollectionComponent> Comp;
		TArray<FVector> Velocity, Spin;         // each piece's push as it is let go (cm/s, degrees/s)
		TArray<FVector> Centre, Last;           // each piece's middle in the building's space, and where it was a frame ago
		TArray<float> Radius, LastVz;
		TArray<bool> Landed;
		float Age = 0.f, Life = 3.f, SinkSeconds = 1.2f;
		bool bKicked = false, bDropped = false, bBurning = false, bHasLast = false;
		uint8 Dust = 0;                         // what the building is built of (EVLNinjaSurface)
		int32 Blaze = 0;                        // a burning building's: the blaze that goes down with its pieces (UVLNinja)
	};
	TArray<FRubble> Rubbles;
	void TickRubbles(float Dt);
	UPROPERTY()
	TArray<TObjectPtr<UGeometryCollection>> KeptCollections;
	int32 ChaosBroken = 0;
	bool bWarmedChaos = false;      // the first collection of a map was made and broken once, out of sight (its first use is a hitch)
	TArray<FCollapse> Collapses;
	TArray<FBurn> Burning;
	TArray<FWreckFire> WreckFires;
	TMap<FName, TArray<FSurfPoint>> Surfaces;
	TArray<FDyingChar> DyingChars;
	TMap<FName, TArray<FVector>> Chimneys;
	struct FHearth
	{
		TWeakObjectPtr<AActor> Building;       // one of the game's buildings, or
		int32 House = INDEX_NONE;              // ... one of the level's houses (Houses)
		TArray<TWeakObjectPtr<UNiagaraComponent>> Loops;
	};
	TArray<FHearth> Hearths;
	struct FHouse
	{
		TWeakObjectPtr<AActor> Owner;
		FVector At = FVector::ZeroVector;      // the chimney's top, in the world
		bool bGame = false;                    // it turned out to be one of the game's buildings: those have their own turn
	};
	TArray<FHouse> Houses;
	bool bHousesFound = false;
	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> RubbleSurface;        // what a grid fragment slides on: little friction
	UPROPERTY()
	TObjectPtr<AActor> CharHolder;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> ScorchMaterial;
	bool bScorchLooked = false;
	float StateClock = 0.f;
	int32 Broken = 0, Slumped = 0, GridBroken = 0;
	// what the falls cost (vl.FX): the frames while sections were falling, against the frames just before
	struct FCost
	{
		int32 Frames = 0;
		double Sum = 0.0, Worst = 0.0, Own = 0.0, Clock = 0.0, WorstAt = 0.0, WorstLater = 0.0;
		int32 PeakBodies = 0, PeakCollapses = 0;
	};
	FCost Falling, LastFall;
	double CalmFrame = 0.0;         // seconds a frame, smoothed, while nothing falls
};
