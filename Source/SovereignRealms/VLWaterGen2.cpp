// The second-generation maps' water round troops and under falls (VLWaterGen2.h). Looks only; the Niagara systems are
// /Game/FX/water2's (Tools/fx/build_fx_library.py water2; the fluid one: Tools/ue59/water2_fluid.py).
#include "VLWaterGen2.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLMaps.h"
#include "VLNinja.h"
#include "VLWaterLook.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceRigidMeshCollisionQuery.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TextureResource.h"

namespace
{
	TAutoConsoleVariable<int32> CVarOn(TEXT("vl.Water2"), 1, TEXT("1: the second-generation maps' ripples, splashes, falls' spray and nearby simulations (UVLWaterGen2). 0: none"));
	TAutoConsoleVariable<float> CVarClose(TEXT("vl.Water2.Close"), 45.f, TEXT("m from the camera within which a wading unit's every stride splashes"));
	TAutoConsoleVariable<float> CVarMid(TEXT("vl.Water2.Mid"), 150.f, TEXT("m from the camera within which a wading unit leaves ripples"));
	TAutoConsoleVariable<float> CVarFar(TEXT("vl.Water2.Far"), 340.f, TEXT("m from the camera within which a wading unit leaves a faint wide ring now and then (beyond: nothing)"));
	TAutoConsoleVariable<float> CVarRate(TEXT("vl.Water2.Rate"), 1.f, TEXT("A scale of how many ripples and splashes a second are let through (near 30, mid 36, far 24, stepping in 8)"));
	// (0 by default since 2026-12-09: the simulation runs and its normals are right (vl.Water2Info), but the patch still shows
	// as a hard-edged blue square on the water at eye level; the particles are what is shown until that is cured)
	TAutoConsoleVariable<int32> CVarFluids(TEXT("vl.Water2.Fluids"), 0, TEXT("Niagara Fluids simulations (a patch of real ripples round troops wading near the camera) at once, at most (0 to 2); 0: none, the particles only"));
	TAutoConsoleVariable<float> CVarSim(TEXT("vl.Water2.Sim"), 32.f, TEXT("m from the camera within which wading troops get a simulation"));
	TAutoConsoleVariable<float> CVarFallDist(TEXT("vl.Water2.FallDist"), 260.f, TEXT("m from the camera within which a fall's spray runs (a great fall's mist: twice that)"));

	constexpr float WadeMin = 5.f;              // cm of water over the feet: less is a wet sole
	constexpr float WadeMost = 140.f;           // ... more is no wading (nobody stands there; a unit thrown in)
	constexpr float MoveMin = 45.f;             // cm/s: slower than this it stands, and still water has no ripples
	constexpr float BigFall = 400.f;            // cm: from this height a fall has a standing cloud of mist
	constexpr float SimSize = 800.f;            // cm: a simulation's patch (the system's own grid)
	constexpr int32 SimCells = 128;             // ... and its cells a side (6.25 cm)
	constexpr int32 SimPlaces = 2;              // simulations the water's material can show at once (SimTex0, SimTex1)
	constexpr int32 LegCount = 8;               // bodies that push a simulation's water (the nearest waders)
	constexpr float SimIdle = 2.5f;             // s without a wading unit in its patch: it is let go
	constexpr float Burst[3] = { 12.f, 14.f, 10.f };
	constexpr float PerSecond[3] = { 30.f, 36.f, 24.f };
	constexpr float Stride[3] = { 0.38f, 0.8f, 1.5f };       // s between a unit's ripples at a run, by step

	FAutoConsoleCommandWithWorldAndArgs CmdInfo(TEXT("vl.Water2Info"), TEXT("vl.Water2Info: the second-generation water's effects: what is running and what was drawn"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLWaterGen2* W = UVLWaterGen2::Get(World);
			UE_LOG(LogSovereignRealms, Log, TEXT("water2: %s"), W ? *W->Describe() : TEXT("no subsystem"));
			if (W)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("water2 sims:%s"), *W->SimProbe());
			}
		}));
}

UVLWaterGen2* UVLWaterGen2::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLWaterGen2>() : nullptr;
}

bool UVLWaterGen2::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

FString UVLWaterGen2::Describe() const
{
	if (!bLoaded)
	{
		return bTried ? (VLMaps::IsSecondGen(GetWorld()) ? FString(TEXT("NO SYSTEMS in /Game/FX/water2")) : FString(TEXT("off: not a second-generation map")))
			: FString(TEXT("not started"));
	}
	return FString::Printf(TEXT("on; wading now %d (most %d); shown near %d, mid %d, far %d, stepping in %d; over the count near %d, mid %d, far %d; falls %d of %d running; simulations %d now (most %d, made %d, cap %d, %s)"),
		WadingNow, WadingMost, Shown[0], Shown[1], Shown[2], Entered, Capped[0], Capped[1], Capped[2], FallsOn, Falls.Num(), Sims.Num(), SimsMost, SimsMade,
		CVarFluids.GetValueOnGameThread(), FluidSys ? TEXT("NS_W2_FluidRipples loaded") : TEXT("no fluid system: particles only"));
}

FString UVLWaterGen2::SimProbe() const
{
	FString Out;
	for (const FSim& S : Sims)
	{
		UTextureRenderTarget2D* RT = SimNormals.IsValidIndex(S.Slot) ? SimNormals[S.Slot].Get() : nullptr;
		FTextureRenderTargetResource* Res = RT ? RT->GameThread_GetRenderTargetResource() : nullptr;
		TArray<FFloat16Color> Px;
		if (!Res || !Res->ReadFloat16Pixels(Px) || Px.Num() == 0)
		{
			Out += FString::Printf(TEXT(" [place %d: no pixels]"), S.Slot);
			continue;
		}
		int32 Unit = 0, Tilted = 0;
		float MaxXY = 0.f, SumZ = 0.f, MaxAbs = 0.f;
		for (const FFloat16Color& C : Px)
		{
			const FVector3f N(C.R.GetFloat(), C.G.GetFloat(), C.B.GetFloat());
			const float L = N.Size();
			MaxAbs = FMath::Max(MaxAbs, N.GetAbsMax());
			if (L > 0.85f && L < 1.15f && N.Z > 0.35f)
			{
				++Unit;
				const float XY = FMath::Sqrt(N.X * N.X + N.Y * N.Y);
				MaxXY = FMath::Max(MaxXY, XY);
				SumZ += N.Z;
				Tilted += XY > 0.01f ? 1 : 0;
			}
		}
		Out += FString::Printf(TEXT(" [place %d at %s, age %.1f s: %d x %d, %d of %d texels unit normals facing up (mean z %.3f), %d of them tilted, steepest xy %.3f, largest value %.2f]"),
			S.Slot, *S.At.ToCompactString(), S.Age, RT->SizeX, RT->SizeY, Unit, Px.Num(), Unit > 0 ? SumZ / Unit : 0.f, Tilted, MaxXY, MaxAbs);
	}
	return Out.IsEmpty() ? FString(TEXT(" none running")) : Out;
}

void UVLWaterGen2::ListFalls(TArray<FVLFall>& Out) const
{
	Out.Reset();
	for (const FFall& F : Falls)
	{
		FVLFall& O = Out.AddDefaulted_GetRef();
		O.Foot = F.At;
		O.Yaw = F.Yaw;
		O.Height = F.Height;
		O.Width = F.Width;
	}
}

bool UVLWaterGen2::Load()
{
	if (bTried)
	{
		return bLoaded;
	}
	bTried = true;
	if (!VLMaps::IsSecondGen(GetWorld()))
	{
		return false;
	}
	auto Sys = [](const TCHAR* Name)
	{
		return LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/FX/water2/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	};
	StepSys.Reset();
	StepSys.Add(Sys(TEXT("NS_W2_Step")));
	StepSys.Add(Sys(TEXT("NS_W2_Ripple")));
	StepSys.Add(Sys(TEXT("NS_W2_RippleFar")));
	EnterSys = Sys(TEXT("NS_W2_Enter"));
	FallSpraySys = Sys(TEXT("NS_W2_FallSpray"));
	FallMistSys = Sys(TEXT("NS_W2_FallMist"));
	FluidSys = Sys(TEXT("NS_W2_FluidRipples"));         // (may be missing: the particles are then all there is)
	bLoaded = StepSys[0] && StepSys[1] && StepSys[2] && EnterSys && FallSpraySys && FallMistSys;
	for (int32 i = 0; i < 3; ++i)
	{
		Tokens[i] = Burst[i];
	}
	EnterTokens = 4.f;
	UE_LOG(LogSovereignRealms, Log, TEXT("water2: %s"), bLoaded ? (FluidSys ? TEXT("the second-generation water's Niagara systems are loaded, the fluid one too")
		: TEXT("the second-generation water's Niagara systems are loaded (no NS_W2_FluidRipples: particles only)")) : TEXT("a Niagara system of /Game/FX/water2 is missing: no effects"));
	return bLoaded;
}

bool UVLWaterGen2::Eye(FVector& Out, FVector& OutFwd, float& OutCosCone) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager)
	{
		return false;
	}
	Out = PC->PlayerCameraManager->GetCameraLocation();
	OutFwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
	const float Fov = PC->PlayerCameraManager->GetFOVAngle();
	OutCosCone = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Fov * 0.58f + 22.f, 55.f, 82.f)));
	return true;
}

AActor* UVLWaterGen2::GetHolder()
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

UNiagaraComponent* UVLWaterGen2::MakeLoop(UNiagaraSystem* System, const FVector& At, float Yaw, const FVector& Scale)
{
	AActor* Owner = GetHolder();
	if (!Owner || !System)
	{
		return nullptr;
	}
	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(Owner, NAME_None, RF_Transient);
	Comp->SetAsset(System);
	Comp->bAutoActivate = false;
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetupAttachment(Owner->GetRootComponent());
	Comp->RegisterComponent();
	Comp->SetWorldLocationAndRotation(At, FRotator(0.f, Yaw, 0.f));
	Comp->SetWorldScale3D(Scale);
	return Comp;
}

void UVLWaterGen2::FindFalls()
{
	bFallsFound = true;
	Falls.Reset();
	for (TActorIterator<ATargetPoint> It(GetWorld()); It; ++It)
	{
		for (const FName& Tag : It->Tags)
		{
			const FString S = Tag.ToString();
			if (!S.StartsWith(TEXT("Water2Fall:")))
			{
				continue;
			}
			TArray<FString> Parts;
			S.ParseIntoArray(Parts, TEXT(":"));
			FFall F;
			F.At = It->GetActorLocation();
			F.Yaw = It->GetActorRotation().Yaw;
			F.Height = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 100.f;
			F.Width = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 600.f;
			Falls.Add(F);
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("water2: %d fall(s) marked in this level"), Falls.Num());
}

void UVLWaterGen2::TickFalls(const FVector& EyeAt, const FVector& EyeFwd, float CosCone)
{
	const float Near = CVarFallDist.GetValueOnGameThread() * 100.f;
	const bool bAny = CVarOn.GetValueOnGameThread() != 0;
	FallsOn = 0;
	for (FFall& F : Falls)
	{
		const bool bBig = F.Height >= BigFall;
		// (2026-12-09, the owner: "keep the existing Niagara fall systems only as the cheap distant fallback": a fall that
		// has its FluidNinja setup, UVLNinja::HasFall, shows none of these)
		const UVLNinja* Ninja = UVLNinja::Get(this);
		const FVector To = F.At - EyeAt;
		const double DistSq = To.SizeSquared();
		const double MaxR = double(bBig ? Near * 2.f : Near);
		bool bWant = bAny && DistSq < MaxR * MaxR && !(Ninja && Ninja->HasFall(F.At));
		if (bWant && DistSq > FMath::Square(3500.0))
		{
			const double Dist = FMath::Sqrt(DistSq);
			bWant = FVector::DotProduct(To, EyeFwd) >= Dist * double(CosCone) - 2500.0;
		}
		if (bWant && !F.Spray.IsValid())
		{
			// (the systems are drawn for a fall a metre high and six wide: the component is scaled to this one's width
			// across the current and to its height's root upwards and along it)
			const float Across = FMath::Clamp(F.Width / 600.f, 0.5f, 3.f);
			const float Up = FMath::Clamp(FMath::Sqrt(F.Height / 100.f), 0.7f, 3.5f);
			F.Spray = MakeLoop(FallSpraySys, F.At + FVector(0.f, 0.f, 4.f), F.Yaw, FVector(Up, Across, Up));
			if (bBig)
			{
				F.Mist = MakeLoop(FallMistSys, F.At + FVector(0.f, 0.f, 20.f), F.Yaw, FVector(Up, Across * 1.3f, Up));
			}
		}
		for (UNiagaraComponent* Fx : { F.Spray.Get(), F.Mist.Get() })
		{
			if (Fx && bWant != F.bOn)
			{
				bWant ? Fx->Activate(false) : Fx->Deactivate();
			}
		}
		F.bOn = bWant;
		FallsOn += bWant ? 1 : 0;
	}
}

void UVLWaterGen2::TickTroops(float Dt, const FVector& EyeAt, const FVector& EyeFwd, float CosCone)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLGrid* Grid = UVLGrid::Get(this);
	UWorld* World = GetWorld();
	NearWaders.Reset();
	WadingNow = 0;
	if (!Battle || !Grid || !Grid->IsBuilt() || CVarOn.GetValueOnGameThread() == 0)
	{
		return;
	}
	const float Rate = FMath::Max(CVarRate.GetValueOnGameThread(), 0.f);
	for (int32 i = 0; i < 3; ++i)
	{
		Tokens[i] = FMath::Min(Tokens[i] + PerSecond[i] * Rate * Dt, Burst[i]);
	}
	EnterTokens = FMath::Min(EnterTokens + 8.f * Rate * Dt, 4.f);
	const float Reach[3] = { CVarClose.GetValueOnGameThread() * 100.f, CVarMid.GetValueOnGameThread() * 100.f, CVarFar.GetValueOnGameThread() * 100.f };
	const float SimReach = CVarSim.GetValueOnGameThread() * 100.f;
	const float Now = World->GetTimeSeconds();
	for (const AVLKing* Unit : Battle->AllUnits())
	{
		if (!Unit || !Unit->IsAlive() || Unit->IsHidden() || Unit->IsGarrisoned())
		{
			continue;
		}
		const FVector Feet = Unit->GetFeet();
		const float Water = Grid->WaterLevelAt(Feet);
		const float Depth = Water - float(Feet.Z);
		if (Depth < WadeMin || Depth > WadeMost)
		{
			continue;
		}
		++WadingNow;
		const FVector To = Feet - EyeAt;
		const float Dist = float(To.Size());
		if (Dist > Reach[2])
		{
			continue;
		}
		const FVector At(Feet.X, Feet.Y, Water + 1.5f);
		if (Dist < SimReach)
		{
			NearWaders.Add(At);
		}
		if (Dist > 1400.f && FVector::DotProduct(To, EyeFwd) < double(Dist) * double(CosCone) - 800.0)
		{
			continue;
		}
		const FVector Vel = Unit->GetVelocity();
		const float Speed = float(Vel.Size2D());
		FWet& W = Wet.FindOrAdd(Unit->GetUniqueID());
		const bool bNew = Now - W.Seen > 1.2f;          // (it was dry a moment ago: it steps in)
		W.Seen = Now;
		const int32 Step = Dist < Reach[0] ? 0 : (Dist < Reach[1] ? 1 : 2);
		const FRotator Way(0.f, Speed > 1.f ? float(Vel.Rotation().Yaw) : 0.f, 0.f);
		if (bNew && Step < 2 && Speed > MoveMin && EnterTokens >= 1.f)
		{
			EnterTokens -= 1.f;
			++Entered;
			const float S = Step == 0 ? 1.f : FMath::Clamp(Dist / 6000.f, 1.f, 1.8f);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, EnterSys, At, Way, FVector(S), true, true, ENCPoolMethod::AutoRelease, true);
			W.Next = Now + Stride[Step];
			continue;
		}
		if (Speed < MoveMin || Now < W.Next)
		{
			continue;
		}
		if (Tokens[Step] < 1.f)
		{
			++Capped[Step];
			W.Next = Now + 0.2f + FMath::FRand() * 0.3f;         // (asked again soon: whoever comes first gets the next one)
			continue;
		}
		Tokens[Step] -= 1.f;
		++Shown[Step];
		// (a ripple is drawn larger the further off it is seen from, so it stays a mark of a few pixels in the RTS view;
		// deeper water throws a little more)
		const float Deep = FMath::GetMappedRangeValueClamped(FVector2f(20.f, 75.f), FVector2f(0.85f, 1.2f), Depth);
		const float Scale = Deep * (Step == 0 ? 1.f : (Step == 1 ? FMath::Clamp(Dist / 5500.f, 1.f, 2.4f) : FMath::Clamp(Dist / 7000.f, 2.f, 4.5f)));
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, StepSys[Step], At, Way, FVector(Scale), true, true, ENCPoolMethod::AutoRelease, true);
		W.Next = Now + Stride[Step] * FMath::Clamp(330.f / FMath::Max(Speed, 1.f), 0.7f, 1.8f) * FMath::FRandRange(0.85f, 1.2f);
	}
	WadingMost = FMath::Max(WadingMost, WadingNow);
	// (units gone: their entries with them, now and then)
	Prune += Dt;
	if (Prune > 20.f)
	{
		Prune = 0.f;
		for (auto It = Wet.CreateIterator(); It; ++It)
		{
			if (Now - It->Value.Seen > 10.f)
			{
				It.RemoveCurrent();
			}
		}
	}
}

void UVLWaterGen2::PlaceLegs(const FVector& EyeAt)
{
	// the hidden bodies a simulation reads as what moves through its water: one at the feet of each of the nearest
	// waders (LegCount at most), the rest parked far under the map
	UWorld* World = GetWorld();
	if (Legs.Num() == 0)
	{
		UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		for (int32 i = 0; Sphere && i < LegCount; ++i)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			AStaticMeshActor* Leg = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FVector(0.f, 0.f, -1.e6f)), Params);
			if (!Leg)
			{
				break;
			}
			UStaticMeshComponent* Comp = Leg->GetStaticMeshComponent();
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetStaticMesh(Sphere);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCanEverAffectNavigation(false);
			Comp->SetCastShadow(false);
			Comp->SetVisibility(false);            // (never drawn: only its shape and its way are read)
			Leg->SetActorScale3D(FVector(0.55f, 0.55f, 0.9f));
			Legs.Add(Leg);
		}
	}
	NearWaders.Sort([&](const FVector& A, const FVector& B) { return FVector::DistSquared(EyeAt, A) < FVector::DistSquared(EyeAt, B); });
	for (int32 i = 0; i < Legs.Num(); ++i)
	{
		if (AStaticMeshActor* Leg = Legs[i])
		{
			Leg->SetActorLocation(Sims.Num() > 0 && NearWaders.IsValidIndex(i) ? NearWaders[i] - FVector(0.f, 0.f, 12.f) : FVector(0.f, 0.f, -1.e6f));
		}
	}
}

void UVLWaterGen2::TickSims(float Dt, const FVector& EyeAt)
{
	UVLWaterLook* Look = UVLWaterLook::Get(this);
	// (2026-12-09: where FluidNinja's water runs, the material's two places are its; Niagara Fluids' patch stands down)
	const UVLNinja* Ninja = UVLNinja::Get(this);
	const bool bNinjaWater = Ninja && Ninja->OwnsWaterPlaces();
	const int32 Cap = FluidSys && Look && !bNinjaWater && CVarOn.GetValueOnGameThread() != 0 ? FMath::Clamp(CVarFluids.GetValueOnGameThread(), 0, SimPlaces) : 0;
	if (Cap == 0 && Sims.Num() == 0)
	{
		return;
	}
	const float Half = SimSize * 0.5f;
	auto Inside = [Half](const FSim& S, const FVector& P, float Margin)
	{
		return FMath::Abs(P.X - S.At.X) < Half - Margin && FMath::Abs(P.Y - S.At.Y) < Half - Margin && FMath::Abs(P.Z - S.At.Z) < 30.f;
	};
	// those running: seen through the water's material at full strength while a unit wades in the patch, fading in
	// as it starts and out once nobody is left; let go after SimIdle, or when the camera has gone
	for (int32 i = Sims.Num() - 1; i >= 0; --i)
	{
		FSim& S = Sims[i];
		UNiagaraComponent* Fx = S.Fx.Get();
		S.Age += Dt;
		const bool bBusy = NearWaders.ContainsByPredicate([&](const FVector& P) { return Inside(S, P, 30.f); });
		S.Idle = bBusy ? 0.f : S.Idle + Dt;
		const bool bGone = !Fx || Sims.Num() > Cap || S.Idle > SimIdle || FVector::DistSquared(EyeAt, S.At) > FMath::Square(CVarSim.GetValueOnGameThread() * 100.f + SimSize);
		const float Strength = bGone ? 0.f : FMath::Clamp(S.Age / 0.8f, 0.f, 1.f) * FMath::Clamp(1.f - (S.Idle - 1.f) / (SimIdle - 1.f), 0.f, 1.f);
		if (Look)
		{
			Look->SetSimPatch(S.Slot, bGone ? nullptr : SimNormals[S.Slot].Get(), FLinearColor(S.At.X - Half, S.At.Y - Half, 1.f / SimSize, 1.f / SimSize), Strength);
		}
		if (bGone)
		{
			if (Fx)
			{
				Fx->DestroyComponent();
			}
			Sims.RemoveAtSwap(i);
		}
	}
	// a wading unit near the camera in no patch: a new one, centred on it (the nearest the camera first)
	if (Sims.Num() < Cap && NearWaders.Num() > 0)
	{
		const FVector* Best = nullptr;
		float BestD = BIG_NUMBER;
		for (const FVector& P : NearWaders)
		{
			const float D = float(FVector::DistSquared(EyeAt, P));
			if (D < BestD && !Sims.ContainsByPredicate([&](const FSim& S) { return Inside(S, P, 0.f); }))
			{
				BestD = D;
				Best = &P;
			}
		}
		if (Best)
		{
			FSim S;
			for (S.Slot = 0; Sims.ContainsByPredicate([&](const FSim& O) { return O.Slot == S.Slot; }); ++S.Slot)
			{
			}
			SimNormals.SetNum(SimPlaces);
			if (!SimNormals[S.Slot])
			{
				UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
				RT->RenderTargetFormat = RTF_RGBA16f;
				RT->ClearColor = FLinearColor(0.f, 0.f, 1.f, 0.f);
				RT->bAutoGenerateMips = false;
				RT->AddressX = TA_Clamp;
				RT->AddressY = TA_Clamp;
				RT->InitAutoFormat(SimCells, SimCells);
				RT->UpdateResourceImmediate(true);
				SimNormals[S.Slot] = RT;
			}
			// (on a grid of the patch's half size, so two patches side by side meet edge to edge and never overlap)
			S.At = FVector(FMath::GridSnap(Best->X, Half), FMath::GridSnap(Best->Y, Half), Best->Z + 1.f);
			S.Fx = MakeLoop(FluidSys, S.At, 0.f, FVector::OneVector);
			if (UNiagaraComponent* Fx = S.Fx.Get())
			{
				Fx->SetVariableVec2(TEXT("WorldGridSize"), FVector2D(SimSize, SimSize));
				Fx->SetVariableInt(TEXT("ResolutionMaxAxis"), SimCells);
				Fx->SetVariableFloat(TEXT("BottomDepth"), -60.f);
				Fx->SetVariableTextureRenderTarget(TEXT("NormalRT"), SimNormals[S.Slot]);
				// (nothing of the system itself is drawn: the template's own water plane showed as a hard-edged blue square
				// on the river. The simulation runs on; what is seen of it is its normals in the water's material)
				Fx->SetRenderingEnabled(false);
				PlaceLegs(EyeAt);
				TArray<AActor*> Sources;
				for (AStaticMeshActor* Leg : Legs)
				{
					Sources.Add(Leg);
				}
				UNiagaraDIRigidMeshCollisionFunctionLibrary::SetSourceActors(Fx, TEXT("Collide_Meshes"), Sources);
				Fx->Activate(true);
				Sims.Add(S);
				++SimsMade;
				SimsMost = FMath::Max(SimsMost, Sims.Num());
			}
		}
	}
	PlaceLegs(EyeAt);
}

void UVLWaterGen2::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	FVector EyeAt, EyeFwd;
	float CosCone = -1.f;
	// (the systems are loaded once the level has run a moment, not at its first frame)
	if (!World || World->IsPaused() || DeltaTime <= 0.f || !World->HasBegunPlay() || World->GetTimeSeconds() < 1.5f || !Eye(EyeAt, EyeFwd, CosCone) || !Load())
	{
		return;
	}
	if (!bFallsFound)
	{
		FindFalls();
	}
	FallCheck -= DeltaTime;
	if (FallCheck <= 0.f)
	{
		FallCheck = 0.5f;
		TickFalls(EyeAt, EyeFwd, CosCone);
	}
	TickTroops(DeltaTime, EyeAt, EyeFwd, CosCone);
	TickSims(DeltaTime, EyeAt);
}
