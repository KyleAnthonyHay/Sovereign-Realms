// Sovereign Realms: units wading (the pace of a unit that walks in water).
#pragma once

#include "CoreMinimal.h"
#include "VLMovement.h"
#include "VLWading.generated.h"

/**
 * (2026-12-09, the owner: "allow troops to wade ... enter and walk through rivers") The movement component of every
 * unit (AVLKing and what derives from it): the engine's, but a unit that walks with its feet under water goes a
 * little slower, the deeper the slower (AVLKing::GetWadePace: nothing in a hand of water, about a quarter off waist
 * deep). Only the second-generation maps have water a unit walks in (UVLGrid::GetWadeMax); everywhere else the pace
 * is 1 and this is the engine's component.
 *
 * The pace is worked out from where the unit is, the same on the host and in a joining game (both have the level's
 * water in their path grid), so the two agree about how fast it walks without anything being sent. It scales
 * whatever MaxWalkSpeed the game sets (a walk, a run, a march's pace, an archer's draw): none of those change.
 * It is a UVLMovement, so the pace (wading included, worked out the same on both ends) goes with each move online.
 * vl.Wade.Slow: how much is taken off at the full wading depth (0: no slowing).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLWadeMovement : public UVLMovement
{
	GENERATED_BODY()

public:
	virtual float GetMaxSpeed() const override;
};
