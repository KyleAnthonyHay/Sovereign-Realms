// The Stats screen (Settings > Stats, from the title screen and the pause menu; the owner's mock-ups, 2026-12-07): every
// troop, ship and building of the game as a card, and the picked one's numbers beside it.
//
//   the list      "Your army" / "Your kingdom": the Troops / Buildings tabs, filter chips (the troops' classes; the
//                 build menu's tabs for the buildings), a search box (typed: no click needed), a grid of cards (picture,
//                 name, class, health; a building's levels), paged
//   the panel     the picked one: its picture, health and numbers, a line on what it is for. A building with levels: a
//                 row of level buttons, a table of every level and every number that changes with it, what the picked
//                 level adds to the one before, and what raising it costs (gold, food, time)
//   in a match    how many of each the player has, the building's own level and state, Upgrade (UVLBattle::Upgrade, as
//                 the building's panel does it) and Find (the overview goes there and selects it)
//
// NOTHING HERE IS A NUMBER OF ITS OWN: every figure is read, when the screen first opens, from what the match itself
// uses: VLRules::Troop and VLRules::Level (VLBattle.cpp), VLBuild::Specs (VLConstruction.cpp), UVLHarbours::Offers and
// the ships' own classes (VLDock, VLTroopShip, VLGalleon, VLFleetKinds), the bows' and blades' defaults
// (UVLArcherCombat, UVLSwordsmanCombat), a building's footprint from its mesh. A rule changed there shows here.
//
// The pictures: /Game/Voxel/UI/T_UI_CodexPortraits, an atlas of the clean renders of the game's own meshes
// (References/Clean, Tools/blender/render_clean.py; the atlas: Tools/codex_atlas.py, the same order as ECell below).
// Keys: type to search (Backspace, Delete), arrows pick, Tab the other tab, the wheel or Page Up / Down the pages,
// 1-7 a building's level, Enter the picked one's panel, Esc clears the search, then goes back to Settings.

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "VLTroop.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLDock.h"
#include "VLTroopShip.h"
#include "VLGalleon.h"
#include "VLFleetKinds.h"
#include "VLArcherCombat.h"
#include "VLSwordsmanCombat.h"
#include "VLNet.h"
#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"

using namespace VLStyle;

namespace
{
	// the atlas's cells, in its order (Tools/codex_atlas.py: CELLS; a new one at the END of both). Tools/check_stats.py
	// (run by the compile checks) fails when a troop, ship or building of the game has no card here or no cell there.
	enum ECell
	{
		CellKing, CellJonathan, CellSwordsman, CellArcher, CellSpy, CellBuilder, CellCatapult, CellTroopShip, CellGalleon, CellHulk, CellScoutBoat,
		CellCastle, CellHall, CellBarracks, CellRange, CellWorkshop, CellFarm, CellMine, CellTower, CellGranary, CellTreasury, CellHarbour,
		CellCatapultTower,
		NumCells
	};
	const int32 AtlasCols = 6;

	// the screen's own pixel glyphs (StatIcon: below zero), beside the icon atlas's
	enum EGlyph { GHeart = -1, GEye = -2, GSpeed = -3, GHouse = -4, GSearch = -5, GClose = -6, GLeft = -7, GRight = -8, GFoot = -9, GRange = -10 };
	int32 Ic(EVLIcon I) { return int32(I); }

	struct FGlyph { int32 W, H; const char* Rows[11]; };
	const FGlyph Glyphs[] = {
		{ 11, 10, { "..XX...XX..", ".XXXX.XXXX.", "XXXXXXXXXXX", "XXXXXXXXXXX", "XXXXXXXXXXX", ".XXXXXXXXX.", "..XXXXXXX..", "...XXXXX...", "....XXX....", ".....X....." } },      // heart
		{ 11, 9, { "...XXXXX...", ".XX.....XX.", "X...XXX...X", "X..XXXXX..X", "X..XXXXX..X", "X...XXX...X", ".XX.....XX.", "...XXXXX...", "..........." } },                      // eye
		{ 11, 9, { "XX...XX....", ".XX...XX...", "..XX...XX..", "...XX...XX.", "....XX...XX", "...XX...XX.", "..XX...XX..", ".XX...XX...", "XX...XX...." } },                      // speed
		{ 11, 10, { ".....X.....", "....XXX....", "...XXXXX...", "..XXXXXXX..", ".XXXXXXXXX.", "XXXXXXXXXXX", ".XXXXXXXXX.", ".XXX...XXX.", ".XXX...XXX.", ".XXX...XXX." } },      // house
		{ 11, 11, { "..XXXX.....", ".X....X....", "X......X...", "X......X...", "X......X...", "X......X...", ".X....X....", "..XXXXXX...", ".......XX..", "........XX.", ".........XX" } },   // search
		{ 9, 9, { "X.......X", ".X.....X.", "..X...X..", "...X.X...", "....X....", "...X.X...", "..X...X..", ".X.....X.", "X.......X" } },                                              // close
		{ 5, 9, { "....X", "...X.", "..X..", ".X...", "X....", ".X...", "..X..", "...X.", "....X" } },                                                                              // left
		{ 5, 9, { "X....", ".X...", "..X..", "...X.", "....X", "...X.", "..X..", ".X...", "X...." } },                                                                              // right
		{ 11, 11, { "XXX.....XXX", "X.........X", "X.........X", "...........", "....XXX....", "....XXX....", "....XXX....", "...........", "X.........X", "X.........X", "XXX.....XXX" } },   // footprint
		{ 11, 11, { "....XXX....", "..XX...XX..", ".X.......X.", ".X..XXX..X.", "X..X...X..X", "X..X.X.X..X", "X..X...X..X", ".X..XXX..X.", ".X.......X.", "..XX...XX..", "....XXX...." } },   // range
	};

	// the screen's colours (the mock-up's warm dark panels; the gold, parchment and green are the palette's: VLHUDStyle.h)
	const FLinearColor PanelCol(0.066f, 0.070f, 0.052f, 0.975f);
	const FLinearColor PanelEdge(0.55f, 0.43f, 0.19f, 1.f);
	const FLinearColor CardCol(0.105f, 0.110f, 0.085f, 1.f);
	const FLinearColor CardHot(0.135f, 0.140f, 0.105f, 1.f);
	const FLinearColor CardEdge(0.22f, 0.21f, 0.16f, 1.f);
	const FLinearColor FieldEdge(0.35f, 0.33f, 0.25f, 1.f);
	const FLinearColor FieldCol(0.045f, 0.048f, 0.036f, 1.f);
	const FLinearColor ChipGreen(0.34f, 0.39f, 0.17f, 1.f);
	const FLinearColor PillGold(0.78f, 0.60f, 0.24f, 1.f);
	const FLinearColor HealthGreen(0.47f, 0.74f, 0.32f, 1.f);
	const FLinearColor Soft(0.72f, 0.69f, 0.60f, 1.f);         // quiet parchment: labels, the subtitle
	const FLinearColor ClassCol(0.74f, 0.60f, 0.30f, 1.f);

	struct FStat { int32 Icon = 0; FString Label; FString Value; };
	/** A number of a building that changes with its level: one column of the table. */
	struct FColumn { int32 Icon = 0; FString Label; int32 Decimals = 0; FString Unit; TArray<float> V; };

	struct FEntry
	{
		FString Name, Class, Blurb;
		int32 Filter = 0;
		int32 Cell = 0;
		float Health = 0.f;                 // (a building: its first level's; 0: none to show)
		TArray<FStat> Stats;                // the grid: the numbers that do not change with a level
		// a troop (for the match's count and Find)
		EVLUnitKind Unit = EVLUnitKind::Unknown;
		// a building
		EVLBuilding Building = EVLBuilding::None;
		int32 Levels = 1;
		TArray<FColumn> Cols;
		TArray<FVLCost> LevelCost;          // [0]: to build it, [L - 1]: to raise it to level L
		TArray<float> LevelSeconds;
		FString Footnote;
		bool bBuilt = false;                // a Builder raises it (level 1 has a price)
	};

	FString Num(float V, int32 Decimals = 0)
	{
		FString S = FString::Printf(TEXT("%.*f"), Decimals, FMath::Abs(V));
		int32 Dot = INDEX_NONE;
		if (!S.FindChar(TEXT('.'), Dot)) { Dot = S.Len(); }
		for (int32 i = Dot - 3; i > 0; i -= 3) { S.InsertAt(i, TEXT(',')); }
		return (V < 0.f && S != TEXT("0")) ? TEXT("-") + S : S;
	}
	FString Metres(float Cm) { return Num(Cm / 100.f, 1) + TEXT(" m"); }
	FString Seconds(float S) { return (FMath::IsNearlyEqual(S, FMath::RoundToFloat(S), 0.01f) ? Num(S) : Num(S, S < 2.f ? 2 : 1)) + TEXT(" s"); }
	FString CostText(const FVLCost& C)
	{
		if (C.Gold > 0 && C.Food > 0) { return FString::Printf(TEXT("%s gold + %s food"), *Num(C.Gold), *Num(C.Food)); }
		if (C.Gold > 0) { return Num(C.Gold) + TEXT(" gold"); }
		if (C.Food > 0) { return Num(C.Food) + TEXT(" food"); }
		return TEXT("Free");
	}
	FString Percent(float Share) { return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Share * 100.f)); }

	enum { FAll, FHeroes, FInfantry, FRanged, FSupport, FSiege, FShips };
	const TCHAR* TroopFilters[] = { TEXT("All"), TEXT("Heroes"), TEXT("Infantry"), TEXT("Ranged"), TEXT("Support"), TEXT("Siege"), TEXT("Ships") };
	// (the buildings': the build menu's own tabs, VLBuild::TabName, in the mock-up's order)
	enum { BAll, BMilitary, BEconomy, BDefence };
	const TCHAR* BuildingFilters[] = { TEXT("All"), TEXT("Military"), TEXT("Economy"), TEXT("Defence") };

	const TArray<FEntry>& Troops()
	{
		static const TArray<FEntry> List = []
		{
			TArray<FEntry> L;
			const UVLSwordsmanCombat* Blade = GetDefault<UVLSwordsmanCombat>();
			const UVLArcherCombat* Bow = GetDefault<UVLArcherCombat>();
			auto Add = [&L](const TCHAR* Name, const TCHAR* Class, int32 Filter, int32 Cell, EVLUnitKind Kind, const TCHAR* Blurb) -> FEntry&
			{
				FEntry& E = L.AddDefaulted_GetRef();
				E.Name = Name; E.Class = Class; E.Filter = Filter; E.Cell = Cell; E.Unit = Kind; E.Blurb = Blurb;
				E.Health = VLRules::Troop(Kind).Health;
				return E;
			};
			auto Stat = [](FEntry& E, int32 Icon, const TCHAR* Label, const FString& Value) { E.Stats.Add(FStat{ Icon, Label, Value }); };
			// the numbers every troop has (VLRules::FTroop), in the mock-up's order: damage, sight, speed, housing first
			auto Common = [&Stat](FEntry& E, const TCHAR* Per, const FString& Reach, float Every, bool bHero)
			{
				const VLRules::FTroop& T = VLRules::Troop(E.Unit);
				const AVLKing* Figure = bHero && E.Unit == EVLUnitKind::King ? GetDefault<AVLKing>() : GetDefault<AVLTroop>();
				const float Walk = T.WalkSpeed > 0.f ? T.WalkSpeed : Figure->WalkSpeed, Run = T.RunSpeed > 0.f ? T.RunSpeed : Figure->RunSpeed;
				Stat(E, Ic(EVLIcon::Swords), TEXT("Damage"), FString::Printf(TEXT("%s %s"), *Num(T.Damage), Per));
				Stat(E, GEye, TEXT("Sight"), Metres(T.Sight));
				Stat(E, GSpeed, TEXT("Speed (walk / run)"), FString::Printf(TEXT("%s / %s m/s"), *Num(Walk / 100.f, 1), *Num(Run / 100.f, 1)));
				Stat(E, GHouse, TEXT("Housing"), T.Pop > 0 ? Num(T.Pop) : FString(TEXT("None")));
				Stat(E, GRange, TEXT("Attack range"), Reach);
				if (Every > 0.f) { Stat(E, Ic(EVLIcon::Clock), TEXT("Attack every"), Seconds(Every)); }
				Stat(E, Ic(EVLIcon::Hammer), TEXT("Against buildings"), Percent(T.BuildingScale));
			};
			auto Bought = [&Stat](FEntry& E, const TCHAR* Where)
			{
				const VLRules::FTroop& T = VLRules::Troop(E.Unit);
				Stat(E, Ic(EVLIcon::Coin), TEXT("Cost"), CostText(T.Cost));
				Stat(E, Ic(EVLIcon::Clock), TEXT("Training"), FString::Printf(TEXT("%s at the %s"), *Seconds(T.TrainSeconds), Where));
			};

			{
				FEntry& E = Add(TEXT("King David"), TEXT("HERO"), FHeroes, CellKing, EVLUnitKind::King,
					TEXT("Your king, and yours to play. He fights with his men, heals at rest, and rises again at the castle when he falls."));
				Common(E, TEXT("a blow"), TEXT("Melee"), 0.f, true);
				Stat(E, Ic(EVLIcon::Coin), TEXT("Cost"), TEXT("Free: he is the kingdom"));
				Stat(E, Ic(EVLIcon::Crown), TEXT("Returns"), FString::Printf(TEXT("%s after he falls"), *Seconds(VLRules::KingRespawnSeconds)));
				Stat(E, GHeart, TEXT("Heals at rest"), FString::Printf(TEXT("%s a second, after %s"), *Percent(VLRules::KingRestRate), *Seconds(VLRules::KingRestDelay)));
			}
			{
				FEntry& E = Add(TEXT("Jonathan"), TEXT("HERO"), FHeroes, CellJonathan, EVLUnitKind::Jonathan,
					TEXT("The archer prince. A hard bow, a fast stride and a long reach; he joins once the castle is raised."));
				Common(E, TEXT("an arrow"), Metres(Bow->Range), VLRules::JonathanShotInterval, true);
				Stat(E, Ic(EVLIcon::Coin), TEXT("Cost"), CostText(UVLBattle::JonathanCost()));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Requires"), FString::Printf(TEXT("Castle level %d"), VLRules::JonathanCastleLevel));
				Stat(E, Ic(EVLIcon::Crown), TEXT("Returns"), FString::Printf(TEXT("%s after he falls"), *Seconds(VLRules::JonathanRespawnSeconds)));
				Stat(E, Ic(EVLIcon::Tower), TEXT("From a lookout"), Metres(Bow->TowerRange));
			}
			{
				FEntry& E = Add(TEXT("Swordsman"), TEXT("INFANTRY"), FInfantry, CellSwordsman, EVLUnitKind::Swordsman,
					TEXT("The backbone of your army. Holds the front line and fights at close range."));
				Common(E, TEXT("a blow"), Metres(Blade->Reach), Blade->SwingInterval, false);
				Bought(E, VLRules::Name(EVLBuilding::Barracks));
			}
			{
				FEntry& E = Add(TEXT("Archer"), TEXT("RANGED"), FRanged, CellArcher, EVLUnitKind::Archer,
					TEXT("Strikes from afar and mans the watch towers. Frail up close: keep her behind the line."));
				Common(E, TEXT("an arrow"), Metres(Bow->Range), Bow->ShotInterval, false);
				Bought(E, VLRules::Name(EVLBuilding::Range));
				Stat(E, Ic(EVLIcon::Tower), TEXT("From a lookout"), Metres(Bow->TowerRange));
			}
			{
				FEntry& E = Add(TEXT("Spy"), TEXT("SUPPORT"), FSupport, CellSpy, EVLUnitKind::Spy,
					TEXT("Your eyes in the enemy's land. Fast, far-sighted and hard to notice; a weak bow, and no fights of its own."));
				Common(E, TEXT("an arrow"), Metres(VLRules::SpyBowRange), VLRules::SpyShotInterval, false);
				Bought(E, VLRules::Name(EVLBuilding::Castle));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Requires"), FString::Printf(TEXT("Castle level %d"), VLRules::SpyCastleLevel));
				Stat(E, Ic(EVLIcon::Pop), TEXT("Limit"), FString::Printf(TEXT("%d, %s apart"), VLRules::MaxSpies, *Countdown(VLRules::SpyCooldown)));
				Stat(E, GEye, TEXT("Noticed from"), FString::Printf(TEXT("%s of the usual distance"), *Percent(VLRules::Troop(EVLUnitKind::Spy).Notice)));
			}
			{
				FEntry& E = Add(TEXT("Builder"), TEXT("SUPPORT"), FSupport, CellBuilder, EVLUnitKind::Builder,
					TEXT("Raises and repairs your buildings and claims the mines. No fighter: keep him guarded."));
				Common(E, TEXT("a blow"), TEXT("Melee"), 0.f, false);
				Bought(E, VLRules::Name(EVLBuilding::Castle));
				Stat(E, Ic(EVLIcon::Pop), TEXT("Limit"), FString::Printf(TEXT("%d to %d, by castle level"), VLBuild::MaxBuilders(1), VLBuild::MaxBuilders(VLRules::NumLevels(EVLBuilding::Castle))));
				Stat(E, GHeart, TEXT("Repairs"), FString::Printf(TEXT("%s health a second"), *Num(VLBuild::RepairPerSecond)));
			}
			{
				FEntry& E = Add(TEXT("Catapult"), TEXT("SIEGE"), FSiege, CellCatapult, EVLUnitKind::Catapult,
					TEXT("A torsion engine and its crewman: burning shot that breaks walls from afar. Slow, dear and fragile; its stone lands where its mark stood."));
				Common(E, TEXT("a stone"), FString::Printf(TEXT("%s to %s m"), *Num(VLRules::CatapultMinRange / 100.f), *Num(VLRules::CatapultRange / 100.f)),
					VLRules::CatapultReload + VLRules::CatapultWindUp, false);
				Bought(E, VLRules::Name(EVLBuilding::Workshop));
				Stat(E, GFoot, TEXT("Blast"), FString::Printf(TEXT("%s, full within %s"), *Metres(VLRules::CatapultSplash), *Metres(VLRules::CatapultCore)));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Requires"), FString::Printf(TEXT("Castle level %d"), VLRules::CatapultCastleLevel));
			}
			// the ships the harbour sells (UVLHarbours::Offers), each from its own class's defaults
			for (const FVLShipOffer& O : UVLHarbours::Offers())
			{
				const AVLTroopShip* Ship = O.Kind == 1 ? static_cast<const AVLTroopShip*>(GetDefault<AVLGalleon>())
					: (O.Kind == 2 ? static_cast<const AVLTroopShip*>(GetDefault<AVLTransport>())
					: (O.Kind == 3 ? static_cast<const AVLTroopShip*>(GetDefault<AVLScoutBoat>()) : GetDefault<AVLTroopShip>()));
				FEntry& E = L.AddDefaulted_GetRef();
				E.Name = O.Name; E.Class = TEXT("SHIP"); E.Filter = FShips; E.Blurb = O.Blurb;
				E.Cell = O.Kind == 1 ? CellGalleon : (O.Kind == 2 ? CellHulk : (O.Kind == 3 ? CellScoutBoat : CellTroopShip));
				E.Health = Ship->GetMaxHealth();
				const int32 Room = Ship->GetCapacity();
				Stat(E, Ic(EVLIcon::Pop), TEXT("Carries"), Room > 0 ? FString::Printf(TEXT("%d soldiers"), Room) : FString(TEXT("Nobody")));
				Stat(E, GSpeed, TEXT("Speed"), FString::Printf(TEXT("%s m/s"), *Num(Ship->Cruise / 100.f, 1)));
				Stat(E, Ic(EVLIcon::Patrol), TEXT("Turns"), FString::Printf(TEXT("%s degrees a second"), *Num(Ship->TurnRate)));
				Stat(E, Ic(EVLIcon::Coin), TEXT("Cost"), CostText(O.Cost));
				Stat(E, Ic(EVLIcon::Clock), TEXT("Built in"), FString::Printf(TEXT("%s at the Harbour"), *Countdown(O.BuildSeconds)));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Fleet limit"), FString::Printf(TEXT("%d ships afloat"), O.Cap));
				if (O.Kind == 1)
				{
					Stat(E, Ic(EVLIcon::Swords), TEXT("A ball does"), FString::Printf(TEXT("%s troop, %s hull, %s wall"), *Num(AVLGalleon::BallUnit), *Num(AVLGalleon::BallShip), *Num(AVLGalleon::BallBuilding)));
					Stat(E, GRange, TEXT("Gun range"), Metres(AVLGalleon::GunRange));
					Stat(E, Ic(EVLIcon::Clock), TEXT("Broadside every"), Seconds(AVLGalleon::ReloadSeconds));
				}
				if (!FMath::IsNearlyEqual(Ship->SightScale, 1.f))
				{
					Stat(E, GEye, TEXT("Sight"), FString::Printf(TEXT("%s times a ship's"), *Num(Ship->SightScale, 1)));
				}
			}
			return L;
		}();
		return List;
	}

	FString Footprint(const TCHAR* Mesh)
	{
		const FString Path = FString::Printf(TEXT("/Game/Voxel/Meshes/%s.%s"), Mesh, Mesh);
		if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)))
		{
			return FString();
		}
		const UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!SM)
		{
			return FString();
		}
		const FVector Size = SM->GetBoundingBox().GetSize();
		return FString::Printf(TEXT("%s x %s m"), *Num(Size.X / 100.f), *Num(Size.Y / 100.f));
	}

	const TArray<FEntry>& Buildings()
	{
		static const TArray<FEntry> List = []
		{
			TArray<FEntry> L;
			auto Stat = [](FEntry& E, int32 Icon, const TCHAR* Label, const FString& Value) { E.Stats.Add(FStat{ Icon, Label, Value }); };
			auto Add = [&L, &Stat](EVLBuilding K, int32 Cell, const TCHAR* Class, int32 Filter, const TCHAR* Mesh, const TCHAR* Blurb, const TCHAR* Footnote) -> FEntry&
			{
				FEntry& E = L.AddDefaulted_GetRef();
				const VLBuild::FSpec* S = VLBuild::Spec(K);
				E.Name = VLRules::Name(K); E.Class = Class; E.Filter = Filter; E.Cell = Cell; E.Building = K;
				E.Blurb = (S && !Blurb) ? S->Blurb : Blurb;
				E.Footnote = Footnote ? Footnote : TEXT("");
				E.Levels = VLRules::NumLevels(K);
				E.Health = VLRules::Level(K, 1).Health;
				E.bBuilt = S != nullptr;
				for (int32 Lv = 1; Lv <= E.Levels; ++Lv)
				{
					const VLRules::FLevel& R = VLRules::Level(K, Lv);
					E.LevelCost.Add(Lv == 1 && S ? S->Cost : R.Cost);
					E.LevelSeconds.Add(Lv == 1 && S ? S->Seconds : R.Seconds);
				}
				// a number of the levels' table (VLRules::FLevel): a column if the levels differ in it, else (if it has
				// it at all) one of the fixed numbers
				const FString Troop = K == EVLBuilding::Barracks ? TEXT("Swordsman") : (K == EVLBuilding::Range ? TEXT("Archer") : (K == EVLBuilding::Workshop ? TEXT("Catapult") : TEXT("")));
				auto Col = [&E, K, &Stat](int32 Icon, const TCHAR* Label, int32 Decimals, const TCHAR* Unit, TFunctionRef<float(int32, const VLRules::FLevel&)> Get, bool bAlways = false)
				{
					FColumn C;
					C.Icon = Icon; C.Label = Label; C.Decimals = Decimals; C.Unit = Unit;
					bool bVaries = false, bAny = false;
					for (int32 Lv = 1; Lv <= E.Levels; ++Lv)
					{
						C.V.Add(Get(Lv, VLRules::Level(K, Lv)));
						bVaries |= !FMath::IsNearlyEqual(C.V.Last(), C.V[0]);
						bAny |= C.V.Last() != 0.f;
					}
					if (E.Levels > 1 && (bVaries || bAlways)) { E.Cols.Add(C); }
					else if (bAny && !bAlways) { Stat(E, Icon, Label, Num(C.V[0], Decimals) + Unit); }
				};
				Col(GHeart, TEXT("Health"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return R.Health; }, true);
				Col(GHouse, TEXT("Housing"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return float(R.Housing); });
				Col(Ic(EVLIcon::Pop), TEXT("Troop cap"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return float(R.Ceiling); });
				Col(Ic(K == EVLBuilding::Granary ? EVLIcon::Granary : EVLIcon::Treasury), TEXT("Storage"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return float(R.Storage); });
				Col(Ic(K == EVLBuilding::Farm ? EVLIcon::Food : EVLIcon::Coin), K == EVLBuilding::Farm ? TEXT("Food") : TEXT("Gold"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return float(R.Yield); });
				Col(Ic(EVLIcon::Bow), TEXT("Archers"), 0, TEXT(""), [K](int32 Lv, const VLRules::FLevel&)
					{ return K == EVLBuilding::Castle ? float(VLRules::CastleCorners(Lv)) : (K == EVLBuilding::Tower ? float(VLRules::TowerGuards(Lv)) : 0.f); });
				Col(Ic(EVLIcon::Swords), TEXT("Damage"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return R.Damage; });
				Col(Ic(EVLIcon::Clock), TEXT("Reload"), 2, TEXT(" s"), [](int32, const VLRules::FLevel& R) { return R.Interval; });
				Col(GRange, TEXT("Range"), 1, TEXT(" m"), [](int32, const VLRules::FLevel& R) { return R.Range / 100.f; });
				if (!Troop.IsEmpty())
				{
					const float Base = VLRules::Troop(Troop).TrainSeconds;
					Col(Ic(EVLIcon::Clock), TEXT("Trains in"), 1, TEXT(" s"), [Base](int32, const VLRules::FLevel& R) { return Base / FMath::Max(R.TrainSpeed, 0.1f); });
					Stat(E, Ic(EVLIcon::RecruitFlag), TEXT("Trains"), K == EVLBuilding::Barracks ? TEXT("Swordsmen") : (K == EVLBuilding::Range ? TEXT("Archers") : TEXT("Catapults")));
				}
				Col(Ic(EVLIcon::Castle), TEXT("Castle lvl"), 0, TEXT(""), [](int32, const VLRules::FLevel& R) { return float(R.CastleLevel); });
				if (S)
				{
					Stat(E, Ic(EVLIcon::Hammer), K == EVLBuilding::Mine ? TEXT("Claimed in") : TEXT("Built in"), FString::Printf(TEXT("%s, one Builder"), *Countdown(S->Seconds)));
				}
				const FString Size = Footprint(Mesh);
				if (!Size.IsEmpty()) { Stat(E, GFoot, TEXT("Footprint"), Size); }
				return E;
			};

			// the castle's numbers and limits by its level
			FString Builders;
			const int32 CastleLevels = VLRules::NumLevels(EVLBuilding::Castle);
			for (int32 Lv = 1; Lv <= CastleLevels; ++Lv) { Builders += (Lv > 1 ? TEXT(" / ") : TEXT("")) + FString::FromInt(VLBuild::MaxBuilders(Lv)); }
			const FString CastleNote = FString::Printf(TEXT("Storage is for each of gold and food. Builders allowed, by level: %s."), *Builders);
			{
				FEntry& E = Add(EVLBuilding::Castle, CellCastle, TEXT("KINGDOM SEAT"), BDefence, TEXT("SM_Castle"),
					TEXT("The kingdom's seat: it houses troops, holds the stores, sets every limit, and trains Builders and the Spy. If it falls, the kingdom falls."), *CastleNote);
				Stat(E, Ic(EVLIcon::RecruitFlag), TEXT("Trains"), TEXT("Builders, the Spy"));
			}
			{
				FEntry& E = Add(EVLBuilding::Barracks, CellBarracks, TEXT("MILITARY"), BMilitary, TEXT("SM_BarracksYard"), nullptr, TEXT("The time to train one swordsman. It keeps training while it is raised."));
				(void)E;
			}
			Add(EVLBuilding::Range, CellRange, TEXT("MILITARY"), BMilitary, TEXT("SM_ArcheryHall"), nullptr, TEXT("The time to train one archer. It keeps training while it is raised."));
			{
				FEntry& E = Add(EVLBuilding::Workshop, CellWorkshop, TEXT("MILITARY"), BMilitary, TEXT("SM_SiegeWorkshop"), nullptr, TEXT("The time to build one catapult."));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Requires"), FString::Printf(TEXT("Castle level %d"), VLRules::WorkshopCastleLevel));
			}
			{
				FEntry& E = Add(EVLBuilding::Farm, CellFarm, TEXT("ECONOMY"), BEconomy, TEXT("SM_Farmstead_A"), nullptr, TEXT("Food is what one harvest brings in."));
				Stat(E, Ic(EVLIcon::Clock), TEXT("Harvest"), FString::Printf(TEXT("Every %s"), *Seconds(VLRules::PayoutInterval)));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Limit"), FString::Printf(TEXT("%d, +%d a castle level"), VLBuild::FarmLimitBase + VLBuild::FarmLimitPerLevel, VLBuild::FarmLimitPerLevel));
			}
			{
				FEntry& E = Add(EVLBuilding::Mine, CellMine, TEXT("ECONOMY"), BEconomy, TEXT("SM_MineCliff"), nullptr, TEXT("Gold is what one delivery brings in."));
				Stat(E, Ic(EVLIcon::Clock), TEXT("Delivery"), FString::Printf(TEXT("Every %s"), *Seconds(VLRules::PayoutInterval)));
			}
			Add(EVLBuilding::Granary, CellGranary, TEXT("ECONOMY"), BEconomy, TEXT("SM_Granary"), nullptr, TEXT("Storage is food, on top of the castle's stores. Castle lvl: the castle level that level needs."));
			Add(EVLBuilding::Treasury, CellTreasury, TEXT("ECONOMY"), BEconomy, TEXT("SM_Treasury"), nullptr, TEXT("Storage is gold, on top of the castle's stores. Castle lvl: the castle level that level needs."));
			{
				FEntry& E = Add(EVLBuilding::Tower, CellTower, TEXT("DEFENCE"), BDefence, TEXT("SM_WatchTower"), nullptr,
					TEXT("Range is from its walls. Archers: its own, on the lookout; more can man it."));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Limit"), FString::Printf(TEXT("%d to %d, by castle level"), VLBuild::TowerLimits[0], VLBuild::TowerLimits[UE_ARRAY_COUNT(VLBuild::TowerLimits) - 1]));
			}
			{
				// (Damage, Reload and Range come from its level's row, VLRules::Level: the shot's middle, a throw every
				// CatTowerReload + CatTowerWindUp, the reach from its walls)
				FEntry& E = Add(EVLBuilding::CatapultTower, CellCatapultTower, TEXT("DEFENCE"), BDefence, TEXT("SM_CatapultTower"), nullptr,
					TEXT("Its engine and crewman throw by themselves, at where the most foes stand in one blast. Range is from its walls."));
				Stat(E, GRange, TEXT("Nothing nearer than"), Metres(VLRules::CatTowerMinRange));
				Stat(E, GFoot, TEXT("Blast"), FString::Printf(TEXT("%s, full within %s"), *Metres(VLRules::CatTowerSplash), *Metres(VLRules::CatTowerCore)));
				Stat(E, Ic(EVLIcon::Hammer), TEXT("Against buildings"), Percent(VLRules::CatTowerBuildingScale));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Limit"), FString::Printf(TEXT("%d a side"), VLRules::CatTowerLimit));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Requires"), FString::Printf(TEXT("Castle level %d (as catapults)"), VLRules::CatTowerCastleLevel));
			}
			Add(EVLBuilding::Hall, CellHall, TEXT("CIVIC"), BEconomy, TEXT("SM_TownHall"), TEXT("The town's hall. It does no work of its own, but the enemy can burn it."), nullptr);
			{
				// the harbour (VLDock.h): no building of the battle's (no health, no levels); what it sells and mends
				FEntry& E = L.AddDefaulted_GetRef();
				E.Name = TEXT("Harbour"); E.Class = TEXT("MILITARY"); E.Filter = BMilitary; E.Cell = CellHarbour;
				FString Ships;
				for (const FVLShipOffer& O : UVLHarbours::Offers()) { Ships += (Ships.IsEmpty() ? TEXT("") : TEXT(", ")) + O.Name; }
				E.Blurb = FString::Printf(TEXT("The hut by the pier. It builds your ships, one at a time (%s), and mends the ones lying off it."), *Ships);
				Stat(E, Ic(EVLIcon::RecruitFlag), TEXT("Builds"), FString::Printf(TEXT("%d kinds of ship"), UVLHarbours::Offers().Num()));
				Stat(E, Ic(EVLIcon::Castle), TEXT("Fleet limit"), FString::Printf(TEXT("%d ships afloat"), UVLHarbours::MaxShips));
				Stat(E, Ic(EVLIcon::Clock), TEXT("Orders waiting"), FString::Printf(TEXT("Up to %d"), UVLHarbours::MaxQueue));
				Stat(E, Ic(EVLIcon::Coin), TEXT("Repairs"), FString::Printf(TEXT("%s gold a point of hull"), *Num(UVLHarbours::RepairGoldPerHp, 2)));
				const FString Size = Footprint(TEXT("SM_Port_Warehouse"));
				if (!Size.IsEmpty()) { Stat(E, GFoot, TEXT("Footprint"), Size); }
			}
			return L;
		}();
		return List;
	}

	bool Matches(const FEntry& E, int32 Filter, const FString& Search)
	{
		return (Filter == 0 || E.Filter == Filter) && (Search.IsEmpty() || E.Name.Contains(Search) || E.Class.Contains(Search));
	}

	/**
	 * Is every troop, ship and building of the game on the screen, with a picture? (Logged as errors when the screen
	 * first opens, and by `vl.Stats check`; Tools/check_stats.py checks the same from the sources, in the compile
	 * checks.) The game's own lists are walked: every unit kind the network can name (VLNetKinds, which a new troop
	 * must join), every building kind with a name (VLRules::Name), every ship the harbour sells. Returns how many lack.
	 */
	int32 CheckCoverage(const UTexture2D* Atlas)
	{
		TArray<FString> Lack;
		for (int32 i = 0; i < 255; ++i)
		{
			const EVLUnitKind K = EVLUnitKind(i);
			const FString Name = VLNetKinds::ToName(uint8(i));
			if (K == EVLUnitKind::Other || VLRules::KindOf(Name) != K)
			{
				continue;           // (not a kind of its own)
			}
			if (!Troops().ContainsByPredicate([K](const FEntry& E) { return E.Unit == K; }))
			{
				Lack.Add(FString::Printf(TEXT("troop %s"), *Name));
			}
		}
		for (int32 i = 1; i < 255; ++i)
		{
			const EVLBuilding K = EVLBuilding(i);
			if (FCString::Strcmp(VLRules::Name(K), TEXT("-")) != 0 && !Buildings().ContainsByPredicate([K](const FEntry& E) { return E.Building == K; }))
			{
				Lack.Add(FString::Printf(TEXT("building %s"), VLRules::Name(K)));
			}
		}
		for (const FVLShipOffer& O : UVLHarbours::Offers())
		{
			if (O.Kind > 3)
			{
				Lack.Add(FString::Printf(TEXT("ship %s (kind %d has no cell)"), *O.Name, int32(O.Kind)));
			}
		}
		if (Atlas && Atlas->GetSizeX() > 0)
		{
			const int32 Rows = FMath::Max(1, FMath::RoundToInt(float(Atlas->GetSizeY()) / (float(Atlas->GetSizeX()) / AtlasCols)));
			if (Rows * AtlasCols < NumCells)
			{
				Lack.Add(FString::Printf(TEXT("the atlas: %d rows for %d cells (python Tools/codex_atlas.py, then import it)"), Rows, int32(NumCells)));
			}
		}
		for (const FString& L : Lack)
		{
			UE_LOG(LogSovereignRealms, Error, TEXT("STATS: no card for %s: add it to VLHUDStats.cpp, its clean render to Tools/codex_atlas.py's CELLS and ECell (README: Stats)"), *L);
		}
		return Lack.Num();
	}

	FAutoConsoleCommandWithWorldAndArgs CmdStats(TEXT("vl.Stats"),
		TEXT("vl.Stats check | find [text] | <troops|buildings> [filter] [entry] [level]: the Stats screen's search text, or its tab, filter chip, picked entry and building level (open it with vl.Menu stats)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0 && Args[0].Equals(TEXT("check"), ESearchCase::IgnoreCase))
			{
				const FString Path(TEXT("/Game/Voxel/UI/T_UI_CodexPortraits.T_UI_CodexPortraits"));
				const UTexture2D* Atlas = FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)) ? LoadObject<UTexture2D>(nullptr, *Path) : nullptr;
				const int32 Missing = CheckCoverage(Atlas);
				UE_LOG(LogSovereignRealms, Display, TEXT("stats check: %d troops and ships, %d buildings, %d cells; %s"), Troops().Num(), Buildings().Num(), int32(NumCells),
					Missing ? *FString::Printf(TEXT("%d WITHOUT A CARD (the errors above)"), Missing) : TEXT("every troop, ship and building has its card"));
				return;
			}
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			AVLHUD* HUD = PC ? Cast<AVLHUD>(PC->GetHUD()) : nullptr;
			if (!HUD || Args.Num() == 0)
			{
				return;
			}
			if (Args[0].Equals(TEXT("find"), ESearchCase::IgnoreCase))
			{
				HUD->SetStatsSearch(Args.Num() > 1 ? Args[1] : FString());
				return;
			}
			auto Int = [&Args](int32 i, int32 Default) { return Args.IsValidIndex(i) ? FCString::Atoi(*Args[i]) : Default; };
			HUD->SetStatsView(Args[0].StartsWith(TEXT("b"), ESearchCase::IgnoreCase) ? 1 : 0, Int(1, 0), Int(2, -1), Int(3, 0));
		}));
}

void AVLHUD::SetStatsSearch(const FString& InText)
{
	StatsSearch = InText.Left(24);
	StatsPage[0] = StatsPage[1] = 0;
}

void AVLHUD::SetStatsView(int32 Tab, int32 Filter, int32 Pick, int32 Level)
{
	StatsTab = FMath::Clamp(Tab, 0, 1);
	StatsFilter[StatsTab] = FMath::Clamp(Filter, 0, StatsTab == 0 ? int32(UE_ARRAY_COUNT(TroopFilters)) - 1 : int32(UE_ARRAY_COUNT(BuildingFilters)) - 1);
	StatsPage[StatsTab] = 0;
	const int32 Count = (StatsTab == 0 ? Troops() : Buildings()).Num();
	if (Pick >= 0)
	{
		StatsPick[StatsTab] = FMath::Clamp(Pick, 0, Count - 1);
		bStatsDetail = true;
		StatsMove = 0;
	}
	bStatsLevelSet = Level > 0;
	if (Level > 0) { StatsLevel = Level; }
}

// ------------------------------------------------------------------------------------------------ primitives

void AVLHUD::RoundBox(const FBox2D& Box, float Radius, const FLinearColor& FillColor, const FLinearColor& Edge, float EdgeW)
{
	const float X0 = FMath::RoundToFloat(Box.Min.X), Y0 = FMath::RoundToFloat(Box.Min.Y);
	const float W0 = FMath::RoundToFloat(Box.Max.X) - X0, H0 = FMath::RoundToFloat(Box.Max.Y) - Y0;
	if (W0 <= 0.f || H0 <= 0.f)
	{
		return;
	}
	// (2026-12-07: the edge is a ring round the fill, not a shape under it, so a see-through fill keeps its own colour:
	// every panel, button and chip of the interface is one of these)
	const bool bOwn = RectBatch == nullptr;
	if (bOwn) { BeginRects(); }
	const FLinearColor LinFill = Linear(FillColor);
	const FLinearColor LinEdge = Linear(Edge);
	const float T = Edge.A > 0.f ? FMath::Clamp(FMath::RoundToFloat(EdgeW), 0.f, FMath::FloorToFloat(FMath::Min(W0, H0) * 0.5f)) : 0.f;
	const int32 No = FMath::Clamp(FMath::RoundToInt(FMath::Min3(Radius, W0 * 0.5f, H0 * 0.5f)), 0, 64);
	const int32 Ni = FMath::Max(No - int32(T), 0);
	// (a quarter circle in pixel rows: how far row i of a corner of radius N stands in from the box's side)
	auto In = [](int32 N, int32 i)
	{
		const float D = float(N) - (i + 0.5f);
		return i < N ? FMath::Max(FMath::CeilToFloat(float(N) - FMath::Sqrt(FMath::Max(float(N * N) - D * D, 0.f)) - 0.25f), 0.f) : 0.f;
	};
	const int32 Rows = FMath::Min(FMath::Max(No, int32(T)), FMath::FloorToInt(H0 * 0.5f));
	for (int32 d = 0; d < Rows; ++d)
	{
		const float Io = In(No, d);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Y = Side == 0 ? Y0 + d : Y0 + H0 - 1.f - d;
			if (d < int32(T))
			{
				RectLinear(X0 + Io, Y, W0 - 2.f * Io, 1.f, LinEdge);
				continue;
			}
			const float Ii = FMath::Max(T + In(Ni, d - int32(T)), Io);
			if (T > 0.f)
			{
				RectLinear(X0 + Io, Y, Ii - Io, 1.f, LinEdge);
				RectLinear(X0 + W0 - Ii, Y, Ii - Io, 1.f, LinEdge);
			}
			RectLinear(X0 + Ii, Y, W0 - 2.f * Ii, 1.f, LinFill);
		}
	}
	const float MidH = H0 - 2.f * Rows;
	if (MidH > 0.f)
	{
		if (T > 0.f)
		{
			RectLinear(X0, Y0 + Rows, T, MidH, LinEdge);
			RectLinear(X0 + W0 - T, Y0 + Rows, T, MidH, LinEdge);
		}
		RectLinear(X0 + T, Y0 + Rows, W0 - 2.f * T, MidH, LinFill);
	}
	if (bOwn) { EndRects(); }
}

void AVLHUD::StatIcon(int32 Which, float X, float Y, float Size, const FLinearColor& Tint)
{
	if (Which >= 0)
	{
		Icon(EVLIcon(Which), X, Y, Size, Tint);
		return;
	}
	const int32 G = -Which - 1;
	if (G >= int32(UE_ARRAY_COUNT(Glyphs)))
	{
		return;
	}
	const FGlyph& Gl = Glyphs[G];
	// its cells fill the icon's square (each rectangle's edges on whole pixels), centred in it
	const float Px = FMath::Max(1.f, Size / FMath::Max(Gl.W, Gl.H));
	const float OX = FMath::RoundToFloat(X + (Size - Px * Gl.W) * 0.5f), OY = FMath::RoundToFloat(Y + (Size - Px * Gl.H) * 0.5f);
	BeginRects();
	for (int32 r = 0; r < Gl.H; ++r)
	{
		const char* Row = Gl.Rows[r];
		for (int32 c = 0; c < Gl.W; )
		{
			if (Row[c] != 'X') { ++c; continue; }
			int32 e = c;
			while (e < Gl.W && Row[e] == 'X') { ++e; }
			const float X0 = FMath::RoundToFloat(OX + c * Px), Y0 = FMath::RoundToFloat(OY + r * Px);
			Rect(X0, Y0, FMath::RoundToFloat(OX + e * Px) - X0, FMath::RoundToFloat(OY + (r + 1) * Px) - Y0, Tint);
			c = e;
		}
	}
	EndRects();
}

void AVLHUD::StatsPortrait(int32 Cell, const FBox2D& In, float Alpha)
{
	if (!StatsAtlas || StatsAtlas->GetSizeX() <= 0)
	{
		return;
	}
	const float CellPx = float(StatsAtlas->GetSizeX()) / AtlasCols;
	const float Rows = FMath::Max(1.f, FMath::RoundToFloat(float(StatsAtlas->GetSizeY()) / CellPx));
	const float S = FMath::RoundToFloat(FMath::Min(In.GetSize().X, In.GetSize().Y));
	const float X = FMath::RoundToFloat((In.Min.X + In.Max.X - S) * 0.5f), Y = FMath::RoundToFloat(In.Max.Y - S);
	DrawTexture(StatsAtlas, X, Y, S, S, float(Cell % AtlasCols) / AtlasCols, float(Cell / AtlasCols) / Rows, 1.f / AtlasCols, 1.f / Rows, FLinearColor(1.f, 1.f, 1.f, Alpha), BLEND_Translucent);
}

float AVLHUD::WrapText(const FString& String, float X, float Y, float W, float Pixels, const FLinearColor& Color, float LineH, int32 Weight)
{
	TArray<FString> Words;
	String.ParseIntoArray(Words, TEXT(" "), true);
	FString Line;
	float Used = 0.f;
	for (const FString& Word : Words)
	{
		const FString Try = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
		if (!Line.IsEmpty() && TextSize(Try, Pixels, Weight).X > W)
		{
			Text(Line, X, Y + Used, Pixels, Color, AlignLeft, Weight);
			Used += LineH;
			Line = Word;
		}
		else
		{
			Line = Try;
		}
	}
	if (!Line.IsEmpty())
	{
		Text(Line, X, Y + Used, Pixels, Color, AlignLeft, Weight);
		Used += LineH;
	}
	return Used;
}

// ------------------------------------------------------------------------------------------------ the keys

void AVLHUD::StatsInput(APlayerController* PC)
{
	if (!PC)
	{
		return;
	}
	auto Key = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl) || PC->IsInputKeyDown(EKeys::LeftCommand) || PC->IsInputKeyDown(EKeys::RightCommand);
	// the search: letters and a space (names have no digits: 1-7 pick a building's level)
	static const FKey Letters[26] = { EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L, EKeys::M,
		EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z };
	FString Typed = StatsSearch;
	for (int32 c = 0; c < 26; ++c)
	{
		if (Key(Letters[c]) && !bCtrl && Typed.Len() < 24) { Typed.AppendChar(TCHAR((Typed.IsEmpty() ? 'A' : 'a') + c)); }
	}
	if (Key(EKeys::SpaceBar) && !Typed.IsEmpty() && Typed.Len() < 24) { Typed.AppendChar(TEXT(' ')); }
	if (Key(EKeys::BackSpace) && Typed.Len() > 0) { Typed.LeftChopInline(1); }
	if (Key(EKeys::Delete)) { Typed.Reset(); }
	if (Typed != StatsSearch) { SetStatsSearch(Typed); }

	if (Key(EKeys::Tab)) { Click(); StatsTab = 1 - StatsTab; bStatsLevelSet = false; }
	if (Key(EKeys::Right)) { StatsMove = 1; }
	if (Key(EKeys::Left)) { StatsMove = -1; }
	if (Key(EKeys::Down)) { StatsMove = 100; }
	if (Key(EKeys::Up)) { StatsMove = -100; }
	if (Key(EKeys::PageDown) || Key(EKeys::MouseScrollDown)) { ++StatsPage[StatsTab]; }       // (clamped where it is drawn)
	if (Key(EKeys::PageUp) || Key(EKeys::MouseScrollUp)) { --StatsPage[StatsTab]; }
	if (Key(EKeys::Enter)) { Click(); bStatsDetail = !bStatsDetail; }
	static const FKey Digits[7] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven };
	for (int32 d = 0; d < 7 && StatsTab == 1; ++d)
	{
		if (Key(Digits[d])) { StatsLevel = d + 1; bStatsLevelSet = true; }
	}
}

// ------------------------------------------------------------------------------------------------ the screen

void AVLHUD::DrawStatsPanel(float CentreX)
{
	if (!bStatsAtlasTried)
	{
		bStatsAtlasTried = true;
		const FString Path(TEXT("/Game/Voxel/UI/T_UI_CodexPortraits.T_UI_CodexPortraits"));
		StatsAtlas = FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)) ? LoadObject<UTexture2D>(nullptr, *Path) : nullptr;
		UE_LOG(LogSovereignRealms, Log, TEXT("stats: %d troops and ships, %d buildings; pictures %s"), Troops().Num(), Buildings().Num(), StatsAtlas ? TEXT("loaded") : TEXT("MISSING (Tools/codex_atlas.py)"));
		CheckCoverage(StatsAtlas);
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	const bool bMatch = Base == EVLScreen::Pause && Battle != nullptr;      // (over the pause menu: a match is on)
	const int32 Me = UVLBattle::Mine();
	const bool bTroops = StatsTab == 0;
	const TArray<FEntry>& All = bTroops ? Troops() : Buildings();
	int32& Filter = StatsFilter[StatsTab];
	int32& Page = StatsPage[StatsTab];
	int32& Pick = StatsPick[StatsTab];

	// what the filter and the search leave
	TArray<int32> Shown;
	for (int32 i = 0; i < All.Num(); ++i)
	{
		if (Matches(All[i], Filter, StatsSearch)) { Shown.Add(i); }
	}
	if (Shown.Num() > 0 && !Shown.Contains(Pick))
	{
		Pick = Shown[0];
		bStatsLevelSet = false;
	}
	const int32 Cols = bTroops ? 3 : 2, PerPage = Cols * 2;
	// the keys' step through the cards
	if (StatsMove != 0 && Shown.Num() > 0)
	{
		const int32 At = FMath::Max(Shown.Find(Pick), 0);
		const int32 To = FMath::Clamp(At + (FMath::Abs(StatsMove) == 100 ? FMath::Sign(StatsMove) * Cols : StatsMove), 0, Shown.Num() - 1);
		if (To != At) { Click(); bStatsLevelSet = false; }
		Pick = Shown[To];
		Page = To / PerPage;
		bStatsDetail = true;
	}
	StatsMove = 0;
	const int32 Pages = FMath::Max(1, (Shown.Num() + PerPage - 1) / PerPage);
	Page = FMath::Clamp(Page, 0, Pages - 1);
	const bool bPicked = Shown.Contains(Pick);
	const bool bDetail = bStatsDetail && bPicked;

	// the match's own: how many of each kind the player has, and each building kind's own (the one selected in the
	// match if it is of the kind, else the one raised highest)
	TMap<EVLUnitKind, int32> UnitCount;
	int32 UnitsMine = 0, BuildingsMine = 0;
	struct FOwned { int32 Count = 0; const FVLBuildingState* Best = nullptr; };
	TMap<EVLBuilding, FOwned> Owned;
	if (bMatch)
	{
		for (const AVLKing* Un : UnitsThisFrame().Live)
		{
			if (Un->Team == Me && !Un->bTowerGuard)
			{
				++UnitCount.FindOrAdd(Un->KindId());
				++UnitsMine;
			}
		}
		const AActor* Sel = SelectedBuilding();
		for (const FVLBuildingState& B : Battle->GetBuildings())
		{
			if (B.Team != Me || !B.IsAlive() || B.Kind == EVLBuilding::None) { continue; }
			FOwned& O = Owned.FindOrAdd(B.Kind);
			++O.Count;
			++BuildingsMine;
			if (!O.Best || B.Actor.Get() == Sel || (O.Best->Actor.Get() != Sel && B.Level > O.Best->Level)) { O.Best = &B; }
		}
	}

	// ---- the layout: the list and, beside it, the picked one's panel (design units; a smaller view: drawn smaller)
	const float TotalW = 1740.f, TotalH = 1040.f, GapW = 10.f;
	const FFit Fit(*this, FitScale(TotalW, TotalH));
	const float ListW = U(!bDetail ? 1130.f : (bTroops ? 1130.f : 1000.f));
	const float DetailW = bDetail ? U(TotalW) - ListW - U(GapW) : 0.f;
	const float AllW = ListW + (bDetail ? U(GapW) + DetailW : 0.f), H = U(TotalH);
	const float X = PanelX(CentreX, AllW), Y = FMath::RoundToFloat(FMath::Max((View.Y - H) * 0.5f, U(8.f)));
	const float E1 = FMath::Max(1.f, U(1.f)), E2 = FMath::Max(1.f, U(2.f));

	auto PillButton = [this, E1](const FBox2D& Box, uint32 Id, const FString& Label, int32 Style, float Pixels, bool bEnabled = true) -> FBtn
	{
		// Style 0: dark with a thin edge; 1: gold (the open tab, the main button); 2: green (the open filter)
		const FBtn B = Button(Box, Id, bEnabled);
		const float R = (Box.Max.Y - Box.Min.Y) * 0.5f;
		const FBox2D Down(Box.Min + FVector2D(0.f, B.bHeld ? E1 : 0.f), Box.Max + FVector2D(0.f, B.bHeld ? E1 : 0.f));
		if (Style == 1)
		{
			RoundBox(Down, R, bEnabled ? FMath::Lerp(PillGold, GoldBright, B.Hot * 0.5f) : FLinearColor(0.30f, 0.27f, 0.20f, 1.f), bEnabled ? GoldBright : A(Bronze, 0.8f), E1);
			TextIn(Down, Label, Pixels, bEnabled ? Ink : FLinearColor(0.10f, 0.09f, 0.07f, 1.f), AlignCentre, Bold, 0.f, false);
		}
		else if (Style == 2)
		{
			RoundBox(Down, R, FMath::Lerp(ChipGreen, FLinearColor(0.42f, 0.48f, 0.21f, 1.f), B.Hot), FLinearColor(0.50f, 0.56f, 0.26f, 1.f), E1);
			TextIn(Down, Label, Pixels, FLinearColor::White, AlignCentre, Bold);
		}
		else
		{
			RoundBox(Down, R, FMath::Lerp(FieldCol, CardHot, B.Hot), FMath::Lerp(FieldEdge, Gold, B.Hot), E1);
			TextIn(Down, Label, Pixels, bEnabled ? FMath::Lerp(Parchment, GoldBright, B.Hot) : DimInk, AlignCentre, Regular);
		}
		if (B.bClicked) { Click(); }
		return B;
	};
	auto HealthBar = [this](float BX, float BY, float BW, float BH, float Frac)
	{
		RoundBox(FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + BH)), BH * 0.5f, FLinearColor(0.02f, 0.025f, 0.018f, 1.f));
		const float FW = FMath::Max(BH, FMath::RoundToFloat(BW * FMath::Clamp(Frac, 0.f, 1.f)));
		RoundBox(FBox2D(FVector2D(BX, BY), FVector2D(BX + FW, BY + BH)), BH * 0.5f, Frac >= 0.999f ? HealthGreen : Health(Frac));
	};

	// =================================================================================== the list
	{
		const FBox2D Box(FVector2D(X, Y), FVector2D(X + ListW, Y + H));
		RoundBox(FBox2D(Box.Min + FVector2D(E2, 2.f * E2), Box.Max + FVector2D(E2, 2.f * E2)), U(22.f), FLinearColor(0.f, 0.f, 0.f, 0.45f));
		RoundBox(Box, U(22.f), PanelCol, PanelEdge, E2);
		const float L = X + U(44.f), R = X + ListW - U(44.f);
		// the crest line: crown, the game's name, a hairline, the close button
		Icon(EVLIcon::Crown, L, Y + U(28.f), U(36.f));
		const float NameW = Text(TEXT("SOVEREIGN REALMS"), L + U(54.f), Y + U(33.f), U(23.f), Parchment, AlignLeft, Bold, U(2.5f));
		Fill(L + U(54.f) + NameW + U(26.f), Y + U(47.f), R - U(58.f) - (L + U(54.f) + NameW + U(26.f)), E1, A(Gold, 0.7f));
		{
			const FBox2D Close(FVector2D(R - U(40.f), Y + U(26.f)), FVector2D(R, Y + U(66.f)));
			const FBtn B = Button(Close, VLId::Stats + 0);
			RoundBox(Close, U(10.f), FMath::Lerp(FieldCol, CardHot, B.Hot), FMath::Lerp(FieldEdge, Gold, B.Hot), E1);
			StatIcon(GClose, Close.Min.X + U(11.f), Close.Min.Y + U(11.f), U(18.f), FMath::Lerp(Parchment, GoldBright, B.Hot));
			if (B.bClicked) { Click(); OpenSub(EVLScreen::Settings); return; }
		}
		Text(bTroops ? TEXT("Your army") : TEXT("Your kingdom"), L - U(2.f), Y + U(74.f), U(62.f), FLinearColor(0.97f, 0.94f, 0.86f, 1.f), AlignLeft, Bold);
		Text(bTroops ? TEXT("Every unit. At your command.") : TEXT("Build. Strengthen. Endure."), L, Y + U(150.f), U(24.f), Soft);
		{
			// the tally: in a match the player's own, else what the game has
			const FString Tally = bMatch ? FString::Printf(TEXT("%d units   |   %d buildings"), UnitsMine, BuildingsMine)
				: FString::Printf(TEXT("%d troops and ships   |   %d buildings"), Troops().Num(), Buildings().Num());
			Text(Tally, R, Y + U(112.f), U(21.f), Parchment, AlignRight);
		}
		// the tabs and the search box
		float TY = Y + U(198.f);
		for (int32 t = 0; t < 2; ++t)
		{
			const FBox2D Tab(FVector2D(L - U(6.f) + t * U(188.f), TY), FVector2D(L - U(6.f) + t * U(188.f) + U(178.f), TY + U(50.f)));
			if (PillButton(Tab, VLId::Stats + 2 + t, t == 0 ? TEXT("Troops") : TEXT("Buildings"), StatsTab == t ? 1 : 0, U(22.f)).bClicked && StatsTab != t)
			{
				StatsTab = t;
				bStatsLevelSet = false;
			}
		}
		{
			const FBox2D Field(FVector2D(R - U(bTroops || !bDetail ? 420.f : 380.f), TY + U(2.f)), FVector2D(R, TY + U(48.f)));
			RoundBox(Field, U(10.f), FieldCol, StatsSearch.IsEmpty() ? FieldEdge : Gold, E1);
			StatIcon(GSearch, Field.Min.X + U(18.f), Field.Min.Y + U(12.f), U(22.f), Parchment);
			const float TX = Field.Min.X + U(56.f);
			if (StatsSearch.IsEmpty())
			{
				TextIn(FBox2D(FVector2D(TX, Field.Min.Y), Field.Max), bTroops ? TEXT("Find a unit...") : TEXT("Find a building..."), U(19.f), A(Soft, 0.8f), AlignLeft);
			}
			else
			{
				const float SW = TextIn(FBox2D(FVector2D(TX, Field.Min.Y), Field.Max), StatsSearch, U(19.f), Parchment, AlignLeft);
				if (FMath::Fmod(float(Now), 1.f) < 0.55f) { Fill(TX + SW + U(2.f), Field.Min.Y + U(11.f), E2, Field.GetSize().Y - U(22.f), GoldBright); }
				const FBox2D Clear(FVector2D(Field.Max.X - U(42.f), Field.Min.Y + U(4.f)), FVector2D(Field.Max.X - U(4.f), Field.Max.Y - U(4.f)));
				const FBtn B = Button(Clear, VLId::Stats + 4);
				StatIcon(GClose, Clear.Min.X + U(12.f), Clear.Min.Y + U(12.f), U(14.f), FMath::Lerp(Soft, GoldBright, B.Hot));
				if (B.bClicked) { Click(); SetStatsSearch(FString()); }
			}
		}
		// the filter chips
		TY = Y + U(266.f);
		{
			const int32 NumFilters = bTroops ? UE_ARRAY_COUNT(TroopFilters) : UE_ARRAY_COUNT(BuildingFilters);
			float CX = L - U(6.f);
			for (int32 f = 0; f < NumFilters; ++f)
			{
				const TCHAR* Name = bTroops ? TroopFilters[f] : BuildingFilters[f];
				const float CW = FMath::Max(U(88.f), TextSize(Name, U(18.f), Regular).X + U(52.f));
				const FBox2D Chip(FVector2D(CX, TY), FVector2D(CX + CW, TY + U(42.f)));
				if (PillButton(Chip, VLId::Stats + 10 + f, Name, Filter == f ? 2 : 0, U(18.f)).bClicked) { Filter = f; Page = 0; }
				CX += CW + U(10.f);
			}
		}
		// the cards
		const float GridY = Y + U(330.f), GridB = Y + H - U(108.f), CardGap = U(14.f);
		const float CardW = FMath::FloorToFloat((R + U(6.f) - (L - U(6.f)) - (Cols - 1) * CardGap) / Cols), CardH = FMath::FloorToFloat((GridB - GridY - CardGap) / 2.f);
		for (int32 n = 0; n < PerPage; ++n)
		{
			const int32 At = Page * PerPage + n;
			if (!Shown.IsValidIndex(At)) { break; }
			const int32 Index = Shown[At];
			const FEntry& En = All[Index];
			const float CX = L - U(6.f) + (n % Cols) * (CardW + CardGap), CY = GridY + (n / Cols) * (CardH + CardGap);
			const FBox2D Card(FVector2D(CX, CY), FVector2D(CX + CardW, CY + CardH));
			const bool bOn = Index == Pick && bDetail;
			const FBtn B = Button(Card, VLId::Stats + 40 + Index);
			RoundBox(Card, U(16.f), FMath::Lerp(CardCol, CardHot, bOn ? 1.f : B.Hot), bOn ? GoldBright : FMath::Lerp(CardEdge, Gold, B.Hot), bOn ? FMath::Max(2.f, U(2.5f)) : E1);
			StatsPortrait(En.Cell, FBox2D(FVector2D(CX + U(10.f), CY + U(8.f)), FVector2D(CX + CardW - U(10.f), CY + CardH - U(64.f))));
			const float TL = CX + U(26.f), TR = CX + CardW - U(24.f);
			Text(En.Name, TL, Card.Max.Y - U(104.f), U(27.f), FLinearColor(0.97f, 0.94f, 0.86f, 1.f), AlignLeft, Bold);
			Text(En.Class, TL, Card.Max.Y - U(68.f), U(14.f), ClassCol, AlignLeft, Bold, U(1.5f));
			// the badge: a troop's count in the match; a building's level of its levels
			FString Badge;
			float Hp = En.Health, HpNow = En.Health;
			if (bTroops && bMatch && En.Unit != EVLUnitKind::Unknown)
			{
				Badge = FString::Printf(TEXT("x%d"), UnitCount.FindRef(En.Unit));
			}
			else if (!bTroops && En.Building != EVLBuilding::None)
			{
				const FOwned* O = bMatch ? Owned.Find(En.Building) : nullptr;
				if (O && O->Best)
				{
					Badge = En.Levels > 1 ? FString::Printf(TEXT("LEVEL %d / %d"), O->Best->Level, En.Levels) : FString();
					Hp = O->Best->MaxHealth; HpNow = O->Best->Health;
					if (O->Count > 1) { Badge = Badge.IsEmpty() ? FString::Printf(TEXT("x%d"), O->Count) : FString::Printf(TEXT("x%d   %s"), O->Count, *Badge); }
				}
				else if (En.Levels > 1)
				{
					Badge = FString::Printf(TEXT("%d LEVELS"), En.Levels);
				}
			}
			if (!Badge.IsEmpty())
			{
				const float BW = TextSize(Badge, U(15.f), Bold, U(0.5f)).X + U(24.f);
				const FBox2D Bd(FVector2D(TR - BW, Card.Max.Y - U(98.f)), FVector2D(TR, Card.Max.Y - U(66.f)));
				RoundBox(Bd, U(9.f), FLinearColor(0.07f, 0.07f, 0.05f, 1.f), A(Gold, 0.85f), E1);
				TextIn(Bd, Badge, U(15.f), Parchment, AlignCentre, Bold, U(0.5f), false);
			}
			if (Hp > 0.f)
			{
				const FString HpText = bMatch && !bTroops && HpNow < Hp ? FString::Printf(TEXT("%s / %s"), *Num(HpNow), *Num(Hp)) : Num(Hp);
				const float HW = TextSize(HpText, U(17.f), Regular).X;
				StatIcon(GHeart, TL, Card.Max.Y - U(40.f), U(18.f), FLinearColor(0.80f, 0.74f, 0.60f, 1.f));
				HealthBar(TL + U(28.f), Card.Max.Y - U(35.f), TR - HW - U(14.f) - (TL + U(28.f)), U(8.f), HpNow / Hp);
				Text(HpText, TR, Card.Max.Y - U(42.f), U(17.f), Parchment, AlignRight);
			}
			if (B.bClicked)
			{
				Click();
				if (Pick != Index) { bStatsLevelSet = false; }
				Pick = Index;
				bStatsDetail = true;
			}
		}
		if (Shown.Num() == 0)
		{
			TextIn(FBox2D(FVector2D(L, GridY), FVector2D(R, GridB)), FString::Printf(TEXT("Nothing is called \"%s\" here."), *StatsSearch), U(22.f), Soft, AlignCentre);
		}
		// the foot: what is shown, and the pages
		Fill(L, Y + H - U(96.f), R - L, E1, A(Gold, 0.45f));
		const int32 OnPage = FMath::Clamp(Shown.Num() - Page * PerPage, 0, PerPage);
		Text(FString::Printf(TEXT("Showing %d of %d %s"), OnPage, Shown.Num(), bTroops ? TEXT("troop types") : TEXT("building types")), L, Y + H - U(70.f), U(20.f), Soft);
		{
			const float BS = U(40.f), BG = U(8.f);
			float PX = R - (Pages + 2) * BS - (Pages + 1) * BG;
			for (int32 p = -1; p <= Pages; ++p)
			{
				const FBox2D Pb(FVector2D(PX, Y + H - U(78.f)), FVector2D(PX + BS, Y + H - U(78.f) + BS));
				PX += BS + BG;
				const bool bArrow = p < 0 || p == Pages;
				const bool bCan = !bArrow || (p < 0 ? Page > 0 : Page < Pages - 1);
				const FBtn B = Button(Pb, bArrow ? VLId::Stats + (p < 0 ? 20 : 21) : VLId::Stats + 22 + p, bCan);
				const bool bOn = !bArrow && p == Page;
				if (bArrow || bOn)
				{
					RoundBox(Pb, U(8.f), FMath::Lerp(FieldCol, CardHot, B.Hot), bOn ? GoldBright : (bCan ? FMath::Lerp(A(Gold, 0.7f), GoldBright, B.Hot) : CardEdge), bOn ? E2 : E1);
				}
				if (bArrow) { StatIcon(p < 0 ? GLeft : GRight, Pb.Min.X + U(11.f), Pb.Min.Y + U(11.f), U(18.f), bCan ? Parchment : A(DimInk, 0.5f)); }
				else { TextIn(Pb, FString::FromInt(p + 1), U(19.f), bOn ? GoldBright : FMath::Lerp(Parchment, GoldBright, B.Hot), AlignCentre, bOn ? Bold : Regular); }
				if (B.bClicked) { Click(); Page = bArrow ? Page + (p < 0 ? -1 : 1) : p; }
			}
		}
	}
	if (!bDetail)
	{
		return;
	}

	// =================================================================================== the picked one's panel
	const FEntry& En = All[Pick];
	const float DX = X + ListW + U(GapW);
	const FBox2D Box(FVector2D(DX, Y), FVector2D(DX + DetailW, Y + H));
	RoundBox(FBox2D(Box.Min + FVector2D(E2, 2.f * E2), Box.Max + FVector2D(E2, 2.f * E2)), U(22.f), FLinearColor(0.f, 0.f, 0.f, 0.45f));
	RoundBox(Box, U(22.f), PanelCol, PanelEdge, E2);
	const float L = DX + U(36.f), R = DX + DetailW - U(36.f);
	const FLinearColor White(0.97f, 0.94f, 0.86f, 1.f);
	{
		const FBox2D Close(FVector2D(R - U(36.f), Y + U(26.f)), FVector2D(R + U(4.f), Y + U(66.f)));
		const FBtn B = Button(Close, VLId::Stats + 1);
		StatIcon(GClose, Close.Min.X + U(9.f), Close.Min.Y + U(9.f), U(22.f), FMath::Lerp(Parchment, GoldBright, B.Hot));
		if (B.bClicked) { Click(); bStatsDetail = false; return; }
	}
	// a cell of the numbers' grid: icon, label, value
	auto StatCell = [this, E1, White](const FBox2D& C, const FStat& S)
	{
		RoundBox(C, U(8.f), FLinearColor(0.085f, 0.090f, 0.068f, 1.f), FieldEdge, E1);
		const float IS = U(26.f);
		StatIcon(S.Icon, C.Min.X + U(14.f), FMath::RoundToFloat((C.Min.Y + C.Max.Y - IS) * 0.5f), IS, FLinearColor(0.86f, 0.80f, 0.66f, 1.f));
		const float TX = C.Min.X + U(54.f), Room = C.Max.X - TX - U(8.f);
		Text(S.Label, TX, C.Min.Y + U(6.f), U(14.f), Soft);
		const float K = FMath::Clamp(Room / FMath::Max(TextSize(S.Value, U(18.f), Bold).X, 1.f), 0.6f, 1.f);       // (a long value: smaller, inside its cell)
		Text(S.Value, TX, C.Min.Y + U(25.f) + FMath::RoundToFloat(U(18.f) * (1.f - K) * 0.5f), U(18.f) * K, White, AlignLeft, Bold);
	};
	const FOwned* Own = (!bTroops && bMatch) ? Owned.Find(En.Building) : nullptr;
	const FVLBuildingState* Mine = Own ? Own->Best : nullptr;

	if (bTroops)
	{
		Text(En.Name, L, Y + U(22.f), U(50.f), White, AlignLeft, Bold);
		Text(En.Class, L, Y + U(84.f), U(18.f), ClassCol, AlignLeft, Bold, U(2.f));
		if (bMatch && En.Unit != EVLUnitKind::Unknown)
		{
			const int32 N = UnitCount.FindRef(En.Unit);
			RoundBox(FBox2D(FVector2D(L, Y + U(118.f)), FVector2D(L + U(14.f), Y + U(132.f))), U(7.f), N > 0 ? HealthGreen : DimInk);
			Text(N > 0 ? FString::Printf(TEXT("%d in your army"), N) : FString(TEXT("None in your army")), L + U(24.f), Y + U(113.f), U(18.f), Parchment);
		}
		StatsPortrait(En.Cell, FBox2D(FVector2D(L, Y + U(96.f)), FVector2D(R, Y + U(410.f))));
		float CY = Y + U(424.f);
		StatIcon(GHeart, L, CY + U(2.f), U(22.f), FLinearColor(0.86f, 0.80f, 0.66f, 1.f));
		Text(TEXT("Health"), L + U(34.f), CY, U(19.f), Parchment);
		Text(Num(En.Health), R, CY, U(19.f), Parchment, AlignRight);
		HealthBar(L, CY + U(32.f), R - L, U(12.f), 1.f);
		CY += U(62.f);
		const float CG = U(8.f), CW = FMath::FloorToFloat((R - L - CG) * 0.5f), CH = U(54.f);
		for (int32 i = 0; i < FMath::Min(En.Stats.Num(), 12); ++i)
		{
			const float SX = L + (i % 2) * (CW + CG), SY = CY + (i / 2) * (CH + CG);
			StatCell(FBox2D(FVector2D(SX, SY), FVector2D(SX + CW, SY + CH)), En.Stats[i]);
		}
		CY += ((FMath::Min(En.Stats.Num(), 12) + 1) / 2) * (CH + CG) + U(6.f);
		Fill(L, CY, R - L, E1, A(Gold, 0.45f));
		WrapText(En.Blurb, L, CY + U(12.f), R - L, U(18.f), Soft, U(25.f));
		// in a match: Find (the overview goes to one of them and selects it)
		if (bMatch && En.Unit != EVLUnitKind::Unknown)
		{
			AVLKing* Found = nullptr;
			for (AVLKing* Un : UnitsThisFrame().Live)
			{
				if (Un->Team == Me && Un->KindId() == En.Unit && !Un->bTowerGuard) { Found = Un; break; }
			}
			const FBox2D Find(FVector2D(L, Y + H - U(82.f)), FVector2D(R, Y + H - U(30.f)));
			if (PillButton(Find, VLId::Stats + 81, TEXT("Find unit"), 1, U(22.f), Found != nullptr).bClicked && Found && King)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("stats: find %s"), *Found->GetDisplayName());
				SetScreen(EVLScreen::None);
				King->LookAt(Found->GetActorLocation(), -1.f, MAX_flt);
				King->SetSelected(Found);
				if (UVLCommand* Command = UVLCommand::Get(this)) { Command->Select({ Found }); }
			}
		}
		return;
	}

	// ---- a building: its picture, level and state; the levels; what a level adds and costs; its fixed numbers
	const int32 Current = Mine ? Mine->Level : 0;       // (0: no level of its own to show: the title screen, or none built)
	if (!bStatsLevelSet)
	{
		StatsLevel = Current > 0 ? FMath::Min(Current + 1, En.Levels) : 1;      // (in a match: the next level, as the mock-up previews it)
	}
	const int32 Lv = FMath::Clamp(StatsLevel, 1, En.Levels);
	{
		const float SideW = U(190.f);
		StatsPortrait(En.Cell, FBox2D(FVector2D(L + U(120.f), Y + U(40.f)), FVector2D(R - SideW, Y + U(278.f))));
		Text(En.Name, L, Y + U(22.f), U(50.f), White, AlignLeft, Bold);         // (over the picture, as on the cards)
		Text(En.Class, L, Y + U(84.f), U(18.f), ClassCol, AlignLeft, Bold, U(2.f));
		const float SX = R - SideW + U(14.f);
		Fill(SX - U(18.f), Y + U(116.f), E1, U(120.f), A(Gold, 0.45f));
		if (bMatch)
		{
			if (En.Building != EVLBuilding::None)
			{
				Text(!Mine ? TEXT("Not built") : (En.Levels > 1 ? TEXT("Current level") : TEXT("In your kingdom")), SX, Y + U(112.f), U(19.f), Parchment);
			}
			if (Mine && En.Levels > 1) { Text(FString::FromInt(Current), SX, Y + U(136.f), U(58.f), White, AlignLeft, Bold); }
			else if (Own) { Text(FString::Printf(TEXT("x%d"), Own->Count), SX, Y + U(136.f), U(58.f), White, AlignLeft, Bold); }
			if (Mine)
			{
				const bool bBusy = Mine->UpgradeLeft >= 0.f;
				const FString State = Mine->IsSite() ? FString(TEXT("Being built")) : (bBusy ? FString::Printf(TEXT("Raised in %s"), *Countdown(Mine->UpgradeLeft))
					: (Mine->bRepairing ? FString(TEXT("Under repair")) : (Mine->Health < Mine->MaxHealth * DamagedFraction ? FString(TEXT("Badly damaged")) : FString(TEXT("Operational")))));
				const bool bFine = !Mine->IsSite() && !bBusy && !Mine->bRepairing && Mine->Health >= Mine->MaxHealth * DamagedFraction;
				RoundBox(FBox2D(FVector2D(SX, Y + U(214.f)), FVector2D(SX + U(14.f), Y + U(228.f))), U(7.f), bFine ? HealthGreen : Amber);
				Text(State, SX + U(24.f), Y + U(209.f), U(18.f), Parchment);
			}
		}
		else
		{
			Text(En.Levels > 1 ? TEXT("Levels") : TEXT("One level"), SX, Y + U(112.f), U(19.f), Parchment);
			if (En.Levels > 1) { Text(FString::FromInt(En.Levels), SX, Y + U(136.f), U(58.f), White, AlignLeft, Bold); }
			if (En.Health > 0.f)
			{
				StatIcon(GHeart, SX, Y + U(212.f), U(18.f), FLinearColor(0.86f, 0.80f, 0.66f, 1.f));
				Text(Num(VLRules::Level(En.Building, Lv).Health), SX + U(26.f), Y + U(209.f), U(18.f), Parchment);
			}
		}
	}
	float CY = Y + U(288.f);
	Fill(L, CY, R - L, E1, A(Gold, 0.45f));
	CY += U(10.f);
	if (En.Levels > 1)
	{
		Text(TEXT("Building levels"), L, CY, U(26.f), White, AlignLeft, Bold);
		CY += U(42.f);
		// the level buttons
		const float BG = U(10.f), BW = FMath::FloorToFloat((R - L - (En.Levels - 1) * BG) / En.Levels), BH = U(52.f);
		const float BWc = FMath::Min(BW, U(150.f));
		for (int32 i = 1; i <= En.Levels; ++i)
		{
			const FBox2D Lb(FVector2D(L + (i - 1) * (BWc + BG), CY), FVector2D(L + (i - 1) * (BWc + BG) + BWc, CY + BH));
			const bool bCur = i == Current, bSel = i == Lv;
			const FBtn B = Button(Lb, VLId::Stats + 70 + i);
			RoundBox(Lb, U(10.f), bSel ? FMath::Lerp(PillGold, GoldBright, B.Hot * 0.5f) : (bCur ? ChipGreen : FMath::Lerp(FieldCol, CardHot, B.Hot)),
				bSel ? GoldBright : (bCur ? FLinearColor(0.50f, 0.56f, 0.26f, 1.f) : FMath::Lerp(FieldEdge, Gold, B.Hot)), E1);
			const TCHAR* Tag = bCur ? TEXT("Current") : (bSel && Current > 0 ? TEXT("Preview") : nullptr);
			const FLinearColor Tc = bSel ? Ink : White;
			if (Tag)
			{
				TextIn(FBox2D(Lb.Min + FVector2D(0.f, U(3.f)), FVector2D(Lb.Max.X, Lb.Min.Y + U(31.f))), FString::FromInt(i), U(22.f), Tc, AlignCentre, Bold, 0.f, !bSel);
				TextIn(FBox2D(FVector2D(Lb.Min.X, Lb.Min.Y + U(29.f)), FVector2D(Lb.Max.X, Lb.Max.Y - U(3.f))), Tag, U(13.f), Tc, AlignCentre, Regular, 0.f, !bSel);
			}
			else
			{
				TextIn(Lb, FString::FromInt(i), U(22.f), Tc, AlignCentre, Bold, 0.f, !bSel);
			}
			if (B.bClicked) { Click(); StatsLevel = i; bStatsLevelSet = true; }
		}
		CY += BH + U(12.f);
		// the table: a row a level, a column a number that changes with the level
		const int32 NC = En.Cols.Num();
		const float HeadH = U(34.f), RowH = U(29.f), LevelW = U(NC >= 6 ? 96.f : 130.f);
		const float ColW = (R - L - LevelW - U(10.f)) / FMath::Max(NC, 1);
		const FBox2D Table(FVector2D(L - U(8.f), CY), FVector2D(R + U(8.f), CY + HeadH + En.Levels * RowH + U(4.f)));
		RoundBox(Table, U(8.f), FLinearColor(0.055f, 0.058f, 0.044f, 1.f), FieldEdge, E1);
		Text(TEXT("Level"), L + U(6.f), CY + U(8.f), U(16.f), Parchment);
		const float HeadP = U(NC >= 6 ? 13.f : 15.f);
		for (int32 c = 0; c < NC; ++c)
		{
			const float CR = L + LevelW + (c + 1) * ColW;
			const float LW = TextSize(En.Cols[c].Label, HeadP, Regular).X;
			Text(En.Cols[c].Label, CR, CY + U(9.f), HeadP, Parchment, AlignRight);
			StatIcon(En.Cols[c].Icon, CR - LW - U(22.f), CY + U(9.f), U(16.f), FLinearColor(0.86f, 0.80f, 0.66f, 1.f));
		}
		Fill(Table.Min.X + E1, CY + HeadH - E1, Table.GetSize().X - 2.f * E1, E1, FieldEdge);
		for (int32 i = 1; i <= En.Levels; ++i)
		{
			const float RY = CY + HeadH + (i - 1) * RowH;
			const bool bSel = i == Lv;
			if (bSel) { Fill(Table.Min.X + E1, RY, Table.GetSize().X - 2.f * E1, RowH, FLinearColor(0.56f, 0.43f, 0.17f, 1.f)); }
			const FBtn B = Button(FBox2D(FVector2D(Table.Min.X, RY), FVector2D(Table.Max.X, RY + RowH)), VLId::Stats + 100 + i);
			if (!bSel && B.Hot > 0.f) { Fill(Table.Min.X + E1, RY, Table.GetSize().X - 2.f * E1, RowH, A(Gold, 0.12f * B.Hot)); }
			if (B.bClicked) { Click(); StatsLevel = i; bStatsLevelSet = true; }
			const FBox2D Row(FVector2D(L + U(6.f), RY), FVector2D(R, RY + RowH));
			const float NW = TextIn(Row, FString::FromInt(i), U(17.f), White, AlignLeft, Bold);
			if (i == Current)
			{
				const FBox2D Tag(FVector2D(Row.Min.X + NW + U(12.f), RY + U(4.f)), FVector2D(Row.Min.X + NW + U(12.f) + U(NC >= 6 ? 58.f : 66.f), RY + RowH - U(4.f)));
				RoundBox(Tag, U(6.f), FLinearColor(0.07f, 0.07f, 0.05f, 1.f), A(Gold, 0.85f), E1);
				TextIn(Tag, TEXT("Current"), U(12.f), Parchment, AlignCentre, Regular, 0.f, false);
			}
			for (int32 c = 0; c < NC; ++c)
			{
				const FColumn& Cn = En.Cols[c];
				const float V = Cn.V[i - 1];
				TextIn(FBox2D(FVector2D(L + LevelW + c * ColW, RY), FVector2D(L + LevelW + (c + 1) * ColW, RY + RowH)), (V == 0.f && Cn.Decimals == 0) ? FString(TEXT("-")) : Num(V, Cn.Decimals) + Cn.Unit,
					U(17.f), bSel ? White : Parchment, AlignRight, bSel ? Bold : Regular);
			}
		}
		CY = Table.Max.Y + U(8.f);
		if (!En.Footnote.IsEmpty())
		{
			CY += WrapText(En.Footnote, L, CY, R - L, U(15.f), Soft, U(21.f)) + U(4.f);
		}
		Fill(L, CY, R - L, E1, A(Gold, 0.45f));
		CY += U(10.f);
	}
	// what the level adds to the one before it, and what it costs
	const bool bLevels = En.Levels > 1;
	if (bLevels && Lv > 1)
	{
		Text(FString::Printf(TEXT("Level %d  →  Level %d"), Lv - 1, Lv), L, CY, U(26.f), White, AlignLeft, Bold);
		CY += U(40.f);
		float PX = L;
		bool bAnyGain = false;
		for (const FColumn& Cn : En.Cols)
		{
			const float D = Cn.V[Lv - 1] - Cn.V[Lv - 2];
			if (FMath::IsNearlyZero(D)) { continue; }
			// (a time that drops is the gain: green either way but for a requirement, which is neither)
			const bool bNeed = Cn.Label == TEXT("Castle lvl");
			const FString Gain = bNeed ? FString::Printf(TEXT("needs castle level %s"), *Num(Cn.V[Lv - 1]))
				: FString::Printf(TEXT("%s%s%s %s"), D > 0.f ? TEXT("+") : TEXT("-"), *Num(FMath::Abs(D), Cn.Decimals), *Cn.Unit, *Cn.Label.ToLower());
			const float GW = U(28.f) + TextSize(Gain, U(18.f), Regular).X;
			if (PX + GW > R && PX > L) { PX = L; CY += U(30.f); }
			else if (bAnyGain) { Fill(PX - U(14.f), CY + U(2.f), E1, U(22.f), A(Soft, 0.5f)); }
			StatIcon(Cn.Icon, PX, CY + U(2.f), U(20.f), FLinearColor(0.86f, 0.80f, 0.66f, 1.f));
			Text(Gain, PX + U(28.f), CY, U(18.f), bNeed ? Amber : FLinearColor(0.56f, 0.86f, 0.40f, 1.f));
			PX += GW + U(28.f);
			bAnyGain = true;
		}
		CY += U(36.f);
		Fill(L, CY, R - L, E1, A(Gold, 0.45f));
		CY += U(10.f);
	}
	if (En.LevelCost.IsValidIndex(Lv - 1) && (Lv > 1 || En.bBuilt))
	{
		const FVLCost Cost = En.LevelCost[Lv - 1];
		const float Sec = En.LevelSeconds[Lv - 1];
		float PX = L + Text(Lv > 1 ? TEXT("Upgrade cost:") : (En.Building == EVLBuilding::Mine ? TEXT("Claim cost:") : TEXT("Build cost:")), L, CY + U(4.f), U(19.f), Parchment) + U(34.f);
		auto Item = [this, &PX, CY, White](int32 IconId, const FString& S)
		{
			StatIcon(IconId, PX, CY + U(2.f), U(26.f));
			PX += U(36.f);
			PX += Text(S, PX, CY + U(4.f), U(19.f), White) + U(36.f);
		};
		if (Cost.Gold > 0) { Item(Ic(EVLIcon::Coin), Num(Cost.Gold) + TEXT(" gold")); }
		if (Cost.Food > 0) { Item(Ic(EVLIcon::Food), Num(Cost.Food) + TEXT(" food")); }
		Item(Ic(EVLIcon::Clock), Countdown(Sec));
		CY += U(40.f);
		Fill(L, CY, R - L, E1, A(Gold, 0.45f));
		CY += U(10.f);
	}
	else if (Lv == 1 && En.Building == EVLBuilding::Castle)
	{
		Text(TEXT("Level 1 is the castle a kingdom begins with."), L, CY + U(4.f), U(18.f), Soft);
		CY += U(40.f);
		Fill(L, CY, R - L, E1, A(Gold, 0.45f));
		CY += U(10.f);
	}
	// the numbers that are the same at every level, three a row; then what it is for, if there is room left
	const float Foot = Y + H - (bMatch && Mine ? U(96.f) : U(28.f));
	{
		const int32 PerRow = 3;
		const float CG = U(8.f), CW = FMath::FloorToFloat((R - L - (PerRow - 1) * CG) / PerRow), CH = U(54.f);
		int32 Drawn = 0;
		for (int32 i = 0; i < En.Stats.Num(); ++i)
		{
			const float SX = L + (i % PerRow) * (CW + CG), SY = CY + (i / PerRow) * (CH + CG);
			if (SY + CH > Foot) { break; }
			StatCell(FBox2D(FVector2D(SX, SY), FVector2D(SX + CW, SY + CH)), En.Stats[i]);
			++Drawn;
		}
		CY += ((Drawn + PerRow - 1) / PerRow) * (CH + CG) + U(4.f);
	}
	if (CY + U(48.f) <= Foot + U(22.f))
	{
		WrapText(En.Blurb, L, CY, R - L, U(17.f), Soft, U(24.f));
	}
	// in a match, with one of the kind standing: Upgrade (what the building's own panel does) and Find
	if (bMatch && Mine)
	{
		AActor* Actor = Mine->Actor.Get();
		const bool bTop = Mine->Level >= En.Levels;
		const FString Why = bTop ? FString() : Battle->UpgradeRefusal(Actor);
		const float BY = Y + H - U(82.f), Mid = FMath::RoundToFloat((L + R) * 0.5f);
		const bool bCanUp = En.Levels > 1;
		if (bCanUp)
		{
			const FString Label = bTop ? FString(TEXT("At its top level")) : (Mine->UpgradeLeft >= 0.f ? FString(TEXT("Being raised")) : FString::Printf(TEXT("Upgrade to level %d"), Mine->Level + 1));
			const FBtn B = PillButton(FBox2D(FVector2D(L, BY), FVector2D(Mid - U(8.f), BY + U(52.f))), VLId::Stats + 80, Label, 1, U(21.f), !bTop && Why.IsEmpty());
			if (B.bClicked && !bTop && Why.IsEmpty())
			{
				const FString Name = Mine->Name;
				const bool bDone = Battle->Upgrade(Actor);
				UE_LOG(LogSovereignRealms, Log, TEXT("stats: upgrade %s -> %s"), *Name, bDone ? TEXT("started") : TEXT("refused"));
				bStatsLevelSet = false;
			}
			if (!bTop && !Why.IsEmpty() && Mine->UpgradeLeft < 0.f)
			{
				Text(Why, L, BY - U(26.f), U(15.f), Refuse);
			}
		}
		const FBox2D FindBox(FVector2D(bCanUp ? Mid + U(8.f) : L, BY), FVector2D(R, BY + U(52.f)));
		const FBtn F = Button(FindBox, VLId::Stats + 81);
		RoundBox(FindBox, U(26.f), FMath::Lerp(FieldCol, CardHot, F.Hot), FMath::Lerp(Gold, GoldBright, F.Hot), E2);
		TextIn(FindBox, TEXT("Find building"), U(21.f), FMath::Lerp(White, GoldBright, F.Hot), AlignCentre, Bold);
		if (F.bClicked && Actor && King)
		{
			Click();
			UE_LOG(LogSovereignRealms, Log, TEXT("stats: find %s"), *Mine->Name);
			const FVector At = Actor->GetActorLocation();
			SetScreen(EVLScreen::None);
			King->LookAt(At, -1.f, MAX_flt);
			if (UVLCommand* Command = UVLCommand::Get(this)) { Command->ClearSelection(); }
			King->SetSelected(Actor);
		}
	}
}
