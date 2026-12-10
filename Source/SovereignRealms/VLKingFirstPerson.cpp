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
#include "VLArrow.h"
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
#include "Materials/MaterialInstanceDynamic.h"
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
	constexpr float FPBoundsScale = 40.f;

	/** Minecraft's held bow, by its own numbers (the owner, 2026-12-08: the references are Minecraft's, so its maths):
	 *  the vanilla item model assets/minecraft/models/item/bow.json, display.firstperson_righthand: rotation [0, -90, 25]
	 *  (JOML rotationXYZ: X, then Y, then Z, applied innermost first), translation [1.13, 3.2, 1.13] pixels, scale 0.68;
	 *  net.minecraft.client.renderer.ItemInHandRenderer: applyItemArmTransform's (0.56, -0.52, -0.72) for the right hand,
	 *  and while the bow is used (UseAnim.BOW) its translate (-0.2785682, 0.18344387, 0.15731531), its turns X -13.935,
	 *  Y 35.3, Z -9.785, the pull's z + 0.04 and Y -45, before the item's own transform; the item model centred, a pixel
	 *  1/16 of a block. The sprite (textures/item/bow.png) has its string from pixel (13, 4) to (4, 13) and the middle
	 *  of its grip at (5.5, 5.5): its tip-to-tip line runs along the diagonal, its wood arcing to the top left corner.
	 *  In Minecraft's view space (x right, y up, z towards the eye; right-handed turns, as FQuat's axis-angle), in blocks.
	 *  -> where the middle of his bow's string goes (camera space, cm: its string matched to the sprite's, nock to nock,
	 *  the shape of the wood his bow's own) and how it is turned (its frame: +z up the bow, -y towards the string, x
	 *  through it). Using: the drawn pose, Pull its draw 0..1. */
	constexpr float MCBlockCm = 100.f;                                   // (a block as 1 m: the lens only sees the angles)
	const float MCBowSpanCm = FMath::Sqrt(162.f) * 0.68f / 16.f * MCBlockCm;    // (the string's length, nock to nock)

	FVector MCToCamera(const FVector& V)
	{
		return FVector(-V.Z, V.X, V.Y);
	}

	void MCBowPose(bool bUsing, float Pull, FVector& OutAt, FQuat& OutQ)
	{
		auto Turn = [](const FVector& Axis, float Deg) { return FQuat(Axis, FMath::DegreesToRadians(Deg)); };
		const FVector X(1.f, 0.f, 0.f), Y(0.f, 1.f, 0.f), Z(0.f, 0.f, 1.f);
		FVector T(0.56f, -0.52f, -0.72f);
		FQuat M = FQuat::Identity;
		if (bUsing)
		{
			T += FVector(-0.2785682f, 0.18344387f, 0.15731531f);
			M = Turn(X, -13.935f) * Turn(Y, 35.3f) * Turn(Z, -9.785f);
			T += M.RotateVector(FVector(0.f, 0.f, Pull * 0.04f));
			M = M * Turn(Y, -45.f);
		}
		T += M.RotateVector(FVector(1.13f, 3.2f, 1.13f) / 16.f);
		M = M * (Turn(X, 0.f) * Turn(Y, -90.f) * Turn(Z, 25.f));
		const FVector StringMid = T + M.RotateVector(FVector(1.f, -1.f, 0.f) * (0.68f / 16.f));
		const FVector Along = M.RotateVector(FVector(1.f, 1.f, 0.f).GetSafeNormal());       // (tip to tip, up the bow)
		const FVector ToString = M.RotateVector(FVector(1.f, -1.f, 0.f).GetSafeNormal());   // (from the grip to the string)
		const FVector Through = M.RotateVector(FVector(0.f, 0.f, -1.f));
		// (into this camera's axes, which are left-handed against Minecraft's: the frame's x taken through the bow the
		// other way, which a bow, flat on its plane, does not show)
		OutQ = FMatrix(-MCToCamera(Through), -MCToCamera(ToString), MCToCamera(Along), FVector::ZeroVector).ToQuat();
		OutAt = MCToCamera(StringMid) * MCBlockCm;
	}

	/** Minecraft's first-person arm (the empty hand), by its own numbers (the owner, 2026-12-08: one shape for every
	 *  hero, Minecraft's): net.minecraft.client.renderer.ItemInHandRenderer.renderPlayerArm for the right arm, no swing,
	 *  fully equipped: translate (0.64, -0.6, -0.72), Y 45, translate (-1, 3.6, 3.5), Z 120, X 200, Y -135, translate
	 *  (5.6, 0, 0); then the player model's right arm (PlayerModel: its pivot (-5, 2, 0) px, its box from (-3, -2, -2),
	 *  4 by 12 by 4 px, +y down the arm to the hand). -> the middle of its shoulder end (camera space, cm) and its turn
	 *  (its frame: +x down the arm to the hand, y and z across it); a pixel is MCBlockCm / 16. */
	constexpr float MCArmPx = 12.f, MCArmWidePx = 4.f;

	void MCArmPose(FVector& OutAt, FQuat& OutQ)
	{
		auto Turn = [](const FVector& Axis, float Deg) { return FQuat(Axis, FMath::DegreesToRadians(Deg)); };
		const FVector X(1.f, 0.f, 0.f), Y(0.f, 1.f, 0.f), Z(0.f, 0.f, 1.f);
		FVector T(0.64f, -0.6f, -0.72f);
		FQuat M = Turn(Y, 45.f);
		T += M.RotateVector(FVector(-1.f, 3.6f, 3.5f));
		M = M * Turn(Z, 120.f) * Turn(X, 200.f) * Turn(Y, -135.f);
		T += M.RotateVector(FVector(5.6f, 0.f, 0.f));
		const FVector Shoulder = T + M.RotateVector(FVector(-5.f - 1.f, 2.f - 2.f, 0.f) / 16.f);
		const FVector Along = MCToCamera(M.RotateVector(Y)), Across = MCToCamera(M.RotateVector(X));
		OutQ = FMatrix(Along, Across, FVector::CrossProduct(Along, Across), FVector::ZeroVector).ToQuat();
		OutAt = MCToCamera(Shoulder) * MCBlockCm;
	}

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
		// (it is culled by the view's own lens, not its own: under a narrow one (the Medium lens, a drawn bow's or the
		// glass's zoom) a piece at the edge of the view model's wider lens fell outside it and vanished. Its bounds
		// are made big enough to take in the eyes)
		M->SetBoundsScale(FPBoundsScale);
		M->RegisterComponent();
		return M;
	}

	/** The view model's swing (the owner, 2026-12-07: upright at rest, it tilts and arcs only while it swings), on
	 *  Minecraft's curves (its first-person item renderer's swing, read in the decompiled 1.8.9 client, MCP names:
	 *  ItemRenderer.transformFirstPersonItem and renderPlayerArm; README, "First person", the sources): the chop goes by the sine of a ROOT of the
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
		const float Root = FMath::Sqrt(Share);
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
		default:    // the empty arm's (renderPlayerArm): in across the view and forward, up a little and down
			P.R = FRotator(-24.f * G, -60.f * G, -20.f * F);
			P.T = FVector(20.f * M, -16.f * G, 12.f * G2 - 4.f * G);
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
		TEXT("vl.FirstPerson [1|0] | look Yaw Pitch | set itemup|itemface|swordface|bowface|itemscale|hand|itemat|itemlift|bowrest|bowdraw|armdir|pivot X Y Z | set bowtilt Rest Drawn Turn | set bowlean Rest Drawn Yaw | set bowtremble Cm Degrees | set torchlightat X Y Z | set armbox ProudPx [1: show the empty arm whatever is held] | set fov View Model Run | set lens 0|1 [MediumFOV] (Wide | Medium, the setting; MediumFOV < 0: the hero camera's own lens) | set bowzoom Share | set bowzoomtime In Hold Out (the drawn bow's lens: seconds in, held after a shot, out) | set scale S | set armscale Scale Roll | set flame Scale Height | set glass Scale Height | set swingtest Kind Share (Share < 0: off) | set bob Side Down Roll | set stride Walk Run | set sway PerDegS Max Hz | set swing Seconds Arc Reach | state: first person (V) on / off (no argument: as V does), the eyes turned, a number of the view model, or its state in the log"),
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

bool AVLKing::WheelToFirstPerson(int32 Notch)
{
	if (Notch == 0 || !bHeroMode || bDead)
	{
		return false;
	}
	// (a bow being drawn, the spyglass up: the wheel does nothing to the view)
	float Fill = 0.f;
	bool bReady = false;
	const UVLArcherCombat* Bow = UVLArcherCombat::For(this, false);
	const UVLSpy* Spy = UVLSpy::IsSpy(this) ? UVLSpy::For(this, false) : nullptr;
	if ((Bow && Bow->GetDrawState(Fill, bReady)) || (Spy && Spy->GetRaise() > 0.f))
	{
		FPWheelArmedAt = -100.0;
		return true;
	}
	// past the limit: further in at the hero view's closest zoom, or out of the eyes
	const bool bPast = bFirstPerson ? Notch > 0 : (Notch < 0 && Zoom <= 0.001f && ViewMode == 0);
	if (!bPast)
	{
		FPWheelArmedAt = -100.0;
		return bFirstPerson;        // (the eyes do not zoom)
	}
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (FPWheelDir != Notch || Now - FPWheelArmedAt > FirstPersonWheelSeconds)
	{
		FPWheelArmedAt = Now;       // the first notch only arms it: one stray notch changes nothing
		FPWheelDir = Notch;
		return true;
	}
	FPWheelArmedAt = -100.0;
	if (!bFirstPerson)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("first person: by the wheel, pushed in past the closest zoom"));
		SetFirstPerson(true);
	}
	else
	{
		// out to the hero view at its closest zoom, behind him the way he looks (wherever V had come from): scrolling
		// on out zooms out from there
		UE_LOG(LogSovereignRealms, Log, TEXT("first person: by the wheel, out to the hero view at its closest zoom"));
		FPReturn = FirstPersonReturnNow();
		FPReturn.bOverview = false;
		FPReturn.Zoom = 0.f;
		FPReturn.LookPitch = 0.f;
		FPReturn.ManualPitch = 0.f;
		FPReturn.ManualArm = 0.f;
		SetFirstPerson(false);
	}
	return true;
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
	UE_LOG(LogSovereignRealms, Log, TEXT("first person: %s, %s, blend %.2f, hero %d view %d, eyes at %.0f %.0f %.0f (%.0f over his feet), pitch %.1f yaw %.1f, fov %.1f, body hidden %d (%d parts), view model %s, overview at %.0f %.0f yaw %.1f zoom %.3f, hero camera yaw %.1f zoom %.3f look %.1f, crosshair %.2f, holding %d, torch or lantern light %s %.1f at %.0f %.0f %.0f"),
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
	return FMath::Lerp(CameraFOV, HorizontalFOV(FirstPersonLensFOV()), FPSmooth(FPBlend));
}

namespace
{
	int32 GFirstPersonLens = -1;        // (-1: not read from the user settings yet)
}

int32 AVLKing::GetFirstPersonLens()
{
	if (GFirstPersonLens < 0)
	{
		int32 Saved = 0;
		if (GConfig)
		{
			GConfig->GetInt(TEXT("SovereignRealms.Camera"), TEXT("FirstPersonLens"), Saved, GGameUserSettingsIni);
		}
		GFirstPersonLens = FMath::Clamp(Saved, 0, 1);
	}
	return GFirstPersonLens;
}

void AVLKing::SetFirstPersonLens(int32 Lens, bool bSave)
{
	GFirstPersonLens = FMath::Clamp(Lens, 0, 1);
	if (bSave && GConfig)
	{
		GConfig->SetInt(TEXT("SovereignRealms.Camera"), TEXT("FirstPersonLens"), GFirstPersonLens, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("first person: the lens is %s"), FirstPersonLensName(GFirstPersonLens));
}

const TCHAR* AVLKing::FirstPersonLensName(int32 Lens)
{
	return Lens == 1 ? TEXT("Medium") : TEXT("Wide");
}

float AVLKing::FirstPersonLensFOV() const
{
	float Base = FirstPersonFOV;
	if (GetFirstPersonLens() == 1)
	{
		// Medium: a lens of its own (FirstPersonMediumFOV), or the hero camera's own if none is given (its CameraFOV is
		// across; here it is the vertical angle that is that one in the view's shape). (A third, Close, the hero
		// camera's own, was a setting for an hour on 2026-12-08: the owner wants that zoom only while a bow is drawn,
		// FirstPersonBowLens)
		const float Across = HorizontalFOV(90.f);
		const float Aspect = FMath::Tan(FMath::DegreesToRadians(Across) * 0.5f);      // (tan 45 is 1: the view's shape)
		Base = FirstPersonMediumFOV > 0.f ? FirstPersonMediumFOV
			: FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(CameraFOV) * 0.5f) / FMath::Max(Aspect, 0.1f)));
	}
	return Base + FPRunFov * Base / FMath::Max(FirstPersonFOV, 1.f);
}

float AVLKing::FirstPersonBowLens() const
{
	// (the owner, 2026-12-08: drawn, the lens closes in to the hero view's own zoom, the hero camera's CameraFOV: the
	// share of the first-person lens that is; FirstPersonBowZoom of the way there)
	const float Close = FMath::Clamp(CameraFOV / FMath::Max(HeroFOV(), 1.f), 0.2f, 1.f);
	const float Target = FMath::Lerp(1.f, Close, FMath::Clamp(FirstPersonBowZoom, 0.f, 1.f));
	// (no longer the draw's pull: its own quick, sticky lens, PoseViewModel; 2026-12-09)
	return FMath::Lerp(1.f, Target, FPSmooth(FMath::Clamp(FPBowZoom, 0.f, 1.f)) * FPSmooth(FPBlend));
}

bool AVLKing::FirstPersonArrowStart(FVector& OutAt) const
{
	// (only this game's player, at his eyes, his bow the item in view and shown: not the Spy's glass up)
	if (!bFirstPerson || FPBlend < 0.5f || !FPBowFrame || FPItemShown != 3 || FPBowFrame->bHiddenInGame || !Camera)
	{
		return false;
	}
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController())
	{
		return false;
	}
	// the arrow rest: where the arrow crosses the bow, NockAbove up its length from the grip (the frame's origin), as
	// PoseViewModel lays the drawn arrow
	const UVLArcherCombat* Archer = UVLArcherCombat::For(const_cast<AVLKing*>(this), false);
	const FVector Rest =FPBowFrame->GetComponentTransform().TransformPosition(FPBowAxis * (Archer ? Archer->NockAbove : 8.f));
	// the view model is drawn by its own lens and pulled in towards the eye (UE's first-person rendering: the
	// camera's FirstPersonFieldOfView and FirstPersonScale): the point of the world the scene's lens shows there,
	// at the view model's own depth (FMinimalViewInfo::TransformWorldToFirstPerson, the scale left out; its use for a
	// projectile spawned from a first-person weapon). The view just drawn, else the camera's own settings
	FMinimalViewInfo View;
	if (PC->PlayerCameraManager)
	{
		View = PC->PlayerCameraManager->GetCameraCacheView();
	}
	else
	{
		View.Location = Camera->GetComponentLocation();
		View.Rotation = Camera->GetComponentRotation();
		View.FOV = Camera->FieldOfView;
		View.FirstPersonFOV = Camera->FirstPersonFieldOfView;
		View.bUseFirstPersonParameters = Camera->bEnableFirstPersonFieldOfView;
	}
	OutAt = View.bUseFirstPersonParameters && View.ProjectionMode == ECameraProjectionMode::Perspective ? View.TransformWorldToFirstPerson(Rest, true) : Rest;
	return true;
}

float AVLKing::LookZoomScale() const
{
	if (!Camera || !bHeroMode)
	{
		return 1.f;
	}
	const float Wide = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(HeroFOV(), 5.f, 170.f)) * 0.5f);
	const float Now = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Camera->FieldOfView, 5.f, 170.f)) * 0.5f);
	// (the owner, 2026-12-08: through the spyglass the view panned too slowly; the square root of the narrowing, and
	// never under 0.45: a narrowed lens still turns calmer, but not by its whole 6.7 times)
	return FMath::Clamp(FMath::Sqrt(Now / Wide), 0.45f, 1.f);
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
		// (2026-12-10, the owner on walking the beach: "no sudden walls, steps or stops at the waterline") The eye has no
		// lag, so every step of the ground was a jolt of the whole view: a bed that goes down a quarter slab every half
		// metre shook it eight times a second at a walk. A step taken on foot (not a fall, a jump or a move from afar) is
		// now ridden over: the eye stays where it was and eases to its new height (FirstPersonStepRate a second). The
		// player's own view only: nothing of the unit moves differently, on this machine or any other
		if (A > 0.f)
		{
			const float Z = float(GetActorLocation().Z);
			const UCharacterMovementComponent* Walk = GetCharacterMovement();
			const float Dz = Z - FPLastZ;
			if (bFPLastZSet && FMath::Abs(Dz) <= 65.f && Walk && Walk->IsMovingOnGround())
			{
				FPStepZ = FMath::Clamp(FPStepZ - Dz, -70.f, 70.f);
			}
			else if (FMath::Abs(Dz) > 65.f)
			{
				FPStepZ = 0.f;
			}
			FPLastZ = Z;
			bFPLastZSet = true;
			FPStepZ = FMath::FInterpTo(FPStepZ, 0.f, DeltaSeconds, FMath::Max(FirstPersonStepRate, 1.f));
		}
		else
		{
			FPStepZ = 0.f;
			bFPLastZSet = false;
		}
		// the arm pulled in to nothing, at the height of his eyes; it trails him less and less on the way (none at the eyes)
		Boom->SetRelativeLocation(FMath::Lerp(FPBoomRest, FVector(0.f, 0.f, EyeHeight() + FPStepZ), A));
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
			// (a bow drawn in first person narrows the lens with the draw, as the Spy's glass does; the view model has
			// its own lens and keeps its place)
			Camera->SetFieldOfView(HeroFOV() * FirstPersonBowLens());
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
	HideNearUnits(PC, bFirstPerson && A > 0.7f, DeltaSeconds);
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

void AVLKing::HideNearUnits(APlayerController* PC, bool bOn, float DeltaSeconds)
{
	// (the owner, 2026-12-07: a follower at his shoulder filled a third of the view) his own side's units within
	// FirstPersonClearRadius of his eyes are not drawn in this view (the player's own list of hidden actors: the view
	// alone, nothing of the game); they come back 30 cm further out, so one at the edge does not flicker
	if (!bOn && FPNearHidden.Num() == 0)
	{
		return;
	}
	FPNearClock -= DeltaSeconds;
	if (bOn && FPNearClock > 0.f)
	{
		return;
	}
	FPNearClock = 0.1f;
	TArray<TWeakObjectPtr<AActor>> Was = MoveTemp(FPNearHidden);
	FPNearHidden.Reset();
	if (bOn && Camera && FirstPersonClearRadius > 0.f)
	{
		const FVector Eye = Camera->GetComponentLocation();
		for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
		{
			AVLKing* U = *It;
			if (U == this || U->Team != Team || U->IsDead())
			{
				continue;
			}
			const float Reach = FirstPersonClearRadius + (Was.Contains(U) ? 30.f : 0.f);
			if (FVector::DistSquared2D(U->GetActorLocation(), Eye) < FMath::Square(Reach))
			{
				FPNearHidden.Add(U);
			}
		}
	}
	if (PC)
	{
		for (const TWeakObjectPtr<AActor>& W : Was)
		{
			if (AActor* Actor = W.Get(); Actor && !FPNearHidden.Contains(W))
			{
				PC->HiddenActors.Remove(Actor);
			}
		}
		for (const TWeakObjectPtr<AActor>& W : FPNearHidden)
		{
			if (AActor* Actor = W.Get())
			{
				PC->HiddenActors.AddUnique(Actor);
			}
		}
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
	SetRigInstanced(false);     // ensure this unit's real PartMesh components are registered before hiding from owner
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
	// the arm (shown only while the hand is empty; what he holds is shown alone, Minecraft's way): Minecraft's arm, the
	// same box for every hero (the owner, 2026-12-08): 4 by 4 by 12 pixels, along +x from the shoulder (0) to the
	// hand's end (12), placed as Minecraft places it (MCArmPose); only its style is the hero's own
	{
		const FVLPart* Root = ByName.FindRef(TEXT("ArmR"));
		Root = Root ? Root : ByName.FindRef(TEXT("ForeR"));
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		const UStaticMeshComponent* RootSrc = Root ? RigMesh(RigFind(Root->Name)) : nullptr;
		UMaterialInterface* Paint = nullptr;
		if (RootSrc)
		{
			for (int32 i = 0; i < RootSrc->GetNumMaterials() && !Paint; ++i)
			{
				UMaterialInterface* Mat = RootSrc->GetMaterial(i);
				Paint = Mat && Mat->GetName().Contains(TEXT("paint")) ? Mat : nullptr;
			}
			Paint = Paint ? Paint : RootSrc->GetMaterial(0);
		}
		// its style, read off each figure's own arm as modelled (its colours, sRGB, and where each starts and ends,
		// in pixels from the hand's end): Tools/blender/assets/king.py, jonathan.py, troop_spy.py (build_arm). The
		// bare hand and arm are the box itself; the cuff, the vambrace or bracer, the trims and the pauldron or sleeve
		// are raised over it, all by the same thin FirstPersonArmBox.X pixels (the owner: "a rectangle with some added
		// layers on top", flat, a step that shows but no more)
		struct FBand { float From, To; bool bRaised; const TCHAR* Hex; };
		static const FBand KingArm[] = {
			{ 0.f, 2.5f, false, TEXT("A85A2C") },           // the bare fist
			{ 2.5f, 3.2f, false, TEXT("3E2A1E") },          // the leather cuff
			{ 3.2f, 3.7f, true, TEXT("8F9198") },           // the big vambrace, its plates' edges darker
			{ 3.7f, 6.4f, true, TEXT("B1B3B9") },
			{ 6.4f, 6.9f, true, TEXT("8F9198") },
			{ 6.9f, 7.6f, true, TEXT("E9A013") },           // the gold band
			{ 3.2f, 7.6f, false, TEXT("B1B3B9") },
			{ 7.6f, 8.8f, false, TEXT("A85A2C") },          // the bare upper arm
			{ 8.8f, 9.5f, true, TEXT("E9A013") },           // the pauldron, its gold edging
			{ 9.5f, 12.f, true, TEXT("8F9198") },
			{ 8.8f, 12.f, false, TEXT("8F9198") },
		};
		static const FBand JonathanArm[] = {
			{ 0.f, 2.f, false, TEXT("8A4A2A") },            // the glove
			{ 2.f, 2.4f, false, TEXT("6E381E") },           // its cuff
			{ 2.4f, 3.3f, true, TEXT("FFB616") },           // the steel vambrace, gold bands at both ends
			{ 3.3f, 5.f, true, TEXT("B6B2B3") },
			{ 5.f, 5.9f, true, TEXT("FFB616") },
			{ 2.4f, 5.9f, false, TEXT("B6B2B3") },
			{ 5.9f, 8.9f, false, TEXT("C06A30") },          // the bare arm
			{ 8.9f, 9.8f, true, TEXT("A19EA2") },           // the lame
			{ 9.8f, 10.3f, true, TEXT("FFB616") },          // the pauldron, its gold edging
			{ 10.3f, 12.f, true, TEXT("B6B2B3") },
			{ 8.9f, 12.f, false, TEXT("B6B2B3") },
		};
		static const FBand SpyArm[] = {
			{ 0.f, 2.f, false, TEXT("96592A") },            // the glove
			{ 2.f, 2.8f, false, TEXT("78441E") },           // its wrist
			{ 2.8f, 3.3f, true, TEXT("4E2F1A") },           // the leather bracer, its two straps and its upper lip
			{ 3.3f, 4.1f, true, TEXT("6A4226") },
			{ 4.1f, 5.f, true, TEXT("96602F") },
			{ 5.f, 5.5f, true, TEXT("6A4226") },
			{ 5.5f, 5.9f, true, TEXT("82532F") },
			{ 5.9f, 6.8f, true, TEXT("EBD09A") },           // the sleeve's cuff turned back over it
			{ 2.8f, 6.8f, false, TEXT("6A4226") },
			{ 6.8f, 7.2f, false, TEXT("C2A066") },          // the sleeve gathered at the elbow
			{ 7.2f, 9.4f, true, TEXT("DCBC80") },           // the puffed sleeve
			{ 9.4f, 10.3f, true, TEXT("FFB616") },          // the capelet's gold border
			{ 10.3f, 12.f, true, TEXT("566E20") },          // the capelet
			{ 7.2f, 12.f, false, TEXT("DCBC80") },
		};
		const bool bSpy = UVLSpy::IsSpy(this);
		const FBand* Bands = IsJonathan() ? JonathanArm : bSpy ? SpyArm : KingArm;
		const int32 NumBands = IsJonathan() ? UE_ARRAY_COUNT(JonathanArm) : bSpy ? UE_ARRAY_COUNT(SpyArm) : UE_ARRAY_COUNT(KingArm);
		for (int32 b = 0; b < NumBands && Cube; ++b)
		{
			const FBand& L = Bands[b];
			UStaticMeshComponent* M = FPPiece(this, FString::Printf(TEXT("FirstPerson_ArmBand%d"), b), Cube, FPArm);
			M->ComponentTags.Add(L.bRaised ? TEXT("Raised") : TEXT("Base"));
			// (x: from the hand's end at 12 back towards the shoulder at 0; a raised band runs a hair past the box's
			// shoulder end, so no two end faces lie in one plane)
			const float Near = MCArmPx - L.To - (L.bRaised && L.To >= MCArmPx ? 0.02f : 0.f), Far = MCArmPx - L.From;
			M->SetRelativeLocation(FVector((Near + Far) * 0.5f, 0.f, 0.f));
			M->SetRelativeScale3D(FVector(Far - Near, MCArmWidePx, MCArmWidePx) / 100.f);
			if (Paint)
			{
				UMaterialInstanceDynamic* Band = UMaterialInstanceDynamic::Create(Paint, this);
				Band->SetVectorParameterValue(TEXT("Tint"), FLinearColor(FColor::FromHex(L.Hex)));
				M->SetMaterial(0, Band);
			}
			FPMeshes.Add(M);
			FPArmBands.Add(M);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("first person: the arm of %s, Minecraft's 4 by 4 by 12, %d bands"), *GetDisplayName(), NumBands);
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
		// only the bow, no hand (the owner, 2026-12-08: the grip's big iron-grey wrap read as a Minecraft fist on it): in
		// the view model the wrap's metal is the bow's own dark wood, so it reads as a plain wooden bow (his figure's bow
		// keeps its iron wrap)
		if (TObjectPtr<UStaticMeshComponent>* BowMesh = FPMeshes.FindByPredicate([](const UStaticMeshComponent* M) { return M && M->GetName() == TEXT("FirstPerson_Bow"); }))
		{
			for (int32 i = 0; i < (*BowMesh)->GetNumMaterials(); ++i)
			{
				UMaterialInterface* Mat = (*BowMesh)->GetMaterial(i);
				if (Mat && Mat->GetName().Contains(TEXT("metal")))
				{
					UMaterialInstanceDynamic* Wood = UMaterialInstanceDynamic::Create(Mat, this);
					Wood->SetVectorParameterValue(TEXT("Tint"), FLinearColor(FirstPersonBowGrip));
					Wood->SetScalarParameterValue(TEXT("Metallic"), 0.f);
					Wood->SetScalarParameterValue(TEXT("Roughness"), 0.85f);
					(*BowMesh)->SetMaterial(i, Wood);
				}
			}
		}
		// its string comes back with the draw, and an arrow (the figure's own) lies on it while he draws (the owner,
		// 2026-12-07: the item alone, no hand): each half of the string on a joint of its own at its limb's tip, laid
		// along the joint's Z so that it can be turned and stretched to the nock, as UVLArcherCombat does in his hands
		if (FPBowFrame && U && L && B)
		{
			const FQuat MeshQ = FRotator(0.f, Loaded->MeshYaw, 0.f).Quaternion();
			FPStringEnd[0] = U->Pivot - B->Pivot;
			FPStringEnd[1] = L->Pivot - B->Pivot;
			FPStringMid = (FPStringEnd[0] + FPStringEnd[1]) * 0.5f;
			FPBowAxis = (FPStringEnd[0] - FPStringEnd[1]).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			FPBowString = (FPStringMid - FPBowAxis * FVector::DotProduct(FPStringMid, FPBowAxis)).GetSafeNormal(UE_SMALL_NUMBER, FVector::BackwardVector);
			for (int32 Half = 0; Half < 2; ++Half)
			{
				const FString Name = Half == 0 ? TEXT("FirstPerson_BowStringU") : TEXT("FirstPerson_BowStringL");
				TObjectPtr<UStaticMeshComponent>* Found = FPMeshes.FindByPredicate([&](const UStaticMeshComponent* M) { return M && M->GetName() == Name; });
				if (!Found)
				{
					continue;
				}
				const FQuat Fix = FQuat::FindBetweenNormals((FPStringMid - FPStringEnd[Half]).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector), FVector::UpVector);
				USceneComponent* Joint = NewObject<USceneComponent>(this, *(Name + TEXT("Joint")));
				Joint->SetupAttachment(FPBowFrame);
				Joint->SetRelativeLocationAndRotation(FPStringEnd[Half], Fix.Inverse());
				Joint->RegisterComponent();
				(*Found)->AttachToComponent(Joint, FAttachmentTransformRules::KeepRelativeTransform);
				(*Found)->SetRelativeLocationAndRotation(FVector::ZeroVector, Fix * MeshQ);
				FPStringJoint[Half] = Joint;
				FPStringFix[Half] = Fix;
			}
			if (const FVLPart* A = ByName.FindRef(TEXT("Arrow")); A && A->Mesh)
			{
				FPArrowJoint = NewObject<USceneComponent>(this, TEXT("FirstPerson_ArrowJoint"));
				FPArrowJoint->SetupAttachment(FPBowFrame);
				FPArrowJoint->RegisterComponent();
				FPArrow = FPPiece(this, TEXT("FirstPerson_Arrow"), A->Mesh, FPArrowJoint);
				FPArrow->SetRelativeRotation(MeshQ);
				if (const UStaticMeshComponent* Src = RigMesh(RigFind(A->Name)))
				{
					for (int32 i = 0; i < Src->GetNumMaterials(); ++i)
					{
						FPArrow->SetMaterial(i, Src->GetMaterial(i));
					}
				}
				FPMeshes.Add(FPArrow);
			}
		}
	}
	// the Spy's spyglass: its grip is its origin, its big lens up
	if (UVLSpy::IsSpy(this))
	{
		FPGlassFrame = Item(TEXT("Spyglass"), GetDefault<UVLSpy>()->GlassDir, FVector(0.f, 1.f, 0.f), TEXT("Spyglass"));
	}
	// the torch (its mesh is UVLTorch's, given once he has one: PoseViewModel), the fire on its head, its light (or his lantern's)
	FPTorch = FPPiece(this, TEXT("FirstPerson_Torch"), nullptr, FPHold);
	FPMeshes.Add(FPTorch);
	FPLight = NewObject<UPointLightComponent>(this, TEXT("FirstPerson_TorchLight"));
	FPLight->SetMobility(EComponentMobility::Movable);
	FPLight->SetupAttachment(FPTorch);
	UVLTorch::InitTorchLight(FPLight);
	FPLight->SetVisibility(false);
	FPLight->RegisterComponent();
	// a light a hand's breadth from the view model burns it white: while the torch burns the view model takes its
	// light from a twin of it, as warm and from the same place but a quarter as strong, on lighting channel 1 (the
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
		FPFlame->SetBoundsScale(FPBoundsScale);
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
	const bool bLantern = TorchComp && TorchComp->IsLantern();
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
		// (the bow while he draws it, the glass up or not: the glass's lens stays, the hand is the bow's; Jonathan's view
		// model, the item alone)
		Want = FPBowFrame && FPBowHold > 0.f ? 3 : 4;
	}
	else if (FPBowFrame)
	{
		Want = 3;
	}
	else if (FPSwordFrame && (!Loaded->bHasSheath || DrawVis > 0.5f))
	{
		Want = 1;
	}
	if (FirstPersonArmBox.Y > 0.f)
	{
		Want = 0;          // (vl.FirstPerson set armbox W 1: the empty hand's arm whatever he holds, to look at it)
	}
	// (the torch is never shown (the owner, 2026-12-08): he carries it in his LEFT hand, and the view shows only the
	// right; its light still shines while it burns, from where his left hand holds it: below)
	if (Lamp && FPTorch && FPTorch->GetStaticMesh() != Lamp->GetStaticMesh())
	{
		FPTorch->SetStaticMesh(Lamp->GetStaticMesh());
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
	Show(FPArm, bShow && !bAtEye && FPItemShown == 0);      // (the arm only while the hand is empty)
	Show(FPSwordFrame, bShow && FPItemShown == 1);
	Show(FPTorch, bShow && FPItemShown == 2);
	Show(FPBowFrame, bShow && FPItemShown == 3);
	Show(FPGlassFrame, bShow && FPItemShown == 4 && !bAtEye);
	// (the spyglass's view, VLSpyScope.cpp: his eye is at the glass, so nothing he holds shows in it: a bow drawn
	// meanwhile neither, nor its arrow)
	if (const bool bScope = Spy && Spy->GetScopeShare() > 0.75f; FPBowFrame && FPBowFrame->bHiddenInGame != bScope)
	{
		FPBowFrame->SetHiddenInGame(bScope, true);
	}
	// the torch: its head glows as his own does; its fire and its light while his torch burns. Jonathan's lantern is not
	// shown either (the owner, 2026-12-08: it floated in the air beside the bow), only its light while it is lit
	const float Burn = Lamp ? TorchComp->GetFlame() * FMath::Clamp((Drawn - 0.3f) / 0.7f, 0.f, 1.f) : bLantern ? TorchComp->GetFlame() : 0.f;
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
		// (whatever the hand shows while his torch or lantern burns: it is its light, and his own lamp is dark meanwhile)
		const bool bLit = bShow && Burn > 0.01f;
		Show(FPLight, bLit);
		Show(FPFill, bLit);
		if (bLit)
		{
			UVLTorch::LightInFirstPerson(FPLight, bLantern, true, FPClock, 0.37f, Burn);
			UVLTorch::LightInFirstPerson(FPFill, bLantern, false, FPClock, 0.37f, Burn / 4.f);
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
	// hurt: the view model flashes white with his figure (its overlay, FlashMID: UpdateFlash), briefly, and not
	// again at once however fast the blows come
	{
		const bool bNewFlash = bFlashOn && FlashLeft > FPFlashSeen + 1e-3f;      // (a flash begun, or begun again)
		FPFlashSeen = bFlashOn ? FlashLeft : 0.f;
		FPFlashGap = FMath::Max(FPFlashGap - Dt, 0.f);
		if (bNewFlash && FPFlashGap <= 0.f && bShow)
		{
			FPFlashLeft = FirstPersonFlashSeconds;
			FPFlashGap = FirstPersonFlashGap;
		}
		else
		{
			FPFlashLeft = FMath::Max(FPFlashLeft - Dt, 0.f);
		}
		const bool bFlashNow = bShow && FPFlashLeft > 0.f && FlashMID;
		if (bFlashNow != bFPFlash)
		{
			bFPFlash = bFlashNow;
			for (UStaticMeshComponent* M : FPMeshes)
			{
				M->SetOverlayMaterial(bFlashNow ? FlashMID : nullptr);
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
		FPBowPull = 0.f;
		FPBowZoom = 0.f;
		FPBowZoomHold = 0.f;
		FPSwingRot = FRotator::ZeroRotator;
		FPSwingAt = FVector::ZeroVector;
		FPYawRate = FPPitchRate = 0.f;
		FPLastYaw = CamYaw;
		FPLastPitch = FPPitch;
		FPHits = HitsLanded;
		bFPFalling = bFalling;
		return;
	}
	if (Camera)
	{
		Camera->SetFirstPersonFieldOfView(HorizontalFOV(FirstPersonModelFOV));      // (its own lens, whatever the view's shape)
		Camera->SetFirstPersonScale(FMath::Clamp(FirstPersonScale, 0.05f, 1.f));
	}
	// the empty hand's arm: Minecraft's, where Minecraft puts it (MCArmPose), a pixel MCBlockCm / 16 times ArmScale;
	// Hand (cm) and ArmDir (degrees: roll, pitch, yaw) nudge it from there, ArmRoll turns it about its length. What he
	// holds stands alone at FirstPersonItemAt (the bow: Minecraft's own pose, below)
	FVector ArmAt;
	FQuat ArmQ;
	MCArmPose(ArmAt, ArmQ);
	ArmQ = FRotator(FirstPersonArmDir.Y, FirstPersonArmDir.Z, FirstPersonArmDir.X).Quaternion() * ArmQ * FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(FirstPersonArmRoll));
	const float ArmPx = MCBlockCm / 16.f * FMath::Max(FirstPersonArmScale, 0.05f);
	ArmAt += FirstPersonHand;
	FPArm->SetRelativeLocationAndRotation(ArmAt - FirstPersonPivot, ArmQ);
	FPArm->SetRelativeScale3D(FVector(ArmPx));
	for (UStaticMeshComponent* Band : FPArmBands)
	{
		// (its raised bands proud of the box by ArmBox.X pixels all round)
		const float Wide = (MCArmWidePx + (Band->ComponentHasTag(TEXT("Raised")) ? 2.f * FMath::Max(FirstPersonArmBox.X, 0.f) : 0.f)) / 100.f;
		const FVector Was = Band->GetRelativeScale3D();
		if (!FMath::IsNearlyEqual(Was.Y, Wide))
		{
			Band->SetRelativeScale3D(FVector(Was.X, Wide, Wide));
		}
	}
	const FVector ArmHand = ArmAt + ArmQ.RotateVector(FVector(MCArmPx * ArmPx, 0.f, 0.f));
	// the bow: Minecraft's own pose (MCBowPose: its item model's first-person transform and ItemInHandRenderer's), at
	// rest and drawn, with its own draw between them; BowRest / BowDraw (cm) and BowTilt / BowLean (degrees) nudge it
	// from there (0: Minecraft's). Held at full draw it trembles; loosed, it kicks forward and springs back to rest
	FVector MCRestAt, MCDrawAt;
	FQuat MCRestQ, MCDrawQ;
	MCBowPose(false, 0.f, MCRestAt, MCRestQ);
	MCBowPose(true, FPBowPull, MCDrawAt, MCDrawQ);
	{
		// (from the string's middle to his bow's grip, the frame's origin: back across the D and down the bow, at its size)
		const float Span = (FPStringEnd[0] - FPStringEnd[1]).Size();
		const float Size = FirstPersonItemScale.Z * (Span > 1.f ? MCBowSpanCm / Span : 1.f);
		const FVector MidInHold(0.f, -float(FVector::DotProduct(FPStringMid, FPBowString)), float(FVector::DotProduct(FPStringMid, FPBowAxis)));
		MCRestAt -= MCRestQ.RotateVector(MidInHold * Size);
		MCDrawAt -= MCDrawQ.RotateVector(MidInHold * Size);
	}
	const FVector Fist = FPItemShown == 0 ? ArmHand : FPItemShown == 3 ? MCRestAt + FirstPersonBowRest
		: FirstPersonItemAt + FVector(0.f, 0.f, FPItemShown == 1 ? FirstPersonItemLift.X : FPItemShown == 2 ? FirstPersonItemLift.Y : 0.f);
	FPBowPull = FMath::FInterpTo(FPBowPull, FPItemShown == 3 && bDrawing ? FPSmooth(BowFill) : 0.f, Dt, bDrawing ? 14.f : 9.f);
	// the drawn bow's lens (FirstPersonBowLens): closed in over FirstPersonBowZoomIn from the moment the draw starts,
	// whatever the pull; held there FirstPersonBowZoomHold after the shot or the let-down (a draw meanwhile renews it,
	// so arrows loosed one after another keep it in), then opened over FirstPersonBowZoomOut
	if (bShow && bDrawing)
	{
		FPBowZoomHold = FMath::Max(FirstPersonBowZoomHold, 0.f);
	}
	else
	{
		FPBowZoomHold = FMath::Max(FPBowZoomHold - Dt, 0.f);
	}
	if ((bShow && bDrawing) || FPBowZoomHold > 0.f)
	{
		FPBowZoom = FMath::Min(FPBowZoom + Dt / FMath::Max(FirstPersonBowZoomIn, 0.01f), 1.f);
	}
	else
	{
		FPBowZoom = FMath::Max(FPBowZoom - Dt / FMath::Max(FirstPersonBowZoomOut, 0.01f), 0.f);
	}
	FVector HoldAt = Fist - FirstPersonPivot;
	FQuat HoldQ = FPTurn(FVector(0.f, 0.f, 1.f), FVector(1.f, 0.f, 0.f), FirstPersonItemUp, FirstPersonItemFace);
	if (FPItemShown == 3)
	{
		// (held at full draw it trembles: two uneven shakes, up and across, and a rock with them)
		FPBowShake = FMath::FInterpTo(FPBowShake, bDrawing && bBowReady ? 1.f : 0.f, Dt, 6.f);
		const float ShakeUp = (FMath::Sin(FPClock * 41.f) * 0.62f + FMath::Sin(FPClock * 27.f) * 0.38f) * FPBowShake;
		const float ShakeSide = (FMath::Sin(FPClock * 33.f + 1.3f) * 0.6f + FMath::Sin(FPClock * 19.f + 0.4f) * 0.4f) * FPBowShake;
		HoldAt += (MCDrawAt + FirstPersonBowDraw - MCRestAt - FirstPersonBowRest) * FPBowPull + FVector(0.f, ShakeSide * 0.7f, ShakeUp) * FirstPersonBowTremble.X;
		HoldQ = FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(FMath::Lerp(FirstPersonBowTilt.X, FirstPersonBowTilt.Y, FPBowPull) + ShakeSide * FirstPersonBowTremble.Y))
			* FQuat(FVector(0.f, 1.f, 0.f), FMath::DegreesToRadians(FMath::Lerp(FirstPersonBowLean.X, FirstPersonBowLean.Y, FPBowPull)))
			* FQuat(FVector(0.f, 0.f, 1.f), FMath::DegreesToRadians(FirstPersonBowLean.Z * FPBowPull)) * FQuat::Slerp(MCRestQ, MCDrawQ, FPBowPull)
			* FQuat(FVector(0.f, 0.f, 1.f), FMath::DegreesToRadians(FirstPersonBowTilt.Z));
	}
	// its string, back with the draw in Minecraft's three pulling stages (its bow's "pulling" models: from the start,
	// at 0.65 and at 0.9 of the pull), each come to quickly; loosed it snaps forward. An arrow lies on it while he draws
	{
		auto Ease = [](float X) { X = FMath::Clamp(X, 0.f, 1.f); return X * X * (3.f - 2.f * X); };
		float StringWant = 0.f;
		if (FPItemShown == 3 && bDrawing)
		{
			StringWant = bBowReady ? 1.f : FMath::Lerp(FMath::Lerp(0.45f * Ease(BowFill / 0.15f), 0.78f, Ease((BowFill - 0.65f) / 0.08f)), 1.f, Ease((BowFill - 0.9f) / 0.06f));
		}
		FPStringPull = FMath::FInterpTo(FPStringPull, StringWant, Dt, StringWant > FPStringPull ? 18.f : 60.f);
		const float MaxDraw = FMath::Max(VLArrowGeom::Length - float(FVector::DotProduct(FPStringMid, FPBowString)) - 6.f, 10.f);
		const FVector Apex = FPStringMid + FPBowString * MaxDraw * FPStringPull;
		for (int32 Half = 0; Half < 2; ++Half)
		{
			if (USceneComponent* Joint = FPStringJoint[Half])
			{
				const FVector Rest = FPStringMid - FPStringEnd[Half], Now = Apex - FPStringEnd[Half];
				const float RestLength = FMath::Max(float(Rest.Size()), 1.f);
				Joint->SetRelativeRotation(FQuat::FindBetweenNormals(Rest / RestLength, Now.GetSafeNormal(UE_SMALL_NUMBER, Rest / RestLength)) * FPStringFix[Half].Inverse());
				Joint->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Max(float(Now.Size()) / RestLength, 0.05f)));
			}
		}
		if (FPArrowJoint && FPArrow)
		{
			const float Above = Archer ? Archer->NockAbove : 8.f;
			const FVector Nock = Apex + FPBowAxis * Above;
			const FVector Way = (FPBowAxis * Above - Nock).GetSafeNormal(UE_SMALL_NUMBER, -FPBowString);
			FPArrowJoint->SetRelativeLocationAndRotation(Nock + Way * VLArrowGeom::NockOffset, FQuat::FindBetweenNormals(VLArrowGeom::Dir.GetSafeNormal(), Way));
			const bool bNocked = bShow && FPItemShown == 3 && bDrawing;
			if (FPArrow->IsVisible() != bNocked)
			{
				FPArrow->SetVisibility(bNocked);
			}
		}
	}
	// the swing: the sword's own cuts (its three blows), the empty hand's and the torch's a punch down. Of an item's,
	// two fifths turns it about the elbow (out of view) and the rest about its own grip: the blade tips right over and
	// stays in view; the empty arm swings whole
	const bool bSwingTest = FirstPersonSwingTest.Y >= 0.f;
	FFPSwingPose Swing = bSwingTest ? FPSwing(FMath::RoundToInt(FirstPersonSwingTest.X), FirstPersonSwingTest.Y, FirstPersonSwing.Y, FirstPersonSwing.Z)
		: SwingTime >= 0.f && FPItemShown != 3 && FPItemShown != 4
		? FPSwing(FPItemShown == 1 ? SwingKind : 3, SwingTime / FMath::Max(FirstPersonSwing.X, 0.05f), FirstPersonSwing.Y, FirstPersonSwing.Z) : FFPSwingPose();
	// (eased after its curve, 0.03 s: a combo's next blow starts where the blade is, not from upright in one frame)
	{
		const float Ease = bSwingTest ? 1.f : 1.f - FMath::Exp(-Dt / 0.03f);
		FPSwingRot += (Swing.R - FPSwingRot) * Ease;
		FPSwingAt += (Swing.T - FPSwingAt) * Ease;
		Swing.R = FPSwingRot;
		Swing.T = FPSwingAt;
	}
	const FRotator ArmSwing = Swing.R * (FPItemShown == 0 ? 0.8f : 0.4f);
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
		// (Minecraft's size: its string as long on the screen as the sprite's, ItemScale.Z times)
		const float Span = (FPStringEnd[0] - FPStringEnd[1]).Size();
		FPBowFrame->SetRelativeScale3D(FVector(FirstPersonItemScale.Z * (Span > 1.f ? MCBowSpanCm / Span : 1.f)));
	}
	if (FPGlassFrame)
	{
		FPGlassFrame->SetRelativeScale3D(FVector(FMath::Max(FirstPersonGlass.X, 0.01f)));
		FPGlassFrame->SetRelativeLocation(FVector(0.f, 0.f, FirstPersonGlass.Y));
	}
	if (FPFlame)
	{
		// (the torch's own, on its head: placed below, once the view model is posed; FirstPersonFlame tunes it)
		FPFlame->SetRelativeScale3D(FVector(1.f));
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
	// (|cosine| with its corner rounded off: the step's bounce without a jerk at its lowest point)
	const float BobCos = FMath::Cos(FPBob);
	const float BobDown = (FMath::Sqrt(BobCos * BobCos + 0.03f) - FMath::Sqrt(0.03f)) / (FMath::Sqrt(1.03f) - FMath::Sqrt(0.03f)) * Amp;
	// a breath standing still
	const float Breath = FMath::Sin(FPClock * 1.5f) * Still;
	// the sway (ItemInHandRenderer's hand lagging the view, here a spring): a turn of the view leaves it behind
	// (the turn's rate eased first, 0.05 s: one slow frame or one jerk of the mouse does not kick the springs)
	FPYawRate += (FMath::FindDeltaAngleDegrees(FPLastYaw, CamYaw) / Dt - FPYawRate) * (1.f - FMath::Exp(-Dt / 0.05f));
	FPPitchRate += ((FPPitch - FPLastPitch) / Dt - FPPitchRate) * (1.f - FMath::Exp(-Dt / 0.05f));
	const float YawRate = FPYawRate, PitchRate = FPPitchRate;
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
	// (the glass raised to his eye takes the hand up with it; not while the hand shows the bow: the Spy drawing with
	// the glass up, its lens stays and the bow is held as Jonathan holds his)
	const float GlassPose = FPItemShown == 3 ? 0.f : Glass;
	const FVector At(
		Swing.T.X + FPRecoil.X - FPSurge.X * 1.2f - GlassPose * 10.f,
		BobSide * FirstPersonBob.X + FPSwayYaw.X * 0.3f - FPStrafe.X * 1.6f + Swing.T.Y - Low * 5.f - GlassPose * 16.f,
		-BobDown * FirstPersonBob.Y + Breath * 0.3f + FPHeave.X + FPSwayPitch.X * 0.25f - FMath::Abs(FPSurge.X) * 0.8f + Swing.T.Z - Low * 62.f + GlassPose * 12.f);
	const FRotator Rot(
		FPSwayPitch.X + ArmSwing.Pitch - BobDown * 1.6f + FMath::Sin(FPClock * 1.5f + 0.8f) * Still * 0.35f - Low * 30.f + FPRecoil.X * 0.9f - FPHeave.X * 0.8f - GlassPose * 55.f,
		FPSwayYaw.X + ArmSwing.Yaw - GlassPose * 12.f,
		FPSwayRoll.X + ArmSwing.Roll + BobSide * FirstPersonBob.Z + FPStrafe.X * 2.8f + FMath::Sin(FPClock * 0.9f) * Still * 0.25f);
	// (... and the hand is carried by the swing's own way, not flung down by the turn about the elbow)
	const FVector HandFrom = Fist - FirstPersonPivot;
	FPRoot->SetRelativeLocationAndRotation(FirstPersonPivot + At + (HandFrom - ArmSwing.RotateVector(HandFrom)) * 0.6f, Rot);
	if (FPFlame && FPTorch && Camera)
	{
		// the torch's fire, small and compact on its head (the owner, 2026-12-07: the fire in the hand covered the top right
		// of the view). Its sprites have sizes of their own in the world, which no scale of the component changes, so it
		// is drawn further out along the line from the eye through the torch's head, 1 / FirstPersonFlame.X as far, at the
		// torch's scale: in the same place on the screen, X its size there (it is a first-person primitive: drawn at the
		// view model's lens and depth wherever it is)
		const FVector Head = FPTorch->GetComponentTransform().TransformPosition(FVector(0.f, 0.f, FirstPersonFlame.Y));
		const FVector Eye = Camera->GetComponentLocation();
		FPFlame->SetWorldLocation(Eye + (Head - Eye) / FMath::Clamp(FirstPersonFlame.X, 0.1f, 1.f));
	}
	// his torch's light while it burns (the torch itself not shown: it is in his left hand), from where that hand holds
	// it up, out of view to the left of the eyes (camera space: FirstPersonTorchLightAt); his lantern's from where it
	// hangs at his belt, low at his left hip, out of view (UVLTorch::LanternLightAt)
	if (FPLight && FPFill && Camera && FPLight->IsVisible())
	{
		const FVector Held = bLantern ? GetCapsuleComponent()->GetComponentTransform().TransformPosition(UVLTorch::LanternLightAt())
			: Camera->GetComponentTransform().TransformPosition(FirstPersonTorchLightAt);
		FPLight->SetWorldLocation(Held);
		FPFill->SetWorldLocation(Held);
	}
}

bool AVLKing::SetFirstPersonTune(const FString& Name, const FVector& V)
{
	const FString N = Name.ToLower();
	FVector* Target = N == TEXT("itemup") ? &FirstPersonItemUp : N == TEXT("itemface") ? &FirstPersonItemFace : N == TEXT("swordface") ? &FirstPersonSwordFace
		: N == TEXT("bowface") ? &FirstPersonBowFace : N == TEXT("itemscale") ? &FirstPersonItemScale : N == TEXT("hand") ? &FirstPersonHand
		: N == TEXT("armdir") ? &FirstPersonArmDir : N == TEXT("pivot") ? &FirstPersonPivot : N == TEXT("bob") ? &FirstPersonBob
		: N == TEXT("stride") ? &FirstPersonStride : N == TEXT("sway") ? &FirstPersonSway : N == TEXT("swing") ? &FirstPersonSwing
		: N == TEXT("itemat") ? &FirstPersonItemAt : N == TEXT("bowrest") ? &FirstPersonBowRest : N == TEXT("bowdraw") ? &FirstPersonBowDraw : N == TEXT("bowtilt") ? &FirstPersonBowTilt : N == TEXT("bowlean") ? &FirstPersonBowLean : N == TEXT("bowtremble") ? &FirstPersonBowTremble : N == TEXT("torchlightat") ? &FirstPersonTorchLightAt : N == TEXT("armbox") ? &FirstPersonArmBox : N == TEXT("itemlift") ? &FirstPersonItemLift : N == TEXT("swingtest") ? &FirstPersonSwingTest : N == TEXT("glass") ? &FirstPersonGlass : N == TEXT("flame") ? &FirstPersonFlame : nullptr;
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
	else if (N == TEXT("lens"))
	{
		SetFirstPersonLens(FMath::RoundToInt(V.X), true);      // (0 Wide, 1 Medium: the setting, saved)
		FirstPersonMediumFOV = V.Y > 0.f ? V.Y : V.Y < 0.f ? 0.f : FirstPersonMediumFOV;      // (Y < 0: the hero camera's own again)
	}
	else if (N == TEXT("bowzoom"))
	{
		FirstPersonBowZoom = V.X;
	}
	else if (N == TEXT("bowzoomtime"))
	{
		FirstPersonBowZoomIn = FMath::Max(V.X, 0.f);
		FirstPersonBowZoomHold = FMath::Max(V.Y, 0.f);
		FirstPersonBowZoomOut = FMath::Max(V.Z, 0.f);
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
