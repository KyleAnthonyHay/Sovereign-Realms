#include "VLCameraGround.h"
#include "VLTroopShip.h"
#include "SovereignRealms.h"
#include "VLGrid.h"
#include "VLForest.h"
#include "VLTrees.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarCamGround(TEXT("vl.Cam.Ground"), 1, TEXT("1: the cameras are kept out of the ground (lifted over the terrain under them). 0: as before, they go where the view puts them"));
	TAutoConsoleVariable<float> CVarCamClearance(TEXT("vl.Cam.Clearance"), 150.f, TEXT("the overview camera stays this many cm over the ground under it (the hero camera: UVLHeroBoom::GroundClearance)"));
	TAutoConsoleVariable<int32> CVarCamOverhang(TEXT("vl.Cam.Overhang"), 1, TEXT("1: a camera may go under terrain that hangs over open air (an arch, an overhang). 0: it stays over the top of the terrain everywhere"));
	TAutoConsoleVariable<int32> CVarCamRise(TEXT("vl.Cam.Rise"), 1, TEXT("1: the Battlefield (shallow) overview goes over the big things between it and the place it looks at (buildings, cliffs, terrain), and no overview's eye is ever inside one. 0: as before"));
	TAutoConsoleVariable<float> CVarCamRiseMargin(TEXT("vl.Cam.RiseMargin"), 150.f, TEXT("cm the line of sight keeps over a big thing at the eye's end (tapering to nothing at the focus), and the eye over a roof"));
	TAutoConsoleVariable<float> CVarCamRiseSlack(TEXT("vl.Cam.RiseSlack"), 150.f, TEXT("cm the ground may stand over the line of sight before the view rises for it (a meadow's swell does not; a cliff does)"));
	TAutoConsoleVariable<float> CVarCamRiseCap(TEXT("vl.Cam.RiseCap"), 22.f, TEXT("degrees: the most the view is steepened to clear something (a tall tower does not throw it to top-down: a partial view instead)"));
	TAutoConsoleVariable<float> CVarCamRiseUp(TEXT("vl.Cam.RiseUp"), 0.18f, TEXT("seconds the rise takes going up (critically damped)"));
	TAutoConsoleVariable<float> CVarCamRiseDown(TEXT("vl.Cam.RiseDown"), 0.9f, TEXT("seconds it takes coming back down"));
	TAutoConsoleVariable<int32> CVarCamFade(TEXT("vl.Cam.Fade"), 1, TEXT("1: trees, bushes, rocks and tall grass between the Battlefield overview's eye and the place it looks at fade (dithered). 0: they do not"));
	TAutoConsoleVariable<float> CVarCamFadeShare(TEXT("vl.Cam.FadeRadius"), 0.14f, TEXT("the faded cone's radius at the focus, as a share of the view's distance (2.5 m at least, 25 m at most)"));
	TAutoConsoleVariable<float> CVarCamFadeMin(TEXT("vl.Cam.FadeMin"), 0.15f, TEXT("what is left of a faded thing (0: nothing, 1: all of it)"));
	TAutoConsoleVariable<int32> CVarCamEdge(TEXT("vl.Cam.Edge"), 1, TEXT("1: near a side of the map where the land runs on (not a shore), the overview steepens to keep its eye over the lands round the map and the focus in sight over the map's own mountains (UVLCameraGround::EdgeRise). 0: as before"));
	TAutoConsoleVariable<float> CVarCamEdgeSlope(TEXT("vl.Cam.EdgeSlope"), 1.f, TEXT("how fast the lands round the map are taken to rise from its side (metres a metre): the eye stays over that"));
	TAutoConsoleVariable<float> CVarCamEdgeHead(TEXT("vl.Cam.EdgeHead"), 2200.f, TEXT("cm over the map's side the eye must be to leave the map (the woods round it seen from well above their canopy)"));
	TAutoConsoleVariable<float> CVarCamEdgeInset(TEXT("vl.Cam.EdgeInset"), 0.2f, TEXT("the overview's focus stops this share of the view's distance short of a land side of the map (40 m at most; 0: it goes to the side)"));
	TAutoConsoleVariable<float> CVarCamEdgeBand(TEXT("vl.Cam.EdgeBand"), 15000.f, TEXT("cm from a land side of the map within which the overview keeps its focus in sight over the map's ground (fading out over as much again)"));
	TAutoConsoleVariable<int32> CVarCamLog(TEXT("vl.Cam.Log"), 0, TEXT("1: log, every half second, a camera that is being held up over the ground"));

	constexpr float NoFloor = -1.e9f;
}

UVLCameraGround* UVLCameraGround::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLCameraGround>() : nullptr;
}

bool UVLCameraGround::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

float UVLCameraGround::OverviewClearance()
{
	return FMath::Clamp(CVarCamClearance.GetValueOnGameThread(), 20.f, 2000.f);
}

bool UVLCameraGround::IsActive()
{
	return CVarCamGround.GetValueOnGameThread() != 0 && Collect();
}

bool UVLCameraGround::Collect()
{
	if (Pieces.Num() > 0)
	{
		return true;
	}
	UWorld* World = GetWorld();
	if (!World || World->GetRealTimeSeconds() < NextCollect)
	{
		return false;
	}
	NextCollect = World->GetRealTimeSeconds() + 1.0;        // (a level with no ground: asked again once a second, not every frame)
	Bounds = FBox(ForceInit);
	FBox Lands(ForceInit);
	// the ground as the path grid knows it (UVLGrid::Build)
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		UStaticMeshComponent* Comp = It->GetStaticMeshComponent();
		const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
		if (Mesh && It->ActorHasTag(TEXT("Backdrop")) && !It->ActorHasTag(TEXT("Water")))
		{
			Lands += Comp->Bounds.GetBox();
		}
		if (!Mesh || It->ActorHasTag(TEXT("Water")) || It->ActorHasTag(TEXT("Backdrop")))
		{
			continue;
		}
		const FString Name = Mesh->GetName();
		if (It->ActorHasTag(TEXT("Ground")) || Name.StartsWith(TEXT("SM_Terrain")) || Name.StartsWith(TEXT("SM_Flat_")))
		{
			FPiece& Piece = Pieces.AddDefaulted_GetRef();
			Piece.Comp = Comp;
			Piece.Box = Comp->Bounds.GetBox();
			Bounds += Piece.Box;
		}
	}
	// (the lands round the map: scenery reaching 50 m and more past the ground on some side, and standing over its lowest)
	bLandsRound = Pieces.Num() > 0 && Lands.IsValid && Lands.Max.Z > Bounds.Min.Z
		&& (Lands.Min.X < Bounds.Min.X - 5000.0 || Lands.Max.X > Bounds.Max.X + 5000.0 || Lands.Min.Y < Bounds.Min.Y - 5000.0 || Lands.Max.Y > Bounds.Max.Y + 5000.0);
	if (Pieces.Num() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("camera ground: lands round the map %s (scenery to X %.0f..%.0f Y %.0f..%.0f m, top %.0f m)"), bLandsRound ? TEXT("yes") : TEXT("no"),
			Lands.IsValid ? Lands.Min.X / 100.0 : 0.0, Lands.IsValid ? Lands.Max.X / 100.0 : 0.0, Lands.IsValid ? Lands.Min.Y / 100.0 : 0.0, Lands.IsValid ? Lands.Max.Y / 100.0 : 0.0, Lands.IsValid ? Lands.Max.Z / 100.0 : 0.0);
		UE_LOG(LogSovereignRealms, Log, TEXT("camera ground: %d piece(s) of terrain, %.0f x %.0f m, heights %.1f to %.1f m; the cameras stay %.0f cm (overview) over it"),
			Pieces.Num(), Bounds.GetSize().X / 100.0, Bounds.GetSize().Y / 100.0, Bounds.Min.Z / 100.0, Bounds.Max.Z / 100.0, OverviewClearance());
	}
	return Pieces.Num() > 0;
}

bool UVLCameraGround::Trace(const FVector2D& At, float FromZ, float ToZ, FHitResult& Out)
{
	static const FName TraceTag(TEXT("VLCameraGround"));
	FCollisionQueryParams Params(TraceTag, true);
	const float Lo = FMath::Min(FromZ, ToZ), Hi = FMath::Max(FromZ, ToZ);
	bool bHit = false;
	float Best = 0.f;
	for (int32 i = Pieces.Num() - 1; i >= 0; --i)
	{
		const FPiece& Piece = Pieces[i];
		if (At.X < Piece.Box.Min.X || At.X > Piece.Box.Max.X || At.Y < Piece.Box.Min.Y || At.Y > Piece.Box.Max.Y || Hi < Piece.Box.Min.Z || Lo > Piece.Box.Max.Z)
		{
			continue;
		}
		UStaticMeshComponent* Comp = Piece.Comp.Get();
		if (!Comp)
		{
			Pieces.RemoveAtSwap(i);         // (gone with its level)
			continue;
		}
		FHitResult Hit;
		if (Comp->LineTraceComponent(Hit, FVector(At.X, At.Y, FromZ), FVector(At.X, At.Y, ToZ), Params) && !Hit.bStartPenetrating)
		{
			const float Along = FMath::Abs(float(Hit.ImpactPoint.Z) - FromZ);
			if (!bHit || Along < Best)
			{
				bHit = true;
				Best = Along;
				Out = Hit;
			}
		}
	}
	return bHit;
}

bool UVLCameraGround::TopAt(const FVector2D& At, float& OutZ)
{
	FHitResult Hit;
	if (!Collect() || !Trace(At, Bounds.Max.Z + 50.f, Bounds.Min.Z - 50.f, Hit))
	{
		return false;
	}
	OutZ = Hit.ImpactPoint.Z;
	return true;
}

bool UVLCameraGround::SurfaceAt(const FVector2D& At, float& OutZ, float* OutTerrain, float* OutWater)
{
	if (!Collect())
	{
		return false;
	}
	float Water = NoFloor;
	if (const UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->IsBuilt())
	{
		Water = FMath::Max(Grid->WaterLevelAt(FVector(At.X, At.Y, 0.f)), NoFloor);
	}
	float Top = 0.f;
	if (!TopAt(At, Top))
	{
		// beyond the terrain's edge (or over a gap in it): the edge's height. Over the sea with no terrain under it (a
		// seabed that is not ground, as on Sundered Isles and Twinhold Isle): the water's. It failed there before, and
		// the overview's focus kept the height of the last land it was over (a cliff top, 20 m up), so close in the
		// view hung over the harbour and a ship lying there was under the bottom of the view.
		const FVector2D In(FMath::Clamp(At.X, Bounds.Min.X + 30.f, Bounds.Max.X - 30.f), FMath::Clamp(At.Y, Bounds.Min.Y + 30.f, Bounds.Max.Y - 30.f));
		if (In.Equals(At, 0.5f) || !TopAt(In, Top))
		{
			if (Water <= NoFloor)
			{
				return false;
			}
			Top = Water;
		}
	}
	if (OutTerrain)
	{
		*OutTerrain = Top;
	}
	if (OutWater)
	{
		*OutWater = Water;
	}
	OutZ = FMath::Max(Top, Water);
	return true;
}

bool UVLCameraGround::FloorAt(const FVector& Eye, float Clearance, float& OutZ)
{
	const FVector2D At(Eye);
	float Floor = 0.f, Top = 0.f, Water = NoFloor;
	if (!SurfaceAt(At, Floor, &Top, &Water))
	{
		return false;
	}
	if (Eye.Z < Top - 100.f && CVarCamOverhang.GetValueOnGameThread() != 0)
	{
		// Lower than the top of the terrain here: in the ground, or in open air under ground that hangs over it (an
		// arch, an overhang, a cave)? The terrain's surfaces are counted from its top down (a trace meets them from
		// either side). None between the top and the eye: the eye is in the ground itself, and the floor stays the
		// top. One: that is the underside of what hangs over, and the next one down is the floor of the place (the eye
		// may be over it or have sunk into it). A place too low for the camera is no place.
		FHitResult Under, Low;
		if (Trace(At, Top - 2.f, float(Eye.Z), Under)
			&& Trace(At, float(Under.ImpactPoint.Z) - 2.f, Bounds.Min.Z - 50.f, Low)
			&& Under.ImpactPoint.Z - Low.ImpactPoint.Z >= Clearance + 80.f)
		{
			Floor = FMath::Max(float(Low.ImpactPoint.Z), Water);
		}
	}
	OutZ = Floor;
	return true;
}

float UVLCameraGround::KeepAbove(FVector& Eye, FVLCameraFloor& State, float DeltaSeconds, bool bSnap, float Clearance, const TCHAR* Who)
{
	if (!IsActive())
	{
		State.bValid = false;
		return 0.f;
	}
	// higher than everything on the map: nothing to ask
	if (Eye.Z > Bounds.Max.Z + Clearance + 20.f)
	{
		State.bValid = false;
		return 0.f;
	}
	float Here = NoFloor;
	if (!FloorAt(Eye, Clearance, Here))
	{
		State.bValid = false;
		return 0.f;
	}
	const bool bFresh = bSnap || !State.bValid;
	float Target = Here;
	if (!bFresh && DeltaSeconds > 1.e-4f)
	{
		// where the eye is going: a hillside is climbed before it is met
		FVector2D Way = FVector2D(Eye - State.LastEye) / DeltaSeconds * LookAheadSeconds;
		const float Len = Way.Size();
		if (Len > 25.f)
		{
			Way *= FMath::Min(Len, LookAheadMax) / Len;
			float Ahead = NoFloor;
			if (FloorAt(FVector(Eye.X + Way.X, Eye.Y + Way.Y, Eye.Z), Clearance, Ahead))
			{
				Target = FMath::Max(Target, Ahead);
			}
		}
	}
	State.Soft = bFresh ? Target : FMath::FInterpTo(State.Soft, Target, DeltaSeconds, Target > State.Soft ? RiseRate : FallRate);
	// (never so far behind the ground itself that the eye would be within the hard clearance of it)
	State.Soft = FMath::Max(State.Soft, Here - Clearance * (1.f - FMath::Clamp(HardShare, 0.f, 1.f)));
	State.LastEye = Eye;
	State.bValid = true;
	const float Lift = State.Soft + Clearance - float(Eye.Z);
	if (Lift <= 0.f)
	{
		return 0.f;
	}
	Eye.Z += Lift;
	if (CVarCamLog.GetValueOnGameThread() != 0)
	{
		if (const UWorld* World = GetWorld(); World && World->GetRealTimeSeconds() >= NextLog)
		{
			NextLog = World->GetRealTimeSeconds() + 0.5;
			UE_LOG(LogSovereignRealms, Log, TEXT("camera ground: the %s camera at %.0f %.0f lifted %.0f cm to %.0f (the ground there %.0f, smoothed %.0f)"),
				Who, Eye.X, Eye.Y, Lift, Eye.Z, Here, State.Soft);
		}
	}
	return Lift;
}

void UVLHeroBoom::UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime)
{
	Super::UpdateDesiredArmLocation(bDoTrace, bDoLocationLag, bDoRotationLag, DeltaTime);
	UVLCameraGround* Ground = UVLCameraGround::Get(this);
	// (only while the view is this unit's own: behind the overview the arm goes on following him, unasked)
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Ground || !PC || PC->GetViewTarget() != Pawn || bEyeView)
	{
		Floor.bValid = false;
		return;
	}
	// (2026-12-02) out of the ships' masts, castles and hulls (their camera boxes: VLTroopShipDeckFrame.cpp)
	{
		const FTransform Arm = FTransform(RelativeSocketRotation, RelativeSocketLocation) * GetComponentTransform();
		FVector ArmEye = Arm.GetLocation();
		const FVector Pivot = ArmEye + Arm.GetRotation().GetForwardVector() * TargetArmLength;
		if (AVLTroopShip::KeepCameraOut(this, Pivot, ArmEye, ShipArm, ShipLift, ShipSwing, DeltaTime))
		{
			const FQuat Look = (ShipLift > 0.01f || FMath::Abs(ShipSwing) > 0.01f) ? (Pivot - ArmEye).ToOrientationQuat() : Arm.GetRotation();
			const FTransform Rel = FTransform(Look, ArmEye).GetRelativeTransform(GetComponentTransform());
			RelativeSocketLocation = Rel.GetLocation();
			RelativeSocketRotation = Rel.GetRotation();
			UpdateChildTransforms();
		}
	}
	const FTransform Socket = FTransform(RelativeSocketRotation, RelativeSocketLocation) * GetComponentTransform();
	FVector Eye = Socket.GetLocation();
	const float Lift = Ground->KeepAbove(Eye, Floor, DeltaTime, false, GroundClearance, TEXT("hero"));
	if (Lift <= 0.f)
	{
		return;
	}
	// lifted: it looks at what the arm looked at (the unit stays where it was in the picture)
	const FVector Aim = Socket.GetLocation() + Socket.GetRotation().GetForwardVector() * FMath::Max(TargetArmLength, 100.f);
	const FTransform Rel = FTransform((Aim - Eye).ToOrientationQuat(), Eye).GetRelativeTransform(GetComponentTransform());
	RelativeSocketLocation = Rel.GetLocation();
	RelativeSocketRotation = Rel.GetRotation();
	UpdateChildTransforms();
}

// ------------------------------------------------------------------------------------------------ what stands in the way

float UVLCameraGround::RoofClearance()
{
	return FMath::Clamp(CVarCamRiseMargin.GetValueOnGameThread() * 0.5f, 20.f, 500.f);
}

float UVLCameraGround::RiseUpTime()
{
	return FMath::Clamp(CVarCamRiseUp.GetValueOnGameThread(), 0.02f, 5.f);
}

float UVLCameraGround::RiseDownTime()
{
	return FMath::Clamp(CVarCamRiseDown.GetValueOnGameThread(), 0.02f, 10.f);
}

bool UVLCameraGround::IsBig(const FHitResult& Hit, bool* bOutGround)
{
	const UPrimitiveComponent* Comp = Hit.GetComponent();
	const AActor* Actor = Hit.GetActor();
	if (bOutGround)
	{
		*bOutGround = false;
	}
	if (!Comp || !Actor)
	{
		return true;
	}
	if (const uint8* Known = BigKnown.Find(Comp->GetUniqueID()))
	{
		if (bOutGround)
		{
			*bOutGround = *Known == 2;
		}
		return *Known != 0;
	}
	bool bBig = true, bIsGround = false;
	if (Actor->IsA<APawn>() || Actor->IsA<AVLForest>() || Actor->IsA<AVLTree>() || UVLGrid::IsUnseen(Actor))
	{
		bBig = false;
	}
	else if (const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Comp))
	{
		const FString Name = Mesh->GetStaticMesh() ? Mesh->GetStaticMesh()->GetName() : FString();
		const bool bGround = Actor->ActorHasTag(TEXT("Ground")) || Name.StartsWith(TEXT("SM_Terrain")) || Name.StartsWith(TEXT("SM_Flat_"));
		bIsGround = bGround;
		if (!bGround)
		{
			// (what fades instead, and the plants; then by its size: a lantern post, a fence, a barrel are not gone over)
			static const TCHAR* Small[] = { TEXT("SM_Tree"), TEXT("SM_Bush"), TEXT("SM_Rock"), TEXT("SM_TallGrass"), TEXT("SM_Grass"), TEXT("SM_Flowers"), TEXT("SM_LilyPad") };
			for (const TCHAR* Prefix : Small)
			{
				bBig = bBig && !Name.StartsWith(Prefix);
			}
			const FVector Size = Comp->Bounds.GetBox().GetSize();
			bBig = bBig && Size.Z >= 300.0 && FMath::Max(Size.X, Size.Y) >= 250.0;
		}
	}
	BigKnown.Add(Comp->GetUniqueID(), uint8(bIsGround ? 2 : bBig ? 1 : 0));
	if (bOutGround)
	{
		*bOutGround = bIsGround;
	}
	return bBig;
}

bool UVLCameraGround::BigTopAt(const FVector2D& At, float FromZ, float& OutZ, bool* bOutGround)
{
	UWorld* World = GetWorld();
	if (!World || !Collect())
	{
		return false;
	}
	static const FName TraceTag(TEXT("VLCameraSight"));
	FCollisionQueryParams Params(TraceTag, false);
	const FVector From(At.X, At.Y, FromZ), To(At.X, At.Y, Bounds.Min.Z - 50.0);
	for (int32 Try = 0; Try < 6; ++Try)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params))
		{
			return false;
		}
		if (IsBig(Hit, bOutGround))
		{
			OutZ = float(Hit.ImpactPoint.Z);
			return !Hit.bStartPenetrating;
		}
		if (Hit.GetComponent() && !Hit.GetActor()->IsA<APawn>())
		{
			Params.AddIgnoredComponent(Hit.GetComponent());
		}
		else if (Hit.GetActor())
		{
			Params.AddIgnoredActor(Hit.GetActor());
		}
	}
	return false;
}

float UVLCameraGround::SightRise(const FVector& Focus, float Yaw, float BasePitch, float Dist)
{
	if (CVarCamRise.GetValueOnGameThread() == 0 || !IsActive())
	{
		return BasePitch;
	}
	const UVLGrid* Grid = UVLGrid::Get(this);
	const uint32 Rev = Grid ? Grid->GetRevision() : 0;
	if (SightCache.bValid && SightCache.GridRev == Rev && SightCache.Focus.Equals(Focus, 2.0)
		&& FMath::Abs(SightCache.Yaw - Yaw) < 0.05f && FMath::Abs(SightCache.BasePitch - BasePitch) < 0.05f && FMath::Abs(SightCache.Dist - Dist) < 2.f)
	{
		return SightCache.Result;
	}
	const float Cap = FMath::Clamp(CVarCamRiseCap.GetValueOnGameThread(), 0.f, 80.f);
	const float Margin = FMath::Max(CVarCamRiseMargin.GetValueOnGameThread(), 0.f);
	const float P0 = FMath::DegreesToRadians(BasePitch);
	const float Flat = FMath::Max(Dist * FMath::Cos(P0), 100.f);
	const FVector2D Back(-FMath::Cos(FMath::DegreesToRadians(Yaw)), -FMath::Sin(FMath::DegreesToRadians(Yaw)));      // from the focus towards the eye
	const FVector2D Side(-Back.Y, Back.X);
	// (from over everything the steepest view could have its eye at)
	const float FromZ = FMath::Max(float(Focus.Z) + Dist * FMath::Sin(FMath::DegreesToRadians(FMath::Min(BasePitch + Cap, 89.f))), float(Bounds.Max.Z)) + 3000.f;
	float Need = FMath::Tan(P0);
	const float Skip = FMath::Max(350.f, 0.08f * Flat);     // (what stands on the place looked at is what is looked at)
	const float GroundSlack = FMath::Max(CVarCamRiseSlack.GetValueOnGameThread(), 0.f);
	constexpr int32 Steps = 14;
	for (int32 i = 1; i <= Steps; ++i)
	{
		const float S = FMath::Pow(float(i) / float(Steps), 1.5f);
		const float D = Flat * S;
		float Top = 0.f;
		bool bGround = false;
		if (D >= Skip && BigTopAt(FVector2D(Focus) + Back * D, FromZ, Top, &bGround))
		{
			// (the ground itself counts only where it stands well over the line: a cliff, a bank, a hillside. The swell of
			// a meadow hid a little of the view before and still does: in open country the angle is exactly as it was)
			Need = FMath::Max(Need, bGround ? (Top - GroundSlack - float(Focus.Z)) / D : (Top + Margin * S - float(Focus.Z)) / D);
		}
	}
	// round the eye itself (a wall beside it is as much in the picture as one under it)
	for (int32 k = 0; k < 4; ++k)
	{
		const FVector2D At = FVector2D(Focus) + Back * (Flat + (k == 0 ? 150.f : k == 1 ? -150.f : 0.f)) + Side * (k == 2 ? 150.f : k == 3 ? -150.f : 0.f);
		float Top = 0.f;
		bool bGround = false;
		if (BigTopAt(At, FromZ, Top, &bGround) && !bGround)        // (the ground under the eye: KeepAbove's, as before)
		{
			Need = FMath::Max(Need, (Top + Margin - float(Focus.Z)) / Flat);
		}
	}
	const float Out = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan(Need)), BasePitch, BasePitch + Cap);
	SightCache = { true, Focus, Yaw, BasePitch, Dist, Rev, Out };
	return Out;
}

bool UVLCameraGround::KeepFocusIn(FVector& Focus, float Dist)
{
	const UVLGrid* Grid = UVLGrid::Get(this);
	const float Inset = FMath::Min(FMath::Max(CVarCamEdgeInset.GetValueOnGameThread(), 0.f) * Dist, 4000.f);
	if (CVarCamEdge.GetValueOnGameThread() == 0 || Inset <= 0.f || !IsActive() || !bLandsRound || !Grid || !Grid->IsBuilt())
	{
		return false;
	}
	const FBox2D Map = Grid->GetBounds();
	const FVector2D At(Focus);
	// (each side by its own land where the focus stands along it: nothing at a shore, and no jump at a river's mouth)
	const double MinY = Map.Min.Y + Inset * Grid->LandAtSide(0, At), MaxY = Map.Max.Y - Inset * Grid->LandAtSide(1, At);
	const double MinX = Map.Min.X + Inset * Grid->LandAtSide(2, At), MaxX = Map.Max.X - Inset * Grid->LandAtSide(3, At);
	const FVector Was = Focus;
	if (MinX < MaxX)
	{
		Focus.X = FMath::Clamp(Focus.X, MinX, MaxX);
	}
	if (MinY < MaxY)
	{
		Focus.Y = FMath::Clamp(Focus.Y, MinY, MaxY);
	}
	return !Focus.Equals(Was, 0.01);
}

float UVLCameraGround::EdgeRise(const FVector& Focus, float Yaw, float BasePitch, float Dist)
{
	const UVLGrid* Grid = UVLGrid::Get(this);
	if (CVarCamEdge.GetValueOnGameThread() == 0 || !IsActive() || !bLandsRound || !Grid || !Grid->IsBuilt())
	{
		return BasePitch;
	}
	constexpr float Steepest = 78.f;
	if (BasePitch >= Steepest)
	{
		return BasePitch;
	}
	const uint32 Rev = Grid->GetRevision();
	if (EdgeCache.bValid && EdgeCache.GridRev == Rev && EdgeCache.Focus.Equals(Focus, 2.0)
		&& FMath::Abs(EdgeCache.Yaw - Yaw) < 0.05f && FMath::Abs(EdgeCache.BasePitch - BasePitch) < 0.05f && FMath::Abs(EdgeCache.Dist - Dist) < 2.f)
	{
		return EdgeCache.Result;
	}
	const float P0 = FMath::DegreesToRadians(BasePitch);
	const float Flat = FMath::Max(Dist * FMath::Cos(P0), 100.f);
	const FVector2D Back(-FMath::Cos(FMath::DegreesToRadians(Yaw)), -FMath::Sin(FMath::DegreesToRadians(Yaw)));      // from the focus towards the eye
	const float Band = FMath::Max(CVarCamEdgeBand.GetValueOnGameThread(), 100.f);
	const FBox2D Map = Grid->GetBounds();
	FVector2D OnEdge = FVector2D::ZeroVector;
	const float Share = Grid->LandEdgeNear(FVector2D(Focus) + Back * Flat, Band, Band * 2.f, &OnEdge);
	if (Share <= 0.001f)
	{
		return BasePitch;
	}
	float Need = P0;
	// 1. the eye over the lands beyond the map's side. What it must be over, from the side's own height: nothing 40 m
	// inside the side, rising to the canopy's 12 m at the side (so the view is already tilting when the eye gets
	// there: no kick), to Head 15 m out, and Slope beyond
	{
		constexpr float Lead = 4000.f, Canopy = 1200.f, Reach = 1500.f;
		const float Head = FMath::Max(CVarCamEdgeHead.GetValueOnGameThread(), 0.f), Slope = FMath::Max(CVarCamEdgeSlope.GetValueOnGameThread(), 0.f);
		float EdgeZ = float(Focus.Z), Surface = 0.f;
		SurfaceAt(OnEdge, Surface, &EdgeZ);
		auto Clear = [&](float P)
		{
			const FVector2D Eye = FVector2D(Focus) + Back * (Dist * FMath::Cos(P));
			// (each side by how far out of it the eye is, and by the land it has there: a shore asks for nothing)
			const double Outs[4] = { Map.Min.Y - Eye.Y, Eye.Y - Map.Max.Y, Map.Min.X - Eye.X, Eye.X - Map.Max.X };
			float Over = 0.f;
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const float Out = float(Outs[Side]);
				if (Out > -Lead)
				{
					Over = FMath::Max(Over, Grid->LandAtSide(Side, Eye) * (Out <= 0.f ? Canopy * (1.f + Out / Lead)
						: Out <= Reach ? Canopy + (FMath::Max(Head, Canopy) - Canopy) * Out / Reach + Slope * Out : FMath::Max(Head, Canopy) + Slope * Out));
				}
			}
			return Over <= 0.f || float(Focus.Z) + Dist * FMath::Sin(P) >= EdgeZ + Over;
		};
		if (!Clear(P0))
		{
			float Lo = P0, Hi = FMath::DegreesToRadians(Steepest);
			for (int32 i = 0; i < 16 && Clear(Hi); ++i)
			{
				const float Mid = 0.5f * (Lo + Hi);
				(Clear(Mid) ? Hi : Lo) = Mid;
			}
			Need = Hi;
		}
	}
	// 2. the focus in sight over the map's own ground between (a mountain the map ends in)
	{
		const float Skip = FMath::Max(350.f, 0.08f * Flat);
		const float Slack = FMath::Max(CVarCamRiseSlack.GetValueOnGameThread(), 0.f);
		float Tan = FMath::Tan(P0);
		constexpr int32 Steps = 12;
		for (int32 i = 1; i <= Steps; ++i)
		{
			const float D = Flat * FMath::Pow(float(i) / float(Steps), 1.5f);
			float Top = 0.f;
			if (D >= Skip && TopAt(FVector2D(Focus) + Back * D, Top))
			{
				Tan = FMath::Max(Tan, (Top - Slack - float(Focus.Z)) / D);
			}
		}
		Need = FMath::Max(Need, FMath::Lerp(P0, FMath::Atan(Tan), Share));      // (this one within the band only)
	}
	const float Out = FMath::Clamp(FMath::RadiansToDegrees(Need), BasePitch, Steepest);
	EdgeCache = { true, Focus, Yaw, BasePitch, Dist, Rev, Out };
	if (CVarCamLog.GetValueOnGameThread() != 0 && Out > BasePitch + 0.5f)
	{
		if (const UWorld* World = GetWorld(); World && World->GetRealTimeSeconds() >= NextLog)
		{
			NextLog = World->GetRealTimeSeconds() + 0.5;
			UE_LOG(LogSovereignRealms, Log, TEXT("camera ground: the overview at %.0f %.0f steepened from %.1f to %.1f degrees at the map's edge (land share %.2f)"), Focus.X, Focus.Y, BasePitch, Out, Share);
		}
	}
	return Out;
}

bool UVLCameraGround::RoofAt(const FVector& Eye, float& OutZ)
{
	// (an eye over everything a map can hold has nothing to ask: its terrain's top and the tallest thing built on it)
	if (CVarCamRise.GetValueOnGameThread() == 0 || !IsActive() || Eye.Z > Bounds.Max.Z + 3000.0)
	{
		return false;
	}
	const UVLGrid* Grid = UVLGrid::Get(this);
	const uint32 Rev = Grid ? Grid->GetRevision() : 0;
	if (RoofCache.bValid && RoofCache.GridRev == Rev && RoofCache.Eye.Equals(Eye, 2.0))
	{
		if (RoofCache.bHit) { OutZ = RoofCache.Z; }
		return RoofCache.bHit;
	}
	bool bAny = false;
	const float FromZ = float(Bounds.Max.Z) + 4000.f;
	for (int32 k = 0; k < 5; ++k)
	{
		const FVector2D At(Eye.X + (k == 1 ? 120.0 : k == 2 ? -120.0 : 0.0), Eye.Y + (k == 3 ? 120.0 : k == 4 ? -120.0 : 0.0));
		float Top = 0.f;
		if (BigTopAt(At, FromZ, Top) && (!bAny || Top > OutZ))
		{
			OutZ = Top;
			bAny = true;
		}
	}
	RoofCache = { true, Eye, Rev, bAny, bAny ? OutZ : 0.f };
	return bAny;
}

void UVLCameraGround::SetSight(const FVector& Eye, const FVector& Focus, float Dist, float On)
{
	UWorld* World = GetWorld();
	if (!bSightLooked)
	{
		bSightLooked = true;
		SightParams = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/FX/camera/MPC_Sight.MPC_Sight"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	UMaterialParameterCollectionInstance* I = World && SightParams ? World->GetParameterCollectionInstance(SightParams) : nullptr;
	if (!I)
	{
		return;
	}
	On = CVarCamFade.GetValueOnGameThread() != 0 ? FMath::Clamp(On, 0.f, 1.f) : 0.f;
	if (On <= 0.f && SightOnNow == 0.f)
	{
		return;         // (off, and said so already)
	}
	SightOnNow = On;
	I->SetScalarParameterValue(TEXT("SightOn"), On);
	if (On > 0.f)
	{
		I->SetVectorParameterValue(TEXT("SightEye"), FLinearColor(float(Eye.X), float(Eye.Y), float(Eye.Z), 0.f));
		I->SetVectorParameterValue(TEXT("SightFocus"), FLinearColor(float(Focus.X), float(Focus.Y), float(Focus.Z), 0.f));
		I->SetScalarParameterValue(TEXT("SightRadius"), FMath::Clamp(CVarCamFadeShare.GetValueOnGameThread() * Dist, 250.f, 2500.f));
		I->SetScalarParameterValue(TEXT("SightMin"), FMath::Clamp(CVarCamFadeMin.GetValueOnGameThread(), 0.f, 1.f));
	}
}
