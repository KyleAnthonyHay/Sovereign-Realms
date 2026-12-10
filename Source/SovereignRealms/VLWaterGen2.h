#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLWaterGen2.generated.h"

class AActor;
class AStaticMeshActor;
class AVLKing;
class UNiagaraComponent;
class UNiagaraSystem;
class UTextureRenderTarget2D;

/** A marked fall of the level: its foot (on the water it falls into), the way its water runs, its height and width (cm). */
struct FVLFall
{
	FVector Foot = FVector::ZeroVector;
	float Yaw = 0.f, Height = 0.f, Width = 0.f;
};

/**
 * The water of the SECOND-GENERATION maps as it moves round troops and under falls (the owner's brief, 2026-12-09;
 * Docs/UE59/WATER_GEN2.md). Only on a map whose FVLMap::Gen is 2 (VLMaps.h): on every other map this does nothing and
 * the water is as it was (UVLWaterFX's wading on the wet sand, M_VoxWater).
 *
 * What draws the water itself is not here: a body of Unreal's Water System on the plan's water mesh, with M_W2_Water
 * (Single Layer Water: the bed seen through the shallows, the shoreline's foam, the wave wash, a river's streaks, the
 * falls' white water; Tools/ue59/water2_bodies.py, water2_materials.py). UVLWaterLook hands that material the game's
 * shore map. Looks only, all of it: nothing here moves, slows or stops a unit (wading's rules are UVLGrid's and
 * VLWading.h's), nothing replicates, nothing is saved.
 *
 *   TROOPS     a unit on the move with water over its feet (the grid's water level over the bed it stands on, as deep
 *              as wading goes) leaves ripples and, close by, splashes. BY THE CAMERA'S DISTANCE, three steps:
 *                near (to Close m)   a stride's splash: a ripple, a few drops, a wisp of spray (NS_W2_Step), every stride
 *                mid  (to Mid m)     a ripple alone (NS_W2_Ripple), larger the further off, every second stride
 *                far  (to Far m)     one faint wide ring now and then (NS_W2_RippleFar): what the RTS view can still see
 *              and a splash where a unit steps into the water (near and mid). Each is a one-shot from Niagara's own
 *              pool, left where the foot fell; each step has its own count a second (a column of 200 crossing a
 *              river draws no more than a patrol of 30 does), so the cost does not grow with the army.
 *   FALLS      where the level has a marker tagged Water2Fall:<height cm>:<width cm> (the foot of a fall, turned the
 *              way the water runs): spray and foam welling up under it (NS_W2_FallSpray), and under a fall of 4 m and
 *              more a standing cloud of mist too (NS_W2_FallMist), each scaled to the fall, on within FallDist of the camera.
 *   NEARBY     close to the camera (within Sim m), a patch of the water round the troops wading there is a real
 *              simulation: Niagara Fluids' shallow water on a small grid (NS_W2_FluidRipples, the engine's template
 *              Grid2D_SW_Pool: 8 m square, 128 x 128 cells). What pushes its water is the wading units' legs: a few
 *              hidden bodies (spheres, no collision) put at the feet of the nearest waders, which the simulation reads
 *              as rigid bodies moving through it. What is seen of it is not a patch of its own: the simulation writes
 *              its surface's normals to a render target, and the water's own material (M_W2_Water, through
 *              UVLWaterLook::SetSimPatch) adds them to its swell inside the patch, fading to nothing at its edge, so
 *              the waves are in the same water as everything else. Fluids at most (default 2, the material has two
 *              places), the nearest wading units first; further off, or with vl.Water2.Fluids 0, the particles above
 *              are all there is.
 *
 * vl.Water2 0|1; vl.Water2.Close / .Mid / .Far m; vl.Water2.Rate (a scale of every count a second); vl.Water2.Fluids N,
 * vl.Water2.Sim m; vl.Water2.FallDist m. `vl.Water2Info`: what is running and what it has drawn.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLWaterGen2 : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLWaterGen2* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLWaterGen2, STATGROUP_Tickables); }

	FString Describe() const;
	/** (tests) What each running simulation's normals' target holds: how many of its texels are unit normals facing up, and how steep they are. */
	FString SimProbe() const;
	/** Every marked fall of the level (UVLNinja gives the nearest their FluidNinja setups). */
	void ListFalls(TArray<FVLFall>& Out) const;
	/** This world's map is a second-generation one and its systems are loaded. */
	bool IsOn() const { return bLoaded; }

private:
	struct FFall
	{
		FVector At = FVector::ZeroVector;
		float Yaw = 0.f, Height = 0.f, Width = 0.f;
		TWeakObjectPtr<UNiagaraComponent> Spray, Mist;
		bool bOn = false;
	};
	struct FWet
	{
		float Next = 0.f;       // the world's time of its next ripple
		float Seen = 0.f;       // ... and when it was last found in the water
	};
	struct FSim
	{
		TWeakObjectPtr<UNiagaraComponent> Fx;
		FVector At = FVector::ZeroVector;
		float Age = 0.f, Idle = 0.f;
		int32 Slot = 0;         // which of the water material's two places it is drawn through
	};

	bool Load();
	bool Eye(FVector& Out, FVector& OutFwd, float& OutCosCone) const;
	void FindFalls();
	void TickFalls(const FVector& EyeAt, const FVector& EyeFwd, float CosCone);
	void TickTroops(float Dt, const FVector& EyeAt, const FVector& EyeFwd, float CosCone);
	void TickSims(float Dt, const FVector& EyeAt);
	void PlaceLegs(const FVector& EyeAt);
	AActor* GetHolder();
	UNiagaraComponent* MakeLoop(UNiagaraSystem* System, const FVector& At, float Yaw, const FVector& Scale);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraSystem>> StepSys;        // near, mid, far
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> EnterSys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> FallSpraySys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> FallMistSys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> FluidSys;
	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;
	UPROPERTY(Transient)
	TArray<TObjectPtr<AStaticMeshActor>> Legs;                  // what pushes a simulation's water: at the nearest waders' feet
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextureRenderTarget2D>> SimNormals;      // a simulation's surface normals, one a place

	TArray<FFall> Falls;
	TMap<uint32, FWet> Wet;                 // by a unit's unique id
	TArray<FSim> Sims;
	TArray<FVector> NearWaders;             // this frame's wading units close enough for a simulation (X, Y, the water's Z)
	float Tokens[3] = { 0.f, 0.f, 0.f };
	float EnterTokens = 0.f;
	float FallCheck = 0.f, Prune = 0.f;
	bool bLoaded = false, bTried = false, bFallsFound = false;
	// (what was done, for vl.Water2Info and the report)
	int32 Shown[3] = { 0, 0, 0 }, Capped[3] = { 0, 0, 0 }, Entered = 0, WadingNow = 0, WadingMost = 0, FallsOn = 0, SimsMade = 0, SimsMost = 0;
};
