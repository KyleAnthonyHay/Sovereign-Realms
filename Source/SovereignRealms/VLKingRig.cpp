// The unit rig's pose buffer and its late write to the components (optimisation pass A1-A4, A6): see VLKing.h,
// "the rig's pose". AVLKing::Animate / PoseFigure (VLKing.cpp) and the components that pose parts of a figure
// (UVLArcherCombat, UVLSpy) write joint transforms here; nothing moves until RigLateUpdate.
#include "VLKing.h"
#include "SovereignRealms.h"
#include "VLUnitInstancer.h"
#include "VLCharacterData.h"
#include "VLHUD.h"
#include "VLTroopShip.h"
#include "VLFarmer.h"
#include "VLFootDust.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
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
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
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
	TAutoConsoleVariable<float> CVarMoveLodHz(TEXT("vl.Opt.MoveLodHz"), 20.f,
		TEXT("a troop walking on firm ground that the late pass poses as far off (beyond vl.Opt.RigFarDist) moves this many times a second (0: every frame). Never the unit played, a hero, a farmer, a unit aboard a ship or on a moving deck, near its final waypoint/ledge, nor one in the air"));
	TAutoConsoleVariable<float> CVarMoveOffscreenHz(TEXT("vl.Opt.MoveOffscreenHz"), 12.f,
		TEXT("a troop walking on firm ground out of view moves this many times a second (0: same as vl.Opt.MoveLodHz). Never near its final waypoint/ledge, nor in the air"));
	TAutoConsoleVariable<float> CVarRigIdleFarHz(TEXT("vl.Opt.RigIdleFarHz"), 6.f,
		TEXT("Hz for stationary idle troops beyond 45 m (breathing is sub-pixel at that distance); 0 disables"));
	TAutoConsoleVariable<int32> CVarRigCarried(TEXT("vl.Opt.RigCarried"), 1,
		TEXT("1: a unit carried by what it stands on (aboard a ship, on a moving deck) has its figure written every frame its capsule is carried, never held as a far one (the troops aboard a sailing ship no longer hop after it). 0: as before, for comparing"));
	TAutoConsoleVariable<int32> CVarRigStats(TEXT("vl.RigStats"), 0, TEXT("1: log every 2 s how many units were posed and written, and how many parts were given to the renderer, per frame"));
	TAutoConsoleVariable<int32> CVarSmooth(TEXT("vl.Opt.Smooth"), 1,
		TEXT("1: a troop whose movement steps at vl.Opt.MoveLodHz is drawn between its steps, every frame (the game keeps the capsule's place). 0: drawn where each step leaves it, as before, for comparing"));
	TAutoConsoleVariable<float> CVarRigHoldPx(TEXT("vl.Opt.RigHoldPx"), 0.75f,
		TEXT("pixels: a far unit (beyond vl.Opt.RigFarDist) is posed and written 30 or 20 times a second only while its own movement between two writes stays under one frame's and this (with vl.Opt.Smooth, twice this beyond twice vl.Opt.RigFarDist)"));

	TArray<AVLKing*> GRigUnits;
	FDelegateHandle GRigLateHandle;
	int32 GRigSerial = 0;

	// (vl.RigStats) since the last line
	int32 GStatFrames = 0, GStatUnits = 0, GStatPosed = 0, GStatFlushed = 0, GStatSent = 0, GStatMoveLod = 0, GStatMoveTicks = 0;
	double GStatLast = 0.0;
	bool GStatOn = false;
	uint64 GStatPoseCycles = 0, GStatFlushCycles = 0, GStatLateCycles = 0;
	bool GSmoothOn = true;      // vl.Opt.Smooth, as this frame's late pass read it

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
	bool bInstancing = true;
	bool bTitle = false;
	double DepthFar = 40000.0;
	bool bSmooth = true;        // vl.Opt.Smooth
	double HoldPx = 0.75;       // a far unit is held while its own movement since the last write is under this (pixels)
	double Now = 0.0;           // the world's time
};

/** (vl.SmoothProbe, 2026-12-07) Every rendered frame, for a few troops near, mid and far: where the capsule is, where
 *  the figure and a part are drawn, and whether it moved, was posed, written or given to the renderer that frame.
 *  At the end a summary per unit and tier (rates in Hz, the drawn speed's spread) and a CSV in Saved/Logs. */
struct FVLSmoothProbe
{
	struct FUnit
	{
		TWeakObjectPtr<AVLKing> Unit;
		int32 Tier = 0;             // 0 near (inside vl.Opt.RigFarDist), 1 mid (to twice that), 2 far
		uint32 Poses = 0, Writes = 0;
		FVector Capsule = FVector::ZeroVector, Drawn = FVector::ZeroVector, Part = FVector::ZeroVector;
		bool bHave = false;
	};
	struct FRow
	{
		uint64 Frame = 0;
		double T = 0.0;
		float Dt = 0.f, Dist = 0.f, Speed = 0.f, Yaw = 0.f, DrawnYaw = 0.f;
		int32 Unit = 0;
		FVector Capsule = FVector::ZeroVector, Drawn = FVector::ZeroVector, Part = FVector::ZeroVector;
		bool bMoveTick = false, bCapsuleMoved = false, bPosed = false, bWritten = false, bPartSent = false, bMoveLod = false;
		uint8 Exit = 0;             // where the late pass left it: 0 posed/written as due, 1 hidden, 2 out of view, 3 held (far)
	};
	static inline TArray<FUnit> Units;
	static inline TArray<FRow> Rows;
	static inline double Seconds = 0.0, StartAt = -1.0;
	static inline int32 PerTier = 3;
	static inline bool bPick = false;
	static inline FString Tag;

	static void Start(float InSeconds, int32 InPerTier, const FString& InTag)
	{
		Units.Reset();
		Rows.Reset();
		Seconds = FMath::Max(InSeconds, 0.5f);
		PerTier = FMath::Clamp(InPerTier, 1, 10);
		Tag = InTag;
		StartAt = -1.0;
		bPick = true;
	}

	static int32 PartNode(const AVLKing* U)
	{
		if (U->RigNodes.IsValidIndex(U->Rig.iBody) && U->RigNodes[U->Rig.iBody].Mesh)
		{
			return U->Rig.iBody;
		}
		return U->RigNodes.IndexOfByPredicate([](const AVLKing::FRigNode& N) { return N.Mesh != nullptr; });
	}

	static void Frame(UWorld* World, const FVLRigView& View)
	{
		if (!bPick && Units.Num() == 0)
		{
			return;
		}
		if (bPick)
		{
			bPick = false;
			// the troops in view, moving ones first, in three bands of distance from the eye
			TArray<AVLKing*> Bands[3];
			for (AVLKing* U : GRigUnits)
			{
				if (!U || U->GetWorld() != World || !U->bTroop || U->IsDead() || U->IsHidden() || !View.bValid || PartNode(U) == INDEX_NONE
					|| !View.Frustum.IntersectSphere(U->GetActorLocation(), 100.f))
				{
					continue;
				}
				const double D = FVector::Dist(View.Eye, U->GetActorLocation());
				Bands[D < View.FarDist ? 0 : (D < 2.0 * View.FarDist ? 1 : 2)].Add(U);
			}
			for (int32 b = 0; b < 3; ++b)
			{
				Bands[b].Sort([](const AVLKing& A, const AVLKing& B) { return A.GetVelocity().SizeSquared2D() > B.GetVelocity().SizeSquared2D(); });
				for (int32 i = 0; i < FMath::Min(PerTier, Bands[b].Num()); ++i)
				{
					FUnit& P = Units.AddDefaulted_GetRef();
					P.Unit = Bands[b][i];
					P.Tier = b;
				}
			}
			StartAt = View.Now;
			UE_LOG(LogSovereignRealms, Log, TEXT("smooth probe '%s': %d units (%d near, %d mid, %d far in view), %.1f s, vl.Opt.Smooth %d, vl.Opt.MoveLodHz %.0f"),
				*Tag, Units.Num(), Bands[0].Num(), Bands[1].Num(), Bands[2].Num(), Seconds, View.bSmooth ? 1 : 0, CVarMoveLodHz.GetValueOnGameThread());
			if (Units.Num() == 0)
			{
				return;
			}
		}
		for (int32 i = 0; i < Units.Num(); ++i)
		{
			FUnit& P = Units[i];
			const AVLKing* U = P.Unit.Get();
			if (!U || U->IsDead())
			{
				continue;
			}
			const UCharacterMovementComponent* Move = U->GetCharacterMovement();
			const int32 Node = PartNode(U);
			FRow& R = Rows.AddDefaulted_GetRef();
			R.Frame = GFrameCounter;
			R.T = View.Now - StartAt;
			R.Dt = float(View.RealDt);
			R.Unit = i;
			R.Capsule = U->GetActorLocation();
			R.Yaw = float(U->GetActorRotation().Yaw);
			R.Drawn = U->Figure ? U->Figure->GetComponentLocation() : R.Capsule;
			R.DrawnYaw = U->Figure ? float(U->Figure->GetComponentRotation().Yaw) : R.Yaw;
			R.Part = (Node != INDEX_NONE && U->RigNodes[Node].bSent) ? U->RigNodes[Node].Sent.GetLocation() : R.Drawn;
			R.Dist = float(FVector::Dist(View.Eye, R.Capsule));
			R.Speed = float(U->GetVelocity().Size2D());
			R.bMoveTick = Move && FMath::Abs(double(Move->PrimaryComponentTick.GetLastTickGameTime()) - World->GetTimeSeconds()) < 1e-3;
			R.bMoveLod = U->bMoveLod;
			R.Exit = U->ProbeExit;
			R.bCapsuleMoved = P.bHave && !R.Capsule.Equals(P.Capsule, 0.001);
			R.bPosed = P.bHave && U->ProbePoses != P.Poses;
			R.bWritten = P.bHave && U->ProbeWrites != P.Writes;
			R.bPartSent = P.bHave && !R.Part.Equals(P.Part, 0.001);
			P.Capsule = R.Capsule;
			P.Drawn = R.Drawn;
			P.Part = R.Part;
			P.Poses = U->ProbePoses;
			P.Writes = U->ProbeWrites;
			P.bHave = true;
		}
		if (View.Now - StartAt >= Seconds)
		{
			Finish();
		}
	}

	static void Finish()
	{
		static const TCHAR* TierName[3] = { TEXT("near"), TEXT("mid"), TEXT("far") };
		FString Csv = TEXT("frame,t,dt,unit,tier,dist,speed,move_lod,capsule_x,capsule_y,capsule_z,yaw,drawn_x,drawn_y,drawn_z,drawn_yaw,part_x,part_y,part_z,move_tick,capsule_moved,posed,written,part_sent,late_exit\n");
		for (const FRow& R : Rows)
		{
			Csv += FString::Printf(TEXT("%llu,%.4f,%.4f,%d,%s,%.0f,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%d,%d,%d\n"),
				R.Frame, R.T, R.Dt, R.Unit, TierName[Units[R.Unit].Tier], R.Dist, R.Speed, R.bMoveLod ? 1 : 0, R.Capsule.X, R.Capsule.Y, R.Capsule.Z, R.Yaw,
				R.Drawn.X, R.Drawn.Y, R.Drawn.Z, R.DrawnYaw, R.Part.X, R.Part.Y, R.Part.Z, R.bMoveTick ? 1 : 0, R.bCapsuleMoved ? 1 : 0, R.bPosed ? 1 : 0,
				R.bWritten ? 1 : 0, R.bPartSent ? 1 : 0, int32(R.Exit));
		}
		const FString Path = FPaths::ProjectLogDir() / FString::Printf(TEXT("SmoothProbe_%s.csv"), Tag.IsEmpty() ? TEXT("run") : *Tag);
		FFileHelper::SaveStringToFile(Csv, *Path);
		// per unit: how often each layer changed (Hz) while it walked, and how even the drawn part's speed was from one
		// frame to the next (the spread of its per-frame speed against its mean: 0 is perfectly even)
		double TierSum[3][7] = {};
		int32 TierN[3] = {};
		for (int32 u = 0; u < Units.Num(); ++u)
		{
			int32 Frames = 0, Moves = 0, Moved = 0, Posed = 0, Written = 0, Sent = 0;
			double Time = 0.0, SumV = 0.0, SumV2 = 0.0, WorstHold = 0.0, Hold = 0.0, Dist = 0.0;
			int32 NV = 0;
			const FRow* Last = nullptr;
			for (const FRow& R : Rows)
			{
				if (R.Unit != u)
				{
					continue;
				}
				if (Last && R.Speed > 50.f && Last->Speed > 50.f)
				{
					const double Dt = FMath::Max(R.T - Last->T, 1e-4);
					++Frames;
					Time += Dt;
					Moves += R.bMoveTick ? 1 : 0;
					Moved += R.bCapsuleMoved ? 1 : 0;
					Posed += R.bPosed ? 1 : 0;
					Written += R.bWritten ? 1 : 0;
					Sent += R.bPartSent ? 1 : 0;
					const double V = FVector::Dist2D(R.Part, Last->Part) / Dt;
					SumV += V;
					SumV2 += V * V;
					++NV;
					Hold = R.bPartSent ? 0.0 : Hold + Dt;
					WorstHold = FMath::Max(WorstHold, Hold);
					Dist += R.Dist;
				}
				Last = &R;
			}
			if (Frames < 4 || Time <= 0.0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("smooth probe %s unit %d: walked too little to judge"), TierName[Units[u].Tier], u);
				continue;
			}
			const double Mean = SumV / NV;
			const double Spread = Mean > 1.0 ? FMath::Sqrt(FMath::Max(SumV2 / NV - Mean * Mean, 0.0)) / Mean : 0.0;
			const double Vals[7] = { Frames / Time, Moves / Time, Moved / Time, Posed / Time, Written / Time, Sent / Time, Spread };
			UE_LOG(LogSovereignRealms, Log, TEXT("smooth probe %s unit %d (%.0f m, %.0f cm/s): frames %.1f Hz | movement ticks %.1f Hz, capsule moved %.1f Hz | posed %.1f Hz, written %.1f Hz, part to the renderer %.1f Hz (longest still %.0f ms) | drawn speed spread %.2f"),
				TierName[Units[u].Tier], u, Dist / Frames / 100.0, Mean, Vals[0], Vals[1], Vals[2], Vals[3], Vals[4], Vals[5], WorstHold * 1000.0, Spread);
			for (int32 k = 0; k < 7; ++k)
			{
				TierSum[Units[u].Tier][k] += Vals[k];
			}
			++TierN[Units[u].Tier];
		}
		for (int32 t = 0; t < 3; ++t)
		{
			if (TierN[t] > 0)
			{
				const double N = TierN[t];
				UE_LOG(LogSovereignRealms, Log, TEXT("smooth probe '%s' %s (%d units): frames %.1f Hz | movement %.1f Hz, capsule %.1f Hz | posed %.1f Hz, written %.1f Hz, renderer %.1f Hz | drawn speed spread %.2f"),
					*Tag, TierName[t], TierN[t], TierSum[t][0] / N, TierSum[t][1] / N, TierSum[t][2] / N, TierSum[t][3] / N, TierSum[t][4] / N, TierSum[t][5] / N, TierSum[t][6] / N);
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("smooth probe '%s': done, %d rows in %s"), *Tag, Rows.Num(), *Path);
		Units.Reset();
		Rows.Reset();
	}
};

/** (vl.SmoothBench, 2026-12-07) The cost of vl.Opt.Smooth in a running battle, on a busy machine: it is switched off and
 *  on every second, and each frame is counted under the setting it ran with (the two frames after a switch left out):
 *  the late pass's time on the game thread (its poses and writes on the worker threads included, as it waits for them),
 *  the game and render threads' times (stat unit's), the units written and the parts given to the renderer. */
struct FVLSmoothBench
{
	static inline double EndAt = -1.0, SwitchAt = 0.0;
	static inline int32 Mode = 0, Skip = 0, Restore = 1;
	static inline double N[2] = {}, Late[2] = {}, Game[2] = {}, Render[2] = {}, Units[2] = {}, Parts[2] = {};

	static void Set(int32 Value)
	{
		CVarSmooth.AsVariable()->Set(Value, ECVF_SetByConsole);
	}

	static void Start(float Seconds)
	{
		Restore = CVarSmooth.GetValueOnGameThread();
		for (int32 m = 0; m < 2; ++m)
		{
			N[m] = Late[m] = Game[m] = Render[m] = Units[m] = Parts[m] = 0.0;
		}
		const double Now = FPlatformTime::Seconds();
		EndAt = Now + FMath::Max(Seconds, 4.f);
		SwitchAt = Now + 1.0;
		Mode = 0;
		Skip = 2;
		Set(0);
	}

	static void Frame(uint64 LateCycles, int32 Written, int32 Sent)
	{
		if (EndAt < 0.0)
		{
			return;
		}
		const double Now = FPlatformTime::Seconds();
		if (Skip > 0)
		{
			--Skip;
		}
		else
		{
			N[Mode] += 1.0;
			Late[Mode] += FPlatformTime::ToMilliseconds64(LateCycles);
			Game[Mode] += FPlatformTime::ToMilliseconds(GGameThreadTime);
			Render[Mode] += FPlatformTime::ToMilliseconds(GRenderThreadTime);
			Units[Mode] += Written;
			Parts[Mode] += Sent;
		}
		if (Now >= EndAt)
		{
			EndAt = -1.0;
			Set(Restore);
			double V[2][5] = {};
			for (int32 m = 0; m < 2; ++m)
			{
				const double F = FMath::Max(N[m], 1.0);
				V[m][0] = Late[m] / F; V[m][1] = Game[m] / F; V[m][2] = Render[m] / F; V[m][3] = Units[m] / F; V[m][4] = Parts[m] / F;
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("smooth bench: off %.0f frames, on %.0f | late pass %.3f -> %.3f ms (%+.3f) | game thread %.2f -> %.2f ms (%+.2f) | render thread %.2f -> %.2f ms (%+.2f) | units written %.1f -> %.1f, parts to the renderer %.0f -> %.0f a frame"),
				N[0], N[1], V[0][0], V[1][0], V[1][0] - V[0][0], V[0][1], V[1][1], V[1][1] - V[0][1], V[0][2], V[1][2], V[1][2] - V[0][2], V[0][3], V[1][3], V[0][4], V[1][4]);
			return;
		}
		if (Now >= SwitchAt)
		{
			Mode = 1 - Mode;
			Set(Mode);
			SwitchAt = Now + 1.0;
			Skip = 2;
		}
	}
};

namespace
{
	FAutoConsoleCommand CmdSmoothBench(TEXT("vl.SmoothBench"),
		TEXT("vl.SmoothBench [seconds=30]: vl.Opt.Smooth off and on, a second each, in turn; logs the late pass's, the game thread's and the render thread's milliseconds a frame under each, and the parts given to the renderer"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			FVLSmoothBench::Start(Args.Num() > 0 ? FCString::Atof(*Args[0]) : 30.f);
		}));
}

namespace
{
	FAutoConsoleCommand CmdSmoothProbe(TEXT("vl.SmoothProbe"),
		TEXT("vl.SmoothProbe [seconds=4] [per band=3] [tag]: log, every rendered frame, a few troops near, mid and far (capsule, drawn figure, a part as given to the renderer; moved, posed, written); a summary per unit and band, and Saved/Logs/SmoothProbe_<tag>.csv"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			FVLSmoothProbe::Start(Args.Num() > 0 ? FCString::Atof(*Args[0]) : 4.f, Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 3, Args.Num() > 2 ? Args[2] : FString());
		}));
}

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
	const bool bWantBatch = CVarRigBatch.GetValueOnGameThread() != 0;
	bRigInstanced = bWantBatch && UVLUnitInstancer::IsEnabled() && !IsPlayerControlled() && !bFirstPerson && FPBlend <= 0.f && !bFPBodyHidden;
	if (!bRigInstanced)
	{
		for (FRigNode& N : RigNodes)
		{
			if (N.Mesh && !N.Mesh->IsRegistered())
			{
				N.Mesh->RegisterComponent();
			}
		}
	}
	RigSetLegacy(!bWantBatch);
}

void AVLKing::SetActorHiddenInGame(bool bNewHidden)
{
	Super::SetActorHiddenInGame(bNewHidden);
	if (bRigInstanced)
	{
		if (bNewHidden)
		{
			if (bInstPresent)
			{
				if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this))
				{
					Inst->RemoveUnit(this);
				}
			}
			bRigStale = true;
		}
		else
		{
			bRigForce = true;
			bRigDirty = true;
		}
	}
}

uint8 AVLKing::ComputeInstFlashLevel() const
{
	if (!bFlashOn || FlashLeft <= 0.f || (bDead && DeadTime >= HitFlashSeconds))
	{
		return 0;
	}
	const float T = 1.f - FlashLeft / FMath::Max(HitFlashSeconds, 0.001f);
	const float Fade = T < HitFlashHold ? 1.f : 1.f - FMath::SmoothStep(0.f, 1.f, (T - HitFlashHold) / FMath::Max(1.f - HitFlashHold, 0.001f));
	if (Fade <= 0.01f)
	{
		return 0;
	}
	return uint8(FMath::Clamp(FMath::CeilToInt(Fade * 4.f), 1, 4));
}

void AVLKing::SetRigInstanced(bool bInstanced)
{
	if (bInstanced == bRigInstanced || !Figure)
	{
		return;
	}
	UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this);
	bRigInstanced = bInstanced;
	if (bRigInstanced)
	{
		for (FRigNode& N : RigNodes)
		{
			if (N.Mesh)
			{
				if (bFlashOn)
				{
					N.Mesh->SetOverlayMaterial(nullptr);
				}
				if (N.Mesh->IsRegistered())
				{
					N.Mesh->UnregisterComponent();
				}
			}
			N.bSent = false;
			N.bSentVis = false;
		}
		bRigForce = true;
		bRigDirty = true;
		bRigLookDirty = false;
		bRigFlashDirty = bFlashOn;
		bRigFlushTeleport = true;
	}
	else
	{
		if (Inst && bInstPresent)
		{
			Inst->RemoveUnit(this);
		}
		for (FRigNode& N : RigNodes)
		{
			if (N.Mesh)
			{
				N.Mesh->bAffectDynamicIndirectLighting = bUnitGI;
				N.Mesh->IndirectLightingCacheQuality = bUnitGI ? ILCQ_Point : ILCQ_Off;
				N.Mesh->SetOverlayMaterial((bFlashOn && FlashMID) ? FlashMID : nullptr);
				if (!N.Mesh->IsRegistered())
				{
					N.Mesh->RegisterComponent();
				}
			}
			N.bSent = false;
			N.bSentVis = false;
		}
		bRigForce = true;
		bRigDirty = true;
		bRigLookDirty = false;
		bRigFlashDirty = false;
		if (!bRigLegacy)
		{
			RigFlush(0.0, true);
		}
	}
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
		if (bRigInstanced)
		{
			SetRigInstanced(false);
		}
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
		// For instanced units, defer adding to UVLUnitInstancer until the first RigLateUpdate at end-of-frame so
		// post-BeginPlay setup (Team = 1, bTowerGuard, SetActorHiddenInGame) settles without creating stale buckets.
		if (!bRigInstanced)
		{
			RigFlush(0.0, true);
		}
	}
}

void AVLKing::RigScanExtras()
{
	RigExtras.Reset();
	for (FRigNode& N : RigNodes)
	{
		N.Children = N.Joint->GetNumChildrenComponents();
		N.bHasExtra = false;
		for (USceneComponent* Child : N.Joint->GetAttachChildren())
		{
			if (!Child || Child == N.Mesh || RigNodes.ContainsByPredicate([Child](const FRigNode& Other) { return Other.Joint == Child; }))
			{
				continue;
			}
			N.bHasExtra = true;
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
	const FTransform& Root = bDrawnOff ? DrawnRoot : GetCapsuleComponent()->GetComponentTransform();     // (drawn between steps: UpdateDrawnRoot)
	const double TolSq = FMath::Max(Tolerance * Tolerance, 1e-10);
	if (!bRigInstanced)
	{
		const FTransform FigureWorld = FigureLocal * Root;
		if (!Figure->GetComponentTransform().Equals(FigureWorld, 0.0))
		{
			Figure->SetRelativeLocation_Direct(FigureWorld.GetLocation());
			Figure->SetRelativeRotation_Direct(FigureWorld.Rotator());
			Figure->SetComponentToWorld(FigureWorld);
		}
	}
	bool bRescan = false;
	for (int32 i = 0; i < RigNodes.Num(); ++i)
	{
		FRigNode& N = RigNodes[i];
		uint64 Stamp = 0;
		const FTransform World = RigLocal(i, Stamp) * Root;
		if (!bRigInstanced)
		{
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
		}
		else if (N.bHasExtra)
		{
			N.Joint->SetComponentToWorld(World);
		}
		if (N.Mesh)
		{
			const FTransform MeshWorld = FTransform(N.MeshRot) * World;
			if (bRigInstanced)
			{
				const bool bVis = N.Mesh->GetVisibleFlag();
				if (bForce || !N.bSent || bVis != N.bSentVis || (bVis && RigMoved(MeshWorld, N.Sent, N.Reach, TolSq)))
				{
					N.PrevSent = N.bSent ? N.Sent : MeshWorld;
					N.Sent = MeshWorld;
					N.bSent = true;
					N.bSentVis = bVis;
					RigSendNodes.Add(i);
				}
			}
			else
			{
				N.Mesh->SetComponentToWorld(MeshWorld);
				if (bForce || !N.bSent || RigMoved(MeshWorld, N.Sent, N.Reach, TolSq))
				{
					N.Mesh->UpdateBounds();
					RigSendNodes.Add(i);
					N.Sent = MeshWorld;
					N.bSent = true;
				}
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
		if (bRigInstanced)
		{
			if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this))
			{
				const bool bTeleport = bRigFlushTeleport;
				for (const int32 i : RigSendNodes)
				{
					const FRigNode& N = RigNodes[i];
					Inst->SyncNode(this, i, N.Sent, N.bSentVis, bTeleport);
				}
			}
		}
		else
		{
			for (const int32 i : RigSendNodes)
			{
				RigNodes[i].Mesh->MarkRenderTransformDirty();
			}
		}
	}
	bRigFlushTeleport = false;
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
			if (C->IsVisible() || C->GetNumChildrenComponents() > 0)
			{
				C->UpdateComponentToWorld();
			}
		}
	}
	bRigDirty = false;
	bRigForce = false;
	bRigStale = false;
	++ProbeWrites;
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
	const FTransform& Root = bDrawnOff ? DrawnRoot : GetCapsuleComponent()->GetComponentTransform();
	for (int32 i = 0; i < RigNodes.Num(); ++i)
	{
		const FRigNode& N = RigNodes[i];
		uint64 Stamp = 0;
		const FTransform Want = RigLocal(i, Stamp) * Root;
		if (bRigInstanced)
		{
			if (N.bHasExtra)
			{
				const FTransform Have = N.Joint->GetComponentTransform();
				OutCm = FMath::Max(OutCm, FVector::Dist(Want.GetLocation(), Have.GetLocation()));
				OutDeg = FMath::Max(OutDeg, double(FMath::RadiansToDegrees(Want.GetRotation().AngularDistance(Have.GetRotation()))));
			}
			else if (N.Mesh && N.bSent && N.bSentVis)
			{
				const FTransform WantMesh = FTransform(N.MeshRot) * Want;
				OutCm = FMath::Max(OutCm, FVector::Dist(WantMesh.GetLocation(), N.Sent.GetLocation()));
				OutDeg = FMath::Max(OutDeg, double(FMath::RadiansToDegrees(WantMesh.GetRotation().AngularDistance(N.Sent.GetRotation()))));
			}
		}
		else
		{
			const FTransform Have = N.Joint->GetComponentTransform();
			OutCm = FMath::Max(OutCm, FVector::Dist(Want.GetLocation(), Have.GetLocation()));
			OutDeg = FMath::Max(OutDeg, double(FMath::RadiansToDegrees(Want.GetRotation().AngularDistance(Have.GetRotation()))));
		}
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
	// (2026-12-07) Only a pose made in this frame's Tick counts as "posed this frame" for the late pass. A pose the late
	// pass makes itself (it runs after that pass has read and cleared the flag) once set it too: the next frame's late
	// pass took the unit as posed already, neither posed nor wrote it, and every troop left to the late pass (most of
	// them, near ones too) was drawn every other frame. vl.Opt.Smooth 0: as before, for comparing.
	if (bAtTick || !GSmoothOn)
	{
		bRigPosedThisFrame = true;
	}
	bRigPosedAtTick = bAtTick;
	bRigDirty = true;
	++ProbePoses;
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
	// Tiered movement LOD for non-player AI troops on static ground:
	// - Near in view, near final waypoint (< 200 cm), or approaching a hop: full frame rate (0.f) for exact arrival & jumps.
	// - Far in view (> FarDist): vl.Opt.MoveLodHz (20 Hz), smoothly interpolated every frame by UpdateDrawnRoot.
	// - Out of view: vl.Opt.MoveOffscreenHz (12 Hz).
	// Raises MaxSimulationTimeStep to (Interval + 25 ms, <= 110 ms) while bMoveLod is active on ground so lowered tick rates
	// never trigger double PhysWalking substepping; restored to 50 ms / 8 iters the instant full rate resumes.
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move)
	{
		return;
	}
	const float LodHz = CVarMoveLodHz.GetValueOnGameThread();
	bool bEligible = LodHz > 0.f && View.bLod && View.bValid && bTroop && !IsJonathan() && !bDead && !IsNetCopy() && !IsPlayerControlled()
		&& !IsA<AVLFarmer>() && !GarrisonIn.IsValid() && Move->IsMovingOnGround() && Move->MaxWalkSpeed <= 780.f
		&& !MovementBaseUtility::UseRelativeLocation(Move->GetMovementBase());
	float WantHz = 0.f;
	if (bEligible)
	{
		const FVector At = GetActorLocation();
		const bool bPrecisionNeed = bAutoWalk && ((Waypoints.Num() == 1 && FVector::DistSquared2D(Waypoints[0], At) < FMath::Square(200.f)) || HopAhead());
		if (!bPrecisionNeed)
		{
			const bool bSeen = !IsHidden() && View.Frustum.IntersectSphere(At, View.Margin);
			if (!bSeen)
			{
				const float OffHz = CVarMoveOffscreenHz.GetValueOnGameThread();
				WantHz = OffHz > 0.f ? OffHz : LodHz;
			}
			else if (FVector::DistSquared(View.Eye, At) > FMath::Square(View.FarDist))
			{
				WantHz = LodHz;
			}
		}
	}
	const bool bWant = WantHz > 0.f;
	if (!bWant && !bMoveLod)
	{
		return;     // (an interval set by anything else, a farmer's own, is left alone)
	}
	const float Interval = bWant ? 1.f / FMath::Max(WantHz, 1.f) : 0.f;
	if (FMath::IsNearlyEqual(Move->PrimaryComponentTick.TickInterval, Interval, 1e-4f))
	{
		return;
	}
	// Stagger lowering tick rate across 3 frames so newly-far squads do not step in lockstep (never delay waking to full rate).
	if (bWant && Interval > Move->PrimaryComponentTick.TickInterval && ((GFrameCounter + uint64(RigSerial)) % 3) != 0)
	{
		return;
	}
	bMoveLod = bWant;
	Move->SetComponentTickInterval(Interval);
	if (bWant)
	{
		Move->MaxSimulationTimeStep = FMath::Clamp(Interval + 0.025f, 0.05f, 0.11f);
		Move->MaxSimulationIterations = 2;
	}
	else
	{
		Move->MaxSimulationTimeStep = 0.05f;
		Move->MaxSimulationIterations = 8;
	}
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

void AVLKing::UpdateDrawnRoot(const FVLRigView& View)
{
	// (smoothing, 2026-12-07; the owner: the troops' movement "feels like 3 frames per second") A troop seen from afar
	// moves 30 times a second (UpdateMoveLod), so its capsule stands still for a frame or two and then jumps; drawn
	// where the capsule is, the figure did the same, and with the far poses held on frames of their own the steps drawn
	// came at an uneven beat. Here the figure's root follows the capsule every frame instead: from where it is drawn to
	// the movement's last step, over a step and a frame. At an even walk that is the walk's own speed, every frame, a
	// step behind (10-15 cm); a stop is reached a step later, never passed; a turn is turned through. Leaving the lower
	// rate, it catches the capsule up within a step. Nothing of the game reads it: selection, hits and the grid keep the
	// capsule's place, as before. Not a net copy (the engine's smoothing, NetEase), nor anything aboard,
	// in a ship's frame or standing on a moving deck: drawn at its capsule at once, which rides the hull exactly.
	// A farmhand's movement steps 10 times a second far off (4 out of view: AVLFarmer::UpdateTickRate): drawn between
	// its steps the same way. The unit played (taken over, first person) is drawn at its capsule at once.
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const bool bStep = bMoveLod || (Move && Move->PrimaryComponentTick.TickInterval > 0.f && Move->IsComponentTickEnabled() && Move->IsMovingOnGround() && IsA<AVLFarmer>());
	if (!View.bSmooth || bDead || IsNetCopy() || IsPlayerControlled() || GarrisonIn.IsValid() || Capsule->GetAttachParent() != nullptr
		|| (Move && MovementBaseUtility::UseRelativeLocation(Move->GetMovementBase())) || (!bStep && !bSmoothOn))
	{
		bSmoothOn = false;
		bDrawnOff = false;
		return;
	}
	const FTransform& C = Capsule->GetComponentTransform();
	const FVector Loc = C.GetLocation();
	const FQuat Rot = C.GetRotation();
	if (!bSmoothOn)
	{
		bSmoothOn = true;
		SmoothLoc = SmoothToLoc = Loc;
		SmoothRot = SmoothToRot = Rot;
		SmoothLeft = 0.f;
	}
	else if (!Loc.Equals(SmoothToLoc, 0.001) || !Rot.Equals(SmoothToRot, 1e-6))
	{
		if (FVector::DistSquared(Loc, SmoothLoc) > FMath::Square(250.0))
		{
			SmoothLoc = Loc;        // (put somewhere else: there at once)
			SmoothRot = Rot;
		}
		SmoothToLoc = Loc;
		SmoothToRot = Rot;
		if (bStep)
		{
			SmoothLeft = FMath::Min((Move ? Move->PrimaryComponentTick.TickInterval : 1.f / 30.f) + View.Dt, 0.4f);
		}
	}
	const float Dt = FMath::Max(View.Dt, 0.f);
	const float F = SmoothLeft > Dt ? Dt / SmoothLeft : 1.f;
	SmoothLoc = FMath::Lerp(SmoothLoc, SmoothToLoc, double(F));
	SmoothRot = FQuat::Slerp(SmoothRot, SmoothToRot, F);
	SmoothLeft = FMath::Max(SmoothLeft - Dt, 0.f);
	if (F >= 1.f && !bStep)
	{
		bSmoothOn = false;          // (caught up, moving every frame again)
		bDrawnOff = false;
		return;
	}
	DrawnRoot = FTransform(SmoothRot, SmoothLoc, C.GetScale3D());
	bDrawnOff = !SmoothLoc.Equals(Loc, 1e-3) || !SmoothRot.Equals(Rot, 1e-7);
}

void AVLKing::RigLate(const FVLRigView& View)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_RigLate);
	const bool bPosed = bRigPosedThisFrame;
	bRigPosedThisFrame = false;
	UpdateMoveLod(View);
	CountMoveLod();
	UpdateDrawnRoot(View);
	if (!Loaded || !Figure)
	{
		return;
	}
	if (View.bBatch == bRigLegacy)
	{
		RigSetLegacy(!View.bBatch);
	}
	const bool bWantInst = View.bInstancing && !bRigLegacy && !IsPlayerControlled() && !bFirstPerson && FPBlend <= 0.f && !bFPBodyHidden;
	if (bWantInst != bRigInstanced)
	{
		SetRigInstanced(bWantInst);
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
		if (!bRigInstanced)
		{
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
	}
	if (bRigInstanced)
	{
		if (IsHidden())
		{
			if (bInstPresent)
			{
				if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this))
				{
					Inst->RemoveUnit(this);
				}
			}
		}
		else
		{
			if (bRigLookDirty)
			{
				bRigLookDirty = false;
				if (bInstPresent)
				{
					if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this))
					{
						Inst->RefreshUnitLook(this);
					}
				}
			}
			if (bDead && DeadTime >= HitFlashSeconds && bFlashOn)
			{
				bFlashOn = false;
				bRigFlashDirty = true;
			}
			const uint8 WantFlash = ComputeInstFlashLevel();
			if (WantFlash != InstFlashLevel || bRigFlashDirty)
			{
				bRigFlashDirty = false;
				if (bInstPresent || InstFlashLevel != 0)
				{
					if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this))
					{
						Inst->SyncUnitFlash(this, WantFlash);
					}
				}
			}
		}
	}
	++GStatUnits;
	ProbeExit = 1;
	if (bRigLegacy || IsHidden())
	{
		return;
	}
	ProbeExit = 2;
	// ---- is it seen? (where it is, and where its parts were left if they were not moved with it)
	const bool bHero = !bTroop || IsPlayerControlled();
	const bool bLod = View.bLod && View.bValid && !bHero;
	if (bLod && !View.Frustum.IntersectSphere(At, View.Margin) && !(bRigStale && View.Frustum.IntersectSphere(RigFlushedAt, View.Margin)))
	{
		bRigStale = true;
		return;
	}
	ProbeExit = 3;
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
		if (Dist > 4500.0 && !bRigStale && !bRigForce && !bCarried && !bDrawnOff && !bRigDirty
			&& GetVelocity().SizeSquared() < 4.0 && AttackTime < 0.f && SwingTime < 0.f && Guard <= 0.f && Gait < 0.01f
			&& FMath::Abs(DrawVis - (bArmed ? 1.f : 0.f)) < 0.01f && !bRigDemand)
		{
			const float IdleHz = CVarRigIdleFarHz.GetValueOnGameThread();
			if (IdleHz > 0.f && RigSincePose < (1.f / IdleHz))
			{
				return;
			}
		}
		if (Dist > View.FarDist && !bRigStale && !bRigForce && !bCarried)
		{
			// far off: 30 times a second, 20 beyond twice as far; but never so seldom that it would be seen to hop
			// (no more than 3/4 of a pixel of its own movement between two poses)
			bHoldCape = Dist > 2.0 * View.FarDist;
			int32 Every = FMath::Clamp(FMath::RoundToInt32((bHoldCape ? 0.05f : 1.f / 30.f) / FMath::Max(View.RealDt, 0.001f)), 1, 4);
			const double StepPx = GetVelocity().Size() * View.Dt / CmPerPx;
			if (StepPx > 1e-3)
			{
				// (smoothing on: the figure's root is carried at an even speed, so a held unit's next write is an even step
				// too; beyond twice vl.Opt.RigFarDist, where a troop is a few dozen pixels tall, up to twice as far a step)
				const double HoldPx = View.HoldPx * ((View.bSmooth && bHoldCape) ? 2.0 : 1.0);
				Every = FMath::Min(Every, 1 + int32(HoldPx / StepPx));
			}
			if (Every > 1 && ((GFrameCounter + uint64(RigSerial)) % uint64(Every)) != 0)
			{
				return;
			}
		}
	}
	ProbeExit = 0;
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
	const bool bNeedInstAdd = bRigInstanced && !bInstPresent;
	if (bRigPoseLate || bRigDirty || bRigForce || bRigStale || bCarried || bNeedInstAdd)       // (bCarried: a body fallen on a deck too, never posed again)
	{
		bRigFlushPending = true;
		RigFlushTolerance = Tolerance;
		bRigFlushForce = bRigForce || bRigStale || bNeedInstAdd;
		bRigFlushTeleport = bRigFlushTeleport || bRigStale || bNeedInstAdd;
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
	const uint64 BenchStart = FPlatformTime::Cycles64();
	FVLRigView View;
	View.bBatch = CVarRigBatch.GetValueOnGameThread() != 0;
	View.bLod = CVarRigLOD.GetValueOnGameThread() != 0;
	View.PixelError = FMath::Max(CVarRigPixelError.GetValueOnGameThread(), 0.f);
	View.FarDist = FMath::Max(CVarRigFarDist.GetValueOnGameThread(), 100.f);
	View.Margin = FMath::Max(CVarRigCullMargin.GetValueOnGameThread(), 100.f);
	View.bDepthGate = CVarUnitDepth.GetValueOnGameThread() != 0;
	View.bUnitGI = CVarUnitGI.GetValueOnGameThread() != 0;
	View.bInstancing = UVLUnitInstancer::IsEnabled();
	if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(World))
	{
		Inst->SetUnitGI(View.bUnitGI);
	}
	View.DepthFar = FMath::Max(CVarUnitDepthFar.GetValueOnGameThread(), 1000.f);
	View.RealDt = float(FApp::GetDeltaTime());
	View.Dt = DeltaSeconds;
	View.bSmooth = CVarSmooth.GetValueOnGameThread() != 0;
	GSmoothOn = View.bSmooth;
	View.HoldPx = FMath::Max(CVarRigHoldPx.GetValueOnGameThread(), 0.f);
	View.Now = World->GetTimeSeconds();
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
	int32 PartsSent = 0;
	for (AVLKing* Unit : Writes)
	{
		Unit->bRigFlushPending = false;
		PartsSent += Unit->RigSendNodes.Num();
		Unit->RigFlushFinish();
	}
	const int32 Written = Writes.Num();
	Writes.Reset();
	if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(World))
	{
		Inst->EndFrame();
	}
	FVLSmoothProbe::Frame(World, View);
	FVLSmoothBench::Frame(FPlatformTime::Cycles64() - BenchStart, Written, PartsSent);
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
	if (bRigInstanced)
	{
		bRigLookDirty = true;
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
	if (bRigInstanced || bInstPresent)
	{
		if (UVLUnitInstancer* Inst = UVLUnitInstancer::Get(this))
		{
			Inst->RemoveUnit(this);
		}
	}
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
		SetRigInstanced(false); // player-controlled pawn renders its own PartMesh components (FP body hide, viewmodel)
		EnsureCameraRig();      // the player's now: the hero camera and the overview's
		SetNetUpdateFrequency(30.f);        // (multiplayer: the unit a player plays is sent to the other game more often)
	}
	else if (NewController)
	{
		// Its AI controller only stands for "not the player's" (AVLKing::PollInput walks it to its orders): the tick
		// that turns the controller to its focus has nothing to do (no focus is ever set, and the unit does not take
		// its controller's rotation). 348 of them ticked every frame. Also disable the unused PathFollowingComponent
		// and its capsule OnActorBump hit delegate (AutoSteer + UVLGrid handle all navigation).
		NewController->SetActorTickEnabled(false);
		if (AAIController* AIC = Cast<AAIController>(NewController))
		{
			if (UPathFollowingComponent* PFC = AIC->GetPathFollowingComponent())
			{
				PFC->SetComponentTickEnabled(false);
				PFC->Deactivate();
			}
		}
		if (UCapsuleComponent* Cap = GetCapsuleComponent())
		{
			Cap->SetNotifyRigidBodyCollision(false);
		}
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
