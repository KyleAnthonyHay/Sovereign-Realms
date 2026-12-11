// Building in the HUD: the main game's Build button and build menu (SRHUDGame.cpp DrawBuildMenu), its placing cursor
// (DrawPlacementCursor) and placement preview's ground plates (SRPlacementPreview), the construction bars over sites,
// a site's panel and the Cancel / Demolish buttons, the castle's Builder button, and the top bar's counters for the
// Builders and the Scout (here: the hero, the Builders and the Spy). Ported onto UVLConstruction (VLConstruction.*).

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "VLBattle.h"
#include "VLFog.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLRocks.h"
#include "VLTrees.h"
#include "VLTroop.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GlobalRenderResources.h"
#include "HAL/IConsoleManager.h"

using namespace VLStyle;

namespace
{
	FLinearColor ToLinear(const FLinearColor& C) { return FLinearColor(FMath::Pow(C.R, 2.2f), FMath::Pow(C.G, 2.2f), FMath::Pow(C.B, 2.2f), C.A); }

	EVLIcon BuildIcon(EVLBuilding Kind)
	{
		switch (Kind)
		{
		case EVLBuilding::Farm: return EVLIcon::Farm;
		case EVLBuilding::Mine: return EVLIcon::Mine;
		case EVLBuilding::Tower: return EVLIcon::Tower;
		case EVLBuilding::Barracks: return EVLIcon::Barracks;
		case EVLBuilding::Range: return EVLIcon::Range;
		case EVLBuilding::Treasury: return EVLIcon::Treasury;
		case EVLBuilding::Granary: return EVLIcon::Granary;
		case EVLBuilding::Workshop: return EVLIcon::Workshop;
		case EVLBuilding::CatapultTower: return EVLIcon::PortraitCatapult;
		default: return EVLIcon::Castle;
		}
	}

	FString CostLine(const FVLCost& C)
	{
		return C.Food > 0 ? FString::Printf(TEXT("%d gold + %d food"), C.Gold, C.Food) : FString::Printf(TEXT("%d gold"), C.Gold);
	}

	/** The top of a building's bounds, over its middle (where its bars go). */
	FVector TopOf(const AActor* A)
	{
		FVector Origin, Extent;
		A->GetActorBounds(true, Origin, Extent);
		return FVector(Origin.X, Origin.Y, Origin.Z + Extent.Z + 120.f);
	}

	AVLKing* PlayersKing(const UVLBattle* Battle, const UWorld* World)
	{
		const int32 Ctl = UVLBattle::Ctl();
		if (Battle)
		{
			for (AVLKing* U : Battle->AllUnits())
			{
				if (U && !U->IsTroop() && U->Team == Ctl)
				{
					return U;
				}
			}
			return nullptr;
		}
		for (TActorIterator<AVLKing> It(World); It; ++It)
		{
			if (!It->IsTroop() && It->Team == Ctl)
			{
				return *It;
			}
		}
		return nullptr;
	}
}

// ---------------------------------------------------------------------------- the Build button and menu

void AVLHUD::DrawBuildMenu(float X, float Bottom)
{
	UVLConstruction* C = UVLConstruction::Get(this);
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!C || !Battle || !Battle->IsPlaying())
	{
		return;
	}
	const bool bOpen = C->IsMenuOpen();

	// ---- the Build button: as tall as the overview's minimap (DrawGameHUD)
	const float BW = U(76.f), BH = U(240.f);
	const FBox2D Toggle(FVector2D(X, Bottom - BH), FVector2D(X + BW, Bottom));
	Block(Toggle);
	const FBtn T = Button(Toggle, VLId::Build);
	ButtonFrame(Toggle, T, true, bOpen || C->IsPlacing());
	const float Lift = T.bHeld ? U(1.f) : 0.f;
	Icon(EVLIcon::Hammer, Toggle.Min.X + (BW - U(46.f)) * 0.5f, Toggle.Min.Y + BH * 0.5f - U(40.f) + Lift, U(46.f));
	Text(TEXT("Build"), Toggle.Min.X + BW * 0.5f, Toggle.Min.Y + BH * 0.5f + U(14.f) + Lift, U(17.f), Parchment, AlignCentre, Bold);
	KeyCap(TEXT("B"), Toggle.Max.X - U(4.f), Toggle.Min.Y + U(4.f), true);
	if (T.bClicked)
	{
		Click();
		if (C->IsPlacing())
		{
			C->CancelPlacement();
		}
		C->ToggleMenu();
	}
	if (T.bHover)
	{
		SetTooltip(Toggle, TEXT("Build   [B]"), { TEXT("Farms, mines, barracks, ranges and towers."), TEXT("Buildings are paid for in gold. Near the castle they rise by themselves; farther out only Builders raise them.") });
	}
	if (!bOpen)
	{
		return;
	}

	// ---- the menu: tabs along the top, the tab's buildings below
	const float Pad = U(12.f), TabH = U(42.f), CardW = U(118.f), CardH = U(132.f), Gap = U(8.f);
	const float PW = Pad * 2.f + 4.f * CardW + 3.f * Gap, PH = Pad * 2.f + TabH + Gap + CardH + U(24.f);   // room for four cards a tab
	const float PX = Toggle.Max.X + U(10.f), PY = Bottom - U(152.f) - U(10.f) - PH;
	const FBox2D Box(FVector2D(PX, PY), FVector2D(PX + PW, PY + PH));
	// a click off it (another panel, the world: AVLKing::OverviewCommands does the world's too) puts the menu away and
	// the Build button goes dark; the click itself is still the usual one (on the ground it lets the selection go)
	if (PCtrl && PCtrl->WasInputKeyJustPressed(EKeys::LeftMouseButton) && bMouse && !Box.IsInside(Mouse) && !Toggle.IsInside(Mouse) && !T.bClicked)
	{
		C->SetMenu(false);
		return;
	}
	HudPanel(Box);
	static const EVLIcon TabIcons[3] = { EVLIcon::Coin, EVLIcon::Swords, EVLIcon::Tower };
	const float TW = (PW - 2.f * Pad - 2.f * Gap) / 3.f;
	for (int32 t = 0; t < 3; ++t)
	{
		const FBox2D TabBox(FVector2D(PX + Pad + t * (TW + Gap), PY + Pad), FVector2D(PX + Pad + t * (TW + Gap) + TW, PY + Pad + TabH));
		const bool bSel = C->GetTab() == t;
		const FBtn B = Button(TabBox, VLId::Build + 1 + t);
		ButtonFrame(TabBox, B, true, bSel);
		Icon(TabIcons[t], TabBox.Min.X + U(10.f), TabBox.Min.Y + (TabH - U(22.f)) * 0.5f, U(22.f), FLinearColor(1.f, 1.f, 1.f, bSel ? 1.f : 0.7f));
		TextIn(FBox2D(TabBox.Min + FVector2D(U(38.f), 0.f), TabBox.Max), VLBuild::TabName(t), U(16.f), bSel ? GoldBright : Parchment, AlignLeft, Bold);
		if (B.bClicked && !bSel) { Click(); C->SetTab(t); }
	}

	TArray<const VLBuild::FSpec*> Entries;
	VLBuild::TabEntries(C->GetTab(), Entries);
	const float CY = PY + Pad + TabH + Gap;
	// the card under the pointer: its description over the menu (no Alt needed, unlike the other buttons' cards)
	const VLBuild::FSpec* HoverSpec = nullptr;
	TArray<FString> HoverLines;
	FString HoverWhy;
	for (int32 i = 0; i < Entries.Num() && i < 6; ++i)
	{
		const VLBuild::FSpec& S = *Entries[i];
		const FString Why = C->BuildRefusal(S.Kind, UVLBattle::Ctl());
		const int32 Limit = C->BuildLimit(S.Kind, UVLBattle::Ctl());
		const int32 Have = C->CountRaised(S.Kind, UVLBattle::Ctl());
		const bool bCapped = Limit != INDEX_NONE && Have >= Limit;
		const bool bAfford = Why.IsEmpty();
		const FBox2D Card(FVector2D(PX + Pad + i * (CardW + Gap), CY), FVector2D(PX + Pad + i * (CardW + Gap) + CardW, CY + CardH));
		// always clickable: one that is refused flashes the gold counter or says why (UVLConstruction::BeginPlacement)
		FBtn B = Button(Card, VLId::Build + 4 + i);
		if (!bAfford) { B.Hot *= 0.3f; }
		ButtonFrame(Card, B, bAfford, C->GetPlacing() == S.Kind);
		const float L = B.bHeld ? U(1.f) : 0.f;
		Icon(BuildIcon(S.Kind), Card.Min.X + (CardW - U(48.f)) * 0.5f, Card.Min.Y + U(12.f) + L, U(48.f), bAfford ? FLinearColor::White : FLinearColor(0.42f, 0.42f, 0.46f, 0.85f));
		const FString Key = FString::FromInt(i + 1);
		KeyCap(Key, Card.Max.X - U(4.f), Card.Min.Y + U(4.f), bAfford);
		Text(VLRules::Name(S.Kind), Card.Min.X + CardW * 0.5f, Card.Min.Y + U(68.f) + L, U(15.f), bAfford ? Parchment : DimInk, AlignCentre, Bold);
		// locked by the castle's level (the Siege Workshop; the Catapult Tower where catapults are made, 2026-12-11): the
		// level it needs under its name, as the castle's Spy card says it (the reason in full on the description)
		const int32 NeedCastle = VLBuild::CastleLevelNeeded(S.Kind);
		if (NeedCastle > 0 && Battle->GetCastleLevel(UVLBattle::Ctl()) < NeedCastle)
		{
			Text(FString::Printf(TEXT("Castle level %d"), NeedCastle), Card.Min.X + CardW * 0.5f, Card.Min.Y + U(86.f) + L, U(12.f), Refuse, AlignCentre, Bold);
		}
		const FString Cost = FString::FromInt(S.Cost.Gold);
		const float CW = U(16.f) + U(4.f) + TextSize(Cost, U(16.f), Bold).X;
		const float CX = Card.Min.X + (CardW - CW) * 0.5f, CostY = Card.Max.Y - U(30.f) + L;
		const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= S.Cost.Gold;
		Icon(EVLIcon::Coin, CX, CostY + U(2.f), U(16.f), bGold ? FLinearColor::White : FLinearColor(0.6f, 0.6f, 0.6f, 0.9f));
		Text(Cost, CX + U(20.f), CostY, U(16.f), bGold ? GoldBright : Refuse, AlignLeft, Bold);
		if (Limit != INDEX_NONE)
		{
			// how much of the castle's allowance is used
			Text(FString::Printf(TEXT("%d/%d"), Have, Limit), Card.Min.X + U(6.f), Card.Min.Y + U(4.f), U(13.f), bCapped ? Refuse : DimInk, AlignLeft, Bold);
		}
		if (B.bClicked)
		{
			if (bAfford) { Click(); }
			C->BeginPlacement(S.Kind);
		}
		if (B.bHover)
		{
			TArray<FString> Lines;
			const VLRules::FLevel& Lv = VLRules::Level(S.Kind, 1);
			switch (S.Kind)
			{
			case EVLBuilding::Farm:
				Lines.Add(FString::Printf(TEXT("+%d food every %.0f s, houses %d; upgrade it for more."), Lv.Yield, VLRules::PayoutInterval, Lv.Housing));
				Lines.Add(FString::Printf(TEXT("Farms raised: %d of %d (each castle level allows %d more)."), Have, Limit, VLBuild::FarmLimitPerLevel));
				break;
			case EVLBuilding::Mine:
				Lines.Add(FString::Printf(TEXT("+%d gold every %.0f s; upgrade it for more."), Lv.Yield, VLRules::PayoutInterval));
				break;
			case EVLBuilding::Barracks:
			case EVLBuilding::Range:
			{
				const FString Troop = S.Kind == EVLBuilding::Barracks ? TEXT("Swordsman") : TEXT("Archer");
				Lines.Add(FString::Printf(TEXT("%s: %d food, %.0f s each. With no rally point set they wait in its yard."), *Troop, VLRules::Troop(Troop).Cost.Food, VLRules::Troop(Troop).TrainSeconds));
				break;
			}
			case EVLBuilding::Workshop:
			{
				const VLRules::FTroop& Engine = VLRules::Troop(EVLUnitKind::Catapult);
				Lines.Add(FString::Printf(TEXT("Catapult: %s, %.0f s each, %d housing. Its stone hurts everything within %.1f m of where it lands."), *CostLine(Engine.Cost), Engine.TrainSeconds, Engine.Pop, VLRules::CatapultSplash / 100.f));
				Lines.Add(FString::Printf(TEXT("%.0f damage (x%.0f against buildings), reach %.0f to %.0f m, a stone every %.0f s; %.0f health, slow."), Engine.Damage, Engine.BuildingScale, VLRules::CatapultMinRange / 100.f,
					VLRules::CatapultRange / 100.f, VLRules::CatapultReload + VLRules::CatapultWindUp, Engine.Health));
				break;
			}
			case EVLBuilding::CatapultTower:
				Lines.Add(FString::Printf(TEXT("Its crew throws burning boulders by itself: %.0f damage to every foe within %.0f m of where one lands (full within %.1f m)."), Lv.Damage, VLRules::CatTowerSplash / 100.f,
					VLRules::CatTowerCore / 100.f));
				Lines.Add(FString::Printf(TEXT("Reach %.0f to %.0f m, a shot every %.0f s; it picks where the most foes stand, ships and buildings. Raised: %d of %d."), VLRules::CatTowerMinRange / 100.f,
					VLRules::CatTowerRange / 100.f, Lv.Interval, Have, Limit));
				break;
			case EVLBuilding::Tower:
				Lines.Add(FString::Printf(TEXT("%.0f damage every %.1f s, reach %.0f m; %d archers of its own on the lookout (free; +1 a level)."), Lv.Damage, Lv.Interval, Lv.Range / 100.f, VLRules::TowerGuards(1)));
				Lines.Add(FString::Printf(TEXT("Towers raised: %d of %d (castle levels allow 3, 3, 4, 4, 5, 5, 6)."), Have, Limit));
				break;
			case EVLBuilding::Granary:
			case EVLBuilding::Treasury:
			{
				const bool bFood = S.Kind == EVLBuilding::Granary;
				const VLRules::FLevel& L2 = VLRules::Level(S.Kind, 2);
				const VLRules::FLevel& L3 = VLRules::Level(S.Kind, 3);
				Lines.Add(FString::Printf(TEXT("Holds %d %s on top of the castle's stores (%d / %d at levels 2 / 3, with the castle at level %d / %d)."),
					Lv.Storage, bFood ? TEXT("food") : TEXT("gold"), L2.Storage, L3.Storage, L2.CastleLevel, L3.CastleLevel));
				break;
			}
			default: break;
			}
			Lines.Add(S.Kind == EVLBuilding::Mine ? FString::Printf(TEXT("Cost %s   ·   %.0f s with one Builder   ·   %.0f health"), *CostLine(S.Cost), S.Seconds, Lv.Health)
				: FString::Printf(TEXT("Cost %s   ·   %.0f s with one Builder, half with two (or by itself within %.0f m of the castle)   ·   %.0f health"), *CostLine(S.Cost), S.Seconds, VLBuild::CastleZone / 100.f, Lv.Health));
			Lines.Add(S.Kind == EVLBuilding::Workshop ? FString::Printf(TEXT("Rule: a castle of level %d; level, dry, open ground. Trees in the way are cleared."), VLRules::WorkshopCastleLevel)
				: S.Kind == EVLBuilding::CatapultTower ? FString::Printf(TEXT("Rule: a castle of level %d, where catapults are made; level, dry, open ground. Trees in the way are cleared."), VLRules::CatTowerCastleLevel)
				: S.Kind == EVLBuilding::Mine ? FString(TEXT("Rule: on a gold vein (a neutral mine, or the ruin of a fallen one)."))
				: FString(TEXT("Rule: level, dry, open ground. Trees in the way are cleared.")));
			HoverSpec = &S;
			HoverLines = MoveTemp(Lines);
			HoverWhy = Why;
		}
	}
	// (the keys as keycaps; that two Builders build twice as fast is on each card's description)
	HintRow({ TPair<FString, FString>(TEXT("1-6"), TEXT("Pick")), TPair<FString, FString>(TEXT("Esc"), TEXT("Close")) }, PX + PW * 0.5f, Box.Max.Y - U(30.f), AlignCentre, 0.85f);
	if (HoverSpec)
	{
		DrawBuildDescription(*HoverSpec, HoverLines, HoverWhy, FBox2D(FVector2D(PX, PY), FVector2D(PX + PW, PY)));
	}
}

void AVLHUD::DrawBuildDescription(const VLBuild::FSpec& S, const TArray<FString>& Stats, const FString& Why, const FBox2D& Over)
{
	// a card as wide as the menu, sitting on its top edge: the name and price, what it does, its numbers, why it is
	// refused (if it is); long lines wrap
	const float Pad = U(14.f), W = Over.GetSize().X, Inner = W - 2.f * Pad;
	const float TitleP = U(19.f), BlurbP = U(15.f), StatP = U(13.f), BlurbLH = U(20.f), StatLH = U(17.f);
	auto Wrap = [this, Inner](const FString& In, float Pixels, int32 Weight, TArray<FString>& Out)
	{
		TArray<FString> Words;
		In.ParseIntoArray(Words, TEXT(" "), true);
		FString Line;
		for (const FString& Word : Words)
		{
			const FString Try = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			if (!Line.IsEmpty() && TextSize(Try, Pixels, Weight).X > Inner)
			{
				Out.Add(Line);
				Line = Word;
			}
			else
			{
				Line = Try;
			}
		}
		if (!Line.IsEmpty()) { Out.Add(Line); }
	};
	TArray<FString> BlurbRows, StatRows, WhyRows;
	Wrap(S.Blurb, BlurbP, Regular, BlurbRows);
	for (const FString& L : Stats) { Wrap(L, StatP, Regular, StatRows); }
	if (!Why.IsEmpty()) { Wrap(Why + TEXT("."), StatP, Bold, WhyRows); }
	const float H = Pad * 2.f + U(26.f) + BlurbRows.Num() * BlurbLH + U(6.f) + (StatRows.Num() + WhyRows.Num()) * StatLH;
	const FBox2D Box(FVector2D(Over.Min.X, Over.Min.Y - U(8.f) - H), FVector2D(Over.Max.X, Over.Min.Y - U(8.f)));
	HudPanel(Box);
	const float X = Box.Min.X + Pad;
	float Y = Box.Min.Y + Pad;
	Icon(BuildIcon(S.Kind), X, Y - U(1.f), U(24.f));
	Text(VLRules::Name(S.Kind), X + U(32.f), Y, TitleP, GoldBright, AlignLeft, Bold);
	// the price, on the right
	const FString Cost = FString::FromInt(S.Cost.Gold);
	const float CostW = TextSize(Cost, U(17.f), Bold).X;
	Text(Cost, Box.Max.X - Pad - CostW, Y + U(1.f), U(17.f), GoldBright, AlignLeft, Bold);
	Icon(EVLIcon::Coin, Box.Max.X - Pad - CostW - U(22.f), Y + U(2.f), U(18.f));
	Y += U(26.f);
	for (const FString& R : BlurbRows) { Text(R, X, Y, BlurbP, Parchment); Y += BlurbLH; }
	Y += U(6.f);
	for (const FString& R : StatRows) { Text(R, X, Y, StatP, DimInk); Y += StatLH; }
	for (const FString& R : WhyRows) { Text(R, X, Y, StatP, Refuse, AlignLeft, Bold); Y += StatLH; }
}

// ---------------------------------------------------------------------------- placing

void AVLHUD::DrawPlacement()
{
	const UVLConstruction* C = UVLConstruction::Get(this);
	if (!C || !C->IsPlacing() || !bMouse || !C->HasPlacementUnderPointer() || !King || King->IsHeroMode())
	{
		return;
	}
	for (const FBox2D& Box : Blockers)
	{
		if (Box.IsInside(Mouse))
		{
			return;
		}
	}
	const FVLPlacement& P = C->GetPlacement();
	if (!P.bValid)
	{
		// why the spot is refused, right where the player is looking
		Pill(P.Reason.IsEmpty() ? FString(TEXT("It cannot go there")) : P.Reason, Mouse.X + U(22.f), Mouse.Y + U(24.f), U(16.f), EVLIcon::Cancel, Refuse, 1.f, false);
		return;
	}
	FString Say = P.Vein.IsValid() ? FString(TEXT("Takes over the vein: a Builder will raise the mine"))
		: P.bCastleZone ? FString(TEXT("Near the castle: it rises by itself (Builders speed it up)")) : FString(TEXT("A Builder will walk here and build it"));
	if (P.Trees > 0)
	{
		Say = FString::Printf(TEXT("%d tree%s cleared   ·   "), P.Trees, P.Trees == 1 ? TEXT("") : TEXT("s")) + Say;
	}
	Pill(Say, Mouse.X + U(22.f), Mouse.Y + U(24.f), U(16.f), EVLIcon::Hammer, GoldBright, 1.f, false);
}

void AVLHUD::DrawClearHint()
{
	UVLTrees* Trees = UVLTrees::Get(this);
	const UVLConstruction* C = UVLConstruction::Get(this);
	const UVLCommand* Command = UVLCommand::Get(this);
	UWorld* World = GetWorld();
	if (!Trees || !World || !PCtrl || !King || King->IsHeroMode() || !bMouse || (C && C->IsPlacing()) || (Command && Command->GetArmed() != EVLArm::None)
		|| IsOverUI(Mouse / ToCanvas))
	{
		return;
	}
	for (const FBox2D& Box : Blockers)
	{
		if (Box.IsInside(Mouse))
		{
			return;
		}
	}
	TArray<AVLKing*> Sel;
	SelectedUnits(Sel);
	const int32 Crew = Sel.FilterByPredicate([](const AVLKing* U) { return U && U->IsAlive() && UVLBattle::Commands(U->Team) && UVLBuilderWork::IsBuilder(U); }).Num();
	if (Crew == 0)
	{
		return;
	}
	// what a right click there would be on (AVLKing::OrderOn): a unit or a building first; then a rock, a tree
	AActor* Under = HoverPick();
	const float Speed = 1.f + VLBuild::ExtraSpeed * (FMath::Min(Crew, VLBuild::PerBuilding) - 1);
	const FString With = FString::Printf(TEXT("%d Builder%s"), Crew, Crew == 1 ? TEXT("") : TEXT("s"));
	if (UVLRocks::IsRock(Under))
	{
		const float Left = UVLRocks::ClearSeconds - (UVLRocks::Get(this) ? UVLRocks::Get(this)->WorkOn(Under) : 0.f);
		Pill(FString::Printf(TEXT("Clear the rock   ·   about %.0f s with %s   ·   right-click (Shift: queue it)"), FMath::Max(1.f, Left / Speed), *With),
			Mouse.X + U(22.f), Mouse.Y + U(24.f), U(16.f), EVLIcon::Hammer, GoldBright, 1.f, false);
		return;
	}
	if (Under && !UVLTrees::IsTree(Under))
	{
		return;
	}
	FVector O, D;
	if (!PCtrl->DeprojectScreenPositionToWorld(Mouse.X / ToCanvas, Mouse.Y / ToCanvas, O, D))
	{
		return;
	}
	// (the ground or a trunk under the pointer: a tree beyond it is not the one pointed at)
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(VLTreeHint), false);
	const float Far = World->LineTraceSingleByChannel(Hit, O, O + D * 1.0e6f, ECC_Visibility, Q) ? Hit.Distance : 1.0e6f;
	UVLTrees::FHit Tree;
	if (!Trees->PickOnRay(O, D, Far + 60.f, Tree))
	{
		return;
	}
	const float Left = Tree.Tree ? Tree.Tree->Seconds - Tree.Tree->Done : UVLTrees::ClearSeconds(Tree.Kind, Tree.Scale);
	Ring(Tree.Foot + FVector(0.f, 0.f, 8.f), FMath::Clamp(110.f * Tree.Scale, 70.f, 160.f), HoverRing, FMath::Max(1.f, U(1.5f)), 20);
	Pill(FString::Printf(TEXT("Fell the tree   ·   about %.0f s with %s   ·   right-click (Shift: queue it)"), FMath::Max(1.f, Left / Speed), *With),
		Mouse.X + U(22.f), Mouse.Y + U(24.f), U(16.f), EVLIcon::Hammer, GoldBright, 1.f, false);
}

void AVLHUD::DrawPlacementReach()
{
	const UVLConstruction* C = UVLConstruction::Get(this);
	if (!C)
	{
		return;
	}
	const FVLPlacement& P = C->GetPlacement();
	const float Reach = P.Kind != EVLBuilding::None ? VLRules::Level(P.Kind, 1).Range : 0.f;
	if (Reach <= 0.f || P.Cells.Num() == 0)
	{
		return;
	}
	// its footprint in its own axes (the plates over it, not the fringe), as the built tower's reach is measured from
	// its walls (AVLHUD::DrawRangeCircles)
	const FVector DX = P.AxisX.GetSafeNormal2D(), DY = P.AxisY.GetSafeNormal2D();
	const float HX = P.AxisX.Size2D(), HY = P.AxisY.Size2D();
	float MinX = 1e9f, MaxX = -1e9f, MinY = 1e9f, MaxY = -1e9f;
	for (int32 i = 0; i < P.Cells.Num() && i < P.CellState.Num(); ++i)
	{
		if (P.CellState[i] > 1)
		{
			continue;       // (the fringe)
		}
		const FVector D = P.Cells[i] - P.Location;
		const float LX = FVector::DotProduct(D, DX), LY = FVector::DotProduct(D, DY);
		MinX = FMath::Min(MinX, LX - HX); MaxX = FMath::Max(MaxX, LX + HX);
		MinY = FMath::Min(MinY, LY - HY); MaxY = FMath::Max(MaxY, LY + HY);
	}
	if (MinX > MaxX)
	{
		MinX = MaxX = MinY = MaxY = 0.f;
	}
	// the sight the fog of war gives it on flat ground (vl.Fog.TowerView x its reach), drawn too where it differs
	float SightK = 1.f;
	if (const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.Fog.TowerView")))
	{
		SightK = V->GetFloat();
	}
	const bool bFog = UVLFog::Get(this) && UVLFog::Get(this)->IsActive();
	const float RefZ = P.Location.Z;
	auto Outline = [&](float R, const FLinearColor& Col, bool bDashed, float Thick)
	{
		const int32 N = 96;
		FVector Prev = FVector::ZeroVector;
		FVector First = FVector::ZeroVector;
		for (int32 i = 0; i <= N; ++i)
		{
			const float Ang = 2.f * PI * (i % N) / N;
			const FVector Dir = DX * FMath::Cos(Ang) + DY * FMath::Sin(Ang);
			// the footprint's corner furthest that way, pushed out along it (the box grown by R: a rounded rectangle)
			const FVector Corner = P.Location + DX * (FMath::Cos(Ang) >= 0.f ? MaxX : MinX) + DY * (FMath::Sin(Ang) >= 0.f ? MaxY : MinY);
			const FVector2D W = FVector2D(Corner) + FVector2D(Dir) * R;
			const FVector S = Project(FVector(W.X, W.Y, GroundZ(W, RefZ) + 15.f));
			if (i > 0 && S.Z > 0.f && Prev.Z > 0.f && (!bDashed || (i & 1)))
			{
				DrawLine(Prev.X, Prev.Y, S.X, S.Y, Col, Thick);
			}
			Prev = S;
		}
	};
	const FLinearColor ReachCol = P.bValid ? RangeCircle : FLinearColor(1.f, 0.3f, 0.25f, 0.8f);
	Outline(Reach, ReachCol, false, FMath::Max(1.f, U(2.5f)));
	if (bFog && !FMath::IsNearlyEqual(SightK, 1.f, 0.01f))
	{
		Outline(Reach * SightK, SightCircle, true, FMath::Max(1.f, U(2.f)));
	}
	// its reach in metres, on the ring's near side (toward the bottom of the view)
	FVector Best = FVector::ZeroVector;
	for (int32 i = 0; i < 16; ++i)
	{
		const float Ang = 2.f * PI * i / 16.f;
		const FVector Dir = DX * FMath::Cos(Ang) + DY * FMath::Sin(Ang);
		const FVector Corner = P.Location + DX * (FMath::Cos(Ang) >= 0.f ? MaxX : MinX) + DY * (FMath::Sin(Ang) >= 0.f ? MaxY : MinY);
		const FVector2D W = FVector2D(Corner) + FVector2D(Dir) * Reach;
		const FVector S = Project(FVector(W.X, W.Y, GroundZ(W, RefZ) + 15.f));
		if (S.Z > 0.f && S.Y > Best.Y) { Best = S; }
	}
	if (Best.Z > 0.f)
	{
		const FString Label = bFog && !FMath::IsNearlyEqual(SightK, 1.f, 0.01f)
			? FString::Printf(TEXT("reach %.0f m  ·  sight %.0f m"), Reach / 100.f, Reach * SightK / 100.f)
			: FString::Printf(TEXT("reach %.0f m"), Reach / 100.f);
		Text(Label, Best.X, Best.Y + U(4.f), U(14.f), ReachCol, AlignCentre, Bold);
	}
}

void AVLHUD::GroundPlates(const TArray<FVector>& Centres, const FVector& AxisX, const FVector& AxisY, const TArray<FLinearColor>& Colours)
{
	if (!Canvas || Centres.Num() == 0)
	{
		return;
	}
	TArray<FCanvasUVTri> Tris;
	Tris.Reserve(Centres.Num() * 2);
	for (int32 i = 0; i < Centres.Num() && i < Colours.Num(); ++i)
	{
		const FVector& C = Centres[i];
		const FVector Q[4] = { Project(C - AxisX - AxisY), Project(C + AxisX - AxisY), Project(C + AxisX + AxisY), Project(C - AxisX + AxisY) };
		if (Q[0].Z <= 0.f || Q[1].Z <= 0.f || Q[2].Z <= 0.f || Q[3].Z <= 0.f)
		{
			continue;
		}
		const FLinearColor Col = ToLinear(Colours[i]);
		FCanvasUVTri A, B;
		A.V0_Pos = FVector2D(Q[0]); A.V1_Pos = FVector2D(Q[1]); A.V2_Pos = FVector2D(Q[2]);
		B.V0_Pos = FVector2D(Q[0]); B.V1_Pos = FVector2D(Q[2]); B.V2_Pos = FVector2D(Q[3]);
		A.V0_Color = A.V1_Color = A.V2_Color = B.V0_Color = B.V1_Color = B.V2_Color = Col;
		Tris.Add(A);
		Tris.Add(B);
	}
	if (Tris.Num() > 0)
	{
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}
}

void AVLHUD::DrawBuildFeedback()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawBuildFeedback);
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLConstruction* C = UVLConstruction::Get(this);
	if (!Battle || !C || Battle->GetState() == EVLMatch::Idle)
	{
		return;
	}
	// ---- placing: plates of about a metre over the footprint (green fine, red refused) and a fringe round it (pale
	// open ground, red where something stands): which ground refuses it, and which way to move it
	if (C->IsPlacing() && C->HasPlacementUnderPointer() && King && !King->IsHeroMode())
	{
		const FVLPlacement& P = C->GetPlacement();
		TArray<FLinearColor> Cols;
		Cols.Reserve(P.CellState.Num());
		for (const uint8 S : P.CellState)
		{
			Cols.Add(S == 0 ? FLinearColor(0.35f, 1.f, 0.45f, P.bValid ? 0.32f : 0.24f) : (S == 1 ? FLinearColor(1.f, 0.25f, 0.18f, 0.62f)
				: (S == 2 ? FLinearColor(0.95f, 0.97f, 0.9f, 0.13f) : FLinearColor(1.f, 0.25f, 0.18f, 0.32f))));
		}
		GroundPlates(P.Cells, P.AxisX, P.AxisY, Cols);
		DrawPlacementReach();
		// the castle's zone (VLBuild::CastleZone round its walls), dashed gold on the ground: a building whose middle is
		// inside rises by itself, no Builder needed (the main game's dashed ring)
		FVector2D ZC, ZH;
		float ZYaw = 0.f;
		if (C->GetPlacing() != EVLBuilding::Mine && C->CastleFootprint(UVLBattle::Ctl(), ZC, ZH, ZYaw))
		{
			const float RefZ = P.Location.Z;
			const FVector2D DX = FVector2D(1.f, 0.f).GetRotated(ZYaw), DY = FVector2D(0.f, 1.f).GetRotated(ZYaw);
			const FLinearColor ZoneCol(1.f, 0.82f, 0.32f, P.bCastleZone ? 0.85f : 0.55f);
			const int32 N = 120;
			FVector Prev = FVector::ZeroVector, Low = FVector::ZeroVector;
			for (int32 i = 0; i <= N; ++i)
			{
				const float Ang = 2.f * PI * (i % N) / N;
				const float CA = FMath::Cos(Ang), SA = FMath::Sin(Ang);
				// the footprint's corner furthest that way, pushed out along it (the box grown by the zone)
				const FVector2D W = ZC + DX * ((CA >= 0.f ? 1.f : -1.f) * ZH.X + CA * VLBuild::CastleZone) + DY * ((SA >= 0.f ? 1.f : -1.f) * ZH.Y + SA * VLBuild::CastleZone);
				const FVector S = Project(FVector(W.X, W.Y, GroundZ(W, RefZ) + 15.f));
				if (i > 0 && S.Z > 0.f && Prev.Z > 0.f && (i & 2))
				{
					DrawLine(Prev.X, Prev.Y, S.X, S.Y, ZoneCol, FMath::Max(1.f, U(2.f)));
				}
				if (S.Z > 0.f && S.Y > Low.Y)
				{
					Low = S;
				}
				Prev = S;
			}
			if (Low.Z > 0.f)
			{
				Text(TEXT("castle's zone: no Builder needed"), Low.X, Low.Y + U(4.f), U(14.f), ZoneCol, AlignCentre, Bold);
			}
		}
	}
	// ---- sites rising and repairs: a bar over each (the main game's construction bar: red "needs a Builder" while
	// nobody works at it; "queued: Builder 1, 2nd" when it is on a Builder's queue, a Shift order)
	TMap<const AActor*, FString> QueuedFor;
	TSet<const AActor*> JobOf;          // (what the player's Builders are at or on their way to: a rock's bar shows)
	if (const UVLConstruction* Cons = UVLConstruction::Get(this))
	{
		TArray<AVLKing*> Crew;
		Cons->GetBuilders(UVLBattle::Ctl(), Crew);
		for (AVLKing* Bu : Crew)
		{
			const UVLBuilderWork* BW = UVLBuilderWork::For(Bu, false);
			if (!BW)
			{
				continue;
			}
			if (const AActor* Job = BW->GetJob())
			{
				JobOf.Add(Job);
			}
			int32 Place = BW->GetJob() ? 1 : 0;
			for (const UVLBuilderWork::FTask& T : BW->GetTasks())
			{
				++Place;
				if (const AActor* On = T.Building.Get(); On && !QueuedFor.Contains(On))
				{
					QueuedFor.Add(On, FString::Printf(TEXT("queued: %s, #%d"), *Bu->GetDisplayName(), Place));
				}
			}
		}
	}
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		if (!B.IsAlive() || (!B.IsSite() && !B.bRepairing) || (!UVLBattle::Commands(B.Team) && !B.IsSite()) || !UVLFog::InSight(B.Actor.Get()))
		{
			continue;
		}
		const FVector S = Project(TopOf(B.Actor.Get()));
		if (S.Z <= 0.f)
		{
			continue;
		}
		const float W = U(110.f), H = U(9.f), IS = U(24.f);
		const float X = FMath::RoundToFloat(S.X - W * 0.5f + IS * 0.5f), Y = FMath::RoundToFloat(S.Y - (B.Queue.Num() > 0 ? U(26.f) : 0.f));
		const bool bEnemy = B.Team == UVLBattle::Foe();
		Icon(EVLIcon::Hammer, X - IS - U(5.f), Y + H * 0.5f - IS * 0.5f, IS, FLinearColor::White, bEnemy);
		if (B.IsSite())
		{
			Meter(X, Y, W, H, B.Build, bEnemy ? FLinearColor(0.95f, 0.4f, 0.3f, 1.f) : GoldBright);
			// (in the castle's zone it rises with no Builder: its percentage, never "needs a Builder")
			const bool bRising = B.BuildersAt > 0 || C->SiteRate(B) > 0.f;
			const FString* Queued = bRising ? nullptr : QueuedFor.Find(B.Actor.Get());
			const FString Label = bRising ? FString::Printf(TEXT("%d%%%s"), FMath::FloorToInt(B.Build * 100.f), B.BuildersAt > 1 ? *FString::Printf(TEXT("  x%d"), B.BuildersAt) : TEXT(""))
				: (Queued ? *Queued : FString(TEXT("needs a Builder")));
			Text(Label, X + W + U(6.f), Y - U(5.f), U(14.f), bRising || Queued ? Parchment : Refuse, AlignLeft, Bold);
		}
		else
		{
			Meter(X, Y, W, H, B.Health / FMath::Max(B.MaxHealth, 1.f), Good);
			Text(TEXT("repairing"), X + W + U(6.f), Y - U(5.f), U(14.f), Parchment, AlignLeft, Bold);
		}
	}
	// ---- the same bar for the Builders' other timed work: a rock being cleared (VLRocks.*: while a Builder is at it,
	// on the way to it or has it queued), and the castle's paid corner repairs (VLCastleCorners.cpp), one over each
	// corner being mended
	auto WorkBar = [this](const FVector& World, float Frac, const FString& Label, bool bWaiting, const FLinearColor& Fill, float Width = 110.f)
	{
		const FVector S = Project(World);
		if (S.Z <= 0.f)
		{
			return;
		}
		const float W = U(Width), H = U(9.f), IS = U(24.f);
		const float X = FMath::RoundToFloat(S.X - W * 0.5f + IS * 0.5f), Y = FMath::RoundToFloat(S.Y);
		Icon(EVLIcon::Hammer, X - IS - U(5.f), Y + H * 0.5f - IS * 0.5f, IS, FLinearColor::White, false);
		Meter(X, Y, W, H, Frac, Fill);
		Text(Label, X + W + U(6.f), Y - U(5.f), U(14.f), bWaiting ? Refuse : Parchment, AlignLeft, Bold);
	};
	if (const UVLRocks* Rocks = UVLRocks::Get(this))
	{
		TArray<UVLRocks::FWorkView> Works;
		Rocks->GetWork(Works);
		for (const UVLRocks::FWorkView& R : Works)
		{
			const FString* Queued = QueuedFor.Find(R.Rock);
			if ((R.Builders == 0 && !Queued && !JobOf.Contains(R.Rock)) || !UVLFog::InSight(R.Rock))
			{
				continue;       // (a rock left half cleared, with nobody to finish it, shows nothing)
			}
			const FString Label = R.Builders > 0 || !Queued ? FString::Printf(TEXT("%d%%%s"), FMath::FloorToInt(R.Frac * 100.f), R.Builders > 1 ? *FString::Printf(TEXT("  x%d"), R.Builders) : TEXT(""))
				: *Queued;
			WorkBar(TopOf(R.Rock), R.Frac, Label, false, GoldBright);
		}
	}
	// (and a tree being felled: VLTrees.*, the same rule)
	if (const UVLTrees* Trees = UVLTrees::Get(this))
	{
		TArray<UVLTrees::FWorkView> Works;
		Trees->GetWork(Works);
		for (const UVLTrees::FWorkView& T : Works)
		{
			const FString* Queued = QueuedFor.Find(T.Tree);
			if ((T.Builders == 0 && !Queued && !JobOf.Contains(T.Tree)) || !UVLFog::InSight(T.Tree))
			{
				continue;
			}
			const FString Label = T.Builders > 0 || !Queued ? FString::Printf(TEXT("%d%%%s"), FMath::FloorToInt(T.Frac * 100.f), T.Builders > 1 ? *FString::Printf(TEXT("  x%d"), T.Builders) : TEXT(""))
				: *Queued;
			WorkBar(TopOf(T.Tree), T.Frac, Label, false, GoldBright);
		}
	}
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		if (B.Kind != EVLBuilding::Castle || !B.IsAlive() || !UVLBattle::Commands(B.Team) || !B.Actor.IsValid())
		{
			continue;
		}
		const float CMax = FMath::Max(Battle->CornerMaxHealth(B), 1.f);
		for (int32 i = 0; i < VLRules::CastleCorners(B.Level); ++i)
		{
			if (B.bCornerRepair[i])
			{
				const FString* Queued = B.BuildersAt > 0 ? nullptr : QueuedFor.Find(B.Actor.Get());
				const FString Label = B.BuildersAt > 0 ? FString::Printf(TEXT("mending%s"), B.BuildersAt > 1 ? *FString::Printf(TEXT("  x%d"), B.BuildersAt) : TEXT(""))
					: (Queued ? *Queued : FString(TEXT("needs a Builder")));
				WorkBar(Battle->CornerPoint(B.Actor.Get(), i, 1000.f), B.CornerHealth[i] / CMax, Label, B.BuildersAt == 0 && !Queued, Good, 60.f);
			}
		}
	}
}

// ---------------------------------------------------------------------------- a site's panel, Cancel and Demolish

bool AVLHUD::DrawSitePanel(const FBox2D& Box, AActor* Building)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	const FVLBuildingState* St = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!St || !C || !St->IsSite())
	{
		return false;
	}
	const bool bPlayer = UVLBattle::Commands(St->Team);
	const float X = Box.Min.X + U(18.f), Y = Box.Min.Y + U(12.f);
	Icon(BuildIcon(St->Kind), X, Y, U(42.f), FLinearColor::White, St->Team == UVLBattle::Foe());
	Text(St->Name, X + U(52.f), Y - U(2.f), U(22.f), bPlayer ? GoldBright : FLinearColor(1.f, 0.55f, 0.45f, 1.f), AlignLeft, Bold);
	const bool bClaim = Building->ActorHasTag(TEXT("Claim"));
	Text(bClaim ? (bPlayer ? TEXT("Your kingdom  ·  being claimed") : TEXT("Enemy kingdom  ·  being claimed")) : bPlayer ? TEXT("Your kingdom  ·  being built") : TEXT("Enemy kingdom  ·  being built"), X + U(52.f), Y + U(25.f), U(14.f), bPlayer ? DimInk : Refuse);
	// how far it has risen, and how long it has to go at the rate it rises now
	const VLBuild::FSpec* Spec = VLBuild::Spec(St->Kind);
	const float Work = (1.f - St->Build) * (Spec ? Spec->Seconds : 16.f);
	const float Rate = C->SiteRate(*St);         // (Builders at it, and the castle's workers in its zone)
	const bool bZone = !bClaim && C->InCastleZone(St->Team, Building->GetActorLocation());
	const float MW = U(330.f), HY = Y + U(56.f);
	Meter(X, HY, MW, U(10.f), St->Build, GoldBright);
	Text(Rate > 0.f ? FString::Printf(TEXT("%d%%  ·  %s left"), FMath::FloorToInt(St->Build * 100.f), *Countdown(Work / Rate)) : FString::Printf(TEXT("%d%%  ·  waiting"), FMath::FloorToInt(St->Build * 100.f)),
		X + MW + U(10.f), HY - U(5.f), U(15.f), Parchment, AlignLeft, Bold);
	const float LY = HY + U(24.f);
	if (St->BuildersAt > 0)
	{
		Portrait(EVLPortrait::Builder, X, LY - U(3.f), U(22.f), FLinearColor::White, !bPlayer);
		Text(bZone ? FString::Printf(TEXT("The castle's workers and %d Builder%s at its walls (each Builder: +%.0f%%, up to %d)"), St->BuildersAt, St->BuildersAt == 1 ? TEXT("") : TEXT("s"), VLBuild::ExtraSpeed * 100.f, VLBuild::PerBuilding)
			: FString::Printf(TEXT("%d Builder%s at its walls (each beyond the first: +%.0f%%, up to %d)"), St->BuildersAt, St->BuildersAt == 1 ? TEXT("") : TEXT("s"), VLBuild::ExtraSpeed * 100.f, VLBuild::PerBuilding),
			X + U(27.f), LY, U(14.f), Parchment);
	}
	else if (bZone)
	{
		Text(bPlayer ? TEXT("Near the castle: its workers raise it (Builders speed it up)") : TEXT("Near the castle: its workers raise it"), X, LY, U(14.f), Parchment);
	}
	else
	{
		Text(bPlayer ? TEXT("No Builder at work: select Builders and right-click it") : TEXT("No Builder at work"), X, LY, U(14.f), Refuse);
	}
	Text(FString::Printf(TEXT("Health %d / %d: it rises with the walls"), FMath::CeilToInt(St->Health), FMath::RoundToInt(St->MaxHealth)), X, LY + U(22.f), U(13.f), DimInk);
	if (!bPlayer)
	{
		return true;
	}
	// ---- Cancel: three quarters of its price back
	const float RW = U(190.f);
	const FBox2D R(FVector2D(Box.Max.X - U(16.f) - RW, Box.Min.Y + U(16.f)), FVector2D(Box.Max.X - U(16.f), Box.Max.Y - U(16.f)));
	const FVLCost Back = C->RefundFor(Building);
	const FBtn B = Button(R, VLId::SiteCancel);
	ButtonFrame(R, B, true);
	const float Lift = B.bHeld ? U(1.f) : 0.f;
	Icon(EVLIcon::Cancel, R.Min.X + U(9.f), R.Min.Y + U(12.f) + Lift, U(44.f));
	const float TX = R.Min.X + U(62.f);
	Text(TEXT("Cancel"), TX, R.Min.Y + U(30.f) + Lift, U(14.f), Parchment, AlignLeft, Bold);
	KeyCap(TEXT("Del"), R.Max.X - U(6.f), R.Min.Y + U(6.f), true);
	Icon(EVLIcon::Coin, TX, R.Min.Y + U(53.f) + Lift, U(17.f));
	Text(FString::Printf(TEXT("+%d"), Back.Gold), TX + U(21.f), R.Min.Y + U(52.f) + Lift, U(16.f), GoldBright, AlignLeft, Bold);
	Text(FString::Printf(TEXT("%d%% of its price back"), FMath::RoundToInt(VLBuild::CancelRefund * 100.f)), R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), DimInk);
	if (B.bHover)
	{
		SetTooltip(R, TEXT("Cancel the site   [Delete]"), { FString::Printf(TEXT("Its walls come down and %s comes back (%d%% of its price)."), *CostLine(Back), FMath::RoundToInt(VLBuild::CancelRefund * 100.f)) });
	}
	if (B.bClicked)
	{
		Click();
		C->CancelSite(Building);
	}
	return true;
}

float AVLHUD::DrawDemolishTab(const FBox2D& Box, AActor* Building)
{
	// the main game's Demolish tab on the panel's top edge: a finished building of yours (not the castle); the first
	// press asks and shows what comes back, the second (within 3 s) pulls it down
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	const FVLBuildingState* St = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!St || !C || !St->IsAlive() || St->IsSite() || !UVLBattle::Commands(St->Team) || St->Kind == EVLBuilding::Castle)
	{
		return Box.Max.X - U(16.f);
	}
	const bool bAsked = C->IsDemolishAsked(Building);
	const FVLCost Back = C->RefundFor(Building);
	const FString Label = bAsked ? FString::Printf(TEXT("Again: +%d gold"), Back.Gold) : FString(TEXT("Demolish"));
	const float W = TextSize(Label, U(13.f), Bold).X + U(46.f), H = U(28.f);
	const FBox2D Tab(FVector2D(Box.Max.X - U(16.f) - W, Box.Min.Y - H + U(2.f)), FVector2D(Box.Max.X - U(16.f), Box.Min.Y + U(2.f)));
	Block(Tab);
	const FBtn B = Button(Tab, VLId::Demolish);
	Fill(Tab.Min.X, Tab.Min.Y, W, H, A(bAsked ? Refuse : Bronze, 0.95f));
	Fill(Tab.Min.X + U(1.f), Tab.Min.Y + U(1.f), W - U(2.f), H - U(1.f), A(B.bHover ? ButtonHot : PanelFill, 0.97f));
	Icon(EVLIcon::Disband, Tab.Min.X + U(8.f), Tab.Min.Y + (H - U(18.f)) * 0.5f, U(18.f));
	TextIn(FBox2D(Tab.Min + FVector2D(U(32.f), 0.f), Tab.Max), Label, U(13.f), bAsked ? GoldBright : Parchment, AlignLeft, Bold);
	if (B.bHover)
	{
		SetTooltip(Tab, TEXT("Demolish   [Delete, twice]"), { FString::Printf(TEXT("Pull it down: %s back (%d%% of its price and its levels; its training queue in full)."),
			*CostLine(Back), FMath::RoundToInt(VLBuild::DemolishRefund * 100.f)), TEXT("Click again within 3 s to confirm.") });
	}
	if (B.bClicked)
	{
		Click();
		C->AskDemolish(Building);
	}
	return Tab.Min.X - U(6.f);
}

void AVLHUD::DrawRotateTab(const FBox2D& Box, AActor* Building, float RightX)
{
	// beside the Demolish tab: a finished building of yours (not the castle) turns a quarter turn clockwise where it
	// stands (UVLConstruction::Rotate), if it fits that way (a claimed mine too); the map's own buildings say why not
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	const FVLBuildingState* St = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!St || !C || !St->IsAlive() || St->IsSite() || !UVLBattle::Commands(St->Team) || St->Kind == EVLBuilding::Castle)
	{
		return;
	}
	const FString Why = C->RotateRefusalCached(Building);
	const bool bEnabled = Why.IsEmpty();
	const FString Label(TEXT("Rotate"));
	const float KW = U(24.f);
	const float W = TextSize(Label, U(13.f), Bold).X + U(46.f) + KW, H = U(28.f);
	const FBox2D Tab(FVector2D(RightX - W, Box.Min.Y - H + U(2.f)), FVector2D(RightX, Box.Min.Y + U(2.f)));
	Block(Tab);
	const FBtn B = Button(Tab, VLId::Rotate);
	Fill(Tab.Min.X, Tab.Min.Y, W, H, A(Bronze, 0.95f));
	Fill(Tab.Min.X + U(1.f), Tab.Min.Y + U(1.f), W - U(2.f), H - U(1.f), A(B.bHover && bEnabled ? ButtonHot : PanelFill, 0.97f));
	Icon(EVLIcon::Patrol, Tab.Min.X + U(8.f), Tab.Min.Y + (H - U(18.f)) * 0.5f, U(18.f));
	TextIn(FBox2D(Tab.Min + FVector2D(U(32.f), 0.f), Tab.Max), Label, U(13.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
	KeyCap(TEXT("T"), Tab.Max.X - U(5.f), Tab.Min.Y + U(5.f), bEnabled);
	if (B.bHover)
	{
		TArray<FString> Lines;
		Lines.Add(TEXT("Turn it a quarter turn clockwise where it stands: its gate and yard, its props and whoever waits in it turn with it."));
		Lines.Add(TEXT("Free. It must fit the new way round, as when it was placed."));
		if (!bEnabled) { Lines.Add(Why + TEXT(".")); }
		SetTooltip(Tab, TEXT("Rotate   [T]"), Lines);
	}
	if (B.bClicked)
	{
		// (refused: UVLConstruction::Rotate says why and plays the error)
		if (C->Rotate(Building)) { Click(); }
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: rotate %s%s"), *St->Name, bEnabled ? TEXT("") : *(TEXT(" (") + Why + TEXT(")")));
	}
}

void AVLHUD::DrawClaimPanel(const FBox2D& Box, AActor* Mine)
{
	// A mine is never built: a free one of the map is claimed. Its panel says what it gives and what the claim costs;
	// Claim sends the selected Builders (none selected: the nearest free one), as a right click on it with Builders does
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	const VLBuild::FSpec* Spec = VLBuild::Spec(EVLBuilding::Mine);
	if (!Battle || !C || !Spec)
	{
		return;
	}
	const FVLBuildingState* St = Battle->FindBuilding(Mine);
	const bool bAbandoned = St && St->bDestroyed;
	const float X = Box.Min.X + U(18.f), Y = Box.Min.Y + U(12.f);
	Icon(EVLIcon::Mine, X, Y, U(42.f));
	Text(VLRules::Name(EVLBuilding::Mine), X + U(52.f), Y - U(2.f), U(22.f), Parchment, AlignLeft, Bold);
	Text(bAbandoned ? TEXT("Abandoned: nobody's") : TEXT("Neutral: nobody's"), X + U(52.f), Y + U(25.f), U(14.f), DimInk);
	const VLRules::FLevel& Lv = VLRules::Level(EVLBuilding::Mine, 1);
	const float LY = Y + U(60.f);
	Icon(EVLIcon::Coin, X, LY, U(20.f));
	Text(FString::Printf(TEXT("+%d gold every %.0f s to whoever claims it"), FMath::RoundToInt(Lv.Yield * Battle->IncomeScale(UVLBattle::Ctl())), VLRules::PayoutInterval), X + U(27.f), LY, U(15.f), Parchment);
	Portrait(EVLPortrait::Builder, X, LY + U(25.f), U(22.f));
	Text(TEXT("Select Builders and right-click it, or press Claim"), X + U(27.f), LY + U(28.f), U(14.f), DimInk);
	if (!Battle->IsPlaying())
	{
		return;
	}
	const FString Why = C->ClaimRefusal(Mine, UVLBattle::Ctl());
	const bool bEnabled = Why.IsEmpty();
	const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= Spec->Cost.Gold;
	const float RW = U(190.f);
	const FBox2D R(FVector2D(Box.Max.X - U(16.f) - RW, Box.Min.Y + U(16.f)), FVector2D(Box.Max.X - U(16.f), Box.Max.Y - U(16.f)));
	FBtn B = Button(R, VLId::ClaimMine);
	if (!bEnabled) { B.Hot *= 0.3f; }
	ButtonFrame(R, B, bEnabled);
	const float Lift = B.bHeld ? U(1.f) : 0.f;
	Icon(EVLIcon::Hammer, R.Min.X + U(9.f), R.Min.Y + U(12.f) + Lift, U(44.f), bEnabled ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
	const float TX = R.Min.X + U(62.f);
	Text(TEXT("Claim"), TX, R.Min.Y + U(30.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
	Icon(EVLIcon::Coin, TX, R.Min.Y + U(53.f) + Lift, U(17.f));
	Text(FString::FromInt(Spec->Cost.Gold), TX + U(21.f), R.Min.Y + U(52.f) + Lift, U(16.f), bGold ? Gold : Refuse, AlignLeft, Bold);
	Text(FString::Printf(TEXT("Builders work it: %.0f s"), Spec->Seconds), R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), DimInk);
	if (B.bHover)
	{
		TArray<FString> Lines;
		Lines.Add(TEXT("Mines are not built: this one is part of the land. Builders claim it for your kingdom."));
		Lines.Add(FString::Printf(TEXT("Cost %s   ·   %.0f s with one Builder at it, faster with more (up to %d)."), *CostLine(Spec->Cost), Spec->Seconds, VLBuild::PerBuilding));
		Lines.Add(TEXT("Or: select Builders and right-click the mine. Until the claim is done it gives nothing."));
		if (!bEnabled) { Lines.Add(Why + TEXT(".")); }
		SetTooltip(R, TEXT("Claim the mine   [Builders: right-click it]"), Lines);
	}
	if (B.bClicked)
	{
		TArray<AVLKing*> Units;
		if (Command) { Command->GetSelection(Units); }
		const bool bOk = C->ClaimMine(Mine, UVLBattle::Ctl(), Units.FilterByPredicate([](const AVLKing* U2) { return UVLBuilderWork::IsBuilder(U2); })) != nullptr;
		if (bOk) { Click(); }
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: claim the mine -> %s"), bOk ? TEXT("claimed") : *Why);
	}
}

void AVLHUD::DrawBuilderButton(const FBox2D& R, AActor* Castle)
{
	// the castle trains Builders (the main game's Citadel, Y): 120 gold + 80 food, 14 s, no housing but a limit by the
	// castle's level
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	if (!Battle || !C)
	{
		return;
	}
	const VLRules::FTroop& T = VLRules::Troop(TEXT("Builder"));
	int32 Queued = 0;
	const int32 Have = C->CountBuilders(UVLBattle::Ctl(), &Queued);
	const int32 Max = VLBuild::MaxBuilders(Battle->GetCastleLevel(UVLBattle::Ctl()));
	const FString Why = Battle->TrainRefusal(Castle, TEXT("Builder"));
	const bool bEnabled = Why.IsEmpty();
	const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= T.Cost.Gold;
	const bool bFood = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Food) >= T.Cost.Food;
	const bool bCapped = Have + Queued >= Max;
	FBtn B = Button(R, VLId::RecruitBuilder);
	if (!bEnabled) { B.Hot *= 0.3f; }
	ButtonFrame(R, B, bEnabled);
	const float Lift = B.bHeld ? U(1.f) : 0.f;
	const float PS = U(48.f);
	Portrait(EVLPortrait::Builder, R.Min.X + U(9.f), R.Min.Y + U(12.f) + Lift, PS, bEnabled ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
	const float TX = R.Min.X + U(16.f) + PS;
	Text(TEXT("Builder"), TX, R.Min.Y + U(30.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
	const float CY = R.Min.Y + U(52.f) + Lift;
	Icon(EVLIcon::Coin, TX, CY + U(1.f), U(17.f));
	const float GW = Text(FString::FromInt(T.Cost.Gold), TX + U(21.f), CY, U(16.f), bGold ? Gold : Refuse, AlignLeft, Bold);
	Icon(EVLIcon::Food, TX + U(27.f) + GW, CY + U(1.f), U(17.f));
	Text(FString::FromInt(T.Cost.Food), TX + U(48.f) + GW, CY, U(16.f), bFood ? FoodColor : Refuse, AlignLeft, Bold);
	const FString Status = bCapped ? FString::Printf(TEXT("Builders %d/%d"), Have + Queued, Max) : FString::Printf(TEXT("Trains in %.0f s  ·  %d/%d"), Battle->TrainSeconds(Castle, TEXT("Builder")), Have + Queued, Max);
	Text(Status, R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), bCapped ? Amber : DimInk);
	if (B.bClicked)
	{
		const int32 N = Battle->Train(Castle, (PCtrl && (PCtrl->IsInputKeyDown(EKeys::LeftShift) || PCtrl->IsInputKeyDown(EKeys::RightShift))) ? VLRules::RecruitBatch : 1, false, TEXT("Builder"));
		RecruitFlashTime = Now;
		bRecruitAccepted = N > 0;
		if (N > 0) { Click(); }
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: train a Builder -> %d queued%s"), N, N > 0 ? TEXT("") : *(TEXT(" (") + Why + TEXT(")")));
	}
	if (B.bHover)
	{
		TArray<FString> Lines;
		Lines.Add(TEXT("Raises buildings (away from the castle only Builders build; near it they speed it up) and repairs them. Never picks a fight."));
		Lines.Add(FString::Printf(TEXT("Cost %s   ·   trains in %.0f s   ·   takes no housing"), *CostLine(T.Cost), Battle->TrainSeconds(Castle, TEXT("Builder"))));
		Lines.Add(FString::Printf(TEXT("Builders: %d of %d (raising the castle allows more)."), Have + Queued, Max));
		if (!Why.IsEmpty()) { Lines.Add(Why + TEXT(".")); }
		SetTooltip(R, TEXT("Builder"), Lines);
	}
}

// ---------------------------------------------------------------------------- the top bar's chips

float AVLHUD::TopChipsWidth() const
{
	return 3.f * U(View.X < U(1700.f) ? 98.f : 110.f);
}

void AVLHUD::DrawTopChips(float X, float Y, float H)
{
	// The main game's Builders and Scout counters, and the hero: a portrait chip each with its count or state. A click
	// selects them, a second within 0.35 s also looks at them (the hero's: his hero view).
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Battle || !C || !Command || !King)
	{
		return;
	}
	const bool bCompact = View.X < U(1700.f);
	const float Wide[3] = { bCompact ? U(98.f) : U(110.f), bCompact ? U(98.f) : U(110.f), bCompact ? U(98.f) : U(110.f) };
	auto Row = [&](float AtX) { return FBox2D(FVector2D(AtX, Y), FVector2D(AtX + U(300.f), Y + H)); };
	float CX = X;
	for (int32 i = 0; i < 3; ++i)
	{
		const FBox2D Seg(FVector2D(CX - U(8.f), Y), FVector2D(CX + Wide[i] - U(14.f), Y + H));
		const FBtn B = Button(Seg, VLId::TopChip + i);
		const bool bTip = B.bHover && ChipList == 0;
		TArray<AVLKing*> Who;
		FString Count, SubText;
		FLinearColor Col = Parchment;
		FString Title;
		TArray<FString> Lines;
		EVLPortrait Face = EVLPortrait::King;
		float Bar = -1.f;
		bool bLocked = false;
		// the heroes (King David, and Jonathan: locked until the castle's level 3, then for sale, then in the field):
		// with a castle the hero's chip always opens their list, as the Builders' does (DrawChipList 3)
		AVLTroop* Jonathan = Battle->GetJonathan(UVLBattle::Ctl());
		const bool bJonathanOwned = Jonathan || Battle->HasJonathanCome(UVLBattle::Ctl()) || Battle->IsJonathanBought(UVLBattle::Ctl());
		const bool bHeroes = i == 0 && (bJonathanOwned || (Battle->GetCastle(UVLBattle::Ctl()) && UVLBattle::JonathanFor(UVLBattle::Ctl())));
		if (i == 0)
		{
			// the hero: his health, or how long until he rises again at the castle
			Title = TEXT("King David");
			AVLKing* Hero = PlayersKing(Battle, GetWorld());
			if (Hero && Hero->IsAlive())
			{
				// (2026-12-07: how many heroes stand of those he has, as the Builders' chip; a hero's health is in one
				// place only: the hero view's bottom bar, the heroes' list, his bar in the world)
				Who.Add(Hero);
				Count = FString::Printf(TEXT("%d/%d"), 1 + (Jonathan && Jonathan->IsAlive() ? 1 : 0), 1 + (bJonathanOwned ? 1 : 0));
				Col = Hero->GetHealthFrac() < 0.34f ? Refuse : Parchment;
				if (bTip)
				{
					Lines.Add(FString::Printf(TEXT("Your hero: %.0f / %.0f health."), Hero->GetHealth(), Hero->MaxHealth));
				}
			}
			else if (Hero)
			{
				const float Left = FMath::Max(0.f, VLRules::KingRespawnSeconds - Hero->DeadFor());
				Count = Battle->GetCastle(UVLBattle::Ctl()) ? Countdown(Left) : FString(TEXT("fallen"));
				Col = Refuse;
				if (bTip)
				{
					Lines.Add(Battle->GetCastle(UVLBattle::Ctl()) ? FString::Printf(TEXT("Fallen: he rises again at the castle in %s."), *Countdown(Left)) : FString(TEXT("Fallen, and his castle with him.")));
				}
			}
			else
			{
				Count = TEXT("-");
				Col = DimInk;
			}
			if (bHeroes)
			{
				Title = bJonathanOwned ? TEXT("Heroes: King David and Jonathan") : TEXT("Heroes");
				if (bTip)
				{
					if (Jonathan && Jonathan->IsAlive())
					{
						Lines.Add(FString::Printf(TEXT("Jonathan: %.0f / %.0f health."), Jonathan->GetHealth(), Jonathan->MaxHealth));
					}
					else if (bJonathanOwned)
					{
						Lines.Add(FString::Printf(TEXT("Jonathan: fallen, back at the castle in %s."), *Countdown(Battle->GetJonathanWait(UVLBattle::Ctl()))));
					}
					else if (!Battle->IsJonathanUnlocked(UVLBattle::Ctl()))
					{
						Lines.Add(FString::Printf(TEXT("Jonathan, the archer prince: locked (unlocks at Castle level %d)."), VLRules::JonathanCastleLevel));
					}
					else
					{
						Lines.Add(FString::Printf(TEXT("Jonathan, the archer prince: unlocked. Buy him in the list: %d gold + %d food, at the castle at once."), VLRules::JonathanGold, VLRules::JonathanFood));
					}
					Lines.Add(TEXT("Click: the list of your heroes (click one to go to him, twice to play him)."));
				}
			}
			else if (bTip)
			{
				Lines.Add(TEXT("Click: select him   ·   twice: his hero view."));
			}
		}
		else if (i == 1)
		{
			// the Builders: alive (+ in training) against the castle's limit
			Title = TEXT("Builders");
			Face = EVLPortrait::Builder;
			int32 Queued = 0;
			C->GetBuilders(UVLBattle::Ctl(), Who);
			C->CountBuilders(UVLBattle::Ctl(), &Queued);
			const int32 Max = VLBuild::MaxBuilders(Battle->GetCastleLevel(UVLBattle::Ctl()));
			Count = FString::Printf(TEXT("%d/%d"), Who.Num(), Max);
			SubText = Queued > 0 ? FString::Printf(TEXT("+%d"), Queued) : FString();
			Col = Who.Num() == 0 ? DimInk : (Who.Num() + Queued >= Max ? Amber : Parchment);
			if (bTip)
			{
				int32 Busy = 0;
				for (AVLKing* U2 : Who)
				{
					Busy += UVLBuilderWork::IsAtWork(U2) ? 1 : 0;
				}
				Lines.Add(FString::Printf(TEXT("Builders / most you may have (%d; raising the castle allows more). %d at work."), Max, Busy));
				Lines.Add(TEXT("Builders raise buildings away from the castle (B; near it they rise by themselves) and repair them (X)."));
				Lines.Add(FString::Printf(TEXT("Trained at the castle: %s. They take no housing."), *CostLine(VLRules::Troop(TEXT("Builder")).Cost)));
				Lines.Add(TEXT("Click: the list of them and what each is doing (click one to go to it)."));
			}
		}
		else
		{
			// the Spy: in the field / in training against the one a kingdom may have, the wait before the next, or locked
			Title = TEXT("Spy");
			Face = EVLPortrait::Spy;
			int32 Queued = 0;
			const int32 Ctl = UVLBattle::Ctl();
			const int32 Alive = Battle->GetSpyCount(Ctl, &Queued);
			bLocked = Battle->GetCastleLevel(Ctl) < VLRules::SpyCastleLevel;
			const float Wait = Battle->GetSpyCooldown(Ctl);
			if (Alive > 0)
			{
				for (AVLKing* U2 : Battle->AllUnits())
				{
					if (U2 && U2->IsAlive() && U2->Team == Ctl && U2->KindId() == EVLUnitKind::Spy)
					{
						Who.Add(U2);
					}
				}
			}
			Count = FString::Printf(TEXT("%d/%d"), Alive, VLRules::MaxSpies);
			SubText = Queued > 0 ? FString::Printf(TEXT("+%d"), Queued) : (!bLocked && Wait > 0.f && Alive == 0 ? Countdown(Wait) : FString());
			Col = bLocked || Alive == 0 ? DimInk : Parchment;
			if (bTip)
			{
				if (bLocked) { Lines.Add(FString::Printf(TEXT("Locked: raise the castle to level %d to train one."), VLRules::SpyCastleLevel)); }
				else
				{
					Lines.Add(Alive > 0 ? TEXT("Your Spy is in the field. Click: its row (what it is doing; click it to go to it).") : (Queued > 0 ? TEXT("Your Spy is in training.") : TEXT("No Spy in the field.")));
					if (Wait > 0.f) { Lines.Add(FString::Printf(TEXT("The next can be trained in %s."), *Countdown(Wait))); }
				}
				Lines.Add(TEXT("Trained at the castle: one at a time. Fast, sees far, hard to notice."));
			}
		}
		if (B.Hot > 0.f && Who.Num() > 0) { RoundBox(FBox2D(FVector2D(Seg.Min.X, Seg.Min.Y + U(6.f)), FVector2D(Seg.Max.X, Seg.Max.Y - U(6.f))), U(RadiusButton), A(ButtonHot, 0.5f * B.Hot)); }
		const float PS = U(32.f);
		Portrait(Face, CX, Y + (H - PS) * 0.5f, PS, bLocked ? FLinearColor(0.45f, 0.45f, 0.5f, 0.85f) : (Who.Num() == 0 && i == 0 ? FLinearColor(1.f, 0.55f, 0.5f, 0.85f) : FLinearColor::White));
		const float TX = CX + PS + U(6.f);
		if (Bar >= 0.f)
		{
			// the hero's health: a short bar under his number
			TextIn(FBox2D(FVector2D(TX, Y), FVector2D(TX + U(300.f), Y + H - U(10.f))), Count, U(19.f), Col, AlignLeft, Bold);
			Meter(TX, Y + H - U(17.f), Wide[i] - PS - U(30.f), U(5.f), Bar, Health(Bar));
		}
		else
		{
			const float CW = TextIn(Row(TX), Count, Count.Len() > 5 ? U(15.f) : U(20.f), Col, AlignLeft, Bold);
			if (!SubText.IsEmpty()) { TextIn(Row(TX + CW + U(4.f)), SubText, U(13.f), DimInk, AlignLeft); }
		}
		const int32 ListId = bHeroes ? 3 : i;
		if (bHeroes)
		{
			// a second, smaller face over the first's corner: there is more than one hero (the list opens on a click)
			const float JS = U(20.f);
			// (not his yet: grey while locked, gold-washed when he can be bought; fallen: red)
			const FLinearColor JT = Jonathan && Jonathan->IsAlive() ? FLinearColor::White : (bJonathanOwned ? FLinearColor(1.f, 0.55f, 0.5f, 0.85f)
				: (Battle->IsJonathanUnlocked(UVLBattle::Ctl()) ? FLinearColor(1.f, 0.86f, 0.45f, 0.95f) : FLinearColor(0.45f, 0.45f, 0.5f, 0.8f)));
			Portrait(EVLPortrait::Jonathan, CX + PS - JS * 0.6f, Y + (H - PS) * 0.5f + PS - JS * 0.75f, JS, JT);
		}
		if ((i > 0 || bHeroes) && ChipList == ListId)
		{
			// (its list is open under it: lit, with a chevron)
			RoundBox(FBox2D(FVector2D(Seg.Min.X + U(8.f), Seg.Max.Y - U(8.f)), FVector2D(Seg.Max.X - U(8.f), Seg.Max.Y - U(5.f))), U(2.f), GoldBright);
			ChipListChip = Seg;
		}
		if (B.bHover && ChipList == 0) { SetTooltip(FBox2D(FVector2D(CX, Y), FVector2D(CX, Y + H + U(4.f))), Title, Lines); }
		if (B.bClicked && (i > 0 || bHeroes))
		{
			// the Builders' and the Spy's chips open a list of them (each with what it is doing), and the hero's when
			// there is more than one: DrawChipList
			Click();
			// twice quickly on the Builders' or the Spy's chip: play one (the Spy; the Builder selected, else the first),
			// as a double click on it in the world (the owner 2026-11-30)
			const bool bDouble = !bHeroes && LastChip == i && Now - LastChipTime < 0.35 && Who.Num() > 0;
			LastChip = i;
			LastChipTime = Now;
			if (bDouble && !King->IsHeroMode())
			{
				AVLKing* const* Sel = Who.FindByPredicate([Command](const AVLKing* U2) { return Command->IsSelected(U2); });
				PendingHeroView = Sel ? *Sel : Who[0];
				ChipList = 0;
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: top bar %s: %s played"), *Title, *PendingHeroView->GetDisplayName());
			}
			else if (!King->IsHeroMode())
			{
				ChipList = ChipList == ListId ? 0 : ListId;
				ChipListChip = Seg;
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: top bar %s: list %s (%d)"), *Title, ChipList == ListId ? TEXT("opened") : TEXT("closed"), bHeroes ? 2 : Who.Num());
			}
		}
		else if (B.bClicked)
		{
			const bool bDouble = LastChip == i && Now - LastChipTime < 0.35;
			LastChip = i;
			LastChipTime = Now;
			Click(Who.Num() == 0);
			if (Who.Num() > 0 && !King->IsHeroMode())
			{
				King->SelectByName(i == 0 ? FString(TEXT("king")) : Who[0]->GetDisplayName());
				Command->Select(Who);
				if (bDouble && i == 0)
				{
					PendingHeroView = Who[0];      // the hero: his hero view (as Enter with him selected), once the frame is drawn
				}
				else if (bDouble)
				{
					FVector Mid = FVector::ZeroVector;
					for (const AVLKing* U2 : Who) { Mid += U2->GetFeet() / Who.Num(); }
					King->LookAt(Mid, -1.f, 1e31f);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: top bar %s: %d selected%s"), *Title, Who.Num(), bDouble ? (i == 0 ? TEXT(", his hero view") : TEXT(", looking at them")) : TEXT(""));
			}
		}
		CX += Wide[i];
		Fill(CX - U(12.f), Y + U(13.f), FMath::Max(1.f, U(1.f)), H - U(26.f), Divider);
	}
}
