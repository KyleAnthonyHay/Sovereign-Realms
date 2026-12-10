// Several ships selected together (2026-12-10, the owner: "Should be able to select multiple boats just like troops"):
// the box, Shift, the double click (Alt + click), the numbers' groups and the spread of a group's goals. The rules,
// and why troops and ships are never selected together: VLTroopShip.h, "SEVERAL SHIPS SELECTED". The list lives in
// UVLCommand (ShipSelection, ShipGroups); its first is the commander's Selected, which everything made for one ship
// reads (AVLTroopShip::Selected). The orders that take the whole group: AVLTroopShip::OrderFromView / OrderFromMap /
// PatrolClick (VLTroopShip.cpp), AVLGalleon::OrderAttackFromView, DismissCommand (VLTroopShipHealth.cpp); its panel:
// AVLHUD::DrawShipGroupPanel (VLTroopShipHUD.cpp).
#include "VLTroopShip.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLKing.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace
{
	bool ShipIsMine(const AVLTroopShip* Ship)
	{
		return Ship && IsValid(Ship) && Ship->IsAfloat() && UVLBattle::Commands(Ship->GetTeam());
	}

	AVLKing* ShipCommander(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	}

	/** Keeps the list true to the commander's Selected: its first is Selected. One gone down, taken or destroyed drops
	 *  out (the first: the next takes its place); anything else selected since (troops, a building, the ground, another
	 *  ship by a path that knows only one) and the list is let go. Cheap: a few ships. */
	void SyncShipSelection(AVLKing* Commander, UVLCommand* Command)
	{
		TArray<TWeakObjectPtr<AVLTroopShip>>& L = Command->ShipSelection;
		if (L.Num() == 0)
		{
			return;
		}
		AActor* Sel = Commander->GetSelected();
		const AVLTroopShip* Head = L[0].Get();
		const bool bHeadGone = !ShipIsMine(Head);
		const bool bOurs = (Sel != nullptr && Sel == Head) || (Sel == nullptr && bHeadGone);
		if (!bOurs)
		{
			L.Reset();          // (the selection is something else now)
			return;
		}
		L.RemoveAll([](const TWeakObjectPtr<AVLTroopShip>& S) { return !ShipIsMine(S.Get()); });
		if (bHeadGone)
		{
			Commander->SetSelected(L.Num() > 0 ? L[0].Get() : Sel);
			if (L.Num() <= 1)
			{
				L.Reset();
			}
		}
	}
}

AVLTroopShip* AVLTroopShip::Selected(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	AVLKing* Commander = ShipCommander(WorldContext);
	UVLCommand* Command = UVLCommand::Get(World);
	if (!Commander || !Command)
	{
		return nullptr;
	}
	SyncShipSelection(Commander, Command);
	AVLTroopShip* Ship = Cast<AVLTroopShip>(Commander->GetSelected());
	return Ship && UVLBattle::Commands(Ship->Team) && Command->NumSelected() == 0 ? Ship : nullptr;     // (dev mode: the sides its control switch gives)
}

void AVLTroopShip::GetSelectedShips(const UObject* WorldContext, TArray<AVLTroopShip*>& Out)
{
	Out.Reset();
	AVLTroopShip* First = Selected(WorldContext);       // (keeps the list true: SyncShips)
	const UVLCommand* Command = UVLCommand::Get(WorldContext);
	if (!First || !Command)
	{
		return;
	}
	Out.Add(First);
	if (Command->ShipSelection.Num() > 0 && Command->ShipSelection[0].Get() == First)
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Command->ShipSelection)
		{
			if (AVLTroopShip* Ship = S.Get(); ShipIsMine(Ship))
			{
				Out.AddUnique(Ship);
			}
		}
	}
}

int32 AVLTroopShip::NumSelectedShips(const UObject* WorldContext)
{
	TArray<AVLTroopShip*> Ships;
	GetSelectedShips(WorldContext, Ships);
	return Ships.Num();
}

bool AVLTroopShip::IsShipSelected(const UObject* WorldContext, const AVLTroopShip* Ship)
{
	TArray<AVLTroopShip*> Ships;
	GetSelectedShips(WorldContext, Ships);
	return Ship && Ships.Contains(Ship);
}

void AVLTroopShip::SelectShips(AVLKing* Commander, const TArray<AVLTroopShip*>& Ships, bool bAdd)
{
	UVLCommand* Command = UVLCommand::Get(Commander);
	if (!Commander || !Command)
	{
		return;
	}
	TArray<AVLTroopShip*> Now;
	if (bAdd)
	{
		GetSelectedShips(Commander, Now);
	}
	for (AVLTroopShip* Ship : Ships)
	{
		if (ShipIsMine(Ship))
		{
			Now.AddUnique(Ship);
		}
	}
	Command->ClearSelection();          // (never troops and ships together: VLTroopShip.h)
	Command->ShipSelection.Reset();
	if (Now.Num() > 1)
	{
		for (AVLTroopShip* Ship : Now)
		{
			Command->ShipSelection.Add(Ship);
		}
	}
	Commander->SetSelected(Now.Num() > 0 ? Now[0] : nullptr);
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d ship(s) selected%s"), Now.Num(), bAdd ? TEXT(" (added)") : TEXT(""));
}

void AVLTroopShip::ClickShip(AVLKing* Commander, AVLTroopShip* Ship, bool bShift)
{
	UVLCommand* Command = UVLCommand::Get(Commander);
	if (!Commander || !Command || !ShipIsMine(Ship))
	{
		return;
	}
	if (!bShift)
	{
		SelectShips(Commander, { Ship });
		return;
	}
	TArray<AVLTroopShip*> Now;
	GetSelectedShips(Commander, Now);
	if (Now.Num() == 0)
	{
		if (Command->NumSelected() > 0)
		{
			return;         // (troops selected: Shift adds only of their kind; a ship is not added to them)
		}
		SelectShips(Commander, { Ship });
		return;
	}
	if (Now.Contains(Ship))
	{
		Now.Remove(Ship);   // Shift + click on one selected: it is let go
		SelectShips(Commander, Now);
		return;
	}
	SelectShips(Commander, { Ship }, true);
}

void AVLTroopShip::SelectKindInView(AVLKing* Commander, const APlayerController* PC, const AVLTroopShip* Of, bool bAdd)
{
	const UVLFleet* Fleet = UVLFleet::Get(Commander);
	if (!Fleet || !PC || !ShipIsMine(Of))
	{
		return;
	}
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	TArray<AVLTroopShip*> Same;
	Same.Add(const_cast<AVLTroopShip*>(Of));        // (the one clicked first: it is Selected)
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		FVector2D P;
		if (ShipIsMine(Ship) && Ship->Team == Of->Team && Ship->ShipKind() == Of->ShipKind() && !Ship->IsHidden()
			&& PC->ProjectWorldLocationToScreen(Ship->GetActorLocation() + FVector(0.f, 0.f, Ship->Plan().RailZ), P)
			&& P.X >= 0.f && P.Y >= 0.f && P.X <= SizeX && P.Y <= SizeY)
		{
			Same.AddUnique(Ship);
		}
	}
	SelectShips(Commander, Same, bAdd);
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: every %s in view selected: %d"), Of->KindName(), Same.Num());
}

void AVLTroopShip::AllInBox(const APlayerController* PC, int32 InTeam, const FVector2D& Lo, const FVector2D& Hi, TArray<AVLTroopShip*>& Out)
{
	Out.Reset();
	const UVLFleet* Fleet = PC ? UVLFleet::Get(PC) : nullptr;
	if (!Fleet)
	{
		return;
	}
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		FVector2D P;
		if (Ship && Ship->Team == InTeam && Ship->IsAfloat() && !Ship->IsHidden()
			&& PC->ProjectWorldLocationToScreen(Ship->GetActorLocation() + FVector(0.f, 0.f, Ship->Plan().RailZ), P)
			&& P.X >= Lo.X && P.X <= Hi.X && P.Y >= Lo.Y && P.Y <= Hi.Y)
		{
			Out.Add(Ship);
		}
	}
	if (Out.Num() == 0)
	{
		if (AVLTroopShip* Ship = InBox(PC, InTeam, Lo, Hi))
		{
			Out.Add(Ship);          // (the hull under the box's middle: a click that slipped into a small box)
		}
	}
}

bool AVLTroopShip::AddToGroup(AVLKing* Commander, int32 Index)
{
	UVLCommand* Command = UVLCommand::Get(Commander);
	UVLBattle* Battle = UVLBattle::Get(Commander);
	TArray<AVLTroopShip*> Ships;
	GetSelectedShips(Commander, Ships);
	if (!Command || Ships.Num() == 0 || Index < 0 || Index >= UVLCommand::MaxPlatoons)
	{
		return false;
	}
	TArray<AVLKing*> Members;
	Command->GetPlatoon(Index, Members);
	if (Members.Num() > 0)
	{
		// (a number holds troops or ships, never both: VLTroopShip.h)
		if (Battle)
		{
			Battle->PushAlert(FString::Printf(TEXT("%d is a platoon of troops: give the ships a free number"), Index + 1));
			Battle->Play2D(TEXT("S_UIError"), 0.4f);
		}
		return false;
	}
	for (int32 g = 0; g < UVLCommand::MaxPlatoons; ++g)
	{
		Command->ShipGroups[g].RemoveAll([&Ships, g, Index](const TWeakObjectPtr<AVLTroopShip>& S) { return !S.IsValid() || (g != Index && Ships.Contains(S.Get())); });
	}
	for (AVLTroopShip* Ship : Ships)
	{
		Command->ShipGroups[Index].AddUnique(Ship);     // (a ship leaves the group it was in, as a troop its platoon)
	}
	const int32 N = NumInGroup(Commander, Index);
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: group %d: %d ship(s)"), Index + 1, N);
	if (Battle)
	{
		Battle->PushAlert(FString::Printf(TEXT("Ships %d: %d %s (press %d to select)"), Index + 1, N, N == 1 ? TEXT("ship") : TEXT("ships"), Index + 1));
	}
	return true;
}

int32 AVLTroopShip::NumInGroup(const UObject* WorldContext, int32 Index)
{
	const UVLCommand* Command = UVLCommand::Get(WorldContext);
	if (!Command || Index < 0 || Index >= UVLCommand::MaxPlatoons)
	{
		return 0;
	}
	int32 N = 0;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Command->ShipGroups[Index])
	{
		N += ShipIsMine(S.Get()) ? 1 : 0;
	}
	return N;
}

bool AVLTroopShip::SelectGroup(AVLKing* Commander, int32 Index, bool bLook)
{
	UVLCommand* Command = UVLCommand::Get(Commander);
	if (!Commander || !Command || Index < 0 || Index >= UVLCommand::MaxPlatoons)
	{
		return false;
	}
	TArray<AVLTroopShip*> Ships;
	FVector Centre = FVector::ZeroVector;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Command->ShipGroups[Index])
	{
		if (AVLTroopShip* Ship = S.Get(); ShipIsMine(Ship))
		{
			Ships.Add(Ship);
			Centre += Ship->GetActorLocation();
		}
	}
	if (Ships.Num() == 0)
	{
		return false;
	}
	SelectShips(Commander, Ships);
	if (bLook)
	{
		Centre /= Ships.Num();
		Commander->LookAt(FVector(Centre.X, Centre.Y, 0.f), -1.f, 1e31f);       // (the zoom and the turn kept)
	}
	return true;
}

void AVLTroopShip::GroupGoals(const TArray<AVLTroopShip*>& Ships, const FVector& Target, TArray<FVector>& Out)
{
	const int32 N = Ships.Num();
	Out.Init(Target, N);
	if (N <= 1)
	{
		return;
	}
	// their way there: from their middle to the target (all on it already: the first's heading)
	FVector2D Mid = FVector2D::ZeroVector;
	float Len = 0.f, Beam = 0.f;
	for (const AVLTroopShip* Ship : Ships)
	{
		Mid += FVector2D(Ship->GetActorLocation());
		Len = FMath::Max(Len, Ship->Plan().StemX - Ship->Plan().SternX);
		Beam = FMath::Max(Beam, 2.f * Ship->Plan().HalfBeam);
	}
	Mid /= N;
	FVector2D Dir = FVector2D(Target) - Mid;
	Dir = Dir.SizeSquared() > 1.f ? Dir.GetSafeNormal() : FVector2D(Ships[0]->GetActorForwardVector()).GetSafeNormal();
	const FVector2D Right(-Dir.Y, Dir.X);
	// a line abreast across the way (four at most a row, the rows a hull's length and more apart): far enough apart that
	// each can swing round where it stops (a hull's length and a half; GoalNear then finds each its room)
	const float Across = FMath::Max(Len * 1.15f, Beam + 1200.f);
	const float Along = Len + 900.f;
	const int32 Cols = FMath::Min(N, 4);
	TArray<FVector2D> Slots;
	for (int32 i = 0; i < N; ++i)
	{
		const int32 Row = i / Cols, Col = i % Cols;
		const int32 InRow = FMath::Min(Cols, N - Row * Cols);
		Slots.Add(FVector2D(Target) + Right * ((Col - 0.5f * (InRow - 1)) * Across) - Dir * (Row * Along));
	}
	// each ship to a place: the foremost to the front row, and across in the order they lie across (no courses crossing)
	TArray<int32> Order;
	for (int32 i = 0; i < N; ++i)
	{
		Order.Add(i);
	}
	auto AlongOf = [&](int32 i) { return FVector2D::DotProduct(FVector2D(Ships[i]->GetActorLocation()) - Mid, Dir); };
	auto AcrossOf = [&](int32 i) { return FVector2D::DotProduct(FVector2D(Ships[i]->GetActorLocation()) - Mid, Right); };
	Order.Sort([&](int32 A, int32 B) { return AlongOf(A) > AlongOf(B); });
	for (int32 Row = 0; Row * Cols < N; ++Row)
	{
		const int32 From = Row * Cols, To = FMath::Min(N, From + Cols);
		TArray<int32> InRow;
		for (int32 k = From; k < To; ++k)
		{
			InRow.Add(Order[k]);
		}
		InRow.Sort([&](int32 A, int32 B) { return AcrossOf(A) < AcrossOf(B); });
		for (int32 k = From; k < To; ++k)
		{
			const FVector2D& P = Slots[k];
			Out[InRow[k - From]] = FVector(P.X, P.Y, Target.Z);
		}
	}
}
