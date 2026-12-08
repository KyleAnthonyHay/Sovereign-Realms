#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VLTorch.generated.h"

class AVLKing;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * A torch's flame swaying as a blade of grass does in the wind (the owner, 2026-12-07: "I just want it to be one
 * flame ... sway over to the left and sway over to the right ... rather than having it trail"). The flame's sprites
 * live in the flame's own frame (NS_TorchFlame simulates in local space, each lick drawn along its rise), so the whole
 * flame leans when its component is turned. The flame stands upright in the world whatever the hand does, and leans
 * away from the way it is carried, on a damped spring (it overshoots a little and settles), with a breath of idle sway.
 * UVLTorch::SwayFlame steps it; the numbers are vl.DN.Set TorchSway*.
 */
struct FVLFlameSway
{
	FVector2f Lean = FVector2f::ZeroVector;         // the lean: toward where the tip goes, its length the angle (radians)
	FVector2f LeanVel = FVector2f::ZeroVector;
	FVector2f Vel = FVector2f::ZeroVector;          // the flame's own velocity over the ground (cm/s), smoothed
	FVector Last = FVector::ZeroVector;             // where it was last frame
	FQuat Shown = FQuat::Identity;                  // the turn the component was last given
	bool bHas = false, bShown = false;
};

/**
 * A unit's light in the dark (the owner's call, 2026-12-03), driven by the day and night (UVLDayNight::Daylight).
 *
 *   a torch     the King, swordsmen, Builders and whoever else has a free left hand: when it gets dark they take a
 *               torch from the belt at the left hip and hold it up in the left fist; when it is light enough they put
 *               it away. Both are ANIMATIONS of the procedural rig, made the way the sword is drawn (AVLKing::UpdateSword):
 *               the left hand goes back to the hip, closes on the torch, brings it round and up; it catches fire as it
 *               comes up, and is put out before it goes back. 1.2 s each way.
 *   a lantern   archers and Jonathan (the bow takes the left hand): a small lantern hung from the belt at the front
 *               of the left hip, always worn, lit in the dark. Both hands stay free: it burns on while she walks, aims
 *               and looses, and swings a little with her stride.
 *   no flicker  each unit has its own thresholds (dark enough to light: daylight under 0.30 .. 0.42; light enough to
 *               put away: 0.22 more) and waits 0.4 .. 3.4 s of its own before it acts, so the light's edge does not
 *               switch a torch on and off and an army does not move as one.
 *   the flame   NS_TorchFlame (Niagara: soft licks of flame, a hotter core and a few embers, simulated in the flame's
 *               own frame so it is one flame that never trails, swaying as grass does: FVLFlameSway) on the torch's
 *               head, on the `vl.Torch.Flames`
 *               (96) nearest the camera within 250 m (TorchFlameFar); every lit torch and lantern, however far, has its
 *               glowing head and a soft warm halo that stays a few pixels wide from the overview (TorchHaloAngle).
 *   the light   a small point light without shadows, kept out of the indirect lighting. The `vl.Torch.Lights` (64) lit
 *               ones nearest the camera have one of their own, however far it stands (TorchLightFar 0: no limit), each
 *               eased in and out. The rest are lit in groups (`vl.Torch.Groups`, 48): the lit torches and lanterns
 *               standing together (a 16 m grid, coarser until there are no more than 48) share one merged light, as
 *               strong as theirs together, hung over the group's middle and as wide as the group. So from the overview
 *               the ground under every army is lit, not only the nearest twenty men's (the owner, 2026-12-05: "the
 *               lights are no longer rendered after we zoom out a certain amount").
 *
 * Not a ticking component: UVLDayNight ticks them all in one pass (TickAll), and the unit's rig calls Pose.
 * Each game does this for itself from the shared clock: nothing of it is replicated.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLTorch : public UActorComponent
{
	GENERATED_BODY()

public:
	UVLTorch();

	/** Every unit of the world: who needs a light, the draws and stows, the nearest lights. Daylight: 1 day .. 0 night. */
	static void TickAll(UWorld* World, float DeltaSeconds, float Daylight);
	static FString Describe(const UWorld* World);
	/** 0 none, 1 a torch, 2 a belt lantern. */
	static int32 KindFor(const AVLKing* Unit);

	bool IsLit() const { return Flame > 0.02f; }
	bool IsLantern() const { return bLantern; }
	/** 0 put away .. 1 held up (a torch). */
	float GetDrawn() const { return Blend; }
	/** The torch or lantern itself (its flame hangs from it), once made: first person shows it (AVLKing, V). */
	UStaticMeshComponent* GetLampMesh() const { return Mesh; }
	/** 0 out .. 1 burning. */
	float GetFlame() const { return Flame; }
	/** First person (AVLKing, V): the view model's light gives the light of the unit's own torch or lantern (whose lamp
	 *  then stays dark): set up a light as a torch's lamp, then each frame its strength (Share of a torch's or a
	 *  lantern's), warmth and flicker as Step gives one; bPool: the world's, in a wider, softer pool (the first
	 *  person's); else the view model's, as the lamp's own. */
	static void InitTorchLight(UPointLightComponent* Light);
	static void LightInFirstPerson(UPointLightComponent* Light, bool bLanternLight, bool bPool, float Clock, float Seed, float Share);
	/** Where a lantern's light hangs on its bearer's capsule: at the belt, at the left hip (cm). */
	static FVector LanternLightAt() { return FVector(20.f, -22.f, -12.f); }
	/** Sways a torch's flame (FVLFlameSway): stands it upright in the world and leans it away from its motion. Each
	 *  frame, for a flame component whose sprites simulate in local space. */
	static void SwayFlame(USceneComponent* Flame, FVLFlameSway& Sway, float Dt, float Clock, float Seed);

private:
	bool Setup(AVLKing* Unit);
	void Step(AVLKing* Unit, float Dt, float Daylight);
	void Pose(AVLKing* Unit);
	void SetFlameOn(bool bOn);
	void MakeLamp(AVLKing* Unit);      // (made when first allowed a light or a flame: VLTorch.cpp, Setup)
	void MakeFire(AVLKing* Unit);

	bool bSetup = false, bBroken = false, bLantern = false;
	bool bWant = false;         // dark enough (by its own thresholds)
	bool bOut = false;          // what it is doing about it, after its own delay
	bool bGlow = false;         // the head (the glass) wears its lit material
	bool bFlameOn = false;      // the Niagara flame runs
	bool bLightAllowed = false; // among the nearest: its point light may shine
	bool bFlameAllowed = false; // near enough for the flame
	float Delay = 0.f;
	float Blend = 0.f;          // the draw: 0 at the belt .. 1 held up
	float Flame = 0.f;          // 0 out .. 1 burning
	float LightNow = 0.f;       // the point light's share, eased
	float Crowd = 0.f;          // how many other lights stand close by (weighted by how close): TickAll
	float CrowdNow = 0.f;       // ... eased
	float LampHold = 0.f;       // seconds until the light is next told of its flicker (every frame near the camera)
	float Seed = 0.f, Seed2 = 0.f;
	float Swing = 0.f, SwingVel = 0.f;      // the lantern's
	float Clock = 0.f;
	int32 iArmL = -1, iForeL = -1, iBody = -1, iChest = -1;
	FVector Fist = FVector(0.f, 0.f, -22.f);        // the left fist, in the forearm's frame
	FVector LampAt = FVector::ZeroVector;           // the light's place on the capsule (it wanders a little round it)
	FVLFlameSway Sway;                              // the flame's (SwayFlame)
	FVLFlameSway EyesSway;                          // the first-person view model's flame's, while the unit is played so (V)
	TWeakObjectPtr<UNiagaraComponent> EyesFire;     // ... that flame (AVLKing's FirstPerson_Flame), found once
	float EyesLook = 0.f;                           // seconds until it is looked for again

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Lamp;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Fire;
};
