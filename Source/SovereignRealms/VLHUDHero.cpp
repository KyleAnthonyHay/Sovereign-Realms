// The hero views' own interface (the third-person hero view and first person, V), in the look of 2026-12-07 (the
// owner's first-person mock-up; VLHUDStyle.h): a chip top left that says which view and who is played (a click opens
// its card: whom he commands and how), the other hero's chip under it, command mode's sign under the top bar, and at
// the bottom the played unit's health with the two or three keys that matter now under it, Follow me beside it, and
// Tab / Esc in the corner. Each thing is said once: the played unit's health is the bottom bar's alone.

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "VLTroop.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLArcherCombat.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

using namespace VLStyle;

namespace
{
	/** A line of the old cards ("a  ·  b  ·  c") as its parts, one a row. */
	void SplitDots(const FString& Line, TArray<FString>& Out)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT("  ·  "));
		for (FString& P : Parts)
		{
			P.TrimStartAndEndInline();
			if (!P.IsEmpty()) { Out.Add(MoveTemp(P)); }
		}
	}
}

void AVLHUD::DrawCommandSign(const FString& Line)
{
	CommandLine = Line;
	const FString Title = TEXT("COMMAND MODE");
	const float P = U(14.f), H = U(30.f);
	const float W = TextSize(Title, P, Bold, U(2.f)).X + U(34.f);
	const float Y0 = TopBarRect.bIsValid ? TopBarRect.Max.Y + U(8.f) : U(10.f);
	const FBox2D B(FVector2D(FMath::RoundToFloat(View.X * 0.5f - W * 0.5f), Y0), FVector2D(FMath::RoundToFloat(View.X * 0.5f + W * 0.5f), Y0 + H));
	const float Pulse = 0.5f + 0.5f * FMath::Sin(float(GetWorld()->GetRealTimeSeconds()) * 3.f);
	RoundBox(B, H * 0.5f, ActiveFill, A(GoldBright, 0.55f + 0.45f * Pulse), FMath::Max(1.f, U(BorderW)));
	TextIn(B, Title, P, GoldBright, AlignCentre, Bold, U(2.f));
}

void AVLHUD::DrawHeroCard(AVLKing* Focus, bool bFocusSelected, bool bFocusEnemy, int32 NumSelected, const FString& Info, const FLinearColor& InfoCol, const FString& Commanding)
{
	HeroChipRect = FBox2D(ForceInit);
	const FString HowTo = MoveTemp(CommandLine);
	CommandLine.Reset();
	const UVLBattle* Battle = UVLBattle::Get(this);
	const bool bHero = King->IsHeroMode();
	const float X = U(Margin), Y = U(10.f), CH = U(ChipH + 2.f);
	if (!bHero)
	{
		// the overview: the selection has its panel and the heroes their chip on the top bar; only the King's fall is
		// said here (how long until he rises)
		if (King->IsDead())
		{
			const float W = TextSize(Info, U(14.f), Bold).X + U(32.f);
			const FBox2D C(FVector2D(X, TopBarRect.bIsValid && X + W > TopBarRect.Min.X - U(8.f) ? TopBarRect.Max.Y + U(8.f) : Y), FVector2D(X + W, 0.f));
			const FBox2D Chip2(C.Min, FVector2D(C.Max.X, C.Min.Y + CH));
			RoundBox(Chip2, U(RadiusButton + 2.f), PanelFill, A(Refuse, 0.8f), FMath::Max(1.f, U(BorderW)));
			Block(Chip2);
			TextIn(Chip2, Info, U(14.f), InfoCol, AlignCentre, Bold);
		}
		return;
	}

	// ---- the chip: HERO  ·  the played unit's name, a chevron (a click: its card)
	const FString Name = King->GetDisplayName();
	const TCHAR* Title = TEXT("HERO");
	const float TW = TextSize(Title, U(15.f), Bold, U(1.5f)).X, NW = TextSize(Name, U(15.f), Bold).X, DotW = U(22.f);
	const float W = U(16.f) + TW + DotW + NW + U(10.f) + U(16.f) + U(10.f);
	const FBox2D C(FVector2D(X, Y), FVector2D(X + W, Y + CH));
	HeroChipRect = C;
	Block(C);
	const FBtn B = Button(C, VLId::Fold + 1);
	Chip(C, B.Hot, false);
	float TX = C.Min.X + U(16.f);
	TextIn(FBox2D(FVector2D(TX, C.Min.Y), C.Max), Title, U(15.f), GoldBright, AlignLeft, Bold, U(1.5f));
	TX += TW;
	TextIn(FBox2D(FVector2D(TX, C.Min.Y), FVector2D(TX + DotW, C.Max.Y)), TEXT("·"), U(15.f), DimInk, AlignCentre, Bold);
	TX += DotW;
	TextIn(FBox2D(FVector2D(TX, C.Min.Y), C.Max), Name, U(15.f), King->IsDead() ? Refuse : Parchment, AlignLeft, Bold);
	Icon(bHeroCardOpen ? EVLIcon::ChevronUp : EVLIcon::ChevronDown, C.Max.X - U(10.f) - U(14.f), C.Min.Y + (CH - U(14.f)) * 0.5f, U(14.f), FLinearColor(1.f, 1.f, 1.f, 0.45f + 0.5f * B.Hot));
	if (B.bHover)
	{
		SetTooltip(C, bHeroCardOpen ? TEXT("Close the card") : TEXT("Whom you command"), { TEXT("Click: who follows you, your platoon and how to command them."),
			TEXT("(Hold ") VL_ALT_KEY TEXT(" for the pointer in the mouse-look view.)") });
	}
	if (B.bClicked)
	{
		Click();
		bHeroCardOpen = !bHeroCardOpen;
		SaveSettings();
	}
	float OY = C.Max.Y + U(6.f);

	// ---- its card: what the old box said in lines, each once (no health: that is the bottom bar's)
	TArray<FString> Lines;
	TArray<FLinearColor> Cols;
	auto Add = [&](const FString& S, const FLinearColor& Col) { Lines.Add(S); Cols.Add(Col); };
	if (King->IsDead())
	{
		Add(Info, InfoCol);         // (fallen: said whether the card is open or not)
	}
	if (bHeroCardOpen)
	{
		if (!King->IsTroop() && King->IsArmed() && !King->IsDead())
		{
			Add(TEXT("Sword drawn"), Parchment);
		}
		if (bFocusSelected && Focus)
		{
			Add(FString::Printf(TEXT("%s: %s%s"), bFocusEnemy ? TEXT("Looked at") : TEXT("Selected"), *Focus->GetDisplayName(),
				NumSelected > 1 ? *FString::Printf(TEXT("  + %d more"), NumSelected - 1) : TEXT("")), bFocusEnemy ? Refuse : GoldBright);
		}
		TArray<FString> Parts;
		SplitDots(Commanding, Parts);
		for (const FString& P : Parts) { Add(P, Parchment); }
		if (King->IsCommandMode())
		{
			Parts.Reset();
			SplitDots(HowTo, Parts);
			for (const FString& P : Parts) { Add(P, DimInk); }
		}
		if (Lines.Num() == 0)
		{
			Add(TEXT("Nobody to command"), DimInk);
		}
	}
	if (Lines.Num() > 0)
	{
		const float LP = U(13.f), LH = U(19.f), Pad = U(12.f);
		float LW = 0.f;
		for (const FString& L : Lines) { LW = FMath::Max(LW, TextSize(L, LP).X); }
		const FBox2D Card(FVector2D(X, OY), FVector2D(X + FMath::Max(W, LW + 2.f * Pad), OY + 2.f * U(8.f) + Lines.Num() * LH));
		HudPanel(Card);
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			Text(Lines[i], Card.Min.X + Pad, Card.Min.Y + U(8.f) + i * LH, LP, Cols[i]);
		}
		OY = Card.Max.Y + U(6.f);
	}

	// ---- the other hero (Jonathan has come): a small chip a hero: his face, a dot (green: he stands), his name over
	// a hair of a health bar, the key that plays him (J); fallen: how long until he is back. A click plays him.
	if (!Battle)
	{
		return;
	}
	AVLKing* David = nullptr;
	for (AVLKing* Un : Battle->AllUnits())
	{
		if (Un && !Un->IsTroop() && Un->Team == UVLBattle::Mine())
		{
			David = Un;
			break;
		}
	}
	AVLTroop* Jonathan = Battle->GetJonathan(UVLBattle::Mine());
	if (!David || !(Jonathan || Battle->HasJonathanCome(UVLBattle::Mine())))
	{
		return;
	}
	const APawn* Played = PCtrl ? PCtrl->GetPawn() : nullptr;
	struct FOther { AVLKing* Unit; const TCHAR* Name; EVLPortrait Face; float Wait; };
	TArray<FOther, TInlineAllocator<2>> Others;
	if (Played != David) { Others.Add({ David, TEXT("King David"), EVLPortrait::King, David->IsAlive() ? 0.f : FMath::Max(0.f, VLRules::KingRespawnSeconds - David->DeadFor()) }); }
	if (!Jonathan || Played != Jonathan) { Others.Add({ Jonathan, TEXT("Jonathan"), EVLPortrait::Jonathan, Jonathan && Jonathan->IsAlive() ? 0.f : Battle->GetJonathanWait(UVLBattle::Mine()) }); }
	for (int32 i = 0; i < Others.Num(); ++i)
	{
		const FOther& O = Others[i];
		AVLKing* Un = O.Unit && O.Unit->IsAlive() ? O.Unit : nullptr;
		const float RH = U(32.f), FS = U(24.f), NP = U(14.f);
		const float NameW = TextSize(O.Name, NP).X;
		const FString Tail = Un ? FString(TEXT("J")) : Countdown(O.Wait);
		const float TailW = Un ? U(20.f) : TextSize(Tail, U(13.f), Bold).X;
		const float RW = U(8.f) + FS + U(8.f) + U(8.f) + U(8.f) + NameW + U(10.f) + TailW + U(8.f);
		const FBox2D Row(FVector2D(X, OY), FVector2D(X + RW, OY + RH));
		OY = Row.Max.Y + U(4.f);
		Block(Row);
		const FBtn RB = Button(Row, VLId::CornerRepair + 1 + i);
		RoundBox(Row, U(RadiusButton + 1.f), FMath::Lerp(PanelFill, ButtonHot, Un ? RB.Hot * 0.6f : 0.f), Un ? FMath::Lerp(HairlineDim, GoldBright, RB.Hot) : HairlineDim, FMath::Max(1.f, U(1.f)));
		float RX = Row.Min.X + U(8.f);
		Portrait(O.Face, RX, Row.Min.Y + (RH - FS) * 0.5f, FS, Un ? FLinearColor::White : FLinearColor(1.f, 0.55f, 0.5f, 0.8f));
		RX += FS + U(8.f);
		const float D = U(8.f);
		RoundBox(FBox2D(FVector2D(RX, Row.Min.Y + (RH - D) * 0.5f), FVector2D(RX + D, Row.Min.Y + (RH + D) * 0.5f)), D * 0.5f, Un ? Good : Refuse);
		RX += D + U(8.f);
		TextIn(FBox2D(FVector2D(RX, Row.Min.Y - U(Un ? 2.f : 0.f)), FVector2D(RX + NameW, Row.Max.Y - U(Un ? 2.f : 0.f))), O.Name, NP, Un ? Parchment : DimInk, AlignLeft);
		if (Un)
		{
			const float F = Un->GetHealthFrac();
			Meter(RX, Row.Max.Y - U(7.f), NameW, FMath::Max(2.f, U(2.f)), F, Health(F));
			KeyCap(Tail, Row.Max.X - U(8.f), Row.Min.Y + FMath::RoundToFloat((RH - U(20.f)) * 0.5f), true);
			if (RB.bClicked)
			{
				Click();
				PendingHeroView = Un;        // (played, as J does)
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: hero chip: %s played"), O.Name);
			}
		}
		else
		{
			TextIn(FBox2D(FVector2D(Row.Max.X - U(8.f) - TailW, Row.Min.Y), FVector2D(Row.Max.X - U(8.f), Row.Max.Y)), Tail, U(13.f), Refuse, AlignLeft, Bold);
			if (RB.bClicked) { Click(true); }
		}
		if (RB.bHover)
		{
			SetTooltip(Row, O.Name, { Un ? FString::Printf(TEXT("%.0f / %.0f health. Click or J: play him."), FMath::CeilToFloat(Un->GetHealth()), Un->MaxHealth)
				: FString::Printf(TEXT("Fallen: back at the castle in %s."), *Countdown(O.Wait)) });
		}
	}
}

void AVLHUD::DrawHeroBottom()
{
	const bool bEyes = King->IsFirstPersonView();
	const float M = U(Margin), KH = U(KeyH);
	const float RowY = FMath::RoundToFloat(View.Y - M - KH);
	typedef TPair<FString, FString> FHint;

	// ---- Tab / Esc (and V into first person): in the corner, over the platoons' strip or panel where it is drawn. In
	// first person the lower right is the view model's: they stand at the bottom right of the minimap instead.
	{
		TArray<FHint> Sys;
		if (!bEyes) { Sys.Emplace(TEXT("V"), TEXT("First person")); }
		Sys.Emplace(TEXT("Tab"), TEXT("Overview"));
		Sys.Emplace(TEXT("Esc"), TEXT("Menu"));
		if (bEyes)
		{
			HintRow(Sys, MapRect.bIsValid ? MapRect.Max.X + U(18.f) : M, RowY, AlignLeft, 0.92f);
		}
		else
		{
			HintRow(Sys, View.X - M, PlatoonRect.bIsValid ? PlatoonRect.Min.Y - U(10.f) - KH : RowY, AlignRight, 0.92f);
		}
	}
	if (King->IsDead())
	{
		return;
	}

	// ---- the keys that matter now, two or three of them (every key: the ? button, F1)
	TArray<FHint> Hints;
	const UVLCommand* Command = UVLCommand::Get(this);
	const UVLArcherCombat* Bow = UVLArcherCombat::For(King, false);
	float Drawn = 0.f;
	bool bReady = false;
	const bool bDrawing = Bow && King->IsRanged() && Bow->GetDrawState(Drawn, bReady);
	const bool bSpy = King->GetKind() == TEXT("Spy");
	if (King->IsCommandMode() && Command && Command->IsPatrolDrafting())
	{
		Hints = { FHint(TEXT("LMB"), TEXT("Drop point")), FHint(TEXT("Enter"), TEXT("Start")), FHint(TEXT("Esc"), TEXT("Cancel")) };
	}
	else if (King->IsCommandMode())
	{
		Hints = { FHint(TEXT("LMB"), TEXT("Select")), FHint(TEXT("RMB"), TEXT("Attack / move")), FHint(TEXT("R"), TEXT("Done")) };
	}
	else if (bDrawing && !bSpy)
	{
		Hints = Bow->IsDrawLocked() ? TArray<FHint>{ FHint(TEXT("RMB"), TEXT("Shoot")), FHint(TEXT("LMB"), TEXT("Let down")) }
			: TArray<FHint>{ FHint(TEXT("Release RMB"), TEXT("Shoot")), FHint(TEXT("LMB"), TEXT("Lock draw")) };
	}
	else if (!King->IsTroop())
	{
		Hints = { FHint(TEXT("LMB"), TEXT("Attack")), FHint(TEXT("F"), King->IsArmed() ? TEXT("Sheathe") : TEXT("Draw sword")), FHint(TEXT("R"), TEXT("Command")) };
	}
	else if (King->IsJonathan())
	{
		Hints = { FHint(TEXT("Hold RMB"), TEXT("Draw bow")), FHint(TEXT("LMB"), TEXT("Bash")), FHint(TEXT("R"), TEXT("Command")) };
	}
	else if (bSpy)
	{
		// (its bow on the left button, held: UVLArcherCombat::bChargedDraw; the glass may stay up while it draws)
		Hints = bDrawing && Bow->IsDrawHeld() ? TArray<FHint>{ FHint(TEXT("Release LMB"), TEXT("Shoot")), FHint(TEXT("Hold RMB"), TEXT("Spyglass")) }
			: TArray<FHint>{ FHint(TEXT("Hold LMB"), TEXT("Draw bow")), FHint(TEXT("Hold RMB"), TEXT("Spyglass")) };
	}
	else if (King->IsRanged())
	{
		Hints = { FHint(TEXT("Hold RMB"), TEXT("Draw bow")), FHint(TEXT("LMB"), TEXT("Bash")) };
	}
	else if (King->IsSiege())
	{
		Hints = { FHint(TEXT("LMB"), TEXT("Throw stone")) };
	}
	else
	{
		Hints = { FHint(TEXT("LMB"), King->GetKind() == TEXT("Builder") ? TEXT("Hammer") : TEXT("Swing")) };
	}

	// ---- the played unit's health: his face, name, numbers and bar in one pill, in the middle (clear of the map)
	const float HW = U(456.f), HH = U(56.f), Gap = U(10.f);
	const float Mid = FMath::RoundToFloat(FMath::Max(View.X * 0.5f, MapRect.bIsValid ? MapRect.Max.X + U(24.f) + HW * 0.5f : 0.f));
	HintRow(Hints, Mid, RowY, AlignCentre);
	const FBox2D HB(FVector2D(Mid - HW * 0.5f, RowY - Gap - HH), FVector2D(Mid + HW * 0.5f, RowY - Gap));
	RoundBox(HB, U(RadiusPanel + 4.f), PanelFill, Hairline, FMath::Max(1.f, U(BorderW)));
	{
		const float Frac = King->GetHealthFrac();
		const float PS = U(42.f);
		Portrait(VLPortraitOf(King->GetKind()), HB.Min.X + U(12.f), HB.Min.Y + (HH - PS) * 0.5f, PS);
		const float TX = HB.Min.X + U(12.f) + PS + U(12.f), MW = HB.Max.X - U(18.f) - TX;
		Text(King->GetDisplayName(), TX, HB.Min.Y + U(8.f), U(16.f), Parchment, AlignLeft, Bold);
		Text(FString::Printf(TEXT("%.0f / %.0f"), FMath::CeilToFloat(King->GetHealth()), King->MaxHealth), HB.Max.X - U(18.f), HB.Min.Y + U(8.f), U(16.f), Frac < HealthBarRed ? Refuse : Parchment, AlignRight, Bold);
		// a hit flashes the bar red for a moment
		const float Hit = FMath::Clamp(1.f - float(GetWorld()->GetTimeSeconds() - King->LastHurtTime) / 0.4f, 0.f, 1.f);
		Meter(TX, HB.Min.Y + U(36.f), MW, U(8.f), Frac, FMath::Lerp(Health(Frac), Refuse, Hit * 0.7f));
	}

	// ---- "Follow me" (C), a switch: beside the health pill while someone would follow (the selection, or the platoon
	// he leads: AVLKing::GetFollowMeUnits) or someone follows already. Off: a plain chip, "Follow me". On: lit gold
	// with a green dot, "Following"; a click or C turns it off (AVLKing::FollowMe). In first person it stands left of
	// the pill (the lower right is the arm's). Clicked with the pointer: Alt / Option held frees it in the mouse-look view.
	TArray<AVLKing*> Would;
	King->GetFollowMeUnits(Would);
	const bool bFollowOn = King->IsFollowMeOn();
	if (Would.Num() > 0 || bFollowOn)
	{
		const TCHAR* Label = bFollowOn ? TEXT("Following") : TEXT("Follow me");
		const float LabelW = TextSize(Label, U(15.f), Bold).X, KeyW = U(20.f), DotW = bFollowOn ? U(8.f) + U(8.f) : 0.f;
		const float BW = U(14.f) + DotW + LabelW + U(10.f) + KeyW + U(12.f), BH = U(40.f);
		const float BY = HB.Min.Y + (HH - BH) * 0.5f;
		FBox2D FB(FVector2D(HB.Max.X + Gap, BY), FVector2D(HB.Max.X + Gap + BW, BY + BH));
		const bool bRoomRight = !bEyes && FB.Max.X <= (PlatoonRect.bIsValid && PlatoonRect.Min.Y < HB.Max.Y ? PlatoonRect.Min.X - Gap : View.X - M);
		if (!bRoomRight)
		{
			const bool bRoomLeft = HB.Min.X - Gap - BW >= (MapRect.bIsValid ? MapRect.Max.X + U(12.f) : M);
			FB = bRoomLeft ? FBox2D(FVector2D(HB.Min.X - Gap - BW, BY), FVector2D(HB.Min.X - Gap, BY + BH))
				: FBox2D(FVector2D(HB.Min.X, HB.Min.Y - Gap - BH), FVector2D(HB.Min.X + BW, HB.Min.Y - Gap));
		}
		Block(FB);
		const FBtn B = Button(FB, VLId::FollowMe);
		ButtonFrame(FB, B, true, bFollowOn);
		const float Lift = B.bHeld ? U(1.f) : 0.f;
		float LX = FB.Min.X + U(14.f);
		if (bFollowOn)
		{
			const float D = U(8.f);
			RoundBox(FBox2D(FVector2D(LX, FB.GetCenter().Y - D * 0.5f + Lift), FVector2D(LX + D, FB.GetCenter().Y + D * 0.5f + Lift)), D * 0.5f, Good);
			LX += DotW;
		}
		TextIn(FBox2D(FVector2D(LX, FB.Min.Y + Lift), FVector2D(LX + LabelW, FB.Max.Y + Lift)), Label, U(15.f), (B.bHover || bFollowOn) ? GoldBright : Parchment, AlignLeft, Bold);
		KeyCap(TEXT("C"), FB.Max.X - U(12.f), FB.Min.Y + FMath::RoundToFloat((BH - U(20.f)) * 0.5f) + Lift, true);
		if (B.bHover)
		{
			SetTooltip(FB, bFollowOn ? FString(TEXT("Following you   ·   click or C: they stop and stand"))
				: FString::Printf(TEXT("Follow me   ·   %d would fall in behind you"), Would.Num()), {
				TEXT("On / off. The selection falls in behind you; nobody selected: the platoon you lead."),
				TEXT("Again: they stop following and stand where they are. Any other order to them ends it too."),
				TEXT("King David's guard is his; Jonathan calls it only once the King has fallen."),
				TEXT("Click (hold Alt / Option for the pointer in the mouse-look view), or press C.") });
		}
		if (B.bClicked)
		{
			Click();
			King->FollowMe();
		}
	}
}
