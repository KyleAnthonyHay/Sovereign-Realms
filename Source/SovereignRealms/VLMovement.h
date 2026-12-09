#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/CharacterMovementReplication.h"
#include "VLMovement.generated.h"

/** The move data the joining player's game sends the host (UVLMovement): the engine's, and the pace the move was made at. */
struct FVLMoveData : public FCharacterNetworkMoveData
{
	float Pace = 0.f;
	virtual void ClientFillNetworkMoveData(const FSavedMove_Character& ClientMove, ENetworkMoveType MoveType) override;
	virtual bool Serialize(UCharacterMovementComponent& CharacterMovement, FArchive& Ar, UPackageMap* PackageMap, ENetworkMoveType MoveType) override;
};

struct FVLMoveDataContainer : public FCharacterNetworkMoveDataContainer
{
	FVLMoveDataContainer();
	FVLMoveData Moves[3];
};

/**
 * Every unit's movement component (AVLKing's): the engine's, with one thing added for multiplayer. The unit a joining
 * player plays is predicted on that player's machine and replayed by the host move by move (the engine's client
 * prediction); its pace (MaxWalkSpeed: walking, running, a march's, or held down while an archer draws her bow) now
 * goes WITH EACH MOVE, so the host moves every one at the very pace it was made at, and a correction's replay of the
 * saved moves walks each at its own pace too.
 *
 * Before (2026-12-09, the owner: the away player "is having trouble controlling Jonathan" in an online match), the pace
 * went to the host by itself (AVLPlayerController::ServerSetPace, unreliable, once per change): it reached the host
 * ahead of moves still made at the old pace, or never, and every correction replayed the unacknowledged moves at the
 * new pace. At home (no lag, no loss) it did not show; online, each draw of Jonathan's bow (his pace drops to a fifth of
 * his walk while it is drawn, and comes back once it is loosed) pulled him back or threw him forward by a metre or two,
 * and a lost call left the host moving him at the wrong pace until the next change. King David changes pace only when
 * he starts or stops running.
 *
 * Nothing changes in a single-player game, for the host's own unit, or for any unit nobody plays.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLMovement : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UVLMovement();

	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	/** (the host, a move of the joining player's unit; and that player's game, replaying its saved moves) The move's own pace first. */
	virtual void MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags, const FVector& NewAccel) override;
	/** (the joining player's game) A correction's replay leaves the pace as this frame has it, not the last replayed move's. */
	virtual bool ClientUpdatePositionAfterServerUpdate() override;

private:
	FVLMoveDataContainer MoveData;
};

/** A saved move of the joining player's unit, with its pace (UVLMovement). */
class FVLSavedMove : public FSavedMove_Character
{
public:
	using Super = FSavedMove_Character;
	float Pace = 0.f;

	virtual void Clear() override;
	virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override;
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override;
	virtual bool IsImportantMove(const FSavedMovePtr& LastAckedMove) const override;
	virtual void PrepMoveFor(ACharacter* C) override;
};

class FVLPredictionData : public FNetworkPredictionData_Client_Character
{
public:
	explicit FVLPredictionData(const UCharacterMovementComponent& ClientMovement) : FNetworkPredictionData_Client_Character(ClientMovement) {}
	virtual FSavedMovePtr AllocateNewMove() override { return FSavedMovePtr(new FVLSavedMove()); }
};
