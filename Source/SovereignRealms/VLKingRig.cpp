// The unit rig's pose buffer and its late write to the components (optimisation pass A1-A4, A6): see VLKing.h,
// "the rig's pose". AVLKing::Animate / PoseFigure (VLKing.cpp) and the components that pose parts of a figure
// (UVLArcherCombat, UVLSpy) write joint transforms here; nothing moves until RigLateUpdate.
#include "VLKing.h"
#include "SovereignRealms.h"
#include "VLCharacterData.h"
#include "VLHUD.h"
#include "VLTroopShip.h"
#include "VLFarmer.h"
#include "VLFootDust.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "VLCameraGround.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "Async/ParallelFor.h"
#include "Misc/App.h"
#include "SceneView.h"
#include "UnrealClient.h"

namespace
{
	TAutoConsoleVariable<int32> CVarRigBatch(TEXT("vl.Opt.RigBatch"), 1,
		TEXT("1: unit figures are posed in a buffer and written to their components once a frame. 0: the old way, every joint write moves the components at once (for comparing)"));
	TAutoConsoleVariable<int32> CVarRigLOD(TEXT("vl.Opt.RigLOD"), 1,
		TEXT("1: units out of view are not posed, far ones at a lower rate, and a part that moved less than vl.Opt.RigPixelError is not sent to the renderer. 0: every unit, every frame"));
	TAutoConsoleVariable<float> CVarRigPixelError(TEXT("vl.Opt.RigPixelError"), 0.25f,
		TEXT("a unit's part is given to the renderer again once it has moved this many pixels (the player's unit and the King: always)"));
	TAutoConsoleVariable<float> CVarRigFarDist(TEXT("vl.Opt.RigFarDist"), 7500.f,
		TEXT("cm from the camera beyond which units are posed 30 times a second (20 beyond twice that, the cape holding its shape); where the HUD's pips begin"));
	TAutoConsoleVariable<float> CVarRigCullMargin(TEXT("vl.Opt.RigCullMargin"), 900.f,
		TEXT("cm: a unit this far outside the view is still posed (its shadow may reach in)"));
	TAutoConsoleVariable<int32> CVarUnitDepth(TEXT("vl.Opt.UnitDepth"), 1,
		TEXT("1: units write custom depth (the silhouette) only in a match and within vl.Opt.UnitDepthFar of the camera. 0: always"));
	TAutoConsoleVariable<float> CVarUnitDepthFar(TEXT("vl.Opt.UnitDepthFar"), 40000.f, TEXT("cm from the camera beyond which a unit writes no custom depth (back on at 0.9 of it)"));
	TAutoConsoleVariable<int32> CVarUnitGI(TEXT("vl.Opt.UnitGI"), 0, TEXT("1: unit parts are in Lumen's scene and the indirect lighting cache, as before"));
	TAutoConsoleVariable<int32> CVarRigParallel(TEXT("vl.Opt.RigParallel"), 1,
		TEXT("1: the late pass works out the units' part transforms on the worker threads, side by side (the same result). 0: one unit after the other, on the game thread"));
	TAutoConsoleVariable<float> CVarMoveLodHz(TEXT("vl.Opt.MoveLodHz"), 30.f,
		TEXT("a troop walking on firm ground that the late pass poses as far off (beyond vl.Opt.RigFarDist) or does not pose at all (out of view) moves this many times a second (0: every frame). Never the unit played, a hero, a farmer, a unit aboard a ship or on a moving deck, nor one in the air"));
	TAutoConsoleVariable<int32> CVarRigCarried(TEXT("vl.Opt.RigCarried"), 1,
		TEXT("1: a unit carried by what it stands on (aboard a ship, on a moving deck) has its figure written every frame its capsule is carried, never held as a far one (the troops aboard a sailing ship no longer hop after it). 0: as before, for comparing"));
	TAutoConsoleVariable<int32> CVarRigStats(TEXT("vl.RigStats"), 0, TEXT("1: log every 2 s how many units were posed and written, and how many parts were given to the renderer, per frame"));

	TArray<AVLKing*> GRigUnits;
	FDelegateHandle GRigLateHandle;
	int32 GRigSerial = 0;

	// (vl.RigStats) since the last line
	int32 GStatFrames = 0, GStatUnits = 0, GStatPosed = 0, GStatFlushed = 0, GStatSent = 0, GStatMoveLod = 0, GStatMoveTicks = 0;
	double GStatLast = 0.0;
	bool GStatOn = false;
	uint64 GStatPoseCycles = 0, GStatFlushCycles = 0, GStatLateCycles = 0;

	/** (vl.RigStats) the time spent in a scope, added up. */
	struct FRigTimer
	{
		uint64& Sum;
		const uint64 Start;
		explicit FRigTimer(uint64& InSum) : Sum(InSum), Start(GStatOn ? FPlatformTime::Cycles64() : 0) {}
		~FRigTimer()
		{
			if (Start)
			{
				Sum += FPlatformTime::Cycles64() - Start;
			}
		}
	};

	/** True if a part at B has moved more than the tolerance (squared, cm) from A: its place, and its turn at Reach. */
	bool RigMoved(const FTransform& A, const FTransform& B, double Reach, double TolSq)
	{
		const double D2 = FVector::DistSquared(A.GetLocation(), B.GetLocation());
		const double Dot = A.GetRotation() | B.GetRotation();
		const double Ang2 = 4.0 * FMath::Max(0.0, 1.0 - Dot * Dot);          // the angle between them, squared (small angles)
		const double S2 = (A.GetScale3D() - B.GetScale3D()).SizeSquared();
		return 2.0 * (D2 + (Ang2 + S2) * Reach * Reach) > TolSq;             // ((d + r a)^2 <= 2 (d^2 + r^2 a^2))
	}
}

bool VLRigLodOn()
{
	return CVarRigLOD.GetValueOnGameThread() != 0;
}

bool VLUnitGI()
{
	return CVarUnitGI.GetValueOnGameThread() != 0;
}

/** This frame's view, for every unit. */
struct FVLRigView
{
	bool bBatch = true;
	bool bLod = true;
	bool bValid = false;        // there is a camera
	FConvexVolume Frustum;
	FVector Eye = FVector::ZeroVector;
	double CmPerPx = 0.0;       // at 1 cm from the eye
	double PixelError = 0.25;
	double FarDist = 7500.0;
	double Margin = 900.0;
	float RealDt = 0.016f;
	float Dt = 0.016f;
	bool bDepthGate = true;
	bool bUnitGI = false;
	bool bTitle = false;
	double DepthFar = 40000.0;
};

// ------------------------------------------------------------------------------------------------ the buffer

int32 AVLKing::RigFind(FName Name) const
{
	const int32* Found = RigIndex.Find(Name);
	return Found ? *Found : INDEX_NONE;
}

const FTransform& AVLKing::RigLocal(int32 Node, uint64& OutStamp) const
{
	if (!RigNodes.IsValidIndex(Node))
	{
		OutStamp = FigureStamp;
		return FigureLocal;
	}
	const FRigNode& N = RigNodes[Node];
	uint64 Above = 0;
	const FTransform& P = RigLocal(N.Parent, Above);
	if (N.LocalStamp <= N.RelStamp || N.LocalStamp <= Above)
	{
		N.Local = FTransform(N.RelRot, N.RelLoc, N.RelScale) * P;
		N.LocalStamp = ++RigClock;
	}
	OutStamp = N.LocalStamp;
	return N.Local;
}

FTransform AVLKing::RigWorld(int32 Node) const
{
	if (bRigLegacy)
	{
		return RigNodes.IsValidIndex(Node) ? RigNodes[Node].Joint->GetComponentTransform() : Figure->GetComponentTransform();
	}
	uint64 Stamp = 0;
	return RigLocal(Node, Stamp) * GetCapsuleComponent()->GetComponentTransform();
}

FQuat AVLKing::RigRelRot(int32 Node) const
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return FQuat::Identity;
	}
	return bRigLegacy ? RigNodes[Node].Joint->GetRelativeRotation().Quaternion() : RigNodes[Node].RelRot;
}

FRotator AVLKing::RigRelRotator(int32 Node) const
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return FRotator::ZeroRotator;
	}
	return bRigLegacy ? RigNodes[Node].Joint->GetRelativeRotation() : RigNodes[Node].RelRot.Rotator();
}

FVector AVLKing::RigRelLoc(int32 Node) const
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return FVector::ZeroVector;
	}
	return bRigLegacy ? RigNodes[Node].Joint->GetRelativeLocation() : RigNodes[Node].RelLoc;
}

FVector AVLKing::RigRelScale(int32 Node) const
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return FVector::OneVector;
	}
	return bRigLegacy ? RigNodes[Node].Joint->GetRelativeScale3D() : RigNodes[Node].RelScale;
}

void AVLKing::RigSetRelRot(int32 Node, const FQuat& Q)
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return;
	}
	FRigNode& N = RigNodes[Node];
	if (bRigLegacy)
	{
		N.Joint->SetRelativeRotation(Q);
		return;
	}
	N.RelRot = Q;
	N.RelStamp = ++RigClock;
	bRigDirty = true;
}

void AVLKing::RigSetRelScale(int32 Node, const FVector& Scale)
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return;
	}
	FRigNode& N = RigNodes[Node];
	if (bRigLegacy)
	{
		N.Joint->SetRelativeScale3D(Scale);
		return;
	}
	N.RelScale = Scale;
	N.RelStamp = ++RigClock;
	bRigDirty = true;
}

void AVLKing::RigSetWorldRot(int32 Node, const FQuat& Q)
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return;
	}
	FRigNode& N = RigNodes[Node];
	if (bRigLegacy)
	{
		N.Joint->SetWorldRotation(Q);
		return;
	}
	// (as USceneComponent::SetWorldRotation: the parent's turn taken out)
	uint64 Stamp = 0;
	const FQuat Above = GetCapsuleComponent()->GetComponentQuat() * RigLocal(N.Parent, Stamp).GetRotation();
	N.RelRot = Above.Inverse() * Q;
	N.RelStamp = ++RigClock;
	bRigDirty = true;
}

void AVLKing::RigSetWorldLocRot(int32 Node, const FVector& Location, const FQuat& Q)
{
	if (!RigNodes.IsValidIndex(Node))
	{
		return;
	}
	FRigNode& N = RigNodes[Node];
	if (bRigLegacy)
	{
		N.Joint->SetWorldLocationAndRotation(Location, Q);
		return;
	}
	const FTransform Above = RigWorld(N.Parent);
	N.RelLoc = Above.InverseTransformPosition(Location);
	N.RelRot = Above.GetRotation().Inverse() * Q;
	N.RelStamp = ++RigClock;
	bRigDirty = true;
}

void AVLKing::RigSetFigure(const FVector& Location, const FQuat& Q)
{
	FigureLocal = FTransform(Q, Location);
	FigureStamp = ++RigClock;
	bRigDirty = true;
	if (bRigLegacy)
	{
		Figure->SetRelativeLocationAndRotation(Location, Q);
	}
}

UStaticMeshComponent* AVLKing::RigMesh(int32 Node) const
{
	return RigNodes.IsValidIndex(Node) ? RigNodes[Node].Mesh : nullptr;
}

FQuat AVLKing::RigMeshRot(int32 Node) const
{
	return RigNodes.IsValidIndex(Node) ? RigNodes[Node].MeshRot : FQuat::Identity;
}

void AVLKing::RigSetMeshRot(int32 Node, const FQuat& Q)
{
	if (!RigNodes.IsValidIndex(Node) || !RigNodes[Node].Mesh)
	{
		return;
	}
	RigNodes[Node].MeshRot = Q;
	RigNodes[Node].Mesh->SetRelativeRotation(Q);
	bRigDirty = true;
	bRigForce = true;
}

void AVLKing::AddRigPoser(UActorComponent* PoserOwner, TFunction<void(AVLKing*)> Pose)
{
	FRigPoser& P = RigPosers.AddDefaulted_GetRef();
	P.Owner = PoserOwner;
	P.Pose = MoveTemp(Pose);
}

void AVLKing::RigBuild()
{
	// (BuildFigure has made the nodes, in the order of the parts)
	FigureLocal = FTransform(Figure->GetRelativeRotation().Quaternion(), Figure->GetRelativeLocation());
	FigureStamp = ++RigClock;
	for (FRigNode& N : RigNodes)
	{
		N.WrittenLoc = N.RelLoc;
		N.WrittenRot = N.RelRot;
		N.WrittenScale = N.RelScale;
		N.Children = N.Joint->GetNumChildrenComponents();
		if (N.Mesh && N.Mesh->GetStaticMesh())
		{
			const FBoxSphereBounds B = N.Mesh->GetStaticMesh()->GetBounds();
			N.Reach = B.Origin.Size() + B.SphereRadius;
		}
	}
	bRigLegacy = true;          // (as built: everything hangs from the capsule)
	bRigForce = true;
	RigSerial = ++GRigSerial;
	RigSetLegacy(CVarRigBatch.GetValueOnGameThread() == 0);
}

void AVLKing::RigSyncFromComponents()
{
	FigureLocal = FTransform(Figure->GetRelativeRotation().Quaternion(), Figure->GetRelativeLocation());
	FigureStamp = ++RigClock;
	for (FRigNode& N : RigNodes)
	{
		N.RelLoc = N.WrittenLoc = N.Joint->GetRelativeLocation();
		N.RelRot = N.WrittenRot = N.Joint->GetRelativeRotation().Quaternion();
		N.RelScale = N.WrittenScale = N.Joint->GetRelativeScale3D();
		N.RelStamp = ++RigClock;
		if (N.Mesh)
		{
			N.MeshRot = N.Mesh->GetRelativeRotation().Quaternion();
		}
	}
}

void AVLKing::RigSetLegacy(bool bLegacy)
{
	if (bLegacy == bRigLegacy || !Figure)
	{
		return;
	}
	if (bLegacy)
	{
		// the components as the buffer has them, then the figure back on the capsule
		RigFlush(0.0, true);
		bRigLegacy = true;
		Figure->SetRelativeLocation_Direct(FigureLocal.GetLocation());
		Figure->SetRelativeRotation_Direct(FigureLocal.Rotator());
		Figure->SetAbsolute(false, false, false);
		Figure->UpdateComponentToWorld();
	}
	else
	{
		// The figure no longer follows the capsule by itself (a capsule move then touches none of its ~70 parts): it
		// is placed with the rest of the rig, once a frame.
		RigSyncFromComponents();
		const FTransform World = FigureLocal * GetCapsuleComponent()->GetComponentTransform();
		Figure->SetRelativeLocation_Direct(World.GetLocation());
		Figure->SetRelativeRotation_Direct(World.Rotator());
		Figure->SetAbsolute(true, true, true);
		bRigLegacy = false;
		bRigForce = true;
		bRigDirty = true;
		RigFlush(0.0, true);
	}
}

void AVLKing::RigScanExtras()
{
	RigExtras.Reset();
	for (FRigNode& N : RigNodes)
	{
		N.Children = N.Joint->GetNumChildrenComponents();
		for (USceneComponent* Child : N.Joint->GetAttachChildren())
		{
			if (!Child || Child == N.Mesh || RigNodes.ContainsByPredicate([Child](const FRigNode& Other) { return Other.Joint == Child; }))
			{
				continue;
			}
			RigExtras.Add({ Child });
		}
	}
}

void AVLKing::RigFlush(double Tolerance, bool bForce)
{
	if (bRigLegacy || !Figure)
	{
		return;
	}
	RigFlushCompute(Tolerance, bForce);
	RigFlushFinish();
}

void AVLKing::RigFlushCompute(double Tolerance, bool bForce)
{
	// (perf, 2026-12-06) Run for many units side by side (RigLateUpdate): it touches only this unit's buffer and its own
	// components' transforms and bounds. Telling the engine a part moved (MarkRenderTransformDirty), what else hangs
	// from the joints and the counters are left to RigFlushFinish, on the game thread.
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_RigFlush);
	RigSendNodes.Reset();
	bRigRescan = false;
	if (bRigLegacy || !Figure)
	{
		return;
	}
	const FTransform& Root = GetCapsuleComponent()->GetComponentTransform();
	const double TolSq = FMath::Max(Tolerance * Tolerance, 1e-10);
	const FTransform FigureWorld = FigureLocal * Root;
	if (!Figure->GetComponentTransform().Equals(FigureWorld, 0.0))
	{
		Figure->SetRelativeLocation_Direct(FigureWorld.GetLocation());
		Figure->SetRelativeRotation_Direct(FigureWorld.Rotator());
		Figure->SetComponentToWorld(FigureWorld);
	}
	bool bRescan = false;
	for (int32 i = 0; i < RigNodes.Num(); ++i)
	{
		FRigNode& N = RigNodes[i];
		uint64 Stamp = 0;
		const FTransform World = RigLocal(i, Stamp) * Root;
		// the joint's own numbers kept true as well: whatever the engine works out from them is what was set here
		if (N.WrittenRot != N.RelRot)
		{
			N.Joint->SetRelativeRotation_Direct(N.RelRot.Rotator());
			N.WrittenRot = N.RelRot;
		}
		if (N.WrittenLoc != N.RelLoc)
		{
			N.Joint->SetRelativeLocation_Direct(N.RelLoc);
			N.WrittenLoc = N.RelLoc;
		}
		if (N.WrittenScale != N.RelScale)
		{
			N.Joint->SetRelativeScale3D_Direct(N.RelScale);
			N.WrittenScale = N.RelScale;
		}
		N.Joint->SetComponentToWorld(World);
		if (N.Mesh)
		{
			const FTransform MeshWorld = FTransform(N.MeshRot) * World;
			N.Mesh->SetComponentToWorld(MeshWorld);
			if (bForce || !N.bSent || RigMoved(MeshWorld, N.Sent, N.Reach, TolSq))
			{
				N.Mesh->UpdateBounds();
				RigSendNodes.Add(i);
				N.Sent = MeshWorld;
				N.bSent = true;
			}
		}
		bRescan |= N.Joint->GetNumChildrenComponents() != N.Children;
	}
	bRigRescan = bRescan;
}

void AVLKing::RigFlushFinish()
{
	if (bRigLegacy || !Figure)
	{
		return;
	}
	FRigTimer Timer(GStatFlushCycles);
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(VL_RigSend);
		for (const int32 i : RigSendNodes)
		{
			RigNodes[i].Mesh->MarkRenderTransformDirty();
		}
	}
	const int32 Sent = RigSendNodes.Num();
	RigSendNodes.Reset();
	if (bRigRescan)
	{
		bRigRescan = false;
		RigScanExtras();
	}
	for (const FRigExtra& Extra : RigExtras)
	{
		if (USceneComponent* C = Extra.Component.Get())
		{
			C->UpdateComponentToWorld();
		}
	}
	bRigDirty = false;
	bRigForce = false;
	bRigStale = false;
	RigFlushedAt = GetCapsuleComponent()->GetComponentLocation();
	++GStatFlushed;
	GStatSent += Sent;
}

void AVLKing::RigCompare(double& OutCm, double& OutDeg) const
{
	OutCm = OutDeg = 0.0;
	if (bRigLegacy || !Figure)
	{
		return;
	}
	const FTransform& Root = GetCapsuleComponent()->GetComponentTransform();
	for (int32 i = 0; i < RigNodes.Num(); ++i)
	{
		uint64 Stamp = 0;
		const FTransform Want = RigLocal(i, Stamp) * Root;
		const FTransform Have = RigNodes[i].Joint->GetComponentTransform();
		OutCm = FMath::Max(OutCm, FVector::Dist(Want.GetLocation(), Have.GetLocation()));
		OutDeg = FMath::Max(OutDeg, double(FMath::RadiansToDegrees(Want.GetRotation().AngularDistance(Have.GetRotation()))));
	}
}

void AVLKing::RigSelfCheck(double& OutCm, double& OutDeg)
{
	OutCm = OutDeg = 0.0;
	if (bRigLegacy || !Loaded || !Rig.Body || !Rig.Chest || bDead)
	{
		return;
	}
	auto PoseAll = [this]()
	{
		PoseFigure(0.f);        // (no time passes: the pose as it stands, nothing of the game moves on)
		for (const FRigPoser& P : RigPosers)
		{
			if (P.Owner.IsValid())
			{
				P.Pose(this);
			}
		}
	};
	PoseAll();
	TArray<FTransform> Buffered;
	for (int32 i = 0; i < RigNodes.Num(); ++i)
	{
		Buffered.Add(RigWorld(i));
	}
	RigSetLegacy(true);
	PoseAll();
	for (int32 i = 0; i < RigNodes.Num(); ++i)
	{
		const FTransform Old = RigNodes[i].Joint->GetComponentTransform();
		OutCm = FMath::Max(OutCm, FVector::Dist(Old.GetLocation(), Buffered[i].GetLocation()));
		OutDeg = FMath::Max(OutDeg, double(FMath::RadiansToDegrees(Old.GetRotation().AngularDistance(Buffered[i].GetRotation()))));
	}
	RigSetLegacy(false);
}

// ------------------------------------------------------------------------------------------------ posing, late

void AVLKing::PoseNow(bool bAtTick)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_PoseNow);
	if (!Loaded || !Rig.Body || !Rig.Chest)
	{
		return;
	}
	// A unit posed every frame moves on by that frame's time, as ever. One left out for a while (out of view) starts
	// its cloth and its wrist afresh from where the pose puts them: no leap from a long step.
	FRigTimer Timer(GStatPoseCycles);
	const bool bGap = !bAtTick && RigSincePose > 0.2f;
	const float AnimDt = bAtTick ? RigPoseDt : FMath::Min(RigPoseDt, 0.1f);
	if (bGap)
	{
		bRigResume = true;
		bCapeStarted = false;
	}
	PoseFigure(AnimDt);
	bRigResume = false;
	RigPoseDt = 0.f;
	RigSincePose = 0.f;
	bRigPosedThisFrame = true;
	bRigPosedAtTick = bAtTick;
	bRigDirty = true;
	if (GStatOn)
	{
		++GStatPosed;       // (only counted while vl.RigStats is on: the late pass then poses one unit after the other)
	}
	// what else poses parts of it (the bow arm, the spyglass): a ticking component does so in its own tick, after this
	for (int32 i = RigPosers.Num() - 1; i >= 0; --i)
	{
		const UActorComponent* PoserOwner = RigPosers[i].Owner.Get();
		if (!PoserOwner)
		{
			RigPosers.RemoveAt(i);
		}
		else if (!bAtTick || !PoserOwner->IsComponentTickEnabled())
		{
			RigPosers[i].Pose(this);
		}
	}
}

void AVLKing::UpdateMoveLod(const FVLRigView& View)
{
	// (perf, 2026-12-06) The movement component of a troop the late pass shows as far off (it is posed 30 or 20 times a
	// second there, no more than 3/4 of a pixel of its own movement between two poses) or does not show at all, steps
	// 30 times a second instead of every frame: at most 26 cm a step (no troop this applies to runs faster than
	// 780 cm/s), inside the 28 cm in which a walk's last point counts as reached. What is played, a hero, a farmer (it
	// sets its own), a net copy, anything aboard a ship or standing on something that moves (a deck: it must ride along
	// every frame) or in the air keeps every frame. The units are spread over the frames by when each is let go to the
	// lower rate. vl.Opt.MoveLodHz 0: every unit, every frame.
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move)
	{
		return;
	}
	const float Hz = CVarMoveLodHz.GetValueOnGameThread();
	bool bWant = Hz > 0.f && View.bLod && View.bValid && bTroop && !IsJonathan() && !bDead && !IsNetCopy() && !IsPlayerControlled()
		&& !IsA<AVLFarmer>() && !GarrisonIn.IsValid() && Move->IsMovingOnGround() && Move->MaxWalkSpeed <= 780.f
		&& !MovementBaseUtility::UseRelativeLocation(Move->GetMovementBase());
	if (bWant)
	{
		const FVector At = GetActorLocation();
		const bool bSeen = !IsHidden() && View.Frustum.IntersectSphere(At, View.Margin);
		bWant = !bSeen || FVector::DistSquared(View.Eye, At) > FMath::Square(View.FarDist);
	}
	if (!bWant && !bMoveLod)
	{
		return;     // (an interval set by anything else, a farmer's own, is left alone)
	}
	const float Interval = bWant ? 1.f / FMath::Max(Hz, 1.f) : 0.f;
	if (Move->PrimaryComponentTick.TickInterval == Interval || (bWant && bMoveLod != bWant && ((GFrameCounter + uint64(RigSerial)) & 1) != 0))
	{
		return;     // (as it is; or to the lower rate on the other frame, which spreads the units over two frames)
	}
	bMoveLod = bWant;
	Move->SetComponentTickInterval(Interval);
}

void AVLKing::CountMoveLod() const
{
	if (GStatOn)
	{
		const UCharacterMovementComponent* Move = GetCharacterMovement();
		GStatMoveLod += bMoveLod ? 1 : 0;
		GStatMoveTicks += (Move && Move->IsComponentTickEnabled() && Move->PrimaryComponentTick.GetLastTickGameTime() == GetWorld()->GetTimeSeconds()) ? 1 : 0;
	}
}

void AVLKing::RigLate(const FVLRigView& View)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_RigLate);
	const bool bPosed = bRigPosedThisFrame;
	bRigPosedThisFrame = false;
	UpdateMoveLod(View);
	CountMoveLod();
	if (!Loaded || !Figure)
	{
		return;
	}
	if (View.bBatch == bRigLegacy)
	{
		RigSetLegacy(!View.bBatch);
	}
	const FVector At = GetActorLocation();
	// ---- the silhouette's custom depth: not behind the title screen, not for units far from the camera (either side
	// alike: a foe in front of one of the player's still covers its outline). Only changed as a unit crosses the line.
	{
		bool bWant = true;
		if (View.bDepthGate)
		{
			if (View.bTitle)
			{
				bWant = false;
			}
			else if (View.bValid)
			{
				const double Far = bDepthOn ? View.DepthFar : View.DepthFar * 0.9;
				bWant = FVector::DistSquared(View.Eye, At) < Far * Far;
			}
		}
		if (bWant != bDepthOn)
		{
			UpdateCustomDepth(bWant);
		}
	}
	// ---- aboard a troop ship: the player's own troops are not drawn through its hull and rails (the silhouette cut
	// their legs into a yellow pattern on the deck); stencil 2, as a tower's own archers. Back ashore: shown again.
	{
		const AActor* In = GarrisonIn.Get();
		const bool bAboard = In && In->IsA<AVLTroopShip>();
		if (bAboard != bAboardLook)
		{
			bAboardLook = bAboard;
			RefreshSilhouette();
		}
	}
	if (View.bUnitGI != bUnitGI)
	{
		// (vl.Opt.UnitGI changed: for comparing the two looks in one session)
		bUnitGI = View.bUnitGI;
		for (UStaticMeshComponent* PartMesh : Meshes)
		{
			if (PartMesh)
			{
				PartMesh->bAffectDynamicIndirectLighting = bUnitGI;
				PartMesh->IndirectLightingCacheQuality = bUnitGI ? ILCQ_Point : ILCQ_Off;
				PartMesh->MarkRenderStateDirty();
			}
		}
	}
	++GStatUnits;
	if (bRigLegacy || IsHidden())
	{
		return;
	}
	// ---- is it seen? (where it is, and where its parts were left if they were not moved with it)
	const bool bHero = !bTroop || IsPlayerControlled();
	const bool bLod = View.bLod && View.bValid && !bHero;
	if (bLod && !View.Frustum.IntersectSphere(At, View.Margin) && !(bRigStale && View.Frustum.IntersectSphere(RigFlushedAt, View.Margin)))
	{
		bRigStale = true;
		return;
	}
	// ---- carried (2026-12-07, the owner: the troops aboard a sailing ship "glitching when you look at them"): a unit
	// in a ship's frame (attached to its hull, its movement off) or standing on anything else that moves has its capsule
	// carried there every frame, with no velocity of its own (GetVelocity() is its own step on the deck). Its figure is
	// placed in the world by this pass, so a far pose held for a frame or three (below) left the drawn troop behind its
	// capsule and the hull, then jumped it after them, 20-30 times a second. The heroes are never held (bHero), which is
	// why King David and Jonathan rode smoothly beside them. A carried figure out of step with its capsule is written
	// every frame, at any distance (vl.Opt.RigCarried 0: as before, for comparing).
	bool bCarried = false;
	if (CVarRigCarried.GetValueOnGameThread() != 0)
	{
		const USceneComponent* Carrier = GetCapsuleComponent()->GetAttachParent();
		const UCharacterMovementComponent* Move = GetCharacterMovement();
		bCarried = ((Carrier && Carrier->Mobility == EComponentMobility::Movable) || (Move && MovementBaseUtility::UseRelativeLocation(Move->GetMovementBase())))
			&& !Figure->GetComponentTransform().Equals(FigureLocal * GetCapsuleComponent()->GetComponentTransform(), 1e-4);
	}
	double Tolerance = 0.0;
	bool bHoldCape = false;
	if (bLod)
	{
		const double Dist = FVector::Dist(View.Eye, At);
		const double CmPerPx = FMath::Max(Dist * View.CmPerPx, 1e-4);
		Tolerance = View.PixelError * CmPerPx;
		if (Dist > View.FarDist && !bRigStale && !bRigForce && !bCarried)
		{
			// far off: 30 times a second, 20 beyond twice as far; but never so seldom that it would be seen to hop
			// (no more than 3/4 of a pixel of its own movement between two poses)
			bHoldCape = Dist > 2.0 * View.FarDist;
			int32 Every = FMath::Clamp(FMath::RoundToInt32((bHoldCape ? 0.05f : 1.f / 30.f) / FMath::Max(View.RealDt, 0.001f)), 1, 4);
			const double StepPx = GetVelocity().Size() * View.Dt / CmPerPx;
			if (StepPx > 1e-3)
			{
				Every = FMath::Min(Every, 1 + int32(0.75 / StepPx));
			}
			if (Every > 1 && ((GFrameCounter + uint64(RigSerial)) % uint64(Every)) != 0)
			{
				return;
			}
		}
	}
	if (bHoldCape != bRigCapeHeld)
	{
		bRigCapeHeld = bHoldCape;
		bCapeStarted = bCapeStarted && bHoldCape;           // moving again: from where it hangs
	}
	// (perf, 2026-12-06) posed and written for every unit at once, after this pass, on the worker threads
	// (RigLateUpdate): PoseNow (if it is posed here) and then the write, as here before. One with dust still in the
	// air is posed here (the pose moves the dust's instances: game thread only).
	bRigPoseLate = !bPosed && !bDead && Rig.Body && Rig.Chest;
	if (bRigPoseLate && Dust && Dust->HasPuffs())
	{
		bRigPoseLate = false;
		PoseNow(false);
	}
	if (bRigPoseLate || bRigDirty || bRigForce || bRigStale || bCarried)       // (bCarried: a body fallen on a deck too, never posed again)
	{
		bRigFlushPending = true;
		RigFlushTolerance = Tolerance;
		bRigFlushForce = bRigForce || bRigStale;
	}
}

void AVLKing::RigLateUpdate(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_RigLateUpdate);      // Unreal Insights (-trace=cpu): Docs/UE59/AUDIT.md
	if (!World || !World->IsGameWorld() || GRigUnits.Num() == 0)
	{
		return;
	}
	GStatOn = CVarRigStats.GetValueOnGameThread() != 0;
	FRigTimer Timer(GStatLateCycles);
	FVLRigView View;
	View.bBatch = CVarRigBatch.GetValueOnGameThread() != 0;
	View.bLod = CVarRigLOD.GetValueOnGameThread() != 0;
	View.PixelError = FMath::Max(CVarRigPixelError.GetValueOnGameThread(), 0.f);
	View.FarDist = FMath::Max(CVarRigFarDist.GetValueOnGameThread(), 100.f);
	View.Margin = FMath::Max(CVarRigCullMargin.GetValueOnGameThread(), 100.f);
	View.bDepthGate = CVarUnitDepth.GetValueOnGameThread() != 0;
	View.bUnitGI = CVarUnitGI.GetValueOnGameThread() != 0;
	View.DepthFar = FMath::Max(CVarUnitDepthFar.GetValueOnGameThread(), 1000.f);
	View.RealDt = float(FApp::GetDeltaTime());
	View.Dt = DeltaSeconds;
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		const AVLHUD* HUD = Cast<AVLHUD>(PC->GetHUD());
		View.bTitle = HUD && HUD->IsTitle();
		const ULocalPlayer* Player = PC->GetLocalPlayer();
		FSceneViewProjectionData Projection;
		if (Player && Player->ViewportClient && Player->ViewportClient->Viewport && Player->GetProjectionData(Player->ViewportClient->Viewport, Projection))
		{
			const int32 Width = Projection.GetConstrainedViewRect().Width();
			const double Scale = Projection.ProjectionMatrix.M[0][0];          // 1 / tan(half the view's angle)
			if (Width > 0 && Scale > 1e-6 && Projection.ProjectionMatrix.M[3][3] < 1.0)
			{
				GetViewFrustumBounds(View.Frustum, Projection.ComputeViewProjectionMatrix(), false);
				View.Eye = Projection.ViewOrigin;
				View.CmPerPx = 2.0 / (Scale * double(Width));
				View.bValid = true;
			}
		}
	}
	static TArray<AVLKing*> Writes;
	Writes.Reset();
	for (int32 i = GRigUnits.Num() - 1; i >= 0; --i)
	{
		AVLKing* Unit = GRigUnits[i];
		if (Unit && Unit->GetWorld() == World)
		{
			Unit->RigLate(View);
			if (Unit->bRigFlushPending)
			{
				Writes.Add(Unit);
			}
		}
	}
	// (perf, 2026-12-06) The units' poses and writes: worked out side by side on the worker threads (each unit touches
	// only its own pose buffer, its own components' transforms and bounds, and the members of what poses parts of it:
	// the bow arm, the torch, the spyglass, a farmer's tool; a unit that raises dust or plays steps is posed in its
	// Tick, never here), then the engine told which parts moved, here, in the order of the units as before. The same
	// poses, the same transforms, the same parts sent, as one unit after the other. (vl.RigStats 1: one after the
	// other, its counters are shared.)
	{
		FRigTimer WriteTimer(GStatFlushCycles);
		const bool bWide = CVarRigParallel.GetValueOnGameThread() != 0 && Writes.Num() >= 8 && !GStatOn;
		ParallelFor(TEXT("VL_RigPoseAndWrite"), Writes.Num(), 2, [](int32 i)
		{
			AVLKing* Unit = Writes[i];
			if (Unit->bRigPoseLate)
			{
				Unit->bRigPoseLate = false;
				Unit->PoseNow(false);
			}
			Unit->RigFlushCompute(Unit->RigFlushTolerance, Unit->bRigFlushForce);
		}, bWide ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);
	}
	for (AVLKing* Unit : Writes)
	{
		Unit->bRigFlushPending = false;
		Unit->RigFlushFinish();
	}
	Writes.Reset();
	if (CVarRigStats.GetValueOnGameThread() != 0)
	{
		++GStatFrames;
		const double Now = FPlatformTime::Seconds();
		if (Now - GStatLast >= 2.0)
		{
			const float F = 1.f / FMath::Max(GStatFrames, 1);
			const double Ms = 1000.0 * FPlatformTime::GetSecondsPerCycle64() * F;
			// (pose: building the poses, in the units' ticks and in the late pass; on the old path that is where the
			// components move. late: the whole late pass, its poses and writes included)
			UE_LOG(LogSovereignRealms, Log, TEXT("rig: %.0f units, per frame %.1f posed, %.1f written, %.0f parts to the renderer | pose %.2f ms, write %.2f ms, late pass %.2f ms (batch %d, lod %d) | movement: %.0f at %.0f Hz, %.0f stepped a frame"),
				GStatUnits * F, GStatPosed * F, GStatFlushed * F, GStatSent * F, GStatPoseCycles * Ms, GStatFlushCycles * Ms, GStatLateCycles * Ms, View.bBatch ? 1 : 0, View.bLod ? 1 : 0,
				GStatMoveLod * F, CVarMoveLodHz.GetValueOnGameThread(), GStatMoveTicks * F);
			GStatLast = Now;
			GStatFrames = GStatUnits = GStatPosed = GStatFlushed = GStatSent = GStatMoveLod = GStatMoveTicks = 0;
			GStatPoseCycles = GStatFlushCycles = GStatLateCycles = 0;
		}
	}
	else
	{
		GStatFrames = GStatUnits = GStatPosed = GStatFlushed = GStatSent = 0;
		GStatPoseCycles = GStatFlushCycles = GStatLateCycles = 0;
	}
}

void AVLKing::UpdateCustomDepth(bool bWant)
{
	bDepthOn = bWant;
	for (UStaticMeshComponent* PartMesh : Meshes)
	{
		if (PartMesh)
		{
			PartMesh->SetRenderCustomDepth(bWant);
		}
	}
}

// ------------------------------------------------------------------------------------------------ the actor's side

void AVLKing::RigRegister(bool bRegister)
{
	if (bRegister)
	{
		GRigUnits.AddUnique(this);
		if (!GRigLateHandle.IsValid())
		{
			GRigLateHandle = FWorldDelegates::OnWorldPostActorTick.AddStatic(&AVLKing::RigLateUpdate);
		}
	}
	else
	{
		GRigUnits.RemoveSwap(this);
	}
}

void AVLKing::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RigRegister(false);
	Super::EndPlay(EndPlayReason);
}

void AVLKing::WakeRigPosers()
{
	for (const FRigPoser& P : RigPosers)
	{
		if (UActorComponent* PoserOwner = P.Owner.Get())
		{
			PoserOwner->SetComponentTickEnabled(true);
		}
	}
}

void AVLKing::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (Cast<APlayerController>(NewController))
	{
		EnsureCameraRig();      // the player's now: the hero camera and the overview's
		SetNetUpdateFrequency(30.f);        // (multiplayer: the unit a player plays is sent to the other game more often)
	}
	else if (NewController)
	{
		// Its AI controller only stands for "not the player's" (AVLKing::PollInput walks it to its orders): the tick
		// that turns the controller to its focus has nothing to do (no focus is ever set, and the unit does not take
		// its controller's rotation). 348 of them ticked every frame.
		NewController->SetActorTickEnabled(false);
	}
	WakeRigPosers();            // (its bow or its spyglass may be in other hands now)
}

void AVLKing::UnPossessed()
{
	if (bFirstPerson || FPBlend > 0.f || bFPBodyHidden)
	{
		ClearFirstPersonNow();      // (the joining player's: the host moved the controls to another unit)
	}
	Super::UnPossessed();
	SetNetUpdateFrequency(10.f);            // (multiplayer: a unit's usual rate again)
	WakeRigPosers();
}

void AVLKing::EnsureCameraRig()
{
	// Only a pawn the player controls needs these (every troop had them, ticking): made when the controls first pass
	// to it, and kept from then on (a view blending away from it still looks through them).
	if (!Boom)
	{
		Boom = NewObject<UVLHeroBoom>(this, TEXT("HeroBoom"));        // (a spring arm kept out of the ground: VLCameraGround.h)
		Boom->SetupAttachment(GetCapsuleComponent());
		Boom->TargetArmLength = TargetArm;
		Boom->SocketOffset = FVector(0.f, 0.f, 40.f);
		Boom->bUsePawnControlRotation = true;
		Boom->bEnableCameraLag = true;
		Boom->CameraLagSpeed = 7.f * BoomLagScale;
		Boom->bDoCollisionTest = false;             // a high diorama camera: trees and roofs must not yank it in
		Boom->SetRelativeLocation(FVector(0.f, 0.f, GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() * 0.45f));
		Boom->RegisterComponent();
	}
	if (!Camera)
	{
		Camera = NewObject<UCameraComponent>(this, TEXT("HeroCamera"));
		Camera->SetupAttachment(Boom);
		Camera->SetFieldOfView(CameraFOV);
		Camera->bUsePawnControlRotation = false;
		Camera->RegisterComponent();
	}
	if (!OverviewCamera && GetWorld())
	{
		OverviewCamera = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator);
		if (OverviewCamera)
		{
			OverviewCamera->GetCameraComponent()->SetFieldOfView(OverviewFOV);
			OverviewCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
			UpdateOverviewCamera(0.f, true);
		}
	}
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdRigCheck(TEXT("vl.RigCheck"),
		TEXT("log how far the units' components are from their pose buffer (cm, degrees): 0 for a unit in view once the frame's late pass has run"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			int32 Units = 0, Off = 0;
			double WorstCm = 0.0, WorstDeg = 0.0, PathCm = 0.0, PathDeg = 0.0;
			FString WorstUnit;
			for (AVLKing* Unit : GRigUnits)
			{
				if (Unit && Unit->GetWorld() == World && Unit->IsAlive())
				{
					double Cm = 0.0, Deg = 0.0;
					Unit->RigCompare(Cm, Deg);
					++Units;
					Off += (Cm > 0.01 || Deg > 0.01) ? 1 : 0;
					WorstCm = FMath::Max(WorstCm, Cm);
					WorstDeg = FMath::Max(WorstDeg, Deg);
					Unit->RigSelfCheck(Cm, Deg);
					if (Cm > PathCm || Deg > PathDeg)
					{
						WorstUnit = Unit->GetDisplayName();
					}
					PathCm = FMath::Max(PathCm, Cm);
					PathDeg = FMath::Max(PathDeg, Deg);
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("rig check: %d units. Old path against new, the same pose: worst %.5f cm %.5f deg (%s). Components against the buffer: %d away (out of view or between far poses), worst %.3f cm %.3f deg"),
				Units, PathCm, PathDeg, *WorstUnit, Off, WorstCm, WorstDeg);
		}));
}
