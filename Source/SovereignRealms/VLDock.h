#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLBattle.h"
#include "VLDock.generated.h"

class AVLTroopShip;
struct FVLBerth;
struct FVLSavedShipOrder;

/**
 * THE HARBOUR (2026-12-01, the owner: "the dock should allow you to repair or rebuy your ship"; "the green hut at the
 * dock should be what we click to replace our ships and also buy other ships").
 *
 * A side's harbour is its harbour house (the hut) and its pier, the level's Dock (tagged Name:Dock, Team:<side>).
 * WHAT MAKES AN ACTOR THE HUT (keep one of these when a map's harbour is rebuilt): the actor tag "HarbourHouse" or
 * "HarbourHouse:<side>" (0 the player's, 1 the enemy's: whose it is, said outright), the preferred way; else a static
 * mesh actor whose mesh is SM_Port_Warehouse (today's hut, Tools/blender/assets/ports.py: the timber store with the
 * green roof, the striped awning and the anchor banner on the quay) or is named SM_HarbourHouse*. Whose a hut with no
 * side in its tag is: the side of the nearest pier with a Team tag (within HutToPier), else of the nearest castle.
 * A pier with no hut by it is a harbour of its own (Kingsford, Crownfall: no hut there). Both the hut and the pier are
 * clicked to open it (the hut is tagged Selectable when play begins; the pier always was).
 *
 * The overview: a left click on one's own hut (or pier) selects it, and the Harbour panel takes the selection panel's
 * place (AVLHUD::DrawHarbourPanel, VLTroopShipHUD.cpp): its ships within reach with their hulls and a Repair button
 * each, and Buy (Replace when the side has no ship left). Disabled buttons say why.
 *
 *   REPAIR   a ship of the side, afloat, damaged, whose middle is within Reach of the hut or the pier: paid at once,
 *            RepairGoldPerHp gold a point of health it lacks (at least RepairMinGold): half the castle corners' rate,
 *            so a hull mended from nothing costs about half a new ship's gold. MENDED OVER TIME (2026-12-10, the owner:
 *            "the boat docks, gets its full health back, and makes boats unkillable while they're docked"; it was
 *            whole at once, and the enemy's fleet, FVLCommander::FleetMend, bought it again whenever its ship lying at
 *            home was hurt, so a docked ship under fire never went down): MendPerSecond points a second while it
 *            lies within reach (TickMending, the host's), held while it is under fire (struck within MendCalmSeconds)
 *            or away from the harbour, the rest kept for it (AVLTroopShip::GetMendLeft, replicated); gone if it sinks.
 *            A ship already being mended is asked no more (Mending) until it is hurt past what it has paid for.
 *   BUY      a new ship of a kind the harbour sells (Offers(): one entry a kind, its price, its build time, its cap; the
 *            panel has a Buy button for each), for its price, paid at once. It is BUILT first (2026-12-02, the owner: "the
 *            boat should have a construction time"): FVLShipOffer::BuildSeconds (Scout Boat 25 s, troop ship 40, Hulk 50,
 *            Galleon 75) times vl.Ship.BuildScale (0: at once). One ship builds at a time a harbour; more buys queue
 *            behind it (FVLShipOrder, at most MaxQueue). Built, it is launched (Launch) in a free slip of the harbour
 *            (UVLFleet::FindBerth within BerthRadius gives the slips first, FVLSlip; a harbour without slips: a free
 *            berth by the pier, UVLFleet::Snug), SpawnShip; every slip taken: on open water off the pier,
 *            UVLFleet::GoalNear, never at another berth there; nowhere at all: it waits, finished, and is tried again
 *            every few seconds). At most MaxShips a side, afloat, being built and queued together (every kind, the
 *            starting ones included), and at most its own Cap of that kind.
 *   CANCEL   an order of the queue: its price back in full while it waits, CancelShare (VLBuild::CancelRefund, a
 *            building site's rule: 75%) of it once its building has begun.
 *
 * Multiplayer: the joining player's asks (buy, repair, cancel) go to the host (AVLPlayerController::ServerHarbour), which
 * checks whose the harbour and the ship are and does the same as the single-player game; a new ship replicates as the
 * level's own do; the queues reach the joining game through the game state (AVLGameState::ShipBuilds), as the
 * buildings' progress does.
 * The enemy commander's ferry (VLAIFerry.cpp) orders a new ship here once its own is lost, when it can pay (AIRebuy);
 * its fleet (VLAIFleet.cpp) orders the other kinds. Both count the ships it has on order (CountQueued).
 * Saved games: the ships (bought ones too) and their hulls are saved with the fleet, the queues with their progress
 * (SaveOrders / RestoreOrders; VLSave.cpp).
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

/** A kind of ship the harbour sells (UVLHarbours::Offers): a Buy button of the panel each. A new kind: one more entry. */
struct FVLShipOffer
{
	FString Name;                           // "Troop Ship"
	FString Blurb;                          // what its button's card says of it
	FVLCost Cost;
	/** Ships of this kind a side may have afloat; every kind together: UVLHarbours::MaxShips. */
	int32 Cap = 3;
	/** What is put out: AVLTroopShip::ShipKind (0 the troop ship, 1 the galleon: UVLFleet::SpawnShip). */
	uint8 Kind = 0;
	/** Seconds it takes to build at the harbour (times vl.Ship.BuildScale). Set beside its price in Offers(). */
	float BuildSeconds = 30.f;
};

/** A ship on order at a harbour (the host's; the joining game's copy: AVLGameState::ShipBuilds). The first of its
 *  harbour in UVLHarbours' list is the one being built; the others wait their turn. */
struct FVLShipOrder
{
	int32 Id = 0;               // (its own number: what Cancel names; the joining game asks by its low byte)
	int32 Harbour = INDEX_NONE;
	int32 Team = -1;
	int32 Offer = 0;            // UVLHarbours::Offers()
	FVLCost Paid;               // (what Cancel gives back, in full or CancelShare of it)
	float Frac = 0.f;           // built, 0..1 (1: finished, waiting for a free place to be launched)
	bool bQuiet = false;        // (the AI's: no alerts)
	/** The joining game's copy: the seconds the host says are left. */
	float NetLeft = -1.f;
	/** Finished with nowhere to put it: when it is tried again (game seconds). */
	double RetryAt = -1.0;
};

/** Why a harbour's Buy or Repair cannot be done now (None: it can). */
enum class EVLHarbourNo : uint8 { None, NoHarbour, NotYours, NotPlaying, Gold, Food, Cap, NoBerth, NoShip, NotDamaged, OutOfReach, Busy, Mending };

UCLASS()
class SOVEREIGNREALMS_API UVLHarbours : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLHarbours* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	// ---- the rules
	/** Ships a side may have afloat, every kind together, the starting ones included. */
	static constexpr int32 MaxShips = 3;
	/** Ships on order a harbour (the one being built and those waiting): more is "Harbour busy". */
	static constexpr int32 MaxQueue = 3;
	/** Share of the price a cancelled order gives back once its building has begun (a building site's: 75%); one still
	 *  waiting its turn gives back all of it. */
	static float CancelShare();
	/** vl.Ship.BuildScale: the build times' factor (0: a ship ordered is launched at once). */
	static float BuildScale();
	/** Seconds a kind takes to build now (its BuildSeconds times BuildScale). */
	static float BuildTime(int32 Offer);
	/** The kinds of ship sold, in the panel's order. The troop ship: 240 gold + 120 food before VLRules::PriceScale
	 *  (300 + 150): a little more than the Siege Workshop's gold, and food as a few troops'. */
	static const TArray<FVLShipOffer>& Offers();
	/** The price of a kind (Offers()[Offer]; the troop ship's by default). */
	static FVLCost ShipCost(int32 Offer = 0);
	/** Gold a point of hull health a ship lacks (half VLRules::CornerRepairGoldPerHp: a hull mended from nothing, 3200,
	 *  costs 160, about half a new troop ship's gold; a galleon's 4800, 240), at least RepairMinGold. */
	static constexpr float RepairGoldPerHp = 0.05f;
	static constexpr int32 RepairMinGold = 10;
	static FVLCost RepairCost(const AVLTroopShip* Ship);
	/** (2026-12-10) A repair is mended over time (REPAIR above): hull points a second (a troop ship's whole hull in 32 s,
	 *  a galleon's in 48), held while the ship was struck within MendCalmSeconds or lies out of the harbour's reach. */
	static constexpr float MendPerSecond = 100.f;
	static constexpr float MendCalmSeconds = 6.f;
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
	/** A side's ships afloat (Offer >= 0: of that kind only). */
	int32 CountShips(int32 Team, int32 Offer = INDEX_NONE) const;
	/** A side's ships on order at all its harbours, being built or waiting (Offer >= 0: of that kind only; Kind >= 0:
	 *  of that AVLTroopShip::ShipKind). They count toward MaxShips and the kinds' caps. */
	int32 CountQueued(int32 Team, int32 Offer = INDEX_NONE, int32 Kind = INDEX_NONE);
	/** A harbour's orders, the one being built first (the joining game: as the host last said). */
	void GetOrders(int32 Harbour, TArray<FVLShipOrder>& Out);
	/** Seconds an order has left (the first of its harbour's; one waiting: its own time and those before it). */
	float SecondsLeft(const FVLShipOrder& Order);
	/** What cancelling it gives back now (all of it while it waits; CancelShare once begun). */
	static FVLCost RefundOf(const FVLShipOrder& Order);
	/** Is the ship within Reach of the harbour (its hut or its pier), or lying in one of its slips? */
	bool InReach(int32 Harbour, const AVLTroopShip* Ship);
	/** The side's ships afloat within Reach of the harbour (damaged or not), nearest first. */
	void ShipsInReach(int32 Harbour, TArray<AVLTroopShip*>& Out);

	// ---- what can be done (the interface asks every frame: the berth is looked for twice a second at most)
	EVLHarbourNo CanBuy(int32 Harbour, int32 Team, int32 Offer = 0);
	EVLHarbourNo CanRepair(int32 Harbour, int32 Team, const AVLTroopShip* Ship);
	/** What the panel says under a disabled button. */
	static FString Why(EVLHarbourNo No);

	// ---- the host's (and the single-player game's): paid for here (bQuiet: no alert, the AI's)
	/** Pays and puts a ship of kind Offer on order at the harbour (launched when built: Launch). Its order's Id, or
	 *  INDEX_NONE: refused (CanBuy says why). */
	int32 Buy(int32 Harbour, int32 Team, int32 Offer = 0, bool bQuiet = false);
	/** An order taken off the queue, its price given back (RefundOf). False: no such order of that side's. */
	bool Cancel(int32 Harbour, int32 Team, int32 OrderId, bool bQuiet = false);
	bool Repair(int32 Harbour, int32 Team, AVLTroopShip* Ship, bool bQuiet = false);
	/** The side an Ask is for: this game's player's, or (dev mode's control switch) the harbour's own if the switch gives it. */
	int32 AskerOf(int32 Harbour);
	/** The interface's: done here, or the joining game asks the host (AVLPlayerController::ServerHarbour). */
	void AskBuy(int32 Harbour, int32 Offer = 0);
	void AskCancel(int32 Harbour, int32 OrderId);
	void AskRepair(int32 Harbour, AVLTroopShip* Ship);
	/** The host: what the joining player asked (Ask 0 buy a ship of kind Offer, 1 repair Ship, 2 cancel the order whose
	 *  Id's low byte is Offer), the harbour by its hut or pier. */
	void NetAsk(int32 Team, uint8 Ask, uint8 Offer, AActor* HarbourActor, AVLTroopShip* Ship);

	/** The enemy commander (VLAIFerry.cpp): its ship lost, a new one ordered at its harbour once it can pay (tried every
	 *  few seconds, the first time a while after the loss; not while it has one on order). True: ordered (its ferry
	 *  finds the ship once it is launched). */
	bool AIRebuy(int32 Team);

	// ---- saved games (VLSave.cpp): every order with its progress
	void SaveOrders(TArray<FVLSavedShipOrder>& Out) const;
	void RestoreOrders(const TArray<FVLSavedShipOrder>& In);

private:
	void Scan();
	/** The host's: the orders built on (twice ... ten times a second, by the world's game time: paused, nothing). */
	void TickOrders();
	/** The host's: the ships' repairs under way, mended a step (from TickOrders). */
	void TickMending(float Dt);
	/** A finished order's ship put out at its harbour (the old Buy's spawning): the ship, or null (no place: it waits). */
	AVLTroopShip* Launch(const FVLShipOrder& Order);
	/** The joining game: Orders from the host's copy (AVLGameState::ShipBuilds); the host: Orders into it. */
	void PullNetOrders();
	void PushNetOrders();
	TArray<FVLShipOrder> Orders;
	int32 NextOrderId = 1;
	double LastTick = -1.0;
	double LastLaunchTry = -100.0;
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
