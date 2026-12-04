#include "VLTorch.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDayNight.h"
#include "VLFirelight.h"
#include "VLFX.h"
#include "VLKing.h"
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
	TAutoConsoleVariable<int32> CVarTorchLights(TEXT("vl.Torch.Lights"), 20, TEXT("how many torches and lanterns, those nearest the camera, light the ground (a point light each, no shadows); the rest show flame and glow only"));
	TAutoConsoleVariable<int32> CVarTorchFlames(TEXT("vl.Torch.Flames"), 48, TEXT("how many torches, those nearest the camera and within 80 m, have their Niagara flame"));

	const float TorchDrawSeconds = 1.2f;

	/**
	 * (perf, 2026-12-03) The look's numbers the torches read every frame, looked up once a frame (TickAll) and not by
	 * name for every torch that is posed or lit: VLDNTune makes a name of its text and finds it in a map each time,
	 * seven times a held torch a frame. Still live: vl.DN.Set shows the frame after.
	 */
	struct FTorchTune
	{
		float LanternLight = 6.f, TorchLight = 22.f, LanternRadius = 700.f, TorchRadius = 1100.f, Falloff = 2.f;
		float TorchG = 0.13f, TorchB = 0.015f, LanternG = 0.19f, LanternB = 0.03f, Crowd = 0.5f, CrowdDist = 900.f;
		float ArmPitch = 36.f, ArmIn = -4.f, ArmOut = 20.f, Elbow = 52.f, TiltFwd = 10.f, TiltSide = -8.f;
		float InvSq = 1.f, TorchTemp = 0.f, LanternTemp = 0.f, Flicker = 0.2f, Wander = 3.f, HaloSize = 90.f, HaloGlow = 0.3f;
		void Read()
		{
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
			LanternLight = VLDNTune(TEXT("LanternLight"), 6.f);
			TorchLight = VLDNTune(TEXT("TorchLight"), 22.f);
			LanternRadius = VLDNTune(TEXT("LanternRadius"), 700.f);
			TorchRadius = VLDNTune(TEXT("TorchRadius"), 1100.f);
			Falloff = VLDNTune(TEXT("TorchFalloff"), 2.f);
			// (2026-12-03, the pools: "torch and fire light on grass reads yellow-green". What is seen is the light times
			// the ground: grass gives back about twice the green it does red, so an amber of 1 / 0.29 / 0.05 came back
			// from it yellow-green. The flame's light is now a deeper orange, 1 / 0.17 / 0.02: orange on grass, a
			// red-orange on stone and sand. A lantern's stays the softer yellow.)
			// (later the same day: brighter, 0.17 came back from grass a khaki yellow again, a dozen torches' more so; at
			// 1 / 0.10 / 0.01 one torch's pool and a troop's glow are both orange on grass. A lantern's yellow is a
			// little warmer too, 1 / 0.38 / 0.09 from 1 / 0.47 / 0.16, which was a pale green-white on grass.)
			// (2026-12-04: 1 / 0.13 / 0.015 and 1 / 0.19 / 0.03, at far less strength: see above)
			TorchG = VLDNTune(TEXT("TorchG"), 0.13f);
			TorchB = VLDNTune(TEXT("TorchB"), 0.015f);
			LanternG = VLDNTune(TEXT("LanternG"), 0.19f);
			LanternB = VLDNTune(TEXT("LanternB"), 0.03f);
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
	int32 GTorchCount[5] = { 0, 0, 0, 0, 0 };       // torches out, lanterns lit, lights on, flames on, components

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
	return FString::Printf(TEXT("torches out %d, lanterns lit %d, their lights on %d (of %d at most), flames %d, units with one %d"),
		GTorchCount[0], GTorchCount[1], GTorchCount[2], CVarTorchLights.GetValueOnGameThread(), GTorchCount[3], GTorchCount[4]) + TEXT(" | ") + GTorchDebug;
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
	LampAt = bLantern ? FVector(20.f, -22.f, -12.f) : FVector(38.f, -26.f, 70.f);
	Lamp->SetRelativeLocation(LampAt);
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
	const float WantLight = bLightAllowed && !bHidden ? Flame : 0.f;
	if (WantLight > 0.f && !Lamp)
	{
		MakeLamp(Unit);
	}
	LightNow = FMath::FInterpConstantTo(LightNow, WantLight, Dt, 1.f / 0.45f);
	if (Lamp)
	{
		const bool bOn = LightNow > 0.01f;
		if (Lamp->IsVisible() != bOn)
		{
			Lamp->SetVisibility(bOn);
		}
		if (bOn)
		{
			// a torch's light wavers as a flame does (VLFireFlicker: smooth noise, each torch its own); a lantern's,
			// behind its horn, a third as much
			const float Flick = VLFireFlicker(Clock, Seed);
			const float F = 1.f + GTorchTune.Flicker * (bLantern ? 0.35f : 1.f) * Flick;
			// (lights standing together share the ground: each is dimmer the more of them there are round it)
			CrowdNow = FMath::FInterpTo(CrowdNow, Crowd, Dt, 2.5f);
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
			// (as the flame dips its light goes a little redder, a lantern's a third as much; and it shifts a few centimetres)
			const float Warm = (bLantern ? 0.35f : 1.f) * Flick;
			const float Kelvin = bLantern ? GTorchTune.LanternTemp : GTorchTune.TorchTemp;
			VLFireLampLook(Lamp, GTorchTune.InvSq > 0.5f, Kelvin > 0.f ? Kelvin + 120.f * Warm : 0.f,
				VLFireColor(bLantern ? GTorchTune.LanternG : GTorchTune.TorchG, bLantern ? GTorchTune.LanternB : GTorchTune.TorchB, Warm));
			if (bGTorchDebug)
			{
					GTorchDebug = FString::Printf(TEXT("%s lamp: intensity %.2f, inverse-square %d, units %d, temperature %d %.0f K, colour %s, radius %.0f, visible %d"), bLantern ? TEXT("lantern") : TEXT("torch"),
					Lamp->Intensity, int32(Lamp->bUseInverseSquaredFalloff), int32(Lamp->IntensityUnits), int32(Lamp->bUseTemperature), Lamp->Temperature, *Lamp->GetLightColor().ToString(), Lamp->AttenuationRadius, int32(Lamp->IsVisible()));
			}
			if (!bLantern && GTorchTune.Wander > 0.f)
			{
				Lamp->SetRelativeLocation(LampAt + VLFireWander(Clock, Seed2) * GTorchTune.Wander);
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
	};
	TArray<FLit, TInlineAllocator<256>> Lit;
	GTorchSort -= DeltaSeconds;
	const bool bSort = GTorchSort <= 0.f;
	const APlayerController* PC = World->GetFirstPlayerController();
	const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
	const FVector Eye = Cam ? Cam->GetCameraLocation() : FVector::ZeroVector;
	int32 Out = 0, Lanterns = 0, Comps = 0;
	TArray<FVector4f, TInlineAllocator<96>> Halos;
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
		// (the glow in the air round a flame that shows: the torches with their Niagara flame, the lit lanterns near enough)
		if (T->Mesh && T->Flame > 0.3f && Halos.Num() < 96 && !Unit->IsHidden() && (T->bLantern ? T->bLightAllowed : T->bFlameOn) && GTorchTune.HaloSize > 0.f)
		{
			const FVector At = T->Mesh->GetComponentTransform().TransformPosition(T->bLantern ? FVector(0.f, 0.f, -17.f) : FVector(0.f, 0.f, 56.f));
			const float Breath = 1.f + 0.5f * GTorchTune.Flicker * VLFireFlicker(T->Clock, T->Seed);
			// (faint at a distance: from the overview a troop's dots would else run together into a string of beads)
			const float Far = 1.f - 0.5f * TorchSmooth((float(FVector::Dist(Eye, At)) - 2500.f) / 3500.f);
			Halos.Add(FVector4f(float(At.X), float(At.Y), float(At.Z), GTorchTune.HaloSize * (T->bLantern ? 0.6f : 1.f) * T->Flame * Breath * Far));
		}
		if (T->Flame > 0.f || T->bOut)
		{
			++(T->bLantern ? Lanterns : Out);
			if (bSort)
			{
				Lit.Add({ T, Unit->IsHidden() ? 1.e18f : float(FVector::DistSquared(Eye, Unit->GetActorLocation())) });
			}
		}
		else if (bSort)
		{
			T->bLightAllowed = T->bFlameAllowed = false;
		}
	}
	GTorchHalos.Frame(World, Halos, FLinearColor(1.f, VLDNTune(TEXT("TorchHaloG"), 0.42f), VLDNTune(TEXT("TorchHaloB"), 0.10f)), GTorchTune.HaloGlow);
	GTorchCount[0] = Out;
	GTorchCount[1] = Lanterns;
	GTorchCount[4] = Comps;
	if (bSort)
	{
		// five times a second: the nearest to the camera get the point lights and the flames
		GTorchSort = 0.2f;
		Lit.Sort([](const FLit& A, const FLit& B) { return A.DistSq < B.DistSq; });
		// (the fires' own lights come out of the same budget: UVLFX::AddFireLight; a few torches always keep theirs)
		const int32 Budget = FMath::Clamp(CVarTorchLights.GetValueOnGameThread(), 0, 64);
		const int32 MaxLights = FMath::Max(Budget - UVLFX::NumFireLightsOn(World), FMath::Min(Budget, 6));
		const int32 MaxFlames = FMath::Clamp(CVarTorchFlames.GetValueOnGameThread(), 0, 256);
		const float FlameFarSq = FMath::Square(VLDNTune(TEXT("TorchFlameFar"), 8000.f)), LightFarSq = FMath::Square(VLDNTune(TEXT("TorchLightFar"), 16000.f));
		int32 Lights = 0, Flames = 0;
		for (const FLit& L : Lit)
		{
			L.Torch->bLightAllowed = Lights < MaxLights && L.DistSq < LightFarSq;
			Lights += L.Torch->bLightAllowed ? 1 : 0;
			L.Torch->bFlameAllowed = !L.Torch->bLantern && Flames < MaxFlames && L.DistSq < FlameFarSq;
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
	}
}
