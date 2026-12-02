// Written by Tools/blender/assets/scoutboat.py from the model's own plan: do not edit by hand.
// Where units stand on SM_ScoutBoat (cm, the boat's own space: +X the bow, Z up from the waterline), the entry
// ports in its bulwark and the hull's size. The same names as VLTroopShipDeck.inl (it has one deck: no Fore, no Stern).
#pragma once
namespace VLScoutBoatDeck
{
	// the open deck aft of the mast: five soldiers
	static const FVector Main[] = { FVector(-5.0f, -60.0f, 100.0f), FVector(-5.0f, 60.0f, 100.0f), FVector(-125.0f, -60.0f, 100.0f), FVector(-125.0f, 60.0f, 100.0f), FVector(-240.0f, -0.0f, 100.0f) };
	// the entry ports: one each side, at +-GateY (the bulwark's line), their sill on the deck
	static constexpr float GateX = -112.5f, GateY = 150.0f, GateZ = 100.0f, GateWidth = 137.5f;
	// the hull (the bowsprit and the boom apart): from StemX to SternX along it, HalfBeam each side, Draught under the
	// water, RailZ the bulwark's top, TopZ the cabin's roof, MastZ the masthead
	static constexpr float SternX = -525.0f, StemX = 587.5f, HalfBeam = 162.5f, Draught = 75.0f, RailZ = 150.0f, TopZ = 212.5f, MastZ = 1087.5f;
	// the sails, the mast and the bowsprit over the hull, as a box (the pointer's): SailX0 .. SailX1 along it, SailHalf each side, from SailZ0 up
	static constexpr float SailX0 = -537.5f, SailX1 = 850.0f, SailHalf = 60.0f, SailZ0 = 212.5f;
	static constexpr float PlankLength = 400.0f;      // SM_TroopShip_Gangplank, from its pivot along +X
}
