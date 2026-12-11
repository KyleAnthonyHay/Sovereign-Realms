// A unit in a multiplayer match (VLNet.h): what of it replicates, and how the joining player's game shows its copy.

#include "VLKing.h"
#include "SovereignRealms.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLLoadingScreen.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "Containers/Ticker.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

void AVLKing::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AVLKing, Team);
	DOREPLIFETIME_CONDITION(AVLKing, UnitKind, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AVLKing, DisplayName, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AVLKing, bTowerGuard, COND_InitialOnly);
	DOREPLIFETIME(AVLKing, Stance);
	DOREPLIFETIME(AVLKing, Health);
	DOREPLIFETIME(AVLKing, bDead);
	DOREPLIFETIME(AVLKing, NetSwing);
	DOREPLIFETIME(AVLKing, NetBow);
	DOREPLIFETIME(AVLKing, NetBowTarget);
	DOREPLIFETIME(AVLKing, NetBowAim);
	DOREPLIFETIME(AVLKing, NetFlags);
	DOREPLIFETIME(AVLKing, NetGarrison);
	DOREPLIFETIME(AVLKing, NetPlatoon);
	DOREPLIFETIME(AVLKing, NetOrders);
	// Hidden is each game's own business: the fog of war hides the OTHER side's units from this game's player
	// (UVLFog::SetHiddenByFog), which must not hide them in the game of the player who owns them.
	DISABLE_REPLICATED_PRIVATE_PROPERTY(AActor, bHidden);
}

void AVLKing::PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker)
{
	Super::PreReplication(ChangedPropertyTracker);
	// the host: what the joining game shows of this unit, from how it stands now
	uint8 Flags = 0;
	Flags |= bAutoWalk ? 1 : 0;
	Flags |= (bAutoWalk && bAutoRun) ? 2 : 0;
	Flags |= bArmed ? 4 : 0;
	Flags |= bHoldOrder ? 8 : 0;
	Flags |= UVLBuilderWork::IsAtWork(this) ? 16 : 0;
	NetFlags = Flags;
	int32 Tower = 0;
	if (const AActor* In = GarrisonIn.Get())
	{
		if (const UVLBattle* Battle = UVLBattle::Get(this))
		{
			Tower = Battle->NetIdOf(In);
		}
	}
	NetGarrison = Tower;
	// what it is doing, for the joining player's screen (only that player's units: the host's own need none)
	if (Team != UVLBattle::Player && VLNet::IsHost(this))
	{
		if (const UVLCommand* Command = UVLCommand::Get(this))
		{
			Command->NetFillOrders(this, NetOrders);
		}
	}
	if (BowCombat)
	{
		BowCombat->NetFill(this);
	}
	if (SiegeCombat)
	{
		SiegeCombat->NetFill(this);     // (a catapult: its shots' count and where the last one lands, in the bow's words)
	}
}

bool AVLKing::IsRemotelyPlayed() const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	return PC && HasAuthority() && !PC->IsLocalController();
}

void AVLKing::PawnClientRestart()
{
	Super::PawnClientRestart();
	// the joining player's game: this is the unit its player plays (BeginPlay's set-up for the player's unit, which
	// had no controller yet when this copy began play)
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController())
	{
		return;
	}
	SetRigInstanced(false);
	EnsureCameraRig();
	Camera->SetFieldOfView(CameraFOV);
	PC->SetControlRotation(FRotator(HeroPitch(Zoom), CamYaw, 0.f));
	FInputModeGameAndUI Mode;
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Mode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	if (PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->ViewPitchMin = -80.f;
		PC->PlayerCameraManager->ViewPitchMax = 10.f;
	}
	bCursorModeSet = false;
	UpdateOverviewCamera(0.f, true);
	RefreshSilhouette();
	WakeRigPosers();
	if (IsNetCopy())
	{
		bNetHeroSent = true;        // (the host starts it in the hero view, as this game does)
		NetPaceSent = -1.f;
		SetHeroMode(bHeroMode && !bDead);
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(PC); Mine && Mine->bCastlePending && !(bTroop && bDead))
		{
			Mine->bCastlePending = false;
			ShowCastle(Mine->CastlePendingAt);      // (the unit played fell: the host's word came before the king did)
		}
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(PC); Mine && !Mine->bNetReady)
		{
			// the level is up and the unit is in hand: the host may start the match. Once this game's loading runner
			// is down (the world warmed up behind it: VLLoadingScreen), so the match starts smooth on both screens.
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak = TWeakObjectPtr<AVLPlayerController>(Mine)](float)
			{
				AVLPlayerController* Ready = Weak.Get();
				if (!Ready || Ready->bNetReady)
				{
					return false;
				}
				if (VLLoadingScreen::IsLoading())
				{
					return true;
				}
				Ready->bNetReady = true;
				Ready->ServerReady();
				return false;
			}));
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: playing %s (team %d)"), *DisplayName, Team);
	}
}

void AVLKing::NetAskControlOf(AVLKing* Unit)
{
	AVLPlayerController* Mine = Cast<AVLPlayerController>(GetController());
	if (!Mine || !Unit || Unit == this || Unit->Team != Team || Unit->bAmbient || Unit->bTowerGuard || (Unit->IsDead() && Unit->IsTroop()))
	{
		return;
	}
	// the new one looks the way this one did (its copy here: its camera is this game's), and is played in the hero
	// view once it is this game's pawn (PawnClientRestart)
	Unit->CamYaw = CamYaw;
	Unit->HomeYaw = HomeYaw;
	Unit->Zoom = Zoom;
	Unit->OverviewYaw = OverviewYaw;
	Unit->OverviewZoom = OverviewZoom;
	Unit->bHeroMode = !Unit->IsDead();
	Mine->ServerTakeControl(Unit);
	// the one taken leads its platoon, and the platoon's idle members fall in behind it (this game's platoons: the
	// Follow orders go to the host)
	if (UVLCommand* Command = UVLCommand::Get(this); Command && Unit->IsHero())
	{
		Command->MakeLeader(Unit, !Unit->bFollowMeHeld);     // (only a hero leads and calls: 2026-12-07)
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: asking the host to play %s"), *Unit->GetDisplayName());
}

void AVLKing::NetFinishOrder(bool bArrived, bool bStopped)
{
	// the other machine says the walk is over: nothing is sent back
	const TGuardValue<bool> Quiet(bNetQuiet, true);
	if (bStopped)
	{
		StopOrder();
	}
	else if (HasAuthority())
	{
		FinishOrder(bArrived);      // (the host: what follows the order, the next leg of its pathway)
	}
	else
	{
		StopOrder();
	}
}

void AVLKing::OnRep_NetSwing()
{
	if (NetSwing == NetSwingSeen)
	{
		return;
	}
	NetSwingSeen = NetSwing;
	if (Cast<APlayerController>(GetController()) && bHeroMode)
	{
		return;         // (this game's own player swung it: shown already, the host's echo is not shown again)
	}
	bArmed = true;
	bAttackQueued = false;
	Draw = 1.f;
	StartSwing(NetSwing & 3);
}

void AVLKing::OnRep_NetFlags()
{
	const bool bMineInHand = Cast<APlayerController>(GetController()) && bHeroMode;
	if (!bMineInHand)
	{
		bArmed = (NetFlags & 4) != 0;
	}
	bHoldOrder = (NetFlags & 8) != 0;
	if (UVLBuilderWork* W = UVLBuilderWork::For(this, false))
	{
		W->NetMirror(W->GetJob(), W->GetTasks(), (NetFlags & 16) != 0);
	}
}

void AVLKing::OnRep_NetOrders()
{
	// a Builder: its job and queue, for its row of the list and its way on the map (its work is the host's)
	if (UVLBuilderWork::IsBuilder(this))
	{
		if (UVLBuilderWork* W = UVLBuilderWork::For(this, true))
		{
			TArray<UVLBuilderWork::FTask> Tasks;
			for (const FVLNetOrderItem& I : NetOrders.Tasks)
			{
				UVLBuilderWork::FTask& T = Tasks.AddDefaulted_GetRef();
				T.bMove = (I.Bits & 4) != 0;
				T.bRun = (I.Bits & 2) != 0;
				T.Point = I.Ground;
				T.Building = VLNet::FromRef(this, I.Target);
			}
			W->NetMirror(VLNet::FromRef(this, NetOrders.Job), Tasks, (NetFlags & 16) != 0);
		}
	}
}

void AVLKing::OnRep_NetBow()
{
	if (UVLArcherCombat* Bow = UVLArcherCombat::For(this, false))
	{
		Bow->SetComponentTickEnabled(true);     // (its copy of the shot follows: UVLArcherCombat::NetMirror)
	}
	if (UVLCatapultCombat* Siege = UVLCatapultCombat::For(this, false))
	{
		Siege->NetMirror(this);                 // (a catapult's copy: it winds and looses as the host's does)
	}
}

void AVLKing::OnRep_NetGarrison()
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	GarrisonIn = (Battle && NetGarrison != 0) ? Battle->NetBuilding(NetGarrison) : nullptr;
}

void AVLKing::OnRep_Team()
{
	RefreshSilhouette();
}

void AVLKing::NetEase(float Dt, FVector& OutShift, FQuat& OutTurn)
{
	OutShift = FVector::ZeroVector;
	OutTurn = FQuat::Identity;
	if (Cast<APlayerController>(GetController()))
	{
		return;         // (this game's own unit: predicted, it is where it is)
	}
	UCharacterMovementComponent* Move = GetCharacterMovement();
	// the capsule is put where each update says; the movement component keeps the offset the engine would give a
	// skeletal mesh to hide that jump (network smoothing). The voxel figure is not that mesh, so it is applied here.
	if (Move && Move->HasPredictionData_Client())
	{
		if (const FNetworkPredictionData_Client_Character* Client = Move->GetPredictionData_Client_Character())
		{
			OutShift = GetActorQuat().UnrotateVector(Client->MeshTranslationOffset);
		}
	}
	// the turn: the host's yaw arrives in steps, the figure follows it smoothly
	const float Yaw = GetActorRotation().Yaw;
	if (!bNetYawSet)
	{
		bNetYawSet = true;
		NetYawShown = Yaw;
	}
	const float Off = FMath::FindDeltaAngleDegrees(NetYawShown, Yaw);
	const float Step = FMath::Clamp(Off, -620.f * Dt, 620.f * Dt);
	NetYawShown = FRotator::NormalizeAxis(NetYawShown + (FMath::Abs(Off) > 120.f ? Off : Step));
	OutTurn = FQuat(FVector::UpVector, FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(Yaw, NetYawShown)));
}
