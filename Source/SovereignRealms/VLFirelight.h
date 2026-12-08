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
 *   the colour   the golden hour's (the owner, 2026-12-07: "make the torch fire light be similar to the dawn golden hour
 *                light as it relates to the color"): the low sun is 1 / 0.66 / 0.36 (GoldR/G/B, VLDayNight.cpp), and
 *                the flames are that gold, deepened as far as this game's grass asks. The grass gives back nearly
 *                three times the green it does red: the sun's own colour from a torch came back plain bright green
 *                (lit grass red : green 1 : 3.9, the troops green with it), as a black body's 1900 K came back
 *                lemon-green before. So: a lantern nearest the sun's, 1 / 0.40 / 0.13; a torch a touch deeper,
 *                1 / 0.32 / 0.09; a big fire a shade deeper still, 1 / 0.26 / 0.06 (fire is warmer than lamp light);
 *                the glow dots in the air, which fall on no grass, 1 / 0.62 / 0.30 (a fire's haze 1 / 0.50 / 0.20).
 *                Paths, stone and the troops come back golden (they were pink-red in the deep amber of 2026-12-04,
 *                1 / 0.13 / 0.015), grass a warm olive, as both do under the low sun. The golden light carries more
 *                green, which is most of its brightness, so the strengths went down with it (torch 12 cd from 22,
 *                lantern 3.6 from 6, fire 300 from 450): the pools are as bright as they were, not brighter. (A
 *                temperature in kelvin can still be used: VLFireLampLook.)
 *   the pool     the inverse-square falloff: hot and yellow at the flame, golden a few metres out, then the night. Small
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
