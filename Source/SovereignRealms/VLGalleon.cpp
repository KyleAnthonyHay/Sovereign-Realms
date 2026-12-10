// The galleon: a troop ship with guns (see VLGalleon.h). Its room, hull and price, its broadsides (the marks, the
// ripple, the balls and what they do where they land), the attack order, and vl.Galleon. Everything else it does is
// AVLTroopShip's (VLTroopShip.cpp).
#include "VLGalleon.h"
#include "VLNet.h"
#include "VLWaterFX.h"

#include "SovereignRealms.h"
#include "VLCommand.h"
#include "VLFog.h"
#include "VLFootDust.h"
#include "VLGalleonDeck.inl"
#include "VLGameMode.h"
#include "VLKing.h"
#include "VLTroopShipDeck.inl"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace
{
	namespace GDeck = VLGalleonDeck;
	constexpr int32 NumGuns = UE_ARRAY_COUNT(GDeck::Guns);

	TAutoConsoleVariable<int32> CVarGalleonLog(TEXT("vl.Galleon.Log"), 0, TEXT("1: a line of the log for every broadside a galleon fires and every ball that lands"));

	bool GalleonLog()
	{
		return CVarGalleonLog.GetValueOnGameThread() != 0;
	}

	UVLFootDust* MakeDust(AActor* Holder, const TCHAR* Name, int32 Pool, float Size, float Growth, float Life, float Drift, float Rise, const FLinearColor& Color, float Glow)
	{
		UVLFootDust* D = NewObject<UVLFootDust>(Holder, Name);
		D->PoolSize = Pool;
		D->Size = Size;
		D->Growth = Growth;
		D->Lifetime = Life;
		D->Drift = Drift;
		D->Rise = Rise;
		D->Color = Color;
		D->Glow = Glow;
		D->DustMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/Materials/MI_Vox_smoke.MI_Vox_smoke"));
		D->SetupAttachment(Holder->GetRootComponent());
		D->RegisterComponent();
		return D;
	}
}

// (the troop ship's own boxes for the pointer: here, by the galleon's, so that VLTroopShip.cpp keeps to one line of it)
void AVLTroopShip::PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const
{
	namespace Deck = VLTroopShipDeck;
	Out.Add(FBox(FVector(Deck::SternX, -Deck::HalfBeam, -Deck::Draught), FVector(Deck::StemX, Deck::HalfBeam, 520.f)));
	Out.Add(FBox(FVector(-60.f, -480.f, 520.f), FVector(260.f, 480.f, Deck::MastZ)));
}

AVLGalleon::AVLGalleon()
{
	Places.Reset();
	for (const FVector& P : GDeck::Main) { Places.Add({ P, 0 }); }
	for (const FVector& P : GDeck::Fore) { Places.Add({ P, 1 }); }
	for (const FVector& P : GDeck::Stern) { Places.Add({ P, 2 }); }
	Health = GalleonHealth;
}

int32 AVLGalleon::GetCapacity() const
{
	return UE_ARRAY_COUNT(GDeck::Main) + UE_ARRAY_COUNT(GDeck::Fore);
}

FVLCost AVLGalleon::Cost()
{
	return FVLCost{ VLRules::Priced(GoldBase), VLRules::Priced(FoodBase) };
}

void AVLGalleon::PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const
{
	namespace Deck = VLTroopShipDeck;
	Out.Add(FBox(FVector(GDeck::SternX, -GDeck::HalfBeam, -Deck::Draught), FVector(GDeck::StemX, GDeck::HalfBeam, GDeck::CastleZ)));
	Out.Add(FBox(FVector(GDeck::MastX - 150.f, -GDeck::SailHalf, GDeck::RailZ + 100.f), FVector(GDeck::MastX + 250.f, GDeck::SailHalf, GDeck::MastZ)));
	Out.Add(FBox(FVector(GDeck::MizzenX - 120.f, -GDeck::MizzenHalf, GDeck::CastleZ), FVector(GDeck::MizzenX + 200.f, GDeck::MizzenHalf, GDeck::MizzenZ)));
}

void AVLGalleon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AVLGalleon, NetVolley);
}

void AVLGalleon::BeginPlay()
{
	Super::BeginPlay();
	// (its guns and balls run from a timer, not from Tick: a sinking ship's tick is off, and its balls in the air must
	// still come down)
	GetWorldTimerManager().SetTimer(GunTimer, this, &AVLGalleon::TickGuns, 1.f / 60.f, true);
}

void AVLGalleon::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(GunTimer);
	for (FBall& B : Balls)
	{
		if (UStaticMeshComponent* Mesh = B.Mesh.Get())
		{
			Mesh->DestroyComponent();
		}
	}
	Balls.Reset();
	if (Holder)
	{
		Holder->Destroy();
		Holder = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

// ------------------------------------------------------------------------------------------------ buying one

AVLGalleon* AVLGalleon::SpawnAtBerth(const UObject* WorldContext, int32 Team, const FVector& Near, float Radius)
{
	UVLFleet* Fleet = UVLFleet::Get(WorldContext);
	if (!Fleet || VLNet::IsClient(WorldContext))
	{
		return nullptr;
	}
	// the sea's height: a ship's of the level, else the chart's, else the point's own
	float Sea = Near.Z;
	bool bHave = false;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		if (S.IsValid() && !bHave)
		{
			Sea = S->SeaZ;
			bHave = true;
		}
	}
	FVLBerth Berth;
	if (!Fleet->EnsureChart(Sea) || !Fleet->FindBerth(FVector2D(Near), Radius, FVector2D(Near), nullptr, Berth))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("galleon: no free berth within %.0f m of %s"), Radius / 100.f, *Near.ToCompactString());
		return nullptr;
	}
	const FVector2D Lie = Fleet->Snug(Berth);
	AVLGalleon* Ship = Cast<AVLGalleon>(Fleet->SpawnShip(FVector(Lie.X, Lie.Y, Sea), Berth.Yaw, Team, 1));
	if (Ship)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s of team %d at its berth %s"), *Ship->GetName(), Team, *Ship->GetActorLocation().ToCompactString());
	}
	return Ship;
}

AVLGalleon* AVLGalleon::Buy(const UObject* WorldContext, int32 Team, const FVector& Near, bool bQuiet, float Radius)
{
	UVLBattle* Battle = UVLBattle::Get(WorldContext);
	if (!Battle || !Battle->CanAfford(Team, Cost()))
	{
		if (Battle && !bQuiet)
		{
			Battle->PushAlertTo(Team, FString::Printf(TEXT("A galleon costs %d gold and %d food"), Cost().Gold, Cost().Food), EVLAlert::Info, &Near);
		}
		return nullptr;
	}
	AVLGalleon* Ship = SpawnAtBerth(WorldContext, Team, Near, Radius);
	if (!Ship)
	{
		if (!bQuiet)
		{
			Battle->PushAlertTo(Team, TEXT("No free berth for a galleon here"), EVLAlert::Info, &Near);
		}
		return nullptr;
	}
	Battle->TrySpend(Team, Cost(), true);
	UE_LOG(LogSovereignRealms, Log, TEXT("galleon: team %d bought %s for %d gold + %d food"), Team, *Ship->GetName(), Cost().Gold, Cost().Food);
	return Ship;
}

// ------------------------------------------------------------------------------------------------ its guns: marks

FVector AVLGalleon::Muzzle(int32 Gun, int32 Side) const
{
	const FVector L = GDeck::Guns[FMath::Clamp(Gun, 0, NumGuns - 1)];
	return GetActorTransform().TransformPosition(FVector(L.X, L.Y * (Side > 0 ? 1.f : -1.f), L.Z));
}

bool AVLGalleon::Bears(const FVector& Point, int32 Side, float* OutDist) const
{
	const FVector L = GetActorTransform().InverseTransformPosition(Point);
	const float S = Side > 0 ? 1.f : -1.f;
	const float GunY = GDeck::Guns[0].Y;
	const float Off = float(L.Y) * S - GunY;                                   // cm out from the row of guns
	const float X0 = GDeck::Guns[0].X, X1 = GDeck::Guns[NumGuns - 1].X;
	const float Along = FMath::Abs(float(L.X) - FMath::Clamp(float(L.X), X0, X1));     // ... and along the hull, beyond its ends
	const float Dist = FMath::Sqrt(FMath::Square(FMath::Max(Off, 0.f)) + FMath::Square(Along));
	if (OutDist)
	{
		*OutDist = Dist;
	}
	return Off > 60.f && Dist <= GunRange && Along <= Off * FMath::Tan(FMath::DegreesToRadians(ArcDegrees)) + 80.f;
}

bool AVLGalleon::IsFoe(const AActor* A) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || !IsValid(A) || A == this)
	{
		return false;
	}
	const int32 T = Battle->TeamOf(A);
	return T >= 0 && T != Team && Battle->IsAlive(A);
}

FVector AVLGalleon::AimFor(const AActor* Mark, const FVector& From) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(Mark))
	{
		return Ship->HullAimPoint(From);
	}
	if (const AVLKing* U = Cast<AVLKing>(Mark))
	{
		return U->GetFeet() + FVector(0.f, 0.f, 40.f);
	}
	return Battle && Mark ? Battle->AimPoint(Mark, From) : (Mark ? Mark->GetActorLocation() : From);
}

AActor* AVLGalleon::FindMark(int32 Side) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Battle)
	{
		return nullptr;
	}
	const FVector Me = GetActorLocation();
	// its ordered mark before any other
	if (AActor* M = AttackMark.Get(); M && IsFoe(M))
	{
		const FVector At = AimFor(M, Me);
		if (Bears(At, Side))
		{
			return M;
		}
		// (2026-12-03) the player's order under way, the mark within reach on this side: this broadside waits for it as
		// the ship swings or closes in, rather than going at something else and reloading as the mark comes to bear
		const float Across = float(GetActorTransform().InverseTransformPosition(At).Y) * (Side > 0 ? 1.f : -1.f);
		if (IsPursuing() && Across > 0.f && HullDistance(At) < GunRange * 1.15f)
		{
			return nullptr;
		}
	}
	// (what the player's own fog of war hides is not fired at: the guns would give it away)
	const bool bFog = UVLBattle::Sees(Team);        // (dev mode: a side its control switch gives sees as the player)
	AActor* Best = nullptr;
	float BestScore = 1e9f;
	auto Take = [&](AActor* A, const FVector& P, float Weight)
	{
		float D = 0.f;
		if (Bears(P, Side, &D) && D * Weight < BestScore && !(bFog && UVLFog::HidesActor(A)))
		{
			BestScore = D * Weight;
			Best = A;
		}
	};
	if (Fleet)
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			if (AVLTroopShip* Ship = S.Get(); Ship && Ship != this && Ship->GetTeam() != Team && Ship->GetTeam() >= 0 && Ship->IsAfloat())
			{
				Take(Ship, Ship->HullAimPoint(Me), 0.5f);
			}
		}
	}
	if (Best)
	{
		return Best;        // a foe's ship first
	}
	FVLUnits Near;
	Battle->UnitsNear(Me, GunRange + 1600.f, Near);
	for (AVLKing* U : Near)
	{
		if (IsValid(U) && U->IsAlive() && U->Team >= 0 && U->Team != Team && !U->bAmbient && !AVLTroopShip::Of(U))
		{
			Take(U, U->GetFeet(), 1.f);
		}
	}
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		AActor* A = B.Actor.Get();
		if (A && B.IsAlive() && B.Team >= 0 && B.Team != Team)
		{
			FVector P = A->GetActorLocation();
			if (Battle->DistanceTo(A, Me, &P) < GunRange + 1200.f)
			{
				Take(A, P, 0.8f);
			}
		}
	}
	return Best;
}

AActor* AVLGalleon::FindMarkAt(const FVector& Point, float Reach) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLFleet* Fleet = UVLFleet::Get(this);
	AActor* Best = nullptr;
	float BestD = Reach;
	if (!Battle)
	{
		return nullptr;
	}
	if (Fleet)
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			if (AVLTroopShip* Ship = S.Get(); Ship && IsFoe(Ship) && Ship->HullDistance(Point) < BestD)
			{
				BestD = Ship->HullDistance(Point);
				Best = Ship;
			}
		}
	}
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		if (AActor* A = B.Actor.Get(); A && IsFoe(A) && Battle->DistanceTo(A, Point) < BestD)
		{
			BestD = Battle->DistanceTo(A, Point);
			Best = A;
		}
	}
	FVLUnits Near;
	Battle->UnitsNear(Point, Reach, Near);
	for (AVLKing* U : Near)
	{
		if (IsFoe(U) && FVector::Dist2D(U->GetFeet(), Point) < BestD)
		{
			BestD = float(FVector::Dist2D(U->GetFeet(), Point));
			Best = U;
		}
	}
	return Best;
}

// ------------------------------------------------------------------------------------------------ the attack order

FVLCannonImpact AVLGalleon::OnBallImpact;

bool AVLGalleon::OrderAttack(AActor* Mark, bool bInPursue)
{
	if (!Mark || !IsFoe(Mark))
	{
		return false;
	}
	// (the joining game: the host finds the foe's thing there, NetAskMore; bFlag: the player's pursuit)
	if (NetSend(EVLNetShipAsk::Attack, TArray<AVLKing*>(), Mark->GetActorLocation(), bInPursue))
	{
		return true;
	}
	AttackMark = Mark;
	bManeuver = true;
	bApproached = false;
	bPursue = bInPursue;
	PursueTries = 0;
	SwingWay = 0;
	bHolding = false;
	PlanAge = 1e3f;
	PursueLog = 0.f;
	if (bPursue && IsSailing() && !bDocking)
	{
		StopSailing();          // (the order replaces its course or its patrol: it goes for the mark from here)
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s (team %d) takes %s as its mark%s, %.0f m off"), *GetName(), Team, *Mark->GetName(), bPursue ? TEXT(" (ordered: it goes for it)") : TEXT(""),
		HullDistance(AimFor(Mark, GetActorLocation())) / 100.f);
	return true;
}

void AVLGalleon::ClearMark()
{
	AttackMark = nullptr;
	bManeuver = false;
	bPursue = false;
	PursueTries = 0;
	SwingWay = 0;
}

void AVLGalleon::NetAskMore(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag)
{
	if (Ask == EVLNetShipAsk::Attack)
	{
		OrderAttack(FindMarkAt(Point), bFlag);
	}
}

AVLGalleon* AVLGalleon::SelectedGalleon(const UObject* WorldContext)
{
	return Cast<AVLGalleon>(AVLTroopShip::Selected(WorldContext));
}

FString AVLGalleon::MarkName(const UObject* WorldContext, const AActor* Mark)
{
	if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(Mark))
	{
		return Ship->KindName();
	}
	if (const AVLKing* U = Cast<AVLKing>(Mark))
	{
		return U->GetDisplayName();
	}
	const UVLBattle* Battle = UVLBattle::Get(WorldContext);
	if (const FVLBuildingState* St = Battle && Mark ? Battle->FindBuilding(Mark) : nullptr)
	{
		return VLRules::Name(St->Kind);
	}
	return Mark ? Mark->GetName() : FString();
}

bool AVLGalleon::OrderAttackFromView(AVLKing* Commander, AActor* Hit)
{
	// (2026-12-10) every galleon of the ships selected takes it as its mark; the others of them (no guns) keep their
	// course. No galleon among them: the click is a sailing order (AVLTroopShip::OrderFromView), as for one ship.
	TArray<AVLTroopShip*> Ships;
	AVLTroopShip::GetSelectedShips(Commander, Ships);
	int32 Marked = 0;
	for (AVLTroopShip* S : Ships)
	{
		AVLGalleon* Ship = Cast<AVLGalleon>(S);
		Marked += (Ship && Hit && Ship->IsFoe(Hit) && Ship->OrderAttack(Hit, true)) ? 1 : 0;
	}
	if (Marked == 0)
	{
		return false;
	}
	if (UVLCommand* Command = UVLCommand::Get(Commander))
	{
		Command->ShowMarker(Hit->GetActorLocation());
	}
	AVLGameMode::PlayOrderSound(Commander);
	return true;
}

FString AVLGalleon::DescribeMark() const
{
	const AActor* M = AttackMark.Get();
	if (!M || !IsFoe(M))
	{
		return FString();
	}
	const FVector P = AimFor(M, GetActorLocation());
	const float Dist = HullDistance(P);
	const TCHAR* What = (Bears(P, 1) || Bears(P, -1)) ? TEXT("firing")
		: !IsPursuing() ? TEXT("fired on as it bears")
		: (Dist > GunRange || (IsSailing() && bApproached)) ? TEXT("closing in") : TEXT("bringing its guns round");
	return FString::Printf(TEXT("Target: %s, %d m: %s."), *MarkName(this, M), FMath::RoundToInt(Dist / 100.f), What);
}

// ------------------------------------------------------------------------------------------------ the pursuit

bool AVLGalleon::FindStand(const AActor* Mark, FVector2D& Out, bool* bOutClose) const
{
	if (bOutClose)
	{
		*bOutClose = false;
	}
	const UVLFleet* Fleet = UVLFleet::Get(this);
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Fleet || !Battle || !Mark)
	{
		return false;
	}
	// (as the enemy's commander finds a point to shell from, FVLCommander::StandOff: rings of points round the mark,
	// open water with Room all round, within Within of the mark; the nearest the ship that it can sail to). First with
	// 15 m of room (more than the 14 m within which a course's end by land docks there: it lies clear of the shore),
	// then nearer the mark; last nearer the shore, 11 m off it (no ground within a gangplank's reach of its entry ports,
	// so it does not lie LANDED, to be stormed; the course there never docks, bHoldOffShore), for a mark that stands
	// back from the water
	const FVector Me = GetActorLocation();
	const FVector2D From(Me);
	const FVector At = Mark->GetActorLocation();
	const FVector2D Target(At);
	auto DistTo = [&](const FVector2D& Q) -> float
	{
		const FVector P(Q.X, Q.Y, At.Z);
		if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(Mark))
		{
			return Ship->HullDistance(P);
		}
		if (const AVLKing* U = Cast<AVLKing>(Mark))
		{
			return float(FVector::Dist2D(U->GetFeet(), P));
		}
		return Battle->DistanceTo(Mark, P);
	};
	struct FTier { float Within, Room; };
	for (const FTier Tier : { FTier{ GunRange * 0.8f, 1500.f }, FTier{ GunRange * 0.95f, 1500.f }, FTier{ GunRange * 0.9f, 1100.f } })
	{
		const float Within = Tier.Within, Room = Tier.Room;
		struct FCand { FVector2D P; float D; };
		TArray<FCand> Cands;
		for (float R = 900.f; R <= Within + 1800.f; R += 300.f)
		{
			const int32 N = FMath::Clamp(FMath::CeilToInt(2.f * PI * R / 600.f), 8, 48);
			for (int32 i = 0; i < N; ++i)
			{
				const float A = 2.f * PI * (i + 0.5f * (int32(R / 300.f) & 1)) / N;
				const FVector2D P = Target + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
				FVector2D Land;
				if (!Fleet->IsOpen(P) || Fleet->RoomAt(P) < Room || DistTo(P) > Within || Fleet->NearestLand(P, Room, Land))
				{
					continue;
				}
				Cands.Add({ P, float(FVector2D::Distance(P, From)) });
			}
		}
		Cands.Sort([](const FCand& A, const FCand& B) { return A.D < B.D; });
		for (int32 i = 0; i < FMath::Min(Cands.Num(), 8); ++i)
		{
			FVector2D Snap;
			if (Fleet->NearestOpen(From, Cands[i].P, 300.f, Snap) && FVector2D::Distance(Snap, Cands[i].P) < 360.f)
			{
				Out = Cands[i].P;
				if (bOutClose)
				{
					*bOutClose = Room < 1400.f;
				}
				return true;
			}
		}
	}
	return false;
}

void AVLGalleon::EndPursuit(const TCHAR* Why, bool bAlert)
{
	const AActor* M = AttackMark.Get();
	UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s (team %d) leaves its mark %s: %s"), *GetName(), Team, *GetNameSafe(M), Why);
	if (bAlert && M && UVLBattle::PlaysHere(Team))
	{
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			const FVector At = GetActorLocation();
			Battle->PushAlertTo(Team, FString::Printf(TEXT("The galleon cannot reach the %s: no open water within its guns' reach"), *MarkName(this, M)), EVLAlert::Info, &At);
		}
	}
	ClearMark();
}

void AVLGalleon::Pursue(float Dt, AActor* M)
{
	const FVector Me = GetActorLocation();
	const FVector P = AimFor(M, Me);
	const float Dist = HullDistance(P);
	const bool bMoving = Cast<AVLKing>(M) != nullptr || Cast<AVLTroopShip>(M) != nullptr;
	const bool bBears = Bears(P, 1) || Bears(P, -1);
	PlanAge += Dt;
	PursueLog -= Dt;
	if (IsSailing())
	{
		if (!bApproached || !LegTarget.Equals(ApproachGoal, 1.f))
		{
			// another course since the order (the helm's): the order is over; the mark is still fired on in passing
			bManeuver = false;
			bPursue = false;
			UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s: a new course; %s is fired on only as it bears"), *GetName(), *GetNameSafe(M));
			return;
		}
		if (Dist < GunRange * 0.8f || (bBears && Dist < GunRange * 0.9f))
		{
			StopSailing();              // near enough: it heaves to (and swings, below, next time)
			UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s heaves to, %s %.0f m off"), *GetName(), *GetNameSafe(M), Dist / 100.f);
			return;
		}
		// a mark that moves, gone well away from where the course was laid for it: laid anew
		if (!(bMoving && PlanAge > 3.f && FVector::Dist2D(M->GetActorLocation(), PlanMarkAt) > 1200.f))
		{
			return;
		}
	}
	else if (bBears && Dist <= GunRange)
	{
		PursueTries = 0;                // it bears: the broadside does the rest (FindMark)
		return;
	}
	else if (!bLanded && Dist <= GunRange * 0.98f)
	{
		// in reach, off its beam: it swings the nearer broadside round to it, where it lies
		const float Yaw = GetActorRotation().Yaw;
		const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(float(P.Y - Me.Y), float(P.X - Me.X)));
		const float A = FMath::FindDeltaAngleDegrees(Yaw, Bearing - 90.f), B = FMath::FindDeltaAngleDegrees(Yaw, Bearing + 90.f);
		// the nearer broadside round; the shore in the way of that swing, the other one the other way (SwingWay: the way
		// it took, kept while it swings, so that it does not dither between them)
		const UVLFleet* Fleet = UVLFleet::Get(this);
		const float Near = FMath::Abs(A) < FMath::Abs(B) ? A : B, Far = FMath::Abs(A) < FMath::Abs(B) ? B : A;
		for (const float Turn : SwingWay != 0 && FMath::Sign(Far) == SwingWay ? TArray<float>{ Far, Near } : TArray<float>{ Near, Far })
		{
			const float NewYaw = Yaw + FMath::Clamp(Turn, -PivotRate * Dt, PivotRate * Dt);
			if (!Fleet || Fleet->HullAground(FVector2D(Me), NewYaw) <= Fleet->HullAground(FVector2D(Me), Yaw))
			{
				SwingWay = int32(FMath::Sign(Turn));
				SetActorRotation(FRotator(0.f, NewYaw, 0.f));
				return;
			}
		}
		// (the shore is in the way of both swings: to a stand with room, below)
	}
	// ---- to a stand within reach of it (out of reach, docked off its beam, or no room to swing where it lies)
	if (PlanAge < 1.5f)
	{
		return;
	}
	if (++PursueTries > 5)
	{
		EndPursuit(TEXT("it has not come to bear after five stands"), true);
		return;
	}
	FVector2D Stand;
	bool bClose = false;
	if (!FindStand(M, Stand, &bClose))
	{
		if (Dist <= GunRange)
		{
			// (it is in reach, only its swing is stopped: it holds where it lies and fires on it as it comes to bear;
			// looked at again in a while, not counted as a stand: the mark gone out of reach ends the order)
			PlanAge = 0.f;
			--PursueTries;
			if (!bHolding)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s holds where it lies, %s %.0f m off: no better water, its guns fire as it bears"), *GetName(), *M->GetName(), Dist / 100.f);
			}
			bHolding = true;
			return;
		}
		EndPursuit(TEXT("no open water within its guns' reach of it"), true);
		return;
	}
	bHolding = false;
	PlanAge = 0.f;
	PlanMarkAt = M->GetActorLocation();
	bApproached = true;
	bHoldOffShore = bClose;            // (by the shore: it stops there, never docks: AVLTroopShip::StartLeg)
	const bool bSailing = SailTo(FVector(Stand.X, Stand.Y, SeaZ));
	bHoldOffShore = false;
	bPlankIn = bClose && bSailing;      // (and lying there keeps its gangplank in: never LANDED by the foe's shore, to be stormed)
	if (!bSailing)
	{
		EndPursuit(TEXT("no course to a stand in reach of it"), true);
		return;
	}
	ApproachGoal = LegTarget;
	UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s sails to %.0f %.0f to bring its guns to bear on %s (%.0f m off; stand %d%s)"), *GetName(), Stand.X, Stand.Y, *M->GetName(), Dist / 100.f, PursueTries,
		bClose ? TEXT(", by the shore") : TEXT(""));
}

FVector AVLGalleon::Lead(const AActor* Mark, const FVector& From, const FVector& Aim) const
{
	FVector V = FVector::ZeroVector;
	if (const AVLKing* U = Cast<AVLKing>(Mark))
	{
		V = U->GetVelocity();
	}
	else if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(Mark))
	{
		V = Ship->GetActorForwardVector() * (Ship->bAstern ? -Ship->Speed : Ship->Speed);
	}
	V.Z = 0.;
	if (V.SizeSquared() < 400.f)
	{
		return Aim;
	}
	// (where it will be when the ball comes down: once more for the longer or shorter flight to there)
	float Flight = float(FVector::Dist2D(From, Aim)) / BallSpeed;
	FVector To = Aim + V * Flight;
	Flight = float(FVector::Dist2D(From, To)) / BallSpeed;
	const FVector Off = (V * Flight).GetClampedToMaxSize2D(1500.f);
	return Aim + Off;
}

void AVLGalleon::Maneuver(float Dt)
{
	if (!bManeuver)
	{
		return;
	}
	AActor* M = AttackMark.Get();
	if (!M || !IsFoe(M))
	{
		if (bPursue)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s (team %d): its mark is destroyed or gone"), *GetName(), Team);
		}
		ClearMark();
		return;
	}
	if (bDocking)
	{
		return;
	}
	if (bPursue)
	{
		Pursue(Dt, M);
		return;
	}
	const FVector Me = GetActorLocation();
	const FVector P = AimFor(M, Me);
	const float Dist = HullDistance(P);
	if (Path.Num() > 0)
	{
		if (!bApproached || !LegTarget.Equals(ApproachGoal, 1.f))
		{
			bManeuver = false;          // another course since the order: the helm's, and the mark is fired on in passing
		}
		else if (Dist < GunRange * 0.8f)
		{
			StopSailing();              // near enough: it heaves to
		}
		return;
	}
	if (Dist > GunRange * 0.92f)
	{
		// out of reach: to a point of the water short of it, on this side of it
		if (bApproached)
		{
			bManeuver = false;          // (it has been as near as the water lets it)
			return;
		}
		bApproached = true;
		FVector Goal = P + (Me - P).GetSafeNormal2D() * GunRange * 0.55f;
		Goal.Z = SeaZ;
		if (SailTo(Goal))
		{
			ApproachGoal = LegTarget;
		}
		else
		{
			bManeuver = false;
		}
		return;
	}
	if (bLanded || Bears(P, 1) || Bears(P, -1))
	{
		return;                         // (docked it stays as it lies)
	}
	// in reach, off its beam: it swings the nearer broadside round to it, where it lies
	const float Yaw = GetActorRotation().Yaw;
	const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(float(P.Y - Me.Y), float(P.X - Me.X)));
	const float A = FMath::FindDeltaAngleDegrees(Yaw, Bearing - 90.f), B = FMath::FindDeltaAngleDegrees(Yaw, Bearing + 90.f);
	const float Turn = FMath::Abs(A) < FMath::Abs(B) ? A : B;
	const float NewYaw = Yaw + FMath::Clamp(Turn, -PivotRate * Dt, PivotRate * Dt);
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (Fleet && Fleet->HullAground(FVector2D(Me), NewYaw) > Fleet->HullAground(FVector2D(Me), Yaw))
	{
		bManeuver = false;              // the shore is in the way of its swing
		return;
	}
	SetActorRotation(FRotator(0.f, NewYaw, 0.f));
}

// ------------------------------------------------------------------------------------------------ its guns: firing

void AVLGalleon::EnsureFx()
{
	UWorld* World = GetWorld();
	if (bFxReady || !World)
	{
		return;
	}
	bFxReady = true;
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
	if (!Holder)
	{
		return;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	Smoke = MakeDust(Holder, TEXT("GunSmoke"), 160, 34.f, 2.8f, 1.7f, 260.f, 70.f, FLinearColor(0.86f, 0.85f, 0.82f), 0.35f);
	Flash = MakeDust(Holder, TEXT("GunFlash"), 40, 42.f, 1.5f, 0.14f, 520.f, 0.f, FLinearColor(1.f, 0.62f, 0.16f), 9.f);
	Dust = MakeDust(Holder, TEXT("BallDust"), 120, 24.f, 2.4f, 1.0f, 300.f, 190.f, FLinearColor(0.70f, 0.64f, 0.54f), 0.2f);
	BallMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Voxel/Meshes/SM_CatapultStone.SM_CatapultStone"), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

void AVLGalleon::StartRipple(int32 Side, AActor* Mark, const FVector& Aim, bool bReal)
{
	const int32 I = Side > 0 ? 0 : 1;
	FRipple& R = Ripple[I];
	R.Next = NumGuns - 1;           // from the bow aft
	R.Wait = 0.f;
	R.Mark = Mark;
	R.Aim = Aim;
	R.bReal = bReal;
	Reload[I] = ReloadSeconds + NumGuns * RippleGap;
	if (bReal)
	{
		++Volleys;
		NetVolley.Count = uint8(NetVolley.Count + 1);
		NetVolley.Side = int8(Side > 0 ? 1 : -1);
		NetVolley.Aim = Aim;
		ForceNetUpdate();
		if (GalleonLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s (team %d) fires its %s broadside at %s, %.0f m off"), *GetName(), Team, Side > 0 ? TEXT("starboard") : TEXT("port"),
				Mark ? *Mark->GetName() : *Aim.ToCompactString(), HullDistance(Aim) / 100.f);
		}
	}
}

void AVLGalleon::FireAt(int32 Side, const FVector& Point)
{
	StartRipple(Side, nullptr, Point, HasAuthority());
}

void AVLGalleon::OnRep_NetVolley()
{
	if (bVolleySeen)
	{
		StartRipple(NetVolley.Side, nullptr, NetVolley.Aim, false);         // (the joining game: shown, harmless)
	}
	bVolleySeen = true;
}

void AVLGalleon::FireGun(int32 Gun, int32 Side, const FVector& Aim, bool bReal, bool bUnitMark)
{
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!World)
	{
		return;
	}
	EnsureFx();
	const FVector From = Muzzle(Gun, Side);
	const FVector Out = GetActorTransform().TransformVectorNoScale(FVector(0.f, Side > 0 ? 1.f : -1.f, 0.f));
	const float Scatter = bUnitMark ? 130.f : 150.f;
	const float Ang = FMath::FRandRange(0.f, 2.f * PI), Rad = Scatter * FMath::Sqrt(FMath::FRand());
	FBall B;
	B.From = From;
	B.To = Aim + FVector(FMath::Cos(Ang) * Rad, FMath::Sin(Ang) * Rad, 0.f);
	const float Dist = float(FVector::Dist2D(B.From, B.To));
	B.Flight = FMath::Max(Dist / BallSpeed, 0.25f);
	B.Apex = 40.f + Dist * 0.05f;
	B.bReal = bReal;
	if (Holder && BallMesh && !IsHidden())
	{
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Holder);
		Mesh->SetStaticMesh(BallMesh);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->bAffectDistanceFieldLighting = false;
		Mesh->bAffectDynamicIndirectLighting = false;
		Mesh->SetupAttachment(Holder->GetRootComponent());
		Mesh->SetWorldLocation(From);
		Mesh->SetWorldScale3D(FVector(0.5f));
		Mesh->RegisterComponent();
		B.Mesh = Mesh;
	}
	Balls.Add(B);
	// the flash and the smoke at the muzzle, and the boom (a joining game's sounds come from the host)
	if (!IsHidden())
	{
		if (Flash) { Flash->Emit(From + Out * 30.f, Out, 4, 1.f); }
		if (Smoke) { Smoke->Emit(From + Out * 50.f, Out, 7, 1.2f); }
		FxUntil = World->GetTimeSeconds() + 3.f;
	}
	if (Battle && !Battle->IsNetClient())
	{
		Battle->PlayAt(TEXT("S_CannonFire"), From, 0.9f, 12000.f, 0.07f);
	}
}

void AVLGalleon::Land(const FBall& Ball)
{
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!World || !Battle)
	{
		return;
	}
	const FVector At = Ball.To;
	int32 Units = 0, Buildings = 0;
	float Done = 0.f;
	FString ShipHit;
	AActor* Struck = nullptr;
	if (Ball.bReal && !Battle->IsNetClient())
	{
		// ---- a foe's ship whose hull it meets
		if (const UVLFleet* Fleet = UVLFleet::Get(this))
		{
			for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
			{
				AVLTroopShip* Ship = S.Get();
				if (Ship && Ship != this && Ship->GetTeam() != Team && Ship->IsAfloat() && Ship->HullDistance(At) < 170.f && At.Z < Ship->GetActorLocation().Z + 650.f)
				{
					const float D = Ship->TakeHit(BallShip, Team);
					Done += D;
					Struck = Ship;
					ShipHit =FString::Printf(TEXT("%s takes %.0f (%.0f of %.0f left)"), *Ship->GetName(), D, Ship->GetHealth(), Ship->GetMaxHealth());
					break;
				}
			}
		}
		if (ShipHit.IsEmpty())
		{
			// ---- every foe's building it lands in or right by (in full: the battle scales an ownerless blow as a
			// tower's arrow, so that is taken out again, as the catapult's stone does)
			TArray<AActor*> InBlast;
			for (const FVLBuildingState& S : Battle->GetBuildings())
			{
				AActor* A = S.Actor.Get();
				if (A && S.IsAlive() && S.Team >= 0 && S.Team != Team && Battle->DistanceTo(A, At) <= BallBuildingReach)
				{
					InBlast.Add(A);
				}
			}
			for (AActor* A : InBlast)
			{
				Done += Battle->DamageAt(A, BallBuilding / FMath::Max(VLRules::Troop(EVLUnitKind::Archer).BuildingScale, 0.01f), this, Team, At);
				++Buildings;
			}
			if (InBlast.Num() > 0)
			{
				Struck = InBlast[0];
			}
			// ---- the foe's troops in its blast (a copy: some die of it)
			FVLUnits Near;
			Battle->UnitsNear(At, BallSplash + 60.f, Near);
			for (AVLKing* U : Near)
			{
				if (!IsValid(U) || !U->IsAlive() || U->Team < 0 || U->Team == Team || U->bAmbient || AVLTroopShip::Of(U))
				{
					continue;
				}
				const FVector Feet = U->GetFeet();
				const float D = float(FVector::Dist2D(Feet, At));
				if (D > BallSplash || FMath::Abs(Feet.Z - At.Z) > 350.f)
				{
					continue;
				}
				const float Share = D <= BallCore ? 1.f : FMath::Lerp(1.f, BallEdgeShare, (D - BallCore) / FMath::Max(BallSplash - BallCore, 1.f));
				Done += Battle->Damage(U, BallUnit * Share, this, Team);
				++Units;
			}
		}
		++BallsLanded;
		DamageDone += Done;
		if (GalleonLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("galleon: a ball of %s lands at %s: %s%s%d building(s), %d unit(s), %.0f damage"), *GetName(), *At.ToCompactString(),
				Done > 0.f ? TEXT("HIT, ") : TEXT("miss, "), ShipHit.IsEmpty() ? TEXT("") : *(ShipHit + TEXT(", ")), Buildings, Units, Done);
		}
	}
	// seen and heard: dust where it strikes, a white splash in the open water; sparks over the dust where it struck a
	// foe. (OnBallImpact bound: the impact's effects are the hook's, the vfx agent's Niagara)
	const bool bWater = Ball.bReal ? (ShipHit.IsEmpty() && Buildings == 0 && At.Z < SeaZ + 60.f && !Battle->BuildingAt(At, Team, BallBuildingReach)) : At.Z < SeaZ + 30.f;
	const EVLCannonHit What = !ShipHit.IsEmpty() ? EVLCannonHit::Ship : Buildings > 0 ? EVLCannonHit::Building : Units > 0 ? EVLCannonHit::Troops
		: (bWater ? EVLCannonHit::Water : EVLCannonHit::Ground);
	if (OnBallImpact.IsBound())
	{
		OnBallImpact.Broadcast(At, What, Struck, Team);
	}
	else if (!UVLFog::HidesActor(this))
	{
		if (UVLFootDust* Puffs = bWater ? Smoke.Get() : Dust.Get())
		{
			for (int32 i = 0; i < 12; ++i)
			{
				const float A = FMath::FRandRange(0.f, 2.f * PI);
				const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
				Puffs->Emit(At + Out * FMath::FRandRange(10.f, 60.f), Out, 1, FMath::FRandRange(0.8f, 1.4f));
			}
		}
		if (Flash && What != EVLCannonHit::Water && What != EVLCannonHit::Ground)
		{
			Flash->Emit(At + FVector(0.f, 0.f, 40.f), FVector::UpVector, 5, 1.1f);
		}
		FxUntil = World->GetTimeSeconds() + 3.f;
		if (bWater)
		{
			UVLWaterFX::Splash(this, FVector(At.X, At.Y, SeaZ), 1);        // (2026-12-03: a column of water and a ring of foam, VLWaterFX.*)
		}
	}
	if (!Battle->IsNetClient())
	{
		Battle->PlayAt(bWater ? TEXT("S_ArrowHitGround") : TEXT("S_BuildingHit"), At, bWater ? 0.5f : 0.8f, 9000.f, 0.05f);
	}
}

void AVLGalleon::TickGuns()
{
	UWorld* World = GetWorld();
	if (!World || World->IsPaused())
	{
		return;
	}
	// (2026-12-03) the timer's own step, not the frame's: a looping timer is called once for each step that has come due
	// (several in one frame below 60 fps or after a hitch), so the frame's time on every call ran the balls, the ripples
	// and the reloads two or more times too fast (a whole broadside came down in the frame it was fired)
	constexpr float Dt = 1.f / 60.f;
	// ---- the balls in the air (both games)
	for (int32 i = Balls.Num() - 1; i >= 0; --i)
	{
		FBall& B = Balls[i];
		B.Time += Dt;
		const float T = FMath::Clamp(B.Time / FMath::Max(B.Flight, 0.05f), 0.f, 1.f);
		if (UStaticMeshComponent* Mesh = B.Mesh.Get())
		{
			Mesh->SetWorldLocation(FMath::Lerp(B.From, B.To, T) + FVector(0.f, 0.f, B.Apex * 4.f * T * (1.f - T)));
		}
		if (T >= 1.f)
		{
			const FBall Done = B;
			Balls.RemoveAtSwap(i);
			if (UStaticMeshComponent* Mesh = Done.Mesh.Get())
			{
				Mesh->DestroyComponent();
			}
			Land(Done);
		}
	}
	if (World->GetTimeSeconds() < FxUntil)
	{
		if (Smoke) { Smoke->Advance(Dt); }
		if (Flash) { Flash->Advance(Dt); }
		if (Dust) { Dust->Advance(Dt); }
	}
	// ---- the broadsides under way (both games: the joining game's are shown only), and the reloading
	const bool bAfloat = IsAfloat();
	for (int32 I = 0; I < 2; ++I)
	{
		const int32 Side = I == 0 ? 1 : -1;
		Reload[I] = FMath::Max(Reload[I] - Dt, 0.f);
		FRipple& R = Ripple[I];
		if (R.Next < 0)
		{
			continue;
		}
		if (!bAfloat)
		{
			R.Next = -1;
			continue;
		}
		R.Wait -= Dt;
		while (R.Next >= 0 && R.Wait <= 0.f)
		{
			const AActor* M = R.Mark.Get();
			if (R.bReal && M && IsFoe(M))
			{
				const FVector From = Muzzle(R.Next, Side);
				R.Aim = Lead(M, From, AimFor(M, From));          // each gun aims afresh, ahead of a mark that moves
			}
			FireGun(R.Next, Side, R.Aim, R.bReal, Cast<AVLKing>(M) != nullptr);
			--R.Next;
			R.Wait += RippleGap;
		}
	}
	if (HasAuthority() && bAfloat)
	{
		TickHost(Dt);
	}
}

void AVLGalleon::TickHost(float Dt)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || Battle->IsNetClient() || !Battle->IsPlaying())
	{
		return;
	}
	Maneuver(Dt);
	for (int32 I = 0; I < 2; ++I)
	{
		const int32 Side = I == 0 ? 1 : -1;
		Look[I] -= Dt;
		if (Reload[I] > 0.f || Ripple[I].Next >= 0 || Look[I] > 0.f)
		{
			continue;
		}
		Look[I] = 0.4f;
		if (AActor* Mark = FindMark(Side))
		{
			StartRipple(Side, Mark, AimFor(Mark, GetActorLocation()), true);
		}
	}
}

FString AVLGalleon::DescribeGuns() const
{
	auto One = [this](int32 I) { return Reload[I] > 0.05f ? FString::Printf(TEXT("%d s"), FMath::CeilToInt(Reload[I])) : FString(TEXT("ready")); };
	const FString Mark = DescribeMark();
	return FString::Printf(TEXT("Guns: port %s, starboard %s (reach %d m).%s%s"), *One(1), *One(0), FMath::RoundToInt(GunRange / 100.f), Mark.IsEmpty() ? TEXT("") : TEXT("  "), *Mark);
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdGalleon(TEXT("vl.Galleon"),
		TEXT("vl.Galleon: every galleon and its guns. vl.Galleon spawn [team] [X Y [Yaw]]: one for that side (default the player's), free, at X Y of the sea or (without) at a free berth by its side's first ship. "
			"vl.Galleon buy [team]: the same at a berth, paid for. vl.Galleon attack X Y: the first galleon of the player's takes the foe's thing there as its mark (the player's order: it goes for it). vl.Galleon shore [all]: the foe's (all: every side's) buildings and the water it would shell each from. vl.Galleon foe <actor name>: that building is the foe's (tests). vl.Galleon fire X Y: it fires the broadside nearer that point at it, now. vl.Galleon.Log 1: its shots in the log"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLFleet* Fleet = UVLFleet::Get(World);
			UVLBattle* Battle = UVLBattle::Get(World);
			if (!Fleet || !Battle)
			{
				return;
			}
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : TEXT("state");
			auto First = [Fleet](int32 Team) -> AVLGalleon*
			{
				for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
				{
					if (AVLGalleon* G = Cast<AVLGalleon>(S.Get()); G && G->GetTeam() == Team && G->IsAfloat())
					{
						return G;
					}
				}
				return nullptr;
			};
			if (Verb == TEXT("spawn") || Verb == TEXT("buy"))
			{
				const int32 Team = Args.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Args[1]), 0, 1) : UVLBattle::Mine();
				FVector Near = FVector::ZeroVector;
				bool bHave = false;
				for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
				{
					if (S.IsValid() && (!bHave || S->GetTeam() == Team))
					{
						Near = S->GetActorLocation();
						bHave = true;
						if (S->GetTeam() == Team) { break; }
					}
				}
				AVLTroopShip* Ship = nullptr;
				if (Verb == TEXT("spawn") && Args.Num() > 3)
				{
					Ship = Fleet->SpawnShip(FVector(FCString::Atof(*Args[2]), FCString::Atof(*Args[3]), Near.Z), Args.Num() > 4 ? FCString::Atof(*Args[4]) : 0.f, Team, 1);
				}
				else
				{
					Ship = Verb == TEXT("buy") ? AVLGalleon::Buy(World, Team, Near, false, 9000.f) : AVLGalleon::SpawnAtBerth(World, Team, Near, 9000.f);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon %s: %s (a galleon costs %d gold + %d food)"), *Verb, Ship ? *FString::Printf(TEXT("%s of team %d at %s"), *Ship->GetName(), Team, *Ship->GetActorLocation().ToCompactString()) : TEXT("none"),
					AVLGalleon::Cost().Gold, AVLGalleon::Cost().Food);
			}
			else if (Verb == TEXT("shore"))
			{
				// (2026-12-03) the foe's buildings and where the player's first galleon would shell each from (FindStand)
				AVLGalleon* G = First(UVLBattle::Mine());
				if (!G)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon shore: the player has no galleon"));
					return;
				}
				const bool bAll = Args.Contains(TEXT("all"));       // (every side's: one to give the foe for a test, vl.Galleon foe)
				for (const FVLBuildingState& B : Battle->GetBuildings())
				{
					AActor* A = B.Actor.Get();
					if (!A || !B.IsAlive() || !(bAll ? B.Team >= 0 : G->CanMark(A)))
					{
						continue;
					}
					FVector2D Stand, Wet;
					const bool bOk = G->FindStand(A, Stand);
					const FVector At = A->GetActorLocation();
					const bool bWet = Fleet->NearestOpen(FVector2D(G->GetActorLocation()), FVector2D(At), 30000.f, Wet);
					UE_LOG(LogSovereignRealms, Log, TEXT("galleon shore: %s (%s) team %d at %.0f %.0f %.0f health %.0f/%.0f: %s (open water %s m off its walls)"), *A->GetName(), *AVLGalleon::MarkName(World, A), B.Team, At.X, At.Y, At.Z,
						B.Health, B.MaxHealth, bOk ? *FString::Printf(TEXT("stand %.0f %.0f, %.0f m from it"), Stand.X, Stand.Y, Battle->DistanceTo(A, FVector(Stand.X, Stand.Y, At.Z)) / 100.f) : TEXT("no water in reach"),
						bWet ? *FString::Printf(TEXT("%.0f"), Battle->DistanceTo(A, FVector(Wet.X, Wet.Y, At.Z)) / 100.f) : TEXT("-"));
				}
			}
			else if (Verb == TEXT("foes"))
			{
				// (tests) the foe's units within 80 m of the player's first galleon
				const AVLGalleon* G = First(UVLBattle::Mine());
				FVLUnits Near;
				if (G)
				{
					Battle->UnitsNear(G->GetActorLocation(), 8000.f, Near);
				}
				for (const AVLKing* U : Near)
				{
					if (G && G->CanMark(U))
					{
						const FVector F = U->GetFeet();
						UE_LOG(LogSovereignRealms, Log, TEXT("galleon foe: %s at %.0f %.0f %.0f"), *U->GetDisplayName().Replace(TEXT(" "), TEXT("_")), F.X, F.Y, F.Z);
					}
				}
			}
			else if (Verb == TEXT("foe") && Args.Num() > 1)
			{
				// (tests) the building of that actor name is the player's foe's (as vl.SetTeam, by the actor's name)
				const int32 Foe = 1 - UVLBattle::Mine();
				for (const FVLBuildingState& B : Battle->GetBuildings())
				{
					if (AActor* A = B.Actor.Get(); A && A->GetName() == Args[1])
					{
						A->Tags.RemoveAll([](const FName& T) { return T.ToString().StartsWith(TEXT("Team:")); });
						A->Tags.Add(*FString::Printf(TEXT("Team:%d"), Foe));
						Battle->RegisterBuilding(A);
						UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon foe: %s is now team %d's"), *A->GetName(), Foe);
						return;
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon foe: no building %s"), *Args[1]);
			}
			else if (Verb == TEXT("attack") || Verb == TEXT("fire"))
			{
				AVLGalleon* G = First(UVLBattle::Mine());
				if (!G || Args.Num() < 3)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon %s: %s"), *Verb, G ? TEXT("X Y are wanted") : TEXT("the player has no galleon"));
					return;
				}
				const FVector P(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), G->GetActorLocation().Z);
				if (Verb == TEXT("fire"))
				{
					const int32 Side = G->GetActorTransform().InverseTransformPosition(P).Y >= 0. ? 1 : -1;
					G->FireAt(Side, P);
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon fire: %s fires its %s broadside at %s"), *G->GetName(), Side > 0 ? TEXT("starboard") : TEXT("port"), *P.ToCompactString());
				}
				else
				{
					// (the foe's thing nearest that point, as the joining player's click is found)
					const TArray<AVLKing*> None;
					G->NetAskMore(EVLNetShipAsk::Attack, None, P, true);     // (the player's order: a pursuit)
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon attack: %s's mark: %s"), *G->GetName(), *GetNameSafe(G->GetMark()));
				}
			}
			else
			{
				int32 N = 0;
				for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
				{
					if (const AVLGalleon* G = Cast<AVLGalleon>(S.Get()))
					{
						++N;
						UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s team %d at %s yaw %.0f, hull %.0f / %.0f, %d / %d aboard, %s; mark %s; %d broadside(s), %d ball(s) landed, %.0f damage done"), *G->GetName(), G->GetTeam(),
							*G->GetActorLocation().ToCompactString(), G->GetActorRotation().Yaw, G->GetHealth(), G->GetMaxHealth(), G->NumAboard(), G->GetCapacity(), *G->DescribeGuns(), *GetNameSafe(G->GetMark()),
							G->GetVolleys(), G->GetBallsLanded(), G->GetDamageDone());
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Galleon: %d galleon(s); a galleon costs %d gold + %d food, carries %d and has %.0f hull"), N, AVLGalleon::Cost().Gold, AVLGalleon::Cost().Food,
					int32(UE_ARRAY_COUNT(GDeck::Main) + UE_ARRAY_COUNT(GDeck::Fore)), AVLGalleon::GalleonHealth);
			}
		}));
}
