#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLDayNight.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class APostProcessVolume;
class ASkyAtmosphere;
class ASkyLight;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class ULevel;

/** One number of the look by its name (its value here unless `vl.DN.Set <name> <value>` gave another: for tuning in a running game). */
SOVEREIGNREALMS_API float VLDNTune(const TCHAR* Name, float Default);

/**
 * Day and night (the owner's call, 2026-12-03): three whole cycles an hour, each ten minutes of day and ten of night.
 *
 *   the clock    the time of day is a function of the MATCH CLOCK (UVLBattle::GetClock, which the host runs and the
 *                joining game follows), so both games of a multiplayer match are in the same light, a paused match
 *                holds its hour and a loaded one comes back at the hour it was saved. Seconds into a cycle of 1200:
 *                0 sunrise, 300 midday, 600 sunset, 900 midnight. A match starts at 210 (mid morning: 6.5 minutes of
 *                day ahead). `vl.Time` jumps or scales it (the host's; AVLGameState::DayBase, DayClockBase, DayScale).
 *   every map    nothing is placed in the levels. The subsystem finds the level's own sun (the directional light that
 *                lights the atmosphere), sky light, height fog and unbound post-process volume as play begins, keeps
 *                what they were built with as MIDDAY, and moves them from there: at 300 s every map looks exactly as it
 *                was built. A level without a sun is left alone.
 *   the sun      goes round ONE CIRCLE of the sky (the owner, 2026-12-08: as in Minecraft, but north to south): it rises
 *                due north as the minimap has it (the world's -Y; SunAxis), stands at midday as high as the level put
 *                it, due east or west (the side nearer the bearing the level built it at; SunSide, SunPeak), and sets
 *                due south; the sky atmosphere turns it and the sky gold as it nears the horizon. Below the horizon
 *                it still lights the sky (the dusk's glow) but nothing on the ground.
 *   the moon     a second directional light made here (the atmosphere's light 1), always across the sky from the sun
 *                (MoonDir = -SunDir): it rises in the north as the sun sets in the south, and sets as the sun rises.
 *                A bright disc in the sky, blue light on the ground with shadows, a deep blue sky. Its light comes
 *                in with its height, and while both stand on the horizon the sky carries the picture (the twilight:
 *                DuskSky, DuskExposure): no dark dusk between them (2026-12-05). Each takes up and lays down its
 *                shadows while it has no light to cast them with, so the change does not show.
 *   the rest     sky light, fog, exposure and grade follow, eased so nothing steps. MPC_DayNight tells the materials:
 *                the units' rim light (its colour and where the light stands), the clouds' tint, the stars.
 *   fireflies    at night only, a few pockets near trees or water round the camera, each coming and going
 *                (NS_FireflyPocket; at most `vl.Fireflies.Max` at once, none beyond 110 m).
 *
 *   lamps        the levels' lamps (the point lights at the lanterns of towns and buildings) are taken over as they
 *                are found (TickLamps): a broad soft pool of warm light, twice as wide as they were built, strong
 *                at night and faint by day (the owner, 2026-12-03: every light source "should be more, and have
 *                more spread"). `vl.DN.Set LampLight | LampSpread | LampDay | LampFalloff`. They shine however far
 *                the camera stands (LampDraw 0: no draw distance; 2026-12-05, the owner: "the lights are no longer
 *                rendered after we zoom out a certain amount": the maps baked 300 m, the lower presets halved it,
 *                and the overview stands 680 m and more from the ground).
 *   glow lamps   every lantern, lamp and lit window of a mesh, wherever it stands, has its own light (VLGlowLamps.cpp;
 *                the owner, 2026-12-05: "all lights should emit light, like the lanterns for buildings"): each lump
 *                of glowing voxels of a mesh (VLGlowLamps.inl, from the meshes' json) gets a lamp of the same look,
 *                made on the mesh's actor and moving with it: buildings raised in the match, ships, the levels'
 *                props. Where the level already has a lamp at that place, that lamp is taken instead of doubling it.
 *                A glow lamp shines while its mesh is shown (not while a building is still rising, is hidden in the
 *                fog of war or has fallen). `vl.GlowLamps` says how many.
 *
 * The troops' torches and the archers' lanterns read Daylight() (VLTorch.h).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLDayNight : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLDayNight* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickableWhenPaused() const override { return true; }       // (vl.Time in a paused game still shows)
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLDayNight, STATGROUP_Tickables); }

	static constexpr float CycleSeconds = 1200.f;
	static constexpr float DaySeconds = 600.f;

	/** Seconds into the cycle, 0 .. 1200 (0 sunrise, 600 sunset). */
	float GetTime() const { return Time; }
	/** 1 in full daylight, 0 at night, eased through dawn and dusk (what the torches go by). */
	float Daylight() const { return bFound ? Light : 1.f; }
	/** 1 at night, 0 by day (the fireflies, the stars). */
	float Night() const { return bFound ? Dark : 0.f; }
	/** The level has a sun and the cycle runs. */
	bool IsRunning() const { return bFound; }
	/** The host (or a single-player game): jump to that second of the cycle / run the cycle that many times as fast. */
	void SetTime(float Seconds);
	void SetScale(float Scale);
	FString Describe() const;
	/** Towards the sun at that second of the cycle: one great circle of the sky, the moon always across it from the sun
	 *  (VLDayNight.cpp, "ONE CIRCLE"). */
	FVector SunAt(float Seconds) const;
	/** vl.DN.Path: the sun's and the moon's bearing and height through the cycle, to the log. */
	void LogPath(int32 Steps) const;
	/** The levels' lamps and the glow lamps: how many, how many shining. */
	FString DescribeLamps() const;

private:
	void Find();
	/** A level whose sun is tagged `DayLook:Redesign`: its light's numbers are set here (VLDayNight.cpp, "A LOOK BY NAME"). */
	void ApplyLevelLook(class UDirectionalLightComponent* SunC);
	void Apply(float DeltaSeconds);
	void TickFireflies(float DeltaSeconds, float Presence);
	bool PlaceFireflies(int32 Free, const FVector& Eye, const FVector& Fwd);
	void TickLamps(float DeltaSeconds);
	/** A light of the levels' lamps' look (made or taken over), counted in with them. */
	void AdoptLamp(UPointLightComponent* C, float Size, float Radius0);
	void TickGlowLamps(float DeltaSeconds);           // VLGlowLamps.cpp
	void GlowLook(AActor* Actor, ULevel* Level);
	float ReadClock() const;

	bool bLooked = false;
	bool bFound = false;
	float Time = 210.f;
	float Light = 1.f;
	float Dark = 0.f;
	float SunElev = 40.f, MoonElev = -10.f;
	FVector SunTo = FVector(0.f, 0.f, 1.f);         // towards the sun now (the moon: the other way)
	int32 CurveSecond = -1;                         // (vl.DN.Curve: the second last written)
	float CurveRim = 0.f, CurveCloud = 0.f;
	float CurveFill = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> Sun;
	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> Moon;
	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> MoonFill;     // the low moon's light without shadows, from the moon's direction
	UPROPERTY(Transient)
	TObjectPtr<ASkyLight> Sky;
	UPROPERTY(Transient)
	TObjectPtr<AExponentialHeightFog> Fog;
	UPROPERTY(Transient)
	TObjectPtr<ASkyAtmosphere> Atmosphere;
	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> Look;        // the level's
	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> Grade;       // ours, over it
	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> Params;
	UPROPERTY(Transient)
	TObjectPtr<AActor> StarActor;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Stars;

	// the level as it was built (midday)
	FVector SunDir0 = FVector(0.f, 0.f, 1.f);       // towards the sun
	float SunElev0 = 42.f;
	float SunLux0 = 5.5f, SunShafts0 = 1.f;
	FLinearColor SunColor0 = FLinearColor::White;
	float SkyIntensity0 = 1.f;
	FLinearColor SkyColor0 = FLinearColor::White;
	FLinearColor FogColor0 = FLinearColor::Black;
	float FogDensity0 = 0.01f;
	FLinearColor FogHaze0 = FLinearColor::Black;
	float FogHazeExp0 = 4.f, Mie0 = 1.f;
	float FogSecond0 = 0.f, Aerial0 = 1.f;          // (the second fog layer's density, the atmosphere's aerial perspective: eased down as the camera climbs)
	float FogStart0 = 0.f, VolStart0 = 0.f, VolFade0 = 0.f;      // (where the height fog and the volumetric fog begin, and the latter's fade in: pushed out beyond the ground the camera looks at)
	FVector ReachEye = FVector(1e12), ReachDir = FVector::ZeroVector;      // (the camera the reach was last worked out for, and its height over the ground it looks at)
	float ReachHeight = 0.f;
	// a level built at golden hour (the Valley): its midday is worked out from what it was built with (Find, Apply)
	bool bGoldLevel = false;
	bool bRedesign = false;
	float CloudShadeNow = -1.f;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CloudShade;       // the sun's light function: drifting cloud shadows
	float BuiltLux = 0.f;
	FLinearColor SkyFactor0 = FLinearColor::White;
	float Exposure0 = 0.f, WhiteTemp0 = 6500.f, Bloom0 = 0.675f;
	FVector4 Saturation0 = FVector4(1.0, 1.0, 1.0, 1.0), Contrast0 = FVector4(1.0, 1.0, 1.0, 1.0);
	bool bSunShadows = true, bMoonShadows = false, bSunLights = true, bMoonShown = false;

	// fireflies
	struct FPocket
	{
		TWeakObjectPtr<UNiagaraComponent> Fx;
		FVector At = FVector::ZeroVector;
		float Left = 0.f;           // seconds it still glows; then it fades (its flies live out their time) and rests
		float Rest = 0.f;
		bool bOn = false;
	};
	TArray<FPocket> Pockets;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> FireflySystem;
	float FireflyClock = 0.f;
	int32 FireflySeed = 0;

	// the levels' lamps (the point lights at the lanterns of the towns and buildings: Tools/ue/build_level.py lamps())
	struct FLamp
	{
		TWeakObjectPtr<UPointLightComponent> Light;
		float Size = 1.f;           // 0.25 a small lantern .. 1 a big one (from the intensity it was built with)
		float Radius0 = 480.f;
		// (2026-12-10) a lamp built with a flicker light function (the redesign's lanterns, an instance a lamp): the
		// function is taken off (some forty of them overran the light function atlas: "25 light(s) will skip light
		// functions due to out of atlas slot") and the same flicker is laid on its strength here, near the camera
		bool bFlicker = false;
		float Phase = 0.f, Base = 0.f, Shown = -1.f;
	};
	TArray<FLamp> Lamps;
	TSet<TWeakObjectPtr<UPointLightComponent>> LampsSeen;
	float LampClock = 0.f;
	float LampKey = -1.f;
	bool bLampsNew = false;     // (a lamp was added since the strengths were last set)

	// the glow lamps (VLGlowLamps.cpp): a mesh's lanterns and lit windows, each with its light
	struct FGlowSite
	{
		TWeakObjectPtr<UStaticMeshComponent> Comp;
		TWeakObjectPtr<UStaticMesh> Mesh;               // (the mesh they were made for: another one, and they go)
		TArray<TWeakObjectPtr<UPointLightComponent>, TInlineAllocator<4>> Lights;
		TArray<bool, TInlineAllocator<4>> Made;         // made here (else a level's own lamp taken over)
		bool bOn = true;
	};
	TArray<FGlowSite> GlowSites;
	TSet<TWeakObjectPtr<UStaticMeshComponent>> GlowSeen;
	TMap<TWeakObjectPtr<ULevel>, TArray<TPair<FVector, TWeakObjectPtr<UPointLightComponent>>>> GlowLevelLamps;
	int32 GlowLevelIndex = 0;
	int32 GlowCursor = 0;
	float GlowClock = 0.f, GlowRest = 0.f;
	bool bGlowEnabled = true;
	int32 GlowMade = 0, GlowTaken = 0;
};
