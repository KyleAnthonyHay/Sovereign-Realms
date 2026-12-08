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

	/** The view model's swing (the owner, 2026-12-07): from upright the arm and its sword arc down and across to the
	 *  left, chopping towards the middle of the view, and come back up: snappy out (0.12 s), eased back (0.24 s).
	 *  Seconds: into the real swing (its own timing; the blow lands by the real one). A hammer chops straight down. */
	FRotator FPSwing(int32 Kind, float Seconds)
	{
		const float T = Seconds / 0.36f;
		if (T < 0.f || T >= 1.f)
		{
			return FRotator::ZeroRotator;
		}
		const float Out = 0.33f;
		const float A = T < Out ? 1.f - FMath::Square(1.f - T / Out) : 1.f - FPSmooth((T - Out) / (1.f - Out));
		if (Kind == 3)
		{
			return FRotator(-45.f * A, 0.f, 0.f);
		}
		return FRotator(-30.f * A, -24.f * A, -38.f * A);
	}

	AVLKing* FPPlayer(UWorld* World)
	{
		return World ? Cast<AVLKing>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdFirstPerson(TEXT("vl.FirstPerson"),
		TEXT("vl.FirstPerson [1|0] | look Yaw Pitch | set itemup|itemface|swordface|bowface|itemscale|hand|armdir|pivot X Y Z | set fov View Model | set scale S | set armscale Scale Roll | set flame Scale Height | state: first person (V) on / off (no argument: as V does), the eyes turned, a number of the view model, or its state in the log"),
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
		bFPBodyHidden ? 1 : 0, FPHidden.Num(), FPArm && FPArm->IsVisible() ? (FPItemShown == 1 ? TEXT("shown, the sword in hand") : FPItemShown == 2 ? TEXT("shown, the torch in hand") : FPItemShown == 3 ? TEXT("shown, the bow in hand") : TEXT("shown, the hand empty")) : TEXT("hidden"),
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
	return FMath::Lerp(CameraFOV, HorizontalFOV(FirstPersonFOV), FPSmooth(FPBlend));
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
		FPBowFrame = Item(TEXT("Bow"), Along, FirstPersonBowFace, TEXT("Bow"));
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
	// torch while it is up (dusk to dawn, as he carries it: UVLTorch), else nothing. Jonathan: his bow, always.
	UStaticMeshComponent* Lamp = TorchComp && !TorchComp->IsLantern() ? TorchComp->GetLampMesh() : nullptr;
	const float Drawn = Lamp ? TorchComp->GetDrawn() : 0.f;
	int32 Want = 0;
	if (FPBowFrame)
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
	// changing it: down out of view and up again with the other (entering: straight up with it)
	if (!bShow || FPItemShown < 0)
	{
		FPItemShown = Want;
		FPSwitch = -1.f;
	}
	else
	{
		if (Want != FPItemShown && FPSwitch < 0.f)
		{
			FPSwitch = 0.f;
		}
		if (FPSwitch >= 0.f)
		{
			FPSwitch += Dt / 0.36f;
			if (FPSwitch >= 0.5f)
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
	Show(FPArm, bShow);
	Show(FPSwordFrame, bShow && FPItemShown == 1);
	Show(FPTorch, bShow && FPItemShown == 2);
	Show(FPBowFrame, bShow && FPItemShown == 3);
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
	if (!bShow)
	{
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
	FPArm->SetRelativeLocationAndRotation(FirstPersonHand - FirstPersonPivot - ArmQ.RotateVector(FVector(FPFistEnd * S, 0.f, 0.f)), ArmQ);
	FPArm->SetRelativeScale3D(FVector(S));
	const FVector Fist = FirstPersonHand - ArmQ.RotateVector(FVector(5.f * S, 0.f, 0.f));
	// Jonathan's draw: the bow comes in towards the middle and up as he draws, and springs back as he looses
	FVector BowPull = FVector::ZeroVector;
	if (FPItemShown == 3)
	{
		float Fill = 0.f;
		bool bReady = false;
		if (const UVLArcherCombat* Bow = UVLArcherCombat::For(this, false); Bow && Bow->GetDrawState(Fill, bReady))
		{
			BowPull = FVector(-4.f, -14.f, 5.f) * FPSmooth(Fill);
		}
	}
	FPHold->SetRelativeLocationAndRotation(Fist - FirstPersonPivot + BowPull, FPTurn(FVector(0.f, 0.f, 1.f), FVector(1.f, 0.f, 0.f), FirstPersonItemUp, FirstPersonItemFace));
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
	if (FPFlame)
	{
		// (the torch's own: on its head, at the torch's size; FirstPersonFlame tunes it)
		FPFlame->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonFlame.Y));
		FPFlame->SetRelativeScale3D(FVector(FMath::Max(FirstPersonFlame.X, 0.01f)));
		FPLight->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonFlame.Y));
		FPFill->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonFlame.Y));
	}
	// the walk's bob (a breath standing still)
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	// (in step with his gait, stronger at a run; the speed eased, so it settles to still when he stops)
	FPWalk = FMath::FInterpTo(FPWalk, Move && !Move->IsFalling() ? FMath::Clamp(GetVelocity().Size2D() / FMath::Max(RunSpeed, 1.f), 0.f, 1.f) : 0.f, Dt, 6.f);
	FPBob += Dt * FMath::Lerp(6.f, 11.f, FPWalk);
	const float BobAmt = FPWalk * 2.4f;
	const FVector Bob(0.f, FMath::Sin(FPBob) * BobAmt * 0.7f, -FMath::Abs(FMath::Cos(FPBob)) * BobAmt);
	// the sway: it lags a turn of the view a little
	const float YawRate = FMath::FindDeltaAngleDegrees(FPLastYaw, CamYaw) / Dt;
	const float PitchRate = (FPPitch - FPLastPitch) / Dt;
	FPLastYaw = CamYaw;
	FPLastPitch = FPPitch;
	FPSwayYaw = FMath::FInterpTo(FPSwayYaw, FMath::Clamp(-YawRate * 0.010f, -4.f, 4.f), Dt, 8.f);
	FPSwayPitch = FMath::FInterpTo(FPSwayPitch, FMath::Clamp(-PitchRate * 0.010f, -3.f, 3.f), Dt, 8.f);
	// coming up into view (entering) and dipping (the item changing)
	FPLower = FMath::FInterpTo(FPLower, Shown, Dt, 14.f);
	const float Low = FMath::Clamp((1.f - FPLower) + (FPSwitch >= 0.f ? FMath::Sin(PI * FPSwitch) : 0.f), 0.f, 1.f);
	const FRotator Swing = SwingTime >= 0.f && FPItemShown != 3 ? FPSwing(SwingKind, SwingTime) : FRotator::ZeroRotator;
	FPRoot->SetRelativeLocationAndRotation(FirstPersonPivot + Bob + FVector(0.f, 0.f, -Low * 40.f),
		FRotator(FPSwayPitch + Swing.Pitch - Low * 20.f, FPSwayYaw + Swing.Yaw, Swing.Roll));
}

bool AVLKing::SetFirstPersonTune(const FString& Name, const FVector& V)
{
	const FString N = Name.ToLower();
	FVector* Target = N == TEXT("itemup") ? &FirstPersonItemUp : N == TEXT("itemface") ? &FirstPersonItemFace : N == TEXT("swordface") ? &FirstPersonSwordFace
		: N == TEXT("bowface") ? &FirstPersonBowFace : N == TEXT("itemscale") ? &FirstPersonItemScale : N == TEXT("hand") ? &FirstPersonHand
		: N == TEXT("armdir") ? &FirstPersonArmDir : N == TEXT("pivot") ? &FirstPersonPivot : nullptr;
	if (Target)
	{
		*Target = V;
	}
	else if (N == TEXT("fov"))
	{
		FirstPersonFOV = V.X;
		FirstPersonModelFOV = V.Y > 0.f ? V.Y : FirstPersonModelFOV;
	}
	else if (N == TEXT("scale"))
	{
		FirstPersonScale = V.X;
	}
	else if (N == TEXT("flame"))
	{
		FirstPersonFlame = V;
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
