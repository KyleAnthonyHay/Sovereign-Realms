#include "VLTroopShip.h"
#include "VLNet.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCameraGround.h"
#include "VLCommand.h"
#include "VLDock.h"
#include "VLFleetKinds.h"
#include "VLFog.h"
#include "VLGalleon.h"
#include "VLGameMode.h"
#include "VLHUD.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLPlayerController.h"
#include "VLTroopShipDeck.inl"

#include "Algo/Reverse.h"
#include "Async/ParallelFor.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"

namespace
{
	namespace Deck = VLTroopShipDeck;

	constexpr float PlankWalk = 340.f;          // cm a second on the gangplank and the deck (a walk)
	constexpr float PlankDropSeconds = 0.3f;    // the gangplank dropping out as it docks
	constexpr float BoardNear = 380.f;          // a unit this near the gangplank's foot goes up it
	constexpr float BoardEvery = 0.3f;          // seconds between two units setting foot on it
	constexpr float ChartMargin = 3000.f;       // the chart reaches this far beyond the ground's bounds
	constexpr float SideGap = 55.f;             // the water kept between the hull and a quay it lies alongside
	constexpr float MaxSlide = 900.f;           // the furthest it comes sideways to lie alongside
	constexpr float AsternSpeed = 320.f;        // (2026-11-30) cm a second going astern (out of a slip too narrow to turn in; 250 before 2026-12-01)
	constexpr float LaneOffset = 2.f * Deck::HalfBeam + 450.f;  // (2026-11-30) how far off its way it keeps, passing another ship
	constexpr float LandDown = 190.f, LandUp = 120.f;   // ground this far under / over the entry port's sill takes the gangplank

	FVector2D Dir2D(float YawDeg)
	{
		const float R = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(R), FMath::Sin(R));
	}

	/** To the player of that side (multiplayer: the joining player's go to its game). */
	void Alert(const UObject* Context, const FString& Text, const FVector& At, int32 Team = 0)
	{
		if (UVLBattle* Battle = UVLBattle::Get(Context))
		{
			Battle->PushAlertTo(Team, Text, EVLAlert::Info, &At);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s"), *Text);
	}

	/** Is that side a player's (this game's, or the joining player's on the host), not the enemy commander's? */
	bool Human(const UObject* Context, int32 Team)
	{
		const UVLBattle* Battle = UVLBattle::Get(Context);
		return Team == UVLBattle::Mine() || (Battle && Battle->IsHuman(Team));
	}

	/** (2026-12-01) Has the actor a mesh that blocks (a solid piece of a harbour's dressing: its finger piers)? */
	bool SolidMesh(const AActor* A)
	{
		TInlineComponentArray<UStaticMeshComponent*> Comps(A);
		return Comps.ContainsByPredicate([](const UStaticMeshComponent* C) { return C->GetStaticMesh() && C->IsCollisionEnabled(); });
	}

	/** Does a vertical ray through the water at P meet nothing down to a ship's draught? */
	bool ClearWater(const UWorld* World, const FVector2D& P, float SeaZ, const FCollisionQueryParams& Params)
	{
		return !World->LineTraceTestByChannel(FVector(P.X, P.Y, SeaZ + 2200.f), FVector(P.X, P.Y, SeaZ - Deck::Draught - 40.f), ECC_Visibility, Params);
	}

	TAutoConsoleVariable<int32> CVarShipLog(TEXT("vl.Ship.Log"), 0,
		TEXT("1: a line for each order a ship carries out (time, way sailed, stuck, aground, overlap with other ships); 2: and where it is twice a second (Tools/ship_move_probe.py)"));

	/** cm between two segments on the water (0: they cross). */
	float SegGap(const FVector2D& A0, const FVector2D& A1, const FVector2D& B0, const FVector2D& B1)
	{
		auto Cross = [](const FVector2D& U, const FVector2D& V) { return U.X * V.Y - U.Y * V.X; };
		const FVector2D DA = A1 - A0, DB = B1 - B0;
		const float D1 = Cross(DA, B0 - A0), D2 = Cross(DA, B1 - A0), D3 = Cross(DB, A0 - B0), D4 = Cross(DB, A1 - B0);
		if (((D1 > 0.f) != (D2 > 0.f)) && ((D3 > 0.f) != (D4 > 0.f)))
		{
			return 0.f;
		}
		auto PtSeg = [](const FVector2D& P, const FVector2D& S0, const FVector2D& S1)
		{
			const FVector2D D = S1 - S0;
			const float T = D.SizeSquared() > 1.f ? FMath::Clamp(FVector2D::DotProduct(P - S0, D) / D.SizeSquared(), 0.f, 1.f) : 0.f;
			return FVector2D::Distance(P, S0 + D * T);
		};
		return FMath::Min(FMath::Min(PtSeg(A0, B0, B1), PtSeg(A1, B0, B1)), FMath::Min(PtSeg(B0, A0, A1), PtSeg(B1, A0, A1)));
	}

	/** (2026-11-30) cm between two hulls lying so (each a capsule along its keel, as wide as its beam; < 0: they overlap). */
	float HullGap(const FVector2D& PA, float YawA, const FVLShipPlan& A, const FVector2D& PB, float YawB, const FVLShipPlan& B)
	{
		// (2026-12-01: each hull by its own plan, a scout boat beside a Hulk)
		const FVector2D FA = Dir2D(YawA), FB = Dir2D(YawB);
		return SegGap(PA + FA * (A.SternX + A.HalfBeam), PA + FA * (A.StemX - A.HalfBeam), PB + FB * (B.SternX + B.HalfBeam), PB + FB * (B.StemX - B.HalfBeam)) - A.HalfBeam - B.HalfBeam;
	}

	/** Do two hulls overlap (their outlines on the water)? OutGap: about how far apart their sides are (0 overlapping). */
	bool HullsOverlap(const AVLTroopShip* A, const AVLTroopShip* B, float& OutGap)
	{
		OutGap = 1e9f;
		bool bIn = false;
		for (const AVLTroopShip* S : { A, B })
		{
			const AVLTroopShip* O = S == A ? B : A;
			const FTransform& Xf = S->GetActorTransform();
			const FVLShipPlan& Q = S->Plan();       // (each hull by its own plan)
			for (const FVector2D& L : { FVector2D(Q.StemX, 0.f), FVector2D(Q.StemX * 0.6f, Q.HalfBeam), FVector2D(Q.StemX * 0.6f, -Q.HalfBeam), FVector2D(0.f, Q.HalfBeam),
					FVector2D(0.f, -Q.HalfBeam), FVector2D(Q.SternX, Q.HalfBeam), FVector2D(Q.SternX, -Q.HalfBeam), FVector2D(Q.SternX * 0.5f, Q.HalfBeam), FVector2D(Q.SternX * 0.5f, -Q.HalfBeam) })
			{
				const float D = O->HullDistance(Xf.TransformPosition(FVector(L.X, L.Y, 0.f)));
				OutGap = FMath::Min(OutGap, D);
				bIn = bIn || D <= 0.f;
			}
		}
		return bIn;
	}

	FCollisionQueryParams ChartParams(const UWorld* World)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VLFleet), true);
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->IsA<APawn>() || It->IsA<AVLTroopShip>() || UVLGrid::IsUnseen(*It) || It->ActorHasTag(TEXT("Moored")))
			{
				Params.AddIgnoredActor(*It);
			}
		}
		return Params;
	}
}

// ================================================================================================ the ship

AVLTroopShip::AVLTroopShip()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
	Hull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Root);
	Hull->SetMobility(EComponentMobility::Movable);
	Hull->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Hull->SetCanEverAffectNavigation(false);
	Plank = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Gangplank"));
	Plank->SetupAttachment(Root);
	Plank->SetMobility(EComponentMobility::Movable);
	Plank->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Plank->SetCanEverAffectNavigation(false);
	Plank->SetVisibility(false);
	// multiplayer (VLNet.h): the host's ship and who is aboard replicate; always relevant (there are a few, and the
	// minimap shows them). None of this does anything in a single-player game.
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(20.f);
	for (const FVector& P : Deck::Main) { Places.Add({ P, 0 }); }
	for (const FVector& P : Deck::Fore) { Places.Add({ P, 1 }); }
	for (const FVector& P : Deck::Stern) { Places.Add({ P, 2 }); }
}

void AVLTroopShip::BeginPlay()
{
	Super::BeginPlay();
	if (UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, HullMeshPath(), nullptr, LOAD_NoWarn | LOAD_Quiet))       // (by kind: the galleon's is SM_Galleon)
	{
		Hull->SetStaticMesh(M);
	}
	else
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("ship: %s is not imported"), HullMeshPath());
	}
	if (UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Voxel/Meshes/SM_TroopShip_Gangplank.SM_TroopShip_Gangplank"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Plank->SetStaticMesh(M);
	}
	SeaZ = GetActorLocation().Z;
	BobClock = FMath::Fmod(float(GetUniqueID() % 97) * 0.37f, 6.f);
	SetTeam(Team);
	if (!HasAuthority())
	{
		// the joining game's copy of one of the host's ships: one of this level's fleet here too (the minimap, the
		// fog, the pointer, the panel)
		if (UVLFleet* Fleet = UVLFleet::Get(this))
		{
			Fleet->AddShip(this);
		}
	}
	NetLastAt = GetActorLocation();
}

void AVLTroopShip::SetTeam(int32 InTeam)
{
	Team = InTeam;
	if (HasAuthority() && GetNetMode() == NM_ListenServer)
	{
		NetPush(0.f);           // (whose it is goes with it from the first)
	}
	// (its name for the panel and vl.Select; it is no building: nothing with a Team or a Selectable tag)
	Tags.RemoveAll([](const FName& T) { return T.ToString().StartsWith(TEXT("Name:")); });
	Tags.Add(FName(*FString::Printf(TEXT("Name:%s%s"), Team == UVLBattle::Enemy ? TEXT("Enemy ") : TEXT(""), KindName())));      // ("Troop Ship", "Galleon")
	// (2026-12-02, a ship captured: CaptureBy, VLTroopShipBoarding.cpp; the joining game: OnRep_NetState) no longer this
	// game's player's: out of his selection; his now: shown, whatever the fog of war hid while it was the foe's
	if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (AVLKing* King = Cast<AVLKing>(PC->GetPawn()); King && King->GetSelected() == this && !UVLBattle::Commands(Team))
		{
			King->SetSelected(nullptr);
		}
	}
	if (UVLBattle::Sees(Team) && IsHidden() && IsAfloat())
	{
		SetActorHiddenInGame(false);
	}
	UStaticMesh* M = Hull ? Hull->GetStaticMesh() : nullptr;
	if (!M)
	{
		return;
	}
	// the enemy's cloth is red (MI_Vox_cloth_Enemy, as the level builder gives its buildings and its moored ship)
	UMaterialInterface* Red = Team == UVLBattle::Enemy ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/Materials/MI_Vox_cloth_Enemy.MI_Vox_cloth_Enemy"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	const TArray<FName> Slots = Hull->GetMaterialSlotNames();
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const bool bCloth = Slots[i].ToString().Contains(TEXT("cloth"));
		Hull->SetMaterial(i, bCloth && Red ? Red : M->GetMaterial(i));
	}
}

const FVLShipPlan& AVLTroopShip::TroopShipPlan()
{
	static const FVLShipPlan P = []()
	{
		FVLShipPlan Q;
		Q.SternX = Deck::SternX; Q.StemX = Deck::StemX; Q.HalfBeam = Deck::HalfBeam; Q.Draught = Deck::Draught; Q.RailZ = Deck::RailZ; Q.MastZ = Deck::MastZ;
		Q.GateX = Deck::GateX; Q.GateY = Deck::GateY; Q.GateZ = Deck::GateZ;
		Q.TopZ = 520.f;
		Q.SailMin = FVector(-60.f, -480.f, 520.f);
		Q.SailMax = FVector(260.f, 480.f, Deck::MastZ);
		return Q;
	}();
	return P;
}

float AVLTroopShip::PlankGateX(int32 Index) const
{
	const FVLShipPlan& P = Plan();
	// (the first gangplank is at the after port unless only the fore one reached the ground)
	return P.bTwoGates && ((Index == 1) != (LandGate == 1)) ? P.Gate2X : P.GateX;
}

int32 AVLTroopShip::PlankOfPlace(int32 Place) const
{
	if (!bLand2 || !Places.IsValidIndex(Place))
	{
		return 0;
	}
	const float X = Places[Place].Local.X;
	return FMath::Abs(X - PlankGateX(1)) < FMath::Abs(X - PlankGateX(0)) ? 1 : 0;
}

int32 AVLTroopShip::Capacity()
{
	return UE_ARRAY_COUNT(Deck::Main) + UE_ARRAY_COUNT(Deck::Fore);
}

AVLTroopShip* AVLTroopShip::Of(const AVLKing* Unit)
{
	return Unit ? Cast<AVLTroopShip>(Unit->GarrisonIn.Get()) : nullptr;
}

bool AVLTroopShip::IsHero(const AVLKing* Unit) const
{
	return Unit && (!Unit->IsTroop() || Unit->IsJonathan());
}

int32 AVLTroopShip::PlaceOf(const AVLKing* Unit) const
{
	return Places.IndexOfByPredicate([Unit](const FPlace& P) { return P.Unit.Get() == Unit; });
}

int32 AVLTroopShip::FreePlace(const AVLKing* Unit) const
{
	// the heroes on the stern castle; archers on the forecastle first, soldiers on the main deck first
	const bool bHero = IsHero(Unit) && !bHeroesAsTroops;        // (the scout boat: a hero takes a soldier's place)
	if (Unit && Unit->IsSiege())
	{
		return INDEX_NONE;          // (a catapult: no deck takes it)
	}
	const uint8 Order[2] = { uint8(Unit->IsRanged() ? 1 : 0), uint8(Unit->IsRanged() ? 0 : 1) };
	for (int32 Pass = 0; Pass < (bHero ? 1 : 2); ++Pass)
	{
		const uint8 Kind = bHero ? 2 : Order[Pass];
		for (int32 i = 0; i < Places.Num(); ++i)
		{
			if (Places[i].Kind == Kind && !Places[i].Unit.IsValid())
			{
				return i;
			}
		}
	}
	return INDEX_NONE;
}

FVector AVLTroopShip::PlaceWorld(int32 Place) const
{
	return Hull->GetComponentTransform().TransformPosition(Places[Place].Local);
}

FVector AVLTroopShip::GateWorld(int32 Side) const
{
	return GetActorTransform().TransformPosition(FVector(Plan().GateX, Side * Plan().GateY, Plan().GateZ));
}

void AVLTroopShip::GetAboard(TArray<AVLKing*>& Out) const
{
	Out.Reset();
	for (const FPlace& P : Places)
	{
		if (P.bAboard && P.Unit.IsValid())
		{
			Out.Add(P.Unit.Get());
		}
	}
}

int32 AVLTroopShip::NumAboard() const
{
	int32 N = 0;
	for (const FPlace& P : Places)
	{
		N += (P.bAboard && P.Unit.IsValid()) ? 1 : 0;
	}
	return N;
}

int32 AVLTroopShip::NumComing() const
{
	int32 N = 0;
	for (const FPlace& P : Places)
	{
		N += (!P.bAboard && P.Unit.IsValid()) ? 1 : 0;
	}
	return N;
}

void AVLTroopShip::Seat(AVLKing* Unit, int32 Place)
{
	FPlace& P = Places[Place];
	P.Unit = Unit;
	P.bAboard = true;
	Unit->StopOrder();
	Unit->ClearQueue();
	Unit->PendingGarrison = nullptr;
	Unit->GarrisonIn = this;
	// (the deck has no collision: it stands where the ship puts it, in the ship's frame: VLTroopShipDeckFrame.cpp)
	DeckPut(Unit, P.Local, 0.f);
}

void AVLTroopShip::Release(AVLKing* Unit, const FVector& Feet, float Yaw)
{
	// out of the deck frame (VLTroopShipDeckFrame.cpp): no longer a rider, nor ticking after the ship
	Riders.RemoveAll([Unit](const FRider& R) { return R.Unit.Get() == Unit || !R.Unit.IsValid(); });
	Unit->RemoveTickPrerequisiteActor(this);
	Unit->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	Unit->GarrisonIn = nullptr;
	Unit->GetCharacterMovement()->SetComponentTickEnabled(true);
	DeckCameraLet(Unit);
	const float Half = Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Unit->SetActorLocationAndRotation(Feet + FVector(0.f, 0.f, Half + 4.f), FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	Unit->SetActorScale3D(FVector::OneVector);
	UCharacterMovementComponent* Move = Unit->GetCharacterMovement();
	Move->SetMovementMode(MOVE_Walking);
	Move->StopMovementImmediately();
	Move->bForceNextFloorCheck = true;
	Unit->SetMovementAwake(true);
}

bool AVLTroopShip::PutAboard(AVLKing* Unit)
{
	if (!Unit || Unit->IsDead() || PlaceOf(Unit) != INDEX_NONE || Of(Unit))
	{
		return false;
	}
	const int32 Place = FreePlace(Unit);
	if (Place == INDEX_NONE)
	{
		return false;
	}
	if (UVLCommand* Command = UVLCommand::Get(this))
	{
		Command->OrderStop({ Unit });
	}
	Seat(Unit, Place);
	return true;
}

int32 AVLTroopShip::OrderBoard(const TArray<AVLKing*>& Units, bool bRun)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return 0;
	}
	if (!bLanded || IsSailing())
	{
		if (Units.Num() > 0 && Units[0] && Units[0]->Team == Team && Human(this, Team))
		{
			Alert(this, IsSailing() ? TEXT("The ship is under way: nobody boards it") : TEXT("The ship lies off the shore: bring it to a quay or a shore to board it"), GetActorLocation(), Team);
		}
		return 0;
	}
	if (NetSend(EVLNetShipAsk::Board, Units, FVector::ZeroVector, bRun))
	{
		return Units.Num();         // (the joining game: the host sends them aboard)
	}
	TArray<AVLKing*> Going;
	int32 Left = 0;
	for (AVLKing* U : Units)
	{
		if (!U || U->IsDead() || U->Team != Team || U->bTowerGuard || U->bAmbient || Of(U) || PlaceOf(U) != INDEX_NONE)
		{
			continue;
		}
		const int32 Place = FreePlace(U);
		if (Place == INDEX_NONE || (Hands.Num() > 0 && Places[Place].Kind != 2 && StormRoom() <= 0))      // (deck hands on it take room too: 2026-12-02)
		{
			++Left;
			continue;
		}
		Places[Place].Unit = U;
		Places[Place].bAboard = false;
		Going.Add(U);
	}
	if (Going.Num() > 0)
	{
		// (two gangplanks: each to the one its place is nearer)
		TArray<AVLKing*> Second;
		if (bLand2)
		{
			for (int32 i = Going.Num() - 1; i >= 0; --i)
			{
				if (PlankOfPlace(PlaceOf(Going[i])) == 1)
				{
					Second.Add(Going[i]);
					Going.RemoveAtSwap(i);
				}
			}
		}
		if (Going.Num() > 0)
		{
			Command->OrderMove(Going, LandPoint, bRun, EVLFormation::Column);
		}
		if (Second.Num() > 0)
		{
			Command->OrderMove(Second, LandPoint2, bRun, EVLFormation::Column);
		}
		Going.Append(Second);
		for (AVLKing* U : Going)
		{
			U->PendingGarrison = this;      // (OrderMove ends whatever it was walking to: this is its errand now)
		}
	}
	if (Left > 0 && Human(this, Team))
	{
		Alert(this, FString::Printf(TEXT("The ship is full: %d stay ashore"), Left), GetActorLocation(), Team);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d unit(s) ordered aboard %s (%d aboard, %d coming, %d left ashore)"), Going.Num(), *GetName(), NumAboard(), NumComing(), Left);
	return Going.Num();
}

int32 AVLTroopShip::Unload(const FVector* To)
{
	if (!bLanded || IsSailing())
	{
		if (Human(this, Team))
		{
			Alert(this, TEXT("The ship lies off the shore: bring it to a quay or a shore to land"), GetActorLocation(), Team);
		}
		return 0;
	}
	if (NetSend(EVLNetShipAsk::Unload, TArray<AVLKing*>(), To ? *To : FVector::ZeroVector, To != nullptr))
	{
		return NumAboard();         // (the joining game: the host lands them; bFlag: there is a spot)
	}
	TArray<AVLKing*> Units;
	for (const FPlace& P : Places)
	{
		AVLKing* U = P.Unit.Get();
		if (P.bAboard && U && U->IsAlive() && !IsRider(U) && !Walks.ContainsByPredicate([U](const FWalk& W) { return W.Unit.Get() == U; }))
		{
			Units.Add(U);       // (not the one its player walks on the deck: he goes ashore by himself)
		}
	}
	if (Units.Num() == 0)
	{
		return 0;
	}
	// (2026-12-01, the owner: "they all left at one spot and overlapped") each to a place of its own of a formation
	// at the spot (or a block beyond the gangplank), the furthest places first so nobody walks through those formed
	// up; each steps off the gangplank onto one of three spots side by side, and only once it is clear
	FVector Goal;
	TArray<FVector> Spots;
	PlanLanding(Units, To, Goal, Spots);
	TArray<int32> Order;
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		Order.Add(i);
	}
	Order.Sort([&Spots, this](int32 A, int32 B) { return FVector::DistSquared2D(Spots[A], LandPoint) > FVector::DistSquared2D(Spots[B], LandPoint); });
	if (Landing.Num() == 0)
	{
		LandingT = 0.f;
		LandingClear = -1.f;
		LandingOverlap = 0.f;
		LandingNudges = 0;
	}
	LandingGoal = Goal;
	int32 Turn[2] = { 0, 0 };          // (2026-12-01: two gangplanks, each its own file down it: twice as fast)
	for (int32 k = 0; k < Order.Num(); ++k)
	{
		const int32 i = Order[k];
		FWalk W;
		W.Unit = Units[i];
		W.Place = PlaceOf(Units[i]);
		W.bOff = true;
		W.Plank = uint8(PlankOfPlace(W.Place));
		if (bLand2 && FMath::Abs(Turn[0] - Turn[1]) > 2)
		{
			W.Plank = uint8(Turn[0] > Turn[1] ? 1 : 0);        // (one deck emptier than the other: the shorter file)
		}
		const int32 Mine = Turn[W.Plank]++;
		W.Delay = Mine * BoardEvery;
		W.Shore = StepOff(Mine, W.Plank);
		W.Muster = Spots[i];
		Walks.Add(W);
		Landing.RemoveAll([U = Units[i]](const FLanding& L) { return L.Unit.Get() == U; });
		FLanding L;
		L.Unit = Units[i];
		L.Spot = Spots[i];
		Landing.Add(L);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s unloads %d unit(s) at %s, to %s%s"), *GetName(), Units.Num(), *LandPoint.ToCompactString(), *Goal.ToCompactString(), To ? TEXT(" (the spot picked)") : TEXT(""));
	if (bLand2)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: by two gangplanks: %d by the first (at %s), %d by the second (at %s)"), *GetName(), Turn[0], *LandPoint.ToCompactString(), Turn[1], *LandPoint2.ToCompactString());
	}
	return Units.Num();
}

bool AVLTroopShip::PlanLanding(const TArray<AVLKing*>& Units, const FVector* To, FVector& OutGoal, TArray<FVector>& OutSpots) const
{
	FVector Inland = (LandPoint - GateWorld(LandSide)).GetSafeNormal2D();
	// (2026-12-02) lying in a harbour's slip, its gangplank on a finger: inland is up the finger to the quay, and the
	// block forms on the quay beyond the finger's root (they walk the finger to it)
	FVector Base = bLand2 ? (LandPoint + LandPoint2) * 0.5f : LandPoint;
	FVector Root = FVector::ZeroVector;
	const UVLFleet* Fleet = UVLFleet::Get(this);
	const int32 InSlip = Fleet ? GetSlip() : INDEX_NONE;
	if (InSlip != INDEX_NONE)
	{
		const FVLSlip& S = Fleet->GetSlips()[InSlip];
		Inland = FVector(-S.Axis, 0.f);
		const FVector2D R2 = S.Head + S.Right() * (S.Side * (S.HalfW + UVLFleet::SlipFinger)) - S.Axis * 150.f;
		Root = FVector(R2.X, R2.Y, S.Z);
		Base = Root;
	}
	OutGoal = To ? *To : (InSlip != INDEX_NONE ? Root + Inland * 500.f : LandPoint + Inland * 650.f);
	OutSpots.Init(OutGoal, Units.Num());
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->EnsureBuilt() || Units.Num() == 0)
	{
		return false;
	}
	// the ground of the gangplank's own land (a spot on another, or in the water: the nearest of this one)
	int32 Foot = Grid->NodeAt(LandPoint, 200.f);
	Foot = Foot != INDEX_NONE ? Foot : Grid->NearestNode(LandPoint, 6);
	const int32 Region = Foot != INDEX_NONE ? Grid->RegionOf(Foot) : Grid->MainRegion();
	auto Snap = [Grid, Region](const FVector& P, FVector& Out)
	{
		const int32 Node = Grid->NearestNode(P, 30, Region, true);
		if (Node == INDEX_NONE)
		{
			return false;
		}
		Out = Grid->NodePos(Node);
		if (FMath::Abs(P.X - Out.X) <= Grid->GetCellSize() * 0.5f && FMath::Abs(P.Y - Out.Y) <= Grid->GetCellSize() * 0.5f)
		{
			Out.X = P.X;            // (the very point, when it is open ground)
			Out.Y = P.Y;
		}
		return true;
	};
	if (!Snap(OutGoal, OutGoal))
	{
		return false;
	}
	// a formation by kind (the swordsmen ahead, the archers behind them), as a move order forms them, facing on from
	// the gangplank (a spot picked) or inland
	const FVector2D Away = FVector2D(OutGoal - LandPoint).GetSafeNormal();
	const FVector2D Facing = To && !Away.IsNearlyZero() ? Away : FVector2D(Inland);
	TArray<FVector2D> Slots;
	VLFormation::ComputeSlots(Units, FVector2D(OutGoal), Slots, EVLFormation::Smart, nullptr, Facing);
	if (!To && Slots.Num() > 0)
	{
		// the block clear of the gangplank: its nearest rank 4 m beyond its foot (beyond both, a ship with two out)
		auto NearRank = [this, &Slots, &Inland]()
		{
			float Near = TNumericLimits<float>::Max();
			for (const FVector2D& S : Slots)
			{
				Near = FMath::Min(Near, float(FVector2D::DotProduct(S - FVector2D(LandPoint), FVector2D(Inland))));
				Near = bLand2 ? FMath::Min(Near, float(FVector2D::DotProduct(S - FVector2D(LandPoint2), FVector2D(Inland)))) : Near;
			}
			return Near;
		};
		float Near = NearRank();
		// (2026-12-02) on ground a short walk from the gangplank's foot with room round it (UVLGrid::GroundAhead): the
		// block 6.5 m straight inland lay up a bank the troops reached only by a ramp far off, or on a quay among
		// crates and lamps, and they gave up short of their places. Between the two feet of a ship with two out
		const float Want = FVector::DotProduct(OutGoal - Base, Inland) + FMath::Max(400.f - Near, 0.f);
		FVector Ahead;
		if (Grid->GroundAhead(Base, FVector2D(Inland), Want, Ahead))
		{
			const FVector2D Move = FVector2D(Ahead - OutGoal);
			for (FVector2D& S : Slots)
			{
				S += Move;
			}
			OutGoal = Ahead;
			Near = 400.f;       // (as near as the ground there lets it: no further shift, which would take it off that ground)
		}
		if (Near < 400.f)
		{
			const FVector2D Shift = FVector2D(Inland) * (400.f - Near);
			for (FVector2D& S : Slots)
			{
				S += Shift;
			}
			FVector Moved;
			if (Snap(OutGoal + FVector(Shift, 0.f), Moved))
			{
				OutGoal = Moved;
			}
		}
	}
	TArray<FVector> Fitted;
	Grid->FitSlots(OutGoal, Slots, Fitted);
	// (another landing still under way, the AI's second call: no place where one of that is going)
	for (int32 i = 0; i < Units.Num() && i < Fitted.Num(); ++i)
	{
		FVector P = Fitted[i];
		auto Taken = [this, &OutSpots, i](const FVector& Q)
		{
			for (const FLanding& L : Landing)
			{
				if (L.Unit.IsValid() && FVector::DistSquared2D(L.Spot, Q) < FMath::Square(100.f))
				{
					return true;
				}
			}
			for (int32 j = 0; j < i; ++j)
			{
				if (FVector::DistSquared2D(OutSpots[j], Q) < FMath::Square(100.f))
				{
					return true;
				}
			}
			return false;
		};
		for (int32 Ring = 1; Ring <= 5 && Taken(P); ++Ring)
		{
			for (int32 a = 0; a < 8; ++a)
			{
				const FVector Q = Fitted[i] + FVector(Dir2D(a * 45.f + Ring * 20.f) * (Ring * 120.f), 0.f);
				FVector On;
				if (!Taken(Q) && Grid->CanWalkStraight(OutGoal, Q, false, &On))
				{
					P = On;
					break;
				}
			}
		}
		OutSpots[i] = P;
	}
	return true;
}

FVector AVLTroopShip::StepOff(int32 Index, int32 PlankIndex) const
{
	// a metre beyond the gangplank's foot, in three lanes side by side (each off one onto ground clear of the last)
	const FVector Foot = PlankFoot(PlankIndex);
	const FVector Sill = GetActorTransform().TransformPosition(FVector(PlankGateX(PlankIndex), LandSide * Plan().GateY, Plan().GateZ));
	const FVector Inland = (Foot - Sill).GetSafeNormal2D();
	const FVector Side(-Inland.Y, Inland.X, 0.f);
	const float Lane[3] = { 0.f, -85.f, 85.f };
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt())
	{
		return Foot + Inland * 120.f + Side * Lane[Index % 3];
	}
	// (2026-12-02) onto ground off the walls (not by the water wall's posts: a Hulk's second gangplank came down in a
	// corner of a beach, nothing straight inland of it could be walked to, and its file was let off onto the foot
	// itself, hard by the posts, where 7 of them stuck); else the nearest such ground a step or two away
	for (const bool bOpen : { true, false })
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const FVector P = Foot + Inland * 120.f + Side * Lane[(Index + k) % 3];
			FVector On;
			if (Grid->CanWalkStraight(Foot, P, false, &On) && (!bOpen || Grid->IsOpenGround(On)))
			{
				return On;      // (off the walls first; else, as before, any of them that can be walked to)
			}
		}
	}
	FVector Near;
	if (Grid->GroundAhead(Foot, FVector2D(Inland), 150.f, Near, false))
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const FVector P = Near + Side * Lane[(Index + k) % 3];
			FVector On;
			if (Grid->CanWalkStraight(Near, P, false, &On) && Grid->IsOpenGround(On))
			{
				return On;
			}
		}
		return Near;
	}
	return Foot;
}

bool AVLTroopShip::StepClear(const FVector& P, const AVLKing* Self) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle)
	{
		return true;
	}
	for (const AVLKing* U : Battle->AllUnits())
	{
		if (U != Self && U->IsAlive() && !U->GarrisonIn.IsValid() && FVector::DistSquared2D(U->GetFeet(), P) < FMath::Square(85.f) && FMath::Abs(U->GetFeet().Z - P.Z) < 200.f)
		{
			return false;
		}
	}
	return true;
}

void AVLTroopShip::SendAshore(AVLKing* Unit, const FVector& Spot)
{
	// its own way to its own place (no march, no order marker: the pick showed one where they go)
	UVLGrid* Grid = UVLGrid::Get(this);
	TArray<FVector> Way;
	if (Grid && Grid->IsBuilt() && Grid->FindPath(Unit->GetFeet(), Spot, Way) && Way.Num() > 0)
	{
		Unit->FollowPath(Way, false);
	}
	else if (UVLCommand* Command = UVLCommand::Get(this))
	{
		Command->OrderMove({ Unit }, Spot, false, EVLFormation::Loose);
	}
}

void AVLTroopShip::TickLanding(float Dt)
{
	if (Landing.Num() == 0)
	{
		return;
	}
	LandingT += Dt;
	int32 Off = 0, There = 0, ByPlank = 0, Gone = 0;
	for (FLanding& L : Landing)
	{
		AVLKing* U = L.Unit.Get();
		if (!U || U->IsDead())
		{
			++Gone;
			continue;
		}
		if (U->GarrisonIn.Get() == this)
		{
			continue;               // (aboard still, or on the gangplank)
		}
		if (U->GarrisonIn.IsValid())
		{
			++Gone;                 // (aboard again, or in a tower: no longer this landing's)
			continue;
		}
		L.bOff = true;
		++Off;
		const FVector Feet = U->GetFeet();
		L.bThere = L.bThere || FVector::DistSquared2D(Feet, L.Spot) < FMath::Square(150.f);
		There += L.bThere ? 1 : 0;
		const bool bByPlank = FVector::DistSquared2D(Feet, LandPoint) < FMath::Square(300.f);
		ByPlank += (bByPlank && !L.bThere) ? 1 : 0;
		if (FVector::DistSquared2D(Feet, L.Last) > FMath::Square(30.f))
		{
			L.Last = Feet;
			L.Still = 0.f;
			continue;
		}
		L.Still += Dt;
		// still by the gangplank, short of its place, for a while (pushed off its way, or it never set out): on to it
		// again (a few times; a unit the player has since sent elsewhere has an order and is not by the gangplank)
		if (!L.bThere && L.Still > 2.5f && L.Nudges < 3 && (bByPlank || !U->HasOrder()) && FVector::DistSquared2D(Feet, LandPoint) < FMath::Square(800.f))
		{
			L.Still = 0.f;
			++L.Nudges;
			++LandingNudges;
			SendAshore(U, L.Spot);
		}
	}
	// the record: how much two of them at rest overlap (their capsules), and when the gangplank's foot is clear
	for (int32 a = 0; a < Landing.Num(); ++a)
	{
		const AVLKing* A = Landing[a].Unit.Get();
		if (!A || !Landing[a].bOff || A->IsDead() || A->HasOrder() || A->GarrisonIn.IsValid())
		{
			continue;
		}
		const float RA = A->GetCapsuleComponent()->GetScaledCapsuleRadius();
		for (int32 b = a + 1; b < Landing.Num(); ++b)
		{
			const AVLKing* B = Landing[b].Unit.Get();
			if (B && Landing[b].bOff && !B->IsDead() && !B->HasOrder() && !B->GarrisonIn.IsValid())
			{
				LandingOverlap = FMath::Max(LandingOverlap, RA + B->GetCapsuleComponent()->GetScaledCapsuleRadius() - float(FVector::Dist2D(A->GetFeet(), B->GetFeet())));
			}
		}
	}
	const int32 N = Landing.Num();
	if (LandingClear < 0.f && Off + Gone == N && ByPlank == 0)
	{
		LandingClear = LandingT;
	}
	if ((Off + Gone == N && There + Gone == N && LandingClear >= 0.f) || LandingT > 90.f)
	{
		int32 Stuck = 0;
		for (const FLanding& L : Landing)
		{
			const AVLKing* U = L.Unit.Get();
			Stuck += (U && U->IsAlive() && !L.bThere && (!L.bOff || FVector::DistSquared2D(U->GetFeet(), LandPoint) < FMath::Square(300.f))) ? 1 : 0;
			if (U && U->IsAlive() && !L.bThere)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: landing: %s short of its place by %.0f cm at %s (its place %s, %.0f cm from the gangplank's foot)%s"), *U->GetDisplayName(), FVector::Dist2D(U->GetFeet(), L.Spot),
					*U->GetFeet().ToCompactString(), *L.Spot.ToCompactString(), FVector::Dist2D(L.Spot, LandPoint), L.bOff ? TEXT("") : TEXT(" (still aboard)"));
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: landing done: %s landed=%d of %d at_places=%d stuck_by_plank=%d clear_s=%.1f all_s=%.1f max_overlap_cm=%.0f nudged=%d goal=%s"), *GetName(), Off, N, There, Stuck,
			LandingClear, LandingT, FMath::Max(LandingOverlap, 0.f), LandingNudges, *LandingGoal.ToCompactString());
		Landing.Reset();
	}
}

bool AVLTroopShip::CanUnloadTo(const FVector& Ground) const
{
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!bLanded || Ground.IsZero() || !Grid || !Grid->EnsureBuilt())
	{
		return false;
	}
	int32 Foot = Grid->NodeAt(LandPoint, 200.f);
	Foot = Foot != INDEX_NONE ? Foot : Grid->NearestNode(LandPoint, 6);
	const int32 Node = Grid->NodeAt(Ground, 150.f);
	return Foot != INDEX_NONE && Node != INDEX_NONE && Grid->RegionOf(Node) == Grid->RegionOf(Foot);
}

bool AVLTroopShip::BeginUnloadPick(const UObject* WorldContext)
{
	UVLCommand* Command = UVLCommand::Get(WorldContext);
	const AVLTroopShip* Ship = Selected(WorldContext);
	if (!Command || !Ship || !Ship->IsLanded() || Ship->NumAboard() == 0)
	{
		return false;
	}
	Command->Arm(EVLArm::Unload);
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: armed for %s (%d aboard)"), *Ship->GetName(), Ship->NumAboard());
	return Command->GetArmed() == EVLArm::Unload;
}

bool AVLTroopShip::UnloadPickAt(AVLKing* Commander, APlayerController* PC, const FVector2D& Point, FVector& OutGround)
{
	const AVLTroopShip* Ship = Selected(Commander);
	OutGround = FVector::ZeroVector;
	if (!Ship || !Commander || !PC)
	{
		return false;
	}
	Commander->PickAt(PC, Point, &OutGround, false);
	return Ship->CanUnloadTo(OutGround);
}

bool AVLTroopShip::UnloadPickClick(AVLKing* Commander, APlayerController* PC, const FVector2D& Point)
{
	FVector Ground;
	if (!UnloadPickAt(Commander, PC, Point, Ground))
	{
		if (UVLBattle* Battle = UVLBattle::Get(Commander))
		{
			Battle->PushAlert(TEXT("Unload: click ground the troops can walk to"));
			Battle->Play2D(TEXT("S_UIError"), 0.4f);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: no ground they can walk to at %s"), *Ground.ToCompactString());
		return false;
	}
	return UnloadPickGround(Commander, Ground);
}

bool AVLTroopShip::UnloadPickGround(const UObject* WorldContext, const FVector& Ground)
{
	AVLTroopShip* Ship = Selected(WorldContext);
	UVLCommand* Command = UVLCommand::Get(WorldContext);
	if (!Ship || !Command || !Ship->CanUnloadTo(Ground))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: refused at %s"), *Ground.ToCompactString());
		return false;
	}
	Command->Arm(EVLArm::None);
	const int32 N = Ship->Unload(&Ground);
	if (N > 0)
	{
		Command->ShowMarker(Ground);        // (where they go, as a move order's)
		AVLGameMode::PlayOrderSound(WorldContext);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: %d unit(s) of %s to %s"), N, *Ship->GetName(), *Ground.ToCompactString());
	return N > 0;
}

void AVLTroopShip::DropFromSelection()
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || Command->NumSelected() == 0)
	{
		return;
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AVLKing* King = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	for (const FPlace& P : Places)
	{
		AVLKing* U = P.Unit.Get();
		if (!U || !P.bAboard || U->GarrisonIn.Get() != this || !Command->IsSelected(U))
		{
			continue;
		}
		Command->Toggle(U);         // (in the selection: Toggle takes it out)
		if (King && King->GetSelected() == U)
		{
			TArray<AVLKing*> Rest;
			Command->GetSelection(Rest);
			King->SetSelected(Rest.Num() > 0 ? Rest[0] : nullptr);
		}
	}
}

void AVLTroopShip::Disembark(AVLKing* Unit)
{
	if (const int32 Hand = HandOf(Unit); Hand != INDEX_NONE)
	{
		HandAshore(Hand, false);   // (a deck hand: onto the shore by the gangplank's foot; VLTroopShipBoarding.cpp)
		return;
	}
	const int32 Place = PlaceOf(Unit);
	if (!Unit || Place == INDEX_NONE)
	{
		if (Unit && Unit->GarrisonIn.Get() == this)
		{
			Unit->GarrisonIn = nullptr;
		}
		return;
	}
	if (Unit->IsDead())
	{
		Walks.RemoveAll([Unit](const FWalk& W) { return W.Unit.Get() == Unit; });
		Places[Place].Unit = nullptr;
		Places[Place].bAboard = false;
		Unit->GarrisonIn = nullptr;
		if (Unit->GetAttachParentActor() == this)
		{
			Fallen.AddUnique(Unit);     // (the body lies on the deck, riding with it, until it is gone: TickDeckFrame)
		}
		return;
	}
	if (!Places[Place].bAboard)
	{
		return;                 // on its way to the ship: its place goes when its errand does (TickTroops)
	}
	if (!bLanded || IsSailing())
	{
		return;                 // at sea: it stays aboard (TickTroops drops the order it was given)
	}
	if (Hands.ContainsByPredicate([this](const FHand& H) { return H.Stage > 0 && H.Unit.IsValid() && H.Unit->IsAlive() && H.Unit->Team != Team; }))
	{
		return;                 // (2026-12-02) boarders on its deck: it fights them where it stands (the ship is taken only once its side aboard are dead)
	}
	Walks.RemoveAll([Unit](const FWalk& W) { return W.Unit.Get() == Unit; });
	Places[Place].Unit = nullptr;
	Places[Place].bAboard = false;
	// beside whoever stands at the gangplank's foot already
	FVector Spot = LandPoint;
	const FVector Inland = (LandPoint - GateWorld(LandSide)).GetSafeNormal2D();
	if (UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->EnsureBuilt())
	{
		int32 Down = 0;
		if (const UVLBattle* Battle = UVLBattle::Get(this))
		{
			for (const AVLKing* Other : Battle->AllUnits())
			{
				Down += (Other != Unit && !Other->GarrisonIn.IsValid() && FVector::Dist2D(Other->GetFeet(), LandPoint) < 420.f) ? 1 : 0;
			}
		}
		const FVector Side(-Inland.Y, Inland.X, 0.f);
		TArray<FVector2D> Spots;
		TArray<FVector> Fitted;
		for (int32 i = 0; i <= Down; ++i)
		{
			Spots.Add(FVector2D(LandPoint + Inland * (60.f + (i / 3) * 125.f) + Side * (((i % 3) - 1) * 125.f)));
		}
		Grid->FitSlots(LandPoint, Spots, Fitted);
		if (Fitted.Num() > 0)
		{
			Spot = Fitted.Last();
		}
	}
	Release(Unit, Spot, Inland.Rotation().Yaw);
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s steps ashore from %s"), *Unit->GetDisplayName(), *GetName());
}

void AVLTroopShip::HoldAboard(TArray<AVLKing*>& Units)
{
	const AVLTroopShip* Held = nullptr;
	bool bPlayers = false;
	int32 HeldTeam = 0;
	Units.RemoveAll([&Held, &bPlayers, &HeldTeam](const AVLKing* U)
	{
		const AVLTroopShip* Ship = Of(U);
		const int32 Place = Ship ? Ship->PlaceOf(U) : INDEX_NONE;
		const bool bWalking = Ship && Ship->Walks.ContainsByPredicate([U](const FWalk& W) { return W.Unit.Get() == U; });
		if (Ship && Place != INDEX_NONE && Ship->Places[Place].bAboard && (!Ship->bLanded || Ship->IsSailing() || bWalking))
		{
			Held = Ship;
			HeldTeam = U->Team;
			bPlayers |= Human(U, U->Team) && !bWalking;
			return true;
		}
		return false;
	});
	if (Held && bPlayers)
	{
		Alert(Held, TEXT("They are aboard the ship at sea: bring it to a quay or a shore to land them"), Held->GetActorLocation(), HeldTeam);
	}
}

void AVLTroopShip::WalkPoints(const FWalk& W, FVector Out[4]) const
{
	// (by its own gangplank: a ship with two) In the hull's own space (the deck frame): the shore and the gangplank's
	// foot are where they lie on the ground, as the hull lies now
	const FTransform& Xf = Hull->GetComponentTransform();
	const FVector Gate(PlankGateX(W.Plank), LandSide * (Plan().GateY - 40.f), Plan().GateZ);
	const FVector Foot = Xf.InverseTransformPosition(PlankFoot(W.Plank));
	const FVector Place = Places.IsValidIndex(W.Place) ? Places[W.Place].Local : Gate;
	const FVector ShoreLocal = Xf.InverseTransformPosition(W.Shore);
	if (W.bOff)
	{
		Out[0] = Place;
		Out[1] = Gate;
		Out[2] = Foot;
		Out[3] = ShoreLocal;
	}
	else
	{
		Out[0] = ShoreLocal;
		Out[1] = Foot;
		Out[2] = Gate;
		Out[3] = Place;
	}
}

void AVLTroopShip::TickWalks(float Dt)
{
	float AheadLefts[2] = { -1.f, -1.f };       // (going down: the way still to go of the one ahead of it on its gangplank; -1 none)
	for (int32 i = 0; i < Walks.Num(); ++i)
	{
		FWalk& W = Walks[i];
		AVLKing* U = W.Unit.Get();
		if (!U || U->IsDead() || U->GarrisonIn.Get() != this || !Places.IsValidIndex(W.Place) || Places[W.Place].Unit.Get() != U)
		{
			Walks.RemoveAt(i--);
			continue;
		}
		W.Delay -= Dt;
		if (W.Delay > 0.f)
		{
			continue;
		}
		FVector P[4];
		WalkPoints(W, P);
		float& AheadLeft = AheadLefts[W.Plank == 1 ? 1 : 0];
		const float L[3] = { float(FVector::Dist(P[0], P[1])), float(FVector::Dist(P[1], P[2])), float(FVector::Dist(P[2], P[3])) };
		const float Was = W.T;
		W.T += PlankWalk * Dt;
		if (W.bOff && !bFlushWalks)
		{
			// (2026-12-01) going down: a step behind the one ahead, and off the gangplank's foot only onto a clear spot
			// (it waits at the foot meanwhile): nobody steps off onto another
			const float Total = L[0] + L[1] + L[2];
			if (AheadLeft >= 0.f)
			{
				W.T = FMath::Min(W.T, Total - AheadLeft - 90.f);
			}
			if (W.T >= L[0] + L[1] && Was <= L[0] + L[1] + 1.f && !StepClear(W.Shore, U))
			{
				W.T = FMath::Min(W.T, L[0] + L[1]);
				// (2026-12-02) its spot held a while (one landed before it stands there and cannot get on): another lane
				W.Held += Dt;
				if (W.Held > 3.f)
				{
					W.Held = 0.f;
					W.Shore = StepOff(W.Place + 1 + int32(FMath::FRandRange(0.f, 2.99f)), W.Plank);
				}
			}
			W.T = FMath::Max(W.T, Was);
			AheadLeft = FMath::Max(Total - W.T, 0.f);
		}
		float S = W.T;
		int32 Leg = 0;
		while (Leg < 2 && S > L[Leg])
		{
			S -= L[Leg++];
		}
		if (Leg == 2 && S >= L[2])
		{
			// there
			if (W.bOff)
			{
				const FVector Muster = W.Muster;
				const FVector Shore = W.Shore;
				const float Yaw = Hull->GetComponentTransform().TransformVectorNoScale(P[3] - P[2]).Rotation().Yaw;
				Places[W.Place].Unit = nullptr;
				Places[W.Place].bAboard = false;
				Release(U, Shore, Yaw);
				Walks.RemoveAt(i--);
				if (!Muster.IsZero())
				{
					SendAshore(U, Muster);      // on to its own place
				}
			}
			else
			{
				DeckPut(U, P[3], 0.f);
				Walks.RemoveAt(i--);
			}
			continue;
		}
		// (in the deck frame: the hull's own space; DeckPut. Its movement is off aboard: its velocity is what its
		// walking pose is drawn from, so it walks the gangplank)
		const FVector At = FMath::Lerp(P[Leg], P[Leg + 1], L[Leg] > 1.f ? S / L[Leg] : 1.f);
		const FVector Way = P[Leg + 1] - P[Leg];
		const float Yaw = Way.SizeSquared2D() > 1.f ? Way.Rotation().Yaw : DeckYawOf(U);
		DeckPut(U, At, Yaw, Way.GetSafeNormal() * PlankWalk);
	}
}

void AVLTroopShip::TickTroops(float Dt)
{
	SinceBoard += Dt;
	SinceBoard2 += Dt;
	UVLCommand* Command = UVLCommand::Get(this);
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		FPlace& P = Places[i];
		AVLKing* U = P.Unit.Get();
		if (!U)
		{
			P.Unit = nullptr;
			P.bAboard = false;
			continue;
		}
		if (P.bAboard)
		{
			if (U->IsDead() || U->GarrisonIn.Get() != this)
			{
				// fallen aboard (AVLKing::Die lets go of the ship: the body lies on the deck, riding with it, until it
				// is gone: TickDeckFrame), or taken off it by something else
				Walks.RemoveAll([U](const FWalk& W) { return W.Unit.Get() == U; });
				if (U->GetAttachParentActor() == this && U->IsDead())
				{
					Fallen.AddUnique(U);
				}
				else if (U->GetAttachParentActor() == this)
				{
					U->RemoveTickPrerequisiteActor(this);
					U->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
				}
				P.Unit = nullptr;
				P.bAboard = false;
			}
			else if (U->HasOrder())
			{
				U->StopOrder();         // (an order that reached it at sea: it cannot walk off the deck)
				U->ClearQueue();
			}
			continue;
		}
		// on its way to the gangplank
		if (U->IsDead() || U->PendingGarrison.Get() != this || !bLanded || IsSailing())
		{
			if (U->PendingGarrison.Get() == this)
			{
				U->PendingGarrison = nullptr;
				U->StopOrder();
			}
			P.Unit = nullptr;
			continue;
		}
		// (two gangplanks: up the one it has come to; sent to the one its place is nearer)
		const int32 ByPlank = bLand2 && FVector::DistSquared2D(U->GetFeet(), LandPoint2) < FVector::DistSquared2D(U->GetFeet(), LandPoint) ? 1 : 0;
		float& Since = ByPlank == 1 ? SinceBoard2 : SinceBoard;
		const float D = FVector::Dist2D(U->GetFeet(), PlankFoot(ByPlank));
		if (D < BoardNear)
		{
			if (Since >= BoardEvery)
			{
				Since = 0.f;
				FWalk W;
				W.Unit = U;
				W.Place = i;
				W.Plank = uint8(ByPlank);
				W.Shore = U->GetFeet();
				Seat(U, i);
				// (Seat put it on its place: back to where it stood, to walk up from there)
				U->SetActorLocation(W.Shore + FVector(0.f, 0.f, U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
				Walks.Add(W);
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s boards %s (%d of %d aboard)"), *U->GetDisplayName(), *GetName(), NumAboard(), GetCapacity());
			}
		}
		else if (!U->HasOrder() && Command)
		{
			// it formed up short of the gangplank (a column is long), or was pushed off its way: on to its foot
			Command->OrderMove({ U }, PlankFoot(PlankOfPlace(i)), false, EVLFormation::Loose);
			U->PendingGarrison = this;
		}
	}
}

// ------------------------------------------------------------------------------------------------ sailing

FString AVLTroopShip::DescribeState() const
{
	if (bDocking)
	{
		return TEXT("Docking");
	}
	// (the joining game: the host's numbers, NetState)
	const int32 Points = HasAuthority() ? (bPatrol ? PatrolPts.Num() : Waypoints.Num()) : NetState.NumPoints;
	if (Path.Num() > 0 || bNetSailing)
	{
		return bPatrol ? FString::Printf(TEXT("On patrol (%d points)"), Points)
			: (Points > 0 ? FString::Printf(TEXT("Under sail (%d more points)"), Points) : FString(TEXT("Under sail")));
	}
	return bLanded ? TEXT("Moored: the gangplank is out") : (CanDock() ? TEXT("At sea: a berth is in reach") : TEXT("At sea, off the shore"));
}

void AVLTroopShip::Moor(const FVector& At, float Yaw)
{
	StopSailing();
	SetActorLocationAndRotation(At, FRotator(0.f, Yaw, 0.f));
	SeaZ = At.Z;
	UpdateLanding();
}

void AVLTroopShip::Scrap()
{
	EndWalks();
	TArray<AVLKing*> In;
	GetAboard(In);
	for (int32 i = 0; i < In.Num(); ++i)
	{
		Release(In[i], bLanded ? LandPoint + FVector((i % 5) * 90.f - 180.f, (i / 5) * 90.f, 0.f) : In[i]->GetFeet(), 0.f);
	}
	for (FPlace& P : Places)
	{
		P.Unit = nullptr;
		P.bAboard = false;
	}
	Landing.Reset();
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: removed %s (%d put off it)"), *GetName(), In.Num());
	Destroy();
}

void AVLTroopShip::ClearCourse()
{
	Path.Reset();
	Waypoints.Reset();
	PatrolPts.Reset();
	bPatrol = false;
	bCastingOff = false;
	bLegDock = false;
	bLegStop = true;
	bSlipOut = false;           // (stopped half way out of a slip: it lies there; the next course glides on out)
	OutSlip = INDEX_NONE;
}

void AVLTroopShip::StopSailing()
{
	ClearCourse();
	bDocking = false;
	Speed = 0.f;
}

void AVLTroopShip::EndWalks()
{
	// those on the gangplank: up it at once, or on down to the shore; one that has not set foot on it stays aboard
	for (FWalk& W : Walks)
	{
		W.Delay = W.bOff && W.T <= 0.f ? 1e9f : 0.f;
		W.T = W.Delay > 0.f ? W.T : 1e7f;
	}
	bFlushWalks = true;
	TickWalks(0.f);
	bFlushWalks = false;
	Walks.Reset();
	Landing.RemoveAll([this](const FLanding& L) { return !L.Unit.IsValid() || L.Unit->GarrisonIn.Get() == this; });     // (those it keeps aboard)
}

void AVLTroopShip::GetCourse(TArray<FVector>& Out, bool& bOutLoop) const
{
	Out.Reset();
	bOutLoop = bPatrol;
	if (!HasAuthority())
	{
		// the joining game: the host's course (NetState), from where its copy lies
		if (bPatrol || bNetSailing)
		{
			if (!bPatrol)
			{
				Out.Add(GetActorLocation());
			}
			for (const FVector_NetQuantize& P : NetState.Course)
			{
				Out.Add(FVector(P.X, P.Y, SeaZ));
			}
		}
		return;
	}
	if (bPatrol)
	{
		Out = PatrolPts;
		return;
	}
	if (Path.Num() == 0)
	{
		return;
	}
	Out.Add(GetActorLocation());
	for (const FVector2D& P : Path)
	{
		Out.Add(FVector(P.X, P.Y, SeaZ));
	}
	for (const FVector& P : Waypoints)
	{
		Out.Add(FVector(P.X, P.Y, SeaZ));
	}
}

bool AVLTroopShip::StartLeg(const FVector& Point, bool bLast)
{
	UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Fleet || !Fleet->EnsureChart(SeaZ))
	{
		return false;
	}
	const FVector2D Here(GetActorLocation());
	const FVector2D Target(Point);
	FVector2D Near, Goal;
	TArray<FVector2D> Route;
	// (2026-12-02) lying in a harbour's slip (or stopped on its way in or out): it glides straight out of it, astern (its
	// bow is to the quay), to its mouth, and its course is from there
	const int32 InSlip = bSlipOut ? OutSlip : Fleet->SlipAt(Here, GetActorRotation().Yaw, Plan());
	FVector2D SlipMouth = Here;
	if (InSlip != INDEX_NONE)
	{
		const FVLSlip& S = Fleet->GetSlips()[InSlip];
		const bool bBowIn = FVector2D::DotProduct(Dir2D(GetActorRotation().Yaw), S.Axis) < 0.f;
		const float MouthAlong = UVLFleet::SlipMouthStem(S) + (bBowIn ? Plan().StemX : -Plan().SternX);
		SlipMouth = S.Head + S.Axis * MouthAlong + S.Right() * S.AcrossOf(Here);
		if (S.AlongOf(Here) > MouthAlong - 30.f)
		{
			SlipMouth = Here;
		}
	}
	const FVector2D From = SlipMouth;
	if (!Fleet->NearestOpen(From, Target, 15000.f, Near))
	{
		return false;
	}
	bLegStop = bLast && !bPatrol;
	// the end of its course by land (the land clicked, or land close by where it stops): it docks there
	FVector2D Land;
	bLegDock = bLegStop && !bHoldOffShore && (!Fleet->IsWater(Target) || Fleet->NearestLand(Near, 1400.f, Land));
	// (2026-11-30) where it stops (or turns, on a patrol): water with room for the whole hull in any heading near the
	// point (12.5 m to the shore, within 25 m), not a cell its middle barely fits where its ends lie on the shore; by
	// the land it docks at, nearer (7.5 m, within 12 m: the berth is found from there). Clear of ships lying still
	const bool bHold = !bLegDock && bLegStop && bHoldOffShore;         // (a galleon's stand nearer the shore: 11 m of room, out of a gangplank's reach)
	if (!Fleet->GoalNear(From, Target, 15000.f, bLegDock ? 750.f : (bHold ? 1100.f : 1250.f), bLegDock ? 1200.f : (bHold ? 1200.f : 2500.f), this, Goal) || !Fleet->FindRoute(From, Goal, Route, this))
	{
		return false;
	}
	Path = MoveTemp(Route);
	LegTarget = Point;
	bCastingOff = !Fleet->IsOpen(From);     // (hard by a shore: clear of it first)
	const bool bOutOfSlip = InSlip != INDEX_NONE && SlipMouth != Here;
	if (bOutOfSlip)
	{
		bCastingOff = false;
	}
	Blocked = 0.f;
	ShipWait = 0.f;
	DockTry = 0.f;
	GoalCheck = 0.f;
	bAstern = false;
	AsternBan = 0.f;
	SwingDir = 0.f;
	BestLeft = TNumericLimits<float>::Max();
	bForceTurn = false;
	Escapes = 0;
	// (batch 4) hard by the shore, its course the other way: sideways off it first, far enough for its ends to swing
	// round clear of it (the shore is a wall to the whole hull now)
	if (!bOutOfSlip && !Fleet->IsDeep(From) && Path.Num() > 0)
	{
		const FVector2D First = (Path.Num() > 1 && FVector2D::Distance(Path[0], From) < 300.f) ? Path[1] : Path[0];
		const float Yaw = GetActorRotation().Yaw;
		const float Need = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, FMath::RadiansToDegrees(FMath::Atan2(First.Y - From.Y, First.X - From.X))));
		// (2026-11-30) or whatever its course: a hull lying hard by a quay has no room to turn even a little, and was
		// held there until the shore's hold let it swing regardless
		(void)Need;
		FVector2D Shore;
		if (Fleet->NearestLand(From, 1500.f, Shore))
		{
			const FVector2D Away = (From - Shore).GetSafeNormal();
			for (const float D : { 1100.f, 800.f, 500.f })
			{
				const FVector2D Off = From + Away * D;
				if (Fleet->IsOpen(Off) && Fleet->HullAground(Off, Yaw, &Plan()) == 0)
				{
					// (and its course from there: not back past the berth it has just left)
					TArray<FVector2D> Again;
					if (Fleet->FindRoute(Off, Goal, Again, this))
					{
						Path = MoveTemp(Again);
					}
					Path.Insert(Off, 0);
					bCastingOff = true;
					break;
				}
			}
		}
	}
	// (2026-11-30) it steers along the way from where it lies; the route's first cell, where it already is, is no corner
	PathFrom = From;
	if (!bCastingOff && Path.Num() > 1 && FVector2D::Distance(Path[0], From) < 400.f)
	{
		Path.RemoveAt(0);
	}
	bDocking = false;
	bLanded = false;
	Plank->SetVisibility(false);
	bLand2 = false;
	if (Plank2) { Plank2->SetVisibility(false); }
	if (bOutOfSlip)
	{
		bSlipOut = true;
		OutSlip = InSlip;
		OutFrom = Here;
		OutTo = SlipMouth;
		GlideT = 0.f;
		GlidePierHits = 0;
		GlideDur = FMath::Clamp(FVector2D::Distance(OutFrom, OutTo) / FMath::Max(SlipGlideSpeed, 100.f), SlipSecondsMin, SlipSecondsMax);
		Speed = 0.f;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s leaves slip %d: %.1f m straight out to its mouth (%.2f s), then its course"), *GetName(), InSlip, FVector2D::Distance(OutFrom, OutTo) / 100.f, GlideDur);
	}
	return true;
}

bool AVLTroopShip::SailTo(const FVector& Point, bool bQueue)
{
	if (NetSend(EVLNetShipAsk::SailTo, TArray<AVLKing*>(), Point, bQueue))
	{
		return true;                // (the joining game: the host plots and sails the course)
	}
	bPlankIn = false;               // (a galleon's stand by the foe's shore is left: it lands again where it next lies)
	if (bQueue && Path.Num() > 0 && !bPatrol)
	{
		// one more point of the course it is on: the leg under way no longer ends it
		Waypoints.Add(Point);
		bLegStop = false;
		bLegDock = false;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: one more point of its course, %.0f %.0f (%d after this leg)"), *GetName(), Point.X, Point.Y, Waypoints.Num());
		return true;
	}
	EndWalks();
	ClearCourse();
	bDocking = false;
	Escapes = 0;
	SlipDetour = INDEX_NONE;
	TripBegin(TEXT("sail"), FVector2D(Point));
	if (!StartLeg(Point, true))
	{
		if (Human(this, Team))
		{
			Alert(this, TEXT("The ship cannot sail there"), GetActorLocation(), Team);
		}
		return false;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s sails to %.0f %.0f (%d corner(s), %d aboard%s)"), *GetName(), Path.Last().X, Path.Last().Y, Path.Num(), NumAboard(), bLegDock ? TEXT(", to dock there") : TEXT(""));
	return true;
}

bool AVLTroopShip::OrderPatrol(const FVector& Point, bool bExtend)
{
	if (NetSend(EVLNetShipAsk::Patrol, TArray<AVLKing*>(), Point, bExtend))
	{
		return true;
	}
	UVLFleet* Fleet = UVLFleet::Get(this);
	const FVector2D Here(GetActorLocation());
	FVector2D There, Home;
	// a patrol's points are water a ship can lie in: never the land
	if (!Fleet || !Fleet->EnsureChart(SeaZ) || !Fleet->NearestOpen(Here, FVector2D(Point), 15000.f, There))
	{
		if (Human(this, Team))
		{
			Alert(this, TEXT("The ship cannot patrol there"), GetActorLocation(), Team);
		}
		return false;
	}
	if (bExtend && bPatrol && PatrolPts.Num() > 0)
	{
		PatrolPts.Add(FVector(There.X, There.Y, SeaZ));
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: one more point of its patrol, %.0f %.0f (%d points)"), *GetName(), There.X, There.Y, PatrolPts.Num());
		return true;
	}
	EndWalks();
	ClearCourse();
	bDocking = false;
	if (!Fleet->NearestOpen(Here, Here, 3000.f, Home))
	{
		Home = Here;
	}
	TripBegin(TEXT("patrol"), There);
	bPatrol = true;
	PatrolPts = { FVector(Home.X, Home.Y, SeaZ), FVector(There.X, There.Y, SeaZ) };
	PatrolNext = 1;
	if (!StartLeg(PatrolPts[1], false))
	{
		ClearCourse();
		return false;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s patrols between %.0f %.0f and %.0f %.0f"), *GetName(), Home.X, Home.Y, There.X, There.Y);
	return true;
}

void AVLTroopShip::Arrive()
{
	Path.Reset();
	if (bPatrol && PatrolPts.Num() >= 2)
	{
		// round and round
		PatrolNext = (PatrolNext + 1) % PatrolPts.Num();
		if (StartLeg(PatrolPts[PatrolNext], false))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s on patrol: on to point %d of %d"), *GetName(), PatrolNext + 1, PatrolPts.Num());
			return;
		}
		ClearCourse();
	}
	while (Waypoints.Num() > 0)
	{
		const FVector Next = Waypoints[0];
		Waypoints.RemoveAt(0);
		if (StartLeg(Next, Waypoints.Num() == 0))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: the next point of its course, %.0f %.0f (%d after it%s)"), *GetName(), Next.X, Next.Y, Waypoints.Num(), bLegDock ? TEXT("; it docks there") : TEXT(""));
			return;
		}
	}
	Speed = 0.f;
	if (bLegDock)
	{
		// by the land it was sent to: into the berth there
		const UVLFleet* Fleet = UVLFleet::Get(this);
		FVLBerth Berth;
		if (Fleet && Fleet->FindBerth(FVector2D(GetActorLocation()), DockRange, FVector2D(LegTarget), this, Berth))
		{
			StartDock(Berth);
			return;
		}
	}
	FinishSailing();
}

void AVLTroopShip::FinishSailing()
{
	StopSailing();
	UpdateLanding();
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s lies at %s, yaw %.0f: %s"), *GetName(), *GetActorLocation().ToCompactString(), GetActorRotation().Yaw,
		bLanded ? *FString::Printf(TEXT("landed, gangplank to %s"), *LandPoint.ToCompactString()) : TEXT("off the shore"));
}

void AVLTroopShip::TripBegin(const TCHAR* What, const FVector2D& Goal)
{
	if (Trip.bOn)
	{
		TripEnd(TEXT("replaced"));
	}
	if (CVarShipLog.GetValueOnGameThread() <= 0 || !HasAuthority())
	{
		return;
	}
	Trip = FTrip();
	Trip.bOn = true;
	Trip.What = What;
	Trip.T0 = GetWorld()->GetTimeSeconds();
	Trip.From = Trip.Last = FVector2D(GetActorLocation());
	Trip.LastYaw = GetActorRotation().Yaw;
	Trip.Goal = Goal;
}

void AVLTroopShip::TripEnd(const TCHAR* How)
{
	if (!Trip.bOn)
	{
		return;
	}
	Trip.bOn = false;
	const FVector2D Pos(GetActorLocation());
	UE_LOG(LogSovereignRealms, Log, TEXT("shiplog: end %s what=%s how=%s t=%.1f straight=%.0f travel=%.0f stuck=%.1f pivot=%.1f aground_t=%.1f aground_max=%d overlap_t=%.1f min_gap=%.0f turned=%.0f holds=%d goal_err=%.0f landed=%d at=%.0f,%.0f"),
		*GetName(), *Trip.What, How, GetWorld()->GetTimeSeconds() - Trip.T0, FVector2D::Distance(Trip.From, Trip.Goal), Trip.Travel, Trip.Stuck, Trip.Pivot, Trip.AgroundT, Trip.AgroundMax, Trip.Overlap,
		Trip.MinGap, Trip.Turned, Trip.Holds, FVector2D::Distance(Pos, Trip.Goal), bLanded ? 1 : 0, Pos.X, Pos.Y);
}

void AVLTroopShip::TickTrip(float Dt)
{
	if (!Trip.bOn || Dt <= 0.f)
	{
		return;
	}
	const FVector2D Pos(GetActorLocation());
	const float Yaw = GetActorRotation().Yaw;
	const float Moved = FVector2D::Distance(Pos, Trip.Last);
	const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(Trip.LastYaw, Yaw));
	Trip.Travel += Moved;
	Trip.Turned += Turned;
	if (!bDocking && Moved < 30.f * Dt)
	{
		(Turned > 2.f * Dt ? Trip.Pivot : Trip.Stuck) += Dt;
	}
	Trip.Last = Pos;
	Trip.LastYaw = Yaw;
	Trip.Sample += Dt;
	Trip.Print += Dt;
	if (Trip.Sample >= 0.1f)
	{
		const float Every = Trip.Sample;
		Trip.Sample = 0.f;
		const UVLFleet* Fleet = UVLFleet::Get(this);
		const int32 Aground = Fleet && !bDocking ? Fleet->HullAground(Pos, Yaw, &Plan()) : 0;
		Trip.AgroundMax = FMath::Max(Trip.AgroundMax, Aground);
		Trip.AgroundT += Aground > 0 ? Every : 0.f;
		bool bOverlap = false;
		for (const TWeakObjectPtr<AVLTroopShip>& Other : Fleet ? Fleet->GetShips() : TArray<TWeakObjectPtr<AVLTroopShip>>())
		{
			float Gap = 0.f;
			if (Other.IsValid() && Other.Get() != this && Other->IsAfloat())
			{
				bOverlap = HullsOverlap(this, Other.Get(), Gap) || bOverlap;
				Trip.MinGap = FMath::Min(Trip.MinGap, Gap);
			}
		}
		Trip.Overlap += bOverlap ? Every : 0.f;
		if (CVarShipLog.GetValueOnGameThread() >= 2 && Trip.Print >= 0.5f)
		{
			Trip.Print = 0.f;
			UE_LOG(LogSovereignRealms, Log, TEXT("shiplog: s %s t=%.1f at=%.0f,%.0f yaw=%.0f v=%.0f aground=%d overlap=%d"), *GetName(), GetWorld()->GetTimeSeconds() - Trip.T0, Pos.X, Pos.Y, Yaw, Speed, Aground, bOverlap ? 1 : 0);
		}
	}
	if (!IsSailing() && !bDocking)
	{
		TripEnd(TEXT("done"));
	}
}

void AVLTroopShip::TickSailing(float Dt)
{
	UVLFleet* Fleet = UVLFleet::Get(this);
	FVector Loc = GetActorLocation();
	float Yaw = GetActorRotation().Yaw;
	const float Yaw0 = Yaw;
	Loc.Z = SeaZ;
	if (Path.Num() == 0 || !Fleet)
	{
		return;
	}
	const FVector2D Pos(Loc);
	// (batch 4, the owner: no running aground) the shore is a wall: no step or turn puts more of the hull over the
	// ground than lies over it now (HullAground: 0 at sea, so none at all; a little at a berth, so it can cast off)
	const int32 Aground = Fleet->HullAground(Pos, Yaw0, &Plan());
	// (its middle on a cell of the chart that is not water, as in a berth hard by a quay: the hull's own points say)
	const bool bOnWater = Fleet->IsWater(Pos);
	auto Fits = [this, Fleet, Aground, bOnWater](const FVector2D& P, float Y) { return (Fleet->IsWater(P) || !bOnWater) && Fleet->HullAground(P, Y, &Plan()) <= Aground; };
	// (2026-11-30) nor does a step take its hull into another ship's (ships under way stay as they are: they move on;
	// one that has stood in its way a while it slips past, so two can never lock each other in a strait)
	struct FNear
	{
		const AVLTroopShip* Ship;
		FVector2D At;
		float Yaw;
		FVector2D Vel;
		bool bMoving;
	};
	TArray<FNear, TInlineAllocator<4>> Near;
	for (const TWeakObjectPtr<AVLTroopShip>& Other : Fleet->GetShips())
	{
		const AVLTroopShip* O = Other.Get();
		if (O && O != this && O->IsAfloat() && FVector::Dist2D(O->GetActorLocation(), Loc) < 7000.f)
		{
			const bool bMoving = O->Path.Num() > 0 && !O->bDocking && !O->bCastingOff;
			Near.Add({ O, FVector2D(O->GetActorLocation()), float(O->GetActorRotation().Yaw), bMoving ? Dir2D(O->GetActorRotation().Yaw) * (O->bAstern ? -O->Speed : O->Speed) : FVector2D::ZeroVector, bMoving });
		}
	}
	// (2026-12-02) once it slips past (held 6 s), it goes on slipping until its hull is clear of the other's: it was let
	// one step into the other hull and then held again 6 s a step (a scout boat lay 147 s in a troop ship at a quay)
	if (ShipWait > 6.f)
	{
		SlipT = 2.f;
	}
	else if (SlipT > 0.f)
	{
		bool bTouch = false;
		for (const FNear& N : Near)
		{
			bTouch = bTouch || HullGap(Pos, Yaw0, Plan(), N.At, N.Yaw, N.Ship->Plan()) < 60.f;
		}
		SlipT = bTouch ? FMath::Max(SlipT - Dt, 0.5f) : SlipT - Dt;
	}
	const bool bSlip = ShipWait > 6.f || SlipT > 0.f;
	const FVLShipPlan& MyPlan = Plan();
	auto ShipsClear = [&Near, &Pos, Yaw0, bSlip, &MyPlan](const FVector2D& P, float Y)
	{
		for (const FNear& N : Near)
		{
			const float Gap = HullGap(P, Y, MyPlan, N.At, N.Yaw, N.Ship->Plan());
			if (!bSlip && Gap < 200.f && Gap < HullGap(Pos, Yaw0, MyPlan, N.At, N.Yaw, N.Ship->Plan()) - 0.5f)
			{
				return false;
			}
		}
		return true;
	};
	if (bCastingOff)
	{
		// sideways off the quay, as it lies, to the open water its course starts from
		const FVector2D To = Path[0] - Pos;
		const float Dist = To.Size();
		const float Move = FMath::Min(350.f * Dt, Dist);      // (2026-12-01: 2.2 m/s before)
		const FVector2D Off = Pos + To.GetSafeNormal() * Move;
		PathFrom = Pos;
		if (!Fits(Off, Yaw))
		{
			bCastingOff = false;        // (the way off is not clear: it sails on from here, round what is there)
			return;
		}
		if (!ShipsClear(Off, Yaw))
		{
			ShipWait += Dt;
			return;
		}
		Loc.X = Off.X;
		Loc.Y = Off.Y;
		bCastingOff = Dist - Move > 60.f;
		if (!bCastingOff && Path.Num() > 1)
		{
			Path.RemoveAt(0);
		}
		SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
		return;
	}
	// (2026-11-30) it steers along its way, not from corner to corner: a corner is passed once it is level with it (or
	// near it), and it heads for a point of the way a little ahead (as a helmsman does), so it swings round a corner
	// on an arc instead of coming to it, stopping and turning there
	for (int32 Guard = 0; Guard < 8 && Path.Num() > 0; ++Guard)
	{
		const bool bLast = Path.Num() == 1;
		const FVector2D Seg = Path[0] - PathFrom;
		const float T = Seg.SizeSquared() > 1.f ? FVector2D::DotProduct(Pos - PathFrom, Seg) / Seg.SizeSquared() : 1.f;
		const float D = FVector2D::Distance(Pos, Path[0]);
		// (a point it sails on from, a patrol's or a course's: passed at a ship's length, under way)
		const bool bPassed = bLast ? D < (bLegStop ? 40.f : 700.f) : (D < 600.f || (T >= 1.f && D < 2500.f));
		if (!bPassed)
		{
			break;
		}
		if (bLast)
		{
			SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
			Arrive();
			return;
		}
		PathFrom = Path[0];
		Path.RemoveAt(0);
	}
	const FVector2D To = Path[0] - Pos;
	const float Dist = To.Size();
	float Left = Dist;
	for (int32 i = 1; i < Path.Num(); ++i)
	{
		Left += FVector2D::Distance(Path[i - 1], Path[i]);
	}
	// (2026-11-30) sent to dock: once a berth by where it was sent is within reach, it goes in (the docking move) rather
	// than first feeling its way in toward the shore, where its ends have no room
	if (bLegDock && Path.Num() == 1 && Left < 1500.f)
	{
		DockTry -= Dt;
		FVLBerth Berth;
		if (DockTry <= 0.f && Fleet->FindBerth(Pos, DockRange, FVector2D(LegTarget), this, Berth))
		{
			StartDock(Berth);
			return;
		}
		DockTry = DockTry <= 0.f ? 0.5f : DockTry;
	}
	// (2026-11-30) another ship has come to lie where it is to stop: it stops beside it instead (water with room for
	// its hull clear of that one), or where it is if there is none
	GoalCheck -= Dt;
	if (bLegStop && !bLegDock && Left < 6000.f && GoalCheck <= 0.f)
	{
		GoalCheck = 1.f;
		const FVector2D Goal = Path.Last();
		FVector2D Free;
		if (Fleet->ShipIn(Goal, Plan().StemX + 200.f, this))
		{
			TArray<FVector2D> Again;
			if (Fleet->GoalNear(Pos, Goal, 15000.f, 1250.f, 4000.f, this, Free) && !Fleet->ShipIn(Free, Plan().StemX + 200.f, this) && Fleet->FindRoute(Pos, Free, Again, this))
			{
				Path = MoveTemp(Again);
				PathFrom = Pos;
				if (Path.Num() > 1 && FVector2D::Distance(Path[0], Pos) < 400.f)
				{
					Path.RemoveAt(0);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: a ship lies where it was to stop: it stops beside it, at %.0f %.0f"), *GetName(), Free.X, Free.Y);
				return;
			}
			if (Left < 3500.f)
			{
				SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
				Arrive();
				return;
			}
		}
	}
	// the point it heads for: along its way from level with it, a little ahead (less where there is little room)
	const float RoomHere = Fleet->RoomAt(Pos);
	const float Look = FMath::Clamp(Speed * 0.9f, 500.f, FMath::Max(500.f, FMath::Min(1300.f, 2.f * (RoomHere - Plan().HalfBeam))));
	auto AlongWay = [this, &Pos](float Reach)
	{
		const FVector2D Seg = Path[0] - PathFrom;
		const float T = Seg.SizeSquared() > 1.f ? FMath::Clamp(FVector2D::DotProduct(Pos - PathFrom, Seg) / Seg.SizeSquared(), 0.f, 1.f) : 1.f;
		FVector2D P = PathFrom + Seg * T;
		for (int32 k = 0; k < Path.Num(); ++k)
		{
			const float L = FVector2D::Distance(P, Path[k]);
			if (L >= Reach)
			{
				return P + (Path[k] - P) * (Reach / FMath::Max(L, 1.f));
			}
			Reach -= L;
			P = Path[k];
		}
		return P;
	};
	FVector2D Aim = AlongWay(Look);
	if (!Fleet->LineOpen(Pos, Aim))
	{
		Aim = Path[0];          // (the shore between it and that: for the corner itself)
	}
	const bool bCreep = bLegStop && Path.Num() == 1 && Dist < 450.f;        // the last of the way: straight to the spot, whichever way it heads
	// (2026-11-30) other ships, seen five seconds ahead: head on, both keep a ship's breadth to starboard of their
	// way; overtaking, it keeps that far off the other's side at its pace; one lying still it passes the same way;
	// crossing, the one that has the other on its starboard side gives way (slows, and passes astern of it)
	const FVector2D Fwd0 = Dir2D(Yaw0);
	float Bias = 0.f, Cap = Cruise;
	bool bShipAhead = false;            // (another hull hard by its bow)
	for (const FNear& N : Near)
	{
		const float Now = HullGap(Pos, Yaw0, MyPlan, N.At, N.Yaw, N.Ship->Plan());
		bShipAhead = bShipAhead || (Now < 300.f && FVector2D::DotProduct(Fwd0, N.At - Pos) > 0.f);
		float Soon = Now;
		for (const float Tau : { 0.75f, 1.5f, 2.5f, 3.5f, 5.f })
		{
			Soon = FMath::Min(Soon, HullGap(Pos + Fwd0 * (bAstern ? -Speed : Speed) * Tau, Yaw0, MyPlan, N.At + N.Vel * Tau, N.Yaw, N.Ship->Plan()));
		}
		if (Soon > 600.f || Soon >= Now - 1.f)
		{
			continue;               // (clear, or not closing)
		}
		const FVector2D D = N.At - Pos;
		const float Side = Fwd0.X * D.Y - Fwd0.Y * D.X;        // > 0: it lies to starboard
		const float Ahead = FVector2D::DotProduct(Fwd0, D);
		const float Rel = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw0, N.Yaw));
		if (!N.bMoving || (Rel < 50.f && Ahead > 0.f))
		{
			LaneSide = Side > 0.f ? -1.f : 1.f;
			LaneT = 3.f;
			Cap = FMath::Min(Cap, N.bMoving ? FMath::Max(N.Vel.Size() * 0.9f, 150.f) : Cruise * 0.5f);
		}
		else if (Rel > 135.f)
		{
			LaneSide = 1.f;
			LaneT = 3.f;
			Cap = FMath::Min(Cap, Cruise * 0.6f);
		}
		else if (Rel >= 50.f && Side > 0.f)
		{
			Bias += 30.f;
			Cap = FMath::Min(Cap, Cruise * 0.25f);
		}
	}
	LaneT = FMath::Max(LaneT - Dt, 0.f);
	if (LaneT > 0.f && !bCreep)
	{
		// its way further on, shifted a ship's breadth and more to that side (less where the water is narrower; none
		// where there is no room: it waits for the other, or slips by in the end)
		const FVector2D Far = AlongWay(FMath::Max(Look, 1500.f));
		const FVector2D Dir = (Far - Pos).GetSafeNormal();
		const FVector2D Right(-Dir.Y, Dir.X);
		for (const float Off : { LaneOffset, LaneOffset * 0.6f })
		{
			const FVector2D P = Far + Right * (LaneSide * Off);
			if (Fleet->IsOpen(P) && Fleet->RoomAt(P) > FMath::Min(900.f, Fleet->RoomAt(Far)) && Fleet->LineOpen(Pos, P))
			{
				Aim = P;
				break;
			}
		}
	}
	const FVector2D ToAim = Aim - Pos;
	float Want = FMath::RadiansToDegrees(FMath::Atan2(ToAim.Y, ToAim.X));
	Want += FMath::Clamp(Bias, -50.f, 50.f);
	// (2026-11-30) its way lies astern and there is no room to swing round where it lies (a slip between a pier and
	// the shore): it backs out stern first, slowly, to water where it can turn
	const float ErrAhead = FMath::FindDeltaAngleDegrees(Yaw, Want);
	// (which way can it swing round to its way where it lies? Its hull turned by steps of 30 degrees all clear, the
	// short way round first; 0: neither)
	auto CanSwing = [this, &Fits, &Pos, Yaw0, ErrAhead, RoomHere]()
	{
		const float Short = ErrAhead >= 0.f ? 1.f : -1.f;
		if (RoomHere > Plan().StemX + 300.f)
		{
			return Short;
		}
		for (const float Dir : { Short, -Short })
		{
			const float Need = Dir * ErrAhead > 0.f ? FMath::Abs(ErrAhead) : 360.f - FMath::Abs(ErrAhead);
			bool bClear = true;
			for (float A = 30.f; A < Need + 29.f && bClear; A += 30.f)
			{
				bClear = Fits(Pos, Yaw0 + Dir * FMath::Min(A, Need));
			}
			if (bClear)
			{
				return Dir;
			}
		}
		return 0.f;
	};
	AsternBan = FMath::Max(AsternBan - Dt, 0.f);
	AsternCheck -= Dt;
	if (!bAstern && !bCreep && AsternBan <= 0.f && FMath::Abs(ErrAhead) > 110.f && Speed < 200.f && AsternCheck <= 0.f)
	{
		AsternCheck = 0.3f;
		SwingDir = CanSwing();
		if (SwingDir == 0.f)
		{
			bAstern = true;
			AsternFrom = Pos;
			AsternClear = 0.f;
			Speed = 0.f;
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: no room to turn at %.0f %.0f: it goes astern"), *GetName(), Pos.X, Pos.Y);
		}
	}
	else if (bAstern)
	{
		// (room to swing: a little further astern, a ship's beam more, and it turns)
		if (AsternCheck <= 0.f)
		{
			SwingDir = CanSwing();
			AsternClear = SwingDir != 0.f ? AsternClear + 0.3f : 0.f;
		}
		if (FMath::Abs(ErrAhead) < 70.f || bCreep || FVector2D::Distance(Pos, AsternFrom) > 4000.f || AsternClear > 1.2f)
		{
			bAstern = false;
			AsternBan = 5.f;
			Speed = 0.f;
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: room to turn at %.0f %.0f, %.0f m astern"), *GetName(), Pos.X, Pos.Y, FVector2D::Distance(Pos, AsternFrom) / 100.f);
		}
	}
	AsternCheck = AsternCheck <= 0.f ? 0.3f : AsternCheck;
	// (swinging round a long way, it keeps turning the way it found clear, not whichever is shorter from moment to moment)
	SwingDir = FMath::Abs(ErrAhead) > 60.f ? SwingDir : 0.f;
	const float Err = bAstern ? FMath::FindDeltaAngleDegrees(Yaw, Want + 180.f)
		: (SwingDir != 0.f ? SwingDir * (SwingDir * ErrAhead > 0.f ? FMath::Abs(ErrAhead) : 360.f - FMath::Abs(ErrAhead)) : ErrAhead);
	// it turns as it goes, quicker the slower it is (2026-12-01, the owner: "more nimble ... turn on its axis": 45
	// degrees a second at full way, 90 lying still); its way well off its bow (PivotAngle), it stops and turns on its
	// own axis rather than sweeping round in a wide arc; off its heading less than that it loses way in proportion
	const float Turn = FMath::Lerp(PivotRate, TurnRate, FMath::Clamp(Speed / Cruise, 0.f, 1.f)) * (bAstern ? 0.6f : 1.f);
	if (!bCreep)
	{
		Yaw += FMath::Clamp(Err, -Turn * Dt, Turn * Dt);
	}
	const float OffBow = FMath::Abs(Err);
	float Target = FMath::Min(Cap, bAstern ? AsternSpeed * FMath::Clamp(1.f - OffBow / 60.f, 0.3f, 1.f)
		: Cruise * FMath::Clamp(1.f - (OffBow - 10.f) / FMath::Max(PivotAngle - 10.f, 1.f), 0.f, 1.f));
	// (2026-11-30) the corners ahead: slow enough by each to swing round it within the room there (its turning circle
	// grows with its speed), braking for it in good time
	{
		const float Wt = FMath::DegreesToRadians(TurnRate), Wp = FMath::DegreesToRadians(PivotRate);
		float Ahead = Dist;
		for (int32 i = 0; i + 1 < Path.Num() && i < 4 && Ahead < 6000.f; ++i)
		{
			const FVector2D In = (Path[i] - (i == 0 ? PathFrom : Path[i - 1])).GetSafeNormal();
			const FVector2D Out = (Path[i + 1] - Path[i]).GetSafeNormal();
			const float Theta = FMath::Acos(FMath::Clamp(FVector2D::DotProduct(In, Out), -1.f, 1.f));
			if (Theta > 0.1f)
			{
				const float Spare = FMath::Max(Fleet->RoomAt(Path[i]) - Plan().HalfBeam, 200.f);
				const float R = Spare / FMath::Max(1.f / FMath::Max(FMath::Cos(Theta * 0.5f), 0.05f) - 1.f, 0.01f);
				// (the speed whose turning circle is R: v = R w(v), w going from Wp lying still to Wt at full way)
				const float VCorner = FMath::Max(R * Wp / (1.f + R * FMath::Max(Wp - Wt, 0.f) / Cruise), 120.f);
				Target = FMath::Min(Target, FMath::Sqrt(FMath::Square(VCorner) + 2.f * Accel * 1.5f * Ahead));
			}
			Ahead += FVector2D::Distance(Path[i], Path[i + 1]);
		}
	}
	if (bLegStop)
	{
		Target = FMath::Min(Target, FMath::Sqrt(2.f * Accel * FMath::Max(Left - 30.f, 0.f)) + 50.f);
	}
	if (bPatrol && Path.Num() == 1)
	{
		Target = FMath::Min(Target, FMath::Sqrt(FMath::Square(200.f) + 2.f * Accel * 1.5f * FMath::Max(Dist - 700.f, 0.f)));     // (a patrol turns back there)
	}
	if (SwingDir != 0.f && !bAstern && RoomHere <= Plan().StemX + 300.f)
	{
		Target = FMath::Min(Target, 40.f);      // (swinging round where there is just room: about where it lies)
	}
	if (bCreep)
	{
		Target = FMath::Min(Target, 160.f);
	}
	Speed = Speed < Target ? FMath::Min(Speed + Accel * Dt, Target) : FMath::Max(Speed - Accel * BrakeScale * Dt, Target);
	const FVector2D Step = (bCreep ? To.GetSafeNormal() : Dir2D(Yaw) * (bAstern ? -1.f : 1.f)) * FMath::Min(Speed * Dt, bCreep ? Dist : 1e9f);
	const FVector2D Next = Pos + Step;
	// the way it would go, else the first of these the shore leaves it: turn where it lies; on as it heads (toward
	// where it goes); sideways away from the shore; astern turning; straight astern (a ship hard by a quay works its way
	// off it so). Stuck long, it may swing round where it lies whatever its ends brush (as before batch 4)
	const FVector2D Ahead = Pos + Fwd0 * FMath::Max(Speed, 120.f) * Dt;
	const FVector2D Astern = Pos - Fwd0 * 100.f * Dt;
	FVector2D Land;
	const bool bLand = Fleet->NearestLand(Pos, 1500.f, Land);
	const FVector2D Off = bLand ? Pos + (Pos - Land).GetSafeNormal() * 120.f * Dt : Pos;
	const bool bTurn = Yaw != Yaw0;
	const bool bToward = FVector2D::DotProduct(Fwd0, To) > 0.f;
	bool bShipHeld = false, bShoreHeld = false;
	if (Fits(Next, Yaw) && ShipsClear(Next, Yaw))
	{
		Loc.X = Next.X;
		Loc.Y = Next.Y;
	}
	else if (bAstern && Fits(Next, Yaw))
	{
		bShipHeld = true;           // (a ship astern of it: it waits)
		Speed = 0.f;
		Yaw = Yaw0;
	}
	else if (bAstern)
	{
		// held going astern: as it used to, it works its way out (below), and tries astern again in a while
		bShoreHeld = true;
		bAstern = false;
		AsternBan = 3.f;
		Speed = 0.f;
		Yaw = Yaw0;
	}
	else if (Fits(Next, Yaw))
	{
		// another ship in the way: it waits (turning to its course if it can), and gives up its stop by it
		bShipHeld = true;
		Speed = 0.f;
		Yaw = bTurn && Fits(Pos, Yaw) && ShipsClear(Pos, Yaw) ? Yaw : Yaw0;
	}
	else if (bCreep)
	{
		// the last few metres to the spot, and the hull will not lie there: it stops where it is
		SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw0, 0.f));
		Arrive();
		return;
	}
	else
	{
		bShoreHeld = true;
		const FVector2D Creep = Pos + Dir2D(Yaw) * 120.f * Dt;
		if (bTurn && ((Fits(Pos, Yaw) && ShipsClear(Pos, Yaw)) || bForceTurn))
		{
			Speed = 0.f;
		}
		else if (bTurn && Fits(Creep, Yaw) && ShipsClear(Creep, Yaw))
		{
			// (2026-12-01) no room to turn on its axis there: it turns as it creeps ahead
			Speed = 120.f;
			Loc.X = Creep.X;
			Loc.Y = Creep.Y;
		}
		else if (bToward && Fits(Ahead, Yaw0) && ShipsClear(Ahead, Yaw0))
		{
			Yaw = Yaw0;
			Speed = FMath::Max(Speed * 0.9f, 120.f);
			Loc.X = Ahead.X;
			Loc.Y = Ahead.Y;
		}
		else if (bLand && Fits(Off, Yaw0) && ShipsClear(Off, Yaw0))
		{
			Yaw = Yaw0;
			Speed = 0.f;
			Loc.X = Off.X;
			Loc.Y = Off.Y;
		}
		else if (bTurn && Fits(Astern, Yaw) && ShipsClear(Astern, Yaw))
		{
			Speed = 0.f;
			Loc.X = Astern.X;
			Loc.Y = Astern.Y;
		}
		else if (Fits(Astern, Yaw0) && ShipsClear(Astern, Yaw0))
		{
			Yaw = Yaw0;
			Speed = 0.f;
			Loc.X = Astern.X;
			Loc.Y = Astern.Y;
		}
		else
		{
			Yaw = Yaw0;             // (hard against the shore every way)
			Speed = 0.f;
		}
	}
	SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
	ShipWait = bShipHeld ? ShipWait + Dt : 0.f;
	if (bShipHeld && ShipWait > 1.5f && ShipWait - Dt <= 1.5f && !(bLegStop && Left < 3500.f))
	{
		// a ship lying in its way (or not giving way): a way round it, from here (and, the ship lying where it was to
		// stop, to water beside it)
		FVector2D Goal = Path.Last();
		FVector2D Free;
		if (bLegStop && Fleet->ShipIn(Goal, Plan().StemX + 200.f, this) && Fleet->GoalNear(Pos, Goal, 15000.f, 1250.f, 3500.f, this, Free))
		{
			Goal = Free;
		}
		TArray<FVector2D> Again;
		if (Fleet->FindRoute(Pos, Goal, Again, this) && Again.Num() > 0)
		{
			Path = MoveTemp(Again);
			PathFrom = Pos;
			if (Path.Num() > 1 && FVector2D::Distance(Path[0], Pos) < 400.f)
			{
				Path.RemoveAt(0);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: a ship in its way at %.0f %.0f: round it (%d corner(s))"), *GetName(), Pos.X, Pos.Y, Path.Num());
		}
	}
	// (2026-11-30) by the end of its course and held there (the shore, or a ship lying where it was to stop): that is
	// where it stops (and docks, if it was to), at once rather than after a long while
	if (bLegStop && ((((bShipHeld && ShipWait > 1.f) || bShipAhead) && Left < 3500.f) || (Path.Num() == 1 && bShoreHeld && Left < 2500.f && Blocked > 1.5f)))
	{
		Arrive();
		return;
	}
	// getting on? (the way still to go shorter by a metre within a while; working off a quay counts as long as it takes)
	if (Left < BestLeft - 100.f)
	{
		BestLeft = Left;
		Blocked = 0.f;
		return;
	}
	if (bShipHeld)
	{
		return;                     // (waiting for a ship is no shore holding it)
	}
	Blocked += Dt;
	if (Blocked < 5.f)
	{
		return;
	}
	// held by the shore for a while: by the end of its course, that is where it stops (and docks, if it was to); else
	// it backs off to deep water and sails on from there; then it may swing round whatever its ends brush; then it
	// gives up
	Blocked = 0.f;
	BestLeft = TNumericLimits<float>::Max();
	++Trip.Holds;
	if (Path.Num() == 1 && Left < 2500.f)
	{
		Arrive();
		return;
	}
	FVector2D Deep;
	if (++Escapes <= 2 && Fleet->NearestDeep(Pos, 2000.f, Deep) && FVector2D::Distance(Deep, Pos) > 50.f)
	{
		TArray<FVector2D> Again;
		if (Fleet->FindRoute(Deep, Path.Last(), Again, this))
		{
			Path = MoveTemp(Again);
		}
		Path.Insert(Deep, 0);
		bCastingOff = true;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: the shore holds it at %.0f %.0f: it backs off to %.0f %.0f (%d)"), *GetName(), Pos.X, Pos.Y, Deep.X, Deep.Y, Escapes);
		return;
	}
	if (!bForceTurn)
	{
		bForceTurn = true;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: the shore holds it at %.0f %.0f: it swings round where it lies"), *GetName(), Pos.X, Pos.Y);
		return;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: the shore holds it at %.0f %.0f: it stops there"), *GetName(), Pos.X, Pos.Y);
	if (Human(this, Team))
	{
		Alert(this, TEXT("The ship cannot get through there"), GetActorLocation(), Team);
	}
	FinishSailing();
}

void AVLTroopShip::TickApart(float Dt)
{
	ApartCheck -= Dt;
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Fleet || !IsAfloat() || IsSailing() || Walks.Num() > 0 || (!bApart && ApartCheck > 0.f))
	{
		bApart = bApart && !IsSailing();
		return;
	}
	ApartCheck = 0.25f;
	const FVector2D Pos(GetActorLocation());
	const float Yaw = GetActorRotation().Yaw;
	// the hulls overlapping its own, of ships it gives way to (one sailing gets clear itself: TickSailing slips past)
	TArray<const AVLTroopShip*, TInlineAllocator<4>> Over;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		const AVLTroopShip* O = S.Get();
		if (!O || O == this || !O->IsAfloat() || (O->IsSailing() && !O->bDocking) || FVector::DistSquared2D(O->GetActorLocation(), GetActorLocation()) > FMath::Square(4000.f)
			|| HullGap(Pos, Yaw, Plan(), FVector2D(O->GetActorLocation()), O->GetActorRotation().Yaw, O->Plan()) >= (bApart ? 40.f : 0.f))
		{
			continue;
		}
		// who gives way: the one not landed; else the smaller; else the one made later
		const bool bMine = (bLanded != O->bLanded) ? !bLanded : (GetCapacity() != O->GetCapacity() ? GetCapacity() < O->GetCapacity() : GetUniqueID() > O->GetUniqueID());
		if (bMine || O->bDocking)
		{
			Over.Add(O);
		}
	}
	if (Over.Num() == 0)
	{
		if (bApart)
		{
			bApart = false;
			UpdateLanding();
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s is clear of the hull it lay in, at %.0f %.0f%s"), *GetName(), Pos.X, Pos.Y, bLanded ? TEXT(" (landed)") : TEXT(""));
		}
		return;
	}
	auto Gap = [this, Yaw, &Over](const FVector2D& P)
	{
		float G = TNumericLimits<float>::Max();
		for (const AVLTroopShip* O : Over)
		{
			G = FMath::Min(G, HullGap(P, Yaw, Plan(), FVector2D(O->GetActorLocation()), O->GetActorRotation().Yaw, O->Plan()));
		}
		return G;
	};
	// a step of 1.5 m/s the way (of 16) that parts the hulls most, onto no more ground than its hull lies over now
	const float Step = 150.f * Dt;
	const float Now = Gap(Pos);
	const int32 Aground = Fleet->HullAground(Pos, Yaw, &Plan());
	FVector2D Best = Pos;
	float BestGap = Now;
	for (int32 k = 0; k < 16; ++k)
	{
		const FVector2D P = Pos + Dir2D(k * 22.5f) * Step;
		const float G = Gap(P);
		if (G > BestGap + 0.01f && Fleet->HullAground(P, Yaw, &Plan()) <= Aground)
		{
			BestGap = G;
			Best = P;
		}
	}
	if (Best == Pos)
	{
		// (keels crossing: no small step parts them by the measure) away from the other's keel, square to it, toward the
		// side its own middle lies on; else straight away from the other's middle; else either way abeam
		const FVector2D OPos(Over[0]->GetActorLocation());
		const FVector2D OFwd = Dir2D(Over[0]->GetActorRotation().Yaw);
		const FVector2D D = Pos - OPos;
		FVector2D Sq = D - OFwd * FVector2D::DotProduct(D, OFwd);
		Sq = Sq.SizeSquared() > 1.f ? Sq.GetSafeNormal() : FVector2D(-OFwd.Y, OFwd.X);
		const FVector2D MySide(-Dir2D(Yaw).Y, Dir2D(Yaw).X);
		for (const FVector2D& Way : { Sq, D.GetSafeNormal(), MySide, -MySide, -Sq })
		{
			const FVector2D P = Pos + Way * Step;
			if (!Way.IsNearlyZero() && Fleet->HullAground(P, Yaw, &Plan()) <= Aground)
			{
				Best = P;
				break;
			}
		}
	}
	if (!bApart)
	{
		bApart = true;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s lies in %s's hull (%.0f cm): it draws off"), *GetName(), *Over[0]->GetName(), -Now);
	}
	if (Best != Pos)
	{
		SetActorLocation(FVector(Best.X, Best.Y, GetActorLocation().Z));
		if (bLanded)
		{
			bLanded = false;        // (its gangplank up while it moves: laid again once it is clear, UpdateLanding)
			PlacePlank();
		}
	}
}

// ------------------------------------------------------------------------------------------------ docking

bool AVLTroopShip::HullNear(const FVector2D& P, float Margin) const
{
	auto Near = [&](const FTransform& Xf)
	{
		const FVector L = Xf.InverseTransformPosition(FVector(P.X, P.Y, GetActorLocation().Z));
		return L.X > Plan().SternX - Margin && L.X < Plan().StemX + Margin && FMath::Abs(L.Y) < Plan().HalfBeam + Margin;
	};
	// (batch 4) a ship sliding into a berth has it: nobody else is given it meanwhile
	return Near(GetActorTransform()) || (bDocking && Near(FTransform(FRotator(0.f, DockToYaw, 0.f), FVector(DockTo.X, DockTo.Y, GetActorLocation().Z))));
}

bool AVLTroopShip::Dock()
{
	if (VLNet::IsClient(this))
	{
		return CanDock() && NetSend(EVLNetShipAsk::Dock);      // (the host's copy has the berth)
	}
	const UVLFleet* Fleet = UVLFleet::Get(this);
	FVLBerth Berth;
	if (bLanded || bDocking || !Fleet || !UVLFleet::Get(this)->EnsureChart(SeaZ) || !Fleet->FindBerth(FVector2D(GetActorLocation()), DockRange, FVector2D(GetActorLocation()), this, Berth))
	{
		return false;
	}
	TripBegin(TEXT("dock"), Berth.At);
	StartDock(Berth);
	return true;
}

bool AVLTroopShip::DockNear(const FVector& Prefer, float Radius)
{
	if (VLNet::IsClient(this))
	{
		return Dock();
	}
	UVLFleet* Fleet = UVLFleet::Get(this);
	FVLBerth Berth;
	if (bLanded || bDocking || !Fleet || !Fleet->EnsureChart(SeaZ) || !Fleet->FindBerth(FVector2D(GetActorLocation()), Radius, FVector2D(Prefer), this, Berth))
	{
		return false;
	}
	TripBegin(TEXT("dock"), Berth.At);
	StartDock(Berth);
	return true;
}

void AVLTroopShip::StartDock(const FVLBerth& Berth)
{
	const UVLFleet* Fleet = UVLFleet::Get(this);
	ClearCourse();
	Speed = 0.f;
	DockFrom = FVector2D(GetActorLocation());
	DockFromYaw = GetActorRotation().Yaw;
	DockTo = Fleet ? Fleet->Snug(Berth, &Plan(), this) : Berth.At;
	DockToYaw = DockFromYaw + FMath::FindDeltaAngleDegrees(DockFromYaw, Berth.Yaw);       // (the short way round)
	DockShore = Berth.Shore;
	// (2026-12-02) a harbour's slip: first to its mouth, lined up with the fingers (the eased move below, to DockAim), then
	// straight in, bow first (TickDock's glide); already lined up in its lane: the glide at once
	DockSlip = Fleet && Fleet->GetSlips().IsValidIndex(Berth.Slip) ? Berth.Slip : INDEX_NONE;
	DockPhase = 0;
	DockAim = DockSlip != INDEX_NONE ? Berth.Mouth : DockTo;
	DockAimYaw = DockToYaw;
	GlideT = 0.f;
	GlidePierHits = 0;
	if (DockSlip != INDEX_NONE)
	{
		const FVLSlip& S = Fleet->GetSlips()[DockSlip];
		const float Along = S.AlongOf(DockFrom);
		if (FMath::Abs(S.AcrossOf(DockFrom) - S.AcrossOf(DockTo)) < 60.f && FMath::Abs(DockToYaw - DockFromYaw) < 8.f
			&& Along < S.AlongOf(DockAim) + 300.f && Along > S.AlongOf(DockTo) - 50.f)
		{
			DockPhase = 1;
			DockAim = DockFrom;
		}
	}
	const float Dist = FVector2D::Distance(DockFrom, DockAim);
	const float Swing = FMath::Abs(DockToYaw - DockFromYaw);
	// quick: a second for a berth beside it, a second and a half from the edge of its range or right round
	DockDur = FMath::Clamp(DockSecondsMin + (DockSecondsMax - DockSecondsMin) * FMath::Max(Dist / DockRange, Swing / 180.f), DockSecondsMin, DockSecondsMax);
	// While it swings its ends reach toward the land: it stands off by what the swing needs and comes in as it
	// straightens (so no end passes through a quay's corner)
	const float Off = FVector2D::DotProduct(DockFrom - DockAim, -DockShore);       // how far out it starts
	const float Need = FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Swing))) * Plan().StemX * 0.9f + (Swing > 90.f ? Plan().StemX * 0.9f : 0.f);
	DockBulge = FMath::Clamp(Need - FMath::Max(Off, 0.f), 0.f, 1200.f);
	DockT = 0.f;
	if (DockPhase == 1)
	{
		GlideDur = FMath::Clamp(FVector2D::Distance(DockAim, DockTo) / FMath::Max(SlipGlideSpeed, 100.f), SlipSecondsMin, SlipSecondsMax);
	}
	// (2026-12-02) the move to a slip's mouth would sweep its hull over a pier or the quay (it lies by the T pier on its
	// far side, behind a finger: the AI's ferry once swung its bow over the T pier's head): it sails to the mouth first,
	// round what is in the way, and lines up from there (once a slip: then the move whatever it sweeps)
	if (DockSlip != INDEX_NONE && DockPhase == 0 && SlipDetour != DockSlip)
	{
		const int32 Base = PierHitsAt(DockFrom, DockFromYaw);
		bool bSweeps = false;
		for (int32 i = 1; i <= 12 && !bSweeps; ++i)
		{
			FVector2D P;
			float Y;
			DockPose0(i / 12.f, P, Y);
			bSweeps = PierHitsAt(P, Y) > Base;
		}
		const FVector2D Mouth = DockAim;
		const FVector2D Lie = DockTo;
		const int32 Slip = DockSlip;
		if (bSweeps && StartLeg(FVector(Mouth.X, Mouth.Y, SeaZ), true))
		{
			SlipDetour = Slip;
			bLegDock = true;
			LegTarget = FVector(Lie.X, Lie.Y, SeaZ);
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s sails to the mouth of slip %d first (%.0f m): the move there would sweep its hull over a pier"), *GetName(), Slip, FVector2D::Distance(DockFrom, Mouth) / 100.f);
			return;
		}
	}
	SlipDetour = INDEX_NONE;
	bDocking = true;
	bCanDock = false;
	bLanded = false;
	bPlankIn = false;
	Plank->SetVisibility(false);
	bLand2 = false;
	if (Plank2) { Plank2->SetVisibility(false); }
	if (DockSlip != INDEX_NONE)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s docks in slip %d: %s%.1f m and %.0f degrees to its mouth at %.0f %.0f, then %.1f m straight in to %.0f %.0f (yaw %.0f)"), *GetName(), DockSlip,
			DockPhase == 1 ? TEXT("lined up in its lane already; ") : TEXT(""), Dist / 100.f, Swing, DockAim.X, DockAim.Y, FVector2D::Distance(DockAim, DockTo) / 100.f, DockTo.X, DockTo.Y, Berth.Yaw);
		return;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s docks: %.1f m and %.0f degrees to its berth at %.0f %.0f (yaw %.0f), in %.2f s"), *GetName(), Dist / 100.f, Swing, DockTo.X, DockTo.Y, Berth.Yaw, DockDur);
}

namespace
{
	/** (2026-12-02) The slips' glide, 0..1 over 0..1: its way rises from nothing to its most at 30% of the time and dies
	 *  away to nothing at the end (a ship gathering way, then letting it run off as it comes in). */
	float GlideEase(float T)
	{
		constexpr float A = 0.3f;
		T = FMath::Clamp(T, 0.f, 1.f);
		return T < A ? T * T / A : A + 2.f * (T - A) - FMath::Square(T - A) / (1.f - A);
	}
}

int32 AVLTroopShip::GetSlip() const
{
	if (bDocking && DockSlip != INDEX_NONE)
	{
		return DockSlip;
	}
	if (bSlipOut)
	{
		return OutSlip;
	}
	const UVLFleet* Fleet = UVLFleet::Get(this);
	return Fleet ? Fleet->SlipAt(FVector2D(GetActorLocation()), GetActorRotation().Yaw, Plan()) : INDEX_NONE;
}

int32 AVLTroopShip::PierHits() const
{
	return PierHitsAt(FVector2D(GetActorLocation()), GetActorRotation().Yaw);
}

int32 AVLTroopShip::PierHitsAt(const FVector2D& At, float Yaw) const
{
	// the hull's outline every 2 m or so along each side, its stem and its stern: a trace down from over its rail to its
	// keel meets a pier's deck, a quay, a pile (anything standing above the water; the sea bed under it does not count)
	const UWorld* World = GetWorld();
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!World || !Fleet)
	{
		return 0;
	}
	const FVLShipPlan& P = Plan();
	const FTransform Xf(FRotator(0.f, Yaw, 0.f), FVector(At.X, At.Y, SeaZ));
	TArray<FVector2D, TInlineAllocator<32>> Pts;
	Pts.Add(FVector2D(P.StemX - 20.f, 0.f));
	Pts.Add(FVector2D(P.SternX + 20.f, 0.f));
	for (int32 i = 0; i <= 10; ++i)
	{
		const float X = FMath::Lerp(P.SternX + 60.f, P.StemX - 120.f, i / 10.f);
		const float W = P.HalfBeam - 15.f;
		Pts.Add(FVector2D(X, W));
		Pts.Add(FVector2D(X, -W));
	}
	int32 Hits = 0;
	FHitResult Hit;
	for (const FVector2D& L : Pts)
	{
		const FVector W = Xf.TransformPosition(FVector(L, 0.f));
		if (World->LineTraceSingleByChannel(Hit, FVector(W.X, W.Y, SeaZ + 400.f), FVector(W.X, W.Y, SeaZ - P.Draught), ECC_Visibility, Fleet->ChartProbe()) && Hit.ImpactPoint.Z > SeaZ - 30.f)
		{
			++Hits;
		}
	}
	return Hits;
}

void AVLTroopShip::GlideRecord(float Dt)
{
	GlideCheck -= Dt;
	if (GlideCheck <= 0.f)
	{
		GlideCheck = 0.1f;
		GlidePierHits = FMath::Max(GlidePierHits, PierHits());
	}
}

void AVLTroopShip::TickSlipOut(float Dt)
{
	// straight out of the slip as it lies (astern: its bow is to the quay), eased, to its mouth; then its course
	GlideT += Dt;
	GlideRecord(Dt);
	const float T = FMath::Clamp(GlideT / FMath::Max(GlideDur, 0.1f), 0.f, 1.f);
	const FVector2D Pos = FMath::Lerp(OutFrom, OutTo, GlideEase(T));
	SetActorLocation(FVector(Pos.X, Pos.Y, SeaZ));
	if (T >= 1.f)
	{
		bSlipOut = false;
		Speed = 0.f;
		PathFrom = OutTo;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s is out of slip %d in %.2f s, at its mouth %.0f %.0f (hull over a pier at %d point(s) at most on the way): on its course"), *GetName(), OutSlip, GlideT, OutTo.X, OutTo.Y, GlidePierHits);
		OutSlip = INDEX_NONE;
	}
}

void AVLTroopShip::DockPose0(float T, FVector2D& OutPos, float& OutYaw) const
{
	// fast in, settling at the end. The turn is done by three quarters of the move; along the shore it goes with the
	// move; toward the shore it comes in last (a slip: to its mouth, lined up with its fingers)
	auto Out3 = [](float X) { const float I = 1.f - FMath::Clamp(X, 0.f, 1.f); return 1.f - I * I * I; };
	const float Along = Out3(T), Turn = Out3(T / 0.75f), In = FMath::SmoothStep(0.2f, 1.f, T);
	const FVector2D Delta = DockAim - DockFrom;
	const FVector2D Tangent(-DockShore.Y, DockShore.X);
	const float DAlong = FVector2D::DotProduct(Delta, Tangent), DIn = FVector2D::DotProduct(Delta, DockShore);
	OutPos = DockFrom + Tangent * (DAlong * Along) + DockShore * (DIn * In);
	OutPos -= DockShore * (DockBulge * FMath::Sin(PI * FMath::Min(T / 0.8f, 1.f)) * (1.f - In * 0.5f));
	OutYaw = FMath::Lerp(DockFromYaw, DockAimYaw, Turn);
}

void AVLTroopShip::TickDock(float Dt)
{
	if (DockPhase == 1)
	{
		// (2026-12-02) the slip: straight in along it, bow first, from its mouth to where it lies, eased
		GlideT += Dt;
		GlideRecord(Dt);
		const float G = FMath::Clamp(GlideT / FMath::Max(GlideDur, 0.1f), 0.f, 1.f);
		const FVector2D Pos = FMath::Lerp(DockAim, DockTo, GlideEase(G));
		SetActorLocationAndRotation(FVector(Pos.X, Pos.Y, SeaZ), FRotator(0.f, DockToYaw, 0.f));
		if (G < 1.f)
		{
			return;
		}
		DockT += GlideT;
	}
	else
	{
		DockT += Dt;
		if (DockSlip != INDEX_NONE)
		{
			GlideRecord(Dt);        // (the record: its hull over a pier as it lines up at the mouth, too)
		}
	}
	if (DockPhase == 0)
	{
		const float T = FMath::Clamp(DockT / FMath::Max(DockDur, 0.1f), 0.f, 1.f);
		FVector2D Pos;
		float Yaw;
		DockPose0(T, Pos, Yaw);
		SetActorLocationAndRotation(FVector(Pos.X, Pos.Y, SeaZ), FRotator(0.f, Yaw, 0.f));
		if (T < 1.f)
		{
			return;
		}
		if (DockSlip != INDEX_NONE)
		{
			// lined up at the slip's mouth: now straight in
			SetActorLocationAndRotation(FVector(DockAim.X, DockAim.Y, SeaZ), FRotator(0.f, DockAimYaw, 0.f));
			DockPhase = 1;
			GlideT = 0.f;
			GlideDur = FMath::Clamp(FVector2D::Distance(DockAim, DockTo) / FMath::Max(SlipGlideSpeed, 100.f), SlipSecondsMin, SlipSecondsMax);
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s lined up at the mouth of slip %d in %.2f s: in it goes (%.1f m, %.2f s)"), *GetName(), DockSlip, DockT, FVector2D::Distance(DockAim, DockTo) / 100.f, GlideDur);
			return;
		}
	}
	{
		bDocking = false;
		LastDockSeconds = DockT;
		SettleClock = 0.f;
		SetActorLocationAndRotation(FVector(DockTo.X, DockTo.Y, SeaZ), FRotator(0.f, FRotator::NormalizeAxis(DockToYaw), 0.f));
		UpdateLanding();
		PlankClock = 0.f;           // the gangplank drops now
		PlacePlank();
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s docked in %.2f s at %s, yaw %.0f: %s"), *GetName(), LastDockSeconds, *GetActorLocation().ToCompactString(), GetActorRotation().Yaw,
			bLanded ? *FString::Printf(TEXT("landed, its %s side to the land, gangplank to %s"), LandSide > 0 ? TEXT("starboard") : TEXT("port"), *LandPoint.ToCompactString()) : TEXT("off the shore"));
		if (DockSlip != INDEX_NONE)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s lies in slip %d: glided in in %.2f s, its hull over a pier at %d point(s) at most on the way, %d now"), *GetName(), DockSlip, GlideT, GlidePierHits, PierHits());
		}
		DockPhase = 0;
		if (Plan().bTwoGates && bLanded)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s: %s"), *GetName(), bLand2 ? *FString::Printf(TEXT("two gangplanks out, the second to %s"), *LandPoint2.ToCompactString())
				: *FString::Printf(TEXT("ONE gangplank out (its %s entry port's): the other reaches no ground here"), LandGate == 1 ? TEXT("fore") : TEXT("after")));
		}
	}
}

bool AVLTroopShip::GateGround(float GateX, int32 Side, FVector& OutGround, float& OutDist) const
{
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt())
	{
		return false;
	}
	const FVLShipPlan& P = Plan();
	const FTransform Xf = GetActorTransform();
	const FVector Gate = Xf.TransformPosition(FVector(GateX, Side * P.GateY, P.GateZ));
	const int32 Node = Grid->NearestNode(Gate, 14, Grid->MainRegion());
	if (Node == INDEX_NONE)
	{
		return false;
	}
	const FVector N = Grid->NodePos(Node);
	const FVector Local = Xf.InverseTransformPosition(N);
	OutDist = FVector::Dist2D(N, Gate);
	OutGround = N;
	// ground a gangplank reaches: beside the hull on the port's own side, not far over or under its sill
	return OutDist < PlankReach && Local.Y * Side > P.HalfBeam - 30.f && N.Z - Gate.Z > -LandDown && N.Z - Gate.Z < LandUp;
}

void AVLTroopShip::UpdateLanding()
{
	bLanded = false;
	bLand2 = false;
	LandGate = 0;
	UVLGrid* Grid = UVLGrid::Get(this);
	if (Grid && Grid->EnsureBuilt() && !IsSailing() && !bPlankIn)
	{
		// the side whose entry port has the shortest gangplank; a ship with two ports a side: the side where both reach
		// the ground before one where only one does
		const FVLShipPlan& P = Plan();
		float Best = TNumericLimits<float>::Max();
		for (const int32 Side : { 1, -1 })
		{
			FVector G[2];
			float D[2] = { 0.f, 0.f };
			const bool bA = GateGround(P.GateX, Side, G[0], D[0]);
			const bool bB = P.bTwoGates && GateGround(P.Gate2X, Side, G[1], D[1]) && (!bA || FVector::DistSquared2D(G[0], G[1]) > FMath::Square(200.f));
			if (!bA && !bB)
			{
				continue;
			}
			const float Score = (bA ? D[0] : D[1]) + ((P.bTwoGates && !(bA && bB)) ? 10000.f : 0.f);
			if (Score < Best)
			{
				Best = Score;
				bLanded = true;
				LandSide = Side;
				LandGate = bA ? 0 : 1;
				LandPoint = bA ? G[0] : G[1];
				bLand2 = bA && bB;
				LandPoint2 = bLand2 ? G[1] : FVector::ZeroVector;
			}
		}
	}
	PlacePlank();
}

void AVLTroopShip::PlaceOnePlank(UStaticMeshComponent* Mesh, int32 Index)
{
	// from the entry port's sill to the ground: turned and tilted to it, stretched or shortened to its length. Just
	// docked, it drops from upright (0.3 s)
	const FVector Sill = GetActorTransform().TransformPosition(FVector(PlankGateX(Index), LandSide * (Plan().GateY - 25.f), Plan().GateZ + 3.f));
	const FVector To = PlankFoot(Index) + FVector(0.f, 0.f, 4.f) - Sill;
	const float Len = FMath::Max(float(To.Size()), 60.f);
	FRotator Rot = To.Rotation();
	const float Up = 1.f - FMath::Clamp(PlankClock / PlankDropSeconds, 0.f, 1.f);
	Rot.Pitch += 75.f * Up * Up;
	Mesh->SetWorldLocationAndRotation(Sill, Rot);
	Mesh->SetWorldScale3D(FVector(Len / Deck::PlankLength, 1.f, 1.f));
}

void AVLTroopShip::PlacePlank()
{
	Plank->SetVisibility(bLanded);
	if (bLanded && bLand2 && !Plank2)
	{
		// (the second gangplank: made the first time it is laid)
		Plank2 = NewObject<UStaticMeshComponent>(this, TEXT("Gangplank2"));
		Plank2->SetMobility(EComponentMobility::Movable);
		Plank2->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Plank2->SetCanEverAffectNavigation(false);
		Plank2->SetupAttachment(GetRootComponent());
		Plank2->RegisterComponent();
		Plank2->SetStaticMesh(Plank->GetStaticMesh());
	}
	if (Plank2)
	{
		Plank2->SetVisibility(bLanded && bLand2);
	}
	if (!bLanded)
	{
		return;
	}
	PlaceOnePlank(Plank, 0);
	if (bLand2 && Plank2)
	{
		PlaceOnePlank(Plank2, 1);
	}
}

void AVLTroopShip::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.1f);
	BobClock += Dt;
	SettleClock += Dt;
	if (!HasAuthority())
	{
		NetTickCopy(Dt);            // (multiplayer: the joining game's copy of the host's ship)
		NetSmoothDeck(Dt);          // (... those on its deck: their steps smoothed in its frame; VLTroopShipDeckFrame.cpp)
	}
	else if (bDocking)
	{
		TickDock(Dt);
	}
	else if (bSlipOut)
	{
		TickSlipOut(Dt);        // (2026-12-02) out of a harbour's slip, astern, before its course
	}
	else if (Path.Num() > 0)
	{
		TickSailing(Dt);
	}
	else
	{
		LandCheck += Dt;
		if (LandCheck > 1.5f)
		{
			LandCheck = 0.f;
			if (Walks.Num() == 0)
			{
				UpdateLanding();        // (the ground by it can change: a building laid on the shore)
			}
		}
	}
	if (bLanded && PlankClock < PlankDropSeconds + 0.1f)
	{
		PlankClock += Dt;
		PlacePlank();
	}
	// a berth within reach (the player's ship, not docked): the dock button shows while there is one
	DockCheck += Dt;
	if (!HasAuthority())
	{
		// (the joining game: whether a berth is in reach is the host's word, NetState)
	}
	else if (bLanded || bDocking || !Human(this, Team))
	{
		bCanDock = false;
	}
	else if (DockCheck > 0.3f)
	{
		DockCheck = 0.f;
		UVLFleet* Fleet = UVLFleet::Get(this);
		bCanDock = Fleet && Fleet->EnsureChart(SeaZ) && Fleet->FindBerth(FVector2D(GetActorLocation()), DockRange, FVector2D(GetActorLocation()), this, DockBerth);
	}
	// it rides the water: a slow heave and roll (more under way), and a bob as it settles in a berth. The units aboard
	// stand on the hull and ride with it
	const float Way = FMath::Clamp(Speed / FMath::Max(Cruise, 1.f), 0.f, 1.f);
	const float Settle = FMath::Exp(-3.2f * SettleClock);
	const float Heave = 5.f * FMath::Sin(BobClock * 0.9f) + 3.f * Way * FMath::Sin(BobClock * 1.7f) - 9.f * Settle * FMath::Cos(SettleClock * 8.f);
	const float Roll = (0.8f + 0.9f * Way) * FMath::Sin(BobClock * 0.7f + 1.f) + 2.6f * Settle * FMath::Cos(SettleClock * 9.f) * LandSide;
	const float Pitch = (0.35f + 0.5f * Way) * FMath::Sin(BobClock * 0.55f);
	Hull->SetRelativeLocationAndRotation(FVector(0.f, 0.f, Heave), FRotator(Pitch, 0.f, Roll));
	DropFromSelection();            // (2026-12-01, the owner: nobody aboard can be selected; in either game)
	if (HasAuthority())
	{
		TickTroops(Dt);
		TickApart(Dt);
		TickWalks(Dt);
		TickDeckFrame(Dt);      // (the deck frame: the riders walked by their players, the fallen, the camera; VLTroopShipDeckFrame.cpp)
		TickDeck(Dt);           // (the deck as ground: boarders, the fight on it; VLTroopShipBoarding.cpp)
		TickLanding(Dt);
		TickTrip(Dt);
		if (GetNetMode() == NM_ListenServer)
		{
			NetPush(Dt);
		}
	}
}

// ------------------------------------------------------------------------------------------------ multiplayer

bool AVLTroopShip::NetSend(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag)
{
	if (!VLNet::IsClient(this))
	{
		return false;
	}
	if (AVLPlayerController* PC = VLNet::LocalController(this))
	{
		PC->ServerShip(this, uint8(Ask), Units, Point, bFlag);
	}
	return true;
}

void AVLTroopShip::NetAsk(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag)
{
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: the joining player asks %d of %s (%d unit(s), %s)"), int32(Ask), *GetName(), Units.Num(), *Point.ToCompactString());
	switch (Ask)
	{
	case EVLNetShipAsk::Board: OrderBoard(Units, bFlag); break;
	case EVLNetShipAsk::Unload: Unload(bFlag ? &Point : nullptr); break;       // (bFlag: the spot its player picked)
	case EVLNetShipAsk::SailTo: SailTo(Point, bFlag); break;
	case EVLNetShipAsk::Patrol: OrderPatrol(Point, bFlag); break;
	case EVLNetShipAsk::Dock: Dock(); break;
	case EVLNetShipAsk::Dismiss: Dismiss(); break;
	default: NetAskMore(Ask, Units, Point, bFlag); break;        // (a kind's own: the galleon's Attack)
	}
}

void AVLTroopShip::NetPush(float Dt)
{
	// where it lies and how fast it goes (its velocity from its move this frame: the joining game carries it on
	// between updates)
	FVLShipPose Pose;
	const FVector Loc = GetActorLocation();
	Pose.At = Loc;
	Pose.Yaw = FRotator::NormalizeAxis(GetActorRotation().Yaw);
	Pose.Velocity = NetPose.Velocity;
	if (Dt > 0.f)
	{
		const FVector V = (Loc - NetLastAt) / Dt;
		Pose.Velocity = (V.SizeSquared() < 4.f || V.SizeSquared() > FMath::Square(5000.f)) ? FVector::ZeroVector : V;
		NetLastAt = Loc;
	}
	if (!(Pose == NetPose))
	{
		NetPose = Pose;
	}
	FVLShipState S;
	S.Flags = uint8((bLanded ? 1 : 0) | (bDocking ? 2 : 0) | (Path.Num() > 0 ? 4 : 0) | (bPatrol ? 8 : 0) | (bCanDock ? 16 : 0) | (bLanded && bLand2 ? 32 : 0) | (bLanded && LandGate == 1 ? 64 : 0));
	S.Team = int8(Team);
	S.LandSide = int8(LandSide);
	S.NumPoints = uint8(FMath::Min(bPatrol ? PatrolPts.Num() : Waypoints.Num(), 255));
	S.LandPoint = LandPoint;
	S.LandPoint2 = bLanded && bLand2 ? LandPoint2 : FVector::ZeroVector;
	S.DockLand = DockBerth.Land;
	S.Speed = FMath::RoundToFloat(Speed / 50.f) * 50.f;        // (for its bob: no need of every cm/s)
	TArray<FVector> Course;
	bool bLoop = false;
	GetCourse(Course, bLoop);
	for (int32 i = bLoop ? 0 : 1; i < Course.Num() && S.Course.Num() < 64; ++i)
	{
		S.Course.Add(Course[i]);
	}
	if (!(S == NetState))
	{
		NetState = S;
	}
	TArray<FVLShipSeat> Seats;
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		if (AVLKing* U = Places[i].Unit.Get())
		{
			FVLShipSeat Seat;
			Seat.Unit = U;
			Seat.Place = uint8(i);
			Seat.bAboard = Places[i].bAboard;
			Seats.Add(Seat);
		}
	}
	if (Seats != NetSeats)
	{
		NetSeats = Seats;
	}
}

void AVLTroopShip::OnRep_NetPose()
{
	NetPoseTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	SeaZ = NetPose.At.Z;
	if (!bNetPoseSet)
	{
		bNetPoseSet = true;
		SetActorLocationAndRotation(NetPose.At, FRotator(0.f, NetPose.Yaw, 0.f));
	}
}

void AVLTroopShip::OnRep_NetState()
{
	const bool bWasLanded = bLanded, bWasDocking = bDocking;
	bLanded = (NetState.Flags & 1) != 0;
	bDocking = (NetState.Flags & 2) != 0;
	bNetSailing = (NetState.Flags & 4) != 0;
	bPatrol = (NetState.Flags & 8) != 0;
	bCanDock = (NetState.Flags & 16) != 0;
	if (NetState.Team != Team)
	{
		SetTeam(NetState.Team);
	}
	LandSide = NetState.LandSide != 0 ? NetState.LandSide : 1;
	LandPoint = NetState.LandPoint;
	bLand2 = (NetState.Flags & 32) != 0;
	LandGate = (NetState.Flags & 64) != 0 ? 1 : 0;
	LandPoint2 = NetState.LandPoint2;
	DockBerth.Land = NetState.DockLand;
	Speed = NetState.Speed;
	if (bLanded && !bWasLanded)
	{
		PlankClock = bWasDocking ? 0.f : 100.f;     // (just docked: the gangplank drops, as on the host)
		if (bWasDocking)
		{
			SettleClock = 0.f;
		}
	}
	PlacePlank();
}

void AVLTroopShip::OnRep_NetSeats()
{
	for (FPlace& P : Places)
	{
		P.Unit = nullptr;
		P.bAboard = false;
	}
	for (const FVLShipSeat& S : NetSeats)
	{
		if (Places.IsValidIndex(S.Place) && S.Unit)
		{
			Places[S.Place].Unit = S.Unit.Get();
			Places[S.Place].bAboard = S.bAboard;
		}
	}
}

void AVLTroopShip::NetTickCopy(float Dt)
{
	// eased toward where the host's ship is now: its last word, carried on by its speed since
	if (bNetPoseSet)
	{
		const double Age = FMath::Min(GetWorld()->GetTimeSeconds() - NetPoseTime, 0.4);
		const FVector Want = FVector(NetPose.At) + FVector(NetPose.Velocity) * Age;
		FVector Loc = GetActorLocation();
		float Yaw = GetActorRotation().Yaw;
		const float Ease = 1.f - FMath::Exp(-8.f * Dt);
		Loc = FVector::DistSquared2D(Loc, Want) > FMath::Square(2500.f) ? Want : FMath::Lerp(Loc, Want, Ease);
		Loc.Z = NetPose.At.Z;
		Yaw += FMath::FindDeltaAngleDegrees(Yaw, NetPose.Yaw) * Ease;
		SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
	}
	if (bLanded)
	{
		PlacePlank();               // (its foot on the ground the host's reaches, as the copy settles)
	}
	// who is aboard (their copies may come after the list): their GarrisonIn here, for the panel, the fog and the
	// poses. They ride the hull by the attachment the host sends.
	OnRep_NetSeats();
	AVLKing* Own = nullptr;
	int32 OwnPlace = INDEX_NONE;
	for (const FVLShipSeat& S : NetSeats)
	{
		AVLKing* U = S.Unit.Get();
		if (!U || !S.bAboard)
		{
			continue;
		}
		if (U->GarrisonIn.Get() != this)
		{
			U->GarrisonIn = this;
		}
		NetSeated.AddUnique(U);
		if (U->IsLocallyControlled())
		{
			Own = U;
			OwnPlace = S.Place;
		}
	}
	for (int32 i = NetSeated.Num() - 1; i >= 0; --i)
	{
		AVLKing* U = NetSeated[i].Get();
		if (!U || !NetSeats.ContainsByPredicate([U](const FVLShipSeat& S) { return S.Unit == U && S.bAboard; }))
		{
			if (U && U->GarrisonIn.Get() == this)
			{
				U->GarrisonIn = nullptr;
			}
			NetSeated.RemoveAt(i);
		}
	}
	// the unit this game's player plays is predicted here: aboard, its movement is off and it stands on its place
	// (as the host has it), or (2026-12-02, the deck frame) in the hero view it walks the deck here as its player
	// steers it, its stick sent to the host (NetTickOwnRider); ashore again it walks, and the host's next correction
	// puts it where it stepped off. (On the host's deck as a boarder or a rider it has no place: attached to this hull.)
	if (!Own)
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->IsLocalController())
		{
			if (AVLKing* Mine = Cast<AVLKing>(PC->GetPawn()); Mine && Mine->IsAlive() && Mine->GetAttachParentActor() == this)
			{
				Own = Mine;
			}
		}
	}
	if (Own)
	{
		if (NetOwnAboard.Get() != Own)
		{
			NetOwnAboard = Own;
			UCharacterMovementComponent* Move = Own->GetCharacterMovement();
			Move->StopMovementImmediately();
			Move->SetComponentTickEnabled(false);
			NetOwnRider = FRider();
			NetOwnRider.Unit = Own;
			NetOwnRider.Local = Places.IsValidIndex(OwnPlace) ? FVector2D(Places[OwnPlace].Local) : FVector2D(DeckLocal(Own->GetFeet()));
			NetOwnRider.Yaw = 0.f;
			DeckPut(Own, FVector(NetOwnRider.Local, DeckZ(NetOwnRider.Local)), 0.f);
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s is aboard %s (held in its deck frame here)"), *Own->GetDisplayName(), *GetName());
		}
		NetTickOwnRider(Own, Dt);
	}
	else if (AVLKing* Was = NetOwnAboard.Get())
	{
		NetOwnAboard = nullptr;
		if (Was->GetAttachParentActor() == this)
		{
			Was->RemoveTickPrerequisiteActor(this);
			Was->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		}
		DeckCameraLet(Was);
		UCharacterMovementComponent* Move = Was->GetCharacterMovement();
		Move->SetComponentTickEnabled(true);
		Move->SetMovementMode(MOVE_Walking);
		Move->bForceNextFloorCheck = true;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s is ashore again"), *Was->GetDisplayName());
	}
}

// ------------------------------------------------------------------------------------------------ the pointer

AVLTroopShip* AVLTroopShip::Pick(const UWorld* World, const FVector& Origin, const FVector& Dir, float MaxDist, float* OutDist)
{
	const UVLFleet* Fleet = World ? World->GetSubsystem<UVLFleet>() : nullptr;
	AVLTroopShip* Best = nullptr;
	if (!Fleet)
	{
		return nullptr;
	}
	// the hull with its castles, and the mast with its sail (by kind: AVLTroopShip::PickBoxes, VLGalleon.cpp)
	TArray<FBox, TInlineAllocator<4>> Boxes;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->IsSunk() || Ship->IsHidden() || (!UVLBattle::Sees(Ship->Team) && UVLFog::HidesActor(Ship)))
		{
			continue;           // (a foe's in the fog of war is no more to be clicked than its troops there)
		}
		Boxes.Reset();
		Ship->PickBoxes(Boxes);
		const FTransform Xf = Ship->GetActorTransform();
		const FVector O = Xf.InverseTransformPosition(Origin);
		const FVector D = Xf.InverseTransformVectorNoScale(Dir);
		for (const FBox& Box : Boxes)
		{
			float T0 = 0.f, T1 = MaxDist;
			bool bMiss = false;
			for (int32 Axis = 0; Axis < 3 && !bMiss; ++Axis)
			{
				if (FMath::Abs(D[Axis]) < 1e-6f)
				{
					bMiss = O[Axis] < Box.Min[Axis] || O[Axis] > Box.Max[Axis];
					continue;
				}
				float A0 = (Box.Min[Axis] - O[Axis]) / D[Axis], A1 = (Box.Max[Axis] - O[Axis]) / D[Axis];
				if (A0 > A1)
				{
					Swap(A0, A1);
				}
				T0 = FMath::Max(T0, A0);
				T1 = FMath::Min(T1, A1);
				bMiss = T0 > T1;
			}
			if (!bMiss && T0 < MaxDist)
			{
				MaxDist = T0;
				Best = Ship;
			}
		}
	}
	if (Best && OutDist)
	{
		*OutDist = MaxDist;
	}
	return Best;
}

AVLTroopShip* AVLTroopShip::InBox(const APlayerController* PC, int32 InTeam, const FVector2D& Lo, const FVector2D& Hi)
{
	const UVLFleet* Fleet = PC ? UVLFleet::Get(PC) : nullptr;
	if (!Fleet)
	{
		return nullptr;
	}
	// the hull under the box's middle (a click that slipped a few pixels and became a box)
	FVector Origin, Dir;
	if (PC->DeprojectScreenPositionToWorld((Lo.X + Hi.X) * 0.5f, (Lo.Y + Hi.Y) * 0.5f, Origin, Dir))
	{
		if (AVLTroopShip* Ship = Pick(PC->GetWorld(), Origin, Dir, 1000000.f); Ship && Ship->Team == InTeam && Ship->IsAfloat())
		{
			return Ship;
		}
	}
	// else the one whose middle (its deck) is in the box, the nearest the box's middle
	AVLTroopShip* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		FVector2D P;
		if (Ship && Ship->Team == InTeam && Ship->IsAfloat() && !Ship->IsHidden()
			&& PC->ProjectWorldLocationToScreen(Ship->GetActorLocation() + FVector(0.f, 0.f, Ship->Plan().RailZ), P)
			&& P.X >= Lo.X && P.X <= Hi.X && P.Y >= Lo.Y && P.Y <= Hi.Y)
		{
			const float D = FVector2D::DistSquared(P, (Lo + Hi) * 0.5f);
			if (D < BestD)
			{
				BestD = D;
				Best = Ship;
			}
		}
	}
	return Best;
}

// (AVLTroopShip::Selected, with several ships selected: VLTroopShipSelect.cpp)

namespace
{
	/** Where a click of the view is for a ship: the land or the quay under the pointer (Ground, if it is above the
	 *  sea), else where the pointer's ray meets the sea. False: the pointer is on the sky. */
	bool PointerTarget(const APlayerController* PC, const FVector2D& Point, const FVector& Ground, float SeaZ, FVector& Out)
	{
		Out = Ground;
		if (Ground.IsZero() || Ground.Z < SeaZ + 20.f)
		{
			FVector Origin, Dir;
			if (!PC || !PC->DeprojectScreenPositionToWorld(Point.X, Point.Y, Origin, Dir) || Dir.Z > -0.01f)
			{
				return false;
			}
			Out = Origin + Dir * ((SeaZ - Origin.Z) / Dir.Z);
		}
		return true;
	}
}

bool AVLTroopShip::OrderFromView(AVLKing* Commander, APlayerController* PC, const FVector2D& Point, const FVector& Ground, bool bQueue)
{
	TArray<AVLTroopShip*> Ships;
	GetSelectedShips(Commander, Ships);     // (2026-12-10: every ship selected, spread: GroupGoals)
	UVLCommand* Command = UVLCommand::Get(Commander);
	if (Ships.Num() == 0 || !PC || !Command)
	{
		return false;
	}
	AVLTroopShip* Ship = Ships[0];
	FVector Target;
	if (!PointerTarget(PC, Point, Ground, Ship->SeaZ, Target))
	{
		return true;
	}
	TArray<FVector> Goals;
	GroupGoals(Ships, Target, Goals);
	int32 Sent = 0;
	for (int32 i = 0; i < Ships.Num(); ++i)
	{
		Sent += Ships[i]->SailTo(Goals[i], bQueue) ? 1 : 0;
	}
	if (Sent > 0)
	{
		Command->ShowMarker(FVector(Target.X, Target.Y, FMath::Max(Target.Z, Ship->SeaZ)));
		AVLGameMode::PlayOrderSound(Commander);
	}
	if (Ships.Num() > 1)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d of %d selected ships sent to %.0f %.0f%s"), Sent, Ships.Num(), Target.X, Target.Y, bQueue ? TEXT(" (queued)") : TEXT(""));
	}
	return true;
}

bool AVLTroopShip::OrderFromMap(const UObject* WorldContext, const FVector& At, bool bQueue)
{
	TArray<AVLTroopShip*> Ships;
	GetSelectedShips(WorldContext, Ships);
	UVLCommand* Command = UVLCommand::Get(WorldContext);
	if (Ships.Num() == 0 || !Command)
	{
		return false;
	}
	AVLTroopShip* Ship = Ships[0];
	// (a point of the map: the land there means its shore, as a click on the land does; several: spread, GroupGoals)
	TArray<FVector> Goals;
	GroupGoals(Ships, FVector(At.X, At.Y, Ship->SeaZ), Goals);
	int32 Sent = 0;
	for (int32 i = 0; i < Ships.Num(); ++i)
	{
		Sent += Ships[i]->SailTo(Goals[i], bQueue) ? 1 : 0;
	}
	if (Sent > 0)
	{
		Command->ShowMarker(FVector(At.X, At.Y, Ship->SeaZ));
		AVLGameMode::PlayOrderSound(WorldContext);
		UE_LOG(LogSovereignRealms, Log, TEXT("minimap: %d ship(s) sent to %.0f %.0f%s"), Sent, At.X, At.Y, bQueue ? TEXT(" (queued)") : TEXT(""));
	}
	return true;
}

bool AVLTroopShip::PatrolClick(AVLKing* Commander, APlayerController* PC, const FVector2D& Point, bool bShift)
{
	TArray<AVLTroopShip*> Ships;
	GetSelectedShips(Commander, Ships);     // (several: each its own place of the line, at every point: GroupGoals)
	UVLCommand* Command = UVLCommand::Get(Commander);
	if (Ships.Num() == 0 || !PC || !Command)
	{
		return false;
	}
	AVLTroopShip* Ship = Ships[0];
	FVector Target;
	TArray<FVector> Goals;
	int32 Sent = 0;
	if (PointerTarget(PC, Point, FVector::ZeroVector, Ship->SeaZ, Target))
	{
		GroupGoals(Ships, Target, Goals);
		for (int32 i = 0; i < Ships.Num(); ++i)
		{
			Sent += Ships[i]->OrderPatrol(Goals[i], bShift) ? 1 : 0;
		}
	}
	if (Sent > 0)
	{
		Command->ShowMarker(FVector(Target.X, Target.Y, Ship->SeaZ));
		AVLGameMode::PlayOrderSound(Commander);
	}
	return true;
}

// ================================================================================================ the fleet

UVLFleet* UVLFleet::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLFleet>() : nullptr;
}

bool UVLFleet::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLFleet::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// (once the level's actors have begun play: the berths are looked for on the path grid)
	FTimerHandle Handle;
	InWorld.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(this, &UVLFleet::SpawnShips), 0.25f, false);
}

AVLTroopShip* UVLFleet::SpawnShip(const FVector& At, float Yaw, int32 Team, uint8 Kind)
{
	UWorld* World = GetWorld();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVLTroopShip* Ship = World ? World->SpawnActor<AVLTroopShip>(VLFleetKinds::ClassOf(Kind), At, FRotator(0.f, Yaw, 0.f), Params) : nullptr;       // (by kind: the galleon, the Hulk, the scout boat)
	if (Ship)
	{
		Ship->SetTeam(Team);
		Ships.Add(Ship);
		Ship->UpdateLanding();
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s of team %d at %s, yaw %.0f: %s"), *Ship->GetName(), Team, *At.ToCompactString(), Yaw, Ship->IsLanded() ? TEXT("landed") : TEXT("off the shore"));
	}
	return Ship;
}

void UVLFleet::SpawnShips()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (VLNet::IsClient(World))
	{
		// multiplayer: the host's ships come to the joining game by replication (AVLTroopShip::BeginPlay adds each)
		UE_LOG(LogSovereignRealms, Log, TEXT("fleet: the joining game: the host's troop ships replicate here"));
		return;
	}
	TArray<TPair<AActor*, int32>> Marks;
	TArray<AActor*> Moored;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		for (const FName& Tag : It->Tags)
		{
			const FString S = Tag.ToString();
			if (S == TEXT("TroopShip") || S.StartsWith(TEXT("TroopShip:")))
			{
				Marks.Add({ *It, S.Len() > 10 ? FMath::Clamp(FCString::Atoi(*S.Mid(10)), 0, 1) : 0 });
			}
			else if (S == TEXT("Moored"))
			{
				Moored.Add(*It);
			}
		}
	}
	for (const TPair<AActor*, int32>& M : Marks)
	{
		// (2026-12-02) a harbour with slips by the mark: the side's ship lies in the free one nearest the mark
		FVector At = M.Key->GetActorLocation();
		float Yaw = M.Key->GetActorRotation().Yaw;
		int32 Best = INDEX_NONE;
		float BestD = 6000.f;
		for (int32 i = 0; i < GetSlips().Num(); ++i)
		{
			FVLBerth B;
			SlipBerth(i, AVLTroopShip::TroopShipPlan(), B);
			const float D = FVector2D::Distance(B.At, FVector2D(At));
			if (D < BestD && SlipFree(i, nullptr))
			{
				BestD = D;
				Best = i;
			}
		}
		if (Best != INDEX_NONE)
		{
			FVLBerth B;
			SlipBerth(Best, AVLTroopShip::TroopShipPlan(), B);
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: team %d's ship lies in slip %d by its mark (%.0f m off)"), M.Value, Best, BestD / 100.f);
			At = FVector(B.At.X, B.At.Y, At.Z);
			Yaw = B.Yaw;
		}
		SpawnShip(At, Yaw, M.Value);
		if (M.Key->IsA<AStaticMeshActor>())
		{
			M.Key->SetActorHiddenInGame(true);          // (the level's own SM_TroopShip, there to be seen in the editor)
			M.Key->SetActorEnableCollision(false);
		}
	}
	if (Marks.Num() == 0)
	{
		for (AActor* M : Moored)
		{
			// by the mooring; and if the units cannot walk to any shore there (the quay is cut off from the land), the
			// nearest shore of the whole coast they can walk to
			const FVector Home = M->GetActorLocation();
			FVLBerth Berth;
			UVLGrid* Grid = UVLGrid::Get(this);
			if (!Grid || !Grid->EnsureBuilt() || !EnsureChart(Home.Z)
				|| !(FindBerth(FVector2D(Home), 4500.f, FVector2D(Home), nullptr, Berth) || FindBerth(FVector2D(Home), 1e7f, FVector2D(Home), nullptr, Berth)))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: no berth by %s"), *M->GetName());
				continue;
			}
			// whose port: the moored ship's cloth (red: the enemy's)
			int32 Team = UVLBattle::Player;
			if (const UStaticMeshComponent* C = M->FindComponentByClass<UStaticMeshComponent>())
			{
				for (int32 i = 0; i < C->GetNumMaterials(); ++i)
				{
					const UMaterialInterface* Mat = C->GetMaterial(i);
					Team = Mat && Mat->GetName().Contains(TEXT("Enemy")) ? UVLBattle::Enemy : Team;
				}
			}
			const FVector2D Lie = Snug(Berth);
			const FVector At(Lie.X, Lie.Y, Home.Z);
			if (SpawnShip(At, Berth.Yaw, Team))
			{
				// the troop ship is the port's ship now: the one the level moored there makes room for it (not if the
				// berth is another shore altogether)
				if (FVector::Dist2D(At, M->GetActorLocation()) < 6000.f)
				{
					M->SetActorHiddenInGame(true);
					M->SetActorEnableCollision(false);
				}
				else
				{
					UE_LOG(LogSovereignRealms, Warning, TEXT("ship: no shore by %s that units can walk to: the troop ship lies %.0f m from it"), *M->GetName(), FVector::Dist2D(At, M->GetActorLocation()) / 100.f);
				}
			}
		}
	}
	if (Ships.Num() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d troop ship(s) (%d placed by the level, %d moored ship(s) there)"), Ships.Num(), Marks.Num(), Moored.Num());
	}
}

bool UVLFleet::FindBerth(const FVector2D& Around, float Radius, const FVector2D& Prefer, const AVLTroopShip* For, FVLBerth& Out, const FVLShipPlan* ForPlan) const
{
	// (2026-12-01) by the plan of the ship it is for: its hull, its entry ports (two a side: a berth where both reach the
	// ground before one where only one does)
	const FVLShipPlan& Plan = ForPlan ? *ForPlan : AVLTroopShip::PlanOf(For);
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt() || DimX <= 0)
	{
		return false;
	}
	const float ForYaw = For ? For->GetActorRotation().Yaw : 0.f;
	// (2026-12-02) a harbour's free slip within Radius (of where it lies in it, or of its mouth) before any other berth:
	// the one nearest Prefer. For a ship: only one whose mouth it can come to straight over open water (not from behind
	// the quay or across the fingers), unless it is near it already
	{
		const TArray<FVLSlip>& AllSlips = GetSlips();
		FVector2D ForOpen = FVector2D::ZeroVector;
		const bool bForOpen = For && NearestOpen(FVector2D(For->GetActorLocation()), FVector2D(For->GetActorLocation()), 2000.f, ForOpen);
		float Best = TNumericLimits<float>::Max();
		FVLBerth BestB;
		for (int32 i = 0; i < AllSlips.Num(); ++i)
		{
			FVLBerth B;
			SlipBerth(i, Plan, B);
			const float D = FMath::Min(FVector2D::Distance(Around, B.At), FVector2D::Distance(Around, B.Mouth));
			if (D > Radius || !SlipFree(i, For) || !IsWater(B.Mouth))
			{
				continue;
			}
			if (For && SlipAt(FVector2D(For->GetActorLocation()), ForYaw, Plan) != i && FVector2D::Distance(FVector2D(For->GetActorLocation()), B.Mouth) > 600.f
				&& (!bForOpen || !LineOpen(ForOpen, B.Mouth)))
			{
				continue;
			}
			const float Score = FMath::Min(FVector2D::Distance(B.At, Prefer), FVector2D::Distance(B.Mouth, Prefer)) + (For ? FMath::Abs(FMath::FindDeltaAngleDegrees(ForYaw, B.Yaw)) * 2.f : 0.f);
			if (Score < Best)
			{
				Best = Score;
				BestB = B;
			}
		}
		if (BestB.Slip != INDEX_NONE)
		{
			Out = BestB;
			return true;
		}
	}
	const FIntPoint C0(FMath::Clamp(FMath::FloorToInt((Around.X - Origin.X) / CellSize), 0, DimX - 1), FMath::Clamp(FMath::FloorToInt((Around.Y - Origin.Y) / CellSize), 0, DimY - 1));
	const int32 R = FMath::Min(FMath::CeilToInt(Radius / CellSize), FMath::Max(DimX, DimY));
	TArray<TPair<float, FVLBerth>> Found;           // (2026-12-02) every berth, then the best whose gangplank reaches from where it lies
	// (2026-12-01: the keel sampled every 2 m or so, not five times: a pier's narrow stem, 2.5 m, fell between the
	// samples once a berth by the finger piers was allowed, and a hull lay across it)
	float Along[12];
	for (int32 i = 0; i < 12; ++i)
	{
		Along[i] = FMath::Lerp(Plan.SternX + 40.f, Plan.StemX - 150.f, i / 11.f);
	}
	for (int32 dy = -R; dy <= R; ++dy)
	{
		for (int32 dx = -R; dx <= R; ++dx)
		{
			const FIntPoint C(C0.X + dx, C0.Y + dy);
			if (C.X < 0 || C.Y < 0 || C.X >= DimX || C.Y >= DimY || !Open[Idx(C)])
			{
				continue;
			}
			const FVector2D Mid = CellMid(C);
			FVector2D Land;
			if (FVector2D::DistSquared(Mid, Around) > FMath::Square(Radius) || !NearestLand(Mid, 900.f, Land))
			{
				continue;
			}
			const FVector2D Shore = (Land - Mid).GetSafeNormal();
			for (const float Turn : { 90.f, -90.f })
			{
				// its side to that land: the whole hull in water and clear of other ships, the land lying along it, a
				// gangplank's reach of ground
				const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Shore.Y, Shore.X)) + Turn;
				const FVector2D Fwd = Dir2D(Yaw);
				const FVector2D Side(-Fwd.Y, Fwd.X);
				const float Port = FVector2D::DotProduct(Side, Shore) > 0.f ? 1.f : -1.f;      // the side toward the land (+Y of the ship)
				bool bFits = true;
				for (const float S : Along)
				{
					for (const float W : { -Plan.HalfBeam - 20.f, -Plan.HalfBeam * 0.5f, 0.f, Plan.HalfBeam * 0.5f, Plan.HalfBeam + 20.f })
					{
						if (!bFits)
						{
							break;
						}
						const FVector2D P = Mid + Fwd * S + Side * W;
						bFits = bFits && IsWater(P) && !InSlipZone(P);       // (2026-12-02: never across a slip or before its mouth)
						for (const TWeakObjectPtr<AVLTroopShip>& Other : Ships)
						{
							bFits = bFits && (!Other.IsValid() || Other.Get() == For || !Other->IsAfloat() || !Other->HullNear(P, 250.f));
						}
					}
				}
				// a straight shore: land abeam of it fore and aft as well, about as near as amidships. (Batch 4) Not at a dock:
				// it lies alongside any side of the pier the hull fits by, so several ships berth there at once
				const float Gap = FVector2D::Distance(Land, Mid);
				const bool bDock = NearDock(Land);
				for (const float S : { -800.f, 800.f })
				{
					if (bDock)
					{
						break;
					}
					FVector2D L2;
					const FVector2D P = Mid + Fwd * S;
					// (2026-12-01, the docks' facelift: land there that is a pier, a finger pier beside the quay, ends the straight
					// shore without spoiling it: the hull lies along the quay up to the pier)
					bFits = bFits && NearestLand(P, Gap + 300.f, L2) && (FVector2D::DotProduct((L2 - P).GetSafeNormal(), Shore) > 0.8f || NearDock(L2, 150.f));
				}
				if (!bFits)
				{
					continue;
				}
				// (the troop ship's hull is 344 cm in the half beam: a narrower or a broader one comes that much nearer or less near)
				const float Reach = 850.f + (VLTroopShipDeck::HalfBeam - Plan.HalfBeam);
				auto GateLand = [&](float GateX, FVector& N, float& D)
				{
					const FVector Gate(FVector2D(Mid + Fwd * GateX + Side * (Port * Plan.GateY)), ChartSeaZ + Plan.GateZ);
					const int32 Node = Grid->NearestNode(Gate, 14, Grid->MainRegion());
					if (Node == INDEX_NONE)
					{
						return false;
					}
					N = Grid->NodePos(Node);
					D = FVector::Dist2D(N, Gate);
					return D <= Reach && N.Z - Gate.Z >= -LandDown && N.Z - Gate.Z <= LandUp;       // (it comes alongside from there: nearer)
				};
				FVector N = FVector::ZeroVector, N2 = FVector::ZeroVector;
				float D = 0.f, D2 = 0.f;
				const bool bGateA = GateLand(Plan.GateX, N, D);
				const bool bGateB = Plan.bTwoGates && GateLand(Plan.Gate2X, N2, D2);
				if (!bGateA && !bGateB)
				{
					continue;
				}
				if (!bGateA)
				{
					N = N2;
					D = D2;
				}
				// the nearest to where it is wanted, a short gangplank, and the heading that turns the ship least; a ship with
				// two entry ports: 15 m nearer is not worth a berth only one of them reaches the ground from
				const float Score = FVector2D::Distance(Mid, Prefer) + 0.5f * D + (For ? FMath::Abs(FMath::FindDeltaAngleDegrees(ForYaw, Yaw)) * 2.f : 0.f)
					+ (Plan.bTwoGates && !(bGateA && bGateB) ? 1500.f : 0.f);
				FVLBerth B;
				B.At = Mid;
				B.Yaw = Yaw;
				B.Shore = Shore;
				B.Land = N;
				Found.Emplace(Score, B);
			}
		}
	}
	// (2026-12-02) the best of them where the ship, come alongside as far as the water lets it (Snug), lies within a
	// gangplank's reach of the ground (AVLTroopShip::GateGround's test): a Hulk put in a berth on Stonebridge Vale's west
	// shore stopped 10 m off it (rocks under the water), docked there with no gangplank, and could land nobody
	Found.Sort([](const TPair<float, FVLBerth>& A, const TPair<float, FVLBerth>& B) { return A.Key < B.Key; });
	const float Reach = GetDefault<AVLTroopShip>()->PlankReach;
	for (int32 i = 0; i < Found.Num() && i < 8; ++i)
	{
		const FVLBerth& B = Found[i].Value;
		const FVector2D Lie = Snug(B, &Plan, For);
		const FTransform Xf(FRotator(0.f, B.Yaw, 0.f), FVector(Lie.X, Lie.Y, ChartSeaZ));
		bool bReach = false;
		for (const float X : { Plan.SternX, 0.f, Plan.StemX })
		{
			for (const float Y : { -Plan.HalfBeam, Plan.HalfBeam })
			{
				bReach = bReach || InSlipZone(FVector2D(Xf.TransformPosition(FVector(X, Y, 0.f))));
			}
		}
		if (bReach)
		{
			continue;       // (slid alongside, into a slip's water: no)
		}
		for (const int32 Side : { 1, -1 })
		{
			for (const float GateX : { Plan.GateX, Plan.bTwoGates ? Plan.Gate2X : Plan.GateX })
			{
				const FVector Gate = Xf.TransformPosition(FVector(GateX, Side * Plan.GateY, Plan.GateZ));
				const int32 Node = bReach ? INDEX_NONE : Grid->NearestNode(Gate, 14, Grid->MainRegion());
				if (Node != INDEX_NONE)
				{
					const FVector G = Grid->NodePos(Node);
					bReach = FVector::Dist2D(G, Gate) < Reach && Xf.InverseTransformPosition(G).Y * Side > Plan.HalfBeam - 30.f && G.Z - Gate.Z > -LandDown && G.Z - Gate.Z < LandUp;
				}
			}
		}
		if (bReach)
		{
			Out = B;
			return true;
		}
	}
	return false;
}

FVector2D UVLFleet::Snug(const FVLBerth& Berth, const FVLShipPlan* ForPlan, const AVLTroopShip* For) const
{
	if (Berth.Slip != INDEX_NONE)
	{
		return Berth.At;        // (2026-12-02: a slip's berth is where the ship lies in it)
	}
	const FVLShipPlan& Plan = ForPlan ? *ForPlan : AVLTroopShip::TroopShipPlan();
	// sideways toward the land, 10 cm at a time, while the water beside the hull is clear all along it
	const UWorld* World = GetWorld();
	const FVector2D Fwd = Dir2D(Berth.Yaw);
	FVector2D Side(-Fwd.Y, Fwd.X);
	if (FVector2D::DotProduct(Side, Berth.Shore) < 0.f)
	{
		Side = -Side;
	}
	FVector2D At = Berth.At;
	for (int32 Step = 0; World && Step < int32(MaxSlide / 10.f); ++Step)
	{
		bool bClear = true;
		for (const float S : { Plan.SternX + 60.f, Plan.SternX * 0.5f, 0.f, Plan.StemX * 0.4f, Plan.StemX * 0.72f })
		{
			bClear = bClear && ClearWater(World, At + Fwd * S + Side * (Plan.HalfBeam + SideGap + 10.f), ChartSeaZ, Probe);
		}
		// (2026-12-02) nor into another ship lying alongside nearer the land (the chart's water does not know of ships:
		// a ship bought or docking slid through one moored at the quay and lay overlapping it)
		const FVector2D Next = At + Side * 10.f;
		for (const TWeakObjectPtr<AVLTroopShip>& S : Ships)
		{
			const AVLTroopShip* Other = S.Get();
			if (bClear && Other && Other != For && Other->IsAfloat()
				&& HullGap(Next, Berth.Yaw, Plan, FVector2D(Other->GetActorLocation()), Other->GetActorRotation().Yaw, Other->Plan()) < SideGap)
			{
				bClear = false;
			}
		}
		if (!bClear)
		{
			break;
		}
		At = Next;
	}
	return At;
}

void UVLFleet::ListBerths(const FVLShipPlan& Plan, float Spacing, TArray<FVLBerth>& Out) const
{
	// (2026-12-02) every slip first (they lie closer together than Spacing), free or not
	for (int32 i = 0; i < GetSlips().Num(); ++i)
	{
		FVLBerth B;
		SlipBerth(i, Plan, B);
		Out.Add(B);
	}
	const int32 Step = FMath::Max(1, FMath::RoundToInt(Spacing / CellSize));
	for (int32 y = 0; y < DimY; y += Step)
	{
		for (int32 x = 0; x < DimX; x += Step)
		{
			const FIntPoint C(x, y);
			FVector2D Land;
			FVLBerth B;
			if (!Open[Idx(C)] || !NearestLand(CellMid(C), 900.f, Land) || !FindBerth(CellMid(C), Spacing, CellMid(C), nullptr, B, &Plan))
			{
				continue;
			}
			if (!Out.ContainsByPredicate([&B, Spacing](const FVLBerth& O) { return FVector2D::DistSquared(O.At, B.At) < FMath::Square(Spacing); }))
			{
				Out.Add(B);
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------ the slips

const TArray<FVLSlip>& UVLFleet::GetSlips() const
{
	if (bSlipsRead)
	{
		return Slips;
	}
	bSlipsRead = true;
	Slips.Reset();
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Slips;
	}
	// the level's marks (Tools/ue/dress_harbours.py): a TargetPoint tagged HarbourSlip at the middle of the slip's head,
	// turned out to sea, with its width, its fingers' length and the side of its gangplank's finger in its tags
	TArray<TPair<int32, FVLSlip>> Found;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("HarbourSlip")))
		{
			continue;
		}
		FVLSlip S;
		S.Head = FVector2D(It->GetActorLocation());
		S.Axis = Dir2D(It->GetActorRotation().Yaw);
		S.Z = It->GetActorLocation().Z;
		int32 Order = Found.Num();
		for (const FName& Tag : It->Tags)
		{
			const FString T = Tag.ToString();
			if (T.StartsWith(TEXT("SlipW:")))
			{
				S.HalfW = FMath::Max(FCString::Atof(*T.Mid(6)) * 0.5f, 100.f);
			}
			else if (T.StartsWith(TEXT("SlipLen:")))
			{
				S.Len = FMath::Max(FCString::Atof(*T.Mid(8)), 500.f);
			}
			else if (T.StartsWith(TEXT("SlipSide:")))
			{
				S.Side = FCString::Atoi(*T.Mid(9)) < 0 ? -1 : 1;
			}
			else if (T.StartsWith(TEXT("Slip:")))
			{
				Order = FCString::Atoi(*T.Mid(5));
			}
		}
		Found.Emplace(Order, S);
	}
	// (each harbour's slips in their order; the harbours as the level lists them)
	Found.StableSort([](const TPair<int32, FVLSlip>& A, const TPair<int32, FVLSlip>& B) { return A.Key < B.Key; });
	for (const TPair<int32, FVLSlip>& F : Found)
	{
		Slips.Add(F.Value);
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: slip %d at %.0f %.0f, out to sea %.0f degrees, %.1f m wide, fingers %.1f m, its gangplank's finger to its %s"), Slips.Num() - 1, F.Value.Head.X, F.Value.Head.Y,
			FMath::RadiansToDegrees(FMath::Atan2(F.Value.Axis.Y, F.Value.Axis.X)), F.Value.HalfW / 50.f, F.Value.Len / 100.f, F.Value.Side > 0 ? TEXT("right") : TEXT("left"));
	}
	return Slips;
}

float UVLFleet::SlipMouthStem(const FVLSlip& S)
{
	// clear of the sterns of the longest hulls lying in the slips beside it (a galleon's, a Hulk's: 24.5 m) and of the
	// fingers' ends, by a metre
	float Longest = 0.f;
	for (uint8 Kind = 0; Kind < 4; ++Kind)
	{
		const FVLShipPlan& P = VLFleetKinds::PlanOf(Kind);
		Longest = FMath::Max(Longest, P.StemX - P.SternX);
	}
	return FMath::Max(S.Len, SlipStemGap + Longest) + 100.f;
}

void UVLFleet::SlipBerth(int32 Slip, const FVLShipPlan& Plan, FVLBerth& Out) const
{
	const TArray<FVLSlip>& All = GetSlips();
	if (!All.IsValidIndex(Slip))
	{
		return;
	}
	const FVLSlip& S = All[Slip];
	// its stem SlipStemGap off the quay, its side SlipSideGap off its gangplank's finger (a narrow hull nearer it than the
	// middle of the slip), its bow to the quay
	const float Across = S.Side * FMath::Max(S.HalfW - Plan.HalfBeam - SlipSideGap, 0.f);
	Out = FVLBerth();
	Out.Slip = Slip;
	Out.At = S.Head + S.Axis * (SlipStemGap + Plan.StemX) + S.Right() * Across;
	Out.Mouth = S.Head + S.Axis * (SlipMouthStem(S) + Plan.StemX) + S.Right() * Across;
	Out.Yaw = FMath::RadiansToDegrees(FMath::Atan2(-S.Axis.Y, -S.Axis.X));
	Out.Shore = -S.Axis;
	// the gangplank's ground: its finger, beside the entry port
	const float GateAlong = SlipStemGap + Plan.StemX - Plan.GateX;
	const FVector2D Land = S.Head + S.Axis * GateAlong + S.Right() * (S.Side * (S.HalfW + SlipFinger * 0.6f));
	Out.Land = FVector(Land.X, Land.Y, S.Z);
	if (const UVLGrid* Grid = UVLGrid::Get(this))
	{
		const int32 Node = Grid->IsBuilt() ? Grid->NearestNode(Out.Land, 6) : INDEX_NONE;
		Out.Land = Node != INDEX_NONE ? Grid->NodePos(Node) : Out.Land;
	}
}

int32 UVLFleet::SlipAt(const FVector2D& P, float Yaw, const FVLShipPlan& Plan) const
{
	const TArray<FVLSlip>& All = GetSlips();
	const FVector2D Fwd = Dir2D(Yaw);
	for (int32 i = 0; i < All.Num(); ++i)
	{
		const FVLSlip& S = All[i];
		const float Along = S.AlongOf(P);
		const float Lined = FMath::Abs(FVector2D::DotProduct(Fwd, S.Axis));      // (cos of its angle to the slip, either way)
		if (Along > 0.f && Along < SlipMouthStem(S) + FMath::Max(Plan.StemX, -Plan.SternX) - 50.f && FMath::Abs(S.AcrossOf(P)) < S.HalfW + 100.f && Lined > 0.82f)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

bool UVLFleet::SlipFree(int32 Slip, const AVLTroopShip* For) const
{
	const TArray<FVLSlip>& All = GetSlips();
	if (!All.IsValidIndex(Slip))
	{
		return false;
	}
	const FVLSlip& S = All[Slip];
	for (const TWeakObjectPtr<AVLTroopShip>& W : Ships)
	{
		const AVLTroopShip* O = W.Get();
		if (!O || O == For || !O->IsAfloat())
		{
			continue;
		}
		if ((O->bDocking && O->DockSlip == Slip) || (O->bSlipOut && O->OutSlip == Slip) || SlipAt(FVector2D(O->GetActorLocation()), O->GetActorRotation().Yaw, O->Plan()) == Slip)
		{
			return false;
		}
		// (any other hull in its water: one lying across its mouth, or sliding into a berth there)
		for (float Along = 200.f; Along < S.Len + 400.f; Along += 400.f)
		{
			for (const float Across : { -0.6f, 0.f, 0.6f })
			{
				if (O->HullNear(S.Head + S.Axis * Along + S.Right() * (Across * S.HalfW), 0.f))
				{
					return false;
				}
			}
		}
	}
	return true;
}

bool UVLFleet::HasSlipsNear(const FVector2D& P, float Radius) const
{
	for (const FVLSlip& S : GetSlips())
	{
		if (FVector2D::DistSquared(S.Head, P) < FMath::Square(Radius))
		{
			return true;
		}
	}
	return false;
}

bool UVLFleet::InSlipZone(const FVector2D& P) const
{
	for (const FVLSlip& S : GetSlips())
	{
		const float Along = S.AlongOf(P);
		if (Along > -100.f && Along < SlipMouthStem(S) + 600.f && FMath::Abs(S.AcrossOf(P)) < S.HalfW + 2.f * SlipFinger + 100.f)
		{
			return true;
		}
	}
	return false;
}

// ------------------------------------------------------------------------------------------------ the chart

bool UVLFleet::ToCell(const FVector2D& P, FIntPoint& Out) const
{
	if (DimX <= 0)
	{
		return false;
	}
	Out = FIntPoint(FMath::FloorToInt((P.X - Origin.X) / CellSize), FMath::FloorToInt((P.Y - Origin.Y) / CellSize));
	return Out.X >= 0 && Out.Y >= 0 && Out.X < DimX && Out.Y < DimY;
}

bool UVLFleet::EnsureChart(float SeaZ)
{
	if (bChartTried)
	{
		return DimX > 0 && FMath::Abs(SeaZ - ChartSeaZ) < 60.f;
	}
	bChartTried = true;
	UWorld* World = GetWorld();
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!World || !Grid || !Grid->EnsureBuilt())
	{
		return false;
	}
	const double T0 = FPlatformTime::Seconds();
	TArray<UStaticMeshComponent*> Sheets;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(TEXT("Water")) && It->GetStaticMeshComponent())
		{
			Sheets.Add(It->GetStaticMeshComponent());
		}
	}
	if (Sheets.Num() == 0)
	{
		return false;
	}
	const FBox2D Bounds = Grid->GetBounds().ExpandBy(ChartMargin);
	Origin = Bounds.Min;
	DimX = FMath::CeilToInt(Bounds.GetSize().X / CellSize);
	DimY = FMath::CeilToInt(Bounds.GetSize().Y / CellSize);
	ChartSeaZ = SeaZ;
	Water.Init(0, DimX * DimY);
	const FCollisionQueryParams Params = ChartParams(World);
	Probe = Params;
	const FCollisionQueryParams SheetParams(SCENE_QUERY_STAT(VLFleetSheet), true);
	ParallelFor(DimY, [&](int32 y)
	{
		for (int32 x = 0; x < DimX; ++x)
		{
			const FVector2D P = CellMid(FIntPoint(x, y));
			bool bSheet = false;
			FHitResult Hit;
			for (UStaticMeshComponent* Sheet : Sheets)
			{
				if (Sheet->Bounds.GetBox().IsInsideXY(FVector(P.X, P.Y, 0.f))
					&& Sheet->LineTraceComponent(Hit, FVector(P.X, P.Y, SeaZ + 300.f), FVector(P.X, P.Y, SeaZ - 300.f), SheetParams) && FMath::Abs(Hit.ImpactPoint.Z - SeaZ) < 60.f)
				{
					bSheet = true;
					break;
				}
			}
			bool bClear = bSheet;
			for (int32 k = 0; k < 5 && bClear; ++k)
			{
				static const FVector2D Off[5] = { FVector2D(0.f, 0.f), FVector2D(70.f, 70.f), FVector2D(-70.f, 70.f), FVector2D(70.f, -70.f), FVector2D(-70.f, -70.f) };
				bClear = ClearWater(World, P + Off[k], SeaZ, Params);
			}
			Water[y * DimX + x] = bClear ? 1 : 0;
		}
	});
	// a ship's middle keeps a cell off everything: its half beam and a little
	Open.Init(0, DimX * DimY);
	int32 NumWater = 0, NumOpen = 0;
	for (int32 y = 1; y < DimY - 1; ++y)
	{
		for (int32 x = 1; x < DimX - 1; ++x)
		{
			bool bAll = true;
			for (int32 dy = -1; dy <= 1 && bAll; ++dy)
			{
				for (int32 dx = -1; dx <= 1 && bAll; ++dx)
				{
					bAll = Water[(y + dy) * DimX + x + dx] != 0;
				}
			}
			Open[y * DimX + x] = bAll ? 1 : 0;
			NumWater += Water[y * DimX + x];
			NumOpen += bAll ? 1 : 0;
		}
	}
	// (batch 4) deep: open, and water two cells all round (the corners left out): routes keep to it where there is room
	Deep.Init(0, DimX * DimY);
	int32 NumDeep = 0;
	for (int32 y = 2; y < DimY - 2; ++y)
	{
		for (int32 x = 2; x < DimX - 2; ++x)
		{
			bool bAll = Open[y * DimX + x] != 0;
			for (int32 dy = -2; dy <= 2 && bAll; ++dy)
			{
				for (int32 dx = -2; dx <= 2 && bAll; ++dx)
				{
					bAll = (FMath::Abs(dx) == 2 && FMath::Abs(dy) == 2) || Water[(y + dy) * DimX + x + dx] != 0;
				}
			}
			Deep[y * DimX + x] = bAll ? 1 : 0;
			NumDeep += bAll ? 1 : 0;
		}
	}
	// (2026-11-30) the room round each cell: cells to the nearest that is not water (the chart's edge is no water),
	// two chamfer passes. Routes keep where a hull has room to swing (FindRoute), and stop there (GoalNear)
	Room.Init(0.f, DimX * DimY);
	{
		const float Far = 60.f;
		for (int32 i = 0; i < Room.Num(); ++i)
		{
			const int32 x = i % DimX, y = i / DimX;
			Room[i] = (Water[i] && x > 0 && y > 0 && x < DimX - 1 && y < DimY - 1) ? Far : 0.f;
		}
		auto Relax = [this](int32 x, int32 y, int32 dx, int32 dy, float W)
		{
			const int32 nx = x + dx, ny = y + dy;
			if (nx >= 0 && ny >= 0 && nx < DimX && ny < DimY)
			{
				float& R = Room[y * DimX + x];
				R = FMath::Min(R, Room[ny * DimX + nx] + W);
			}
		};
		for (int32 y = 0; y < DimY; ++y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				Relax(x, y, -1, 0, 1.f); Relax(x, y, 0, -1, 1.f); Relax(x, y, -1, -1, 1.4142f); Relax(x, y, 1, -1, 1.4142f);
			}
		}
		for (int32 y = DimY - 1; y >= 0; --y)
		{
			for (int32 x = DimX - 1; x >= 0; --x)
			{
				Relax(x, y, 1, 0, 1.f); Relax(x, y, 0, 1, 1.f); Relax(x, y, 1, 1, 1.4142f); Relax(x, y, -1, 1, 1.4142f);
			}
		}
	}
	// (batch 4) the level's docks: a berth by one needs no straight shore (FindBerth)
	Docks.Reset();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		// (and the solid pieces of a harbour's dressing: the finger piers, SM_Port_Pier, tagged HarbourDress by
		// Tools/ue/dress_harbours.py; its other pieces have no collision. A ship lies alongside them as at the pier)
		if (It->ActorHasTag(TEXT("Name:Dock")) || (It->ActorHasTag(TEXT("HarbourDress")) && It->GetActorEnableCollision() && SolidMesh(*It)))
		{
			const FBox B = It->GetComponentsBoundingBox(true);
			if (B.IsValid)
			{
				Docks.Add(FBox2D(FVector2D(B.Min), FVector2D(B.Max)));
			}
		}
	}
	// (2026-12-02) the harbours' slips: no route goes into one and no ship stops in one (a ship comes into a slip only by
	// the glide from its mouth, and leaves it by the glide out to it)
	int32 Shut = 0;
	for (const FVLSlip& S : GetSlips())
	{
		for (int32 y = 0; y < DimY; ++y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				const int32 i = y * DimX + x;
				const FVector2D M = CellMid(FIntPoint(x, y));
				const float Along = S.AlongOf(M);
				if (Open[i] && Along > -200.f && Along < S.Len + 400.f && FMath::Abs(S.AcrossOf(M)) < S.HalfW + 2.f * SlipFinger)
				{
					Open[i] = 0;
					Deep[i] = 0;
					++Shut;
				}
			}
		}
	}
	if (Shut > 0)
	{
		NumOpen -= Shut;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d slip(s): %d cell(s) of the chart kept for the glides in and out"), GetSlips().Num(), Shut);
	}
	// the waters: each connected piece of open cells
	Sea.Init(0, DimX * DimY);
	int32 Seas = 0;
	TArray<int32> Stack;
	for (int32 i = 0; i < Open.Num(); ++i)
	{
		if (!Open[i] || Sea[i])
		{
			continue;
		}
		Sea[i] = ++Seas;
		Stack.Reset();
		Stack.Add(i);
		while (Stack.Num() > 0)
		{
			const int32 c = Stack.Pop(EAllowShrinking::No);
			const int32 cx = c % DimX, cy = c / DimX;
			for (const FIntPoint& D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const int32 nx = cx + D.X, ny = cy + D.Y;
				if (nx >= 0 && ny >= 0 && nx < DimX && ny < DimY && Open[ny * DimX + nx] && !Sea[ny * DimX + nx])
				{
					Sea[ny * DimX + nx] = Seas;
					Stack.Add(ny * DimX + nx);
				}
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: chart %d x %d cells of %.1f m, sea at %.0f: %d of water, %d open to a ship (%d deep), %d water(s), %d dock(s), %.0f ms"), DimX, DimY, CellSize / 100.f, SeaZ, NumWater, NumOpen,
		NumDeep, Seas, Docks.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
	return NumOpen > 0;
}

bool UVLFleet::IsOpen(const FVector2D& P) const
{
	FIntPoint C;
	return ToCell(P, C) && Open[Idx(C)] != 0;
}

bool UVLFleet::IsWater(const FVector2D& P) const
{
	FIntPoint C;
	return ToCell(P, C) && Water[Idx(C)] != 0;
}

bool UVLFleet::IsDeep(const FVector2D& P) const
{
	FIntPoint C;
	return ToCell(P, C) && Deep.IsValidIndex(Idx(C)) && Deep[Idx(C)] != 0;
}

int32 UVLFleet::HullAground(const FVector2D& At, float Yaw, const FVLShipPlan* ForPlan) const
{
	const FVLShipPlan& Q = ForPlan ? *ForPlan : AVLTroopShip::TroopShipPlan();
	const UWorld* World = GetWorld();
	if (!World || DimX <= 0)
	{
		return 0;
	}
	// the keel from near the sternpost to near the stem, and the sides amidships and toward each end (the hull narrows
	// at its ends), a little inside the shields: what floats in the water
	const FVector2D Fwd = Dir2D(Yaw);
	const FVector2D Side(-Fwd.Y, Fwd.X);
	const float W = Q.HalfBeam - 40.f;
	const FVector2D Points[] = {
		FVector2D(Q.SternX + 40.f, 0.f), FVector2D(Q.StemX - 70.f, 0.f),
		FVector2D(Q.SternX * 0.55f, -1.f), FVector2D(Q.SternX * 0.55f, 0.f), FVector2D(Q.SternX * 0.55f, 1.f),
		FVector2D(0.f, -1.f), FVector2D(0.f, 0.f), FVector2D(0.f, 1.f),
		FVector2D(Q.StemX * 0.5f, -1.f), FVector2D(Q.StemX * 0.5f, 0.f), FVector2D(Q.StemX * 0.5f, 1.f) };
	// (what stands in the water: the ground, rocks, quays, piers, bridges; not the troops on its own deck, which a
	// visibility ray would meet)
	FCollisionObjectQueryParams Solid;
	Solid.AddObjectTypesToQuery(ECC_WorldStatic);
	Solid.AddObjectTypesToQuery(ECC_WorldDynamic);
	int32 Bad = 0;
	for (const FVector2D& L : Points)
	{
		const FVector2D P = At + Fwd * L.X + Side * (L.Y * W);
		Bad += World->LineTraceTestByObjectType(FVector(P.X, P.Y, ChartSeaZ + 2200.f), FVector(P.X, P.Y, ChartSeaZ - Q.Draught - 40.f), Solid, Probe) ? 1 : 0;
	}
	return Bad;
}

bool UVLFleet::NearestDeep(const FVector2D& P, float Reach, FVector2D& Out) const
{
	FIntPoint C;
	if (!ToCell(P, C) || Deep.Num() != DimX * DimY)
	{
		return false;
	}
	const int32 Rings = FMath::CeilToInt(Reach / CellSize);
	float BestD = TNumericLimits<float>::Max();
	bool bFound = false;
	for (int32 dy = -Rings; dy <= Rings; ++dy)
	{
		for (int32 dx = -Rings; dx <= Rings; ++dx)
		{
			const FIntPoint N(C.X + dx, C.Y + dy);
			if (N.X < 0 || N.Y < 0 || N.X >= DimX || N.Y >= DimY || !Deep[Idx(N)])
			{
				continue;
			}
			const float D = FVector2D::DistSquared(CellMid(N), P);
			if (D < BestD)
			{
				BestD = D;
				Out = CellMid(N);
				bFound = true;
			}
		}
	}
	return bFound;
}

bool UVLFleet::NearDock(const FVector2D& P, float Margin) const
{
	for (const FBox2D& B : Docks)
	{
		if (B.ExpandBy(Margin).IsInside(P))
		{
			return true;
		}
	}
	return false;
}

int32 UVLFleet::OpenCellNear(const FVector2D& P, int32 Rings, int32 InSea) const
{
	if (DimX <= 0)
	{
		return INDEX_NONE;
	}
	const FIntPoint C(FMath::Clamp(FMath::FloorToInt((P.X - Origin.X) / CellSize), 0, DimX - 1), FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y) / CellSize), 0, DimY - 1));
	int32 Best = INDEX_NONE;
	float BestD = TNumericLimits<float>::Max();
	for (int32 R = 0; R <= Rings; ++R)
	{
		for (int32 dy = -R; dy <= R; ++dy)
		{
			for (int32 dx = -R; dx <= R; ++dx)
			{
				if (FMath::Max(FMath::Abs(dx), FMath::Abs(dy)) != R)
				{
					continue;
				}
				const FIntPoint N(C.X + dx, C.Y + dy);
				if (N.X < 0 || N.Y < 0 || N.X >= DimX || N.Y >= DimY || !Open[Idx(N)] || (InSea != 0 && Sea[Idx(N)] != InSea))
				{
					continue;
				}
				const float D = FVector2D::DistSquared(CellMid(N), P);
				if (D < BestD)
				{
					BestD = D;
					Best = Idx(N);
				}
			}
		}
		if (Best != INDEX_NONE && R >= 1 && BestD <= FMath::Square((R - 0.5f) * CellSize))
		{
			break;          // (nothing in a further ring is nearer)
		}
	}
	return Best;
}

bool UVLFleet::NearestOpen(const FVector2D& From, const FVector2D& Point, float Reach, FVector2D& Out) const
{
	const int32 Start = OpenCellNear(From, 8);
	if (Start == INDEX_NONE)
	{
		return false;
	}
	const int32 Cell = OpenCellNear(Point, FMath::CeilToInt(Reach / CellSize), Sea[Start]);
	if (Cell == INDEX_NONE)
	{
		return false;
	}
	Out = CellMid(FIntPoint(Cell % DimX, Cell / DimX));
	return true;
}

bool UVLFleet::NearestLand(const FVector2D& P, float Reach, FVector2D& Out) const
{
	FIntPoint C;
	if (!ToCell(P, C))
	{
		return false;
	}
	const int32 Rings = FMath::CeilToInt(Reach / CellSize);
	float BestD = FMath::Square(Reach);
	bool bFound = false;
	for (int32 dy = -Rings; dy <= Rings; ++dy)
	{
		for (int32 dx = -Rings; dx <= Rings; ++dx)
		{
			const FIntPoint N(C.X + dx, C.Y + dy);
			if (N.X < 0 || N.Y < 0 || N.X >= DimX || N.Y >= DimY || Water[Idx(N)])
			{
				continue;
			}
			const float D = FVector2D::DistSquared(CellMid(N), P);
			if (D < BestD)
			{
				BestD = D;
				Out = CellMid(N);
				bFound = true;
			}
		}
	}
	return bFound;
}

bool UVLFleet::LineOpen(const FVector2D& A, const FVector2D& B) const
{
	const float Len = FVector2D::Distance(A, B);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Len / (CellSize * 0.4f)));
	for (int32 i = 0; i <= Steps; ++i)
	{
		if (!IsOpen(FMath::Lerp(A, B, float(i) / Steps)))
		{
			return false;
		}
	}
	return true;
}

float UVLFleet::RoomAt(const FVector2D& P) const
{
	FIntPoint C;
	return ToCell(P, C) && Room.IsValidIndex(Idx(C)) ? FMath::Max(0.f, (Room[Idx(C)] - 0.5f) * CellSize) : 0.f;
}

bool UVLFleet::ShipIn(const FVector2D& P, float Margin, const AVLTroopShip* For, bool bClaims) const
{
	for (const TWeakObjectPtr<AVLTroopShip>& Other : Ships)
	{
		if (Other.IsValid() && Other.Get() != For && Other->IsAfloat() && (!Other->IsSailing() || Other->IsDocking()) && Other->HullNear(P, Margin))
		{
			return true;
		}
		// (2026-12-10) bClaims: also where another ship is sailing to come to rest (its course's end), so ships sent
		// together, or one after another to the same spot, are given places apart (a whole hull's swing round it)
		if (bClaims && Other.IsValid() && Other.Get() != For && Other->IsAfloat() && Other->bLegStop && !Other->bPatrol && Other->Path.Num() > 0
			&& FVector2D::Distance(P, Other->Path.Last()) < Other->Plan().StemX + Margin)
		{
			return true;
		}
	}
	return false;
}

void UVLFleet::MarkShips(const AVLTroopShip* For, TArray<uint8>& Out) const
{
	// (2026-11-30) the cells another ship lying still takes (its hull and a beam besides): a route goes round it
	Out.Init(0, DimX * DimY);
	if (!For)
	{
		return;
	}
	const float Margin = VLTroopShipDeck::HalfBeam + 150.f;
	const int32 R = FMath::CeilToInt((VLTroopShipDeck::StemX + Margin) / CellSize) + 1;
	for (const TWeakObjectPtr<AVLTroopShip>& Other : Ships)
	{
		if (!Other.IsValid() || Other.Get() == For || !Other->IsAfloat() || (Other->IsSailing() && !Other->IsDocking()))
		{
			continue;
		}
		FIntPoint C;
		if (!ToCell(FVector2D(Other->GetActorLocation()), C))
		{
			continue;
		}
		for (int32 dy = -R; dy <= R; ++dy)
		{
			for (int32 dx = -R; dx <= R; ++dx)
			{
				const FIntPoint N(C.X + dx, C.Y + dy);
				if (N.X >= 0 && N.Y >= 0 && N.X < DimX && N.Y < DimY && Other->HullNear(CellMid(N), Margin))
				{
					Out[Idx(N)] = 1;
				}
			}
		}
	}
}

bool UVLFleet::GoalNear(const FVector2D& From, const FVector2D& Point, float Reach, float WantRoom, float MaxShift, const AVLTroopShip* For, FVector2D& Out) const
{
	// the open cell nearest the point (its own water), then, within MaxShift of it, the nearest where a hull lying in any
	// heading has WantRoom to the shore and no other ship lying still is in the way; none such: the roomiest there
	FVector2D Base;
	if (!NearestOpen(From, Point, Reach, Base))
	{
		return false;
	}
	const int32 Start = OpenCellNear(From, 8);
	FIntPoint C;
	if (Start == INDEX_NONE || !ToCell(Base, C))
	{
		Out = Base;
		return true;
	}
	const int32 R = FMath::CeilToInt(MaxShift / CellSize);
	const float Margin = VLTroopShipDeck::StemX + 200.f;
	float BestD = TNumericLimits<float>::Max(), BestRoom = -1.f, RoomyD = TNumericLimits<float>::Max();
	FVector2D Best = Base, Roomy = Base;
	for (int32 dy = -R; dy <= R; ++dy)
	{
		for (int32 dx = -R; dx <= R; ++dx)
		{
			const FIntPoint N(C.X + dx, C.Y + dy);
			if (N.X < 0 || N.Y < 0 || N.X >= DimX || N.Y >= DimY || !Open[Idx(N)] || Sea[Idx(N)] != Sea[Start])
			{
				continue;
			}
			const FVector2D P = CellMid(N);
			const float D = FVector2D::Distance(P, Base);
			if (D > MaxShift || ShipIn(P, Margin, For, For != nullptr))     // (a goal another ship sails to is taken)
			{
				continue;
			}
			const float Rm = RoomAt(P);
			if (Rm >= WantRoom && D < BestD)
			{
				BestD = D;
				Best = P;
			}
			if (Rm > BestRoom + 1.f || (FMath::Abs(Rm - BestRoom) <= 1.f && D < RoomyD))
			{
				BestRoom = Rm;
				RoomyD = D;
				Roomy = P;
			}
		}
	}
	Out = BestD < TNumericLimits<float>::Max() ? Best : Roomy;
	return true;
}

bool UVLFleet::LineKeep(const FVector2D& A, const FVector2D& B, float MinRoom, const TArray<uint8>& Taken) const
{
	// open water all the way, clear of ships lying still, and no nearer the shore than the route searched (or roomy)
	const float Len = FVector2D::Distance(A, B);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Len / (CellSize * 0.4f)));
	for (int32 i = 0; i <= Steps; ++i)
	{
		FIntPoint C;
		if (!ToCell(FMath::Lerp(A, B, float(i) / Steps), C) || !Open[Idx(C)] || Taken[Idx(C)] || Room[Idx(C)] < MinRoom - 0.01f)
		{
			return false;
		}
	}
	return true;
}

bool UVLFleet::FindRoute(const FVector2D& From, const FVector2D& To, TArray<FVector2D>& Out, const AVLTroopShip* For) const
{
	Out.Reset();
	const int32 Start = OpenCellNear(From, 8);
	FIntPoint GoalC;
	if (Start == INDEX_NONE || !ToCell(To, GoalC) || !Open[Idx(GoalC)] || Sea[Idx(GoalC)] != Sea[Start])
	{
		return false;
	}
	const int32 Goal = Idx(GoalC);
	// (2026-11-30) ships lying still are rocks to it (not where it starts or ends); no way round them: through
	TArray<uint8> Taken;
	MarkShips(For, Taken);
	if (Taken[Goal])
	{
		Taken.Init(0, DimX * DimY);
	}
	if (Taken[Start])
	{
		// (it lies hard by one: from where it is, away from it)
		const int32 sx = Start % DimX, sy = Start / DimX;
		for (int32 dy = -3; dy <= 3; ++dy)
		{
			for (int32 dx = -3; dx <= 3; ++dx)
			{
				const int32 nx = sx + dx, ny = sy + dy;
				if (nx >= 0 && ny >= 0 && nx < DimX && ny < DimY)
				{
					Taken[ny * DimX + nx] = 0;
				}
			}
		}
	}
	// A* over the open cells (a diagonal only where both cells beside it are open). (2026-11-30) A cell costs more the
	// less room a hull has there to swing (under RouteRoom cells: about half its length), so routes keep to the middle
	// of the water: 4x hard by the shore, 1.75x at 10 m, 1x from 15 m
	TArray<float> Cost;
	TArray<int32> Parent;
	Cost.Init(TNumericLimits<float>::Max(), Open.Num());
	Parent.Init(INDEX_NONE, Open.Num());
	struct FItem
	{
		float F;
		int32 Cell;
		bool operator<(const FItem& O) const { return F < O.F; }
	};
	TArray<FItem> Heap;
	auto Guess = [this, GoalC](int32 c)
	{
		const int32 dx = FMath::Abs(c % DimX - GoalC.X), dy = FMath::Abs(c / DimX - GoalC.Y);
		return float(FMath::Max(dx, dy)) + 0.4142f * FMath::Min(dx, dy);
	};
	auto Free = [this, &Taken](int32 c) { return Open[c] && !Taken[c]; };
	Cost[Start] = 0.f;
	Heap.HeapPush({ Guess(Start), Start });
	bool bFound = false;
	while (Heap.Num() > 0)
	{
		FItem It;
		Heap.HeapPop(It, EAllowShrinking::No);
		if (It.Cell == Goal)
		{
			bFound = true;
			break;
		}
		if (It.F > Cost[It.Cell] + Guess(It.Cell) + 0.001f)
		{
			continue;
		}
		const int32 cx = It.Cell % DimX, cy = It.Cell / DimX;
		for (int32 dy = -1; dy <= 1; ++dy)
		{
			for (int32 dx = -1; dx <= 1; ++dx)
			{
				const int32 nx = cx + dx, ny = cy + dy;
				if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= DimX || ny >= DimY || !Free(ny * DimX + nx))
				{
					continue;
				}
				if (dx != 0 && dy != 0 && (!Free(cy * DimX + nx) || !Free(ny * DimX + cx)))
				{
					continue;
				}
				const int32 n = ny * DimX + nx;
				const float Short = FMath::Max(RouteRoom - Room[n], 0.f) / (RouteRoom - 2.f);
				const float G = Cost[It.Cell] + (dx != 0 && dy != 0 ? 1.4142f : 1.f) * (1.f + 3.f * Short * Short);
				if (G < Cost[n])
				{
					Cost[n] = G;
					Parent[n] = It.Cell;
					Heap.HeapPush({ G + Guess(n), n });
				}
			}
		}
	}
	if (!bFound)
	{
		// (no way round the ships lying still: the way as if they were not there; it waits for them or slips by)
		return For && Taken.Contains(1) ? FindRoute(From, To, Out, nullptr) : false;
	}
	TArray<FVector2D> Cells;
	TArray<float> Rooms;
	for (int32 c = Goal; c != INDEX_NONE; c = Parent[c])
	{
		Cells.Add(CellMid(FIntPoint(c % DimX, c / DimX)));
		Rooms.Add(Room[c]);
	}
	Algo::Reverse(Cells);
	Algo::Reverse(Rooms);
	// pulled straight: from each corner to the furthest cell of the way it sees over open water, never nearer the
	// shore than the cells of the way between it (nor than RouteRoom where they had more)
	int32 At = 0;
	Out.Add(Cells[0]);
	TArray<float> MinRoom;
	while (At < Cells.Num() - 1)
	{
		MinRoom.Reset();
		float M = RouteRoom;
		for (int32 j = At; j < Cells.Num(); ++j)
		{
			M = FMath::Min(M, Rooms[j]);
			MinRoom.Add(M);
		}
		int32 Far = At + 1;
		for (int32 j = Cells.Num() - 1; j > At + 1; --j)
		{
			if (LineKeep(Cells[At], Cells[j], MinRoom[j - At], Taken))
			{
				Far = j;
				break;
			}
		}
		Out.Add(Cells[Far]);
		At = Far;
	}
	return true;
}

// ================================================================================================ console

namespace
{
	AVLTroopShip* PlayersShip(UWorld* World, int32 Index)
	{
		const UVLFleet* Fleet = UVLFleet::Get(World);
		if (!Fleet)
		{
			return nullptr;
		}
		if (Index >= 0)
		{
			return Fleet->GetShips().IsValidIndex(Index) ? Fleet->GetShips()[Index].Get() : nullptr;
		}
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			if (S.IsValid() && S->GetTeam() == UVLBattle::Mine())       // (multiplayer: this game's player's)
			{
				return S.Get();
			}
		}
		return nullptr;
	}

	/** The ground at X Y (the path grid's floor there, else Z). */
	FVector GroundAt(UWorld* World, float X, float Y, float Z)
	{
		if (UVLGrid* Grid = UVLGrid::Get(World); Grid && Grid->EnsureBuilt())
		{
			const int32 Node = Grid->NearestNode(FVector(X, Y, Z), 8);
			if (Node != INDEX_NONE)
			{
				const FVector P = Grid->NodePos(Node);
				return FVector2D::Distance(FVector2D(P), FVector2D(X, Y)) < Grid->GetCellSize() ? FVector(X, Y, P.Z) : P;
			}
		}
		return FVector(X, Y, Z);
	}

	/** "sel" the selection, "all" every troop of the ship's side, "heroes", "platoon N", "near [m]": troops within that of the ship. */
	void ShipUnits(UWorld* World, const AVLTroopShip* Ship, const TArray<FString>& Args, int32 From, TArray<AVLKing*>& Out)
	{
		UVLCommand* Command = UVLCommand::Get(World);
		const UVLBattle* Battle = UVLBattle::Get(World);
		const FString Who = Args.IsValidIndex(From) ? Args[From].ToLower() : TEXT("sel");
		if (!Command || !Battle)
		{
			return;
		}
		if (Who == TEXT("sel"))
		{
			Command->GetSelection(Out);
		}
		else if (Who == TEXT("platoon"))
		{
			Command->GetPlatoon(Args.IsValidIndex(From + 1) ? FCString::Atoi(*Args[From + 1]) - 1 : 0, Out);
		}
		else
		{
			const float Near = Who == TEXT("near") ? (Args.IsValidIndex(From + 1) ? FCString::Atof(*Args[From + 1]) : 80.f) * 100.f : 1e9f;
			for (AVLKing* U : Battle->AllUnits())
			{
				const bool bHero = !U->IsTroop() || U->IsJonathan();
				if (U->IsAlive() && U->Team == Ship->GetTeam() && !U->bTowerGuard && !U->bAmbient && FVector::Dist2D(U->GetFeet(), Ship->GetActorLocation()) < Near
					&& (Who == TEXT("heroes") ? bHero : (U->IsTroop() && U->KindId() != EVLUnitKind::Builder)))
				{
					Out.Add(U);
				}
			}
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdShip(TEXT("vl.Ship"),
		TEXT("vl.Ship [#n] state | board <sel|all|heroes|near [m]|platoon N> [run] | put <who> | storm [sel|near [m]] | capture [team] | unload [X Y] | select [add] | groupsail X Y [queue] | pick | pickat X Y | pickstate | sail X Y [queue] | patrol X Y [add] | dock [X Y [R m]] | stop | moor X Y Yaw | pos | attack (the selection attacks it) | hp | dismiss [yes|no|now] | slips | berths | overlaps   (#n: which ship, default the player's first; X Y in cm)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* World)
		{
			TArray<FString> Args(InArgs);
			int32 Index = -1;
			if (Args.Num() > 0 && Args[0].StartsWith(TEXT("#")))
			{
				Index = FCString::Atoi(*Args[0].Mid(1));
				Args.RemoveAt(0);
			}
			UVLFleet* Fleet = UVLFleet::Get(World);
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : TEXT("state");
			if (!Fleet)
			{
				return;
			}
			if (Verb == TEXT("state"))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d ship(s)"), Fleet->GetShips().Num());
				int32 i = 0;
				for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
				{
					if (const AVLTroopShip* Ship = S.Get())
					{
						TArray<AVLKing*> In;
						Ship->GetAboard(In);
						float Health = 0.f;
						for (const AVLKing* U : In)
						{
							Health += U->GetHealthFrac();
						}
						UE_LOG(LogSovereignRealms, Log, TEXT("ship #%d %s team %d at %s yaw %.0f: %s; aboard %d of %d, coming %d, landed %d at %s, health of those aboard %.2f; can dock %d at %s, last dock %.2f s; aground %d"), i, *Ship->GetName(), Ship->GetTeam(),
							*Ship->GetActorLocation().ToCompactString(), Ship->GetActorRotation().Yaw, *Ship->DescribeState(), In.Num(), Ship->GetCapacity(), Ship->NumComing(), Ship->IsLanded() ? 1 : 0,
							*Ship->GetLandPoint().ToCompactString(), In.Num() > 0 ? Health / In.Num() : 0.f, Ship->CanDock() ? 1 : 0, *Ship->GetDockPoint().ToCompactString(), Ship->GetLastDockSeconds(),
							Fleet->HullAground(FVector2D(Ship->GetActorLocation()), Ship->GetActorRotation().Yaw));
					}
					++i;
				}
				return;
			}
			if (Verb == TEXT("spawn"))
			{
				// vl.Ship spawn <transport|scout|galleon|troop> [team] [X Y [Yaw]]: a ship of that kind (VLFleetKinds.cpp)
				Args.RemoveAt(0);
				VLFleetKinds::SpawnCommand(World, Args);
				return;
			}
			if (Verb == TEXT("overlaps"))
			{
				// (2026-12-02) every two ships afloat whose hulls overlap now: their names, states and how deep
				const TArray<TWeakObjectPtr<AVLTroopShip>>& All = Fleet->GetShips();
				int32 N = 0;
				for (int32 a = 0; a < All.Num(); ++a)
				{
					for (int32 b = a + 1; b < All.Num(); ++b)
					{
						const AVLTroopShip* A = All[a].Get();
						const AVLTroopShip* B = All[b].Get();
						float Gap = 0.f;
						if (A && B && A->IsAfloat() && B->IsAfloat() && HullsOverlap(A, B, Gap))
						{
							++N;
							UE_LOG(LogSovereignRealms, Log, TEXT("ship overlap: #%d %s (%s, team %d, %s) and #%d %s (%s, team %d, %s): %.0f cm deep"), a, *A->GetName(), A->KindName(), A->GetTeam(), *A->DescribeState(),
								b, *B->GetName(), B->KindName(), B->GetTeam(), *B->DescribeState(), -HullGap(FVector2D(A->GetActorLocation()), A->GetActorRotation().Yaw, A->Plan(), FVector2D(B->GetActorLocation()), B->GetActorRotation().Yaw, B->Plan()));
						}
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship overlaps: %d"), N);
				return;
			}
			if (Verb == TEXT("slips"))
			{
				// (2026-12-02) the harbours' slips: who lies in each (or is gliding in or out), where it lies across the slip, and
				// how many points of its hull's outline are over a pier or a quay (0: clear); every two hulls overlapping
				// [troop|galleon|transport|scout]: where a ship of that kind lies in each and lines up at its mouth
				const FString What = Args.Num() > 1 ? Args[1].ToLower() : FString(TEXT("troop"));
				const uint8 Kind = What == TEXT("transport") || What == TEXT("hulk") ? 2 : What.StartsWith(TEXT("scout")) ? 3 : What == TEXT("galleon") ? 1 : 0;
				const TArray<FVLSlip>& All = Fleet->GetSlips();
				for (int32 i = 0; i < All.Num(); ++i)
				{
					const FVLSlip& S = All[i];
					FVLBerth B;
					Fleet->SlipBerth(i, VLFleetKinds::PlanOf(Kind), B);
					UE_LOG(LogSovereignRealms, Log, TEXT("ship slip berth: %d kind %d lie %.0f %.0f yaw %.0f mouth %.0f %.0f axis %.3f %.3f land %.0f %.0f %.0f free %d"), i, int32(Kind), B.At.X, B.At.Y, B.Yaw, B.Mouth.X, B.Mouth.Y,
						S.Axis.X, S.Axis.Y, B.Land.X, B.Land.Y, B.Land.Z, Fleet->SlipFree(i, nullptr) ? 1 : 0);
					FString Who = TEXT("free");
					for (const TWeakObjectPtr<AVLTroopShip>& W : Fleet->GetShips())
					{
						const AVLTroopShip* Ship = W.Get();
						if (Ship && Ship->IsAfloat() && Ship->GetSlip() == i)
						{
							const FVector2D P(Ship->GetActorLocation());
							Who = FString::Printf(TEXT("%s (%s, team %d, %s%s): middle %.0f cm out, %.0f across, stem %.0f cm off the quay, landed %d, pier hits %d now, %d at most in its last glide"), *Ship->GetName(), Ship->KindName(),
								Ship->GetTeam(), *Ship->DescribeState(), Ship->IsGliding() ? TEXT(", gliding") : TEXT(""), S.AlongOf(P), S.AcrossOf(P), S.AlongOf(P) - Ship->Plan().StemX, Ship->IsLanded() ? 1 : 0,
								Ship->PierHits(), Ship->GetGlidePierHits());
						}
					}
					UE_LOG(LogSovereignRealms, Log, TEXT("ship slip %d at %.0f %.0f (%.1f m wide, fingers %.1f m): %s"), i, S.Head.X, S.Head.Y, S.HalfW / 50.f, S.Len / 100.f, *Who);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship slips: %d"), All.Num());
				return;
			}
			if (Verb == TEXT("berths"))
			{
				// (2026-12-02) berths [troop|galleon|transport|scout] [spacing m]: every berth of the map for that kind, where
				// it lies snug (the probe of the landings, Tools/unload_probe.py), by a harbour or on a shore
				const FString What = Args.Num() > 1 ? Args[1].ToLower() : FString(TEXT("troop"));
				const uint8 Kind = What == TEXT("transport") || What == TEXT("hulk") ? 2 : What.StartsWith(TEXT("scout")) ? 3 : What == TEXT("galleon") ? 1 : 0;
				const float Spacing = (Args.Num() > 2 ? FCString::Atof(*Args[2]) : 15.f) * 100.f;
				const AVLTroopShip* Any = PlayersShip(World, -1);
				if (!Fleet->EnsureChart(Any ? Any->GetActorLocation().Z : Fleet->GetSeaZ()))
				{
					return;
				}
				const FVLShipPlan& Plan = VLFleetKinds::PlanOf(Kind);
				TArray<FVLBerth> Berths;
				Fleet->ListBerths(Plan, Spacing, Berths);
				UVLHarbours* Harbours = UVLHarbours::Get(World);
				for (int32 i = 0; i < Berths.Num(); ++i)
				{
					const FVLBerth& B = Berths[i];
					FString Where = TEXT("shore");
					for (int32 h = 0; Harbours && h < Harbours->GetHarbours().Num(); ++h)
					{
						if (FVector2D::Distance(FVector2D(Harbours->GetHarbours()[h].At), B.At) < UVLHarbours::BerthRadius)
						{
							Where = FString::Printf(TEXT("harbour %d team %d"), h, Harbours->GetHarbours()[h].Team);
							break;
						}
					}
					const FVector2D Lie = Fleet->Snug(B, &Plan);
					UE_LOG(LogSovereignRealms, Log, TEXT("ship berth: #%d kind %d at %.0f %.0f yaw %.0f lie %.0f %.0f land %.0f %.0f %.0f %s"), i, int32(Kind), B.At.X, B.At.Y, B.Yaw, Lie.X, Lie.Y, B.Land.X, B.Land.Y, B.Land.Z, *Where);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship berths: %d for kind %d"), Berths.Num(), int32(Kind));
				return;
			}
			AVLTroopShip* Ship = PlayersShip(World, Index);
			if (!Ship)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: no such ship"));
				return;
			}
			if (Verb == TEXT("board") || Verb == TEXT("put"))
			{
				TArray<AVLKing*> Units;
				ShipUnits(World, Ship, Args, 1, Units);
				int32 N = 0;
				if (Verb == TEXT("board"))
				{
					N = Ship->OrderBoard(Units, Args.Last().ToLower() == TEXT("run"));
				}
				else
				{
					for (AVLKing* U : Units)
					{
						N += Ship->PutAboard(U) ? 1 : 0;
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s %d of %d unit(s)"), *Verb, N, Units.Num());
			}
			else if (Verb == TEXT("storm"))
			{
				// (2026-12-02) storm [sel | near [m]]: the selection, or the other side's troops within m (default 40) of
				// the ship, storm it (VLTroopShipBoarding.cpp: as many as it has room for)
				TArray<AVLKing*> Units;
				const FString Who = Args.IsValidIndex(1) ? Args[1].ToLower() : TEXT("near");
				if (Who == TEXT("sel"))
				{
					if (UVLCommand* Command = UVLCommand::Get(World))
					{
						Command->GetSelection(Units);
					}
				}
				else if (const UVLBattle* Battle = UVLBattle::Get(World))
				{
					const float Near = (Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 40.f) * 100.f;
					for (AVLKing* U : Battle->AllUnits())
					{
						if (U->IsAlive() && U->Team >= 0 && U->Team != Ship->GetTeam() && !U->bTowerGuard && !U->bAmbient && FVector::Dist2D(U->GetFeet(), Ship->GetActorLocation()) < Near)
						{
							Units.Add(U);
						}
					}
				}
				const int32 Asked = Units.Num();
				const int32 N = Ship->OrderStorm(Units, true);
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: storm %s (%s, team %d): %d of %d set out; room left %d of %d"), *Ship->GetName(), Ship->KindName(), Ship->GetTeam(), N, Asked, Ship->StormRoom(), Ship->GetCapacity());
			}
			else if (Verb == TEXT("capture"))
			{
				// (2026-12-02) capture [team]: the ship is that side's at once (default the other), as a storm that took it
				const int32 To = Args.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Args[1]), 0, 1) : 1 - Ship->GetTeam();
				Ship->CaptureBy(To);
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: capture: %s is team %d"), *Ship->GetName(), Ship->GetTeam());
			}
			else if (Verb == TEXT("unload"))
			{
				// unload [X Y]: (to that spot, as the Unload pick sends them; without: the block beyond the gangplank)
				FVector To = Args.Num() >= 3 ? GroundAt(World, FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Ship->GetLandPoint().Z) : FVector::ZeroVector;
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload %d"), Ship->Unload(Args.Num() >= 3 ? &To : nullptr));
			}
			else if (Verb == TEXT("select"))
			{
				// the ship is the selection (as a click on it makes it); select add: added to the ships selected (Shift + click)
				APlayerController* PC = World->GetFirstPlayerController();
				AVLKing* King = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
				if (King)
				{
					AVLTroopShip::SelectShips(King, { Ship }, Args.IsValidIndex(1) && Args[1].Equals(TEXT("add"), ESearchCase::IgnoreCase));
				}
				TArray<AVLTroopShip*> Sel;
				AVLTroopShip::GetSelectedShips(World, Sel);
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: selected %s: %s (%d ship(s) selected)"), *Ship->GetName(), Sel.Contains(Ship) ? TEXT("yes") : TEXT("no"), Sel.Num());
			}
			else if (Verb == TEXT("groupsail") && Args.Num() >= 3)
			{
				// groupsail X Y: the ships selected sent there together, as the minimap's right click (spread: GroupGoals)
				const FVector At(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Fleet->GetSeaZ());
				TArray<AVLTroopShip*> Sel;
				AVLTroopShip::GetSelectedShips(World, Sel);
				TArray<FVector> Goals;
				AVLTroopShip::GroupGoals(Sel, At, Goals);
				for (int32 i = 0; i < Sel.Num(); ++i)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("ship: groupsail: %s at %s -> its place %.0f %.0f"), *Sel[i]->GetName(), *Sel[i]->GetActorLocation().ToCompactString(), Goals[i].X, Goals[i].Y);
				}
				AVLTroopShip::OrderFromMap(World, At, Args.IsValidIndex(3) && Args[3].Equals(TEXT("queue"), ESearchCase::IgnoreCase));
			}
			else if (Verb == TEXT("pick") || Verb == TEXT("pickstate") || Verb == TEXT("pickat"))
			{
				// pick: the Unload pick armed, as the panel's Unload button does (the ship selected); pickat X Y: its left
				// click on the ground there; pickstate: whether it is armed, the system pointer, the selection
				UVLCommand* Command = UVLCommand::Get(World);
				APlayerController* PC = World->GetFirstPlayerController();
				if (Verb == TEXT("pick"))
				{
					AVLTroopShip::BeginUnloadPick(World);
				}
				else if (Verb == TEXT("pickat") && Args.Num() >= 3)
				{
					AVLTroopShip::UnloadPickGround(World, GroundAt(World, FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Ship->GetLandPoint().Z));
				}
				TArray<AVLKing*> Sel;
				if (Command)
				{
					Command->GetSelection(Sel);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: state armed=%d system_pointer=%d (0: hidden) ship_selected=%d units_selected=%d aboard=%d"), Command && Command->GetArmed() == EVLArm::Unload ? 1 : 0,
					PC ? int32(PC->CurrentMouseCursor.GetValue()) : -1, AVLTroopShip::Selected(World) == Ship ? 1 : 0, Sel.Num(), Ship->NumAboard());
			}
			else if (Verb == TEXT("sail") && Args.Num() >= 3)
			{
				const bool bOk = Ship->SailTo(FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Ship->GetActorLocation().Z), Args.Last().ToLower() == TEXT("queue"));
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: sail %s"), bOk ? TEXT("ordered") : TEXT("refused"));
			}
			else if (Verb == TEXT("patrol") && Args.Num() >= 3)
			{
				const bool bOk = Ship->OrderPatrol(FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Ship->GetActorLocation().Z), Args.Last().ToLower() == TEXT("add"));
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: patrol %s"), bOk ? TEXT("ordered") : TEXT("refused"));
			}
			else if (Verb == TEXT("chart"))
			{
				// chart [R cells]: the chart round it, north (+X) up: # land, . water, o open, (space) deep, S its middle
				Fleet->EnsureChart(Ship->GetActorLocation().Z);
				const int32 R = Args.Num() >= 2 ? FCString::Atoi(*Args[1]) : 30;
				const FVector2D Mid(Ship->GetActorLocation());
				for (int32 dx = R; dx >= -R; --dx)
				{
					FString Row;
					for (int32 dy = -R; dy <= R; ++dy)
					{
						const FVector2D P = Mid + FVector2D(dx, dy) * 250.f;
						Row.AppendChar(dx == 0 && dy == 0 ? TEXT('S') : Fleet->IsDeep(P) ? TEXT(' ') : Fleet->IsOpen(P) ? TEXT('o') : Fleet->IsWater(P) ? TEXT('.') : TEXT('#'));
					}
					UE_LOG(LogSovereignRealms, Log, TEXT("ship chart |%s|"), *Row);
				}
			}
			else if (Verb == TEXT("hull"))
			{
				// hull [dYaw] [dX dY]: what each point of HullAground meets, the ship turned and moved by that much
				const float DYaw = Args.Num() >= 2 ? FCString::Atof(*Args[1]) : 0.f;
				const FVector2D D(Args.Num() >= 4 ? FCString::Atof(*Args[2]) : 0.f, Args.Num() >= 4 ? FCString::Atof(*Args[3]) : 0.f);
				const float Yaw = Ship->GetActorRotation().Yaw + DYaw;
				const FVector2D At = FVector2D(Ship->GetActorLocation()) + D;
				Fleet->EnsureChart(Ship->GetActorLocation().Z);
				const FVector2D Fwd = Dir2D(Yaw), Side(-Fwd.Y, Fwd.X);
				FCollisionObjectQueryParams Solid;
				Solid.AddObjectTypesToQuery(ECC_WorldStatic);
				Solid.AddObjectTypesToQuery(ECC_WorldDynamic);
				const FCollisionQueryParams Params = ChartParams(World);
				const float Z = Fleet->GetSeaZ();
				for (const float X : { Deck::SternX + 40.f, Deck::SternX * 0.55f, 0.f, Deck::StemX * 0.5f, Deck::StemX - 70.f })
				{
					for (const float Y : { -1.f, 0.f, 1.f })
					{
						const FVector2D P = At + Fwd * X + Side * (Y * (Deck::HalfBeam - 40.f));
						FHitResult Hit;
						const bool bHit = World->LineTraceSingleByObjectType(Hit, FVector(P.X, P.Y, Z + 2200.f), FVector(P.X, P.Y, Z - Deck::Draught - 40.f), Solid, Params);
						UE_LOG(LogSovereignRealms, Log, TEXT("ship hull: %+.0f %+.0f (%.0f %.0f): %s %.0f%s"), X, Y, P.X, P.Y, bHit && Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("clear"),
							bHit ? Hit.ImpactPoint.Z : 0.0, Fleet->IsWater(P) ? TEXT("") : TEXT(" (not water on the chart)"));
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship hull: aground %d"), Fleet->HullAground(At, Yaw));
			}
			else if (Verb == TEXT("dock") && Args.Num() >= 3)
			{
				// dock X Y [R m]: into the free berth within R (default its dock range) nearest that point, as the AI's ferry does
				const float R = Args.Num() >= 4 ? FCString::Atof(*Args[3]) * 100.f : AVLTroopShip::DockRange;
				const bool bOk = Ship->DockNear(FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Ship->GetActorLocation().Z), R);
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: dock near %s %s"), *Args[1], bOk ? TEXT("ordered") : TEXT("refused: no free berth in reach"));
			}
			else if (Verb == TEXT("dock"))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: dock %s"), Ship->Dock() ? TEXT("ordered") : TEXT("refused: no berth in reach"));
			}
			else if (Verb == TEXT("stop"))
			{
				Ship->StopSailing();
			}
			else if (Verb == TEXT("dismiss"))
			{
				// (2026-12-09) dismiss: K with the ship selected (select it first: vl.Ship select); dismiss yes|no: the
				// warning's Dismiss / Cancel; dismiss now: scuttled at once, nothing asked
				const FString Answer = Args.IsValidIndex(1) ? Args[1].ToLower() : FString();
				APlayerController* PC = World->GetFirstPlayerController();
				AVLHUD* HUD = PC ? Cast<AVLHUD>(PC->GetHUD()) : nullptr;
				if (Answer == TEXT("now"))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("ship: dismiss now %s"), Ship->Dismiss() ? TEXT("done") : TEXT("refused"));
				}
				else if ((Answer == TEXT("yes") || Answer == TEXT("no")) && HUD)
				{
					HUD->AnswerShipDismiss(Answer == TEXT("yes"));
				}
				else
				{
					AVLTroopShip::DismissCommand(World);
					UE_LOG(LogSovereignRealms, Log, TEXT("ship: dismiss asked of %s (%d aboard): warning %s"), *Ship->GetName(), Ship->NumLostIfDismissed(),
						HUD && HUD->IsShipDismissAsked() ? TEXT("up") : TEXT("not up"));
				}
			}
			else if (Verb == TEXT("remove"))
			{
				// (tests) the ship gone at once, nobody aboard (they are put ashore by its gangplank, else killed)
				Ship->Scrap();
			}
			else if (Verb == TEXT("moor") && Args.Num() >= 4)
			{
				Ship->Moor(FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Ship->GetActorLocation().Z), FCString::Atof(*Args[3]));
			}
			else if (Verb == TEXT("attack") || Verb == TEXT("hp"))
			{
				// attack: the selection attacks this ship as a right click on it does (UVLCommand::OrderChain: an enemy ship
				// is a target, empty or not). hp: its hull's health
				if (Verb == TEXT("attack"))
				{
					TArray<AVLKing*> Units;
					if (UVLCommand* Command = UVLCommand::Get(World))
					{
						Command->GetSelection(Units);
						const bool bOk = Command->OrderChain(Units, Ship, Ship->GetActorLocation(), false, EVLFormation::Line, false);
						UE_LOG(LogSovereignRealms, Log, TEXT("ship: attack by %d unit(s) %s"), Units.Num(), bOk ? TEXT("ordered") : TEXT("refused"));
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s team %d hull %.0f / %.0f%s"), *Ship->GetName(), Ship->GetTeam(), Ship->GetHealth(), Ship->GetMaxHealth(), Ship->IsAfloat() ? TEXT("") : TEXT(" (going down)"));
			}
			else if (Verb == TEXT("probe"))
			{
				// why a click might miss it (tests: Tools/ship_maps_probe.py): what the overview camera's focus takes as the
				// ground at its middle, what a visibility ray straight down meets there, and what the pointer picks at
				// its middle on the screen as the view is now
				const FVector Mid = Ship->GetActorLocation();
				if (UVLCameraGround* CamGround = UVLCameraGround::Get(World))
				{
					float Z = 0.f, Top = 0.f, Water = 0.f;
					const bool bOk = CamGround->SurfaceAt(FVector2D(Mid), Z, &Top, &Water);
					UE_LOG(LogSovereignRealms, Log, TEXT("ship probe: camera ground at its middle %s: %.0f (terrain %.0f, water %.0f), the sea %.0f"), bOk ? TEXT("found") : TEXT("NOT found"), Z, Top, Water, Mid.Z);
				}
				TArray<FHitResult> Hits;
				FCollisionQueryParams Params(TEXT("ShipProbe"), true);
				World->LineTraceMultiByChannel(Hits, Mid + FVector(0.f, 0.f, 6000.f), Mid - FVector(0.f, 0.f, 3000.f), ECC_Visibility, Params);
				FCollisionObjectQueryParams All(FCollisionObjectQueryParams::AllObjects);
				TArray<FHitResult> Over;
				World->LineTraceMultiByObjectType(Over, Mid + FVector(0.f, 0.f, 6000.f), Mid - FVector(0.f, 0.f, 3000.f), All, Params);
				for (const TArray<FHitResult>* List : { &Hits, &Over })
				{
					for (const FHitResult& H : *List)
					{
						const AActor* A = H.GetActor();
						FString Tags;
						for (const FName& T : A ? A->Tags : TArray<FName>())
						{
							Tags += T.ToString() + TEXT(" ");
						}
						UE_LOG(LogSovereignRealms, Log, TEXT("ship probe: %s ray meets %s (%s, %s) at %.0f%s%s; tags %s"), List == &Hits ? TEXT("visibility") : TEXT("objects"), A ? *A->GetName() : TEXT("?"),
							A ? *A->GetClass()->GetName() : TEXT("-"), H.GetComponent() ? *H.GetComponent()->GetName() : TEXT("-"), H.ImpactPoint.Z, H.bBlockingHit ? TEXT(" blocking") : TEXT(""),
							A && A->IsHidden() ? TEXT(" hidden") : TEXT(""), *Tags);
					}
				}
				APlayerController* PC = World->GetFirstPlayerController();
				AVLKing* King = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
				FVector2D S;
				if (King && PC->ProjectWorldLocationToScreen(Mid + FVector(0.f, 0.f, 300.f), S))
				{
					FVector Ground = FVector::ZeroVector;
					const AActor* Got = King->PickAt(PC, S, &Ground);
					UE_LOG(LogSovereignRealms, Log, TEXT("ship probe: the pointer on its middle (%.0f %.0f px) picks %s, ground %s"), S.X, S.Y, Got ? *Got->GetName() : TEXT("nothing"), *Ground.ToCompactString());
				}
			}
			else if (Verb == TEXT("pos"))
			{
				// where everyone aboard stands, and on what: for the tests
				TArray<AVLKing*> In;
				Ship->GetAboard(In);
				for (const AVLKing* U : In)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("ship: aboard %s at %s"), *U->GetDisplayName(), *U->GetFeet().ToCompactString());
				}
			}
		}));
}
