#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLFirelight.h"
#include "VLFX.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;

/**
 * The shared Niagara library, /Game/FX/vfx (the batch of 2026-12-03; README, "Effects"). What is gas (flame, smoke,
 * dust) is soft sprites that play a flipbook over their life (M_FX_Fire, M_FX_Smoke), sparks are tiny bright streaks
 * (M_FX_Spark); what is solid and thrown (chips, clods, rubble) is still small cubes (M_FX_Cube). The owner, the same
 * day: "the niagara effects dont have to be blocky they can look more realistic". Still restrained: a second or
 * a few, a handful to a few dozen particles.
 *
 *   NS_Dust_Puff      a small puff of dust (an arrow in a wall, a section coming to rest)          burst
 *   NS_Dust_Burst     the dust of a collapse, rolling out along the ground                         burst
 *   NS_Smoke_Column   a thin column of grey smoke (a damaged building)                             loop
 *   NS_Fire_Small     flames in a window, a few sparks                                             loop
 *   NS_Fire_Medium    flames on a roof, sparks, sooty smoke off them                               loop
 *   NS_Embers         sparks and embers rising                                                     loop
 *   NS_Impact_Wood    chips of timber                                                              burst
 *   NS_Impact_Stone   chips of stone and a little dust                                             burst
 *   NS_Impact_Dirt    clods of earth                                                               burst
 *   NS_Debris_Burst   a catapult stone in a wall: lumps of masonry thrown out, and dust            burst
 *   NS_Chimney_Smoke  the everyday smoke of a chimney: light, thin, lazy (only where there is one)  loop
 *
 * A burst points along its own +Z (up); turn it to throw its chips off a wall (FRotationMatrix::MakeFromZ(Normal)).
 *
 * Any code that wants one of them asks here, not UNiagaraFunctionLibrary, so that a big battle stays within a budget:
 *   pooled          every spawn comes from the engine's pool of Niagara components (bursts give theirs back when they
 *                   end; a loop when it is stopped and its last particle is gone)
 *   by distance     nothing beyond its kind's reach from the camera (vl.FX.Distance scales them all); between half
 *                   of it and all of it, every second small burst is left out
 *   capped          at most so many of a kind alive at once (FVLFxKind::MaxLive), at most vl.FX.PerFrame new bursts
 *                   a frame; what is over the cap is simply not shown
 * `vl.FX` logs what is alive and what was left out; `vl.FX play <name> X Y Z` shows one.
 *
 * A FIRE'S LIGHT (the owner, 2026-12-03: "fire should emit light in the night time as well"): AddFireLight gives a whole
 * fire ONE warm point light that flickers (never one a particle; no shadows, kept out of the indirect lighting), strong
 * and wide at night and faint by day (UVLDayNight::Night). At most `vl.FX.FireLights` (16) of them shine at once, the
 * nearest to the camera (and in front of it) however far: a budget of their own, no longer the torches' (2026-12-05;
 * it was 8 within 400 m, out of the torches' 20). The look's numbers: `vl.DN.Set FireLight | FireLightRadius | FireLightDay | FireG | FireB |
 * FireFlicker | FireWander | FireHaze | FireHazeGlow` (the look itself: VLFirelight.h).
 */
UENUM()
enum class EVLFx : uint8
{
	DustPuff,
	DustBurst,
	SmokeColumn,
	FireSmall,
	FireMedium,
	Embers,
	ImpactWood,
	ImpactStone,
	ImpactDirt,
	DebrisBurst,
	ChimneySmoke,
	BlazeEmbers,        // NS_Blaze_Embers: a FluidNinja blaze's embers, many (UVLNinja; the second-generation maps)
	Count
};

UCLASS()
class SOVEREIGNREALMS_API UVLFX : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLFX* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLFX, STATGROUP_Tickables); }

	/** A one-shot effect at a place (pooled; it ends by itself). False: left out (too far, over its cap, no asset). */
	bool Burst(EVLFx Kind, const FVector& At, const FRotator& Rotation = FRotator::ZeroRotator, float Scale = 1.f, const FLinearColor* Tint = nullptr, const FLinearColor* Tint2 = nullptr);
	/** A burst whose lumps take two colours of the thing struck (NS_Debris_Burst: User.Tint its walls', User.Tint2 its roof's). */
	bool BurstTinted(EVLFx Kind, const FVector& At, const FRotator& Rotation, const FLinearColor& Tint, const FLinearColor& Tint2) { return Burst(Kind, At, Rotation, 1.f, &Tint, &Tint2); }
	/** The same, for callers that have no subsystem at hand. */
	static bool Play(const UObject* WorldContext, EVLFx Kind, const FVector& At, const FRotator& Rotation = FRotator::ZeroRotator, float Scale = 1.f);
	/** A looping effect (smoke, fire) at a place: it runs until StopLoop. Null: left out (over the cap, no asset). */
	UNiagaraComponent* StartLoop(EVLFx Kind, const FVector& At, float Scale = 1.f, const FRotator& Rotation = FRotator::ZeroRotator);
	/** Lets a loop die out (its particles live their time) and gives it back to the pool; the pointer is cleared. */
	void StopLoop(UNiagaraComponent*& Loop);

	/** A fire's light at a place (Size 1: a roof on fire; a window's flames about 0.5). Returns its handle; it shines
	 *  until RemoveFireLight (it comes up and dies down over half a second). */
	int32 AddFireLight(const FVector& At, float Size = 1.f);
	/** A fire's light that follows a FluidNinja fire (UVLNinja, the second-generation maps: the owner, 2026-12-09, "the
	 *  ambient lighting comes from the fluid effects"): moved to where the fire is now and sized to how much of it
	 *  there is, every frame or so. Such a light is the golden-hour hue (1, 0.66, 0.36), not the torches' deep orange
	 *  ("surfaces should be warmed, not dyed"): `vl.DN.Set FluidFireG | FluidFireB | FluidFireLight`. */
	void DriveFireLight(int32 Handle, const FVector& At, float Size);
	/** Puts a fire's light out; the handle is cleared. */
	void RemoveFireLight(int32& Handle);
	/** How many fires' lights shine now (the torches leave that many of their own budget to them). */
	static int32 NumFireLightsOn(const UWorld* World);
	int32 NumFireLights() const { return FireLights.Num(); }

	/** Where the player looks from (the camera), and how far a point is from it. */
	FVector ViewPoint() const;
	float ViewDistance(const FVector& At) const { return float(FVector::Dist(ViewPoint(), At)); }

	/** A kind by its asset's name ("NS_Dust_Puff", or "Dust_Puff"); Count if there is none. */
	static EVLFx KindByName(const FString& Name);
	static const TCHAR* NameOf(EVLFx Kind);
	static bool IsLoop(EVLFx Kind);
	UNiagaraSystem* System(EVLFx Kind);
	/** vl.FX: what is alive, what was shown and what was left out since the map opened. */
	void LogStats() const;
	int32 NumLoops() const { return Loops.Num(); }
	int32 NumLiveBursts() const;

private:
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> Systems[int32(EVLFx::Count)];
	bool bLooked[int32(EVLFx::Count)] = {};
	/** When each burst alive ends (world seconds), per kind: the count is what the cap looks at. */
	TArray<double> LiveUntil[int32(EVLFx::Count)];
	UPROPERTY()
	TArray<TObjectPtr<UNiagaraComponent>> Loops;
	TArray<uint8> LoopKinds;
	TArray<uint8> LoopCulled;
	float LoopCullClock = 0.f;
	void RemoveLoopAtSwap(int32 Index);
	void TickLoopCulling(float DeltaSeconds);
	int32 Shown[int32(EVLFx::Count)] = {};
	int32 LeftOut[int32(EVLFx::Count)] = {};
	int32 Alternate[int32(EVLFx::Count)] = {};
	uint64 BudgetFrame = 0;
	int32 BudgetUsed = 0;

	struct FFireLight
	{
		int32 Handle = 0;
		FVector At = FVector::ZeroVector;
		float Size = 1.f;
		float Seed = 0.f;
		float Level = 0.f;          // 0 out .. 1 burning: eased
		bool bWanted = true;        // false: dying down, then forgotten
		bool bAllowed = false;      // among the nearest to the camera
		bool bFluid = false;        // it follows a FluidNinja fire: the golden hue
		TWeakObjectPtr<UPointLightComponent> Lamp;
	};
	void TickFireLights(float DeltaSeconds);
	UPointLightComponent* TakeLamp();
	TArray<FFireLight> FireLights;
	FVLFireHalos FireHaze;        // (the faint warm haze over each lit fire: VLFirelight.h)
	UPROPERTY()
	TObjectPtr<AActor> LampHolder;
	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> FreeLamps;
	int32 NextFireHandle = 1;
	int32 FireLightsOn = 0;
	float FireSort = 0.f;
};
