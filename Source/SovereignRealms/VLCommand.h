#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLCommand.generated.h"

/** How a group stands at the end of a move (the main game's ESRFormationShape). */
UENUM()
enum class EVLFormation : uint8
{
	Line,       // ranks wider than deep, facing the way they came: melee in front, archers behind
	Column,     // two or three abreast
	Wedge,      // 1, 3, 5, ... from the point back
	Square,
	Loose,      // no formation: each keeps its place in the group
	Smart       // by kind (the default): the heroes lead at the front centre (two: side by side), swordsmen in the
	            // front ranks, archers behind them, the Spy (and Builders) on the rear flanks. (Last, so the numbers
	            // in saved games keep their meaning; the cycle starts with it: UVLCommand::NextFormation.)
};

/** What the next left click in the overview does (a key or a command-card button arms it). */
UENUM()
enum class EVLArm : uint8
{
	None,
	AttackGround,   // the selection card's Attack ground button (archers, catapults): they shoot at the spot clicked
	AttackMove,     // A: march there, fighting what they meet (Shift + click: one more point of the way)
	Patrol,         // P: between where they stand and there (Shift + click: one more point of the loop)
	Guard,          // V: the building, Builder or King David clicked
	Unload          // a troop ship's Unload button: its troops land and go to the ground clicked (AVLTroopShip::BeginUnloadPick)
};

/**
 * Commanding units from the overview: the selection, the platoons, group moves in formation, and the watch tower's
 * garrison. The ideas are the main game's (SRPlayerController's selection and IssueMove, SRPlatoonSubsystem,
 * SRFormation, USRBattleSubsystem::CommandMove), reimplemented on this sandbox's units (AVLKing and its troops) and
 * its path grid (UVLGrid). It lives in the world, not in a pawn, so it carries over when the player takes control of
 * another unit.
 *
 *   click / shift-click / drag a box      select / add or take out / all in the box
 *   right click on the ground             the selection goes there, forming up in its formation
 *   right click on the watch tower        (off since 2026-11-29, bAllowTroopsUpTowers: a tower has only its own archers)
 *   click on a training dummy             the fighters of the selection attack it (Shift: at a run)
 *   Ctrl|Cmd|Alt + 1..6, 1..6, Shift + 1..6    make / select / add to platoon N
 *   F                                     the next formation (of the selected platoon, or of loose selections)
 *
 * STANDING ORDERS (the main game's Stop, Hold, Patrol, Guard, Roam, attack-move, March together, Dismiss). These are
 * the calls for any commander, the player's input and the enemy's AI alike; each takes the units it is for and
 * replaces whatever they were doing:
 *   OrderStop(Units)                      drop every order; stand (they still answer foes by their stance)
 *   OrderHold(Units)                      stand fast until the next order: strike only what is already in reach
 *   OrderPatrol(Units, Points, ...)       walk from where they stand through Points and back, round and round,
 *                                         fighting what they meet; ExtendPatrol adds a point to a patrol under way
 *   OrderAttackMove(Units, Ground, ...)   march there fighting what they meet, and march on after each fight
 *   OrderGuard(Units, Ward)               posts in a ring round a building, a Builder or King David of their side;
 *                                         they fight what comes within GuardLeash of it, and the order ends when it falls
 *   OrderRoam(Units)                      the Spies among them wander on their own; struck, a Spy runs home
 *   Dismiss(Units)                        troops removed for good (no refund)
 * Any other order (OrderMove, OrderAttack, OrderAttackGround, OrderGarrison) ends a standing order; the units' own
 * fights on the way (UVLBattle's), an archer walking into range and a defensive unit's walk back to its post do not
 * (they run with bInnerOrder set). TickOrders (from UVLBattle::Tick) walks the patrols, keeps guards at their posts
 * and moves the roamers on.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLCommand : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLCommand* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	// ---- selection
	void GetSelection(TArray<AVLKing*>& Out) const;
	int32 NumSelected() const;
	bool IsSelected(const AVLKing* Unit) const;
	void Select(const TArray<AVLKing*>& Units, bool bAdd = false);
	void Toggle(AVLKing* Unit);
	void ClearSelection() { Selection.Reset(); }

	// ---- orders
	/** The units go to a point of the ground, round whatever is in the way, and form up there. */
	/** bQueue (Shift + right click, as in the main game): units already on an order walk there after it, a point of
	 *  their pathway; idle ones start at once. Otherwise the order replaces whatever they were doing. */
	void OrderMove(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun, EVLFormation Shape, bool bQueue = false);
	/** The selection's formation: its platoon's if it is exactly one platoon, else the one loose selections use. */
	EVLFormation SelectionFormation() const;
	/** F, the Form buttons: the next formation, and the selection (its platoon) forms up in it at once, where it
	 *  stands or, on a march, at the goal it is walking to (a new shape used to wait, unseen, for the next order). */
	void CycleFormation();
	/** The same with a shape picked (the command card's formation list, 2026-12-11): the selection (its platoon) takes
	 *  Shape and forms up in it now. CycleFormation is SetFormation(NextFormation(...)): one path for both. */
	void SetFormation(EVLFormation Shape);
	/** The cycle: Smart > Line > Column > Wedge > Square > Loose > Smart. */
	static EVLFormation NextFormation(EVLFormation Shape);
	static constexpr int32 NumFormations = 6;
	/** These units form up in Shape now: idle ones where they stand (facing as their leader, else most of them,
	 *  does); on a plain move, at its goal. Those on a standing order (a patrol, a guard, a follow, an attack), in a
	 *  fight or played by hand are left be: the shape is theirs from their next order. */
	void FormUpNow(const TArray<AVLKing*>& Units, EVLFormation Shape);
	/**
	 * BACK INTO FORMATION AFTER A FIGHT (the owner, 2026-12-10: "If troops are in formation and they go and attack, when
	 * they finish attacking they should go back into formation"). A group given an order in a formation (any shape but
	 * Loose, two or more of a human side) is remembered as one (FFormationHold): its shape, the way it faces, where it
	 * stands, and each member's place. Its members' own fights (the auto-combat's picks, fighting back, a friend's call,
	 * a chase) used to leave each where its fight ended: an Aggressive troop walks back to its post only from beyond its
	 * 50 m leash, so a platoon that beat off a raid stood scattered over the field. Now, once the fight is over (nobody
	 * of it fighting or walking, the target of its attack order fallen, no foe's troop left for any of them to go for:
	 * UVLBattle::HasFoeToFight) for ReformDelay seconds, each walks back to its place and turns to face the formation's
	 * way (AVLKing::bArriveTurn). WHERE IT RE-FORMS:
	 *   - a move, standing or on the way (OrderMove, FormUpNow, the last leg of an attack-move or a patrol, a chain's walk):
	 *     at that move's goal, in its places. A group still marching was never broken (a march in formation keeps its
	 *     course, IsFormationMarch), so the goal is both "where it stood" and "where it was going";
	 *   - an attack order (OrderAttack, a chain's attack): where the survivors stand once its target has fallen (or they
	 *     have given it up, ReformGiveUp), facing the way they attacked. Walking back to where the order was given would
	 *     undo the ground they took; the player can move them on from there;
	 * and in the places of the shape worked out afresh (VLFormation::ComputeSlots) when one of the formation fell, so the
	 * survivors close the gaps; else each in its own place. The re-forming walk is the unit's own (an inner order, not an
	 * obeyed move): a foe that comes on meanwhile is fought, and the formation re-forms again after that fight.
	 * NOT: any newer order of the commander's (ClearStanding / ClearStandingForQueue drop the units from their formation;
	 * a route's or a chain's next leg records it anew), a guard (its ring of posts is its own formation: TickOrders keeps
	 * the guards at their posts), a follow, a roam, attack ground (the archers shoot until told otherwise), the hero the
	 * player plays, a tower or a ship, the enemy commander's troops (its squads place their own), a Loose group. The host's
	 * (authority) only. vl.Formation.Reform 0 switches it off.
	 */
	bool HoldsFormation(const AVLKing* Unit) const;
	static constexpr float ReformDelay = 1.5f;      // s of quiet (no fight, no foe for any of them) before they re-form
	static constexpr float ReformGiveUp = 6.f;      // s of quiet with the attack's target still up (out of reach): re-form anyway
	static constexpr float ReformCooldown = 3.f;    // s between two re-formings of one formation (a foe at the edge of reach)
	static constexpr float ReformSlack = 250.f;     // cm a member may stand off its place before the formation re-forms
	static const TCHAR* FormationName(EVLFormation Shape);
	bool SetFormationByName(const FString& Name);

	// ---- attacks. The part every kind of fighter shares: which dummy a click is on, and handing an attack order to
	// the selected units. The fighting itself is each kind's own combat component (swordsmen: UVLSwordsmanCombat,
	// VLSwordsmanCombat.*; archers: VLArcherCombat.*): add a kind in CanAttack, OrderAttack and StopAttack.
	/** Every training dummy (an actor tagged Dummy), sorted by name. */
	void GetDummies(TArray<AActor*>& Out) const;
	/** The training dummy drawn under a point of the viewport (the nearest to the camera), or null. */
	AActor* DummyAt(const class APlayerController* PC, const FVector2D& Point) const;
	/** Can this unit fight on orders? */
	static bool CanAttack(const AVLKing* Unit);
	/** Is it in a fight it was ordered into (not one of its own accord)? */
	static bool IsInOrderedFight(const AVLKing* Unit);
	/** Those of Units that can fight go and attack Target (a dummy) until they get another order; the others are
	 *  left as they are. Returns how many were ordered. */
	int32 OrderAttack(const TArray<AVLKing*>& Units, AActor* Target, bool bRun, bool bMarker = true);
	/**
	 * THE APPROACH IN FORMATION (the owner, 2026-11-30: a platoon sent to attack broke formation, each running at the
	 * target by his own way). A group of the player's that marches together (MarchTogether: a platoon in a formation,
	 * several troops selected) ordered at a foe further off than its engagement range first marches there in its
	 * formation, at the slowest member's pace (UpdateMarchPace, as any march). EACH MEMBER KEEPS ITS PLACE IN THE
	 * FORMATION UNTIL IT IS ITSELF IN RANGE (the owner, 2026-12-01: "they should hold formation until they are in range
	 * of the target"; ApproachEngageOf: a blade ApproachEngage from it, an archer most of her bow's reach, a catapult
	 * most of its): then it alone breaks off to the usual attack (a swordsman to his own place round the target, along a
	 * building's walls: UVLBattle::SiegeSlot; an archer shoots from where she stands), the rest marching on in their
	 * places. So the archers behind stop and shoot once they are in reach while the blades march on to it; the march's
	 * goal is a little short of the target, so every rank comes within its range; once nobody walks it any more the
	 * rest fall on it together. Members already in range when the order comes go at once. (Until 2026-12-01 the whole
	 * group fell on it once its front was within the longest range among them: a platoon with archers broke up 26 m
	 * off, its swordsmen running the rest of the way each by his own route.) A foe's unit that
	 * walks on is followed (the march aims again). Struck on the way, they keep their course and their formation (the
	 * owner, 2026-11-30: a march in formation is not peeled apart; IsFormationMarch), their archers shooting on the move;
	 * one in a fight when the order is given goes for the target at once by its own way, and all fall on it together
	 * (the order takes precedence: the owner, 2026-12-01). Given in OrderAttack (not
	 * for the units' own fights), so for a right click, a left click on a foe, the order stack and a Shift queue alike.
	 * Any other order ends it. ApproachTargetOf: the target the unit is marching on, or null.
	 */
	AActor* ApproachTargetOf(const AVLKing* Unit) const;
	static constexpr float ApproachEngage = 700.f;       // melee: from this far (to a building's walls, a foe's feet) they break off to their place
	static constexpr float ApproachMinExtra = 800.f;     // a member no further than its range and this goes at once, no march
	/** How far from the target the member breaks formation for its own attack (see above). */
	static float ApproachEngageOf(const AVLKing* Unit);
	static constexpr float ApproachMaxSeconds = 240.f;   // a march that never gets there attacks anyway (the map across is ~100 s)
	/** A unit fell (UVLBattle): out of the selection, its platoon and the tower. */
	void OnUnitDied(AVLKing* Unit);
	/** The unit drops the attack it was ordered to (OrderMove does this: any other order ends an attack). */
	void StopAttack(AVLKing* Unit);
	/** ATTACK GROUND (the owner, 2026-12-10: "have troops and buildings attack nothing, just where I click"). The
	 *  player gives it with Ctrl / Cmd + right click (the overview, and the hero view's command mode), or the
	 *  selection card's Attack ground button and then a click (ArmAttackGround; it lapses after AttackGroundSeconds, on
	 *  a right click, or with the click). The archers and catapults among the units shoot at the spot until another
	 *  order (within their reach and, a catapult, beyond its least distance: they walk or roll there first), or until
	 *  the foe's building the spot is on falls. NO FRIENDLY FIRE (the owner, 2026-12-11): a spot on their own side's
	 *  building or unit is refused (AVLKing::AttackGroundOn), and their shots never hurt their own side (an arrow
	 *  passes through friends, a building of theirs takes nothing, an aimed stone's blast spares them: UVLSiege's
	 *  bForce). Blades take no part (the input refuses a selection without a shooter). A selected building that shoots
	 *  takes it with a plain right click, or its card's Attack ground button (ArmBuildingGround): UVLBattle::OrderBuildingFire. */
	void ArmAttackGround(bool bArm);
	bool IsAttackGroundArmed() const;
	static constexpr float AttackGroundSeconds = 8.f;
	/** The building card's Attack ground button (a watch tower, the catapult tower, the castle, of the side the
	 *  interface commands): the next left click is where it shoots (AVLKing::BuildingFireAt). As ArmAttackGround's, it
	 *  lapses after AttackGroundSeconds, on a right click or Esc, or with the click. */
	void ArmBuildingGround(AActor* Building);
	/** The building armed by ArmBuildingGround while the arm stands, else null. */
	AActor* GetArmedBuilding() const;
	/** The archers and catapults among Units shoot at that spot (see above). Returns how many. */
	int32 OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun);
	/** Can it attack ground (an archer, a catapult: alive)? */
	static bool CanAttackGround(const AVLKing* Unit);
	/** Is it on an attack-ground order? Where it shoots. (The joining game: the host's word, AVLKing::NetOrders.) */
	bool GroundAimOf(const AVLKing* Unit, FVector& Out) const;

	// ---- standing orders (see the class comment)
	void OrderStop(const TArray<AVLKing*>& Units);
	void OrderHold(const TArray<AVLKing*>& Units);
	/** Points: one or more points of the ground (world cm); the patrol starts where the group stands. */
	void OrderPatrol(const TArray<AVLKing*>& Units, const TArray<FVector>& Points, bool bRun = false, EVLFormation Shape = EVLFormation::Line);
	/** One more point on the patrol these units are on together (a new patrol from where they stand if none). */
	void ExtendPatrol(const TArray<AVLKing*>& Units, const FVector& Point, EVLFormation Shape = EVLFormation::Line);
	/**
	 * The player's patrol (the owner, 2026-11-24): the units go to the first point (where they stand is no part of it),
	 * then walk first > ... > last and back along the same points (1 2 3 2 1 2 ...) until another order. One point:
	 * they go there and stay. (OrderPatrol, from where they stand round a loop, is the enemy commander's.)
	 */
	void OrderPatrolRoute(const TArray<AVLKing*>& Units, const TArray<FVector>& Points, bool bRun = false, EVLFormation Shape = EVLFormation::Line);
	/**
	 * Drafting the player's patrol: P (the button) begins it for Units, each left click drops a point (the overview: at
	 * the pointer; the hero view's command mode: at the crosshair), Enter starts it (OrderPatrolRoute), Esc or a right
	 * click cancels. The HUD draws the points and the way between them as they are dropped.
	 */
	void BeginPatrolDraft(const TArray<AVLKing*>& Units);
	bool IsPatrolDrafting() const { return bPatrolDrafting; }
	void AddPatrolDraftPoint(const FVector& Point);
	/** Starts the drafted patrol; false (and the draft goes) if it had no point or nobody is left to walk it. */
	bool FinishPatrolDraft(TArray<AVLKing*>* OutUnits = nullptr);
	void CancelPatrolDraft();
	const TArray<FVector>& GetPatrolDraft() const { return PatrolDraft; }
	void GetPatrolDraftUnits(TArray<AVLKing*>& Out) const;
	/** bQueue: one more point of the attack-move these units are on together (Shift + click). */
	void OrderAttackMove(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun = false, EVLFormation Shape = EVLFormation::Line, bool bQueue = false);
	/** Returns how many took a post (Builders do not guard; nobody guards itself). bTroops: Ward may be any living unit
	 *  of their side (V + click, the platoon panel's Option + click). Platoon: the guard is of that platoon: when Ward
	 *  falls it passes to the platoon's leader, else its nearest member, and ends only with the platoon. */
	int32 OrderGuard(const TArray<AVLKing*>& Units, AActor* Ward, bool bTroops = false, int32 Platoon = INDEX_NONE);
	/** The selection-style call for a whole platoon: its leader (else the member nearest its middle) is the ward, the
	 *  platoon's own members among Units are left out. Returns how many took a post. */
	int32 OrderGuardPlatoon(const TArray<AVLKing*>& Units, int32 Platoon);
	/** Can units of Team guard it: a standing building of theirs, or a living Builder or King of theirs; bTroops: any
	 *  living unit of theirs that can be ordered (not a tower's own archer). */
	bool CanBeGuarded(const AActor* Ward, int32 Team, bool bTroops = false) const;
	/** The platoon a guard was posted to (OrderGuardPlatoon), or INDEX_NONE. */
	int32 GuardPlatoonOf(const AVLKing* Unit) const;
	/** Every unit that the player's units guard (the HUD's shield over a ward). */
	void GetGuardedUnits(TArray<AVLKing*>& Out) const;
	/** Returns how many Spies set out. */
	int32 OrderRoam(const TArray<AVLKing*>& Units);
	/** Troops gone for good, quietly (no refund; the king cannot be dismissed). Returns how many. */
	int32 Dismiss(const TArray<AVLKing*>& Units);
	/** Units (Leader left out) fall in behind Leader in their formation and keep with it wherever it goes, re-sent
	 *  as it moves. FOLLOW ME COMES FIRST (2026-12-08): it ends whatever they were doing (an order, a post, a route,
	 *  a fight, a walk), and nothing of their own takes them off it (FollowAllowsFight); a fight is let go of once
	 *  Leader is FollowLeash from the follower, and it runs back. Ends with any other order, or when Leader falls or
	 *  the player hands over the controls (EndFollow): then they stand where they are. If the followers and Leader
	 *  share a platoon, Leader becomes its leader. Returns how many follow. */
	int32 OrderFollow(const TArray<AVLKing*>& Units, AVLKing* Leader, bool bMarker = true);
	/** The unit it follows (OrderFollow), if any. */
	AVLKing* FollowedBy(const AVLKing* Unit) const;
	/** Those following Leader (OrderFollow). */
	void GetFollowers(const AVLKing* Leader, TArray<AVLKing*>& Out) const;
	/** (2026-12-08) May Unit take a fight with Foe up of its own accord (an idle pick, fighting back, a friend's or a
	 *  building's call for help)? True unless it follows someone: then a blade only a foe within FollowEngage of its
	 *  leader, or one that strikes it from that close; an archer whatever her bow reaches from her place, but not while
	 *  he walks on and she stands (she shoots on the move once sent after him); and nothing while he is FollowLeash
	 *  from it (it is on its way back to him). */
	bool FollowAllowsFight(const AVLKing* Unit, const AActor* Foe) const;
	/** (2026-12-08) The player hands over the controls of Leader: those following him stop and stand where they are
	 *  (not an order apart: back on him, his platoon falls in again). */
	void EndFollow(AVLKing* Leader);

	// ---- order chains: Shift + click on foes and the ground queues them (attack unit 1, then unit 2, then a building,
	// then walk there), for the selection or, in the hero view, those under the hero's command
	struct FChainItem
	{
		TWeakObjectPtr<AActor> Target;      // an attack: the foe's unit or building
		FVector Ground = FVector::ZeroVector;   // a walk / an attack-move: where to (an attack: where its target stood when queued)
		bool bAttack = false;
		bool bRun = false;
		bool bAttackMove = false;           // a walk that fights what it meets (A + Shift + click: OrderAttackMove's queue)
	};
	/**
	 * Units take an order: Target (a foe's unit or building: attack it) or a walk to Ground in Shape. Not bQueue: at
	 * once, in place of whatever they were doing (an attack is then the first item of their chain, so Shift adds to
	 * it). bQueue: on the end of the chain they are on; with none, a chain that starts once they are done with what
	 * they are doing (a walk or their pathway, an attack-move, a fight they were ordered into; a patrol, guard or
	 * follow is ended). FIRST IN, FIRST OUT (the owner, 2026-12-01: "every shift-click operation ... like a queue"):
	 * units of several chains each get it on the end of their own chain; a part of a chain selected alone takes a copy
	 * of that chain and the item goes on the end of the copy (the rest keep theirs as it was). Items are done in
	 * turn, never re-sorted: an attack once its target has fallen or been razed (or none of them is on it any more:
	 * out of reach), a walk once they are there, an attack-move once its way is walked; an attack on one fallen
	 * meanwhile is passed over, the next in order taken. Rejoin: when the chain runs out after an attack, they fall in behind that unit
	 * (OrderFollow): the hero's followers commanded from his view. Returns true if anyone took it.
	 */
	bool OrderChain(const TArray<AVLKing*>& Units, AActor* Target, const FVector& Ground, bool bRun, EVLFormation Shape, bool bQueue, AVLKing* Rejoin = nullptr);
	/**
	 * THE ORDER STACK: NO LONGER PUSHED (the owner, 2026-11-30: a fresh command replaces any objective it supersedes, and
	 * it is never resumed later). A new attack given at once (no Shift) ends the chain the units were on, as a plain move
	 * does: once its target falls they go on to what was Shift-queued after IT, else they follow their stance. Only the
	 * units' own interruptions (fighting back, helping a friend, defending themselves on a building attack) save and
	 * resume an objective (SaveAttack / SaveWalk). Shift queues as below. What follows is the stack as it was
	 * (OrderChain's bPushOnStack, now false):
	 * THE ORDER STACK (the owner's call, 2026-11-29). An attack given at once (no Shift) to units that are all on one
	 * chain is PUSHED onto it: the new target first, then what the chain still had to do (the target it was on, the
	 * rest of its items; the same target once only). So "attack the watch tower", then "attack the farm": they go for
	 * the farm, and once it is razed they pop back to the tower (an item whose target has fallen meanwhile is passed
	 * over). The same for the overview's clicks and the hero view's command mode (both come through OrderChain), and in
	 * a multiplayer match on the host (the order is sent there). Only an attack pushes, and only onto a chain whose
	 * item under way is an attack. A PLAIN MOVE (a right click on the ground, no Shift) clears the stack and they go
	 * there (the owner, 2026-11-30: "if you right-click, that's where they're going"; the push of plain moves of
	 * 2026-11-29 was a misunderstanding). Shift + a move or an attack goes on the end of the queue (the chain; with
	 * none and only walks, their pathway), done in turn: for single troops and platoons alike, in the overview and the
	 * hero view's command mode. Units from several chains each keep their own stack under a pushed attack (one order
	 * for all of them, a chain per old chain). While the item on top is an attack, a unit struck by another foe within
	 * its view fights it and then goes back to that target (SaveAttack, RETALIATION below): the stack does not move
	 * meanwhile. What clears the stack: a plain move, Stop, Hold, a patrol, guard, follow, attack-move, garrison, an
	 * attack given while no attack is under way, or any other order. At most MaxOrderStack items.
	 */
	static constexpr int32 MaxOrderStack = 8;
	/** Is it on a chain (its first order under way, or waiting for what it is doing)? */
	bool HasChain(const AVLKing* Unit) const;
	/** Is it on an attack-move's way (a route that stops at its last point, not a patrol)? */
	bool OnAttackMove(const AVLKing* Unit) const;
	/** Has it orders a Shift order must wait for (a chain, an attack-move, an attack it was ordered into)? */
	bool HasQueuedOrders(const AVLKing* Unit) const;
	/** Every chain (the HUD's numbered markers): its living members, its items in order (the first under way if
	 *  bStarted), and whom it rejoins. */
	struct FChainView
	{
		TArray<AVLKing*> Members;
		TArray<FChainItem> Items;
		bool bStarted = false;
		AVLKing* Rejoin = nullptr;
		int32 Id = 0;
	};
	void GetChains(TArray<FChainView>& Out) const;
	/** (2026-12-08, follow me first) A follower in a fight lets go of it once its leader is this far from it (it was 24 m). */
	static constexpr float FollowLeash = 1600.f;
	/** ... and takes a fight up only with a foe this near its leader (or one that strikes it from that close). */
	static constexpr float FollowEngage = 1100.f;
	/** Ends whatever standing order these units are on (patrol, attack-move route, guard, hold, roam). */
	void ClearStanding(const TArray<AVLKing*>& Units);
	/** Walks the patrols and attack-moves, keeps guards at their posts, moves the roamers on (UVLBattle::Tick). */
	void TickOrders(float Dt);
	/** Multiplayer, the joining game (UVLBattle's tick there): the platoon of the unit its player plays, if that unit
	 *  leads it, is told to the host whenever it changes (AVLPlayerController::ServerGuard), so that the host keeps it
	 *  with the played leader as it keeps its own (TickPlatoonLeads). The host: NetSetRemoteGuard stores it. */
	void NetTickGuard(float Dt);
	void NetSetRemoteGuard(const TArray<AVLKing*>& Members, int32 Team);
	/** Multiplayer, the host: the joining player's platoons as its game has them (AVLPlayerController::ServerPlatoons;
	 *  that game sends them from NetTickGuard whenever they change), and the platoon it flagged for recruits. */
	void NetSetRemotePlatoons(const TArray<struct FVLNetPlatoon>& InPlatoons, int32 Rally, int32 Team);
	/** ... the platoon a recruit of that player's joins (Feed: the building's Joins row, else the flagged platoon if
	 *  it has room; a catapult only Feed), or INDEX_NONE; it is counted in it here at once. Out: where the platoon
	 *  stands, its leader, and whether it had anyone before. */
	int32 NetRemoteJoin(AVLKing* Recruit, int32 Feed, bool bSiege, FVector& OutCentre, AVLKing*& OutLeader, bool& bOutHadMembers);
	/**
	 * A rejoin (AVLGameMode::IsRejoinPending). The host, as the player comes back: each of that side's units is told its
	 * platoon as that player's game last had it (AVLKing::NetPlatoon: the index, + NetPlatoonLeads for its leader; -1
	 * none), so that the new game puts it back in as it arrives; Out: each platoon's stance and the recruits' platoon.
	 */
	void NetMarkRemotePlatoons(int32 Team, TArray<uint8>& OutStances, int32& OutRally);
	static constexpr int8 NetPlatoonLeads = 8;
	/** ... the joining game, its match first seen under way (AVLGameState): its platoons wait for the host's word
	 *  (NetRestorePlatoons, or a few seconds) before units are put in them and they are told to the host. */
	void NetBeginRejoin();
	/** ... and the host's word: the platoons' stances and the recruits' platoon (AVLPlayerController::ClientRejoined). */
	void NetRestorePlatoons(const TArray<uint8>& Stances, int32 Rally);
	/** Multiplayer, the host: what one of the joining player's units is doing, for that player's screen (AVLKing::
	 *  NetOrders). In the joining game the calls the HUD makes (GetRoute, GetChains, GuardWardOf, GetGuardedUnits,
	 *  GetGuards, GuardPlatoonOf, IsRoaming, FollowedBy, GetFollowers, HasChain, GetGarrison) answer from it. */
	void NetFillOrders(const AVLKing* Unit, FVLNetUnitOrders& Out) const;
	/** UVLBattle::Damage: a unit was struck (a roaming Spy runs home). */
	void OnStruck(AVLKing* Victim, AActor* By);
	/**
	 * RETALIATION on an interruptible walk (UVLBattle::TickAutoCombat; the owner's call, 2026-11-29): a unit struck
	 * on a plain move by a foe within its sight stops to fight it and then walks on. SaveWalk keeps what it was walking
	 * (the goal and the rest of its pathway); ResumeWalk puts it back on that walk (false: nothing saved) and forgets
	 * it. Any order given to the unit (ClearStanding) forgets it too.
	 */
	void SaveWalk(AVLKing* Unit);
	bool HasSavedWalk(const AVLKing* Unit) const;
	bool ResumeWalk(AVLKing* Unit);
	void DropSavedWalk(const AVLKing* Unit);
	/**
	 * SELF-DEFENCE on an attack order on a BUILDING (UVLBattle::TickAutoCombat; the owner, 2026-12-01: the order takes
	 * precedence, so only a close threat, a troop striking it or shooting it from within its own weapon's reach, and
	 * never on an order at a unit): it turns to fight that one, and afterwards goes back to the building. The order is never dropped:
	 * SaveAttack keeps the target (the order stack, its chain, still has it first), ResumeAttack orders it at that
	 * target again (false: nothing saved, or the target has fallen meanwhile) and forgets it. Any order given to the
	 * unit (ClearStanding) forgets it too.
	 */
	void SaveAttack(AVLKing* Unit, AActor* Target);
	bool HasSavedAttack(const AVLKing* Unit) const;
	AActor* SavedAttackOf(const AVLKing* Unit) const;
	bool ResumeAttack(AVLKing* Unit);
	void DropSavedAttack(const AVLKing* Unit);
	/** Who is fighting back right now (the HUD's lines, vl.Chains): the unit, the foe it answers, and what it goes back
	 *  to afterwards: the target it was ordered at (Resume), or the next point of the walk it broke off (bWalk, WalkTo). */
	struct FRetaliation
	{
		AVLKing* Unit = nullptr;
		AActor* Foe = nullptr;
		AActor* Resume = nullptr;
		bool bWalk = false;
		FVector WalkTo = FVector::ZeroVector;
	};
	void GetRetaliations(TArray<FRetaliation>& Out) const;
	/** Set while an order is given on the units' own account (TGuardValue): it does not end their standing orders. */
	bool bInnerOrder = false;
	/** Set (with bInnerOrder) while a unit takes a fight up of its own accord (UVLBattle::Engage: its own pick, fighting
	 *  back, helping a friend), not for its commander's orders given on its behalf (a chain's next item, the attack
	 *  order's fall-in after its march, ResumeAttack): the combat components bound only these (Hold stays put, a target
	 *  it could not reach is passed over). */
	bool bOwnFight = false;
	/** cm round its ward a guard fights in (a foe that struck the ward or the guard: 1.8 times as far). */
	static constexpr float GuardLeash = 1800.f;
	// what a unit is on (the HUD, the AI)
	/** The thing it guards, if it is on guard. OutLeash: how far from it the guard goes for foes. */
	AActor* GuardWardOf(const AVLKing* Unit, float* OutLeash = nullptr) const;
	void GetGuards(const AActor* Ward, TArray<AVLKing*>& Out) const;
	bool IsRoaming(const AVLKing* Unit) const;
	/** The route it walks with its group, if any: its points, whether it loops (a patrol), the one it heads for. */
	bool GetRoute(const AVLKing* Unit, TArray<FVector>& OutPoints, bool& bOutLoop, int32& OutNext, int32* OutId = nullptr, bool* bOutPingPong = nullptr) const;
	/** Patrol routes belonging to the player's commanded side (for the minimap, without scanning every unit). */
	struct FPatrolDraw
	{
		int32 Id = 0;
		TArray<FVector> Points;
		bool bPingPong = false;
	};
	void GetPatrolRoutes(TArray<FPatrolDraw>& Out) const;
	/** "Patrolling", "Guarding the Castle", "Holding", "Roaming", "Attack-move", or empty: for the selection panel. */
	FString DescribeOrders(const TArray<AVLKing*>& Units) const;
	// march together: on the march everyone keeps the slowest one's pace (always in a formation; Loose: the setting)
	bool MarchTogether(const TArray<AVLKing*>& Units, EVLFormation Shape) const;
	/**
	 * A PLATOON OR GROUP MOVING IN FORMATION (the owner, 2026-11-30: it "continues on course and keeps formation"): the
	 * unit is walking a group move given in a formation (OrderMove with a shape other than Loose, so a march of its own
	 * MarchId; the legs of an approach in formation too), not an attack-move, a patrol or a follow (those fight what
	 * they meet). Nothing of the units' own (fighting back, a chase, coming to a friend's help) takes such a member off
	 * its course (UVLBattle::TickAutoCombat); its archers shoot on the move. A plain move of loose units is not one.
	 */
	bool IsFormationMarch(const AVLKing* Unit) const;
	bool SelectionMarchTogether() const;
	/** M: the setting of the selected platoon (else of loose selections), on / off; a march under way follows. */
	void ToggleMarchTogether();
	/**
	 * The pace of every march under way, in one place: a group order that marches together (OrderMove, and so the
	 * legs of a patrol or an attack-move, a Shift pathway, followers sent after their leader) gives its units one
	 * AVLKing::MarchId. Each unit on a march walks no faster than the slowest of those marching with it: its march's,
	 * and, a platoon member, the platoon's members on a march (walking or running, each at the speed it was sent at).
	 * And the march closes up as it goes: those ahead of the body along the way slow down, those behind hurry (up to
	 * their run), since troops of one pace never close a gap by themselves (the constants below).
	 * A unit in a fight or a chase, played by hand, or no longer on an order is at its own pace and counts for
	 * nobody's. Called when an order is given, when a platoon's members change or one falls, and four times a
	 * second (TickOrders) so a march follows whoever drops out of it or joins it.
	 */
	void UpdateMarchPace();
	// A march closes up along its way (UpdateMarchPace; cm of the way left to walk):
	static constexpr float MarchSlack = 250.f;         // this far ahead of / behind the body nothing changes
	static constexpr float MarchSlowest = 0.4f;        // the slowest those ahead go, as a share of the march's pace
	static constexpr float MarchStraggler = 6000.f;    // one further behind the body's middle than this is not waited for
	static constexpr float MarchRearShare = 0.9f;      // the body's rear: the walker with this share of the march ahead of him (the rearmost tenth catches up)
	static constexpr float MarchSettle = 900.f;        // the last of the way: each to its own place, at the march's pace
	// the player's armed clicks
	void Arm(EVLArm Mode);
	EVLArm GetArmed() const;
	/** A: attack-move. (Attack ground: Ctrl + right click, or the selection card's button: ArmAttackGround.) */
	void CycleAttackArm();
	/** K: the first press asks (an alert), a second within DismissAskSeconds dismisses the selection's troops. */
	void DismissCommand();
	bool IsDismissAsked() const;
	static constexpr float DismissAskSeconds = 2.5f;
	static constexpr float ArmSeconds = 10.f;
	/** Does the selection have anyone who can guard (V)? */
	bool SelectionCanGuard() const;

	// ---- platoons (1..6)
	static constexpr int32 MaxPlatoons = 6;
	/** (2026-12-10) Several ships selected together, the commander's Selected first, and the ships of each number's
	 *  group (Ctrl + N with ships selected). The rules are the ships' own: AVLTroopShip::GetSelectedShips and its
	 *  neighbours (VLTroopShipSelect.cpp). Local to this game, as the troops' selection. */
	TArray<TWeakObjectPtr<class AVLTroopShip>> ShipSelection;
	TArray<TWeakObjectPtr<class AVLTroopShip>> ShipGroups[MaxPlatoons];
	void AssignPlatoon(int32 Index, const TArray<AVLKing*>& Units);
	void AddToPlatoon(int32 Index, const TArray<AVLKing*>& Units);
	/** These units out of platoon Index (the rest stay in it; a platoon left with nobody is disbanded). */
	void RemoveFromPlatoon(int32 Index, const TArray<AVLKing*>& Units);
	/** Is every one of these units in platoon Index (the selection already assigned to it, alone or with others)? */
	bool AllInPlatoon(int32 Index, const TArray<AVLKing*>& Units) const;
	void GetPlatoon(int32 Index, TArray<AVLKing*>& Out) const;
	EVLFormation PlatoonFormation(int32 Index) const { return Platoons[FMath::Clamp(Index, 0, MaxPlatoons - 1)].Formation; }
	EVLStance PlatoonStance(int32 Index) const { return Platoons[FMath::Clamp(Index, 0, MaxPlatoons - 1)].Stance; }
	/** The platoon panel's buttons: the next formation / stance of platoon Index (the stance pushed to its members),
	 *  and breaking it up (Delete; its troops stay where they are). */
	void CyclePlatoonFormation(int32 Index);
	void CyclePlatoonStance(int32 Index);
	/** The same with the state picked from the platoon row's list (2026-12-11); the Cycle calls go through these. */
	void SetPlatoonFormation(int32 Index, EVLFormation Shape);
	void SetPlatoonStance(int32 Index, EVLStance Stance);
	void DisbandPlatoon(int32 Index);
	/** G: the selection's stance, Aggressive > Defensive > Hold (its platoon's, pushed to the members; else each unit's). */
	void CycleStance();
	/** The same with a stance picked (the command card's stance list, 2026-12-11): the selection's platoon and every
	 *  selected unit take it, sent to the host as the cycle's was (EVLNetOrder::Stance). CycleStance goes through it. */
	void SetStance(EVLStance Stance);
	static constexpr int32 NumStances = 3;
	/** The selection's stance (its platoon's, or its first unit's). */
	EVLStance SelectionStance() const;
	static const TCHAR* StanceName(EVLStance Stance);
	/** The platoon these units are exactly the members of, or INDEX_NONE. */
	int32 PlatoonOf(const TArray<AVLKing*>& Units) const;
	/** The platoon a unit is in (the first, if several), or INDEX_NONE; every living member's at once (the HUD, once
	 *  a frame); the selection as a set (IsSelected for many units). */
	int32 PlatoonIndexOf(const AVLKing* Unit) const;
	void GetPlatoonMap(TMap<const AVLKing*, int32>& Out) const;
	void GetSelectionSet(TSet<const AVLKing*>& Out) const;
	/** "Swordsmen", "Archers", "Mixed host", ... from who is in it. */
	FString PlatoonName(int32 Index) const;
	FVector PlatoonCentre(int32 Index) const;
	/**
	 * Platoon leaders. A platoon gets one when it is formed (Ctrl + N, the starting army, the first recruit into an
	 * empty one): King David if he is in it, else its longest-serving troop that is not a Builder; a leader re-formed
	 * into the same platoon keeps the post. If the leader falls (or leaves the platoon, or it is disbanded) the
	 * platoon has none: there is no succession, and it carries on as a plain group. A member becomes leader when the
	 * player takes control of it (MakeLeader) or when platoon members are ordered to follow it (OrderFollow). A
	 * leader takes the front-middle slot of its formation on a move, so the platoon forms up on it.
	 * King David always leads the platoon he is in (the king's guard): nobody else takes it from him, he takes it
	 * when he joins one, and when he falls and rises again at the castle he goes back into it and leads it again
	 * (KingPlatoon; TickPlatoonLeads keeps it so after a load or a re-forming too).
	 * (2026-12-07) Jonathan, the second hero, leads the platoon he is in in the same way unless King David is in it
	 * too (the King's guard stays the King's); when he falls and comes back to the castle he goes back into the
	 * platoon he fell from (JonathanPlatoon) and leads it again (HeroIn, TickJonathanRejoin).
	 * While the player plays a platoon's leader (the hero view) all its other members follow it (OrderFollow): all
	 * of them when he takes control, and from then on any that come free (an order done, a fight over, a recruit
	 * joining, the king risen again), so an order given to them still works and they fall back in after it.
	 */
	AVLKing* GetPlatoonLeader(int32 Index) const;
	bool IsPlatoonLeader(const AVLKing* Unit) const;
	/** Unit becomes its platoon's leader (false: it is in none, or a hero, King David or Jonathan, leads that platoon). bRally: the
	 *  platoon's members fall in behind it (OrderFollow) as well: all but those in the tower, at a Builder's work
	 *  or in a fight (they follow once free: TickPlatoonLeads). */
	bool MakeLeader(AVLKing* Unit, bool bRally = false);
	/** UVLBattle: King David rose again at the castle: back into the platoon he fell from (KingPlatoon), leading it. */
	void OnKingRevived(AVLKing* King);
	/** The platoon King David fell from while he is down (his guard: Jonathan may call it with G or command it with
	 *  R), or INDEX_NONE. */
	int32 GetFallenKingPlatoon() const { return KingPlatoon; }
	/**
	 * The recruits' platoon (the platoon panel's flag, the main game's "recruits join here"): new swordsmen and
	 * archers from every barracks and range join it and march to it (UVLBattle::SpawnRecruit), unless the building
	 * has its own Joins platoon. One at a time; cleared by clicking the flag again, by disbanding the platoon or when
	 * its last troop falls. A platoon of RallyPlatoonCap or more takes no more: they wait in the yard as before.
	 */
	void SetRallyPlatoon(int32 Index);
	/** The flagged platoon, or INDEX_NONE (none, or it has nobody left). */
	int32 GetRallyPlatoon() const;
	/** The flagged platoon if it can take one more recruit, else INDEX_NONE. */
	int32 RallyPlatoonFor() const;
	static constexpr int32 RallyPlatoonCap = 24;

	// ---- the watch tower
	/** Does this building have a lookout archers can man (tag Lookout:..., from SM_WatchTower.json)? */
	static bool IsTower(const AActor* Building);
	/** The archers among Units walk to the tower's door and appear on its lookout; the others go and stand by the door.
	 *  Off while bAllowTroopsUpTowers is false (the rule since 2026-11-29: a tower is manned only by its own archers,
	 *  one more per level; UVLBattle::TickTowerGuards): then it does nothing. */
	static constexpr bool bAllowTroopsUpTowers = false;
	void OrderGarrison(const TArray<AVLKing*>& Units, AActor* Tower, bool bRun);
	/** Everyone on the lookout comes down and forms up in front of the door (the tower's own archers stay up). */
	void EmptyTower(AActor* Tower);
	/** Puts a unit straight on a free post of the tower's lookout (the tower's own archers, UVLBattle). False if none
	 *  is free. */
	bool PutOnLookout(AVLKing* Unit, AActor* Tower);
	int32 FreePosts(const AActor* Tower) const;
	int32 TowerCount(const AActor* Tower) const;
	int32 TowerCapacity(const AActor* Tower) const;
	void GetGarrison(const AActor* Tower, TArray<AVLKing*>& Out) const;
	/** Called by a unit when its order ends (it arrived, or gave up). */
	void OnOrderEnded(AVLKing* Unit, bool bArrived);

	// ---- feedback for the HUD: where the last orders went
	struct FMarker
	{
		FVector At;
		double Time;
	};
	const TArray<FMarker>& GetMarkers() const { return Markers; }
	/** An order's marker there (one given outside the calls here: a Builder's queued walk). */
	void ShowMarker(const FVector& At) { AddMarker(At); }
	static constexpr float MarkerSeconds = 0.7f;

private:
	friend struct FVLSaveIO;        // (saved games, VLSave.*)
	struct FPlatoon
	{
		TArray<TWeakObjectPtr<AVLKing>> Members;
		EVLFormation Formation = EVLFormation::Smart;
		EVLStance Stance = EVLStance::Aggressive;
		bool bMarchTogether = true;
		TWeakObjectPtr<AVLKing> Leader;     // (none: no leader; see GetPlatoonLeader)
	};
	/** One unit keeping with the one it follows (OrderFollow). */
	struct FFollower
	{
		TWeakObjectPtr<AVLKing> Unit;
		TWeakObjectPtr<AVLKing> Leader;
		FVector2D SentFor = FVector2D(1e9f, 1e9f);  // where the leader was when it was last sent after it
		double SentAt = -100.0;
		// (2026-12-08, calm following: TickFollowGroup)
		FVector2D Local = FVector2D::ZeroVector;    // its place in the formation behind the leader: along the way it goes, to its right
		bool bSlot = false;                         // (it has a place: kept from one update to the next)
		FVector Goal = FVector::ZeroVector;         // where its place is on the ground now
		FVector Sent = FVector::ZeroVector;         // the goal it was last sent to
		bool bSent = false;                         // (false: to be sent again, as after a fight)
		double NextPlan = 0.0;                      // no new walk for it before this (its own beat: not all on one frame)
		FVector2D LastDir = FVector2D::ZeroVector;  // (vl.Follow.Log: the way it went a tick ago)
	};
	TArray<FFollower> Followers;
	/** A leader's followers as one formation (2026-12-08, the owner: "every movement causes the troops to recalculate,
	 *  which makes them just scramble in place"). The formation is anchored where the leader last stood and faces the
	 *  way he TRAVELS (from one anchor to the next), not the way he looks; it is moved only once he is FollowDeadband
	 *  from the anchor, and no more than twice a second. */
	struct FFollowGroup
	{
		TWeakObjectPtr<AVLKing> Leader;
		FVector Anchor = FVector::ZeroVector;
		FVector2D Heading = FVector2D(1.f, 0.f);
		FVector2D SlotHeading = FVector2D(1.f, 0.f);    // the heading the places were given out for
		int32 Slots = 0;                                // how many places were given out
		float Look = 0.f;                               // he is on the move: the goals are this far ahead of the places
		bool bInit = false;
		bool bMoving = false;
		bool bDirty = true;                             // the goals are to be worked out again
		double AnchoredAt = -100.0;
	};
	TArray<FFollowGroup> FollowGroups;
	void TickFollowers();
	void TickFollowGroup(AVLKing* Leader, const TArray<int32>& All, const TArray<int32>& Free, double Clock);
	/** King David leads his platoon; the members of a played leader's platoon follow it (see GetPlatoonLeader). */
	void TickPlatoonLeads();
	/** Multiplayer, the host: the troops of the joining player's played leader's platoon (NetSetRemoteGuard). */
	TArray<TWeakObjectPtr<AVLKing>> RemoteGuard;
	/** ... the joining game: what it last told the host (NetTickGuard). */
	TArray<TWeakObjectPtr<AVLKing>> GuardSent;
	float GuardClock = 0.f;
	struct FRemotePlatoon
	{
		TArray<TWeakObjectPtr<AVLKing>> Members;
		TWeakObjectPtr<AVLKing> Leader;
		EVLStance Stance = EVLStance::Aggressive;
	};
	FRemotePlatoon RemotePlatoons[MaxPlatoons];
	int32 RemoteRally = INDEX_NONE;
	/** ... the joining game: the platoons as last told to the host. */
	TArray<struct FVLNetPlatoon> PlatoonsSent;
	int32 RallySent = -2;
	/** ... the joining game after a rejoin: waiting for the host's word on the platoons (seconds left; 0 none), and the
	 *  recruits' platoon it gave, flagged once that platoon has members here again. */
	float NetRestoreWait = 0.f;
	int32 NetRestoreRally = INDEX_NONE;
	/** ... the joining game: its own player's living units (the readers of AVLKing::NetOrders go through them). */
	TArray<AVLKing*> NetOwnUnits() const;
	/** Has it nothing it was told to do (no order, post, route, follow, tower, Builder's work, chain, fight)? */
	bool IsFreeToFollow(const AVLKing* M) const;
	/** The player's King David, alive, in platoon Index? */
	AVLKing* KingIn(int32 Index) const;
	/** The hero who leads platoon Index: King David if he is in it (KingIn), else the player's Jonathan, alive, in it. */
	AVLKing* HeroIn(int32 Index) const;
	/** Jonathan back in the field after a fall: into the platoon he fell from (JonathanPlatoon), leading it. */
	void TickJonathanRejoin();
	/** The most senior of Units to lead them (see GetPlatoonLeader), or null. */
	static AVLKing* PickLeader(const TArray<AVLKing*>& Units);
	/** A group's way through points: a patrol (loops) or an attack-move (stops at the last). */
	struct FRoute
	{
		TArray<TWeakObjectPtr<AVLKing>> Members;
		TArray<FVector> Points;
		int32 Next = 0;
		bool bLoop = true;
		bool bRun = false;
		EVLFormation Shape = EVLFormation::Line;
		float Settle = 0.f;         // seconds before it next looks whether the leg is done
		int32 Tries = 0;            // legs walked again after a fight (or a block) that left them short of the point
		int32 Id = 0;
		bool bPingPong = false;     // the player's patrol: there and back along the points (OrderPatrolRoute)
		int32 Dir = 1;              // (which way it goes along them now)
	};
	bool bPatrolDrafting = false;
	TArray<FVector> PatrolDraft;
	TArray<TWeakObjectPtr<AVLKing>> PatrolDraftUnits;
	struct FGuardPost
	{
		TWeakObjectPtr<AVLKing> Unit;
		TWeakObjectPtr<AActor> Ward;
		FVector2D Offset = FVector2D::ZeroVector;   // from the ward's middle (a unit) / the post itself (a building)
		FVector2D SentFor = FVector2D(1e9f, 1e9f);  // where the ward was when it was last sent to its post
		bool bSent = false;
		int32 Platoon = INDEX_NONE;                 // a platoon's guard: the ward is one of its members (see OrderGuard)
	};
	struct FRoamer
	{
		TWeakObjectPtr<AVLKing> Unit;
		TArray<FVector2D> Visited;
		float LegTime = 0.f;
	};
	void IssueLeg(FRoute& R);
	struct FChain
	{
		TArray<TWeakObjectPtr<AVLKing>> Members;
		TArray<FChainItem> Items;           // [0] is under way once bStarted
		bool bStarted = false;
		EVLFormation Shape = EVLFormation::Line;
		TWeakObjectPtr<AVLKing> Rejoin;
		float Settle = 0.f;                 // seconds before it next looks whether the item is done
		int32 Id = 0;
		int32 RouteId = 0;                  // an attack-move item under way: its route (done when that is gone)
	};
	TArray<FChain> Chains;
	int32 NextChainId = 1;
	/** A walk broken off to fight back (SaveWalk): the legs left (its goal first), and at a run or not. */
	struct FSavedWalk
	{
		TArray<FVector> Legs;
		bool bRun = false;
	};
	TMap<TWeakObjectPtr<AVLKing>, FSavedWalk> SavedWalks;
	/** The target of an attack order broken off to fight back (SaveAttack). */
	TMap<TWeakObjectPtr<AVLKing>, TWeakObjectPtr<AActor>> SavedAttacks;
	void IssueChainItem(FChain& C);
	void TickChains(float Dt);
	/** Shift: Item on the end of each of Units' chains (a part of a chain selected alone: on a copy of it), and a new
	 *  chain that waits for what they are doing for those on none. FIFO, see OrderChain. */
	void QueueChainItem(const TArray<AVLKing*>& Units, const FChainItem& Item, EVLFormation Shape, AVLKing* Rejoin);
	/** What a Shift order ends: a patrol, guard, follow, roam or hold; NOT what they are doing now that the queue
	 *  comes after (a walk and its pathway, a fight back on one, an attack-move, a march on a target). */
	void ClearStandingForQueue(const TArray<AVLKing*>& Units);
	/** An attack-move's way for Units from where they stand (no standing order of theirs ends); returns its id. */
	int32 StartAttackMoveRoute(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun, EVLFormation Shape);
	/** A group marching on its target in formation (THE APPROACH IN FORMATION, OrderAttack). */
	struct FApproach
	{
		TArray<TWeakObjectPtr<AVLKing>> Members;
		TWeakObjectPtr<AActor> Target;
		FVector AimedAt = FVector::ZeroVector;      // where the target was when the march was last aimed
		EVLFormation Shape = EVLFormation::Line;
		float Engage = 0.f;                         // cm from the target the front falls on it
		float Clock = 0.f;
		float Age = 0.f;
		float LastAim = 0.f;
		bool bRun = false;
	};
	TArray<FApproach> Approaches;
	/** A group remembered in its formation (BACK INTO FORMATION AFTER A FIGHT, HoldsFormation). */
	struct FFormationHold
	{
		TArray<TWeakObjectPtr<AVLKing>> Members;
		TArray<FVector> Slots;                      // each member's place (Members' order); empty: worked out at the re-forming
		FVector Anchor = FVector::ZeroVector;       // the formation's middle
		FVector2D Facing = FVector2D(1.f, 0.f);
		EVLFormation Shape = EVLFormation::Smart;
		TWeakObjectPtr<AActor> Target;              // an attack order's target: they re-form where they stand once it falls
		bool bAtSurvivors = false;
		bool bGap = false;                          // one of it fell: the places are worked out afresh for the survivors
		double QuietSince = -1.0;
		double ReformedAt = -100.0;
		float Clock = 0.f;
		int32 Tries = 0;                            // re-formings with no fight between them (a place it cannot reach: given up at 3)
		int32 Id = 0;
	};
	TArray<FFormationHold> FormationHolds;
	int32 NextHoldId = 1;
	bool bNoFormationHold = false;  // (an approach's march: the attack order has its formation already)
	/** Units remembered as one formation from now on (out of any other); Slots: each one's place, or empty. */
	void KeepFormation(const TArray<AVLKing*>& Units, const TArray<FVector>& Slots, const FVector& Anchor, const FVector2D& Facing, EVLFormation Shape, AActor* Target = nullptr);
	/** Out of their formation (a newer order). bFell: a gap the survivors close. */
	void ForgetFormation(const TArray<AVLKing*>& Units, bool bFell = false);
	void TickFormationHolds(float Step, double Now);
	void Reform(FFormationHold& H, double Now);
	bool bChainOrder = false;       // IssueChainItem: the chain's attack may march there in formation too
	/** Those of Units that march on Target in formation (taken out of Units); returns how many. */
	int32 StartApproach(TArray<AVLKing*>& Units, AActor* Target, bool bRun);
	void AimApproach(FApproach& A);
	void TickApproaches(float Dt);
	int32 FindRoute(const TArray<AVLKing*>& Units, bool bLoop) const;
	bool WardPos(const AActor* Ward, FVector& Out) const;
	bool PickRoamPoint(FRoamer& R);
	void GuardPostWorld(const FGuardPost& G, FVector2D& Out) const;
	TArray<FRoute> Routes;
	TArray<FGuardPost> GuardPosts;
	TArray<FRoamer> Roamers;
	int32 NextRouteId = 1;
	float OrdersClock = 0.f;
	bool bQuietMove = false;        // a leg of a standing order: no order marker
	bool bLooseMarchTogether = true;
	/** Units given a march (MarchId) that UpdateMarchPace looks after; let go of once off it. */
	TArray<TWeakObjectPtr<AVLKing>> Marchers;
	int32 NextMarchId = 1;
	/** The marches given in a formation (IsFormationMarch); forgotten once nobody walks them (UpdateMarchPace). */
	TSet<int32> FormationMarches;
	/** A unit taken out of its platoon (or the platoon broken up): its own pace again, off the march. */
	void LeftPlatoon(AVLKing* Unit);
	EVLArm Armed = EVLArm::None;
	double ArmedAt = -1.0;
	TWeakObjectPtr<AActor> ArmedBuilding;      // ArmBuildingGround's (Armed is AttackGround)
	double DismissAskedAt = -100.0;
	struct FTower
	{
		TWeakObjectPtr<AActor> Actor;
		TArray<TWeakObjectPtr<AVLKing>> Posts;      // who stands at each post of the lookout (or is on the way to it)
	};
	FTower& TowerFor(AActor* Tower);
	const FTower* FindTower(const AActor* Tower) const;
	bool PostWorld(const AActor* Tower, int32 Post, FVector& OutFeet, FRotator& OutFacing) const;
	/** Ground by the tower's door, on the town's own ground. */
	FVector DoorPoint(const AActor* Tower) const;
	void Enter(AVLKing* Unit, AActor* Tower);
	/** Down from the lookout, to the door (or as near it as there is room). */
	void Leave(AVLKing* Unit);
	void Detach(AVLKing* Unit);
	void AddMarker(const FVector& At);

	TArray<TWeakObjectPtr<AVLKing>> Selection;
	FPlatoon Platoons[MaxPlatoons];
	int32 RallyPlatoon = INDEX_NONE;
	int32 KingPlatoon = INDEX_NONE;     // the platoon King David fell from: he goes back into it when he rises
	int32 JonathanPlatoon = INDEX_NONE; // the platoon Jonathan fell from: he goes back into it when he returns
	/** (2026-12-07) Units given an order of the commander's own (ClearStanding, not an inner order) since they last
	 *  followed: an order ends follow me for them, so the played hero's platoon does not call them back by itself
	 *  (TickPlatoonLeads, MakeLeader's rally) until follow me is given them again (OrderFollow). */
	TSet<TWeakObjectPtr<AVLKing>> OrderedApart;
	EVLFormation LooseFormation = EVLFormation::Smart;
	TArray<FTower> Towers;
	TArray<FMarker> Markers;
};

namespace VLFormation
{
	/** The main game's SRFormation::ComputeSlots: a destination slot for every unit, in the same order as Units.
	 *  Leader (one of Units, or null): it takes the front-middle slot of its ranks (melee or archers), the formation's
	 *  anchor (not for Loose; in Smart the heroes lead instead). Facing (when not zero): the way the formation faces;
	 *  else the way from the group to Destination (on a short shuffle, the way the group faces). */
	void ComputeSlots(const TArray<AVLKing*>& Units, const FVector2D& Destination, TArray<FVector2D>& OutSlots, EVLFormation Shape, const AVLKing* Leader = nullptr,
		const FVector2D& Facing = FVector2D::ZeroVector);
	/** The way ComputeSlots turns a formation of Units at Destination (Facing, else toward Destination, else the way
	 *  they face), as a unit vector. */
	FVector2D FacingOf(const TArray<AVLKing*>& Units, const FVector2D& Destination, const FVector2D& Facing = FVector2D::ZeroVector);
}
