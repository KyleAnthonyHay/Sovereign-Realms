#include "VLFootDust.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

UVLFootDust::UVLFootDust()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCastShadow(false);
	SetMobility(EComponentMobility::Movable);
	SetAbsolute(true, true, true);                 // the dust stays where it was raised
	bAffectDistanceFieldLighting = false;
	bAffectDynamicIndirectLighting = false;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		SetStaticMesh(CubeFinder.Object);
	}
}

void UVLFootDust::BeginPlay()
{
	Super::BeginPlay();
	if (DustMaterial)
	{
		Setup(DustMaterial);        // (with no material nothing is made here: the owner sets it up if it raises dust at all)
	}
}

void UVLFootDust::Setup(UMaterialInterface* Material)
{
	if (Material)
	{
		DustMaterial = Material;
		// soft sprites where the library's puff material is there (the plane, turned to the camera by the material);
		// the cubes in the material handed over where it is not
		UMaterialInterface* Soft = Puffs.Num() == 0 ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/vfx/M_FX_Puff.M_FX_Puff"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
		UStaticMesh* Plane = Soft ? LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")) : nullptr;
		if (Soft && Plane)
		{
			bSoft = true;
			SetStaticMesh(Plane);
			SetNumCustomDataFloats(2);
			BoundsScale = 1.6f;        // (the sprite stands up from a plane that lies flat)
		}
		if (bSoft && !Soft)
		{
			return;                    // (set up already)
		}
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(bSoft ? Soft : Material, this);
		MID->SetVectorParameterValue(TEXT("Tint"), Color);
		MID->SetScalarParameterValue(TEXT("Emissive"), Glow);      // a little of its own light: dust stays pale in his shadow
		SetMaterial(0, MID);
	}
	if (Puffs.Num() == 0 && GetStaticMesh())
	{
		PoolSize = FMath::Clamp(PoolSize, 4, 256);
		Puffs.SetNum(PoolSize);
		// Unused cubes wait, too small to see, where the dust was last raised (they were parked a kilometre under the
		// world, which made the component's bounds a kilometre tall: never culled, and in every shadow cascade).
		ParkAt = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
		const FTransform Hidden(FRotator::ZeroRotator, ParkAt, FVector(0.0005f));
		for (int32 i = 0; i < PoolSize; ++i)
		{
			AddInstance(Hidden, true);
		}
		SetVisibility(false);       // until the first puff
	}
}

float UVLFootDust::Rand()
{
	Seed = Seed * 1664525u + 1013904223u;
	return float((Seed >> 8) & 0xFFFF) / 65535.f;
}

void UVLFootDust::Emit(const FVector& At, const FVector& Back, int32 Count, float Scale)
{
	if (Alive <= 0 && Count > 0 && Puffs.Num() > 0)
	{
		// the first puff after a while: the cubes that wait come here, so the bounds stay about the dust itself
		ParkAt = At;
		const FTransform Hidden(FRotator::ZeroRotator, ParkAt, FVector(0.0005f));
		for (int32 i = 0; i < Puffs.Num(); ++i)
		{
			Puffs[i].Pos = ParkAt;
			UpdateInstanceTransform(i, Hidden, true, false, false);
		}
		SetVisibility(true);
	}
	for (int32 i = 0; i < Count && Puffs.Num() > 0; ++i)
	{
		FPuff& P = Puffs[Next];
		Next = (Next + 1) % Puffs.Num();
		if (P.Life <= 0.f)
		{
			++Alive;
		}
		const FVector Side = FVector::CrossProduct(Back, FVector::UpVector);
		P.Pos = At + Side * (Rand() - 0.5f) * 16.f * Scale + Back * Rand() * 8.f + FVector(0.f, 0.f, Size * 0.5f);
		P.Vel = Back * Drift * (0.5f + Rand()) + Side * (Rand() - 0.5f) * Drift * 0.9f * Scale + FVector(0.f, 0.f, Rise * (0.5f + Rand()));
		P.Age = 0.f;
		P.Life = Lifetime * (0.75f + 0.5f * Rand());
		P.Size = Size * (0.7f + 0.6f * Rand()) * Scale;
		P.Yaw = Rand() * 90.f;
	}
}

void UVLFootDust::Advance(float DeltaSeconds)
{
	if (Alive <= 0 || DeltaSeconds <= 0.f)
	{
		return;
	}
	int32 Last = INDEX_NONE;
	for (int32 i = Puffs.Num() - 1; i >= 0 && Last == INDEX_NONE; --i)
	{
		Last = Puffs[i].Life > 0.f ? i : INDEX_NONE;
	}
	for (int32 i = 0; i < Puffs.Num(); ++i)
	{
		FPuff& P = Puffs[i];
		if (P.Life <= 0.f)
		{
			continue;
		}
		P.Age += DeltaSeconds;
		float Edge = 0.001f;
		if (P.Age >= P.Life)
		{
			P.Life = 0.f;
			--Alive;
			P.Pos = ParkAt;
		}
		else
		{
			const float T = P.Age / P.Life;
			P.Vel *= FMath::Exp(-DeltaSeconds * 3.5f);         // the air stops it
			P.Pos += P.Vel * DeltaSeconds;
			if (bSoft)
			{
				// a soft puff: about three cubes across (most of a sprite is its thin rim), swelling all its life, seen
				// at once and thinning away
				Edge = P.Size * 3.2f * FMath::Lerp(0.7f, Growth, FMath::Sqrt(T)) / 100.f;
				SetCustomDataValue(i, 0, FMath::Clamp(T * 8.f, 0.f, 1.f) * FMath::Pow(1.f - T, 1.3f), false);
				SetCustomDataValue(i, 1, T, false);
			}
			else
			{
				// swells out of the ground, then thins away
				Edge = P.Size * FMath::Lerp(1.f, Growth, FMath::Sqrt(T)) * FMath::Clamp(T * 10.f, 0.f, 1.f) * FMath::Clamp((1.f - T) * 2.2f, 0.f, 1.f) / 100.f;
			}
		}
		// (the instances are marked dirty once, with the last of them: not the whole render state every frame)
		UpdateInstanceTransform(i, FTransform(FRotator(0.f, P.Yaw, 0.f), P.Pos, FVector(FMath::Max(Edge, 0.0005f))), true, false, false);
	}
	if (Alive <= 0)
	{
		SetVisibility(false);       // nothing in the air: nothing to draw
	}
}
