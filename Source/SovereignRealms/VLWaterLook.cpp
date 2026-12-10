#include "VLWaterLook.h"

#include "SovereignRealms.h"
#include "VLGrid.h"
#include "VLMaps.h"
#include "VLTroopShip.h"

#include "Async/ParallelFor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"
#include "TimerManager.h"

namespace
{
	constexpr float Margin = 8000.f;        // the shore is measured this far beyond the ground's bounds

	TAutoConsoleVariable<int32> CVarWaterDepth(TEXT("vl.Water.Depth"), 1,
		TEXT("1: the water's material draws depth from the distance to the shore (shallows, deep water, foam). 0: the flat water of before"));

	FAutoConsoleVariableSink WaterSink(FConsoleCommandDelegate::CreateLambda([]()
	{
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (UVLWaterLook* Look = Context.World() ? Context.World()->GetSubsystem<UVLWaterLook>() : nullptr)
				{
					Look->SetOn(CVarWaterDepth.GetValueOnGameThread() != 0);
				}
			}
		}
	}));

	FAutoConsoleCommandWithWorldAndArgs CmdWater(TEXT("vl.Water"), TEXT("vl.Water [rebuild | river | X Y]: log the water's measured shore (rebuild: measure it again; river: a point of a river and the way it runs; X Y: the distance to the shore there, cm)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLWaterLook* Look = UVLWaterLook::Get(World);
			if (!Look)
			{
				return;
			}
			if (Args.Num() > 0 && Args[0].ToLower() == TEXT("rebuild"))
			{
				Look->Build();
			}
			if (Args.Num() == 1 && Args[0].ToLower() == TEXT("river"))
			{
				FVector2D At;
				if (Look->RiverPoint(At))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("water: river at %.0f %.0f, running %s"), At.X, At.Y, *Look->FlowAt(At).ToString());
				}
				else
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("water: no river in this level"));
				}
			}
			if (Args.Num() >= 2)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("water: %.0f cm from the shore at %s %s, level %.0f"), Look->ShoreDistance(FVector2D(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]))), *Args[0], *Args[1],
					UVLGrid::Get(World) ? UVLGrid::Get(World)->WaterLevelAt(FVector(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), 0.f)) : 0.f);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("water: %s"), *Look->Describe());
		}));
	// (2026-12-10, the demo's look: Docs/UE59/WATER_GEN2.md) a value tried on the running game's water before it is written
	// into Tools/ue59/water2_materials.py
	FAutoConsoleCommandWithWorldAndArgs CmdWater2Set(TEXT("vl.Water2.Set"), TEXT("vl.Water2.Set <Parameter> <value> | <r> <g> <b> [a]: a scalar or colour parameter of the level's water material instances (M_W2_Water's), until the map is left"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLWaterLook* Look = UVLWaterLook::Get(World);
			if (!Look || Args.Num() < 2)
			{
				return;
			}
			TArray<float> Values;
			for (int32 i = 1; i < Args.Num(); ++i)
			{
				Values.Add(FCString::Atof(*Args[i]));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("water: %s set on %d instance(s)"), *Args[0], Look->SetParam(FName(*Args[0]), Values));
		}));
}

UVLWaterLook* UVLWaterLook::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLWaterLook>() : nullptr;
}

bool UVLWaterLook::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLWaterLook::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FTimerHandle Handle;
	InWorld.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(this, &UVLWaterLook::Build), 0.2f, false);
}

FString UVLWaterLook::Describe() const
{
	return DimX > 0 ? FString::Printf(TEXT("%d sheet(s), shore measured on %d x %d cells of %.2f m (%d of water, %d of them a river's) in %.0f ms, %d material instance(s) (%d of the Water System's bodies), depth %s"), Sheets, DimX, DimY, CellSize / 100.f, WaterCells, RiverCells,
		BuildMs, Instances.Num(), Bodies, CVarWaterDepth.GetValueOnGameThread() != 0 ? TEXT("on") : TEXT("off")) : FString(TEXT("no water measured in this level"));
}

void UVLWaterLook::SetSimPatch(int32 Place, UTexture* Normals, const FLinearColor& Rect, float Strength, int32 Kind)
{
	// (Kind 0: a target of surface normals, Niagara Fluids' patch; 1: a FluidNinja simulation's velocity + density target,
	// UVLNinja's water: M_W2_Water's SimKind)
	const FName Tex = Place == 0 ? TEXT("SimTex0") : TEXT("SimTex1"), Where = Place == 0 ? TEXT("SimRect0") : TEXT("SimRect1"), On = Place == 0 ? TEXT("SimOn0") : TEXT("SimOn1");
	const FName KindName = Place == 0 ? TEXT("SimKind0") : TEXT("SimKind1");
	for (UMaterialInstanceDynamic* MID : Instances)
	{
		if (MID)
		{
			if (Normals)
			{
				MID->SetTextureParameterValue(Tex, Normals);
				MID->SetVectorParameterValue(Where, Rect);
				MID->SetScalarParameterValue(KindName, float(Kind));
			}
			MID->SetScalarParameterValue(On, Normals ? Strength : 0.f);
		}
	}
}

int32 UVLWaterLook::SetParam(FName Name, const TArray<float>& Values)
{
	int32 Set = 0;
	for (UMaterialInstanceDynamic* MID : Instances)
	{
		if (MID && Values.Num() > 0)
		{
			if (Values.Num() >= 3)
			{
				MID->SetVectorParameterValue(Name, FLinearColor(Values[0], Values[1], Values[2], Values.Num() > 3 ? Values[3] : 1.f));
			}
			else
			{
				MID->SetScalarParameterValue(Name, Values[0]);
			}
			++Set;
		}
	}
	return Set;
}

FVector2D UVLWaterLook::FlowAt(const FVector2D& P) const
{
	if (DimX <= 0 || Kinds.Num() != DimX * DimY)
	{
		return FVector2D::ZeroVector;
	}
	const int32 X = FMath::Clamp(FMath::FloorToInt((P.X - Origin.X) / CellSize), 0, DimX - 1), Y = FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y) / CellSize), 0, DimY - 1);
	const FColor K = Kinds[Y * DimX + X];
	return FVector2D((K.R - 127.5) / 127.5, (K.G - 127.5) / 127.5);
}

bool UVLWaterLook::RiverPoint(FVector2D& Out) const
{
	// the middle one of the river's cells (in the order they lie): a point of it well inside the level
	int32 Left = RiverCells / 2;
	for (int32 i = 0; i < Kinds.Num() && RiverCells > 0; ++i)
	{
		if (Kinds[i].A && Left-- <= 0)
		{
			Out = Origin + FVector2D((i % DimX) + 0.5f, (i / DimX) + 0.5f) * CellSize;
			return true;
		}
	}
	return false;
}

float UVLWaterLook::ShoreDistance(const FVector2D& P) const
{
	if (DimX <= 0)
	{
		return -1.f;
	}
	const int32 X = FMath::Clamp(FMath::FloorToInt((P.X - Origin.X) / CellSize), 0, DimX - 1), Y = FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y) / CellSize), 0, DimY - 1);
	return Shore[Y * DimX + X] / 255.f * ShoreRange;
}

void UVLWaterLook::SetOn(bool bOn)
{
	bOn = bOn && !VLMaps::AsBuilt(GetWorld());        // (a level kept as built, FVLMap::bAsBuilt: the island town's flat water)
	for (UMaterialInstanceDynamic* MID : Instances)
	{
		if (MID)
		{
			MID->SetScalarParameterValue(TEXT("ShoreOn"), bOn && ShoreTex ? 1.f : 0.f);
			MID->SetScalarParameterValue(TEXT("DepthOn"), bOn ? 1.f : 0.f);
		}
	}
}

void UVLWaterLook::Build()
{
	UWorld* World = GetWorld();
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!World)
	{
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	TArray<UStaticMeshComponent*> Comps;
	FBox Wet(ForceInit);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLWaterLook), true);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(*It);
		if (SMA && SMA->ActorHasTag(TEXT("Water")) && SMA->GetStaticMeshComponent())
		{
			Comps.Add(SMA->GetStaticMeshComponent());
			Wet += SMA->GetStaticMeshComponent()->Bounds.GetBox();
		}
		if (It->IsA<APawn>() || It->IsA<AVLTroopShip>() || UVLGrid::IsUnseen(*It) || It->ActorHasTag(TEXT("Moored")))
		{
			Params.AddIgnoredActor(*It);
		}
	}
	Sheets = Comps.Num();
	if (Sheets == 0 || !Grid || !Grid->EnsureBuilt())
	{
		return;
	}
	// the ground's bounds and a margin, no further than the water goes
	const FBox2D Ground = Grid->GetBounds().ExpandBy(Margin);
	const FBox2D Area(FVector2D(FMath::Max(Ground.Min.X, Wet.Min.X), FMath::Max(Ground.Min.Y, Wet.Min.Y)), FVector2D(FMath::Min(Ground.Max.X, Wet.Max.X), FMath::Min(Ground.Max.Y, Wet.Max.Y)));
	if (Area.GetSize().X < CellSize * 4.f || Area.GetSize().Y < CellSize * 4.f)
	{
		return;
	}
	Origin = Area.Min;
	DimX = FMath::Min(FMath::CeilToInt(Area.GetSize().X / CellSize), 2048);
	DimY = FMath::Min(FMath::CeilToInt(Area.GetSize().Y / CellSize), 2048);
	const FBox2D Inside = Grid->GetBounds();
	TArray<uint8> IsWater;
	IsWater.Init(0, DimX * DimY);
	TArray<float> Level;        // the water's surface in each cell (what kind of water it is: below)
	Level.Init(0.f, DimX * DimY);
	const FCollisionQueryParams SheetParams(SCENE_QUERY_STAT(VLWaterSheet), true);
	ParallelFor(DimY, [&](int32 y)
	{
		for (int32 x = 0; x < DimX; ++x)
		{
			const FVector2D P = Origin + FVector2D(x + 0.5f, y + 0.5f) * CellSize;
			// the water's surface there: the path grid knows it over the ground; beyond, the sheets are asked
			float Z = -BIG_NUMBER;
			if (Inside.IsInside(P))
			{
				Z = Grid->WaterLevelAt(FVector(P.X, P.Y, 0.f));
			}
			else
			{
				FHitResult Hit;
				for (UStaticMeshComponent* Sheet : Comps)
				{
					const FBox Box = Sheet->Bounds.GetBox();
					if (Box.IsInsideXY(FVector(P.X, P.Y, 0.f)) && Sheet->LineTraceComponent(Hit, FVector(P.X, P.Y, Box.Max.Z + 50.f), FVector(P.X, P.Y, Box.Min.Z - 50.f), SheetParams))
					{
						Z = FMath::Max(Z, float(Hit.ImpactPoint.Z));
					}
				}
			}
			// water where nothing stands in it or over it (from above: a start inside a cliff would meet nothing)
			Level[y * DimX + x] = Z;
			IsWater[y * DimX + x] = Z > -BIG_NUMBER * 0.5f && !World->LineTraceTestByChannel(FVector(P.X, P.Y, Z + 3000.f), FVector(P.X, P.Y, Z - 30.f), ECC_Visibility, Params) ? 1 : 0;
		}
	});
	// each water cell's distance to the nearest cell that is not water: two sweeps (3-4 chamfer), in cells
	TArray<float> D;
	D.Init(0.f, DimX * DimY);
	const float Far = ShoreRange / CellSize + 2.f;
	WaterCells = 0;
	for (int32 i = 0; i < D.Num(); ++i)
	{
		D[i] = IsWater[i] ? Far : 0.f;
		WaterCells += IsWater[i];
	}
	auto Relax = [&](int32 x, int32 y, int32 dx, int32 dy, float Cost)
	{
		const int32 nx = x + dx, ny = y + dy;
		if (nx >= 0 && ny >= 0 && nx < DimX && ny < DimY)
		{
			D[y * DimX + x] = FMath::Min(D[y * DimX + x], D[ny * DimX + nx] + Cost);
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
	Shore.SetNumUninitialized(DimX * DimY);
	for (int32 i = 0; i < D.Num(); ++i)
	{
		// (a water cell's own middle is half a cell from the shore's line)
		Shore[i] = uint8(FMath::Clamp(FMath::RoundToInt(FMath::Max(D[i] - 0.5f, 0.f) * CellSize / ShoreRange * 255.f), 0, 255));
	}
	// ---- what kind of water each cell is (2026-12-03: the water moves by its kind, M_VoxWater): OPEN water is 10 m and
	// more from any shore (the sea, a lake's middle); a RIVER is water further than 12 to 22 m by water from any open
	// water (or a stretch with none at all), and it runs to the lowest open water it joins (else to its own lowest end).
	Kinds.Init(FColor(128, 128, 255, 0), DimX * DimY);
	{
		const int32 N = DimX * DimY;
		const float OpenCells = 1000.f / CellSize;
		TArray<int32> Comp, Queue, GAny, GSeed;
		Comp.Init(-1, N);
		GAny.Init(MAX_int32, N);
		GSeed.Init(MAX_int32, N);
		TArray<uint8> SeaComp;          // per stretch of joined water: 1 the sea (it reaches the measured area's edge, or is big)
		const int32 DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
		auto Flood = [&](TArray<int32>& G, TArray<int32>& Q)
		{
			for (int32 Head = 0; Head < Q.Num(); ++Head)
			{
				const int32 I = Q[Head], X = I % DimX, Y = I / DimX;
				for (int32 k = 0; k < 4; ++k)
				{
					const int32 NX = X + DX[k], NY = Y + DY[k], J = NY * DimX + NX;
					if (NX >= 0 && NY >= 0 && NX < DimX && NY < DimY && IsWater[J] && G[J] > G[I] + 1)
					{
						G[J] = G[I] + 1;
						Q.Add(J);
					}
				}
			}
		};
		TArray<int32> AnyQ, SeedQ, Cells;
		for (int32 Start = 0; Start < N; ++Start)
		{
			if (!IsWater[Start] || Comp[Start] >= 0)
			{
				continue;
			}
			// one stretch of joined water: its cells, its open cells and the lowest of them
			const int32 Id = SeaComp.Num();
			Cells.Reset();
			Cells.Add(Start);
			Comp[Start] = Id;
			bool bEdge = false;
			int32 OpenCount = 0, LowCell = Start;
			float LowOpen = BIG_NUMBER;
			for (int32 Head = 0; Head < Cells.Num(); ++Head)
			{
				const int32 I = Cells[Head], X = I % DimX, Y = I / DimX;
				bEdge |= X == 0 || Y == 0 || X == DimX - 1 || Y == DimY - 1;
				if (D[I] >= OpenCells)
				{
					++OpenCount;
					LowOpen = FMath::Min(LowOpen, Level[I]);
				}
				if (Level[I] < Level[LowCell])
				{
					LowCell = I;
				}
				for (int32 k = 0; k < 4; ++k)
				{
					const int32 NX = X + DX[k], NY = Y + DY[k], J = NY * DimX + NX;
					if (NX >= 0 && NY >= 0 && NX < DimX && NY < DimY && IsWater[J] && Comp[J] < 0)
					{
						Comp[J] = Id;
						Cells.Add(J);
					}
				}
			}
			SeaComp.Add(bEdge || OpenCount * FMath::Square(CellSize / 100.f) > 30000.f ? 1 : 0);
			for (const int32 I : Cells)
			{
				if (D[I] >= OpenCells)
				{
					GAny[I] = 0;
					AnyQ.Add(I);
					if (Level[I] <= LowOpen + 30.f)
					{
						GSeed[I] = 0;
						SeedQ.Add(I);
					}
				}
			}
			if (OpenCount == 0)
			{
				GSeed[LowCell] = 0;         // (a river with no open water: it runs to its lowest end)
				SeedQ.Add(LowCell);
			}
		}
		Flood(GAny, AnyQ);
		Flood(GSeed, SeedQ);
		// each cell's current: down the way to the seed, as strong as it is a river
		TArray<FVector2f> Flow;
		Flow.Init(FVector2f::ZeroVector, N);
		ParallelFor(DimY, [&](int32 y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				const int32 I = y * DimX + x;
				if (!IsWater[I] || GSeed[I] == MAX_int32)
				{
					continue;
				}
				const float River = GAny[I] == MAX_int32 ? 1.f : FMath::SmoothStep(10.f, 18.f, float(GAny[I]));
				if (River <= 0.f)
				{
					continue;
				}
				auto At = [&](int32 X, int32 Y)
				{
					const int32 J = Y * DimX + X;
					return X >= 0 && Y >= 0 && X < DimX && Y < DimY && IsWater[J] && GSeed[J] != MAX_int32 ? float(GSeed[J]) : float(GSeed[I]);
				};
				// (a wide stencil: the way by water goes in steps of whole cells)
				FVector2f Grad(At(x + 1, y) - At(x - 1, y) + 0.5f * (At(x + 2, y) - At(x - 2, y)), At(x, y + 1) - At(x, y - 1) + 0.5f * (At(x, y + 2) - At(x, y - 2)));
				Flow[I] = -Grad.GetSafeNormal() * River;
			}
		});
		RiverCells = 0;
		ParallelFor(DimY, [&](int32 y)
		{
			for (int32 x = 0; x < DimX; ++x)
			{
				const int32 I = y * DimX + x;
				if (!IsWater[I])
				{
					continue;
				}
				// evened out over 5 x 5 cells of water
				FVector2f Sum = FVector2f::ZeroVector;
				int32 Count = 0;
				for (int32 dy = -2; dy <= 2; ++dy)
				{
					for (int32 dx = -2; dx <= 2; ++dx)
					{
						const int32 X = x + dx, Y = y + dy;
						if (X >= 0 && Y >= 0 && X < DimX && Y < DimY && IsWater[Y * DimX + X])
						{
							Sum += Flow[Y * DimX + X];
							++Count;
						}
					}
				}
				const FVector2f F = Sum / float(FMath::Max(Count, 1));
				const float River = FMath::Min(F.Size(), 1.f);
				const float Open = FMath::Lerp(SeaComp[Comp[I]] ? 1.f : 0.4f, 0.15f, River);
				Kinds[I] = FColor(uint8(FMath::Clamp(FMath::RoundToInt(127.5f + 127.5f * F.X), 0, 255)), uint8(FMath::Clamp(FMath::RoundToInt(127.5f + 127.5f * F.Y), 0, 255)),
					uint8(FMath::RoundToInt(Open * 255.f)), River > 0.5f ? 1 : 0);
			}
		});
		for (const FColor& K : Kinds)
		{
			RiverCells += K.A;
		}
	}
	// the texture: the distance in its alpha (which is never taken for sRGB); its colour: the kind of water (red and
	// green the current, 0.5 still; blue how open it is)
	ShoreTex = UTexture2D::CreateTransient(DimX, DimY, PF_B8G8R8A8, TEXT("VLShoreDistance"));
	if (!ShoreTex || !ShoreTex->GetPlatformData() || ShoreTex->GetPlatformData()->Mips.Num() == 0)
	{
		ShoreTex = nullptr;
		return;
	}
	ShoreTex->SRGB = false;
	ShoreTex->Filter = TF_Bilinear;
	ShoreTex->AddressX = TA_Clamp;
	ShoreTex->AddressY = TA_Clamp;
	ShoreTex->NeverStream = true;
	{
		FTexture2DMipMap& Mip = ShoreTex->GetPlatformData()->Mips[0];
		uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (int32 i = 0; i < Shore.Num(); ++i)
		{
			Data[i * 4 + 0] = Kinds[i].B;
			Data[i * 4 + 1] = Kinds[i].G;
			Data[i * 4 + 2] = Kinds[i].R;
			Data[i * 4 + 3] = Shore[i];
		}
		Mip.BulkData.Unlock();
	}
	ShoreTex->UpdateResource();
	// every water sheet's materials: one instance for each material they use
	Instances.Reset();
	TMap<UMaterialInterface*, UMaterialInstanceDynamic*> ByParent;
	const FLinearColor Rect(Origin.X, Origin.Y, 1.f / (DimX * CellSize), 1.f / (DimY * CellSize));
	for (UStaticMeshComponent* Comp : Comps)
	{
		for (int32 i = 0; i < Comp->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Mat = Comp->GetMaterial(i);
			if (UMaterialInstanceDynamic* Old = Cast<UMaterialInstanceDynamic>(Mat))
			{
				Mat = Old->Parent;      // (built again: from the sheet's own material)
			}
			if (!Mat)
			{
				continue;
			}
			UMaterialInstanceDynamic*& MID = ByParent.FindOrAdd(Mat);
			if (!MID)
			{
				MID = UMaterialInstanceDynamic::Create(Mat, this);
				MID->SetTextureParameterValue(TEXT("ShoreTex"), ShoreTex);
				MID->SetVectorParameterValue(TEXT("ShoreRect"), Rect);
				MID->SetScalarParameterValue(TEXT("ShoreRange"), ShoreRange);
				Instances.Add(MID);
			}
			Comp->SetMaterial(i, MID);
		}
	}
	// (second-generation maps, 2026-12-09: the water that is drawn is a body of Unreal's Water System, a WaterBodyCustom
	// on the sheet's own mesh with M_W2_Water; the sheet, tagged Water, is in the level undrawn and was measured above.
	// The body's material reads the same map: how far the shore is, how open the water, the way a river runs. Found by
	// class name, so the game's module needs nothing of the Water plugin's.)
	Bodies = 0;
	for (TActorIterator<AActor> It(World); It && VLMaps::IsSecondGen(World); ++It)        // (Lanternwick Vale's own river is left as it is)
	{
		if (!It->GetClass()->GetName().StartsWith(TEXT("WaterBody")))
		{
			continue;
		}
		TInlineComponentArray<UMeshComponent*> Meshes(*It);
		for (UMeshComponent* Comp : Meshes)
		{
			// (a unit's silhouette shows where something hides it: the scene's depth before its custom depth, M_Silhouette.
			// Clear water over a wading unit's legs is not hiding them: the water writes custom depth too, with the stencil
			// of what is never shown (2, the enemy's), so under the water there is no silhouette and over it all is as before)
			Comp->SetRenderCustomDepth(true);
			Comp->SetCustomDepthStencilValue(2);
			for (int32 i = 0; i < Comp->GetNumMaterials(); ++i)
			{
				UMaterialInterface* Mat = Comp->GetMaterial(i);
				UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Mat);
				if (!MID && Mat)
				{
					MID = UMaterialInstanceDynamic::Create(Mat, this);
					Comp->SetMaterial(i, MID);
				}
				if (MID && !Instances.Contains(MID))
				{
					MID->SetTextureParameterValue(TEXT("ShoreTex"), ShoreTex);
					MID->SetVectorParameterValue(TEXT("ShoreRect"), Rect);
					MID->SetScalarParameterValue(TEXT("ShoreRange"), ShoreRange);
					Instances.Add(MID);
					++Bodies;
				}
			}
		}
	}
	SetOn(CVarWaterDepth.GetValueOnGameThread() != 0);
	BuildMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	UE_LOG(LogSovereignRealms, Log, TEXT("water: %s"), *Describe());
}
