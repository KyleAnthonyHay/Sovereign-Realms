#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLFX.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

/**
 * The shared Niagara library, /Game/FX/vfx (the batch of 2026-12-03; README, "Effects"). Every system is made of small
 * cubes (the mesh renderer with the engine's cube and M_FX_Cube or M_FX_CubeGlow), lives a second or two and counts
 * a handful to a few dozen particles: the look of the game's own cube dust (UVLFootDust), nothing glossy.
 *
 *   NS_Dust_Puff      a small puff of dust (an arrow in a wall, a section coming to rest)          burst
 *   NS_Dust_Burst     the dust of a collapse, rolling out along the ground                         burst
 *   NS_Smoke_Column   a thin column of grey smoke (a damaged building)                             loop
 *   NS_Fire_Small     flames in a window                                                           loop
 *   NS_Fire_Medium    flames on a roof                                                             loop
 *   NS_Embers         a few sparks rising                                                          loop
 *   NS_Impact_Wood    chips of timber                                                              burst
 *   NS_Impact_Stone   chips of stone and a little dust                                             burst
 *   NS_Impact_Dirt    clods of earth                                                               burst
 *   NS_Debris_Burst   a catapult stone in a wall: lumps of masonry thrown out, and dust            burst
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
	Count
};

UCLASS()
class SOVEREIGNREALMS_API UVLFX : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLFX* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLFX, STATGROUP_Tickables); }

	/** A one-shot effect at a place (pooled; it ends by itself). False: left out (too far, over its cap, no asset). */
	bool Burst(EVLFx Kind, const FVector& At, const FRotator& Rotation = FRotator::ZeroRotator, float Scale = 1.f, const FLinearColor* Tint = nullptr, const FLinearColor* Tint2 = nullptr);
	/** A burst whose lumps take two colours of the thing struck (NS_Debris_Burst: User.Tint its walls', User.Tint2 its roof's). */
	bool BurstTinted(EVLFx Kind, const FVector& At, const FRotator& Rotation, const FLinearColor& Tint, const FLinearColor& Tint2) { return Burst(Kind, At, Rotation, 1.f, &Tint, &Tint2); }
	/** The same, for callers that have no subsystem at hand. */
	static bool Play(const UObject* WorldContext, EVLFx Kind, const FVector& At, const FRotator& Rotation = FRotator::ZeroRotator, float Scale = 1.f);
	/** A looping effect (smoke, fire) at a place: it runs until StopLoop. Null: left out (over the cap, no asset). */
	UNiagaraComponent* StartLoop(EVLFx Kind, const FVector& At, float Scale = 1.f);
	/** Lets a loop die out (its particles live their time) and gives it back to the pool; the pointer is cleared. */
	void StopLoop(UNiagaraComponent*& Loop);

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
	int32 Shown[int32(EVLFx::Count)] = {};
	int32 LeftOut[int32(EVLFx::Count)] = {};
	int32 Alternate[int32(EVLFx::Count)] = {};
	uint64 BudgetFrame = 0;
	int32 BudgetUsed = 0;
};
