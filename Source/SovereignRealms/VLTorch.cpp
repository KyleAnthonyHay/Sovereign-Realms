#include "VLTorch.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDayNight.h"
#include "VLFirelight.h"
#include "VLFX.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "StaticMeshAttributes.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	TAutoConsoleVariable<int32> CVarTorches(TEXT("vl.Torch"), 1, TEXT("1: troops light torches and archers their belt lanterns in the dark. 0: never. 2: always (a test aid: as if it were night)"));
	// (the owner, 2026-12-05: "the lights are no longer rendered after we zoom out a certain amount ... it makes the entire
	// map look dark unless we zoom in. The same goes for torches"; "in a big crowd only some troops seemed to have torches
	// lit". It was 20 lights within 160 m, which the fires' lights came out of, and 48 flames within 80 m: from the
	// overview, 680 m and more from the ground, not one torch lit it, and a crowd showed 48 flames among hundreds of
	// dim heads. Now 64 lights of their own however far, the rest of the lit torches in merged lights a group
	// (vl.Torch.Groups), a halo on every lit torch and lantern, and 96 flames within 250 m.)
	TAutoConsoleVariable<int32> CVarTorchLights(TEXT("vl.Torch.Lights"), 64, TEXT("how many torches and lanterns, those nearest the camera, light the ground with a point light of their own (no shadows; however far: vl.DN.Set TorchLightFar <cm> limits it); the rest are lit by their group's merged light (vl.Torch.Groups)"));
	TAutoConsoleVariable<int32> CVarTorchGroups(TEXT("vl.Torch.Groups"), 48, TEXT("at most this many merged lights for the lit torches and lanterns beyond the nearest vl.Torch.Lights: one a group standing together (the group's light, as wide as the group), so the ground under a far army is lit too. 0: none (those show flame and glow only)"));
	TAutoConsoleVariable<int32> CVarTorchFlames(TEXT("vl.Torch.Flames"), 96, TEXT("how many torches, those nearest the camera and within TorchFlameFar (250 m), have their Niagara flame; every lit torch has its glowing head and its halo"));

	const float TorchDrawSeconds = 1.2f;

	/**
	 * (perf, 2026-12-03) The look's numbers the torches read every frame, looked up once a frame (TickAll) and not by
	 * name for every torch that is posed or lit: VLDNTune makes a name of its text and finds it in a map each time,
	 * seven times a held torch a frame. Still live: vl.DN.Set shows the frame after.
	 */
	struct FTorchTune
	{
		float LanternLight = 3.6f, TorchLight = 12.f, LanternRadius = 700.f, TorchRadius = 1100.f, Falloff = 2.f;
		float TorchG = 0.32f, TorchB = 0.09f, LanternG = 0.40f, LanternB = 0.13f, Crowd = 0.5f, CrowdDist = 900.f;
		float ArmPitch = 36.f, ArmIn = -4.f, ArmOut = 20.f, Elbow = 52.f, TiltFwd = 10.f, TiltSide = -8.f;
		float InvSq = 1.f, TorchTemp = 0.f, LanternTemp = 0.f, Flicker = 0.2f, Wander = 3.f, HaloSize = 90.f, HaloGlow = 0.3f;
		float SwayMax = 20.f, SwaySpeed = 420.f, SwayHz = 1.5f, SwayDamp = 0.42f, SwayIdle = 2.5f, SwayAccel = 0.06f, SwaySmooth = 0.1f;
		float EyesReach = 1.8f, EyesFalloff = 8.f, EyesSource = 40.f;
		void Read()
		{
			// the flame's sway (FVLFlameSway, the owner, 2026-12-07): leaning away from the way it is carried by at most
			// TorchSwayMax degrees, nearly that at a run (TorchSwaySpeed: the speed in cm/s at which it is three quarters
			// of it), a moment more as it speeds up or stops (TorchSwayAccel s of the change); on a spring of TorchSwayHz
			// damped TorchSwayDamp (under 1: it swings a little past and settles); TorchSwayIdle degrees of breeze
			// standing still; its velocity smoothed over TorchSwaySmooth s, so a stride's bob is not a gust
			SwayMax = FMath::Clamp(VLDNTune(TEXT("TorchSwayMax"), 20.f), 0.f, 25.f);
			SwaySpeed = FMath::Max(VLDNTune(TEXT("TorchSwaySpeed"), 420.f), 1.f);
			SwayHz = FMath::Clamp(VLDNTune(TEXT("TorchSwayHz"), 1.5f), 0.2f, 8.f);
			SwayDamp = FMath::Clamp(VLDNTune(TEXT("TorchSwayDamp"), 0.42f), 0.05f, 2.f);
			SwayIdle = FMath::Clamp(VLDNTune(TEXT("TorchSwayIdle"), 2.5f), 0.f, 10.f);
			SwayAccel = FMath::Clamp(VLDNTune(TEXT("TorchSwayAccel"), 0.06f), 0.f, 0.5f);
			SwaySmooth = FMath::Clamp(VLDNTune(TEXT("TorchSwaySmooth"), 0.1f), 0.f, 1.f);
			// (the owner, 2026-12-04: "the torch light is a bit too much now. Also it should be a warm fire look": it was
			// 11 with the exponent falloff over 15 m, 1 / 0.10 / 0.01, which kept four fifths of its strength out to
			// 5 m and then stopped at an edge: a wide even orange disc, a coloured spotlight, and stone went pink in it.
			// Now a flame's light as photographs and good games show it, VLFirelight.h: the inverse-square falloff
			// (TorchInvSq 1), so it is hot and yellow by the bearer, golden for two or three metres and gone into the
			// night by six; less of it (22 candelas for a torch, 6 for a lantern; TorchRadius and LanternRadius now only
			// clip the faint tail); a flicker of smooth noise, each flame its own (TorchFlicker: 0.2 is about a tenth
			// either way, a fifth at its rare most); a few centimetres of wander (TorchWander); a soft warm dot in the
			// air round each flame (TorchHalo its width in cm, TorchHaloGlow). The amber is 1 / 0.13 / 0.015: this
			// game's grass gives back nearly three times the green it does red, so a black body's own 1900 K came back
			// from it lemon-green; with this amber the lit grass measures red : green 1 : 0.53, what a photograph of
			// torches standing in grass does (1 : 0.54), and stone stays stone, warmed. TorchTemp / LanternTemp > 0
			// still switch a light to a black body's colour at that many kelvin, to compare.)
			InvSq = VLDNTune(TEXT("TorchInvSq"), 1.f);
			TorchTemp = VLDNTune(TEXT("TorchTemp"), 0.f);
			LanternTemp = VLDNTune(TEXT("LanternTemp"), 0.f);
			Flicker = VLDNTune(TEXT("TorchFlicker"), 0.2f);
			Wander = VLDNTune(TEXT("TorchWander"), 3.f);
			HaloSize = VLDNTune(TEXT("TorchHalo"), 90.f);
			HaloGlow = VLDNTune(TEXT("TorchHaloGlow"), 0.3f);
			// (the owner, 2026-12-03: "the light coming from the torches should be more, and have more spread": they were
			// 0.5 and 0.95, over 4.2 m and 6.2 m)
			// (2026-12-03, later: the deeper orange at 5 with the crowd curb "went backwards": one torch looked dimmer than
			// the 2.8 it had been, since most of what the eye takes for brightness was the green in that light, and a
			// dozen together hardly lit the ground. One torch is now a wide orange pool by itself: 11 over 15 m, a gentler
			// falloff; a lantern a clear soft yellow one, 3.8 over 9.5 m)
			// (2026-12-07, the golden hour's colour, below: 12 and 3.6 candelas from 22 and 6. The golden light carries more
			// green, which is most of what the eye and this game's grass take for brightness, so the same pool needs about
			// 0.55 of the strength: measured on lit grass, the pools are as bright as they were, not brighter)
			LanternLight = VLDNTune(TEXT("LanternLight"), 3.6f);
			TorchLight = VLDNTune(TEXT("TorchLight"), 12.f);
			LanternRadius = VLDNTune(TEXT("LanternRadius"), 700.f);
			TorchRadius = VLDNTune(TEXT("TorchRadius"), 1100.f);
			Falloff = VLDNTune(TEXT("TorchFalloff"), 2.f);
			// (first person: the played hero's own light, a wider, softer pool: LightInFirstPerson)
			EyesReach = FMath::Max(VLDNTune(TEXT("TorchEyesReach"), 1.8f), 0.1f);
			EyesFalloff = FMath::Max(VLDNTune(TEXT("TorchEyesFalloff"), 8.f), 0.5f);
			EyesSource = FMath::Max(VLDNTune(TEXT("TorchEyesSource"), 40.f), 0.f);
			// (2026-12-03, the pools: "torch and fire light on grass reads yellow-green". What is seen is the light times
			// the ground: grass gives back about twice the green it does red, so an amber of 1 / 0.29 / 0.05 came back
			// from it yellow-green. The flame's light is now a deeper orange, 1 / 0.17 / 0.02: orange on grass, a
			// red-orange on stone and sand. A lantern's stays the softer yellow.)
			// (later the same day: brighter, 0.17 came back from grass a khaki yellow again, a dozen torches' more so; at
			// 1 / 0.10 / 0.01 one torch's pool and a troop's glow are both orange on grass. A lantern's yellow is a
			// little warmer too, 1 / 0.38 / 0.09 from 1 / 0.47 / 0.16, which was a pale green-white on grass.)
			// (2026-12-04: 1 / 0.13 / 0.015 and 1 / 0.19 / 0.03, at far less strength: see above)
			// (the owner, 2026-12-07: "make the torch fire light be similar to the dawn golden hour light as it relates to
			// the color". The golden hour's sun is 1 / 0.66 / 0.36 (GoldR/G/B, VLDayNight.cpp). That very colour from a
			// torch came back from this game's grass plain bright green, troops and all (lit grass red : green 1 : 3.9): no
			// fire in it. So the flames went from the deep amber toward the sun's gold as far as the grass allows:
			// a torch 1 / 0.32 / 0.09, a lantern nearer the sun's, 1 / 0.40 / 0.13. Stone, paths and the troops now come
			// back golden, not pink-red, as they do under the low sun; grass a warm olive, as it does under the low sun.
			// vl.DN.Set TorchG 0.66 / TorchB 0.36 is the sun's own, to compare.)
			TorchG = VLDNTune(TEXT("TorchG"), 0.32f);
			TorchB = VLDNTune(TEXT("TorchB"), 0.09f);
			LanternG = VLDNTune(TEXT("LanternG"), 0.40f);
			LanternB = VLDNTune(TEXT("LanternB"), 0.13f);
			// ("a dozen torches together brighten the ground a lot": each light is dimmed by how many others stand close
			// by, as (1 + crowd) ^ -Crowd. At 0.5 the lights of n torches standing together add up to about sqrt(n) of
			// one torch's: a troop's glow is clearly brighter and wider than one man's, never darker, and does not
			// flood the ground white. It was 0.85, which left a dozen with hardly more light than one.)
			Crowd = VLDNTune(TEXT("TorchCrowd"), 0.5f);
			CrowdDist = VLDNTune(TEXT("TorchCrowdDist"), 900.f);
			ArmPitch = VLDNTune(TEXT("TorchArmPitch"), 36.f);
			ArmIn = VLDNTune(TEXT("TorchArmIn"), -4.f);
			ArmOut = VLDNTune(TEXT("TorchArmOut"), 20.f);
			Elbow = VLDNTune(TEXT("TorchElbow"), 52.f);
			TiltFwd = VLDNTune(TEXT("TorchTiltFwd"), 10.f);
			TiltSide = VLDNTune(TEXT("TorchTiltSide"), -8.f);
		}
	};
	FTorchTune GTorchTune;

	float TorchSmooth(float X)
	{
		X = FMath::Clamp(X, 0.f, 1.f);
		return X * X * (3.f - 2.f * X);
	}

	float TorchRand(uint32 A, uint32 B)
	{
		uint32 H = A * 73856093u ^ B * 19349663u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return float(H & 0xFFFFFF) / float(0xFFFFFF);
	}

	/** A box of a voxel prop: its corners (cm), its colour, its material slot (0 painted, 1 the part that glows). */
	struct FTorchBox
	{
		FVector3f Min, Max;
		FLinearColor Color;
		int32 Slot;
	};

	UStaticMesh* TorchBuildMesh(const TArray<FTorchBox>& Boxes, UMaterialInterface* Paint, UMaterialInterface* Glow)
	{
		FMeshDescription MD;
		FStaticMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals(), Tangents = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TPolygonGroupAttributesRef<FName> SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
		const FName Names[2] = { TEXT("paint"), TEXT("glow") };
		FPolygonGroupID Groups[2];
		for (int32 s = 0; s < 2; ++s)
		{
			Groups[s] = MD.CreatePolygonGroup();
			SlotNames[Groups[s]] = Names[s];
		}
		for (const FTorchBox& B : Boxes)
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				for (int32 Sign = -1; Sign <= 1; Sign += 2)
				{
					const int32 A = (Axis + 1) % 3, C = (Axis + 2) % 3;
					FVector3f N = FVector3f::ZeroVector, U = FVector3f::ZeroVector;
					N[Axis] = float(Sign);
					U[A] = 1.f;
					FVector3f P[4];
					const float As[4] = { B.Min[A], B.Max[A], B.Max[A], B.Min[A] }, Cs[4] = { B.Min[C], B.Min[C], B.Max[C], B.Max[C] };
					for (int32 k = 0; k < 4; ++k)
					{
						P[k][Axis] = Sign > 0 ? B.Max[Axis] : B.Min[Axis];
						P[k][A] = As[k];
						P[k][C] = Cs[k];
					}
					// (the engine takes a triangle's normal as (P2 - P0) x (P1 - P0): VLShore.cpp)
					static const int32 Fwd[4] = { 0, 1, 2, 3 }, Back[4] = { 0, 3, 2, 1 };
					const int32* Order = FVector3f::DotProduct(FVector3f::CrossProduct(P[2] - P[0], P[1] - P[0]), N) >= 0.f ? Fwd : Back;
					FVertexInstanceID I[4];
					for (int32 k = 0; k < 4; ++k)
					{
						const int32 c = Order[k];
						const FVertexID V = MD.CreateVertex();
						Pos[V] = P[c];
						I[k] = MD.CreateVertexInstance(V);
						Normals[I[k]] = N;
						Tangents[I[k]] = U;
						Signs[I[k]] = 1.f;
						// (the build stores the colour sRGB-encoded and the material reads the stored number as it is: so that
						// the material gets B.Color, what is handed over is its decoded value)
						Colors[I[k]] = FVector4f(FMath::Pow(B.Color.R, 2.2f), FMath::Pow(B.Color.G, 2.2f), FMath::Pow(B.Color.B, 2.2f), 1.f);
						UVs.Set(I[k], 0, FVector2f(P[c][A] / 40.f, P[c][C] / 40.f));
					}
					const FVertexInstanceID T1[3] = { I[0], I[1], I[2] }, T2[3] = { I[0], I[2], I[3] };
					MD.CreateTriangle(Groups[FMath::Clamp(B.Slot, 0, 1)], T1);
					MD.CreateTriangle(Groups[FMath::Clamp(B.Slot, 0, 1)], T2);
				}
			}
		}
		UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
		UMaterialInterface* Mats[2] = { Paint, Glow ? Glow : Paint };
		for (int32 s = 0; s < 2; ++s)
		{
			FStaticMaterial& Mat = Mesh->GetStaticMaterials().Add_GetRef(FStaticMaterial(Mats[s], Names[s]));
			Mat.UVChannelData = FMeshUVChannelInfo(1.f);        // (a mesh built at run time: VLShore.cpp)
		}
		UStaticMesh::FBuildMeshDescriptionsParams Build;
		Build.bFastBuild = true;
		Build.bBuildSimpleCollision = false;
		Build.bCommitMeshDescription = false;
		if (!Mesh->BuildFromMeshDescriptions({ &MD }, Build))
		{
			return nullptr;
		}
		return Mesh;
	}

	/** What all torches and lanterns share: the two meshes (built once, from boxes), their materials, the flame. */
	struct FTorchShared
	{
		TStrongObjectPtr<UStaticMesh> Torch, Lantern;
		TStrongObjectPtr<UMaterialInterface> Paint, Glow;
		TStrongObjectPtr<UMaterialInstanceDynamic> GlowMID;
		TStrongObjectPtr<UNiagaraSystem> Flame;
		bool bBuilt = false;

		void Build()
		{
			if (bBuilt)
			{
				return;
			}
			bBuilt = true;
			Paint.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/Materials/MI_King_paint.MI_King_paint")));
			Glow.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/daynight/MI_DN_Ember.MI_DN_Ember")));
			if (!Glow)
			{
				Glow.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/Materials/MI_King_glow.MI_King_glow")));
			}
			if (Glow)
			{
				// (the ember's glow, a number of the look: a warm coal, not a white lamp)
				GlowMID.Reset(UMaterialInstanceDynamic::Create(Glow.Get(), GetTransientPackage()));
				GlowMID->SetScalarParameterValue(TEXT("Emissive"), VLDNTune(TEXT("EmberGlow"), 0.7f));
				Glow.Reset(GlowMID.Get());
			}
			Flame.Reset(LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/FX/daynight/NS_TorchFlame.NS_TorchFlame")));
			const FLinearColor Wood(0.30f, 0.18f, 0.09f), WoodDark(0.20f, 0.12f, 0.06f), Wrap(0.10f, 0.085f, 0.075f), Coal(0.07f, 0.05f, 0.04f), Fire(1.f, 0.34f, 0.04f);
			const FLinearColor Gold(0.95f, 0.68f, 0.16f), Leather(0.26f, 0.15f, 0.08f), Glass(1.f, 0.36f, 0.04f);
			// the torch, along +Z, the fist's middle at the origin: a shaft, a wrap, a head of pitch, the burning top
			TArray<FTorchBox> T;
			T.Add({ FVector3f(-2.5f, -2.5f, -12.5f), FVector3f(2.5f, 2.5f, 5.f), WoodDark, 0 });
			T.Add({ FVector3f(-2.5f, -2.5f, 5.f), FVector3f(2.5f, 2.5f, 30.f), Wood, 0 });
			T.Add({ FVector3f(-3.75f, -3.75f, 30.f), FVector3f(3.75f, 3.75f, 35.f), Wrap, 0 });
			T.Add({ FVector3f(-5.f, -5.f, 35.f), FVector3f(5.f, 5.f, 45.f), Coal, 0 });
			T.Add({ FVector3f(-3.75f, -3.75f, 45.f), FVector3f(3.75f, 3.75f, 48.75f), Fire, 1 });
			T.Add({ FVector3f(-1.25f, -1.25f, 48.75f), FVector3f(1.25f, 1.25f, 51.25f), Fire, 1 });
			Torch.Reset(TorchBuildMesh(T, Paint.Get(), Glow.Get()));
			// the lantern, hanging down -Z from the belt at the origin: a strap, a ring, a cap, the glass between four
			// posts, a foot (the owner's reference: References, archer_lantern_ref)
			TArray<FTorchBox> L;
			L.Add({ FVector3f(-1.25f, -1.25f, -6.25f), FVector3f(1.25f, 1.25f, 1.25f), Leather, 0 });
			L.Add({ FVector3f(-2.5f, -1.25f, -10.f), FVector3f(2.5f, 1.25f, -6.25f), Gold, 0 });
			L.Add({ FVector3f(-5.f, -5.f, -12.5f), FVector3f(5.f, 5.f, -10.f), Gold, 0 });
			for (int32 k = 0; k < 4; ++k)
			{
				const float X = (k & 1) ? 3.75f : -5.f, Y = (k & 2) ? 3.75f : -5.f;
				L.Add({ FVector3f(X, Y, -22.5f), FVector3f(X + 1.25f, Y + 1.25f, -12.5f), WoodDark, 0 });
			}
			L.Add({ FVector3f(-3.75f, -3.75f, -22.5f), FVector3f(3.75f, 3.75f, -12.5f), Glass, 1 });
			L.Add({ FVector3f(-5.f, -5.f, -25.f), FVector3f(5.f, 5.f, -22.5f), Gold, 0 });
			Lantern.Reset(TorchBuildMesh(L, Paint.Get(), Glow.Get()));
		}
	};

	FTorchShared& TorchShared()
	{
		static FTorchShared Shared;
		return Shared;
	}

	// TickAll's own state (one game world at a time)
	TWeakObjectPtr<UWorld> GTorchWorld;
	float GTorchSort = 0.f;
	FVLFireHalos GTorchHalos;
	FString GTorchDebug;        // (vl.Torches: the last light stepped, as the engine has it; written only once it has been asked for)
	bool bGTorchDebug = false;
	int32 GTorchCount[6] = { 0, 0, 0, 0, 0, 0 };    // torches out, lanterns lit, lights on, flames on, components, group lights

	/**
	 * (2026-12-05, the frame rate at night) What a light costs is not its shining, it is being CHANGED: every change of a
	 * light's place, strength or colour is an update of the light in the renderer's scene, about 50 microseconds of the
	 * render thread each (measured on the Valley's Test World at night, 64 torch lights and 40 group lights, each moved
	 * and re-coloured every frame: 5.4 ms of a 17 ms render thread, the largest single thing in it). So a light is
	 * moved only once it is off by more than the eye can see from where the camera stands (TorchMoveShare of its
	 * distance, 6 cm at least and 3 m at most), and its flicker is passed on every frame only near the camera
	 * (TorchFlickerNear, 80 m), a dozen times a second further off, where it looks the same.
	 */
	FVector GTorchEye = FVector::ZeroVector;
	float GTorchMoveShare = 0.003f, GTorchFlickerNearSq = 8000.f * 8000.f;

	float TorchMoveSlack(const FVector& At)
	{
		return FMath::Clamp(float(FVector::Dist(GTorchEye, At)) * GTorchMoveShare, 6.f, 300.f);
	}

	/** Seconds until a light at that place is next told of its flicker: 0 near the camera (every frame). */
	float TorchFlickerHold(const FVector& At, float Seed)
	{
		return FVector::DistSquared(GTorchEye, At) < GTorchFlickerNearSq ? 0.f : 0.07f + 0.03f * Seed;
	}

	/**
	 * (2026-12-05) A group's light: the lit torches and lanterns beyond the nearest vl.Torch.Lights, standing together,
	 * lit by one point light instead of one each, so that the ground under a far army is lit as well as under the near
	 * one without a light a man. As much light as its members' own would give together (each dimmed by the crowd as
	 * a near one is: n torches about sqrt(n) of one), hung over the group's middle a little higher the wider it stands
	 * (the pool as wide as the group, its middle as bright as the torches' would be), reaching past its edge. Matched
	 * to the groups of the last pass by place, so a group's light glides and eases, never jumps or pops.
	 */
	struct FTorchGroup
	{
		TWeakObjectPtr<UPointLightComponent> Lamp;
		FVector At = FVector::ZeroVector, Want = FVector::ZeroVector;
		float Strength = 0.f, WantStrength = 0.f;
		float Radius = 0.f, WantRadius = 0.f;
		float Lantern = 0.f;        // the share of lanterns in it: their yellower light
		float Seed = 0.f;
		float Hold = 0.f;           // seconds until it is next told of its flicker
		bool bMatched = false;
	};
	TArray<FTorchGroup> GTorchGroups;
	TWeakObjectPtr<AActor> GTorchGroupHolder;
	TArray<TWeakObjectPtr<UPointLightComponent>> GTorchGroupFree;

	UPointLightComponent* TorchGroupLamp(UWorld* World)
	{
		while (GTorchGroupFree.Num() > 0)
		{
			if (UPointLightComponent* Lamp = GTorchGroupFree.Pop(EAllowShrinking::No).Get())
			{
				return Lamp;
			}
		}
		AActor* Holder = GTorchGroupHolder.Get();
		if (!Holder)
		{
			FActorSpawnParameters Spawn;
			Spawn.ObjectFlags = RF_Transient;
			Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
			if (!Holder)
			{
				return nullptr;
			}
			USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
			Root->SetMobility(EComponentMobility::Movable);
			Holder->SetRootComponent(Root);
			Root->RegisterComponent();
			GTorchGroupHolder = Holder;
		}
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(Holder);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(Holder->GetRootComponent());
		Lamp->SetUsingAbsoluteLocation(true);
		VLFireLampInit(Lamp, 60.f);
		Lamp->SetVisibility(false);
		Lamp->RegisterComponent();
		return Lamp;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdTorches(TEXT("vl.Torches"), TEXT("vl.Torches: how many torches are out, lanterns lit, lights and flames on"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s"), *UVLTorch::Describe(World));
		}));
}

UVLTorch::UVLTorch()
{
	PrimaryComponentTick.bCanEverTick = false;
}

int32 UVLTorch::KindFor(const AVLKing* Unit)
{
	if (!Unit)
	{
		return 0;
	}
	switch (Unit->KindId())
	{
	case EVLUnitKind::Archer:
	case EVLUnitKind::Jonathan:
		return 2;
	case EVLUnitKind::Spy:          // (its own lantern on its back: VLSpy.h)
	case EVLUnitKind::Catapult:
		return 0;
	default:
		return 1;
	}
}

FString UVLTorch::Describe(const UWorld* World)
{
	bGTorchDebug = true;
	return FString::Printf(TEXT("torches out %d, lanterns lit %d, their own lights on %d (of %d at most), group lights %d (of %d at most), flames %d, units with one %d"),
		GTorchCount[0], GTorchCount[1], GTorchCount[2], CVarTorchLights.GetValueOnGameThread(), GTorchCount[5], CVarTorchGroups.GetValueOnGameThread(),
		GTorchCount[3], GTorchCount[4]) + TEXT(" | ") + GTorchDebug;
}

bool UVLTorch::Setup(AVLKing* Unit)
{
	if (bBroken)
	{
		return false;
	}
	if (bSetup)
	{
		return true;
	}
	FTorchShared& Shared = TorchShared();
	Shared.Build();
	bLantern = KindFor(Unit) == 2;
	iArmL = Unit->RigFind(TEXT("ArmL"));
	iForeL = Unit->RigFind(TEXT("ForeL"));
	iBody = Unit->RigFind(TEXT("Body"));
	iChest = Unit->RigFind(TEXT("Chest"));
	USceneComponent* Parent = bLantern ? Unit->GetJoint(TEXT("Body")) : Unit->GetJoint(TEXT("ForeL"));
	UStaticMesh* Shape = bLantern ? Shared.Lantern.Get() : Shared.Torch.Get();
	if (!Parent || !Shape || (bLantern ? iBody < 0 : (iArmL < 0 || iForeL < 0)))
	{
		bBroken = true;
		return false;
	}
	if (const USceneComponent* HandR = Unit->GetJoint(TEXT("HandR")))
	{
		// the left fist: the right wrist's place in its forearm, mirrored, and a fist's half below it
		const FVector R = HandR->GetRelativeLocation();
		Fist = FVector(R.X, -R.Y, R.Z) + R.GetSafeNormal() * 4.f;
	}
	Seed = TorchRand(Unit->GetUniqueID(), 11);
	Seed2 = TorchRand(Unit->GetUniqueID(), 12);
	Mesh = NewObject<UStaticMeshComponent>(Unit);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetupAttachment(Parent);
	Mesh->SetStaticMesh(Shape);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->bAffectDistanceFieldLighting = false;
	Mesh->bAffectDynamicIndirectLighting = false;
	Mesh->SetCastShadow(bLantern);
	Mesh->SetMaterial(1, Shared.Paint.Get());         // (unlit until it burns)
	if (bLantern)
	{
		Mesh->SetRelativeLocation(FVector(VLDNTune(TEXT("LanternX"), 8.f), VLDNTune(TEXT("LanternY"), -19.f), VLDNTune(TEXT("LanternZ"), 5.f)));
	}
	else
	{
		Mesh->SetRelativeLocation(Fist);
		Mesh->SetVisibility(false);
	}
	Mesh->RegisterComponent();
	// (perf, 2026-12-03) the point light and the Niagara flame are made when the torch is first among those allowed
	// one (MakeLamp, MakeFire: the nearest 20 and 48 to the camera), not for every unit that carries a torch: 450
	// equipped units had 450 lights and 300-odd flame components, registered, attached and moved with them, for the
	// 20 and 48 that showed
	bSetup = true;
	Unit->AddRigPoser(this, [this](AVLKing* Posed)
	{
		if (bSetup && !bBroken)
		{
			Pose(Posed);
		}
	});
	return true;
}

void UVLTorch::MakeLamp(AVLKing* Unit)
{
	if (Lamp || !Unit)
	{
		return;
	}
	// the light: hung from the capsule, not from the figure, so it is where the unit is even while the figure is not
	// posed (out of view, its pool of light may still be in it)
	Lamp = NewObject<UPointLightComponent>(Unit);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetupAttachment(Unit->GetCapsuleComponent());
	// (its place is its own, set by Step when the unit has moved far enough to see: hung on the capsule it was moved,
	// and the renderer's light with it, on every frame of every step)
	Lamp->SetUsingAbsoluteLocation(true);
	LampAt = bLantern ? LanternLightAt() : FVector(38.f, -26.f, 70.f);
	Lamp->SetWorldLocation(Unit->GetCapsuleComponent()->GetComponentTransform().TransformPosition(LampAt));
	VLFireLampInit(Lamp, bLantern ? 8.f : 14.f);
	VLFireLampLook(Lamp, GTorchTune.InvSq > 0.5f, bLantern ? GTorchTune.LanternTemp : GTorchTune.TorchTemp,
		bLantern ? FLinearColor(1.f, GTorchTune.LanternG, GTorchTune.LanternB) : FLinearColor(1.f, GTorchTune.TorchG, GTorchTune.TorchB));
	Lamp->SetLightFalloffExponent(GTorchTune.Falloff);
	Lamp->SetAttenuationRadius(bLantern ? GTorchTune.LanternRadius : GTorchTune.TorchRadius);
	Lamp->SetVisibility(false);
	Lamp->RegisterComponent();
}

void UVLTorch::MakeFire(AVLKing* Unit)
{
	FTorchShared& Shared = TorchShared();
	if (Fire || bLantern || !Shared.Flame || !Mesh || !Unit)
	{
		return;
	}
	Fire = NewObject<UNiagaraComponent>(Unit);
	Fire->SetupAttachment(Mesh);
	Fire->SetRelativeLocation(FVector(0.f, 0.f, 60.f));        // (the flame's sprites stand on the head: their feet are a little under their middle)
	// (it stands upright in the world, not along the torch, and leans as SwayFlame says: its own turn, not the hand's)
	Fire->SetUsingAbsoluteRotation(true);
	Fire->SetRelativeRotation(FQuat::Identity);
	Fire->SetAutoActivate(false);
	Fire->SetAsset(Shared.Flame.Get());
	Fire->SetCastShadow(false);
	Fire->RegisterComponent();
}

void UVLTorch::SetFlameOn(bool bOn)
{
	if (bOn == bFlameOn)
	{
		return;
	}
	bFlameOn = bOn;
	if (Fire)
	{
		if (bOn)
		{
			// (lit afresh: upright, its sway starting from where it is now)
			Sway = FVLFlameSway();
			Fire->Activate(false);
		}
		else
		{
			Fire->Deactivate();
		}
	}
}

void UVLTorch::Step(AVLKing* Unit, float Dt, float Daylight)
{
	Clock += Dt;
	const bool bAlive = Unit->IsAlive();
	// ---- dark enough? Its own thresholds, and its own wait before it acts
	const int32 Mode = CVarTorches.GetValueOnGameThread();
	const float OnAt = 0.30f + 0.12f * Seed, OffAt = OnAt + 0.22f;
	const bool bDark = Mode == 2 ? true : (Mode == 0 ? false : (bWant ? Daylight < OffAt : Daylight < OnAt));
	if (bDark != bWant)
	{
		bWant = bDark;
		Delay = 0.4f + 3.f * Seed2;
	}
	if (bOut != bWant)
	{
		Delay -= Dt;
		if (Delay <= 0.f)
		{
			bOut = bWant;
		}
	}
	const bool bUp = bOut && bAlive;
	if (bLantern)
	{
		// the lantern: lit and put out in half a second
		Blend = bUp ? 1.f : 0.f;
		Flame = FMath::Clamp(Flame + (bUp ? Dt : -Dt) / 0.5f, 0.f, 1.f);
	}
	else
	{
		// the torch: out and up, then it catches; put out, then down and away
		if (bUp)
		{
			Blend = FMath::Min(1.f, Blend + Dt / TorchDrawSeconds);
			if (Blend > 0.8f)
			{
				Flame = FMath::Min(1.f, Flame + Dt / 0.35f);
			}
		}
		else
		{
			Flame = FMath::Max(0.f, Flame - Dt / (bAlive ? 0.25f : 0.05f));
			if (Flame <= 0.3f)
			{
				Blend = FMath::Max(0.f, Blend - Dt / (bAlive ? TorchDrawSeconds : 0.2f));
			}
		}
		const bool bShow = Blend > 0.3f;
		if (Mesh && Mesh->IsVisible() != bShow)
		{
			Mesh->SetVisibility(bShow, true);
		}
	}
	// (it is part of the figure for the silhouette too: it writes the unit's custom depth and stencil as the body does,
	// else a torch held in front of the unit would count as something the unit stands behind)
	if (const UStaticMeshComponent* Body = Mesh ? Unit->RigMesh(iBody >= 0 ? iBody : iChest) : nullptr)
	{
		if (Mesh->bRenderCustomDepth != Body->bRenderCustomDepth)
		{
			Mesh->SetRenderCustomDepth(Body->bRenderCustomDepth);
		}
		if (Mesh->CustomDepthStencilValue != Body->CustomDepthStencilValue)
		{
			Mesh->SetCustomDepthStencilValue(Body->CustomDepthStencilValue);
		}
	}
	// ---- the glow, the flame, the light
	const bool bHidden = Unit->IsHidden();
	const bool bGlowNow = Flame > 0.25f;
	if (bGlowNow != bGlow && Mesh)
	{
		bGlow = bGlowNow;
		FTorchShared& Shared = TorchShared();
		Mesh->SetMaterial(1, bGlowNow && Shared.Glow ? Shared.Glow.Get() : Shared.Paint.Get());
	}
	const bool bFlameNow = Flame > 0.3f && bFlameAllowed && !bHidden;
	if (bFlameNow && !Fire)
	{
		MakeFire(Unit);
	}
	SetFlameOn(bFlameNow);
	// (the unit played in first person, V: its view model gives its torch's or lantern's light instead: LightInFirstPerson)
	const bool bEyes = Unit->IsFirstPersonView() && Unit->IsLocallyControlled();
	const float WantLight = bLightAllowed && !bHidden && !bEyes ? Flame : 0.f;
	if (WantLight > 0.f && !Lamp)
	{
		MakeLamp(Unit);
	}
	LightNow = FMath::FInterpConstantTo(LightNow, WantLight, Dt, 1.f / 0.45f);
	if (Lamp)
	{
		const bool bOn = LightNow > 0.01f;
		const bool bWasOn = Lamp->IsVisible();
		if (bWasOn != bOn)
		{
			Lamp->SetVisibility(bOn);
		}
		// (lights standing together share the ground: each is dimmer the more of them there are round it)
		CrowdNow = FMath::FInterpTo(CrowdNow, Crowd, Dt, 2.5f);
		// where it should be: on the unit (a torch's shifts a few centimetres with the flame), moved there once it shows
		const FVector Where = Unit->GetCapsuleComponent()->GetComponentTransform().TransformPosition(
			!bLantern && GTorchTune.Wander > 0.f ? LampAt + VLFireWander(Clock, Seed2) * GTorchTune.Wander : LampAt);
		if (bOn && (bOn != bWasOn || FVector::DistSquared(Where, Lamp->GetComponentLocation()) > FMath::Square(TorchMoveSlack(Where))))
		{
			Lamp->SetWorldLocation(Where);
		}
		LampHold -= Dt;
		// (while it comes on or goes out, every frame: the fade must not step)
		if (bOn && (LampHold <= 0.f || bOn != bWasOn || LightNow != WantLight))
		{
			LampHold = TorchFlickerHold(Where, Seed);
			// a torch's light wavers as a flame does (VLFireFlicker: smooth noise, each torch its own); a lantern's,
			// behind its horn, a third as much
			const float Flick = VLFireFlicker(Clock, Seed);
			const float F = 1.f + GTorchTune.Flicker * (bLantern ? 0.35f : 1.f) * Flick;
			// (a lantern's small pool is curbed far less: five archers' lanterns together are still a soft light)
			const float Share = FMath::Pow(1.f + CrowdNow, -GTorchTune.Crowd * (bLantern ? 0.3f : 1.f));
			Lamp->SetIntensity((bLantern ? GTorchTune.LanternLight : GTorchTune.TorchLight) * LightNow * F * Share);
			// (the reach and the falloff are live too: vl.DN.Set TorchRadius | LanternRadius | TorchFalloff)
			const float Reach = bLantern ? GTorchTune.LanternRadius : GTorchTune.TorchRadius;
			if (Lamp->AttenuationRadius != Reach)
			{
				Lamp->SetAttenuationRadius(Reach);
			}
			if (Lamp->LightFalloffExponent != GTorchTune.Falloff)
			{
				Lamp->SetLightFalloffExponent(GTorchTune.Falloff);
			}
			// (as the flame dips its light goes a little redder, a lantern's a third as much)
			const float Warm = (bLantern ? 0.35f : 1.f) * Flick;
			const float Kelvin = bLantern ? GTorchTune.LanternTemp : GTorchTune.TorchTemp;
			VLFireLampLook(Lamp, GTorchTune.InvSq > 0.5f, Kelvin > 0.f ? Kelvin + 120.f * Warm : 0.f,
				VLFireColor(bLantern ? GTorchTune.LanternG : GTorchTune.TorchG, bLantern ? GTorchTune.LanternB : GTorchTune.TorchB, Warm));
			if (bGTorchDebug)
			{
				GTorchDebug = FString::Printf(TEXT("%s lamp: intensity %.2f, inverse-square %d, units %d, temperature %d %.0f K, colour %s, radius %.0f, visible %d"), bLantern ? TEXT("lantern") : TEXT("torch"),
					Lamp->Intensity, int32(Lamp->bUseInverseSquaredFalloff), int32(Lamp->IntensityUnits), int32(Lamp->bUseTemperature), Lamp->Temperature, *Lamp->GetLightColor().ToString(), Lamp->AttenuationRadius, int32(Lamp->IsVisible()));
			}
		}
	}
	// (the lantern's swing: a pendulum the stride pushes)
	if (bLantern)
	{
		const float Speed = float(Unit->GetVelocity().Size2D());
		const float Push = FMath::Sin(Clock * 9.f + Seed * 6.f) * FMath::Clamp(Speed / 500.f, 0.f, 1.f) * 260.f;
		SwingVel += (Push - Swing * 60.f - SwingVel * 5.f) * Dt;
		Swing = FMath::Clamp(Swing + SwingVel * Dt, -22.f, 22.f);
	}
}

void UVLTorch::Pose(AVLKing* Unit)
{
	if (!Mesh)
	{
		return;
	}
	if (bLantern)
	{
		// it hangs straight down whatever the hips do, and swings fore and aft
		const FQuat BodyQ = Unit->RigWorldRot(iBody);
		const FQuat Hang = FRotator(Swing, Unit->GetActorRotation().Yaw, Swing * 0.3f).Quaternion();
		Mesh->SetRelativeRotation_Direct((BodyQ.Inverse() * Hang).Rotator());
		return;
	}
	if (Blend <= 0.f)
	{
		return;
	}
	// ---- the torch. Drawn as the sword is: the hand goes to the belt at the left hip (0 .. 0.35), closes on the torch
	// there (0.3 .. 0.42), brings it round in front and up (0.4 .. 0.9), and holds it. Stowing is the same backwards.
	const float B = Blend;
	const float Take = TorchSmooth(B / 0.28f);                   // the arm leaves the gait for the reach
	const float Lift = TorchSmooth((B - 0.4f) / 0.5f);           // from the hip to the hold
	const float Run = FMath::Clamp(float(Unit->GetVelocity().Size2D()) / FMath::Max(Unit->RunSpeed, 1.f), 0.f, 1.f);
	const float Bob = FMath::Sin(Clock * 7.f + Seed * 6.f) * 3.f * Run + FMath::Sin(Clock * 1.7f + Seed * 6.f) * 1.5f;
	// (pitch: the arm forward +; yaw: across the body +; roll: away from the body +. AVLKing::PoseFigure)
	const FQuat HipArm = FRotator(-34.f, -6.f, 16.f).Quaternion();
	const FQuat HoldArm = FRotator(GTorchTune.ArmPitch - 8.f * Run + Bob, GTorchTune.ArmIn, GTorchTune.ArmOut).Quaternion();
	const float HipElbow = 52.f, HoldElbow = GTorchTune.Elbow;
	// (on the way up the elbow leads: the hand comes round the side, not through the thigh)
	const float Round = FMath::Sin(Lift * PI);
	const FQuat ArmQ = FQuat::Slerp(HipArm, HoldArm, Lift) * FRotator(0.f, 0.f, 14.f * Round).Quaternion();
	const float Elbow = FMath::Lerp(HipElbow, HoldElbow, Lift) + 18.f * Round;
	Unit->RigSetRelRot(iArmL, FQuat::Slerp(Unit->RigRelRot(iArmL), ArmQ, Take));
	Unit->RigSetRelRot(iForeL, FQuat::Slerp(Unit->RigRelRot(iForeL), FRotator(Elbow, 0.f, 0.f).Quaternion(), Take));
	// the torch in the fist: at the belt it lies along the thigh, head down and back; held, it stands up, leaning a
	// little forward and out
	const FQuat ForeQ = Unit->RigWorldRot(iForeL);
	const FQuat Yaw = FRotator(0.f, Unit->GetActorRotation().Yaw, 0.f).Quaternion();
	const FQuat AtBelt = Yaw * FRotator(155.f, 0.f, 0.f).Quaternion();
	const FQuat Held = Yaw * FRotator(GTorchTune.TiltFwd + 6.f * Run, 0.f, GTorchTune.TiltSide).Quaternion();
	const FQuat Want = FQuat::Slerp(AtBelt, Held, TorchSmooth((B - 0.42f) / 0.4f));
	Mesh->SetRelativeRotation_Direct((ForeQ.Inverse() * Want).Rotator());
	// (it comes out of the belt: it grows from the fist over the moment the hand closes)
	const float Grown = TorchSmooth((B - 0.3f) / 0.12f);
	Mesh->SetRelativeScale3D_Direct(FVector(FMath::Max(Grown, 0.01f)));
}

void UVLTorch::TickAll(UWorld* World, float DeltaSeconds, float Daylight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Torches);
	CSV_SCOPED_TIMING_STAT(VL, Torches);
	UVLBattle* Battle = UVLBattle::Get(World);
	if (!World || !Battle)
	{
		return;
	}
	if (GTorchWorld.Get() != World)
	{
		GTorchWorld = World;
		GTorchSort = 0.f;
		GTorchGroups.Reset();
		GTorchGroupFree.Reset();
		GTorchGroupHolder = nullptr;
	}
	GTorchTune.Read();
	const int32 Mode = CVarTorches.GetValueOnGameThread();
	// (by day nobody without one is given one: the pass costs a look at each unit's pointer)
	const bool bDarkish = Mode == 2 || (Mode == 1 && Daylight < 0.45f);
	const TArray<AVLKing*>& Units = Battle->AllUnits();
	struct FLit
	{
		UVLTorch* Torch;
		float DistSq;
		float ScoreSq;      // view- & gaze-weighted sort key (behind camera penalized, crosshair center boosted)
		bool bInView;
	};
	TArray<FLit, TInlineAllocator<256>> Lit;
	GTorchSort -= DeltaSeconds;
	const bool bSort = GTorchSort <= 0.f;
	const APlayerController* PC = VLNet::LocalController(World);
	if (!PC) { PC = World->GetFirstPlayerController(); }
	const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
	const FVector Eye = Cam ? Cam->GetCameraLocation() : FVector::ZeroVector;
	const FVector Fwd = Cam ? Cam->GetCameraRotation().Vector() : FVector::ForwardVector;
	const float FovDeg = Cam ? Cam->GetFOVAngle() : 90.f;
	const AVLKing* PlayedHero = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	const bool bFirstPerson = PlayedHero && PlayedHero->IsFirstPersonView();
	// FOV-aware halo scaling:
	// - HaloAngle (0.0016 rad) was tuned for 30 deg OverviewFOV (tan(15 deg) = 0.268); narrower lenses (Spyglass ~15 deg)
	//   scale the angular floor down proportionally so halos stay crisp dots instead of ballooning on screen.
	// - When zoomed in first person (bow ~40 deg, spyglass ~15 deg), tighten world halo radius (90 cm -> 50..60 cm)
	//   so densely packed marching soldiers don't merge 40 overlapping additive halos into a blinding white cloud.
	const float TanHalfHFov = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDeg, 5.f, 140.f) * 0.5f));
	const float HaloAngleScale = FMath::Clamp(TanHalfHFov / 0.26795f, 0.15f, 1.f);
	const float ZoomHaloTighten = bFirstPerson ? FMath::Lerp(1.f, 0.52f, FMath::Clamp((55.f - FovDeg) / 40.f, 0.f, 1.f)) : 1.f;
	const float ZoomReachScale = bFirstPerson ? FMath::Clamp(70.f / FMath::Max(FovDeg, 8.f), 1.f, 3.0f) : 1.f;
	const float ViewCosLimit = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(FovDeg * 0.65f + 12.f, 20.f, 82.f)));
	GTorchEye = Eye;
	GTorchMoveShare = FMath::Max(VLDNTune(TEXT("TorchMoveShare"), 0.003f), 0.f);
	GTorchFlickerNearSq = FMath::Square(VLDNTune(TEXT("TorchFlickerNear"), 8000.f) * ZoomReachScale);
	int32 Out = 0, Lanterns = 0, Comps = 0;
	TArray<FVector4f, TInlineAllocator<256>> Halos;
	const float HaloAngle = VLDNTune(TEXT("TorchHaloAngle"), 0.0016f) * HaloAngleScale;
	for (AVLKing* Unit : Units)
	{
		if (!IsValid(Unit))
		{
			continue;
		}
		UVLTorch* T = Unit->TorchComp;
		if (!T)
		{
			const int32 Kind = KindFor(Unit);
			// (a lantern is part of her outfit: worn from the start. A torch: made when first wanted)
			if (Kind == 0 || !Unit->IsAlive() || (Kind == 1 && !bDarkish) || !Unit->HasActorBegunPlay() || Unit->RigFind(TEXT("Body")) < 0)
			{
				continue;
			}
			T = NewObject<UVLTorch>(Unit);
			T->RegisterComponent();
			Unit->TorchComp = T;
		}
		if (!T->Setup(Unit))
		{
			continue;
		}
		++Comps;
		T->Step(Unit, DeltaSeconds, Daylight);
		// the flame sways (FVLFlameSway): the torch's own, and the one in the first-person view model while the unit is
		// played so (AVLKing's FirstPerson_Flame, made with the view model: found once, looked for twice a second till then)
		if (T->Fire && T->bFlameOn)
		{
			SwayFlame(T->Fire, T->Sway, DeltaSeconds, T->Clock, T->Seed);
		}
		if (!T->bLantern && Unit->IsFirstPersonView() && Unit->IsLocallyControlled())
		{
			if (!T->EyesFire.IsValid() && (T->EyesLook -= DeltaSeconds) <= 0.f)
			{
				T->EyesLook = 0.5f;
				static const FName EyesName(TEXT("FirstPerson_Flame"));
				TInlineComponentArray<UNiagaraComponent*> Fires(Unit);
				for (UNiagaraComponent* C : Fires)
				{
					if (C && C->GetFName() == EyesName)
					{
						T->EyesFire = C;
						T->EyesSway = FVLFlameSway();
						break;
					}
				}
			}
			UNiagaraComponent* Eyes = T->EyesFire.Get();
			if (Eyes && Eyes->IsActive())
			{
				SwayFlame(Eyes, T->EyesSway, DeltaSeconds, T->Clock, T->Seed2);
			}
			else
			{
				T->EyesSway.bHas = false;       // (out: its motion is measured afresh when it burns again)
			}
		}
		else
		{
			T->EyesSway.bHas = false;
		}
		// the glow in the air round each flame: every lit torch and lantern that shows, near or far (2026-12-05: it was
		// only the torches with a Niagara flame, the nearest 48 within 80 m, and the lanterns with a light: in a big crowd
		// only some troops seemed to have their torch lit). Not the one of the unit played in first person here (the owner,
		// 2026-12-08: no flame of his own in his view; his figure, its Niagara flame with it, is hidden from his eyes:
		// AVLKing::ShowOwnBody); its light still shines (LightInFirstPerson), and every other game still shows his
		const bool bOwnEyes = Unit->IsFirstPersonView() && Unit->IsLocallyControlled();
		if (T->Mesh && T->Flame > 0.3f && !Unit->IsHidden() && !bOwnEyes && GTorchTune.HaloSize > 0.f)
		{
			const FVector At = T->Mesh->GetComponentTransform().TransformPosition(T->bLantern ? FVector(0.f, 0.f, -17.f) : FVector(0.f, 0.f, 56.f));
			const float Breath = 1.f + 0.5f * GTorchTune.Flicker * VLFireFlicker(T->Clock, T->Seed);
			// (far off, no smaller on the screen than about TorchHaloAngle radians: from the overview each torch is a warm
			// dot of a few pixels, not a speck. It used to be faded to half its size beyond 25 m, so that a troop's dots
			// would not run together into a string of beads; the owner wants them seen)
			const float Size = GTorchTune.HaloSize * (T->bLantern ? 0.6f : 1.f) * ZoomHaloTighten;
			const float Shown = FMath::Max(Size, float(FVector::Dist(Eye, At)) * HaloAngle);
			Halos.Add(FVector4f(float(At.X), float(At.Y), float(At.Z), Shown * T->Flame * Breath));
		}
		if (T->Flame > 0.f || T->bOut)
		{
			++(T->bLantern ? Lanterns : Out);
			if (bSort)
			{
				if (Unit->IsHidden())
				{
					Lit.Add({ T, 1.e18f, 1.e18f, false });
				}
				else
				{
					const FVector To = Unit->GetActorLocation() - Eye;
					const float DistSq = float(To.SizeSquared());
					const float Dist = FMath::Sqrt(FMath::Max(DistSq, 1.f));
					const float Dot = float(FVector::DotProduct(To, Fwd)) / Dist;
					const bool bInView = Dist < 1500.f || Dot >= ViewCosLimit;
					// Bias light & flame budget toward torches in view and near the gaze center; deprioritize behind camera.
					float WeightSq = 1.f;
					if (!bInView)
					{
						WeightSq = 16.f;
					}
					else if (Dot > 0.85f)
					{
						WeightSq = 0.25f / FMath::Square(ZoomReachScale);
					}
					Lit.Add({ T, DistSq, DistSq * WeightSq, bInView });
				}
			}
		}
		else if (bSort)
		{
			T->bLightAllowed = T->bFlameAllowed = false;
		}
	}
	GTorchHalos.Frame(World, Halos, FLinearColor(1.f, VLDNTune(TEXT("TorchHaloG"), 0.62f), VLDNTune(TEXT("TorchHaloB"), 0.30f)), GTorchTune.HaloGlow);
	GTorchCount[0] = Out;
	GTorchCount[1] = Lanterns;
	GTorchCount[4] = Comps;
	if (bSort)
	{
		// five times a second: torches in view / near gaze center get priority for point lights and Niagara flames
		GTorchSort = 0.2f;
		Lit.Sort([](const FLit& A, const FLit& B) { return A.ScoreSq < B.ScoreSq; });
		// (2026-12-05: the fires' lights have a budget of their own now, vl.FX.FireLights, and a torch's light reaches
		// however far the camera stands: TorchLightFar 0, no limit. It was 16000, and from the overview no torch lit)
		// From far up fewer torches have a light of their own, and the groups' lights take the rest (2026-12-05): from the
		// overview a group's one pool and its members' many are the same picture, and every light of its own is one more
		// to move and flicker. All of vl.Torch.Lights while the nearest lit torch is within 150 m; TorchFarShare (a
		// quarter) of them from 600 m, eased between; never fewer than 8.
		int32 MaxLights = FMath::Clamp(CVarTorchLights.GetValueOnGameThread(), 0, 256);
		if (Lit.Num() > 0 && Lit[0].DistSq < 1.e17f)
		{
			const float FarT = FMath::SmoothStep(15000.f, 60000.f, FMath::Sqrt(Lit[0].DistSq) / ZoomReachScale);
			MaxLights = FMath::Min(MaxLights, FMath::Max(8, FMath::RoundToInt32(float(MaxLights) * FMath::Lerp(1.f, FMath::Clamp(VLDNTune(TEXT("TorchFarShare"), 0.25f), 0.f, 1.f), FarT))));
		}
		const int32 MaxFlames = FMath::Clamp(CVarTorchFlames.GetValueOnGameThread(), 0, 512);
		const float FlameFar = VLDNTune(TEXT("TorchFlameFar"), 25000.f), LightFar = VLDNTune(TEXT("TorchLightFar"), 0.f);
		// (a hidden unit is at 1e18: never; zoomed-in view extends FlameFar for torches inside the view cone)
		const float FlameFarSq = FlameFar > 0.f ? FMath::Square(FlameFar) : 1.e17f;
		const float ZoomFlameFarSq = FlameFar > 0.f ? FMath::Square(FlameFar * ZoomReachScale) : 1.e17f;
		const float LightFarSq = LightFar > 0.f ? FMath::Square(LightFar * ZoomReachScale) : 1.e17f;
		int32 Lights = 0, Flames = 0;
		for (const FLit& L : Lit)
		{
			L.Torch->bLightAllowed = Lights < MaxLights && L.DistSq < LightFarSq;
			Lights += L.Torch->bLightAllowed ? 1 : 0;
			const float MaxFSq = L.bInView ? ZoomFlameFarSq : FlameFarSq;
			L.Torch->bFlameAllowed = !L.Torch->bLantern && Flames < MaxFlames && L.DistSq < MaxFSq;
			Flames += L.Torch->bFlameAllowed ? 1 : 0;
		}
		// how crowded each light is: the others that shine within CrowdDist of it, each counted by how near it is (the
		// lights are the first of the sorted list, a few dozen at most)
		const int32 NumLit = FMath::Min(Lit.Num(), MaxLights);
		const float CrowdDist = FMath::Max(GTorchTune.CrowdDist, 1.f);
		TArray<FVector, TInlineAllocator<64>> At;
		for (int32 i = 0; i < NumLit; ++i)
		{
			const AActor* Who = Lit[i].Torch->GetOwner();
			At.Add(Who ? Who->GetActorLocation() : FVector::ZeroVector);
		}
		for (int32 i = 0; i < NumLit; ++i)
		{
			float Near = 0.f;
			for (int32 k = 0; k < NumLit; ++k)
			{
				if (k != i && Lit[k].Torch->bLightAllowed)
				{
					Near += FMath::Clamp(1.f - float(FVector::Dist(At[i], At[k])) / CrowdDist, 0.f, 1.f);
				}
			}
			Lit[i].Torch->Crowd = Near;
		}
		GTorchCount[2] = Lights;
		GTorchCount[3] = Flames;

		// ---- the groups: every lit torch and lantern in view without a light of its own, binned on a grid of
		// TorchGroupCell (16 m); the grid is made coarser (x 1.5) until there are no more bins than vl.Torch.Groups
		const int32 MaxGroups = FMath::Clamp(CVarTorchGroups.GetValueOnGameThread(), 0, 128);
		struct FBin
		{
			FVector Sum = FVector::ZeroVector, SumSq = FVector::ZeroVector;
			float Weight = 0.f, Lanterns = 0.f, Half = 0.f;
			int32 N = 0;
		};
		TArray<int32, TInlineAllocator<256>> Rest;
		for (int32 i = 0; i < Lit.Num() && MaxGroups > 0; ++i)
		{
			if (!Lit[i].Torch->bLightAllowed && Lit[i].DistSq < 1.e17f && Lit[i].Torch->Flame > 0.3f && Lit[i].Torch->GetOwner())
			{
				Rest.Add(i);
			}
		}
		TMap<FIntPoint, FBin> Bins;
		float Cell = FMath::Max(VLDNTune(TEXT("TorchGroupCell"), 1600.f), 200.f);
		for (int32 Pass = 0; Rest.Num() > 0; ++Pass)
		{
			Bins.Reset();
			for (const int32 i : Rest)
			{
				const UVLTorch* T = Lit[i].Torch;
				const AVLKing* Who = Cast<AVLKing>(T->GetOwner());
				const FVector P = T->GetOwner()->GetActorLocation();
				FBin& B = Bins.FindOrAdd(FIntPoint(FMath::FloorToInt32(float(P.X) / Cell), FMath::FloorToInt32(float(P.Y) / Cell)));
				B.Sum += P;
				B.SumSq += P * P;
				B.Weight += (T->bLantern ? GTorchTune.LanternLight : GTorchTune.TorchLight) * T->Flame;
				B.Lanterns += T->bLantern ? 1.f : 0.f;
				B.Half += Who && Who->GetCapsuleComponent() ? Who->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
				++B.N;
			}
			if (Bins.Num() <= MaxGroups || Pass >= 6)
			{
				break;
			}
			Cell *= 1.5f;
		}
		struct FWant
		{
			FVector At;
			float Strength, Radius, Lantern, Weight;
		};
		TArray<FWant, TInlineAllocator<64>> Wants;
		const float Gain = VLDNTune(TEXT("TorchGroupGain"), 1.f);
		for (const TPair<FIntPoint, FBin>& KV : Bins)
		{
			const FBin& B = KV.Value;
			const float N = float(B.N);
			const FVector Mean = B.Sum / N;
			const FVector Var = B.SumSq / N - Mean * Mean;
			// how widely it stands: the root-mean-square distance of its members from its middle, on the ground
			const float Spread = FMath::Sqrt(FMath::Max(0.f, float(Var.X + Var.Y)));
			const float Lantern = B.Lanterns / N;
			// the members' lights are 70 cm over the capsule's middle (a torch held up) or 12 cm under it (a lantern)
			const float Over = FMath::Lerp(70.f, -12.f, Lantern);
			const float H0 = B.Half / N + Over;
			// hung as high as the group is wide, so its pool covers the group evenly (the ground at its edge gets about a
			// third of what is under its middle)
			const float H = FMath::Clamp(1.2f * Spread, H0, 1200.f);
			// As much light as the members' own would give together, each dimmed by the crowd round it as a near light is
			// ((1 + the others within CrowdDist, weighted by nearness) ^ -TorchCrowd): over a group of n spread over a disc
			// of radius R that is about n D^2 / 3 R^2 others, at most n - 1. Its middle then gets what the ground there
			// would get from the torches standing round it, on average (their hot spots under each are what is lost).
			const float R = FMath::Max(1.414f * Spread, 100.f);
			const float Others = FMath::Min(N - 1.f, N * FMath::Square(CrowdDist) / (3.f * FMath::Square(R)));
			const float Strength = B.Weight * FMath::Pow(1.f + Others, -GTorchTune.Crowd * FMath::Lerp(1.f, 0.3f, Lantern)) * Gain;
			const float Reach = FMath::Lerp(GTorchTune.TorchRadius, GTorchTune.LanternRadius, Lantern);
			Wants.Add({ FVector(Mean.X, Mean.Y, Mean.Z - B.Half / N + H), Strength, FMath::Min(Reach + 2.5f * Spread + H, 8000.f), Lantern, B.Weight });
		}
		if (Wants.Num() > MaxGroups)
		{
			// (still too many after six coarsenings: the brightest)
			Wants.Sort([](const FWant& A, const FWant& B) { return A.Weight > B.Weight; });
			Wants.SetNum(MaxGroups);
		}
		// matched to the last pass's groups by place (the nearest within a cell and a half), so a group's light glides
		for (FTorchGroup& G : GTorchGroups)
		{
			G.bMatched = false;
		}
		const int32 Old = GTorchGroups.Num();
		for (const FWant& W : Wants)
		{
			int32 Best = INDEX_NONE;
			float BestSq = FMath::Square(Cell * 1.5f);
			for (int32 g = 0; g < Old; ++g)
			{
				const float D = float(FVector::DistSquared2D(GTorchGroups[g].Want, W.At));
				if (!GTorchGroups[g].bMatched && D < BestSq)
				{
					Best = g;
					BestSq = D;
				}
			}
			if (Best == INDEX_NONE)
			{
				Best = GTorchGroups.AddDefaulted();
				GTorchGroups[Best].At = W.At;
				GTorchGroups[Best].Radius = W.Radius;
				GTorchGroups[Best].Seed = FMath::FRand();
			}
			FTorchGroup& G = GTorchGroups[Best];
			G.bMatched = true;
			G.Want = W.At;
			G.WantStrength = W.Strength;
			G.WantRadius = W.Radius;
			G.Lantern = W.Lantern;
		}
		for (FTorchGroup& G : GTorchGroups)
		{
			if (!G.bMatched)
			{
				G.WantStrength = 0.f;
			}
		}
	}

	// ---- the groups' lights, every frame: eased to where and how bright the last pass wants them
	int32 GroupsOn = 0;
	const float Now = float(World->GetTimeSeconds());
	for (int32 g = GTorchGroups.Num() - 1; g >= 0; --g)
	{
		FTorchGroup& G = GTorchGroups[g];
		G.Strength = FMath::FInterpTo(G.Strength, G.WantStrength, DeltaSeconds, 2.5f);
		G.At = FMath::VInterpTo(G.At, G.Want, DeltaSeconds, 3.f);
		G.Radius = FMath::FInterpTo(G.Radius, G.WantRadius, DeltaSeconds, 3.f);
		UPointLightComponent* GL = G.Lamp.Get();
		if (G.WantStrength <= 0.f && G.Strength < 0.5f)
		{
			if (GL)
			{
				GL->SetVisibility(false);
				GTorchGroupFree.Add(GL);
			}
			GTorchGroups.RemoveAtSwap(g, EAllowShrinking::No);
			continue;
		}
		if (!GL)
		{
			GL = TorchGroupLamp(World);
			if (!GL)
			{
				continue;
			}
			G.Lamp = GL;
			G.Hold = 0.f;
			GL->SetVisibility(true);
		}
		// (many flames together: their flicker mostly averages out, a little is left)
		// (moved and told of its flicker no oftener than shows from where the camera stands: GTorchEye's note)
		if (FVector::DistSquared(G.At, GL->GetComponentLocation()) > FMath::Square(TorchMoveSlack(G.At)))
		{
			GL->SetWorldLocation(G.At);
		}
		G.Hold -= DeltaSeconds;
		if (G.Hold > 0.f)
		{
			++GroupsOn;
			continue;
		}
		G.Hold = TorchFlickerHold(G.At, G.Seed);
		const float Flick = VLFireFlicker(Now * 0.6f, G.Seed);
		GL->SetIntensity(G.Strength * (1.f + 0.3f * GTorchTune.Flicker * Flick));
		if (FMath::Abs(GL->AttenuationRadius - G.Radius) > FMath::Max(10.f, 0.02f * G.Radius))
		{
			GL->SetAttenuationRadius(G.Radius);
		}
		if (GL->LightFalloffExponent != GTorchTune.Falloff)
		{
			GL->SetLightFalloffExponent(GTorchTune.Falloff);
		}
		const float Kelvin = FMath::Lerp(GTorchTune.TorchTemp, GTorchTune.LanternTemp, G.Lantern);
		VLFireLampLook(GL, GTorchTune.InvSq > 0.5f, Kelvin > 0.f ? Kelvin + 60.f * Flick : 0.f,
			VLFireColor(FMath::Lerp(GTorchTune.TorchG, GTorchTune.LanternG, G.Lantern), FMath::Lerp(GTorchTune.TorchB, GTorchTune.LanternB, G.Lantern), 0.3f * Flick));
		++GroupsOn;
	}
	GTorchCount[5] = GroupsOn;
}

void UVLTorch::SwayFlame(USceneComponent* Flame, FVLFlameSway& S, float Dt, float Clock, float Seed)
{
	if (!Flame || Dt <= 0.f)
	{
		return;
	}
	// (a hitch is not a gust: a long frame is taken as a short one)
	Dt = FMath::Min(Dt, 0.1f);
	if (!Flame->IsUsingAbsoluteRotation())
	{
		Flame->SetUsingAbsoluteRotation(true);
		S.bShown = false;
	}
	// how the flame moves over the ground, smoothed (a stride's bob, the arm's swing, are not a wind); a jump of more than
	// 30 m/s is a teleport, a respawn or a cut, not a motion
	const FVector At = Flame->GetComponentLocation();
	FVector2f Now = S.Vel;
	if (S.bHas)
	{
		const FVector D = (At - S.Last) / Dt;
		Now = D.SizeSquared2D() < FMath::Square(3000.f) ? FVector2f(float(D.X), float(D.Y)) : FVector2f::ZeroVector;
	}
	else
	{
		S.Vel = Now = FVector2f::ZeroVector;
	}
	S.Last = At;
	S.bHas = true;
	const FVector2f Before = S.Vel;
	S.Vel += (Now - S.Vel) * (GTorchTune.SwaySmooth > 0.f ? 1.f - FMath::Exp(-Dt / GTorchTune.SwaySmooth) : 1.f);
	// what the flame feels: the air going by (its velocity), and a moment more of it as it speeds up or stops
	const FVector2f Felt = S.Vel + (S.Vel - Before) / Dt * GTorchTune.SwayAccel;
	const float Speed = Felt.Size();
	const float Max = FMath::DegreesToRadians(GTorchTune.SwayMax);
	// it leans away from the motion: toward where the air comes from, no further than SwayMax however fast (tanh of the
	// speed over SwaySpeed)
	FVector2f Want = Speed > 1.f ? Felt * (-Max * (1.f - 2.f / (FMath::Exp(2.f * Speed / GTorchTune.SwaySpeed) + 1.f)) / Speed) : FVector2f::ZeroVector;
	// and the air is never quite still: a breeze of its own, a few degrees, slow and uneven
	const float Idle = FMath::DegreesToRadians(GTorchTune.SwayIdle);
	Want += FVector2f(
		0.65f * FMath::Sin(Clock * 1.3f + Seed * 6.3f) + 0.35f * FMath::Sin(Clock * 3.1f + Seed * 17.f),
		0.65f * FMath::Sin(Clock * 1.1f + Seed * 9.1f) + 0.35f * FMath::Sin(Clock * 2.7f + Seed * 23.f)) * Idle;
	// a damped spring, as a blade of grass: it swings a little past and settles (stepped at 120 Hz or finer)
	const float W = 2.f * PI * GTorchTune.SwayHz, Z = GTorchTune.SwayDamp;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Dt * 120.f), 1, 12);
	const float H = Dt / float(Steps);
	for (int32 i = 0; i < Steps; ++i)
	{
		S.LeanVel += ((Want - S.Lean) * (W * W) - S.LeanVel * (2.f * Z * W)) * H;
		S.Lean += S.LeanVel * H;
	}
	// (never past 25 degrees, the swing past included: a flame, not a streak)
	const float Hard = FMath::DegreesToRadians(25.f);
	if (S.Lean.SizeSquared() > Hard * Hard)
	{
		S.Lean *= Hard / S.Lean.Size();
		S.LeanVel *= 0.5f;
	}
	// the flame's up, turned from the vertical toward the lean
	const float A = S.Lean.Size();
	const FQuat Q = A > 1.e-4f ? FQuat(FVector(-S.Lean.Y, S.Lean.X, 0.f) / A, A) : FQuat::Identity;
	// (turned only when it shows: a tenth of a degree)
	if (!S.bShown || S.Shown.AngularDistance(Q) > 0.0017f)
	{
		Flame->SetWorldRotation(Q);
		S.Shown = Q;
		S.bShown = true;
	}
}

void UVLTorch::LightInFirstPerson(UPointLightComponent* Light, bool bLanternLight, bool bPool, float Clock, float Seed, float Share)
{
	if (!Light)
	{
		return;
	}
	// a torch's or a lantern's lamp, as Step keeps one (its warmth and flicker), at Share of its strength. The world's
	// (bPool) in a wider, softer pool (the owner, 2026-12-08: "increase the feather and surface area of the lantern light
	// when in POV"). From a light at his hip or his shoulder the inverse-square falloff is a hot spot at his feet, gone a
	// metre or two round them (from 85 cm up, the ground 3 m off has about a fiftieth of the light at his feet). So in
	// first person it falls off by the exponent instead: over TorchEyesReach times the reach (1.8: a lantern's 7 m to
	// 12.6 m, a torch's 11 m to 19.8 m) with the exponent TorchEyesFalloff (8: a bell's soft shoulder and edge, no rim; a
	// lantern's keeps about three fifths at 3 m and an eighth at 6 m), from a soft, wide source (TorchEyesSource cm: it
	// wraps round edges). At his feet it is as bright as before: the candelas' light at the distance from the light to
	// the ground there (85 cm from a lantern at his belt, 150 from a torch held up at his shoulder). The view model's
	// (not bPool) stays the lamp's own, inverse-square: it lights what he holds as before
	GTorchTune.Read();
	const float Flick = VLFireFlicker(Clock, Seed);
	const float Warm = (bLanternLight ? 0.35f : 1.f) * Flick;
	const float Candelas = bLanternLight ? GTorchTune.LanternLight : GTorchTune.TorchLight;
	const float Feet = bLanternLight ? 85.f : 150.f;
	Light->SetIntensity((bPool ? Candelas * 1.e4f / FMath::Square(Feet) : Candelas) * Share * (1.f + GTorchTune.Flicker * Warm));
	const float Reach = (bLanternLight ? GTorchTune.LanternRadius : GTorchTune.TorchRadius) * (bPool ? GTorchTune.EyesReach : 1.f);
	if (Light->AttenuationRadius != Reach)
	{
		Light->SetAttenuationRadius(Reach);
	}
	const float Exponent = bPool ? GTorchTune.EyesFalloff : GTorchTune.Falloff;
	if (Light->LightFalloffExponent != Exponent)
	{
		Light->SetLightFalloffExponent(Exponent);
	}
	const float Source = bPool ? GTorchTune.EyesSource : bLanternLight ? 8.f : 14.f;
	if (Light->SourceRadius != Source)
	{
		Light->SetSourceRadius(Source);
		Light->SetSoftSourceRadius(Source);
	}
	const float Kelvin = bLanternLight ? GTorchTune.LanternTemp : GTorchTune.TorchTemp;
	VLFireLampLook(Light, !bPool && GTorchTune.InvSq > 0.5f, Kelvin > 0.f ? Kelvin + 120.f * Warm : 0.f,
		VLFireColor(bLanternLight ? GTorchTune.LanternG : GTorchTune.TorchG, bLanternLight ? GTorchTune.LanternB : GTorchTune.TorchB, Warm));
}

void UVLTorch::InitTorchLight(UPointLightComponent* Light)
{
	if (Light)
	{
		VLFireLampInit(Light, 14.f);
	}
}
