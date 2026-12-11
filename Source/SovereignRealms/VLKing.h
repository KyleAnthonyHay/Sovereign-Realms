#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InstanceDataTypes.h"
#include "VLCameraGround.h"
#include "VLNet.h"
#include "VLKing.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UPrimitiveComponent;
class UVLCharacterData;
class ACameraActor;
class UMaterialInstanceDynamic;
class UVLFootDust;
class UVLSwordsmanCombat;
class UVLArcherCombat;
class UVLSpy;
class UVLTorch;
class UVLCatapultCombat;
namespace VLRules { struct FTroop; }

/** A unit's kind (AVLKing::UnitKind) as a number: no string compares in the battle's loops (B: UVLBattle's registry). */
enum class EVLUnitKind : uint8
{
	King,
	Swordsman,
	Archer,
	Spy,
	Builder,
	Other,          // any other name: fights by a swordsman's rules, as VLRules::Troop(name) has it
	Jonathan,       // the archer prince, the second hero (an AVLTroop with a bow and rules of his own: VLRules::Jonathan*)
	Catapult,       // the siege engine (an AVLTroop on wheels; VLCatapult.*, VLRules::Catapult*). (After Jonathan: the
	                // numbers before it keep their meaning in the match's books, FVLKingdom::RecruitedKind.)
	Unknown = 0xFF  // not looked up yet
};

/** What a foot comes down on: which set of step sounds plays (S_Step_<Surface>_<n>). */
UENUM()
enum class EVLStepSurface : uint8
{
	Dirt,       // grass, earth, farm soil, the yards
	Cement,     // stone, cobble, gravel, the castle steps, the plaza
	Wood,       // the bridge, the dock, planks, decks, the tower's lookout
	Carpet      // soft: the shuffle of marching troops (AVLGameMode)
};

/** How a unit reacts to foes it was not told to fight (the main game's ESRStance; per platoon, G cycles it). */
UENUM()
enum class EVLStance : uint8
{
	Aggressive,     // goes for any foe in its sight, and chases it
	Defensive,      // the owner's Guard: goes for foes in its sight within its view distance of its post (UVLBattle::GuardRadius), then back
	Hold            // "Hold ground" (the owner, 2026-12-09): a unit that shoots stays put and shoots only what is in reach;
	                // a blade guards half its view round its post (VLRules::HoldGuardShare), then steps back (AVLKing::IsHoldGuard)
};

/** The recorded steps of one surface, and which was played last (never the same twice running). */
USTRUCT()
struct FVLStepSet
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<class USoundBase>> Sounds;
	int32 Last = -1;
	bool bLoaded = false;

	/** /Game/Voxel/Audio/S_Step_<Surface>_1.. (loaded at the first call), one picked at random; null if none. */
	class USoundBase* Pick(EVLStepSurface Surface, int32* OutIndex = nullptr);
};

/**
 * King David, and the two ways of playing the sandbox.
 *
 * HERO: the camera follows him at the diorama angle. WASD / left stick walk (relative to the view), Shift runs, Space
 * jumps, F draws or sheathes the sword, left click attacks (drawing first if need be): the training dummies take the blows.
 * OVERVIEW: a bird's-eye camera that pans freely with WASD. Left click selects the king or a building (click the
 * ground to deselect); with the king selected a right click sends him there, and Enter or a double click takes control.
 * Both: wheel zooms (the view steepens as it pulls back), Q / E or a right-button drag turn the view, R turns it back,
 * Tab switches between the two, C shows the postcard view, Esc the menu.
 *
 * He is a voxel figure of rigid parts, jointed like a wooden toy (waist, neck, shoulders, elbows, the sword hand's
 * wrist, hips, knees) and posed in code each frame (Animate): a gait whose feet are placed by a two-bone solver, a jump
 * with its own airborne pose and a sprung landing, a whole-body sword swing through four key poses, and a cape of hinged
 * panels swung as cloth (UpdateCape). Being hurt (ReceiveDamage) flashes him white and holds his pose for a moment
 * while the game carries on. Where a tree or a building hides him his silhouette shows through (custom depth +
 * M_Silhouette).
 */
UCLASS()
class SOVEREIGNREALMS_API AVLKing : public ACharacter
{
	GENERATED_BODY()

public:
	AVLKing(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());   // (its movement component: UVLWadeMovement, a UVLMovement)

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void SetActorHiddenInGame(bool bNewHidden) override;

	// ---- multiplayer (VLNet.h, VLKingNet.cpp). A unit replicates: where it is (the engine's replicated movement), its
	// side, health, death, stance, its sword's swings and its bow. In the joining player's game every unit but the
	// farms' hands is a COPY of one the host runs (IsNetCopy): it is shown and animated there, and none of its rules
	// run (no orders, no fights, no damage). In a single-player game nothing here does anything.
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker) override;
	/** The joining player's game: this unit is now the one its player plays (its camera, its view). */
	virtual void PawnClientRestart() override;
	/** A copy, in the joining player's game, of a unit the host runs. */
	bool IsNetCopy() const { return GetLocalRole() != ROLE_Authority; }
	/** The host's side: the joining player plays this unit (its movement comes from that game). */
	bool IsRemotelyPlayed() const;
	/** The host's side: the joining player's game says which view its unit is played in (the overview: it takes orders
	 *  and fights by itself, as the host's own does). */
	void NetSetHero(bool bHero) { bHeroMode = bHero; }
	/** The joining game: TakeControlOf another of its player's own units. Its view is handed to it here, the host
	 *  moves the possession (ServerTakeControl), and the unit's PawnClientRestart takes the controls once it arrives. */
	void NetAskControlOf(AVLKing* Unit);
	/** The host: where the overview looks when the unit the player plays falls: its side's castle (none: the king,
	 *  else where it fell). */
	FVector CastleViewPoint() const;
	/** The player whose unit fell (this, the unit now in hand, the king carrying the overview): first person ends, and
	 *  the overview opens over At with nobody played. On the host for a joining player: sent to that game
	 *  (AVLPlayerController::ClientShowCastle; bKeepView: it fell in the overview, and that game keeps its own view). */
	void ShowCastle(const FVector& At, bool bKeepView = false);
	/** Either side: the walk it is on ended on the other machine (no word of it is sent back). */
	void NetFinishOrder(bool bArrived, bool bStopped);
	/** Its swing as the other game sees it: a counter (bits 2..7) and the swing's kind (bits 0..1). */
	UPROPERTY(ReplicatedUsing = OnRep_NetSwing)
	uint8 NetSwing = 0;
	/** Its bow (UVLArcherCombat fills and reads these): bit 0 drawing or held, bit 1 the bow up, bits 2..4 the shot's
	 *  phase, bit 5 a quick shot; what it aims at (a unit or a level's actor), else the point. */
	UPROPERTY(ReplicatedUsing = OnRep_NetBow)
	uint8 NetBow = 0;
	UFUNCTION()
	void OnRep_NetBow();
	UPROPERTY(Replicated)
	TObjectPtr<AActor> NetBowTarget = nullptr;
	UPROPERTY(Replicated)
	FVector_NetQuantize NetBowAim;
	/** bit 0 on an order, bit 1 at a run, bit 2 its sword drawn, bit 3 a hold order, bit 4 a Builder at its work */
	UPROPERTY(ReplicatedUsing = OnRep_NetFlags)
	uint8 NetFlags = 0;
	/** The tower whose lookout it stands on (the battle's number for it), or 0. */
	UPROPERTY(ReplicatedUsing = OnRep_NetGarrison)
	int32 NetGarrison = 0;
	/** The host: a recruit of the joining player's joins that player's platoon (0..5; -1 none): its game puts it in
	 *  it when it comes (UVLCommand::NetTickGuard there). */
	UPROPERTY(Replicated)
	int8 NetPlatoon = -1;
	bool bNetPlatoonTaken = false;      // (the joining game: put in it)
	/** What it is doing, for its player's screen: a unit of the joining player's only (the host fills it before each
	 *  update: UVLCommand::NetFillOrders; the joining game's UVLCommand and HUD read it). */
	UPROPERTY(ReplicatedUsing = OnRep_NetOrders)
	FVLNetUnitOrders NetOrders;
	UFUNCTION()
	void OnRep_NetOrders();
	UFUNCTION()
	void OnRep_NetSwing();
	UFUNCTION()
	void OnRep_NetFlags();
	UFUNCTION()
	void OnRep_NetGarrison();
	UFUNCTION()
	void OnRep_Team();
	UFUNCTION()
	void OnRep_Health(float Old);
	UFUNCTION()
	void OnRep_Dead();
	/** The white flash and the held pose of a blow that landed (ReceiveDamage; a copy: when its health drops). */
	void ShowHurt();
	/** A copy's figure against its capsule: the capsule jumps to each of the host's updates, the figure is eased
	 *  there (the movement component's own smoothing offset, and the turn). */
	void NetEase(float Dt, FVector& OutShift, FQuat& OutTurn);
	/** The joining game: at its work (a Builder's hammer), as the host says. */
	bool IsNetWorking() const { return IsNetCopy() && (NetFlags & 16) != 0; }
	bool IsNetOnOrder() const { return (NetFlags & 1) != 0; }
	/** (wakes its movement component if it was asleep: UpdateMovementSleep) */
	virtual void AddMovementInput(FVector WorldDirection, float ScaleValue = 1.0f, bool bForce = false) override;
	virtual void UnPossessed() override;

	/** Walks there by himself (vl.Walk, or an order from the overview), until the player takes the controls: by a
	 *  route round whatever is in the way (UVLGrid), not in a straight line. */
	void WalkTo(const FVector2D& Target, bool bRun);
	/** An order: visit these points in turn (corners of a route, the last one where it stands at the end). */
	void FollowPath(const TArray<FVector>& Points, bool bRun);
	/** Drops the order it is on (it stops where it is). */
	void StopOrder();
	bool HasOrder() const { return bAutoWalk; }
	/**
	 * (2026-12-09, the owner: "if we try to move a troop and it doesn't move, teleport it back to where it was before
	 * it got to that XY", VLKingStuck.cpp) Back now to the latest place of its trail (the walkable ground it stood on
	 * lately, every metre or so) at least MinBack cm from where it stands, clear of buildings and walls; on an order,
	 * its route planned afresh from there. Why: for the log. False: no such place (it stays). The stuck watch calls it
	 * by itself (vl.Stuck.*), the dev tools' Unstick (vl.Dev.Unstick, F8) on the selection. The host's (authority) only.
	 */
	bool UnstickNow(float MinBack, const TCHAR* Why);
	const TArray<FVector>& GetWaypoints() const { return Waypoints; }
	/** The point of the ground under it. */
	FVector GetFeet() const;
	/**
	 * (2026-12-09, wading on the second-generation maps: VLWading.h, UVLGrid::GetWadeMax) How deep its feet stand in
	 * water, cm: 0 on dry ground, aboard a ship, on a bridge, and on every map without wading. Kept up to date every
	 * frame on every machine (the host's units and a joining game's copies alike, from where the unit is: nothing is
	 * sent), so the looks may read it (the ripples and splashes round a wader: with GetVelocity() for "moving").
	 */
	float GetWadeDepth() const { return WadeDepth; }
	bool IsWading() const { return WadeDepth > 15.f; }
	/** What its walking speed is multiplied by where it stands (1 out of the water; UVLWadeMovement::GetMaxSpeed). */
	float GetWadePace() const;
	/** (2026-12-10, walking the beach as in the FluidNinja demo: "no sudden walls or stops") The share of its pace a
	 *  PLAYED unit keeps as it wades out towards water too deep to wade (the way it is pushed: Way): 1 anywhere else and
	 *  for every unit nobody plays; falling over the last metre and a half of the shallows to a tenth, so the hero comes
	 *  to a stand in the deepening water and does not run into the wall nobody sees at full pace. Back towards the
	 *  shore, or along it, 1 at once. Worked out from where the unit is and the way it is pushed, the same on the host
	 *  and in the joining player's game (UVLWadeMovement::GetMaxSpeed). vl.Wade.Shelf 0: 1 always. */
	float GetShelfPace(const FVector& Way) const;
	/** An archer: stands behind the melee in a formation, and can man the watch tower. */
	bool IsRanged() const { const EVLUnitKind K = KindId(); return K == EVLUnitKind::Archer || K == EVLUnitKind::Jonathan || K == EVLUnitKind::Spy; }     // (the Spy: its weak bow, VLRules::Spy*)
	/** Can the player take control of it (play it in POV)? Only the heroes, King David and Jonathan, and the Spy (the
	 *  owner, 2026-12-01: "reserve POV mode for heroes and the spy"); troops are commanded from the overview. */
	bool CanBePlayed() const { const EVLUnitKind K = KindId(); return !IsTroop() || K == EVLUnitKind::King || K == EVLUnitKind::Jonathan || K == EVLUnitKind::Spy; }
	/** The catapult: a machine, not a man (no bow, no blade: UVLCatapultCombat throws its stones; it never closes
	 *  with a foe, mans no tower, boards no ship, and stands at the back of a formation). */
	bool IsSiege() const { return KindId() == EVLUnitKind::Catapult; }
	/**
	 * (2026-12-09) Does its jump clear the path grid's hops (UVLGrid::HopHeight, a ledge of two blocks), so its routes
	 * may go up and down them? From its own jump (JumpZVelocity, its gravity): every troop (1.12 m) and hero (1.21 m),
	 * the builders and farmhands too; never the catapult (it does not jump). Its routes are then planned with hops, and
	 * on its way it jumps up each ledge it comes to (AutoSteer); one that cannot is given a way round on foot.
	 */
	bool CanHop() const;
	/** Jonathan, the archer prince: a troop in the code (ordered, selected and taken over as one), a hero in the game. */
	bool IsJonathan() const { return KindId() == EVLUnitKind::Jonathan; }
	/** A hero, King David or Jonathan: only the heroes command other troops (the owner, 2026-12-07: a played troop or
	 *  the Spy calls and orders nobody: no command mode, no follow me, no guard, no platoon of its own to lead). */
	bool IsHero() const { return !IsTroop() || IsJonathan(); }
	const FString& GetKind() const { return UnitKind; }
	void SetKind(const FString& InKind) { UnitKind = InKind; CachedKind = EVLUnitKind::Unknown; CachedRules = nullptr; }
	// ---- B: unit caches (UVLBattle's registry; CacheKind is in VLBattle.cpp). UnitKind as a number and its rules,
	// looked up once (SetKind is the only writer of UnitKind after construction); the combat components the unit has,
	// kept by their own For() helpers (CompLooked: bit 0 sword, 1 bow, 2 spy = looked for already).
	EVLUnitKind KindId() const { if (CachedKind == EVLUnitKind::Unknown) { CacheKind(); } return CachedKind; }
	const VLRules::FTroop& KindRules() const { if (!CachedRules) { CacheKind(); } return *CachedRules; }
	void CacheKind() const;
	mutable EVLUnitKind CachedKind = EVLUnitKind::Unknown;
	mutable const VLRules::FTroop* CachedRules = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UVLSwordsmanCombat> SwordCombat;
	UPROPERTY(Transient)
	TObjectPtr<UVLArcherCombat> BowCombat;
	UPROPERTY(Transient)
	TObjectPtr<UVLSpy> SpyComp;
	UPROPERTY(Transient)
	TObjectPtr<UVLTorch> TorchComp;                 // its torch or belt lantern, once it has needed one (VLTorch.h)
	UPROPERTY(Transient)
	TObjectPtr<UVLCatapultCombat> SiegeCombat;      // (CompLooked bit 3)
	uint8 CompLooked = 0;
	bool IsGarrisoned() const { return GarrisonIn.IsValid(); }
	/** Its movement component ticking again (true), or put to sleep (false: only for a unit that stands where it is
	 *  put and never walks, as on a tower's lookout: UpdateMovementSleep). Waking one that is awake does nothing. */
	void SetMovementAwake(bool bAwake);
	bool IsMovementAsleep() const { return bMoveAsleep; }
	/** True while swinging, guarding, hurt-flashing, or actively engaged in sword/bow/siege combat (camera-independent simulation guard). */
	bool IsInActiveCombat() const;
	/** Projected height (in 1080p-normalized pixels) of a figure at At in this machine's local camera view (FOV-aware),
	 *  optionally returning the screen-center gaze multiplier (1.55 near crosshair -> 0.60 at edges, 0.45 offscreen). Returns < 0 if no valid view. */
	static float LocalViewRefPx(const UWorld* World, const FVector& At, float HeightCm = 170.f, float* OutGazeBoost = nullptr, bool* bOutInView = nullptr);
	/** The tower whose lookout it stands on, and the one it is walking to (UVLCommand keeps both). */
	TWeakObjectPtr<AActor> GarrisonIn;
	TWeakObjectPtr<AActor> PendingGarrison;
	/** The box being dragged in the overview (viewport points), if any. */
	bool GetSelectionBox(FVector2D& A, FVector2D& B) const { A = PressPos; B = DragPos; return bBoxing; }
	void SetOrbit(float Yaw, float Pitch, float Distance);
	/** The follow camera trails him a little (on by default); off, he stays dead centre (for motion previews). */
	void SetCameraLag(bool bLag);
	/** As if W/S (Forward) and D/A (Right) were held for a while: for testing (vl.Move). */
	void TestInput(float Forward, float Right, float Seconds, bool bRun = false) { TestMove = FVector2D(Forward, Right); TestMoveTime = Seconds; bTestRun = bRun; }
	/** 0 hero camera, 1 postcard camera, 2 free camera, 3 overview camera. */
	void SetView(int32 Mode, float Blend = 0.6f);
	void SetFreeCamera(const FVector& Location, const FRotator& Rotation, float FOV);
	void SetHeroMode(bool bHero, float Blend = 0.7f);
	/** The overview, over a point (vl.Look). Zoom < 0 and Yaw = max keep what they are. */
	void LookAt(const FVector& Point, float InZoom, float InYaw);
	void SetArmed(bool bDrawn) { bArmed = bDrawn; }
	/** One swing. In the battle stance each further call is the next of the combo: side slash, diagonal cut, rising cut. */
	void Attack(int32 Kind = -1);

	/** Confirmed damage: he flashes white (HitFlashSeconds) and his pose holds still for HitPauseSeconds. Only what is
	 *  seen pauses: input, movement, gravity, collision and the swing's own timing carry on, nothing is cancelled, and
	 *  the pose then catches up with the game. Amounts of zero or less do nothing. */
	UFUNCTION(BlueprintCallable, Category = "Voxel")
	void ReceiveDamage(float Amount, AActor* From = nullptr);

	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	float GetHealth() const { return Health; }
	float GetHealthFrac() const { return MaxHealth > 0.f ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f; }

	// ---- the battle (UVLBattle): its side, how it fights on its own, and its death
	/** 0 the player's, 1 the enemy's. */
	UPROPERTY(EditAnywhere, ReplicatedUsing = OnRep_Team, Category = "Voxel|Battle")
	int32 Team = 0;
	/** The look of its side: the custom-depth stencil (1 the player's, whose units show through trees and buildings in
	 *  M_Silhouette; 2 the enemy's, never shown) and the enemy's red cloth (the "_Enemy" materials). Call after
	 *  changing Team on a unit that is already built. */
	void RefreshSilhouette();
	/** A part of a figure that is not a unit (the castle corners' archers) in a side's look: the enemy's red cloth, never
	 *  outlined through walls. */
	static void ApplyPartLook(UStaticMeshComponent* Mesh, int32 InTeam);
	UPROPERTY(EditAnywhere, Replicated, Category = "Voxel|Battle")
	EVLStance Stance = EVLStance::Aggressive;
	/** On a move it fights what it meets (the commander's orders); a plain move ignores foes. */
	bool bAttackMove = false;
	/** ON ITS COMMANDER'S PLAIN MOVE (the owner, 2026-12-09: "if i tell a troop to go south ... it keeps turning around"):
	 *  set by UVLCommand::OrderMove for a move given as an order (the player's, the commander's, dev control's, the
	 *  joining player's through the host, a chain's walk item), not one a unit takes of its own accord (a walk back to
	 *  its post, an archer's walk into range, a follower's or a guard's step). While it is on that walk it obeys it:
	 *  nothing that strikes it, no friend's call, no foe in sight takes it off its way; an archer shoots as she walks
	 *  (UVLArcherCombat::SetMoveTarget). Arrival or any other order ends it (UVLBattle::IsObeyingMove). */
	bool bMoveOrder = false;
	/** The attack it is on was its own idea (a foe in its sight), not an order: it lets go by its stance. */
	bool bAutoAttack = false;
	/** At a castle's walls on its commander's order (a siege): only a foe at its side (or one that struck it) draws it
	 *  off the walls, not every troop within its reach (UVLBattle::TickAutoCombat). Cleared by its next order. */
	bool bSiege = false;
	/** H (UVLCommand::OrderHold): it holds its ground (as the Hold stance) until its next order. */
	bool bHoldOrder = false;
	/** HOLD GROUND (the owner, 2026-12-09): the Hold stance, or a hold order. What it means depends on the unit:
	 *  - IsHolding, a unit that shoots (an archer, Jonathan, the Spy, a catapult): it stays where it stands and shoots
	 *    only what is already in its reach;
	 *  - IsHoldGuard, a blade (a swordsman, King David): as the Guard stance, with an area of half its view round its
	 *    post (VLRules::HoldGuardShare of UVLBattle::GuardRadius): it goes for foes inside that, then back to its post. */
	bool IsHoldStance() const { return bHoldOrder || Stance == EVLStance::Hold; }
	bool IsHolding() const { return IsHoldStance() && (IsRanged() || IsSiege()); }
	bool IsHoldGuard() const { return IsHoldStance() && !IsRanged() && !IsSiege(); }
	/** March together (UVLCommand::UpdateMarchPace): its speed on its order (cm/s, never over its run; 0 = its own pace). */
	float PaceCap = 0.f;
	/** The march it walks with (UVLCommand::OrderMove gives every group order that marches together one; 0 = none,
	 *  its own pace). Any walk not given as a march (FollowPath: a chase, a Builder's errand) clears it; the legs of
	 *  its pathway keep it. */
	int32 MarchId = 0;
	/** On its order at a run. */
	bool IsAutoRunning() const { return bAutoRun; }
	/** A figure of the scenery (AVLFarmer: the farm's hands): no side (Team Neutral), not in the battle's registry,
	 *  never selected, ordered, struck or shown through walls. Set in the constructor. */
	bool bAmbient = false;
	/** One of a watch tower's own archers (UVLBattle::TickTowerGuards): it stands on the tower's lookout and shoots
	 *  from it, takes no housing and is not counted in the army, cannot be selected or ordered, and goes with its
	 *  tower. Set when it is spawned. */
	UPROPERTY(Replicated)
	bool bTowerGuard = false;
	/** Where it took up the fight (a defensive unit goes back there). */
	FVector Post = FVector::ZeroVector;
	/** (2026-12-10, back into formation after a fight: UVLCommand::HoldsFormation) Standing at the end of its walk with no
	 *  fight on, it turns to face ArriveYaw (the formation's way), then forgets it. A new walk (FollowPath) drops it. */
	bool bArriveTurn = false;
	float ArriveYaw = 0.f;
	/** When it was last in a fight of its own accord (UVLBattle::TickAutoCombat): a fight it takes up soon after keeps
	 *  the post it had, so one foe after another does not lead it ever further away. */
	double LastAutoFightTime = -100.0;
	TWeakObjectPtr<AActor> LastStruckBy;
	double LastStruckTime = -100.0;
	double LastHurtTime = -100.0;
	bool IsAlive() const { return !bDead; }
	bool IsDead() const { return bDead; }
	/** Where its figure is drawn this frame: the capsule's place, or a little behind it while it is drawn between the
	 *  steps of a movement that steps 30 times a second (vl.Opt.Smooth). For what is drawn over it (pips, bars, tags);
	 *  the game itself (selection, hits, the grid) uses GetActorLocation. */
	FVector GetDrawnLocation() const { return bDrawnOff ? SmoothLoc : GetActorLocation(); }
	/** Health 0: it falls (and, a troop, is gone CorpseSeconds later; the king rises again at his castle). */
	void Die();
	/** The king, back on his feet at a point with full health. */
	void Revive(const FVector& Feet);
	void HealFull() { Health = MaxHealth; }
	/** Health back, up to its most (the king's rest: UVLBattle::TickKingRest). */
	void Heal(float Amount) { Health = FMath::Min(MaxHealth, Health + FMath::Max(0.f, Amount)); }
	float DeadFor() const { return bDead ? DeadTime : 0.f; }
	/** Damage of one swing (split over its blows): the rules for its kind. */
	float SwingDamage() const;

	/** "king", a unit's name ("Swordsman 2"), the name of a selectable building ("Town Hall"), or anything else to
	 *  clear the selection (vl.Select). */
	void SelectByName(const FString& Name);

	/** Hands the player's controls to another unit (the king or a troop): it gets the hero camera, this one an AI
	 *  controller that walks it to orders. Enter / a double click in the overview, or vl.Control. */
	void TakeControlOf(AVLKing* Unit);

	/** A troop (AVLTroop): commanded from the overview, no footstep dust. The swordsman swings his sword as the king
	 *  does (it is always in his hand: nothing to draw); on orders through UVLSwordsmanCombat. */
	bool IsTroop() const { return bTroop; }
	const FString& GetDisplayName() const { return DisplayName; }
	void SetDisplayName(const FString& Name) { DisplayName = Name; }
	void SetCharacterData(const TSoftObjectPtr<UVLCharacterData>& InData) { Data = InData; }

	bool IsHeroMode() const { return bHeroMode; }
	bool IsWalkingTo() const { return bAutoWalk; }
	bool IsArmed() const { return bArmed; }
	/** In the middle of a swing. */
	bool IsSwinging() const { return AttackTime >= 0.f; }
	/** A swing asked for or under way whose blow(s) have not all landed yet (its follow-through does not count): the
	 *  attack UVLSwordsmanCombat finishes before it takes up a new target. */
	bool IsSwingCommitted() const;
	/** For the bar under the crosshair (AVLHUD::DrawHeroBits), the sword's answer to UVLArcherCombat::GetDrawState:
	 *  OutFill 0..1 of the way from a swing's start to the moment the next click swings at once (its ChainAt; a click
	 *  before then is queued and follows on); bOutReady from then on, and for a moment after the swing. False: no
	 *  swing on or just over (or no sword). It only reads the swing's clock. */
	bool GetSwingCooldown(float& OutFill, bool& bOutReady) const;
	AActor* GetSelected() const { return Selected.Get(); }
	void SetSelected(AActor* InSelected) { Selected = InSelected; }
	FString GetSelectedName() const;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	TSoftObjectPtr<UVLCharacterData> Data;

	UPROPERTY(EditAnywhere, Replicated, Category = "Voxel")
	FString DisplayName = TEXT("King David");

	UPROPERTY(EditAnywhere, Category = "Voxel")
	bool bTroop = false;

	/** "King", "Swordsman", "Archer". */
	UPROPERTY(EditAnywhere, Replicated, Category = "Voxel")
	FString UnitKind = TEXT("King");

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float WalkSpeed = 420.f;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float RunSpeed = 760.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Damage")
	float MaxHealth = 100.f;

	/** How long his pose holds still when he is hurt (seconds; 0 = no pause). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Damage")
	float HitPauseSeconds = 0.07f;

	/** How long the white flash lasts: full for the first HitFlashHold of it, then fading. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Damage")
	float HitFlashSeconds = 0.16f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Damage")
	float HitFlashHold = 0.4f;

	/** How white the flash is at its height (0..1). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Damage")
	float HitFlashStrength = 0.92f;

	/** After the pause the pose runs this much faster than the game until it has caught up (0.5 = half as fast again). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Damage")
	float HitCatchUp = 0.5f;

	/** Landing: how far he sinks per cm/s of fall speed (0..1 of LandDepth), how deep at most (cm), how fast the knees
	 *  spring back (rad/s) and how damped (1 = no overshoot). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float LandImpulse = 0.036f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float LandDepth = 15.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float LandSpring = 13.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float LandDamping = 0.8f;

	/** Running: forward lean of the chest (degrees) and how far the elbows bend (degrees). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float RunLean = 21.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float RunElbow = 92.f;

	/** The cape. Trail: degrees it streams back per cm/s of speed. Inertia: degrees per cm/s2 of acceleration. Fall:
	 *  degrees it lifts per cm/s of falling. Stiffness (rad/s) at the top row and at the hem, Damping (1 = no swing
	 *  past rest), Flutter (degrees at a run), YawLag (how fast each row follows the turn of the one above, 1/s). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeTrail = 0.04f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeInertia = 0.007f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeFall = 0.03f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeStiffTop = 13.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeStiffHem = 8.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeDamping = 0.42f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeFlutter = 4.5f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Cape")
	float CapeYawLag = 16.f;

	/** Hero camera: distance (cm) and pitch (degrees) fully zoomed in and fully zoomed out. (The far end was 5200
	 *  at -38: it now runs 1.4 times further along the same curve, and a wheel step is 1 / 1.4 of what it was, so the
	 *  old range feels as it did.) */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float ArmNear = 650.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float ArmFar = 21900.f;       // (was 9500 at -45: 1.55 times further along the same curve, for the 416 m realm)

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float PitchNear = -20.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float PitchFar = -59.f;

	/** One notch of the mouse wheel, as a share of the whole zoom range (both views). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float ZoomStep = 0.032f;      // (0.05 / 1.55: a notch moves the camera as far as it did before the range grew)

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float CameraFOV = 40.f;

	/** Overview camera. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float OverviewNear = 2400.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float OverviewFar = 68000.f;        // (was 19500 at -46: 1.96 times further along the same curve; takes in most of the 416 m realm)

	/** A wheel notch in the overview, as a share of ZoomStep: its range was stretched more than the hero view's
	 *  (1.96 against 1.55), and a notch should still move the camera as far as it did. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float OverviewZoomStepScale = 0.79f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float OverviewPitchNear = -26.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float OverviewPitchFar = -65.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float OverviewFOV = 30.f;

	/** Camera angle, both views (as the main game's setting): 0 Classic (steep: the pitches above), 1 Low,
	 *  2 Battlefield (shallow). V or the Esc menu cycles it; it is saved in GameUserSettings. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	int32 CameraAngle = 0;

	float HeroPitch(float InZoom) const;
	float OverviewPitch(float InZoom) const;
	/** The overview's distance and focus for a zoom: the usual curve (OverviewNear .. OverviewFar on zoom squared), and
	 *  on a map whose ground is bigger than OverviewFar shows, the last quarter of the zoom goes on out to where the
	 *  whole map is in view at any yaw (WholeMapDistance), the focus drifting to the map's middle on the way (user
	 *  request 2026-11-23: the whole island of Realm and Realm v2 at the furthest zoom). */
	float OverviewDistance(float InZoom, FVector& InOutFocus) const;
	/** The distance at which the map's ground (UVLGrid's bounds) fits the overview's view at its furthest pitch, for
	 *  every yaw (0: no grid). Cached against the ground, the view's aspect, the FOV and the pitch. */
	float WholeMapDistance(FVector2D& OutCentre) const;
	void CycleCameraAngle();
	int32 GetCameraAngle() const { return CameraAngle; }
	static const TCHAR* CameraAngleName(int32 Angle);

	UPROPERTY(VisibleAnywhere, Category = "Voxel")
	TObjectPtr<USpringArmComponent> Boom;

	UPROPERTY(VisibleAnywhere, Category = "Voxel")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere, Category = "Voxel")
	TObjectPtr<USceneComponent> Figure;

	/** The dust his feet raise at a run, and when he lands or brakes hard (its own knobs: puffs per step, size,
	 *  lifetime, colour). Off: bFootDust. */
	UPROPERTY(VisibleAnywhere, Category = "Voxel")
	TObjectPtr<UVLFootDust> Dust;

	/** A swing (left click) turns him to face the pointer for FaceMouseHoldSeconds (WASD strafes meanwhile); then he
	 *  turns back to his way of walking. The King and played swordsmen (archers aim with their own component). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	bool bFaceMouseWhenArmed = true;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float FaceMouseHoldSeconds = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	float FaceMouseTurnRate = 900.f;

	float FaceMouseLeft = 0.f;
	float FaceYaw = 0.f;
	/** The yaw a swing faces: the crosshair's way while mouse-looking (to GetAimPoint, never back towards the
	 *  camera), else from him to where the mouse pointer meets the ground at his feet. */
	bool PointerYaw(APlayerController* PC, float& OutYaw) const;

	/** Hero view: the mouse looks round (X turns, Y tilts up and down; the pointer is hidden and a crosshair shows
	 *  where he aims). The overview, the postcard view and the menu show the pointer as before. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	bool bMouseLook = true;

	/** Mouse-look speed at 100% of the setting (75% = 0.9, the first speed tried). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float MouseLookSpeed = 1.2f;

	/** The player's setting (Esc menu / L): 25%..150%, saved. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float LookSpeedSetting = 0.5f;

	/** Fully zoomed out the mouse looks this much slower than fully zoomed in (a straight blend between). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float LookSpeedFar = 0.45f;

	void CycleLookSpeed();
	/** The settings slider (Mouse sensitivity): 0.1 .. 2.0, to every unit the player may take over; bSave writes it
	 *  to the user settings (on letting go of the slider, not every frame of a drag). */
	void SetLookSpeed(float Speed, bool bSave);

	/** Invert look (Esc menu / I): bit 1 left-right, bit 2 up-down; saved. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	int32 LookInvert = 0;

	void CycleLookInvert();
	int32 GetLookInvert() const { return LookInvert; }
	static const TCHAR* LookInvertName(int32 Invert);
	float GetLookSpeedSetting() const { return LookSpeedSetting; }
	float CaptureRetry = 0.f;


	/** Where the crosshair sits on the screen, from the top (0..1): aims land where its ray meets the world. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float CrosshairHeight = 0.36f;

	bool IsMouseLooking() const { return bMouseLookActive; }

	// ---- first person (V; the owner's request of 2026-12-07: VLKingFirstPerson.cpp). The hero view through the played
	// unit's own eyes: the camera at its eye height, the mouse looking round (pitch to +-FirstPersonPitchLimit), W A S D
	// walking relative to the view, the left click its usual blow. Its own body is hidden from that camera (its shadow
	// stays). A view model in the Minecraft manner (the owner, 2026-12-07) is drawn instead: his own big arm from
	// the lower right corner holding one thing upright, his figure's real meshes (the sword, the bow, the torch at
	// night, the Spy's glass); its own lens and depth (the engine's first-person primitives), so it never cuts into a
	// wall. Its swing, bob, sway and raising are its own (Minecraft's curves, on springs): the blow itself is the real one. V again puts back the camera the player had (the overview where it looked, or
	// the hero camera as it was); dying, the match ending, the title, Tab (to the overview) or taking another unit end
	// it. The camera alone is this game's own: nothing of it is replicated.
	bool IsFirstPersonView() const { return bFirstPerson; }
	/** V: first person on (the selected hero, else this unit; none alive: a toast) or off (the camera before it). */
	void ToggleFirstPerson();
	/** On: from the view as it is now (kept, to come back to). Off: bRestore puts that view back. */
	void SetFirstPerson(bool bOn, bool bRestore = true);
	/** (vl.FirstPerson look) turn the first-person view to this yaw and pitch. */
	void SetFirstPersonLook(float Yaw, float Pitch);
	/** (vl.FirstPerson) its state in the log: on or off, the blend, the eyes, the view model, both cameras. */
	void LogFirstPerson() const;
	/** Where the crosshair sits (0..1 from the top): the middle of the view in first person, else CrosshairHeight. */
	float CrosshairY() const { return bFirstPerson ? 0.5f : CrosshairHeight; }
	/** The hero camera's field of view (horizontal, as the camera takes it): CameraFOV, eased to FirstPersonFOV (a
	 *  vertical angle, Minecraft's "Normal" 70) in first person (the spyglass narrows it). */
	float HeroFOV() const;
	/** The horizontal angle that is this vertical one in the view as it is shaped now (16:9 when there is no view). */
	float HorizontalFOV(float VerticalDegrees) const;
	/** (vl.FirstPerson set ...) a number of the view model, for tuning it in a running game. */
	bool SetFirstPersonTune(const FString& Name, const FVector& Value);
	/** In the overview, V is Guard (OverviewCommands) when troops that can guard are selected; else it is first person. */
	bool VKeyGuards() const;

	/** Degrees, vertical (Minecraft's "Normal"): the Wide first-person lens. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonFOV = 70.f;

	/** Degrees, vertical: the Medium first-person lens (the setting "First-person view": about the hero camera's own,
	 *  none of the wide lens's stretch towards the edges). 0: the hero camera's own lens exactly (CameraFOV, which is
	 *  horizontal, as a vertical angle in the view's shape: about 23 degrees in 16:9). The view model keeps its own
	 *  lens (FirstPersonModelFOV) under either. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonMediumFOV = 56.f;

	/** The first-person lens the player chose (Settings, "First-person view": 0 Wide, 1 Medium; saved; the player's,
	 *  not a unit's). It applies at once, also in first person. */
	static int32 GetFirstPersonLens();
	static void SetFirstPersonLens(int32 Lens, bool bSave = true);
	static const TCHAR* FirstPersonLensName(int32 Lens);
	/** The first-person lens's vertical angle now: the chosen lens, and its widening at a run (as much of
	 *  FirstPersonRunFOV as the lens is of the Wide one). */
	float FirstPersonLensFOV() const;

	/** The wheel as a way in and out (the owner, 2026-12-07): in the hero view at its closest zoom, two notches further
	 *  in within FirstPersonWheelSeconds go to first person (as V); in first person two notches out go back to the hero
	 *  view at its closest zoom, behind him. The first notch at the limit only arms it. Not while a bow is drawn or
	 *  the spyglass is up. Notch: -1 in, +1 out. True: the wheel is used up (no zoom from it). */
	bool WheelToFirstPerson(int32 Notch);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonWheelSeconds = 0.35f;

	/** First person: how long the view model flashes white when he is hurt, and the least time between two flashes. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonFlashSeconds = 0.09f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonFlashGap = 0.15f;

	/** First person: as a bow is drawn (Jonathan's, the Spy's, a played archer's) the lens closes in this share of the
	 *  way to the hero view's own zoom (the hero camera's CameraFOV; full at full draw, eased back as the arrow leaves
	 *  or the draw is let down), the way the Spy's glass does (UVLSpy::ZoomFOV). 1: all the way (the owner,
	 *  2026-12-08; it was a fixed 0.8 of the lens). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonBowZoom = 1.f;

	/** That lens's timing (the owner, 2026-12-09: "faster, and a little bit sticky"; it followed the draw's own pull,
	 *  in slowly, out at every shot): seconds to close in from the moment a draw starts (a quick ease), seconds it stays
	 *  in after the shot or the draw let down (a new draw meanwhile keeps it in: shots in a row never pump it), and
	 *  seconds to open again after that. `vl.FirstPerson set bowzoomtime In Hold Out`. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonBowZoomIn = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonBowZoomHold = 1.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonBowZoomOut = 0.35f;

	/** The share of HeroFOV a bow drawn in first person narrows the lens to now (1: not narrowed; in the hero view
	 *  always 1). The Spy's glass takes the narrower of it and its own (UVLSpy), never the two multiplied. */
	float FirstPersonBowLens() const;

	/** Where this game's player, looking through his eyes with his bow up, sees an arrow leave it: his view model's
	 *  arrow rest, as a point of the world that the scene's lens shows where the view model's own lens draws it (the
	 *  camera's first-person field of view, its scale left out, so a full-size arrow can start there). False: not in
	 *  first person here, or no bow in view (the Spy's glass up). The arrow is launched from there (UVLArcherCombat::ViewLaunch). */
	bool FirstPersonArrowStart(FVector& OutAt) const;

	/** How much slower the mouse turns the view while the lens is narrowed (the spyglass, a drawn bow in first
	 *  person): the narrowed lens's share of the hero camera's own, by their tangents, so a turn of the hand moves the
	 *  picture as far as it does unzoomed. 1 when it is not narrowed. */
	float LookZoomScale() const;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonBlendSeconds = 0.25f;
	/** (2026-12-10) How fast the first-person eye comes to its new height after a step taken on foot, a second (the
	 *  view rides over the ground's steps and does not jolt at each). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera", meta = (ClampMin = "1.0", ClampMax = "60.0"))
	float FirstPersonStepRate = 11.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonPitchLimit = 80.f;

	/** The view model (Minecraft's, the owner 2026-12-07), in camera space (cm: forward, right, up; vl.FirstPerson set
	 *  <name> X Y Z tunes them live). The empty hand's arm is Minecraft's arm, the same 4 by 4 by 12 pixel box for every
	 *  hero in his own style, where Minecraft puts it (ItemInHandRenderer.renderPlayerArm; the owner, 2026-12-08): Hand
	 *  (cm) and ArmDir (degrees: roll, pitch, yaw) nudge it from there (0: Minecraft's), ArmScale its size (1:
	 *  Minecraft's), ArmRoll turns it about its length. What it holds (its own sword, bow, torch: the real meshes) stands in the fist along
	 *  ItemUp, its flat side towards ItemFace; SwordFace and BowFace are the ways (in the figure's own space) the sword's
	 *  and the bow's flat sides look; ItemScale their sizes (sword, torch, bow). Pivot: what it swings and dips about. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonHand = FVector(0.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonArmDir = FVector(0.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonArmScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonArmRoll = 0.f;

	/** The empty hand's arm's raised bands (cuff, vambrace or bracer, trims, pauldron or sleeve): X pixels proud of the
	 *  box all round, the same on every hero (the owner, 2026-12-08: flat, half a pixel to a pixel). Y 1: the empty arm
	 *  shown whatever he holds (to look at it). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonArmBox = FVector(0.6f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonItemUp = FVector(0.f, 0.f, 1.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonItemFace = FVector(-0.7f, -0.7f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonSwordFace = FVector(0.f, 1.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowFace = FVector(0.f, 1.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonItemScale = FVector(0.9f, 0.7f, 1.4f);

	/** Where the grip of what he holds is (camera space, cm): the thing stands alone, with no arm (the owner,
	 *  2026-12-07, Minecraft's way), its handle cut off by the bottom of the view. ItemLift: how much higher the sword,
	 *  the torch and the bow stand (the bow's grip is its middle). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonItemAt = FVector(52.f, 50.f, -43.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonItemLift = FVector(0.f, 8.f, 0.f);

	/** Jonathan's bow is held as Minecraft holds its bow, by Minecraft's own numbers (VLKingFirstPerson.cpp, MCBowPose:
	 *  the vanilla bow model's first-person transform and ItemInHandRenderer's, at rest and drawn; the owner,
	 *  2026-12-08): upright, its plane along the view, the string towards the body and the wood arcing out ahead, out of
	 *  the lower right. These nudge it from there (0: Minecraft's): BowRest / BowDraw its grip at rest and drawn (camera
	 *  space, cm); BowTilt degrees its top leans on the screen at rest (X) and drawn (Y; less than 0: to the right), and
	 *  Z degrees it is turned about its length; BowLean degrees its top leans away from the eyes at rest (X) and drawn
	 *  (Y), and Z degrees it is turned about the view's up at full draw. ItemScale.Z: its size against Minecraft's (its
	 *  string matched nock to nock; 1.4: its wood as long as the sprite's, whose tips run well past its string). Drawn it
	 *  is brought in nearer the middle, bigger, its top to the top right corner and its face turned to the eyes, after
	 *  the owner's night reference (Minecraft's own drawn pose keeps it at the right edge). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowRest = FVector(0.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowDraw = FVector(-20.f, -25.f, 3.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowTilt = FVector(0.f, -25.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowLean = FVector(0.f, 0.f, -30.f);

	/** The bow held at full draw trembles (Minecraft's): cm it shakes by, and degrees it rocks by. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowTremble = FVector(0.4f, 0.5f, 0.f);

	/** The bow's grip wrap in first person: its metal's tint, which makes it the bow's own dark wood (only the bow shows,
	 *  no hand: the iron wrap read as a fist on it). His figure's bow keeps its iron wrap. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBowGrip = FVector(1.f, 0.41f, 0.08f);

	/** First person: where his torch's light shines from while it burns (camera space, cm). The torch itself is not
	 *  shown (it is in his left hand; the view shows the right hand only), its light is: from his left hand, out of view. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonTorchLightAt = FVector(30.f, -45.f, -5.f);

	/** First person: his own side's units nearer his eyes than this are not drawn in his view (cm; 0: all drawn). 120:
	 *  only one at his elbow (the owner, 2026-12-08: it was 250, and too many vanished). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonClearRadius = 120.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonPivot = FVector(10.f, 48.f, -42.f);

	/** The Spy's glass in the fist: X its size, Y how far it stands out of the fist (cm of the glass). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonGlass = FVector(1.f, 0.f, 0.f);

	/** (vl.FirstPerson set swingtest Kind Share) a swing held still at that share of it, for looking at; Y < 0: none. */
	FVector FirstPersonSwingTest = FVector(0.f, -1.f, 0.f);

	/** The walk's bob (Minecraft's: sideways by the sine of the way walked, down by |cosine|, twice a stride): X cm
	 *  sideways, Y cm down, Z degrees of roll, at a run (a walk has about two thirds of it). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonBob = FVector(2.2f, 3.0f, 2.2f);

	/** The way walked per full bob (cm): X at a walk, Y at a run. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonStride = FVector(330.f, 430.f, 0.f);

	/** The sway (the view model lags a turn of the view and springs back): X degrees per degree a second, Y the most
	 *  degrees, Z the spring's frequency (Hz; its damping is 0.55, a little overshoot). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonSway = FVector(0.014f, 5.f, 3.2f);

	/** The swing: X its length (s), Y how far it arcs (1: as tuned), Z how far it reaches (1: as tuned). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonSwing = FVector(0.40f, 1.f, 1.f);

	/** Degrees the lens opens at a run (Minecraft's sprint, a little of it). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonRunFOV = 4.f;

	/** The torch's Niagara fire on its head: X its size on the screen, Y its height over the fist (cm of the torch). Small (the owner,
	 *  2026-12-07: the fire in the hand covered the top right of the view): compact, just over the torch's head. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	FVector FirstPersonFlame = FVector(0.4f, 48.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonModelFOV = 70.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float FirstPersonScale = 0.8f;      // (0.3 put it inside his own hidden body: its shadow darkened the view model)

	/** The ray aims follow: through the crosshair while mouse-looking, else through the pointer. */
	bool GetAimRay(APlayerController* PC, FVector& Origin, FVector& Dir) const;
	/** The point an aim lands on: where the aim ray meets the world AHEAD. While mouse-looking the ray is only followed
	 *  from where it passes this unit onwards, so nothing between the camera and the unit (a tree, a roof, a fence
	 *  close to the lens) can catch it and turn the unit round; if it meets nothing within reach, a point SkyDistance
	 *  along the crosshair's way. With the pointer shown: what the pointer is over, else the ground at the unit's
	 *  feet. Friendly units and the tree crowns the camera cuts away (actors tagged Canopy) never catch it; a foe's
	 *  body does (the aim is on the ray, in its middle). The traces are complex, as the arrows' are. While mouse-looking
	 *  the point is always in front of the unit as the camera sees it. */
	bool GetAimPoint(APlayerController* PC, FVector& OutPoint, float SkyDistance = 3000.f, bool* bOutSky = nullptr) const;
	/** The same along a given ray from the camera (Origin, Dir: GetAimRay's, or one a little off it for an archer's
	 *  spread). A foe whose body the ray passes through (before anything else) catches it: the point is on the ray, in
	 *  the middle of that body. bOutSky: the ray met nothing, the point is SkyDistance along it. */
	bool GetAimPointAlong(const FVector& Origin, const FVector& Dir, FVector& OutPoint, float SkyDistance = 3000.f, bool* bOutSky = nullptr, AActor** OutActor = nullptr) const;
	void UpdateCursorMode(APlayerController* PC, const class AVLHUD* HUD);
	float LookPitch = 0.f;
	bool bMouseLookActive = false;
	bool bCursorModeSet = false;
	/** The pointer lock the overview was last given (UVLGraphics::PointerLock: on Windows it follows full screen). */
	EMouseLockMode CursorLock = EMouseLockMode::DoNotLock;

	UPROPERTY(EditAnywhere, Category = "Voxel|Motion")
	bool bFootDust = true;

	/** A step sound each time a foot of the gait comes down, from the recordings of the surface under that foot
	 *  (/Game/Voxel/Audio/S_Step_Dirt|Cement|Wood_<n>): a random one, never the same twice running. The hero only;
	 *  marching troops shuffle as a group (AVLGameMode). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	bool bFootsteps = true;

	/** Volume of a step at a walk, and at a full run (in between while he speeds up). (Halved, the owner 2026-11-30:
	 *  0.32 / 0.6 before; later that day "still a bit too loud": down by 45% more, from 0.16 / 0.3.) */
	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	float FootstepWalkVolume = 0.09f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	float FootstepRunVolume = 0.17f;

	/** Pitch at a full run (1 at a walk): higher is shorter and snappier. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	float FootstepRunPitch = 1.1f;

	/** Each step's pitch is off by up to this share either way, and its volume down by up to FootstepVolumeJitter. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	float FootstepPitchJitter = 0.06f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	float FootstepVolumeJitter = 0.15f;

	/** Material under the foot -> surface. The key is the material's name without its MI_Vox_ / MI_Sway_ prefix (the
	 *  voxel meshes' slot: grass, cobble, plank, ...); a material not listed takes the entry its name contains, if
	 *  any, else FootstepDefault. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	TMap<FName, EVLStepSurface> FootstepSurfaces;

	UPROPERTY(EditAnywhere, Category = "Voxel|Footsteps")
	EVLStepSurface FootstepDefault = EVLStepSurface::Dirt;

	/** The surface at a point of the floor (a short trace down, the material of the triangle hit). */
	EVLStepSurface SurfaceUnder(const FVector& Foot, FString* OutMaterial = nullptr) const;

	/** For components that pose parts of the figure themselves, after Animate (UVLArcherCombat): a part's joint by
	 *  its name, and the character's data. */
	USceneComponent* GetJoint(FName Name) const { return Part(Name); }

	// ---- the rig's pose (optimisation pass, A1-A3). The figure is posed in a buffer: every joint's transform relative
	// to its parent joint, the figure's relative to the capsule. Nothing moves a component while it is posed; the
	// components (joints and meshes) are written once a frame, after everything has ticked and the camera has been
	// placed (RigLateUpdate), and only for units in view. So a joint COMPONENT's transform is only up to date while the
	// unit is seen: whoever needs a part's place (a bow, a hand) asks the buffer (RigWorld), which is always exact.
	// vl.Opt.RigBatch 0: the old way (every write moves the components at once), for comparing.
	static constexpr int32 RigFigure = -1;
	/** A part's node by its name, or INDEX_NONE. */
	int32 RigFind(FName Name) const;
	FQuat RigRelRot(int32 Node) const;
	FRotator RigRelRotator(int32 Node) const;
	FVector RigRelLoc(int32 Node) const;
	FVector RigRelScale(int32 Node) const;
	/** As USceneComponent::SetRelativeRotation / SetRelativeScale3D / SetWorldRotation / SetWorldLocationAndRotation. */
	void RigSetRelRot(int32 Node, const FQuat& Q);
	void RigSetRelScale(int32 Node, const FVector& Scale);
	void RigSetWorldRot(int32 Node, const FQuat& Q);
	void RigSetWorldLocRot(int32 Node, const FVector& Location, const FQuat& Q);
	/** The mesh on a joint, and its turn against that joint. */
	UStaticMeshComponent* RigMesh(int32 Node) const;
	FQuat RigMeshRot(int32 Node) const;
	void RigSetMeshRot(int32 Node, const FQuat& Q);
	/** A joint (or RigFigure) in the world, as posed. */
	FTransform RigWorld(int32 Node) const;
	FQuat RigWorldRot(int32 Node) const { return RigWorld(Node).GetRotation(); }
	FVector RigWorldLoc(int32 Node) const { return RigWorld(Node).GetLocation(); }
	/** The figure was posed in this frame's Tick (not left to the late pass): a component that poses parts of it after
	 *  Animate (the archer's bow arm) does so in its own tick. Otherwise its poser is called when the unit is posed. */
	bool RigPosedAtTick() const { return bRigPosedAtTick; }
	/** A component needs the pose in every Tick for the game's sake (an archer about to loose: her arrow leaves from
	 *  where the pose puts it), seen or not. */
	void RigDemandPose(bool bDemand) { bRigDemand = bDemand; }
	/** Mark the rig dirty so the next late pass flushes part visibility/transform changes (e.g. archer arrow show/hide). */
	void RigMarkDirty() { bRigDirty = true; }
	/** Poses parts of the figure after Animate. Called when the unit is posed outside its Tick (and, for a component
	 *  that is not ticking, in the Tick's pose as well). */
	void AddRigPoser(UActorComponent* Owner, TFunction<void(AVLKing*)> Pose);
	/** (vl.RigCheck) the worst difference between the buffer and the components, cm / degrees. */
	void RigCompare(double& OutCm, double& OutDeg) const;
	/** (vl.RigCheck) the same pose built both ways, through the buffer and through the components as before the
	 *  optimisation pass: the worst difference between the joints' world transforms, cm / degrees. */
	void RigSelfCheck(double& OutCm, double& OutDeg);
	/** After everything has ticked and the camera is placed: poses the units left to it and writes the components. */
	static void RigLateUpdate(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	/** True while this unit is currently in view (handles instanced rigs where PartMesh components are unregistered). */
	bool IsRigRenderedRecently() const { return bRigInstanced ? !bRigStale : WasRecentlyRendered(0.5f); }
	UVLCharacterData* GetCharacterData() const { return Loaded; }
	/** Set by UVLArcherCombat while the player plays an archer: she moves no faster than this (cm/s; 0 = no limit)
	 *  while she draws, and the right mouse button draws her bow instead of turning the camera. */
	float MoveSpeedCap = 0.f;
	bool bRightMouseAims = false;

	/** Where the player's attention is: the unit in hero mode, the point the overview looks at otherwise. */
	FVector GetListenFocus() const { return bHeroMode ? GetActorLocation() : OverviewFocus; }
	/**
	 * How far a sound at At is from the player's ear, for every 3D sound's fade (steps, swings, arrows, the shuffle,
	 * UVLBattle::PlayAt): in the hero view the 2D distance from the unit played; in the overview the 2D distance from
	 * the focus combined with how far the camera is pulled out beyond the default zoom, so zooming out fades everything,
	 * a selected (followed) unit's steps too, while the default zoom sounds as before (the owner, 2026-11-24).
	 */
	float ListenDistance(const FVector& At) const;

	/** What is under the mouse: the king, a selectable building, or nothing. Ground receives the point hit, if any. */
	AActor* PickUnderCursor(APlayerController* PC, FVector* Ground = nullptr) const;
	/** The same, under a point of the viewport. */
	/**
	 * Ground: the first thing seen under the point (hidden walls, the water and the backdrop are passed through).
	 * bBoxes: a building also counts anywhere inside its bounding box (for selecting it); without, only where the
	 * pointer meets its own geometry (for orders: a box in the way must not turn a move into something else).
	 */
	AActor* PickAt(APlayerController* PC, const FVector2D& Point, FVector* Ground = nullptr, bool bBoxes = true, const AActor* Skip = nullptr) const;
	/** What the mouse does in the overview, at a point of the viewport (also vl.Click / vl.Box / vl.RightClick):
	 *  a click selects the unit or building there (Shift: adds the unit or takes it out) or, on a training dummy,
	 *  has the selection's fighters attack it (UVLCommand::OrderAttack; Shift: at a run), a box every unit in it,
	 *  a right click sends the selection there or, on the watch tower, has its archers man it. */
	/** True if the click gave an attack order (it was on a training dummy, with fighters selected). */
	bool ClickAt(const FVector2D& Point, bool bShift);
	/** The title screen's backdrop (AVLHUD): the overview camera circles Focus at Distance and Pitch, whatever the
	 *  overview's zoom limits; Distance <= 0 gives the overview back. */
	void SetTitleShot(const FVector& Focus, float Distance, float Pitch) { TitleFocus = Focus; TitleDistance = Distance; TitlePitch = Pitch; }
	bool HasTitleShot() const { return TitleDistance > 0.f; }
	/** Selects platoon Index (the key 1..6, or its row in the platoon panel); bLook: the view goes to it as well. */
	void SelectPlatoon(int32 Index, bool bLook);
	void BoxSelect(const FVector2D& A, const FVector2D& B, bool bShift);
	/** Alt / Option + click (the main game's double click): every unit of the player's of the kind under the point
	 *  that is in view (bAdd: added to the selection). False if there is no unit of the player's there. */
	bool SelectKindAt(const FVector2D& Point, bool bAdd);
	/** True if an order was given. */
	bool OrderAt(const FVector2D& Point, bool bRun, bool bQueue = false);
	/** OrderAt's order once it knows what was clicked: Units (the ones to command), Hit (what the pointer is on, or
	 *  null) and Ground (the point of the world there). Right click on one of the player's troops: the others follow
	 *  it (UVLCommand::OrderFollow). Builders with bQueue: on the end of their queues (VLConstruction.*). A foe: they
	 *  attack it; bQueue, after what they are doing (UVLCommand::OrderChain: attack one, then the next, then a
	 *  building, then a walk); the ground with bQueue: on their chain if they are on one (or in an ordered fight),
	 *  else a point of their pathway. Rejoin: an attack's chain ends with them falling in behind that unit again. */
	bool OrderOn(TArray<AVLKing*> Units, AActor* Hit, const FVector& Ground, bool bRun, bool bQueue, AVLKing* Rejoin = nullptr);
	/** ATTACK GROUND (Ctrl / Cmd + right click; the selection card's Attack ground button, then a click): the archers and
	 *  catapults among Units shoot at Ground until another order (UVLCommand::OrderAttackGround). Hit a foe's building:
	 *  at its walls; a foe's unit: they attack him, as a right click does. Hit their own side's unit, building or ship:
	 *  refused, with an alert (no friendly fire, the owner 2026-12-11). None of them shoots: refused, with an alert
	 *  (blades take no part). True if given. */
	bool AttackGroundOn(const TArray<AVLKing*>& Units, AActor* Hit, const FVector& Ground, bool bRun);
	/** A building of the player's that shoots (a watch tower, a catapult tower, the castle) selected, a right click at
	 *  Point (the castle: Ctrl + right click; its plain one is its rally point): it shoots there until another order
	 *  (UVLBattle::OrderBuildingFire); on a foe's unit, at him; on itself: it shoots by itself again; on another of its
	 *  own side's: refused, with an alert (no friendly fire). Also the building card's Attack ground button, then a
	 *  left click (UVLCommand::ArmBuildingGround). True if given. */
	bool BuildingFireAt(AActor* Building, const FVector2D& Point);
	/** BuildingFireAt once it knows what was clicked (Hit, or null) and the point there (vl.FireAt). */
	bool BuildingFireOn(AActor* Building, AActor* Hit, const FVector& Ground);
	/** Where a catapult's stone is aimed on a building: the middle of its footprint, a metre up. */
	static FVector BuildingMiddle(const AActor* Building);
	/**
	 * Commanding from the hero view (the crosshair picks, as the sword and the bow aim): what is under the crosshair
	 * (a unit drawn there, not this one; else what the aim ray meets ahead of him) and the point it is on. False:
	 * the crosshair is on the sky.
	 */
	bool HeroPick(APlayerController* PC, AActor*& OutHit, FVector& OutGround) const;
	/** (2026-12-03) The point of the view HeroPick picks at (the crosshair, the pointer, or vl.HeroAim's): command mode's hint is drawn there. */
	bool GetHeroCrossPoint(APlayerController* PC, FVector2D& Out) const { return HeroCrossPoint(PC, Out); }
	/** The selection (without the unit played) takes the order under the crosshair. True if an order was given. */
	bool HeroOrder(APlayerController* PC, bool bRun, bool bQueue);
	/** Whom the hero commands (the selection, else his followers, else his platoon: the HUD's numbered plates); bOutFollowers: they are his followers. */
	void HeroCommanded(TArray<AVLKing*>& Out, bool* bOutFollowers = nullptr) const;
	/** The hero view's commands (select, order, platoon keys, follow me). True: this frame's left click was one. */
	/** bClickSpent: this frame's left click went to the interface (the pointer shown: the minimap, the platoon panel). */
	bool HeroCommands(APlayerController* PC, bool bClickSpent = false);
	/**
	 * Is a left click now a command (CommandSelect), not the unit's own blow? Only in command mode (not with Ctrl /
	 * Cmd: that is an order, the right click's). OutUnit: one of the player's own units under the crosshair, if any.
	 */
	bool HeroClickSelects(APlayerController* PC, AVLKing** OutUnit = nullptr) const;
	/**
	 * Command mode (R in the hero view, on / off; the owner's call of 2026-11-24). While it is on the mouse still looks
	 * round and every click acts on what is under the crosshair, not the hero's blade: a left click on one of his own
	 * selects it alone (Shift + click
	 * adds it or takes it out; twice quickly: play it), elsewhere lets the selection go; a right click orders the
	 * selection, or with nobody selected the king's guard (GetKingsGuard) (a foe's unit or building: attack it; the ground: go there; a friend's building, King David, a
	 * Builder: guard it; a troop: follow it). Shift + right click queues (attack A, then B, walk, attack C). An order
	 * lets the selection go once it is given: at once without Shift, when Shift is let go after a Shift chain, so the
	 * next selection commands only the new units. The plan of those ordered (their routes, numbered target marks)
	 * shows while it is on (AVLHUD::DrawRouteLines, DrawOrderChains).
	 */
	bool IsCommandMode() const { return bCommandMode && bHeroMode; }
	void SetCommandMode(bool bOn);
	/** Command mode's left click at the pointer (vl.HeroOrder cselect). */
	void CommandSelect(APlayerController* PC, bool bShift);
	/** Command mode's right click at the pointer: the selection takes the order (bQueue: Shift; bGround: Ctrl / Cmd held,
	 *  attack ground there: AttackGroundOn). True if given. */
	bool CommandOrder(APlayerController* PC, bool bQueue, bool bGround = false);
	/** Command mode's right click (and P's patrol) with nobody selected goes to them: the king's guard, the troops of
	 *  the platoon King David is in (platoon 1 from the match's start), not King David, the unit played, nor those
	 *  garrisoned. Empty: no guard (the hint says so; nothing is ordered).
	 *  (2026-12-07, the owner) Only the heroes command: anyone else played has no guard. Jonathan played: the platoon
	 *  he leads (his own; King David's while he is played in it: HeroIn), else those following him; never the King's
	 *  guard while the King lives; with King David fallen, the platoon the King fell from too
	 *  (UVLCommand::GetFallenKingPlatoon). OutWhose: 0 the King's guard, 1 the hero's own platoon, 2 those following
	 *  him (the HUD's words). */
	void GetKingsGuard(TArray<AVLKing*>& Out, int32* OutWhose = nullptr) const;
	/**
	 * "Follow me" (G in the hero view, and the HUD's Follow me button by the health bar): who falls in behind the unit
	 * played: the selection, or with nobody selected the rest of his platoon. Played as one of the king's guard (in
	 * King David's platoon, not the King): only the selection, and never King David, so the guard is not taken from
	 * the King, who keeps leading it. Without the unit played, the dead or the garrisoned. Empty: nobody to follow.
	 * (2026-12-07, the owner) Only the heroes: anyone else played calls nobody. Jonathan: the selection, else the
	 * platoon he leads (King David's too while Jonathan is played in it), never King David himself; with King David
	 * fallen, nobody selected, the platoon the King fell from as well; with the King alive his guard stays his.
	 */
	void GetFollowMeUnits(TArray<AVLKing*>& Out) const;
	/** Gives "follow me" (GetFollowMeUnits): the order's sound, or with nobody to follow the alert and the error sound.
	 *  True if anyone follows. (2026-12-07) A toggle (C, the Follow me button): with troops following him already
	 *  (IsFollowMeOn) they stop and stand where they are (OrderStop) and his platoon no longer keeps with him by
	 *  itself (bFollowMeHeld) until it is given again. */
	bool FollowMe();
	/** Is his follow me on: does anyone of his side follow him (UVLCommand::GetFollowers; the joining game: the host's
	 *  word, so it is the same on both machines)? Any other order to them ends it for them. Kept per hero. */
	bool IsFollowMeOn() const;
	/** Follow me turned off by hand (C): the platoon he leads no longer falls in behind him by itself (TickPlatoonLeads,
	 *  taking control of him) until he gives it again. Each hero his own. */
	bool bFollowMeHeld = false;
	/** Those ordered from command mode who are still on it (their plan shows in command mode). */
	void GetCommandPlanned(TArray<AVLKing*>& Out) const;
	/** (tests) A Shift chain stays open (its selection held) until EndCommandChain, with no Shift key down. */
	void HoldCommandChain(bool bHold) { bChainHeldByTest = bHold; }
	void EndCommandChain();
	/** This frame's left click was taken as a command (selection or order): the bow / blow components leave it. */
	bool HeroClickTaken() const { return HeroClickFrame == GFrameCounter; }
	/** What the crosshair is on in the hero view (a unit, updated each frame there), for the HUD's hint. */
	AVLKing* GetHeroHover() const { return HeroHover.Get(); }
	bool IsHeroHoverSelect() const { return bHeroHoverSelect; }
	/** The yaw both cameras start at and R goes back to (the level's postcard camera's): the minimap's "up". */
	float GetHomeYaw() const { return HomeYaw; }
	/** Tests (vl.HeroAim): the crosshair is taken to be on this world point for Seconds. */
	void SetHeroTestAim(const FVector& Point, float Seconds) { HeroTestAim = Point; HeroTestAimTime = Seconds; }

	/**
	 * Way for the unit the player plays (the hero view): the player's own units standing in its way, or about to be,
	 * step aside smoothly as it comes (its moves pass through them meanwhile), then go back to where they stood;
	 * one on an order is nudged off its line and walks on. A foe that is not fighting gives way at half the push and
	 * stays solid (it is shouldered aside, not walked through); one in a fight (attacking, or struck in the last 3 s)
	 * does not give way at all. They yield only onto ground that can be walked (the path grid's, the same region,
	 * never into the water). Units are found through the battle's spatial hash (UnitsNear).
	 * Off (bActive false): everything it passes through is solid again.
	 * The same, by rank (WayRank), for a hero or a Builder on its way (or a Builder at work, for those standing in it):
	 * only its own side's units of a lower rank make way for it; foes and its equals are left as they are.
	 */
	void MakeWay(float DeltaSeconds, bool bActive);
	/**
	 * Who makes way for whom on the move (the owner, 2026-12-09: "heroes, and the hero the player controls, take
	 * priority, then builders, then regular troops"): 3 the unit a player plays (in the hero view), 2 a hero (King
	 * David, Jonathan), 1 a Builder with a job (walking to it or at work), 0 any other. A unit walking an order does not
	 * steer round its own side's units of a lower rank (AutoSteer); they step aside for it (MakeWay). Equals keep
	 * apart as before. Decided by the host (multiplayer: its troops' moves are the host's).
	 */
	int32 WayRank() const;
	/** Asked by the unit the player plays to step out of its way (a push this frame: Dir on the ground, 0..1). */
	void YieldTo(const FVector2D& Dir, float Strength, float Speed, AVLKing* From = nullptr);

	/** Its pathway (Shift + right click): points walked one after another once the current order is done. */
	void QueueLeg(const FVector& Slot, bool bRun);
	void ClearQueue();
	bool IsOnOrder() const { return bAutoWalk || QueuedLegs.Num() > 0; }
	/** The same for the interface (multiplayer, the joining game: the host's word of it). */
	bool IsOnOrderShown() const { return IsNetCopy() ? (NetFlags & 1) != 0 || NetOrders.Legs.Num() > 0 : IsOnOrder(); }
	/** What is left of its way (for the HUD): the corners of the route it is walking, and where each leg ends (the
	 *  current order's goal, then its queued points). */
	void GetPathway(TArray<FVector>& OutRoute, TArray<FVector>& OutLegs) const
	{
		OutLegs.Reset();
		if (IsNetCopy())
		{
			// (multiplayer, the joining game: the host's word of it, for a unit of its own player's)
			OutRoute.Reset();
			for (const FVector_NetQuantize& P : NetOrders.Path)
			{
				OutRoute.Add(P);
			}
			for (const FVector_NetQuantize& P : NetOrders.Legs)
			{
				OutLegs.Add(P);
			}
			return;
		}
		OutRoute = bAutoWalk ? Waypoints : TArray<FVector>();
		if (bAutoWalk)
		{
			OutLegs.Add(OrderGoal);
		}
		OutLegs.Append(QueuedLegs);
	}

private:
	friend struct FVLSaveIO;        // (saved games, VLSave.*: health, the order it is on, both cameras)
	void BuildFigure();
	/** A blow of a swing landing (Share: its part of the swing's damage): the dummies in front of him rock, and the
	 *  foe in front of him (the one he is fighting, if it is there) or else a foe's building takes it. */
	void HitDummies(float Share = 1.f);
	UPROPERTY(ReplicatedUsing = OnRep_Dead)
	bool bDead = false;
	float DeadTime = 0.f;
	void TickDeath(float DeltaSeconds);
	// multiplayer
	bool bNetQuiet = false;         // an order's end is being applied from the other machine: nothing is sent back
	uint8 NetSwingSeen = 0;
	float NetPaceSent = -1.f;       // the pace last told to the host (the unit the joining player plays)
	bool bNetHeroSent = true;
	float NetYawShown = 0.f;        // a copy's turn, eased between the host's updates
	bool bNetYawSet = false;
	friend class AVLPlayerController;
	friend class AVLGameMode;
	friend class AVLTroopShip;      // (the deck frame turns the hero camera with the ship: VLTroopShipDeckFrame.cpp)
	friend class UVLUnitInstancer;  // (FP-15 instanced unit part rendering: VLUnitInstancer.*)
	void SetRigInstanced(bool bInstanced);
	uint8 ComputeInstFlashLevel() const;
	void StartSwing(int32 Kind);
	/** Dt: the game's time (the swing's and the draw's own clocks). AnimDt: the time the pose moves on by (0 while a hit holds it). */
	void Animate(float Dt, float AnimDt);
	/** The pose itself, from the gait and the clocks Animate keeps: the figure, the sword, the cape. AnimDt: the time
	 *  the pose has moved on since it was last built (more than a frame's for a unit posed at a lower rate). */
	void PoseFigure(float AnimDt);
	void PoseNow(bool bAtTick);
	void EnsureCameraRig();
	void RigBuild();
	void RigSetFigure(const FVector& Location, const FQuat& Q);
	void RigSetLegacy(bool bLegacy);
	void RigFlush(double Tolerance, bool bForce);
	/** RigFlush in two halves (perf, 2026-12-06): the transforms worked out and written to this unit's own components
	 *  (safe on a worker thread, one unit per thread), then what the engine itself must be told (game thread). */
	void RigFlushCompute(double Tolerance, bool bForce);
	void RigFlushFinish();
	void RigLate(const struct FVLRigView& View);
	/** (perf) the movement component's rate for a troop seen only from afar (vl.Opt.MoveLodHz) */
	void UpdateMoveLod(const struct FVLRigView& View);
	void CountMoveLod() const;
	void RigSyncFromComponents();
	void RigRegister(bool bRegister);
	void WakeRigPosers();
	void RigScanExtras();
	void UpdateCustomDepth(bool bWant);
	const FTransform& RigLocal(int32 Node, uint64& OutStamp) const;
	void UpdateSword(const float* Pose, float AnimDt);
	void UpdateCape(float AnimDt);
	void UpdateFlash(float Dt);
	void PollInput(float DeltaSeconds);
	void UpdateOverviewCamera(float DeltaSeconds, bool bSnap = false);
	// first person (VLKingFirstPerson.cpp)
	struct FFirstPersonReturn
	{
		bool bValid = false;
		bool bOverview = false;
		FVector OverviewFocus = FVector::ZeroVector;
		float OverviewYaw = 0.f, OverviewZoom = 0.f, CamYaw = 0.f, LookPitch = 0.f, Zoom = 0.f, ManualPitch = 0.f, ManualArm = 0.f;
	};
	FFirstPersonReturn FirstPersonReturnNow() const;
	/** The camera's part, each frame from PollInput: the blend to and from the eyes (the arm, its height, the pitch,
	 *  the lens), the body hidden from the camera, the view model. InOutPitch / InOutArm / InOutYaw: the hero camera's
	 *  as the hero view would have them; blended here. */
	void TickFirstPerson(APlayerController* PC, float DeltaSeconds, float TargetPitch, float& InOutPitch, float& InOutArm, float& InOutYaw);
	/** Everything of first person undone at once (the controls going to another unit). */
	void ClearFirstPersonNow();
	void BuildViewModel();
	void PoseViewModel(float DeltaSeconds, float Shown);
	void ShowOwnBody(bool bShow);
	/** His own side's units close to his eyes are not drawn in his first-person view (bOn false: all shown again). */
	void HideNearUnits(APlayerController* PC, bool bOn, float DeltaSeconds);
	TArray<TWeakObjectPtr<AActor>> FPNearHidden;
	// (damage, the owner 2026-12-07: no effect over the whole view; what the view shows of him, the held thing or the
	// arm, flashes white as his figure does, FlashMID over its own materials, for FirstPersonFlashSeconds, and not
	// again within FirstPersonFlashGap)
	float FPFlashLeft = 0.f, FPFlashGap = 0.f, FPFlashSeen = 0.f;
	// (the layers of its motion are added up, each eased: the bob, the sway's springs, the action, the equip; these
	// keep them free of jumps: the swing as shown, eased after the swing's own curve so a blow that follows another
	// carries on from where the blade is, and the view's turn rates, eased before they drive the sway)
	FRotator FPSwingRot = FRotator::ZeroRotator;
	FVector FPSwingAt = FVector::ZeroVector;
	float FPYawRate = 0.f, FPPitchRate = 0.f;
	double FPWheelArmedAt = -100.0;         // when the wheel's first notch past the limit came
	int32 FPWheelDir = 0;
	bool bFPFlash = false;
	float FPNearClock = 0.f;
	AVLKing* FirstPersonHero();
	/** The eye over the capsule's middle, from the head part (cm). */
	float EyeHeight() const;
	/** The swing under way as a share of its length (as shown), or < 0. */
	float SwingShare() const;
	bool bFirstPerson = false;
	bool bFirstPersonOnPossess = false;     // the controls were handed to this unit by V: first person as it is played
	double FirstPersonAskedAt = -100.0;
	float FPBlend = 0.f;                    // 0 the hero camera .. 1 at the eyes (eased where it is applied)
	float FPPitch = 0.f;
	float FPYawFrom = 0.f;                  // leaving: the yaw the eyes looked, eased back to the camera's
	float FPBob = 0.f, FPLower = 1.f, FPLastYaw = 0.f, FPLastPitch = 0.f;
	/** A damped spring (the view model's inertia: it lags, overshoots a little and settles). */
	struct FFPSpring
	{
		float X = 0.f, V = 0.f;
		void Step(float Target, float Dt, float Hz, float Damping);
	};
	FFPSpring FPSwayYaw, FPSwayPitch, FPSwayRoll;   // a turn of the view (degrees)
	FFPSpring FPStrafe, FPSurge, FPHeave;           // his own going: sideways and forward (shares of a run), up and down (cm)
	FFPSpring FPRecoil;                             // the bow loosed, a blow landed (cm, forward)
	float FPRunFov = 0.f;                           // the lens at a run, eased (degrees over FirstPersonFOV)
	float FPBowPull = 0.f;                          // the bow's draw as shown, eased
	float FPBowZoom = 0.f;                          // the drawn bow's lens, 0 open .. 1 closed in (before its ease)
	float FPBowZoomHold = 0.f;                      // seconds it stays closed in yet (after a shot or a let-down)
	float FPBowShake = 0.f;                         // how much the bow trembles (held at full draw), eased
	float FPBowHold = 0.f;                          // the Spy: seconds his bow stays in hand after a shot
	int32 FPShots = 0;                              // arrows loosed, as last seen (the bow's kick)
	int32 FPHits = 0;                               // blows landed, as last seen (the sword's jolt)
	bool bFPFalling = false;
	float FPFallSpeed = 0.f;
	bool bFPBodyHidden = false;
	bool bFPRigSaved = false;
	FVector FPBoomRest = FVector::ZeroVector;
	// (2026-12-10, walking the beach: "no sudden steps") the eye rides over a step taken on foot: how far it still is
	// from where the feet put it, and the height it was last seen at (TickFirstPerson)
	float FPStepZ = 0.f;
	float FPLastZ = 0.f;
	bool bFPLastZSet = false;
	FVector FPSocketRest = FVector::ZeroVector;
	FFirstPersonReturn FPReturn;
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPRoot;
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPArm;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FPMeshes;
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPHold;             // in the fist: what it holds stands up its +z
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPSwordFrame;
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPBowFrame;
	// (the bow's own string, drawn with the pull, and a nocked arrow, the figure's own: the bow's frame, cm, as
	// UVLArcherCombat measures them: each half of the string on a joint at its limb's tip, laid along the joint's Z)
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPStringJoint[2];
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPArrowJoint;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FPArrow;
	FQuat FPStringFix[2] = { FQuat::Identity, FQuat::Identity };
	FVector FPStringEnd[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector FPStringMid = FVector::ZeroVector, FPBowAxis = FVector::UpVector, FPBowString = FVector::BackwardVector;
	float FPStringPull = 0.f;                       // how far back the string is, 0..1 of the draw (Minecraft's three stages)
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FPGlassFrame;       // the Spy's spyglass
	UPROPERTY(Transient)
	TObjectPtr<class UNiagaraComponent> FPFlame;    // the torch's fire
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FPTorch;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FPArmBands;    // the empty hand's arm's bands (raised ones tagged "Raised")
	float FPWalk = 0.f;                             // how fast he goes, eased (the bob)
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> FPLight; // his torch's or lantern's own light (the world's: channel 0)
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> FPFill;  // ... and the same, far weaker, for the view model only (channel 1)
	bool bFPOwnChannel = false;
	float FPSwitch = -1.f;                  // the item changing: 0..1 down and up, < 0 none
	int32 FPItemShown = 0;                  // 0 the empty hand, 1 the sword, 2 the torch, 3 the bow, 4 the spyglass
	float FPClock = 0.f;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> FPHidden;   // hidden from its own camera (owner-no-see), to show again
	FVector TitleFocus = FVector::ZeroVector;
	float TitleDistance = 0.f;
	// WholeMapDistance's cache: the key (ground min, ground max, aspect, FOV, pitch) and the answer
	mutable TArray<float> WholeMapKey;
	mutable float WholeMapDist = 0.f;
	mutable FVector2D WholeMapCentre = FVector2D::ZeroVector;
	float TitlePitch = -38.f;
	USceneComponent* Part(FName Name) const;

	UPROPERTY(Transient)
	TObjectPtr<UVLCharacterData> Loaded;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USceneComponent>> Joints;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Meshes;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlashMID;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> SwordJoint;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> FreeCamera;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> OverviewCamera;

	// the joints (owned through Joints) and the measures of the figure, cm, character space
	struct FRig
	{
		USceneComponent* Body = nullptr;
		USceneComponent* Chest = nullptr;
		USceneComponent* Head = nullptr;
		USceneComponent* ArmL = nullptr;
		USceneComponent* ForeL = nullptr;
		USceneComponent* ArmR = nullptr;
		USceneComponent* ForeR = nullptr;
		USceneComponent* HandR = nullptr;
		USceneComponent* LegL = nullptr;
		USceneComponent* ShinL = nullptr;
		USceneComponent* LegR = nullptr;
		USceneComponent* ShinR = nullptr;
		// the same joints as nodes of the pose buffer (INDEX_NONE: the figure has no such part)
		int32 iBody = -1, iChest = -1, iHead = -1, iArmL = -1, iForeL = -1, iArmR = -1, iForeR = -1, iHandR = -1;
		int32 iLegL = -1, iShinL = -1, iLegR = -1, iShinR = -1, iSword = -1;
		FVector HipL = FVector::ZeroVector, HipR = FVector::ZeroVector;      // in the figure
		float Thigh = 32.f, Shin = 35.f;
		FVector ShoulderR = FVector::ZeroVector;                              // in the chest
		FVector UpperR = FVector::ZeroVector, ForeVecR = FVector::ZeroVector; // shoulder -> elbow -> wrist at rest
		FVector ForeAxis = FVector(0.f, 0.f, -1.f);                           // down the forearm
		FVector Blade = FVector::ForwardVector;                               // the blade as modelled in the fist
		FVector GripOff = FVector::ZeroVector;                                // wrist -> the middle of the grip
		float HipHeight = 67.f;
	};
	FRig Rig;

	// the pose buffer (see the Rig... functions above). Nodes are in the order of the character's parts: a parent
	// before its children.
	struct FRigNode
	{
		USceneComponent* Joint = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		int32 Parent = -1;                           // RigFigure: hung from the figure
		FVector RelLoc = FVector::ZeroVector;        // against the parent joint
		FQuat RelRot = FQuat::Identity;
		FVector RelScale = FVector::OneVector;
		FQuat MeshRot = FQuat::Identity;             // the mesh against its joint
		uint64 RelStamp = 1;
		mutable uint64 LocalStamp = 0;
		mutable FTransform Local;                    // in the capsule's space
		// what the components hold
		FVector WrittenLoc = FVector::ZeroVector;
		FQuat WrittenRot = FQuat::Identity;
		FVector WrittenScale = FVector::OneVector;
		FTransform Sent;                             // the mesh's transform as last given to the renderer
		FTransform PrevSent;                         // previous flushed transform (for ISM TSR motion vectors)
		double Reach = 30.0;                         // how far the mesh reaches from its joint (cm)
		int32 Children = 0;                          // attached components it had when last looked at
		int32 InstBucket = INDEX_NONE;               // UVLUnitInstancer opaque bucket index
		FPrimitiveInstanceId InstId;                 // persistent ISM instance ID
		int32 FlashBucket = INDEX_NONE;              // UVLUnitInstancer hit-flash overlay bucket index
		FPrimitiveInstanceId FlashId;                // persistent flash ISM instance ID
		bool bSent = false;
		bool bSentVis = false;                       // visibility last sent to UVLUnitInstancer
		bool bHasExtra = false;                      // has non-rig attached component (torch/lantern); needs Joint world transform sync
	};
	TArray<FRigNode> RigNodes;
	TMap<FName, int32> RigIndex;
	struct FRigExtra
	{
		TWeakObjectPtr<USceneComponent> Component;   // something else hung from a joint (the spy's lantern)
	};
	TArray<FRigExtra> RigExtras;
	struct FRigPoser
	{
		TWeakObjectPtr<UActorComponent> Owner;
		TFunction<void(AVLKing*)> Pose;
	};
	TArray<FRigPoser> RigPosers;
	FTransform FigureLocal = FTransform::Identity;   // the figure against the capsule
	uint64 FigureStamp = 1;
	mutable uint64 RigClock = 1;
	bool bRigLegacy = false;
	bool bRigPosedAtTick = false;
	bool bRigPosedThisFrame = false;
	bool bRigDemand = false;
	bool bRigDirty = true;         // the buffer has changed since the components were written
	bool bRigForce = true;         // the next write gives the renderer every part, however little it moved
	bool bRigStale = false;        // out of view: the components were left where they were
	bool bRigResume = false;       // posed again after a gap: the cape and the wrist start afresh
	bool bRigCapeHeld = false;     // far off: the cape holds its shape
	bool bDepthOn = true;          // its parts write custom depth (the silhouette)
	bool bAboardLook = false;      // on a troop ship's deck: no silhouette through its hull (AVLKing::RigLate)
	bool bUnitGI = false;          // its parts are in Lumen's scene (vl.Opt.UnitGI 1: as before the optimisation pass)
	float RigPoseDt = 0.f;         // pose time not yet shown
	float RigSincePose = 0.f;      // seconds since it was posed
	int32 RigSerial = 0;
	FVector RigFlushedAt = FVector::ZeroVector;
	// (the late pass: a write asked for by RigLate, done for all units at once in RigLateUpdate; what RigFlushCompute
	// left for RigFlushFinish)
	bool bRigFlushPending = false;
	bool bRigPoseLate = false;     // RigLate asks for a pose, made with the write (RigLateUpdate)
	bool bMoveLod = false;         // its movement component steps at vl.Opt.MoveLodHz (UpdateMoveLod)
	bool bRigFlushForce = false;
	bool bRigFlushTeleport = false; // snap prev-transform to current (re-entering view or initial add)
	bool bRigRescan = false;
	bool bRigInstanced = false;    // parts rendered via UVLUnitInstancer instead of registered PartMesh components
	bool bInstPresent = false;     // at least one part currently has a live instance in UVLUnitInstancer
	bool bRigLookDirty = false;    // team/stencil changed while instanced; RefreshUnitLook pending
	bool bRigFlashDirty = false;   // hit-flash level changed while instanced; SyncUnitFlash pending
	uint8 InstFlashLevel = 0;      // active quantized flash overlay level (0 = off, 1..4)
	uint8 RigLodTier = 0;          // screen-size + gaze LOD tier with hysteresis (0=full, 1=30Hz, 2=20Hz+cape hold, 3=offscreen)
	double RigFlushTolerance = 0.0;
	TArray<int32> RigSendNodes;
	// (smoothing, 2026-12-07: vl.Opt.Smooth) A troop whose movement component steps 30 times a second (bMoveLod) is
	// drawn between its steps: the figure's root is carried from where it is drawn to the last step over a step and a
	// frame, every frame, at the speed it walks. The game (selection, hits, the grid) keeps the capsule's place.
	void UpdateDrawnRoot(const struct FVLRigView& View);
	FTransform DrawnRoot = FTransform::Identity;   // the capsule's transform as drawn this frame (bDrawnOff)
	FVector SmoothLoc = FVector::ZeroVector;       // drawn
	FQuat SmoothRot = FQuat::Identity;
	FVector SmoothToLoc = FVector::ZeroVector;     // the movement component's last step
	FQuat SmoothToRot = FQuat::Identity;
	float SmoothLeft = 0.f;                        // seconds left to reach it
	bool bSmoothOn = false;
	bool bDrawnOff = false;                        // drawn somewhere other than the capsule
	uint32 ProbePoses = 0, ProbeWrites = 0;        // (vl.SmoothProbe)
	uint8 ProbeExit = 0;                           // (vl.SmoothProbe) where RigLate left it this frame
	friend struct FVLSmoothProbe;
	float BoomLagScale = 1.f;

	// the cape: every column a chain of panels, each swung about the hinge at its top edge
	static constexpr int32 CapeMaxCols = 6;
	static constexpr int32 CapeMaxRows = 5;
	struct FCapePanel
	{
		USceneComponent* Joint = nullptr;
		int32 Node = -1;                     // its node of the pose buffer
		float Length = 25.f;
		float Slope = 0.f;                   // degrees it hangs away from him at rest
		float Pitch = 0.f, PitchVel = 0.f;   // degrees back from its rest hang, in the actor's frame
		float Roll = 0.f, RollVel = 0.f;
		float Yaw = 0.f;                     // relative to the actor: follows the chest's turn, row after row
		FVector Prev = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FVector Acc = FVector::ZeroVector;
	};
	FCapePanel Cape[CapeMaxCols][CapeMaxRows];
	int32 CapeCols = 0, CapeRows = 0;
	bool bCapeStarted = false;
	float CapeTime = 0.f;
	float CapeBackUpper = -100.f, CapeBackLower = -100.f;   // how far back his body reaches (actor space, cm forward): the cape stays behind it

	FVector2D TestMove = FVector2D::ZeroVector;
	float TestMoveTime = 0.f;
	bool bTestRun = false;
	float Phase = 0.f;
	float Gait = 0.f;          // 0 standing .. 1 walking .. 2 running, smoothed
	float IdleTime = 0.f;
	float Air = 0.f;           // 0 on the ground .. 1 airborne, smoothed
	float Rise = 0.f;          // -1 falling fast .. 1 rising fast, smoothed
	float Crouch = 0.f;        // the landing: 0..1 of LandDepth, a damped spring
	float CrouchVel = 0.f;
	float LastFallSpeed = 0.f;
	bool bWasFalling = false;
	bool bLeadLeft = false;    // which knee leads in the air
	FVector KneeBack = FVector::ZeroVector;    // x: the rearmost knee or heel, figure space (for the cape)
	bool bFootDown[2] = { true, true };        // was each foot on the ground last frame (left, right)
	float LastSpeed = 0.f;
	float SkidTimer = 0.f;

	// being hurt
	UPROPERTY(ReplicatedUsing = OnRep_Health)
	float Health = 100.f;
	float HitPauseLeft = 0.f;  // seconds the pose still holds
	float AnimLag = 0.f;       // seconds the pose is behind the game
	float FlashLeft = 0.f;
	bool bFlashOn = false;

	// hero camera: the diorama view of the reference picture
	float CamYaw = -62.f;      // set from the postcard camera at BeginPlay
	float HomeYaw = -62.f;
	float Zoom = 0.19f;        // 0 close .. 1 far: distance and pitch both follow it
	float ManualPitch = 0.f;   // vl.Orbit can pin the pitch and distance (0 = follow the zoom)
	float ManualArm = 0.f;
	float TargetArm = 1500.f;
	int32 ViewMode = 0;

	// overview
	bool bHeroMode = true;
	FVector OverviewFocus = FVector::ZeroVector;
	float OverviewYaw = -62.f;
	float OverviewZoom = 0.18f;
	// (its place over the ground: UVLCameraGround. OverviewFocus is a point of the map, its Z unused: the view turns
	// about the ground's surface there, FocusGroundZ, which follows the ground smoothly as the focus moves)
	FVLCameraFloor OverviewFloor;
	FVector2D FocusGroundAt = FVector2D::ZeroVector;
	float FocusGroundWant = 0.f;
	float FocusGroundZ = 0.f;
	// (the Battlefield overview going over what stands in its way: the degrees added to its pitch, critically damped)
	float SightExtra = 0.f, SightExtraRate = 0.f;
	bool bFocusGround = false;
	TWeakObjectPtr<AActor> Selected;
	TWeakObjectPtr<AActor> LastClicked;
	double LastClickTime = 0.0;
	FVector2D RightDownAt = FVector2D::ZeroVector;
	float RightTravel = 0.f;

	// sword. It is modelled in his fist and stays rigid in it: the blade is aimed by posing the arm and turning the
	// wrist (about the forearm freely, sideways within what a wrist can do).
	FQuat WristQ = FQuat::Identity;
	bool bArmed = false;
	float Draw = 0.f;          // 0 in the scabbard .. 1 in his hand (the game's clock: the queued swing waits for it)
	float DrawVis = 0.f;       // the same, as shown
	float Guard = 0.f;         // 0 regular stance .. 1 battle stance
	float GuardHold = 0.f;     // seconds of battle stance left after the last swing
	float RestingArmed = 0.f;  // seconds he has stood with it drawn in the regular stance (sheathes at SheatheAfter)
	FVector FigureRest = FVector::ZeroVector;
	float AttackTime = -1.f;   // seconds into a swing, or < 0 (the game's clock: the hit lands by it)
	float SwingTime = -1.f;    // the same, as shown
	bool bAttackQueued = false;
	/** Which swing: 0 the side slash, 1 the diagonal cut, 2 the rising cut (3: a Builder's hammer, up-down-up). Clicks while he is in the battle stance go on
	 *  through them in turn; once the stance has lapsed the next click starts at the side slash again. */
	int32 SwingKind = 0;
	int32 HitsLanded = 0;      // blows of this swing that have landed
	bool bComboQueued = false; // clicked during a swing: the next one follows on
	bool bSwingCarry = false;  // this swing follows on from another: it starts from that one's pose
	float SwingShown[40] = {}; // the swing's pose as last shown, and the one a following swing started from
	float SwingCarry[40] = {};

	bool bAutoWalk = false;
	bool bAutoRun = false;
	// an order: the corners still to visit; how it is getting on (a unit that stops making way plans afresh)
	TArray<FVector> Waypoints;
	FVector OrderGoal = FVector::ZeroVector;
	FVector2D ProgressAt = FVector2D::ZeroVector;
	float ProgressTime = 0.f;
	int32 StuckCount = 0;
	int32 Replans = 0;
	/** The way to walk this frame on the order it has; false: it has none (any more). */
	bool AutoSteer(float DeltaSeconds, FVector& OutWish);
	/** (2026-12-09) Its next corner is up a ledge (a hop of the path grid) close ahead: to be jumped onto, not walked. */
	bool HopAhead() const;
	/** (jumpfix) A ledge right in front of it, the way Dir: its face at its knees, a floor on top higher than a step and
	 *  within its jump, room for it up there; OutUp: how high. What AutoSteer jumps when it is held up there. */
	bool LedgeAhead(const FVector2D& Dir, float& OutUp) const;
	float LedgeHeld = 0.f;          // (jumpfix) how long it has been held up on its way (not moving along it)
	float LedgeJumpAt = -10.f;      // (jumpfix) when it last jumped a ledge it was held up by
	void FinishOrder(bool bArrived);
	// fallen in the water: back to where it last stood on walkable ground
	FVector LastSafe = FVector::ZeroVector;
	bool bHasSafe = false;
	float SafeTimer = 0.f;
	float WetTime = 0.f;
	float WadeDepth = 0.f, WadeMax = 0.f;   // (GetWadeDepth; the map's wading depth, UVLGrid::GetWadeMax)
	bool bWadeChecked = false;
	uint32 WadeGridRev = 0;
	void UpdateWading();
	float TrapTime = 0.f;       // how long it has stood on ground off the map (UVLGrid::OffMap): UpdateSafety
	float SafetyCheckClock = -1.f; // staggered 0.2 s cadence for Submerged / OffMap grid checks
	void UpdateSafety(float DeltaSeconds);
	// (2026-12-09) stuck on its way: its trail of good ground, and the watch (VLKingStuck.cpp, UnstickNow)
	TArray<FVector> Trail;                  // where it stood on walkable ground lately (actor locations), oldest first
	float TrailClock = 0.f;
	TArray<FVector2D> StuckSampleAt;        // where it was on its way, every StuckSampleStep s, over the last vl.Stuck.Seconds
	TArray<double> StuckSampleTime;
	FVector2D StuckSpot = FVector2D::ZeroVector;   // where it was last found stuck, when, and how many times there running
	double StuckSpotTime = -1000.0;
	int32 StuckTries = 0;
	void UpdateStuck(float DeltaSeconds);
	/** Is it walking a way of its own that the stuck watch looks after (not fighting, working, aboard, held, ...)? */
	bool IsStuckWatched() const;
	void UpdateMovementSleep();
	bool bMoveAsleep = false;
	FVector SleepAt = FVector::ZeroVector;                  // where it fell asleep, and on what
	TWeakObjectPtr<UPrimitiveComponent> SleepBase;
	FVector SleepBaseAt = FVector::ZeroVector;
	int32 MoveStill = 0;        // frames it has stood settled on its post
	// overview: a click or a dragged box, the platoon keys
	bool bLeftDown = false;
	bool bBoxing = false;
	FVector2D PressPos = FVector2D::ZeroVector;
	FVector2D DragPos = FVector2D::ZeroVector;
	int32 LastPlatoonKey = -1;
	double LastPlatoonTime = -1.0;
	// A and S in the overview are both pan keys and orders (attack-move, stop): with units selected a quick tap is the
	// order and a hold pans (after CommandKeyTapSeconds), as in the main game. [0] A, [1] S.
	double TapKeyDownAt[2] = { -1.0, -1.0 };
	bool bTapKeyPanned[2] = { false, false };
	static constexpr double CommandKeyTapSeconds = 0.17;
	/** How much longer (and slower) his gait's stride is than the figure's own: King David's quicker pace is half a
	 *  longer stride, half a quicker step (sqrt of his speed over a troop's each), so his feet stay planted. */
	float StrideScale = 1.f;
	void OverviewCommands(APlayerController* PC, class AVLHUD* HUD, bool bRun);
	void PlayFootstep(const FVector& At, float RunBlend);
	UPROPERTY(Transient)
	FVLStepSet StepSets[3];     // Dirt, Cement, Wood
	TArray<FVector> QueuedLegs;
	TArray<bool> QueuedRuns;
	bool StartNextLeg();
	double LastOrderClickTime = -1.0;
	FVector2D LastOrderClickPos = FVector2D::ZeroVector;
	float AutoTime = 0.f;       // seconds on the current order, and when it gives up (blocked)
	float AutoGiveUp = 10.f;

	// double-tap a direction to run
	int32 LastTapKey = -1;
	double LastTapTime = -1.0;
	bool bTapRun = false;
	static constexpr double DoubleTapSeconds = 0.3;
	FVector2D AutoTarget = FVector2D::ZeroVector;

	// making way for the unit the player plays (MakeWay / YieldTo)
	TArray<TWeakObjectPtr<AVLKing>> WayIgnored;     // the played unit's: those its moves pass through now
	FVector2D YieldWish = FVector2D::ZeroVector;    // this frame's push
	float YieldSpeed = 0.f;
	float YieldClock = 0.f;                          // seconds since the last push
	FVector YieldHome = FVector::ZeroVector;         // where it stood before it stepped aside
	float YieldHomeYaw = 0.f;
	bool bYielding = false;
	bool bYieldReturn = false;
	TWeakObjectPtr<AVLKing> YieldFrom;               // the played unit it made way for
	/** Steps aside / back (a unit not played, with no order to walk). True if it moved this frame. */
	bool TickYield(float DeltaSeconds, FVector& OutWish);
	/** Can it step from where it stands along Dir (open ground of its own region, no water)? Rotates Dir to the first
	 *  way that can be walked; false: none. */
	bool YieldDirection(FVector2D& Dir, bool bTurn) const;
	// the hero view's double click on a unit (Alt + click twice: take control of it)
	TWeakObjectPtr<AActor> HeroLastClicked;
	double HeroLastClickTime = 0.0;
	double HeroLastOrderTime = -1.0;
	// command mode (IsCommandMode)
	bool bCommandMode = false;
	bool bCommandChain = false;             // a Shift chain is being given: the selection goes when Shift is let go
	bool bChainHeldByTest = false;
	TArray<TWeakObjectPtr<AVLKing>> CommandPlanned;     // ordered from command mode (their plan shows)
	TArray<TWeakObjectPtr<AVLKing>> CommandLastOrdered; // the last order's units (a second right click quickly: at a run)
	uint64 HeroClickFrame = 0;
	TWeakObjectPtr<AVLKing> HeroHover;
	bool bHeroHoverSelect = false;
	FVector HeroTestAim = FVector::ZeroVector;
	float HeroTestAimTime = 0.f;
	/** The point of the view the hero's commands pick at: the crosshair (the pointer when shown; vl.HeroAim's point). */
	bool HeroCrossPoint(APlayerController* PC, FVector2D& Out) const;
};
