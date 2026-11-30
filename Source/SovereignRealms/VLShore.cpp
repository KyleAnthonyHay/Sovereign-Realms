#include "VLShore.h"

#include "SovereignRealms.h"
#include "VLForest.h"
#include "VLGrid.h"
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
	constexpr float ShoreMargin = 1000.f;        // cm beyond the ground's bounds the shore may reach
	constexpr float Repeat = 400.f;         // cm one tiling texture covers (64 texels of 6.25 cm): the ground's texel grid
	constexpr float LowTop = 100.f;         // land no higher than this over the sea is the shore's own (ledges, rocks, low banks): the beach builds over it
	constexpr int32 Tread = 2;              // cells per terrace step (a metre a half-metre rise)
	constexpr int32 BeachCells = 7;         // the sand's width (the last three of it wet), before the coast's wobble
	constexpr int32 Rubble = 2;             // at a cliff: two steps of stone at its foot
	constexpr int32 ShoreReach = 20;             // cells from the land the shore can reach at most (10 m)
	constexpr float BerthKeep = 1400.f;     // no shore this near anything paved at the water (a quay, a pier, a dock, a bridge: ships lie alongside them)
	constexpr float ThingKeep = 400.f;      // nor this near anything else standing at the water (a building on the bank, a boat)
	constexpr float RiverKeep = 400.f;      // nor where fresh water, above the sea's level, comes down to it
	constexpr int32 MinLand = 80;           // cells of high ground together that count as land (less: a rock, a ledge)
	constexpr int32 RimReach = 4;           // cells round a cell of the land's edge over which its height is the highest ground
	constexpr int32 TileCells = 52;         // one mesh per 26 m, as the ground's tiles
	constexpr float AOLevel[4] = { 1.f, 0.86f, 0.73f, 0.62f };     // the ground's corner shading for 0..3 occluding neighbours (voxlib.AO_LEVELS)
	constexpr float ShoreFar = -1.0e9f;

	TAutoConsoleVariable<int32> CVarShoreOn(TEXT("vl.Shore.On"), 1, TEXT("1: the maps get their beaches when they open (UVLShore). 0: the coast as the level file has it"));

	enum EKind : uint8 { KNone = 0, KSand, KWet, KTerrace, KRubble };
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
	};

	/** A chamfer distance transform (cells; 1 straight, 1.4142 diagonal) from the cells where Src is set, with the
	 *  nearest source's index in Near. Beyond Limit cells the distance is left at Limit + 1. */
	void Distance(const TArray<uint8>& Src, int32 DimX, int32 DimY, float Limit, TArray<float>& D, TArray<int32>* Near)
	{
		const int32 N = DimX * DimY;
		D.SetNumUninitialized(N);
		if (Near)
		{
			Near->SetNumUninitialized(N);
		}
		for (int32 i = 0; i < N; ++i)
		{
			D[i] = Src[i] ? 0.f : Limit + 1.f;
			if (Near)
			{
				(*Near)[i] = Src[i] ? i : INDEX_NONE;
			}
		}
		auto Relax = [&](int32 x, int32 y, int32 dx, int32 dy, float Cost)
		{
			const int32 nx = x + dx, ny = y + dy;
			if (nx < 0 || ny < 0 || nx >= DimX || ny >= DimY)
			{
				return;
			}
			const int32 i = y * DimX + x, n = ny * DimX + nx;
			if (D[n] + Cost < D[i])
			{
				D[i] = D[n] + Cost;
				if (Near)
				{
					(*Near)[i] = (*Near)[n];
				}
			}
		};
		for (int32 y = 0; y < DimY; ++y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				Relax(x, y, -1, 0, 1.f); Relax(x, y, 0, -1, 1.f); Relax(x, y, -1, -1, 1.4142f); Relax(x, y, 1, -1, 1.4142f);
			}
		}
		for (int32 y = DimY - 1; y >= 0; --y)
		{
			for (int32 x = DimX - 1; x >= 0; --x)
			{
				Relax(x, y, 1, 0, 1.f); Relax(x, y, 0, 1, 1.f); Relax(x, y, 1, 1, 1.4142f); Relax(x, y, -1, 1, 1.4142f);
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
	if (CVarShoreOn.GetValueOnGameThread() != 0)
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
	return FString::Printf(TEXT("%d tile(s) of beach along the sea at %.2f m: %d columns (%d of terraces, %d at cliffs), %d quads, %d stone clusters, %d grass tufts, built in %.0f ms"),
		Tiles, SeaZ / 100.f, Columns, Terraced, Cliffs, Quads, Pebbles, Tufts, BuildMs);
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
	Tiles = Columns = Quads = Pebbles = Tufts = Terraced = Cliffs = 0;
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
	TArray<uint8> CoarseBand;
	CoarseBand.Init(0, CX * CY);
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
			for (int32 dy = -Band; dy <= Band; ++dy)
			{
				for (int32 dx = -Band; dx <= Band; ++dx)
				{
					const int32 nx = x + dx, ny = y + dy;
					if (nx >= 0 && ny >= 0 && nx < CX && ny < CY)
					{
						CoarseBand[ny * CX + nx] = 1;
					}
				}
			}
		}
	}
	CT.Empty();
	CW.Empty();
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
	TArray<uint8> Class;
	T.Init(ShoreFar, N);
	Class.Init(CNone, N);
	FThreadSafeCounter Sampled;
	ParallelFor(TEXT("VLShoreFine"), DimY, 1, [&](int32 y)
	{
		int32 Count = 0;
		FPhysicsCommand::ExecuteRead(World->GetPhysicsScene(), [&]()
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				if (!CoarseBand[(y / Sub) * CX + (x / Sub)])
				{
					continue;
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
					}
					else if (!HitActor || !UVLRocks::IsRock(HitActor))
					{
						C = bPaved && Hit.ImpactPoint.Z < Sea + 400.f ? CBerth : CThing;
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
	CoarseBand.Empty();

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
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CHigh ? 1 : 0; }
	Distance(Src, DimX, DimY, ShoreReach + 2.f, DHigh, &NearHigh);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CBerth ? 1 : 0; }
	Distance(Src, DimX, DimY, BerthKeep / ShoreCell + 2.f, DBerth, nullptr);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CThing ? 1 : 0; }
	Distance(Src, DimX, DimY, ThingKeep / ShoreCell + 2.f, DThing, nullptr);
	for (int32 i = 0; i < N; ++i) { Src[i] = Class[i] == CRiver ? 1 : 0; }
	Distance(Src, DimX, DimY, RiverKeep / ShoreCell + 2.f, DRiver, nullptr);
	Src.Empty();

	// ---- the columns: where the beach lies and how high each block of it stands
	TArray<FColumn> Col;
	Col.SetNum(N);
	const float BeachZ = Sea + BeachUp, WetZ = Sea + WetUp;
	auto InHull = [&](const FVector2D& P)
	{
		for (const FHull& H : Hulls)
		{
			const FVector2D D = P - H.At;
			const float Along = FVector2D::DotProduct(D, H.Fwd), Across = FVector2D::DotProduct(D, FVector2D(-H.Fwd.Y, H.Fwd.X));
			if (Along > VLTroopShipDeck::SternX - 300.f && Along < VLTroopShipDeck::StemX + 300.f && FMath::Abs(Across) < VLTroopShipDeck::HalfBeam + 300.f)
			{
				return true;
			}
		}
		return false;
	};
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
			const float D = DHigh[i];
			if (D < 0.5f || D > ShoreReach)
			{
				continue;
			}
			if (DBerth[i] * ShoreCell < BerthKeep || DThing[i] * ShoreCell < ThingKeep || DRiver[i] * ShoreCell < RiverKeep || InHull(Origin + FVector2D(x + 0.5f, y + 0.5f) * ShoreCell))
			{
				continue;
			}
			// the land's height here: terraces down to the beach where it is low, a cliff with rubble at its foot where it is not
			const float RimZ = Rim[NearHigh[i]];
			const bool bCliff = RimZ - Sea > TerraceRim;
			const int32 Steps = bCliff ? Rubble : FMath::Max(FMath::CeilToInt((RimZ - BeachZ) / BeachUp) - 1, 0);
			const int32 TerraceW = bCliff ? Rubble : Steps * Tread;
			// the coast wobbles: the sand's width wanders a block or two along the shore
			const int32 Wobble = FMath::FloorToInt(Noise(x, y, 16, 5) * 3.f) - 1 + FMath::FloorToInt(Noise(x, y, 40, 9) * 2.f);
			const int32 Width = TerraceW + FMath::Max(BeachCells + Wobble, 4);
			const int32 Di = FMath::CeilToInt(D - 0.3f);           // 1: against the land
			if (Di > Width)
			{
				continue;
			}
			float Top;
			if (Di >= Width)
			{
				Top = WetZ;                 // the last ring, a quarter block down: the waterline's edge
				C.Kind = KWet;
			}
			else if (Di > TerraceW)
			{
				Top = BeachZ;
				C.Kind = Di >= Width - 1 ? KWet : KSand;
			}
			else
			{
				const int32 K = bCliff ? (Rubble - Di + 1) : FMath::CeilToInt(float(TerraceW - Di + 1) / Tread);
				Top = BeachZ + K * BeachUp;
				C.Kind = bCliff ? KRubble : KTerrace;
				if (!bCliff)
				{
					Top = FMath::Min(Top, RimZ - ShoreCourse);       // (never over the land it leads up to)
				}
			}
			if (C.Ground >= Top - 1.f)
			{
				// the level's own ground stands out of the sand here: a low ledge is covered with a course of it
				// (the beach then steps up with it); a taller rock stands out of the beach, a cluster of stone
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
			if (bCliff) { ++Cliffs; } else { ++Terraced; }
		}
	}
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
	const FLinearColor SandBase(0.80f, 0.72f, 0.47f), WetBase(0.42f, 0.36f, 0.21f), White(1.f, 1.f, 1.f);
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
							if (C.Kind == KTerrace) { Slot = Depth == 0 ? SlotGrassSide : SlotDirt; }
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
					// on the dry sand: here and there a small cluster of stones, and tufts of grass
					if (C.Kind == KSand)
					{
						const float H = HashF(x, y, 21);
						bool bOpen = true;        // (not against a terrace or a rock: the clusters lie out on the sand)
						for (int32 n = 0; n < 4; ++n)
						{
							bOpen &= TopOf(x + Nx[n], y + Ny[n]) <= C.Top + 1.f;
						}
						if (bOpen && H < 0.03f)
						{
							const int32 Stones = 1 + int32(Hash(x, y, 22) % 3);
							const FLinearColor Grey = Tint(FLinearColor(0.95f, 0.95f, 0.95f), x, y, 0.08f, 0.02f, 7);
							const FLinearColor Cs[4] = { Grey, Grey, Grey, Grey };
							for (int32 s = 0; s < Stones; ++s)
							{
								const uint32 Hs = Hash(x, y, 30 + s);
								const float Sx = X0 + ((Hs & 1) ? ShoreCell * 0.5f : 0.f), Sy = Y0 + ((Hs & 2) ? ShoreCell * 0.5f : 0.f);
								const float Hgt = ((Hs & 4) && s == 0) ? 2.f * ShoreCourse : ShoreCourse;
								const float Sx1 = Sx + ShoreCourse, Sy1 = Sy + ShoreCourse, Zt = C.Top + Hgt;
								M.Face(2, 1, Zt, Sx, Sx1, Sy, Sy1, Cs, SlotStone);
								M.Face(0, 1, Sx1, Sy, Sy1, C.Top, Zt, Cs, SlotStone);
								M.Face(0, -1, Sx, Sy, Sy1, C.Top, Zt, Cs, SlotStone);
								M.Face(1, 1, Sy1, Sx, Sx1, C.Top, Zt, Cs, SlotStone);
								M.Face(1, -1, Sy, Sx, Sx1, C.Top, Zt, Cs, SlotStone);
							}
							++Pebbles;
						}
						else if (H > 0.95f)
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
