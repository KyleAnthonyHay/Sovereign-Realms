// The Save Game and Load Game screens (over the pause menu; Load Game over the title screen too), and the quicksave
// keys. The saving and loading themselves: UVLSaves (VLSave.*).

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLGraphics.h"
#include "VLMaps.h"
#include "VLSave.h"
#include "Engine/Canvas.h"
#include "Misc/PackageName.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

using namespace VLStyle;

namespace
{
	FString PlayedText(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::FloorToInt(Seconds));
		return S >= 3600 ? FString::Printf(TEXT("%d:%02d:%02d"), S / 3600, (S / 60) % 60, S % 60) : FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	/** A save's map in the table, for its picture: by the level it stores (a package path or a level name), else by the
	 *  map's name as saved; INDEX_NONE (the neutral plate) for a map the table no longer has. */
	int32 SaveMap(const FVLSaveInfo& Info)
	{
		int32 Map = Info.MapPath.IsEmpty() ? INDEX_NONE : VLMaps::Find(Info.MapPath, Info.bTestWorld);
		if (Map == INDEX_NONE && !Info.MapPath.IsEmpty())
		{
			Map = VLMaps::Find(FPackageName::GetShortName(Info.MapPath), Info.bTestWorld);
		}
		if (Map == INDEX_NONE && !Info.MapTitle.IsEmpty())
		{
			Map = VLMaps::FindByWord(Info.MapTitle);
		}
		return Map;
	}
}

void AVLHUD::SaveKeys()
{
	if (!PCtrl || UVLGraphics::DisplayConfirmSeconds() > 0.f || IsTitle())
	{
		return;         // (the title screen takes no shortcut keys)
	}
	if (PCtrl->WasInputKeyJustPressed(EKeys::F5))
	{
		QuickSave(false);
	}
	if (PCtrl->WasInputKeyJustPressed(EKeys::F9))
	{
		QuickSave(true);
	}
}

void AVLHUD::QuickSave(bool bLoad)
{
	// F5: the quicksave, while a match is on (playing, or its pause menu up). F9: the quicksave loaded, from a match or
	// from the title screen. What is refused says why: an alert in a match, the Load Game screen's line otherwise
	UVLSaves* Saves = UVLSaves::Get(this);
	if (!Saves || (!bLoad && Base == EVLScreen::Main))
	{
		return;
	}
	const bool bOk = bLoad ? Saves->Load(UVLSaves::QuickSlot()) : Saves->Save(UVLSaves::QuickSlot());
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: %s: %s"), bLoad ? TEXT("quickload (F9)") : TEXT("quicksave (F5)"), bOk ? TEXT("done") : *Saves->LastMessage);
	Click(!bOk);
}

void AVLHUD::DrawSavesPanel(float CentreX, bool bSave)
{
	// (SaveAsk: a slot's index while its overwrite / load question is up; DeleteAsk + it while its delete question is)
	constexpr int32 DeleteAsk = 100;
	UVLSaves* Saves = UVLSaves::Get(this);
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Saves)
	{
		return;
	}
	// Save Game: the five slots. Load Game: those, the quicksave and the autosave
	TArray<FString> Slots = UVLSaves::AllSlots();
	if (bSave)
	{
		Slots.SetNum(UVLSaves::NumManualSlots);
	}
	const int32 N = Slots.Num();
	// a match here that loading would leave (asked about first)
	const bool bInMatch = Base == EVLScreen::Pause && Battle && Battle->IsPlaying();

	// (2026-12-10) a card a save: its map's picture at the left (square and whole, DrawMapThumb: a click on it the
	// enlarged view, the rest of the row loads or saves as before), then the slot's name and when it was saved, the map and
	// difficulty, the time played and what the kingdom held, one over the other; DELETE at the right. (The first try, a
	// 16:9 band of the picture and 88 tall rows, cut the maps and made the screen bulky.)
	const float DesignW = 860.f, DesignRow = 78.f, DesignGap = 8.f;
	const FFit Fit(*this, FitScale(DesignW, 92.f + N * (DesignRow + DesignGap) + 40.f + 86.f));
	const float W = U(DesignW), RowH = U(DesignRow), Gap = U(DesignGap);
	const float H = U(92.f) + N * (RowH + Gap) + U(40.f) + U(86.f);
	const float X = PanelX(CentreX, W), Y = FMath::RoundToFloat(FMath::Max((View.Y - H) * 0.5f, U(8.f)));
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	Text(bSave ? TEXT("SAVE GAME") : TEXT("LOAD GAME"), X + W * 0.5f, Y + U(22.f), U(26.f), GoldBright, AlignCentre, Bold, U(5.f));
	Rule(X + U(40.f), Y + U(66.f), W - U(80.f));

	float RY = Y + U(88.f);
	for (int32 i = 0; i < N; ++i, RY += RowH + Gap)
	{
		const FVLSaveInfo Info = UVLSaves::GetInfo(Slots[i]);
		const FBox2D Box(FVector2D(X + U(40.f), RY), FVector2D(X + W - U(40.f), RY + RowH));
		const bool bAsking = SaveAsk == i, bAskDelete = SaveAsk == DeleteAsk + i;
		// a slot can always be saved to; only one with a save that this game reads can be loaded
		const bool bEnabled = bSave || Info.CanLoad();
		// a filled slot's DELETE, at the row's right end (its press is taken before the row's own)
		const float Pad = U(18.f), BtnH = U(40.f);
		const float BtnY = FMath::RoundToFloat(Box.Min.Y + (RowH - BtnH) * 0.5f);
		const FBox2D DelBox(FVector2D(Box.Max.X - Pad - U(104.f), BtnY + U(3.f)), FVector2D(Box.Max.X - Pad, BtnY + BtnH - U(3.f)));
		const bool bCanDelete = Info.bExists && !bAsking && !bAskDelete;
		const FBtn Del = bCanDelete ? Button(DelBox, VLId::Screen + 50 + i, true) : FBtn();
		// the picture: the save's map (a map no longer in the game: the neutral plate; an empty slot: an empty frame). Its
		// press is taken before the row's own too: it opens the enlarged view, never loads or saves
		const float In = U(8.f), PicS = RowH - 2.f * In;
		const FBox2D PicBox(FVector2D(Box.Min.X + In, Box.Min.Y + In), FVector2D(Box.Min.X + In + PicS, Box.Min.Y + In + PicS));
		const int32 Map = Info.bExists ? SaveMap(Info) : INDEX_NONE;
		const FBtn P = Map != INDEX_NONE && !bAsking && !bAskDelete ? MapPicButton(Map, PicBox, VLId::MapPic + 200 + i) : FBtn();
		const FBtn B = bAsking || bAskDelete ? FBtn() : Button(Box, VLId::Screen + 40 + i, bEnabled);
		ButtonFrame(Box, B, bEnabled || bAskDelete, bAsking || bAskDelete);
		const FLinearColor Name = !bEnabled && !bAskDelete ? A(DimInk, 0.8f) : FMath::Lerp(Parchment, GoldBright, FMath::Max(B.Hot, bAsking || bAskDelete ? 1.f : 0.f));
		const bool bLit = B.bHover || bAsking || bAskDelete;
		if (Info.bExists)
		{
			DrawMapPicture(Map, PicBox, P, B.bHover, !bEnabled ? 0.55f : (bLit ? 1.f : 0.85f), bAsking || bAskDelete ? GoldBright : FLinearColor(0.f, 0.f, 0.f, 0.6f));
		}
		else
		{
			Outline(PicBox, A(HairlineDim, 0.35f), FMath::Max(1.f, U(1.f)));      // (an empty slot: a faint frame where its picture would be)
		}
		if (P.bClicked)
		{
			Click();
			OpenMapView(Map, 0, FString::Printf(TEXT("%s, saved %s\n%s  ·  %s played  ·  %d gold  ·  %d food  ·  %d troops"), *UVLSaves::SlotTitle(Slots[i]), *UVLSaves::DateText(Info.SavedAt),
				UVLBattle::DifficultyName(Info.Difficulty), *PlayedText(Info.Clock), Info.Gold, Info.Food, Info.Pop));
		}
		const float TX = PicBox.Max.X + U(18.f);
		// the slot's name, small, over the rest
		Text(UVLSaves::SlotTitle(Slots[i]).ToUpper(), TX, Box.Min.Y + U(8.f), U(13.f), Name, AlignLeft, Bold, U(1.5f));
		const float Line2 = Box.Min.Y + U(27.f), Line3 = Box.Min.Y + U(51.f);
		if (bAskDelete)
		{
			// "Delete Realm v3 · Normal, 4:20 played?" (the slot's name is over it)
			const FString What = UVLSaves::Describe(Info);
			int32 Colon = INDEX_NONE;
			What.FindChar(TEXT(':'), Colon);
			const float BW = U(130.f), BG = U(10.f);
			const FBox2D No(FVector2D(Box.Max.X - Pad - BW, BtnY), FVector2D(Box.Max.X - Pad, BtnY + BtnH));
			const FBox2D Yes(FVector2D(No.Min.X - BG - BW, BtnY), FVector2D(No.Min.X - BG, BtnY + BtnH));
			TextIn(FBox2D(FVector2D(TX, Line2), FVector2D(Yes.Min.X - U(12.f), Line2 + U(24.f))), FString::Printf(TEXT("Delete %s?"), Info.MapTitle.IsEmpty() || Colon == INDEX_NONE ? *What : *What.Mid(Colon + 2)), U(15.f), Amber, AlignLeft);
			if (MenuButton(Yes, VLId::Screen + 57, TEXT("DELETE"), true, true))
			{
				SaveAsk = INDEX_NONE;
				Saves->Delete(Slots[i]);
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: %s deleted from the %s screen"), *UVLSaves::SlotTitle(Slots[i]), bSave ? TEXT("Save Game") : TEXT("Load Game"));
			}
			else if (MenuButton(No, VLId::Screen + 58, TEXT("CANCEL")))
			{
				SaveAsk = INDEX_NONE;
			}
			continue;
		}
		if (bAsking)
		{
			// the question, in the row's own place: written over (Save), or the match in progress left (Load)
			const FString Ask = bSave ? FString(TEXT("Write over this save?")) : FString(TEXT("Load it? What is not saved will be lost."));
			const float BW = U(170.f), BG = U(10.f);
			const FBox2D No(FVector2D(Box.Max.X - Pad - BW, BtnY), FVector2D(Box.Max.X - Pad, BtnY + BtnH));
			const FBox2D Yes(FVector2D(No.Min.X - BG - BW, BtnY), FVector2D(No.Min.X - BG, BtnY + BtnH));
			TextIn(FBox2D(FVector2D(TX, Line2), FVector2D(Yes.Min.X - U(12.f), Line2 + U(24.f))), Ask, U(16.f), Amber, AlignLeft);
			if (MenuButton(Yes, VLId::Screen + 47, bSave ? TEXT("OVERWRITE") : TEXT("LOAD"), true, true))
			{
				SaveAsk = INDEX_NONE;
				if (bSave) { Saves->Save(Slots[i], nullptr, true); }
				else { Saves->Load(Slots[i]); }
			}
			else if (MenuButton(No, VLId::Screen + 48, TEXT("CANCEL")))
			{
				SaveAsk = INDEX_NONE;
			}
			continue;
		}
		if (!Info.bExists)
		{
			Text(TEXT("Empty"), TX, Line2 + U(2.f), U(16.f), A(DimInk, 0.85f));
		}
		else
		{
			// its map and difficulty over the time played and what the kingdom held; when it was saved on the right of the
			// slot's name
			const FString Head = Info.MapTitle.IsEmpty() ? FString(TEXT("Unreadable save")) : FString::Printf(TEXT("%s  ·  %s"), *Info.MapTitle, UVLBattle::DifficultyName(Info.Difficulty));
			Text(Head, TX, Line2, U(17.f), bEnabled ? Parchment : A(Parchment, 0.6f), AlignLeft, Bold);
			if (!Info.Problem.IsEmpty())
			{
				Text(Info.Problem, TX, Line3, U(14.f), Amber);
			}
			else
			{
				Text(FString::Printf(TEXT("%s played  ·  %d gold  ·  %d food  ·  %d troops"), *PlayedText(Info.Clock), Info.Gold, Info.Food, Info.Pop), TX, Line3, U(14.f), DimInk);
			}
			TextIn(FBox2D(FVector2D(DelBox.Min.X - U(260.f), Box.Min.Y + U(4.f)), FVector2D(DelBox.Min.X - U(14.f), Box.Min.Y + U(28.f))), UVLSaves::DateText(Info.SavedAt), U(14.f), bEnabled ? A(Parchment, 0.9f) : DimInk, AlignRight);
			// DELETE (or the Delete key over the row): asked first
			ButtonFrame(DelBox, Del, true, false);
			TextIn(DelBox, TEXT("DELETE"), U(13.f), FMath::Lerp(A(Parchment, 0.75f), GoldBright, Del.Hot), AlignCentre, Bold, U(1.f));
			if (Del.bClicked || ((B.bHover || Del.bHover) && PCtrl && PCtrl->WasInputKeyJustPressed(EKeys::Delete)))
			{
				Click();
				SaveAsk = DeleteAsk + i;
				continue;
			}
		}
		if (!B.bClicked)
		{
			continue;
		}
		Click();
		if (bSave)
		{
			if (Info.bExists) { SaveAsk = i; }                      // a save is there: asked first
			else { Saves->Save(Slots[i], nullptr, true); }
		}
		else if (bInMatch) { SaveAsk = i; }                          // a match is on: asked first
		else { Saves->Load(Slots[i]); }
	}
	// what the last save or load said (for a few seconds), else what the screen does
	const bool bSaid = Now - Saves->LastMessageAt < 6.0 && !Saves->LastMessage.IsEmpty();
	const FString Line = bSaid ? Saves->LastMessage
		: (bSave ? FString(TEXT("F5 quicksaves at any time; the game also saves itself every few minutes. DELETE (or the Delete key) removes a save."))
			: FString(IsTitle() ? TEXT("DELETE (or the Delete key) removes a save. Saves are kept in Saved/SaveGames.")
				: TEXT("F9 loads the quicksave. DELETE (or the Delete key) removes a save. Saves are kept in Saved/SaveGames.")));
	Text(Line, X + W * 0.5f, RY + U(6.f), U(14.f), bSaid ? (Saves->bLastFailed ? Amber : GoldBright) : DimInk, AlignCentre);
	const float BW = U(220.f);
	if (MenuButton(FBox2D(FVector2D(X + (W - BW) * 0.5f, Y + H - U(74.f)), FVector2D(X + (W + BW) * 0.5f, Y + H - U(24.f))), VLId::Screen + 49, TEXT("BACK")))
	{
		OpenSub(EVLScreen::None);
	}
}
