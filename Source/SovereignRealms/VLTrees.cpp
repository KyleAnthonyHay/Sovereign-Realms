// Felling trees: Builders take down the trees of a level's forest (VLTrees.h).
#include "VLTrees.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLForest.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLPlayerController.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	constexpr float FallSeconds = 1.1f;     // from the last blow to gone
	constexpr float FallDegrees = 86.f;
	constexpr float WorkLean = 3.f;         // degrees it leans when the work is all but done

	/** The kind of a tree mesh, SM_Tree2_<k>_Trunk: A..D ('?' when the name says nothing; its reach decides then). */
	TCHAR KindOf(const UStaticMesh* Mesh, float Reach)
	{
		TArray<FString> Parts;
		if (Mesh)
		{
			Mesh->GetName().ParseIntoArray(Parts, TEXT("_"));
		}
		if (Parts.Num() >= 3 && Parts[1].StartsWith(TEXT("Tree")) && Parts[2].Len() == 1)
		{
			return FChar::ToUpper(Parts[2][0]);
		}
		// (by how far it reaches: A 3.6 m, B 3.4, C 2.2, D 1.3)
		return Reach >= 300.f ? TEXT('A') : (Reach >= 180.f ? TEXT('C') : TEXT('D'));
	}

	/** The ray against a box: where it enters (T, from Origin), if it does within MaxT. */
	bool RayBox(const FVector& Origin, const FVector& Dir, const FBox& Box, float MaxT, float& OutT)
	{
		if (!Box.IsValid)
		{
			return false;
		}
		float T0 = 0.f, T1 = MaxT;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const float O = float(Origin[Axis]), D = float(Dir[Axis]);
			const float Lo = float(Box.Min[Axis]), Hi = float(Box.Max[Axis]);
			if (FMath::Abs(D) < 1e-6f)
			{
				if (O < Lo || O > Hi)
				{
					return false;
				}
				continue;
			}
			float A0 = (Lo - O) / D, A1 = (Hi - O) / D;
			if (A0 > A1)
			{
				Swap(A0, A1);
			}
			T0 = FMath::Max(T0, A0);
			T1 = FMath::Min(T1, A1);
			if (T0 > T1)
			{
				return false;
			}
		}
		OutT = T0;
		return true;
	}

	/** The crown's box for picking: its mesh's box a little in from the sides (a crown is rounder than its box). */
	FBox CrownPickBox(const FBox& Local)
	{
		const FVector C = Local.GetCenter(), E = Local.GetExtent();
		return FBox(C - FVector(E.X * 0.8f, E.Y * 0.8f, E.Z * 0.92f), C + FVector(E.X * 0.8f, E.Y * 0.8f, E.Z * 0.92f));
	}

	/** The instance of Comp whose origin is at Foot (within a few cm), or INDEX_NONE. */
	int32 InstanceAt(const UInstancedStaticMeshComponent* Comp, const FVector& Foot)
	{
		if (!Comp)
		{
			return INDEX_NONE;
		}
		for (int32 i = 0, n = Comp->GetInstanceCount(); i < n; ++i)
		{
			FTransform T;
			if (Comp->GetInstanceTransform(i, T, true) && FVector::DistSquared2D(T.GetLocation(), Foot) < 25.f && FMath::Abs(T.GetLocation().Z - Foot.Z) < 60.f)
			{
				return i;
			}
		}
		return INDEX_NONE;
	}
}

// ------------------------------------------------------------------------------------------------ one tree, taken out

AVLTree::AVLTree()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = false;
	SetCanBeDamaged(false);
	Trunk = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Trunk"));
	Trunk->SetMobility(EComponentMobility::Movable);
	Trunk->SetCanEverAffectNavigation(false);
	SetRootComponent(Trunk);
	Crown = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Crown"));
	Crown->SetMobility(EComponentMobility::Movable);
	Crown->SetupAttachment(Trunk);
	Crown->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Crown->SetCanEverAffectNavigation(false);
	// (as the forest's crowns: they shade the ground but do not shut out the sky)
	Crown->bAffectDistanceFieldLighting = false;
	Crown->bAffectDynamicIndirectLighting = false;
}

void AVLTree::Setup(AVLForest* InForest, const UHierarchicalInstancedStaticMeshComponent* TrunkFrom, const UHierarchicalInstancedStaticMeshComponent* CrownFrom,
	const FTransform& T, float InReach, TCHAR InKind)
{
	Forest = InForest;
	Base = T;
	Reach = InReach;
	Scale = T.GetScale3D().X;
	Kind = InKind;
	Seconds = UVLTrees::ClearSeconds(Kind, Scale);
	auto Copy = [](UStaticMeshComponent* To, const UHierarchicalInstancedStaticMeshComponent* From, bool bCollide)
	{
		To->SetStaticMesh(From->GetStaticMesh());
		for (int32 i = 0; i < From->GetNumMaterials(); ++i)
		{
			To->SetMaterial(i, From->GetMaterial(i));
		}
		if (bCollide)
		{
			// the trunk stops what the forest's trunk stopped (the path grid sees no change)
			To->SetCollisionProfileName(From->GetCollisionProfileName());
			To->SetCollisionObjectType(From->GetCollisionObjectType());
			To->SetCollisionResponseToChannels(From->GetCollisionResponseToChannels());
			To->SetCollisionEnabled(From->GetCollisionEnabled());
		}
		To->SetCastShadow(From->CastShadow);
		if (From->InstanceEndCullDistance > 0)
		{
			To->SetCullDistance(float(From->InstanceEndCullDistance));
		}
		To->MarkRenderStateDirty();
	};
	Copy(Trunk, TrunkFrom, true);
	if (CrownFrom)
	{
		Copy(Crown, CrownFrom, false);
	}
	else
	{
		Crown->SetVisibility(false);
	}
	SetActorTransform(T);
}

float AVLTree::Tall() const
{
	const UStaticMesh* M = Crown && Crown->GetStaticMesh() ? Crown->GetStaticMesh() : (Trunk ? Trunk->GetStaticMesh() : nullptr);
	return M ? FMath::Max(100.f, float(M->GetBoundingBox().Max.Z) * Scale) : 600.f;
}

FBox2D AVLTree::Ground() const
{
	// (as AVLForest::ClearIn: the trunk mesh's reach round its foot, and a margin)
	const UStaticMesh* M = Trunk ? Trunk->GetStaticMesh() : nullptr;
	const FVector E = M ? FVector(M->GetBounds().BoxExtent) : FVector(100.f);
	const float R = FMath::Max(E.X, E.Y) * Scale + 80.f;
	const FVector P = Foot();
	return FBox2D(FVector2D(P.X - R, P.Y - R), FVector2D(P.X + R, P.Y + R));
}

void AVLTree::ShowWork(float Frac)
{
	if (bFalling || Away.IsNearlyZero())
	{
		return;
	}
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Away).GetSafeNormal();
	SetActorRotation(FQuat(Axis, FMath::DegreesToRadians(WorkLean * FMath::Clamp(Frac, 0.f, 1.f))) * Base.GetRotation());
}

void AVLTree::Fell(const FVector& InAway)
{
	if (bFalling)
	{
		return;
	}
	bFalling = true;
	FallClock = 0.f;
	Away = InAway.GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		const float A = FMath::FRand() * 2.f * PI;
		Away = FVector(FMath::Cos(A), FMath::Sin(A), 0.f);
	}
	SetActorEnableCollision(false);         // (nothing is stopped by it from the first moment)
	SetActorTickEnabled(true);
}

void AVLTree::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bFalling)
	{
		SetActorTickEnabled(false);
		return;
	}
	FallClock += DeltaSeconds;
	const float T = FMath::Clamp(FallClock / FallSeconds, 0.f, 1.f);
	// slow to start, then faster (as a tree goes over); the last part of the way it sinks into the ground
	const float Angle = FallDegrees * FMath::Min(1.f, T * T * 1.15f);
	const float Sink = T > 0.6f ? Tall() * 0.35f * FMath::Square((T - 0.6f) / 0.4f) : 0.f;
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Away).GetSafeNormal();
	SetActorLocationAndRotation(Base.GetLocation() - FVector(0.f, 0.f, Sink), FQuat(Axis, FMath::DegreesToRadians(Angle)) * Base.GetRotation());
	if (T >= 1.f)
	{
		// down: the crown's dust where it lies, a thud, and it is gone
		const float H = Tall();
		const FVector Lies = Foot() + Away * H * 0.55f;
		if (AVLForest* F = Forest.Get())
		{
			F->Poof({ FVector4(Lies.X, Lies.Y, Lies.Z, H * 0.35f), FVector4(Foot().X + Away.X * H * 0.25f, Foot().Y + Away.Y * H * 0.25f, Foot().Z, H * 0.2f) });
		}
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->PlayAt(TEXT("S_BuildingCollapse"), Lies, 0.22f, 5000.f, 0.2f);
		}
		bFalling = false;
		Destroy();
	}
}

// ------------------------------------------------------------------------------------------------ the subsystem

UVLTrees* UVLTrees::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLTrees>() : nullptr;
}

bool UVLTrees::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLTrees::Deinitialize()
{
	Picks.Reset();
	Taken.Reset();
	Cleared.Reset();
	Super::Deinitialize();
}

float UVLTrees::ClearSeconds(TCHAR Kind, float Scale)
{
	// (the owner's defaults, 2026-12-02: D 6 s, C 8 s, A and B 12 s with one Builder, by the tree's size)
	const float Base = Kind == TEXT('D') ? 6.f : (Kind == TEXT('C') ? 8.f : 12.f);
	return Base * FMath::Clamp(Scale, 0.3f, 3.f);
}

bool UVLTrees::IsTree(const AActor* Actor)
{
	const AVLTree* T = Cast<AVLTree>(Actor);
	return T && T->IsStanding();
}

void UVLTrees::RefreshPicks()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	int32 Count = 0;
	for (TActorIterator<AVLForest> It(World); It; ++It)
	{
		for (const FVLForestKind& K : It->Kinds)
		{
			Count += K.Part == EVLForestPart::Trunk && K.Component ? K.Component->GetInstanceCount() : 0;
		}
	}
	if (Count == PickedCount)
	{
		return;
	}
	PickedCount = Count;
	Picks.Reset(Count);
	for (TActorIterator<AVLForest> It(World); It; ++It)
	{
		AVLForest* F = *It;
		for (int32 k = 0; k < F->Kinds.Num(); ++k)
		{
			const FVLForestKind& K = F->Kinds[k];
			const UStaticMesh* TM = K.Component ? K.Component->GetStaticMesh() : nullptr;
			if (K.Part != EVLForestPart::Trunk || !TM)
			{
				continue;
			}
			// its crown: the _Leaves of the same tree (SM_Tree2_<k>_Trunk -> SM_Tree2_<k>_Leaves)
			const FString CrownName = TM->GetName().Replace(TEXT("_Trunk"), TEXT("_Leaves"));
			int32 CrownKind = INDEX_NONE;
			for (int32 c = 0; c < F->Kinds.Num(); ++c)
			{
				const FVLForestKind& CK = F->Kinds[c];
				if (CK.Part == EVLForestPart::Crown && CK.Component && CK.Component->GetStaticMesh() && CK.Component->GetStaticMesh()->GetName() == CrownName)
				{
					CrownKind = c;
					break;
				}
			}
			const UStaticMesh* CM = CrownKind != INDEX_NONE ? F->Kinds[CrownKind].Component->GetStaticMesh() : nullptr;
			const FBox TrunkLocal = TM->GetBoundingBox();
			const FBox CrownLocal = CM ? CrownPickBox(CM->GetBoundingBox()) : FBox(ForceInit);
			const TCHAR Kind = KindOf(TM, K.Reach);
			for (int32 i = 0, n = K.Component->GetInstanceCount(); i < n; ++i)
			{
				FTransform T;
				if (!K.Component->GetInstanceTransform(i, T, true))
				{
					continue;
				}
				FPick& P = Picks.AddDefaulted_GetRef();
				P.Forest = F;
				P.TrunkKind = k;
				P.CrownKind = CrownKind;
				P.Foot = T.GetLocation();
				P.Scale = T.GetScale3D().X;
				P.Kind = Kind;
				P.TrunkBox = TrunkLocal.TransformBy(T);
				P.CrownBox = CM ? CrownLocal.TransformBy(T) : FBox(ForceInit);
			}
		}
	}
}

bool UVLTrees::PickOnRay(const FVector& Origin, const FVector& Dir, float MaxT, FHit& Out)
{
	RefreshPicks();
	float Best = MaxT;
	Out = FHit();
	for (int32 i = 0; i < Picks.Num(); ++i)
	{
		const FPick& P = Picks[i];
		float T = 0.f;
		if ((RayBox(Origin, Dir, P.TrunkBox, Best, T) && T < Best) || (RayBox(Origin, Dir, P.CrownBox, Best, T) && T < Best))
		{
			Best = T;
			Out = FHit();
			Out.Pick = i;
			Out.Foot = P.Foot;
			Out.Scale = P.Scale;
			Out.Kind = P.Kind;
		}
	}
	for (const TWeakObjectPtr<AVLTree>& W : Taken)
	{
		AVLTree* Tr = W.Get();
		if (!IsTree(Tr))
		{
			continue;
		}
		float T = 0.f;
		const FBox CB = Tr->Crown->GetStaticMesh() ? CrownPickBox(Tr->Crown->GetStaticMesh()->GetBoundingBox()).TransformBy(Tr->GetActorTransform()) : FBox(ForceInit);
		if ((RayBox(Origin, Dir, Tr->Trunk->Bounds.GetBox(), Best, T) && T < Best) || (RayBox(Origin, Dir, CB, Best, T) && T < Best))
		{
			Best = T;
			Out = FHit();
			Out.Tree = Tr;
			Out.Foot = Tr->Foot();
			Out.Scale = Tr->Scale;
			Out.Kind = Tr->Kind;
		}
	}
	return Out.IsValid();
}

bool UVLTrees::PickNear(const FVector& Point, float Radius, FHit& Out)
{
	RefreshPicks();
	float Best = Radius * Radius;
	Out = FHit();
	for (int32 i = 0; i < Picks.Num(); ++i)
	{
		const float D = FVector::DistSquared2D(Picks[i].Foot, Point);
		if (D <= Best)
		{
			Best = D;
			Out = FHit();
			Out.Pick = i;
			Out.Foot = Picks[i].Foot;
			Out.Scale = Picks[i].Scale;
			Out.Kind = Picks[i].Kind;
		}
	}
	for (const TWeakObjectPtr<AVLTree>& W : Taken)
	{
		AVLTree* Tr = W.Get();
		if (IsTree(Tr) && FVector::DistSquared2D(Tr->Foot(), Point) <= Best)
		{
			Best = FVector::DistSquared2D(Tr->Foot(), Point);
			Out = FHit();
			Out.Tree = Tr;
			Out.Foot = Tr->Foot();
			Out.Scale = Tr->Scale;
			Out.Kind = Tr->Kind;
		}
	}
	return Out.IsValid();
}

AVLTree* UVLTrees::Take(const FHit& Hit)
{
	if (Hit.Tree)
	{
		return IsTree(Hit.Tree) ? Hit.Tree : nullptr;
	}
	UWorld* World = GetWorld();
	if (!World || !Picks.IsValidIndex(Hit.Pick))
	{
		return nullptr;
	}
	const FPick P = Picks[Hit.Pick];
	AVLForest* F = P.Forest.Get();
	if (!F || !F->Kinds.IsValidIndex(P.TrunkKind))
	{
		return nullptr;
	}
	UHierarchicalInstancedStaticMeshComponent* TC = F->Kinds[P.TrunkKind].Component;
	UHierarchicalInstancedStaticMeshComponent* CC = F->Kinds.IsValidIndex(P.CrownKind) ? F->Kinds[P.CrownKind].Component.Get() : nullptr;
	const int32 Ti = InstanceAt(TC, P.Foot);
	FTransform T;
	if (Ti == INDEX_NONE || !TC->GetInstanceTransform(Ti, T, true))
	{
		PickedCount = INDEX_NONE;          // (gone meanwhile: read the forest again next time)
		return nullptr;
	}
	const int32 Ci = InstanceAt(CC, P.Foot);
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags |= RF_Transient;
	AVLTree* Tree = World->SpawnActor<AVLTree>(AVLTree::StaticClass(), T, SP);
	if (!Tree)
	{
		return nullptr;
	}
	Tree->Setup(F, TC, Ci != INDEX_NONE ? CC : nullptr, T, F->Kinds[P.TrunkKind].Reach, P.Kind);
	// the instances go in the same frame the actor comes: nothing flickers, the trunk's collision never lapses
	TC->RemoveInstance(Ti);
	if (Ci != INDEX_NONE)
	{
		CC->RemoveInstance(Ci);
	}
	Taken.Add(Tree);
	PickedCount = INDEX_NONE;
	UE_LOG(LogSovereignRealms, Log, TEXT("trees: %s (kind %c, scale %.2f) at (%.0f, %.0f, %.0f) taken out of the forest: %.1f s with one Builder"),
		*Tree->GetName(), Tree->Kind, Tree->Scale, T.GetLocation().X, T.GetLocation().Y, T.GetLocation().Z, Tree->Seconds);
	return Tree;
}

AVLTree* UVLTrees::FindTree(const FVector& Foot)
{
	FHit H;
	return PickNear(Foot, 40.f, H) ? Take(H) : nullptr;
}

float UVLTrees::DistanceTo(const AActor* Actor, const FVector& From, FVector* OutPoint)
{
	const AVLTree* Tree = Cast<AVLTree>(Actor);
	const UStaticMesh* M = Tree && Tree->Trunk ? Tree->Trunk->GetStaticMesh() : nullptr;
	if (!M)
	{
		return TNumericLimits<float>::Max();
	}
	// its trunk: a round post about the foot (the trunk mesh's box holds its roots and its first branches: a third of it)
	const FVector E = FVector(M->GetBounds().BoxExtent);
	const float R = FMath::Clamp(FMath::Min(E.X, E.Y) * Tree->Scale * 0.35f, 20.f, 90.f);
	const FVector Foot = Tree->Foot();
	FVector Out = (From - Foot).GetSafeNormal2D();
	if (Out.IsNearlyZero())
	{
		Out = FVector::ForwardVector;
	}
	if (OutPoint)
	{
		*OutPoint = FVector(Foot.X + Out.X * R, Foot.Y + Out.Y * R, Foot.Z);
	}
	return FMath::Max(0.f, float(FVector::Dist2D(From, Foot)) - R);
}

bool UVLTrees::OrderClear(const TArray<AVLKing*>& Units, const FVector& Foot, bool bQueue)
{
	const TArray<AVLKing*> Builders = Units.FilterByPredicate([](const AVLKing* U) { return U && U->IsAlive() && UVLBuilderWork::IsBuilder(U); });
	if (Builders.Num() == 0)
	{
		return false;
	}
	if (VLNet::IsClient(this))
	{
		// the joining player's game: the host sends the Builders (the tree by where its trunk stands)
		VLNet::SendOrder(this, EVLNetOrder::ClearTree, Builders, nullptr, Foot, false, bQueue);
		return true;
	}
	AVLTree* Tree = FindTree(Foot);
	if (!Tree)
	{
		return false;
	}
	int32 Sent = 0;
	for (AVLKing* U : Builders)
	{
		UVLBuilderWork* W = UVLBuilderWork::For(U);
		if (!W)
		{
			continue;
		}
		if (bQueue)
		{
			UVLBuilderWork::FTask T;
			T.Building = Tree;
			W->QueueTask(T);            // Shift: on the end of its queue (as a rock, UVLRocks::OrderClear)
		}
		else
		{
			if (UVLCommand* Command = UVLCommand::Get(this))
			{
				Command->StopAttack(U);
			}
			U->ClearQueue();
			W->Begin(Tree, true);
		}
		++Sent;
	}
	if (Sent > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("trees: %d Builder(s) sent to fell %s (kind %c, %.1f s with one)%s"), Sent, *Tree->GetName(), Tree->Kind, Tree->Seconds, bQueue ? TEXT(" (queued)") : TEXT(""));
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->Play2D(TEXT("S_UIClick"), 0.35f);
		}
	}
	return Sent > 0;
}

bool UVLTrees::AddWork(AActor* Actor, const AVLKing* Builder, float Dt)
{
	AVLTree* Tree = Cast<AVLTree>(Actor);
	if (!IsTree(Tree))
	{
		return false;
	}
	if (Tree->Done <= 0.f && Dt > 0.f && Tree->InFrame == 0 && Tree->Frame == 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("trees: work starts on %s"), *Tree->GetName());
	}
	if (Tree->Away.IsNearlyZero() && Builder)
	{
		Tree->Away = (Tree->Foot() - Builder->GetActorLocation()).GetSafeNormal2D();     // (it falls away from the first at it)
	}
	// each Builder at it adds a share (VLBuild::ExtraSpeed beyond the first), up to VLBuild::PerBuilding of them
	if (Tree->Frame != GFrameCounter)
	{
		Tree->Frame = GFrameCounter;
		Tree->InFrame = 0;
	}
	if (Tree->InFrame >= VLBuild::PerBuilding)
	{
		return false;
	}
	Tree->Done += Dt * (Tree->InFrame == 0 ? 1.f : VLBuild::ExtraSpeed);
	++Tree->InFrame;
	Tree->NextChips -= Dt;
	if (Tree->NextChips <= 0.f && Dt > 0.f)
	{
		Tree->NextChips = 0.55f;
		if (AVLForest* F = Tree->Forest.Get())
		{
			const FVector P = Tree->Foot();
			F->Poof({ FVector4(P.X, P.Y, P.Z + 40.f, 140.f) }, 3);       // (chips and dust off the trunk)
		}
	}
	if (Tree->Done >= Tree->Seconds)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("trees: %s felled by %s"), *Tree->GetName(), Builder ? *Builder->GetDisplayName() : TEXT("?"));
		Clear(Tree);
		return true;
	}
	Tree->ShowWork(Tree->Done / Tree->Seconds);
	return false;
}

void UVLTrees::GetWork(TArray<FWorkView>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<AVLTree>& W : Taken)
	{
		AVLTree* Tree = W.Get();
		if (!IsTree(Tree))
		{
			continue;
		}
		FWorkView& V = Out.AddDefaulted_GetRef();
		V.Tree = Tree;
		V.Frac = FMath::Clamp(Tree->Done / FMath::Max(Tree->Seconds, 0.1f), 0.f, 1.f);
		V.Builders = GFrameCounter - Tree->Frame <= 2 ? Tree->InFrame : 0;      // (worked this frame or the last)
	}
}

void UVLTrees::Clear(AVLTree* Tree, bool bQuiet, FBox2D* OutChanged)
{
	if (!IsTree(Tree))
	{
		return;
	}
	const FVector Foot = Tree->Foot();
	if (AVLPlayerController* Remote = VLNet::RemoteController(this))
	{
		Remote->ClientTreeCleared(Foot);        // (multiplayer, the host: it falls in the joining player's game too)
	}
	Cleared.Add(Foot);
	Taken.Remove(Tree);
	const FBox2D Ground = Tree->Ground();
	if (OutChanged)
	{
		*OutChanged = Ground;
	}
	if (bQuiet)
	{
		Tree->SetActorEnableCollision(false);
		Tree->Destroy();
		return;
	}
	Tree->Fell(Tree->Away);
	if (AVLForest* F = Tree->Forest.Get())
	{
		F->Poof({ FVector4(Foot.X, Foot.Y, Foot.Z, Tree->Tall() * 0.5f) }, 8);
	}
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->PlayAt(TEXT("S_ArrowHitWood"), Foot + FVector(0.f, 0.f, 100.f), 0.6f, 5000.f, 0.05f);
	}
	// the ground it stood on can be walked and built on again (its trunk stops nothing now)
	int32 Cells = 0, Walkable = 0;
	if (!OutChanged)
	{
		if (UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->IsBuilt())
		{
			Cells = Grid->RebuildArea(Ground);
			Walkable = Grid->NodeAt(Foot, 150.f) != INDEX_NONE ? 1 : 0;
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("trees: %s falls at (%.0f, %.0f); grid: %d cell(s) sampled again, walkable where it stood: %s"),
		*Tree->GetName(), Foot.X, Foot.Y, Cells, Walkable ? TEXT("yes") : TEXT("no"));
}

bool UVLTrees::ClearAt(const FVector& Foot, bool bQuiet, FBox2D* OutChanged)
{
	if (AVLTree* Tree = FindTree(Foot))
	{
		Clear(Tree, bQuiet, OutChanged);
		return true;
	}
	Cleared.Add(Foot);          // (not there: cleared for a building meanwhile, say; kept so a save still says so)
	return false;
}

void UVLTrees::SaveTo(TArray<FVector>& OutCleared, TArray<FVector>& OutWorkAt, TArray<float>& OutWork) const
{
	OutCleared = Cleared;
	OutWorkAt.Reset();
	OutWork.Reset();
	for (const TWeakObjectPtr<AVLTree>& W : Taken)
	{
		if (const AVLTree* Tree = W.Get(); IsTree(Tree) && Tree->Done > 0.f)
		{
			OutWorkAt.Add(Tree->Foot());
			OutWork.Add(Tree->Done);
		}
	}
}

void UVLTrees::RestoreFrom(const TArray<FVector>& InCleared, const TArray<FVector>& WorkAt, const TArray<float>& InWork, TArray<FBox2D>& OutChanged)
{
	if (InCleared.Num() == 0 && WorkAt.Num() == 0)
	{
		return;
	}
	int32 Gone = 0, Worked = 0;
	for (const FVector& Foot : InCleared)
	{
		FBox2D Box(ForceInit);
		if (ClearAt(Foot, true, &Box))
		{
			OutChanged.Add(Box);
			++Gone;
		}
	}
	for (int32 i = 0; i < WorkAt.Num() && i < InWork.Num(); ++i)
	{
		if (AVLTree* Tree = InWork[i] > 0.f ? FindTree(WorkAt[i]) : nullptr)
		{
			Tree->Done = FMath::Min(InWork[i], Tree->Seconds - 0.1f);
			++Worked;
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("load: %d tree(s) felled, %d with work on them"), Gone, Worked);
}

int32 UVLTrees::NumStanding()
{
	RefreshPicks();
	int32 N = Picks.Num();
	for (const TWeakObjectPtr<AVLTree>& W : Taken)
	{
		N += IsTree(W.Get()) ? 1 : 0;
	}
	return N;
}

void UVLTrees::LogStatus()
{
	TArray<FWorkView> Works;
	GetWork(Works);
	UE_LOG(LogSovereignRealms, Log, TEXT("vl.Trees: %d standing, %d felled by Builders, %d taken out (ordered or at work)"), NumStanding(), Cleared.Num(), Works.Num());
	for (const FWorkView& V : Works)
	{
		const AVLTree* T = Cast<AVLTree>(V.Tree);
		UE_LOG(LogSovereignRealms, Log, TEXT("  %s kind %c at (%.0f, %.0f): %.1f of %.1f s, %d Builder(s) at it"), *T->GetName(), T->Kind, T->Foot().X, T->Foot().Y, T->Done, T->Seconds, V.Builders);
	}
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdTrees(TEXT("vl.Trees"),
		TEXT("vl.Trees [clear | near | order [N] [queue]]: the forest's trees (standing, felled by Builders, at work); clear: the one nearest the played unit falls now; near: log the nearest; "
			"order: the player's Builders (N: the first N of them) go and fell the nearest to the played unit (queue: on the end of their queues)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLTrees* Trees = UVLTrees::Get(World);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			const AActor* Me = PC ? PC->GetPawn() : nullptr;
			if (!Trees)
			{
				return;
			}
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (Verb.IsEmpty() || !Me)
			{
				Trees->LogStatus();
				return;
			}
			UVLTrees::FHit H;
			if (!Trees->PickNear(Me->GetActorLocation(), 1.0e7f, H))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Trees: no tree on this map"));
				return;
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.Trees %s: kind %c, scale %.2f at (%.0f, %.0f, %.0f), %.0f m away, %.1f s with one Builder"), *Verb, H.Kind, H.Scale,
				H.Foot.X, H.Foot.Y, H.Foot.Z, FVector::Dist2D(H.Foot, Me->GetActorLocation()) / 100.f, UVLTrees::ClearSeconds(H.Kind, H.Scale));
			if (Verb == TEXT("clear"))
			{
				Trees->Clear(Trees->Take(H));
			}
			else if (Verb == TEXT("order"))
			{
				TArray<AVLKing*> Builders;
				if (UVLConstruction* C = UVLConstruction::Get(World))
				{
					C->GetBuilders(UVLBattle::Mine(), Builders);
				}
				// (order N: only the first N of them; queue: on the end of their queues)
				const bool bQueue = Args.ContainsByPredicate([](const FString& A) { return A.Equals(TEXT("queue"), ESearchCase::IgnoreCase); });
				if (Args.Num() > 1 && Args[1].IsNumeric() && Builders.Num() > FCString::Atoi(*Args[1]))
				{
					Builders.SetNum(FMath::Max(0, FCString::Atoi(*Args[1])));
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Trees order: %d Builder(s) -> %s"), Builders.Num(), Trees->OrderClear(Builders, H.Foot, bQueue) ? TEXT("sent") : TEXT("none sent"));
			}
		}));
}
