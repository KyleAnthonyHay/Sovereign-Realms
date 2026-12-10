// The harbour: where a side buys new troop ships and mends its damaged ones (UVLHarbours, VLDock.h). Its panel:
// AVLHUD::DrawHarbourPanel (VLTroopShipHUD.cpp). The joining player's asks: AVLPlayerController::ServerHarbour (here).
#include "VLDock.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLConstruction.h"
#include "VLFleetKinds.h"
#include "VLGalleon.h"
#include "VLGameMode.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "VLSave.h"
#include "VLTroopShip.h"
#include "VLTroopShipDeck.inl"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

namespace
{
	const TCHAR* HutMesh = TEXT("SM_Port_Warehouse");
	const FName HarbourTag(TEXT("Harbour"));

	TAutoConsoleVariable<float> CVarShipBuildScale(TEXT("vl.Ship.BuildScale"), 1.f,
		TEXT("The harbours' build times (FVLShipOffer::BuildSeconds) times this: 0 launches a ship ordered at once (tests); 0.2 five times as fast."));

	/** "125 gold + 50 food" */
	FString ShipCostText(const FVLCost& C)
	{
		return C.Food > 0 ? FString::Printf(TEXT("%d gold + %d food"), C.Gold, C.Food) : FString::Printf(TEXT("%d gold"), C.Gold);
	}

	/** The value of an actor's "Key:Value" tag ("" if none). */
	FString TagOf(const AActor* A, const TCHAR* Key)
	{
		for (const FName& T : A->Tags)
		{
			const FString S = T.ToString();
			if (S.StartsWith(Key))
			{
				return S.Mid(FCString::Strlen(Key));
			}
		}
		return FString();
	}

	/** A hut by its tag: "HarbourHouse:<side>" its side, "HarbourHouse" -1 (whose: by its pier), else -2 (not tagged). */
	int32 HutSide(const AActor* A)
	{
		for (const FName& T : A->Tags)
		{
			const FString S = T.ToString();
			if (S == TEXT("HarbourHouse"))
			{
				return -1;
			}
			if (S.StartsWith(TEXT("HarbourHouse:")))
			{
				const FString V = S.Mid(13);
				return V.IsNumeric() ? FMath::Clamp(FCString::Atoi(*V), 0, 1) : -1;
			}
		}
		return -2;
	}

	/** The actor's mesh's box on the ground plane (its component's world bounds), or its location. */
	FBox2D GroundBox(const AActor* A)
	{
		if (const UStaticMeshComponent* C = A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr; C && C->GetStaticMesh())
		{
			const FBox B = C->Bounds.GetBox();
			return FBox2D(FVector2D(B.Min), FVector2D(B.Max));
		}
		const FVector2D P(A ? A->GetActorLocation() : FVector::ZeroVector);
		return FBox2D(P, P);
	}

	/** A harbour piece's cloth (the anchor banner of the harbour house and of the crane) in its side's colour: the
	 *  enemy's field is red, as its sails and its buildings' banners (MI_Vox_cloth_Enemy), the anchor and the edge
	 *  stay gold (TeamHue 1: only the green turns, as on the units' cloth); the player's is the mesh's own green. */
	void TeamCloth(AActor* A, int32 Team)
	{
		UStaticMeshComponent* C = A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr;
		UStaticMesh* M = C ? C->GetStaticMesh() : nullptr;
		UMaterialInterface* Red = M && Team == UVLBattle::Enemy ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/Materials/MI_Vox_cloth_Enemy.MI_Vox_cloth_Enemy"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
		UMaterialInstanceDynamic* Cloth = Red ? UMaterialInstanceDynamic::Create(Red, C) : nullptr;
		if (Cloth)
		{
			Cloth->SetScalarParameterValue(TEXT("TeamHue"), 1.f);
			Cloth->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.4f, 1.4f, 1.4f));       // (the field as bright as the sails' red)
		}
		const TArray<FName> Slots = M ? C->GetMaterialSlotNames() : TArray<FName>();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			if (Slots[i].ToString().Contains(TEXT("cloth")))
			{
				C->SetMaterial(i, Cloth ? Cloth : M->GetMaterial(i));
			}
		}
	}
}

UVLHarbours* UVLHarbours::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLHarbours>() : nullptr;
}

bool UVLHarbours::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLHarbours::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// (after the fleet has put out the level's ships, 0.25 s in: their sea level is read from them)
	FTimerHandle Handle;
	InWorld.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(this, &UVLHarbours::Scan), 0.6f, false);
	// (the ships on order built on: ten times a second, by the world's game time)
	FTimerHandle OrdersTimer;
	InWorld.GetTimerManager().SetTimer(OrdersTimer, FTimerDelegate::CreateUObject(this, &UVLHarbours::TickOrders), 0.1f, true);
}

void UVLHarbours::Scan()
{
	UWorld* World = GetWorld();
	if (!World || bScanned)
	{
		return;
	}
	bScanned = true;
	Harbours.Reset();
	TArray<AActor*> Huts, MeshHuts, Piers, Cranes;
	const FName Dock(TEXT("Name:Dock"));
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		// the hut: tagged HarbourHouse / HarbourHouse:<side> (the preferred way, VLDock.h); else by its mesh
		if (A->ActorHasTag(Dock))
		{
			Piers.Add(A);
		}
		else if (HutSide(A) != -2)
		{
			Huts.Add(A);
		}
		else if (const AStaticMeshActor* S = Cast<AStaticMeshActor>(A))
		{
			const UStaticMesh* M = S->GetStaticMeshComponent() ? S->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
			if (M && (M->GetName() == HutMesh || M->GetName().StartsWith(TEXT("SM_HarbourHouse"))))
			{
				MeshHuts.Add(A);
			}
			else if (M && M->GetName() == TEXT("SM_Port_Crane"))
			{
				Cranes.Add(A);
			}
		}
		// the sea's height: the level's ships' marks (TroopShip / TroopShip:<side>, Moored) lie on it
		for (const FName& T : A->Tags)
		{
			const FString S = T.ToString();
			if (!bHaveSeaZ && (S == TEXT("TroopShip") || S.StartsWith(TEXT("TroopShip:")) || S == TEXT("Moored")))
			{
				SeaZ = A->GetActorLocation().Z;
				bHaveSeaZ = true;
			}
		}
	}
	// (a level that tags its huts: those alone; else the meshes of a hut)
	if (Huts.Num() == 0)
	{
		Huts = MeshHuts;
	}
	if (const UVLFleet* Fleet = UVLFleet::Get(this))
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			if (S.IsValid())
			{
				SeaZ = S->GetActorLocation().Z;
				bHaveSeaZ = true;
				break;
			}
		}
	}
	auto PierTeam = [](const AActor* P)
	{
		const FString T = TagOf(P, TEXT("Team:"));
		return T.IsNumeric() ? FMath::Clamp(FCString::Atoi(*T), 0, 1) : -1;
	};
	const UVLBattle* Battle = UVLBattle::Get(this);
	auto CastleTeam = [Battle](const FVector& At)
	{
		int32 Best = -1;
		double BestD = TNumericLimits<double>::Max();
		for (int32 t = 0; Battle && t < 2; ++t)
		{
			if (const AActor* C = Battle->GetCastle(t); C && FVector::Dist2D(C->GetActorLocation(), At) < BestD)
			{
				BestD = FVector::Dist2D(C->GetActorLocation(), At);
				Best = t;
			}
		}
		return Best;
	};
	// each hut: its side's pier nearest it (or the nearest castle's side)
	TSet<AActor*> PiersTaken;
	for (AActor* Hut : Huts)
	{
		FVLHarbour H;
		H.Hut = Hut;
		const int32 Said = HutSide(Hut);        // (its tag's side; -1: none said)
		AActor* Best = nullptr;
		double BestD = HutToPier;
		for (AActor* P : Piers)
		{
			const double D = FVector::Dist2D(P->GetActorLocation(), Hut->GetActorLocation());
			if (PierTeam(P) >= 0 && (Said < 0 || PierTeam(P) == Said) && D < BestD)
			{
				BestD = D;
				Best = P;
			}
		}
		H.Pier = Best;
		H.Team = Said >= 0 ? Said : (Best ? PierTeam(Best) : CastleTeam(Hut->GetActorLocation()));
		H.At = Best ? Best->GetActorLocation() : Hut->GetActorLocation();
		if (H.Team < 0)
		{
			continue;
		}
		if (Best)
		{
			PiersTaken.Add(Best);
		}
		Harbours.Add(H);
	}
	// a side's pier with no hut by it: a harbour of its own (clicked on the pier)
	for (AActor* P : Piers)
	{
		const int32 Team = PierTeam(P) >= 0 ? PierTeam(P) : CastleTeam(P->GetActorLocation());
		if (!PiersTaken.Contains(P) && Team >= 0 && PierTeam(P) >= 0)
		{
			FVLHarbour H;
			H.Pier = P;
			H.Team = Team;
			H.At = P->GetActorLocation();
			Harbours.Add(H);
		}
	}
	// (the same order in both games of a multiplayer match)
	Harbours.Sort([](const FVLHarbour& A, const FVLHarbour& B) { return A.Team != B.Team ? A.Team < B.Team : (A.At.X != B.At.X ? A.At.X < B.At.X : A.At.Y < B.At.Y); });
	Berths.SetNum(Harbours.Num());
	// the huts are clicked like a building (AVLKing::PickAt: a Selectable actor; the battle reads the tags again
	// within a second). They are no building of the battle: no Name: or Team: tag
	for (const FVLHarbour& H : Harbours)
	{
		if (AActor* Hut = H.Hut.Get())
		{
			Hut->Tags.AddUnique(TEXT("Selectable"));
			Hut->Tags.AddUnique(HarbourTag);
			TeamCloth(Hut, H.Team);         // (whose harbour it is, at a glance: its anchor banner in its side's colour)
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d, hut %s, pier %s, at %s"), H.Team, *GetNameSafe(H.Hut.Get()), *GetNameSafe(H.Pier.Get()), *H.At.ToCompactString());
	}
	// (and the crane's banner: the side of the harbour nearest it)
	for (AActor* Crane : Cranes)
	{
		const FVLHarbour* Near = nullptr;
		for (const FVLHarbour& H : Harbours)
		{
			if (FVector::Dist2D(H.At, Crane->GetActorLocation()) < (Near ? FVector::Dist2D(Near->At, Crane->GetActorLocation()) : double(HutToPier)))
			{
				Near = &H;
			}
		}
		if (Near)
		{
			TeamCloth(Crane, Near->Team);
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: %d harbour(s) (%d hut(s), %d pier(s)), sea at %s"), Harbours.Num(), Huts.Num(), Piers.Num(), bHaveSeaZ ? *FString::SanitizeFloat(SeaZ) : TEXT("?"));
}

const TArray<FVLHarbour>& UVLHarbours::GetHarbours()
{
	if (!bScanned)
	{
		Scan();
	}
	return Harbours;
}

int32 UVLHarbours::IndexOf(const AActor* Actor)
{
	if (!Actor)
	{
		return INDEX_NONE;
	}
	const TArray<FVLHarbour>& All = GetHarbours();
	return All.IndexOfByPredicate([Actor](const FVLHarbour& H) { return H.Hut.Get() == Actor || H.Pier.Get() == Actor; });
}

int32 UVLHarbours::HarbourOf(int32 Team)
{
	return GetHarbours().IndexOfByPredicate([Team](const FVLHarbour& H) { return H.Team == Team; });
}

// ------------------------------------------------------------------------------------------------ the rules

const TArray<FVLShipOffer>& UVLHarbours::Offers()
{
	// the kinds of ship a harbour sells, in the panel's order (a new kind: one more entry here)
	static const TArray<FVLShipOffer> List = []
	{
		TArray<FVLShipOffer> L;
		FVLShipOffer& Troop = L.AddDefaulted_GetRef();
		Troop.Name = TEXT("Troop Ship");
		Troop.Blurb = TEXT("A war cog: 24 soldiers and the heroes across the water.");
		Troop.Cost.Gold = VLRules::Priced(240);
		Troop.Cost.Food = VLRules::Priced(120);
		Troop.Cap = MaxShips;
		Troop.Kind = 0;
		// THE BUILD TIMES (2026-12-02, the owner: "the boat should have a construction time"), seconds at the harbour
		// before the ship is launched, times vl.Ship.BuildScale: the troop ship 40, the galleon 75, the Hulk 50, the
		// scout boat 25 (each set here, beside its price)
		Troop.BuildSeconds = 40.f;
		// the galleon (VLGalleon.h): a troop ship with guns, 28 aboard, a 4800 hull
		FVLShipOffer& Galleon = L.AddDefaulted_GetRef();
		Galleon.Name = TEXT("Galleon");
		Galleon.Blurb = TEXT("A troop ship with six guns a side: 28 soldiers aboard, a 4800 hull, broadsides at foes in reach.");
		Galleon.Cost = AVLGalleon::Cost();
		Galleon.Cap = MaxShips;
		Galleon.Kind = 1;
		Galleon.BuildSeconds = 75.f;
		// (2026-12-01) the Hulk and the scout boat (VLFleetKinds.h: their rules)
		FVLShipOffer& Hulk = L.AddDefaulted_GetRef();
		Hulk.Name = TEXT("Hulk");
		Hulk.Blurb = TEXT("A broad, slow transport: 48 soldiers and the heroes, off by two gangplanks.");
		Hulk.Cost = AVLTransport::Cost();
		Hulk.Cap = MaxShips;
		Hulk.Kind = 2;
		Hulk.BuildSeconds = 50.f;
		FVLShipOffer& Scout = L.AddDefaulted_GetRef();
		Scout.Name = TEXT("Scout Boat");
		Scout.Blurb = TEXT("A small, quick sloop: 5 aboard. It sees far.");
		Scout.Cost = AVLScoutBoat::Cost();
		Scout.Cap = MaxShips;
		Scout.Kind = 3;
		Scout.BuildSeconds = 25.f;
		return L;
	}();
	return List;
}

FVLCost UVLHarbours::ShipCost(int32 Offer)
{
	return Offers().IsValidIndex(Offer) ? Offers()[Offer].Cost : FVLCost();
}

float UVLHarbours::CancelShare()
{
	return VLBuild::CancelRefund;
}

float UVLHarbours::BuildScale()
{
	return FMath::Max(0.f, CVarShipBuildScale.GetValueOnGameThread());
}

float UVLHarbours::BuildTime(int32 Offer)
{
	return Offers().IsValidIndex(Offer) ? Offers()[Offer].BuildSeconds * BuildScale() : 0.f;
}

FVLCost UVLHarbours::RefundOf(const FVLShipOrder& Order)
{
	if (Order.Frac <= 0.f)
	{
		return Order.Paid;          // (still waiting its turn, or not begun: all of it)
	}
	FVLCost Back;
	Back.Gold = FMath::RoundToInt(Order.Paid.Gold * CancelShare());
	Back.Food = FMath::RoundToInt(Order.Paid.Food * CancelShare());
	return Back;
}

FVLCost UVLHarbours::RepairCost(const AVLTroopShip* Ship)
{
	FVLCost C;
	const float Lacks = Ship ? Ship->GetMaxHealth() - Ship->GetHealth() - Ship->GetMendLeft() : 0.f;     // (a repair under way: paid for)
	if (Lacks >= 1.f)
	{
		C.Gold = FMath::Max(RepairMinGold, FMath::CeilToInt(Lacks * RepairGoldPerHp));
	}
	return C;
}

float UVLHarbours::Reach()
{
	return AVLTroopShip::DockRange;
}

int32 UVLHarbours::CountShips(int32 Team, int32 Offer) const
{
	int32 N = 0;
	const int32 Kind = Offers().IsValidIndex(Offer) ? int32(Offers()[Offer].Kind) : -1;
	if (const UVLFleet* Fleet = UVLFleet::Get(this))
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			N += (S.IsValid() && S->GetTeam() == Team && S->IsAfloat() && (Kind < 0 || S->ShipKind() == Kind)) ? 1 : 0;
		}
	}
	return N;
}

int32 UVLHarbours::CountQueued(int32 Team, int32 Offer, int32 Kind)
{
	PullNetOrders();
	int32 N = 0;
	for (const FVLShipOrder& O : Orders)
	{
		N += (O.Team == Team && (Offer < 0 || O.Offer == Offer) && (Kind < 0 || (Offers().IsValidIndex(O.Offer) && int32(Offers()[O.Offer].Kind) == Kind))) ? 1 : 0;
	}
	return N;
}

void UVLHarbours::GetOrders(int32 Harbour, TArray<FVLShipOrder>& Out)
{
	PullNetOrders();
	Out.Reset();
	for (const FVLShipOrder& O : Orders)
	{
		if (O.Harbour == Harbour)
		{
			Out.Add(O);
		}
	}
}

float UVLHarbours::SecondsLeft(const FVLShipOrder& Order)
{
	if (Order.NetLeft >= 0.f)
	{
		return Order.NetLeft;       // (the joining game: as the host said)
	}
	float Left = 0.f;
	for (const FVLShipOrder& O : Orders)
	{
		if (O.Harbour == Order.Harbour)
		{
			Left += (1.f - FMath::Clamp(O.Frac, 0.f, 1.f)) * BuildTime(O.Offer);
		}
		if (O.Id == Order.Id)
		{
			break;
		}
	}
	return Left;
}

float UVLHarbours::DistanceTo(int32 Harbour, const FVector& P)
{
	if (!GetHarbours().IsValidIndex(Harbour))
	{
		return TNumericLimits<float>::Max();
	}
	const FVLHarbour& H = Harbours[Harbour];
	float Best = TNumericLimits<float>::Max();
	for (const AActor* A : { H.Hut.Get(), H.Pier.Get() })
	{
		if (A)
		{
			const FBox2D B = GroundBox(A);
			Best = FMath::Min(Best, FMath::Sqrt(float(B.ComputeSquaredDistanceToPoint(FVector2D(P)))));
		}
	}
	return Best;
}

bool UVLHarbours::InReach(int32 Harbour, const AVLTroopShip* Ship)
{
	if (Ship && GetHarbours().IsValidIndex(Harbour))
	{
		// (2026-12-02) lying in one of its slips (the outer one lies further from the pier than Reach)
		const UVLFleet* Fleet = UVLFleet::Get(this);
		const int32 Slip = Fleet ? Ship->GetSlip() : INDEX_NONE;
		if (Slip != INDEX_NONE && FVector2D::Distance(Fleet->GetSlips()[Slip].Head, FVector2D(Harbours[Harbour].At)) < BerthRadius)
		{
			return true;
		}
	}
	return Ship && DistanceTo(Harbour, Ship->GetActorLocation()) <= Reach();
}

void UVLHarbours::ShipsInReach(int32 Harbour, TArray<AVLTroopShip*>& Out)
{
	Out.Reset();
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Fleet || !GetHarbours().IsValidIndex(Harbour))
	{
		return;
	}
	const int32 Team = Harbours[Harbour].Team;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		if (AVLTroopShip* Ship = S.Get(); Ship && Ship->GetTeam() == Team && Ship->IsAfloat() && InReach(Harbour, Ship))
		{
			Out.Add(Ship);
		}
	}
	const FVector At = Harbours[Harbour].At;
	Out.Sort([At](const AVLTroopShip& A, const AVLTroopShip& B) { return FVector::DistSquared2D(A.GetActorLocation(), At) < FVector::DistSquared2D(B.GetActorLocation(), At); });
}

bool UVLHarbours::FreeBerth(int32 Harbour, FVector2D& OutLie, float& OutYaw, bool bFresh)
{
	if (!GetHarbours().IsValidIndex(Harbour))
	{
		return false;
	}
	Berths.SetNum(Harbours.Num());
	FBerthMemo& M = Berths[Harbour];
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (bFresh || Now - M.At > 0.5)
	{
		M.At = Now;
		M.bOk = false;
		UVLFleet* Fleet = UVLFleet::Get(this);
		UVLGrid* Grid = UVLGrid::Get(this);
		const float Z = (Fleet && Fleet->GetSeaZ() != 0.f) ? Fleet->GetSeaZ() : SeaZ;
		FVLBerth Berth;
		const FVector2D At(Harbours[Harbour].At);
		const bool bChart = Fleet && Grid && Grid->EnsureBuilt() && (bHaveSeaZ || Fleet->GetSeaZ() != 0.f) && Fleet->EnsureChart(Z);
		// (2026-12-02) a harbour with slips: a ship bought lies in a free one, and with none free off the harbour (never
		// at another berth there, across the slips' mouths)
		if (bChart && Fleet->FindBerth(At, BerthRadius, At, nullptr, Berth) && (Berth.Slip != INDEX_NONE || !Fleet->HasSlipsNear(At, BerthRadius)))
		{
			M.bOk = true;
			M.Lie = Fleet->Snug(Berth);
			M.Yaw = Berth.Yaw;
		}
		else if (bChart)
		{
			// every berth by the pier taken (Sundered Isles' pier has two): it lies off the harbour instead, on open water
			// with room round it and clear of the ships there, its bow out to sea; its gangplank stays in until it docks
			// (from the deep water nearest the pier: the open cell nearest the pier itself may be a pool shut in by the quay)
			FVector2D Deep;
			for (const float WantRoom : { 1250.f, 800.f })
			{
				FVector2D Off;
				if (M.bOk || !Fleet->NearestDeep(At, 2.f * BerthRadius, Deep) || !Fleet->GoalNear(Deep, At, 2.f * BerthRadius, WantRoom, 6000.f, nullptr, Off)
					|| Fleet->ShipIn(Off, VLTroopShipDeck::StemX + 200.f, nullptr))
				{
					continue;
				}
				const float Out = FMath::RadiansToDegrees(FMath::Atan2(Off.Y - At.Y, Off.X - At.X));
				for (const float Turn : { 0.f, 90.f, -90.f, 180.f, 45.f, -45.f })
				{
					if (Fleet->HullAground(Off, Out + Turn) == 0)
					{
						M.bOk = true;
						M.Lie = Off;
						M.Yaw = FRotator::NormalizeAxis(Out + Turn);
						break;
					}
				}
			}
		}
	}
	OutLie = M.Lie;
	OutYaw = M.Yaw;
	return M.bOk;
}

EVLHarbourNo UVLHarbours::CanBuy(int32 Harbour, int32 Team, int32 Offer)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!GetHarbours().IsValidIndex(Harbour))
	{
		return EVLHarbourNo::NoHarbour;
	}
	if (Harbours[Harbour].Team != Team)
	{
		return EVLHarbourNo::NotYours;
	}
	if (!Battle || !Battle->IsPlaying())
	{
		return EVLHarbourNo::NotPlaying;
	}
	if (!Offers().IsValidIndex(Offer))
	{
		return EVLHarbourNo::NoShip;
	}
	// (the ships on order count: being built and waiting, at any of its harbours)
	if (CountShips(Team) + CountQueued(Team) >= MaxShips || CountShips(Team, Offer) + CountQueued(Team, Offer) >= Offers()[Offer].Cap)
	{
		return EVLHarbourNo::Cap;
	}
	int32 Here = 0;
	for (const FVLShipOrder& O : Orders)
	{
		Here += O.Harbour == Harbour ? 1 : 0;
	}
	if (Here >= MaxQueue)
	{
		return EVLHarbourNo::Busy;
	}
	const FVLCost Cost = ShipCost(Offer);
	if (Battle->GetStock(Team, EVLRes::Gold) < Cost.Gold)
	{
		return EVLHarbourNo::Gold;
	}
	if (Battle->GetStock(Team, EVLRes::Food) < Cost.Food)
	{
		return EVLHarbourNo::Food;
	}
	// (2026-12-02: no berth is needed to order one. It is looked for when the ship is built: Launch, which waits for one)
	return EVLHarbourNo::None;
}

EVLHarbourNo UVLHarbours::CanRepair(int32 Harbour, int32 Team, const AVLTroopShip* Ship)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!GetHarbours().IsValidIndex(Harbour))
	{
		return EVLHarbourNo::NoHarbour;
	}
	if (Harbours[Harbour].Team != Team || (Ship && Ship->GetTeam() != Team))
	{
		return EVLHarbourNo::NotYours;
	}
	if (!Battle || !Battle->IsPlaying())
	{
		return EVLHarbourNo::NotPlaying;
	}
	if (!Ship || !Ship->IsAfloat())
	{
		return EVLHarbourNo::NoShip;
	}
	if (Ship->GetHealth() >= Ship->GetMaxHealth() - 0.5f)
	{
		return EVLHarbourNo::NotDamaged;
	}
	if (Ship->GetMaxHealth() - Ship->GetHealth() - Ship->GetMendLeft() < 1.f)
	{
		return EVLHarbourNo::Mending;           // (all it lacks is paid for: it is being mended, TickMending)
	}
	if (!InReach(Harbour, Ship))
	{
		return EVLHarbourNo::OutOfReach;
	}
	if (Battle->GetStock(Team, EVLRes::Gold) < RepairCost(Ship).Gold)
	{
		return EVLHarbourNo::Gold;
	}
	return EVLHarbourNo::None;
}

FString UVLHarbours::Why(EVLHarbourNo No)
{
	switch (No)
	{
	case EVLHarbourNo::NoHarbour: return TEXT("No harbour");
	case EVLHarbourNo::NotYours: return TEXT("Not your harbour");
	case EVLHarbourNo::NotPlaying: return TEXT("The match is not on");
	case EVLHarbourNo::Gold: return TEXT("Not enough gold");
	case EVLHarbourNo::Food: return TEXT("Not enough food");
	case EVLHarbourNo::Cap: return FString::Printf(TEXT("%d ships: the most"), MaxShips);       // (afloat and on order: the tooltip says so)
	case EVLHarbourNo::NoBerth: return TEXT("Berth blocked");
	case EVLHarbourNo::Busy: return TEXT("Harbour busy");
	case EVLHarbourNo::NoShip: return TEXT("No ship");
	case EVLHarbourNo::NotDamaged: return TEXT("Hull whole");
	case EVLHarbourNo::OutOfReach: return TEXT("Bring it to the harbour");
	case EVLHarbourNo::Mending: return TEXT("Being repaired");
	default: return FString();
	}
}

// ------------------------------------------------------------------------------------------------ buying, mending

int32 UVLHarbours::Buy(int32 Harbour, int32 Team, int32 Offer, bool bQuiet)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || Battle->IsNetClient())
	{
		return INDEX_NONE;
	}
	const EVLHarbourNo No = CanBuy(Harbour, Team, Offer);
	if (No != EVLHarbourNo::None)
	{
		const FString Reason = UVLHarbours::Why(No);
		UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d cannot buy a ship (offer %d): %s"), Team, Offer, *Reason);
		if (!bQuiet && Battle->IsHuman(Team))
		{
			if (No == EVLHarbourNo::Gold || No == EVLHarbourNo::Food)
			{
				Battle->TrySpend(Team, ShipCost(Offer));    // (refused: the counter that falls short flashes, an alert says so)
			}
			else
			{
				Battle->PushAlertTo(Team, FString::Printf(TEXT("No ship bought: %s"), *Reason.ToLower()));
				Battle->Play2DTo(Team, TEXT("S_UIError"), 0.5f);
			}
		}
		return INDEX_NONE;
	}
	if (!Battle->TrySpend(Team, ShipCost(Offer), bQuiet))
	{
		return INDEX_NONE;
	}
	// paid now; built at the harbour (TickOrders), one at a time, and launched when done (Launch)
	const bool bFirst = !Orders.ContainsByPredicate([Harbour](const FVLShipOrder& Q) { return Q.Harbour == Harbour; });
	FVLShipOrder& O = Orders.AddDefaulted_GetRef();
	O.Id = NextOrderId++;
	O.Harbour = Harbour;
	O.Team = Team;
	O.Offer = Offer;
	O.Paid = ShipCost(Offer);
	O.bQuiet = bQuiet;
	const FVLShipOrder Made = O;
	const float Left = SecondsLeft(Made);
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d ordered a %s at harbour %d (order %d, %s): %s, ready in %.0f s; %d ship(s) afloat, %d on order"), Team, *Offers()[Offer].Name, Harbour,
		Made.Id, *ShipCostText(Made.Paid), bFirst ? TEXT("built now") : TEXT("queued"), Left, CountShips(Team), CountQueued(Team));
	if (!bQuiet && Battle->IsHuman(Team) && GetHarbours().IsValidIndex(Harbour))
	{
		const FVector At = Harbours[Harbour].At;
		Battle->PushAlertTo(Team, FString::Printf(TEXT("%s ordered: ready in %.0f s"), *Offers()[Offer].Name, Left), EVLAlert::Info, &At);
	}
	TickOrders();           // (vl.Ship.BuildScale 0: launched at once)
	return Made.Id;
}

AVLTroopShip* UVLHarbours::Launch(const FVLShipOrder& Order)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLFleet* Fleet = UVLFleet::Get(this);
	const int32 Harbour = Order.Harbour, Team = Order.Team, Offer = Order.Offer;
	if (!Battle || !Fleet || Battle->IsNetClient() || !GetHarbours().IsValidIndex(Harbour) || !Offers().IsValidIndex(Offer))
	{
		return nullptr;
	}
	FVector2D Lie = FVector2D::ZeroVector;
	float Yaw = 0.f;
	// (the berth looked for afresh: another ship may have come into it since)
	if (!FreeBerth(Harbour, Lie, Yaw, true))
	{
		return nullptr;
	}
	const float Z = Fleet->GetSeaZ() != 0.f ? Fleet->GetSeaZ() : SeaZ;
	if (Offers()[Offer].Kind >= 2)
	{
		// (the Hulk, the scout boat: the berth found there again by the kind's own plan, a broader or a narrower hull
		// alongside the quay and both of the Hulk's entry ports by the ground where they can be; VLFleetKinds.h)
		const FVLShipPlan& KindPlan = VLFleetKinds::PlanOf(Offers()[Offer].Kind);
		FVLBerth Own;
		if (Fleet->FindBerth(Lie, 900.f, Lie, nullptr, Own, &KindPlan))
		{
			Lie = Fleet->Snug(Own, &KindPlan);
			Yaw = Own.Yaw;
		}
	}
	AVLTroopShip* Ship = Fleet->SpawnShip(FVector(Lie.X, Lie.Y, Z), Yaw, Team, Offers()[Offer].Kind);      // (of the offer's kind)
	if (!Ship)
	{
		return nullptr;
	}
	Berths[Harbour].At = -100.0;            // (that berth is taken now)
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d launched %s (%s, order %d) at %.0f %.0f, slip %d (%s paid); %d ship(s) now, %s"), Team, *Ship->GetName(), *Offers()[Offer].Name, Order.Id,
		Lie.X, Lie.Y, Ship->GetSlip(), *ShipCostText(Order.Paid), CountShips(Team), Ship->IsLanded() ? TEXT("landed") : TEXT("off the shore"));
	if (!Order.bQuiet && Battle->IsHuman(Team))
	{
		const FVector At = Ship->GetActorLocation();
		Battle->PushAlertTo(Team, FString::Printf(TEXT("A new %s is launched at the harbour"), *Offers()[Offer].Name.ToLower()), EVLAlert::Good, &At);
	}
	return Ship;
}

bool UVLHarbours::Cancel(int32 Harbour, int32 Team, int32 OrderId, bool bQuiet)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || Battle->IsNetClient())
	{
		return false;
	}
	const int32 i = Orders.IndexOfByPredicate([&](const FVLShipOrder& O) { return O.Id == OrderId && O.Harbour == Harbour && O.Team == Team; });
	if (i == INDEX_NONE)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d cannot cancel order %d at harbour %d: none such"), Team, OrderId, Harbour);
		return false;
	}
	const FVLShipOrder O = Orders[i];
	const FVLCost Back = RefundOf(O);
	Orders.RemoveAt(i);
	Battle->AddStock(Team, EVLRes::Gold, Back.Gold, true);
	Battle->AddStock(Team, EVLRes::Food, Back.Food, true);
	const FString Name = Offers().IsValidIndex(O.Offer) ? Offers()[O.Offer].Name : FString(TEXT("Ship"));
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d cancelled the %s of order %d at harbour %d (%.0f%% built): %s back of %s"), Team, *Name, O.Id, Harbour, O.Frac * 100.f, *ShipCostText(Back),
		*ShipCostText(O.Paid));
	if (!bQuiet && Battle->IsHuman(Team) && GetHarbours().IsValidIndex(Harbour))
	{
		const FVector At = Harbours[Harbour].At;
		Battle->PushAlertTo(Team, FString::Printf(TEXT("%s cancelled: %s back"), *Name, *ShipCostText(Back)), EVLAlert::Info, &At);
	}
	PushNetOrders();
	return true;
}

void UVLHarbours::TickOrders()
{
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!World || !Battle || Battle->IsNetClient())
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const float Dt = LastTick < 0.0 ? 0.f : float(FMath::Clamp(Now - LastTick, 0.0, 1.0));
	LastTick = Now;
	if (Battle->IsPlaying())
	{
		TickMending(Dt);
	}
	if (Orders.Num() == 0 || !Battle->IsPlaying())
	{
		PushNetOrders();
		return;
	}
	// each harbour builds the first of its orders; time left over (a ship finished within this step, or BuildScale 0)
	// goes to the next
	TArray<int32> Busy;
	for (const FVLShipOrder& O : Orders)
	{
		Busy.AddUnique(O.Harbour);
	}
	for (const int32 H : Busy)
	{
		float Budget = Dt;
		for (int32 Guard = 0; Guard < 8; ++Guard)
		{
			const int32 i = Orders.IndexOfByPredicate([H](const FVLShipOrder& O) { return O.Harbour == H; });
			if (i == INDEX_NONE)
			{
				break;
			}
			FVLShipOrder& O = Orders[i];
			const float T = BuildTime(O.Offer);
			if (O.Frac < 1.f)
			{
				if (T <= KINDA_SMALL_NUMBER)
				{
					O.Frac = 1.f;
				}
				else
				{
					const float Need = (1.f - O.Frac) * T;
					const float Used = FMath::Min(Need, Budget);
					O.Frac = Used >= Need ? 1.f : FMath::Min(O.Frac + Used / T, 0.9999f);
					O.Frac = FMath::Max(O.Frac, 0.0001f);     // (begun: a cancel now gives back CancelShare)
					Budget -= Used;
				}
			}
			if (O.Frac < 1.f || Now < O.RetryAt)
			{
				break;
			}
			const FVLShipOrder Done = O;
			if (!Launch(Done))
			{
				// nowhere to put it now (every berth and the water off the harbour taken): tried again in a while
				const int32 k = Orders.IndexOfByPredicate([&Done](const FVLShipOrder& Q) { return Q.Id == Done.Id; });
				if (k != INDEX_NONE)
				{
					if (Orders[k].RetryAt < 0.0)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d's %s (order %d) is built but has nowhere to lie at harbour %d: it waits"), Done.Team, *Offers()[Done.Offer].Name, Done.Id, H);
					}
					Orders[k].RetryAt = Now + 3.0;
				}
				break;
			}
			Orders.RemoveAll([&Done](const FVLShipOrder& Q) { return Q.Id == Done.Id; });
		}
	}
	PushNetOrders();
}

void UVLHarbours::PushNetOrders()
{
	// the host: the queues into the game state for the joining game (only what changed is sent)
	if (!VLNet::IsHost(this))
	{
		return;
	}
	AVLGameState* GS = VLNet::State(this);
	if (!GS)
	{
		return;
	}
	TArray<FVLNetShipBuild> Now;
	for (const FVLShipOrder& O : Orders)
	{
		FVLNetShipBuild& N = Now.AddDefaulted_GetRef();
		N.Id = O.Id;
		N.Harbour = uint8(FMath::Clamp(O.Harbour, 0, 255));
		N.Team = uint8(FMath::Clamp(O.Team, 0, 255));
		N.Offer = uint8(FMath::Clamp(O.Offer, 0, 255));
		N.Frac = uint8(FMath::Clamp(FMath::FloorToInt(O.Frac * 250.f), O.Frac > 0.f ? 1 : 0, 250));
		N.Left = int32(FMath::CeilToInt(SecondsLeft(O)));
	}
	if (Now != GS->ShipBuilds)
	{
		GS->ShipBuilds = MoveTemp(Now);
	}
}

void UVLHarbours::PullNetOrders()
{
	// the joining game: the host's queues as they last came
	if (!VLNet::IsClient(this))
	{
		return;
	}
	const AVLGameState* GS = VLNet::State(this);
	Orders.Reset();
	for (int32 i = 0; GS && i < GS->ShipBuilds.Num(); ++i)
	{
		const FVLNetShipBuild& N = GS->ShipBuilds[i];
		FVLShipOrder& O = Orders.AddDefaulted_GetRef();
		O.Id = N.Id;
		O.Harbour = N.Harbour;
		O.Team = N.Team;
		O.Offer = N.Offer;
		O.Paid = ShipCost(N.Offer);
		O.Frac = N.Frac / 250.f;
		O.NetLeft = float(N.Left);
	}
}

bool UVLHarbours::Repair(int32 Harbour, int32 Team, AVLTroopShip* Ship, bool bQuiet)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || Battle->IsNetClient())
	{
		return false;
	}
	const EVLHarbourNo No = CanRepair(Harbour, Team, Ship);
	if (No != EVLHarbourNo::None)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d cannot repair %s: %s"), Team, *GetNameSafe(Ship), *Why(No));
		if (!bQuiet && Battle->IsHuman(Team))
		{
			if (No == EVLHarbourNo::Gold)
			{
				Battle->TrySpend(Team, RepairCost(Ship));
			}
			else
			{
				Battle->PushAlertTo(Team, FString::Printf(TEXT("No repair: %s"), *Why(No).ToLower()));
				Battle->Play2DTo(Team, TEXT("S_UIError"), 0.5f);
			}
		}
		return false;
	}
	const FVLCost Cost = RepairCost(Ship);
	if (!Battle->TrySpend(Team, Cost, bQuiet))
	{
		return false;
	}
	// (2026-12-10) paid now, mended over time (TickMending): never whole at once, so a ship docked under fire still goes down
	const float Paid = FMath::Max(0.f, Ship->GetMaxHealth() - Ship->Health - Ship->MendLeft);
	Ship->MendLeft += Paid;
	Ship->MendHarbour = Harbour;
	Ship->ForceNetUpdate();
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d repairs %s: hull %.0f, %.0f to mend (%d gold; %.0f a second while not under fire)"), Team, *Ship->GetName(), Ship->Health, Ship->MendLeft,
		Cost.Gold, MendPerSecond);
	if (!bQuiet)
	{
		Battle->PlayAt(TEXT("S_BuildingHit"), Ship->GetActorLocation(), 0.3f, 4500.f, 0.1f);
		const UWorld* World = GetWorld();
		if (World && Battle->IsHuman(Team) && World->GetTimeSeconds() - Ship->GetLastHitTime() < MendCalmSeconds)
		{
			const FVector At = Ship->GetActorLocation();
			Battle->PushAlertTo(Team, TEXT("Repair paid: it starts once the ship is out of the fight"), EVLAlert::Info, &At);
		}
	}
	return true;
}

void UVLHarbours::TickMending(float Dt)
{
	const UWorld* World = GetWorld();
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!World || !Fleet || Dt <= 0.f)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->MendLeft <= 0.f)
		{
			continue;
		}
		if (!Ship->IsAfloat() || Ship->Health >= Ship->GetMaxHealth())
		{
			Ship->MendLeft = 0.f;       // (gone down, or whole by other means: nothing left to mend)
			continue;
		}
		// held under fire (a ship docked in a fight is not mended out of it) and away from its harbour (kept for it)
		if (Now - Ship->GetLastHitTime() < MendCalmSeconds || !GetHarbours().IsValidIndex(Ship->MendHarbour) || Harbours[Ship->MendHarbour].Team != Ship->GetTeam()
			|| !InReach(Ship->MendHarbour, Ship))
		{
			continue;
		}
		const float Step = FMath::Min3(Ship->MendLeft, MendPerSecond * Dt, Ship->GetMaxHealth() - Ship->Health);
		Ship->Health += Step;
		Ship->MendLeft = Ship->Health >= Ship->GetMaxHealth() - 0.5f ? 0.f : Ship->MendLeft - Step;
		if (Ship->MendLeft <= 0.f)
		{
			Ship->MendLeft = 0.f;
			Ship->Health = FMath::Min(Ship->Health, Ship->GetMaxHealth());
			UE_LOG(LogSovereignRealms, Log, TEXT("harbour: %s (team %d) mended: hull %.0f / %.0f"), *Ship->GetName(), Ship->GetTeam(), Ship->Health, Ship->GetMaxHealth());
			Ship->ForceNetUpdate();
		}
	}
}

int32 UVLHarbours::AskerOf(int32 Harbour)
{
	// this game's player; dev mode's control switch: the harbour's own side, if the switch gives it
	const int32 Team = GetHarbours().IsValidIndex(Harbour) ? Harbours[Harbour].Team : UVLBattle::Neutral;
	return UVLBattle::Commands(Team) ? Team : UVLBattle::Mine();
}

void UVLHarbours::AskBuy(int32 Harbour, int32 Offer)
{
	if (VLNet::IsClient(this))
	{
		if (AVLPlayerController* PC = VLNet::LocalController(this); PC && GetHarbours().IsValidIndex(Harbour))
		{
			PC->ServerHarbour(0, uint8(FMath::Clamp(Offer, 0, 255)), Harbours[Harbour].Clickable(), nullptr);
		}
		return;
	}
	Buy(Harbour, AskerOf(Harbour), Offer);
}

void UVLHarbours::AskCancel(int32 Harbour, int32 OrderId)
{
	if (VLNet::IsClient(this))
	{
		if (AVLPlayerController* PC = VLNet::LocalController(this); PC && GetHarbours().IsValidIndex(Harbour))
		{
			PC->ServerHarbour(2, uint8(OrderId & 0xFF), Harbours[Harbour].Clickable(), nullptr);
		}
		return;
	}
	Cancel(Harbour, AskerOf(Harbour), OrderId);
}

void UVLHarbours::AskRepair(int32 Harbour, AVLTroopShip* Ship)
{
	if (VLNet::IsClient(this))
	{
		if (AVLPlayerController* PC = VLNet::LocalController(this); PC && GetHarbours().IsValidIndex(Harbour))
		{
			PC->ServerHarbour(1, 0, Harbours[Harbour].Clickable(), Ship);
		}
		return;
	}
	Repair(Harbour, AskerOf(Harbour), Ship);
}

void UVLHarbours::NetAsk(int32 Team, uint8 Ask, uint8 Offer, AActor* HarbourActor, AVLTroopShip* Ship)
{
	const int32 Harbour = IndexOf(HarbourActor);
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: the joining player (team %d) asks %s at harbour %d (%s)"), Team, Ask == 0 ? TEXT("a new ship") : (Ask == 1 ? TEXT("a repair") : TEXT("a cancel")), Harbour,
		*GetNameSafe(Ship));
	if (Harbour == INDEX_NONE || Harbours[Harbour].Team != Team)
	{
		return;
	}
	if (Ask == 0)
	{
		Buy(Harbour, Team, Offer);
	}
	else if (Ask == 1 && Ship && IsValid(Ship) && Ship->GetTeam() == Team)
	{
		Repair(Harbour, Team, Ship);
	}
	else if (Ask == 2)
	{
		// (the order by its Id's low byte: a harbour has three at most, never two of the same byte)
		if (const FVLShipOrder* O = Orders.FindByPredicate([&](const FVLShipOrder& Q) { return Q.Harbour == Harbour && Q.Team == Team && uint8(Q.Id & 0xFF) == Offer; }))
		{
			Cancel(Harbour, Team, O->Id);
		}
	}
}

void AVLPlayerController::ServerHarbour_Implementation(uint8 Ask, uint8 Offer, AActor* Harbour, AVLTroopShip* Ship)
{
	// (the host: the harbour and the ship must be this player's own: UVLHarbours::NetAsk checks)
	if (UVLHarbours* H = UVLHarbours::Get(this))
	{
		H->NetAsk(VLNet::TeamOf(this), Ask, Offer, Harbour, Ship);
	}
}

bool UVLHarbours::AIRebuy(int32 Team)
{
	const UWorld* World = GetWorld();
	if (!World || (Team != 0 && Team != 1))
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	// (a ship afloat, or a transport on order - being built or waiting: its ferry finds it once it is launched)
	if (CountShips(Team) > 0 || CountQueued(Team, INDEX_NONE, 0) + CountQueued(Team, INDEX_NONE, 2) > 0)
	{
		AINoShipSince[Team] = -1.0;
		return false;
	}
	if (AINoShipSince[Team] < 0.0)
	{
		AINoShipSince[Team] = Now;
	}
	// (a little while after the loss, then every few seconds while it cannot pay or the cap is reached)
	const int32 Harbour = HarbourOf(Team);
	if (Harbour == INDEX_NONE || Now - AINoShipSince[Team] < 20.0 || Now - AILastTry[Team] < 8.0)
	{
		return false;
	}
	AILastTry[Team] = Now;
	if (CanBuy(Harbour, Team) != EVLHarbourNo::None)
	{
		return false;
	}
	const int32 Order = Buy(Harbour, Team, 0, true);        // (the troop ship: what its ferry is)
	if (Order != INDEX_NONE)
	{
		AINoShipSince[Team] = -1.0;
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d ferry: its ship was lost: a new one ordered at its harbour (order %d, %.0f s to build)"), Team, Order, BuildTime(0));
	}
	return Order != INDEX_NONE;
}

void UVLHarbours::SaveOrders(TArray<FVLSavedShipOrder>& Out) const
{
	Out.Reset();
	for (const FVLShipOrder& O : Orders)
	{
		FVLSavedShipOrder& S = Out.AddDefaulted_GetRef();
		S.Harbour = O.Harbour;
		S.Team = O.Team;
		S.Offer = O.Offer;
		S.Frac = O.Frac;
		S.PaidGold = O.Paid.Gold;
		S.PaidFood = O.Paid.Food;
	}
}

void UVLHarbours::RestoreOrders(const TArray<FVLSavedShipOrder>& In)
{
	Orders.Reset();
	const UVLBattle* Battle = UVLBattle::Get(this);
	const TArray<FVLHarbour>& All = GetHarbours();
	for (const FVLSavedShipOrder& S : In)
	{
		// (its harbour by its number, the same map's; else the side's first)
		const int32 Harbour = All.IsValidIndex(S.Harbour) && All[S.Harbour].Team == S.Team ? S.Harbour : HarbourOf(S.Team);
		if (Harbour == INDEX_NONE || !Offers().IsValidIndex(S.Offer))
		{
			continue;
		}
		FVLShipOrder& O = Orders.AddDefaulted_GetRef();
		O.Id = NextOrderId++;
		O.Harbour = Harbour;
		O.Team = S.Team;
		O.Offer = S.Offer;
		O.Frac = FMath::Clamp(S.Frac, 0.f, 1.f);
		O.Paid.Gold = S.PaidGold;
		O.Paid.Food = S.PaidFood;
		O.bQuiet = !(Battle && Battle->IsHuman(S.Team));
	}
	LastTick = -1.0;
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: %d ship(s) on order put back"), Orders.Num());
	PushNetOrders();
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdHarbour(TEXT("vl.Harbour"),
		TEXT("vl.Harbour list | buy [team] (a troop ship ordered) | order <offer 0 troop, 1 galleon, 2 Hulk, 3 scout> [team] | queue (the orders, each harbour's) | cancel [team] (its last order) | repair [team] (the nearest damaged ship in reach) | hurt N [team] (its first ship loses N) | look [team] (the overview over the hut) | click [team] (a left click on the hut, as the player's) | panel (what the panel shows)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLHarbours* H = UVLHarbours::Get(World);
			UVLBattle* Battle = UVLBattle::Get(World);
			const UVLFleet* Fleet = UVLFleet::Get(World);
			if (!H || !Battle)
			{
				return;
			}
			const FString What = Args.Num() > 0 ? Args[0].ToLower() : FString(TEXT("list"));
			const int32 TeamArg = ((What == TEXT("hurt") || What == TEXT("order")) ? Args.Num() > 2 : Args.Num() > 1) ? FCString::Atoi(*Args.Last()) : UVLBattle::Mine();
			const int32 Harbour = H->HarbourOf(TeamArg);
			auto Stock = [Battle](int32 T) { return FString::Printf(TEXT("gold %d food %d"), Battle->GetStock(T, EVLRes::Gold), Battle->GetStock(T, EVLRes::Food)); };
			if (What == TEXT("list") || What == TEXT("panel"))
			{
				const TArray<FVLHarbour>& All = H->GetHarbours();
				for (int32 i = 0; i < All.Num(); ++i)
				{
					const FVLHarbour& Hb = All[i];
					TArray<AVLTroopShip*> Near;
					H->ShipsInReach(i, Near);
					FString Ships;
					for (const AVLTroopShip* S : Near)
					{
						Ships += FString::Printf(TEXT(" %s(%.0f, repair %s)"), *S->GetName(), S->GetHealth(), *H->Why(H->CanRepair(i, Hb.Team, S)));
					}
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour #%d team %d hut %s pier %s at %s: %d ship(s) of the side, buy: %s; in reach:%s; %s"), i, Hb.Team, *GetNameSafe(Hb.Hut.Get()),
						*GetNameSafe(Hb.Pier.Get()), *Hb.At.ToCompactString(), H->CountShips(Hb.Team), H->CanBuy(i, Hb.Team) == EVLHarbourNo::None ? TEXT("yes") : *H->Why(H->CanBuy(i, Hb.Team)),
						Near.Num() ? *Ships : TEXT(" none"), *Stock(Hb.Team));
				}
				if (All.Num() == 0)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour: none on this map"));
				}
				if (What == TEXT("panel"))
				{
					const APlayerController* PC = World->GetFirstPlayerController();
					const AVLKing* King = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
					const AActor* Sel = King ? King->GetSelected() : nullptr;
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour: panel: the selection is %s (harbour %d)"), *GetNameSafe(Sel), H->IndexOf(Sel));
				}
				return;
			}
			if (Harbour == INDEX_NONE)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d has none"), TeamArg);
				return;
			}
			if (What == TEXT("buy") || What == TEXT("order"))
			{
				// (ordered: built at the harbour, then launched: vl.Harbour queue; vl.Ship.BuildScale 0 at once)
				const int32 Offer = What == TEXT("order") && Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0;
				const FString Before = Stock(TeamArg);
				const int32 N0 = H->CountShips(TeamArg), Q0 = H->CountQueued(TeamArg);
				const int32 Order = H->Buy(Harbour, TeamArg, Offer);
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: buy offer %d: %s; ships %d -> %d, on order %d -> %d; %s -> %s"), Offer, Order != INDEX_NONE ? *FString::Printf(TEXT("order %d"), Order) : TEXT("refused"),
					N0, H->CountShips(TeamArg), Q0, H->CountQueued(TeamArg), *Before, *Stock(TeamArg));
			}
			else if (What == TEXT("queue") || What == TEXT("cancel"))
			{
				TArray<FVLShipOrder> Q;
				for (int32 i = 0; i < H->GetHarbours().Num(); ++i)
				{
					H->GetOrders(i, Q);
					for (int32 k = 0; k < Q.Num(); ++k)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("harbour: #%d team %d %s: order %d %s, %.0f%% built, %.0f s left, cancel gives %d gold + %d food"), i, Q[k].Team, k == 0 ? TEXT("building") : TEXT("queued"),
							Q[k].Id, *UVLHarbours::Offers()[Q[k].Offer].Name, Q[k].Frac * 100.f, H->SecondsLeft(Q[k]), UVLHarbours::RefundOf(Q[k]).Gold, UVLHarbours::RefundOf(Q[k]).Food);
					}
				}
				if (What == TEXT("cancel"))
				{
					H->GetOrders(Harbour, Q);
					const FString Before = Stock(TeamArg);
					const bool bDone = Q.Num() > 0 && H->Cancel(Harbour, TeamArg, Q.Last().Id);
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour: cancel: %s; on order %d; %s -> %s"), bDone ? TEXT("done") : TEXT("nothing on order"), H->CountQueued(TeamArg), *Before, *Stock(TeamArg));
				}
			}
			else if (What == TEXT("repair"))
			{
				TArray<AVLTroopShip*> Near;
				H->ShipsInReach(Harbour, Near);
				AVLTroopShip* Ship = nullptr;
				for (AVLTroopShip* S : Near)
				{
					Ship = (!Ship && S->GetHealth() < S->GetMaxHealth()) ? S : Ship;
				}
				const FString Before = Stock(TeamArg);
				const float H0 = Ship ? Ship->GetHealth() : 0.f;
				const bool bDone = H->Repair(Harbour, TeamArg, Ship);
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: repair %s: %s; hull %.0f -> %.0f; %s -> %s"), *GetNameSafe(Ship), bDone ? TEXT("done") : TEXT("refused"), H0, Ship ? Ship->GetHealth() : 0.f, *Before, *Stock(TeamArg));
			}
			else if (What == TEXT("berth") && Fleet)
			{
				// (why a ship can or cannot be bought there: each step of UVLHarbours::FreeBerth)
				UVLFleet* F = UVLFleet::Get(World);
				const FVector2D At(H->GetHarbours()[Harbour].At);
				FVLBerth Berth;
				const bool bBerth = F->FindBerth(At, UVLHarbours::BerthRadius, At, nullptr, Berth);
				FVector2D Deep(0.f, 0.f), Off(0.f, 0.f);
				const bool bDeep = F->NearestDeep(At, 2.f * UVLHarbours::BerthRadius, Deep);
				const bool bOff = bDeep && F->GoalNear(Deep, At, 2.f * UVLHarbours::BerthRadius, 800.f, 6000.f, nullptr, Off);
				FString Ground;
				for (const float Turn : { 0.f, 90.f, -90.f, 180.f })
				{
					Ground += FString::Printf(TEXT(" %d"), F->HullAground(Off, FMath::RadiansToDegrees(FMath::Atan2(Off.Y - At.Y, Off.X - At.X)) + Turn));
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: berth by %.0f %.0f: berth %d (%.0f %.0f); deep %d (%.0f %.0f); off %d (%.0f %.0f), a ship in the way %d, aground at 4 headings:%s; room there %.0f"),
					At.X, At.Y, bBerth, Berth.At.X, Berth.At.Y, bDeep, Deep.X, Deep.Y, bOff, Off.X, Off.Y, F->ShipIn(Off, VLTroopShipDeck::StemX + 200.f, nullptr), *Ground, F->RoomAt(Off));
				// the chart round the pier, 2.5 m a character, north (+Y) up: '#' not water, '~' water too narrow for a
				// ship's middle, '.' open water, 'S' a ship's hull, 'P' the pier's own spot, 'H' the hut
				const FVector2D Hut(H->GetHarbours()[Harbour].Hut.IsValid() ? FVector2D(H->GetHarbours()[Harbour].Hut->GetActorLocation()) : FVector2D(1e9f, 1e9f));
				TArray<AVLTroopShip*> Near;
				H->ShipsInReach(Harbour, Near);
				FVLBerth Own;
				const bool bOwn = Near.Num() > 0 && F->FindBerth(At, UVLHarbours::BerthRadius, At, Near[0], Own);
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: berth: for %s (its own hull not in the way): %d at %.0f %.0f yaw %.0f; the ship lies at %s"), Near.Num() ? *Near[0]->GetName() : TEXT("none"),
					bOwn, Own.At.X, Own.At.Y, Own.Yaw, Near.Num() ? *Near[0]->GetActorLocation().ToCompactString() : TEXT("-"));
				TArray<FBox2D> Fingers, Tees;
				for (TActorIterator<AActor> It(World); It; ++It)
				{
					const UStaticMeshComponent* C = It->FindComponentByClass<UStaticMeshComponent>();
					const FString Mesh = C && C->GetStaticMesh() ? C->GetStaticMesh()->GetName() : FString();
					if (Mesh == TEXT("SM_Port_Pier") || It->ActorHasTag(TEXT("Name:Dock")))
					{
						const FBox B = It->GetComponentsBoundingBox(true);
						(Mesh == TEXT("SM_Port_Pier") ? Fingers : Tees).Add(FBox2D(FVector2D(B.Min), FVector2D(B.Max)));
					}
				}
				for (int32 Row = 20; Row >= -20; --Row)
				{
					FString Line;
					for (int32 Col = -24; Col <= 24; ++Col)
					{
						const FVector2D P = At + FVector2D(Col, Row) * 250.f;
						TCHAR C = !F->IsWater(P) ? TEXT('#') : (F->IsOpen(P) ? TEXT('.') : TEXT('~'));
						C = (C == TEXT('#') && Fingers.ContainsByPredicate([&P](const FBox2D& B) { return B.IsInside(P); })) ? TEXT('F') : C;
						C = (C == TEXT('#') && Tees.ContainsByPredicate([&P](const FBox2D& B) { return B.IsInside(P); })) ? TEXT('T') : C;
						C = F->ShipIn(P, 0.f, nullptr) ? TEXT('S') : C;
						C = FVector2D::Distance(P, At) < 125.f ? TEXT('P') : (FVector2D::Distance(P, Hut) < 125.f ? TEXT('H') : C);
						Line.AppendChar(C);
					}
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour: chart %+03d %s"), Row, *Line);
				}
			}
			else if (What == TEXT("hurt") && Fleet && Args.Num() > 1)
			{
				for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
				{
					if (S.IsValid() && S->GetTeam() == TeamArg && S->IsAfloat())
					{
						const float Done = S->TakeHit(FCString::Atof(*Args[1]), 1 - TeamArg);
						UE_LOG(LogSovereignRealms, Log, TEXT("harbour: hurt %s by %.0f: hull %.0f"), *S->GetName(), Done, S->GetHealth());
						break;
					}
				}
			}
			else if (What == TEXT("look") || What == TEXT("click"))
			{
				APlayerController* PC = World->GetFirstPlayerController();
				AVLKing* King = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
				const AActor* A = H->GetHarbours()[Harbour].Clickable();
				if (!King || !A)
				{
					return;
				}
				FVector Origin, Extent;
				A->GetActorBounds(true, Origin, Extent);
				if (What == TEXT("look"))
				{
					King->LookAt(Origin, 0.3f, TNumericLimits<float>::Max());
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour: the overview over %s at %s"), *A->GetName(), *Origin.ToCompactString());
					return;
				}
				FVector2D P;
				if (!PC->ProjectWorldLocationToScreen(Origin + FVector(0.f, 0.f, Extent.Z * 0.5f), P))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("harbour: click: %s is off the view (vl.Harbour look first)"), *A->GetName());
					return;
				}
				King->ClickAt(P, false);
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: click on %s at %.0f %.0f of the view: %s selected (harbour %d)"), *A->GetName(), P.X, P.Y, *GetNameSafe(King->GetSelected()),
					H->IndexOf(King->GetSelected()));
			}
		}));
}
