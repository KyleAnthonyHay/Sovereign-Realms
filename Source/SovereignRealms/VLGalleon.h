#pragma once

#include "CoreMinimal.h"
#include "VLBattle.h"
#include "VLTroopShip.h"
#include "VLGalleon.generated.h"

class UStaticMesh;
class UVLFootDust;

/** (2026-12-03) What a galleon's ball came down on (AVLGalleon::OnBallImpact). */
enum class EVLCannonHit : uint8
{
	Water,          // open water: a miss (a splash)
	Ground,         // the land, a quay, a rock: a miss (dust)
	Ship,           // a foe's hull
	Building,       // a foe's building (one or more)
	Troops,         // a foe's troops in its blast (no building, no ship)
};

/** At (where it landed), What, Struck (the ship or the first building struck; null for troops and misses), Team (the
 *  galleon's side). Called in every game, the joining one too (its balls are harmless there: What is Water or Ground). */
DECLARE_MULTICAST_DELEGATE_FourParams(FVLCannonImpact, const FVector& /*At*/, EVLCannonHit /*What*/, AActor* /*Struck*/, int32 /*Team*/);

/** Multiplayer: a broadside the host's galleon fired, for the joining game to show (its balls fly there, harmless). */
USTRUCT()
struct FVLGalleonVolley
{
	GENERATED_BODY()

	/** one more with every broadside */
	UPROPERTY()
	uint8 Count = 0;

	/** +1 starboard, -1 port */
	UPROPERTY()
	int8 Side = 1;

	UPROPERTY()
	FVector_NetQuantize10 Aim;

	bool operator==(const FVLGalleonVolley& O) const { return Count == O.Count && Side == O.Side && Aim == O.Aim; }
};

/**
 * THE GALLEON (2026-12-01, the owner: "Make this boat, it should be able to shoot cannons. It loads slightly more but
 * should be expensive, more expensive than the other boat"; SM_Galleon, Tools/blender/assets/galleon.py).
 *
 * A troop ship with guns: everything the troop ship does (AVLTroopShip: boarding by its gangplank, sailing, patrols,
 * docking, unloading, its hull's health and sinking, the replication of all of it, saved games) it does the same, by
 * the same code and the troop ship's own plan of the hull (VLTroopShipDeck.inl: the model keeps its entry ports and
 * its main deck where the troop ship has them). What is its own:
 *
 *   room       Capacity soldiers (28: the troop ship's 24 and 4) and the heroes on its stern castle (VLGalleonDeck.inl)
 *   hull       GalleonHealth (4800; the troop ship's 3200)
 *   price      Cost(): 600 gold + 300 food (480 + 240 before VLRules::PriceScale), twice the troop ship's at the
 *              harbour (UVLHarbours::ShipCost: 300 + 150). Buy() pays and puts it at a free berth; SpawnAtBerth() is
 *              the same without the price (the harbour's panel calls one of them; vl.Galleon buy / spawn)
 *   GUNS       six a side (VLGalleonDeck::Guns). Each side fires by itself at a foe's thing that BEARS on it: within
 *              GunRange (36 m: a bow's 31 m and a little) of the side and no more than ArcDegrees off the beam of the
 *              row of guns. A foe's ship first, then its troops and its buildings by distance (what the player's own
 *              fog hides is not fired at). A broadside is a ripple, a gun every RippleGap from the bow aft, each ball
 *              aimed afresh at the mark; then that side reloads for ReloadSeconds. The two sides fire and reload apart.
 *   a ball     flies a flat arc (BallSpeed) to where the mark was when its gun fired, off by a little. Where it lands:
 *              a foe's ship whose hull it meets takes BallShip; else every foe's building it lands in or right by
 *              takes BallBuilding (as a stone's blow, not scaled down as an arrow's is), and the foe's troops within
 *              BallSplash take BallUnit (in full within BallCore, less to the rim). Nothing of its own side is hurt.
 *   an order   the galleon selected, a right click on a foe's ship, building or troop (OrderAttackFromView; in the
 *              overview, or in the hero view's command mode, R: a left click on the ship selects it): that is its mark
 *              before any other (2026-12-03, the owner: "explicit targeting of enemy ships, buildings, and troops"; a
 *              PURSUIT, OrderAttack(Mark, true)). Out of reach (or docked and off its beam), it sails to a point of
 *              open water with room all round within its guns' reach of the mark (FindStand: never so near a shore
 *              that it docks there), and heaves to there; in reach but off its beam, it swings a broadside round to
 *              it where it lies. A mark that moves (a ship, troops) is followed: the course is laid anew as it goes.
 *              Meanwhile the side the mark lies on keeps its broadside for it (the other side fires at what bears).
 *              The order ends when the mark is destroyed, when no water is in reach of it (an alert: out of reach),
 *              or with another order (a sailing order leaves the mark: it is still fired on in passing). The guns
 *              lead a mark that moves (its way times the ball's flight). The enemy's commander gives the older,
 *              plain order (OrderAttack(Mark): it sails the ship itself, VLAIFleet.cpp; the ship only swings).
 *   seen       a flash and a cloud of smoke at each muzzle, the ball (the catapult's stone, smaller), dust where it
 *              strikes (with sparks where it struck a foe) or a white splash in the water; heard: S_CannonFire, and
 *              the stone's thud where it lands. OnBallImpact is told of every landing (the hook for a Niagara
 *              impact: bound, the built-in puffs where it lands are left out; the muzzles' are kept)
 *   multiplayer the host aims, fires and deals the damage (as a ship's hull and the arrows). The joining game is told
 *              of each broadside (NetVolley) and shows its flashes, smoke and balls, with no damage; its sounds come
 *              from the host (UVLBattle::PlayAt). Its player's attack order goes to the host (EVLNetShipAsk::Attack).
 *
 * Console: vl.Galleon (VLGalleon.cpp); the ship's own commands (vl.Ship #n ...) take a galleon as any ship.
 */
UCLASS()
class SOVEREIGNREALMS_API AVLGalleon : public AVLTroopShip
{
	GENERATED_BODY()

public:
	AVLGalleon();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- what the kind changes of a troop ship (AVLTroopShip: "kinds of ship")
	virtual uint8 ShipKind() const override { return 1; }
	virtual int32 GetCapacity() const override;
	virtual float GetMaxHealth() const override { return GalleonHealth; }
	virtual const TCHAR* KindName() const override { return TEXT("Galleon"); }
	virtual const TCHAR* HullMeshPath() const override { return TEXT("/Game/Voxel/Meshes/SM_Galleon.SM_Galleon"); }
	virtual void PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const override;
	virtual void NetAskMore(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag) override;

	// ---- the rules
	static constexpr float GalleonHealth = 4800.f;
	static constexpr int32 GoldBase = 480;             // before VLRules::PriceScale: 600 gold + 300 food
	static constexpr int32 FoodBase = 240;
	static FVLCost Cost();
	static constexpr float GunRange = 3600.f;          // cm from its side (an archer's bow: 3120)
	static constexpr float ArcDegrees = 50.f;          // off the beam, from the nearest gun of the row
	static constexpr float ReloadSeconds = 6.f;        // a side, after its broadside
	static constexpr float RippleGap = 0.16f;          // seconds between two guns of a broadside
	static constexpr float BallSpeed = 3400.f;         // cm a second over the water
	static constexpr float BallShip = 110.f;           // a ball to a hull (a broadside: 660 of a troop ship's 3200)
	static constexpr float BallBuilding = 100.f;       // ... to a building it lands in or by
	static constexpr float BallUnit = 70.f;            // ... to a soldier at its heart
	static constexpr float BallSplash = 230.f;
	static constexpr float BallCore = 90.f;
	static constexpr float BallEdgeShare = 0.3f;
	static constexpr float BallBuildingReach = 180.f;

	// ---- buying one (the host's, or the single-player game's)
	/** A galleon for Team at a free berth within Radius of Near (alongside, as the level's own ships are put), free of
	 *  charge. Null: no berth there, or the joining game. */
	static AVLGalleon* SpawnAtBerth(const UObject* WorldContext, int32 Team, const FVector& Near, float Radius = 4500.f);
	/** The same, paid for by Team (Cost()). Null: it cannot pay, or no berth (nothing is spent then). */
	static AVLGalleon* Buy(const UObject* WorldContext, int32 Team, const FVector& Near, bool bQuiet = false, float Radius = 4500.f);

	// ---- its guns
	/** That foe's thing is its mark before any other; it sails or swings to bring a broadside to it. False: not a
	 *  living foe's. (The joining game: asked of the host.) */
	bool OrderAttack(AActor* Mark, bool bPursue = false);
	/** A right click of the view on Hit with a galleon of the player's selected: true if it took it as its mark (a
	 *  pursuit: OrderAttack(Hit, true)). */
	static bool OrderAttackFromView(AVLKing* Commander, AActor* Hit);
	/** The player's galleon that is the selection, or null (AVLTroopShip::Selected, a galleon). */
	static AVLGalleon* SelectedGalleon(const UObject* WorldContext);
	/** Can it take that as its mark (a living foe's ship, building or troop)? */
	bool CanMark(const AActor* A) const { return IsFoe(A); }
	/** "Barracks", "Troop Ship", "Swordsman": what a mark is called on the screen. */
	static FString MarkName(const UObject* WorldContext, const AActor* Mark);
	AActor* GetMark() const { return AttackMark.Get(); }
	/** Its ordered mark is being pursued (sailed to, swung to): the player's order, not yet over. */
	bool IsPursuing() const { return bManeuver && bPursue && AttackMark.IsValid(); }
	/** A point of open water with room all round (a hull lies there in any heading, and a course ending there does not
	 *  dock) within its guns' reach of Mark, the nearest it that it can sail to; else nearer the shore (bOutClose: 11 m of
	 *  room, the course there held off docking). False: none (out of reach). */
	bool FindStand(const AActor* Mark, FVector2D& Out, bool* bOutClose = nullptr) const;
	/** "Target: Barracks, 42 m: closing in" for the panel (empty: no mark). */
	FString DescribeMark() const;
	/** (2026-12-03) Told of every ball that lands (both games): the hook for impact effects (the vfx agent's Niagara).
	 *  Bound, the built-in puffs where balls land are left out. */
	static FVLCannonImpact OnBallImpact;
	void ClearMark();
	/** Seconds until that side (+1 starboard, -1 port) can fire again (0: loaded). */
	float GetReload(int32 Side) const { return FMath::Max(Reload[Side > 0 ? 0 : 1], 0.f); }
	/** "Guns: port ready, starboard 4 s." for the panel. */
	FString DescribeGuns() const;
	/** A broadside of that side at a point, now, loaded or not (tests: vl.Galleon fire). */
	void FireAt(int32 Side, const FVector& Point);
	int32 GetVolleys() const { return Volleys; }
	int32 GetBallsLanded() const { return BallsLanded; }
	float GetDamageDone() const { return DamageDone; }

private:
	struct FBall
	{
		FVector From = FVector::ZeroVector, To = FVector::ZeroVector;
		float Time = 0.f, Flight = 1.f, Apex = 100.f;
		bool bReal = false;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
	};
	struct FRipple
	{
		int32 Next = -1;                    // the gun to fire next (from the bow aft), -1: none
		float Wait = 0.f;
		TWeakObjectPtr<AActor> Mark;
		FVector Aim = FVector::ZeroVector;
		bool bReal = false;
	};
	TArray<FBall> Balls;
	FRipple Ripple[2];                      // [0] starboard, [1] port
	float Reload[2] = { 0.f, 0.f };
	float Look[2] = { 0.3f, 0.6f };         // seconds to that side's next look for a mark
	TWeakObjectPtr<AActor> AttackMark;
	bool bManeuver = false;                 // it may sail and swing for its mark (an order not yet overridden)
	bool bApproached = false;
	FVector ApproachGoal = FVector::ZeroVector;
	bool bPursue = false;                   // (2026-12-03) the player's order: it sails to a stand within reach and follows the mark
	int32 PursueTries = 0;                  // ... stands sailed to (or swings stopped by the shore) without the mark coming to bear
	float PlanAge = 1e3f;                   // ... seconds since the course to a stand was laid
	FVector PlanMarkAt = FVector::ZeroVector;   // ... where the mark was then
	float PursueLog = 0.f;
	int32 SwingWay = 0;
	bool bHolding = false;                  // ... in reach where it lies, no better water: it holds there (logged once)                     // ... the way it swings its broadside round (+1, -1; 0: not yet)
	int32 Volleys = 0, BallsLanded = 0;
	float DamageDone = 0.f;
	FTimerHandle GunTimer;

	UPROPERTY(ReplicatedUsing = OnRep_NetVolley)
	FVLGalleonVolley NetVolley;
	UFUNCTION()
	void OnRep_NetVolley();
	bool bVolleySeen = false;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;
	UPROPERTY(Transient)
	TObjectPtr<UVLFootDust> Smoke;
	UPROPERTY(Transient)
	TObjectPtr<UVLFootDust> Flash;
	UPROPERTY(Transient)
	TObjectPtr<UVLFootDust> Dust;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> BallMesh;
	bool bFxReady = false;
	float FxUntil = 0.f;

	void TickGuns();
	void TickHost(float Dt);
	void Maneuver(float Dt);
	/** The player's order: sail to a stand, follow, swing (see the class comment). */
	void Pursue(float Dt, AActor* Mark);
	/** The order is over: why, in the log and (out of reach) an alert for the player's. */
	void EndPursuit(const TCHAR* Why, bool bAlert);
	/** Where a ball aimed at Mark from From should go so as to meet it: its way times the flight. */
	FVector Lead(const AActor* Mark, const FVector& From, const FVector& Aim) const;
	void EnsureFx();
	FVector Muzzle(int32 Gun, int32 Side) const;
	/** Does that point bear on that side's guns (see the class comment)? OutDist: cm from the row of guns. */
	bool Bears(const FVector& Point, int32 Side, float* OutDist = nullptr) const;
	/** Where a gun at From aims for a mark. */
	FVector AimFor(const AActor* Mark, const FVector& From) const;
	bool IsFoe(const AActor* A) const;
	AActor* FindMark(int32 Side) const;
	/** The foe's thing at (or nearest within Reach of) a point of the world: the joining player's click. */
	AActor* FindMarkAt(const FVector& Point, float Reach = 1500.f) const;
	void StartRipple(int32 Side, AActor* Mark, const FVector& Aim, bool bReal);
	void FireGun(int32 Gun, int32 Side, const FVector& Aim, bool bReal, bool bUnitMark);
	void Land(const FBall& Ball);
};
