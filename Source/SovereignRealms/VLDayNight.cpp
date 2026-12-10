#include "VLDayNight.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCameraGround.h"
#include "VLForest.h"
#include "VLNet.h"
#include "VLTorch.h"
#include "VLTrees.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/OverlapResult.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarDayNight(TEXT("vl.DayNight"), 1, TEXT("1: day and night (the sun and the moon cross the sky, three cycles an hour). 0: every map stays as it was built (midday)"));
	TAutoConsoleVariable<int32> CVarFireflies(TEXT("vl.Fireflies"), 1, TEXT("1: a few pockets of fireflies near trees and water at night. 0: none"));
	TAutoConsoleVariable<int32> CVarFirefliesMax(TEXT("vl.Fireflies.Max"), 20, TEXT("how many pockets of fireflies may glow at once round the camera (0..24; the owner, 2026-12-03: \"more fireflies in the night ... everywhere, around the terrain\": it was 4, by trees and water only)"));

	/** The look's numbers, each with a name: `vl.DN.Set <name> <value>` changes one in a running game (for tuning). */
	TMap<FName, float>& DNTunables()
	{
		static TMap<FName, float> Map;
		return Map;
	}

	/** A level's own numbers (its sun's tags `DN:<name>=<value>`, read as the level begins, Find): they stand before the
	 *  game-wide ones for that level only, so one map can have its own light (Highcliff's golden hour) and no other map
	 *  changes. `vl.DN.Set <name>` takes the name back from the level for the rest of its game. */
	TMap<FName, float>& DNLevelTunables()
	{
		static TMap<FName, float> Map;
		return Map;
	}

	float DNSmooth(float A, float B, float X)
	{
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	/** A half sine with a broader top: up fast, long near its height, down fast (and the same below, for X in 1..2). */
	float DNArc(float X)
	{
		const float S = FMath::Sin(PI * X);
		return FMath::Sign(S) * FMath::Pow(FMath::Abs(S), 0.75f);
	}

	/** The compass bearing of a direction as the minimap has it: 0 north (the world's -Y), 90 east (+X), 180 south, 270 west. */
	float DNBearing(const FVector& Dir)
	{
		return FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(float(Dir.X), -float(Dir.Y))) + 360.f, 360.f);
	}

	TAutoConsoleVariable<int32> CVarDNCurve(TEXT("vl.DN.Curve"), 0, TEXT("1: a line in the log for every second of the day and night that passes (dncurve: what the lights, the sky, the fog, the grade and the rim are set to), to plot the cycle with (Tools/dn_curves.py)"));

	FVector DNDir(float AzDeg, float ElevDeg)
	{
		const float A = FMath::DegreesToRadians(AzDeg), E = FMath::DegreesToRadians(ElevDeg);
		return FVector(FMath::Cos(E) * FMath::Cos(A), FMath::Cos(E) * FMath::Sin(A), FMath::Sin(E));
	}

	FLinearColor DNMix(const FLinearColor& A, const FLinearColor& B, float T)
	{
		return A + (B - A) * FMath::Clamp(T, 0.f, 1.f);
	}

	uint32 DNHash(uint32 A, uint32 B)
	{
		uint32 H = A * 73856093u ^ B * 19349663u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	float DNRand(uint32 A, uint32 B)
	{
		return float(DNHash(A, B) & 0xFFFFFF) / float(0xFFFFFF);
	}

	/** vl.Time's words. */
	bool DNTimeWord(const FString& Word, float& Out)
	{
		static const TPair<const TCHAR*, float> Words[] = {
			{ TEXT("sunrise"), 0.f }, { TEXT("dawn"), 12.f }, { TEXT("morning"), 120.f }, { TEXT("start"), 210.f }, { TEXT("day"), 300.f }, { TEXT("noon"), 300.f }, { TEXT("midday"), 300.f },
			{ TEXT("afternoon"), 450.f }, { TEXT("golden"), 548.f }, { TEXT("evening"), 570.f }, { TEXT("sunset"), 592.f }, { TEXT("dusk"), 604.f },
			{ TEXT("night"), 780.f }, { TEXT("midnight"), 900.f }, { TEXT("predawn"), 1185.f } };
		for (const auto& W : Words)
		{
			if (Word.Equals(W.Key, ESearchCase::IgnoreCase))
			{
				Out = W.Value;
				return true;
			}
		}
		return false;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdDNTime(TEXT("vl.Time"),
		TEXT("vl.Time: the time of day. vl.Time <seconds 0..1200 | sunrise | morning | noon | golden | sunset | dusk | night | midnight | predawn>: jump there. vl.Time scale <x>: the cycle that many times as fast (0 holds it; 1 as usual). The host's, for both games"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLDayNight* DN = UVLDayNight::Get(World);
			if (!DN)
			{
				return;
			}
			if (Args.Num() >= 2 && Args[0].Equals(TEXT("scale"), ESearchCase::IgnoreCase))
			{
				DN->SetScale(FCString::Atof(*Args[1]));
			}
			else if (Args.Num() >= 1)
			{
				float Seconds = 0.f;
				if (!DNTimeWord(Args[0], Seconds))
				{
					Seconds = FCString::Atof(*Args[0]);
				}
				DN->SetTime(Seconds);
				if (Args.Num() >= 3 && Args[1].Equals(TEXT("scale"), ESearchCase::IgnoreCase))
				{
					DN->SetScale(FCString::Atof(*Args[2]));
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("%s"), *DN->Describe());
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDNPath(TEXT("vl.DN.Path"), TEXT("vl.DN.Path [steps 16]: where the sun and the moon stand through the cycle (compass bearing as the minimap has it, 0 north, 90 east; degrees up), a line a step"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UVLDayNight* DN = UVLDayNight::Get(World))
			{
				DN->LogPath(Args.Num() >= 1 ? FMath::Clamp(FCString::Atoi(*Args[0]), 2, 1200) : 16);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDNTune(TEXT("vl.DN.Set"), TEXT("vl.DN.Set <name> <value>: one number of the day and night's look (vl.DN.Set alone lists them)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() >= 2)
			{
				DNTunables().FindOrAdd(FName(*Args[0])) = FCString::Atof(*Args[1]);
				DNLevelTunables().Remove(FName(*Args[0]));
				return;
			}
			TArray<FName> Names;
			DNTunables().GetKeys(Names);
			Names.Sort(FNameLexicalLess());
			for (const FName& N : Names)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.DN.Set %s %g"), *N.ToString(), DNTunables()[N]);
			}
		}));
}

float VLDNTune(const TCHAR* Name, float Default)
{
	const FName Key(Name);
	const float Game = DNTunables().FindOrAdd(Key, Default);
	const float* Level = DNLevelTunables().Find(Key);
	return Level ? *Level : Game;
}

UVLDayNight* UVLDayNight::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLDayNight>() : nullptr;
}

bool UVLDayNight::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

float UVLDayNight::ReadClock() const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	return Battle ? Battle->GetClock() : 0.f;
}

void UVLDayNight::SetTime(float Seconds)
{
	UWorld* World = GetWorld();
	AVLGameState* State = World ? World->GetGameState<AVLGameState>() : nullptr;
	if (!State || !State->HasAuthority())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("vl.Time: the host's to set"));
		return;
	}
	State->DayBase = FMath::Fmod(FMath::Fmod(Seconds, CycleSeconds) + CycleSeconds, CycleSeconds);
	State->DayClockBase = ReadClock();
	State->ForceNetUpdate();
}

void UVLDayNight::SetScale(float Scale)
{
	UWorld* World = GetWorld();
	AVLGameState* State = World ? World->GetGameState<AVLGameState>() : nullptr;
	if (!State || !State->HasAuthority())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("vl.Time: the host's to set"));
		return;
	}
	const float Clock = ReadClock();
	State->DayBase = FMath::Fmod(State->DayBase + (Clock - State->DayClockBase) * State->DayScale, CycleSeconds);
	State->DayClockBase = Clock;
	State->DayScale = FMath::Clamp(Scale, 0.f, 600.f);
	State->ForceNetUpdate();
}

FString UVLDayNight::Describe() const
{
	const UWorld* World = GetWorld();
	const AVLGameState* State = World ? World->GetGameState<AVLGameState>() : nullptr;
	int32 Glowing = 0;
	FString Where;
	for (const FPocket& P : Pockets)
	{
		Glowing += P.bOn ? 1 : 0;
		if (P.bOn)
		{
			Where += FString::Printf(TEXT(" (%.0f %.0f %.0f)"), P.At.X, P.At.Y, P.At.Z);
		}
	}
	return FString::Printf(TEXT("day and night: %s, %.0f s of 1200 (%s), sun %.1f deg up bearing %.0f, moon %.1f deg up bearing %.0f (0 north, 90 east), daylight %.2f, night %.2f, scale %g, firefly pockets %d of %d%s; %s"),
		bFound ? TEXT("running") : TEXT("no sun in this level"), Time, Time < DaySeconds ? TEXT("day") : TEXT("night"), SunElev, DNBearing(SunTo), MoonElev, DNBearing(-SunTo), Light, Dark,
		State ? State->DayScale : 1.f, Glowing, Pockets.Num(), *Where, *UVLTorch::Describe(World));
}

// A LOOK BY NAME (the redesign, 2026-12-07). A level whose sun carries the tag `DayLook:Redesign` leaves its light to this
// system: its sun, sky light, atmosphere, height fog and post-process volume are placed bare (only the sun's direction
// is the level's: its midday), and their numbers are set here, each a tunable (`vl.DN.Set Rd...`, read as the level
// begins). So the look is one place for every map that asks for it, and the day's five hours all come from the same
// numbers. What the look is: Docs/UE59/REDESIGN_LOOK.md, References/StyleRefs/STYLE_GUIDE.md.
//   a blue sky     the atmosphere's blue is dim beside sunlit ground at this exposure: its luminance is raised and the sky
//                  light, which captures it, lowered to match; the sky takes no height fog; the fog is thin and low.
//   the shafts     the sun's scattering in the volumetric fog is strong (RdShafts) only for a camera near the ground
//                  (whole under RdShaftFrom, 6 m over the ground; gone at RdShaftTo, 40 m): no veil over the overview.
//   cloud shadows  a light function on the sun (M_RD_CloudShadow: blocky cloud shapes drifting over the ground), strong
//                  from the overview (RdCloudShade), faint at eye level (RdCloudShadeLow).
void UVLDayNight::ApplyLevelLook(UDirectionalLightComponent* SunC)
{
	bRedesign = Sun && Sun->ActorHasTag(TEXT("DayLook:Redesign"));
	if (!bRedesign || !SunC)
	{
		return;
	}
	SunC->SetIntensity(VLDNTune(TEXT("RdSunLux"), 5.f));
	SunC->SetLightFColor(FColor(255, uint8(VLDNTune(TEXT("RdSunG"), 240.f)), uint8(VLDNTune(TEXT("RdSunB"), 214.f))));
	SunC->SetVolumetricScatteringIntensity(VLDNTune(TEXT("RdShafts"), 6.f));
	SunC->SetLightSourceAngle(1.6f);
	SunC->SetDynamicShadowDistanceMovableLight(40000.f);
	if (USkyLightComponent* SkyC = Sky ? Sky->GetLightComponent() : nullptr)
	{
		SkyC->SetIntensity(VLDNTune(TEXT("RdSky"), 1.5f));
		SkyC->SetLightColor(FLinearColor(FColor(217, 237, 255)));
	}
	if (USkyAtmosphereComponent* Air = Atmosphere ? Atmosphere->GetComponent() : nullptr)
	{
		Air->SetSkyLuminanceFactor(FLinearColor(VLDNTune(TEXT("RdSkyR"), 2.2f), VLDNTune(TEXT("RdSkyG"), 3.6f), VLDNTune(TEXT("RdSkyB"), 6.2f)));
		Air->SetHeightFogContribution(0.f);
	}
	if (UExponentialHeightFogComponent* FogC = Fog ? Fog->GetComponent() : nullptr)
	{
		FogC->SetFogDensity(VLDNTune(TEXT("RdFog"), 0.005f));
		FogC->SetFogHeightFalloff(VLDNTune(TEXT("RdFogFalloff"), 0.22f));
		FogC->SetFogInscatteringColor(FLinearColor(0.30f, 0.42f, 0.62f));
		FogC->SetFogMaxOpacity(0.55f);
		FogC->SetFogCutoffDistance(60000.f);
		FogC->SetStartDistance(0.f);
		FogC->SetVolumetricFog(true);
		FogC->SetVolumetricFogScatteringDistribution(0.4f);
		FogC->SetVolumetricFogAlbedo(FColor(255, 245, 230));
		FogC->SetVolumetricFogExtinctionScale(VLDNTune(TEXT("RdFogExtinction"), 1.f));
		FogC->SetVolumetricFogDistance(16000.f);
	}
	if (Look)
	{
		FPostProcessSettings& S = Look->Settings;
		S.bOverride_AutoExposureMethod = true;
		S.AutoExposureMethod = AEM_Manual;
		S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		S.AutoExposureApplyPhysicalCameraExposure = false;
		S.bOverride_AutoExposureBias = true;
		S.AutoExposureBias = VLDNTune(TEXT("RdExposure"), 0.45f);
		S.bOverride_BloomIntensity = true;
		S.BloomIntensity = VLDNTune(TEXT("RdBloom"), 0.8f);
		S.bOverride_VignetteIntensity = true;
		S.VignetteIntensity = 0.32f;
		S.bOverride_WhiteTemp = true;
		S.WhiteTemp = VLDNTune(TEXT("RdTemp"), 5600.f);
		S.bOverride_ColorSaturation = true;
		S.ColorSaturation = FVector4(1.0, 1.0, 1.0, 1.0);
		S.bOverride_ColorContrast = true;
		S.ColorContrast = FVector4(1.0, 1.0, 1.0, 1.0);
		S.bOverride_MotionBlurAmount = true;
		S.MotionBlurAmount = 0.f;
	}
	if (UMaterialInterface* Shade = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Redesign/Materials/M_RD_CloudShadow.M_RD_CloudShadow")))
	{
		CloudShade = UMaterialInstanceDynamic::Create(Shade, this);
		SunC->SetLightFunctionMaterial(CloudShade);
		SunC->SetLightFunctionFadeDistance(400000.f);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("daynight: this level takes the Redesign look (its sun is tagged DayLook:Redesign)%s"), CloudShade ? TEXT(", with cloud shadows") : TEXT(""));
}

void UVLDayNight::Find()
{
	bLooked = true;
	DNLevelTunables().Reset();                // (a level's own numbers are its own: none carried from the last level)
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		const UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(It->GetLightComponent());
		if (C && C->IsUsedAsAtmosphereSunLight() && C->GetAtmosphereSunLightIndex() == 0)
		{
			Sun = *It;
			break;
		}
	}
	if (!Sun)
	{
		return;
	}
	for (TActorIterator<ASkyLight> It(World); It && !Sky; ++It)
	{
		Sky = *It;
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It && !Fog; ++It)
	{
		Fog = *It;
	}
	for (TActorIterator<ASkyAtmosphere> It(World); It && !Atmosphere; ++It)
	{
		Atmosphere = *It;
	}
	for (TActorIterator<APostProcessVolume> It(World); It && !Look; ++It)
	{
		if (It->bUnbound)
		{
			Look = *It;
		}
	}
	// the level's own numbers: its sun's tags `DN:<name>=<value>` (Tools/redesign/build_highcliff.py writes Highcliff's)
	for (const FName& Tag : Sun->Tags)
	{
		FString T = Tag.ToString(), Name, Value;
		if (T.RemoveFromStart(TEXT("DN:")) && T.Split(TEXT("="), &Name, &Value) && !Name.IsEmpty())
		{
			DNLevelTunables().Add(FName(*Name), FCString::Atof(*Value));
		}
	}
	if (DNLevelTunables().Num() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("daynight: this level has %d numbers of its own (its sun's DN: tags)"), DNLevelTunables().Num());
	}
	UDirectionalLightComponent* SunC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent());
	SunC->SetMobility(EComponentMobility::Movable);
	ApplyLevelLook(SunC);       // (a level that asks for a look by name gets it here, before its midday is read)
	SunDir0 = -Sun->GetActorForwardVector();
	SunElev0 = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(SunDir0.Z), -1.f, 1.f)));
	SunLux0 = SunC->Intensity;
	SunColor0 = SunC->GetLightColor();
	SunShafts0 = SunC->VolumetricScatteringIntensity;
	// A level BUILT AT GOLDEN HOUR (the Valley, Tools/ue59/build_valley.py: its sun 22 degrees up, a deep orange, twice
	// the other maps' strength, and its atmosphere's sky made bluer to make up for it). What a level is built with is
	// taken for its midday, so the Valley's noon was a sunset: an orange sun, an orange sky, long shadows, and gold
	// on top of it all day (the owner, 2026-12-03: "deep orange even at noon"). Such a level's own light is its
	// golden hour, and its midday is worked out here: the sun as high as the other maps' and a little higher, a
	// daylight colour, the strength the golden hour's boost would bring back to what was built, and the sky's own
	// blue (its factor eased back toward plain as the sun climbs). Dawn and dusk pass through the gold as on every
	// map; the night is untouched.
	bGoldLevel = SunElev0 < VLDNTune(TEXT("GoldLevelBelow"), 30.f);
	if (bGoldLevel)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("daynight: this level is built at golden hour (sun %.0f degrees up, %.1f lux, colour %.2f %.2f %.2f): its midday is worked out"),
			SunElev0, SunLux0, SunColor0.R, SunColor0.G, SunColor0.B);
		BuiltLux = SunLux0;       // (the midday's numbers are read each frame, Apply: they are live, vl.DN.Set)
		if (Atmosphere && Atmosphere->GetComponent())
		{
			SkyFactor0 = Atmosphere->GetComponent()->SkyLuminanceFactor;
		}
	}
	if (Sky && Sky->GetLightComponent())
	{
		SkyIntensity0 = Sky->GetLightComponent()->Intensity;
		SkyColor0 = Sky->GetLightComponent()->GetLightColor();
	}
	if (Fog && Fog->GetComponent())
	{
		FogColor0 = Fog->GetComponent()->FogInscatteringLuminance;
		FogDensity0 = Fog->GetComponent()->FogDensity;
		FogHaze0 = Fog->GetComponent()->DirectionalInscatteringLuminance;
		FogHazeExp0 = Fog->GetComponent()->DirectionalInscatteringExponent;
		FogSecond0 = Fog->GetComponent()->SecondFogData.FogDensity;
		FogStart0 = Fog->GetComponent()->StartDistance;
		VolStart0 = Fog->GetComponent()->VolumetricFogStartDistance;
		VolFade0 = Fog->GetComponent()->VolumetricFogNearFadeInDistance;
	}
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags = RF_Transient;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (Look)
	{
		const FPostProcessSettings& S = Look->Settings;
		Exposure0 = S.bOverride_AutoExposureBias ? S.AutoExposureBias : 0.f;
		WhiteTemp0 = S.bOverride_WhiteTemp ? S.WhiteTemp : 6500.f;
		Bloom0 = S.bOverride_BloomIntensity ? S.BloomIntensity : 0.675f;
		Saturation0 = S.bOverride_ColorSaturation ? S.ColorSaturation : FVector4(1.0, 1.0, 1.0, 1.0);
		Contrast0 = S.bOverride_ColorContrast ? S.ColorContrast : FVector4(1.0, 1.0, 1.0, 1.0);
	}
	// our grade lies over the level's look, and says the same as it at midday
	Grade = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Spawn);
	if (Grade)
	{
		Grade->bUnbound = true;
		Grade->Priority = (Look ? Look->Priority : 0.f) + 1.f;
		Grade->BlendWeight = 1.f;
		FPostProcessSettings& S = Grade->Settings;
		S.bOverride_AutoExposureBias = true;
		S.bOverride_WhiteTemp = true;
		S.bOverride_ColorSaturation = true;
		S.bOverride_ColorContrast = true;
		S.bOverride_ColorGain = true;
		S.bOverride_BloomIntensity = true;
		// (the shade: Apply)
		S.bOverride_LumenSkylightLeaking = true;
		S.bOverride_FilmToe = true;
		S.bOverride_ColorGammaShadows = true;
		// no depth-of-field blur, in any view (the owner, 2026-12-07: none in the RTS views; the game has no lens to focus)
		S.bOverride_DepthOfFieldFocalDistance = true;
		S.DepthOfFieldFocalDistance = 0.f;
		S.AutoExposureBias = Exposure0;
		S.WhiteTemp = WhiteTemp0;
		S.ColorSaturation = Saturation0;
		S.ColorContrast = Contrast0;
		S.BloomIntensity = Bloom0;
	}
	// the moon: the atmosphere's second light
	if (Atmosphere && Atmosphere->GetComponent())
	{
		Mie0 = Atmosphere->GetComponent()->MieScatteringScale;
		Aerial0 = Atmosphere->GetComponent()->AerialPespectiveViewDistanceScale;
	}
	Moon = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-40.f, 0.f, 0.f)), Spawn);
	if (UDirectionalLightComponent* M = Moon ? Cast<UDirectionalLightComponent>(Moon->GetLightComponent()) : nullptr)
	{
		M->SetMobility(EComponentMobility::Movable);
		M->SetAtmosphereSunLight(true);
		M->SetAtmosphereSunLightIndex(1);
		M->SetIntensity(0.f);
		M->SetLightSourceAngle(4.6f);
		M->SetCastShadows(false);
		M->SetDynamicShadowDistanceMovableLight(SunC->DynamicShadowDistanceMovableLight);
		M->SetVolumetricScatteringIntensity(1.f);
		M->SetVisibility(false);
	}
	// (the low moon's light without shadows: Apply)
	MoonFill = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-40.f, 0.f, 0.f)), Spawn);
	if (UDirectionalLightComponent* F = MoonFill ? Cast<UDirectionalLightComponent>(MoonFill->GetLightComponent()) : nullptr)
	{
		F->SetMobility(EComponentMobility::Movable);
		F->SetAtmosphereSunLight(false);
		F->SetIntensity(0.f);
		F->SetCastShadows(false);
		F->SetVolumetricScatteringIntensity(0.f);
		F->SetIndirectLightingIntensity(0.f);
		F->SetVisibility(false);
	}
	Params = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/FX/daynight/MPC_DayNight.MPC_DayNight"));
	FireflySystem = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/FX/daynight/NS_FireflyPocket.NS_FireflyPocket"));
	// the stars: small cubes on a dome that goes with the camera, lit by the material as the night comes
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* StarMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/daynight/M_DN_Star.M_DN_Star"));
	StarActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
	if (StarActor)
	{
		USceneComponent* Root = NewObject<USceneComponent>(StarActor, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Movable);
		StarActor->SetRootComponent(Root);
		Root->RegisterComponent();
		if (Cube && StarMaterial)
		{
			Stars = NewObject<UInstancedStaticMeshComponent>(StarActor, TEXT("Stars"));
			Stars->SetMobility(EComponentMobility::Movable);
			Stars->SetupAttachment(Root);
			Stars->SetStaticMesh(Cube);
			Stars->SetMaterial(0, StarMaterial);
			Stars->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Stars->SetCastShadow(false);
			Stars->bAffectDistanceFieldLighting = false;
			Stars->bAffectDynamicIndirectLighting = false;
			Stars->bHiddenInSceneCapture = true;
			Stars->SetVisibility(false);
			Stars->RegisterComponent();
			const float Radius = 600000.f;
			TArray<FTransform> At;
			for (int32 i = 0; i < 150; ++i)
			{
				const float A = DNRand(i, 1) * 360.f, E = 7.f + 80.f * FMath::Pow(DNRand(i, 2), 1.3f);
				const float Big = DNRand(i, 3);
				const float Size = (Big > 0.9f ? 2.2f : 1.f) * FMath::Lerp(5.f, 9.f, DNRand(i, 4));       // (x 100 cm at 6 km: about a twentieth of a degree to a fifth)
				At.Add(FTransform(FRotator(DNRand(i, 5) * 90.f, A, 0.f), DNDir(A, E) * Radius, FVector(Size)));
			}
			Stars->AddInstances(At, false, false);
		}
	}
	bFound = true;
	UE_LOG(LogSovereignRealms, Log, TEXT("day and night: the level's sun at %.0f deg up, bearing %.0f (0 north, 90 east), %.1f lux; sky light %s, fog %s, look %s; MPC %s, stars %s, fireflies %s"),
		SunElev0, DNBearing(SunDir0), SunLux0, Sky ? TEXT("yes") : TEXT("no"), Fog ? TEXT("yes") : TEXT("no"), Look ? TEXT("yes") : TEXT("no"),
		Params ? TEXT("yes") : TEXT("no"), Stars ? TEXT("yes") : TEXT("no"), FireflySystem ? TEXT("yes") : TEXT("no"));
}

// ONE CIRCLE (the owner, 2026-12-08: "similar to Minecraft, we want the sun to rise in the north and set in the south,
// and the moon to follow that on the opposite side. If it was a circle, it'd be two opposite sides of that"; "as the sun
// sets in the south the moon rises in the north"). The sun goes round one great circle of the sky and the moon stands
// across it from the sun, always: MoonDir = -SunDir. The circle:
//   its axis    it meets the horizon where the sun rises and, across from that, where it sets: due north and due south
//               as the minimap has them (its N: the world's -Y). SunAxis is the compass bearing of the sunrise (0 north,
//               90 east as in the real Minecraft, 180 the other way round), for every map or one (a sun's tag DN:SunAxis=).
//   its tilt    the circle leans to one side, so the midday sun is not overhead (a sun overhead leaves an RTS no shadows
//               to read the land by): at noon it is SunElev0 up (what the level was built with, or a golden-hour level's
//               worked-out NoonElev; SunPeak, when not 0, says it outright), due east or due west of the axis: the side
//               nearer the bearing the level's sun was built at, so a map's lit faces stay about as they were made
//               (SunSide 1 / -1 says it outright: clockwise of the sunrise, east with the axis north, or the other).
//   its pace    the height through the day is the level's height times a broad arc, as it was: up fast, long near its
//               height, down fast, and at the golden hour's judged time (548 s) exactly as high as before. But the arc
//               that was (a sine to the power 0.75) crosses the horizon at its very fastest, a degree a second, where
//               everything changes at once; this one (a sine times 1 + SunBroad of its cosine squared, SunBroad 0.42)
//               crosses it at a third of a degree a second: the hand-over from the sun to the moon has half a minute.
//               The night is the same arc under the horizon, which is the moon's over it.
// What was: 150 degrees of bearing round the level's built bearing by day and the rest of the turn by night, 38 degrees
// under at midnight (SunSweep, SunDip), and a moon with an arc of its own on the sun's side of the sky, up a minute
// before sunset (MoonLead, MoonPeak, MoonAzOff, MoonSweep). Those six numbers are gone.
FVector UVLDayNight::SunAt(float Seconds) const
{
	const float Peak = FMath::Clamp(VLDNTune(TEXT("SunPeak"), 0.f) > 0.f ? VLDNTune(TEXT("SunPeak"), 0.f) : SunElev0, 5.f, 90.f);
	const float Axis = FMath::DegreesToRadians(VLDNTune(TEXT("SunAxis"), 0.f));
	const FVector Rise(FMath::Sin(Axis), -FMath::Cos(Axis), 0.f);               // (+X east, -Y north)
	const FVector Clockwise(FMath::Cos(Axis), FMath::Sin(Axis), 0.f);          // (east of a sunrise in the north)
	const float Said = VLDNTune(TEXT("SunSide"), 0.f);
	const float Side = Said != 0.f ? FMath::Sign(Said) : (FVector::DotProduct(Clockwise, FVector(SunDir0.X, SunDir0.Y, 0.f)) >= 0.f ? 1.f : -1.f);
	const float PeakR = FMath::DegreesToRadians(Peak);
	const FVector Noon = Clockwise * (Side * FMath::Cos(PeakR)) + FVector(0.f, 0.f, FMath::Sin(PeakR));
	// how far round: 0 sunrise, a quarter turn noon, a half sunset, three quarters midnight
	const float T = FMath::Fmod(FMath::Fmod(Seconds, CycleSeconds) + CycleSeconds, CycleSeconds);
	const bool bDay = T < DaySeconds;
	const float X = bDay ? T / DaySeconds : (T - DaySeconds) / (CycleSeconds - DaySeconds);
	const float Up = PeakR * FMath::Max(FMath::Sin(PI * X), 0.f) * (1.f + FMath::Clamp(VLDNTune(TEXT("SunBroad"), 0.42f), 0.f, 0.49f) * FMath::Square(FMath::Cos(PI * X)));
	const float Quarter = FMath::Asin(FMath::Clamp(FMath::Sin(Up) / FMath::Sin(PeakR), 0.f, 1.f));
	const float Round = (X <= 0.5f ? Quarter : PI - Quarter) + (bDay ? 0.f : PI);
	return (Rise * FMath::Cos(Round) + Noon * FMath::Sin(Round)).GetSafeNormal();
}

void UVLDayNight::LogPath(int32 Steps) const
{
	UE_LOG(LogSovereignRealms, Log, TEXT("dnpath: sunrise bearing %.0f (SunAxis), noon %.1f deg up to the %s; the level's sun was built at bearing %.0f, %.1f deg up"),
		DNBearing(SunAt(0.f)), FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(SunAt(DaySeconds * 0.5f).Z), -1.f, 1.f))),
		*FString::Printf(TEXT("bearing %.0f"), DNBearing(SunAt(DaySeconds * 0.5f))), DNBearing(SunDir0), FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(SunDir0.Z), -1.f, 1.f))));
	for (int32 i = 0; i <= Steps; ++i)
	{
		const float T = CycleSeconds * float(i) / float(Steps);
		const FVector S = SunAt(T);
		const float E = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(S.Z), -1.f, 1.f)));
		UE_LOG(LogSovereignRealms, Log, TEXT("dnpath: %6.1f s  sun bearing %5.1f  up %6.1f   moon bearing %5.1f  up %6.1f"), T, DNBearing(S), E, DNBearing(-S), -E);
	}
}

void UVLDayNight::Tick(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay())
	{
		return;
	}
	if (!bLooked)
	{
		Find();
	}
	if (!bFound || !Sun)
	{
		return;
	}
	const AVLGameState* State = World->GetGameState<AVLGameState>();
	float T = 300.f;
	if (CVarDayNight.GetValueOnGameThread() != 0)
	{
		T = State ? State->DayBase + (ReadClock() - State->DayClockBase) * State->DayScale : 210.f;
	}
	Time = FMath::Fmod(FMath::Fmod(T, CycleSeconds) + CycleSeconds, CycleSeconds);
	Apply(DeltaSeconds);
	TickFireflies(DeltaSeconds, Dark);
	TickLamps(DeltaSeconds);
	TickGlowLamps(DeltaSeconds);
	UVLTorch::TickAll(World, DeltaSeconds, Light);
}

void UVLDayNight::Apply(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	UDirectionalLightComponent* SunC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent());
	UDirectionalLightComponent* MoonC = Moon ? Cast<UDirectionalLightComponent>(Moon->GetLightComponent()) : nullptr;

	if (bGoldLevel)
	{
		// (a level built at golden hour: its midday, Find)
		SunElev0 = VLDNTune(TEXT("NoonElev"), 48.f);
		SunLux0 = BuiltLux * VLDNTune(TEXT("NoonLuxShare"), 0.55f);
		SunColor0 = FLinearColor(VLDNTune(TEXT("NoonSunR"), 1.f), VLDNTune(TEXT("NoonSunG"), 0.84f), VLDNTune(TEXT("NoonSunB"), 0.66f));
	}
	// ---- where they stand: one circle, the moon across it from the sun (SunAt)
	const FVector SunDir = SunAt(Time);
	const FVector MoonDir = -SunDir;
	SunTo = SunDir;
	SunElev = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(SunDir.Z), -1.f, 1.f)));
	MoonElev = -SunElev;
	const bool bMoonUp = MoonElev > 0.f;

	// ---- how light it is
	// No dark dusk (the owner, 2026-12-05: "dusk is too dark, is there any way we can skip the dusk phase"). It used to be:
	// the sun's light gone at 1 degree under the horizon, the night (and with it the moon's light) coming in from there
	// down to 9 degrees under: half a minute with neither, far darker than the night itself. Now the moon, which is
	// already a hand high at sunset, takes over AS the sun's light goes (MoonFrom 5 .. MoonTo -1.5 degrees of sun), and
	// the night's own look (the grade, the fog, the lamps: Dark) is complete at NightAt (5 degrees under, about twelve
	// seconds after sunset; it was 9, twenty-eight). The golden hour before it is untouched. Dawn is the same, backwards.
	//
	// One circle (2026-12-08): the moon is no longer a hand high at sunset, it RISES as the sun sets, across the sky from
	// it. So for the third of a minute round the horizon neither stands high enough to light the ground (the sun's light
	// is out a degree under, as it was; the moon's comes in with its height, MoonRise .. MoonFull degrees up, and is
	// stronger while it is low, MoonLow), and what carries the picture across is the sky: the twilight (Twi: in from
	// TwiOver degrees of sun down to TwiTop, whole to TwiHold degrees under, out by TwiUnder degrees under, where the
	// moon stands high enough) raises the sky light (DuskSky) and the exposure (DuskExposure), so that dusk and dawn
	// are never darker than the night that follows. Everything here is a smooth function of the sun's height alone:
	// nothing switches.
	Light = DNSmooth(-6.f, 8.f, SunElev);
	Dark = 1.f - DNSmooth(-FMath::Max(VLDNTune(TEXT("NightAt"), 5.f), 1.5f), 1.f, SunElev);
	const float Gold = DNSmooth(-4.f, 3.f, SunElev) * (1.f - DNSmooth(VLDNTune(TEXT("GoldFrom"), 9.f), VLDNTune(TEXT("GoldTo"), 27.f), SunElev));
	const float MoonRise = FMath::Max(VLDNTune(TEXT("MoonRise"), 0.3f), 0.f);
	const float MoonK = bMoonUp ? DNSmooth(MoonRise, FMath::Max(VLDNTune(TEXT("MoonFull"), 6.f), MoonRise + 0.5f), MoonElev) : 0.f;
	const float TwiTop = VLDNTune(TEXT("TwiTop"), -1.8f), TwiHold = VLDNTune(TEXT("TwiHold"), 1.8f);
	const float Twi = (1.f - DNSmooth(TwiTop, FMath::Max(VLDNTune(TEXT("TwiOver"), 3.f), TwiTop + 0.5f), SunElev)) * DNSmooth(-FMath::Max(VLDNTune(TEXT("TwiUnder"), 4.6f), TwiHold + 0.5f), -TwiHold, SunElev);

	// ---- the haze goes as the camera climbs (the owner, 2026-12-05: "there's a haze that comes when we zoom very out, not
	// even just at dawn ... at dawn there's too much"). The levels' fog is built for a camera near the ground, which looks
	// ALONG it to a horizon: from the overview the view goes down through all of it and then through kilometres of air,
	// and the whole map was milk (a second, low layer on the Valley; thicker again in the golden hours and at night, with
	// a glow towards the sun and more Mie scattering round the moon). So it is tied to the camera, not to the world: as
	// the eye rises from HazeFrom (120 m) to HazeTo (500 m) over the ground under it, the fog's density (both layers), its
	// glow towards the light, the air's Mie scattering and the atmosphere's aerial perspective ease down to FarHaze /
	// FarMie / FarAerial of what they are near the ground. Low down nothing changes: the shallow view keeps its horizon.
	//
	// ---- and it begins beyond what the camera looks at (the owner, 2026-12-07: "still gotta fix the haze at some zoom out
	// levels ... particularly at dawn": half way out, 50 to 150 m up, the land under the view was a wall of orange with
	// shafts of light in it). The height alone could not say it: that eye is under HazeFrom, and it looks at its ground
	// ALONG a line of 150 to 400 m. And what lay on that line was not the height fog (the Valley's starts 250 m out and
	// is never more than half opaque) but the VOLUMETRIC fog of the first 120 / 200 m, which knows neither a start
	// distance nor a greatest opacity (the engine says so), is twice as thick in the Valley's low second layer, thicker
	// again in the golden hours, and lit by a sun made stronger then, scattering forward. So, from the camera's REACH
	// (how far along its line the ground it looks at lies):
	//   the start    both fogs begin beyond the ground on the screen: at the distance of the ground just under its top edge
	//                (HazeStartTop of the way from the middle to the top edge; never a ray flatter than HazeStartFlat
	//                degrees: beyond that is the horizon's haze), eased in between a reach of HazeStartFrom and
	//                HazeStartTo (15 .. 50 m: the closest views keep their horizon haze). The volumetric fog fades in over
	//                HazeStartFade of that distance, so there is no line.
	//   the density  what is beyond it thins with the reach as it does with the height: HazeNear .. HazeFar (30 .. 200 m)
	//                is to the reach what HazeFrom .. HazeTo is to the height; the greater of the two counts.
	//   the shafts   the lights' scattering in the volumetric fog goes down to FarShafts with the same measure.
	float Clear = 0.f, FogStart = 0.f, Unveiled = 0.f, High = 0.f;
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		if (const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr)
		{
			const FVector Eye = Cam->GetCameraLocation();
			const FVector Dir = Cam->GetCameraRotation().Vector();
			UVLCameraGround* Ground = UVLCameraGround::Get(this);
			if (Ground && !Ground->IsActive())
			{
				Ground = nullptr;
			}
			float GroundZ = 0.f;
			if (!Ground || !Ground->SurfaceAt(FVector2D(Eye), GroundZ))
			{
				GroundZ = 0.f;
			}
			const float From = VLDNTune(TEXT("HazeFrom"), 12000.f);
			Clear = DNSmooth(From, FMath::Max(VLDNTune(TEXT("HazeTo"), 50000.f), From + 100.f), float(Eye.Z) - GroundZ);
			High = FMath::RoundToFloat(Clear * 40.f) / 40.f;
			// the reach: nothing for a view that looks out level (its ground is the horizon)
			const float Down = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-float(Dir.Z), -1.f, 1.f)));
			const float Looks = DNSmooth(2.f, 6.f, Down);
			if (Looks > 0.f)
			{
				const float Flat = FMath::Clamp(VLDNTune(TEXT("HazeStartFlat"), 3.f), 1.f, 45.f);
				auto Along = [](float Height, float Degrees) { return FMath::Max(Height, 0.f) / FMath::Sin(FMath::DegreesToRadians(Degrees)); };
				// (how high the eye is over the ground it LOOKS AT, not the ground it stands over: a camera over a hill top
				// looks down into the valley beyond. Found by going along the line a few times, and again only once the
				// camera has moved)
				if (!Eye.Equals(ReachEye, 100.f) || !Dir.Equals(ReachDir, 0.004f))
				{
					ReachEye = Eye;
					ReachDir = Dir;
					ReachHeight = float(Eye.Z) - GroundZ;
					for (int32 i = 0; Ground && i < 4; ++i)
					{
						float There = 0.f;
						if (!Ground->SurfaceAt(FVector2D(Eye + Dir * FMath::Min(Along(ReachHeight, FMath::Max(Down, Flat)), 400000.f)), There))
						{
							break;
						}
						ReachHeight = float(Eye.Z) - There;
					}
				}
				const float Height = ReachHeight;
				const float Reach = FMath::Min(Along(Height, FMath::Max(Down, Flat)), 400000.f) * Looks;
				const float Near = VLDNTune(TEXT("HazeNear"), 3000.f);
				Clear = FMath::Max(Clear, DNSmooth(Near, FMath::Max(VLDNTune(TEXT("HazeFar"), 20000.f), Near + 100.f), Reach));
				// the ground just under the top of the screen, measured along the view (the fogs' start is a plane across it)
				float Aspect = 16.f / 9.f;
				int32 SizeX = 0, SizeY = 0;
				PC->GetViewportSize(SizeX, SizeY);
				if (SizeX > 0 && SizeY > 0)
				{
					Aspect = float(SizeX) / float(SizeY);
				}
				const float HalfV = FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Cam->GetFOVAngle(), 5.f, 150.f) * 0.5f)) / Aspect));
				const float Up = HalfV * FMath::Clamp(VLDNTune(TEXT("HazeStartTop"), 0.9f), 0.f, 1.f);
				const float Far = FMath::Min(Along(Height, FMath::Max(Down - Up, Flat)) * FMath::Cos(FMath::DegreesToRadians(Up)), 600000.f);
				const float StartFrom = VLDNTune(TEXT("HazeStartFrom"), 1500.f);
				Unveiled = Looks * DNSmooth(StartFrom, FMath::Max(VLDNTune(TEXT("HazeStartTo"), 5000.f), StartFrom + 100.f), Reach);
				FogStart = Far * Unveiled;
				// (in steps of a fortieth of itself, and nothing under 5 m)
				FogStart = FogStart < 500.f ? 0.f : FMath::Exp(FMath::RoundToFloat(FMath::Loge(FogStart) * 40.f) / 40.f);
			}
			// (in steps of a fortieth: the fog and the atmosphere are not told again for every frame of a zoom)
			Clear = FMath::RoundToFloat(Clear * 40.f) / 40.f;
			Unveiled = FMath::RoundToFloat(Unveiled * 40.f) / 40.f;
		}
	}
	// (the first and the last third of a minute of the day, the sun under a hand high: its light comes through so much
	// air that the land is darker than at night, and it was the lit fog that made the picture. Where the fog has been
	// taken off the view, the sky light and the exposure give that light back: LowSunSky, LowSunExposure)
	// (2026-12-07, the owner's second look: "too dark and muddy": the grass olive-brown, the shadows near black, no warm
	// dawn. The fill now reaches through the whole golden hour (LowSunFrom 10 .. LowSunTo 32 degrees of sun), is
	// stronger, comes from a BLUER sky (LowSunBlue of the way to LowSunSkyR/G/B: the shadows a soft cool blue beside
	// the sun's gold, the grass green again) and with a little exposure. A level built at golden hour (the Valley: a
	// deep orange sun twice as strong, a grade made for it) has its own two numbers, for now the same: LowSunSkyGold,
	// LowSunExposureGold. The troops' rim light is not touched)
	const float LowSunFrom = VLDNTune(TEXT("LowSunFrom"), 10.f);
	// (from the whole map's height the fill is LowSunFar of itself: there the shadows are what gives the land its shape)
	const float LowSun = Unveiled * FMath::Lerp(1.f, FMath::Clamp(VLDNTune(TEXT("LowSunFar"), 0.4f), 0.f, 1.f), High) * DNSmooth(-3.f, 1.f, SunElev) * (1.f - DNSmooth(LowSunFrom, FMath::Max(VLDNTune(TEXT("LowSunTo"), 32.f), LowSunFrom + 1.f), SunElev));
	const float LowSunSky = bGoldLevel ? VLDNTune(TEXT("LowSunSkyGold"), 3.f) : VLDNTune(TEXT("LowSunSky"), 3.f);
	const float LowSunExposure = bGoldLevel ? VLDNTune(TEXT("LowSunExposureGold"), 0.4f) : VLDNTune(TEXT("LowSunExposure"), 0.4f);
	const float HazeK = FMath::Lerp(1.f, FMath::Clamp(VLDNTune(TEXT("FarHaze"), 0.1f), 0.f, 1.f), Clear);
	const float ShaftK = FMath::Lerp(1.f, FMath::Clamp(VLDNTune(TEXT("FarShafts"), 0.5f), 0.f, 1.f), Clear);

	// ---- the shade (the owner, 2026-12-07: "shadows are a little bit too deep for my liking overall ... lighten up the
	// shadows a bit, or reduce the contrast": the Valley at noon from half way up, the trees' shadows on the grass and
	// their own shadow sides near black). Measured from the same views (the pictures' linear luminance): the trees'
	// shadows on the grass were 1/16 of the sunlit grass on the Valley at noon, a shaded cliff 1/11 of the sunlit plateau
	// on RealmV2; now 1/3.8 and 1/4.4 (shade_before_* / shade_after_*). What is in shadow is lit by the sky light
	// alone, and that was too weak beside the sun; the film curve's toe then pressed the little there was to black.
	// Lumen's occlusion, its bounce and the canopy were not it (each tried by itself: next to nothing). So, on every map,
	// at every hour:
	//   the sky      the sky light is ShadeSky times what it was by day, ShadeSkyGold while the sun is low (dawn and the
	//                golden hour, where the low sun's fill is already at work: the same span, LowSunFrom .. LowSunTo) and
	//                ShadeSkyNight at night. It is the shadows' own light, and it is cool: the sun stays warm beside it.
	//                A level built at golden hour (the Valley) has its sky eased toward plain at its worked-out midday
	//                (NoonSkyPlain), which took light from its sky light too: there it is ShadeSkyNoonGold more.
	//   the leak     under a canopy or between walls Lumen shuts the sky out whole: ShadeLeak of it comes through anyway
	//                (the engine's skylight leaking), so the forest floor is dim green, not black.
	//   the curve    the dark end of the grade is raised (the gamma of the shadows' range only: ShadeGamma by day,
	//                ShadeGammaNight at night, where the whole picture is in that range); sunlit ground is not touched.
	//                ShadeToe (the film curve's toe, the engine's 0.55) and ShadeContrast (times the level's contrast)
	//                are there to tune with and say nothing: both lift the shadows, and both wash the colours grey.
	// The sun, the moon, the lamps and the troops' rim light are what they were.
	const float ShadeLow = 1.f - DNSmooth(LowSunFrom, FMath::Max(VLDNTune(TEXT("LowSunTo"), 32.f), LowSunFrom + 1.f), SunElev);
	const float ShadeNoonGold = bGoldLevel ? FMath::Lerp(1.f, VLDNTune(TEXT("ShadeSkyNoonGold"), 1.1f), Light * (1.f - Gold) * (1.f - ShadeLow)) : 1.f;
	const float ShadeSky = FMath::Lerp(VLDNTune(TEXT("ShadeSkyNight"), 1.2f), FMath::Lerp(VLDNTune(TEXT("ShadeSky"), 2.6f), VLDNTune(TEXT("ShadeSkyGold"), 1.4f), ShadeLow), Light) * ShadeNoonGold;

	// ---- the sun. Its turn goes in steps (the shadow maps keep what has not changed between them: a light that turns
	// every frame redraws them all every frame); its colour and strength move every frame
	const float Step = FMath::Cos(FMath::DegreesToRadians(VLDNTune(TEXT("SunStep"), 0.2f)));
	const bool bSunLightsNow = SunElev > -1.f;
	if (FVector::DotProduct(-Sun->GetActorForwardVector(), SunDir) < Step)
	{
		Sun->SetActorRotation((-SunDir).Rotation());
	}
	const FLinearColor GoldColor(VLDNTune(TEXT("GoldR"), 1.f), VLDNTune(TEXT("GoldG"), 0.66f), VLDNTune(TEXT("GoldB"), 0.36f));
	// (on the horizon its light comes through so much air that next to none of it arrives: SunLow times as strong there,
	// eased in from SunLowFrom degrees up, so the low gold sun still lights the land until it is down)
	const float Direct = DNSmooth(-1.f, FMath::Max(VLDNTune(TEXT("SunOutTop"), 4.f), 0.f), SunElev) * (1.f + VLDNTune(TEXT("GoldBoost"), 1.1f) * Gold)
		* FMath::Lerp(FMath::Max(VLDNTune(TEXT("SunLow"), 1.3f), 1.f), 1.f, DNSmooth(0.f, FMath::Max(VLDNTune(TEXT("SunLowFrom"), 6.f), 1.f), SunElev));
	// under the horizon it lights the sky only (the dusk's glow, fading as it sinks). The glow comes in as the sun's own
	// light goes (from GlowTop degrees up, whole by GlowFull), so the strength is one unbroken line through the horizon
	// and the sky above it never goes dark between the two. (It used to be switched on whole a degree under, where the
	// light had fallen to a fiftieth: the sky dimmed and jumped back.) The ground stops taking the sun's light a degree
	// under, where it comes level through a horizon's worth of air and falls on nothing that faces up
	const float GlowFull = VLDNTune(TEXT("GlowFull"), -0.5f);
	const float Glow = DNSmooth(-14.f, -2.f, SunElev) * (1.f - DNSmooth(GlowFull, FMath::Max(VLDNTune(TEXT("GlowTop"), 3.f), GlowFull + 0.5f), SunElev));
	SunC->SetIntensity(SunLux0 * FMath::Max3(Direct, Glow * VLDNTune(TEXT("DuskGlow"), 0.6f), 0.02f));
	// (its colour stays the gold as it goes under: the glow it leaves in the sky and the haze is the sunset's, not white)
	SunC->SetLightColor(DNMix(SunColor0, GoldColor, FMath::Max(Gold, 1.f - DNSmooth(0.f, 3.f, SunElev))), false);
	// (the Redesign look: shafts for a camera near the ground only; cloud shadows stronger from the overview)
	float RdLow = 1.f;
	if (bRedesign)
	{
		float Over = 0.f;
		const APlayerController* RdPC = World->GetFirstPlayerController();
		if (const APlayerCameraManager* RdCam = RdPC ? RdPC->PlayerCameraManager.Get() : nullptr)
		{
			const FVector RdEye = RdCam->GetCameraLocation();
			float RdGround = 0.f;
			if (UVLCameraGround* Ground = UVLCameraGround::Get(this))
			{
				if (!Ground->IsActive() || !Ground->SurfaceAt(FVector2D(RdEye), RdGround))
				{
					RdGround = 0.f;
				}
			}
			Over = float(RdEye.Z) - RdGround;
		}
		const float From = VLDNTune(TEXT("RdShaftFrom"), 600.f);
		RdLow = 1.f - DNSmooth(From, FMath::Max(VLDNTune(TEXT("RdShaftTo"), 4000.f), From + 100.f), Over);
		// the sky's raised blue is the day's: under the moon it would flood the night blue, so it eases to the night's own
		if (USkyAtmosphereComponent* RdAir = Atmosphere ? Atmosphere->GetComponent() : nullptr)
		{
			const FLinearColor DaySky(VLDNTune(TEXT("RdSkyR"), 2.2f), VLDNTune(TEXT("RdSkyG"), 3.6f), VLDNTune(TEXT("RdSkyB"), 6.2f));
			const FLinearColor NightSky(VLDNTune(TEXT("RdNightSkyR"), 0.5f), VLDNTune(TEXT("RdNightSkyG"), 0.7f), VLDNTune(TEXT("RdNightSkyB"), 1.1f));
			const FLinearColor Factor = DNMix(NightSky, DaySky, Light);
			if (!Factor.Equals(RdAir->SkyLuminanceFactor, 0.02f))
			{
				RdAir->SetSkyLuminanceFactor(Factor);
			}
		}
		if (CloudShade)
		{
			const float Want = bSunLightsNow ? FMath::Lerp(VLDNTune(TEXT("RdCloudShadeLow"), 0.2f), VLDNTune(TEXT("RdCloudShade"), 0.7f), DNSmooth(1500.f, 9000.f, Over)) : 0.f;
			if (!FMath::IsNearlyEqual(Want, CloudShadeNow, 0.01f))
			{
				CloudShadeNow = Want;
				CloudShade->SetScalarParameterValue(TEXT("Strength"), Want);
			}
		}
	}
	SunC->SetVolumetricScatteringIntensity(bSunLightsNow ? SunShafts0 * (1.f + VLDNTune(TEXT("GoldShafts"), 0.6f) * Gold) * ShaftK * RdLow : 0.f);
	if (bSunLightsNow != bSunLights)
	{
		bSunLights = bSunLightsNow;
		SunC->SetLightingChannels(bSunLightsNow, false, false);
	}
	const bool bSunOn = SunElev > -14.f;
	if (SunC->IsVisible() != bSunOn)
	{
		SunC->SetVisibility(bSunOn);
	}
	const bool bWantSunShadows = bSunLightsNow;
	if (bWantSunShadows != bSunShadows)
	{
		bSunShadows = bWantSunShadows;
		SunC->SetCastShadows(bWantSunShadows);
	}

	// ---- the moon
	const FLinearColor MoonColor(VLDNTune(TEXT("MoonR"), 0.50f), VLDNTune(TEXT("MoonG"), 0.68f), VLDNTune(TEXT("MoonB"), 1.f));
	if (MoonC)
	{
		const bool bShow = bMoonUp;
		if (bShow != bMoonShown)
		{
			bMoonShown = bShow;
			MoonC->SetVisibility(bShow);
			if (!bShow && MoonFill)
			{
				MoonFill->GetLightComponent()->SetVisibility(false);
				CurveFill = 0.f;
			}
		}
		if (bShow)
		{
			if (FVector::DotProduct(-Moon->GetActorForwardVector(), MoonDir) < Step)
			{
				Moon->SetActorRotation((-MoonDir).Rotation());
			}
			// its light comes with the dark; its disc is as bright from the moment it clears the horizon
			// (low in the sky it is brighter by as much as its slant takes from the ground: the first and the last minutes
			// of the night, the moon a hand high, were half as light as midnight)
			// (and on the horizon, where it now rises, it comes through as much air as the setting sun: MoonHorizon times
			// as strong there, eased out by MoonHorizonTo degrees up)
			const float Low = FMath::Lerp(FMath::Max(VLDNTune(TEXT("MoonLow"), 1.7f), 1.f), 1.f, DNSmooth(15.f, 45.f, MoonElev))
				* FMath::Lerp(FMath::Max(VLDNTune(TEXT("MoonHorizon"), 2.f), 1.f), 1.f, DNSmooth(0.f, FMath::Max(VLDNTune(TEXT("MoonHorizonTo"), 24.f), 1.f), MoonElev));
			const float Lux = FMath::Max(VLDNTune(TEXT("MoonLux"), 1.5f) * Low * MoonK, 0.02f);
			MoonC->SetIntensity(Lux);
			MoonC->SetLightColor(MoonColor, false);
			// (in the day's last light it is a pale disc, not a second sun)
			const float Disc = VLDNTune(TEXT("MoonDisc"), 0.16f) * DNSmooth(0.f, 6.f, MoonElev) * FMath::Lerp(VLDNTune(TEXT("MoonDiscDay"), 0.1f), 1.f, Dark) / Lux;
			MoonC->SetAtmosphereSunDiskColorScale(FLinearColor(Disc, Disc * 0.95f, Disc * 0.84f));
			MoonC->SetVolumetricScatteringIntensity(VLDNTune(TEXT("MoonShafts"), 1.2f) * MoonK * ShaftK);
			// (it casts its shadows from the moment it is up, when it has no light yet to cast them with, and the sun
			// stops casting its own a degree under the horizon, when it has none left: neither change shows. For the
			// second and a half between both cast them)
			const bool bWantMoonShadows = true;
			// (a moon that rises behind a mountain wall, or stands low behind a cliff, leaves the land before it in that
			// shadow for the first minutes of the night, at a quarter of the light of the night that follows: Highcliff,
			// whose north is its mountains. So while it is low a share of its light comes without shadows, from the very
			// same direction (a second light, not the atmosphere's: MoonFill of the moon's strength up to MoonFillFrom
			// degrees up, none from MoonFillTo), through whatever stands before it, as in the game the owner takes
			// this from. The moon's own light and shadows are whole all the while: nothing is switched)
			if (UDirectionalLightComponent* FillC = MoonFill ? Cast<UDirectionalLightComponent>(MoonFill->GetLightComponent()) : nullptr)
			{
				const float FillFrom = VLDNTune(TEXT("MoonFillFrom"), 25.f);
				const float Fill = Lux * FMath::Max(VLDNTune(TEXT("MoonFill"), 0.7f), 0.f) * (1.f - DNSmooth(FillFrom, FMath::Max(VLDNTune(TEXT("MoonFillTo"), 50.f), FillFrom + 1.f), MoonElev));
				const bool bFill = Fill > 0.005f;
				if (FillC->IsVisible() != bFill)
				{
					FillC->SetVisibility(bFill);
				}
				if (bFill)
				{
					MoonFill->SetActorRotation(Moon->GetActorRotation());
					FillC->SetIntensity(Fill);
					FillC->SetLightColor(MoonColor, false);
				}
				CurveFill = bFill ? Fill : 0.f;
			}
			if (bWantMoonShadows != bMoonShadows)
			{
				bMoonShadows = bWantMoonShadows;
				MoonC->SetCastShadows(bWantMoonShadows);
			}
		}
	}

	// ---- the sky light, the fog
	if (USkyLightComponent* SkyC = Sky ? Sky->GetLightComponent() : nullptr)
	{
		// (the night's fill, 2026-12-05, the owner: "I don't think the shadows need to be as deep in the night": the sky
		// light at night 5 times the level's, was 2.6; the moon 1.5 lux, was 1.25; the exposure +0.3, was -0.1; no added
		// contrast, was 1.04. What the moon does not reach is dim blue, not black; it still reads as night)
		const float K = FMath::Lerp(VLDNTune(TEXT("NightSky"), 5.f), 1.f, Light) * (1.f + VLDNTune(TEXT("GoldSky"), 0.25f) * Gold) * (1.f + LowSunSky * LowSun) * ShadeSky * (1.f + VLDNTune(TEXT("DuskSky"), 11.f) * Twi);
		SkyC->SetIntensity(SkyIntensity0 * K);
		const FLinearColor LowSunColor(VLDNTune(TEXT("LowSunSkyR"), 0.62f), VLDNTune(TEXT("LowSunSkyG"), 0.80f), VLDNTune(TEXT("LowSunSkyB"), 1.f));
		const FLinearColor DayColor = DNMix(SkyColor0, LowSunColor, VLDNTune(TEXT("LowSunBlue"), 0.6f) * LowSun);
		SkyC->SetLightColor(DNMix(FLinearColor(VLDNTune(TEXT("NightSkyR"), 0.72f), VLDNTune(TEXT("NightSkyG"), 0.84f), 1.f), DayColor, Light));
	}
	if (UExponentialHeightFogComponent* FogC = Fog ? Fog->GetComponent() : nullptr)
	{
		const FLinearColor NightFog(VLDNTune(TEXT("NightFogR"), 0.012f), VLDNTune(TEXT("NightFogG"), 0.022f), VLDNTune(TEXT("NightFogB"), 0.046f));
		const FLinearColor GoldFog = FogColor0 * FLinearColor(1.25f, 0.95f, 0.7f);
		FogC->SetFogInscatteringColor(DNMix(NightFog, DNMix(FogColor0, GoldFog, Gold), Light));
		FogC->SetFogDensity(FogDensity0 * FMath::Lerp(VLDNTune(TEXT("NightFogDensity"), 1.2f), 1.f, Light) * (1.f + VLDNTune(TEXT("GoldFogDensity"), 0.35f) * Gold) * HazeK);
		if (FogSecond0 > 0.f)
		{
			FogC->SetSecondFogDensity(FogSecond0 * HazeK);
		}
		// (both fogs begin beyond the ground the camera looks at; the level's own start distances where they are further)
		FogC->SetStartDistance(FMath::Max(FogStart0, FogStart));
		FogC->SetVolumetricFogStartDistance(FMath::Max(VolStart0, FogStart));
		FogC->SetVolumetricFogNearFadeInDistance(FMath::Max(VolFade0, FogStart * FMath::Clamp(VLDNTune(TEXT("HazeStartFade"), 1.f), 0.f, 4.f)));
		// a glow in the haze towards the light: warm towards the low sun, a pale blue round the moon (beyond the
		// volumetric fog's reach, where the height fog is drawn: the distance)
		const FLinearColor GoldHaze = FLinearColor(1.f, 0.62f, 0.28f) * VLDNTune(TEXT("GoldHaze"), 1.2f);
		const FLinearColor MoonHaze = FLinearColor(0.30f, 0.42f, 0.70f) * VLDNTune(TEXT("MoonHaze"), 0.22f);
		FogC->SetDirectionalInscatteringColor((FogHaze0 * (Light * (1.f - Gold)) + GoldHaze * Gold + MoonHaze * MoonK) * HazeK);
		FogC->SetDirectionalInscatteringExponent(FMath::Lerp(FogHazeExp0, VLDNTune(TEXT("HazeExponent"), 5.f), FMath::Max(Gold, MoonK)));
	}
	// the air's own glow round the moon (the atmosphere's Mie scattering: the halo), eased in with the night
	if (USkyAtmosphereComponent* Air = Atmosphere ? Atmosphere->GetComponent() : nullptr)
	{
		const float Want = Mie0 * FMath::Lerp(1.f, VLDNTune(TEXT("NightMie"), 2.4f), Dark) * FMath::Lerp(1.f, FMath::Clamp(VLDNTune(TEXT("FarMie"), 0.35f), 0.f, 1.f), Clear);
		const float WantAerial = Aerial0 * FMath::Lerp(1.f, FMath::Clamp(VLDNTune(TEXT("FarAerial"), 0.35f), 0.f, 1.f), Clear);
		if (!FMath::IsNearlyEqual(Air->AerialPespectiveViewDistanceScale, WantAerial, 0.002f))
		{
			Air->SetAerialPespectiveViewDistanceScale(WantAerial);
		}
		if (!FMath::IsNearlyEqual(Air->MieScatteringScale, Want, 0.002f))
		{
			Air->SetMieScatteringScale(Want);
		}
		if (bGoldLevel)
		{
			// (a level built at golden hour: the sky was made bluer for its low orange sun; under the midday's own
			// light that much is too much. As built at dawn, dusk and night; eased toward plain by day)
			const float Plain = Light * (1.f - Gold) * VLDNTune(TEXT("NoonSkyPlain"), 0.7f);
			const FLinearColor Factor = DNMix(SkyFactor0, FLinearColor(VLDNTune(TEXT("NoonSkyR"), 1.f), VLDNTune(TEXT("NoonSkyG"), 1.f), VLDNTune(TEXT("NoonSkyB"), 1.f)), Plain);
			if (!Factor.Equals(Air->SkyLuminanceFactor, 0.004f))
			{
				Air->SetSkyLuminanceFactor(Factor);
			}
		}
	}

	// ---- the grade
	if (Grade)
	{
		FPostProcessSettings& S = Grade->Settings;
		S.AutoExposureBias = Exposure0 + VLDNTune(TEXT("NightExposure"), 0.3f) * Dark + VLDNTune(TEXT("GoldExposure"), 0.f) * Gold + LowSunExposure * LowSun + VLDNTune(TEXT("DuskExposure"), 0.f) * Twi;
		S.WhiteTemp = FMath::Lerp(WhiteTemp0, VLDNTune(TEXT("NightTemp"), 5900.f), Dark) + VLDNTune(TEXT("GoldTemp"), 500.f) * Gold;
		const float Sat = FMath::Lerp(1.f, VLDNTune(TEXT("NightSat"), 0.85f), Dark) * (1.f + VLDNTune(TEXT("GoldSat"), 0.06f) * Gold);
		S.ColorSaturation = FVector4(Saturation0.X * Sat, Saturation0.Y * Sat, Saturation0.Z * Sat, Saturation0.W);
		const float Con = FMath::Lerp(1.f, VLDNTune(TEXT("NightContrast"), 1.f), Dark) * VLDNTune(TEXT("ShadeContrast"), 1.f);
		S.ColorContrast = FVector4(Contrast0.X * Con, Contrast0.Y * Con, Contrast0.Z * Con, Contrast0.W);
		// (the shade, above)
		S.LumenSkylightLeaking = FMath::Clamp(VLDNTune(TEXT("ShadeLeak"), 0.1f), 0.f, 1.f);
		S.FilmToe = FMath::Clamp(VLDNTune(TEXT("ShadeToe"), 0.55f), 0.f, 1.f);
		const float ShadeGamma = FMath::Max(FMath::Lerp(VLDNTune(TEXT("ShadeGamma"), 1.15f), VLDNTune(TEXT("ShadeGammaNight"), 1.06f), Dark), 0.1f);
		S.ColorGammaShadows = FVector4(ShadeGamma, ShadeGamma, ShadeGamma, 1.0);
		const FLinearColor Gain = DNMix(FLinearColor::White, FLinearColor(VLDNTune(TEXT("NightGainR"), 0.90f), VLDNTune(TEXT("NightGainG"), 0.97f), VLDNTune(TEXT("NightGainB"), 1.10f)), Dark);
		S.ColorGain = FVector4(Gain.R, Gain.G, Gain.B, 1.0);
		S.BloomIntensity = Bloom0 * FMath::Lerp(1.f, VLDNTune(TEXT("NightBloom"), 1.0f), Dark);
	}

	// ---- what the materials are told
	if (Params)
	{
		if (UMaterialParameterCollectionInstance* I = World->GetParameterCollectionInstance(Params))
		{
			// the rim light on the troops: the colour of whichever light is up, from where it stands
			const FLinearColor RimDay = SunColor0 * VLDNTune(TEXT("RimDay"), 0.10f);
			const FLinearColor RimGold = FLinearColor(1.f, 0.62f, 0.26f) * VLDNTune(TEXT("RimGold"), 1.0f);
			const FLinearColor RimNight = FLinearColor(0.34f, 0.56f, 1.f) * VLDNTune(TEXT("RimNight"), 0.6f);
			const float SunShare = DNSmooth(-3.f, 1.f, SunElev);
			// (the moon's rim comes with its height, sooner than its light: RimMoonFull degrees up. The sun and the moon
			// stand across the sky from each other, and for the few seconds both have a share the rim's direction
			// swings from the one over the top to the other, by their shares: it never jumps from side to side, and the
			// figures are never without it)
			const float MoonShare = bMoonUp ? DNSmooth(0.f, FMath::Max(VLDNTune(TEXT("RimMoonFull"), 4.f), 0.5f), MoonElev) : 0.f;
			const FLinearColor Rim = DNMix(RimDay, RimGold, Gold) * SunShare + RimNight * MoonShare;
			const FVector To = (SunDir * (SunShare - MoonShare) + FVector(0.f, 0.f, 2.f * FMath::Min(SunShare, MoonShare) + 1e-4f)).GetSafeNormal();
			CurveRim = Rim.GetLuminance();
			I->SetVectorParameterValue(TEXT("RimColor"), Rim);
			I->SetVectorParameterValue(TEXT("LightDir"), FLinearColor(float(To.X), float(To.Y), float(To.Z), 0.f));
			// (how thin the rim is, and how much of it follows the part's outline, not its blocks' faces)
			I->SetScalarParameterValue(TEXT("RimPower"), VLDNTune(TEXT("RimPower"), 3.5f));
			I->SetScalarParameterValue(TEXT("RimRound"), VLDNTune(TEXT("RimRound"), 0.7f));
			// the clouds (unlit): white by day, gold and rose at dusk, slate blue under the moon
			const FLinearColor CloudGold(VLDNTune(TEXT("CloudGoldR"), 1.f), VLDNTune(TEXT("CloudGoldG"), 0.78f), VLDNTune(TEXT("CloudGoldB"), 0.60f));
			const FLinearColor CloudNight = FLinearColor(0.085f, 0.12f, 0.22f) * VLDNTune(TEXT("CloudNight"), 0.55f) * (0.45f + 0.55f * MoonK);
			const FLinearColor CloudDusk(0.30f, 0.26f, 0.36f);
			FLinearColor Cloud = DNMix(FLinearColor::White, CloudGold, Gold);
			Cloud = DNMix(CloudDusk, Cloud, DNSmooth(-3.f, 3.f, SunElev));
			Cloud = DNMix(CloudNight, Cloud, 1.f - DNSmooth(0.4f, 1.f, Dark));
			Cloud *= FMath::Lerp(1.f, VLDNTune(TEXT("CloudGoldDim"), 0.62f), Gold);
			I->SetVectorParameterValue(TEXT("CloudTint"), Cloud);
			CurveCloud = Cloud.GetLuminance();
			// a little cool fill on the troops at night: the sides away from the moon stay dimly readable
			I->SetVectorParameterValue(TEXT("FillColor"), FLinearColor(0.30f, 0.44f, 0.80f) * (VLDNTune(TEXT("NightFill"), 0.1f) * Dark));
			I->SetScalarParameterValue(TEXT("Night"), Dark);
			I->SetScalarParameterValue(TEXT("StarFade"), Dark * Dark * VLDNTune(TEXT("Stars"), 1.f));
		}
	}

	// ---- the stars
	if (Stars)
	{
		const bool bShow = Dark > 0.02f;
		if (Stars->IsVisible() != bShow)
		{
			Stars->SetVisibility(bShow);
		}
		if (bShow)
		{
			const APlayerController* PC = World->GetFirstPlayerController();
			if (const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr)
			{
				StarActor->SetActorLocation(Cam->GetCameraLocation());
			}
		}
	}

	// ---- vl.DN.Curve 1: what was set, a line for every second of the cycle that passes
	if (CVarDNCurve.GetValueOnGameThread() != 0 && FMath::FloorToInt(Time) != CurveSecond)
	{
		CurveSecond = FMath::FloorToInt(Time);
		const USkyLightComponent* SkyC = Sky ? Sky->GetLightComponent() : nullptr;
		const UExponentialHeightFogComponent* FogC = Fog ? Fog->GetComponent() : nullptr;
		UE_LOG(LogSovereignRealms, Log, TEXT("dncurve: t=%.2f sunup=%.3f sunlux=%.4f sunlit=%d sunshadow=%d moonlux=%.4f moonfill=%.4f sky=%.4f exposure=%.4f fog=%.6f foglum=%.5f rim=%.4f cloud=%.4f light=%.4f dark=%.4f gold=%.4f twi=%.4f stars=%.4f lamps=%.4f"),
			Time, SunElev, SunC->IsVisible() ? SunC->Intensity : 0.f, bSunLights ? 1 : 0, bSunShadows ? 1 : 0, MoonC && bMoonShown ? MoonC->Intensity : 0.f, CurveFill,
			SkyC ? SkyC->Intensity : 0.f, Grade ? Grade->Settings.AutoExposureBias : 0.f, FogC ? FogC->FogDensity : 0.f, FogC ? FogC->FogInscatteringLuminance.GetLuminance() : 0.f,
			CurveRim, CurveCloud, Light, Dark, Gold, Twi, Dark * Dark * VLDNTune(TEXT("Stars"), 1.f), FMath::Lerp(VLDNTune(TEXT("LampDay"), 0.3f), 1.f, Dark));
	}
}

// ------------------------------------------------------------------------------------------------ the lamps

void UVLDayNight::AdoptLamp(UPointLightComponent* C, float Size, float Radius0)
{
	FLamp& L = Lamps.AddDefaulted_GetRef();
	L.Light = C;
	L.Size = FMath::Clamp(Size, 0.25f, 1.f);
	L.Radius0 = Radius0;
	C->SetMobility(EComponentMobility::Movable);
	if (C->LightFunctionMaterial)
	{
		C->SetLightFunctionMaterial(nullptr);
		L.bFlicker = true;
		const FVector At = C->GetComponentLocation();
		L.Phase = FMath::Frac(float(At.X * 0.0131 + At.Y * 0.0217)) * 41.f;
	}
	// as the torches: not the inverse-square falloff (to reach twice as far it would have to burn the lantern's
	// own post white), a broad pool with a soft edge
	C->bUseInverseSquaredFalloff = false;
	C->SetSourceRadius(24.f);
	C->SetIndirectLightingIntensity(0.f);
	C->SetCastShadows(false);
	C->SetLightColor(FLinearColor(1.f, 0.50f, 0.19f));       // (a lamp: warm yellow, about 2600 K; a flame is redder)
	// (2026-12-05, the owner: "the lights are no longer rendered after we zoom out a certain amount ... it makes the entire
	// map look dark unless we zoom in". The maps baked a draw distance of 300 m into every lamp (Tools/ue/build_level.py
	// lamp_draw) and the lower presets cut it to 225 and 150 m (r.LightMaxDrawDistanceScale), while the overview stands
	// 680 m and more from the ground: from there not one lamp shone. Now none: LampDraw > 0 brings one back.)
	const float Draw = FMath::Max(VLDNTune(TEXT("LampDraw"), 0.f), 0.f);
	C->SetMaxDrawDistance(Draw);
	C->SetMaxDistanceFadeRange(Draw * 0.25f);
	C->MarkRenderStateDirty();
	bLampsNew = true;
}

void UVLDayNight::TickLamps(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	const float Bright = VLDNTune(TEXT("LampLight"), 4.f), Spread = VLDNTune(TEXT("LampSpread"), 2.1f), Day = VLDNTune(TEXT("LampDay"), 0.3f),
		Falloff = VLDNTune(TEXT("LampFalloff"), 2.2f), Draw = FMath::Max(VLDNTune(TEXT("LampDraw"), 0.f), 0.f);
	// ---- every two seconds: the level's lamps not yet taken over (a streamed part of the map brings its own)
	LampClock -= DeltaSeconds;
	if (LampClock <= 0.f)
	{
		LampClock = 2.f;
		for (TActorIterator<APointLight> It(World); It; ++It)
		{
			UPointLightComponent* C = Cast<UPointLightComponent>(It->GetLightComponent());
			if (!C || LampsSeen.Contains(C))
			{
				continue;
			}
			LampsSeen.Add(C);
			// (built with 9 candelas times its size, 0.25 .. 1, over 480 cm times 0.6 + 0.4 size)
			AdoptLamp(C, C->Intensity / 9.f, C->AttenuationRadius);
		}
	}
	// ---- from far up their pools are wider (2026-12-05): a lamp's few metres of light is a speck from the overview, 680 m
	// and more from the ground, and the map read as dark; from 600 m up LampFarSpread (1.3) times as wide, eased in from
	// 150 m up. In steps of a twentieth, so they are not set again for every frame of a zoom. (What it costs is the lit
	// area: measured on the M5 Pro at 1920 x 1080 over L_Realm's 378 lamps at night from the whole-map overview, x 1.3
	// +1.2 ms of GPU, x 1.5 +3.8 ms, x 2 +5.6 ms.)
	float Wide = 1.f;
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
		const float Up = Cam ? float(Cam->GetCameraLocation().Z) : 0.f;
		Wide = 1.f + (FMath::Max(VLDNTune(TEXT("LampFarSpread"), 1.3f), 1.f) - 1.f) * DNSmooth(15000.f, 60000.f, Up);
		Wide = FMath::RoundToFloat(Wide * 20.f) / 20.f;
	}
	// ---- the flicker of the lamps that were built with one (a slow swell, a breath, a small quick tremble: the light
	// function's own formula), on those within 90 m of the camera; the rest burn steadily a little under their strength
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
		const FVector Eye = Cam ? Cam->GetCameraLocation() : FVector::ZeroVector;
		const float T = float(World->GetTimeSeconds());
		const float Amount = FMath::Clamp(VLDNTune(TEXT("LampFlicker"), 0.3f), 0.f, 0.9f);
		for (FLamp& L : Lamps)
		{
			UPointLightComponent* C = L.bFlicker ? L.Light.Get() : nullptr;
			if (!C || L.Base <= 0.f)
			{
				continue;
			}
			float F = 0.f;
			if (Cam && FVector::DistSquared(Eye, C->GetComponentLocation()) < FMath::Square(9000.f))
			{
				F = 0.5f * FMath::Sin(T * 2.3f + L.Phase) + 0.32f * FMath::Sin(T * 5.9f + L.Phase * 1.7f) + 0.18f * FMath::Sin(T * 13.7f + L.Phase * 2.9f);
			}
			const float Want = L.Base * (1.f - Amount * (0.5f - 0.5f * F));
			if (FMath::Abs(Want - L.Shown) > L.Base * 0.01f)
			{
				L.Shown = Want;
				C->SetIntensity(Want);
			}
		}
	}
	// ---- their strength follows the night (set when it has moved, not every frame)
	const float Key = Dark + Bright * 7.f + Spread * 13.f + Day * 17.f + Falloff * 19.f + Draw * 0.001f + Wide * 23.f;
	if (!bLampsNew && FMath::IsNearlyEqual(Key, LampKey, 0.004f))
	{
		return;
	}
	bLampsNew = false;
	LampKey = Key;
	for (int32 i = Lamps.Num() - 1; i >= 0; --i)
	{
		UPointLightComponent* C = Lamps[i].Light.Get();
		if (!C)
		{
			Lamps.RemoveAtSwap(i, EAllowShrinking::No);
			continue;
		}
		C->SetLightFalloffExponent(Falloff);
		C->SetAttenuationRadius(Lamps[i].Radius0 * Spread * Wide);
		Lamps[i].Base = Bright * (0.55f + 0.45f * Lamps[i].Size) * FMath::Lerp(Day, 1.f, Dark);
		Lamps[i].Shown = -1.f;
		if (!Lamps[i].bFlicker)
		{
			C->SetIntensity(Lamps[i].Base);
		}
		if (C->MaxDrawDistance != Draw)
		{
			C->SetMaxDrawDistance(Draw);
			C->SetMaxDistanceFadeRange(Draw * 0.25f);
		}
	}
}

// ------------------------------------------------------------------------------------------------ fireflies

void UVLDayNight::TickFireflies(float DeltaSeconds, float Presence)
{
	UWorld* World = GetWorld();
	if (!FireflySystem || !StarActor)
	{
		return;
	}
	const int32 Max = CVarFireflies.GetValueOnGameThread() != 0 ? FMath::Clamp(CVarFirefliesMax.GetValueOnGameThread(), 0, 24) : 0;
	// only at night (the owner, 2026-12-03): none by day or in the golden hour. The first pockets come once the dusk is
	// over (the sun 9 degrees under the horizon), and the last go out as the dawn begins
	const bool bNight = Presence > 0.97f && Max > 0;
	const APlayerController* PC = World->GetFirstPlayerController();
	const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
	const FVector Eye = Cam ? Cam->GetCameraLocation() : FVector::ZeroVector;
	const float Far = VLDNTune(TEXT("FireflyFar"), 14000.f);
	for (int32 i = 0; i < Pockets.Num(); ++i)
	{
		FPocket& P = Pockets[i];
		UNiagaraComponent* Fx = P.Fx.Get();
		if (P.bOn)
		{
			P.Left -= DeltaSeconds;
			if (P.Left <= 0.f || !bNight || i >= Max || !Cam || FVector::DistSquared(Eye, P.At) > FMath::Square(Far))
			{
				// it goes out: no new flies, those in the air live out their few seconds
				P.bOn = false;
				P.Rest = 6.f + 14.f * DNRand(++FireflySeed, 71);
				if (Fx)
				{
					Fx->Deactivate();
				}
			}
		}
		else
		{
			P.Rest -= DeltaSeconds;
		}
	}
	if (!bNight || !Cam)
	{
		return;
	}
	FireflyClock -= DeltaSeconds;
	if (FireflyClock > 0.f)
	{
		return;
	}
	FireflyClock = 0.5f;
	while (Pockets.Num() < Max)
	{
		FPocket& P = Pockets.AddDefaulted_GetRef();
		P.Rest = 1.f + 12.f * DNRand(Pockets.Num(), 70);         // (they do not all come at dusk's first minute)
	}
	int32 Free = INDEX_NONE;
	for (int32 i = 0; i < FMath::Min(Max, Pockets.Num()); ++i)
	{
		if (!Pockets[i].bOn && Pockets[i].Rest <= 0.f)
		{
			Free = i;
			break;
		}
	}
	if (Free == INDEX_NONE)
	{
		return;
	}
	// a place for it: somewhere on the ground in front of the camera, by a tree or by the water. Eight tries a turn.
	for (int32 Try = 0; Try < 8; ++Try)
	{
		if (PlaceFireflies(Free, Eye, Cam->GetCameraRotation().Vector()))
		{
			break;
		}
	}
}

bool UVLDayNight::PlaceFireflies(int32 Free, const FVector& Eye, const FVector& Fwd)
{
	UWorld* World = GetWorld();
	const uint32 Seed = uint32(++FireflySeed);
	// (where the view meets the ground, roughly: from 12 m to 60 m ahead)
	const float Down = FMath::Max(float(-Fwd.Z), 0.08f);
	const float Ahead = FMath::Clamp(1500.f / Down, 1200.f, 7000.f);
	FVector Try = Eye + Fwd * Ahead;
	const float Ang = DNRand(Seed, 1) * 2.f * PI, Rad = 300.f + 5200.f * FMath::Sqrt(DNRand(Seed, 2));
	Try += FVector(FMath::Cos(Ang) * Rad, FMath::Sin(Ang) * Rad, 0.f);
	FCollisionQueryParams Q(TEXT("Fireflies"), false);
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, FVector(Try.X, Try.Y, Eye.Z + 2000.f), FVector(Try.X, Try.Y, Eye.Z - 30000.f), ECC_Visibility, Q))
	{
		return false;
	}
	const AActor* Ground = Hit.GetActor();
	if (!Ground || Ground->IsA<APawn>() || Ground->ActorHasTag(TEXT("Water")) || Ground->ActorHasTag(TEXT("Backdrop")) || Hit.ImpactNormal.Z < 0.7f)
	{
		return false;
	}
	const FVector At = Hit.ImpactPoint;
	for (const FPocket& P : Pockets)
	{
		if ((P.bOn || P.Rest > 0.f) && FVector::DistSquared2D(P.At, At) < FMath::Square(1300.f))
		{
			return false;         // (not where one glows or has just glowed)
		}
	}
	// anywhere on open ground (grass, meadows, field edges; the owner, 2026-12-03), not only by a tree or the water
	bool bGood = VLDNTune(TEXT("FireflyAnywhere"), 1.f) > 0.5f;
	if (!bGood)
	{
		// by a tree: a trunk within 6 m
		TArray<FOverlapResult> Over;
		World->OverlapMultiByChannel(Over, At + FVector(0.f, 0.f, 120.f), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(600.f), Q);
		for (const FOverlapResult& O : Over)
		{
			const AActor* A = O.GetActor();
			if (A && (A->IsA<AVLForest>() || A->IsA<AVLTree>()))
			{
				bGood = true;
				break;
			}
		}
	}
	for (int32 k = 0; k < 4 && !bGood; ++k)
	{
		// by the water: water within 8 m
		const FVector Side = At + FVector(k == 0 ? 800.f : k == 1 ? -800.f : 0.f, k == 2 ? 800.f : k == 3 ? -800.f : 0.f, 0.f);
		FHitResult W;
		if (World->LineTraceSingleByChannel(W, Side + FVector(0.f, 0.f, 600.f), Side - FVector(0.f, 0.f, 900.f), ECC_Visibility, Q))
		{
			bGood = W.GetActor() && W.GetActor()->ActorHasTag(TEXT("Water"));
		}
	}
	if (!bGood)
	{
		return false;
	}
	FPocket& P = Pockets[Free];
	UNiagaraComponent* Fx = P.Fx.Get();
	if (!Fx)
	{
		Fx = NewObject<UNiagaraComponent>(StarActor);
		Fx->SetAbsolute(true, true, true);
		Fx->SetupAttachment(StarActor->GetRootComponent());
		Fx->SetAutoActivate(false);
		Fx->SetAsset(FireflySystem);
		Fx->SetCastShadow(false);
		Fx->RegisterComponent();
		P.Fx = Fx;
	}
	P.At = At;
	P.Left = 22.f + 26.f * DNRand(Seed, 5);
	P.bOn = true;
	Fx->SetWorldLocation(At + FVector(0.f, 0.f, 115.f));      // (the pocket is a flat ball 2 m deep: its flies 0.15 to 2.2 m up)
	Fx->Activate(false);
	return true;
}
