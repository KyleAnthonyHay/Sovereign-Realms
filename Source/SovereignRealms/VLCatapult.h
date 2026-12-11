#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLTroop.h"
#include "VLCatapult.generated.h"

class AVLKing;
class UStaticMesh;
class UStaticMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UVLFootDust;
struct FVLBuildingState;

/**
 * THE CATAPULT (unit kind "Catapult": an AVLTroop, built at the Siege Workshop; the owner's brief of 2026-11-29). A
 * siege engine on four wheels that throws a stone in a high arc. The stone lands where it was aimed when it left the
 * bucket and hurts everything within its blast: a glass cannon.
 *
 *   the numbers     VLRules::Troop(EVLUnitKind::Catapult) (health, the stone's damage, x against buildings, price,
 *                   housing, training, pace) and VLRules::Catapult* (reach, the least distance, reload, blast)
 *   reach           from VLRules::CatapultMinRange to VLRules::CatapultRange (12 m .. 50 m). Nothing nearer than
 *                   the least distance can be thrown at: a foe at its wheels is safe from it
 *   a shot          it turns to its mark (slowly), winches the arm down (CatapultWindUp), looses; the stone flies
 *                   1.8 .. 3.2 s by the distance and comes down where the mark STOOD when the arm let go (no lead:
 *                   troops on the march walk out from under it), off by up to CatapultScatter. Then it reloads
 *                   (CatapultReload): the arm is winched back, a stone laid in the bucket
 *   the blast       UVLSiege::Land: every unit within CatapultSplash of the point (full within CatapultCore, falling
 *                   to CatapultEdgeShare at the rim), FOES AND FRIENDS (its own side takes CatapultFriendlyShare of
 *                   it, vl.Catapult.FriendlyFire; never its own buildings); every foe's building whose walls the
 *                   point is in or within CatapultBuildingReach of takes the stone in full, times the catapult's
 *                   BuildingScale (a castle's corner takes it if it lands there, as an arrow's does)
 *   on orders       UVLCommand::OrderAttack (a right click on a foe, a chain, the order stack): the walk it is on
 *                   ends (as an archer's; a march in formation ends for it once within 0.8 of its reach); out of reach it
 *                   rolls into reach first; too near, it backs away to its least distance; then it throws until the
 *                   mark has fallen or it gets another order. It never closes with anything
 *   by itself       standing with no order it throws at what is within its reach from where it stands (a foe's
 *                   building before its troops: buildings do not step aside; whoever struck it first, if that is in
 *                   reach), and never moves to do so. By itself it does not throw at a spot where its own side's
 *                   troops stand within the blast (an order to attack does)
 *   played by hand  the left click throws at the crosshair's point (brought into its reach); it drives on WASD
 *   multiplayer     the host runs all of it; the joining game shows each shot from the unit's replicated words
 *                   (AVLKing::NetBow: the shot's count, winding; NetBowAim: where it lands), with no damage
 *
 * Its figure (the redesign's, the owner's picture of 2026-12-09: Tools/units/catapult_art.py, Tools/units/crewman.py,
 * Tools/ue/import_catapult.py -> /Game/Units/Catapult and /Game/Voxel/Troops/Catapult/DA_Catapult): a torsion engine,
 * its arm through a drum between two A-frames, a windlass with a crank, a release lever, a transom to push it by,
 * and A CREWMAN who works it. All of it is one rig, posed here from the shot's phase alone (so the joining game's
 * copy shows the same without a word more on the wire):
 *
 *   rolling         he walks behind it, both hands on the transom, leaning into it; the wheels turn
 *   the throw       the arm flies up, quivers and settles; the frame rocks on its wheels; he watches the shot go
 *   reloading       he winds the windlass (both hands on the crank, four turns: the arm comes down to its catch),
 *                   steps round to the back, takes a shot from the crate, lifts it into the bucket, steps back
 *   ready           the arm cocked, the shot in the bucket; with a mark, his hand on the lever
 *   winding up      (CatapultWindUp) he hauls the lever back with his left hand; the arm lets go as it ends
 *   the fire        the shot is lit as it is laid in the bucket when the engine has a mark (else as the lever is
 *                   pulled) and burns there, then in the air: UVLSiege's fires (below)
 *   destroyed       its arm, two wheels, its crank and its pennant are thrown off as rigid bodies
 *                   (UVLDestruction::ThrowPart, the buildings' budget), timber and dust fly, the rest lists and sinks
 *                   as before; the man falls as a man does
 * The hands are brought to the crank, the lever, the transom, the crate and the bucket by a two-bone solve to the
 * rig's own joints (CrankGrip, LeverGrip, PushL / PushR, Crate, Bucket), so they meet them whatever the model.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLCatapultCombat : public UActorComponent
{
	GENERATED_BODY()

public:
	UVLCatapultCombat();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Is it a living catapult? */
	static bool CanFight(const AVLKing* Unit);
	/** The unit's component; made if it has none yet (and it is a catapult). */
	static UVLCatapultCombat* For(AVLKing* Unit, bool bCreate = true);
	/** The catapults among Units attack Target (rolling into reach first). Returns how many were ordered. */
	static int32 OrderAttack(const TArray<AVLKing*>& Units, AActor* Target, bool bRun);
	/** The catapults among Units throw at that spot of the ground until another order. Returns how many. On: the
	 *  foe's building the spot is on (the order ends when it falls). No friendly fire: its stones never hurt its own side. */
	static int32 OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground, AActor* On = nullptr);
	/** Is this unit a catapult with a mark (a target, or a spot of the ground)? And the target, if it is one. */
	static bool IsFighting(const AVLKing* Unit);
	static AActor* TargetOf(const AVLKing* Unit);

	void Begin(AActor* InTarget);
	void BeginGround(const FVector& Ground, AActor* On = nullptr);
	/** Is it throwing at a spot of the ground (attack ground)? Where. */
	bool GetGroundAim(FVector& Out) const { Out = GroundAim; return bGround; }
	void Stop();
	bool IsAttacking() const { return Target.IsValid() || bGround; }
	AActor* GetTarget() const { return Target.Get(); }
	/** 0..1: how far the reload is (1: a stone in the bucket, ready). For the HUD. */
	float GetReadiness() const;
	/** Can a point be thrown at from where it stands (between its least distance and its reach)? */
	bool InBand(const FVector& Point) const;
	FString Describe() const;

	// ---- multiplayer: the host's words for the joining game's copy, and the copy following them
	void NetFill(AVLKing* Unit);
	void NetMirror(AVLKing* Unit);

	/** Degrees a second it turns to its mark; it winds once within FaceWithin degrees of it. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float TurnRate = 75.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float FaceWithin = 6.f;

	// the arm (Tools/units/catapult_art.py: EASE, COCKED, LOOSED, ARM_REACH, ROPE_ON_ARM; the rope part is 1 m)
	static constexpr float ArmEase = 30.f;
	static constexpr float ArmCocked = -6.f;
	static constexpr float ArmLoosed = 78.f;
	static constexpr float ArmReach = 175.f;
	static constexpr float RopeOnArm = 125.f;
	static constexpr float RopeLength = 100.f;
	static constexpr float WheelRadius = 40.f;
	static constexpr float LooseSeconds = 0.16f;       // the arm's swing from its catch to the top
	// the reload, as shares of CatapultReload: the arm settles, he winds it down, walks round, takes a shot, lifts it
	// into the bucket (the shot lies in it from LoadAt on), walks back to the lever
	static constexpr float WindFrom = 0.07f;
	static constexpr float WindTo = 0.60f;
	static constexpr float PickFrom = 0.68f;
	static constexpr float LiftFrom = 0.78f;
	static constexpr float LoadAt = 0.90f;
	static constexpr float CrankTurns = 4.f;
	/** Is the shot in its bucket burning? (the HUD, tests) */
	bool IsLit() const { return bLit; }

	/** Seconds from a shot to the next being ready. */
	float ReloadSeconds() const;
	/** The worst gap between a hand and what it holds since the last call, cm (vl.Catapult hands: the detail audit). */
	float TakeWorstGrip() { const float W = WorstGrip; WorstGrip = 0.f; return W; }
	/** ... and which hand on what that was. */
	FString WorstGripWhat() const
	{
		static const TCHAR* Names[] = { TEXT("rest"), TEXT("the crank"), TEXT("the lever"), TEXT("the transom"), TEXT("the crate"), TEXT("the bucket") };
		return WorstHold < 0 ? FString(TEXT("nothing held yet")) : FString::Printf(TEXT("his %s hand on %s"), (WorstHold & 1) ? TEXT("right") : TEXT("left"), Names[FMath::Clamp(WorstHold / 2, 0, 5)]);
	}

private:
	enum class EPhase : uint8 { Ready, Winding, Loosing, Reloading };
	TWeakObjectPtr<AActor> Target;
	bool bGround = false;
	FVector GroundAim = FVector::ZeroVector;
	TWeakObjectPtr<AActor> GroundOn;    // attack ground on a building: it (the order ends when it falls)
	EPhase Phase = EPhase::Ready;
	float PhaseTime = 0.f;
	bool bStoneAway = false;        // this swing's stone has left the bucket
	FVector AimAt = FVector::ZeroVector;    // where the stone being thrown will land (fixed as the arm lets go)
	bool bApproach = false;         // rolling into reach / backing away on its order
	bool bBackingAway = false;      // (that roll is the backing away)
	float RepathIn = 0.f;
	float LookIn = 0.f;             // seconds until it next looks for a mark of its own
	float BackOffIn = 0.f;
	int32 Shots = 0;
	// the figure
	bool bRigFound = false;
	int32 ArmNode = -1, StoneNode = -1, RopeNode = -1, WheelNode[4] = { -1, -1, -1, -1 };
	FVector ArmPivot = FVector::ZeroVector, RopePivot = FVector::ZeroVector;
	float ArmAngle = ArmEase;
	float WheelSpin = 0.f;
	FVector LastAt = FVector::ZeroVector;
	bool bHasLast = false;
	uint8 NetSeen = 0;
	bool bNetSeenSet = false;
	float Creak = 0.f;

	// ---- the rest of the machine (the rig's nodes; INDEX_NONE where an older figure has none)
	int32 ChassisNode = -1, EmbersNode = -1, CrankNode = -1, LeverNode = -1, PennantNode = -1, ShotNode = -1;
	int32 BucketNode = -1, RopeTieNode = -1, CrankGripNode = -1, LeverGripNode = -1, PushNode[2] = { -1, -1 }, CrateNode = -1;
	float CrankAngle = 0.f, LeverAngle = -20.f;
	float Rock = 0.f, RockRate = 0.f;       // the frame rocking on its wheels after a throw (degrees, degrees a second)
	float PennantYaw = 0.f;
	bool bLit = false;              // the shot in the bucket burns
	int32 Fire = 0;                 // ... its flame (UVLSiege's handle)
	float Unmarked = 0.f;           // seconds lit with no mark: it is snuffed after a few
	bool bBroken = false;           // destroyed: its parts have been thrown off
	float DeadFor = 0.f;
	// ---- the crewman (nodes "Crew<Part>"; none: an older figure, nobody is posed)
	enum class EHold : uint8 { Rest, Crank, Lever, Push, Crate, Bucket };
	struct FCrew
	{
		int32 Root = -1, Body = -1, Chest = -1, Head = -1, Arm[2] = { -1, -1 }, Fore[2] = { -1, -1 }, HandR = -1, Leg[2] = { -1, -1 }, Shin[2] = { -1, -1 };
		FVector BodyRest = FVector::ZeroVector;         // the pelvis over the ground between his feet
		FVector Upper[2], Lower[2];                     // shoulder -> elbow, elbow -> the fist's middle, as modelled (0 left, 1 right)
		FVector HandRest[2];                            // the fists hanging at his sides, from the ground between his feet
		FVector LegRest[2];                             // the hips
		float Thigh = 33.f, Shank = 35.f;
		FVector Stand[2];                               // where he stands (the figure's frame): 0 at the crank and lever, 1 behind the transom
		FVector At = FVector::ZeroVector;               // where he is (the figure's frame)
		float Yaw = 0.f;                                // ... and faces, against the machine's forward
		float Stride = 0.f;                             // his walk's phase, radians
		float Pace = 0.f;                               // how fast his feet cover the ground, cm/s (smoothed)
		FVector LastWorld = FVector::ZeroVector;
		bool bHasLast = false;
		float GroundZ = 0.f, GroundWant = 0.f;
		bool bHasGround = false;
		float GroundIn = 0.f;
		EHold Hold[2] = { EHold::Rest, EHold::Rest };
		FVector HandFrom[2], HandNow[2];                // the figure's frame
		float HandBlend[2] = { 1.f, 1.f };
		bool bHandSet = false;
	};
	FCrew Crew;
	float WorstGrip = 0.f;
	int32 WorstHold = -1;

	/** The host's word for the joining game (NetFill), and the joining game following it (NetMirror). */
	uint8 NetWord() const;
	void NetFollow(uint8 Net, const FVector& Aim);

	void FindRig(AVLKing* Unit);
	void PoseRig(AVLKing* Unit, float Dt);
	/** The crewman, the crank, the lever and the shot in his hands, after the arm (PoseRig). */
	void PoseCrew(AVLKing* Unit, float Dt, bool bLoad);
	/** A hand of his brought to a point of the world: the upper arm and the forearm turned to reach it. */
	float ReachHand(AVLKing* Unit, int32 Side, const FVector& Goal, const FVector& Pole);
	/** The shot's fire: lit, carried with the bucket, snuffed (UVLSiege's fires). */
	void TendFire(AVLKing* Unit, float Dt, bool bLoad);
	/** Destroyed: its loose parts thrown off as rigid bodies, timber and dust (once). */
	void BreakUp(AVLKing* Unit);
	/** Where the shot lies in the bucket, in the world (the rig's "Bucket"). */
	FVector BucketPoint(AVLKing* Unit) const;
	/** The point the stone is thrown at for a target (a unit: where it stands; a building: well inside its walls). */
	FVector MarkPoint(const AVLKing* Unit, const AActor* To) const;
	/** How far the mark is, as the reach is measured: a unit's feet, a building's walls, the spot itself. */
	float MarkDistance(const AVLKing* Unit, const AActor* To) const;
	void Approach(AVLKing* Unit, const FVector& Mark, bool bAway);
	/** The arm lets go: the stone is in the air (UVLSiege), the reload starts. */
	void Loose(AVLKing* Unit);
	/** A mark of its own choosing within reach from where it stands, or null. */
	AActor* FindMark(AVLKing* Unit) const;
	/** The player's hands: the left click throws at the crosshair's point. */
	void HeroInput(AVLKing* Unit);
};

/**
 * A CATAPULT TOWER's engine (EVLBuilding::CatapultTower; VLCatapultTower.h: UVLTowerCatapult poses and runs it): the
 * tower's own big catapult and its crewman on the deck (the rig /Game/Voxel/Troops/CatapultTower/DA_CatapultTower:
 * Tools/units/catapult_tower_engine.py, Tools/ue/import_catapult_tower.py). A figure of the scenery as the farms'
 * hands are (AVLKing::bAmbient: not in the battle's registry, never selected, ordered, struck or counted), of the
 * tower's side (its crewman's cloth), not replicated: each game of a match gives every finished catapult tower its own
 * (UVLSiege::TendEngines). It goes with its tower: when that falls the engine breaks up and the man falls.
 */
UCLASS()
class SOVEREIGNREALMS_API AVLTowerEngine : public AVLTroop
{
	GENERATED_BODY()

public:
	AVLTowerEngine(const FObjectInitializer& ObjectInitializer);
	virtual void BeginPlay() override;
	/** The engine of Tower, standing on its deck. Null if its character data is missing. */
	static AVLTowerEngine* Spawn(UWorld* World, AActor* Tower, int32 InTeam);
	/** Where an engine stands on a tower: the middle of its deck (the engine's feet). */
	static FVector DeckPoint(const AActor* Tower);
	TWeakObjectPtr<AActor> Tower;
};

/**
 * The stones in the air, and what they do where they land (the catapults' shots; see UVLCatapultCombat). One place
 * for every catapult's stones: their flight (a parabola from the bucket to the point aimed at), the blast, its dust
 * and its sound. Console: vl.Catapult (every catapult and what it is doing), vl.Catapult fire X Y (the selected or
 * the first catapult throws at that spot), vl.Catapult.FriendlyFire, vl.Catapult.Log 1.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLSiege : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLSiege* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLSiege, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** Seconds a stone is in the air over Distance cm (on the ground plane), and how high its arc rises. */
	static float FlightSeconds(float Distance);
	static float ArcHeight(float Distance);
	/** A stone leaves From for To. bReal: it does its damage where it lands (the host's; the joining game's are shown only).
	 *  Fire: the bucket's flame (LightFire's handle), which the shot takes with it. */
	/** bForce: an attack-ground shot: its blast spares its own side's troops whatever vl.Catapult.FriendlyFire says
	 *  (no friendly fire, the owner 2026-12-11; a building of its side never takes a stone). */
	void Launch(AVLKing* By, const FVector& From, const FVector& To, bool bReal, int32 Fire = 0, bool bForce = false);
	/** The same for a catapult tower's engine: the shot is Team's and its blows are Credit's (the tower: who is struck
	 *  answers it as he answers a watch tower's arrow); Seen: the engine (hidden in the fog, so is its shot at first).
	 *  It never hurts Team's own troops, whatever vl.Catapult.FriendlyFire says.
	 *  Big > 1: the tower's boulder (SM_CatTower_Boulder), its fire, trail, blast and light that many times the
	 *  catapult shot's, its blast VLRules::CatTowerSplash / CatTowerCore wide. */
	void LaunchFor(AActor* Credit, int32 Team, AVLKing* Seen, const FVector& From, const FVector& To, bool bReal, int32 Fire, float Damage, float BuildingScale, float Big = 1.f, bool bForce = false);
	/** Every finished catapult tower has its engine, in each game of a match (called from Tick, twice a second). */
	void TendEngines();
	int32 NumEngines() const { return Engines.Num(); }

	// ---- THE FIRE (the owner, 2026-12-09: "it should send flaming projectiles ... use niagara fluids for this").
	// A burning shot's flame is a small Niagara Fluids gas simulation (/Game/FX/catapult/NS_Cat_FluidFire: the engine's
	// moving-grid fire, 48 cells, a 2 x 2 x 4 m grid that goes with the shot), and its blast another (NS_Cat_FluidBlast:
	// the engine's gas explosion, 64 cells: a fireball and the smoke that rolls off it, vl.Catapult.BlastSeconds).
	// Their size is the component's scale (vl.Catapult.FireScale, vl.Catapult.BlastScale); their smoke is drawn thin
	// (vl.Catapult.Smoke -> User.Smoke) and one put out is faded (User.Smoke, User.Flame), never cut. Tools/fx/build_catapult_fx.py makes them.
	// A grid simulation costs GPU time whatever it shows, so they are budgeted here:
	//   vl.Catapult.Fluids          fluid simulations alive at once, flames and blasts together (5; 3 / 0 on Medium / Low)
	//   vl.Catapult.FluidDistance   none farther than this from the camera (cm, 14000)
	// Over the cap or beyond that distance a flame is the library's flipbook sprites (NS_Cat_Flame) and a blast a
	// burst of them (NS_Cat_Blast); nothing at all beyond vl.Catapult.FxDistance (45000). Every shot in the air leaves
	// a thin trail of smoke and embers (NS_Cat_Trail, sprites). A blast has one small warm light for under a second
	// (UVLFX::AddFireLight) and leaves a little fire for three (the library's NS_Fire_Small; vl.Catapult.Burn seconds).
	// None of it is replicated: each game lights what its own copy of the catapults does.
	/** A flame at a point. Returns its handle (0: none shown). */
	/** Big: its size against a catapult shot's flame. bLite: sprites whatever the fluid budget says (a flame that burns on and on). */
	int32 LightFire(const FVector& At, float Big = 1.f, bool bLite = false);
	void MoveFire(int32 Handle, const FVector& At, bool bShown);
	/** Puts it out; the handle is cleared. */
	void SnuffFire(int32& Handle);
	int32 NumFluids() const;
	int32 NumFires() const { return Fires.Num(); }
	int32 FluidShown = 0, LiteShown = 0;        // since the map opened (vl.Catapult)
	/** The blast at a point, now (Launch's landing; tests). Returns the damage done in all. */
	/** bSpareFriends: its own side's troops take nothing (a tower's shot, an attack-ground shot). Only a foe's building
	 *  takes the stone, never its own side's. */
	float Land(const FVector& At, AVLKing* By, int32 Team, float Damage, float BuildingScale, bool bReal, AActor* Credit = nullptr, bool bSpareFriends = false, float Big = 1.f);
	int32 NumInFlight() const { return Shots.Num(); }

	// ---- THE SHOT BREAKS APART (the owner, 2026-12-10: "The meteor ball that comes out of that tower ... should break
	// apart into red fire dust or something when it collides with a building or whatever it collides with"). Where a
	// burning shot lands, on a building, the ground, a wall, a ship or among troops (Land, in each game of a match;
	// it is the look only: the blast's damage and what catches fire are as before), the catapult's shot as the tower's:
	//   the pieces     the ball is gone and its burning pieces fly: blocky lumps of the pitch-black stone with coals
	//                  glowing on them (/Game/Units/CatapultTower/SM_CatTower_Frag1..5: Tools/units/catapult_tower_engine.py;
	//                  a catapult's smaller shot throws fewer and smaller), out and up from the point and on along the
	//                  shot's way, tumbling; they strike the ground, a roof or a wall, bounce, lie a moment and burn
	//                  away. The biggest carry a flame (NS_Cat_Flame); on the second-generation maps fire streams off
	//                  all of them into the fireball's blaze. They are moved here, a trace a frame each (no physics
	//                  bodies, no budget of the buildings'): at most vl.Catapult.Shards alive (48), each for about
	//                  vl.Catapult.ShardSeconds (2.6)
	//   the fire dust  NS_Cat_Shatter (the catapult's: NS_Cat_ShatterSmall; Tools/fx/build_catapult_fx.py): glowing
	//                  red-orange dust that blooms and rolls out low, cinders (small glowing cubes) and sparks thrown
	//                  with it, then dark smoke rising off it and embers drifting. On the second-generation maps
	//                  FluidNinja's dust of the blow is the fire's red too and rolls with it (UVLNinja::FireDust),
	//                  under the fireball that was there before
	//   the flash      one bright light for half a second, the fluid fires' warm amber (1, 0.66, 0.36: vl.DN.Set
	//                  FluidFireG | FluidFireB), strong enough to light the ground and the walls round the blow by
	//                  day (vl.Catapult.Flash scales it; 0: none)
	// vl.Catapult.Shatter 0: none of it (the look of before). Console: vl.Catapult land X Y Z [big]
	/** The burst at a point (Land calls it). Way: the way the shot was going (zero: straight down). */
	void Shatter(const FVector& At, const FVector& Normal, const FVector& Way, float Big);
	/** A shot lands at a point, seen only (no damage): the whole blast as a tower's (Big > 1) or a catapult's (tests). */
	void LandSeen(const FVector& At, float Big, const FVector& Way = FVector::ZeroVector);
	int32 NumShards() const { return Shards.Num(); }
	int32 Shattered = 0, ShardsThrown = 0;      // since the map opened (vl.Catapult)
	/** For the HUD and the tests: the last blast (where, when, how many units and buildings it hurt). */
	struct FBlast
	{
		FVector At = FVector::ZeroVector;
		double Time = -100.0;
		int32 Units = 0;
		int32 Friends = 0;
		int32 Buildings = 0;
		float Damage = 0.f;
	};
	const FBlast& LastBlast() const { return Blast; }

private:
	struct FShot
	{
		FVector From = FVector::ZeroVector;
		FVector To = FVector::ZeroVector;
		float Time = 0.f;
		float Flight = 1.f;
		float Apex = 500.f;
		TWeakObjectPtr<AVLKing> By;
		int32 Team = 0;
		float Damage = 0.f;
		float BuildingScale = 1.f;
		bool bReal = false;
		FVector SpinAxis = FVector::RightVector;
		float SpinRate = 200.f;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		int32 Fire = 0;
		TWeakObjectPtr<UNiagaraComponent> Trail;
		TWeakObjectPtr<AActor> Credit;      // a tower's shot: the tower
		bool bSpareFriends = false;
		float Big = 1.f;                    // the tower's boulder: its size against a catapult's shot
	};
	TArray<FShot> Shots;
	TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<AVLKing>> Engines;      // the catapult towers' engines, by tower
	float EngineClock = 0.f;
	FBlast Blast;
	void Puff(const FVector& At, int32 Count, float Scale);

	enum { FxFluidFire, FxFluidBlast, FxFlame, FxBlast, FxTrail, FxSparks, FxShatter, FxShatterSmall, FxCount };
	struct FFire
	{
		int32 Handle = 0;
		TWeakObjectPtr<UNiagaraComponent> Comp;
		bool bFluid = false;
		float Big = 1.f;
		float Dying = -1.f;         // seconds since it was put out; < 0: burning
	};
	struct FAfter
	{
		int32 Light = 0;            // the blast's light (UVLFX)
		float LightLeft = 0.f;
		TWeakObjectPtr<UNiagaraComponent> Burn;     // the little fire it leaves (UVLFX's loop)
		float BurnLeft = 0.f;
	};
	UNiagaraSystem* Fx(int32 Which);
	UNiagaraComponent* Spawn(int32 Which, const FVector& At, bool bAutoDestroy, float Scale = 1.f);
	/** May another fluid simulation start at this point? */
	bool FluidAllowed(const FVector& At) const;
	/** The blast's fire, seen: the fireball, the sparks, the light, the little fire left behind. */
	void Fireball(const FVector& At, float Big = 1.f);
	TArray<FFire> Fires;
	TArray<FAfter> Afters;
	struct FBlastFx
	{
		TWeakObjectPtr<UNiagaraComponent> Comp;
		float Age = 0.f;
	};
	TArray<FBlastFx> Blasts;
	/** A burning piece of a shot that broke apart (Shatter). */
	struct FShard
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FVector At = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FQuat Turn = FQuat::Identity;
		FVector SpinAxis = FVector::RightVector;
		float SpinRate = 300.f;         // degrees a second
		float Age = 0.f;
		float Life = 2.6f;
		float Scale = 1.f;
		float Radius = 20.f;            // cm: how far its middle stays off what it strikes
		int32 Bounces = 0;
		bool bRest = false;
		int32 Flame = 0;                // the flame it carries (a fire's handle; the biggest pieces)
	};
	TArray<FShard> Shards;
	void TickShards(float DeltaSeconds);
	/** A flame of sprites that goes with a piece (LightFire without the glow at the arm). */
	int32 LightPiece(const FVector& At, float Big);
	/** The blow's flash: a lamp of its own for each of the last few blows. */
	struct FFlash
	{
		TWeakObjectPtr<UPointLightComponent> Lamp;
		float Age = 0.f;
		float Peak = 0.f;
	};
	TArray<FFlash> Flashes;
	void Flash(const FVector& At, float Big);
	void NeedHolder();
	FVector ShotWay = FVector::ZeroVector;      // the way the shot that is landing was going (Tick sets it for Land)
	int32 NextFire = 1;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> FxSystems[FxCount];
	bool bFxLooked[FxCount] = {};

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;
	UPROPERTY(Transient)
	TObjectPtr<UVLFootDust> Dust;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> StoneMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> BoulderMesh;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> ShardMeshes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FreeShards;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPointLightComponent>> FreeFlashes;
	bool bShardsLooked = false;
	float DustUntil = 0.f;
	bool bMeshLooked = false;
	bool bWarmedFluidBlast = false;
	TWeakObjectPtr<UNiagaraComponent> WarmFluidComp;
	float WarmFluidLeft = 0.f;
};
