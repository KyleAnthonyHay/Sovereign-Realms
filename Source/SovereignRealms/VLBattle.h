#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "VLBattle.generated.h"

class AVLKing;
class AVLTroop;
class USoundBase;
class USoundAttenuation;
struct FVLCommander;
struct FVLMatchLog;
enum class EVLUnitKind : uint8;         // VLKing.h

/** A list of units on the stack (most queries return a handful; the whole army spills to the heap). */
using FVLUnits = TArray<AVLKing*, TInlineAllocator<64>>;

/** B: how long the paths the optimisation pass changed take (a test aid). `vl.Opt.Timing` starts the clocks; each
 *  further call logs the milliseconds a frame since the last and starts again. Off until first asked: no cost.
 *  Each scope is also an Unreal Insights CPU event (VL_<slot>: seen when the game runs with -trace=cpu, or after
 *  `trace.start cpu`; nothing is spent while the CPU channel is off) and a CSV profiler timing stat in category VL
 *  (the columns VL/<slot> of every `csvprofile` capture, Tools/perf_game.py's included; off with `csvcategory VL`). */
CSV_DECLARE_CATEGORY_MODULE_EXTERN(SOVEREIGNREALMS_API, VL);
struct SOVEREIGNREALMS_API FVLOptTiming
{
	enum { Steer, BattleTick, AutoCombat, Arrows, HudWorld, Shuffle, Ambience, Minimap, Num };
	static bool bOn;
	static double Seconds[Num];
	static int32 Calls[Num];
	static const ANSICHAR* const TraceNames[Num];      // "VL_Steer", ...
	static const ANSICHAR* const CsvNames[Num];        // "Steer", ...
	struct FScope
	{
		const int32 Slot;
		const double Start;
#if CPUPROFILERTRACE_ENABLED
		FCpuProfilerTrace::FDynamicEventScope Trace;
#endif
#if CSV_PROFILER
		FScopedCsvStat Csv;
#endif
		explicit FScope(int32 InSlot) : Slot(InSlot), Start(bOn ? FPlatformTime::Seconds() : 0.0)
#if CPUPROFILERTRACE_ENABLED
			, Trace(TraceNames[InSlot], true)
#endif
#if CSV_PROFILER
			, Csv(CsvNames[InSlot], CSV_CATEGORY_INDEX(VL))
#endif
		{}
		~FScope() { if (Start != 0.0) { Seconds[Slot] += FPlatformTime::Seconds() - Start; ++Calls[Slot]; } }
	};
};

/** What a building is for (its tag Name:<kind>). The main game's ESRBuildingType, as far as this game has them. */
UENUM()
enum class EVLBuilding : uint8
{
	None,       // not a building of the game (a bridge, a dock, a banner)
	Castle,     // the kingdom's seat: it falls, the kingdom falls; houses troops; archers on its walls
	Barracks,   // trains swordsmen
	Range,      // the archery range: trains archers
	Farm,       // grain (food) and housing
	Mine,       // the gold mine: gold
	Tower,      // the watch tower: shoots on its own, and archers can man its lookout
	Granary,    // holds food on top of the castle's stores
	Treasury,   // holds gold on top of the castle's stores
	Hall,       // the town hall: no work of its own, but it can be burned
	Workshop,   // the siege workshop: builds catapults (last, so the numbers before it keep their meaning)
	CatapultTower   // the catapult tower: a stone tower whose engine throws burning shot by itself (added last, as the workshop was)
};

enum class EVLRes : uint8 { Gold, Food };

struct FVLCost
{
	int32 Gold = 0;
	int32 Food = 0;
};

/**
 * The rules and numbers of the main game (USRFeelSettings defaults, Docs/GAMEPLAY.md), carried over. Per-hit damage
 * is scaled so that damage per second is the main game's: the voxel troops keep their own (approved) rhythm, a swing
 * every 1.25 s and an arrow every 2.4 s on orders, where the main game had 1.15 s and 1.5 s.
 */
namespace VLRules
{
	struct FTroop
	{
		float Health = 100.f;
		float Damage = 10.f;          // per swing (split over its blows) or per arrow
		float BuildingScale = 1.f;    // x damage against buildings
		float Acquire = 1300.f;       // cm: what it notices and goes for
		int32 Pop = 1;                // housing it takes
		FVLCost Cost;
		float TrainSeconds = 9.f;
		float Sight = 1300.f;         // cm: how far it sees (the selection's sight ring; fog of war, when there is one)
		float Notice = 1.f;           // foes notice it at this share of the distance they would notice anyone else (the Spy)
		float WalkSpeed = 0.f;        // cm/s on the march and at a run; 0 = the figure's own (420 / 760)
		float RunSpeed = 0.f;
	};
	/** "Swordsman", "Archer", "Spy", "King". */
	const FTroop& Troop(const FString& Kind);
	/** The same by number (AVLKing::KindId; AVLKing::KindRules has it cached per unit). */
	const FTroop& Troop(EVLUnitKind Kind);
	EVLUnitKind KindOf(const FString& Kind);
	/** A building's hit box (UVLBattle::BuildingOnPath, BuildingAt, the sword's reach): its mesh's box grown this much
	 *  round the sides and the top (cm), so a blade at its walls or an arrow at its eaves counts. */
	constexpr float BuildingHitPad = 80.f;
	/** The same for blades (the sword's reach and the swordsmen's closing in, UVLSwordsmanCombat::DistanceTo, AVLKing::HitDummies):
	 *  wider, so troops crowding a building's walls, porches and props all reach it (was BuildingHitPad, 80, until 2026-11-23). */
	constexpr float MeleeBuildingPad = 220.f;
	/** A foe's ship (AVLTroopShip::IsAfloat) is in a blade's reach when its hull's side is this close to the swordsman
	 *  on the ground plane (cm), and he is within MeleeShipRise of its waterline in height: a ship landed or docked at
	 *  the shore; one out on the water is beyond any blade (FindFoeIn, AVLKing's blow, UVLSwordsmanCombat). */
	constexpr float MeleeShipReach = 320.f;
	constexpr float MeleeShipRise = 450.f;
	/** THE ECONOMY (the owner 2026-12-01): every price 25% dearer ("roughly 20 to 30% more expensive": buildings,
	 *  their levels, the castle's, troops, Builders, the Spy, the catapult, Jonathan; rounded to 5), and every BUILDING
	 *  time twice as long (sites and levels raised, the castle's too; troops' training unchanged). The tables keep the
	 *  numbers of before; VLBuild::Specs and VLRules::Level apply these. */
	constexpr float PriceScale = 1.25f;
	constexpr float BuildTimeScale = 2.f;
	inline int32 Priced(int32 Price) { return Price <= 0 ? Price : FMath::RoundToInt(Price * PriceScale / 5.f) * 5; }
	/** A fingerprint of the economy (every price, time, housing and store: VLBuild::Specs, the levels, the troops,
	 *  Jonathan, the ships, the repairs; VLPrices.cpp). Part of VLNet::Version(), so a game whose prices differ cannot
	 *  join: the joining game's interface draws its own prices while the host charges its (the owner 2026-12-01: a
	 *  build from before the +25% joined one from after it, and its cards showed the old prices). */
	uint32 EconomyFingerprint();
	/** The king heals when nothing has hurt him for this long (s), this much of his most health a second (both kings;
	 *  Jonathan too, the owner 2026-12-01). */
	constexpr float KingRestDelay = 8.f;
	constexpr float KingRestRate = 0.04f;

	/** One level of a building (index 0 = level 1). Fields a kind does not use stay 0. */
	struct FLevel
	{
		FVLCost Cost;                 // to raise it to this level (level 1: none)
		float Seconds = 0.f;          // how long the raising takes
		float Health = 1000.f;
		int32 Housing = 0;            // troops it houses
		int32 Ceiling = 0;            // the castle: the most troops the kingdom may field
		int32 Storage = 0;            // the castle: gold and food it holds (each); a granary / treasury: its own resource
		int32 Yield = 0;              // a farm's food / a mine's gold per payout
		FVLCost Income;               // the castle: the gold and the food it brings in itself per payout
		int32 Archers = 0;            // defence: shots per volley
		float Damage = 0.f;
		float Interval = 0.f;
		float Range = 0.f;            // cm from its walls
		float TrainSpeed = 1.f;       // barracks / range
		int32 CastleLevel = 0;        // storehouses: the castle level this level needs
	};
	int32 NumLevels(EVLBuilding Kind);
	const FLevel& Level(EVLBuilding Kind, int32 Level);      // Level is 1-based
	const TCHAR* Name(EVLBuilding Kind);
	EVLBuilding KindFromName(const FString& Name);

	// (a side starts with no farm now: the gold for a farm, a barracks and a range with a little over, and food for
	// three troops while the first harvests come in. They were 320 / 200 when the maps placed farms.)
	constexpr int32 StartGold = 400;
	constexpr int32 StartFood = 300;
	constexpr float PayoutInterval = 6.f;       // farms, mines and the castle
	constexpr int32 StartSwordsmen = 5;          // each side, when a match starts on a map with both castles (3 + 2 until the 200 cap, 2026-11-29)
	constexpr int32 StartArchers = 3;
	constexpr int32 RecruitBatch = 5;            // Shift + Train
	constexpr int32 RecruitBatchLarge = 10;      // Ctrl / Cmd / Alt + Train
	/** King David rises again at his castle this long after he falls (s). 100: five times the 20 s it was (the owner's
	 *  call, 2026-11-22: "hero cool down should be 5 times"). His only cooldown: he has no ability on a timer. */
	constexpr float KingRespawnSeconds = 100.f;
	constexpr float CorpseSeconds = 2.4f;
	/** A watch tower's own archers (the owner's call, 2026-11-22): 2 on the lookout at level 1, one more for each
	 *  level it is raised (3, 4); free (no housing, no army count). One that falls is replaced TowerGuardRestock
	 *  seconds later, one at a time. They shoot as far as the tower itself does (its level's reach, from its walls),
	 *  so its reach is as the enemy commander reckons it. */
	inline int32 TowerGuards(int32 Level) { return FMath::Clamp(Level, 1, 3); }
	constexpr float TowerGuardRestock = 40.f;
	/** (DefensiveLeash, a fixed 20 m, is gone: the owner, 2026-11-30, a Guard (defensive) troop pursues within a radius
	 *  equal to its own view distance from its anchor, its post: UVLBattle::GuardRadius, UVLBattle::IsInPermittedArea.) */
	/** An aggressive unit lets go of a chase at this many times its reach (unless it is being struck). */
	constexpr float ChaseLetGo = 1.5f;
	/** An aggressive unit on a fight of its own goes no further than this from where it took it up (cm), then walks
	 *  back there, as it does after letting a chase go (one on an attack-move, following, guarding or on a chain of
	 *  orders is brought back by that order instead). With the longer reach a troop would otherwise run down one foe
	 *  after another into the enemy's base. */
	constexpr float AggressiveLeash = 5000.f;
	/** HOLD GROUND for a blade (the owner, 2026-12-09: "non-range troops ... move to half of their view range"): its
	 *  area round its post is this share of a Guard's (UVLBattle::GuardRadius): 17.3 m a swordsman. A unit that shoots
	 *  holding its ground stays put (AVLKing::IsHolding). */
	constexpr float HoldGuardShare = 0.5f;
	/** THE RESPONSE RADIUS (the owner, 2026-11-30: "use a response radius for helping attacked allies"; was HelpRadius,
	 *  12 m, until then). Friends within this of an ally that is PERSONALLY attacked (struck in the last 1.5 s; not one
	 *  that is itself only helping: helpers never call more helpers, so no wave spreads) come to its help, platoon or
	 *  not: idle ones, ones on a plain move of loose units (they walk on after) and ones on an attack order on a building
	 *  (they go back to the building after). They are spread over the attackers (VLRules::AssignSlack's counts), and
	 *  each keeps its own stance (Guard: inside its guard area; Hold: a unit that shoots, only what is already in its
	 *  weapon's reach, a blade inside half a guard area),
	 *  the attacker within what it notices and reachable, and its guard limits. Never: a swordsman already fighting a
	 *  troop, a unit walking back to its post, a member of a group moving in formation. 14 m: a little more than the
	 *  width of a Line of ten (about 12 m), so a block answers as one, and well short of the 40 m at which troops notice
	 *  foes (cm). Buildings use it too: troops of its side within this of a building that is struck come to its defence. */
	constexpr float ResponseRadius = 1400.f;
	/** SELF-DEFENCE outside its permitted area (2026-12-10; UVLBattle::TickAutoCombat's CloseThreat, vl.Troop.SelfDefence):
	 *  a troop answers a foe's troop that struck it from close by wherever its area ends (it never stands, or walks
	 *  home, while it is cut down). Close: a blade struck by a blade, within ResponseRadius; a bow, within her reach; a
	 *  blade struck by a shooter, only within this (cm): one he reaches in a stride. A shooter further off who backs away
	 *  as she shoots is not followed. */
	constexpr float SelfDefenceBowClose = 500.f;
	/** AUTOMATIC TARGETS ARE SPREAD (the owner, 2026-11-30): a unit picking a foe of its own takes, among the foes within
	 *  its acquire range, the one with the fewest of its side already on it, the nearest among equals; but each one
	 *  already on a foe counts as this much more distance (cm). So a foe nearer by more than this wins over one with a
	 *  friend fewer on him, and nobody runs far just to even the count: ten on ten in two lines take one each, ten on
	 *  three split four / three / three, and a foe at one's elbow is kept over a free one more than 7 m further. A foe
	 *  attacking the unit itself or a friend within ResponseRadius counts as one friend fewer (help the one attacked).
	 *  Every kind the same (no priorities by class); an order to attack a foe (focus fire) is never second-guessed. */
	constexpr float AssignSlack = 700.f;
	/** An idle unit with no foe in its reach goes for the foe of a friend fighting within its reach, if that foe is
	 *  no more than this beyond its reach (cm). */
	constexpr float AssistExtra = 1000.f;
	/** A platoon keeps together (UVLBattle::TickCohesion; the owner's call, 2026-11-22). An aggressive member
	 *  standing idle further than CohesionLeash from the nearest member of its platoon that is in a fight runs there
	 *  and joins in, no further than AggressiveLeash from where it stood; with no fight on, one further than
	 *  RegroupLeash from the platoon's body walks back to it. The body: the member with the most of the others within
	 *  CohesionBody of it. See the README (Standing orders > Platoons keep together) for who is left alone. */
	constexpr float CohesionLeash = 2000.f;
	constexpr float RegroupLeash = 3000.f;
	constexpr float CohesionBody = 1500.f;
	constexpr float EndScreenDelay = 1.6f;
	// the Spy (the main game's Scout: ScoutCastleLevel, MaxScouts, ScoutCooldown)
	constexpr int32 SpyCastleLevel = 3;          // the castle level a kingdom needs before it can train its Spy
	constexpr int32 MaxSpies = 1;                // alive and in training
	constexpr float SpyCooldown = 300.f;         // seconds between two, from the moment the last was queued and paid for
	// its weak bow (UVLArcherCombat, as Jonathan's; AVLTroop::BeginPlay): an archer's bow, clearly weaker. 18 an arrow
	// (the archer's 40) every 3.4 s on orders (her 2.4): 5.3 damage a second against her 16.7, a third; it shoots from
	// 22 m (her 31.2 m), 38 m from a lookout (her 54.6 m), and its arrows are slower (5200 cm/s, her 6210). A scout's
	// sidearm: it still picks no fights of its own (no acquire range), but answers when struck and shoots on orders.
	constexpr float SpyArrowDamage = 18.f;
	constexpr float SpyShotInterval = 3.4f;
	constexpr float SpyBowRange = 2200.f;
	constexpr float SpyTowerRange = 3800.f;
	constexpr float SpyArrowSpeed = 5200.f;
	// played, its draw is held on the left button (UVLArcherCombat::bChargedDraw, the owner 2026-12-08): let go at full
	// draw or tapped (the draw finished for it), a full arrow as above; let go while the string comes back, at once and
	// this share (at the string's start) .. 1 (at full draw) of the damage and the speed: 7.2 .. 18, 2080 .. 5200 cm/s
	constexpr float SpyMinCharge = 0.4f;
	// JONATHAN, the archer prince: the second hero (unit kind "Jonathan": an AVLTroop with the played archer's bow).
	// He is not there at the start: he is UNLOCKED when the castle reaches JonathanCastleLevel and then BOUGHT from the
	// hero list (UVLBattle::BuyJonathan; the owner's call, 2026-11-24): JonathanCost, no training time, he steps out
	// of the castle's door at once, taking no housing. He comes back there JonathanRespawnSeconds after he falls,
	// without paying again (while the castle stands at that level). The enemy's (vl.Jonathan.Enemy 1) still comes
	// free at that level, as before. His own numbers, next to the archer troop's bow and King David's legs (the owner's call,
	// 2026-11-23: "his bow should take longer to draw and arrows go faster. his run speed should be faster too and
	// his jump higher"); the archers and the king keep theirs. AVLTroop::BeginPlay puts them on him.
	constexpr int32 JonathanCastleLevel = 3;
	// his price: more than the castle's raise to level 4 (850 gold + 300 food) and well over the raise to 3 that
	// unlocks him (550 + 150); it fits the level-3 castle's stores (1500 each) without a treasury or a granary
	constexpr int32 JonathanGold = 1125;           // (900 / 400 until 2026-12-01: x PriceScale)
	constexpr int32 JonathanFood = 500;
	constexpr float JonathanRespawnSeconds = KingRespawnSeconds;
	// (2026-11-29, the owner: "a bit quicker draw and release, and about twice the damage": his draw 0.62 > 0.50 s, his
	// reach and nock 0.26 > 0.22 s each, the loose 0.24 > 0.18 s, on orders a shot every 3.0 > 2.6 s; his arrow 60 > 120; 2026-12-01, the owner: +40%, 120 > 168)
	constexpr float JonathanDrawSeconds = 0.50f;     // the draw itself (the archer: 0.34). Button down to fully drawn: 0.94 s against her 0.86 (was 1.14)
	constexpr float JonathanReachSeconds = 0.22f;    // to the quiver, and the nock (the archer: 0.26 each)
	constexpr float JonathanLooseSeconds = 0.18f;    // the release (the archer: 0.24)
	constexpr float JonathanArrowSpeed = 11000.f;    // cm/s (the archer: 6210; +77%; was 8280 until 2026-11-23). Aim and arcs are solved with the bow's own speed
	constexpr float JonathanShotInterval = 2.6f;     // on orders, seconds from shot to shot (the archer: 2.4; was 3.0)
	constexpr float JonathanWalkSpeed = 520.f;       // cm/s (King David: 420; +24%)
	constexpr float JonathanRunSpeed = 1000.f;       // cm/s (King David: 760; +32%)
	// JUMPS (the owner 2026-12-01: "too much": back to the regular height of before 2026-11-30, 0.93 m (540 cm/s), plus 20%
	// for every troop, archers too; the two heroes a little more, plus 30%; the catapult none). A jump's height is v^2 / 2g
	// with g = 980 x GravityScale 1.6 = 1568 cm/s^2 (AVLKing, no world override), so the speed goes up by the square root.
	constexpr float TroopJumpZ = 592.f;              // cm/s: swordsman, spy, builder, any other kind: 540 x sqrt(1.2), 1.12 m (661 / 1.39 m on 2026-11-30)
	constexpr float ArcherJumpZ = TroopJumpZ;        // cm/s: the regular archer, as the other troops (935 / 2.79 m on 2026-11-30)
	constexpr float HeroJumpZ = 616.f;               // cm/s: King David and Jonathan: 540 x sqrt(1.3), 1.21 m (1048 / 3.50 m on 2026-11-30)
	constexpr float JonathanJumpZ = HeroJumpZ;
	// THE CASTLE'S CORNERS (the owner's call, 2026-11-23; VLCastleCorners.cpp). The castle's archers (its level's Archers:
	// 1, 2, 2, 3, 3, 4, 4) stand one to a corner turret, the front two first, then the back two: four at most. Each
	// manned corner has a hit box round its turret and health of its own (CornerHealthShare of the castle's at its
	// level); a blow or an arrow that lands in a manned, standing corner hurts that corner and not the castle. A corner
	// brought to 0 loses its archer (no more shots from it) until a Builder has mended it whole, which is paid for in
	// gold, up front: CornerRepairGoldPerHp a point of health it lacks (at least CornerRepairMinGold). Builders at the
	// castle then mend the paid corners at VLBuild::RepairPerSecond each, a second.
	constexpr int32 MaxCorners = 4;
	constexpr float CornerHealthShare = 0.12f;      // 1008 at level 1, 1512 at level 3, 2520 at level 7
	constexpr float CornerRepairGoldPerHp = 0.1f;   // a corner knocked out at level 3: 155 gold
	constexpr int32 CornerRepairMinGold = 10;
	/** The castle's manned corners at a level (its archers, at most four). */
	int32 CastleCorners(int32 Level);
	// THE CATAPULT (unit kind "Catapult", built at the Siege Workshop; VLCatapult.*; the owner's brief, 2026-11-29: area
	// damage, a glass cannon, strong against buildings, slow, dear, a long reach with a least distance, a slow reload,
	// no aim at what moves). Its troop numbers are VLRules::Troop(EVLUnitKind::Catapult); these are its stone's:
	// it throws from 12 m to 50 m (an archer shoots 31 m; a watch tower 43 / 49 / 54 m by its level, so a catapult
	// outreaches the first two levels and a tower raised to the third answers it), one stone every 8.9 s (0.9 s to
	// winch the arm down, 8 s to reload). The stone comes down 1.8 .. 3.2 s later where its mark STOOD when the arm let
	// go, up to 1.6 m off, and hurts every unit within 3.75 m: in full within 1.5 m, falling to 35% at the rim; its own
	// side's troops take half of that (never its own buildings). A foe's building it lands in or within 1.5 m of takes
	// the stone in full, times the catapult's BuildingScale.
	constexpr float CatapultRange = 5000.f;
	constexpr float CatapultMinRange = 1200.f;
	constexpr float CatapultReload = 8.f;
	constexpr float CatapultWindUp = 0.9f;
	constexpr float CatapultSplash = 375.f;
	constexpr float CatapultCore = 150.f;
	constexpr float CatapultEdgeShare = 0.35f;
	constexpr float CatapultFriendlyShare = 0.f;       // the owner (2026-11-29): no friendly fire
	constexpr float CatapultBuildingReach = 150.f;
	constexpr float CatapultScatter = 160.f;
	/** The castle level a kingdom needs before it can lay a Siege Workshop. */
	constexpr int32 WorkshopCastleLevel = 4;         // the owner (2026-11-29): castle level 4
	/** The castle level at which a kingdom can make catapults: its Siege Workshop's (the engine itself asks nothing more). */
	constexpr int32 CatapultCastleLevel = WorkshopCastleLevel;
	/** The castle level a kingdom needs before it can raise a Catapult Tower: the one where catapults are made (the
	 *  owner, 2026-12-11: "That should only be able to be built at the same level that catapults are made"). One rule,
	 *  so the two stay in step. */
	constexpr int32 CatTowerCastleLevel = CatapultCastleLevel;
	// THE CATAPULT TOWER (EVLBuilding::CatapultTower, SM_CatapultTower; the owner's picture of 2026-12-09): a round stone
	// tower with a torsion catapult and its crewman on the deck. Builders raise it (Defence tab)
	// (no Siege Workshop needed since 2026-12-09, but a castle at CatTowerCastleLevel since 2026-12-11); at most CatTowerLimit of them. Its engine throws by itself, the host's game deciding:
	// burning shot at foes between CatTowerMinRange and CatTowerRange of its middle (a watch tower reaches 43 / 49 / 54 m
	// from its walls, the catapult 50 m from where it stands), one every CatTowerReload + CatTowerWindUp seconds. The shot's
	// damage is the catapult's (VLRules::Troop(Catapult).Damage, 150), its blast its own (CatTowerSplash, below),
	// CatTowerBuildingScale against a foe's building; it never hurts its own side. It picks where
	// the most foes stand together, then a foe's ship, then a foe's building, then a lone troop (UVLCatapultCombat::
	// FindTowerMark). One level. Its numbers as a building are VLRules::Level(CatapultTower, 1).
	constexpr float CatTowerRange = 6000.f;          // cm from the tower's middle (its engine): some 55 m from its walls
	constexpr float CatTowerMinRange = 1500.f;       // ... nothing nearer than this (some 10 m from its walls)
	constexpr float CatTowerReload = 9.f;            // from the throw to the arm at rest again, a boulder burning in the bucket
	constexpr float CatTowerWindUp = 2.f;            // the arm wound down from its rest to its catch, then let go: a shot every 11 s
	// ITS OWN ENGINE AND ITS BOULDER (the owner, 2026-12-09: "its own integrated catapult", "the ball ... much bigger"):
	// UVLTowerCatapult (VLCatapultTower.*). The boulder is CatTowerBig times a catapult's shot across (its mesh, its
	// fire, its trail, its fireball and its light), and its blast is as much wider: every foe within CatTowerSplash
	// (6 m; the catapult's 3.75), in full within CatTowerCore (2.4 m; 1.5), 35% at the rim, a foe's building within
	// CatTowerBuildingReach. The damage at its middle stays the catapult's 150: one foe alone takes 150 every 11 s
	// (13.6 a second, as before the boulder grew); a block of troops loses far more of itself to each one.
	constexpr float CatTowerBig = 3.0f;              // (2.2 until 2026-12-10: the boulder grew from 0.95 m to 1.33 m across, "the ball should be a little bigger")
	constexpr float CatTowerSplash = 600.f;
	constexpr float CatTowerCore = 240.f;
	constexpr float CatTowerBuildingReach = 240.f;
	constexpr float CatTowerBuildingScale = 2.f;
	constexpr float CatTowerDeck = 750.f;            // the deck's height over the tower's foot, cm (Tools/blender/assets/catapult_tower.py: Z_DECK)
	constexpr int32 CatTowerLimit = 2;               // a side's catapult towers, raised in the match
}

/** A building of the game, as the battle keeps it. */
struct FVLBuildingState
{
	TWeakObjectPtr<AActor> Actor;
	EVLBuilding Kind = EVLBuilding::None;
	int32 Team = 0;                     // 0 the player, 1 the enemy, -1 neutral (never hurt)
	FString Name;
	float Health = 1000.f;
	float MaxHealth = 1000.f;
	int32 Level = 1;
	float UpgradeLeft = -1.f;           // seconds until the next level is done; < 0 none under way
	float UpgradeTotal = 0.f;
	float Payout = 0.f;                 // a farm's / mine's clock
	float Defence = 0.f;                // a tower's / the castle's clock
	// a catapult tower's engine, as the host's game has it (UVLCatapultCombat::TickTower writes them, the joining
	// game's engine follows them): the shots' count and its phase (as AVLKing::NetBow for a catapult), and its mark
	uint8 EngineNet = 2;
	FVector EngineAim = FVector::ZeroVector;
	bool bDestroyed = false;
	float Collapse = -1.f;              // seconds into its collapse
	FVector Rest = FVector::ZeroVector;
	double LastHit = -100.0;
	double LastAlert = -100.0;
	// training (barracks, range)
	TArray<FString> Queue;
	float TrainClock = 0.f;
	int32 Trained = 0;
	int32 NetId = 0;                    // multiplayer: its number in this match, the same in both games (VLNet.h)
	int32 FeedPlatoon = INDEX_NONE;     // its recruits join this platoon (the main game's "Joins" row)
	bool bHasRally = false;
	FVector Rally = FVector::ZeroVector;
	// construction (UVLConstruction, VLConstruction.*): a site rises only while Builders work at its walls
	float Build = 1.f;                  // 0..1; below 1 it is a site: no work, no housing, no shots, no upgrades
	int32 BuildersAt = 0;               // Builders at its walls now (counted each frame while it needs work)
	bool bRepairing = false;            // Builders are mending it: out of action until they finish
	bool bRuntime = false;              // raised in the match (not the level's own): counts against the build limits
	FVLCost Paid;                       // what it cost to lay (refunds)
	FString Mesh;                       // the mesh it was raised with (a farm's variant)
	TArray<TWeakObjectPtr<AVLKing>> Yard;   // a barracks' / range's yard: who waits at each of its places
	// a watch tower's own archers (UVLBattle::TickTowerGuards): on its lookout, VLRules::TowerGuards(level) of them
	TArray<TWeakObjectPtr<AVLKing>> Guards;
	int32 GuardLevel = 0;               // the level they were last filled up for (0: never)
	float GuardRestock = 0.f;           // seconds until a fallen one is replaced
	// the castle's corner turrets (VLRules::MaxCorners; VLCastleCorners.cpp): 0 front left, 1 front right, 2 back left,
	// 3 back right. Only the first VLRules::CastleCorners(level) are manned. (Saved games: CornerHealth, bCornerDown,
	// bCornerRepair, CornerLevel.)
	float CornerHealth[4] = { 0.f, 0.f, 0.f, 0.f };
	bool bCornerDown[4] = { false, false, false, false };       // brought to 0: no archer until it is mended whole
	bool bCornerRepair[4] = { false, false, false, false };     // its repair is paid for: Builders at the castle mend it
	int32 CornerLevel = 0;              // the level the corners were last made whole for (0: never)
	double CornerHit[4] = { -100.0, -100.0, -100.0, -100.0 };
	float CornerYaw[4] = { 0.f, 0.f, 0.f, 0.f };               // where each corner's archer faces (world yaw)
	TWeakObjectPtr<USceneComponent> CornerFigure[4];            // the archer standing on it (the archer troop's parts, at rest)
	/** A paid corner repair is waiting for Builders (UVLConstruction counts it as work: NeedsWork). */
	bool NeedsCornerWork() const { return bCornerRepair[0] || bCornerRepair[1] || bCornerRepair[2] || bCornerRepair[3]; }

	// ATTACK GROUND (the owner, 2026-12-10: "left-clicking a building and then right-clicking somewhere will cause it to
	// shoot at that area"): a watch tower, the castle or a catapult tower told to shoot at a point (UVLBattle::
	// OrderBuildingFire, the host's word; replicated: FVLNetBuilding Flags 128 and ForceAim). It shoots there, and only
	// there, until another order (S or a right click on the building itself lets it go), or until ForceOn falls: a
	// foe's building the point is on or a foe's unit it was told to shoot (ForceAim follows it; out of reach it shoots by
	// itself meanwhile). No friendly fire (the owner, 2026-12-11): its shots never hurt its own side, and a mark of its
	// own is refused. In a normal match the player's own (UVLBattle::Commands), online the joining player's too. Not
	// saved with the game.
	bool bForceAim = false;
	FVector ForceAim = FVector::ZeroVector;
	TWeakObjectPtr<AActor> ForceOn;

	bool IsAlive() const { return !bDestroyed && Actor.IsValid(); }
	bool IsSite() const { return Build < 1.f; }
	/** Standing, built, and not under repair: it works (trains, pays, shoots, houses). */
	bool IsWorking() const { return IsAlive() && !IsSite() && !bRepairing; }
	bool Trains() const { return Kind == EVLBuilding::Barracks || Kind == EVLBuilding::Range || Kind == EVLBuilding::Castle || Kind == EVLBuilding::Workshop; }   // (the castle: the Spy and the Builders; the workshop: catapults)
};

struct FVLKingdom
{
	int32 Gold = 0;
	int32 Food = 0;
	float Flash[2] = { 0.f, 0.f };      // a refused purchase: the counter flashes red (gold, food)
	float Pulse[2] = { 0.f, 0.f };      // income landed
	int32 Recruited = 0;
	int32 Lost = 0;
	int32 Killed = 0;
	int32 BuildingsLost = 0;
	bool bHasCastle = false;
	// the match's books (the balance log, VLMatchLog.*): by EVLUnitKind; by EVLRes
	int32 RecruitedKind[6] = { 0, 0, 0, 0, 0, 0 };
	int32 LostKind[6] = { 0, 0, 0, 0, 0, 0 };
	int32 Earned[2] = { 0, 0 };         // income that came in (farms, mines)
	int32 Wasted[2] = { 0, 0 };         // income lost for want of storage
	int32 Spent[2] = { 0, 0 };          // paid out (buildings, troops, levels; refunds not taken off)
	// what its side dealt, by who dealt it (VLRules::StrikerClass: 0 King, 1 Swordsman, 2 Archer, 3 Spy, 4 Builder,
	// 5 another unit, 6 a tower's own archer, 7 a building's shot): damage to units, to buildings, and kills
	float DamageBy[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	float BuildingDamageBy[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	int32 KillsBy[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
};

UENUM()
enum class EVLMatch : uint8
{
	Idle,       // the main menu is up (or nothing has started): no economy, no commander
	Playing,
	Ended
};

/** Dev mode's control switch (the owner, 2026-12-09; UVLDevTools::SetControl: F7, the dev panel, vl.Dev.Control): which
 *  side the interface commands. Player everywhere but a single-player Test World. */
enum class EVLControl : uint8
{
	Player,     // as ever: the player's side
	Enemy,      // the enemy's kingdom, played as if it were the player's (its resources, build menu, units)
	Both        // either side's: each unit and building to its own side, the interface showing the selection's side
};

UENUM()
enum class EVLAlert : uint8
{
	Info,
	Attack,
	Lost,
	Good
};

struct FVLAlert
{
	FString Text;
	EVLAlert Kind = EVLAlert::Info;
	FVector At = FVector::ZeroVector;
	bool bHasAt = false;
	double Time = 0.0;
};

struct FVLPopup
{
	FVector At = FVector::ZeroVector;
	FString Text;
	int32 Amount = 0;                   // what came in (the HUD draws "+14" and the resource's icon)
	bool bGold = false;
	FLinearColor Colour = FLinearColor::White;
	double Time = 0.0;
};

USTRUCT()
struct FVLSoundSet
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Sounds;
	int32 Last = -1;
	double LastTime = -100.0;
};

/**
 * The battle: the main game's USRBattleSubsystem, USREconomySubsystem and USRGameFlowSubsystem, reimplemented on this
 * project's units (AVLKing, AVLTroop) and the level's tagged buildings.
 *
 *   teams      every unit has AVLKing::Team; a building has its tag Team:0 (the player), Team:1 (the enemy) or
 *              Team:Neutral; a game building without one is the player's (the sandboxes)
 *   health     units carry their own (AVLKing); buildings' is kept here (their kind and level). Damage goes through
 *              Damage(): it never hurts a friend, scales a troop's blows against buildings, wakes the victim and
 *              its friends nearby, raises the alerts, and kills / collapses
 *   economy    each kingdom's gold and food: farms and mines pay every 6 s, the castle's stores (and a granary's or
 *              treasury's) cap them; housing from the castle and the farms, capped at the castle's troop ceiling
 *   training   the barracks and the range: each recruit is paid for and housed when queued (no queue limit), trained
 *              in its time (faster at higher levels), and walks to the building's rally point (or joins its platoon)
 *   upgrades   the castle (7 levels), towers, farms, mines, the barracks and range, storehouses (3 levels each)
 *   combat     idle troops go for any foe in their sight (troops before buildings) by their stance; one that is hit
 *              answers; units on an attack-move (the commander's) fight what they meet; towers and the castle shoot
 *   the match  starts from the New Game screen (or vl.StartMatch); the side whose castle falls loses; King David,
 *              if he falls, is carried back to his castle and rises there RespawnSeconds later
 * The enemy commander (VLEnemyAI.*) plays team 1 by the same rules.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLBattle : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLBattle* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLBattle, STATGROUP_Tickables); }

	// ---- teams
	static constexpr int32 Player = 0;
	static constexpr int32 Enemy = 1;
	static constexpr int32 Neutral = -1;
	/** A unit's team, a building's, or Neutral. */
	int32 TeamOf(const AActor* Actor) const;
	/** Can Team hurt it (a living unit or standing building of another side)? */
	bool IsHostile(const AActor* Actor, int32 Team) const;
	/** Is it Team's own (a living unit, standing building or ship of that side)? Attack ground refuses it as a mark:
	 *  no friendly fire (the owner, 2026-12-11). */
	bool IsFriendly(const AActor* Actor, int32 Team) const { return Team != Neutral && TeamOf(Actor) == Team && IsAlive(Actor); }
	bool IsAlive(const AActor* Actor) const;
	static FLinearColor TeamColour(int32 Team);
	static const TCHAR* TeamName(int32 Team);

	// ---- multiplayer (VLNet.h). In a single-player game: Mine() is Player, only Player is human, nothing is sent.
	/** The side this game's own player commands: Player (0) everywhere but in the joining player's game, where it is
	 *  Enemy (1). What the interface, the selection, the fog and the alerts mean by "the player's". */
	static int32 Mine() { return LocalTeam; }
	/** The other side. */
	static int32 Foe() { return 1 - LocalTeam; }
	static int32 LocalTeam;
	/** A side a person plays (it gets alerts, refusals said aloud, the player's rules): the player's, in a multiplayer
	 *  match the joining player's too, and a side dev mode's control switch plays with its commander paused. */
	bool IsHuman(int32 Team) const { return Team == Player || (bNetHost && Team == Enemy) || IsDevAIPaused(Team); }

	// ---- dev mode's control switch (UVLDevTools::SetControl; a single-player Test World only, Player elsewhere).
	// Mine() stays this game's own side (the fog's colours, victory and defeat, the scores, the match log); what the
	// interface commands (the selection, the resources, the build menu, training, limits) goes by these.
	static EVLControl Control;
	static int32 ControlTeam;
	/** The controlled side's commander held (the dev panel's toggle; on by default under Enemy, off under Both). */
	static bool bDevAIPause;
	/** The side the interface acts for: Mine(), the enemy's under Enemy, under Both the side of what is selected. */
	static int32 Ctl() { return ControlTeam; }
	/** May the interface command a unit, building or ship of Team: Ctl()'s; under Both either side's. */
	static bool Commands(int32 Team) { return Control == EVLControl::Both ? (Team == Player || Team == Enemy) : Team == ControlTeam; }
	/** Does the fog of war show what Team sees: Mine()'s; under Enemy the enemy's, under Both both sides'. */
	static bool Sees(int32 Team) { return Control == EVLControl::Player ? Team == LocalTeam : Commands(Team); }
	/** Team is controlled through the switch (not Mine()) and its commander is held: this game's player gives its orders. */
	static bool IsDevAIPaused(int32 Team) { return bDevAIPause && Control != EVLControl::Player && Team != LocalTeam && Commands(Team); }
	/** Orders of Team are this game's own player's (their markers, alerts and refusals): Mine()'s, or a side under
	 *  the switch with its commander held. */
	static bool PlaysHere(int32 Team) { return Team == LocalTeam || IsDevAIPaused(Team); }
	/** Back to normal play (a new world, the dev tools out of reach). */
	static void ResetControl() { Control = EVLControl::Player; ControlTeam = LocalTeam; bDevAIPause = false; }
	/** The joining player's game: the battle's rules do not run here, its state arrives from the host (AVLGameState). */
	bool IsNetClient() const { return bNetClient; }
	bool IsNetHost() const { return bNetHost; }
	bool IsNetGame() const { return bNetClient || bNetHost; }
	/** A multiplayer match is over because a player left (the end screen says so instead of counting castles). */
	bool IsAbandoned() const { return bAbandoned; }
	/** The host: the other player has gone, the one left wins. */
	void EndAbandoned(int32 InWinner);
	/** An alert / a 2D sound / a payout number for the player of Team: this game's own, or sent to the joining player. */
	void PushAlertTo(int32 Team, const FString& Text, EVLAlert Kind = EVLAlert::Info, const FVector* At = nullptr);
	void Play2DTo(int32 Team, const TCHAR* Base, float Volume = 0.6f);
	/** A building's number in this match (the same in both games), and back. 0 / null: none. */
	int32 NetIdOf(const AActor* Building) const;
	AActor* NetBuilding(int32 Id) const;
	friend class AVLGameState;
	friend class UVLConstruction;       // (the joining game's copies of the buildings: UVLConstruction::NetApplyBuilding)

	// ---- the unit registry (vl.Opt.Registry 0: the old TActorIterator walks, for comparing)
	/** Every unit of the world, alive or fallen (as TActorIterator<AVLKing> gave them), in the order they came into
	 *  it. Kept by the world's actor-spawned / actor-destroyed delegates. For loops that only read; one that gives
	 *  orders, deals damage or spawns takes a copy (GetAllUnits). */
	const TArray<AVLKing*>& AllUnits() const;
	void GetAllUnits(FVLUnits& Out) const;
	/** Every unit that may be within Radius cm (on the ground plane) of At: all of those, and some a little further
	 *  (a spatial hash on UnitCell cm cells, rebuilt once a frame; the caller's own test decides). In registry order. */
	void UnitsNear(const FVector& At, float Radius, FVLUnits& Out) const;
	/** The same for a box on the ground plane (an arrow's stretch of flight). */
	void UnitsInBox(const FVector2D& Min, const FVector2D& Max, FVLUnits& Out, int32 NotOfTeam = MIN_int32) const;
	/** Rebuilds the hash now (the subsystems' ticks: every unit has moved since the actors' own). */
	void RefreshUnitHash() const;
	static bool UseRegistry();
	/** The level's actors tagged Selectable (never a unit) / Dummy / named as a gold mine, in the actor iterator's
	 *  order: cached, and read again when an actor is spawned or a building registered (and once a second). */
	const TArray<TWeakObjectPtr<AActor>>& Selectables() const;
	const TArray<TWeakObjectPtr<AActor>>& Dummies() const;
	const TArray<TWeakObjectPtr<AActor>>& MineActors() const;

	// ---- buildings
	FVLBuildingState* FindBuilding(const AActor* Actor);
	const FVLBuildingState* FindBuilding(const AActor* Actor) const;
	const TArray<FVLBuildingState>& GetBuildings() const { return Buildings; }
	TArray<FVLBuildingState>& GetBuildingsMutable() { return Buildings; }
	/** A team's castle while it stands. */
	AActor* GetCastle(int32 Team) const;
	int32 CountBuildings(EVLBuilding Kind, int32 Team) const;
	/** Registers an actor as a building (its tags read again): vl.SetTeam, test bases. */
	void RegisterBuilding(AActor* Actor);
	/** The closest point of a building's box (its mesh's bounds, turned with it) to a point, on the ground plane, and
	 *  how far that is (0 inside). For a unit or a dummy: its feet and the distance to them. */
	float DistanceTo(const AActor* Target, const FVector& From, FVector* OutPoint = nullptr) const;
	/** Where an arrow aimed at it should go (a unit's chest, a point on a building's wall facing From). */
	FVector AimPoint(const AActor* Target, const FVector& From) const;
	/** The first foe's building (not Team's, not neutral, standing) whose hit box (its mesh's box turned with it, grown by
	 *  VLRules::BuildingHitPad; a site's only as high as its walls) the stretch From..To enters, and how far along (0..1). */
	AActor* BuildingOnPath(const FVector& From, const FVector& To, int32 Team, float& OutT) const;
	/** A foe's building (as above) whose hit box holds P (grown by Extra more), else null. */
	AActor* BuildingAt(const FVector& P, int32 Team, float Extra = 0.f) const;
	/** Anyone's standing building, not a neutral one (what an attack-ground spot is on: a mark only if it is a foe's), else null. */
	AActor* AnyBuildingAt(const FVector& P, float Extra = 0.f) const;
	/** Its front door: where recruits appear (buildings face their local +Y) and its rally point by default. */
	void FrontOf(const AActor* Building, FVector& OutDoor, FVector& OutRally, FVector& OutFront) const;
	/**
	 * SPREAD ROUND A BUILDING (the owner, 2026-12-01: "where it's one building, they should also spread out across the
	 * surface area of that building"; VLSiegeSlots.cpp). Each side keeps places round every building it attacks: for
	 * blades, three rows along the footprint's edge (70, 170, 270 cm out: all within a blow's reach), 1.1 m apart; for
	 * bows, one row at Out cm from it. A unit gets the free place nearest it (the front row first: a crowd wraps round the
	 * walls before it stands two deep) and keeps it while it attacks that building; a place is free again once its holder
	 * falls or goes for something else. Places on no ground of the unit's own (water, a cliff, another building) are not
	 * given; one it could not get to (bNext) is passed over for a while and the next nearest given. False: no place (no
	 * grid, not a building): the caller's own way.
	 */
	bool SiegeSlot(const AVLKing* Unit, const AActor* Building, bool bRanged, float Out, bool bNext, FVector& OutPoint);
	/** The unit gives its places up (it attacks something else now). */
	void ReleaseSiegeSlot(const AVLKing* Unit);

	// ---- health and damage
	/** Amount from By (a unit, a building, or null) of team ByTeam. Returns the damage done. */
	float Damage(AActor* Target, float Amount, AActor* By, int32 ByTeam);
	/** The same, landing at a point (an arrow's, flying Dir): a castle's corner it lands in, or would fly on into within
	 *  7 m, takes it instead (VLCastleCorners.cpp). */
	float DamageAt(AActor* Target, float Amount, AActor* By, int32 ByTeam, const FVector& At, const FVector& Dir = FVector::ZeroVector);
	// ---- attack ground for a building (FVLBuildingState::bForceAim; the HUD's right click with it selected)
	/** Does it shoot (a watch tower, the castle, a catapult tower: finished, standing, not under repair)? */
	bool CanShootGround(const FVLBuildingState& B) const;
	/** Can it shoot at P from where it stands (its reach from its walls; a catapult tower: its band round its engine)? */
	bool GroundInReach(const FVLBuildingState& B, const FVector& P) const;
	/** The player's order: Building shoots at Ground (On: the foe's building the point is on, or a foe's unit to
	 *  follow; anything else is no mark: the ground), until another order. bClear: it stops and shoots by itself again.
	 *  The joining game sends it to the host, which checks the building is that player's and the point within its
	 *  reach. False (and an alert): not a building that shoots, or out of its reach. No friendly fire (the owner,
	 *  2026-12-11): its shots never hurt its own side (the input refuses a mark of its own: AVLKing::BuildingFireOn). */
	bool OrderBuildingFire(AActor* Building, const FVector& Ground, AActor* On = nullptr, bool bClear = false);
	/** The host: where a building told to attack ground shoots now (false: no such order, or its mark out of reach). A
	 *  mark that has fallen ends the order. */
	bool ForcedAim(FVLBuildingState& B, FVector& OutAim);
	// ---- the castle's corners (VLRules::MaxCorners; VLCastleCorners.cpp)
	/** A corner turret's point in the world: the middle of its footprint, Z cm above the ground (its lookout floor: 550). */
	FVector CornerPoint(const AActor* Castle, int32 Corner, float Z = 550.f) const;
	/** Manned, and not knocked out: its archer shoots, and it takes the hits that land on it. */
	bool IsCornerUp(const FVLBuildingState& B, int32 Corner) const;
	float CornerMaxHealth(const FVLBuildingState& B) const;
	/** The standing corner whose hit box (its turret, grown by Pad cm) holds P, or INDEX_NONE. */
	int32 CornerAt(const FVLBuildingState& B, const FVector& P, float Pad) const;
	/** The standing corner a blow lands on: the striker stands within Reach cm of its turret's footprint (on the ground). */
	int32 CornerNear(const FVLBuildingState& B, const FVector& P, float Reach) const;
	/** The standing corner an arrow at At flying Dir is in, or would fly on into within Ahead cm. */
	int32 CornerAlong(const FVLBuildingState& B, const FVector& At, const FVector& Dir, float Ahead) const;
	/** Gold to mend every damaged manned corner of the castle (not those already paid for); 0: none needs it. */
	int32 CornerRepairCost(const FVLBuildingState& B) const;
	/** Pays for it (refused, the player's: the gold counter flashes) and marks those corners for the Builders. */
	bool PayCornerRepair(AActor* Castle, bool bQuiet = false);
	/** The castle's standing corner nearest From (arrows at a castle go for its corners first), or INDEX_NONE. */
	int32 NearestUpCorner(const FVLBuildingState& B, const FVector& From) const;
	/** A unit's health reached 0 (AVLKing::ReceiveDamage). */
	void OnUnitKilled(AVLKing* Unit, AActor* By);

	// ---- economy
	int32 GetStock(int32 Team, EVLRes Res) const;
	void AddStock(int32 Team, EVLRes Res, int32 Amount, bool bIgnoreStorage = false);
	bool CanAfford(int32 Team, const FVLCost& Cost) const;
	/** Pays, or refuses (the player: the short counter flashes, an alert says why). */
	bool TrySpend(int32 Team, const FVLCost& Cost, bool bQuiet = false);
	/** This game's own player cannot pay Cost: the counter that falls short flashes and an alert says so (the interface's
	 *  "refused" before anything is asked of the battle). False if it can be paid: nothing is taken. */
	bool TrySpendSaid(const FVLCost& Cost);
	int32 GetStorage(int32 Team, EVLRes Res) const;
	int32 GetCastleLevel(int32 Team) const;
	/** Jonathan, the archer prince, of a side (alive or just fallen), or null: he is not in the field. */
	AVLTroop* GetJonathan(int32 Team) const;
	/** Jonathan at a point, now (what TickJonathan does at the castle; vl.Jonathan spawn for a sandbox without one). */
	AVLTroop* SpawnJonathan(int32 Team, const FVector& Ground, float Yaw);
	/** Which sides get him: the player's; the enemy's too with vl.Jonathan.Enemy 1. */
	static bool JonathanFor(int32 Team);
	/** Seconds until he may come (back) to the castle; and, for testing (vl.Jonathan castle), the side's castle raised
	 *  straight to the level he comes at. Returns the castle's level. */
	float GetJonathanWait(int32 Team) const { return (Team == 0 || Team == 1) ? JonathanWait[Team] : 0.f; }
	/** He has been in the field this match (the HUD's hero list keeps his row while he waits to come back). */
	bool HasJonathanCome(int32 Team) const { return (Team == 0 || Team == 1) && bJonathanCame[Team]; }
	int32 RaiseCastleForJonathan(int32 Team);
	/** The player's Jonathan is bought once (the hero list's Buy): unlocked at VLRules::JonathanCastleLevel, for
	 *  JonathanGold + JonathanFood; he is at the castle's door at once and comes back free after he falls. */
	bool IsJonathanBought(int32 Team) const { return (Team == 0 || Team == 1) && bJonathanBought[Team]; }
	bool IsJonathanUnlocked(int32 Team) const;
	static FVLCost JonathanCost() { return FVLCost{ VLRules::JonathanGold, VLRules::JonathanFood }; }
	/** Why Team cannot buy him now (locked, bought already, no castle, the price), or empty. */
	FString JonathanBuyRefusal(int32 Team) const;
	/** Pays and brings him to the castle's door now. False (the player: an alert says why) if refused. */
	bool BuyJonathan(int32 Team);
	/** (2026-12-07, the owner) He was dismissed as any troop is (UVLCommand::Dismiss: K twice, the Dismiss button):
	 *  gone for good, no refund, no free return; he is for sale in the hero list again. */
	void OnJonathanDismissed(AVLKing* Unit);
	/** Troops alive (not the king), and waiting in training queues. */
	int32 GetPopulation(int32 Team) const;
	int32 GetQueuedPopulation(int32 Team) const;
	/** What its castle and farms house, capped at the castle's troop ceiling. */
	int32 GetPopulationCap(int32 Team) const;
	int32 GetPopulationCeiling(int32 Team) const;
	float GetIncomePerMinute(int32 Team, EVLRes Res) const;
	const FVLKingdom& GetKingdom(int32 Team) const { return Kingdoms[FMath::Clamp(Team, 0, 1)]; }
	/** The share of its farms', mines' and castle's output a kingdom gets (the commander's difficulty; 1 for the player). */
	float IncomeScale(int32 Team) const;
	/** What a building brings in of a resource each payout (VLRules::PayoutInterval), before IncomeScale: a farm's food,
	 *  a mine's gold, the castle's own small gold and food (VLRules::FLevel::Income); 0 for everything else. */
	static int32 PayoutOf(const FVLBuildingState& B, EVLRes Res);

	// ---- training
	/** The troop a building trains ("Swordsman", "Archer"; the castle: "Spy", and "Builder" when asked by name) or empty. */
	static FString TroopFor(const AActor* Building);
	/** Can Kind be trained there (its own troop; the castle: the Spy and Builders)? */
	static bool TrainsKind(const AActor* Building, const FString& Kind);
	/** Why one more (of Kind; empty: its own troop) cannot be queued there (being built, housing, price, the Builders'
	 *  limit), or empty. */
	FString TrainRefusal(const AActor* Building, const FString& Kind = FString()) const;
	/** Queues up to Count of Kind (empty: its own troop), each paid for and housed as it is queued. Returns how many. */
	int32 Train(AActor* Building, int32 Count = 1, bool bQuiet = false, const FString& Kind = FString());
	int32 QueueLength(const AActor* Building) const;
	/** 0..1 through the recruit at the head of its queue. */
	float TrainProgress(const AActor* Building) const;
	/** Seconds it takes to train one of Kind (empty: its own troop) at its level. */
	float TrainSeconds(const AActor* Building, const FString& Kind = FString()) const;
	/** bClear: no rally point (its recruits wait in its yard, or join the recruits' platoon). */
	void SetRally(AActor* Building, const FVector& Ground, bool bClear = false);
	void SetFeedPlatoon(AActor* Building, int32 Platoon);
	// ---- the Spy: castle level 3, one at a time, a wait between two (the main game's Scout rules)
	/** Spies alive, and (OutQueued) in training. */
	int32 GetSpyCount(int32 Team, int32* OutQueued = nullptr) const;
	/** Seconds until the kingdom may train another Spy (0 = now). */
	/** UVLCommand: these units were given an order (not one of their own doing). Those of a platoon ordered without
	 *  the rest of it are apart on purpose, and the platoon's cohesion leaves them alone until they are back with it or
	 *  the whole platoon is ordered again. */
	void NoteOrdered(const TArray<AVLKing*>& Units);
	/** For the log (vl.Cohesion): each platoon's members, who is apart on purpose, who is on its way to a fight. */
	void LogCohesion() const;
	float GetSpyCooldown(int32 Team) const { return SpyCooldownLeft[FMath::Clamp(Team, 0, 1)]; }
	void SetSpyCooldown(int32 Team, float Seconds) { SpyCooldownLeft[FMath::Clamp(Team, 0, 1)] = FMath::Max(0.f, Seconds); }
	/** Why the kingdom cannot train a Spy right now (castle level, one already, the wait), or empty. */
	FString SpyRefusal(int32 Team) const;
	/** Would a foe looking Range far notice Unit at Distance (a Spy: only within its Notice share of it)? */
	static bool IsNoticed(const AVLKing* Unit, float Distance, float Range);
	/** A troop on the ground at a point, of a team, with no training (tests, the starting armies). */
	AVLTroop* SpawnTroop(const FString& Kind, int32 Team, const FVector& Ground, float Yaw = 0.f);

	// ---- upgrades
	/** Why the building cannot be raised a level now (the top level, under way, the castle level a storehouse needs,
	 *  the price), or empty. */
	FString UpgradeRefusal(const AActor* Building, FVLCost* OutCost = nullptr) const;
	bool Upgrade(AActor* Building, bool bQuiet = false);
	/** A line of what it does at its level ("+14 food every 6 s, houses 4"). */
	FString Describe(const FVLBuildingState& B) const;

	// ---- orders the commander gives (the player's are UVLCommand's): a move on which they fight what they meet
	void AttackMove(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun, uint8 Shape);
	/**
	 * THE WALK BACK TO ITS POST (the owner, 2026-11-30: "troops returning to their guard post go directly"): a unit
	 * that let go of a chase, a defensive one past its leash or with its fight over, one holding its ground stepping
	 * back. It walks straight to its post (Post): no attack-move, nothing of its own (fighting back, coming to help, a
	 * foe in sight) stops it or turns it aside; an archer shoots on the way (UVLArcherCombat::SetMoveTarget) without
	 * stopping. Any other order ends it. IsReturningToPost: it is on that walk now.
	 * (2026-12-09, "troops are kinda stupid still": it is only sent back once nothing is left for it to fight within its
	 * permitted area, HasFoeToFight; a foe still there is taken up instead, by the next look of TickAutoCombat.)
	 */
	void ReturnToPost(AVLKing* Unit);
	bool IsReturningToPost(const AVLKing* Unit);
	/** Is there a foe (a troop, a ship or a building, as its own picks have them: PickFoe) within what it notices that
	 *  it may go for of its own accord (its permitted area, its ward, its leader), other than one it has just given up
	 *  on? A unit that lets a fight go is sent back to its post only when there is none (ReturnToPost). */
	bool HasFoeToFight(const AVLKing* Unit, bool bUnitsOnly = false) const;    // (bUnitsOnly: a foe's troop, no ship or building)
	/** On its commander's plain move, and obeying it (AVLKing::bMoveOrder; the owner, 2026-12-09): no fight of its own
	 *  takes it off its way. */
	static bool IsObeyingMove(const AVLKing* Unit);
	/**
	 * THE PERMITTED AREA (the owner's troop hierarchy, 2026-11-30, priority 2: each troop's own stance). Where a unit
	 * may go of its own accord (pursuit, self-defence, helping a friend), as a circle on the ground: its centre is the
	 * unit's ANCHOR (AVLKing::Post: where the player last put it, by a move order or by setting its stance there; a
	 * fight or a help never moves it), or, while it fights back on an order, the point it broke off at.
	 *   Guard (EVLStance::Defensive)   its view distance (GuardRadius: 34.6 m a swordsman, 39.8 m an archer)
	 *   Hold ground (EVLStance::Hold, or a hold order), a unit that shoots (AVLKing::IsHolding)   where it stands
	 *                                   (150 cm): it shoots only what is in reach
	 *   Hold ground, a blade (AVLKing::IsHoldGuard)   half a Guard's (VLRules::HoldGuardShare: 17.3 m a swordsman)
	 *   Aggressive                      VLRules::AggressiveLeash (50 m); none on an attack-move, a follow or a chain
	 *   on guard of a ward (V)          UVLCommand::GuardLeash round the ward
	 * IsInPermittedArea: is Point (a place to stand, Extra cm more allowed) inside it. The one test for every caller,
	 * the auto-combat here and the combat components' approach (UVLSwordsmanCombat / UVLArcherCombat may ask it for the
	 * spot they mean to walk to). CanPursue: may it go for Target, i.e. is Target within its weapon's reach of the area.
	 */
	bool IsInPermittedArea(const AVLKing* Unit, const FVector& Point, float Extra = 0.f) const;
	bool CanPursue(const AVLKing* Unit, const AActor* Target) const;
	/** A Guard troop's pursuit radius round its anchor: its own view distance (the fog's, on flat ground). */
	static float GuardRadius(const AVLKing* Unit);
	/** Where the permitted area is centred and how wide (< 0: no limit). */
	void PermittedArea(const AVLKing* Unit, FVector& OutCentre, float& OutRadius) const;
	/** Every living unit of a team (Troops: not the king). */
	void GetUnits(int32 Team, TArray<AVLKing*>& Out, bool bTroopsOnly = false) const;

	// ---- the match
	/** The New Game screen's start (or vl.StartMatch): kingdoms' stock, starting armies, the commander. */
	void StartMatch(int32 Difficulty);
	/**
	 * The Test World (New Game > Test World: Realm v2 opened with ?TestWorld=1; the owner's call, 2026-11-22): a match
	 * that starts with both sides at their most, for trying the balance. Called once, right after StartMatch. Each
	 * side: its castle at level 7; two barracks, two archery ranges, a Granary, a Treasury, and farms and watch towers
	 * up to their limits, laid round the castle by the construction's own calls (FindPlacementNear, PlaceBuilding)
	 * and finished at once; every building at its top level; its stores full; troops up to the ceiling (three
	 * swordsmen to two archers; the player's in six platoons); every Builder it may have. The commander plays on as usual.
	 */
	void SetupTestWorld();
	bool IsTestWorld() const { return bTestWorld; }
	EVLMatch GetState() const { return State; }
	bool IsPlaying() const { return State == EVLMatch::Playing; }
	/** Both castles stand at the start: a real match (a commander, victory and defeat), not a sandbox. */
	bool IsBattle() const { return bBattle; }
	int32 GetWinner() const { return Winner; }
	/** Seconds since the castle fell (for the end screen's delay), or < 0. */
	float GetEndTime() const;
	float GetClock() const { return Clock; }
	int32 GetDifficulty() const { return Difficulty; }
	static const TCHAR* DifficultyName(int32 Difficulty);
	FVLCommander* GetCommander(int32 Team) const;
	/** A commander for the player's side too (balance tests: vl.AIvsAI), at a difficulty of its own (< 0: the match's). */
	void SetPlayerAI(bool bOn, int32 InDifficulty = -1);
	/** The balance log of this match, if one is kept (vl.MatchLog). */
	FVLMatchLog* GetMatchLog() const { return MatchLog.Get(); }
	/** The player's view of the enemy: "Enemy ready in 3:12", "Enemy watching", "Enemy attacking!". */
	FString EnemyStatus(FLinearColor* OutColour = nullptr) const;

	// ---- feedback
	void PushAlert(const FString& Text, EVLAlert Kind = EVLAlert::Info, const FVector* At = nullptr);
	const TArray<FVLAlert>& GetAlerts() const { return Alerts; }
	const TArray<FVLPopup>& GetPopups() const { return Popups; }
	/** "+14" over a farm or a mine that has paid (with its sound). */
	void AddPopup(const FVector& At, int32 Amount, bool bGold);
	/** Seconds since the unit was last hurt (health bars). */
	static constexpr float BarSeconds = 4.f;
	/** Plays /Game/Voxel/Audio/<Base>[_n] at a point (fading with the distance from where the player looks), or 2D. */
	void PlayAt(const TCHAR* Base, const FVector& At, float Volume, float Range = 4500.f, float Gap = 0.08f);
	void Play2D(const TCHAR* Base, float Volume = 0.6f);
	/** The player's own sound-effects setting, 0..1 (Settings > Sound effects, saved as [SovereignRealms.Audio]
	 *  SoundEffects): every sound that is neither music nor an ambience bed. Applied by PlayAt / Play2D, and by every
	 *  other one-shot or loop of the game's: UVLArrows, UVLSwordFx, the steps (AVLKing::PlayFootstep), the shuffle and
	 *  the order click (AVLGameMode), the ships under way, the catapults' rolling and loading (UVLSoundscape). */
	static float EffectsVolume;

	// ---- tests
	// ---- construction (VLConstruction.*)
	/** Pulls a building down (demolished by its own side: no alert of a loss, not counted as one). */
	void Raze(AActor* Building);
	friend struct FVLDuels;      // (balance duels: a tower raised at a level of its choosing)
	friend struct FVLSaveIO;     // (saved games, VLSave.*: the match's state read and put back)
	/** Takes a building out of the battle without a fall (a site cancelled, a level's barracks at a match's start). */
	void Forget(AActor* Building);

	/** Spawns an enemy base (copies of the level's castle, barracks, range, farm, mine and tower) at an offset, on
	 *  flat ground: a battlefield on any map (vl.TestBase). */
	int32 SpawnTestBase(const FVector& Offset, int32 Team);
	void LogStatus() const;

private:
	void ScanBuildings();
	void ApplyLevel(FVLBuildingState& B, bool bFull);
	void TickEconomy(float Dt);
	/** A king (and Jonathan) left alone (no blow for VLRules::KingRestDelay s) gets his health back at VLRules::KingRestRate a second. */
	void TickKingRest(float Dt);
	void TickTraining(float Dt);
	void TickUpgrades(float Dt);
	void TickDefence(float Dt);
	/** The watch towers' own archers: filled when a tower is first up (and by one when it is raised a level), a fallen
	 *  one replaced after VLRules::TowerGuardRestock; they go with the tower. */
	void TickTowerGuards(float Dt);
	/** One more archer of the tower's own on its lookout; false if there is no post free. */
	bool SpawnTowerGuard(int32 Slot);
	/** A tower's own archers go (it fell, was pulled down or changed hands). */
	void DismissTowerGuards(FVLBuildingState& B);
	void TickCollapse(float Dt);
	/** The castle's corners: made whole with each level, mended by Builders, their archers' figures shown or taken
	 *  away; the enemy's commander pays for its repairs (VLCastleCorners.cpp). */
	void TickCastleCorners(float Dt);
	/** The castle's volley: each standing corner's archer at the foe nearest it (TickDefence). */
	void ShootFromCorners(FVLBuildingState& B, const TArray<TPair<float, AVLKing*>, TInlineAllocator<32>>& InReach);
	/** The same at a foe's ship (no troop in reach): each standing corner within reach of it looses at its side. */
	void ShootShipFromCorners(FVLBuildingState& B, class AVLTroopShip* Ship);
	void ShowCornerFigure(FVLBuildingState& B, int32 Corner, bool bShow);
	/** Where the damage being dealt landed (DamageAt), for the castle's corners. */
	FVector HitAt = FVector::ZeroVector;
	FVector HitDir = FVector::ZeroVector;
	bool bHitAt = false;
	/** A building told to attack ground shoots there (TickDefence: a watch tower's volley, the castle's corners). */
	void ShootForced(FVLBuildingState& B, const FVector& Aim);
	/** Its attack-ground order ends (its own archers on the lookout drop it too): it shoots by itself again. */
	void EndForced(FVLBuildingState& B);
	void TickAutoCombat(float Dt);
	/** Platoons keep together: see VLRules::CohesionLeash. */
	void TickCohesion(float Dt);
	struct FVLCohesion
	{
		int32 Platoon = INDEX_NONE;     // the platoon it was last seen in
		bool bApart = false;            // away from its platoon on purpose (an order of its own; joined from afar): left alone
		bool bSent = false;             // on its way to the platoon's fight: its post stays where it stood (Home)
		FVector Home = FVector::ZeroVector;
		double SentAt = -100.0;
	};
	TMap<TWeakObjectPtr<AVLKing>, FVLCohesion> Cohesion;
	float CohesionTimer = 0.f;
	bool bTestWorld = false;
	void TickKings(float Dt);
	/** Jonathan comes to his side's castle once it is at VLRules::JonathanCastleLevel, and again after he has fallen. */
	void TickJonathan(float Dt);
	TWeakObjectPtr<AVLTroop> Jonathans[2];
	float JonathanWait[2] = { 0.f, 0.f };       // seconds until he may come (back) to the castle
	bool bJonathanCame[2] = { false, false };   // he has been in this match before (the alert's wording)
	bool bJonathanBought[2] = { false, false }; // the player's: paid for (BuyJonathan); he only comes once bought
	bool bJonathanOffered[2] = { false, false };// the alert that he can be bought has been given
	/** Jonathan at the castle's door, walking out beside the rally point, with the alert. Null: no castle / no data. */
	AVLTroop* JonathanToCastle(int32 Team);
	void SpawnRecruit(FVLBuildingState& B, const FString& Kind);
	void Collapse(FVLBuildingState& B, AActor* By, int32 ByTeam, bool bDemolished = false);
	void CheckEnd();
	/** Sends Unit at Target as if ordered (no marker, no click), remembering it was its own idea. */
	void Engage(AVLKing* Unit, AActor* Target);
	/** The best foe for a unit to go for within Range of it (troops before buildings), or null. */
	AActor* FindFoe(const AVLKing* Unit, float Range, bool bUnitsOnly = false) const;
	AActor* FindFoeIn(const AVLKing* Unit, float Range, bool bUnitsOnly, const TArrayView<AVLKing* const>& Among) const;
	/** One look of TickAutoCombat's bookkeeping: who is on whom (each living unit's combat target, kept up to date as
	 *  units pick, VLRules::AssignSlack) and who calls for help against whom (a unit struck a moment ago by a foe's
	 *  unit, if it is not itself only helping). */
	struct FVLAssign
	{
		TMap<const AActor*, int32> On;                      // foe -> how many are on it
		TMap<const AVLKing*, AActor*> TargetOf;              // unit -> its combat target
		TMap<const AActor*, TArray<const AVLKing*, TInlineAllocator<4>>> Victims;    // a foe's unit -> the units it struck (that call for help)
		int32 Count(const AActor* T) const { const int32* N = T ? On.Find(T) : nullptr; return N ? *N : 0; }
		void Set(const AVLKing* U, AActor* T)
		{
			if (AActor** Old = TargetOf.Find(U); Old && *Old)
			{
				if (int32* N = On.Find(*Old))
				{
					*N = FMath::Max(0, *N - 1);
				}
			}
			TargetOf.Add(U, T);
			if (T)
			{
				++On.FindOrAdd(T);
			}
		}
		void Reset() { On.Reset(); TargetOf.Reset(); Victims.Reset(); }
	};
	FVLAssign Assign;
	/**
	 * The foe a unit goes for of its own (VLRules::AssignSlack): of the foes' troops within Range (as FindFoe notices
	 * them), the one with the fewest already on it, the nearest among equals, that a blade can get at (CanGetAt) and
	 * that Accept takes (guard limits). bHelpOnly: only a foe attacking the unit or a friend within
	 * VLRules::ResponseRadius of it. No troop: a ship or a building as FindFoe has them (not for bUnitsOnly / bHelpOnly).
	 */
	AActor* PickFoe(const AVLKing* Unit, float Range, bool bUnitsOnly, bool bHelpOnly, TFunctionRef<bool(const AActor*)> Accept) const;
	/** Is Foe attacking Unit itself or a friend of Unit's within VLRules::ResponseRadius of it (this look's Assign)? */
	bool AttacksNear(const AActor* Foe, const AVLKing* Unit) const;
	/** Can Unit get at Foe to strike it: in Reach now, or there is ground of its own (connected to where it stands,
	 *  UVLGrid's regions) within Reach of it. (A tower over the water, a foe on another island: no.) */
	bool CanGetAt(const AVLKing* Unit, const AActor* Foe, float Reach) const;
	/** Units walking back to their post (ReturnToPost): where that walk ends. */
	TMap<TWeakObjectPtr<AVLKing>, FVector> Returning;
	/** Units fighting back on an order (a saved walk or attack): where they broke off (their permitted area's centre
	 *  meanwhile; the anchor itself does not move). */
	TMap<TWeakObjectPtr<AVLKing>, FVector> BreakOff;
	/** Units given an order by their commander (NoteOrdered): their anchor is set where they stand once that order is
	 *  done (a move: where it arrived; Stop, Hold: at once). */
	TSet<TWeakObjectPtr<AVLKing>> ReAnchor;
	/** Units in a fight only to help a friend: they never call for help themselves (no chain of helpers). */
	TSet<TWeakObjectPtr<AVLKing>> Helping;
	/** Units defending themselves outside their permitted area against a troop that struck them from close by
	 *  (TickAutoCombat's CloseThreat, vl.Troop.SelfDefence): that fight is let go once the foe is no longer at hand. */
	TSet<TWeakObjectPtr<AVLKing>> SelfDefending;
	/** When a unit standing idle outside its permitted area was last sent back to its post (vl.Troop.WalkHome). */
	TMap<TWeakObjectPtr<AVLKing>, double> WalkHomeTried;
	/** One unit's permitted area, kept for the length of a PickFoe call (it asks for it once a foe weighed). */
	mutable const AVLKing* AreaMemoUnit = nullptr;
	mutable FVector AreaMemoCentre = FVector::ZeroVector;
	mutable float AreaMemoRadius = -1.f;
	FVLSoundSet* Sounds(const TCHAR* Base);
	/** A side's places round one building (SiegeSlot; VLSiegeSlots.cpp). */
	struct FSiegeRing
	{
		TWeakObjectPtr<AActor> Building;
		int32 Team = 0;
		bool bRanged = false;
		float Out = 0.f;                                // (bows: how far out the row is)
		TArray<FVector> Points;                         // where the places are meant to be
		TArray<FVector> Spot;                           // the ground there (a node of the path grid)
		TArray<int32> Region;                           // its ground's region (UVLGrid); INDEX_NONE: nowhere to stand
		TArray<uint8> Row;
		TArray<TWeakObjectPtr<AVLKing>> Holder;
		TArray<double> BlockedUntil;
		double CheckedAt = -100.0;                      // the ground under the places last looked at
		double UsedAt = 0.0;
	};
	TArray<FSiegeRing> SiegeRings;
	void MakeSiegeRing(FSiegeRing& R) const;
	void CheckSiegeGround(FSiegeRing& R) const;
	bool HoldsSiegeSlot(const FSiegeRing& R, int32 i, const AVLKing* Asking) const;
public:
	/** vl.SiegeSlots: each side's places round the buildings it attacks, who holds them, and how far round they go. */
	void LogSiegeSlots() const;
private:

	TArray<FVLBuildingState> Buildings;
	// buildings by actor (FindBuilding): rebuilt when the array changes (RegisterBuilding, Forget)
	mutable TMap<const AActor*, int32> BuildingIndex;
	mutable bool bBuildingIndexDirty = true;
	// the unit registry and its spatial hash
	static constexpr float UnitCell = 400.f;
	TArray<AVLKing*> Registered;                    // every unit of the world, in the order they came into it
	mutable TArray<AVLKing*> LegacyUnits;           // vl.Opt.Registry 0: this call's TActorIterator walk
	mutable TArray<FIntPoint> HashCells;            // per unit (registry index): its cell
	mutable TArray<int32> HashStart;                // per bucket: where its units start in HashItems
	mutable TArray<int32> HashItems;                // registry indices, bucket after bucket, ascending in each
	mutable uint64 HashFrame = MAX_uint64;
	mutable bool bHashDirty = true;
	mutable FIntPoint HashMin = FIntPoint::ZeroValue, HashMax = FIntPoint::ZeroValue;
	FDelegateHandle SpawnedHandle, DestroyedHandle;
	void OnActorSpawned(AActor* Actor);
	void OnActorDestroyed(AActor* Actor);
	void EnsureUnitHash() const;
	// tagged actors
	mutable TArray<TWeakObjectPtr<AActor>> SelectableActors, DummyActors, MineNamedActors;
	mutable bool bTagsDirty = true;
	mutable double TagsReadAt = -100.0;
	void EnsureTags() const;
	void CheckRegistry();
	FVLKingdom Kingdoms[2];
	EVLMatch State = EVLMatch::Idle;
	bool bBattle = false;
	int32 Winner = -1;
	double EndedAt = -1.0;
	float Clock = 0.f;
	int32 Difficulty = 1;
	float ScanTimer = 0.f;
	float AutoTimer = 0.f;
	double LastTroopAlert = -100.0;
	double LastTroopAlertRemote = -100.0;       // (the joining player's troops: VLNet.h)
	float SpyCooldownLeft[2] = { 0.f, 0.f };
	TArray<FVLAlert> Alerts;
	TArray<FVLPopup> Popups;
	// multiplayer
	bool bNetClient = false;
	bool bNetHost = false;
	bool bAbandoned = false;
	int32 NextNetId = 1;
	/** The joining player's game: its tick (the unit hash, collapses, the clock; no rules). */
	void TickNetClient(float Dt);
	/** The joining game: its King David and starting army made platoon 1 once they are all here, as the host does
	 *  for its own at the start (the king's guard of command mode, Follow me). */
	void NetFormKingsGuard();
	bool bNetGuardFormed = false;
	float NetGuardWait = 0.f;
	/** The host: this frame's state to the game state (AVLGameState::Push). */
	void PushNet();
	/** Set while a sound the host sent is played in the joining game (it is not sent on). */
	bool bNetEcho = false;
	TMap<FString, int32> Numbers;          // "Swordsman" / "Enemy Swordsman" -> how many there have been (names)
	TSharedPtr<FVLCommander> Commanders[2];
	/** The balance log of this match (vl.MatchLog; VLMatchLog.*), while it is on. */
	TSharedPtr<FVLMatchLog> MatchLog;
	bool bRegrid = false;

	UPROPERTY(Transient)
	TMap<FString, FVLSoundSet> SoundSets;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> Pan;
};
