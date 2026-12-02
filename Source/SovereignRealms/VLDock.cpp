// The harbour: where a side buys new troop ships and mends its damaged ones (UVLHarbours, VLDock.h). Its panel:
// AVLHUD::DrawHarbourPanel (VLTroopShipHUD.cpp). The joining player's asks: AVLPlayerController::ServerHarbour (here).
#include "VLDock.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLFleetKinds.h"
#include "VLGalleon.h"
#include "VLGameMode.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLPlayerController.h"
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
		// the galleon (VLGalleon.h): a troop ship with guns, 28 aboard, a 4800 hull
		FVLShipOffer& Galleon = L.AddDefaulted_GetRef();
		Galleon.Name = TEXT("Galleon");
		Galleon.Blurb = TEXT("A troop ship with six guns a side: 28 soldiers aboard, a 4800 hull, broadsides at foes in reach.");
		Galleon.Cost = AVLGalleon::Cost();
		Galleon.Cap = MaxShips;
		Galleon.Kind = 1;
		// (2026-12-01) the Hulk and the scout boat (VLFleetKinds.h: their rules)
		FVLShipOffer& Hulk = L.AddDefaulted_GetRef();
		Hulk.Name = TEXT("Hulk");
		Hulk.Blurb = TEXT("A broad, slow transport: 48 soldiers and the heroes, off by two gangplanks.");
		Hulk.Cost = AVLTransport::Cost();
		Hulk.Cap = MaxShips;
		Hulk.Kind = 2;
		FVLShipOffer& Scout = L.AddDefaulted_GetRef();
		Scout.Name = TEXT("Scout Boat");
		Scout.Blurb = TEXT("A small, quick sloop: 5 aboard. It sees far.");
		Scout.Cost = AVLScoutBoat::Cost();
		Scout.Cap = MaxShips;
		Scout.Kind = 3;
		return L;
	}();
	return List;
}

FVLCost UVLHarbours::ShipCost(int32 Offer)
{
	return Offers().IsValidIndex(Offer) ? Offers()[Offer].Cost : FVLCost();
}

FVLCost UVLHarbours::RepairCost(const AVLTroopShip* Ship)
{
	FVLCost C;
	const float Lacks = Ship ? Ship->GetMaxHealth() - Ship->GetHealth() : 0.f;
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
	if (CountShips(Team) >= MaxShips || CountShips(Team, Offer) >= Offers()[Offer].Cap)
	{
		return EVLHarbourNo::Cap;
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
	// (the joining game has no chart of the water of its own: the host looks for the berth)
	if (!Battle->IsNetClient())
	{
		FVector2D Lie = FVector2D::ZeroVector;
		float Yaw = 0.f;
		if (!FreeBerth(Harbour, Lie, Yaw, false))
		{
			return EVLHarbourNo::NoBerth;
		}
	}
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
	case EVLHarbourNo::Cap: return FString::Printf(TEXT("%d ships: the most"), MaxShips);
	case EVLHarbourNo::NoBerth: return TEXT("Berth blocked");
	case EVLHarbourNo::NoShip: return TEXT("No ship");
	case EVLHarbourNo::NotDamaged: return TEXT("Hull whole");
	case EVLHarbourNo::OutOfReach: return TEXT("Bring it to the harbour");
	default: return FString();
	}
}

// ------------------------------------------------------------------------------------------------ buying, mending

AVLTroopShip* UVLHarbours::Buy(int32 Harbour, int32 Team, int32 Offer, bool bQuiet)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Battle || !Fleet || Battle->IsNetClient())
	{
		return nullptr;
	}
	const EVLHarbourNo No = CanBuy(Harbour, Team, Offer);
	FVector2D Lie = FVector2D::ZeroVector;
	float Yaw = 0.f;
	// (the berth looked for again now: another ship may have come into it since the panel last looked)
	const bool bBerth = No == EVLHarbourNo::None && FreeBerth(Harbour, Lie, Yaw, true);
	if (No != EVLHarbourNo::None || !bBerth)
	{
		const FString Reason = UVLHarbours::Why(bBerth || No != EVLHarbourNo::None ? No : EVLHarbourNo::NoBerth);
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
		return nullptr;
	}
	if (!Battle->TrySpend(Team, ShipCost(Offer), bQuiet))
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
		Battle->AddStock(Team, EVLRes::Gold, ShipCost(Offer).Gold, true);      // (given back)
		Battle->AddStock(Team, EVLRes::Food, ShipCost(Offer).Food, true);
		return nullptr;
	}
	Berths[Harbour].At = -100.0;            // (that berth is taken now)
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d bought %s (%s) at %.0f %.0f (%d gold + %d food); %d ship(s) now, %s"), Team, *Ship->GetName(), *Offers()[Offer].Name, Lie.X, Lie.Y,
		ShipCost(Offer).Gold, ShipCost(Offer).Food, CountShips(Team), Ship->IsLanded() ? TEXT("landed") : TEXT("off the shore"));
	if (!bQuiet)
	{
		const FVector At = Ship->GetActorLocation();
		Battle->PushAlertTo(Team, FString::Printf(TEXT("A new %s lies at the harbour"), *Offers()[Offer].Name.ToLower()), EVLAlert::Good, &At);
	}
	return Ship;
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
	const float Before = Ship->Health;
	Ship->Health = Ship->GetMaxHealth();          // (at once; Health replicates)
	Ship->ForceNetUpdate();
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: team %d repaired %s %.0f -> %.0f (%d gold)"), Team, *Ship->GetName(), Before, Ship->Health, Cost.Gold);
	if (!bQuiet)
	{
		Battle->PlayAt(TEXT("S_BuildingHit"), Ship->GetActorLocation(), 0.3f, 4500.f, 0.1f);
	}
	return true;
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
	Buy(Harbour, UVLBattle::Mine(), Offer);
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
	Repair(Harbour, UVLBattle::Mine(), Ship);
}

void UVLHarbours::NetAsk(int32 Team, uint8 Ask, uint8 Offer, AActor* HarbourActor, AVLTroopShip* Ship)
{
	const int32 Harbour = IndexOf(HarbourActor);
	UE_LOG(LogSovereignRealms, Log, TEXT("harbour: the joining player (team %d) asks %s at harbour %d (%s)"), Team, Ask == 0 ? TEXT("a new ship") : TEXT("a repair"), Harbour, *GetNameSafe(Ship));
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
}

void AVLPlayerController::ServerHarbour_Implementation(uint8 Ask, uint8 Offer, AActor* Harbour, AVLTroopShip* Ship)
{
	// (the host: the harbour and the ship must be this player's own: UVLHarbours::NetAsk checks)
	if (UVLHarbours* H = UVLHarbours::Get(this))
	{
		H->NetAsk(VLNet::TeamOf(this), Ask, Offer, Harbour, Ship);
	}
}

AVLTroopShip* UVLHarbours::AIRebuy(int32 Team)
{
	const UWorld* World = GetWorld();
	if (!World || (Team != 0 && Team != 1))
	{
		return nullptr;
	}
	const double Now = World->GetTimeSeconds();
	if (CountShips(Team) > 0)
	{
		AINoShipSince[Team] = -1.0;
		return nullptr;
	}
	if (AINoShipSince[Team] < 0.0)
	{
		AINoShipSince[Team] = Now;
	}
	// (a little while after the loss, then every few seconds while it cannot pay or the berth is taken)
	const int32 Harbour = HarbourOf(Team);
	if (Harbour == INDEX_NONE || Now - AINoShipSince[Team] < 20.0 || Now - AILastTry[Team] < 8.0)
	{
		return nullptr;
	}
	AILastTry[Team] = Now;
	if (CanBuy(Harbour, Team) != EVLHarbourNo::None)
	{
		return nullptr;
	}
	AVLTroopShip* Ship = Buy(Harbour, Team, 0, true);        // (the troop ship: what its ferry is)
	if (Ship)
	{
		AINoShipSince[Team] = -1.0;
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d ferry: its ship was lost: a new one bought at its harbour (%s)"), Team, *Ship->GetName());
	}
	return Ship;
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdHarbour(TEXT("vl.Harbour"),
		TEXT("vl.Harbour list | buy [team] | repair [team] (the nearest damaged ship in reach) | hurt N [team] (its first ship loses N) | look [team] (the overview over the hut) | click [team] (a left click on the hut, as the player's) | panel (what the panel shows)"),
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
			const int32 TeamArg = (What == TEXT("hurt") ? Args.Num() > 2 : Args.Num() > 1) ? FCString::Atoi(*Args.Last()) : UVLBattle::Mine();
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
			if (What == TEXT("buy"))
			{
				const FString Before = Stock(TeamArg);
				const int32 N0 = H->CountShips(TeamArg);
				const AVLTroopShip* Ship = H->Buy(Harbour, TeamArg);
				UE_LOG(LogSovereignRealms, Log, TEXT("harbour: buy: %s; ships %d -> %d; %s -> %s"), Ship ? *Ship->GetName() : TEXT("refused"), N0, H->CountShips(TeamArg), *Before, *Stock(TeamArg));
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
