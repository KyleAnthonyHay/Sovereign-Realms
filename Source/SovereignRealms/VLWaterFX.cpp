// What the water does round ships and troops: wakes, spray, splashes, wading, and a ship's breaking up and sinking
// (VLWaterFX.h). Looks only; the Niagara systems are /Game/FX/water's (Tools/ue/build_water_fx.py).
#include "VLWaterFX.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLFog.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLMaps.h"
#include "VLNinja.h"
#include "VLTroopShip.h"
#include "VLWaterLook.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarWaterFX(TEXT("vl.Water.FX"), 1, TEXT("1: wakes, spray, splashes, wading and the ships' breaking up (UVLWaterFX). 0: none"));
	TAutoConsoleVariable<int32> CVarWakes(TEXT("vl.Water.FX.Wakes"), 12, TEXT("Ships with a wake at once, at most (the nearest the camera)"));
	TAutoConsoleVariable<int32> CVarSimWakes(TEXT("vl.Water.FX.SimWakes"), 0, TEXT("0: a ship that a FluidNinja water simulation holds (second-generation water, near the camera) has its bow wave and wake from the simulation, and its particle wake stands down (what it laid lives out its seconds). 1: both at once"));
	TAutoConsoleVariable<int32> CVarWades(TEXT("vl.Water.FX.Wades"), 24, TEXT("Wading units with a splash at once, at most"));
	TAutoConsoleVariable<float> CVarPerSecond(TEXT("vl.Water.FX.PerSecond"), 10.f, TEXT("Splashes a second, at most (a burst of 8 is let through)"));
	TAutoConsoleVariable<float> CVarDist(TEXT("vl.Water.FX.Dist"), 320.f, TEXT("m from the camera within which the water's effects are shown (wading: 0.45 of it)"));

	constexpr float WakeFrom = 150.f;           // cm/s: slower than this a ship has no wake
	constexpr float FullWay = 1080.f;           // cm/s: the troop ship's cruise (the wake's full strength)
	constexpr float WetStrip = 58.f;            // cm over the water a unit's feet may be and still splash (the beach's wet sand is 25 to 50)
	constexpr float EdgeReach = 115.f;          // ... with open water this near it
	constexpr float FloatSeconds = 5.5f;        // a piece is held up by the water this long, then it goes under
	constexpr float DebrisSeconds = 13.f;       // ... and is gone by then wherever it lies
	constexpr float SinkFoamSeconds = 8.f;      // bubbles and foam over a hull going down (it is under after 6)

	const TCHAR* WreckName(uint8 Kind)
	{
		switch (Kind)
		{
		case 1: return TEXT("SM_Galleon");
		case 2: return TEXT("SM_Transport");
		case 3: return TEXT("SM_ScoutBoat");
		default: return TEXT("SM_TroopShip");
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdWaterFX(TEXT("vl.WaterFX"), TEXT("vl.WaterFX [splash X Y [0|1|2] | spray | sink [team]]: what the water's effects are doing; a splash there (cm); every ship with a wake throws its bow spray now; the nearest ship of that side (default 1, the enemy) is sunk by a blow"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLWaterFX* FX = UVLWaterFX::Get(World);
			if (!FX)
			{
				return;
			}
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (Verb == TEXT("splash") && Args.Num() >= 3)
			{
				const UVLGrid* Grid = UVLGrid::Get(World);
				FVector At(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), 0.f);
				At.Z = Grid ? Grid->WaterLevelAt(At) : 0.f;
				UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: splash at %s: %s"), *At.ToCompactString(), UVLWaterFX::Splash(World, At, Args.Num() > 3 ? FCString::Atoi(*Args[3]) : 1) ? TEXT("shown") : TEXT("not shown"));
			}
			else if (Verb == TEXT("wade"))
			{
				// (why a unit does or does not splash: its feet, the water under it and beside it)
				const UVLBattle* Battle = UVLBattle::Get(World);
				const UVLGrid* Grid = UVLGrid::Get(World);
				int32 Shown = 0;
				for (const AVLKing* Unit : Battle && Grid ? Battle->AllUnits() : TArray<AVLKing*>())
				{
					if (!Unit || !Unit->IsAlive())
					{
						continue;
					}
					const FVector Feet = Unit->GetFeet();
					float Beside = -BIG_NUMBER;
					for (const FVector2D& Off : { FVector2D(140.f, 0.f), FVector2D(-140.f, 0.f), FVector2D(0.f, 140.f), FVector2D(0.f, -140.f) })
					{
						Beside = FMath::Max(Beside, Grid->WaterLevelAt(Feet + FVector(Off.X, Off.Y, 0.f)));
					}
					if (Beside > Feet.Z - 400.f && Shown++ < 16)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: wade? %s feet %s, water under %.0f, beside %.0f, speed %.0f"), *Unit->GetName(), *Feet.ToCompactString(),
							FMath::Max(Grid->WaterLevelAt(Feet), -99999.f), Beside, Unit->GetVelocity().Size2D());
					}
				}
			}
			else if (Verb == TEXT("ships"))
			{
				FX->LogShips();
			}
			else if (Verb == TEXT("spray"))
			{
				FX->SprayNow();
			}
			else if (Verb == TEXT("sink"))
			{
				const int32 Team = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1;
				if (AVLTroopShip* Ship = FX->NearestShip(Team))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: sinking %s (team %d) at %s"), *Ship->GetName(), Team, *Ship->GetActorLocation().ToCompactString());
					Ship->TakeHit(1.e9f, Team == 0 ? 1 : 0);
				}
				else
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: no ship of team %d afloat"), Team);
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: %s"), *FX->Describe());
		}));
}

UVLWaterFX* UVLWaterFX::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLWaterFX>() : nullptr;
}

bool UVLWaterFX::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

FString UVLWaterFX::Describe() const
{
	return FString::Printf(TEXT("%s; wakes %d now (most %d, cap %d) of %d ship(s); wading %d now (most %d, cap %d, %d pooled); splashes %d shown, %d over the cap, %d too far; bow sprays %d; ships sunk %d, pieces %d (%d afloat now)"),
		bLoaded ? TEXT("on") : (bTried ? TEXT("NO SYSTEMS in /Game/FX/water") : TEXT("not started")), WakesNow, WakeMost, CVarWakes.GetValueOnGameThread(), Ships.Num(),
		Wades.Num(), WadeMost, CVarWades.GetValueOnGameThread(), WadePool.Num(), Splashes, SplashesCapped, SplashesFar, Sprays, Sunk, PiecesMade, Debris.Num());
}

bool UVLWaterFX::Load()
{
	if (bTried)
	{
		return bLoaded;
	}
	bTried = true;
	auto Sys = [](const TCHAR* Name)
	{
		return LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/FX/water/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	};
	WakeSys = Sys(TEXT("NS_Wake"));
	WakeSlowSys = Sys(TEXT("NS_WakeSlow"));
	SpraySys = Sys(TEXT("NS_BowSpray"));
	WadeSys = Sys(TEXT("NS_Wade"));
	SinkSys = Sys(TEXT("NS_Sink"));
	SplashSys.Reset();
	SplashSys.Add(Sys(TEXT("NS_SplashSmall")));
	SplashSys.Add(Sys(TEXT("NS_Splash")));
	SplashSys.Add(Sys(TEXT("NS_SplashBig")));
	bLoaded = WakeSys && WakeSlowSys && SpraySys && WadeSys && SinkSys && SplashSys[0] && SplashSys[1] && SplashSys[2];
	SplashTokens = 8.f;
	UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: %s"), bLoaded ? TEXT("the water's Niagara systems are loaded") : TEXT("a Niagara system of /Game/FX/water is missing: no water effects"));
	return bLoaded;
}

bool UVLWaterFX::Eye(FVector& Out) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager)
	{
		return false;
	}
	Out = PC->PlayerCameraManager->GetCameraLocation();
	return true;
}

AActor* UVLWaterFX::GetHolder()
{
	if (!Holder)
	{
		if (UWorld* World = GetWorld())
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			if (Holder)
			{
				USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
				Holder->SetRootComponent(Root);
				Root->RegisterComponent();
			}
		}
	}
	return Holder;
}

UNiagaraComponent* UVLWaterFX::MakeComponent(UNiagaraSystem* System, USceneComponent* AttachTo)
{
	AActor* Owner = AttachTo ? AttachTo->GetOwner() : GetHolder();
	if (!Owner || !System)
	{
		return nullptr;
	}
	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(Owner, NAME_None, RF_Transient);
	Comp->SetAsset(System);
	Comp->bAutoActivate = false;
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetupAttachment(AttachTo ? AttachTo : Owner->GetRootComponent());
	Comp->RegisterComponent();
	return Comp;
}

bool UVLWaterFX::Splash(const UObject* WorldContext, const FVector& At, int32 Size)
{
	UVLWaterFX* FX = Get(WorldContext);
	return FX && FX->SplashAt(At, Size);
}

bool UVLWaterFX::SplashAt(const FVector& At, int32 Size)
{
	FVector EyeAt;
	if (CVarWaterFX.GetValueOnGameThread() == 0 || !Load() || !Eye(EyeAt))
	{
		return false;
	}
	if (FVector::DistSquared(EyeAt, At) > FMath::Square(CVarDist.GetValueOnGameThread() * 100.f))
	{
		++SplashesFar;
		return false;
	}
	if (SplashTokens < 1.f)
	{
		++SplashesCapped;
		return false;
	}
	SplashTokens -= 1.f;
	++Splashes;
	// (from Niagara's own pool: a finished splash's component is used again)
	return UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), SplashSys[FMath::Clamp(Size, 0, 2)], At + FVector(0.f, 0.f, 3.f), FRotator::ZeroRotator, FVector::OneVector, true, true,
		ENCPoolMethod::AutoRelease, true) != nullptr;
}

void UVLWaterFX::LogShips() const
{
	for (const FShipFx& S : Ships)
	{
		const AVLTroopShip* Ship = S.Ship.Get();
		const UNiagaraComponent* Wake = S.Wake.Get();
		UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: ship %s way %.0f cm/s, %.0f m off, seen %d, wake %s%s, half length %.0f, half beam %.0f, sunk %.1f s"), Ship ? *Ship->GetName() : TEXT("(gone)"), S.Speed, S.Dist / 100.f,
			S.bSeen ? 1 : 0, S.bWake ? TEXT("wanted") : TEXT("no"), Wake ? *FString::Printf(TEXT(", its system %s, state %d, at %s"), Wake->IsActive() ? TEXT("active") : TEXT("off"),
				int32(Wake->GetExecutionState()), *Wake->GetComponentLocation().ToCompactString()) : TEXT(", no component"), S.HalfLength, S.HalfBeam, S.SinkT);
	}
}

AVLTroopShip* UVLWaterFX::NearestShip(int32 Team) const
{
	const UVLFleet* Fleet = UVLFleet::Get(this);
	FVector EyeAt = FVector::ZeroVector;
	Eye(EyeAt);
	AVLTroopShip* Best = nullptr;
	double BestD = TNumericLimits<double>::Max();
	for (const TWeakObjectPtr<AVLTroopShip>& W : Fleet ? Fleet->GetShips() : TArray<TWeakObjectPtr<AVLTroopShip>>())
	{
		AVLTroopShip* Ship = W.Get();
		if (Ship && Ship->GetTeam() == Team && Ship->IsAfloat() && FVector::DistSquared(EyeAt, Ship->GetActorLocation()) < BestD)
		{
			BestD = FVector::DistSquared(EyeAt, Ship->GetActorLocation());
			Best = Ship;
		}
	}
	return Best;
}

void UVLWaterFX::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	FVector EyeAt;
	// (the systems are loaded once the level has run a moment, not at its first frame)
	if (!World || World->IsPaused() || DeltaTime <= 0.f || !World->HasBegunPlay() || World->GetTimeSeconds() < 1.5f || !Eye(EyeAt) || !Load())
	{
		return;
	}
	SplashTokens = FMath::Min(SplashTokens + CVarPerSecond.GetValueOnGameThread() * DeltaTime, 8.f);
	const bool bOn = CVarWaterFX.GetValueOnGameThread() != 0;
	TickShips(DeltaTime, bOn ? EyeAt : FVector(0.f, 0.f, 1.e12f));       // (off: everything is too far away, so it is switched off)
	TickWades(DeltaTime, bOn ? EyeAt : FVector(0.f, 0.f, 1.e12f));
	TickDebris(DeltaTime);
}

void UVLWaterFX::TickShips(float Dt, const FVector& EyeAt)
{
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Fleet)
	{
		return;
	}
	const float SeaZ = Fleet->GetSeaZ();
	const float Far = CVarDist.GetValueOnGameThread() * 100.f;
	// the ships there are: new ones in, those gone out (one sunk stays until its foam is done)
	for (const TWeakObjectPtr<AVLTroopShip>& W : Fleet->GetShips())
	{
		AVLTroopShip* Ship = W.Get();
		if (Ship && !Ships.ContainsByPredicate([Ship](const FShipFx& S) { return S.Ship.Get() == Ship; }))
		{
			FShipFx S;
			S.Ship = Ship;
			S.Last = Ship->GetActorLocation();
			S.bLanded = Ship->IsLanded();
			S.SprayIn = FMath::FRandRange(0.5f, 2.5f);
			const FVLShipPlan& P = Ship->Plan();
			S.HalfLength = 0.5f * (P.StemX - P.SternX);
			S.HalfBeam = P.HalfBeam;
			if (!Ship->IsAfloat())
			{
				S.SinkT = SinkFoamSeconds + 1.f;         // (met already sunk: a saved game, a late copy: nothing to show)
			}
			Ships.Add(S);
			PreloadWrecks(Ship->ShipKind());
		}
	}
	TArray<int32, TInlineAllocator<32>> Wanting;
	for (int32 i = Ships.Num() - 1; i >= 0; --i)
	{
		FShipFx& S = Ships[i];
		AVLTroopShip* Ship = S.Ship.Get();
		if (!Ship && (S.SinkT < 0.f || S.SinkT > SinkFoamSeconds))
		{
			if (UNiagaraComponent* Foam = S.Sink.Get())
			{
				Foam->Deactivate();
				Foam->DestroyComponent();
			}
			Ships.RemoveAtSwap(i);
			continue;
		}
		S.bWake = false;
		if (Ship)
		{
			const FVector P = Ship->GetActorLocation();
			const FVector Step = P - S.Last;
			S.Last = P;
			S.LastXf = Ship->GetActorTransform();
			const float Now = Step.Size2D() / Dt;
			// (a jump is no way: a mooring, a load, a berth taken at once)
			S.Speed = Now > 4000.f ? 0.f : FMath::FInterpTo(S.Speed, Now * (FVector::DotProduct(Step, Ship->GetActorForwardVector()) < 0.f ? -1.f : 1.f), Dt, 6.f);
			S.Dist = float(FVector::Dist(EyeAt, P));
			S.bSeen = !Ship->IsHidden() && !UVLFog::HidesActor(Ship) && S.Dist < Far;
			if (Ship->IsAfloat())
			{
				if (S.bSeen && FMath::Abs(S.Speed) > WakeFrom)
				{
					Wanting.Add(i);
				}
				// the gangplank laid: a small splash under it
				if (Ship->IsLanded() != S.bLanded)
				{
					S.bLanded = Ship->IsLanded();
					FVector Side;
					if (S.bLanded && S.bSeen)
					{
						Ship->HullDistance(Ship->GetLandPoint(), &Side);
						const FVector Out = (Ship->GetLandPoint() - Side).GetSafeNormal2D();
						SplashAt(FVector(Side.X + Out.X * 70.f, Side.Y + Out.Y * 70.f, SeaZ), 0);
					}
				}
				continue;
			}
			if (S.SinkT < 0.f)
			{
				S.SinkT = 0.f;
				BeginSink(S, SeaZ);
			}
		}
		// ---- going down, and the water closing over it
		for (const TWeakObjectPtr<UNiagaraComponent>& W : { S.Wake, S.WakeSlow })
		{
			if (UNiagaraComponent* Wake = W.Get())
			{
				Wake->Deactivate();
			}
		}
		const float Before = S.SinkT;
		S.SinkT += Dt;
		const FVector Mid = S.LastXf.GetLocation();
		const FVector Fwd = S.LastXf.GetUnitAxis(EAxis::X);
		if (S.bSeen)
		{
			if (!S.Sink.IsValid() && S.SinkT < SinkFoamSeconds)
			{
				if (UNiagaraComponent* Foam = MakeComponent(SinkSys, nullptr))
				{
					Foam->SetWorldScale3D(FVector(S.HalfLength * 0.85f / 1000.f, S.HalfBeam * 0.9f / 300.f, 1.f));     // (drawn for 20 m by 6 m: SINK_LENGTH, SINK_BEAM)
					Foam->Activate(true);
					S.Sink = Foam;
				}
			}
			if (UNiagaraComponent* Foam = S.Sink.Get())
			{
				Foam->SetWorldLocationAndRotation(FVector(Mid.X, Mid.Y, SeaZ + 3.f), FRotator(0.f, S.LastXf.Rotator().Yaw, 0.f));
			}
			// the stern goes under first (it goes down by the stern), then the waist, then the bow
			auto Crossed = [&](float T) { return Before < T && S.SinkT >= T; };
			if (Crossed(0.5f))
			{
				SplashAt(FVector(Mid.X - Fwd.X * S.HalfLength * 0.75f, Mid.Y - Fwd.Y * S.HalfLength * 0.75f, SeaZ), 2);
			}
			if (Crossed(2.6f))
			{
				SplashAt(FVector(Mid.X, Mid.Y, SeaZ), 1);
			}
			if (Crossed(4.4f))
			{
				SplashAt(FVector(Mid.X + Fwd.X * S.HalfLength * 0.6f, Mid.Y + Fwd.Y * S.HalfLength * 0.6f, SeaZ), 2);
			}
		}
		if (S.SinkT >= SinkFoamSeconds)
		{
			if (UNiagaraComponent* Foam = S.Sink.Get())
			{
				Foam->Deactivate();
			}
		}
	}
	// ---- the wakes: the nearest the camera, as many as there may be
	const int32 Cap = FMath::Max(CVarWakes.GetValueOnGameThread(), 0);
	if (Wanting.Num() > Cap)
	{
		Wanting.Sort([this](int32 A, int32 B) { return Ships[A].Dist < Ships[B].Dist; });
		Wanting.SetNum(Cap, EAllowShrinking::No);
	}
	for (const int32 i : Wanting)
	{
		Ships[i].bWake = true;
	}
	const bool bSprayNow = bSprayAsked;
	bSprayAsked = false;
	WakesNow = Wanting.Num();
	WakeMost = FMath::Max(WakeMost, WakesNow);
	const UVLWaterLook* Look = UVLWaterLook::Get(this);
	const UVLNinja* Ninja = GetWorld() ? GetWorld()->GetSubsystem<UVLNinja>() : nullptr;
	for (FShipFx& S : Ships)
	{
		AVLTroopShip* Ship = S.Ship.Get();
		if (!Ship || !Ship->IsAfloat())
		{
			continue;
		}
		const FVector Bow0 = Ship->GetActorLocation();
		// Two strengths of wake, a component each (made when first wanted): the full one from 6 m/s (5.4 once it is on), the
		// slight one below; the one not wanted is switched off and what it left on the water lives out its seconds.
		// Going astern there is none (the bow wave would be at the wrong end).
		const float F = FMath::Clamp(FMath::Abs(S.Speed) / FullWay, 0.f, 1.5f);
		const bool bAhead = S.Speed > 0.f;
		const FVLShipPlan& P = Ship->Plan();
		S.bFast = S.bWake && bAhead && FMath::Abs(S.Speed) > (S.bFast ? 540.f : 600.f);
		const int32 Want = !S.bWake || !bAhead ? -1 : (S.bFast ? 0 : 1);
		// (2026-12-10, the owner: "a bow wave and a wake trailing behind, both from FluidNinja near the camera, with the
		// cheap wake further out and blended edges") Well inside a water simulation the wake is the simulation's: the
		// particle wake stands down there (the foam it laid lives out its seconds, and the simulation's patch fades at
		// its edge, so one gives way to the other over a few metres) and comes back as the ship leaves it
		const float Held = Ninja ? Ninja->WaterHeldAt(FVector(Bow0.X, Bow0.Y, SeaZ)) : 0.f;
		S.bSim = CVarSimWakes.GetValueOnGameThread() == 0 && Held > (S.bSim ? 0.3f : 0.6f);
		const int32 Lay = S.bSim ? -1 : Want;
		const FVector Bow = Ship->GetActorTransform().TransformPosition(FVector(P.StemX - 90.f, 0.f, 0.f));
		for (int32 k = 0; k < 2; ++k)
		{
			TWeakObjectPtr<UNiagaraComponent>& Slot = k == 0 ? S.Wake : S.WakeSlow;
			UNiagaraComponent* Wake = Slot.Get();
			if (k != Lay)
			{
				if (Wake && Wake->IsActive())
				{
					Wake->Deactivate();
				}
				continue;
			}
			if (!Wake && Ship->Hull)
			{
				Wake = MakeComponent(k == 0 ? WakeSys : WakeSlowSys, Ship->Hull);
				if (Wake)
				{
					// (it is the ship's, and goes with it; but it is put on the WATER each frame: the hull rides a hand or
					// two under its pivot and heaves, and what lies under the sheet is not seen. Its system is drawn for a
					// hull 22 m by 6 m (build_water_fx.py: WAKE_LENGTH, WAKE_BEAM): scaled to this one's.)
					Wake->SetUsingAbsoluteLocation(true);
					Wake->SetUsingAbsoluteRotation(true);
					Wake->SetUsingAbsoluteScale(true);
					Wake->SetWorldScale3D(FVector((P.StemX - P.SternX - 90.f) / 2200.f, P.HalfBeam / 300.f, 1.f));
					// (the foam's patches and how far they are thrown go by the beam too, User.Scale: a scout boat's wake is
					// finer than a galleon's, not a galleon's patches behind a small boat. By the root of the beam: a
					// fast small boat lays its patches further apart, and at half the size they no longer ran together.)
					Wake->SetVariableFloat(TEXT("Scale"), FMath::Clamp(FMath::Sqrt(P.HalfBeam / 300.f), 0.7f, 1.2f));
					Slot = Wake;
				}
			}
			if (Wake)
			{
				Wake->SetWorldLocationAndRotation(FVector(Bow.X, Bow.Y, SeaZ + 5.f), FRotator(0.f, Ship->GetActorRotation().Yaw, 0.f));
				if (!Wake->IsActive())
				{
					Wake->Activate(false);
				}
			}
		}
		if (Want < 0)
		{
			continue;
		}
		// under full sail on open water the bow meets a swell now and then
		S.SprayIn -= Dt;
		if (S.SprayIn <= 0.f || bSprayNow)
		{
			S.SprayIn = FMath::FRandRange(2.4f, 5.f);
			FVector Stem = Ship->GetActorTransform().TransformPosition(FVector(P.StemX - 60.f, 0.f, 0.f));
			Stem.Z = SeaZ + 25.f;
			if (bSprayNow || (bAhead && F > 0.55f && SplashTokens >= 1.f && (!Look || Look->ShoreDistance(FVector2D(Stem)) > 1200.f)))
			{
				SplashTokens -= 1.f;
				++Sprays;
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), SpraySys, Stem, FRotator(0.f, Ship->GetActorRotation().Yaw, 0.f), FVector::OneVector, true, true,
					ENCPoolMethod::AutoRelease, true);
			}
		}
	}
}

void UVLWaterFX::PreloadWrecks(uint8 Kind)
{
	// (perf, 2026-12-03) the kind's wreck and its pieces are asked for in the background when the first ship of the
	// kind is met, and kept for the match: BeginSink loaded the three on the game thread at the first sinking in view
	// (36 to 43 ms there, a 56 to 73 ms frame). One sunk before they are in loads them as before.
	if (WrecksAsked.Contains(Kind))
	{
		return;
	}
	WrecksAsked.Add(Kind);
	const FString Base = WreckName(Kind);
	for (const TCHAR* Suffix : { TEXT("_Wreck"), TEXT("_WreckA"), TEXT("_WreckB") })
	{
		const FString Asset = Base + Suffix;
		const FString Package = TEXT("/Game/FX/water/Wrecks/") + Asset;
		if (WreckMeshes.Contains(FName(*Asset)) || !FPackageName::DoesPackageExist(Package))
		{
			continue;
		}
		LoadPackageAsync(Package, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, Asset](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type)
		{
			if (UStaticMesh* M = Loaded ? FindObject<UStaticMesh>(Loaded, *Asset) : nullptr)
			{
				WreckMeshes.Add(FName(*Asset), M);
			}
		}));
	}
}

void UVLWaterFX::BeginSink(FShipFx& S, float SeaZ)
{
	AVLTroopShip* Ship = S.Ship.Get();
	UStaticMeshComponent* Hull = Ship ? Ship->Hull.Get() : nullptr;
	UWorld* World = GetWorld();
	++Sunk;
	if (!Hull || !World || !S.bSeen || Ship->IsScuttled())
	{
		return;         // (out of sight: it goes down whole, as before; dismissed, scuttled: whole, nothing breaks off)
	}
	// its wreck (the hull without the pieces) and the pieces, by the kind's name
	const FString Base = WreckName(Ship->ShipKind());
	auto Mesh = [&](const TCHAR* Suffix) -> UStaticMesh*
	{
		const FName Key(*(Base + Suffix));
		if (const TObjectPtr<UStaticMesh>* Found = WreckMeshes.Find(Key))
		{
			return Found->Get();
		}
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/FX/water/Wrecks/%s.%s"), *Key.ToString(), *Key.ToString()), nullptr, LOAD_NoWarn | LOAD_Quiet);
		WreckMeshes.Add(Key, M);
		return M;
	};
	UStaticMesh* Wreck = Mesh(TEXT("_Wreck"));
	UStaticMesh* Pieces[2] = { Mesh(TEXT("_WreckA")), Mesh(TEXT("_WreckB")) };
	if (!Wreck || (!Pieces[0] && !Pieces[1]))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: %s sinks whole (no wreck meshes for %s)"), *Ship->GetName(), *Base);
		return;
	}
	// the hull's materials by slot (the enemy's red cloth among them), for the wreck and the pieces alike
	TMap<FName, UMaterialInterface*> BySlot;
	const TArray<FName> Slots = Hull->GetMaterialSlotNames();
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		BySlot.Add(Slots[i], Hull->GetMaterial(i));
	}
	auto Dress = [&BySlot](UStaticMeshComponent* Comp)
	{
		Comp->EmptyOverrideMaterials();
		const TArray<FName> Names = Comp->GetMaterialSlotNames();
		for (int32 i = 0; i < Names.Num(); ++i)
		{
			if (UMaterialInterface* const* M = BySlot.Find(Names[i]))
			{
				Comp->SetMaterial(i, *M);
			}
		}
	};
	const FTransform Xf = Hull->GetComponentTransform();
	Hull->SetStaticMesh(Wreck);
	Dress(Hull);
	const FVector Fwd = Xf.GetUnitAxis(EAxis::X), Right = Xf.GetUnitAxis(EAxis::Y);
	const float Side = FMath::RandBool() ? 1.f : -1.f;
	int32 Made = 0;
	for (int32 k = 0; k < 2; ++k)
	{
		if (!Pieces[k])
		{
			continue;
		}
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Xf, Params);
		UStaticMeshComponent* Comp = Actor ? Actor->GetStaticMeshComponent() : nullptr;
		if (!Comp)
		{
			continue;
		}
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetStaticMesh(Pieces[k]);
		Dress(Comp);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetGenerateOverlapEvents(false);
		// a body of its own: it meets the ground and the quays and nothing else (no unit, no click, no arrow, no camera)
		Comp->SetCollisionObjectType(ECC_PhysicsBody);
		Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
		Comp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		Comp->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		Comp->SetSimulatePhysics(true);
		if (!Comp->IsSimulatingPhysics())
		{
			// (a piece without a collision shape cannot fall: it goes down with the hull instead)
			Actor->AttachToComponent(Hull, FAttachmentTransformRules::KeepWorldTransform);
			Actor->SetLifeSpan(SinkFoamSeconds);
			continue;
		}
		Comp->SetLinearDamping(0.15f);
		Comp->SetAngularDamping(0.6f);
		// thrown off to one side and aft, and it topples that way (the mast first, its top further)
		const float Out = (k == 0 ? 230.f : 420.f) * Side;
		Comp->SetPhysicsLinearVelocity(Right * Out - Fwd * FMath::FRandRange(40.f, 160.f) + FVector(0.f, 0.f, k == 0 ? 120.f : 320.f));
		Comp->SetPhysicsAngularVelocityInDegrees(Fwd * (Side * FMath::FRandRange(34.f, 52.f) * (k == 0 ? 1.f : 1.8f)) + Right * FMath::FRandRange(-12.f, 12.f));
		FDebris D;
		D.Actor = Actor;
		D.SeaZ = SeaZ;
		D.bBig = k == 0;
		Debris.Add(D);
		++Made;
	}
	PiecesMade += Made;
	UE_LOG(LogSovereignRealms, Log, TEXT("waterfx: %s breaks up: its wreck %s and %d piece(s) off to %s"), *Ship->GetName(), *Wreck->GetName(), Made, Side > 0.f ? TEXT("starboard") : TEXT("port"));
}

void UVLWaterFX::TickDebris(float Dt)
{
	for (int32 i = Debris.Num() - 1; i >= 0; --i)
	{
		FDebris& D = Debris[i];
		AStaticMeshActor* Actor = D.Actor.Get();
		UStaticMeshComponent* Comp = Actor ? Actor->GetStaticMeshComponent() : nullptr;
		if (!Comp)
		{
			Debris.RemoveAtSwap(i);
			continue;
		}
		D.Age += Dt;
		const FVector C = Comp->GetCenterOfMass();
		const float Depth = D.SeaZ + 40.f - float(C.Z);         // (its middle a little under the surface: it floats low)
		if (Depth > 0.f)
		{
			if (!D.bWet)
			{
				D.bWet = true;
				Comp->SetLinearDamping(2.2f);
				Comp->SetAngularDamping(3.f);
				SplashAt(FVector(C.X, C.Y, D.SeaZ), D.bBig ? 2 : 1);
				D.Ripple = 0.7f;
			}
			if (D.Age < FloatSeconds)
			{
				// the water holds it up: the deeper its middle, the harder, so it bobs at the surface
				Comp->AddForce(FVector(0.f, 0.f, 980.f + 1500.f * FMath::Clamp(Depth / 120.f, 0.f, 1.3f)), NAME_None, true);
				D.Ripple -= Dt;
				if (D.Ripple <= 0.f)
				{
					D.Ripple = FMath::FRandRange(0.9f, 1.5f);
					SplashAt(FVector(C.X + FMath::FRandRange(-150.f, 150.f), C.Y + FMath::FRandRange(-150.f, 150.f), D.SeaZ), 0);
				}
			}
		}
		if (D.Age >= FloatSeconds && Comp->GetCollisionResponseToChannel(ECC_WorldStatic) != ECR_Ignore)
		{
			Comp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);      // it goes under: through the bed too
			Comp->WakeAllRigidBodies();
		}
		// gone: deep under the water, or (one that fell on land) after its time, shrinking away in its last half second
		const float Left = DebrisSeconds - D.Age;
		if (Left < 0.5f && Left > 0.f && !D.bWet)
		{
			Actor->SetActorScale3D(FVector(FMath::Max(Left / 0.5f, 0.02f)));
		}
		if (Left <= 0.f || C.Z < D.SeaZ - 2500.f)
		{
			Actor->Destroy();
			Debris.RemoveAtSwap(i);
		}
	}
}

void UVLWaterFX::TickWades(float Dt, const FVector& EyeAt)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLGrid* Grid = UVLGrid::Get(this);
	// (a second-generation map's troops wade in real water and their ripples are UVLWaterGen2's: by the camera's distance)
	if (!Battle || !Grid || !Grid->IsBuilt() || VLMaps::IsSecondGen(GetWorld()))
	{
		return;
	}
	const float Far = CVarDist.GetValueOnGameThread() * 45.f;        // (0.45 of the distance, in cm)
	const UVLWaterLook* Look = UVLWaterLook::Get(this);
	const int32 Cap = FMath::Max(CVarWades.GetValueOnGameThread(), 0);
	auto Wading = [&](const AVLKing* Unit, FVector& OutAt, float& OutSpeed)
	{
		if (!Unit || !Unit->IsAlive() || Unit->IsHidden() || Unit->IsGarrisoned())
		{
			return false;
		}
		OutSpeed = float(Unit->GetVelocity().Size2D());
		const FVector Feet = Unit->GetFeet();
		const float Water = Grid->WaterLevelAt(Feet);
		OutAt = FVector(Feet.X, Feet.Y, FMath::Max(Water, float(Feet.Z)) + 2.f);
		// on the move, near enough to be seen, and in the shallows: its feet under the water (down to the beds, 2 m
		// under: deeper is no wading), or on the wet sand within a stride of the water (UVLShore's beach, where the
		// foam breaks: today's maps let no unit further in than that)
		if (OutSpeed <= 60.f || FVector::DistSquared(EyeAt, Feet) > FMath::Square(Far))
		{
			return false;
		}
		if (Water > Feet.Z + 6.f && Water < Feet.Z + 230.f)
		{
			return true;
		}
		if (!Look || Water < Feet.Z - WetStrip)
		{
			return false;
		}
		for (const FVector2D& Off : { FVector2D(EdgeReach, 0.f), FVector2D(-EdgeReach, 0.f), FVector2D(0.f, EdgeReach), FVector2D(0.f, -EdgeReach) })
		{
			if (Look->ShoreDistance(FVector2D(Feet) + Off) > 0.f)
			{
				return true;        // (open water a stride from it: it is on the wet sand)
			}
		}
		return false;
	};
	// those wading: followed every frame; let go half a second after the last time they were found wading
	for (int32 i = Wades.Num() - 1; i >= 0; --i)
	{
		FWade& W = Wades[i];
		FVector At;
		float Speed = 0.f;
		UNiagaraComponent* Fx = W.Fx.Get();
		if (Wading(W.Unit.Get(), At, Speed))
		{
			W.Keep = 0.5f;
		}
		else
		{
			W.Keep -= Dt;
		}
		if (!Fx || W.Keep <= 0.f || !W.Unit.IsValid() || i >= Cap)
		{
			if (Fx)
			{
				Fx->Deactivate();
				WadePool.Add(Fx);
			}
			Wades.RemoveAtSwap(i);
			continue;
		}
		if (W.Keep >= 0.5f)
		{
			Fx->SetWorldLocation(At);
			if (!Fx->IsActive())
			{
				Fx->Activate(false);
			}
		}
		else if (Fx->IsActive())
		{
			Fx->Deactivate();        // (it stands, or is out of the water: the last ripples die away)
		}
	}
	// a share of the units a frame are looked at (each about five times a second)
	const TArray<AVLKing*>& Units = Battle->AllUnits();
	const int32 N = Units.Num();
	const int32 Share = FMath::Min(N, FMath::Max(N / 12 + 1, 8));
	for (int32 k = 0; k < Share && Wades.Num() < Cap; ++k)
	{
		WadeCursor = (WadeCursor + 1) % FMath::Max(N, 1);
		AVLKing* Unit = Units[WadeCursor];
		FVector At;
		float Speed = 0.f;
		if (!Wading(Unit, At, Speed) || Wades.ContainsByPredicate([Unit](const FWade& W) { return W.Unit.Get() == Unit; }))
		{
			continue;
		}
		UNiagaraComponent* Fx = nullptr;
		while (WadePool.Num() > 0 && !Fx)
		{
			Fx = WadePool.Pop(EAllowShrinking::No);
		}
		Fx = Fx ? Fx : MakeComponent(WadeSys, nullptr);
		if (!Fx)
		{
			break;
		}
		Fx->SetWorldLocation(At);
		Fx->Activate(true);
		FWade W;
		W.Unit = Unit;
		W.Fx = Fx;
		W.Keep = 0.5f;
		Wades.Add(W);
	}
	WadeMost = FMath::Max(WadeMost, Wades.Num());
}
