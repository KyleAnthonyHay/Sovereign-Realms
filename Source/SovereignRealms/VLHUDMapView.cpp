// The maps' pictures made larger (the owner, 2026-12-10: "we should have been able to click the map, and it would get
// bigger so we can see things more clearly"):
//
//   - the menus' map pictures (New Game's cards, the multiplayer host's list and its chosen map, the code join's card,
//     the Load / Save Game rows, the waiting banner) are each a button of their own: a click opens the ENLARGED VIEW,
//     the picture whole at up to 80% of the view's height with the map's name, section, size, players and note
//     (DrawMapView). A press on a picture is taken before the card's own button, so it never also chooses a map, loads a
//     save or starts a match; the rest of the card does what it always did. Esc, Enter, a click outside, the close
//     button or CLOSE put it away; CHOOSE THIS MAP (New Game, the host) picks the map without starting anything.
//   - the in-game minimap ENLARGED (DrawBigMap): H, or the chip at the minimap's top right corner. The same live map
//     (DrawMinimap with bBig: the capture, the fog, the units, buildings, patrols, pings and the view box, nothing
//     captured or gathered again) at about 3/4 of the view's height. LMB looks there and puts it away, RMB sends the
//     selection there; H, Esc, a click outside or its close button put it away. The small minimap keeps its own clicks
//     (LMB look, drag, RMB send): the enlarge chip sits on its corner, a button of its own.

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLMaps.h"
#include "VLBattle.h"
#include "VLKing.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"

using namespace VLStyle;

// ------------------------------------------------------------------------------------------------ the pictures

UTexture2D* AVLHUD::MapThumb(int32 Map)
{
	if (!MapThumbs.IsValidIndex(Map))
	{
		return nullptr;
	}
	if (UTexture2D* Thumb = MapThumbs[Map].Get())
	{
		return Thumb;
	}
	// (the menu came before the background load had brought it: the title screen is up from the first frame, while the
	// level's own loading fills the queue. Loaded here and now, once: a card never shows the plate for a picture the game
	// has. A load already under way for it is finished by this, not started twice.)
	if (MapThumbTried.IsValidIndex(Map) && !MapThumbTried[Map])
	{
		MapThumbTried[Map] = true;
		const FString Path = VLMaps::ThumbObjectPath(Map);
		if (FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)))
		{
			MapThumbs[Map] = LoadObject<UTexture2D>(nullptr, *Path);
			UE_LOG(LogSovereignRealms, Log, TEXT("hud: map picture %s loaded at once (a menu was drawn before the background load had it)"), VLMaps::Get(Map).Key);
		}
	}
	return MapThumbs[Map].Get();
}

AVLHUD::FBtn AVLHUD::MapPicButton(int32 Map, const FBox2D& Box, uint32 Id)
{
	return Map != INDEX_NONE ? Button(Box, Id) : FBtn();
}

void AVLHUD::DrawMapPicture(int32 Map, const FBox2D& Box, const FBtn& Pic, bool bCardHover, float Lit, const FLinearColor& Edge)
{
	DrawMapThumb(Map, Box, Pic.bHover ? 1.f : Lit, Pic.bHover ? GoldBright : Edge);
	if (Map != INDEX_NONE && (bCardHover || Pic.Hot > 0.f))
	{
		EnlargeSign(Box, Pic.Hot, Pic.bHover ? 1.f : 0.7f);
	}
}

FBox2D AVLHUD::EnlargeChip(const FBox2D& Box) const
{
	const float S = FMath::RoundToFloat(FMath::Clamp(FMath::Min(Box.GetSize().X, Box.GetSize().Y) * 0.22f, U(14.f), U(26.f)));
	const float M = FMath::Max(2.f, U(3.f));
	return FBox2D(FVector2D(Box.Max.X - M - S, Box.Min.Y + M), FVector2D(Box.Max.X - M, Box.Min.Y + M + S));
}

void AVLHUD::EnlargeSign(const FBox2D& Box, float Hot, float Alpha)
{
	// a small dark chip in the picture's top right corner with four corner ticks (the "make it bigger" sign)
	const FBox2D Chip = EnlargeChip(Box);
	const float S = Chip.GetSize().X;
	RoundBox(Chip, U(3.f), A(FLinearColor(0.02f, 0.03f, 0.05f, 0.82f), Alpha), A(FMath::Lerp(Hairline, GoldBright, Hot), Alpha), FMath::Max(1.f, U(1.f)));
	const FLinearColor C = A(FMath::Lerp(Parchment, GoldBright, Hot), Alpha);
	const float In = FMath::RoundToFloat(S * 0.24f), Len = FMath::RoundToFloat(S * 0.22f), T = FMath::Max(1.f, FMath::RoundToFloat(S * 0.08f));
	const float L = Chip.Min.X + In, R = Chip.Max.X - In, Tp = Chip.Min.Y + In, Bt = Chip.Max.Y - In;
	Fill(L, Tp, Len, T, C);  Fill(L, Tp, T, Len, C);                     // top left
	Fill(R - Len, Tp, Len, T, C);  Fill(R - T, Tp, T, Len, C);           // top right
	Fill(L, Bt - T, Len, T, C);  Fill(L, Bt - Len, T, Len, C);           // bottom left
	Fill(R - Len, Bt - T, Len, T, C);  Fill(R - T, Bt - Len, T, Len, C); // bottom right
}

// ------------------------------------------------------------------------------------------------ the enlarged view

void AVLHUD::OpenMapView(int32 Map, int32 Choose, const FString& Extra)
{
	if (Map < 0 || Map >= VLMaps::Num())
	{
		return;
	}
	MapViewMap = Map;
	MapViewChoose = Choose;
	MapViewExtra = Extra;
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: map view of %s (%s)"), MapName(Map), Choose == 1 ? TEXT("New Game") : (Choose == 2 ? TEXT("the multiplayer host") : TEXT("a picture")));
}

void AVLHUD::CloseMapView()
{
	if (MapViewMap != INDEX_NONE)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: map view closed"));
	}
	MapViewMap = INDEX_NONE;
	MapViewChoose = 0;
	MapViewExtra.Reset();
}

void AVLHUD::DrawMapView()
{
	const int32 Map = MapViewMap;
	const FVLMap& M = VLMaps::Get(Map);
	DimScreen(0.66f);
	Block(FBox2D(FVector2D::ZeroVector, View));     // (over a match, the waiting banner's: no press reaches the world)
	// The panel: the picture square on the left, as tall as 80% of the view (never wider than the view leaves beside the
	// words), the words in a column on the right. The picture is drawn at its own pixels or near (1024 square).
	const float Pad = U(26.f), ColW = U(400.f);
	const float Side = FMath::RoundToFloat(FMath::Max(U(240.f), FMath::Min(View.Y * 0.80f - 2.f * Pad, View.X * 0.88f - ColW - 3.f * Pad)));
	const float W = Side + ColW + 3.f * Pad, H = Side + 2.f * Pad;
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat((View.Y - H) * 0.5f);
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	const FBox2D Pic(FVector2D(X + Pad, Y + Pad), FVector2D(X + Pad + Side, Y + Pad + Side));
	// the buttons first (their presses before the panel's and the scrim's)
	const float CS = U(36.f);
	const FBox2D CloseX(FVector2D(Box.Max.X - U(14.f) - CS, Y + U(14.f)), FVector2D(Box.Max.X - U(14.f), Y + U(14.f) + CS));
	const float CX = Pic.Max.X + Pad, CR = Box.Max.X - Pad;
	const float BH = U(52.f), BY = Box.Max.Y - Pad - BH;
	const bool bChoose = MapViewChoose != 0;
	// (CHOOSE THIS MAP over CLOSE, each the column's width: side by side the longer name ran into CLOSE)
	const FBox2D CloseBtn(FVector2D(CX, BY), FVector2D(CR, BY + BH));
	const FBox2D ChooseBtn(FVector2D(CX, BY - BH - U(10.f)), FVector2D(CR, BY - U(10.f)));
	const float ButtonsTop = bChoose ? ChooseBtn.Min.Y : CloseBtn.Min.Y;

	Panel(Box, true);
	DrawMapThumb(Map, Pic, 1.f, Hairline);
	const FBtn X0 = IconButton(CloseX, VLId::MapView + 1, EVLIcon::Cancel, nullptr);
	// the words: section and kind, the name, a rule, the facts, the note, what the picture was clicked on
	float TY = Y + Pad + U(4.f);
	const EVLMapSection Section = VLMaps::SectionOf(Map);
	const TCHAR* Kind = M.Kind == EVLMapKind::Battle ? TEXT("BATTLE") : (M.Kind == EVLMapKind::Sandbox ? TEXT("SANDBOX") : (M.Kind == EVLMapKind::Preview ? TEXT("PREVIEW") : TEXT("TEST WORLD")));
	Text(Section == EVLMapSection::Previews ? FString(Kind) : FString::Printf(TEXT("%s  ·  %s"), VLMaps::SectionName(Section), Kind), CX, TY, U(13.f), Gold, AlignLeft, Bold, U(2.f));
	TY += U(26.f);
	{
		// (a long name drawn smaller to stay in the column, left of the close button)
		const float NW = CloseX.Min.X - U(10.f) - CX;
		const float K = FMath::Clamp(NW / FMath::Max(TextSize(MapName(Map), U(32.f), Bold, U(1.f)).X, 1.f), 0.6f, 1.f);
		Text(MapName(Map), CX, TY, U(32.f) * K, GoldBright, AlignLeft, Bold, U(1.f) * K);
		TY += U(48.f);
	}
	Rule(CX, TY, CR - CX);
	TY += U(18.f);
	auto Fact = [&](const TCHAR* Label, const FString& Value)
	{
		Text(Label, CX, TY + U(2.f), U(12.f), DimInk, AlignLeft, Bold, U(1.5f));
		TY += WrapText(Value, CX + U(96.f), TY, CR - CX - U(96.f), U(16.f), Parchment, U(21.f)) + U(8.f);
	};
	const FVector2D Size = VLMaps::GroundSize(Map);
	if (Size.X > 0.f && Size.Y > 0.f)
	{
		Fact(TEXT("SIZE"), FString::Printf(TEXT("%d x %d m of ground"), int32(FMath::RoundToInt(Size.X)), int32(FMath::RoundToInt(Size.Y))));
	}
	if (M.Kind == EVLMapKind::Battle)
	{
		Fact(TEXT("PLAYERS"), TEXT("2 kingdoms: you against the computer, or two players (Multiplayer)"));
	}
	else if (M.Kind == EVLMapKind::Sandbox)
	{
		Fact(TEXT("PLAYERS"), TEXT("Single player: a sandbox (not offered in Multiplayer)"));
	}
	else if (M.Kind == EVLMapKind::Preview)
	{
		Fact(TEXT("PLAYERS"), TEXT("None: no match, a look round with the free camera"));
	}
	if (M.Gen == 2)
	{
		Fact(TEXT("WATER"), M.bWade ? TEXT("The new water: troops wade the shallows") : TEXT("The new water: the rivers are crossed by the bridges"));
	}
	TY += U(6.f);
	TY += WrapText(M.Note, CX, TY, CR - CX, U(17.f), Parchment, U(24.f));
	if (!MapViewExtra.IsEmpty())
	{
		TY += U(16.f);
		Rule(CX, TY, CR - CX, 0.6f);
		TY += U(14.f);
		TArray<FString> Lines;
		MapViewExtra.ParseIntoArrayLines(Lines);
		for (int32 k = 0; k < Lines.Num(); ++k)
		{
			TY += WrapText(Lines[k], CX, TY, CR - CX, U(k == 0 ? 15.f : 14.f), k == 0 ? GoldBright : DimInk, U(20.f), k == 0 ? Bold : Regular);
		}
	}
	Text(TEXT("Esc, or a click outside: close"), CX, ButtonsTop - U(28.f), U(13.f), A(DimInk, 0.85f));
	bool bClose = X0.bClicked;
	if (bChoose)
	{
		const bool bChosen = MapViewChoose == 1 ? PickMap == Map : HostMap == Map;
		if (MenuButton(ChooseBtn, VLId::MapView + 2, bChosen ? TEXT("CHOSEN") : TEXT("CHOOSE THIS MAP"), true, true))
		{
			if (MapViewChoose == 1)
			{
				PickMap = Map;
				PickSection = int32(VLMaps::SectionOf(Map));
			}
			else
			{
				HostMap = Map;
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("hud: map view: %s chosen (%s)"), MapName(Map), MapViewChoose == 1 ? TEXT("New Game") : TEXT("the multiplayer host"));
			bClose = true;
		}
	}
	if (MenuButton(CloseBtn, VLId::MapView + 3, TEXT("CLOSE")))
	{
		bClose = true;
	}
	// a press on the panel stays (the picture, the words); one outside it closes the view
	Button(Box, VLId::MapView + 4);
	if (Button(FBox2D(FVector2D::ZeroVector, View), VLId::MapView + 0).bClicked)
	{
		bClose = true;
	}
	if (X0.bClicked)
	{
		Click();
	}
	if (bClose)
	{
		CloseMapView();
	}
}

// ------------------------------------------------------------------------------------------------ the big in-game map

void AVLHUD::ToggleBigMap()
{
	bBigMap = !bBigMap && Base == EVLScreen::None;
	Click();
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: big map %s"), bBigMap ? TEXT("open") : TEXT("closed"));
}

void AVLHUD::DrawBigMap()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawBigMap);
	DimScreen(0.5f);
	Block(FBox2D(FVector2D::ZeroVector, View));     // (no press under it reaches the world)
	const float Pad = U(18.f), HeadH = U(46.f), FootH = U(44.f);
	const float Side = FMath::RoundToFloat(FMath::Max(U(240.f), FMath::Min(View.Y * 0.80f - HeadH - FootH - 2.f * Pad, View.X * 0.86f - 2.f * Pad)));
	const float W = Side + 2.f * Pad, H = Side + HeadH + FootH + 2.f * Pad;
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat((View.Y - H) * 0.5f);
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	Panel(Box, true);
	const int32 Here = GetWorld() ? VLMaps::Find(GetWorld()->GetMapName()) : INDEX_NONE;
	Text(Here != INDEX_NONE ? FString(MapName(Here)).ToUpper() : FString(TEXT("THE MAP")), X + Pad, Y + Pad + U(4.f), U(22.f), GoldBright, AlignLeft, Bold, U(3.f));
	const float CS = U(34.f);
	const FBtn X0 = IconButton(FBox2D(FVector2D(Box.Max.X - Pad - CS, Y + Pad), FVector2D(Box.Max.X - Pad, Y + Pad + CS)), VLId::BigMap + 2, EVLIcon::Cancel, nullptr);
	// the live minimap, large (its MapRect is the small one's again after it: the hero view's layout reads that)
	const FBox2D MapBox(FVector2D(X + Pad, Y + Pad + HeadH), FVector2D(X + Pad + Side, Y + Pad + HeadH + Side));
	const FBox2D SmallRect = MapRect;
	const FBox2D SmallWorld = MapWorld;
	DrawMinimap(MapBox, true);
	MapRect = SmallRect;
	MapWorld = SmallWorld;
	TArray<TPair<FString, FString>> Keys;
	Keys.Emplace(TEXT("LMB"), TEXT("Look there"));
	Keys.Emplace(TEXT("RMB"), TEXT("Send the selection there"));
	Keys.Emplace(TEXT("H / Esc"), TEXT("Close"));
	HintRow(Keys, X + W * 0.5f, MapBox.Max.Y + U(12.f), AlignCentre);
	Button(Box, VLId::BigMap + 4);                                          // (a press on the panel stays)
	const bool bOutside = Button(FBox2D(FVector2D::ZeroVector, View), VLId::BigMap + 3).bClicked;
	if (X0.bClicked || bOutside)
	{
		Click();
		bBigMap = false;
	}
}

// ------------------------------------------------------------------------------------------------ tests

void AVLHUD::TestMapPic(const TArray<FString>& Args)
{
	const FString W = Args.Num() ? Args[0].ToLower() : FString(TEXT("close"));
	if (W == TEXT("close"))
	{
		CloseMapView();
		bBigMap = false;
	}
	else if (W == TEXT("minimap"))
	{
		bBigMap = Base == EVLScreen::None;
	}
	else if (W == TEXT("joincard"))
	{
		TestJoinMap = Args.Num() > 1 && Args[1].ToLower() != TEXT("off") ? VLMaps::FindByWord(Args[1]) : INDEX_NONE;
	}
	else
	{
		OpenMapView(VLMaps::FindByWord(W), Sub == EVLScreen::NewGame ? 1 : (Sub == EVLScreen::Multiplayer ? 2 : 0));
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("mappic: view %s, big map %s, join card %s"), MapViewMap != INDEX_NONE ? MapName(MapViewMap) : TEXT("-"), bBigMap ? TEXT("open") : TEXT("closed"),
		TestJoinMap != INDEX_NONE ? MapName(TestJoinMap) : TEXT("-"));
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs GCmdMapPic(TEXT("vl.MapPic"),
		TEXT("vl.MapPic <map key>|close|minimap|joincard <map key>|joincard off: the enlarged view of that map's picture, closed; the in-game map enlarged; Multiplayer's code-join card for that map (tests)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (AVLHUD* HUD = PC ? Cast<AVLHUD>(PC->GetHUD()) : nullptr)
			{
				HUD->TestMapPic(Args);
			}
		}));
}
