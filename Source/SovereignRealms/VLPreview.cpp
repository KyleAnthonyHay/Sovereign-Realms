// The preview viewer: VLPreview.h.

#include "VLPreview.h"
#include "SovereignRealms.h"
#include "VLCameraGround.h"
#include "VLDayNight.h"
#include "VLGameMode.h"
#include "VLGraphics.h"
#include "VLGrid.h"
#include "VLHUD.h"
#include "VLKing.h"
#include "VLMaps.h"
#include "VLPlayerController.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"

namespace
{
	// the times of day T steps through (seconds of UVLDayNight's cycle; the first is midday, the level as built)
	const TCHAR* TimeNames[] = { TEXT("As built"), TEXT("Golden hour"), TEXT("Dusk"), TEXT("Night"), TEXT("Dawn") };
	const float TimeSeconds[] = { 300.f, 548.f, 606.f, 780.f, 12.f };
	constexpr int32 NumTimes = UE_ARRAY_COUNT(TimeSeconds);

	constexpr float MinDist = 150.f, MaxDist = 400000.f;
	constexpr float MinFOV = 10.f, MaxFOV = 120.f;

	float ViewAspect()
	{
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
		{
			const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
			if (Size.X > 0 && Size.Y > 0)
			{
				return float(Size.X) / float(Size.Y);
			}
		}
		return 16.f / 9.f;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdPreview(TEXT("vl.Preview"),
		TEXT("vl.Preview [showcase | orbit | fly | help | time | shot | overlay 0|1 | hold <fwd> <right> <up> <turn> <tilt> <seconds>]: the preview viewer (a level opened with ?Preview=1: New Game > PREVIEWS); no argument: its state"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLPreview* P = UVLPreview::Get(World);
			if (!P || !P->IsActive())
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("preview: off (open a preview: New Game > PREVIEWS, or the level with ?Preview=1)"));
				return;
			}
			const FString W = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (W == TEXT("showcase")) { P->GoShowcase(); }
			else if (W == TEXT("orbit")) { P->SetFly(false); }
			else if (W == TEXT("fly")) { P->SetFly(true); }
			else if (W == TEXT("help")) { P->ToggleHelp(); }
			else if (W == TEXT("time")) { P->NextTime(); }
			else if (W == TEXT("shot")) { P->SetOverlayHidden(true); P->GoShowcase(); }
			else if (W == TEXT("overlay")) { P->SetOverlayHidden(Args.Num() > 1 && FCString::Atoi(*Args[1]) == 0); }
			else if (W == TEXT("hold") && Args.Num() >= 7)
			{
				P->TestHold(FVector(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), FCString::Atof(*Args[3])),
					FVector2D(FCString::Atof(*Args[4]), FCString::Atof(*Args[5])), FCString::Atof(*Args[6]));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("preview: %s"), *P->Describe());
		}));
}

UVLPreview* UVLPreview::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLPreview>() : nullptr;
}

FString UVLPreview::TravelOptions()
{
	return FString::Printf(TEXT("Preview=1?game=%s"), *AVLGameMode::StaticClass()->GetPathName());
}

bool UVLPreview::IsOn(const UObject* WorldContext)
{
	const UVLPreview* P = Get(WorldContext);
	return P && P->bOn;
}

bool UVLPreview::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLPreview::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	bOn = InWorld.URL.HasOption(TEXT("Preview")) && InWorld.GetNetMode() == NM_Standalone;
	if (bOn)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("preview: %s opened as a preview (no match; the free camera)"), *InWorld.GetMapName());
	}
}

const TCHAR* UVLPreview::GetTimeName() const
{
	return TimeNames[FMath::Clamp(TimePreset, 0, NumTimes - 1)];
}

FVector UVLPreview::Eye() const
{
	return Focus - FRotator(Pitch, Yaw, 0.f).Vector() * Dist;
}

FString UVLPreview::Describe() const
{
	const FVector E = Eye();
	return FString::Printf(TEXT("%s, eye (%.1f %.1f %.1f) m, yaw %.1f pitch %.1f, %s %.1f m, FOV %.1f, %s, showcase from %s%s"), bFly ? TEXT("free fly") : TEXT("orbit"),
		E.X / 100.f, E.Y / 100.f, E.Z / 100.f, Yaw, Pitch, bFly ? TEXT("speed") : TEXT("distance"), bFly ? FlySpeed / 100.f : Dist / 100.f, FOV, GetTimeName(), *ShowFrom,
		bSetUp ? TEXT("") : TEXT(" (not set up yet)"));
}

float UVLPreview::DistanceAhead(const FVector& From, const FVector& Dir, float Max) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("PreviewAhead"), true);
	if (Camera)
	{
		Params.AddIgnoredActor(Camera);
	}
	if (const APlayerController* PC = Player.Get(); PC && PC->GetPawn())
	{
		Params.AddIgnoredActor(PC->GetPawn());
	}
	if (GetWorld() && GetWorld()->LineTraceSingleByChannel(Hit, From, From + Dir * Max, ECC_Visibility, Params))
	{
		return Hit.Distance;
	}
	return -1.f;
}

void UVLPreview::FindShowcase()
{
	UWorld* World = GetWorld();
	// the level's own picture camera: a reference scene's RefCam, else the postcard camera, else the first one placed
	ACameraActor* Pick = nullptr;
	for (const TCHAR* Tag : { TEXT("RefCam"), TEXT("Postcard"), TEXT("Showcase") })
	{
		for (TActorIterator<ACameraActor> It(World); It && !Pick; ++It)
		{
			if (*It != Camera && It->ActorHasTag(Tag))
			{
				Pick = *It;
				ShowFrom = Tag;
			}
		}
	}
	for (TActorIterator<ACameraActor> It(World); It && !Pick; ++It)
	{
		if (*It != Camera && !It->HasAnyFlags(RF_Transient) && It->GetLevel() == World->PersistentLevel)
		{
			Pick = *It;
			ShowFrom = TEXT("a camera");
		}
	}
	if (Pick && Pick->GetCameraComponent())
	{
		const UCameraComponent* C = Pick->GetCameraComponent();
		const FRotator R = C->GetComponentRotation();
		ShowYaw = R.Yaw;
		ShowPitch = FMath::Clamp(FRotator::NormalizeAxis(R.Pitch), -89.f, 89.f);
		// the picture's vertical angle kept on this window (the reference scenes' cameras are portrait, a game's view is
		// wide): its horizontal field of view over its own shape, turned into the vertical, and back out over the view's
		const float SrcAspect = C->AspectRatio > 0.1f ? C->AspectRatio : 16.f / 9.f;
		const float HalfV = FMath::Atan(FMath::Tan(FMath::DegreesToRadians(C->FieldOfView * 0.5f)) / SrcAspect);
		// (at most 80 across: a portrait reference's whole height on a wide window would be a fish-eye of 110 and more)
		ShowFOV = FMath::Clamp(FMath::RadiansToDegrees(2.f * FMath::Atan(FMath::Tan(HalfV) * ViewAspect())), MinFOV, 80.f);
		const FVector From = C->GetComponentLocation();
		const FVector Dir = R.Vector();
		const float Ahead = DistanceAhead(From, Dir, 300000.f);
		ShowDist = FMath::Clamp(Ahead > 0.f ? Ahead : 8000.f, MinDist, MaxDist);
		ShowFocus = From + Dir * ShowDist;
		// the camera's own grade (a reference scene's exposure, its colour): ours takes it, without its depth of field
		// (its focus is the showcase's distance, not wherever the free camera goes)
		if (Camera && Camera->GetCameraComponent())
		{
			FPostProcessSettings PP = C->PostProcessSettings;
			PP.bOverride_DepthOfFieldFstop = PP.bOverride_DepthOfFieldFocalDistance = PP.bOverride_DepthOfFieldSensorWidth = false;
			PP.bOverride_DepthOfFieldMinFstop = PP.bOverride_DepthOfFieldBladeCount = PP.bOverride_DepthOfFieldDepthBlurAmount = false;
			PP.bOverride_DepthOfFieldDepthBlurRadius = PP.bOverride_DepthOfFieldFocalRegion = PP.bOverride_DepthOfFieldNearTransitionRegion = false;
			PP.bOverride_DepthOfFieldFarTransitionRegion = PP.bOverride_DepthOfFieldNearBlurSize = PP.bOverride_DepthOfFieldFarBlurSize = false;
			Camera->GetCameraComponent()->PostProcessSettings = PP;
			Camera->GetCameraComponent()->PostProcessBlendWeight = C->PostProcessBlendWeight;
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("preview: showcase from the level's %s camera %s (FOV %.1f over %.2f: %.1f here), the point ahead %.0f m"), *ShowFrom, *Pick->GetName(),
			C->FieldOfView, SrcAspect, ShowFOV, ShowDist / 100.f);
		return;
	}
	// none: a three-quarter view over the level's ground (the path grid's bounds), as the title screen frames a map
	ShowFrom = TEXT("the ground");
	FBox2D Ground(FVector2D(-10000.f, -10000.f), FVector2D(10000.f, 10000.f));
	if (UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->EnsureBuilt())
	{
		Ground = Grid->GetBounds();
	}
	const FVector2D C2 = Ground.GetCenter();
	const float Size = FMath::Max(Ground.GetSize().X, Ground.GetSize().Y);
	FVector Mid(C2.X, C2.Y, 0.f);
	const float Down = DistanceAhead(FVector(C2.X, C2.Y, 200000.f), FVector::DownVector, 400000.f);
	Mid.Z = Down >= 0.f ? 200000.f - Down : 0.f;
	ShowFocus = Mid;
	ShowYaw = 45.f;
	ShowPitch = -35.f;
	ShowDist = FMath::Clamp(Size * 0.9f, 3000.f, MaxDist);
	ShowFOV = 60.f;
	UE_LOG(LogSovereignRealms, Log, TEXT("preview: no camera in the level: the showcase is a view over the ground (%.0f m across)"), Size / 100.f);
}

void UVLPreview::Setup(APlayerController* PC)
{
	UWorld* World = GetWorld();
	bSetUp = true;
	Player = PC;
	// King David put away: not seen, not falling, not in the way of a trace
	if (AVLKing* King = Cast<AVLKing>(PC->GetPawn()))
	{
		King->SetHeroMode(false, 0.f);
		King->SetActorHiddenInGame(true);
		King->SetActorEnableCollision(false);
		if (UCharacterMovementComponent* Move = King->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
			Move->DisableMovement();
		}
	}
	if (UVLCameraGround* Ground = UVLCameraGround::Get(this))
	{
		Ground->SetSight(FVector::ZeroVector, FVector::ZeroVector, 0.f, 0.f);      // (nothing faded out of the view's way)
	}
	FActorSpawnParameters SP;
	SP.ObjectFlags |= RF_Transient;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, SP);
	if (Camera && Camera->GetCameraComponent())
	{
		Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
	}
	FindShowcase();
	// the time of day the table gives the preview (FVLMap::PreviewTime), else the level as it was built: midday; held
	// (no match: the day's clock stands still)
	const int32 Map = VLMaps::Find(World->GetMapName());
	const float Wanted = Map != INDEX_NONE ? VLMaps::Get(Map).PreviewTime : -1.f;
	TimePreset = NumTimes - 1;
	for (int32 k = 0; k < NumTimes && Wanted >= 0.f; ++k)
	{
		TimePreset = FMath::Abs(TimeSeconds[k] - Wanted) < 1.f ? (k + NumTimes - 1) % NumTimes : TimePreset;
	}
	NextTime();
	GoShowcase();
	UE_LOG(LogSovereignRealms, Log, TEXT("preview: ready: %s"), *Describe());
}

void UVLPreview::GoShowcase()
{
	Focus = ShowFocus;
	Yaw = ShowYaw;
	Pitch = ShowPitch;
	Dist = ShowDist;
	FOV = ShowFOV;
	FlySpeed = FMath::Clamp(ShowDist * 0.12f, 300.f, 3000.f);
	Apply();
}

void UVLPreview::SetFly(bool bOnNow)
{
	if (bOnNow == bFly)
	{
		return;
	}
	if (!bOnNow)
	{
		// back to orbit: round what is straight ahead (or the same distance on)
		const FVector E = Eye();
		const FVector Dir = FRotator(Pitch, Yaw, 0.f).Vector();
		const float Ahead = DistanceAhead(E, Dir, 200000.f);
		if (Ahead > 0.f)
		{
			Dist = FMath::Clamp(Ahead, MinDist, MaxDist);
			Focus = E + Dir * Dist;
		}
		Pitch = FMath::Clamp(Pitch, -89.f, 45.f);
		Focus = E + FRotator(Pitch, Yaw, 0.f).Vector() * Dist;
	}
	bFly = bOnNow;
	UE_LOG(LogSovereignRealms, Log, TEXT("preview: %s"), bFly ? TEXT("free fly") : TEXT("orbit"));
}

void UVLPreview::NextTime()
{
	TimePreset = (TimePreset + 1) % NumTimes;
	if (UVLDayNight* DN = UVLDayNight::Get(this))
	{
		DN->SetTime(TimeSeconds[TimePreset]);
	}
}

void UVLPreview::TestHold(const FVector& Move, const FVector2D& Look, float Seconds)
{
	TestMove = Move;
	TestLook = Look;
	TestLeft = FMath::Max(0.f, Seconds);
}

void UVLPreview::SetCaptured(APlayerController* PC, bool bCapture)
{
	// (the hero view's own way of holding the pointer, AVLKing::UpdateCursorMode; it may have been given back meanwhile)
	if (bCapture == bCaptured && (bCapture ? !PC->bShowMouseCursor : PC->bShowMouseCursor))
	{
		return;
	}
	bCaptured = bCapture;
	if (bCapture)
	{
		FInputModeGameOnly Mode;
		Mode.SetConsumeCaptureMouseDown(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = false;
	}
	else
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(UVLGraphics::PointerLock());
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = true;
	}
}

void UVLPreview::Apply()
{
	if (!Camera)
	{
		return;
	}
	Camera->SetActorLocationAndRotation(Eye(), FRotator(Pitch, Yaw, 0.f));
	if (UCameraComponent* C = Camera->GetCameraComponent())
	{
		C->SetFieldOfView(FOV);
	}
}

void UVLPreview::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bOn)
	{
		return;
	}
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController())
	{
		return;
	}
	if (!bSetUp)
	{
		if (!PC->GetPawn() || !PC->GetHUD())
		{
			return;
		}
		Setup(PC);
	}
	if (Camera && PC->GetViewTarget() != Camera)
	{
		PC->SetViewTarget(Camera);      // (the camera is this viewer's; whatever took the view gives it back)
	}
	const AVLHUD* HUD = Cast<AVLHUD>(PC->GetHUD());
	const bool bMenu = HUD && HUD->bMenu;
	SetCaptured(PC, bFly && !bMenu);
	const float Dt = FMath::Min(FApp::GetDeltaTime() > 0.0 ? float(FApp::GetDeltaTime()) : DeltaSeconds, 0.1f);
	if (!bMenu)
	{
		ReadInput(PC, Dt);
	}
	Apply();
}

void UVLPreview::ReadInput(APlayerController* PC, float Dt)
{
	auto Down = [PC](const FKey& K) { return PC->IsInputKeyDown(K); };
	auto Hit = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	auto Axis = [&Down](const FKey& Plus, const FKey& Plus2, const FKey& Minus, const FKey& Minus2)
	{
		return ((Down(Plus) || Down(Plus2)) ? 1.f : 0.f) - ((Down(Minus) || Down(Minus2)) ? 1.f : 0.f);
	};

	// ---- both modes
	if (Hit(EKeys::Tab)) { SetFly(!bFly); }
	if (Hit(EKeys::R)) { GoShowcase(); UE_LOG(LogSovereignRealms, Log, TEXT("preview: the showcase view")); }
	if (Hit(EKeys::T)) { NextTime(); UE_LOG(LogSovereignRealms, Log, TEXT("preview: time of day %s"), GetTimeName()); }
	if (Hit(EKeys::H)) { ToggleHelp(); }
	FOV = FMath::Clamp(FOV + Axis(EKeys::RightBracket, EKeys::RightBracket, EKeys::LeftBracket, EKeys::LeftBracket) * 30.f * Dt, MinFOV, MaxFOV);
	const bool bShift = Down(EKeys::LeftShift) || Down(EKeys::RightShift);
	float MX = 0.f, MY = 0.f;
	PC->GetInputMouseDelta(MX, MY);
	const int32 Wheel = (Hit(EKeys::MouseScrollUp) ? 1 : 0) - (Hit(EKeys::MouseScrollDown) ? 1 : 0);
	FVector2D Pad = FVector2D::ZeroVector;
	float Pinch = 0.f, Twist = 0.f;
	if (AVLPlayerController* VPC = Cast<AVLPlayerController>(PC))
	{
		VPC->TakeGestures(Pad, Pinch, Twist);       // (pointer gestures)
	}
	float F = Axis(EKeys::W, EKeys::Up, EKeys::S, EKeys::Down);
	float Rt = Axis(EKeys::D, EKeys::Right, EKeys::A, EKeys::Left);
	float Lift = 0.f;
	float TurnRate = 0.f, TiltRate = 0.f;
	if (TestLeft > 0.f)
	{
		TestLeft -= Dt;
		F += TestMove.X;
		Rt += TestMove.Y;
		Lift += TestMove.Z;
		TurnRate += TestLook.X;
		TiltRate += TestLook.Y;
	}
	const FRotator Flat(0.f, Yaw, 0.f);
	const FVector Fwd = Flat.Vector();
	const FVector Right = FRotationMatrix(Flat).GetScaledAxis(EAxis::Y);

	if (bFly)
	{
		// ---- free fly: the mouse looks, the keys fly
		const AVLKing* King = Cast<AVLKing>(PC->GetPawn());
		const float Speed = 1.2f * (King ? King->GetLookSpeedSetting() : 0.5f);
		const int32 Invert = King ? King->GetLookInvert() : 0;
		const FVector E = Eye();
		Yaw += ((Invert & 1) ? -MX : MX) * Speed + TurnRate * Dt + Twist;
		Pitch = FMath::Clamp(Pitch + ((Invert & 2) ? -MY : MY) * Speed * 0.8f + TiltRate * Dt, -89.f, 89.f);
		Lift += Axis(EKeys::SpaceBar, EKeys::E, EKeys::LeftControl, EKeys::Q) + (Down(EKeys::RightControl) ? -1.f : 0.f);
		FlySpeed = FMath::Clamp(FlySpeed * FMath::Pow(1.25f, float(Wheel)) * FMath::Pow(1.25f, Pinch * 4.f), 100.f, 50000.f);
		const FRotator View(Pitch, Yaw, 0.f);
		const FVector Move = View.Vector() * F + FRotationMatrix(FRotator(0.f, Yaw, 0.f)).GetScaledAxis(EAxis::Y) * Rt + FVector::UpVector * Lift;
		const FVector NewEye = E + Move.GetClampedToMaxSize(1.f) * FlySpeed * (bShift ? 4.f : 1.f) * Dt;
		Focus = NewEye + View.Vector() * Dist;
		return;
	}

	// ---- orbit: round Focus
	const float Fast = bShift ? 3.f : 1.f;
	FVector Pan = (Fwd * F + Right * Rt).GetClampedToMaxSize(1.f) * Dist * 0.5f * Fast * Dt;
	Pan.Z += (Axis(EKeys::SpaceBar, EKeys::SpaceBar, EKeys::LeftControl, EKeys::RightControl) + Lift) * Dist * 0.5f * Fast * Dt;      // (Space / Ctrl: the point up or down a cliff's face)
	if (Down(EKeys::RightMouseButton) || Down(EKeys::MiddleMouseButton))
	{
		Pan -= (Right * MX + Fwd * MY) * Dist * 0.0016f;        // (the ground follows the pointer)
	}
	Pan -= (Right * Pad.X + Fwd * -Pad.Y) * Dist * 0.0004f;
	Focus += Pan;
	Yaw += Axis(EKeys::E, EKeys::E, EKeys::Q, EKeys::Q) * 70.f * Dt + TurnRate * Dt + Twist;
	Pitch += Axis(EKeys::X, EKeys::X, EKeys::Z, EKeys::Z) * 45.f * Dt + TiltRate * Dt;
	if (Down(EKeys::LeftMouseButton))
	{
		Yaw += MX * 0.5f;
		Pitch += MY * 0.5f;
	}
	Pitch = FMath::Clamp(Pitch, -89.f, 45.f);
	const float Zoom = Axis(EKeys::Hyphen, EKeys::Subtract, EKeys::Equals, EKeys::Add);
	Dist = FMath::Clamp(Dist * FMath::Pow(0.85f, float(Wheel) + Pinch * 4.f) * FMath::Exp(Zoom * 1.5f * Dt), MinDist, MaxDist);
}
