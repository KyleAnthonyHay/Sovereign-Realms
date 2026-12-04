// Spread round a building (the owner, 2026-12-01): "When we have a lot of troops fighting one thing, they need to spread
// out at the target ... where it's one building, they should also spread out across the surface area of that building."
// Thirty swordsmen sent at a building all went for the point of its walls nearest them (rings round that one point):
// one heap at one corner. Now each side keeps places round every building it attacks (UVLBattle::SiegeSlot):
//
//   blades    three rows along the footprint's edge (its mesh's box turned with it, the corners rounded), 70, 170 and
//             270 cm out, every place within a blow's reach (UVLSwordsmanCombat: a blow reaches 325 cm from the box),
//             SiegeSpacing apart, the rows staggered. The front row is worth SiegeRowCost cm of walking more than the
//             next, so a crowd wraps round the walls before it stands two deep
//   bows      one row at the distance an archer stands from it (UVLArcherCombat::Approach), BowSpacing apart: each her
//             own spot round it, not all on one line
//   a mine    set into a mountain (tagged Mounded): its front only, where it can be struck (UVLBattle::DistanceTo)
//
// A unit is given the free place nearest it, keeps it while it attacks that building, and gives it up when it falls or
// goes for something else (looked at when somebody asks: no bookkeeping per tick). A place whose ground is no ground of
// the unit's (water, a cliff, another building: no node of the path grid there, or another region) is never given; one
// a unit could not get to (bNext: its approach made no headway) is passed over by everyone for BlockedSeconds. The
// ground is looked at again every 10 s (buildings rise and fall). Console: vl.SiegeSlots.

#include "VLBattle.h"
#include "SovereignRealms.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLSwordsmanCombat.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	constexpr float SiegeRowOut[3] = { 70.f, 170.f, 270.f };
	constexpr float SiegeSpacing = 110.f;
	constexpr float SiegeRowCost = 1800.f;
	constexpr float BowSpacing = 170.f;
	constexpr double BlockedSeconds = 8.0;
	constexpr double ForgetSeconds = 60.0;
	constexpr double GroundSeconds = 10.0;

	/** What the unit is attacking (its sword's, its bow's, its catapult's target). */
	const AActor* SiegeTarget(const AVLKing* U)
	{
		AVLKing* M = const_cast<AVLKing*>(U);
		if (const UVLSwordsmanCombat* S = UVLSwordsmanCombat::For(M, false); S && S->IsAttacking())
		{
			return S->GetTarget();
		}
		if (const UVLArcherCombat* A = UVLArcherCombat::For(M, false); A && A->IsAttacking())
		{
			return A->GetTarget();
		}
		return UVLCatapultCombat::IsFighting(M) ? UVLCatapultCombat::TargetOf(M) : nullptr;
	}

	int32 RegionUnder(const UVLGrid* Grid, const FVector& Feet)
	{
		int32 N = Grid->NodeAt(Feet);
		if (N == INDEX_NONE)
		{
			N = Grid->NearestNode(Feet, 4);
		}
		return N == INDEX_NONE ? 0 : Grid->RegionOf(N);
	}
}

void UVLBattle::MakeSiegeRing(FSiegeRing& R) const
{
	const AActor* A = R.Building.Get();
	const UStaticMeshComponent* SMC = A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr;
	if (!SMC || !SMC->GetStaticMesh())
	{
		return;
	}
	// the footprint: the mesh's box turned with it (as UVLBattle::DistanceTo measures), on the ground plane
	const FTransform T = SMC->GetComponentTransform();
	const FBox Local = SMC->GetStaticMesh()->GetBoundingBox();
	const FVector Scale = T.GetScale3D().GetAbs();
	const FVector C = T.TransformPosition(FVector(Local.GetCenter().X, Local.GetCenter().Y, Local.Min.Z));
	const FVector AX = T.GetUnitAxis(EAxis::X).GetSafeNormal2D();
	const FVector AY = T.GetUnitAxis(EAxis::Y).GetSafeNormal2D();
	const float HX = Local.GetExtent().X * Scale.X, HY = Local.GetExtent().Y * Scale.Y;
	const bool bMounded = A->ActorHasTag(TEXT("Mounded"));
	auto Add = [&](float X, float Y, uint8 Row)
	{
		R.Points.Add(FVector(C.X, C.Y, C.Z) + AX * X + AY * Y);
		R.Row.Add(Row);
	};
	const int32 Rows = R.bRanged ? 1 : UE_ARRAY_COUNT(SiegeRowOut);
	const float Spacing = R.bRanged ? BowSpacing : SiegeSpacing;
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		const float D = R.bRanged ? R.Out : SiegeRowOut[Row];
		const float Stagger = (Row % 2) ? 0.5f : 0.f;
		if (bMounded)
		{
			// (a mine in a mountain: its front, local +Y, a step in from its corners)
			const float Half = FMath::Max(HX - 150.f, 0.f);
			for (float X = -Half + Stagger * Spacing; X <= Half + 1.f; X += Spacing)
			{
				Add(X, HY + D, uint8(Row));
			}
			continue;
		}
		// the footprint's edge D out, its corners rounded: four sides and four quarter circles, walked round by length
		const float Side[4] = { 2.f * HX, 2.f * HY, 2.f * HX, 2.f * HY };
		const float Arc = 0.5f * PI * D;
		const float Total = 2.f * Side[0] + 2.f * Side[1] + 4.f * Arc;
		const int32 N = FMath::Max(4, FMath::FloorToInt(Total / Spacing));
		const float Step = Total / float(N);
		for (int32 i = 0; i < N; ++i)
		{
			float S = (float(i) + Stagger) * Step;
			// top (+Y) left to right, the corner, right side down, the corner, bottom right to left, the corner, left up
			const FVector2D Start[4] = { FVector2D(-HX, HY + D), FVector2D(HX + D, HY), FVector2D(HX, -HY - D), FVector2D(-HX - D, -HY) };
			const FVector2D Dir[4] = { FVector2D(1.f, 0.f), FVector2D(0.f, -1.f), FVector2D(-1.f, 0.f), FVector2D(0.f, 1.f) };
			const FVector2D Corner[4] = { FVector2D(HX, HY), FVector2D(HX, -HY), FVector2D(-HX, -HY), FVector2D(-HX, HY) };
			const float From[4] = { 0.5f * PI, 0.f, -0.5f * PI, PI };
			FVector2D P = Start[0];
			for (int32 k = 0; k < 4; ++k)
			{
				if (S <= Side[k])
				{
					P = Start[k] + Dir[k] * S;
					break;
				}
				S -= Side[k];
				if (S <= Arc || k == 3)
				{
					const float Ang = From[k] - FMath::Min(S, Arc) / FMath::Max(D, 1.f);
					P = Corner[k] + FVector2D(FMath::Cos(Ang), FMath::Sin(Ang)) * D;
					break;
				}
				S -= Arc;
			}
			Add(P.X, P.Y, uint8(Row));
		}
	}
	R.Spot = R.Points;
	R.Region.Init(INDEX_NONE, R.Points.Num());
	R.Holder.SetNum(R.Points.Num());
	R.BlockedUntil.Init(-1.0, R.Points.Num());
}

void UVLBattle::CheckSiegeGround(FSiegeRing& R) const
{
	const UVLGrid* Grid = UVLGrid::Get(this);
	const UWorld* World = GetWorld();
	R.CheckedAt = World ? World->GetTimeSeconds() : 0.0;
	if (!Grid || !Grid->IsBuilt())
	{
		return;
	}
	// a place stands on ground a unit can stand on (a node of the path grid in its cell or the next, within reach of a
	// blow still for a blade's), else it is no place: water, a cliff, another building, a prop
	const float Snap = R.bRanged ? 120.f : 50.f;
	const float Rise = R.bRanged ? 1500.f : 350.f;
	for (int32 i = 0; i < R.Points.Num(); ++i)
	{
		const int32 N = Grid->NearestNode(R.Points[i], R.bRanged ? 2 : 1);
		const FVector At = N != INDEX_NONE ? Grid->NodePos(N) : FVector::ZeroVector;
		if (N != INDEX_NONE && FVector::Dist2D(At, R.Points[i]) <= Snap && FMath::Abs(At.Z - R.Points[i].Z) <= Rise)
		{
			R.Spot[i] = At;
			R.Region[i] = Grid->RegionOf(N);
		}
		else
		{
			R.Region[i] = INDEX_NONE;
		}
	}
}

bool UVLBattle::HoldsSiegeSlot(const FSiegeRing& R, int32 i, const AVLKing* Asking) const
{
	const AVLKing* H = R.Holder[i].Get();
	return H && H != Asking && H->IsAlive() && SiegeTarget(H) == R.Building.Get();
}

bool UVLBattle::SiegeSlot(const AVLKing* Unit, const AActor* Building, bool bRanged, float Out, bool bNext, FVector& OutPoint)
{
	const FVLBuildingState* B = FindBuilding(Building);
	UVLGrid* Grid = UVLGrid::Get(this);
	const UWorld* World = GetWorld();
	if (!Unit || !B || !B->IsAlive() || !Grid || !World || !Grid->EnsureBuilt())
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	SiegeRings.RemoveAll([this, Now](const FSiegeRing& R) { return !R.Building.IsValid() || !IsAlive(R.Building.Get()) || Now - R.UsedAt > ForgetSeconds; });
	FSiegeRing* Ring = nullptr;
	for (FSiegeRing& R : SiegeRings)
	{
		if (R.Building.Get() == Building && R.Team == Unit->Team && R.bRanged == bRanged && (!bRanged || FMath::Abs(R.Out - Out) < 60.f))
		{
			Ring = &R;
		}
		else
		{
			// (one attacks one building at a time: its places round any other are free again)
			for (TWeakObjectPtr<AVLKing>& H : R.Holder)
			{
				if (H.Get() == Unit)
				{
					H = nullptr;
				}
			}
		}
	}
	if (!Ring)
	{
		Ring = &SiegeRings.AddDefaulted_GetRef();
		Ring->Building = const_cast<AActor*>(Building);
		Ring->Team = Unit->Team;
		Ring->bRanged = bRanged;
		Ring->Out = Out;
		MakeSiegeRing(*Ring);
	}
	FSiegeRing& R = *Ring;
	R.UsedAt = Now;
	if (R.Points.Num() == 0)
	{
		return false;
	}
	if (Now - R.CheckedAt > GroundSeconds)
	{
		CheckSiegeGround(R);
	}
	const int32 Mine = R.Holder.IndexOfByKey(Unit);
	if (Mine != INDEX_NONE && !bNext && R.Region[Mine] != INDEX_NONE && R.BlockedUntil[Mine] <= Now)
	{
		OutPoint = R.Spot[Mine];
		return true;
	}
	if (Mine != INDEX_NONE)
	{
		R.Holder[Mine] = nullptr;
		if (bNext)
		{
			R.BlockedUntil[Mine] = Now + BlockedSeconds;     // (it could not get there: nobody tries it for a while)
		}
	}
	// the free place nearest it on its own ground; the front row first (a crowd wraps round the walls)
	const FVector Feet = Unit->GetFeet();
	const int32 Land = RegionUnder(Grid, Feet);
	int32 Best = INDEX_NONE;
	float BestScore = TNumericLimits<float>::Max();
	for (int32 Pass = 0; Pass < 2 && Best == INDEX_NONE; ++Pass)
	{
		for (int32 i = 0; i < R.Points.Num(); ++i)
		{
			if (R.Region[i] == INDEX_NONE || (Land > 0 && R.Region[i] != Land) || (Pass == 0 && R.BlockedUntil[i] > Now) || (bNext && i == Mine) || HoldsSiegeSlot(R, i, Unit))
			{
				continue;
			}
			const float Score = float(FVector::Dist2D(Feet, R.Spot[i])) + float(R.Row[i]) * SiegeRowCost;
			if (Score < BestScore)
			{
				BestScore = Score;
				Best = i;
			}
		}
	}
	if (Best == INDEX_NONE)
	{
		return false;                // (every place taken or none on its ground: the caller's own way)
	}
	R.Holder[Best] = const_cast<AVLKing*>(Unit);
	OutPoint = R.Spot[Best];
	return true;
}

void UVLBattle::ReleaseSiegeSlot(const AVLKing* Unit)
{
	for (FSiegeRing& R : SiegeRings)
	{
		for (TWeakObjectPtr<AVLKing>& H : R.Holder)
		{
			if (H.Get() == Unit)
			{
				H = nullptr;
			}
		}
	}
}

void UVLBattle::LogSiegeSlots() const
{
	for (const FSiegeRing& R : SiegeRings)
	{
		const AActor* A = R.Building.Get();
		if (!A)
		{
			continue;
		}
		FVector C, Extent;
		A->GetActorBounds(true, C, Extent);
		int32 Places = 0, Held = 0, AtPlace = 0;
		int32 PerRow[3] = { 0, 0, 0 };
		TArray<float> Angles, UnitAngles;
		float Nearest = TNumericLimits<float>::Max();
		TArray<FVector> Taken;
		for (int32 i = 0; i < R.Points.Num(); ++i)
		{
			Places += R.Region[i] != INDEX_NONE ? 1 : 0;
			if (!HoldsSiegeSlot(R, i, nullptr))
			{
				continue;
			}
			const AVLKing* H = R.Holder[i].Get();
			++Held;
			PerRow[FMath::Min(int32(R.Row[i]), 2)]++;
			AtPlace += FVector::Dist2D(H->GetFeet(), R.Spot[i]) < 150.f ? 1 : 0;
			Angles.Add(FMath::RadiansToDegrees(FMath::Atan2(R.Spot[i].Y - C.Y, R.Spot[i].X - C.X)));
			UnitAngles.Add(FMath::RadiansToDegrees(FMath::Atan2(H->GetFeet().Y - C.Y, H->GetFeet().X - C.X)));
			for (const FVector& P : Taken)
			{
				Nearest = FMath::Min(Nearest, float(FVector::Dist2D(P, R.Spot[i])));
			}
			Taken.Add(R.Spot[i]);
		}
		// how far round the building they go: 360 less the widest gap between two of them
		auto Round = [](TArray<float> V)
		{
			if (V.Num() < 2)
			{
				return 0.f;
			}
			V.Sort();
			float Gap = 360.f - (V.Last() - V[0]);
			for (int32 i = 1; i < V.Num(); ++i)
			{
				Gap = FMath::Max(Gap, V[i] - V[i - 1]);
			}
			return 360.f - Gap;
		};
		UE_LOG(LogSovereignRealms, Log, TEXT("siege: %s, team %d, %s: %d of %d place(s) held (rows %d/%d/%d), %d at their place; the places go %.0f deg round it, the units %.0f deg; the nearest two places %.0f cm apart"),
			*A->GetName(), R.Team, R.bRanged ? *FString::Printf(TEXT("bows at %.0f cm"), R.Out) : TEXT("blades"), Held, Places, PerRow[0], PerRow[1], PerRow[2], AtPlace,
			Round(Angles), Round(UnitAngles), Taken.Num() > 1 ? Nearest : 0.f);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("siege: %d ring(s)"), SiegeRings.Num());
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdSiegeSlots(TEXT("vl.SiegeSlots"), TEXT("log each side's places round the buildings it attacks (who holds them, how far round the building they go)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (const UVLBattle* Battle = UVLBattle::Get(World))
			{
				Battle->LogSiegeSlots();
			}
		}));
}
