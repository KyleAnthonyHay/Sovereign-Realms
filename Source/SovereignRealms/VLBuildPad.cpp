#include "VLBuildPad.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLConstruction.h"
#include "VLForest.h"
#include "VLGrid.h"
#include "VLTrees.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"

namespace
{
	TAutoConsoleVariable<int32> CVarBuildPads(TEXT("vl.BuildPads"), 1,
		TEXT("1: a building raised in the match on uneven ground has the land under its low side raised to its floor, with an apron stepping down to the ground (UVLBuildPads). 0: it stands over the gap, as before (for buildings laid after it is set)"));

	constexpr float Repeat = 400.f;         // cm one tiling texture covers (the ground's UV0: a metre is 0.25)

	/** The map's own ground, as UVLConstruction's placement knows it: tagged Ground, or the older maps' terrain meshes.
	 *  (A pad is tagged Ground too: the caller looks through pads first.) */
	bool IsMapGround(const AActor* A)
	{
		if (!A)
		{
			return false;
		}
		if (A->ActorHasTag(TEXT("Ground")))
		{
			return true;
		}
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(A);
		const UStaticMesh* M = SMA && SMA->GetStaticMeshComponent() ? SMA->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
		const FString Name = M ? M->GetName() : FString();
		return Name.StartsWith(TEXT("SM_Terrain")) || Name.StartsWith(TEXT("SM_Flat_")) || Name.StartsWith(TEXT("SM_TownGround")) || Name.StartsWith(TEXT("SM_RealmGround"));
	}

	/** One pad's mesh as it is built: quads in world space, the ground's vertex layout (rdkit.py): UV0 the tiles (a metre
	 *  is 0.25), UV1 where a corner is on its face (metres from the face's foot), UV2 the face's width and height (metres;
	 *  1000 on a top: "not a side"), white vertices. */
	struct FPadMesh
	{
		FMeshDescription MD;
		FStaticMeshAttributes Attr;
		TVertexAttributesRef<FVector3f> Pos;
		TVertexInstanceAttributesRef<FVector3f> Normals, Tangents;
		TVertexInstanceAttributesRef<float> Signs;
		TVertexInstanceAttributesRef<FVector4f> Colors;
		TVertexInstanceAttributesRef<FVector2f> UVs;
		TPolygonGroupAttributesRef<FName> SlotNames;
		TMap<UMaterialInterface*, FPolygonGroupID> Groups;
		TArray<UMaterialInterface*> Slots;
		int32 Quads = 0;

		FPadMesh() : Attr(MD)
		{
			Attr.Register();
			Pos = Attr.GetVertexPositions();
			Normals = Attr.GetVertexInstanceNormals();
			Tangents = Attr.GetVertexInstanceTangents();
			Signs = Attr.GetVertexInstanceBinormalSigns();
			Colors = Attr.GetVertexInstanceColors();
			UVs = Attr.GetVertexInstanceUVs();
			UVs.SetNumChannels(3);
			SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
		}

		FPolygonGroupID Group(UMaterialInterface* M)
		{
			if (const FPolygonGroupID* G = Groups.Find(M))
			{
				return *G;
			}
			const FPolygonGroupID G = MD.CreatePolygonGroup();
			SlotNames[G] = FName(*FString::Printf(TEXT("pad%d"), Slots.Num()));
			Groups.Add(M, G);
			Slots.Add(M);
			return G;
		}

		void Quad(const FVector3f P[4], const FVector3f& N, const FVector3f& U, const FVector2f UV0[4], const FVector2f UV1[4], const FVector2f& UV2, UMaterialInterface* M)
		{
			// (the engine takes a triangle's normal as (P2 - P0) x (P1 - P0): the corners go round so that it comes out along N)
			static const int32 Fwd[4] = { 0, 1, 2, 3 }, Back[4] = { 0, 3, 2, 1 };
			const int32* Order = FVector3f::DotProduct(FVector3f::CrossProduct(P[2] - P[0], P[1] - P[0]), N) >= 0.f ? Fwd : Back;
			const FPolygonGroupID G = Group(M);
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
				Colors[I[k]] = FVector4f(1.f, 1.f, 1.f, 0.f);
				UVs.Set(I[k], 0, UV0[c]);
				UVs.Set(I[k], 1, UV1[c]);
				UVs.Set(I[k], 2, UV2);
			}
			const FVertexInstanceID Tri1[3] = { I[0], I[1], I[2] }, Tri2[3] = { I[0], I[2], I[3] };
			MD.CreateTriangle(G, Tri1);
			MD.CreateTriangle(G, Tri2);
			++Quads;
		}

		/** A top at Z over X0..X1, Y0..Y1. */
		void Top(float Z, float X0, float X1, float Y0, float Y1, UMaterialInterface* M)
		{
			const FVector3f P[4] = { FVector3f(X0, Y0, Z), FVector3f(X1, Y0, Z), FVector3f(X1, Y1, Z), FVector3f(X0, Y1, Z) };
			FVector2f UV0[4], UV1[4];
			for (int32 k = 0; k < 4; ++k)
			{
				UV0[k] = FVector2f(P[k].X / Repeat, P[k].Y / Repeat);
				UV1[k] = FVector2f(500.f, 500.f);
			}
			Quad(P, FVector3f(0.f, 0.f, 1.f), FVector3f(1.f, 0.f, 0.f), UV0, UV1, FVector2f(1000.f, 1000.f), M);
		}

		/** An upright face: Axis 0 looks along x (at X = At, spanning A0..A1 in y), 1 along y (at Y = At, spanning x);
		 *  Sign the way it looks; from Z0 up to Z1. */
		void Side(int32 Axis, int32 Sign, float At, float A0, float A1, float Z0, float Z1, UMaterialInterface* M)
		{
			FVector3f P[4];
			const float As[4] = { A0, A1, A1, A0 }, Zs[4] = { Z0, Z0, Z1, Z1 };
			FVector2f UV0[4], UV1[4];
			for (int32 k = 0; k < 4; ++k)
			{
				P[k] = Axis == 0 ? FVector3f(At, As[k], Zs[k]) : FVector3f(As[k], At, Zs[k]);
				UV0[k] = FVector2f(As[k] / Repeat, -Zs[k] / Repeat);
				UV1[k] = FVector2f((As[k] - A0) / 100.f, (Zs[k] - Z0) / 100.f);
			}
			FVector3f N = FVector3f::ZeroVector;
			N[Axis] = float(Sign);
			const FVector3f U = Axis == 0 ? FVector3f(0.f, 1.f, 0.f) : FVector3f(1.f, 0.f, 0.f);
			Quad(P, N, U, UV0, UV1, FVector2f((A1 - A0) / 100.f, (Z1 - Z0) / 100.f), M);
		}
	};

	/** What the trace found at a column: the map's ground (its height, the material of its face, what a side of it is
	 *  drawn in), or none. */
	struct FSample
	{
		uint8 State = 0;            // 0 nothing known (something else stands there, or no ground), 1 the ground, 2 water
		float Ground = 0.f;
		float Want = 0.f;           // the top the land is raised to, if in the apron
		bool bApron = false;
		bool bFoot = false;         // under the footprint (the apron's ring 0)
		bool bBlocked = false;      // something not the ground stands there
		bool bRaised = false;
		UMaterialInterface* TopMat = nullptr;
		UMaterialInterface* SideMat = nullptr;
		const AActor* By = nullptr;
	};

	FAutoConsoleCommandWithWorldAndArgs CmdPads(TEXT("vl.Pads"),
		TEXT("vl.Pads: the pads raised under the buildings of the match (UVLBuildPads). vl.Pads again: raise every building's pad again (after vl.BuildPads changed)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLBuildPads* Pads = UVLBuildPads::Get(World);
			if (!Pads)
			{
				return;
			}
			if (Args.Num() > 0 && Args[0].Equals(TEXT("again"), ESearchCase::IgnoreCase))
			{
				TArray<FBox2D> Changed;
				for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
				{
					if (It->ActorHasTag(TEXT("Built")))
					{
						const FBox2D B = Pads->Raise(*It);
						if (B.bIsValid)
						{
							Changed.Add(B);
						}
					}
				}
				if (UVLGrid* Grid = UVLGrid::Get(World); Grid && Grid->IsBuilt() && Changed.Num() > 0)
				{
					Grid->RebuildAreas(Changed);
				}
			}
			Pads->LogPads();
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdUneven(TEXT("vl.Build.Uneven"),
		TEXT("vl.Build.Uneven barracks|range|farm|tower|workshop X Y [R 3000] [yaw]: lay a site (yours, paid) on the most uneven ground within R of X Y that placement still takes (the pads' test: UVLBuildPads)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLConstruction* C = UVLConstruction::Get(World);
			UVLGrid* Grid = UVLGrid::Get(World);
			if (!C || !Grid || !Grid->EnsureBuilt() || Args.Num() < 3)
			{
				return;
			}
			const FString& K = Args[0];
			const EVLBuilding Kind = K.StartsWith(TEXT("barr"), ESearchCase::IgnoreCase) ? EVLBuilding::Barracks
				: K.StartsWith(TEXT("range"), ESearchCase::IgnoreCase) ? EVLBuilding::Range
				: K.StartsWith(TEXT("farm"), ESearchCase::IgnoreCase) ? EVLBuilding::Farm
				: K.StartsWith(TEXT("tower"), ESearchCase::IgnoreCase) ? EVLBuilding::Tower
				: K.StartsWith(TEXT("work"), ESearchCase::IgnoreCase) ? EVLBuilding::Workshop : EVLBuilding::None;
			const FVector2D At(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
			const float R = Args.Num() > 3 ? FCString::Atof(*Args[3]) : 3000.f;
			const float Yaw = Args.Num() > 4 ? FCString::Atof(*Args[4]) : 0.f;
			FVLPlacement Best;
			float BestSpread = 0.f;
			int32 Tried = 0, Fit = 0;
			for (float Y = At.Y - R; Y <= At.Y + R; Y += 150.f)
			{
				for (float X = At.X - R; X <= At.X + R; X += 150.f)
				{
					const int32 Node = Grid->NearestNode(FVector(X, Y, 100000.f), 3);
					if (Node == INDEX_NONE)
					{
						continue;
					}
					FVLPlacement W;
					++Tried;
					if (!C->CheckPlacement(Kind, UVLBattle::Player, FVector(X, Y, Grid->NodePos(Node).Z), Yaw, W, true))
					{
						continue;
					}
					++Fit;
					float Lo = TNumericLimits<float>::Max(), Hi = -TNumericLimits<float>::Max();
					for (int32 k = 0; k < W.Cells.Num(); ++k)
					{
						if (W.CellState.IsValidIndex(k) && W.CellState[k] == 0)
						{
							Lo = FMath::Min(Lo, W.Cells[k].Z);
							Hi = FMath::Max(Hi, W.Cells[k].Z);
						}
					}
					if (Hi - Lo > BestSpread + 1.f)
					{
						BestSpread = Hi - Lo;
						Best = W;
					}
				}
			}
			AActor* A = Best.bValid ? C->PlaceBuilding(Best, {}, nullptr, true, false) : nullptr;
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.Build.Uneven %s: %d spot(s) tried, %d fit; %s at %.0f %.0f %.0f (its footprint uneven by %.1f cm)"), *K, Tried, Fit,
				A ? *A->GetName() : TEXT("none laid"), Best.Location.X, Best.Location.Y, Best.Location.Z, BestSpread);
		}));
}

UVLBuildPads* UVLBuildPads::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLBuildPads>() : nullptr;
}

bool UVLBuildPads::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLBuildPads::Deinitialize()
{
	Pads.Reset();
	Super::Deinitialize();
}

bool UVLBuildPads::IsPad(const AActor* A)
{
	return A && A->ActorHasTag(TEXT("Pad"));
}

AActor* UVLBuildPads::PadOf(const AActor* Building) const
{
	const FPad* P = Building ? Pads.Find(Building) : nullptr;
	return P ? P->Actor.Get() : nullptr;
}

bool UVLBuildPads::ApronTop(float Top, float Outside, float& OutTop)
{
	// a column whose middle is within half a column of the footprint's box overlaps it: it is under the floor; each
	// column further out is half a slab lower
	const int32 Ring = Outside <= Cell * 0.5f + 0.5f ? 0 : FMath::CeilToInt((Outside - Cell * 0.5f - 0.5f) / Cell);
	if (Ring > ApronRings)
	{
		return false;
	}
	OutTop = Top - ApronDrop * Ring;
	return true;
}

void UVLBuildPads::OnBuildingDestroyed(AActor* Gone)
{
	const UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return;
	}
	Lower(Gone);
}

FBox2D UVLBuildPads::Lower(const AActor* Building)
{
	FPad Pad;
	if (!Building || !Pads.RemoveAndCopyValue(Building, Pad))
	{
		return FBox2D(ForceInit);
	}
	MovePlants(Pad, false);
	if (AStaticMeshActor* A = Pad.Actor.Get())
	{
		A->Destroy();
	}
	return Pad.Area;
}

int32 UVLBuildPads::MovePlants(const FPad& Pad, bool bUp) const
{
	UWorld* World = GetWorld();
	if (!World || Pad.Columns.Num() == 0 || !Pad.Area.bIsValid)
	{
		return 0;
	}
	TMap<FIntPoint, int32> At;
	At.Reserve(Pad.Columns.Num());
	for (int32 c = 0; c < Pad.Columns.Num(); ++c)
	{
		const FVector2D& P = Pad.Columns[c].At;
		At.Add(FIntPoint(FMath::FloorToInt((P.X - Pad.Phase.X) / Cell), FMath::FloorToInt((P.Y - Pad.Phase.Y) / Cell)), c);
	}
	const FBox Box(FVector(Pad.Area.Min.X, Pad.Area.Min.Y, -1.e6), FVector(Pad.Area.Max.X, Pad.Area.Max.Y, 1.e6));
	int32 Moved = 0;
	for (TActorIterator<AVLForest> It(World); It; ++It)
	{
		for (const FVLForestKind& Kind : It->Kinds)
		{
			UHierarchicalInstancedStaticMeshComponent* Comp = Kind.Component;
			if (!Comp || Kind.Part != EVLForestPart::Undergrowth)
			{
				continue;
			}
			bool bAny = false;
			for (const int32 i : Comp->GetInstancesOverlappingBox(Box, true))
			{
				FTransform T;
				if (!Comp->GetInstanceTransform(i, T, true))
				{
					continue;
				}
				FVector P = T.GetLocation();
				const int32* C = At.Find(FIntPoint(FMath::FloorToInt((P.X - Pad.Phase.X) / Cell), FMath::FloorToInt((P.Y - Pad.Phase.Y) / Cell)));
				if (!C)
				{
					continue;
				}
				const FColumn& Col = Pad.Columns[*C];
				const float From = bUp ? Col.Ground : Col.Top;
				if (FMath::Abs(P.Z - From) > 8.f)
				{
					continue;           // (a plant on some other level there: under a bridge, on a rock)
				}
				P.Z += bUp ? Col.Top - Col.Ground : Col.Ground - Col.Top;
				T.SetLocation(P);
				Comp->UpdateInstanceTransform(i, T, true, false, true);
				bAny = true;
				++Moved;
			}
			if (bAny)
			{
				Comp->MarkRenderStateDirty();
			}
		}
	}
	return Moved;
}

FBox2D UVLBuildPads::Raise(AActor* Building)
{
	FBox2D Changed = Lower(Building);
	UWorld* World = GetWorld();
	const UStaticMeshComponent* Own = Building ? Building->FindComponentByClass<UStaticMeshComponent>() : nullptr;
	if (!World || !Own || !Own->GetStaticMesh() || !Building->ActorHasTag(TEXT("Built")) || CVarBuildPads.GetValueOnGameThread() == 0)
	{
		return Changed;
	}
	const double T0 = FPlatformTime::Seconds();
	UVLGrid* Grid = UVLGrid::Get(this);
	if (Grid && !Grid->EnsureBuilt())
	{
		Grid = nullptr;             // (its water is the grid's: a level with no grid has none to keep the pad out of)
	}
	Building->OnDestroyed.AddUniqueDynamic(this, &UVLBuildPads::OnBuildingDestroyed);

	// the footprint: the mesh's own box where and as the building stands (its turn a multiple of 90)
	const FTransform BT = Own->GetComponentTransform();
	const FBox L = Own->GetStaticMesh()->GetBoundingBox();
	const FVector Sc = BT.GetScale3D().GetAbs();
	const FVector2D LC(L.GetCenter().X * Sc.X, L.GetCenter().Y * Sc.Y), LH(L.GetExtent().X * Sc.X, L.GetExtent().Y * Sc.Y);
	const float Floor = Building->GetActorLocation().Z;
	const float Yaw = FMath::DegreesToRadians(BT.Rotator().Yaw);
	const FVector2D AX(FMath::Cos(Yaw), FMath::Sin(Yaw)), AY(-FMath::Sin(Yaw), FMath::Cos(Yaw));
	const FVector2D Centre = FVector2D(BT.GetLocation()) + AX * LC.X + AY * LC.Y;
	const FVector2D RH(FMath::Abs(AX.X) * LH.X + FMath::Abs(AY.X) * LH.Y, FMath::Abs(AX.Y) * LH.X + FMath::Abs(AY.Y) * LH.Y);

	// what is looked through: everything that is not the map's own ground and comes and goes in a match (other pads,
	// buildings raised in it and their dressing, units, trees), so the pad is the same in every game that raises it
	FCollisionQueryParams Q(SCENE_QUERY_STAT(VLBuildPad), true);
	Q.bReturnFaceIndex = true;
	TSet<const AActor*> Dressing;
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		const UVLConstruction* Con = UVLConstruction::Get(this);
		TArray<AActor*> Of;
		for (const FVLBuildingState& B : Battle->GetBuildings())
		{
			if (Con && B.Actor.IsValid())
			{
				Con->GetDressing(B.Actor.Get(), Of);
				for (const AActor* D : Of)
				{
					Dressing.Add(D);
				}
			}
		}
	}
	for (TActorIterator<AVLForest> It(World); It; ++It)
	{
		Q.AddIgnoredActor(*It);
	}
	for (TActorIterator<AVLTree> It(World); It; ++It)
	{
		Q.AddIgnoredActor(*It);
	}
	for (const TPair<TWeakObjectPtr<const AActor>, FPad>& P : Pads)
	{
		if (const AStaticMeshActor* A = P.Value.Actor.Get())
		{
			Q.AddIgnoredActor(A);
		}
	}
	const float From = Floor + 400.f, To = Floor - 2000.f;
	auto Trace = [&](const FVector2D& XY, FSample& S)
	{
		for (int32 Try = 0; Try < 8; ++Try)
		{
			FHitResult H;
			if (!World->LineTraceSingleByChannel(H, FVector(XY.X, XY.Y, From), FVector(XY.X, XY.Y, To), ECC_Visibility, Q))
			{
				return;
			}
			const AActor* A = H.GetActor();
			// (by what it is, never by whether it is shown: the fog of war hides another side's buildings in one game
			// and not in the other)
			if (A && (IsPad(A) || A->ActorHasTag(TEXT("Built")) || A->IsA<APawn>() || A->ActorHasTag(TEXT("Barrier")) || A->ActorHasTag(TEXT("Water"))
				|| A->ActorHasTag(TEXT("Backdrop")) || Dressing.Contains(A)))
			{
				Q.AddIgnoredActor(A);       // (for every column after this one too)
				continue;
			}
			if (!IsMapGround(A))
			{
				S.bBlocked = A != nullptr;  // (a rock, a wall, a bridge, a prop, the map's own building: left as it is)
				return;
			}
			S.Ground = H.ImpactPoint.Z;
			S.By = A;
			if (Grid && Grid->WaterLevelAt(H.ImpactPoint) > H.ImpactPoint.Z + 5.f)
			{
				S.State = 2;
				return;
			}
			S.State = 1;
			int32 Section = 0;
			UPrimitiveComponent* Comp = H.GetComponent();
			S.TopMat = Comp ? Comp->GetMaterialFromCollisionFaceIndex(H.FaceIndex, Section) : nullptr;
			if (!S.TopMat && Comp)
			{
				S.TopMat = Comp->GetMaterial(0);
			}
			S.SideMat = S.TopMat;
			// (the older maps' block terrain: a grass top's sides are its grass_side; the new maps' one ground material
			// draws its own sides from the face's metres)
			if (const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Comp))
			{
				const int32 G = SMC->GetMaterialIndex(TEXT("grass")), GS = SMC->GetMaterialIndex(TEXT("grass_side"));
				if (G != INDEX_NONE && GS != INDEX_NONE && SMC->GetMaterial(G) == S.TopMat)
				{
					S.SideMat = SMC->GetMaterial(GS);
				}
			}
			return;
		}
	};

	// the lattice: the ground's columns lie on the chunk's own 50 cm grid
	FVector2D Phase = FVector2D::ZeroVector;
	{
		FSample Mid;
		Trace(Centre, Mid);
		if (Mid.By)
		{
			const FVector G = Mid.By->GetActorLocation();
			Phase = FVector2D(FMath::Fmod(FMath::Fmod(G.X, Cell) + Cell, Cell), FMath::Fmod(FMath::Fmod(G.Y, Cell) + Cell, Cell));
		}
	}
	const float Reach = (ApronRings + 2) * Cell;
	const int32 I0 = FMath::FloorToInt((Centre.X - RH.X - Reach - Phase.X) / Cell), I1 = FMath::FloorToInt((Centre.X + RH.X + Reach - Phase.X) / Cell);
	const int32 J0 = FMath::FloorToInt((Centre.Y - RH.Y - Reach - Phase.Y) / Cell), J1 = FMath::FloorToInt((Centre.Y + RH.Y + Reach - Phase.Y) / Cell);
	const int32 NX = I1 - I0 + 1, NY = J1 - J0 + 1;
	if (NX <= 0 || NY <= 0 || NX * NY > 40000)
	{
		return Changed;
	}
	TArray<FSample> S;
	S.SetNum(NX * NY);
	auto Mid = [&](int32 i, int32 j) { return FVector2D(Phase.X + (I0 + i + 0.5f) * Cell, Phase.Y + (J0 + j + 0.5f) * Cell); };
	int32 Raised = 0;
	float MaxFill = 0.f;
	FVector Deepest = FVector::ZeroVector;
	for (int32 j = 0; j < NY; ++j)
	{
		for (int32 i = 0; i < NX; ++i)
		{
			FSample& C = S[j * NX + i];
			const FVector2D P = Mid(i, j);
			const FVector2D D = P - Centre;
			const float Outside = FMath::Max(0.f, FMath::Max(FMath::Abs(FVector2D::DotProduct(D, AX)) - LH.X, FMath::Abs(FVector2D::DotProduct(D, AY)) - LH.Y));
			C.bApron = ApronTop(Floor, Outside, C.Want);
			if (Outside > (ApronRings + 1) * Cell + Cell * 0.5f)
			{
				continue;           // (not in the apron, nor beside it)
			}
			Trace(P, C);
			C.bFoot = Outside <= Cell * 0.5f + 0.5f;
		}
	}
	// the map's own small things standing round it (barrels, hay, crates, signposts, rocks), with collision or not: the
	// columns they stand on are kept as they are, so the apron goes round them, never over them (the level's actors
	// are the same in every game; what comes and goes in a match is looked through, as by the traces)
	{
		const FBox2D Area(FVector2D(Phase.X + I0 * Cell, Phase.Y + J0 * Cell), FVector2D(Phase.X + (I1 + 1) * Cell, Phase.Y + (J1 + 1) * Cell));
		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			const AStaticMeshActor* A = *It;
			const UStaticMeshComponent* SC = A->GetStaticMeshComponent();
			// (the level's are static; what moves is the match's: a placement's ghost, rising walls, raised props)
			if (!SC || !SC->GetStaticMesh() || SC->Mobility == EComponentMobility::Movable || A == Building || IsMapGround(A) || A->ActorHasTag(TEXT("Built")) || Dressing.Contains(A) || A->IsHidden()
				|| A->ActorHasTag(TEXT("Water")) || A->ActorHasTag(TEXT("Backdrop")) || A->ActorHasTag(TEXT("Barrier")))
			{
				continue;
			}
			const FBox B = SC->Bounds.GetBox();
			const FBox2D B2(FVector2D(B.Min), FVector2D(B.Max));
			if (!B2.Intersect(Area) || B.GetExtent().X > 400.f || B.GetExtent().Y > 400.f || B.Min.Z > Floor + 20.f || B.Max.Z < Floor - MaxApronFill - 60.f)
			{
				continue;           // (not here; a cliff's facing or a whole town's mesh; up in the air; down a slope below)
			}
			const int32 Ia = FMath::Max(0, FMath::FloorToInt((B.Min.X - Phase.X) / Cell) - I0), Ib = FMath::Min(NX - 1, FMath::FloorToInt((B.Max.X - Phase.X) / Cell) - I0);
			const int32 Ja = FMath::Max(0, FMath::FloorToInt((B.Min.Y - Phase.Y) / Cell) - J0), Jb = FMath::Min(NY - 1, FMath::FloorToInt((B.Max.Y - Phase.Y) / Cell) - J0);
			for (int32 j = Ja; j <= Jb; ++j)
			{
				for (int32 i = Ia; i <= Ib; ++i)
				{
					S[j * NX + i].bBlocked = true;
				}
			}
		}
	}
	for (int32 j = 0; j < NY; ++j)
	{
		for (int32 i = 0; i < NX; ++i)
		{
			FSample& C = S[j * NX + i];
			const FVector2D P = Mid(i, j);
			// (under the footprint every lower column comes up. Round it only where the ground is near: where it falls
			// away by more than MaxApronFill the ground's own step is left as it is, not walled up; and not against
			// anything standing on the ground (a map's rock, barrel, hay, wall), which it would bury)
			bool bClear = C.bFoot;
			if (!bClear)
			{
				bClear = C.Want - C.Ground <= MaxApronFill;
				for (int32 dj = -1; dj <= 1 && bClear; ++dj)
				{
					for (int32 di = -1; di <= 1 && bClear; ++di)
					{
						const int32 ni = i + di, nj = j + dj;
						bClear = !(ni >= 0 && nj >= 0 && ni < NX && nj < NY && S[nj * NX + ni].bBlocked);
					}
				}
			}
			if (C.bApron && C.State == 1 && C.Want > C.Ground + 1.f && bClear)
			{
				C.bRaised = true;
				++Raised;
				if (C.Want - C.Ground > MaxFill)
				{
					MaxFill = C.Want - C.Ground;
					Deepest = FVector(P.X, P.Y, C.Ground);
				}
			}
		}
	}
	if (Raised == 0)
	{
		UE_LOG(LogSovereignRealms, Verbose, TEXT("PAD %s: level ground, nothing raised (%.1f ms)"), *Building->GetName(), (FPlatformTime::Seconds() - T0) * 1000.0);
		return Changed;
	}

	// the mesh: the raised columns' tops (a row's run of one height and material as one quad) and their sides wherever
	// what stands beside them is lower, down to that (or to the column's own ground) and 2 cm into it
	FPadMesh M;
	FPad Pad;
	Pad.Phase = Phase;
	for (int32 j = 0; j < NY; ++j)
	{
		int32 Run = -1;
		for (int32 i = 0; i <= NX; ++i)
		{
			const FSample* C = i < NX ? &S[j * NX + i] : nullptr;
			const FSample* R = Run >= 0 ? &S[j * NX + Run] : nullptr;
			const bool bSame = C && R && C->bRaised && C->Want == R->Want && C->TopMat == R->TopMat;
			if (R && !bSame)
			{
				const FVector2D A = Mid(Run, j), B = Mid(i - 1, j);
				M.Top(R->Want, A.X - Cell * 0.5f, B.X + Cell * 0.5f, A.Y - Cell * 0.5f, A.Y + Cell * 0.5f, R->TopMat);
				Run = -1;
			}
			if (C && C->bRaised && Run < 0)
			{
				Run = i;
			}
		}
	}
	const int32 Di[4] = { 1, -1, 0, 0 }, Dj[4] = { 0, 0, 1, -1 };
	for (int32 j = 0; j < NY; ++j)
	{
		for (int32 i = 0; i < NX; ++i)
		{
			const FSample& C = S[j * NX + i];
			if (!C.bRaised)
			{
				continue;
			}
			const FVector2D P = Mid(i, j);
			FColumn& Col = Pad.Columns.AddDefaulted_GetRef();
			Col.At = P;
			Col.Top = C.Want;
			Col.Ground = C.Ground;
			Pad.Area += FBox2D(P - FVector2D(Cell * 0.5f, Cell * 0.5f), P + FVector2D(Cell * 0.5f, Cell * 0.5f));
			for (int32 n = 0; n < 4; ++n)
			{
				const int32 ni = i + Di[n], nj = j + Dj[n];
				float Beside = C.Ground;
				if (ni >= 0 && nj >= 0 && ni < NX && nj < NY)
				{
					const FSample& O = S[nj * NX + ni];
					if (O.bRaised)
					{
						Beside = O.Want;
					}
					else if (O.State != 0)
					{
						Beside = FMath::Max(O.Ground, C.Ground);
					}
				}
				const float Bottom = Beside - 2.f;
				if (Bottom >= C.Want - 0.5f)
				{
					continue;
				}
				if (n < 2)
				{
					M.Side(0, Di[n], P.X + Di[n] * Cell * 0.5f, P.Y - Cell * 0.5f, P.Y + Cell * 0.5f, Bottom, C.Want, C.SideMat ? C.SideMat : C.TopMat);
				}
				else
				{
					M.Side(1, Dj[n], P.Y + Dj[n] * Cell * 0.5f, P.X - Cell * 0.5f, P.X + Cell * 0.5f, Bottom, C.Want, C.SideMat ? C.SideMat : C.TopMat);
				}
			}
		}
	}

	// built here and now as a static mesh, its collision its own faces (as the shore's tiles: VLShore.cpp)
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags = RF_Transient;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Spawn.bDeferConstruction = true;
	AStaticMeshActor* A = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform::Identity, Spawn);
	if (!A)
	{
		return Changed;
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(A, NAME_None, RF_Transient);
	Mesh->bAllowCPUAccess = true;
	for (int32 k = 0; k < M.Slots.Num(); ++k)
	{
		FStaticMaterial& Mat = Mesh->GetStaticMaterials().Add_GetRef(FStaticMaterial(M.Slots[k], M.SlotNames[FPolygonGroupID(k)]));
		Mat.UVChannelData = FMeshUVChannelInfo(1.f);       // (a cooked game cannot work it out: the engine's default for a mesh built at runtime)
	}
	UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
	BuildParams.bFastBuild = true;
	BuildParams.bAllowCpuAccess = true;
	BuildParams.bBuildSimpleCollision = false;
	BuildParams.bCommitMeshDescription = false;
	if (!Mesh->BuildFromMeshDescriptions({ &M.MD }, BuildParams))
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("PAD %s: its mesh could not be built (%d quads)"), *Building->GetName(), M.Quads);
		A->Destroy();
		return Changed;
	}
	if (UBodySetup* Body = Mesh->GetBodySetup())
	{
		Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
	}
	A->Tags.Add(TEXT("Ground"));
	A->Tags.Add(TEXT("Pad"));
	UStaticMeshComponent* Comp = A->GetStaticMeshComponent();
	Comp->SetMobility(EComponentMobility::Static);
	Comp->SetStaticMesh(Mesh);
	Comp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Comp->SetCanEverAffectNavigation(false);
	A->FinishSpawning(FTransform::Identity);
#if WITH_EDITOR
	A->SetActorLabel(FString::Printf(TEXT("Pad_%s"), *Building->GetName()));
#endif
	Pad.Actor = A;
	const int32 Plants = MovePlants(Pad, true);
	Changed += Pad.Area;
	UE_LOG(LogSovereignRealms, Log, TEXT("PAD %s at %.0f %.0f %.0f: %d column(s) raised (up to %.1f cm, at %.0f %.0f %.0f), %d quads, %d material(s), %d plant(s) lifted, %d traced, %.1f ms"),
		*Building->GetName(), Centre.X, Centre.Y, Floor, Raised, MaxFill, Deepest.X, Deepest.Y, Deepest.Z, M.Quads, M.Slots.Num(), Plants, NX * NY, (FPlatformTime::Seconds() - T0) * 1000.0);
	Pads.Add(Building, MoveTemp(Pad));
	return Changed;
}

void UVLBuildPads::LogPads() const
{
	int32 N = 0, Columns = 0;
	for (const TPair<TWeakObjectPtr<const AActor>, FPad>& P : Pads)
	{
		const AActor* B = P.Key.Get();
		float Fill = 0.f;
		for (const FColumn& C : P.Value.Columns)
		{
			Fill = FMath::Max(Fill, C.Top - C.Ground);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("  pad of %s: %d column(s), up to %.1f cm%s"), B ? *B->GetName() : TEXT("(gone)"), P.Value.Columns.Num(), Fill, P.Value.Actor.IsValid() ? TEXT("") : TEXT(" (its actor is gone)"));
		++N;
		Columns += P.Value.Columns.Num();
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("vl.Pads: %d pad(s), %d column(s) raised (vl.BuildPads %d)"), N, Columns, CVarBuildPads.GetValueOnGameThread());
}
