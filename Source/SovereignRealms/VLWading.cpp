#include "VLWading.h"
#include "VLKing.h"
#include "VLGrid.h"
#include "SovereignRealms.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<float> CVarWadeSlow(TEXT("vl.Wade.Slow"), 0.28f,
		TEXT("How much slower a unit walks in water at the full wading depth (0.28: 28% off; less in shallower water, nothing in a hand of it). 0: no slowing. Second-generation maps only"));

	FAutoConsoleCommandWithWorldAndArgs CmdWadeInfo(TEXT("vl.Wade.Info"), TEXT("vl.Wade.Info [X Y]: log the map's wading depth and every unit that stands in water (how deep, its pace); with X Y: the water, the floor and the depth at that point"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLGrid* Grid = UVLGrid::Get(World);
			if (!Grid || !Grid->IsBuilt())
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("wade: no path grid on this level"));
				return;
			}
			if (Args.Num() >= 2)
			{
				const FVector2D At(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]));
				const float Water = Grid->WaterLevelAt(FVector(At.X, At.Y, 0.f));
				const int32 Node = Grid->NearestNode(FVector(At.X, At.Y, Water > -1e29f ? Water : 0.f), 0);
				UE_LOG(LogSovereignRealms, Log, TEXT("wade at (%.0f, %.0f): water %s, floor %s, depth %.0f cm (the map wades to %.0f)"), At.X, At.Y,
					Water > -1e29f ? *FString::Printf(TEXT("%.1f"), Water) : TEXT("none"), Node != INDEX_NONE ? *FString::Printf(TEXT("%.1f (region %d)"), Grid->NodePos(Node).Z, Grid->RegionOf(Node)) : TEXT("none"),
					Node != INDEX_NONE ? Grid->WadeDepthAt(Grid->NodePos(Node)) : 0.f, Grid->GetWadeMax());
				return;
			}
			int32 Units = 0, Wading = 0;
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				++Units;
				if (It->GetWadeDepth() > 0.f)
				{
					++Wading;
					const FVector Feet = It->GetFeet();
					UE_LOG(LogSovereignRealms, Log, TEXT("wade: %s team %d at (%.0f, %.0f, %.0f) in %.0f cm of water, pace %.2f, speed %.0f"), *It->GetDisplayName(), It->Team, Feet.X, Feet.Y, Feet.Z,
						It->GetWadeDepth(), It->GetWadePace(), It->GetVelocity().Size2D());
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("wade: the map wades to %.0f cm (0: no wading here), %d of %d unit(s) in the water"), Grid->GetWadeMax(), Wading, Units);
		}));
}

float UVLWadeMovement::GetMaxSpeed() const
{
	const float Speed = Super::GetMaxSpeed();
	const AVLKing* Unit = MovementMode == MOVE_Walking ? Cast<AVLKing>(CharacterOwner) : nullptr;
	return Unit ? Speed * Unit->GetWadePace() : Speed;
}

void AVLKing::UpdateWading()
{
	if (bDead)
	{
		WadeDepth = 0.f;
		return;
	}
	const UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid)
	{
		WadeDepth = 0.f;
		WadeMax = 0.f;
		bWadeChecked = false;
		return;
	}
	const uint32 Rev = Grid->GetRevision();
	if (bMoveAsleep && bWadeChecked && WadeGridRev == Rev)
	{
		return;
	}
	// (a unit aboard a ship, on a bridge or a pier has its feet over the water: 0)
	WadeMax = Grid->GetWadeMax();
	WadeDepth = WadeMax > 0.f ? Grid->WadeDepthAt(GetFeet()) : 0.f;
	bWadeChecked = true;
	WadeGridRev = Rev;
}

float AVLKing::GetWadePace() const
{
	if (WadeDepth <= 15.f || WadeMax <= 15.f)
	{
		return 1.f;
	}
	const float Slow = FMath::Clamp(CVarWadeSlow.GetValueOnAnyThread(), 0.f, 0.8f);
	return 1.f - Slow * FMath::Clamp((WadeDepth - 15.f) / (WadeMax - 15.f), 0.f, 1.f);
}
