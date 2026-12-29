// vl.Prices: every price the interface would show on this map, next to what the rules say it should be (the price
// before VLRules::PriceScale, scaled) and, with "buy", what is actually taken from the stores when it is bought.
// The owner 2026-12-01: "Some of the troop and building costs are not updated in the UI for some maps."
//
//   vl.Prices        the build menu's cards, every building's upgrade (the next level), its recruits (barracks, range,
//                    workshop; the castle's Builder and Spy), Jonathan, the harbour's ships. A line each:
//                    PRICES <what>: shown G/F, rule G/F [STALE]
//   vl.Prices buy    the same, then buys each for the player (the stores filled first) and logs what it took:
//                    PRICES <what>: shown G/F, charged G/F [MISMATCH]
// The last line: PRICES summary <map>: N prices, S stale, M charged other than shown, and the economy's fingerprint.
//
// What the owner saw (1 Dec): the joining game of a multiplayer match (Stonebridge Vale) was a build from before the
// prices went up 25%. Its interface drew its own, old prices (a Builder 120 gold, a swordsman 100 food, a farm 90)
// while the host charged the new ones ("Not enough gold (150 needed)"): the version check let it in because it only
// compares the project version and VLNet::Protocol. VLRules::EconomyFingerprint (below) is now part of
// VLNet::Version(), so two games whose prices differ are refused at the door.
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLConstruction.h"
#include "VLDock.h"
#include "VLGalleon.h"
#include "VLKing.h"
#include "VLMaps.h"
#include "VLNet.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Crc.h"

uint32 VLRules::EconomyFingerprint()
{
	// whole numbers only (times in tenths of a second), so the same rules give the same number on every compiler
	static const uint32 Print = []
	{
		TArray<int32> V;
		auto Cost = [&V](const FVLCost& C) { V.Add(C.Gold); V.Add(C.Food); };
		auto Tenths = [&V](float X) { V.Add(FMath::RoundToInt(X * 10.f)); };
		for (const VLBuild::FSpec& S : VLBuild::Specs())
		{
			V.Add(int32(S.Kind));
			Cost(S.Cost);
			Tenths(S.Seconds);
		}
		for (const EVLBuilding K : { EVLBuilding::Castle, EVLBuilding::Barracks, EVLBuilding::Range, EVLBuilding::Farm, EVLBuilding::Mine, EVLBuilding::Tower,
			EVLBuilding::Granary, EVLBuilding::Treasury, EVLBuilding::Workshop, EVLBuilding::CatapultTower })
		{
			V.Add(int32(K));
			for (int32 L = 1; L <= NumLevels(K); ++L)
			{
				const FLevel& Lv = Level(K, L);
				Cost(Lv.Cost);
				Tenths(Lv.Seconds);
				V.Add(Lv.Housing); V.Add(Lv.Ceiling); V.Add(Lv.Storage); V.Add(Lv.Yield); V.Add(Lv.CastleLevel);
				Cost(Lv.Income);
				Tenths(Lv.TrainSpeed);
			}
		}
		for (const EVLUnitKind K : { EVLUnitKind::Swordsman, EVLUnitKind::Archer, EVLUnitKind::Spy, EVLUnitKind::Builder, EVLUnitKind::Catapult })
		{
			const FTroop& T = Troop(K);
			Cost(T.Cost);
			Tenths(T.TrainSeconds);
			V.Add(T.Pop);
		}
		Cost(UVLBattle::JonathanCost());
		for (const FVLShipOffer& O : UVLHarbours::Offers())
		{
			Cost(O.Cost);
			V.Add(O.Cap);
			Tenths(O.BuildSeconds);
		}
		V.Add(StartGold); V.Add(StartFood); V.Add(CornerRepairMinGold); V.Add(UVLHarbours::RepairMinGold);
		V.Add(FMath::RoundToInt(CornerRepairGoldPerHp * 1000.f)); V.Add(FMath::RoundToInt(UVLHarbours::RepairGoldPerHp * 1000.f));
		return FCrc::MemCrc32(V.GetData(), V.Num() * sizeof(int32));
	}();
	return Print;
}

namespace
{
	/** The prices before VLRules::PriceScale (the tables' own numbers), written out again here so a price that
	 *  missed the scale shows up. Level N's price is the raise from N-1 to N. */
	struct FBase { int32 G, F; };

	FBase SpecBase(EVLBuilding K)
	{
		switch (K)
		{
		case EVLBuilding::Farm: return { 90, 0 };
		case EVLBuilding::Treasury: return { 140, 0 };
		case EVLBuilding::Granary: return { 120, 0 };
		case EVLBuilding::Mine: return { 140, 0 };
		case EVLBuilding::Barracks: return { 110, 0 };
		case EVLBuilding::Range: return { 125, 0 };
		case EVLBuilding::Workshop: return { 220, 0 };
		case EVLBuilding::Tower: return { 160, 0 };
		case EVLBuilding::CatapultTower: return { 440, 0 };      // (300 until 2026-12-11)
		default: return { -1, -1 };
		}
	}

	FBase LevelBase(EVLBuilding K, int32 Level)
	{
		static const FBase Castle[7] = { { 0, 0 }, { 300, 0 }, { 550, 150 }, { 850, 300 }, { 1200, 450 }, { 1650, 650 }, { 2200, 900 } };
		static const FBase Tower[3] = { { 0, 0 }, { 250, 0 }, { 370, 0 } };
		static const FBase Farm[3] = { { 0, 0 }, { 200, 0 }, { 340, 60 } };
		static const FBase Mine[3] = { { 0, 0 }, { 220, 0 }, { 360, 100 } };
		static const FBase Trainer[3] = { { 0, 0 }, { 200, 100 }, { 380, 180 } };
		static const FBase Granary[3] = { { 0, 0 }, { 180, 0 }, { 320, 80 } };
		static const FBase Treasury[3] = { { 0, 0 }, { 200, 0 }, { 340, 80 } };
		static const FBase Workshop[3] = { { 0, 0 }, { 260, 120 }, { 440, 220 } };
		auto At = [Level](const FBase* T, int32 N) { return Level >= 1 && Level <= N ? T[Level - 1] : FBase{ -1, -1 }; };
		switch (K)
		{
		case EVLBuilding::Castle: return At(Castle, 7);
		case EVLBuilding::Tower: return At(Tower, 3);
		case EVLBuilding::Farm: return At(Farm, 3);
		case EVLBuilding::Mine: return At(Mine, 3);
		case EVLBuilding::Barracks:
		case EVLBuilding::Range: return At(Trainer, 3);
		case EVLBuilding::Granary: return At(Granary, 3);
		case EVLBuilding::Treasury: return At(Treasury, 3);
		case EVLBuilding::Workshop: return At(Workshop, 3);
		case EVLBuilding::CatapultTower: return Level == 1 ? FBase{ 0, 0 } : FBase{ -1, -1 };
		default: return { -1, -1 };
		}
	}

	FBase TroopBase(const FString& Kind)
	{
		if (Kind == TEXT("Swordsman")) { return { 0, 100 }; }
		if (Kind == TEXT("Archer")) { return { 0, 85 }; }
		if (Kind == TEXT("Spy")) { return { 350, 200 }; }
		if (Kind == TEXT("Builder")) { return { 120, 80 }; }
		if (Kind == TEXT("Catapult")) { return { 260, 140 }; }
		return { -1, -1 };
	}

	FVLCost Rule(FBase B) { return FVLCost{ VLRules::Priced(B.G), VLRules::Priced(B.F) }; }

	struct FDump
	{
		UVLBattle* Battle = nullptr;
		int32 N = 0, Stale = 0, Mismatch = 0;

		void Shown(const FString& What, const FVLCost& Shown, FBase Base)
		{
			++N;
			if (Base.G < 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("PRICES %s: shown %d/%d (no rule to compare)"), *What, Shown.Gold, Shown.Food);
				return;
			}
			const FVLCost R = Rule(Base);
			const bool bStale = R.Gold != Shown.Gold || R.Food != Shown.Food;
			Stale += bStale ? 1 : 0;
			UE_LOG(LogSovereignRealms, Log, TEXT("PRICES %s: shown %d/%d, rule %d/%d%s"), *What, Shown.Gold, Shown.Food, R.Gold, R.Food, bStale ? TEXT("  STALE") : TEXT(""));
		}

		/** Fill the player's stores, run Buy, log what left them. */
		template <typename F>
		void Charge(const FString& What, const FVLCost& Shown, F&& Buy)
		{
			const int32 Team = UVLBattle::Mine();
			Battle->AddStock(Team, EVLRes::Gold, 100000, true);
			Battle->AddStock(Team, EVLRes::Food, 100000, true);
			const int32 G0 = Battle->GetStock(Team, EVLRes::Gold), F0 = Battle->GetStock(Team, EVLRes::Food);
			FString Why;
			if (!Buy(Why))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("PRICES %s: shown %d/%d, not bought (%s)"), *What, Shown.Gold, Shown.Food, Why.IsEmpty() ? TEXT("refused") : *Why);
				return;
			}
			const int32 G = G0 - Battle->GetStock(Team, EVLRes::Gold), Fo = F0 - Battle->GetStock(Team, EVLRes::Food);
			const bool bBad = G != Shown.Gold || Fo != Shown.Food;
			Mismatch += bBad ? 1 : 0;
			UE_LOG(LogSovereignRealms, Log, TEXT("PRICES %s: shown %d/%d, charged %d/%d%s"), *What, Shown.Gold, Shown.Food, G, Fo, bBad ? TEXT("  MISMATCH") : TEXT(""));
		}
	};

	void DumpPrices(const TArray<FString>& Args, UWorld* World)
	{
		UVLBattle* Battle = UVLBattle::Get(World);
		if (!Battle)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("PRICES: no battle on this level"));
			return;
		}
		const bool bBuy = Args.Num() > 0 && Args[0].Equals(TEXT("buy"), ESearchCase::IgnoreCase);
		const int32 MapIx = VLMaps::Find(World->GetMapName(), Battle->IsTestWorld());
		const FString Map = MapIx != INDEX_NONE ? FString(VLMaps::Get(MapIx).Key) : World->GetMapName();
		FDump D;
		D.Battle = Battle;
		const int32 Me = UVLBattle::Mine();
		UE_LOG(LogSovereignRealms, Log, TEXT("PRICES ---- %s (%s), player team %d, castle level %d"), *Map, *World->GetMapName(), Me, Battle->GetCastleLevel(Me));

		// the build menu (VLHUDBuild.cpp DrawBuildMenu: S.Cost) and the mine's claim (DrawClaimButton: Spec->Cost)
		for (const VLBuild::FSpec& S : VLBuild::Specs())
		{
			D.Shown(FString::Printf(TEXT("build %s"), VLRules::Name(S.Kind)), S.Cost, SpecBase(S.Kind));
		}
		// troops by kind (the recruit buttons, the build cards' lines)
		for (const TCHAR* K : { TEXT("Swordsman"), TEXT("Archer"), TEXT("Catapult"), TEXT("Builder"), TEXT("Spy") })
		{
			D.Shown(FString::Printf(TEXT("troop %s"), K), VLRules::Troop(FString(K)).Cost, TroopBase(K));
		}
		D.Shown(TEXT("hero Jonathan"), UVLBattle::JonathanCost(), { 900, 400 });
		D.Shown(TEXT("ship Troop Ship"), UVLHarbours::ShipCost(0), { 240, 120 });
		D.Shown(TEXT("ship Galleon"), UVLHarbours::ShipCost(1), { 480, 240 });

		// every building of the level, the preplaced and those raised: the panel's upgrade button (VLHUDGame.cpp
		// DrawUpgradeButton: Level(Kind, L + 1).Cost) against UpgradeRefusal's (what Upgrade charges), and its recruits
		// (TroopFor: the "Name:" tag)
		struct FRow { TWeakObjectPtr<AActor> Actor; FString What; FVLCost Up; bool bUp; FString Troop; };
		TArray<FRow> Rows;
		for (const FVLBuildingState& B : Battle->GetBuildings())
		{
			if (!B.IsAlive() || B.Kind == EVLBuilding::None)
			{
				continue;
			}
			const FString What = FString::Printf(TEXT("%s '%s' (team %d, %s, level %d)"), VLRules::Name(B.Kind), *B.Name, B.Team, B.bRuntime ? TEXT("raised") : TEXT("the map's"), B.Level);
			FRow& R = Rows.AddDefaulted_GetRef();
			R.Actor = B.Actor;
			R.What = What;
			R.bUp = B.Level < VLRules::NumLevels(B.Kind) && !B.IsSite();       // (a site's panel has no upgrade button)
			if (R.bUp)
			{
				R.Up = VLRules::Level(B.Kind, B.Level + 1).Cost;
				D.Shown(FString::Printf(TEXT("upgrade %s"), *What), R.Up, LevelBase(B.Kind, B.Level + 1));
				FVLCost Asked;
				const FString Why = Battle->UpgradeRefusal(B.Actor.Get(), &Asked);
				if (Asked.Gold != R.Up.Gold || Asked.Food != R.Up.Food)
				{
					++D.Mismatch;
					UE_LOG(LogSovereignRealms, Log, TEXT("PRICES upgrade %s: the button says %d/%d, UpgradeRefusal asks %d/%d  MISMATCH"), *What, R.Up.Gold, R.Up.Food, Asked.Gold, Asked.Food);
				}
			}
			if (B.Trains())
			{
				R.Troop = UVLBattle::TroopFor(B.Actor.Get());
				// (the panel's recruit button reads TroopFor; a trainer whose troop it cannot tell would show a swordsman's)
				const FString Shown = R.Troop.IsEmpty() ? FString(TEXT("(none: the panel shows a swordsman)")) : R.Troop;
				D.Shown(FString::Printf(TEXT("recruit %s at %s"), *Shown, *What), VLRules::Troop(R.Troop).Cost, TroopBase(R.Troop.IsEmpty() ? FString(TEXT("Swordsman")) : R.Troop));
				if (B.Kind == EVLBuilding::Castle)
				{
					D.Shown(FString::Printf(TEXT("recruit Builder at %s"), *What), VLRules::Troop(TEXT("Builder")).Cost, TroopBase(TEXT("Builder")));
				}
			}
		}

		if (bBuy)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("PRICES ---- buying (the player's)"));
			for (const FRow& R : Rows)
			{
				AActor* A = R.Actor.Get();
				const FVLBuildingState* B = Battle->FindBuilding(A);
				if (!A || !B || B->Team != Me)
				{
					continue;
				}
				TArray<FString> Kinds;
				if (!R.Troop.IsEmpty()) { Kinds.Add(R.Troop); }
				if (B->Kind == EVLBuilding::Castle) { Kinds.Add(TEXT("Builder")); }
				for (const FString& K : Kinds)
				{
					D.Charge(FString::Printf(TEXT("recruit %s at %s"), *K, *R.What), VLRules::Troop(K).Cost, [&](FString& Why)
					{
						Why = Battle->TrainRefusal(A, K);
						return Why.IsEmpty() && Battle->Train(A, 1, true, K) == 1;
					});
				}
				if (R.bUp)
				{
					D.Charge(FString::Printf(TEXT("upgrade %s"), *R.What), R.Up, [&](FString& Why)
					{
						Why = Battle->UpgradeRefusal(A);
						return Why.IsEmpty() && Battle->Upgrade(A, true);
					});
				}
			}
			D.Charge(TEXT("hero Jonathan"), UVLBattle::JonathanCost(), [&](FString& Why)
			{
				Why = Battle->JonathanBuyRefusal(Me);
				return Why.IsEmpty() && Battle->BuyJonathan(Me);
			});
			if (UVLHarbours* H = UVLHarbours::Get(World))
			{
				const int32 Hb = H->HarbourOf(Me);
				for (int32 o = 0; o < UVLHarbours::Offers().Num() && Hb != INDEX_NONE; ++o)
				{
					D.Charge(FString::Printf(TEXT("ship %s"), *UVLHarbours::Offers()[o].Name), UVLHarbours::ShipCost(o), [&](FString& Why)
					{
						const EVLHarbourNo No = H->CanBuy(Hb, Me, o);
						Why = UVLHarbours::Why(No);
						return No == EVLHarbourNo::None && H->Buy(Hb, Me, o, true) != INDEX_NONE;
					});
				}
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("PRICES summary %s: %d prices, %d stale, %d charged other than shown; economy %08x, version %s"), *Map, D.N, D.Stale, D.Mismatch, VLRules::EconomyFingerprint(), *VLNet::Version());
	}

	FAutoConsoleCommandWithWorldAndArgs CmdPrices(TEXT("vl.Prices"),
		TEXT("vl.Prices [buy]: every price the interface shows on this map (build cards, upgrades, recruits, Jonathan, ships) against the rules; buy: also buys each and logs what it took"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DumpPrices));
}
