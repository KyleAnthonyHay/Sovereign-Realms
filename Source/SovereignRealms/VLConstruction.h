#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLBattle.h"
#include "VLConstruction.generated.h"

class AVLKing;
class AVLHUD;
class APlayerController;
class AStaticMeshActor;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * The rules of building (the main game's FSRBuildingStats, SRFeelSettings > Builders, Docs/GAMEPLAY.md "Building"), as
 * far as this game has the buildings: what a Builder can raise, its price and its time, the limits, refunds and rates.
 * Away from the castle only Builders build: a site there rises only while a Builder works at its walls. Close to the
 * castle (its zone, CastleZone: the owner 2026-11-30, "we should be able to build close to the castle without a
 * builder", as the main game's castle zone had it) a site rises by itself, the castle's own workers at it, and each
 * Builder at its walls adds ExtraSpeed on top.
 */
namespace VLBuild
{
	struct FSpec
	{
		EVLBuilding Kind = EVLBuilding::None;
		const TCHAR* Mesh = nullptr;        // /Game/Voxel/Meshes/<Mesh> (a farm: one of its variants, see UVLConstruction::MeshFor)
		FVLCost Cost;
		float Seconds = 16.f;               // with one Builder at its walls
		int32 Tab = 0;                      // the build menu: 0 Economy, 1 Military, 2 Defence
		const TCHAR* Blurb = TEXT("");
	};
	/** Everything a Builder can raise, in the build menu's order. */
	const TArray<FSpec>& Specs();
	const FSpec* Spec(EVLBuilding Kind);
	/** The build menu's entries of one tab (0 Economy, 1 Military, 2 Defence). */
	void TabEntries(int32 Tab, TArray<const FSpec*>& Out);
	const TCHAR* TabName(int32 Tab);
	/** The castle level a kind needs before it can be laid (0: none): the Siege Workshop's VLRules::WorkshopCastleLevel,
	 *  the Catapult Tower's VLRules::CatTowerCastleLevel. UVLConstruction::BuildRefusal, the build menu's lock. */
	inline int32 CastleLevelNeeded(EVLBuilding Kind)
	{
		return Kind == EVLBuilding::Workshop ? VLRules::WorkshopCastleLevel : Kind == EVLBuilding::CatapultTower ? VLRules::CatTowerCastleLevel : 0;
	}

	constexpr float CancelRefund = 0.75f;           // a site cancelled: this share of its price back
	constexpr float DemolishRefund = 0.3f;          // a finished building pulled down: this share of its price and its levels
	constexpr float StartHealth = 0.15f;            // a site's health when it is laid (it rises with the walls)
	constexpr float ExtraSpeed = 1.0f;              // each Builder beyond the first adds this share of the speed (two Builders: twice as fast)
	constexpr int32 PerBuilding = 4;                // most Builders that count on one building
	constexpr float RepairPerSecond = 28.f;         // health a Builder gives back a second
	constexpr float AutoWorkRadius = 2600.f;        // an idle Builder of the player's goes to work on its own this near (cm)
	// THE CASTLE'S ZONE (the owner 2026-11-30): a building whose footprint's middle (its pivot) is within this of the
	// walls of its side's own standing castle (the castle's footprint box, 14 x 11 m) needs no Builder: it can be laid
	// with none, and it rises by itself at one Builder's pace (each Builder at it adds ExtraSpeed). 25 m from the walls
	// is about 32 m from the castle's middle: room for a ring of buildings round it (a farmstead is 23 x 19 m, the
	// barracks' and ranges' yards about as big). (The main game's zone was 42 m from the middle, its castle bigger.)
	constexpr float CastleZone = 2500.f;
	constexpr float Reach = 170.f;                  // a Builder works from this near the walls (cm)
	constexpr float LevelTolerance = 30.f;          // a footprint must be level to this (cm)
	constexpr float Gap = 100.f;                    // free ground between two buildings (cm)
	constexpr float TreeMargin = 150.f;             // trees this near a footprint are cleared (AVLForest::ClearTreesAround)
	constexpr float SnapStep = 50.f;                // placements snap to the half-metre ground blocks
	constexpr float VeinSnap = 1800.f;              // a mine snaps onto a vein this near the pointer (cm)
	// how many a kingdom may raise, by its castle's level (sites count; the level's own buildings do not)
	constexpr int32 FarmLimitBase = 3, FarmLimitPerLevel = 1;
	// towers by castle level 1..7: 3, 3, 4, 4, 5, 5, 6 (the owner 2026-12-01: at most 6, not 9; it was 3 + 1 a level)
	constexpr int32 TowerLimits[7] = { 3, 3, 4, 4, 5, 5, 6 };
	/** Builders a kingdom may have at a castle level (the main game's FSRCastleLevel::Builders: 2, 3, 3, 4, 4, 5, 6). */
	int32 MaxBuilders(int32 CastleLevel);
	constexpr int32 StartBuilders = 1;              // each side, when a match starts on a map with both castles
	// the map's own scenery by its buildings (UVLConstruction::TakeLevelScenery)
	constexpr float FieldReach = 7000.f;            // a wheat field is its nearest farm's of the map's own within this (cm; Highcliff's are 58 m off, Lanternwick Vale's village terrace far from any)
	constexpr int32 FieldMinTufts = 10;             // fewer wheat tufts together are no field
	constexpr float FieldFence = 200.f;             // the fence pieces within this of a field's wheat are its fence (cm)
	constexpr float YardLoose = 300.f;              // a barracks' or range's loose dummies and targets: within this of its footprint (cm)
}

/** Where a building would go, and whether it can (UVLConstruction::CheckPlacement). */
struct FVLPlacement
{
	EVLBuilding Kind = EVLBuilding::None;
	int32 Team = 0;
	FVector Location = FVector::ZeroVector;     // the actor's (its pivot: the footprint's middle on the ground)
	float Yaw = 0.f;                            // multiples of 90 (its front, local +Y, faces Yaw + 90)
	FString Mesh;
	bool bValid = false;
	FString Reason;                             // why not (empty when valid)
	int32 Trees = 0;                            // trees it would clear
	TWeakObjectPtr<AActor> Vein;                // a mine: the vein it takes (a neutral mine, or a fallen one)
	// for the HUD: plates of a metre over the footprint (and a fringe round it), world points on the ground
	TArray<FVector> Cells;
	TArray<uint8> CellState;                    // 0 fine, 1 refused (uneven, water, something there), 2 fringe: open, 3 fringe: blocked
	bool bCastleZone = false;                   // in its side's castle zone (VLBuild::CastleZone): it rises without a Builder
	FVector AxisX = FVector::ForwardVector;      // half a plate along the building's own axes (cm)
	FVector AxisY = FVector::RightVector;
};

/**
 * A Builder at work (the main game's ASRUnit Build order, StepBuild, LookForWork): sent to a site or a damaged building
 * of its own side, it walks to the nearest point of its walls by the usual routes (UVLGrid), turns to them and swings its
 * hammer (AVLKing::Attack, the up-down-up blows) until the work is done, then stands and looks for the next job. Made
 * the first time a Builder is sent (For); a move order ends the job (UVLCommand::StopAttack).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLBuilderWork : public UActorComponent
{
	GENERATED_BODY()

public:
	UVLBuilderWork();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	static bool IsBuilder(const AVLKing* Unit);
	/** The unit's component; made if it has none yet (and it is a Builder). */
	static UVLBuilderWork* For(AVLKing* Unit, bool bCreate = true);
	/** At the walls of its job, hammering (AVLKing::Attack lets a Builder swing then). */
	static bool IsAtWork(const AVLKing* Unit);

	/** Go and work on Building (a site or a damaged building of its side). bOrdered: the player's order (a repair starts
	 *  even on a building hit a moment ago). */
	void Begin(AActor* Building, bool bOrdered);
	/** Ends the job it is on (its queue goes on: the next order of it starts). */
	void Stop();
	AActor* GetJob() const { return Job.Get(); }
	bool IsWorking() const { return bWorking && Job.IsValid(); }
	/** Seconds until it may look for a job of its own again. */
	float JobSearch = 0.f;

	/**
	 * Its queue of the player's Shift orders (UVLConstruction::QueueMove / OrderWork / PlaceBuilding / ClaimMine
	 * with bQueue): walks, and work on a building (a site laid, a claimed mine, a repair), done in turn once the job
	 * and the walk it is on are over. An order that has lapsed by its turn (the site cancelled or fallen, the
	 * building mended) is passed over. A plain order clears it (UVLCommand::StopAttack), so does Esc.
	 */
	struct FTask
	{
		bool bMove = false;
		FVector Point = FVector::ZeroVector;        // a walk: where to
		TWeakObjectPtr<AActor> Building;            // work: on what
		bool bRun = false;
	};
	void QueueTask(const FTask& Task);
	void ClearTasks() { Tasks.Reset(); }
	bool HasTasks() const { return Tasks.Num() > 0; }
	const TArray<FTask>& GetTasks() const { return Tasks; }
	/** Multiplayer, the joining game: a copy of the host's (AVLKing::NetOrders), shown, never worked. */
	void NetMirror(AActor* InJob, const TArray<FTask>& InTasks, bool bAtWork);

private:
	friend struct FVLSaveIO;        // (saved games, VLSave.*)
	void WalkToWork(AVLKing* Unit);
	/** Between jobs: the next of the queue, once it stands (false: nothing left). */
	bool StartNextTask(AVLKing* Unit);
	TArray<FTask> Tasks;
	TWeakObjectPtr<AActor> Job;
	bool bWorking = false;
	bool bOrdered = false;
	float NextSwing = 0.f;
	float HammerAt = -1.f;
	int32 Walks = 0;
	float Stuck = 0.f;
};

/**
 * Building: the main game's construction (ASRBuilding's site, StepConstruction, CancelConstruction, Demolish,
 * USREconomySubsystem::PlaceBuilding, USRGridSubsystem::CheckPlacement, ASRPlacementPreview, the build menu's placing in
 * ASRPlayerController), on this game's buildings (UVLBattle's tagged actors) and path grid.
 *
 *   placing     the build menu (B) picks a building; a ghost of it follows the pointer, snapped to the half-metre blocks,
 *               its front to the view, green where it fits and red where not, with plates on the ground saying which
 *               ground refuses it (uneven, water, something standing there) and the reason; LMB places it (paid
 *               then), Shift + LMB places another, RMB / Esc cancels. A mine snaps onto a gold vein: a neutral mine, or
 *               the ruin of a fallen one, which it takes over
 *   sites       a placed building is a site: the trees in its footprint and a margin round it are cleared (and the path
 *               grid sampled again there), its walls rise course by course while Builders work at them (each beyond the
 *               first adds half the speed, up to four), its health with them; it does nothing else until it is done
 *   repairs     Builders mend a damaged building of their side (28 a second each); while they do it is out of action
 *               (no training, no payouts, no shots)
 *   cancel      a site: 75% of its price back. Demolish: a finished building (not the castle), 30% of its price and its
 *               levels, its training queue in full
 *   Builders    trained at the castle (UVLBattle::Train(Castle, 1, .., "Builder")): 120 gold + 80 food, 14 s, no housing
 *               but a limit of their own by the castle's level; an idle one goes to work by itself on a site or a badly
 *               damaged building nearby (the commander's: anywhere)
 *   yards       a troop trained at a barracks or a range (no rally point set) waits in the building's yard, in ranks
 *   the start   a battle starts without barracks or ranges: the level's are taken away (ClearStartTrainers)
 * The enemy commander builds through the same calls (FVLCommander::TryBuild).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLConstruction : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLConstruction* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLConstruction, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	// ---- the rules
	/** How many of a kind a kingdom may raise now (INDEX_NONE: no limit), and how many it has raised (sites count). */
	int32 BuildLimit(EVLBuilding Kind, int32 Team) const;
	int32 CountRaised(EVLBuilding Kind, int32 Team) const;
	/** Why the kingdom cannot start one more of Kind now (the limit, the price; no Builder only for a side with no castle,
	 *  whose zone it could build in: away from the castle, CheckPlacement says "no Builder"), or empty. */
	FString BuildRefusal(EVLBuilding Kind, int32 Team) const;
	/** Is At (a building's pivot: the middle of its footprint) in Team's castle zone (VLBuild::CastleZone of the walls of
	 *  its own standing castle)? A site there needs no Builder. */
	bool InCastleZone(int32 Team, const FVector& At) const;
	/** Team's standing castle's footprint (the box the zone is measured from). False: it has none. */
	bool CastleFootprint(int32 Team, FVector2D& OutCentre, FVector2D& OutHalf, float& OutYaw) const;
	/** Is the point (world XY) on a building's footprint, any side's, sites and farms' fields included, grown by Margin
	 *  (cm)? Units may cross one; they are not put or parked on one (the owner, 2026-12-03). */
	bool OnFootprint(const FVector& At, float Margin = 0.f, const FVLBuildingState** OutOn = nullptr) const;
	/** The nearest open ground to Want: a node of the path grid's main region on no footprint (Margin clear of one),
	 *  looked for in rings out to Radius (cm). Want snapped to the grid if it is open already; Want itself if nothing is. */
	FVector OpenGroundNear(const FVector& Want, float Margin = 100.f, float Radius = 3000.f) const;
	/** A building's footprint on the ground: a turned rectangle (world XY, cm; Yaw in degrees). */
	struct FFootprint { FVector2D Centre = FVector2D::ZeroVector; FVector2D Half = FVector2D::ZeroVector; float Yaw = 0.f; };
	/** The footprints (grown by Margin) of every standing building, sites included, that reach into Area. */
	void FootprintsIn(const FBox2D& Area, float Margin, TArray<FFootprint>& Out) const;
	/** How fast a site rises now, in one Builder's paces: Builders at its walls (1 + ExtraSpeed a further one), plus the
	 *  castle's own workers in its zone (as one more Builder); 0: it waits for a Builder. */
	float SiteRate(const FVLBuildingState& Site) const;
	/** Builders alive and (OutQueued) in training. */
	int32 CountBuilders(int32 Team, int32* OutQueued = nullptr) const;
	void GetBuilders(int32 Team, TArray<AVLKing*>& Out) const;
	/** The mesh a new building of Kind gets (a farm: the next of its variants, SM_Farmstead_A/B/C, round robin per side
	 *  so that neighbours differ; SM_Farmstead while they are not imported). bAdvance: take it. */
	FString MeshFor(EVLBuilding Kind, int32 Team, bool bAdvance = false);
	static UStaticMesh* LoadMesh(const FString& Name);

	// ---- placing
	/** Would a building of Kind stand at Want (world; snapped), turned Yaw? bCells: also the plates for the HUD. */
	bool CheckPlacement(EVLBuilding Kind, int32 Team, const FVector& Want, float Yaw, FVLPlacement& Out, bool bCells = false) const;
	/** The nearest good spot to Near within Radius (cm), rings outward (the commander's). */
	bool FindPlacementNear(EVLBuilding Kind, int32 Team, const FVector& Near, float Radius, float Yaw, FVLPlacement& Out, int32 MaxTries = 90) const;
	/** Pays and lays the site (trees cleared, the grid sampled again, troops on it step aside). Builders: who goes to
	 *  work on it (none: the nearest free Builder of its side). Returns the building, or null (OutWhy). */
	AActor* PlaceBuilding(const FVLPlacement& Where, const TArray<AVLKing*>& Builders, FString* OutWhy = nullptr, bool bQuiet = false, bool bQueue = false);
	/** A site is finished at once, as if its Builders had worked it through (the Test World's start). False if it is
	 *  no site. */
	bool FinishNow(AActor* Building);
	/** A site's walls are pulled down: CancelRefund of its price back. */
	bool CancelSite(AActor* Building);
	/** A finished building (not the castle) is pulled down: DemolishRefund of everything paid for it back. */
	bool Demolish(AActor* Building);
	/** What demolishing (or cancelling) it would bring back now. */
	FVLCost RefundFor(const AActor* Building) const;
	/** The builders among Units go to work on Building if it is theirs and needs work. True if any were sent.
	 *  bQueue (Shift): it goes on the end of their queue instead (UVLBuilderWork::FTask); PlaceBuilding's and
	 *  ClaimMine's bQueue the same for the site they lay (laid and paid for at once, built in its turn). */
	bool OrderWork(const TArray<AVLKing*>& Units, AActor* Building, bool bOrdered = true, bool bQueue = false);
	/** Shift + right click on the ground: a walk on the end of the Builders' queues (each its place in a line round
	 *  the point). True if any Builder was among Units. */
	bool QueueMove(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun);
	/** Esc: the queued orders of the Builders among Units are dropped (the job they are on goes on). True if any had one. */
	bool ClearQueues(const TArray<AVLKing*>& Units);
	/** X: the builders among Units go and repair the nearest damaged building of theirs. */
	bool OrderRepair(const TArray<AVLKing*>& Units);
	/** Builders at work on it now. */
	int32 BuildersAt(const AActor* Building) const;

	// ---- the player's build menu and placing (the overview)
	bool IsMenuOpen() const { return bMenuOpen; }
	void ToggleMenu() { SetMenu(!bMenuOpen); }
	void SetMenu(bool bOpen);
	int32 GetTab() const { return Tab; }
	void SetTab(int32 InTab) { Tab = FMath::Clamp(InTab, 0, 2); }
	/** The menu's card for Kind was clicked (or its key): placing it starts (or is refused, with why). */
	void BeginPlacement(EVLBuilding Kind);
	void CancelPlacement();
	bool IsPlacing() const { return Placing != EVLBuilding::None; }
	EVLBuilding GetPlacing() const { return Placing; }
	/** T while placing: the ghost turns a quarter turn clockwise (on top of facing the view). The turn is kept for the
	 *  next ghost of a Shift placing and for the next placing of the same kind. Mines are never placed. */
	void TurnPlacement();
	int32 GetPlaceTurns() const { return PlaceTurns; }
	const FVLPlacement& GetPlacement() const { return Current; }
	bool HasPlacementUnderPointer() const { return bPointerOnGround; }
	/** Esc: the placement, then the menu. True if it took the key. */
	bool OnEscape();
	/** AVLKing::OverviewCommands hands the overview's input here first: B (the menu), X (repair), Delete (a selected
	 *  site / building: cancel / demolish, twice), the menu's 1-6, and while placing the mouse. True: it took the frame's
	 *  mouse and keys (nothing else in the overview reads them). */
	bool OverviewInput(APlayerController* PC, AVLHUD* HUD, AVLKing* Me);
	/** Delete / the panel's button: the first press asks (it returns false), a second within 3 s does it. */
	bool AskDemolish(AActor* Building);
	bool IsDemolishAsked(const AActor* Building) const;

	// ---- turning a finished building (T, or the panel's Rotate tab)
	/**
	 * Turns a finished building a quarter turn clockwise (seen from above) where it stands, about the middle of its
	 * footprint: its walls and their collision, its props (spawned again in their new places), its yard and whoever
	 * waits or stands in it, the archers on a tower's lookout (all carried round with it, so nobody ends up inside a
	 * wall), its door and default rally point (UVLBattle::FrontOf reads the actor). The path grid is sampled again
	 * over the old footprint and the new. Free. Refused (OutWhy; the player gets an alert unless bQuiet) for the
	 * castle, a site, a mine (part of its map), the map's own buildings, and where the turned footprint does not
	 * fit: the same checks, and the same reasons, as placing it there (RotateRefusal).
	 */
	bool Rotate(AActor* Building, FString* OutWhy = nullptr, bool bQuiet = false);
	/** Why it cannot be turned a quarter clockwise now, or empty. OutWhere: where it would stand. */
	FString RotateRefusal(const AActor* Building, FVLPlacement* OutWhere = nullptr) const;
	/** The same for the HUD, which asks every frame: worked out again at most every 0.4 s. */
	const FString& RotateRefusalCached(const AActor* Building) const;
	/** Is it a kind of building that is ever turned (a finished one of the match, not the castle, not a mine)? If not,
	 *  OutWhy says why. */
	bool CanEverRotate(const AActor* Building, FString* OutWhy = nullptr) const;

	// ---- claiming a gold mine
	/**
	 * Mines are not built: every one is part of its map, set into a mountain or a hill. A free one (a neutral mine, or
	 * one that has fallen and stands abandoned) is CLAIMED: Builders are ordered onto it (right click, or the Claim
	 * button of its panel), the kingdom pays the mine's price, and it is a site that rises as they work at it, by the
	 * usual rules (each Builder beyond the first adds ExtraSpeed, up to PerBuilding; cancel: CancelRefund back). The
	 * mine's own mesh stays exactly where it is and as it is; when the claim is done it is that side's, in its look.
	 * A mine that falls is not taken away either: it stands abandoned and can be claimed again.
	 * Returns the mine, or null (OutWhy; the player gets an alert unless bQuiet). Builders: who goes (none: the nearest
	 * free Builder of the side). The enemy commander claims by the same call path (CheckPlacement + PlaceBuilding).
	 */
	AActor* ClaimMine(AActor* Mine, int32 Team, const TArray<AVLKing*>& Builders, FString* OutWhy = nullptr, bool bQuiet = false, bool bQueue = false);
	/** A mine nobody holds: neutral, or fallen and abandoned. */
	bool IsFreeMine(const AActor* Mine) const;
	/** Why Team cannot claim it now (not a free mine, the price, no Builder, foes at it), or empty. */
	FString ClaimRefusal(const AActor* Mine, int32 Team) const;

	// ---- the yard: where a trained troop waits (barracks, range)
	/** Sends a fresh recruit to the first free place in the building's yard, in ranks. False: it has no yard / it is full. */
	bool SendToYard(FVLBuildingState& B, AVLKing* Recruit);
	/** Its yard: places of the ranks (world, on the ground), in the order they fill, and the way they face. */
	bool YardSlots(const AActor* Building, TArray<FVector>& Out, float& OutYaw) const;

	// ---- the match
	/** A battle starts with no barracks and no archery range on either side: the level's are taken away. */
	int32 ClearStartTrainers();

	// ---- saved games (VLSave.*)
	/** A building of a saved match, put back as it stood: the level's own actor (Actor) given its saved side and tags,
	 *  or one raised in the match spawned again from its mesh (its trees cleared, its props raised, a watch tower's
	 *  lookout); then a site's rising walls at Build, or a fallen one out of the way. Registered with the battle; the
	 *  numbers (level, health, clocks, queue) are the caller's to set. Free, silent, no checks. OutChanged: the ground
	 *  the path grid has to sample again. Null: its mesh is gone. */
	struct FRestore
	{
		AActor* Actor = nullptr;
		EVLBuilding Kind = EVLBuilding::None;
		int32 Team = 0;
		FString Mesh;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Build = 1.f;
		bool bDestroyed = false;
		bool bClaim = false;
		bool bWasNeutral = false;
	};
	AActor* RestoreBuilding(const FRestore& In, TArray<FBox2D>& OutChanged);
	friend struct FVLSaveIO;

	// ---- multiplayer (VLNet.h): the joining player's game keeps its own copy of every building, made and changed
	// from the host's list (AVLGameState::Buildings)
	/** A building of the host's list as it is now: this game's copy is raised (as a saved game's is: RestoreBuilding),
	 *  its walls rise, it is finished, it falls, it changes hands, and its numbers are taken. False: it cannot be done
	 *  yet (the level's actor it stands for has not arrived). */
	bool NetApplyBuilding(const struct FVLNetBuilding& Item);
	/** The host has taken it out of the battle (a site cancelled, a claim given back): this game's copy goes (its rising
	 *  walls and props decay, BeginWither; bNow: at once, the copy being raised again in its place). */
	void NetRemoveBuilding(int32 NetId, bool bNow = false);

	/** What stands with a building besides its own actor (the fog of war, UVLFog, hides it with the building and
	 *  remembers it as it was): a site's rising walls and the props raised with it (dummies, wheat, beasts), those
	 *  decaying after its fall included. */
	void GetDressing(const AActor* Building, TArray<AActor*>& Out) const;

	void LogStatus() const;
	/** vl.Props [X Y [R]]: the buildings' props and those decaying; with a point, the props' meshes standing (not hidden)
	 *  within R (cm, 2000) of it, actors and wheat instances counted. */
	void LogProps(const FVector2D* At, float Radius) const;
	/** vl.PlacementBench: the ghost's check at N places in a row from At (each twice: moved there, then standing still),
	 *  timed, with a digest of every answer (to compare vl.Opt.Placement 0 and 1). */
	void BenchPlacement(EVLBuilding Kind, const FVector& At, int32 N);

private:
	/**
	 * What the ground said under one placement of the ghost (CheckPlacement's samples, in the order it took them, and
	 * the trees it would clear): kept while a building is being placed, so that the ghost standing still, or coming
	 * back to a place, does not trace the ground again. Used by the ghost only; a building is always checked afresh as
	 * it is laid, and so is everything that moves (other buildings' gaps, troops, the gate's ground) on every check.
	 */
	struct FPlaceMemo
	{
		EVLBuilding Kind = EVLBuilding::None;
		int32 Team = 0;
		FVector2D Snapped = FVector2D::ZeroVector;
		float Yaw = 0.f;
		double WantZ = 0.0;
		bool bCells = false;
		// what it was true of: the path grid's revision (trees, buildings laid or gone), the buildings standing, when
		uint32 GridRevision = 0;
		uint32 Buildings = 0;
		double SampledAt = 0.0;
		struct FSample
		{
			float Z = 0.f;
			int8 What = 3;
		};
		TArray<FSample> Samples;
		int32 Trees = INDEX_NONE;       // (INDEX_NONE: not counted)
		// while a check runs: replaying (At: the next sample), or recording
		bool bReplay = false;
		int32 At = 0;
	};
	/** Self: the building being turned (Rotate): it is looked through, with its props, it is no neighbour of itself,
	 *  and its own mesh (a farm's variant) is the one checked. */
	bool CheckPlacementImpl(EVLBuilding Kind, int32 Team, const FVector& Want, float Yaw, FVLPlacement& Out, bool bCells, FPlaceMemo* Memo, const AActor* Self = nullptr) const;
	/** The ghost's check: CheckPlacement through the memos of this placing. */
	bool CheckPlacementForGhost(EVLBuilding Kind, int32 Team, const FVector& Want, float Yaw, FVLPlacement& Out);
	uint32 BuildingsStamp() const;
	TArray<FPlaceMemo> PlaceMemos;
	/** TickSites' count of Builders at work on each building, and TickYards' ranks: kept between frames. */
	TMap<const AActor*, int32> AtWorkScratch;
	struct FYardMemo
	{
		uint32 GridRevision = 0;
		const UStaticMesh* Mesh = nullptr;
		FTransform At;
		TArray<FVector> Slots;
		float Yaw = 0.f;
		bool bOk = false;
	};
	TMap<TWeakObjectPtr<const AActor>, FYardMemo> YardMemos;

	void TickSites(float Dt);
	void TickJobs(float Dt);
	void TickYards(float Dt);
	/** Units standing in a box of ground that has just been built on (no ground to walk under them any more) are put
	 *  on the nearest that can be walked. Returns how many. */
	int32 MoveClear(const FVector2D& Centre, const FVector2D& Half, float Yaw);
	void Finish(FVLBuildingState& B);
	void ShowRising(FVLBuildingState& B, float Progress);
	/** MeshName: the props of that mesh (a building of the map's own has no recorded mesh: its own mesh's name). */
	void SpawnProps(FVLBuildingState& B, const FString* MeshName = nullptr);
	void UpdateGhost(APlayerController* PC, AVLHUD* HUD, AVLKing* Me);
	void HideGhost();
	/** The best job for an idle Builder (a site first, the nearest, then a badly damaged building), or null. */
	AActor* FindJob(const AVLKing* Builder) const;

	bool bMenuOpen = false;
	int32 Tab = 0;
	EVLBuilding Placing = EVLBuilding::None;
	FVLPlacement Current;
	bool bPointerOnGround = false;
	FIntPoint LastSnap = FIntPoint(MAX_int32, MAX_int32);
	float LastYaw = -1.f;
	int32 PlaceTurns = 0;                       // quarter turns clockwise the player gave the ghost (T)
	EVLBuilding PlaceTurnsKind = EVLBuilding::None;
	bool bLogTurn = false;
	bool bRightDown = false;
	FVector2D RightPress = FVector2D::ZeroVector;
	TWeakObjectPtr<AActor> AskedDemolish;
	double AskedAt = -10.0;
	mutable TWeakObjectPtr<const AActor> RotateAsked;
	mutable double RotateAskedAt = -10.0;
	mutable FString RotateAskedWhy;
	int32 FarmVariant[2] = { -1, -1 };
	float JobClock = 0.f;
	double CheckedAt = 0.0;
	/** The props each building raised in the match got (its dummies, its wheat and beasts): they go when it falls. */
	TMap<TWeakObjectPtr<AActor>, TArray<TWeakObjectPtr<AActor>>> Props;

	/**
	 * WHAT A FALLEN BUILDING LEAVES DECAYS WITH IT (the owner, 2026-12-10: "when we destroy the building, some of the
	 * entities still stay there, like the dummies or the patches of wheat. Those should also decay"). A building that
	 * falls or is pulled down (UVLBattle::Collapse; TickSites sees it down) hands its props here instead of their
	 * vanishing on the spot, and they go over its own fall's clock (UVLDestruction::CollapseSeconds) and a little more:
	 *   wheat        withers (its Tint browns), then slumps flat and sinks
	 *   dummies      topple away from the building (one small dust puff where each lands), then sink
	 *   the rest     beasts, troughs: shrink and sink
	 *   site walls   a cancelled site's rising walls settle course by course into the ground
	 * Collision goes the moment it falls (nothing blocks the troops or the path grid's sampling of the freed ground). A
	 * raised building's props are destroyed at the end; the map's own (the level's actors about a map's building,
	 * HideLevelPropsOfFallen) are hidden, as before. A building found already down (a saved game loaded, a joining game
	 * told so) has nothing to watch: its props go at once. Ticked only while something decays (an empty list costs
	 * nothing); local to each game of a match (each decays its own copies). vl.Build.Wither 0: they go at once, as before.
	 */
	enum class EWither : uint8 { Crop, Dummy, Small, Walls, Sink };
	struct FWither
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<AActor> Owner;           // the building (the fog hides a raised one's with it: GetDressing)
		TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Tints;         // the wheat's own materials, browned
		FTransform Start;
		FVector TipAxis = FVector::ZeroVector;  // a dummy: it turns about this (world) to fall away from the building
		FVector TipDir = FVector::ZeroVector;
		float Age = 0.f;
		float Seconds = 3.f;
		float Delay = 0.f;
		float Depth = 0.f;                      // Sink: how far it goes down (its own height and a little)
		EWither Kind = EWither::Small;
		bool bLevel = false;                    // the level's own actor: hidden at the end, never destroyed
		bool bLanded = false;
	};
	TArray<FWither> Withering;
	/** Prop starts to decay with Owner (it is out of Props already). Index: its place among the building's (staggers). */
	void BeginWither(AActor* Owner, AActor* Prop, float Seconds, bool bLevel, int32 Index, EWither Kind);
	/** Every prop in the list (cleared from Props) decays, or goes at once (bNow: a building found down, or vl.Build.Wither 0). */
	void WitherProps(AActor* Owner, TArray<TWeakObjectPtr<AActor>>& List, bool bNow);
	void TickWither(float Dt);

	/**
	 * THE MAP'S OWN SCENERY BY ITS BUILDINGS (the owner's "patches of wheat", 2026-12-10). The second-generation maps lay
	 * a fenced wheat field beside each of their farms as scenery: the wheat among the level's AVLForest undergrowth (one
	 * instance a tuft), the rail fence and its lantern posts as actors. Such a field is the farm's: when a farm of the
	 * map's own falls, the fields whose nearest farm of the map's own it is (VLBuild::FieldReach) go with it. Their wheat
	 * leaves the forest for a copy of its own that withers as a farm's wheat does, the fence and posts sink (their
	 * lights out), all collision off at once and the path grid sampled again over the field. A barracks or range of the
	 * map's own takes the dummies and targets standing loose about its yard. A field is found again each time (the
	 * level's wheat clustered: tufts a metre apart, VLBuild::FieldMinTufts or more), from the level alone: every game
	 * of a match finds the same; a farm found already down (a saved game, the joining game) takes its fields at once.
	 * bNow: at once (no decay). Returns the pieces that went.
	 */
	int32 TakeLevelScenery(const FVLBuildingState& B, bool bNow, float Seconds);
	/** The map's own farms that stand bare in a level (no props of the level's about them: the second-generation maps)
	 *  are given the props a farm raised in the match gets (its wheat beds filled, its beasts). Looked over once a second
	 *  while a match is on (the joining game learns the battle's buildings from the host a moment after it starts);
	 *  each farm once (tagged PropsDressed). */
	void DressLevelFarms();
	float DressClock = 0.f;

	// ---- the farms' hands (AVLFarmer, VLFarmer.*): a farmer woman and a farmer man at every finished farm, the
	// map's and those raised in the match; sent away when it falls, is pulled down (or abandoned) or is turned (they
	// come back to its new ground). Looked over once a second.
	struct FFarmCrew
	{
		TArray<TWeakObjectPtr<AVLKing>> Hands;
		FTransform At;
	};
	TMap<TWeakObjectPtr<AActor>, FFarmCrew> FarmCrews;
	TSet<TWeakObjectPtr<AActor>> FarmNoSpots;     // farms whose ground could not be found (logged once)
	float FarmClock = 0.f;
	void TickFarmhands(float Dt);
	/** Where a farm's hands work: its crop rows (the wheat of its props table), the farmhouse door, the store beside it;
	 *  each on walkable ground of the door's region, inside the farm. False: no grid, or no ground at the door. */
	bool FarmSpots(const FVLBuildingState& B, struct FVLFarmSpots& Out) const;
	void DismissCrew(AActor* Farm, FFarmCrew& Crew, const TCHAR* Why);

	UPROPERTY(Transient)
	TObjectPtr<AStaticMeshActor> Ghost;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GhostMaterial;

	/** The rising walls of each site: a copy of its mesh, squashed (the building's own mesh is hidden meanwhile, its
	 *  collision already up). */
	UPROPERTY(Transient)
	TMap<TObjectPtr<AActor>, TObjectPtr<AStaticMeshActor>> Rising;

	/** Async-preloaded building and prop meshes (avoids a 60+ ms FlushAsyncLoading hitch on the first AI farm). */
	TSharedPtr<struct FStreamableHandle> PreloadHandle;
	TArray<FString> CachedFarmVariants;
	bool bFarmVariantsChecked = false;
};
