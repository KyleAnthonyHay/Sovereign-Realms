// Written by Tools/blender/assets/transport.py from the model's own plan: do not edit by hand.
// Where units stand on SM_Transport (cm, the ship's own space: +X the bow, Z up from the waterline), the entry
// ports in its bulwark and the hull's size. The same names as VLTroopShipDeck.inl.
#pragma once
namespace VLTransportDeck
{
	// the main deck, aft of the mast: soldiers
	static const FVector Main[] = { FVector(-90.0f, -50.0f, 150.0f), FVector(-90.0f, 50.0f, 150.0f), FVector(-90.0f, -150.0f, 150.0f), FVector(-90.0f, 150.0f, 150.0f), FVector(-90.0f, -250.0f, 150.0f), FVector(-90.0f, 250.0f, 150.0f), FVector(-210.0f, -50.0f, 150.0f), FVector(-210.0f, 50.0f, 150.0f), FVector(-210.0f, -150.0f, 150.0f), FVector(-210.0f, 150.0f, 150.0f), FVector(-210.0f, -250.0f, 150.0f), FVector(-210.0f, 250.0f, 150.0f), FVector(-330.0f, -50.0f, 150.0f), FVector(-330.0f, 50.0f, 150.0f), FVector(-330.0f, -150.0f, 150.0f), FVector(-330.0f, 150.0f, 150.0f), FVector(-330.0f, -250.0f, 150.0f), FVector(-330.0f, 250.0f, 150.0f), FVector(-450.0f, -50.0f, 150.0f), FVector(-450.0f, 50.0f, 150.0f), FVector(-450.0f, -150.0f, 150.0f), FVector(-450.0f, 150.0f, 150.0f), FVector(-450.0f, -250.0f, 150.0f), FVector(-450.0f, 250.0f, 150.0f) };
	// the main deck before the mast: archers first
	static const FVector Fore[] = { FVector(590.0f, -50.0f, 150.0f), FVector(590.0f, 50.0f, 150.0f), FVector(590.0f, -150.0f, 150.0f), FVector(590.0f, 150.0f, 150.0f), FVector(590.0f, -250.0f, 150.0f), FVector(590.0f, 250.0f, 150.0f), FVector(470.0f, -50.0f, 150.0f), FVector(470.0f, 50.0f, 150.0f), FVector(470.0f, -150.0f, 150.0f), FVector(470.0f, 150.0f, 150.0f), FVector(470.0f, -250.0f, 150.0f), FVector(470.0f, 250.0f, 150.0f), FVector(350.0f, -50.0f, 150.0f), FVector(350.0f, 50.0f, 150.0f), FVector(350.0f, -150.0f, 150.0f), FVector(350.0f, 150.0f, 150.0f), FVector(350.0f, -250.0f, 150.0f), FVector(350.0f, 250.0f, 150.0f), FVector(230.0f, -50.0f, 150.0f), FVector(230.0f, 50.0f, 150.0f), FVector(230.0f, -150.0f, 150.0f), FVector(230.0f, 150.0f, 150.0f), FVector(230.0f, -250.0f, 150.0f), FVector(230.0f, 250.0f, 150.0f) };
	// the stern castle: the heroes
	static const FVector Stern[] = { FVector(-800.0f, -90.0f, 375.0f), FVector(-800.0f, 90.0f, 375.0f), FVector(-930.0f, -190.0f, 375.0f), FVector(-930.0f, 190.0f, 375.0f) };
	// the entry ports: TWO each side, at GateX (aft of the mast) and Gate2X (before it), at +-GateY (the bulwark's
	// line), their sills on the main deck: a gangplank from each on the land's side
	static constexpr float GateX = -187.5f, Gate2X = 437.5f, GateY = 350.0f, GateZ = 150.0f, GateWidth = 162.5f;
	// the hull: from StemX to SternX along it, HalfBeam each side (over the shields), Draught under the water,
	// RailZ the bulwark's top, TopZ the castle's battlement, MastZ the masthead
	static constexpr float SternX = -1175.0f, StemX = 1275.0f, HalfBeam = 393.8f, Draught = 112.5f, RailZ = 237.5f, TopZ = 487.5f, MastZ = 1637.5f;
	// the sail and the mast over the hull, as a box (the pointer's): SailX0 .. SailX1 along it, SailHalf each side, from SailZ0 up
	static constexpr float SailX0 = -58.4f, SailX1 = 333.4f, SailHalf = 445.0f, SailZ0 = 325.0f;
	static constexpr float PlankLength = 400.0f;      // SM_TroopShip_Gangplank, from its pivot along +X
}
