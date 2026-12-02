#pragma once

#include "CoreMinimal.h"
#include "VLBattle.h"
#include "VLTroopShip.h"
#include "VLGalleon.generated.h"

class UStaticMesh;
class UVLFootDust;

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
 *   an order   the galleon selected, a right click on a foe's ship, building or troop (OrderAttackFromView): that is
 *              its mark before any other. Out of reach, it sails to within reach and heaves to; in reach but off its
 *              beam, it swings a broadside round to it where it lies (never while docked, never into the shore). A
 *              sailing order after that leaves the mark (it still fires on it in passing) and the ship obeys the helm.
 *   seen       a flash and a cloud of smoke at each muzzle, the ball (the catapult's stone, smaller), dust where it
 *              strikes or a white splash in the water; heard: S_CannonFire, and the stone's thud where it lands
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
	bool OrderAttack(AActor* Mark);
	/** A right click of the view on Hit with a galleon of the player's selected: true if it took it as its mark. */
	static bool OrderAttackFromView(AVLKing* Commander, AActor* Hit);
	AActor* GetMark() const { return AttackMark.Get(); }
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
