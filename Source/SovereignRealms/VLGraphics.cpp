// The Graphics settings: see VLGraphics.h.

#include "VLGraphics.h"
#include "VLNet.h"
#include "VLKing.h"
#include "VLPlayerController.h"
#include "VLLoadingScreen.h"
#include "SovereignRealms.h"
#include "ShaderCompiler.h"
#include "ShaderPipelineCache.h"
#include "AudioDevice.h"
#include "DynamicRHI.h"
#include "Misc/App.h"
#include "RenderTimer.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/GameUserSettings.h"
#include "Widgets/SWindow.h"
#include "Engine/PointLight.h"
#include "Engine/DirectionalLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/LocalLightComponent.h"
#include "UObject/UObjectIterator.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LegacyScreenPercentageDriver.h"
#include "Misc/ConfigCacheIni.h"
#include "UnrealClient.h"
#if PLATFORM_MAC
#import <Foundation/NSProcessInfo.h>
#endif

int32 UVLGraphics::GraphicsMode = UVLGraphics::ModeSmart;
int32 UVLGraphics::Quality = UVLGraphics::High;
int32 UVLGraphics::RenderScale = 100;
int32 UVLGraphics::DynamicRes = UVLGraphics::DynOff;
int32 UVLGraphics::UserFrameCap = 60;
bool UVLGraphics::bMenuThrottle = false;
bool UVLGraphics::bLoaded = false;
bool UVLGraphics::bFarFog = false;

namespace
{
	// What each preset asks of the engine. High has no column: it is whatever the variable was when the game started
	// (the project's ini files and the engine's defaults), remembered the first time a preset is applied.
	struct FPresetVar
	{
		const TCHAR* Name;
		const TCHAR* Medium;      // (nullptr: as High)
		const TCHAR* Low;
		const TCHAR* Far = nullptr;      // on every preset while the camera is far above the ground (UpdateFarFog)
		IConsoleVariable* Var = nullptr;
		FString Start;
	};
	FPresetVar PresetVars[] = {
		// Lumen off on Low: the movable sky light lights the shade, with distance-field ambient occlusion (the project
		// generates mesh distance fields) and the screen-space one
		{ TEXT("r.DynamicGlobalIlluminationMethod"), nullptr, TEXT("0") },
		{ TEXT("r.ReflectionMethod"), nullptr, TEXT("0") },
		// the fog's froxel grid: 12 px / 64 slices on High (DefaultEngine.ini), coarser on Medium/Low and far overview
		{ TEXT("r.VolumetricFog"), nullptr, TEXT("0") },
		{ TEXT("r.VolumetricFog.GridPixelSize"), TEXT("16"), TEXT("16"), TEXT("32") },
		{ TEXT("r.VolumetricFog.GridSizeZ"), TEXT("64"), TEXT("64"), TEXT("32") },
		// The sun's shadows stay virtual shadow maps on every preset (cascades would have to span the realm's 1,100 m
		// shadow distance); the lower presets draw them at a lower resolution with fewer filter rays.
		{ TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), TEXT("-0.5"), TEXT("0.5") },
		{ TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving"), TEXT("-0.5"), TEXT("0.5") },
		{ TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional"), nullptr, TEXT("4") },
		{ TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional"), nullptr, TEXT("2") },
		// half-res Lumen reflections, lower card capture refresh on Medium, and smaller VSM page pool on Medium/Low (High keeps startup values untouched)
		{ TEXT("r.Lumen.Reflections.DownsampleFactor"), TEXT("2"), TEXT("2") },
		{ TEXT("r.LumenScene.SurfaceCache.CardCaptureRefreshFraction"), TEXT("0.01"), nullptr },
		{ TEXT("r.Shadow.Virtual.MaxPhysicalPages"), TEXT("1024"), TEXT("1024") },
		// screen-size + gaze troop rig LOD thresholds (High: 32 / 14 px; zoomed bow/spyglass stay full Tier 0 on all presets)
		{ TEXT("vl.Opt.RigFullPx"), TEXT("40"), TEXT("52") },
		{ TEXT("vl.Opt.RigMidPx"), TEXT("18"), TEXT("24") },
		// (2026-12-05: r.LightMaxDrawDistanceScale 0.75 / 0.5 is gone. It cut the lamps' baked 300 m to 225 and 150 m, and the
		// overview stands 680 m and more from the ground: the map went dark as one zoomed out. The lamps have no draw
		// distance now, UVLDayNight::AdoptLamp; a lower preset has fewer lights near the camera instead, never none far off)
		// the troops' torches and lanterns with a light of their own, the nearest to the camera (64 on High); the rest are lit
		// by their group's merged light, at most so many groups (48 on High; VLTorch.h); the Niagara flames (96 on High)
		{ TEXT("vl.Torch.Lights"), TEXT("40"), TEXT("24") },
		{ TEXT("vl.Torch.Groups"), TEXT("32"), TEXT("24") },
		{ TEXT("vl.Torch.Flames"), TEXT("64"), TEXT("32") },
		// the fires' lights (a burning building's: VLFX.h), a budget of their own (16 on High)
		{ TEXT("vl.FX.FireLights"), TEXT("10"), TEXT("6") },
		{ TEXT("vl.FX.State.MaxPatches"), TEXT("64"), TEXT("44") },
		// the catapults' fire as Niagara Fluids simulations (5 on High; sprites beyond: VLCatapult.h)
		{ TEXT("vl.Catapult.Fluids"), TEXT("3"), TEXT("0") },
		// the fireflies' pockets round the camera (20 on High)
		{ TEXT("vl.Fireflies.Max"), TEXT("14"), TEXT("8") },
		// (2026-12-09, the consolidated Graphics setting) FluidNinja (VLNinja.h; Docs/UE59/FLUIDNINJA.md): the share of
		// its simulation budget (8 overhead, 6 on foot on High; 6 / 4 on Medium, 4 / 3 on Low) and of its reach (260 m)
		{ TEXT("vl.Ninja.Sims"), TEXT("0.75"), TEXT("0.5") },
		{ TEXT("vl.Ninja.Distance"), TEXT("0.85"), TEXT("0.7") },
		// the water: second-generation ripples and splashes a second, the splashes of the first, how far they and a
		// fall's spray are shown
		{ TEXT("vl.Water2.Rate"), TEXT("0.75"), TEXT("0.5") },
		{ TEXT("vl.Water2.FallDist"), TEXT("220"), TEXT("180") },
		{ TEXT("vl.Water.FX.PerSecond"), TEXT("8"), TEXT("5") },
		{ TEXT("vl.Water.FX.Dist"), TEXT("260"), TEXT("200") },
		// the shared effects library: how many of each at once and how far they are shown
		{ TEXT("vl.FX.Caps"), TEXT("0.8"), TEXT("0.6") },
		{ TEXT("vl.FX.Distance"), TEXT("0.85"), TEXT("0.7") },
		// a falling building: fragments and sections at once, buildings falling at once, buildings smoking / burning
		{ TEXT("vl.FX.Break.Grid.MaxBodies"), TEXT("32"), TEXT("20") },
		{ TEXT("vl.FX.Break.MaxBodies"), TEXT("16"), TEXT("12") },
		{ TEXT("vl.FX.Break.MaxCollapses"), TEXT("4"), TEXT("3") },
		{ TEXT("vl.FX.State.MaxBuildings"), TEXT("12"), TEXT("8") },
		// audio: no reverb submix on Low (the voice count: ApplyAudioQuality)
		{ TEXT("au.DisableReverbSubmix"), nullptr, TEXT("1") },
	};

	// ---- the ladder (VLGraphics.h): best first. The fixed presets are rungs too.
	struct FRung
	{
		int32 Quality;
		int32 Scale;
	};
	const FRung Rungs[] = {
		{ UVLGraphics::High, 100 }, { UVLGraphics::High, 85 },
		{ UVLGraphics::Medium, 85 }, { UVLGraphics::Medium, 70 },
		{ UVLGraphics::Low, 70 }, { UVLGraphics::Low, 60 }, { UVLGraphics::Low, 50 },
	};
	constexpr int32 NumRungs = UE_ARRAY_COUNT(Rungs);
	int32 RungOfMode(int32 InMode)
	{
		return InMode == UVLGraphics::ModeLow ? 4 : (InMode == UVLGraphics::ModeMedium ? 2 : 0);
	}
	// the audio device's voices on each tier, a share of what the project's audio settings give it
	const float AudioVoiceScale[UVLGraphics::NumQualities] = { 0.625f, 0.75f, 1.f };
	bool bVarsCaptured = false;
	IConsoleVariable* ScreenPercentageVar = nullptr;
	IConsoleVariable* MaxFpsVar = nullptr;
	IConsoleVariable* DynOpModeVar = nullptr;
	IConsoleVariable* DynBudgetVar = nullptr;
	IConsoleVariable* DynMinVar = nullptr;
	IConsoleVariable* DynMaxVar = nullptr;
	FString ScreenPercentageStart;
	FString MaxFpsStart;
	FString DynOpModeStart;
	FString DynBudgetStart;
	FString DynMinStart;
	FString DynMaxStart;

	TAutoConsoleVariable<int32> CVarThermalGuard(TEXT("vl.Opt.ThermalGuard"), 1,
		TEXT("1: on macOS, cap frame rate (and engage dynamic resolution under Critical heat) when Low Power Mode or Serious/Critical thermal state is reported. 0: off."));
	TAutoConsoleVariable<int32> CVarIdleThrottle(TEXT("vl.Opt.IdleThrottle"), 1,
		TEXT("1: lower the frame-rate cap in menus (30 fps) and while unfocused (15 fps) to cut laptop heat and battery draw. 0: off."));

	const int32 PresetScale[UVLGraphics::NumQualities] = { 70, 85, 100 };

	TAutoConsoleVariable<int32> CVarFarFog(TEXT("vl.Opt.FarFog"), 1,
		TEXT("1: the volumetric fog's grid is coarse (32 px, 32 slices) while the camera is so far above the ground that nothing but air is inside the fog volume. 0: never."));

	void CaptureVars()
	{
		if (bVarsCaptured)
		{
			return;
		}
		bVarsCaptured = true;
		for (FPresetVar& V : PresetVars)
		{
			V.Var = IConsoleManager::Get().FindConsoleVariable(V.Name);
			if (V.Var)
			{
				V.Start = V.Var->GetString();
			}
			else
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("graphics: no console variable %s"), V.Name);
			}
		}
		auto Capture = [](const TCHAR* Name, IConsoleVariable*& OutVar, FString& OutStart)
		{
			OutVar = IConsoleManager::Get().FindConsoleVariable(Name);
			if (OutVar)
			{
				OutStart = OutVar->GetString();
			}
		};
		Capture(TEXT("r.ScreenPercentage"), ScreenPercentageVar, ScreenPercentageStart);
		Capture(TEXT("t.MaxFPS"), MaxFpsVar, MaxFpsStart);
		Capture(TEXT("r.DynamicRes.OperationMode"), DynOpModeVar, DynOpModeStart);
		Capture(TEXT("r.DynamicRes.FrameTimeBudget"), DynBudgetVar, DynBudgetStart);
		Capture(TEXT("r.DynamicRes.MinScreenPercentage"), DynMinVar, DynMinStart);
		Capture(TEXT("r.DynamicRes.MaxScreenPercentage"), DynMaxVar, DynMaxStart);
	}

	/** The share of the window's resolution the engine renders at by itself (r.ScreenPercentage 0), for a view of this size. */
	float AutoResolutionFraction(const FIntPoint& ViewSize)
	{
		static const IConsoleVariable* Default = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage.Default"));
		static const IConsoleVariable* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage.Default.Desktop.Mode"));
		FStaticResolutionFractionHeuristic Heuristic;
		Heuristic.Settings.Mode = EScreenPercentageMode(FMath::Clamp(Mode ? Mode->GetInt() : 1, 0, 2));
		Heuristic.Settings.GlobalResolutionFraction = FMath::Clamp((Default ? Default->GetFloat() : 100.f) / 100.f, 0.25f, 1.f);
		Heuristic.TotalDisplayedPixelCount = FMath::Max(1, ViewSize.X * ViewSize.Y);
		Heuristic.DPIScale = 1.f;
		return FMath::Clamp(Heuristic.ResolveResolutionFraction(), 0.25f, 1.f);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdQuality(TEXT("vl.Gfx.Quality"), TEXT("0 Low, 1 Medium, 2 High (with the preset's render scale; not saved)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0)
			{
				UVLGraphics::SetQuality(World, FCString::Atoi(*Args[0]));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: quality %s, render scale %d%%"), UVLGraphics::QualityName(UVLGraphics::GetQuality()), UVLGraphics::GetRenderScale());
		}));

	// (for tuning Tools/ue/build_level.py's lamp_draw / lamp_fade in a running game; the maps carry the values)
	FAutoConsoleCommandWithWorldAndArgs CmdLamps(TEXT("vl.Gfx.Lamps"), TEXT("<max draw distance cm> <fade range cm>: on every point light actor of the level (0: no limit)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			int32 N = 0;
			float Draw = 0.f, Fade = 0.f;
			for (TActorIterator<APointLight> It(World); It; ++It)
			{
				if (ULightComponent* C = It->GetLightComponent())
				{
					if (Args.Num() > 0)
					{
						C->SetMaxDrawDistance(FCString::Atof(*Args[0]));
						C->SetMaxDistanceFadeRange(Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f);
					}
					Draw = C->MaxDrawDistance;
					Fade = C->MaxDistanceFadeRange;
					++N;
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: %d lamp(s), max draw distance %.0f, fade range %.0f"), N, Draw, Fade);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdScale(TEXT("vl.Gfx.Scale"), TEXT("render scale, per cent of the engine's automatic resolution (50..100; not saved)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0)
			{
				UVLGraphics::SetRenderScale(World, FCString::Atoi(*Args[0]));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: quality %s, render scale %d%%"), UVLGraphics::QualityName(UVLGraphics::GetQuality()), UVLGraphics::GetRenderScale());
		}));

	// ---- the sun, for recording the showreel at another hour (capture only: nothing calls it; the level's own sun is
	// the game's, and `vl.Sun reset` puts it back). The sky (SkyAtmosphere) and the sky light (real-time capture) follow it.
	struct FSunStart
	{
		TWeakObjectPtr<UDirectionalLightComponent> Light;
		FRotator Rotation;
		float Intensity = 0.f;
		bool bUseTemperature = false;
		float Temperature = 6500.f;
		EComponentMobility::Type Mobility = EComponentMobility::Movable;
	};
	FSunStart GSunStart;

	UDirectionalLightComponent* FindSun(UWorld* World)
	{
		UDirectionalLightComponent* Best = nullptr;
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(It->GetLightComponent());
			if (C && (!Best || C->IsUsedAsAtmosphereSunLight()))
			{
				Best = C;
			}
		}
		return Best;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdSun(TEXT("vl.Sun"),
		TEXT("vl.Sun [Pitch Yaw [Intensity [Kelvin]]] | reset: turn the level's sun (pitch below 0: above the horizon; -8 a sunset), its strength (lux) and colour temperature, for recording; no arguments: log it; reset: as the level has it"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDirectionalLightComponent* Sun = World ? FindSun(World) : nullptr;
			if (!Sun)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Sun: no directional light"));
				return;
			}
			if (GSunStart.Light.Get() != Sun)
			{
				GSunStart.Light = Sun;
				GSunStart.Rotation = Sun->GetComponentRotation();
				GSunStart.Intensity = Sun->Intensity;
				GSunStart.bUseTemperature = Sun->bUseTemperature;
				GSunStart.Temperature = Sun->Temperature;
				GSunStart.Mobility = Sun->Mobility;
			}
			if (Args.Num() >= 1 && Args[0].Equals(TEXT("reset"), ESearchCase::IgnoreCase))
			{
				Sun->SetWorldRotation(GSunStart.Rotation);
				Sun->SetIntensity(GSunStart.Intensity);
				Sun->SetUseTemperature(GSunStart.bUseTemperature);
				Sun->SetTemperature(GSunStart.Temperature);
			}
			else if (Args.Num() >= 2)
			{
				if (Sun->Mobility != EComponentMobility::Movable)
				{
					Sun->SetMobility(EComponentMobility::Movable);
				}
				Sun->SetWorldRotation(FRotator(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), 0.f));
				if (Args.Num() >= 3)
				{
					Sun->SetIntensity(FCString::Atof(*Args[2]));
				}
				if (Args.Num() >= 4)
				{
					Sun->SetUseTemperature(true);
					Sun->SetTemperature(FCString::Atof(*Args[3]));
				}
			}
			const FRotator R = Sun->GetComponentRotation();
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.Sun: pitch %.1f yaw %.1f, %.2f lux, %s %.0f K (the level's: pitch %.1f yaw %.1f, %.2f lux)"), R.Pitch, R.Yaw, Sun->Intensity,
				Sun->bUseTemperature ? TEXT("temperature") : TEXT("no temperature"), Sun->Temperature, GSunStart.Rotation.Pitch, GSunStart.Rotation.Yaw, GSunStart.Intensity);
		}));

	// ---- the see-through outline (M_Silhouette, a blendable of the level's post-process volume), for recording the
	// showreel without it (capture only; the HUD mutes it behind the title screen the same way). 0: its weight is put
	// to 0 on every volume, each frame (a new match's volume too); 1: the weights it had are given back.
	TAutoConsoleVariable<int32> CVarSilhouette(TEXT("vl.Opt.Silhouette"), 1,
		TEXT("1: the player's units show gold through walls and trees, as always. 0: no outline (capture only: Tools/showreel.py)"));
	struct FMutedOutline
	{
		TWeakObjectPtr<APostProcessVolume> Volume;
		int32 Index = 0;
		float Weight = 1.f;
	};
	TArray<FMutedOutline> GMutedOutlines;
	// ---- nor through the hero's own eyes (first person, V): at eye height every wheat field, house wall, bush and the
	// view model's own bow stands in front of the player's crowd, and the outline filled them with ragged gold dither
	// patches (2026-12-10, Lanternwick with 200 troops about the farms). It is the overview's aid for finding one's
	// troops behind trees and roofs; the eyes see what is there. The units keep writing custom depth (nothing changes
	// for them going in and out of first person, so no hitch on V); only the post-process pass is left out.
	TAutoConsoleVariable<int32> CVarSilhouetteFP(TEXT("vl.Opt.SilhouetteFP"), 0,
		TEXT("0: no see-through outline while looking through the hero's eyes (first person). 1: shown there too, as before 2026-12-10"));

	bool LocalFirstPerson(UWorld* World)
	{
		const APlayerController* PC = VLNet::LocalController(World);
		if (!PC)
		{
			PC = World->GetFirstPlayerController();
		}
		const AVLKing* Hero = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
		return Hero && Hero->IsFirstPersonView();
	}

	void UpdateSilhouetteMute(UWorld* World)
	{
		const bool bCaptureOff = CVarSilhouette.GetValueOnGameThread() == 0;
		if (bCaptureOff || (CVarSilhouetteFP.GetValueOnGameThread() == 0 && LocalFirstPerson(World)))
		{
			for (TActorIterator<APostProcessVolume> It(World); It; ++It)
			{
				TArray<FWeightedBlendable>& Blends = It->Settings.WeightedBlendables.Array;
				for (int32 i = 0; i < Blends.Num(); ++i)
				{
					if (Blends[i].Object && Blends[i].Weight > 0.f && Blends[i].Object->GetName().Contains(TEXT("Silhouette")))
					{
						GMutedOutlines.Add({ *It, i, Blends[i].Weight });
						Blends[i].Weight = 0.f;
						UE_LOG(LogSovereignRealms, Log, TEXT("graphics: silhouette muted (%s)"), bCaptureOff ? TEXT("vl.Opt.Silhouette 0") : TEXT("first person"));
					}
				}
			}
		}
		else if (GMutedOutlines.Num() > 0)
		{
			for (const FMutedOutline& M : GMutedOutlines)
			{
				if (APostProcessVolume* V = M.Volume.Get(); V && V->Settings.WeightedBlendables.Array.IsValidIndex(M.Index) && V->Settings.WeightedBlendables.Array[M.Index].Weight == 0.f)
				{
					V->Settings.WeightedBlendables.Array[M.Index].Weight = M.Weight;
				}
			}
			GMutedOutlines.Reset();
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdDynRes(TEXT("vl.Gfx.DynRes"), TEXT("0 Off, 1 Target 60 fps, 2 Target 40 fps, 3 Target 30 fps (not saved)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0)
			{
				UVLGraphics::SetDynamicRes(World, FCString::Atoi(*Args[0]));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: dynamic resolution %s"), UVLGraphics::DynamicResName(UVLGraphics::GetDynamicRes()));
		}));
}

// ------------------------------------------------------------------------------------------------ Smart

// How Smart decides (UVLGraphics::UpdateSmart):
// - Where it starts: the rung this GPU reached last time (one step better: a session tends to end in its biggest
//   battle; and never more than a step below the guess), or a guess from its memory (10 GB and more: High; 7: High 85%;
//   5: Medium; 3.5: Medium 70%; less, or a GPU inside the processor: Low). Its memory also bounds the best rung (under
//   3.5 GB: Low at best; under 5 GB or integrated: Medium).
// - The view: the overhead camera and the hero on foot (his own camera, the first-person view) each keep a rung of
//   their own, because on foot the whole depth of the ground is in view (heavier). The first time on foot starts a
//   step below the overhead rung. Changing view jumps straight to that view's rung.
// - The measure: every frame's time (real, not dilated), the GPU's time, the game and render threads' times, averaged
//   over a second. Not counted: a map loading (the loading screen up) and shaders or pipeline states compiling, and the
//   5 s after them; menus (held at 30 fps), the window in the back (15 fps), a paused game, a frame of more than 250 ms
//   (a hitch), the 4 s after any change (the new rung's shaders and caches settling).
// - Down: 3 seconds in a row slower than the target by 12 % (60 fps: under about 53.5), or 2 seconds slower by 60 %
//   (under 37.5 fps: two rungs at once), and only when the graphics are what is slow (the GPU's or the render
//   thread's time is at least 85 % of the game thread's). A big battle held by the game thread is left alone: lower
//   graphics would not make it faster.
// - Up: 10 seconds in a row at the target with the GPU under 62 % of the frame (and the render thread under 75 %),
//   one rung. Every change waits 4 s before the next.
// - No flicker: a rung reached by going up that has to be left again within 30 s is not tried again for 60 s in that
//   view, then 120, 240 ... up to 10 minutes.
namespace
{
	TAutoConsoleVariable<float> CVarSmartFps(TEXT("vl.Gfx.SmartFps"), 60.f, TEXT("Smart graphics: the frame rate it aims at (the frame-rate limit instead, if that is lower)"));
	TAutoConsoleVariable<int32> CVarSmartLog(TEXT("vl.Gfx.SmartLog"), 0, TEXT("1: Smart graphics logs each second's sample (frame, GPU, game and render thread ms) and its counters"));

	struct FSmart
	{
		int32 Rung[2] = { -1, -1 };          // per view: 0 the overhead camera, 1 on foot; -1: not chosen yet
		int32 View = 0;
		int32 Best = 0;                      // the best rung this GPU may use (its memory)
		bool bHardware = false;
		FString Adapter;
		int32 VramMB = 0;
		bool bIntegrated = false;
		// what GameUserSettings.ini remembered (applied once the GPU is known to be the same one)
		FString SavedAdapter;
		int32 SavedRung[2] = { -1, -1 };
		// upgrades into a rung that did not hold are held back, per view, longer each time
		double UpLockUntil[2][NumRungs] = {};
		float UpLockLen[2][NumRungs] = {};
		double UpAt[2] = { -1e9, -1e9 };
		// a second's frames
		float Acc = 0.f, SumFrame = 0.f, SumGpu = 0.f, SumGame = 0.f, SumRender = 0.f;
		int32 N = 0;
		int32 SlowSecs = 0, SevereSecs = 0, FastSecs = 0;
		double SettleUntil = 0.0;
		float LastFrame = 0.f, LastGpu = 0.f, LastGame = 0.f, LastRender = 0.f;
		FString LastChange = TEXT("none yet");

		void ReadHardware()
		{
			if (bHardware || !GDynamicRHI)
			{
				return;
			}
			bHardware = true;
			Adapter = GRHIAdapterName;
			// (Apple silicon's GPU is "integrated" too, and no weak one: on the Mac only its memory counts)
			bIntegrated = GRHIDeviceIsIntegrated && !PLATFORM_MAC;
			FTextureMemoryStats Stats;
			RHIGetTextureMemoryStats(Stats);
			int64 Bytes = Stats.GetTotalDeviceWorkingMemory();
			if (Bytes <= 0)
			{
				Bytes = int64(GRHIGlobals.GpuInfo.DedicatedVideoMemory);
			}
			VramMB = int32(FMath::Max<int64>(Bytes, 0) / (1024 * 1024));
			Best = (VramMB > 0 && VramMB < 3584) ? 4 : (((VramMB > 0 && VramMB < 5120) || bIntegrated) ? 2 : 0);
			if (!SavedAdapter.IsEmpty() && SavedAdapter == Adapter)
			{
				for (int32 v = 0; v < 2; ++v)
				{
					if (SavedRung[v] >= 0 && Rung[v] < 0)
					{
						// (a step better than it ended, and never more than a step below the guess from its memory: one
						// bad session, a load measured or another program on the GPU, does not hold it down)
						Rung[v] = FMath::Clamp(FMath::Min(SavedRung[v] - 1, Guess() + v + 1), Best, NumRungs - 1);
					}
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: Smart: GPU %s, %d MB%s; best rung %d; start %d overhead / %d on foot (%s)"), *Adapter, VramMB,
				bIntegrated ? TEXT(" (integrated)") : TEXT(""), Best, Pick(0), Pick(1), Rung[0] >= 0 ? TEXT("as this GPU reached last time, a step better") : TEXT("from its memory"));
		}
		int32 Guess() const
		{
			int32 R = VramMB <= 0 ? 1 : (VramMB >= 10240 ? 0 : (VramMB >= 7168 ? 1 : (VramMB >= 5120 ? 2 : (VramMB >= 3584 ? 3 : 4))));
			return bIntegrated ? FMath::Max(R, 4) : R;
		}
		/** The rung a view starts at, without choosing it. */
		int32 Pick(int32 InView) const
		{
			int32 R = Rung[InView];
			if (R < 0)
			{
				// (on foot: a step below the overhead view; overhead: a step above the one on foot)
				R = Rung[1 - InView] >= 0 ? Rung[1 - InView] + (InView == 1 ? 1 : -1) : Guess() + (InView == 1 ? 1 : 0);
			}
			return FMath::Clamp(R, Best, NumRungs - 1);
		}
		int32 Current()
		{
			ReadHardware();
			Rung[View] = Pick(View);
			return Rung[View];
		}
		void Clear()
		{
			Acc = SumFrame = SumGpu = SumGame = SumRender = 0.f;
			N = 0;
			SlowSecs = SevereSecs = FastSecs = 0;
		}
		void Restart(double Settle = 4.0)
		{
			Clear();
			SettleUntil = FPlatformTime::Seconds() + Settle;
		}
	};
	FSmart GSmart;
	float GAudioScaleApplied = -1.f;

	void LoadSmart()
	{
		GConfig->GetString(TEXT("SovereignRealms.Video"), TEXT("SmartAdapter"), GSmart.SavedAdapter, GGameUserSettingsIni);
		GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("SmartRung"), GSmart.SavedRung[0], GGameUserSettingsIni);
		GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("SmartRungFoot"), GSmart.SavedRung[1], GGameUserSettingsIni);
	}

	void SaveSmart()
	{
		if (!GSmart.bHardware || GSmart.Rung[0] < 0)
		{
			return;
		}
		GConfig->SetString(TEXT("SovereignRealms.Video"), TEXT("SmartAdapter"), *GSmart.Adapter, GGameUserSettingsIni);
		GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("SmartRung"), GSmart.Rung[0], GGameUserSettingsIni);
		if (GSmart.Rung[1] >= 0)
		{
			GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("SmartRungFoot"), GSmart.Rung[1], GGameUserSettingsIni);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdGfxMode(TEXT("vl.Gfx.Mode"), TEXT("0 Smart, 1 Low, 2 Medium, 3 High (the Settings row; not saved from here)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0)
			{
				UVLGraphics::SetMode(World, FCString::Atoi(*Args[0]));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: %s, now %s, render scale %d%%"), UVLGraphics::ModeName(UVLGraphics::GetMode()), UVLGraphics::QualityName(UVLGraphics::GetQuality()), UVLGraphics::GetRenderScale());
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdFrameCap(TEXT("vl.Gfx.FrameCap"), TEXT("<fps>: the frame-rate limit (60 by default; 0: none, VSync still holds it to the display; not saved)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0)
			{
				UVLGraphics::SetUserFrameCap(FCString::Atoi(*Args[0]));
				UVLGraphics::Apply(World);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: frame-rate limit %d"), UVLGraphics::GetUserFrameCap());
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdSmart(TEXT("vl.Gfx.Smart"), TEXT("log Smart graphics' state: its rungs per view, the GPU, the last second's sample and the last change"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld*)
		{
			FString Locks;
			const double Now = FPlatformTime::Seconds();
			for (int32 v = 0; v < 2; ++v)
			{
				for (int32 r = 0; r < NumRungs; ++r)
				{
					if (GSmart.UpLockUntil[v][r] > Now)
					{
						Locks += FString::Printf(TEXT(" %s R%d %.0fs"), v ? TEXT("foot") : TEXT("overhead"), r, GSmart.UpLockUntil[v][r] - Now);
					}
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: %s, now %s %d%% | Smart: view %s, rung overhead %d / on foot %d (best %d) | GPU %s %d MB%s | last second: frame %.2f ms, gpu %.2f, game %.2f, render %.2f | slow %d severe %d fast %d | held back:%s | last change: %s"),
				UVLGraphics::ModeName(UVLGraphics::GetMode()), UVLGraphics::QualityName(UVLGraphics::GetQuality()), UVLGraphics::GetRenderScale(),
				GSmart.View ? TEXT("on foot") : TEXT("overhead"), GSmart.Rung[0], GSmart.Rung[1], GSmart.Best, *GSmart.Adapter, GSmart.VramMB, GSmart.bIntegrated ? TEXT(" integrated") : TEXT(""),
				GSmart.LastFrame, GSmart.LastGpu, GSmart.LastGame, GSmart.LastRender, GSmart.SlowSecs, GSmart.SevereSecs, GSmart.FastSecs,
				Locks.IsEmpty() ? TEXT(" none") : *Locks, *GSmart.LastChange);
		}));
}

void UVLGraphics::UpdateSmart(float)
{
	UWorld* World = GetWorld();
	if (GraphicsMode != ModeSmart || !World || !World->IsGameWorld())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	// the view: on foot (the hero's own camera or the first-person view) or the overhead camera (command mode too)
	int32 View = 0;
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (const AVLKing* Hero = Cast<AVLKing>(PC->GetPawn()))
		{
			View = Hero->IsHeroMode() && !Hero->IsCommandMode() ? 1 : 0;
		}
	}
	if (View != GSmart.View)
	{
		GSmart.View = View;
		const int32 R = GSmart.Current();
		GSmart.Restart();
		if (Rungs[R].Quality != Quality || Rungs[R].Scale != RenderScale)
		{
			GSmart.LastChange = FString::Printf(TEXT("view %s: R%d"), View ? TEXT("on foot") : TEXT("overhead"), R);
			ApplyRung(World, R);
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: Smart: %s view, its rung R%d (%s %d%%)"), View ? TEXT("on-foot") : TEXT("overhead"), R, QualityName(Quality), RenderScale);
		}
		return;
	}
	// not a measure of the game's graphics, and 5 s after each: a map loading (the loading screen's runner up over the
	// new world's warm-up), shaders or pipeline states still compiling (the first test: Smart went R0 -> R4 on the
	// warm-up's 100+ ms frames and kept R4 for the next launch)
	if (VLLoadingScreen::IsLoading() || (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0) || FShaderPipelineCache::NumPrecompilesRemaining() > 0)
	{
		GSmart.Restart(5.0);
		return;
	}
	// nor are a menu, the window in the back (when idle throttling is enabled), a pause, the seconds after a change
	const bool bUnfocusedPause = CVarIdleThrottle.GetValueOnGameThread() != 0 && !FPlatformApplicationMisc::IsThisApplicationForeground();
	if (bMenuThrottle || World->IsPaused() || DynamicRes != DynOff || bUnfocusedPause || Now < GSmart.SettleUntil)
	{
		GSmart.Clear();
		return;
	}
	const float FrameMs = float(FApp::GetDeltaTime() * 1000.0);
	if (FrameMs > 250.f || FrameMs <= 0.f)
	{
		return;      // (a load or a shader hitch: not this rung's cost)
	}
	GSmart.Acc += FrameMs * 0.001f;
	GSmart.SumFrame += FrameMs;
	GSmart.SumGpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	GSmart.SumGame += FPlatformTime::ToMilliseconds(GGameThreadTime);
	GSmart.SumRender += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	++GSmart.N;
	if (GSmart.Acc < 1.f)
	{
		return;
	}
	const float Inv = 1.f / float(FMath::Max(GSmart.N, 1));
	const float Frame = GSmart.SumFrame * Inv, Gpu = GSmart.SumGpu * Inv, Game = GSmart.SumGame * Inv, Render = GSmart.SumRender * Inv;
	GSmart.LastFrame = Frame; GSmart.LastGpu = Gpu; GSmart.LastGame = Game; GSmart.LastRender = Render;
	GSmart.Acc = GSmart.SumFrame = GSmart.SumGpu = GSmart.SumGame = GSmart.SumRender = 0.f;
	GSmart.N = 0;

	float Fps = FMath::Clamp(CVarSmartFps.GetValueOnGameThread(), 20.f, 240.f);
	if (UserFrameCap > 0)
	{
		Fps = FMath::Min(Fps, float(UserFrameCap));
	}
	const float Target = 1000.f / Fps;
	// the graphics are what is slow: the GPU or the render thread, not the game thread (a big battle's simulation)
	const bool bGfxBound = Gpu > 0.f ? FMath::Max(Gpu, Render) >= Game * 0.85f : Game < Frame * 0.8f;
	GSmart.SlowSecs = (Frame > Target * 1.12f && bGfxBound) ? GSmart.SlowSecs + 1 : 0;
	GSmart.SevereSecs = (Frame > Target * 1.6f && bGfxBound) ? GSmart.SevereSecs + 1 : 0;
	GSmart.FastSecs = (Frame <= Target * 1.06f && Gpu > 0.f && Gpu < Target * 0.62f && Render < Target * 0.75f) ? GSmart.FastSecs + 1 : 0;
	if (CVarSmartLog.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("graphics: Smart sample R%d: frame %.2f ms (target %.2f), gpu %.2f, game %.2f, render %.2f; slow %d severe %d fast %d"),
			GSmart.Rung[View], Frame, Target, Gpu, Game, Render, GSmart.SlowSecs, GSmart.SevereSecs, GSmart.FastSecs);
	}

	const int32 R = GSmart.Current();
	int32 To = R;
	if (GSmart.SevereSecs >= 2)
	{
		To = R + 2;
	}
	else if (GSmart.SlowSecs >= 3)
	{
		To = R + 1;
	}
	else if (GSmart.FastSecs >= 10 && R > GSmart.Best && Now >= GSmart.UpLockUntil[View][R - 1])
	{
		To = R - 1;
	}
	To = FMath::Clamp(To, GSmart.Best, NumRungs - 1);
	if (To == R)
	{
		return;
	}
	if (To > R && Now - GSmart.UpAt[View] < 30.0)
	{
		// the rung just reached by going up did not hold: not tried again for a while, longer each time
		float& Len = GSmart.UpLockLen[View][R];
		Len = FMath::Clamp(Len > 0.f ? Len * 2.f : 60.f, 60.f, 600.f);
		GSmart.UpLockUntil[View][R] = Now + Len;
	}
	if (To < R)
	{
		GSmart.UpAt[View] = Now;
	}
	GSmart.Rung[View] = To;
	GSmart.LastChange = FString::Printf(TEXT("R%d -> R%d (frame %.1f ms, gpu %.1f, game %.1f, render %.1f)"), R, To, Frame, Gpu, Game, Render);
	GSmart.Restart();
	ApplyRung(World, To);
	UE_LOG(LogSovereignRealms, Log, TEXT("graphics: Smart %s: R%d -> R%d, %s %d%% (%s view; frame %.1f ms against %.1f, gpu %.1f, game %.1f, render %.1f)"),
		To > R ? TEXT("down") : TEXT("up"), R, To, QualityName(Quality), RenderScale, View ? TEXT("on-foot") : TEXT("overhead"), Frame, Target, Gpu, Game, Render);
}

void UVLGraphics::ApplyAudioQuality()
{
	const float Scale = AudioVoiceScale[FMath::Clamp(Quality, 0, NumQualities - 1)];
	if (FMath::IsNearlyEqual(Scale, GAudioScaleApplied) || !GEngine)
	{
		return;
	}
	if (FAudioDeviceHandle Device = GEngine->GetMainAudioDevice())
	{
		Device->SetMaxChannelsScaled(Scale);
		GAudioScaleApplied = Scale;
		UE_LOG(LogSovereignRealms, Log, TEXT("graphics: audio voices %d (%.0f%% of the project's)"), Device->GetMaxChannels(), Scale * 100.f);
	}
}

// ------------------------------------------------------------------------------------------------ the settings

void UVLGraphics::LoadOnce()
{
	if (bLoaded)
	{
		return;
	}
	bLoaded = true;
	Migrate();
	if (GConfig)
	{
		GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("Graphics"), GraphicsMode, GGameUserSettingsIni);
		GraphicsMode = FMath::Clamp(GraphicsMode, 0, NumModes - 1);
		LoadSmart();
	}
	const int32 Rung = GraphicsMode == ModeSmart ? GSmart.Current() : RungOfMode(GraphicsMode);
	Quality = Rungs[Rung].Quality;
	RenderScale = Rungs[Rung].Scale;
}

void UVLGraphics::Migrate()
{
	// SettingsVersion 2 (2026-12-09): the consolidated Graphics setting. The old menu's video keys (a quality preset,
	// a render scale, the engine's dynamic resolution, a frame-rate limit) and the two volumes that left the menu
	// (Effects, Ambience) would otherwise hold the game where nobody can see or change it: they are removed, and the
	// game starts on Smart, the effects and ambience at full volume (the Master and Music volumes are kept). (The two
	// volumes came back to the menu on 2026-12-11 as Atmosphere and Sound effects, under new keys: AVLHUD::BeginPlay.)
	if (!GConfig)
	{
		return;
	}
	int32 Version = 0;
	GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("SettingsVersion"), Version, GGameUserSettingsIni);
	if (Version >= 2)
	{
		return;
	}
	int32 OldQuality = -1;
	const bool bHadOld = GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("Quality"), OldQuality, GGameUserSettingsIni);
	static const TCHAR* OldVideo[] = { TEXT("Quality"), TEXT("RenderScale"), TEXT("DynamicRes"), TEXT("FrameCap"), TEXT("FrameCapV2") };
	for (const TCHAR* Key : OldVideo)
	{
		GConfig->RemoveKey(TEXT("SovereignRealms.Video"), Key, GGameUserSettingsIni);
	}
	GConfig->RemoveKey(TEXT("SovereignRealms.Audio"), TEXT("Effects"), GGameUserSettingsIni);
	GConfig->RemoveKey(TEXT("SovereignRealms.Audio"), TEXT("Ambience"), GGameUserSettingsIni);
	GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("Graphics"), ModeSmart, GGameUserSettingsIni);
	GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("SettingsVersion"), 2, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	UE_LOG(LogSovereignRealms, Log, TEXT("graphics: settings version %d -> 2: %s; Graphics is Smart"), Version,
		bHadOld ? *FString::Printf(TEXT("the old menu's video keys removed (it was quality %d)"), OldQuality) : TEXT("a new install"));
}

void UVLGraphics::Save()
{
	LoadOnce();
	if (GConfig)
	{
		GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("Graphics"), GraphicsMode, GGameUserSettingsIni);
		GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("SettingsVersion"), 2, GGameUserSettingsIni);
		SaveSmart();
	}
}

const TCHAR* UVLGraphics::ModeName(int32 InMode)
{
	static const TCHAR* Names[NumModes] = { TEXT("Smart"), TEXT("Low"), TEXT("Medium"), TEXT("High") };
	return Names[FMath::Clamp(InMode, 0, NumModes - 1)];
}

const TCHAR* UVLGraphics::QualityName(int32 InQuality)
{
	static const TCHAR* Names[NumQualities] = { TEXT("Low"), TEXT("Medium"), TEXT("High") };
	return Names[FMath::Clamp(InQuality, 0, NumQualities - 1)];
}

FString UVLGraphics::SmartSummary()
{
	LoadOnce();
	return RenderScale >= 100 ? FString(QualityName(Quality)) : FString::Printf(TEXT("%s %d%%"), QualityName(Quality), RenderScale);
}

void UVLGraphics::SetMode(UWorld* World, int32 InMode)
{
	LoadOnce();
	GraphicsMode = FMath::Clamp(InMode, 0, NumModes - 1);
	DynamicRes = DynOff;
	if (GraphicsMode == ModeSmart)
	{
		GSmart.Restart();
	}
	ApplyRung(World, GraphicsMode == ModeSmart ? GSmart.Current() : RungOfMode(GraphicsMode));
	UE_LOG(LogSovereignRealms, Log, TEXT("graphics: %s (%s, render scale %d%%)"), ModeName(GraphicsMode), QualityName(Quality), RenderScale);
}

void UVLGraphics::ApplyRung(UWorld* World, int32 Rung)
{
	Rung = FMath::Clamp(Rung, 0, NumRungs - 1);
	Quality = Rungs[Rung].Quality;
	RenderScale = Rungs[Rung].Scale;
	Apply(World);
}

void UVLGraphics::SetQuality(UWorld* World, int32 InQuality)
{
	LoadOnce();
	Quality = FMath::Clamp(InQuality, 0, NumQualities - 1);
	GraphicsMode = Quality == Low ? ModeLow : (Quality == Medium ? ModeMedium : ModeHigh);
	RenderScale = PresetScale[Quality];
	Apply(World);
}

void UVLGraphics::SetRenderScale(UWorld* World, int32 Percent)
{
	LoadOnce();
	if (GraphicsMode == ModeSmart)
	{
		GraphicsMode = Quality == Low ? ModeLow : (Quality == Medium ? ModeMedium : ModeHigh);
	}
	RenderScale = FMath::Clamp(Percent, 25, 100);
	Apply(World);
}

const TCHAR* UVLGraphics::DynamicResName(int32 InMode)
{
	static const TCHAR* Names[NumDynRes] = { TEXT("Off"), TEXT("Target 60 fps"), TEXT("Target 40 fps"), TEXT("Target 30 fps") };
	return Names[FMath::Clamp(InMode, 0, NumDynRes - 1)];
}

void UVLGraphics::SetDynamicRes(UWorld* World, int32 InMode)
{
	LoadOnce();
	DynamicRes = FMath::Clamp(InMode, 0, NumDynRes - 1);
	Apply(World);
}

void UVLGraphics::SetUserFrameCap(int32 InFps)
{
	UserFrameCap = FMath::Max(InFps, 0);
}

void UVLGraphics::SetMenuThrottle(UWorld* World, bool bInMenu)
{
	if (bMenuThrottle != bInMenu)
	{
		bMenuThrottle = bInMenu;
		if (UVLGraphics* Self = World ? World->GetSubsystem<UVLGraphics>() : nullptr)
		{
			Self->UpdateThermalAndFrameCap(false);
		}
	}
}

void UVLGraphics::ApplyConsoleVariables()
{
	CaptureVars();
	for (FPresetVar& V : PresetVars)
	{
		if (!V.Var)
		{
			continue;
		}
		const TCHAR* Wanted = Quality == Low ? V.Low : (Quality == Medium ? V.Medium : nullptr);
		if (bFarFog && V.Far)
		{
			Wanted = V.Far;
		}
		const FString Value = Wanted ? FString(Wanted) : V.Start;
		if (V.Var->GetString() != Value)
		{
			// (by code: several of these come from the project's ini files, which outrank a game setting)
			V.Var->Set(*Value, ECVF_SetByCode);
		}
	}
}

void UVLGraphics::RestoreConsoleVariables()
{
	if (!bVarsCaptured)
	{
		return;
	}
	for (FPresetVar& V : PresetVars)
	{
		if (V.Var && V.Var->GetString() != V.Start)
		{
			V.Var->Set(*V.Start, ECVF_SetByCode);
		}
	}
	auto Restore = [](IConsoleVariable* Var, const FString& Start)
	{
		if (Var && Var->GetString() != Start)
		{
			Var->Set(*Start, ECVF_SetByCode);
		}
	};
	Restore(ScreenPercentageVar, ScreenPercentageStart);
	Restore(MaxFpsVar, MaxFpsStart);
	Restore(DynOpModeVar, DynOpModeStart);
	Restore(DynBudgetVar, DynBudgetStart);
	Restore(DynMinVar, DynMinStart);
	Restore(DynMaxVar, DynMaxStart);
}

void UVLGraphics::Apply(UWorld* World)
{
	LoadOnce();
	ApplyConsoleVariables();
	ApplyAudioQuality();
	if (UVLGraphics* Self = World ? World->GetSubsystem<UVLGraphics>() : nullptr)
	{
		Self->ApplyToWorld();
	}
}

// ------------------------------------------------------------------------------------------------ the world

void UVLGraphics::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
#if PLATFORM_WINDOWS
	// VSync always on in the game on Windows: no tearing (user request 2026-11-23; there is no settings row for it).
	// Set every match start, so an install saved with it off is put right too.
	if (!GIsEditor && !IsVSync())
	{
		SetVSync(true);
	}
	else if (!GIsEditor)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))
		{
			Var->Set(1, ECVF_SetByGameSetting);
		}
	}
#endif
	LoadOnce();
	if (GraphicsMode == ModeSmart && DynamicRes == DynOff)
	{
		// (a new map: its first seconds load and compile; Smart measures after them, in the view it starts in)
		GSmart.View = 0;
		GSmart.Restart(5.0);
		ApplyRung(&InWorld, GSmart.Current());
	}
	else
	{
		Apply(&InWorld);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("graphics: %s, %s, render scale %d%%"), ModeName(GraphicsMode), QualityName(Quality), RenderScale);
}

void UVLGraphics::Deinitialize()
{
#if WITH_EDITOR
	// a play session in the editor must not leave the editor on the Low preset
	if (GIsEditor)
	{
		RestoreConsoleVariables();
		if (FAudioDeviceHandle Device = GEngine ? GEngine->GetMainAudioDevice() : FAudioDeviceHandle())
		{
			Device->SetMaxChannelsScaled(1.f);
		}
		GAudioScaleApplied = -1.f;
	}
#endif
	// (what Smart learned on this GPU, for the next launch)
	if (GraphicsMode == ModeSmart && GConfig && GSmart.bHardware)
	{
		SaveSmart();
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	bFarFog = false;
	bMenuThrottle = false;
	KeepWindowState();          // (quitting, or another map: the window as it is now is kept)
	Super::Deinitialize();
}

void UVLGraphics::ApplyToWorld()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (!bLookFound)
	{
		bLookFound = true;
		for (TActorIterator<APostProcessVolume> It(World); It; ++It)
		{
			if (It->bUnbound && (It->Settings.bOverride_LumenFinalGatherQuality || It->Settings.bOverride_LumenSceneDetail))
			{
				Look = *It;
				bLookFinalGather = It->Settings.bOverride_LumenFinalGatherQuality;
				bLookSceneDetail = It->Settings.bOverride_LumenSceneDetail;
				LookFinalGather = It->Settings.LumenFinalGatherQuality;
				LookSceneDetail = It->Settings.LumenSceneDetail;
				break;
			}
		}
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			if (UExponentialHeightFogComponent* C = It->GetComponent())
			{
				Fog = C;
				bFogWasVolumetric = C->bEnableVolumetricFog;
				break;
			}
		}
	}
	// The level's post-process volume raises Lumen's final gather quality and scene detail (to 2.0), which no console
	// variable can lower again: the lower presets set them back to the engine's 1.0 on the volume itself.
	if (APostProcessVolume* V = Look.Get())
	{
		if (bLookFinalGather)
		{
			V->Settings.LumenFinalGatherQuality = Quality == High ? LookFinalGather : FMath::Min(LookFinalGather, 1.f);
		}
		if (bLookSceneDetail)
		{
			V->Settings.LumenSceneDetail = Quality == High ? LookSceneDetail : FMath::Min(LookSceneDetail, 1.f);
		}
	}
	UpdateScreenPercentage(true);
	UpdateThermalAndFrameCap(true);
}

void UVLGraphics::UpdateScreenPercentage(bool bForce)
{
	CaptureVars();
	if (!ScreenPercentageVar)
	{
		return;
	}
	FIntPoint ViewSize = LastViewSize;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		ViewSize = GEngine->GameViewport->Viewport->GetSizeXY();
	}
	// Engage Dyn30 automatically only under Critical macOS thermal state when ThermalGuard is enabled.
	const bool bThermalDyn = !GIsEditor && CVarThermalGuard.GetValueOnGameThread() != 0 && ThermalLevel >= 3;
	const int32 EffectiveDyn = DynamicRes != DynOff ? DynamicRes : (bThermalDyn ? Dyn30 : DynOff);
	if (EffectiveDyn != DynOff && DynOpModeVar && DynBudgetVar && DynMinVar && DynMaxVar)
	{
		if (ViewSize.X <= 0 || ViewSize.Y <= 0)
		{
			return;
		}
		const float StartVal = FCString::Atof(*ScreenPercentageStart);
		const float Base = StartVal > 0.f ? StartVal / 100.f : AutoResolutionFraction(ViewSize);
		const float MaxPct = FMath::Clamp(FMath::RoundToFloat(Base * RenderScale * 10.f) / 10.f, 50.f, 100.f);
		const float MinPct = FMath::Min(50.f, MaxPct);
		static const float Budgets[NumDynRes] = { 0.f, 16.6f, 25.0f, 33.3f };
		const float Budget = Budgets[FMath::Clamp(EffectiveDyn, 1, NumDynRes - 1)];
		if (bForce || ViewSize != LastViewSize || EffectiveDyn != LastAppliedDynRes || !FMath::IsNearlyEqual(MaxPct, LastScreenPercentage, 0.01f))
		{
			LastViewSize = ViewSize;
			LastAppliedDynRes = EffectiveDyn;
			LastScreenPercentage = MaxPct;
			DynBudgetVar->Set(Budget, ECVF_SetByCode);
			DynMinVar->Set(MinPct, ECVF_SetByCode);
			DynMaxVar->Set(MaxPct, ECVF_SetByCode);
			DynOpModeVar->Set(2, ECVF_SetByCode);
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: dynamic resolution %s (budget %.1f ms, range %.1f%%..%.1f%%)"), DynamicResName(EffectiveDyn), Budget, MinPct, MaxPct);
		}
		return;
	}
	if (DynOpModeVar && LastAppliedDynRes != DynOff)
	{
		DynOpModeVar->Set(0, ECVF_SetByCode);
		LastAppliedDynRes = DynOff;
		bForce = true;
	}
	// 100 %: the engine's own choice (r.ScreenPercentage as the game started, 0: from the size of the window). Less:
	// that share of what the engine would have chosen, so the scale means the same on every display.
	float Wanted = FCString::Atof(*ScreenPercentageStart);
	if (RenderScale < 100)
	{
		if (ViewSize.X <= 0 || ViewSize.Y <= 0)
		{
			return;
		}
		const float Base = Wanted > 0.f ? Wanted / 100.f : AutoResolutionFraction(ViewSize);
		Wanted = FMath::Clamp(FMath::RoundToFloat(Base * RenderScale * 10.f) / 10.f, 25.f, 100.f);
	}
	if (bForce || ViewSize != LastViewSize || !FMath::IsNearlyEqual(Wanted, LastScreenPercentage, 0.01f))
	{
		LastViewSize = ViewSize;
		if (!FMath::IsNearlyEqual(Wanted, ScreenPercentageVar->GetFloat(), 0.01f))
		{
			ScreenPercentageVar->Set(Wanted, ECVF_SetByCode);
		}
		if (!FMath::IsNearlyEqual(Wanted, LastScreenPercentage, 0.01f))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("graphics: r.ScreenPercentage %.1f (render scale %d%%, view %d x %d, where the engine's own choice is %.1f%%)"), Wanted, RenderScale,
				ViewSize.X, ViewSize.Y, ViewSize.X > 0 && ViewSize.Y > 0 ? AutoResolutionFraction(ViewSize) * 100.f : 0.f);
		}
		LastScreenPercentage = Wanted;
	}
}

void UVLGraphics::UpdateThermalAndFrameCap(bool bForce)
{
	CaptureVars();
#if PLATFORM_MAC
	if (!GIsEditor && CVarThermalGuard.GetValueOnGameThread() != 0)
	{
		@autoreleasepool
		{
			NSProcessInfo* Info = [NSProcessInfo processInfo];
			const int32 NewThermal = static_cast<int32>([Info thermalState]);
			const bool NewLowPower = [Info isLowPowerModeEnabled] ? true : false;
			if (NewThermal != ThermalLevel || NewLowPower != bLowPowerMode)
			{
				ThermalLevel = NewThermal;
				bLowPowerMode = NewLowPower;
				UE_LOG(LogSovereignRealms, Log, TEXT("graphics: macOS thermal=%d lowPower=%d"), ThermalLevel, bLowPowerMode ? 1 : 0);
				UpdateScreenPercentage(true);
			}
		}
	}
#endif
	if (!MaxFpsVar)
	{
		return;
	}
	int32 Cap = UserFrameCap;
	auto LimitTo = [&Cap](int32 Ceiling)
	{
		if (Ceiling > 0 && (Cap <= 0 || Ceiling < Cap))
		{
			Cap = Ceiling;
		}
	};
	if (!GIsEditor)
	{
		// (not in a multiplayer match: the other player's game depends on this one keeping its pace, focused or not,
		// and its menu does not pause anything)
		const UWorld* ThrottleWorld = GetWorld();
		if (CVarIdleThrottle.GetValueOnGameThread() != 0 && !VLNet::IsMultiplayer(ThrottleWorld))
		{
			if (!FPlatformApplicationMisc::IsThisApplicationForeground())
			{
				LimitTo(15);
			}
			else if (bMenuThrottle)
			{
				LimitTo(30);
			}
		}
		if (CVarThermalGuard.GetValueOnGameThread() != 0)
		{
			if (ThermalLevel >= 3)
			{
				LimitTo(30);
			}
			else if (ThermalLevel >= 2 || bLowPowerMode)
			{
				LimitTo(40);
			}
		}
	}
	if (bForce || Cap != LastEffectiveFrameCap)
	{
		LastEffectiveFrameCap = Cap;
		MaxFpsVar->Set(float(Cap), ECVF_SetByCode);
	}
}

void UVLGraphics::UpdateFarFog()
{
	UExponentialHeightFogComponent* C = Fog.Get();
	UWorld* World = GetWorld();
	if (!C || !bFogWasVolumetric || !World)
	{
		return;
	}
	bool bOff = false;
	const APlayerController* PC = World->GetFirstPlayerController();
	if (CVarFarFog.GetValueOnGameThread() != 0 && PC && PC->PlayerCameraManager)
	{
		// The fog volume is a froxel grid from the camera out to VolumetricFogDistance. Is the camera higher than that
		// (and a margin for the trees and roofs the traces can miss) above all the ground the volume could reach?
		const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
		const float Reach = C->VolumetricFogDistance;
		const float Margin = bFarFog ? 1500.f : 2500.f;             // (and stays coarse until 10 m lower: no flicker at the edge)
		float Top = -UE_BIG_NUMBER;
		bool bAny = false;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VLFarFog), true);
		for (int32 i = 0; i < 17; ++i)
		{
			const float R = i == 0 ? 0.f : (i <= 8 ? Reach * 0.5f : Reach);
			const float A = i * (UE_PI / 4.f) + (i > 8 ? UE_PI / 8.f : 0.f);
			const FVector From(Cam.X + R * FMath::Cos(A), Cam.Y + R * FMath::Sin(A), Cam.Z);
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, From, From - FVector(0.f, 0.f, 200000.f), ECC_Visibility, Params))
			{
				Top = FMath::Max(Top, float(Hit.ImpactPoint.Z));
				bAny = true;
			}
		}
		bOff = bAny && Cam.Z - Top > Reach + Margin;
	}
	if (bOff != bFarFog)
	{
		bFarFog = bOff;
		ApplyConsoleVariables();
		UE_LOG(LogSovereignRealms, Verbose, TEXT("graphics: fog grid %s"), bOff ? TEXT("coarse (far view)") : TEXT("as the preset"));
	}
}

void UVLGraphics::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// the window: a change the Settings screen asked for (here, outside any draw), and an exclusive mode nobody confirmed
	ApplyPendingDisplay();
	UpdateSmart(DeltaTime);
	UpdateScreenPercentage(false);
	if (UWorld* World = GetWorld(); World && World->IsGameWorld())
	{
		UpdateSilhouetteMute(World);
	}
	if (UWorld* World = GetWorld(); World && !World->IsPaused())
	{
		FogCheckIn -= DeltaTime;
		if (FogCheckIn <= 0.f)
		{
			FogCheckIn = 0.2f;
			UpdateFarFog();
		}
	}
	if (UWorld* World = GetWorld(); World && World->IsGameWorld())
	{
		LightCheckIn -= DeltaTime;
		if (LightCheckIn <= 0.f)
		{
			LightCheckIn = 2.f;
			UpdateLightInteractions(World);
		}
	}
	ThermalCheckIn -= DeltaTime;
	if (ThermalCheckIn <= 0.f)
	{
		ThermalCheckIn = 2.f;
		UpdateThermalAndFrameCap(false);
	}
	WindowCheckIn -= DeltaTime;
	if (WindowCheckIn <= 0.f)
	{
		WindowCheckIn = 1.f;
		KeepWindowState();
	}
}

namespace
{
	TAutoConsoleVariable<int32> CVarLightInteractions(TEXT("vl.Opt.LightInteractions"), 1,
		TEXT("1: while no local light of the world casts shadows (the game's torches, lanterns, fires and lamps never do), the renderer keeps no light-primitive interactions (r.Visibility.LocalLightPrimitiveInteraction 0; they only serve local lights' shadows): a moving torch light is not matched again against every unit part round it. 0: the engine's default (2) always"));
}

void UVLGraphics::UpdateLightInteractions(UWorld* World)
{
	static IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Visibility.LocalLightPrimitiveInteraction"));
	if (!Var || !World)
	{
		return;
	}
	bool bShadowed = false;
	if (CVarLightInteractions.GetValueOnGameThread() != 0)
	{
		for (TObjectIterator<ULocalLightComponent> It; It && !bShadowed; ++It)
		{
			const ULocalLightComponent* L = *It;
			bShadowed = L->GetWorld() == World && L->IsRegistered() && L->CastShadows && L->bAffectsWorld && !L->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject);
		}
	}
	const int32 Want = (CVarLightInteractions.GetValueOnGameThread() != 0 && !bShadowed) ? 0 : 2;
	if (Want == LightInteractionsSet && Var->GetInt() == Want)
	{
		return;
	}
	const bool bBackOn = Want != 0 && Var->GetInt() == 0;
	Var->Set(Want, ECVF_SetByCode);
	LightInteractionsSet = Want;
	if (bBackOn)
	{
		// (a light that casts shadows, added while they were off, has none: made again, it gets them)
		for (TObjectIterator<ULocalLightComponent> It; It; ++It)
		{
			if (ULocalLightComponent* L = *It; L->GetWorld() == World && L->IsRegistered() && L->CastShadows)
			{
				L->MarkRenderStateDirty();
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("light interactions: %s (%s)"), Want == 0 ? TEXT("off") : TEXT("on"),
		bShadowed ? TEXT("a local light casts shadows") : TEXT("no local light casts shadows, or vl.Opt.LightInteractions 0"));
}

// ------------------------------------------------------------------------------------------------ the window

namespace
{
	/** The game's window and what it shows now (packaged only). */
	bool GameWindow(EWindowMode::Type& OutMode, FIntPoint& OutSize)
	{
		if (GIsEditor || !GEngine || !GEngine->GameViewport || !GEngine->GameViewport->Viewport)
		{
			return false;
		}
		const TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow();
		if (!Window.IsValid())
		{
			return false;
		}
		OutMode = Window->GetWindowMode();
		OutSize = GEngine->GameViewport->Viewport->GetSizeXY();
		return OutSize.X > 0 && OutSize.Y > 0;
	}

	// A change of the window waiting for the next Tick (see VLGraphics.h: never from inside the HUD's draw).
	struct FDisplayRequest
	{
		bool bPending = false;
		EWindowMode::Type Mode = EWindowMode::Windowed;
		FIntPoint Size = FIntPoint::ZeroValue;      // (0: none to set, as borderless full screen: the desktop's)
		bool bNeedsConfirm = false;
		bool bMaximize = false;                     // (Windows: a window out of full screen fills the screen, maximized)
	};
	// A maximize waiting for the window to be a window again (the mode change lands a frame or two later).
	bool bMaximizePending = false;
	int32 MaximizeTries = 0;
	FDisplayRequest DisplayRequest;
	// An exclusive full screen mode that the player has not confirmed yet, and what to go back to.
	const float DisplayConfirmTime = 15.f;
	bool bDisplayUnconfirmed = false;
	double DisplayConfirmUntil = 0.0;
	EWindowMode::Type DisplayBackMode = EWindowMode::Windowed;
	FIntPoint DisplayBackSize = FIntPoint::ZeroValue;

	EWindowMode::Type ToWindowMode(int32 Display)
	{
		return Display == UVLGraphics::DisplayExclusive ? EWindowMode::Fullscreen : (Display == UVLGraphics::DisplayBorderless ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
	}
	int32 ToDisplay(EWindowMode::Type Mode)
	{
		return Mode == EWindowMode::Fullscreen ? UVLGraphics::DisplayExclusive : (Mode == EWindowMode::WindowedFullscreen ? UVLGraphics::DisplayBorderless : UVLGraphics::DisplayWindowed);
	}

	FIntPoint DesktopSize()
	{
		const UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
		FIntPoint Desk = S ? S->GetDesktopResolution() : FIntPoint::ZeroValue;
#if PLATFORM_WINDOWS
		// In exclusive full screen at a lower mode Windows reports that mode as the desktop: the desktop to go back
		// to (a window's sizes, borderless) is the display's largest mode.
		EWindowMode::Type Mode = EWindowMode::Windowed;
		FIntPoint Size;
		if (GameWindow(Mode, Size) && Mode == EWindowMode::Fullscreen)
		{
			TArray<FIntPoint> Modes;
			UKismetSystemLibrary::GetSupportedFullscreenResolutions(Modes);
			for (const FIntPoint& M : Modes)
			{
				if (M.X * M.Y > Desk.X * Desk.Y)
				{
					Desk = M;
				}
			}
		}
#endif
		return Desk;
	}

	/** The window to come back to from full screen: the one it was ([SovereignRealms.Video] WindowX / WindowY); none:
	 *  16:9, 85% of the desktop (on the Mac at most 1600 x 900, as ever). */
	FIntPoint WindowedSize()
	{
		FIntPoint Res(0, 0);
		if (GConfig)
		{
			GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("WindowX"), Res.X, GGameUserSettingsIni);
			GConfig->GetInt(TEXT("SovereignRealms.Video"), TEXT("WindowY"), Res.Y, GGameUserSettingsIni);
		}
		const FIntPoint Desk = DesktopSize();
		if (Res.X < 640 || Res.Y < 360 || (Desk.X > 0 && Res.X >= Desk.X && Res.Y >= Desk.Y))
		{
#if PLATFORM_WINDOWS
			// (real pixels on Windows: 1600 x 900 is a small window on a 4K desktop)
			Res.X = FMath::Max(1280, FMath::RoundToInt(Desk.X * 0.85f));
			Res.Y = FMath::RoundToInt(Res.X * 9.f / 16.f);
			if (Desk.Y > 0 && Res.Y > Desk.Y * 0.85f)
			{
				Res.Y = FMath::RoundToInt(Desk.Y * 0.85f);
				Res.X = FMath::RoundToInt(Res.Y * 16.f / 9.f);
			}
#else
			Res.X = FMath::Min(1600, FMath::RoundToInt(Desk.X * 0.85f));
			Res.Y = FMath::RoundToInt(Res.X * 9.f / 16.f);
#endif
		}
		return Res;
	}

	bool SizeLess(const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	}

	/** The sizes the Resolution row steps through, smallest first. */
	void DisplaySizes(int32 Display, TArray<FIntPoint>& Out)
	{
		const FIntPoint Desk = DesktopSize();
		if (Display == UVLGraphics::DisplayExclusive)
		{
			// the display's own modes, as the RHI lists them
			TArray<FIntPoint> Modes;
			UKismetSystemLibrary::GetSupportedFullscreenResolutions(Modes);
			for (const FIntPoint& M : Modes)
			{
				if (M.X >= 1024 && M.Y >= 720)
				{
					Out.AddUnique(M);
				}
			}
			if (Out.Num() == 0 && Desk.X > 0)
			{
				Out.Add(Desk);
			}
		}
		else if (Display == UVLGraphics::DisplayWindowed)
		{
			// the usual sizes that fit on the desktop with the title bar (any other: drag the window's edge)
			static const FIntPoint Usual[] = { FIntPoint(1280, 720), FIntPoint(1600, 900), FIntPoint(1920, 1080), FIntPoint(1920, 1200), FIntPoint(2560, 1080),
				FIntPoint(2560, 1440), FIntPoint(2560, 1600), FIntPoint(3200, 1800), FIntPoint(3440, 1440), FIntPoint(3840, 2160), FIntPoint(5120, 1440), FIntPoint(5120, 2880) };
			for (const FIntPoint& Size : Usual)
			{
				if (Desk.X <= 0 || (Size.X <= Desk.X && Size.Y <= Desk.Y - 100))
				{
					Out.Add(Size);
				}
			}
			if (Out.Num() == 0)
			{
				Out.Add(FIntPoint(1280, 720));
			}
		}
		Out.Sort(&SizeLess);
	}
}

bool UVLGraphics::IsFullscreen()
{
	return GetDisplayMode() != DisplayWindowed;
}

int32 UVLGraphics::GetDisplayMode()
{
	if (DisplayRequest.bPending)
	{
		return ToDisplay(DisplayRequest.Mode);
	}
	EWindowMode::Type Mode = EWindowMode::Windowed;
	FIntPoint Size;
	if (GameWindow(Mode, Size))
	{
		return ToDisplay(Mode);
	}
	const UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	return S ? ToDisplay(S->GetFullscreenMode()) : int32(DisplayWindowed);
}

const TCHAR* UVLGraphics::DisplayModeName(int32 Mode)
{
	return Mode == DisplayExclusive ? TEXT("Full screen") : (Mode == DisplayBorderless ? TEXT("Borderless") : TEXT("Windowed"));
}

FIntPoint UVLGraphics::GetResolution()
{
	if (DisplayRequest.bPending && DisplayRequest.Size.X > 0)
	{
		return DisplayRequest.Size;
	}
	EWindowMode::Type Mode = EWindowMode::Windowed;
	FIntPoint Size;
	if (!DisplayRequest.bPending && GameWindow(Mode, Size))
	{
		return Size;
	}
	return DesktopSize();
}

bool UVLGraphics::CanPickResolution()
{
	return CanChangeWindow() && GetDisplayMode() != DisplayBorderless;
}

void UVLGraphics::SetDisplay(int32 Mode, FIntPoint Resolution)
{
	if (!CanChangeWindow() || !GEngine || !GEngine->GetGameUserSettings())
	{
		return;
	}
	if (!bDisplayUnconfirmed && !DisplayRequest.bPending)
	{
		KeepWindowState();          // (the window's own size first, to come back to)
		// what an unconfirmed mode goes back to: the display as it is now
		EWindowMode::Type NowMode = EWindowMode::Windowed;
		FIntPoint NowSize = FIntPoint::ZeroValue;
		const bool bWindow = GameWindow(NowMode, NowSize);
		DisplayBackMode = bWindow ? NowMode : EWindowMode::WindowedFullscreen;
		DisplayBackSize = bWindow && NowMode != EWindowMode::WindowedFullscreen ? NowSize : FIntPoint::ZeroValue;
	}
	const bool bWasFullscreen = IsFullscreen();
	DisplayRequest.bPending = true;
	DisplayRequest.Mode = ToWindowMode(Mode);
	DisplayRequest.Size = Resolution;
	DisplayRequest.bMaximize = false;
	if (DisplayRequest.Mode == EWindowMode::WindowedFullscreen)
	{
		DisplayRequest.Size = FIntPoint::ZeroValue;
	}
	else if (Resolution.X <= 0 || Resolution.Y <= 0)
	{
#if PLATFORM_WINDOWS
		// No size asked for: the screen's own. Full screen at the display's native mode; a window out of full screen
		// keeps the screen's resolution (maximized: the whole screen less the title bar and the taskbar), never an old
		// remembered size. A size picked in the Resolution row is taken as it is.
		if (DisplayRequest.Mode == EWindowMode::Windowed && bWasFullscreen)
		{
			DisplayRequest.Size = DesktopSize();
			DisplayRequest.bMaximize = true;
		}
		else
		{
			DisplayRequest.Size = DisplayRequest.Mode == EWindowMode::Windowed ? WindowedSize() : DesktopSize();
		}
#else
		DisplayRequest.Size = DisplayRequest.Mode == EWindowMode::Windowed ? WindowedSize() : DesktopSize();
#endif
	}
	// Applied at once, no "keep this mode?" question (user request 2026-11-23): the exclusive modes offered are the
	// display's own (GetSupportedFullscreenResolutions), so none leaves the screen dark.
	DisplayRequest.bNeedsConfirm = false;
}

void UVLGraphics::ApplyPendingDisplay()
{
	UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (bDisplayUnconfirmed && FPlatformTime::Seconds() >= DisplayConfirmUntil)
	{
		RevertDisplay();            // (nobody confirmed the exclusive mode: the screen may be showing nothing)
	}
	if (bMaximizePending && !DisplayRequest.bPending)
	{
		// once the window is a window again (a few frames at most), maximized: the screen's resolution in a window
		EWindowMode::Type Mode = EWindowMode::Windowed;
		FIntPoint Size;
		const TSharedPtr<SWindow> Window = GameWindow(Mode, Size) && GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr;
		if (Window.IsValid() && Mode == EWindowMode::Windowed)
		{
			Window->Maximize();
			bMaximizePending = false;
			UE_LOG(LogSovereignRealms, Log, TEXT("window: maximized (the screen's resolution in a window)"));
		}
		else if (++MaximizeTries > 120)
		{
			bMaximizePending = false;   // (it never became a window: nothing to maximize)
		}
	}
	if (!DisplayRequest.bPending || !S)
	{
		return;
	}
	const FDisplayRequest R = DisplayRequest;
	DisplayRequest.bPending = false;
	bMaximizePending = R.bMaximize;
	MaximizeTries = 0;
	S->SetFullscreenMode(R.Mode);
	if (R.Size.X > 0 && R.Size.Y > 0)
	{
		S->SetScreenResolution(R.Size);
	}
	S->ApplyResolutionSettings(false);
	bDisplayUnconfirmed = R.bNeedsConfirm;
	if (R.bNeedsConfirm)
	{
		DisplayConfirmUntil = FPlatformTime::Seconds() + DisplayConfirmTime;
	}
	else
	{
		S->ConfirmVideoMode();
		S->SaveSettings();
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("window: %s %d x %d (%s)"), R.Mode == EWindowMode::Windowed ? TEXT("a window") : (R.Mode == EWindowMode::Fullscreen ? TEXT("exclusive full screen") : TEXT("full screen")),
		R.Size.X, R.Size.Y, R.bNeedsConfirm ? TEXT("to be confirmed") : TEXT("saved"));
}

float UVLGraphics::DisplayConfirmSeconds()
{
	return bDisplayUnconfirmed ? FMath::Max(float(DisplayConfirmUntil - FPlatformTime::Seconds()), 0.01f) : 0.f;
}

void UVLGraphics::ConfirmDisplay()
{
	UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (bDisplayUnconfirmed && S)
	{
		bDisplayUnconfirmed = false;
		S->ConfirmVideoMode();
		S->SaveSettings();
		UE_LOG(LogSovereignRealms, Log, TEXT("window: the mode is confirmed (saved)"));
	}
}

void UVLGraphics::RevertDisplay()
{
	if (bDisplayUnconfirmed)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("window: the mode is not confirmed: back to the one before"));
		bDisplayUnconfirmed = false;
		DisplayRequest.bPending = true;
		DisplayRequest.Mode = DisplayBackMode;
		DisplayRequest.Size = DisplayBackSize;
		DisplayRequest.bNeedsConfirm = false;
	}
}

void UVLGraphics::ToggleFullscreen()
{
	SetDisplay(IsFullscreen() ? DisplayWindowed : DisplayBorderless, FIntPoint::ZeroValue);
}

void UVLGraphics::CycleDisplayMode()
{
#if PLATFORM_WINDOWS
	const int32 NumModes = 3;
#else
	const int32 NumModes = 2;       // (no exclusive full screen: the Mac's full screen is the borderless one)
#endif
	SetDisplay((FMath::Clamp(GetDisplayMode(), 0, NumModes - 1) + 1) % NumModes, FIntPoint::ZeroValue);
}

void UVLGraphics::StepResolution(int32 Direction)
{
	const int32 Mode = GetDisplayMode();
	TArray<FIntPoint> Sizes;
	DisplaySizes(Mode, Sizes);
	if (!CanPickResolution() || Sizes.Num() == 0)
	{
		return;
	}
	// from where the size now sits in the list (a dragged window is between two of them)
	const FIntPoint Now = GetResolution();
	int32 Pick = INDEX_NONE;
	if (Direction > 0)
	{
		for (int32 i = 0; i < Sizes.Num() && Pick == INDEX_NONE; ++i)
		{
			if (SizeLess(Now, Sizes[i])) { Pick = i; }
		}
		if (Pick == INDEX_NONE) { Pick = 0; }                       // (past the largest: the smallest)
	}
	else
	{
		for (int32 i = Sizes.Num() - 1; i >= 0 && Pick == INDEX_NONE; --i)
		{
			if (SizeLess(Sizes[i], Now)) { Pick = i; }
		}
		if (Pick == INDEX_NONE) { Pick = Sizes.Num() - 1; }
	}
	SetDisplay(Mode, Sizes[Pick]);
}

bool UVLGraphics::IsVSync()
{
	const UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	return S && S->IsVSyncEnabled();
}

void UVLGraphics::SetVSync(bool bOn)
{
	UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!S)
	{
		return;
	}
	// (the engine reads bUseVSync into r.VSync when it starts; here the variable itself, and not
	// ApplyNonResolutionSettings, which would put the engine's scalability levels over the game's own presets)
	S->SetVSyncEnabled(bOn);
	if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))
	{
		Var->Set(bOn ? 1 : 0, ECVF_SetByGameSetting);
	}
	S->SaveSettings();
	UE_LOG(LogSovereignRealms, Log, TEXT("graphics: vsync %s (saved)"), bOn ? TEXT("on") : TEXT("off"));
}

EMouseLockMode UVLGraphics::PointerLock()
{
#if PLATFORM_WINDOWS
	return !GIsEditor && IsFullscreen() ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock;
#else
	return EMouseLockMode::DoNotLock;
#endif
}

void UVLGraphics::KeepWindowState()
{
	UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	EWindowMode::Type Mode = EWindowMode::Windowed;
	FIntPoint Size;
	// (a change on its way, or an exclusive mode not yet confirmed: nothing of it is saved)
	if (!S || DisplayRequest.bPending || bDisplayUnconfirmed || !GameWindow(Mode, Size))
	{
		return;
	}
	// against what the file holds (the engine puts a dragged window's size in the settings itself, but never saves it)
	int32 SavedX = 0, SavedY = 0, SavedMode = -1;
	if (GConfig)
	{
		const TCHAR* Section = TEXT("/Script/Engine.GameUserSettings");
		GConfig->GetInt(Section, TEXT("ResolutionSizeX"), SavedX, GGameUserSettingsIni);
		GConfig->GetInt(Section, TEXT("ResolutionSizeY"), SavedY, GGameUserSettingsIni);
		GConfig->GetInt(Section, TEXT("FullscreenMode"), SavedMode, GGameUserSettingsIni);
	}
	bool bChanged = SavedMode != int32(Mode);
	S->SetFullscreenMode(Mode);
	// a window's size (a full-screen one is the desktop's: the window's own is kept for coming back to it)
	if (Mode == EWindowMode::Windowed)
	{
		bChanged |= SavedX != Size.X || SavedY != Size.Y;
		S->SetScreenResolution(Size);
	}
	if (bChanged)
	{
		S->ConfirmVideoMode();
		if (Mode == EWindowMode::Windowed && GConfig)
		{
			GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("WindowX"), Size.X, GGameUserSettingsIni);
			GConfig->SetInt(TEXT("SovereignRealms.Video"), TEXT("WindowY"), Size.Y, GGameUserSettingsIni);
		}
		S->SaveSettings();
		UE_LOG(LogSovereignRealms, Log, TEXT("window: kept as %s %d x %d"), Mode == EWindowMode::Windowed ? TEXT("a window") : TEXT("full screen"), Size.X, Size.Y);
	}
}
