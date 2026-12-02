#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLBattle.h"
#include "VLDock.generated.h"

class AVLTroopShip;
struct FVLBerth;

/**
 * THE HARBOUR (2026-12-01, the owner: "the dock should allow you to repair or rebuy your ship"; "the green hut at the
 * dock should be what we click to replace our ships and also buy other ships").
 *
 * A side's harbour is its harbour hut, SM_Port_Warehouse (Tools/blender/assets/ports.py: the timber store with the
 * green roof, the striped awning and the anchor banner on the quay), and its pier, the level's Dock (tagged Name:Dock,
 * Team:<side>). Whose a hut is: the side of the nearest pier with a Team tag (within HutToPier), else of the nearest
 * castle. A pier with no hut by it is a harbour of its own (The Realm, Crownfall: no hut there). Both the hut and the
 * pier are clicked to open it (the hut is tagged Selectable when play begins; the pier always was).
 *
 * The overview: a left click on one's own hut (or pier) selects it, and the Harbour panel takes the selection panel's
 * place (AVLHUD::DrawHarbourPanel, VLTroopShipHUD.cpp): its ships within reach with their hulls and a Repair button
 * each, and Buy (Replace when the side has no ship left). Disabled buttons say why.
 *
 *   REPAIR   a ship of the side, afloat, damaged, whose middle is within Reach of the hut or the pier: its hull whole
 *            again at once, for RepairGoldPerHp gold a point of health it lacks (at least RepairMinGold): half the
 *            castle corners' rate, so a hull mended from nothing costs about half a new ship's gold.
 *   BUY      a new troop ship at a free berth by the pier (UVLFleet::FindBerth within BerthRadius, alongside it as the
 *            level's own are put: UVLFleet::Snug, SpawnShip), for ShipCost(); at most MaxShips afloat a side, the
 *            starting ones included.
 *
 * Multiplayer: the joining player's asks go to the host (AVLPlayerController::ServerHarbour), which checks whose the
 * harbour and the ship are and does the same as the single-player game; a new ship replicates as the level's own do.
 * The enemy commander's ferry (VLAIFerry.cpp) buys a new ship here once its own is lost, when it can pay (AIRebuy).
 * Saved games: the ships (bought ones too) and their hulls are saved with the fleet (VLSave.cpp).
 * Console: vl.Harbour (VLDock.cpp).
 */
struct FVLHarbour
{
	TWeakObjectPtr<AActor> Hut;     // the harbour hut, or null (a pier with no hut by it)
	TWeakObjectPtr<AActor> Pier;    // the side's pier (the level's Dock), or null
	int32 Team = -1;
	/** Where its ships are bought (the pier, else the hut), and whose hulls are near enough to be mended. */
	FVector At = FVector::ZeroVector;
	/** What is clicked to open it: the hut, else the pier. */
	AActor* Clickable() const { return Hut.IsValid() ? Hut.Get() : Pier.Get(); }
};

/** Why a harbour's Buy or Repair cannot be done now (None: it can). */
enum class EVLHarbourNo : uint8 { None, NoHarbour, NotYours, NotPlaying, Gold, Food, Cap, NoBerth, NoShip, NotDamaged, OutOfReach };

UCLASS()
class SOVEREIGNREALMS_API UVLHarbours : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLHarbours* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	// ---- the rules
	/** Ships a side may have afloat, the starting ones included. */
	static constexpr int32 MaxShips = 3;
	/** A new troop ship: 240 gold + 120 food before VLRules::PriceScale (300 + 150): a little more than the Siege
	 *  Workshop's gold, and food as a few troops'. */
	static FVLCost ShipCost();
	/** Gold a point of hull health a ship lacks (half VLRules::CornerRepairGoldPerHp: a hull mended from nothing, 3200,
	 *  costs 160, about half a new ship's gold), at least RepairMinGold. */
	static constexpr float RepairGoldPerHp = 0.05f;
	static constexpr int32 RepairMinGold = 10;
	static FVLCost RepairCost(const AVLTroopShip* Ship);
	/** cm from a ship's middle to the hut or the pier (their boxes) within which it is mended: a ship docked there or
	 *  lying off it (AVLTroopShip::DockRange). */
	static float Reach();
	/** cm round the pier (or the hut) a bought ship's berth is looked for in. */
	static constexpr float BerthRadius = 4500.f;
	/** A hut belongs to the side of the pier with a Team tag nearest it within this (cm), else of the nearest castle. */
	static constexpr float HutToPier = 8000.f;

	// ---- the harbours of the level
	const TArray<FVLHarbour>& GetHarbours();
	/** The harbour whose hut or pier that actor is, or INDEX_NONE. */
	int32 IndexOf(const AActor* Actor);
	/** The first harbour of a side, or INDEX_NONE. */
	int32 HarbourOf(int32 Team);
	/** A side's ships afloat. */
	int32 CountShips(int32 Team) const;
	/** Is the ship within Reach of the harbour (its hut or its pier)? */
	bool InReach(int32 Harbour, const AVLTroopShip* Ship);
	/** The side's ships afloat within Reach of the harbour (damaged or not), nearest first. */
	void ShipsInReach(int32 Harbour, TArray<AVLTroopShip*>& Out);

	// ---- what can be done (the interface asks every frame: the berth is looked for twice a second at most)
	EVLHarbourNo CanBuy(int32 Harbour, int32 Team, FVLBerth* OutBerth = nullptr);
	EVLHarbourNo CanRepair(int32 Harbour, int32 Team, const AVLTroopShip* Ship);
	/** What the panel says under a disabled button. */
	static FString Why(EVLHarbourNo No);

	// ---- the host's (and the single-player game's): paid for here (bQuiet: no alert, the AI's)
	AVLTroopShip* Buy(int32 Harbour, int32 Team, bool bQuiet = false);
	bool Repair(int32 Harbour, int32 Team, AVLTroopShip* Ship, bool bQuiet = false);
	/** The interface's: done here, or the joining game asks the host (AVLPlayerController::ServerHarbour). */
	void AskBuy(int32 Harbour);
	void AskRepair(int32 Harbour, AVLTroopShip* Ship);
	/** The host: what the joining player asked (Ask 0 buy, 1 repair), the harbour by its hut or pier. */
	void NetAsk(int32 Team, uint8 Ask, AActor* HarbourActor, AVLTroopShip* Ship);

	/** The enemy commander (VLAIFerry.cpp): its ship lost, a new one at its harbour once it can pay (tried every few
	 *  seconds, the first time a while after the loss). Returns the ship bought, or null. */
	AVLTroopShip* AIRebuy(int32 Team);

private:
	void Scan();
	bool bScanned = false;
	TArray<FVLHarbour> Harbours;
	/** The sea's height (from the level's ships, or their marks), for a ship bought before the chart is made. */
	float SeaZ = 0.f;
	bool bHaveSeaZ = false;
	/** Per harbour: the free berth last found, and when (CanBuy). */
	struct FBerthMemo { double At = -100.0; bool bOk = false; FVector2D Lie = FVector2D::ZeroVector; float Yaw = 0.f; };
	TArray<FBerthMemo> Berths;
	bool FreeBerth(int32 Harbour, FVector2D& OutLie, float& OutYaw, bool bFresh);
	/** cm on the ground plane from P to the harbour's hut or pier (their boxes). */
	float DistanceTo(int32 Harbour, const FVector& P);
	/** AIRebuy: per side, when it was first seen without a ship, and when it last tried. */
	double AINoShipSince[2] = { -1.0, -1.0 };
	double AILastTry[2] = { -100.0, -100.0 };
};
