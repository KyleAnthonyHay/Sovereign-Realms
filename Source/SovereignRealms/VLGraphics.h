#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/EngineBaseTypes.h"
#include "VLGraphics.generated.h"

class APostProcessVolume;
class UExponentialHeightFogComponent;

/**
 * The Graphics setting (the owner, 2026-12-09: "Smart, Auto, Graphics: low, medium, high ... Consolidate"): ONE choice,
 * Smart (the default), Low, Medium or High, applied by code (console variables, a few properties of the level's own
 * look actors, the audio device), so it works in a Shipping build with no console. Saved in GameUserSettings.ini,
 * [SovereignRealms.Video] Graphics (0 Smart, 1 Low, 2 Medium, 3 High). SettingsVersion 2: an install saved by the old
 * menu (Quality / RenderScale / DynamicRes / FrameCap, the Effects and Ambience volumes) starts on Smart, and those keys
 * are removed (Migrate).
 *
 * Every level is a rung of one ladder, best first (Rungs in VLGraphics.cpp): a quality tier and a render scale.
 *   R0 High 100%   R1 High 85%   R2 Medium 85%   R3 Medium 70%   R4 Low 70%   R5 Low 60%   R6 Low 50%
 * High, Medium and Low are the fixed rungs R0, R2 and R4. Smart moves along the ladder by itself (UpdateSmart): the
 * cheap, nearly invisible lever first (the render scale, TSR upscaling it back), then the tier (shadows, effects,
 * fluid, water and light budgets, Lumen detail), Lumen itself last.
 *
 * The tiers (the table PresetVars in VLGraphics.cpp):
 * HIGH is the look the maps were built for: every console variable keeps the value the engine started with, the
 * level's post-process volume keeps its Lumen quality (2.0 / 2.0), the render scale is the engine's own automatic
 * screen percentage (r.ScreenPercentage 0: from the size of the window), every effects budget as tuned, the audio
 * device's full voice count.
 * MEDIUM: Lumen final gather quality and scene detail 1.0, half-resolution Lumen reflections, a coarser volumetric fog
 * grid, softer sun shadows, fewer torch lights / flames / fire lights / flame patches, three quarters of the
 * FluidNinja simulations and 85 % of their reach, fewer falling fragments and splashes, shorter effect and water-spray
 * distances, three quarters of the audio voices.
 * LOW: no Lumen (the sky light with distance-field and screen-space ambient occlusion instead), no volumetric fog,
 * coarser shadows still, about half of every effects budget, 62 % of the audio voices and no reverb submix.
 *
 * It also coarsens the volumetric fog's grid (32 px froxels, 32 slices) while the camera is far above the ground (the
 * far overview): the fog volume reaches 120 m from the camera, and with nothing but air inside it the coarse grid
 * gives the same picture for a twentieth of the cost (vl.Opt.FarFog 0: never).
 *
 * Development (console, not saved): vl.Gfx.Mode 0..3, vl.Gfx.Quality 0|1|2 (a fixed tier), vl.Gfx.Scale <percent>,
 * vl.Gfx.DynRes 0..3 (the engine's dynamic resolution), vl.Gfx.FrameCap <fps>, vl.Gfx.Smart (Smart's state),
 * vl.Gfx.SmartFps <fps> (its target), vl.Gfx.SmartLog 1 (log each second's sample). Every console variable a tier sets
 * stays reachable on its own; one set from the console outranks the tier's (which is set by code).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLGraphics : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	enum { Low = 0, Medium = 1, High = 2, NumQualities = 3 };
	enum { ModeSmart = 0, ModeLow = 1, ModeMedium = 2, ModeHigh = 3, NumModes = 4 };
	enum { DynOff = 0, Dyn60 = 1, Dyn40 = 2, Dyn30 = 3, NumDynRes = 4 };

	// ---- the setting (one for the whole game; AVLHUD's settings screen shows and changes it)
	static int32 GetMode() { LoadOnce(); return GraphicsMode; }
	static const TCHAR* ModeName(int32 InMode);
	/** Smart, or one of the fixed presets (applied at once). */
	static void SetMode(UWorld* World, int32 InMode);
	/** The tier in effect now (Smart's current one, or the fixed preset's). */
	static int32 GetQuality() { LoadOnce(); return Quality; }
	static const TCHAR* QualityName(int32 InQuality);
	/** Per cent of the engine's automatic resolution in effect now: 100 is what the game has always rendered at. */
	static int32 GetRenderScale() { LoadOnce(); return RenderScale; }
	/** For the settings row while Smart is on: what it runs at now ("High", "Medium 70%" ...). */
	static FString SmartSummary();
	// (development, from the console: a fixed tier / render scale / the engine's dynamic resolution, until the mode is
	// set again; Smart is left for a fixed preset by the first two)
	static void SetQuality(UWorld* World, int32 InQuality);
	static void SetRenderScale(UWorld* World, int32 Percent);
	static int32 GetDynamicRes() { LoadOnce(); return DynamicRes; }
	static const TCHAR* DynamicResName(int32 InMode);
	static void SetDynamicRes(UWorld* World, int32 InMode);
	/** The frame-rate limit (60 by default; 0: none, VSync still holds it to the display). No settings row since
	 *  2026-12-09 (Smart aims at 60 fps): vl.Gfx.FrameCap. And the menu-active hint for the idle throttle. */
	static void SetUserFrameCap(int32 InFps);
	static int32 GetUserFrameCap() { return UserFrameCap; }
	static void SetMenuThrottle(UWorld* World, bool bInMenu);
	static void Save();
	/** The window (packaged game only; the editor's play window is the editor's): full screen (borderless, the
	 *  desktop's size; on Windows also exclusive, at one of the display's own modes) or a window. The choice and the
	 *  window's size are kept in GameUserSettings.ini ([/Script/Engine.GameUserSettings] FullscreenMode,
	 *  ResolutionSizeX / Y) however they were changed: the Settings rows, F11 / Alt+Enter, the green button, dragging
	 *  the window's edge (KeepWindowState, once a second and when the world goes).
	 *
	 *  A change asked for here is NOT made at once: it waits for this subsystem's next Tick. The Settings screen asks
	 *  from inside the HUD's draw, and the engine resizes the viewport there and then and draws it again
	 *  (FSceneViewport::ResizeViewport): a second HUD draw inside the first. When the inner one ended the engine took
	 *  the canvas from the HUD, and the outer one's next Text() read a null canvas (the crash of 2026-11-23). */
	enum { DisplayWindowed = 0, DisplayBorderless = 1, DisplayExclusive = 2 };
	static bool IsFullscreen();
	static bool CanChangeWindow() { return !GIsEditor; }
	static void ToggleFullscreen();
	static void KeepWindowState();
	/** The display mode the window has, or is about to get. */
	static int32 GetDisplayMode();
	static const TCHAR* DisplayModeName(int32 Mode);
	/** Windowed -> borderless full screen -> full screen (exclusive; Windows only) -> windowed. */
	static void CycleDisplayMode();
	/** The mode and the size asked for, applied at once with no confirmation. A size of 0: the screen's own (full
	 *  screen at the native mode; on Windows a window out of full screen is maximized, keeping the screen's resolution;
	 *  otherwise the window's remembered size). DisplayConfirmSeconds stays 0 (kept for the HUD's prompt, now unused). */
	static void SetDisplay(int32 Mode, FIntPoint Resolution);
	/** The size drawn at: the window's, or the display's in full screen. */
	static FIntPoint GetResolution();
	/** A window and exclusive full screen have a choice of sizes; borderless is the desktop's. */
	static bool CanPickResolution();
	/** The next larger (+1) or smaller (-1) size of the mode's list: the display's own modes in exclusive full screen,
	 *  the usual window sizes up to the desktop in a window. */
	static void StepResolution(int32 Direction);
	/** Seconds left to confirm an exclusive full screen mode (0: nothing to confirm). */
	static float DisplayConfirmSeconds();
	static void ConfirmDisplay();
	static void RevertDisplay();
	static bool IsVSync();
	static void SetVSync(bool bOn);
	/** The pointer's lock for the overview and the menus: never on the Mac (full screen grabbed the mouse badly
	 *  there); on Windows kept inside the game while it is full screen (no slipping onto a second monitor). */
	static EMouseLockMode PointerLock();
	/** Everything, to the engine and to this world's look actors. */
	static void Apply(UWorld* World);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override { return WorldType == EWorldType::Game || WorldType == EWorldType::PIE; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLGraphics, STATGROUP_Tickables); }

private:
	static void LoadOnce();
	static void Migrate();
	static void ApplyConsoleVariables();
	static void RestoreConsoleVariables();
	void ApplyToWorld();
	void UpdateScreenPercentage(bool bForce);
	void UpdateFarFog();
	/** (perf, 2026-12-06) The renderer's light-primitive interactions only serve local lights that cast shadows: none
	 *  in the world, they are not kept (r.Visibility.LocalLightPrimitiveInteraction 0), so a torch's light that moves
	 *  is not matched again against every part of every unit round it. vl.Opt.LightInteractions. */
	void UpdateLightInteractions(UWorld* World);
	float LightCheckIn = 0.f;
	int32 LightInteractionsSet = -1;
	void UpdateThermalAndFrameCap(bool bForce);
	static void ApplyPendingDisplay();
	/** Smart: measures every frame, decides once a second (VLGraphics.cpp, "Smart"). */
	void UpdateSmart(float DeltaTime);
	/** A rung's tier and render scale, to the engine and this world. */
	static void ApplyRung(UWorld* World, int32 Rung);
	/** The audio device's voice count for the tier (the reverb submix is a console variable of the tier table). */
	static void ApplyAudioQuality();

	static int32 GraphicsMode;
	static int32 Quality;
	static int32 RenderScale;
	static int32 DynamicRes;
	static int32 UserFrameCap;
	static bool bMenuThrottle;
	static bool bLoaded;

	// the level's unbound post-process volume and what it asked of Lumen (kept for High)
	TWeakObjectPtr<APostProcessVolume> Look;
	float LookFinalGather = 1.f, LookSceneDetail = 1.f;
	bool bLookFinalGather = false, bLookSceneDetail = false;
	bool bLookFound = false;

	TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
	bool bFogWasVolumetric = false;      // as the level has it
	static bool bFarFog;                 // the camera is far above everything the fog volume could reach: the coarse grid
	float FogCheckIn = 0.f;

	FIntPoint LastViewSize = FIntPoint::ZeroValue;
	float LastScreenPercentage = -1.f;
	int32 LastAppliedDynRes = -1;
	int32 LastEffectiveFrameCap = -1;
	int32 ThermalLevel = 0;              // macOS NSProcessInfoThermalState (0 Nominal .. 3 Critical)
	bool bLowPowerMode = false;          // macOS Low Power Mode
	float ThermalCheckIn = 0.f;
	float WindowCheckIn = 1.f;
};
