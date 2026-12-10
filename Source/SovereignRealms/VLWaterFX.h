#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLWaterFX.generated.h"

class AActor;
class AStaticMeshActor;
class AVLKing;
class AVLTroopShip;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UStaticMesh;

/**
 * What the water does round ships and troops (the owner's brief, 2026-12-03), with the Niagara systems of
 * /Game/FX/water (their recipes: Tools/fx/build_fx_library.py, "water"; their materials: Tools/ue/build_water_fx.py).
 * Soft since 2026-12-03 (they were cubes): spray is soft white puffs, drops are small streaks, foam is flat patches of
 * lace lying on the water that thin to threads and go, a ripple is a ring of it widening. All of it is looks: nothing here changes a ship, a unit or the water
 * sheets; each game shows its own (the joining game from its copies of the ships), nothing replicates and nothing is saved.
 *
 *   WAKES      a ship under way throws spray from both sides of its bow, lays a line of foam out and aft from it each
 *              side (the V: what is laid stays on the water as the ship sails on) and leaves a band of foam astern: a slight wake making little way (NS_WakeSlow), the
 *              full one from 6 m/s (NS_Wake), each scaled to its hull; under full sail on open water its bow
 *              throws a burst now and then (NS_BowSpray). A component a strength a ship, made when first
 *              wanted, switched off while it lies still: the Wakes nearest the camera at most.
 *   SPLASHES   Splash(): a cannonball in the water (VLGalleon.cpp), a gangplank laid, a mast coming down, a hull
 *              going under (NS_SplashSmall / Splash / SplashBig), from Niagara's own pool, PerSecond at most.
 *   WADING     a unit moving through water its feet are under, or over the wet sand within a stride of it (the
 *              maps of today let no unit further in), kicks up drops and a wisp of spray and leaves ripples (NS_Wade): ONE component a wading unit, from a pool here, Wades at most, within WadeDist
 *              of the camera; the units are looked at a share a frame.
 *   SINKING    "1-2 pieces break off, then the main ship sinks rather than crumbling, with appropriate water splashes
 *              and foam": the moment a ship is sunk its hull's mesh becomes its wreck's (the same hull without its
 *              mast: Tools/blender/assets/ship_wrecks.py) and the pieces stand where they were, as bodies of their own
 *              under Chaos physics: thrown off, they fall, splash, float a few seconds held up by the water, then go
 *              under and are gone. The hull lists and goes down as before (AVLTroopShip::TickSinking: 6 s) with
 *              bubbles and foam welling up over its length (NS_Sink) and splashes as its stern and its bow go
 *              under. Under the water nothing is seen (the sheets are opaque), so that is where everything ends.
 *              The game's rules of a ship's death are untouched (those aboard, capture, the harbour's count).
 *
 * vl.Water.FX 0|1; vl.Water.FX.Wakes N, .Wades N, .PerSecond N, .Dist m (how far from the camera anything is shown).
 * vl.WaterFX: what is running. vl.WaterFX splash X Y [0|1|2], vl.WaterFX spray, vl.WaterFX sink [team] (the nearest ship to the view of
 * that side, default the enemy's, takes a blow that sinks it: the real way down).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLWaterFX : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLWaterFX* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLWaterFX, STATGROUP_Tickables); }

	/** A splash on the water at At (its Z: the water's surface). Size 0 a step, 1 a cannonball, 2 a hull. False: not
	 *  shown (too far from the camera, too many this second, the effects off). */
	static bool Splash(const UObject* WorldContext, const FVector& At, int32 Size = 1);
	FString Describe() const;
	/** (tests) The ship of that side nearest the camera, afloat. */
	AVLTroopShip* NearestShip(int32 Team) const;
	/** (tests, pictures) Every ship with a wake throws its bow spray at the next frame. */
	void SprayNow() { bSprayAsked = true; }
	/** (tests) Each ship's way, whether it has a wake and what its system is doing. */
	void LogShips() const;

private:
	struct FShipFx
	{
		TWeakObjectPtr<AVLTroopShip> Ship;
		TWeakObjectPtr<UNiagaraComponent> Wake;         // under full sail
		TWeakObjectPtr<UNiagaraComponent> WakeSlow;     // making little way
		TWeakObjectPtr<UNiagaraComponent> Sink;
		FVector Last = FVector::ZeroVector;
		FTransform LastXf = FTransform::Identity;
		float Speed = 0.f;          // cm/s over the water, eased; negative going astern
		float SprayIn = 1.f;
		float SinkT = -1.f;         // seconds since it was sunk (-1: afloat)
		float HalfLength = 1000.f, HalfBeam = 300.f;
		float Dist = 0.f;
		int32 Stage = 0;
		bool bSeen = false;
		bool bLanded = false;
		bool bWake = false;
		bool bFast = false;
		bool bSim = false;          // (2026-12-10) a FluidNinja water simulation holds it: its wake is the simulation's
	};
	struct FWade
	{
		TWeakObjectPtr<AVLKing> Unit;
		TWeakObjectPtr<UNiagaraComponent> Fx;
		float Keep = 0.f;
	};
	struct FDebris
	{
		TWeakObjectPtr<AStaticMeshActor> Actor;
		float Age = 0.f;
		float SeaZ = 0.f;
		float Ripple = 0.f;
		bool bWet = false;
		bool bBig = false;
	};

	bool Load();
	bool Eye(FVector& Out) const;
	bool SplashAt(const FVector& At, int32 Size);
	void TickShips(float Dt, const FVector& EyeAt);
	void TickWades(float Dt, const FVector& EyeAt);
	void TickDebris(float Dt);
	void BeginSink(FShipFx& S, float SeaZ);
	void PreloadWrecks(uint8 Kind);
	UNiagaraComponent* MakeComponent(UNiagaraSystem* System, USceneComponent* AttachTo);
	AActor* GetHolder();

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> WakeSys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> WakeSlowSys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> SpraySys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> WadeSys;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> SinkSys;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraSystem>> SplashSys;
	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> WadePool;         // free ones, switched off
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UStaticMesh>> WreckMeshes;

	TSet<uint8> WrecksAsked;             // ship kinds whose wreck meshes were asked for (PreloadWrecks)
	TArray<FShipFx> Ships;
	TArray<FWade> Wades;
	TArray<FDebris> Debris;
	int32 WadeCursor = 0;
	float SplashTokens = 0.f;
	bool bLoaded = false, bTried = false, bSprayAsked = false;
	// (what was done, for vl.WaterFX and the report)
	int32 Splashes = 0, SplashesCapped = 0, SplashesFar = 0, Sprays = 0, Sunk = 0, PiecesMade = 0, WadeMost = 0, WakeMost = 0, WakesNow = 0;
};
