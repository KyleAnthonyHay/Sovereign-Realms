// The shared Niagara library's player: pooled, culled by distance, capped. See VLFX.h.

#include "VLFX.h"
#include "SovereignRealms.h"
#include "VLDayNight.h"
#include "VLFirelight.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "Components/PointLightComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	TAutoConsoleVariable<int32> CVarFxEnable(TEXT("vl.FX.Enable"), 1, TEXT("0: no Niagara effects of the shared library (/Game/FX/vfx) at all"));
	TAutoConsoleVariable<float> CVarFxDistance(TEXT("vl.FX.Distance"), 1.f, TEXT("scales how far from the camera each effect of the shared library is still shown (1: as tuned)"));
	TAutoConsoleVariable<int32> CVarFxPerFrame(TEXT("vl.FX.PerFrame"), 12, TEXT("at most this many new one-shot effects a frame; the rest of that frame's are left out"));
	TAutoConsoleVariable<float> CVarFxCaps(TEXT("vl.FX.Caps"), 1.f, TEXT("scales how many of each effect may be alive at once (1: as tuned)"));
	// (2026-12-05: 16 of their own, however far; it was 8, taken out of the torches' 20, and none beyond 400 m of the camera:
	// from the overview a burning town lit nothing)
	TAutoConsoleVariable<int32> CVarFxFireLights(TEXT("vl.FX.FireLights"), 16, TEXT("how many fires, those nearest the camera (and in front of it) however far, light their surroundings (a point light each, no shadows); a budget of their own, not the torches'"));
	TAutoConsoleVariable<int32> CVarFxCull(TEXT("vl.Opt.FxCull"), 1, TEXT("1: pause looping Niagara components and skip one-shot bursts outside the camera view cone or beyond their reach; 0: off"));

	bool CameraViewCone(const UWorld* World, FVector& OutEye, FVector& OutFwd, float& OutCosCone, float& OutZoomReach)
	{
		const APlayerController* PC = World ? VLNet::LocalController(World) : nullptr;
		if (!PC && World)
		{
			PC = World->GetFirstPlayerController();
		}
		if (!PC)
		{
			OutZoomReach = 1.f;
			return false;
		}
		FRotator Rot;
		PC->GetPlayerViewPoint(OutEye, Rot);
		OutFwd = Rot.Vector();
		const float Fov = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 90.f;
		// generous horizontal-diagonal + 22 deg margin so effects wake well before entering screen edges
		const float HalfConeDeg = FMath::Clamp(Fov * 0.58f + 22.f, 22.f, 82.f);
		OutCosCone = FMath::Cos(FMath::DegreesToRadians(HalfConeDeg));
		const AVLKing* Hero = Cast<AVLKing>(PC->GetPawn());
		const bool bFirstPerson = Hero && Hero->IsFirstPersonView();
		OutZoomReach = bFirstPerson ? FMath::Clamp(70.f / FMath::Max(Fov, 8.f), 1.f, 3.0f) : 1.f;
		return true;
	}

	struct FVLFxKind
	{
		const TCHAR* Name;      // the asset, /Game/FX/vfx/<Name>
		bool bLoop;
		float Seconds;          // a burst: how long it is counted alive (its longest particle)
		float Reach;            // cm from the camera beyond which it is not shown
		int32 MaxLive;          // of this kind at once
		bool bThin;             // small and frequent: every second one is left out beyond half its reach
	};

	const FVLFxKind& KindOf(EVLFx Kind)
	{
		// (the reaches: the overview camera stands 60 to 250 m from what it looks at)
		static const FVLFxKind K[int32(EVLFx::Count)] = {
			{ TEXT("NS_Dust_Puff"), false, 1.3f, 22000.f, 28, true },
			{ TEXT("NS_Dust_Burst"), false, 2.9f, 45000.f, 24, false },
			{ TEXT("NS_Smoke_Column"), true, 4.5f, 45000.f, 28, false },
			{ TEXT("NS_Fire_Small"), true, 1.6f, 30000.f, 84, false },
			{ TEXT("NS_Fire_Medium"), true, 2.4f, 40000.f, 30, false },
			{ TEXT("NS_Embers"), true, 2.8f, 25000.f, 12, false },
			{ TEXT("NS_Impact_Wood"), false, 1.2f, 20000.f, 20, true },
			{ TEXT("NS_Impact_Stone"), false, 1.2f, 20000.f, 20, true },
			{ TEXT("NS_Impact_Dirt"), false, 1.3f, 26000.f, 12, false },
			{ TEXT("NS_Debris_Burst"), false, 2.2f, 40000.f, 10, false },
			{ TEXT("NS_Chimney_Smoke"), true, 5.0f, 30000.f, 24, false },
			{ TEXT("NS_Blaze_Embers"), true, 3.4f, 30000.f, 6, false },
		};
		return K[FMath::Clamp(int32(Kind), 0, int32(EVLFx::Count) - 1)];
	}
}

UVLFX* UVLFX::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLFX>() : nullptr;
}

bool UVLFX::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLFX::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Preload the shared Niagara library asynchronously at match start so the first stone impact/burst
	// never triggers a mid-battle FlushAsyncLoading stall.
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		if (bLooked[i])
		{
			continue;
		}
		const FString Name = KindOf(EVLFx(i)).Name;
		const FString Pkg = FString::Printf(TEXT("/Game/FX/vfx/%s"), *Name);
		if (FPackageName::DoesPackageExist(Pkg))
		{
			LoadPackageAsync(Pkg, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, i, Name](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type Result)
			{
				if (Result == EAsyncLoadingResult::Succeeded && Loaded && !Systems[i])
				{
					Systems[i] = FindObject<UNiagaraSystem>(Loaded, *Name);
					if (Systems[i])
					{
						bLooked[i] = true;
					}
				}
			}));
		}
	}
}

const TCHAR* UVLFX::NameOf(EVLFx Kind)
{
	return KindOf(Kind).Name;
}

bool UVLFX::IsLoop(EVLFx Kind)
{
	return KindOf(Kind).bLoop;
}

EVLFx UVLFX::KindByName(const FString& Name)
{
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		const FString Full = KindOf(EVLFx(i)).Name;
		if (Full.Equals(Name, ESearchCase::IgnoreCase) || Full.RightChop(3).Equals(Name, ESearchCase::IgnoreCase))
		{
			return EVLFx(i);
		}
	}
	return EVLFx::Count;
}

UNiagaraSystem* UVLFX::System(EVLFx Kind)
{
	const int32 i = int32(Kind);
	if (i < 0 || i >= int32(EVLFx::Count))
	{
		return nullptr;
	}
	if (!bLooked[i])
	{
		bLooked[i] = true;
		const FString Name = KindOf(Kind).Name;
		Systems[i] = LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/FX/vfx/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Systems[i])
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("fx: /Game/FX/vfx/%s is missing: that effect is not shown"), *Name);
		}
	}
	return Systems[i];
}

FVector UVLFX::ViewPoint() const
{
	const UWorld* World = GetWorld();
	if (const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
	{
		FVector Eye;
		FRotator Rot;
		PC->GetPlayerViewPoint(Eye, Rot);
		return Eye;
	}
	return FVector::ZeroVector;
}

int32 UVLFX::NumLiveBursts() const
{
	int32 N = 0;
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		N += LiveUntil[i].Num();
	}
	return N;
}

void UVLFX::RemoveLoopAtSwap(int32 Index)
{
	Loops.RemoveAtSwap(Index, EAllowShrinking::No);
	LoopKinds.RemoveAtSwap(Index, EAllowShrinking::No);
	LoopCulled.RemoveAtSwap(Index, EAllowShrinking::No);
}

void UVLFX::TickLoopCulling(float DeltaSeconds)
{
	LoopCullClock -= DeltaSeconds;
	if (LoopCullClock > 0.f || Loops.Num() == 0)
	{
		return;
	}
	LoopCullClock = 0.15f;
	const bool bCullOn = CVarFxCull.GetValueOnGameThread() != 0;
	FVector Eye = FVector::ZeroVector, Fwd = FVector::ForwardVector;
	float CosCone = -1.f, ZoomReach = 1.f;
	const bool bHasEye = bCullOn && CameraViewCone(GetWorld(), Eye, Fwd, CosCone, ZoomReach);
	const float DistScale = FMath::Max(CVarFxDistance.GetValueOnGameThread(), 0.f) * ZoomReach;
	constexpr double Pad = 1500.0;
	constexpr double PadSq = Pad * Pad;
	for (int32 i = 0; i < Loops.Num(); ++i)
	{
		UNiagaraComponent* C = Loops[i];
		if (!IsValid(C))
		{
			continue;
		}
		bool bWant = true;
		if (bHasEye)
		{
			const EVLFx Kind = EVLFx(LoopKinds[i]);
			const double Reach = double(KindOf(Kind).Reach * DistScale);
			const FVector To = C->GetComponentLocation() - Eye;
			const double DistSq = To.SizeSquared();
			if (DistSq > Reach * Reach)
			{
				bWant = false;
			}
			else if (DistSq > PadSq)
			{
				const double Dist = FMath::Sqrt(DistSq);
				bWant = FVector::DotProduct(To, Fwd) >= Dist * double(CosCone) - Pad;
			}
		}
		if (!bWant && !LoopCulled[i])
		{
			LoopCulled[i] = 1;
			C->SetPaused(true);
			C->SetComponentTickEnabled(false);
			C->SetVisibility(false, false);
		}
		else if (bWant && LoopCulled[i])
		{
			LoopCulled[i] = 0;
			C->SetVisibility(true, false);
			C->SetComponentTickEnabled(true);
			C->SetPaused(false);
		}
	}
}

void UVLFX::Tick(float DeltaSeconds)
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		LiveUntil[i].RemoveAllSwap([Now](double T) { return T <= Now; }, EAllowShrinking::No);
	}
	for (int32 i = Loops.Num() - 1; i >= 0; --i)
	{
		if (!IsValid(Loops[i]))
		{
			RemoveLoopAtSwap(i);
		}
	}
	TickLoopCulling(DeltaSeconds);
	TickFireLights(DeltaSeconds);
}

// ------------------------------------------------------------------------------------------------ a fire's light

int32 UVLFX::AddFireLight(const FVector& At, float Size)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return 0;
	}
	FFireLight& L = FireLights.AddDefaulted_GetRef();
	L.Handle = NextFireHandle++;
	L.At = At;
	L.Size = FMath::Clamp(Size, 0.2f, 2.5f);
	L.Seed = FMath::FRand() * 60.f;
	FireSort = 0.f;
	return L.Handle;
}

void UVLFX::DriveFireLight(int32 Handle, const FVector& At, float Size)
{
	if (FFireLight* L = Handle ? FireLights.FindByPredicate([&](const FFireLight& X) { return X.Handle == Handle; }) : nullptr)
	{
		L->At = At;
		L->Size = FMath::Clamp(Size, 0.2f, 3.5f);
		L->bFluid = true;
	}
}

void UVLFX::RemoveFireLight(int32& Handle)
{
	if (FFireLight* L = Handle ? FireLights.FindByPredicate([&](const FFireLight& X) { return X.Handle == Handle; }) : nullptr)
	{
		L->bWanted = false;
	}
	Handle = 0;
}

int32 UVLFX::NumFireLightsOn(const UWorld* World)
{
	const UVLFX* Fx = World ? World->GetSubsystem<UVLFX>() : nullptr;
	return Fx ? Fx->FireLightsOn : 0;
}

UPointLightComponent* UVLFX::TakeLamp()
{
	while (FreeLamps.Num() > 0)
	{
		if (UPointLightComponent* Lamp = FreeLamps.Pop(EAllowShrinking::No))
		{
			return Lamp;
		}
	}
	UWorld* World = GetWorld();
	if (!LampHolder)
	{
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags = RF_Transient;
		LampHolder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
		if (!LampHolder)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(LampHolder, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Movable);
		LampHolder->SetRootComponent(Root);
		Root->RegisterComponent();
	}
	UPointLightComponent* Lamp = NewObject<UPointLightComponent>(LampHolder);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetupAttachment(LampHolder->GetRootComponent());
	Lamp->SetUsingAbsoluteLocation(true);
	// (one family with the torches' light: VLFirelight.h)
	VLFireLampInit(Lamp, 40.f);
	Lamp->SetVisibility(false);
	Lamp->RegisterComponent();
	return Lamp;
}

void UVLFX::TickFireLights(float DeltaSeconds)
{
	if (FireLights.Num() == 0)
	{
		FireLightsOn = 0;
		FireHaze.Frame(GetWorld(), TConstArrayView<FVector4f>(), FLinearColor::Black, 0.f);
		return;
	}
	const UWorld* World = GetWorld();
	// ---- five times a second: the nearest to the camera shine
	FireSort -= DeltaSeconds;
	if (FireSort <= 0.f)
	{
		FireSort = 0.2f;
		const FVector Eye = ViewPoint();
		FVector Fwd = FVector::ForwardVector;
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			FVector At;
			FRotator Rot;
			PC->GetPlayerViewPoint(At, Rot);
			Fwd = Rot.Vector();
		}
		// (no distance limit: the overview stands 680 m and more from the ground, and a fire is seen from there)
		TArray<TPair<float, int32>, TInlineAllocator<32>> Order;
		for (int32 i = 0; i < FireLights.Num(); ++i)
		{
			FireLights[i].bAllowed = false;
			const float DistSq = float(FVector::DistSquared(Eye, FireLights[i].At));
			if (FireLights[i].bWanted)
			{
				// (a big fire counts as nearer than a small one at the same distance; one the camera looks at as much
				// nearer than one beside or behind it: the overview stands far back, and what is under it is not what is seen)
				const float Facing = float(FVector::DotProduct((FireLights[i].At - Eye).GetSafeNormal(), Fwd));
				Order.Emplace(DistSq / FMath::Square(FireLights[i].Size) * FMath::Square(1.25f - Facing), i);
			}
		}
		Order.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
		const int32 Max = CVarFxEnable.GetValueOnGameThread() != 0 ? FMath::Clamp(CVarFxFireLights.GetValueOnGameThread(), 0, 64) : 0;
		for (int32 k = 0; k < FMath::Min(Max, Order.Num()); ++k)
		{
			FireLights[Order[k].Value].bAllowed = true;
		}
	}
	// ---- each: eased up and down, flickering, stronger and wider in the dark
	// (2026-12-04, one family with the torches', VLFirelight.h: the inverse-square falloff, 450 candelas for a fire of
	// size 1 (it hangs high over the roof: the ground is 6 to 10 m from it), the torches' amber a shade deeper. It was
	// 7 with the exponent falloff, an even orange wash 21 m wide. FireTemp > 0: a black body's colour instead.)
	// (2026-12-07, the golden hour's colour, VLFirelight.h: 1 / 0.26 / 0.06 from 1 / 0.12 / 0.012, still a shade deeper
	// than a torch's; 300 candelas from 450, since the golden light carries more green: the pool is as bright as it was)
	const UVLDayNight* DN = UVLDayNight::Get(this);
	const float Night = DN ? DN->Night() : 0.f;
	const float Strength = VLDNTune(TEXT("FireLight"), 300.f) * FMath::Lerp(VLDNTune(TEXT("FireLightDay"), 0.12f), 1.f, Night);
	const float Kelvin = VLDNTune(TEXT("FireTemp"), 0.f), Flicker = VLDNTune(TEXT("FireFlicker"), 0.26f), Wander = VLDNTune(TEXT("FireWander"), 14.f);
	const bool bInvSq = VLDNTune(TEXT("TorchInvSq"), 1.f) > 0.5f;
	const float HazeSize = VLDNTune(TEXT("FireHaze"), 600.f);
	TArray<FVector4f, TInlineAllocator<16>> Haze;
	const float Radius = VLDNTune(TEXT("FireLightRadius"), 2100.f) * FMath::Lerp(0.6f, 1.f, Night);
	const float Falloff = VLDNTune(TEXT("FireLightFalloff"), 2.0f);
	const float Clock = float(World->GetTimeSeconds());
	int32 On = 0;
	for (int32 i = FireLights.Num() - 1; i >= 0; --i)
	{
		FFireLight& L = FireLights[i];
		L.Level = FMath::FInterpConstantTo(L.Level, (L.bWanted && L.bAllowed) ? 1.f : 0.f, DeltaSeconds, 1.f / 0.5f);
		UPointLightComponent* Lamp = L.Lamp.Get();
		if (L.Level <= 0.f)
		{
			if (Lamp)
			{
				Lamp->SetVisibility(false);
				FreeLamps.Add(Lamp);
				L.Lamp = nullptr;
			}
			if (!L.bWanted)
			{
				FireLights.RemoveAtSwap(i, EAllowShrinking::No);
			}
			continue;
		}
		if (!Lamp)
		{
			Lamp = TakeLamp();
			if (!Lamp)
			{
				continue;
			}
			L.Lamp = Lamp;
			Lamp->SetWorldLocation(L.At);
			Lamp->SetAttenuationRadius(Radius * FMath::Sqrt(L.Size));
			Lamp->SetLightFalloffExponent(Falloff);
			Lamp->SetVisibility(true);
		}
		// a big fire's light breathes more than a torch's and slower to the eye (VLFireFlicker, its own seed); as it
		// dips it goes a little redder, and it shifts a hand's width with the flames
		const float Flick = VLFireFlicker(Clock * 0.8f, FMath::Frac(L.Seed * 0.0167f));
		const float F = 1.f + Flicker * Flick;
		// (a fluid fire's light: the golden-hour sun's hue, a little stronger; a battle fire warms what is round it, it
		// does not dye it red)
		Lamp->SetIntensity(Strength * (L.bFluid ? VLDNTune(TEXT("FluidFireLight"), 1.35f) : 1.f) * FMath::Sqrt(L.Size) * L.Level * F);
		VLFireLampLook(Lamp, bInvSq, Kelvin > 0.f ? Kelvin + 130.f * Flick : 0.f, L.bFluid ? VLFireColor(VLDNTune(TEXT("FluidFireG"), 0.66f), VLDNTune(TEXT("FluidFireB"), 0.36f), Flick * 0.5f)
			: VLFireColor(VLDNTune(TEXT("FireG"), 0.26f), VLDNTune(TEXT("FireB"), 0.06f), Flick));
		const float WantRadius = Radius * FMath::Sqrt(L.Size);
		if (!FMath::IsNearlyEqual(Lamp->AttenuationRadius, WantRadius, 0.5f))
		{
			Lamp->SetAttenuationRadius(WantRadius);
		}
		if (!FMath::IsNearlyEqual(Lamp->LightFalloffExponent, Falloff, 0.01f))
		{
			Lamp->SetLightFalloffExponent(Falloff);
		}
		Lamp->SetWorldLocation(L.At + VLFireWander(Clock, FMath::Frac(L.Seed * 0.0311f)) * Wander * FMath::Sqrt(L.Size));
		// (a very faint warm haze in the smoke over it, at night only)
		if (HazeSize > 0.f && Night > 0.05f)
		{
			Haze.Add(FVector4f(float(L.At.X), float(L.At.Y), float(L.At.Z) + 120.f * L.Size, HazeSize * FMath::Sqrt(L.Size) * L.Level * Night * (1.f + 0.3f * Flicker * Flick)));
		}
		++On;
	}
	FireHaze.Frame(GetWorld(), Haze, FLinearColor(1.f, VLDNTune(TEXT("FireHazeG"), 0.50f), VLDNTune(TEXT("FireHazeB"), 0.20f)), VLDNTune(TEXT("FireHazeGlow"), 0.07f));
	FireLightsOn = On;
}

bool UVLFX::Play(const UObject* WorldContext, EVLFx Kind, const FVector& At, const FRotator& Rotation, float Scale)
{
	UVLFX* Fx = Get(WorldContext);
	return Fx && Fx->Burst(Kind, At, Rotation, Scale);
}

bool UVLFX::Burst(EVLFx Kind, const FVector& At, const FRotator& Rotation, float Scale, const FLinearColor* Tint, const FLinearColor* Tint2)
{
	UWorld* World = GetWorld();
	const int32 i = int32(Kind);
	if (!World || i < 0 || i >= int32(EVLFx::Count) || CVarFxEnable.GetValueOnGameThread() == 0 || World->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}
	const FVLFxKind& K = KindOf(Kind);
	UNiagaraSystem* Sys = System(Kind);
	if (!Sys)
	{
		return false;
	}
	// by distance, view cone, cap of its kind, and this frame's budget (scaled by zoom reach when aiming bow/spyglass)
	FVector Eye = FVector::ZeroVector, Fwd = FVector::ForwardVector;
	float CosCone = -1.f, ZoomReach = 1.f;
	const bool bHasEye = CameraViewCone(World, Eye, Fwd, CosCone, ZoomReach);
	const float Reach = K.Reach * FMath::Max(CVarFxDistance.GetValueOnGameThread(), 0.f) * ZoomReach;
	const FVector To = At - Eye;
	const float Far = bHasEye ? float(To.Size()) : ViewDistance(At);
	bool bShow = Far <= Reach;
	if (bShow && bHasEye && CVarFxCull.GetValueOnGameThread() != 0 && Far > 1500.f)
	{
		bShow = FVector::DotProduct(To, Fwd) >= double(Far) * double(CosCone) - 1200.0;
	}
	if (bShow && K.bThin && Far > Reach * 0.5f)
	{
		bShow = (++Alternate[i] & 1) != 0;
	}
	const double Now = World->GetTimeSeconds();
	LiveUntil[i].RemoveAllSwap([Now](double T) { return T <= Now; }, EAllowShrinking::No);
	bShow = bShow && LiveUntil[i].Num() < FMath::Max(1, FMath::RoundToInt(K.MaxLive * CVarFxCaps.GetValueOnGameThread()));
	if (bShow)
	{
		if (BudgetFrame != GFrameCounter)
		{
			BudgetFrame = GFrameCounter;
			BudgetUsed = 0;
		}
		bShow = BudgetUsed < CVarFxPerFrame.GetValueOnGameThread();
	}
	if (!bShow)
	{
		++LeftOut[i];
		return false;
	}
	UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, At, Rotation, FVector(Scale), true, true, ENCPoolMethod::AutoRelease, true);
	if (!C)
	{
		++LeftOut[i];
		return false;
	}
	C->SetVariableFloat(TEXT("Scale"), Scale);       // (User.Scale, where a system has it)
	if (Tint)
	{
		C->SetVariableLinearColor(TEXT("Tint"), *Tint);
	}
	if (Tint2)
	{
		C->SetVariableLinearColor(TEXT("Tint2"), *Tint2);
	}
	++BudgetUsed;
	++Shown[i];
	LiveUntil[i].Add(Now + K.Seconds);
	return true;
}

UNiagaraComponent* UVLFX::StartLoop(EVLFx Kind, const FVector& At, float Scale, const FRotator& Rotation)
{
	UWorld* World = GetWorld();
	const int32 i = int32(Kind);
	if (!World || i < 0 || i >= int32(EVLFx::Count) || CVarFxEnable.GetValueOnGameThread() == 0 || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	UNiagaraSystem* Sys = System(Kind);
	if (!Sys)
	{
		return nullptr;
	}
	int32 Live = 0;
	for (const TObjectPtr<UNiagaraComponent>& C : Loops)
	{
		Live += (IsValid(C) && C->GetAsset() == Sys) ? 1 : 0;
	}
	if (Live >= FMath::Max(1, FMath::RoundToInt(KindOf(Kind).MaxLive * CVarFxCaps.GetValueOnGameThread())))
	{
		++LeftOut[i];
		return nullptr;
	}
	UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, At, Rotation, FVector(Scale), false, true, ENCPoolMethod::ManualRelease, false);
	if (C)
	{
		C->SetVariableFloat(TEXT("Scale"), Scale);
		C->SetVisibility(true, false);
		C->SetComponentTickEnabled(true);
		C->SetPaused(false);
		Loops.Add(C);
		LoopKinds.Add(uint8(Kind));
		LoopCulled.Add(0);
		++Shown[i];
	}
	return C;
}

void UVLFX::StopLoop(UNiagaraComponent*& Loop)
{
	if (UNiagaraComponent* C = Loop)
	{
		const int32 Idx = Loops.IndexOfByKey(C);
		if (Idx != INDEX_NONE)
		{
			RemoveLoopAtSwap(Idx);
		}
		if (IsValid(C))
		{
			// Restore active state before returning to the pool so pooled reuse never inherits a culled/paused state.
			C->SetVisibility(true, false);
			C->SetComponentTickEnabled(true);
			C->SetPaused(false);
			C->ReleaseToPool();         // (still running: it stops spawning, and goes back when its last particle is gone)
		}
	}
	Loop = nullptr;
}

void UVLFX::LogStats() const
{
	UE_LOG(LogSovereignRealms, Log, TEXT("fx: %d burst(s) alive, %d loop(s) running, %d fire light(s) on of %d fire(s) (at most %d)"), NumLiveBursts(), Loops.Num(), FireLightsOn, FireLights.Num(),
		CVarFxFireLights.GetValueOnGameThread());
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		const FVLFxKind& K = KindOf(EVLFx(i));
		int32 Live = LiveUntil[i].Num();
		if (K.bLoop)
		{
			for (const TObjectPtr<UNiagaraComponent>& C : Loops)
			{
				Live += (IsValid(C) && C->GetAsset() == Systems[i]) ? 1 : 0;
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("fx:   %-16s %s alive %d of %d, shown %d, left out %d%s"), K.Name, K.bLoop ? TEXT("loop ") : TEXT("burst"), Live, K.MaxLive, Shown[i], LeftOut[i],
			(bLooked[i] && !Systems[i]) ? TEXT("  (ASSET MISSING)") : TEXT(""));
	}
}
