// Written by Tools/blender/assets/galleon.py from the model's own plan: do not edit by hand.
// Where units stand on SM_Galleon (cm, the ship's own space: +X the bow, Z up from the waterline), where its guns'
// muzzles are, and its masts for the pointer. (It sails and docks by the troop ship's plan: VLTroopShipDeck.inl.)
#pragma once
namespace VLGalleonDeck
{
	// the main deck, aft of the main mast: soldiers
	static const FVector Main[] = { FVector(-40.0f, -0.0f, 150.0f), FVector(-40.0f, -100.0f, 150.0f), FVector(-40.0f, 100.0f, 150.0f), FVector(-40.0f, -200.0f, 150.0f), FVector(-40.0f, 200.0f, 150.0f), FVector(-160.0f, -0.0f, 150.0f), FVector(-160.0f, -100.0f, 150.0f), FVector(-160.0f, 100.0f, 150.0f), FVector(-160.0f, -200.0f, 150.0f), FVector(-160.0f, 200.0f, 150.0f), FVector(-280.0f, -0.0f, 150.0f), FVector(-280.0f, -100.0f, 150.0f), FVector(-280.0f, 100.0f, 150.0f), FVector(-280.0f, -200.0f, 150.0f), FVector(-280.0f, 200.0f, 150.0f) };
	// the main deck before it: archers first
	static const FVector Fore[] = { FVector(630.0f, -0.0f, 150.0f), FVector(630.0f, -100.0f, 150.0f), FVector(630.0f, 100.0f, 150.0f), FVector(630.0f, -200.0f, 150.0f), FVector(630.0f, 200.0f, 150.0f), FVector(500.0f, -205.0f, 150.0f), FVector(500.0f, 205.0f, 150.0f), FVector(380.0f, -205.0f, 150.0f), FVector(380.0f, 205.0f, 150.0f), FVector(260.0f, -205.0f, 150.0f), FVector(260.0f, 205.0f, 150.0f), FVector(750.0f, -65.0f, 150.0f), FVector(750.0f, 65.0f, 150.0f) };
	// the stern castle: the heroes
	static const FVector Stern[] = { FVector(-650.0f, -90.0f, 425.0f), FVector(-650.0f, 90.0f, 425.0f), FVector(-760.0f, -190.0f, 425.0f), FVector(-760.0f, 190.0f, 425.0f) };
	// the guns' muzzles on the starboard side (+Y), from the stern forward; the port side's: the same with -Y
	static const FVector Guns[] = { FVector(-500.0f, 387.5f, 87.5f), FVector(-275.0f, 387.5f, 87.5f), FVector(-50.0f, 387.5f, 87.5f), FVector(175.0f, 387.5f, 87.5f), FVector(400.0f, 375.0f, 87.5f), FVector(625.0f, 362.5f, 87.5f) };
	// the hull as it is drawn (the bowsprit apart), the railing's and the stern castle's tops, the mastheads and the
	// sails' half widths (the pointer's boxes)
	static constexpr float SternX = -1175.0f, StemX = 1275.0f, HalfBeam = 350.0f, RailZ = 250.0f, CastleZ = 512.5f;
	static constexpr float MastX = 137.5f, MastZ = 2225.0f, SailHalf = 620.0f, MizzenX = -875.0f, MizzenZ = 1575.0f, MizzenHalf = 370.0f;
}
