#include "VLCommand.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "SovereignRealms.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLTroop.h"
#include "VLSwordsmanCombat.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLBattle.h"
#include "VLConstruction.h"
#include "VLTroopShip.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"

namespace
{
	constexpr float Spacing = 125.f;        // between units in a formation: two capsule radii and a gap

	TAutoConsoleVariable<int32> CVarFormationReform(TEXT("vl.Formation.Reform"), 1,
		TEXT("1: a formation whose fight is over walks back into its places and faces its way (UVLCommand::HoldsFormation); 0: each stands where its fight ended"));
	// (defined with the standing orders below)
	bool IsFightingNow(const AVLKing* U);
	bool PlayedByHand(const AVLKing* U);
	FVector Centroid(const TArray<AVLKing*>& Units);

	bool ParseLookout(const AActor* Tower, float& FloorZ, FBox2D& Free)
	{
		if (!Tower)
		{
			return false;
		}
		for (const FName& Tag : Tower->Tags)
		{
			const FString S = Tag.ToString();
			if (S.StartsWith(TEXT("Lookout:")))
			{
				TArray<FString> V;
				S.Mid(8).ParseIntoArray(V, TEXT(";"));
				if (V.Num() >= 5)
				{
					// metres in the mesh's own space with +Y north (Blender) -> centimetres, Unreal's +Y south
					FloorZ = FCString::Atof(*V[0]) * 100.f;
					const float X0 = FCString::Atof(*V[1]) * 100.f, Y0 = FCString::Atof(*V[2]) * 100.f, X1 = FCString::Atof(*V[3]) * 100.f, Y1 = FCString::Atof(*V[4]) * 100.f;
					Free = FBox2D(FVector2D(FMath::Min(X0, X1), FMath::Min(-Y0, -Y1)), FVector2D(FMath::Max(X0, X1), FMath::Max(-Y0, -Y1)));
					return true;
				}
			}
		}
		return false;
	}

	/** The posts of a lookout, in the order they are manned: the middles of its four sides, then its corners. */
	bool PostLocal(const FBox2D& Free, int32 Post, FVector2D& Out, FVector2D& Outward)
	{
		static const FVector2D Where[8] = { {0, 1}, {1, 0}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1} };
		if (Post < 0 || Post >= 8)
		{
			return false;
		}
		const FVector2D Half = Free.GetSize() * 0.5f - FVector2D(60.f, 60.f);     // a step in from the rail
		Out = Free.GetCenter() + Where[Post] * Half;
		Outward = Where[Post].GetSafeNormal();
		return Half.X > 0.f && Half.Y > 0.f;
	}
}

UVLCommand* UVLCommand::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLCommand>() : nullptr;
}

bool UVLCommand::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

// ------------------------------------------------------------------------------------------------ selection

void UVLCommand::GetSelection(TArray<AVLKing*>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<AVLKing>& U : Selection)
	{
		if (U.IsValid() && U->IsAlive())
		{
			Out.Add(U.Get());
		}
	}
}

int32 UVLCommand::NumSelected() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<AVLKing>& U : Selection)
	{
		N += (U.IsValid() && U->IsAlive()) ? 1 : 0;
	}
	return N;
}

bool UVLCommand::IsSelected(const AVLKing* Unit) const
{
	return Unit && Selection.Contains(Unit);
}

void UVLCommand::Select(const TArray<AVLKing*>& Units, bool bAdd)
{
	if (!bAdd)
	{
		Selection.Reset();
	}
	for (AVLKing* U : Units)
	{
		if (U && U->IsAlive() && UVLBattle::Commands(U->Team) && !U->bTowerGuard && !AVLTroopShip::Of(U))        // the player commands only their own (dev mode: the sides its control switch gives) (not a tower's own archers, nor those aboard a ship: 2026-12-01)
		{
			Selection.AddUnique(U);
		}
	}
}

void UVLCommand::Toggle(AVLKing* Unit)
{
	if (!Unit || Unit->IsDead() || !UVLBattle::Commands(Unit->Team) || Unit->bTowerGuard)
	{
		return;
	}
	if (Selection.Contains(Unit))
	{
		Selection.Remove(Unit);
	}
	else if (!AVLTroopShip::Of(Unit))     // (nobody aboard a ship)
	{
		Selection.Add(Unit);
	}
}

// ------------------------------------------------------------------------------------------------ formations

void VLFormation::ComputeSlots(const TArray<AVLKing*>& Units, const FVector2D& Destination, TArray<FVector2D>& OutSlots, EVLFormation Shape, const AVLKing* Leader,
	const FVector2D& Facing)
{
	const int32 Num = Units.Num();
	OutSlots.Init(Destination, Num);
	if (Num <= 1)
	{
		return;
	}
	// CATAPULTS stand in a rank of their own behind everyone else, each with the room of several men (a machine 2 m
	// wide fits no rank of the troops'). The others form up as ever, without them.
	if (Units.ContainsByPredicate([](const AVLKing* U) { return U && U->IsSiege(); }))
	{
		constexpr float EngineWide = 330.f, EngineDeep = 380.f, EngineGap = 320.f;
		constexpr int32 EnginesAbreast = 4;
		TArray<AVLKing*> Men;
		TArray<int32> MenAt, EnginesAt;
		FVector2D Mid = FVector2D::ZeroVector, Heading = FVector2D::ZeroVector;
		for (int32 i = 0; i < Num; ++i)
		{
			if (Units[i]->IsSiege())
			{
				EnginesAt.Add(i);
			}
			else
			{
				Men.Add(Units[i]);
				MenAt.Add(i);
			}
			Mid += FVector2D(Units[i]->GetActorLocation());
			Heading += FVector2D(Units[i]->GetActorForwardVector());
		}
		Mid /= float(Num);
		FVector2D Ahead = Facing.IsNearlyZero() ? Destination - Mid : Facing;
		if (Ahead.SizeSquared() < FMath::Square(150.f) && Facing.IsNearlyZero())
		{
			Ahead = Heading;
		}
		Ahead = Ahead.GetSafeNormal();
		if (Ahead.IsNearlyZero())
		{
			Ahead = FVector2D(1.f, 0.f);
		}
		const FVector2D Across(-Ahead.Y, Ahead.X);
		float Back = 0.5f * EngineDeep * float((EnginesAt.Num() - 1) / EnginesAbreast);     // (alone: their ranks' middle on the point)
		if (Men.Num() > 0)
		{
			TArray<FVector2D> MenSlots;
			ComputeSlots(Men, Destination, MenSlots, Shape, (Leader && !Leader->IsSiege()) ? Leader : nullptr, Ahead);
			Back = 0.f;
			for (int32 k = 0; k < MenAt.Num(); ++k)
			{
				OutSlots[MenAt[k]] = MenSlots[k];
				Back = FMath::Min(Back, float(FVector2D::DotProduct(MenSlots[k] - Destination, Ahead)));
			}
			Back -= EngineGap;
		}
		// (left stays left: no two cross on the way to their places)
		EnginesAt.Sort([&](int32 A, int32 B) { return FVector2D::DotProduct(FVector2D(Units[A]->GetActorLocation()), Across) < FVector2D::DotProduct(FVector2D(Units[B]->GetActorLocation()), Across); });
		for (int32 k = 0; k < EnginesAt.Num(); ++k)
		{
			const int32 Rank = k / EnginesAbreast;
			const int32 InRank = FMath::Min(EnginesAbreast, EnginesAt.Num() - Rank * EnginesAbreast);
			OutSlots[EnginesAt[k]] = Destination + Ahead * (Back - float(Rank) * EngineDeep) + Across * ((float(k % EnginesAbreast) - float(InRank - 1) * 0.5f) * EngineWide);
		}
		return;
	}
	FVector2D Centroid = FVector2D::ZeroVector, AvgFacing = FVector2D::ZeroVector;
	for (const AVLKing* U : Units)
	{
		Centroid += FVector2D(U->GetActorLocation());
		AvgFacing += FVector2D(U->GetActorForwardVector());
	}
	Centroid /= Num;
	// face the direction of travel (or the one asked for); for tiny shuffles keep the facing the group already has
	FVector2D Fwd = Facing.IsNearlyZero() ? Destination - Centroid : Facing;
	if (Fwd.SizeSquared() < FMath::Square(150.f) && Facing.IsNearlyZero())
	{
		Fwd = AvgFacing;
	}
	Fwd = Fwd.GetSafeNormal();
	if (Fwd.IsNearlyZero())
	{
		Fwd = FVector2D(1.f, 0.f);
	}
	const FVector2D Right(-Fwd.Y, Fwd.X);
	auto Pos = [&](int32 i) { return FVector2D(Units[i]->GetActorLocation()); };

	if (Shape == EVLFormation::Loose)
	{
		// each keeps its place relative to the group; a group spread wide is drawn in so it does not arrive scattered
		const float MaxR = Spacing * (0.8f * FMath::Sqrt(float(Num)) + 1.f);
		float R = 0.f;
		for (int32 i = 0; i < Num; ++i)
		{
			R = FMath::Max(R, float(FVector2D::Distance(Pos(i), Centroid)));
		}
		const float Squeeze = R > MaxR ? MaxR / R : 1.f;
		for (int32 i = 0; i < Num; ++i)
		{
			OutSlots[i] = Destination + (Pos(i) - Centroid) * Squeeze;
		}
		return;
	}

	if (Shape == EVLFormation::Smart)
	{
		// By kind, front to back (the owner's call, 2026-11-24):
		//
		//              K  J              the heroes (King David, Jonathan): the front centre, side by side
		//          S  S  S  S  S         swordsmen (and other melee): the front ranks
		//          S  S  S  S
		//          A  A  A  A  A         archers behind them
		//       y  A  A  A  A  y         the Spy (Builders too) on the flanks of the rear rank; more: a rank behind
		//
		// Ranks are a little looser than Line's (room to march), every block as wide as the troops' column count, and
		// within a rank left stays left, so nobody crosses another to his place.
		const float Wide = Spacing * 1.1f, Deep = Spacing * 1.2f;
		TArray<int32> Heroes, Melee, Ranged, Rear;
		for (int32 i = 0; i < Num; ++i)
		{
			const EVLUnitKind K = Units[i]->KindId();
			if (K == EVLUnitKind::King || K == EVLUnitKind::Jonathan)
			{
				Heroes.Add(i);
			}
			else if (K == EVLUnitKind::Spy || K == EVLUnitKind::Builder)
			{
				Rear.Add(i);
			}
			else
			{
				(Units[i]->IsRanged() ? Ranged : Melee).Add(i);
			}
		}
		const int32 Troops = Melee.Num() + Ranged.Num();
		const int32 Cols = FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(float(FMath::Max(Troops, 1)) * 2.2f)), 2, 10);
		auto ByRight = [&](int32 A, int32 B) { return FVector2D::DotProduct(Pos(A), Right) < FVector2D::DotProduct(Pos(B), Right); };
		struct FRank
		{
			TArray<int32> Who;
			float Depth;
		};
		TArray<FRank> Ranks;
		float Depth = 0.f;          // (0: the front; further back is more negative)
		if (Heroes.Num() > 0)
		{
			Heroes.Sort(ByRight);
			Ranks.Add({ Heroes, Depth });
			Depth -= Deep * 1.25f;  // (a step ahead of the men they lead)
		}
		auto Block = [&](TArray<int32>& Group)
		{
			if (Group.Num() == 0)
			{
				return;
			}
			Group.Sort([&](int32 A, int32 B) { return FVector2D::DotProduct(Pos(A), Fwd) > FVector2D::DotProduct(Pos(B), Fwd); });
			const int32 RankCount = FMath::DivideAndRoundUp(Group.Num(), Cols);
			int32 Cursor = 0;
			for (int32 r = 0; r < RankCount; ++r)
			{
				const int32 Count = Group.Num() / RankCount + (r < Group.Num() % RankCount ? 1 : 0);
				FRank& Rank = Ranks.AddDefaulted_GetRef();
				Rank.Depth = Depth;
				for (int32 k = 0; k < Count; ++k)
				{
					Rank.Who.Add(Group[Cursor++]);
				}
				Rank.Who.Sort(ByRight);
				Depth -= Deep;
			}
		};
		Block(Melee);
		if (Melee.Num() > 0 && Ranged.Num() > 0)
		{
			Depth -= Deep * 0.2f;   // (a little air between the blades and the bows)
		}
		Block(Ranged);
		for (int32 r = 0; r < Ranks.Num(); ++r)
		{
			for (int32 k = 0; k < Ranks[r].Who.Num(); ++k)
			{
				OutSlots[Ranks[r].Who[k]] = FVector2D(Ranks[r].Depth, (k - (Ranks[r].Who.Num() - 1) * 0.5f) * Wide);   // (along, side: placed below)
			}
		}
		if (Rear.Num() > 0)
		{
			Rear.Sort(ByRight);
			if (Ranks.Num() == 0 || Rear.Num() > 2)
			{
				// a rank of their own at the back
				for (int32 k = 0; k < Rear.Num(); ++k)
				{
					OutSlots[Rear[k]] = FVector2D(Depth, (k - (Rear.Num() - 1) * 0.5f) * Wide);
				}
				Depth -= Deep;
			}
			else
			{
				// one or two: just outside the rear rank's ends (one alone: on the side it stands)
				const FRank& Last = Ranks.Last();
				const float Half = (FMath::Max(Cols, Last.Who.Num()) - 1) * 0.5f * Wide + Wide * 1.2f;
				const bool bLeftFirst = Rear.Num() == 2 || FVector2D::DotProduct(Pos(Rear[0]) - Centroid, Right) < 0.f;
				for (int32 k = 0; k < Rear.Num(); ++k)
				{
					OutSlots[Rear[k]] = FVector2D(Last.Depth, ((k == 0) == bLeftFirst ? -Half : Half));
				}
			}
		}
		// the middle of the formation (front rank to rear rank) on Destination
		float Back = 0.f;
		for (const FVector2D& AS : OutSlots)
		{
			Back = FMath::Min(Back, float(AS.X));
		}
		const float Mid = 0.5f * Back;
		for (int32 i = 0; i < Num; ++i)
		{
			const FVector2D AS = OutSlots[i];
			OutSlots[i] = Destination + Fwd * (AS.X - Mid) + Right * AS.Y;
		}
		// no hero: a troop leading the platoon takes the front-middle slot of its own block
		const int32 L = Leader ? Units.IndexOfByKey(Leader) : INDEX_NONE;
		if (L != INDEX_NONE && Heroes.Num() == 0 && !Rear.Contains(L))
		{
			TArray<int32>& Own = Units[L]->IsRanged() ? Ranged : Melee;
			int32 Best = L;
			float BestScore = -TNumericLimits<float>::Max();
			for (int32 i : Own)
			{
				const FVector2D Off = OutSlots[i] - Destination;
				const float Score = FVector2D::DotProduct(Off, Fwd) * 4.f - FMath::Abs(FVector2D::DotProduct(Off, Right));
				if (Score > BestScore + 1.f)
				{
					BestScore = Score;
					Best = i;
				}
			}
			Swap(OutSlots[L], OutSlots[Best]);
		}
		return;
	}

	int32 Columns = FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(Num * 2.2f)), 1, 12);
	if (Shape == EVLFormation::Column)
	{
		Columns = FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(float(Num)) * 0.5f), 2, 3);
	}
	else if (Shape == EVLFormation::Square)
	{
		Columns = FMath::Max(FMath::CeilToInt(FMath::Sqrt(float(Num))), 1);
	}

	// melee first, so they take the front ranks
	TArray<int32> Melee, Ranged;
	for (int32 i = 0; i < Num; ++i)
	{
		(Units[i]->IsRanged() ? Ranged : Melee).Add(i);
	}
	TArray<TArray<int32>> Ranks;
	auto BuildRanks = [&](TArray<int32>& Group)
	{
		if (Group.Num() == 0)
		{
			return;
		}
		Group.Sort([&](int32 A, int32 B) { return FVector2D::DotProduct(Pos(A), Fwd) > FVector2D::DotProduct(Pos(B), Fwd); });   // front-most to the front rank
		TArray<int32> Counts;
		if (Shape == EVLFormation::Wedge)
		{
			int32 Left = Group.Num();
			int32 W = Ranks.Num() * 2 + 1;
			while (Left > 0)
			{
				Counts.Add(FMath::Min(W, Left));
				Left -= W;
				W += 2;
			}
		}
		else
		{
			const int32 RankCount = FMath::DivideAndRoundUp(Group.Num(), Columns);
			const int32 Base = Group.Num() / RankCount;
			int32 Extra = Group.Num() % RankCount;
			for (int32 r = 0; r < RankCount; ++r)
			{
				Counts.Add(Base + (Extra-- > 0 ? 1 : 0));       // even ranks rather than one full and one stub
			}
		}
		int32 Cursor = 0;
		for (int32 Count : Counts)
		{
			TArray<int32>& Rank = Ranks.AddDefaulted_GetRef();
			for (int32 k = 0; k < Count; ++k)
			{
				Rank.Add(Group[Cursor++]);
			}
			Rank.Sort([&](int32 A, int32 B) { return FVector2D::DotProduct(Pos(A), Right) < FVector2D::DotProduct(Pos(B), Right); });   // left stays left
		}
	};
	BuildRanks(Melee);
	BuildRanks(Ranged);
	const float DepthOffset = (Ranks.Num() - 1) * 0.5f * Spacing;
	for (int32 r = 0; r < Ranks.Num(); ++r)
	{
		for (int32 k = 0; k < Ranks[r].Num(); ++k)
		{
			const float Lateral = (k - (Ranks[r].Num() - 1) * 0.5f) * Spacing;
			OutSlots[Ranks[r][k]] = Destination + Fwd * (DepthOffset - r * Spacing) + Right * Lateral;
		}
	}
	// a platoon's leader is the formation's anchor: the front-middle slot of its own ranks (melee or archers) is its
	const int32 L = Leader ? Units.IndexOfByKey(Leader) : INDEX_NONE;
	if (L != INDEX_NONE)
	{
		int32 Best = L;
		float BestScore = -TNumericLimits<float>::Max();
		for (int32 i = 0; i < Num; ++i)
		{
			if (Units[i]->IsRanged() != Units[L]->IsRanged())
			{
				continue;
			}
			const FVector2D Off = OutSlots[i] - Destination;
			const float Score = FVector2D::DotProduct(Off, Fwd) * 4.f - FMath::Abs(FVector2D::DotProduct(Off, Right));
			if (Score > BestScore + 1.f)
			{
				BestScore = Score;
				Best = i;
			}
		}
		Swap(OutSlots[L], OutSlots[Best]);
	}
}

FVector2D VLFormation::FacingOf(const TArray<AVLKing*>& Units, const FVector2D& Destination, const FVector2D& Facing)
{
	if (!Facing.IsNearlyZero())
	{
		return Facing.GetSafeNormal();
	}
	FVector2D Centroid = FVector2D::ZeroVector, AvgFacing = FVector2D::ZeroVector;
	for (const AVLKing* U : Units)
	{
		Centroid += FVector2D(U->GetActorLocation());
		AvgFacing += FVector2D(U->GetActorForwardVector());
	}
	Centroid /= FMath::Max(Units.Num(), 1);
	FVector2D Fwd = Destination - Centroid;
	if (Fwd.SizeSquared() < FMath::Square(150.f))
	{
		Fwd = AvgFacing;
	}
	Fwd = Fwd.GetSafeNormal();
	return Fwd.IsNearlyZero() ? FVector2D(1.f, 0.f) : Fwd;
}

const TCHAR* UVLCommand::FormationName(EVLFormation Shape)
{
	switch (Shape)
	{
	case EVLFormation::Column: return TEXT("Column");
	case EVLFormation::Wedge: return TEXT("Wedge");
	case EVLFormation::Square: return TEXT("Square");
	case EVLFormation::Loose: return TEXT("Loose");
	case EVLFormation::Smart: return TEXT("Smart");
	default: return TEXT("Line");
	}
}

EVLFormation UVLCommand::NextFormation(EVLFormation Shape)
{
	switch (Shape)
	{
	case EVLFormation::Smart: return EVLFormation::Line;
	case EVLFormation::Loose: return EVLFormation::Smart;
	default: return EVLFormation(FMath::Min(int32(Shape) + 1, int32(EVLFormation::Loose)));
	}
}

EVLFormation UVLCommand::SelectionFormation() const
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	const int32 P = PlatoonOf(Units);
	return P != INDEX_NONE ? Platoons[P].Formation : LooseFormation;
}

void UVLCommand::CycleFormation()
{
	SetFormation(NextFormation(SelectionFormation()));
}

void UVLCommand::SetFormation(EVLFormation Shape)
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	const int32 P = PlatoonOf(Units);
	EVLFormation& F = P != INDEX_NONE ? Platoons[P].Formation : LooseFormation;
	F = Shape;
	// The fix of 2026-11-24 ("the formation button for the platoons is not working"): the new shape only went into
	// the platoon's setting, for its next move order, so pressing Form made nobody move. Now they form up in it.
	FormUpNow(Units, F);
	UE_LOG(LogSovereignRealms, Log, TEXT("formation: %s %s"), P != INDEX_NONE ? *FString::Printf(TEXT("platoon %d"), P + 1) : TEXT("selection"), FormationName(F));
}

bool UVLCommand::SetFormationByName(const FString& Name)
{
	for (int32 i = 0; i < NumFormations; ++i)
	{
		if (Name.Equals(FormationName(EVLFormation(i)), ESearchCase::IgnoreCase))
		{
			SetFormation(EVLFormation(i));
			return true;
		}
	}
	return false;
}

// ------------------------------------------------------------------------------------------------ orders

void UVLCommand::AddMarker(const FVector& At)
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	Markers.RemoveAll([Now](const FMarker& M) { return Now - M.Time > MarkerSeconds; });
	Markers.Add({ At, Now });
}

void UVLCommand::OrderMove(const TArray<AVLKing*>& InUnits, const FVector& Ground, bool bRun, EVLFormation Shape, bool bQueue)
{
	if (VLNet::SendOrder(this, EVLNetOrder::Move, InUnits, nullptr, Ground, bRun, bQueue, uint8(Shape)))
	{
		AddMarker(Ground);
		return;
	}
	TArray<AVLKing*> Units;
	for (AVLKing* U : InUnits)
	{
		if (U && U->IsAlive())
		{
			Units.AddUnique(U);
		}
	}
	// Shift with a queue under way (a chain of orders, an attack-move, an attack they were ordered into): the walk goes
	// on the end of THAT queue, first in first out (the owner, 2026-12-01). On the walkers' own pathway it came first,
	// or an attack-move walked back to its point after it.
	if (bQueue && !bInnerOrder && Units.ContainsByPredicate([this](const AVLKing* U) { return HasQueuedOrders(U); }))
	{
		OrderChain(Units, nullptr, Ground, bRun, Shape, true);
		return;
	}
	AVLTroopShip::HoldAboard(Units);    // (aboard a ship at sea: they stay aboard)
	if (Units.Num() == 0)
	{
		return;
	}
	if (!bInnerOrder)
	{
		// a new order ends a patrol, a guard, a hold, a roam; Shift leaves what they are doing to go on first
		if (bQueue)
		{
			ClearStandingForQueue(Units);
		}
		else
		{
			ClearStanding(Units);
		}
	}
	// march together: one march for the lot (a single unit, or Loose with the setting off: each at its own pace).
	// Given once their walks are (FollowPath clears it), whichever way this returns; UpdateMarchPace sets the pace.
	const int32 March = MarchTogether(Units, Shape) ? NextMarchId++ : 0;
	if (March != 0 && Shape != EVLFormation::Loose)
	{
		FormationMarches.Add(March);        // (a march in formation keeps its course: IsFormationMarch)
	}
	ON_SCOPE_EXIT
	{
		for (AVLKing* U : Units)
		{
			U->MarchId = March;
			U->PaceCap = 0.f;
			if (March != 0)
			{
				Marchers.AddUnique(U);
			}
		}
		UpdateMarchPace();
	};
	for (AVLKing* U : Units)
	{
		if (bQueue && (U->IsOnOrder() || HasSavedWalk(U)))
		{
			continue;               // it finishes what it is doing first (a walk it broke off to fight back too)
		}
		U->bAttackMove = false;     // a plain move (UVLBattle::AttackMove sets it again for the commander's)
		// (given as an order, its commander's (or a chain's walk item: IssueChainItem), it is obeyed: nothing of its own
		// takes it off its way, UVLBattle::IsObeyingMove; a walk of its own, bInnerOrder, can be broken off to fight back)
		U->bMoveOrder = !bInnerOrder;
		Detach(U);                  // a new order ends a march to the tower, and brings down whoever stands on it
		StopAttack(U);              // and an attack
		U->ClearQueue();            // and the rest of its pathway
	}
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->EnsureBuilt())
	{
		for (AVLKing* U : Units)
		{
			const FVector P(Ground.X, Ground.Y, U->GetFeet().Z);
			if (bQueue && U->IsOnOrder())
			{
				U->QueueLeg(P, bRun);
			}
			else if (FSavedWalk* W = bQueue ? SavedWalks.Find(U) : nullptr)
			{
				W->Legs.Add(P);     // (fighting back on its walk: after the rest of it)
			}
			else
			{
				U->FollowPath({ P }, bRun);       // no grid in this level: straight there
			}
		}
		if (UVLBattle::PlaysHere(Units[0]->Team) && !bQuietMove)
		{
			AddMarker(Ground);
		}
		return;
	}
	// A click on a roof, a cliff or the water means "go there": beside it, on ground the group can walk to (the
	// group's ground is its first member's; one cut off from the rest is sorted out per walker by the grid).
	int32 Lead = Grid->NodeAt(Units[0]->GetFeet());
	if (Lead == INDEX_NONE)
	{
		Lead = Grid->NearestNode(Units[0]->GetFeet(), 6);
	}
	int32 DestNode = Grid->NearestNode(Ground, 60, Grid->RegionOf(Lead));
	if (DestNode == INDEX_NONE)
	{
		DestNode = Grid->NearestNode(Ground, 60);
	}
	if (DestNode == INDEX_NONE)
	{
		return;
	}
	FVector Dest = Grid->NodePos(DestNode);
	if (FMath::Abs(Ground.X - Dest.X) <= Grid->GetCellSize() * 0.5f && FMath::Abs(Ground.Y - Dest.Y) <= Grid->GetCellSize() * 0.5f)
	{
		Dest.X = Ground.X;          // the very point clicked, when it is open ground
		Dest.Y = Ground.Y;
	}

	if (UVLBattle::PlaysHere(Units[0]->Team) && !bQuietMove)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("move: ground %s lead %s (node %d region %d, main %d) dest node %d region %d at %s"), *Ground.ToCompactString(), *Units[0]->GetFeet().ToCompactString(),
			Lead, Grid->RegionOf(Lead), Grid->MainRegion(), DestNode, Grid->RegionOf(DestNode), *Dest.ToCompactString());
	}
	// Marching in formation (2026-11-24, "it must hold while marching"). Every walker used to take its own route to
	// the goal and only spread to its slot at the end, so a formation set out as a file and was a shape only on
	// arrival. Now a group that sets out together (in a formation, not too spread, going further than a shuffle)
	// gets one route for its middle, and each walker walks that route at its own place in the shape: its offset
	// turned with the route at every corner, so the ranks wheel round a corner and face the way they go. Where its
	// place on a corner is not open ground (a gate, the bridge) it takes the route's own corner there and files
	// through; a walker that cannot be fitted at all keeps its own route, as before. The formation at the goal faces
	// the way the route comes in.
	FVector2D Centroid2D = FVector2D::ZeroVector;
	for (const AVLKing* U : Units)
	{
		Centroid2D += FVector2D(U->GetFeet());
	}
	Centroid2D /= Units.Num();
	TArray<FVector> Centre;     // the middle's route: where it stands, the corners, the goal
	FVector2D MarchFwd = FVector2D::ZeroVector;
	if (Shape != EVLFormation::Loose && Units.Num() > 1 && !bQueue && FVector2D::Distance(Centroid2D, FVector2D(Dest)) > 1000.f)
	{
		float Spread = 0.f;
		const AVLKing* Nearest = Units[0];
		for (const AVLKing* U : Units)
		{
			const float D = FVector2D::Distance(FVector2D(U->GetFeet()), Centroid2D);
			Spread = FMath::Max(Spread, D);
			if (D < FVector2D::Distance(FVector2D(Nearest->GetFeet()), Centroid2D))
			{
				Nearest = U;
			}
		}
		const FVector Start(Centroid2D.X, Centroid2D.Y, Nearest->GetFeet().Z);
		TArray<FVector> Corners;
		if (Spread < Spacing * (2.5f * FMath::Sqrt(float(Units.Num())) + 6.f) && Grid->CanWalkStraight(Nearest->GetFeet(), Start, false)
			&& Grid->FindPath(Start, Dest, Corners) && Corners.Num() > 0 && FVector::DistSquared2D(Corners.Last(), Dest) < FMath::Square(Grid->GetCellSize() * 1.5f))
		{
			Centre.Add(Start);
			Centre.Append(Corners);
			const int32 K = Centre.Num();
			const FVector2D Last = FVector2D(Centre[K - 1] - Centre[K - 2]);
			MarchFwd = (Last.Size() > 200.f ? Last : FVector2D(Dest) - Centroid2D).GetSafeNormal();
		}
	}

	TArray<FVector2D> Slots2D;
	// (a platoon's leader among them: the formation forms up on it)
	const AVLKing* const* Leader = Units.FindByPredicate([this](const AVLKing* U) { return IsPlatoonLeader(U); });
	VLFormation::ComputeSlots(Units, FVector2D(Dest), Slots2D, Shape, Leader ? *Leader : nullptr, MarchFwd);
	TArray<FVector> Slots;
	Grid->FitSlots(Dest, Slots2D, Slots, true); // no slot over a cliff's edge, in the water, inside a wall or on a building (a farm's field)

	TArray<FVector> Starts;
	for (AVLKing* U : Units)
	{
		Starts.Add(U->GetFeet());
	}
	TArray<TArray<FVector>> Paths;
	TArray<FVector> Ends;
	Grid->FindGroupPaths(Starts, Dest, Paths, &Ends);
	int32 InStep = 0;
	if (Centre.Num() >= 2)
	{
		const int32 K = Centre.Num();
		TArray<FVector2D> Dirs;     // the way the route goes at each of its points (at a corner: between its two legs)
		for (int32 k = 0; k < K - 1; ++k)
		{
			const FVector2D Out = FVector2D(Centre[k + 1] - Centre[k]).GetSafeNormal();
			const FVector2D In = k > 0 ? FVector2D(Centre[k] - Centre[k - 1]).GetSafeNormal() : Out;
			const FVector2D D = (In + Out).GetSafeNormal();
			Dirs.Add(D.IsNearlyZero() ? Out : D);
		}
		const FVector2D MarchRight(-MarchFwd.Y, MarchFwd.X);
		for (int32 i = 0; i < Units.Num(); ++i)
		{
			if (!Slots.IsValidIndex(i) || !Ends.IsValidIndex(i) || FVector::DistSquared2D(Ends[i], Dest) > FMath::Square(Grid->GetCellSize()))
			{
				continue;           // (cut off from the goal: its own way, below)
			}
			const FVector2D Off = Slots2D[i] - FVector2D(Dest);
			const float Along = FVector2D::DotProduct(Off, MarchFwd), Side = FVector2D::DotProduct(Off, MarchRight);
			TArray<FVector> Way;
			FVector Prev = Units[i]->GetFeet();
			// (to a point of the route itself: straight if it can, else round what is in the way)
			auto Reach = [&](const FVector& To)
			{
				if (!Grid->CanWalkStraight(Prev, To, false))
				{
					TArray<FVector> Sub;
					if (!Grid->FindPath(Prev, To, Sub) || Sub.Num() == 0 || FVector::DistSquared2D(Sub.Last(), To) > FMath::Square(Grid->GetCellSize()))
					{
						return false;
					}
					Sub.Pop();
					Way.Append(Sub);
				}
				Way.Add(To);
				Prev = To;
				return true;
			};
			bool bOk = true;
			int32 Placed = 0;
			for (int32 k = 0; k < K - 1 && bOk; ++k)
			{
				const FVector2D D = Dirs[k], R(-D.Y, D.X);
				const FVector2D P = FVector2D(Centre[k]) + D * Along + R * Side;
				FVector At;
				if (Grid->CanWalkStraight(Prev, FVector(P.X, P.Y, Centre[k].Z), true, &At))
				{
					Way.Add(At);
					Prev = At;
					++Placed;
				}
				else if (k == 0 && K > 1)
				{
					// (no room at the start, among the buildings it set out from: it takes its place a little way on)
					const float On = FMath::Min(800.f, 0.4f * float(FVector::Dist2D(Centre[0], Centre[1])));
					const FVector2D Q = P + D * On;
					if (Grid->CanWalkStraight(Prev, FVector(Q.X, Q.Y, Centre[0].Z), true, &At))
					{
						Way.Add(At);
						Prev = At;
						++Placed;
					}
					else
					{
						bOk = Reach(Centre[0]);
					}
				}
				else
				{
					bOk = Reach(Centre[k]);     // (no room for its place here: it files through the route's corner)
				}
			}
			bOk = bOk && Placed > 0 && Reach(Slots[i]);
			if (bOk)
			{
				Way.Pop();              // (its slot is added below, as for everyone)
				Paths[i] = MoveTemp(Way);
				++InStep;
			}
		}
	}
	if (UVLBattle::PlaysHere(Units[0]->Team) && !bQuietMove && Centre.Num() >= 2)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("move: %s, %d of %d march in formation (%d points of the route)"), FormationName(Shape), InStep, Units.Num(), Centre.Num());
	}
	const UVLConstruction* Footprints = UVLConstruction::Get(this);
	const bool bTell = UVLBattle::PlaysHere(Units[0]->Team) && !bQuietMove;
	int32 OnBuildings = 0, CutOff = 0;
	TArray<FVector> Placed;         // (each walker's place, for its formation: KeepFormation)
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		TArray<FVector> Path = Paths.IsValidIndex(i) ? Paths[i] : TArray<FVector>();
		FVector Slot = Slots.IsValidIndex(i) ? Slots[i] : Dest;
		// a walker cut off from the goal goes as near as its own ground comes, not to its slot
		if (Ends.IsValidIndex(i) && FVector::DistSquared2D(Ends[i], Dest) > FMath::Square(Grid->GetCellSize()))
		{
			// (a goal walled in, as a farm's fenced field: its place on the open ground round it, if it has one, rather
			// than the field's edge)
			const bool bOpenSlot = Footprints && Slots.IsValidIndex(i) && !Footprints->OnFootprint(Slots[i]);
			Slot = Ends[i];
			TArray<FVector> Own;
			if (bOpenSlot && Footprints->OnFootprint(Ends[i]) && Grid->FindPath(Units[i]->GetFeet(), Slots[i], Own) && Own.Num() > 0
				&& FVector::DistSquared2D(Own.Last(), Slots[i]) < FMath::Square(Grid->GetCellSize() * 1.5f))
			{
				// (its own way there: the group's led to the fence)
				Slot = Slots[i];
				Own.Pop();
				Path = MoveTemp(Own);
			}
			++CutOff;
		}
		OnBuildings += (bTell && Footprints && Footprints->OnFootprint(Slot)) ? 1 : 0;
		Placed.Add(Slot);
		if (bQueue && Units[i]->IsOnOrder())
		{
			Units[i]->QueueLeg(Slot, bRun);         // its route is planned when it gets there
			continue;
		}
		if (FSavedWalk* W = bQueue ? SavedWalks.Find(Units[i]) : nullptr)
		{
			W->Legs.Add(Slot);                      // (fighting back on its walk: it walks there after the rest of it)
			continue;
		}
		Path.Add(Slot);
		Units[i]->FollowPath(Path, bRun);
	}
	// BACK INTO FORMATION AFTER A FIGHT: the group is remembered in its shape at its goal (not a Shift leg: the group
	// keeps the formation it is on until it gets there; not an approach's march: the attack order has its own)
	if (!bQueue && !bNoFormationHold && Shape != EVLFormation::Loose && Units.Num() >= 2)
	{
		KeepFormation(Units, Placed, Dest, VLFormation::FacingOf(Units, FVector2D(Dest), MarchFwd), Shape);
	}
	if (UVLBattle::PlaysHere(Units[0]->Team) && !bQuietMove)
	{
		AddMarker(Dest);
		if (OnBuildings > 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("move: %d of %d place(s) on a building's footprint (%d cut off from the goal)"), OnBuildings, Units.Num(), CutOff);
		}
	}
}

// ------------------------------------------------------------------------------------------------ attacks

void UVLCommand::GetDummies(TArray<AActor*>& Out) const
{
	Out.Reset();
	// (B: from the battle's cached list of the level's dummies, not a walk over every actor)
	if (const UVLBattle* Battle = UVLBattle::Get(this); Battle && UVLBattle::UseRegistry())
	{
		for (const TWeakObjectPtr<AActor>& D : Battle->Dummies())
		{
			if (AActor* A = D.Get())
			{
				Out.Add(A);
			}
		}
	}
	else
	{
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if (It->ActorHasTag(TEXT("Dummy")))
			{
				Out.Add(*It);
			}
		}
	}
	Out.Sort([](const AActor& A, const AActor& B) { return A.GetName() < B.GetName(); });
}

AActor* UVLCommand::DummyAt(const APlayerController* PC, const FVector2D& Point) const
{
	if (!PC)
	{
		return nullptr;
	}
	// by its outline on the screen, as units are picked (the one nearest the camera wins)
	const FVector Eye = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	TArray<AActor*> Dummies;
	GetDummies(Dummies);
	AActor* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (AActor* D : Dummies)
	{
		FVector Origin, Extent;
		D->GetActorBounds(false, Origin, Extent);
		const float Tall = FMath::Clamp(float(Extent.Z), 40.f, 120.f);     // (its bounds grow while it rocks)
		FVector2D Foot, Head;
		if (PC->ProjectWorldLocationToScreen(D->GetActorLocation(), Foot) && PC->ProjectWorldLocationToScreen(D->GetActorLocation() + FVector(0.f, 0.f, 2.f * Tall), Head))
		{
			const float High = FMath::Max(FMath::Abs(Foot.Y - Head.Y), 18.f);
			const float Wide = High * 0.4f + 6.f;
			if (Point.X > Head.X - Wide && Point.X < Head.X + Wide && Point.Y > FMath::Min(Head.Y, Foot.Y) - 8.f && Point.Y < FMath::Max(Head.Y, Foot.Y) + 8.f)
			{
				const float Dist = FVector::DistSquared(Eye, D->GetActorLocation());
				if (Dist < BestDist)
				{
					BestDist = Dist;
					Best = D;
				}
			}
		}
	}
	return Best;
}

bool UVLCommand::CanAttack(const AVLKing* Unit)
{
	return UVLSwordsmanCombat::CanFight(Unit) || UVLArcherCombat::CanFight(Unit) || UVLCatapultCombat::CanFight(Unit);
}

int32 UVLCommand::OrderAttack(const TArray<AVLKing*>& InUnits, AActor* Target, bool bRun, bool bMarker)
{
	if (!Target)
	{
		return 0;
	}
	if (VLNet::SendOrder(this, EVLNetOrder::Attack, InUnits, Target, FVector::ZeroVector, bRun))
	{
		if (bMarker)
		{
			AddMarker(Target->GetActorLocation());
		}
		return InUnits.Num();
	}
	// never at a friend: only those of Units for whom the target is a foe (a dummy is anybody's)
	const UVLBattle* Battle = UVLBattle::Get(this);
	const bool bDummy = Target->ActorHasTag(TEXT("Dummy"));
	TArray<AVLKing*> Units;
	for (AVLKing* U : InUnits)
	{
		if (U && U->IsAlive() && (bDummy || !Battle || Battle->IsHostile(Target, U->Team)))
		{
			U->bAutoAttack = false;
			U->bMoveOrder = false;  // (an attack is not a plain move: UVLBattle::IsObeyingMove)
			U->PaceCap = 0.f;       // a fight is fought at full speed
			Units.Add(U);
		}
	}
	if (!bInnerOrder)
	{
		TArray<AVLKing*> Fighters = Units.FilterByPredicate([](const AVLKing* U) { return CanAttack(U); });
		ClearStanding(Fighters);    // an attack ordered ends a patrol or a guard (a fight of their own on one does not)
	}
	int32 Ordered = 0;
	// a group of the player's far from it marches there in its formation first (THE APPROACH IN FORMATION); the
	// units' own fights (bInnerOrder) are fought at once, the chain's own attacks (bChainOrder) march too
	TArray<AVLKing*> Direct = Units;
	if (!bInnerOrder || bChainOrder)
	{
		// BACK INTO FORMATION AFTER A FIGHT: a formation sent at a target re-forms where its survivors stand once it falls
		TArray<AVLKing*> Form = Units.FilterByPredicate([](const AVLKing* U)
		{
			return CanAttack(U) && !U->IsGarrisoned() && !U->PendingGarrison.IsValid() && !U->bTowerGuard && !PlayedByHand(U);
		});
		const int32 P = PlatoonOf(Form);
		const EVLFormation Shape = P != INDEX_NONE ? Platoons[P].Formation : LooseFormation;
		if (Form.Num() >= 2)
		{
			const FVector Mid = Centroid(Form);
			const FVector2D Way(Target->GetActorLocation() - Mid);
			KeepFormation(Form, {}, Mid, Way.IsNearlyZero() ? VLFormation::FacingOf(Form, FVector2D(Mid)) : Way.GetSafeNormal(), Shape, Target);
		}
		Ordered += StartApproach(Direct, Target, bRun);
	}
	Ordered += UVLSwordsmanCombat::OrderAttack(Direct, Target, bRun);       // the swordsmen among them
	Ordered += UVLArcherCombat::OrderAttack(Direct, Target, bRun);          // the archers (those on the tower shoot from it)
	Ordered += UVLCatapultCombat::OrderAttack(Direct, Target, bRun);        // the catapults (they roll into reach and throw)
	if (Ordered > 0 && bMarker && UVLBattle::PlaysHere(Units[0]->Team))
	{
		AddMarker(Target->GetActorLocation());
	}
	return Ordered;
}

void UVLCommand::OnUnitDied(AVLKing* Unit)
{
	if (!Unit)
	{
		return;
	}
	Selection.Remove(Unit);
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		FPlatoon& P = Platoons[i];
		const bool bWas = P.Members.Contains(Unit);
		if (bWas && Unit->KindId() == EVLUnitKind::King && Unit->Team == UVLBattle::Mine())
		{
			KingPlatoon = i;                // (he goes back into it when he rises at the castle: OnKingRevived)
		}
		if (bWas && Unit->IsJonathan() && Unit->Team == UVLBattle::Mine())
		{
			JonathanPlatoon = i;            // (the same for Jonathan when he comes back: TickJonathanRejoin)
		}
		if (P.Leader.Get() == Unit)
		{
			// the leader is gone: the platoon has none now (no one steps up; it carries on as a plain group)
			P.Leader = nullptr;
			if (Unit->Team == UVLBattle::Mine() && Unit->GetHealth() <= 0.f && P.Members.Num() > 1)
			{
				if (UVLBattle* Battle = UVLBattle::Get(this))
				{
					const FVector At = Unit->GetActorLocation();
					Battle->PushAlert(FString::Printf(TEXT("The leader of platoon %d has fallen"), i + 1), EVLAlert::Lost, &At);
				}
			}
		}
		P.Members.Remove(Unit);     // (a platoon whose last troop falls is struck off by itself: its slot is empty)
		P.Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead(); });
		if (bWas && P.Members.Num() == 0 && RallyPlatoon == i)
		{
			RallyPlatoon = INDEX_NONE;      // (its last troop is gone: the recruits' flag with it)
		}
		if (bWas && P.Members.Num() == 0 && Unit->Team == UVLBattle::Mine() && Unit->GetHealth() <= 0.f)
		{
			if (UVLBattle* Battle = UVLBattle::Get(this))
			{
				const FVector At = Unit->GetActorLocation();
				Battle->PushAlert(FString::Printf(TEXT("Platoon %d has fallen"), i + 1), EVLAlert::Lost, &At);    // (the main game's alert)
			}
		}
	}
	StopAttack(Unit);
	Detach(Unit);
	ForgetFormation({ Unit }, true);    // (a gap in its formation: the survivors close it when they re-form)
	ClearStanding({ Unit });
	Unit->PaceCap = 0.f;
	Unit->MarchId = 0;
	UpdateMarchPace();              // (the march it was on keeps the pace of those left)
}

const TCHAR* UVLCommand::StanceName(EVLStance Stance)
{
	return Stance == EVLStance::Defensive ? TEXT("Defensive") : (Stance == EVLStance::Hold ? TEXT("Hold ground") : TEXT("Aggressive"));
}

EVLStance UVLCommand::SelectionStance() const
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	const int32 P = PlatoonOf(Units);
	return P != INDEX_NONE ? Platoons[P].Stance : (Units.Num() > 0 ? Units[0]->Stance : EVLStance::Aggressive);
}

void UVLCommand::CycleStance()
{
	SetStance(EVLStance((int32(SelectionStance()) + 1) % NumStances));
}

void UVLCommand::SetStance(EVLStance Next)
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	if (Units.Num() == 0)
	{
		return;
	}
	const int32 P = PlatoonOf(Units);
	if (P != INDEX_NONE)
	{
		Platoons[P].Stance = Next;
	}
	VLNet::SendOrder(this, EVLNetOrder::Stance, Units, nullptr, FVector::ZeroVector, false, false, 0, nullptr, int32(Next));       // (the joining game: the host's copies take it too)
	for (AVLKing* U : Units)
	{
		U->Stance = Next;
		U->Post = U->GetFeet();
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("stance: %d unit(s) %s"), Units.Num(), StanceName(Next));
}

void UVLCommand::StopAttack(AVLKing* Unit)
{
	if (UVLSwordsmanCombat* Sword = UVLSwordsmanCombat::For(Unit, false))
	{
		Sword->Stop();
	}
	if (UVLArcherCombat* Bow = UVLArcherCombat::For(Unit, false))
	{
		Bow->Stop();
	}
	if (UVLCatapultCombat* Siege = UVLCatapultCombat::For(Unit, false))
	{
		Siege->Stop();
	}
	if (UVLBuilderWork* Work = UVLBuilderWork::For(Unit, false))
	{
		Work->ClearTasks();     // (and its queue of Shift orders)
		Work->Stop();           // a Builder's job (VLConstruction.*): any other order ends it
	}
}

void UVLCommand::ArmAttackGround(bool bArm)
{
	if (bArm)
	{
		Arm(EVLArm::AttackGround);
	}
	else if (Armed == EVLArm::AttackGround)
	{
		Arm(EVLArm::None);
	}
}

bool UVLCommand::IsAttackGroundArmed() const
{
	return GetArmed() == EVLArm::AttackGround;
}

void UVLCommand::ArmBuildingGround(AActor* Building)
{
	Arm(EVLArm::None);
	const UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* B = Battle && Building ? Battle->FindBuilding(Building) : nullptr;
	if (!B || !Battle->CanShootGround(*B) || !UVLBattle::Commands(B->Team) || !GetWorld())
	{
		return;
	}
	Armed = EVLArm::AttackGround;
	ArmedAt = GetWorld()->GetRealTimeSeconds();
	ArmedBuilding = Building;
}

AActor* UVLCommand::GetArmedBuilding() const
{
	return GetArmed() == EVLArm::AttackGround ? ArmedBuilding.Get() : nullptr;
}

int32 UVLCommand::OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun)
{
	if (VLNet::SendOrder(this, EVLNetOrder::AttackGround, Units, nullptr, Ground, bRun))
	{
		AddMarker(Ground);
		return Units.FilterByPredicate([](const AVLKing* U) { return CanAttackGround(U); }).Num();
	}
	// (the foe's building the spot is on: the order ends when it falls. No friendly fire: a building of their own side
	// there is no mark, and their shots do it no harm)
	const UVLBattle* Battle = UVLBattle::Get(this);
	AActor* On = Battle ? Battle->AnyBuildingAt(Ground, 60.f) : nullptr;
	TArray<AVLKing*> Shooters;
	for (AVLKing* U : Units)
	{
		if (CanAttackGround(U))
		{
			StopAttack(U);          // whatever they were shooting at
			ClearStanding({ U });
			Shooters.Add(U);
		}
	}
	if (On && (Shooters.Num() == 0 || !Battle->IsHostile(On, Shooters[0]->Team)))
	{
		On = nullptr;
	}
	const int32 Ordered = UVLArcherCombat::OrderAttackGround(Shooters, Ground, bRun, On) + UVLCatapultCombat::OrderAttackGround(Shooters, Ground, On);
	if (Ordered > 0)
	{
		AddMarker(Ground);
		UE_LOG(LogSovereignRealms, Log, TEXT("attack ground: %d shooter(s) at %s%s"), Ordered, *Ground.ToCompactString(), On ? *FString::Printf(TEXT(" (on %s)"), *On->GetName()) : TEXT(""));
	}
	return Ordered;
}

bool UVLCommand::CanAttackGround(const AVLKing* Unit)
{
	return Unit && (UVLArcherCombat::CanFight(Unit) || UVLCatapultCombat::CanFight(Unit));
}

bool UVLCommand::GroundAimOf(const AVLKing* Unit, FVector& Out) const
{
	if (!Unit || !Unit->IsAlive())
	{
		return false;
	}
	if (Unit->IsNetCopy())
	{
		Out = Unit->NetOrders.GroundAim;
		return Unit->NetOrders.Kind == 5;       // (the joining game: the host's word)
	}
	AVLKing* Self = const_cast<AVLKing*>(Unit);
	const UVLArcherCombat* Bow = UVLArcherCombat::For(Self, false);
	const UVLCatapultCombat* Siege = UVLCatapultCombat::For(Self, false);
	return (Bow && Bow->GetGroundAim(Out)) || (Siege && Siege->GetGroundAim(Out));
}

void UVLCommand::OnOrderEnded(AVLKing* Unit, bool bArrived)
{
	if (!Unit)
	{
		return;
	}
	AActor* Tower = Unit->PendingGarrison.Get();
	if (Tower && Tower->IsA<AVLTroopShip>())
	{
		return;                 // on its way to a troop ship: the ship takes it aboard itself (AVLTroopShip::TickTroops)
	}
	if (Tower)
	{
		Unit->PendingGarrison = nullptr;
		if (FVector::Dist2D(Unit->GetFeet(), DoorPoint(Tower)) < 320.f)
		{
			Enter(Unit, Tower);
		}
		else
		{
			Detach(Unit);           // it could not get there: its post is free again
			UE_LOG(LogSovereignRealms, Log, TEXT("%s could not reach %s"), *Unit->GetDisplayName(), *Tower->GetName());
		}
	}
}

// ------------------------------------------------------------------------------------------------ platoons

void UVLCommand::AssignPlatoon(int32 Index, const TArray<AVLKing*>& Units)
{
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return;
	}
	// (a leader re-formed into the same platoon keeps the post; otherwise the new platoon gets its senior one)
	AVLKing* OldLeader = Platoons[Index].Leader.Get();
	const TArray<TWeakObjectPtr<AVLKing>> Old = Platoons[Index].Members;
	Platoons[Index].Members.Reset();
	Platoons[Index].Leader = nullptr;
	AddToPlatoon(Index, Units);
	if (OldLeader && Platoons[Index].Members.Contains(OldLeader) && !HeroIn(Index))
	{
		Platoons[Index].Leader = OldLeader;
	}
	// those left out of it are taken out of the platoon: their own pace again
	for (const TWeakObjectPtr<AVLKing>& M : Old)
	{
		if (AVLKing* U = M.Get(); U && PlatoonIndexOf(U) == INDEX_NONE)
		{
			LeftPlatoon(U);
		}
	}
	UpdateMarchPace();
}

void UVLCommand::LeftPlatoon(AVLKing* Unit)
{
	if (Unit && Unit->MarchId != 0)
	{
		Unit->MarchId = 0;
		Unit->PaceCap = 0.f;
	}
}

void UVLCommand::AddToPlatoon(int32 Index, const TArray<AVLKing*>& Units)
{
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return;
	}
	// a platoon being formed (it had nobody) gets a leader; one that lost its leader stays without
	Platoons[Index].Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead(); });
	const bool bForming = Platoons[Index].Members.Num() == 0;
	TArray<AVLKing*> Joined;
	for (AVLKing* U : Units)
	{
		if (!U || U->IsDead() || U->Team != UVLBattle::Mine())
		{
			continue;
		}
		for (FPlatoon& P : Platoons)            // a unit belongs to one platoon at most
		{
			if (P.Members.Remove(U) > 0 && &P != &Platoons[Index])
			{
				LeftPlatoon(U);                 // (taken out of its old platoon: off the march it had with it)
			}
			if (P.Leader.Get() == U && &P != &Platoons[Index])
			{
				P.Leader = nullptr;             // (its old platoon's leader has left it)
			}
		}
		Platoons[Index].Members.Add(U);
		U->Stance = Platoons[Index].Stance;     // the platoon's stance is pushed to its members
		Joined.Add(U);
	}
	if (bForming && Joined.Num() > 0)
	{
		Platoons[Index].Leader = PickLeader(Joined);
		if (AVLKing* L = Platoons[Index].Leader.Get())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d formed: %s leads it"), Index + 1, *L->GetDisplayName());
		}
	}
	else if (AVLKing* const* King = Joined.FindByPredicate([](const AVLKing* U) { return U->KindId() == EVLUnitKind::King; }))
	{
		Platoons[Index].Leader = *King;     // (King David always leads the platoon he is in)
		UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d: King David joins and leads it"), Index + 1);
	}
	else if (Joined.ContainsByPredicate([](const AVLKing* U) { return U->IsJonathan(); }) && HeroIn(Index) && Platoons[Index].Leader.Get() != HeroIn(Index))
	{
		Platoons[Index].Leader = HeroIn(Index);     // (Jonathan leads the platoon he joins, unless King David is in it)
		UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d: %s joins and leads it"), Index + 1, *Platoons[Index].Leader->GetDisplayName());
	}
	UpdateMarchPace();             // (a newcomer on a march: the platoon's pace is the slowest's again)
}

AVLKing* UVLCommand::PickLeader(const TArray<AVLKing*>& Units)
{
	// King David if he is among them; else the longest-serving troop (not a Builder: a Builder only if nobody else)
	if (AVLKing* const* King = Units.FindByPredicate([](const AVLKing* U) { return U && U->IsAlive() && U->KindId() == EVLUnitKind::King; }))
	{
		return *King;
	}
	// (2026-12-07) else Jonathan, the other hero, if he is among them
	if (AVLKing* const* Prince = Units.FindByPredicate([](const AVLKing* U) { return U && U->IsAlive() && U->IsJonathan(); }))
	{
		return *Prince;
	}
	AVLKing* Best = nullptr;
	float BestScore = -1.f;
	for (AVLKing* U : Units)
	{
		if (!U || U->IsDead())
		{
			continue;
		}
		const float Score = (!U->IsTroop() ? 1e9f : 0.f) + (UVLBuilderWork::IsBuilder(U) ? 0.f : 1e8f) + U->GetGameTimeSinceCreation();
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = U;
		}
	}
	return Best;
}

AVLKing* UVLCommand::GetPlatoonLeader(int32 Index) const
{
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return nullptr;
	}
	AVLKing* L = Platoons[Index].Leader.Get();
	return L && L->IsAlive() && Platoons[Index].Members.Contains(L) ? L : nullptr;
}

bool UVLCommand::IsPlatoonLeader(const AVLKing* Unit) const
{
	if (!Unit)
	{
		return false;
	}
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		if (Platoons[i].Leader.Get() == Unit && GetPlatoonLeader(i) == Unit)
		{
			return true;
		}
	}
	return false;
}

bool UVLCommand::MakeLeader(AVLKing* Unit, bool bRally)
{
	const int32 P = PlatoonIndexOf(Unit);
	if (P == INDEX_NONE)
	{
		return false;
	}
	if (const AVLKing* Hero = HeroIn(P); Hero && Hero != Unit)
	{
		return false;               // (King David leads the king's guard, Jonathan his platoon: nobody takes it from them)
	}
	if (Platoons[P].Leader.Get() != Unit)
	{
		Platoons[P].Leader = Unit;
		UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d: %s leads it now"), P + 1, *Unit->GetDisplayName());
	}
	if (bRally)
	{
		// the whole platoon falls in behind it, whatever it was doing (but for those in the tower or on their way up,
		// at a Builder's work, or in a fight: they follow once free, TickPlatoonLeads)
		TArray<AVLKing*> Members, Rally;
		GetPlatoon(P, Members);
		for (AVLKing* M : Members)
		{
			if (M != Unit && FollowedBy(M) != Unit && !M->IsGarrisoned() && !M->PendingGarrison.IsValid() && !M->bTowerGuard
				&& !UVLBuilderWork::IsAtWork(M) && !(Cast<APlayerController>(M->GetController()) && M->IsHeroMode())
				&& !OrderedApart.Contains(M) && !(Unit->IsJonathan() && M->KindId() == EVLUnitKind::King))     // (2026-12-07: one ordered away is left to it; the King follows no one)
			{
				const UVLSwordsmanCombat* Sw = UVLSwordsmanCombat::For(M, false);
				const UVLArcherCombat* Bw = UVLArcherCombat::For(M, false);
				if ((Sw && Sw->IsAttacking()) || (Bw && Bw->IsAttacking()) || UVLCatapultCombat::IsFighting(M))
				{
					continue;           // (in a fight)
				}
				Rally.Add(M);
			}
		}
		if (Rally.Num() > 0)
		{
			OrderFollow(Rally, Unit);
		}
	}
	return true;
}

void UVLCommand::CyclePlatoonFormation(int32 Index)
{
	if (Index >= 0 && Index < MaxPlatoons)
	{
		SetPlatoonFormation(Index, NextFormation(Platoons[Index].Formation));
	}
}

void UVLCommand::SetPlatoonFormation(int32 Index, EVLFormation Shape)
{
	if (Index >= 0 && Index < MaxPlatoons)
	{
		Platoons[Index].Formation = Shape;
		TArray<AVLKing*> Members;
		GetPlatoon(Index, Members);
		FormUpNow(Members, Platoons[Index].Formation);      // (they form up in it now: see CycleFormation)
		UE_LOG(LogSovereignRealms, Log, TEXT("formation: platoon %d %s"), Index + 1, FormationName(Platoons[Index].Formation));
	}
}

void UVLCommand::CyclePlatoonStance(int32 Index)
{
	if (Index >= 0 && Index < MaxPlatoons)
	{
		SetPlatoonStance(Index, EVLStance((int32(Platoons[Index].Stance) + 1) % NumStances));
	}
}

void UVLCommand::SetPlatoonStance(int32 Index, EVLStance Stance)
{
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return;
	}
	FPlatoon& P = Platoons[Index];
	P.Stance = Stance;
	{
		TArray<AVLKing*> Mine;
		GetPlatoon(Index, Mine);
		VLNet::SendOrder(this, EVLNetOrder::Stance, Mine, nullptr, FVector::ZeroVector, false, false, 0, nullptr, int32(P.Stance));      // (the joining game: the host's copies take it too)
	}
	for (const TWeakObjectPtr<AVLKing>& U : P.Members)
	{
		if (U.IsValid() && U->IsAlive())
		{
			U->Stance = P.Stance;
			U->Post = U->GetFeet();
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("stance: platoon %d %s"), Index + 1, StanceName(P.Stance));
}

void UVLCommand::DisbandPlatoon(int32 Index)
{
	if (Index >= 0 && Index < MaxPlatoons)
	{
		for (const TWeakObjectPtr<AVLKing>& M : Platoons[Index].Members)
		{
			LeftPlatoon(M.Get());
		}
		Platoons[Index].Members.Reset();
		Platoons[Index].Leader = nullptr;
		if (KingPlatoon == Index)
		{
			KingPlatoon = INDEX_NONE;       // (broken up while the king was down: he rises into none)
		}
		if (JonathanPlatoon == Index)
		{
			JonathanPlatoon = INDEX_NONE;   // (the same for Jonathan)
		}
		if (RallyPlatoon == Index)
		{
			RallyPlatoon = INDEX_NONE;      // (the recruits' flag goes with it)
		}
		UpdateMarchPace();
		UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d disbanded"), Index + 1);
	}
}

void UVLCommand::RemoveFromPlatoon(int32 Index, const TArray<AVLKing*>& Units)
{
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return;
	}
	int32 Removed = 0;
	for (AVLKing* U : Units)
	{
		if (U && Platoons[Index].Members.Remove(U) > 0)
		{
			++Removed;
			LeftPlatoon(U);                     // (off the march it had with the platoon: its own pace again)
			if (Platoons[Index].Leader.Get() == U)
			{
				Platoons[Index].Leader = nullptr;   // (as when a leader joins another platoon: the rest stay without one)
			}
		}
	}
	Platoons[Index].Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead(); });
	if (Platoons[Index].Members.Num() == 0)
	{
		DisbandPlatoon(Index);                  // (nobody left in it: the slot is free again)
	}
	else
	{
		UpdateMarchPace();
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d: %d unit(s) taken out, %d left"), Index + 1, Removed, Platoons[Index].Members.Num());
}

bool UVLCommand::AllInPlatoon(int32 Index, const TArray<AVLKing*>& Units) const
{
	if (Index < 0 || Index >= MaxPlatoons || Units.Num() == 0)
	{
		return false;
	}
	for (const AVLKing* U : Units)
	{
		if (!U || !Platoons[Index].Members.Contains(U))
		{
			return false;
		}
	}
	return true;
}

void UVLCommand::SetRallyPlatoon(int32 Index)
{
	TArray<AVLKing*> Members;
	GetPlatoon(Index, Members);
	RallyPlatoon = Members.Num() > 0 ? Index : INDEX_NONE;
	UE_LOG(LogSovereignRealms, Log, TEXT("recruits' platoon: %s"), RallyPlatoon != INDEX_NONE ? *FString::Printf(TEXT("%d"), RallyPlatoon + 1) : TEXT("none"));
}

int32 UVLCommand::GetRallyPlatoon() const
{
	TArray<AVLKing*> Members;
	GetPlatoon(RallyPlatoon, Members);
	return Members.Num() > 0 ? RallyPlatoon : INDEX_NONE;
}

int32 UVLCommand::RallyPlatoonFor() const
{
	TArray<AVLKing*> Members;
	GetPlatoon(RallyPlatoon, Members);
	return Members.Num() > 0 && Members.Num() < RallyPlatoonCap ? RallyPlatoon : INDEX_NONE;
}

void UVLCommand::GetPlatoon(int32 Index, TArray<AVLKing*>& Out) const
{
	Out.Reset();
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return;
	}
	for (const TWeakObjectPtr<AVLKing>& U : Platoons[Index].Members)
	{
		if (U.IsValid() && U->IsAlive())
		{
			Out.Add(U.Get());
		}
	}
}

int32 UVLCommand::PlatoonIndexOf(const AVLKing* Unit) const
{
	// (the first platoon the unit is a living member of, as a search of GetPlatoon(0..) finds it)
	if (Unit && Unit->IsAlive())
	{
		for (int32 i = 0; i < MaxPlatoons; ++i)
		{
			if (Platoons[i].Members.Contains(Unit))
			{
				return i;
			}
		}
	}
	return INDEX_NONE;
}

void UVLCommand::GetPlatoonMap(TMap<const AVLKing*, int32>& Out) const
{
	Out.Reset();
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		for (const TWeakObjectPtr<AVLKing>& U : Platoons[i].Members)
		{
			if (const AVLKing* Unit = U.Get(); Unit && Unit->IsAlive() && !Out.Contains(Unit))
			{
				Out.Add(Unit, i);
			}
		}
	}
}

void UVLCommand::GetSelectionSet(TSet<const AVLKing*>& Out) const
{
	// (as IsSelected has it: whoever is in the selection, alive or not)
	Out.Reset();
	for (const TWeakObjectPtr<AVLKing>& U : Selection)
	{
		if (const AVLKing* Unit = U.Get())
		{
			Out.Add(Unit);
		}
	}
}

int32 UVLCommand::PlatoonOf(const TArray<AVLKing*>& Units) const
{
	if (Units.Num() == 0)
	{
		return INDEX_NONE;
	}
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		TArray<AVLKing*> Members;
		GetPlatoon(i, Members);
		if (Members.Num() != Units.Num())
		{
			continue;
		}
		bool bAll = true;
		for (AVLKing* U : Units)
		{
			bAll &= Members.Contains(U);
		}
		if (bAll)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

FString UVLCommand::PlatoonName(int32 Index) const
{
	TArray<AVLKing*> Members;
	GetPlatoon(Index, Members);
	int32 Ranged = 0, Melee = 0, Kings = 0;
	for (const AVLKing* U : Members)
	{
		if (!U->IsTroop())
		{
			++Kings;
		}
		else if (U->IsRanged())
		{
			++Ranged;
		}
		else
		{
			++Melee;
		}
	}
	if (Members.Num() == 0)
	{
		return TEXT("-");
	}
	const TCHAR* Kind = Kings > 0 ? TEXT("King's guard") : (Ranged == 0 ? TEXT("Swordsmen") : (Melee == 0 ? TEXT("Archers") : TEXT("Mixed host")));
	return FString::Printf(TEXT("%s x%d"), Kind, Members.Num());
}

FVector UVLCommand::PlatoonCentre(int32 Index) const
{
	TArray<AVLKing*> Members;
	GetPlatoon(Index, Members);
	FVector C = FVector::ZeroVector;
	for (const AVLKing* U : Members)
	{
		C += U->GetActorLocation();
	}
	return Members.Num() > 0 ? C / Members.Num() : C;
}

// ------------------------------------------------------------------------------------------------ the watch tower

bool UVLCommand::IsTower(const AActor* Building)
{
	float Z;
	FBox2D Free;
	return ParseLookout(Building, Z, Free);
}

UVLCommand::FTower& UVLCommand::TowerFor(AActor* Tower)
{
	for (FTower& T : Towers)
	{
		if (T.Actor.Get() == Tower)
		{
			return T;
		}
	}
	FTower& T = Towers.AddDefaulted_GetRef();
	T.Actor = Tower;
	T.Posts.SetNum(8);
	return T;
}

const UVLCommand::FTower* UVLCommand::FindTower(const AActor* Tower) const
{
	for (const FTower& T : Towers)
	{
		if (T.Actor.Get() == Tower)
		{
			return &T;
		}
	}
	return nullptr;
}

int32 UVLCommand::TowerCapacity(const AActor* Tower) const
{
	return IsTower(Tower) ? 8 : 0;
}

int32 UVLCommand::TowerCount(const AActor* Tower) const
{
	TArray<AVLKing*> In;
	GetGarrison(Tower, In);
	return In.Num();
}

void UVLCommand::GetGarrison(const AActor* Tower, TArray<AVLKing*>& Out) const
{
	Out.Reset();
	if (VLNet::IsClient(this))
	{
		// (the joining game: whoever stands on its lookout, as the host says: AVLKing::NetGarrison)
		if (const UVLBattle* Battle = Tower ? UVLBattle::Get(this) : nullptr)
		{
			for (AVLKing* U : Battle->AllUnits())
			{
				if (U && U->IsAlive() && U->GarrisonIn.Get() == Tower)
				{
					Out.Add(U);
				}
			}
		}
		return;
	}
	if (const FTower* T = FindTower(Tower))
	{
		for (const TWeakObjectPtr<AVLKing>& U : T->Posts)
		{
			if (U.IsValid() && U->GarrisonIn.Get() == Tower)
			{
				Out.Add(U.Get());
			}
		}
	}
}

bool UVLCommand::PostWorld(const AActor* Tower, int32 Post, FVector& OutFeet, FRotator& OutFacing) const
{
	float FloorZ;
	FBox2D Free;
	FVector2D Local, Outward;
	if (!ParseLookout(Tower, FloorZ, Free) || !PostLocal(Free, Post, Local, Outward))
	{
		return false;
	}
	const FTransform Xf = Tower->GetActorTransform();
	OutFeet = Xf.TransformPosition(FVector(Local.X, Local.Y, FloorZ) / Xf.GetScale3D().X);     // (the tag's numbers are already scaled)
	OutFacing = Xf.TransformVectorNoScale(FVector(Outward.X, Outward.Y, 0.f)).Rotation();
	return true;
}

FVector UVLCommand::DoorPoint(const AActor* Tower) const
{
	// in front of its front (buildings face their local +Y in Unreal: Blender's -Y), just clear of its steps
	FVector Origin, Extent;
	Tower->GetActorBounds(true, Origin, Extent);
	const FVector Front = Tower->GetActorRotation().RotateVector(FVector(0.f, 1.f, 0.f));
	const float Reach = FMath::Abs(Front.X) * Extent.X + FMath::Abs(Front.Y) * Extent.Y;
	FVector P(Origin.X + Front.X * (Reach + 80.f), Origin.Y + Front.Y * (Reach + 80.f), Tower->GetActorLocation().Z);
	if (UVLGrid* Grid = UVLGrid::Get(this))
	{
		if (Grid->EnsureBuilt())
		{
			const int32 Node = Grid->NearestNode(P, 30, Grid->MainRegion());
			if (Node != INDEX_NONE)
			{
				P = Grid->NodePos(Node);
			}
		}
	}
	return P;
}

void UVLCommand::OrderGarrison(const TArray<AVLKing*>& InUnits, AActor* Tower, bool bRun)
{
	if (!IsTower(Tower))
	{
		return;
	}
	// (the owner's rule, 2026-11-29: a watch tower is manned only by its own archers, one more with each level
	// (UVLBattle::TickTowerGuards); trained troops are no longer sent up, by the player, the joining player or the AI)
	if (!bAllowTroopsUpTowers)
	{
		UE_LOG(LogSovereignRealms, Verbose, TEXT("garrison: refused (a tower takes only its own archers)"));
		return;
	}
	if (VLNet::SendOrder(this, EVLNetOrder::Garrison, InUnits, Tower, FVector::ZeroVector, bRun))
	{
		AddMarker(DoorPoint(Tower));
		return;
	}
	FTower& T = TowerFor(Tower);
	TArray<AVLKing*> Going, Others;
	for (AVLKing* U : InUnits)
	{
		if (!U || U->IsDead() || U->GarrisonIn.Get() == Tower)
		{
			continue;
		}
		if (const UVLBattle* Battle = UVLBattle::Get(this); Battle && Battle->TeamOf(Tower) != UVLBattle::Neutral && Battle->TeamOf(Tower) != U->Team)
		{
			continue;           // a lookout of the other side's is no place for it
		}
		if (!U->IsRanged())
		{
			Others.AddUnique(U);
			continue;
		}
		// a post of its own, kept for it while it walks there
		int32 Post = T.Posts.IndexOfByPredicate([U](const TWeakObjectPtr<AVLKing>& P) { return P.Get() == U; });
		if (Post == INDEX_NONE)
		{
			Post = T.Posts.IndexOfByPredicate([Tower](const TWeakObjectPtr<AVLKing>& P) { return !P.IsValid() || (P->GarrisonIn.Get() != Tower && P->PendingGarrison.Get() != Tower); });
		}
		if (Post == INDEX_NONE)
		{
			Others.AddUnique(U);        // the lookout is full: it waits below with the rest
			continue;
		}
		Going.AddUnique(U);
		T.Posts[Post] = U;
	}
	const FVector Door = DoorPoint(Tower);
	if (Going.Num() > 0)
	{
		OrderMove(Going, Door, bRun, EVLFormation::Column);
		FTower& T2 = TowerFor(Tower);       // (OrderMove detached them: give them their posts back)
		for (AVLKing* U : Going)
		{
			if (!T2.Posts.Contains(U))
			{
				const int32 Post = T2.Posts.IndexOfByPredicate([Tower](const TWeakObjectPtr<AVLKing>& P) { return !P.IsValid() || (P->GarrisonIn.Get() != Tower && P->PendingGarrison.Get() != Tower); });
				if (Post != INDEX_NONE)
				{
					T2.Posts[Post] = U;
				}
			}
			U->PendingGarrison = Tower;
			if (!U->HasOrder())
			{
				OnOrderEnded(U, true);  // it stood at the door already
			}
		}
	}
	if (Others.Num() > 0)
	{
		const FVector Front = Tower->GetActorRotation().RotateVector(FVector(0.f, 1.f, 0.f));
		OrderMove(Others, Door + Front * 260.f, bRun, EVLFormation::Line);
	}
}

void UVLCommand::Enter(AVLKing* Unit, AActor* Tower)
{
	FTower& T = TowerFor(Tower);
	int32 Post = T.Posts.IndexOfByPredicate([Unit](const TWeakObjectPtr<AVLKing>& P) { return P.Get() == Unit; });
	if (Post == INDEX_NONE)
	{
		Post = T.Posts.IndexOfByPredicate([Tower](const TWeakObjectPtr<AVLKing>& P) { return !P.IsValid() || (P->GarrisonIn.Get() != Tower && P->PendingGarrison.Get() != Tower); });
	}
	FVector Feet;
	FRotator Facing;
	if (Post == INDEX_NONE || !PostWorld(Tower, Post, Feet, Facing))
	{
		return;
	}
	T.Posts[Post] = Unit;
	Unit->GarrisonIn = Tower;
	Unit->SetMovementAwake(true);       // (it settles on the post, then sleeps there: AVLKing::UpdateMovementSleep)
	Unit->StopOrder();
	// there are no stairs: it is put on the lookout's floor, the way the main game mans its towers
	const float Half = Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Unit->SetActorLocationAndRotation(Feet + FVector(0.f, 0.f, Half + 4.f), Facing, false, nullptr, ETeleportType::TeleportPhysics);
	Unit->GetCharacterMovement()->StopMovementImmediately();
	UE_LOG(LogSovereignRealms, Log, TEXT("%s mans post %d of %s (%d of %d)"), *Unit->GetDisplayName(), Post, *Tower->GetName(), TowerCount(Tower), TowerCapacity(Tower));
}

void UVLCommand::Leave(AVLKing* Unit)
{
	AActor* Tower = Unit ? Unit->GarrisonIn.Get() : nullptr;
	if (!Tower)
	{
		return;
	}
	if (AVLTroopShip* Ship = Cast<AVLTroopShip>(Tower))
	{
		Ship->Disembark(Unit);  // aboard a troop ship: down its gangplank (at sea it stays aboard)
		return;
	}
	Unit->GarrisonIn = nullptr;
	Unit->SetMovementAwake(true);       // (asleep on its post: AVLKing::UpdateMovementSleep)
	FVector Door = DoorPoint(Tower);
	// beside whoever stands there already
	int32 Down = 0;
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		for (const AVLKing* Other : Battle->AllUnits())
		{
			Down += (Other != Unit && !Other->GarrisonIn.IsValid() && FVector::Dist2D(Other->GetFeet(), Door) < 420.f) ? 1 : 0;
		}
	}
	if (UVLGrid* Grid = UVLGrid::Get(this))
	{
		TArray<FVector2D> Spots;
		TArray<FVector> Fitted;
		const FVector Front = Tower->GetActorRotation().RotateVector(FVector(0.f, 1.f, 0.f));
		const FVector Side(-Front.Y, Front.X, 0.f);
		for (int32 i = 0; i <= Down; ++i)
		{
			Spots.Add(FVector2D(Door + Front * (60.f + (i / 3) * Spacing) + Side * (((i % 3) - 1) * Spacing)));
		}
		Grid->FitSlots(Door, Spots, Fitted);
		Door = Fitted.Last();
	}
	const float Half = Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Unit->SetActorLocation(Door + FVector(0.f, 0.f, Half + 4.f), false, nullptr, ETeleportType::TeleportPhysics);
	Unit->GetCharacterMovement()->StopMovementImmediately();
	UE_LOG(LogSovereignRealms, Log, TEXT("%s comes down from %s"), *Unit->GetDisplayName(), *Tower->GetName());
}

void UVLCommand::Detach(AVLKing* Unit)
{
	if (!Unit)
	{
		return;
	}
	Unit->PendingGarrison = nullptr;
	if (Unit->GarrisonIn.IsValid())
	{
		Leave(Unit);
	}
	for (FTower& T : Towers)
	{
		for (TWeakObjectPtr<AVLKing>& P : T.Posts)
		{
			if (P.Get() == Unit)
			{
				P = nullptr;
			}
		}
	}
}

void UVLCommand::EmptyTower(AActor* Tower)
{
	if (VLNet::SendOrder(this, EVLNetOrder::EmptyTower, TArray<AVLKing*>(), Tower))
	{
		return;
	}
	TArray<AVLKing*> In;
	GetGarrison(Tower, In);
	In.RemoveAll([](const AVLKing* U) { return U->bTowerGuard; });     // (the tower's own stay at their posts)
	if (In.Num() == 0)
	{
		return;
	}
	const FVector Front = Tower->GetActorRotation().RotateVector(FVector(0.f, 1.f, 0.f));
	OrderMove(In, DoorPoint(Tower) + Front * 300.f, false, EVLFormation::Line);
}

int32 UVLCommand::FreePosts(const AActor* Tower) const
{
	if (!IsTower(Tower))
	{
		return 0;
	}
	const FTower* T = FindTower(Tower);
	if (!T)
	{
		return 8;
	}
	int32 Free = 0;
	for (const TWeakObjectPtr<AVLKing>& P : T->Posts)
	{
		Free += (!P.IsValid() || (P->GarrisonIn.Get() != Tower && P->PendingGarrison.Get() != Tower)) ? 1 : 0;
	}
	return Free;
}

bool UVLCommand::PutOnLookout(AVLKing* Unit, AActor* Tower)
{
	if (!Unit || Unit->IsDead() || !IsTower(Tower) || FreePosts(Tower) == 0)
	{
		return false;
	}
	Enter(Unit, Tower);
	return Unit->GarrisonIn.Get() == Tower;
}

// ------------------------------------------------------------------------------------------------ standing orders
// The main game's Stop, Hold, Patrol, Guard, Roam, attack-move, March together and Dismiss (SRPlayerController,
// USRBattleSubsystem::CommandPatrol / ExtendPatrol / ExtendPath / StepPatrols, ASRUnit::OrderGuard / OrderRoam).

namespace
{
	bool IsFightingNow(const AVLKing* U)
	{
		const UVLSwordsmanCombat* S = UVLSwordsmanCombat::For(const_cast<AVLKing*>(U), false);
		const UVLArcherCombat* B = UVLArcherCombat::For(const_cast<AVLKing*>(U), false);
		return (S && S->IsAttacking()) || (B && B->IsAttacking()) || UVLCatapultCombat::IsFighting(U);
	}

	AActor* FightTarget(const AVLKing* U)
	{
		if (UVLCatapultCombat::IsFighting(U))
		{
			return UVLCatapultCombat::TargetOf(U);
		}
		if (const UVLSwordsmanCombat* S = UVLSwordsmanCombat::For(const_cast<AVLKing*>(U), false); S && S->IsAttacking())
		{
			return S->GetTarget();
		}
		const UVLArcherCombat* B = UVLArcherCombat::For(const_cast<AVLKing*>(U), false);
		return B && B->IsAttacking() ? B->GetTarget() : nullptr;
	}

	/** The player plays it (the hero view): standing orders let go of it. */
	bool PlayedByHand(const AVLKing* U)
	{
		return U && Cast<APlayerController>(U->GetController()) && U->IsHeroMode();
	}

	FVector Centroid(const TArray<AVLKing*>& Units)
	{
		FVector C = FVector::ZeroVector;
		for (const AVLKing* U : Units)
		{
			C += U->GetFeet();
		}
		return Units.Num() > 0 ? C / Units.Num() : C;
	}

	TArray<AVLKing*> Living(const TArray<AVLKing*>& Units)
	{
		TArray<AVLKing*> Out;
		for (AVLKing* U : Units)
		{
			if (U && U->IsAlive())
			{
				Out.AddUnique(U);
			}
		}
		return Out;
	}
}

void UVLCommand::ClearStanding(const TArray<AVLKing*>& Units)
{
	// (every order given to units, as opposed to their own doings, comes through here: the platoons' cohesion leaves
	// alone those ordered apart from their platoon)
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->NoteOrdered(Units);
	}
	if (!bInnerOrder)
	{
		ForgetFormation(Units);         // (a newer order: the formation it was in no longer calls it back)
	}
	for (AVLKing* U : Units)
	{
		if (!U)
		{
			continue;
		}
		if (!bInnerOrder)
		{
			OrderedApart.Add(U);        // (follow me ends for it: TickPlatoonLeads leaves it be)
		}
		U->bHoldOrder = false;
		U->bSiege = false;
		U->bMoveOrder = false;          // (a move given now sets it again: OrderMove)
		SavedWalks.Remove(U);           // (a walk it broke off to fight back: the new order takes its place)
		SavedAttacks.Remove(U);         // (and an attack order it broke off to fight back)
		GuardPosts.RemoveAll([U](const FGuardPost& G) { return G.Unit.Get() == U; });
		Followers.RemoveAll([U](const FFollower& F) { return F.Unit.Get() == U; });
		Roamers.RemoveAll([U](const FRoamer& R) { return R.Unit.Get() == U; });
	}
	for (int32 i = Routes.Num() - 1; i >= 0; --i)
	{
		Routes[i].Members.RemoveAll([&Units](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || Units.Contains(M.Get()); });
		if (Routes[i].Members.Num() == 0)
		{
			Routes.RemoveAt(i);
		}
	}
	for (int32 i = Chains.Num() - 1; i >= 0; --i)
	{
		Chains[i].Members.RemoveAll([&Units](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || Units.Contains(M.Get()); });
		if (Chains[i].Members.Num() == 0)
		{
			Chains.RemoveAt(i);
		}
	}
	for (int32 i = Approaches.Num() - 1; i >= 0; --i)
	{
		Approaches[i].Members.RemoveAll([&Units](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || Units.Contains(M.Get()); });
		if (Approaches[i].Members.Num() == 0)
		{
			Approaches.RemoveAt(i);
		}
	}
}

void UVLCommand::ClearStandingForQueue(const TArray<AVLKing*>& Units)
{
	// (a Shift order: the standing orders end as for any order, but what they are doing now is what the queue comes
	// after, so it is left to go on: a walk and its pathway, a walk broken off to fight back, an attack-move's way,
	// an attack under way or broken off, a march on a target)
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->NoteOrdered(Units);
	}
	if (!bInnerOrder)
	{
		ForgetFormation(Units);         // (the queue's walk or attack records the formation they end in, if any)
	}
	for (AVLKing* U : Units)
	{
		if (!U)
		{
			continue;
		}
		if (!bInnerOrder)
		{
			OrderedApart.Add(U);        // (follow me ends for it)
		}
		U->bHoldOrder = false;
		U->bSiege = false;
		GuardPosts.RemoveAll([U](const FGuardPost& G) { return G.Unit.Get() == U; });
		Followers.RemoveAll([U](const FFollower& F) { return F.Unit.Get() == U; });
		Roamers.RemoveAll([U](const FRoamer& R) { return R.Unit.Get() == U; });
	}
	for (int32 i = Routes.Num() - 1; i >= 0; --i)
	{
		if (!Routes[i].bLoop)
		{
			continue;               // (an attack-move: walked to its end first)
		}
		Routes[i].Members.RemoveAll([&Units](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || Units.Contains(M.Get()); });
		if (Routes[i].Members.Num() == 0)
		{
			Routes.RemoveAt(i);
		}
	}
}

void UVLCommand::OrderStop(const TArray<AVLKing*>& InUnits)
{
	if (VLNet::SendOrder(this, EVLNetOrder::Stop, InUnits))
	{
		return;
	}
	const TArray<AVLKing*> Units = Living(InUnits);
	ClearStanding(Units);
	for (AVLKing* U : Units)
	{
		StopAttack(U);
		if (U->PendingGarrison.IsValid() && !U->IsGarrisoned())
		{
			Detach(U);              // on its way to the tower: it stays down (one on the lookout stays up there)
		}
		U->StopOrder();
		U->ClearQueue();
		U->bAttackMove = false;
		U->bAutoAttack = false;
		U->PaceCap = 0.f;
		U->Post = U->GetFeet();
	}
	if (Units.Num() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("stop: %d unit(s)"), Units.Num());
	}
}

void UVLCommand::OrderHold(const TArray<AVLKing*>& InUnits)
{
	if (VLNet::SendOrder(this, EVLNetOrder::Hold, InUnits))
	{
		return;
	}
	const TArray<AVLKing*> Units = Living(InUnits);
	OrderStop(Units);
	for (AVLKing* U : Units)
	{
		U->bHoldOrder = true;
	}
	if (Units.Num() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("hold: %d unit(s) hold their ground"), Units.Num());
	}
}

int32 UVLCommand::FindRoute(const TArray<AVLKing*>& Units, bool bLoop) const
{
	for (int32 i = 0; i < Routes.Num(); ++i)
	{
		const FRoute& R = Routes[i];
		if (R.bLoop != bLoop)
		{
			continue;
		}
		int32 Live = 0;
		for (const TWeakObjectPtr<AVLKing>& M : R.Members)
		{
			Live += (M.IsValid() && M->IsAlive()) ? 1 : 0;
		}
		if (Live == Units.Num() && !Units.ContainsByPredicate([&R](AVLKing* U) { return !R.Members.Contains(U); }))
		{
			return i;
		}
	}
	return INDEX_NONE;
}

void UVLCommand::IssueLeg(FRoute& R)
{
	TArray<AVLKing*> Live;
	for (const TWeakObjectPtr<AVLKing>& M : R.Members)
	{
		if (M.IsValid() && M->IsAlive())
		{
			Live.Add(M.Get());
		}
	}
	if (Live.Num() == 0 || !R.Points.IsValidIndex(R.Next))
	{
		return;
	}
	{
		TGuardValue<bool> Inner(bInnerOrder, true);
		TGuardValue<bool> Quiet(bQuietMove, true);
		OrderMove(Live, R.Points[R.Next], R.bRun, R.Shape);
	}
	for (AVLKing* U : Live)
	{
		U->bAttackMove = true;      // a patrol and an attack-move fight what they meet
	}
}

void UVLCommand::OrderPatrol(const TArray<AVLKing*>& InUnits, const TArray<FVector>& Points, bool bRun, EVLFormation Shape)
{
	if (VLNet::SendOrder(this, EVLNetOrder::PatrolLoop, InUnits, nullptr, FVector::ZeroVector, bRun, false, uint8(Shape), nullptr, 0, false, &Points))
	{
		if (Points.Num() > 0)
		{
			AddMarker(Points[0]);
		}
		return;
	}
	const TArray<AVLKing*> Units = Living(InUnits);
	if (Units.Num() == 0 || Points.Num() == 0)
	{
		return;
	}
	ClearStanding(Units);
	FRoute R;
	for (AVLKing* U : Units)
	{
		R.Members.Add(U);
	}
	R.Points.Add(Centroid(Units));      // from where they stand ...
	R.Points.Append(Points);            // ... through the points, and back
	R.Next = 1;
	R.bLoop = true;
	R.bRun = bRun;
	R.Shape = Shape;
	R.Settle = 1.5f;
	R.Id = NextRouteId++;
	FRoute& Added = Routes.Add_GetRef(R);
	IssueLeg(Added);
	if (UVLBattle::PlaysHere(Units[0]->Team))
	{
		AddMarker(Points[0]);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("patrol: %d unit(s), %d point(s) from %s"), Units.Num(), Points.Num(), *R.Points[0].ToCompactString());
}

void UVLCommand::ExtendPatrol(const TArray<AVLKing*>& InUnits, const FVector& Point, EVLFormation Shape)
{
	if (VLNet::SendOrder(this, EVLNetOrder::PatrolExtend, InUnits, nullptr, Point, false, false, uint8(Shape)))
	{
		AddMarker(Point);
		return;
	}
	const TArray<AVLKing*> Units = Living(InUnits);
	const int32 Existing = FindRoute(Units, true);
	if (Existing == INDEX_NONE)
	{
		OrderPatrol(Units, { Point }, false, Shape);
		return;
	}
	Routes[Existing].Points.Add(Point);     // they carry on where they are; the loop now runs through it too
	if (Units.Num() > 0 && UVLBattle::PlaysHere(Units[0]->Team))
	{
		AddMarker(Point);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("patrol: point %d at %s"), Routes[Existing].Points.Num(), *Point.ToCompactString());
}

void UVLCommand::OrderPatrolRoute(const TArray<AVLKing*>& InUnits, const TArray<FVector>& Points, bool bRun, EVLFormation Shape)
{
	if (VLNet::SendOrder(this, EVLNetOrder::PatrolRoute, InUnits, nullptr, FVector::ZeroVector, bRun, false, uint8(Shape), nullptr, 0, false, &Points))
	{
		if (Points.Num() > 0)
		{
			AddMarker(Points[0]);
		}
		return;
	}
	const TArray<AVLKing*> Units = Living(InUnits);
	if (Units.Num() == 0 || Points.Num() == 0)
	{
		return;
	}
	if (Points.Num() == 1)
	{
		OrderMove(Units, Points[0], bRun, Shape);      // one point: there, and they stay
		UE_LOG(LogSovereignRealms, Log, TEXT("patrol: one point: %d unit(s) go to %s and stay"), Units.Num(), *Points[0].ToCompactString());
		return;
	}
	ClearStanding(Units);
	FRoute R;
	for (AVLKing* U : Units)
	{
		R.Members.Add(U);
	}
	R.Points = Points;                  // the first point first (where they stand is no part of it)
	R.Next = 0;
	R.Dir = 1;
	R.bLoop = true;
	R.bPingPong = true;
	R.bRun = bRun;
	R.Shape = Shape;
	R.Settle = 1.5f;
	R.Id = NextRouteId++;
	FRoute& Added = Routes.Add_GetRef(R);
	IssueLeg(Added);
	if (UVLBattle::PlaysHere(Units[0]->Team))
	{
		AddMarker(Points[0]);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("patrol: %d unit(s), %d point(s), there and back, first %s"), Units.Num(), Points.Num(), *Points[0].ToCompactString());
}

void UVLCommand::BeginPatrolDraft(const TArray<AVLKing*>& Units)
{
	PatrolDraft.Reset();
	PatrolDraftUnits.Reset();
	for (AVLKing* U : Units)
	{
		if (U && U->IsAlive())
		{
			PatrolDraftUnits.Add(U);
		}
	}
	bPatrolDrafting = PatrolDraftUnits.Num() > 0;
	if (bPatrolDrafting)
	{
		Arm(EVLArm::None);
		UE_LOG(LogSovereignRealms, Log, TEXT("patrol draft: %d unit(s): left click the points, Enter starts, Esc cancels"), PatrolDraftUnits.Num());
	}
}

void UVLCommand::AddPatrolDraftPoint(const FVector& Point)
{
	if (bPatrolDrafting && !Point.IsZero())
	{
		PatrolDraft.Add(Point);
		AddMarker(Point);
		UE_LOG(LogSovereignRealms, Log, TEXT("patrol draft: point %d at %s"), PatrolDraft.Num(), *Point.ToCompactString());
	}
}

void UVLCommand::GetPatrolDraftUnits(TArray<AVLKing*>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<AVLKing>& W : PatrolDraftUnits)
	{
		if (AVLKing* U = W.Get(); U && U->IsAlive())
		{
			Out.Add(U);
		}
	}
}

bool UVLCommand::FinishPatrolDraft(TArray<AVLKing*>* OutUnits)
{
	TArray<AVLKing*> Units;
	GetPatrolDraftUnits(Units);
	const TArray<FVector> Points = PatrolDraft;
	CancelPatrolDraft();
	if (Units.Num() == 0 || Points.Num() == 0)
	{
		return false;
	}
	OrderPatrolRoute(Units, Points, false, SelectionFormation());
	if (OutUnits)
	{
		*OutUnits = Units;
	}
	return true;
}

void UVLCommand::CancelPatrolDraft()
{
	bPatrolDrafting = false;
	PatrolDraft.Reset();
	PatrolDraftUnits.Reset();
}

void UVLCommand::OrderAttackMove(const TArray<AVLKing*>& InUnits, const FVector& Ground, bool bRun, EVLFormation Shape, bool bQueue)
{
	if (VLNet::SendOrder(this, EVLNetOrder::AttackMove, InUnits, nullptr, Ground, bRun, bQueue, uint8(Shape)))
	{
		AddMarker(Ground);
		return;
	}
	const TArray<AVLKing*> Units = Living(InUnits);
	if (Units.Num() == 0)
	{
		return;
	}
	if (bQueue)
	{
		// FIRST IN, FIRST OUT (the owner, 2026-12-01): on the end of what they have queued. On a chain of orders: an
		// attack-move item after its last one; else on the attack-move they are on together: one more point of its way;
		// else, busy (a walk or its pathway, an attack they were ordered into, an attack-move of others), a chain that
		// starts with it once that is done. (It used to end their chain, or their walk, and set off at once.)
		const bool bChain = Units.ContainsByPredicate([this](const AVLKing* U) { return HasChain(U); });
		const int32 Existing = bChain ? INDEX_NONE : FindRoute(Units, false);
		if (Existing != INDEX_NONE)
		{
			Routes[Existing].Points.Add(Ground);
			if (UVLBattle::PlaysHere(Units[0]->Team))
			{
				AddMarker(Ground);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("attack-move: %d unit(s), point %d of their way: %s"), Units.Num(), Routes[Existing].Points.Num(), *Ground.ToCompactString());
			return;
		}
		if (bChain || Units.ContainsByPredicate([this](const AVLKing* U) { return HasQueuedOrders(U) || U->IsOnOrder() || HasSavedWalk(U); }))
		{
			FChainItem Item;
			Item.bAttackMove = true;
			Item.Ground = Ground;
			Item.bRun = bRun;
			QueueChainItem(Units, Item, Shape, nullptr);
			if (UVLBattle::PlaysHere(Units[0]->Team))
			{
				AddMarker(Ground);
			}
			return;
		}
	}
	ClearStanding(Units);
	StartAttackMoveRoute(Units, Ground, bRun, Shape);
	if (UVLBattle::PlaysHere(Units[0]->Team))
	{
		AddMarker(Ground);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("attack-move: %d unit(s) to %s"), Units.Num(), *Ground.ToCompactString());
}

int32 UVLCommand::StartAttackMoveRoute(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun, EVLFormation Shape)
{
	if (Units.Num() == 0)
	{
		return 0;
	}
	for (int32 i = Routes.Num() - 1; i >= 0; --i)
	{
		Routes[i].Members.RemoveAll([&Units](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || Units.Contains(M.Get()); });
		if (Routes[i].Members.Num() == 0)
		{
			Routes.RemoveAt(i);
		}
	}
	FRoute R;
	for (AVLKing* U : Units)
	{
		R.Members.Add(U);
	}
	R.Points.Add(Ground);
	R.Next = 0;
	R.bLoop = false;
	R.bRun = bRun;
	R.Shape = Shape;
	R.Settle = 0.8f;
	R.Id = NextRouteId++;
	FRoute& Added = Routes.Add_GetRef(R);
	IssueLeg(Added);
	return R.Id;
}

bool UVLCommand::CanBeGuarded(const AActor* Ward, int32 Team, bool bTroops) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Ward || !Battle)
	{
		return false;
	}
	if (const AVLKing* U = Cast<AVLKing>(Ward))
	{
		// Builders (as in the main game) and King David; troops only where the caller allows it (the hero view's
		// Option + click, V + click), and never a tower's own archer
		return U->IsAlive() && U->Team == Team && !U->bAmbient && (!U->IsTroop() || U->KindId() == EVLUnitKind::Builder || (bTroops && !U->bTowerGuard));
	}
	const FVLBuildingState* B = Battle->FindBuilding(Ward);
	return B && B->IsAlive() && B->Team == Team;
}

bool UVLCommand::WardPos(const AActor* Ward, FVector& Out) const
{
	if (const AVLKing* U = Cast<AVLKing>(Ward))
	{
		if (!U->IsAlive())
		{
			return false;
		}
		Out = U->GetFeet();
		return true;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* B = Battle ? Battle->FindBuilding(Ward) : nullptr;
	if (!B || !B->IsAlive())
	{
		return false;
	}
	FVector Origin, Extent;
	Ward->GetActorBounds(true, Origin, Extent);
	Out = FVector(Origin.X, Origin.Y, Ward->GetActorLocation().Z);
	return true;
}

void UVLCommand::GuardPostWorld(const FGuardPost& G, FVector2D& Out) const
{
	FVector W;
	if (Cast<AVLKing>(G.Ward.Get()) && WardPos(G.Ward.Get(), W))
	{
		Out = FVector2D(W) + G.Offset;      // round a unit: the post moves with it
	}
	else
	{
		Out = G.Offset;                     // round a building: a fixed spot just outside its walls
	}
}

int32 UVLCommand::OrderGuardPlatoon(const TArray<AVLKing*>& InUnits, int32 Platoon)
{
	TArray<AVLKing*> Members;
	GetPlatoon(Platoon, Members);
	TArray<AVLKing*> Guards = Living(InUnits);
	Guards.RemoveAll([&Members](const AVLKing* U) { return Members.Contains(U); });
	if (Members.Num() == 0 || Guards.Num() == 0)
	{
		return 0;
	}
	AVLKing* Ward = GetPlatoonLeader(Platoon);
	if (!Ward)
	{
		const FVector Mid = Centroid(Members);
		Members.Sort([&Mid](const AVLKing& A, const AVLKing& B) { return FVector::DistSquared2D(A.GetFeet(), Mid) < FVector::DistSquared2D(B.GetFeet(), Mid); });
		Ward = Members[0];
	}
	return OrderGuard(Guards, Ward, true, Platoon);
}

int32 UVLCommand::GuardPlatoonOf(const AVLKing* Unit) const
{
	if (VLNet::IsClient(this))
	{
		return Unit && Unit->NetOrders.Kind == 2 ? Unit->NetOrders.GuardPlatoon : INDEX_NONE;
	}
	const FGuardPost* G = GuardPosts.FindByPredicate([Unit](const FGuardPost& X) { return X.Unit.Get() == Unit; });
	return G ? G->Platoon : INDEX_NONE;
}

void UVLCommand::GetGuardedUnits(TArray<AVLKing*>& Out) const
{
	Out.Reset();
	if (VLNet::IsClient(this))
	{
		for (AVLKing* U : NetOwnUnits())
		{
			if (AVLKing* W = Cast<AVLKing>(GuardWardOf(U)); W && W->IsAlive())
			{
				Out.AddUnique(W);
			}
		}
		return;
	}
	for (const FGuardPost& G : GuardPosts)
	{
		AVLKing* W = Cast<AVLKing>(G.Ward.Get());
		if (W && W->IsAlive() && G.Unit.IsValid() && G.Unit->IsAlive() && G.Unit->Team == UVLBattle::Mine())
		{
			Out.AddUnique(W);
		}
	}
}

int32 UVLCommand::OrderGuard(const TArray<AVLKing*>& InUnits, AActor* Ward, bool bTroops, int32 Platoon)
{
	if (Ward && VLNet::SendOrder(this, EVLNetOrder::Guard, InUnits, Ward, FVector::ZeroVector, false, false, 0, nullptr, 0, bTroops))
	{
		AddMarker(Ward->GetActorLocation());
		return InUnits.Num();
	}
	TArray<AVLKing*> Guards;
	for (AVLKing* U : Living(InUnits))
	{
		if (U != Ward && U->KindId() != EVLUnitKind::Builder && !U->bTowerGuard && CanBeGuarded(Ward, U->Team, bTroops))
		{
			Guards.Add(U);
		}
	}
	AVLTroopShip::HoldAboard(Guards);
	FVector Centre;
	if (Guards.Num() == 0 || !WardPos(Ward, Centre))
	{
		return 0;
	}
	ClearStanding(Guards);
	// posts in rings round the ward, the nearest guard first so that paths cross little: close round a unit, just
	// outside the walls of a building (its box grown by the ring's margin, corners rounded)
	const bool bUnitWard = Cast<AVLKing>(Ward) != nullptr;
	const UStaticMeshComponent* SMC = bUnitWard ? nullptr : Ward->FindComponentByClass<UStaticMeshComponent>();
	const bool bBox = SMC && SMC->GetStaticMesh();
	const FTransform T = bBox ? SMC->GetComponentTransform() : FTransform::Identity;
	const FBox Box = bBox ? SMC->GetStaticMesh()->GetBoundingBox() : FBox(FVector::ZeroVector, FVector::ZeroVector);
	const FVector2D C2(Centre);
	Guards.Sort([&C2](const AVLKing& A, const AVLKing& B) { return FVector2D::DistSquared(FVector2D(A.GetFeet()), C2) < FVector2D::DistSquared(FVector2D(B.GetFeet()), C2); });
	auto PostAt = [&](float Angle, float Margin) -> FVector2D
	{
		const FVector Dir(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
		if (!bBox)
		{
			return C2 + FVector2D(Dir) * Margin;
		}
		// where a ray from the box's middle that way leaves the box, then Margin further out
		const FVector Local = T.InverseTransformVectorNoScale(Dir);
		const FVector Half = Box.GetExtent() * T.GetScale3D().GetAbs();
		const float Out = FMath::Min(FMath::Abs(Local.X) > 1e-3f ? float(Half.X / FMath::Abs(Local.X)) : 1e9f, FMath::Abs(Local.Y) > 1e-3f ? float(Half.Y / FMath::Abs(Local.Y)) : 1e9f);
		return FVector2D(T.TransformPosition(Box.GetCenter())) + FVector2D(Dir) * (Out + Margin);
	};
	float Perimeter0 = 2.f * PI * 230.f;
	if (bBox)
	{
		const FVector S = Box.GetSize() * T.GetScale3D();
		Perimeter0 = 2.f * float(S.X + S.Y);
	}
	int32 Placed = 0, Ring = 0;
	TArray<FVector2D> Posts;
	while (Placed < Guards.Num())
	{
		const float Margin = (bUnitWard ? 230.f : 170.f) + Ring * 120.f;
		const float Perimeter = bUnitWard ? 2.f * PI * Margin : Perimeter0 + 2.f * PI * Margin;
		const int32 Cap = FMath::Max(4, FMath::FloorToInt(Perimeter / 130.f));
		const int32 InRing = FMath::Min(Cap, Guards.Num() - Placed);
		const FVector2D First = FVector2D(Guards[Placed]->GetFeet()) - C2;
		const float Start = FMath::Atan2(First.Y, First.X);
		for (int32 k = 0; k < InRing; ++k)
		{
			Posts.Add(PostAt(Start + 2.f * PI * k / InRing + Ring * 0.4f, Margin));
		}
		Placed += InRing;
		++Ring;
	}
	for (int32 i = 0; i < Guards.Num(); ++i)
	{
		AVLKing* U = Guards[i];
		FGuardPost& G = GuardPosts.AddDefaulted_GetRef();
		G.Unit = U;
		G.Ward = Ward;
		G.Platoon = Platoon;
		G.Offset = bUnitWard ? Posts[i] - C2 : Posts[i];
		Detach(U);                  // (one on the lookout comes down; one walking to the tower stays down)
		// off it goes (the order is given here so that whatever it was doing ends now; it is a leg of the guard)
		{
			TGuardValue<bool> Inner(bInnerOrder, true);
			TGuardValue<bool> Quiet(bQuietMove, true);
			OrderMove({ U }, FVector(Posts[i].X, Posts[i].Y, Centre.Z), false, EVLFormation::Line);
		}
		G.bSent = true;
		G.SentFor = C2;
	}
	if (UVLBattle::PlaysHere(Guards[0]->Team))
	{
		AddMarker(Centre);
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* B = Battle ? Battle->FindBuilding(Ward) : nullptr;
	UE_LOG(LogSovereignRealms, Log, TEXT("guard: %d unit(s) guard %s"), Guards.Num(), B ? *B->Name : (bUnitWard ? *Cast<AVLKing>(Ward)->GetDisplayName() : *Ward->GetName()));
	return Guards.Num();
}

AActor* UVLCommand::GuardWardOf(const AVLKing* Unit, float* OutLeash) const
{
	if (VLNet::IsClient(this))
	{
		AActor* Ward = Unit && Unit->NetOrders.Kind == 2 ? VLNet::FromRef(this, Unit->NetOrders.Ward) : nullptr;
		if (Ward && OutLeash)
		{
			const UVLArcherCombat* Bow = UVLArcherCombat::For(const_cast<AVLKing*>(Unit), false);
			*OutLeash = Bow ? FMath::Max(GuardLeash, Bow->Range) : GuardLeash;
		}
		return Ward;
	}
	for (const FGuardPost& G : GuardPosts)
	{
		if (G.Unit.Get() == Unit && G.Ward.IsValid())
		{
			if (OutLeash)
			{
				// an archer keeps her reach: she shoots what comes at the ward from as far as she can
				const UVLArcherCombat* Bow = UVLArcherCombat::For(const_cast<AVLKing*>(Unit), false);
				*OutLeash = Bow ? FMath::Max(GuardLeash, Bow->Range) : GuardLeash;
			}
			return G.Ward.Get();
		}
	}
	return nullptr;
}

void UVLCommand::GetGuards(const AActor* Ward, TArray<AVLKing*>& Out) const
{
	Out.Reset();
	if (VLNet::IsClient(this))
	{
		for (AVLKing* U : NetOwnUnits())
		{
			if (Ward && GuardWardOf(U) == Ward)
			{
				Out.Add(U);
			}
		}
		return;
	}
	for (const FGuardPost& G : GuardPosts)
	{
		if (G.Ward.Get() == Ward && G.Unit.IsValid() && G.Unit->IsAlive())
		{
			Out.Add(G.Unit.Get());
		}
	}
}

int32 UVLCommand::OrderRoam(const TArray<AVLKing*>& InUnits)
{
	if (VLNet::SendOrder(this, EVLNetOrder::Roam, InUnits))
	{
		return InUnits.FilterByPredicate([](const AVLKing* U) { return U && U->KindId() == EVLUnitKind::Spy; }).Num();
	}
	TArray<AVLKing*> Spies = Living(InUnits).FilterByPredicate([](const AVLKing* U) { return U->KindId() == EVLUnitKind::Spy; });
	if (Spies.Num() == 0)
	{
		return 0;
	}
	OrderStop(Spies);
	for (AVLKing* U : Spies)
	{
		FRoamer& R = Roamers.AddDefaulted_GetRef();
		R.Unit = U;
		R.Visited.Add(FVector2D(U->GetFeet()));
		PickRoamPoint(R);
		UE_LOG(LogSovereignRealms, Log, TEXT("roam: %s sets out"), *U->GetDisplayName());
	}
	return Spies.Num();
}

bool UVLCommand::IsRoaming(const AVLKing* Unit) const
{
	if (VLNet::IsClient(this))
	{
		return Unit && Unit->NetOrders.Kind == 3;
	}
	return Roamers.ContainsByPredicate([Unit](const FRoamer& R) { return R.Unit.Get() == Unit; });
}

bool UVLCommand::PickRoamPoint(FRoamer& R)
{
	AVLKing* U = R.Unit.Get();
	UVLGrid* Grid = UVLGrid::Get(this);
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!U || !Grid || !Grid->EnsureBuilt())
	{
		return false;
	}
	// a few spots 20-70 m off; ground it has not been to lately is worth most (there is no fog of war here to
	// explore), then distance; never inside the reach of a foe's tower or castle
	const FVector Me = U->GetFeet();
	const int32 MyNode = Grid->NodeAt(Me) != INDEX_NONE ? Grid->NodeAt(Me) : Grid->NearestNode(Me, 8);
	const int32 Region = MyNode != INDEX_NONE ? Grid->RegionOf(MyNode) : 0;
	FBox2D Bounds = Grid->GetBounds();
	Bounds = Bounds.ExpandBy(-FMath::Min(1500.f, float(Bounds.GetSize().GetMin()) * 0.05f));
	FVector Best = Me;
	float BestScore = -1e9f;
	for (int32 i = 0; i < 12; ++i)
	{
		const float A = FMath::FRandRange(0.f, 2.f * PI), Dist = FMath::FRandRange(2000.f, 7000.f);
		FVector P(FMath::Clamp(Me.X + FMath::Cos(A) * Dist, Bounds.Min.X, Bounds.Max.X), FMath::Clamp(Me.Y + FMath::Sin(A) * Dist, Bounds.Min.Y, Bounds.Max.Y), Me.Z);
		const int32 Node = Grid->NearestNode(P, 20, Region);
		if (Node == INDEX_NONE)
		{
			continue;
		}
		P = Grid->NodePos(Node);
		float Score = FVector::Dist2D(P, Me) * 0.2f + FMath::FRandRange(0.f, 600.f);
		if (!R.Visited.ContainsByPredicate([&P](const FVector2D& V) { return FVector2D::DistSquared(V, FVector2D(P)) < FMath::Square(2500.f); }))
		{
			Score += 4000.f;
		}
		if (Battle)
		{
			for (const FVLBuildingState& B : Battle->GetBuildings())
			{
				if (B.IsAlive() && B.Team >= 0 && B.Team != U->Team && (B.Kind == EVLBuilding::Tower || B.Kind == EVLBuilding::Castle || B.Kind == EVLBuilding::CatapultTower)
					&& Battle->DistanceTo(B.Actor.Get(), P) < VLRules::Level(B.Kind, B.Level).Range + 600.f)
				{
					Score -= 6000.f;
				}
			}
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = P;
		}
	}
	if (BestScore < -1e8f)
	{
		return false;
	}
	{
		TGuardValue<bool> Inner(bInnerOrder, true);
		TGuardValue<bool> Quiet(bQuietMove, true);
		OrderMove({ U }, Best, false, EVLFormation::Line);
	}
	R.LegTime = 0.f;
	R.Visited.Add(FVector2D(Best));
	if (R.Visited.Num() > 24)
	{
		R.Visited.RemoveAt(0);
	}
	return true;
}

void UVLCommand::OnStruck(AVLKing* Victim, AActor* By)
{
	const int32 Index = Roamers.IndexOfByPredicate([Victim](const FRoamer& R) { return R.Unit.Get() == Victim; });
	UVLBattle* Battle = UVLBattle::Get(this);
	if (Index == INDEX_NONE || !Victim || Victim->IsDead() || !Battle || (By && Battle->TeamOf(By) == Victim->Team))
	{
		return;
	}
	// struck while roaming (a tower's arrow too): it drops the roam and runs home to its castle's door
	Roamers.RemoveAt(Index);
	if (AActor* Castle = Battle->GetCastle(Victim->Team))
	{
		FVector Door, Rally, Front;
		Battle->FrontOf(Castle, Door, Rally, Front);
		TGuardValue<bool> Quiet(bQuietMove, true);
		OrderMove({ Victim }, Rally, true, EVLFormation::Line);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("roam: %s struck, runs home"), *Victim->GetDisplayName());
	if (Battle->IsHuman(Victim->Team))
	{
		const FVector At = Victim->GetActorLocation();
		Battle->PushAlertTo(Victim->Team, FString::Printf(TEXT("Your %s was attacked: running home"), *Victim->GetDisplayName()), EVLAlert::Attack, &At);
	}
}

int32 UVLCommand::Dismiss(const TArray<AVLKing*>& InUnits)
{
	if (VLNet::SendOrder(this, EVLNetOrder::Dismiss, InUnits))
	{
		return InUnits.FilterByPredicate([](const AVLKing* U) { return U && U->IsTroop(); }).Num();
	}
	int32 N = 0;
	for (AVLKing* U : Living(InUnits))
	{
		if (!U->IsTroop())
		{
			continue;               // King David is not sent away
		}
		ClearStanding({ U });
		OnUnitDied(U);
		if (U->IsJonathan())
		{
			// (2026-12-07) dismissed as any troop: gone for good, not back to his platoon nor to the castle for free
			if (U->Team == UVLBattle::Mine())
			{
				JonathanPlatoon = INDEX_NONE;
			}
			if (UVLBattle* Battle = UVLBattle::Get(this))
			{
				Battle->OnJonathanDismissed(U);
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("dismiss: %s at %s"), *U->GetDisplayName(), *U->GetFeet().ToCompactString());
		U->Die();                   // quietly: no cry, not counted as lost
		++N;
	}
	return N;
}

void UVLCommand::FormUpNow(const TArray<AVLKing*>& InUnits, EVLFormation Shape)
{
	if (VLNet::SendOrder(this, EVLNetOrder::FormUp, InUnits, nullptr, FVector::ZeroVector, false, false, uint8(Shape)))
	{
		return;
	}
	const TArray<AVLKing*> All = Living(InUnits);
	const UVLBattle* FormBattle = UVLBattle::Get(this);
	if (All.Num() < 2 || !(FormBattle ? FormBattle->IsHuman(All[0]->Team) : All[0]->Team == UVLBattle::Mine()))
	{
		return;
	}
	// (those left be below, in a fight or on an order of the formation's: they re-form in the new shape after it; Loose
	// is no formation)
	if (Shape == EVLFormation::Loose)
	{
		ForgetFormation(All);
	}
	for (FFormationHold& H : FormationHolds)
	{
		if (H.Shape != Shape && H.Members.ContainsByPredicate([&All](const TWeakObjectPtr<AVLKing>& M) { return All.Contains(M.Get()); }))
		{
			H.Shape = Shape;
			H.bGap = true;          // (the places worked out afresh)
		}
	}
	// the hero the player plays stays where his hands put him: the rest form up on him
	AVLKing* Hand = nullptr;
	TArray<AVLKing*> Units;
	for (AVLKing* U : All)
	{
		if (PlayedByHand(U))
		{
			Hand = U;
			continue;
		}
		TArray<FVector> Route;
		bool bLoop = false;
		int32 Next = 0;
		if (U->IsGarrisoned() || IsFightingNow(U) || IsInOrderedFight(U) || HasChain(U) || FollowedBy(U) || GuardWardOf(U) || IsRoaming(U)
			|| GetRoute(U, Route, bLoop, Next) || (U->IsOnOrder() && !U->HasOrder()))
		{
			continue;               // a standing order of its own (or legs queued): the shape is its from its next order
		}
		Units.Add(U);
	}
	if (Units.Num() == 0 || (Units.Num() < 2 && !Hand))
	{
		return;
	}
	TGuardValue<bool> Quiet(bQuietMove, true);
	// on a plain move: re-sent to the goal they are walking to, in the new shape (their slots lie round it)
	TArray<AVLKing*> Walking = Units.FilterByPredicate([](const AVLKing* U) { return U->HasOrder() && U->GetWaypoints().Num() > 0; });
	FVector Goal = FVector::ZeroVector;
	bool bRun = false;
	if (Walking.Num() > 0)
	{
		for (const AVLKing* U : Walking)
		{
			Goal += U->GetWaypoints().Last();
			bRun |= U->IsAutoRunning();
		}
		Goal /= Walking.Num();
	}
	if (Walking.Num() > 0 && !Hand && FVector::Dist2D(Goal, Centroid(Units)) > 1000.f)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("form up: %d in %s, on the march to %s"), Units.Num(), FormationName(Shape), *Goal.ToCompactString());
		OrderMove(Units, Goal, bRun, Shape);
		return;
	}
	// standing: they form up where they are, on their anchor (the hero played, else the platoon's leader, else a
	// hero among them; the anchor keeps its place) or round their middle, facing as the anchor (else most) face
	TArray<AVLKing*> Group = Units;
	AVLKing* Anchor = Hand;
	if (!Anchor)
	{
		AVLKing* const* L = Units.FindByPredicate([this](const AVLKing* U) { return IsPlatoonLeader(U); });
		if (!L)
		{
			L = Units.FindByPredicate([](const AVLKing* U) { return U->KindId() == EVLUnitKind::King || U->KindId() == EVLUnitKind::Jonathan; });
		}
		Anchor = L ? *L : nullptr;
	}
	if (Hand)
	{
		Group.Add(Hand);
	}
	FVector2D Facing = FVector2D::ZeroVector;
	if (Anchor)
	{
		Facing = FVector2D(Anchor->GetActorForwardVector());
	}
	else
	{
		for (const AVLKing* U : Group)
		{
			Facing += FVector2D(U->GetActorForwardVector());
		}
	}
	if (Facing.IsNearlyZero())
	{
		Facing = FVector2D(1.f, 0.f);
	}
	const FVector Middle = Centroid(Group);
	TArray<FVector2D> Slots2D;
	VLFormation::ComputeSlots(Group, FVector2D(Middle), Slots2D, Shape, Anchor, Facing.GetSafeNormal());
	if (Anchor)
	{
		const FVector2D Shift = FVector2D(Anchor->GetFeet()) - Slots2D[Group.IndexOfByKey(Anchor)];
		for (FVector2D& S : Slots2D)
		{
			S += Shift;
		}
	}
	FVector Ground = Anchor ? Anchor->GetFeet() : Middle;
	TArray<FVector> Slots;
	if (UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->EnsureBuilt())
	{
		Grid->FitSlots(Ground, Slots2D, Slots, true);     // (formed up on open ground, never in a field)
	}
	else
	{
		for (const FVector2D& S : Slots2D)
		{
			Slots.Add(FVector(S.X, S.Y, Ground.Z));
		}
	}
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		if (Group[i] != Hand && (Group[i] != Anchor || FVector::Dist2D(Group[i]->GetFeet(), Slots[i]) > 60.f))
		{
			OrderMove({ Group[i] }, Slots[i], false, EVLFormation::Line);
		}
	}
	// (remembered in this shape where they stand: BACK INTO FORMATION AFTER A FIGHT)
	TArray<AVLKing*> Kept;
	TArray<FVector> KeptSlots;
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		if (Group[i] != Hand && Slots.IsValidIndex(i))
		{
			Kept.Add(Group[i]);
			KeptSlots.Add(Slots[i]);
		}
	}
	KeepFormation(Kept, KeptSlots, Ground, Facing.GetSafeNormal(), Shape);
	AddMarker(Ground);
	UE_LOG(LogSovereignRealms, Log, TEXT("form up: %d in %s where they stand, on %s"), Units.Num(), FormationName(Shape), Anchor ? *Anchor->GetDisplayName() : TEXT("their middle"));
}

// ------------------------------------------------------------------------------------------------ back into formation after a fight

bool UVLCommand::HoldsFormation(const AVLKing* Unit) const
{
	if (!Unit)
	{
		return false;
	}
	for (const FFormationHold& H : FormationHolds)
	{
		if (H.Members.ContainsByPredicate([Unit](const TWeakObjectPtr<AVLKing>& M) { return M.Get() == Unit; }))
		{
			return true;
		}
	}
	return false;
}

void UVLCommand::KeepFormation(const TArray<AVLKing*>& Units, const TArray<FVector>& Slots, const FVector& Anchor, const FVector2D& Facing, EVLFormation Shape, AActor* Target)
{
	ForgetFormation(Units);
	const UWorld* World = GetWorld();
	const UVLBattle* Battle = UVLBattle::Get(this);
	// (the host's: a joining game sends its orders there; the enemy commander's squads place their own troops)
	if (Shape == EVLFormation::Loose || Units.Num() < 2 || !World || World->GetNetMode() == NM_Client || !Battle || CVarFormationReform.GetValueOnGameThread() == 0)
	{
		return;
	}
	FFormationHold H;
	const bool bSlots = Slots.Num() == Units.Num();
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		AVLKing* U = Units[i];
		if (U && U->IsAlive() && Battle->IsHuman(U->Team) && !U->bTowerGuard && !U->bAmbient)
		{
			H.Members.Add(U);
			if (bSlots)
			{
				H.Slots.Add(Slots[i]);
			}
		}
	}
	if (H.Members.Num() < 2)
	{
		return;
	}
	H.Anchor = Anchor;
	H.Facing = Facing.IsNearlyZero() ? FVector2D(1.f, 0.f) : Facing.GetSafeNormal();
	H.Shape = Shape;
	H.Target = Target;
	H.bAtSurvivors = Target != nullptr;
	H.Clock = 0.5f;
	H.Id = NextHoldId++;
	FormationHolds.Add(MoveTemp(H));
}

void UVLCommand::ForgetFormation(const TArray<AVLKing*>& Units, bool bFell)
{
	if (FormationHolds.Num() == 0 || Units.Num() == 0)
	{
		return;
	}
	for (int32 i = FormationHolds.Num() - 1; i >= 0; --i)
	{
		FFormationHold& H = FormationHolds[i];
		for (int32 m = H.Members.Num() - 1; m >= 0; --m)
		{
			AVLKing* M = H.Members[m].Get();
			if (M && Units.Contains(M))
			{
				if (H.Slots.Num() == H.Members.Num())
				{
					H.Slots.RemoveAt(m);
				}
				H.Members.RemoveAt(m);
				H.bGap |= bFell;
				if (!bFell)
				{
					M->bArriveTurn = false;     // (a newer order: the formation's way is no longer its)
				}
			}
		}
		if (H.Members.Num() == 0)
		{
			FormationHolds.RemoveAt(i);
		}
	}
}

void UVLCommand::TickFormationHolds(float Step, double Now)
{
	if (FormationHolds.Num() == 0)
	{
		return;
	}
	const UWorld* World = GetWorld();
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (CVarFormationReform.GetValueOnGameThread() == 0 || !World || World->GetNetMode() == NM_Client || !Battle)
	{
		FormationHolds.Reset();
		return;
	}
	auto OnRoute = [this](const AVLKing* U)
	{
		return Routes.ContainsByPredicate([U](const FRoute& R) { return R.Members.ContainsByPredicate([U](const TWeakObjectPtr<AVLKing>& M) { return M.Get() == U; }); });
	};
	for (int32 i = FormationHolds.Num() - 1; i >= 0; --i)
	{
		FFormationHold& H = FormationHolds[i];
		// the fallen leave a gap; one taken out of the formation's ways (played by hand, following, on guard, roaming,
		// shooting at the ground, in a tower, boarding or aboard a ship) leaves it
		for (int32 m = H.Members.Num() - 1; m >= 0; --m)
		{
			AVLKing* U = H.Members[m].Get();
			const bool bFell = !U || U->IsDead();
			FVector Aim;
			if (bFell || PlayedByHand(U) || U->IsGarrisoned() || U->PendingGarrison.IsValid() || AVLTroopShip::Of(U) || FollowedBy(U) || GuardWardOf(U) || IsRoaming(U)
				|| GroundAimOf(U, Aim))
			{
				if (H.Slots.Num() == H.Members.Num())
				{
					H.Slots.RemoveAt(m);
				}
				H.Members.RemoveAt(m);
				H.bGap |= bFell;
			}
		}
		if (H.Members.Num() == 0)
		{
			FormationHolds.RemoveAt(i);
			continue;
		}
		H.Clock -= Step;
		if (H.Clock > 0.f)
		{
			continue;
		}
		H.Clock = 0.5f;
		// the fight is not over while any of it fights, walks (to a foe, back to its post, on its order) or has an order
		// of the formation's still to do (a chain, a route, a march on a target, a walk or an attack it broke off)
		bool bBusy = false;
		for (const TWeakObjectPtr<AVLKing>& M : H.Members)
		{
			const AVLKing* U = M.Get();
			if (IsFightingNow(U))
			{
				H.Tries = 0;
				bBusy = true;
				break;
			}
			if (U->IsOnOrder() || HasSavedWalk(U) || HasSavedAttack(U) || HasChain(U) || OnRoute(U) || ApproachTargetOf(U))
			{
				bBusy = true;
				break;
			}
		}
		if (bBusy)
		{
			H.QuietSince = -1.0;
			continue;
		}
		// anyone out of its place (or a place to work out afresh)?
		const bool bTargetUp = H.Target.IsValid() && Battle->IsAlive(H.Target.Get());
		bool bOut = H.bGap || H.bAtSurvivors || H.Slots.Num() != H.Members.Num();
		for (int32 m = 0; m < H.Members.Num() && !bOut; ++m)
		{
			bOut = FVector::DistSquared2D(H.Members[m]->GetFeet(), H.Slots[m]) > FMath::Square(ReformSlack);
		}
		if (bOut && H.Tries >= 3 && !H.bGap && !H.bAtSurvivors && H.Slots.Num() == H.Members.Num())
		{
			// three walks back with no fight between them and still not there (a place it cannot get to): where it stands is its place
			for (int32 m = 0; m < H.Members.Num(); ++m)
			{
				if (FVector::DistSquared2D(H.Members[m]->GetFeet(), H.Slots[m]) > FMath::Square(ReformSlack))
				{
					H.Slots[m] = H.Members[m]->GetFeet();
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("formation %d: some could not get back to their places; they keep where they stand"), H.Id);
			bOut = false;
		}
		if (!bOut)
		{
			H.QuietSince = -1.0;
			continue;
		}
		if (H.QuietSince < 0.0)
		{
			H.QuietSince = Now;
			continue;
		}
		if (Now - H.QuietSince < (bTargetUp ? ReformGiveUp : ReformDelay) || Now - H.ReformedAt < ReformCooldown)
		{
			continue;
		}
		// no foe's troop left for any of them to go for (else the auto-combat takes it up: wait a full ReformDelay after it)
		bool bFoe = false;
		for (const TWeakObjectPtr<AVLKing>& M : H.Members)
		{
			if (Battle->HasFoeToFight(M.Get(), true))
			{
				bFoe = true;
				break;
			}
		}
		if (bFoe)
		{
			H.QuietSince = Now;
			continue;
		}
		Reform(H, Now);
	}
}

void UVLCommand::Reform(FFormationHold& H, double Now)
{
	TArray<AVLKing*> Units;
	for (const TWeakObjectPtr<AVLKing>& M : H.Members)
	{
		Units.Add(M.Get());
	}
	const bool bFresh = H.bGap || H.bAtSurvivors || H.Slots.Num() != Units.Num();
	const TCHAR* Where = TEXT("at their goal");
	if (H.bAtSurvivors)
	{
		H.Anchor = Centroid(Units);     // (the attack's ground: where the survivors stand)
		Where = TEXT("where they won");
	}
	if (bFresh)
	{
		// the shape worked out afresh for those left: the survivors close the gaps (ComputeSlots puts the front-most in
		// the front rank, left stays left)
		AVLKing* const* Leader = Units.FindByPredicate([this](const AVLKing* U) { return IsPlatoonLeader(U); });
		TArray<FVector2D> Slots2D;
		VLFormation::ComputeSlots(Units, FVector2D(H.Anchor), Slots2D, H.Shape, Leader ? *Leader : nullptr, H.Facing);
		H.Slots.Reset();
		if (UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->EnsureBuilt())
		{
			Grid->FitSlots(H.Anchor, Slots2D, H.Slots, true);
		}
		if (H.Slots.Num() != Units.Num())
		{
			H.Slots.Reset();
			for (const FVector2D& S : Slots2D)
			{
				H.Slots.Add(FVector(S.X, S.Y, H.Anchor.Z));
			}
		}
	}
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(H.Facing.Y, H.Facing.X));
	TGuardValue<bool> Inner(bInnerOrder, true);         // (their own walk: a foe that comes on is fought, and no standing order ends)
	TGuardValue<bool> Quiet(bQuietMove, true);
	TGuardValue<bool> NoHold(bNoFormationHold, true);
	int32 Walk = 0;
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		AVLKing* U = Units[i];
		const FVector Slot = H.Slots[i];
		const float Off = FVector::Dist2D(U->GetFeet(), Slot);
		if (Off > 90.f)
		{
			OrderMove({ U }, Slot, Off > 3000.f, EVLFormation::Line);
			++Walk;
		}
		U->ArriveYaw = Yaw;
		U->bArriveTurn = true;          // (it faces the formation's way once there: AVLKing::PollInput)
		U->Post = Slot;                 // (its post is its place: a walk home or a Defensive troop's return comes back here)
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("formation %d: %d re-form in %s %s%s, %d walk back to their places"), H.Id, Units.Num(), FormationName(H.Shape), Where,
		H.bGap ? TEXT(", closing the gaps of the fallen") : TEXT(""), Walk);
	H.bGap = false;
	H.bAtSurvivors = false;
	H.Target = nullptr;
	H.QuietSince = -1.0;
	H.ReformedAt = Now;
	++H.Tries;
}

int32 UVLCommand::OrderFollow(const TArray<AVLKing*>& InUnits, AVLKing* Leader, bool bMarker)
{
	if (!Leader || Leader->IsDead())
	{
		return 0;
	}
	if (VLNet::SendOrder(this, EVLNetOrder::Follow, InUnits, nullptr, FVector::ZeroVector, false, false, 0, Leader))
	{
		if (bMarker)
		{
			AddMarker(Leader->GetFeet());
		}
		return FMath::Max(0, InUnits.Num() - (InUnits.Contains(Leader) ? 1 : 0));
	}
	TArray<AVLKing*> Units = Living(InUnits);
	Units.Remove(Leader);
	Units.RemoveAll([Leader](const AVLKing* U) { return U->Team != Leader->Team || U->IsGarrisoned(); });
	if (Units.Num() == 0)
	{
		return 0;
	}
	ClearStanding(Units);
	for (AVLKing* U : Units)
	{
		Detach(U);              // (one walking to the tower stays down)
		StopAttack(U);
		U->ClearQueue();
		U->StopOrder();         // (2026-12-08: and the walk it was on: it forms up on him now, TickFollowGroup)
		U->bAutoAttack = false;
		Followers.Add({ U, Leader });
		OrderedApart.Remove(U); // (following again: its platoon's played hero keeps it with him)
	}
	// following one of their own platoon makes it the platoon's leader
	const int32 P = PlatoonIndexOf(Leader);
	if (P != INDEX_NONE && Units.ContainsByPredicate([this, P](const AVLKing* U) { return PlatoonIndexOf(U) == P; }))
	{
		MakeLeader(Leader);
	}
	if (UVLBattle::PlaysHere(Leader->Team) && !bQuietMove && bMarker)
	{
		AddMarker(Leader->GetFeet());
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("follow: %d unit(s) follow %s"), Units.Num(), *Leader->GetDisplayName());
	TickFollowers();            // (they set out at once)
	return Units.Num();
}

AVLKing* UVLCommand::FollowedBy(const AVLKing* Unit) const
{
	if (VLNet::IsClient(this))
	{
		return Unit && Unit->NetOrders.Kind == 4 ? Unit->NetOrders.Leader.Get() : nullptr;
	}
	const FFollower* F = Unit ? Followers.FindByPredicate([Unit](const FFollower& X) { return X.Unit.Get() == Unit; }) : nullptr;
	return F ? F->Leader.Get() : nullptr;
}

void UVLCommand::GetFollowers(const AVLKing* Leader, TArray<AVLKing*>& Out) const
{
	Out.Reset();
	if (VLNet::IsClient(this))
	{
		for (AVLKing* U : NetOwnUnits())
		{
			if (Leader && FollowedBy(U) == Leader)
			{
				Out.AddUnique(U);
			}
		}
		return;
	}
	for (const FFollower& F : Followers)
	{
		if (AVLKing* U = F.Unit.Get(); U && U->IsAlive() && Leader && F.Leader.Get() == Leader)
		{
			Out.AddUnique(U);
		}
	}
}

bool UVLCommand::FollowAllowsFight(const AVLKing* Unit, const AActor* Foe) const
{
	// FOLLOW ME COMES FIRST (2026-12-08, the owner: "the follow me command [hasn't] proper priority"): it is the
	// player's order, and a follower's own fights stay close to him: nothing at its full 40 m, no chase away from him
	const AVLKing* L = Unit && Foe ? FollowedBy(Unit) : nullptr;
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!L || !Battle)
	{
		return true;
	}
	const FVector Me = Unit->GetFeet();
	if (FVector::DistSquared2D(Me, L->GetFeet()) > FMath::Square(FollowLeash))
	{
		return false;           // (on its way back to him: nothing on the way draws it off)
	}
	if (Unit->IsRanged())
	{
		// (from her place, at what her bow reaches: she never walks up to a foe; standing while he walks on: she
		// waits to be sent after him and shoots on the move)
		const UVLArcherCombat* Bow = UVLArcherCombat::For(const_cast<AVLKing*>(Unit), false);
		return (!Bow || Battle->DistanceTo(Foe, Me) <= Bow->Range) && (Unit->HasOrder() || L->GetVelocity().SizeSquared2D() < FMath::Square(150.f));
	}
	const UWorld* World = GetWorld();
	const bool bStruck = World && Unit->LastStruckBy.Get() == Foe && World->GetTimeSeconds() - Unit->LastStruckTime < 3.0;
	return Battle->DistanceTo(Foe, L->GetFeet()) <= FollowEngage || (bStruck && Battle->DistanceTo(Foe, Me) <= FollowEngage);
}

void UVLCommand::EndFollow(AVLKing* Leader)
{
	TArray<AVLKing*> Units;
	GetFollowers(Leader, Units);
	if (Units.Num() == 0)
	{
		return;
	}
	TGuardValue<bool> Inner(bInnerOrder, true);     // (not ordered apart: TickPlatoonLeads calls them in again once he is played)
	OrderStop(Units);
	UE_LOG(LogSovereignRealms, Log, TEXT("follow: %s is no longer played, %d stop following and stand"), *Leader->GetDisplayName(), Units.Num());
}

// ------------------------------------------------------------------------------------------------ order chains

bool UVLCommand::OrderChain(const TArray<AVLKing*>& InUnits, AActor* Target, const FVector& Ground, bool bRun, EVLFormation Shape, bool bQueue, AVLKing* Rejoin)
{
	if (VLNet::SendOrder(this, EVLNetOrder::Chain, InUnits, Target, Ground, bRun, bQueue, uint8(Shape), Rejoin))
	{
		AddMarker(Target ? Target->GetActorLocation() : Ground);
		return InUnits.Num() > 0;
	}
	TArray<AVLKing*> Units = Living(InUnits);
	Units.RemoveAll([](const AVLKing* U) { return U->bTowerGuard || PlayedByHand(U); });
	AVLTroopShip::HoldAboard(Units);
	const UVLBattle* Battle = UVLBattle::Get(this);
	FChainItem Item;
	Item.bAttack = Target != nullptr;
	Item.Target = Target;
	Item.Ground = Target ? Target->GetActorLocation() : Ground;
	Item.bRun = bRun;
	// (2026-12-02, the owner: "any troops can storm a boat if its capacity is enough") a foe's ship lying landed: they all
	// storm it, as many as it has room for (AVLTroopShip::OrderStorm, VLTroopShipBoarding.cpp); the rest attack it as before
	if (AVLTroopShip* Deck = Item.bAttack && !bQueue && Units.Num() > 0 ? AVLTroopShip::StormTarget(Cast<AVLTroopShip>(Target), Units[0]->Team) : nullptr)
	{
		Deck->OrderStorm(Units, bRun);
		if (Units.Num() == 0)
		{
			return true;
		}
	}
	if (Item.bAttack)
	{
		// (only those who can fight it: the others are left as they are)
		Units.RemoveAll([Battle, Target](const AVLKing* U) { return !CanAttack(U) || (Battle && !Battle->IsHostile(Target, U->Team)); });
	}
	if (Units.Num() == 0 && !Item.bAttack && !bQueue && !Ground.IsZero())
	{
		OrderMove(InUnits, Ground, bRun, Shape);    // (a plain move at once, nobody on a chain: as it always was)
		return true;
	}
	if (Units.Num() == 0 || (!Item.bAttack && Ground.IsZero()))
	{
		return false;
	}
	const bool bPlayer = UVLBattle::PlaysHere(Units[0]->Team);
	if (bQueue)
	{
		// FIRST IN, FIRST OUT (the owner, 2026-12-01): on the end of the chain each is on (several chains: each its own;
		// part of a chain: a copy of it), else a new one that waits for what they are doing now
		QueueChainItem(Units, Item, Shape, Rejoin);
		if (bPlayer && !bQuietMove)
		{
			AddMarker(Item.Ground);
		}
		return true;
	}
	// at once: whatever they were doing ends (the order's own call ends their standing orders and chains)
	// THE ORDER STACK (MaxOrderStack), as it was until 2026-11-30: an attack given to units whose chain is on an attack
	// under way was pushed onto it, what that chain still had to do staying under the new target. It is off now
	// (bPushOnStack below, the owner: a fresh command replaces any objective it supersedes, never resumed later): a new
	// attack, as a plain move, ends the old chain and starts one of its own. (Read before the order is given: that ends their
	// old chain.) A plain move pushes nothing (the owner, 2026-11-30: "if you right-click, that's where they're going"):
	// it clears the chain and they go there; so does an attack given to units whose chain is not on an attack now.
	// Units from several chains (two groups sent at the tower one after the other, then selected together and sent at
	// the farm) each keep their own: one order for all of them (one ring round the target, one formation), then a chain
	// per old chain, the new item on top of what that one still had. Those on no chain get the new item alone.
	struct FPush
	{
		TArray<AVLKing*> Units;
		TArray<FChainItem> Under;
		AVLKing* Rejoin = nullptr;
	};
	TArray<FPush> Pushes;
	{
		TMap<int32, int32> PushOfChain;     // an old chain's index (INDEX_NONE: on none) > its push
		for (AVLKing* U : Units)
		{
			const int32 Ci = Chains.IndexOfByPredicate([U](const FChain& C) { return C.Members.Contains(U); });
			int32 Pi = INDEX_NONE;
			if (const int32* Found = PushOfChain.Find(Ci))
			{
				Pi = *Found;
			}
			else
			{
				Pi = Pushes.AddDefaulted();
				PushOfChain.Add(Ci, Pi);
				FPush& P = Pushes[Pi];
				P.Rejoin = Rejoin;
				if (Ci != INDEX_NONE)
				{
					const FChain& OldChain = Chains[Ci];
					// (NO PUSH since 2026-11-30, the owner: a fresh order replaces the objective it supersedes, the old target
					// and what was queued after it alike; only the units' own interruptions save and resume one,
					// SaveAttack / SaveWalk. Shift still queues on the end of the chain, above.)
					constexpr bool bPushOnStack = false;
					const bool bPush = bPushOnStack && Item.bAttack && OldChain.bStarted && OldChain.Items.Num() > 0 && OldChain.Items[0].bAttack;
					for (int32 k = 0; bPush && k < OldChain.Items.Num(); ++k)
					{
						const FChainItem& Old = OldChain.Items[k];
						const bool bGone = Old.bAttack && (!Old.Target.IsValid() || Old.Target.Get() == Target || (Battle && !Battle->IsAlive(Old.Target.Get())));
						if (!bGone && P.Under.Num() < MaxOrderStack - 1)
						{
							P.Under.Add(Old);
						}
					}
					if (!P.Rejoin)
					{
						P.Rejoin = OldChain.Rejoin.Get();   // (the hero's followers still fall in behind him at the end)
					}
				}
			}
			Pushes[Pi].Units.Add(U);
		}
	}
	const bool bAnyUnder = Pushes.ContainsByPredicate([](const FPush& P) { return P.Under.Num() > 0; });
	if (Item.bAttack)
	{
		if (OrderAttack(Units, Target, bRun, true) == 0)
		{
			return false;
		}
	}
	else
	{
		OrderMove(bAnyUnder ? Units : InUnits, Ground, bRun, Shape);
	}
	for (const FPush& P : Pushes)
	{
		if (!Item.bAttack && P.Under.Num() == 0)
		{
			continue;                       // (a plain walk with nothing under it needs no chain: a Shift walk after it is their pathway)
		}
		FChain& C = Chains.AddDefaulted_GetRef();
		C.Id = NextChainId++;
		for (AVLKing* U : P.Units)
		{
			C.Members.Add(U);
		}
		C.Items.Add(Item);
		C.Items.Append(P.Under);
		C.Shape = Shape;
		C.Rejoin = P.Rejoin;
		C.bStarted = true;
		C.Settle = 0.6f;
		if (P.Under.Num() > 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("chain %d: %d unit(s) %s %s, pushed on the order stack (%d under it, next: %s %s)"), C.Id, P.Units.Num(),
				Item.bAttack ? TEXT("attack") : TEXT("walk to"), Item.bAttack ? *GetNameSafe(Target) : *Ground.ToCompactString(), P.Under.Num(),
				P.Under[0].bAttack ? TEXT("attack") : TEXT("walk to"), P.Under[0].bAttack ? *GetNameSafe(P.Under[0].Target.Get()) : *P.Under[0].Ground.ToCompactString());
		}
	}
	return true;
}

void UVLCommand::QueueChainItem(const TArray<AVLKing*>& Units, const FChainItem& Item, EVLFormation Shape, AVLKing* Rejoin)
{
	const TCHAR* What = Item.bAttack ? TEXT("attack") : (Item.bAttackMove ? TEXT("attack-move to") : TEXT("walk to"));
	const FString Where = Item.bAttack ? GetNameSafe(Item.Target.Get()) : Item.Ground.ToCompactString();
	TArray<int32> Ids;                      // the chains they are on (by id: the array moves as copies are added)
	TArray<AVLKing*> Free;
	for (AVLKing* U : Units)
	{
		const FChain* On = Chains.FindByPredicate([U](const FChain& C) { return C.Members.Contains(U); });
		if (On)
		{
			Ids.AddUnique(On->Id);
		}
		else
		{
			Free.Add(U);
		}
	}
	for (const int32 Id : Ids)
	{
		const int32 Ci = Chains.IndexOfByPredicate([Id](const FChain& C) { return C.Id == Id; });
		if (Ci == INDEX_NONE)
		{
			continue;
		}
		TArray<AVLKing*> Mine = Units.FilterByPredicate([this, Ci](const AVLKing* U) { return Chains[Ci].Members.Contains(U); });
		const bool bWhole = !Chains[Ci].Members.ContainsByPredicate([&Units](const TWeakObjectPtr<AVLKing>& M) { return M.IsValid() && M->IsAlive() && !Units.Contains(M.Get()); });
		if (bWhole)
		{
			FChain& C = Chains[Ci];
			C.Items.Add(Item);
			if (!C.Rejoin.IsValid() && Rejoin)
			{
				C.Rejoin = Rejoin;
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("chain %d: %d unit(s), item %d: %s %s"), C.Id, C.Members.Num(), C.Items.Num(), What, *Where);
			continue;
		}
		// a part of the chain selected alone: it takes a copy of it (what is under way and what is queued, in order) with
		// the new item on its end; the others keep theirs as it was
		FChain Copy = Chains[Ci];
		Chains[Ci].Members.RemoveAll([&Mine](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || Mine.Contains(M.Get()); });
		Copy.Members.Reset();
		for (AVLKing* U : Mine)
		{
			Copy.Members.Add(U);
		}
		Copy.Id = NextChainId++;
		Copy.Items.Add(Item);
		if (!Copy.Rejoin.IsValid() && Rejoin)
		{
			Copy.Rejoin = Rejoin;
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("chain %d: %d unit(s) of chain %d go on with a copy of it, item %d: %s %s"), Copy.Id, Mine.Num(), Id, Copy.Items.Num(), What, *Where);
		Chains.Add(MoveTemp(Copy));
	}
	if (Free.Num() > 0)
	{
		ClearStandingForQueue(Free);        // (a patrol, a guard, a follow, a hold end; what they are doing now goes on)
		FChain& C = Chains.AddDefaulted_GetRef();
		C.Id = NextChainId++;
		for (AVLKing* U : Free)
		{
			C.Members.Add(U);
		}
		C.Items.Add(Item);
		C.Shape = Shape;
		C.Rejoin = Rejoin;
		C.bStarted = false;
		UE_LOG(LogSovereignRealms, Log, TEXT("chain %d: %d unit(s), item 1 (after what they are doing): %s %s"), C.Id, Free.Num(), What, *Where);
	}
}

bool UVLCommand::OnAttackMove(const AVLKing* Unit) const
{
	if (!Unit)
	{
		return false;
	}
	if (VLNet::IsClient(this))
	{
		TArray<FVector> Points;
		bool bLoop = true;
		int32 Next = 0;
		return GetRoute(Unit, Points, bLoop, Next) && !bLoop;
	}
	return Routes.ContainsByPredicate([Unit](const FRoute& R) { return !R.bLoop && R.Members.Contains(Unit); });
}

bool UVLCommand::HasQueuedOrders(const AVLKing* Unit) const
{
	return Unit && (HasChain(Unit) || OnAttackMove(Unit) || IsInOrderedFight(Unit));
}

void UVLCommand::SaveWalk(AVLKing* Unit)
{
	if (!Unit || !Unit->HasOrder())
	{
		return;
	}
	TArray<FVector> Route;
	FSavedWalk W;
	Unit->GetPathway(Route, W.Legs);
	W.bRun = Unit->IsAutoRunning();
	if (W.Legs.Num() > 0)
	{
		SavedWalks.Add(Unit, MoveTemp(W));
	}
}

bool UVLCommand::HasSavedWalk(const AVLKing* Unit) const
{
	return Unit && SavedWalks.Contains(TWeakObjectPtr<AVLKing>(const_cast<AVLKing*>(Unit)));
}

void UVLCommand::DropSavedWalk(const AVLKing* Unit)
{
	SavedWalks.Remove(TWeakObjectPtr<AVLKing>(const_cast<AVLKing*>(Unit)));
}

bool UVLCommand::ResumeWalk(AVLKing* Unit)
{
	FSavedWalk W;
	if (!Unit || !SavedWalks.RemoveAndCopyValue(Unit, W) || W.Legs.Num() == 0 || Unit->IsDead())
	{
		return false;
	}
	// (its own doing: the walk it was given goes on, no standing order of it ends, no marker)
	TGuardValue<bool> Inner(bInnerOrder, true);
	TGuardValue<bool> Quiet(bQuietMove, true);
	OrderMove({ Unit }, W.Legs[0], W.bRun, EVLFormation::Line);
	for (int32 i = 1; i < W.Legs.Num(); ++i)
	{
		Unit->QueueLeg(W.Legs[i], W.bRun);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("%s walks on to %s after fighting back (%d more point(s))"), *Unit->GetDisplayName(), *W.Legs[0].ToCompactString(), W.Legs.Num() - 1);
	return true;
}

void UVLCommand::SaveAttack(AVLKing* Unit, AActor* Target)
{
	if (Unit && Target)
	{
		SavedAttacks.Add(Unit, Target);
	}
}

bool UVLCommand::HasSavedAttack(const AVLKing* Unit) const
{
	return Unit && SavedAttacks.Contains(TWeakObjectPtr<AVLKing>(const_cast<AVLKing*>(Unit)));
}

AActor* UVLCommand::SavedAttackOf(const AVLKing* Unit) const
{
	const TWeakObjectPtr<AActor>* T = Unit ? SavedAttacks.Find(TWeakObjectPtr<AVLKing>(const_cast<AVLKing*>(Unit))) : nullptr;
	return T ? T->Get() : nullptr;
}

void UVLCommand::DropSavedAttack(const AVLKing* Unit)
{
	SavedAttacks.Remove(TWeakObjectPtr<AVLKing>(const_cast<AVLKing*>(Unit)));
}

bool UVLCommand::ResumeAttack(AVLKing* Unit)
{
	TWeakObjectPtr<AActor> T;
	if (!Unit || !SavedAttacks.RemoveAndCopyValue(Unit, T) || Unit->IsDead())
	{
		return false;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	AActor* Target = T.Get();
	if (!Target || (Battle && !Battle->IsAlive(Target)))
	{
		return false;       // (fallen meanwhile: its chain passes on to the next item)
	}
	// (its chain has moved on meanwhile, to a walk or another target: that is its order now)
	if (const FChain* C = Chains.FindByPredicate([Unit](const FChain& Ch) { return Ch.Members.Contains(Unit); });
		C && C->bStarted && C->Items.Num() > 0 && !(C->Items[0].bAttack && C->Items[0].Target.Get() == Target))
	{
		return false;
	}
	// (its own doing: the order it was given goes on, no standing order of it ends, no marker; an ordered fight again)
	TGuardValue<bool> Inner(bInnerOrder, true);
	TGuardValue<bool> Quiet(bQuietMove, true);
	const bool bOk = OrderAttack({ Unit }, Target, false, false) > 0;
	UE_LOG(LogSovereignRealms, Log, TEXT("%s goes back to its order: attack %s%s"), *Unit->GetDisplayName(), *Target->GetName(), bOk ? TEXT("") : TEXT(" (could not)"));
	return bOk;
}

void UVLCommand::GetRetaliations(TArray<FRetaliation>& Out) const
{
	Out.Reset();
	auto Add = [&Out](AVLKing* U) -> FRetaliation*
	{
		AActor* Foe = U && U->IsAlive() ? FightTarget(U) : nullptr;
		if (!Foe)
		{
			return nullptr;
		}
		FRetaliation& R = Out.AddDefaulted_GetRef();
		R.Unit = U;
		R.Foe = Foe;
		return &R;
	};
	for (const TPair<TWeakObjectPtr<AVLKing>, TWeakObjectPtr<AActor>>& P : SavedAttacks)
	{
		if (FRetaliation* R = Add(P.Key.Get()))
		{
			R->Resume = P.Value.Get();
		}
	}
	for (const TPair<TWeakObjectPtr<AVLKing>, FSavedWalk>& P : SavedWalks)
	{
		if (FRetaliation* R = Add(P.Key.Get()))
		{
			R->bWalk = P.Value.Legs.Num() > 0;
			R->WalkTo = R->bWalk ? P.Value.Legs[0] : FVector::ZeroVector;
		}
	}
}

bool UVLCommand::IsInOrderedFight(const AVLKing* Unit)
{
	return Unit && IsFightingNow(Unit) && !Unit->bAutoAttack;
}

bool UVLCommand::HasChain(const AVLKing* Unit) const
{
	if (VLNet::IsClient(this))
	{
		return Unit && Unit->NetOrders.ChainId != 0;
	}
	return Unit && Chains.ContainsByPredicate([Unit](const FChain& C) { return C.Members.Contains(Unit); });
}

void UVLCommand::GetChains(TArray<FChainView>& Out) const
{
	Out.Reset();
	if (VLNet::IsClient(this))
	{
		// (the joining game: its own units' chains, as the host tells them: AVLKing::NetOrders)
		TMap<int32, int32> ById;
		for (AVLKing* U : NetOwnUnits())
		{
			const FVLNetUnitOrders& N = U->NetOrders;
			if (N.ChainId == 0)
			{
				continue;
			}
			int32* At = ById.Find(N.ChainId);
			if (!At)
			{
				FChainView& V = Out.AddDefaulted_GetRef();
				V.Id = N.ChainId;
				V.bStarted = N.bChainStarted;
				V.Rejoin = N.Rejoin.Get();
				for (const FVLNetOrderItem& I : N.Chain)
				{
					FChainItem& Item = V.Items.AddDefaulted_GetRef();
					Item.Target = VLNet::FromRef(this, I.Target);
					Item.Ground = I.Ground;
					Item.bAttack = (I.Bits & 1) != 0;
					Item.bRun = (I.Bits & 2) != 0;
					Item.bAttackMove = (I.Bits & 4) != 0;
				}
				At = &ById.Add(N.ChainId, Out.Num() - 1);
			}
			Out[*At].Members.Add(U);
		}
		return;
	}
	for (const FChain& C : Chains)
	{
		FChainView& V = Out.AddDefaulted_GetRef();
		for (const TWeakObjectPtr<AVLKing>& M : C.Members)
		{
			if (M.IsValid() && M->IsAlive())
			{
				V.Members.Add(M.Get());
			}
		}
		V.Items = C.Items;
		V.bStarted = C.bStarted;
		V.Rejoin = C.Rejoin.Get();
		V.Id = C.Id;
	}
}

void UVLCommand::IssueChainItem(FChain& C)
{
	TArray<AVLKing*> Live;
	for (const TWeakObjectPtr<AVLKing>& M : C.Members)
	{
		if (M.IsValid() && M->IsAlive())
		{
			Live.Add(M.Get());
		}
	}
	C.bStarted = true;
	C.Settle = 0.6f;
	C.RouteId = 0;
	// (an attack on a target that has fallen while it waited its turn is passed over: the next in order)
	const UVLBattle* Battle = UVLBattle::Get(this);
	while (C.Items.Num() > 1 && C.Items[0].bAttack && (!C.Items[0].Target.IsValid() || (Battle && !Battle->IsAlive(C.Items[0].Target.Get()))))
	{
		C.Items.RemoveAt(0);
	}
	if (Live.Num() == 0 || C.Items.Num() == 0)
	{
		return;
	}
	const FChainItem& It = C.Items[0];
	// (their chain's own orders: an inner hand, so the chain itself is not ended by them; no marker, no click)
	TGuardValue<bool> Inner(bInnerOrder, true);
	TGuardValue<bool> Quiet(bQuietMove, true);
	for (FApproach& A : Approaches)
	{
		A.Members.RemoveAll([&Live](const TWeakObjectPtr<AVLKing>& M) { return Live.Contains(M.Get()); });     // (the march on the last item is over)
	}
	if (It.bAttack)
	{
		if (AActor* T = It.Target.Get())
		{
			TGuardValue<bool> ChainOrder(bChainOrder, true);        // (it may march there in formation)
			OrderAttack(Live, T, It.bRun, false);
		}
	}
	else if (It.bAttackMove)
	{
		C.RouteId = StartAttackMoveRoute(Live, It.Ground, It.bRun, C.Shape);     // (done when its way is walked)
	}
	else
	{
		OrderMove(Live, It.Ground, It.bRun, C.Shape);
		for (AVLKing* U : Live)
		{
			U->bMoveOrder = true;       // (the player's walk, given through his chain: obeyed as his plain move is, UVLBattle::IsObeyingMove)
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("chain %d: %d unit(s) on to %s %s (%d left)"), C.Id, Live.Num(), It.bAttack ? TEXT("attack") : (It.bAttackMove ? TEXT("attack-move to") : TEXT("walk to")),
		It.bAttack ? *GetNameSafe(It.Target.Get()) : *It.Ground.ToCompactString(), C.Items.Num());
}

void UVLCommand::TickChains(float Dt)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	for (int32 i = Chains.Num() - 1; i >= 0; --i)
	{
		FChain& C = Chains[i];
		C.Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead() || PlayedByHand(M.Get()); });
		if (C.Members.Num() == 0 || C.Items.Num() == 0)
		{
			Chains.RemoveAt(i);
			continue;
		}
		C.Settle -= Dt;
		if (C.Settle > 0.f)
		{
			continue;
		}
		TArray<AVLKing*> Live;
		for (const TWeakObjectPtr<AVLKing>& M : C.Members)
		{
			Live.Add(M.Get());
		}
		if (!C.bStarted)
		{
			// waiting for what they were doing (a walk, a fight they were ordered into) to be done
			bool bBusy = false;
			for (const AVLKing* U : Live)
			{
				bBusy |= U->IsOnOrder() || (IsFightingNow(U) && !U->bAutoAttack) || HasSavedWalk(U) || HasSavedAttack(U) || OnAttackMove(U);
			}
			if (!bBusy)
			{
				IssueChainItem(C);
			}
			continue;
		}
		const FChainItem& It = C.Items[0];
		bool bDone = false;
		if (It.bAttack)
		{
			// its target has fallen or been razed; or none of them is on it any more (out of reach, given up)
			AActor* T = It.Target.Get();
			bDone = !T || (Battle && !Battle->IsAlive(T));
			if (!bDone)
			{
				bool bOn = false;
				for (const AVLKing* U : Live)
				{
					// (fighting back against another foe on the way counts as on it: it goes back to it after)
					bOn |= FightTarget(U) == T || (U->HasOrder() && !U->bAutoAttack && CanAttack(U)) || SavedAttackOf(U) == T || ApproachTargetOf(U) == T;
				}
				bDone = !bOn;
			}
		}
		else if (It.bAttackMove)
		{
			// its way walked to the end (fights on the way included: the route waits for them)
			const int32 RouteId = C.RouteId;
			bDone = RouteId == 0 || !Routes.ContainsByPredicate([RouteId](const FRoute& R) { return R.Id == RouteId; });
		}
		else
		{
			bool bWalking = false;
			for (const AVLKing* U : Live)
			{
				bWalking |= U->IsOnOrder() || HasSavedWalk(U);     // (fighting back on the way: it walks on after)
			}
			bDone = !bWalking;
		}
		if (!bDone)
		{
			continue;
		}
		const bool bWasAttack = It.bAttack;
		C.Items.RemoveAt(0);
		// the next item that still stands (an attack on one fallen meanwhile is passed over)
		while (C.Items.Num() > 0 && C.Items[0].bAttack && (!C.Items[0].Target.IsValid() || (Battle && !Battle->IsAlive(C.Items[0].Target.Get()))))
		{
			C.Items.RemoveAt(0);
		}
		if (C.Items.Num() > 0)
		{
			IssueChainItem(C);
			continue;
		}
		// the chain has run out: after an attack, those under the hero's command fall in behind him again
		AVLKing* Rejoin = C.Rejoin.Get();
		const int32 Id = C.Id;
		Chains.RemoveAt(i);
		UE_LOG(LogSovereignRealms, Log, TEXT("chain %d: done%s"), Id, Rejoin && bWasAttack ? *FString::Printf(TEXT(", back behind %s"), *Rejoin->GetDisplayName()) : TEXT(""));
		if (Rejoin && Rejoin->IsAlive() && bWasAttack)
		{
			TGuardValue<bool> Quiet(bQuietMove, true);
			OrderFollow(Live, Rejoin, false);
		}
	}
}

// ------------------------------------------------------------------------------------------------ the approach in formation

AActor* UVLCommand::ApproachTargetOf(const AVLKing* Unit) const
{
	for (const FApproach& A : Approaches)
	{
		if (A.Members.Contains(const_cast<AVLKing*>(Unit)))
		{
			return A.Target.Get();
		}
	}
	return nullptr;
}

int32 UVLCommand::StartApproach(TArray<AVLKing*>& Units, AActor* Target, bool bRun)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || !Target || Target->ActorHasTag(TEXT("Dummy")) || Cast<AVLTroopShip>(Target))
	{
		return 0;                   // (a training dummy, a ship's hull at the shore: as they always were)
	}
	// (one in a fight of its own, or on another target, right now is not left to it: the order takes precedence (the
	// owner, 2026-12-01). It goes for the target straight away, by its own way, as one sent from close by: its
	// combat's own order, which lets a swing or a draw under way finish first. Taken into the march, it would keep
	// that fight until the march fell on the target.)
	TArray<AVLKing*> Group = Units.FilterByPredicate([Target](const AVLKing* U)
	{
		return CanAttack(U) && !U->IsGarrisoned() && !U->PendingGarrison.IsValid() && !U->bTowerGuard && !PlayedByHand(U)
			&& !(IsFightingNow(U) && FightTarget(U) != Target);
	});
	if (Group.Num() < 2 || !Battle->IsHuman(Group[0]->Team))
	{
		return 0;                   // (one troop, or the enemy commander's: at once, as before)
	}
	// (the platoon's shape; a platoon with a Builder or one fighting elsewhere among it still marches in its own)
	int32 P = PlatoonOf(Group);
	if (P == INDEX_NONE)
	{
		P = PlatoonOf(Units);
	}
	const EVLFormation Shape = P != INDEX_NONE ? Platoons[P].Formation : LooseFormation;
	if (!MarchTogether(Group, Shape))
	{
		return 0;                   // (Loose with March together off: each his own way, as before)
	}
	// who marches: each member further from it than its own range (ApproachEngageOf) and ApproachMinExtra; one already
	// about in range goes at once (an archer shoots from where she stands)
	TArray<AVLKing*> March;
	float Engage = TNumericLimits<float>::Max();
	float Front = TNumericLimits<float>::Max();
	for (AVLKing* U : Group)
	{
		const float Dist = Battle->DistanceTo(Target, U->GetFeet());
		const float Own = ApproachEngageOf(U);
		if (Dist > Own + ApproachMinExtra)
		{
			March.Add(U);
			Engage = FMath::Min(Engage, Own);
			Front = FMath::Min(Front, Dist);
		}
	}
	if (March.Num() < 2)
	{
		return 0;                   // (close already, or one left to march: they fall on it at once)
	}
	FApproach& A = Approaches.AddDefaulted_GetRef();
	for (AVLKing* U : March)
	{
		A.Members.Add(U);
	}
	A.Target = Target;
	A.Shape = Shape;
	A.Engage = Engage;
	A.bRun = bRun;
	A.Clock = 0.5f;
	AimApproach(A);
	Units.RemoveAll([&March](const AVLKing* U) { return March.Contains(U); });
	UE_LOG(LogSovereignRealms, Log, TEXT("attack: %d unit(s) march on %s in %s (%.0f cm off), each to break off within its own range (the shortest %.0f cm)%s"), March.Num(), *GetNameSafe(Target),
		FormationName(Shape), Front, Engage, Group.Num() > March.Num() ? *FString::Printf(TEXT("; %d in range already go at once"), Group.Num() - March.Num()) : TEXT(""));
	return March.Num();
}

float UVLCommand::ApproachEngageOf(const AVLKing* Unit)
{
	if (!Unit)
	{
		return ApproachEngage;
	}
	if (Unit->KindId() == EVLUnitKind::Catapult)
	{
		return VLRules::CatapultRange * 0.8f;
	}
	if (Unit->IsRanged())
	{
		// (most of her bow's reach, the Spy's shorter one too: she is in range there and shoots from where she stands)
		const UVLArcherCombat* Bow = UVLArcherCombat::For(const_cast<AVLKing*>(Unit), false);
		return (Bow ? Bow->Range : GetDefault<UVLArcherCombat>()->Range) * 0.85f;
	}
	return ApproachEngage;
}

void UVLCommand::AimApproach(FApproach& A)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	AActor* T = A.Target.Get();
	if (!Battle || !T)
	{
		return;
	}
	// those not fighting back right now (they march on after their fight: RETALIATION on a walk)
	TArray<AVLKing*> Walk;
	FVector Mid = FVector::ZeroVector;
	for (const TWeakObjectPtr<AVLKing>& M : A.Members)
	{
		if (M.IsValid() && M->IsAlive() && !IsFightingNow(M.Get()) && !HasSavedWalk(M.Get()))
		{
			Walk.Add(M.Get());
			Mid += M->GetFeet();
		}
	}
	A.AimedAt = T->GetActorLocation();
	A.LastAim = A.Age;
	if (Walk.Num() == 0)
	{
		return;
	}
	Mid /= float(Walk.Num());
	// to a point short of it on their side, well within the shortest range among them: every rank comes within its
	// own range on the way (and breaks off there, TickApproaches)
	FVector Near = T->GetActorLocation();
	Battle->DistanceTo(T, Mid, &Near);
	FVector Away = (Mid - Near).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = (Mid - T->GetActorLocation()).GetSafeNormal2D();
	}
	const FVector Stage = Near + Away * FMath::Max(A.Engage * 0.7f, 300.f);
	TGuardValue<bool> Inner(bInnerOrder, true);       // (the attack order's own march: its chain and stack stay)
	TGuardValue<bool> Quiet(bQuietMove, true);
	TGuardValue<bool> NoHold(bNoFormationHold, true); // (and its formation: OrderAttack's, re-formed where they win)
	OrderMove(Walk, FVector(Stage.X, Stage.Y, Near.Z), A.bRun, A.Shape);
}

void UVLCommand::TickApproaches(float Dt)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	for (int32 i = Approaches.Num() - 1; i >= 0; --i)
	{
		FApproach& A = Approaches[i];
		A.Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead() || PlayedByHand(M.Get()); });
		AActor* T = A.Target.Get();
		if (A.Members.Num() == 0 || !T || !Battle || !Battle->IsAlive(T))
		{
			// (the target fell meanwhile: they stop marching there, and their chain, if any, gives its next item; with
			// nothing queued they follow their stance, rather than walk on to the dead target's staging point)
			for (const TWeakObjectPtr<AVLKing>& M : A.Members)
			{
				if (AVLKing* U = M.Get(); U && U->IsAlive() && U->HasOrder() && !IsFightingNow(U) && !HasSavedWalk(U))
				{
					U->ClearQueue();
					U->StopOrder();
				}
			}
			Approaches.RemoveAt(i);
			continue;
		}
		A.Clock -= Dt;
		A.Age += Dt;
		if (A.Clock > 0.f)
		{
			continue;
		}
		A.Clock = 0.25f;
		// HOLD FORMATION UNTIL IN RANGE (the owner, 2026-12-01): each member breaks off alone once it is within its own
		// range of the target (the order takes precedence over a fight it may have taken up of its own meanwhile; a swing
		// under way finishes first); once nobody walks the march any more (there, or held up for good), or it has gone on
		// too long, the rest all fall on it
		bool bMarching = false;
		for (const TWeakObjectPtr<AVLKing>& M : A.Members)
		{
			bMarching |= M->IsOnOrder() || HasSavedWalk(M.Get()) || IsFightingNow(M.Get());
		}
		const bool bAll = !bMarching || A.Age >= ApproachMaxSeconds;
		TArray<AVLKing*> Go;
		float Front = TNumericLimits<float>::Max();
		for (const TWeakObjectPtr<AVLKing>& M : A.Members)
		{
			AVLKing* U = M.Get();
			const float Dist = Battle->DistanceTo(T, U->GetFeet());
			Front = FMath::Min(Front, Dist);
			if (bAll || Dist <= ApproachEngageOf(U))
			{
				Go.Add(U);
			}
		}
		if (Go.Num() == 0)
		{
			// a foe's unit that walks on: the march aims again
			if (Cast<AVLKing>(T) && FVector::Dist2D(T->GetActorLocation(), A.AimedAt) > 700.f && A.Age - A.LastAim > 1.5f)
			{
				AimApproach(A);
			}
			continue;
		}
		for (AVLKing* U : Go)
		{
			DropSavedWalk(U);
		}
		A.Members.RemoveAll([&Go](const TWeakObjectPtr<AVLKing>& M) { return Go.Contains(M.Get()); });
		const bool bRun = A.bRun;
		const int32 Left = A.Members.Num();
		if (Left == 0)
		{
			Approaches.RemoveAt(i);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("attack: %d unit(s) in range of %s (the nearest %.0f cm off)%s: they break formation and fall on it, %d march on"), Go.Num(), *GetNameSafe(T), Front,
			bAll ? (bMarching ? TEXT(" (the march has gone on too long)") : TEXT(" (the march is over)")) : TEXT(""), Left);
		{
			TGuardValue<bool> Inner(bInnerOrder, true);   // (the same attack order: its chain and stack stay)
			TGuardValue<bool> ChainOrder(bChainOrder, false);
			OrderAttack(Go, T, bRun, false);
		}
	}
}

// ------------------------------------------------------------------------------------------------ following
// (2026-12-08, the owner: "With Follow Me, right now every movement causes the troops to recalculate, which makes them
// just scramble in place.") It was: every 2.6 m the leader moved, the whole group was given a new group move (routes
// for all on one frame, and their places in the formation dealt out afresh from where each stood), the formation
// facing the way he went or, standing, the way he LOOKED (the mouse). So a step or a look round turned the formation
// about, gave everyone another place and set them all off across each other. Now (TickFollowGroup):
//   - the formation is anchored where the leader last stood and faces the way he travels, from one anchor to the next;
//     it moves only once he is FollowDeadband from the anchor (further for a turn aside or back: a few steps back
//     among his troops turn nobody about), at most twice a second, and swings round a bend 40 degrees at a time.
//     Steps and looks round inside that move nobody;
//   - each keeps its place (FFollower::Local) from one update to the next; they are dealt out again only when
//     someone joins, when a quarter have gone, or when he turns right about (the nearest then take the front);
//   - a follower is given a new walk at most about once a second, each on its own beat, and only when its place has
//     moved; one standing within FollowStand of its place stands;
//   - a new walk replaces the old one on the move (AVLKing::FollowPath does not stop it), straight there when the
//     ground allows (no route search). While he is on the move its goal is FollowLook seconds of his travel ahead of
//     its place, so it never arrives and stops between two updates; its pace (AVLKing::PaceCap) is his, a little
//     more when it is behind its place and less when ahead, a run when far behind; when he stops it walks the last
//     of the way to its place and slows into it.
// vl.Follow.Calm 0: as before, for comparing. vl.Follow.Log 1: a line a second with what it costs.
namespace
{
	TAutoConsoleVariable<int32> CVarFollowCalm(TEXT("vl.Follow.Calm"), 1,
		TEXT("1: followers keep their places in a formation anchored behind the leader's way of travel, moved only when he has gone a few metres, each given a new walk about once a second at most. 0: as before 2026-12-08 (the whole group re-ordered every 2.6 m he moves)"));
	TAutoConsoleVariable<int32> CVarFollowLog(TEXT("vl.Follow.Log"), 0,
		TEXT("1: every second, log how many follow, the new walks and route searches they were given a second, their mean speed, and how many started off or turned sharply a second"));

	constexpr float FollowDeadband = 300.f;     // the leader's steps within this of the formation's anchor move nobody
	constexpr float FollowBack = Spacing * 2.2f;    // the formation's front rank behind him
	constexpr float FollowStand = 110.f;        // one this near its place stands
	constexpr float FollowLook = 1.7f;          // seconds of his travel the goals are ahead of the places while he moves
	constexpr double FollowAnchorEvery = 0.5;   // seconds between two moves of the anchor, at least

	struct FFollowStats
	{
		double From = -1.0;
		int32 Plans = 0, Searches = 0, Turns = 0, Starts = 0, Samples = 0, Ticks = 0, Count = 0;
		double Speed = 0.0, LeaderSpeed = 0.0;
	} GFollowStats;
}

void UVLCommand::TickFollowers()
{
	// each leader's followers as one group, in their formation behind it (TickFollowGroup; above: how, and why); a
	// fight on the way is let go of FollowLeash from the leader
	const double Clock = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (int32 i = Followers.Num() - 1; i >= 0; --i)
	{
		AVLKing* U = Followers[i].Unit.Get();
		AVLKing* L = Followers[i].Leader.Get();
		if (!U || U->IsDead() || PlayedByHand(U) || !L || L->IsDead() || U->IsGarrisoned())
		{
			if (U && U->IsAlive())
			{
				U->Post = U->GetFeet();         // the leader fell: they stand where they are
				U->bAttackMove = false;
				if ((!L || L->IsDead()) && !U->IsGarrisoned() && !PlayedByHand(U))
				{
					U->StopOrder();             // (2026-12-08: there, not at the end of the walk they were on)
					U->PaceCap = 0.f;
					UE_LOG(LogSovereignRealms, Log, TEXT("follow: %s's leader has fallen, it stands where it is"), *U->GetDisplayName());
				}
			}
			Followers.RemoveAt(i);
		}
	}
	TMap<AVLKing*, TArray<int32>> Groups, Everyone;
	for (int32 i = 0; i < Followers.Num(); ++i)
	{
		FFollower& F = Followers[i];
		AVLKing* U = F.Unit.Get();
		AVLKing* L = F.Leader.Get();
		Everyone.FindOrAdd(L).Add(i);
		if (FightTarget(U))
		{
			F.SentFor = FVector2D(1e9f, 1e9f);  // (after the fight: sent again)
			F.bSent = false;
			if (U->MarchId == 0)
			{
				U->PaceCap = 0.f;               // (the fight at its own speed, not the follow's pace)
			}
			// (2026-12-08, follow me first) he is FollowLeash from it: it lets go mid-fight and comes back at a run (sent
			// at once, below); an archer as soon as he walks on (she shoots on the move from her place)
			const float Away = FVector::Dist2D(U->GetFeet(), L->GetFeet());
			if (Away <= FollowLeash && !(U->IsRanged() && L->GetVelocity().SizeSquared2D() > FMath::Square(150.f)))
			{
				continue;
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("follow: %s lets go of %s, %s is %.0f m off: back to him"), *U->GetDisplayName(), *GetNameSafe(FightTarget(U)), *L->GetDisplayName(), Away / 100.f);
			StopAttack(U);
			U->bAutoAttack = false;
		}
		if (IsFightingNow(U))
		{
			continue;
		}
		Groups.FindOrAdd(L).Add(i);
	}
	if (CVarFollowLog.GetValueOnGameThread() != 0)
	{
		// what following costs and how restless they are: a line a second
		FFollowStats& S = GFollowStats;
		if (S.From < 0.0)
		{
			S = FFollowStats();
			S.From = Clock;
		}
		++S.Ticks;
		S.Count = Followers.Num();
		for (FFollower& F : Followers)
		{
			const FVector2D V(F.Unit->GetVelocity());
			const float Speed = V.Size();
			const FVector2D Dir = Speed > 60.f ? V / Speed : FVector2D::ZeroVector;
			S.Speed += Speed;
			++S.Samples;
			S.Starts += (F.LastDir.IsZero() && !Dir.IsZero()) ? 1 : 0;
			S.Turns += (!F.LastDir.IsZero() && !Dir.IsZero() && FVector2D::DotProduct(F.LastDir, Dir) < 0.5f) ? 1 : 0;
			F.LastDir = Dir;
		}
		for (const TPair<AVLKing*, TArray<int32>>& G : Everyone)
		{
			S.LeaderSpeed += G.Key->GetVelocity().Size2D() / float(Everyone.Num());
		}
		if (const double T = Clock - S.From; T >= 1.0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("follow stats: %d follow (calm %d), leader %.0f cm/s, new walks %.1f/s, route searches %.1f/s, troop speed %.0f cm/s, starts %.1f/s, sharp turns %.1f/s"),
				S.Count, CVarFollowCalm.GetValueOnGameThread() != 0 ? 1 : 0, S.LeaderSpeed / FMath::Max(S.Ticks, 1), S.Plans / T, S.Searches / T, S.Speed / FMath::Max(S.Samples, 1), S.Starts / T, S.Turns / T);
			S = FFollowStats();
			S.From = Clock;
		}
	}
	else
	{
		GFollowStats.From = -1.0;
	}
	FollowGroups.RemoveAll([&Everyone](const FFollowGroup& G) { return !Everyone.Contains(G.Leader.Get()); });
	if (CVarFollowCalm.GetValueOnGameThread() != 0)
	{
		static const TArray<int32> None;
		for (const TPair<AVLKing*, TArray<int32>>& G : Everyone)
		{
			const TArray<int32>* Free = Groups.Find(G.Key);
			TickFollowGroup(G.Key, G.Value, Free ? *Free : None, Clock);
		}
		return;
	}
	FollowGroups.Reset();
	for (FFollower& F : Followers)
	{
		F.bSlot = false;            // (vl.Follow.Calm 0: as it was, below; back to 1, their places are dealt out anew)
		F.bSent = false;
	}
	for (TPair<AVLKing*, TArray<int32>>& G : Groups)
	{
		AVLKing* L = G.Key;
		const FVector Feet = L->GetFeet();
		bool bSend = false;
		float Far = 0.f;
		for (int32 i : G.Value)
		{
			const AVLKing* U = Followers[i].Unit.Get();
			const float D = FVector::Dist2D(U->GetFeet(), Feet);
			Far = FMath::Max(Far, D);
			bSend |= FVector2D::Distance(Followers[i].SentFor, FVector2D(Feet)) > 260.f || (!U->HasOrder() && D > 650.f + 60.f * G.Value.Num() && Clock - Followers[i].SentAt > 2.0);
		}
		if (!bSend)
		{
			continue;
		}
		TArray<AVLKing*> Units;
		for (int32 i : G.Value)
		{
			Units.Add(Followers[i].Unit.Get());
			Followers[i].SentFor = FVector2D(Feet);
			Followers[i].SentAt = Clock;
		}
		GFollowStats.Plans += Units.Num();
		GFollowStats.Searches += Units.Num();       // (a group move: a route for each of them, UVLGrid::FindGroupPaths)
		// behind it, the way it faces (walking: the way it goes)
		FVector2D Ahead(L->GetVelocity());
		Ahead = Ahead.SizeSquared() > FMath::Square(60.f) ? Ahead.GetSafeNormal() : FVector2D(L->GetActorForwardVector()).GetSafeNormal();
		const FVector2D Behind = FVector2D(Feet) - Ahead * (Spacing * 1.7f);
		const int32 P = PlatoonIndexOf(L);
		const EVLFormation Shape = P != INDEX_NONE ? Platoons[P].Formation : LooseFormation;
		const bool bRun = Far > 900.f || L->GetVelocity().Size2D() > L->WalkSpeed + 40.f;
		{
			TGuardValue<bool> Inner(bInnerOrder, true);
			TGuardValue<bool> Quiet(bQuietMove, true);
			OrderMove(Units, FVector(Behind.X, Behind.Y, Feet.Z), bRun, Shape);
		}
		for (AVLKing* U : Units)
		{
			U->bAttackMove = true;          // they fight what they meet on the way
			U->Post = FVector(Behind.X, Behind.Y, Feet.Z);
		}
	}
}

void UVLCommand::TickFollowGroup(AVLKing* L, const TArray<int32>& All, const TArray<int32>& Free, double Clock)
{
	FFollowGroup* Found = FollowGroups.FindByPredicate([L](const FFollowGroup& X) { return X.Leader.Get() == L; });
	FFollowGroup& G = Found ? *Found : FollowGroups.AddDefaulted_GetRef();
	G.Leader = L;
	const FVector Feet = L->GetFeet();
	const FVector2D Feet2(Feet);
	const float Speed = L->GetVelocity().Size2D();
	const UCharacterMovementComponent* Move = L->GetCharacterMovement();
	bool bStopped = false;

	// ---- the anchor and the heading: where he last stood, and the way he has travelled since the anchor before
	if (!G.bInit)
	{
		// (as they fall in: behind the way he goes; standing, on the far side of him from them, so nobody walks round
		// him; the way he looks only when they stand all about him)
		FVector2D H(L->GetVelocity());
		if (H.SizeSquared() < FMath::Square(80.f))
		{
			FVector2D Mid = FVector2D::ZeroVector;
			for (int32 i : All)
			{
				Mid += FVector2D(Followers[i].Unit->GetFeet()) / float(All.Num());
			}
			H = Feet2 - Mid;
			if (H.SizeSquared() < FMath::Square(150.f))
			{
				H = FVector2D(L->GetActorForwardVector());
			}
		}
		G.Heading = H.GetSafeNormal();
		if (G.Heading.IsNearlyZero())
		{
			G.Heading = FVector2D(1.f, 0.f);
		}
		G.Anchor = Feet;
		G.AnchoredAt = Clock;
		G.bInit = true;
		G.bDirty = true;
	}
	else if (!Move || Move->IsMovingOnGround())     // (in a jump: where he lands)
	{
		const FVector2D Step = Feet2 - FVector2D(G.Anchor);
		const FVector2D Way = Step.GetSafeNormal();
		const float Cos = FVector2D::DotProduct(Way, G.Heading);
		// (on the way he was going: FollowDeadband. A turn aside or back is believed only once he has really gone that
		// way: a few steps back among his own troops turn nobody about)
		const float Need = Cos > 0.5f ? FollowDeadband : (Cos > -0.5f ? FollowDeadband * 1.5f : FollowDeadband * 2.4f);
		if (Step.SizeSquared() > FMath::Square(Need) && Clock - G.AnchoredAt >= FollowAnchorEvery)
		{
			if (Cos <= 0.5f)
			{
				G.Heading = Way;
			}
			else if (Cos < 0.978f)      // (12 degrees and more: a wobble turns nobody)
			{
				// (a bend: the formation swings round over a few updates, 40 degrees at a time, not at once)
				const float Turn = FMath::Min(FMath::Acos(FMath::Clamp(Cos, -1.f, 1.f)), FMath::DegreesToRadians(40.f)) * (FVector2D::CrossProduct(G.Heading, Way) < 0.f ? -1.f : 1.f);
				G.Heading = G.Heading.GetRotated(FMath::RadiansToDegrees(Turn)).GetSafeNormal();
			}
			G.Anchor = Feet;
			G.AnchoredAt = Clock;
			G.bMoving = Speed > 80.f;
			G.Look = G.bMoving ? FMath::Min(Speed * FollowLook, 1300.f) : 0.f;
			G.bDirty = true;
		}
		else if (G.bMoving && (Speed < 40.f || Clock - G.AnchoredAt > 1.2))
		{
			// he has stopped (or goes about within a few steps): the formation comes to rest behind where he stands
			G.bMoving = false;
			G.Look = 0.f;
			G.Anchor = Feet;
			G.AnchoredAt = Clock;
			G.bDirty = true;
			bStopped = true;
		}
	}
	const FVector2D H = G.Heading, Right(-H.Y, H.X);

	// ---- their places: kept; dealt out again when someone has joined, a quarter have gone, or he has turned right about
	if (All.ContainsByPredicate([this](int32 i) { return !Followers[i].bSlot; }) || (G.Slots - All.Num()) * 4 > G.Slots || FVector2D::DotProduct(H, G.SlotHeading) < -0.17f)
	{
		TArray<AVLKing*> Units;
		for (int32 i : All)
		{
			Units.Add(Followers[i].Unit.Get());
		}
		const int32 P = PlatoonIndexOf(L);
		const FVector2D Origin = Feet2 - H * FollowBack;
		TArray<FVector2D> Slots;
		VLFormation::ComputeSlots(Units, Origin, Slots, P != INDEX_NONE ? Platoons[P].Formation : LooseFormation, nullptr, H);
		float Front = -1e9f;
		for (int32 k = 0; k < All.Num(); ++k)
		{
			FFollower& F = Followers[All[k]];
			const FVector2D Off = (Slots.IsValidIndex(k) ? Slots[k] : Origin) - Origin;
			F.Local = FVector2D(FVector2D::DotProduct(Off, H), FVector2D::DotProduct(Off, Right));
			F.bSlot = true;
			Front = FMath::Max(Front, float(F.Local.X));
		}
		for (int32 i : All)
		{
			Followers[i].Local.X -= Front;      // (whatever the shape: its front rank FollowBack behind him)
		}
		G.Slots = All.Num();
		G.SlotHeading = H;
		G.bDirty = true;
	}

	// ---- where the places are on the ground: worked out when the anchor has moved, not every tick
	UVLGrid* Grid = UVLGrid::Get(this);
	if (Grid && !Grid->EnsureBuilt())
	{
		Grid = nullptr;
	}
	if (G.bDirty)
	{
		G.bDirty = false;
		const FVector2D Front = FVector2D(G.Anchor) + H * (G.Look - FollowBack);
		TArray<FVector2D> Slots;
		for (int32 i : All)
		{
			Slots.Add(Front + H * Followers[i].Local.X + Right * Followers[i].Local.Y);
		}
		FVector Dest(Front.X, Front.Y, G.Anchor.Z);
		TArray<FVector> Fit;
		if (Grid)
		{
			// (as a move's goal, OrderMove: ground the followers can walk to, beside where he stands if he stands
			// where they cannot go: a rock, a roof, the water; and no place over an edge or inside a wall)
			const FVector From = Followers[Free.Num() > 0 ? Free[0] : All[0]].Unit->GetFeet();
			int32 Lead = Grid->NodeAt(From);
			if (Lead == INDEX_NONE)
			{
				Lead = Grid->NearestNode(From, 6);
			}
			int32 DestNode = Grid->NearestNode(Dest, 60, Grid->RegionOf(Lead));
			if (DestNode == INDEX_NONE)
			{
				DestNode = Grid->NearestNode(Dest, 60);
			}
			if (DestNode != INDEX_NONE)
			{
				const FVector At = Grid->NodePos(DestNode);
				const bool bOwn = FMath::Abs(Dest.X - At.X) <= Grid->GetCellSize() * 0.5f && FMath::Abs(Dest.Y - At.Y) <= Grid->GetCellSize() * 0.5f;
				if (!bOwn)
				{
					// (the formation with it: beside the rock, not spread under it)
					for (FVector2D& S : Slots)
					{
						S += FVector2D(At) - FVector2D(Dest);
					}
				}
				Dest = bOwn ? FVector(Dest.X, Dest.Y, At.Z) : At;
				Grid->FitSlots(Dest, Slots, Fit, !G.bMoving);       // (at rest: off the fields too)
			}
		}
		for (int32 k = 0; k < All.Num(); ++k)
		{
			Followers[All[k]].Goal = Fit.IsValidIndex(k) ? Fit[k] : FVector(Slots[k].X, Slots[k].Y, Dest.Z);
		}
	}

	// ---- each free follower (not in a fight): a new walk when its place has moved and its own beat allows, and its pace
	const FVector Drift = G.bMoving ? FVector(Feet2 - FVector2D(G.Anchor), 0.f) : FVector::ZeroVector;      // (how far he is past the anchor)
	int32 Budget = FMath::Max(6, Free.Num() / 2 + 1);
	for (int32 k = 0; k < Free.Num(); ++k)
	{
		FFollower& F = Followers[Free[k]];
		AVLKing* U = F.Unit.Get();
		const FVector UFeet = U->GetFeet();
		const FVector Target = F.Goal + Drift;
		const float Dist = FVector::Dist2D(UFeet, Target);
		if (bStopped)
		{
			F.NextPlan = FMath::Min(F.NextPlan, Clock + ((k & 1) ? 0.2 : 0.0));     // (to their places now, on two beats: none walks on past his)
		}
		bool bWant;
		if (bStopped && Dist < (FVector2D::DotProduct(FVector2D(UFeet - Target), H) > 0.f ? 180.f : FollowStand))
		{
			// (he has stopped and it is as good as in its place, or a step past it: it stops where it is, rather than
			// turn about for a step)
			if (U->HasOrder())
			{
				U->StopOrder();
				U->Post = UFeet;
			}
			F.Sent = Target;
			F.bSent = true;
			bWant = false;
		}
		else if (bStopped)
		{
			bWant = true;       // (to its place, not on to where he was going)
		}
		else if (!F.bSent)
		{
			bWant = G.bMoving || Dist > FollowStand;        // (first, and after a fight: back to its place)
		}
		else if (FVector::DistSquared2D(Target, F.Sent) > FMath::Square(140.f))
		{
			bWant = G.bMoving || U->HasOrder() || Dist > FollowStand;       // (its place has moved; near enough already: it stands)
		}
		else
		{
			bWant = !U->HasOrder() && Dist > 230.f && Clock - F.SentAt > 1.5;       // (strayed, pushed off, or it gave up on the way)
		}
		if (bWant && Clock >= F.NextPlan && Budget > 0)
		{
			--Budget;
			F.Sent = Target;
			F.bSent = true;
			F.SentAt = Clock;
			F.NextPlan = Clock + FMath::FRandRange(0.9f, 1.3f);
			TArray<AVLKing*> One = { U };
			if (AVLTroopShip::Of(U))
			{
				AVLTroopShip::HoldAboard(One);              // (aboard a ship at sea: it stays aboard)
			}
			TArray<FVector> Path;
			FVector At = Target;
			if (One.Num() == 0)
			{
				// (held aboard: no walk)
			}
			else if (!Grid)
			{
				Path = { Target };
			}
			else if (Grid->CanWalkStraight(UFeet, Target, true, &At))
			{
				Path = { At };                              // (open ground between: no route search)
			}
			else
			{
				++GFollowStats.Searches;
				if (!Grid->FindPath(UFeet, Target, Path) || Path.Num() == 0)
				{
					Path.Reset();                           // (no way at all: it stands rather than walk at a wall or into the water)
				}
				if (Path.Num() == 0 || FVector::DistSquared2D(Path.Last(), Target) > FMath::Square(Grid->GetCellSize() * 1.5f))
				{
					F.NextPlan = Clock + 3.0;               // (he is where it cannot go: as near as its ground comes, and no search every second)
				}
			}
			if (Path.Num() > 0)
			{
				++GFollowStats.Plans;
				const bool bRun = G.bMoving ? (Speed > L->WalkSpeed + 40.f || Dist > 900.f + G.Look) : Dist > 600.f;
				U->FollowPath(Path, bRun);                  // (on the move already: it walks on, to the new goal)
				U->bAttackMove = true;                      // they fight what they meet on the way
				U->Post = F.Goal;
			}
		}
		// its pace: with him while he moves (catching up when behind its place, easing off when ahead), a run from far
		// behind; into its place at a walk, slowing over the last steps
		if (U->HasOrder() && F.bSent)
		{
			const float Fastest = FMath::Max(U->RunSpeed, U->WalkSpeed);
			if (G.bMoving)
			{
				const FVector2D Place = FVector2D(Target) - H * G.Look;
				const float Lag = FVector2D::DotProduct(Place - FVector2D(UFeet), H);
				U->PaceCap = FVector2D::DistSquared(Place, FVector2D(UFeet)) > FMath::Square(600.f) ? Fastest
					: FMath::Clamp(Speed * (1.f + Lag / 400.f), FMath::Max(Speed * 0.6f, 150.f), Fastest);
			}
			else
			{
				U->PaceCap = Dist > 600.f ? Fastest : FMath::Clamp(Dist * 2.2f, 140.f, U->WalkSpeed);
			}
		}
	}
}

AVLKing* UVLCommand::KingIn(int32 Index) const
{
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return nullptr;
	}
	for (const TWeakObjectPtr<AVLKing>& M : Platoons[Index].Members)
	{
		if (AVLKing* U = M.Get(); U && U->IsAlive() && U->KindId() == EVLUnitKind::King && U->Team == UVLBattle::Mine())
		{
			return U;
		}
	}
	return nullptr;
}

AVLKing* UVLCommand::HeroIn(int32 Index) const
{
	// King David leads the platoon he is in, Jonathan one without the King; both in it: the King, but for while the
	// player plays Jonathan (the owner, 2026-12-07: the hero played commands the platoon; back to David, David leads)
	if (Index < 0 || Index >= MaxPlatoons)
	{
		return nullptr;
	}
	AVLKing* Prince = nullptr;
	for (const TWeakObjectPtr<AVLKing>& M : Platoons[Index].Members)
	{
		if (AVLKing* U = M.Get(); U && U->IsAlive() && U->IsJonathan() && U->Team == UVLBattle::Mine())
		{
			Prince = U;
			break;
		}
	}
	AVLKing* King = KingIn(Index);
	if (King && Prince && Cast<APlayerController>(Prince->GetController()))
	{
		return Prince;
	}
	return King ? King : Prince;
}

void UVLCommand::TickJonathanRejoin()
{
	// Jonathan back from the castle after a fall (a new figure): into the platoon he fell from, leading it, as King
	// David rises into his (OnKingRevived); one he has joined meanwhile is his choice
	if (JonathanPlatoon == INDEX_NONE)
	{
		return;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	AVLKing* Prince = Battle ? Battle->GetJonathan(UVLBattle::Mine()) : nullptr;
	if (!Prince || Prince->IsDead())
	{
		return;
	}
	const int32 P = JonathanPlatoon;
	JonathanPlatoon = INDEX_NONE;
	if (PlatoonIndexOf(Prince) != INDEX_NONE || P < 0 || P >= MaxPlatoons || Platoons[P].Members.Num() == 0)
	{
		return;                         // (in one already, or that platoon is no more)
	}
	AddToPlatoon(P, { Prince });        // (he takes its lead unless King David is in it: AddToPlatoon, HeroIn)
	UE_LOG(LogSovereignRealms, Log, TEXT("Jonathan is back and joins platoon %d again"), P + 1);
}

bool UVLCommand::IsFreeToFollow(const AVLKing* M) const
{
	if (!M || M->IsDead() || PlayedByHand(M) || M->IsOnOrder() || M->IsGarrisoned() || M->PendingGarrison.IsValid() || M->bTowerGuard
		|| M->bHoldOrder || GuardWardOf(M) || IsRoaming(M) || FollowedBy(M) || HasChain(M) || UVLBuilderWork::IsAtWork(M) || IsFightingNow(M) || HasSavedWalk(M) || HasSavedAttack(M))
	{
		return false;
	}
	TArray<FVector> RoutePoints;
	bool bLoop = false;
	int32 Next = 0;
	return !GetRoute(M, RoutePoints, bLoop, Next);
}

void UVLCommand::TickPlatoonLeads()
{
	TickJonathanRejoin();
	for (auto It = OrderedApart.CreateIterator(); It; ++It)
	{
		if (!It->IsValid() || (*It)->IsDead())
		{
			It.RemoveCurrent();
		}
	}
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		// King David leads the platoon he is in (after a load, a re-forming, his rising again: whatever left it else);
		// Jonathan the one he is in without the King (2026-12-07)
		if (AVLKing* Hero = HeroIn(i); Hero && Platoons[i].Leader.Get() != Hero)
		{
			Platoons[i].Leader = Hero;
			UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d: %s leads it again"), i + 1, *Hero->GetDisplayName());
		}
		// the leader the player plays: the rest of his platoon keeps with him; those that come free fall back in
		// (2026-12-07, the owner: only a hero, and only while his follow me is on; one ordered away since is left to
		// its order, and the King follows no one)
		AVLKing* L = GetPlatoonLeader(i);
		if (!L || !PlayedByHand(L) || !L->IsHero() || L->bFollowMeHeld)
		{
			continue;
		}
		TArray<AVLKing*> Members, Free;
		GetPlatoon(i, Members);
		for (AVLKing* M : Members)
		{
			if (M != L && IsFreeToFollow(M) && !OrderedApart.Contains(M) && M->KindId() != EVLUnitKind::King)
			{
				Free.Add(M);
			}
		}
		if (Free.Num() > 0)
		{
			OrderFollow(Free, L, false);
		}
	}
	// multiplayer, the host: the joining player's played leader keeps its platoon with it in the same way (that
	// player's platoons are its own game's: it says which troops these are, NetTickGuard)
	if (AVLPlayerController* Remote = VLNet::RemoteController(this); Remote && RemoteGuard.Num() > 0)
	{
		AVLKing* L = Cast<AVLKing>(Remote->GetPawn());
		if (L && L->IsAlive() && PlayedByHand(L) && L->IsHero())
		{
			TArray<AVLKing*> Free;
			for (const TWeakObjectPtr<AVLKing>& W : RemoteGuard)
			{
				if (AVLKing* M = W.Get(); M && M != L && M->Team == L->Team && IsFreeToFollow(M) && !OrderedApart.Contains(M) && M->KindId() != EVLUnitKind::King)
				{
					Free.Add(M);
				}
			}
			if (Free.Num() > 0)
			{
				OrderFollow(Free, L, false);
			}
		}
	}
}

void UVLCommand::NetSetRemoteGuard(const TArray<AVLKing*>& Members, int32 Team)
{
	RemoteGuard.Reset();
	for (AVLKing* M : Members)
	{
		if (M && IsValid(M) && M->Team == Team && M->IsAlive() && M->IsTroop() && !M->bTowerGuard)
		{
			RemoteGuard.AddUnique(M);
		}
	}
}

void UVLCommand::NetSetRemotePlatoons(const TArray<FVLNetPlatoon>& InPlatoons, int32 Rally, int32 Team)
{
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		FRemotePlatoon& R = RemotePlatoons[i];
		R.Members.Reset();
		R.Leader = nullptr;
		if (!InPlatoons.IsValidIndex(i))
		{
			continue;
		}
		const FVLNetPlatoon& P = InPlatoons[i];
		for (AVLKing* M : P.Members)
		{
			if (M && IsValid(M) && M->Team == Team && M->IsAlive() && !M->bTowerGuard && !M->bAmbient)
			{
				R.Members.AddUnique(M);
			}
		}
		R.Leader = P.Leader && R.Members.Contains(P.Leader.Get()) ? P.Leader.Get() : nullptr;
		R.Stance = EVLStance(FMath::Min<uint8>(P.Stance, uint8(EVLStance::Hold)));
	}
	RemoteRally = Rally >= 0 && Rally < MaxPlatoons ? Rally : INDEX_NONE;
}

int32 UVLCommand::NetRemoteJoin(AVLKing* Recruit, int32 Feed, bool bSiege, FVector& OutCentre, AVLKing*& OutLeader, bool& bOutHadMembers)
{
	OutLeader = nullptr;
	bOutHadMembers = false;
	OutCentre = FVector::ZeroVector;
	auto Living = [this](int32 i)
	{
		RemotePlatoons[i].Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead(); });
		return RemotePlatoons[i].Members.Num();
	};
	int32 Join = Feed >= 0 && Feed < MaxPlatoons ? Feed : INDEX_NONE;
	if (Join == INDEX_NONE && !bSiege && RemoteRally != INDEX_NONE)
	{
		const int32 N = Living(RemoteRally);
		Join = N > 0 && N < RallyPlatoonCap ? RemoteRally : INDEX_NONE;
	}
	if (Join == INDEX_NONE || !Recruit)
	{
		return INDEX_NONE;
	}
	FRemotePlatoon& R = RemotePlatoons[Join];
	if (Living(Join) > 0)
	{
		bOutHadMembers = true;
		for (const TWeakObjectPtr<AVLKing>& M : R.Members)
		{
			OutCentre += M->GetFeet();
		}
		OutCentre /= float(R.Members.Num());
		AVLKing* L = R.Leader.Get();
		OutLeader = L && L->IsAlive() && R.Members.Contains(L) ? L : nullptr;
	}
	R.Members.AddUnique(Recruit);           // (counted at once: the next recruit sees it before that game says so)
	Recruit->Stance = R.Stance;             // (the platoon's stance, as its game pushes it to its members)
	return Join;
}

void UVLCommand::NetMarkRemotePlatoons(int32 Team, TArray<uint8>& OutStances, int32& OutRally)
{
	OutStances.SetNum(MaxPlatoons);
	OutRally = RemoteRally;
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		for (AVLKing* U : Battle->AllUnits())
		{
			if (U && U->Team == Team)
			{
				U->NetPlatoon = -1;         // (a recruit's old word, UVLBattle::SpawnRecruit, would put it back where it is no more)
			}
		}
	}
	int32 Marked = 0;
	for (int32 i = 0; i < MaxPlatoons; ++i)
	{
		const FRemotePlatoon& R = RemotePlatoons[i];
		OutStances[i] = uint8(R.Stance);
		for (const TWeakObjectPtr<AVLKing>& M : R.Members)
		{
			if (AVLKing* U = M.Get(); U && U->Team == Team && U->IsAlive())
			{
				U->NetPlatoon = int8(i | (R.Leader.Get() == U ? NetPlatoonLeads : 0));
				++Marked;
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: %d unit(s) told their platoon for the rejoining game"), Marked);
}

void UVLCommand::NetBeginRejoin()
{
	if (NetRestoreWait >= 0.f)
	{
		NetRestoreWait = 10.f;          // (the host's word normally comes at once: ClientRejoined)
	}
}

void UVLCommand::NetRestorePlatoons(const TArray<uint8>& Stances, int32 Rally)
{
	for (int32 i = 0; i < MaxPlatoons && i < Stances.Num(); ++i)
	{
		Platoons[i].Stance = EVLStance(FMath::Min<uint8>(Stances[i], uint8(EVLStance::Hold)));    // (before anyone is put in: AddToPlatoon pushes it to them)
	}
	NetRestoreRally = Rally >= 0 && Rally < MaxPlatoons ? Rally : INDEX_NONE;
	NetRestoreWait = -1.f;              // (the word has come: NetBeginRejoin waits no more)
}

TArray<AVLKing*> UVLCommand::NetOwnUnits() const
{
	TArray<AVLKing*> Out;
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		for (AVLKing* U : Battle->AllUnits())
		{
			if (U && U->IsAlive() && U->Team == UVLBattle::Mine() && !U->bAmbient)
			{
				Out.Add(U);
			}
		}
	}
	return Out;
}

void UVLCommand::NetFillOrders(const AVLKing* U, FVLNetUnitOrders& Out) const
{
	FVLNetUnitOrders N;
	AVLKing* Self = const_cast<AVLKing*>(U);
	TArray<FVector> Points;
	bool bLoop = false, bPingPong = false;
	int32 Next = 0, Id = 0;
	constexpr int32 MaxPoints = 16, MaxItems = 8, MaxPath = 24;
	if (FVector Spot; GroundAimOf(U, Spot))
	{
		N.Kind = 5;         // attack ground (the selection panel's line, the mark where it shoots)
		N.GroundAim = Spot;
	}
	else if (GetRoute(U, Points, bLoop, Next, &Id, &bPingPong))
	{
		N.Kind = 1;
		N.RouteId = Id;
		N.RouteNext = uint8(FMath::Clamp(Next, 0, MaxPoints - 1));
		N.RouteBits = uint8((bLoop ? 1 : 0) | (bPingPong ? 2 : 0));
		for (int32 i = 0; i < Points.Num() && i < MaxPoints; ++i)
		{
			N.RoutePoints.Add(Points[i]);
		}
	}
	else if (AActor* Ward = GuardWardOf(U))
	{
		N.Kind = 2;
		N.Ward = VLNet::MakeRef(this, Ward);
		N.GuardPlatoon = int8(GuardPlatoonOf(U));
	}
	else if (IsRoaming(U))
	{
		N.Kind = 3;
	}
	else if (AVLKing* L = FollowedBy(U))
	{
		N.Kind = 4;
		N.Leader = L;
	}
	if (const FChain* C = Chains.FindByPredicate([U](const FChain& X) { return X.Members.Contains(U); }))
	{
		N.ChainId = C->Id;
		N.bChainStarted = C->bStarted;
		N.Rejoin = C->Rejoin.Get();
		for (int32 i = 0; i < C->Items.Num() && i < MaxItems; ++i)
		{
			const FChainItem& I = C->Items[i];
			FVLNetOrderItem& O = N.Chain.AddDefaulted_GetRef();
			O.Target = VLNet::MakeRef(this, I.Target.Get());
			O.Ground = I.Ground;
			O.Bits = uint8((I.bAttack ? 1 : 0) | (I.bRun ? 2 : 0) | (I.bAttackMove ? 4 : 0));
		}
	}
	TArray<FVector> Route, Legs;
	U->GetPathway(Route, Legs);
	for (int32 i = 0; i < Route.Num() && i < MaxPath; ++i)
	{
		N.Path.Add(Route[i]);
	}
	for (int32 i = 0; i < Legs.Num() && i < MaxItems; ++i)
	{
		N.Legs.Add(Legs[i]);
	}
	if (const UVLBuilderWork* W = UVLBuilderWork::For(Self, false))
	{
		N.Job = VLNet::MakeRef(this, W->GetJob());
		for (int32 i = 0; i < W->GetTasks().Num() && i < MaxItems; ++i)
		{
			const UVLBuilderWork::FTask& T = W->GetTasks()[i];
			FVLNetOrderItem& O = N.Tasks.AddDefaulted_GetRef();
			O.Target = VLNet::MakeRef(this, T.Building.Get());
			O.Ground = T.Point;
			O.Bits = uint8((T.bMove ? 4 : 0) | (T.bRun ? 2 : 0));
		}
	}
	Out = MoveTemp(N);
}

void UVLCommand::NetTickGuard(float Dt)
{
	if (NetRestoreWait > 0.f)
	{
		// back in a match after a dropped connection: the platoons wait for the host's word (NetRestorePlatoons)
		NetRestoreWait -= Dt;
		if (NetRestoreWait > 0.f)
		{
			return;
		}
		UE_LOG(LogSovereignRealms, Warning, TEXT("multiplayer: no word from the host on the platoons: they are put back without it"));
	}
	GuardClock -= Dt;
	if (GuardClock > 0.f)
	{
		return;
	}
	GuardClock = 0.5f;
	// the host's recruits for this player's platoons (AVLKing::NetPlatoon), and after a rejoin every unit that was in
	// one (its leader marked: NetPlatoonLeads): into them here
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		for (AVLKing* U : Battle->AllUnits())
		{
			if (U && U->NetPlatoon >= 0 && !U->bNetPlatoonTaken && U->Team == UVLBattle::Mine() && U->IsAlive())
			{
				U->bNetPlatoonTaken = true;
				const int32 Index = U->NetPlatoon % NetPlatoonLeads;
				AddToPlatoon(Index, { U });
				if ((U->NetPlatoon & NetPlatoonLeads) != 0)
				{
					MakeLeader(U);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: %s joins platoon %d"), *U->GetDisplayName(), Index + 1);
			}
		}
	}
	TickJonathanRejoin();           // (this player's Jonathan back from the castle: into his platoon again)
	if (NetRestoreRally != INDEX_NONE)
	{
		TArray<AVLKing*> Flagged;
		GetPlatoon(NetRestoreRally, Flagged);
		if (Flagged.Num() > 0)
		{
			SetRallyPlatoon(NetRestoreRally);   // (the recruits' platoon again, once it has its members here)
			NetRestoreRally = INDEX_NONE;
		}
	}
	// this player's platoons, told to the host whenever they change (its recruits go to them)
	{
		TArray<FVLNetPlatoon> Now;
		Now.SetNum(MaxPlatoons);
		for (int32 i = 0; i < MaxPlatoons; ++i)
		{
			TArray<AVLKing*> M;
			GetPlatoon(i, M);
			for (AVLKing* U : M)
			{
				Now[i].Members.Add(U);
			}
			Now[i].Leader = GetPlatoonLeader(i);
			Now[i].Stance = uint8(Platoons[i].Stance);
		}
		const int32 Rally = GetRallyPlatoon();
		if (Now != PlatoonsSent || Rally != RallySent)
		{
			if (AVLPlayerController* Mine = VLNet::LocalController(this))
			{
				Mine->ServerPlatoons(Now, int8(Rally));
				PlatoonsSent = MoveTemp(Now);
				RallySent = Rally;
			}
		}
	}
	AVLPlayerController* PC = VLNet::LocalController(this);
	const AVLKing* Played = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	// the platoon whose leader is the unit played (none: nobody keeps with it)
	TArray<AVLKing*> Members;
	// (2026-12-07: only a hero's, and only while his follow me is on; the host leaves those ordered away to their order)
	const int32 P = Played && Played->IsAlive() && Played->IsHero() && !Played->bFollowMeHeld ? PlatoonIndexOf(Played) : INDEX_NONE;
	if (P != INDEX_NONE && GetPlatoonLeader(P) == Played)
	{
		GetPlatoon(P, Members);
		Members.Remove(const_cast<AVLKing*>(Played));
		Members.RemoveAll([](const AVLKing* U) { return !U || U->IsDead(); });
	}
	bool bSame = Members.Num() == GuardSent.Num();
	for (int32 i = 0; bSame && i < Members.Num(); ++i)
	{
		bSame = GuardSent[i].Get() == Members[i];
	}
	if (!bSame && PC)
	{
		GuardSent.Reset();
		for (AVLKing* M : Members)
		{
			GuardSent.Add(M);
		}
		PC->ServerGuard(Members);
	}
}

void UVLCommand::OnKingRevived(AVLKing* King)
{
	if (!King || King->Team != UVLBattle::Mine() || King->KindId() != EVLUnitKind::King)
	{
		return;
	}
	const int32 P = KingPlatoon;
	KingPlatoon = INDEX_NONE;
	if (P == INDEX_NONE || PlatoonIndexOf(King) != INDEX_NONE)
	{
		return;
	}
	AddToPlatoon(P, { King });          // (he takes its lead: AddToPlatoon, PickLeader)
	Platoons[P].Leader = King;
	UE_LOG(LogSovereignRealms, Log, TEXT("King David rises and takes the lead of platoon %d again"), P + 1);
	// (played, his guard falls in behind him again: TickPlatoonLeads; else it stays where it was sent)
}

bool UVLCommand::IsDismissAsked() const
{
	return GetWorld() && GetWorld()->GetRealTimeSeconds() - DismissAskedAt < DismissAskSeconds;
}

void UVLCommand::DismissCommand()
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	const int32 Troops = Units.FilterByPredicate([](const AVLKing* U) { return U->IsTroop(); }).Num();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (Units.Num() == 0 || !Battle)
	{
		return;
	}
	if (Troops == 0)
	{
		Battle->PushAlert(TEXT("King David cannot be dismissed"));
		Battle->Play2D(TEXT("S_UIError"), 0.4f);
		return;
	}
	if (!IsDismissAsked())
	{
		DismissAskedAt = GetWorld()->GetRealTimeSeconds();       // the first press only asks
		Battle->PushAlert(FString::Printf(TEXT("Press K again to dismiss %d %s (no refund)"), Troops, Troops == 1 ? TEXT("troop") : TEXT("troops")));
		return;
	}
	DismissAskedAt = -100.0;
	const int32 N = Dismiss(Units);
	Battle->PushAlert(FString::Printf(TEXT("%d %s dismissed"), N, N == 1 ? TEXT("troop") : TEXT("troops")));
}

bool UVLCommand::MarchTogether(const TArray<AVLKing*>& Units, EVLFormation Shape) const
{
	if (Units.Num() < 2)
	{
		return false;
	}
	if (Shape != EVLFormation::Loose)
	{
		return true;                // a formation holds together on the march: the slowest sets the pace
	}
	const int32 P = PlatoonOf(Units);
	return P != INDEX_NONE ? Platoons[P].bMarchTogether : bLooseMarchTogether;
}

bool UVLCommand::IsFormationMarch(const AVLKing* Unit) const
{
	return Unit && Unit->MarchId != 0 && Unit->IsOnOrder() && !Unit->bAttackMove && FormationMarches.Contains(Unit->MarchId);
}

bool UVLCommand::SelectionMarchTogether() const
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	const int32 P = PlatoonOf(Units);
	return SelectionFormation() != EVLFormation::Loose || (P != INDEX_NONE ? Platoons[P].bMarchTogether : bLooseMarchTogether);
}

void UVLCommand::ToggleMarchTogether()
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	if (Units.Num() == 0)
	{
		return;
	}
	const int32 P = PlatoonOf(Units);
	bool& bSetting = P != INDEX_NONE ? Platoons[P].bMarchTogether : bLooseMarchTogether;
	bSetting = !bSetting;
	const bool bNow = MarchTogether(Units, SelectionFormation());
	// a march under way follows the change at once: those of them on an order march together now, or each at its own pace
	TArray<AVLKing*> Walking = Units.FilterByPredicate([](const AVLKing* U) { return U->IsOnOrder(); });
	const int32 March = bNow && Walking.Num() > 1 ? NextMarchId++ : 0;
	if (March != 0 && SelectionFormation() != EVLFormation::Loose)
	{
		FormationMarches.Add(March);
	}
	for (AVLKing* U : Walking)
	{
		U->MarchId = March;
		U->PaceCap = 0.f;
		if (March != 0)
		{
			Marchers.AddUnique(U);
		}
	}
	UpdateMarchPace();
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->PushAlert(SelectionFormation() != EVLFormation::Loose ? FString(TEXT("In formation they always keep the slowest one's pace (march freely: Loose, F)"))
			: (bSetting ? FString(TEXT("March together: the slowest sets the pace")) : FString(TEXT("March freely: each at its own speed"))));
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("march together: %s"), bSetting ? TEXT("on") : TEXT("off"));
}

void UVLCommand::UpdateMarchPace()
{
	// who is on a march now, and the slowest of each march and of each platoon's marching members
	TMap<int32, float> MarchPace;
	float PlatoonPace[MaxPlatoons];
	for (float& P : PlatoonPace)
	{
		P = TNumericLimits<float>::Max();
	}
	struct FOn
	{
		AVLKing* Unit;
		int32 Platoon;
		float Own;
	};
	TArray<FOn, TInlineAllocator<64>> On;
	for (int32 i = Marchers.Num() - 1; i >= 0; --i)
	{
		AVLKing* U = Marchers[i].Get();
		if (!U || U->IsDead() || U->MarchId == 0 || !U->IsOnOrder())
		{
			if (U)
			{
				U->MarchId = 0;     // the order is over (it arrived, gave up, was stopped or sent off alone)
				U->PaceCap = 0.f;
			}
			Marchers.RemoveAtSwap(i);
			continue;
		}
		if (PlayedByHand(U) || IsFightingNow(U))
		{
			U->PaceCap = 0.f;       // a fight, a chase, the player's hands: full speed, and nobody waits for it
			continue;
		}
		const float Own = U->IsAutoRunning() ? U->RunSpeed : U->WalkSpeed;
		float& M = MarchPace.FindOrAdd(U->MarchId, TNumericLimits<float>::Max());
		M = FMath::Min(M, Own);
		const int32 P = PlatoonIndexOf(U);
		if (P != INDEX_NONE && (Platoons[P].Formation != EVLFormation::Loose || Platoons[P].bMarchTogether))
		{
			PlatoonPace[P] = FMath::Min(PlatoonPace[P], Own);
		}
		On.Add({ U, P, Own });
	}
	if (FormationMarches.Num() > 32)
	{
		// (the marches in formation nobody walks any more are forgotten)
		TSet<int32> Live;
		Live.Add(NextMarchId - 1);      // (one being given right now: its walkers take it as OrderMove returns)
		for (const TWeakObjectPtr<AVLKing>& M : Marchers)
		{
			if (M.IsValid())
			{
				Live.Add(M->MarchId);
			}
		}
		FormationMarches = FormationMarches.Intersect(Live);
	}
	// Closing up. Every troop has the same pace (420 / 760 cm/s), so the slowest one's pace alone kept nobody
	// together: a gap that was there when the order came (members standing apart, some just back from a fight, a
	// file through a narrow way) stayed for the whole march. So each march also closes up along its way: by the way
	// each has left to walk, those ahead of the body slow down (to MarchSlowest of the pace) and those behind hurry
	// (up to their run). The body's place is halfway between its middle member and its rear (below); one more than
	// MarchStraggler behind the middle is not waited for (he runs to catch up). Nothing changes over the last
	// MarchSettle of the way, where everyone walks to his own place in the formation.
	struct FWay
	{
		TArray<float, TInlineAllocator<32>> Left;
		float Ref = 0.f;
		bool bSettling = true;
	};
	TMap<int32, FWay> Ways;
	TArray<float, TInlineAllocator<64>> LeftOf;
	for (const FOn& O : On)
	{
		const TArray<FVector>& Points = O.Unit->GetWaypoints();
		float Left = 0.f;
		FVector From = O.Unit->GetFeet();
		for (const FVector& P : Points)
		{
			Left += float(FVector::Dist2D(From, P));
			From = P;
		}
		LeftOf.Add(Left);
		Ways.FindOrAdd(O.Unit->MarchId).Left.Add(Left);
	}
	for (TPair<int32, FWay>& W : Ways)
	{
		TArray<float, TInlineAllocator<32>>& L = W.Value.Left;
		if (L.Num() < 2)
		{
			continue;
		}
		L.Sort();
		const float Middle = L.Num() % 2 ? L[L.Num() / 2] : 0.5f * (L[L.Num() / 2 - 1] + L[L.Num() / 2]);
		// The rear: not the very last walker but the one with MarchRearShare of the march ahead of him (with up to ten
		// that is the last one, as it always was). A big army nearly always has someone held up behind (at a corner, on
		// the ramp, one who could not be fitted into the formation and took his own way): measured from that one man,
		// the whole army walked at MarchSlowest of its pace waiting for him (2026-11-29: 156 troops down a ramp at 170 to
		// 230 cm/s of their 420, one of them running at 760). The rearmost few run to catch up instead.
		int32 Within = 0;           // (L is sorted: those not too far behind the middle are its first Within)
		while (Within < L.Num() && L[Within] <= Middle + MarchStraggler)
		{
			++Within;
		}
		const int32 RearAt = FMath::Min(Within - 1, FMath::CeilToInt32(MarchRearShare * float(L.Num() - 1)));
		const float Rear = RearAt >= 0 ? FMath::Max(Middle, L[RearAt]) : Middle;
		W.Value.Ref = 0.5f * (Middle + Rear);
		W.Value.bSettling = Middle < MarchSettle;
	}
	for (int32 i = 0; i < On.Num(); ++i)
	{
		const FOn& O = On[i];
		float Pace = MarchPace.FindRef(O.Unit->MarchId);
		if (O.Platoon != INDEX_NONE)
		{
			Pace = FMath::Min(Pace, PlatoonPace[O.Platoon]);
		}
		float Speed = Pace;
		if (const FWay* W = Ways.Find(O.Unit->MarchId); W && !W->bSettling && LeftOf[i] > MarchSettle)
		{
			const float Ahead = W->Ref - LeftOf[i];       // (cm of the way: > 0 ahead of the body, < 0 behind it)
			if (Ahead > MarchSlack)
			{
				Speed = Pace * FMath::GetMappedRangeValueClamped(FVector2D(MarchSlack, MarchSlack + 800.f), FVector2D(1.f, MarchSlowest), Ahead);
			}
			else if (Ahead < -MarchSlack)
			{
				Speed = FMath::GetMappedRangeValueClamped(FVector2D(MarchSlack, MarchSlack + 600.f), FVector2D(Pace, FMath::Max(Pace, O.Unit->RunSpeed)), -Ahead);
			}
		}
		O.Unit->PaceCap = FMath::Abs(Speed - O.Own) > 1.f ? Speed : 0.f;
	}
}

void UVLCommand::Arm(EVLArm Mode)
{
	Armed = EVLArm::None;
	ArmedAt = -1.0;
	ArmedBuilding = nullptr;        // (ArmBuildingGround's)
	TArray<AVLKing*> Units;
	GetSelection(Units);
	bool bOk = false;
	switch (Mode)
	{
	case EVLArm::AttackGround: bOk = Units.ContainsByPredicate([](const AVLKing* U) { return CanAttackGround(U); }); break;
	case EVLArm::AttackMove: bOk = Units.ContainsByPredicate([](const AVLKing* U) { return CanAttack(U); }); break;
	case EVLArm::Patrol: bOk = Units.Num() > 0 || AVLTroopShip::Selected(this) != nullptr; break;      // (a troop ship patrols too)
	case EVLArm::Guard: bOk = SelectionCanGuard(); break;
	case EVLArm::Unload: bOk = AVLTroopShip::Selected(this) && AVLTroopShip::Selected(this)->IsLanded() && AVLTroopShip::Selected(this)->NumAboard() > 0; break;
	default: break;
	}
	if (bOk)
	{
		Armed = Mode;
		ArmedAt = GetWorld()->GetRealTimeSeconds();
	}
}

EVLArm UVLCommand::GetArmed() const
{
	if (Armed == EVLArm::None || !GetWorld())
	{
		return EVLArm::None;
	}
	const float Lapse = Armed == EVLArm::AttackGround ? AttackGroundSeconds : (Armed == EVLArm::Unload ? 1e9f : ArmSeconds);     // (the Unload pick waits for its click)
	return GetWorld()->GetRealTimeSeconds() - ArmedAt < Lapse ? Armed : EVLArm::None;
}

void UVLCommand::CycleAttackArm()
{
	// (the archers' attack-ground went with the owner's call of 2026-11-22: A is attack-move for everyone)
	Arm(EVLArm::AttackMove);
}

bool UVLCommand::SelectionCanGuard() const
{
	TArray<AVLKing*> Units;
	GetSelection(Units);
	return Units.ContainsByPredicate([](const AVLKing* U) { return U->KindId() != EVLUnitKind::Builder; });
}

bool UVLCommand::GetRoute(const AVLKing* Unit, TArray<FVector>& OutPoints, bool& bOutLoop, int32& OutNext, int32* OutId, bool* bOutPingPong) const
{
	if (VLNet::IsClient(this))
	{
		// (multiplayer, the joining game: the host's word of it, AVLKing::NetOrders)
		const FVLNetUnitOrders* N = Unit ? &Unit->NetOrders : nullptr;
		if (!N || N->Kind != 1 || N->RoutePoints.Num() == 0)
		{
			return false;
		}
		OutPoints.Reset();
		for (const FVector_NetQuantize& P : N->RoutePoints)
		{
			OutPoints.Add(P);
		}
		bOutLoop = (N->RouteBits & 1) != 0;
		OutNext = N->RouteNext;
		if (OutId)
		{
			*OutId = N->RouteId;
		}
		if (bOutPingPong)
		{
			*bOutPingPong = (N->RouteBits & 2) != 0;
		}
		return true;
	}
	for (const FRoute& R : Routes)
	{
		if (R.Members.Contains(const_cast<AVLKing*>(Unit)))
		{
			OutPoints = R.Points;
			bOutLoop = R.bLoop;
			OutNext = R.Next;
			if (OutId)
			{
				*OutId = R.Id;
			}
			if (bOutPingPong)
			{
				*bOutPingPong = R.bPingPong;
			}
			return true;
		}
	}
	return false;
}

void UVLCommand::GetPatrolRoutes(TArray<FPatrolDraw>& Out) const
{
	Out.Reset();
	if (VLNet::IsClient(this))
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		if (!Battle)
		{
			return;
		}
		TArray<int32, TInlineAllocator<8>> SeenIds;
		for (const AVLKing* Un : Battle->AllUnits())
		{
			if (!Un || !UVLBattle::Commands(Un->Team))
			{
				continue;
			}
			const FVLNetUnitOrders& N = Un->NetOrders;
			if (N.Kind != 1 || (N.RouteBits & 1) == 0 || N.RoutePoints.Num() == 0 || SeenIds.Contains(N.RouteId))
			{
				continue;
			}
			SeenIds.Add(N.RouteId);
			FPatrolDraw& D = Out.AddDefaulted_GetRef();
			D.Id = N.RouteId;
			D.bPingPong = (N.RouteBits & 2) != 0;
			D.Points.Reserve(N.RoutePoints.Num());
			for (const FVector_NetQuantize& P : N.RoutePoints)
			{
				D.Points.Add(P);
			}
		}
		return;
	}
	for (const FRoute& R : Routes)
	{
		if (!R.bLoop || R.Points.Num() == 0)
		{
			continue;
		}
		bool bOwned = false;
		for (const TWeakObjectPtr<AVLKing>& M : R.Members)
		{
			if (const AVLKing* U = M.Get(); U && UVLBattle::Commands(U->Team))
			{
				bOwned = true;
				break;
			}
		}
		if (bOwned)
		{
			FPatrolDraw& D = Out.AddDefaulted_GetRef();
			D.Id = R.Id;
			D.Points = R.Points;
			D.bPingPong = R.bPingPong;
		}
	}
}

FString UVLCommand::DescribeOrders(const TArray<AVLKing*>& Units) const
{
	if (Units.Num() == 0)
	{
		return FString();
	}
	const AVLKing* U = Units[0];
	FVector Spot;
	const int32 Grounding = Units.FilterByPredicate([this, &Spot](const AVLKing* X) { return GroundAimOf(X, Spot); }).Num();
	if (Grounding > 0)
	{
		return Grounding == Units.Num() || Units.Num() == 1 ? FString(TEXT("Attack ground")) : FString::Printf(TEXT("Attack ground (%d of %d)"), Grounding, Units.Num());
	}
	TArray<FVector> Points;
	bool bLoop = false;
	int32 Next = 0;
	if (GetRoute(U, Points, bLoop, Next))
	{
		return bLoop ? FString::Printf(TEXT("Patrolling (%d points)"), Points.Num()) : FString(TEXT("Attack-move"));
	}
	if (const AActor* Ward = GuardWardOf(U))
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		const FVLBuildingState* B = Battle ? Battle->FindBuilding(Ward) : nullptr;
		if (const int32 GP = GuardPlatoonOf(U); GP != INDEX_NONE)
		{
			return FString::Printf(TEXT("Guarding platoon %d"), GP + 1);
		}
		return FString::Printf(TEXT("Guarding %s"), B ? *(TEXT("the ") + B->Name) : (Cast<AVLKing>(Ward) ? *Cast<AVLKing>(Ward)->GetDisplayName() : TEXT("")));
	}
	if (IsRoaming(U))
	{
		return TEXT("Roaming");
	}
	if (const AVLKing* Leader = FollowedBy(U))
	{
		return FString::Printf(TEXT("Following %s"), *Leader->GetDisplayName());
	}
	if (U->bHoldOrder)
	{
		return TEXT("Holding its ground");
	}
	if (const UVLBuilderWork* W = UVLBuilderWork::For(const_cast<AVLKing*>(U), false); W && W->HasTasks())
	{
		return FString::Printf(TEXT("%d %s queued (Esc clears)"), W->GetTasks().Num(), W->GetTasks().Num() == 1 ? TEXT("order") : TEXT("orders"));
	}
	return FString();
}

void UVLCommand::TickOrders(float Dt)
{
	// ---- groups marching on their target in formation: they fall on it once in range (THE APPROACH IN FORMATION)
	TickApproaches(Dt);
	// ---- order chains (Shift + click): the next order once the one under way is done
	TickChains(Dt);

	// ---- patrols and attack-moves: the next leg once nobody is walking or fighting; a leg cut short by a fight is
	// walked again (the main game's units kept their destination through a fight)
	for (int32 i = Routes.Num() - 1; i >= 0; --i)
	{
		FRoute& R = Routes[i];
		R.Members.RemoveAll([](const TWeakObjectPtr<AVLKing>& M) { return !M.IsValid() || M->IsDead() || PlayedByHand(M.Get()); });
		if (R.Members.Num() == 0 || R.Points.Num() == 0)
		{
			Routes.RemoveAt(i);
			continue;
		}
		R.Settle -= Dt;
		if (R.Settle > 0.f)
		{
			continue;
		}
		TArray<AVLKing*> Live;
		bool bBusy = false;
		for (const TWeakObjectPtr<AVLKing>& M : R.Members)
		{
			Live.Add(M.Get());
			bBusy |= M->IsOnOrder() || IsFightingNow(M.Get());
		}
		if (bBusy)
		{
			continue;
		}
		const float Reach = 280.f + 90.f * FMath::Sqrt(float(Live.Num()));
		const bool bThere = FVector::Dist2D(Centroid(Live), R.Points[R.Next]) < Reach;
		if (!bThere && R.Tries < 3)
		{
			++R.Tries;
			R.Settle = 1.f;
			IssueLeg(R);
			continue;
		}
		if (!R.bLoop && R.Next >= R.Points.Num() - 1)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("attack-move: %d unit(s) at the end of their way"), Live.Num());
			for (AVLKing* U : Live)
			{
				U->bAttackMove = false;
			}
			Routes.RemoveAt(i);
			continue;
		}
		if (R.bPingPong)
		{
			// there and back: 1 2 3 2 1 2 ...
			if (!R.Points.IsValidIndex(R.Next + R.Dir))
			{
				R.Dir = -R.Dir;
			}
			R.Next = FMath::Clamp(R.Next + R.Dir, 0, R.Points.Num() - 1);
		}
		else
		{
			R.Next = (R.Next + 1) % R.Points.Num();
		}
		R.Tries = 0;
		R.Settle = R.bLoop ? 1.5f : 0.6f;
		IssueLeg(R);
	}

	OrdersClock -= Dt;
	if (OrdersClock > 0.f)
	{
		return;
	}
	const float Step = 0.25f - OrdersClock;
	OrdersClock = 0.25f;
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	// ---- platoon leads: King David leads his; the played leader's platoon keeps with him
	TickPlatoonLeads();

	// ---- followers: after the one they follow
	TickFollowers();

	// ---- the marches' pace (the slowest of each march, and of each platoon on one; see UpdateMarchPace)
	UpdateMarchPace();

	// ---- guards: at their posts (which move with a unit they guard); a chase that takes one too far from its ward
	// is let go (one that struck the ward or the guard is run down further)
	const UVLBattle* Battle = UVLBattle::Get(this);
	for (int32 i = GuardPosts.Num() - 1; i >= 0; --i)
	{
		FGuardPost& G = GuardPosts[i];
		AVLKing* U = G.Unit.Get();
		FVector Ward;
		if (U && U->IsAlive() && !PlayedByHand(U) && G.Platoon != INDEX_NONE && !WardPos(G.Ward.Get(), Ward))
		{
			// a platoon's guard whose ward fell: on to the platoon's leader, else its member nearest the guard
			TArray<AVLKing*> Members;
			GetPlatoon(G.Platoon, Members);
			Members.Remove(U);
			AVLKing* Next = GetPlatoonLeader(G.Platoon);
			if (!Next || Next == U)
			{
				Next = nullptr;
				float Best = TNumericLimits<float>::Max();
				for (AVLKing* M : Members)
				{
					const float D = FVector::DistSquared2D(M->GetFeet(), U->GetFeet());
					if (D < Best) { Best = D; Next = M; }
				}
			}
			if (Next)
			{
				G.Ward = Next;
				G.bSent = false;
				G.SentFor = FVector2D(1e9f, 1e9f);
				UE_LOG(LogSovereignRealms, Log, TEXT("guard: %s now guards %s of platoon %d"), *U->GetDisplayName(), *Next->GetDisplayName(), G.Platoon + 1);
			}
		}
		if (!U || U->IsDead() || PlayedByHand(U) || !WardPos(G.Ward.Get(), Ward))
		{
			if (U && U->IsAlive() && !G.Ward.IsValid())
			{
				U->Post = U->GetFeet();
			}
			GuardPosts.RemoveAt(i);     // the ward fell: the guard stands where it is
			continue;
		}
		float Leash = GuardLeash;
		GuardWardOf(U, &Leash);
		if (AActor* Foe = FightTarget(U))
		{
			G.bSent = false;
			// (one that struck the guard or its ward lately is run down further)
			bool bStruck = Now - U->LastStruckTime < 4.0;
			if (const AVLKing* WardUnit = Cast<AVLKing>(G.Ward.Get()))
			{
				bStruck |= Now - WardUnit->LastStruckTime < 4.0;
			}
			else if (const FVLBuildingState* WB = Battle ? Battle->FindBuilding(G.Ward.Get()) : nullptr)
			{
				bStruck |= Now - WB->LastHit < 4.0;
			}
			const float Far = Leash * (bStruck ? 1.8f : 1.f);
			const float FoeFromWard = Battle ? Battle->DistanceTo(Foe, Ward) : FVector::Dist2D(Foe->GetActorLocation(), Ward);
			if (FoeFromWard > Far || FVector::Dist2D(U->GetFeet(), Ward) > Far * 1.3f)
			{
				StopAttack(U);
				U->bAutoAttack = false;
				UE_LOG(LogSovereignRealms, Log, TEXT("guard: %s lets %s go (%.0f cm from its ward)"), *U->GetDisplayName(), *Foe->GetName(), FoeFromWard);
			}
			continue;
		}
		if (IsFightingNow(U))
		{
			continue;                   // (at the ground, or a dummy)
		}
		FVector2D Post;
		GuardPostWorld(G, Post);
		const bool bWardMoved = FVector2D::Distance(FVector2D(Ward), G.SentFor) > 180.f;
		if ((!G.bSent && !U->HasOrder() && FVector2D::Distance(FVector2D(U->GetFeet()), Post) > 120.f) || (bWardMoved && Cast<AVLKing>(G.Ward.Get())))
		{
			TGuardValue<bool> Inner(bInnerOrder, true);
			TGuardValue<bool> Quiet(bQuietMove, true);
			OrderMove({ U }, FVector(Post.X, Post.Y, Ward.Z), FVector2D::Distance(FVector2D(U->GetFeet()), Post) > 900.f, EVLFormation::Line);
			G.bSent = true;
			G.SentFor = FVector2D(Ward);
		}
		U->Post = FVector(Post.X, Post.Y, Ward.Z);  // (a defensive guard comes back here)
	}

	// ---- formations: back into their places once their fight is over (BACK INTO FORMATION AFTER A FIGHT)
	TickFormationHolds(Step, Now);

	// ---- roamers: on to a new spot when one is reached (or after 40 s on the way to it)
	for (int32 i = Roamers.Num() - 1; i >= 0; --i)
	{
		FRoamer& R = Roamers[i];
		AVLKing* U = R.Unit.Get();
		if (!U || U->IsDead() || PlayedByHand(U))
		{
			Roamers.RemoveAt(i);
			continue;
		}
		R.LegTime += Step;
		if (!U->IsOnOrder() || R.LegTime > 40.f)
		{
			PickRoamPoint(R);
		}
	}
}

// ------------------------------------------------------------------------------------------------ console (tests)

namespace
{
	/** selection | all | troops | king | archers | swordsmen | spies | builders | enemy | a name (Swordsman_2). */
	void WhoOf(UWorld* World, const FString& Who, TArray<AVLKing*>& Out)
	{
		Out.Reset();
		if (Who.Equals(TEXT("selection"), ESearchCase::IgnoreCase) || Who.Equals(TEXT("sel"), ESearchCase::IgnoreCase))
		{
			if (UVLCommand* Command = UVLCommand::Get(World))
			{
				Command->GetSelection(Out);
			}
			return;
		}
		const FString Name = Who.Replace(TEXT("_"), TEXT(" "));
		const bool bEnemy = Who.Equals(TEXT("enemy"), ESearchCase::IgnoreCase);
		for (TActorIterator<AVLKing> It(World); It; ++It)
		{
			if (It->IsDead() || It->bAmbient)
			{
				continue;
			}
			if (It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase) || (bEnemy && It->Team != UVLBattle::Mine()))
			{
				Out.Add(*It);
				continue;
			}
			if (It->Team != UVLBattle::Mine() || It->bTowerGuard)
			{
				continue;           // (a tower's own archers only by name)
			}
			const FString& K = It->GetKind();
			if (Who.Equals(TEXT("all"), ESearchCase::IgnoreCase) || (Who.Equals(TEXT("troops"), ESearchCase::IgnoreCase) && It->IsTroop())
				|| (Who.Equals(TEXT("king"), ESearchCase::IgnoreCase) && !It->IsTroop()) || (Who.Equals(TEXT("archers"), ESearchCase::IgnoreCase) && K == TEXT("Archer"))
				|| (Who.Equals(TEXT("swordsmen"), ESearchCase::IgnoreCase) && K == TEXT("Swordsman")) || (Who.Equals(TEXT("spies"), ESearchCase::IgnoreCase) && K == TEXT("Spy"))
				|| (Who.Equals(TEXT("builders"), ESearchCase::IgnoreCase) && K == TEXT("Builder")))
			{
				Out.Add(*It);
			}
		}
		Out.Sort([](const AVLKing& A, const AVLKing& B) { return A.GetDisplayName() < B.GetDisplayName(); });
	}

	FVector GroundAt(UWorld* World, float X, float Y)
	{
		FVector P(X, Y, 0.f);
		FHitResult Hit;
		FCollisionQueryParams Params(TEXT("OrderGround"), false);
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			Params.AddIgnoredActor(*It);
		}
		if (World->LineTraceSingleByChannel(Hit, P + FVector(0.f, 0.f, 6000.f), P - FVector(0.f, 0.f, 3000.f), ECC_Visibility, Params))
		{
			P = Hit.ImpactPoint;
		}
		return P;
	}

	void Simple(const TArray<FString>& Args, UWorld* World, TFunctionRef<void(UVLCommand&, const TArray<AVLKing*>&)> Do)
	{
		UVLCommand* Command = UVLCommand::Get(World);
		if (!Command)
		{
			return;
		}
		TArray<AVLKing*> Units;
		WhoOf(World, Args.Num() > 0 ? Args[0] : TEXT("selection"), Units);
		Do(*Command, Units);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdStop(TEXT("vl.Stop"), TEXT("vl.Stop [who]: drop every order (default: the selection)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			Simple(Args, World, [](UVLCommand& C, const TArray<AVLKing*>& U) { C.OrderStop(U); });
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHold(TEXT("vl.Hold"), TEXT("vl.Hold [who]: hold ground until the next order"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			Simple(Args, World, [](UVLCommand& C, const TArray<AVLKing*>& U) { C.OrderHold(U); });
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdRoam(TEXT("vl.Roam"), TEXT("vl.Roam [who]: the Spies among them roam"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			Simple(Args, World, [](UVLCommand& C, const TArray<AVLKing*>& U) { UE_LOG(LogSovereignRealms, Log, TEXT("roam: %d"), C.OrderRoam(U)); });
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDismiss(TEXT("vl.Dismiss"), TEXT("vl.Dismiss [who]: remove those troops for good"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			Simple(Args, World, [](UVLCommand& C, const TArray<AVLKing*>& U) { UE_LOG(LogSovereignRealms, Log, TEXT("dismissed %d"), C.Dismiss(U)); });
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMarch(TEXT("vl.March"), TEXT("vl.March: march together on / off for the selection (as M)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UVLCommand* C = UVLCommand::Get(World))
			{
				C->ToggleMarchTogether();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdPatrol(TEXT("vl.Patrol"), TEXT("vl.Patrol <who> X Y [X Y ...] [run]: patrol from where they stand through the points and back"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			if (!C || Args.Num() < 3)
			{
				return;
			}
			TArray<AVLKing*> Units;
			WhoOf(World, Args[0], Units);
			TArray<FVector> Points;
			for (int32 i = 1; i + 1 < Args.Num() && Args[i].IsNumeric() && Args[i + 1].IsNumeric(); i += 2)
			{
				Points.Add(GroundAt(World, FCString::Atof(*Args[i]), FCString::Atof(*Args[i + 1])));
			}
			C->OrderPatrol(Units, Points, Args.Last().Equals(TEXT("run"), ESearchCase::IgnoreCase), Units.Num() > 1 ? C->SelectionFormation() : EVLFormation::Line);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdAttackMove(TEXT("vl.AttackMove"), TEXT("vl.AttackMove <who> X Y [queue] [run]: march there fighting what they meet"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			if (!C || Args.Num() < 3)
			{
				return;
			}
			TArray<AVLKing*> Units;
			WhoOf(World, Args[0], Units);
			const bool bQueue = Args.ContainsByPredicate([](const FString& A) { return A.Equals(TEXT("queue"), ESearchCase::IgnoreCase); });
			const bool bRun = Args.ContainsByPredicate([](const FString& A) { return A.Equals(TEXT("run"), ESearchCase::IgnoreCase); });
			C->OrderAttackMove(Units, GroundAt(World, FCString::Atof(*Args[1]), FCString::Atof(*Args[2])), bRun, Units.Num() > 1 ? C->SelectionFormation() : EVLFormation::Line, bQueue);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdGuard(TEXT("vl.Guard"), TEXT("vl.Guard <who> <building name | unit name | king | platoon N>: guard it (a troop or a platoon too, as the platoon panel's Option + click on a row)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			if (!C || Args.Num() < 2)
			{
				return;
			}
			TArray<AVLKing*> Units;
			WhoOf(World, Args[0], Units);
			if (Args.Num() >= 3 && Args[1].Equals(TEXT("platoon"), ESearchCase::IgnoreCase))
			{
				const int32 P = FCString::Atoi(*Args[2]) - 1;
				UE_LOG(LogSovereignRealms, Log, TEXT("guard: %d of %d unit(s) guard platoon %d"), C->OrderGuardPlatoon(Units, P), Units.Num(), P + 1);
				return;
			}
			FString Name = Args[1];
			for (int32 i = 2; i < Args.Num(); ++i)
			{
				Name += TEXT(" ") + Args[i];
			}
			Name.ReplaceInline(TEXT("_"), TEXT(" "));
			AActor* Ward = nullptr;
			const FName Tag(*(TEXT("Name:") + Name));
			for (TActorIterator<AActor> It(World); It && !Ward; ++It)
			{
				if (It->ActorHasTag(Tag))
				{
					Ward = *It;
				}
			}
			if (!Ward)
			{
				TArray<AVLKing*> Who;
				WhoOf(World, Name, Who);
				Ward = Who.Num() > 0 ? Who[0] : nullptr;
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("guard: %d of %d unit(s) guard %s"), Ward ? C->OrderGuard(Units, Ward, true) : 0, Units.Num(), *GetNameSafe(Ward));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdFollow(TEXT("vl.Follow"), TEXT("vl.Follow <who> <unit name | king>: they follow that unit (its platoon's members following it: it leads)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			if (!C || Args.Num() < 2)
			{
				return;
			}
			TArray<AVLKing*> Units, Lead;
			WhoOf(World, Args[0], Units);
			WhoOf(World, FString::Join(TArrayView<const FString>(Args).Slice(1, Args.Num() - 1), TEXT(" ")), Lead);
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.Follow: %d follow %s"), Lead.Num() > 0 ? C->OrderFollow(Units, Lead[0]) : 0, Lead.Num() > 0 ? *Lead[0]->GetDisplayName() : TEXT("nobody"));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdLeaders(TEXT("vl.Leaders"), TEXT("log each platoon's leader and members, and who follows whom"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			if (!C)
			{
				return;
			}
			for (int32 i = 0; i < UVLCommand::MaxPlatoons; ++i)
			{
				TArray<AVLKing*> Members;
				C->GetPlatoon(i, Members);
				if (Members.Num() == 0)
				{
					continue;
				}
				FString Names;
				for (const AVLKing* M : Members)
				{
					Names += (Names.IsEmpty() ? TEXT("") : TEXT(", ")) + M->GetDisplayName();
				}
				const AVLKing* L = C->GetPlatoonLeader(i);
				UE_LOG(LogSovereignRealms, Log, TEXT("leaders: platoon %d led by %s: %s"), i + 1, L ? *L->GetDisplayName() : TEXT("nobody"), *Names);
			}
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				if (const AVLKing* L = It->IsAlive() ? C->FollowedBy(*It) : nullptr)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("leaders: %s follows %s (%.0f cm from it)"), *It->GetDisplayName(), *L->GetDisplayName(), FVector::Dist2D(It->GetFeet(), L->GetFeet()));
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHeroOrder(TEXT("vl.HeroOrder"), TEXT("vl.HeroOrder [run] [queue] | select [add] | mode on|off | cselect [add] | corder [queue] | cend | click | follow: the played unit's right click / command mode's left click (add: with Shift) / plain left click at the crosshair / C's follow me (a toggle)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World->GetFirstPlayerController();
			AVLKing* Me = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
			if (!Me)
			{
				return;
			}
			// command mode (R): "mode on|off", "cselect [add]" (its left click; add: Shift), "corder [queue]" (its right
			// click; queue: Shift, the chain held open until "cend", as if Shift were let go then)
			if (Args.Contains(TEXT("mode")))
			{
				Me->SetCommandMode(!Args.Contains(TEXT("off")));
				return;
			}
			if (Args.Contains(TEXT("cselect")))
			{
				Me->CommandSelect(PC, Args.Contains(TEXT("add")));
				return;
			}
			if (Args.Contains(TEXT("corder")))
			{
				const bool bQueue = Args.Contains(TEXT("queue"));
				Me->HoldCommandChain(bQueue);
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.HeroOrder corder: %d"), Me->CommandOrder(PC, bQueue) ? 1 : 0);
				return;
			}
			if (Args.Contains(TEXT("cend")))
			{
				Me->EndCommandChain();
				return;
			}
			if (Args.Contains(TEXT("follow")))
			{
				TArray<AVLKing*> Would;
				Me->GetFollowMeUnits(Would);
				const bool bGiven = Me->FollowMe();
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.HeroOrder follow: %s, %d would follow; given %d; now %s"), *Me->GetDisplayName(), Would.Num(), bGiven ? 1 : 0, Me->IsFollowMeOn() ? TEXT("on") : TEXT("off"));
				return;
			}
			if (Args.Contains(TEXT("select")))
			{
				// (the Option + click command is gone: "select" is command mode's left click, turning it on)
				Me->SetCommandMode(true);
				Me->CommandSelect(PC, Args.Contains(TEXT("add")));
				return;
			}
			if (Args.Contains(TEXT("click")))
			{
				// a plain left click out of command mode: always the unit's own blow
				AVLKing* On = nullptr;
				Me->HeroClickSelects(PC, &On);
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.HeroOrder click: on %s -> swing"), *GetNameSafe(On));
				Me->Attack();
				return;
			}
			AActor* Hit = nullptr;
			FVector Ground;
			const bool bPick = Me->HeroPick(PC, Hit, Ground);
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.HeroOrder: pick %d on %s at %s; order %d"), bPick ? 1 : 0, *GetNameSafe(Hit), *Ground.ToCompactString(),
				Me->HeroOrder(PC, Args.Contains(TEXT("run")), Args.Contains(TEXT("queue"))) ? 1 : 0);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdChains(TEXT("vl.Chains"), TEXT("vl.Chains: log every order chain (Shift + click: attack, attack, walk ...)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLCommand* C = UVLCommand::Get(World);
			if (!C)
			{
				return;
			}
			TArray<UVLCommand::FChainView> Chains;
			C->GetChains(Chains);
			UE_LOG(LogSovereignRealms, Log, TEXT("chains: %d"), Chains.Num());
			for (const UVLCommand::FChainView& V : Chains)
			{
				FString Who, What;
				for (const AVLKing* M : V.Members) { Who += (Who.IsEmpty() ? TEXT("") : TEXT(", ")) + M->GetDisplayName(); }
				for (const UVLCommand::FChainItem& It : V.Items)
				{
					What += (What.IsEmpty() ? TEXT("") : TEXT(" > ")) + (It.bAttack ? TEXT("attack ") + GetNameSafe(It.Target.Get()) : (It.bAttackMove ? TEXT("attack-move ") : TEXT("walk ")) + It.Ground.ToCompactString());
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("chain %d (%s%s): %s | %s"), V.Id, V.bStarted ? TEXT("under way") : TEXT("waiting"), V.Rejoin ? *(TEXT(", then back to ") + V.Rejoin->GetDisplayName()) : TEXT(""), *Who, *What);
			}
			// (and who is fighting back right now, on an attack order or a walk: RETALIATION)
			TArray<UVLCommand::FRetaliation> Fights;
			C->GetRetaliations(Fights);
			for (const UVLCommand::FRetaliation& R : Fights)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("fighting back: %s on %s, then %s"), *R.Unit->GetDisplayName(), *GetNameSafe(R.Foe),
					R.Resume ? *(TEXT("back to attack ") + R.Resume->GetName()) : (R.bWalk ? *(TEXT("walks on to ") + R.WalkTo.ToCompactString()) : TEXT("(target fallen)")));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHeroAim(TEXT("vl.HeroAim"), TEXT("vl.HeroAim <unit name> | X Y [Z] [seconds]: the hero view's crosshair is taken to be on that unit / point (for vl.HeroOrder)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World->GetFirstPlayerController();
			AVLKing* Me = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
			if (!Me || Args.Num() < 1)
			{
				return;
			}
			FVector At;
			float Seconds = 3.f;
			if (Args[0].IsNumeric() && Args.Num() >= 2)
			{
				At = Args.Num() >= 3 && Args[2].IsNumeric() ? FVector(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2])) : GroundAt(World, FCString::Atof(*Args[0]), FCString::Atof(*Args[1]));
				if (Args.Num() >= 4) { Seconds = FCString::Atof(*Args[3]); }
			}
			else
			{
				TArray<AVLKing*> Who;
				WhoOf(World, Args[0], Who);
				if (Who.Num() == 0)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.HeroAim: nobody called %s"), *Args[0]);
					return;
				}
				At = Who[0]->GetActorLocation();
			}
			Me->SetHeroTestAim(At, Seconds);
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.HeroAim: crosshair on %s for %.1f s"), *At.ToCompactString(), Seconds);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdQueue(TEXT("vl.Queue"), TEXT("vl.Queue <who> X Y | work <building name> | clear | log: the Builders' Shift orders (a walk, work on a building)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLConstruction* K = UVLConstruction::Get(World);
			UVLBattle* Battle = UVLBattle::Get(World);
			if (!K || !Battle || Args.Num() < 1)
			{
				return;
			}
			TArray<AVLKing*> Units;
			WhoOf(World, Args[0], Units);
			if (Args.Num() >= 3 && Args[1].IsNumeric())
			{
				K->QueueMove(Units, GroundAt(World, FCString::Atof(*Args[1]), FCString::Atof(*Args[2])), false);
			}
			else if (Args.Num() >= 3 && Args[1] == TEXT("work"))
			{
				const FString Name = FString::Join(TArrayView<const FString>(Args).Slice(2, Args.Num() - 2), TEXT(" ")).Replace(TEXT("_"), TEXT(" "));
				for (int32 i = Battle->GetBuildings().Num() - 1; i >= 0; --i)
				{
					const FVLBuildingState& B = Battle->GetBuildings()[i];
					if (B.IsAlive() && B.Team == UVLBattle::Mine() && B.Name.Equals(Name, ESearchCase::IgnoreCase))
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("vl.Queue work %s: %d"), *Name, K->OrderWork(Units, B.Actor.Get(), true, true) ? 1 : 0);
						break;
					}
				}
			}
			else if (Args.Num() >= 2 && Args[1] == TEXT("clear"))
			{
				K->ClearQueues(Units);
			}
			for (AVLKing* U : Units)
			{
				const UVLBuilderWork* W = UVLBuilderWork::For(U, false);
				FString What;
				for (const UVLBuilderWork::FTask& T : W ? W->GetTasks() : TArray<UVLBuilderWork::FTask>())
				{
					What += T.bMove ? FString::Printf(TEXT(" [walk %.0f %.0f]"), T.Point.X, T.Point.Y) : FString::Printf(TEXT(" [work %s]"), *GetNameSafe(T.Building.Get()));
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("queue: %s on %s%s, walking %d:%s"), *U->GetDisplayName(), W && W->GetJob() ? *W->GetJob()->GetName() : TEXT("-"), W && W->IsWorking() ? TEXT(" (at work)") : TEXT(""),
					U->HasOrder() ? 1 : 0, What.IsEmpty() ? TEXT(" (empty)") : *What);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdOrders(TEXT("vl.Orders"), TEXT("log every unit's standing order (patrol, attack-move, guard, hold, roam) and pace"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			if (!C)
			{
				return;
			}
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				if (It->IsDead())
				{
					continue;
				}
				TArray<FVector> Points;
				bool bLoop = false;
				int32 Next = 0;
				FString What = C->DescribeOrders({ *It });
				if (C->GetRoute(*It, Points, bLoop, Next))
				{
					What += FString::Printf(TEXT(" -> point %d %s"), Next, *Points[Next].ToCompactString());
				}
				const FVector F = It->GetFeet();
				UE_LOG(LogSovereignRealms, Log, TEXT("orders %-14s team %d at %6.0f %6.0f  %s%s  speed %.0f (walk %.0f run %.0f pace %.0f) stance %s%s"), *It->GetDisplayName(), It->Team, F.X, F.Y,
					What.IsEmpty() ? TEXT("-") : *What, It->HasOrder() ? TEXT(" [walking]") : TEXT(""), It->GetVelocity().Size2D(), It->WalkSpeed, It->RunSpeed, It->PaceCap,
					UVLCommand::StanceName(It->Stance), It->bAttackMove ? TEXT(" attack-move") : TEXT(""));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdAttackUnit(TEXT("vl.AttackUnit"), TEXT("vl.AttackUnit <who> <unit name> | <who> X Y [click] [queue]: an attack order, as a right click on that foe's unit (or on the foe's building nearest X Y) gives it (click: through the right click itself, AVLKing::OrderOn; queue: a Shift + right click)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* World)
		{
			UVLCommand* C = UVLCommand::Get(World);
			const UVLBattle* Battle = UVLBattle::Get(World);
			if (!C || !Battle || InArgs.Num() < 2)
			{
				return;
			}
			// (last words "click": as the overview's right click gives it, through AVLKing::OrderOn and OrderChain; "queue":
			// a Shift + right click, on the end of their queue)
			TArray<FString> Words(InArgs);
			const bool bQueue = Words.RemoveAll([](const FString& A) { return A.Equals(TEXT("queue"), ESearchCase::IgnoreCase); }) > 0;
			const bool bClick = Words.RemoveAll([](const FString& A) { return A.Equals(TEXT("click"), ESearchCase::IgnoreCase); }) > 0 || bQueue;
			const TArray<FString>& Args = Words;
			if (Args.Num() < 2)
			{
				return;
			}
			TArray<AVLKing*> Units;
			WhoOf(World, Args[0], Units);
			AActor* Target = nullptr;
			if (Args.Num() >= 3)
			{
				const FVector P(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), 0.f);
				float Best = 3000.f;
				for (const FVLBuildingState& B : Battle->GetBuildings())
				{
					AActor* A = B.Actor.Get();
					if (A && B.IsAlive() && B.Team != UVLBattle::Mine() && FVector::Dist2D(A->GetActorLocation(), P) < Best)
					{
						Best = FVector::Dist2D(A->GetActorLocation(), P);
						Target = A;
					}
				}
			}
			else
			{
				const FString Name = Args[1].Replace(TEXT("_"), TEXT(" "));
				for (TActorIterator<AVLKing> It(World); It; ++It)
				{
					if (It->IsAlive() && It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
					{
						Target = *It;
					}
				}
			}
			int32 N = 0;
			if (Target && bClick)
			{
				APlayerController* PC = World->GetFirstPlayerController();
				if (AVLKing* Me = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr)
				{
					N = Me->OrderOn(Units, Target, Target->GetActorLocation(), false, bQueue) ? Units.Num() : 0;
				}
			}
			else if (Target)
			{
				N = C->OrderAttack(Units, Target, false);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("attack unit %s: %d of %d unit(s) ordered%s"), Target ? *Target->GetName() : TEXT("(none)"), N, Units.Num(), bQueue ? TEXT(" (queued)") : (bClick ? TEXT(" (as a right click)") : TEXT("")));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdTargets(TEXT("vl.Targets"), TEXT("log every troop's fight: what it is on, on an order or of its own accord, and the attack it goes back to"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const UVLCommand* C = UVLCommand::Get(World);
			if (!C)
			{
				return;
			}
			auto NameOf = [](const AActor* A) -> FString
			{
				const AVLKing* K = Cast<AVLKing>(A);
				return K ? K->GetDisplayName().Replace(TEXT(" "), TEXT("_")) : (A ? A->GetName() : FString(TEXT("-")));
			};
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				if (It->IsAlive() && It->IsTroop() && !It->bTowerGuard)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("target %s team %d on %s %s saved %s"), *NameOf(*It), It->Team, *NameOf(FightTarget(*It)),
						It->bAutoAttack ? TEXT("own") : TEXT("ordered"), *NameOf(C->SavedAttackOf(*It)));
				}
			}
		}));
}
