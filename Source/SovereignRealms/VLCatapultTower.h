#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VLCatapultTower.generated.h"

class AVLKing;
struct FVLBuildingState;

/**
 * THE CATAPULT TOWER'S OWN ENGINE (EVLBuilding::CatapultTower; the owner, 2026-12-09: "its own integrated catapult
 * that rests on top", "the ball ... much bigger"). Not the mobile catapult: a big torsion engine built for the deck
 * (Tools/units/catapult_tower_engine.py -> /Game/Units/CatapultTower, the rig DA_CatapultTower), on a turntable let
 * into the boards, with its own crewman (the catapult crewman's figure, CrewScale times as big, as the picture has him).
 * This component, on the tower's AVLTowerEngine (VLCatapult.h), runs it and poses all of it; the mobile catapult's
 * UVLCatapultCombat has no part in it.
 *
 *   at rest       the arm stands raised (ArmRest), a boulder burning in the bucket (sprites while there is no mark)
 *   a mark        the host's game picks it (FindMark: where the most foes stand in one blast, a foe's ship, a foe's
 *                 building, a lone troop; CatTowerMinRange .. CatTowerRange from the tower's middle), the engine turns
 *                 to it on its table, the man winds the arm down to its catch (CatTowerWindUp), pulls the lever
 *   the throw     the arm flies up against the stop bar, the frame shudders, he starts back; the boulder goes where
 *                 the mark will be when it lands (UVLSiege::LaunchFor: CatTowerBig, the tower's side and credit)
 *   reloading     (CatTowerReload) he watches it go, winds the arm down, walks to the cradle at the front, takes the
 *                 boulder that waits in it in both arms (the cradle is then empty), carries it to the bucket and
 *                 heaves it in, where it is lit; back at the crank he lets the arm up to its rest, and the next
 *                 boulder is in the cradle
 *   multiplayer   the host writes the phase, the shots' count and the mark into the tower's FVLBuildingState
 *                 (EngineNet, EngineAim: replicated, FVLNetBuilding); the joining game's engine follows them
 *   the tower falls   the arm, the crank and the lever are thrown off as rigid bodies, the rest and the man come
 *                 down with the deck
 * His hands are brought to the crank, the lever, the boulder in the cradle and in the bucket by a two-bone solve in
 * the world (so his size is only a number: CrewScale), to joints read from the rig.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLTowerCatapult : public UActorComponent
{
	GENERATED_BODY()

public:
	UVLTowerCatapult();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	FString Describe() const;
	bool IsLit() const { return Fire != 0; }

	TWeakObjectPtr<AActor> Tower;

	/** Degrees a second it turns on its table to its mark; it winds once within FaceWithin degrees of it. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float TurnRate = 70.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float FaceWithin = 5.f;

	// the arm (Tools/units/catapult_tower_engine.py: REST, COCKED, LOOSED, ARM_REACH; the rope part is 1 m)
	static constexpr float ArmRest = 28.f;
	static constexpr float ArmCocked = -24.f;
	static constexpr float ArmLoosed = 78.f;
	static constexpr float ArmReach = 315.f;
	static constexpr float RopeLength = 100.f;
	static constexpr float LooseSeconds = 0.18f;
	static constexpr float CrankTurns = 5.f;            // from the top of its swing down to its catch
	static constexpr float CrewScale = 1.25f;
	static constexpr float BoulderHalf = 62.f;          // where his hands take a boulder, from its middle (the boulder is 1.33 m across)
	// the reload, as shares of CatTowerReload
	static constexpr float WindFrom = 0.06f;            // he watches the boulder go, then winds the arm down
	static constexpr float WindTo = 0.34f;
	static constexpr float PickFrom = 0.45f;            // at the cradle: he bends to a boulder
	static constexpr float CarryFrom = 0.53f;           // ... and carries it to the bucket
	static constexpr float LiftFrom = 0.66f;            // heaves it in
	static constexpr float LoadAt = 0.76f;              // it lies in the bucket, lit
	static constexpr float RaiseFrom = 0.84f;           // back at the crank: the arm let up to its rest
	// the wind-up, as shares of CatTowerWindUp: the arm wound down, then the lever
	static constexpr float PullFrom = 0.80f;

private:
	enum class EPhase : uint8 { Ready, Winding, Loosing, Reloading };
	enum class EHold : uint8 { Rest, Crank, Lever, Pile, Bucket };
	EPhase Phase = EPhase::Ready;
	float PhaseTime = 0.f;
	bool bStoneAway = false;
	TWeakObjectPtr<AActor> Mark;
	bool bHasMark = false;              // (the joining game: the host has one)
	FVector Spot = FVector::ZeroVector; // where the mark is
	FVector AimAt = FVector::ZeroVector;
	bool bAimForced = false;            // the boulder under way was thrown on an attack-ground order (UVLBattle::ForcedAim)
	float LookIn = 0.f;
	int32 Shots = 0;
	uint8 NetSeen = 0;
	bool bNetSeenSet = false;
	int32 LookTeam = -100;
	float Creak = 0.f;
	// the figure
	bool bRigFound = false;
	int32 ChassisNode = -1, ArmNode = -1, StoneNode = -1, EmbersNode = -1, BucketNode = -1, RopeNode = -1, RopeTieNode = -1, CrankNode = -1, CrankGripNode = -1;
	int32 LeverNode = -1, LeverGripNode = -1, PileNode = -1, ShotNode = -1;
	int32 PileStoneNode = -1;           // the boulder waiting in the cradle: the one he takes
	float PileShow = 1.f;               // how much of it is there (0: it is in his arms, or thrown and the next not yet up)
	FVector ArmPivot = FVector::ZeroVector;
	float ArmAngle = ArmRest, LeverAngle = -14.f;
	float Rock = 0.f, RockRate = 0.f;
	int32 Fire = 0;
	bool bFireLite = false;
	float FireRetry = 0.f;
	// the tower falling
	bool bBroken = false;
	float DeadFor = 0.f, FallSpeed = 0.f, FootZ = 0.f;
	// the crewman
	struct FCrew
	{
		int32 Root = -1, Body = -1, Chest = -1, Head = -1, Arm[2] = { -1, -1 }, Fore[2] = { -1, -1 }, HandR = -1, Leg[2] = { -1, -1 }, Shin[2] = { -1, -1 };
		FVector BodyRest = FVector::ZeroVector, Upper[2], Lower[2], HandRest[2], LegRest[2];
		float Thigh = 33.f, Shank = 35.f;
		FVector Stand[3];               // at the crank, at the cradle, at the bucket (the figure's frame)
		FVector At = FVector::ZeroVector;
		float Yaw = 0.f, Stride = 0.f, Pace = 0.f;
		FVector LastAt = FVector::ZeroVector;
		bool bHasLast = false;
		EHold Hold[2] = { EHold::Rest, EHold::Rest };
		FVector HandFrom[2], HandNow[2];
		float HandBlend[2] = { 1.f, 1.f };
		bool bHandSet = false;
	};
	FCrew Crew;

	void FindRig(AVLKing* Unit);
	void Pose(AVLKing* Unit, float Dt);
	void PoseCrew(AVLKing* Unit, float Dt, float T);
	void ReachHand(AVLKing* Unit, int32 Side, const FVector& Goal, const FVector& Pole);
	void TendFire(AVLKing* Unit, float Dt, bool bLoad);
	FVector BucketPoint(AVLKing* Unit) const;
	void Loose(AVLKing* Unit);
	void BreakUp(AVLKing* Unit);
	AActor* FindMark(AVLKing* Unit, const FVLBuildingState& B) const;
	FVector MarkPoint(const AVLKing* Unit, const AActor* To) const;
	uint8 NetWord() const;
	void NetFollow(uint8 Net, const FVector& Aim);
};
