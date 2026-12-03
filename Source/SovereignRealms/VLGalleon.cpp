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
	if (AActor* M = AttackMark.Get(); M && IsFoe(M) && Bears(AimFor(M, Me), Side))
	{
		return M;
	}
	// (what the player's own fog of war hides is not fired at: the guns would give it away)
	const bool bFog = Team == UVLBattle::Mine();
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

bool AVLGalleon::OrderAttack(AActor* Mark)
{
	if (!Mark || !IsFoe(Mark))
	{
		return false;
	}
	if (NetSend(EVLNetShipAsk::Attack, TArray<AVLKing*>(), Mark->GetActorLocation(), false))
	{
		return true;        // (the joining game: the host finds the foe's thing there, NetAskMore)
	}
	AttackMark = Mark;
	bManeuver = true;
	bApproached = false;
	UE_LOG(LogSovereignRealms, Log, TEXT("galleon: %s (team %d) takes %s as its mark"), *GetName(), Team, *Mark->GetName());
	return true;
}

void AVLGalleon::ClearMark()
{
	AttackMark = nullptr;
	bManeuver = false;
}

void AVLGalleon::NetAskMore(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag)
{
	if (Ask == EVLNetShipAsk::Attack)
	{
		OrderAttack(FindMarkAt(Point));
	}
}

bool AVLGalleon::OrderAttackFromView(AVLKing* Commander, AActor* Hit)
{
	AVLGalleon* Ship = Cast<AVLGalleon>(AVLTroopShip::Selected(Commander));
	if (!Ship || !Hit || !Ship->IsFoe(Hit) || !Ship->OrderAttack(Hit))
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

void AVLGalleon::Maneuver(float Dt)
{
	if (!bManeuver)
	{
		return;
	}
	AActor* M = AttackMark.Get();
	if (!M || !IsFoe(M))
	{
		ClearMark();
		return;
	}
	if (bDocking)
	{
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
					ShipHit = FString::Printf(TEXT("%s takes %.0f (%.0f of %.0f left)"), *Ship->GetName(), D, Ship->GetHealth(), Ship->GetMaxHealth());
					break;
				}
			}
		}
		if (ShipHit.IsEmpty())
		{
			// ---- every foe's building it lands in or right by (in full: the battle scales an ownerless blow as a
			// tower's arrow, so that is taken out again, as the catapult's stone does)
			TArray<AActor*> Struck;
			for (const FVLBuildingState& S : Battle->GetBuildings())
			{
				AActor* A = S.Actor.Get();
				if (A && S.IsAlive() && S.Team >= 0 && S.Team != Team && Battle->DistanceTo(A, At) <= BallBuildingReach)
				{
					Struck.Add(A);
				}
			}
			for (AActor* A : Struck)
			{
				Done += Battle->DamageAt(A, BallBuilding / FMath::Max(VLRules::Troop(EVLUnitKind::Archer).BuildingScale, 0.01f), this, Team, At);
				++Buildings;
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
			UE_LOG(LogSovereignRealms, Log, TEXT("galleon: a ball of %s lands at %s: %s%d building(s), %d unit(s), %.0f damage"), *GetName(), *At.ToCompactString(),
				ShipHit.IsEmpty() ? TEXT("") : *(ShipHit + TEXT(", ")), Buildings, Units, Done);
		}
	}
	// seen and heard: dust where it strikes, a white splash in the open water
	const bool bWater = Ball.bReal ? (ShipHit.IsEmpty() && Buildings == 0 && At.Z < SeaZ + 60.f && !Battle->BuildingAt(At, Team, BallBuildingReach)) : At.Z < SeaZ + 30.f;
	UVLFootDust* Puffs = bWater ? Smoke.Get() : Dust.Get();
	if (Puffs && !UVLFog::HidesActor(this))
	{
		for (int32 i = 0; i < 12; ++i)
		{
			const float A = FMath::FRandRange(0.f, 2.f * PI);
			const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
			Puffs->Emit(At + Out * FMath::FRandRange(10.f, 60.f), Out, 1, FMath::FRandRange(0.8f, 1.4f));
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
	const float Dt = FMath::Min(World->GetDeltaSeconds(), 0.1f);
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
				R.Aim = AimFor(M, Muzzle(R.Next, Side));         // each gun aims afresh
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
	return FString::Printf(TEXT("Guns: port %s, starboard %s (reach %d m)."), *One(1), *One(0), FMath::RoundToInt(GunRange / 100.f));
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdGalleon(TEXT("vl.Galleon"),
		TEXT("vl.Galleon: every galleon and its guns. vl.Galleon spawn [team] [X Y [Yaw]]: one for that side (default the player's), free, at X Y of the sea or (without) at a free berth by its side's first ship. "
			"vl.Galleon buy [team]: the same at a berth, paid for. vl.Galleon attack X Y: the first galleon of the player's takes the foe's thing there as its mark. vl.Galleon fire X Y: it fires the broadside nearer that point at it, now. vl.Galleon.Log 1: its shots in the log"),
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
					G->NetAskMore(EVLNetShipAsk::Attack, None, P, false);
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
