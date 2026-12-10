#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"
#include "Engine/TimerHandle.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLTroopShip.generated.h"

class AVLKing;
class APlayerController;
class UStaticMeshComponent;
enum class EVLNetShipAsk : uint8;

/** Multiplayer (VLNet.h): a place of a troop ship's deck as the joining game is told of it. */
USTRUCT()
struct FVLShipSeat
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AVLKing> Unit = nullptr;

	UPROPERTY()
	uint8 Place = 0;

	/** On the ship (or on its gangplank), not only on the way to it. */
	UPROPERTY()
	bool bAboard = false;

	bool operator==(const FVLShipSeat& O) const { return Unit == O.Unit && Place == O.Place && bAboard == O.bAboard; }
};

/** ... where it lies and how it goes (eased toward in the joining game, between the host's updates). */
USTRUCT()
struct FVLShipPose
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 At;

	UPROPERTY()
	FVector_NetQuantize10 Velocity;

	UPROPERTY()
	float Yaw = 0.f;

	bool operator==(const FVLShipPose& O) const { return At == O.At && Velocity == O.Velocity && Yaw == O.Yaw; }
};

/** ... and what it is doing, for the joining game's panel, buttons and course line. */
USTRUCT()
struct FVLShipState
{
	GENERATED_BODY()

	/** 1 landed (the gangplank out), 2 docking, 4 under sail, 8 on patrol, 16 a berth in reach (the dock button),
	 *  32 a second gangplank out (LandPoint2), 64 the first gangplank is at the fore entry port (a ship with two) */
	UPROPERTY()
	uint8 Flags = 0;

	UPROPERTY()
	int8 Team = 0;

	UPROPERTY()
	int8 LandSide = 1;

	/** points of its course after the leg under way, or of its patrol */
	UPROPERTY()
	uint8 NumPoints = 0;

	UPROPERTY()
	FVector_NetQuantize10 LandPoint;

	UPROPERTY()
	FVector_NetQuantize10 DockLand;

	/** The foot of the second gangplank (Flags 32). */
	UPROPERTY()
	FVector_NetQuantize10 LandPoint2;

	UPROPERTY()
	float Speed = 0.f;

	/** GetCourse without where it is now (a patrol: its loop) */
	UPROPERTY()
	TArray<FVector_NetQuantize> Course;

	bool operator==(const FVLShipState& O) const
	{
		return Flags == O.Flags && Team == O.Team && LandSide == O.LandSide && NumPoints == O.NumPoints && LandPoint == O.LandPoint && DockLand == O.DockLand
			&& LandPoint2 == O.LandPoint2 && Speed == O.Speed && Course == O.Course;
	}
};

/** A place a troop ship can lie with its side to the land and its gangplank out. */
struct FVLBerth
{
	FVector2D At = FVector2D::ZeroVector;       // the ship's middle (a cell of the chart off the shore: UVLFleet::Snug brings it alongside)
	float Yaw = 0.f;
	FVector2D Shore = FVector2D::ZeroVector;    // toward the land
	FVector Land = FVector::ZeroVector;         // the ground its gangplank goes to
	/** (2026-12-02) A harbour's slip (UVLFleet::GetSlips) or INDEX_NONE: At is then where it lies in the slip (no Snug),
	 *  Yaw its bow toward the quay, Mouth where it lines up before gliding in. */
	int32 Slip = INDEX_NONE;
	FVector2D Mouth = FVector2D::ZeroVector;
};

/**
 * (2026-12-02, the owner: "the boats should dock parallel with the extended wood planks because how else would three
 * boats fit at one time? ... The dock animation would essentially just have them animate into that slot, and then when
 * they're leaving, they'll animate out.") A SLIP of a harbour: the water between two of its finger piers (or between the
 * T pier and a finger, or outside the last finger), where a ship lies along the fingers, its bow toward the quay. Laid
 * by Tools/ue/dress_harbours.py as a TargetPoint tagged HarbourSlip (SlipW:<cm>, SlipLen:<cm>, SlipSide:<+-1>) at the
 * middle of the slip's head on the quay's edge, turned out to sea.
 */
struct FVLSlip
{
	FVector2D Head = FVector2D::ZeroVector;     // the middle of its head, on the quay's edge
	FVector2D Axis = FVector2D(1.f, 0.f);       // out to sea along it
	float HalfW = 450.f;                        // half its clear water (pile face to pile face)
	float Len = 2200.f;                         // its fingers' length
	int32 Side = 1;                             // the finger the gangplank goes to: +1 to Axis's right (-Axis.Y, Axis.X), -1 its left
	float Z = 0.f;                              // the quay's height at its head
	/** Its right, across it. */
	FVector2D Right() const { return FVector2D(-Axis.Y, Axis.X); }
	/** Along it (cm out from the head) and across it (cm, + right) of a point. */
	float AlongOf(const FVector2D& P) const { return FVector2D::DotProduct(P - Head, Axis); }
	float AcrossOf(const FVector2D& P) const { return FVector2D::DotProduct(P - Head, Right()); }
};

/**
 * (2026-12-01) A kind of ship's own plan, in its own space (cm: +X the bow, Z up from the waterline): what its model's
 * script wrote to its deck file (VLTroopShipDeck.inl; the Hulk's and the scout boat's: VLFleetKinds.*). The ship lands,
 * lays its gangplank, is clicked, struck and kept clear of by ITS plan (AVLTroopShip::Plan); the chart of the water and
 * its routes keep the troop ship's (the biggest footprint but for the Hulk's half metre of beam).
 */
struct FVLShipPlan
{
	float SternX = 0.f, StemX = 0.f, HalfBeam = 0.f, Draught = 0.f, RailZ = 0.f, MastZ = 0.f;
	/** The entry ports: one each side at GateX, on the bulwark's line (+-GateY), its sill at GateZ. */
	float GateX = 0.f, GateY = 0.f, GateZ = 0.f;
	/** A ship with TWO entry ports a side (the Hulk): the second at Gate2X. A gangplank from each on the land's side. */
	bool bTwoGates = false;
	float Gate2X = 0.f;
	/** The pointer's boxes: the hull up to TopZ (its castles), and its mast with its sail. */
	float TopZ = 520.f;
	FVector SailMin = FVector::ZeroVector, SailMax = FVector::ZeroVector;
};

/**
 * (2026-12-02) Where troops can walk on a kind's deck when it is stormed (VLTroopShipBoarding.cpp), in its own space (cm):
 * the main deck, and a raised castle at either end reached only by its stairs (the stern castle's on the -Y side, a
 * forecastle's on +Y). From each kind's deck file (VLTroopShipDeck.inl, VLGalleonDeck.inl, VLTransportDeck.inl,
 * VLScoutBoatDeck.inl) and its model's script (the castles' fronts and stairs): AVLTroopShip::DeckWalk.
 */
struct FVLDeckWalk
{
	float MainZ = 150.f;
	float MainX0 = -1.e6f, MainX1 = 1.e6f, MainHalfY = 245.f;     // the main deck's ends (where no castle is) and its half width
	float BowX = 1.e6f, BowHalfY = 0.f;                         // beyond BowX (no forecastle) the deck narrows to BowHalfY
	bool bStern = false;                                        // a stern castle: x < SternFront
	float SternFront = 0.f, SternZ = 0.f, SternMinX = 0.f, SternHalfY = 0.f, SternStairY = 0.f, SternStairLo = 0.f;
	FVector2D SternFoot = FVector2D::ZeroVector, SternTop = FVector2D::ZeroVector;
	float MizzenX = 0.f, MizzenHalf = 0.f;                      // a mast on the stern castle (0: none)
	bool bFore = false;                                         // a forecastle: x >= ForeAft
	float ForeAft = 0.f, ForeZ = 0.f, ForeMaxX = 0.f, ForeHalfY = 0.f, ForeNarrowX = 1.e6f, ForeNarrowHalfY = 0.f, ForeStairY = 0.f, ForeStairLo = 0.f;
	FVector2D ForeFoot = FVector2D::ZeroVector, ForeTop = FVector2D::ZeroVector;
	float MastX = 0.f, MastHalf = 0.f;                          // the main mast on the main deck (gone round)
};

/**
 * The troop ship (SM_TroopShip, Tools/blender/assets/troopship.py): a war cog that takes a platoon and the heroes
 * aboard at a quay or a shore, carries them across the water and puts them ashore again.
 *
 *   BOARD    select troops, right click the ship (the hero view: Alt + click it): they walk to the foot of its
 *            gangplank and go up it one after another. Aboard a unit is garrisoned in the ship (AVLKing::GarrisonIn,
 *            as on a watch tower's lookout): it stands at a place of its own on the deck, rides with the ship, takes
 *            no orders and chases nobody; archers aboard shoot from the deck. A blade reaches them only by storming the
 *            deck while the ship lies landed (THE DECK AS GROUND below, VLTroopShipBoarding.cpp).
 *            Room: Capacity troops (the main deck and the forecastle) and the heroes (King David, Jonathan) on the
 *            stern castle, who take no soldier's place.
 *   SAIL     click the ship (it is the selection), right click the water (or the minimap): it sails there round the
 *            land (its own chart of the water, UVLFleet), never over ground, rocks, a pier or under a bridge.
 *            Shift + right click: one more point of its course, sailed in order (the troops' Shift pathway).
 *            P, then a click on the water: it patrols between where it lies and there, round and round (Shift +
 *            click: one more point of the loop), until its next order: the troops' Patrol, never onto land.
 *   DOCK     within DockRange of a place it can lie alongside (a quay or a shore with ground a gangplank reaches) a
 *            dock button shows over that place and in its panel: a click and it swings its side to the land and
 *            slides into the berth in one quick eased move, and the gangplank drops. A right click on a shore or a
 *            quay sails there and docks the same way. At a harbour (2026-12-02) it docks in a free SLIP between the
 *            finger piers (FVLSlip): it lines up at the slip's mouth and glides straight in, bow first; sent off again,
 *            it glides straight out astern to the mouth before it turns and sails.
 *   UNLOAD   docked (LANDED: the gangplank is out), the panel's Unload button arms the Unload pick (the system
 *            pointer gives way to the Unload pointer, AVLHUD::DrawUnloadCursor): a left click on ground they can walk
 *            to sends everyone down the gangplank, one after another, each on to its own place of a formation there
 *            (Esc / a right click: no unload). The AI's ferry (Unload()) lands them in a block beyond the gangplank.
 *            They step off it only onto a clear spot, so nobody lands on another. At sea nobody leaves. Nobody
 *            aboard can be selected (the ship can): UVLCommand::Select, AVLKing::PickAt.
 *
 * It is no building and nobody's target: it cannot be attacked or sunk (the units aboard can be shot at).
 *
 * Where ships come from (UVLFleet, when play starts):
 *   - an actor tagged "TroopShip" (the player's), "TroopShip:0" or "TroopShip:1" (that team's): a ship takes its
 *     place (its location is the ship's pivot, on the waterline; its yaw the ship's, bow along +X). If the actor is
 *     a static mesh actor it is hidden: a level places SM_TroopShip itself there, so the ship shows in the editor.
 *   - a level without any, with ships moored at its piers (actors tagged "Moored": Realm v2, v3): a troop ship at a
 *     berth by each of them, alongside the nearest quay, its side to the land. Whose it is: the moored ship's cloth.
 * Console: vl.Ship (see VLTroopShip.cpp).
 */
UCLASS()
class SOVEREIGNREALMS_API AVLTroopShip : public AActor
{
	GENERATED_BODY()

public:
	AVLTroopShip();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Whose it is (UVLBattle::Player / Enemy): the enemy's has red cloth. */
	void SetTeam(int32 InTeam);
	int32 GetTeam() const { return Team; }

	// ---- (2026-12-01) its plan by kind, and what the Hulk and the scout boat do differently (VLFleetKinds.*)
	/** This ship's plan (the troop ship's unless its kind has its own). */
	virtual const FVLShipPlan& Plan() const { return TroopShipPlan(); }
	static const FVLShipPlan& TroopShipPlan();
	/** The plan of a ship, or the troop ship's for none. */
	static const FVLShipPlan& PlanOf(const AVLTroopShip* Ship) { return Ship ? Ship->Plan() : TroopShipPlan(); }
	/** Gangplanks out: 0 not landed, 1, or 2 (a ship with two entry ports a side, both reaching the ground). */
	int32 NumPlanks() const { return bLanded ? (bLand2 ? 2 : 1) : 0; }
	/** The foot of the second gangplank (while NumPlanks() is 2). */
	FVector GetLandPoint2() const { return LandPoint2; }
	/** The foot of gangplank Index (0, 1), on the ground. */
	FVector PlankFoot(int32 Index) const { return Index == 1 && bLand2 ? LandPoint2 : LandPoint; }
	/** It sees this many times a ship's view (vl.Fog.ShipScale; the scout boat: more). */
	float SightScale = 1.f;
	/** The heroes take a soldier's place aboard (a ship with no stern castle: the scout boat). */
	bool bHeroesAsTroops = false;

	// ---- the troops
	/** Soldiers it takes (the heroes stand on the stern castle and take none of these). */
	static int32 Capacity();
	/** Those of Units of its side that it has room for walk to its gangplank and go aboard; the others stay. Returns
	 *  how many set out. Not landed: nobody (an alert says so). */
	int32 OrderBoard(const TArray<AVLKing*>& Units, bool bRun);
	/** Everyone aboard goes down the gangplank, one after another, and on to a place of its own of a formation at To
	 *  (the Unload pick's spot), or without To of a block a few steps beyond the gangplank, facing inland. Returns how
	 *  many; 0 if it is not landed. (The joining game: asked of the host.) */
	int32 Unload(const FVector* To = nullptr);
	/** Could its troops be sent to that point of the ground (ground of the land its gangplank is on)? */
	bool CanUnloadTo(const FVector& Ground) const;

	// ---- the Unload pick (the panel's Unload button: UVLCommand's EVLArm::Unload; AVLKing::OverviewCommands takes
	// the clicks, AVLHUD::DrawShipUnloadPick draws the pointer and lets it go when the ship is no longer landed or selected)
	/** Arms the pick for the selected ship (landed, with anyone aboard). False: nothing to unload. */
	static bool BeginUnloadPick(const UObject* WorldContext);
	/** The ground under the pointer for the pick, and whether its troops can be sent there. */
	static bool UnloadPickAt(AVLKing* Commander, APlayerController* PC, const FVector2D& Point, FVector& OutGround);
	/** A left click in the pick: on ground they can walk to, they unload and go there (its marker shows); else an
	 *  alert and it stays armed. */
	static bool UnloadPickClick(AVLKing* Commander, APlayerController* PC, const FVector2D& Point);
	/** The same for a point of the world (tests: vl.Ship pickat X Y). */
	static bool UnloadPickGround(const UObject* WorldContext, const FVector& Ground);
	/** One unit off it at once (UVLCommand::Leave: an order to a unit aboard, or its death). Not landed: it stays. */
	void Disembark(AVLKing* Unit);
	/** Puts a unit straight on a place of the deck (tests, vl.Ship put). False: no room. */
	bool PutAboard(AVLKing* Unit);
	void GetAboard(TArray<AVLKing*>& Out) const;
	int32 NumAboard() const;
	/** On their way to it (a place kept for each). */
	int32 NumComing() const;
	/** The ship a unit is aboard, or null. */
	static AVLTroopShip* Of(const AVLKing* Unit);

	// ---- sailing
	/** Sails to that point of the water, or as near that point of the land as the water lets it (and docks there).
	 *  bQueue: after the course it is on (one more point of it). False: no way. */
	bool SailTo(const FVector& Point, bool bQueue = false);
	/** Patrols between where it lies and that point of the water; bExtend: one more point of the patrol it is on. */
	bool OrderPatrol(const FVector& Point, bool bExtend);
	void StopSailing();
	bool IsSailing() const { return Path.Num() > 0 || bDocking || bNetSailing; }
	bool IsPatrolling() const { return bPatrol; }
	/** Its course for the interface: where it is, the corners and points still to sail (a patrol: its loop). */
	void GetCourse(TArray<FVector>& Out, bool& bOutLoop) const;
	/** Lying still with ground a gangplank reaches: its gangplank is out. */
	bool IsLanded() const { return bLanded; }
	/** The foot of the gangplank, on the ground (valid while landed). */
	FVector GetLandPoint() const { return LandPoint; }
	/** "Moored", "Under sail", "On patrol", "At sea": for the panel. */
	FString DescribeState() const;
	/** Moves it there at once (a level's mooring, tests). */
	void Moor(const FVector& At, float Yaw);
	/** (tests: vl.Ship remove) Everyone aboard put ashore by the gangplank's foot (at sea: where they are), the ship gone. */
	void Scrap();
	/**
	 * (2026-12-02) The hero camera's arm (UVLHeroBoom) kept out of the ships' solid parts: their camera boxes (the hull
	 * under the deck, bulwarks, castles, masts, the crow's nest; ropes and sails have none; VLTroopShipDeckFrame.cpp).
	 * Pivot: where the arm starts; InOutEye: where it puts the camera, brought in along the arm to the first box in the way
	 * (a mast hard by the hero is not come in front of: the eye only kept out of it); held in to under 60%, or the hero
	 * hidden behind a mast he stands by, the arm turns up over it (a castle) or round it (a mast) where it is clear at its
	 * own length (InOutLift, InOutSwing degrees: the camera then looks at Pivot). InOutArm, InOutLift, InOutSwing: the
	 * boom's own memory (-1, 0, 0 at first): in at once, out again eased. True: the eye was moved. vl.Deck.CamBoxes
	 * 0|1|2 (2: drawn).
	 */
	static bool KeepCameraOut(const UObject* WorldContext, const FVector& Pivot, FVector& InOutEye, float& InOutArm, float& InOutLift, float& InOutSwing, float DeltaTime);

	// ---- docking
	/** Within DockRange of a berth (and not docked): the dock button shows. */
	bool CanDock() const { return bCanDock && !bLanded && !bDocking; }
	/** The ground the berth's gangplank would go to (while CanDock). */
	FVector GetDockPoint() const { return DockBerth.Land; }
	/** Swings round and slides into the berth in range, its side to the land, in one eased move. False: none. */
	bool Dock();
	/**
	 * (Batch 4) The same into the free berth within Radius of it that is nearest Prefer (the AI's ferry: by the landing
	 * it wants, or by its home harbour; another ship lying in a berth, or on its way into one, leaves the rest of the
	 * quay free). The host's (the joining game: Dock()). False: none.
	 */
	bool DockNear(const FVector& Prefer, float Radius = DockRange);
	bool IsDocking() const { return bDocking; }
	/** Seconds the last docking move took (0: none yet). */
	float GetLastDockSeconds() const { return LastDockSeconds; }
	/** Is that point within Margin of its hull (another ship's berth must stay clear of it)? Docking: of its hull where
	 *  it lies now or in the berth it is sliding into (that berth is taken). */
	bool HullNear(const FVector2D& P, float Margin) const;
	/** cm from the ship's middle to a berth's: the dock button's range. */
	static constexpr float DockRange = 3000.f;

	// ---- the player's pointer
	/** The ship the ray meets within MaxDist (its hull or its sail), or null; OutDist: how far along the ray it enters
	 *  it. Not a sunk one, nor a foe's the fog of war hides. */
	static AVLTroopShip* Pick(const UWorld* World, const FVector& Origin, const FVector& Dir, float MaxDist, float* OutDist = nullptr);
	/** The player's own ship (InTeam's, afloat) inside a selection box of the view, or null: its middle in the box, or the
	 *  hull under the box's middle (AVLKing::BoxSelect, when the box takes no units). */
	static AVLTroopShip* InBox(const APlayerController* PC, int32 InTeam, const FVector2D& Lo, const FVector2D& Hi);
	/** The player's ship that is the selection (no units selected), or null. With several selected: the first of them
	 *  (GetSelectedShips below). */
	static AVLTroopShip* Selected(const UObject* WorldContext);
	/** A right click in the world with a ship of his side selected and no units: it sails to the water under the
	 *  pointer (the land there: to its shore). bQueue (Shift): one more point of its course. True: the click was the ship's. */
	static bool OrderFromView(AVLKing* Commander, APlayerController* PC, const FVector2D& Point, const FVector& Ground, bool bQueue);
	/** The same from the minimap: a point of the world. */
	static bool OrderFromMap(const UObject* WorldContext, const FVector& At, bool bQueue);
	/** A left click with Patrol armed (P) and a ship selected: its patrol's point (bShift: one more). True: the ship's. */
	static bool PatrolClick(AVLKing* Commander, APlayerController* PC, const FVector2D& Point, bool bShift);
	/** Takes out of Units those aboard a ship that is not landed: they cannot leave it (an alert for the player's). */
	static void HoldAboard(TArray<AVLKing*>& Units);

	// ---- SEVERAL SHIPS SELECTED (VLTroopShipSelect.cpp; 2026-12-10, the owner: "Should be able to select multiple boats
	// just like troops"). The troops' ways, for ships: a box round them, Shift + click (or box) adds or takes out, a double
	// click (or Alt + click) takes every ship of that kind in view, Ctrl / Alt / Shift + 1..6 puts them in that number's
	// group and 1..6 selects it, and a right click sends them all, spread so that they do not lie on one another
	// (GroupGoals). Galleons among them take a foe clicked as their mark and the others (no guns) keep their course; with
	// no galleon among them the click sails them there, as for one ship. K dismisses them all (one warning with the total
	// aboard). Ctrl + right click (attack ground) is the troops' and the buildings': ships have no fire at the bare ground
	// (an alert says so; a galleon's mark is a foe's ship, building or troops). Selected() stays the first of them, so everything made for one ship (its panel,
	// Unload, Dock) is for the first; the panel lists them all when there are more (AVLHUD::DrawShipGroupPanel).
	// TROOPS AND SHIPS ARE NEVER SELECTED TOGETHER (the call made here): a right click means another thing to each (troops
	// walk, board the ship clicked or storm a foe's; ships sail, dock or fire), their panels and keys differ (formation,
	// stance, guard against unload, dock, dismiss with those aboard), and a troop's right click on his own ship is how he
	// boards it, which a mixed selection could not tell from the ship's own order. So a box takes the troops in it when
	// there are any and the ships only when there are none; Shift adds only to what is selected, of its kind (a ship
	// Shift + clicked with troops selected is passed over, as before); a number's group holds troops or ships, not both.
	/** The player's ships selected (the first is Selected()); empty when none is. */
	static void GetSelectedShips(const UObject* WorldContext, TArray<AVLTroopShip*>& Out);
	static int32 NumSelectedShips(const UObject* WorldContext);
	static bool IsShipSelected(const UObject* WorldContext, const AVLTroopShip* Ship);
	/** These ships are the selection (the troops let go); bAdd: added to the ships already selected. */
	static void SelectShips(AVLKing* Commander, const TArray<AVLTroopShip*>& Ships, bool bAdd = false);
	/** A click on one of the player's own ships: it alone is selected (bShift: added to the ships selected, or taken out). */
	static void ClickShip(AVLKing* Commander, AVLTroopShip* Ship, bool bShift);
	/** Every ship of Of's kind and side that is in the view (bAdd: added). */
	static void SelectKindInView(AVLKing* Commander, const APlayerController* PC, const AVLTroopShip* Of, bool bAdd);
	/** Every ship of InTeam's (afloat) whose middle is in the box; none: the hull under the box's middle (InBox). */
	static void AllInBox(const APlayerController* PC, int32 InTeam, const FVector2D& Lo, const FVector2D& Hi, TArray<AVLTroopShip*>& Out);
	/** Ctrl + N: the ships selected join number N's group. False (an alert): none selected, or N is a platoon of troops. */
	static bool AddToGroup(AVLKing* Commander, int32 Index);
	/** N: number N's ships selected (bLook: the camera goes to them). False: it has none afloat. */
	static bool SelectGroup(AVLKing* Commander, int32 Index, bool bLook);
	static int32 NumInGroup(const UObject* WorldContext, int32 Index);
	/** Where each of Ships stops when they are all sent to Target: a line abreast across their way there (two rows and
	 *  more for many), a hull's length and more apart, each ship to the place nearest it (Out: one point each). */
	static void GroupGoals(const TArray<AVLTroopShip*>& Ships, const FVector& Target, TArray<FVector>& Out);

	// ---- THE DECK AS GROUND (VLTroopShipBoarding.cpp; 2026-12-01, the owner: "make the enemy ships a walkable surface
	// area for both sides"; 2026-12-02: "any troops can storm a boat if its capacity is enough ... they can take control
	// of the boat if they kill all of the troops on it"). A ship of ANY kind that can be STORMED (CanStorm: landed, its
	// gangplank out, lying still, afloat) has a deck anyone can get onto: a foe's troops sent at it (the player's right
	// click: any troops; the swordsmen's and King David's own fights, or an attack on a unit aboard it) march to its
	// gangplank, go up it at a run and stand on its deck as DECK HANDS (garrisoned in it, riding the hull, at the deck's
	// own height by ITS kind's deck, DeckWalk: the main deck, and up the stairs onto its castles), where the swordsmen
	// fight whoever of the other side is aboard (archers shoot); the ship's own swordsmen aboard step off their places to
	// fight them, and its side's swordsmen ashore come up the gangplank to throw them off. ROOM: those aboard and coming
	// (its side's soldiers and every deck hand) never exceed GetCapacity() (StormRoom: a full ship is not stormed).
	// CAPTURE: with nobody of the ship's side left aboard and a boarder on the deck, the ship is theirs (CaptureBy: its
	// side, cloth and name change, the boarders are its crew, an alert to both sides). The ship CASTS OFF (sails, is no
	// longer landed) or sinks: its boarders leap ashore by the gangplank's foot (they never ride along). Deck hands of the
	// ship's own side go back down once its deck is clear.
	/** Can troops get onto its deck from the land (its gangplank out, lying still, afloat; the host's)? */
	bool CanStorm() const;
	/** Soldiers more its deck has room for: GetCapacity() less its side's aboard or coming (not the heroes on a stern
	 *  castle) and every deck hand of either side on (or coming to) the deck. */
	int32 StormRoom() const;
	/** (The host's) The ship changes side: it is NewTeam's from now (its cloth, name, selection, fleet; the alerts "The
	 *  boat was captured" / "Our boat was captured"); NewTeam's deck hands are its crew, seated as if they had boarded.
	 *  Anyone of the old side still aboard leaps ashore (only vl.Ship capture takes a ship with defenders). */
	void CaptureBy(int32 NewTeam);
	/** The ship a fighter of ByTeam sent at Target would storm: Target a foe's ship that CanStorm, or a foe of ByTeam
	 *  standing on the deck of a ship (either side's) that CanStorm. Null: none (the usual fight). */
	static AVLTroopShip* StormTarget(const AActor* Target, int32 ByTeam);
	/** Is the unit on the deck of a ship that can be stormed (so a blade ashore can get at it by boarding)? */
	static bool OnOpenDeck(const AVLKing* Unit);
	/** The troops of Units (any kind but a catapult) that the deck has room for march to its gangplank and storm it (a
	 *  foe's ship), or go up to clear it of boarders (their own); they are taken out of Units. Returns how many set out. */
	int32 OrderStorm(TArray<AVLKing*>& Units, bool bRun);
	/** Deck hands of that side on (or coming to) the deck; OfTeam < 0: all. */
	int32 NumHands(int32 OfTeam = -1, bool bOnDeckOnly = false) const;
	/** The deck's height (cm, the ship's own space, over the waterline) at a point of the deck (the ship's own space):
	 *  the main deck, the castles, the stairs up to them (by its kind's DeckWalk). */
	float DeckZ(const FVector2D& Local) const;
	/** Where troops walk on this kind's deck. */
	const FVLDeckWalk& DeckWalk() const;

	// ---- THE DECK FRAME (VLTroopShipDeckFrame.cpp; 2026-12-02, the owner: "them and the boat are one entity, and then
	// they're moving on top of the boat. Then, if they touch land or another surface or whatever, they're no longer on
	// that boat entity"). Everyone on a ship (seated, on its gangplank, a deck hand, a body fallen on it, the hero walked
	// by his player) is in ITS frame: attached to its Hull, its pose held as a LOCAL one in the hull's own space and put
	// there only by DeckPut; the engine composes it with the hull's transform in the same call as the ship moves, turns
	// and bobs (no lag, no slide, no re-snap); it ticks after the ship (a tick prerequisite). The unit a player walks in
	// the hero view on a deck is a RIDER: its walk is computed in the hull's space (TickRider) and it leaves the frame
	// by a gangplank, over the side onto ground, or onto another ship's deck (that ship's frame then).
	/** Puts a unit on this ship's deck (into its frame if it is not yet: attached to the hull, its movement off): its
	 *  feet at LocalFeet in the hull's own space (cm), facing LocalYaw (0: the bow), its walk drawn from LocalVelocity. */
	void DeckPut(AVLKing* Unit, const FVector& LocalFeet, float LocalYaw, const FVector& LocalVelocity = FVector::ZeroVector);
	/** Where a unit in this ship's frame stands (its feet, the hull's own space) and which way it faces there. */
	FVector DeckFeetOf(const AVLKing* Unit) const;
	float DeckYawOf(const AVLKing* Unit) const;
	/** The ship whose deck frame a unit is in (attached to its hull), or null. */
	static AVLTroopShip* DeckOf(const AVLKing* Unit);
	/** Is that unit walked on this deck by its player (the hero view)? */
	bool IsRider(const AVLKing* Unit) const;
	/** The log's account of its frame (vl.Deck riders): who is in it, where (the hull's space), its gangplanks. */
	void DeckReport() const;
	/** Multiplayer, the host: the joining player's stick for its rider, in the hull's own space (AVLPlayerController::
	 *  ServerDeckWish), its run and its jump. */
	void NetRiderWish(AVLKing* Unit, const FVector2D& Wish, bool bRun, bool bJump);

	// ---- its hull's health (VLTroopShipHealth.cpp). A foe's arrow that strikes its sides hurts it; at
	// 0 it sinks with everyone aboard. The host (or the single-player game) deals the damage; Health replicates.
	static constexpr float MaxHealth = 3200.f;     // (800 sank to 7 troops in ~10 s once ships became targets; 1600 doubled, the owner 2026-12-01)
	float GetHealth() const { return Health; }
	float GetHealthFrac() const { return FMath::Clamp(Health / FMath::Max(GetMaxHealth(), 1.f), 0.f, 1.f); }
	bool IsSunk() const { return Health <= 0.f; }
	/** World seconds of its last hit (the health bar shows for a while after it). */
	double GetLastHitTime() const { return LastHitTime; }
	/** (2026-12-10) Hull points paid for at its harbour and not yet mended (UVLHarbours::Repair: mended over time, and
	 *  never while it is under fire: VLDock.h). Replicated, for the joining game's harbour panel. */
	float GetMendLeft() const { return MendLeft; }
	/** Takes a hit from ByTeam (none from its own side, none in the joining game). Returns the damage done. */
	float TakeHit(float Amount, int32 ByTeam);
	/** The first ship of ByTeam's foe that the segment From-To goes into (its sides, below the bulwark's top), or null; OutT:
	 *  how far along the segment (0..1). */
	static AVLTroopShip* HullOnPath(const UWorld* World, const FVector& From, const FVector& To, int32 ByTeam, float& OutT);
	/**
	 * A TARGET (the owner's call, 2026-11-29: an enemy ship can be attacked even with nobody aboard). Afloat: not
	 * sunk, not going down. UVLBattle takes a ship as a foe's thing like a unit or a building (TeamOf, IsAlive,
	 * DistanceTo, AimPoint, Damage: TakeHit), so an attack order on it, the towers, the castle and auto-targeting reach
	 * it; a blade only where the hull is within its reach of the ground (a ship landed or docked at the shore).
	 */
	bool IsAfloat() const { return !bSinking && !IsSunk(); }
	// ---- DISMISS (VLTroopShipHealth.cpp; 2026-12-09, the owner: "Add the ability to dismiss ships, just like we can
	// dismiss troops. If they're on the water, there should be a warning ... If it's confirmed, then have the ship sink
	// with all of the troops in it."). K or the ship panel's Dismiss, as the troops' Dismiss: a ship with nobody aboard
	// asks as troops do (press again); with anyone aboard the warning dialog asks (AVLHUD::AskShipDismiss: one for all
	// the ships, the total lost). Confirmed, it is SCUTTLED: its hull goes to 0 (Health replicates, so the joining game
	// sinks its copy the same way, OnRep_Health) and it goes down by the stern as a sunk ship does, whole (no pieces
	// thrown off: UVLWaterFX), with the water's bubbles, foam and splashes. Those aboard (or on its gangplank) are
	// dismissed with it as troops are (UVLCommand::Dismiss: quietly, no refund, not counted as killed; Jonathan for
	// sale again), at once, so counts, population, selection, platoons and the AI are right that moment; their bodies
	// stay standing at their places in the ship's frame (TickSinking holds them) until the water closes over each, and
	// are gone under it. DOCKED (its gangplank out): the same warning and the same sink (the owner's default, 2026-12-09):
	// dismissing is the player's choice to throw the ship away, and the dialog says that Unload first would keep them.
	// King David aboard: it cannot be dismissed (he cannot be: an alert says to put him ashore first). The joining
	// player's: asked of the host (EVLNetShipAsk::Dismiss), which checks the ship is theirs (ServerShip).
	/** Scuttles it (the host's; the joining game: asked of the host). False: not afloat, or King David aboard. */
	bool Dismiss();
	/** Units a dismissal would take down with it (aboard or on its gangplank; the heroes too). */
	int32 NumLostIfDismissed() const;
	/** King David is aboard (or on its gangplank): it cannot be dismissed. */
	bool HasKingAboard() const;
	/** Going down because it was dismissed (replicated: the joining game holds the bodies up the same way). */
	bool IsScuttled() const { return bScuttled; }
	/** K / the panel's Dismiss with the player's ship(s) selected (see above). */
	static void DismissCommand(const UObject* WorldContext);
	/** The first press of K asked for this (empty) ship: a second within UVLCommand::DismissAskSeconds dismisses it. */
	static bool IsDismissAsked(const AVLTroopShip* Ship);
	/** The dismissal confirmed (or nobody aboard: the second press): each of Ships of the player's side is scuttled, and
	 *  an alert says what went down. Returns how many ships. */
	static int32 DismissShips(const UObject* WorldContext, const TArray<AVLTroopShip*>& Ships);
	/** The player's ships the dismiss command is for (the ship that is the selection). */
	static void GetDismissable(const UObject* WorldContext, TArray<AVLTroopShip*>& Out);
	/** cm (on the ground plane) from From to its hull's side (0 inside it); OutPoint: that point of the side, at the
	 *  waterline. */
	float HullDistance(const FVector& From, FVector* OutPoint = nullptr) const;
	/** Where an arrow aimed at it from From goes in: the middle of the side that faces From, between the waterline and
	 *  the bulwark's top (UVLArrows: HullOnPath). */
	FVector HullAimPoint(const FVector& From) const;
	/** The foe's ship (afloat) of ByTeam's nearest to At within Range of its hull, or null. */
	static AVLTroopShip* NearestFoeShip(const UWorld* World, const FVector& At, float Range, int32 ByTeam, float* OutDist = nullptr);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---- multiplayer (VLNet.h). The host runs every ship (its sailing, docking, boarding and landing); the ship and
	// who is aboard replicate (NetPose, NetState, NetSeats), and the units aboard ride its hull in both games (they are
	// attached to it: the engine sends the attachment). In the joining game the ship is a copy: eased toward the host's
	// pose, its gangplank and panel from NetState; what its player asks of it goes to the host (ServerShip, NetAsk).
	/** The host: what the joining player asked of its ship (AVLPlayerController::ServerShip: the ship and the units
	 *  are that player's, checked there). */
	void NetAsk(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag);

	// ---- kinds of ship (2026-12-01: the galleon, AVLGalleon in VLGalleon.*, is a troop ship with guns). What differs by
	// kind is asked of the ship itself here; everything else (sailing, docking, boarding, its hull, multiplayer, saved
	// games) is the troop ship's.
	/** 0 the troop ship, 1 the galleon, 2 the Hulk, 3 the scout boat (UVLFleet::SpawnShip, saved games; VLFleetKinds.h). */
	virtual uint8 ShipKind() const { return 0; }
	/** Soldiers THIS ship takes (Capacity(): the troop ship's). */
	virtual int32 GetCapacity() const { return Capacity(); }
	/** Its hull whole (MaxHealth: the troop ship's). */
	virtual float GetMaxHealth() const { return MaxHealth; }
	/** "Troop Ship" / "Galleon": the panel's title, the tooltip, its Name tag. */
	virtual const TCHAR* KindName() const { return TEXT("Troop Ship"); }
	virtual const TCHAR* HullMeshPath() const { return TEXT("/Game/Voxel/Meshes/SM_TroopShip.SM_TroopShip"); }
	/** The pointer's boxes in the ship's own space (Pick): the hull with its castles, its masts with their sails. */
	virtual void PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const;
	/** The host: an ask of the joining player's that only this kind of ship knows (NetAsk passes it on). */
	virtual void NetAskMore(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag) {}

	UPROPERTY(VisibleAnywhere, Category = "Voxel")
	TObjectPtr<UStaticMeshComponent> Hull;

	UPROPERTY(VisibleAnywhere, Category = "Voxel")
	TObjectPtr<UStaticMeshComponent> Plank;

	/** cm a second under sail, and how fast it gathers way (it loses it BrakeScale times as fast). */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float Cruise = 1080.f;      // (900 until 2026-12-01; the owner: every boat +20%)

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float Accel = 624.f;        // (520 until 2026-12-01: +20% with the cruise)

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float BrakeScale = 2.5f;

	/** Degrees a second it turns at full way (2026-12-01, the owner: "more nimble"; it was 26 under way, 47 still). */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float TurnRate = 45.f;

	/** ... and lying still: it turns on its own axis (its way off its bow by more than PivotAngle: it stops and does). */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float PivotRate = 90.f;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float PivotAngle = 55.f;

	/** The longest gangplank (cm, from the entry port to the ground). */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float PlankReach = 620.f;

	/** Seconds the docking move takes: the least (a berth right beside it) and the most (from the edge of DockRange, turning right round). */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float DockSecondsMin = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float DockSecondsMax = 1.5f;

	/** (2026-12-02) The glide straight into a harbour's slip (bow first) and straight out of it (astern): cm a second on
	 *  the whole (eased at both ends), and the least and most seconds it takes. */
	UPROPERTY(EditAnywhere, Category = "Voxel")
	float SlipGlideSpeed = 700.f;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float SlipSecondsMin = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Voxel")
	float SlipSecondsMax = 4.0f;

	/** The slip it lies in or is gliding into or out of (UVLFleet::GetSlips), or INDEX_NONE. */
	int32 GetSlip() const;
	/** Gliding into or out of a slip. */
	bool IsGliding() const { return (bDocking && DockPhase == 1) || bSlipOut; }
	/** (the record) the most points of its hull's outline over a pier or a quay during its last glide, into or out of a slip. */
	int32 GetGlidePierHits() const { return GlidePierHits; }
	/** The points of its hull's outline lying over a pier or a quay where it is now (the glides' record). */
	int32 PierHits() const;
	int32 PierHitsAt(const FVector2D& At, float Yaw) const;

private:
	// its hull's health (VLTroopShipHealth.cpp)
	UPROPERTY(ReplicatedUsing = OnRep_Health)
	float Health = MaxHealth;
	UFUNCTION()
	void OnRep_Health(float Before);
	double LastHitTime = -1000.0;
	bool bSinking = false;
	float SinkT = 0.f;
	FVector SinkFrom = FVector::ZeroVector;
	FTimerHandle SinkTimer;
	void StartSinking();            // the hull goes down by the stern and is gone (those aboard drown: the host's)
	void TickSinking();
	/** Dismissed (DISMISS above): replicated with Health. */
	UPROPERTY(Replicated)
	bool bScuttled = false;
	/** (2026-12-10) Its repair under way (GetMendLeft; mended by UVLHarbours::TickMending, the host's) and its harbour. */
	UPROPERTY(Replicated)
	float MendLeft = 0.f;
	int32 MendHarbour = INDEX_NONE;
	/** (the second press of K for a ship with nobody aboard, as the troops' DismissCommand) real seconds */
	static double DismissAskedAt;
	static TWeakObjectPtr<AVLTroopShip> DismissAskedOf;

	struct FPlace
	{
		FVector Local;                      // the ship's own space (cm), the deck under the feet
		uint8 Kind = 0;                     // 0 the main deck, 1 the forecastle (archers first), 2 the stern castle (heroes)
		TWeakObjectPtr<AVLKing> Unit;       // who stands there, or is on the way to it
		bool bAboard = false;
	};
	/** A unit on the gangplank: up it to its place, or down it to the shore. */
	struct FWalk
	{
		TWeakObjectPtr<AVLKing> Unit;
		int32 Place = INDEX_NONE;
		bool bOff = false;
		float Delay = 0.f;                  // seconds before it sets out
		float T = 0.f;                      // cm walked
		FVector Shore = FVector::ZeroVector;    // where it steps on (its own feet) / off (a step beyond the gangplank's foot)
		FVector Muster = FVector::ZeroVector;   // off: where it goes once ashore (its own place)
		uint8 Plank = 0;                    // (2026-12-01) which gangplank (a ship with two)
		float Held = 0.f;                   // (2026-12-02) off: seconds waited at the foot for its step-off spot to clear
	};
	TArray<FPlace> Places;
	TArray<FWalk> Walks;
	int32 Team = 0;
	float SinceBoard = 0.f;         // seconds since a unit last set foot on the gangplank
	bool bFlushWalks = false;       // (EndWalks: those on the gangplank step off at once, clear or not)
	/** (2026-12-01) Those landed by Unload, watched until each is at its place: one still by the gangplank a while is
	 *  sent on again; at the end a line of the record (vl.Ship: 'ship: landing done'). */
	struct FLanding
	{
		TWeakObjectPtr<AVLKing> Unit;
		FVector Spot = FVector::ZeroVector;
		FVector Last = FVector::ZeroVector;
		float Still = 0.f;
		int32 Nudges = 0;
		bool bOff = false;              // ashore
		bool bThere = false;
	};
	TArray<FLanding> Landing;
	float LandingT = 0.f, LandingClear = -1.f, LandingOverlap = 0.f;
	int32 LandingNudges = 0;
	FVector LandingGoal = FVector::ZeroVector;
	/** The places ashore of Units (in their order) at Goal (snapped to ground of the gangplank's land), and the order
	 *  they go down in (the furthest places first). False: no ground there. */
	bool PlanLanding(const TArray<AVLKing*>& Units, const FVector* To, FVector& OutGoal, TArray<FVector>& OutSpots) const;
	/** A spot beyond the gangplank's foot for the Index'th to step off onto (three lanes side by side). */
	FVector StepOff(int32 Index, int32 PlankIndex = 0) const;
	/** No unit ashore stands within Gap of P (but Self). */
	bool StepClear(const FVector& P, const AVLKing* Self) const;
	/** A unit just off the gangplank: on to its place. */
	void SendAshore(AVLKing* Unit, const FVector& Spot);
	void TickLanding(float Dt);
	/** Units aboard (on the gangplank too) are no part of this game's selection (DropFromSelection, every frame). */
	void DropFromSelection();

	int32 FreePlace(const AVLKing* Unit) const;
	int32 PlaceOf(const AVLKing* Unit) const;
	bool IsHero(const AVLKing* Unit) const;
	FVector PlaceWorld(int32 Place) const;
	void Seat(AVLKing* Unit, int32 Place);          // inert, on its place, riding with the hull
	void Release(AVLKing* Unit, const FVector& Feet, float Yaw);    // a unit of the ground again, standing there
	void TickTroops(float Dt);
	void TickWalks(float Dt);
	void EndWalks();                                // those on the gangplank: aboard at once, or back on the shore
	FVector GateWorld(int32 Side) const;
	/** The way a unit walks between the shore and its place: the shore, the gangplank's foot, the entry port, the place. */
	void WalkPoints(const FWalk& W, FVector Out[4]) const;

	// sailing: the leg under way (Path: its corners), the points after it, or a patrol's loop
	TArray<FVector2D> Path;
	TArray<FVector> Waypoints;
	TArray<FVector> PatrolPts;
	int32 PatrolNext = 0;
	bool bPatrol = false;
	bool bLegStop = true;               // the leg ends its course: it comes to rest at its end
	bool bLegDock = false;              // ... by land: it docks there
	bool bHoldOffShore = false;         // (2026-12-03) the next course (set round one SailTo) never docks: it stops 11 m off the shore
	                                    // (no ground in a gangplank's reach): a galleon's stand to shell the shore (AVLGalleon::Pursue)
	bool bPlankIn = false;              // (2026-12-03) lying at a galleon's stand by the foe's shore: its gangplank stays in (it is not
	                                    // LANDED, so not stormed) until its next course or docking (UpdateLanding)
	bool bCastingOff = false;           // from a berth hard by the shore: sideways to open water first, as it lies
	FVector LegTarget = FVector::ZeroVector;
	float Speed = 0.f;
	float SeaZ = 0.f;
	float BobClock = 0.f;
	bool StartLeg(const FVector& Point, bool bLast);
	FVector2D PathFrom = FVector2D::ZeroVector;     // (2026-11-30) where the stretch of the way to Path[0] begins (it steers along it)
	float ShipWait = 0.f;               // ... seconds another ship has stood in its way
	float SlipT = 0.f;                  // (2026-12-02) slipping past a ship that held it: on until its hull is clear of every ship
	float ApartCheck = 0.f;             // (2026-12-02) lying still: when it last looked for a hull overlapping its own (TickApart)
	bool bApart = false;                // ... and one does: it is drawing off it
	/** (2026-12-02) Lying still (not sailing, docking or landing anyone) with another ship's hull overlapping its own (a
	 *  ship that slipped past and stopped there, two put at one spot): the one that gives way draws off sideways, a
	 *  little at a time, to where they no longer touch (the one not landed, else the smaller). */
	void TickApart(float Dt);
	float DockTry = 0.f;
	float GoalCheck = 0.f;              // ... seconds to its next look whether a ship lies where it is to stop
	bool bAstern = false;
	float LaneT = 0.f, LaneSide = 1.f;  // ... seconds it still keeps off its way to that side (+1 starboard) passing another ship               // ... going astern, out of a place too narrow to swing round in
	float AsternBan = 0.f;              // ... seconds before it may try that again (it was held going astern)
	float AsternCheck = 0.f;            // ... seconds to its next look whether it has room to swing round
	FVector2D AsternFrom = FVector2D::ZeroVector;
	float AsternClear = 0.f;            // ... seconds it has had room to swing round while going astern
	float SwingDir = 0.f;               // ... the way it swings round a long way (+1 to starboard, 0: the shorter)                // ... seconds to its next look for the berth it was sent to (near the end of the way)
	float Blocked = 0.f;                // (batch 4) seconds without getting nearer (TickSailing: the hull keeps off the ground)
	float BestLeft = 0.f;               // ... the shortest way still to go on this leg so far
	int32 Escapes = 0;                  // ... how often it has backed off the shore on this course
	bool bForceTurn = false;            // ... held long: it swings round where it lies whatever its ends brush
	void ClearCourse();
	void TickSailing(float Dt);

	// the record of an order's way (vl.Ship.Log 1: a line when it ends; 2: and where it is twice a second.
	// Tools/ship_move_probe.py reads them)
	struct FTrip
	{
		bool bOn = false;
		FString What;
		double T0 = 0.0;
		FVector2D From = FVector2D::ZeroVector, Goal = FVector2D::ZeroVector, Last = FVector2D::ZeroVector;
		float LastYaw = 0.f, Travel = 0.f, Stuck = 0.f, Pivot = 0.f, AgroundT = 0.f, Overlap = 0.f, MinGap = 1e9f, Turned = 0.f, Sample = 0.f, Print = 0.f;
		int32 AgroundMax = 0, Holds = 0;
	};
	FTrip Trip;
	void TripBegin(const TCHAR* What, const FVector2D& Goal);
	void TripEnd(const TCHAR* How);
	void TickTrip(float Dt);
	void Arrive();
	void FinishSailing();

	// docking: the berth in range (looked for a few times a second), and the move into it
	bool bCanDock = false;
	FVLBerth DockBerth;
	float DockCheck = 0.f;
	bool bDocking = false;
	float DockT = 0.f, DockDur = 1.f, DockBulge = 0.f;
	FVector2D DockFrom = FVector2D::ZeroVector, DockTo = FVector2D::ZeroVector, DockShore = FVector2D::ZeroVector;
	float DockFromYaw = 0.f, DockToYaw = 0.f;
	// (2026-12-02) into a harbour's slip: phase 0 the eased move above to its mouth (DockAim, lined up with the fingers),
	// phase 1 the glide straight in, bow first, from DockAim to DockTo (GlideT of GlideDur seconds)
	int32 DockSlip = INDEX_NONE;
	int32 DockPhase = 0;
	FVector2D DockAim = FVector2D::ZeroVector;
	float DockAimYaw = 0.f;
	float GlideT = 0.f, GlideDur = 1.f;
	// ... and out of it: straight astern (or ahead, a ship lying bow out) from OutFrom to OutTo, its mouth, before its course
	bool bSlipOut = false;
	int32 OutSlip = INDEX_NONE;
	FVector2D OutFrom = FVector2D::ZeroVector, OutTo = FVector2D::ZeroVector;
	int32 GlidePierHits = 0;
	float GlideCheck = 0.f;
	int32 SlipDetour = INDEX_NONE;      // the slip whose mouth it last sailed round to (StartDock: then straight in)
	/** The phase 0 move's pose at T (0..1): to the berth, or to a slip's mouth. */
	void DockPose0(float T, FVector2D& OutPos, float& OutYaw) const;
	void TickSlipOut(float Dt);
	void GlideRecord(float Dt);
	float LastDockSeconds = 0.f;
	float SettleClock = 100.f;          // seconds since it came to rest in a berth (the bob as it settles)
	float PlankClock = 100.f;           // seconds since the gangplank began to drop
	void StartDock(const FVLBerth& Berth);
	void TickDock(float Dt);

	// the landing
	bool bLanded = false;
	FVector LandPoint = FVector::ZeroVector;
	int32 LandSide = 1;
	float LandCheck = 0.f;
	void UpdateLanding();
	void PlacePlank();
	// (2026-12-01, the owner: the big ship's troops "get off at two separate points") a ship whose plan has two entry
	// ports a side lays a gangplank from each when both reach the ground (else from the one that does): LandPoint is
	// the first's foot (the after port's if that one reaches), LandPoint2 the second's
	bool bLand2 = false;
	FVector LandPoint2 = FVector::ZeroVector;
	int32 LandGate = 0;                 // the entry port the first gangplank is at (0 the after one, 1 the fore one)
	float SinceBoard2 = 0.f;            // seconds since a unit last set foot on the second gangplank
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Plank2;
	/** The entry port (its X in the ship's own space) gangplank Index is laid from. */
	float PlankGateX(int32 Index) const;
	/** The gangplank a unit standing at that place of the deck goes down by (the nearer entry port's). */
	int32 PlankOfPlace(int32 Place) const;
	/** The ground a gangplank from the entry port at GateX on that side reaches (UpdateLanding), or false. */
	bool GateGround(float GateX, int32 Side, FVector& OutGround, float& OutDist) const;
	void PlaceOnePlank(UStaticMeshComponent* Mesh, int32 Index);

	// multiplayer (see NetAsk)
	UPROPERTY(ReplicatedUsing = OnRep_NetPose)
	FVLShipPose NetPose;
	UPROPERTY(ReplicatedUsing = OnRep_NetState)
	FVLShipState NetState;
	UPROPERTY(ReplicatedUsing = OnRep_NetSeats)
	TArray<FVLShipSeat> NetSeats;
	UFUNCTION()
	void OnRep_NetPose();
	UFUNCTION()
	void OnRep_NetState();
	UFUNCTION()
	void OnRep_NetSeats();
	bool bNetSailing = false;           // the joining game: the host's ship is under way
	bool bNetPoseSet = false;
	double NetPoseTime = 0.0;
	FVector NetLastAt = FVector::ZeroVector;
	TArray<TWeakObjectPtr<AVLKing>> NetSeated;      // the joining game: the units it has as aboard (their GarrisonIn)
	TWeakObjectPtr<AVLKing> NetOwnAboard;           // ... the one its player plays, held on the deck here
	/** The host: the replicated copies from how the ship stands now (only what changed is sent). */
	void NetPush(float Dt);
	/** The joining game: eased to the host's pose; its units aboard kept aboard. */
	void NetTickCopy(float Dt);
	/** The joining game: this is asked of the host (true: it was, and the caller does nothing more). */
	bool NetSend(EVLNetShipAsk Ask, const TArray<AVLKing*>& Units = TArray<AVLKing*>(), const FVector& Point = FVector::ZeroVector, bool bFlag = false);

	// ---- the deck as ground (VLTroopShipBoarding.cpp; see CanStorm)
	/** A unit on the deck, or on its way to it, with no place of its own: a foe's boarder, or one of the ship's side
	 *  come up to throw the boarders off. */
	struct FHand
	{
		TWeakObjectPtr<AVLKing> Unit;
		uint8 Stage = 0;                            // 0 on its way to the gangplank's foot, 1 up the gangplank, 2 on the deck, 3 down it
		float T = 0.f;                              // cm walked on the gangplank
		FVector Shore = FVector::ZeroVector;        // where it set foot on the gangplank (up) / steps off it (down)
		FVector2D Local = FVector2D::ZeroVector;    // on the deck: where it stands (the ship's own space)
		double ReadyAt = 0.0;                       // its next swing
		float Idle = 0.f;                           // seconds with no foe aboard (the ship's own side: then down again)
		bool bFresh = true;                         // no swing yet (the first waits a random moment)
		bool bEngaged = false;                      // (the log: its first fight on the deck)
	};
	TArray<FHand> Hands;
	/** Each place's unit off its place to fight boarders (Places' order). */
	struct FFoot
	{
		FVector2D Local = FVector2D::ZeroVector;
		double ReadyAt = 0.0;
		bool bOff = false;
		bool bFresh = true;
		bool bEngaged = false;
	};
	TArray<FFoot> DeckFeet;
	float HandClock = 0.f;                      // seconds since a hand last set foot on the gangplank
	FVector HandLand = FVector::ZeroVector;     // the gangplank's foot while it could be stormed (where boarders leap ashore)
	int32 DeckSwings = 0;                       // (the record: swings on the deck)
	void TickDeck(float Dt);
	void TickHandWalks(float Dt);
	void DeckFight(float Dt);
	/** A hand off the deck: down the gangplank (bWalk), or straight onto the shore by its foot (it leaps). */
	void HandAshore(int32 Index, bool bWalk);
	/** Every hand off the deck at once (cast off, sinking): onto the shore by the gangplank's foot. */
	void HandsAshore();
	void HandWalkPoints(const FHand& H, FVector Out[4]) const;
	int32 HandOf(const AVLKing* Unit) const;
	/** A spot ashore by the gangplank's foot for one more unit (beside whoever stands there). */
	FVector ShoreSpot(const AVLKing* Unit) const;
	FVector DeckWorld(const FVector2D& Local) const;
	FVector2D DeckLocal(const FVector& World) const;
	FVector2D EntryLocal() const;
	int32 DeckLevel(const FVector2D& Local) const;
	/** The next point of the deck on the way From -> To (the stairs between the main deck and a castle). */
	FVector2D DeckWay(const FVector2D& From, const FVector2D& To) const;
	/** P kept on the deck, coming from Was (a castle only by its stairs). */
	FVector2D DeckClamp(const FVector2D& Was, FVector2D P) const;
	/** (2026-12-02) A boarder on the deck and nobody of the ship's side aboard: CaptureBy the boarders' side. */
	void TryCapture();

	// ---- the deck frame (VLTroopShipDeckFrame.cpp; see DeckPut)
	/** A unit walked on the deck by its player: where it stands (the hull's space), how it goes, on a gangplank or not. */
	struct FRider
	{
		TWeakObjectPtr<AVLKing> Unit;
		FVector2D Local = FVector2D::ZeroVector;    // on the deck (the hull's own space)
		FVector2D Vel = FVector2D::ZeroVector;      // cm/s, the hull's space
		float Yaw = 0.f;                            // facing, the hull's space
		float Hop = 0.f, HopV = 0.f;                // a jump: cm over the deck, cm/s
		float Push = 0.f;                           // seconds pushed against the side (over it at RiderOverSeconds)
		int32 Plank = INDEX_NONE;                   // on that gangplank (INDEX_NONE: on the deck)
		float PlankT = 0.f;                         // ... cm down it from the entry port
		bool bJumpWas = false;
		bool bRemote = false;                       // the joining player's (its stick: NetRiderWish)
		FVector2D NetWish = FVector2D::ZeroVector;
		bool bNetRun = false, bNetJump = false;
		double NetWishAt = -1.0;
		FVector Written = FVector::ZeroVector;      // (the joining game's own: its relative place as last put here)
	};
	TArray<FRider> Riders;
	/** Bodies fallen on the deck: they lie on it, riding with it, until they are gone (or the King rises again). */
	TArray<TWeakObjectPtr<AVLKing>> Fallen;
	float LastFrameYaw = 0.f;
	bool bLastFrameYaw = false;
	float BoardPush = 0.f;                          // seconds the unit played ashore has pushed toward this deck
	/** Into this ship's frame (attached to the hull, its movement off, ticking after the ship); out of another's first. */
	void DeckEnter(AVLKing* Unit);
	/** The riders, the fallen, the played unit ashore stepping on, the camera (each tick, after the ship has moved). */
	void TickDeckFrame(float Dt);
	void TickRider(int32 Index, float Dt);
	/** One step of a rider's walk in the hull's space (the host's and the joining game's prediction alike): its stick
	 *  (Wish, the hull's space, length <= 1). Returns 1: off the foot of its gangplank, 2: pushed against the side long
	 *  enough to go over it (OutOver: the way), else 0. */
	int32 RiderStep(FRider& R, AVLKing* Unit, const FVector2D& Wish, bool bJump, float Dt, FVector2D& OutOver);
	/** The unit (played) comes onto this deck: as one of its side (a place of its own) or a boarder (room permitting),
	 *  on the deck at Local or on gangplank Plank at PlankT. False: no room (an alert says so). */
	bool RiderJoin(AVLKing* Unit, const FVector2D& Local, int32 OnPlank = INDEX_NONE, float OnPlankT = 0.f);
	/** No longer one of this ship's (its place, a deck hand, a rider), still attached (onto another deck, or Release). */
	void DeckDrop(AVLKing* Unit);
	/** A rider pushing against the side (Out: the way, the hull's space): onto the ground or another deck there. */
	bool RiderStepOver(int32 Index, const FVector2D& Out);
	/** Gangplank Index in the hull's own space: the entry port's end and its foot. False: it is not out. */
	bool PlankLocal(int32 Index, FVector& OutGate, FVector& OutFoot) const;
	int32 RiderOf(const AVLKing* Unit) const;
	/** Rider ended (the hero view left, taken over, dead): back to being carried (a place: DeckFight walks it home). */
	void EndRide(int32 Index);
	/** The hero view of a unit in this frame: the camera turns with the ship and does not trail it. */
	void DeckCamera(float DYaw);
	/** ... and as that unit leaves the frame: its camera trails it again as it did. */
	static void DeckCameraLet(AVLKing* Unit);
	/** The ship goes down: its riders' and the camera's ends (its tick stops). */
	void DeckFrameSinking();
	/** The joining game: the steps of those on its deck smoothed in the hull's space (the host's come 10 times a second). */
	struct FNetDeckSmooth
	{
		TWeakObjectPtr<AVLKing> Unit;
		FVector Shown = FVector::ZeroVector, Target = FVector::ZeroVector, Written = FVector::ZeroVector;
		FRotator ShownRot = FRotator::ZeroRotator, TargetRot = FRotator::ZeroRotator;
	};
	TArray<FNetDeckSmooth> NetSmooth;
	void NetSmoothDeck(float Dt);
	/** The joining game: its own unit walked on this deck (predicted here, its stick sent to the host). */
	FRider NetOwnRider;
	float NetWishSend = 0.f;
	FVector2D NetWishSent = FVector2D(1e9f, 1e9f);
	void NetTickOwnRider(AVLKing* Own, float Dt);

	friend class UVLFleet;
	friend struct FVLSaveIO;        // (saved games, VLSave.*)
	friend class UVLHarbours;       // (bought and mended at its side's harbour: VLDock.*)
	friend class UVLDevTools;       // (the Test World's Heal & repair: VLDevTools.cpp)
	friend class AVLGalleon;         // (a troop ship with guns: VLGalleon.*)
	friend class AVLTransport;       // (the Hulk and the scout boat: VLFleetKinds.*)
	friend class AVLScoutBoat;
};

/**
 * The ships of a level, and the chart they sail by.
 *
 * The chart: the level sampled once on 2.5 m cells from above. A cell is water a ship floats in if a water sheet
 * (an actor tagged Water) lies there at the ships' sea level and nothing stands in it or over it down to a ship's
 * draught: ground, rocks, a pier, a quay, a bridge. A ship's middle keeps to cells whose neighbours are all such
 * water (its half beam and a little), and routes are searched over those (A*, pulled straight).
 *
 * A berth (FindBerth): an open cell with land within 9 m lying straight along the hull, the whole hull in water and
 * clear of other ships, and ground of the path grid's main region within a gangplank's reach of the entry port on
 * that side, no more than 1.9 m under or 1.2 m over its sill.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLFleet : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLFleet* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	const TArray<TWeakObjectPtr<AVLTroopShip>>& GetShips() const { return Ships; }
	/** Kind: AVLTroopShip::ShipKind (0 the troop ship, 1 the galleon, 2 the Hulk, 3 the scout boat: VLFleetKinds::ClassOf). */
	AVLTroopShip* SpawnShip(const FVector& At, float Yaw, int32 Team, uint8 Kind = 0);
	/** Multiplayer, the joining game: a copy of one of the host's ships has come (AVLTroopShip::BeginPlay). */
	void AddShip(AVLTroopShip* Ship) { Ships.AddUnique(Ship); }

	/** The chart, made on first use for water at SeaZ. False: the level has no water there. */
	bool EnsureChart(float SeaZ);
	/** Open water for a ship's middle? */
	bool IsOpen(const FVector2D& P) const;
	/** Water a hull floats in (no clearance kept)? */
	bool IsWater(const FVector2D& P) const;
	/** (Batch 4) Open water with room all round a ship's middle (2 cells: its beam and more): routes keep to it where they can. */
	bool IsDeep(const FVector2D& P) const;
	/**
	 * (Batch 4, the owner: ships must not run aground) How many points of a hull lying there (its middle at At, heading
	 * Yaw) are over ground, rocks or a quay, or water too shallow for its draught: the ship never takes a step that adds
	 * to them (the shore is a wall to it; only the docking move brings it alongside). 0: the whole hull afloat.
	 */
	int32 HullAground(const FVector2D& At, float Yaw, const FVLShipPlan* ForPlan = nullptr) const;       // (ForPlan: that kind's hull; the troop ship's by default)
	/** The deep open cell nearest a point (a ship the shore has stopped backs off to it), or false. */
	bool NearestDeep(const FVector2D& P, float Reach, FVector2D& Out) const;
	/** (Batch 4) Is that point of land on or by a dock (a level's actor tagged Name:Dock), within Margin cm? */
	bool NearDock(const FVector2D& P, float Margin = 300.f) const;
	/** The open cell nearest a point that a ship at From can sail to. False: none within Reach cm. */
	bool NearestOpen(const FVector2D& From, const FVector2D& Point, float Reach, FVector2D& Out) const;
	/** Corners of a route over open water (the goal the last). False: no way. For: the ship it is for (other ships
	 *  lying still are gone round where there is a way round them). */
	bool FindRoute(const FVector2D& From, const FVector2D& To, TArray<FVector2D>& Out, const AVLTroopShip* For = nullptr) const;
	/** Open water all along the line? */
	bool LineOpen(const FVector2D& A, const FVector2D& B) const;
	/** (2026-11-30) cm from that point of the water to the nearest that is not (0: none, or off the chart). */
	float RoomAt(const FVector2D& P) const;
	/** Where a ship sent to Point stops: the open cell nearest it (NearestOpen), or, within MaxShift of that, the nearest
	 *  with WantRoom cm to the shore all round (a hull lies there in any heading) and no other ship lying still in the
	 *  way; none: the roomiest there. False: no water a ship at From can reach. */
	bool GoalNear(const FVector2D& From, const FVector2D& Point, float Reach, float WantRoom, float MaxShift, const AVLTroopShip* For, FVector2D& Out) const;
	/** Is another ship than For lying still (or docking) with its hull within Margin of P? bClaims (GoalNear): or is
	 *  another sailing to come to rest there (its course's end within its length and Margin of P)? */
	bool ShipIn(const FVector2D& P, float Margin, const AVLTroopShip* For, bool bClaims = false) const;
	/** Cells of room (to the nearest cell that is not water) under which a route's cell costs more (FindRoute). */
	static constexpr float RouteRoom = 6.f;
	/** The middle of the nearest cell within Reach that is not water (land, a quay), or false. */
	bool NearestLand(const FVector2D& P, float Reach, FVector2D& Out) const;
	/** The berth within Radius of Around that is nearest Prefer (see the class comment). For: the ship it is for
	 *  (the heading that turns it least is preferred; other ships' hulls are kept clear of), or null. */
	bool FindBerth(const FVector2D& Around, float Radius, const FVector2D& Prefer, const AVLTroopShip* For, FVLBerth& Out, const FVLShipPlan* ForPlan = nullptr) const;
	/** Where a ship in that berth lies once it has come sideways to the land: the water beside its hull clear to SideGap.
	 *  ForPlan: the plan of the ship it is for (the troop ship's by default; a kind not yet put out: its class's). */
	FVector2D Snug(const FVLBerth& Berth, const FVLShipPlan* ForPlan = nullptr, const AVLTroopShip* For = nullptr) const;     // (For: the ship itself, docking: not kept clear of)
	/** (2026-12-02) Every berth of the map for a ship of that plan: the chart's open water by the shore sampled every
	 *  Spacing cm, each berth found there (FindBerth) kept once (none within Spacing of another). vl.Ship berths. */
	void ListBerths(const FVLShipPlan& Plan, float Spacing, TArray<FVLBerth>& Out) const;
	float GetSeaZ() const { return ChartSeaZ; }

	// ---- (2026-12-02) the harbours' slips (FVLSlip; the level's HarbourSlip marks, Tools/ue/dress_harbours.py). A ship of
	// any kind lies in a slip along its fingers, its stem SlipStemGap off the quay, beside the finger its gangplank goes
	// to; it lines up at the slip's mouth (its stem SlipMouthStem out, clear of the sterns of those lying in the slips)
	// and glides in bow first, and out astern. FindBerth gives a free slip in its radius before any other berth, and
	// no other berth lies across a slip or before its mouth; the chart keeps the routes out of them.
	const TArray<FVLSlip>& GetSlips() const;
	/** The berth of a slip for a ship of that plan: where it lies (At), its yaw (bow to the quay), its mouth, its land. */
	void SlipBerth(int32 Slip, const FVLShipPlan& Plan, FVLBerth& Out) const;
	/** Is the slip free for For (no other ship afloat lying in it, gliding into or out of it, or with its hull in it)? */
	bool SlipFree(int32 Slip, const AVLTroopShip* For) const;
	/** The slip a ship lying at P heading Yaw is in (its middle in the slip, short of its mouth, lying along it), or INDEX_NONE. */
	int32 SlipAt(const FVector2D& P, float Yaw, const FVLShipPlan& Plan) const;
	/** Is any slip's head within Radius of P (a harbour with slips: its ships are bought into them only)? */
	bool HasSlipsNear(const FVector2D& P, float Radius) const;
	/** Is P in a slip or before its mouth, where no other berth may lie (the fingers and the slips' water and lanes)? */
	bool InSlipZone(const FVector2D& P) const;
	static constexpr float SlipStemGap = 150.f;     // cm from the quay's edge to the stem of a ship lying in a slip
	static constexpr float SlipSideGap = 45.f;      // ... and from its side to the piles of its finger
	static constexpr float SlipFinger = 162.5f;     // half a finger's width over its piles (SM_Port_PierLong)
	/** cm out from the slip's head to the stem of a ship lined up at its mouth (clear of the longest hull lying in a slip). */
	static float SlipMouthStem(const FVLSlip& S);
	/** The chart's own trace parameters (ships and units left out): AVLTroopShip::PierHits. */
	const FCollisionQueryParams& ChartProbe() const { return Probe; }

private:
	friend struct FVLSaveIO;        // (saved games, VLSave.*)
	void SpawnShips();
	bool ToCell(const FVector2D& P, FIntPoint& Out) const;
	FVector2D CellMid(const FIntPoint& C) const { return Origin + (FVector2D(C) + 0.5f) * CellSize; }
	int32 Idx(const FIntPoint& C) const { return C.Y * DimX + C.X; }
	int32 OpenCellNear(const FVector2D& P, int32 Rings, int32 Sea = 0) const;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AVLTroopShip>> Ships;
	bool bChartTried = false;
	float ChartSeaZ = 0.f;
	float CellSize = 250.f;
	int32 DimX = 0, DimY = 0;
	FVector2D Origin = FVector2D::ZeroVector;
	TArray<uint8> Water;        // per cell: 1 a hull floats here
	TArray<uint8> Open;         // per cell: 1 a ship's middle may be here
	TArray<int32> Sea;          // per open cell: which connected water it is part of (0: none)
	TArray<uint8> Deep;         // (batch 4) per cell: 1 open with room all round (IsDeep)
	TArray<FBox2D> Docks;       // (batch 4) the level's docks (Name:Dock), their bounds on the ground plane
	TArray<float> Room;         // (2026-11-30) per cell: cells to the nearest cell that is not water (RoomAt)
	mutable TArray<FVLSlip> Slips;  // (2026-12-02) the harbours' slips (GetSlips: read from the level on first use)
	mutable bool bSlipsRead = false;
	bool LineKeep(const FVector2D& A, const FVector2D& B, float MinRoom, const TArray<uint8>& Taken) const;
	void MarkShips(const AVLTroopShip* For, TArray<uint8>& Out) const;
	FCollisionQueryParams Probe;    // the chart's own trace: what a hull is kept clear of
};
