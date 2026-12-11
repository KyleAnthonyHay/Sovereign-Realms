#include "VLArcherCombat.h"
#include "VLBattle.h"
#include "SovereignRealms.h"
#include "VLArrow.h"
#include "VLCharacterData.h"
#include "VLCommand.h"
#include "VLGrid.h"
#include "VLHUD.h"
#include "VLKing.h"
#include "VLPlayerController.h"
#include "VLSwordsmanCombat.h"
#include "VLTroopShip.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"

namespace
{
	/** Alt / Option, Ctrl or Cmd held: a left click is a command to the selection, not the bow's. */
	bool CommandModifier(const APlayerController* PC)
	{
		return PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt) || PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl)
			|| PC->IsInputKeyDown(EKeys::LeftCommand) || PC->IsInputKeyDown(EKeys::RightCommand);
	}

	TAutoConsoleVariable<int32> CVarBowFromView(TEXT("vl.Arrow.FromView"), 1, TEXT("1: in first person the player's arrow is launched from his view model's bow, straight for the crosshair's point; 0: from his figure's hands"));

	/** The most a joining player's first-person launch point may be from his unit (cm): beside his eyes. */
	constexpr float ViewLaunchReach = 300.f;
}

namespace
{
	bool ArcherLogOn()
	{
		static const IConsoleVariable* Log = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.ArcherLog"));
		return Log && Log->GetInt() != 0;
	}

	float ArcherSmooth(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	/** Axes for a bow: Z along it, X towards its string (made square to Z). Two of these give the turn between them. */
	FQuat ArcherFrame(const FVector& Along, const FVector& ToString)
	{
		return FRotationMatrix::MakeFromZX(Along, ToString).ToQuat();
	}

	/** An arm of two rigid pieces from the shoulder: the turns (world) of the upper arm and of the forearm that bring
	 *  the end of the forearm (the fist) to Target, as near as the arm reaches, the elbow out towards Pole.
	 *  Upper / Fore: shoulder -> elbow and elbow -> fist in the rest pose, in the frame the arm hangs from (Base). */
	void ArcherSolveArm(const FVector& Shoulder, const FQuat& Base, const FVector& Upper, const FVector& Fore, const FVector& Target, const FVector& Pole,
		FQuat& OutUpper, FQuat& OutFore)
	{
		const float L1 = FMath::Max(Upper.Size(), 1.f), L2 = FMath::Max(Fore.Size(), 1.f);
		const FVector To = Target - Shoulder;
		const float D = FMath::Clamp(float(To.Size()), FMath::Abs(L1 - L2) + 0.5f, L1 + L2 - 0.5f);
		const FVector Dir = To.GetSafeNormal(UE_SMALL_NUMBER, Base.GetForwardVector());
		const float CosA = FMath::Clamp((L1 * L1 + D * D - L2 * L2) / (2.f * L1 * D), -1.f, 1.f);
		const float SinA = FMath::Sqrt(FMath::Max(0.f, 1.f - CosA * CosA));
		const FVector Side = (Pole - Dir * FVector::DotProduct(Pole, Dir)).GetSafeNormal(UE_SMALL_NUMBER, Base.GetRightVector());
		const FVector Elbow = Shoulder + Dir * (L1 * CosA) + Side * (L1 * SinA);
		const FVector Fist = Shoulder + Dir * D;
		OutUpper = FQuat::FindBetweenNormals(Base.RotateVector(Upper / L1), (Elbow - Shoulder).GetSafeNormal()) * Base;
		OutFore = FQuat::FindBetweenNormals(OutUpper.RotateVector(Fore / L2), (Fist - Elbow).GetSafeNormal()) * OutUpper;
	}

	/** Minecraft's three pulling models as a draw (UVLArcherCombat::DrawStages): how far back the string is, 0..1, at
	 *  P of the pull's time: the first stage as the pull starts, the second at 0.65, the last at 0.9. */
	float ArcherStagedDraw(float P)
	{
		float V = 0.45f * ArcherSmooth(P / 0.2f);
		V = FMath::Lerp(V, 0.78f, ArcherSmooth((P - 0.65f) / 0.12f));
		return FMath::Lerp(V, 1.f, ArcherSmooth((P - 0.9f) / 0.1f));
	}

	bool ArcherInHands(const AVLKing* Unit)
	{
		return Unit && Unit->IsHeroMode() && Cast<APlayerController>(Unit->GetController()) != nullptr;
	}

	const TCHAR* ArcherPhaseName(int32 Phase)
	{
		static const TCHAR* Names[6] = { TEXT("rest"), TEXT("reach"), TEXT("nock"), TEXT("draw"), TEXT("hold"), TEXT("loose") };
		return Names[FMath::Clamp(Phase, 0, 5)];
	}
}

UVLArcherCombat::UVLArcherCombat()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

bool UVLArcherCombat::CanFight(const AVLKing* Unit)
{
	return Unit && Unit->IsTroop() && Unit->IsRanged();
}

UVLArcherCombat* UVLArcherCombat::For(AVLKing* Unit, bool bCreate)
{
	if (!Unit)
	{
		return nullptr;
	}
	// (B: the unit remembers its component, and that it has been looked for: no component search per call)
	UVLArcherCombat* Combat = Unit->BowCombat;
	if (!Combat && !(Unit->CompLooked & 2))
	{
		Combat = Unit->FindComponentByClass<UVLArcherCombat>();
		Unit->BowCombat = Combat;
		Unit->CompLooked |= 2;
	}
	if (!Combat && bCreate && CanFight(Unit))
	{
		Combat = NewObject<UVLArcherCombat>(Unit, TEXT("ArcherCombat"));
		Combat->RegisterComponent();
		Combat->AddTickPrerequisiteActor(Unit);     // the figure is posed first (AVLKing::Animate), then the bow arm
		Unit->BowCombat = Combat;
	}
	return Combat;
}

int32 UVLArcherCombat::OrderAttack(const TArray<AVLKing*>& Units, AActor* InTarget, bool bRun)
{
	int32 Ordered = 0;
	for (AVLKing* U : Units)
	{
		if (!InTarget || !CanFight(U) || ArcherInHands(U))
		{
			continue;
		}
		if (UVLArcherCombat* Combat = For(U))
		{
			// An attack takes the place of the walk she is on (as a swordsman's does: its route to the foe replaces
			// it). Left walking, TickOrders took the walk for another order and dropped the attack, every quarter of
			// a second: an archer on an attack-move walked on to its end before she shot. (Not one on her way up a
			// tower: that walk is the tower's.)
			if (U->HasOrder() && !U->IsGarrisoned() && !U->PendingGarrison.IsValid())
			{
				U->StopOrder();
			}
			// (holding her ground in a fight of her own: she shoots from where she stands, never walks into range)
			const UVLCommand* Command = UVLCommand::Get(U);
			const bool bStay = Command && Command->bOwnFight && U->IsHolding();
			if (!Combat->Defer(InTarget, bRun, bStay))
			{
				Combat->Begin(InTarget, bRun);
				Combat->bStayPut = bStay;
			}
			++Ordered;
		}
	}
	return Ordered;
}

int32 UVLArcherCombat::OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground, bool bRun, AActor* On)
{
	int32 Ordered = 0;
	for (AVLKing* U : Units)
	{
		if (!CanFight(U) || ArcherInHands(U))
		{
			continue;
		}
		if (UVLArcherCombat* Combat = For(U))
		{
			Combat->BeginGround(Ground, -1, bRun, On);      // (until another order: the owner, 2026-12-10)
			++Ordered;
		}
	}
	return Ordered;
}

bool UVLArcherCombat::Defer(AActor* InTarget, bool bRun, bool bStay)
{
	// PROTECT A SHOT UNDER WAY (the owner, 2026-11-30): an arrow reached for, nocked, drawn or held on a target that
	// still stands is loosed at it; the new target is taken up the moment it has left the string (TickComponent). Asked
	// again meanwhile, the latest wins. Her beat (ReadyAt) is not touched either way.
	const UVLBattle* Battle = UVLBattle::Get(this);
	const AActor* Drawn = ShotAt.Get();
	if (bHands || !InTarget || !Drawn || InTarget == Drawn || !ShotUnderway() || (Battle && !Battle->IsAlive(Drawn)))
	{
		Pending = nullptr;
		return false;
	}
	if (ArcherLogOn() && Pending.Get() != InTarget)
	{
		const AVLKing* Unit = Cast<AVLKing>(GetOwner());
		UE_LOG(LogSovereignRealms, Log, TEXT("%s looses her arrow at %s before she takes up %s"), Unit ? *Unit->GetDisplayName() : TEXT("?"), *Drawn->GetName(), *InTarget->GetName());
	}
	Pending = InTarget;
	bPendingRun = bRun;
	bPendingStay = bStay;
	SetComponentTickEnabled(true);
	return true;
}

void UVLArcherCombat::TakePending(AVLKing* Unit)
{
	AActor* Next = Pending.Get();
	Pending = nullptr;
	if (!Next || !Unit)
	{
		return;
	}
	if (bApproaching && Unit->HasOrder() && !Unit->IsGarrisoned() && !Unit->PendingGarrison.IsValid())
	{
		Unit->StopOrder();          // (her walk into range of the old one: the new one's takes its place)
	}
	Begin(Next, bPendingRun);
	bStayPut = bPendingStay;
}

void UVLArcherCombat::Begin(AActor* InTarget, bool bRun)
{
	SetComponentTickEnabled(true);      // (it rests, unticked, while there is nothing for it to do: TickComponent)
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	bFresh = Now - LastFightAt > FreshFightSeconds && Now - LastShotAt > FreshFightSeconds;
	Pending = nullptr;
	bStayPut = false;
	Mode = InTarget ? EMode::Actor : EMode::None;
	Target = InTarget;
	ShotsLeft = -1;
	ShotScatter = FVector::ZeroVector;
	bOrderRun = bRun;
	bEngaged = false;
	bApproaching = false;
	Approaches = 0;
	Repositions = 0;
	SearchAgainAt = 0.0;
	bWaitLogged = false;
}

void UVLArcherCombat::BeginGround(const FVector& Ground, int32 InShots, bool bRun, AActor* On)
{
	SetComponentTickEnabled(true);
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	bFresh = Now - LastFightAt > FreshFightSeconds && Now - LastShotAt > FreshFightSeconds;
	Pending = nullptr;
	Mode = EMode::Ground;
	Target = nullptr;
	GroundTarget = Ground;
	GroundOn = On;
	ShotsLeft = InShots < 0 ? -1 : FMath::Max(InShots, 1);
	ShotScatter = FVector::ZeroVector;
	bOrderRun = bRun;
	bEngaged = false;
	bApproaching = false;
	Approaches = 0;
	Repositions = 0;
	SearchAgainAt = 0.0;
	bWaitLogged = false;
}

void UVLArcherCombat::Stop()
{
	if (bInternalOrder)
	{
		return;
	}
	Pending = nullptr;
	if (Mode == EMode::None)
	{
		return;
	}
	if (ArcherLogOn())
	{
		const AVLKing* Unit = Cast<AVLKing>(GetOwner());
		UE_LOG(LogSovereignRealms, Log, TEXT("%s stops shooting (%d arrows loosed)"), Unit ? *Unit->GetDisplayName() : TEXT("?"), Shots);
	}
	Mode = EMode::None;
	Target = nullptr;
	GroundOn = nullptr;
	bEngaged = false;
	bApproaching = false;
}

void UVLArcherCombat::SetMoveTarget(AActor* Foe)
{
	if (Foe && Foe != MoveTarget.Get())
	{
		// (a fight taken up fresh: she sees it, then reaches for an arrow. Already shooting: her beat goes on)
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (Now - LastFightAt > FreshFightSeconds && Now - LastShotAt > FreshFightSeconds)
		{
			ReadyAt = FMath::Max(ReadyAt, Now + FMath::FRandRange(0.1f, 0.5f));
		}
		if (ArcherLogOn())
		{
			const AVLKing* Unit = Cast<AVLKing>(GetOwner());
			UE_LOG(LogSovereignRealms, Log, TEXT("%s shoots back at %s as she walks"), Unit ? *Unit->GetDisplayName() : TEXT("?"), *Foe->GetName());
		}
	}
	MoveTarget = Foe;
	if (Foe)
	{
		SetComponentTickEnabled(true);
	}
}

void UVLArcherCombat::LetDown()
{
	// let the string down: no shot, and the right button does nothing more until it has been let go
	bLocked = false;
	bLetDown = true;
	bWantDraw = false;
	bLooseQueued = false;
	bLooseNow = false;
}

void UVLArcherCombat::StartBash()
{
	if (Phase != EPhase::Rest || BashTime >= 0.f || bWantDraw || bLooseQueued)
	{
		return;
	}
	BashTime = 0.f;             // a blow with the bow
	SetComponentTickEnabled(true);
	bBashLanded = false;
	if (UVLArrows* Arrows = UVLArrows::Get(this))
	{
		if (const AActor* Owner = GetOwner())
		{
			Arrows->PlaySwish(Owner->GetActorLocation() + Owner->GetActorForwardVector() * 60.f);
		}
	}
}

void UVLArcherCombat::LeftButton()
{
	SetComponentTickEnabled(true);
	if (bLocked)
	{
		LetDown();                  // a second click on a locked draw: the string comes down, no shot
	}
	else if (bWasHeld || (bWantDraw && Phase != EPhase::Rest))
	{
		bLocked = true;             // the draw stays, whatever the right button does, until the next right press looses it
	}
	else
	{
		StartBash();
	}
}

void UVLArcherCombat::Bash(AVLKing* Unit)
{
	UVLCommand* Command = UVLCommand::Get(Unit);
	UVLArrows* Arrows = UVLArrows::Get(Unit);
	if (!Command || !Arrows)
	{
		return;
	}
	const FVector Me = Unit->GetActorLocation(), Ahead = Unit->GetActorForwardVector();
	TArray<AActor*> Dummies;
	Command->GetDummies(Dummies);
	int32 Struck = 0;
	for (AActor* Dummy : Dummies)
	{
		FVector To = Dummy->GetActorLocation() - Me;
		To.Z = 0.f;
		if (To.Size() <= BashReach && FVector::DotProduct(To.GetSafeNormal(), Ahead) > 0.3f)
		{
			Arrows->BashDummy(Dummy, To, BashWobble, BashDamage, Unit);
			++Struck;
		}
	}
	// a foe in front of her takes the blow
	if (UVLBattle* Battle = UVLBattle::Get(Unit))
	{
		FVLUnits Near;
		Battle->UnitsNear(Me, BashReach, Near);
		for (AVLKing* Other : Near)
		{
			FVector To = Other->GetActorLocation() - Me;
			To.Z = 0.f;
			if (Battle->IsHostile(Other, Unit->Team) && To.Size() <= BashReach && FVector::DotProduct(To.GetSafeNormal(), Ahead) > 0.3f)
			{
				Battle->Damage(Other, BashDamage, Unit, Unit->Team);
				++Struck;
				break;
			}
		}
	}
	if (Struck == 0 && ArcherLogOn())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s swings the bow at nothing"), *Unit->GetDisplayName());
	}
}

void UVLArcherCombat::Shoot()
{
	if (Phase == EPhase::Rest || (Phase == EPhase::Reach && PhaseTime < 0.12f))
	{
		bQuick = true;              // not drawn (a short click): a quick draw-and-shoot
	}
	bLooseQueued = true;
	SetComponentTickEnabled(true);
}

void UVLArcherCombat::ReleaseCharged()
{
	if (Phase == EPhase::Draw)
	{
		// let go while the string comes back: the arrow leaves now, as strong as the draw has got (MinCharge .. 1)
		const float Scale = (bQuick ? FMath::Max(QuickScale, 0.1f) : 1.f) * (bMoveShot ? FMath::Max(MoveDrawSlow, 0.1f) : 1.f);     // (as TickShot steps it)
		const float Pull = FMath::Clamp(PhaseTime / FMath::Max(DrawSeconds * Scale, 0.01f), 0.f, 1.f);
		ShotCharge = FMath::Lerp(FMath::Clamp(MinCharge, 0.05f, 1.f), 1.f, Pull);
		bLooseNow = true;
		bLooseQueued = true;
		SetComponentTickEnabled(true);
		return;
	}
	// at full draw: a full arrow at once; a tap (the reach, the nock): the draw is finished, and a full arrow, as the
	// click's quick shot was
	ShotCharge = 1.f;
	bTapShot = Phase != EPhase::Hold;
	Shoot();
}

bool UVLArcherCombat::GetDrawState(float& OutDrawn, bool& bOutReady) const
{
	OutDrawn = 0.f;
	bOutReady = false;
	if (!bHands || Phase == EPhase::Rest || Phase == EPhase::Loose)
	{
		return false;
	}
	// (the same lengths TickShot steps the shot by)
	const float Scale = bQuick ? FMath::Max(QuickScale, 0.1f) : 1.f;
	const float Reach = ReachSeconds * Scale, Nock = NockSeconds * Scale, Draw = DrawSeconds * Scale;
	const float Total = FMath::Max(Reach + Nock + Draw, 0.01f);
	float Done = Total;
	switch (Phase)
	{
	case EPhase::Reach: Done = FMath::Min(PhaseTime, Reach); break;
	case EPhase::Nock: Done = Reach + FMath::Min(PhaseTime, Nock); break;      // (it waits here until the bow arm is up)
	case EPhase::Draw: Done = Reach + Nock + FMath::Min(PhaseTime, Draw); break;
	default: break;
	}
	bOutReady = Phase == EPhase::Hold;
	OutDrawn = bOutReady ? 1.f : FMath::Clamp(Done / Total, 0.f, 0.99f);
	return true;
}

FVector UVLArcherCombat::OrderTarget() const
{
	if (Mode == EMode::Actor && Target.IsValid())
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		const AActor* Owner = GetOwner();
		if (Battle && Owner && (Cast<AVLKing>(Target.Get()) || Battle->FindBuilding(Target.Get()) || Cast<AVLTroopShip>(Target.Get())))
		{
			// a foe's chest (where it will be when the arrow gets there), a point of a building's wall facing her, or
			// the middle of a foe's ship's side facing her (UVLBattle::AimPoint)
			FVector At = Battle->AimPoint(Target.Get(), Owner->GetActorLocation());
			At += Target->GetVelocity() * (FVector::Dist(Owner->GetActorLocation(), At) / FMath::Max(ArrowSpeed, 100.f));
			return At;
		}
		return Target->GetActorLocation() + FVector(0.f, 0.f, AimHeight);
	}
	return GroundTarget;
}

void UVLArcherCombat::ShowArrow(bool bShow)
{
	if (bShow != bArrowShown && ArrowMesh)
	{
		ArrowMesh->SetVisibility(bShow);
		if (AVLKing* Unit = Cast<AVLKing>(GetOwner()))
		{
			Unit->RigMarkDirty();
		}
	}
	bArrowShown = bShow;
}

// ------------------------------------------------------------------------------------------------ the rig

bool UVLArcherCombat::Setup(AVLKing* Unit)
{
	if (bBroken)
	{
		return false;
	}
	if (!bSetup)
	{
		// (a figure with a HandL part holds the bow in its right hand: Jonathan. Then the bow side is its right arm
		// and the string side its left)
		bMirror = Unit->RigFind(TEXT("HandL")) >= 0;
		const TCHAR* BowArm = bMirror ? TEXT("ArmR") : TEXT("ArmL");
		const TCHAR* BowFore = bMirror ? TEXT("ForeR") : TEXT("ForeL");
		const TCHAR* StringArm = bMirror ? TEXT("ArmL") : TEXT("ArmR");
		const TCHAR* StringFore = bMirror ? TEXT("ForeL") : TEXT("ForeR");
		const TCHAR* StringHand = bMirror ? TEXT("HandL") : TEXT("HandR");
		Chest = Unit->GetJoint(TEXT("Chest"));
		Head = Unit->GetJoint(TEXT("Head"));
		ArmL = Unit->GetJoint(BowArm);
		ForeL = Unit->GetJoint(BowFore);
		ArmR = Unit->GetJoint(StringArm);
		ForeR = Unit->GetJoint(StringFore);
		HandR = Unit->GetJoint(StringHand);
		Bow = Unit->GetJoint(TEXT("Bow"));
		StringU = Unit->GetJoint(TEXT("BowStringU"));
		StringL = Unit->GetJoint(TEXT("BowStringL"));
		ArrowJoint = Unit->GetJoint(TEXT("Arrow"));
		Quiver = Unit->GetJoint(TEXT("Quiver"));
		iChest = Unit->RigFind(TEXT("Chest"));
		iHead = Unit->RigFind(TEXT("Head"));
		iArmL = Unit->RigFind(BowArm);
		iForeL = Unit->RigFind(BowFore);
		iArmR = Unit->RigFind(StringArm);
		iForeR = Unit->RigFind(StringFore);
		iHandR = Unit->RigFind(StringHand);
		iBow = Unit->RigFind(TEXT("Bow"));
		iStringU = Unit->RigFind(TEXT("BowStringU"));
		iStringL = Unit->RigFind(TEXT("BowStringL"));
		iArrow = Unit->RigFind(TEXT("Arrow"));
		iQuiver = Unit->RigFind(TEXT("Quiver"));
		if (!Chest || !ArmL || !ForeL || !ArmR || !ForeR || !Bow)
		{
			bBroken = true;
			UE_LOG(LogSovereignRealms, Warning, TEXT("%s: no bow arm to pose (parts Chest, ArmL, ForeL, ArmR, ForeR, Bow)"), *Unit->GetDisplayName());
			return false;
		}
		bSetup = true;
		// (when the unit is posed outside its Tick, or this component rests, the unit asks for the bow arm's pose)
		Unit->AddRigPoser(this, [this](AVLKing* Posed)
		{
			if (bSetup && !bBroken)
			{
				Pose(Posed, 0.f);
			}
		});
		if (const UVLCharacterData* Data = Unit->GetCharacterData())
		{
			MeshYaw = Data->MeshYaw;
		}
		const FQuat MeshQ = FRotator(0.f, MeshYaw, 0.f).Quaternion();
		UpperL = ForeL->GetRelativeLocation();
		GripL = Bow->GetRelativeLocation();
		UpperR = ForeR->GetRelativeLocation();
		GripR = (HandR ? HandR->GetRelativeLocation() : FVector::ZeroVector) + (ArrowJoint ? ArrowJoint->GetRelativeLocation() : FVector(0.f, 0.f, -8.f));
		if (StringU && StringL)
		{
			StringEndU = StringU->GetRelativeLocation();
			StringEndL = StringL->GetRelativeLocation();
			StringMid = (StringEndU + StringEndL) * 0.5f;
			BowAxis = (StringEndU - StringEndL).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			BowString = (StringMid - BowAxis * FVector::DotProduct(StringMid, BowAxis)).GetSafeNormal(UE_SMALL_NUMBER, FVector::BackwardVector);
			// each half is laid along its joint's own Z, so that the joint can be stretched along it
			const FVector AlongU = (StringMid - StringEndU).GetSafeNormal(), AlongL = (StringMid - StringEndL).GetSafeNormal();
			StringFixU = FQuat::FindBetweenNormals(AlongU, FVector::UpVector);
			StringFixL = FQuat::FindBetweenNormals(AlongL, FVector::UpVector);
			for (int32 Half = 0; Half < 2; ++Half)
			{
				const int32 Joint = Half == 0 ? iStringU : iStringL;
				const FQuat& Fix = Half == 0 ? StringFixU : StringFixL;
				Unit->RigSetMeshRot(Joint, Fix * MeshQ);
				Unit->RigSetRelRot(Joint, Fix.Inverse());
			}
		}
		else
		{
			// an archer imported before the string was its own two parts (SM_Archer.json "bow")
			BowAxis = FVector(0.25882, 0.10097, 0.96063);
			BowString = FVector(-0.13443, -0.98108, 0.13933);
			StringMid = BowString * 26.75f;
			UE_LOG(LogSovereignRealms, Warning, TEXT("%s: no BowStringU / BowStringL parts (re-import SM_Archer): the string will not draw"), *Unit->GetDisplayName());
		}
		ArrowMesh = Unit->RigMesh(iArrow);
		bArrowShown = true;
		ShowArrow(false);           // her string hand is empty until she takes an arrow from the quiver
		BuiltCant = -1000.f;
	}
	if (BuiltCant != BowCant)
	{
		// The bow is turned in the fist, about its own length, until its string lies BowCant degrees inside the
		// forearm (towards her body when the forearm points ahead) instead of out to her side as it was modelled.
		BuiltCant = BowCant;
		const FVector ToElbow = (-GripL - BowAxis * FVector::DotProduct(-GripL, BowAxis)).GetSafeNormal(UE_SMALL_NUMBER, FVector::BackwardVector);
		FVector Inside = FVector::CrossProduct(BowAxis, ToElbow);
		if (Inside.Y * (bMirror ? -1.f : 1.f) < 0.f)
		{
			Inside = -Inside;       // her right (his left: the bow is in his right hand)
		}
		const float C = FMath::DegreesToRadians(BowCant);
		BowStringCanted = (ToElbow * FMath::Cos(C) + Inside * FMath::Sin(C)).GetSafeNormal();
		float Angle = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(BowString, BowStringCanted), BowAxis), FVector::DotProduct(BowString, BowStringCanted));
		if ((FQuat(BowAxis, Angle).RotateVector(BowString) - BowStringCanted).Size() > 0.05f)
		{
			Angle = -Angle;
		}
		Unit->RigSetRelRot(iBow, FQuat(BowAxis, Angle));
		BowRestFrame = ArcherFrame(BowAxis, BowStringCanted).Inverse();
		UE_LOG(LogSovereignRealms, Log, TEXT("%s: bow turned %.0f deg in her fist (string %.0f deg inside the forearm), upper arm %.1f, elbow to grip %.1f, string %.1f cm"),
			*Unit->GetDisplayName(), FMath::RadiansToDegrees(Angle), BowCant, UpperL.Size(), GripL.Size(), (StringEndU - StringEndL).Size());
	}
	return true;
}

// ------------------------------------------------------------------------------------------------ the player's hands

void UVLArcherCombat::TickHands(AVLKing* Unit, float Dt)
{
	APlayerController* PC = Cast<APlayerController>(Unit->GetController());
	const bool bNow = PC && Unit->IsHeroMode();
	UCharacterMovementComponent* Move = Unit->GetCharacterMovement();
	if (bNow != bHands)
	{
		bHands = bNow;
		if (bNow)
		{
			Stop();                 // the player's now: no more shooting on orders
			bLetDown = true;        // (a button held as she is taken over is not a draw)
			bWasHeld = false;
			bWasRight = false;
			bLocked = false;
			bLeftHeld = false;
		}
		else
		{
			Unit->bRightMouseAims = false;
			Unit->MoveSpeedCap = 0.f;
			Move->bOrientRotationToMovement = true;
			bWantDraw = false;
			bBattle = false;
			bLooseQueued = false;
			bLooseNow = false;
			bLeftHeld = false;
			bCapped = false;
			bLocked = false;
			bTestDraw = false;
			bWasHeld = false;
			bWasRight = false;
			BashTime = -1.f;
			TestAimTime = 0.f;
			if (Mode == EMode::None)
			{
				bHasAim = false;
			}
		}
	}
	if (!bNow)
	{
		return;
	}
	// THE SPY'S BOW (its weak one, AVLTroop::BeginPlay): its right button is its spyglass (UVLSpy, which owns the right
	// button then), so its bow is the LEFT button (the left shoulder): held, it draws and keeps the bow drawn; let go,
	// it looses (bChargedDraw: a tap is the quick shot of before, a partial draw a weaker arrow). The spyglass may be
	// held up meanwhile: its lens stays, its hand is the string's (UVLSpy)
	const bool bSpy = Unit->KindId() == EVLUnitKind::Spy;
	if (!bSpy)
	{
		Unit->bRightMouseAims = true;   // the right button draws the bow: it does not turn the camera
	}
	// (multiplayer: the joining player plays her; its buttons and aim come from its game, NetTakeInput)
	const bool bRemote = Unit->IsRemotelyPlayed();
	if (TestLookTime > 0.f && !bRemote)
	{
		// (vl.Bow look) the hero camera turned until the crosshair's ray passes through the point, as the mouse would
		TestLookTime -= Dt;
		FVector O, D;
		if (Unit->IsMouseLooking() && Unit->GetAimRay(PC, O, D))
		{
			const FRotator Have = D.Rotation(), Want = (TestLook - O).Rotation(), Ctrl = PC->GetControlRotation();
			Unit->LookPitch = 0.f;
			Unit->SetOrbit(Ctrl.Yaw + FMath::FindDeltaAngleDegrees(Have.Yaw, Want.Yaw),
				FRotator::NormalizeAxis(Ctrl.Pitch) + FMath::FindDeltaAngleDegrees(Have.Pitch, Want.Pitch), Unit->Boom ? Unit->Boom->TargetArmLength : 1500.f);
		}
	}
	const AVLHUD* HUD = bRemote ? nullptr : Cast<AVLHUD>(PC->GetHUD());
	const bool bMenu = bRemote ? (NetInBits & 2) != 0 : (HUD && HUD->bMenu);
	const bool bCmd = bRemote ? (NetInBits & 4) != 0 : Unit->IsCommandMode();       // (command mode: the right button orders, so no draw; the left click is still hers)
	// The right button (the right trigger): held, it draws; let go, she looses. The left button (the left shoulder)
	// while it is held LOCKS the draw: she stays drawn with the right button let go, and the next right press looses.
	// The left button on a locked draw lets the string down; with no draw at all it is a blow with the bow.
	const bool bRightKey = bRemote ? (NetInBits & 1) != 0 : (PC->IsInputKeyDown(EKeys::RightMouseButton) || PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis) > 0.4f);
	const bool bLeftClick = bRemote ? (NetClicksPending > 0 && NetClicksPending-- > 0)
		: ((PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && !CommandModifier(PC) && !Unit->HeroClickTaken()) || PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder));
	if (bSpy)
	{
		// the Spy's draw: from a left press that was the bow's (not a click that selected or ordered), for as long as
		// the button stays down. (Joining: the press comes as a click, the button as bit 4: a tap whose release came in
		// the same update is a press and a release here, one frame apart)
		const bool bLeftDown = bRemote ? (NetInBits & 16) != 0 : (PC->IsInputKeyDown(EKeys::LeftMouseButton) || PC->IsInputKeyDown(EKeys::Gamepad_LeftShoulder));
		if (bMenu || bCmd)
		{
			bLeftHeld = false;
		}
		else if (bLeftClick && BashTime < 0.f)
		{
			bLeftHeld = true;
		}
		else if (!bLeftDown)
		{
			bLeftHeld = false;
		}
	}
	const bool bRight = bTestDraw || (bSpy ? bLeftHeld : (!bMenu && !bCmd && bRightKey));
	const bool bRightPressed = bRight && !bWasRight;
	bWasRight = bRight;
	if (bMenu || (bCmd && bLocked))
	{
		LetDown();                  // the menu (or command mode with a locked draw): the string comes down
	}
	else
	{
		if (bLocked && bRightPressed)
		{
			Shoot();                // the locked draw is loosed; this press draws nothing more
			bLocked = false;
			bLetDown = true;
		}
		else if (bLeftClick && !bSpy)
		{
			LeftButton();           // (a click that selected or ordered, AVLKing::HeroCommands, is not the bow's. The Spy's: its draw, above)
		}
	}
	const bool bHeld = bRight && !bLetDown && BashTime < 0.f;
	if (bWasHeld && !bHeld && !bLetDown && !bLocked)
	{
		if (bChargedDraw)
		{
			ReleaseCharged();       // let go: a full arrow at full draw, a weaker one now while the string comes back, else the draw finished
		}
		else
		{
			Shoot();                // let go: loose (finishing the draw first, if need be)
		}
	}
	bWantDraw = bHeld || bLocked;
	bWasHeld = bHeld;
	if (!bRight)
	{
		bLetDown = false;
	}

	// Where she aims: where the crosshair's ray meets the world AHEAD of her (AVLKing::GetAimPoint: nothing between
	// the camera and her catches it, nor units, nor the leaves the camera cuts away; nothing ahead: along the
	// crosshair), or with the pointer shown what the pointer is over.
	const FVector Me = Unit->GetActorLocation();
	FVector Point = FVector::ZeroVector;
	bool bFound = false;
	if (TestAimTime > 0.f)
	{
		TestAimTime -= Dt;
		Point = TestAim;
		bFound = true;
	}
	else if (bRemote)
	{
		Point = NetInAim;
		bFound = (NetInBits & 8) != 0;
	}
	else
	{
		bFound = Unit->GetAimPoint(PC, Point, SkyAimDistance);
	}
	if (bFound)
	{
		FVector Flat(Point.X - Me.X, Point.Y - Me.Y, 0.f);
		const float Dist = Flat.Size();
		if (Dist < 200.f)
		{
			// too near to turn to sensibly: the same way, a little further off
			Flat = Dist > 5.f ? Flat / Dist : Unit->GetActorForwardVector();
			Point = FVector(Me.X + Flat.X * 200.f, Me.Y + Flat.Y * 200.f, Point.Z);
		}
		AimPoint = Point;
		bHasAim = true;
	}
	if (BashTime >= 0.f)
	{
		BashTime += Dt;
		if (!bBashLanded && BashTime >= BashSeconds * 0.45f)
		{
			bBashLanded = true;
			Bash(Unit);
		}
		if (BashTime >= BashSeconds)
		{
			BashTime = -1.f;
		}
	}
	bBattle = bWantDraw || Phase != EPhase::Rest;
	// (the Spy: its pace and facing are the bow's while it is up, and its spyglass's otherwise, UVLSpy: the bow gives
	// them back once, as it comes down)
	if (!bSpy || bBattle || bCapped)
	{
		Unit->MoveSpeedCap = bBattle ? Unit->WalkSpeed * HandsDrawMoveScale : 0.f;
		Move->bOrientRotationToMovement = !bBattle;    // she faces her aim, and strafes
	}
	bCapped = bSpy && bBattle;
}

// ------------------------------------------------------------------------------------------------ orders

bool UVLArcherCombat::Approach(AVLKing* Unit, const FVector& At, bool bOnlyClear)
{
	UVLCommand* Command = UVLCommand::Get(Unit);
	UWorld* World = Unit->GetWorld();
	if (!Command || !World)
	{
		return false;
	}
	const FVector Me = Unit->GetFeet();
	const FVector2D Away = (FVector2D(Me) - FVector2D(At)).GetSafeNormal();
	const float Stand = Range * StandAt - FMath::FRandRange(0.f, 200.f);       // (2810-2610 cm with Range 3120)
	// Somewhere at shooting distance, on her side of the target if that will do: ground she can stand on with
	// nothing right in front of the bow. Else round to either side, then nearer.
	UVLGrid* Grid = UVLGrid::Get(Unit);
	if (Grid && !Grid->EnsureBuilt())
	{
		Grid = nullptr;
	}
	static const float Turns[5] = { 0.f, 30.f, -30.f, 60.f, -60.f };
	static const float Nearer[3] = { 1.f, 0.75f, 0.5f };
	const float Top = FMath::Max(Me.Z, At.Z) + 400.f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLArcherStand), false);
	FVector Dest(At.X + Away.X * Stand, At.Y + Away.Y * Stand, Me.Z);
	bool bFound = false;
	// THE PERMITTED AREA (UVLBattle::IsInPermittedArea, the troop hierarchy): in a fight of her own (bAutoAttack; never
	// on her commander's order) she only walks to a place within it, as the swordsmen's approach (UVLSwordsmanCombat::
	// IsBounded: a Guard's or a ward's area always, an aggressive one's while nobody strikes her)
	const UVLBattle* Battle = UVLBattle::Get(Unit);
	const bool bBounded = Battle && Unit->bAutoAttack && (Unit->Stance == EVLStance::Defensive || Command->GuardWardOf(Unit) || World->GetTimeSeconds() - Unit->LastStruckTime > 2.0);
	constexpr float AreaSlack = 100.f;
	auto Allowed = [&](const FVector& P) { return !bBounded || Battle->IsInPermittedArea(Unit, P, AreaSlack); };
	// SPREAD ROUND A BUILDING (the owner, 2026-12-01): at a building, each archer her own spot round it at shooting
	// distance (UVLBattle::SiegeSlot: the free spot nearest her; others of her side take the ones beside it), not all
	// on the line from where they came. A spot with no clear shot, or beyond where she may go, is passed over for the
	// next; none: the search below, as before
	if (UVLBattle* Sieges = UVLBattle::Get(Unit); Sieges && Mode == EMode::Actor && Target.IsValid() && Sieges->FindBuilding(Target.Get()))
	{
		const float Out = FMath::Max(Range * StandAt - 250.f, 300.f);
		for (int32 Try = 0; Try < 4 && !bFound; ++Try)
		{
			FVector Spot;
			if (!Sieges->SiegeSlot(Unit, Target.Get(), true, Out, Try > 0 || Approaches > 0, Spot))
			{
				break;
			}
			const FVector Aim = Sieges->AimPoint(Target.Get(), Spot);
			if (Allowed(Spot) && FVector::Dist2D(Spot, Aim) <= Range && ClearShot(Unit, BowFrom(Spot, Aim), Aim))
			{
				Dest = Spot;
				bFound = true;
			}
		}
		if (!bFound)
		{
			Sieges->ReleaseSiegeSlot(Unit);
		}
	}
	for (int32 N = 0; N < 3 && !bFound; ++N)
	{
		for (int32 T = 0; T < 5 && !bFound; ++T)
		{
			const FVector2D Way = Away.GetRotated(Turns[T]) * (Stand * Nearer[N]);
			FVector Spot(At.X + Way.X, At.Y + Way.Y, Me.Z);
			if (!Allowed(Spot))
			{
				continue;           // (beyond where she may go of her own accord)
			}
			FHitResult Hit;
			// the ground there (from a little above the higher of the two: not a roof)
			if (!World->LineTraceSingleByChannel(Hit, FVector(Spot.X, Spot.Y, Top), FVector(Spot.X, Spot.Y, Top - 4000.f), ECC_Visibility, Params))
			{
				continue;
			}
			Spot.Z = Hit.ImpactPoint.Z;
			if ((Grid && Grid->NodeAt(Spot) == INDEX_NONE) || (Approaches > 0 && FVector::DistSquared2D(Spot, Me) < FMath::Square(150.f)))
			{
				continue;           // not ground to stand on; or where she stands now, which was no good
			}
			if (ClearShot(Unit, BowFrom(Spot, At), At))
			{
				Dest = Spot;
				bFound = true;
			}
		}
	}
	if (!bFound && bOnlyClear)
	{
		return false;               // (looking for a clear line only: none here, she does not walk)
	}
	if (!bFound && !Allowed(Dest))
	{
		// (nowhere clear within her area: the area's nearest point to the target, if her bow reaches it from there;
		// else she does not walk, and shoots from where she stands if an arrow carries, or lets go, TickOrders)
		FVector AreaAt;
		float AreaRadius = -1.f;
		Battle->PermittedArea(Unit, AreaAt, AreaRadius);
		const FVector2D ToTarget = FVector2D(At) - FVector2D(AreaAt);
		const FVector2D Edge = FVector2D(AreaAt) + ToTarget.GetSafeNormal() * FMath::Min(float(ToTarget.Size()), FMath::Max(AreaRadius, 0.f) + AreaSlack);
		if (FVector2D::Distance(Edge, FVector2D(At)) > Range)
		{
			++Approaches;
			UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s has no place within her permitted area to shoot from: she does not walk"), *Unit->GetDisplayName());
			return false;
		}
		Dest = FVector(Edge.X, Edge.Y, Me.Z);
	}
	++Approaches;
	WalkTo(Unit, Dest);
	if (ArcherLogOn())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s walks into range: to %s, %.0f cm from the target%s"), *Unit->GetDisplayName(), *Dest.ToCompactString(), FVector::Dist2D(Dest, At),
			bFound ? TEXT("") : TEXT(" (no clear place found)"));
	}
	return bFound;
}

void UVLArcherCombat::WalkTo(AVLKing* Unit, const FVector& Dest)
{
	UVLCommand* Command = UVLCommand::Get(Unit);
	if (!Command)
	{
		return;
	}
	bInternalOrder = true;          // (UVLCommand::OrderMove ends attacks: not this one)
	{
		TGuardValue<bool> Inner(Command->bInnerOrder, true);    // nor a patrol or a guard she is on
		// At a run when it is more than a few steps (UVLSwordsmanCombat::ChargeBeyond, as the swordsmen close with a
		// foe): archers and swordsmen sent at the same foe travel together, and she stops at her range. (She walked
		// unless the order said run, while the swordsmen ran their foe down: the archers fell behind.)
		Command->OrderMove({ Unit }, Dest, bOrderRun || FVector::Dist2D(Unit->GetFeet(), Dest) > UVLSwordsmanCombat::ChargeBeyond, EVLFormation::Line);
	}
	bInternalOrder = false;
	bApproaching = Unit->HasOrder();
}

FVector UVLArcherCombat::BowFrom(const FVector& Feet, const FVector& At) const
{
	// (her bow, held out a little towards the target)
	const FVector2D Way = (FVector2D(At) - FVector2D(Feet)).GetSafeNormal();
	return FVector(Feet.X + Way.X * 20.f, Feet.Y + Way.Y * 20.f, Feet.Z + BowRise);
}

bool UVLArcherCombat::MayStandAt(const AVLKing* Unit, const FVector& P) const
{
	// (as Approach's: in a fight of her own, within UVLBattle's permitted area; never on her commander's order)
	const UVLBattle* Battle = UVLBattle::Get(Unit);
	UVLCommand* Command = UVLCommand::Get(Unit);
	const UWorld* World = Unit->GetWorld();
	const bool bBounded = Battle && Command && World && Unit->bAutoAttack
		&& (Unit->Stance == EVLStance::Defensive || Command->GuardWardOf(Unit) || World->GetTimeSeconds() - Unit->LastStruckTime > 2.0);
	return !bBounded || Battle->IsInPermittedArea(Unit, P, 100.f);
}

bool UVLArcherCombat::LineOfFire(const AVLKing* Unit, const FVector& At, const AActor* Aimed) const
{
	const UWorld* World = Unit->GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const FVector From = BowFrom(Unit->GetFeet(), At);
	// (looked at a moment ago from about here at about there: the same answer, no trace)
	int32 Oldest = INDEX_NONE;
	double OldestWhen = TNumericLimits<double>::Max();
	for (int32 i = 0; i < LineMemos.Num(); ++i)
	{
		const FLineMemo& M = LineMemos[i];
		if (M.Aimed.Get() == Aimed && Now - M.When < LineMemoSeconds && FVector::DistSquared(M.From, From) < FMath::Square(60.f) && FVector::DistSquared(M.To, At) < FMath::Square(120.f))
		{
			return M.bClear;
		}
		if (M.When < OldestWhen)
		{
			OldestWhen = M.When;
			Oldest = i;
		}
	}
	const bool bClear = ClearShot(Unit, From, At, Aimed);
	FLineMemo Memo;
	Memo.Aimed = Aimed;
	Memo.From = From;
	Memo.To = At;
	Memo.When = Now;
	Memo.bClear = bClear;
	if (LineMemos.Num() < 6)
	{
		LineMemos.Add(Memo);
	}
	else
	{
		LineMemos[Oldest] = Memo;
	}
	return bClear;
}

bool UVLArcherCombat::HasLineTo(const AVLKing* Unit, const AActor* Foe) const
{
	const UVLBattle* Battle = UVLBattle::Get(Unit);
	if (!Unit || !Foe || !Battle)
	{
		return true;
	}
	return LineOfFire(Unit, Battle->AimPoint(Foe, Unit->GetActorLocation()), Foe);
}

bool UVLArcherCombat::GaveUpOn(const AActor* Foe) const
{
	if (!Foe)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	for (const TPair<TWeakObjectPtr<const AActor>, double>& N : NoLine)
	{
		if (N.Key.Get() == Foe && Now - N.Value < GiveUpSeconds)
		{
			return true;
		}
	}
	return false;
}

bool UVLArcherCombat::NoLineTo(const AVLKing* Unit, const AActor* Foe)
{
	const UVLArcherCombat* Bow = Unit && Unit->IsRanged() ? For(const_cast<AVLKing*>(Unit), false) : nullptr;
	return Bow && Bow->GaveUpOn(Foe);
}

bool UVLArcherCombat::FindClearSpot(AVLKing* Unit, const FVector& At, FVector& OutSpot) const
{
	UVLGrid* Grid = UVLGrid::Get(Unit);
	if (!Grid || !Grid->EnsureBuilt())
	{
		return false;
	}
	const FVector Me = Unit->GetFeet();
	const FVector2D Ahead = (FVector2D(At) - FVector2D(Me)).GetSafeNormal();
	if (Ahead.IsNearlyZero())
	{
		return false;
	}
	const FVector2D Across(-Ahead.Y, Ahead.X);
	// on ground she can walk to from here (her piece of the grid: its ledges are hops, so a ridge's top is on it)
	int32 Here = Grid->NodeAt(Me);
	if (Here == INDEX_NONE)
	{
		Here = Grid->NearestNode(Me, 6);
	}
	const int32 Region = Here != INDEX_NONE ? Grid->RegionOf(Here) : 0;
	// the steps she tries, nearest first, cm (ahead towards the target, across): up onto what is in front of her,
	// aside round it, both, further on, a little back
	static const FVector2D Steps[] = {
		{ 300.f, 0.f }, { 0.f, 450.f }, { 0.f, -450.f }, { 600.f, 0.f }, { 450.f, 450.f }, { 450.f, -450.f },
		{ 0.f, 900.f }, { 0.f, -900.f }, { 1000.f, 0.f }, { 800.f, 800.f }, { 800.f, -800.f }, { -500.f, 0.f },
		{ 1500.f, 0.f }, { 0.f, 1400.f }, { 0.f, -1400.f }, { 2200.f, 0.f } };
	const float Reach = Range * 0.95f;
	int32 Looked = 0;
	for (const FVector2D& S : Steps)
	{
		const FVector2D P = FVector2D(Me) + Ahead * S.X + Across * S.Y;
		const float ToTarget = float(FVector2D::Distance(P, FVector2D(At)));
		if (ToTarget > Reach || ToTarget < 300.f)
		{
			continue;               // (out of her reach from there, or on top of it)
		}
		// (the floor nearest that spot; of two, rather the higher: up onto a ridge rather than under it)
		const int32 Node = Grid->NearestNode(FVector(P.X, P.Y, Me.Z + 200.f), 2, Region, Region != 0);
		if (Node == INDEX_NONE)
		{
			continue;
		}
		const FVector Spot = Grid->NodePos(Node);
		if (FVector::DistSquared2D(Spot, Me) < FMath::Square(150.f) || FVector::Dist2D(Spot, At) > Reach || !MayStandAt(Unit, Spot))
		{
			continue;
		}
		if (ClearShot(Unit, BowFrom(Spot, At), At))
		{
			OutSpot = Spot;
			return true;
		}
		if (++Looked >= 12)
		{
			break;
		}
	}
	return false;
}

void UVLArcherCombat::OnBlocked(AVLKing* Unit, const FVector& At, double Now)
{
	// (not every tick: she looks again in a moment)
	ReadyAt = FMath::Max(ReadyAt, Now + FMath::Max(LineRetry, 0.1f));
	AActor* T = Mode == EMode::Actor ? Target.Get() : nullptr;
	const bool bTower = Unit->IsGarrisoned();
	// SOMEWHERE WITH A CLEAR LINE: a few steps (up, aside, nearer), else a place at shooting distance round the target.
	// Not holding her ground, nor on a lookout or the walls; a few walks at most before she has shot again
	if (!bTower && !bStayPut && Repositions < 3 && Now >= SearchAgainAt && !(Unit->bAutoAttack && GaveUpOn(T)))
	{
		FVector Spot;
		if (FindClearSpot(Unit, At, Spot))
		{
			++Repositions;
			bEngaged = false;       // (she walks facing her way; there she takes the fight up again at once)
			WalkTo(Unit, Spot);
			UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s has no clear line at %s: she moves %.0f cm to %s"), *Unit->GetDisplayName(), T ? *T->GetName() : *At.ToCompactString(),
				FVector::Dist2D(Unit->GetFeet(), Spot), *Spot.ToCompactString());
			if (bApproaching)
			{
				return;
			}
		}
		else if (Approach(Unit, At, true))
		{
			++Repositions;
			bEngaged = false;
			if (bApproaching)
			{
				return;
			}
		}
		// (none: not looked for again for a while; then, on an order, she tries once more)
		SearchAgainAt = Now + GiveUpSeconds;
		Repositions = 0;
	}
	// NOWHERE TO SHOOT IT FROM (or she keeps her place): in a fight of her own she lets that foe go, and her side's
	// picks give her one in a clear line (UVLBattle::PickFoe passes this one over for GiveUpSeconds); on an order she
	// waits, bow up, and looks again every LineRetry. Never an arrow into the ground in front of her.
	if (T && !GaveUpOn(T))
	{
		NoLine.RemoveAll([Now, this](const TPair<TWeakObjectPtr<const AActor>, double>& N) { return !N.Key.IsValid() || Now - N.Value >= GiveUpSeconds; });
		NoLine.Add(TPair<TWeakObjectPtr<const AActor>, double>(T, Now));
	}
	if (T && Unit->bAutoAttack)
	{
		UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s has no clear line at %s from anywhere she may go: she lets it go"), *Unit->GetDisplayName(), *T->GetName());
		Stop();
		return;
	}
	if (!bWaitLogged)
	{
		bWaitLogged = true;
		UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s has no clear line at %s: she waits%s"), *Unit->GetDisplayName(), T ? *T->GetName() : *At.ToCompactString(),
			bTower ? TEXT(" (on her post)") : bStayPut ? TEXT(" (holding her ground)") : TEXT(""));
	}
}

float UVLArcherCombat::ShotGravity(const FVector& From, const FVector& To) const
{
	return UVLArrows::ArcGravity(float(FVector::Dist2D(From, To)), ArrowSpeed, ArrowGravity, ArcPeak, ArcPeakDistance, ArcGrowth);
}

bool UVLArcherCombat::ClearShot(const AVLKing* Unit, const FVector& From, const FVector& At, const AActor* Aimed) const
{
	if (!Aimed)
	{
		Aimed = Target.Get();
	}
	UWorld* World = Unit->GetWorld();
	if (!World)
	{
		return true;
	}
	// THE WHOLE ARC, as UVLArrows will fly it (the same speed, pull and solve as Loose), in a few straight pieces, each
	// swept as the arrow traces its flight (ECC_Visibility: units pass, so her friends do not block her; her own body
	// and the tower or wall she shoots from are left out). It looked at only the first 7 m along the launch, once, as
	// she took the fight up: a ridge further on, or a foe that went behind one later, was shot into for good.
	const float Gravity = ShotGravity(From, At);
	FVector Dir;
	if (!UVLArrows::SolveArc(From, At, ArrowSpeed, Gravity, Dir))
	{
		return true;                // (beyond an arrow's reach: her range decides that, not this)
	}
	const float Flat = float(FVector::Dist2D(From, At));
	const float Horizontal = FMath::Max(float(FVector2D(Dir.X, Dir.Y).Size()) * ArrowSpeed, 1.f);
	const float Flight = Flat / Horizontal;
	const FVector Velocity = Dir * ArrowSpeed;
	const int32 Pieces = FMath::Clamp(FMath::CeilToInt(Flat / 500.f), 2, 8);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLArcherClear), true);
	Params.AddIgnoredActor(Unit);
	if (const AActor* Tower = Unit->GarrisonIn.Get())
	{
		Params.AddIgnoredActor(Tower);
	}
	const UVLBattle* Battle = UVLBattle::Get(Unit);
	const bool bBuilding = Battle && Aimed && Battle->FindBuilding(Aimed);
	const AVLTroopShip* Ship = Cast<AVLTroopShip>(Aimed);
	FVector A = From;
	for (int32 i = 1; i <= Pieces; ++i)
	{
		const float T = Flight * float(i) / float(Pieces);
		const FVector B = i == Pieces ? At : From + Velocity * T - FVector(0.f, 0.f, 0.5f * Gravity * T * T);
		FHitResult Hit;
		// (as thick as the arrow may stray: where she holds the bow, her spread, the arc's own pull. A line that only
		// grazes a block's edge put arrows into it 1 m in front of her: the edge counts as in the way)
		if (World->SweepSingleByChannel(Hit, A, B, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(FMath::Max(LineClearance, 1.f)), Params))
		{
			const AActor* What = Hit.GetActor();
			if (Aimed && What && (What == Aimed || What->GetAttachParentActor() == Aimed || What->GetOwner() == Aimed))
			{
				return true;        // (what she aims at, or a piece of it)
			}
			// a building aimed at: what the trace met (its props, the mound, its eaves) inside its hit box is the building
			if (bBuilding && Battle->BuildingAt(Hit.ImpactPoint, Unit->Team) == Aimed)
			{
				return true;
			}
			// a ship aimed at: its sides, which have no collision of their own (the arrow strikes them first: UVLArrows)
			float ShipT = 2.f;
			if (Ship && AVLTroopShip::HullOnPath(World, A, B, Unit->Team, ShipT) == Ship && ShipT <= Hit.Time + 0.02f)
			{
				return true;
			}
			// (the ground at its feet, the near side of a spot of the ground: there, as near as an arrow lands)
			return FVector::DistSquared(Hit.ImpactPoint, At) <= FMath::Square(LineSlack);
		}
		A = B;
	}
	return true;
}

void UVLArcherCombat::TickOrders(AVLKing* Unit, float Dt)
{
	if (Mode == EMode::None)
	{
		return;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (bHands || Unit->IsDead() || (Mode == EMode::Actor && (!Target.IsValid() || (Battle && !Battle->IsAlive(Target.Get()))))
		|| (Mode == EMode::Ground && (GroundOn.IsStale() || (GroundOn.IsValid() && Battle && !Battle->IsAlive(GroundOn.Get())))))      // (attack ground on a building that has fallen)
	{
		Stop();
		return;
	}
	const double Now = Unit->GetWorld()->GetTimeSeconds();
	LastFightAt = Now;
	if (Pending.IsValid())
	{
		// the arrow drawn on her target goes first (Defer): nothing else until it has left the string
		if (Mode == EMode::Actor)
		{
			AimPoint = OrderTarget() + ShotScatter;
			bHasAim = true;
		}
		return;
	}
	if (Unit->HasOrder())
	{
		if (!bApproaching)
		{
			Stop();                 // sent somewhere else
		}
		return;                     // on her way into range
	}
	bApproaching = false;
	const FVector At = OrderTarget();
	const float Dist = FVector::Dist2D(Unit->GetActorLocation(), At);
	const bool bTower = Unit->IsGarrisoned();
	if (!bEngaged)
	{
		const float Reach = bTower ? TowerRange : Range;
		if (Dist > Reach * 1.06f)
		{
			if (bStayPut && !bTower)
			{
				return;             // holding her ground: out of her reach it is not shot at, nor walked to
			}
			if (!bTower && Approaches < 2)
			{
				Approach(Unit, At);
				if (bApproaching)
				{
					return;
				}
			}
			// (the furthest she tries from the ground: what the full pull would let an arrow reach, whatever the arc)
			if (bTower || Dist > ArrowSpeed * ArrowSpeed / FMath::Max(ArrowGravity, 1.f) * 0.9f)
			{
				UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s cannot shoot that far (%.0f cm%s)"), *Unit->GetDisplayName(), Dist, bTower ? TEXT(", from the tower") : TEXT(""));
				Stop();
				return;
			}
		}
		// (in reach: whether the arrow gets there is looked at for each shot, below: no clear line, she moves first)
		bEngaged = true;
		if (bFresh)
		{
			// (the start of a fight: each on her own beat, so a body of archers does not loose as one)
			bFresh = false;
			ReadyAt = FMath::Max(ReadyAt, Now + FMath::FRandRange(0.05f, FMath::Max(FirstShotDelay, 0.06f)));
		}
		UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s shoots at %s from %.0f cm%s"), *Unit->GetDisplayName(), Mode == EMode::Actor ? *Target->GetName() : *GroundTarget.ToCompactString(), Dist,
			bTower ? TEXT(" (from the tower)") : TEXT(""));
	}
	// a foe that has moved out of her reach since: into range again (or, from the tower, let it go)
	if (Mode == EMode::Actor && Dist > (bTower ? TowerRange : Range) * 1.15f && Phase == EPhase::Rest && !bLooseQueued)
	{
		if (bTower)
		{
			Stop();
			return;
		}
		bEngaged = false;
		Approaches = 0;
		return;
	}
	AimPoint = At + ShotScatter;
	bHasAim = true;
	// The wait between two shots runs from one shot's start to the next's, through the draw (reach, nock, draw,
	// loose: 1.1 s) as well: ShotInterval is her rhythm. It used to run only while she stood at rest, so a shot came
	// every 3.5 s, not 2.4, and she dealt 11 damage a second, not the 17 her arrow was set for (balance runs,
	// 2026-11-22: ten swordsmen beat twelve archers without a loss). It is hers, not her target's (ReadyAt): a new
	// target neither restarts it nor cuts it short (the owner, 2026-11-30).
	if (Phase != EPhase::Rest || bLooseQueued)
	{
		return;                     // a shot is on its way
	}
	if (ShotsLeft == 0)
	{
		Stop();                     // an attack-ground order: done
		return;
	}
	if (Now >= ReadyAt)
	{
		// THE LINE OF FIRE, once for each shot: the arrow's arc from her bow to it clear of the ground, a ridge's lip, a
		// wall. Blocked: no shot; she goes somewhere with a clear line, or lets it go, or waits (OnBlocked)
		if (!LineOfFire(Unit, At, Mode == EMode::Actor ? Target.Get() : GroundOn.Get()))
		{
			OnBlocked(Unit, At, Now);
			return;
		}
		Repositions = 0;
		bWaitLogged = false;
		ReadyAt = Now + FMath::Max(ShotInterval, 0.2f) * (1.f + FMath::FRandRange(-ShotJitter, ShotJitter));
		LastShotAt = Now;
		ShotAt = Mode == EMode::Actor ? Target.Get() : nullptr;
		if (ShotsLeft > 0)
		{
			--ShotsLeft;
		}
		if (Mode == EMode::Ground)
		{
			const float Angle = FMath::FRandRange(0.f, 2.f * UE_PI), Far = GroundScatter * FMath::Sqrt(FMath::FRand());
			ShotScatter = FVector(FMath::Cos(Angle) * Far, FMath::Sin(Angle) * Far, 0.f);
			AimPoint = At + ShotScatter;
		}
		bQuick = false;
		bLooseQueued = true;
	}
}

void UVLArcherCombat::TickMoveShots(AVLKing* Unit, float Dt)
{
	if (bHands)
	{
		// (the player's now: the hands own her turn and her pace)
		MoveTarget = nullptr;
		bMoveShot = false;
		bMoveFacing = false;
		bMoveCapped = false;            // (TickHands sets her pace now, and clears it as the hands let go)
		return;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	const bool bWalking = Unit->HasOrder() && !Unit->IsGarrisoned() && Unit->IsAlive();
	if (!bWalking || Mode != EMode::None || (MoveTarget.IsValid() && Battle && !Battle->IsAlive(MoveTarget.Get())))
	{
		MoveTarget = nullptr;           // (her walk is over, she is on an attack of her own, or it has fallen)
	}
	AActor* T = nullptr;
	if (bWalking && Mode == EMode::Actor && bApproaching)
	{
		T = Target.Get();               // on her way into range: at what she was sent to shoot
	}
	else if (bWalking && Mode == EMode::None)
	{
		T = MoveTarget.Get();
	}
	if (T && Battle && Battle->IsAlive(T))
	{
		const FVector Me = Unit->GetActorLocation();
		FVector At = OrderTarget();
		if (Mode == EMode::None)
		{
			At = Battle->AimPoint(T, Me);
			At += T->GetVelocity() * (FVector::Dist(Me, At) / FMath::Max(ArrowSpeed, 100.f));      // (where it will be)
		}
		const float Dist = FVector::Dist2D(Me, At);
		if (Dist <= Range)
		{
			if (Phase == EPhase::Rest || bMoveShot)
			{
				AimPoint = At;
				bHasAim = true;
			}
			const double Now = Unit->GetWorld()->GetTimeSeconds();
			LastFightAt = Now;
			if (Phase == EPhase::Rest && !bLooseQueued && Now >= ReadyAt && !LineOfFire(Unit, At, T))
			{
				ReadyAt = Now + 0.4f;       // (no clear line from here: she walks on, and looks again in a moment)
			}
			else if (Phase == EPhase::Rest && !bLooseQueued && Now >= ReadyAt)
			{
				// (her own beat, as standing: MoveShotSlow times as long until the next)
				ReadyAt = Now + FMath::Max(ShotInterval * MoveShotSlow, 0.3f) * (1.f + FMath::FRandRange(-ShotJitter, ShotJitter));
				LastShotAt = Now;
				ShotAt = T;
				bQuick = false;
				bLooseQueued = true;
				bMoveShot = true;
				UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s draws on the move at %s (%.0f cm)"), *Unit->GetDisplayName(), *T->GetName(), Dist);
			}
		}
		else if (Mode == EMode::None && Dist > Range * 1.3f)
		{
			MoveTarget = nullptr;       // well out of her reach: she lets it go and walks on
		}
	}
	// the shot on the move: she faces her aim and slows to a drawing walk until the arrow has left
	const bool bOn = bMoveShot && (Phase != EPhase::Rest || bLooseQueued) && Phase != EPhase::Loose;
	if (!bOn && Phase == EPhase::Rest && !bLooseQueued)
	{
		bMoveShot = false;
	}
	if (bOn != bMoveFacing)
	{
		bMoveFacing = bOn;
		if (UCharacterMovementComponent* Move = Unit->GetCharacterMovement())
		{
			Move->bOrientRotationToMovement = !bOn;
		}
	}
	// her pace: any draw under way (on the move, or one begun standing that an order now walks her away from, or a
	// draw held) slows her to DrawMoveScale, as the played archer's hands do; the arrow away, her own pace again
	const bool bDrawing = (Phase != EPhase::Rest || bLooseQueued) && Phase != EPhase::Loose && Unit->IsAlive();
	if (bDrawing != bMoveCapped)
	{
		bMoveCapped = bDrawing;
		Unit->MoveSpeedCap = bDrawing ? Unit->WalkSpeed * DrawMoveScale : 0.f;
	}
}

// ------------------------------------------------------------------------------------------------ a shot

bool UVLArcherCombat::ViewLaunch(AVLKing* Unit, APlayerController* PC, FVector& OutFrom) const
{
	FVector Rest, O, D;
	if (CVarBowFromView.GetValueOnGameThread() == 0 || !PC || !Unit->FirstPersonArrowStart(Rest) || !Unit->GetAimRay(PC, O, D))
	{
		return false;
	}
	UWorld* World = Unit->GetWorld();
	FVector P;
	bool bSky = false;
	AActor* Aimed = nullptr;
	if (!World || !Unit->GetAimPointAlong(O, D, P, SkyAimDistance, &bSky, &Aimed))
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLArcherViewLaunch), true, Unit);
	if (const AActor* Tower = Unit->GarrisonIn.Get())
	{
		Params.AddIgnoredActor(Tower);
	}
	// the first thing a stretch meets, units and the leaves the camera cuts away passed through (as the aim passes them)
	auto Meets = [&](const FVector& A, const FVector& B, FHitResult& Hit)
	{
		FCollisionQueryParams Q = Params;
		for (int32 Try = 0; Try < 6; ++Try)
		{
			if (!World->LineTraceSingleByChannel(Hit, A, B, ECC_Visibility, Q))
			{
				return false;
			}
			const AActor* Struck = Hit.GetActor();
			if (!Struck || !(Struck->IsA<APawn>() || Struck->ActorHasTag(TEXT("Canopy"))))
			{
				return true;
			}
			Q.AddIgnoredActor(Struck);
		}
		return false;
	};
	// A launch point is good when the eye sees it (the bow is not through a wall he stands against) and the arrow's
	// arc from it, as Loose will fly it, reaches the crosshair's point: it meets nothing on the way, or meets the
	// thing under the crosshair, or meets something within a few centimetres of that point (the ground at a mark).
	const float Slack = FMath::Max(30.f, 0.02f * float(FVector::Dist(O, P)));
	auto Good = [&](const FVector& C)
	{
		FHitResult Hit;
		if (Meets(O, C, Hit))
		{
			return false;
		}
		if (bSky)
		{
			return !Meets(C, C + D * FVector::Dist(O, P), Hit);
		}
		const float Gravity = ShotGravity(C, P);
		FVector Way;
		UVLArrows::SolveArc(C, P, ArrowSpeed, Gravity, Way);
		const float Flat = float(FVector::Dist2D(C, P));
		const float Flight = Flat / FMath::Max(float(FVector2D(Way.X, Way.Y).Size()) * ArrowSpeed, 1.f);
		const int32 Pieces = FMath::Clamp(FMath::CeilToInt(Flat / 500.f), 1, 6);
		FVector A = C;
		for (int32 i = 1; i <= Pieces; ++i)
		{
			const float T = Flight * float(i) / float(Pieces);
			const FVector B = i == Pieces ? P : C + Way * ArrowSpeed * T - FVector(0.f, 0.f, 0.5f * Gravity * T * T);
			if (Meets(A, B, Hit))
			{
				const AActor* What = Hit.GetActor();
				return (Aimed && What && (What == Aimed || What->GetAttachParentActor() == Aimed || What->GetOwner() == Aimed))
					|| FVector::DistSquared(Hit.ImpactPoint, P) <= FMath::Square(Slack);
			}
			A = B;
		}
		return true;
	};
	// NEAR TARGETS. The bow is a hand's breadth right of and below the eye, so close up its line can meet an edge the
	// crosshair's ray clears (a doorway, a crenel, a tree trunk at the side). Then the launch comes in from the bow
	// towards the crosshair's own ray, halfway and then onto it, at the bow's depth: the first of the three that has
	// a clear way is taken, still one straight flight (no blend). On the ray itself the arrow flies the crosshair's own
	// line, which the aim found clear, and is seen leaving from the middle of the view for that one shot.
	const FVector OnRay = O + D * FMath::Max(float(FVector::DotProduct(Rest - O, D)), 10.f);
	const FVector Tries[3] = { Rest, FMath::Lerp(Rest, OnRay, 0.5f), OnRay };
	int32 Took = 2;
	for (int32 i = 0; i < 2; ++i)
	{
		if (Good(Tries[i]))
		{
			Took = i;
			break;
		}
	}
	OutFrom = Tries[Took];
	if (ArcherLogOn())
	{
		static const TCHAR* Names[3] = { TEXT("the first-person bow"), TEXT("halfway to the crosshair's ray (the bow's way was blocked)"), TEXT("on the crosshair's ray (the bow's way was blocked)") };
		UE_LOG(LogSovereignRealms, Log, TEXT("%s's arrow is launched from %s, %.0f cm from the eye, at %s %.0f cm off%s"), *Unit->GetDisplayName(), Names[Took],
			FVector::Dist(O, OutFrom), *P.ToCompactString(), FVector::Dist(O, P), bSky ? TEXT(" (the sky)") : TEXT(""));
	}
	return true;
}

void UVLArcherCombat::Loose(AVLKing* Unit)
{
	UVLArrows* Arrows = UVLArrows::Get(Unit);
	if (!Arrows)
	{
		return;
	}
	// FROM THE BOW SEEN (2026-12-10). In first person the arrow leaves the view model's bow and flies, really, from
	// there to the crosshair's point (ViewLaunch; the joining player's point comes with his buttons, NetInFrom): the
	// arrow, its streak, the hits and both players' screens share one straight flight. Otherwise from her hands.
	FVector Tip = ArrowTip;
	if (bHands)
	{
		FVector From;
		if (Unit->IsRemotelyPlayed())
		{
			if (!NetInFrom.IsZero() && NetInFrom.SizeSquared() <= FMath::Square(ViewLaunchReach))
			{
				Tip = Unit->GetActorLocation() + NetInFrom;
			}
		}
		else if (ViewLaunch(Unit, Cast<APlayerController>(Unit->GetController()), From))
		{
			Tip = From;
		}
	}
	FVector Dir = ArrowWay;
	bool bReach = true;
	// In the player's hands the arrow goes to what the crosshair is on, exactly, on its arc. Her spread is put in the
	// aim, not the launch: a point of the same surface (the ground, a wall, a dummy) within distance x tan(HeroSpread)
	// of the crosshair's, or across the shot on a foe's body. (Turning the launch by the spread instead carried these
	// fast, flat arrows, which come down at only 1-3 degrees, far along the ground or over the top of what they were
	// aimed at: 0.3 degrees up landed up to 1.9 m beyond the crosshair at 30 m, 2.7 m at 50 m.) The crosshair on the
	// sky: it flies the way the crosshair points, off by up to HeroSpread.
	FVector At = AimPoint;
	bool bExact = false, bSky = false;
	if (bHands && bHasAim)
	{
		APlayerController* PC = Cast<APlayerController>(Unit->GetController());
		FVector O, D;
		if (TestAimTime > 0.f)
		{
			bExact = true;          // (vl.Bow aim: that point)
		}
		else if (PC && Unit->GetAimRay(PC, O, D))
		{
			FVector P;
			if (Unit->GetAimPointAlong(O, D, P, SkyAimDistance, &bSky))
			{
				At = P;
				bExact = true;
				const float Spread = FMath::DegreesToRadians(FMath::Max(HeroSpread, 0.f));
				const float R = float(FVector::Dist(Tip, P)) * FMath::Tan(Spread);
				if (bSky)
				{
					Dir = Spread > 0.f ? FMath::VRandCone(D, Spread) : D;
				}
				else if (R > 0.5f)
				{
					// a point of the same surface within R (the spread at that distance), or across the shot for a foe's body
					UWorld* World = Unit->GetWorld();
					FCollisionQueryParams Params(SCENE_QUERY_STAT(VLArcherSpread), true, Unit);
					FHitResult Hit;
					const bool bSurface = World->LineTraceSingleByChannel(Hit, P - D * 20.f, P + D * 20.f, ECC_Visibility, Params);
					const FVector N = bSurface ? FVector(Hit.ImpactNormal) : (Tip - P).GetSafeNormal(UE_SMALL_NUMBER, -D);
					FVector A = FVector::CrossProduct(N, FVector::UpVector);
					A = A.SizeSquared() > 0.01f ? A.GetSafeNormal() : FVector::CrossProduct(N, FVector::ForwardVector).GetSafeNormal();
					const FVector B = FVector::CrossProduct(N, A);
					const float Turn = FMath::FRandRange(0.f, 2.f * UE_PI), Far = R * FMath::Sqrt(FMath::FRand());
					FVector Q = P + (A * FMath::Cos(Turn) + B * FMath::Sin(Turn)) * Far;
					if (bSurface)
					{
						FHitResult Onto;
						Q = World->LineTraceSingleByChannel(Onto, Q + N * 30.f, Q - N * 30.f, ECC_Visibility, Params) ? FVector(Onto.ImpactPoint) : P;
					}
					At = Q;
				}
			}
		}
	}
	// the pull on this arrow: what gives the shallow arc wanted over this distance (the same for the aim and the flight).
	// A charged draw let go early (ShotCharge < 1) flies slower under the same pull as a full one, and hurts less
	const float Charge = FMath::Clamp(ShotCharge, 0.05f, 1.f);
	const float Speed = ArrowSpeed * Charge;
	const float Gravity = bHasAim ? ShotGravity(Tip, At) : ArrowGravity;
	if (bHasAim && !bSky)
	{
		bReach = UVLArrows::SolveArc(Tip, At, Speed, Gravity, Dir);
	}
	FRotator Way = Dir.Rotation();
	if (!bExact)
	{
		// not every arrow of a volley flies the same. At a spot of the ground the same error up or down carries an
		// arrow further along the ground the flatter it comes in (by 1 / the slope it comes down at): less of it, by
		// that slope, so that it lands about as far off along the ground as across. (It was scaled by the pull, which
		// since ArrowSpeed 6210 is always the full one: 0.8 degrees landed up to 5 m off at 28 m.)
		float PitchSpread = bHands ? HeroSpread : SpreadPitch;
		if (Mode == EMode::Ground && !bHands)
		{
			const float Flat = FMath::Max(float(FVector::Dist2D(Tip, At)), 1.f);
			const float Across = FMath::Max(float(FVector2D(Dir.X, Dir.Y).Size()) * ArrowSpeed, 1.f);
			const float Down = Gravity * (Flat / Across) - float(Dir.Z) * ArrowSpeed;      // cm/s down, as it lands
			PitchSpread *= FMath::Clamp(Down / Across, 0.f, 1.f);
		}
		Way.Yaw += FMath::FRandRange(-1.f, 1.f) * (bHands ? HeroSpread : SpreadYaw);
		Way.Pitch += FMath::FRandRange(-1.f, 1.f) * PitchSpread;
		Dir = Way.Vector();
	}
	// (an attack-ground order's arrow: the building it lands in takes it, whoever's: UVLArrows' bForce)
	Arrows->Fire(Unit, Tip, Dir * Speed, Gravity, Unit->GarrisonIn.Get(), ArrowDamage * Charge, Mode == EMode::Ground && !bHands);
	if (Unit->GetNetMode() != NM_Standalone)
	{
		Unit->ForceNetUpdate();     // (multiplayer: the joining game's copy lets its string go now, not at its next update)
	}
	++Shots;
	if (bChargedDraw && bHands)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s looses a %s arrow %d: %.0f%% of a full one, damage %.1f, speed %.0f cm/s%s"), *Unit->GetDisplayName(),
			Charge < 1.f ? TEXT("part-drawn") : bTapShot ? TEXT("tapped (draw finished)") : TEXT("fully drawn"), Shots, Charge * 100.f, ArrowDamage * Charge, Speed, bReach ? TEXT("") : TEXT(" (falls short of the aim)"));
	}
	ShotCharge = 1.f;
	bLooseNow = false;
	bTapShot = false;
	if (Unit->IsRemotelyPlayed())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: %s looses arrow %d by the joining player's hands"), *Unit->GetDisplayName(), Shots);
	}
	if (ArcherLogOn())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s looses arrow %d from %s at %s (%.0f cm off%s): pitch %.1f yaw %.1f, pull %.0f, she faces %.1f"), *Unit->GetDisplayName(), Shots, *Tip.ToCompactString(),
			*At.ToCompactString(), FVector::Dist2D(Tip, At), bReach ? (bSky ? TEXT(", the sky") : TEXT("")) : TEXT(", OUT OF REACH"), Way.Pitch, Way.Yaw, Gravity, Unit->GetActorRotation().Yaw);
	}
	if (ArcherLogOn() && bHands)
	{
		// (for measuring the aim) what is drawn under the crosshair: the first thing its ray meets from the camera
		APlayerController* PC = Cast<APlayerController>(Unit->GetController());
		FVector O, D;
		if (PC && Unit->GetAimRay(PC, O, D))
		{
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(VLArcherCrosshair), true, Unit);
			const bool bHit = Unit->GetWorld()->LineTraceSingleByChannel(Hit, O, O + D * 80000.f, ECC_Visibility, Params);
			UE_LOG(LogSovereignRealms, Log, TEXT("aimtest shot %d: eye %s dir %s crosshair %s on %s, aim %s, tip %s"), Shots, *O.ToCompactString(), *D.ToCompactString(),
				bHit ? *Hit.ImpactPoint.ToCompactString() : TEXT("sky"), bHit && Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("-"), *At.ToCompactString(), *Tip.ToCompactString());
		}
	}
}

void UVLArcherCombat::TickShot(AVLKing* Unit, float Dt)
{
	const float Scale = (bQuick ? FMath::Max(QuickScale, 0.1f) : 1.f) * (bMoveShot ? FMath::Max(MoveDrawSlow, 0.1f) : 1.f);     // (on the move: a slower draw)
	const bool bWanted = bWantDraw || bLooseQueued;
	PhaseTime += Dt;
	auto Go = [this](EPhase Next)
	{
		Phase = Next;
		PhaseTime = 0.f;
	};
	// she turns to what she aims at, and the shot is raised to reach it
	const bool bAiming = bHasAim && (bBattle || bEngaged || Phase != EPhase::Rest);
	bool bFacing = true;
	if (bAiming)
	{
		const FVector Me = Unit->GetActorLocation();
		const FVector Flat(AimPoint.X - Me.X, AimPoint.Y - Me.Y, 0.f);
		if (Flat.SizeSquared() > 25.f)
		{
			const float WantYaw = Flat.Rotation().Yaw;
			FRotator Now = Unit->GetActorRotation();
			Now.Yaw = FMath::FixedTurn(Now.Yaw, WantYaw, TurnRate * Dt);
			if (!Unit->IsNetCopy() || bHands)
			{
				Unit->SetActorRotation(Now);        // (a copy is turned by the host; but the one this game's player plays, here)
			}
			bFacing = FMath::Abs(FMath::FindDeltaAngleDegrees(Now.Yaw, WantYaw)) <= FaceWithin;
		}
		FVector Dir;
		const FVector BowAt = Me + FVector(0.f, 0.f, 45.f);
		UVLArrows::SolveArc(BowAt, AimPoint, ArrowSpeed, ShotGravity(BowAt, AimPoint), Dir);
		const float Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(Dir.Z), -1.f, 1.f))), -40.f, 50.f);
		AimPitch = FMath::FInterpTo(AimPitch, Pitch, Dt, 10.f);
	}
	else
	{
		AimPitch = FMath::FInterpTo(AimPitch, 0.f, Dt, 6.f);
	}
	const bool bUp = Phase != EPhase::Rest || bWantDraw || bLooseQueued || (Mode != EMode::None && bEngaged) || bNetUp;
	AimW = FMath::FInterpConstantTo(AimW, bUp ? 1.f : 0.f, Dt, 1.f / FMath::Max(RaiseSeconds, 0.02f));

	switch (Phase)
	{
	case EPhase::Rest:
		if (bWanted)
		{
			Go(EPhase::Reach);
		}
		else
		{
			bQuick = false;
			ShotCharge = 1.f;       // (a charged draw let down, or nothing under way: the next arrow is a full one until let go early)
			bLooseNow = false;
			bTapShot = false;
		}
		break;
	case EPhase::Reach:
		if (!bWanted)
		{
			Go(EPhase::Rest);
		}
		else if (PhaseTime >= ReachSeconds * Scale)
		{
			ShowArrow(true);        // an arrow in her hand (the quiver keeps its own)
			Go(EPhase::Nock);
		}
		break;
	case EPhase::Nock:
		if (!bWanted)
		{
			ShowArrow(false);
			Go(EPhase::Rest);
		}
		else if (PhaseTime >= NockSeconds * Scale && AimW > 0.9f)
		{
			if (UVLArrows* Creak = UVLArrows::Get(this); Creak && GetOwner())
			{
				Creak->PlayDraw(GetOwner()->GetActorLocation() + FVector(0.f, 0.f, 60.f));     // the bow creaks as it is drawn
			}
			Go(EPhase::Draw);
		}
		break;
	case EPhase::Draw:
		if (!bWanted)
		{
			ShowArrow(false);
			Go(EPhase::Rest);
		}
		else if (bLooseNow && bLooseQueued && (bFacing || PhaseTime > 0.7f))
		{
			// a charged draw let go part way (ReleaseCharged): the arrow leaves now, from the string where it is
			bLooseQueued = false;
			Loose(Unit);
			ShowArrow(false);
			Go(EPhase::Loose);
		}
		else if (PhaseTime >= DrawSeconds * Scale)
		{
			HoldTime = 0.f;
			Go(EPhase::Hold);
		}
		break;
	case EPhase::Hold:
		HoldTime += Dt;
		if (!bWanted)
		{
			ShowArrow(false);       // let down
			Go(EPhase::Rest);
		}
		else if (bLooseQueued && (bFacing || HoldTime > 0.7f) && !bHands && bHasAim && !LineOfFire(Unit, AimPoint, ShotAt.Get()))
		{
			// (on orders: the line was clear when she reached for the arrow, but she has walked on as she drew, or the
			// foe has gone behind something: she lets the string down, and the next shot's look finds her a line)
			bLooseQueued = false;
			ShowArrow(false);
			Go(EPhase::Rest);
			if (const UWorld* World = Unit->GetWorld())
			{
				ReadyAt = FMath::Max(ReadyAt - FMath::Max(ShotInterval, 0.2f), World->GetTimeSeconds() + 0.3);
			}
			UE_CLOG(ArcherLogOn(), LogSovereignRealms, Log, TEXT("%s lets her string down: no clear line at the loose"), *Unit->GetDisplayName());
		}
		else if (bLooseQueued && (bFacing || HoldTime > 0.7f))
		{
			bLooseQueued = false;
			Loose(Unit);
			ShowArrow(false);
			Go(EPhase::Loose);
		}
		break;
	case EPhase::Loose:
		if (PhaseTime >= LooseSeconds)
		{
			bQuick = false;
			Go(bWantDraw || bLooseQueued ? EPhase::Reach : EPhase::Rest);
		}
		break;
	}
	const bool bOnArrow = Phase != EPhase::Rest;
	HandW = FMath::FInterpConstantTo(HandW, bOnArrow ? 1.f : 0.f, Dt, bOnArrow ? 1.f / FMath::Max(ReachSeconds * Scale * 0.8f, 0.02f) : 1.f / 0.28f);
}

// ------------------------------------------------------------------------------------------------ the pose

void UVLArcherCombat::Pose(AVLKing* Unit, float Dt)
{
	// (every joint is read from and written to the unit's pose buffer, AVLKing::Rig...: the same turns and places as
	// the components had, without moving ~70 of them at every write)
	const FQuat FigQ = Unit->RigWorldRot(AVLKing::RigFigure);
	const FVector Up = FigQ.GetUpVector(), Fwd = FigQ.GetForwardVector(), Right = FigQ.GetRightVector();
	const float W = ArcherSmooth(AimW);
	const float Scale = bQuick ? FMath::Max(QuickScale, 0.1f) : 1.f;
	// the bow in the right hand: every sideways measure of the pose is mirrored (Side -1)
	const float Side = bMirror ? -1.f : 1.f;

	// what the gait gave the bow arm (before it is changed; a right arm's roll is away from the body when negative)
	const FRotator Gait = Unit->RigRelRotator(iArmL);
	const float GaitSwing = FRotator::NormalizeAxis(Gait.Pitch), GaitOut = Side * FRotator::NormalizeAxis(Gait.Roll);

	// ---- a blow with the bow: wound back to her bow side, swept across her front, and back to the carry
	float BashW = 0.f, BashYaw = 0.f;
	if (BashTime >= 0.f)
	{
		const float U = FMath::Clamp(BashTime / FMath::Max(BashSeconds, 0.05f), 0.f, 1.f);
		BashYaw = U < 0.3f ? FMath::Lerp(0.f, -65.f, ArcherSmooth(U / 0.3f)) : FMath::Lerp(-65.f, 60.f, 1.f - FMath::Square(1.f - FMath::Clamp((U - 0.3f) / 0.3f, 0.f, 1.f)));
		BashYaw *= Side;
		BashW = FMath::Min(ArcherSmooth(U / 0.2f), 1.f - ArcherSmooth((U - 0.7f) / 0.3f));
	}
	// ---- aiming: the chest side on, the head still on the target
	if (W > 0.f || BashW > 0.f)
	{
		Unit->RigSetWorldRot(iChest, FQuat(Up, FMath::DegreesToRadians(Side * ChestTwist * W + BashYaw * 0.5f * BashW)) * Unit->RigWorldRot(iChest));
	}
	if (W > 0.f)
	{
		if (Head)
		{
			Unit->RigSetWorldRot(iHead, FQuat::Slerp(Unit->RigWorldRot(iHead), FigQ * FRotator(AimPitch * 0.4f, 0.f, 0.f).Quaternion(), W));
		}
	}
	const FQuat ChestQ = Unit->RigWorldRot(iChest);

	// ---- the bow arm. The bow is rigid in the fist, so where the bow is to stand decides the forearm.
	// carried: upright before the hip of her bow side, leaning forward a little (more at a run), its string towards her body
	const float Run = FMath::GetMappedRangeValueClamped(FVector2D(Unit->WalkSpeed, FMath::Max(Unit->RunSpeed, Unit->WalkSpeed + 1.f)), FVector2D(0.f, 1.f), float(Unit->GetVelocity().Size2D()));
	const float Lean = FMath::DegreesToRadians(CarryTilt + RunTilt * Run);
	const float In = FMath::DegreesToRadians(CarryStringIn);
	const FQuat ForeCarry = ArcherFrame(Up * FMath::Cos(Lean) + Fwd * FMath::Sin(Lean), -Fwd * FMath::Cos(In) + Right * (Side * FMath::Sin(In))) * BowRestFrame;
	const FQuat UpperCarry = ChestQ * FRotator(CarryArmPitch + CarrySwing * GaitSwing, 0.f, Side * (CarryArmOut + 0.3f * GaitOut)).Quaternion();
	FQuat UpperQ = UpperCarry, ForeQ = ForeCarry;
	const FVector Aim = FigQ.RotateVector(FRotator(AimPitch, 0.f, 0.f).Vector());
	const FVector Cheek = (Head ? Unit->RigWorldLoc(iHead) : Unit->RigWorldLoc(iChest) + Up * 30.f) + FigQ.RotateVector(FVector(Anchor.X, Side * Anchor.Y, Anchor.Z));
	if (W > 0.f)
	{
		// aimed: upright in the plane of the shot, the string straight back along it; the grip as far out along the
		// line of the arrow (which passes her cheek) as the upper arm lets the elbow go
		const FVector Along = (Up - Aim * FVector::DotProduct(Up, Aim)).GetSafeNormal(UE_SMALL_NUMBER, Up);
		const FQuat ForeAim = ArcherFrame(Along, -Aim) * BowRestFrame;
		const FVector Shoulder = Unit->RigWorldLoc(iArmL);
		const FVector C0 = Cheek - Along * NockAbove - ForeAim.RotateVector(GripL) - Shoulder;
		const float B = FVector::DotProduct(C0, Aim);
		const float Under = B * B - C0.SizeSquared() + UpperL.SizeSquared();
		const float T = -B + (Under > 0.f ? FMath::Sqrt(Under) : 0.f);
		const FVector Elbow = C0 + Aim * T;
		const FQuat UpperAim = FQuat::FindBetweenNormals(ChestQ.RotateVector(UpperL.GetSafeNormal()), Elbow.GetSafeNormal(UE_SMALL_NUMBER, Aim)) * ChestQ;
		UpperQ = FQuat::Slerp(UpperCarry, UpperAim, W);
		ForeQ = FQuat::Slerp(ForeCarry, ForeAim, W);
		if (HoldTremble > 0.f && Phase == EPhase::Hold)
		{
			// held at full draw the bow arm trembles a little (two uneven shakes, up and across, as first person's),
			// coming on over a moment of the hold
			const float Clock = float(Unit->GetWorld()->GetTimeSeconds());
			const float Shake = FMath::DegreesToRadians(HoldTremble) * ArcherSmooth(HoldTime / 0.35f) * W;
			const float ShakeUp = FMath::Sin(Clock * 41.f) * 0.62f + FMath::Sin(Clock * 27.f) * 0.38f;
			const float ShakeSide = FMath::Sin(Clock * 33.f + 1.3f) * 0.6f + FMath::Sin(Clock * 19.f + 0.4f) * 0.4f;
			ForeQ = FQuat(Right, Shake * ShakeUp) * FQuat(Up, Shake * ShakeSide) * ForeQ;
		}
	}
	if (BashW > 0.f)
	{
		// the bow held out like a staff, level, pointing where the swipe has got to
		const float Yaw = FMath::DegreesToRadians(BashYaw);
		const FVector Out = (Fwd * FMath::Cos(Yaw) + Right * FMath::Sin(Yaw)) * 0.97f + Up * 0.24f;
		UpperQ = FQuat::Slerp(UpperQ, ChestQ * FRotator(58.f, BashYaw * 0.45f, Side * 14.f).Quaternion(), BashW);
		ForeQ = FQuat::Slerp(ForeQ, ArcherFrame(Out, -Up) * BowRestFrame, BashW);
	}
	Unit->RigSetWorldRot(iArmL, UpperQ);
	Unit->RigSetWorldRot(iForeL, ForeQ);

	// ---- the bow as it now stands
	const FTransform BowT = Unit->RigWorld(iBow);
	const FVector Grip = BowT.GetLocation();
	const FVector Along = BowT.GetRotation().RotateVector(BowAxis);
	const FVector Shot = -BowT.GetRotation().RotateVector(BowString);       // the way an arrow on the string points
	const FVector Brace = BowT.TransformPositionNoScale(StringMid + BowAxis * NockAbove);     // the nocking point, the string at rest
	const FVector Shelf = Grip + Along * NockAbove;                         // where the arrow lies on the bow
	// (drawn no further than the arrow is long: its point stays beyond the bow)
	const float MaxDraw = VLArrowGeom::Length - float(FVector::DotProduct(StringMid, BowString)) - 6.f;
	const float DrawLength = FMath::Clamp(float(FVector::DotProduct(Brace - Cheek, Shot)), 10.f, FMath::Max(MaxDraw, 11.f));
	const FVector Full = Brace - Shot * DrawLength;

	// ---- the string hand
	FVector HandAt = Full;
	bool bStringHeld = false;
	if (HandW > 0.f || Phase != EPhase::Rest)
	{
		const FVector QuiverAt = Quiver ? Unit->RigWorld(iQuiver).TransformPositionNoScale(QuiverAxis.GetSafeNormal() * (QuiverMouth + GrabAbove))
			: Unit->RigWorldLoc(iArmR) - Fwd * 30.f + Up * 8.f;
		const FVector PoleReach = Fwd * 0.3f + Right * (Side * 0.8f) + Up * 0.6f;
		const FVector PoleDraw = -Fwd * 0.5f + Right * (Side * 0.85f) + Up * 0.05f;
		FVector Goal = Full, Pole = PoleDraw;
		switch (Phase)
		{
		case EPhase::Reach:
			Goal = QuiverAt;
			Pole = PoleReach;
			break;
		case EPhase::Nock:
		{
			const float U = ArcherSmooth(PhaseTime / FMath::Max(NockSeconds * Scale, 0.01f));
			const FVector Round = (QuiverAt + Brace) * 0.5f + Right * (Side * 14.f) + Up * 6.f;      // round her head, not through it
			Goal = FMath::Lerp(FMath::Lerp(QuiverAt, Round, U), FMath::Lerp(Round, Brace, U), U);
			Pole = FMath::Lerp(PoleReach, PoleDraw, U);
			break;
		}
		case EPhase::Draw:
		{
			// (Minecraft's three pulling stages where asked for, else one even pull)
			const float Pull = FMath::Clamp(PhaseTime / FMath::Max(DrawSeconds * Scale, 0.01f), 0.f, 1.f);
			Goal = FMath::Lerp(Brace, Full, DrawStages >= 3 ? ArcherStagedDraw(Pull) : ArcherSmooth(Pull));
			bStringHeld = true;
			break;
		}
		case EPhase::Hold:
			bStringHeld = true;
			break;
		case EPhase::Loose:
			Goal = Full - Shot * 4.f;       // the hand comes off the string, back past her cheek
			break;
		default:
			break;
		}
		FQuat UpperIK, ForeIK;
		ArcherSolveArm(Unit->RigWorldLoc(iArmR), ChestQ, UpperR, GripR, Goal, Pole, UpperIK, ForeIK);
		const float H = ArcherSmooth(HandW);
		const FQuat UpperNow = Unit->RigWorldRot(iArmR), ForeNow = Unit->RigWorldRot(iForeR);
		Unit->RigSetWorldRot(iArmR, FQuat::Slerp(UpperNow, UpperIK, H));
		Unit->RigSetWorldRot(iForeR, FQuat::Slerp(ForeNow, ForeIK, H));
		HandAt = Unit->RigWorld(iForeR).TransformPositionNoScale(GripR);
	}

	// ---- the string: straight between the limbs, or from each limb to the hand that draws it
	if (StringU && StringL && (bStringHeld || bStringDrawn))
	{
		bStringDrawn = bStringHeld;
		const FVector Apex = bStringHeld ? BowT.InverseTransformPositionNoScale(HandAt) : StringMid;
		for (int32 Half = 0; Half < 2; ++Half)
		{
			const int32 Joint = Half == 0 ? iStringU : iStringL;
			const FVector& End = Half == 0 ? StringEndU : StringEndL;
			const FQuat& Fix = Half == 0 ? StringFixU : StringFixL;
			const FVector Rest = StringMid - End, Now = Apex - End;
			const float RestLength = FMath::Max(float(Rest.Size()), 1.f);
			Unit->RigSetRelRot(Joint, FQuat::FindBetweenNormals(Rest / RestLength, Now.GetSafeNormal(UE_SMALL_NUMBER, Rest / RestLength)) * Fix.Inverse());
			Unit->RigSetRelScale(Joint, FVector(1.f, 1.f, FMath::Max(float(Now.Size()) / RestLength, 0.05f)));
		}
	}

	// ---- the arrow in her hand: its nock in the fist, turning from the quiver's line to the bow's, then on the string
	if (ArrowJoint && bArrowShown)
	{
		FVector Way = (Shelf - HandAt).GetSafeNormal(UE_SMALL_NUMBER, Shot);
		if (Phase == EPhase::Nock && Quiver)
		{
			const FVector Down = -Unit->RigWorldRot(iQuiver).RotateVector(QuiverAxis.GetSafeNormal());
			const float U = ArcherSmooth(PhaseTime / FMath::Max(NockSeconds * Scale * 0.7f, 0.01f));
			Way = FMath::Lerp(Down, Way, U).GetSafeNormal(UE_SMALL_NUMBER, Way);
		}
		ArrowWay = Way;
		ArrowTip = HandAt + Way * VLArrowGeom::Length;
		Unit->RigSetWorldLocRot(iArrow, HandAt + Way * VLArrowGeom::NockOffset, FQuat::FindBetweenNormals(VLArrowGeom::Dir.GetSafeNormal(), Way));
	}
	else
	{
		ArrowWay = Shot;
		ArrowTip = Brace + Shot * VLArrowGeom::Length;
	}
}

void UVLArcherCombat::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AVLKing* Unit = Cast<AVLKing>(GetOwner());
	if (!Unit || !Setup(Unit))
	{
		return;
	}
	if (Unit->IsNetCopy())
	{
		NetSendHands(Unit, DeltaTime);  // (the one its player plays: the buttons go to the host)
		NetMirror(Unit, DeltaTime);     // (the joining player's game: the host's shot, shown)
		return;
	}
	TickHands(Unit, DeltaTime);
	if (Pending.IsValid())
	{
		// a target given her while an arrow was on its way: once it has left the string (or what it was drawn on has
		// fallen), on to the new one
		const UVLBattle* Battle = UVLBattle::Get(this);
		const AActor* Drawn = ShotAt.Get();
		if (Battle && !Battle->IsAlive(Pending.Get()))
		{
			Pending = nullptr;
		}
		else if (!ShotUnderway() || !Drawn || (Battle && !Battle->IsAlive(Drawn)))
		{
			TakePending(Unit);
		}
	}
	TickOrders(Unit, DeltaTime);
	TickMoveShots(Unit, DeltaTime);
	if (Unit->RigPosedAtTick())
	{
		Pose(Unit, DeltaTime);      // (as the shot stands: its arrow leaves from where this puts it)
	}
	TickShot(Unit, DeltaTime);
	if (bHands && Unit->IsRemotelyPlayed())
	{
		// (multiplayer, the archer the joining player plays: Jonathan, the Spy) the draw shows on that player's screen
		// from the host's word (NetMirror). A unit whose words have not changed for a while is sent only twice a second
		// (adaptive net update frequency), so a draw begun or let down now goes at once, not up to half a second late
		const uint8 Was = Unit->NetBow;
		NetFill(Unit);
		if (Unit->NetBow != Was)
		{
			Unit->ForceNetUpdate();
		}
	}
	if (Unit->KindId() == EVLUnitKind::Spy)
	{
		// the Spy's spyglass is in its drawing hand: put away while it shoots, halfway to the quiver, and back halfway
		// from the string (UVLSpy eases the glass down from the eye and up again by the same hand's weight)
		if (USceneComponent* Glass = Unit->GetJoint(TEXT("Spyglass")))
		{
			const bool bShow = HandW < 0.5f;       // (put away as the hand goes for an arrow, back as it comes off the string)
			if (Glass->IsVisible() != bShow)
			{
				Glass->SetVisibility(bShow, true);
			}
		}
	}
	// While a shot is on its way the figure is posed in every Tick, seen or not: the arrow leaves from where the pose
	// has it (a shot takes several frames to get to the loose, so the pose is there in time). Otherwise the unit poses
	// her, bow arm and all, only when she is seen (AVLKing::RigLate).
	const bool bShot = Phase != EPhase::Rest || bWantDraw || bLooseQueued;
	Unit->RigDemandPose(bShot);
	// nothing at all to do (no order, not the player's, the bow down and at rest): no tick until something wakes it
	// (an order, the player's hands, vl.Bow)
	if (!bShot && !bHands && Mode == EMode::None && !Pending.IsValid() && !MoveTarget.IsValid() && !bMoveFacing && !bMoveCapped && BashTime < 0.f && AimW <= 0.f && HandW <= 0.f && AimPitch == 0.f && !bStringDrawn && !bTestDraw
		&& TestAimTime <= 0.f && TestLookTime <= 0.f && !Cast<APlayerController>(Unit->GetController()))
	{
		SetComponentTickEnabled(false);
	}
}

void UVLArcherCombat::NetFill(AVLKing* Unit) const
{
	const bool bUp = Phase != EPhase::Rest || bWantDraw || bLooseQueued || (Mode != EMode::None && bEngaged) || bBattle;
	// bit 0 drawing, bit 1 the bow up, bit 2 a quick shot, bits 3..7 the count of shots loosed (each change: one more)
	Unit->NetBow = uint8(((bWantDraw || bLooseQueued) ? 1 : 0) | (bUp ? 2 : 0) | (bQuick ? 4 : 0) | ((Shots & 31) << 3));
	// what she aims at: an actor both games know (a unit, one of the level's), else the point
	AActor* At = (bUp && Mode == EMode::Actor) ? Target.Get() : nullptr;
	if (At && At->ActorHasTag(TEXT("Built")))
	{
		At = nullptr;
	}
	Unit->NetBowTarget = At;
	Unit->NetBowAim = (bUp && !At && bHasAim) ? AimPoint : FVector::ZeroVector;
}

void UVLArcherCombat::NetMirror(AVLKing* Unit, float Dt)
{
	const uint8 Net = Unit->NetBow;
	const int32 TheirShots = Net >> 3;
	bWantDraw = (Net & 1) != 0;
	bNetUp = (Net & 2) != 0;
	bQuick = (Net & 4) != 0;
	bLooseQueued = false;
	if (const AActor* At = Unit->NetBowTarget)
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		AimPoint = Battle ? Battle->AimPoint(At, Unit->GetActorLocation()) : At->GetActorLocation();
		bHasAim = true;
	}
	else
	{
		AimPoint = Unit->NetBowAim;
		bHasAim = !AimPoint.IsZero();
	}
	if (bHands && bLocalAim)
	{
		AimPoint = LocalAim;        // (the one this game's player plays: where its own crosshair is, now)
		bHasAim = true;
	}
	bBattle = bNetUp;
	if (NetShotsSeen < 0)
	{
		NetShotsSeen = TheirShots;
	}
	else if (TheirShots != NetShotsSeen)
	{
		// the host loosed: the string is let go here (the arrow itself comes with the host's arrows)
		NetShotsSeen = TheirShots;
		ShowArrow(false);
		Phase = EPhase::Loose;
		PhaseTime = 0.f;
	}
	if (Unit->RigPosedAtTick())
	{
		Pose(Unit, Dt);
	}
	TickShot(Unit, Dt);
	if (Unit->KindId() == EVLUnitKind::Spy)
	{
		if (USceneComponent* Glass = Unit->GetJoint(TEXT("Spyglass")))
		{
			const bool bShow = HandW < 0.5f;       // (put away as the hand goes for an arrow, back as it comes off the string)
			if (Glass->IsVisible() != bShow)
			{
				Glass->SetVisibility(bShow, true);
			}
		}
	}
	// at rest with the bow down: no tick until the host's word changes (AVLKing::OnRep_NetBow)
	if (Phase == EPhase::Rest && !bWantDraw && !bNetUp && !bHands && AimW <= 0.f && HandW <= 0.f && AimPitch == 0.f && !bStringDrawn)
	{
		SetComponentTickEnabled(false);
	}
}

void UVLArcherCombat::NetSendHands(AVLKing* Unit, float Dt)
{
	APlayerController* PC = Cast<APlayerController>(Unit->GetController());
	UCharacterMovementComponent* Move = Unit->GetCharacterMovement();
	const bool bNow = PC && PC->IsLocalController() && Unit->IsHeroMode() && !Unit->IsDead();
	if (!bNow)
	{
		if (bHands)
		{
			bHands = false;
			bLocalAim = false;
			Unit->bRightMouseAims = false;
			Unit->MoveSpeedCap = 0.f;
			Move->bOrientRotationToMovement = true;
		}
		return;
	}
	bHands = true;
	// the same buttons TickHands reads, read here and sent: the host's TickHands does the drawing and the loosing
	const bool bSpy = Unit->KindId() == EVLUnitKind::Spy;
	if (!bSpy)
	{
		Unit->bRightMouseAims = true;
	}
	const AVLHUD* HUD = Cast<AVLHUD>(PC->GetHUD());
	const bool bMenu = HUD && HUD->bMenu;
	const bool bCmd = Unit->IsCommandMode();
	// (vl.Bow draw / aim: the scripted test's hands, as on the host)
	const bool bRightKey = bTestDraw || PC->IsInputKeyDown(EKeys::RightMouseButton) || PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis) > 0.4f;
	if ((PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && !CommandModifier(PC) && !Unit->HeroClickTaken()) || PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder))
	{
		++NetClicksOut;
	}
	FVector Point = FVector::ZeroVector;
	if (TestAimTime > 0.f)
	{
		TestAimTime -= Dt;
		Point = TestAim;
		bLocalAim = true;
	}
	else
	{
		bLocalAim = Unit->GetAimPoint(PC, Point, SkyAimDistance);
	}
	if (bLocalAim)
	{
		const FVector Me = Unit->GetActorLocation();
		FVector Flat(Point.X - Me.X, Point.Y - Me.Y, 0.f);
		const float Dist = Flat.Size();
		if (Dist < 200.f)
		{
			Flat = Dist > 5.f ? Flat / Dist : Unit->GetActorForwardVector();
			Point = FVector(Me.X + Flat.X * 200.f, Me.Y + Flat.Y * 200.f, Point.Z);
		}
		LocalAim = Point;
	}
	// (the Spy: the left button held, bit 4; its press is the click above, so the host starts the draw from it)
	const bool bSpyLeft = bSpy && (bTestDraw || PC->IsInputKeyDown(EKeys::LeftMouseButton) || PC->IsInputKeyDown(EKeys::Gamepad_LeftShoulder));
	if (bSpy && bTestDraw && !(NetOutBits & 16))
	{
		++NetClicksOut;             // (vl.Bow draw 1: a press)
	}
	const uint8 Bits = uint8((bRightKey ? 1 : 0) | (bMenu ? 2 : 0) | (bCmd ? 4 : 0) | (bLocalAim ? 8 : 0) | (bSpyLeft ? 16 : 0));
	// at once when a button changes; ten times a second while drawing, and for a second after any change (the call is
	// unreliable: a lost one is made good by the next)
	NetSendClock += Dt;
	NetResend -= Dt;
	const bool bChanged = (Bits & 23) != (NetOutBits & 23) || NetClicksOut != NetClicksSent;
	if (bChanged)
	{
		NetResend = 1.f;
	}
	if (bChanged || (NetSendClock >= 0.1f && (bRightKey || bSpyLeft || NetResend > 0.f || Phase != EPhase::Rest)))
	{
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(PC))
		{
			// (and, looking through his eyes, where his arrow is to leave his view model's bow: from his unit, as the host
			// looses it from there, Loose; zero: from the figure's hands)
			FVector From;
			const FVector FromOff = ViewLaunch(Unit, PC, From) ? From - Unit->GetActorLocation() : FVector::ZeroVector;
			Mine->ServerBowInput(Unit, Bits, NetClicksOut, FVector_NetQuantize10(bLocalAim ? LocalAim : FVector::ZeroVector),
				FVector_NetQuantize10(FromOff.SizeSquared() <= FMath::Square(ViewLaunchReach) ? FromOff : FVector::ZeroVector));
		}
		NetOutBits = Bits;
		NetClicksSent = NetClicksOut;
		NetSendClock = 0.f;
	}
	// her pace and her facing while the bow is up, as the host has them (the move is predicted here)
	const bool bUp = (bRightKey && !bSpy && !bMenu && !bCmd) || bNetUp || Phase != EPhase::Rest;
	// (the Spy: the bow's while it is up, else its spyglass's, UVLSpy; given back once as the bow comes down)
	if (!bSpy || bUp || bCapped)
	{
		Unit->MoveSpeedCap = bUp ? Unit->WalkSpeed * HandsDrawMoveScale : 0.f;
		Move->bOrientRotationToMovement = !bUp;
	}
	bCapped = bSpy && bUp;
}

void UVLArcherCombat::NetTakeInput(uint8 Bits, uint8 Clicks, const FVector& Aim, const FVector& From)
{
	NetInBits = Bits;
	NetInAim = Aim;
	NetInFrom = From;
	const uint8 New = uint8(Clicks - NetClicksSeen);
	NetClicksSeen = Clicks;
	NetClicksPending = FMath::Min(NetClicksPending + int32(New), 3);
	SetComponentTickEnabled(true);
}

FString UVLArcherCombat::Describe() const
{
	const AVLKing* Unit = Cast<AVLKing>(GetOwner());
	if (!Unit || !bSetup)
	{
		return TEXT("(not set up)");
	}
	const FQuat FigQ = Unit->RigWorldRot(AVLKing::RigFigure);
	const FTransform BowT = Unit->RigWorld(iBow);
	const FVector Along = BowT.GetRotation().RotateVector(BowAxis), StringWay = BowT.GetRotation().RotateVector(BowString);
	const FVector Grip = Unit->GetActorTransform().InverseTransformPositionNoScale(BowT.GetLocation());
	const FVector Hand = Unit->RigWorld(iForeR).TransformPositionNoScale(GripR);
	const FVector Brace = BowT.TransformPositionNoScale(StringMid + BowAxis * NockAbove);
	const float Half = Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector At = OrderTarget();
	return FString::Printf(TEXT("%s%s%s, %s%s, aim %.2f hand %.2f pitch %.1f, %d loosed | bow: upright %.2f, string back %.2f right %.2f up %.2f, grip %.0f ahead %.0f right %.0f above her feet, hand to string %.0f cm, string x%.2f"),
		ArcherPhaseName(int32(Phase)), bBattle ? TEXT(" (battle)") : TEXT(""), bHands ? TEXT(" (played)") : TEXT(""),
		Mode == EMode::None ? TEXT("no order") : *FString::Printf(TEXT("%s %.0f cm off, %s"), Mode == EMode::Actor ? TEXT("target") : TEXT("spot"), FVector::Dist2D(Unit->GetActorLocation(), At),
			bEngaged ? TEXT("shooting") : bApproaching ? TEXT("walking in") : TEXT("waiting")),
		Unit->IsGarrisoned() ? TEXT(" on the tower") : TEXT(""), AimW, HandW, AimPitch, Shots,
		FVector::DotProduct(Along, FigQ.GetUpVector()), -FVector::DotProduct(StringWay, FigQ.GetForwardVector()), FVector::DotProduct(StringWay, FigQ.GetRightVector()),
		FVector::DotProduct(StringWay, FigQ.GetUpVector()), Grip.X, Grip.Y, Grip.Z + Half, FVector::Dist(Hand, Brace), StringU ? Unit->RigRelScale(iStringU).Z : 1.f);
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	void ArcherFind(UWorld* World, const FString& Who, TArray<AVLKing*>& Out)
	{
		Out.Reset();
		if (!World)
		{
			return;
		}
		if (Who.Equals(TEXT("selection"), ESearchCase::IgnoreCase) || Who.Equals(TEXT("sel"), ESearchCase::IgnoreCase))
		{
			if (UVLCommand* Command = UVLCommand::Get(World))
			{
				Command->GetSelection(Out);
			}
			return;
		}
		const FString Name = Who.Replace(TEXT("_"), TEXT(" "));
		for (TActorIterator<AVLKing> It(World); It; ++It)
		{
			if (Who.Equals(TEXT("all"), ESearchCase::IgnoreCase) || (Who.Equals(TEXT("troops"), ESearchCase::IgnoreCase) && It->IsTroop())
				|| (Who.Equals(TEXT("archers"), ESearchCase::IgnoreCase) && It->IsRanged()) || It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
			{
				Out.Add(*It);
			}
		}
		Out.Sort([](const AVLKing& A, const AVLKing& B) { return A.GetDisplayName() < B.GetDisplayName(); });
	}

	FVector ArcherGround(UWorld* World, float X, float Y)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VLArcherGround), false);
		const FVector Top(X, Y, 6000.f);
		return World && World->LineTraceSingleByChannel(Hit, Top, Top - FVector(0.f, 0.f, 9000.f), ECC_Visibility, Params) ? Hit.ImpactPoint : FVector(X, Y, 0.f);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdArchers(TEXT("vl.Archers"), TEXT("log every archer: her shot, her order, and how she holds the bow"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			int32 N = 0;
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				if (const UVLArcherCombat* Combat = UVLArcherCombat::For(*It, false))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("archer %s at %s yaw %.0f speed %.0f: %s"), *It->GetDisplayName(), *It->GetActorLocation().ToCompactString(), It->GetActorRotation().Yaw,
						It->GetVelocity().Size2D(), *Combat->Describe());
					++N;
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("%d archer(s)"), N);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdBow(TEXT("vl.Bow"),
		TEXT("vl.Bow draw 0|1 | shoot | lock | cancel | bash | aim X Y [Z] | off: the archer the player plays: hold / let go of the right button (letting go looses), a short right click, the left button (locks a held draw, lets a locked one down, else a blow with the bow), let the string down, a blow with the bow, aim at a point instead of the crosshair / pointer (for 60 s), back to it"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			UVLArcherCombat* Combat = PC ? UVLArcherCombat::For(Cast<AVLKing>(PC->GetPawn()), false) : nullptr;
			if (!Combat || Args.Num() < 1)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Bow: the player is not playing an archer (vl.Control Archer_1)"));
				return;
			}
			if (Args[0].Equals(TEXT("cancel"), ESearchCase::IgnoreCase))
			{
				Combat->LetDown();
				Combat->SetTestDraw(false);
			}
			else if (Args[0].Equals(TEXT("bash"), ESearchCase::IgnoreCase))
			{
				Combat->StartBash();
			}
			else if (Args[0].Equals(TEXT("lock"), ESearchCase::IgnoreCase))
			{
				Combat->LeftButton();
			}
			else if (Args[0].Equals(TEXT("draw"), ESearchCase::IgnoreCase))
			{
				Combat->SetTestDraw(Args.Num() < 2 || FCString::Atoi(*Args[1]) != 0);
			}
			else if (Args[0].Equals(TEXT("shoot"), ESearchCase::IgnoreCase))
			{
				Combat->Shoot();
			}
			else if (Args[0].Equals(TEXT("look"), ESearchCase::IgnoreCase) && Args.Num() >= 3)
			{
				// the crosshair put on a point (the ground there without Z) by turning the camera, for 30 s
				const float X = FCString::Atof(*Args[1]), Y = FCString::Atof(*Args[2]);
				Combat->SetTestLook(Args.Num() >= 4 ? FVector(X, Y, FCString::Atof(*Args[3])) : ArcherGround(World, X, Y), 30.f);
			}
			else if (Args[0].Equals(TEXT("spread"), ESearchCase::IgnoreCase) && Args.Num() >= 2)
			{
				Combat->HeroSpread = FCString::Atof(*Args[1]);
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Bow: hero spread %.2f deg"), Combat->HeroSpread);
			}
			else if (Args[0].Equals(TEXT("aim"), ESearchCase::IgnoreCase) && Args.Num() >= 3)
			{
				const float X = FCString::Atof(*Args[1]), Y = FCString::Atof(*Args[2]);
				Combat->SetTestAim(Args.Num() >= 4 ? FVector(X, Y, FCString::Atof(*Args[3])) : ArcherGround(World, X, Y), 60.f);
			}
			else
			{
				Combat->SetTestDraw(false);
				Combat->SetTestAim(FVector::ZeroVector, 0.f);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdArmGround(TEXT("vl.ArmGround"), TEXT("as A in the overview: the next left click on the ground (vl.Click U V) is where the selection's archers shoot"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UVLCommand* Command = UVLCommand::Get(World))
			{
				Command->ArmAttackGround(true);
				UE_LOG(LogSovereignRealms, Log, TEXT("attack ground %s"), Command->IsAttackGroundArmed() ? TEXT("armed") : TEXT("not armed (no archers selected)"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdShootAt(TEXT("vl.ShootAt"),
		TEXT("vl.ShootAt <who> X Y [Z]: an attack-ground order, as A then a left click on the ground gives it. who: selection | all | troops | archers | a name (Archer_2)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			if (!Command || Args.Num() < 3)
			{
				return;
			}
			TArray<AVLKing*> Units;
			ArcherFind(World, Args[0], Units);
			const float X = FCString::Atof(*Args[1]), Y = FCString::Atof(*Args[2]);
			const FVector Ground = Args.Num() >= 4 ? FVector(X, Y, FCString::Atof(*Args[3])) : ArcherGround(World, X, Y);
			const int32 Ordered = Command->OrderAttackGround(Units, Ground, false);
			UE_LOG(LogSovereignRealms, Log, TEXT("attack ground: %d of %d unit(s) shoot at %s"), Ordered, Units.Num(), *Ground.ToCompactString());
		}));
}
