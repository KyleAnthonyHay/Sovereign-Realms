// FluidNinja LIVE-2's simulations in the game: the template level's containers as a pool (VLNinja.h; Docs/UE59/FLUIDNINJA.md).
#include "VLNinja.h"

#include "SovereignRealms.h"
#include "VLDayNight.h"
#include "VLKing.h"
#include "VLMaps.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarOn(TEXT("vl.Ninja.Enable"), 1, TEXT("1: FluidNinja's simulations on the second-generation maps (UVLNinja: impact dust, building fire and smoke, collapse dust). 0: none, the sprite effects only (at once: what runs is put away)"));
	TAutoConsoleVariable<float> CVarSims(TEXT("vl.Ninja.Sims"), 1.f, TEXT("scales how many simulations may run at once (1: the settings' MaxSims / MaxSimsOnFoot; 0: none)"));
	TAutoConsoleVariable<float> CVarDistance(TEXT("vl.Ninja.Distance"), 1.f, TEXT("scales how far from the camera a simulation is still started (1: the settings' Distance)"));
	TAutoConsoleVariable<float> CVarDustSize(TEXT("vl.Ninja.Dust.Size"), 1.f, TEXT("scales the size of a catapult stone's dust burst"));
	TAutoConsoleVariable<float> CVarDustIntensity(TEXT("vl.Ninja.Dust.Intensity"), 1.f, TEXT("scales how much dust a catapult's stone throws up"));
	TAutoConsoleVariable<float> CVarDustSeconds(TEXT("vl.Ninja.Dust.Seconds"), 1.f, TEXT("scales how long a stone's dust is simulated"));
	TAutoConsoleVariable<float> CVarDustVariation(TEXT("vl.Ninja.Dust.Variation"), 1.f, TEXT("scales how much one burst differs from the next (0: all alike)"));
	TAutoConsoleVariable<float> CVarNightDim(TEXT("vl.Ninja.NightDim"), 0.72f, TEXT("how much of its brightness dust and smoke lose at night (their materials are unlit); 0: none"));

	const TCHAR* TemplateLevel = TEXT("/Game/FX/ninja/L_NinjaSetups");
	constexpr float ParkZ = -30000.f;           // cm: where the template level stands, under every map
	constexpr float FadeSeconds = 1.2f;         // a container let go is still shown this long (its fluid thins out)

	const TCHAR* SimNames[int32(EVLNinjaSim::Count)] = { TEXT("Fire"), TEXT("Smoke"), TEXT("Dust"), TEXT("GroundDust") };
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

	bool ReadBool(const UObject* Object, const TCHAR* Name, bool bDefault)
	{
		const FBoolProperty* P = Object ? CastField<FBoolProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		return P ? P->GetPropertyValue_InContainer(Object) : bDefault;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdNinja(TEXT("vl.Ninja"),
		TEXT("vl.Ninja: what is loaded and running. vl.Ninja show <Fire|Smoke|Dust|GroundDust> X Y Z [seconds] | src <Fire|Smoke|Burst|Puff> X Y Z [seconds] [scale] [amount] | srcset <source> <UserParameter> <value> | impact X Y Z [Dirt|Grass|Sand|Stone|Wood|Thatch] [big] | fire X Y Z | set <kind> <Property> <value> | clear"),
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
	// the product's burst throws a hundred particles gently: a stone's dust wants a short hard throw of many (found by
	// eye on Lanternwick Falls, 2026-12-09)
	auto Src = [this](EVLNinjaSrc S, const TCHAR* Parameter, float Value)
	{
		FVLNinjaSourceValue& V = SourceValues.AddDefaulted_GetRef();
		V.Source = S;
		V.Parameter = Parameter;
		V.Value = Value;
	};
	Src(EVLNinjaSrc::Burst, TEXT("SpawnRate"), 900.f);
	Src(EVLNinjaSrc::Burst, TEXT("VeloMultiplier"), 1.3f);
	Src(EVLNinjaSrc::Burst, TEXT("LifeTime"), 0.7f);
	Src(EVLNinjaSrc::Burst, TEXT("EmitSphereRadius"), 40.f);
	Src(EVLNinjaSrc::Puff, TEXT("SpawnRate"), 500.f);
	Src(EVLNinjaSrc::Puff, TEXT("VeloMultiplier"), 1.5f);
	Src(EVLNinjaSrc::Puff, TEXT("LifeTime"), 0.9f);
	Src(EVLNinjaSrc::Puff, TEXT("Cone Angle"), 38.f);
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

void UVLNinja::DropFire(int32 Index)
{
	const FFire F = Fires[Index];
	Fires.RemoveAtSwap(Index);
	for (const TWeakObjectPtr<UNiagaraComponent>& Src : { F.SmokeSrc, F.FlameSrc })
	{
		if (UNiagaraComponent* C = Src.Get())
		{
			C->Deactivate();
		}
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
	if (!World || World->GetNetMode() == NM_DedicatedServer || !VLMaps::IsSecondGen(World))
	{
		return;
	}
	if (!FPackageName::DoesPackageExist(TemplateLevel))
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: %s is missing (Tools/ninja/build_setups.py makes it): no FluidNinja effects"), TemplateLevel);
		return;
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
				FVector Metres(10.f);
				ReadVector(Comp, TEXT("ExtentsXYZ"), Metres);
				S.Extent = Metres * 50.f;
				S.bCameraFacing = ReadBool(Comp, TEXT("CameraFacing"), false);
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
	UE_LOG(LogSovereignRealms, Log, TEXT("ninja: the template level is in: %d container(s) pooled%s"), Sims.Num(), bReady ? TEXT("") : TEXT(" (NONE: no FluidNinja effects)"));
	if (bReady)
	{
		LogStats();
	}
}

void UVLNinja::Park(FSim& S)
{
	S.Handle = 0;
	S.Left = 0.f;
	if (AActor* A = S.Actor.Get())
	{
		A->SetActorHiddenInGame(true);
		A->SetActorLocation(S.Home, false, nullptr, ETeleportType::TeleportPhysics);
		A->SetActorTickEnabled(false);
		if (UNiagaraComponent* C = S.Comp.Get())
		{
			C->SetPaused(true);
			C->SetComponentTickEnabled(false);
		}
	}
}

void UVLNinja::Wake(FSim& S, const FVector& At)
{
	if (AActor* A = S.Actor.Get())
	{
		A->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		A->SetActorTickEnabled(true);
		if (UNiagaraComponent* C = S.Comp.Get())
		{
			C->SetComponentTickEnabled(true);
			C->SetPaused(false);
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
	FVector EyeAt;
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
		// (the product's sources draw their particles as an aid in its demos; here only what they write to the data
		// channel is wanted: the fluid is what is seen)
		C->SetVisibility(false, false);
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
		if (Seconds > 0.f)
		{
			FLoop& L = Loops.AddDefaulted_GetRef();
			L.Comp = C;
			L.Left = Seconds;
		}
	}
	return C;
}

UMaterialInstanceDynamic* UVLNinja::OutputMaterial(const FSim& S) const
{
	const UNiagaraComponent* C = S.Comp.Get();
	const FObjectProperty* P = C ? CastField<FObjectProperty>(C->GetClass()->FindPropertyByName(TEXT("MI_Output"))) : nullptr;
	return P ? Cast<UMaterialInstanceDynamic>(P->GetObjectPropertyValue_InContainer(C)) : nullptr;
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
	// the burst along the ground, and a smaller one thrown up out of it
	Source(EVLNinjaSrc::Burst, At + N * 40.f, 0.f, Size, Amount);
	Source(EVLNinjaSrc::Puff, At + N * 30.f, 0.f, Size * 0.8f, Amount * 0.7f);
	return true;
}

int32 UVLNinja::StartFire(const FVector& At, float Size, bool bFlames)
{
	if (!IsOn())
	{
		return 0;
	}
	const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
	FVector EyeAt;
	bool bOnFoot = false;
	// (fires last: they leave the budget's last simulations to the bursts)
	if (!Eye(EyeAt, bOnFoot) || NumRunning() + 1 > Budget(bOnFoot) - Set->KeptForBursts)
	{
		++FiresRefused;
		return 0;
	}
	const float S = FMath::Clamp(Size, 0.5f, 2.f);
	FFire F;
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
		Tint(F.Smoke, Set->SmokeDense, Set->SmokeThin);
	}
	F.SmokeSrc = Source(EVLNinjaSrc::Smoke, At, 0.f, S, Set->SmokeAmount);
	if (bFlames)
	{
		const FSim* Flame = Sims.FindByPredicate([](const FSim& X) { return X.Kind == EVLNinjaSim::Fire; });
		const float FlameHalf = Flame ? float(Flame->Extent.X) : 200.f;
		F.Flame = Show(EVLNinjaSim::Fire, At + FVector(0.f, 0.f, FlameHalf * 0.6f), 2.f);
		if (F.Flame != 0)
		{
			F.FlameSrc = Source(EVLNinjaSrc::Fire, At, 0.f, S, Set->FlameAmount);
		}
	}
	F.Id = NextFire++;
	F.At = At;
	Fires.Add(F);
	++FiresStarted;
	return F.Id;
}

bool UVLNinja::HasFlames(int32 Fire) const
{
	const FFire* F = Fire != 0 ? Fires.FindByPredicate([Fire](const FFire& X) { return X.Id == Fire; }) : nullptr;
	return F && F->Flame != 0;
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
		if (UNiagaraComponent* C = Src.Get())
		{
			C->Deactivate();
		}
	}
	// what is in the air thins out and drifts off before the containers are free again (another fire in the same
	// container keeps it for itself: Tick)
	const float Fade = GetDefault<UVLNinjaSettings>()->SmokeFade;
	if (FSim* S = Find(F.Smoke))
	{
		S->Left = Fade;
	}
	if (FSim* S = Find(F.Flame))
	{
		S->Left = FMath::Min(Fade, 2.5f);
	}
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
	if (Streaming && !bReady && Sims.Num() == 0)
	{
		// (the level streams in over some frames; its actors are there once it is visible)
		LoadWait += DeltaSeconds;
		Collect();
		if (!bReady && LoadWait > 60.f)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("ninja: the template level did not come in within a minute: no FluidNinja effects"));
			Streaming = nullptr;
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
	// the fires against the budget and the reach, twice a second: one the camera has left behind is let go, and with
	// more running than the view allows (the camera went from the overhead view to the hero's) the farthest are
	CullClock -= DeltaSeconds;
	FVector EyeAt;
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
				S->Left = FMath::Max(S->Left, 2.f);
			}
		}
	}
	for (FSim& S : Sims)
	{
		if (S.Handle != 0)
		{
			S.Left -= DeltaSeconds;
			if (S.Left <= 0.f || !S.Actor.IsValid())
			{
				Park(S);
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
	UE_LOG(LogSovereignRealms, Log, TEXT("ninja: %d container(s) pooled, %d running now (most %d), budget %d (%s view; %d kept for bursts), reach %.0f m; fires %d burning, %d started, %d refused, %d let go (out of reach or over the budget)"), Sims.Num(), NumRunning(), MostRunning, Budget(bOnFoot),
		bOnFoot ? TEXT("the on-foot") : TEXT("the overhead"), GetDefault<UVLNinjaSettings>()->KeptForBursts, GetDefault<UVLNinjaSettings>()->Distance * CVarDistance.GetValueOnGameThread(), Fires.Num(), FiresStarted, FiresRefused, FiresDropped);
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
