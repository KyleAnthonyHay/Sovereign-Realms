#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLCatapult.generated.h"

class AVLKing;
class UStaticMesh;
class UStaticMeshComponent;
class UVLFootDust;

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
 * Its figure (Tools/blender/assets/catapult.py, /Game/Voxel/Troops/Catapult/DA_Catapult): the parts Chassis, Arm,
 * Stone, Rope and four wheels; this component turns the wheels with the ground it covers, swings the arm, hides the
 * load while the bucket is empty and runs the rope from the winch to the arm.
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
	/** The catapults among Units throw at that spot of the ground until another order. Returns how many. */
	static int32 OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground);
	/** Is this unit a catapult with a mark (a target, or a spot of the ground)? And the target, if it is one. */
	static bool IsFighting(const AVLKing* Unit);
	static AActor* TargetOf(const AVLKing* Unit);

	void Begin(AActor* InTarget);
	void BeginGround(const FVector& Ground);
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

	// the arm (Tools/blender/assets/catapult.py: EASE, COCKED, LOOSED, ARM_REACH, ROPE_ON_ARM, ROPE_LEN)
	static constexpr float ArmEase = 30.f;
	static constexpr float ArmCocked = -8.f;
	static constexpr float ArmLoosed = 78.f;
	static constexpr float ArmReach = 175.f;
	static constexpr float RopeOnArm = 81.25f;
	static constexpr float RopeLength = 100.f;
	static constexpr float WheelRadius = 40.6f;
	static constexpr float LooseSeconds = 0.16f;       // the arm's swing from cocked to the stop bar

private:
	enum class EPhase : uint8 { Ready, Winding, Loosing, Reloading };
	TWeakObjectPtr<AActor> Target;
	bool bGround = false;
	FVector GroundAim = FVector::ZeroVector;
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

	void FindRig(AVLKing* Unit);
	void PoseRig(AVLKing* Unit, float Dt);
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
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLSiege, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** Seconds a stone is in the air over Distance cm (on the ground plane), and how high its arc rises. */
	static float FlightSeconds(float Distance);
	static float ArcHeight(float Distance);
	/** A stone leaves From for To. bReal: it does its damage where it lands (the host's; the joining game's are shown only). */
	void Launch(AVLKing* By, const FVector& From, const FVector& To, bool bReal);
	/** The blast at a point, now (Launch's landing; tests). Returns the damage done in all. */
	float Land(const FVector& At, AVLKing* By, int32 Team, float Damage, float BuildingScale, bool bReal);
	int32 NumInFlight() const { return Shots.Num(); }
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
	};
	TArray<FShot> Shots;
	FBlast Blast;
	void Puff(const FVector& At, int32 Count, float Scale);

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;
	UPROPERTY(Transient)
	TObjectPtr<UVLFootDust> Dust;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> StoneMesh;
	float DustUntil = 0.f;
	bool bMeshLooked = false;
};
