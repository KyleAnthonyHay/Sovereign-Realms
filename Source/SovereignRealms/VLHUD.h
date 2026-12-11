#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Fonts/SlateFontInfo.h"
#include "VLHUD.generated.h"

class AVLKing;
class AVLTroopShip;
class UTexture2D;
class UFont;
struct FVLBuildingState;
namespace VLBuild { struct FSpec; }
enum class EVLBuilding : uint8;

/** The menu screens (the main game's USRGameFlowSubsystem states and the sub-screens of its menus). */
UENUM()
enum class EVLScreen : uint8
{
	None,       // playing: the in-game HUD
	Main,       // the title screen: New Game, How to Play, Settings, Quit
	NewGame,    // choose the map and the difficulty (over the title screen or the pause menu)
	Pause,      // Esc: Resume, Restart, New Game, Controls, Settings, Main menu, Quit (the game is paused)
	Settings,
	End,        // victory / defeat, with the match's numbers
	Controls,   // every key (F1)
	SaveGame,   // the slots to save the match to (over the pause menu; VLHUDSaves.cpp)
	LoadGame,   // the slots to load (over the pause menu or the title screen)
	Multiplayer,// host a match on a map, or join one by its address (over the title screen; VLNet.h)
	Stats       // Settings > Stats: every troop, ship and building with its numbers (VLHUDStats.cpp)
};

/** Cells of the icon atlas /Game/Voxel/UI/T_UI_Icons (the main game's, Tools/ui/gen_ui_art.py), in its order. */
enum class EVLIcon : uint8
{
	Coin, Food, Pop, Shield, Bow, Farm, Mine, Tower,
	FormLine, FormColumn, FormWedge, FormSquare, StanceAggressive, StanceDefensive, StanceHold, Stop,
	Swords, AlertAttack, AlertLost, AlertDone, AlertWave, AlertPop, AlertInfo, Clock,
	Pause, Help, RecruitFlag, Castle, ChevronDown, ChevronUp, Crown, Cancel,
	PortraitShield, PortraitArcher, Check, Vein, Barracks, Range, Hammer, Patrol,
	Disband, PortraitHorse, PortraitCatapult, Stable, Workshop, PortraitBuilder, Granary, Treasury,
	PortraitScout, PortraitMedic
};

/** Cells of the portrait atlas /Game/Voxel/UI/T_UI_Portraits (Tools/blender/render_portraits.py): head-and-shoulders
 *  renders of the voxel characters, in this order. */
enum class EVLPortrait : uint8 { King, Swordsman, Archer, Spy, Builder, Jonathan, Catapult };     // (an atlas without his cell: the archer's; without the catapult's: the icon atlas's)

/** A unit's portrait by its kind ("King", "Swordsman", "Archer", "Spy", "Builder"). */
inline EVLPortrait VLPortraitOf(const FString& Kind)
{
	if (Kind == TEXT("Jonathan")) { return EVLPortrait::Jonathan; }
	if (Kind == TEXT("Catapult")) { return EVLPortrait::Catapult; }
	return Kind == TEXT("Archer") ? EVLPortrait::Archer : (Kind == TEXT("King") ? EVLPortrait::King : (Kind == TEXT("Spy") ? EVLPortrait::Spy
		: (Kind == TEXT("Builder") ? EVLPortrait::Builder : EVLPortrait::Swordsman)));
}

/**
 * The whole interface, drawn immediate-mode on the HUD canvas every frame: the main game's ASRHUD (SRHUD.cpp,
 * SRHUDGame.cpp, SRHUDMenus.cpp, Docs/UI.md) ported one to one onto this project's battle (UVLBattle), orders
 * (UVLCommand) and units (AVLKing):
 *
 *   title screen / new game / pause menu / victory-defeat / settings / controls     VLHUDMenus.cpp
 *   in-game HUD: resource bar, alerts, minimap, selection panel (troops, or a
 *                building with its upgrade and recruit buttons), platoon panel,
 *                the castle's level card, the hero view's crosshair, mode box and help line   VLHUDGame.cpp
 *   world-space feedback (health bars, rings, range circles, routes, the box, payout popups,
 *   training bars, platoon tags) and the drawing / input primitives                  VLHUD.cpp
 *
 * Everything is laid out in design units (pixels at 1080p) times UI: the view height / 1080 (never below 0.8) times
 * the player's Interface scale. Text is the engine's Roboto through the Slate font cache (sharp at every size);
 * icons come from the main game's pixel-art atlas.
 *
 * Input: no widgets. AVLKing hands every mouse press in the overview to OnMousePress first; if the press is over a
 * panel drawn last frame (or a menu is up) it is queued and answered by the Button() that contains it during this
 * frame's draw, and never reaches the world. Scripted input (vl.UIClick) takes the same path.
 */
UCLASS()
class SOVEREIGNREALMS_API AVLHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	/** (the settings screen left open as the game quits or the map changes: what was changed is saved all the same) */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void DrawHUD() override;

	/** The building review field, L_Flatlands (every building side by side), rather than the village. */
	bool InFlatlands() const;
	/** The maps (an index into the one table, VLMaps.h / VLMaps.cpp: path, name, note, kind, picture). */
	static int32 NumMaps();
	static FString MapPath(int32 Map);
	static const TCHAR* MapName(int32 Map);
	/** A map by a word ("realm", "realmv2", "realmv3", "highlands", "flatlands", "test", or the start of its name), as
	 *  vl.Map takes it (no match: the realm, 1). */
	static int32 MapByName(const FString& Name);
	int32 CurrentMap() const;
	/** This match was opened in Dev Mode (?TestWorld=1: both sides maxed out, the dev tools on F10). */
	bool CurrentDev() const;
	/** The two maps that are not this one: Which 0 = the next round, 1 = the one after (the previews passed over: M
	 *  goes round the maps to play). */
	int32 OtherMap(int32 Which) const;
	/** Opens a map with a match started on it at a difficulty (the New Game screen, Restart, M, vl.Map). bDev: in Dev
	 *  Mode, the Test World set-up (?TestWorld=1, UVLBattle::SetupTestWorld) on any battle map; a Test entry of the
	 *  map table is always opened so. */
	static void OpenMatch(const UObject* WorldContext, int32 Map, int32 Difficulty, bool bDev = false);

	/** A menu screen is up: the world's input is not read (kept for the bow and the cursor). */
	bool bMenu = false;
	EVLScreen GetScreen() const;
	void SetScreen(EVLScreen InScreen);
	/** vl.Menu leave / yes (tests): the pause menu's Leave the match question, and Yes to the question that is up. */
	void TestAskLeave();
	void TestConfirm();
	/** The title screen (or a screen opened from it) is up: the overview drifts behind it. */
	bool IsTitle() const { return Base == EVLScreen::Main; }
	/** Esc (or P): closes the controls overlay / the open sub-screen / the pause menu, or opens the pause menu. */
	void OnEscape();
	/** F1: the controls overlay while playing, the Controls screen in the menus. */
	void ToggleLegend();
	/** A menu screen's keys this frame (Enter, and the old Esc menu's M, U, V, L, I, X) and its clicks. */
	void MenuInput(APlayerController* PC, AVLKing* Me);
	/** A mouse button went down (bRight: a right click let go) at a viewport position. True = the interface took it. */
	bool OnMousePress(const FVector2D& ViewportPixels, bool bRight);
	/** Is the viewport position over a panel (or is a menu or the controls overlay up)? */
	bool IsOverUI(const FVector2D& ViewportPixels) const;
	/** vl.HUD: the buttons drawn last frame, as fractions of the view. */
	void LogButtons() const;
	/** (VLTroopShipHUD.cpp, 2026-12-09) The warning before the player's ships are dismissed with troops aboard: "Warning:
	 *  you have troops on this boat. They will also be lost." with the total, Dismiss (Enter) / Cancel (Esc). One dialog
	 *  for all of Ships; this player's own (nothing is sent until Dismiss: AVLTroopShip::DismissShips). */
	void AskShipDismiss(const TArray<AVLTroopShip*>& Ships);
	bool IsShipDismissAsked() const { return ShipDismissAsk.Num() > 0; }
	/** vl.Ship dismiss yes|no (tests): answers the warning that is up. */
	void AnswerShipDismiss(bool bYes);

	/** The player's interface scale (Settings), 80..140%. */
	static float InterfaceScale;
	/** F5 (the quicksave written) / F9 (bLoad: the quicksave loaded), and vl.Quick. */
	void QuickSave(bool bLoad);
	/** Is this a screen drawn over the pause menu or the title screen (New Game, Settings, Controls, Save, Load)? */
	static bool IsSubScreen(EVLScreen Screen)
	{
		return Screen == EVLScreen::NewGame || Screen == EVLScreen::Settings || Screen == EVLScreen::Controls || Screen == EVLScreen::SaveGame || Screen == EVLScreen::LoadGame
			|| Screen == EVLScreen::Multiplayer || Screen == EVLScreen::Stats;
	}
	/** The Stats screen's search text (typed there; vl.Stats find <text> for tests). */
	void SetStatsSearch(const FString& Text);
	/** vl.Stats <troops|buildings> [filter] [entry] [level]: the Stats screen's tab, filter chip, picked entry and level (tests). */
	void SetStatsView(int32 Tab, int32 Filter, int32 Pick, int32 Level);
	/** The enlarged map view is up (a menu's map picture clicked: VLHUDMapView.cpp). */
	bool IsMapViewOpen() const { return MapViewMap != INDEX_NONE; }
	/** H, the minimap's enlarge chip: the in-game map enlarged over the view, or put away (VLHUDMapView.cpp). */
	void ToggleBigMap();
	bool IsBigMapOpen() const { return bBigMap; }
	/** vl.MapPic <map key>|close|minimap|joincard <map key>|off (tests): the enlarged view of that map, closed; the big
	 *  in-game map; Multiplayer's joining-by-code card shown for that map as if its code had been found, or not. */
	void TestMapPic(const TArray<FString>& Args);

private:
	enum class EConfirm : uint8 { Restart, MainMenu, Quit };
	enum { AlignLeft = 0, AlignCentre = 1, AlignRight = 2 };
	enum { Regular = 0, Bold = 1, Black = 2, Condensed = 3 };

	/** What a Button() call reports back. */
	struct FBtn
	{
		bool bClicked = false;      // left press landed on it this frame
		bool bRightClicked = false;
		bool bHover = false;
		bool bHeld = false;         // pressed on it and the button is still down (drags)
		float Hot = 0.f;            // 0..1 eased hover, for the highlight
	};

	// ---- settings and screens
	void ApplySettings();
	void SaveSettings();
	void OpenSub(EVLScreen NewSub);
	void AskConfirm(EConfirm What);
	void DoConfirmed();

	// ---- frame
	void BeginFrame();
	void EndFrame();
	float U(float Design) const { return FMath::RoundToFloat(Design * UI); }
	/** For its scope, design units are drawn smaller by a factor (never larger): a panel that has less room than its
	 *  design size (the selection panel between the Build button and the platoons on a narrow view, the top bar, a menu
	 *  taller than a small window) is drawn whole at a smaller scale, instead of running under its neighbour or off the
	 *  view. At 1: nothing changes, so a view with room for everything looks as it always did. */
	struct FFit
	{
		FFit(AVLHUD& InHUD, float Scale) : HUD(InHUD), Saved(InHUD.UI) { HUD.UI = Saved * FMath::Clamp(Scale, 0.4f, 1.f); }
		~FFit() { HUD.UI = Saved; }
		AVLHUD& HUD;
		float Saved;
	};
	/** The factor at which a panel of that design size fits the view with a margin round it (1: it fits as it is). */
	float FitScale(float DesignW, float DesignH) const;
	/** The left edge of a menu panel W wide centred on CentreX, kept inside the view and right of PanelLeft. */
	float PanelX(float CentreX, float W) const;
	/** Where the shared menu panels may begin: the view's left edge, or the right of the title screen's entries. */
	float PanelLeft = 0.f;
	/** The left edge of the leftmost menu (ornate) panel drawn since it was last set to the view's width: the title
	 *  screen measures its open panel with it, to keep its wordmark clear of it. */
	float MenuPanelLeft = 0.f;
	/** The title screen's room for its wordmark (canvas px; < 0: not measured yet): eased toward the room left of the
	 *  open panel, the whole width with none open. */
	float TitleRoom = -1.f;

	// ---- primitives (VLHUD.cpp); every coordinate is in canvas pixels
	void Fill(float X, float Y, float W, float H, const FLinearColor& Color);
	void Outline(const FBox2D& Box, const FLinearColor& Color, float Thickness);
	/** A dark panel with bronze edge, gold hairline and corner brackets. bOrnate adds a heavier frame (menus). */
	void Panel(const FBox2D& Box, bool bOrnate = false, float Alpha = 1.f);
	/** Panel + registers the box so clicks on it do not reach the world. */
	void HudPanel(const FBox2D& Box);
	void Block(const FBox2D& Box) { BlockersNow.Add(Box); }
	FSlateFontInfo Font(float Pixels, int32 Weight) const;
	FVector2D TextSize(const FString& String, float Pixels, int32 Weight = Regular, float Spacing = 0.f) const;
	float Text(const FString& String, float X, float Y, float Pixels, const FLinearColor& Color, int32 Align = AlignLeft, int32 Weight = Regular, float Spacing = 0.f, bool bShadow = true);
	float TextIn(const FBox2D& Box, const FString& String, float Pixels, const FLinearColor& Color, int32 Align = AlignCentre, int32 Weight = Regular, float Spacing = 0.f, bool bShadow = true);
	void Icon(EVLIcon Which, float X, float Y, float Size, const FLinearColor& Tint = FLinearColor::White, bool bEnemy = false);
	/** A unit's portrait (the voxel character's head and shoulders); an enemy's a little reddened. */
	void Portrait(EVLPortrait Which, float X, float Y, float Size, const FLinearColor& Tint = FLinearColor::White, bool bEnemy = false);
	void Meter(float X, float Y, float W, float H, float Frac, const FLinearColor& FillColor);
	void KeyCap(const FString& Key, float RightX, float Y, bool bEnabled);
	void Rule(float X, float Y, float W, float Alpha = 1.f);
	// ---- the look of 2026-12-07 (VLHUDStyle.h): keys as keycap chips, chips, folding panels
	/** A keycap chip and what the key does, from X rightwards ("Hold RMB" + "Draw bow"); returns the width it took. */
	float KeyHint(const FString& Key, const FString& Label, float X, float Y, float Alpha = 1.f);
	float KeyHintWidth(const FString& Key, const FString& Label) const;
	/** A row of them with a faint rule between each (Align: where X is, of the row); returns the row's box. */
	FBox2D HintRow(const TArray<TPair<FString, FString>>& Hints, float X, float Y, int32 Align = AlignCentre, float Alpha = 1.f);
	/** A chip: a small pill (the hero chip, a platoon's number, a folded panel). Hot: 0..1 hover; bActive: it is on. */
	void Chip(const FBox2D& Box, float Hot = 0.f, bool bActive = false, float Alpha = 1.f);
	// ---- the hero views (VLHUDHero.cpp): the chip top left (which view, who is played; open: whom he commands and
	// how), the other hero's chip under it, the played unit's health at the bottom with two or three keys under it
	void DrawHeroCard(AVLKing* Focus, bool bFocusSelected, bool bFocusEnemy, int32 NumSelected, const FString& Info, const FLinearColor& InfoCol, const FString& Commanding);
	/** The hero view's bottom: the played unit's health, the keys that matter now, Follow me, Tab / Esc. */
	void DrawHeroBottom();
	/** The played Spy's spyglass at his eye (VLSpyScope.cpp): how far (0: not), and its black surround, brass ring and
	 *  marks. DrawGameHUD leaves the rest of the interface out while it is up. */
	float ScopeShare() const;
	void DrawScope(float Share);
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ScopeRing;
	bool bScopeRingTried = false;
	/** Command mode's sign under the top bar; its long line of how the mouse commands is kept for the open hero card. */
	void DrawCommandSign(const FString& Line);
	FString CommandLine;
	/** The top bar's last group: the time of day with a sun or a moon (a map with no sun: the match's clock). */
	void DrawSunMoon(float X, float Y, float Size, bool bNight);
	/** The panels that fold, each remembered in the settings: the hero card (closed: a chip), the platoon panel (closed:
	 *  a strip of the platoons' numbers), the selection panel (closed: one line). */
	bool bHeroCardOpen = false;
	bool bPlatoonsOpen = false;
	bool bSelectionFolded = false;
	bool bDevPanelOpen = false;                 // (the Test World's dev tools panel, F10: remembered too)
	TWeakObjectPtr<UObject> DevPanelSynced;     // (the match's UVLDevTools it was given to)
	FBox2D HeroChipRect = FBox2D(ForceInit);
	FBox2D DevChipRect = FBox2D(ForceInit);
	FBox2D Pill(const FString& Label, float X, float Y, float Pixels, EVLIcon Which, const FLinearColor& Accent, float Alpha = 1.f, bool bCentre = true);
	FBtn Button(const FBox2D& Box, uint32 Id, bool bEnabled = true);
	void ButtonFrame(const FBox2D& Box, const FBtn& B, bool bEnabled, bool bActive = false);
	FBtn IconButton(const FBox2D& Box, uint32 Id, EVLIcon Which, const TCHAR* Key, bool bEnabled = true, bool bActive = false);
	bool MenuButton(const FBox2D& Box, uint32 Id, const FString& Label, bool bEnabled = true, bool bSelected = false);
	bool Slider(const FBox2D& Box, uint32 Id, float& Value, float Min, float Max);
	void SetTooltip(const FBox2D& Anchor, const FString& Title, const TArray<FString>& Lines);
	void DrawTooltip();
	void Click(bool bError = false);
	/** A world point on the canvas (Z <= 0: behind the view). */
	FVector Project(const FVector& World) const;

	// ---- world-space feedback (VLHUD.cpp)
	void DrawUnitRings();
	void DrawSelectionBox();
	void DrawHealthBars();
	void DrawPayoutPopups();
	void DrawTrainingBars();
	void DrawRouteLines();
	/** What DrawRouteLines drew last frame (vl.HUD): line segments, the Builders' chains and their numbers, the Shift
	 *  preview to the ghost, and whether the hero view hid them. */
	struct FLineStats { int32 Segments = 0; int32 Chains = 0; int32 Badges = 0; bool bPreview = false; bool bHidden = false; int32 OrderChains = 0; int32 OrderBadges = 0;
		int32 Pathways = 0; int32 Grouped = 0; };       // (pathways drawn; of them, one line standing for a group of more than 7)
	FLineStats LineStats;
	/** The troops' order chains (Shift + click: UVLCommand::OrderChain) of the selection, and in the hero view of those
	 *  he commands: numbered plates over each queued foe and point, in the overview also a dashed line through them
	 *  (red attacks, blue walks). */
	void DrawOrderChains();
	/** Those of the selection (in the hero view's command mode: of those he commands) fighting back on an order or a
	 *  walk (UVLCommand::GetRetaliations): a red dashed line to the foe they answer, and a faint one to what they go
	 *  back to after it (the target they were ordered at, red; the walk's next point, blue). The order plates stay on
	 *  the order itself, which has not changed. */
	void DrawFightingBack();
	/** Attack ground (UVLCommand::OrderAttackGround, UVLBattle::OrderBuildingFire): a target mark where the selection's
	 *  shooters and the player's buildings told to shoot there aim, and a dashed red line to it from each. */
	void DrawGroundAims();
	/** Command mode (AVLKing::IsCommandMode): the way from A to B along the ground as the troops will walk it (the path
	 *  grid's route; kept for a while, by where its ends are), B last. */
	void PlanRoute(const FVector& A, const FVector& B, TArray<FVector>& Out);
	TMap<uint32, TArray<FVector>> PlanRoutes;
	/** Command mode: a target mark on an attack's target (a reticle round it on the ground and a crosshair at Over). */
	void DrawTargetMark(const FVector& On, const FVector& Over, float Radius, const FLinearColor& Col, bool bNow);
	/** Who the mode box (top left) showed last frame, for vl.HUD. */
	FString ModeBoxUnit;
	/** The hero chip was double-clicked: his hero view, once this frame's drawing is done. */
	TWeakObjectPtr<AVLKing> PendingHeroView;
	void DrawRangeCircles();
	void DrawFarPips();
	void DrawPlatoonTags();
	/** A shield over every unit the player's troops guard (V + click, the platoon panel's Option + click on a row). */
	void DrawGuardMarks();
	/** The unit a row of the Builders' / Spy's list is hovered over: a pulsing ring at its feet and an arrow over it. */
	void DrawUnitHighlight();
	TWeakObjectPtr<AVLKing> HoverUnit;
	void DrawOrderMarkers();
	void Ring(const FVector& Centre, float Radius, const FLinearColor& Colour, float Thickness, int32 Sides = 24);
	/** The ground under a point (a trace down), or Fallback. */
	float GroundZ(const FVector2D& At, float Fallback) const;
	struct FRangeCircle { FVector2D At = FVector2D(1e9, 1e9); TArray<FVector> Sight, Reach, Least; float ReachRadius = 0.f; };     // (Least: a catapult's least distance)
	TMap<TWeakObjectPtr<AVLKing>, FRangeCircle> RangeCircles;
	FRangeCircle BuildingReach;
	TWeakObjectPtr<AActor> BuildingReachOf;

	// ---- in-game HUD (VLHUDGame.cpp)
	void DrawGameHUD();
	void DrawTopBar();
	float DrawHints(float Y);
	void DrawAlerts(float Y);
	/** The minimap in Box; bBig: the enlarged one (DrawBigMap): its own button id, larger marks, and no enlarge chip. */
	void DrawMinimap(const FBox2D& Box, bool bBig = false);
	/** The panel from X rightwards, Room wide at most (up to the platoon panel), its bottom edge at Bottom. */
	void DrawSelectionPanel(float X, float Bottom, float Room);
	/** The troop ships (VLTroopShipHUD.cpp): a plate over each of the player's that says who is aboard; true if one
	 *  is the selection and its panel was drawn in the selection panel's place. */
	bool DrawShipPanel(float X, float Bottom, float Room);
	/** (2026-12-10) Several ships selected: a card each (a click: that one alone; Shift + click: it is let go), what
	 *  they carry together, and Dismiss for them all (VLTroopShipHUD.cpp). */
	void DrawShipGroup(float X, float Bottom, float Room, const TArray<class AVLTroopShip*>& Ships);
	/** The hull's health bar over each troop ship (VLTroopShipHUD.cpp), in both views: from DrawHealthBars. */
	void DrawShipHealthBars();
	/** A bar over each harbour hut building a ship (the construction bars' look: DrawBuildFeedback): VLTroopShipHUD.cpp. */
	void DrawHarbourBuildBars();
	/** (VLTroopShipHUD.cpp) While a ship's Unload pick is armed: the Unload pointer at the mouse (DrawUnloadCursor), and
	 *  the pick let go once the ship is no longer selected, landed or afloat. Over the rest of the match's interface. */
	void DrawShipUnloadPick();
	/** (VLTroopShipHUD.cpp) The dismiss warning (AskShipDismiss), over the rest of the match's interface: a scrim that
	 *  takes the clicks, the card, Cancel and Dismiss. Let go by itself once none of its ships is afloat. */
	void DrawShipDismissAsk();
	TArray<TWeakObjectPtr<AVLTroopShip>> ShipDismissAsk;
	/** (VLTroopShipHUD.cpp) The harbour (VLDock.h): the hover outline and name over a harbour hut, and while one is the
	 *  selection its outline and, with bPanel, its panel (Repair, Buy) in the selection panel's place: true if drawn. */
	bool DrawHarbourPanel(float X, float Bottom, float Room, bool bPanel);
	// the Unload pointer (VLHUDUnloadCursor.cpp): drawn in place of the system pointer while a ship's Unload waits for
	// the spot its troops walk to; At in canvas pixels, bValid: the ground under it is a place they can walk to
	void DrawUnloadCursor(FVector2D At, bool bValid);
	void DrawTroopSelection(const FBox2D& Box, const TArray<AVLKing*>& Units);
	void DrawBuildingSelection(const FBox2D& Box, AActor* Building);
	void DrawUpgradeButton(const FBox2D& Box, AActor* Building);
	void DrawLookoutButton(const FBox2D& Box, AActor* Tower);
	void DrawPlatoonPanel();
	void DrawHeroBits();
	/** The Test World's dev tools (VLHUDDev.cpp, UVLDevTools): the DEV tab under the pause button, F10, and the panel. */
	void DrawDevPanel();
	// ---- building (VLHUDBuild.cpp): the Build button and its menu, placing (the pointer's pill, the plates on the
	// ground), the sites' bars, a site's panel (progress, Cancel), Demolish, the castle's Builder button, and the top
	// bar's chips for the hero, the Builders and the Spy
	void DrawBuildMenu(float X, float Bottom);
	/** The hovered card's description over the build menu (Over: the menu's top edge). */
	void DrawBuildDescription(const VLBuild::FSpec& S, const TArray<FString>& Stats, const FString& Why, const FBox2D& Over);
	void DrawPlacement();
	/** Builders selected and the pointer on a tree or a rock: a ring at its foot and the pill that says a right click
	 *  fells or clears it, and in about how long (VLTrees.*, VLRocks.*). The overview. */
	void DrawClearHint();
	void DrawBuildFeedback();
	/** Placing a building that shoots (a watch tower): its reach round the ghost (and its sight, where that differs). */
	void DrawPlacementReach();
	bool DrawSitePanel(const FBox2D& Box, AActor* Building);
	/** Returns the tab's left edge (the panel's right margin where it is not drawn): the Rotate tab sits left of it. */
	float DrawDemolishTab(const FBox2D& Box, AActor* Building);
	void DrawRotateTab(const FBox2D& Box, AActor* Building, float RightX);
	/** The panel of a free gold mine (neutral, or abandoned): what it gives, and Claim. */
	void DrawClaimPanel(const FBox2D& Box, AActor* Mine);
	void DrawBuilderButton(const FBox2D& R, AActor* Castle);
	float TopChipsWidth() const;
	void DrawTopChips(float X, float Y, float H);
	/** The list under the Builders' chip (1), the Spy's (2) or the hero's (3: King David and Jonathan, once Jonathan has
	 *  come): a row per unit with what it is doing; a click goes to it and selects it (a hero's: twice, plays him),
	 *  hovering marks it in the world (HoverUnit). 0: closed. */
	void DrawChipList();
	/** The castle panel's row of its corners (VLCastleCorners.cpp): a small bar for each of the four (grey: no archer
	 *  at this level, red: knocked out), and for the player's, Repair (its price in gold) or how the repair stands. */
	void DrawCornerRow(float X, float Y, float Right, AActor* Castle);
	/** The hero's list (ChipList 3): King David and Jonathan, each with his face, health and state (played, in the
	 *  field, or back at the castle in so long); a click goes to him and selects him, a second within 0.35 s plays him. */
	void DrawHeroList();
	/** Its row for Jonathan before he is bought: locked, or his price and Buy. */
	void DrawJonathanOffer(const FBox2D& Row);
	int32 HeroListLast = -1;
	double HeroListLastTime = -10.0;
	int32 ChipList = 0;
	FBox2D ChipListChip = FBox2D(ForceInit);
	/** The command card's Assign picker (six platoon chips over the Assign button); drawn by DrawTroopSelection. */
	void DrawAssignPicker(const TArray<AVLKing*>& Units, const FBox2D& Anchor, float Bottom);
	bool bAssignOpen = false;
	bool bAssignDrawn = false;
	/**
	 * THE STATE LISTS (the owner, 2026-12-11: "for the stance, or for any of these menus down here that have multiple
	 * states, when you tap it, it should be like a dropdown that pops up above it and has all the ones"). A click on a
	 * button that used to cycle (the command card's Stance and Formation, a platoon row's formation and stance) opens a
	 * list over it with every state: its icon, name and a line of what it does, the current one lit. A pick applies it
	 * through the same call the cycle makes (UVLCommand::SetStance / SetFormation / SetPlatoon*), and closes the list; a
	 * click elsewhere, Esc or the button again closes it too. The keys (G, F) and a right click on the button still cycle.
	 * Its input is taken at the start of the frame (PickInput, from the list's place last frame) and it is drawn last
	 * (DrawPicker), so it lies over the panels and no button under it takes its clicks.
	 */
	enum class EPick : uint8 { None, Stance, Formation, PlatoonStance, PlatoonFormation };
	/** The button that opens a list: a click opens (or closes) Kind's list; Anchor is the button, the list stands over
	 *  it, its bottom at Bottom and its sides within MinX..MaxX. Returns whether that list is open. */
	bool PickAnchor(EPick Kind, int32 Platoon, const FBox2D& Anchor, float Bottom, float MinX, float MaxX, bool bClicked);
	void PickInput();
	void DrawPicker();
	void ClosePicker() { PickKind = EPick::None; PickBox = FBox2D(ForceInit); PickRows.Reset(); }
	EPick PickKind = EPick::None;
	int32 PickPlatoon = INDEX_NONE;
	int32 PickHit = INDEX_NONE;               // the row a press landed on this frame (PickInput), applied in DrawPicker
	bool bPickAnchored = false;               // its button was drawn this frame (else the list is put away)
	FBox2D PickAt = FBox2D(ForceInit);        // that button
	float PickBottom = 0.f, PickMinX = 0.f, PickMaxX = 0.f;
	FBox2D PickBox = FBox2D(ForceInit);       // the list, and its rows, as drawn last frame
	TArray<FBox2D> PickRows;
	/** The selection's units do not all stand alike (no platoon): the list lights none, the card says Mixed. */
	bool bPickStanceMixed = false;
	/** Is Option / Alt held (the tooltips show only then; Option + click on a platoon's row: guard it)? */
	bool AltHeld() const;
	/** Plates on the ground (world centres, each half-plate axis), filled with a colour each (sRGB): one canvas batch. */
	void GroundPlates(const TArray<FVector>& Centres, const FVector& AxisX, const FVector& AxisY, const TArray<FLinearColor>& Colours);
	int32 LastChip = -1;
	double LastChipTime = -10.0;
	/** What raising the castle from level From to To brings (the card shown when it is raised, and the upgrade
	 *  button's tooltip). */
	struct FUnlock { EVLIcon Icon; FString Text; bool bNew; };
	void CastleUnlocks(int32 From, int32 To, TArray<FUnlock>& Out) const;
	void DrawCastleCard();
	int32 SeenCastleLevel = 0;
	int32 CardLevel = 0;
	double CardTime = -100.0;
	/** The selected building, if the overview shows one. */
	AActor* SelectedBuilding() const;
	void SelectedUnits(TArray<AVLKing*>& Out) const;
	/** The title screen's backdrop: the overview camera frames the whole map (from the level's ground bounds), and the
	 *  silhouettes (M_Silhouette on the level's post-process volumes) are off while it shows. */
	void UpdateTitleBackdrop();
	struct FMutedBlendable { TWeakObjectPtr<class APostProcessVolume> Volume; int32 Index = 0; float Weight = 1.f; };
	TArray<FMutedBlendable> MutedSilhouettes;
	bool bSilhouettesOff = false;
	/** Makes the minimap's picture (a one-off capture of the ground from above). */
	void CaptureMinimap(const FBox2D& World);

	// ---- menus (VLHUDMenus.cpp)
	void DrawMainMenu();
	void DrawPauseMenu();
	void DrawEndScreen();
	void DrawLegendOverlay();
	void DrawSub(float CentreX);
	void DrawControlsPanel(float CentreX, bool bCloseButton);
	void DrawSettingsPanel(float CentreX);
	/** Settings > Music in Select song (the owner, 2026-12-10: "a scroll view of all the different songs with their
	 *  lengths ... kind of like a little audio player"): a panel beside Settings with the song playing, its bar (click or
	 *  drag to seek), elapsed / length, previous / play-pause / next, what follows when it ends, and every song with its
	 *  length (a click plays it; the wheel scrolls a list taller than the panel). Keys: Space, Left / Right (MenuInput). */
	void DrawMusicPlayer(const FBox2D& Box, class AVLGameMode* GM);
	int32 MusicListTop = 0;             // the first song row shown
	int32 MusicListFollowed = -1;       // the song the list last scrolled to (it follows the one playing)
	bool bMusicSeeking = false;         // the bar is held: the song goes there when it is let go
	float MusicSeekFrac = 0.f;
	FBox2D MusicListBox = FBox2D(ForceInit);    // (the wheel scrolls the list when the pointer is over it)
	void DrawNewGamePanel(float CentreX);
	/** New Game's section shown (EVLMapSection: 0 old maps, 1 new maps, 2 previews; the owner, 2026-12-09). */
	int32 PickSection = 0;
	// ---- the preview viewer (VLHUDPreview.cpp; VLPreview.h): a level opened with ?Preview=1 has no match and none of its
	// interface, only this: the level's name and the viewer's keys (H / F1 folds them to one line)
	void DrawPreviewOverlay();
	/** The pause menu's Back to menu in a preview: the title screen (on the game's first map) with New Game open again
	 *  on this preview, nothing to ask (there is no match to lose). */
	void BackToMenu();
	// multiplayer (VLNet.h): the title screen's Host / Join panel, and what a match says while it waits for a player
	void DrawMultiplayerPanel(float CentreX);
	void DrawNetStatus();
	/** The joining game: its match is paused by the host (the pause screen is up or was put away), and the pause
	 *  screen was opened for it (it closes when the host resumes). */
	bool bHostPauseShown = false;
	bool bHostPauseOpened = false;
	/** The keys typed into the Join panel's address box (digits, '.', ':', Backspace, Ctrl / Cmd + V). */
	void TypeAddress(APlayerController* PC);
	/** The Join button / Enter: the typed text is an address on this network (dots or a colon) or an online code. */
	void JoinTyped();
	FString JoinAddress;
	/** The Join panel's address box is a real Slate text field (the owner, 2026-12-01: "it should behave like a regular
	 *  text field"): caret, click to place it, selection, arrows, Home / End, key repeat, Ctrl + A / C / X / V. It sits
	 *  on the viewport over the frame the panel draws (DrawMultiplayerPanel: SyncJoinBox each frame it is drawn) and
	 *  is put away the first frame the panel is not (HideJoinBox). JoinAddress is what it holds, cleaned and in capitals (the box shows it as typed). */
	void SyncJoinBox(const FBox2D& Field, float Pixels);
	void HideJoinBox(bool bRemove = false);
	TSharedPtr<class SWidget> JoinBoxHolder;
	TSharedPtr<class SEditableTextBox> JoinBox;
	FVector2D JoinBoxPos = FVector2D::ZeroVector;
	FVector2D JoinBoxSize = FVector2D::ZeroVector;
	FString JoinBoxShown;           // JoinAddress as the box last had it (a change from elsewhere is put into the box)
	float JoinBoxFontSize = 0.f;
	uint64 JoinBoxFrame = 0;
	bool bJoinBoxUp = false;
	int32 HostMap = 5;
	bool bAddressLoaded = false;
	// ---- saved games (VLHUDSaves.cpp; UVLSaves): the Save Game / Load Game screens (a row a slot: its map, the time
	// played, when it was saved), with a question before a slot is written over or a match in progress is left; F5
	// the quicksave, F9 loads it; the title screen's Continue
	void DrawSavesPanel(float CentreX, bool bSave);
	/** F5 / F9, read once a frame while a match is played (or its pause menu is up). */
	void SaveKeys();
	/** The slot (of UVLSaves::AllSlots) waiting for its "write over it?" / "leave this match?", or INDEX_NONE. */
	int32 SaveAsk = INDEX_NONE;
	void DrawConfirmPanel(float CentreX);
	/** "Keep this display mode?" with its countdown, over everything, while UVLGraphics waits for the answer. */
	void DrawDisplayConfirm();
	void DimScreen(float Alpha);
	// ---- the Stats screen (VLHUDStats.cpp; Settings > Stats, from the title screen and the pause menu): every troop,
	// ship and building as a card (its picture of the atlas T_UI_CodexPortraits, name, class, health), paged, with the
	// Troops / Buildings tabs, filter chips and a search box; the picked one's panel beside it: its numbers, read from
	// the rules the match itself uses (VLRules, VLBuild, the ships' and the weapons' defaults), and for a building its
	// levels: a row of level buttons, a table of every level, what the picked level adds and what raising it costs.
	// In a match: how many the player has, the building's level and state, Upgrade and Find.
	void DrawStatsPanel(float CentreX);
	/** Its keys (MenuInput): typing searches, arrows pick, Tab the other tab, the wheel and Page Up / Down the pages, 1-7 a level. */
	void StatsInput(APlayerController* PC);
	/** A box with stepped round corners (pixel rows), an edge of EdgeW round a fill. */
	void RoundBox(const FBox2D& Box, float Radius, const FLinearColor& FillColor, const FLinearColor& Edge = FLinearColor::Transparent, float EdgeW = 0.f);
	/** An icon of the Stats screen: >= 0 a cell of the icon atlas (EVLIcon), < 0 one of its own pixel glyphs (heart, eye, ...). */
	void StatIcon(int32 Which, float X, float Y, float Size, const FLinearColor& Tint = FLinearColor::White);
	/** A cell of the Stats atlas, fitted into a box, standing on its lower edge. */
	void StatsPortrait(int32 Cell, const FBox2D& In, float Alpha = 1.f);
	/** Text wrapped to a width; returns the height it took. */
	float WrapText(const FString& String, float X, float Y, float W, float Pixels, const FLinearColor& Color, float LineH, int32 Weight = Regular);
	UPROPERTY(Transient) TObjectPtr<UTexture2D> StatsAtlas;
	bool bStatsAtlasTried = false;
	int32 StatsTab = 0;                 // 0 troops, 1 buildings
	int32 StatsFilter[2] = { 0, 0 };
	int32 StatsPage[2] = { 0, 0 };
	int32 StatsPick[2] = { 0, 0 };      // the entry picked in each tab (its index in the tab's list)
	int32 StatsLevel = 1;               // the building level looked at
	bool bStatsLevelSet = false;        // (false: the picked building's own level in a match, 1 otherwise)
	bool bStatsDetail = true;
	FString StatsSearch;
	int32 StatsMove = 0;                // a pick step asked by the keys this frame (-1 / +1, +-100 a row)

	UPROPERTY(Transient) TObjectPtr<UFont> UIFont;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> IconAtlas;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> TitleArt;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> PortraitAtlas;
	/** Each map's sky-view picture (VLMaps::ThumbObjectPath; null: none taken yet), by map index. */
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> MapThumbs;
	/** (2026-12-10) A map's picture in Box, in a thin Edge: the WHOLE picture, never cropped (a box of another shape than
	 *  the picture's shows it centred, the rest the panels' inset); a map without one (INDEX_NONE, or no picture taken)
	 *  a neutral plate with the castle sign. Lit < 1 dims it (a card neither chosen nor hovered). Every menu's map
	 *  picture and the enlarged view are drawn by it. */
	void DrawMapThumb(int32 Map, const FBox2D& Box, float Lit = 1.f, const FLinearColor& Edge = FLinearColor(0.f, 0.f, 0.f, 0.6f));
	/** A map's picture texture: the background load's (BeginPlay), or, when a menu is drawn before that has brought it,
	 *  loaded there and then (once a map): a card never shows its plate for a picture the game has. */
	UTexture2D* MapThumb(int32 Map);
	TArray<bool> MapThumbTried;
	// ---- the enlarged map view (VLHUDMapView.cpp; the owner, 2026-12-10: "we should have been able to click the map,
	// and it would get bigger"). Every menu's map picture is a button of its own (MapPicButton, registered BEFORE the
	// button of the card it lies on, so a press on the picture never also chooses, loads or starts anything): it opens
	// the picture whole at up to 80% of the view with the map's name, section, size, players and note. Esc, a click
	// outside, its close button or CLOSE put it away; CHOOSE THIS MAP (New Game, the multiplayer host) picks the map.
	FBtn MapPicButton(int32 Map, const FBox2D& Box, uint32 Id);
	/** The picture of a MapPicButton: DrawMapThumb, a touch brighter under the pointer, and the enlarge sign at its corner
	 *  (faint while the card is hovered, bright on the picture). */
	void DrawMapPicture(int32 Map, const FBox2D& Box, const FBtn& Pic, bool bCardHover, float Lit, const FLinearColor& Edge);
	/** The enlarge sign: four corner ticks in a small dark chip at Box's top right; Hot 0..1. */
	void EnlargeSign(const FBox2D& Box, float Hot, float Alpha = 1.f);
	/** Where EnlargeSign puts its chip in Box (the minimap's chip is a button there). */
	FBox2D EnlargeChip(const FBox2D& Box) const;
	/** Choose: 0 none; 1 New Game's map (PickMap); 2 the multiplayer host's map (HostMap). Extra: lines about what the
	 *  picture was clicked on (a save: its slot, date, difficulty, time played). */
	void OpenMapView(int32 Map, int32 Choose = 0, const FString& Extra = FString());
	void CloseMapView();
	void DrawMapView();
	int32 MapViewMap = INDEX_NONE;
	int32 MapViewChoose = 0;
	FString MapViewExtra;
	/** The map view or the big map is up: the layers drawn under it take no input this frame (Button). */
	bool bModalOverlay = false;
	/** vl.MapPic joincard (tests): Multiplayer drawn as joining by a code that found this map. */
	int32 TestJoinMap = INDEX_NONE;
	/** The in-game map enlarged (H, the minimap's chip): the live minimap at about 3/4 of the view's height, over the
	 *  match; LMB looks there and puts it away, RMB sends the selection there, H / Esc / a click outside close it. */
	bool bBigMap = false;
	void DrawBigMap();
	/** Each unit's health as last seen and when it last changed (its bar shows for a while after a hit or a heal). */
	struct FBarSeen { float Health = -1.f; double ChangedAt = -100.0; };
	TMap<TWeakObjectPtr<AVLKing>, FBarSeen> BarSeen;
	// ---- B: the units looked at once a frame (bars, pips, rings, the minimap's dots): the living, each one's platoon,
	// the selection as a set. vl.Opt.Hud 0: the old walks and one canvas tile per rectangle.
	struct FUnitFrame
	{
		TArray<AVLKing*> Live;
		TMap<const AVLKing*, int32> Platoon;
		TSet<const AVLKing*> Selected;
		uint64 Frame = MAX_uint64;
	};
	FUnitFrame UnitFrame;
	const FUnitFrame& UnitsThisFrame();
	/** Rectangles put straight into the canvas's batch, as AHUD::DrawRect's tile would be (the same corners, colour
	 *  and blend: the same pixels), without a canvas item each. Nothing else may be drawn between Begin and End. */
	void BeginRects();
	void EndRects();
	/** Fill(), into the open batch if there is one. Colour as it should look (sRGB), as Fill takes it. */
	void Rect(float X, float Y, float W, float H, const FLinearColor& Color);
	/** The same with a colour already made linear (Lin once for many rectangles). */
	void RectLinear(float X, float Y, float W, float H, const FLinearColor& LinearColor);
	static FORCEINLINE FLinearColor Linear(const FLinearColor& C) { return FLinearColor(FMath::Pow(C.R, 2.2f), FMath::Pow(C.G, 2.2f), FMath::Pow(C.B, 2.2f), C.A); }
	class FBatchedElements* RectBatch = nullptr;
	/** What the pointer is over (the building's hover outline): asked again only when the pointer or the camera has
	 *  moved, or every few frames (units walk). */
	AActor* HoverPick();
	TWeakObjectPtr<AActor> HoverActor;
	FVector2D HoverMouse = FVector2D(-1.0, -1.0);
	FVector HoverEye = FVector::ZeroVector;
	FRotator HoverRot = FRotator::ZeroRotator;
	float HoverFOV = 0.f;
	uint64 HoverFrame = 0;
	bool bHoverKnown = false;
	UPROPERTY(Transient) TObjectPtr<class UTextureRenderTarget2D> MinimapBase;
	UPROPERTY(Transient) TObjectPtr<class USceneCaptureComponent2D> MinimapCapture;
	bool bMinimapCaptured = false;
	double MinimapCaptureAt = -1.0;
	int32 MinimapShots = 0;            // captures asked for so far (three, then the capture component goes)

	// frame state
	APlayerController* PCtrl = nullptr;
	AVLKing* King = nullptr;
	FVector2D View = FVector2D::ZeroVector;
	float UI = 1.f;
	float DpiScale = 1.f;
	float ToCanvas = 1.f;             // viewport pixels -> canvas units
	float Dt = 0.f;                   // real seconds
	double Now = 0.0;                 // real seconds
	FVector2D Mouse = FVector2D::ZeroVector;
	bool bMouse = false;
	bool bMouseDown = false;
	bool bInputOpen = true;           // false while drawing a layer that lies under a modal one

	// input
	struct FPress { bool bPending = false; bool bRight = false; FVector2D Pos = FVector2D::ZeroVector; };
	FPress Press;
	TArray<FBox2D> Blockers;          // panels drawn in the last frame
	TArray<FBox2D> BlockersNow;
	uint32 ActiveId = 0;
	TMap<uint32, float> Hover;
	TArray<TPair<uint32, FBox2D>> ButtonsNow, ButtonsLast;

	// tooltip of this frame
	bool bTooltip = false;
	FBox2D TooltipAnchor = FBox2D(ForceInit);
	FString TooltipTitle;
	TArray<FString> TooltipLines;

	// screens
	EVLScreen Base = EVLScreen::None;   // None (playing), Main, Pause, End
	EVLScreen Sub = EVLScreen::None;    // NewGame, Controls, Settings, or None; bConfirm over it
	bool bConfirm = false;
	EConfirm Confirm = EConfirm::Restart;
	bool bLegend = false;
	bool bBooted = false;
	bool bEndShown = false;
	double StateTime = 0.0;            // real time the state was entered (fades)
	int32 PickMap = 1;
	int32 PickDifficulty = 1;
	/** New Game's DEV MODE switch (the owner, 2026-12-05: dev on every map, one switch instead of a Test World card
	 *  per map). Kept in the settings. */
	bool bPickDev = false;
	float PendingScale = 1.f;
	bool bSettingsDirty = false;
	bool bLookSpeedDirty = false;      // (the Mouse sensitivity slider moved: saved once it is let go)
	float MasterVolume = 1.f;
	double RecruitFlashTime = -10.0;
	bool bRecruitAccepted = false;
	int32 LastSlotClicked = -1;
	double LastSlotClickTime = -10.0;
	FBox2D MapRect = FBox2D(ForceInit);
	FBox2D PlatoonRect = FBox2D(ForceInit);     // the platoon panel as drawn this frame (the hero view's help line keeps clear of it)
	FBox2D TopBarRect = FBox2D(ForceInit);
	FBox2D MapWorld = FBox2D(ForceInit);
	/** The minimap's "up" as a world yaw: the default camera's (AVLKing::GetHomeYaw) snapped to a quarter turn, so the
	 *  map lies as the world is first seen. Fixed for the match: it does not turn with Q / E (the view box does). */
	float MapYaw = 0.f;
	// (for vl.HUD: where the view box's middle and the player's castle were drawn on the minimap, px)
	FVector2D MapViewMid = FVector2D::ZeroVector, MapCastleAt = FVector2D::ZeroVector;
};
