#pragma once

#include "CoreMinimal.h"

class AActor;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UWorld;

/**
 * What every flame's light in the game shares (the owner, 2026-12-04: "the torch light is a bit too much now. Also it
 * should be a warm fire look"): a troop's torch, an archer's lantern and a burning building (VLTorch.cpp, VLFX.cpp) are
 * one family, after photographs of torches and camp fires at night and a game that gets it right
 * (C:\Dev\SR-batch-1203\firelight\RESEARCH.md):
 *
 *   the colour   amber, chosen by what comes back from the ground, not by the lamp: lit grass measures red : green
 *                1 : 0.53, as it does in a photograph of torches standing in grass. This game's grass is so green
 *                that a black body's own 1900 K came back lemon-green, so the lamps are a deeper amber than that
 *                (a torch 1 / 0.13 / 0.015, a lantern a little yellower, a big fire a shade deeper). What it falls on
 *                keeps its own colour, warmed, because there is far less of it than there was. (A temperature in
 *                kelvin can still be used: VLFireLampLook.)
 *   the pool     the inverse-square falloff: hot and yellow at the flame, amber a few metres out, then the night. Small
 *                and close, not a wide even disc.
 *   the flicker  VLFireFlicker: three octaves of smooth noise (about 1.7, 4.3 and 9.5 Hz: a flame's flicker is mostly
 *                under 5 Hz, with a puff near 10), never a sine and never two flames in step. The light dims, goes a
 *                little redder as it dips and shifts a few centimetres with it.
 *   the glow     FVLFireHalos: a faint soft warm dot in the air round each flame (one instanced draw for all of them).
 */

/** A flame's flicker at time T (seconds): smooth, organic, about -1 .. 1 (mostly within +-0.5). Seed 0 .. 1: its own. */
SOVEREIGNREALMS_API float VLFireFlicker(float T, float Seed);
/** The same flame's small wander, each axis about -1 .. 1. */
SOVEREIGNREALMS_API FVector VLFireWander(float T, float Seed);
/** A flame's colour as plain red, green, blue: red 1, the green and blue given, a little redder as the flicker (-1 .. 1) dips. */
inline FLinearColor VLFireColor(float G, float B, float Flick) { return FLinearColor(1.f, G * (1.f + 0.14f * Flick), B * (1.f + 0.3f * Flick)); }
/** Sets a point light up as a flame's (once, when made): no shadows, out of the indirect light, candelas. */
SOVEREIGNREALMS_API void VLFireLampInit(UPointLightComponent* Lamp, float SourceRadius);
/** Each frame: the falloff's kind and the colour. Kelvin > 0: a black body's colour; 0: Rgb as it is. Cheap when nothing changed. */
SOVEREIGNREALMS_API void VLFireLampLook(UPointLightComponent* Lamp, bool bInverseSquare, float Kelvin, const FLinearColor& Rgb);

/** The soft warm dots round flames: give it the whole list each frame (X Y Z the place, W the dot's width in cm). */
struct SOVEREIGNREALMS_API FVLFireHalos
{
	void Frame(UWorld* World, TConstArrayView<FVector4f> Dots, const FLinearColor& Tint, float Brightness);

private:
	TWeakObjectPtr<AActor> Holder;
	TWeakObjectPtr<UInstancedStaticMeshComponent> Dots;
	TWeakObjectPtr<UMaterialInstanceDynamic> Mat;
	FLinearColor TintNow = FLinearColor::Black;
	float BrightNow = -1.f;
	int32 Shown = 0;
};
