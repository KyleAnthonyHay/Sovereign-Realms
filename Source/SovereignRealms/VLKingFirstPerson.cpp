// First person (V; the owner's request of 2026-12-07): the hero view through the played unit's own eyes. See VLKing.h,
// "first person". The camera is the hero camera's own spring arm, pulled in to nothing at the height of the eyes (and
// back out again) over FirstPersonBlendSeconds; the unit's figure is hidden from that camera alone (owner-no-see, its
// shadow kept); a view model of its right forearm, fist and weapon (the figure's own part meshes) rides on the camera.
// Nothing here is replicated: walking, blows and arrows go the way the hero view sends them.
#include "VLKing.h"
#include "SovereignRealms.h"
#include "VLCharacterData.h"
#include "VLBattle.h"
#include "VLArcherCombat.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLSpy.h"
#include "VLTorch.h"
#include "VLTroopShip.h"
#include "VLFootDust.h"
#include "VLCameraGround.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/StrongObjectPtr.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	float FPSmooth(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	// ---- the view model (the owner, 2026-12-07: "model it on the Minecraft first-person POV"): Minecraft's big arm,
	// the unit's own (its figure's right forearm and hand, scaled up), holding its own things: its figure's real meshes.

	/** Turns local axes (A0, B0) onto (A1, B1) (each pair need not be square: B is squared up against A). */
	FQuat FPTurn(const FVector& A0, const FVector& B0, const FVector& A1, const FVector& B1)
	{
		return FRotationMatrix::MakeFromXY(A1.GetSafeNormal(), B1.GetSafeNormal()).ToQuat() * FRotationMatrix::MakeFromXY(A0.GetSafeNormal(), B0.GetSafeNormal()).ToQuat().Inverse();
	}

	struct FFPShared
	{
		TStrongObjectPtr<UNiagaraSystem> Flame;
		bool bBuilt = false;

		void Build()
		{
			if (bBuilt)
			{
				return;
			}
			bBuilt = true;
			Flame.Reset(LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/FX/daynight/NS_TorchFlame.NS_TorchFlame")));       // (the torches' own fire)
		}
	};
	FFPShared& FPShared()
	{
		static FFPShared Shared;
		return Shared;
	}

	/** A component of the view model: drawn only for its owner, at the first-person lens and depth, no shadow (none
	 *  into the virtual shadow maps either). */
	UStaticMeshComponent* FPPiece(AActor* Owner, const FString& Name, UStaticMesh* Mesh, USceneComponent* Parent)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner, *Name);
		M->SetStaticMesh(Mesh);
		if (Mesh)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("first person: view model piece %s, %s cm"), *Name, *Mesh->GetBoundingBox().GetSize().ToCompactString());
		}
		M->SetupAttachment(Parent);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetGenerateOverlapEvents(false);
		M->SetCanEverAffectNavigation(false);
		M->SetCastShadow(false);
		M->bCastContactShadow = false;
		M->bAffectDistanceFieldLighting = false;
		M->bAffectDynamicIndirectLighting = false;
		M->SetRenderCustomDepth(false);
		M->SetOnlyOwnerSee(true);
		M->SetHiddenInSceneCapture(true);
		M->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
		M->RegisterComponent();
		return M;
	}

	/** The view model's swing (the owner, 2026-12-07: upright at rest, it tilts and arcs only while it swings), on
	 *  Minecraft's curves (ItemInHandRenderer.applyItemArmAttackTransform): the chop goes by the sine of a ROOT of the
	 *  swing's progress (out fast, back slowly), a twist by the sine of its SQUARE (late), the hand in towards the
	 *  middle and forward with it, up a little first and then down. Share: 0..1 of the swing (its own length: the blow
	 *  lands by the real one). Kind: the sword's three blows (a cut across, a cut down, the rising cut), 3 a blow
	 *  straight down (a hammer, the empty hand, the torch). */
	struct FFPSwingPose
	{
		FRotator R = FRotator::ZeroRotator;     // about the view model's pivot (camera space)
		FVector T = FVector::ZeroVector;        // cm: forward, right, up
	};
	FFPSwingPose FPSwing(int32 Kind, float Share, float Arc, float Reach)
	{
		FFPSwingPose P;
		if (Share < 0.f || Share >= 1.f)
		{
			return P;
		}
		const float Root = FMath::Pow(Share, 0.55f);
		const float G = FMath::Sin(Root * PI);                  // out fast, back slowly
		const float G2 = FMath::Sin(Root * 2.f * PI);           // up first, then down
		const float F = FMath::Sin(Share * Share * PI);         // late
		const float M = FMath::Sin(Share * PI);
		switch (Kind)
		{
		case 0:     // the cut across: down and in to the left
			P.R = FRotator(-62.f * G, -34.f * G - 10.f * F, -30.f * G);
			P.T = FVector(7.f * M, -11.f * G, 3.f * G2 - 3.f * G);
			break;
		case 1:     // the cut down: over and down, a little in
			P.R = FRotator(-78.f * G, -20.f * G, -14.f * G - 8.f * F);
			P.T = FVector(9.f * M, -7.f * G, 4.f * G2 - 5.f * G);
			break;
		case 2:     // the rising cut: coiled low at the left, up across to the right
			P.R = FRotator(-44.f * G, -40.f * G + 30.f * F, -46.f * G + 22.f * F);
			P.T = FVector(6.f * M, -10.f * G + 6.f * F, -6.f * G + 7.f * F);
			break;
		default:    // straight down
			P.R = FRotator(-66.f * G, -16.f * G, -8.f * G);
			P.T = FVector(9.f * M, -5.f * G, 3.f * G2 - 4.f * G);
			break;
		}
		P.R *= Arc;
		P.T *= Reach;
		return P;
	}
	const float FPSwitchDown = 0.36f;       // the share of an item change that is the way down

	AVLKing* FPPlayer(UWorld* World)
	{
		return World ? Cast<AVLKing>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdFirstPerson(TEXT("vl.FirstPerson"),
		TEXT("vl.FirstPerson [1|0] | look Yaw Pitch | set itemup|itemface|swordface|bowface|itemscale|hand|grip|armdir|pivot X Y Z | set fov View Model Run | set scale S | set armscale Scale Roll | set flame Scale Height | set glass Scale Height | set lantern Scale Swing BowTurn | set lanternat X Y Z | set swingtest Kind Share (Share < 0: off) | set bob Side Down Roll | set stride Walk Run | set sway PerDegS Max Hz | set swing Seconds Arc Reach | state: first person (V) on / off (no argument: as V does), the eyes turned, a number of the view model, or its state in the log"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AVLKing* King = FPPlayer(World);
			if (!King)
			{
				return;
			}
			const FString What = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (What.IsEmpty())
			{
				King->ToggleFirstPerson();
			}
			else if (What == TEXT("1") || What == TEXT("on"))
			{
				if (!King->IsFirstPersonView())
				{
					King->ToggleFirstPerson();
				}
			}
			else if (What == TEXT("0") || What == TEXT("off"))
			{
				King->SetFirstPerson(false);
			}
			else if (What == TEXT("look") && Args.Num() >= 3)
			{
				King->SetFirstPersonLook(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
			}
			else if (What == TEXT("set") && Args.Num() >= 3)
			{
				King->SetFirstPersonTune(Args[1], FVector(FCString::Atof(*Args[2]), Args.Num() > 3 ? FCString::Atof(*Args[3]) : 0.f, Args.Num() > 4 ? FCString::Atof(*Args[4]) : 0.f));
			}
			if (const AVLKing* Now = FPPlayer(World))
			{
				Now->LogFirstPerson();
			}
		}));
}

AVLKing::FFirstPersonReturn AVLKing::FirstPersonReturnNow() const
{
	FFirstPersonReturn R;
	R.bValid = true;
	R.bOverview = !bHeroMode;
	R.OverviewFocus = OverviewFocus;
	R.OverviewYaw = OverviewYaw;
	R.OverviewZoom = OverviewZoom;
	R.CamYaw = CamYaw;
	R.LookPitch = LookPitch;
	R.Zoom = Zoom;
	R.ManualPitch = ManualPitch;
	R.ManualArm = ManualArm;
	return R;
}

bool AVLKing::VKeyGuards() const
{
	if (bHeroMode)
	{
		return false;
	}
	const UVLCommand* Cmd = UVLCommand::Get(this);
	if (!Cmd || !Cmd->SelectionCanGuard())
	{
		return false;
	}
	// troops that can guard (not Builders, not the heroes or the Spy, whom V sees through instead)
	TArray<AVLKing*> Units;
	Cmd->GetSelection(Units);
	return Units.ContainsByPredicate([](const AVLKing* U) { return U && U->KindId() != EVLUnitKind::Builder && !U->CanBePlayed(); });
}

AVLKing* AVLKing::FirstPersonHero()
{
	auto Playable = [this](AVLKing* U)
	{
		return U && U != this && U->Team == Team && U->IsAlive() && U->CanBePlayed() && !AVLTroopShip::Of(U);
	};
	if (!bHeroMode)
	{
		// the overview: the hero (or the Spy) selected
		if (AVLKing* Sel = Cast<AVLKing>(Selected.Get()); Sel == this ? IsAlive() : Playable(Sel))
		{
			return Sel;
		}
		if (const UVLCommand* Cmd = UVLCommand::Get(this))
		{
			TArray<AVLKing*> Units;
			Cmd->GetSelection(Units);
			for (AVLKing* U : Units)
			{
				if (U == this ? IsAlive() : Playable(U))
				{
					return U;
				}
			}
		}
	}
	if (IsAlive())
	{
		return this;
	}
	// fallen: the other hero, if he stands (King David, Jonathan)
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		if (Playable(*It) && (!It->IsTroop() || It->IsJonathan()))
		{
			return *It;
		}
	}
	return nullptr;
}

void AVLKing::ToggleFirstPerson()
{
	if (bFirstPerson)
	{
		SetFirstPerson(false);
		return;
	}
	AVLKing* Hero = FirstPersonHero();
	if (!Hero)
	{
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->PushAlert(TEXT("First person: no hero is standing"));
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("first person: no hero standing"));
		return;
	}
	if (Hero != this)
	{
		// the controls go to the selected hero (as Enter does), who is then seen through; V there comes back to this view
		Hero->FPReturn = FirstPersonReturnNow();
		Hero->bFirstPersonOnPossess = true;
		Hero->FirstPersonAskedAt = GetWorld()->GetRealTimeSeconds();
		UE_LOG(LogSovereignRealms, Log, TEXT("first person: through %s's eyes (the controls go to him)"), *Hero->GetDisplayName());
		TakeControlOf(Hero);
		return;
	}
	SetFirstPerson(true);
}

void AVLKing::SetFirstPerson(bool bOn, bool bRestore)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (bOn)
	{
		if (bFirstPerson || bDead || !PC || !PC->IsLocalController())
		{
			return;
		}
		// (bRestore false: the view to come back to was handed over with the controls, FPReturn as it is)
		if (bRestore || !FPReturn.bValid)
		{
			FPReturn = FirstPersonReturnNow();
		}
		// what the overview had in hand is let go: a building being placed, an armed click (guard, patrol ...)
		if (UVLConstruction* Con = UVLConstruction::Get(this); Con && Con->IsPlacing())
		{
			Con->CancelPlacement();
		}
		if (UVLCommand* Cmd = UVLCommand::Get(this); Cmd && Cmd->GetArmed() != EVLArm::None)
		{
			Cmd->Arm(EVLArm::None);
		}
		EnsureCameraRig();
		bFirstPerson = true;
		FPPitch = -4.f;
		FPLower = 0.f;
		FPLastYaw = CamYaw;
		FPLastPitch = FPPitch;
		if (!bHeroMode)
		{
			// from the overview: he looks the way it did, and the view blends from it straight to his eyes
			CamYaw = OverviewYaw;
			FPLastYaw = CamYaw;
			FPBlend = 1.f;
			SetHeroMode(true, FirstPersonBlendSeconds);
		}
		else if (ViewMode != 0)
		{
			SetView(0, FirstPersonBlendSeconds);
		}
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->ViewPitchMin = -FirstPersonPitchLimit - 1.f;
			PC->PlayerCameraManager->ViewPitchMax = FirstPersonPitchLimit + 1.f;
		}
		BuildViewModel();
		UE_LOG(LogSovereignRealms, Log, TEXT("first person: on, %s (from the %s; eyes %.0f cm over the capsule's middle)"), *GetDisplayName(),
			FPReturn.bOverview ? TEXT("overview") : TEXT("hero view"), EyeHeight());
		return;
	}
	if (!bFirstPerson)
	{
		return;
	}
	bFirstPerson = false;
	FPYawFrom = CamYaw;
	const FFirstPersonReturn R = FPReturn;
	FPReturn.bValid = false;
	if (bRestore && R.bValid)
	{
		// the camera the player had: the hero camera as it was, or the overview where it looked
		CamYaw = R.CamYaw;
		LookPitch = R.LookPitch;
		Zoom = R.Zoom;
		ManualPitch = R.ManualPitch;
		ManualArm = R.ManualArm;
		if (R.bOverview && bHeroMode)
		{
			SetHeroMode(false, FirstPersonBlendSeconds);
			OverviewFocus = R.OverviewFocus;
			OverviewYaw = R.OverviewYaw;
			OverviewZoom = R.OverviewZoom;
			UpdateOverviewCamera(0.f, true);
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("first person: off, %s (%s; overview at %.0f %.0f yaw %.1f zoom %.3f, hero camera yaw %.1f zoom %.3f)"), *GetDisplayName(),
		!bRestore || !R.bValid ? TEXT("left as it is") : (R.bOverview ? TEXT("back to the overview") : TEXT("back to the hero view")),
		OverviewFocus.X, OverviewFocus.Y, OverviewYaw, OverviewZoom, CamYaw, Zoom);
}

void AVLKing::SetFirstPersonLook(float Yaw, float Pitch)
{
	CamYaw = Yaw;
	FPPitch = FMath::Clamp(Pitch, -FirstPersonPitchLimit, FirstPersonPitchLimit);
}

void AVLKing::LogFirstPerson() const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	const FVector Eye = Camera ? Camera->GetComponentLocation() : FVector::ZeroVector;
	UE_LOG(LogSovereignRealms, Log, TEXT("first person: %s, %s, blend %.2f, hero %d view %d, eyes at %.0f %.0f %.0f (%.0f over his feet), pitch %.1f yaw %.1f, fov %.1f, body hidden %d (%d parts), view model %s, overview at %.0f %.0f yaw %.1f zoom %.3f, hero camera yaw %.1f zoom %.3f look %.1f, crosshair %.2f, holding %d, torch light %s %.1f cd at %.0f %.0f %.0f"),
		*GetDisplayName(), bFirstPerson ? TEXT("ON") : TEXT("off"), FPBlend, bHeroMode ? 1 : 0, ViewMode, Eye.X, Eye.Y, Eye.Z, Eye.Z - GetFeet().Z,
		PC ? FRotator::NormalizeAxis(PC->GetControlRotation().Pitch) : 0.f, PC ? PC->GetControlRotation().Yaw : 0.f, Camera ? Camera->FieldOfView : 0.f,
		bFPBodyHidden ? 1 : 0, FPHidden.Num(), FPArm && FPArm->IsVisible() ? (FPItemShown == 1 ? TEXT("shown, the sword in hand") : FPItemShown == 2 ? TEXT("shown, the torch in hand") : FPItemShown == 3 ? TEXT("shown, the bow in hand") : FPItemShown == 4 ? TEXT("shown, the spyglass in hand") : TEXT("shown, the hand empty")) : TEXT("hidden"),
		OverviewFocus.X, OverviewFocus.Y, OverviewYaw, OverviewZoom, CamYaw, Zoom, LookPitch, CrosshairY(), FPItemShown,
		FPLight && FPLight->IsVisible() ? TEXT("on") : TEXT("off"), FPLight ? FPLight->Intensity : 0.f,
		FPLight ? FPLight->GetComponentLocation().X : 0.f, FPLight ? FPLight->GetComponentLocation().Y : 0.f, FPLight ? FPLight->GetComponentLocation().Z : 0.f);
}

float AVLKing::HorizontalFOV(float VerticalDegrees) const
{
	float Aspect = 16.f / 9.f;
	if (const APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		int32 X = 0, Y = 0;
		PC->GetViewportSize(X, Y);
		if (X > 0 && Y > 0)
		{
			Aspect = float(X) / float(Y);
		}
	}
	return FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalDegrees) * 0.5f) * Aspect));
}

float AVLKing::HeroFOV() const
{
	return FMath::Lerp(CameraFOV, HorizontalFOV(FirstPersonFOV + FPRunFov), FPSmooth(FPBlend));
}

float AVLKing::EyeHeight() const
{
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float Half = Capsule ? Capsule->GetUnscaledCapsuleHalfHeight() : 85.f;
	if (!Loaded)
	{
		return Half * 0.8f;
	}
	for (const FVLPart& P : Loaded->Parts)
	{
		if (P.Name == TEXT("Head") && P.Mesh)
		{
			// a little under the middle of the head's box (a crown or a hood stands over it); the figure's feet are at
			// the capsule's foot
			const FBox B = P.Mesh->GetBoundingBox();
			return P.Pivot.Z + B.Min.Z + 0.45f * (B.Max.Z - B.Min.Z) - Half;
		}
	}
	return Loaded->Height * 0.9f - Half;
}

void AVLKing::TickFirstPerson(APlayerController* PC, float DeltaSeconds, float TargetPitch, float& InOutPitch, float& InOutArm, float& InOutYaw)
{
	const float Rate = 1.f / FMath::Max(FirstPersonBlendSeconds, 0.01f);
	FPBlend = FMath::Clamp(FPBlend + (bFirstPerson ? DeltaSeconds : -DeltaSeconds) * Rate, 0.f, 1.f);
	const float A = FPSmooth(FPBlend);
	UVLHeroBoom* HeroBoom = Cast<UVLHeroBoom>(Boom);
	const UVLSpy* Spy = UVLSpy::IsSpy(this) ? UVLSpy::For(this, false) : nullptr;
	const bool bSpyLens = Spy && Spy->GetRaise() > 0.f;        // (the spyglass sets the lens itself: VLSpy.cpp)
	if (Boom && Camera)
	{
		if (!bFPRigSaved)
		{
			FPBoomRest = Boom->GetRelativeLocation();
			FPSocketRest = Boom->SocketOffset;
			bFPRigSaved = true;
		}
		// the arm pulled in to nothing, at the height of his eyes; it trails him less and less on the way (none at the eyes)
		Boom->SetRelativeLocation(FMath::Lerp(FPBoomRest, FVector(0.f, 0.f, EyeHeight()), A));
		Boom->SocketOffset = FMath::Lerp(FPSocketRest, FVector::ZeroVector, A);
		InOutArm = FMath::Lerp(TargetArm, 0.f, A);
		Boom->bEnableCameraLag = A < 0.999f;
		Boom->CameraLagSpeed = FMath::Lerp(7.f * BoomLagScale, 60.f, A);
		if (HeroBoom)
		{
			HeroBoom->bEyeView = A > 0.5f;
		}
		if (!bSpyLens)
		{
			Camera->SetFieldOfView(HeroFOV());
		}
	}
	InOutPitch = FMath::Lerp(TargetPitch, FPPitch, A);
	if (!bFirstPerson)
	{
		InOutYaw = CamYaw + FMath::FindDeltaAngleDegrees(CamYaw, FPYawFrom) * A;        // (leaving: back round to the camera's yaw)
	}
	if (!bFirstPerson && FPBlend <= 0.f)
	{
		// back: the hero camera's rig as it was
		if (Boom && bFPRigSaved)
		{
			Boom->SetRelativeLocation(FPBoomRest);
			Boom->SocketOffset = FPSocketRest;
			Boom->bEnableCameraLag = true;
			Boom->CameraLagSpeed = 7.f * BoomLagScale;
		}
		bFPRigSaved = false;
		if (HeroBoom)
		{
			HeroBoom->bEyeView = false;
		}
		if (Camera && !bSpyLens)
		{
			Camera->SetFieldOfView(CameraFOV);
		}
		if (PC && PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->ViewPitchMin = -80.f;
			PC->PlayerCameraManager->ViewPitchMax = 10.f;
		}
	}
	// his own body: hidden from his camera once it is close to his eyes (its shadow stays)
	ShowOwnBody(A < 0.7f);
	PoseViewModel(DeltaSeconds, bFirstPerson ? A : 0.f);
}

void AVLKing::ClearFirstPersonNow()
{
	bFirstPerson = false;
	bFirstPersonOnPossess = false;
	FPReturn.bValid = false;
	FPBlend = 0.f;
	float Pitch = 0.f, Arm = TargetArm, Yaw = CamYaw;
	TickFirstPerson(Cast<APlayerController>(GetController()), 0.f, HeroPitch(Zoom), Pitch, Arm, Yaw);
	if (Boom)
	{
		Boom->TargetArmLength = TargetArm;
	}
}

void AVLKing::ShowOwnBody(bool bShow)
{
	if (bShow)
	{
		if (bFPBodyHidden)
		{
			for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : FPHidden)
			{
				if (UPrimitiveComponent* C = Weak.Get())
				{
					C->SetOwnerNoSee(false);
					C->SetCastHiddenShadow(false);
				}
			}
			FPHidden.Reset();
			bFPBodyHidden = false;
		}
		return;
	}
	bFPBodyHidden = true;
	// all of him, his torch too (the view model shows it, and its light still shines); new parts (a torch made at dusk)
	// are hidden as they come
	TInlineComponentArray<UPrimitiveComponent*> Prims(this);
	for (UPrimitiveComponent* C : Prims)
	{
		if (!C || C->bOwnerNoSee || C == GetCapsuleComponent() || C == GetMesh() || C == Dust.Get() || (FPRoot && C->IsAttachedTo(FPRoot)))
		{
			continue;
		}
		C->SetOwnerNoSee(true);
		// (the figure's parts still cast their shadow: hidden from the owner, a part casts none unless told to)
		UStaticMeshComponent* AsMesh = Cast<UStaticMeshComponent>(C);
		C->SetCastHiddenShadow(AsMesh && Meshes.Contains(AsMesh) && C->IsVisible() && C->CastShadow);
		FPHidden.AddUnique(C);
	}
}

void AVLKing::BuildViewModel()
{
	if (FPRoot || !Camera || !Loaded)
	{
		return;
	}
	FFPShared& Shared = FPShared();
	Shared.Build();
	// its own lens, and drawn towards the eyes: never into a wall (only the first-person primitives below use them)
	Camera->SetEnableFirstPersonFieldOfView(true);
	Camera->SetFirstPersonFieldOfView(HorizontalFOV(FirstPersonModelFOV));
	Camera->SetEnableFirstPersonScale(true);
	Camera->SetFirstPersonScale(FMath::Clamp(FirstPersonScale, 0.05f, 1.f));
	// Minecraft's arm (the owner, 2026-12-07): one thick blocky arm in the King's colours from the lower right corner,
	// and in its hand the unit's own held things, the figure's real meshes: King David's sword, Jonathan's bow, the
	// torch every unit carries (UVLTorch's), with the torches' Niagara fire. Placed each frame from the numbers.
	FPRoot = NewObject<USceneComponent>(this, TEXT("FirstPersonView"));
	FPRoot->SetupAttachment(Camera);
	FPRoot->RegisterComponent();
	FPArm = NewObject<USceneComponent>(this, TEXT("FirstPersonArm"));
	FPArm->SetupAttachment(FPRoot);
	FPArm->RegisterComponent();
	FPHold = NewObject<USceneComponent>(this, TEXT("FirstPersonHold"));        // (in the fist: +z what it holds stands up along)
	FPHold->SetupAttachment(FPRoot);
	FPHold->RegisterComponent();
	TMap<FName, const FVLPart*> ByName;
	for (const FVLPart& P : Loaded->Parts)
	{
		ByName.Add(P.Name, &P);
	}
	// a part of the figure and those riding on it, as modelled, in a frame of their own turned so Up stands up the
	// hold's +z and Face looks down its +x (towards the eyes when the hold faces them)
	auto Item = [&](FName Root, const FVector& Up, const FVector& Face, const TCHAR* Label) -> USceneComponent*
	{
		const FVLPart* R = ByName.FindRef(Root);
		if (!R || !R->Mesh)
		{
			return nullptr;
		}
		USceneComponent* Frame = NewObject<USceneComponent>(this, *FString::Printf(TEXT("FirstPerson_%sFrame"), Label));
		Frame->SetupAttachment(FPHold);
		Frame->SetRelativeRotation(FPTurn(Up, Face, FVector(0.f, 0.f, 1.f), FVector(1.f, 0.f, 0.f)));
		Frame->RegisterComponent();
		TSet<FName> Chain;
		Chain.Add(Root);
		for (const FVLPart& P : Loaded->Parts)
		{
			if (!P.Parent.IsNone() && Chain.Contains(P.Parent))
			{
				Chain.Add(P.Name);
			}
		}
		for (const FVLPart& P : Loaded->Parts)
		{
			if (!P.Mesh || !Chain.Contains(P.Name))
			{
				continue;
			}
			UStaticMeshComponent* M = FPPiece(this, FString::Printf(TEXT("FirstPerson_%s"), *P.Name.ToString()), P.Mesh, Frame);
			M->SetRelativeLocationAndRotation(P.Pivot - R->Pivot, FRotator(0.f, Loaded->MeshYaw, 0.f));
			if (const UStaticMeshComponent* Src = RigMesh(RigFind(P.Name)))
			{
				for (int32 i = 0; i < Src->GetNumMaterials(); ++i)
				{
					M->SetMaterial(i, Src->GetMaterial(i));     // (his side's colours)
				}
			}
			FPMeshes.Add(M);
		}
		return Frame;
	};
	// the arm: the unit's own right forearm and hand (and what rides on them: a gauntlet, a cuff), in its own colours,
	// turned so the forearm runs along the arm's +x (elbow at 0, the hand's end at FPFistEnd)
	if (const FVLPart* Fore = ByName.FindRef(TEXT("ForeR")))
	{
		// (the forearm's way: from its joint to the middle of its mesh, as modelled; the heroes' wrists are not all
		// straight below their elbows, an archer's forearm is modelled bent)
		const FVLPart* Hand = ByName.FindRef(TEXT("HandR"));
		const FVector Wrist = Hand ? Hand->Pivot - Fore->Pivot : FVector(0.f, 0.f, -22.f);
		const FVector Middle = Fore->Mesh ? FRotator(0.f, Loaded->MeshYaw, 0.f).RotateVector(Fore->Mesh->GetBoundingBox().GetCenter()) : Wrist;
		const FVector Axis = Middle.GetSafeNormal(UE_SMALL_NUMBER, FVector(0.f, 0.f, -1.f));
		const float HandHalf = Hand && Hand->Mesh ? 0.5f * Hand->Mesh->GetBoundingBox().GetSize().GetMax() : 6.f;
		FPFistEnd = FMath::Max(FVector::DotProduct(Wrist, Axis), 2.f * Middle.Size()) + HandHalf * 0.6f;
		USceneComponent* Frame = NewObject<USceneComponent>(this, TEXT("FirstPerson_ArmFrame"));
		Frame->SetupAttachment(FPArm);
		Frame->SetRelativeRotation(FPTurn(Axis, FVector(1.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f), FVector(0.f, 0.f, 1.f)));
		// (the middle of the hand, which is what is put at FirstPersonHand and what holds the item: the heroes' hands
		// do not all sit the same way on their forearms)
		FPHandAt = Hand && Hand->Mesh
			? Frame->GetRelativeRotation().Quaternion().RotateVector(Wrist + FRotator(0.f, Loaded->MeshYaw, 0.f).RotateVector(Hand->Mesh->GetBoundingBox().GetCenter()))
			: FVector(FPFistEnd - HandHalf, 0.f, 0.f);
		Frame->RegisterComponent();
		static const TSet<FName> Held = { TEXT("Sword"), TEXT("Hammer"), TEXT("Bow"), TEXT("BowStringU"), TEXT("BowStringL"), TEXT("Arrow"), TEXT("Spyglass"), TEXT("Quiver") };
		TSet<FName> Chain;
		Chain.Add(Fore->Name);
		for (const FVLPart& P : Loaded->Parts)
		{
			if (!P.Parent.IsNone() && Chain.Contains(P.Parent) && !Held.Contains(P.Name))
			{
				Chain.Add(P.Name);
			}
		}
		for (const FVLPart& P : Loaded->Parts)
		{
			if (!P.Mesh || !Chain.Contains(P.Name))
			{
				continue;
			}
			UStaticMeshComponent* M = FPPiece(this, FString::Printf(TEXT("FirstPerson_%s"), *P.Name.ToString()), P.Mesh, Frame);
			M->SetRelativeLocationAndRotation(P.Pivot - Fore->Pivot, FRotator(0.f, Loaded->MeshYaw, 0.f));
			if (const UStaticMeshComponent* Src = RigMesh(RigFind(P.Name)))
			{
				for (int32 i = 0; i < Src->GetNumMaterials(); ++i)
				{
					M->SetMaterial(i, Src->GetMaterial(i));
				}
			}
			FPMeshes.Add(M);
		}
	}
	// King David's sword: its grip is its origin, its blade along SwordBladeDir as modelled in his hand
	FPSwordFrame = Item(TEXT("Sword"), Loaded->SwordBladeDir, FirstPersonSwordFace, TEXT("Sword"));
	// Jonathan's bow and its strings: upright along its length (the strings' ends)
	{
		const FVLPart* U = ByName.FindRef(TEXT("BowStringU"));
		const FVLPart* L = ByName.FindRef(TEXT("BowStringL"));
		const FVector Along = U && L && !(U->Pivot - L->Pivot).IsNearlyZero() ? (U->Pivot - L->Pivot) : FVector(0.f, 0.f, 1.f);
		// (its flat side: square to its length and to the way its string lies from its grip)
		const FVLPart* B = ByName.FindRef(TEXT("Bow"));
		const FVector Flat = U && L && B ? FVector::CrossProduct(Along, (U->Pivot + L->Pivot) * 0.5f - B->Pivot).GetSafeNormal(UE_SMALL_NUMBER, FirstPersonBowFace) : FirstPersonBowFace;
		FPBowFrame = Item(TEXT("Bow"), Along, Flat, TEXT("Bow"));
	}
	// the Spy's spyglass: its grip is its origin, its big lens up
	if (UVLSpy::IsSpy(this))
	{
		FPGlassFrame = Item(TEXT("Spyglass"), GetDefault<UVLSpy>()->GlassDir, FVector(0.f, 1.f, 0.f), TEXT("Spyglass"));
	}
	// Jonathan's lantern (UVLTorch's mesh, given once he has one: PoseViewModel), hung from the bow hand
	if (UVLTorch::KindFor(this) == 2)
	{
		FPLantern = FPPiece(this, TEXT("FirstPerson_Lantern"), nullptr, FPRoot);
		FPMeshes.Add(FPLantern);
	}
	// the torch (its mesh is UVLTorch's, given once he has one: PoseViewModel), the fire on its head, its light
	FPTorch = FPPiece(this, TEXT("FirstPerson_Torch"), nullptr, FPHold);
	FPMeshes.Add(FPTorch);
	FPLight = NewObject<UPointLightComponent>(this, TEXT("FirstPerson_TorchLight"));
	FPLight->SetMobility(EComponentMobility::Movable);
	FPLight->SetupAttachment(FPTorch);
	UVLTorch::InitTorchLight(FPLight);
	FPLight->SetVisibility(false);
	FPLight->RegisterComponent();
	// a light a hand's breadth from the view model burns it white: while the torch burns the view model takes its
	// light from a twin of it, as warm and from the same place but an eighth as strong, on lighting channel 1 (the
	// view model's alone then; the world keeps the torch's own on channel 0)
	FPFill = NewObject<UPointLightComponent>(this, TEXT("FirstPerson_TorchFill"));
	FPFill->SetMobility(EComponentMobility::Movable);
	FPFill->SetupAttachment(FPTorch);
	UVLTorch::InitTorchLight(FPFill);
	FPFill->SetLightingChannels(false, true, false);
	FPFill->SetVisibility(false);
	FPFill->RegisterComponent();
	if (Shared.Flame)
	{
		// the torches' own Niagara fire (soft sprites, a hot core, a flicker, a few embers), drawn at the view model's
		// lens and depth so it never cuts into a wall either
		FPFlame = NewObject<UNiagaraComponent>(this, TEXT("FirstPerson_Flame"));
		FPFlame->SetupAttachment(FPTorch);
		FPFlame->SetAutoActivate(false);
		FPFlame->SetAsset(Shared.Flame.Get());
		FPFlame->SetCastShadow(false);
		FPFlame->SetOnlyOwnerSee(true);
		FPFlame->SetHiddenInSceneCapture(true);
		FPFlame->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
		FPFlame->RegisterComponent();
	}
	FPRoot->SetVisibility(false, true);
	FPItemShown = -1;
	UE_LOG(LogSovereignRealms, Log, TEXT("first person: the view model of %s (%s%s)"), *GetDisplayName(), FPSwordFrame ? TEXT("his sword") : TEXT(""), FPBowFrame ? TEXT("his bow") : TEXT(""));
}

void AVLKing::FFPSpring::Step(float Target, float Dt, float Hz, float Damping)
{
	// (semi-implicit, in steps of no more than 1/120 s: it stays steady on a slow frame)
	const float W = 2.f * PI * FMath::Max(Hz, 0.01f);
	const int32 N = FMath::Clamp(FMath::CeilToInt(Dt * 120.f), 1, 12);
	const float H = FMath::Min(Dt, 0.1f) / N;
	for (int32 i = 0; i < N; ++i)
	{
		V += (W * W * (Target - X) - 2.f * Damping * W * V) * H;
		X += V * H;
	}
}

void AVLKing::PoseViewModel(float DeltaSeconds, float Shown)
{
	if (!FPRoot)
	{
		return;
	}
	const float Dt = FMath::Max(DeltaSeconds, 1e-4f);
	FPClock += Dt;
	const bool bShow = Shown > 0.02f && !bDead;
	// what the hand holds (one thing, Minecraft's way): the sword while it is drawn (F, or a click draws it), else his
	// torch while it is up (dusk to dawn, as he carries it: UVLTorch), else nothing. Jonathan: his bow, always. The
	// Spy: his spyglass, and his bow while he draws it (and a moment after the shot).
	UStaticMeshComponent* Lamp = TorchComp && !TorchComp->IsLantern() ? TorchComp->GetLampMesh() : nullptr;
	UStaticMeshComponent* Hung = TorchComp && TorchComp->IsLantern() ? TorchComp->GetLampMesh() : nullptr;
	const float Drawn = Lamp ? TorchComp->GetDrawn() : 0.f;
	const UVLArcherCombat* Archer = FPBowFrame ? UVLArcherCombat::For(this, false) : nullptr;
	float BowFill = 0.f;
	bool bBowReady = false;
	const bool bDrawing = Archer && Archer->GetDrawState(BowFill, bBowReady);
	const UVLSpy* Spy = FPGlassFrame ? UVLSpy::For(this, false) : nullptr;
	const float Glass = Spy ? FPSmooth(Spy->GetRaise()) : 0.f;
	int32 Want = 0;
	if (FPGlassFrame)
	{
		FPBowHold = bDrawing ? 1.2f : FMath::Max(FPBowHold - Dt, 0.f);
		Want = FPBowFrame && FPBowHold > 0.f && Glass <= 0.f ? 3 : 4;
	}
	else if (FPBowFrame)
	{
		Want = 3;
	}
	else if (FPSwordFrame && (!Loaded->bHasSheath || DrawVis > 0.5f))
	{
		Want = 1;
	}
	else if (Lamp && Drawn > 0.5f)
	{
		Want = 2;
	}
	if (Lamp && FPTorch && FPTorch->GetStaticMesh() != Lamp->GetStaticMesh())
	{
		FPTorch->SetStaticMesh(Lamp->GetStaticMesh());
	}
	if (Hung && FPLantern && FPLantern->GetStaticMesh() != Hung->GetStaticMesh())
	{
		FPLantern->SetStaticMesh(Hung->GetStaticMesh());
	}
	// changing it (Minecraft's equip): quickly down out of view, up again with the other and a little past its place
	// before it settles; entering first person it comes up the same way
	if (!bShow || FPItemShown < 0)
	{
		FPItemShown = Want;
		FPSwitch = -1.f;
		FPLower = 0.f;
	}
	else
	{
		FPLower = FMath::Min(FPLower + Dt / 0.34f, 1.f);
		if (Want != FPItemShown && FPSwitch < 0.f)
		{
			FPSwitch = 0.f;
		}
		if (FPSwitch >= 0.f)
		{
			FPSwitch += Dt / 0.42f;
			if (FPSwitch >= FPSwitchDown)
			{
				FPItemShown = Want;
			}
			if (FPSwitch >= 1.f)
			{
				FPSwitch = -1.f;
			}
		}
	}
	auto Show = [](USceneComponent* C, bool bOn)
	{
		if (C && C->IsVisible() != bOn)
		{
			C->SetVisibility(bOn, true);
		}
	};
	const bool bAtEye = Glass > 0.75f;          // (the glass at his eye: the view is the glass's, VLSpy.cpp)
	Show(FPArm, bShow && !bAtEye);
	Show(FPSwordFrame, bShow && FPItemShown == 1);
	Show(FPTorch, bShow && FPItemShown == 2);
	Show(FPBowFrame, bShow && FPItemShown == 3);
	Show(FPGlassFrame, bShow && FPItemShown == 4 && !bAtEye);
	// Jonathan's lantern: lit, it hangs by its strap from his bow hand (it comes up as it is lit and goes down as it goes out)
	FPLit = FMath::FInterpConstantTo(FPLit, bShow && Hung && TorchComp->IsLit() ? 1.f : 0.f, Dt, bShow ? 2.5f : 100.f);
	Show(FPLantern, bShow && FPLit > 0.01f);
	if (Hung && FPLantern && Hung->GetNumMaterials() > 1 && FPLantern->GetMaterial(1) != Hung->GetMaterial(1))
	{
		FPLantern->SetMaterial(0, Hung->GetMaterial(0));
		FPLantern->SetMaterial(1, Hung->GetMaterial(1));        // (its glass glows as his own does)
	}
	// the torch: its head glows as his own does; its fire and its light while his torch burns
	const float Burn = Lamp ? TorchComp->GetFlame() * FMath::Clamp((Drawn - 0.3f) / 0.7f, 0.f, 1.f) : 0.f;
	if (Lamp && FPTorch && Lamp->GetNumMaterials() > 1 && FPTorch->GetMaterial(1) != Lamp->GetMaterial(1))
	{
		FPTorch->SetMaterial(0, Lamp->GetMaterial(0));
		FPTorch->SetMaterial(1, Lamp->GetMaterial(1));
	}
	if (FPFlame)
	{
		const bool bFire = bShow && FPItemShown == 2 && Burn > 0.3f;
		if (FPFlame->IsActive() != bFire)
		{
			if (bFire)
			{
				FPFlame->Activate(true);
			}
			else
			{
				FPFlame->Deactivate();
			}
		}
		Show(FPFlame, bFire);
	}
	if (FPLight)
	{
		// (whatever the hand shows while his torch burns: it is his torch's light, and his own lamp is dark meanwhile)
		const bool bLit = bShow && Burn > 0.01f;
		Show(FPLight, bLit);
		Show(FPFill, bLit);
		if (bLit)
		{
			UVLTorch::LightAsTorch(FPLight, FPClock, 0.37f, Burn);
			UVLTorch::LightAsTorch(FPFill, FPClock, 0.37f, Burn / 8.f);
		}
		if (bLit != bFPOwnChannel)
		{
			// (by day, or with no torch, the view model is lit as the world is: channel 0, the sun and the moon)
			bFPOwnChannel = bLit;
			for (UStaticMeshComponent* M : FPMeshes)
			{
				M->SetLightingChannels(!bLit, bLit, false);
			}
		}
	}
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const bool bFalling = Move && Move->IsFalling();
	const FVector Vel = GetVelocity();
	// the lens opens a little at a run (Minecraft's sprint; eased: HeroFOV)
	FPRunFov = FMath::FInterpTo(FPRunFov, bShow && !bFalling && Vel.Size2D() > 0.5f * (WalkSpeed + RunSpeed) ? FirstPersonRunFOV : 0.f, Dt, 5.f);
	if (!bShow)
	{
		FPShots = Archer ? Archer->GetShots() : 0;
		FPHits = HitsLanded;
		bFPFalling = bFalling;
		return;
	}
	if (Camera)
	{
		Camera->SetFirstPersonFieldOfView(HorizontalFOV(FirstPersonModelFOV));      // (its own lens, whatever the view's shape)
		Camera->SetFirstPersonScale(FMath::Clamp(FirstPersonScale, 0.05f, 1.f));
	}
	// the arm from the lower right corner up to the hand (live: vl.FirstPerson set), what it holds in its fist
	// (its +z, the back of the hand, up as far as the arm's way allows; then rolled about the arm)
	const FQuat ArmQ = FPTurn(FVector(1.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), FirstPersonArmDir, FVector(-FirstPersonArmDir.Y, FirstPersonArmDir.X, 0.f) + FVector(0.f, 1e-3f, 0.f))
		* FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(FirstPersonArmRoll));
	const float S = FMath::Max(FirstPersonArmScale, 0.05f);
	FPArm->SetRelativeLocationAndRotation(FirstPersonHand - FirstPersonPivot - ArmQ.RotateVector(FPHandAt * S), ArmQ);
	FPArm->SetRelativeScale3D(FVector(S));
	const FVector Fist = FirstPersonHand + FirstPersonGrip;
	// the bow's draw (Minecraft's: it comes in towards the middle and up, cants, and trembles a little held at full
	// draw); loosed, it kicks forward and springs back
	FPBowPull = FMath::FInterpTo(FPBowPull, FPItemShown == 3 && bDrawing ? FPSmooth(BowFill) : 0.f, Dt, bDrawing ? 14.f : 9.f);
	FVector HoldAt = Fist - FirstPersonPivot;
	FQuat HoldQ = FPTurn(FVector(0.f, 0.f, 1.f), FVector(1.f, 0.f, 0.f), FirstPersonItemUp, FirstPersonItemFace);
	if (FPItemShown == 3)
	{
		const float Tremble = bBowReady ? FMath::Sin(FPClock * 41.f) * 0.10f + FMath::Sin(FPClock * 27.f) * 0.06f : 0.f;
		HoldAt += FVector(-5.f, -13.f, 5.f + Tremble) * FPBowPull;
		HoldQ = FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(-12.f * FPBowPull)) * HoldQ * FQuat(FVector(0.f, 0.f, 1.f), FMath::DegreesToRadians(FirstPersonLantern.Z));
	}
	// the swing: the sword's own cuts (its three blows), the empty hand's and the torch's a punch down. The forearm
	// turns about the elbow by two fifths of it and the wrist does the rest: the blade tips right over, the fist stays
	// in view and the elbow down out of it
	const bool bSwingTest = FirstPersonSwingTest.Y >= 0.f;
	const FFPSwingPose Swing = bSwingTest ? FPSwing(FMath::RoundToInt(FirstPersonSwingTest.X), FirstPersonSwingTest.Y, FirstPersonSwing.Y, FirstPersonSwing.Z)
		: SwingTime >= 0.f && FPItemShown != 3 && FPItemShown != 4
		? FPSwing(FPItemShown == 1 ? SwingKind : 3, SwingTime / FMath::Max(FirstPersonSwing.X, 0.05f), FirstPersonSwing.Y, FirstPersonSwing.Z) : FFPSwingPose();
	const FRotator ArmSwing = Swing.R * 0.4f;
	FPHold->SetRelativeLocationAndRotation(HoldAt, (Swing.R * 0.6f).Quaternion() * HoldQ);
	if (FPSwordFrame)
	{
		FPSwordFrame->SetRelativeScale3D(FVector(FirstPersonItemScale.X));
	}
	if (FPTorch)
	{
		FPTorch->SetRelativeScale3D(FVector(FirstPersonItemScale.Y));
	}
	if (FPBowFrame)
	{
		FPBowFrame->SetRelativeScale3D(FVector(FirstPersonItemScale.Z));
	}
	if (FPGlassFrame)
	{
		FPGlassFrame->SetRelativeScale3D(FVector(FMath::Max(FirstPersonGlass.X, 0.01f)));
		FPGlassFrame->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonGlass.Y));
	}
	if (FPFlame)
	{
		// (the torch's own: on its head, at the torch's size; FirstPersonFlame tunes it)
		FPFlame->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonFlame.Y));
		FPFlame->SetRelativeScale3D(FVector(FMath::Max(FirstPersonFlame.X, 0.01f)));
		FPLight->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonFlame.Y));
		FPFill->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonFlame.Y));
	}
	// ---- how it moves. Minecraft's curves (the bob by the way walked, the swing's sine of a root, the equip's dip),
	// on damped springs where Minecraft is stiff: it has weight, lags, overshoots a little and settles.
	// the walk's bob (GameRenderer.bobView): sideways by the sine of the way walked, down by |cosine| (a bounce each
	// step), a little roll with it; as strong as he is fast (eased, so it settles when he stops), slower strides at a run
	FPWalk = FMath::FInterpTo(FPWalk, !bFalling ? FMath::Clamp(Vel.Size2D() / FMath::Max(RunSpeed, 1.f), 0.f, 1.f) : 0.f, Dt, 6.f);
	if (!bFalling)
	{
		FPBob += 2.f * PI * Vel.Size2D() * Dt / FMath::Max(FMath::Lerp(FirstPersonStride.X, FirstPersonStride.Y, FPWalk), 50.f);
		FPBob = FMath::Fmod(FPBob, 2.f * PI);
	}
	const float Amp = FMath::Pow(FPWalk, 0.7f);
	const float Still = 1.f - FMath::Min(Amp * 2.f, 1.f);
	const float BobSide = FMath::Sin(FPBob) * Amp;
	const float BobDown = FMath::Abs(FMath::Cos(FPBob)) * Amp;
	// a breath standing still
	const float Breath = FMath::Sin(FPClock * 1.5f) * Still;
	// the sway (ItemInHandRenderer's hand lagging the view, here a spring): a turn of the view leaves it behind
	const float YawRate = FMath::FindDeltaAngleDegrees(FPLastYaw, CamYaw) / Dt;
	const float PitchRate = (FPPitch - FPLastPitch) / Dt;
	FPLastYaw = CamYaw;
	FPLastPitch = FPPitch;
	const float SwayMax = FirstPersonSway.Y, SwayHz = FirstPersonSway.Z;
	FPSwayYaw.Step(FMath::Clamp(-YawRate * FirstPersonSway.X, -SwayMax, SwayMax), Dt, SwayHz, 0.55f);
	FPSwayPitch.Step(FMath::Clamp(-PitchRate * FirstPersonSway.X, -SwayMax, SwayMax) * 0.8f, Dt, SwayHz, 0.55f);
	FPSwayRoll.Step(FMath::Clamp(-YawRate * FirstPersonSway.X * 0.5f, -SwayMax, SwayMax) * 0.6f, Dt, SwayHz * 0.8f, 0.5f);
	// his own going: it trails a sidestep and leans into it, sits back a little as he sets off, lags a jump and dips
	// as he lands
	const float YawRad = FMath::DegreesToRadians(CamYaw);
	const float Run = FMath::Max(RunSpeed, 1.f);
	FPStrafe.Step(FMath::Clamp((-Vel.X * FMath::Sin(YawRad) + Vel.Y * FMath::Cos(YawRad)) / Run, -1.f, 1.f), Dt, 2.6f, 0.7f);
	FPSurge.Step(FMath::Clamp((Vel.X * FMath::Cos(YawRad) + Vel.Y * FMath::Sin(YawRad)) / Run, -1.f, 1.f), Dt, 2.6f, 0.7f);
	if (bFalling)
	{
		FPFallSpeed = FMath::Max(-Vel.Z, 0.f);
	}
	else if (bFPFalling)
	{
		FPHeave.V -= FMath::Min(FPFallSpeed * 0.07f, 55.f);         // (landing)
	}
	bFPFalling = bFalling;
	FPHeave.Step(bFalling ? FMath::Clamp(-Vel.Z * 0.007f, -4.f, 4.f) : 0.f, Dt, 3.2f, 0.5f);
	// the bow loosed kicks it forward; a blow that lands jolts it back
	const int32 ShotsNow = Archer ? Archer->GetShots() : 0;
	if (ShotsNow > FPShots && FPItemShown == 3)
	{
		FPRecoil.V += 130.f;
	}
	FPShots = ShotsNow;
	if (HitsLanded > FPHits && SwingTime >= 0.f)
	{
		FPRecoil.V -= 70.f;
	}
	FPHits = HitsLanded;
	FPRecoil.Step(0.f, Dt, 5.f, 0.45f);
	// coming up into view (entering) and the dip of the item changing: down fast, up past its place and back
	auto BackOut = [](float T)
	{
		const float C = 1.70158f * 0.8f, U = FMath::Clamp(T, 0.f, 1.f) - 1.f;
		return 1.f + (C + 1.f) * U * U * U + C * U * U;
	};
	float Low = 1.f - BackOut(FPLower);
	if (FPSwitch >= 0.f)
	{
		Low += FPSwitch < FPSwitchDown ? FMath::Square(FPSwitch / FPSwitchDown) : 1.f - BackOut((FPSwitch - FPSwitchDown) / (1.f - FPSwitchDown));
	}
	Low = FMath::Clamp(Low, -0.2f, 1.f);
	const FVector At(
		Swing.T.X + FPRecoil.X - FPSurge.X * 1.2f - Glass * 10.f,
		BobSide * FirstPersonBob.X + FPSwayYaw.X * 0.3f - FPStrafe.X * 1.6f + Swing.T.Y - Low * 5.f - Glass * 16.f,
		-BobDown * FirstPersonBob.Y + Breath * 0.3f + FPHeave.X + FPSwayPitch.X * 0.25f - FMath::Abs(FPSurge.X) * 0.8f + Swing.T.Z - Low * 36.f + Glass * 12.f);
	const FRotator Rot(
		FPSwayPitch.X + ArmSwing.Pitch - BobDown * 1.6f + FMath::Sin(FPClock * 1.5f + 0.8f) * Still * 0.35f - Low * 30.f + FPRecoil.X * 0.9f - FPHeave.X * 0.8f - Glass * 55.f,
		FPSwayYaw.X + ArmSwing.Yaw - Glass * 12.f,
		FPSwayRoll.X + ArmSwing.Roll + BobSide * FirstPersonBob.Z + FPStrafe.X * 2.8f + FMath::Sin(FPClock * 0.9f) * Still * 0.25f);
	// (... and the hand is carried by the swing's own way, not flung down by the turn about the elbow)
	const FVector HandFrom = FirstPersonHand - FirstPersonPivot;
	FPRoot->SetRelativeLocationAndRotation(FirstPersonPivot + At + (HandFrom - ArmSwing.RotateVector(HandFrom)) * 0.6f, Rot);
	// Jonathan's lantern on its strap from his fingers: it hangs straight down whatever way he looks, and swings with
	// his stride, his turns and his sidesteps (a slow pendulum that rings on a little)
	if (FPLantern && FPLit > 0.01f)
	{
		const float Swing01 = FirstPersonLantern.Y;
		FPHangSide.Step((FMath::Clamp(YawRate * 0.05f, -16.f, 16.f) + FPStrafe.X * 12.f + BobSide * 7.f) * Swing01, Dt, 1.7f, 0.2f);
		FPHangFore.Step((FMath::Clamp(-PitchRate * 0.04f, -12.f, 12.f) - FPSurge.X * 9.f + (BobDown - 0.6f * Amp) * 5.f) * Swing01, Dt, 1.7f, 0.2f);
		const float Look = FMath::DegreesToRadians(FMath::Clamp(FPPitch, -55.f, 55.f));
		const FQuat Hang = FPTurn(FVector(0.f, 0.f, -1.f), FVector(1.f, 0.f, 0.f), FVector(-FMath::Sin(Look), 0.f, -FMath::Cos(Look)), FVector(1.f, 0.f, 0.f))
			* FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(FPHangSide.X)) * FQuat(FVector(0.f, 1.f, 0.f), FMath::DegreesToRadians(FPHangFore.X));
		const FVector Wrist = FirstPersonHand + FirstPersonLanternAt - FirstPersonPivot;
		FPLantern->SetRelativeLocationAndRotation(Wrist + FVector(0.f, 0.f, -(1.f - FPSmooth(FPLit)) * 30.f), Rot.Quaternion().Inverse() * Hang);
		FPLantern->SetRelativeScale3D(FVector(FMath::Max(FirstPersonLantern.X, 0.01f)));
	}
}

bool AVLKing::SetFirstPersonTune(const FString& Name, const FVector& V)
{
	const FString N = Name.ToLower();
	FVector* Target = N == TEXT("itemup") ? &FirstPersonItemUp : N == TEXT("itemface") ? &FirstPersonItemFace : N == TEXT("swordface") ? &FirstPersonSwordFace
		: N == TEXT("bowface") ? &FirstPersonBowFace : N == TEXT("itemscale") ? &FirstPersonItemScale : N == TEXT("hand") ? &FirstPersonHand
		: N == TEXT("armdir") ? &FirstPersonArmDir : N == TEXT("pivot") ? &FirstPersonPivot : N == TEXT("bob") ? &FirstPersonBob
		: N == TEXT("stride") ? &FirstPersonStride : N == TEXT("sway") ? &FirstPersonSway : N == TEXT("swing") ? &FirstPersonSwing
		: N == TEXT("grip") ? &FirstPersonGrip : N == TEXT("lanternat") ? &FirstPersonLanternAt : N == TEXT("swingtest") ? &FirstPersonSwingTest : N == TEXT("lantern") ? &FirstPersonLantern : N == TEXT("glass") ? &FirstPersonGlass : N == TEXT("flame") ? &FirstPersonFlame : nullptr;
	if (Target)
	{
		*Target = V;
	}
	else if (N == TEXT("fov"))
	{
		FirstPersonFOV = V.X;
		FirstPersonModelFOV = V.Y > 0.f ? V.Y : FirstPersonModelFOV;
		FirstPersonRunFOV = V.Z;
	}
	else if (N == TEXT("scale"))
	{
		FirstPersonScale = V.X;
	}
	else if (N == TEXT("armscale"))
	{
		FirstPersonArmScale = V.X;
		FirstPersonArmRoll = V.Y;
	}
	else
	{
		return false;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("first person: %s set to %s"), *N, *V.ToString());
	return true;
}
