// Multiplayer, stage one (VLNet.h; Docs/Multiplayer/DESIGN.md).

#include "VLNet.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLFog.h"
#include "VLGameMode.h"
#include "VLHUD.h"
#include "VLKing.h"
#include "VLLoadingScreen.h"
#include "VLOnline.h"
#include "VLPlayerController.h"
#include "VLArcherCombat.h"
#include "VLTroopShip.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "IPAddress.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "SocketSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/Package.h"

// ------------------------------------------------------------------------------------------------ helpers

FString VLNet::Version()
{
#if !UE_BUILD_SHIPPING
	// (tests: -VLFakeVersion=<text> makes this game say it is another build, to see the host refuse it)
	FString Fake;
	if (FParse::Value(FCommandLine::Get(), TEXT("VLFakeVersion="), Fake) && !Fake.IsEmpty())
	{
		return Fake;
	}
#endif
	FString Project;
	if (GConfig)
	{
		GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Project, GGameIni);
	}
	if (Project.IsEmpty())
	{
		Project = TEXT("1.0");
	}
	// (-e<economy>: a game with other prices is another build, VLRules::EconomyFingerprint)
	return FString::Printf(TEXT("%s-mp%d-e%08x"), *Project, Protocol, VLRules::EconomyFingerprint());
}

namespace
{
	const TCHAR* const MPSection = TEXT("SovereignRealms.Multiplayer");
	/** This game's player token (VLNet::PlayerToken), once read or made. */
	FString GPlayerToken;
}

FString VLNet::PlayerToken()
{
	if (GPlayerToken.IsEmpty())
	{
		// -VLPlayerId=<text> (tests: two games on one computer as two players); else this install's own, made the first
		// time and kept. It is a secret between this game and the hosts it joins: knowing the match's code is not enough
		// to take this player's side (AVLGameMode::PreLogin)
		FString Given;
		if (FParse::Value(FCommandLine::Get(), TEXT("VLPlayerId="), Given) && !Given.IsEmpty())
		{
			GPlayerToken = Given;
		}
		else if (GConfig)
		{
			GConfig->GetString(MPSection, TEXT("PlayerToken"), GPlayerToken, GGameUserSettingsIni);
			if (GPlayerToken.Len() < 16)
			{
				GPlayerToken = FGuid::NewGuid().ToString(EGuidFormats::Digits) + FGuid::NewGuid().ToString(EGuidFormats::Digits);
				GConfig->SetString(MPSection, TEXT("PlayerToken"), *GPlayerToken, GGameUserSettingsIni);
				GConfig->Flush(false, GGameUserSettingsIni);
				UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: this install's player token made"));
			}
		}
	}
	return GPlayerToken;
}

bool VLNet::IsPausedByHost(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World && IsClient(World) && World->IsPaused();
}

bool VLNet::IsClient(const UObject* WorldContext)
{
	// (connected, with the host's world up: a world that is only TRYING to reach a host, the title screen behind
	// "Connecting ...", also says NM_Client, and is no joined game)
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World && World->GetNetMode() == NM_Client && World->GetNetDriver() != nullptr;
}

bool VLNet::IsHost(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World && World->GetNetMode() == NM_ListenServer;
}

AVLPlayerController* VLNet::LocalController(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AVLPlayerController* PC = Cast<AVLPlayerController>(It->Get()); PC && PC->IsLocalController())
			{
				return PC;
			}
		}
	}
	return nullptr;
}

AVLPlayerController* VLNet::RemoteController(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (World && World->GetNetMode() == NM_ListenServer)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AVLPlayerController* PC = Cast<AVLPlayerController>(It->Get()); PC && !PC->IsLocalController())
			{
				return PC;
			}
		}
	}
	return nullptr;
}

int32 VLNet::TeamOf(const APlayerController* PC)
{
	return (PC && (VLNet::IsClient(PC) || !PC->IsLocalController())) ? UVLBattle::Enemy : UVLBattle::Player;
}

AVLGameState* VLNet::State(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetGameState<AVLGameState>() : nullptr;
}

FString VLNet::LocalAddresses()
{
	FString Out;
	if (ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
	{
		TArray<TSharedPtr<FInternetAddr>> Found;
		if (Sockets->GetLocalAdapterAddresses(Found))
		{
			for (const TSharedPtr<FInternetAddr>& A : Found)
			{
				const FString Text = A.IsValid() ? A->ToString(false) : FString();
				// (the addresses another machine on the home network can use: IPv4, not this machine's own loopback)
				if (!Text.IsEmpty() && !Text.Contains(TEXT(":")) && !Text.StartsWith(TEXT("127.")) && !Text.StartsWith(TEXT("169.254.")))
				{
					Out += (Out.IsEmpty() ? TEXT("") : TEXT("  or  ")) + Text;
				}
			}
		}
	}
	return Out;
}

uint8 VLNetKinds::ToByte(const FString& Kind)
{
	return uint8(VLRules::KindOf(Kind));
}

FString VLNetKinds::ToName(uint8 Kind)
{
	switch (EVLUnitKind(Kind))
	{
	case EVLUnitKind::King: return TEXT("King");
	case EVLUnitKind::Archer: return TEXT("Archer");
	case EVLUnitKind::Spy: return TEXT("Spy");
	case EVLUnitKind::Builder: return TEXT("Builder");
	case EVLUnitKind::Jonathan: return TEXT("Jonathan");
	case EVLUnitKind::Catapult: return TEXT("Catapult");
	default: return TEXT("Swordsman");
	}
}

FVLNetRef VLNet::MakeRef(const UObject* WorldContext, AActor* Actor)
{
	FVLNetRef Ref;
	if (!Actor)
	{
		return Ref;
	}
	// a building raised in the match is each game's own copy: the battle's number says which. Anything else (a unit, an
	// actor of the level) is the same object to both.
	if (Actor->ActorHasTag(TEXT("Built")))
	{
		if (const UVLBattle* Battle = UVLBattle::Get(WorldContext))
		{
			Ref.Building = Battle->NetIdOf(Actor);
		}
	}
	if (Ref.Building == 0)
	{
		Ref.Actor = Actor;
	}
	return Ref;
}

bool VLNet::SendOrder(const UObject* WorldContext, EVLNetOrder Type, const TArray<AVLKing*>& Units, AActor* Target, const FVector& Ground, bool bRun, bool bQueue, uint8 Shape,
	AVLKing* Other, int32 Arg, bool bFlag, const TArray<FVector>* Points)
{
	if (!IsClient(WorldContext))
	{
		return false;
	}
	if (AVLPlayerController* PC = LocalController(WorldContext))
	{
		FVLNetOrder Order;
		Order.Type = Type;
		for (AVLKing* U : Units)
		{
			if (U && U->IsNetCopy())
			{
				Order.Units.Add(U);
			}
		}
		Order.Target = MakeRef(WorldContext, Target);
		Order.Other = Other;
		Order.Ground = Ground;
		if (Points)
		{
			Order.Points = *Points;
		}
		Order.Shape = Shape;
		Order.Arg = Arg;
		Order.bRun = bRun;
		Order.bQueue = bQueue;
		Order.bFlag = bFlag;
		PC->ServerOrder(Order);
	}
	return true;
}

bool VLNet::SendBuilding(const UObject* WorldContext, EVLNetBuildingAsk Ask, AActor* Building, int32 Arg, const FString& Kind, const FVector& Ground)
{
	if (!IsClient(WorldContext))
	{
		return false;
	}
	if (AVLPlayerController* PC = LocalController(WorldContext))
	{
		PC->ServerBuilding(Ask, MakeRef(WorldContext, Building), Arg, Kind, Ground);
	}
	return true;
}

AActor* VLNet::FromRef(const UObject* WorldContext, const FVLNetRef& Ref)
{
	if (Ref.Building != 0)
	{
		const UVLBattle* Battle = UVLBattle::Get(WorldContext);
		return Battle ? Battle->NetBuilding(Ref.Building) : nullptr;
	}
	return Ref.Actor.Get();
}

// ------------------------------------------------------------------------------------------------ the building list

bool FVLNetBuilding::SameAs(const FVLNetBuilding& O) const
{
	return Id == O.Id && LevelActor == O.LevelActor && Kind == O.Kind && Team == O.Team && Mesh == O.Mesh && Location.Equals(O.Location, 1.) && Yaw == O.Yaw
		&& Health == O.Health && MaxHealth == O.MaxHealth && Level == O.Level && UpgradeLeft == O.UpgradeLeft && UpgradeTotal == O.UpgradeTotal && Build == O.Build
		&& Flags == O.Flags && BuildersAt == O.BuildersAt && Queue == O.Queue && TrainClock == O.TrainClock && Rally.Equals(O.Rally, 1.) && PaidGold == O.PaidGold
		&& PaidFood == O.PaidFood && CornerHealth[0] == O.CornerHealth[0] && CornerHealth[1] == O.CornerHealth[1] && CornerHealth[2] == O.CornerHealth[2]
		&& CornerHealth[3] == O.CornerHealth[3] && CornerBits == O.CornerBits && CornerLevel == O.CornerLevel && EngineNet == O.EngineNet
		&& EngineAim.Equals(O.EngineAim, 1.) && ForceAim.Equals(O.ForceAim, 1.);
}

// (the joining game works from the whole list in its tick, AVLGameState::Tick: it only needs to know something came)
void FVLNetBuilding::PreReplicatedRemove(const FVLNetBuildingArray& Array)
{
	if (Array.Owner)
	{
		Array.Owner->bListDirty = true;
	}
}

void FVLNetBuilding::PostReplicatedAdd(const FVLNetBuildingArray& Array)
{
	if (Array.Owner)
	{
		Array.Owner->bListDirty = true;
	}
}

void FVLNetBuilding::PostReplicatedChange(const FVLNetBuildingArray& Array)
{
	if (Array.Owner)
	{
		Array.Owner->bListDirty = true;
	}
}

// ------------------------------------------------------------------------------------------------ the game state

AVLGameState::AVLGameState()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetNetUpdateFrequency(15.f);
	Buildings.Owner = this;
}

void AVLGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AVLGameState, Buildings);
	DOREPLIFETIME(AVLGameState, Kingdoms);
	DOREPLIFETIME(AVLGameState, Match);
	DOREPLIFETIME(AVLGameState, MusicSong);
	DOREPLIFETIME(AVLGameState, MusicStartedAt);
	DOREPLIFETIME(AVLGameState, bFogOfWar);
	DOREPLIFETIME(AVLGameState, ShipBuilds);
	DOREPLIFETIME(AVLGameState, DayBase);
	DOREPLIFETIME(AVLGameState, DayClockBase);
	DOREPLIFETIME(AVLGameState, DayScale);
}

void AVLGameState::BeginPlay()
{
	Super::BeginPlay();
	Buildings.Owner = this;
	bListDirty = true;
}

void AVLGameState::OnRep_Kingdoms()
{
}

void AVLGameState::OnRep_Match()
{
}

namespace
{
	float VLNetRound(float Value, float Step)
	{
		return FMath::RoundToFloat(Value / Step) * Step;
	}

	/** A building of the battle as the joining game is told of it. */
	void VLNetFromState(const FVLBuildingState& B, FVLNetBuilding& I)
	{
		const AActor* A = B.Actor.Get();
		const bool bSpawned = A && A->ActorHasTag(TEXT("Built"));
		I.Id = B.NetId;
		I.LevelActor = bSpawned ? nullptr : const_cast<AActor*>(A);
		I.Kind = uint8(B.Kind);
		I.Team = int8(B.Team);
		I.Mesh = B.Mesh;
		// (where it stands: a falling one is sinking into the ground, its place is where it stood)
		I.Location = (B.Collapse >= 0.f || B.bDestroyed || !A) ? B.Rest : A->GetActorLocation();
		I.Yaw = A ? VLNetRound(A->GetActorRotation().Yaw, 0.5f) : 0.f;
		I.Health = FMath::RoundToFloat(B.Health);
		I.MaxHealth = FMath::RoundToFloat(B.MaxHealth);
		I.Level = uint8(FMath::Clamp(B.Level, 0, 255));
		I.UpgradeLeft = B.UpgradeLeft < 0.f ? -1.f : VLNetRound(B.UpgradeLeft, 0.5f);
		I.UpgradeTotal = B.UpgradeTotal;
		I.Build = B.Build >= 1.f ? 1.f : FMath::Min(0.995f, VLNetRound(B.Build, 0.005f));
		I.Flags = (B.bDestroyed ? 1 : 0) | (B.bRepairing ? 2 : 0) | (B.bRuntime ? 4 : 0) | ((A && A->ActorHasTag(TEXT("Claim"))) ? 8 : 0)
			| ((A && A->ActorHasTag(TEXT("WasNeutral"))) ? 16 : 0) | (B.bHasRally ? 32 : 0) | (bSpawned ? 64 : 0) | (B.bForceAim ? 128 : 0);
		I.BuildersAt = uint8(FMath::Clamp(B.BuildersAt, 0, 255));
		I.Queue.Reset(B.Queue.Num());
		for (const FString& Q : B.Queue)
		{
			I.Queue.Add(VLNetKinds::ToByte(Q));
		}
		I.TrainClock = VLNetRound(B.TrainClock, 0.25f);
		I.Rally = B.Rally;
		I.PaidGold = B.Paid.Gold;
		I.PaidFood = B.Paid.Food;
		I.CornerBits = 0;
		for (int32 c = 0; c < 4; ++c)
		{
			I.CornerHealth[c] = FMath::RoundToFloat(B.CornerHealth[c]);
			I.CornerBits |= (B.bCornerDown[c] ? 1 : 0) << c;
			I.CornerBits |= (B.bCornerRepair[c] ? 1 : 0) << (4 + c);
		}
		I.CornerLevel = uint8(FMath::Clamp(B.CornerLevel, 0, 255));
		I.EngineNet = B.EngineNet;
		I.EngineAim = B.EngineAim;
		I.ForceAim = B.bForceAim ? B.ForceAim : FVector::ZeroVector;
	}
}

void AVLGameState::Push(UVLBattle& Battle)
{
	// the match and the two kingdoms: plain properties (the engine sends one only when it differs from what was sent)
	Match.State = uint8(Battle.State);
	Match.bBattle = Battle.bBattle;
	bFogOfWar = UVLFog::GetFogSetting();     // (the host's choice rules the joining game's fog)
	Match.Winner = int8(Battle.Winner);
	Match.Clock = FMath::FloorToInt(Battle.Clock);
	Match.bAbandoned = Battle.bAbandoned;
	for (int32 t = 0; t < 2; ++t)
	{
		const FVLKingdom& K = Battle.Kingdoms[t];
		FVLNetKingdom& N = Kingdoms[t];
		N.Gold = K.Gold;
		N.Food = K.Food;
		N.Recruited = K.Recruited;
		N.Lost = K.Lost;
		N.Killed = K.Killed;
		N.BuildingsLost = K.BuildingsLost;
		N.SpyCooldown = FMath::CeilToInt(Battle.SpyCooldownLeft[t]);
		N.JonathanWait = FMath::CeilToInt(Battle.JonathanWait[t]);
		N.Flags = (K.bHasCastle ? 1 : 0) | (Battle.bJonathanBought[t] ? 2 : 0) | (Battle.bJonathanCame[t] ? 4 : 0);
	}
	// the buildings: the fast array sends only the entries marked here
	TMap<int32, int32> Index;
	Index.Reserve(Buildings.Items.Num());
	for (int32 i = 0; i < Buildings.Items.Num(); ++i)
	{
		Index.Add(Buildings.Items[i].Id, i);
	}
	TSet<int32> Seen;
	FVLNetBuilding Now;
	for (const FVLBuildingState& B : Battle.Buildings)
	{
		if (B.NetId == 0 || !B.Actor.IsValid())
		{
			continue;
		}
		VLNetFromState(B, Now);
		Seen.Add(B.NetId);
		if (const int32* At = Index.Find(B.NetId))
		{
			FVLNetBuilding& Have = Buildings.Items[*At];
			if (!Have.SameAs(Now))
			{
				// (the entry's own replication ids stay as they are: only its fields are written)
				const int32 KeepId = Have.ReplicationID, KeepKey = Have.ReplicationKey, KeepArrayKey = Have.MostRecentArrayReplicationKey;
				Have = Now;
				Have.ReplicationID = KeepId;
				Have.ReplicationKey = KeepKey;
				Have.MostRecentArrayReplicationKey = KeepArrayKey;
				Buildings.MarkItemDirty(Have);
			}
		}
		else
		{
			FVLNetBuilding& Added = Buildings.Items.Add_GetRef(Now);
			Added.ReplicationID = INDEX_NONE;
			Added.ReplicationKey = INDEX_NONE;
			Added.MostRecentArrayReplicationKey = INDEX_NONE;
			Buildings.MarkItemDirty(Added);
		}
	}
	bool bRemoved = false;
	for (int32 i = Buildings.Items.Num() - 1; i >= 0; --i)
	{
		if (!Seen.Contains(Buildings.Items[i].Id))
		{
			Buildings.Items.RemoveAt(i);
			bRemoved = true;
		}
	}
	if (bRemoved)
	{
		Buildings.MarkArrayDirty();
	}
}

void AVLGameState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (World->GetNetMode() == NM_ListenServer)
	{
		// the host: this frame's arrows to the joining player, a packet's worth at a time
		if (AVLPlayerController* Remote = VLNet::RemoteController(this); Remote && Remote->ArrowsOut.Num() > 0)
		{
			const int32 Each = 20;
			for (int32 From = 0; From < Remote->ArrowsOut.Num() && From < 3 * Each; From += Each)
			{
				TArray<FVLNetArrow> Some;
				Some.Append(Remote->ArrowsOut.GetData() + From, FMath::Min(Each, Remote->ArrowsOut.Num() - From));
				Remote->ClientArrows(Some);
			}
			Remote->ArrowsOut.Reset();
		}
		return;
	}
	if (!VLNet::IsClient(this) || !World->HasBegunPlay())
	{
		return;
	}
	// ---- the joining player's game: the battle is filled from what the host sent
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* Construction = UVLConstruction::Get(this);
	if (!Battle || !Construction)
	{
		return;
	}
	// the match (first seen under way: this player is back after a dropped connection)
	if (!bMatchSeen)
	{
		bMatchSeen = true;
		bJoinedLate = Match.State != uint8(EVLMatch::Idle);
	}
	if (Match.State == uint8(EVLMatch::Playing) && Battle->State == EVLMatch::Idle)
	{
		if (bJoinedLate)
		{
			Battle->bNetGuardFormed = true;     // (their platoons are put back as they were, not a new king's guard)
			if (UVLCommand* Command = UVLCommand::Get(this))
			{
				Command->NetBeginRejoin();
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: back in the match under way (%d s played)"), Match.Clock);
		}
		Battle->State = EVLMatch::Playing;
		Battle->bBattle = Match.bBattle;
		Battle->Winner = -1;
		Battle->EndedAt = -1.0;
		Battle->Clock = float(Match.Clock);
		if (Match.bBattle)
		{
			Construction->ClearStartTrainers();     // (as the host did when the match began: the level's barracks and ranges go)
		}
		bListDirty = true;
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the match has started (%s)"), Match.bBattle ? TEXT("a battle") : TEXT("a sandbox"));
	}
	if (Battle->State == EVLMatch::Playing)
	{
		if (FMath::Abs(Battle->Clock - float(Match.Clock)) > 1.5f)
		{
			Battle->Clock = float(Match.Clock);
		}
		if (Match.State == uint8(EVLMatch::Ended))
		{
			Battle->State = EVLMatch::Ended;
			Battle->Winner = Match.Winner;
			Battle->bAbandoned = Match.bAbandoned;
			Battle->EndedAt = World->GetRealTimeSeconds();
			UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: match over, team %d wins%s: %s"), int32(Match.Winner), Match.bAbandoned ? TEXT(" (the other player left)") : TEXT(""),
				Match.Winner == UVLBattle::Mine() ? TEXT("VICTORY") : TEXT("DEFEAT"));
		}
	}
	// the kingdoms
	for (int32 t = 0; t < 2; ++t)
	{
		FVLKingdom& K = Battle->Kingdoms[t];
		const FVLNetKingdom& N = Kingdoms[t];
		if (Battle->State != EVLMatch::Idle)
		{
			if (N.Gold > K.Gold) { K.Pulse[0] = 1.f; }
			if (N.Food > K.Food) { K.Pulse[1] = 1.f; }
		}
		K.Gold = N.Gold;
		K.Food = N.Food;
		K.Recruited = N.Recruited;
		K.Lost = N.Lost;
		K.Killed = N.Killed;
		K.BuildingsLost = N.BuildingsLost;
		K.bHasCastle = (N.Flags & 1) != 0;
		Battle->SpyCooldownLeft[t] = float(N.SpyCooldown);
		Battle->JonathanWait[t] = float(N.JonathanWait);
		Battle->bJonathanBought[t] = (N.Flags & 2) != 0;
		Battle->bJonathanCame[t] = (N.Flags & 4) != 0;
	}
	// the buildings, once the match is on (before that the level's own stand as the level has them)
	PendingClock -= DeltaSeconds;
	if (Battle->State != EVLMatch::Idle && (bListDirty || PendingClock <= 0.f))
	{
		PendingClock = 0.5f;        // (and twice a second anyway: an entry whose level actor was not there yet)
		bListDirty = false;
		TSet<int32> Here;
		for (const FVLNetBuilding& I : Buildings.Items)
		{
			Here.Add(I.Id);
			const FVLNetBuilding* Was = Applied.Find(I.Id);
			if (Was && Was->SameAs(I))
			{
				continue;
			}
			if (Construction->NetApplyBuilding(I))
			{
				Applied.Add(I.Id, I);
			}
		}
		for (auto It = Applied.CreateIterator(); It; ++It)
		{
			if (!Here.Contains(It.Key()))
			{
				Construction->NetRemoveBuilding(It.Key());
				It.RemoveCurrent();
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------ hosting and joining

UVLNetSession* UVLNetSession::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	return Instance ? Instance->GetSubsystem<UVLNetSession>() : nullptr;
}

void UVLNetSession::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (GEngine)
	{
		NetFailHandle = GEngine->OnNetworkFailure().AddUObject(this, &UVLNetSession::OnNetworkFailure);
		TravelFailHandle = GEngine->OnTravelFailure().AddUObject(this, &UVLNetSession::OnTravelFailure);
	}
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UVLNetSession::OnPostLoadMap);
	if (GConfig)
	{
		// (a match this game left under way, the last time it ran: REJOIN is still offered)
		GConfig->GetString(MPSection, TEXT("Rejoin"), Rejoin, GGameUserSettingsIni);
	}
}

void UVLNetSession::SetRejoin(const FString& InRejoin)
{
	if (Rejoin == InRejoin)
	{
		return;
	}
	Rejoin = InRejoin;
	if (GConfig)
	{
		GConfig->SetString(MPSection, TEXT("Rejoin"), *Rejoin, GGameUserSettingsIni);
		if (!Rejoin.IsEmpty())
		{
			GConfig->SetString(MPSection, TEXT("LastAddress"), *Rejoin, GGameUserSettingsIni);     // (the Join field shows it)
		}
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: rejoin %s"), Rejoin.IsEmpty() ? TEXT("cleared") : *FString::Printf(TEXT("offered with %s"), *Rejoin));
}

FString UVLNetSession::RejoinTarget(const UWorld* World) const
{
	const UVLOnline* Online = UVLOnline::Get(World);
	return (Online && !Online->GetMatchCode().IsEmpty() && LastTravel.StartsWith(TEXT("[EOS:"))) ? Online->GetMatchCode() : LastTravel;
}

void UVLNetSession::TellGuestClosed(UWorld* World, const FString& Why)
{
	if (!World || World->GetNetMode() != NM_ListenServer)
	{
		return;
	}
	if (AVLPlayerController* Remote = VLNet::RemoteController(World))
	{
		Remote->ClientMatchClosed(Why);
		if (UNetConnection* Connection = Remote->GetNetConnection())
		{
			Connection->FlushNet();     // (sent now: the connection goes right after)
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the other player is told: %s"), *Why);
	}
}

void UVLNetSession::Deinitialize()
{
	if (GEngine)
	{
		GEngine->OnNetworkFailure().Remove(NetFailHandle);
		GEngine->OnTravelFailure().Remove(TravelFailHandle);
	}
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	Super::Deinitialize();
}

void UVLNetSession::Host(const UObject* WorldContext, int32 Map, bool bOnline)
{
	Note.Reset();
	SetRejoin(FString());
	bJoining = false;
	bLeaving = false;
	UGameplayStatics::SetGamePaused(WorldContext, false);
	if (!bOnline)
	{
		if (UVLOnline* Online = UVLOnline::Get(WorldContext))
		{
			Online->Cancel();       // (an online match half opened before: its code goes)
			Online->ForgetMatchCode();
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: hosting %s %s (version %s; this machine: %s)"), AVLHUD::MapName(Map), bOnline ? TEXT("online") : TEXT("on the home network"),
		*VLNet::Version(), *VLNet::LocalAddresses());
	// ?listen makes this game a listen server; ?MP=1 tells the game mode to wait for the other player before the match.
	// ?bIsLanMatch keeps the game's net driver (NetDriverEOS) on plain UDP sockets: a home-network host listens on
	// port 7777 whether or not this game is signed in to EOS. Without it, an online host listens on EOS P2P only.
	VLLoadingScreen::Travel(WorldContext, AVLHUD::MapPath(Map), bOnline ? TEXT("Match=1?MP=1?listen") : TEXT("Match=1?MP=1?listen?bIsLanMatch"));
}

bool UVLNetSession::Join(const UObject* WorldContext, const FString& Address, const FString& Shown)
{
	FString Where = Address.TrimStartAndEnd();
	if (Where.IsEmpty())
	{
		return false;
	}
	if (!Where.Contains(TEXT(":")))
	{
		Where += FString::Printf(TEXT(":%d"), VLNet::DefaultPort);
	}
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC)
	{
		return false;
	}
	Note.Reset();
	LastAddress = Shown.IsEmpty() ? Where : Shown;
	LastTravel = Where;
	if (UVLOnline* Online = UVLOnline::Get(WorldContext); Online && !Where.StartsWith(TEXT("[EOS:")))
	{
		Online->ForgetMatchCode();  // (a home-network match: no code)
	}
	bJoining = true;
	bLeaving = false;
	UGameplayStatics::SetGamePaused(WorldContext, false);
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: joining %s (version %s)"), *Where, *VLNet::Version());
	// (the host compares the version and refuses another: AVLGameMode::PreLogin)
	// (?VLId=: this install's token, so that the host gives a match's seat back to this game only: AVLGameMode::PreLogin)
	PC->ClientTravel(FString::Printf(TEXT("%s?VLVer=%s?VLId=%s"), *Where, *VLNet::Version(), *VLNet::PlayerToken()), TRAVEL_Absolute);
	return true;
}

void UVLNetSession::Leave(const UObject* WorldContext, const FString& Why)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || bLeaving)
	{
		return;
	}
	if (bJoining)
	{
		// still trying to reach a host: give up (the title screen is still up behind it)
		bJoining = false;
		Note = Why;
		if (GEngine)
		{
			GEngine->CancelAllPending();
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: stopped trying to join %s"), *LastAddress);
		return;
	}
	bLeaving = true;
	Note = Why;
	const UVLBattle* Battle = UVLBattle::Get(World);
	const bool bUnderWay = Battle && Battle->IsPlaying();
	if (VLNet::IsClient(World) && Why.IsEmpty() && bUnderWay)
	{
		// the joining player leaves a match under way on purpose (Quit to main menu): the match goes on, the host keeps
		// their side (AVLGameMode::Logout), and the title screen offers REJOIN with the same code
		SetRejoin(RejoinTarget(World));
		Note = TEXT("You left the match: REJOIN takes you back to your side");
	}
	else
	{
		SetRejoin(FString());       // (the host closed the match, or it is over)
	}
	if (UVLOnline* Online = UVLOnline::Get(World))
	{
		Online->CloseLobby();       // (the host's code: the match is over)
	}
	if (VLNet::IsClient(World))
	{
		// the host is told it was on purpose (its alert says "left" rather than "disconnected")
		if (AVLPlayerController* Mine = VLNet::LocalController(World))
		{
			Mine->ServerLeaving();
		}
	}
	// the host leaves: the match is over for both; the joining player is told why, before the connection goes
	TellGuestClosed(World, bUnderWay ? TEXT("The host ended the match") : TEXT("The host left the match"));
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: leaving the match%s%s"), Why.IsEmpty() ? TEXT("") : TEXT(": "), *Why);
	UGameplayStatics::SetGamePaused(World, false);
	// (opening a map on its own, without ?listen or an address, ends the connection: the title screen comes up)
	UGameplayStatics::OpenLevel(World, FName(*AVLHUD::MapPath(1)), true, FString());
}

void UVLNetSession::QuittingGame(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UVLBattle* Battle = UVLBattle::Get(World);
	if (!World || bLeaving)
	{
		return;
	}
	bLeaving = true;
	const bool bUnderWay = Battle && Battle->IsPlaying();
	if (World->GetNetMode() == NM_ListenServer)
	{
		TellGuestClosed(World, bUnderWay ? TEXT("The host ended the match") : TEXT("The host left the match"));
		if (UVLOnline* Online = UVLOnline::Get(World))
		{
			Online->CloseLobby();
		}
	}
	else if (VLNet::IsClient(World))
	{
		SetRejoin(bUnderWay ? RejoinTarget(World) : FString());     // (offered at the next start)
		if (AVLPlayerController* Mine = VLNet::LocalController(World))
		{
			Mine->ServerLeaving();
			if (UNetConnection* Connection = Mine->GetNetConnection())
			{
				Connection->FlushNet();
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: quitting the game in a match"));
}

bool UVLNetSession::SetMatchPaused(const UObject* WorldContext, bool bPause)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UVLBattle* Battle = UVLBattle::Get(World);
	if (!World || World->GetNetMode() != NM_ListenServer || !Battle || (bPause && !Battle->IsPlaying()))
	{
		return false;
	}
	if (UGameplayStatics::IsGamePaused(World) != bPause)
	{
		// (the engine's pause: the world settings' pauser replicates, so the joining game pauses too, and a game that
		// joins meanwhile comes in paused)
		UGameplayStatics::SetGamePaused(World, bPause);
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the host %s the match%s"), bPause ? TEXT("paused") : TEXT("resumed"),
			VLNet::RemoteController(World) ? TEXT("") : TEXT(" (the other player is away)"));
	}
	return true;
}

void UVLNetSession::OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error)
{
	UE_LOG(LogSovereignRealms, Warning, TEXT("multiplayer: network failure %s: %s"), ENetworkFailure::ToString(Type), *Error);
	if (bLeaving || (World && World->GetNetMode() == NM_ListenServer))
	{
		return;         // (the host's side of a player dropping is AVLGameMode::Logout)
	}
	// the joining side: back to the title screen (the engine travels there by itself), with what happened
	switch (Type)
	{
	case ENetworkFailure::FailureReceived:
		Note = Error.IsEmpty() ? FString(TEXT("The host refused the connection")) : Error;      // (PreLogin's message: another version, a full match)
		SetRejoin(FString());
		break;
	case ENetworkFailure::OutdatedClient:
	case ENetworkFailure::OutdatedServer:
		Note = TEXT("The two games are different versions: both need the same build");
		SetRejoin(FString());
		break;
	case ENetworkFailure::PendingConnectionFailure:
		// (with a message: the host's own refusal, another version, a full match or one that is over; without: nothing answered)
		Note = Error.IsEmpty() ? FString::Printf(TEXT("No game answered at %s"), *LastAddress) : Error;
		if (!Error.IsEmpty())
		{
			SetRejoin(FString());   // (refused: the match is over, or the seat is another player's)
		}
		break;
	case ENetworkFailure::ConnectionLost:
	case ENetworkFailure::ConnectionTimeout:
		Note = bJoining ? FString::Printf(TEXT("No game answered at %s"), *LastAddress) : FString(TEXT("The connection to the host was lost"));
		if (!bJoining)
		{
			// a match under way: the host keeps this player's side until the match ends (AVLGameMode::IsRejoinPending).
			// The title screen offers to go back in: the code (online) or the host's address, in the Join field
			const UWorld* InWorld = World ? World : (GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr);
			const UVLBattle* Battle = InWorld ? UVLBattle::Get(InWorld) : nullptr;
			if (Battle && Battle->IsPlaying())
			{
				SetRejoin(RejoinTarget(InWorld));
			}
			if (!Rejoin.IsEmpty())
			{
				Note = TEXT("The connection to the host was lost: REJOIN takes you back to your side");
			}
		}
		break;
	default:
		Note = FString::Printf(TEXT("The connection failed (%s)"), ENetworkFailure::ToString(Type));
		break;
	}
	bJoining = false;
}

void UVLNetSession::OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error)
{
	UE_LOG(LogSovereignRealms, Warning, TEXT("multiplayer: travel failure %s: %s"), ETravelFailure::ToString(Type), *Error);
	if (bJoining)
	{
		Note = FString::Printf(TEXT("Could not join %s (%s)"), *LastAddress, ETravelFailure::ToString(Type));
		bJoining = false;
	}
}

void UVLNetSession::OnPostLoadMap(UWorld* World)
{
	bLeaving = false;
	if (VLNet::IsClient(World))
	{
		bJoining = false;       // (in: the host's level is up)
		SetRejoin(FString());
	}
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	// vl.Host <map> / vl.Join <address> / vl.Leave: the menu's Multiplayer screen, for scripts and the ~ console
	FAutoConsoleCommandWithWorldAndArgs CmdVLHost(TEXT("vl.Host"), TEXT("vl.Host [realm|realmv2|realmv3|highlands]: host a multiplayer match on that map (a listen server on port 7777); the match starts when the other player has joined"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLNetSession* Session = UVLNetSession::Get(World))
			{
				Session->Host(World, AVLHUD::MapByName(Args.Num() > 0 ? Args[0] : FString(TEXT("realmv3"))));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdVLJoin(TEXT("vl.Join"), TEXT("vl.Join <address[:port]>: join the multiplayer match hosted at that address (port 7777 unless given)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLNetSession* Session = UVLNetSession::Get(World))
			{
				if (!Session->Join(World, Args.Num() > 0 ? Args[0] : FString(TEXT("127.0.0.1"))))
				{
					UE_LOG(LogSovereignRealms, Warning, TEXT("vl.Join: no address"));
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdVLNetPause(TEXT("vl.NetPause"), TEXT("vl.NetPause [1|0]: the host pauses (1, the default) or resumes (0) the whole multiplayer match"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLNetSession* Session = UVLNetSession::Get(World);
			if (!Session || !Session->SetMatchPaused(World, Args.Num() == 0 || Args[0] != TEXT("0")))
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("vl.NetPause: only the host of a match under way pauses it"));
			}
		}));

#if !UE_BUILD_SHIPPING
	FAutoConsoleCommandWithWorldAndArgs CmdVLNetPlayerId(TEXT("vl.NetPlayerId"), TEXT("vl.NetPlayerId <text>: (tests) this game says it is another player when it joins next (as -VLPlayerId=)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			if (Args.Num() > 0 && !Args[0].IsEmpty())
			{
				GPlayerToken = Args[0];
				UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: this game's player token is now a test one"));
			}
		}));
#endif

	FAutoConsoleCommandWithWorldAndArgs CmdVLLeave(TEXT("vl.Leave"), TEXT("vl.Leave: leave the multiplayer match (the host: ends it for both)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UVLNetSession* Session = UVLNetSession::Get(World))
			{
				Session->Leave(World);
			}
		}));

	// vl.NetDump <name>: what this game holds of the match, one line a unit / building / kingdom, sorted, to
	// Saved/<name>.txt. Run in both games of a multiplayer match and compare the two files (Tools/windows/mp_test.ps1).
	FAutoConsoleCommandWithWorldAndArgs CmdVLNetDump(TEXT("vl.NetDump"), TEXT("vl.NetDump <name>: write this game's view of the match (units, buildings, kingdoms) to Saved/<name>.txt, for comparing the host's with the joining game's"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLBattle* Battle = UVLBattle::Get(World);
			if (!World || !Battle || Args.Num() == 0)
			{
				return;
			}
			TArray<FString> Lines;
			for (const AVLKing* U : Battle->AllUnits())
			{
				if (!U || U->bAmbient)
				{
					continue;
				}
				const FVector F = U->GetFeet();
				// played: a player's pawn (the host: either player's; the joining game: its own); aboard: on a troop ship;
				// shots: arrows loosed (the host's count; the joining game's copy looses none of its own)
				// platoon: in this game's platoons (its own player's), 0-based, -1 none; doing: what the selection panel says
				const UVLArcherCombat* Bow = UVLArcherCombat::For(const_cast<AVLKing*>(U), false);
				const UVLCommand* Command = UVLCommand::Get(World);
				const FString Doing = Command && U->Team == UVLBattle::Mine() ? Command->DescribeOrders({ const_cast<AVLKing*>(U) }).Replace(TEXT(" "), TEXT("_")) : FString();
				Lines.Add(FString::Printf(TEXT("unit team=%d name=%s kind=%s alive=%d health=%.0f x=%.0f y=%.0f z=%.0f played=%d aboard=%d shots=%d platoon=%d doing=%s"), U->Team, *U->GetDisplayName().Replace(TEXT(" "), TEXT("_")), *U->GetKind(),
					U->IsAlive() ? 1 : 0, U->GetHealth(), F.X, F.Y, F.Z, Cast<APlayerController>(U->GetController()) ? 1 : 0, Cast<AVLTroopShip>(U->GarrisonIn.Get()) ? 1 : 0, Bow ? Bow->GetShots() : 0,
					Command ? Command->PlatoonIndexOf(U) : -1, Doing.IsEmpty() ? TEXT("-") : *Doing));
			}
			if (const UVLFleet* Fleet = UVLFleet::Get(World))
			{
				int32 N[2] = { 0, 0 };
				for (const TWeakObjectPtr<AVLTroopShip>& W : Fleet->GetShips())
				{
					if (const AVLTroopShip* Ship = W.Get())
					{
						TArray<AVLKing*> In;
						Ship->GetAboard(In);
						const FVector At = Ship->GetActorLocation();
						const int32 T = FMath::Clamp(Ship->GetTeam(), 0, 1);
						Lines.Add(FString::Printf(TEXT("ship team=%d n=%d x=%.0f y=%.0f yaw=%.0f landed=%d sailing=%d aboard=%d health=%.0f"), T, N[T]++, At.X, At.Y, Ship->GetActorRotation().Yaw,
							Ship->IsLanded() ? 1 : 0, Ship->IsSailing() ? 1 : 0, In.Num(), Ship->GetHealth()));
					}
				}
			}
			if (const AVLGameMode* GM = AVLGameMode::Local(World))
			{
				// the song this game plays and how far into it (seconds), and the host's word of it (AVLGameState)
				const AVLGameState* Net = VLNet::State(World);
				Lines.Add(FString::Printf(TEXT("music %s net=%d netpos=%.1f"), *GM->DescribeSongForNet(), Net ? Net->MusicSong : -1,
					Net && Net->MusicSong >= 0 ? Net->GetServerWorldTimeSeconds() - Net->MusicStartedAt : 0.0));
			}
			for (const FVLBuildingState& B : Battle->GetBuildings())
			{
				const AActor* A = B.Actor.Get();
				const FVector At = A ? B.Rest : FVector::ZeroVector;
				Lines.Add(FString::Printf(TEXT("building id=%03d team=%d kind=%s level=%d alive=%d health=%.0f build=%.2f queue=%d x=%.0f y=%.0f"), B.NetId, B.Team, VLRules::Name(B.Kind), B.Level,
					B.IsAlive() ? 1 : 0, B.Health, B.Build, B.Queue.Num(), At.X, At.Y));
			}
			for (int32 t = 0; t < 2; ++t)
			{
				const FVLKingdom& K = Battle->GetKingdom(t);
				Lines.Add(FString::Printf(TEXT("kingdom team=%d gold=%d food=%d recruited=%d lost=%d killed=%d buildingslost=%d pop=%d"), t, K.Gold, K.Food, K.Recruited, K.Lost, K.Killed, K.BuildingsLost,
					Battle->GetPopulation(t)));
			}
			Lines.Sort();
			Lines.Insert(FString::Printf(TEXT("match state=%d winner=%d clock=%d mine=%d"), int32(Battle->GetState()), Battle->GetWinner(), FMath::FloorToInt(Battle->GetClock()), UVLBattle::Mine()), 0);
			const FString Path = FPaths::ProjectSavedDir() / (FPaths::GetBaseFilename(Args[0]) + TEXT(".txt"));
			FFileHelper::SaveStringArrayToFile(Lines, *Path);
			UE_LOG(LogSovereignRealms, Log, TEXT("net dump: %d lines to %s"), Lines.Num(), *Path);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdVLNet(TEXT("vl.Net"), TEXT("vl.Net: log the multiplayer state of this game (host or joining, the players, the match, the building list)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const UVLBattle* Battle = UVLBattle::Get(World);
			const AVLGameState* Net = VLNet::State(World);
			if (!World || !Battle)
			{
				return;
			}
			int32 Players = 0;
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				++Players;
			}
			const AVLGameMode* GM = AVLGameMode::Local(World);
			UE_LOG(LogSovereignRealms, Log, TEXT("net: %s, version %s, my team %d, %d player controller(s), match state %d, clock %.0f, %d buildings here, %d in the list, %d units, paused %d, rejoin pending %d"),
				World->GetNetMode() == NM_Client ? TEXT("joining game") : (World->GetNetMode() == NM_ListenServer ? TEXT("host") : TEXT("single player")), *VLNet::Version(),
				UVLBattle::Mine(), Players, int32(Battle->GetState()), Battle->GetClock(), Battle->GetBuildings().Num(), Net ? Net->Buildings.Items.Num() : 0, Battle->AllUnits().Num(),
				World->IsPaused() ? 1 : 0, GM && GM->IsRejoinPending() ? 1 : 0);
		}));
}
