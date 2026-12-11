// FluidNinja LIVE-2's simulations in the game: the template level's containers as a pool (VLNinja.h; Docs/UE59/FLUIDNINJA.md).
#include "VLNinja.h"
#include "EventManager.h"
#include "EventsData.h"
#include "PBDRigidsSolver.h"
#include "Chaos/Framework/PhysicsProxyBase.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDayNight.h"
#include "VLFX.h"
#include "VLFog.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLMaps.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "VLTroopShip.h"
#include "VLWaterGen2.h"
#include "VLWaterLook.h"

#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelFunctionLibrary.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraDataInterfaceTexture.h"
#include "TextureResource.h"

namespace
{
	TAutoConsoleVariable<int32> CVarOn(TEXT("vl.Ninja.Enable"), 1, TEXT("1: FluidNinja's simulations on the second-generation maps (UVLNinja: impact dust, building fire and smoke, collapse dust). 0: none, the sprite effects only (at once: what runs is put away)"));
	TAutoConsoleVariable<int32> CVarAnyMap(TEXT("vl.Ninja.AnyMap"), 0, TEXT("TESTS ONLY. 1: FluidNinja's simulations on a map that is not second-generation too (to try the boats' water where there are boats: no second-generation map has a harbour yet). The old maps' water cannot show a simulation: `vl.Ninja probe` says what it holds"));
	TAutoConsoleVariable<float> CVarSims(TEXT("vl.Ninja.Sims"), 1.f, TEXT("scales how many simulations may run at once (1: the settings' MaxSims / MaxSimsOnFoot; 0: none)"));
	TAutoConsoleVariable<float> CVarDistance(TEXT("vl.Ninja.Distance"), 1.f, TEXT("scales how far from the camera a simulation is still started (1: the settings' Distance)"));
	TAutoConsoleVariable<float> CVarDustSize(TEXT("vl.Ninja.Dust.Size"), 1.f, TEXT("scales the size of a catapult stone's dust burst"));
	TAutoConsoleVariable<float> CVarDustIntensity(TEXT("vl.Ninja.Dust.Intensity"), 1.f, TEXT("scales how much dust a catapult's stone throws up"));
	TAutoConsoleVariable<float> CVarDustSeconds(TEXT("vl.Ninja.Dust.Seconds"), 1.f, TEXT("scales how long a stone's dust is simulated"));
	TAutoConsoleVariable<float> CVarDustVariation(TEXT("vl.Ninja.Dust.Variation"), 1.f, TEXT("scales how much one burst differs from the next (0: all alike)"));
	TAutoConsoleVariable<int32> CVarWater(TEXT("vl.Ninja.Water"), 1, TEXT("1: FluidNinja's water round wading troops and boats near the camera, and the mist of a great fall (the second-generation maps). 0: none: the particle ripples and wakes only"));
	TAutoConsoleVariable<float> CVarWaterStrength(TEXT("vl.Ninja.Water.Strength"), 1.f, TEXT("scales how strongly a water simulation shows in the water (its foam, the tilt of the surface)"));
	TAutoConsoleVariable<int32> CVarSrcHide(TEXT("vl.Ninja.SrcHide"), 3, TEXT("how a particle source's own sprites (the product's demo aid) are kept out of sight: 0 they are shown, 1 the component draws nothing (SetRenderingEnabled), 2 the component is invisible, 3 its sprites are of size 0 where the source has that parameter, else as 1"));
	TAutoConsoleVariable<float> CVarNightDim(TEXT("vl.Ninja.NightDim"), 0.72f, TEXT("how much of its brightness dust and smoke lose at night (their materials are unlit); 0: none"));
	TAutoConsoleVariable<int32> CVarDemoPoints(TEXT("vl.Ninja.Demo.Points"), 0, TEXT("(the DemoWaterMaps: Baal-Perazim) 1: the game also writes each wader's legs to the demo's water as points (the product finds them by overlap too); 0: the product's overlap alone, as in its demo"));
	TAutoConsoleVariable<int32> CVarViewCull(TEXT("vl.Ninja.ViewCull"), 1, TEXT("1: pause running FluidNinja containers while outside the camera view cone (resuming seamlessly without reinit when looked at); 0: off"));

	const TCHAR* TemplateLevel = TEXT("/Game/FX/ninja/L_NinjaSetups");
	// (the one asset of the product named here: the channel its simulations read points from. The template level's
	// sources refer to it, so it is cooked with them)
	const TCHAR* ChannelAsset = TEXT("/Game/FluidNinjaLive/Core/DataChannels/NinjaDataChannel1_Global.NinjaDataChannel1_Global");
	constexpr float ParkZ = -30000.f;           // cm: where the template level stands, under every map
	constexpr float FadeSeconds = 3.f;          // a container's last seconds: its fluid is made to thin out, so that nothing pops off when it is put away
	constexpr double FadeAccumulation = 0.9;    // ... by this DensityAccumulation (the product's persistence: under 1 the fluid is gone in a second or two)

	const TCHAR* SimNames[int32(EVLNinjaSim::Count)] = { TEXT("Fire"), TEXT("Smoke"), TEXT("Dust"), TEXT("GroundDust"), TEXT("Water"), TEXT("FallFace"), TEXT("FallPool"), TEXT("Blaze"), TEXT("Sea"), TEXT("Wade"), TEXT("WadeArea") };
	const TCHAR* SrcNames[int32(EVLNinjaSrc::Count)] = { TEXT("Fire"), TEXT("Smoke"), TEXT("Burst"), TEXT("Puff") };
	const TCHAR* SurfaceNames[int32(EVLNinjaSurface::Count)] = { TEXT("Dirt"), TEXT("Grass"), TEXT("Sand"), TEXT("Stone"), TEXT("Wood"), TEXT("Thatch") };

	template <typename TEnum>
	TEnum ByName(const FString& Word, const TCHAR* const* Names, TEnum Count)
	{
		for (int32 i = 0; i < int32(Count); ++i)
		{
			if (Word.Equals(Names[i], ESearchCase::IgnoreCase))
			{
				return TEnum(i);
			}
		}
		return Count;
	}

	/** A NinjaLive actor's simulation component: the Blueprint's NinjaLiveComponent, a Niagara component. */
	UNiagaraComponent* NinjaComponent(const AActor* Actor)
	{
		TInlineComponentArray<UNiagaraComponent*> Comps(Actor);
		for (UNiagaraComponent* C : Comps)
		{
			if (C && C->GetClass()->GetName().StartsWith(TEXT("NinjaLiveComponent")))
			{
				return C;
			}
		}
		return nullptr;
	}

	bool ReadVector(const UObject* Object, const TCHAR* Name, FVector& Out)
	{
		const FStructProperty* P = Object ? CastField<FStructProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		if (P && P->Struct == TBaseStructure<FVector>::Get())
		{
			Out = *P->ContainerPtrToValuePtr<FVector>(Object);
			return true;
		}
		return false;
	}

	bool ReadNumber(const UObject* Object, const TCHAR* Name, double& Out)
	{
		const FNumericProperty* P = Object ? CastField<FNumericProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		if (P && P->IsFloatingPoint())
		{
			Out = P->GetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Object));
			return true;
		}
		return false;
	}

	void WriteNumber(UObject* Object, const TCHAR* Name, double Value)
	{
		const FNumericProperty* P = Object ? CastField<FNumericProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		if (P && P->IsFloatingPoint())
		{
			P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Object), Value);
		}
	}

	bool ReadBool(const UObject* Object, const TCHAR* Name, bool bDefault)
	{
		const FBoolProperty* P = Object ? CastField<FBoolProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		return P ? P->GetPropertyValue_InContainer(Object) : bDefault;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdNinja(TEXT("vl.Ninja"),
		TEXT("vl.Ninja: what is loaded and running. vl.Ninja show <Fire|Smoke|Dust|GroundDust> X Y Z [seconds] | burst X Y Z [size] [amount] [up share] | src <Fire|Smoke|Burst|Puff> X Y Z [seconds] [scale] [amount] | srcset <source> <UserParameter> <value> | impact X Y Z [Dirt|Grass|Sand|Stone|Wood|Thatch] [big] | fire X Y Z | fireball X Y Z [big] | firedust X Y Z [big] | collapse X Y Z [surface] | probe (each running simulation's density, read back) | call <template> <Function> | set <kind> <Property> <value> | clear"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLNinja* N = UVLNinja::Get(World);
			if (!N)
			{
				return;
			}
			auto At = [&Args](int32 i) { return FVector(FCString::Atof(*Args[i]), FCString::Atof(*Args[i + 1]), FCString::Atof(*Args[i + 2])); };
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (Verb == TEXT("show") && Args.Num() >= 5)
			{
				// (any template of the level by its name, VLNinja.<Name>: a kind the game uses or one being tried out)
				const int32 H = N->ShowNamed(FName(*Args[1]), At(2), Args.Num() > 5 ? FCString::Atof(*Args[5]) : 8.f);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: show %s -> handle %d"), *Args[1], H);
			}
			else if (Verb == TEXT("src") && Args.Num() >= 5)
			{
				const EVLNinjaSrc Kind = ByName(Args[1], SrcNames, EVLNinjaSrc::Count);
				const UNiagaraComponent* C = Kind != EVLNinjaSrc::Count ? N->Source(Kind, At(2), Args.Num() > 5 ? FCString::Atof(*Args[5]) : 0.f, Args.Num() > 6 ? FCString::Atof(*Args[6]) : 1.f, Args.Num() > 7 ? FCString::Atof(*Args[7]) : 1.f) : nullptr;
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: source %s -> %s"), *Args[1], C ? TEXT("playing") : TEXT("NOT played"));
			}
			else if (Verb == TEXT("burst") && Args.Num() >= 4)
			{
				N->Burst(At(1), FVector::UpVector, Args.Num() > 4 ? FCString::Atof(*Args[4]) : 1.f, Args.Num() > 5 ? FCString::Atof(*Args[5]) : 1.f, Args.Num() > 6 ? FCString::Atof(*Args[6]) : 0.3f);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: burst"));
			}
			else if (Verb == TEXT("wwsys") && Args.Num() >= 2)
			{
				// (tests) the whitewater system by its path, for the demo water's next wake
				N->WhitewaterSystem = LoadObject<UNiagaraSystem>(nullptr, *Args[1]);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: whitewater system %s"), N->WhitewaterSystem ? *N->WhitewaterSystem->GetPathName() : TEXT("NOT found"));
			}
			else if (Verb == TEXT("wwset") && Args.Num() >= 3)
			{
				N->WhitewaterValues.Add(FName(*Args[1]), FCString::Atof(*Args[2]));
				const int32 Count = N->SetSetupFxParameter(FName(TEXT("WadeArea")), FName(*Args[1]), FCString::Atof(*Args[2]), FName(TEXT("VLWhitewater")));
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: whitewater %s = %s (%d now)"), *Args[1], *Args[2], Count);
			}
			else if (Verb == TEXT("fxmat") && Args.Num() >= 4)
			{
				UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *Args[3]);
				const int32 Count = M ? N->SetSetupFxMaterial(FName(*Args[1]), FName(*Args[2]), M) : 0;
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: fxmat %s %s = %s on %d"), *Args[1], *Args[2], M ? *M->GetName() : TEXT("NOT found"), Count);
			}
			else if (Verb == TEXT("fxset") && Args.Num() >= 4)
			{
				// (the Niagara systems a setup of the product carries with it, e.g. the demo water's splash: a float user parameter)
				const int32 Count = N->SetSetupFxParameter(FName(*Args[1]), FName(*Args[2]), FCString::Atof(*Args[3]));
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: fxset %s %s = %s on %d system(s)"), *Args[1], *Args[2], *Args[3], Count);
			}
			else if (Verb == TEXT("srcset") && Args.Num() >= 4)
			{
				const EVLNinjaSrc Kind = ByName(Args[1], SrcNames, EVLNinjaSrc::Count);
				N->SetSourceParameter(Kind, FName(*Args[2]), FCString::Atof(*Args[3]));
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: source %s's %s = %s from now on"), *Args[1], *Args[2], *Args[3]);
			}
			else if (Verb == TEXT("impact") && Args.Num() >= 4)
			{
				const EVLNinjaSurface Surface = Args.Num() > 4 ? ByName(Args[4], SurfaceNames, EVLNinjaSurface::Count) : EVLNinjaSurface::Dirt;
				const bool bShown = N->Impact(At(1), FVector::UpVector, Surface == EVLNinjaSurface::Count ? EVLNinjaSurface::Dirt : Surface, Args.Num() > 5 ? FCString::Atof(*Args[5]) : 1.f);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: impact -> %s"), bShown ? TEXT("shown") : TEXT("NOT shown"));
			}
			else if (Verb == TEXT("set") && Args.Num() >= 4)
			{
				FString Value = Args[3];
				for (int32 i = 4; i < Args.Num(); ++i)
				{
					Value += TEXT(" ") + Args[i];
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: set %s.%s = %s on %d container(s)"), *Args[1], *Args[2], *Value, N->SetProperty(FName(*Args[1]), Args[2], Value));
			}
			else if (Verb == TEXT("probe"))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja probe:%s"), *N->Probe());
			}
			else if (Verb == TEXT("call") && Args.Num() >= 3)
			{
				// (one of the NinjaLiveComponent Blueprint's own functions without arguments, on that template's containers
				// that run: RePlay, Shutdown, "Restart Sim" (underscores for spaces); reinit: Niagara's ReinitializeSystem)
				const FString Function = Args[2].Replace(TEXT("_"), TEXT(" "));
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: %s on %d running container(s) of %s"), *Function, N->CallOnRunning(FName(*Args[1]), Function), *Args[1]);
			}
			else if (Verb == TEXT("firedust") && Args.Num() >= 4)
			{
				const bool bShown = N->FireDust(At(1), FVector::UpVector, Args.Num() > 4 ? FCString::Atof(*Args[4]) : 1.f);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: fire dust -> %s"), bShown ? TEXT("shown") : TEXT("NOT shown"));
			}
			else if (Verb == TEXT("fireball") && Args.Num() >= 4)
			{
				N->Fireball(At(1), Args.Num() > 4 ? FCString::Atof(*Args[4]) : 1.f);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: fireball"));
			}
			else if (Verb == TEXT("collapse") && Args.Num() >= 4)
			{
				// (the dust of a building 10 x 12 m and 9 m tall falling there)
				const EVLNinjaSurface Surface = Args.Num() > 4 ? ByName(Args[4], SurfaceNames, EVLNinjaSurface::Count) : EVLNinjaSurface::Stone;
				const bool bShown = N->Collapse(At(1), FVector2D(500.f, 600.f), 900.f, 0.f, Surface == EVLNinjaSurface::Count ? EVLNinjaSurface::Stone : Surface);
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: collapse -> %s"), bShown ? TEXT("shown") : TEXT("NOT shown"));
			}
			else if (Verb == TEXT("fire") && Args.Num() >= 4)
			{
				// (a test fire: it burns for the seconds given, default 20)
				static int32 TestFire = 0;
				N->StopFire(TestFire);
				TestFire = N->StartFire(At(1), 1.f, Args.Num() < 6 || Args[5] != TEXT("smoke"));
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: fire -> %d (vl.Ninja fire 0 0 0 stops it: a new one replaces the last)"), TestFire);
			}
			else if (Verb == TEXT("clear"))
			{
				for (int32 H = 1; H < 100000; ++H)
				{
					N->Keep(H, 0.f);
					if (N->NumRunning() == 0)
					{
						break;
					}
				}
			}
			else
			{
				N->LogStats();
			}
		}));
}

UVLNinjaSettings::UVLNinjaSettings()
{
	Surfaces.SetNum(int32(EVLNinjaSurface::Count));
	auto Set = [this](EVLNinjaSurface S, const FLinearColor& Dense, const FLinearColor& Thin, float Amount, float Linger)
	{
		FVLNinjaDust& D = Surfaces[int32(S)];
		D.Dense = Dense;
		D.Thin = Thin;
		D.Amount = Amount;
		D.Linger = Linger;
	};
	// dry brown earth; the same, a little darker and less of it, under grass; pale, fine and long in the air off a beach;
	// grey, heavy and quick to settle off masonry; pale tan off timber; straw off a thatched roof
	Set(EVLNinjaSurface::Dirt, FLinearColor(0.34f, 0.26f, 0.17f), FLinearColor(0.52f, 0.44f, 0.33f), 1.f, 1.f);
	Set(EVLNinjaSurface::Grass, FLinearColor(0.27f, 0.23f, 0.14f), FLinearColor(0.44f, 0.40f, 0.29f), 0.75f, 0.85f);
	Set(EVLNinjaSurface::Sand, FLinearColor(0.62f, 0.54f, 0.38f), FLinearColor(0.78f, 0.72f, 0.58f), 1.1f, 1.3f);
	Set(EVLNinjaSurface::Stone, FLinearColor(0.36f, 0.36f, 0.35f), FLinearColor(0.60f, 0.60f, 0.58f), 1.2f, 0.9f);
	Set(EVLNinjaSurface::Wood, FLinearColor(0.38f, 0.29f, 0.20f), FLinearColor(0.58f, 0.50f, 0.40f), 0.9f, 1.f);
	Set(EVLNinjaSurface::Thatch, FLinearColor(0.50f, 0.42f, 0.20f), FLinearColor(0.68f, 0.61f, 0.38f), 0.9f, 1.15f);
}

const TCHAR* UVLNinja::NameOf(EVLNinjaSim Kind)
{
	return SimNames[FMath::Clamp(int32(Kind), 0, int32(EVLNinjaSim::Count) - 1)];
}

const TCHAR* UVLNinja::NameOf(EVLNinjaSrc Kind)
{
	return SrcNames[FMath::Clamp(int32(Kind), 0, int32(EVLNinjaSrc::Count) - 1)];
}

const TCHAR* UVLNinja::NameOf(EVLNinjaSurface Surface)
{
	return SurfaceNames[FMath::Clamp(int32(Surface), 0, int32(EVLNinjaSurface::Count) - 1)];
}

UVLNinja* UVLNinja::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLNinja>() : nullptr;
}

bool UVLNinja::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLNinja::Deinitialize()
{
	FWorldDelegates::OnWorldTickStart.Remove(TickStartHandle);
	Bursts.Reset();
	Sims.Reset();
	Loops.Reset();
	Streaming = nullptr;
	bReady = false;
	Super::Deinitialize();
}

bool UVLNinja::Eye(FVector& Out, bool& bOutOnFoot) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager)
	{
		return false;
	}
	Out = PC->PlayerCameraManager->GetCameraLocation();
	// (on foot: the played hero's own camera or his first-person view; command mode and no hero: the overhead view)
	const AVLKing* Hero = Cast<AVLKing>(PC->GetPawn());
	bOutOnFoot = Hero && Hero->IsHeroMode() && !Hero->IsCommandMode();
	return true;
}

bool UVLNinja::EyeCone(FVector& Out, FVector& OutFwd, float& OutCosCone, bool& bOutOnFoot) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? VLNet::LocalController(World) : nullptr;
	if (!PC && World)
	{
		PC = World->GetFirstPlayerController();
	}
	if (!PC || !PC->PlayerCameraManager)
	{
		return false;
	}
	Out = PC->PlayerCameraManager->GetCameraLocation();
	OutFwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
	const float Fov = PC->PlayerCameraManager->GetFOVAngle();
	OutCosCone = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Fov * 0.58f + 22.f, 24.f, 82.f)));
	const AVLKing* Hero = Cast<AVLKing>(PC->GetPawn());
	bOutOnFoot = Hero && Hero->IsHeroMode() && !Hero->IsCommandMode();
	return true;
}

void UVLNinja::CacheCompProps(const UClass* CompClass) const
{
	if (!CompClass || CompClass == CachedCompClass)
	{
		return;
	}
	CachedCompClass = CompClass;
	PropRTVelDen = CastField<FObjectProperty>(CompClass->FindPropertyByName(TEXT("RT_VelocityDensity")));
	PropRTPainter = CastField<FObjectProperty>(CompClass->FindPropertyByName(TEXT("RT_Painter")));
	PropRTPressure = CastField<FObjectProperty>(CompClass->FindPropertyByName(TEXT("RT_PressureDivergence")));
	PropOutputMat = CastField<FObjectProperty>(CompClass->FindPropertyByName(TEXT("MI_Output")));
	const FStructProperty* SimPosP = CastField<FStructProperty>(CompClass->FindPropertyByName(TEXT("SimulationPosition")));
	PropSimPos = (SimPosP && SimPosP->Struct == TBaseStructure<FVector>::Get()) ? SimPosP : nullptr;
	const FNumericProperty* AccP = CastField<FNumericProperty>(CompClass->FindPropertyByName(TEXT("DensityAccumulation")));
	PropAccum = (AccP && AccP->IsFloatingPoint()) ? AccP : nullptr;
}

int32 UVLNinja::Budget(bool bOnFoot) const
{
	const UVLNinjaSettings* S = GetDefault<UVLNinjaSettings>();
	return FMath::Max(0, FMath::RoundToInt(float(bOnFoot ? S->MaxSimsOnFoot : S->MaxSims) * CVarSims.GetValueOnGameThread()));
}

bool UVLNinja::IsOn() const
{
	return bReady && CVarOn.GetValueOnGameThread() != 0;
}

bool UVLNinja::IsFire(int32 Fire) const
{
	return Fire != 0 && Fires.ContainsByPredicate([Fire](const FFire& X) { return X.Id == Fire; });
}

void UVLNinja::EndSource(UNiagaraComponent* Source)
{
	// (stopped now, and no longer waited for: its component goes back to Niagara's pool and may be another's soon)
	if (Source)
	{
		Source->SetComponentTickEnabled(true);
		Source->SetPaused(false);
		Source->Deactivate();
		Loops.RemoveAll([Source](const FLoop& L) { return L.Comp.Get() == Source; });
	}
}

void UVLNinja::DropFire(int32 Index)
{
	const FFire F = Fires[Index];
	Fires.RemoveAtSwap(Index);
	for (const TWeakObjectPtr<UNiagaraComponent>& Src : { F.SmokeSrc, F.FlameSrc })
	{
		EndSource(Src.Get());
	}
	for (const int32 Handle : { F.Smoke, F.Flame })
	{
		FSim* S = Find(Handle);
		// (unless another fire burns in the same container)
		if (S && !Fires.ContainsByPredicate([Handle](const FFire& X) { return X.Smoke == Handle || X.Flame == Handle; }))
		{
			Park(*S);
		}
	}
	++FiresDropped;
}

int32 UVLNinja::NumRunning() const
{
	int32 N = 0;
	for (const FSim& S : Sims)
	{
		N += S.Handle != 0 ? 1 : 0;
	}
	return N;
}

void UVLNinja::Load()
{
	if (bTried)
	{
		return;
	}
	bTried = true;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || (!VLMaps::IsSecondGen(World) && CVarAnyMap.GetValueOnGameThread() == 0))
	{
		return;
	}
	if (!FPackageName::DoesPackageExist(TemplateLevel))
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: %s is missing (Tools/ninja/build_setups.py makes it): no FluidNinja effects"), TemplateLevel);
		return;
	}
	{
		const int32 MapIndex = VLMaps::Find(World->GetMapName());
		bDemoWater = MapIndex != INDEX_NONE && GetDefault<UVLNinjaSettings>()->DemoWaterMaps.Contains(FString(VLMaps::Get(MapIndex).Key));
	}
	bool bOk = false;
	// (the same name on every machine of a match: each streams its own copy, and the host's word about its levels then
	// names a level the joining game has too)
	Streaming = ULevelStreamingDynamic::LoadLevelInstance(World, TemplateLevel, FVector(0.f, 0.f, ParkZ), FRotator::ZeroRotator, bOk, TEXT("L_NinjaSetups_VL"));
	if (!bOk || !Streaming)
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: %s could not be streamed in: no FluidNinja effects"), TemplateLevel);
		Streaming = nullptr;
	}
}

void UVLNinja::Collect()
{
	const ULevel* Level = Streaming ? Streaming->GetLoadedLevel() : nullptr;
	if (!Level || !Streaming->IsLevelVisible())
	{
		return;
	}
	for (AActor* A : Level->Actors)
	{
		if (!IsValid(A))
		{
			continue;
		}
		for (const FName& Tag : A->Tags)
		{
			const FString T = Tag.ToString();
			if (T.StartsWith(TEXT("VLNinja.")))
			{
				UNiagaraComponent* Comp = NinjaComponent(A);
				if (!Comp)
				{
					UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: the template %s (%s) has no NinjaLiveComponent"), *A->GetName(), *T);
					continue;
				}
				FSim& S = Sims.AddDefaulted_GetRef();
				S.Actor = A;
				S.Comp = Comp;
				S.Name = FName(*T.RightChop(8));
				S.Kind = ByName(T.RightChop(8), SimNames, EVLNinjaSim::Count);      // (Count: a template being tried out, for vl.Ninja show)
				S.Home = A->GetActorLocation();
				S.HomeRotation = A->GetActorRotation();
				FVector Metres(10.f);
				ReadVector(Comp, TEXT("ExtentsXYZ"), Metres);
				S.Extent = Metres * 50.f;
				S.bCameraFacing = ReadBool(Comp, TEXT("CameraFacing"), false);
				ReadNumber(Comp, TEXT("DensityAccumulation"), S.Accumulation);
			}
			else if (T == TEXT("VLNinjaFx.Whitewater"))
			{
				// (11 Dec 2026) the donor of the demo beach's whitewater: its splash component is kept as a template (copied
				// onto the demo water's containers as they wake) and the donor itself, a whole NinjaLive setup of the demo's,
				// is put out of the way: it never runs
				TInlineComponentArray<UNiagaraComponent*> Comps(A);
				for (UNiagaraComponent* C : Comps)
				{
					if (C && C->ComponentHasTag(TEXT("whitewater")))
					{
						WhitewaterTemplate = DuplicateObject<UNiagaraComponent>(C, this);
					}
				}
				A->SetActorHiddenInGame(true);
				A->SetActorTickEnabled(false);
				A->SetActorEnableCollision(false);
				for (UActorComponent* C : A->GetComponents())
				{
					if (C)
					{
						C->SetComponentTickEnabled(false);
						C->Deactivate();
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("ninja: the demo's whitewater %s"), WhitewaterTemplate ? TEXT("taken from its donor") : TEXT("NOT found on its donor"));
			}
			else if (T.StartsWith(TEXT("VLNinjaSrc.")))
			{
				const EVLNinjaSrc Kind = ByName(T.RightChop(11), SrcNames, EVLNinjaSrc::Count);
				const UNiagaraComponent* Comp = A->FindComponentByClass<UNiagaraComponent>();
				if (Kind != EVLNinjaSrc::Count && Comp)
				{
					Sources[int32(Kind)] = Comp->GetAsset();
				}
			}
		}
	}
	for (FSim& S : Sims)
	{
		Park(S);
	}
	for (const FVLNinjaSourceValue& V : GetDefault<UVLNinjaSettings>()->SourceValues)
	{
		if (int32(V.Source) < int32(EVLNinjaSrc::Count) && !V.Parameter.IsNone() && !SourceSet[int32(V.Source)].Contains(V.Parameter))
		{
			SourceSet[int32(V.Source)].Add(V.Parameter, V.Value);
		}
	}
	bReady = Sims.Num() > 0;
	Channel = LoadObject<UNiagaraDataChannelAsset>(nullptr, ChannelAsset, nullptr, LOAD_NoWarn | LOAD_Quiet);
	FString Layout;
	if (const UNiagaraDataChannel* Ch = Channel ? Channel->Get() : nullptr)
	{
		for (const FNiagaraDataChannelVariable& V : Ch->GetVariables())
		{
			Layout += FString::Printf(TEXT(" %s:%s"), *V.GetName().ToString(), *V.GetType().GetName());
			if (V.GetName() == TEXT("Position"))
			{
				bChannelPositions = V.GetType() == FNiagaraTypeDefinition::GetPositionDef();
			}
		}
	}
	if (bReady && !TickStartHandle.IsValid())
	{
		TickStartHandle = FWorldDelegates::OnWorldTickStart.AddUObject(this, &UVLNinja::WriteBursts);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ninja: the data channel %s:%s"), Channel ? *Channel->GetName() : TEXT("is MISSING (no bursts)"), Layout.IsEmpty() ? TEXT(" no variables") : *Layout);
	UE_LOG(LogSovereignRealms, Log, TEXT("ninja: the template level is in: %d container(s) pooled%s"), Sims.Num(), bReady ? TEXT("") : TEXT(" (NONE: no FluidNinja effects)"));
	if (bReady)
	{
		LogStats();
	}
}

void UVLNinja::Park(FSim& S)
{
	// (put away before its fade was over: it still holds fluid, and starts from nothing when next taken)
	S.bDirty = S.bDirty || (S.Handle != 0 && !(S.bFading && S.Left <= 0.2f));
	S.Handle = 0;
	S.Left = 0.f;
	S.bViewPaused = false;
	S.OutOfViewSec = 0.f;
	if (AActor* A = S.Actor.Get())
	{
		A->SetActorHiddenInGame(true);
		A->SetActorLocationAndRotation(S.Home, S.HomeRotation, false, nullptr, ETeleportType::TeleportPhysics);
		A->SetActorTickEnabled(false);
		if (UNiagaraComponent* C = S.Comp.Get())
		{
			C->SetPaused(true);
			C->SetComponentTickEnabled(false);
		}
		// (11 Dec 2026) the Niagara systems the product's own setups carry with them (the demo water's splash, spray and
		// bubbles, which its Blueprint feeds): asleep with it
		TInlineComponentArray<UNiagaraComponent*> Extra(A);
		for (UNiagaraComponent* E : Extra)
		{
			if (E && E != S.Comp.Get())
			{
				E->SetPaused(true);
			}
		}
	}
}

void UVLNinja::Wake(FSim& S, const FVector& At)
{
	S.bViewPaused = false;
	S.OutOfViewSec = 0.f;
	if (AActor* A = S.Actor.Get())
	{
		A->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		A->SetActorTickEnabled(true);
		if (UNiagaraComponent* C = S.Comp.Get())
		{
			CacheCompProps(C->GetClass());
			if (PropAccum)
			{
				PropAccum->SetFloatingPointPropertyValue(PropAccum->ContainerPtrToValuePtr<void>(C), S.Accumulation);
			}
			else
			{
				WriteNumber(C, TEXT("DensityAccumulation"), S.Accumulation);        // (its own persistence again, after a fade)
			}
			S.bFading = false;
			C->SetComponentTickEnabled(true);
			C->SetPaused(false);
			// a clean simulation every time. One that was put away after its fade holds nothing (the usual case:
			// nothing to do). One put away with fluid in it (it was only paused) starts again: its system is
			// initialised anew and its targets wiped. That costs a few milliseconds of game thread, once
			// (2026-12-10: and one that lies flat on the ground, the water's above all, whenever it wakes at another
			// height: its plane is where it was initialised, and it was parked 300 m under the map. Woken there for the
			// first time without this it took no point at all: "I didn't see the water reacting to my character")
			const bool bOtherHeight = !S.bCameraFacing && FMath::Abs(float(At.Z) - S.InitZ) > 2.f;
			if (S.bDirty || bOtherHeight)
			{
				S.InitZ = float(At.Z);
				C->ReinitializeSystem();
				for (const FObjectProperty* P : { PropRTPainter, PropRTVelDen, PropRTPressure })
				{
					if (UTextureRenderTarget2D* RT = P ? Cast<UTextureRenderTarget2D>(P->GetObjectPropertyValue_InContainer(C)) : nullptr)
					{
						UKismetRenderingLibrary::ClearRenderTarget2D(this, RT, FLinearColor(0.f, 0.f, 0.f, 0.f));
					}
				}
				++Reinits;
			}
			S.bDirty = false;
		}
		// (11 Dec 2026) the setup's own Niagara systems (the demo water's splash, spray and bubbles) wake with it, at the
		// water's height where they ask for it (the demo set NS_WaterSplash_Area's and NS_WaterBubbles_Area's
		// WaterHeight to its sea's level by hand: ours is wherever the container is put)
		// (and they are handed the simulation's targets here: the demo level's own components were bound to its
		// actor's render targets, and in a copy of the setup that binding is gone: with no texture the splash drew
		// nothing. NinjaOutputBuffer: NS_WaterSplash_Local's name for the velocity/density target)
		const UNiagaraComponent* Core = S.Comp.Get();
		if (Core)
		{
			CacheCompProps(Core->GetClass());
		}
		UTexture* VelDen = (Core && PropRTVelDen) ? Cast<UTexture>(PropRTVelDen->GetObjectPropertyValue_InContainer(Core)) : nullptr;
		UTexture* Pressure = (Core && PropRTPressure) ? Cast<UTexture>(PropRTPressure->GetObjectPropertyValue_InContainer(Core)) : nullptr;
		UTexture* Painter = (Core && PropRTPainter) ? Cast<UTexture>(PropRTPainter->GetObjectPropertyValue_InContainer(Core)) : nullptr;
		// (11 Dec 2026) THE DEMO'S WHITEWATER: the demo beach's own sim-driven splash (its NinjaLive_Water_100m carries
		// SurfaceAlignedParticles as "PARTICLES 100m simdriven - whitewater"), given to the waders' area water once,
		// copied with the demo's every setting from the donor the template level holds (VLNinjaFx.Whitewater)
		if (S.Kind == EVLNinjaSim::WadeArea && (WhitewaterTemplate || WhitewaterSystem) && !A->FindComponentByTag<UNiagaraComponent>(TEXT("VLWhitewater")))
		{
			UNiagaraComponent* W = WhitewaterTemplate ? DuplicateObject<UNiagaraComponent>(WhitewaterTemplate, A) : NewObject<UNiagaraComponent>(A);
			if (!WhitewaterTemplate)
			{
				W->SetAsset(WhitewaterSystem);
			}
			W->ComponentTags.AddUnique(TEXT("VLWhitewater"));
			W->SetAbsolute(false, true, true);
			W->SetupAttachment(A->GetRootComponent());
			W->RegisterComponent();
			W->SetRelativeLocation(FVector(0.f, 0.f, 2.f));
			A->AddInstanceComponent(W);
			// (the demo's beach reads its landscape's height for where the foam floats; ours has none: the water's plane)
			W->SetVariableBool(TEXT("RunWithoutElevationData"), true);
			for (const TPair<FName, float>& V : WhitewaterValues)
			{
				W->SetVariableFloat(V.Key, V.Value);
			}
			W->Activate(true);
		}
		TInlineComponentArray<UNiagaraComponent*> Extra(A);
		for (UNiagaraComponent* E : Extra)
		{
			if (E && E != S.Comp.Get())
			{
				if (VelDen)
				{
					UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaVelocityDensityBuffer"), VelDen);
					UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaOutputBuffer"), VelDen);
				}
				if (Pressure)
				{
					UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaPressureDivergenceBuffer"), Pressure);
				}
				if (Painter)
				{
					UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaPaintBuffer"), Painter);
				}
				E->SetVariableFloat(TEXT("WaterHeight"), float(At.Z));
				E->SetPaused(false);
				if (!E->IsActive())
				{
					E->Activate(false);
				}
			}
		}
		A->SetActorHiddenInGame(false);
	}
}

UVLNinja::FSim* UVLNinja::Find(int32 Handle)
{
	return Handle != 0 ? Sims.FindByPredicate([Handle](const FSim& S) { return S.Handle == Handle; }) : nullptr;
}

UVLNinja::FSim* UVLNinja::Take(FName Name, const FVector& At, bool& bOutShared)
{
	bOutShared = false;
	// one of its kind that already runs there: the new effect goes into the same fluid
	for (FSim& S : Sims)
	{
		const AActor* A = S.Actor.Get();
		if (S.Handle == 0 || S.Name != Name || !A)
		{
			continue;
		}
		const FVector D = (At - A->GetActorLocation()).GetAbs();
		// (a pane that faces the camera is as deep as it is wide: any way round)
		const float Reach = float(S.Extent.X) * 0.6f;
		if (D.X <= Reach && D.Y <= Reach && D.Z <= (S.bCameraFacing ? Reach : FMath::Max(float(S.Extent.Z), 150.f)))
		{
			bOutShared = true;
			return &S;
		}
	}
	FVector EyeAt = FVector::ZeroVector;
	bool bOnFoot = false;
	if (!Eye(EyeAt, bOnFoot))
	{
		return nullptr;
	}
	const float Reach = GetDefault<UVLNinjaSettings>()->Distance * 100.f * FMath::Max(CVarDistance.GetValueOnGameThread(), 0.f);
	if (FVector::DistSquared(EyeAt, At) > FMath::Square(Reach) || NumRunning() >= Budget(bOnFoot))
	{
		return nullptr;
	}
	for (FSim& S : Sims)
	{
		if (S.Handle == 0 && S.Name == Name && S.Actor.IsValid() && S.Comp.IsValid())
		{
			return &S;
		}
	}
	return nullptr;
}

int32 UVLNinja::Show(EVLNinjaSim Kind, const FVector& At, float Seconds, bool* bOutJoined)
{
	return int32(Kind) < int32(EVLNinjaSim::Count) ? ShowNamed(FName(SimNames[int32(Kind)]), At, Seconds, bOutJoined) : 0;
}

int32 UVLNinja::ShowNamed(FName Name, const FVector& At, float Seconds, bool* bOutJoined)
{
	if (bOutJoined)
	{
		*bOutJoined = false;
	}
	const UWorld* World = GetWorld();
	if (!IsOn() || !World)
	{
		return 0;
	}
	// (the counts are kept per kind the game uses; a template being tried out is counted with the last)
	const int32 Kind = FMath::Min(int32(ByName(Name.ToString(), SimNames, EVLNinjaSim::Count)), int32(EVLNinjaSim::Count) - 1);
	bool bShared = false;
	FSim* S = Take(Name, At, bShared);
	if (!S)
	{
		++Refused[Kind];
		return 0;
	}
	if (bShared)
	{
		++Shared[Kind];
		if (bOutJoined)
		{
			*bOutJoined = true;
		}
	}
	else
	{
		S->Handle = NextHandle++;
		S->Since = World->GetTimeSeconds();
		S->Left = 0.f;
		Wake(*S, At);
		++Shown[Kind];
		MostRunning = FMath::Max(MostRunning, NumRunning());
	}
	S->Left = FMath::Max(S->Left, Seconds);
	return S->Handle;
}

void UVLNinja::Keep(int32 Handle, float Seconds)
{
	if (FSim* S = Find(Handle))
	{
		S->Left = Seconds > 0.f ? FMath::Max(S->Left, Seconds) : FMath::Min(S->Left, FadeSeconds);
	}
}

namespace
{
	/** A source system's own value of one of its user parameters (the product's default). */
	float SourceDefault(const UNiagaraSystem* Sys, const TCHAR* Name, float Fallback)
	{
		const FNiagaraUserRedirectionParameterStore& Store = Sys->GetExposedParameters();
		const FString Full = FString(TEXT("User.")) + Name;
		for (const FNiagaraVariableWithOffset& V : Store.ReadParameterVariables())
		{
			if (V.GetType() == FNiagaraTypeDefinition::GetFloatDef() && V.GetName().ToString().Equals(Full, ESearchCase::IgnoreCase))
			{
				return *reinterpret_cast<const float*>(Store.GetParameterDataArray().GetData() + V.Offset);
			}
		}
		return Fallback;
	}
}

void UVLNinja::SetSourceParameter(EVLNinjaSrc Kind, FName Parameter, float Value)
{
	if (int32(Kind) < int32(EVLNinjaSrc::Count))
	{
		SourceSet[int32(Kind)].Add(Parameter, Value);
	}
}

UNiagaraComponent* UVLNinja::Source(EVLNinjaSrc Kind, const FVector& At, float Seconds, float Scale, float Amount)
{
	UWorld* World = GetWorld();
	UNiagaraSystem* Sys = int32(Kind) < int32(EVLNinjaSrc::Count) ? Sources[int32(Kind)].Get() : nullptr;
	if (!IsOn() || !World || !Sys)
	{
		return nullptr;
	}
	UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, At, FRotator::ZeroRotator, FVector(Scale), true, true, ENCPoolMethod::AutoRelease, true);
	if (C)
	{
		// (the product's sources loop: every one gets its end)
		FLoop& L = Loops.AddDefaulted_GetRef();
		L.Comp = C;
		L.Left = Seconds > 0.f ? Seconds : 1.f;
		// (the product's sources draw their particles as an aid in its demos; here only what they write to the data
		// channel is wanted: the fluid is what is seen)
		const int32 Hide = CVarSrcHide.GetValueOnGameThread();
		const bool bHasSpriteSize = !FMath::IsNearlyEqual(SourceDefault(Sys, TEXT("SpriteSize"), -1.f), -1.f);
		C->SetVisibility(Hide != 2, false);
		C->SetRenderingEnabled(!(Hide == 1 || (Hide == 3 && !bHasSpriteSize)));
		if (Hide == 3 && bHasSpriteSize)
		{
			C->SetVariableFloat(TEXT("SpriteSize"), 0.f);
		}
		// what the game has set of its user parameters (UVLNinjaSettings' numbers, vl.Ninja srcset), then this
		// burst's size (how far and how fast it throws) and amount (how many particles feed the fluid)
		const TMap<FName, float>& Set = SourceSet[int32(Kind)];
		for (const TPair<FName, float>& P : Set)
		{
			C->SetVariableFloat(P.Key, P.Value);
		}
		auto Base = [&Set, Sys](const TCHAR* Name, float Fallback)
		{
			const float* Have = Set.Find(Name);
			return Have ? *Have : SourceDefault(Sys, Name, Fallback);
		};
		if (!FMath::IsNearlyEqual(Scale, 1.f))
		{
			C->SetVariableFloat(TEXT("EmitSphereRadius"), Base(TEXT("EmitSphereRadius"), 50.f) * Scale);
			C->SetVariableFloat(TEXT("VeloMultiplier"), Base(TEXT("VeloMultiplier"), 1.f) * Scale);
		}
		if (!FMath::IsNearlyEqual(Amount, 1.f))
		{
			C->SetVariableFloat(TEXT("SpawnRate"), Base(TEXT("SpawnRate"), 100.f) * Amount);
		}
		++Played[int32(Kind)];
	}
	return C;
}

void UVLNinja::Burst(const FVector& At, const FVector& Along, float Size, float Amount, float UpShare, float Seconds)
{
	if (!IsOn() || !Channel || Amount <= 0.01f || Size <= 0.01f)
	{
		return;
	}
	FBurst& B = Bursts.AddDefaulted_GetRef();
	B.At = At;
	B.Along = Along.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	B.Size = Size;
	B.UpShare = FMath::Clamp(UpShare, 0.f, 1.f);
	B.Count = FMath::Clamp(FMath::RoundToInt(float(GetDefault<UVLNinjaSettings>()->BurstPoints) * Amount), 2, 600);
	B.Seed = FMath::Rand();
	// (Seconds: how long it goes on feeding the fluid. A fire's burst feeds for seconds: its points come to rest where
	// they were thrown and burn there, a flame lives only while it is fed)
	B.Life = Seconds > 0.f ? Seconds : FMath::Max(GetDefault<UVLNinjaSettings>()->BurstSeconds, 0.05f);
	++BurstsWritten;
}

void UVLNinja::WriteBursts(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World != GetWorld() || (Bursts.Num() == 0 && Points.Num() == 0) || !Channel || World->IsPaused())
	{
		Points.Reset();
		return;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const float Dt = FMath::Clamp(DeltaSeconds, 0.001f, 0.1f);
	int32 Total = 0;
	for (int32 i = Bursts.Num() - 1; i >= 0; --i)
	{
		if (Bursts[i].Age >= Bursts[i].Life)
		{
			Bursts.RemoveAtSwap(i, EAllowShrinking::No);
		}
		else
		{
			Total += Bursts[i].Count;
		}
	}
	if (CVarOn.GetValueOnGameThread() == 0)
	{
		Bursts.Reset();
		Points.Reset();
		return;
	}
	Total += Points.Num();
	if (Total == 0)
	{
		return;
	}
	UNiagaraDataChannelWriter* Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel(World, Channel, FNiagaraDataChannelSearchParameters(Bursts.Num() > 0 ? Bursts[0].At : Points[0].At), Total, false, true, true, TEXT("VLNinja"));
	if (!Writer)
	{
		Bursts.Reset();
		Points.Reset();
		return;
	}
	static const FName NamePosition(TEXT("Position")), NamePrevious(TEXT("PositionPrevious")), NameVelocity(TEXT("VelocityAndSize"));
	// a point slows as it goes: thrown at speed s, after t seconds it is s (1 - e^-kt) / k out and moves at s e^-kt
	const float Drag = 4.f;
	auto Out = [Drag](float T) { return (1.f - FMath::Exp(-Drag * FMath::Max(T, 0.f))) / Drag; };
	int32 Index = 0;
	for (FBurst& B : Bursts)
	{
		FRandomStream Rand(B.Seed);
		FVector X, Y;
		B.Along.FindBestAxisVectors(X, Y);
		const float Speed = Set->BurstSpeed * B.Size;
		const float Now = B.Age + Dt;
		for (int32 k = 0; k < B.Count; ++k)
		{
			// (the same throw for a point every frame: its direction and speed come from the burst's seed)
			const float Turn = Rand.FRandRange(0.f, 2.f * UE_PI);
			const bool bUp = Rand.FRand() < B.UpShare;
			const float Lift = bUp ? FMath::DegreesToRadians(Rand.FRandRange(52.f, 88.f)) : FMath::DegreesToRadians(Rand.FRandRange(3.f, 24.f));
			const FVector Flat = X * FMath::Cos(Turn) + Y * FMath::Sin(Turn);
			const FVector Dir = Flat * FMath::Cos(Lift) + B.Along * FMath::Sin(Lift);
			const float S = Speed * Rand.FRandRange(0.35f, 1.f) * (bUp ? 0.8f : 1.f);
			const FVector Start = B.At + Flat * Rand.FRandRange(0.f, 30.f * B.Size);
			const FVector Pos = Start + Dir * (S * Out(Now)), Prev = Start + Dir * (S * Out(B.Age));
			const FVector Vel = Dir * (S * FMath::Exp(-Drag * Now));
			if (bChannelPositions)
			{
				Writer->WritePosition(NamePosition, Index, Pos);
				Writer->WritePosition(NamePrevious, Index, Prev);
			}
			else
			{
				Writer->WriteVector(NamePosition, Index, Pos);
				Writer->WriteVector(NamePrevious, Index, Prev);
			}
			Writer->WriteVector4(NameVelocity, Index, FVector4(Vel.X, Vel.Y, Vel.Z, Set->BurstPointSize * FMath::Sqrt(B.Size)));
			++Index;
		}
		B.Age = Now;
	}
	// the single points (a wader's legs, a boat's hull): where each is, where it was a frame ago
	for (const FPoint& P : Points)
	{
		const FVector Prev = P.At - P.Velocity * Dt;
		if (bChannelPositions)
		{
			Writer->WritePosition(NamePosition, Index, P.At);
			Writer->WritePosition(NamePrevious, Index, Prev);
		}
		else
		{
			Writer->WriteVector(NamePosition, Index, P.At);
			Writer->WriteVector(NamePrevious, Index, Prev);
		}
		Writer->WriteVector4(NameVelocity, Index, FVector4(P.Velocity.X, P.Velocity.Y, P.Velocity.Z, P.Size));
		++Index;
	}
	WaterPointsWritten += Points.Num();
	Points.Reset();
	PointsWritten += Index;
}

UMaterialInstanceDynamic* UVLNinja::OutputMaterial(const FSim& S) const
{
	const UNiagaraComponent* C = S.Comp.Get();
	if (!C)
	{
		return nullptr;
	}
	CacheCompProps(C->GetClass());
	return PropOutputMat ? Cast<UMaterialInstanceDynamic>(PropOutputMat->GetObjectPropertyValue_InContainer(C)) : nullptr;
}

void UVLNinja::Tint(int32 Handle, const FLinearColor& Dense, const FLinearColor& Thin)
{
	const FSim* S = Find(Handle);
	if (UMaterialInstanceDynamic* M = S ? OutputMaterial(*S) : nullptr)
	{
		// (the materials are unlit: at night the dust and the smoke are dimmed by hand, as M_FX_Smoke is)
		const UVLDayNight* Day = UVLDayNight::Get(this);
		const float K = 1.f - FMath::Clamp(CVarNightDim.GetValueOnGameThread(), 0.f, 1.f) * (Day ? Day->Night() : 0.f);
		M->SetVectorParameterValue(TEXT("Color 1"), Dense * K);
		M->SetVectorParameterValue(TEXT("Color 2"), Thin * K);
	}
}

namespace
{
	/** `vl.Ninja probe`: counts the Chaos solver's trailing data as it is handed out (what FluidNinja's reader is given). */
	struct FVLTrailingSpy
	{
		int32 Events = 0, Entries = 0, Collections = 0;
		void On(const Chaos::FTrailingEventData& Event)
		{
			++Events;
			Entries += Event.TrailingData.AllTrailingsArray.Num();
			for (const Chaos::FTrailingData& D : Event.TrailingData.AllTrailingsArray)
			{
				Collections += (D.Proxy && D.Proxy->GetType() == EPhysicsProxyType::GeometryCollectionType) ? 1 : 0;
			}
		}
	};
	FVLTrailingSpy GTrailingSpy;
}

FString UVLNinja::Probe() const
{
	// what each running simulation holds: its velocity + density target read back (B is the fluid's density)
	FString Out;
	for (const FSim& S : Sims)
	{
		const UNiagaraComponent* C = S.Handle != 0 ? S.Comp.Get() : nullptr;
		if (!C)
		{
			continue;
		}
		const FObjectProperty* P = CastField<FObjectProperty>(C->GetClass()->FindPropertyByName(TEXT("RT_VelocityDensity")));
		UTextureRenderTarget2D* RT = P ? Cast<UTextureRenderTarget2D>(P->GetObjectPropertyValue_InContainer(C)) : nullptr;
		FTextureRenderTargetResource* Res = RT ? RT->GameThread_GetRenderTargetResource() : nullptr;
		TArray<FFloat16Color> Px;
		if (!Res || !Res->ReadFloat16Pixels(Px) || Px.Num() == 0)
		{
			Out += FString::Printf(TEXT(" [%s #%d: no target]"), *S.Name.ToString(), S.Handle);
			continue;
		}
		int32 Dense = 0;
		float Most = 0.f;
		double Sum = 0.0;
		for (const FFloat16Color& X : Px)
		{
			const float D = X.B.GetFloat();
			Dense += D > 0.02f ? 1 : 0;
			Most = FMath::Max(Most, D);
			Sum += D;
		}
		FVector Where = FVector::ZeroVector;
		ReadVector(C, TEXT("SimulationPosition"), Where);
		// (its Chaos readers, FluidNinja's destructibles input: which of the solver's events each one takes)
		FString Readers;
		TArray<UObject*> Subs;
		GetObjectsWithOuter(C, Subs, EGetObjectsFlags::IncludeNestedObjects);
		for (const UObject* O : Subs)
		{
			if (O->GetClass()->GetName().Contains(TEXT("ChaosDestruction")))
			{
				FString V;
				if (const FProperty* Type = O->GetClass()->FindPropertyByName(TEXT("DataSourceType")))
				{
					Type->ExportTextItem_InContainer(V, O, nullptr, nullptr, PPF_None);
				}
				Readers += FString::Printf(TEXT(" %s"), *V.Replace(TEXT("ChaosNiagara_DataSourceType_"), TEXT("")));
			}
		}
		Out += FString::Printf(TEXT(" [%s #%d at %s, %.1f s left: %d x %d, %.1f%% of its texels hold fluid, the densest %.2f, mean %.4f; chaos readers:%s; the Blueprint's SimulationPosition %s]"), *S.Name.ToString(), S.Handle,
			S.Actor.IsValid() ? *S.Actor->GetActorLocation().ToCompactString() : TEXT("?"), S.Left, RT->SizeX, RT->SizeY, 100.f * float(Dense) / float(Px.Num()), Most, float(Sum / double(Px.Num())),
			*Readers, *Where.ToCompactString());
	}
	// (the Chaos solver's trailing data, what FluidNinja's destructibles reader takes: is it made, and of what)
	if (UWorld* World = GetWorld(); World && World->GetPhysicsScene() && World->GetPhysicsScene()->GetSolver())
	{
		Chaos::FPhysicsSolver* Solver = World->GetPhysicsScene()->GetSolver();
		static TWeakObjectPtr<UWorld> SpiedOn;
		if (SpiedOn.Get() != World && Solver->GetEventManager())
		{
			SpiedOn = World;
			GTrailingSpy = FVLTrailingSpy();
			Solver->GetEventManager()->RegisterHandler<Chaos::FTrailingEventData>(Chaos::EEventType::Trailing, &GTrailingSpy, &FVLTrailingSpy::On);
		}
		Out += FString::Printf(TEXT(" {chaos trailing: %s; since the last probe %d event(s), %d entr(ies), %d of a Geometry Collection}"),
			Solver->GetEventFilters()->IsTrailingEventEnabled() ? TEXT("made") : TEXT("NOT made"), GTrailingSpy.Events, GTrailingSpy.Entries, GTrailingSpy.Collections);
		GTrailingSpy.Events = GTrailingSpy.Entries = GTrailingSpy.Collections = 0;
	}
	return Out.IsEmpty() ? FString(TEXT(" nothing runs")) : Out;
}

int32 UVLNinja::CallOnRunning(FName Name, const FString& Function)
{
	int32 Done = 0;
	for (const FSim& S : Sims)
	{
		UNiagaraComponent* C = (S.Name == Name && S.Handle != 0) ? S.Comp.Get() : nullptr;
		if (!C)
		{
			continue;
		}
		if (Function.Equals(TEXT("reinit"), ESearchCase::IgnoreCase))
		{
			C->ReinitializeSystem();
			++Done;
		}
		else if (UFunction* F = C->FindFunction(FName(*Function)); F && F->NumParms == 0)
		{
			C->ProcessEvent(F, nullptr);
			++Done;
		}
	}
	return Done;
}

int32 UVLNinja::SetProperty(FName Name, const FString& Property, const FString& Value)
{
	int32 Done = 0;
	for (const FSim& S : Sims)
	{
		UNiagaraComponent* C = S.Name == Name ? S.Comp.Get() : nullptr;
		const FProperty* P = C ? C->GetClass()->FindPropertyByName(*Property) : nullptr;
		if (P && P->ImportText_InContainer(*Value, C, C, PPF_None))
		{
			++Done;
		}
	}
	return Done;
}

bool UVLNinja::Impact(const FVector& At, const FVector& Normal, EVLNinjaSurface Surface, float Big)
{
	if (!IsOn())
	{
		return false;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const FVLNinjaDust Dust = Set->Surfaces.IsValidIndex(int32(Surface)) ? Set->Surfaces[int32(Surface)] : FVLNinjaDust();
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const float Vary = FMath::Clamp(Set->ImpactVariation * CVarDustVariation.GetValueOnGameThread(), 0.f, 0.9f);
	const float Size = Set->ImpactSize * CVarDustSize.GetValueOnGameThread() * FMath::Min(Big, 2.f) * (1.f + FMath::FRandRange(-Vary, Vary));
	const float Amount = Set->ImpactIntensity * CVarDustIntensity.GetValueOnGameThread() * Dust.Amount * (1.f + FMath::FRandRange(-Vary, Vary));
	if (Size <= 0.05f || Amount <= 0.02f)
	{
		return false;
	}
	const float Seconds = Set->ImpactSeconds * CVarDustSeconds.GetValueOnGameThread() * Dust.Linger;
	// the pane stands a little over the point, so that the burst is in its lower third and the dust has room to rise
	bool bJoined = false;
	const int32 Handle = Show(EVLNinjaSim::Dust, At + N * 60.f + FVector(0.f, 0.f, 220.f), Seconds, &bJoined);
	if (Handle == 0)
	{
		return false;
	}
	if (!bJoined)
	{
		Tint(Handle, Dust.Dense, Dust.Thin);        // (a burst that joins one already in the air takes that one's colour)
	}
	// the burst itself: once, or twice a little apart for a great stone
	// the burst itself: most of it out over the surface, a third thrown up
	Burst(At + N * 35.f, N, Size, Amount, 0.35f);
	return true;
}

bool UVLNinja::Collapse(const FVector& Foot, const FVector2D& HalfSize, float Height, float Yaw, EVLNinjaSurface Surface)
{
	if (!IsOn())
	{
		return false;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const FVLNinjaDust Dust = Set->Surfaces.IsValidIndex(int32(Surface)) ? Set->Surfaces[int32(Surface)] : FVLNinjaDust();
	const float Amount = Set->CollapseAmount * Dust.Amount;
	if (Amount <= 0.02f)
	{
		return false;
	}
	const float Seconds = Set->CollapseSeconds * Dust.Linger;
	// the dust that rolls out: flat over the ground round the foot, a hand over it
	bool bJoined = false;
	const int32 Ground = Show(EVLNinjaSim::GroundDust, Foot + FVector(0.f, 0.f, 45.f), Seconds, &bJoined);
	if (Ground == 0)
	{
		++CollapsesRefused;
		return false;
	}
	if (!bJoined)
	{
		Tint(Ground, Dust.Dense, Dust.Thin);
	}
	// thrown out from the middle of each wall (inside the walls it would be hidden by them), kept inside the
	// simulation's area whatever the building's size
	const FSim* G = Find(Ground);
	const float Most = G ? float(G->Extent.X) * 0.62f : 450.f;
	const FRotator Turn(0.f, Yaw, 0.f);
	const float X = FMath::Min(float(HalfSize.X) + 40.f, Most), Y = FMath::Min(float(HalfSize.Y) + 40.f, Most);
	for (const FVector& Side : { FVector(X, 0.f, 0.f), FVector(-X, 0.f, 0.f), FVector(0.f, Y, 0.f), FVector(0.f, -Y, 0.f) })
	{
		Burst(Foot + Turn.RotateVector(Side) + FVector(0.f, 0.f, 50.f), FVector::UpVector, 1.5f, Amount * 0.8f, 0.1f);
	}
	// and the cloud that rises over the rubble (if a simulation is free for it: the ground's dust alone is enough)
	const int32 Air = Show(EVLNinjaSim::Dust, Foot + FVector(0.f, 0.f, FMath::Clamp(Height * 0.45f, 250.f, 520.f)), Seconds * 0.8f, &bJoined);
	if (Air != 0)
	{
		if (!bJoined)
		{
			Tint(Air, Dust.Dense, Dust.Thin);
		}
		Burst(Foot + FVector(0.f, 0.f, 80.f), FVector::UpVector, 1.3f, Amount * 1.4f, 0.8f);
	}
	++Collapses;
	return true;
}

void UVLNinja::Debris(const FVector& At, float Size, EVLNinjaSurface Surface)
{
	if (!IsOn())
	{
		return;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const float Amount = Set->DebrisAmount * (Set->Surfaces.IsValidIndex(int32(Surface)) ? Set->Surfaces[int32(Surface)].Amount : 1.f);
	if (Amount <= 0.02f)
	{
		return;
	}
	// only into dust that is already simulated there (the collapse's): a fragment starts no simulation of its own
	const bool bThere = Sims.ContainsByPredicate([&At](const FSim& S)
	{
		const AActor* A = S.Actor.Get();
		if (S.Handle == 0 || !A || (S.Kind != EVLNinjaSim::GroundDust && S.Kind != EVLNinjaSim::Dust))
		{
			return false;
		}
		const FVector D = (At - A->GetActorLocation()).GetAbs();
		return D.X < S.Extent.X * 0.9f && D.Y < S.Extent.Y * 0.9f && D.Z < (S.bCameraFacing ? float(S.Extent.X) : 400.f);
	});
	if (!bThere || DebrisTokens < 1.f)
	{
		++DebrisLeftOut;
		return;
	}
	DebrisTokens -= 1.f;
	++DebrisShown;
	const float Big = FMath::Clamp(Size, 0.4f, 2.f);
	Burst(At + FVector(0.f, 0.f, 25.f), FVector::UpVector, 0.7f * Big, 0.5f * Amount * Big, 0.15f);
}

int32 UVLNinja::Blaze(const FVector& Middle, float Seconds, bool bLight)
{
	int32 Handle = 0;
	for (FSim& S : Sims)
	{
		// (one that burns there already, a little further off than fluid is shared otherwise: a building that falls
		// while it burns keeps its own blaze, whatever the budget is doing)
		const AActor* A = S.Handle != 0 && S.Kind == EVLNinjaSim::Blaze ? S.Actor.Get() : nullptr;
		if (A && FVector::DistSquared2D(A->GetActorLocation(), Middle) < FMath::Square(S.Extent.X * 0.85) && FMath::Abs(A->GetActorLocation().Z - Middle.Z) < S.Extent.X)
		{
			S.Left = FMath::Max(S.Left, Seconds + FadeSeconds);
			Handle = S.Handle;
			break;
		}
	}
	if (Handle == 0)
	{
		Handle = Show(EVLNinjaSim::Blaze, Middle, Seconds + FadeSeconds);
	}
	UVLFX* Fx = UVLFX::Get(this);
	if (Handle != 0 && bLight && Fx && NumFluidLights() < GetDefault<UVLNinjaSettings>()->MaxFluidLights
		&& !BlazeLights.ContainsByPredicate([Handle](const FBlazeLight& L) { return L.Handle == Handle; }))
	{
		FBlazeLight& L = BlazeLights.AddDefaulted_GetRef();
		L.Handle = Handle;
		L.Size = L.Settle = 1.5f;
		L.Light = Fx->AddFireLight(Middle, L.Size);
		Fx->DriveFireLight(L.Light, Middle, L.Size);
	}
	return Handle;
}

void UVLNinja::Flash(const FVector& At, float Size, float Seconds)
{
	UVLFX* Fx = UVLFX::Get(this);
	if (!IsOn() || !Fx || NumFluidLights() >= GetDefault<UVLNinjaSettings>()->MaxFluidLights)
	{
		return;
	}
	FBlazeLight& L = BlazeLights.AddDefaulted_GetRef();
	L.At = At;
	L.Size = L.Settle = Size;
	L.Flash = Seconds;
	L.Light = Fx->AddFireLight(At, Size);
	Fx->DriveFireLight(L.Light, At, Size);
}

void UVLNinja::Fireball(const FVector& At, float Big)
{
	if (!IsOn())
	{
		return;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const int32 Handle = Blaze(At + FVector(0.f, 0.f, 330.f), Set->FireballSeconds);
	if (Handle != 0)
	{
		// the ball of flame: thrown out of the point, most of it up, and burning where it fell for half its time
		Burst(At + FVector(0.f, 0.f, 45.f), FVector::UpVector, 0.95f * FMath::Min(Big, 2.f), 1.6f * Set->BlazeAmount, 0.7f, Set->FireballSeconds * 0.5f);
		// (its light: a flare as it bursts, settling to the glow of what burns on)
		if (FBlazeLight* L = BlazeLights.FindByPredicate([Handle](const FBlazeLight& X) { return X.Handle == Handle; }))
		{
			L->Size = 2.8f * FMath::Min(Big, 1.6f);
			L->Settle = 1.2f;
		}
		++Fireballs;
	}
}

bool UVLNinja::FireDust(const FVector& At, const FVector& Normal, float Big)
{
	if (!IsOn())
	{
		return false;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const float Size = Set->ImpactSize * CVarDustSize.GetValueOnGameThread() * FMath::Min(Big, 2.f);
	const float Amount = Set->ImpactIntensity * CVarDustIntensity.GetValueOnGameThread();
	if (Size <= 0.05f || Amount <= 0.02f)
	{
		return false;
	}
	const int32 Handle = Show(EVLNinjaSim::Dust, At + N * 60.f + FVector(0.f, 0.f, 220.f), Set->ImpactSeconds * CVarDustSeconds.GetValueOnGameThread() * 0.75f);
	if (Handle == 0)
	{
		return false;
	}
	// (always, joined or not: the stone's own dust of this blow is in this simulation already and burns with it)
	// (colours inside the screen's range: the simulation's output adds up where the dust is dense)
	Tint(Handle, FLinearColor(0.46f, 0.055f, 0.012f), FLinearColor(0.20f, 0.05f, 0.03f));
	// most of it out low over the surface, rolling; a smaller bloom thrown up through the middle
	Burst(At + N * 30.f, N, 1.25f * Size, 1.5f * Amount, 0.16f);
	Burst(At + N * 55.f, N, 0.7f * Size, 0.8f * Amount, 0.7f, 0.3f);
	++FireDusts;
	return true;
}

void UVLNinja::Trail(uint32 Key, const FVector& At, const FVector& Velocity)
{
	UWorld* World = GetWorld();
	if (!IsOn() || !World)
	{
		return;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	FTrail* T = Trails.FindByPredicate([Key](const FTrail& X) { return X.Key == Key; });
	if (!T)
	{
		if (Trails.Num() >= Set->MaxTrails)
		{
			return;
		}
		const int32 Handle = Show(EVLNinjaSim::Blaze, At, FadeSeconds + 1.f);
		if (Handle == 0)
		{
			return;
		}
		T = &Trails.AddDefaulted_GetRef();
		T->Key = Key;
		T->Handle = Handle;
		if (UVLFX* Fx = UVLFX::Get(this); Fx && NumFluidLights() <= Set->MaxFluidLights)
		{
			T->Light = Fx->AddFireLight(At, 0.9f);
		}
		++TrailsStarted;
	}
	T->Seen = World->GetTimeSeconds();
	if (FSim* S = Find(T->Handle))
	{
		// the blaze goes with the shot (the product keeps the fluid where it is in the world: what was fed a moment
		// ago stays behind as the trail), and is fed where the shot is
		S->Left = FMath::Max(S->Left, FadeSeconds + 1.f);
		if (AActor* A = S->Actor.Get())
		{
			A->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		}
		for (int32 k = 0; k < 8; ++k)
		{
			Point(At + FMath::VRand() * 45.f, Velocity * -0.12f + FMath::VRand() * 110.f + FVector(0.f, 0.f, 120.f), Set->FlamePointSize);
		}
	}
	if (UVLFX* Fx = UVLFX::Get(this))
	{
		Fx->DriveFireLight(T->Light, At, 0.9f);
	}
}

void UVLNinja::Point(const FVector& At, const FVector& Velocity, float Size)
{
	if (IsOn() && Channel && Points.Num() < 512)
	{
		FPoint& P = Points.AddDefaulted_GetRef();
		P.At = At;
		P.Velocity = Velocity;
		P.Size = Size;
	}
}

bool UVLNinja::OwnsWaterPlaces() const
{
	return IsOn() && CVarWater.GetValueOnGameThread() != 0 && GetDefault<UVLNinjaSettings>()->MaxWaterSims > 0
		&& Sims.ContainsByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::Water; });
}

float UVLNinja::WaterHeldAt(const FVector& At) const
{
	float Most = 0.f;
	for (const FWater& W : Waters)
	{
		if (W.Handle != 0 && W.Level > 0.f && FMath::Abs(float(At.Z - W.At.Z)) < 300.f)
		{
			// (the material's own fade: M_W2_Water's e0, a patch whole to a third of its half side, the Sea's to two thirds)
			const float R = float(FVector::Dist2D(At, W.At)) / FMath::Max(2.f * W.Half, 1.f);
			Most = FMath::Max(Most, W.Level * FMath::SmoothStep(0.f, 1.f, FMath::Clamp((0.5f - R) * (W.bSea ? 6.f : 3.f), 0.f, 1.f)));
		}
	}
	return Most;
}

void UVLNinja::TickWater(float DeltaSeconds)
{
	UVLWaterLook* Look = UVLWaterLook::Get(this);
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	FVector EyeAt = FVector::ZeroVector, EyeFwd = FVector::ForwardVector;
	float CosCone = -1.f;
	bool bOnFoot = false;
	const bool bOn = OwnsWaterPlaces() && Look && EyeCone(EyeAt, EyeFwd, CosCone, bOnFoot);
	// ---- what disturbs the water near the camera: wading troops (the second-generation water's own rule: water over
	// the feet, as deep as wading goes, on the move) and boats under way (their bow, their beam, their stern)
	struct FDisturber
	{
		FVector At, Velocity;
		float Size, Far;
		bool bWader = false;
		bool bBoat = false;         // a point of a hull's: the simulation started for it is the Sea (48 m)
	};
	if (UnitLast.Num() > 600)
	{
		UnitLast.Reset();
	}
	if (ShipState.Num() > 96)
	{
		ShipState.Reset();
	}
	TArray<FDisturber, TInlineAllocator<64>> Found;
	WadersNow = BoatsNow = ShoreSteps = 0;
	TArray<FWader> WadersForSplash;
	const APlayerController* HeroPC = GetWorld()->GetFirstPlayerController();
	const AVLKing* HeroNow = HeroPC ? Cast<AVLKing>(HeroPC->GetPawn()) : nullptr;
	if (bOn)
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		const UVLGrid* Grid = UVLGrid::Get(this);
		// (how far: the settings' metres by the Graphics preset's share of FluidNinja's reach, vl.Ninja.Distance)
		const float Share = FMath::Clamp(CVarDistance.GetValueOnGameThread(), 0.25f, 2.f);
		const float WadeReach = Set->WadeDistance * 100.f * Share, BoatReach = Set->BoatDistance * 100.f * Share;
		const double WadeReachSq = FMath::Square(double(WadeReach));
		if (Battle && Grid && Grid->IsBuilt())
		{
			for (const AVLKing* Unit : Battle->AllUnits())
			{
				if (!Unit || !Unit->IsAlive() || Unit->IsHidden() || Unit->IsGarrisoned())
				{
					continue;
				}
				const FVector Feet = Unit->GetFeet();
				const double FarSq = FVector::DistSquared(EyeAt, Feet);
				if (FarSq > WadeReachSq)
				{
					continue;
				}
				const float Far = float(FMath::Sqrt(FarSq));
				float Water = Grid->WaterLevelAt(Feet);
				float Depth = Water - float(Feet.Z);
				float PointSize = Set->WadePointSize;
				// (2026-12-10, the owner: "walk along the sand, into the water and out again freely, and the water reacts all
				// the way") THE WASH: a unit on the sand the waves run over (within ShoreStep metres of the water, its feet
				// about at the water's own level) stands in a film of it: its steps disturb that water too, a smaller point.
				// (It also finds the water of a cell the level's water sheet does not cover though the bed was cut under it.)
				if ((Depth < 5.f || Depth > 140.f) && Set->ShoreStep > 0.f && Far < Set->ShoreStepDistance * 100.f)
				{
					float Best = BIG_NUMBER;
					for (int32 n = 0; n < 16; ++n)
					{
						const float A = float(n & 7) * (PI / 4.f), R = Set->ShoreStep * (n < 8 ? 50.f : 100.f);
						const float W = Grid->WaterLevelAt(Feet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f));
						if (W > -1.e29f && W - float(Feet.Z) > -22.f && W - float(Feet.Z) < 95.f && FMath::Abs(W - float(Feet.Z)) < FMath::Abs(Best))
						{
							Best = W - float(Feet.Z);
							Water = W;
						}
					}
					if (Best < BIG_NUMBER)
					{
						Depth = FMath::Max(Best, 5.f);
						PointSize *= Best < 5.f ? 0.7f : 1.f;
						++ShoreSteps;
					}
				}
				if (Depth < 5.f || Depth > 140.f)
				{
					UnitLast.Remove(Unit->GetUniqueID());
					continue;
				}
				// (how it moves: its velocity, or where it was a frame ago if that says more. The hero under the player's
				// own hand, 2026-12-10: "I didn't see the water reacting to my character")
				FVector Vel = Unit->GetVelocity();
				FVector& Last = UnitLast.FindOrAdd(Unit->GetUniqueID(), Feet);
				const FVector Moved = (Feet - Last) / FMath::Max(DeltaSeconds, 0.001f);
				Last = Feet;
				if (Moved.SizeSquared2D() > Vel.SizeSquared2D() && Moved.SizeSquared2D() < FMath::Square(1500.f))
				{
					Vel = Moved;
				}
				if (Vel.SizeSquared2D() < FMath::Square(22.f))
				{
					// (2026-12-10, the owner, of the hero at Lanternwick Falls' great waterfall: "the water should expand
					// and react naturally") STANDING IN A CURRENT: a river runs past a unit that stands in it, parts round
					// its legs and closes behind them. Near the camera, in water over the ankle where the shore map
					// knows a current: the same points as a wader's, pushed the way the river runs, a little smaller.
					// Still water (a lake, the sea) is left still.
					const FVector2D Flow = Look && Far < 3000.f && Depth >= 15.f && Grid->WaterLevelAt(Feet) > -1.e29f ? Look->FlowAt(FVector2D(Feet)) : FVector2D::ZeroVector;
					if (Flow.SizeSquared() < 0.02)
					{
						continue;
					}
					Vel = FVector(Flow.GetSafeNormal() * 75.0, 0.0);
					PointSize *= 0.8f;
				}
				++WadersNow;
				Found.Add({ FVector(Feet.X, Feet.Y, Water), FVector(Vel.X, Vel.Y, 0.f), PointSize, Far, true });
				if (bDemoWater)
				{
					WadersForSplash.Add({ Unit->GetUniqueID(), FVector(Feet.X, Feet.Y, Water), Far, Unit == HeroNow, Unit->GetCapsuleComponent() });
				}
			}
		}
		// ---- the shore's lapping, in the hero's views: still water within three metres of the shore round the camera,
		// as each wave comes in (the same phase as the material's wash), moving shorewards
		ShoreNow = 0;
		if (bOnFoot && Set->ShoreLap > 0 && Grid && Grid->IsBuilt())
		{
			// (2026-12-10, walking the beach: round the played hero's FEET, within what one simulation holds of him. They
			// were taken within 13 m of the CAMERA: behind the hero's back they started both simulations the water has a
			// place for some way off along the shore and kept them, and his own steps at the waterline had none)
			const APlayerController* PC = GetWorld()->GetFirstPlayerController();
			const AVLKing* Hero = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
			const FVector LapAt = Hero ? Hero->GetFeet() : EyeAt;
			const float Reach = FMath::Min(Set->ShoreLapDistance * 100.f, Hero ? 800.f : BIG_NUMBER);
			const float Time = float(GetWorld()->GetTimeSeconds());
			for (int32 n = 0; n < Set->ShoreLap; ++n)
			{
				const float A = FMath::FRandRange(0.f, 2.f * PI), R = Reach * FMath::Sqrt(FMath::FRand());
				const FVector2D P(LapAt.X + FMath::Cos(A) * R, LapAt.Y + FMath::Sin(A) * R);
				const float D = Look->ShoreDistance(P);
				if (D < 15.f || D > 330.f || Look->FlowAt(P).SizeSquared() > 0.02)
				{
					continue;
				}
				// (the wave that is coming in there now: only its rising half laps)
				if (FMath::Sin(2.f * PI * (Time / Set->WashPeriod + D / Set->WashLen)) < 0.25f)
				{
					continue;
				}
				const float Water = Grid->WaterLevelAt(FVector(P.X, P.Y, 0.f));
				if (Water < -1.e29f || FMath::Abs(Water - float(LapAt.Z)) > 600.f)
				{
					continue;
				}
				// (shorewards: down the distance to the shore)
				const FVector2D Grad(Look->ShoreDistance(P + FVector2D(130.f, 0.f)) - Look->ShoreDistance(P - FVector2D(130.f, 0.f)),
					Look->ShoreDistance(P + FVector2D(0.f, 130.f)) - Look->ShoreDistance(P - FVector2D(0.f, 130.f)));
				const FVector2D In = -Grad.GetSafeNormal();
				if (In.IsNearlyZero())
				{
					continue;
				}
				++ShoreNow;
				Found.Add({ FVector(P.X, P.Y, Water), FVector(In.X, In.Y, 0.f) * 110.f, Set->ShorePointSize, float(FVector2D::Distance(P, FVector2D(EyeAt))) + 400.f, false });
			}
		}
		// ---- BOATS (the owner, 10 Dec 2026: "a bow wave and a wake trailing behind ... ripples when they turn or stop ...
		// a disturbance when docking ... a sinking ship churning the water as it goes down"). Each is points of the hull
		// written to the simulation with the way the water is pushed there. All of it from where this game's own copy of
		// the ship was a frame ago and what it says of itself (landed, afloat), so the joining game shows the same from
		// the host's replicated ships and nothing new replicates.
		if (const UVLFleet* Fleet = UVLFleet::Get(this))
		{
			const float Sea = Fleet->GetSeaZ();
			for (const TWeakObjectPtr<AVLTroopShip>& W : Fleet->GetShips())
			{
				const AVLTroopShip* Ship = W.Get();
				if (!Ship)
				{
					continue;
				}
				const FVector At = Ship->GetActorLocation();
				const FTransform T = Ship->GetActorTransform();
				const float Yaw = float(Ship->GetActorRotation().Yaw);
				FShipWater& St = ShipState.FindOrAdd(Ship->GetUniqueID());
				if (!St.bMet)
				{
					St.bMet = true;
					St.Last = At;
					St.Yaw = Yaw;
					St.bLanded = Ship->IsLanded();
					St.SinkT = Ship->IsAfloat() ? -1.f : 1.e6f;        // (met already going down or sunk: nothing to show)
				}
				// (a ship is moved by the fleet, not by a movement component: its way is where it was a frame ago; a jump
				// is no way: a mooring, a load, a berth taken at once)
				const float Dt = FMath::Max(DeltaSeconds, 0.001f);
				FVector Vel = (At - St.Last) / Dt;
				Vel.Z = 0.f;
				float Turn = FMath::FindDeltaAngleDegrees(St.Yaw, Yaw) / Dt;
				St.Last = At;
				St.Yaw = Yaw;
				float Speed = float(Vel.Size());
				if (Speed > 4000.f || FMath::Abs(Turn) > 240.f)
				{
					Vel = FVector::ZeroVector;
					Speed = Turn = 0.f;
				}
				const bool bAfloat = Ship->IsAfloat();
				// what it has just done
				if (!bAfloat)
				{
					St.SinkT = St.SinkT < 0.f ? 0.f : St.SinkT + DeltaSeconds;
				}
				if (Speed > 250.f)
				{
					St.SinceWay = 0.f;
					St.StopT = -1.f;
				}
				else
				{
					St.SinceWay += DeltaSeconds;
					if (Speed < 70.f && St.SinceWay < 2.5f && St.StopT < 0.f)
					{
						St.StopT = 0.f;                 // it has lost its way: the water it carried runs on round it
					}
				}
				if (St.StopT >= 0.f)
				{
					St.StopT += DeltaSeconds;
					if (St.StopT > Set->BoatStopSeconds || St.SinceWay > 2.5f + Set->BoatStopSeconds)
					{
						St.StopT = -1.f;
						St.SinceWay = 100.f;
					}
				}
				if (Ship->IsLanded() != St.bLanded)
				{
					St.bLanded = Ship->IsLanded();
					St.DockT = St.bLanded ? 0.f : -1.f;   // come to rest in its berth, the gangplank out
				}
				else if (St.DockT >= 0.f)
				{
					St.DockT += DeltaSeconds;
					if (St.DockT > Set->BoatDockSeconds)
					{
						St.DockT = -1.f;
					}
				}
				const float Far = float(FVector::Dist(EyeAt, At));
				if (Far > BoatReach || Ship->IsHidden() || UVLFog::HidesActor(Ship))
				{
					continue;
				}
				const FVLShipPlan& Plan = Ship->Plan();
				const FVector Fwd = T.GetUnitAxis(EAxis::X).GetSafeNormal2D(), Right = T.GetUnitAxis(EAxis::Y).GetSafeNormal2D();
				const float Size = Set->BoatPointSize;
				const int32 Before = Found.Num();
				auto Add = [&](float X, float Y, const FVector& V, float Scale)
				{
					const FVector P = At + Fwd * X + Right * Y;
					Found.Add({ FVector(P.X, P.Y, Sea), FVector(V.X, V.Y, 0.f), Size * Scale, Far, false, true });
				};
				if (!bAfloat)
				{
					// GOING DOWN: the water over the hull's length churns and is thrown out from it, less as it goes
					if (St.SinkT <= Set->BoatSinkSeconds)
					{
						const float K = 1.f - St.SinkT / Set->BoatSinkSeconds;
						for (int32 n = 0; n < Set->BoatChurn; ++n)
						{
							const float A = FMath::FRandRange(0.f, 2.f * PI);
							Add(FMath::FRandRange(Plan.SternX, Plan.StemX), FMath::FRandRange(-Plan.HalfBeam, Plan.HalfBeam),
								FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * FMath::FRandRange(90.f, 320.f) * (0.35f + 0.65f * K), 1.3f);
						}
					}
				}
				else
				{
					const bool bAhead = FVector::DotProduct(Vel, Fwd) >= 0.f;
					const float Lead = bAhead ? Plan.StemX : Plan.SternX, Trail = bAhead ? Plan.SternX : Plan.StemX, In = bAhead ? -1.f : 1.f;
					if (Speed > 25.f)
					{
						// UNDER WAY. The bow wave: the water the stem parts is thrown out to either side and a little ahead; the
						// shoulders push it aside; astern it closes in behind the hull, churned (the wake)
						Add(Lead - In * 40.f, 0.f, Vel * 0.9f, 0.9f);
						Add(Lead + In * 70.f, Plan.HalfBeam * 0.45f, Vel * 0.55f + Right * (Speed * 1.0f), 1.1f);
						Add(Lead + In * 70.f, -Plan.HalfBeam * 0.45f, Vel * 0.55f - Right * (Speed * 1.0f), 1.1f);
						Add(Lead * 0.45f, Plan.HalfBeam, Vel * 0.3f + Right * (Speed * 0.4f), 0.9f);
						Add(Lead * 0.45f, -Plan.HalfBeam, Vel * 0.3f - Right * (Speed * 0.4f), 0.9f);
						const float J = FMath::FRandRange(-0.5f, 0.5f);
						Add(Trail, Plan.HalfBeam * 0.45f, Vel * -0.18f - Right * (Speed * (0.22f + 0.2f * J)), 1.15f);
						Add(Trail, -Plan.HalfBeam * 0.45f, Vel * -0.18f + Right * (Speed * (0.22f - 0.2f * J)), 1.15f);
					}
					if (FMath::Abs(Turn) >= Set->BoatTurnFrom)
					{
						// TURNING: the bow swings one way and the stern the other, each pushing the water on that side
						const float W2 = FMath::DegreesToRadians(Turn);
						for (const float X : { Plan.StemX * 0.8f, Plan.SternX * 0.8f })
						{
							const float Swing = FMath::Clamp(W2 * X, -600.f, 600.f);      // cm/s to the hull's right there
							Add(X, FMath::Sign(Swing) * Plan.HalfBeam * 0.9f, Right * Swing * 1.2f + Vel * 0.3f, 1.f);
						}
					}
					if (St.StopT >= 0.f)
					{
						// LOSING ITS WAY: the wave it carried runs on past the bow and out from its sides
						const float K = 1.f - St.StopT / Set->BoatStopSeconds;
						Add(Lead + In * -40.f, 0.f, Fwd * (-In * 330.f * K), 1.f);
						for (int32 n = 0; n < 2; ++n)
						{
							const float Sd = n == 0 ? 1.f : -1.f;
							Add(FMath::FRandRange(Plan.SternX, Plan.StemX) * 0.9f, Sd * Plan.HalfBeam, (Right * Sd * 0.85f + Fwd * (-In * 0.5f)) * (260.f * K), 0.9f);
						}
					}
					if (St.DockT >= 0.f)
					{
						// SETTLED IN ITS BERTH: the water caught between the hull and the land slops along that side
						const float K = 1.f - St.DockT / Set->BoatDockSeconds;
						const float Sd = FVector::DotProduct(Ship->GetLandPoint() - At, Right) >= 0.f ? 1.f : -1.f;
						for (int32 n = 0; n < 3; ++n)
						{
							const float Along = FMath::FRandRange(-1.f, 1.f);
							Add(FMath::Lerp(Plan.SternX, Plan.StemX, 0.5f + 0.4f * Along), Sd * (Plan.HalfBeam + 30.f), (Right * Sd * 0.6f + Fwd * Along) * (240.f * K), 0.8f);
						}
					}
				}
				BoatsNow += Found.Num() > Before ? 1 : 0;
			}
		}
	}
	// ---- the simulations: each of the material's places has one where there is a disturber it does not hold yet,
	// the nearest to the camera first; a simulation follows what it holds; one that holds nothing is let go
	// (how many: the settings' by the Graphics preset's share of the simulations, vl.Ninja.Sims: one on Low)
	const int32 Places = bOn ? FMath::Clamp(FMath::CeilToInt32(float(Set->MaxWaterSims) * FMath::Clamp(CVarSims.GetValueOnGameThread(), 0.f, 1.f)), 0, 2) : 0;
	// (11 Dec 2026: on a DemoWaterMaps map the waders' water is the demo's own area water, WadeArea, where the template level has it)
	const EVLNinjaSim WaderKind = bDemoWater && Sims.ContainsByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::WadeArea; }) ? EVLNinjaSim::WadeArea : EVLNinjaSim::Water;
	const FSim* Proto = Sims.FindByPredicate([WaderKind](const FSim& S) { return S.Kind == WaderKind; });
	const FSim* ProtoSea = Sims.FindByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::Sea; });
	const float HalfWater = Proto ? float(Proto->Extent.X) : 1200.f;
	const float HalfSea = ProtoSea ? float(ProtoSea->Extent.X) : HalfWater;
	Found.Sort([](const FDisturber& A, const FDisturber& B) { return A.Far < B.Far; });
	TArray<bool, TInlineAllocator<64>> Held;
	Held.Init(false, Found.Num());
	for (int32 i = 0; i < 2; ++i)
	{
		FWater& W = Waters[i];
		FSim* S = Find(W.Handle);
		if (W.Handle != 0 && !S)
		{
			W = FWater();
		}
		if (W.Handle == 0)
		{
			continue;
		}
		// what it holds: its middle goes to theirs, gently (the fluid stays where it is in the world: the product
		// scrolls its buffers under a container that moves)
		FVector Sum = FVector::ZeroVector, Way = FVector::ZeroVector, SumReal = FVector::ZeroVector;
		W.Members = 0;
		int32 Real = 0;        // (2026-12-10) the waders and hulls among them: its middle is theirs; the shore's lapping only rides along
		const float Hold = W.Half * 0.72f;
		for (int32 k = 0; k < Found.Num(); ++k)
		{
			if (!Held[k] && FVector::DistSquared2D(Found[k].At, W.At) < FMath::Square(Hold) && FMath::Abs(Found[k].At.Z - W.At.Z) < 120.f)
			{
				Held[k] = true;
				Sum += Found[k].At;
				if (Found[k].bWader || Found[k].bBoat)
				{
					SumReal += Found[k].At;
					++Real;
				}
				Way += Found[k].bBoat ? Found[k].Velocity : FVector::ZeroVector;
				++W.Members;
			}
		}
		if (W.Members > 0 && i < Places)
		{
			// (a boat's: its middle lies a little astern of the hulls it holds, so more of the wake is in it than of the
			// water ahead; and it keeps up with a ship under full sail)
			FVector Want = Real > 0 ? SumReal / float(Real) : Sum / float(W.Members);
			Way /= float(W.Members);
			Want -= Way.GetSafeNormal2D() * (W.Half * 0.12f * FMath::Clamp(float(Way.Size2D()) / 400.f, 0.f, 1.f));
			W.At = FMath::VInterpConstantTo(W.At, FVector(Want.X, Want.Y, W.At.Z), DeltaSeconds, W.bSea ? 1500.f : 900.f);
			W.Idle = 0.f;
			S->Left = FMath::Max(S->Left, Set->WaterLinger + FadeSeconds);
			if (AActor* A = S->Actor.Get())
			{
				A->SetActorLocation(W.At, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
		else
		{
			W.Idle += DeltaSeconds;
		}
		W.Level = FMath::FInterpConstantTo(W.Level, (W.Idle < Set->WaterLinger && i < Places) ? 1.f : 0.f, DeltaSeconds, W.Idle > 0.f ? 0.5f : 1.5f);
		const UNiagaraComponent* C = S->Comp.Get();
		if (C) { CacheCompProps(C->GetClass()); }
		UTexture* Target = (C && PropRTVelDen) ? Cast<UTexture>(PropRTVelDen->GetObjectPropertyValue_InContainer(C)) : nullptr;
		// (where the simulation's buffers really are: the Blueprint's own word for it)
		FVector Middle = W.At;
		if (C && PropSimPos) { Middle = *PropSimPos->ContainerPtrToValuePtr<FVector>(C); }
		else { ReadVector(C, TEXT("SimulationPosition"), Middle); }
		const float Strength = W.Level * Set->WaterStrength * FMath::Max(CVarWaterStrength.GetValueOnGameThread(), 0.f);
		Look->SetSimPatch(i, (Target && Strength > 0.01f) ? Target : nullptr, FLinearColor(float(Middle.X) - W.Half, float(Middle.Y) - W.Half, 0.5f / W.Half, 0.5f / W.Half), Strength, W.bSea ? 2 : 1);
		if (W.Level <= 0.f && W.Idle > Set->WaterLinger)
		{
			Keep(W.Handle, 0.f);
			W = FWater();
		}
	}
	for (int32 i = 0; i < Places; ++i)
	{
		FWater& W = Waters[i];
		if (W.Handle != 0)
		{
			continue;
		}
		const int32 k = Held.IndexOfByKey(false);
		if (k == INDEX_NONE)
		{
			break;
		}
		// (a boat's point: the Sea, 48 m, where the template level has it; a wader's, the shore's: Water)
		W.At = Found[k].At;
		W.bSea = Found[k].bBoat && ProtoSea != nullptr;
		W.Half = W.bSea ? HalfSea : HalfWater;
		W.Handle = Show(W.bSea ? EVLNinjaSim::Sea : WaderKind, W.At, Set->WaterLinger + FadeSeconds);
		if (W.Handle == 0)
		{
			W = FWater();
			break;
		}
		++WatersStarted;
		for (int32 j = 0; j < Found.Num(); ++j)
		{
			Held[j] = Held[j] || FVector::DistSquared2D(Found[j].At, W.At) < FMath::Square(W.Half * 0.72f);
		}
	}
	if (!bOn && Look)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			if (Waters[i].Handle != 0)
			{
				Look->SetSimPatch(i, nullptr, FLinearColor(0.f, 0.f, 0.f, 0.f), 0.f, 1);
				Keep(Waters[i].Handle, 0.f);
				Waters[i] = FWater();
			}
		}
	}
	// ---- (DemoWaterMaps) the Niagara systems the demo setups carry, and the whitewater given to them, are told where
	// their simulation is every frame (the product's Blueprint does so for its own; the whitewater is the game's copy)
	if (bDemoWater)
	{
		for (const FSim& S : Sims)
		{
			if (S.Handle == 0 || (S.Kind != EVLNinjaSim::WadeArea && S.Kind != EVLNinjaSim::Wade))
			{
				continue;
			}
			const UNiagaraComponent* C = S.Comp.Get();
			FVector Middle = S.Actor.IsValid() ? S.Actor->GetActorLocation() : FVector::ZeroVector;
			if (C && PropSimPos) { Middle = *PropSimPos->ContainerPtrToValuePtr<FVector>(C); }
			TInlineComponentArray<UNiagaraComponent*> Extra(S.Actor.Get());
			for (UNiagaraComponent* E : Extra)
			{
				if (E && E != C && E->ComponentHasTag(TEXT("VLWhitewater")))
				{
					// (its targets too: a copy made after the product's Blueprint bound its own systems)
					if (C && PropRTVelDen)
					{
						if (UTexture* T = Cast<UTexture>(PropRTVelDen->GetObjectPropertyValue_InContainer(C)))
						{
							UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaVelocityDensityBuffer"), T);
						}
					}
					if (C && PropRTPressure)
					{
						if (UTexture* T = Cast<UTexture>(PropRTPressure->GetObjectPropertyValue_InContainer(C)))
						{
							UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaPressureDivergenceBuffer"), T);
						}
					}
					if (C && PropRTPainter)
					{
						if (UTexture* T = Cast<UTexture>(PropRTPainter->GetObjectPropertyValue_InContainer(C)))
						{
							UNiagaraFunctionLibrary::SetTextureObject(E, TEXT("NinjaPaintBuffer"), T);
						}
					}
					E->SetVariableVec3(TEXT("TraceMeshPos"), Middle);
					E->SetVariableVec4(TEXT("TraceMeshPosDouble"), FVector4(Middle, 1.0));
					E->SetVariableVec3(TEXT("TraceMeshSize"), FVector(S.Extent.X / 50.0, S.Extent.Y / 50.0, 1.0));
				}
			}
		}
	}
	// ---- this frame's points: every disturber a simulation holds
	for (int32 k = 0; k < Found.Num(); ++k)
	{
		if (Held[k] && Found[k].bWader && bDemoWater && CVarDemoPoints.GetValueOnGameThread() == 0)
		{
			continue;       // (the demo's water finds its waders itself, by overlap, as the demo's does its character)
		}
		if (Held[k] && Found[k].bWader)
		{
			// (a wader's two legs, and the water it pushes ahead: a bow wave before it and a wake that closes behind)
			const FVector Way = Found[k].Velocity.GetSafeNormal2D();
			const FVector Side(-Way.Y, Way.X, 0.f);
			Point(Found[k].At + Side * 13.f, Found[k].Velocity + Side * 60.f, Found[k].Size);
			Point(Found[k].At - Side * 13.f, Found[k].Velocity - Side * 60.f, Found[k].Size);
			Point(Found[k].At + Way * 22.f, Found[k].Velocity * 1.3f, Found[k].Size * 0.8f);
		}
		else if (Held[k])
		{
			Point(Found[k].At, Found[k].Velocity, Found[k].Size);
		}
	}
	// ---- (DemoWaterMaps) the demo's character splash at the nearest waders' legs
	if (bDemoWater)
	{
		RegisterWaders(bOn && Places > 0, WadersForSplash);
		TickWadeSplash(DeltaSeconds, bOn && Places > 0, bOnFoot, WadersForSplash);
	}
	// ---- the falls near the camera: each of the nearest has its FluidNinja setup (chosen twice a second)
	WaterClock -= DeltaSeconds;
	if (WaterClock <= 0.f)
	{
		WaterClock = 0.5f;
		TArray<FVLFall> All;
		const UVLWaterGen2* Gen2 = UVLWaterGen2::Get(this);
		if (bOn && Gen2 && Set->FallMistDistance > 0.f)
		{
			Gen2->ListFalls(All);
		}
		const float Reach = Set->FallMistDistance * 100.f;
		All.RemoveAll([&](const FVLFall& F) { return F.Height < 50.f || FVector::DistSquared(EyeAt, F.Foot) > FMath::Square(Reach); });
		auto FallScore = [&](const FVLFall& F)
		{
			const FVector To = F.Foot - EyeAt;
			const double DSq = To.SizeSquared();
			const bool bFront = FVector::DotProduct(To, EyeFwd) >= 0.0;
			return bFront ? DSq : DSq * 4.0;
		};
		All.Sort([&](const FVLFall& A, const FVLFall& B) { return FallScore(A) < FallScore(B); });
		All.SetNum(FMath::Min(All.Num(), FMath::Max(bOnFoot ? Set->MaxFallsOnFoot : Set->MaxFalls, 0)), EAllowShrinking::No);
		// those no longer among the nearest (the camera moved on), or whose simulations were taken back
		for (int32 i = FallSetups.Num() - 1; i >= 0; --i)
		{
			FFallSetup& F = FallSetups[i];
			const bool bStill = All.ContainsByPredicate([&F](const FVLFall& X) { return FVector::DistSquared(X.Foot, F.Foot) < 1.f; });
			const bool bLost = (F.Face != 0 && !Find(F.Face)) || (F.Pool != 0 && !Find(F.Pool)) || (F.Face == 0 && F.Pool == 0);
			if (!bStill || bLost)
			{
				StopFall(F);
				FallSetups.RemoveAtSwap(i);
			}
		}
		for (const FVLFall& X : All)
		{
			if (FallSetups.ContainsByPredicate([&X](const FFallSetup& F) { return FVector::DistSquared(X.Foot, F.Foot) < 1.f; }))
			{
				continue;
			}
			// (falls are scenery: they leave the budget's last simulations to the battle's bursts, as fires do)
			if (NumRunning() + 3 > Budget(bOnFoot) - Set->KeptForBursts)
			{
				break;
			}
			FFallSetup F;
			F.Foot = X.Foot;
			F.Yaw = X.Yaw;
			F.Height = X.Height;
			F.Width = X.Width;
			const FVector Flow = FRotator(0.f, X.Yaw, 0.f).Vector();
			const FVector Across = FVector::CrossProduct(FVector::UpVector, Flow);
			// the churn on the pool: flat, its long side running on from the foot the way the water runs
			if (const FSim* Proto2 = Sims.FindByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::FallPool; }))
			{
				F.Pool = Show(EVLNinjaSim::FallPool, X.Foot + Flow * (float(Proto2->Extent.X) * 0.62f) + FVector(0.f, 0.f, 6.f), 4.f);
				Tint(F.Pool, Set->MistDense, Set->MistThin);
				if (FSim* S = Find(F.Pool))
				{
					if (AActor* A = S->Actor.Get())
					{
						A->SetActorRotation(FRotator(0.f, X.Yaw, 0.f), ETeleportType::TeleportPhysics);
					}
				}
			}
			// the fall itself, from two metres up: a sheet stood on its face, its long side down, its top at the crest
			if (X.Height >= 200.f)
			{
				if (const FSim* Proto3 = Sims.FindByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::FallFace; }))
				{
					const FVector Middle = X.Foot + Flow * 22.f + FVector(0.f, 0.f, X.Height - float(Proto3->Extent.X) * 0.92f);
					F.Face = Show(EVLNinjaSim::FallFace, Middle, 4.f);
					Tint(F.Face, Set->MistDense, Set->MistThin);
					if (FSim* S = Find(F.Face))
					{
						if (AActor* A = S->Actor.Get())
						{
							A->SetActorRotation(FRotationMatrix::MakeFromXY(-FVector::UpVector, Across).Rotator(), ETeleportType::TeleportPhysics);
						}
					}
				}
			}
			// under a great fall: the mist, and the spray thrown up into it
			if (X.Height >= 400.f)
			{
				F.Mist = StartFire(X.Foot + FVector(0.f, 0.f, 60.f), FMath::Clamp(X.Height / 600.f, 0.6f, 1.6f), false, &Set->MistDense, &Set->MistThin);
			}
			if (F.Face != 0 || F.Pool != 0)
			{
				FallSetups.Add(F);
				++FallsStarted;
			}
			else
			{
				StopFall(F);
			}
		}
	}
	// ---- every frame: each fall's simulations are kept, and fed along its crest and its foot
	const float Feed = Set->FallAmount;
	for (FFallSetup& F : FallSetups)
	{
		const FVector Flow = FRotator(0.f, F.Yaw, 0.f).Vector();
		const FVector Across = FVector::CrossProduct(FVector::UpVector, Flow);
		const float Wide = FMath::Clamp(F.Width * 0.5f, 60.f, 380.f);
		for (const int32 Handle : { F.Face, F.Pool })
		{
			if (FSim* S = Find(Handle))
			{
				S->Left = FMath::Max(S->Left, FadeSeconds + 1.5f);
			}
		}
		if (Feed <= 0.f)
		{
			continue;
		}
		const int32 N = FMath::Clamp(FMath::RoundToInt(F.Width / 90.f * Feed), 3, 12);
		for (int32 k = 0; k < N; ++k)
		{
			const float U = (float(k) + FMath::FRand()) / float(N) * 2.f - 1.f;
			if (F.Face != 0)
			{
				// the water going over the crest: down the face
				Point(F.Foot + Flow * 22.f + Across * (U * Wide) + FVector(0.f, 0.f, F.Height - FMath::FRandRange(0.f, 60.f)), FVector(0.f, 0.f, -FMath::FRandRange(500.f, 800.f)), 16.f);
			}
			if (F.Pool != 0)
			{
				// where it strikes the pool: thrown out the way the water runs, and a little to the sides
				Point(F.Foot + Flow * FMath::FRandRange(20.f, 110.f) + Across * (U * Wide) + FVector(0.f, 0.f, 8.f),
					Flow * FMath::FRandRange(180.f, 420.f) + Across * (U * 140.f), 22.f);
			}
		}
		if (F.Mist != 0 && FMath::FRand() < 0.5f)
		{
			// the spray: thrown up out of the foot into the mist
			Point(F.Foot + Across * FMath::FRandRange(-Wide, Wide) + FVector(0.f, 0.f, FMath::FRandRange(20.f, 160.f)),
				FVector(FMath::FRandRange(-80.f, 80.f), FMath::FRandRange(-80.f, 80.f), FMath::FRandRange(250.f, 520.f)) + Flow * 120.f, 14.f);
		}
	}
}

int32 UVLNinja::SetSetupFxParameter(FName Template, FName Parameter, float Value, FName OnlyTag)
{
	int32 Count = 0;
	for (const FSim& S : Sims)
	{
		if (S.Name == Template && S.Actor.IsValid())
		{
			TInlineComponentArray<UNiagaraComponent*> Extra(S.Actor.Get());
			for (UNiagaraComponent* E : Extra)
			{
				if (E && E != S.Comp.Get() && (OnlyTag.IsNone() || E->ComponentHasTag(OnlyTag)))
				{
					E->SetVariableFloat(Parameter, Value);
					++Count;
				}
			}
		}
	}
	return Count;
}

int32 UVLNinja::SetSetupFxMaterial(FName Template, FName Parameter, UMaterialInterface* Material)
{
	int32 Count = 0;
	for (const FSim& S : Sims)
	{
		if (S.Name == Template && S.Actor.IsValid())
		{
			TInlineComponentArray<UNiagaraComponent*> Extra(S.Actor.Get());
			for (UNiagaraComponent* E : Extra)
			{
				if (E && E != S.Comp.Get())
				{
					E->SetVariableMaterial(Parameter, Material);
					++Count;
				}
			}
		}
	}
	return Count;
}

void UVLNinja::RegisterWaders(bool bOn, const TArray<FWader>& Waders)
{
	// (11 Dec 2026, Baal-Perazim) WHO DISTURBS THE DEMO'S WATER is found the product's way: its NinjaLive actor registers
	// every body whose overlap with its interaction volume begins (and drops it when it ends), and its component brushes
	// the water with each registered body as it moves, sized by the body (PrimitiveObjBrushSize). The game's units do
	// not report overlaps (AVLKing turns them off: nothing listened, and it costs every move a query), so the waders
	// near the camera that a setup could hold are made to, the played hero first, at most MaxInteractingWaders; the
	// rest are let go again. (Their capsules are Pawns, one of the demo's object types.)
	const int32 Most = bOn ? FMath::Max(GetDefault<UVLNinjaSettings>()->MaxInteractingWaders, 0) : 0;
	TArray<const FWader*, TInlineAllocator<64>> Want;
	for (const FWader& W : Waders)
	{
		if (W.Body && W.Far < GetDefault<UVLNinjaSettings>()->WadeDistance * 100.f)
		{
			Want.Add(&W);
		}
	}
	Want.Sort([](const FWader& A, const FWader& B) { return A.bHero != B.bHero ? A.bHero : A.Far < B.Far; });
	Want.SetNum(FMath::Min(Want.Num(), Most), EAllowShrinking::No);
	for (int32 i = Interacting.Num() - 1; i >= 0; --i)
	{
		UPrimitiveComponent* C = Interacting[i].Get();
		if (!C || !Want.ContainsByPredicate([C](const FWader* W) { return W->Body == C; }))
		{
			if (C)
			{
				C->SetGenerateOverlapEvents(false);
				C->UpdateOverlaps();            // (its overlaps end: the product drops it from its lists)
			}
			Interacting.RemoveAtSwap(i);
		}
	}
	for (const FWader* W : Want)
	{
		if (!Interacting.Contains(W->Body))
		{
			W->Body->SetGenerateOverlapEvents(true);
			W->Body->UpdateOverlaps();
			Interacting.Add(W->Body);
		}
	}
}

void UVLNinja::TickWadeSplash(float DeltaSeconds, bool bOn, bool bOnFoot, const TArray<FWader>& Waders)
{
	// (11 Dec 2026, Baal-Perazim) THE DEMO'S CHARACTER SPLASH. The product's demo parents a 20 m simulation with its
	// NS_WaterSplash_Local to its character (Water_Sparse_Sea_Quiet's NinjaLive_Niagara): drops thrown up where the legs
	// move the water. Here the template level's Wade containers are that setup; each follows a wader as the demo's
	// follows its character: the played hero first, then the nearest wading troops (those within WadeSplashShare of one
	// another share it). The product finds the legs itself, by overlap. At most MaxWadeSplash on foot,
	// MaxWadeSplashOverhead in the overhead view, out of the shared budget of simulations; nothing further than
	// WadeSplashDistance from the camera, the played hero apart.
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	const bool bHave = Sims.ContainsByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::Wade; });
	const int32 Want = (bOn && bHave) ? FMath::Clamp(bOnFoot ? Set->MaxWadeSplash : Set->MaxWadeSplashOverhead, 0, 2) : 0;
	const float Reach = Set->WadeSplashDistance * 100.f, Share = Set->WadeSplashShare * 100.f;
	TArray<const FWader*, TInlineAllocator<32>> C;
	for (const FWader& W : Waders)
	{
		if (W.bHero || W.Far < Reach)
		{
			C.Add(&W);
		}
	}
	C.Sort([](const FWader& A, const FWader& B) { return A.bHero != B.bHero ? A.bHero : A.Far < B.Far; });
	TArray<bool, TInlineAllocator<32>> Taken;
	Taken.Init(false, C.Num());
	auto Claim = [&](int32 k)
	{
		for (int32 j = 0; j < C.Num(); ++j)
		{
			Taken[j] = Taken[j] || j == k || FVector::DistSquared2D(C[j]->At, C[k]->At) < FMath::Square(Share);
		}
	};
	auto Follow = [&](FWadeSplash& P, int32 k)
	{
		Claim(k);
		P.Follow = C[k]->Id;
		P.Idle = 0.f;
		P.At = FVector(C[k]->At.X, C[k]->At.Y, P.At.Z);       // (its plane stays where it was started)
		if (FSim* S = Find(P.Handle))
		{
			if (AActor* A = S->Actor.Get())
			{
				A->SetActorLocation(P.At, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
		Keep(P.Handle, 1.5f + FadeSeconds);
	};
	for (int32 i = 0; i < 2; ++i)
	{
		FWadeSplash& P = Splashes[i];
		if (P.Handle != 0 && !Find(P.Handle))
		{
			P = FWadeSplash();
		}
		if (P.Handle == 0)
		{
			continue;
		}
		int32 k = INDEX_NONE;
		if (i < Want)
		{
			k = C.IndexOfByPredicate([&P](const FWader* W) { return W->Id == P.Follow; });
			if (k != INDEX_NONE && (Taken[k] || FMath::Abs(float(C[k]->At.Z - P.At.Z)) > 40.f))
			{
				k = INDEX_NONE;         // (another splash has it, or it went down or up a fall: a new one is started for it)
			}
			if (k == INDEX_NONE)
			{
				// one who is near where it is: it goes on with them
				float Best = FMath::Square(Share);
				for (int32 j = 0; j < C.Num(); ++j)
				{
					const float D = float(FVector::DistSquared2D(C[j]->At, P.At));
					if (!Taken[j] && D < Best && FMath::Abs(float(C[j]->At.Z - P.At.Z)) <= 40.f)
					{
						Best = D;
						k = j;
					}
				}
			}
		}
		if (k != INDEX_NONE)
		{
			Follow(P, k);
		}
		else
		{
			P.Idle += DeltaSeconds;
			if (P.Idle > 1.5f || i >= Want)
			{
				Keep(P.Handle, 0.f);
				P = FWadeSplash();
			}
		}
	}
	for (int32 i = 0; i < Want; ++i)
	{
		FWadeSplash& P = Splashes[i];
		if (P.Handle != 0)
		{
			continue;
		}
		const int32 k = Taken.IndexOfByKey(false);
		if (k == INDEX_NONE)
		{
			break;
		}
		P.At = C[k]->At;
		P.Handle = Show(EVLNinjaSim::Wade, P.At, 1.5f + FadeSeconds);
		if (P.Handle == 0 || P.Handle == Splashes[1 - i].Handle)
		{
			P = FWadeSplash();
			Claim(k);
			continue;
		}
		++SplashesStarted;
		Follow(P, k);
	}
}

void UVLNinja::StopFall(FFallSetup& F)
{
	Keep(F.Face, 0.f);
	Keep(F.Pool, 0.f);
	StopFire(F.Mist);
	F.Face = F.Pool = 0;
}

bool UVLNinja::HasFall(const FVector& Foot) const
{
	return FallSetups.ContainsByPredicate([&Foot](const FFallSetup& F) { return FVector::DistSquared(F.Foot, Foot) < 1.f; });
}

int32 UVLNinja::StartFire(const FVector& At, float Size, bool bFlames, const FLinearColor* Dense, const FLinearColor* Thin)
{
	if (!IsOn())
	{
		return 0;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	FVector EyeAt = FVector::ZeroVector;
	bool bOnFoot = false;
	// (fires last: they leave the budget's last simulations to the bursts)
	if (!Eye(EyeAt, bOnFoot))
	{
		++FiresRefused;
		return 0;
	}
	if (NumRunning() + 1 > Budget(bOnFoot) - Set->KeptForBursts)
	{
		// (over the budget: a fire a good deal nearer the camera than the farthest one that has the fluid takes its
		// place; that one burns on in its sprites, and asks again later)
		int32 Farthest = INDEX_NONE;
		double FarthestSq = 0.0;
		for (int32 i = 0; i < Fires.Num(); ++i)
		{
			const double DSq = FVector::DistSquared(EyeAt, Fires[i].At);
			if (DSq > FarthestSq)
			{
				FarthestSq = DSq;
				Farthest = i;
			}
		}
		if (Farthest == INDEX_NONE || FarthestSq < FVector::DistSquared(EyeAt, At) * FMath::Square(1.35))
		{
			++FiresRefused;
			return 0;
		}
		DropFire(Farthest);
		if (NumRunning() + 1 > Budget(bOnFoot) - Set->KeptForBursts)
		{
			++FiresRefused;
			return 0;
		}
	}
	const float S = FMath::Clamp(Size, 0.5f, 2.f);
	FFire F;
	// (a building in flames: the blaze, 12 m, is its one simulation. Its burning places feed it every frame,
	// UVLDestruction::TickPatches, so its flames rise from all of them and roll together; its dark smoke over the
	// flames stays the sprite column, which costs nothing of the budget: a burning building is one simulation, not
	// two, and twice as many can burn at once. With no blaze free: the fluid smoke and the small flame, as below)
	bool bBlaze = bFlames && Sims.ContainsByPredicate([](const FSim& X) { return X.Kind == EVLNinjaSim::Blaze && X.Handle == 0; });
	if (bFlames && !bBlaze)
	{
		// (every blaze is taken: the one farthest from the camera, if this fire is a good deal nearer, comes here; the
		// building it leaves burns on in its sprites)
		int32 Farthest = INDEX_NONE;
		double FarthestSq = 0.0;
		for (int32 i = 0; i < Fires.Num(); ++i)
		{
			const FSim* Has = Find(Fires[i].Flame);
			const double DSq = FVector::DistSquared(EyeAt, Fires[i].At);
			if (Has && Has->Kind == EVLNinjaSim::Blaze && DSq > FarthestSq)
			{
				FarthestSq = DSq;
				Farthest = i;
			}
		}
		if (Farthest != INDEX_NONE && FarthestSq >= FVector::DistSquared(EyeAt, At) * FMath::Square(1.35))
		{
			DropFire(Farthest);
			bBlaze = Sims.ContainsByPredicate([](const FSim& X) { return X.Kind == EVLNinjaSim::Blaze && X.Handle == 0; });
		}
	}
	if (!bBlaze)
	{
		// the smoke's pane (16 m) stands with the fire in its lower part: the column has the height to rise and bend
		const FSim* Proto = Sims.FindByPredicate([](const FSim& X) { return X.Kind == EVLNinjaSim::Smoke; });
		const float Half = Proto ? float(Proto->Extent.X) : 800.f;
		bool bJoined = false;
		F.Smoke = Show(EVLNinjaSim::Smoke, At + FVector(0.f, 0.f, Half * 0.7f), 2.f, &bJoined);
		if (F.Smoke == 0)
		{
			++FiresRefused;
			return 0;
		}
		if (!bJoined)
		{
			Tint(F.Smoke, Dense ? *Dense : Set->SmokeDense, Thin ? *Thin : Set->SmokeThin);
		}
		F.SmokeSrc = Source(EVLNinjaSrc::Smoke, At, 1.e7f, S, Set->SmokeAmount);        // (until StopFire: EndSource)
	}
	if (bFlames)
	{
		const EVLNinjaSim Kind = bBlaze ? EVLNinjaSim::Blaze : EVLNinjaSim::Fire;
		const FSim* Flame = Sims.FindByPredicate([Kind](const FSim& X) { return X.Kind == Kind; });
		const float FlameHalf = Flame ? float(Flame->Extent.X) : 200.f;
		F.Flame = Show(Kind, At + FVector(0.f, 0.f, FlameHalf * (bBlaze ? 0.42f : 0.6f)), 2.f);
		if (F.Flame != 0)
		{
			F.FlameSrc = Source(EVLNinjaSrc::Fire, At, 1.e7f, S, Set->FlameAmount);
		}
		else if (bBlaze)
		{
			++FiresRefused;
			return 0;
		}
	}
	F.Id = NextFire++;
	F.At = At;
	Fires.Add(F);
	++FiresStarted;
	return F.Id;
}

bool UVLNinja::HasSmoke(int32 Fire) const
{
	const FFire* F = Fire != 0 ? Fires.FindByPredicate([Fire](const FFire& X) { return X.Id == Fire; }) : nullptr;
	return F && F->Smoke != 0;
}

bool UVLNinja::HasFlames(int32 Fire) const
{
	const FFire* F = Fire != 0 ? Fires.FindByPredicate([Fire](const FFire& X) { return X.Id == Fire; }) : nullptr;
	return F && F->Flame != 0;
}

bool UVLNinja::IsFireActive(int32 Fire) const
{
	const FFire* F = Fire != 0 ? Fires.FindByPredicate([Fire](const FFire& X) { return X.Id == Fire; }) : nullptr;
	if (!F || F->Flame == 0)
	{
		return false;
	}
	const FSim* S = Sims.FindByPredicate([H = F->Flame](const FSim& X) { return X.Handle == H; });
	return S && !S->bViewPaused;
}

void UVLNinja::StopFire(int32& Fire)
{
	const int32 i = Fire != 0 ? Fires.IndexOfByPredicate([Fire](const FFire& X) { return X.Id == Fire; }) : INDEX_NONE;
	Fire = 0;
	if (i == INDEX_NONE)
	{
		return;
	}
	const FFire F = Fires[i];
	Fires.RemoveAtSwap(i);
	for (const TWeakObjectPtr<UNiagaraComponent>& Src : { F.SmokeSrc, F.FlameSrc })
	{
		EndSource(Src.Get());
	}
	// what is in the air thins out and drifts off before the containers are free again (another fire in the same
	// container keeps it for itself: Tick)
	const float Fade = FMath::Max(GetDefault<UVLNinjaSettings>()->SmokeFade, FadeSeconds);
	if (FSim* S = Find(F.Smoke))
	{
		S->Left = Fade;
	}
	if (FSim* S = Find(F.Flame))
	{
		S->Left = FadeSeconds + F.Hold;
	}
}

void UVLNinja::MoveSim(int32 Handle, const FVector& At)
{
	const FSim* S = Find(Handle);
	if (AActor* A = S ? S->Actor.Get() : nullptr)
	{
		A->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

int32 UVLNinja::HoldFlame(int32 Fire, float Seconds)
{
	FFire* F = Fire != 0 ? Fires.FindByPredicate([Fire](const FFire& X) { return X.Id == Fire; }) : nullptr;
	const FSim* S = F ? Find(F->Flame) : nullptr;
	const AActor* A = (S && S->Kind == EVLNinjaSim::Blaze) ? S->Actor.Get() : nullptr;
	if (!A)
	{
		return 0;
	}
	F->Hold = FMath::Max(Seconds, 0.f);
	const int32 Handle = S->Handle;
	UVLFX* Fx = UVLFX::Get(this);
	if (Fx && NumFluidLights() < GetDefault<UVLNinjaSettings>()->MaxFluidLights && !BlazeLights.ContainsByPredicate([Handle](const FBlazeLight& L) { return L.Handle == Handle; }))
	{
		FBlazeLight& L = BlazeLights.AddDefaulted_GetRef();
		L.Handle = Handle;
		L.Size = 2.2f;          // (the flare as it gives way, settling to the glow of what burns on)
		L.Settle = 1.4f;
		L.Light = Fx->AddFireLight(A->GetActorLocation(), L.Size);
		Fx->DriveFireLight(L.Light, A->GetActorLocation(), L.Size);
	}
	return Handle;
}

void UVLNinja::Tick(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay())
	{
		return;
	}
	if (!bTried)
	{
		Load();
	}
	else if (!Streaming && !bReady && !bTriedAny && CVarAnyMap.GetValueOnGameThread() != 0)
	{
		bTriedAny = true;       // (the test switch, set after the map opened)
		bTried = false;
		Load();
	}
	if (Streaming && !bReady && Sims.Num() == 0)
	{
		// (the level streams in over some frames; its actors are there once it is visible)
		// (2026-12-11, Baal-Perazim: on a large map whose assets are still coming in, or while the product's shaders
		// compile, the template level took longer than a minute; it was then dropped for the rest of the match, and the
		// map had no FluidNinja at all: no water that reacts. It is waited for as long as it takes now, looked for once
		// a second after the first minute)
		// (only on the DemoWaterMaps for now, by the owner's word that the other maps stay exactly as they are)
		const float Before = LoadWait;
		LoadWait += DeltaSeconds;
		if (!bDemoWater)
		{
			Collect();
			if (!bReady && LoadWait > 60.f)
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: the template level did not come in within a minute: no FluidNinja effects"));
				Streaming = nullptr;
			}
			return;
		}
		if (LoadWait < 60.f || FMath::FloorToInt(LoadWait) != FMath::FloorToInt(Before))
		{
			Collect();
		}
		if (!bReady && Before < 60.f && LoadWait >= 60.f)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: the template level has not come in within a minute: still waiting for it (no FluidNinja effects until then)"));
		}
		if (bReady && LoadWait >= 60.f)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("ninja: the template level came in after %.0f s"), LoadWait);
		}
		return;
	}
	if (!bReady || World->IsPaused())
	{
		return;
	}
	// switched off while it runs (vl.Ninja.Enable 0): everything is put away; whoever asked shows its sprites again
	if (CVarOn.GetValueOnGameThread() == 0)
	{
		while (Fires.Num() > 0)
		{
			DropFire(0);
		}
		for (FSim& S : Sims)
		{
			if (S.Handle != 0)
			{
				Park(S);
			}
		}
		return;
	}
	DebrisTokens = FMath::Min(DebrisTokens + DeltaSeconds * float(GetDefault<UVLNinjaSettings>()->DebrisPerSecond), 6.f);
	TickWater(DeltaSeconds);
	// a shot that has landed leaves its trail to thin out; a light goes when its blaze does, dying down as it fades
	UVLFX* Lights = UVLFX::Get(this);
	const double Now = World->GetTimeSeconds();
	for (int32 i = Trails.Num() - 1; i >= 0; --i)
	{
		if (Now - Trails[i].Seen > 0.25)
		{
			if (Lights)
			{
				Lights->RemoveFireLight(Trails[i].Light);
			}
			Keep(Trails[i].Handle, 0.f);
			Trails.RemoveAtSwap(i);
		}
	}
	for (int32 i = BlazeLights.Num() - 1; i >= 0; --i)
	{
		FBlazeLight& L = BlazeLights[i];
		L.Size = FMath::FInterpTo(L.Size, L.Settle, DeltaSeconds, 3.5f);
		if (L.Flash >= 0.f)
		{
			// (a brief glow: no blaze of its own)
			L.Flash -= DeltaSeconds;
			if (L.Flash <= 0.f)
			{
				if (Lights)
				{
					Lights->RemoveFireLight(L.Light);
				}
				BlazeLights.RemoveAtSwap(i);
			}
			continue;
		}
		const FSim* S = Find(L.Handle);
		const AActor* A = S ? S->Actor.Get() : nullptr;
		if (!A)
		{
			if (Lights)
			{
				Lights->RemoveFireLight(L.Light);
			}
			BlazeLights.RemoveAtSwap(i);
		}
		else if (Lights)
		{
			Lights->DriveFireLight(L.Light, A->GetActorLocation() - FVector(0.f, 0.f, 150.f), L.Size * FMath::Clamp(S->Left / FadeSeconds, 0.15f, 1.f));
		}
	}
	// the fires against the budget and the reach, twice a second: one the camera has left behind is let go, and with
	// more running than the view allows (the camera went from the overhead view to the hero's) the farthest are
	CullClock -= DeltaSeconds;
	FVector EyeAt = FVector::ZeroVector;
	bool bOnFoot = false;
	if (CullClock <= 0.f && Fires.Num() > 0 && Eye(EyeAt, bOnFoot))
	{
		CullClock = 0.5f;
		const float Reach = GetDefault<UVLNinjaSettings>()->Distance * 100.f * FMath::Max(CVarDistance.GetValueOnGameThread(), 0.f) * 1.15f;
		int32 Farthest = INDEX_NONE;
		double FarthestSq = 0.0;
		for (int32 i = Fires.Num() - 1; i >= 0; --i)
		{
			const double DSq = FVector::DistSquared(EyeAt, Fires[i].At);
			if (DSq > FMath::Square(double(Reach)))
			{
				DropFire(i);
				Farthest = INDEX_NONE;
				FarthestSq = 0.0;
				break;      // (one a time: the indices moved)
			}
			if (DSq > FarthestSq)
			{
				FarthestSq = DSq;
				Farthest = i;
			}
		}
		if (Farthest != INDEX_NONE && NumRunning() > Budget(bOnFoot))
		{
			DropFire(Farthest);
		}
	}
	// (a fire holds its containers for as long as it burns)
	for (const FFire& F : Fires)
	{
		for (const int32 Handle : { F.Smoke, F.Flame })
		{
			if (FSim* S = Find(Handle))
			{
				S->Left = FMath::Max(S->Left, FadeSeconds + 1.f);      // (above the fading seconds: a fire that burns is not thinning out)
			}
		}
	}
	// the embers: every blaze that burns throws them up (the owner's picture: "heavy embers"), where the blaze is now
	// (a shot's goes with it and leaves them behind); they stop as the blaze dies down
	if (Lights)
	{
		const int32 MaxEmbers = GetDefault<UVLNinjaSettings>()->MaxEmbers;
		for (int32 i = Embers.Num() - 1; i >= 0; --i)
		{
			const FSim* S = Find(Embers[i].Handle);
			const AActor* A = S ? S->Actor.Get() : nullptr;
			UNiagaraComponent* Loop = Embers[i].Loop.Get();
			if (!A || !Loop || S->bFading)
			{
				if (Loop)
				{
					Lights->StopLoop(Loop);
				}
				Embers.RemoveAtSwap(i);
			}
			else
			{
				Loop->SetWorldLocation(A->GetActorLocation() - FVector(0.f, 0.f, float(S->Extent.X) * 0.3f));
			}
		}
		for (const FSim& S : Sims)
		{
			const AActor* A = S.Actor.Get();
			if (S.Handle != 0 && S.Kind == EVLNinjaSim::Blaze && A && !S.bFading && Embers.Num() < MaxEmbers
				&& !Embers.ContainsByPredicate([&S](const FEmber& E) { return E.Handle == S.Handle; }))
			{
				if (UNiagaraComponent* Loop = Lights->StartLoop(EVLFx::BlazeEmbers, A->GetActorLocation() - FVector(0.f, 0.f, float(S.Extent.X) * 0.3f)))
				{
					FEmber& E = Embers.AddDefaulted_GetRef();
					E.Handle = S.Handle;
					E.Loop = Loop;
				}
			}
		}
	}
	const bool bViewCull = CVarViewCull.GetValueOnGameThread() != 0;
	FVector ViewAt = FVector::ZeroVector, ViewFwd = FVector::ForwardVector;
	float ViewCos = -1.f;
	bool bViewOnFoot = false;
	const bool bHasView = bViewCull && EyeCone(ViewAt, ViewFwd, ViewCos, bViewOnFoot);
	for (FSim& S : Sims)
	{
		if (S.Handle != 0)
		{
			// its last seconds: the fluid thins out by itself (and thickens again if the container is kept after all)
			const bool bFade = S.Left <= FadeSeconds;
			if (bFade != S.bFading)
			{
				S.bFading = bFade;
				if (UNiagaraComponent* C = S.Comp.Get())
				{
					CacheCompProps(C->GetClass());
					const double Val = bFade ? FMath::Min(S.Accumulation, FadeAccumulation) : S.Accumulation;
					if (PropAccum) { PropAccum->SetFloatingPointPropertyValue(PropAccum->ContainerPtrToValuePtr<void>(C), Val); }
					else { WriteNumber(C, TEXT("DensityAccumulation"), Val); }
				}
			}
			S.Left -= DeltaSeconds;
			if (S.Left <= 0.f || !S.Actor.IsValid())
			{
				Park(S);
				continue;
			}
			// Pause FluidNinja containers outside the camera view cone without parking/reinitializing them, so
			// off-screen fires and waterfalls cost zero GT/RT/GPU while resuming seamlessly before entering view.
			if (AActor* A = S.Actor.Get())
			{
				bool bWantPause = false;
				if (bHasView)
				{
					const bool bWater = S.Kind == EVLNinjaSim::Water || S.Kind == EVLNinjaSim::Sea || S.Kind == EVLNinjaSim::WadeArea || S.Kind == EVLNinjaSim::Wade;
					const double Radius = double(FMath::Max(float(S.Extent.X), 600.f)) * (bWater ? 1.6 : 1.5) + (bWater ? 2000.0 : 1200.0);
					const double CosLimit = bWater ? -0.15 : double(ViewCos);
					const FVector To = A->GetActorLocation() - ViewAt;
					const double DistSq = To.SizeSquared();
					const bool bInView = (DistSq <= Radius * Radius) || (FVector::DotProduct(To, ViewFwd) >= FMath::Sqrt(DistSq) * CosLimit - Radius);
					if (bInView)
					{
						S.OutOfViewSec = 0.f;
					}
					else
					{
						S.OutOfViewSec += DeltaSeconds;
						bWantPause = S.OutOfViewSec > 0.35f;
					}
				}
				else
				{
					S.OutOfViewSec = 0.f;
				}
				if (bWantPause != S.bViewPaused)
				{
					S.bViewPaused = bWantPause;
					A->SetActorTickEnabled(!bWantPause);
					if (UNiagaraComponent* C = S.Comp.Get())
					{
						C->SetComponentTickEnabled(!bWantPause);
						C->SetPaused(bWantPause);
					}
					for (const FFire& F : Fires)
					{
						if (F.Smoke == S.Handle)
						{
							if (UNiagaraComponent* Src = F.SmokeSrc.Get()) { Src->SetComponentTickEnabled(!bWantPause); Src->SetPaused(bWantPause); }
						}
						if (F.Flame == S.Handle)
						{
							if (UNiagaraComponent* Src = F.FlameSrc.Get()) { Src->SetComponentTickEnabled(!bWantPause); Src->SetPaused(bWantPause); }
						}
					}
				}
			}
		}
	}
	for (int32 i = Loops.Num() - 1; i >= 0; --i)
	{
		FLoop& L = Loops[i];
		L.Left -= DeltaSeconds;
		UNiagaraComponent* C = L.Comp.Get();
		if (!C || L.Left <= 0.f)
		{
			if (C)
			{
				C->Deactivate();        // (its particles live their time; the component goes back to Niagara's pool)
			}
			Loops.RemoveAtSwap(i, EAllowShrinking::No);
		}
	}
}

void UVLNinja::LogStats() const
{
	if (!bReady)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ninja: %s"), !bTried ? TEXT("not started") : (Streaming ? TEXT("the template level is still coming in") :
			(VLMaps::IsSecondGen(GetWorld()) ? TEXT("OFF (vl.Ninja.Enable 0, or no template level)") : TEXT("off: not a second-generation map"))));
		return;
	}
	FVector EyeAt = FVector::ZeroVector;
	bool bOnFoot = false;
	Eye(EyeAt, bOnFoot);
	UE_LOG(LogSovereignRealms, Log, TEXT("ninja: %d container(s) pooled, %d running now (most %d), budget %d (%s view; %d kept for bursts), reach %.0f m; fires %d burning, %d started, %d refused, %d let go (out of reach or over the budget); collapses %d shown, %d refused; fragments' dust %d shown, %d left out; bursts %d (%d points written, %d being written now); water: %d wading and %d boat(s) under way near the camera, %d simulation(s) now (%d started), %d of its points written; falls with a setup %d now (%d started); simulations started again from nothing %d; fire: %d shot trail(s) started, %d fireball(s), %d light(s) following fluid fires now"), Sims.Num(), NumRunning(), MostRunning, Budget(bOnFoot),
		bOnFoot ? TEXT("the on-foot") : TEXT("the overhead"), GetDefault<UVLNinjaSettings>()->KeptForBursts, GetDefault<UVLNinjaSettings>()->Distance * CVarDistance.GetValueOnGameThread(), Fires.Num(), FiresStarted, FiresRefused, FiresDropped, Collapses, CollapsesRefused, DebrisShown, DebrisLeftOut, BurstsWritten, PointsWritten, Bursts.Num(), WadersNow, BoatsNow, (Waters[0].Handle != 0 ? 1 : 0) + (Waters[1].Handle != 0 ? 1 : 0), WatersStarted, WaterPointsWritten, FallSetups.Num(), FallsStarted, Reinits, TrailsStarted, Fireballs, NumFluidLights());
	if (bDemoWater)
	{
		FString Extra;
		for (const FSim& S : Sims)
		{
			if (S.Kind == EVLNinjaSim::WadeArea || S.Kind == EVLNinjaSim::Wade)
			{
				TInlineComponentArray<UNiagaraComponent*> Comps(S.Actor.Get());
				for (const UNiagaraComponent* E : Comps)
				{
					if (E && E != S.Comp.Get())
					{
						// (what the product's Blueprint fed it, and what it draws: its particles now)
						int32 Particles = 0;
						const FNiagaraSystemInstanceControllerConstPtr Ctl = E->GetSystemInstanceController();
						if (const FNiagaraSystemInstance* SI = Ctl.IsValid() ? Ctl->GetSystemInstance_Unsafe() : nullptr)
						{
							for (const FNiagaraEmitterInstanceRef& Em : SI->GetEmitters())
							{
								Particles += Em->GetNumParticles();
							}
						}
						FString Fed;
						const FNiagaraParameterStore& Store = E->GetOverrideParameters();
						for (const FNiagaraVariableWithOffset& V : Store.ReadParameterVariables())
						{
							const FString N = V.GetName().ToString();
							if (V.GetType().IsDataInterface())
							{
								const UNiagaraDataInterfaceTexture* T = Cast<UNiagaraDataInterfaceTexture>(Store.GetDataInterface(V.Offset));
								Fed += FString::Printf(TEXT(" %s=%s"), *N, T ? (T->Texture ? *T->Texture->GetName() : TEXT("no texture")) : TEXT("di"));
							}
							else if (V.GetType().IsUObject())
							{
								const UObject* O = Store.GetUObject(V.Offset);
								Fed += FString::Printf(TEXT(" %s=%s"), *N, O ? *O->GetName() : TEXT("none"));
							}
							else if (V.GetType() == FNiagaraTypeDefinition::GetVec3Def() || V.GetType() == FNiagaraTypeDefinition::GetPositionDef())
							{
								const FVector3f X = Store.GetParameterValueFromOffset<FVector3f>(V.Offset);
								Fed += FString::Printf(TEXT(" %s=(%.0f %.0f %.0f)"), *N, X.X, X.Y, X.Z);
							}
							else if (V.GetType() == FNiagaraTypeDefinition::GetFloatDef())
							{
								Fed += FString::Printf(TEXT(" %s=%g"), *N, Store.GetParameterValueFromOffset<float>(V.Offset));
							}
						}
						Extra += FString::Printf(TEXT(" |  %s/%s%s%s%s, %d particles;%s"), *S.Name.ToString(), E->GetAsset() ? *E->GetAsset()->GetName() : TEXT("?"), E->IsActive() ? TEXT(" active") : TEXT(""),
							E->IsPaused() ? TEXT(" paused") : TEXT(""), S.Handle != 0 ? TEXT(" RUNNING") : TEXT(""), Particles, *Fed);
					}
				}
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ninja: the demo's water on this map (DemoWaterMaps): waders' water %s; character splashes %d now (%d started) at %s / %s;%s"),
			Sims.ContainsByPredicate([](const FSim& S) { return S.Kind == EVLNinjaSim::WadeArea; }) ? TEXT("WadeArea") : TEXT("Water (no WadeArea in the template level)"),
			(Splashes[0].Handle != 0 ? 1 : 0) + (Splashes[1].Handle != 0 ? 1 : 0), SplashesStarted, *Splashes[0].At.ToCompactString(), *Splashes[1].At.ToCompactString(), *Extra);
	}
	for (int32 k = 0; k < int32(EVLNinjaSim::Count); ++k)
	{
		int32 Have = 0, Busy = 0;
		FVector Extent = FVector::ZeroVector;
		bool bFacing = false;
		for (const FSim& S : Sims)
		{
			if (int32(S.Kind) == k)
			{
				++Have;
				Busy += S.Handle != 0 ? 1 : 0;
				Extent = S.Extent;
				bFacing = S.bCameraFacing;
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ninja sim %s: %d pooled (%.0f x %.0f x %.0f m, %s), %d running; shown %d, joined one already running %d, refused %d"), SimNames[k], Have,
			Extent.X / 50.f, Extent.Y / 50.f, Extent.Z / 50.f, bFacing ? TEXT("faces the camera") : TEXT("flat on the ground"), Busy, Shown[k], Shared[k], Refused[k]);
	}
	for (int32 k = 0; k < int32(EVLNinjaSrc::Count); ++k)
	{
		const UNiagaraSystem* Sys = Sources[k].Get();
		FString Params;
		if (Sys)
		{
			const FNiagaraUserRedirectionParameterStore& Store = Sys->GetExposedParameters();
			for (const FNiagaraVariableWithOffset& V : Store.ReadParameterVariables())
			{
				const uint8* Data = Store.GetParameterDataArray().GetData() + V.Offset;
				if (V.GetType() == FNiagaraTypeDefinition::GetFloatDef())
				{
					Params += FString::Printf(TEXT(" %s=%.3g"), *V.GetName().ToString(), *reinterpret_cast<const float*>(Data));
				}
				else
				{
					Params += FString::Printf(TEXT(" %s:%s"), *V.GetName().ToString(), *V.GetType().GetName());
				}
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ninja source %s: %s, played %d; user parameters:%s"), SrcNames[k], Sys ? *Sys->GetName() : TEXT("MISSING"), Played[k], Params.IsEmpty() ? TEXT(" none") : *Params);
	}
}
