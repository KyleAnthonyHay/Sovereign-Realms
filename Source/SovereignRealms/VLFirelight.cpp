#include "VLFirelight.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	float FireHash(int32 I, uint32 S)
	{
		uint32 H = uint32(I) * 73856093u ^ S * 19349663u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return float(H & 0xFFFFFF) / float(0xFFFFFF);
	}

	/** Smooth noise of one number: -1 .. 1. */
	float FireNoise(float X, uint32 S)
	{
		const float Floor = FMath::FloorToFloat(X);
		const int32 I = int32(Floor);
		const float F = X - Floor, U = F * F * (3.f - 2.f * F);
		return FMath::Lerp(FireHash(I, S), FireHash(I + 1, S), U) * 2.f - 1.f;
	}
}

float VLFireFlicker(float T, float Seed)
{
	const uint32 S = uint32(Seed * 65521.f) + 7u;
	T += Seed * 173.f;
	// (slow breathing, the flame's lick, a quick shiver; the weights sum to 1)
	return 0.48f * FireNoise(T * 1.7f, S) + 0.32f * FireNoise(T * 4.3f, S + 1u) + 0.20f * FireNoise(T * 9.5f, S + 2u);
}

FVector VLFireWander(float T, float Seed)
{
	const uint32 S = uint32(Seed * 65521.f) + 91u;
	T += Seed * 59.f;
	return FVector(FireNoise(T * 3.1f, S), FireNoise(T * 2.7f, S + 1u), FireNoise(T * 3.7f, S + 2u));
}

void VLFireLampInit(UPointLightComponent* Lamp, float SourceRadius)
{
	Lamp->bUseInverseSquaredFalloff = true;
	Lamp->IntensityUnits = ELightUnits::Candelas;
	Lamp->SetIntensity(0.f);
	Lamp->SetSourceRadius(SourceRadius);
	Lamp->SetSoftSourceRadius(SourceRadius);
	Lamp->SetCastShadows(false);
	Lamp->SetIndirectLightingIntensity(0.f);
	Lamp->SetVolumetricScatteringIntensity(0.f);
	// (a flame is no mirror's highlight: wet-looking white dots on helmets and water were not firelight)
	Lamp->SetSpecularScale(0.35f);
}

void VLFireLampLook(UPointLightComponent* Lamp, bool bInverseSquare, float Kelvin, const FLinearColor& Rgb)
{
	if (bool(Lamp->bUseInverseSquaredFalloff) != bInverseSquare)
	{
		Lamp->bUseInverseSquaredFalloff = bInverseSquare;
		// (the old exponent falloff's strength is a plain number, the inverse-square one's is candelas)
		Lamp->IntensityUnits = bInverseSquare ? ELightUnits::Candelas : ELightUnits::Unitless;
		Lamp->MarkRenderStateDirty();
	}
	const bool bKelvin = Kelvin > 0.f;
	if (bool(Lamp->bUseTemperature) != bKelvin)
	{
		Lamp->SetUseTemperature(bKelvin);
	}
	if (bKelvin)
	{
		// (steps of 10 K: the light's colour is not sent to the renderer every frame for a change nobody can see)
		const float K = FMath::RoundToFloat(Kelvin / 10.f) * 10.f;
		if (Lamp->Temperature != K)
		{
			Lamp->SetTemperature(K);
		}
	}
	const FLinearColor Want = bKelvin ? FLinearColor::White : Rgb;
	if (Lamp->GetLightColor() != Want)
	{
		Lamp->SetLightColor(Want);
	}
}

void FVLFireHalos::Frame(UWorld* World, TConstArrayView<FVector4f> List, const FLinearColor& Tint, float Brightness)
{
	UInstancedStaticMeshComponent* C = Dots.Get();
	if (!C)
	{
		if (!World || List.Num() == 0)
		{
			return;
		}
		// (the motes' soft additive dot, turned to the camera by its material: VLAmbience.cpp)
		UMaterialInterface* Soft = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/vfx/M_FX_Mote.M_FX_Mote"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UStaticMesh* Plane = Soft ? LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")) : nullptr;
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags = RF_Transient;
		AActor* Actor = Plane ? World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn) : nullptr;
		if (!Actor)
		{
			return;
		}
		C = NewObject<UInstancedStaticMeshComponent>(Actor, TEXT("FireHalos"));
		C->SetMobility(EComponentMobility::Movable);
		Actor->SetRootComponent(C);
		C->SetStaticMesh(Plane);
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Soft, C);
		C->SetMaterial(0, MID);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(false);
		C->bAffectDistanceFieldLighting = false;
		C->bAffectDynamicIndirectLighting = false;
		C->RegisterComponent();
		Holder = Actor;
		Dots = C;
		Mat = MID;
		Shown = 0;
		BrightNow = -1.f;
	}
	if (UMaterialInstanceDynamic* MID = Mat.Get(); MID && (TintNow != Tint || BrightNow != Brightness))
	{
		TintNow = Tint;
		BrightNow = Brightness;
		MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		MID->SetScalarParameterValue(TEXT("Brightness"), Brightness);
	}
	if (List.Num() == 0 && Shown == 0)
	{
		return;
	}
	const FTransform Hidden(FRotator::ZeroRotator, FVector(0.f, 0.f, -100000.f), FVector(0.0005f));
	while (C->GetInstanceCount() < List.Num())
	{
		C->AddInstance(Hidden, true);
	}
	const int32 Count = FMath::Max(List.Num(), Shown);
	for (int32 i = 0; i < Count; ++i)
	{
		if (i < List.Num())
		{
			const FVector4f& D = List[i];
			C->UpdateInstanceTransform(i, FTransform(FRotator::ZeroRotator, FVector(D.X, D.Y, D.Z), FVector(FMath::Max(D.W / 100.f, 0.0005f))), true, false, false);
		}
		else
		{
			C->UpdateInstanceTransform(i, Hidden, true, false, false);
		}
	}
	Shown = List.Num();
	// (the dots go where the troops go: the component's bounds follow them, else it is culled as where it first was)
	C->UpdateBounds();
	C->MarkRenderTransformDirty();
}
