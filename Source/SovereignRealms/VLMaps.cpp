#include "VLMaps.h"
#include "SovereignRealms.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "UnrealClient.h"

// ================================================================================================================
// THE MAPS
//
// To add a map:
//   1. Append ONE line at the end of GMaps below (never insert or reorder: a map's index is its place here, and the
//      player's settings keep indices). Fill in:
//        Key        short lower-case id, unique: "islands". It names the picture and is the word for vl.Map.
//        Path       the level package: TEXT("/Game/Maps/L_Islands")
//        Name       what the player reads: TEXT("The Shattered Isles")
//        Note       one line for the New Game card: what is special about the map
//        AIData     the SourceArt/<file>.json stem the enemy AI reads markers from in the editor, or nullptr
//        Kind       EVLMapKind::Battle (New Game and multiplayer), Sandbox (New Game only), Test (not shown: the same
//                   level opened with ?TestWorld=1, UVLBattle::SetupTestWorld, the dev tools; New Game's DEV MODE does
//                   it for any battle map) or Preview (New Game's PREVIEWS section: opened with ?Preview=1, no match,
//                   the free camera of VLPreview.h; its showcase view is the level's RefCam / Postcard camera)
//        MenuOrder  where it stands in its New Game section (the battles are 10..100 now; take the next free tens;
//                   the previews 2010 ...). The section: Preview kind, else the generation (VLMaps::SectionOf; Lanternwick Vale: NEW)
//        Gen        the generation: 2 for a new map (the Water System's water, wading: Docs/UE59/WATER_GEN2.md). The table's
//                   1 are the maps older than Haven Sound, its 0 Haven Sound: none of them changes (Lanternwick Vale was 0
//                   until the map refresh of 2026-12-10 gave it the new water: Docs/UE59/MAP_REFRESH.md)
//   2. Add the level to Config/DefaultGame.ini: +MapsToCook=(FilePath="/Game/Maps/L_Islands")
//      (a preview too: a level not in MapsToCook is not in the packaged game)
//   3. Take its sky-view picture (the editor closed, the editor target built):
//        powershell -ExecutionPolicy Bypass -File Tools\windows\map_thumbnails.ps1 -Maps islands
//      It opens the map, frames its whole ground from straight above with no interface, writes
//      SourceArt/UI/MapThumbs/T_MapThumb_islands.png and imports it as /Game/Voxel/UI/MapThumbs/T_MapThumb_islands
//      (cooked with the rest of /Game/Voxel). Commit both. Without a picture the card shows the name only.
//      No -Maps: every map's picture is taken again. A preview's picture is its showcase view (the level opened as a
//      preview, `vl.Preview shot`), not the sky view.
// ================================================================================================================

namespace
{
	const FVLMap GMaps[] =
	{
		//  Key           Path                        Name                Note                                                              AIData       Kind                 MenuOrder  Gen
		{ TEXT("realmv2"),   TEXT("/Game/Maps/L_RealmV2"),   TEXT("Stormcrag"),       TEXT("The great battle: a mountain, two rivers, five mines, the ruins."),       TEXT("realmv2"),  EVLMapKind::Battle,  20, 1 },
		{ TEXT("realm"),     TEXT("/Game/Maps/L_Realm"),     TEXT("Kingsford"),       TEXT("The battle: two kingdoms with a river and a bridge between."),        TEXT("realm"),    EVLMapKind::Battle,  10, 1 },
		{ TEXT("flatlands"), TEXT("/Game/Maps/L_Flatlands"), TEXT("Proving Grounds"), TEXT("Every building side by side, to look at and try out."),              nullptr,          EVLMapKind::Sandbox, 900, 1 },
		{ TEXT("highlands"), TEXT("/Game/Maps/L_Highlands"), TEXT("Crownfall"),       TEXT("The bigger battle: bluffs, a gorge, the Crown."),                     TEXT("highland"), EVLMapKind::Battle,  40, 1 },
		{ TEXT("test"),      TEXT("/Game/Maps/L_RealmV2"),   TEXT("Stormcrag Test World"), TEXT("Both sides start maxed out, on Stormcrag. Dev tools: F10."),      TEXT("realmv2"),  EVLMapKind::Test,    990, 1 },
		{ TEXT("realmv3"),   TEXT("/Game/Maps/L_RealmV3"),   TEXT("Twinhold Isle"),   TEXT("The tight island: two plateaus, one pass, the basin's two mines."),  TEXT("realmv3"),  EVLMapKind::Battle,  30, 1 },
		{ TEXT("stonebridge"), TEXT("/Game/Maps/L_StonebridgeVale"), TEXT("Stonebridge Vale"), TEXT("The river valley: four stone bridges, one gold mine in the middle, a harbour each."), TEXT("stonebridgevale"), EVLMapKind::Battle, 50, 1 },
		{ TEXT("sunderedisles"), TEXT("/Game/Maps/L_SunderedIsles"), TEXT("Sundered Isles"), TEXT("The naval battle: two cliff isles, a harbour each; the island's one gold mine only by ship."), TEXT("sunderedisles"), EVLMapKind::Battle, 60, 1 },
		{ TEXT("havensound"), TEXT("/Game/Maps/L_HavenSound"), TEXT("Haven Sound"), TEXT("The sea map: two village islands, a harbour and a cove each; three mine isles across open water."), TEXT("havensound"), EVLMapKind::Battle, 70, 0 },
		{ TEXT("valley"), TEXT("/Game/Maps/L_Valley"), TEXT("Lanternwick Vale"), TEXT("The green valley: a stream, a wooden bridge, the village knoll; three mines in the hillsides."), TEXT("valley"), EVLMapKind::Battle, 80, 2 },     // (generation 2 since the map refresh of 2026-12-10: the Water System's stream, wading, FluidNinja; Docs/UE59/MAP_REFRESH.md)
		{ TEXT("testvalley"), TEXT("/Game/Maps/L_Valley"), TEXT("Lanternwick Vale Test World"), TEXT("Both sides start maxed out, in the Valley. Dev tools: F10."), TEXT("valley"), EVLMapKind::Test, 995, 2 },
		{ TEXT("valley2"), TEXT("/Game/Maps/L_ValleyV2"), TEXT("Lanternwick Falls"), TEXT("The valley's second plan: a waterfall and lake, the river round the ruins' island, three bridges, two quarries."), TEXT("valley2"), EVLMapKind::Battle, 90, 2 },
		{ TEXT("lookmine"), TEXT("/Game/Maps/L_LookMine"), TEXT("Quarry Look Test"), TEXT("The redesign's first look test: a small quarry and mine entrance."), nullptr, EVLMapKind::Preview, 2040, 2 },     // (a Sandbox until 2026-12-09)
		{ TEXT("highcliff"), TEXT("/Game/Maps/L_Highcliff"), TEXT("Highcliff Reach"), TEXT("Tall cliff plateaus over a river to the sea: the mountain lake and its falls, Keep Rock's ruins, two arch bridges, four mines, a harbour each on the bay."), TEXT("highcliff"), EVLMapKind::Battle, 100, 2, true, false, -1.f, 10.f },     // (wading in the sea only, its surface at 0: the rivers stay shut; the owner, 2026-12-09 and 12-10)
		{ TEXT("perazim"), TEXT("/Game/Maps/L_Perazim"), TEXT("Baal-Perazim"), TEXT("Where the LORD broke through: twin peaks over the sea, a long bridge across the gorge, the falls, five mines, a pier in the south."), TEXT("perazim"), EVLMapKind::Battle, 110, 2, true, false, -1.f, 1.e9f, 110.f },     // (the owner's marked concept, 2026-12-11: Docs/UE59/PERAZIM.md; it wades its river and its shores)
		// the previews (the owner, 2026-12-09): levels to look at with the free camera, no match (VLPreview.h)
		{ TEXT("town"), TEXT("/Game/Maps/L_Town"), TEXT("The Island Village"), TEXT("The first sandbox's island town: the keep and its yards, the farms and windmill, the stream's falls, the dock."), nullptr, EVLMapKind::Preview, 2010, 1, true, true, 548.f },     // (removed 2026-11-22, back from 4f34e1ab^; its coast as built; the golden light of the owner's picture)
		{ TEXT("seacliff"), TEXT("/Game/RefScenes/L_Ref_SeaCliff"), TEXT("Sea-Cliff Headland"), TEXT("Reference scene: a headland of stacked rock beds over a surf-white sea, low gold sun."), nullptr, EVLMapKind::Preview, 2020, 0 },
		{ TEXT("canyon"), TEXT("/Game/RefScenes/L_Ref_Canyon"), TEXT("The Canyon"), TEXT("Reference scene: mossy stepped walls, a blue river with rapids, light through a broken ceiling."), nullptr, EVLMapKind::Preview, 2030, 0 },
		// (new maps here, one line each)
	};

	/** "L_RealmV2" from "/Game/Maps/L_RealmV2", "/Game/Maps/UEDPIE_0_L_RealmV2", "UEDPIE_0_L_RealmV2" ... */
	FString LevelName(const FString& Level)
	{
		FString Name = FPackageName::GetShortName(UWorld::RemovePIEPrefix(Level));
		if (Name.StartsWith(TEXT("UEDPIE_")))
		{
			// (a bare level name: RemovePIEPrefix wants a package path)
			int32 Under = INDEX_NONE;
			if (Name.Mid(7).FindChar(TEXT('_'), Under))
			{
				Name = Name.Mid(7 + Under + 1);
			}
		}
		return Name;
	}

	FString Squashed(const FString& S)
	{
		return S.Replace(TEXT(" "), TEXT("")).ToLower();
	}

	/** The sky view of the map picture (Tools\windows\map_thumbnails.ps1): straight down over the middle of the level's
	 *  ground (UVLGrid's bounds), north up, the square of the ground's larger side just inside the view's shorter side;
	 *  the interface and the fog of war off. vl.Shot then takes it. */
	FAutoConsoleCommandWithWorldAndArgs CmdMapView(TEXT("vl.MapView"), TEXT("vl.MapView [Margin 1.03] [FOV 30]: the whole map from straight above, north up, no interface (the map pictures: Tools/windows/map_thumbnails.ps1)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AVLKing* King = World ? Cast<AVLKing>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
			const UVLGrid* Grid = UVLGrid::Get(World);
			if (!King || !Grid || !Grid->IsBuilt())
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("mapview: no king or no ground grid on this level"));
				return;
			}
			const float Margin = Args.Num() > 0 ? FMath::Max(0.5f, FCString::Atof(*Args[0])) : 1.03f;
			const float FOV = Args.Num() > 1 ? FMath::Clamp(FCString::Atof(*Args[1]), 5.f, 120.f) : 30.f;
			const FBox2D Ground = Grid->GetBounds();
			const FVector2D C = Ground.GetCenter();
			const float Half = 0.5f * FMath::Max(Ground.GetSize().X, Ground.GetSize().Y) * Margin;
			float Aspect = 16.f / 9.f;
			if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
			{
				const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
				Aspect = Size.Y > 0 ? float(Size.X) / float(Size.Y) : Aspect;
			}
			// (FOV is the horizontal angle: the shorter side's half angle is what must take Half)
			const float TanH = FMath::Tan(FMath::DegreesToRadians(FOV * 0.5f));
			const float TanShort = Aspect >= 1.f ? TanH / Aspect : TanH;
			const float Eye = Half / TanShort;
			// (+X east; north is -Y, so the view looks down with its top towards -Y: yaw -90)
			King->SetFreeCamera(FVector(C.X, C.Y, Eye), FRotator(-89.9f, -90.f, 0.f), FOV);
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0))
			{
				// (the camera's own aspect is the window's: else, the view keeping its vertical angle, FOV would be the
				// width of a 16:9 view, not of this one)
				if (const ACameraActor* Cam = Cast<ACameraActor>(PC->GetViewTarget()); Cam && Cam->GetCameraComponent())
				{
					Cam->GetCameraComponent()->SetAspectRatio(Aspect);
				}
				if (PC->GetHUD())
				{
					PC->GetHUD()->bShowHUD = false;
				}
			}
			if (IConsoleVariable* Fog = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.Fog")))
			{
				Fog->Set(0, ECVF_SetByConsole);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("mapview: %s ground (%.0f %.0f)..(%.0f %.0f) m, eye %.0f m up, FOV %.0f, aspect %.3f"), *World->GetMapName(),
				Ground.Min.X / 100.f, Ground.Min.Y / 100.f, Ground.Max.X / 100.f, Ground.Max.Y / 100.f, Eye / 100.f, FOV, Aspect);
		}));

	FAutoConsoleCommand CmdMaps(TEXT("vl.Maps"), TEXT("vl.Maps: the map table in the log (index, key, kind, level, name)"),
		FConsoleCommandDelegate::CreateLambda([]() { VLMaps::LogAll(); }));
}

int32 VLMaps::Num()
{
	return UE_ARRAY_COUNT(GMaps);
}

const FVLMap& VLMaps::Get(int32 Index)
{
	return GMaps[FMath::Clamp(Index, 0, Num() - 1)];
}

int32 VLMaps::Find(const FString& Level, bool bTestWorld)
{
	const FString Name = LevelName(Level);
	int32 Any = INDEX_NONE;
	for (int32 i = 0; i < Num(); ++i)
	{
		if (LevelName(GMaps[i].Path).Equals(Name, ESearchCase::IgnoreCase))
		{
			if ((GMaps[i].Kind == EVLMapKind::Test) == bTestWorld)
			{
				return i;
			}
			Any = Any == INDEX_NONE ? i : Any;
		}
	}
	return Any;
}

int32 VLMaps::FindByWord(const FString& Word)
{
	const FString W = Squashed(Word);
	if (W.IsEmpty())
	{
		return INDEX_NONE;
	}
	for (int32 i = 0; i < Num(); ++i)
	{
		if (W == GMaps[i].Key)
		{
			return i;
		}
	}
	for (int32 i = 0; i < Num(); ++i)
	{
		if (FString(GMaps[i].Key).StartsWith(W))
		{
			return i;
		}
	}
	for (int32 i = 0; i < Num(); ++i)
	{
		if (Squashed(GMaps[i].Name).StartsWith(W) || Squashed(GMaps[i].Name).StartsWith(TEXT("the") + W))
		{
			return i;
		}
	}
	return INDEX_NONE;
}

TArray<int32> VLMaps::InMenuOrder()
{
	TArray<int32> Order;
	for (int32 i = 0; i < Num(); ++i)
	{
		Order.Add(i);
	}
	Order.StableSort([](int32 A, int32 B) { return GMaps[A].MenuOrder < GMaps[B].MenuOrder; });
	return Order;
}

FString VLMaps::ThumbObjectPath(int32 Index)
{
	const FVLMap& M = Get(Index);
	const TCHAR* Key = M.Key;
	if (M.Kind == EVLMapKind::Test)
	{
		const int32 Own = Find(M.Path, false);
		Key = Own != INDEX_NONE ? GMaps[Own].Key : Key;
	}
	return FString::Printf(TEXT("/Game/Voxel/UI/MapThumbs/T_MapThumb_%s.T_MapThumb_%s"), Key, Key);
}

FVector2D VLMaps::GroundSize(int32 Index)
{
	// (2026-12-10) each level's ground as vl.MapView framed it for its picture (Tools\windows\map_thumbnails.ps1 logs
	// "mapview: <level> ground (x0 y0)..(x1 y1) m" to Saved/Logs/map_thumbnails.log), by level: a level whose ground
	// changes size gets its line here measured again. The enlarged map view shows it.
	struct FSize { const TCHAR* Level; float X, Y; };
	static const FSize Sizes[] =
	{
		{ TEXT("L_RealmV2"), 780.f, 780.f },            { TEXT("L_Realm"), 427.f, 425.f },
		{ TEXT("L_Flatlands"), 233.f, 104.f },          { TEXT("L_Highlands"), 553.f, 548.f },
		{ TEXT("L_RealmV3"), 620.f, 620.f },            { TEXT("L_StonebridgeVale"), 620.f, 620.f },
		{ TEXT("L_SunderedIsles"), 700.f, 700.f },      { TEXT("L_HavenSound"), 980.f, 980.f },
		{ TEXT("L_Valley"), 640.f, 645.f },             { TEXT("L_ValleyV2"), 640.f, 640.f },
		{ TEXT("L_Highcliff"), 561.f, 561.f },                { TEXT("L_Perazim"), 720.f, 720.f },
	};
	const FString Level = FPackageName::GetShortName(Get(Index).Path);
	for (const FSize& S : Sizes)
	{
		if (Level == S.Level)
		{
			return FVector2D(S.X, S.Y);
		}
	}
	return FVector2D::ZeroVector;
}

int32 VLMaps::GenOf(const UWorld* World)
{
	const int32 Index = World ? Find(World->GetMapName()) : INDEX_NONE;
	return Index != INDEX_NONE ? GMaps[Index].Gen : 0;
}

bool VLMaps::Wades(const UWorld* World)
{
	const int32 Index = World ? Find(World->GetMapName()) : INDEX_NONE;
	return Index != INDEX_NONE && GMaps[Index].Gen == 2 && GMaps[Index].bWade;
}

float VLMaps::WadeTop(const UWorld* World)
{
	const int32 Index = World ? Find(World->GetMapName()) : INDEX_NONE;
	return Index != INDEX_NONE ? GMaps[Index].WadeTop : 1.e9f;
}

float VLMaps::WadeDepth(const UWorld* World)
{
	const int32 Index = World ? Find(World->GetMapName()) : INDEX_NONE;
	return Index != INDEX_NONE ? GMaps[Index].WadeDepth : -1.f;
}

bool VLMaps::AsBuilt(const UWorld* World)
{
	const int32 Index = World ? Find(World->GetMapName()) : INDEX_NONE;
	return Index != INDEX_NONE && GMaps[Index].bAsBuilt;
}

EVLMapSection VLMaps::SectionOf(int32 Index)
{
	const FVLMap& M = Get(Index);
	if (M.Kind == EVLMapKind::Preview)
	{
		return EVLMapSection::Previews;
	}
	// (the owner, 2026-12-09: "Lanternwick is a part of the new maps") shown with the new maps, its generation (0: its
	// water and its rules) left as it is
	if (FCString::Strcmp(M.Key, TEXT("valley")) == 0 || FCString::Strcmp(M.Key, TEXT("testvalley")) == 0)
	{
		return EVLMapSection::New;
	}
	return M.Gen == 2 ? EVLMapSection::New : EVLMapSection::Old;
}

const TCHAR* VLMaps::SectionName(EVLMapSection Section)
{
	switch (Section)
	{
	case EVLMapSection::New: return TEXT("NEW MAPS");
	case EVLMapSection::Previews: return TEXT("PREVIEWS");
	default: return TEXT("OLD MAPS");
	}
}

void VLMaps::LogAll()
{
	static const TCHAR* Kinds[] = { TEXT("battle"), TEXT("sandbox"), TEXT("test"), TEXT("preview") };
	for (int32 i = 0; i < Num(); ++i)
	{
		const FVLMap& M = GMaps[i];
		UE_LOG(LogSovereignRealms, Log, TEXT("map %d: %s %s %s \"%s\" gen %d"), i, M.Key, Kinds[uint8(M.Kind)], M.Path, M.Name, M.Gen);
	}
}
