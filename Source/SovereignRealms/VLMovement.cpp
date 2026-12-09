// Every unit's movement component: the engine's, with the pace carried in each move of a unit a joining player plays
// (VLMovement.h).

#include "VLMovement.h"
#include "VLKing.h"
#include "GameFramework/Character.h"

// ------------------------------------------------------------------------------------------------ the move data

void FVLMoveData::ClientFillNetworkMoveData(const FSavedMove_Character& ClientMove, ENetworkMoveType MoveType)
{
	FCharacterNetworkMoveData::ClientFillNetworkMoveData(ClientMove, MoveType);
	Pace = static_cast<const FVLSavedMove&>(ClientMove).Pace;      // (every saved move is ours: FVLPredictionData)
}

bool FVLMoveData::Serialize(UCharacterMovementComponent& CharacterMovement, FArchive& Ar, UPackageMap* PackageMap, ENetworkMoveType MoveType)
{
	const bool bOk = FCharacterNetworkMoveData::Serialize(CharacterMovement, Ar, PackageMap, MoveType);
	Ar << Pace;
	return bOk && !Ar.IsError();
}

FVLMoveDataContainer::FVLMoveDataContainer()
{
	NewMoveData = &Moves[0];
	PendingMoveData = &Moves[1];
	OldMoveData = &Moves[2];
}

// ------------------------------------------------------------------------------------------------ the saved move

void FVLSavedMove::Clear()
{
	Super::Clear();
	Pace = 0.f;
}

void FVLSavedMove::SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData)
{
	Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);
	const UCharacterMovementComponent* Move = C ? C->GetCharacterMovement() : nullptr;
	Pace = Move ? Move->MaxWalkSpeed : 0.f;
}

bool FVLSavedMove::CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const
{
	if (Pace != static_cast<const FVLSavedMove*>(NewMove.Get())->Pace)
	{
		return false;               // (two moves at two paces are two moves)
	}
	return Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
}

bool FVLSavedMove::IsImportantMove(const FSavedMovePtr& LastAckedMove) const
{
	if (LastAckedMove.IsValid() && static_cast<const FVLSavedMove*>(LastAckedMove.Get())->Pace != Pace)
	{
		return true;                // (a change of pace: sent again until the host has it)
	}
	return Super::IsImportantMove(LastAckedMove);
}

void FVLSavedMove::PrepMoveFor(ACharacter* C)
{
	Super::PrepMoveFor(C);
	if (UCharacterMovementComponent* Move = C ? C->GetCharacterMovement() : nullptr)
	{
		Move->MaxWalkSpeed = Pace;  // (replayed at the pace it was made at)
	}
}

// ------------------------------------------------------------------------------------------------ the component

UVLMovement::UVLMovement()
{
	SetNetworkMoveDataContainer(MoveData);
}

FNetworkPredictionData_Client* UVLMovement::GetPredictionData_Client() const
{
	if (ClientPredictionData == nullptr)
	{
		UVLMovement* MutableThis = const_cast<UVLMovement*>(this);
		MutableThis->ClientPredictionData = new FVLPredictionData(*this);
	}
	return ClientPredictionData;
}

void UVLMovement::MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags, const FVector& NewAccel)
{
	// the move's own pace: the host's copy moves it exactly as the joining game did (never faster than the unit runs:
	// the host does not take a pace it could not have)
	if (const FVLMoveData* Data = static_cast<const FVLMoveData*>(GetCurrentNetworkMoveData()); Data && FMath::IsFinite(Data->Pace))
	{
		float Pace = FMath::Max(Data->Pace, 0.f);
		if (const AVLKing* Unit = Cast<AVLKing>(CharacterOwner))
		{
			Pace = FMath::Min(Pace, FMath::Max(Unit->RunSpeed, Unit->WalkSpeed));
		}
		MaxWalkSpeed = Pace;
	}
	Super::MoveAutonomous(ClientTimeStamp, DeltaTime, CompressedFlags, NewAccel);
}

bool UVLMovement::ClientUpdatePositionAfterServerUpdate()
{
	// (each replayed move set its own pace: this frame's, as the unit set it before its movement ticked, comes back)
	const float Now = MaxWalkSpeed;
	const bool bReplayed = Super::ClientUpdatePositionAfterServerUpdate();
	MaxWalkSpeed = Now;
	return bReplayed;
}
