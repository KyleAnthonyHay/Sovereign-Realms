#include "VLShore.h"

#include "SovereignRealms.h"
#include "VLForest.h"
#include "VLGrid.h"
#include "VLMaps.h"
#include "VLRocks.h"
#include "VLTroopShip.h"
#include "VLTroopShipDeck.inl"
#include "VLWaterLook.h"

#include "Async/ParallelFor.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "HAL/ThreadSafeCounter.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"

namespace
{
	constexpr float ShoreCell = 50.f;            // a column of the shore: the voxel ground's block
	constexpr float ShoreCourse = 25.f;          // its height step: the ground's quarter block
	constexpr float Coarse = 200.f;         // the first look at the level, to find the water's edge
	constexpr int32 Band = 4;               // coarse cells each side of the edge sampled finely (8 m)
	constexpr int32 FarBand = 21;           // and this many sampled on every other block (42 m: as far as the shore reaches)
	constexpr float ShoreMargin = 5000.f;        // cm beyond the ground's bounds the shore may reach
	constexpr float Repeat = 400.f;         // cm one tiling texture covers (64 texels of 6.25 cm): the ground's texel grid
	constexpr float LowTop = 100.f;         // land no higher than this over the sea is the shore's own (ledges, rocks, low banks): the beach builds over it
	constexpr float TreadMin = 2.f;         // cells per terrace step at the least (a metre a half-metre rise), where the water is narrow
	constexpr float TreadLow = 4.f;         // on a low bank with room: wide shelves (2 m)
	constexpr float TreadTall = 2.6f;       // on a tall one: a stepped hillside
	constexpr float TreadApart = 1.6f;      // two terrace edges never nearer than this (cells): every step stays one a unit takes
	constexpr int32 MaxSteps = 24;          // (TerraceRim over the beach, in half-metre steps)
	constexpr float TerraceFade = 250.f;    // the last cm under TerraceRim over which the terraces thin out
	constexpr float BeachLeast = 6.f;       // the sand's width (cells; the last three of it wet) at the least,
	constexpr float BeachMost = 20.f;       // and at the most: it wanders between them along the coast, so the waterline winds
	constexpr float WetCells = 4.f;         // the wet band at the waterline (2 m)
	constexpr int32 Rubble = 2;             // at a cliff: two steps of stone at its foot
	constexpr int32 ShoreReach = 80;             // cells from the land the shore can reach at most (40 m)
	constexpr float NarrowShore = 8.f;      // the shore's width (cells) where the water is narrow: a channel, a cove, round an islet
	constexpr float KeepHalf = 22.f;        // cells of open water left to each side of a channel's middle (11 m: a hull's beam and room to turn)
	constexpr int32 RoomLevels[] = { 26, 32, 38, 44, 50, 56, 62, 68, 74, 80, 86, 92, 98, 104 };     // the radii (cells) of open water the sea is measured for
	constexpr int32 TerraceBlur = 28;       // and the terraces thin out over this many toward a mountainside's cliff
	constexpr int32 WidthBlur = 24;         // and the terraces' whole width over this many
	constexpr int32 RimBlur = 10;           // the land's height at the water is evened out over this many cells along the coast
	constexpr float RockShare = 0.3f;       // less grass than this in it: a shore of rock
	constexpr int32 GrassReach = 14;        // the land within this many cells of its edge says whether the bank is grass or rock
	constexpr int32 RoomBlur = 12;          // the room is evened out over this many cells along the coast, so the shore swells and narrows gently
	constexpr int32 IsletCells = 6000;      // high ground of fewer sampled cells than this is an islet: it keeps its cliffs and gets a narrow beach
	constexpr float TaperStart = 6.f;       // the shore's width (cells) right at what it keeps clear of,
	constexpr float TaperRate = 1.5f;       // and how fast it widens away from it
	constexpr float KeepReach = 60.f;       // (cells past a keep distance the taper is measured over)
	constexpr float BerthKeep = 1400.f;     // no shore this near anything paved at the water (a quay, a pier, a dock, a bridge: ships lie alongside them)
	constexpr float ThingKeep = 400.f;      // nor this near anything else standing at the water (a building on the bank, a boat)
	constexpr float RiverKeep = 400.f;      // nor where fresh water, above the sea's level, comes down to it
	constexpr int32 MinLand = 80;           // cells of high ground together that count as land (less: a rock, a ledge)
	constexpr int32 RimReach = 4;           // cells round a cell of the land's edge over which its height is the highest ground
	constexpr int32 TileCells = 52;         // one mesh per 26 m, as the ground's tiles
	constexpr float AOLevel[4] = { 1.f, 0.86f, 0.73f, 0.62f };     // the ground's corner shading for 0..3 occluding neighbours (voxlib.AO_LEVELS)
	constexpr float ShoreFar = -1.0e9f;

	TAutoConsoleVariable<int32> CVarShoreOn(TEXT("vl.Shore.On"), 1, TEXT("1: the maps get their beaches when they open (UVLShore). 0: the coast as the level file has it"));

	enum EKind : uint8 { KNone = 0, KSand, KWet, KTerrace, KRubble };       // (KRubble: stone, at a cliff's foot or as the shelves of a rocky bank)
	enum EClass : uint8 { CNone = 0, CSea, CLow, CHigh, CRiver, CThing, CBerth };

	// the ground's lattice hash (voxlib._hash3 / town_layout.hash2): integers only, so every machine builds the same shore
	uint32 Hash(int64 X, int64 Y, int64 Seed)
	{
		uint64 H = (uint64(X) * 73856093ull) ^ (uint64(Y) * 19349663ull) ^ (uint64(Seed) * 83492791ull);
		H = (H ^ (H >> 13)) * 1274126177ull;
		H ^= H >> 16;
		return uint32(H & 0xFFFFFFu);
	}
	float HashF(int64 X, int64 Y, int64 Seed)
	{
		return Hash(X, Y, Seed) / float(0xFFFFFF);
	}
	/** Smooth value noise on the cell lattice, 0..1, one wave every Period cells. */
	float Noise(int32 X, int32 Y, int32 Period, int32 Seed)
	{
		const int32 X0 = FMath::FloorToInt(float(X) / Period), Y0 = FMath::FloorToInt(float(Y) / Period);
		const float Fx = FMath::SmoothStep(0.f, 1.f, (X - X0 * Period) / float(Period)), Fy = FMath::SmoothStep(0.f, 1.f, (Y - Y0 * Period) / float(Period));
		const float A = HashF(X0, Y0, Seed), B = HashF(X0 + 1, Y0, Seed), C = HashF(X0, Y0 + 1, Seed), D = HashF(X0 + 1, Y0 + 1, Seed);
		return FMath::Lerp(FMath::Lerp(A, B, Fx), FMath::Lerp(C, D, Fx), Fy);
	}

	/** The ground's cell-to-cell tint (voxlib: a jitter of the brightness, a warm / cool shift) on a base colour, linear. */
	FLinearColor Tint(const FLinearColor& Base, int32 X, int32 Y, float Jitter, float Warm, int32 Seed)
	{
		const float B = 1.f + (HashF(X, Y, Seed + 11) - 0.5f) * 2.f * Jitter;
		const float W = (HashF(X, Y, Seed + 97) - 0.5f) * 2.f * Warm;
		return FLinearColor(Base.R * B * (1.f + W), Base.G * B * (1.f + W * 0.35f), Base.B * B * (1.f - W), 1.f);
	}

	/** One tile's mesh as it is built: quads with texture coordinates laid out in world space on the ground's texel grid. */
	struct FShoreMesh
	{
		FMeshDescription MD;
		FStaticMeshAttributes Attr;
		TVertexAttributesRef<FVector3f> Pos;
		TVertexInstanceAttributesRef<FVector3f> Normals, Tangents;
		TVertexInstanceAttributesRef<float> Signs;
		TVertexInstanceAttributesRef<FVector4f> Colors;
		TVertexInstanceAttributesRef<FVector2f> UVs;
		TPolygonGroupAttributesRef<FName> SlotNames;
		TMap<FName, FPolygonGroupID> Groups;
		TArray<FName> Slots;
		int32 Quads = 0;

		FShoreMesh() : Attr(MD)
		{
			Attr.Register();
			Pos = Attr.GetVertexPositions();
			Normals = Attr.GetVertexInstanceNormals();
			Tangents = Attr.GetVertexInstanceTangents();
			Signs = Attr.GetVertexInstanceBinormalSigns();
			Colors = Attr.GetVertexInstanceColors();
			UVs = Attr.GetVertexInstanceUVs();
			SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
		}

		FPolygonGroupID Group(FName Slot)
		{
			if (const FPolygonGroupID* G = Groups.Find(Slot))
			{
				return *G;
			}
			const FPolygonGroupID G = MD.CreatePolygonGroup();
			SlotNames[G] = Slot;
			Groups.Add(Slot, G);
			Slots.Add(Slot);
			return G;
		}

		/** A quad of four corners (cm, world), its normal, the texture's u and v axes, a colour at each corner. */
		void Quad(const FVector3f P[4], const FVector3f& N, const FVector3f& U, const FVector3f& V, const FLinearColor C[4], FName Slot)
		{
			// the engine takes a triangle's normal as (P2 - P0) x (P1 - P0): the corners go round so that it comes out along N
			static const int32 Fwd[4] = { 0, 1, 2, 3 }, Back[4] = { 0, 3, 2, 1 };
			const int32* Order = FVector3f::DotProduct(FVector3f::CrossProduct(P[2] - P[0], P[1] - P[0]), N) >= 0.f ? Fwd : Back;
			const FPolygonGroupID G = Group(Slot);
			FVertexInstanceID I[4];
			for (int32 k = 0; k < 4; ++k)
			{
				const int32 c = Order[k];
				const FVertexID Vtx = MD.CreateVertex();
				Pos[Vtx] = P[c];
				I[k] = MD.CreateVertexInstance(Vtx);
				Normals[I[k]] = N;
				Tangents[I[k]] = U;
				Signs[I[k]] = 1.f;
				Colors[I[k]] = FVector4f(C[c].R, C[c].G, C[c].B, 1.f);
				UVs.Set(I[k], 0, FVector2f(FVector3f::DotProduct(P[c], U) / Repeat, FVector3f::DotProduct(P[c], V) / Repeat));
			}
			const FVertexInstanceID Tri1[3] = { I[0], I[1], I[2] }, Tri2[3] = { I[0], I[2], I[3] };
			MD.CreateTriangle(G, Tri1);
			MD.CreateTriangle(G, Tri2);
			++Quads;
		}

		/** An axis-aligned face of a block: Axis 0 x, 1 y, 2 z; Sign which way it looks; at coordinate At along the axis,
		 *  spanning A0..A1 and B0..B1 on the other two axes (the lower of them first: y and z for an x face, x and z for a
		 *  y face, x and y for a top). The corners' colours in the order (A0,B0) (A1,B0) (A1,B1) (A0,B1). */
		void Face(int32 Axis, int32 Sign, float At, float A0, float A1, float B0, float B1, const FLinearColor C[4], FName Slot)
		{
			FVector3f P[4];
			const float As[4] = { A0, A1, A1, A0 }, Bs[4] = { B0, B0, B1, B1 };
			for (int32 k = 0; k < 4; ++k)
			{
				P[k] = Axis == 0 ? FVector3f(At, As[k], Bs[k]) : (Axis == 1 ? FVector3f(As[k], At, Bs[k]) : FVector3f(As[k], Bs[k], At));
			}
			FVector3f N = FVector3f::ZeroVector;
			N[Axis] = float(Sign);
			// the ground's texture axes: along x and y on a top; along the face and DOWN on a side (the textures' tops,
			// the grass's green band, point up)
			const FVector3f U = Axis == 0 ? FVector3f(0.f, 1.f, 0.f) : FVector3f(1.f, 0.f, 0.f);
			const FVector3f V = Axis == 2 ? FVector3f(0.f, 1.f, 0.f) : FVector3f(0.f, 0.f, -1.f);
			Quad(P, N, U, V, C, Slot);
		}
	};

	/** A 50 cm column of the shore. */
	struct FColumn
	{
		float Top = ShoreFar;        // its top, or ShoreFar: no column here
		float Ground = ShoreFar;     // the level's own ground under it (what the column stands in), on the course grid
		uint8 Kind = KNone;
		uint8 Dry = 0;               // on the sand: how far up the beach it lies (255 against the land, 0 at the wet band)
	};

	/** A distance transform (cells) from the cells where Src is set: each cell takes the nearest source its neighbours
	 *  know of and measures the straight line to it (so the distances are round, not eight-sided), with that source's
	 *  index in Near. Beyond Limit cells the distance is left at Limit + 1. */
	void Distance(const TArray<uint8>& Src, int32 DimX, int32 DimY, float Limit, TArray<float>& D, TArray<int32>* OutNear)
	{
		const int32 N = DimX * DimY;
		TArray<int32> Own;
		TArray<int32>& Near = OutNear ? *OutNear : Own;
		D.SetNumUninitialized(N);
		Near.SetNumUninitialized(N);
		for (int32 i = 0; i < N; ++i)
		{
			D[i] = Src[i] ? 0.f : Limit + 1.f;
			Near[i] = Src[i] ? i : INDEX_NONE;
		}
		auto Relax = [&](int32 x, int32 y, int32 dx, int32 dy)
		{
			const int32 nx = x + dx, ny = y + dy;
			if (nx < 0 || ny < 0 || nx >= DimX || ny >= DimY)
			{
				return;
			}
			const int32 s = Near[ny * DimX + nx];
			if (s == INDEX_NONE)
			{
				return;
			}
			const int32 i = y * DimX + x;
			const float Sx = float(x - s % DimX), Sy = float(y - s / DimX);
			const float Dist = FMath::Sqrt(Sx * Sx + Sy * Sy);
			if (Dist < D[i] && Dist <= Limit)
			{
				D[i] = Dist;
				Near[i] = s;
			}
		};
		for (int32 y = 0; y < DimY; ++y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				Relax(x, y, -1, 0); Relax(x, y, 0, -1); Relax(x, y, -1, -1); Relax(x, y, 1, -1);
			}
		}
		for (int32 y = DimY - 1; y >= 0; --y)
		{
			for (int32 x = DimX - 1; x >= 0; --x)
			{
				Relax(x, y, 1, 0); Relax(x, y, 0, 1); Relax(x, y, 1, 1); Relax(x, y, -1, 1);
			}
		}
	}

	/** The nearest multiple of the course at or under a height (the ground's own voxel grid). */
	float Snap(float Z)
	{
		return FMath::FloorToFloat(Z / ShoreCourse + 0.01f) * ShoreCourse;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdShore(TEXT("vl.Shore"), TEXT("vl.Shore [rebuild | clear]: the beaches built along the sea (rebuild / clear them, then the path grid and the water are measured again)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLShore* Shore = UVLShore::Get(World);
			if (!Shore)
			{
				return;
			}
			const FString What = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (What == TEXT("rebuild") || What == TEXT("clear"))
			{
				if (What == TEXT("rebuild"))
				{
					Shore->Build();
				}
				else
				{
					Shore->Clear();
				}
				if (UVLGrid* Grid = UVLGrid::Get(World); Grid && Grid->IsBuilt())
				{
					Grid->Build();
				}
				if (UVLWaterLook* Water = UVLWaterLook::Get(World))
				{
					Water->Build();
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s"), *Shore->Describe());
		}));
}

UVLShore* UVLShore::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLShore>() : nullptr;
}

bool UVLShore::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLShore::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// (before the actors' BeginPlay: the path grid, the fog, the cameras and the ships' chart sample the level from
	// then on, and must find the beaches in it)
	// (not on a second-generation map, 2026-12-09: its seabed is authored, a wading strip of a metre and then the
	// drop, Docs/UE59/WATER_GEN2.md; the beach made here would bury it under sand that stands over the sea)
	// (nor on a level kept as built, FVLMap::bAsBuilt: the old island town's cliffs are its picture, 2026-12-09)
	if (CVarShoreOn.GetValueOnGameThread() != 0 && !VLMaps::IsSecondGen(&InWorld) && !VLMaps::AsBuilt(&InWorld))
	{
		Build();
	}
}

FString UVLShore::Describe() const
{
	if (Actors.Num() == 0)
	{
		return Why.IsEmpty() ? FString(TEXT("no shore built")) : FString::Printf(TEXT("no shore built: %s"), *Why);
	}
	return FString::Printf(TEXT("%d tile(s) of shore along the sea at %.2f m: %d columns (%d of terraces, %d of beach below them, %d of beach and rubble at cliffs), %d quads, %d stone clusters, %d grass tufts, built in %.0f ms"),
		Tiles, SeaZ / 100.f, Columns, Terraced, Beached, Cliffs, Quads, Pebbles, Tufts, BuildMs);
}

void UVLShore::Clear()
{
	for (AActor* A : Actors)
	{
		if (A)
		{
			A->Destroy();
		}
	}
	Actors.Reset();
	Meshes.Reset();
	Tiles = Columns = Quads = Pebbles = Tufts = Terraced = Cliffs = Beached = 0;
}

void UVLShore::Build()
{
	Clear();
	Why.Reset();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	UVLGrid::ApplyLevelCollision(World);        // (the water sheets stop nothing; the hidden walls block pawns only)

	// ---- the level: its ground, its water, and what the sampling must not see
	TArray<UStaticMeshComponent*> Ground, Sheets;
	TSet<const UPrimitiveComponent*> GroundSet;
	FBox GroundBox(ForceInit), WetBox(ForceInit);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLShore), true);
	Params.bReturnFaceIndex = true;
	struct FHull { FVector2D At; FVector2D Fwd; };
	TArray<FHull> Hulls;        // where the troop ships start: their berths stay open water
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		if (A->IsA<APawn>() || A->IsA<AVLTroopShip>() || A->IsA<AVLForest>() || UVLGrid::IsUnseen(A))
		{
			Params.AddIgnoredActor(A);
		}
		for (const FName& Tag : A->Tags)
		{
			if (Tag.ToString().StartsWith(TEXT("TroopShip")))
			{
				const float Yaw = FMath::DegreesToRadians(A->GetActorRotation().Yaw);
				Hulls.Add({ FVector2D(A->GetActorLocation()), FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) });
			}
		}
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(A);
		UStaticMeshComponent* Comp = SMA ? SMA->GetStaticMeshComponent() : nullptr;
		const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
		if (!Mesh)
		{
			continue;
		}
		if (A->ActorHasTag(TEXT("Water")))
		{
			Sheets.Add(Comp);
			WetBox += Comp->Bounds.GetBox();
			continue;
		}
		const FString Name = Mesh->GetName();
		if (A->ActorHasTag(TEXT("Ground")) || Name.StartsWith(TEXT("SM_Terrain")) || Name.StartsWith(TEXT("SM_Flat_")))
		{
			Ground.Add(Comp);
			GroundSet.Add(Comp);
			GroundBox += Comp->Bounds.GetBox();
		}
	}
	if (!GroundBox.IsValid || Sheets.Num() == 0)
	{
		Why = TEXT("the level has no ground, or no water");
		UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s"), *Describe());
		return;
	}
	const FBox2D Ground2(FVector2D(GroundBox.Min), FVector2D(GroundBox.Max));
	const FBox2D Wet2(FVector2D(WetBox.Min), FVector2D(WetBox.Max));
	FBox2D Area = Ground2.ExpandBy(ShoreMargin);
	Area.Min = FVector2D(FMath::Max(Area.Min.X, Wet2.Min.X), FMath::Max(Area.Min.Y, Wet2.Min.Y));
	Area.Max = FVector2D(FMath::Min(Area.Max.X, Wet2.Max.X), FMath::Min(Area.Max.Y, Wet2.Max.Y));
	// on the ground's own block grid (its blocks lie on multiples of 50 cm from the map's middle)
	const FVector2D Origin(FMath::FloorToFloat(Area.Min.X / Coarse) * Coarse, FMath::FloorToFloat(Area.Min.Y / Coarse) * Coarse);
	const int32 CX = FMath::CeilToInt((Area.Max.X - Origin.X) / Coarse), CY = FMath::CeilToInt((Area.Max.Y - Origin.Y) / Coarse);
	if (CX < 4 || CY < 4 || CX * CY > 4000000)
	{
		Why = TEXT("the water and the ground do not meet");
		UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s"), *Describe());
		return;
	}
	const float TraceTop = GroundBox.Max.Z + 100.f, TraceBottom = FMath::Min(GroundBox.Min.Z, WetBox.Min.Z) - 100.f;
	const FCollisionQueryParams Quiet(SCENE_QUERY_STAT(VLShoreSheet), true);
	auto GroundAt = [&](const FVector2D& P) -> float
	{
		float Z = ShoreFar;
		for (UStaticMeshComponent* Comp : Ground)
		{
			const FBox B = Comp->Bounds.GetBox();
			if (P.X < B.Min.X || P.X > B.Max.X || P.Y < B.Min.Y || P.Y > B.Max.Y)
			{
				continue;
			}
			FHitResult Hit;
			if (Comp->LineTraceComponent(Hit, FVector(P.X, P.Y, TraceTop), FVector(P.X, P.Y, TraceBottom), Quiet))
			{
				Z = FMath::Max(Z, float(Hit.ImpactPoint.Z));
			}
		}
		return Z;
	};
	auto WaterAt = [&](const FVector2D& P) -> float
	{
		float Z = ShoreFar;
		for (UStaticMeshComponent* Sheet : Sheets)
		{
			const FBox B = Sheet->Bounds.GetBox();
			if (P.X < B.Min.X || P.X > B.Max.X || P.Y < B.Min.Y || P.Y > B.Max.Y)
			{
				continue;
			}
			FHitResult Hit;
			if (Sheet->LineTraceComponent(Hit, FVector(P.X, P.Y, B.Max.Z + 50.f), FVector(P.X, P.Y, B.Min.Z - 50.f), Quiet))
			{
				Z = FMath::Max(Z, float(Hit.ImpactPoint.Z));
			}
		}
		return Z;
	};

	// ---- a first look on 2 m cells: where the water lies, where the land is, and so where they meet
	TArray<float> CT, CW;
	CT.Init(ShoreFar, CX * CY);
	CW.Init(ShoreFar, CX * CY);
	ParallelFor(TEXT("VLShoreCoarse"), CY, 1, [&](int32 y)
	{
		FPhysicsCommand::ExecuteRead(World->GetPhysicsScene(), [&]()
		{
			for (int32 x = 0; x < CX; ++x)
			{
				const FVector2D P = Origin + FVector2D(x + 0.5f, y + 0.5f) * Coarse;
				CT[y * CX + x] = GroundAt(P);
				CW[y * CX + x] = WaterAt(P);
			}
		});
	});
	// the sea: the lowest water of the level
	float Sea = BIG_NUMBER;
	for (int32 i = 0; i < CW.Num(); ++i)
	{
		if (CW[i] > ShoreFar * 0.5f)
		{
			Sea = FMath::Min(Sea, CW[i]);
		}
	}
	if (Sea >= BIG_NUMBER * 0.5f)
	{
		Why = TEXT("no water lies over the ground");
		UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s"), *Describe());
		return;
	}
	SeaZ = Sea;
	TArray<uint8> CoarseBand, CoarseSea;        // the band: 2 sampled on every block, 1 on every other
	CoarseBand.Init(0, CX * CY);
	CoarseSea.Init(0, CX * CY);
	int32 Edges = 0;
	for (int32 y = 0; y < CY; ++y)
	{
		for (int32 x = 0; x < CX; ++x)
		{
			const int32 i = y * CX + x;
			const bool bSea = CW[i] > ShoreFar * 0.5f && FMath::Abs(CW[i] - Sea) < 15.f && (CT[i] < ShoreFar * 0.5f || CT[i] < CW[i] - 10.f);
			if (!bSea)
			{
				continue;
			}
			CoarseSea[i] = 1;
			bool bLand = false;
			const int32 Dx[4] = { 1, -1, 0, 0 }, Dy[4] = { 0, 0, 1, -1 };
			for (int32 n = 0; n < 4; ++n)
			{
				const int32 nx = x + Dx[n], ny = y + Dy[n];
				if (nx >= 0 && ny >= 0 && nx < CX && ny < CY)
				{
					const int32 k = ny * CX + nx;
					bLand |= CT[k] > ShoreFar * 0.5f && (CW[k] < ShoreFar * 0.5f || CT[k] >= CW[k] - 10.f);
				}
			}
			if (!bLand)
			{
				continue;
			}
			++Edges;
			for (int32 dy = -FarBand; dy <= FarBand; ++dy)
			{
				for (int32 dx = -FarBand; dx <= FarBand; ++dx)
				{
					const int32 nx = x + dx, ny = y + dy;
					if (nx >= 0 && ny >= 0 && nx < CX && ny < CY)
					{
						uint8& B = CoarseBand[ny * CX + nx];
						B = FMath::Max(B, uint8(FMath::Abs(dx) <= Band && FMath::Abs(dy) <= Band ? 2 : 1));
					}
				}
			}
		}
	}
	CT.Empty();
	CW.Empty();
	// (out at sea the far band is looked at wherever the sea is or lies beside: a rock under one coarse cell's middle
	// must not leave a hole in the beach)
	TArray<uint8> CoarseWet;
	CoarseWet.Init(0, CX * CY);
	for (int32 y = 0; y < CY; ++y)
	{
		for (int32 x = 0; x < CX; ++x)
		{
			for (int32 dy = -1; dy <= 1 && !CoarseWet[y * CX + x]; ++dy)
			{
				for (int32 dx = -1; dx <= 1; ++dx)
				{
					const int32 nx = x + dx, ny = y + dy;
					if (nx >= 0 && ny >= 0 && nx < CX && ny < CY && CoarseSea[ny * CX + nx])
					{
						CoarseWet[y * CX + x] = 1;
						break;
					}
				}
			}
		}
	}
	if (Edges == 0)
	{
		Why = TEXT("the sea meets no land");
		UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s"), *Describe());
		return;
	}

	// ---- the fine look along the water's edge, on the ground's blocks: the ground, the water, what stands there
	const int32 Sub = FMath::RoundToInt(Coarse / ShoreCell);
	const int32 DimX = CX * Sub, DimY = CY * Sub, N = DimX * DimY;
	TArray<float> T;
	TArray<uint8> Class, Grassy;
	T.Init(ShoreFar, N);
	Class.Init(CNone, N);
	Grassy.Init(0, N);          // the ground here is grass (the terraces down from it are grass too; from rock they are rock)
	FThreadSafeCounter Sampled;
	ParallelFor(TEXT("VLShoreFine"), DimY, 1, [&](int32 y)
	{
		int32 Count = 0;
		FPhysicsCommand::ExecuteRead(World->GetPhysicsScene(), [&]()
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				const uint8 InBand = CoarseBand[(y / Sub) * CX + (x / Sub)];
				if (!InBand || (InBand == 1 && (((x | y) & 1) || !CoarseWet[(y / Sub) * CX + (x / Sub)])))
				{
					continue;       // (the far band: every other block, the three beside it filled from it below)
				}
				++Count;
				const int32 i = y * DimX + x;
				const FVector2D P = Origin + FVector2D(x + 0.5f, y + 0.5f) * ShoreCell;
				const float Tz = GroundAt(P), Wz = WaterAt(P);
				T[i] = Tz;
				// what stands here, seen from above: the ground itself, a rock on it, or something else (a quay's
				// cobbles, a pier's planks, a boat, a bridge, a building). Under the water nothing counts: the open
				// sea's bed is a slab, and ships float over it
				uint8 C = CNone;
				FHitResult Hit;
				const float From = FMath::Max(FMath::Max(Tz, Wz), Sea) + 3000.f;
				if (World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, From), FVector(P.X, P.Y, Sea - 60.f), ECC_Visibility, Params) && Hit.ImpactPoint.Z > Sea - 30.f)
				{
					const UPrimitiveComponent* HitComp = Hit.GetComponent();
					const AActor* HitActor = Hit.GetActor();
					const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(HitComp);
					FString Mat;
					if (SMC && Hit.FaceIndex >= 0)
					{
						int32 Section = 0;
						if (const UMaterialInterface* M = SMC->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section))
						{
							Mat = M->GetName();
						}
					}
					const bool bPaved = Mat.Contains(TEXT("plank")) || Mat.Contains(TEXT("cobble"));
					if (GroundSet.Contains(HitComp))
					{
						// the ground: paved at the water (a quay, a dock's apron) it is a berth; otherwise plain land
						C = bPaved && Hit.ImpactPoint.Z < Sea + 250.f ? CBerth : CNone;
						Grassy[i] = Mat.Contains(TEXT("grass")) ? 1 : 0;
					}
					else if (!HitActor || !UVLRocks::IsRock(HitActor))
					{
						// (over the land proper it is the land's own affair: a tree at the cliff's edge, a house on the
						// bank. The shore is built before the land, never under it)
						C = bPaved && Hit.ImpactPoint.Z < Sea + 400.f ? CBerth : (Tz > Sea + LowTop ? CNone : CThing);
						Grassy[i] = 2;      // (what the ground is under it was not seen)
					}
				}
				if (C == CNone)
				{
					if (Wz > ShoreFar * 0.5f && Wz > Sea + 15.f)
					{
						C = CRiver;             // fresh water, above the sea
					}
					else if (Wz > ShoreFar * 0.5f && (Tz < ShoreFar * 0.5f || Tz < Wz - 10.f))
					{
						C = CSea;
					}
					else if (Tz > ShoreFar * 0.5f)
					{
						C = Tz <= Sea + LowTop ? CLow : CHigh;
					}
				}
				Class[i] = C;
			}
		});
		Sampled.Add(Count);
	});
	// the far band's other blocks; and beyond the bands, what the first look saw: open sea
	for (int32 y = 0; y < DimY; ++y)
	{
		for (int32 x = 0; x < DimX; ++x)
		{
			const int32 i = y * DimX + x, c = (y / Sub) * CX + (x / Sub);
			if (CoarseBand[c] == 1 && !CoarseWet[c])
			{
				continue;           // (land behind the coast: not looked at)
			}
			if (CoarseBand[c] == 1 && ((x | y) & 1))
			{
				const int32 From = (y & ~1) * DimX + (x & ~1);
				T[i] = T[From];
				Class[i] = Class[From];
				Grassy[i] = Grassy[From];
			}
			else if (!CoarseBand[c] && CoarseSea[c])
			{
				Class[i] = CSea;
			}
		}
	}
	// (a troop ship's starting place is a berth: the shore keeps clear of it and tapers toward it as at a quay)
	if (Hulls.Num() > 0)
	{
		for (int32 i = 0; i < N; ++i)
		{
			if (Class[i] != CSea)
			{
				continue;
			}
			const FVector2D P = Origin + FVector2D((i % DimX) + 0.5f, (i / DimX) + 0.5f) * ShoreCell;
			for (const FHull& H : Hulls)
			{
				const FVector2D D = P - H.At;
				const float Along = FVector2D::DotProduct(D, H.Fwd), Across = FVector2D::DotProduct(D, FVector2D(-H.Fwd.Y, H.Fwd.X));
				if (Along > VLTroopShipDeck::SternX && Along < VLTroopShipDeck::StemX && FMath::Abs(Across) < VLTroopShipDeck::HalfBeam)
				{
					Class[i] = CBerth;
					break;
				}
			}
		}
	}
	CoarseBand.Empty();
	CoarseSea.Empty();
	CoarseWet.Empty();

	// the land proper: a level whose banks are all low (the Flatlands' pond) takes the lower bar; and a small knot of
	// high ground on its own (a rock standing in the sea, a ledge) is the shore's own, not land to step down from
	auto CountHigh = [&]() { int32 n = 0; for (int32 i = 0; i < N; ++i) { n += Class[i] == CHigh ? 1 : 0; } return n; };
	if (CountHigh() == 0)
	{
		for (int32 i = 0; i < N; ++i)
		{
			if (Class[i] == CLow && T[i] > Sea + ShoreCourse)
			{
				Class[i] = CHigh;
			}
		}
	}
	TArray<uint8> Islet;        // high ground that is a small island of its own
	Islet.Init(0, N);
	{
		TArray<uint8> Seen;
		Seen.Init(0, N);
		TArray<int32> Stack, Blob;
		for (int32 s = 0; s < N; ++s)
		{
			if (Class[s] != CHigh || Seen[s])
			{
				continue;
			}
			Blob.Reset();
			Stack.Reset();
			Stack.Add(s);
			Seen[s] = 1;
			while (Stack.Num() > 0)
			{
				const int32 i = Stack.Pop(EAllowShrinking::No);
				Blob.Add(i);
				const int32 x = i % DimX, y = i / DimX;
				const int32 Nb[4] = { x > 0 ? i - 1 : -1, x < DimX - 1 ? i + 1 : -1, y > 0 ? i - DimX : -1, y < DimY - 1 ? i + DimX : -1 };
				for (int32 n : Nb)
				{
					if (n >= 0 && !Seen[n] && Class[n] == CHigh)
					{
						Seen[n] = 1;
						Stack.Add(n);
					}
				}
			}
			if (Blob.Num() < MinLand)
			{
				for (int32 i : Blob)
				{
					Class[i] = CLow;
				}
			}
			else if (Blob.Num() < IsletCells)
			{
				for (int32 i : Blob)
				{
					Islet[i] = 1;
				}
			}
		}
	}
	// the land's height along its edge: the highest ground within RimReach of each cell of it (a low rock against a
	// cliff's foot is part of the cliff, not a bank to terrace down from)
	TArray<float> Rim;
	{
		TArray<float> Pass;
		Pass.SetNumUninitialized(N);
		Rim.SetNumUninitialized(N);
		for (int32 i = 0; i < N; ++i) { Pass[i] = Class[i] == CHigh ? T[i] : ShoreFar; }
		for (int32 y = 0; y < DimY; ++y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				float M = ShoreFar;
				for (int32 k = FMath::Max(x - RimReach, 0); k <= FMath::Min(x + RimReach, DimX - 1); ++k) { M = FMath::Max(M, Pass[y * DimX + k]); }
				Rim[y * DimX + x] = M;
			}
		}
		for (int32 x = 0; x < DimX; ++x)
		{
			for (int32 y = 0; y < DimY; ++y)
			{
				float M = ShoreFar;
				for (int32 k = FMath::Max(y - RimReach, 0); k <= FMath::Min(y + RimReach, DimY - 1); ++k) { M = FMath::Max(M, Rim[k * DimX + x]); }
				Pass[y * DimX + x] = M;
			}
		}
		Rim = MoveTemp(Pass);
	}

	// ---- how far every cell is from the land, from what the beach keeps clear of, and from fresh water
	TArray<uint8> Src;
	TArray<float> DHigh, DBerth, DThing, DRiver;
	TArray<int32> NearHigh;
	Src.SetNumUninitialized(N);
	const float RoomMost = float(RoomLevels[UE_ARRAY_COUNT(RoomLevels) - 1]);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CHigh ? 1 : 0; }
	Distance(Src, DimX, DimY, RoomMost + 2.f, DHigh, &NearHigh);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CBerth ? 1 : 0; }
	Distance(Src, DimX, DimY, BerthKeep / ShoreCell + KeepReach, DBerth, nullptr);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CThing ? 1 : 0; }
	Distance(Src, DimX, DimY, ThingKeep / ShoreCell + KeepReach, DThing, nullptr);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CRiver ? 1 : 0; }
	Distance(Src, DimX, DimY, RiverKeep / ShoreCell + KeepReach, DRiver, nullptr);

	// ---- the sea's room: the widest circle of open water (of RoomLevels) that reaches each cell. A channel, a cove,
	// the gap between an islet and the coast have little: there the shore stays narrow, and ships keep their water
	TArray<uint8> Room;
	Room.Init(0, N);
	{
		TArray<float> DCore;
		for (const int32 R : RoomLevels)
		{
			bool bAny = false;
			for (int32 i = 0; i < N; ++i)
			{
				Src[i] = Class[i] == CSea && DHigh[i] >= float(R) ? 1 : 0;
				bAny |= Src[i] != 0;
			}
			if (!bAny)
			{
				break;
			}
			Distance(Src, DimX, DimY, R + 3.f, DCore, nullptr);
			for (int32 i = 0; i < N; ++i)
			{
				if (DCore[i] <= float(R) - DHigh[i] + 1.5f)
				{
					Room[i] = uint8(R);
				}
			}
		}
	}
	Src.Empty();
	// the shore's width at each cell of the land's edge: what the sea's room leaves, less toward what the shore keeps
	// clear of (a berth, a thing at the water, fresh water coming down); evened out along the coast
	TArray<float> AvailAt, ShareAt, RimAt, GrassAt, WidthAt;
	const float BeachZ = Sea + BeachUp, WetZ = Sea + WetUp;
	// (the land's height over the beach in half-metre steps, and the depth of a terrace's tread for that many: wide
	// shelves on a low bank, a stepped hillside on a tall one)
	auto StepsOf = [&](float RimZ) { return FMath::Clamp((RimZ - BeachZ) / BeachUp - 0.5f, 0.f, float(MaxSteps)); };
	auto TreadOf = [](float Steps) { return FMath::Clamp(TreadLow - (Steps - 5.f) * 0.16f, TreadTall, TreadLow); };
	{
		TArray<float> Raw, Sum, Cnt;
		Raw.Init(-1.f, N);
		Sum.Init(0.f, N);
		Cnt.Init(0.f, N);
		AvailAt.Init(NarrowShore, N);
		ShareAt.Init(0.f, N);
		RimAt.Init(Sea, N);
		GrassAt.Init(1.f, N);
		WidthAt.Init(0.f, N);
		for (int32 y = 1; y < DimY - 1; ++y)
		{
			for (int32 x = 1; x < DimX - 1; ++x)
			{
				const int32 i = y * DimX + x;
				if (Class[i] != CHigh)
				{
					continue;
				}
				bool bEdge = false;
				for (int32 dy = -1; dy <= 1; ++dy)
				{
					for (int32 dx = -1; dx <= 1; ++dx)
					{
						const uint8 Beside = Class[i + dy * DimX + dx];
						bEdge |= Beside != CHigh && Beside != CNone;        // (CNone: the land behind, not looked at)
					}
				}
				if (!bEdge)
				{
					continue;
				}
				const float Slack = FMath::Min(DBerth[i] - BerthKeep / ShoreCell, DRiver[i] - RiverKeep / ShoreCell);
				const float ByRoom = Islet[i] ? NarrowShore + 2.f : FMath::Max(float(Room[i]) - KeepHalf, NarrowShore);
				Raw[i] = FMath::Min(ByRoom, FMath::Max(TaperStart + TaperRate * Slack, TaperStart));
			}
		}
		// (the mean of the edge's cells within Radius, by running sums: along the rows, then down the columns)
		auto Even = [&](const TArray<float>& In, int32 Radius, TArray<float>& Out)
		{
			TArray<double> PS, PC;
			PS.SetNumUninitialized(FMath::Max(DimX, DimY) + 1);
			PC.SetNumUninitialized(FMath::Max(DimX, DimY) + 1);
			for (int32 y = 0; y < DimY; ++y)
			{
				PS[0] = PC[0] = 0.0;
				for (int32 x = 0; x < DimX; ++x)
				{
					const float V = In[y * DimX + x];
					PS[x + 1] = PS[x] + (V >= 0.f ? V : 0.f);
					PC[x + 1] = PC[x] + (V >= 0.f ? 1.f : 0.f);
				}
				for (int32 x = 0; x < DimX; ++x)
				{
					const int32 A = FMath::Max(x - Radius, 0), B = FMath::Min(x + Radius + 1, DimX);
					Sum[y * DimX + x] = float(PS[B] - PS[A]);
					Cnt[y * DimX + x] = float(PC[B] - PC[A]);
				}
			}
			for (int32 x = 0; x < DimX; ++x)
			{
				PS[0] = PC[0] = 0.0;
				for (int32 y = 0; y < DimY; ++y)
				{
					PS[y + 1] = PS[y] + Sum[y * DimX + x];
					PC[y + 1] = PC[y] + Cnt[y * DimX + x];
				}
				for (int32 y = 0; y < DimY; ++y)
				{
					const int32 i = y * DimX + x;
					if (In[i] >= 0.f)
					{
						const int32 A = FMath::Max(y - Radius, 0), B = FMath::Min(y + Radius + 1, DimY);
						Out[i] = float((PS[B] - PS[A]) / FMath::Max(PC[B] - PC[A], 1.0));
					}
				}
			}
		};
		Even(Raw, RoomBlur, AvailAt);
		for (int32 i = 0; i < N; ++i)
		{
			if (Raw[i] >= 0.f)
			{
				AvailAt[i] = FMath::Min(AvailAt[i], Raw[i] + 10.f);
			}
		}
		// the land's height along the coast, evened out (the terraces' lines run on through where its edge is ragged),
		// over the sea so that the running sums take it
		TArray<float> Edge;
		Edge.Init(-1.f, N);
		for (int32 i = 0; i < N; ++i)
		{
			if (Raw[i] >= 0.f)
			{
				Edge[i] = FMath::Max(Rim[i] - Sea, 0.f);
			}
		}
		Even(Edge, RimBlur, RimAt);
		for (int32 i = 0; i < N; ++i)
		{
			if (Edge[i] >= 0.f)
			{
				RimAt[i] += Sea;
			}
		}
		// is the land at the water grass or rock? (the share of grass in the high ground round each cell of its edge:
		// the terraces down from grass are grass, from a rocky shore they are shelves of rock)
		for (int32 i = 0; i < N; ++i)
		{
			Raw[i] = Class[i] == CHigh && Grassy[i] != 2 ? float(Grassy[i]) : -1.f;
		}
		TArray<float> Share;
		Share.Init(1.f, N);
		Even(Raw, GrassReach, Share);
		for (int32 i = 0; i < N; ++i)
		{
			if (Edge[i] >= 0.f)
			{
				GrassAt[i] = Raw[i] >= 0.f ? Share[i] : 1.f;
			}
		}
		// (a cell of the edge whose own ground was not seen takes the share of the nearest that was: about the same)
		for (int32 y = 1; y < DimY - 1; ++y)
		{
			for (int32 x = 1; x < DimX - 1; ++x)
			{
				const int32 i = y * DimX + x;
				if (Edge[i] >= 0.f && Raw[i] < 0.f)
				{
					float Best = 1.f;
					bool bFound = false;
					for (int32 r = 1; r <= GrassReach && !bFound; ++r)
					{
						for (int32 dy = -r; dy <= r && !bFound; ++dy)
						{
							for (int32 dx = -r; dx <= r && !bFound; ++dx)
							{
								const int32 nx = x + dx, ny = y + dy;
								if (nx >= 0 && ny >= 0 && nx < DimX && ny < DimY && Raw[ny * DimX + nx] >= 0.f)
								{
									Best = Share[ny * DimX + nx];
									bFound = true;
								}
							}
						}
					}
					GrassAt[i] = Best;
				}
			}
		}
		// how much of its height the land here steps down in terraces: all of it; none of it at a mountainside, an
		// islet or a shore of rock (a low one keeps its shelves); and thinning out toward those along the coast
		for (int32 i = 0; i < N; ++i)
		{
			Raw[i] = -1.f;
			if (Edge[i] >= 0.f)
			{
				const bool bRock = GrassAt[i] < RockShare && Edge[i] > LowRim;
				Raw[i] = Islet[i] || bRock ? 0.f : FMath::Clamp((TerraceRim - Edge[i]) / TerraceFade, 0.f, 1.f);
			}
		}
		Even(Raw, TerraceBlur, ShareAt);
		for (int32 i = 0; i < N; ++i)
		{
			if (Raw[i] >= 0.f)
			{
				ShareAt[i] = FMath::Min(ShareAt[i], Raw[i]);
			}
		}
		// the terraces' width (cells) along the coast, evened out: where the land's height changes along it (a bank
		// beside a low ledge, a bluff beside a plain) the waterline runs on, and the taller side's terraces thin out
		for (int32 i = 0; i < N; ++i)
		{
			if (Raw[i] >= 0.f)
			{
				Raw[i] = StepsOf(RimAt[i]) * ShareAt[i] * TreadOf(StepsOf(RimAt[i]));
			}
		}
		Even(Raw, WidthBlur, WidthAt);
	}
	Grassy.Empty();
	Room.Empty();

	// ---- the columns: where the shore lies and how high each block of it stands
	TArray<FColumn> Col;
	Col.SetNum(N);
	for (int32 y = 0; y < DimY; ++y)
	{
		for (int32 x = 0; x < DimX; ++x)
		{
			const int32 i = y * DimX + x;
			FColumn& C = Col[i];
			C.Ground = T[i] > ShoreFar * 0.5f ? Snap(T[i]) : ShoreFar;
			if ((Class[i] != CSea && Class[i] != CLow) || NearHigh[i] == INDEX_NONE)
			{
				continue;
			}
			const float D = DHigh[i] - 0.5f;            // (0.5: against the land)
			if (D < 0.f || D > ShoreReach)
			{
				continue;
			}
			// clear of the berths, of what stands at the water, of fresh water coming down to the sea; and narrowing
			// toward them
			const float Slack = FMath::Min3(DBerth[i] - BerthKeep / ShoreCell, DThing[i] - ThingKeep / ShoreCell, DRiver[i] - RiverKeep / ShoreCell);
			if (Slack < 0.f)
			{
				continue;
			}
			// the land here: its height (as it is, and evened out along the coast), grass or rock, and how much water
			// lies before it
			const int32 P = NearHigh[i];
			const float RimZ = Rim[P];
			const bool bIslet = Islet[P] != 0;
			// (what kind of bank it is goes by the evened height: one odd block of the edge does not cut a slot through
			// its neighbours' terraces)
			const bool bMountain = RimAt[P] - Sea >= TerraceRim || bIslet;
			const bool bLowBank = RimAt[P] - Sea <= LowRim && !bIslet;
			const bool bRock = GrassAt[P] < RockShare;
			const float Avail = AvailAt[P];
			const float StepsF = StepsOf(RimAt[P]);
			// the sand's width wanders along the coast (a long wave and a shorter one): the waterline winds
			const float Beach = BeachLeast + (BeachMost - BeachLeast) * (0.72f * Noise(x, y, 64, 5) + 0.28f * Noise(x, y, 23, 9));
			// the terraces: all the way down where there is room; fewer, over a cliff, where there is less or toward a
			// mountainside; a low bank always has them all (its beach is where troops land), on narrower treads if it must
			float Tread = TreadOf(StepsF);
			float UsedF = bMountain ? 0.f : StepsF * ShareAt[P];
			if (!bLowBank)
			{
				UsedF = FMath::Min(UsedF, WidthAt[P] / Tread);
			}
			float Total = FMath::Max(UsedF * Tread, WidthAt[P]) + Beach + Rubble * FMath::Clamp(StepsF - UsedF, 0.f, 1.f);         // where the water begins
			if (Total > Avail)
			{
				if (bLowBank)
				{
					Tread = FMath::Clamp((Avail - BeachLeast) / FMath::Max(StepsF, 1.f), TreadMin, Tread);
					Total = FMath::Max(Avail, StepsF * Tread + BeachLeast - 1.f);
				}
				else
				{
					Total = Avail;
				}
			}
			if (!bLowBank)
			{
				UsedF = FMath::Clamp((Total - BeachLeast - Rubble) / Tread, 0.f, UsedF);
			}
			if (D > Total)
			{
				continue;
			}
			const int32 Off = UsedF < 0.75f ? 0 : FMath::Max(FMath::RoundToInt(StepsF - UsedF), 0);       // the steps of cliff under the lowest terrace
			const float End = UsedF < 0.75f ? 0.f : UsedF * Tread;      // where the last terrace ends
			const bool bCliff = bMountain || Off > 0 || (End <= 0.f && StepsF >= 1.5f);
			// the terraces' edges, counted up from the beach, each wandering on its own (never nearer the one below
			// than a tread a unit takes): how many of them lie outside this cell is its height in steps
			int32 Level = 0;
			if (End > 0.f)
			{
				float Edge = End + TreadApart;
				for (int32 k = 1; k <= MaxSteps + 1; ++k)
				{
					const float Wander = (Noise(x, y, 18, 100 + k) - 0.5f) * Tread * 1.3f + (Noise(x, y, 6, 300 + k) - 0.5f) * 1.2f;
					Edge = FMath::Min(End - (k - 1) * Tread + (k > 1 ? Wander : Wander * 0.5f), Edge - TreadApart);
					if (D > Edge)
					{
						break;
					}
					Level = k;
				}
			}
			float Top;
			if (Level > 0)
			{
				Top = FMath::Min(BeachZ + (Level + Off) * BeachUp, RimZ - ShoreCourse);       // (never over the land it leads down from)
				C.Kind = bRock ? KRubble : KTerrace;
			}
			else
			{
				float E = D - End;          // past the terraces (or the land)
				if (bCliff && E <= Rubble && D <= Total - 3.f)
				{
					Top = BeachZ + (Rubble - FMath::CeilToInt(FMath::Max(E, 0.01f)) + 1) * BeachUp;
					C.Kind = KRubble;
				}
				else
				{
					C.Kind = D > Total - WetCells ? KWet : KSand;
					Top = D > Total - 1.f ? WetZ : BeachZ;      // (the last ring a quarter block down: the waterline's edge)
					C.Dry = uint8(FMath::Clamp(FMath::RoundToInt(255.f * (Total - WetCells - D) / FMath::Max(Total - WetCells - End, 1.f)), 0, 255));
				}
			}
			if (C.Ground >= Top - 1.f)
			{
				// the level's own ground stands out of the shore here: a low ledge is covered with a course of it
				// (the beach or the terrace then steps up with it); a taller rock stands out of it, a cluster of stone
				if (C.Ground <= Top + BeachUp + 1.f && C.Kind != KRubble)
				{
					Top = C.Ground + ShoreCourse;
				}
				else
				{
					C.Kind = KNone;
					continue;
				}
			}
			C.Top = Top;
			++Columns;
			if (Level > 0) { ++Terraced; } else if (bCliff) { ++Cliffs; } else { ++Beached; }
		}
	}
	Islet.Empty();
	RimAt.Empty();
	WidthAt.Empty();
	GrassAt.Empty();
	AvailAt.Empty();
	ShareAt.Empty();
	T.Empty();
	Class.Empty();
	Rim.Empty();
	DHigh.Empty();
	DBerth.Empty();
	DThing.Empty();
	DRiver.Empty();
	NearHigh.Empty();
	if (Columns == 0)
	{
		Why = TEXT("no room for a beach");
		UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s"), *Describe());
		return;
	}

	// ---- the meshes, tile by tile
	static const FName SlotPaint(TEXT("paint")), SlotGrass(TEXT("grass")), SlotGrassSide(TEXT("grass_side")), SlotDirt(TEXT("dirt")), SlotStone(TEXT("stone")), SlotMoss(TEXT("moss")), SlotStoneMossy(TEXT("stone_mossy"));
	TMap<FName, UMaterialInterface*> Materials;
	for (const FName& Slot : { SlotPaint, SlotGrass, SlotGrassSide, SlotDirt, SlotStone, SlotMoss, SlotStoneMossy })
	{
		const FString Path = FString::Printf(TEXT("/Game/Voxel/Materials/MI_Vox_%s.MI_Vox_%s"), *Slot.ToString(), *Slot.ToString());
		Materials.Add(Slot, LoadObject<UMaterialInterface>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	const FLinearColor SandBase(0.54f, 0.42f, 0.215f), WetBase(0.27f, 0.20f, 0.105f), White(1.f, 1.f, 1.f);
	const float Bottom = Sea - 2.f * ShoreCourse;          // (under the water nobody sees)
	auto TopOf = [&](int32 x, int32 y) -> float
	{
		if (x < 0 || y < 0 || x >= DimX || y >= DimY)
		{
			return ShoreFar;
		}
		const FColumn& C = Col[y * DimX + x];
		return FMath::Max(C.Top, C.Ground);
	};
	const int32 Nx[4] = { 1, -1, 0, 0 }, Ny[4] = { 0, 0, 1, -1 };
	TArray<FTransform> TuftAt;
	const int32 TilesX = (DimX + TileCells - 1) / TileCells, TilesY = (DimY + TileCells - 1) / TileCells;
	for (int32 ty = 0; ty < TilesY; ++ty)
	{
		for (int32 tx = 0; tx < TilesX; ++tx)
		{
			FShoreMesh M;
			for (int32 y = ty * TileCells; y < FMath::Min((ty + 1) * TileCells, DimY); ++y)
			{
				for (int32 x = tx * TileCells; x < FMath::Min((tx + 1) * TileCells, DimX); ++x)
				{
					const FColumn& C = Col[y * DimX + x];
					if (C.Kind == KNone)
					{
						continue;
					}
					const float X0 = Origin.X + x * ShoreCell, Y0 = Origin.Y + y * ShoreCell, X1 = X0 + ShoreCell, Y1 = Y0 + ShoreCell;
					// the column's colour: sand, or the texture's own, with the ground's cell-to-cell variation
					FLinearColor Base = White;
					float Jitter = 0.04f, Warm = 0.02f;
					if (C.Kind == KSand) { Base = SandBase; Jitter = 0.05f; Warm = 0.03f; }
					else if (C.Kind == KWet) { Base = WetBase; }
					else if (C.Kind == KRubble) { Jitter = 0.05f; }
					const FLinearColor Col0 = Tint(Base, x, y, Jitter, Warm, 3);
					// (the rubble: bare stone, mossy here and there as the cliffs' own rims are)
					const bool bMossy = C.Kind == KRubble && HashF(x, y, 17) < 0.3f;
					// the top, shaded at the corners where taller blocks stand beside it
					{
						const float Z = C.Top;
						FLinearColor Cs[4];
						const int32 Cx[4] = { -1, 1, 1, -1 }, Cy[4] = { -1, -1, 1, 1 };
						for (int32 k = 0; k < 4; ++k)
						{
							const bool S1 = TopOf(x + Cx[k], y) > Z + 1.f, S2 = TopOf(x, y + Cy[k]) > Z + 1.f, S3 = TopOf(x + Cx[k], y + Cy[k]) > Z + 1.f;
							const int32 AO = (S1 && S2) ? 3 : (int32(S1) + int32(S2) + int32(S3));
							Cs[k] = Col0 * AOLevel[AO];
						}
						M.Face(2, 1, Z, X0, X1, Y0, Y1, Cs, C.Kind == KTerrace ? SlotGrass : (bMossy ? SlotMoss : (C.Kind == KRubble ? SlotStone : SlotPaint)));
					}
					// the sides: what shows over the neighbouring column or the level's own ground there, and over
					// the column's own ground (inside a rock nothing shows); course by course from the top, the top
					// course of a terrace the grass's green band, of the rubble mossy stone, joined into one quad
					// where the courses are alike
					const float Lowest = FMath::Max(Bottom, C.Ground);
					for (int32 n = 0; n < 4; ++n)
					{
						const float Beside = Snap(FMath::Max(TopOf(x + Nx[n], y + Ny[n]), Lowest));
						if (Beside >= C.Top - 1.f)
						{
							continue;
						}
						auto Emit = [&](float Z0, float Z1, FName Slot)
						{
							FLinearColor Cs[4] = { Col0, Col0, Col0, Col0 };
							if (Z0 <= Beside + 1.f)
							{
								Cs[0] = Cs[1] = Col0 * AOLevel[1];      // (its foot, where it stands on something)
							}
							if (n < 2) { M.Face(0, Nx[n], Nx[n] > 0 ? X1 : X0, Y0, Y1, Z0, Z1, Cs, Slot); }
							else { M.Face(1, Ny[n], Ny[n] > 0 ? Y1 : Y0, X0, X1, Z0, Z1, Cs, Slot); }
						};
						float RunTop = C.Top;
						FName RunSlot = NAME_None;
						int32 Depth = 0;
						for (float Z = C.Top - ShoreCourse; Z > Beside - 1.f; Z -= ShoreCourse, ++Depth)        // the course Z .. Z + ShoreCourse
						{
							FName Slot = SlotPaint;
							if (C.Kind == KTerrace) { Slot = Depth == 0 ? SlotGrassSide : (Depth < 4 ? SlotDirt : SlotStone); }     // (a metre of earth under the turf, then the rock)
							else if (C.Kind == KRubble) { Slot = Depth == 0 && bMossy ? SlotStoneMossy : SlotStone; }
							if (RunSlot != NAME_None && Slot != RunSlot)
							{
								Emit(Z + ShoreCourse, RunTop, RunSlot);
								RunTop = Z + ShoreCourse;
							}
							RunSlot = Slot;
						}
						if (RunSlot != NAME_None)
						{
							Emit(Beside, RunTop, RunSlot);
						}
					}
					// on the dry sand: here and there a cluster of grey stones, and tufts of grass (more of them up by the land)
					if (C.Kind == KSand)
					{
						const float H = HashF(x, y, 21), Up = C.Dry / 255.f;
						bool bOpen = true;        // (not against a terrace or a rock: the clusters lie out on the sand)
						for (int32 dy = -1; dy <= 1; ++dy)
						{
							for (int32 dx = -1; dx <= 1; ++dx)
							{
								bOpen &= FMath::Abs(TopOf(x + dx, y + dy) - C.Top) <= 1.f;
							}
						}
						if (bOpen && H < 0.012f)
						{
							// a few blocks of a quarter metre on the half-block lattice round the cell's middle, one or two of them two high
							const int32 Stones = 3 + int32(Hash(x, y, 22) % 4);
							const FLinearColor Grey = Tint(FLinearColor(0.95f, 0.95f, 0.95f), x, y, 0.08f, 0.02f, 7);
							uint32 Taken = 0;
							for (int32 s = 0; s < Stones; ++s)
							{
								const uint32 Hs = Hash(x, y, 30 + s);
								const int32 Gx = s == 0 ? 1 : int32(Hs % 4) - 1, Gy = s == 0 ? 1 : int32((Hs / 4) % 4) - 1;      // -1..2 (quarter metres from the cell's corner)
								const uint32 Bit = 1u << ((Gy + 1) * 4 + (Gx + 1));
								if (Taken & Bit)
								{
									continue;
								}
								Taken |= Bit;
								const float Shade = 0.9f + 0.1f * ((Hs >> 8) % 3);
								const FLinearColor Cs[4] = { Grey * Shade, Grey * Shade, Grey * Shade, Grey * Shade };
								const float Sx = X0 + Gx * ShoreCourse, Sy = Y0 + Gy * ShoreCourse;
								const float Hgt = (s < 2 && (Hs & 16)) ? 2.f * ShoreCourse : ShoreCourse;
								const float Sx1 = Sx + ShoreCourse, Sy1 = Sy + ShoreCourse, Zt = C.Top + Hgt;
								M.Face(2, 1, Zt, Sx, Sx1, Sy, Sy1, Cs, SlotStone);
								M.Face(0, 1, Sx1, Sy, Sy1, C.Top, Zt, Cs, SlotStone);
								M.Face(0, -1, Sx, Sy, Sy1, C.Top, Zt, Cs, SlotStone);
								M.Face(1, 1, Sy1, Sx, Sx1, C.Top, Zt, Cs, SlotStone);
								M.Face(1, -1, Sy, Sx, Sx1, C.Top, Zt, Cs, SlotStone);
							}
							++Pebbles;
						}
						else if (H > 1.f - (0.01f + 0.09f * Up * Up))
						{
							const uint32 Ht = Hash(x, y, 40);
							const float Scale = 0.8f + (Ht % 50) / 100.f;
							TuftAt.Add(FTransform(FRotator(0.f, float(Ht % 360), 0.f), FVector(X0 + ShoreCell * 0.25f + (Ht % 25), Y0 + ShoreCell * 0.25f + ((Ht / 25) % 25), C.Top), FVector(Scale)));
						}
					}
				}
			}
			if (M.Quads == 0)
			{
				continue;
			}
			// the tile's static mesh, built here and now, its collision the mesh itself (as the ground's)
			UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
			Mesh->bAllowCPUAccess = true;
			for (const FName& Slot : M.Slots)
			{
				FStaticMaterial& Mat = Mesh->GetStaticMaterials().Add_GetRef(FStaticMaterial(Materials.FindRef(Slot), Slot));
				// the texture streamer's UV data: a cooked game cannot work it out (UpdateUVChannelData is editor-only), so
				// the engine's default for a mesh built at runtime (without it, an ensure in UStaticMesh::GetUVChannelData)
				Mat.UVChannelData = FMeshUVChannelInfo(1.f);
			}
			UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
			BuildParams.bFastBuild = true;
			BuildParams.bAllowCpuAccess = true;
			BuildParams.bBuildSimpleCollision = false;
			BuildParams.bCommitMeshDescription = false;
			if (!Mesh->BuildFromMeshDescriptions({ &M.MD }, BuildParams))
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("shore: tile %d %d could not be built (%d quads)"), tx, ty, M.Quads);
				continue;
			}
			if (UBodySetup* Body = Mesh->GetBodySetup())
			{
				Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
			}
			Meshes.Add(Mesh);
			FActorSpawnParameters Spawn;
			Spawn.ObjectFlags = RF_Transient;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Spawn.bDeferConstruction = true;
			AStaticMeshActor* A = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform::Identity, Spawn);
			if (!A)
			{
				continue;
			}
			A->Tags.Add(TEXT("Ground"));
			A->Tags.Add(TEXT("Shore"));
			UStaticMeshComponent* Comp = A->GetStaticMeshComponent();
			Comp->SetMobility(EComponentMobility::Static);
			Comp->SetStaticMesh(Mesh);
			Comp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Comp->SetCanEverAffectNavigation(false);
			A->FinishSpawning(FTransform::Identity);
#if WITH_EDITOR
			A->SetActorLabel(FString::Printf(TEXT("Shore_%d_%d"), tx, ty));
#endif
			Actors.Add(A);
			++Tiles;
			Quads += M.Quads;
		}
	}
	Col.Empty();

	// ---- the tufts: the forest's own grass, instanced
	if (TuftAt.Num() > 0)
	{
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags = RF_Transient;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AActor* Plants = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn))
		{
			USceneComponent* Root = NewObject<USceneComponent>(Plants, TEXT("Root"), RF_Transient);
			Root->SetMobility(EComponentMobility::Static);
			Plants->SetRootComponent(Root);
			Root->RegisterComponent();
			Plants->Tags.Add(TEXT("Shore"));
			const TCHAR* Kinds[2] = { TEXT("/Game/Voxel/Meshes/SM_GrassTuft_A.SM_GrassTuft_A"), TEXT("/Game/Voxel/Meshes/SM_GrassTuft_B.SM_GrassTuft_B") };
			for (int32 k = 0; k < 2; ++k)
			{
				UStaticMesh* Tuft = LoadObject<UStaticMesh>(nullptr, Kinds[k], nullptr, LOAD_NoWarn | LOAD_Quiet);
				if (!Tuft)
				{
					continue;
				}
				TArray<FTransform> Mine;
				for (int32 i = k; i < TuftAt.Num(); i += 2)
				{
					Mine.Add(TuftAt[i]);
				}
				UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(Plants, NAME_None, RF_Transient);
				Comp->SetupAttachment(Root);
				Comp->SetMobility(EComponentMobility::Static);
				Comp->SetStaticMesh(Tuft);
				Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
				Comp->SetCanEverAffectNavigation(false);
				Comp->SetCastShadow(false);
				Comp->SetCullDistances(5000, 6000);
				Comp->RegisterComponent();
				Comp->AddInstances(Mine, false, true);
				Tufts += Mine.Num();
			}
			Actors.Add(Plants);
		}
	}
	BuildMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	UE_LOG(LogSovereignRealms, Log, TEXT("shore: %s (%d cells sampled on %d x %d of %.0f cm)"), *Describe(), Sampled.GetValue(), DimX, DimY, ShoreCell);
}
