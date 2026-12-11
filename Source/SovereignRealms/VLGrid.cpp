#include "VLGrid.h"
#include "VLConstruction.h"
#include "VLWaterWall.h"
#include "VLBattle.h"
#include "SovereignRealms.h"
#include "VLForest.h"
#include "VLMaps.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Async/ParallelFor.h"
#include "HAL/IConsoleManager.h"
#include "Hash/CityHash.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"

namespace
{
	const FIntPoint Neighbours[8] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1} };
	constexpr float Diag = 1.41421356f;
	constexpr float UnitHeight = 170.f;     // what must be clear over a floor
	constexpr float UnitRadius = 38.f;      // (the capsule is 40: a hair under, so a gap it just fits is not lost to rounding)
	constexpr int32 MaxLayers = 5;

	int32 DirIndex(int32 Dx, int32 Dy)
	{
		for (int32 n = 0; n < 8; ++n)
		{
			if (Neighbours[n].X == Dx && Neighbours[n].Y == Dy)
			{
				return n;
			}
		}
		return -1;
	}

	struct FOpen
	{
		float F;
		int32 I;
	};
	struct FOpenLess { bool operator()(const FOpen& A, const FOpen& B) const { return A.F < B.F; } };

	// The level is sampled (and joined) on worker threads, row by row; 0: cell after cell on the game thread, as it
	// was. The grid is the same either way (vl.Opt.GridChecksum 1 logs a checksum of it to compare).
	TAutoConsoleVariable<int32> CVarParallelGrid(TEXT("vl.Opt.ParallelGrid"), 1, TEXT("1: the path grid is sampled on worker threads (the same grid, sooner). 0: on the game thread only"));
	TAutoConsoleVariable<int32> CVarFastRegions(TEXT("vl.Opt.FastRegions"), 1, TEXT("1: the grid's regions of connected ground are worked out in one pass over the nodes in order (the same regions, sooner). 0: by the flood"));
	TAutoConsoleVariable<int32> CVarRouteMemo(TEXT("vl.Opt.RouteMemo"), 1,
		TEXT("1: a one-walker route search between the same two nodes of the same grid is answered from the last answer (a stuck unit planning again, the commander weighing the same route). 2: searched anyway and compared with the memo (logs a difference). 0: always searched"));
	TAutoConsoleVariable<int32> CVarParallelRoutes(TEXT("vl.Opt.ParallelRoutes"), 1,
		TEXT("1: the routes a commander weighs when it sends a raid or a flank out are searched side by side on worker threads first (UVLGrid::PrewarmRoutes; the same routes). 0: one after another on the game thread"));
	TAutoConsoleVariable<int32> CVarFastFlood(TEXT("vl.Opt.FastFlood"), 1,
		TEXT("1: the route search reads a node's wall flag from a byte array of its own and counts its starts with a stamp (the same search, sooner). 0: as it was"));
	TAutoConsoleVariable<int32> CVarGridChecksum(TEXT("vl.Opt.GridChecksum"), 0, TEXT("1: log a checksum of the path grid whenever it is built or a part of it sampled again"));
	TAutoConsoleVariable<int32> CVarIncrementalGrid(TEXT("vl.Opt.IncrementalGrid"), 1,
		TEXT("1: UVLGrid::RebuildAreas updates Region/FootRegion and search arrays incrementally when boundary connectivity is unchanged (exact local BFS certificate; falls back to full relabel on any split/merge). 0: full relabel every time"));
	// (batch 4, the owner 2026-11-30: no invisible walls in the forests; only the water's)
	TAutoConsoleVariable<int32> CVarBarriers(TEXT("vl.Barriers"), 0,
		TEXT("1: the levels' hidden walls tagged Barrier block pawns again (round the meadows, along the rims, the lid over the forest floor), as before batch 4. 0: they stop nothing; the water wall alone keeps troops in. Read when a map opens"));
	TAutoConsoleVariable<int32> CVarWaterWall(TEXT("vl.WaterWall"), 1,
		TEXT("1: a wall nobody sees along every shore keeps troops out of the water (built with the path grid). 0: none (the grid still routes nobody into the water). Read when a map opens"));
	// (2026-12-09, the owner: troops wade on the second-generation maps)
	TAutoConsoleVariable<int32> CVarWade(TEXT("vl.Wade"), 1,
		TEXT("1: on the second-generation maps that wade (VLMaps::Wades: not Highcliff Reach, whose rivers are crossed by its bridges) units walk in water up to vl.Wade.Depth deep: through the rivers on their beds, and the strip of shallows off a beach; the water wall stands where the bed drops. 0: no floor under water there either. Read when a map opens"));
	TAutoConsoleVariable<float> CVarWadeDepth(TEXT("vl.Wade.Depth"), 85.f,
		TEXT("The deepest water a unit wades in on a second-generation map, cm (the beds are made 25 to 75 cm deep where units cross and 100 or more where they do not). Read when a map opens"));
	// (2026-12-10, the owner's picture of the hero standing on top of Lanternwick Falls' great waterfall)
	TAutoConsoleVariable<int32> CVarFallWall(TEXT("vl.FallWall"), 1,
		TEXT("1: on the second-generation maps the foot of every fall of 2 m and more has no floor over its water (the rock that faces the fall) and the water wall stands at its lip and along the banks beside its sheet, so nobody stands on the falling water or walks off the drop (UVLGrid::MarkFalls). 0: as before. Read when a map opens"));
	TAutoConsoleVariable<int32> CVarEdgeWall(TEXT("vl.EdgeWall"), 1,
		TEXT("1: hidden walls round the map's ground, wherever it ends in nothing (not at water), stop pawns walking off the world (UVLGrid::BuildEdgeWall). 0: none. Read when a map opens"));
	// (the dead zone audit, 2026-11-30: with the Barrier walls gone, troops dropped onto ground they could not leave)
	TAutoConsoleVariable<int32> CVarTrapWall(TEXT("vl.TrapWall"), 1,
		TEXT("1: posts nobody sees at the rim of every drop onto ground with no way back (a sunken bank, a beach under a cliff, a pit: vl.DeadZones), and routes that leave a ledge by its drop. 0: neither. Read when a map opens"));
	// (2026-12-09, the owner on Highcliff: "it should know that it can jump and incorporate that in its pathfinding")
	TAutoConsoleVariable<int32> CVarHops(TEXT("vl.Hops"), 1,
		TEXT("1: ledges of the terrain up to two blocks high (UVLGrid::HopHeight) are joined in the path grid as hops: troops and heroes route over them, jumping up and stepping off down; the catapult does not. 0: none (a ledge higher than a step stops every route, as before). Read when a map opens"));
	const int32 OppositeSide[8] = { 1, 0, 3, 2, 7, 6, 5, 4 };
}

FBoxSphereBounds UVLWaterWall::CalcBounds(const FTransform& LocalToWorld) const
{
	if (Body && Body->AggGeom.GetElementCount() > 0)
	{
		return FBoxSphereBounds(Body->AggGeom.CalcAABB(LocalToWorld));
	}
	return FBoxSphereBounds(LocalToWorld.GetLocation(), FVector(1.f), 1.f);
}

UVLGrid* UVLGrid::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLGrid>() : nullptr;
}

bool UVLGrid::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLGrid::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	ApplyLevelCollision(&InWorld);
}

bool UVLGrid::IsUnseen(const AActor* Actor)
{
	return Actor && (Actor->ActorHasTag(TEXT("Barrier")) || Actor->ActorHasTag(TEXT("Water")) || Actor->ActorHasTag(TEXT("Backdrop"))
		|| (Actor->IsHidden() && Actor->IsA<AStaticMeshActor>()));
}

void UVLGrid::ApplyLevelCollision(UWorld* World)
{
	if (!World)
	{
		return;
	}
	int32 Walls = 0, Sheets = 0, Scenery = 0, Barriers = 0;
	const bool bBarriers = CVarBarriers.GetValueOnGameThread() != 0;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		UStaticMeshComponent* Comp = It->GetStaticMeshComponent();
		if (!Comp)
		{
			continue;
		}
		if (It->ActorHasTag(TEXT("Backdrop")))
		{
			Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);     // (also ends "use default collision")
			++Scenery;
		}
		else if (It->ActorHasTag(TEXT("Water")))
		{
			Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Comp->SetCollisionObjectType(ECC_WorldDynamic);
			Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
			Comp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			++Sheets;
		}
		else if (It->ActorHasTag(TEXT("Barrier")) && !bBarriers)
		{
			// (batch 4) the walls round the meadows and the lid over the forest floor are gone: troops walk into the
			// woods, up the slopes the grid joins, to the water's edge (BuildWaterWall keeps them out of the water)
			Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			++Barriers;
		}
		else if (It->ActorHasTag(TEXT("Barrier")) || (It->IsHidden() && It->Tags.Num() == 0 && It->GetActorEnableCollision()))
		{
			// (a hidden actor with tags is something else: a razed building, hidden with its collision off)
			Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Comp->SetCollisionObjectType(ECC_WorldStatic);
			Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
			Comp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			++Walls;
		}
	}
	// a forest's crowns and undergrowth stop nothing, whatever the level file says (its trunks block as they are)
	int32 Leafy = 0;
	for (TActorIterator<AVLForest> It(World); It; ++It)
	{
		for (const FVLForestKind& Kind : It->Kinds)
		{
			if (Kind.Part != EVLForestPart::Trunk && Kind.Component && Kind.Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
			{
				Kind.Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
				++Leafy;
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("level collision: %d hidden wall(s) block pawns only, %d Barrier wall(s) stop nothing (vl.Barriers %d), %d water sheet(s) and %d backdrop(s) stop nothing, %d forest kind(s) had collision taken off"),
		Walls, Barriers, bBarriers ? 1 : 0, Sheets, Scenery, Leafy);
}

bool UVLGrid::EnsureBuilt()
{
	if (!bTried)
	{
		Build();
	}
	return IsBuilt();
}

void UVLGrid::Build()
{
	bTried = true;
	Nodes.Reset();
	DimX = DimY = 0;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	ApplyLevelCollision(World);     // (again: cheap, and the floors below must not be found on a hidden wall's top)
	if (AActor* Old = WaterWall.Get())
	{
		Old->Destroy();             // (built again below, from the new grid)
	}
	WaterWall = nullptr;
	// (Highcliff wades in its sea only, FVLMap::WadeTop: its rivers are crossed by the bridges, the wall stands at their waterline)
	WadeTop = VLMaps::WadeTop(World);
	// (2026-12-11: a map may wade deeper than the game's 85 cm, FVLMap::WadeDepth: Baal-Perazim, 110)
	const float MapWade = VLMaps::WadeDepth(World);
	WadeMax = CVarWade.GetValueOnGameThread() != 0 && VLMaps::Wades(World) ? FMath::Clamp(MapWade > 0.f ? MapWade : CVarWadeDepth.GetValueOnGameThread(), 0.f, 120.f) : 0.f;
	const double T0 = FPlatformTime::Seconds();
	const bool bParallel = CVarParallelGrid.GetValueOnGameThread() != 0;
	Cell = FMath::Max(CellSize, 10.f);

	// the ground (where the search for floors stops) and the water
	FBox Bounds(ForceInit);
	TSet<const UPrimitiveComponent*> Ground;
	TArray<UStaticMeshComponent*> Water;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLGrid), true);
	Landmarks.Reset();
	Anchors.Reset();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		// (pawns, and the edge wall of an earlier Build: it is built again from this grid, after it. Its boxes block
		// pawns, so the capsule test would take the cells beside it out and the next wall would creep inward)
		if (It->IsA<APawn>() || *It == EdgeWall.Get())
		{
			Params.AddIgnoredActor(*It);
			continue;
		}
		if (It->ActorHasTag(TEXT("Landmass")))
		{
			Landmarks.Add(It->GetActorLocation());      // (a land of the map: MarkMajor)
		}
		if (It->ActorHasTag(TEXT("Name:Castle")))
		{
			Anchors.Add(It->GetActorLocation());        // (where the towns are: MarkMajor)
		}
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(*It);
		UStaticMeshComponent* Comp = SMA ? SMA->GetStaticMeshComponent() : nullptr;
		const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
		if (!Mesh)
		{
			continue;
		}
		if (It->ActorHasTag(TEXT("Water")))
		{
			Water.Add(Comp);
			Params.AddIgnoredActor(*It);
			continue;
		}
		const FString Name = Mesh->GetName();
		if (It->ActorHasTag(TEXT("Ground")) || Name.StartsWith(TEXT("SM_Terrain")) || Name.StartsWith(TEXT("SM_Flat_")))
		{
			Ground.Add(Comp);
			Bounds += Comp->Bounds.GetBox();
		}
	}
	if (!Bounds.IsValid)
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("GRID: no ground in this level (no actor tagged Ground, no SM_Terrain / SM_Flat mesh)"));
		return;
	}
	// cell centres on the middles of the quarter-block columns of the voxel ground, never on their seams
	Origin = FVector2D(FMath::FloorToFloat(Bounds.Min.X / Cell) * Cell + 12.5f, FMath::FloorToFloat(Bounds.Min.Y / Cell) * Cell + 12.5f);
	DimX = FMath::CeilToInt((Bounds.Max.X - Origin.X) / Cell);
	DimY = FMath::CeilToInt((Bounds.Max.Y - Origin.Y) / Cell);
	const int32 N = DimX * DimY;
	First.Init(0, N);
	Count.Init(0, N);
	WaterZ.Init(-BIG_NUMBER, N);
	const float Top = Bounds.Max.Z + 4000.f;
	const float Bottom = Bounds.Min.Z - 20.f;

	// water: each sheet is asked where its surface lies over the cells under its bounds (it has collision for these
	// queries only: the level builder turned every channel off)
	FCollisionQueryParams WaterParams(SCENE_QUERY_STAT(VLGridWater), true);
	for (UStaticMeshComponent* Sheet : Water)
	{
		const FBox Box = Sheet->Bounds.GetBox();
		const FIntPoint Lo = ToCellClamped(FVector2D(Box.Min.X, Box.Min.Y)), Hi = ToCellClamped(FVector2D(Box.Max.X, Box.Max.Y));
		// (a row of cells is one task: each writes its own cells of WaterZ only, and only reads the sheet)
		ParallelFor(TEXT("VLGridWater"), Hi.Y - Lo.Y + 1, 1, [&](int32 Row)
		{
			// (the physics scene is locked for reading once for the row: each trace's own lock is then only counted,
			// and the workers do not queue at the scene's lock for every cell)
			FPhysicsCommand::ExecuteRead(World->GetPhysicsScene(), [&]()
			{
				const int32 y = Lo.Y + Row;
				for (int32 x = Lo.X; x <= Hi.X; ++x)
				{
					const FVector2D P = CellCentre(FIntPoint(x, y));
					FHitResult Hit;
					if (Sheet->LineTraceComponent(Hit, FVector(P.X, P.Y, Box.Max.Z + 50.f), FVector(P.X, P.Y, Box.Min.Z - 50.f), WaterParams))
					{
						WaterZ[y * DimX + x] = FMath::Max(WaterZ[y * DimX + x], float(Hit.ImpactPoint.Z));
					}
				}
			});
		}, bParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);
	}
	MarkFalls();
	const double T1 = FPlatformTime::Seconds();

	// floors
	SampleTop = Top;
	SampleBottom = Bottom;
	int32 Wet = 0, Tight = 0, Inside = 0;
	Nodes.Reserve(N);
	SampleCells(World, FIntPoint(0, 0), FIntPoint(DimX - 1, DimY - 1), TConstArrayView<FIntRect>(), Params, Ground, Wet, Tight, Inside);
	const double T2 = FPlatformTime::Seconds();

	// joins: a step of at most StepHeight to the neighbouring cell's nearest floor; diagonals only between joined sides
	// (each node writes its own joins only, from floors that no longer change: the nodes are shared out to the workers.
	// The diagonals read the sides of other nodes, all written by then, and write the node's own diagonals)
	// (2026-12-09) else a hop over a ledge of the terrain (HopHeight), checked from its lower end (a few scene queries
	// on the workers, as the floors' own), and kept where both ends have it (FixHops)
	const EParallelForFlags JoinFlags = bParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread;
	bHopsOn = CVarHops.GetValueOnGameThread() != 0 && HopHeight > StepHeight;
	ParallelFor(TEXT("VLGridSides"), Nodes.Num(), 8192, [this, World, &Params, &Ground](int32 I)
	{
		JoinSides(I, World, Params, Ground, bHopsOn);
	}, JoinFlags);
	ParallelFor(TEXT("VLGridDiagonals"), Nodes.Num(), 8192, [this](int32 I)
	{
		JoinDiagonals(I);
	}, JoinFlags);
	FixHops(FIntPoint(0, 0), FIntPoint(-1, -1));
	const double T3 = FPlatformTime::Seconds();

	// regions of connected ground (a hop joins: the troops jump it)
	int32 MainSize = 0;
	const int32 Regions = LabelRegions(MainSize);
	LabelFootRegions();
	const int32 NodeCount = Nodes.Num();
	const int32 SlackCap = NodeCount + 131072; // headroom for ~25+ building placements/collapses without reallocating 1.5M arrays
	Nodes.Reserve(SlackCap);
	if (FootRegion.Num() == NodeCount)
	{
		FootRegion.Reserve(SlackCap);
	}
	Cost.Reset(SlackCap); Cost.AddZeroed(NodeCount);
	Next.Reset(SlackCap); Next.SetNumUninitialized(NodeCount, EAllowShrinking::No);
	for (int32 i = 0; i < NodeCount; ++i) { Next[i] = INDEX_NONE; }
	Seen.Reset(SlackCap); Seen.AddZeroed(NodeCount);
	RouteMark.Reset(SlackCap); RouteMark.AddZeroed(NodeCount);
	Stamp = RouteStamp = 0;
	++Revision;
	SyncSearchArrays();
	const double T4 = FPlatformTime::Seconds();
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID built: %dx%d cells of %.0f cm, %d nodes in %d regions (the main one %d), rejected: %d under water (%d sheets), %d too tight, %d inside solids; in %.0f ms"),
		DimX, DimY, Cell, Nodes.Num(), Regions, MainSize, Wet, Water.Num(), Tight, Inside, (T4 - T0) * 1000.0);
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID hops: %d ledge(s) of the terrain from %.0f to %.0f cm joined for the units that jump (vl.Hops %d)"),
		NumHops, StepHeight, HopHeight, bHopsOn ? 1 : 0);
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID timing (%s): water %.0f ms, floors %.0f ms, joins %.0f ms, regions %.0f ms"), bParallel ? TEXT("worker threads") : TEXT("game thread only"),
		(T1 - T0) * 1000.0, (T2 - T1) * 1000.0, (T3 - T2) * 1000.0, (T4 - T3) * 1000.0);
	if (CVarGridChecksum.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID checksum %016llx (%d nodes, built %s)"), Checksum(), Nodes.Num(), bParallel ? TEXT("on worker threads") : TEXT("on the game thread"));
	}
	if (WadeMax > 0.f || VLMaps::IsSecondGen(World))
	{
		int32 Wading = 0;
		for (const FNode& Node : Nodes)
		{
			Wading += WaterZ[Node.Cell] > Node.Z + 15.f ? 1 : 0;
		}
		if (WadeMax > 0.f)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("GRID wading: a second-generation map, floors under up to %.0f cm of water are ground: %d node(s) in the water (vl.Wade, vl.Wade.Depth)"), WadeMax, Wading);
		}
		else
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("GRID wading: off on this second-generation map (%s): %d node(s) in the water, the water wall at the waterline"),
				VLMaps::Wades(World) ? TEXT("vl.Wade 0") : TEXT("FVLMap::bWade false"), Wading);
		}
	}
	BuildWaterWall();
	BuildTrapWall();
	BuildEdgeWall();
#if !UE_BUILD_SHIPPING
	CheckBridges();         // (a bridge that is no way over shows in the log of every test run: vl.Bridges)
#endif
	BuildEdgeLand();
}

int32 UVLGrid::CheckBridges()
{
	UWorld* World = GetWorld();
	if (!World || !IsBuilt())
	{
		return 0;
	}
	constexpr float Out = 800.f;        // how far past each end the ground is taken
	// the walk between two nodes (2D, by the route's corners); false: none, or it stops short of To
	auto Walk = [this](int32 From, int32 To, float& OutLen)
	{
		TArray<FVector> Path;
		const FVector S = NodePos(From), G = NodePos(To);
		OutLen = 0.f;
		if (!FindPath(S, G, Path) || Path.Num() == 0)
		{
			return false;
		}
		FVector Prev = S;
		for (const FVector& P : Path)
		{
			OutLen += FVector::Dist2D(Prev, P);
			Prev = P;
		}
		return FVector::Dist2D(Prev, G) < 150.f && FMath::Abs(Prev.Z - G.Z) < 150.f;
	};
	auto Far = [](float Len, float Straight) { return Len > Straight * 2.f + 2000.f; };
	int32 Num = 0, Cut = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("Name:Bridge")))
		{
			continue;
		}
		const UStaticMeshComponent* SMC = It->FindComponentByClass<UStaticMeshComponent>();
		if (!SMC || !SMC->GetStaticMesh())
		{
			continue;
		}
		++Num;
		// its long axis (the mesh's box, turned and scaled with it), its ends at the middle of the deck's line
		const FBox Local = SMC->GetStaticMesh()->GetBoundingBox();
		const FTransform& Xf = SMC->GetComponentTransform();
		const FVector Scale = Xf.GetScale3D().GetAbs();
		const FVector Ext = Local.GetExtent();
		const bool bAlongX = Ext.X * Scale.X >= Ext.Y * Scale.Y;
		const FVector Top(Local.GetCenter().X, Local.GetCenter().Y, Local.Max.Z);
		const FVector Half = bAlongX ? FVector(Ext.X, 0.f, 0.f) : FVector(0.f, Ext.Y, 0.f);
		const FVector EndA = Xf.TransformPosition(Top - Half), EndB = Xf.TransformPosition(Top + Half), Mid = Xf.TransformPosition(Top);
		const FVector2D Dir = FVector2D(EndB - EndA).GetSafeNormal();
		const FString Name = FString::Printf(TEXT("%s (%s) at (%.0f, %.0f)"), *It->GetName(), *SMC->GetStaticMesh()->GetName(), Mid.X, Mid.Y);
		// the deck: the floor nearest the top of its middle (the parapets' tops are a metre over it, the water far under)
		const int32 Deck = NearestNode(Mid, 6);
		if (Deck == INDEX_NONE || FMath::Abs(Nodes[Deck].Z - Mid.Z) > 400.f || FVector::Dist2D(NodePos(Deck), Mid) > 250.f)
		{
			++Cut;
			UE_LOG(LogSovereignRealms, Warning, TEXT("GRID bridge %s: CUT, no floor a unit stands on in the middle of its deck (its collision? something on it?)"), *Name);
			continue;
		}
		const float DeckZ = Nodes[Deck].Z;
		auto Past = [&](const FVector& End, float Sign)
		{
			return NearestNode(FVector(End.X + Dir.X * Sign * Out, End.Y + Dir.Y * Sign * Out, DeckZ), 8);
		};
		const int32 A = Past(EndA, -1.f), B = Past(EndB, 1.f);
		if (A == INDEX_NONE || B == INDEX_NONE)
		{
			++Cut;
			UE_LOG(LogSovereignRealms, Warning, TEXT("GRID bridge %s: CUT, no ground %.0f m past its %s end"), *Name, Out / 100.f, A == INDEX_NONE ? TEXT("first") : TEXT("second"));
			continue;
		}
		const float Straight = FVector::Dist2D(NodePos(A), NodePos(B));
		float Len = 0.f;
		if (Walk(A, B, Len) && !Far(Len, Straight))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("GRID bridge %s: a way over (%.1f m walked from %.0f m past one end to as far past the other, %.1f m straight)"),
				*Name, Len / 100.f, Out / 100.f, Straight / 100.f);
			continue;
		}
		++Cut;
		// which end does not land: the one whose ground is far round (or out of reach) from the deck
		FString Ends;
		for (int32 E = 0; E < 2; ++E)
		{
			const int32 To = E == 0 ? A : B;
			const FVector End = E == 0 ? EndA : EndB;
			float L = 0.f;
			const bool bWalk = Walk(Deck, To, L);
			if (!bWalk || Far(L, FVector::Dist2D(NodePos(Deck), NodePos(To))))
			{
				const FVector G = NodePos(To);
				Ends += FString::Printf(TEXT("; the end at (%.0f, %.0f, deck %.0f) does not land: the ground %.0f m past it, (%.0f, %.0f, %.0f), is %s from the deck"),
					End.X, End.Y, DeckZ, Out / 100.f, G.X, G.Y, G.Z, bWalk ? *FString::Printf(TEXT("%.0f m round"), L / 100.f) : TEXT("out of reach"));
			}
		}
		UE_LOG(LogSovereignRealms, Warning, TEXT("GRID bridge %s: CUT, %s from %.0f m past one end to as far past the other (%.1f m straight)%s"),
			*Name, Len > 0.f ? *FString::Printf(TEXT("%.0f m round"), Len / 100.f) : TEXT("no walk"), Out / 100.f, Straight / 100.f,
			Ends.IsEmpty() ? TEXT("; both ends reach the deck: the ground past them is cut off elsewhere") : *Ends);
	}
	if (Num > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID bridges: %d of %d a way over (vl.Bridges)"), Num - Cut, Num);
	}
	return Cut;
}

// ------------------------------------------------------------------------------------------------ joins and hops

void UVLGrid::JoinSides(int32 I, UWorld* World, const FCollisionQueryParams& Params, const TSet<const UPrimitiveComponent*>& Ground, bool bHops)
{
	FNode& Node = Nodes[I];
	const FIntPoint C = CellOf(I);
	Node.HopMask = 0;
	for (int32 n = 0; n < 4; ++n)
	{
		Node.Nb[n] = -1;
		const FIntPoint NC = C + Neighbours[n];
		if (!InGrid(NC))
		{
			continue;
		}
		const int32 NI = CellIdx(NC);
		float Best = StepHeight;
		for (int32 k = 0; k < Count[NI]; ++k)
		{
			const float D = FMath::Abs(Nodes[First[NI] + k].Z - Node.Z);
			if (D <= Best)
			{
				Best = D;
				Node.Nb[n] = First[NI] + k;
			}
		}
		if (Node.Nb[n] >= 0 || !bHops)
		{
			continue;
		}
		// no step there: a ledge of the terrain a jump climbs? (the nearest such floor in height)
		int32 Hop = INDEX_NONE;
		float BestHop = HopHeight;
		for (int32 k = 0; k < Count[NI]; ++k)
		{
			const float D = FMath::Abs(Nodes[First[NI] + k].Z - Node.Z);
			if (D <= BestHop)
			{
				BestHop = D;
				Hop = First[NI] + k;
			}
		}
		// checked from the lower end only (the higher takes it on trust: FixHops drops it if the lower did not)
		if (Hop != INDEX_NONE && (Nodes[Hop].Z > Node.Z ? HopOk(World, Params, Ground, I, Hop) : true))
		{
			Node.Nb[n] = Hop;
			Node.HopMask |= uint8(1 << n);
		}
	}
}

void UVLGrid::JoinDiagonals(int32 I)
{
	FNode& Node = Nodes[I];
	for (int32 n = 4; n < 8; ++n)
	{
		Node.Nb[n] = -1;
		const int32 SideA = DirIndex(Neighbours[n].X, 0), SideB = DirIndex(0, Neighbours[n].Y);
		const int32 A = Node.Nb[SideA], B = Node.Nb[SideB];
		if (A < 0 || B < 0 || (Node.HopMask & ((1 << SideA) | (1 << SideB))) != 0)
		{
			continue;           // (never round a hop: a corner cut over a ledge)
		}
		// the same corner cell reached both ways round, within a step of here
		const int32 ViaA = Nodes[A].Nb[SideB], ViaB = Nodes[B].Nb[SideA];
		if (ViaA >= 0 && ViaA == ViaB && (Nodes[A].HopMask & (1 << SideB)) == 0 && (Nodes[B].HopMask & (1 << SideA)) == 0
			&& FMath::Abs(Nodes[ViaA].Z - Node.Z) <= StepHeight)
		{
			Node.Nb[n] = ViaA;
		}
	}
	bool bWall = Node.HopMask != 0;     // (a hop's ends stand at a ledge's face or lip: hard against it)
	for (int32 n = 0; n < 8; ++n)
	{
		bWall |= Node.Nb[n] < 0;
	}
	Node.bNearWall = bWall;
}

bool UVLGrid::HopOk(UWorld* World, const FCollisionQueryParams& Params, const TSet<const UPrimitiveComponent*>& Ground, int32 Low, int32 High) const
{
	if (!World)
	{
		return false;
	}
	// both floors the terrain itself, or (jumpfix, the owner 2026-12-09: "they should be able to jump as part of their
	// pathing") a broad floor of the map that never moves: a bridge's deck or landing, a stair, a slab of a path. Never
	// a roof, a wall's top, a tower (anything of a side's: Selectable, Team:), a ship's deck (it moves), a fence or a
	// post (the floor must run on a unit's width round the cell's middle: a rail's or a post's top does not)
	for (const int32 End : { Low, High })
	{
		const FVector P = NodePos(End);
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, P + FVector(0.f, 0.f, 12.f), P - FVector(0.f, 0.f, 12.f), ECC_Visibility, Params) || Hit.bStartPenetrating)
		{
			return false;
		}
		const UPrimitiveComponent* Comp = Hit.GetComponent();
		if (Ground.Contains(Comp))
		{
			continue;
		}
		const AActor* Owner = Hit.GetActor();
		if (!Comp || !Owner || Comp->Mobility != EComponentMobility::Static || Owner->IsA<APawn>()
			|| ((Owner->ActorHasTag(TEXT("Selectable")) || Owner->Tags.ContainsByPredicate([](const FName& T) { return T.ToString().StartsWith(TEXT("Team:")); }))
				&& !Owner->ActorHasTag(TEXT("Name:Bridge"))))
		{
			return false;
		}
		const float Broad = UnitRadius * 0.85f;
		for (const FVector2D& Off : { FVector2D(Broad, 0.f), FVector2D(-Broad, 0.f), FVector2D(0.f, Broad), FVector2D(0.f, -Broad) })
		{
			const FVector Q(P.X + Off.X, P.Y + Off.Y, P.Z);
			FHitResult Under;
			if (!World->LineTraceSingleByChannel(Under, Q + FVector(0.f, 0.f, 12.f), Q - FVector(0.f, 0.f, 12.f), ECC_Visibility, Params) || Under.bStartPenetrating
				|| Under.ImpactNormal.Z < 0.7f)
			{
				return false;
			}
		}
	}
	// room over the lower one for the jump: its head goes a unit's height over the higher floor (a bridge's deck, an
	// overhang, a tunnel's roof over it: no hop)
	const FVector P = NodePos(Low);
	const float Lift = StepHeight + 4.f;
	FHitResult Up;
	return !World->LineTraceSingleByChannel(Up, P + FVector(0.f, 0.f, Lift), FVector(P.X, P.Y, Nodes[High].Z + UnitHeight + 20.f), ECC_Visibility, Params);
}

void UVLGrid::FixHops(const FIntPoint& Lo, const FIntPoint& Hi, bool bRecountAll)
{
	// a hop is kept only where it goes both ways (its lower end found the terrain and the headroom: HopOk), so the
	// regions stay pieces of ground walked (and jumped) both ways
	auto Fix = [this](int32 I)
	{
		FNode& Node = Nodes[I];
		for (int32 n = 0; n < 4 && Node.HopMask != 0; ++n)
		{
			if ((Node.HopMask & (1 << n)) == 0)
			{
				continue;
			}
			const int32 J = Node.Nb[n];
			const int32 Back = OppositeSide[n];
			if (J < 0 || Nodes[J].Nb[Back] != I || (Nodes[J].HopMask & (1 << Back)) == 0)
			{
				Node.Nb[n] = -1;
				Node.HopMask &= uint8(~(1 << n));
			}
		}
	};
	if (Hi.X < 0)
	{
		for (int32 I = 0; I < Nodes.Num(); ++I)
		{
			Fix(I);
		}
	}
	else
	{
		for (int32 y = FMath::Max(Lo.Y, 0); y <= FMath::Min(Hi.Y, DimY - 1); ++y)
		{
			for (int32 x = FMath::Max(Lo.X, 0); x <= FMath::Min(Hi.X, DimX - 1); ++x)
			{
				const int32 C = y * DimX + x;
				for (int32 k = 0; k < Count[C]; ++k)
				{
					Fix(First[C] + k);
				}
			}
		}
	}
	if (bRecountAll || Hi.X < 0)
	{
		int32 Ends = 0;
		for (const FNode& Node : Nodes)
		{
			Ends += FMath::CountBits(Node.HopMask);
		}
		NumHopEnds = Ends;
		NumHops = Ends / 2;
	}
}

void UVLGrid::LabelFootRegions()
{
	// the pieces of ground on foot alone (the catapult's): the regions without the hops. None to make without hops
	FootRegion.Reset();
	FootRegionSizes.Reset();
	MaxFootRegionId = 0;
	if (NumHops == 0)
	{
		return;
	}
	const int32 N = Nodes.Num();
	FootRegion.SetNumUninitialized(N, EAllowShrinking::No);
	// Union-find over non-hop edges (same single-pass algorithm as LabelRegions; ~3x faster than DFS flood).
	TArray<int32> Parent;
	Parent.SetNumUninitialized(N);
	static constexpr int32 OppositeDir[8] = { 1, 0, 3, 2, 7, 6, 5, 4 };
	const FNode* const All = Nodes.GetData();
	int32* const Par = Parent.GetData();
	bool bQuick = true;
	for (int32 I = 0; I < N && bQuick; ++I)
	{
		if (All[I].Region < 0)
		{
			Par[I] = -1;
			continue;
		}
		Par[I] = I;
		int32 Root = I;
		const uint8 Hops = All[I].HopMask;
		for (int32 n = 0; n < 8; ++n)
		{
			if ((Hops & (1 << n)) != 0)
			{
				continue;
			}
			const int32 J = All[I].Nb[n];
			if (J < 0)
			{
				continue;
			}
			if (All[J].Nb[OppositeDir[n]] != I || All[J].Region < 0 || (All[J].HopMask & (1 << OppositeDir[n])) != 0)
			{
				bQuick = false;
				break;
			}
			if (J < I)
			{
				int32 R = J;
				while (Par[R] != R)
				{
					Par[R] = Par[Par[R]];
					R = Par[R];
				}
				if (R < Root)
				{
					Par[Root] = R;
					Root = R;
				}
				else if (R > Root)
				{
					Par[R] = Root;
				}
			}
		}
	}
	int32 Label = 0;
	if (bQuick)
	{
		int32* const Out = FootRegion.GetData();
		FootRegionSizes.Reset();
		FootRegionSizes.Add(0);
		for (int32 I = 0; I < N; ++I)
		{
			if (Par[I] < 0)
			{
				Out[I] = -1;
				continue;
			}
			int32 R = I;
			while (Par[R] != R)
			{
				R = Par[R];
			}
			Par[I] = R;
			if (R == I)
			{
				Out[I] = ++Label;
				FootRegionSizes.Add(1);
			}
			else
			{
				const int32 F = Out[R];
				Out[I] = F;
				++FootRegionSizes[F];
			}
		}
		MaxFootRegionId = Label;
		return;
	}
	// Fallback DFS flood if any non-hop edge was asymmetric
	FootRegion.Init(0, N);
	FootRegionSizes.Reset();
	FootRegionSizes.Add(0);
	TArray<int32> Stack;
	for (int32 Seed = 0; Seed < N; ++Seed)
	{
		if (FootRegion[Seed] != 0)
		{
			continue;
		}
		if (Nodes[Seed].Region < 0)
		{
			FootRegion[Seed] = -1;      // (dead: no floor any more)
			continue;
		}
		FootRegion[Seed] = ++Label;
		int32 Size = 0;
		Stack.Push(Seed);
		while (Stack.Num() > 0)
		{
			const int32 I = Stack.Pop(EAllowShrinking::No);
			++Size;
			const FNode& Node = Nodes[I];
			for (int32 n = 0; n < 8; ++n)
			{
				const int32 J = Node.Nb[n];
				if (J >= 0 && (Node.HopMask & (1 << n)) == 0 && FootRegion[J] == 0)
				{
					FootRegion[J] = Label;
					Stack.Push(J);
				}
			}
		}
		FootRegionSizes.Add(Size);
	}
	MaxFootRegionId = Label;
}

int32 UVLGrid::NearestFoot(const FVector& Point, int32 MaxRing, int32 Foot) const
{
	// NearestNode (Region given, strict), for a piece of ground on foot
	if (DimX <= 0)
	{
		return INDEX_NONE;
	}
	const FVector2D P(Point);
	const FIntPoint C = ToCellClamped(P);
	const float WallCost = FMath::Square(Cell * 1.2f);
	float BestScore = TNumericLimits<float>::Max();
	int32 Best = INDEX_NONE;
	int32 Last = MaxRing;
	for (int32 R = 0; R <= Last; ++R)
	{
		for (int32 dy = -R; dy <= R; ++dy)
		{
			for (int32 dx = -R; dx <= R; ++dx)
			{
				const FIntPoint NC(C.X + dx, C.Y + dy);
				if (FMath::Max(FMath::Abs(dx), FMath::Abs(dy)) != R || !InGrid(NC))
				{
					continue;
				}
				const int32 CI = CellIdx(NC);
				for (int32 k = 0; k < Count[CI]; ++k)
				{
					const int32 I = First[CI] + k;
					if (FootOf(I) != Foot)
					{
						continue;
					}
					const FNode& Node = Nodes[I];
					const float Score = FVector2D::DistSquared(CellCentre(NC), P) + (R > 0 && Node.bNearWall ? WallCost : 0.f)
						+ FMath::Square(FMath::Min(FMath::Abs(Node.Z - float(Point.Z)), 400.f) * 0.25f);
					if (Score < BestScore)
					{
						BestScore = Score;
						Best = I;
					}
				}
			}
		}
		if (Best != INDEX_NONE && Last == MaxRing)
		{
			Last = FMath::Min(MaxRing, R + 1);
		}
	}
	return Best;
}

bool UVLGrid::HasHop(const FVector& From, TConstArrayView<FVector> Points) const
{
	// (the corners either side of a hop are the middles of the two cells, one cell apart: StringPull never straightens
	// across one. Nothing walked is that steep: a step is at most StepHeight per cell)
	FVector Prev = From;
	for (const FVector& P : Points)
	{
		if (FVector::DistSquared2D(Prev, P) < FMath::Square(Cell * 1.6f) && FMath::Abs(P.Z - Prev.Z) > StepHeight + 1.f
			&& FMath::Abs(P.Z - Prev.Z) < HopHeight + 30.f)
		{
			return true;
		}
		Prev = P;
	}
	return false;
}

void UVLGrid::BuildEdgeLand()
{
	constexpr int32 MaxDepth = 40;      // ground within 20 m of the side: the land runs out to it
	constexpr int32 Blur = 40;          // (20 m to either hand)
	int32 Land = 0, All = 0;
	for (int32 Side = 0; Side < 4; ++Side)
	{
		EdgeLand[Side].Reset();
		if (!IsBuilt() || DimX < 4 || DimY < 4)
		{
			continue;
		}
		const bool bAlongX = Side < 2;
		const int32 Len = bAlongX ? DimX : DimY;
		const int32 Across = bAlongX ? DimY : DimX;
		TArray<int32> Sum;              // (running sums of the raw lines)
		Sum.SetNumUninitialized(Len + 1);
		Sum[0] = 0;
		for (int32 i = 0; i < Len; ++i)
		{
			int32 Raw = 0;
			for (int32 d = 0; d < FMath::Min(MaxDepth, Across); ++d)
			{
				const FIntPoint C = bAlongX ? FIntPoint(i, Side == 0 ? d : DimY - 1 - d) : FIntPoint(Side == 2 ? d : DimX - 1 - d, i);
				const int32 CI = CellIdx(C);
				if (Count[CI] > 0)
				{
					Raw = 1;
					break;
				}
				if (WaterZ.IsValidIndex(CI) && WaterZ[CI] > -1e29f)
				{
					break;
				}
			}
			Sum[i + 1] = Sum[i] + Raw;
		}
		EdgeLand[Side].SetNumUninitialized(Len);
		for (int32 i = 0; i < Len; ++i)
		{
			const int32 A = FMath::Max(i - Blur, 0), E = FMath::Min(i + Blur + 1, Len);
			EdgeLand[Side][i] = float(Sum[E] - Sum[A]) / float(E - A);
		}
		Land += Sum[Len];
		All += Len;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID land edges: %d of %d line(s) round the map end in land (the rest in water or nothing)"), Land, All);
}

float UVLGrid::LandAtSide(int32 Side, const FVector2D& At) const
{
	if (Side < 0 || Side > 3 || EdgeLand[Side].Num() == 0 || !IsBuilt() || Cell <= 0.f)
	{
		return 0.f;
	}
	// (between two lines)
	const TArray<float>& Line = EdgeLand[Side];
	const double Along = FMath::Clamp(((Side < 2 ? At.X - Origin.X : At.Y - Origin.Y) / Cell) - 0.5, 0.0, double(Line.Num() - 1));
	const int32 I0 = FMath::Min(int32(Along), Line.Num() - 1), I1 = FMath::Min(I0 + 1, Line.Num() - 1);
	return FMath::Lerp(Line[I0], Line[I1], float(Along - I0));
}

float UVLGrid::LandEdgeNear(const FVector2D& At, float Near, float Far, FVector2D* OutOnEdge, float* OutBeyond) const
{
	const FBox2D B = GetBounds();
	const FVector2D In(FMath::Clamp(At.X, B.Min.X, B.Max.X), FMath::Clamp(At.Y, B.Min.Y, B.Max.Y));
	if (OutBeyond)
	{
		*OutBeyond = float(FVector2D::Distance(At, In));
	}
	// (inside the map, the nearest side's point; outside it, the map's nearest)
	const double Inside[4] = { At.Y - B.Min.Y, B.Max.Y - At.Y, At.X - B.Min.X, B.Max.X - At.X };
	if (OutOnEdge)
	{
		*OutOnEdge = In;
		if (In.Equals(At, 0.01))
		{
			int32 Best = 0;
			for (int32 Side = 1; Side < 4; ++Side)
			{
				Best = Inside[Side] < Inside[Best] ? Side : Best;
			}
			(Best < 2 ? OutOnEdge->Y : OutOnEdge->X) = Best == 0 ? B.Min.Y : Best == 1 ? B.Max.Y : Best == 2 ? B.Min.X : B.Max.X;
		}
	}
	float Share = 0.f;
	for (int32 Side = 0; Side < 4; ++Side)
	{
		if (Inside[Side] < Far)
		{
			Share = FMath::Max(Share, LandAtSide(Side, At) * (1.f - FMath::SmoothStep(Near, FMath::Max(Far, Near + 1.f), float(Inside[Side]))));
		}
	}
	return Share;
}

void UVLGrid::BuildEdgeWall()
{
	UWorld* World = GetWorld();
	if (AActor* Old = EdgeWall.Get())
	{
		Old->Destroy();
	}
	if (!World || !IsBuilt() || DimX < 4 || DimY < 4 || CVarEdgeWall.GetValueOnGameThread() == 0)
	{
		return;
	}
	constexpr int32 MaxDepth = 120;     // how far in from a side its ground is looked for (60 m)
	constexpr float Half = 25.f;        // half the thickness of the wall outside the side
	const float Lo = SampleBottom - 2000.f, Hi = SampleTop + 2000.f;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Spawn.ObjectFlags |= RF_Transient;
	AActor* Wall = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
	if (!Wall)
	{
		return;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Wall, TEXT("Root"), RF_Transient);
	Root->SetMobility(EComponentMobility::Static);
	Wall->SetRootComponent(Root);
	Root->RegisterComponent();
	Wall->Tags.Add(TEXT("Barrier"));        // (UVLGrid::IsUnseen: no click, aim or ship's chart stops at it)
	Wall->Tags.Add(TEXT("EdgeWall"));
	EdgeWall = Wall;
	const FBox2D B = GetBounds();
	int32 Boxes = 0, Cells = 0, Sides = 0;
	// Each side, line by line across it: from the side inward, the first cell with ground (a node) or water. Ground:
	// the empty cells before it (nothing to stand on: the void past the ground's edge) are filled, from a wall's
	// thickness outside the side to that cell, so no unit steps off the ground there, along it or across it. Water
	// first, or nothing within MaxDepth: open (the water wall keeps units out of the water; ships sail on).
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const bool bAlongX = Side < 2;
		const int32 Len = bAlongX ? DimX : DimY;
		const int32 Across = bAlongX ? DimY : DimX;
		TArray<int32> Fill;             // per line: the empty cells before its ground, or -1 (open)
		Fill.Init(-1, Len);
		for (int32 i = 0; i < Len; ++i)
		{
			for (int32 d = 0; d < FMath::Min(MaxDepth, Across); ++d)
			{
				const FIntPoint C = bAlongX ? FIntPoint(i, Side == 0 ? d : DimY - 1 - d) : FIntPoint(Side == 2 ? d : DimX - 1 - d, i);
				const int32 CI = CellIdx(C);
				if (Count[CI] > 0)
				{
					Fill[i] = d;
					++Cells;
					break;
				}
				if (WaterZ.IsValidIndex(CI) && WaterZ[CI] > -1e29f)
				{
					break;
				}
			}
		}
		bool bAny = false;
		for (int32 i = 0; i < Len;)
		{
			if (Fill[i] < 0)
			{
				++i;
				continue;
			}
			int32 j = i;
			while (j + 1 < Len && Fill[j + 1] == Fill[i])
			{
				++j;
			}
			// lines i..j: a box from the wall's thickness outside the side in to Fill cells inside it (the end lines'
			// boxes reach past the grid's corners)
			const double Base = bAlongX ? Origin.X : Origin.Y;
			const double A = Base + i * Cell - (i == 0 ? 2.0 * Half : 0.0);
			const double E = Base + (j + 1) * Cell + (j == Len - 1 ? 2.0 * Half : 0.0);
			const double In = Fill[i] * Cell;
			double C0, C1;      // across the side
			switch (Side)
			{
			case 0: C0 = B.Min.Y - 2.0 * Half; C1 = B.Min.Y + In; break;
			case 1: C0 = B.Max.Y - In; C1 = B.Max.Y + 2.0 * Half; break;
			case 2: C0 = B.Min.X - 2.0 * Half; C1 = B.Min.X + In; break;
			default: C0 = B.Max.X - In; C1 = B.Max.X + 2.0 * Half; break;
			}
			UBoxComponent* Box = NewObject<UBoxComponent>(Wall, NAME_None, RF_Transient);
			Box->SetMobility(EComponentMobility::Static);
			Box->SetupAttachment(Root);
			const double Mid = (A + E) * 0.5, Ext = (E - A) * 0.5, CM = (C0 + C1) * 0.5, CE = (C1 - C0) * 0.5;
			Box->SetRelativeLocation(bAlongX ? FVector(Mid, CM, (Lo + Hi) * 0.5f) : FVector(CM, Mid, (Lo + Hi) * 0.5f));
			Box->SetBoxExtent(bAlongX ? FVector(Ext, CE, (Hi - Lo) * 0.5f) : FVector(CE, Ext, (Hi - Lo) * 0.5f), false);
			Box->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCanEverAffectNavigation(false);
			Box->SetGenerateOverlapEvents(false);
			Box->SetHiddenInGame(true);
			Box->SetCastShadow(false);
			Wall->AddInstanceComponent(Box);
			Box->RegisterComponent();
			++Boxes;
			bAny = true;
			i = j + 1;
		}
		Sides += bAny ? 1 : 0;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID edge wall: %d box(es) on %d side(s), %d line(s) with ground, round X %.0f..%.0f Y %.0f..%.0f, z %.0f to %.0f (vl.EdgeWall)"),
		Boxes, Sides, Cells, B.Min.X, B.Max.X, B.Min.Y, B.Max.Y, Lo, Hi);
}

void UVLGrid::BuildWaterWall()
{
	UWorld* World = GetWorld();
	if (!World || !IsBuilt() || CVarWaterWall.GetValueOnGameThread() == 0)
	{
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	constexpr float Under = 250.f;          // how far it goes down under the water's surface
	constexpr float Over = 190.f;           // and up over the ground beside it: over a unit's head
	const int32 N = DimX * DimY;
	// (what the floors were sampled against: everything but pawns and the water's sheets)
	FCollisionQueryParams Solid(SCENE_QUERY_STAT(VLWaterWall), true);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->IsA<APawn>() || It->ActorHasTag(TEXT("Water")) || *It == WaterWall.Get())
		{
			Solid.AddIgnoredActor(*It);
		}
	}
	int32 Solids = 0;
	// per cell: a post's bottom and top (X, Y), or none
	TArray<FVector2f> Span;
	Span.SetNumUninitialized(N);
	TArray<uint8> Has;
	Has.Init(0, N);
	int32 Posts = 0, FallPosts = 0;
	for (int32 y = 0; y < DimY; ++y)
	{
		for (int32 x = 0; x < DimX; ++x)
		{
			const int32 C = y * DimX + x;
			const float W = WaterZ[C];
			if (W < -1e29f)
			{
				continue;
			}
			// (2026-12-10) the foot of a tall fall (MarkFalls)
			const bool bFall = FallTop.IsValidIndex(C) && FallTop[C] > -1e29f;
			float FallHi = -BIG_NUMBER, FallLo = BIG_NUMBER;
			// ground to stand on here near the water (a ford, a beach under a hand of water, a low pier over it): no
			// post. A floor high over it (a bridge's deck) only keeps the post's top under it
			float Cap = TNumericLimits<float>::Max();
			bool bStand = false;
			for (int32 k = 0; k < Count[C]; ++k)
			{
				const float Z = Nodes[First[C] + k].Z;
				// (wading: a floor in the shallows is one to stand on; one deeper than a unit wades, where there is
				// such a node at all, is not)
				bStand |= Z < W + UnitHeight + 40.f && Z > W - WetLimitAt(W) - 5.f;
				Cap = FMath::Min(Cap, Z - 50.f);
			}
			if (bStand)
			{
				continue;
			}
			// beside ground a unit stands on near the water's surface: the shore, a bank, a quay, the edge of a pier
			float Top = -BIG_NUMBER, Low = BIG_NUMBER;
			for (int32 n = 0; n < 8; ++n)
			{
				const FIntPoint NC = FIntPoint(x, y) + Neighbours[n];
				if (!InGrid(NC))
				{
					continue;
				}
				const int32 NI = CellIdx(NC);
				for (int32 k = 0; k < Count[NI]; ++k)
				{
					const FNode& Node = Nodes[First[NI] + k];
					// (wading: the bed of the shallows beside it counts too, so the wall stands at their far edge)
					if (Node.Region > 0 && Node.Z > W - FMath::Max(60.f, WadeFor(W) + 10.f) && Node.Z < W + 300.f)
					{
						Top = FMath::Max(Top, Node.Z);
						Low = FMath::Min(Low, Node.Z);
					}
					// (the upper pool's bed at the lip, the bank beside the falling sheet: however high over this water)
					else if (bFall && Node.Region > 0 && Node.Z >= W + 300.f && Node.Z < FallTop[C] + 80.f)
					{
						FallHi = FMath::Max(FallHi, Node.Z);
						FallLo = FMath::Min(FallLo, Node.Z);
					}
				}
			}
			if (FallHi > -1e29f)
			{
				// (no look for something solid in the cell, as below: the rock that faces the fall stands in it, and it is
				// what nobody is to step onto. From under the lower of the floors beside it to over a unit's head on the higher)
				const float FallTopZ = FMath::Min(FallHi + Over, Cap);
				if (FallTopZ > FallLo)
				{
					Span[C] = FVector2f(FMath::Min(FallLo, Top > -1e29f ? W : FallLo) - Under, FallTopZ);
					Has[C] = 1;
					++Posts;
					++FallPosts;
					continue;
				}
			}
			if (Top < W - FMath::Max(100.f, WadeFor(W) + 20.f))
			{
				continue;
			}
			// (wading: over the head of a unit that stands in the water beside it, and of one on the bank)
			const float Hi = FMath::Min(Top + Over, Cap);
			if (Hi <= W)
			{
				continue;
			}
			// (2026-12-02) not where something solid stands in the cell over the water at the height of the ground beside
			// it: a crate, a barrel, a lamp, a wall on a quay or a pier built out over the water (its deck under them has
			// no node: no room for a unit there). A post was put in each such cell, in the middle of the quay, and
			// the troops coming off a gangplank there jammed against it beside the nodes the grid gave them (Realm v3's
			// harbours: 17 of 24 short of their places). Water to step into still has its post: open water, or a bank
			// that falls to it too steeply to stand on
			{
				const FVector2D P = CellCentre(FIntPoint(x, y));
				FHitResult Hit;
				if (Count[C] == 0 && World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, Top + 260.f), FVector(P.X, P.Y, W + 1.f), ECC_Visibility, Solid) && !Hit.bStartPenetrating
					&& Hit.ImpactPoint.Z > W + 30.f && Hit.ImpactPoint.Z > Low - (Hit.ImpactNormal.Z > 0.7f ? StepHeight : 10.f))
				{
					++Solids;
					continue;
				}
			}
			Span[C] = FVector2f(W - Under, Hi);
			Has[C] = 1;
			++Posts;
		}
	}
	if (Posts == 0)
	{
		return;
	}
	int32 Boxes = 0, Pieces = 0;
	AddWallPieces(Span, Has, Boxes, Pieces);
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID water wall: %d cell(s) of shore, %d box(es) in %d piece(s), %.0f ms (vl.WaterWall); none in %d cell(s) where something solid stands over the water"), Posts, Boxes, Pieces, (FPlatformTime::Seconds() - T0) * 1000.0, Solids);
	if (FallPosts > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID fall wall: %d of those cells are at the lip of a tall fall or on the bank beside its sheet (vl.FallWall, vl.Wade.Audit)"), FallPosts);
	}
}

void UVLGrid::MarkFalls()
{
	const int32 N = DimX * DimY;
	FallTop.Init(-BIG_NUMBER, N);
	if (CVarFallWall.GetValueOnGameThread() == 0 || !VLMaps::IsSecondGen(GetWorld()))
	{
		return;
	}
	constexpr float FallMin = 200.f;        // a fall this high and more (a river's rapids and weirs, 1.25 m at most, are stepped down and waded)
	constexpr int32 Run = 9;                // cells: as far from the lip as the drawn sheet comes down to its pool (4.5 m)
	TArray<int32> Queue;
	TArray<uint8> Steps;
	Steps.Init(255, N);
	for (int32 y = 0; y < DimY; ++y)
	{
		for (int32 x = 0; x < DimX; ++x)
		{
			const int32 C = y * DimX + x;
			const float W = WaterZ[C];
			if (W < -1e29f)
			{
				continue;
			}
			float Up = -BIG_NUMBER;
			for (int32 n = 0; n < 4; ++n)
			{
				const FIntPoint NC = FIntPoint(x, y) + Neighbours[n];
				if (InGrid(NC) && WaterZ[CellIdx(NC)] > W + FallMin)
				{
					Up = FMath::Max(Up, WaterZ[CellIdx(NC)]);
				}
			}
			if (Up > -1e29f)
			{
				FallTop[C] = Up;
				Steps[C] = 0;
				Queue.Add(C);
			}
		}
	}
	const int32 Lips = Queue.Num();
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const int32 C = Queue[Head];
		if (Steps[C] >= Run)
		{
			continue;
		}
		const FIntPoint At(C % DimX, C / DimX);
		for (int32 n = 0; n < 8; ++n)
		{
			const FIntPoint NC = At + Neighbours[n];
			if (!InGrid(NC))
			{
				continue;
			}
			const int32 NI = CellIdx(NC);
			// (through the lower pool's own water only)
			if (Steps[NI] == 255 && WaterZ[NI] > -1e29f && FMath::Abs(WaterZ[NI] - WaterZ[C]) < 30.f)
			{
				FallTop[NI] = FallTop[C];
				Steps[NI] = Steps[C] + 1;
				Queue.Add(NI);
			}
		}
	}
	if (Lips > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID falls: %d cell(s) of water at the foot of a fall of %.0f m and more (%d at its lip): no floor over them up to the lip's height, the water wall round them (vl.FallWall)"),
			Queue.Num(), FallMin * 0.01f, Lips);
	}
}

void UVLGrid::LogWaterAudit() const
{
	UWorld* World = GetWorld();
	if (!World || !IsBuilt())
	{
		return;
	}
	// the falls
	TMap<int32, FBox2D> Falls;
	int32 FallCells = 0;
	for (int32 C = 0; C < FallTop.Num(); ++C)
	{
		if (FallTop[C] > -1e29f)
		{
			++FallCells;
			Falls.FindOrAdd(FMath::RoundToInt(FallTop[C]), FBox2D(ForceInit)) += CellCentre(FIntPoint(C % DimX, C / DimX));
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("WATER AUDIT: %d cell(s) at the foot of %d tall fall(s); the map wades to %.0f cm"), FallCells, Falls.Num(), WadeMax);
	for (const TPair<int32, FBox2D>& F : Falls)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("WATER AUDIT: a fall from %.2f m, its foot X %.0f..%.0f Y %.0f..%.0f"), F.Key * 0.01f, F.Value.Min.X, F.Value.Max.X, F.Value.Min.Y, F.Value.Max.Y);
	}
	// floors over the water of a wet cell, by what they stand on
	struct FKind
	{
		int32 Num = 0;
		FVector First = FVector::ZeroVector;
		float Lowest = BIG_NUMBER, Highest = -BIG_NUMBER;
	};
	TMap<FString, FKind> Kinds;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLWaterAudit), true);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->IsA<APawn>() || It->ActorHasTag(TEXT("Water")) || *It == WaterWall.Get() || *It == EdgeWall.Get())
		{
			Params.AddIgnoredActor(*It);
		}
	}
	int32 Over = 0;
	for (const FNode& Node : Nodes)
	{
		const float W = WaterZ[Node.Cell];
		if (W < -1e29f || Node.Z <= W + 15.f || Node.Region <= 0)
		{
			continue;
		}
		++Over;
		const FVector2D P = CellCentre(FIntPoint(Node.Cell % DimX, Node.Cell / DimX));
		FHitResult Hit;
		FString Name = TEXT("(nothing)");
		if (World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, Node.Z + 60.f), FVector(P.X, P.Y, Node.Z - 20.f), ECC_Visibility, Params))
		{
			const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Hit.GetComponent());
			Name = SMC && SMC->GetStaticMesh() ? SMC->GetStaticMesh()->GetName() : GetNameSafe(Hit.GetActor());
			// (the ground's chunks, the rock's and the cut stone's as one kind each)
			int32 Cut = INDEX_NONE;
			for (const TCHAR* Part : { TEXT("Ground_"), TEXT("Rock_"), TEXT("Cut_") })
			{
				Cut = Name.Find(Part);
				if (Cut != INDEX_NONE)
				{
					Name = Name.Left(Cut + FCString::Strlen(Part)) + TEXT("*");
					break;
				}
			}
		}
		FKind& K = Kinds.FindOrAdd(Name);
		if (K.Num++ == 0)
		{
			K.First = FVector(P.X, P.Y, Node.Z);
		}
		K.Lowest = FMath::Min(K.Lowest, Node.Z - W);
		K.Highest = FMath::Max(K.Highest, Node.Z - W);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("WATER AUDIT: %d floor(s) of the grid stand over the water of a wet cell, on %d kind(s) of thing"), Over, Kinds.Num());
	for (const TPair<FString, FKind>& K : Kinds)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("WATER AUDIT: %5d on %s, %.0f to %.0f cm over the water, the first at (%.0f, %.0f, %.0f)"), K.Value.Num, *K.Key, K.Value.Lowest, K.Value.Highest,
			K.Value.First.X, K.Value.First.Y, K.Value.First.Z);
	}
}

void UVLGrid::AddWallPieces(const TArray<FVector2f>& Span, const TArray<uint8>& Has, int32& Boxes, int32& Pieces)
{
	// (the water wall's posts, and the trap wall's after them: pieces of one actor)
	UWorld* World = GetWorld();
	const int32 N = DimX * DimY;
	AActor* Wall = WaterWall.Get();
	USceneComponent* Root = Wall ? Wall->GetRootComponent() : nullptr;
	if (!Wall)
	{
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Spawn.ObjectFlags |= RF_Transient;
		Wall = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
		if (!Wall)
		{
			return;
		}
		Root = NewObject<USceneComponent>(Wall, TEXT("Root"), RF_Transient);
		Root->SetMobility(EComponentMobility::Static);
		Wall->SetRootComponent(Root);
		Root->RegisterComponent();
		Wall->Tags.Add(TEXT("Barrier"));        // (UVLGrid::IsUnseen: no click, aim or ship's chart stops at it)
		Wall->Tags.Add(TEXT("WaterWall"));
		WaterWall = Wall;
	}
	// in tiles of 16 m, one body each; a post runs on over the cells next to it in a row (or a column) as one box
	constexpr float Post = 8.f;             // half a post's thickness: a unit (40 cm) on the cell beside it just touches it
	constexpr int32 Tile = 32;
	TArray<uint8> Taken;
	Taken.Init(0, N);
	for (int32 ty = 0; ty < DimY; ty += Tile)
	{
		for (int32 tx = 0; tx < DimX; tx += Tile)
		{
			const int32 X1 = FMath::Min(tx + Tile, DimX) - 1, Y1 = FMath::Min(ty + Tile, DimY) - 1;
			const FVector2D TileMid = (CellCentre(FIntPoint(tx, ty)) + CellCentre(FIntPoint(X1, Y1))) * 0.5;
			TArray<FKBoxElem> Elems;
			for (int32 y = ty; y <= Y1; ++y)
			{
				for (int32 x = tx; x <= X1; ++x)
				{
					const int32 C = y * DimX + x;
					if (!Has[C] || Taken[C])
					{
						continue;
					}
					float Lo = Span[C].X, Hi = Span[C].Y;
					auto Joins = [&](int32 O) { return Has[O] && !Taken[O] && FMath::Abs(Span[O].Y - Hi) < 30.f; };
					int32 Len = 1;
					while (x + Len <= X1 && Joins(C + Len))
					{
						Lo = FMath::Min(Lo, Span[C + Len].X);
						Hi = FMath::Max(Hi, Span[C + Len].Y);
						++Len;
					}
					bool bAlongY = false;
					if (Len == 1)
					{
						while (y + Len <= Y1 && Joins(C + Len * DimX))
						{
							Lo = FMath::Min(Lo, Span[C + Len * DimX].X);
							Hi = FMath::Max(Hi, Span[C + Len * DimX].Y);
							++Len;
						}
						bAlongY = Len > 1;
					}
					for (int32 i = 0; i < Len; ++i)
					{
						Taken[bAlongY ? C + i * DimX : C + i] = 1;
					}
					const float Long = (Len - 1) * Cell + 2.f * Post;
					FKBoxElem Box(bAlongY ? 2.f * Post : Long, bAlongY ? Long : 2.f * Post, Hi - Lo);
					const FVector2D Mid = CellCentre(FIntPoint(x, y)) + (bAlongY ? FVector2D(0.0, 1.0) : FVector2D(1.0, 0.0)) * ((Len - 1) * Cell * 0.5);
					Box.Center = FVector(Mid.X - TileMid.X, Mid.Y - TileMid.Y, (Lo + Hi) * 0.5f);
					Elems.Add(Box);
				}
			}
			if (Elems.Num() == 0)
			{
				continue;
			}
			UVLWaterWall* Piece = NewObject<UVLWaterWall>(Wall, NAME_None, RF_Transient);
			Piece->SetMobility(EComponentMobility::Static);
			Piece->SetupAttachment(Root);
			Piece->SetRelativeLocation(FVector(TileMid.X, TileMid.Y, 0.0));
			UBodySetup* Body = NewObject<UBodySetup>(Piece, NAME_None, RF_Transient);
			Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
			Boxes += Elems.Num();
			Body->AggGeom.BoxElems = MoveTemp(Elems);
			Body->CreatePhysicsMeshes();
			Piece->Body = Body;
			Piece->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Piece->SetCollisionObjectType(ECC_WorldStatic);
			Piece->SetCollisionResponseToAllChannels(ECR_Ignore);
			Piece->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			Piece->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Piece->SetCanEverAffectNavigation(false);
			Piece->SetGenerateOverlapEvents(false);
			Piece->SetHiddenInGame(true);
			Piece->SetCastShadow(false);
			Wall->AddInstanceComponent(Piece);
			Piece->RegisterComponent();
			++Pieces;
		}
	}
}

int32 UVLGrid::SampleFloors(UWorld* World, int32 C, const FCollisionQueryParams& Params, const TSet<const UPrimitiveComponent*>& Ground, float* OutZ, int32& Wet, int32& Tight, int32& Inside) const
{
	const FVector2D P = CellCentre(FIntPoint(C % DimX, C / DimX));
	const float Top = SampleTop, Bottom = SampleBottom;
	const float Lift = StepHeight + 4.f;
	const float HalfHeight = (UnitHeight - Lift) * 0.5f;
	const FCollisionShape Body = FCollisionShape::MakeCapsule(UnitRadius, FMath::Max(HalfHeight, UnitRadius));
	int32 Found = 0;
	float Z = Top, PrevZ = Top;
	bool bSky = true;
	for (int32 Layer = 0; Layer < MaxLayers; ++Layer)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, Z), FVector(P.X, P.Y, Bottom), ECC_Visibility, Params) || Hit.bStartPenetrating)
		{
			break;
		}
		const float FZ = Hit.ImpactPoint.Z;
		if (Hit.ImpactNormal.Z > 0.7f)
		{
			// air over it, with headroom? Under the open sky, yes. Under something: only if looking up shows
			// that thing's underside high enough (seeing nothing means this floor lies inside a solid)
			bool bRoom = bSky;
			if (!bSky)
			{
				FHitResult Up;
				bRoom = World->LineTraceSingleByChannel(Up, FVector(P.X, P.Y, FZ + Lift), FVector(P.X, P.Y, PrevZ + 2.f), ECC_Visibility, Params)
					&& !Up.bStartPenetrating && Up.ImpactPoint.Z - FZ >= UnitHeight;
				Inside += bRoom ? 0 : 1;
			}
			if (bRoom && WaterZ[C] > FZ + WetLimitAt(WaterZ[C]))     // (deeper than a hand of water; where units wade, than they wade)
			{
				bRoom = false;
				++Wet;
			}
			// (2026-12-10) nor over the foot of a tall fall, up to its lip's height: what stands there is the rock that
			// faces the fall, under the falling sheet (MarkFalls). A bridge's deck over it is a floor as ever
			if (bRoom && FallTop.IsValidIndex(C) && FallTop[C] > -1e29f && FZ > WaterZ[C] + 150.f && FZ < FallTop[C] + 80.f
				&& !(Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("Name:Bridge"))))
			{
				bRoom = false;
				++Wet;
			}
			if (bRoom && World->OverlapBlockingTestByChannel(FVector(P.X, P.Y, FZ + Lift + Body.GetCapsuleHalfHeight()), FQuat::Identity, ECC_Pawn, Body, Params))
			{
				bRoom = false;
				++Tight;
			}
			if (bRoom)
			{
				OutZ[Found++] = FZ;
			}
		}
		if (Ground.Contains(Hit.GetComponent()))
		{
			break;
		}
		bSky = false;
		PrevZ = FZ;
		Z = FZ - 15.f;
	}
	return Found;
}

void UVLGrid::SampleCells(UWorld* World, const FIntPoint& Lo, const FIntPoint& Hi, TConstArrayView<FIntRect> Only, const FCollisionQueryParams& Params,
	const TSet<const UPrimitiveComponent*>& Ground, int32& Wet, int32& Tight, int32& Inside)
{
	const int32 Rows = Hi.Y - Lo.Y + 1, Cols = Hi.X - Lo.X + 1;
	if (Rows <= 0 || Cols <= 0)
	{
		return;
	}
	auto Wanted = [&Only](int32 x, int32 y)
	{
		if (Only.Num() == 0)
		{
			return true;
		}
		for (const FIntRect& R : Only)
		{
			if (x >= R.Min.X && x <= R.Max.X && y >= R.Min.Y && y <= R.Max.Y)
			{
				return true;
			}
		}
		return false;
	};
	// a row's floors, in the order of its cells (how many each cell has: Count); the scene queries only read the
	// physics scene (as the engine's own async traces do), and nothing here writes anything two rows share
	struct FRow
	{
		TArray<float> Z;
		int32 Wet = 0, Tight = 0, Inside = 0;
	};
	TArray<FRow> Sampled;
	Sampled.SetNum(Rows);
	const bool bParallel = CVarParallelGrid.GetValueOnGameThread() != 0 && Rows > 1;
	ParallelFor(TEXT("VLGridFloors"), Rows, 1, [&](int32 Row)
	{
		FRow& Out = Sampled[Row];
		Out.Z.Reserve(Cols + Cols / 4);
		// (one read lock of the physics scene for the row, as for the water)
		FPhysicsCommand::ExecuteRead(World->GetPhysicsScene(), [&]()
		{
			const int32 y = Lo.Y + Row;
			float Z[MaxLayers];
			for (int32 x = Lo.X; x <= Hi.X; ++x)
			{
				if (!Wanted(x, y))
				{
					continue;
				}
				const int32 C = y * DimX + x;
				const int32 Found = SampleFloors(World, C, Params, Ground, Z, Out.Wet, Out.Tight, Out.Inside);
				Count[C] = uint8(Found);
				Out.Z.Append(Z, Found);
			}
		});
	}, bParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);
	// put together cell after cell: the same nodes, in the same order, as sampling them one by one
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		const FRow& In = Sampled[Row];
		const int32 y = Lo.Y + Row;
		int32 At = 0;
		for (int32 x = Lo.X; x <= Hi.X; ++x)
		{
			if (!Wanted(x, y))
			{
				continue;
			}
			const int32 C = y * DimX + x;
			First[C] = Nodes.Num();
			for (int32 k = 0; k < Count[C]; ++k)
			{
				FNode& Node = Nodes.AddDefaulted_GetRef();
				Node.Z = In.Z[At++];
				Node.Cell = C;
			}
		}
		Wet += In.Wet;
		Tight += In.Tight;
		Inside += In.Inside;
	}
}

uint64 UVLGrid::Checksum() const
{
	uint64 H = CityHash64WithSeed(reinterpret_cast<const char*>(First.GetData()), First.Num() * sizeof(int32), uint64(DimX) << 32 | uint32(DimY));
	H = CityHash64WithSeed(reinterpret_cast<const char*>(Count.GetData()), Count.Num(), H);
	H = CityHash64WithSeed(reinterpret_cast<const char*>(WaterZ.GetData()), WaterZ.Num() * sizeof(float), H);
	// (field by field: a node has padding bytes that are not its value)
	struct FPacked
	{
		float Z;
		int32 Cell, Region, Nb[8], Wall;
	};
	TArray<FPacked> Packed;
	Packed.SetNumUninitialized(Nodes.Num());
	for (int32 I = 0; I < Nodes.Num(); ++I)
	{
		const FNode& N = Nodes[I];
		FPacked& P = Packed[I];
		P.Z = N.Z;
		P.Cell = N.Cell;
		P.Region = N.Region;
		FMemory::Memcpy(P.Nb, N.Nb, sizeof(P.Nb));
		P.Wall = (N.bNearWall ? 1 : 0) | (int32(N.HopMask) << 1);
	}
	H = CityHash64WithSeed(reinterpret_cast<const char*>(Packed.GetData()), Packed.Num() * sizeof(FPacked), H);
	return CityHash64WithSeed(reinterpret_cast<const char*>(&Main), sizeof(Main), H);
}

int32 UVLGrid::LabelRegions(int32& OutMainSize)
{
	const int32 N = Nodes.Num();
	int32 Regions = 0;
	OutMainSize = 0;
	Main = 0;
	// The quick way: one pass over the nodes in order, joining each to the sets of its neighbours before it (the
	// lowest node of a set is its root), then one more to number the sets in the order of their roots. That is the
	// flood below exactly (a region per piece of ground, numbered by its first node) as long as every join goes both
	// ways, which the pass checks as it goes; the first one that does not, and the flood does it instead.
	// (Next and Seen are borrowed as scratch: both are set up afresh by the caller right after.)
	bool bQuick = CVarFastRegions.GetValueOnGameThread() != 0;
	if (bQuick)
	{
		static const int32 Opposite[8] = { 1, 0, 3, 2, 7, 6, 5, 4 };
		Next.SetNumUninitialized(N, EAllowShrinking::No);
		Seen.SetNumUninitialized(N, EAllowShrinking::No);
		int32* Parent = Next.GetData();
		const FNode* All = Nodes.GetData();
		for (int32 I = 0; I < N && bQuick; ++I)
		{
			const FNode& Node = All[I];
			if (Node.Region < 0)
			{
				Parent[I] = -1;         // (dead: no floor any more)
				continue;
			}
			Parent[I] = I;
			int32 Root = I;
			for (int32 n = 0; n < 8; ++n)
			{
				const int32 J = Node.Nb[n];
				if (J < 0)
				{
					continue;
				}
				if (All[J].Nb[Opposite[n]] != I || All[J].Region < 0)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("GRID regions: node %d joins %d (side %d) but not the other way round (%d): the flood does the regions"), I, J, n, All[J].Nb[Opposite[n]]);
					bQuick = false;
					break;
				}
				if (J < I)
				{
					int32 R = J;
					while (Parent[R] != R)
					{
						Parent[R] = Parent[Parent[R]];
						R = Parent[R];
					}
					if (R < Root)
					{
						Parent[Root] = R;
						Root = R;
					}
					else if (R > Root)
					{
						Parent[R] = Root;
					}
				}
			}
		}
		if (bQuick)
		{
			uint32* Label = Seen.GetData();
			TArray<int32> Sizes;
			for (int32 I = 0; I < N; ++I)
			{
				if (Parent[I] < 0)
				{
					continue;
				}
				int32 R = I;
				while (Parent[R] != R)
				{
					R = Parent[R];
				}
				Parent[I] = R;
				if (R == I)
				{
					Label[I] = uint32(++Regions);
					Sizes.Add(0);
				}
				else
				{
					Label[I] = Label[R];        // (its root comes before it: numbered already)
				}
				const int32 Region = int32(Label[I]);
				++Sizes[Region - 1];
				FNode& Node = Nodes[I];
				if (Node.Region != Region)
				{
					Node.Region = Region;
				}
			}
			RegionSizes.Init(0, Regions + 1);
			for (int32 k = 0; k < Sizes.Num(); ++k)
			{
				RegionSizes[k + 1] = Sizes[k];
				if (Sizes[k] > OutMainSize)
				{
					OutMainSize = Sizes[k];
					Main = k + 1;
				}
			}
			MaxRegionId = Regions;
			MarkMajor(Regions);
			return Regions;
		}
	}
	// the flood: from each node not yet in a region, everything that can be walked to from it
	for (FNode& Node : Nodes)
	{
		Node.Region = Node.Region < 0 ? -1 : 0;
	}
	RegionSizes.Reset();
	RegionSizes.Add(0);
	TArray<int32> Stack;
	for (int32 Seed = 0; Seed < N; ++Seed)
	{
		if (Nodes[Seed].Region != 0)
		{
			continue;
		}
		Nodes[Seed].Region = ++Regions;
		int32 Size = 0;
		Stack.Push(Seed);
		while (Stack.Num() > 0)
		{
			const int32 I = Stack.Pop(EAllowShrinking::No);
			++Size;
			for (int32 n = 0; n < 8; ++n)
			{
				const int32 J = Nodes[I].Nb[n];
				if (J >= 0 && Nodes[J].Region == 0)
				{
					Nodes[J].Region = Regions;
					Stack.Push(J);
				}
			}
		}
		RegionSizes.Add(Size);
		if (Size > OutMainSize)
		{
			OutMainSize = Size;
			Main = Regions;
		}
	}
	MaxRegionId = Regions;
	MarkMajor(Regions);
	return Regions;
}

int32 UVLGrid::RegionNear(const FVector& At, const TArray<int32>& Sizes, int32 MinNodes) const
{
	// (the piece of ground a marker stands on: the nearest one that is ground to speak of, not the top of a banner
	// or a lantern beside it)
	const FIntPoint C = ToCellClamped(FVector2D(At));
	int32 Found = 0;
	float BestD = TNumericLimits<float>::Max();
	for (int32 R = 0; R <= 40 && Found == 0; ++R)
	{
		for (int32 dy = -R; dy <= R; ++dy)
		{
			for (int32 dx = -R; dx <= R; ++dx)
			{
				const FIntPoint NC(C.X + dx, C.Y + dy);
				if (FMath::Max(FMath::Abs(dx), FMath::Abs(dy)) != R || !InGrid(NC))
				{
					continue;
				}
				const int32 CI = CellIdx(NC);
				for (int32 k = 0; k < Count[CI]; ++k)
				{
					const FNode& Node = Nodes[First[CI] + k];
					const float D = FMath::Abs(Node.Z - float(At.Z));
					if (Node.Region > 0 && Sizes.IsValidIndex(Node.Region) && Sizes[Node.Region] >= MinNodes && D < BestD)
					{
						BestD = D;
						Found = Node.Region;
					}
				}
			}
		}
	}
	return Found;
}

void UVLGrid::MarkMajor(int32 Regions)
{
	// the pieces of ground that count as the map: the biggest, and the one under each Landmass marker of the level
	TArray<int32> Sizes;
	const int32 MinNodes = FMath::RoundToInt(4000000.f / FMath::Square(Cell));      // 400 m2
	if (Landmarks.Num() > 0 || Anchors.Num() > 0)
	{
		Sizes.Init(0, Regions + 1);
		for (const FNode& Node : Nodes)
		{
			if (Sizes.IsValidIndex(Node.Region) && Node.Region > 0)
			{
				++Sizes[Node.Region];
			}
		}
	}
	// (batch 4) the biggest of those a castle stands on, not of all: with the hidden walls gone, the floor of a wood
	// cut off behind a cliff can be bigger than the town's meadows
	int32 Castled = 0;
	for (const FVector& At : Anchors)
	{
		const int32 R = RegionNear(At, Sizes, MinNodes);
		if (R > 0 && (Castled == 0 || Sizes[R] > Sizes[Castled]))
		{
			Castled = R;
		}
	}
	if (Castled > 0 && Castled != Main)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID main region: %d (%d nodes, under a castle), not %d (%d nodes)"), Castled, Sizes[Castled], Main, Sizes.IsValidIndex(Main) ? Sizes[Main] : 0);
		Main = Castled;
	}
	Major.Init(0, Regions + 1);
	NumMajor = 0;
	if (Major.IsValidIndex(Main) && Main > 0)
	{
		Major[Main] = 1;
		NumMajor = 1;
	}
	if (Landmarks.Num() > 0)
	{
		for (const FVector& At : Landmarks)
		{
			const int32 Found = RegionNear(At, Sizes, MinNodes);
			if (Found > 0 && Major[Found] == 0)
			{
				Major[Found] = 1;
				++NumMajor;
			}
		}
	}
	if (Landmarks.Num() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID lands: %d Landmass marker(s), %d piece(s) of ground count as the map"), Landmarks.Num(), NumMajor);
	}
}

bool UVLGrid::SameLand(const FVector& A, const FVector& B) const
{
	if (!IsBuilt() || NumMajor <= 1)
	{
		return true;
	}
	const int32 NA = NearestNode(FVector(A.X, A.Y, A.Z + 100.f), 40, Main), NB = NearestNode(FVector(B.X, B.Y, B.Z + 100.f), 40, Main);
	return NA == INDEX_NONE || NB == INDEX_NONE || Nodes[NA].Region == Nodes[NB].Region;
}

int32 UVLGrid::RebuildArea(const FBox2D& Area)
{
	return RebuildAreas(MakeArrayView(&Area, 1));
}

int32 UVLGrid::RebuildAreas(TConstArrayView<FBox2D> Areas)
{
	UWorld* World = GetWorld();
	if (!World || !IsBuilt())
	{
		return 0;
	}
	// the areas as cells; all of them inside Lo..Hi
	TArray<FIntRect, TInlineAllocator<4>> Rects;
	for (const FBox2D& Area : Areas)
	{
		if (Area.bIsValid)
		{
			Rects.Add(FIntRect(ToCellClamped(Area.Min), ToCellClamped(Area.Max)));       // (Max: the last cell, itself part of it)
		}
	}
	if (Rects.Num() == 0)
	{
		return 0;
	}
	FIntPoint Lo = Rects[0].Min, Hi = Rects[0].Max;
	for (const FIntRect& R : Rects)
	{
		Lo = FIntPoint(FMath::Min(Lo.X, R.Min.X), FMath::Min(Lo.Y, R.Min.Y));
		Hi = FIntPoint(FMath::Max(Hi.X, R.Max.X), FMath::Max(Hi.Y, R.Max.Y));
	}
	// is this cell in one of the areas, each grown by Grow cells? (one area: every cell of Lo..Hi is)
	auto InAreas = [&Rects](int32 x, int32 y, int32 Grow)
	{
		for (const FIntRect& R : Rects)
		{
			if (x >= R.Min.X - Grow && x <= R.Max.X + Grow && y >= R.Min.Y - Grow && y <= R.Max.Y + Grow)
			{
				return true;
			}
		}
		return false;
	};
	const double T0 = FPlatformTime::Seconds();
	// what Build looks at: the ground (where the search for floors stops); pawns and water are not obstacles
	TSet<const UPrimitiveComponent*> Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLGridArea), true);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		// (the edge wall too, as the water wall: built from the grid, never part of what it samples)
		if (It->IsA<APawn>() || It->ActorHasTag(TEXT("Water")) || *It == WaterWall.Get() || *It == EdgeWall.Get())
		{
			Params.AddIgnoredActor(*It);
			continue;
		}
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(*It);
		UStaticMeshComponent* Comp = SMA ? SMA->GetStaticMeshComponent() : nullptr;
		const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
		if (Mesh && (It->ActorHasTag(TEXT("Ground")) || Mesh->GetName().StartsWith(TEXT("SM_Terrain")) || Mesh->GetName().StartsWith(TEXT("SM_Flat_"))))
		{
			Ground.Add(Comp);
		}
	}
	auto Clamped = [this](const FIntPoint& C) { return FIntPoint(FMath::Clamp(C.X, 0, DimX - 1), FMath::Clamp(C.Y, 0, DimY - 1)); };
	const double T1 = FPlatformTime::Seconds();
	const FIntPoint Lo1 = Clamped(Lo - FIntPoint(1, 1)), Hi1 = Clamped(Hi + FIntPoint(1, 1));
	const FIntPoint Lo2 = Clamped(Lo - FIntPoint(2, 2)), Hi2 = Clamped(Hi + FIntPoint(2, 2));
	const bool bIncremental = CVarIncrementalGrid.GetValueOnGameThread() != 0 && RegionSizes.Num() > Main && Main > 0;
	// Count hop endpoints inside Lo2..Hi2 before the edit so NumHops updates in O(patch) instead of scanning 1.5M nodes.
	int32 HopEndsBefore = 0;
	if (bIncremental)
	{
		for (int32 y = Lo2.Y; y <= Hi2.Y; ++y)
		{
			for (int32 x = Lo2.X; x <= Hi2.X; ++x)
			{
				const int32 C = y * DimX + x;
				for (int32 k = 0; k < Count[C]; ++k)
				{
					HopEndsBefore += FMath::CountBits(Nodes[First[C] + k].HopMask);
				}
			}
		}
	}
	// Collect surviving boundary nodes adjacent to the rebuilt patch before severing old floors.
	TArray<int32> Boundary;
	TSet<int32> BoundarySet;
	if (bIncremental)
	{
		for (int32 y = Lo1.Y; y <= Hi1.Y; ++y)
		{
			for (int32 x = Lo1.X; x <= Hi1.X; ++x)
			{
				if (InAreas(x, y, 0) || !InAreas(x, y, 1))
				{
					continue;
				}
				const int32 C = y * DimX + x;
				for (int32 k = 0; k < Count[C]; ++k)
				{
					const int32 Idx = First[C] + k;
					if (Nodes[Idx].Region > 0 && !BoundarySet.Contains(Idx))
					{
						BoundarySet.Add(Idx);
						Boundary.Add(Idx);
					}
				}
			}
		}
	}
	const bool bHadFoot = FootRegion.Num() == Nodes.Num() && NumHops > 0;
	// 1. the cells' old floors go: nothing points at them any more (they stay in the array, dead: Region -1)
	for (int32 y = Lo.Y; y <= Hi.Y; ++y)
	{
		for (int32 x = Lo.X; x <= Hi.X; ++x)
		{
			if (!InAreas(x, y, 0))
			{
				continue;
			}
			const int32 C = y * DimX + x;
			for (int32 k = 0; k < Count[C]; ++k)
			{
				const int32 OldIdx = First[C] + k;
				FNode& Old = Nodes[OldIdx];
				if (bIncremental && Old.Region > 0 && RegionSizes.IsValidIndex(Old.Region))
				{
					RegionSizes[Old.Region] = FMath::Max(0, RegionSizes[Old.Region] - 1);
				}
				for (int32 n = 0; n < 8; ++n)
				{
					const int32 NbIdx = Old.Nb[n];
					if (NbIdx >= 0)
					{
						FNode& Other = Nodes[NbIdx];
						if (bIncremental && Other.Region > 0)
						{
							const FIntPoint OC = CellOf(NbIdx);
							if (!InAreas(OC.X, OC.Y, 0) && !BoundarySet.Contains(NbIdx))
							{
								BoundarySet.Add(NbIdx);
								Boundary.Add(NbIdx);
							}
						}
						for (int32 m = 0; m < 8; ++m)
						{
							if (Other.Nb[m] == OldIdx)
							{
								Other.Nb[m] = -1;
								Other.HopMask &= uint8(~(1 << m));
							}
						}
						Old.Nb[n] = -1;
					}
				}
				Old.Region = -1;
				Old.HopMask = 0;
				if (bHadFoot)
				{
					const int32 OldF = FootRegion[OldIdx];
					if (bIncremental && OldF > 0 && FootRegionSizes.IsValidIndex(OldF))
					{
						FootRegionSizes[OldF] = FMath::Max(0, FootRegionSizes[OldF] - 1);
					}
					FootRegion[OldIdx] = -1;
				}
			}
			Count[C] = 0;
		}
	}
	// 2. sampled again, as Build does
	int32 Wet = 0, Tight = 0, Inside = 0;
	const int32 Before = Nodes.Num();
	SampleCells(World, Lo, Hi, Rects.Num() > 1 ? TConstArrayView<FIntRect>(Rects) : TConstArrayView<FIntRect>(), Params, Ground, Wet, Tight, Inside);
	const double T2 = FPlatformTime::Seconds();
	// 3. joined again: the sides of these cells and of the ring round them, then the diagonals one ring further
	for (int32 y = Lo1.Y; y <= Hi1.Y; ++y)
	{
		for (int32 x = Lo1.X; x <= Hi1.X; ++x)
		{
			if (!InAreas(x, y, 1))
			{
				continue;
			}
			const int32 C = y * DimX + x;
			for (int32 k = 0; k < Count[C]; ++k)
			{
				JoinSides(First[C] + k, World, Params, Ground, bHopsOn);
			}
		}
	}
	for (int32 y = Lo2.Y; y <= Hi2.Y; ++y)
	{
		for (int32 x = Lo2.X; x <= Hi2.X; ++x)
		{
			if (!InAreas(x, y, 2))
			{
				continue;
			}
			const int32 C = y * DimX + x;
			for (int32 k = 0; k < Count[C]; ++k)
			{
				JoinDiagonals(First[C] + k);
			}
		}
	}
	FixHops(Lo2, Hi2, /*bRecountAll=*/!bIncremental);      // (the hops of the ring round the area: theirs into it were joined again from their side)
	if (bIncremental)
	{
		int32 HopEndsAfter = 0;
		for (int32 y = Lo2.Y; y <= Hi2.Y; ++y)
		{
			for (int32 x = Lo2.X; x <= Hi2.X; ++x)
			{
				const int32 C = y * DimX + x;
				for (int32 k = 0; k < Count[C]; ++k)
				{
					HopEndsAfter += FMath::CountBits(Nodes[First[C] + k].HopMask);
				}
			}
		}
		NumHopEnds = FMath::Max(0, NumHopEnds + (HopEndsAfter - HopEndsBefore));
		NumHops = NumHopEnds / 2;
	}
	const double T3 = FPlatformTime::Seconds();
	// 4. the regions of connected ground: exact local update when boundary connectivity holds, full relabel on any split/merge
	int32 MainSize = 0;
	int32 Regions = 0;
	bool bLocalRegOk = false;
	bool bLocalFootOk = false;
	const TCHAR* RegWhy = TEXT("off");
	const TCHAR* FootWhy = TEXT("off");
	if (bIncremental)
	{
		SyncSearchArraysIncremental(Before, Lo2, Hi2);
		bLocalRegOk = TryUpdateRegionsLocal(Before, Boundary, MainSize, RegWhy);
		if (bLocalRegOk)
		{
			RegWhy = TEXT("local");
			Regions = MaxRegionId;
			if (NumHops == 0)
			{
				FootRegion.Reset();
				FootRegionSizes.Reset();
				MaxFootRegionId = 0;
				bLocalFootOk = true;
				FootWhy = TEXT("none");
			}
			else if (bHadFoot && FootRegion.Num() == Before)
			{
				bLocalFootOk = TryUpdateFootRegionsLocal(Before, Boundary, FootWhy);
				if (bLocalFootOk)
				{
					FootWhy = TEXT("local");
				}
			}
			else
			{
				FootWhy = TEXT("no-prev");
			}
		}
	}
	if (!bLocalRegOk)
	{
		Regions = LabelRegions(MainSize);
		LabelFootRegions();
		if (bIncremental)
		{
			// LabelRegions uses Seen as scratch; clear Seen/StartMark cleanly before next search.
			FMemory::Memzero(Seen.GetData(), Seen.Num() * sizeof(uint32));
			FMemory::Memzero(StartMark.GetData(), StartMark.Num() * sizeof(uint32));
			Stamp = 0;
		}
		else
		{
			Cost.SetNumZeroed(Nodes.Num());
			Next.Init(INDEX_NONE, Nodes.Num());
			Seen.Init(0, Nodes.Num());
			RouteMark.Init(0, Nodes.Num());
			Stamp = RouteStamp = 0;
			SyncSearchArrays();
		}
	}
	else if (!bLocalFootOk)
	{
		LabelFootRegions();
	}
	++Revision;
	int32 Cells = 0;
	for (int32 y = Lo.Y; y <= Hi.Y; ++y)
	{
		for (int32 x = Lo.X; x <= Hi.X; ++x)
		{
			Cells += InAreas(x, y, 0) ? 1 : 0;
		}
	}
	const double T4 = FPlatformTime::Seconds();
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID area: %d cells sampled again (%d floors; %d too tight, %d under water), %d regions (the main one %d); in %.1f ms (the level's actors %.1f, floors %.1f, joins %.1f, regions %.1f [%s/%s])"),
		Cells, Nodes.Num() - Before, Tight, Wet, Regions, MainSize, (T4 - T0) * 1000.0, (T1 - T0) * 1000.0, (T2 - T1) * 1000.0, (T3 - T2) * 1000.0, (T4 - T3) * 1000.0,
		RegWhy, FootWhy);
	if (CVarGridChecksum.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("GRID checksum %016llx (%d nodes, after an area)"), Checksum(), Nodes.Num());
	}
	return Cells;
}

bool UVLGrid::ToCell(const FVector2D& P, FIntPoint& Out) const
{
	if (DimX <= 0)
	{
		return false;
	}
	Out = FIntPoint(FMath::FloorToInt((P.X - Origin.X) / Cell), FMath::FloorToInt((P.Y - Origin.Y) / Cell));
	return InGrid(Out);
}

FIntPoint UVLGrid::ToCellClamped(const FVector2D& P) const
{
	return FIntPoint(FMath::Clamp(FMath::FloorToInt((P.X - Origin.X) / Cell), 0, FMath::Max(DimX - 1, 0)),
		FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y) / Cell), 0, FMath::Max(DimY - 1, 0)));
}

FVector UVLGrid::NodePos(int32 Node) const
{
	if (!Nodes.IsValidIndex(Node))
	{
		return FVector::ZeroVector;
	}
	const FVector2D P = CellCentre(CellOf(Node));
	return FVector(P.X, P.Y, Nodes[Node].Z);
}

int32 UVLGrid::NodeAt(const FVector& Feet, float MaxDz) const
{
	FIntPoint C;
	if (!ToCell(FVector2D(Feet), C))
	{
		return INDEX_NONE;
	}
	const int32 CI = CellIdx(C);
	int32 Best = INDEX_NONE;
	float BestD = MaxDz;
	for (int32 k = 0; k < Count[CI]; ++k)
	{
		const float D = FMath::Abs(Nodes[First[CI] + k].Z - Feet.Z);
		if (D <= BestD)
		{
			BestD = D;
			Best = First[CI] + k;
		}
	}
	return Best;
}

int32 UVLGrid::NearestNode(const FVector& Point, int32 MaxRing, int32 Region, bool bStrict) const
{
	if (DimX <= 0)
	{
		return INDEX_NONE;
	}
	const FVector2D P(Point);
	const FIntPoint C = ToCellClamped(P);
	// nearest over the plan, ring by ring; of two floors in one cell the nearer in height; a node hard against a wall
	// loses to an open one a little farther off (so the search looks one ring past the first it finds)
	const float WallCost = FMath::Square(Cell * 1.2f);
	float BestScore = TNumericLimits<float>::Max();
	int32 Best = INDEX_NONE;
	int32 Last = MaxRing;
	for (int32 R = 0; R <= Last; ++R)
	{
		for (int32 dy = -R; dy <= R; ++dy)
		{
			for (int32 dx = -R; dx <= R; ++dx)
			{
				if (FMath::Max(FMath::Abs(dx), FMath::Abs(dy)) != R)
				{
					continue;
				}
				const FIntPoint NC(C.X + dx, C.Y + dy);
				if (!InGrid(NC))
				{
					continue;
				}
				const int32 CI = CellIdx(NC);
				for (int32 k = 0; k < Count[CI]; ++k)
				{
					const FNode& Node = Nodes[First[CI] + k];
					// (asked for the main region: any land of the map will do, IsMajor)
					if (Region != 0 && Node.Region != Region && !(!bStrict && Region == Main && NumMajor > 1 && IsMajor(Node.Region)))
					{
						continue;
					}
					const float Score = FVector2D::DistSquared(CellCentre(NC), P) + (R > 0 && Node.bNearWall ? WallCost : 0.f)
						+ FMath::Square(FMath::Min(FMath::Abs(Node.Z - float(Point.Z)), 400.f) * 0.25f);
					if (Score < BestScore)
					{
						BestScore = Score;
						Best = First[CI] + k;
					}
				}
			}
		}
		if (Best != INDEX_NONE && Last == MaxRing)
		{
			Last = FMath::Min(MaxRing, R + 1);
		}
	}
	return Best;
}

FVector UVLGrid::SnapToLand(const FVector& Point, const FVector* From) const
{
	if (!IsBuilt() || DimX <= 0 || Point.ContainsNaN())
	{
		return Point;
	}
	const FVector2D P(Point);
	if (GetBounds().IsInsideOrOn(P) && NearestNode(Point, SnapRing, Main) != INDEX_NONE)
	{
		return Point;               // (on the map, or just off its shore: as it always was)
	}
	// the land From stands on, if it is one of the map's
	int32 Land = 0;
	if (From)
	{
		int32 N = NodeAt(*From);
		if (N == INDEX_NONE)
		{
			N = NearestNode(*From, 6);
		}
		Land = N != INDEX_NONE && IsMajor(Nodes[N].Region) ? Nodes[N].Region : 0;
	}
	// every node once (only for a click off the map: a few ms on the largest grid)
	int32 Best = INDEX_NONE, BestAny = INDEX_NONE;
	double BestD = TNumericLimits<double>::Max(), BestAnyD = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Nodes.Num(); ++i)
	{
		const FNode& Node = Nodes[i];
		if (!IsMajor(Node.Region) || Node.bNearWall)
		{
			continue;
		}
		const double D = FVector2D::DistSquared(CellCentre(CellOf(i)), P);
		if (D < BestAnyD)
		{
			BestAnyD = D;
			BestAny = i;
		}
		if (Land != 0 && Node.Region == Land && D < BestD)
		{
			BestD = D;
			Best = i;
		}
	}
	const int32 Pick = Best != INDEX_NONE ? Best : BestAny;
	return Pick != INDEX_NONE ? NodePos(Pick) : Point;
}

float UVLGrid::WaterLevelAt(const FVector& Point) const
{
	FIntPoint C;
	return IsBuilt() && ToCell(FVector2D(Point), C) ? WaterZ[CellIdx(C)] : -BIG_NUMBER;
}

bool UVLGrid::Submerged(const FVector& Feet) const
{
	FIntPoint C;
	// (wading: only water deeper than a unit wades in drowns it, wherever the grid's nodes are)
	return ToCell(FVector2D(Feet), C) && WaterZ[CellIdx(C)] > Feet.Z + FMath::Max(25.f, WadeFor(WaterZ[CellIdx(C)]) + 10.f) && NodeAt(Feet, 60.f) == INDEX_NONE;
}

float UVLGrid::WadeDepthAt(const FVector& Feet) const
{
	FIntPoint C;
	if (WadeMax <= 0.f || !IsBuilt() || !ToCell(FVector2D(Feet), C))
	{
		return 0.f;
	}
	const float Depth = WaterZ[CellIdx(C)] - Feet.Z;
	return Depth > 5.f ? Depth : 0.f;
}

bool UVLGrid::WalkLine(int32 FromNode, const FVector2D& A, const FVector2D& B, int32 ToNode, ELineRule Rule, const uint32* Marks, uint32 MarkStamp) const
{
	if (!Nodes.IsValidIndex(FromNode) || !Nodes.IsValidIndex(ToNode))
	{
		return false;
	}
	FIntPoint C = CellOf(FromNode);
	const FIntPoint Start = C, End = CellOf(ToNode);
	int32 Cur = FromNode;
	auto Open = [&](int32 I)
	{
		if (!Nodes[I].bNearWall || Rule == ELineRule::Any)
		{
			return true;
		}
		if (Rule == ELineRule::Route)
		{
			return Marks ? Marks[I] == MarkStamp : RouteMark[I] == RouteStamp;     // (a search on a worker thread has marks of its own)
		}
		const FIntPoint P = CellOf(I);
		return FMath::Max(FMath::Abs(P.X - Start.X), FMath::Abs(P.Y - Start.Y)) <= 1 || FMath::Max(FMath::Abs(P.X - End.X), FMath::Abs(P.Y - End.Y)) <= 1;
	};
	// every cell the segment passes through, in order, stepping from floor to joined floor
	const FVector2D D = B - A;
	const int32 Sx = D.X >= 0.f ? 1 : -1, Sy = D.Y >= 0.f ? 1 : -1;
	const float Far = TNumericLimits<float>::Max();
	const float TDx = FMath::Abs(D.X) > KINDA_SMALL_NUMBER ? Cell / FMath::Abs(float(D.X)) : Far;
	const float TDy = FMath::Abs(D.Y) > KINDA_SMALL_NUMBER ? Cell / FMath::Abs(float(D.Y)) : Far;
	float TX = TDx < Far ? float(((Origin.X + (C.X + (Sx > 0 ? 1 : 0)) * Cell) - A.X) / D.X) : Far;
	float TY = TDy < Far ? float(((Origin.Y + (C.Y + (Sy > 0 ? 1 : 0)) * Cell) - A.Y) / D.Y) : Far;
	for (int32 Guard = (DimX + DimY) * 2; C != End && Guard > 0; --Guard)
	{
		if (FMath::Min(TX, TY) > 1.f + 1e-3f)
		{
			break;
		}
		int32 Dir;
		if (FMath::Abs(TX - TY) < 1e-4f)
		{
			Dir = DirIndex(Sx, Sy);
			C.X += Sx; C.Y += Sy; TX += TDx; TY += TDy;
		}
		else if (TX < TY)
		{
			Dir = DirIndex(Sx, 0);
			C.X += Sx; TX += TDx;
		}
		else
		{
			Dir = DirIndex(0, Sy);
			C.Y += Sy; TY += TDy;
		}
		if (Nodes[Cur].HopMask & (1 << Dir))
		{
			return false;       // (2026-12-09) a ledge is no straight walk: a route keeps the corners either side of its hop
		}
		Cur = Nodes[Cur].Nb[Dir];
		if (Cur < 0 || !Open(Cur))
		{
			return false;
		}
	}
	return Cur == ToNode;
}

void UVLGrid::SyncSearchArrays()
{
	// (what Flood reads of a neighbour, apart from the node itself: one byte a node instead of a 48-byte node, most
	// of which it does not need; the starts still to be reached, as a stamp per node)
	const int32 N = Nodes.Num();
	const int32 SlackCap = N + 131072;
	NearWall.Reserve(SlackCap);
	NearWall.SetNumUninitialized(N, EAllowShrinking::No);
	NodeCellXY.Reserve(SlackCap);
	NodeCellXY.SetNumUninitialized(N, EAllowShrinking::No);
	for (int32 i = 0; i < N; ++i)
	{
		NearWall[i] = Nodes[i].bNearWall ? 1 : 0;
		NodeCellXY[i] = FIntPoint(Nodes[i].Cell % DimX, Nodes[i].Cell / DimX);
	}
	StartMark.Reset(SlackCap);
	StartMark.AddZeroed(N);
	Memo.Reset();
}

void UVLGrid::SyncSearchArraysIncremental(int32 Before, const FIntPoint& Lo2, const FIntPoint& Hi2)
{
	const int32 N = Nodes.Num();
	if (Cost.Num() != Before || Next.Num() != Before || Seen.Num() != Before || RouteMark.Num() != Before
		|| NearWall.Num() != Before || NodeCellXY.Num() != Before || StartMark.Num() != Before)
	{
		Cost.SetNumZeroed(N);
		Next.Init(INDEX_NONE, N);
		Seen.Init(0, N);
		RouteMark.Init(0, N);
		Stamp = RouteStamp = 0;
		SyncSearchArrays();
		return;
	}
	const int32 Added = N - Before;
	if (Added > 0)
	{
		Cost.AddZeroed(Added);
		Next.Reserve(N);
		for (int32 i = 0; i < Added; ++i)
		{
			Next.Add(INDEX_NONE);
		}
		Seen.AddZeroed(Added);
		RouteMark.AddZeroed(Added);
		StartMark.AddZeroed(Added);
		NearWall.SetNumUninitialized(N, EAllowShrinking::No);
		NodeCellXY.SetNumUninitialized(N, EAllowShrinking::No);
		for (int32 i = Before; i < N; ++i)
		{
			NearWall[i] = Nodes[i].bNearWall ? 1 : 0;
			NodeCellXY[i] = FIntPoint(Nodes[i].Cell % DimX, Nodes[i].Cell / DimX);
		}
	}
	// Update NearWall for all surviving nodes in the 2-cell border whose diagonals/wall flag could have changed.
	for (int32 y = Lo2.Y; y <= Hi2.Y; ++y)
	{
		for (int32 x = Lo2.X; x <= Hi2.X; ++x)
		{
			const int32 C = y * DimX + x;
			for (int32 k = 0; k < Count[C]; ++k)
			{
				const int32 Idx = First[C] + k;
				NearWall[Idx] = Nodes[Idx].bNearWall ? 1 : 0;
			}
		}
	}
	++Stamp;
	if (Stamp == 0)
	{
		FMemory::Memzero(Seen.GetData(), Seen.Num() * sizeof(uint32));
		FMemory::Memzero(StartMark.GetData(), StartMark.Num() * sizeof(uint32));
		Stamp = 1;
	}
	++RouteStamp;
	if (RouteStamp == 0)
	{
		FMemory::Memzero(RouteMark.GetData(), RouteMark.Num() * sizeof(uint32));
		RouteStamp = 1;
	}
	Memo.Reset();
}

namespace
{
	/**
	 * Shared exact local connected-component updater for both Region (bSkipHops=false) and FootRegion (bSkipHops=true).
	 * Handles arbitrary merges of small (<= MaxSmall) non-major regions AND arbitrary pinched-off small pockets from any
	 * region (including Main) in O(patch + small) time. Only returns false when two huge (> MaxLocalVisit) or major
	 * landmasses merge or split, in which case RebuildAreas falls back to full union-find relabeling.
	 */
	template <typename GetLabelFn, typename SetLabelFn, typename IsProtectedFn>
	bool UpdateComponentsLocal(
		const TArray<UVLGrid::FNode>& Nodes,
		int32 Before,
		const TArray<int32>& Boundary,
		bool bSkipHops,
		TArray<int32>& Sizes,
		int32& MaxId,
		TArray<uint8>* MajorArr,
		TArray<uint32>& Seen,
		TArray<uint32>& StartMark,
		uint32& Stamp,
		GetLabelFn GetLabel,
		SetLabelFn SetLabel,
		IsProtectedFn IsProtected,
		const TCHAR*& OutFail)
	{
		constexpr int32 MaxSmall = 4096;
		constexpr int32 MaxLocalVisit = 16384;
		const int32 N = Nodes.Num();
		uint32* const SeenAt = Seen.GetData();
		uint32* const MarkAt = StartMark.GetData();

		auto NextStamp = [&]() -> uint32
		{
			++Stamp;
			if (Stamp == 0)
			{
				FMemory::Memzero(SeenAt, N * sizeof(uint32));
				FMemory::Memzero(MarkAt, N * sizeof(uint32));
				Stamp = 1;
			}
			return Stamp;
		};

		// Absorb small region AbsorbId (<= MaxSmall, not protected) into KeepId via exact bounded BFS.
		TArray<int32> AbsorbQ;
		auto TryAbsorbSmall = [&](int32 TouchNode, int32 KeepId, int32 AbsorbId) -> bool
		{
			if (KeepId == AbsorbId || AbsorbId <= 0 || KeepId <= 0 || IsProtected(AbsorbId))
			{
				return false;
			}
			const int32 EstSize = Sizes.IsValidIndex(AbsorbId) ? Sizes[AbsorbId] : MAX_int32;
			if (EstSize > MaxSmall)
			{
				return false;
			}
			AbsorbQ.Reset();
			AbsorbQ.Add(TouchNode);
			SetLabel(TouchNode, KeepId);
			for (int32 Head = 0; Head < AbsorbQ.Num(); ++Head)
			{
				const int32 U = AbsorbQ[Head];
				const UVLGrid::FNode& NU = Nodes[U];
				for (int32 m = 0; m < 8; ++m)
				{
					if (bSkipHops && (NU.HopMask & (1 << m)) != 0)
					{
						continue;
					}
					const int32 K = NU.Nb[m];
					if (K >= 0 && GetLabel(K) == AbsorbId)
					{
						if (AbsorbQ.Num() >= MaxSmall)
						{
							return false;   // larger than expected: abort to full relabel
						}
						SetLabel(K, KeepId);
						AbsorbQ.Add(K);
					}
				}
			}
			if (Sizes.IsValidIndex(KeepId))
			{
				Sizes[KeepId] += AbsorbQ.Num();
			}
			if (Sizes.IsValidIndex(AbsorbId))
			{
				Sizes[AbsorbId] = FMath::Max(0, Sizes[AbsorbId] - AbsorbQ.Num());
			}
			return true;
		};

		auto ResolveMerge = [&](int32 NodeA, int32 LabelA, int32 NodeB, int32 LabelB) -> int32
		{
			// Choose Keep = protected or larger region, Absorb = smaller unprotected region.
			const bool bProtA = IsProtected(LabelA);
			const bool bProtB = IsProtected(LabelB);
			if (bProtA && bProtB)
			{
				return 0;
			}
			const int32 SizeA = Sizes.IsValidIndex(LabelA) ? Sizes[LabelA] : 0;
			const int32 SizeB = Sizes.IsValidIndex(LabelB) ? Sizes[LabelB] : 0;
			const bool bKeepA = bProtA || (!bProtB && SizeA >= SizeB);
			const int32 Keep = bKeepA ? LabelA : LabelB;
			const int32 Absorb = bKeepA ? LabelB : LabelA;
			const int32 Touch = bKeepA ? NodeB : NodeA;
			return TryAbsorbSmall(Touch, Keep, Absorb) ? Keep : 0;
		};

		// Sort boundary so larger/protected regions flood new nodes first (minimizes relabel churn).
		TArray<int32> SortedBoundary = Boundary;
		SortedBoundary.Sort([&](int32 A, int32 B)
		{
			const int32 LA = GetLabel(A), LB = GetLabel(B);
			const int32 SA = Sizes.IsValidIndex(LA) ? Sizes[LA] : 0;
			const int32 SB = Sizes.IsValidIndex(LB) ? Sizes[LB] : 0;
			return SA > SB;
		});

		// 1. Flood from Boundary into newly added nodes [Before..N-1], absorbing small merges on the fly.
		TArray<int32> Queue;
		Queue.Reserve(1024);
		for (const int32 B : SortedBoundary)
		{
			int32 R = GetLabel(B);
			if (R <= 0)
			{
				continue;
			}
			const UVLGrid::FNode& NB = Nodes[B];
			for (int32 n = 0; n < 8; ++n)
			{
				if (bSkipHops && (NB.HopMask & (1 << n)) != 0)
				{
					continue;
				}
				const int32 J = NB.Nb[n];
				if (J < 0)
				{
					continue;
				}
				const int32 LJ = GetLabel(J);
				if (J < Before)
				{
					if (LJ > 0 && LJ != R)
					{
						const int32 Kept = ResolveMerge(B, R, J, LJ);
						if (Kept <= 0)
						{
							OutFail = TEXT("merge-border");
							return false;
						}
						R = Kept;
					}
					continue;
				}
				if (LJ == R)
				{
					continue;
				}
				if (LJ > 0)
				{
					const int32 Kept = ResolveMerge(B, R, J, LJ);
					if (Kept <= 0)
					{
						OutFail = TEXT("merge-new");
						return false;
					}
					R = Kept;
					continue;
				}
				SetLabel(J, R);
				if (Sizes.IsValidIndex(R))
				{
					++Sizes[R];
				}
				Queue.Reset();
				Queue.Add(J);
				for (int32 Head = 0; Head < Queue.Num(); ++Head)
				{
					const int32 U = Queue[Head];
					R = GetLabel(U);
					const UVLGrid::FNode& NU = Nodes[U];
					for (int32 m = 0; m < 8; ++m)
					{
						if (bSkipHops && (NU.HopMask & (1 << m)) != 0)
						{
							continue;
						}
						const int32 K = NU.Nb[m];
						if (K < 0)
						{
							continue;
						}
						const int32 LK = GetLabel(K);
						if (K < Before)
						{
							if (LK > 0 && LK != R)
							{
								const int32 Kept = ResolveMerge(U, R, K, LK);
								if (Kept <= 0)
								{
									OutFail = TEXT("merge-flood");
									return false;
								}
								R = Kept;
							}
						}
						else if (LK == 0)
						{
							SetLabel(K, R);
							if (Sizes.IsValidIndex(R))
							{
								++Sizes[R];
							}
							Queue.Add(K);
						}
						else if (LK != R)
						{
							const int32 Kept = ResolveMerge(U, R, K, LK);
							if (Kept <= 0)
							{
								OutFail = TEXT("merge-flood-new");
								return false;
							}
							R = Kept;
						}
					}
				}
			}
		}

		// 2. Exact multi-component split check & small pinched-pocket relabeling per surviving boundary region.
		TMap<int32, TArray<int32, TInlineAllocator<32>>> ByRegion;
		for (const int32 B : Boundary)
		{
			const int32 R = GetLabel(B);
			if (R > 0)
			{
				ByRegion.FindOrAdd(R).Add(B);
			}
		}

		TArray<TArray<int32>> SmallPockets;
		for (const auto& Pair : ByRegion)
		{
			const int32 R = Pair.Key;
			const auto& BNodes = Pair.Value;
			if (BNodes.Num() <= 1)
			{
				continue;
			}
			// Guard against Stamp uint32 wrap within this region's multi-wave loop.
			if (Stamp > 0xFFFF0000u)
			{
				FMemory::Memzero(SeenAt, N * sizeof(uint32));
				FMemory::Memzero(MarkAt, N * sizeof(uint32));
				Stamp = 0;
			}
			const uint32 TargetStamp = NextStamp();
			for (const int32 B : BNodes)
			{
				MarkAt[B] = TargetStamp;
			}
			const int32 Need = BNodes.Num();
			int32 TotalFound = 0;
			uint32 HugeStamp = 0;
			SmallPockets.Reset();
			// Track which stamps belong to exhausted small pockets vs the single huge component.
			const uint32 FirstWaveStamp = Stamp + 1;

			for (const int32 Seed : BNodes)
			{
				if (SeenAt[Seed] >= FirstWaveStamp)
				{
					continue;   // already reached by an earlier wave of this region
				}
				const uint32 Wave = NextStamp();
				Queue.Reset();
				SeenAt[Seed] = Wave;
				Queue.Add(Seed);
				int32 WaveFound = 1;
				bool bHitHuge = false;
				bool bReachedCap = false;

				for (int32 Head = 0; Head < Queue.Num(); ++Head)
				{
					const int32 U = Queue[Head];
					const UVLGrid::FNode& NU = Nodes[U];
					for (int32 m = 0; m < 8; ++m)
					{
						if (bSkipHops && (NU.HopMask & (1 << m)) != 0)
						{
							continue;
						}
						const int32 K = NU.Nb[m];
						if (K < 0 || GetLabel(K) != R)
						{
							continue;
						}
						const uint32 SK = SeenAt[K];
						if (SK == Wave)
						{
							continue;
						}
						if (HugeStamp != 0 && SK == HugeStamp)
						{
							// This seed actually connects back to the already-discovered huge component!
							bHitHuge = true;
							break;
						}
						if (SK >= FirstWaveStamp)
						{
							continue;   // shouldn't happen for exhausted pockets, safe guard
						}
						SeenAt[K] = Wave;
						if (MarkAt[K] == TargetStamp)
						{
							++WaveFound;
						}
						Queue.Add(K);
						if (Queue.Num() >= MaxLocalVisit)
						{
							bReachedCap = true;
							break;
						}
					}
					if (bHitHuge || bReachedCap)
					{
						break;
					}
					// Fast exit: first wave found every boundary node in a single connected perimeter!
					if (HugeStamp == 0 && SmallPockets.Num() == 0 && WaveFound >= Need)
					{
						TotalFound = Need;
						break;
					}
				}
				if (TotalFound >= Need)
				{
					break;
				}
				if (bHitHuge)
				{
					// Relabel this wave's visited nodes with HugeStamp so future waves reaching them also detect HugeStamp.
					for (const int32 U : Queue)
					{
						SeenAt[U] = HugeStamp;
					}
					TotalFound += WaveFound;
				}
				else if (bReachedCap)
				{
					if (HugeStamp != 0)
					{
						OutFail = TEXT("split-huge");
						return false;   // two distinct >16k components: genuine landmass split!
					}
					HugeStamp = Wave;
					TotalFound += WaveFound;
				}
				else
				{
					// Wave exhausted completely before hitting MaxLocalVisit: exact finite component!
					if (Queue.Num() > MaxSmall)
					{
						OutFail = TEXT("split-med");
						return false;
					}
					SmallPockets.Add(Queue);
					TotalFound += WaveFound;
				}
			}

			// Assign fresh IDs to any pinched-off small pockets (keeping R on the huge component, or largest pocket).
			if (SmallPockets.Num() > 0)
			{
				int32 KeepPocketIdx = INDEX_NONE;
				if (HugeStamp == 0)
				{
					// No huge component: region R itself was small and split into SmallPockets. Keep R on the biggest.
					int32 BestN = -1;
					for (int32 p = 0; p < SmallPockets.Num(); ++p)
					{
						if (SmallPockets[p].Num() > BestN)
						{
							BestN = SmallPockets[p].Num();
							KeepPocketIdx = p;
						}
					}
				}
				for (int32 p = 0; p < SmallPockets.Num(); ++p)
				{
					if (p == KeepPocketIdx)
					{
						continue;
					}
					const TArray<int32>& Pocket = SmallPockets[p];
					const int32 NewId = ++MaxId;
					for (const int32 U : Pocket)
					{
						SetLabel(U, NewId);
					}
					if (Sizes.IsValidIndex(R))
					{
						Sizes[R] = FMath::Max(0, Sizes[R] - Pocket.Num());
					}
					if (Sizes.Num() <= NewId)
					{
						Sizes.SetNumZeroed(NewId + 1, EAllowShrinking::No);
					}
					Sizes[NewId] = Pocket.Num();
					if (MajorArr && MajorArr->Num() <= NewId)
					{
						MajorArr->SetNumZeroed(NewId + 1, EAllowShrinking::No);
					}
				}
			}
		}

		// 3. Label any isolated new interior pockets inside [Before..N-1].
		for (int32 Seed = Before; Seed < N; ++Seed)
		{
			if (GetLabel(Seed) != 0)
			{
				continue;
			}
			const int32 NewId = ++MaxId;
			SetLabel(Seed, NewId);
			Queue.Reset();
			Queue.Add(Seed);
			for (int32 Head = 0; Head < Queue.Num(); ++Head)
			{
				const int32 U = Queue[Head];
				const UVLGrid::FNode& NU = Nodes[U];
				for (int32 m = 0; m < 8; ++m)
				{
					if (bSkipHops && (NU.HopMask & (1 << m)) != 0)
					{
						continue;
					}
					const int32 K = NU.Nb[m];
					if (K >= Before && GetLabel(K) == 0)
					{
						SetLabel(K, NewId);
						Queue.Add(K);
					}
				}
			}
			if (Sizes.Num() <= NewId)
			{
				Sizes.SetNumZeroed(NewId + 1, EAllowShrinking::No);
			}
			Sizes[NewId] = Queue.Num();
			if (MajorArr && MajorArr->Num() <= NewId)
			{
				MajorArr->SetNumZeroed(NewId + 1, EAllowShrinking::No);
			}
		}
		return true;
	}
}

bool UVLGrid::TryUpdateRegionsLocal(int32 Before, const TArray<int32>& Boundary, int32& OutMainSize, const TCHAR*& OutFail)
{
	const int32 N = Nodes.Num();
	if (Main <= 0 || !RegionSizes.IsValidIndex(Main) || MaxRegionId <= 0 || Seen.Num() != N || StartMark.Num() != N)
	{
		OutFail = TEXT("guard");
		return false;
	}
	const bool bOk = UpdateComponentsLocal(
		Nodes, Before, Boundary, /*bSkipHops=*/false, RegionSizes, MaxRegionId, &Major, Seen, StartMark, Stamp,
		[this](int32 I) { return Nodes[I].Region; },
		[this](int32 I, int32 L) { Nodes[I].Region = L; },
		[this](int32 R) { return R == Main || IsMajor(R); },
		OutFail);
	if (!bOk)
	{
		return false;
	}
	if (RegionSizes[Main] < 4096)
	{
		OutFail = TEXT("main-small");
		return false;
	}
	OutMainSize = RegionSizes[Main];
	return true;
}

bool UVLGrid::TryUpdateFootRegionsLocal(int32 Before, const TArray<int32>& Boundary, const TCHAR*& OutFail)
{
	const int32 N = Nodes.Num();
	if (FootRegion.Num() != Before || MaxFootRegionId <= 0 || FootRegionSizes.Num() <= 1 || Seen.Num() != N || StartMark.Num() != N)
	{
		OutFail = TEXT("guard");
		return false;
	}
	FootRegion.AddZeroed(N - Before);
	int32* const Foot = FootRegion.GetData();
	return UpdateComponentsLocal(
		Nodes, Before, Boundary, /*bSkipHops=*/true, FootRegionSizes, MaxFootRegionId, nullptr, Seen, StartMark, Stamp,
		[Foot](int32 I) { return Foot[I]; },
		[Foot](int32 I, int32 L) { Foot[I] = L; },
		[](int32) { return false; },
		OutFail);
}

bool UVLGrid::Flood(TConstArrayView<int32> Goals, const TArray<int32>& Starts, bool bHop)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Flood);
	if (CVarFastFlood.GetValueOnGameThread() != 0 && NearWall.Num() == Nodes.Num() && StartMark.Num() == Nodes.Num() && NodeCellXY.Num() == Nodes.Num())
	{
		return FloodFast(Goals, Starts, bHop);
	}
	++Stamp;
	if (Stamp == 0)
	{
		FMemory::Memzero(Seen.GetData(), Seen.Num() * sizeof(uint32));
		Stamp = 1;
	}
	// A* toward the starts' bounding box (admissible for every start), expanding from the goal
	FIntPoint BMin(MAX_int32, MAX_int32), BMax(MIN_int32, MIN_int32);
	for (int32 S : Starts)
	{
		BMin = BMin.ComponentMin(CellOf(S));
		BMax = BMax.ComponentMax(CellOf(S));
	}
	auto H = [&](int32 I)
	{
		const FIntPoint C = CellOf(I);
		const int32 Dx = FMath::Max3(BMin.X - C.X, 0, C.X - BMax.X);
		const int32 Dy = FMath::Max3(BMin.Y - C.Y, 0, C.Y - BMax.Y);
		return float(FMath::Max(Dx, Dy)) + (Diag - 1.f) * float(FMath::Min(Dx, Dy));
	};
	TSet<int32> Remaining(Starts);
	TArray<FOpen> Open;
	Open.Reserve(4096);
	for (int32 G : Goals)
	{
		Seen[G] = Stamp;
		Cost[G] = 0.f;
		Next[G] = INDEX_NONE;
		Open.HeapPush({ H(G), G }, FOpenLess());
	}
	while (Open.Num() > 0)
	{
		FOpen Top;
		Open.HeapPop(Top, FOpenLess());
		const int32 I = Top.I;
		const float GCost = Cost[I];
		if (Top.F > GCost + H(I) + 1e-3f)
		{
			continue;
		}
		Remaining.Remove(I);
		if (Remaining.Num() == 0)
		{
			return true;
		}
		const float Here = Nodes[I].bNearWall ? 1.f + WallPenalty : 1.f;
		for (int32 n = 0; n < 8; ++n)
		{
			const int32 J = Nodes[I].Nb[n];
			if (J < 0)
			{
				continue;
			}
			float Hop = 0.f;            // (a hop: the walker goes from J to I, up or down)
			if (Nodes[I].HopMask & (1 << n))
			{
				if (!bHop)
				{
					continue;
				}
				Hop = Nodes[I].Z > Nodes[J].Z ? HopUpCost : HopDownCost;
			}
			const float There = Nodes[J].bNearWall ? 1.f + WallPenalty : 1.f;
			const float NewCost = GCost + (n >= 4 ? Diag : 1.f) * 0.5f * (Here + There) + Hop;
			if (Seen[J] != Stamp || NewCost < Cost[J])
			{
				Seen[J] = Stamp;
				Cost[J] = NewCost;
				Next[J] = I;
				Open.HeapPush({ NewCost + H(J), J }, FOpenLess());
			}
		}
	}
	return Remaining.Num() == 0;
}

bool UVLGrid::FloodFast(TConstArrayView<int32> Goals, const TArray<int32>& Starts, bool bHop)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_FloodFast);
	// Flood, step for step: the same order of expansion, the same costs and the same Next. Two things differ in how it
	// is written: a neighbour's wall flag comes from NearWall (a byte, where the node is 48 and in another cache line
	// for each of the eight), and the starts still to be reached are a count and a stamp per node, not a set that is
	// searched at every node taken off the heap.
	++Stamp;
	if (Stamp == 0)
	{
		FMemory::Memzero(Seen.GetData(), Seen.Num() * sizeof(uint32));
		FMemory::Memzero(StartMark.GetData(), StartMark.Num() * sizeof(uint32));
		Stamp = 1;
	}
	FIntPoint BMin(MAX_int32, MAX_int32), BMax(MIN_int32, MIN_int32);
	int32 RemainingCount = 0;
	uint32* const Mark = StartMark.GetData();
	for (int32 S : Starts)
	{
		BMin = BMin.ComponentMin(CellOf(S));
		BMax = BMax.ComponentMax(CellOf(S));
		if (Mark[S] != Stamp)
		{
			Mark[S] = Stamp;
			++RemainingCount;
		}
	}
	const FNode* const Node = Nodes.GetData();
	const uint8* const Wall = NearWall.GetData();
	// (perf, 2026-12-06) the cell's column and row from a table made with the search arrays (SyncSearchArrays), not two
	// divisions of the cell index read from the 48-byte node for every node pushed: the same numbers
	const FIntPoint* const CellXY = NodeCellXY.GetData();
	auto H = [&](int32 I)
	{
		const int32 Cx = CellXY[I].X, Cy = CellXY[I].Y;
		const int32 Dx = FMath::Max3(BMin.X - Cx, 0, Cx - BMax.X);
		const int32 Dy = FMath::Max3(BMin.Y - Cy, 0, Cy - BMax.Y);
		return float(FMath::Max(Dx, Dy)) + (Diag - 1.f) * float(FMath::Min(Dx, Dy));
	};
	float* const CostAt = Cost.GetData();
	int32* const NextAt = Next.GetData();
	uint32* const SeenAt = Seen.GetData();
	const uint32 Now = Stamp;
	TArray<FOpen> Open;
	Open.Reserve(4096);
	for (int32 G : Goals)
	{
		SeenAt[G] = Now;
		CostAt[G] = 0.f;
		NextAt[G] = INDEX_NONE;
		Open.HeapPush({ H(G), G }, FOpenLess());
	}
	const float WallCost = 1.f + WallPenalty;
	while (Open.Num() > 0)
	{
		FOpen Top;
		Open.HeapPop(Top, FOpenLess());
		const int32 I = Top.I;
		const float GCost = CostAt[I];
		if (Top.F > GCost + H(I) + 1e-3f)
		{
			continue;
		}
		if (Mark[I] == Now)
		{
			Mark[I] = 0;
			--RemainingCount;
		}
		if (RemainingCount == 0)
		{
			return true;
		}
		const float Here = Wall[I] ? WallCost : 1.f;
		const int32* const Nb = Node[I].Nb;
		const uint8 Hops = Node[I].HopMask;
		for (int32 n = 0; n < 8; ++n)
		{
			const int32 J = Nb[n];
			if (J < 0)
			{
				continue;
			}
			float Hop = 0.f;            // (a hop, as Flood's)
			if (Hops & (1 << n))
			{
				if (!bHop)
				{
					continue;
				}
				Hop = Node[I].Z > Node[J].Z ? HopUpCost : HopDownCost;
			}
			const float There = Wall[J] ? WallCost : 1.f;
			const float NewCost = GCost + (n >= 4 ? Diag : 1.f) * 0.5f * (Here + There) + Hop;
			if (SeenAt[J] != Now || NewCost < CostAt[J])
			{
				SeenAt[J] = Now;
				CostAt[J] = NewCost;
				NextAt[J] = I;
				Open.HeapPush({ NewCost + H(J), J }, FOpenLess());
			}
		}
	}
	return RemainingCount == 0;
}

void UVLGrid::StringPull(const TArray<int32>& Chain, TArray<FVector>& Out)
{
	// Chain runs start -> goal. Keep only the corners: from each anchor, as far along as a straight walk allows, and
	// that walk stays out of cells hard against a wall except the ones the search itself went through (a gate, the
	// bridge, the top of a flight of steps): the search paid to keep its distance, straightening must not give it back.
	if (Chain.Num() == 0)
	{
		return;
	}
	if (++RouteStamp == 0)
	{
		FMemory::Memzero(RouteMark.GetData(), RouteMark.Num() * sizeof(uint32));
		RouteStamp = 1;
	}
	for (int32 I : Chain)
	{
		RouteMark[I] = RouteStamp;
	}
	int32 Anchor = 0;
	while (Anchor < Chain.Num() - 1)
	{
		const FVector2D AnchorPos(NodePos(Chain[Anchor]));
		int32 FarI = Anchor + 1;
		for (int32 k = Anchor + 2; k < Chain.Num(); ++k)
		{
			if (WalkLine(Chain[Anchor], AnchorPos, FVector2D(NodePos(Chain[k])), Chain[k], ELineRule::Route))
			{
				FarI = k;
			}
			else if (k - FarI > 8)
			{
				break;
			}
		}
		Out.Add(NodePos(Chain[FarI]));
		Anchor = FarI;
	}
}

bool UVLGrid::FindGroupPaths(const TArray<FVector>& Starts, const FVector& Goal, TArray<TArray<FVector>>& OutPaths, TArray<FVector>* OutGoals, bool bHop)
{
	OutPaths.SetNum(Starts.Num());
	for (TArray<FVector>& P : OutPaths)
	{
		P.Reset();
	}
	if (OutGoals)
	{
		OutGoals->Init(Goal, Starts.Num());
	}
	if (!EnsureBuilt() || Starts.Num() == 0)
	{
		return true;
	}
	const double T0 = FPlatformTime::Seconds();
	const int32 GoalNode = NearestNode(Goal, 24);
	if (GoalNode == INDEX_NONE)
	{
		return false;
	}
	// the exact point asked for when it lies in an open cell, else that nearest cell's middle
	FIntPoint GC;
	const bool bExact = ToCell(FVector2D(Goal), GC) && CellIdx(GC) == Nodes[GoalNode].Cell;
	const FVector G = bExact ? FVector(Goal.X, Goal.Y, Nodes[GoalNode].Z) : NodePos(GoalNode);
	// (2026-12-09) walkers that do not jump: their pieces of ground are those on foot (no hops), and no hop is searched
	const bool bFoot = !bHop && FootRegion.Num() == Nodes.Num();
	auto GroundOf = [this, bFoot](int32 Node) { return bFoot ? FootRegion[Node] : Nodes[Node].Region; };
	const int32 GoalRegion = GroundOf(GoalNode);
	if (OutGoals)
	{
		OutGoals->Init(G, Starts.Num());
	}

	// Walkers that can walk straight at the goal need no search. The rest are sorted by the ground they stand on:
	// those on the goal's ground share one search; a walker cut off from it (on a ledge, across the gorge) is routed
	// to the nearest point its own ground comes to the goal.
	struct FWalker
	{
		int32 Index;
		int32 Node;
		bool bSnapped;
	};
	TMap<int32, TArray<FWalker>> ByRegion;
	int32 Searched = 0;
	for (int32 i = 0; i < Starts.Num(); ++i)
	{
		FWalker W{ i, NodeAt(Starts[i]), false };
		if (W.Node == INDEX_NONE)
		{
			W.Node = NearestNode(Starts[i], 6);
			W.bSnapped = true;
		}
		if (W.Node == INDEX_NONE)
		{
			if (OutGoals)
			{
				(*OutGoals)[i] = Starts[i];
			}
			continue;
		}
		// (2026-11-30) on ground off the map that no drop leads off (a pocket between rocks or trunks, a sill beside the
		// path): routed from the map's ground right beside it at its height, if there is any; it walks straight over
		if (TrapNode.Num() > 0 && Nodes[W.Node].Region != Nodes[GoalNode].Region && !IsMajor(Nodes[W.Node].Region) && !(LedgeNode.IsValidIndex(W.Node) && LedgeNode[W.Node]))
		{
			const int32 Beside = NearestNode(NodePos(W.Node), 3, Main);
			if (Beside != INDEX_NONE && FMath::Abs(Nodes[Beside].Z - Nodes[W.Node].Z) <= StepHeight)
			{
				W.Node = Beside;
				W.bSnapped = true;
			}
		}
		const int32 Region = GroundOf(W.Node);
		if (Region == GoalRegion && !W.bSnapped && WalkLine(W.Node, FVector2D(Starts[i]), FVector2D(G), GoalNode, ELineRule::Clear))
		{
			continue;
		}
		ByRegion.FindOrAdd(Region).Add(W);
		++Searched;
	}

	bool bAny = Searched < Starts.Num();
	TArray<int32> StartNodes, Chain;
	for (const TPair<int32, TArray<FWalker>>& Pair : ByRegion)
	{
		int32 To = GoalNode;
		// (2026-11-30) a walker on a ledge it dropped onto (off the map, the goal elsewhere): to the ledge's edge, over
		// it and on, not to the nearest point of the ledge
		TArray<FWalker> Stay;
		const TArray<FWalker>* Walkers = &Pair.Value;
		if (!bFoot && Pair.Key != GoalRegion && !IsMajor(Pair.Key) && WaysOut.Num() > 0)
		{
			for (const FWalker& W : Pair.Value)
			{
				FVector End = Goal;
				if (RouteOff(Starts[W.Index], W.Node, Goal, OutPaths[W.Index], End))
				{
					if (OutGoals)
					{
						(*OutGoals)[W.Index] = End;
					}
					bAny = true;
				}
				else
				{
					OutPaths[W.Index].Reset();
					Stay.Add(W);
				}
			}
			if (Stay.Num() == 0)
			{
				continue;
			}
			Walkers = &Stay;
		}
		if (Pair.Key != GoalRegion)
		{
			To = bFoot ? NearestFoot(Goal, 80, Pair.Key) : NearestNode(Goal, 80, Pair.Key, true);
			for (const FWalker& W : *Walkers)
			{
				if (OutGoals)
				{
					(*OutGoals)[W.Index] = To != INDEX_NONE ? NodePos(To) : Starts[W.Index];
				}
			}
			if (To == INDEX_NONE)
			{
				continue;
			}
		}
		// One walker alone (a unit planning again, the commander weighing a route): the corners between two nodes of
		// one grid are always the same ones, so the last answer for the pair is the answer (the memo is emptied
		// whenever the grid changes: SyncSearchArrays).
		const int32 MemoMode = Starts.Num() == 1 ? CVarRouteMemo.GetValueOnGameThread() : 0;
		const FRouteMemo* Known = MemoMode != 0 ? FindMemo((*Walkers)[0].Node, To, bHop) : nullptr;
		FRouteMemo KnownCopy;
		if (Known)
		{
			KnownCopy = *Known;     // (AddMemo below may move the array)
			Known = &KnownCopy;
		}
		if (Known && MemoMode == 1)
		{
			const FWalker& W = (*Walkers)[0];
			if (Known->bFound)
			{
				TArray<FVector>& Path = OutPaths[W.Index];
				Path = Known->Corners;
				if (Path.Num() > 0)
				{
					Path.Pop();
				}
				if (W.bSnapped)
				{
					Path.Insert(NodePos(W.Node), 0);
				}
				bAny = true;
			}
			continue;
		}
		StartNodes.Reset();
		for (const FWalker& W : *Walkers)
		{
			StartNodes.Add(W.Node);
		}
		Flood(MakeArrayView(&To, 1), StartNodes, bHop);
		for (const FWalker& W : *Walkers)
		{
			if (Seen[W.Node] != Stamp)
			{
				if (MemoMode != 0)
				{
					if (Known && Known->bFound)
					{
						UE_LOG(LogSovereignRealms, Warning, TEXT("GRID memo: %d -> %d was found before and is not now"), W.Node, To);
					}
					AddMemo(W.Node, To, false, TArray<FVector>(), bHop);
				}
				continue;
			}
			Chain.Reset();
			for (int32 I = W.Node; I != INDEX_NONE && Chain.Num() < Nodes.Num(); I = Next[I])
			{
				Chain.Add(I);
			}
			TArray<FVector>& Path = OutPaths[W.Index];
			StringPull(Chain, Path);
			if (MemoMode != 0)
			{
				if (Known && (!Known->bFound || Known->Corners != Path))
				{
					UE_LOG(LogSovereignRealms, Warning, TEXT("GRID memo: %d -> %d differs from the search (%d corners against %d)"), W.Node, To, Known->Corners.Num(), Path.Num());
				}
				AddMemo(W.Node, To, true, Path, bHop);
			}
			if (Path.Num() > 0)
			{
				Path.Pop();          // the goal cell's middle: the caller appends the exact slot instead
			}
			if (W.bSnapped)
			{
				Path.Insert(NodePos(W.Node), 0);
			}
			bAny = true;
		}
	}
	const double GroupMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	UE_LOG(LogSovereignRealms, Verbose, TEXT("PATH group of %d (%d searched) in %.2f ms"), Starts.Num(), Searched, GroupMs);
	if (GroupMs > 8.0)
	{
		// (perf, 2026-12-03: the long searches by name, for the next capture)
		UE_LOG(LogSovereignRealms, Log, TEXT("PATH slow: a group of %d (%d searched, %d piece(s) of ground) to %.0f %.0f took %.1f ms; the first of them %.0f m off"),
			Starts.Num(), Searched, ByRegion.Num(), Goal.X, Goal.Y, GroupMs, FVector::Dist2D(Starts[0], Goal) / 100.0);
	}
	return bAny;
}

bool UVLGrid::SearchOne(FSearchScratch& S, uint32 JobStamp, int32 Start, int32 To, TArray<FVector>& OutCorners) const
{
	// FloodFast for one goal and one start, then the chain and StringPull, on arrays the caller owns: the same
	// expansion, costs and corners as FindGroupPaths gets for one walker. Reads the grid only.
	const FNode* const Node = Nodes.GetData();
	const uint8* const Wall = NearWall.GetData();
	const int32 Dim = DimX;
	const FIntPoint SC = CellOf(Start);
	auto H = [&](int32 I)
	{
		const int32 C = Node[I].Cell;
		const int32 Cx = C % Dim, Cy = C / Dim;
		const int32 Dx = FMath::Max3(SC.X - Cx, 0, Cx - SC.X);
		const int32 Dy = FMath::Max3(SC.Y - Cy, 0, Cy - SC.Y);
		return float(FMath::Max(Dx, Dy)) + (Diag - 1.f) * float(FMath::Min(Dx, Dy));
	};
	float* const CostAt = S.Cost.GetData();
	int32* const NextAt = S.Next.GetData();
	uint32* const SeenAt = S.Seen.GetData();
	TArray<FOpen> Open;
	Open.Reserve(4096);
	SeenAt[To] = JobStamp;
	CostAt[To] = 0.f;
	NextAt[To] = INDEX_NONE;
	Open.HeapPush({ H(To), To }, FOpenLess());
	const float WallCost = 1.f + WallPenalty;
	while (Open.Num() > 0)
	{
		FOpen Top;
		Open.HeapPop(Top, FOpenLess());
		const int32 I = Top.I;
		const float GCost = CostAt[I];
		if (Top.F > GCost + H(I) + 1e-3f)
		{
			continue;
		}
		if (I == Start)
		{
			break;          // (the one start is reached: as Flood returns when none remain)
		}
		const float Here = Wall[I] ? WallCost : 1.f;
		const int32* const Nb = Node[I].Nb;
		const uint8 Hops = Node[I].HopMask;
		for (int32 n = 0; n < 8; ++n)
		{
			const int32 J = Nb[n];
			if (J < 0)
			{
				continue;
			}
			// (a hop, as Flood's: the routes searched here are for walkers that jump)
			const float Hop = (Hops & (1 << n)) ? (Node[I].Z > Node[J].Z ? HopUpCost : HopDownCost) : 0.f;
			const float There = Wall[J] ? WallCost : 1.f;
			const float NewCost = GCost + (n >= 4 ? Diag : 1.f) * 0.5f * (Here + There) + Hop;
			if (SeenAt[J] != JobStamp || NewCost < CostAt[J])
			{
				SeenAt[J] = JobStamp;
				CostAt[J] = NewCost;
				NextAt[J] = I;
				Open.HeapPush({ NewCost + H(J), J }, FOpenLess());
			}
		}
	}
	if (SeenAt[Start] != JobStamp)
	{
		return false;
	}
	TArray<int32> Chain;
	for (int32 I = Start; I != INDEX_NONE && Chain.Num() < Nodes.Num(); I = NextAt[I])
	{
		Chain.Add(I);
	}
	// (StringPull, with marks of this search)
	uint32* const Mark = S.Mark.GetData();
	for (int32 I : Chain)
	{
		Mark[I] = JobStamp;
	}
	int32 Anchor = 0;
	while (Anchor < Chain.Num() - 1)
	{
		const FVector2D AnchorPos(NodePos(Chain[Anchor]));
		int32 FarI = Anchor + 1;
		for (int32 k = Anchor + 2; k < Chain.Num(); ++k)
		{
			if (WalkLine(Chain[Anchor], AnchorPos, FVector2D(NodePos(Chain[k])), Chain[k], ELineRule::Route, Mark, JobStamp))
			{
				FarI = k;
			}
			else if (k - FarI > 8)
			{
				break;
			}
		}
		OutCorners.Add(NodePos(Chain[FarI]));
		Anchor = FarI;
	}
	return true;
}

void UVLGrid::PrewarmRoutes(TConstArrayView<TPair<FVector, FVector>> Pairs)
{
	if (CVarParallelRoutes.GetValueOnGameThread() == 0 || CVarRouteMemo.GetValueOnGameThread() == 0 || !EnsureBuilt()
		|| NearWall.Num() != Nodes.Num())
	{
		return;
	}
	// which searches FindPath would run for these (FindGroupPaths, for one walker), less those the memo has
	struct FJob
	{
		int32 Start = INDEX_NONE, To = INDEX_NONE;
		bool bFound = false;
		TArray<FVector> Corners;
	};
	TArray<FJob> Jobs;
	for (const TPair<FVector, FVector>& P : Pairs)
	{
		const FVector& From = P.Key;
		const FVector& Goal = P.Value;
		const int32 GoalNode = NearestNode(Goal, 24);
		if (GoalNode == INDEX_NONE)
		{
			continue;
		}
		FIntPoint GC;
		const bool bExact = ToCell(FVector2D(Goal), GC) && CellIdx(GC) == Nodes[GoalNode].Cell;
		const FVector G = bExact ? FVector(Goal.X, Goal.Y, Nodes[GoalNode].Z) : NodePos(GoalNode);
		int32 StartNode = NodeAt(From);
		bool bSnapped = false;
		if (StartNode == INDEX_NONE)
		{
			StartNode = NearestNode(From, 6);
			bSnapped = true;
		}
		if (StartNode == INDEX_NONE)
		{
			continue;
		}
		const int32 Region = Nodes[StartNode].Region;
		if (Region == Nodes[GoalNode].Region && !bSnapped && WalkLine(StartNode, FVector2D(From), FVector2D(G), GoalNode, ELineRule::Clear))
		{
			continue;       // (straight there: no search)
		}
		int32 To = GoalNode;
		if (Region != Nodes[GoalNode].Region)
		{
			To = NearestNode(Goal, 80, Region, true);
			if (To == INDEX_NONE)
			{
				continue;
			}
		}
		if (FindMemo(StartNode, To) || Jobs.ContainsByPredicate([StartNode, To](const FJob& J) { return J.Start == StartNode && J.To == To; }))
		{
			continue;
		}
		FJob& J = Jobs.AddDefaulted_GetRef();
		J.Start = StartNode;
		J.To = To;
	}
	if (Jobs.Num() < 2)
	{
		return;             // (one search: FindPath runs it as ever)
	}
	const double T0 = FPlatformTime::Seconds();
	const int32 Workers = FMath::Clamp(FMath::Min(Jobs.Num(), FPlatformMisc::NumberOfCoresIncludingHyperthreads() - 2), 1, 8);
	const int32 N = Nodes.Num();
	ParallelFor(Workers, [this, &Jobs, Workers, N](int32 W)
	{
		// (the arrays of each worker are its own, made here and gone when it is done: 20 bytes a node)
		FSearchScratch S;
		S.Cost.SetNumUninitialized(N);
		S.Next.SetNumUninitialized(N);
		S.Seen.SetNumZeroed(N);
		S.Mark.SetNumZeroed(N);
		uint32 JobStamp = 0;
		for (int32 j = W; j < Jobs.Num(); j += Workers)
		{
			Jobs[j].bFound = SearchOne(S, ++JobStamp, Jobs[j].Start, Jobs[j].To, Jobs[j].Corners);
		}
	});
	for (const FJob& J : Jobs)
	{
		AddMemo(J.Start, J.To, J.bFound, J.Corners);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("PATH %d route(s) of %d searched side by side on %d worker(s) in %.1f ms"), Jobs.Num(), Pairs.Num(), Workers, (FPlatformTime::Seconds() - T0) * 1000.0);
}

const UVLGrid::FRouteMemo* UVLGrid::FindMemo(int32 From, int32 To, bool bHop)
{
	for (FRouteMemo& M : Memo)
	{
		if (M.From == From && M.To == To && M.bHop == bHop)
		{
			M.Used = ++MemoClock;
			return &M;
		}
	}
	return nullptr;
}

void UVLGrid::AddMemo(int32 From, int32 To, bool bFound, const TArray<FVector>& Corners, bool bHop)
{
	FRouteMemo* Slot = nullptr;
	for (FRouteMemo& M : Memo)
	{
		if (M.From == From && M.To == To && M.bHop == bHop)
		{
			Slot = &M;
			break;
		}
	}
	if (!Slot)
	{
		if (Memo.Num() < MemoSize)
		{
			Slot = &Memo.AddDefaulted_GetRef();
		}
		else
		{
			Slot = &Memo[0];
			for (FRouteMemo& M : Memo)
			{
				if (M.Used < Slot->Used)
				{
					Slot = &M;      // (the one asked for longest ago goes)
				}
			}
		}
	}
	Slot->From = From;
	Slot->To = To;
	Slot->bFound = bFound;
	Slot->Corners = Corners;
	Slot->bHop = bHop;
	Slot->Used = ++MemoClock;
}

bool UVLGrid::FindPath(const FVector& From, const FVector& Goal, TArray<FVector>& OutPath, bool bHop)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_FindPath);      // Unreal Insights (-trace=cpu): Docs/UE59/AUDIT.md
	TArray<TArray<FVector>> Paths;
	TArray<FVector> Goals;
	const bool bOk = FindGroupPaths({ From }, Goal, Paths, &Goals, bHop);
	OutPath = Paths.Num() > 0 ? Paths[0] : TArray<FVector>();
	OutPath.Add(Goals.Num() > 0 ? Goals[0] : Goal);
	return bOk;
}

bool UVLGrid::CanWalkStraight(const FVector& From, const FVector& To, bool bOffWalls, FVector* Out) const
{
	if (!IsBuilt())
	{
		return false;
	}
	int32 A = NodeAt(From, 200.f);
	if (A == INDEX_NONE)
	{
		A = NearestNode(From, 2);
	}
	const int32 B = NodeAt(To, 200.f);
	if (A == INDEX_NONE || B == INDEX_NONE || Nodes[A].Region != Nodes[B].Region)
	{
		return false;
	}
	if (Out)
	{
		*Out = FVector(To.X, To.Y, Nodes[B].Z);
	}
	return WalkLine(A, FVector2D(From), FVector2D(To), B, bOffWalls ? ELineRule::Clear : ELineRule::Any);
}

bool UVLGrid::IsOpenGround(const FVector& P) const
{
	const int32 Node = IsBuilt() ? NodeAt(P, 150.f) : INDEX_NONE;
	return Node != INDEX_NONE && !Nodes[Node].bNearWall;
}

bool UVLGrid::GroundAhead(const FVector& From, const FVector2D& Dir, float Want, FVector& Out, bool bRoom) const
{
	if (!IsBuilt())
	{
		return false;
	}
	int32 Start = NodeAt(From, 200.f);
	Start = Start != INDEX_NONE ? Start : NearestNode(From, 6);
	if (Start == INDEX_NONE)
	{
		return false;
	}
	// the walk from From to each node nearby (Dijkstra over the joins, in cells), as far as such a walk can go
	const float MaxWalk = (Want * 1.34f + 200.f) / Cell;
	TMap<int32, float> Walk;
	TArray<TPair<float, int32>> Heap;
	Walk.Add(Start, 0.f);
	Heap.HeapPush(TPair<float, int32>(0.f, Start), [](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
	while (Heap.Num() > 0)
	{
		TPair<float, int32> Top;
		Heap.HeapPop(Top, [](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
		if (Top.Key > Walk.FindRef(Top.Value) + 1e-3f)
		{
			continue;
		}
		for (int32 n = 0; n < 8; ++n)
		{
			const int32 J = Nodes[Top.Value].Nb[n];
			const float G = Top.Key + (n < 4 ? 1.f : 1.4142f);
			if (J < 0 || G > MaxWalk)
			{
				continue;
			}
			const float* Was = Walk.Find(J);
			if (!Was || G < *Was - 1e-3f)
			{
				Walk.Add(J, G);
				Heap.HeapPush(TPair<float, int32>(G, J), [](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
			}
		}
	}
	const FVector2D D = Dir.GetSafeNormal();
	const FVector2D F(From);
	float BestScore = -TNumericLimits<float>::Max();
	int32 Best = INDEX_NONE;
	for (const TPair<int32, float>& It : Walk)
	{
		const FNode& Node = Nodes[It.Key];
		const FVector2D P(NodePos(It.Key));
		const float Straight = FVector2D::Distance(P, F);
		if (Node.bNearWall || It.Value * Cell > Straight * 1.34f + 200.f)
		{
			continue;
		}
		// room round it: every node within two cells is open ground (a block of troops forms round it)
		bool bSpace = true;
		for (int32 n = 0; n < 8 && bSpace && bRoom; ++n)
		{
			const int32 J = Node.Nb[n];
			bSpace = J >= 0 && !Nodes[J].bNearWall && Nodes[J].Nb[n] >= 0 && !Nodes[Nodes[J].Nb[n]].bNearWall;
		}
		if (!bSpace)
		{
			continue;
		}
		const float Along = FVector2D::DotProduct(P - F, D);
		const float Across = FMath::Abs(FVector2D::CrossProduct(D, P - F));
		const float Score = -FMath::Abs(Along - Want) - 0.6f * Across;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = It.Key;
		}
	}
	if (Best == INDEX_NONE)
	{
		return false;
	}
	Out = NodePos(Best);
	return true;
}

void UVLGrid::FitSlots(const FVector& Goal, const TArray<FVector2D>& Slots, TArray<FVector>& Out, bool bOffFootprints) const
{
	Out.Reset();
	for (const FVector2D& S : Slots)
	{
		Out.Add(FVector(S.X, S.Y, Goal.Z));
	}
	const int32 GoalNode = IsBuilt() ? NodeAt(Goal, 200.f) : INDEX_NONE;
	if (GoalNode == INDEX_NONE || Slots.Num() == 0)
	{
		return;
	}
	const FIntPoint GC = CellOf(GoalNode);
	// ground that can be walked to from the goal without leaving the formation's neighbourhood
	float Reach = 0.f;
	for (const FVector2D& S : Slots)
	{
		Reach = FMath::Max(Reach, float(FMath::Max(FMath::Abs(S.X - Goal.X), FMath::Abs(S.Y - Goal.Y))));
	}
	// (off the footprints: room beyond the formation to step off a field, up to 15 m more)
	const int32 R = FMath::Clamp(FMath::CeilToInt(Reach / Cell) + 6 + (bOffFootprints ? FMath::CeilToInt(1500.f / Cell) : 0), 8, bOffFootprints ? 90 : 60);
	const int32 W = 2 * R + 1;
	TArray<int32> Near;          // per cell of the neighbourhood: the node reached there, or -1
	Near.Init(INDEX_NONE, W * W);
	auto Local = [&](const FIntPoint& C) { return (C.Y - GC.Y + R) * W + (C.X - GC.X + R); };
	auto InsideR = [&](const FIntPoint& C) { return FMath::Abs(C.X - GC.X) <= R && FMath::Abs(C.Y - GC.Y) <= R; };
	// the neighbourhood's cells on a building's footprint (50 cm clear of it), drawn once from the few footprints that
	// reach into it: an order's cost, nothing a frame
	TBitArray<> OnBuilding;
	if (bOffFootprints)
	{
		TArray<UVLConstruction::FFootprint> Prints;
		if (const UVLConstruction* Construction = UVLConstruction::Get(this))
		{
			const FVector2D GP = CellCentre(GC), Ext(float(R + 1) * Cell, float(R + 1) * Cell);
			Construction->FootprintsIn(FBox2D(GP - Ext, GP + Ext), 50.f, Prints);
		}
		if (Prints.Num() > 0)
		{
			OnBuilding.Init(false, W * W);
			for (const UVLConstruction::FFootprint& F : Prints)
			{
				const float Reach2 = F.Half.Size();
				const FIntPoint Lo = ToCellClamped(F.Centre - FVector2D(Reach2, Reach2)), Hi = ToCellClamped(F.Centre + FVector2D(Reach2, Reach2));
				const float c = FMath::Cos(FMath::DegreesToRadians(F.Yaw)), sn = FMath::Sin(FMath::DegreesToRadians(F.Yaw));
				for (int32 y = FMath::Max(Lo.Y, GC.Y - R); y <= FMath::Min(Hi.Y, GC.Y + R); ++y)
				{
					for (int32 x = FMath::Max(Lo.X, GC.X - R); x <= FMath::Min(Hi.X, GC.X + R); ++x)
					{
						const FVector2D D = CellCentre(FIntPoint(x, y)) - F.Centre;
						if (FMath::Abs(D.X * c + D.Y * sn) <= F.Half.X && FMath::Abs(-D.X * sn + D.Y * c) <= F.Half.Y)
						{
							OnBuilding[Local(FIntPoint(x, y))] = true;
						}
					}
				}
			}
		}
	}
	auto Built = [&](const FIntPoint& C) { return OnBuilding.Num() > 0 && OnBuilding[Local(C)]; };
	TArray<int32> Front;
	Front.Add(GoalNode);
	Near[Local(GC)] = GoalNode;
	if (Built(GC))
	{
		// (the goal on a building: a farm's fenced field is ground of its own, walled in. The open ground round it is
		// reached from the nearest of it as well)
		if (const UVLConstruction* Construction = UVLConstruction::Get(this))
		{
			const int32 Open = NodeAt(Construction->OpenGroundNear(Goal, 50.f, FMath::Min(float(R) * Cell, 3000.f)), 200.f);
			if (Open != INDEX_NONE && InsideR(CellOf(Open)) && Near[Local(CellOf(Open))] == INDEX_NONE && !Built(CellOf(Open)))
			{
				Front.Add(Open);
				Near[Local(CellOf(Open))] = Open;
			}
		}
	}
	for (int32 Head = 0; Head < Front.Num(); ++Head)
	{
		for (int32 n = 0; n < 8; ++n)
		{
			const int32 J = Nodes[Front[Head]].Nb[n];
			if (J < 0)
			{
				continue;
			}
			const FIntPoint NC = CellOf(J);
			if (!InsideR(NC) || Near[Local(NC)] != INDEX_NONE)
			{
				continue;
			}
			Near[Local(NC)] = J;
			Front.Add(J);
		}
	}
	TSet<int32> Taken;
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const FVector2D S = Slots[i];
		const FIntPoint SC = ToCellClamped(S);
		if (InsideR(SC) && Near[Local(SC)] != INDEX_NONE && !Nodes[Near[Local(SC)]].bNearWall && !Taken.Contains(Near[Local(SC)]) && !Built(SC))
		{
			Taken.Add(Near[Local(SC)]);
			Out[i].Z = Nodes[Near[Local(SC)]].Z;
			continue;
		}
		float BestScore = TNumericLimits<float>::Max();
		int32 Best = INDEX_NONE;
		// (off the footprints: first the open ground only, as far as the neighbourhood goes; none there: as before)
		for (int32 Pass = OnBuilding.Num() > 0 ? 0 : 1; Pass < 2 && Best == INDEX_NONE; ++Pass)
		for (int32 Ring = 0; Ring <= (Pass == 0 ? 2 * R : 12) && Best == INDEX_NONE; ++Ring)
		{
			for (int32 dy = -Ring; dy <= Ring; ++dy)
			{
				// (the ring's own cells only: a middle row has just its two ends, the same cells in the same order)
				for (int32 dx = -Ring; dx <= Ring; dx += (FMath::Abs(dy) == Ring || Ring == 0) ? 1 : 2 * Ring)
				{
					if (FMath::Max(FMath::Abs(dx), FMath::Abs(dy)) != Ring)
					{
						continue;
					}
					const FIntPoint NC(SC.X + dx, SC.Y + dy);
					if (!InsideR(NC) || Near[Local(NC)] == INDEX_NONE || (Pass == 0 && Built(NC)))
					{
						continue;
					}
					const int32 J = Near[Local(NC)];
					const float Score = FVector2D::DistSquared(CellCentre(NC), S) + (Taken.Contains(J) ? FMath::Square(Cell * 4.f) : 0.f)
						+ (Nodes[J].bNearWall ? FMath::Square(Cell) : 0.f);
					if (Score < BestScore)
					{
						BestScore = Score;
						Best = J;
					}
				}
			}
		}
		if (Best != INDEX_NONE)
		{
			Out[i] = NodePos(Best);
			Taken.Add(Best);
		}
		else
		{
			Out[i] = FVector(Goal.X, Goal.Y, Nodes[GoalNode].Z);
		}
	}
}

void UVLGrid::DebugDraw(const FVector& Around, float Radius, float Seconds) const
{
	UWorld* World = GetWorld();
	if (!World || !IsBuilt())
	{
		return;
	}
	const FIntPoint Lo = ToCellClamped(FVector2D(Around) - FVector2D(Radius, Radius)), Hi = ToCellClamped(FVector2D(Around) + FVector2D(Radius, Radius));
	for (int32 y = Lo.Y; y <= Hi.Y; ++y)
	{
		for (int32 x = Lo.X; x <= Hi.X; ++x)
		{
			const int32 CI = y * DimX + x;
			for (int32 k = 0; k < Count[CI]; ++k)
			{
				const FNode& Node = Nodes[First[CI] + k];
				const FColor Colour = Node.Region != Main ? FColor(255, 60, 200) : Node.HopMask != 0 ? FColor(40, 200, 255) : (Node.bNearWall ? FColor(255, 210, 40) : FColor(60, 255, 90));
				DrawDebugPoint(World, NodePos(First[CI] + k) + FVector(0.f, 0.f, 8.f), 5.f, Colour, false, Seconds);
				// (2026-12-09) a hop: a line up the ledge, from its lower end (blue: the end a jump starts from)
				for (int32 n = 0; n < 4; ++n)
				{
					const int32 J = Node.Nb[n];
					if ((Node.HopMask & (1 << n)) && J >= 0 && Nodes[J].Z > Node.Z)
					{
						DrawDebugLine(World, NodePos(First[CI] + k) + FVector(0.f, 0.f, 8.f), NodePos(J) + FVector(0.f, 0.f, 8.f), FColor(40, 200, 255), false, Seconds, 0, 2.f);
					}
				}
			}
		}
	}
	// (2026-12-02) and the posts of the water wall and the trap wall there (the grid's own sampling never sees them)
	if (const AActor* Wall = WaterWall.Get())
	{
		TInlineComponentArray<UVLWaterWall*> Pieces(Wall);
		for (const UVLWaterWall* Piece : Pieces)
		{
			if (!Piece->Body)
			{
				continue;
			}
			const FTransform Xf = Piece->GetComponentTransform();
			for (const FKBoxElem& B : Piece->Body->AggGeom.BoxElems)
			{
				const FVector C = Xf.TransformPosition(B.Center);
				if (FVector2D::Distance(FVector2D(C), FVector2D(Around)) < Radius + FMath::Max(B.X, B.Y))
				{
					DrawDebugBox(World, C, FVector(B.X, B.Y, B.Z) * 0.5f, FColor(255, 40, 40), false, Seconds, 0, 2.f);
				}
			}
		}
	}
}

void UVLGrid::FindDeadZones(TArray<FDeadZone>& Out, TArray<FBlindDrop>* OutBlind) const
{
	Out.Reset();
	UWorld* World = GetWorld();
	if (!World || !IsBuilt())
	{
		return;
	}
	// what a unit collides with: everything but pawns and the water's sheets (the water wall and the walls round the
	// map's edge stop it: they count)
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLGridDead), true);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->IsA<APawn>() || It->ActorHasTag(TEXT("Water")))
		{
			Params.AddIgnoredActor(*It);
		}
	}
	const float Lift = StepHeight + 4.f;
	const float HalfHeight = FMath::Max((UnitHeight - Lift) * 0.5f, UnitRadius);
	const FCollisionShape Body = FCollisionShape::MakeCapsule(UnitRadius, HalfHeight);
	// 1. the edges a unit can step off: a node's side with no join, and no floor of the grid at its height in the cell
	// beyond. Where it then ends up is asked of the world, as its body would go: over the edge, down onto whatever is
	// under it, and, where that is no floor of the grid (the foot of a bank's face is too tight for a node, a smooth
	// bank steeper than a unit climbs has none at all), on down the lowest way to the first floor that is one
	struct FDrop
	{
		int32 From, Cell;   // the node stepped off, the cell stepped into
		int32 To;           // the node it ends up on or beside; none: a floor the grid has no node near (Open 2)
		float Z;            // the floor it first comes down on
		uint8 Open;         // 0: nobody steps off there (or not down, or into the water); 1; 2
	};
	const float Bottom = SampleBottom;
	// the body from standing at A (its feet at Z) to over B, then down: where its feet come down there, and whether on
	// a slope it slides down (steeper than AVLKing's walkable floor, 50 degrees)
	auto Step = [&](const FVector2D& A, const FVector2D& B, float Z, float& OutZ, bool& bOutSteep)
	{
		const float ZC = Z + Lift + HalfHeight;
		FHitResult Hit;
		if (World->SweepSingleByChannel(Hit, FVector(A.X, A.Y, ZC), FVector(B.X, B.Y, ZC), FQuat::Identity, ECC_Pawn, Body, Params))
		{
			return false;       // (a wall, a fence, a trunk, a face, the water wall: nobody goes that way)
		}
		if (!World->SweepSingleByChannel(Hit, FVector(B.X, B.Y, ZC), FVector(B.X, B.Y, Bottom), FQuat::Identity, ECC_Pawn, Body, Params) || Hit.bStartPenetrating)
		{
			return false;
		}
		OutZ = Hit.Location.Z - HalfHeight;
		bOutSteep = Hit.ImpactNormal.Z < 0.64f;
		return true;
	};
	// the node of a cell at that height; Ring 1, 2: or the nearest that near beside it, a step up or down
	auto NodeBy = [&](const FIntPoint& C, float Z, int32 Ring)
	{
		int32 Best = INDEX_NONE;
		float BestD = TNumericLimits<float>::Max();
		for (int32 dy = -Ring; dy <= Ring; ++dy)
		{
			for (int32 dx = -Ring; dx <= Ring; ++dx)
			{
				const FIntPoint QC(C.X + dx, C.Y + dy);
				if (!InGrid(QC))
				{
					continue;
				}
				const int32 QI = CellIdx(QC);
				for (int32 k = 0; k < Count[QI]; ++k)
				{
					const FNode& Q = Nodes[First[QI] + k];
					const float Score = float(dx * dx + dy * dy) * 100.f + FMath::Abs(Q.Z - Z);
					if (Q.Region > 0 && FMath::Abs(Q.Z - Z) <= ((dx | dy) == 0 ? 30.f : StepHeight) && Score < BestD)
					{
						BestD = Score;
						Best = First[QI] + k;
					}
				}
			}
		}
		return Best;
	};
	// where a body that has come down at C (its feet at Z, from the cell Came) ends up: on the node there, or, where
	// there is none (it hangs half over the rim it stepped off, slides down a bank, stands at the foot of a face), on
	// down: straight on if that is down (a body that walks off an edge goes on the way it went), else the lowest way,
	// the cells round it tried lowest first (a trace each, then the body). 1: on the node OutTo; 2: on a floor with no
	// node near, under Rim by more than a step; 0: in the water, or nowhere to speak of
	auto Settle = [&](FIntPoint C, FIntPoint Came, float Z, bool bSteep, float Rim, bool bLog, int32& OutTo) -> uint8
	{
		OutTo = INDEX_NONE;
		FVector2D P = CellCentre(C);
		FHitResult Hit;
		for (int32 Hop = 0; Hop < 40; ++Hop)
		{
			if (WaterZ[CellIdx(C)] > Z + WetLimitAt(WaterZ[CellIdx(C)]))
			{
				return 0;       // (into the water: put back on land, AVLKing::UpdateSafety)
			}
			OutTo = NodeBy(C, Z, 0);
			if (bLog)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("DEADCELL   hop %d at (%.0f, %.0f, %.0f) steep %d node %d region %d"), Hop, P.X, P.Y, Z, bSteep ? 1 : 0, OutTo, OutTo != INDEX_NONE ? Nodes[OutTo].Region : 0);
			}
			if (OutTo != INDEX_NONE)
			{
				break;
			}
			const float Low = Z - (bSteep ? 4.f : 20.f);
			FIntPoint NextCell = C;
			float NextZ = 0.f;
			bool bNextSteep = false;
			const FIntPoint Ahead = C + (C - Came);
			if (InGrid(Ahead) && Ahead != C && Step(P, CellCentre(Ahead), Z, NextZ, bNextSteep) && NextZ < Low)
			{
				NextCell = Ahead;
			}
			else
			{
				TPair<float, int32> Lower[8];
				int32 NumLower = 0;
				for (int32 n = 0; n < 8; ++n)
				{
					const FIntPoint QC = C + Neighbours[n];
					if (QC == Ahead || !InGrid(QC))
					{
						continue;
					}
					const FVector2D Q = CellCentre(QC);
					if (World->LineTraceSingleByChannel(Hit, FVector(Q.X, Q.Y, Z + Lift), FVector(Q.X, Q.Y, Bottom), ECC_Pawn, Params) && !Hit.bStartPenetrating && Hit.ImpactPoint.Z < Low)
					{
						int32 At = NumLower++;
						for (; At > 0 && Lower[At - 1].Key > Hit.ImpactPoint.Z; --At)
						{
							Lower[At] = Lower[At - 1];
						}
						Lower[At] = TPair<float, int32>(float(Hit.ImpactPoint.Z), n);
					}
				}
				for (int32 i = 0; i < NumLower && NextCell == C; ++i)
				{
					const FIntPoint QC = C + Neighbours[Lower[i].Value];
					if (Step(P, CellCentre(QC), Z, NextZ, bNextSteep) && NextZ < Low)
					{
						NextCell = QC;
					}
				}
				if (NextCell == C)
				{
					// (nowhere lower: it stands here; near a floor of the grid, on that one)
					OutTo = bSteep ? INDEX_NONE : NodeBy(C, Z, 2);
					if (bLog)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("DEADCELL   nowhere lower: node %d region %d"), OutTo, OutTo != INDEX_NONE ? Nodes[OutTo].Region : 0);
					}
					break;
				}
			}
			Came = C;
			C = NextCell;
			P = CellCentre(C);
			Z = NextZ;
			bSteep = bNextSteep;
		}
		return OutTo != INDEX_NONE ? 1 : (Z < Rim - StepHeight ? 2 : 0);
	};
	// one edge: D filled in for where the body comes down beyond it; More: where it comes down farther out
	constexpr float FallPace = 760.f;           // cm/s: AVLKing's RunSpeed
	constexpr float FallGravity = 980.f * 1.6f; // (its GravityScale)
	// (the owner, 2026-11-30: "tighten Stormcrag's invisible boundaries around actual traps") ... and a body that JUMPS
	// off the edge at a run flies farther still (a hero: 9 m on the level, 12 to 13 m off a bank 6 m over a channel):
	// over the water under a bank that gets no post of its own (the drop ends in the water) onto the strand beyond.
	// Only onto ground to speak of (JumpNodes: 4 m2), and only down: nobody is kept from jumping UP a mountain
	constexpr float JumpSpeed = VLRules::HeroJumpZ;
	constexpr int32 JumpNodes = 16;
	TArray<int32> Sizes;
	{
		int32 Most = 0;
		for (const FNode& Node : Nodes)
		{
			Most = FMath::Max(Most, Node.Region);
		}
		Sizes.Init(0, Most + 1);
		for (const FNode& Node : Nodes)
		{
			if (Node.Region > 0)
			{
				++Sizes[Node.Region];
			}
		}
	}
	// (per cell: it has a floor that is not the map's; the cells round every edge are looked through for those)
	TArray<uint8> OffCell;
	OffCell.Init(0, DimX * DimY);
	for (int32 CI = 0; CI < DimX * DimY; ++CI)
	{
		for (int32 k = 0; k < Count[CI]; ++k)
		{
			const int32 R = Nodes[First[CI] + k].Region;
			OffCell[CI] |= R > 0 && !IsMajor(R) ? 1 : 0;
		}
	}
	auto Probe = [&](FDrop& D, TArray<FDrop>& More)
	{
		const FNode& Node = Nodes[D.From];
		const FIntPoint C0 = CellOf(D.From), C(D.Cell % DimX, D.Cell / DimX);
		const FVector2D P0 = CellCentre(C0), P = CellCentre(C);
		// (most edges end here, on one trace: the cell beyond is a trunk, a wall, a rock, the face of higher ground,
		// the water wall's post, or level ground too tight for a node)
		FHitResult Hit;
		const bool bLog = DebugDrops.bIsValid && DebugDrops.IsInside(P0);
		const bool bTrace = World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, Node.Z + Lift), FVector(P.X, P.Y, Bottom), ECC_Pawn, Params);
		if (bLog)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("DEADCELL edge (%.0f, %.0f, %.0f) -> (%.0f, %.0f): trace %d pen %d z %.0f normal %.2f water %.0f"), P0.X, P0.Y, Node.Z, P.X, P.Y,
				bTrace ? 1 : 0, Hit.bStartPenetrating ? 1 : 0, Hit.ImpactPoint.Z, Hit.ImpactNormal.Z, WaterZ[D.Cell]);
		}
		if (!bTrace || Hit.bStartPenetrating || Hit.ImpactPoint.Z > Node.Z + 8.f || (Hit.ImpactPoint.Z > Node.Z - 8.f && Hit.ImpactNormal.Z > 0.7f))
		{
			return;
		}
		const float Under = Hit.ImpactPoint.Z;      // (what lies under the middle of the cell stepped into)
		float Z = 0.f;
		bool bSteep = false;
		if (!Step(P0, P, Node.Z, Z, bSteep))
		{
			if (bLog)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("DEADCELL   the body does not get there"));
			}
			return;
		}
		D.Z = Z;
		D.Open = Settle(C, C0, Z, bSteep, Node.Z, bLog, D.To);
		// carried on: a body that goes over an edge at a run comes down farther out, the farther the deeper it falls
		// (off a cliff, over the channel at its foot, onto the strand beyond). Every floor of the grid out there that
		// is not the map's, within the reach of a fall that deep and not behind the edge: the nearest few of each
		// piece of ground are tried (the body taken straight out at the rim's height, then down: more than it would
		// fly over, never less)
		// (a drop it is by what lies under the cell, not by where the body first comes down: over a deep edge it
		// first hangs on the lip it stepped off, a hand under the rim, and a run takes it on from there. 2026-11-30,
		// Stormcrag: the banks beside a bridge's abutment, the channel under them and the strand beyond)
		if (Node.Z - FMath::Max(FMath::Min(Z, Under), WaterZ[D.Cell]) <= StepHeight)
		{
			return;
		}
		const FIntPoint Dir = C - C0;
		const float ZC = Node.Z + Lift + HalfHeight;
		struct FFar
		{
			int32 Region = 0;
			int32 Num = 0;
			int32 Node[3];
			int32 Dist[3];
		};
		constexpr int32 MaxFar = 10, MaxReach = 28;
		FFar Far[MaxFar];
		int32 NumFar = 0;
		for (int32 dy = -MaxReach; dy <= MaxReach; ++dy)
		{
			for (int32 dx = -MaxReach; dx <= MaxReach; ++dx)
			{
				const FIntPoint QC(C.X + dx, C.Y + dy);
				const int32 Dist = dx * dx + dy * dy;
				if (Dist == 0 || Dist > MaxReach * MaxReach || dx * Dir.X + dy * Dir.Y < 0 || !InGrid(QC))
				{
					continue;
				}
				const int32 QI = CellIdx(QC);
				for (int32 k = 0; OffCell[QI] != 0 && k < Count[QI]; ++k)
				{
					const FNode& Q = Nodes[First[QI] + k];
					const float Deep = Node.Z - Q.Z;
					if (Q.Region <= 0 || Q.Region == Node.Region || IsMajor(Q.Region) || Deep <= StepHeight)
					{
						continue;
					}
					// (within a run off the edge; or within a running jump off it, onto ground to speak of)
					const float Far2 = float(Dist) * Cell * Cell;
					if (Far2 > FMath::Square(FallPace) * 2.f * Deep / FallGravity
						&& (Sizes[Q.Region] < JumpNodes || Far2 > FMath::Square(FallPace * (JumpSpeed + FMath::Sqrt(FMath::Square(JumpSpeed) + 2.f * FallGravity * Deep)) / FallGravity)))
					{
						continue;
					}
					FFar* Slot = nullptr;
					for (int32 f = 0; f < NumFar && !Slot; ++f)
					{
						Slot = Far[f].Region == Q.Region ? &Far[f] : nullptr;
					}
					if (!Slot && NumFar < MaxFar)
					{
						Slot = &Far[NumFar++];
						Slot->Region = Q.Region;
					}
					if (!Slot)
					{
						continue;
					}
					// (kept in order, nearest first)
					int32 At = FMath::Min(Slot->Num, 2);
					if (Slot->Num == 3 && Slot->Dist[2] <= Dist)
					{
						continue;
					}
					for (; At > 0 && Slot->Dist[At - 1] > Dist; --At)
					{
						Slot->Node[At] = Slot->Node[At - 1];
						Slot->Dist[At] = Slot->Dist[At - 1];
					}
					Slot->Node[At] = First[QI] + k;
					Slot->Dist[At] = Dist;
					Slot->Num = FMath::Min(Slot->Num + 1, 3);
				}
			}
		}
		for (int32 f = 0; f < NumFar; ++f)
		{
			if (D.Open == 1 && Nodes[D.To].Region == Far[f].Region)
			{
				continue;       // (it comes down there anyway)
			}
			for (int32 i = 0; i < Far[f].Num; ++i)
			{
				const FVector Q = NodePos(Far[f].Node[i]);
				if (!World->SweepSingleByChannel(Hit, FVector(P.X, P.Y, ZC), FVector(Q.X, Q.Y, ZC), FQuat::Identity, ECC_Pawn, Body, Params)
					&& !World->SweepSingleByChannel(Hit, FVector(Q.X, Q.Y, ZC), FVector(Q.X, Q.Y, Q.Z + Lift + HalfHeight + 4.f), FQuat::Identity, ECC_Pawn, Body, Params))
				{
					if (bLog)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("DEADCELL   carried on to (%.0f, %.0f, %.0f) region %d"), Q.X, Q.Y, Q.Z, Far[f].Region);
					}
					More.Add({ D.From, D.Cell, Far[f].Node[i], FMath::Max(Z, Node.Z - StepHeight), 1 });
					break;
				}
			}
		}
	};
	// the edges of the map's own ground first, then those of each piece of ground they lead onto, and so on (the
	// roofs, the tree tops and the rocks nobody comes onto are never asked about)
	int32 MaxRegion = 0;
	for (const FNode& Node : Nodes)
	{
		MaxRegion = FMath::Max(MaxRegion, Node.Region);
	}
	TArray<uint8> Want;         // per region: 1 its edges are to be probed, 2 they have been
	Want.Init(0, MaxRegion + 1);
	for (int32 R = 1; R <= MaxRegion; ++R)
	{
		Want[R] = IsMajor(R) ? 1 : 0;
	}
	TArray<FDrop> Drops, Batch;
	constexpr int32 Run = 512;
	for (bool bMore = true; bMore;)
	{
		bMore = false;
		Batch.Reset();
		for (int32 I = 0; I < Nodes.Num(); ++I)
		{
			const FNode& Node = Nodes[I];
			if (Node.Region <= 0 || !Node.bNearWall || Want[Node.Region] != 1)
			{
				continue;
			}
			const FIntPoint C = CellOf(I);
			for (int32 n = 0; n < 8; ++n)
			{
				const FIntPoint NC = C + Neighbours[n];
				if (Node.Nb[n] >= 0 || !InGrid(NC))
				{
					continue;
				}
				// (a corner cell beside a floor this one is joined to: stepped into from that one, a side of its)
				if (n >= 4 && (Node.Nb[DirIndex(Neighbours[n].X, 0)] >= 0 || Node.Nb[DirIndex(0, Neighbours[n].Y)] >= 0))
				{
					continue;
				}
				const int32 NI = CellIdx(NC);
				bool bLevel = false;
				for (int32 k = 0; k < Count[NI]; ++k)
				{
					bLevel |= FMath::Abs(Nodes[First[NI] + k].Z - Node.Z) <= StepHeight;
				}
				if (!bLevel)        // (else: a floor to walk on to, round the corner)
				{
					Batch.Add({ I, NI, INDEX_NONE, 0.f, 0 });
				}
			}
		}
		for (uint8& W : Want)
		{
			W = W == 1 ? 2 : W;
		}
		// (the world is asked on worker threads, a run of edges each, as the floors are: SampleCells)
		const int32 Chunks = (Batch.Num() + Run - 1) / Run;
		TArray<TArray<FDrop>> Carried;      // per run: where bodies come down farther out
		Carried.SetNum(Chunks);
		ParallelFor(TEXT("VLGridDrops"), Chunks, 1, [&](int32 Chunk)
		{
			FPhysicsCommand::ExecuteRead(World->GetPhysicsScene(), [&]()
			{
				const int32 End = FMath::Min((Chunk + 1) * Run, Batch.Num());
				for (int32 d = Chunk * Run; d < End; ++d)
				{
					Probe(Batch[d], Carried[Chunk]);
				}
			});
		}, CVarParallelGrid.GetValueOnGameThread() != 0 ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);
		for (const TArray<FDrop>& More : Carried)
		{
			Batch.Append(More);
		}
		for (const FDrop& D : Batch)
		{
			if (D.Open == 0)
			{
				continue;
			}
			Drops.Add(D);
			if (D.Open == 1 && Want[Nodes[D.To].Region] == 0)
			{
				Want[Nodes[D.To].Region] = 1;
				bMore = true;
			}
		}
	}
	if (OutBlind)
	{
		for (const FDrop& D : Drops)
		{
			if (D.Open == 2)
			{
				OutBlind->Add({ D.From, D.Cell, D.Z });
			}
		}
	}
	// (those that matter: from one piece of ground onto another)
	Drops.RemoveAllSwap([this](const FDrop& D) { return D.Open != 1 || Nodes[D.To].Region == Nodes[D.From].Region; }, EAllowShrinking::No);
	Drops.Sort([](const FDrop& A, const FDrop& B) { return A.From != B.From ? A.From < B.From : A.Cell < B.Cell; });
	// 2. the pieces of ground a unit of the map can come onto by drops, and whether drops lead on to the map again
	TMultiMap<int32, int32> Down;       // region -> the regions it drops into
	for (const FDrop& D : Drops)
	{
		Down.AddUnique(Nodes[D.From].Region, Nodes[D.To].Region);
	}
	TArray<int32> Entered, Stack, Found;
	TSet<int32> Known;
	for (const FDrop& D : Drops)
	{
		const int32 To = Nodes[D.To].Region;
		if (IsMajor(Nodes[D.From].Region) && !IsMajor(To) && !Known.Contains(To))
		{
			Known.Add(To);
			Entered.Add(To);
			Stack.Push(To);
		}
	}
	while (Stack.Num() > 0)
	{
		const int32 R = Stack.Pop(EAllowShrinking::No);
		Found.Reset();
		Down.MultiFind(R, Found);
		for (int32 To : Found)
		{
			if (!IsMajor(To) && !Known.Contains(To))
			{
				Known.Add(To);
				Entered.Add(To);
				Stack.Push(To);
			}
		}
	}
	if (Entered.Num() == 0)
	{
		return;
	}
	TMap<int32, int32> ZoneOf;
	for (int32 R : Entered)
	{
		ZoneOf.Add(R, Out.Num());
		Out.AddDefaulted_GetRef().Region = R;
	}
	TArray<FVector> Sum;
	Sum.Init(FVector::ZeroVector, Out.Num());
	for (int32 I = 0; I < Nodes.Num(); ++I)
	{
		if (const int32* Z = Nodes[I].Region > 0 ? ZoneOf.Find(Nodes[I].Region) : nullptr)
		{
			const FVector P = NodePos(I);
			++Out[*Z].NumNodes;
			Out[*Z].Box += P;
			Sum[*Z] += P;
		}
	}
	for (int32 Z = 0; Z < Out.Num(); ++Z)
	{
		const FVector Mid = Sum[Z] / FMath::Max(Out[Z].NumNodes, 1);
		const int32 Near = NearestNode(Mid, 400, Out[Z].Region, true);
		Out[Z].Centre = Near != INDEX_NONE ? NodePos(Near) : Mid;
		Out[Z].MinDrop = BIG_NUMBER;
	}
	for (const FDrop& D : Drops)
	{
		const int32 RF = Nodes[D.From].Region;
		if (const int32* Z = ZoneOf.Find(Nodes[D.To].Region); Z && (IsMajor(RF) || Known.Contains(RF)))
		{
			const float Fall = Nodes[D.From].Z - D.Z;
			Out[*Z].EntryFrom.Add(D.From);
			Out[*Z].EntryTo.Add(D.To);
			Out[*Z].EntryCell.Add(D.Cell);
			Out[*Z].EntryZ.Add(D.Z);
			Out[*Z].MinDrop = FMath::Min(Out[*Z].MinDrop, Fall);
			Out[*Z].MaxDrop = FMath::Max(Out[*Z].MaxDrop, Fall);
		}
	}
	// a way out: drops that end on the map, straight or through other such pieces
	bool bMore = true;
	while (bMore)
	{
		bMore = false;
		for (const FDrop& D : Drops)
		{
			const int32* Z = ZoneOf.Find(Nodes[D.From].Region);
			if (!Z || Out[*Z].bWayOut)
			{
				continue;
			}
			const int32* ZT = ZoneOf.Find(Nodes[D.To].Region);
			if (IsMajor(Nodes[D.To].Region) || (ZT && Out[*ZT].bWayOut))
			{
				Out[*Z].bWayOut = true;
				bMore = true;
			}
		}
	}
	for (const FDrop& D : Drops)
	{
		const int32* Z = ZoneOf.Find(Nodes[D.From].Region);
		const int32* ZT = ZoneOf.Find(Nodes[D.To].Region);
		if (Z && (IsMajor(Nodes[D.To].Region) || (ZT && Out[*ZT].bWayOut)))
		{
			Out[*Z].ExitFrom.Add(D.From);
			Out[*Z].ExitTo.Add(D.To);
			Out[*Z].ExitCell.Add(D.Cell);
		}
	}
	Out.Sort([](const FDeadZone& A, const FDeadZone& B) { return A.NumNodes != B.NumNodes ? A.NumNodes > B.NumNodes : A.Region < B.Region; });
}

void UVLGrid::BuildTrapWall()
{
	TrapNode.Reset();
	LedgeNode.Reset();
	TrapPost.Reset();
	WaysOut.Reset();
	UWorld* World = GetWorld();
	if (!World || !IsBuilt() || CVarTrapWall.GetValueOnGameThread() == 0)
	{
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	TArray<FDeadZone> Zones;
	TArray<FBlindDrop> Blind;
	FindDeadZones(Zones, &Blind);
	// over the rim: over a unit's head, and over a hero's jump with 70 cm to spare (3.5 m at 2.8 m, as it was 3.3; 1.9 m
	// with the heroes' 1.21 m since 2026-12-01; the jump is the rules', so a higher one is fenced as well)
	constexpr float Over = VLRules::HeroJumpZ * VLRules::HeroJumpZ / (2.f * 980.f * 1.6f) + 70.f;
	constexpr float Under = 30.f;
	const int32 N = DimX * DimY;
	TArray<FVector2f> Span;
	Span.SetNumUninitialized(N);
	TArray<uint8> Has;
	Has.Init(0, N);
	int32 Posts = 0, Lifted = 0;
	// a post in the cell stepped into, from the floor the drop lands on to over the rim stepped off
	auto Post = [&](int32 From, int32 C, float Floor)
	{
		const float Rim = Nodes[From].Z;
		// (a floor higher up in this cell, a bridge's deck over the bank: the post's top stays under it)
		float Cap = TNumericLimits<float>::Max();
		// (the map's own ground lower down in this cell, the foot of a scarp a body runs or jumps off to come down on a
		// trap farther out: the post's foot stays over the heads of those who walk there; it still stands in the
		// way of whoever steps off the rim)
		float Base = -TNumericLimits<float>::Max();
		for (int32 k = 0; k < Count[C]; ++k)
		{
			const FNode& Q = Nodes[First[C] + k];
			if (Q.Z > Rim + StepHeight)
			{
				Cap = FMath::Min(Cap, Q.Z - 50.f);
			}
			else if (Q.Z < Rim - StepHeight && IsMajor(Q.Region))
			{
				Base = FMath::Max(Base, Q.Z + UnitHeight + 40.f);
			}
		}
		const float Lo = FMath::Max(Floor - Under, Base), Hi = FMath::Min(Rim + Over, Cap);
		if (Hi <= Rim || Hi <= Lo + 30.f)
		{
			return;
		}
		Lifted += Base > Floor - Under && !Has[C] ? 1 : 0;
		if (Has[C])
		{
			Span[C] = FVector2f(FMath::Min(Span[C].X, Lo), FMath::Max(Span[C].Y, Hi));
		}
		else
		{
			Span[C] = FVector2f(Lo, Hi);
			Has[C] = 1;
			++Posts;
		}
	};
	// (where a drop off the map ends on a floor with no node near it: a crevice, a sill on a cliff's face)
	for (const FBlindDrop& B : Blind)
	{
		Post(B.From, B.Cell, B.Z);
	}
	// the traps: the zones with no way out. A ledge is one too once a post stands in every cell its ways out step
	// into, or they only lead onto such ledges: worked out again after each lot of posts, until none is added
	TMap<int32, int32> ZoneOf;
	for (int32 Z = 0; Z < Zones.Num(); ++Z)
	{
		ZoneOf.Add(Zones[Z].Region, Z);
	}
	TArray<uint8> Trap, Free;
	Trap.Init(0, Zones.Num());
	auto LeadsOut = [&](const FDeadZone& Zone, int32 i)
	{
		const int32 R = Nodes[Zone.ExitTo[i]].Region;
		const int32* T = ZoneOf.Find(R);
		return !Has[Zone.ExitCell[i]] && (IsMajor(R) || (T && Free[*T] != 0));
	};
	for (bool bMore = true; bMore;)
	{
		bMore = false;
		Free.Init(0, Zones.Num());
		for (bool bGrew = true; bGrew;)
		{
			bGrew = false;
			for (int32 Z = 0; Z < Zones.Num(); ++Z)
			{
				for (int32 i = 0; i < Zones[Z].ExitFrom.Num() && !Free[Z] && !Trap[Z]; ++i)
				{
					if (LeadsOut(Zones[Z], i))
					{
						Free[Z] = 1;
						bGrew = true;
					}
				}
			}
		}
		for (int32 Z = 0; Z < Zones.Num(); ++Z)
		{
			if (!Free[Z] && !Trap[Z])
			{
				Trap[Z] = 1;
				bMore = true;
				for (int32 i = 0; i < Zones[Z].EntryFrom.Num(); ++i)
				{
					Post(Zones[Z].EntryFrom[i], Zones[Z].EntryCell[i], Zones[Z].EntryZ[i]);
				}
			}
		}
	}
	TSet<int32> Trapped, Ledged;
	int32 Traps = 0, Ledges = 0;
	for (int32 Z = 0; Z < Zones.Num(); ++Z)
	{
		const FDeadZone& Zone = Zones[Z];
		if (Trap[Z])
		{
			++Traps;
			Trapped.Add(Zone.Region);
			continue;
		}
		// a ledge: nothing in the way; whoever lands on it is routed off it by a drop (FindGroupPaths)
		++Ledges;
		Ledged.Add(Zone.Region);
		for (int32 i = 0; i < Zone.ExitFrom.Num(); ++i)
		{
			if (LeadsOut(Zone, i))
			{
				WaysOut.Add({ Zone.ExitFrom[i], Zone.ExitTo[i], Zone.ExitCell[i] });
			}
		}
	}
	TrapNode.Init(false, Nodes.Num());
	LedgeNode.Init(false, Nodes.Num());
	for (int32 I = 0; I < Nodes.Num(); ++I)
	{
		if (Nodes[I].Region > 0 && Trapped.Contains(Nodes[I].Region))
		{
			TrapNode[I] = true;
		}
		else if (Nodes[I].Region > 0 && Ledged.Contains(Nodes[I].Region))
		{
			LedgeNode[I] = true;
		}
	}
	int32 Boxes = 0, Pieces = 0;
	if (Posts > 0)
	{
		AddWallPieces(Span, Has, Boxes, Pieces);
	}
	TrapPost = Has;
	UE_LOG(LogSovereignRealms, Log, TEXT("GRID trap wall: %d dead zone(s): %d trap(s) and %d blind drop(s) fenced at the rim (%d cell(s), %d of them over the map's own ground at a scarp's foot, %d box(es) in %d piece(s)), %d ledge(s) left open (%d drop(s) lead off them); %.0f ms (vl.TrapWall)"),
		Zones.Num(), Traps, Blind.Num(), Posts, Lifted, Boxes, Pieces, Ledges, WaysOut.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
}

bool UVLGrid::InTrap(const FVector& Feet) const
{
	const int32 Node = TrapNode.Num() > 0 ? NodeAt(Feet, 60.f) : INDEX_NONE;
	return Node != INDEX_NONE && TrapNode.IsValidIndex(Node) && TrapNode[Node] && !IsMajor(Nodes[Node].Region);
}

int32 UVLGrid::OffMap(const FVector& Feet) const
{
	const int32 Node = TrapNode.Num() > 0 ? NodeAt(Feet, 60.f) : INDEX_NONE;
	if (Node == INDEX_NONE || IsMajor(Nodes[Node].Region))
	{
		return 0;
	}
	return LedgeNode.IsValidIndex(Node) && LedgeNode[Node] ? 1 : 2;
}

bool UVLGrid::RouteOff(const FVector& Start, int32 Node, const FVector& Goal, TArray<FVector>& OutPath, FVector& OutEnd)
{
	// the nearest drop that leads off the walker's ground (what leads off it now: the grid may have been sampled again)
	const int32 Region = Nodes[Node].Region;
	int32 Best = INDEX_NONE;
	double BestD = TNumericLimits<double>::Max();
	for (int32 i = 0; i < WaysOut.Num(); ++i)
	{
		const FWayOut& W = WaysOut[i];
		if (Nodes[W.From].Region != Region || Nodes[W.To].Region <= 0 || Nodes[W.To].Region == Region)
		{
			continue;
		}
		const double D = FVector::DistSquared2D(NodePos(W.From), Start) + (IsMajor(Nodes[W.To].Region) ? 0.0 : FMath::Square(2000.0));
		if (D < BestD)
		{
			BestD = D;
			Best = i;
		}
	}
	if (Best == INDEX_NONE || RouteOffDepth >= 4)
	{
		return false;
	}
	const FVector Edge = NodePos(WaysOut[Best].From), Land = NodePos(WaysOut[Best].To);
	const FVector2D Step = CellCentre(FIntPoint(WaysOut[Best].Cell % DimX, WaysOut[Best].Cell / DimX));
	++RouteOffDepth;
	TArray<TArray<FVector>> Leg;
	TArray<FVector> Ends;
	// to the edge, over it (a point well past the edge: a corner counts as reached from 55 cm off, and the body leaves
	// the rim only once its middle is past it by its own radius), and on from where it lands
	bool bOk = FindGroupPaths({ Start }, Edge, Leg);
	if (bOk)
	{
		OutPath = Leg[0];
		OutPath.Add(Edge);
		const FVector2D Dir = (Step - FVector2D(Edge)).GetSafeNormal();
		OutPath.Add(FVector(Step.X + Dir.X * Cell * 1.5f, Step.Y + Dir.Y * Cell * 1.5f, Land.Z));
		OutPath.Add(Land);
		bOk = FindGroupPaths({ Land }, Goal, Leg, &Ends);
		OutPath.Append(Leg[0]);
		OutEnd = Ends.Num() > 0 ? Ends[0] : Goal;
	}
	--RouteOffDepth;
	return bOk;
}

void UVLGrid::LogHops(const FVector2D& Near, int32 Max) const
{
	struct FHop
	{
		int32 Low, High;
		double D;
	};
	TArray<FHop> Hops;
	for (int32 I = 0; I < Nodes.Num(); ++I)
	{
		for (int32 n = 0; n < 4; ++n)
		{
			const int32 J = Nodes[I].Nb[n];
			if ((Nodes[I].HopMask & (1 << n)) && J >= 0 && Nodes[J].Z > Nodes[I].Z)
			{
				Hops.Add({ I, J, FVector2D::DistSquared(FVector2D(NodePos(I)), Near) });
			}
		}
	}
	Hops.Sort([](const FHop& A, const FHop& B) { return A.D < B.D; });
	UE_LOG(LogSovereignRealms, Log, TEXT("HOPS: %d in the grid (vl.Hops %d, %.0f to %.0f cm); the %d nearest %.0f %.0f:"), NumHops, bHopsOn ? 1 : 0, StepHeight, HopHeight,
		FMath::Min(Max, Hops.Num()), Near.X, Near.Y);
	for (int32 i = 0; i < FMath::Min(Max, Hops.Num()); ++i)
	{
		const FVector L = NodePos(Hops[i].Low), H = NodePos(Hops[i].High);
		UE_LOG(LogSovereignRealms, Log, TEXT("HOP %.0f %.0f %.0f -> %.0f %.0f %.0f (up %.1f cm, %.1f m off; region %d, on foot %d / %d)"), L.X, L.Y, L.Z, H.X, H.Y, H.Z, H.Z - L.Z,
			FMath::Sqrt(Hops[i].D) / 100.0, Nodes[Hops[i].Low].Region, FootOf(Hops[i].Low), FootOf(Hops[i].High));
	}
}

void UVLGrid::LogCells(const FVector2D& At, int32 R) const
{
	UWorld* World = GetWorld();
	FIntPoint C0;
	if (!World || !ToCell(At, C0))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("CELLS: %.0f %.0f is off the grid"), At.X, At.Y);
		return;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLGridCells), true);
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		Params.AddIgnoredActor(*It);
	}
	auto What = [](const UPrimitiveComponent* Comp)
	{
		const AActor* Owner = Comp ? Comp->GetOwner() : nullptr;
		const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Comp);
		return FString::Printf(TEXT("%s/%s%s"), Owner ? *Owner->GetName() : TEXT("-"), SMC && SMC->GetStaticMesh() ? *SMC->GetStaticMesh()->GetName() : (Comp ? *Comp->GetName() : TEXT("-")),
			Owner && Owner->ActorHasTag(TEXT("Ground")) ? TEXT(" [Ground]") : TEXT(""));
	};
	const float Lift = StepHeight + 4.f;
	const FCollisionShape Body = FCollisionShape::MakeCapsule(UnitRadius, FMath::Max((UnitHeight - Lift) * 0.5f, UnitRadius));
	UE_LOG(LogSovereignRealms, Log, TEXT("CELLS round %.0f %.0f (cell %d %d), %d cells each way; sides +x -x +y -y"), At.X, At.Y, C0.X, C0.Y, R);
	for (int32 dy = -R; dy <= R; ++dy)
	{
		for (int32 dx = -R; dx <= R; ++dx)
		{
			const FIntPoint C(C0.X + dx, C0.Y + dy);
			if (!InGrid(C))
			{
				continue;
			}
			const FVector2D P = CellCentre(C);
			const int32 CI = CellIdx(C);
			for (int32 k = 0; k < Count[CI]; ++k)
			{
				const int32 I = First[CI] + k;
				const FNode& Node = Nodes[I];
				FString Sides;
				for (int32 n = 0; n < 4; ++n)
				{
					const int32 J = Node.Nb[n];
					Sides += J < 0 ? TEXT(" -") : FString::Printf(TEXT(" %s%+.0f"), (Node.HopMask & (1 << n)) ? TEXT("H") : TEXT(""), Nodes[J].Z - Node.Z);
				}
				FHitResult Hit;
				World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, Node.Z + 12.f), FVector(P.X, P.Y, Node.Z - 12.f), ECC_Visibility, Params);
				UE_LOG(LogSovereignRealms, Log, TEXT("CELL %.0f %.0f node z %.1f region %d%s sides%s on %s"), P.X, P.Y, Node.Z, Node.Region, Node.bNearWall ? TEXT(" wall") : TEXT(""), *Sides,
					*What(Hit.GetComponent()));
			}
			if (Count[CI] == 0)
			{
				// no floor: the first things the sampling meets, and what fills the capsule over the top one
				FString Hits;
				float Z = SampleTop, TopZ = 0.f;
				for (int32 L = 0; L < 3; ++L)
				{
					FHitResult Hit;
					if (!World->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, Z), FVector(P.X, P.Y, SampleBottom), ECC_Visibility, Params) || Hit.bStartPenetrating)
					{
						break;
					}
					TopZ = L == 0 ? float(Hit.ImpactPoint.Z) : TopZ;
					Hits += FString::Printf(TEXT(" [z %.1f nz %.2f %s]"), Hit.ImpactPoint.Z, Hit.ImpactNormal.Z, *What(Hit.GetComponent()));
					Z = float(Hit.ImpactPoint.Z) - 15.f;
				}
				TArray<FOverlapResult> Over;
				World->OverlapMultiByChannel(Over, FVector(P.X, P.Y, TopZ + Lift + Body.GetCapsuleHalfHeight()), FQuat::Identity, ECC_Pawn, Body, Params);
				FString Fill;
				for (const FOverlapResult& O : Over)
				{
					if (O.bBlockingHit)
					{
						Fill += TEXT(" ") + What(O.GetComponent());
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("CELL %.0f %.0f NO FLOOR (water %.0f): hits%s; the capsule over the top meets%s"), P.X, P.Y, WaterZ[CI] > -1e6f ? WaterZ[CI] : 0.f,
					*Hits, Fill.IsEmpty() ? TEXT(" nothing") : *Fill);
			}
		}
	}
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdGridCells(TEXT("vl.GridCells"), TEXT("vl.GridCells X Y [R]: log the path grid's cells round a point (floors, joins, hops, what they stand on; why a cell has none)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLGrid* Grid = UVLGrid::Get(World);
			if (Grid && Grid->IsBuilt() && Args.Num() >= 2)
			{
				Grid->LogCells(FVector2D(FCString::Atof(*Args[0]), FCString::Atof(*Args[1])), Args.Num() >= 3 ? FMath::Clamp(FCString::Atoi(*Args[2]), 0, 12) : 3);
			}
		}));

	FAutoConsoleCommandWithWorld CmdWadeAudit(TEXT("vl.Wade.Audit"), TEXT("vl.Wade.Audit: log the tall falls the grid fenced (vl.FallWall) and every kind of thing a unit can stand on over the water of a wet cell (decks and piers are meant; rock or ground is a fault)"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UVLGrid* Grid = UVLGrid::Get(World))
			{
				Grid->LogWaterAudit();
			}
		}));

	FAutoConsoleCommandWithWorld CmdBridges(TEXT("vl.Bridges"), TEXT("vl.Bridges: is every bridge of the level (tagged Name:Bridge) a way over in the path grid? A line each; a CUT one names the end that does not land"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UVLGrid* Grid = UVLGrid::Get(World); Grid && Grid->EnsureBuilt())
			{
				Grid->CheckBridges();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHopList(TEXT("vl.HopList"), TEXT("vl.HopList [X Y [N]]: log the path grid's hops (ledges the troops jump) nearest a point (default: the map's middle, 20 of them)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLGrid* Grid = UVLGrid::Get(World);
			if (!Grid || !Grid->IsBuilt())
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("HOPS: no path grid on this level"));
				return;
			}
			const FVector2D At = Args.Num() >= 2 ? FVector2D(FCString::Atof(*Args[0]), FCString::Atof(*Args[1])) : Grid->GetBounds().GetCenter();
			Grid->LogHops(At, Args.Num() >= 3 ? FCString::Atoi(*Args[2]) : 20);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDeadZones(TEXT("vl.DeadZones"), TEXT("vl.DeadZones [draw]: log every piece of ground off the map that a unit can still drop onto from the map and cannot walk back from (TRAP: no way out, fenced by the trap wall unless vl.TrapWall 0; LEDGE: left by another drop, which routes use); draw: mark them for 60 s"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLGrid* Grid = UVLGrid::Get(World);
			if (!Grid || !Grid->EnsureBuilt())
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("DEADZONES: no path grid on this level"));
				return;
			}
			const double T0 = FPlatformTime::Seconds();
			TArray<UVLGrid::FDeadZone> Zones;
			TArray<UVLGrid::FBlindDrop> Blind;
			if (Args.Num() >= 3 && Args[0].Equals(TEXT("at"), ESearchCase::IgnoreCase))
			{
				// (why: every edge of the nodes round that point, as the search goes over it)
				const FVector2D At(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
				const float R = Args.Num() > 3 ? FCString::Atof(*Args[3]) : 150.f;
				Grid->DebugDeadZones(FBox2D(At - FVector2D(R, R), At + FVector2D(R, R)));
				return;
			}
			Grid->FindDeadZones(Zones, &Blind);
			const bool bDraw = Args.Num() > 0 && Args[0].Equals(TEXT("draw"), ESearchCase::IgnoreCase);
			const float Area = FMath::Square(Grid->GetCellSize() / 100.f);
			const FString Level = World->GetOutermost()->GetName();
			int32 Traps = 0;
			for (const UVLGrid::FDeadZone& Z : Zones)
			{
				Traps += Z.bWayOut ? 0 : 1;
				// (the drop named: one off the map's own ground where there is one, for Tools/deadzone_audit.py --walk)
				int32 Eg = 0;
				for (int32 i = 0; i < Z.EntryFrom.Num(); ++i)
				{
					if (Grid->IsMajor(Grid->RegionOf(Z.EntryFrom[i])))
					{
						Eg = i;
						break;
					}
				}
				const FVector From = Grid->NodePos(Z.EntryFrom[Eg]), To = Grid->NodePos(Z.EntryTo[Eg]);
				FString Exit(TEXT("; no way out"));
				if (Z.bWayOut && Z.ExitFrom.Num() > 0)
				{
					const FVector A = Grid->NodePos(Z.ExitFrom[0]), B = Grid->NodePos(Z.ExitTo[0]);
					Exit = FString::Printf(TEXT("; way out by %d drop(s) e.g. (%.0f, %.0f, %.0f) -> (%.0f, %.0f, %.0f)"), Z.ExitFrom.Num(), A.X, A.Y, A.Z, B.X, B.Y, B.Z);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("DEADZONE %s region %d: %s, %d nodes (%.1f m2) at (%.0f, %.0f, %.0f), box (%.0f, %.0f)-(%.0f, %.0f) z %.0f..%.0f, %d drop(s) in of %.0f..%.0f cm e.g. (%.0f, %.0f, %.0f) -> (%.0f, %.0f, %.0f)%s"),
					*Level, Z.Region, Z.bWayOut ? TEXT("LEDGE") : TEXT("TRAP"), Z.NumNodes, Z.NumNodes * Area, Z.Centre.X, Z.Centre.Y, Z.Centre.Z,
					Z.Box.Min.X, Z.Box.Min.Y, Z.Box.Max.X, Z.Box.Max.Y, Z.Box.Min.Z, Z.Box.Max.Z, Z.EntryFrom.Num(), Z.MinDrop, Z.MaxDrop,
					From.X, From.Y, From.Z, To.X, To.Y, To.Z, *Exit);
				if (bDraw)
				{
					DrawDebugBox(World, Z.Box.GetCenter(), Z.Box.GetExtent() + FVector(30.f, 30.f, 60.f), Z.bWayOut ? FColor::Yellow : FColor::Red, false, 60.f, 0, 12.f);
				}
			}
			for (int32 i = 0; i < Blind.Num() && i < 40; ++i)
			{
				const FVector From = Grid->NodePos(Blind[i].From);
				UE_LOG(LogSovereignRealms, Log, TEXT("DEADZONE %s blind drop from (%.0f, %.0f, %.0f) onto a floor at %.0f"), *Level, From.X, From.Y, From.Z, Blind[i].Z);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("DEADZONES %s: %d zone(s), %d with no way out, %d drop(s) off the map onto floors the grid has no node for; %.0f ms"),
				*Level, Zones.Num(), Traps, Blind.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
		}));
}

void UVLGrid::DebugDeadZones(const FBox2D& Area) const
{
	const FIntPoint Lo = ToCellClamped(Area.Min), Hi = ToCellClamped(Area.Max);
	for (int32 y = Lo.Y; y <= Hi.Y; ++y)
	{
		for (int32 x = Lo.X; x <= Hi.X; ++x)
		{
			const int32 C = y * DimX + x;
			const FVector2D P = CellCentre(FIntPoint(x, y));
			FString Floors;
			for (int32 k = 0; k < Count[C]; ++k)
			{
				const FNode& Node = Nodes[First[C] + k];
				Floors += FString::Printf(TEXT(" z %.0f region %d%s%s"), Node.Z, Node.Region, IsMajor(Node.Region) ? TEXT(" map") : TEXT(""),
					TrapNode.IsValidIndex(First[C] + k) && TrapNode[First[C] + k] ? TEXT(" trap") : TEXT(""));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("DEADCELL (%.0f, %.0f):%s%s%s"), P.X, P.Y, Floors.IsEmpty() ? TEXT(" no floor") : *Floors,
				TrapPost.IsValidIndex(C) && TrapPost[C] ? TEXT(" POST") : TEXT(""), WaterZ[C] > -1e29f ? *FString::Printf(TEXT(" water %.0f"), WaterZ[C]) : TEXT(""));
		}
	}
	DebugDrops = Area;
	TArray<FDeadZone> Zones;
	FindDeadZones(Zones);
	DebugDrops = FBox2D(ForceInit);
}
