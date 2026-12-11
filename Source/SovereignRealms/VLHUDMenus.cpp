// The title screen, the pause menu, the victory / defeat screen, and the screens they share: controls, settings, new
// game, confirm. The main game's SRHUDMenus.cpp, ported (no saved games here; this game's own settings and maps).

#include "VLHUD.h"
#include "VLMaps.h"
#include "VLGraphics.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "VLGameMode.h"
#include "VLBattle.h"
#include "VLSave.h"
#include "VLLoadingScreen.h"
#include "VLPreview.h"
#include "VLNet.h"
#include "VLOnline.h"
#include "VLFog.h"
#include "VLSoundscape.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SCanvas.h"
#include "Widgets/Layout/SBox.h"
#include "Misc/ConfigCacheIni.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

using namespace VLStyle;

namespace
{
	struct FControlRow { const TCHAR* Keys; const TCHAR* What; };   // Keys == nullptr: a section heading

	// Every control (AVLKing's PollInput and OverviewCommands are the source of truth).
	const FControlRow ControlsLeft[] = {
		{ nullptr, TEXT("SELECTION") },
		{ TEXT("LMB"), TEXT("Select a unit or a building") },
		{ TEXT("Shift + LMB"), TEXT("Add to / remove from the selection") },
		{ TEXT("LMB drag"), TEXT("Box-select units") },
#if PLATFORM_MAC
		{ TEXT("Alt / Option + LMB"), TEXT("All of that kind in view") },
#else
		{ VL_ALT_KEY TEXT(" + LMB"), TEXT("All of that kind in view") },
#endif
		{ TEXT("Enter / double-click"), TEXT("Take control of the unit (the hero view)") },
		{ TEXT("Space"), TEXT("Centre the view on the selection") },
		{ TEXT("Builders / Spy (top bar)"), TEXT("Their list: click one to go to it, twice to play it; hover marks it. Double click the chip: play the Spy (or the Builder selected)") },
		{ nullptr, TEXT("ORDERS") },
		{ TEXT("RMB"), TEXT("Move in formation / attack a foe") },
		{ TEXT("RMB twice"), TEXT("The same, at a run") },
		{ TEXT("Shift + RMB"), TEXT("Pathway / queue: points, foes, buildings in turn") },
		{ TEXT("RMB your troop"), TEXT("The others follow it (its platoon's: it leads)") },
		{ TEXT("Shift (Builders)"), TEXT("Queue walks, builds, repairs, claims (Esc clears)") },
		{ TEXT("LMB a dummy"), TEXT("The fighters attack it (Shift: at a run)") },
		{ TEXT("A, then LMB"), TEXT("Attack-move: fight what you meet on the way") },
#if PLATFORM_MAC
		{ TEXT("Cmd + RMB"), TEXT("Attack ground: archers, catapults shoot there (never at your own)") },
#else
		{ TEXT("Ctrl + RMB"), TEXT("Attack ground: archers, catapults shoot there (never at your own)") },
#endif
		{ TEXT("S (tap)"), TEXT("Stop (to hold ground: the Hold stance, G)") },
		{ VL_ALT_KEY TEXT(" (held)"), TEXT("Shows a button's card while the pointer is on it") },
		{ TEXT("P, then LMB"), TEXT("Patrol there and back (Shift: more points)") },
		{ TEXT("V, then LMB"), TEXT("Guard a building or a unit (in a platoon: all of it)") },
		{ TEXT("RMB the tower"), TEXT("Archers man the watch tower's lookout") },
		{ TEXT("F / G / M"), TEXT("Formation / stance / march together") },
		{ TEXT("O / K K"), TEXT("The Spy roams / dismiss (press twice)") },
		{ nullptr, TEXT("CAMERA") },
		{ TEXT("WASD / Arrows"), TEXT("Pan (hold A or S: a tap is the order)") },
#if PLATFORM_MAC
		{ TEXT("Mouse wheel"), TEXT("Zoom (trackpad: pinch)") },
#else
		{ TEXT("Mouse wheel"), TEXT("Zoom") },
#endif
		{ TEXT("Q / E, RMB drag"), TEXT("Turn the view right / left (R: back; hero view: Home)") },
		{ TEXT("V / N"), TEXT("First-person view (no troops chosen) / postcard") },
#if PLATFORM_MAC
		{ TEXT("Trackpad"), TEXT("Two fingers pan, twist turns, Ctrl+click = RMB") },       // (the Mac trackpad's gestures)
#endif
		{ TEXT("Minimap"), TEXT("LMB look there (drag), RMB send troops") },
		{ TEXT("H"), TEXT("The map enlarged (also its corner sign); H / Esc close") },
	};
	const FControlRow ControlsRight[] = {
		{ nullptr, TEXT("PLATOONS") },
		{ TEXT("Ctrl / Shift + 1-6"), TEXT("The selection joins platoon N (empty: forms it)") },
		{ TEXT("1-6"), TEXT("Select the platoon (twice: go to it)") },
		{ TEXT("Assign (command card)"), TEXT("The same, picked from the six platoons") },
		{ TEXT("Delete"), TEXT("Disband the selected platoon") },
		{ TEXT("Flag (platoon row)"), TEXT("New recruits join that platoon (again: off)") },
		{ nullptr, TEXT("BUILDINGS") },
		{ TEXT("U"), TEXT("Upgrade the selected building") },
		{ TEXT("T"), TEXT("Turn the selected building a quarter turn") },
		{ TEXT("RMB a free mine"), TEXT("The selected Builders claim it (175 gold)") },
#if PLATFORM_MAC
		{ TEXT("Train"), TEXT("One recruit (Shift: 5, Ctrl / Cmd: 10)") },
#else
		{ TEXT("Train"), TEXT("One recruit (Shift: 5, Ctrl: 10)") },
#endif
		{ TEXT("RMB"), TEXT("Rally point (Barracks or Range selected)") },
		{ TEXT("RMB (a tower selected)"), TEXT("Attack ground: it shoots there (castle: Ctrl + RMB; or its card's button; S: stop)") },
		{ TEXT("Ctrl + 1-6"), TEXT("Its recruits join that platoon (again: none)") },
		{ nullptr, TEXT("HERO") },
		{ TEXT("Tab / V"), TEXT("Hero view / overview; V: first-person view on / off") },
		{ TEXT("Wheel"), TEXT("Scroll in at closest zoom: first person (out: back)") },
		{ TEXT("WASD, Shift, Space"), TEXT("Walk, run (or double-tap), jump") },
		{ TEXT("F"), TEXT("Draw or sheathe the sword") },
		{ TEXT("Hold RMB"), TEXT("Archer: draw (let go: shoot). Spy: glass (LMB: bow)") },
		{ TEXT("LMB"), TEXT("Attack: your own blow (command mode: on a troop, select)") },
		{ TEXT("R"), TEXT("Command mode on / off: clicks at the crosshair command") },
		{ TEXT("Cmd mode: LMB troop"), TEXT("Select it alone (Shift: add / remove; twice: play)") },
		{ TEXT("Cmd mode: RMB"), TEXT("Attack / go there: the selection, else your platoon") },
		{ TEXT("Cmd mode: Shift + RMB"), TEXT("Queue: building A, then B, a walk, then C") },
		{ TEXT("... the order given"), TEXT("They keep it and are let go (Shift: once let go)") },
		{ TEXT("RMB friend / King"), TEXT("Troop: follow it. King, Builder, building: guard") },
		{ TEXT("Esc"), TEXT("Let the selection go (Esc again: the menu)") },
		{ TEXT("C"), TEXT("Follow me on / off (heroes): your troops fall in behind you") },
		{ nullptr, TEXT("GAME") },
		{ TEXT("Esc / P"), TEXT("Cancel, then pause (P: nobody selected)") },
		{ TEXT("M  U  V  L  I  X"), TEXT("In the pause menu: next map, music, camera, look") },
		{ TEXT(""), TEXT("speed, invert look, quit") },
		{ TEXT("F1"), TEXT("Show or hide this list") },
	};

	const TCHAR* DifficultyNames[3] = { TEXT("Easy"), TEXT("Normal"), TEXT("Hard") };
	const TCHAR* DifficultyNotes[3] = {
		TEXT("A gentle enemy: a small economy, late, small attacks."),
		TEXT("A fair fight: it attacks when it thinks it can win."),
		TEXT("The enemy strikes early, raids often, adapts fully.") };

	// (the maps of New Game and Multiplayer, their names, notes and order: the map table, VLMaps.cpp)

	FString ClockText(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}
}

void AVLHUD::DimScreen(float Alpha)
{
	Fill(0.f, 0.f, View.X, View.Y, FLinearColor(0.008f, 0.012f, 0.025f, Alpha));
}

// ---------------------------------------------------------------------------- title screen

void AVLHUD::DrawMainMenu()
{
	const float In = FMath::Clamp(float(Now - StateTime) / 0.5f, 0.f, 1.f);
	// The picture is the live realm drifting by (AVLKing turns the overview slowly). The left third is darkened (in
	// soft steps) to carry the title and the menu.
	const int32 Bands = 28;
	const float BandW = FMath::CeilToFloat(View.X * 0.62f / Bands);
	for (int32 i = 0; i < Bands; ++i)
	{
		const float T = 1.f - float(i) / Bands;
		Fill(i * BandW, 0.f, BandW, View.Y, FLinearColor(0.008f, 0.012f, 0.026f, 0.86f * FMath::Pow(T, 1.6f) * In));
	}

	const float X = U(96.f);
	float Y = FMath::RoundToFloat(View.Y * 0.15f);
	// crest, title lettering, rule, tag line
	Icon(EVLIcon::Crown, X, Y, U(64.f), FLinearColor(1.f, 1.f, 1.f, In));
	Y += U(74.f);
	const float TitleW = U(640.f), TitleH = FMath::RoundToFloat(TitleW * 64.f / 508.f);
	// The wordmark keeps clear of an open panel (the New Game cards, the multiplayer host's map list, the saves, the
	// settings: they begin right of the entries, and the full wordmark is wider than those): it is drawn smaller, to the
	// room left of the panel (measured as it was drawn the frame before: MenuPanelLeft), and grows back once the panel
	// closes. Its slot keeps its height, so the entries below never move.
	const bool bPanelOpen = Sub != EVLScreen::None || bConfirm;
	const float Room = (bPanelOpen && MenuPanelLeft < View.X) ? FMath::Clamp(MenuPanelLeft - U(22.f) - X, TitleW * 0.3f, TitleW) : TitleW;
	TitleRoom = (TitleRoom < 0.f || Room < TitleRoom) ? Room : FMath::FInterpTo(TitleRoom, Room, Dt, 12.f);    // (smaller at once: never under the panel)
	const float K = FMath::Clamp(TitleRoom / TitleW, 0.3f, 1.f);
	const float KW = FMath::RoundToFloat(TitleW * K), KH = FMath::RoundToFloat(TitleH * K);
	const float KY = FMath::RoundToFloat(Y + (TitleH - KH) * 0.5f);
	if (TitleArt) { DrawTexture(TitleArt, X - U(5.f) * K, KY, KW, KH, 0.f, 0.f, 1.f, 1.f, FLinearColor(1.f, 1.f, 1.f, In), BLEND_Translucent); }
	else { Text(TEXT("SOVEREIGN REALMS"), X, KY, U(64.f) * K, GoldBright, AlignLeft, Black, U(4.f) * K); }
	Y += TitleH + U(16.f);
	Rule(X, Y, KW - U(10.f) * K, In);
	Y += U(14.f);
	{
		const FString Tag = TEXT("RAISE A KINGDOM   ·   HOLD THE LINE");
		const float TagW = TextSize(Tag, U(17.f), Bold, U(3.f)).X;
		const float TK = FMath::Clamp((TitleRoom - U(10.f)) / FMath::Max(TagW, 1.f), 0.5f, 1.f);
		Text(Tag, X, Y + FMath::RoundToFloat(U(17.f) * (1.f - TK) * 0.5f), U(17.f) * TK, A(Parchment, 0.9f * In), AlignLeft, Bold, U(3.f) * TK);
	}
	Y += U(64.f);

	// entries. Continue: the game saved last (its map and time beside the label), when there is one
	const float BW = U(340.f), BH = U(50.f), Gap = U(9.f);     // (seven entries in the height six had at 56 + 12)
	FVLSaveInfo Last;
	const bool bCanContinue = UVLSaves::MostRecent(Last);
	const int32 N = 7, Quit = N - 1;
	const TCHAR* Labels[N] = { TEXT("CONTINUE"), TEXT("NEW GAME"), TEXT("MULTIPLAYER"), TEXT("LOAD GAME"), TEXT("HOW TO PLAY"), TEXT("SETTINGS"), TEXT("QUIT") };
	const EVLScreen Opens[N] = { EVLScreen::None, EVLScreen::NewGame, EVLScreen::Multiplayer, EVLScreen::LoadGame, EVLScreen::Controls, EVLScreen::Settings, EVLScreen::None };
	// (the Stats screen, Settings' second section, covers the whole view: the entries under it take no clicks)
	const bool bStats = Sub == EVLScreen::Stats && !bConfirm;
	bInputOpen = !bStats;
	for (int32 i = 0; i < N; ++i)
	{
		if (i == 0 && !bCanContinue)
		{
			continue;               // (no save to go on with: no Continue)
		}
		const FBox2D Box(FVector2D(X, Y), FVector2D(X + BW, Y + BH));
		const bool bOpen = i == Quit ? bConfirm : (i > 0 && (Sub == Opens[i] || (bStats && Opens[i] == EVLScreen::Settings)) && !bConfirm);
		if (MenuButton(Box, VLId::Menu + i, Labels[i], i > 0 || bCanContinue, bOpen))
		{
			if (i == 0)
			{
				// (the save's map opens with its match put back: UVLSaves::Load)
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: Continue: %s"), *UVLSaves::SlotTitle(Last.Slot));
				if (UVLSaves* Saves = UVLSaves::Get(this)) { Saves->Load(Last.Slot); }
			}
			else if (bOpen) { bConfirm = false; OpenSub(EVLScreen::None); }
			else if (i == Quit) { OpenSub(EVLScreen::None); AskConfirm(EConfirm::Quit); }
			else { OpenSub(Opens[i]); }
		}
		if (i == 0 && bCanContinue && Sub == EVLScreen::None && !bConfirm)
		{
			Text(FString::Printf(TEXT("%s, %s played"), *Last.MapTitle, *ClockText(Last.Clock)), X + BW + U(16.f), Y + U(9.f), U(15.f), A(Parchment, 0.9f * In));
			Text(UVLSaves::DateText(Last.SavedAt), X + BW + U(16.f), Y + U(30.f), U(13.f), A(DimInk, In));
		}
		Y += BH + Gap;
	}
	Text(TEXT("Esc  back"), X, View.Y - U(48.f), U(14.f), A(DimInk, 0.9f * In));      // (no other keys on the title screen)
	// a multiplayer match that could not be joined, or was cut off: why (until the next try)
	if (const UVLNetSession* Session = UVLNetSession::Get(this); Session && !Session->GetNote().IsEmpty() && Sub != EVLScreen::Multiplayer)
	{
		Text(Session->GetNote(), X, View.Y - U(26.f), U(15.f), A(Amber, In), AlignLeft, Bold);
	}

	MenuPanelLeft = View.X;     // (the open panel's left edge, for the wordmark's room next frame)
	bInputOpen = true;
	if (bStats)
	{
		DimScreen(0.55f * In);
		DrawSub(View.X * 0.5f);
		MenuPanelLeft = View.X;     // (it is no panel beside the entries: the wordmark keeps its size under it)
	}
	else if (Sub != EVLScreen::None || bConfirm)
	{
		// (the panel keeps right of the entries: on a narrow view it is drawn smaller to fit beside them, FitScale)
		PanelLeft = X + BW + U(14.f);
		DrawSub(FMath::Max(View.X * 0.64f, X + BW + U(60.f) + U(330.f)));
		PanelLeft = 0.f;
	}
}

// ---------------------------------------------------------------------------- pause menu

void AVLHUD::DrawPauseMenu()
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	const float In = FMath::Clamp(float(Now - StateTime) / 0.15f, 0.f, 1.f);
	DimScreen(0.5f * In);
	if (Sub != EVLScreen::None || bConfirm)
	{
		DrawSub(View.X * 0.5f);
		return;
	}

	const int32 N = 9;
	const bool bNet = Battle && Battle->IsNetGame();        // (a multiplayer match goes on behind this menu, unless the host pauses it)
	const bool bNetHost = bNet && Battle->IsNetHost();
	const bool bMatchPaused = bNet && GetWorld() && GetWorld()->IsPaused();
	const bool bHostPaused = bNet && !bNetHost && bMatchPaused;     // (the joining game: the pause screen)
	// a multiplayer match: its join code (an online match's, as HOST ONLINE showed it; a home-network match's address),
	// host and joiner alike, to be shared again
	FString JoinLine;
	if (bNet)
	{
		const UVLOnline* Online = UVLOnline::Get(this);
		const UVLNetSession* Session = UVLNetSession::Get(this);
		if (Online && !Online->GetMatchCode().IsEmpty())
		{
			JoinLine = FString::Printf(TEXT("Match code:  %s"), *Online->GetMatchCode());
		}
		else if (Battle->IsNetHost())
		{
			const FString Mine = VLNet::LocalAddresses();
			JoinLine = Mine.IsEmpty() ? FString() : FString::Printf(TEXT("Join address:  %s"), *Mine);
		}
		else if (Session && !Session->GetLastAddress().IsEmpty())
		{
			JoinLine = FString::Printf(TEXT("Host address:  %s"), *Session->GetLastAddress());
		}
	}
	// A multiplayer match: the rows it has no use for (saves, restart, new game) are left out, so the menu is the short
	// list that works there; under its title a strip says what the match is doing (going on, paused, paused by the host),
	// and the code or address to share stands in a box of its own at the foot.
	// A preview (VLPreview.h): no match, so only Resume, New Game (another map or preview), Settings, Back to menu, Quit.
	const bool bPreview = UVLPreview::IsOn(this);
	auto RowShown = [bNet, bNetHost, bPreview](int32 i)
	{
		return bPreview ? (i == 0 || i == 4 || i == 6 || i == 7 || i == 8) : (!bNet || i == 0 || i >= 5 || (bNetHost && i == 1));
	};
	int32 Shown = 0;
	for (int32 i = 0; i < N; ++i) { Shown += RowShown(i) ? 1 : 0; }
	const float StripH = bNet ? 46.f : 0.f;
	const float FootH = bNet ? 38.f : 56.f;
	const float JoinH = JoinLine.IsEmpty() ? 0.f : 52.f;
	const FFit Fit(*this, FitScale(420.f, 104.f + StripH + Shown * 64.f + FootH + JoinH));      // (a view too small for it: drawn smaller)
	const float W = U(420.f), BH = U(54.f), Gap = U(10.f);
	const float H = U(104.f) + U(StripH) + Shown * (BH + Gap) + U(FootH) + U(JoinH);
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat((View.Y - H) * 0.5f - (1.f - In) * U(12.f));
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	if (bHostPaused)
	{
		// the joining game, its match paused by the host: this menu is its pause screen. The owner's words, as written
		// (not in capitals), at the largest size that keeps them inside the frame
		const FString Title(TEXT("Host paused the game"));
		const float TK = FMath::Min(1.f, (W - U(56.f)) / FMath::Max(TextSize(Title, U(30.f), Bold, U(1.5f)).X, 1.f));
		Text(Title, X + W * 0.5f, Y + U(28.f) + FMath::RoundToFloat(U(30.f) * (1.f - TK) * 0.5f), U(30.f) * TK, GoldBright, AlignCentre, Bold, U(1.5f) * TK);
	}
	else
	{
		Text(((bNet && !bMatchPaused) || bPreview) ? TEXT("MENU") : TEXT("PAUSED"), X + W * 0.5f, Y + U(26.f), U(32.f), GoldBright, AlignCentre, Bold, U(6.f));      // (a preview is not paused: nothing runs in it)
	}
	Rule(X + U(40.f), Y + U(78.f), W - U(80.f));
	if (bNet)
	{
		// the match's state: amber while it is paused (the pause sign beside it), quiet while it goes on
		const FString State = bHostPaused ? FString(TEXT("The match goes on when the host resumes it"))
			: bMatchPaused ? FString(TEXT("The match is paused for both players"))
			: FString(TEXT("The match goes on while this menu is up"));
		const FLinearColor Accent = bMatchPaused ? Amber : Gold;
		const FLinearColor Warm(1.f, 0.80f, 0.45f, 1.f);
		const FBox2D Strip(FVector2D(X + U(34.f), Y + U(94.f)), FVector2D(X + W - U(34.f), Y + U(94.f) + U(34.f)));
		RoundBox(Strip, U(RadiusButton), bMatchPaused ? FLinearColor(0.115f, 0.070f, 0.018f, 0.96f) : Inset, A(Accent, bMatchPaused ? 0.75f : 0.45f), FMath::Max(1.f, U(BorderW)));
		const float IS = bMatchPaused ? U(18.f) : 0.f, IGap = bMatchPaused ? U(8.f) : 0.f;
		const float TW = TextSize(State, U(14.f), Bold).X;
		const float TX = FMath::RoundToFloat((Strip.Min.X + Strip.Max.X - (IS + IGap + TW)) * 0.5f);
		if (bMatchPaused)
		{
			Icon(EVLIcon::Pause, TX, FMath::RoundToFloat((Strip.Min.Y + Strip.Max.Y - IS) * 0.5f), IS, A(Warm, 0.75f + 0.25f * FMath::Sin(float(Now) * 3.f)));
		}
		TextIn(FBox2D(FVector2D(TX + IS + IGap, Strip.Min.Y), Strip.Max), State, U(14.f), bMatchPaused ? Warm : A(Parchment, 0.85f), AlignLeft, Bold);
	}
	const TCHAR* Labels[N] = { TEXT("RESUME"), TEXT("SAVE GAME"), TEXT("LOAD GAME"), TEXT("RESTART"), TEXT("NEW GAME"), TEXT("CONTROLS"), TEXT("SETTINGS"), TEXT("QUIT TO MAIN MENU"), TEXT("QUIT GAME") };
	// (a match that is over has nothing to save)
	const UVLSaves* Saves = UVLSaves::Get(this);
	const bool bCanSave = Saves && Saves->SaveRefusal().IsEmpty();
	float BY = Y + U(104.f) + U(StripH);
	for (int32 i = 0; i < N; ++i)
	{
		if (!RowShown(i))
		{
			continue;
		}
		const FBox2D Box(FVector2D(X + U(34.f), BY), FVector2D(X + W - U(34.f), BY + BH));
		BY += BH + Gap;
		// (multiplayer: no saves, no restart, no new game; the host's second row pauses the whole match instead)
		const bool bPauseRow = bNetHost && i == 1;
		const bool bOff = bPauseRow ? !Battle->IsPlaying() : ((i == 1 && !bCanSave) || (bNet && i >= 1 && i <= 4));
		// (a paused multiplayer match: the first row only puts this menu away; the match resumes with the host's row)
		const TCHAR* Label = bPauseRow ? (bMatchPaused ? TEXT("RESUME THE MATCH") : TEXT("PAUSE THE MATCH"))
			: ((bNet && i == 7) ? TEXT("LEAVE THE MATCH") : ((bMatchPaused && i == 0) ? TEXT("CLOSE MENU") : ((bPreview && i == 7) ? TEXT("BACK TO MENU") : Labels[i])));
		// (the host's pause row: lit while the match is paused, the pause sign at its right end)
		const bool bClicked = MenuButton(Box, VLId::Menu + 10 + i, Label, !bOff, bPauseRow && bMatchPaused && !bOff);
		if (bPauseRow)
		{
			const float IS = U(22.f);
			Icon(EVLIcon::Pause, Box.Max.X - U(18.f) - IS, FMath::RoundToFloat((Box.Min.Y + Box.Max.Y - IS) * 0.5f), IS, bOff ? FLinearColor(0.4f, 0.4f, 0.45f, 0.6f) : A(GoldBright, bMatchPaused ? 1.f : 0.75f));
		}
		if (!bClicked)
		{
			continue;
		}
		if (bPauseRow)
		{
			if (UVLNetSession* Session = UVLNetSession::Get(this))
			{
				Session->SetMatchPaused(this, !bMatchPaused);
			}
			continue;
		}
		switch (i)
		{
		case 0: SetScreen(EVLScreen::None); break;
		case 1: OpenSub(EVLScreen::SaveGame); break;
		case 2: OpenSub(EVLScreen::LoadGame); break;
		case 3: AskConfirm(EConfirm::Restart); break;
		case 4: OpenSub(EVLScreen::NewGame); break;
		case 5: OpenSub(EVLScreen::Controls); break;
		case 6: OpenSub(EVLScreen::Settings); break;
		case 7: if (bPreview) { BackToMenu(); } else { AskConfirm(EConfirm::MainMenu); } break;      // (a preview has no match to lose: nothing asked)
		default: AskConfirm(EConfirm::Quit); break;
		}
	}
	// where and how this match is played, and the old Esc menu's keys
	const FString Note = bPreview ? FString::Printf(TEXT("%s  ·  preview"), MapName(CurrentMap()))
		: Battle && Battle->IsBattle()
		? FString::Printf(TEXT("%s  ·  %s  ·  %s"), MapName(CurrentMap()), UVLBattle::DifficultyName(Battle->GetDifficulty()), *ClockText(Battle->GetClock()))
		: FString::Printf(TEXT("%s  ·  sandbox"), MapName(CurrentMap()));
	Text(bNet ? FString::Printf(TEXT("%s  ·  multiplayer (%s)  ·  %s"), MapName(CurrentMap()), Battle->IsNetHost() ? TEXT("host") : TEXT("joined"), *ClockText(Battle->GetClock())) : Note,
		X + W * 0.5f, BY - U(4.f), U(14.f), DimInk, AlignCentre);
	if (bPreview)
	{
		HintRow({ TPair<FString, FString>(TEXT("Enter"), TEXT("Resume")), TPair<FString, FString>(TEXT("Esc"), TEXT("Resume")) }, X + W * 0.5f, BY + U(16.f), AlignCentre, 0.85f);
	}
	else if (!bNet)
	{
		// (the old Esc menu's keys as keycaps; M and X, the other map and quit, are in F1's list)
		HintRow({ TPair<FString, FString>(TEXT("Enter"), TEXT("Resume")), TPair<FString, FString>(TEXT("F5"), TEXT("Save")), TPair<FString, FString>(TEXT("F9"), TEXT("Load")) },
			X + W * 0.5f, BY + U(16.f), AlignCentre, 0.85f);
	}
	if (!JoinLine.IsEmpty())
	{
		// the code or address to share again: its name small and quiet, the value in gold, in a box of their own
		FString Name, Value;
		if (!JoinLine.Split(TEXT(":  "), &Name, &Value)) { Value = JoinLine; }
		Name = Name.ToUpper();
		const FBox2D Box(FVector2D(X + U(34.f), BY + U(24.f)), FVector2D(X + W - U(34.f), BY + U(24.f) + U(38.f)));
		RoundBox(Box, U(RadiusButton), Inset, Hairline, FMath::Max(1.f, U(BorderW)));
		const float NameW = TextSize(Name, U(12.f), Bold, U(1.5f)).X, Mid = U(12.f);
		const float Room = Box.GetSize().X - U(24.f) - NameW - Mid;
		const float VK = FMath::Clamp(Room / FMath::Max(TextSize(Value, U(18.f), Bold, U(1.f)).X, 1.f), 0.5f, 1.f);      // (several addresses: smaller, inside the box)
		const float ValueW = TextSize(Value, U(18.f) * VK, Bold, U(1.f) * VK).X;
		const float TX = FMath::RoundToFloat((Box.Min.X + Box.Max.X - (NameW + Mid + ValueW)) * 0.5f);
		TextIn(FBox2D(FVector2D(TX, Box.Min.Y + U(1.f)), Box.Max), Name, U(12.f), DimInk, AlignLeft, Bold, U(1.5f));
		TextIn(FBox2D(FVector2D(TX + NameW + Mid, Box.Min.Y), Box.Max), Value, U(18.f) * VK, GoldBright, AlignLeft, Bold, U(1.f) * VK);
	}
}

// ---------------------------------------------------------------------------- victory / defeat

void AVLHUD::DrawEndScreen()
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle)
	{
		return;
	}
	const bool bWon = Battle->GetWinner() == UVLBattle::Mine();
	const bool bNet = Battle->IsNetGame();
	const float In = FMath::Clamp(float(Now - StateTime) / 0.35f, 0.f, 1.f);
	DimScreen(0.5f * In);

	const FVLKingdom& Me = Battle->GetKingdom(UVLBattle::Mine());
	const FVLKingdom& Foe = Battle->GetKingdom(UVLBattle::Foe());
	const TPair<const TCHAR*, FString> Rows[] = {
		{ TEXT("Time"), ClockText(Battle->GetClock()) },
		{ TEXT("Map"), MapName(CurrentMap()) },
		{ bNet ? TEXT("Match") : TEXT("Difficulty"), bNet ? TEXT("Multiplayer") : DifficultyNames[FMath::Clamp(Battle->GetDifficulty(), 0, 2)] },
		{ TEXT("Troops recruited"), FString::FromInt(Me.Recruited) },
		{ TEXT("Troops lost"), FString::FromInt(Me.Lost) },
		{ TEXT("Enemies slain"), FString::FromInt(Me.Killed) },
		{ TEXT("Buildings lost"), FString::FromInt(Me.BuildingsLost) },
		{ TEXT("Enemy buildings razed"), FString::FromInt(Foe.BuildingsLost) },
	};
	const int32 NumRows = UE_ARRAY_COUNT(Rows);
	const FFit Fit(*this, FitScale(560.f, 170.f + NumRows * 30.f + 100.f + 62.f));
	const float W = U(560.f), RowH = U(30.f);
	const float H = U(170.f) + NumRows * RowH + U(100.f) + U(62.f);
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat((View.Y - H) * 0.5f - (1.f - In) * U(24.f));
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true, In);
	const FLinearColor Accent = bWon ? GoldBright : FLinearColor(0.95f, 0.30f, 0.22f, 1.f);
	Icon(bWon ? EVLIcon::Crown : EVLIcon::AlertLost, X + W * 0.5f - U(24.f), Y + U(20.f), U(48.f), FLinearColor(1.f, 1.f, 1.f, In));
	Text(bWon ? TEXT("VICTORY") : TEXT("DEFEAT"), X + W * 0.5f, Y + U(66.f), U(54.f), A(Accent, In), AlignCentre, Black, U(10.f));
	Text(Battle->IsAbandoned() ? TEXT("The other player left the match.") : (bWon ? TEXT("The enemy's castle has fallen.") : TEXT("Your castle has fallen.")),
		X + W * 0.5f, Y + U(132.f), U(16.f), A(Parchment, In), AlignCentre);
	Rule(X + U(50.f), Y + U(162.f), W - U(100.f), In);
	float RY = Y + U(176.f);
	for (int32 i = 0; i < NumRows; ++i, RY += RowH)
	{
		if (i & 1) { Fill(X + U(40.f), RY, W - U(80.f), RowH, FLinearColor(1.f, 1.f, 1.f, 0.03f * In)); }
		const FBox2D Row(FVector2D(X + U(56.f), RY), FVector2D(X + W - U(56.f), RY + RowH));
		TextIn(Row, Rows[i].Key, U(16.f), A(DimInk, In), AlignLeft);
		TextIn(Row, Rows[i].Value, U(17.f), A(Parchment, In), AlignRight, Bold);
	}
	const float BW = (W - U(80.f) - U(14.f)) * 0.5f, BY = Y + H - U(82.f) - U(62.f);
	if (MenuButton(FBox2D(FVector2D(X + U(40.f), BY), FVector2D(X + U(40.f) + BW, BY + U(54.f))), VLId::Menu + 20, TEXT("PLAY AGAIN"), !bNet))
	{
		OpenMatch(this, CurrentMap(), Battle->GetDifficulty(), CurrentDev());
	}
	if (MenuButton(FBox2D(FVector2D(X + W - U(40.f) - BW, BY), FVector2D(X + W - U(40.f), BY + U(54.f))), VLId::Menu + 21, TEXT("MAIN MENU")))
	{
		if (UVLNetSession* Session = UVLNetSession::Get(this); Session && bNet)
		{
			Session->Leave(this);       // (a multiplayer match: the connection ends, the title screen comes up)
			return;
		}
		UGameplayStatics::SetGamePaused(this, false);
		VLLoadingScreen::Travel(this, MapPath(CurrentMap()), FString());      // (no match: the title screen comes up)
	}
	// this game's own: the world keeps moving behind the screen, and can be watched
	if (MenuButton(FBox2D(FVector2D(X + U(40.f), BY + U(62.f)), FVector2D(X + W - U(40.f), BY + U(62.f) + U(48.f))), VLId::Menu + 22, TEXT("KEEP WATCHING")))
	{
		SetScreen(EVLScreen::None);
	}
}

// ---------------------------------------------------------------------------- shared screens

void AVLHUD::DrawLegendOverlay()
{
	DimScreen(0.5f);
	DrawControlsPanel(View.X * 0.5f, true);
}

void AVLHUD::DrawSub(float CentreX)
{
	if (UVLGraphics::DisplayConfirmSeconds() > 0.f)
	{
		return;                     // ("Keep this display mode?" is up in its place: DrawDisplayConfirm)
	}
	if (bConfirm)
	{
		DrawConfirmPanel(CentreX);
		return;
	}
	switch (Sub)
	{
	case EVLScreen::NewGame: DrawNewGamePanel(CentreX); break;
	case EVLScreen::Multiplayer: DrawMultiplayerPanel(CentreX); break;
	case EVLScreen::Controls: DrawControlsPanel(CentreX, true); break;
	case EVLScreen::Settings: DrawSettingsPanel(CentreX); break;
	case EVLScreen::SaveGame: DrawSavesPanel(CentreX, true); break;
	case EVLScreen::LoadGame: DrawSavesPanel(CentreX, false); break;
	case EVLScreen::Stats: DrawStatsPanel(CentreX); break;
	default: break;
	}
}

void AVLHUD::DrawControlsPanel(float CentreX, bool bCloseButton)
{
	const int32 NL = UE_ARRAY_COUNT(ControlsLeft), NR = UE_ARRAY_COUNT(ControlsRight);
	// (the tallest panel of all: on a view under 1080 design units high, a 1280 x 720 window, it is drawn smaller)
	const FFit Fit(*this, FitScale(2.f * 520.f + 70.f, 92.f + FMath::Max(NL, NR) * 27.f + (bCloseButton ? 84.f : 24.f)));
	const float RowH = U(27.f), ColW = U(520.f), KeyW = U(168.f);      // (520: the longest lines ran 40 px past a 470 column)
	const float W = 2.f * ColW + U(70.f);
	const float H = U(92.f) + FMath::Max(NL, NR) * RowH + (bCloseButton ? U(84.f) : U(24.f));
	const float X = PanelX(CentreX, W), Y = FMath::RoundToFloat(FMath::Max((View.Y - H) * 0.5f, U(8.f)));
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	Text(TEXT("CONTROLS"), X + W * 0.5f, Y + U(22.f), U(26.f), GoldBright, AlignCentre, Bold, U(5.f));
	Rule(X + U(40.f), Y + U(66.f), W - U(80.f));
	for (int32 Col = 0; Col < 2; ++Col)
	{
		const FControlRow* Rows = Col == 0 ? ControlsLeft : ControlsRight;
		const int32 Num = Col == 0 ? NL : NR;
		const float CX = X + U(30.f) + Col * (ColW + U(10.f));
		float RY = Y + U(84.f);
		for (int32 i = 0; i < Num; ++i, RY += RowH)
		{
			const FBox2D Row(FVector2D(CX, RY), FVector2D(CX + ColW, RY + RowH));
			if (!Rows[i].Keys)
			{
				TextIn(FBox2D(Row.Min + FVector2D(0.f, U(4.f)), Row.Max), Rows[i].What, U(14.f), Gold, AlignLeft, Bold, U(2.f));
				const float HW = TextSize(Rows[i].What, U(14.f), Bold, U(2.f)).X;
				Fill(CX + HW + U(10.f), RY + RowH * 0.5f + U(3.f), ColW - HW - U(10.f), FMath::Max(1.f, U(1.f)), A(Bronze, 0.8f));
				continue;
			}
			TextIn(FBox2D(Row.Min, FVector2D(CX + KeyW, Row.Max.Y)), Rows[i].Keys, U(15.f), GoldBright, AlignRight, Bold);
			TextIn(FBox2D(FVector2D(CX + KeyW + U(14.f), RY), Row.Max), Rows[i].What, U(15.f), Parchment, AlignLeft);
		}
	}
	if (bCloseButton)
	{
		const float BW = U(220.f);
		if (MenuButton(FBox2D(FVector2D(X + (W - BW) * 0.5f, Y + H - U(72.f)), FVector2D(X + (W + BW) * 0.5f, Y + H - U(22.f))), VLId::LegendClose, TEXT("CLOSE")))
		{
			if (bLegend) { bLegend = false; }
			else { OpenSub(EVLScreen::None); }
		}
	}
}

void AVLHUD::DrawSettingsPanel(float CentreX)
{
	AVLGameMode* GM = AVLGameMode::Local(this);
	AVLKing* Me = King;
	// (consolidated 2026-12-09, the owner: "remove all unnecessary settings stuff ... Smart, Auto, Graphics: low,
	// medium, high"). One Graphics choice drives every technical setting (UVLGraphics: the tiers, Smart, the audio
	// quality); what is left is what a player sets for himself: four volumes (Master, Atmosphere, Sound effects and
	// Music: Atmosphere and Sound effects back 2026-12-11), the window, the size of the interface, the fog of war, the
	// camera. Gone from here, kept as console variables: the render scale (vl.Gfx.Scale), dynamic resolution
	// (vl.Gfx.DynRes), the frame-rate limit (60; vl.Gfx.FrameCap).
#if PLATFORM_MAC
	const int32 NumRows = 13;
#else
	const int32 NumRows = 14;       // (Display mode and Resolution where the Mac has its Window row)
#endif
	const int32 NumHeads = 3;       // GRAPHICS, GAMEPLAY, CAMERA
	// (a view too low for the panel, a 1280 x 720 window or a large Interface scale: drawn smaller, whole)
	const float TabsH = 50.f;       // (the Options / Stats tabs under the title)
	// Music in Select song: its player beside the panel, on the right (the panel stays where it is when there is room,
	// so the Auto | Select song switch does not move from under the pointer)
	const bool bPlayer = GM && GM->IsMusicSelect();
	const float PlayerW = 440.f, PlayerGap = 16.f;
	const FFit Fit(*this, FitScale(600.f + (bPlayer ? PlayerGap + PlayerW : 0.f), 92.f + TabsH + NumRows * 46.f + NumHeads * 34.f + 96.f + 24.f));
	const float W = U(600.f), RowH = U(46.f), HeadH = U(34.f);
	const float H = U(92.f) + U(TabsH) + NumRows * RowH + NumHeads * HeadH + U(96.f) + U(24.f);
	float X = PanelX(CentreX, W);
	const float Y = FMath::RoundToFloat(FMath::Max((View.Y - H) * 0.5f, U(8.f)));
	if (bPlayer)
	{
		X = FMath::RoundToFloat(FMath::Max(FMath::Min(X, float(View.X) - U(10.f) - U(PlayerGap + PlayerW) - W), PanelLeft + U(10.f)));
	}
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	Text(TEXT("SETTINGS"), X + W * 0.5f, Y + U(22.f), U(26.f), GoldBright, AlignCentre, Bold, U(5.f));
	Rule(X + U(40.f), Y + U(66.f), W - U(80.f));

	const float LX = X + U(40.f), SX = X + U(250.f), SW = U(230.f), VX = X + W - U(40.f);
	float RY = Y + U(88.f);
	// its two sections: the options below, and Stats (every troop, ship and building with its numbers: VLHUDStats.cpp)
	for (int32 t = 0; t < 2; ++t)
	{
		const float Gap = U(6.f), TW = (VX - LX - Gap) * 0.5f;
		const float L = FMath::RoundToFloat(LX + t * (TW + Gap));
		const FBox2D Box(FVector2D(L, RY - U(6.f)), FVector2D(FMath::RoundToFloat(L + TW), RY + U(TabsH) - U(16.f)));
		const FBtn B = Button(Box, VLId::Stats + 90 + t);
		if (t == 0)
		{
			Fill(Box.Min.X, Box.Min.Y, Box.Max.X - Box.Min.X, Box.Max.Y - Box.Min.Y, A(Gold, 0.30f));
			Outline(Box, GoldBright, FMath::Max(1.f, U(1.5f)));
		}
		else
		{
			ButtonFrame(Box, B, true);
		}
		TextIn(FBox2D(Box.Min + FVector2D(0.f, B.bHeld && t == 1 ? U(1.f) : 0.f), Box.Max), t == 0 ? TEXT("OPTIONS") : TEXT("STATS"), U(15.f),
			t == 0 ? GoldBright : FMath::Lerp(Parchment, GoldBright, B.Hot), AlignCentre, Bold, U(2.f));
		if (t == 1 && B.bClicked)
		{
			Click();
			OpenSub(EVLScreen::Stats);
			return;
		}
	}
	RY += U(TabsH);
	auto Label = [&](const TCHAR* Name) { TextIn(FBox2D(FVector2D(LX, RY), FVector2D(SX, RY + RowH)), Name, U(17.f), Parchment, AlignLeft); };
	auto Value = [&](const FString& String) { TextIn(FBox2D(FVector2D(SX + SW, RY), FVector2D(VX, RY + RowH)), String, U(16.f), GoldBright, AlignRight, Bold); };
	auto SliderBox = [&]() { return FBox2D(FVector2D(SX, RY + U(6.f)), FVector2D(SX + SW, RY + RowH - U(6.f))); };

	// volumes (the owner, 2026-12-11: "re-add the ability to control atmosphere ... the bird, the water, and the
	// nighttime sounds ... Sound effects will be troops ... and everything else. We have the music, and then we have the
	// master volume"). Every sound of the game follows exactly one of the last three, and all of them the first:
	//   Master volume   everything (the audio device's primary volume)
	//   Atmosphere      the ambience beds: UVLSoundscape's sea and shore (waves, gulls), rivers and falls, the night,
	//                   and the game mode's S_AmbientLoop (UVLSoundscape::AmbienceVolume)
	//   Sound effects   the rest: troops, swords, bows, steps, building, ships under way, catapults, alerts, the
	//                   interface's clicks (UVLBattle::EffectsVolume)
	//   Music           the game mode's songs
	// The audio's quality (voices, reverb) follows the Graphics setting. A help line under the label says what each of
	// the two middle ones covers (as Graphics says what Smart runs at).
	auto TwoLineLabel = [&](const TCHAR* Name, const TCHAR* Help)
	{
		TextIn(FBox2D(FVector2D(LX, RY + U(2.f)), FVector2D(SX, RY + RowH * 0.62f)), Name, U(17.f), Parchment, AlignLeft);
		TextIn(FBox2D(FVector2D(LX, RY + RowH * 0.52f), FVector2D(SX, RY + RowH - U(2.f))), Help, U(12.f), DimInk, AlignLeft);
	};
	Label(TEXT("Master volume"));
	if (Slider(SliderBox(), VLId::Setting + 0, MasterVolume, 0.f, 1.f)) { ApplySettings(); bSettingsDirty = true; }
	Value(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(MasterVolume * 100.f)));
	RY += RowH;
	TwoLineLabel(TEXT("Atmosphere"), TEXT("birds, water, wind, night"));
	if (Slider(SliderBox(), VLId::Setting + 4, UVLSoundscape::AmbienceVolume, 0.f, 1.f)) { bSettingsDirty = true; }
	Value(UVLSoundscape::AmbienceVolume > 0.001f ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt(UVLSoundscape::AmbienceVolume * 100.f)) : FString(TEXT("Off")));
	RY += RowH;
	TwoLineLabel(TEXT("Sound effects"), TEXT("troops, combat, building, clicks"));
	if (Slider(SliderBox(), VLId::Setting + 1, UVLBattle::EffectsVolume, 0.f, 1.f)) { bSettingsDirty = true; }
	Value(UVLBattle::EffectsVolume > 0.001f ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt(UVLBattle::EffectsVolume * 100.f)) : FString(TEXT("Off")));
	RY += RowH;
	Label(TEXT("Music"));
	{
		float Music = GM ? GM->GetMusicSetting() : 0.f;
		if (Slider(SliderBox(), VLId::Setting + 2, Music, 0.f, 1.f) && GM)
		{
			GM->SetMusicSetting(FMath::RoundToFloat(Music * 20.f) / 20.f);
		}
		Value(Music > 0.001f ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Music * 100.f)) : FString(TEXT("Off")));
	}
	RY += RowH;
	// (Music mode's row is drawn below, with the other choices: Segments)
	const float MusicModeY = RY;
	RY += RowH;

	// each click steps to the next choice
	auto Choice = [&](uint32 Id, const FString& Current, const TCHAR* Key)
	{
		const FBox2D Box = SliderBox();
		const FBtn B = Button(Box, Id);
		ButtonFrame(Box, B, true);
		TextIn(FBox2D(Box.Min + FVector2D(0.f, B.bHeld ? U(1.f) : 0.f), Box.Max), Current, U(16.f), FMath::Lerp(Parchment, GoldBright, B.Hot), AlignCentre, Bold);
		if (Key) { KeyCap(Key, VX, RY + (RowH - U(19.f)) * 0.5f, true); }
		if (B.bClicked) { Click(); bSettingsDirty = true; }
		return B.bClicked;
	};
	// every choice side by side, the current one lit ("Low | Medium | High"): one click picks it (user request
	// 2026-11-23, in place of a button cycling through them). Returns the one picked this frame, or INDEX_NONE.
	// Ids: VLId::Setting + 20 + Row * 8 + choice.
	auto Segments = [&](int32 Row, std::initializer_list<const TCHAR*> Names, int32 Current) -> int32
	{
		const int32 N = int32(Names.size());
		const float Gap = U(4.f), Left = SX, Right = VX;
		const float SegW = (Right - Left - Gap * (N - 1)) / FMath::Max(N, 1);
		const float Size = N >= 5 ? U(14.f) : U(15.f);
		int32 Picked = INDEX_NONE, i = 0;
		for (const TCHAR* Name : Names)
		{
			const float L = FMath::RoundToFloat(Left + i * (SegW + Gap));
			const FBox2D Box(FVector2D(L, RY + U(6.f)), FVector2D(FMath::RoundToFloat(L + SegW), RY + RowH - U(6.f)));
			const bool bOn = i == Current;
			const FBtn B = Button(Box, VLId::Setting + 20 + Row * 8 + i);
			if (bOn)
			{
				Fill(Box.Min.X, Box.Min.Y, Box.Max.X - Box.Min.X, Box.Max.Y - Box.Min.Y, A(Gold, 0.30f));
				Outline(Box, GoldBright, FMath::Max(1.f, U(1.5f)));
			}
			else
			{
				ButtonFrame(Box, B, true);
			}
			TextIn(FBox2D(Box.Min + FVector2D(0.f, B.bHeld && !bOn ? U(1.f) : 0.f), Box.Max), Name, Size,
				bOn ? GoldBright : FMath::Lerp(Parchment, GoldBright, B.Hot), AlignCentre, Bold);
			if (B.bClicked && !bOn)
			{
				Click();
				bSettingsDirty = true;
				Picked = i;
			}
			++i;
		}
		return Picked;
	};
	// a section's heading, as on the controls screen
	auto Head = [&](const TCHAR* Name)
	{
		const FBox2D Box(FVector2D(LX, RY), FVector2D(VX, RY + HeadH));
		TextIn(FBox2D(Box.Min + FVector2D(0.f, U(4.f)), Box.Max), Name, U(14.f), Gold, AlignLeft, Bold, U(2.f));
		const float HW = TextSize(Name, U(14.f), Bold, U(2.f)).X;
		Fill(LX + HW + U(10.f), RY + HeadH * 0.5f + U(3.f), VX - LX - HW - U(10.f), FMath::Max(1.f, U(1.f)), A(Bronze, 0.8f));
		RY += HeadH;
	};
	// Music mode (the owner, 2026-12-10: "it should be auto or select song"): Auto (the soundtrack in turn, the default;
	// in multiplayer the match's song) or Select song, whose player opens beside the panel (DrawMusicPlayer). The label
	// says which song plays now, as Graphics does under Smart. AVLGameMode::SetMusicPick: played at once and saved.
	{
		const float RowY = RY;
		RY = MusicModeY;
		const FString Playing = GM ? GM->SongPlayingName() : FString();
		if (!Playing.IsEmpty())
		{
			TextIn(FBox2D(FVector2D(LX, RY + U(2.f)), FVector2D(SX, RY + RowH * 0.62f)), TEXT("Music mode"), U(17.f), Parchment, AlignLeft);
			TextIn(FBox2D(FVector2D(LX, RY + RowH * 0.52f), FVector2D(SX, RY + RowH - U(2.f))), FString::Printf(TEXT("now %s"), *Playing), U(12.f), DimInk, AlignLeft);
		}
		else
		{
			Label(TEXT("Music mode"));
		}
		const int32 Pick = Segments(7, { TEXT("Auto"), TEXT("Select song") }, bPlayer ? 1 : 0);
		if (Pick != INDEX_NONE && GM)
		{
			// Select song opens on the song playing now, uninterrupted (none playing: the one chosen last time)
			GM->SetMusicPick(Pick == 0 ? AVLGameMode::MusicAuto : GM->GetSongPlaying() >= 0 ? GM->GetSongPlaying() : GM->GetMusicChoice());
			MusicListFollowed = -1;
		}
		RY = RowY;
	}
	// Graphics (UVLGraphics): Smart (the default: it picks and keeps adjusting the level from the frame rate, the GPU and
	// the view) or a fixed Low / Medium / High. Under Smart the label says what it runs at now.
	Head(TEXT("GRAPHICS"));
	if (UVLGraphics::GetMode() == UVLGraphics::ModeSmart)
	{
		TextIn(FBox2D(FVector2D(LX, RY + U(2.f)), FVector2D(SX, RY + RowH * 0.62f)), TEXT("Graphics"), U(17.f), Parchment, AlignLeft);
		TextIn(FBox2D(FVector2D(LX, RY + RowH * 0.52f), FVector2D(SX, RY + RowH - U(2.f))), FString::Printf(TEXT("now %s"), *UVLGraphics::SmartSummary()),
			U(12.f), DimInk, AlignLeft);
	}
	else
	{
		Label(TEXT("Graphics"));
	}
	{
		const int32 Pick = Segments(0, { TEXT("Smart"), TEXT("Low"), TEXT("Medium"), TEXT("High") }, UVLGraphics::GetMode());
		if (Pick != INDEX_NONE) { UVLGraphics::SetMode(GetWorld(), Pick); }
	}
	RY += RowH;
	// the window (saved in GameUserSettings by UVLGraphics, as F11 / Alt+Enter and a dragged edge are; the editor's
	// play window is the editor's own)
#if PLATFORM_MAC
	Label(TEXT("Window"));
	if (!UVLGraphics::CanChangeWindow())
	{
		Choice(VLId::Setting + 11, FString(TEXT("Editor window")), nullptr);
	}
	else if (Segments(6, { TEXT("Windowed"), TEXT("Full screen") }, UVLGraphics::IsFullscreen() ? 1 : 0) != INDEX_NONE)
	{
		UVLGraphics::ToggleFullscreen();
	}
	RY += RowH;
#else
	// Windows: the display mode (a window, borderless full screen at the desktop's size, exclusive full screen at a
	// mode of the display's), the resolution and VSync. UVLGraphics makes the change in its next tick, never here in
	// the draw. No size is passed: full screen takes the display's native resolution, and a window out of full screen
	// is maximized (the screen's resolution), so nothing has to be set by hand.
	Label(TEXT("Display mode"));
	if (!UVLGraphics::CanChangeWindow())
	{
		Choice(VLId::Setting + 11, FString(TEXT("Editor window")), nullptr);
	}
	else
	{
		const int32 Pick = Segments(4, { TEXT("Windowed"), TEXT("Borderless"), TEXT("Full screen") }, UVLGraphics::GetDisplayMode());
		if (Pick != INDEX_NONE) { UVLGraphics::SetDisplay(Pick, FIntPoint::ZeroValue); }
	}
	RY += RowH;
	Label(TEXT("Resolution"));
	{
		// [<] 2560 x 1440 [>]: the display's own modes in exclusive full screen, the usual sizes in a window; borderless
		// full screen is the desktop's size, shown and not to be chosen
		const FBox2D Box = SliderBox();
		const bool bPick = UVLGraphics::CanPickResolution();
		const FIntPoint Res = UVLGraphics::GetResolution();
		const float AW = U(36.f), AG = U(4.f);
		const FBox2D Mid(FVector2D(Box.Min.X + AW + AG, Box.Min.Y), FVector2D(Box.Max.X - AW - AG, Box.Max.Y));
		Fill(Mid.Min.X, Mid.Min.Y, Mid.Max.X - Mid.Min.X, Mid.Max.Y - Mid.Min.Y, Inset);
		Outline(Mid, A(Bronze, bPick ? 0.9f : 0.5f), FMath::Max(1.f, U(1.f)));
		TextIn(Mid, FString::Printf(TEXT("%d x %d"), Res.X, Res.Y), U(16.f), bPick ? Parchment : DimInk, AlignCentre, Bold);
		for (int32 d = 0; d < 2; ++d)
		{
			const FBox2D Arrow = d == 0 ? FBox2D(Box.Min, FVector2D(Box.Min.X + AW, Box.Max.Y)) : FBox2D(FVector2D(Box.Max.X - AW, Box.Min.Y), Box.Max);
			const FBtn B = Button(Arrow, VLId::Setting + 12 + d, bPick);
			ButtonFrame(Arrow, B, bPick);
			TextIn(FBox2D(Arrow.Min + FVector2D(0.f, B.bHeld ? U(1.f) : 0.f), Arrow.Max), d == 0 ? TEXT("<") : TEXT(">"), U(18.f), bPick ? FMath::Lerp(Parchment, GoldBright, B.Hot) : A(DimInk, 0.6f), AlignCentre, Bold);
			if (B.bClicked) { Click(); UVLGraphics::StepResolution(d == 0 ? -1 : 1); }
		}
		if (!bPick && UVLGraphics::CanChangeWindow())
		{
			TextIn(FBox2D(FVector2D(SX + SW, RY), FVector2D(VX, RY + RowH)), TEXT("desktop"), U(14.f), DimInk, AlignRight);
		}
	}
	RY += RowH;
	// (no VSync row: it is always on, no tearing; user request 2026-11-23. UVLGraphics::OnWorldBeginPlay)
#endif
	// Interface scale: applied when the slider is let go, so the panel does not resize under the cursor mid-drag.
	Label(TEXT("Interface scale"));
	Slider(SliderBox(), VLId::Setting + 3, PendingScale, 0.8f, 1.4f);
	PendingScale = FMath::RoundToFloat(PendingScale * 20.f) / 20.f;
	if (ActiveId != VLId::Setting + 3 && !FMath::IsNearlyEqual(PendingScale, InterfaceScale))
	{
		InterfaceScale = PendingScale;
		bSettingsDirty = true;
	}
	Value(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(PendingScale * 100.f)));
	RY += RowH;
	// Gameplay: the fog of war (UVLFog::GetFogSetting; user request 2026-11-29). In a multiplayer match only the host
	// chooses (sent to the joining game by AVLGameState::bFogOfWar); the joining player sees the host's choice, locked.
	Head(TEXT("GAMEPLAY"));
	Label(TEXT("Fog of war"));
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		if (Battle && Battle->IsNetGame() && !Battle->IsNetHost())
		{
			const FBox2D Box = SliderBox();
			Fill(Box.Min.X, Box.Min.Y, VX - Box.Min.X, Box.Max.Y - Box.Min.Y, Inset);
			Outline(FBox2D(Box.Min, FVector2D(VX, Box.Max.Y)), A(Bronze, 0.5f), FMath::Max(1.f, U(1.f)));
			TextIn(FBox2D(Box.Min, FVector2D(VX, Box.Max.Y)), FString::Printf(TEXT("%s  (the host decides)"), UVLFog::FogWanted(this) ? TEXT("On") : TEXT("Off")),
				U(15.f), DimInk, AlignCentre, Bold);
		}
		else
		{
			const int32 Pick = Segments(5, { TEXT("On"), TEXT("Off") }, UVLFog::GetFogSetting() ? 0 : 1);
			if (Pick != INDEX_NONE) { UVLFog::SetFogSetting(Pick == 0); }
		}
	}
	RY += RowH;
	Head(TEXT("CAMERA"));
	Label(TEXT("Camera angle"));
	if (Choice(VLId::Setting + 5, AVLKing::CameraAngleName(Me ? Me->GetCameraAngle() : 2), IsTitle() ? nullptr : TEXT("V")) && Me) { Me->CycleCameraAngle(); }
	RY += RowH;
	Label(TEXT("Mouse sensitivity"));
	{
		// a slider (user request 2026-11-23), 10% .. 200% in steps of 5; applied while dragged, saved when let go
		// (L still steps through the quarters)
		float Speed = Me ? Me->GetLookSpeedSetting() : 0.5f;
		if (Slider(SliderBox(), VLId::Setting + 6, Speed, 0.1f, 2.f) && Me)
		{
			Me->SetLookSpeed(FMath::RoundToFloat(Speed * 20.f) / 20.f, false);
			bLookSpeedDirty = true;
		}
		if (bLookSpeedDirty && ActiveId != VLId::Setting + 6 && Me)
		{
			Me->SetLookSpeed(Me->GetLookSpeedSetting(), true);
			bLookSpeedDirty = false;
		}
		Value(FString::Printf(TEXT("%.0f%%"), (Me ? Me->GetLookSpeedSetting() : 0.5f) * 100.f));
	}
	RY += RowH;
	Label(TEXT("Invert look"));
	if (Choice(VLId::Setting + 7, AVLKing::LookInvertName(Me ? Me->GetLookInvert() : 0), IsTitle() ? nullptr : TEXT("I")) && Me) { Me->CycleLookInvert(); }
	RY += RowH;
	// (the first-person lens, V: Wide as it was, or Medium, less stretched; the owner, 2026-12-07. The hero view's own
	// zoom comes only with a bow drawn, AVLKing::FirstPersonBowLens, 2026-12-08)
	Label(TEXT("First-person view"));
	if (Choice(VLId::Setting + 8, AVLKing::FirstPersonLensName(AVLKing::GetFirstPersonLens()), nullptr)) { AVLKing::SetFirstPersonLens(1 - AVLKing::GetFirstPersonLens()); }
	RY += RowH;

	// (each row's own key is on its row: under them only the way back, 2026-12-07)
	HintRow({ TPair<FString, FString>(TEXT("Esc"), TEXT("Back")) }, X + W * 0.5f, RY + U(6.f), AlignCentre, 0.9f);
	const float BW = U(220.f);
	if (MenuButton(FBox2D(FVector2D(X + (W - BW) * 0.5f, Y + H - U(74.f)), FVector2D(X + (W + BW) * 0.5f, Y + H - U(24.f))), VLId::Screen, TEXT("DONE")))
	{
		OpenSub(EVLScreen::None);
		return;
	}
	if (bPlayer)
	{
		const float PX = X + W + U(PlayerGap);
		DrawMusicPlayer(FBox2D(FVector2D(PX, Y), FVector2D(PX + U(PlayerW), Y + H)), GM);
	}
}

namespace
{
	/** m:ss (a length not known yet: -:--). */
	FString SongClock(float Seconds)
	{
		if (Seconds <= 0.f || Seconds >= 10000.f)
		{
			return TEXT("-:--");
		}
		const int32 S = FMath::FloorToInt(Seconds);
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}
}

void AVLHUD::DrawMusicPlayer(const FBox2D& Box, AVLGameMode* GM)
{
	// What follows when a song ends: the next song down the list (wrapping round), as an album plays. Chosen over
	// repeating it because a match runs far longer than a song: one song over and over is what Auto was there to avoid,
	// and the list's order is the player's to step through (previous / next). Said under the controls ("When it ends, next: ...").
	const float X = Box.Min.X, Y = Box.Min.Y, W = Box.Max.X - Box.Min.X, H = Box.Max.Y - Box.Min.Y;
	Panel(Box, true);
	Text(TEXT("MUSIC"), X + W * 0.5f, Y + U(22.f), U(26.f), GoldBright, AlignCentre, Bold, U(5.f));
	Rule(X + U(32.f), Y + U(66.f), W - U(64.f));
	const float LX = X + U(32.f), RX = X + W - U(32.f);
	const int32 N = AVLGameMode::NumMusicTracks();
	const int32 Playing = GM->GetSongPlaying();
	const int32 Shown = Playing >= 0 ? Playing : GM->GetMusicChoice();     // (loading: the chosen one, on its way)
	const bool bPaused = GM->IsMusicPaused();
	const bool bOff = GM->GetMusicSetting() <= 0.f;

	// ---- the song playing
	float RY = Y + U(84.f);
	const TCHAR* State = bOff ? TEXT("MUSIC IS OFF") : Playing < 0 ? TEXT("LOADING") : bPaused ? TEXT("PAUSED") : TEXT("NOW PLAYING");
	TextIn(FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + U(18.f))), State, U(13.f), bOff ? DimInk : Gold, AlignLeft, Bold, U(2.f));
	TextIn(FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + U(18.f))), FString::Printf(TEXT("%d of %d"), Shown + 1, N), U(13.f), DimInk, AlignRight);
	RY += U(20.f);
	TextIn(FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + U(34.f))), AVLGameMode::MusicPickName(Shown), U(24.f), Playing >= 0 ? GoldBright : Parchment, AlignLeft, Bold);
	RY += U(44.f);

	// the bar: how far into it; a click or a drag along it seeks (the song goes there when the button is let go)
	const float Length = Playing >= 0 ? AVLGameMode::SongLength(Playing) : AVLGameMode::SongLength(Shown);
	const float Pos = Playing >= 0 ? GM->GetSongPosition() : 0.f;
	{
		const FBox2D Bar(FVector2D(LX, RY - U(8.f)), FVector2D(RX, RY + U(16.f)));
		const bool bCanSeek = Playing >= 0 && Length > 1.f;
		const FBtn B = Button(Bar, VLId::Music + 3, bCanSeek);
		const float Knob = U(14.f), BW = Bar.Max.X - Bar.Min.X;
		if (bCanSeek && (B.bHeld || B.bClicked))
		{
			const float Px = B.bHeld && bMouse ? Mouse.X : Press.Pos.X;
			MusicSeekFrac = FMath::Clamp((Px - Bar.Min.X - Knob * 0.5f) / FMath::Max(BW - Knob, 1.f), 0.f, 1.f);
			bMusicSeeking = true;
		}
		else if (bMusicSeeking)
		{
			bMusicSeeking = false;
			if (bCanSeek)
			{
				GM->SeekMusic(MusicSeekFrac * Length);
			}
		}
		const float T = bMusicSeeking ? MusicSeekFrac : (Length > 0.f ? FMath::Clamp(Pos / Length, 0.f, 1.f) : 0.f);
		const float CY = RY + U(4.f), TH = U(8.f);
		Meter(Bar.Min.X, FMath::RoundToFloat(CY - TH * 0.5f), BW, TH, T, FMath::Lerp(Gold, GoldBright, B.Hot));
		if (bCanSeek)
		{
			const float KX = FMath::RoundToFloat(Bar.Min.X + T * (BW - Knob));
			RoundBox(FBox2D(FVector2D(KX, CY - U(9.f)), FVector2D(KX + Knob, CY + U(9.f))), U(5.f), FLinearColor(0.10f, 0.13f, 0.21f, 1.f),
				B.bHeld || B.bHover ? GoldBright : Gold, FMath::Max(1.f, U(BorderW)));
		}
		RY += U(22.f);
		TextIn(FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + U(18.f))), SongClock(bMusicSeeking ? MusicSeekFrac * Length : Pos).Replace(TEXT("-:--"), TEXT("0:00")), U(14.f), Parchment, AlignLeft, Bold);
		TextIn(FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + U(18.f))), SongClock(Length), U(14.f), DimInk, AlignRight, Bold);
		RY += U(28.f);
	}

	// the controls: previous, play / pause, next (drawn glyphs: a triangle a row of pixels at a time)
	{
		auto Triangle = [&](float L, float T, float TW, float TH, bool bRight, const FLinearColor& C)
		{
			const int32 Rows = FMath::Max(2, FMath::RoundToInt(TH));
			for (int32 r = 0; r < Rows; ++r)
			{
				const float Half = 1.f - FMath::Abs((r + 0.5f) / Rows * 2.f - 1.f);
				const float RW = FMath::RoundToFloat(TW * Half);
				if (RW >= 1.f)
				{
					Fill(bRight ? L : L + TW - RW, T + r, RW, 1.f, C);
				}
			}
		};
		const float BH = U(48.f), SW = U(64.f), PW = U(84.f), Gap = U(12.f);
		const float Left = FMath::RoundToFloat(X + (W - (2.f * SW + PW + 2.f * Gap)) * 0.5f);
		for (int32 k = 0; k < 3; ++k)
		{
			// k: 0 previous, 1 play / pause, 2 next
			const float L = k == 0 ? Left : k == 1 ? Left + SW + Gap : Left + SW + Gap + PW + Gap;
			const FBox2D Btn(FVector2D(L, RY), FVector2D(L + (k == 1 ? PW : SW), RY + BH));
			const bool bEnabled = !bOff && (k != 1 || Playing >= 0);
			const FBtn B = Button(Btn, VLId::Music + (k == 1 ? 0 : k == 0 ? 1 : 2), bEnabled);
			ButtonFrame(Btn, B, bEnabled, k == 1);
			const FLinearColor C = bEnabled ? FMath::Lerp(Parchment, GoldBright, k == 1 ? 1.f : B.Hot) : A(DimInk, 0.6f);
			const float CX = (Btn.Min.X + Btn.Max.X) * 0.5f, CY = (Btn.Min.Y + Btn.Max.Y) * 0.5f + (B.bHeld ? U(1.f) : 0.f);
			const float G = U(18.f);        // (the glyph's height)
			if (k == 1 && !bPaused && Playing >= 0)
			{
				const float BarW = FMath::RoundToFloat(G * 0.3f);
				Fill(FMath::RoundToFloat(CX - BarW - U(3.f)), FMath::RoundToFloat(CY - G * 0.5f), BarW, G, C);
				Fill(FMath::RoundToFloat(CX + U(3.f)), FMath::RoundToFloat(CY - G * 0.5f), BarW, G, C);
			}
			else if (k == 1)
			{
				Triangle(FMath::RoundToFloat(CX - G * 0.4f), FMath::RoundToFloat(CY - G * 0.5f), FMath::RoundToFloat(G * 0.85f), G, true, C);
			}
			else
			{
				// |<  and  >|
				const float TW = FMath::RoundToFloat(G * 0.7f), Stem = FMath::Max(2.f, U(3.f));
				const float L0 = FMath::RoundToFloat(CX - (TW + Stem + U(1.f)) * 0.5f), T0 = FMath::RoundToFloat(CY - G * 0.5f);
				if (k == 0)
				{
					Fill(L0, T0, Stem, G, C);
					Triangle(L0 + Stem + U(1.f), T0, TW, G, false, C);
				}
				else
				{
					Triangle(L0, T0, TW, G, true, C);
					Fill(L0 + TW + U(1.f), T0, Stem, G, C);
				}
			}
			if (B.bClicked && bEnabled)
			{
				Click();
				if (k == 1) { GM->SetMusicPaused(!bPaused); }
				else { GM->StepMusicSong(k == 0 ? -1 : 1); MusicListFollowed = -1; }
			}
		}
		RY += BH + U(12.f);
		// what follows when it ends: the next song down the list
		TextIn(FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + U(18.f))), FString::Printf(TEXT("When it ends, next: %s"), *AVLGameMode::MusicPickName((Shown + 1) % N)),
			U(14.f), DimInk, AlignCentre);
		RY += U(30.f);
	}

	// ---- every song, its number, title and length; the one playing lit. A click plays it.
	{
		const float HeadH = U(30.f);
		TextIn(FBox2D(FVector2D(LX, RY + U(4.f)), FVector2D(RX, RY + HeadH)), TEXT("SONGS"), U(14.f), Gold, AlignLeft, Bold, U(2.f));
		const float HW = TextSize(TEXT("SONGS"), U(14.f), Bold, U(2.f)).X;
		Fill(LX + HW + U(10.f), RY + HeadH * 0.5f + U(3.f), RX - LX - HW - U(10.f), FMath::Max(1.f, U(1.f)), A(Bronze, 0.8f));
		RY += HeadH + U(4.f);
		const float RowH = U(34.f);
		const float ListBottom = Y + H - U(64.f);
		const int32 Fits = FMath::Max(1, FMath::FloorToInt((ListBottom - RY) / RowH));
		const int32 MaxTop = FMath::Max(0, N - Fits);
		// the list follows the song playing (a new one, or the panel just opened), and the wheel scrolls it
		if (Shown != MusicListFollowed)
		{
			MusicListFollowed = Shown;
			if (Shown < MusicListTop || Shown >= MusicListTop + Fits) { MusicListTop = Shown - Fits / 2; }
		}
		MusicListBox = FBox2D(FVector2D(LX, RY), FVector2D(RX, RY + Fits * RowH));
		if (PCtrl && bMouse && MusicListBox.IsInside(Mouse))
		{
			if (PCtrl->WasInputKeyJustPressed(EKeys::MouseScrollDown)) { ++MusicListTop; }
			if (PCtrl->WasInputKeyJustPressed(EKeys::MouseScrollUp)) { --MusicListTop; }
		}
		MusicListTop = FMath::Clamp(MusicListTop, 0, MaxTop);
		const float ScrollW = MaxTop > 0 ? U(8.f) : 0.f;
		for (int32 r = 0; r < Fits && MusicListTop + r < N; ++r)
		{
			const int32 i = MusicListTop + r;
			const FBox2D Row(FVector2D(LX, RY + r * RowH + U(2.f)), FVector2D(RX - ScrollW, RY + (r + 1) * RowH - U(2.f)));
			const bool bOn = i == Shown;
			const FBtn B = Button(Row, VLId::Music + 10 + i, !bOff);
			if (bOn)
			{
				Fill(Row.Min.X, Row.Min.Y, Row.Max.X - Row.Min.X, Row.Max.Y - Row.Min.Y, A(Gold, 0.24f));
				Outline(Row, GoldBright, FMath::Max(1.f, U(1.5f)));
			}
			else
			{
				Fill(Row.Min.X, Row.Min.Y, Row.Max.X - Row.Min.X, Row.Max.Y - Row.Min.Y, (i & 1) ? FLinearColor(1.f, 1.f, 1.f, 0.03f + 0.05f * B.Hot) : FLinearColor(1.f, 1.f, 1.f, 0.05f * B.Hot));
				if (B.Hot > 0.01f) { Outline(Row, A(Bronze, B.Hot), FMath::Max(1.f, U(1.f))); }
			}
			const FBox2D Num(FVector2D(Row.Min.X + U(8.f), Row.Min.Y), FVector2D(Row.Min.X + U(36.f), Row.Max.Y));
			if (bOn && Playing >= 0 && !bPaused)
			{
				// (the one playing: three small bars moving in place of its number)
				const float T = float(FPlatformTime::Seconds());
				for (int32 b = 0; b < 3; ++b)
				{
					const float BH = FMath::RoundToFloat(U(6.f) + U(8.f) * (0.5f + 0.5f * FMath::Sin(T * (5.f + 1.7f * b) + b * 1.9f)));
					Fill(Num.Min.X + U(2.f) + b * U(6.f), FMath::RoundToFloat((Row.Min.Y + Row.Max.Y) * 0.5f + U(7.f) - BH), U(4.f), BH, GoldBright);
				}
			}
			else
			{
				TextIn(Num, FString::FromInt(i + 1), U(14.f), bOn ? GoldBright : DimInk, AlignLeft, Bold);
			}
			TextIn(FBox2D(FVector2D(Row.Min.X + U(40.f), Row.Min.Y), FVector2D(Row.Max.X - U(64.f), Row.Max.Y)), AVLGameMode::MusicPickName(i), U(16.f),
				bOn ? GoldBright : FMath::Lerp(Parchment, GoldBright, B.Hot), AlignLeft, bOn ? Bold : Regular);
			TextIn(FBox2D(FVector2D(Row.Max.X - U(64.f), Row.Min.Y), FVector2D(Row.Max.X - U(10.f), Row.Max.Y)), SongClock(AVLGameMode::SongLength(i)), U(14.f),
				bOn ? GoldBright : DimInk, AlignRight, Bold);
			if (B.bClicked && !bOff)
			{
				Click();
				GM->SetMusicPick(i);
			}
		}
		if (MaxTop > 0)
		{
			// the scroll bar: where the rows shown are in the list
			const float TrackH = Fits * RowH, ThumbH = FMath::Max(U(24.f), TrackH * Fits / N);
			const float ThumbY = RY + (TrackH - ThumbH) * MusicListTop / MaxTop;
			Fill(RX - U(4.f), RY, U(3.f), TrackH, A(Bronze, 0.5f));
			Fill(RX - U(5.f), ThumbY, U(5.f), ThumbH, Gold);
		}
	}

	// its keys (MenuInput)
	HintRow({ TPair<FString, FString>(TEXT("Space"), TEXT("Play / pause")), TPair<FString, FString>(TEXT("Left / Right"), TEXT("Song")) },
		X + W * 0.5f, Y + H - U(46.f), AlignCentre, 0.9f);
}

void AVLHUD::DrawMapThumb(int32 Map, const FBox2D& Box, float Lit, const FLinearColor& Edge)
{
	const FVector2D Size = Box.GetSize();
	if (Size.X < 2.f || Size.Y < 2.f)
	{
		return;
	}
	Fill(Box.Min.X - 1.f, Box.Min.Y - 1.f, Size.X + 2.f, Size.Y + 2.f, Edge);
	UTexture2D* Thumb = MapThumb(Map);
	if (!Thumb)
	{
		// the neutral plate: the panels' inset with the castle sign, faint
		Fill(Box.Min.X, Box.Min.Y, Size.X, Size.Y, Inset);
		const float S = FMath::RoundToFloat(FMath::Min(Size.X, Size.Y) * 0.46f);
		Icon(EVLIcon::Castle, FMath::RoundToFloat(Box.Min.X + (Size.X - S) * 0.5f), FMath::RoundToFloat(Box.Min.Y + (Size.Y - S) * 0.5f), S, FLinearColor(1.f, 1.f, 1.f, 0.22f));
		return;
	}
	// the whole picture, never cropped (the owner, 2026-12-10, on the pictures cut to 2:1 and 16:9 bands: "I don't like
	// what you did with the map preview"): every box is square now, as the pictures are; one of another shape would show
	// the picture whole in its middle on the inset
	const float TexAspect = Thumb->GetSizeY() > 0 ? float(Thumb->GetSizeX()) / float(Thumb->GetSizeY()) : 1.f;
	FVector2D Min = Box.Min, Draw = Size;
	if (!FMath::IsNearlyEqual(Size.X / Size.Y, TexAspect, 0.01f))
	{
		Fill(Box.Min.X, Box.Min.Y, Size.X, Size.Y, Inset);
		Draw = Size.X / Size.Y > TexAspect ? FVector2D(FMath::RoundToFloat(Size.Y * TexAspect), Size.Y) : FVector2D(Size.X, FMath::RoundToFloat(Size.X / TexAspect));
		Min = FVector2D(FMath::RoundToFloat(Box.Min.X + (Size.X - Draw.X) * 0.5f), FMath::RoundToFloat(Box.Min.Y + (Size.Y - Draw.Y) * 0.5f));
	}
	DrawTexture(Thumb, Min.X, Min.Y, Draw.X, Draw.Y, 0.f, 0.f, 1.f, 1.f, FLinearColor(Lit, Lit, Lit, 1.f), BLEND_Opaque);
}

void AVLHUD::DrawNewGamePanel(float CentreX)
{
	// The maps in three sections, a tab each over the cards (the owner, 2026-12-09: "separate it into the old maps, the
	// new maps, and then previews"): OLD MAPS (the first generation, the Proving Grounds, Haven Sound), NEW MAPS
	// (Lanternwick Vale, "a part of the new maps", and the second generation), PREVIEWS (levels to look at with the free camera, no match: VLPreview.h).
	// VLMaps::SectionOf sorts them; each keeps the table's MenuOrder. A card each: its picture on the left, its name and
	// note beside it, up to four to a row (a short row centred). Under a battle section the DEV MODE switch (any battle
	// map opened as a Test World, both sides maxed out and the dev tools on F10; the owner, 2026-12-05: one switch
	// instead of a Test World card per map; the table's Test entries stay for saves and vl.Map, not shown here) and the
	// difficulties; under PREVIEWS the viewer's keys. The panel's top stays where it is from tab to tab (placed for the
	// tallest one); a tab with fewer rows ends higher.
	TArray<int32> Sections[3];
	for (const int32 i : VLMaps::InMenuOrder())
	{
		if (VLMaps::Get(i).Kind != EVLMapKind::Test)
		{
			Sections[int32(VLMaps::SectionOf(i))].Add(i);
		}
	}
	PickSection = FMath::Clamp(PickSection, 0, 2);
	const TArray<int32>& Order = Sections[PickSection];
	const bool bPreviews = PickSection == int32(EVLMapSection::Previews);
	constexpr int32 Cols = 4;
	int32 MaxRows = 1;
	for (const TArray<int32>& S : Sections)
	{
		MaxRows = FMath::Max(MaxRows, FMath::DivideAndRoundUp(S.Num(), Cols));
	}
	const int32 Rows = FMath::Max(1, FMath::DivideAndRoundUp(Order.Num(), Cols));
	const float CardH = 140.f, CardGap = 12.f, DevH = 56.f, TabH = 48.f, TabGap = 16.f;
	auto GridOf = [&](int32 R) { return R * CardH + (R - 1) * CardGap; };
	// (under the cards: the switch and the three difficulties, or the viewer's keys in as much room)
	const float LowerH = CardGap + DevH + 16.f + 3.f * 86.f;
	auto HeightOf = [&](int32 R) { return 92.f + TabH + TabGap + GridOf(R) + LowerH + 98.f; };
	const FFit Fit(*this, FitScale(1390.f, HeightOf(MaxRows)));
	const float W = U(1390.f), RowH = U(76.f);
	const float H = U(HeightOf(Rows));
	const float X = PanelX(CentreX, W), Y = FMath::RoundToFloat(FMath::Max((View.Y - U(HeightOf(MaxRows))) * 0.5f, U(8.f)));
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	Text(TEXT("NEW GAME"), X + W * 0.5f, Y + U(22.f), U(26.f), GoldBright, AlignCentre, Bold, U(5.f));
	Rule(X + U(40.f), Y + U(66.f), W - U(80.f));
	float RY = Y + U(88.f);
	const float Gap = U(CardGap);
	{
		// the three tabs: the section's name and how many maps it has
		const float TW = FMath::FloorToFloat((W - U(80.f) - 2.f * Gap) / 3.f);
		for (int32 k = 0; k < 3; ++k)
		{
			const float TX = X + U(40.f) + k * (TW + Gap);
			const FBox2D Box(FVector2D(TX, RY), FVector2D(TX + TW, RY + U(TabH)));
			const FBtn B = Button(Box, VLId::Screen + 11 + k);
			const bool bOn = PickSection == k;
			ButtonFrame(Box, B, true, bOn);
			TextIn(Box, FString::Printf(TEXT("%s   %d"), VLMaps::SectionName(EVLMapSection(k)), Sections[k].Num()), U(17.f), bOn ? GoldBright : Parchment, AlignCentre, Bold, U(2.f));
			if (B.bClicked && !bOn)
			{
				Click();
				PickSection = k;
				// (BEGIN opens a map of the tab shown: its first, unless the one picked is in it)
				if (int32(VLMaps::SectionOf(PickMap)) != k && Sections[k].Num() > 0)
				{
					PickMap = Sections[k][0];
				}
			}
		}
		RY += U(TabH + TabGap);
	}
	{
		const float MW = FMath::FloorToFloat((W - U(80.f) - Gap * (Cols - 1)) / Cols), MH = U(CardH);
		auto Card = [&](int32 i, const FBox2D& Box)
		{
			const FVLMap& M = VLMaps::Get(i);
			// (Dev Mode on: the battle maps' cards say so; a sandbox opens as it is)
			const bool bDevCard = bPickDev && M.Kind == EVLMapKind::Battle;
			// the picture: a square inside the card's left end, a button of its own (taken before the card's: a click on
			// it opens the enlarged view and never chooses; the rest of the card chooses, as before). Dimmed a little
			// unless chosen or hovered; none taken: the neutral plate, so the card's text never moves
			const float In = U(7.f), Side = MH - 2.f * In;
			const FBox2D PicBox(FVector2D(Box.Min.X + In, Box.Min.Y + In), FVector2D(Box.Min.X + In + Side, Box.Min.Y + In + Side));
			const FBtn P = MapPicButton(i, PicBox, VLId::MapPic + i);
			const FBtn B = Button(Box, VLId::MapCard + i);
			const bool bChosen = PickMap == i;
			ButtonFrame(Box, B, true, bChosen);
			DrawMapPicture(i, PicBox, P, B.bHover, (bChosen || B.bHover) ? 1.f : 0.82f, bChosen ? GoldBright : FLinearColor(0.f, 0.f, 0.f, 0.6f));
			if (P.bClicked) { Click(); OpenMapView(i, 1); }
			const float TX = Box.Min.X + In + Side + U(14.f);
			const float TW = Box.Max.X - U(12.f) - TX;
			// (a long name drawn smaller to stay inside the card)
			const float NameK = FMath::Clamp(TW / FMath::Max(TextSize(MapName(i), U(18.f), Bold, U(1.f)).X, 1.f), 0.75f, 1.f);
			Text(MapName(i), TX, Box.Min.Y + U(13.f) + FMath::RoundToFloat(U(18.f) * (1.f - NameK) * 0.5f), U(18.f) * NameK, bChosen ? GoldBright : Parchment, AlignLeft, Bold, U(1.f) * NameK);
			if (bChosen) { Icon(EVLIcon::Check, Box.Max.X - U(34.f), Box.Max.Y - U(34.f), U(24.f)); }
			float LY = Box.Min.Y + U(41.f);
			if (M.Kind == EVLMapKind::Sandbox || bDevCard)
			{
				Text(bDevCard ? TEXT("DEV MODE") : TEXT("SANDBOX"), TX, LY, U(12.f), Amber, AlignLeft, Bold, U(2.f));
				LY += U(20.f);
			}
			// the note, wrapped to the card: as many lines as its height takes (a note longer than that ends in "...")
			TArray<FString> Words;
			FString(M.Note).ParseIntoArray(Words, TEXT(" "));
			const float LineH = U(17.f);
			const int32 MaxLines = FMath::Max(1, FMath::FloorToInt((Box.Max.Y - U(6.f) - LY) / LineH));
			TArray<FString> Lines;
			FString Line;
			int32 w = 0;
			for (; w < Words.Num(); ++w)
			{
				const FString Longer = Line.IsEmpty() ? Words[w] : Line + TEXT(" ") + Words[w];
				if (!Line.IsEmpty() && TextSize(Longer, U(14.f)).X > TW)
				{
					if (Lines.Num() + 1 >= MaxLines)
					{
						break;
					}
					Lines.Add(Line);
					Line = Words[w];
				}
				else { Line = Longer; }
			}
			if (w < Words.Num())
			{
				// (cut: the last line ends in an ellipsis, words dropped until it fits)
				while (!Line.IsEmpty() && TextSize(Line + TEXT("..."), U(14.f)).X > TW)
				{
					int32 Space = INDEX_NONE;
					Line = Line.FindLastChar(TEXT(' '), Space) ? Line.Left(Space) : FString();
				}
				Line += TEXT("...");
			}
			Lines.Add(Line);
			for (const FString& L : Lines)
			{
				Text(L, TX, LY, U(14.f), DimInk);
				LY += LineH;
			}
			if (B.bClicked) { Click(); PickMap = i; }
		};
		for (int32 k = 0; k < Order.Num(); ++k)
		{
			// (a row with fewer than four cards stands in the middle)
			const int32 Row = k / Cols, InRow = FMath::Min(Cols, Order.Num() - Row * Cols);
			const float RowInset = (Cols - InRow) * (MW + Gap) * 0.5f;
			const float MX = FMath::RoundToFloat(X + U(40.f) + RowInset + (k % Cols) * (MW + Gap)), MY = RY + Row * (MH + Gap);
			Card(Order[k], FBox2D(FVector2D(MX, MY), FVector2D(MX + MW, MY + MH)));
		}
		RY += U(GridOf(Rows)) + Gap;
	}
	if (bPreviews)
	{
		// the viewer's keys (VLPreview.h), in the room the switch and the difficulties take elsewhere
		const FBox2D Box(FVector2D(X + U(40.f), RY), FVector2D(X + W - U(40.f), RY + U(LowerH - CardGap)));
		RoundBox(Box, U(RadiusButton), Inset, Hairline, FMath::Max(1.f, U(BorderW)));
		Text(TEXT("A preview opens with no battle: look round it with the free camera. Esc: the menu (Back to menu)."), Box.Min.X + U(24.f), Box.Min.Y + U(16.f), U(16.f), Parchment, AlignLeft, Bold);
		// (a key's last word is the cap's bold one: "Drag LMB")
		static const TCHAR* Keys[2][6][2] = {
			{ { TEXT("Drag LMB"), TEXT("Orbit round the point looked at") }, { TEXT("Drag RMB/MMB"), TEXT("Pan") }, { TEXT("Wheel"), TEXT("Zoom (also + and -)") },
			  { TEXT("WASD"), TEXT("Pan (Shift: faster)") }, { TEXT("Q/E"), TEXT("Turn;  Z/X: tilt") }, { TEXT("Space/Ctrl"), TEXT("The point up / down (a cliff's face)") } },
			{ { TEXT("Tab"), TEXT("Free fly: mouse look, WASD, Space / Ctrl up and down, Shift") }, { TEXT("[/]"), TEXT("Field of view") }, { TEXT("R"), TEXT("Back to the showcase view") },
			  { TEXT("T"), TEXT("Time of day") }, { TEXT("H"), TEXT("Show / hide the keys (also F1)") }, { TEXT("Esc"), TEXT("Menu: Back to menu") } } };
		const float ColW = (Box.GetSize().X - U(48.f)) * 0.5f, KY = Box.Min.Y + U(58.f), KStep = U(40.f);
		for (int32 c = 0; c < 2; ++c)
		{
			for (int32 r = 0; r < 6; ++r)
			{
				KeyHint(Keys[c][r][0], Keys[c][r][1], Box.Min.X + U(24.f) + c * ColW, KY + r * KStep);
			}
		}
		RY += U(LowerH);
	}
	else
	{
		{
			// the DEV MODE switch: a full-width row, on (gold, checked) or off; kept in the settings
			const FBox2D Box(FVector2D(X + U(40.f), RY), FVector2D(X + W - U(40.f), RY + U(DevH)));
			const FBtn B = Button(Box, VLId::Screen + 7);
			ButtonFrame(Box, B, true, bPickDev);
			Icon(bPickDev ? EVLIcon::Check : EVLIcon::Hammer, Box.Min.X + U(16.f), Box.Min.Y + U(14.f), U(28.f));
			Text(bPickDev ? TEXT("DEV MODE: ON") : TEXT("DEV MODE: OFF"), Box.Min.X + U(60.f), Box.Min.Y + U(9.f), U(18.f), bPickDev ? GoldBright : Parchment, AlignLeft, Bold, U(2.f));
			Text(bPickDev ? TEXT("Any battle map opens as a test world: both sides maxed out, dev tools on F10. Click to play normally.")
				: TEXT("Click to open any battle map as a test world: both sides maxed out, dev tools on F10."),
				Box.Min.X + U(60.f), Box.Min.Y + U(33.f), U(13.f), DimInk);
			if (B.bClicked) { Click(); bPickDev = !bPickDev; bSettingsDirty = true; }
			RY += U(DevH) + U(16.f);
		}
		for (int32 i = 0; i < 3; ++i, RY += RowH + U(10.f))
		{
			const FBox2D Box(FVector2D(X + U(40.f), RY), FVector2D(X + W - U(40.f), RY + RowH));
			const FBtn B = Button(Box, VLId::Screen + 1 + i);
			const bool bChosen = PickDifficulty == i;
			ButtonFrame(Box, B, true, bChosen);
			static const EVLIcon Icons[3] = { EVLIcon::StanceDefensive, EVLIcon::Swords, EVLIcon::AlertAttack };
			Icon(Icons[i], Box.Min.X + U(18.f), Box.Min.Y + U(18.f), U(40.f));
			Text(DifficultyNames[i], Box.Min.X + U(76.f), Box.Min.Y + U(12.f), U(22.f), bChosen ? GoldBright : Parchment, AlignLeft, Bold);
			Text(DifficultyNotes[i], Box.Min.X + U(76.f), Box.Min.Y + U(43.f), U(15.f), DimInk);
			if (bChosen) { Icon(EVLIcon::Check, Box.Max.X - U(46.f), Box.Min.Y + U(24.f), U(28.f)); }
			if (B.bClicked) { Click(); PickDifficulty = i; }
		}
	}
	const bool bView = VLMaps::IsPreview(PickMap);
	const float BW = (W - U(80.f) - U(14.f)) * 0.5f, BY = Y + H - U(78.f);
	if (MenuButton(FBox2D(FVector2D(X + U(40.f), BY), FVector2D(X + U(40.f) + BW, BY + U(54.f))), VLId::Screen + 5, TEXT("BACK"))) { OpenSub(EVLScreen::None); }
	if (MenuButton(FBox2D(FVector2D(X + W - U(40.f) - BW, BY), FVector2D(X + W - U(40.f), BY + U(54.f))), VLId::Screen + 6, bView ? TEXT("VIEW") : TEXT("BEGIN"), true, true))
	{
		SaveSettings();
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: %s %s%s"), bView ? TEXT("preview of") : TEXT("new game on"), MapName(PickMap),
			bView ? TEXT("") : *FString::Printf(TEXT(", %s%s"), DifficultyNames[PickDifficulty], bPickDev ? TEXT(", dev mode") : TEXT("")));
		OpenMatch(this, PickMap, PickDifficulty, bPickDev);
	}
}

void AVLHUD::DrawConfirmPanel(float CentreX)
{
	static const TCHAR* Titles[3] = { TEXT("RESTART THE MATCH?"), TEXT("QUIT TO THE MAIN MENU?"), TEXT("QUIT THE GAME?") };
	static const TCHAR* Yes[3] = { TEXT("RESTART"), TEXT("QUIT"), TEXT("QUIT") };
	const int32 K = int32(Confirm);
	// is there a match that would be lost? (what was saved stays: Save Game, F5, the autosave)
	const UVLBattle* Battle = UVLBattle::Get(this);
	const bool bInMatch = Base == EVLScreen::Pause && Battle && Battle->IsPlaying();
	const bool bNetMatch = Battle && Battle->IsNetGame();
	// a multiplayer match under way: the host leaving (to the main menu, or quitting the game) ends it for both, and is
	// asked in these words; the joining player's side is kept for them to rejoin. (UI: restyle with the rest)
	const bool bNetLeave = bNetMatch && Battle->IsPlaying() && Confirm != EConfirm::Restart;
	const bool bHostEnds = bNetLeave && Battle->IsNetHost();
	const FString Note = bHostEnds ? FString(TEXT("Leaving will end the match for both players."))
		: bNetLeave ? FString(TEXT("Your side is kept: REJOIN with the same code takes you back to it."))
		: bNetMatch ? FString(TEXT("The match is over."))
		: !bInMatch ? FString(TEXT("Until next time, sovereign."))
		: (Confirm == EConfirm::Restart ? FString(TEXT("The battle starts over.")) : FString(TEXT("What is not saved will be lost.")));

	if (bHostEnds)
	{
		// The host leaving: a warning, not a plain question, in the frame every dialog has (the owner, 2026-11-30: no red
		// outline on the card, no sign). The owner's two sentences stand one under the other (the question large, what
		// it costs in a red band), and the button that ends the match is red; Cancel is the ordinary one.
		const FLinearColor Red = Refuse, RedText(1.f, 0.80f, 0.74f, 1.f);
		const FFit Fit(*this, FitScale(540.f, 290.f));
		const float W = U(540.f), H = U(290.f);
		const float X = PanelX(CentreX, W), Y = FMath::RoundToFloat((View.Y - H) * 0.5f);
		Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
		const float E = FMath::Max(1.f, U(1.f));
		Text(TEXT("Are you sure?"), X + W * 0.5f, Y + U(28.f), U(30.f), GoldBright, AlignCentre, Bold, U(1.5f));
		Rule(X + U(40.f), Y + U(80.f), W - U(80.f));
		const FBox2D Band(FVector2D(X + U(40.f), Y + U(100.f)), FVector2D(X + W - U(40.f), Y + U(100.f) + U(46.f)));
		Fill(Band.Min.X, Band.Min.Y, Band.GetSize().X, Band.GetSize().Y, A(Red, 0.70f));
		Fill(Band.Min.X + E, Band.Min.Y + E, Band.GetSize().X - 2.f * E, Band.GetSize().Y - 2.f * E, FLinearColor(0.150f, 0.030f, 0.026f, 0.97f));
		Fill(Band.Min.X + E, Band.Min.Y + E, U(4.f), Band.GetSize().Y - 2.f * E, Red);
		TextIn(Band, Note, U(18.f), RedText, AlignCentre, Bold);
		Text(TEXT("Enter: leave   ·   Esc: cancel"), X + W * 0.5f, Y + U(162.f), U(14.f), DimInk, AlignCentre);

		const float Gap = U(14.f), BW = (W - U(80.f) - Gap) / 2.f, BY = Y + H - U(88.f);
		auto Btn = [&](int32 i) { const float BX = X + U(40.f) + i * (BW + Gap); return FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + U(54.f))); };
		if (MenuButton(Btn(0), VLId::Screen + 8, TEXT("CANCEL"))) { bConfirm = false; return; }
		{
			// (MenuButton's shape in the refusal red)
			const FBox2D Box = Btn(1);
			const FBtn B = Button(Box, VLId::Screen + 9);
			const float BX = Box.Min.X, TY = Box.Min.Y + (B.bHeld ? U(1.f) : 0.f), BH = Box.Max.Y - Box.Min.Y;
			const float T = FMath::Max(1.f, U(2.f));
			const FLinearColor RedBright(1.f, 0.50f, 0.40f, 1.f);
			Fill(BX, TY, BW, BH, FMath::Lerp(A(Red, 0.80f), RedBright, B.Hot));
			Fill(BX + T, TY + T, BW - 2.f * T, BH - 2.f * T, FMath::Lerp(FLinearColor(0.235f, 0.040f, 0.034f, 0.97f), FLinearColor(0.400f, 0.070f, 0.055f, 0.98f), B.Hot));
			Fill(BX + T, TY + T, BW - 2.f * T, FMath::RoundToFloat(BH * 0.45f), FLinearColor(1.f, 1.f, 1.f, 0.03f + 0.03f * B.Hot));
			Fill(BX + T, TY + T, U(4.f) + U(6.f) * B.Hot, BH - 2.f * T, FMath::Lerp(Red, RedBright, B.Hot));
			TextIn(FBox2D(FVector2D(BX + U(26.f) + U(6.f) * B.Hot, TY), FVector2D(BX + BW - U(12.f), TY + BH)), TEXT("LEAVE"), U(21.f), FMath::Lerp(RedText, FLinearColor::White, B.Hot), AlignLeft, Bold, U(1.f));
			if (B.bClicked) { Click(); DoConfirmed(); }
		}
		return;
	}

	const FFit Fit(*this, FitScale(520.f, 250.f));
	const float W = U(520.f), H = U(250.f);
	const float X = PanelX(CentreX, W), Y = FMath::RoundToFloat((View.Y - H) * 0.5f);
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	Text((bNetMatch && Confirm == EConfirm::MainMenu) ? TEXT("LEAVE THE MATCH?") : Titles[K], X + W * 0.5f, Y + U(30.f), U(23.f), GoldBright, AlignCentre, Bold, U(3.f));
	Rule(X + U(40.f), Y + U(72.f), W - U(80.f));
	if (bNetLeave)
	{
		// (the joining player's side is kept: good news, not a warning; on two lines, the sentence is wider than the panel)
		FString First, Rest;
		if (!Note.Split(TEXT(": "), &First, &Rest)) { First = Note; }
		else { First += TEXT("."); }
		Text(First, X + W * 0.5f, Y + U(86.f), U(17.f), Parchment, AlignCentre, Bold);
		Text(Rest, X + W * 0.5f, Y + U(111.f), U(15.f), A(Parchment, 0.85f), AlignCentre);
		Text(TEXT("Enter: yes   ·   Esc: cancel"), X + W * 0.5f, Y + U(138.f), U(14.f), DimInk, AlignCentre);
	}
	else
	{
		Text(Note, X + W * 0.5f, Y + U(90.f), U(17.f), (bInMatch || bNetMatch) ? Amber : Parchment, AlignCentre);
		Text(TEXT("Enter: yes   ·   Esc: cancel"), X + W * 0.5f, Y + U(116.f), U(14.f), DimInk, AlignCentre);
	}

	const float Gap = U(14.f), BW = (W - U(80.f) - Gap) / 2.f, BY = Y + H - U(84.f);
	auto Btn = [&](int32 i) { const float BX = X + U(40.f) + i * (BW + Gap); return FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + U(54.f))); };
	if (MenuButton(Btn(0), VLId::Screen + 8, TEXT("CANCEL"))) { bConfirm = false; return; }
	if (MenuButton(Btn(1), VLId::Screen + 9, (bNetMatch && Confirm == EConfirm::MainMenu) ? TEXT("LEAVE") : Yes[K])) { DoConfirmed(); }
}

void AVLHUD::TestAskLeave()
{
	SetScreen(EVLScreen::Pause);
	AskConfirm(EConfirm::MainMenu);
	UE_LOG(LogSovereignRealms, Log, TEXT("menu: asked to leave the match"));
}

void AVLHUD::TestConfirm()
{
	if (bConfirm)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("menu: yes to the question"));
		DoConfirmed();
	}
}

// ---------------------------------------------------------------------------- multiplayer (VLNet.h)

void AVLHUD::TypeAddress(APlayerController* PC)
{
	if (!PC || JoinAddress.Len() > 64)
	{
		JoinAddress.LeftInline(64);
	}
	if (!PC || bJoinBoxUp)
	{
		return;     // (the box, a real text field, takes its own keys: SyncJoinBox)
	}
	static const FKey Digits[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	static const FKey Pad[10] = { EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven,
		EKeys::NumPadEight, EKeys::NumPadNine };
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl) || PC->IsInputKeyDown(EKeys::LeftCommand) || PC->IsInputKeyDown(EKeys::RightCommand);
	if (bCtrl && PC->WasInputKeyJustPressed(EKeys::V))
	{
		// pasted: what of it an address can have
		FString Clip;
		FPlatformApplicationMisc::ClipboardPaste(Clip);
		JoinAddress.Reset();
		for (const TCHAR C : Clip.TrimStartAndEnd())
		{
			if (FChar::IsAlnum(C) || C == TEXT('.') || C == TEXT(':') || C == TEXT('-'))
			{
				JoinAddress.AppendChar(FChar::ToUpper(C));
			}
		}
		JoinAddress.LeftInline(64);
		return;
	}
	for (int32 d = 0; d < 10; ++d)
	{
		if ((PC->WasInputKeyJustPressed(Digits[d]) && !bShift) || PC->WasInputKeyJustPressed(Pad[d]))
		{
			JoinAddress.AppendInt(d);
		}
	}
	// (letters: an online match's code, K7QM2X; shown in capitals whatever is typed)
	static const FKey Letters[26] = { EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L, EKeys::M,
		EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z };
	for (int32 c = 0; c < 26; ++c)
	{
		if (PC->WasInputKeyJustPressed(Letters[c]) && !bCtrl && JoinAddress.Len() < 64)
		{
			JoinAddress.AppendChar(TCHAR('A' + c));
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::Period) || PC->WasInputKeyJustPressed(EKeys::Decimal))
	{
		JoinAddress.AppendChar(TEXT('.'));
	}
	if (PC->WasInputKeyJustPressed(EKeys::Semicolon) || PC->WasInputKeyJustPressed(EKeys::Colon))
	{
		JoinAddress.AppendChar(TEXT(':'));      // (before a port, if the host's is not 7777)
	}
	if (PC->WasInputKeyJustPressed(EKeys::BackSpace) && JoinAddress.Len() > 0)
	{
		JoinAddress.LeftChopInline(1);
	}
	if (PC->WasInputKeyJustPressed(EKeys::Delete))
	{
		JoinAddress.Reset();
	}
}

namespace
{
	/** What of a typed or pasted text an address or a code can have, in capitals (K7QM2X, 192.168.1.20:7777). */
	FString CleanJoinAddress(const FString& In)
	{
		FString Out;
		for (const TCHAR C : In.TrimStartAndEnd())
		{
			if (FChar::IsAlnum(C) || C == TEXT('.') || C == TEXT(':') || C == TEXT('-'))
			{
				Out.AppendChar(FChar::ToUpper(C));
			}
		}
		return Out.Left(64);
	}
}

void AVLHUD::SyncJoinBox(const FBox2D& Field, float Pixels)
{
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport || !FSlateApplication::IsInitialized())
	{
		return;
	}
	// the HUD draws in the viewport's pixels; widgets on it are in its DPI-scaled units
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), 0.01f);
	JoinBoxPos = Field.Min / Scale;
	JoinBoxSize = Field.GetSize() / Scale;
	JoinBoxFrame = GFrameCounter;
	const float FontSize = FMath::RoundToFloat(Pixels / Scale);
	if (!JoinBox.IsValid())
	{
		static FEditableTextBoxStyle Style = []
		{
			FEditableTextBoxStyle S = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			S.SetBackgroundImageNormal(FSlateNoResource());     // (the panel draws the field's frame)
			S.SetBackgroundImageHovered(FSlateNoResource());
			S.SetBackgroundImageFocused(FSlateNoResource());
			S.SetBackgroundImageReadOnly(FSlateNoResource());
			S.SetPadding(FMargin(6.f, 4.f));
			S.SetForegroundColor(FSlateColor(VLStyle::Parchment));
			S.SetFocusedForegroundColor(FSlateColor(VLStyle::Parchment));
			return S;
		}();
		TWeakObjectPtr<AVLHUD> Weak(this);
		JoinBoxShown = JoinAddress;
		TSharedRef<SCanvas> Holder = SNew(SCanvas)
			+ SCanvas::Slot()
			.Position(TAttribute<FVector2D>::CreateLambda([Weak]() { return Weak.IsValid() ? Weak->JoinBoxPos : FVector2D::ZeroVector; }))
			.Size(TAttribute<FVector2D>::CreateLambda([Weak]() { return Weak.IsValid() ? Weak->JoinBoxSize : FVector2D::ZeroVector; }))
			// (an SCanvas slot's alignment is where its Position sits on the widget: centre would put the box's middle on the
			// frame's top edge. Top-left at Position, the size of the frame, and the text centred in it by the SBox)
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Top)
			[
				SNew(SBox)
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Fill)
				[
				SAssignNew(JoinBox, SEditableTextBox)
				.Style(&Style)
				.Font(Font(FontSize, Bold))
				.ForegroundColor(FSlateColor(VLStyle::Parchment))
				.HintText(FText::FromString(TEXT("K7QM2X   or   192.168.1.20")))
				.Text(FText::FromString(JoinAddress))
				.ClearKeyboardFocusOnCommit(false)
				.SelectAllTextOnCommit(false)
				.OnTextChanged_Lambda([Weak](const FText& T)
				{
					if (Weak.IsValid())
					{
						Weak->JoinAddress = CleanJoinAddress(T.ToString());
						Weak->JoinBoxShown = Weak->JoinAddress;
					}
				})
				.OnTextCommitted_Lambda([Weak](const FText& T, ETextCommit::Type How)
				{
					if (How != ETextCommit::OnEnter || !Weak.IsValid())
					{
						return;
					}
					AVLHUD* HUD = Weak.Get();
					HUD->JoinAddress = CleanJoinAddress(T.ToString());
					HUD->JoinBoxShown = HUD->JoinAddress;
					// Enter in the box: join (as the Enter key of the menus, VLHUD.cpp MenuInput, when the box is not focused)
					const UVLOnline* Online = UVLOnline::Get(HUD);
					if (const UVLNetSession* Session = UVLNetSession::Get(HUD); Session && !Session->IsJoining() && !(Online && Online->IsBusy()) && !HUD->JoinAddress.IsEmpty())
					{
						HUD->Click();
						HUD->JoinTyped();
					}
				})
				]
			];
		Holder->SetVisibility(EVisibility::Collapsed);
		JoinBoxHolder = Holder;
		JoinBoxFontSize = FontSize;
		Viewport->AddViewportWidgetContent(Holder, 50);
	}
	if (JoinBoxFontSize != FontSize)
	{
		JoinBoxFontSize = FontSize;
		JoinBox->SetFont(Font(FontSize, Bold));
	}
	if (JoinAddress != JoinBoxShown)
	{
		// changed from elsewhere (the address of last time, loaded): into the box
		JoinBoxShown = JoinAddress;
		JoinBox->SetText(FText::FromString(JoinAddress));
	}
	if (!bJoinBoxUp)
	{
		// the panel comes up: the box shows, and has the keys at once (as the old box did), its caret after the text
		bJoinBoxUp = true;
		JoinBoxHolder->SetVisibility(EVisibility::SelfHitTestInvisible);
		FSlateApplication::Get().SetAllUserFocus(JoinBox, EFocusCause::SetDirectly);
	}
}

void AVLHUD::HideJoinBox(bool bRemove)
{
	if (!JoinBoxHolder.IsValid())
	{
		return;
	}
	if (bJoinBoxUp)
	{
		bJoinBoxUp = false;
		if (FSlateApplication::IsInitialized() && JoinBox.IsValid() && JoinBox->HasAnyUserFocusOrFocusedDescendants())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
		JoinBoxHolder->SetVisibility(EVisibility::Collapsed);
	}
	if (bRemove)
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(JoinBoxHolder.ToSharedRef());
		}
		JoinBoxHolder.Reset();
		JoinBox.Reset();
	}
}

void AVLHUD::JoinTyped()
{
	UVLNetSession* Session = UVLNetSession::Get(this);
	UVLOnline* Online = UVLOnline::Get(this);
	if (!Session || JoinAddress.IsEmpty())
	{
		return;
	}
	if (GConfig)
	{
		GConfig->SetString(TEXT("SovereignRealms.Multiplayer"), TEXT("LastAddress"), *JoinAddress, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	// (dots or a colon: an address on this network; otherwise a code)
	const bool bAddress = JoinAddress.Contains(TEXT(".")) || JoinAddress.Contains(TEXT(":"));
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: multiplayer: join %s %s"), bAddress ? TEXT("address") : TEXT("code"), *JoinAddress);
	if (bAddress || !Online)
	{
		if (Online) { Online->ClearError(); }
		Session->Join(this, JoinAddress);
	}
	else
	{
		Session->SetNote(FString());
		Online->Join(this, JoinAddress);
	}
}

void AVLHUD::DrawMultiplayerPanel(float CentreX)
{
	UVLNetSession* Session = UVLNetSession::Get(this);
	if (!bAddressLoaded)
	{
		// the address joined last time is there again
		bAddressLoaded = true;
		if (GConfig)
		{
			GConfig->GetString(TEXT("SovereignRealms.Multiplayer"), TEXT("LastAddress"), JoinAddress, GGameUserSettingsIni);
			GConfig->GetInt(TEXT("SovereignRealms.Multiplayer"), TEXT("HostMap"), HostMap, GGameUserSettingsIni);
		}
		if (HostMap < 0 || HostMap >= NumMaps() || VLMaps::Get(HostMap).Kind != EVLMapKind::Battle)
		{
			HostMap = 5;        // (Twinhold Isle)
		}
	}
	// (the battle maps: the panel is as tall as their list needs. It was sized for one row of cards, and with two the note
	// under the Join field ran into the version line and the Back button. 2026-12-10, the second try: a list of the maps,
	// two to a row, each with its picture small, and the chosen map's picture whole and large beside it; the first try,
	// cards with their pictures cut to a 2:1 band, hid half of every map and made the panel too tall)
	TArray<int32> HostMaps = VLMaps::InMenuOrder();
	HostMaps.RemoveAll([](int32 i) { return VLMaps::Get(i).Kind != EVLMapKind::Battle; });
	constexpr float HostRowH = 42.f, HostRowGap = 8.f;
	const int32 HostRows = FMath::Max(1, FMath::DivideAndRoundUp(HostMaps.Num(), 2));
	const float HostGridH = FMath::Max(HostRows * HostRowH + (HostRows - 1) * HostRowGap, 200.f);
	const float DesignH = 610.f + (HostGridH - 52.f);
	const FFit Fit(*this, FitScale(820.f, DesignH));
	const float W = U(820.f), H = U(DesignH);
	const float X = PanelX(CentreX, W), Y = FMath::RoundToFloat(FMath::Max((View.Y - H) * 0.5f, U(8.f)));
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	Text(TEXT("MULTIPLAYER"), X + W * 0.5f, Y + U(22.f), U(26.f), GoldBright, AlignCentre, Bold, U(5.f));
	Rule(X + U(40.f), Y + U(66.f), W - U(80.f));
	const float L = X + U(40.f), R = X + W - U(40.f);
	float RY = Y + U(84.f);
	UVLOnline* Online = UVLOnline::Get(this);
	const bool bTestJoin = TestJoinMap != INDEX_NONE;       // (vl.MapPic joincard: as if a code had found that map)
	if ((Session && Session->IsJoining()) || (Online && Online->IsBusy()) || bTestJoin)
	{
		// trying to reach a host, or Epic Online Services (signing in, opening the match, finding the code): nothing
		// else to do but wait, or give up
		const bool bOnlineStep = !bTestJoin && Online && Online->IsBusy();
		const bool bByCode = bTestJoin || (!bOnlineStep && Session && Session->GetLastAddress().StartsWith(TEXT("the match")));
		Text(bOnlineStep ? Online->Status() : FString::Printf(TEXT("Connecting to %s ..."), bTestJoin ? TEXT("the match K7QM2X") : *Session->GetLastAddress()), X + W * 0.5f, RY + U(120.f), U(22.f), Parchment, AlignCentre, Bold);
		Text(bOnlineStep || bByCode ? FString(TEXT("Epic Online Services connects the two games over the internet: no router set-up."))
			: FString(TEXT("The host must have its match open (Multiplayer > Host) on the same network.")), X + W * 0.5f, RY + U(160.f), U(15.f), DimInk, AlignCentre);
		// the match found by its code: the host's map (its lobby advertises the key, UVLOnline::GetJoinMap): a card with
		// its picture whole on the left (a click: the enlarged view) and its name and note beside it
		const int32 JoinMap = bTestJoin ? TestJoinMap : (bByCode && Online ? Online->GetJoinMap() : INDEX_NONE);
		if (JoinMap != INDEX_NONE)
		{
			const float CW = U(600.f), CH = U(206.f), CX = FMath::RoundToFloat(X + (W - CW) * 0.5f), CY = RY + U(204.f);
			const FBox2D Card(FVector2D(CX, CY), FVector2D(CX + CW, CY + CH));
			const float In = U(8.f), Side = CH - 2.f * In;
			const FBox2D PicBox(Card.Min + FVector2D(In, In), Card.Min + FVector2D(In + Side, In + Side));
			const FBtn P = MapPicButton(JoinMap, PicBox, VLId::MapPic + 301);
			RoundBox(Card, U(RadiusButton), ButtonFill, Hairline, FMath::Max(1.f, U(BorderW)));
			DrawMapPicture(JoinMap, PicBox, P, true, 1.f, GoldBright);
			const float TX = PicBox.Max.X + U(20.f), TW = Card.Max.X - U(18.f) - TX;
			Text(TEXT("THE HOST'S MAP"), TX, CY + U(18.f), U(13.f), Gold, AlignLeft, Bold, U(2.f));
			Text(MapName(JoinMap), TX, CY + U(40.f), U(24.f), GoldBright, AlignLeft, Bold, U(1.f));
			WrapText(VLMaps::Get(JoinMap).Note, TX, CY + U(80.f), TW, U(15.f), DimInk, U(20.f));
			Text(TEXT("Click the picture to see the whole map larger."), TX, Card.Max.Y - U(30.f), U(13.f), A(DimInk, 0.8f));
			if (P.bClicked) { Click(); OpenMapView(JoinMap); }
		}
		if (MenuButton(FBox2D(FVector2D(X + W * 0.5f - U(150.f), Y + H - U(78.f)), FVector2D(X + W * 0.5f + U(150.f), Y + H - U(24.f))), VLId::Screen + 20, TEXT("CANCEL")))
		{
			if (bTestJoin)
			{
				TestJoinMap = INDEX_NONE;
			}
			else if (bOnlineStep)
			{
				Online->Cancel();
			}
			else
			{
				Session->Leave(this);
			}
		}
		return;
	}

	// ---- host: a battle map; online (a code) or on this network (this machine's address)
	Text(TEXT("HOST A MATCH"), L, RY, U(18.f), Gold, AlignLeft, Bold, U(2.f));
	Text(TEXT("Two players, head to head. You are green; the player who joins is red."), L, RY + U(26.f), U(14.f), DimInk);
	RY += U(54.f);
	{
		// the battle maps (the table's Battle kind, in New Game's order) as a list, two to a row: each row its map's
		// picture small at its left and its name; a click on the row chooses the map. Beside the list the chosen map's
		// picture, whole and as tall as the list: a click on it (or on a row's small picture) opens the enlarged view
		// with CHOOSE THIS MAP, so the map is seen before it is hosted
		const TArray<int32>& Maps = HostMaps;
		const float GridH = U(HostGridH), Side = GridH, Gap = U(HostRowGap), ColGap = U(10.f);
		const float ListW = R - L - Side - U(16.f);
		const float RowW = FMath::FloorToFloat((ListW - ColGap) * 0.5f), RowH = U(HostRowH);
		for (int32 k = 0; k < Maps.Num(); ++k)
		{
			const float MX = L + (k % 2) * (RowW + ColGap), MY = RY + (k / 2) * (RowH + Gap);
			const FBox2D Box(FVector2D(MX, MY), FVector2D(MX + RowW, MY + RowH));
			const float In = U(4.f), PicS = RowH - 2.f * In;
			const FBox2D PicBox(FVector2D(MX + In, MY + In), FVector2D(MX + In + PicS, MY + In + PicS));
			const FBtn P = MapPicButton(Maps[k], PicBox, VLId::MapPic + 100 + Maps[k]);
			const FBtn B = Button(Box, VLId::HostMap + Maps[k]);
			const bool bChosen = HostMap == Maps[k];
			ButtonFrame(Box, B, true, bChosen);
			DrawMapThumb(Maps[k], PicBox, (bChosen || B.bHover) ? 1.f : 0.82f, P.bHover ? GoldBright : FLinearColor(0.f, 0.f, 0.f, 0.6f));
			// (a long name drawn smaller to stay inside the row)
			const FBox2D NameBox(FVector2D(PicBox.Max.X + U(10.f), MY), FVector2D(Box.Max.X - U(bChosen ? 32.f : 8.f), MY + RowH));
			const float NameK = FMath::Clamp(NameBox.GetSize().X / FMath::Max(TextSize(MapName(Maps[k]), U(16.f), Bold).X, 1.f), 0.75f, 1.f);
			TextIn(NameBox, MapName(Maps[k]), U(16.f) * NameK, bChosen ? GoldBright : Parchment, AlignLeft, Bold);
			if (bChosen) { Icon(EVLIcon::Check, Box.Max.X - U(28.f), MY + (RowH - U(20.f)) * 0.5f, U(20.f)); }
			if (P.bClicked) { Click(); OpenMapView(Maps[k], 2); }
			else if (B.bClicked) { Click(); HostMap = Maps[k]; }
		}
		// the chosen map, large
		const FBox2D Big(FVector2D(R - Side, RY), FVector2D(R, RY + Side));
		const FBtn P = MapPicButton(HostMap, Big, VLId::MapPic + 199);
		DrawMapPicture(HostMap, Big, P, true, 1.f, Hairline);     // (its enlarge sign always shown, faint)
		if (P.bClicked) { Click(); OpenMapView(HostMap, 2); }
		RY += GridH + U(12.f);
	}
	{
		auto RememberMap = [this]()
		{
			if (GConfig)
			{
				GConfig->SetInt(TEXT("SovereignRealms.Multiplayer"), TEXT("HostMap"), HostMap, GGameUserSettingsIni);
				GConfig->Flush(false, GGameUserSettingsIni);
			}
		};
		const float Gap = U(14.f), BW = FMath::FloorToFloat((W - U(80.f) - Gap) / 2.f);
		const bool bOnlineReady = Online && UVLOnline::IsConfigured();
		if (MenuButton(FBox2D(FVector2D(L, RY), FVector2D(L + BW, RY + U(52.f))), VLId::Screen + 28, TEXT("HOST ONLINE"), bOnlineReady, true))
		{
			RememberMap();
			UE_LOG(LogSovereignRealms, Log, TEXT("hud: multiplayer: host online %s"), MapName(HostMap));
			if (Session) { Session->SetNote(FString()); }
			Online->Host(this, HostMap);
			return;
		}
		if (MenuButton(FBox2D(FVector2D(L + BW + Gap, RY), FVector2D(R, RY + U(52.f))), VLId::Screen + 25, TEXT("HOST ON THIS NETWORK"), Session != nullptr, true))
		{
			RememberMap();
			UE_LOG(LogSovereignRealms, Log, TEXT("hud: multiplayer: host %s"), MapName(HostMap));
			if (Online) { Online->ClearError(); }
			Session->Host(this, HostMap);
			return;
		}
		RY += U(60.f);
		Text(bOnlineReady ? FString(TEXT("Online: anywhere. Your screen shows a code; they type it under Join."))
			: FString(TEXT("Online: not set up in this build (no Epic Online Services keys).")), L, RY, U(13.f), bOnlineReady ? DimInk : Amber);
		const FString Mine = VLNet::LocalAddresses();
		Text(Mine.IsEmpty() ? FString(TEXT("This network: this computer has no network address. Is it connected?"))
			: FString::Printf(TEXT("This network: they type  %s  (port %d; allow the game through the firewall when asked)"), *Mine, VLNet::DefaultPort),
			L, RY + U(20.f), U(13.f), Mine.IsEmpty() ? Amber : DimInk);
		RY += U(50.f);
	}
	Rule(L, RY, W - U(80.f));
	RY += U(22.f);

	// ---- join: the host's code (online) or address (this network), typed
	Text(TEXT("JOIN A MATCH"), L, RY, U(18.f), Gold, AlignLeft, Bold, U(2.f));
	Text(TEXT("Type the code (online) or the address (same network) the host's screen shows; Ctrl + V pastes."), L, RY + U(26.f), U(14.f), DimInk);
	RY += U(56.f);
	{
		const FBox2D Field(FVector2D(L, RY), FVector2D(R - U(236.f), RY + U(52.f)));
		Fill(Field.Min.X, Field.Min.Y, Field.GetSize().X, Field.GetSize().Y, Inset);
		Outline(Field, Bronze, FMath::Max(1.f, U(2.f)));
		// the typing itself: a real text field over this frame (SyncJoinBox); without one (no game viewport), the text drawn
		if (!bConfirm && !IsMapViewOpen() && UVLGraphics::DisplayConfirmSeconds() <= 0.f && GetWorld() && GetWorld()->GetGameViewport())
		{
			SyncJoinBox(FBox2D(Field.Min + FVector2D(U(10.f), U(4.f)), Field.Max - FVector2D(U(6.f), U(4.f))), U(22.f));
		}
		else
		{
			const FString Shown = JoinAddress.IsEmpty() ? FString(TEXT("K7QM2X   or   192.168.1.20")) : JoinAddress;
			Text(Shown, Field.Min.X + U(16.f), Field.Min.Y + U(12.f), U(22.f), JoinAddress.IsEmpty() ? A(DimInk, 0.6f) : Parchment, AlignLeft, Bold);
		}
		// (the match this game's connection dropped from, in the field: going back into it)
		const bool bRejoin = Session && !Session->GetRejoin().IsEmpty() && JoinAddress.TrimStartAndEnd().Equals(Session->GetRejoin(), ESearchCase::IgnoreCase);
		if (MenuButton(FBox2D(FVector2D(R - U(220.f), RY), FVector2D(R, RY + U(52.f))), VLId::Screen + 26, bRejoin ? TEXT("REJOIN") : TEXT("JOIN"), Session != nullptr && !JoinAddress.IsEmpty(), true))
		{
			JoinTyped();
			return;
		}
		RY += U(66.f);
	}
	const bool bOnlineError = Online && !Online->GetError().IsEmpty();
	const FString Why = bOnlineError ? Online->GetError() : (Session ? Session->GetNote() : FString());
	// a match this game left (or dropped out of), still under way: not an error, a way back. The session's note for it
	// ("You left the match: REJOIN takes you back to your side") stands in a gold-edged box under the field, the button's
	// name picked out; anything else (the last try: why it did not work) stays a plain amber line
	FString Before, After;
	const bool bWayBack = !bOnlineError && Session && !Session->GetRejoin().IsEmpty()
		&& (Why.IsEmpty() ? FString(TEXT("You left a match under way: REJOIN takes you back to your side")) : Why).Split(TEXT("REJOIN"), &Before, &After, ESearchCase::CaseSensitive);
	if (bWayBack)
	{
		const FBox2D Box(FVector2D(L, RY - U(4.f)), FVector2D(R, RY - U(4.f) + U(38.f)));
		const float E = FMath::Max(1.f, U(1.f));
		Fill(Box.Min.X, Box.Min.Y, Box.GetSize().X, Box.GetSize().Y, A(Gold, 0.55f));
		Fill(Box.Min.X + E, Box.Min.Y + E, Box.GetSize().X - 2.f * E, Box.GetSize().Y - 2.f * E, FLinearColor(0.085f, 0.068f, 0.030f, 0.96f));
		Fill(Box.Min.X + E, Box.Min.Y + E, U(4.f), Box.GetSize().Y - 2.f * E, GoldBright);
		Icon(EVLIcon::AlertInfo, Box.Min.X + U(14.f), FMath::RoundToFloat((Box.Min.Y + Box.Max.Y - U(22.f)) * 0.5f), U(22.f));
		float TX = Box.Min.X + U(46.f);
		TX += TextIn(FBox2D(FVector2D(TX, Box.Min.Y), Box.Max), Before, U(16.f), Parchment, AlignLeft, Bold);
		TX += TextIn(FBox2D(FVector2D(TX, Box.Min.Y), Box.Max), TEXT("REJOIN"), U(16.f), GoldBright, AlignLeft, Bold, U(1.f));
		TextIn(FBox2D(FVector2D(TX, Box.Min.Y), Box.Max), After, U(16.f), Parchment, AlignLeft, Bold);
	}
	else if (!Why.IsEmpty())
	{
		Text(Why, L, RY, U(16.f), Amber, AlignLeft, Bold);
	}
	Text(FString::Printf(TEXT("This game: version %s. Both players need the same build."), *VLNet::Version()), L, Y + H - U(110.f), U(13.f), DimInk);
	if (MenuButton(FBox2D(FVector2D(L, Y + H - U(78.f)), FVector2D(L + U(220.f), Y + H - U(24.f))), VLId::Screen + 27, TEXT("BACK"))) { OpenSub(EVLScreen::None); }
}

void AVLHUD::DrawNetStatus()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawNetStatus);
	// a multiplayer match that has not begun: who is waited for (the host: with the address the other player types)
	const UVLBattle* Battle = UVLBattle::Get(this);
	const AVLGameMode* GM = AVLGameMode::Local(this);
	// the joining game, its match paused by the host: the pause screen (the menu, titled "Host paused the game": Settings,
	// Leave, Quit ...) comes up as the pause begins and goes as it ends; put away meanwhile, a banner says so
	const bool bHostPaused = Battle && Battle->IsPlaying() && VLNet::IsPausedByHost(this);
	if (bHostPaused != bHostPauseShown)
	{
		bHostPauseShown = bHostPaused;
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: %s"), bHostPaused ? TEXT("Host paused the game (the pause screen is up)") : TEXT("the host resumed the game"));
		if (bHostPaused && Base == EVLScreen::None)
		{
			SetScreen(EVLScreen::Pause);
			bHostPauseOpened = true;
		}
		else if (!bHostPaused)
		{
			if (bHostPauseOpened && Base == EVLScreen::Pause && Sub == EVLScreen::None && !bConfirm)
			{
				SetScreen(EVLScreen::None);
			}
			bHostPauseOpened = false;
		}
	}
	const bool bHostOwnPause = Battle && Battle->IsNetHost() && Battle->IsPlaying() && GetWorld() && GetWorld()->IsPaused();
	// The match's banners (paused; the other player away), with the menu closed: a card of the HUD's own kind (the plain
	// panel of the hero box, not a menu's ornate frame), as wide as its words, an accent bar and a sign at its left like
	// an alert's. It sits under the top bar and slides down out of the way of the alerts while more than one is up.
	auto Banner = [this, Battle](EVLIcon Which, const FLinearColor& Accent, const FLinearColor& TitleColor, const FString& Title, float TitleSpacing,
		const FString& Line, const FString& Lit, const FString& LineEnd, const FString& Small, bool bPulse)
	{
		const FFit Fit(*this, FitScale(700.f, 110.f));
		const float TP = U(19.f), LP = U(15.f), SP = U(13.f), IS = U(34.f);
		const float LineW = float(TextSize(Line, LP).X + TextSize(Lit, LP, Bold).X + TextSize(LineEnd, LP).X);
		const float TextW = FMath::Max3(float(TextSize(Title, TP, Bold, U(TitleSpacing)).X), LineW, float(TextSize(Small, SP).X));
		const float PadL = U(18.f), IconGap = U(14.f), PadR = U(22.f);
		const float W = FMath::RoundToFloat(PadL + IS + IconGap + TextW + PadR), H = U(Line.IsEmpty() ? 62.f : 84.f);
		float AlertsBottom = U(10.f + 54.f + 8.f);
		for (const FVLAlert& Alert : Battle->GetAlerts())
		{
			const float Age = float(Now - Alert.Time);
			AlertsBottom += FMath::Clamp(Age / 0.15f, 0.f, 1.f) * FMath::Clamp(6.f - Age, 0.f, 1.f) * (FMath::RoundToFloat(U(17.f) * 1.95f) + U(6.f));
		}
		const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat(FMath::Max(View.Y * 0.12f, AlertsBottom + U(4.f)));
		const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
		Panel(Box);
		const float E = FMath::Max(1.f, U(2.f));
		Fill(X + E, Y + E, U(4.f), H - 2.f * E, Accent);
		Icon(Which, X + PadL, FMath::RoundToFloat(Y + (H - IS) * 0.5f), IS, FLinearColor(1.f, 1.f, 1.f, bPulse ? 0.78f + 0.22f * FMath::Sin(float(Now) * 3.f) : 1.f));
		const float TX = X + PadL + IS + IconGap;
		float TY = Y + U(11.f);
		Text(Title, TX, TY, TP, TitleColor, AlignLeft, Bold, U(TitleSpacing));
		TY += U(27.f);
		if (!Line.IsEmpty())
		{
			float LX = TX;
			LX += Text(Line, LX, TY, LP, Parchment);
			LX += Text(Lit, LX, TY, LP, GoldBright, AlignLeft, Bold);
			Text(LineEnd, LX, TY, LP, Parchment);
			TY += U(22.f);
		}
		Text(Small, TX, TY, SP, DimInk);
	};
	if ((bHostPaused || bHostOwnPause) && Base == EVLScreen::None)
	{
		// (the joining game: the owner's words, as written; the host's own: its name for it)
		if (bHostPaused)
		{
			Banner(EVLIcon::Pause, Amber, GoldBright, TEXT("Host paused the game"), 0.5f, FString(), FString(), FString(), TEXT("The match goes on when the host resumes it  ·  Esc: menu"), true);
		}
		else
		{
			Banner(EVLIcon::Pause, Amber, GoldBright, TEXT("THE MATCH IS PAUSED"), 2.f, FString(), FString(), FString(), TEXT("For both players  ·  Esc: menu (Resume the match)"), true);
		}
		return;
	}
	if (Battle && GM && Battle->IsNetHost() && Battle->IsPlaying() && GM->IsRejoinPending() && Base == EVLScreen::None)
	{
		// the host, the other player has left (on purpose, or their connection dropped): how they come back (the code or
		// address picked out in gold). Their side is kept until the match ends.
		const FString Hint = GM->RejoinHint();
		FString Lead = Hint, Value;
		for (const TCHAR* Prefix : { TEXT("the code "), TEXT("the address ") })
		{
			if (Hint.StartsWith(Prefix))
			{
				Lead = Prefix;
				Value = Hint.RightChop(FCString::Strlen(Prefix));
			}
		}
		Banner(EVLIcon::AlertInfo, Amber, Amber, GM->DidRemoteLeaveOnPurpose() ? TEXT("THE OTHER PLAYER HAS LEFT THE MATCH") : TEXT("THE OTHER PLAYER HAS DISCONNECTED"), 2.f,
			FString::Printf(TEXT("They can rejoin with %s"), *Lead), Value, TEXT("  (Multiplayer > Join)"),
			TEXT("Their side stands as it is until they come back  ·  The match goes on  ·  Esc: menu (pause it there)"), false);
		return;
	}
	if (!Battle || !GM || !Battle->IsNetGame() || Battle->GetState() != EVLMatch::Idle || Base != EVLScreen::None)
	{
		return;
	}
	// (2026-12-10) the match's map: its picture whole (square, DrawMapThumb) at the panel's left with its name under it,
	// a click on it the enlarged view; the words centred in the rest
	const FFit Fit(*this, FitScale(900.f, 176.f));
	const float W = U(900.f), H = U(158.f);
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat(View.Y * 0.16f);
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	Panel(Box, true);
	const float PicS = U(108.f);
	{
		const int32 Here = GetWorld() ? VLMaps::Find(GetWorld()->GetMapName()) : INDEX_NONE;
		const FBox2D Pic(FVector2D(X + U(16.f), Y + U(12.f)), FVector2D(X + U(16.f) + PicS, Y + U(12.f) + PicS));
		Block(Pic);         // (a press on it is the interface's, not the world's)
		const FBtn P = MapPicButton(Here, Pic, VLId::MapPic + 300);
		DrawMapPicture(Here, Pic, P, true, 1.f, A(Gold, 0.8f));
		if (P.bClicked) { Click(); OpenMapView(Here); }
		if (Here != INDEX_NONE)
		{
			TextIn(FBox2D(FVector2D(Pic.Min.X - U(8.f), Pic.Max.Y + U(4.f)), FVector2D(Pic.Max.X + U(8.f), Pic.Max.Y + U(24.f))), FString(MapName(Here)).ToUpper(), U(12.f), Gold, AlignCentre, Bold, U(1.f));
		}
	}
	const float WordsL = X + U(16.f) + PicS + U(20.f);
	const float CX = (WordsL + X + W - U(18.f)) * 0.5f;
	if (Battle->IsNetHost())
	{
		const FString Mine = VLNet::LocalAddresses();
		const UVLOnline* Online = UVLOnline::Get(this);
		const FString Code = Online ? Online->GetCode() : FString();
		Text(TEXT("WAITING FOR THE OTHER PLAYER"), CX, Y + U(28.f), U(24.f), GoldBright, AlignCentre, Bold, U(3.f));
		if (!Code.IsEmpty())
		{
			Text(FString::Printf(TEXT("They choose Multiplayer > Join and type the code:  %s"), *Code), CX, Y + U(68.f), U(18.f), Parchment, AlignCentre, Bold);
		}
		else
		{
			Text(Mine.IsEmpty() ? FString(TEXT("This computer has no network address: is it connected?"))
				: FString::Printf(TEXT("They choose Multiplayer > Join and type:  %s"), *Mine), CX, Y + U(68.f), U(18.f), Parchment, AlignCentre, Bold);
		}
		Text(TEXT("The match starts when they are in.  Esc: menu (Leave the match)"), CX, Y + U(102.f), U(14.f), DimInk, AlignCentre);
	}
	else
	{
		Text(TEXT("JOINED"), CX, Y + U(28.f), U(24.f), GoldBright, AlignCentre, Bold, U(3.f));
		Text(TEXT("Waiting for the host to start the match ..."), CX, Y + U(68.f), U(18.f), Parchment, AlignCentre, Bold);
		Text(TEXT("You are the red kingdom."), CX, Y + U(102.f), U(14.f), DimInk, AlignCentre);
	}
}

void AVLHUD::DrawDisplayConfirm()
{
	// An exclusive full screen mode was set (Settings > Display mode / Resolution). The display may be showing nothing
	// of it, so the game goes back to the mode before unless the player says, within the countdown, that it is fine.
	const float Left = UVLGraphics::DisplayConfirmSeconds();
	const FIntPoint Res = UVLGraphics::GetResolution();
	DimScreen(0.5f);
	const FFit Fit(*this, FitScale(520.f, 250.f));
	const float W = U(520.f), H = U(250.f);
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat((View.Y - H) * 0.5f);
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	Block(Box);
	Panel(Box, true);
	Text(TEXT("KEEP THIS DISPLAY MODE?"), X + W * 0.5f, Y + U(30.f), U(23.f), GoldBright, AlignCentre, Bold, U(3.f));
	Rule(X + U(40.f), Y + U(72.f), W - U(80.f));
	Text(FString::Printf(TEXT("%s, %d x %d. Going back in %d s."), UVLGraphics::DisplayModeName(UVLGraphics::GetDisplayMode()), Res.X, Res.Y, FMath::CeilToInt(Left)),
		X + W * 0.5f, Y + U(90.f), U(17.f), Amber, AlignCentre);
	Text(TEXT("Enter: keep   ·   Esc: go back"), X + W * 0.5f, Y + U(116.f), U(14.f), DimInk, AlignCentre);
	const float Gap = U(14.f), BW = (W - U(80.f) - Gap) / 2.f, BY = Y + H - U(84.f);
	auto Btn = [&](int32 i) { const float BX = X + U(40.f) + i * (BW + Gap); return FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + U(54.f))); };
	if (MenuButton(Btn(0), VLId::Screen + 30, TEXT("GO BACK"))) { UVLGraphics::RevertDisplay(); }
	if (MenuButton(Btn(1), VLId::Screen + 31, TEXT("KEEP"))) { UVLGraphics::ConfirmDisplay(); }
}
