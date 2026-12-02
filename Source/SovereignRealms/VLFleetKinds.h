#pragma once

#include "CoreMinimal.h"
#include "VLBattle.h"
#include "VLTroopShip.h"
#include "VLFleetKinds.generated.h"

/**
 * Two more kinds of ship (2026-12-01, the owner), each a troop ship with its own model, plan and numbers. Everything
 * they do is AVLTroopShip's (sailing, docking, boarding, landing, the hull's health, multiplayer, saved games); what
 * differs is asked of the ship by kind (AVLTroopShip::ShipKind and the virtuals beside it, as the galleon's) and by
 * plan (AVLTroopShip::Plan: FVLShipPlan, from the deck file each model's script writes).
 *
 *   THE HULK (AVLTransport, kind 2; SM_Transport, Tools/blender/assets/transport.py, VLTransportDeck.inl):
 *     "holds a lot of troops and is slower than a regular boat". 48 soldiers (twice the troop ship's 24) on one long
 *     main deck, the heroes on its stern castle besides; it cruises at 70% of the troop ship's pace and turns slower;
 *     a hull of 4000; no weapons. TWO ENTRY PORTS a side: docked, a gangplank drops from each that reaches the ground
 *     and its troops board and come off by both, each its own file (twice as fast); a berth where only one reaches the
 *     ground is taken only if there is none where both do, and then it lays the one.
 *   THE SCOUT BOAT (AVLScoutBoat, kind 3; SM_ScoutBoat, Tools/blender/assets/scoutboat.py, VLScoutBoatDeck.inl):
 *     "holds 5 troops, small and quick". 5 places; a hero aboard takes one of them (it has no stern castle); 140% of the
 *     troop ship's pace and nimble; a hull of 1500; it sees 1.6 times as far as the other ships (110 m: more than a
 *     watch tower); no weapons.
 *
 * Their decks are stormed as every ship's (2026-12-02; VLTroopShipBoarding.cpp, by each one's own deck: AVLTroopShip::
 * DeckWalk), up to its room (a scout boat with 2 aboard takes 3 boarders), and taken when nobody of its side is left aboard.
 * Bought at the harbour (UVLHarbours::Offers). Console: vl.Ship spawn transport|scout [team] [X Y [Yaw]].
 */
UCLASS()
class SOVEREIGNREALMS_API AVLTransport : public AVLTroopShip
{
	GENERATED_BODY()

public:
	AVLTransport();

	virtual uint8 ShipKind() const override { return 2; }
	virtual int32 GetCapacity() const override;
	virtual float GetMaxHealth() const override { return HullHealth; }
	virtual const TCHAR* KindName() const override { return TEXT("Hulk"); }
	virtual const TCHAR* HullMeshPath() const override { return TEXT("/Game/Voxel/Meshes/SM_Transport.SM_Transport"); }
	virtual void PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const override;
	virtual const FVLShipPlan& Plan() const override { return KindPlan(); }
	static const FVLShipPlan& KindPlan();

	// ---- the rules
	static constexpr float HullHealth = 4000.f;        // (the troop ship: 3200)
	static constexpr float CruiseShare = 0.7f;         // of the troop ship's cruise and acceleration (1080 cm/s: 756)
	static constexpr float TurnDegrees = 30.f;         // a second at full way (the troop ship: 45), and twice that lying still
	static constexpr int32 GoldBase = 320;             // before VLRules::PriceScale: 400 gold + 200 food (the troop ship: 300 + 150)
	static constexpr int32 FoodBase = 160;
	static FVLCost Cost();
};

UCLASS()
class SOVEREIGNREALMS_API AVLScoutBoat : public AVLTroopShip
{
	GENERATED_BODY()

public:
	AVLScoutBoat();

	virtual uint8 ShipKind() const override { return 3; }
	virtual int32 GetCapacity() const override;
	virtual float GetMaxHealth() const override { return HullHealth; }
	virtual const TCHAR* KindName() const override { return TEXT("Scout Boat"); }
	virtual const TCHAR* HullMeshPath() const override { return TEXT("/Game/Voxel/Meshes/SM_ScoutBoat.SM_ScoutBoat"); }
	virtual void PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const override;
	virtual const FVLShipPlan& Plan() const override { return KindPlan(); }
	static const FVLShipPlan& KindPlan();

	// ---- the rules
	static constexpr float HullHealth = 1500.f;
	static constexpr float CruiseShare = 1.4f;         // of the troop ship's cruise (1080 cm/s: 1512); it gathers way 1.5 times as fast
	static constexpr float TurnDegrees = 70.f;         // a second at full way (the troop ship: 45), 130 lying still
	static constexpr float Sight = 1.6f;               // times a ship's view (vl.Fog.ShipScale 2: 69 m; this: 110 m. A watch tower: 43 to 54 m)
	static constexpr int32 GoldBase = 100;             // before VLRules::PriceScale: 125 gold + 50 food
	static constexpr int32 FoodBase = 40;
	static FVLCost Cost();
};

namespace VLFleetKinds
{
	/** The class of a kind of ship (AVLTroopShip::ShipKind: 0 the troop ship, 1 the galleon, 2 the Hulk, 3 the scout boat). */
	SOVEREIGNREALMS_API UClass* ClassOf(uint8 Kind);
	/** The plan of a kind (its class's). */
	SOVEREIGNREALMS_API const FVLShipPlan& PlanOf(uint8 Kind);
	/** The host's: a ship of that kind for a side at a free berth within Radius of Near (found and lain alongside by the
	 *  kind's own plan), or null: none free. Not paid for (the harbour sells them: UVLHarbours). */
	SOVEREIGNREALMS_API AVLTroopShip* SpawnAtBerth(const UObject* WorldContext, uint8 Kind, int32 Team, const FVector& Near, float Radius = 4500.f);
	/** vl.Ship spawn <transport|hulk|scout|galleon|troop> [team] [X Y [Yaw]] (Args after the verb). */
	SOVEREIGNREALMS_API void SpawnCommand(UWorld* World, const TArray<FString>& Args);
}
