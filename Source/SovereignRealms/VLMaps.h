// The game's maps: ONE table (VLMaps.cpp) that the menus, saves, multiplayer, the enemy AI's map data and the
// thumbnail tool all read.
#pragma once

#include "CoreMinimal.h"

/** What a map is for: a battle (New Game, and the maps a multiplayer host can pick), a sandbox (New Game only), or a test
 *  set-up (a battle map with both sides maxed out and the dev tools, VLDevTools.h: for saves and vl.Map. New Game does
 *  not show these as cards: its DEV MODE switch opens any battle map so, AVLHUD::OpenMatch). */
enum class EVLMapKind : uint8
{
	Battle,
	Sandbox,
	Test,
};

/** One map of the table. */
struct FVLMap
{
	/** Its short id, lower case: `vl.Map <Key>`, `Tools\windows\map_thumbnails.ps1 -Maps <Key>`, and its picture
	 *  /Game/Voxel/UI/MapThumbs/T_MapThumb_<Key> (from SourceArt/UI/MapThumbs/T_MapThumb_<Key>.png). */
	const TCHAR* Key;
	/** The level's package: "/Game/Maps/L_RealmV2". Saves store this, so it never changes for a map already out. */
	const TCHAR* Path;
	/** The name the player reads (menus, saves, the pause menu). Free to change: saves look it up from Path. */
	const TCHAR* Name;
	/** The New Game card's line (wrapped, up to three lines). */
	const TCHAR* Note;
	/** The enemy AI's map data in the editor, SourceArt/<AIData>.json (its markers); nullptr: none. */
	const TCHAR* AIData;
	EVLMapKind Kind;
	/** Where it stands in New Game, left to right then down (smaller first; gaps of 10 leave room). */
	int32 MenuOrder;
};

namespace VLMaps
{
	/** How many maps the table has. A map's index (its place in the table) is stable: it is kept in the player's
	 *  settings (the multiplayer host's map) and passed around as a number. */
	int32 Num();
	/** A map by index (clamped to the table). */
	const FVLMap& Get(int32 Index);
	/** The map with this level (a package path or a level name, PIE / streaming prefixes allowed) and, for a level
	 *  that has a Test entry too, the test set-up or not. INDEX_NONE: not in the table. */
	int32 Find(const FString& Level, bool bTestWorld = false);
	/** A map by a word, as vl.Map takes it: its Key ("realmv2"), the start of its Key ("high") or of its Name
	 *  ("stormcrag"), spaces and case ignored. INDEX_NONE: none. */
	int32 FindByWord(const FString& Word);
	/** The indices in New Game's order (MenuOrder). */
	TArray<int32> InMenuOrder();
	/** The picture's object path: a Test entry shows the picture of its level's own entry. */
	FString ThumbObjectPath(int32 Index);
	/** One line per map for the log (vl.Maps): index, key, kind, level, name. Tools read it. */
	void LogAll();
}
