#include "VLSoundscape.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDayNight.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLTroopShip.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

float UVLSoundscape::AmbienceVolume = 1.f;

namespace
{
	// the levels (the owner likes them sparse and subtle). The wavs are levelled (Tools/audio/prep_owner_audio.py):
	// the beds about -28..-33 dBFS RMS, the unit loops -24..-28, the click peaks at 0.7; S_AmbientLoop (-26) plays at 0.15
	TAutoConsoleVariable<float> CVarCoast(TEXT("vl.Soundscape.Coast"), 0.2f, TEXT("the sea's waves and gulls by the shore, at the shore"));
	TAutoConsoleVariable<float> CVarRiver(TEXT("vl.Soundscape.River"), 0.21f, TEXT("a river's or a brook's run, by its water"));
	TAutoConsoleVariable<float> CVarNight(TEXT("vl.Soundscape.Night"), 0.14f, TEXT("the night's bed (2D) in the dead of night"));
	TAutoConsoleVariable<float> CVarBoat(TEXT("vl.Soundscape.Boat"), 0.3f, TEXT("a ship at full way, close by"));
	TAutoConsoleVariable<float> CVarRoll(TEXT("vl.Soundscape.Roll"), 0.28f, TEXT("a catapult rolling at its pace, close by"));
	TAutoConsoleVariable<float> CVarLoad(TEXT("vl.Soundscape.Load"), 0.35f, TEXT("a catapult's arm caught on its latch, close by (a tower's 15% louder)"));
	TAutoConsoleVariable<float> CVarSeaRoom(TEXT("vl.Soundscape.SeaRoom"), 1600.f, TEXT("cm of open water all round that makes sea-level water the sea (narrower: a river's) (read as the map opens)"));
	TAutoConsoleVariable<int32> CVarShips(TEXT("vl.Soundscape.Ships"), 3, TEXT("at most this many ships are heard under way (the nearest, loudest) (read as the map opens)"));
	TAutoConsoleVariable<int32> CVarRolls(TEXT("vl.Soundscape.Rolls"), 3, TEXT("at most this many catapults are heard rolling (read as the map opens)"));
	TAutoConsoleVariable<int32> CVarLog(TEXT("vl.Soundscape.Log"), 0, TEXT("1: log the soundscape every second, and every catapult's click"));

	// the beds: full within Near cm of their water (flat, from the focus), silent from Range
	constexpr float CoastNearCm = 2500.f, CoastRange = 9000.f;
	constexpr float RiverNearCm = 1000.f, RiverRange = 4500.f;
	// zoomed out: the beds drop to ZoomFloor of their level as the camera's pull beyond the default zoom reaches ZoomOut cm
	constexpr float ZoomOut = 30000.f, ZoomFloor = 0.3f;
	// the units: full within Near cm of the listener (AVLKing::ListenDistance), silent from Range
	constexpr float ShipNear = 1500.f, ShipRange = 7000.f, ShipFull = 650.f;       // full way: 650 cm/s (cruise 756 .. 1512)
	constexpr float RollNear = 900.f, RollRange = 4500.f, RollFull = 110.f;
	constexpr float Lattice = 200.f;        // cm: the water's sampling

	float Fade(float Far, float Near, float Range)
	{
		return FMath::Square(FMath::GetMappedRangeValueClamped(FVector2D(Near, FMath::Max(Range, Near + 1.f)), FVector2D(1.f, 0.f), Far));
	}

	USoundBase* LoadOwner(const TCHAR* Name)
	{
		USoundBase* S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Voxel/Audio/Owner/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!S)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("soundscape: no %s (Tools/ue/import_owner_audio.py)"), Name);
		}
		return S;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdSoundscape(TEXT("vl.Soundscape"),
		TEXT("vl.Soundscape: the soundscape's state (the water it found, the beds, the ships and catapults heard). vl.Soundscape look X Y [zoom]: the overview there. vl.Soundscape go coast | river | land: the overview to the nearest sea shore / river, or the land farthest from water. vl.Soundscape map: a picture of the sea and the rivers it found (Saved/Soundscape_<level>.pgm)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLSoundscape* S = UVLSoundscape::Get(World);
			if (!S)
			{
				return;
			}
			if (Args.Num() >= 3 && Args[0] == TEXT("look"))
			{
				const APlayerController* PC = World->GetFirstPlayerController();
				if (AVLKing* Me = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr)
				{
					Me->LookAt(FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), 0.f), Args.Num() >= 4 ? FCString::Atof(*Args[3]) : -1.f, 1e31f);
				}
			}
			else if (Args.Num() >= 1 && Args[0] == TEXT("map"))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("soundscape: %s"), *S->WriteMap());
			}
			else if (Args.Num() >= 2 && Args[0] == TEXT("go"))
			{
				const int32 Kind = Args[1] == TEXT("coast") ? 0 : Args[1] == TEXT("river") ? 1 : 2;
				if (!S->GoTo(Kind))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("soundscape: no %s on this map"), *Args[1]);
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("%s"), *S->Describe());
		}));
}

UVLSoundscape* UVLSoundscape::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLSoundscape>() : nullptr;
}

bool UVLSoundscape::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLSoundscape::Deinitialize()
{
	for (FLoop* L : { &Coast, &River, &Night })
	{
		if (IsValid(L->Comp))
		{
			L->Comp->Stop();
		}
	}
	Super::Deinitialize();
}

AVLKing* UVLSoundscape::Listener() const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
}

UAudioComponent* UVLSoundscape::MakeComp(USoundBase* Sound, bool b3D, USoundAttenuation* Att)
{
	if (!Sound || !Holder)
	{
		return nullptr;
	}
	UAudioComponent* C = NewObject<UAudioComponent>(Holder);
	C->bAutoActivate = false;
	C->bAutoDestroy = false;
	C->bAllowSpatialization = b3D;
	C->AttenuationSettings = b3D ? Att : nullptr;
	C->SetUsingAbsoluteLocation(true);
	C->SetupAttachment(Holder->GetRootComponent());
	C->SetSound(Sound);
	C->RegisterComponent();
	return C;
}

void UVLSoundscape::Start()
{
	bStarted = true;
	UWorld* World = GetWorld();
	CoastSound = LoadOwner(TEXT("S_CoastLoop"));
	RiverSound = LoadOwner(TEXT("S_RiverLoop"));
	NightSound = LoadOwner(TEXT("S_NightLoop"));
	BoatSound = LoadOwner(TEXT("S_BoatLoop"));
	RollSound = LoadOwner(TEXT("S_CatapultRollLoop"));
	LoadSound = LoadOwner(TEXT("S_CatapultLoad"));
	// placed left and right by where it is (spatialized, not attenuated): how loud it is, is worked out here
	Pan = NewObject<USoundAttenuation>(this);
	Pan->Attenuation.bAttenuate = false;
	Pan->Attenuation.bSpatialize = true;
	WidePan = NewObject<USoundAttenuation>(this);
	WidePan->Attenuation.bAttenuate = false;
	WidePan->Attenuation.bSpatialize = true;
	WidePan->Attenuation.StereoSpread = 2500.f;        // (a shore, a river: wide, not a point)
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	Holder = World->SpawnActor<AActor>(P);
	if (!Holder)
	{
		return;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	Coast.Comp = MakeComp(CoastSound, true, WidePan);
	River.Comp = MakeComp(RiverSound, true, WidePan);
	Night.Comp = MakeComp(NightSound, false, nullptr);
	Boats.SetNum(FMath::Clamp(CVarShips.GetValueOnGameThread(), 0, 8));
	for (FLoop& L : Boats)
	{
		L.Comp = MakeComp(BoatSound, true, Pan);
	}
	Rolls.SetNum(FMath::Clamp(CVarRolls.GetValueOnGameThread(), 0, 8));
	for (FLoop& L : Rolls)
	{
		L.Comp = MakeComp(RollSound, true, Pan);
	}
}

bool UVLSoundscape::BuildWater()
{
	const UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt())
	{
		return false;
	}
	const double T0 = FPlatformTime::Seconds();
	const FBox2D B = Grid->GetBounds();
	const int32 NX = FMath::CeilToInt((B.Max.X - B.Min.X) / Lattice), NY = FMath::CeilToInt((B.Max.Y - B.Min.Y) / Lattice);
	if (NX < 2 || NY < 2 || int64(NX) * NY > 4000000)
	{
		return true;
	}
	LatticeX = NX;
	LatticeY = NY;
	LatticeMin = B.Min;
	const int32 N = NX * NY;
	auto Mid = [&](int32 x, int32 y) { return B.Min + (FVector2D(x, y) + 0.5f) * Lattice; };
	// the water's surface in each cell: the highest of four samples on the grid's 50 cm cells (a brook a metre wide is found)
	TArray<float> W;
	W.Init(-BIG_NUMBER, N);
	TArray<float> Zs;
	for (int32 y = 0; y < NY; ++y)
	{
		for (int32 x = 0; x < NX; ++x)
		{
			const FVector2D C = Mid(x, y);
			float Z = -BIG_NUMBER;
			for (int32 k = 0; k < 4; ++k)
			{
				const FVector2D O((k & 1) ? 0.25f : -0.25f, (k & 2) ? 0.25f : -0.25f);
				Z = FMath::Max(Z, Grid->WaterLevelAt(FVector(C + O * Lattice, 0.f)));
			}
			if (Z > -1e6f)
			{
				W[y * NX + x] = Z;
				Zs.Add(Z);
			}
		}
	}
	CoastPoints.Reset();
	RiverPoints.Reset();
	SeaCells = RiverCells = 0;
	if (Zs.Num() == 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("soundscape: no water on this map (%d x %d cells of %.0f m)"), NX, NY, Lattice / 100.f);
		return true;
	}
	// the sea's level: the lowest water that is more than a stray cell or two (as UVLShore: the lowest water of the level)
	Zs.Sort();
	const int32 Enough = FMath::Max(25, Zs.Num() / 50);
	SeaZ = Zs[0];
	for (int32 i = 0, j = 0; i < Zs.Num(); ++i)
	{
		j = FMath::Max(j, i);
		while (j + 1 < Zs.Num() && Zs[j + 1] <= Zs[i] + 30.f)
		{
			++j;
		}
		if (j - i + 1 >= Enough)
		{
			SeaZ = Zs[i];
			break;
		}
	}
	TArray<uint8> Level;        // water at the sea's level
	Level.Init(0, N);
	for (int32 i = 0; i < N; ++i)
	{
		Level[i] = W[i] > -1e6f && W[i] <= SeaZ + 30.f;
	}
	// chamfer distances (3 a side, 4 a corner); beyond the lattice's edge nothing (the sea runs on past the map)
	auto Chamfer = [&](TArray<int32>& D)
	{
		auto Relax = [&](int32 x, int32 y, int32 dx, int32 dy, int32 Cost)
		{
			const int32 X = x + dx, Y = y + dy;
			if (X >= 0 && Y >= 0 && X < NX && Y < NY)
			{
				D[y * NX + x] = FMath::Min(D[y * NX + x], D[Y * NX + X] + Cost);
			}
		};
		for (int32 y = 0; y < NY; ++y)
		{
			for (int32 x = 0; x < NX; ++x)
			{
				Relax(x, y, -1, 0, 3); Relax(x, y, 0, -1, 3); Relax(x, y, -1, -1, 4); Relax(x, y, 1, -1, 4);
			}
		}
		for (int32 y = NY - 1; y >= 0; --y)
		{
			for (int32 x = NX - 1; x >= 0; --x)
			{
				Relax(x, y, 1, 0, 3); Relax(x, y, 0, 1, 3); Relax(x, y, 1, 1, 4); Relax(x, y, -1, 1, 4);
			}
		}
	};
	constexpr int32 Far = 1 << 28;
	const float Room = FMath::Max(CVarSeaRoom.GetValueOnGameThread(), Lattice);
	const int32 RoomUnits = FMath::RoundToInt(Room / Lattice * 3.f);
	// open water: a circle of Room fits round it; the sea: within Room of open water (a band that narrow along its edge)
	TArray<int32> D;
	D.Init(0, N);
	for (int32 i = 0; i < N; ++i)
	{
		D[i] = Level[i] ? Far : 0;
	}
	Chamfer(D);
	TArray<int32> E;
	E.Init(Far, N);
	for (int32 i = 0; i < N; ++i)
	{
		if (Level[i] && D[i] >= RoomUnits)
		{
			E[i] = 0;
		}
	}
	Chamfer(E);
	TArray<int32> Body;         // the sea's bodies (4-connected), and which reach the map's side
	Body.Init(-1, N);
	TArray<int32> BodySize;
	TArray<bool> BodyEdge;
	TArray<int32> Stack;
	for (int32 s = 0; s < N; ++s)
	{
		if (!Level[s] || E[s] > RoomUnits + 3 || Body[s] >= 0)
		{
			continue;
		}
		const int32 Id = BodySize.Num();
		BodySize.Add(0);
		BodyEdge.Add(false);
		Body[s] = Id;
		Stack.Reset();
		Stack.Add(s);
		while (Stack.Num())
		{
			const int32 i = Stack.Pop(EAllowShrinking::No);
			const int32 x = i % NX, y = i / NX;
			++BodySize[Id];
			BodyEdge[Id] |= x == 0 || y == 0 || x == NX - 1 || y == NY - 1;
			const int32 Next[4][2] = { { x - 1, y }, { x + 1, y }, { x, y - 1 }, { x, y + 1 } };
			for (const auto& Nb : Next)
			{
				if (Nb[0] < 0 || Nb[1] < 0 || Nb[0] >= NX || Nb[1] >= NY)
				{
					continue;
				}
				const int32 j = Nb[1] * NX + Nb[0];
				if (Level[j] && E[j] <= RoomUnits + 3 && Body[j] < 0)
				{
					Body[j] = Id;
					Stack.Add(j);
				}
			}
		}
	}
	bool bAnyEdge = false;
	int32 Largest = INDEX_NONE;
	for (int32 k = 0; k < BodySize.Num(); ++k)
	{
		bAnyEdge |= BodyEdge[k];
		if (Largest == INDEX_NONE || BodySize[k] > BodySize[Largest])
		{
			Largest = k;
		}
	}
	auto IsSea = [&](int32 i) { return Body[i] >= 0 && (bAnyEdge ? BodyEdge[Body[i]] : Body[i] == Largest); };
	// the points: the sea's cells by the land (its shoreline), every cell of other water; and the driest land
	TArray<int32> Dry;
	Dry.Init(0, N);
	for (int32 i = 0; i < N; ++i)
	{
		Dry[i] = W[i] > -1e6f ? 0 : Far;
	}
	Chamfer(Dry);
	int32 DryBest = -1;
	for (int32 y = 0; y < NY; ++y)
	{
		for (int32 x = 0; x < NX; ++x)
		{
			const int32 i = y * NX + x;
			if (W[i] <= -1e6f)
			{
				if (Dry[i] < Far && (DryBest < 0 || Dry[i] > Dry[DryBest]))
				{
					DryBest = i;
				}
				continue;
			}
			const FVector P(Mid(x, y), W[i]);
			if (!IsSea(i))
			{
				++RiverCells;
				RiverPoints.Add(P);
				continue;
			}
			++SeaCells;
			bool bShore = false;
			for (int32 dy = -1; dy <= 1 && !bShore; ++dy)
			{
				for (int32 dx = -1; dx <= 1; ++dx)
				{
					const int32 X = x + dx, Y = y + dy;
					if (X >= 0 && Y >= 0 && X < NX && Y < NY && W[Y * NX + X] <= -1e6f)
					{
						bShore = true;
						break;
					}
				}
			}
			if (bShore)
			{
				CoastPoints.Add(P);
			}
		}
	}
	Kinds.Init(0, N);
	for (int32 i = 0; i < N; ++i)
	{
		Kinds[i] = W[i] <= -1e6f ? 0 : IsSea(i) ? 1 : Level[i] ? 3 : 4;
	}
	for (const FVector& P : CoastPoints)
	{
		Kinds[FMath::FloorToInt((P.Y - B.Min.Y) / Lattice) * NX + FMath::FloorToInt((P.X - B.Min.X) / Lattice)] = 2;
	}
	if (DryBest >= 0)
	{
		LandFar = FVector(Mid(DryBest % NX, DryBest / NX), 0.f);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("soundscape: water on %d x %d cells of %.0f m: the sea at Z %.0f (%d cells, %d on its shore, %d bodies, %s), rivers / brooks / ponds %d cells; %.1f ms"),
		NX, NY, Lattice / 100.f, SeaZ, SeaCells, CoastPoints.Num(), BodySize.Num(), bAnyEdge ? TEXT("those at the map's side") : TEXT("none at the map's side: the largest"),
		RiverCells, (FPlatformTime::Seconds() - T0) * 1000.0);
	return true;
}

int32 UVLSoundscape::NearestOf(const TArray<FVector>& Points, const FVector& Focus)
{
	int32 Best = INDEX_NONE;
	double BestD = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		const double D = FVector::DistSquared2D(Points[i], Focus);
		if (D < BestD)
		{
			BestD = D;
			Best = i;
		}
	}
	return Best;
}

void UVLSoundscape::SetLoop(FLoop& L, float Dt, float InterpSpeed)
{
	if (!IsValid(L.Comp))       // (owned by Holder, which keeps them)
	{
		return;
	}
	L.Vol = FMath::FInterpTo(L.Vol, L.Want, Dt, InterpSpeed);
	if (L.Want <= 0.f && L.Vol < 0.002f)
	{
		L.Vol = 0.f;
	}
	if (L.Vol > 0.f)
	{
		if (!L.Comp->IsPlaying())
		{
			L.Comp->Play();
		}
		L.Comp->SetVolumeMultiplier(L.Vol);
		L.Comp->SetPitchMultiplier(L.Pitch);
	}
	else if (L.Comp->IsPlaying())
	{
		L.Comp->Stop();
	}
}

void UVLSoundscape::TickBed(FLoop& Bed, const TArray<FVector>& Points, int32 Nearest, FVector& At, float& OutFlat, float Dt, float Base, float Near, float Range, float ZoomFade, const FVector& Focus)
{
	OutFlat = -1.f;
	Bed.Want = 0.f;
	if (Points.IsValidIndex(Nearest))
	{
		const FVector& P = Points[Nearest];
		OutFlat = float(FVector::Dist2D(P, Focus));
		Bed.Want = Base * AmbienceVolume * Fade(OutFlat, Near, Range) * ZoomFade;
		// it glides to the nearest point (no jump left to right as the nearest changes), and is put there while silent
		At = Bed.Vol < 0.01f ? P : FMath::VInterpTo(At, P, Dt, 1.5f);
	}
	if (IsValid(Bed.Comp))
	{
		Bed.Comp->SetWorldLocation(At);
	}
	SetLoop(Bed, Dt, 1.2f);
}

float UVLSoundscape::Speed(AActor* Actor, float Dt)
{
	FTrack& T = Tracks.FindOrAdd(Actor);
	const FVector P = Actor->GetActorLocation();
	if (!T.bSet || Dt <= 0.f)
	{
		T.Last = P;
		T.bSet = true;
		return T.Speed;
	}
	float Raw = float(FVector::Dist2D(P, T.Last)) / Dt;
	T.Last = P;
	if (Raw > 6000.f)
	{
		Raw = T.Speed;      // (put somewhere: not a speed)
	}
	// (eased: the joining game's copies move in the steps their words come in)
	T.Speed = FMath::FInterpTo(T.Speed, Raw, Dt, 3.f);
	return T.Speed;
}

void UVLSoundscape::TickPool(TArray<FLoop>& Pool, TArray<FWant>& Wants, float Dt, float InterpSpeed)
{
	Wants.Sort([](const FWant& A, const FWant& B) { return A.Vol > B.Vol; });
	if (Wants.Num() > Pool.Num())
	{
		Wants.SetNum(Pool.Num());
	}
	TArray<bool, TInlineAllocator<8>> Served;
	Served.Init(false, Wants.Num());
	// a loop keeps its source while that is still among the loudest; one that is not fades out
	for (FLoop& L : Pool)
	{
		L.Want = 0.f;
		for (int32 w = 0; w < Wants.Num(); ++w)
		{
			if (!Served[w] && L.Source.Get() == Wants[w].Actor)
			{
				L.Want = Wants[w].Vol;
				L.Pitch = Wants[w].Pitch;
				Served[w] = true;
				break;
			}
		}
	}
	for (int32 w = 0; w < Wants.Num(); ++w)
	{
		if (Served[w])
		{
			continue;
		}
		for (FLoop& L : Pool)
		{
			if (L.Comp && L.Want <= 0.f && L.Vol <= 0.f)
			{
				L.Source = Wants[w].Actor;
				L.Want = Wants[w].Vol;
				L.Pitch = Wants[w].Pitch;
				break;
			}
		}
	}
	for (FLoop& L : Pool)
	{
		if (AActor* S = L.Source.Get(); S && IsValid(L.Comp))
		{
			L.Comp->SetWorldLocation(S->GetActorLocation());
		}
		SetLoop(L, Dt, InterpSpeed);
		if (L.Vol <= 0.f && L.Want <= 0.f)
		{
			L.Source = nullptr;
		}
	}
}

void UVLSoundscape::TickUnits(float Dt, AVLKing* Me)
{
	UWorld* World = GetWorld();
	const float Effects = UVLBattle::EffectsVolume;
	TArray<FWant> Wants;
	// ships under way: as loud as they are fast (and near)
	if (const UVLFleet* Fleet = UVLFleet::Get(World))
	{
		for (const TWeakObjectPtr<AVLTroopShip>& Weak : Fleet->GetShips())
		{
			AVLTroopShip* Ship = Weak.Get();
			if (!Ship || Ship->IsHidden())
			{
				continue;
			}
			const float Way = FMath::SmoothStep(40.f, ShipFull, Speed(Ship, Dt));
			const float Vol = Way * CVarBoat.GetValueOnGameThread() * Effects * (Me ? Fade(Me->ListenDistance(Ship->GetActorLocation()), ShipNear, ShipRange) : 0.f);
			if (Vol > 0.003f)
			{
				Wants.Add({ Ship, Vol, 0.92f + 0.12f * Way });
			}
		}
	}
	TickPool(Boats, Wants, Dt, 2.5f);
	// mobile catapults rolling on the ground (one carried on a deck does not roll)
	Wants.Reset();
	if (const UVLBattle* Battle = UVLBattle::Get(World))
	{
		for (AVLKing* U : Battle->AllUnits())
		{
			if (!U || U->KindId() != EVLUnitKind::Catapult || U->IsDead() || U->IsHidden() || AVLTroopShip::DeckOf(U) || AVLTroopShip::Of(U))
			{
				continue;
			}
			const float Roll = FMath::SmoothStep(12.f, RollFull, Speed(U, Dt));
			const float Vol = Roll * CVarRoll.GetValueOnGameThread() * Effects * (Me ? Fade(Me->ListenDistance(U->GetActorLocation()), RollNear, RollRange) : 0.f);
			if (Vol > 0.003f)
			{
				Wants.Add({ U, Vol, 0.9f + 0.15f * Roll });
			}
		}
	}
	TickPool(Rolls, Wants, Dt, 6.f);
	// (what is gone is forgotten now and then)
	TrackSweep -= Dt;
	if (TrackSweep <= 0.f)
	{
		TrackSweep = 5.f;
		for (auto It = Tracks.CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}
}

void UVLSoundscape::Tick(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay() || World->GetNetMode() == NM_DedicatedServer || !GEngine || !GEngine->UseSound())
	{
		return;
	}
	const float Dt = FMath::Min(DeltaSeconds, 0.25f);
	if (!bStarted)
	{
		Start();
	}
	if (!bWaterTried)
	{
		UVLGrid* Grid = UVLGrid::Get(World);
		WaitGrid += Dt;
		if (Grid && WaitGrid > 12.f)
		{
			Grid->EnsureBuilt();        // (a map whose grid nothing has asked for yet)
		}
		bWaterTried = BuildWater() || WaitGrid > 15.f;
	}
	AVLKing* Me = Listener();
	// the beds by the water: the nearest point of each kind to where the player looks, looked for four times a second
	const FVector Focus = Me ? Me->GetListenFocus() : FVector::ZeroVector;
	SearchIn -= Dt;
	if (SearchIn <= 0.f && Me)
	{
		SearchIn = 0.25f;
		CoastNear = NearestOf(CoastPoints, Focus);
		RiverNear = NearestOf(RiverPoints, Focus);
	}
	const float Extra = Me ? Me->ListenDistance(Focus) : 0.f;       // (the camera's pull beyond the default zoom)
	const float ZoomFade = FMath::Lerp(1.f, ZoomFloor, FMath::SmoothStep(0.f, ZoomOut, Extra));
	TickBed(Coast, CoastPoints, Me ? CoastNear : INDEX_NONE, CoastAt, CoastFlat, Dt, CVarCoast.GetValueOnGameThread(), CoastNearCm, CoastRange, ZoomFade, Focus);
	TickBed(River, RiverPoints, Me ? RiverNear : INDEX_NONE, RiverAt, RiverFlat, Dt, CVarRiver.GetValueOnGameThread(), RiverNearCm, RiverRange, ZoomFade, Focus);
	// the night: with the day / night cycle (Night(): 0 by day .. 1 in the dead of night, eased there)
	const UVLDayNight* DN = UVLDayNight::Get(World);
	const float Dark = DN ? DN->Night() : 0.f;
	Night.Want = CVarNight.GetValueOnGameThread() * AmbienceVolume * FMath::SmoothStep(0.1f, 0.85f, Dark);
	SetLoop(Night, Dt, 0.6f);
	TickUnits(Dt, Me);
	if (CVarLog.GetValueOnGameThread() != 0)
	{
		LogIn -= Dt;
		if (LogIn <= 0.f)
		{
			LogIn = 1.f;
			UE_LOG(LogSovereignRealms, Log, TEXT("%s"), *Describe());
		}
	}
}

FString UVLSoundscape::Describe() const
{
	const UWorld* World = GetWorld();
	const AVLKing* Me = Listener();
	const FVector Focus = Me ? Me->GetListenFocus() : FVector::ZeroVector;
	auto Loop = [](const FLoop& L) { return FString::Printf(TEXT("%.3f%s"), L.Vol, L.Comp && L.Comp->IsPlaying() ? TEXT(" playing") : TEXT("")); };
	FString Units;
	for (const TArray<FLoop>* Pool : { &Boats, &Rolls })
	{
		Units += Pool == &Boats ? TEXT(" | ships:") : TEXT(" | rolling catapults:");
		int32 n = 0;
		for (const FLoop& L : *Pool)
		{
			if (L.Vol > 0.f || L.Want > 0.f)
			{
				Units += FString::Printf(TEXT(" %s %.3f (pitch %.2f)"), L.Source.IsValid() ? *L.Source->GetName() : TEXT("-"), L.Vol, L.Pitch);
				++n;
			}
		}
		if (n == 0)
		{
			Units += TEXT(" none");
		}
	}
	const UVLDayNight* DN = World ? UVLDayNight::Get(World) : nullptr;
	return FString::Printf(TEXT("soundscape t=%.1f: focus %.0f %.0f, zoom pull %.0f m | coast: shore %s, vol %s (want %.3f) | river: %s, vol %s (want %.3f) | night: dark %.2f, vol %s (want %.3f)%s | effects %.2f, ambience %.2f; water %d x %d, sea Z %.0f: %d sea cells (%d shore), %d river cells"),
		World ? World->GetTimeSeconds() : 0.0, Focus.X, Focus.Y, Me ? Me->ListenDistance(Focus) / 100.f : 0.f,
		CoastFlat >= 0.f ? *FString::Printf(TEXT("%.0f m away at %.0f %.0f"), CoastFlat / 100.f, CoastAt.X, CoastAt.Y) : TEXT("none"), *Loop(Coast), Coast.Want,
		RiverFlat >= 0.f ? *FString::Printf(TEXT("%.0f m away at %.0f %.0f"), RiverFlat / 100.f, RiverAt.X, RiverAt.Y) : TEXT("none"), *Loop(River), River.Want,
		DN ? DN->Night() : 0.f, *Loop(Night), Night.Want, *Units, UVLBattle::EffectsVolume, AmbienceVolume,
		LatticeX, LatticeY, SeaZ, SeaCells, CoastPoints.Num(), RiverCells);
}

FString UVLSoundscape::WriteMap() const
{
	if (Kinds.Num() != LatticeX * LatticeY || Kinds.Num() == 0)
	{
		return TEXT("no water map");
	}
	// grey levels: land dark, the sea white, its shore light grey, narrow sea-level water and higher water mid greys
	static const uint8 Grey[5] = { 30, 255, 200, 150, 100 };
	TArray<uint8> Bytes;
	const FString Head = FString::Printf(TEXT("P5\n%d %d\n255\n"), LatticeX, LatticeY);
	for (const TCHAR C : Head)
	{
		Bytes.Add(uint8(C));
	}
	for (int32 y = LatticeY - 1; y >= 0; --y)       // (north, +Y, up)
	{
		for (int32 x = 0; x < LatticeX; ++x)
		{
			Bytes.Add(Grey[FMath::Min<int32>(Kinds[y * LatticeX + x], 4)]);
		}
	}
	const FString Path = FPaths::ProjectSavedDir() / FString::Printf(TEXT("Soundscape_%s.pgm"), GetWorld() ? *GetWorld()->GetMapName() : TEXT("map"));
	return FFileHelper::SaveArrayToFile(Bytes, *Path)
		? FString::Printf(TEXT("the water map (%d x %d cells of %.0f m from %.0f %.0f; white the sea, light grey its shore, mid grey narrow sea-level water, darker grey higher water: both river) in %s"),
			LatticeX, LatticeY, Lattice / 100.f, LatticeMin.X, LatticeMin.Y, *FPaths::ConvertRelativePathToFull(Path))
		: FString(TEXT("the water map could not be written"));
}

bool UVLSoundscape::GoTo(int32 Kind)
{
	AVLKing* Me = Listener();
	if (!Me)
	{
		return false;
	}
	const FVector Focus = Me->GetListenFocus();
	FVector P;
	if (Kind == 2)
	{
		if (LatticeX == 0)
		{
			return false;
		}
		P = LandFar;
	}
	else
	{
		const TArray<FVector>& Points = Kind == 0 ? CoastPoints : RiverPoints;
		const int32 i = NearestOf(Points, Focus);
		if (i == INDEX_NONE)
		{
			return false;
		}
		P = Points[i];
	}
	Me->LookAt(P, -1.f, 1e31f);
	UE_LOG(LogSovereignRealms, Log, TEXT("soundscape: the overview to %s at %.0f %.0f"), Kind == 0 ? TEXT("the sea's shore") : Kind == 1 ? TEXT("a river") : TEXT("the land farthest from water"), P.X, P.Y);
	return true;
}

void UVLSoundscape::PlayCatapultLoad(const UObject* WorldContext, const FVector& At, bool bTower)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UVLSoundscape* S = Get(World);
	if (!S || !S->LoadSound || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (S->LastLoad >= 0.0 && Now - S->LastLoad < 0.08)
	{
		return;         // (a battery's clicks do not pile up)
	}
	const AVLKing* Me = S->Listener();
	const float Far = Me ? Me->ListenDistance(At) : 0.f;
	const float Vol = CVarLoad.GetValueOnGameThread() * (bTower ? 1.15f : 1.f) * Fade(Far, RollNear, bTower ? 6000.f : RollRange) * UVLBattle::EffectsVolume * FMath::FRandRange(0.85f, 1.f);
	if (CVarLog.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("soundscape: a %s loads at %.0f %.0f, %.0f m from the ear: vol %.3f"), bTower ? TEXT("catapult tower") : TEXT("catapult"), At.X, At.Y, Far / 100.f, Vol);
	}
	if (Vol <= 0.004f)
	{
		return;
	}
	S->LastLoad = Now;
	UGameplayStatics::PlaySoundAtLocation(World, S->LoadSound, At, Vol, FMath::FRandRange(0.95f, 1.05f) * (bTower ? 0.85f : 1.f), 0.f, S->Pan);
}
