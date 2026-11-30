// Sovereign Realms: the wall nobody sees that keeps troops out of the water.
#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "VLWaterWall.generated.h"

class UBodySetup;

/**
 * (Batch 4, 2026-11-30) One piece of the wall nobody sees that keeps troops out of the water: thin posts along the
 * shore, made by the grid when it is built (UVLGrid::BuildWaterWall), as boxes of a collision body of its own (no mesh,
 * nothing drawn). It blocks pawns only: no click, trace, arrow, camera or ship is stopped by it.
 * (Its own header, not VLGrid.h: PrimitiveComponent.h pulls in Chaos headers, which clash with the HUD files'
 * `using namespace VLStyle` (VLStyle::Dim) when the unity build puts them after VLHUD.cpp.)
 */
UCLASS()
class SOVEREIGNREALMS_API UVLWaterWall : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TObjectPtr<UBodySetup> Body;

	virtual UBodySetup* GetBodySetup() override { return Body; }
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};
