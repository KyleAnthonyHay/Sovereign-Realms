// The game's maps: ONE table (VLMaps.cpp) that the menus, saves, multiplayer, the enemy AI's map data and the
// thumbnail tool all read.
#pragma once

#include "CoreMinimal.h"

class UWorld;

/** What a map is for: a battle (New Game, and the maps a multiplayer host can pick), a sandbox (New Game only), or a test
 *  set-up (a battle map with both sides maxed out and the dev tools, VLDevTools.h: for saves and vl.Map. New Game does
 *  not show these as cards: its DEV MODE switch opens any battle map so, AVLHUD::OpenMatch). */
enum class EVLMapKind : uint8
{
	Battle,
	Sandbox,
	Test,
	/** A level to look at, not to play (the owner, 2026-12-09): New Game's PREVIEWS section. It opens with ?Preview=1:
	 *  no match, no kingdoms, no interface but a small help panel, and a free camera (VLPreview.h). */
	Preview,
};

/** New Game's three sections (the owner, 2026-12-09: "the old maps, the new maps, and then previews"). */
enum class EVLMapSection : uint8
{
	Old,        // the first generation (Gen 1) and Haven Sound (Gen 0)
	New,        // the second generation (Gen 2) and Lanternwick Vale (Gen 0, shown here: VLMaps::SectionOf)
	Previews,   // EVLMapKind::Preview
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
	/** The map's generation (the owner, 2026-12-09): 1 = first (the maps older than Haven Sound), 2 = second (the maps
	 *  made after Lanternwick Vale: the Water System's water, wading: Docs/UE59/WATER_GEN2.md), 0 = neither (Haven
	 *  Sound and Lanternwick Vale themselves: left as they are). Only generation 2 gets the new water and its rules. */
	int32 Gen = 0;
	/** (2026-12-09, the owner on Highcliff: "disable river travel on that map, so re-add the walls") A second-generation
	 *  map whose units wade (UVLGrid::GetWadeMax: through the rivers on their beds, the strip off a beach). false: no
	 *  wading at all, the water wall on every shore at the waterline as before wading; the rivers are crossed by the
	 *  bridges. (One water sheet carries a map's sea, lakes and rivers alike, and a river's mouth lies at the sea's
	 *  level, so the grid has no clean way to keep a beach's strip and shut the rivers: it is all or nothing.) */
	bool bWade = true;
	/** (2026-12-09, the previews) The level's coast and water as its file has them: no beaches from the shore maker
	 *  (UVLShore: as vl.Shore.On 0) and the water's drawn depth off (UVLWaterLook: as vl.Water.Depth 0). The old island
	 *  town (L_Town) is its own picture only so (README, Haven Sound). */
	bool bAsBuilt = false;
	/** A preview's time of day as it opens (UVLDayNight's seconds of the cycle: 548 golden hour); < 0: midday, the
	 *  level as built. T steps on from it (VLPreview.h). */
	float PreviewTime = -1.f;
	/** (2026-12-10, the owner: "turn wading on at Highcliff Reach's shores") Units wade only in water whose surface is
	 *  at or under this height (cm): Highcliff's sea lies at 0 and its rivers and lake higher, so there the beaches'
	 *  shallows are waded and the rivers stay shut (the owner, 2026-12-09: "disable river travel on that map"). The
	 *  default: every water of the map. */
	float WadeTop = 1.e9f;
	/** (2026-12-11, the owner on Baal-Perazim: "I'd love for the beach to be able to go a little bit deeper in water")
	 *  The deepest water this map's units wade in, cm; < 0: the game's (vl.Wade.Depth, 85). The map's beds are cut for
	 *  it (Tools/redesign/perazim_plan.py, SHORE_BED: the shallows shelve to 1 m over 11.5 m). */
	float WadeDepth = -1.f;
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
	/** The size of the map's ground in metres, as its picture frames it (zero: not measured; a preview has none). */
	FVector2D GroundSize(int32 Index);
	/** The generation (FVLMap::Gen) of the level that world has open; 0 for a level not in the table. */
	int32 GenOf(const UWorld* World);
	/** That world's level is a second-generation map: the Water System's water, wading in shallows and rivers. */
	inline bool IsSecondGen(const UWorld* World) { return GenOf(World) == 2; }
	/** That world's level is a second-generation map whose units wade in its water (FVLMap::bWade). */
	bool Wades(const UWorld* World);
	/** The highest water (its surface, cm) that map's units wade in (FVLMap::WadeTop). */
	float WadeTop(const UWorld* World);
	/** That map's own wading depth, cm (FVLMap::WadeDepth); < 0: none of its own. */
	float WadeDepth(const UWorld* World);
	/** That world's level keeps its coast and water as built (FVLMap::bAsBuilt). */
	bool AsBuilt(const UWorld* World);
	/** The New Game section a map is shown in (a Test entry: its own level's). */
	EVLMapSection SectionOf(int32 Index);
	/** "OLD MAPS", "NEW MAPS", "PREVIEWS". */
	const TCHAR* SectionName(EVLMapSection Section);
	/** A preview: opened with ?Preview=1 (no match, the free camera). */
	inline bool IsPreview(int32 Index) { return Get(Index).Kind == EVLMapKind::Preview; }
	/** One line per map for the log (vl.Maps): index, key, kind, level, name. Tools read it. */
	void LogAll();
}
