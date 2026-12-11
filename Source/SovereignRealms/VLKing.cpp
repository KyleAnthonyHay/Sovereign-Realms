#include "VLKing.h"
#include "SovereignRealms.h"
#include "VLCharacterData.h"
#include "VLPartMesh.h"
#include "VLUnitInstancer.h"
#include "VLHUD.h"
#include "VLDevTools.h"
#include "VLPreview.h"
#include "VLGraphics.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLGameMode.h"
#include "VLGrid.h"
#include "VLWading.h"
#include "VLFog.h"
#include "VLGalleon.h"
#include "VLTroopShip.h"
#include "VLCommand.h"
#include "AIController.h"
#include "VLPlayerController.h"
#include "VLFootDust.h"
#include "VLRocks.h"
#include "VLTrees.h"
#include "VLSwordsmanCombat.h"
#include "VLBattle.h"
#include "VLTroop.h"
#include "VLConstruction.h"
#include "VLNet.h"
#include "VLMovement.h"
#include "Camera/CameraActor.h"
#include "Components/SkeletalMeshComponent.h"      // (these four: the file also builds on its own, outside the unity blob)
#include "Engine/Engine.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/Package.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/DamageEvents.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"

bool VLRigLodOn();      // (VLKingRig.cpp: vl.Opt.RigLOD, vl.Opt.UnitGI)
bool VLUnitGI();

namespace
{
	const float DrawSeconds = 0.5f;
	const float GuardSeconds = 1.f;    // the battle stance lasts this long after the last swing
	const float SheatheAfter = 4.f;    // drawn but resting this long, he puts it away

	float Smooth(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}
}

AVLKing::AVLKing(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UVLWadeMovement>(ACharacter::CharacterMovementComponentName))     // (UVLWadeMovement is a UVLMovement: the pace goes with each move online, VLMovement.h; slower in water, VLWading.h)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;        // (paused, only the menu's input is read: Tick)
	Data = TSoftObjectPtr<UVLCharacterData>(FSoftObjectPath(TEXT("/Game/Voxel/King/DA_King.DA_King")));
	// whoever the player is not controlling walks to orders under an AI controller (troops get one when spawned)
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::Disabled;

	// Multiplayer (VLNet.h): a unit replicates, with the engine's replicated movement. A battle has hundreds, so each
	// is sent ten times a second at most, and the engine lowers that by itself for one that is not changing (adaptive
	// net update frequency, down to twice a second); the joining game's movement component carries it on between
	// updates. Every unit is always relevant: the minimap and the fog of war need them all. The unit a player plays is
	// sent more often (PossessedBy). None of this does anything in a single-player game.
	bReplicates = true;
	SetReplicatingMovement(true);
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(10.f);
	SetMinNetUpdateFrequency(2.f);
	NetPriority = 1.f;

	// what the voxel materials (MI_Vox_<slot>) sound like underfoot
	for (const TCHAR* Slot : { TEXT("grass"), TEXT("grass_side"), TEXT("dirt"), TEXT("moss"), TEXT("leaves"), TEXT("hay"), TEXT("wheat"), TEXT("wheat_top"), TEXT("wool"), TEXT("cloth") })
	{
		FootstepSurfaces.Add(Slot, EVLStepSurface::Dirt);
	}
	for (const TCHAR* Slot : { TEXT("stone"), TEXT("stone_mossy"), TEXT("cobble"), TEXT("gravel"), TEXT("brick"), TEXT("plaster"), TEXT("ore"), TEXT("metal"), TEXT("gold"), TEXT("roof") })
	{
		FootstepSurfaces.Add(Slot, EVLStepSurface::Cement);
	}
	for (const TCHAR* Slot : { TEXT("plank"), TEXT("beam"), TEXT("beam_v"), TEXT("bark"), TEXT("log_end") })
	{
		FootstepSurfaces.Add(Slot, EVLStepSurface::Wood);
	}

	GetCapsuleComponent()->InitCapsuleSize(40.f, 85.f);
	bUseControllerRotationYaw = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 620.f, 0.f);
	Move->MaxWalkSpeed = WalkSpeed;
	Move->MaxAcceleration = 2400.f;
	Move->BrakingDecelerationWalking = 2400.f;
	Move->GroundFriction = 8.f;
	Move->MaxStepHeight = 58.f;                 // a 50 cm block is a step, as in any block world
	Move->SetWalkableFloorAngle(50.f);
	Move->JumpZVelocity = VLRules::HeroJumpZ;       // (a hero: King David; AVLTroop lowers it to VLRules::TroopJumpZ)
	Move->AirControl = 0.9f;                    // steer in the air: turn and change direction mid-jump
	Move->AirControlBoostMultiplier = 2.f;
	Move->FallingLateralFriction = 0.5f;        // a change of direction in the air takes hold quickly
	Move->GravityScale = 1.6f;
	Move->bUseFlatBaseForFloorChecks = true;    // a round capsule bottom slides off block edges
	Move->PerchRadiusThreshold = 0.f;
	// (Windows pass, batch 1) A unit standing still keeps the floor it found instead of sweeping for it again every
	// frame: the engine looks again by itself when the unit moves or is teleported, and when what it stands on is
	// movable, loses its collision or is destroyed (UCharacterMovementComponent::FindFloor).
	Move->bAlwaysCheckFloor = false;
	// nothing in this world simulates physics: no downward force on the floor, no push from overlapping bodies
	Move->bEnablePhysicsInteraction = false;
	// nothing listens to the capsule's overlaps (the game has no triggers): its sweeps need not gather them
	GetCapsuleComponent()->SetGenerateOverlapEvents(false);

	Figure = CreateDefaultSubobject<USceneComponent>(TEXT("Figure"));
	Figure->SetupAttachment(GetCapsuleComponent());

	Dust = CreateDefaultSubobject<UVLFootDust>(TEXT("Dust"));
	Dust->SetupAttachment(GetCapsuleComponent());

	// (the spring arm and the cameras: only on a pawn the player controls, EnsureCameraRig)

	if (USkeletalMeshComponent* Skel = GetMesh())
	{
		Skel->SetVisibility(false);
		Skel->PrimaryComponentTick.bStartWithTickEnabled = false;      // (registering turned a tick switched off here back on)
		Skel->SetUsingAbsoluteLocation(true);       // (and it need not be moved with the capsule: there is nothing of it)
		Skel->SetUsingAbsoluteRotation(true);
		Skel->SetUsingAbsoluteScale(true);
		Skel->SetComponentTickEnabled(false);
	}
}

void AVLKing::BeginPlay()
{
	Super::BeginPlay();
	// the camera angle: Battlefield (shallow) for a new player (the owner, 2026-11-24); the player's own is kept
	int32 Saved = 2;
	if (GConfig)
	{
		GConfig->GetInt(TEXT("SovereignRealms.Camera"), TEXT("CameraAngle"), Saved, GGameUserSettingsIni);
	}
	CameraAngle = FMath::Clamp(Saved, 0, 2);
	int32 SavedInvert = 0;
	if (GConfig && GConfig->GetInt(TEXT("SovereignRealms.Camera"), TEXT("LookInvertV2"), SavedInvert, GGameUserSettingsIni))
	{
		LookInvert = FMath::Clamp(SavedInvert, 0, 3);
	}
	float SavedSpeed = 0.f;
	if (GConfig && GConfig->GetFloat(TEXT("SovereignRealms.Camera"), TEXT("LookSpeed"), SavedSpeed, GGameUserSettingsIni) && SavedSpeed > 0.f)
	{
		LookSpeedSetting = FMath::Clamp(SavedSpeed, 0.1f, 2.f);
	}
	if (IsNetCopy() && bTroop)
	{
		// the joining game's copy of a troop: its kind arrived with it, its character data follows from that
		Data = AVLTroop::DataFor(UnitKind);
		CachedKind = EVLUnitKind::Unknown;
		CachedRules = nullptr;
	}
	MaxHealth = VLRules::Troop(UnitKind).Health;          // the rules for its kind (UVLBattle)
	BuildFigure();
	Post = GetFeet();
	if (KindId() == EVLUnitKind::Builder)
	{
		Stance = EVLStance::Hold;       // a Builder holds its ground by default (the owner, 2026-12-10); a save keeps its own
	}
	// look the way the postcard does
	for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("Postcard")))
		{
			CamYaw = It->GetActorRotation().Yaw;
			break;
		}
	}
	HomeYaw = OverviewYaw = CamYaw;
	OverviewFocus = FVector(0.f, 0.f, 0.f);
	if (USkeletalMeshComponent* Skel = GetMesh())
	{
		Skel->SetComponentTickEnabled(false);       // hidden, with no mesh: nothing to animate
	}
	if (!bTroop || IsJonathan())
	{
		// King David's pace (VLRules; a troop's 420 / 760 now, it was 520 / 950). A pace other than the figure's own is
		// half a longer stride and half a quicker step, so the feet stay planted (StrideScale); he gets up to speed,
		// brakes and is trailed by the camera in the same time and distance as before (at a troop's pace: 1, as is).
		// (Jonathan, the second hero, has a pace of his own the same way: 520 / 1000, VLRules::Jonathan*)
		const VLRules::FTroop& Rules = VLRules::Troop(UnitKind);
		if (Rules.WalkSpeed > 0.f)
		{
			const float Was = WalkSpeed, WasRun = RunSpeed;
			WalkSpeed = Rules.WalkSpeed;
			RunSpeed = FMath::Max(Rules.RunSpeed, Rules.WalkSpeed);
			StrideScale = FMath::Sqrt(WalkSpeed / FMath::Max(Was, 1.f));
			const float Quicker = RunSpeed / FMath::Max(WasRun, 1.f);
			GetCharacterMovement()->MaxAcceleration *= Quicker;
			GetCharacterMovement()->BrakingDecelerationWalking *= Quicker;
			BoomLagScale = Quicker;
			if (Boom)
			{
				Boom->CameraLagSpeed = 7.f * BoomLagScale;
			}
		}
	}
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		EnsureCameraRig();
		Camera->SetFieldOfView(CameraFOV);
		PC->SetControlRotation(FRotator(HeroPitch(Zoom), CamYaw, 0.f));
		// the pointer stays visible and is never locked to the window
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = true;
		PC->PlayerCameraManager->ViewPitchMin = -80.f;
		PC->PlayerCameraManager->ViewPitchMax = 10.f;
	}
	UpdateOverviewCamera(0.f, true);        // (the overview camera itself: EnsureCameraRig, for the player's pawn only)
	RigRegister(true);
}

namespace
{
	/** The enemy's twin of a unit material, or null: "<name>_Enemy" beside it (MI_King_paint_Enemy, MI_King_sway_Enemy:
	 *  TeamMix 1, which turns the green cloth red; Tools/ue/import_king.py makes them). Shared by every enemy unit. */
	UMaterialInterface* VLEnemyTwin(const UMaterialInterface* Base)
	{
		static TMap<FName, TWeakObjectPtr<UMaterialInterface>> Twins;
		static TSet<FName> Missing;
		if (!Base)
		{
			return nullptr;
		}
		const FString Package = Base->GetOutermost()->GetName() + TEXT("_Enemy");
		const FName Key(*Package);
		if (Missing.Contains(Key))
		{
			return nullptr;
		}
		if (const TWeakObjectPtr<UMaterialInterface>* Found = Twins.Find(Key); Found && Found->IsValid())
		{
			return Found->Get();
		}
		UMaterialInterface* Twin = FPackageName::DoesPackageExist(Package)
			? LoadObject<UMaterialInterface>(nullptr, *(Package + TEXT(".") + Base->GetName() + TEXT("_Enemy"))) : nullptr;
		if (Twin)
		{
			Twins.Add(Key, Twin);
		}
		else
		{
			Missing.Add(Key);
		}
		return Twin;
	}

	/** A part's look by its side. Every unit writes custom depth, with its side in the stencil: 1 the player's (which
	 *  M_Silhouette shows through trees and buildings), 2 the enemy's (never shown; but, being in the custom depth, a
	 *  unit standing in front of another does not bring the silhouette out). The enemy's cloth is red. */
	void VLTeamLook(UStaticMeshComponent* Mesh, int32 Team, bool bDepth, bool bAmbient = false, bool bNoOutline = false)
	{
		const bool bEnemy = Team != 0;
		Mesh->SetRenderCustomDepth(bDepth);          // (off behind the title screen and far from the camera: AVLKing::RigLate)
		// (a figure of the scenery: 2, never shown through walls; so too a tower's own archer, who never leaves it)
		Mesh->SetCustomDepthStencilValue(Team != UVLBattle::Mine() || bNoOutline ? 2 : 1);        // (shown through walls: this game's own player's)
		const UStaticMesh* Asset = Mesh->GetStaticMesh();
		for (int32 i = 0; Asset && i < Asset->GetStaticMaterials().Num(); ++i)
		{
			// (a figure of the scenery has no side: the farms' hands. One that has, a catapult tower's engine, wears it)
			Mesh->SetMaterial(i, bEnemy && (!bAmbient || Team > 0) ? VLEnemyTwin(Asset->GetMaterial(i)) : nullptr);      // (null: the mesh's own)
		}
	}
}

void AVLKing::ApplyPartLook(UStaticMeshComponent* Mesh, int32 InTeam)
{
	if (Mesh)
	{
		VLTeamLook(Mesh, InTeam, false, false, true);
	}
}

void AVLKing::RefreshSilhouette()
{
	for (UStaticMeshComponent* PartMesh : Meshes)
	{
		if (PartMesh)
		{
			VLTeamLook(PartMesh, Team, bDepthOn, bAmbient, bTowerGuard || bAboardLook);
		}
	}
	if (bRigInstanced)
	{
		bRigLookDirty = true;
	}
}

void AVLKing::BuildFigure()
{
	Loaded = Data.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("King: no character data at %s"), *Data.ToString());
		return;
	}
	const float Half = FMath::Max(Loaded->Height * 0.5f, Loaded->Radius);
	GetCapsuleComponent()->SetCapsuleSize(Loaded->Radius, Half);
	Figure->SetRelativeLocation(FVector(0.f, 0.f, -Half));
	// The joints live in character space (X forward, Y right); only the MESHES are turned to face forward. (Turning the
	// whole figure turned the joints with it: the limbs then swung sideways and sat in front of and behind the body.)
	Figure->SetRelativeRotation(FRotator::ZeroRotator);
	if (Boom)
	{
		Boom->SetRelativeLocation(FVector(0.f, 0.f, Half * 0.45f));
	}
	if (!IsNetCopy())
	{
		Health = MaxHealth;         // (multiplayer: a copy's health is the host's, which came with it)
	}

	// every part is a joint at its pivot, hung from its parent's joint (or from the figure), with its mesh on it
	TMap<FName, FVector> Pivot;
	for (const FVLPart& P : Loaded->Parts)
	{
		Pivot.Add(P.Name, P.Pivot);
	}
	for (const FVLPart& P : Loaded->Parts)
	{
		const FString Label = P.Name.ToString();
		USceneComponent* Parent = Figure;
		FVector Base = FVector::ZeroVector;
		if (!P.Parent.IsNone())
		{
			if (const TObjectPtr<USceneComponent>* Found = Joints.Find(P.Parent))
			{
				Parent = Found->Get();
				Base = Pivot[P.Parent];
			}
			else
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("King: part %s is listed before its parent %s"), *Label, *P.Parent.ToString());
			}
		}
		USceneComponent* Joint = NewObject<USceneComponent>(this, *FString::Printf(TEXT("Joint_%s"), *Label));
		Joint->SetupAttachment(Parent);
		Joint->SetRelativeLocation(P.Pivot - Base);
		Joint->RegisterComponent();
		Joints.Add(P.Name, Joint);
		// its node of the pose buffer (a parent is always listed before its children)
		const int32 NodeIndex = RigNodes.AddDefaulted();
		RigNodes[NodeIndex].Joint = Joint;
		RigNodes[NodeIndex].Parent = Parent == Figure ? RigFigure : RigIndex.FindRef(P.Parent);
		RigNodes[NodeIndex].RelLoc = P.Pivot - Base;
		RigIndex.Add(P.Name, NodeIndex);
		if (!P.Mesh)
		{
			continue;
		}
		UStaticMeshComponent* PartMesh = NewObject<UVLPartMeshComponent>(this, *FString::Printf(TEXT("Mesh_%s"), *Label));     // (never occlusion-queried: VLPartMesh.h)
		PartMesh->SetStaticMesh(P.Mesh);
		PartMesh->SetupAttachment(Joint);
		PartMesh->SetRelativeRotation(FRotator(0.f, Loaded->MeshYaw, 0.f));
		PartMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PartMesh->SetCastShadow(true);
		PartMesh->bCastContactShadow = true;
		PartMesh->bAffectDistanceFieldLighting = false;    // he moves every frame: keep him out of the global distance field
		bUnitGI = VLUnitGI();
		if (!bUnitGI)
		{
			// nor in Lumen's scene (a card capture for every part, every frame it moved) or the indirect lighting cache
			// (the project has no static lighting): a figure this small adds nothing to the bounce that can be seen
			PartMesh->bAffectDynamicIndirectLighting = false;
			PartMesh->IndirectLightingCacheQuality = ILCQ_Off;
		}
		VLTeamLook(PartMesh, Team, bDepthOn, bAmbient, bTowerGuard || bAboardLook);    // custom depth + stencil for M_Silhouette; the enemy's red cloth
		// (FP-15) Instanced troops keep PartMesh unregistered so FScene never allocates 7,000+ movable proxies or
		// 17,000+ uninstanced CustomDepth draws; player-controlled pawns register their parts directly.
		if (!UVLUnitInstancer::IsEnabled() || IsPlayerControlled())
		{
			PartMesh->RegisterComponent();
		}
		Meshes.Add(PartMesh);
		RigNodes[NodeIndex].Mesh = PartMesh;
		RigNodes[NodeIndex].MeshRot = FRotator(0.f, Loaded->MeshYaw, 0.f).Quaternion();
	}
	auto At = [&Pivot](const TCHAR* Name) { const FVector* V = Pivot.Find(Name); return V ? *V : FVector::ZeroVector; };
	Rig.Body = Part(TEXT("Body"));
	Rig.Chest = Part(TEXT("Chest"));
	Rig.Head = Part(TEXT("Head"));
	Rig.ArmL = Part(TEXT("ArmL"));
	Rig.ForeL = Part(TEXT("ForeL"));
	Rig.ArmR = Part(TEXT("ArmR"));
	Rig.ForeR = Part(TEXT("ForeR"));
	Rig.HandR = Part(TEXT("HandR"));
	Rig.LegL = Part(TEXT("LegL"));
	Rig.ShinL = Part(TEXT("ShinL"));
	Rig.LegR = Part(TEXT("LegR"));
	Rig.ShinR = Part(TEXT("ShinR"));
	SwordJoint = Part(TEXT("Sword"));                  // moved by hand each frame: in the scabbard, or with the fist
	const TCHAR* Weapon = TEXT("Sword");
	if (!SwordJoint && Part(TEXT("Hammer")))
	{
		SwordJoint = Part(TEXT("Hammer"));             // the Builder: its hammer is held and swung as a sword is
		Weapon = TEXT("Hammer");
	}
	Rig.iBody = RigFind(TEXT("Body"));
	Rig.iChest = RigFind(TEXT("Chest"));
	Rig.iHead = RigFind(TEXT("Head"));
	Rig.iArmL = RigFind(TEXT("ArmL"));
	Rig.iForeL = RigFind(TEXT("ForeL"));
	Rig.iArmR = RigFind(TEXT("ArmR"));
	Rig.iForeR = RigFind(TEXT("ForeR"));
	Rig.iHandR = RigFind(TEXT("HandR"));
	Rig.iLegL = RigFind(TEXT("LegL"));
	Rig.iShinL = RigFind(TEXT("ShinL"));
	Rig.iLegR = RigFind(TEXT("LegR"));
	Rig.iShinR = RigFind(TEXT("ShinR"));
	Rig.iSword = RigFind(Weapon);
	Rig.HipL = At(TEXT("LegL"));
	Rig.HipR = At(TEXT("LegR"));
	Rig.HipHeight = FMath::Max(20.f, Rig.HipL.Z);
	Rig.Thigh = FMath::Max(5.f, (At(TEXT("ShinL")) - Rig.HipL).Size());
	Rig.Shin = FMath::Max(5.f, At(TEXT("ShinL")).Z);
	Rig.ShoulderR = At(TEXT("ArmR")) - At(TEXT("Chest"));
	Rig.UpperR = At(TEXT("ForeR")) - At(TEXT("ArmR"));
	Rig.ForeVecR = At(TEXT("HandR")) - At(TEXT("ForeR"));
	Rig.ForeAxis = Rig.ForeVecR.GetSafeNormal(UE_SMALL_NUMBER, FVector(0.f, 0.f, -1.f));
	Rig.Blade = Loaded->SwordBladeDir.GetSafeNormal();
	Rig.GripOff = At(Weapon) - At(TEXT("HandR"));
	// the cape's panels, column by column from the yoke down
	CapeCols = FMath::Clamp(Loaded->CapeCols, 0, CapeMaxCols);
	CapeRows = FMath::Clamp(Loaded->CapeRows, 0, CapeMaxRows);
	for (int32 C = 0; C < CapeCols; ++C)
	{
		for (int32 R = 0; R < CapeRows; ++R)
		{
			FCapePanel& N = Cape[C][R];
			const FName Name(*FString::Printf(TEXT("Cape%d%d"), C, R));
			N.Joint = Part(Name);
			N.Node = RigFind(Name);
			FVector Down = (R + 1 < CapeRows ? At(*FString::Printf(TEXT("Cape%d%d"), C, R + 1)) : FVector::ZeroVector) - Pivot.FindRef(Name);
			if (R + 1 >= CapeRows)
			{
				Down = R > 0 ? (Pivot.FindRef(Name) - At(*FString::Printf(TEXT("Cape%d%d"), C, R - 1))) * 1.15f : FVector(-5.f, 0.f, -28.f);
			}
			N.Length = FMath::Max(5.f, FVector2D(Down.X, Down.Z).Size());
			N.Slope = FMath::RadiansToDegrees(FMath::Atan2(-Down.X, -Down.Z));     // it hangs a little away from him as modelled
		}
	}
	if (bFootDust && Dust && Loaded->DustMaterial)
	{
		Dust->Setup(Loaded->DustMaterial);
	}
	else if (Dust)
	{
		// (troops raise no dust: no pool of 40 cubes and no material of their own for each of them)
		Dust->DestroyComponent();
		Dust = nullptr;
		bFootDust = false;
	}
	if (Loaded->FlashMaterial)
	{
		FlashMID = UMaterialInstanceDynamic::Create(Loaded->FlashMaterial, this);
	}
	FigureRest = Figure->GetRelativeLocation();
	RigBuild();
	UE_LOG(LogSovereignRealms, Log, TEXT("King: %d parts, height %.0f, legs %.0f + %.0f, cape %d x %d, sword %s"), Loaded->Parts.Num(), Loaded->Height, Rig.Thigh, Rig.Shin,
		CapeCols, CapeRows, SwordJoint ? (Loaded->bHasSheath ? TEXT("with scabbard") : TEXT("in hand only")) : TEXT("none"));
}

USceneComponent* AVLKing::Part(FName Name) const
{
	const TObjectPtr<USceneComponent>* Found = Joints.Find(Name);
	return Found ? Found->Get() : nullptr;
}

FString AVLKing::GetSelectedName() const
{
	const AActor* A = Selected.Get();
	if (!A)
	{
		return FString();
	}
	if (const AVLKing* Unit = Cast<AVLKing>(A))
	{
		return Unit->DisplayName;
	}
	for (const FName& Tag : A->Tags)
	{
		const FString S = Tag.ToString();
		if (S.StartsWith(TEXT("Name:")))
		{
			return S.Mid(5);
		}
	}
	return A->GetName();
}

void AVLKing::SelectByName(const FString& Name)
{
	Selected = nullptr;
	UVLCommand* Command = UVLCommand::Get(this);
	if (Command)
	{
		Command->ClearSelection();
	}
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		if (Name.Equals(TEXT("king"), ESearchCase::IgnoreCase) ? !It->IsTroop() : It->DisplayName.Equals(Name, ESearchCase::IgnoreCase))
		{
			if (AVLTroopShip* Ship = AVLTroopShip::Of(*It))
			{
				Selected = Ship;        // (2026-12-01: nobody aboard a ship is selected; the ship he is on is)
				return;
			}
			Selected = *It;
			if (Command)
			{
				Command->Select({ *It });
			}
			return;
		}
	}
	const FName Tag(*(TEXT("Name:") + Name));
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(Tag))
		{
			Selected = *It;
			return;
		}
	}
}

void AVLKing::WalkTo(const FVector2D& Target, bool bRun)
{
	const FVector Ground(Target.X, Target.Y, GetFeet().Z);
	if (UVLCommand* Command = UVLCommand::Get(this))
	{
		Command->OrderMove({ this }, Ground, bRun, EVLFormation::Line);
	}
	else
	{
		FollowPath({ Ground }, bRun);
	}
}

FVector AVLKing::GetFeet() const
{
	return GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

void AVLKing::FollowPath(const TArray<FVector>& Points, bool bRun)
{
	bArriveTurn = false;        // (a new walk: the way it was to face at the end of the last is not this one's)
	Waypoints = Points;
	// (2026-12-03, the "Velocity contains NaN" ensure of the warm-ups: a path with a point that is not a number never
	// becomes a walk; the log says whose it was, so its maker can be found)
	for (const FVector& P : Points)
	{
		if (P.ContainsNaN())
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("NAN path: %s (%s) was given a path of %d point(s) with one that is not a number; it stands (its goal %s, at %s)"),
				*GetName(), *DisplayName, Points.Num(), *OrderGoal.ToString(), *GetActorLocation().ToString());
			Waypoints.Reset();
			break;
		}
	}
	// (2026-12-09) a route up or down a ledge (a hop of the path grid: made for those that jump, as a group's order or
	// one planned elsewhere is) for a unit that does not jump (the catapult): its own way there on foot
	if (Waypoints.Num() > 0 && !CanHop())
	{
		UVLGrid* Grid = UVLGrid::Get(this);
		TArray<FVector> OnFoot;
		if (Grid && Grid->IsBuilt() && Grid->NumHopJoins() > 0 && Grid->HasHop(GetFeet(), Waypoints)
			&& Grid->FindPath(GetFeet(), Waypoints.Last(), OnFoot, false) && OnFoot.Num() > 0)
		{
			Waypoints = MoveTemp(OnFoot);
		}
	}
	bAutoWalk = Waypoints.Num() > 0;
	if (bAutoWalk)
	{
		SetMovementAwake(true);
	}
	bAutoRun = bRun;
	PaceCap = 0.f;              // at its own pace, unless it is a march's (UVLCommand::OrderMove sets that after this)
	MarchId = 0;
	AutoTime = 0.f;
	ProgressTime = 0.f;
	ProgressAt = FVector2D(GetActorLocation());
	StuckCount = 0;
	Replans = 0;
	if (bAutoWalk)
	{
		OrderGoal = Waypoints.Last();
		AutoTarget = FVector2D(OrderGoal);
	}
	// On the march units pass through one another (kept apart by AutoSteer, as the main game's are by its own
	// separation): capsules that block each other jam a gate or the bridge when a whole group arrives at it.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, (bAutoWalk || bAmbient) ? ECR_Ignore : ECR_Block);
	if (IsRemotelyPlayed() && !bNetQuiet)
	{
		// the joining player plays this unit: its movement is that game's (predicted there), so the walk is walked
		// there too; that game says when it is over (AVLPlayerController::ServerOrderDone)
		if (AVLPlayerController* Remote = Cast<AVLPlayerController>(GetController()))
		{
			Remote->ClientFollowPath(this, Points, bRun);
		}
	}
}

void AVLKing::QueueLeg(const FVector& Slot, bool bRun)
{
	QueuedLegs.Add(Slot);
	QueuedRuns.Add(bRun);
}

void AVLKing::ClearQueue()
{
	QueuedLegs.Reset();
	QueuedRuns.Reset();
}

bool AVLKing::StartNextLeg()
{
	if (QueuedLegs.Num() == 0)
	{
		return false;
	}
	const FVector Slot = QueuedLegs[0];
	const bool bRun = QueuedRuns.IsValidIndex(0) ? QueuedRuns[0] : false;
	QueuedLegs.RemoveAt(0);
	if (QueuedRuns.Num() > 0)
	{
		QueuedRuns.RemoveAt(0);
	}
	TArray<FVector> Path;
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!(Grid && Grid->EnsureBuilt() && Grid->FindPath(GetFeet(), Slot, Path, CanHop()) && Path.Num() > 0))
	{
		Path = { Slot };
	}
	else if (FVector::DistSquared2D(Path.Last(), Slot) > 1.f)
	{
		Path.Add(Slot);
	}
	// a leg of its pathway is part of the march it was queued on: it keeps the march's pace
	const float Cap = PaceCap;
	const int32 March = MarchId;
	FollowPath(Path, bRun);
	PaceCap = Cap;
	MarchId = March;
	return true;
}

namespace
{
	TAutoConsoleVariable<int32> CVarMoveSleep(TEXT("vl.Opt.MoveSleep"), 1,
		TEXT("1: a unit standing with nothing to do (settled on a floor that does not move, no order) has its movement component switched off until it is asked to move, is put elsewhere or loses its floor. 0: every unit's ticks every frame"));
	TAutoConsoleVariable<int32> CVarGarrisonSleep(TEXT("vl.Opt.GarrisonSleep"), 1,
		TEXT("1: a unit standing on a tower's lookout has its movement component switched off until it leaves (it never walks there). 0: it ticks as every unit"));
	// (for recording the showreel: the white flash reads as a glitch in a still; the game keeps it)
	TAutoConsoleVariable<int32> CVarHitFlash(TEXT("vl.Opt.HitFlash"), 1,
		TEXT("1: a unit that is hurt flashes white for a moment, as always. 0: no flash (capture only: Tools/showreel.py)"));
	TAutoConsoleVariable<int32> CVarRunByDefault(TEXT("vl.RunByDefault"), 1,
		TEXT("1: the player's orders (a right click, a click on a foe, an attack-move) are at a run; Alt / Option + right click: at a walk (the owner 2026-11-30). 0: at a walk, a double right click at a run (as before)"));

	/** Whether a player's order is at a run: always by default, unless Alt / Option is held (a walk); a double click
	 *  still runs when vl.RunByDefault is 0. */
	bool OrderRuns(const APlayerController* PC, bool bDouble)
	{
		const bool bAlt = PC && (PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt));
		return CVarRunByDefault.GetValueOnGameThread() != 0 ? !bAlt : bDouble;
	}
}

void AVLKing::SetMovementAwake(bool bAwake)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move || bAwake != bMoveAsleep)
	{
		return;             // (as it is already; only what was put to sleep here is woken here)
	}
	bMoveAsleep = !bAwake;
	MoveStill = 0;
	Move->SetComponentTickEnabled(bAwake);
	if (bAwake)
	{
		Move->bForceNextFloorCheck = true;      // (wherever it is now: the floor is looked for afresh)
	}
}

void AVLKing::UpdateMovementSleep()
{
	// On a lookout a unit is put on its post (UVLCommand::Enter) and stays there until UVLCommand::Leave takes it
	// down: it only turns to aim (SetActorRotation, which needs no movement tick). Once it has settled on the floor
	// its movement component stops ticking; anything that ends the stay wakes it (here, and at once in Leave,
	// FollowPath, Die and TakeControlOf).
	// (Batch 4, vl.Opt.MoveSleep) The same for any unit that stands with nothing to do: settled on a floor that does
	// not move, no order, not stepping aside. It wakes the moment anything asks it to move (AddMovementInput,
	// FollowPath), when it is hurt, and here, every tick of its own, if it is no longer where it fell asleep (put
	// somewhere else: a teleport) or what it stands on has moved, gone or lost its collision.
	const bool bGarrison = IsGarrisoned() && CVarGarrisonSleep.GetValueOnGameThread() != 0;
	const bool bIdle = CVarMoveSleep.GetValueOnGameThread() != 0 && !bPressedJump && !bYielding && !bYieldReturn && YieldWish.IsNearlyZero() && WayIgnored.Num() == 0;
	const bool bStay = (bGarrison || bIdle) && !bAutoWalk && !bDead && !IsPlayerControlled();
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (bMoveAsleep)
	{
		const UPrimitiveComponent* Base = Cast<UPrimitiveComponent>(Move->GetMovementBaseObject());
		const bool bFloorThere = Base && IsValid(Base) && Base == SleepBase.Get() && Base->IsQueryCollisionEnabled()
			&& Base->GetComponentLocation().Equals(SleepBaseAt, 0.01);
		if (!bStay || !bFloorThere || !GetActorLocation().Equals(SleepAt, 0.01))
		{
			SetMovementAwake(true);
		}
		return;
	}
	if (!bStay)
	{
		MoveStill = 0;
		return;
	}
	const UPrimitiveComponent* Base = Cast<UPrimitiveComponent>(Move->GetMovementBaseObject());
	const bool bStill = Move->IsMovingOnGround() && Move->Velocity.IsNearlyZero() && Move->GetPendingInputVector().IsNearlyZero() && Move->GetCurrentAcceleration().IsNearlyZero()
		&& Base && Base->Mobility != EComponentMobility::Movable && Move->CurrentFloor.IsWalkableFloor();
	MoveStill = bStill ? MoveStill + 1 : 0;
	if (MoveStill >= 20)
	{
		SleepAt = GetActorLocation();
		SleepBase = const_cast<UPrimitiveComponent*>(Base);
		SleepBaseAt = Base->GetComponentLocation();
		SetMovementAwake(false);
	}
}

void AVLKing::AddMovementInput(FVector WorldDirection, float ScaleValue, bool bForce)
{
	if (WorldDirection.ContainsNaN())
	{
		// (2026-12-03) never into the movement component: there it becomes a velocity that is not a number, an ensure
		// (3 s of crash report in an editor build) and a unit that is nowhere. Logged with what could have made it.
		static int32 Said = 0;
		if (Said++ < 12)
		{
		UE_LOG(LogSovereignRealms, Warning, TEXT("NAN wish: %s (%s) asked to move by %s; dropped. At %s, velocity %s, %d waypoint(s), the first %s, its goal %s, yield wish %s, auto walk %d"),
			*GetName(), *DisplayName, *WorldDirection.ToString(), *GetActorLocation().ToString(), *GetVelocity().ToString(), Waypoints.Num(),
			Waypoints.Num() > 0 ? *Waypoints[0].ToString() : TEXT("-"), *OrderGoal.ToString(), *YieldWish.ToString(), bAutoWalk ? 1 : 0);
		}
		return;
	}
	if (bMoveAsleep)
	{
		SetMovementAwake(true);         // (asked to move: UpdateMovementSleep)
	}
	Super::AddMovementInput(WorldDirection, ScaleValue, bForce);
}

void AVLKing::StopOrder()
{
	if (bAutoWalk && !bNetQuiet)
	{
		// multiplayer, the unit the joining player plays: the other machine drops the walk too
		if (IsRemotelyPlayed())
		{
			if (AVLPlayerController* Remote = Cast<AVLPlayerController>(GetController()))
			{
				Remote->ClientStopOrder(this);
			}
		}
		else if (IsNetCopy())
		{
			if (AVLPlayerController* Mine = Cast<AVLPlayerController>(GetController()))
			{
				Mine->ServerOrderDone(this, false, true);
			}
		}
	}
	bAutoWalk = false;
	Waypoints.Reset();
	PaceCap = 0.f;              // (its own pace again: the march is over for it)
	MarchId = 0;
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, bAmbient ? ECR_Ignore : ECR_Block);
}

void AVLKing::FinishOrder(bool bArrived)
{
	const bool bHad = bAutoWalk;
	const float Cap = PaceCap;
	const int32 March = MarchId;
	if (IsNetCopy())
	{
		// the joining game's own unit, at the end of a walk the host gave it: the host is told, and does the rest
		// (what follows the order is the host's to decide)
		const TGuardValue<bool> Quiet(bNetQuiet, true);
		StopOrder();
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(GetController()); Mine && bHad)
		{
			Mine->ServerOrderDone(this, bArrived, false);
		}
		return;
	}
	{
		// (the host's copy of a unit the joining player plays: that game has just said the walk is over)
		const TGuardValue<bool> Quiet(bNetQuiet, bNetQuiet || IsRemotelyPlayed());
		StopOrder();
	}

	if (bHad)
	{
		static const IConsoleVariable* BattleLog = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.BattleLog"));
		if (!bArrived || (BattleLog && BattleLog->GetInt() != 0))       // (an arrival: one line per unit per order, only when asked for)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s %s %.0f cm from its goal after %.1f s (%d fresh routes)"), *DisplayName, bArrived ? TEXT("arrived") : TEXT("GAVE UP"),
				FVector::Dist2D(GetFeet(), OrderGoal), AutoTime, Replans);
		}
		if (UVLCommand* Command = UVLCommand::Get(this))
		{
			Command->OnOrderEnded(this, bArrived);
		}
		// the next point of its pathway (Shift + right click), unless the order's end gave it something else to do
		// (walked with the march it was queued on)
		if (!bAutoWalk)
		{
			PaceCap = Cap;
			MarchId = March;
			if (!StartNextLeg())
			{
				PaceCap = 0.f;
				MarchId = 0;
			}
		}
	}
}

bool AVLKing::AutoSteer(float DeltaSeconds, FVector& OutWish)
{
	if (!bAutoWalk)
	{
		return false;
	}
	FVLOptTiming::FScope Timing(FVLOptTiming::Steer);
	const FVector2D Pos(GetActorLocation());
	// corners reached (or passed close by) fall away; the last point is walked right onto
	while (Waypoints.Num() > 0)
	{
		const float Reach = Waypoints.Num() == 1 ? 28.f : 55.f;
		if (FVector2D::DistSquared(FVector2D(Waypoints[0]), Pos) > FMath::Square(Reach))
		{
			break;
		}
		if (Waypoints.Num() > 1 && HopAhead())
		{
			break;          // (2026-12-09) the top of a ledge is reached once it is up on it, not under it
		}
		Waypoints.RemoveAt(0);
	}
	if (Waypoints.Num() == 0)
	{
		FinishOrder(true);
		return false;
	}
	AutoTime += DeltaSeconds;
	ProgressTime += DeltaSeconds;
	if (ProgressTime > 0.6f)
	{
		const float Moved = FVector2D::Distance(Pos, ProgressAt);
		ProgressAt = Pos;
		ProgressTime = 0.f;
		if (Moved > 25.f)
		{
			StuckCount = 0;
		}
		else
		{
			++StuckCount;
			// someone stands on its spot: beside it will do (not under the ledge it is jumping up: HopAhead)
			if (!HopAhead() && FVector2D::Distance(Pos, FVector2D(OrderGoal)) < (StuckCount >= 2 ? 230.f : 140.f))
			{
				FinishOrder(true);
				return false;
			}
			if (StuckCount >= 2)
			{
				// stuck: plan the rest of the way again from where it stands (as the main game's units do)
				UVLGrid* Grid = UVLGrid::Get(this);
				TArray<FVector> Fresh;
				if (Replans < 4 && Grid && Grid->EnsureBuilt() && Grid->FindPath(GetFeet(), OrderGoal, Fresh, CanHop()) && Fresh.Num() > 0)
				{
					++Replans;
					StuckCount = 0;
					Waypoints = Fresh;
				}
				else if (StuckCount >= 5)
				{
					FinishOrder(false);
					return false;
				}
			}
		}
	}
	FVector2D Dir = (FVector2D(Waypoints[0]) - Pos).GetSafeNormal();
	// (2026-12-09, "it should know that it can jump") a ledge on its route (a hop of the path grid): jumped from close
	// under it; in the air it steers on at the corner on top, over the lip (its AirControl). The host's call for the
	// units it runs, the joining game's for the one it plays (a predicted jump, as Space is: the movement component
	// sends it with the move, so the host and every other game see the same jump).
	// (jumpfix) Also when it stands against the ledge's face off the hop's own column (the group spread along the lip:
	// the corner on top is then further than 95 cm), and, whatever the route says, when it has been held up for a
	// moment by a ledge in front that its jump clears (LedgeAhead: a lip the grid did not join, a step the movement
	// would not take): the safety net, never the plan.
	UCharacterMovementComponent* Move = GetCharacterMovement();
	const bool bHopAhead = HopAhead();
	float LedgeUp = 0.f;
	if (Move->IsMovingOnGround() && !Dir.IsNearlyZero())
	{
		const float Along = float(FVector2D::DotProduct(FVector2D(Move->Velocity), Dir));
		LedgeHeld = Along < Move->GetMaxSpeed() * 0.3f ? LedgeHeld + DeltaSeconds : 0.f;
		const float Now = GetWorld()->GetTimeSeconds();
		const bool bPlanned = bHopAhead && (FVector::DistSquared2D(Waypoints[0], GetFeet()) < FMath::Square(95.f) || (LedgeHeld > 0.1f && LedgeAhead(Dir, LedgeUp)));
		const bool bHeld = !bPlanned && LedgeHeld > 0.35f && Now - LedgeJumpAt > 0.9f && LedgeAhead(Dir, LedgeUp);
		if ((bPlanned || bHeld) && CanHop() && CanJump())
		{
			Jump();
			LedgeJumpAt = Now;
			LedgeHeld = 0.f;
			static const IConsoleVariable* BattleLog = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.BattleLog"));
			if (bHeld || (BattleLog && BattleLog->GetInt() != 0))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("%s jumps %s at %.0f %.0f %.0f (%s)"), *DisplayName, bHeld ? TEXT("a ledge it was held up by") : TEXT("the ledge on its route"),
					GetFeet().X, GetFeet().Y, GetFeet().Z, LedgeUp > 0.f ? *FString::Printf(TEXT("%.0f cm up"), LedgeUp) : TEXT("the hop's corner"));
			}
		}
	}
	else
	{
		LedgeHeld = 0.f;
	}
	// keep a little apart from the others on the way (their capsules would only block each other)
	const float Personal = 115.f;
	// (B: only the units of the cells round it, from the battle's spatial hash, in the registry's order; the rules
	// below are as they were. Without a battle, or with vl.Opt.Registry 0: every unit)
	FVLUnits Near;
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->UnitsNear(GetActorLocation(), Personal, Near);
	}
	else
	{
		for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
		{
			Near.Add(*It);
		}
	}
	const FVector MyLocation = GetActorLocation();
	// (2026-12-09) a hero or a Builder on its way does not steer round its own side's units of a lower rank: they step
	// aside for it (MakeWay), so a crowd of idle troops no longer turns a Builder away from the site it is sent to
	const int32 MyRank = Near.Num() > 1 ? WayRank() : 0;
	for (const AVLKing* Other : Near)
	{
		if (Other == this)
		{
			continue;
		}
		if (MyRank > 0 && Other->Team == Team && Other->WayRank() < MyRank)
		{
			continue;
		}
		const FVector OtherLocation = Other->GetActorLocation();
		if (FMath::Abs(OtherLocation.Z - MyLocation.Z) > 150.f)
		{
			continue;
		}
		const FVector2D Away = Pos - FVector2D(OtherLocation);
		if (Away.SizeSquared() >= FMath::Square(double(Personal)))
		{
			continue;           // (most of them: no square root)
		}
		const float D = Away.Size();
		if (D < Personal && D > 1.f)
		{
			// sideways rather than back: two walking the same way pass, they do not push each other off the road
			FVector2D Push = Away / D;
			Push -= Dir * FMath::Min(FVector2D::DotProduct(Push, Dir), 0.f) * 0.7f;
			// (jumpfix, the owner's "padding": at a ledge it is about to jump, the ones crowding behind and beside it no
			// longer push it off the lip along the face; it goes up, and they follow)
			Dir += Push * (1.f - D / Personal) * (bHopAhead ? 0.2f : 0.8f);
		}
	}
	// (2026-12-03, the warm-ups' "Velocity contains NaN" ensure: Dir is not made a unit again between the others, so
	// each push is taken off along a longer Dir and in a crowd (a hundred within reach, the test world's start) it
	// doubles its exponent until it is infinite, and the unit vector of that is not a number. Then: the way itself.)
	if (!FMath::IsFinite(Dir.X) || !FMath::IsFinite(Dir.Y))
	{
		Dir = (FVector2D(Waypoints[0]) - Pos).GetSafeNormal();
	}
	OutWish = FVector(Dir.GetSafeNormal(), 0.f);
	return !OutWish.IsNearlyZero();
}

bool AVLKing::CanHop() const
{
	// its jump's height (v^2 / 2g, its own gravity) against the grid's hops, with a hand to spare: the feet must be over
	// the lip, not on its edge
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move || Move->JumpZVelocity <= 0.f || IsSiege())
	{
		return false;
	}
	const UVLGrid* Grid = UVLGrid::Get(this);
	const float Gravity = FMath::Max(FMath::Abs(Move->GetGravityZ()), 1.f);
	return FMath::Square(Move->JumpZVelocity) / (2.f * Gravity) >= (Grid ? Grid->HopHeight : 100.f) + 8.f;
}

bool AVLKing::HopAhead() const
{
	// the corners either side of a hop are the middles of two cells side by side (UVLGrid::HasHop): the next corner
	// close ahead and higher than a step over its feet is the top of a ledge
	if (Waypoints.Num() == 0)
	{
		return false;
	}
	// (jumpfix: measured from the floor it stands on. The capsule floats a couple of centimetres over it
	// (CurrentFloor.FloorDist), so from its feet the commonest hop of the voxel ground, 62.5 cm (a block and an eighth),
	// read 60.4, under the old MaxStepHeight + 4: no hop, and a step the movement does not take either. Lanternwick
	// Vale's small bridge: seven of eight swordsmen stood against its stair's first riser until they gave up.)
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const FVector Feet = GetFeet();
	const float Floor = float(Feet.Z) - (Move->IsMovingOnGround() && Move->CurrentFloor.bBlockingHit ? Move->CurrentFloor.FloorDist : 0.f);
	const float Up = float(Waypoints[0].Z) - Floor;
	return Up > Move->MaxStepHeight + 1.f && Up < 200.f && FVector::DistSquared2D(Waypoints[0], Feet) < FMath::Square(130.f);
}

bool AVLKing::LedgeAhead(const FVector2D& Dir, float& OutUp) const
{
	// a face right in front of its capsule, at its knees; a floor on top of it within its jump (with a hand to spare)
	// and higher than a step; room for its body up there. Against what stops a unit's capsule (the Pawn channel: the
	// level, the hidden blockers round the decor, the water and edge walls), its own body aside. A troop standing
	// there is no ledge (its head is out of reach)
	OutUp = 0.f;
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const UCapsuleComponent* Cap = GetCapsuleComponent();
	UWorld* World = GetWorld();
	if (!Move || !Cap || !World || Dir.IsNearlyZero() || Move->JumpZVelocity <= 0.f)
	{
		return false;
	}
	const float Radius = Cap->GetScaledCapsuleRadius(), Half = Cap->GetScaledCapsuleHalfHeight();
	const float Gravity = FMath::Max(FMath::Abs(Move->GetGravityZ()), 1.f);
	const float Reach = FMath::Square(Move->JumpZVelocity) / (2.f * Gravity) - 8.f;
	const FVector Feet = GetFeet();
	const float Floor = float(Feet.Z) - (Move->CurrentFloor.bBlockingHit ? Move->CurrentFloor.FloorDist : 0.f);
	const FVector D(Dir.GetSafeNormal(), 0.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLLedgeAhead), false, this);
	FHitResult Face;
	const FVector Knee(Feet.X, Feet.Y, Floor + 30.f);
	if (!World->LineTraceSingleByChannel(Face, Knee, Knee + D * (Radius + 30.f), ECC_Pawn, Params) || Face.bStartPenetrating
		|| FMath::Abs(Face.ImpactNormal.Z) > 0.5f || Cast<APawn>(Face.GetActor()))
	{
		return false;
	}
	const FVector Over = Face.ImpactPoint + D * (Radius * 0.6f);
	FHitResult Top;
	if (!World->LineTraceSingleByChannel(Top, FVector(Over.X, Over.Y, Floor + Reach + 40.f), FVector(Over.X, Over.Y, Floor + 20.f), ECC_Pawn, Params)
		|| Top.bStartPenetrating || Top.ImpactNormal.Z < 0.7f || Cast<APawn>(Top.GetActor()))
	{
		return false;
	}
	const float Up = float(Top.ImpactPoint.Z) - Floor;
	if (Up <= Move->MaxStepHeight - 6.f || Up > Reach)
	{
		return false;
	}
	// its body on top, a little in from the lip
	FCollisionQueryParams Body(SCENE_QUERY_STAT(VLLedgeRoom), false, this);
	const FVector Stand(Over.X, Over.Y, Top.ImpactPoint.Z + Half + 4.f);
	if (World->OverlapBlockingTestByChannel(Stand, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius * 0.9f, Half), Body))
	{
		return false;
	}
	OutUp = Up;
	return true;
}

void AVLKing::UpdateSafety(float DeltaSeconds)
{
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt())
	{
		return;
	}
	const FVector Feet = GetFeet();
	// (2026-12-08, Highcliff's "falling off the world") under the map's lowest ground (5 m under it, or near the world's
	// KillZ): fallen through a gap or off the map's edge. Back on the nearest walkable ground of the map, not lost
	const AWorldSettings* WS = GetWorld()->GetWorldSettings();
	const float Under = FMath::Max(Grid->GetGroundBottom() - 500.f, WS && WS->bEnableWorldBoundsChecks ? WS->KillZ + 300.f : -1.e9f);
	if (Feet.Z < Under)
	{
		const FVector Query(Feet.X, Feet.Y, bHasSafe ? LastSafe.Z : Grid->GetGroundBottom() + 500.f);
		int32 N = Grid->NearestNode(Query, UVLGrid::SnapRing, Grid->MainRegion());
		if (N == INDEX_NONE)
		{
			N = Grid->NearestNode(Grid->SnapToLand(Query), 8, Grid->MainRegion());
		}
		const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Back = N != INDEX_NONE ? Grid->NodePos(N) + FVector(0.f, 0.f, Half + 20.f) : bHasSafe ? LastSafe + FVector(0.f, 0.f, 20.f) : FVector::ZeroVector;
		if (N != INDEX_NONE || bHasSafe)
		{
			SetActorLocation(Back, false, nullptr, ETeleportType::TeleportPhysics);
			GetCharacterMovement()->StopMovementImmediately();
			WetTime = TrapTime = 0.f;
			UE_LOG(LogSovereignRealms, Log, TEXT("%s fell under the map (feet %.0f, ground's bottom %.0f): back on the ground at %s"),
				*DisplayName, Feet.Z, Grid->GetGroundBottom(), *Back.ToCompactString());
			return;
		}
	}
	// Sleeping on static walkable ground with no active water/trap timer: only check under-map above.
	if (bMoveAsleep && bHasSafe && WetTime <= 0.f && TrapTime <= 0.f)
	{
		return;
	}
	SafeTimer += DeltaSeconds;
	if (SafeTimer > 0.3f)
	{
		SafeTimer = 0.f;
		const int32 Node = GetCharacterMovement()->IsMovingOnGround() ? Grid->NodeAt(Feet, 40.f) : INDEX_NONE;
		if (Node != INDEX_NONE && Grid->IsMajor(Grid->RegionOf(Node)))
		{
			LastSafe = GetActorLocation();
			bHasSafe = true;
		}
	}
	// Stagger Submerged + OffMap grid lookups to 5 Hz (0.2 s) per unit (phase-staggered by RigSerial) unless already
	// accumulating WetTime/TrapTime: exact same 0.7 s / 3 s / 20 s rescue timeouts at ~1/8 the NodeAt cost.
	if (SafetyCheckClock < 0.f)
	{
		SafetyCheckClock = float(RigSerial % 12) * (0.2f / 12.f);
	}
	SafetyCheckClock += DeltaSeconds;
	if (SafetyCheckClock < 0.2f && WetTime <= 0.f && TrapTime <= 0.f)
	{
		return;
	}
	const float CheckDt = SafetyCheckClock;
	SafetyCheckClock = 0.f;
	// in the water (off the cliffs, into the river): back onto the land where it last stood
	WetTime = Grid->Submerged(Feet) ? WetTime + CheckDt : 0.f;
	if (WetTime > 0.7f && bHasSafe)
	{
		WetTime = 0.f;
		SetActorLocation(LastSafe + FVector(0.f, 0.f, 20.f), false, nullptr, ETeleportType::TeleportPhysics);
		GetCharacterMovement()->StopMovementImmediately();
		UE_LOG(LogSovereignRealms, Log, TEXT("%s fell in the water: back on land"), *DisplayName);
	}
	// (2026-11-30, the dead zone audit) standing on ground that is not the map's (UVLGrid::OffMap): back as well. The
	// trap wall keeps walkers out of the traps and routes lead off the ledges, so this is for whoever was thrown,
	// pushed or jumped there, or stands in a pocket the grid joins to nothing. A troop: after 3 s where there is no
	// way back, 20 s on a ledge it has not been ordered off. The player's own unit: only out of a trap, after 6 s (it
	// may jump out, and it may stand on a rock)
	const int32 Off = !IsGarrisoned() && GetCharacterMovement()->IsMovingOnGround() ? Grid->OffMap(Feet) : 0;
	const bool bOwn = IsPlayerControlled();
	TrapTime = (bOwn ? Off != 0 && Grid->InTrap(Feet) : Off != 0) ? TrapTime + CheckDt : 0.f;
	if (TrapTime > (bOwn ? 6.f : (Off == 1 ? 20.f : 3.f)) && bHasSafe)
	{
		TrapTime = 0.f;
		SetActorLocation(LastSafe + FVector(0.f, 0.f, 20.f), false, nullptr, ETeleportType::TeleportPhysics);
		GetCharacterMovement()->StopMovementImmediately();
		UE_LOG(LogSovereignRealms, Log, TEXT("%s stood where there is no way back: on the map again"), *DisplayName);
	}
}

void AVLKing::SetOrbit(float Yaw, float Pitch, float Distance)
{
	CamYaw = Yaw;
	ManualPitch = Pitch;
	ManualArm = Distance;
	TargetArm = Distance;
	if (Boom)
	{
		Boom->TargetArmLength = Distance;
	}
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		PC->SetControlRotation(FRotator(Pitch, Yaw, 0.f));      // at once: a preview starts from a settled view
	}
}

void AVLKing::SetCameraLag(bool bLag)
{
	if (Boom)
	{
		Boom->bEnableCameraLag = bLag;
	}
}

void AVLKing::SetFreeCamera(const FVector& Location, const FRotator& Rotation, float FOV)
{
	if (!FreeCamera)
	{
		FreeCamera = GetWorld()->SpawnActor<ACameraActor>(Location, Rotation);
	}
	if (FreeCamera)
	{
		FreeCamera->SetActorLocationAndRotation(Location, Rotation);
		FreeCamera->GetCameraComponent()->SetFieldOfView(FOV);
		FreeCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
		SetView(2, 0.f);
	}
}

void AVLKing::SetView(int32 Mode, float Blend)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}
	AActor* Target = this;
	if (Mode == 1)
	{
		for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
		{
			if (It->ActorHasTag(TEXT("Postcard")))
			{
				Target = *It;
				break;
			}
		}
	}
	else if (Mode == 2 && FreeCamera)
	{
		Target = FreeCamera;
	}
	else if (Mode == 3 && OverviewCamera)
	{
		Target = OverviewCamera;
	}
	ViewMode = (Target == this) ? 0 : Mode;
	PC->SetViewTargetWithBlend(Target, Blend, VTBlend_Cubic);
}

void AVLKing::SetHeroMode(bool bHero, float Blend)
{
	if (!bHero && bFirstPerson)
	{
		SetFirstPerson(false, false);       // (out of the hero view by other means: the minimap, the title, vl.Mode ...)
	}
	bHeroMode = bHero;
	if (IsNetCopy() && bNetHeroSent != bHero)
	{
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(GetController()))
		{
			bNetHeroSent = bHero;
			Mine->ServerSetHero(this, bHero);
		}
	}
	if (!bHero)
	{
		bCommandMode = bCommandChain = bChainHeldByTest = false;    // (command mode is the hero view's)
	}
	if (bHero)
	{
		Selected = this;
		SetView(0, Blend);
		if (UVLCameraGround* Ground = IsLocallyControlled() ? UVLCameraGround::Get(this) : nullptr)
		{
			Ground->SetSight(FVector::ZeroVector, FVector::ZeroVector, 0.f, 0.f);       // (nothing fades for the hero's camera)
		}
	}
	else
	{
		// the overview opens over the king, looking the way the hero camera did
		OverviewFocus = FVector(GetActorLocation().X, GetActorLocation().Y, 0.f);
		OverviewYaw = CamYaw;
		UpdateOverviewCamera(0.f, true);
		SetView(3, Blend);
	}
}

void AVLKing::LookAt(const FVector& Point, float InZoom, float InYaw)
{
	if (bHeroMode)
	{
		SetHeroMode(false);
	}
	OverviewFocus = FVector(Point.X, Point.Y, 0.f);
	if (InZoom >= 0.f)
	{
		OverviewZoom = FMath::Clamp(InZoom, 0.f, 1.f);
	}
	if (InYaw < 1e30f)
	{
		OverviewYaw = InYaw;
	}
	UpdateOverviewCamera(0.f, true);
}

void AVLKing::TakeControlOf(AVLKing* Unit)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!Unit || !PC || Unit->Team != Team)
	{
		return;                                 // never one of the enemy's
	}
	if (Unit == this)
	{
		if (!bDead)
		{
			SetHeroMode(true);
		}
		return;
	}
	if (!Unit->CanBePlayed())
	{
		// (2026-12-01, the owner: POV is for the heroes and the Spy only; a troop is commanded from the overview)
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->PushAlert(TEXT("Only King David, Jonathan and the Spy can be played"));
		}
		return;
	}
	if (AVLTroopShip::Of(Unit) && !bDead)
	{
		// (2026-12-01, the owner: nobody aboard a ship is taken up; the controls go back to the king as one dies)
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->PushAlert(FString::Printf(TEXT("%s is aboard the ship: land it first"), *Unit->GetDisplayName()));
		}
		return;
	}
	if (bFirstPerson && !Unit->bFirstPersonOnPossess && !Unit->IsDead())
	{
		// first person goes with the controls (J, a double click in command mode): the new one is seen through too,
		// and V there still goes back to the view the player had before first person
		Unit->bFirstPersonOnPossess = true;
		Unit->FirstPersonAskedAt = GetWorld()->GetRealTimeSeconds();
		Unit->FPReturn = FPReturn;
	}
	if (IsNetCopy())
	{
		NetAskControlOf(Unit);      // multiplayer, the joining player: the host moves the possession (VLKingNet.cpp)
		return;
	}
	if (Unit->IsDead() && Unit->IsTroop())
	{
		return;
	}
	// (2026-12-08) his follow me ends with the controls: those following him stop and stand where they are (the
	// host here for a joining player too: ServerTakeControl)
	if (UVLCommand* Command = UVLCommand::Get(this); Command && IsHero())
	{
		Command->EndFollow(this);
	}
	if (bFirstPerson || FPBlend > 0.f)
	{
		ClearFirstPersonNow();
	}
	// the new one looks the way this one did
	Unit->CamYaw = CamYaw;
	Unit->HomeYaw = HomeYaw;
	Unit->Zoom = Zoom;
	Unit->OverviewYaw = OverviewYaw;
	Unit->OverviewZoom = OverviewZoom;
	Unit->StopOrder();
	Unit->ClearQueue();
	StopOrder();
	TestMoveTime = 0.f;
	if (AController* Old = Unit->GetController())
	{
		Old->UnPossess();
		Old->Destroy();
	}
	MakeWay(0.f, false);                        // (whoever it passed through is solid to it again)
	PC->UnPossess();
	PC->Possess(Unit);
	SpawnDefaultController();                   // this one now stands, or walks to orders, by itself
	PC->SetControlRotation(FRotator(HeroPitch(Zoom), CamYaw, 0.f));
	Unit->SetHeroMode(true);
	// the one the player takes control of leads its platoon, and the platoon's idle members fall in behind it
	// (2026-12-07, the owner: only a hero, King David or Jonathan, and only while his follow me is not turned off)
	if (UVLCommand* Command = UVLCommand::Get(this); Command && Unit->IsHero())
	{
		Command->MakeLeader(Unit, !Unit->bFollowMeHeld);
	}
}

void AVLKing::Attack(int32 Kind)
{
	const bool bHammer = UnitKind == TEXT("Builder") && (IsPlayerControlled() || UVLBuilderWork::IsAtWork(this));    // a builder the player plays (or one at its work) swings its hammer
	if (bTroop && !UVLSwordsmanCombat::CanFight(this) && !bHammer)
	{
		return;                                 // of the troops the swordsman fights with a sword, as the king does
	}
	if (IsNetCopy())
	{
		// the joining player's own unit: the click goes to the host, whose swing is the one that lands; this game
		// swings at once as well (what follows here), so the blade answers the click without waiting
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(GetController()))
		{
			Mine->ServerSwing(this, Kind, FaceMouseLeft > 0.f, FaceYaw);
		}
	}
	if (!bArmed || Draw < 1.f)
	{
		bArmed = true;                       // out with it first; the swing follows
		bAttackQueued = true;
		if (Loaded && !Loaded->bHasSheath)
		{
			Draw = 1.f;                      // no scabbard: the sword is in his hand already, the swing starts at once
		}
		return;
	}
	if (Kind >= 0)
	{
		if (AttackTime < 0.f)
		{
			StartSwing(Kind);                // asked for by name (vl.Attack 1|2|3)
		}
		return;
	}
	if (AttackTime < 0.f)
	{
		// still in the battle stance: the next cut of the combo (side slash, diagonal cut, rising cut); otherwise the first
		StartSwing(GuardHold > 0.f ? (SwingKind >= 2 ? 0 : SwingKind + 1) : 0);
	}
	else
	{
		bComboQueued = true;                 // clicked during a swing: the next one follows on from it
	}
}

void AVLKing::StartSwing(int32 Kind)
{
	// a swing that follows another starts from wherever the blade is, not from the guard
	bSwingCarry = SwingTime >= 0.f;
	if (bSwingCarry)
	{
		FMemory::Memcpy(SwingCarry, SwingShown, sizeof(SwingCarry));
	}
	SwingKind = FMath::Clamp(Kind, 0, 2);
	if (SwingKind == 2 && UnitKind == TEXT("Builder"))
	{
		SwingKind = 3;                       // a Builder's third is his hammer's up-down-up (Swings[3]), not the sword's rising cut
	}
	AttackTime = 0.f;
	SwingTime = 0.f;
	HitsLanded = 0;
	bComboQueued = false;
	if (HasAuthority() && GetNetMode() != NM_Standalone)
	{
		// multiplayer: the swing is shown in the joining player's game (OnRep_NetSwing), at once
		NetSwing = uint8(((((NetSwing >> 2) + 1) & 63) << 2) | (SwingKind & 3));
		ForceNetUpdate();
	}
	if (UVLSwordFx* Fx = UVLSwordFx::Get(this))
	{
		Fx->Swing(this);                     // the whoosh
	}
}

float AVLKing::SwingDamage() const
{
	return VLRules::Troop(UnitKind).Damage;
}

void AVLKing::HitDummies(float Share)
{
	if (IsNetCopy())
	{
		return;         // (a copy's blows are shown, not dealt: the host's land)
	}
	const FVector Me = GetActorLocation();
	const FVector Fwd = GetActorForwardVector();
	// a foe in front of the blade: the one it is fighting if that is in reach, else the nearest in the arc, else a
	// foe's building whose walls are within reach
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		AActor* Struck = nullptr;
		const UVLSwordsmanCombat* Combat = UVLSwordsmanCombat::For(this, false);
		AActor* Fighting = Combat ? Combat->GetStrikeTarget() : nullptr;     // (a new target waits for this blow: the old one takes it)
		float Best = 240.f;
		// (B: the units within the blade's reach from the battle's spatial hash, in the registry's order)
		FVLUnits Near;
		Battle->UnitsNear(Me, 240.f, Near);
		for (AVLKing* Other : Near)
		{
			FVector To = Other->GetActorLocation() - Me;
			To.Z = 0.f;
			const float D = To.Size();
			if (!Battle->IsHostile(Other, Team) || D > 240.f || FMath::Abs(Other->GetActorLocation().Z - Me.Z) > 150.f || (D > 60.f && FVector::DotProduct(To / D, Fwd) < 0.1f))
			{
				continue;
			}
			if (Other == Fighting)
			{
				Struck = Other;
				break;
			}
			if (D < Best)
			{
				Best = D;
				Struck = Other;
			}
		}
		if (!Struck)
		{
			float BestB = 190.f;
			for (const FVLBuildingState& B : Battle->GetBuildings())
			{
				FVector Wall;
				if (!B.IsAlive() || B.Team == Team || B.Team < 0)
				{
					continue;
				}
				// (to its hit box for blades: its walls grown by VLRules::MeleeBuildingPad, so a blade at the eaves or a prop still lands)
				const float D = FMath::Max(0.f, Battle->DistanceTo(B.Actor.Get(), GetFeet(), &Wall) - VLRules::MeleeBuildingPad);
				const FVector To = (Wall - Me).GetSafeNormal2D();
				if (D < BestB && (D < 40.f || FVector::DotProduct(To, Fwd) > 0.f))
				{
					BestB = D;
					Struck = B.Actor.Get();
				}
			}
		}
		if (!Struck)
		{
			// a foe's ship whose hull is at the blade (landed or docked at the shore: VLRules::MeleeShipReach)
			float ShipD = 0.f;
			if (AVLTroopShip* Ship = AVLTroopShip::NearestFoeShip(GetWorld(), GetFeet(), VLRules::MeleeShipReach, Team, &ShipD);
				Ship && FMath::Abs(Ship->GetActorLocation().Z - GetFeet().Z) < VLRules::MeleeShipRise)
			{
				FVector Side;
				Ship->HullDistance(GetFeet(), &Side);
				if (Ship == Fighting || ShipD < 40.f || FVector::DotProduct((Side - Me).GetSafeNormal2D(), Fwd) > 0.f)
				{
					Struck = Ship;
				}
			}
		}
		if (Struck && Battle->Damage(Struck, SwingDamage() * Share, this, Team) > 0.f && Cast<AVLKing>(Struck))
		{
			Battle->PlayAt(TEXT("S_SwordHit"), Struck->GetActorLocation(), 0.55f, 3500.f, 0.06f);
		}
	}
	// (B: the level's dummies from the battle's cached list, not a walk over every actor on every blow)
	TArray<AActor*, TInlineAllocator<16>> DummyList;
	if (const UVLBattle* Battle = UVLBattle::Get(this); Battle && UVLBattle::UseRegistry())
	{
		for (const TWeakObjectPtr<AActor>& D : Battle->Dummies())
		{
			if (AActor* A = D.Get())
			{
				DummyList.Add(A);
			}
		}
	}
	else
	{
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if (It->ActorHasTag(TEXT("Dummy")))
			{
				DummyList.Add(*It);
			}
		}
	}
	for (AActor* Dummy : DummyList)
	{
		FVector To = Dummy->GetActorLocation() - Me;
		To.Z = 0.f;
		const float Dist = To.Size();
		if (Dist > 230.f || FVector::DotProduct(To.GetSafeNormal(), Fwd) < 0.2f)
		{
			continue;
		}
		// it rocks and thunks: in one place for every sword (a dummy several fighters hit rocks about its own rest pose)
		if (UVLSwordFx* Fx = UVLSwordFx::Get(this))
		{
			Fx->HitDummy(Dummy, To.GetSafeNormal(), this);
		}
	}
}

void AVLKing::UpdateOverviewCamera(float DeltaSeconds, bool bSnap)
{
	if (!OverviewCamera)
	{
		return;
	}
	// (the title screen's backdrop frames the whole map from its own distance, past the overview's zoom limits)
	const bool bTitle = TitleDistance > 0.f;
	FVector Focus = bTitle ? TitleFocus : OverviewFocus;
	const float Dist = bTitle ? TitleDistance : OverviewDistance(OverviewZoom, Focus);
	float Pitch = bTitle ? TitlePitch : OverviewPitch(OverviewZoom);
	// The camera and the ground (UVLCameraGround; not the title's shot, which is far over everything). The view turns
	// about a point ON the ground: the focus rides the terrain's surface (it was at height 0 everywhere, so over high
	// ground the whole view hung under it), smoothly, a little slower the further out the view is.
	UVLCameraGround* Ground = bTitle ? nullptr : UVLCameraGround::Get(this);
	if (Ground && !Ground->IsActive())
	{
		Ground = nullptr;
	}
	if (Ground)
	{
		Ground->KeepFocusIn(Focus, Dist);       // (a view put somewhere at once, LookAt and the like: the pan's own stop is in Tick)
		if (!bFocusGround || !FocusGroundAt.Equals(FVector2D(Focus), 5.f))      // (asked again only once the focus has moved)
		{
			float Z = 0.f;
			if (Ground->SurfaceAt(FVector2D(Focus), Z))
			{
				FocusGroundAt = FVector2D(Focus);
				FocusGroundWant = Z;
				if (!bFocusGround)
				{
					FocusGroundZ = Z;
					bFocusGround = true;
				}
			}
		}
		if (bFocusGround)
		{
			FocusGroundZ = bSnap ? FocusGroundWant : FMath::FInterpTo(FocusGroundZ, FocusGroundWant, DeltaSeconds, FMath::Lerp(6.f, 2.5f, OverviewZoom));
			Focus.Z = FocusGroundZ;
		}
	}
	else
	{
		bFocusGround = false;
	}
	// The Battlefield (shallow) angle and what stands in its way (the owner, 2026-12-06: "go over big things, fade small
	// things"): the view is steepened, at the same distance, by as much as it takes to see the focus over the buildings,
	// cliffs and ground between and to keep the eye over what is under it (UVLCameraGround::SightRise: at most
	// vl.Cam.RiseCap, 22 degrees). Up quickly (0.18 s), back down slowly (0.9 s), critically damped, so a pan across a
	// town glides. In open country it asks for nothing: the angle is the one of OverviewPitch. Only this angle, and
	// not the last quarter of the zoom (the whole-map view), where it eases out.
	const float SightShare = Ground && CameraAngle == 2 ? 1.f - FMath::SmoothStep(0.6f, 0.75f, OverviewZoom) : 0.f;
	{
		float WantExtra = SightShare > 0.f ? (Ground->SightRise(Focus, OverviewYaw, -Pitch, Dist) + Pitch) * SightShare : 0.f;
		// And at the map's edge, in every angle (the owner, 2026-12-09: panned to the edge of a map that is not an island
		// the camera went into the mountains round it and ended up behind them): near a side where the land runs on, the
		// view is steepened the same way, by as much as keeps the eye over the lands beyond the side and the focus in
		// sight over the map's own mountains (UVLCameraGround::EdgeRise). Nothing at a shore, so island maps are as
		// they were; it comes on gradually as the focus nears the side, so a pan to the edge tilts the view, no jump.
		if (Ground)
		{
			WantExtra = FMath::Max(WantExtra, Ground->EdgeRise(Focus, OverviewYaw, -Pitch, Dist) + Pitch);
		}
		if (bSnap || DeltaSeconds <= 0.f)
		{
			SightExtra = WantExtra;
			SightExtraRate = 0.f;
		}
		else
		{
			FMath::CriticallyDampedSmoothing(SightExtra, SightExtraRate, WantExtra, 0.f, DeltaSeconds,
				WantExtra > SightExtra ? UVLCameraGround::RiseUpTime() : UVLCameraGround::RiseDownTime());
		}
		Pitch -= FMath::Max(SightExtra, 0.f);
	}
	const FRotator Rot(Pitch, OverviewYaw, 0.f);
	const FVector Want = Focus - Rot.Vector() * Dist;
	FVector Eye = bSnap ? Want : FMath::VInterpTo(OverviewCamera->GetActorLocation(), Want, DeltaSeconds, 9.f);
	FRotator Look = Rot;
	// and the eye itself never comes nearer the ground under it than its clearance: it is lifted there (a low angle
	// close in, a hill behind the view, a turn about a point on a slope), and looks down at the focus more steeply
	bool bLifted = Ground && Ground->KeepAbove(Eye, OverviewFloor, DeltaSeconds, bSnap, UVLCameraGround::OverviewClearance(), TEXT("overview")) > 0.f;
	// (and never inside a building, in any angle: over its roof at once if the rise has not got it there yet, or could
	// not: a tower taller than the rise's cap)
	float Roof = 0.f;
	if (Ground && Ground->RoofAt(Eye, Roof) && Eye.Z < Roof + UVLCameraGround::RoofClearance())
	{
		Eye.Z = Roof + UVLCameraGround::RoofClearance();
		bLifted = true;
	}
	if (Ground)
	{
		Ground->SetSight(Eye, Focus, Dist, SightShare);
	}
	if (bLifted)
	{
		const float Flat = FMath::Max(Dist * FMath::Cos(FMath::DegreesToRadians(Pitch)), 1.f);
		Look.Pitch = FMath::Clamp(-FMath::RadiansToDegrees(FMath::Atan2(float(Eye.Z - Focus.Z), Flat)), -89.f, Pitch);
	}
	else if (!Ground)
	{
		OverviewFloor.bValid = false;
	}
	OverviewCamera->SetActorLocationAndRotation(Eye, bSnap ? Look : FMath::RInterpTo(OverviewCamera->GetActorRotation(), Look, DeltaSeconds, 9.f));
}

AActor* AVLKing::PickUnderCursor(APlayerController* PC, FVector* Ground) const
{
	float MX = 0.f, MY = 0.f;
	if (!PC->GetMousePosition(MX, MY))
	{
		return nullptr;
	}
	return PickAt(PC, FVector2D(MX, MY), Ground);
}

AActor* AVLKing::PickAt(APlayerController* PC, const FVector2D& Point, FVector* Ground, bool bBoxes, const AActor* Skip) const
{
	const float MX = Point.X, MY = Point.Y;
	// What the pointer's ray meets first that can be seen: the hidden walls (the river's and the cliffs' barriers, the
	// map's edge), the water and the backdrop are passed through even if the level has them stopping the trace.
	FHitResult Hit;
	bool bHit = false;
	FVector Origin = FVector::ZeroVector, Dir = FVector::ForwardVector;
	const bool bRay = PC->DeprojectScreenPositionToWorld(Point.X, Point.Y, Origin, Dir);
	// (10 km: the overview zoomed all the way out frames the whole map from far off, 1950 m from its middle on Realm v3,
	// and a ray to the top of the view runs some 2700 m to the ground. It was 2 km: a click on the upper part of the
	// view met nothing there, no ground and no order.)
	constexpr float Reach = 1000000.f;
	if (bRay)
	{
		FCollisionQueryParams Params(TEXT("Pointer"), false);
		for (int32 Try = 0; Try < 8 && !bHit; ++Try)
		{
			if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * Reach, ECC_Visibility, Params))
			{
				break;
			}
			const AActor* Struck = Hit.GetActor();
			if (Struck && (UVLGrid::IsUnseen(Struck) || Struck->IsA<APawn>()))
			{
				Params.AddIgnoredActor(Struck);
				continue;
			}
			bHit = true;
		}
	}
	if (bHit && Ground)
	{
		*Ground = Hit.ImpactPoint;
	}
	// the king and the troops: their capsules do not stop a visibility trace, so test their outlines on the screen
	// (the one nearest the camera wins). A FOE's outline counts EnemyPickScale times as large round its middle (the
	// owner, 2026-11-30: enemy click areas slightly larger, no more; a click beside him is still a click on the
	// ground); a unit whose own outline the pointer is on wins over a foe it only catches in that margin.
	constexpr float EnemyPickScale = 1.2f;
	AVLKing* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	AVLKing* BestMargin = nullptr;
	float BestMarginDist = TNumericLimits<float>::Max();
	const FVector Eye = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : GetActorLocation();
	// (B: the units from the battle's registry; the selectable buildings below from its cached list)
	const UVLBattle* PickBattle = UVLBattle::Get(this);
	TArray<AVLKing*> PickLocal;
	if (!PickBattle)
	{
		for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
		{
			PickLocal.Add(*It);
		}
	}
	for (AVLKing* Unit : PickBattle ? PickBattle->AllUnits() : PickLocal)
	{
		if (Unit->IsDead() || Unit == Skip || UVLFog::HidesUnit(Unit))      // (an enemy in the fog of war cannot be picked)
		{
			continue;
		}
		if (UVLBattle::Commands(Unit->Team) && AVLTroopShip::Of(Unit))
		{
			continue;               // (2026-12-01: one's own aboard a ship are not picked: the ship is)
		}
		FVector2D Feet, Head;
		const float Half = Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (PC->ProjectWorldLocationToScreen(Unit->GetActorLocation() - FVector(0.f, 0.f, Half), Feet) && PC->ProjectWorldLocationToScreen(Unit->GetActorLocation() + FVector(0.f, 0.f, Half), Head))
		{
			const float Tall = FMath::Max(FMath::Abs(Feet.Y - Head.Y), 18.f);
			const float Wide = Tall * 0.45f + 6.f;
			const float D = FVector::DistSquared(Eye, Unit->GetActorLocation());
			if (MX > Head.X - Wide && MX < Head.X + Wide && MY > FMath::Min(Head.Y, Feet.Y) - 8.f && MY < FMath::Max(Head.Y, Feet.Y) + 8.f)
			{
				if (D < BestDist)
				{
					BestDist = D;
					Best = Unit;
				}
			}
			else if (!UVLBattle::Commands(Unit->Team) && Unit->Team >= 0)
			{
				// (the foe's box grown round its middle: half its width and half its height, each x EnemyPickScale)
				const float MidY = 0.5f * (Head.Y + Feet.Y);
				const float HalfTall = 0.5f * FMath::Abs(Feet.Y - Head.Y) + 8.f;
				if (FMath::Abs(MX - Head.X) < Wide * EnemyPickScale && FMath::Abs(MY - MidY) < HalfTall * EnemyPickScale && D < BestMarginDist)
				{
					BestMarginDist = D;
					BestMargin = Unit;
				}
			}
		}
	}
	if (!Best && BestMargin)
	{
		Best = BestMargin;
		BestDist = BestMarginDist;
	}
	// a troop ship (it has no collision: the pointer's ray against its hull and its sail), nearer than what the ray meets
	float ShipDist = 0.f;
	AVLTroopShip* Ship = bRay ? AVLTroopShip::Pick(GetWorld(), Origin, Dir, bHit ? Hit.Distance : Reach, &ShipDist) : nullptr;
	// a unit only if it stands nearer the camera than where the ray enters the hull: the troops aboard (on its deck,
	// inside the hull's box) and those behind it on the quay are not what a click on the ship is for. (Units won
	// always: a ship with troops aboard could not be clicked on its deck, and a right click on it to board went to a
	// unit standing behind it.)
	if (Best && !(Ship && FMath::Square(ShipDist) < BestDist))
	{
		// one of a tower's own archers of this side (never selected or ordered): its tower is what was clicked
		if (Best->bTowerGuard && UVLBattle::Commands(Best->Team) && Best->GarrisonIn.IsValid())
		{
			return Best->GarrisonIn.Get();
		}
		return Best;
	}
	if (Ship)
	{
		return Ship;
	}
	if (bHit && Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("Selectable")))
	{
		return Hit.GetActor();
	}
	// Anywhere on a building counts, not only the faces the trace happens to meet first (its banners, lanterns and
	// props, the gaps in its roof, its yard, a tree in front): the pointer's ray against each selectable building's
	// own box (the mesh's bounds, turned with it); the nearest box the ray enters wins.
	// (not for orders; and never a box that lies behind what the pointer is on: a hill, a cliff, another building)
	if (bBoxes && bRay)
	{
		AActor* BestBuilding = nullptr;
		float BestT = bHit ? Hit.Distance + 1.f : TNumericLimits<float>::Max();
		TArray<AActor*, TInlineAllocator<64>> SelectableList;
		if (PickBattle && UVLBattle::UseRegistry())
		{
			for (const TWeakObjectPtr<AActor>& S : PickBattle->Selectables())
			{
				if (AActor* A = S.Get())
				{
					SelectableList.Add(A);
				}
			}
		}
		else
		{
			for (TActorIterator<AActor> It(GetWorld()); It; ++It)
			{
				if (It->ActorHasTag(TEXT("Selectable")) && !It->IsA<AVLKing>())
				{
					SelectableList.Add(*It);
				}
			}
		}
		for (AActor* A : SelectableList)
		{
			const UStaticMeshComponent* SMC = A->FindComponentByClass<UStaticMeshComponent>();
			if (!SMC || !SMC->GetStaticMesh() || UVLFog::HidesActor(A))
			{
				continue;
			}
			const FBox Local = SMC->GetStaticMesh()->GetBoundingBox();
			const FTransform& T = SMC->GetComponentTransform();
			// the ray in the mesh's own space (scale included), then a slab test against its box
			const FVector O = T.InverseTransformPosition(Origin);
			const FVector D = T.InverseTransformVector(Dir);
			float T0 = 0.f, T1 = 1e9f;
			bool bMiss = false;
			for (int32 Axis = 0; Axis < 3 && !bMiss; ++Axis)
			{
				const float Lo = Local.Min[Axis], Hi = Local.Max[Axis];
				if (FMath::Abs(D[Axis]) < 1e-6f)
				{
					bMiss = O[Axis] < Lo || O[Axis] > Hi;
					continue;
				}
				float A0 = (Lo - O[Axis]) / D[Axis], A1 = (Hi - O[Axis]) / D[Axis];
				if (A0 > A1)
				{
					Swap(A0, A1);
				}
				T0 = FMath::Max(T0, A0);
				T1 = FMath::Min(T1, A1);
				bMiss = T0 > T1;
			}
			if (bMiss)
			{
				continue;
			}
			// distance along the world ray to where it enters the box
			const float WorldT = (T.TransformPosition(O + D * T0) - Origin).Size();
			if (WorldT < BestT)
			{
				BestT = WorldT;
				BestBuilding = A;
			}
		}
		if (BestBuilding)
		{
			return BestBuilding;
		}
	}
	return nullptr;
}

bool AVLKing::OrderAt(const FVector2D& Point, bool bRun, bool bQueue)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	UVLCommand* Command = UVLCommand::Get(this);
	if (!PC || !Command)
	{
		return false;
	}
	TArray<AVLKing*> Units;
	Command->GetSelection(Units);
	FVector Ground = FVector::ZeroVector;
	AActor* Hit = PickAt(PC, Point, &Ground, false);    // a foe or the tower only where the pointer is on the thing itself
	if (AVLGalleon::OrderAttackFromView(this, Hit))
	{
		return true;            // (2026-12-01) a galleon is the selection and the click is on a foe's thing: its guns' mark
	}
	if (AVLTroopShip::OrderFromView(this, PC, Point, Ground, bQueue))
	{
		return true;            // a troop ship is the selection: it sails there (Shift: one more point of its course)
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("order at %.0f %.0f of the view: %d unit(s), ground %s, on %s"), Point.X, Point.Y, Units.Num(), *Ground.ToCompactString(), *GetNameSafe(Hit));
	return OrderOn(Units, Hit, Ground, bRun, bQueue);
}

bool AVLKing::AttackGroundOn(const TArray<AVLKing*>& Units, AActor* Hit, const FVector& InGround, bool bRun)
{
	UVLCommand* Command = UVLCommand::Get(this);
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Command || !Battle)
	{
		return false;
	}
	TArray<AVLKing*> Shooters = Units.FilterByPredicate([this](const AVLKing* U) { return U != this && UVLCommand::CanAttackGround(U); });
	if (Shooters.Num() == 0)
	{
		// (the owner, 2026-12-10: blades ordered to attack nothing: refused, with a word why)
		Battle->PushAlert(Units.Num() > 0 ? TEXT("Attack ground: only archers and catapults shoot at the ground") : TEXT("Attack ground: select archers or catapults first"));
		Battle->Play2D(TEXT("S_UIError"), 0.4f);
		return false;
	}
	// a foe's unit: they attack him (a right click's order)
	if (AVLKing* Foe = Cast<AVLKing>(Hit); Foe && Foe->IsAlive() && Battle->IsHostile(Foe, Shooters[0]->Team))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("attack ground on %s: an attack"), *Foe->GetDisplayName());
		return Command->OrderChain(Shooters, Foe, Foe->GetActorLocation(), bRun, Command->SelectionFormation(), false);
	}
	// (the owner, 2026-12-11: no friendly fire) one of their own side's units, buildings or ships: refused, with a word
	if (Battle->IsFriendly(Hit, Shooters[0]->Team))
	{
		Battle->PushAlert(TEXT("Attack ground: not at your own"));
		Battle->Play2D(TEXT("S_UIError"), 0.4f);
		UE_LOG(LogSovereignRealms, Log, TEXT("attack ground on %s: refused (their own side's)"), *Hit->GetName());
		return false;
	}
	// a foe's building: the archers at a point of its walls facing them, the catapults at its middle (a stone's blast
	// takes a building it lands in; its walls may be nearer than its least distance)
	if (Hit && Battle->FindBuilding(Hit) && Battle->IsHostile(Hit, Shooters[0]->Team))
	{
		const TArray<AVLKing*> Bows = Shooters.FilterByPredicate([](const AVLKing* U) { return !UVLCatapultCombat::CanFight(U); });
		const TArray<AVLKing*> Siege = Shooters.FilterByPredicate([](const AVLKing* U) { return UVLCatapultCombat::CanFight(U); });
		int32 Ordered = 0;
		if (Bows.Num() > 0)
		{
			FVector Mid = FVector::ZeroVector;
			for (const AVLKing* U : Bows)
			{
				Mid += U->GetActorLocation() / Bows.Num();
			}
			Ordered += Command->OrderAttackGround(Bows, Battle->AimPoint(Hit, Mid), bRun);
		}
		if (Siege.Num() > 0)
		{
			Ordered += Command->OrderAttackGround(Siege, BuildingMiddle(Hit), bRun);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("attack ground on %s: %d shooter(s) of %d"), *Hit->GetName(), Ordered, Units.Num());
		return Ordered > 0;
	}
	if (InGround.IsZero())
	{
		return false;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("attack ground at %s (on %s): %d shooter(s) of %d"), *InGround.ToCompactString(), *GetNameSafe(Hit), Shooters.Num(), Units.Num());
	return Command->OrderAttackGround(Shooters, InGround, bRun) > 0;
}

FVector AVLKing::BuildingMiddle(const AActor* Building)
{
	FVector Origin, Extent;
	Building->GetActorBounds(true, Origin, Extent);
	return FVector(Origin.X, Origin.Y, Origin.Z - Extent.Z + 100.f);
}

bool AVLKing::BuildingFireAt(AActor* Building, const FVector2D& Point)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* B = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!PC || !B)
	{
		return false;
	}
	FVector Ground = FVector::ZeroVector;
	AActor* Hit = PickAt(PC, Point, &Ground, false);
	return BuildingFireOn(Building, Hit, Ground);
}

bool AVLKing::BuildingFireOn(AActor* Building, AActor* Hit, const FVector& InGround)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* B = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!B)
	{
		return false;
	}
	FVector Ground = InGround;
	if (Hit == Building)
	{
		// on itself: it shoots by itself again
		const bool bWas = B->bForceAim;
		Battle->OrderBuildingFire(Building, FVector::ZeroVector, nullptr, true);
		Battle->PushAlert(bWas ? FString::Printf(TEXT("The %s shoots by itself again"), *B->Name) : FString::Printf(TEXT("Pick the ground or a foe: the %s shoots there"), *B->Name));
		return bWas;
	}
	if (Battle->IsFriendly(Hit, B->Team))
	{
		// (the owner, 2026-12-11: no friendly fire) one of its own side's units, buildings or ships: refused, with a word
		Battle->PushAlertTo(B->Team, FString::Printf(TEXT("The %s does not shoot at your own"), *B->Name));
		Battle->Play2DTo(B->Team, TEXT("S_UIError"), 0.4f);
		UE_LOG(LogSovereignRealms, Log, TEXT("%s: attack ground on %s refused (its own side's)"), *B->Name, *Hit->GetName());
		return false;
	}
	AActor* On = nullptr;
	if (AVLKing* Foe = Cast<AVLKing>(Hit); Foe && Foe->IsAlive() && Battle->IsHostile(Foe, B->Team))
	{
		On = Foe;
		Ground = Foe->GetActorLocation();
	}
	else if (Hit && Battle->FindBuilding(Hit) && Battle->IsHostile(Hit, B->Team))
	{
		// (a watch tower's or the castle's arrows: a point of its walls facing them; a catapult tower's boulder: its middle)
		On = Hit;
		Ground = B->Kind == EVLBuilding::CatapultTower ? BuildingMiddle(Hit) : Battle->AimPoint(Hit, Building->GetActorLocation());
	}
	if (Ground.IsZero())
	{
		return false;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("%s: attack ground at %s (on %s)"), *B->Name, *Ground.ToCompactString(), *GetNameSafe(On));
	return Battle->OrderBuildingFire(Building, Ground, On);       // (the HUD marks where it shoots: DrawGroundAims)
}

bool AVLKing::OrderOn(TArray<AVLKing*> Units, AActor* Hit, const FVector& InGround, bool bRun, bool bQueue, AVLKing* Rejoin)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || Units.Num() == 0 || InGround.IsZero())
	{
		return false;
	}
	// (dev mode's control switch, Both: a selection of both sides' units. Each side takes the order as its own: a unit
	// of the other side is a foe to one and a friend to the other)
	const int32 Side = Units[0] ? Units[0]->Team : Team;
	if (Units.ContainsByPredicate([Side](const AVLKing* U) { return U && U->Team != Side; }))
	{
		bool bAny = false;
		for (const int32 Each : { UVLBattle::Player, UVLBattle::Enemy })
		{
			if (TArray<AVLKing*> Part = Units.FilterByPredicate([Each](const AVLKing* U) { return U && U->Team == Each; }); Part.Num() > 0)
			{
				bAny |= OrderOn(Part, Hit, InGround, bRun, bQueue, Rejoin);
			}
		}
		return bAny;
	}
	// a click off the playable map (the sea, the backdrop round it, zoomed all the way out): the nearest ground of the
	// map instead (UVLGrid::SnapToLand). (A troop ship's own course is not this: AVLTroopShip::OrderFromView.)
	FVector Ground = InGround;
	if (const UVLGrid* Grid = UVLGrid::Get(this); Grid && !Hit && Units[0])
	{
		const FVector From = Units[0]->GetFeet();
		Ground = Grid->SnapToLand(InGround, &From);
		if (!Ground.Equals(InGround, 1.f))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("order off the map at %s: to the nearest ground of it, %s"), *InGround.ToCompactString(), *Ground.ToCompactString());
		}
	}
	// a troop ship of their side: they go aboard it (AVLTroopShip::OrderBoard)
	if (AVLTroopShip* Ship = Cast<AVLTroopShip>(Hit); Ship && Ship->GetTeam() == Side)
	{
		Ship->OrderBoard(Units, bRun);
		return true;
	}
	// one of the player's own troops (or anyone of the selection itself, as a platoon's member): the others follow
	// it; members of its platoon following it make it the platoon's leader. (King David and Builders not in the
	// selection are guarded, below.)
	if (AVLKing* Lead = Cast<AVLKing>(Hit); Lead && Lead->Team == Side && Lead->IsAlive())
	{
		const bool bInSelection = Units.Contains(Lead);
		if (bInSelection || (Lead->IsTroop() && !UVLBuilderWork::IsBuilder(Lead)))
		{
			Units.Remove(Lead);
			return Units.Num() > 0 && Command->OrderFollow(Units, Lead) > 0;
		}
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	// Builders and a site or a damaged building of their side: they go to work on it (VLConstruction.*); the rest of
	// the selection takes the order as usual
	// Builders and a loose rock or boulder (the pointer on it): they go and clear it (VLRocks.*). The rest of the
	// selection takes the order as usual
	if (UVLRocks* Rocks = UVLRocks::Get(this); Rocks && (!Hit || UVLRocks::IsRock(Hit))
		&& Units.ContainsByPredicate([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); }))
	{
		if (AActor* Rock = UVLRocks::IsRock(Hit) ? Hit : Rocks->RockAt(Ground, 15.f); Rock && Rocks->OrderClear(Units, Rock, bQueue))
		{
			Units.RemoveAll([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); });
			if (Units.Num() == 0)
			{
				return true;
			}
		}
	}
	// Builders and a tree of the forest (the pointer on its trunk or its crown: the ray from the camera through the
	// point the click found, against each tree's boxes): they go and fell it (VLTrees.*). The rest as usual
	if (UVLTrees* Trees = UVLTrees::Get(this); Trees && (!Hit || UVLTrees::IsTree(Hit))
		&& Units.ContainsByPredicate([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); }))
	{
		UVLTrees::FHit Tree;
		const APlayerController* PC = Cast<APlayerController>(GetController());
		if (PC && PC->IsLocalController() && PC->PlayerCameraManager)
		{
			const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
			const float Far = FVector::Dist(Eye, Ground);
			Trees->PickOnRay(Eye, (Ground - Eye).GetSafeNormal(), Far + 60.f, Tree);
		}
		else
		{
			Trees->PickNear(Ground, 90.f, Tree);       // (no camera of this game's: the trunk nearest the point)
		}
		if (Tree.IsValid() && Trees->OrderClear(Units, Tree.Foot, bQueue))
		{
			Units.RemoveAll([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); });
			if (Units.Num() == 0)
			{
				return true;
			}
		}
	}
	// Builders and a free gold mine (a neutral one, or one fallen and abandoned): they claim it (the mine's price; it
	// is theirs when they have worked it through). The rest of the selection takes the order as usual
	if (UVLConstruction* Construction = UVLConstruction::Get(this); Hit && Construction && Construction->IsFreeMine(Hit)
		&& Units.ContainsByPredicate([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); }))
	{
		Construction->ClaimMine(Hit, Side, Units.FilterByPredicate([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); }), nullptr, false, bQueue);      // (refused: it says why; Shift: queued)
		Units.RemoveAll([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); });
		if (Units.Num() == 0)
		{
			return true;
		}
	}
	if (UVLConstruction* Construction = UVLConstruction::Get(this); Hit && Battle && Battle->TeamOf(Hit) == Side && Construction && Construction->OrderWork(Units, Hit, true, bQueue))
	{
		Units.RemoveAll([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); });
		if (Units.Num() == 0)
		{
			return true;
		}
	}
	// Shift with Builders: a walk on the end of their queues (after their jobs too, not only their walks)
	// (not on a foe: Builders take no part in an attack)
	if (UVLConstruction* Construction = UVLConstruction::Get(this); bQueue && Construction && !(Hit && Battle && Battle->IsHostile(Hit, Side))
		&& Construction->QueueMove(Units, Ground, bRun))
	{
		Units.RemoveAll([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); });
		if (Units.Num() == 0)
		{
			return true;
		}
	}
	if (Hit && Battle && Battle->IsHostile(Hit, Side) && (Cast<AVLTroopShip>(Hit) || Units.ContainsByPredicate([](const AVLKing* U) { return UVLCommand::CanAttack(U); })))     // (a foe's ship: any troops storm it, UVLCommand::OrderChain)
	{
		// a foe (a unit, a building): attack it; Shift: after what they are doing, on the end of their chain
		Command->OrderChain(Units, Hit, Ground, bRun, Command->SelectionFormation(), bQueue, Rejoin);
	}
	else if (UVLCommand::bAllowTroopsUpTowers && Hit && UVLCommand::IsTower(Hit) && (!Battle || Battle->TeamOf(Hit) == Side || Battle->TeamOf(Hit) == UVLBattle::Neutral)
		&& Units.ContainsByPredicate([](const AVLKing* U) { return U->IsRanged(); }))
	{
		Command->OrderGarrison(Units, Hit, bRun);       // onto the watch tower
	}
	else if (Hit && !bQueue && Command->CanBeGuarded(Hit, Side) && Units.ContainsByPredicate([](const AVLKing* U) { return U->GetKind() != TEXT("Builder"); }))
	{
		// one of the player's own buildings, Builders or King David: the troops guard it (the main game's right
		// click); Builders with them go there
		Command->OrderGuard(Units, Hit);
		TArray<AVLKing*> Builders = Units.FilterByPredicate([](const AVLKing* U) { return U->GetKind() == TEXT("Builder"); });
		if (Builders.Num() > 0)
		{
			Command->OrderMove(Builders, Ground, bRun, Command->SelectionFormation(), bQueue);
		}
	}
	else if (bQueue && Units.ContainsByPredicate([Command](const AVLKing* U) { return Command->HasQueuedOrders(U); }))
	{
		// Shift with a queue under way (a chain of orders, an attack-move, an attack they were ordered into): the walk goes
		// on its end, first in first out (UVLCommand::HasQueuedOrders)
		Command->OrderChain(Units, nullptr, Ground, bRun, Command->SelectionFormation(), true, Rejoin);
	}
	else
	{
		Command->OrderMove(Units, Ground, bRun, Command->SelectionFormation(), bQueue);
	}
	return true;
}

// ------------------------------------------------------------------------------------------------ the hero view's commands

bool AVLKing::HeroCrossPoint(APlayerController* PC, FVector2D& Out) const
{
	if (!PC)
	{
		return false;
	}
	if (HeroTestAimTime > 0.f)
	{
		return PC->ProjectWorldLocationToScreen(HeroTestAim, Out);     // (vl.HeroAim: as if the crosshair were there)
	}
	if (bMouseLookActive)
	{
		int32 SX = 0, SY = 0;
		PC->GetViewportSize(SX, SY);
		Out = FVector2D(SX * 0.5f, SY * CrosshairY());
		return SX > 0;
	}
	float MX = 0.f, MY = 0.f;
	if (!PC->GetMousePosition(MX, MY))
	{
		return false;
	}
	Out = FVector2D(MX, MY);
	return true;
}

bool AVLKing::HeroClickSelects(APlayerController* PC, AVLKing** OutUnit) const
{
	if (OutUnit)
	{
		*OutUnit = nullptr;
	}
	if (!PC || !bHeroMode)
	{
		return false;
	}
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl) || PC->IsInputKeyDown(EKeys::LeftCommand)
		|| PC->IsInputKeyDown(EKeys::RightCommand);
	if (bCtrl)
	{
		return false;                       // (Ctrl / Cmd + click: an order, the right click's)
	}
	AVLKing* Hover = HeroHover.Get();
	if (HeroTestAimTime > 0.f || !Hover)
	{
		FVector2D Cross;
		Hover = HeroCrossPoint(PC, Cross) ? Cast<AVLKing>(PickAt(PC, Cross, nullptr, false, this)) : nullptr;
	}
	const bool bOwn = Hover && Hover->Team == Team && Hover->IsAlive() && Hover != this;
	if (OutUnit && bOwn)
	{
		*OutUnit = Hover;
	}
	return IsCommandMode() && bOwn;        // in command mode a click on one of his own selects it; else it is the unit's own blow
}

bool AVLKing::HeroPick(APlayerController* PC, AActor*& OutHit, FVector& OutGround) const
{
	OutHit = nullptr;
	OutGround = FVector::ZeroVector;
	FVector Origin, Dir;
	FVector2D Cross;
	if (!PC || !HeroCrossPoint(PC, Cross) || !PC->DeprojectScreenPositionToWorld(Cross.X, Cross.Y, Origin, Dir))
	{
		return false;
	}
	// a unit drawn under it (never this one), as a click in the overview finds it
	FVector PickGround = FVector::ZeroVector;
	AActor* Picked = PickAt(PC, Cross, &PickGround, false, this);
	if (AVLKing* Unit = Cast<AVLKing>(Picked))
	{
		OutHit = Unit;
		OutGround = Unit->GetFeet();
		return true;
	}
	// (2026-12-03) a ship (its hull has no collision: the pointer's boxes), as a click in the overview finds it: a foe's
	// to attack (a galleon's mark, or troops sent at it), one's own to select or board. Never the one he stands on.
	float ShipT = 0.f;
	if (AVLTroopShip* Ship = Cast<AVLTroopShip>(Picked); Ship && Ship->IsAfloat() && Ship != AVLTroopShip::DeckOf(this) && Ship != AVLTroopShip::Of(this)
		&& !(AVLTroopShip::Pick(GetWorld(), Origin, Dir, 1e6f, &ShipT) == Ship && ShipT < 150.f))    // (not one the camera is in: the hero by its side)
	{
		OutHit = Ship;
		OutGround = PickGround.IsZero() ? Ship->HullAimPoint(Origin) : PickGround;
		return true;
	}
	// else what the aim meets ahead of him (as the sword's and the bow's aim: nothing between the camera and him)
	bool bSky = false;
	AActor* Struck = nullptr;
	FVector Point;
	if (!GetAimPointAlong(Origin, Dir, Point, 3000.f, &bSky, &Struck) || bSky)
	{
		return false;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (Struck && (Cast<AVLKing>(Struck) || Struck->ActorHasTag(TEXT("Selectable")) || (Battle && Battle->FindBuilding(Struck))))
	{
		OutHit = Struck;
	}
	OutGround = Point;
	return true;
}

bool AVLKing::HeroOrder(APlayerController* PC, bool bRun, bool bQueue)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return false;
	}
	TArray<AVLKing*> Units;
	Command->GetSelection(Units);
	Units.Remove(this);             // (the one played is the player's to move)
	if (Units.Num() == 0)
	{
		return false;
	}
	AActor* Hit = nullptr;
	FVector Ground;
	if (!HeroPick(PC, Hit, Ground))
	{
		return false;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("hero order: %d unit(s), ground %s, on %s%s"), Units.Num(), *Ground.ToCompactString(), *GetNameSafe(Hit), bQueue ? TEXT(" (queued)") : TEXT(""));
	return OrderOn(Units, Hit, Ground, bRun, bQueue);
}

void AVLKing::HeroCommanded(TArray<AVLKing*>& Out, bool* bOutFollowers) const
{
	Out.Reset();
	if (bOutFollowers)
	{
		*bOutFollowers = false;
	}
	const UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || !IsHero())
	{
		return;                     // (only the heroes command)
	}
	// the selection (never the unit played); else those following him; else his platoon
	Command->GetSelection(Out);
	Out.Remove(const_cast<AVLKing*>(this));
	if (Out.Num() == 0)
	{
		// (and those off on a chain of attacks who fall in behind him again after it: still his to command)
		Command->GetFollowers(this, Out);
		TArray<UVLCommand::FChainView> Chains;
		Command->GetChains(Chains);
		for (const UVLCommand::FChainView& C : Chains)
		{
			if (C.Rejoin == this)
			{
				for (AVLKing* M : C.Members)
				{
					Out.AddUnique(M);
				}
			}
		}
		if (bOutFollowers)
		{
			*bOutFollowers = Out.Num() > 0;
		}
	}
	if (Out.Num() == 0)
	{
		Command->GetPlatoon(Command->PlatoonIndexOf(this), Out);
		Out.Remove(const_cast<AVLKing*>(this));
	}
}

void AVLKing::SetCommandMode(bool bOn)
{
	if (bOn == bCommandMode)
	{
		return;
	}
	bCommandMode = bOn;
	bCommandChain = false;
	if (UVLCommand* Command = UVLCommand::Get(this); Command && !bOn && Command->IsPatrolDrafting())
	{
		Command->CancelPatrolDraft();
	}
	bChainHeldByTest = false;
	HeroLastClicked = nullptr;
	if (!bOn && Cast<AVLTroopShip>(Selected.Get()))
	{
		Selected = this;        // (2026-12-03: a ship selected in command mode is let go with it)
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("hero: command mode %s"), bOn ? TEXT("on") : TEXT("off"));
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->Play2D(TEXT("S_UIClick"), 0.5f);
	}
}

void AVLKing::GetKingsGuard(TArray<AVLKing*>& Out, int32* OutWhose) const
{
	// the king's guard: the troops of the platoon King David is in (platoon 1 from the start of a match), not King
	// David himself, not the unit played, not those on a tower's lookout or aboard a ship (garrisoned)
	Out.Reset();
	if (OutWhose)
	{
		*OutWhose = 0;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLCommand* Command = UVLCommand::Get(this);
	if (!Battle || !Command || !IsHero())
	{
		return;                             // (only the heroes command: a troop or the Spy played has no guard)
	}
	const AVLKing* David = nullptr;
	for (AVLKing* U : Battle->AllUnits())
	{
		if (U && U->Team == Team && !U->IsTroop() && !U->bAmbient)
		{
			David = U;
			break;
		}
	}
	const int32 P = David ? Command->PlatoonIndexOf(David) : INDEX_NONE;
	TArray<AVLKing*> Members;
	auto Take = [&](const TArray<AVLKing*>& From)
	{
		for (AVLKing* U : From)
		{
			if (U && U != this && U != David && U->IsAlive() && U->IsTroop() && !U->bTowerGuard && !U->IsGarrisoned())
			{
				Out.AddUnique(U);
			}
		}
	};
	if (IsJonathan())
	{
		// (2026-12-07) Jonathan played commands as King David does: the platoon he leads (his own; King David's while
		// he is played in it: UVLCommand::HeroIn), else those following him. The King's guard is the King's: never
		// while he lives; with the King fallen the platoon he fell from is Jonathan's to command too (with his own)
		int32 Whose = 0;
		if (const int32 Own = Command->PlatoonIndexOf(this); Own != INDEX_NONE && Command->GetPlatoonLeader(Own) == this)
		{
			Command->GetPlatoon(Own, Members);
			Take(Members);
			Whose = Out.Num() > 0 ? 1 : 0;
		}
		if (Out.Num() == 0)
		{
			Command->GetFollowers(this, Members);
			Take(Members);
			Whose = Out.Num() > 0 ? 2 : 0;
		}
		if (OutWhose)
		{
			*OutWhose = Whose;
		}
		const bool bKingDown = P == INDEX_NONE && (!David || David->IsDead());
		if (bKingDown)
		{
			Command->GetPlatoon(Command->GetFallenKingPlatoon(), Members);
			Take(Members);
		}
		return;
	}
	if (P == INDEX_NONE)
	{
		return;
	}
	Command->GetPlatoon(P, Members);
	Take(Members);
}

void AVLKing::GetCommandPlanned(TArray<AVLKing*>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<AVLKing>& W : CommandPlanned)
	{
		if (AVLKing* U = W.Get(); U && U->IsAlive())
		{
			Out.Add(U);
		}
	}
}

void AVLKing::EndCommandChain()
{
	bChainHeldByTest = false;
	if (!bCommandChain)
	{
		return;
	}
	bCommandChain = false;
	if (UVLCommand* Command = UVLCommand::Get(this))
	{
		Command->ClearSelection();      // the chain is given: they keep it, and the next selection starts empty
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("hero command: the Shift chain is given; the selection let go"));
}

void AVLKing::CommandSelect(APlayerController* PC, bool bShift)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return;
	}
	AActor* Hit = nullptr;
	FVector Ground;
	HeroPick(PC, Hit, Ground);
	AVLKing* HitUnit = Cast<AVLKing>(Hit);
	if (HitUnit && HitUnit->Team == Team && HitUnit->IsAlive() && HitUnit != this)
	{
		// one of his own: selected alone (Shift: added or taken out); twice quickly: played. (Never a guard order: a
		// friend is guarded with a right click on King David, a Builder or a building.)
		const double Now = GetWorld()->GetRealTimeSeconds();
		if (!bShift && HeroLastClicked.Get() == HitUnit && Now - HeroLastClickTime < 0.4)
		{
			HeroLastClicked = nullptr;
			TakeControlOf(HitUnit);
			return;
		}
		HeroLastClicked = HitUnit;
		HeroLastClickTime = Now;
		if (bShift)
		{
			Command->Toggle(HitUnit);
		}
		else
		{
			Command->Select({ HitUnit });
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("hero command mode: select %s%s (%d selected)"), *HitUnit->GetDisplayName(), bShift ? TEXT(" toggled") : TEXT(""), Command->NumSelected());
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->Play2D(TEXT("S_UIClick"), 0.4f);
		}
		if (Cast<AVLTroopShip>(Selected.Get()))
		{
			Selected = this;                // (troops now: the ship is let go)
		}
		return;
	}
	HeroLastClicked = nullptr;
	// (2026-12-03) one of his own ships: it is the selection, as a click on it in the overview makes it (a galleon is
	// then ordered with the right click: a foe's thing its mark, the water its course)
	if (AVLTroopShip* Ship = Cast<AVLTroopShip>(Hit); Ship && Ship->GetTeam() == Team && Ship->IsAfloat())
	{
		AVLTroopShip::ClickShip(this, Ship, bShift);       // (2026-12-10: Shift adds or takes out, as the overview's)
		UE_LOG(LogSovereignRealms, Log, TEXT("hero command mode: select the ship %s (%s)%s"), *Ship->GetName(), Ship->KindName(), bShift ? TEXT(" toggled") : TEXT(""));
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->Play2D(TEXT("S_UIClick"), 0.4f);
		}
		return;
	}
	if (!bShift && Cast<AVLTroopShip>(Selected.Get()))
	{
		Selected = this;                    // (a click off it: the ship is let go)
	}
	if (!bShift && Command->NumSelected() > 0)
	{
		Command->ClearSelection();          // a click off his own: the selection is let go
		UE_LOG(LogSovereignRealms, Log, TEXT("hero command mode: selection let go (clicked %s)"), *GetNameSafe(Hit));
	}
}

bool AVLKing::CommandOrder(APlayerController* PC, bool bQueue, bool bGround)
{
	UVLCommand* Command = UVLCommand::Get(this);
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Command)
	{
		return false;
	}
	const double Now = GetWorld()->GetRealTimeSeconds();
	const bool bDouble = !bQueue && Now - HeroLastOrderTime < 0.35;
	HeroLastOrderTime = Now;
	TArray<AVLKing*> Units;
	Command->GetSelection(Units);
	Units.Remove(this);
	// (2026-12-03) a ship of his is the selection: a galleon fires on the foe's thing at the crosshair (its mark), else
	// the ship sails there, as the overview's right click (AVLKing::OrderAt)
	if (Units.Num() == 0 && AVLTroopShip::Selected(this))
	{
		AActor* Hit = nullptr;
		FVector Ground;
		FVector2D Cross;
		if (!HeroPick(PC, Hit, Ground) || !HeroCrossPoint(PC, Cross))
		{
			return false;
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("hero command mode: order the ship %s, on %s, ground %s%s"), *AVLTroopShip::Selected(this)->GetName(), *GetNameSafe(Hit), *Ground.ToCompactString(),
			bQueue ? TEXT(" (queued)") : TEXT(""));
		return AVLGalleon::OrderAttackFromView(this, Hit) || AVLTroopShip::OrderFromView(this, PC, Cross, Ground, bQueue);
	}
	if (Units.Num() == 0 && bDouble)
	{
		// the second right click of a quick pair: the units just ordered (and let go) go at a run
		for (const TWeakObjectPtr<AVLKing>& W : CommandLastOrdered)
		{
			if (AVLKing* U = W.Get(); U && U->IsAlive())
			{
				Units.Add(U);
			}
		}
	}
	bool bAll = false;
	if (Units.Num() == 0)
	{
		// nobody selected: the king's guard takes it (GetKingsGuard: King David's platoon)
		GetKingsGuard(Units);
		bAll = true;
	}
	if (Units.Num() == 0)
	{
		if (Battle)
		{
			Battle->PushAlert(IsJonathan() ? TEXT("No troops to command: select troops (left click), or form a platoon with you in it (Ctrl + 1-6)")
				: TEXT("No guard: King David's platoon has no troops. Select troops (left click) to command them"));
			Battle->Play2D(TEXT("S_UIError"), 0.4f);
		}
		return false;
	}
	AActor* Hit = nullptr;
	FVector Ground;
	if (!HeroPick(PC, Hit, Ground))
	{
		return false;                       // (the sky)
	}
	if (FVector2D Cross; HeroTestAimTime <= 0.f && HeroCrossPoint(PC, Cross) && PickAt(PC, Cross, nullptr, false) == this)
	{
		Hit = this;                         // the pointer on him: they guard him (OrderOn)
		Ground = GetFeet();
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("hero command mode: order %d unit(s)%s, ground %s, on %s%s%s%s"), Units.Num(), bAll ? TEXT(" (the king's guard: nobody selected)") : TEXT(""),
		*Ground.ToCompactString(), *GetNameSafe(Hit), bQueue ? TEXT(" (queued)") : TEXT(""), bDouble ? TEXT(" (at a run)") : TEXT(""), bGround ? TEXT(" (attack ground)") : TEXT(""));
	if (bGround ? !AttackGroundOn(Units, Hit == this ? nullptr : Hit, Ground, OrderRuns(PC, bDouble)) : !OrderOn(Units, Hit, Ground, OrderRuns(PC, bDouble), bQueue))
	{
		return false;
	}
	AVLGameMode::PlayOrderSound(this);
	CommandLastOrdered.Reset();
	for (AVLKing* U : Units)
	{
		CommandLastOrdered.Add(U);
		CommandPlanned.AddUnique(U);
	}
	if (bQueue)
	{
		bCommandChain = true;               // let go when Shift is (HeroCommands)
	}
	else
	{
		bCommandChain = false;
		Command->ClearSelection();          // given: they keep it, and the next selection starts empty
	}
	return true;
}

bool AVLKing::HeroCommands(APlayerController* PC, bool bClickSpent)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return false;
	}
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl) || PC->IsInputKeyDown(EKeys::LeftCommand)
		|| PC->IsInputKeyDown(EKeys::RightCommand);
	auto Order = [&]()
	{
		// at a run (OrderRuns: Alt for a walk); Shift: on the end of their pathways (Builders: their queues)
		const double Now = GetWorld()->GetRealTimeSeconds();
		const bool bDouble = Now - HeroLastOrderTime < 0.35;
		HeroLastOrderTime = Now;
		if (HeroOrder(PC, OrderRuns(PC, bDouble), bShift))
		{
			AVLGameMode::PlayOrderSound(this);
		}
	};
	// what the crosshair is on (a unit), for the HUD's hint and the click below
	HeroTestAimTime = FMath::Max(0.f, HeroTestAimTime - GetWorld()->GetDeltaSeconds());
	{
		FVector2D Cross;
		HeroHover = HeroCrossPoint(PC, Cross) ? Cast<AVLKing>(PickAt(PC, Cross, nullptr, false, this)) : nullptr;
		AVLKing* Own = nullptr;
		HeroClickSelects(PC, &Own);
		bHeroHoverSelect = Own != nullptr;  // (the hint: in command mode a click selects it)
	}
	bool bTook = bClickSpent;
	if (!IsHero())
	{
		// (2026-12-07, the owner: only the heroes command) a troop or the Spy played gives no orders: no command mode,
		// no right click order, no follow me, no platoon keys; it fights with its own blow or shot
		SetCommandMode(false);
		if (bClickSpent)
		{
			HeroClickFrame = GFrameCounter;  // (the interface's click: not a swing)
		}
		if ((PC->WasInputKeyJustPressed(EKeys::R) && !bCtrl) || PC->WasInputKeyJustPressed(EKeys::C))
		{
			if (UVLBattle* Battle = UVLBattle::Get(this))
			{
				Battle->PushAlert(TEXT("Only King David and Jonathan command troops"));
				Battle->Play2D(TEXT("S_UIError"), 0.4f);
			}
		}
		return bTook;
	}
	// R: command mode on / off (IsCommandMode)
	if (PC->WasInputKeyJustPressed(EKeys::R) && !bCtrl)
	{
		SetCommandMode(!bCommandMode);
	}
	// those ordered from command mode stay in its plan while they are on that order
	CommandPlanned.RemoveAll([Command](const TWeakObjectPtr<AVLKing>& W)
		{
			const AVLKing* U = W.Get();
			return !U || !U->IsAlive() || !(U->IsOnOrder() || Command->HasChain(U) || UVLCommand::IsInOrderedFight(U));
		});
	if (bCommandMode)
	{
		// P: draft a patrol for the selection (nobody selected: the king's guard): left clicks drop its points at the
		// crosshair, Enter starts it (and lets the selection go), a right click (or Esc) cancels
		if (PC->WasInputKeyJustPressed(EKeys::P))
		{
			TArray<AVLKing*> Units;
			Command->GetSelection(Units);
			Units.Remove(this);
			if (Units.Num() == 0)
			{
				GetKingsGuard(Units);
			}
			Command->BeginPatrolDraft(Units);
			if (UVLBattle* Battle = UVLBattle::Get(this))
			{
				Battle->Play2D(Units.Num() > 0 ? TEXT("S_UIClick") : TEXT("S_UIError"), 0.4f);
			}
		}
		if (Command->IsPatrolDrafting())
		{
			if (!bClickSpent && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
			{
				HeroClickFrame = GFrameCounter;     // (a point, not a swing)
				AActor* Hit = nullptr;
				FVector Ground;
				if (HeroPick(PC, Hit, Ground))
				{
					Command->AddPatrolDraftPoint(Ground);
				}
				return true;
			}
			if (PC->WasInputKeyJustPressed(EKeys::RightMouseButton))
			{
				Command->CancelPatrolDraft();
				UE_LOG(LogSovereignRealms, Log, TEXT("patrol draft: cancelled (right click)"));
				return bClickSpent;
			}
			if (PC->WasInputKeyJustPressed(EKeys::Enter))
			{
				TArray<AVLKing*> Units;
				if (Command->FinishPatrolDraft(&Units))
				{
					AVLGameMode::PlayOrderSound(this);
					for (AVLKing* U : Units) { CommandPlanned.AddUnique(U); }
					Command->ClearSelection();      // given: they keep it, the next selection starts empty
					bCommandChain = false;
				}
			}
			return bClickSpent;
		}
		// command mode: a left click on one of his own selects it, a right click orders (at the crosshair)
		if (bClickSpent)
		{
			HeroClickFrame = GFrameCounter;  // (the interface's click)
		}
		else if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && (bCtrl || HeroClickSelects(PC) || [&]()
			{
				// (2026-12-03) or one of his own ships: CommandSelect makes it the selection
				AActor* Hit = nullptr;
				FVector Ground;
				const AVLTroopShip* Ship = HeroPick(PC, Hit, Ground) ? Cast<AVLTroopShip>(Hit) : nullptr;
				return Ship && Ship->GetTeam() == Team;
			}()))
		{
			// a left click selects only on one of his own under the crosshair (Shift adds; twice: play it); on a foe,
			// a building, the ground or the sky it is his own blow or shot, as out of command mode (the owner,
			// 2026-11-24). Ctrl / Cmd + click: the right click's order (a trackpad's).
			if (bCtrl)
			{
				HeroClickFrame = GFrameCounter;
				bTook = true;
				CommandOrder(PC, bShift);
			}
			else
			{
				CommandSelect(PC, bShift);  // (and still his blow: a left click never stops the hero's attack in command mode, the owner 2026-11-24)
			}
			if (PC->GetPawn() != this)
			{
				return true;                // (took control of another)
			}
		}
		// the right click orders at the crosshair (the mouse still looks round; with the pointer shown, as C's postcard
		// shows it, a click let go without dragging, as in the overview)
		if (bMouseLookActive ? PC->WasInputKeyJustPressed(EKeys::RightMouseButton) : (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f))
		{
			CommandOrder(PC, bShift, bCtrl);        // (Ctrl / Cmd: attack ground at the crosshair)
		}
		// the end of a Shift chain: Shift let go (the chain is theirs; the selection goes)
		if (bCommandChain && !bShift && !bChainHeldByTest)
		{
			EndCommandChain();
		}
	}
	else if (bClickSpent)
	{
		HeroClickFrame = GFrameCounter;      // (the interface's click: not a swing, a bash or a lock)
	}
	else if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		if (bCtrl)
		{
			Order();                        // Ctrl / Cmd + click: an order (the archer's and the spy's, a trackpad's)
			bTook = true;
		}
		if (bTook)
		{
			HeroClickFrame = GFrameCounter;  // (not a swing, a bash or a lock)
		}
	}
	// (R was a command at the crosshair, a779f80; since 2026-11-24 it turns command mode on and off, above, and the
	// Option / Alt + click commands are gone: command mode does them. In the hero view Home puts the camera back.)
	if (PC->GetPawn() != this)
	{
		return true;                        // (took control of another)
	}
	// out of command mode the right button orders the selection, unless the unit played uses it (the archer's bow, the
	// spy's glass). With the pointer shown a right drag turns the view, so then the order is on a click let go without
	// dragging, as in the overview.
	if (!bCommandMode && !bRightMouseAims)
	{
		if (bMouseLookActive ? PC->WasInputKeyJustPressed(EKeys::RightMouseButton) : (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f))
		{
			Order();
		}
	}
	// 1..6: select platoon N (as in the overview)
	static const FKey Digits[UVLCommand::MaxPlatoons] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six };
	for (int32 i = 0; i < UVLCommand::MaxPlatoons; ++i)
	{
		if (PC->WasInputKeyJustPressed(Digits[i]) && !bCtrl && !bShift)
		{
			TArray<AVLKing*> Members;
			Command->GetPlatoon(i, Members);
			if (Members.Num() > 0)
			{
				Command->Select(Members);
				if (UVLBattle* Battle = UVLBattle::Get(this))
				{
					Battle->Play2D(TEXT("S_UIClick"), 0.4f);
				}
			}
		}
	}
	// G: "follow me": the selection (none selected: his platoon) falls in behind the one played; his own platoon's
	// members following him make him its leader (FollowMe; the HUD's Follow me button by the health bar does the same)
	// (2026-12-07, the owner: C, was G; a toggle: again, they stop following and stand)
	if (PC->WasInputKeyJustPressed(EKeys::C))
	{
		FollowMe();
	}
	return bTook;
}

bool AVLKing::IsFollowMeOn() const
{
	const UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || !IsHero())
	{
		return false;
	}
	TArray<AVLKing*> Now;
	Command->GetFollowers(this, Now);
	return Now.ContainsByPredicate([this](const AVLKing* U) { return U && U->IsAlive() && U->Team == Team; });
}

void AVLKing::GetFollowMeUnits(TArray<AVLKing*>& Out) const
{
	Out.Reset();
	const UVLCommand* Command = UVLCommand::Get(this);
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Command || !IsHero())
	{
		return;                     // (only the heroes command: a troop or the Spy played calls nobody)
	}
	// King David, and whether the one played is of his guard (in his platoon, not the King himself)
	AVLKing* David = nullptr;
	if (Battle)
	{
		for (AVLKing* U : Battle->AllUnits())
		{
			if (U && U->Team == Team && !U->IsTroop() && !U->bAmbient)
			{
				David = U;
				break;
			}
		}
	}
	const int32 Mine = Command->PlatoonIndexOf(this);
	// (2026-12-07: Jonathan played in King David's platoon leads it while he is played, UVLCommand::HeroIn: then it is
	// his to call, but for the King himself, whom only the player's own hand moves)
	const bool bGuard = David && David != this && Mine != INDEX_NONE && Command->PlatoonIndexOf(David) == Mine && Command->GetPlatoonLeader(Mine) != this;
	auto Drop = [this, David](const AVLKing* U) { return !U || U == this || !U->IsAlive() || U->Team != Team || U->IsGarrisoned() || (IsJonathan() && U == David); };
	Command->GetSelection(Out);
	if (bGuard)
	{
		Out.Remove(David);          // (the King keeps leading his guard)
	}
	Out.RemoveAll(Drop);
	const bool bNoneSelected = Out.Num() == 0;
	if (Out.Num() == 0 && !bGuard && Mine != INDEX_NONE)
	{
		Command->GetPlatoon(Mine, Out);     // (one of the guard: not his platoon, the King's)
		Out.RemoveAll(Drop);
	}
	if (bNoneSelected && IsJonathan() && (!David || David->IsDead()))
	{
		// (2026-12-07) King David fallen: Jonathan takes his guard with his own platoon (the platoon the King fell
		// from falls in behind him; it stays the King's platoon, and when he rises he leads it again)
		TArray<AVLKing*> KingsGuard;
		Command->GetPlatoon(Command->GetFallenKingPlatoon(), KingsGuard);
		KingsGuard.RemoveAll(Drop);
		for (AVLKing* U : KingsGuard)
		{
			Out.AddUnique(U);
		}
	}
}

bool AVLKing::FollowMe()
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!IsHero())
	{
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->PushAlert(TEXT("Only King David and Jonathan command troops"));
			Battle->Play2D(TEXT("S_UIError"), 0.4f);
		}
		return false;
	}
	// (2026-12-07, the owner) a toggle: those following him already, with nobody new selected, stop and stand where
	// they are (an order of their own, OrderStop: their follow ends, as any other order ends it)
	if (Command)
	{
		TArray<AVLKing*> Now, Sel;
		Command->GetFollowers(this, Now);
		Now.RemoveAll([this](const AVLKing* U) { return !U || U->IsDead() || U->Team != Team; });
		Command->GetSelection(Sel);
		const bool bSelNew = Sel.ContainsByPredicate([this, Command](const AVLKing* U) { return U && U != this && U->IsAlive() && Command->FollowedBy(U) != this; });
		if (Now.Num() > 0 && !bSelNew)
		{
			Command->OrderStop(Now);
			bFollowMeHeld = true;
			UE_LOG(LogSovereignRealms, Log, TEXT("follow me: off for %s, %d stop and stand"), *GetDisplayName(), Now.Num());
			AVLGameMode::PlayOrderSound(this);
			return true;
		}
	}
	TArray<AVLKing*> Units;
	GetFollowMeUnits(Units);
	if (Command && Units.Num() > 0 && Command->OrderFollow(Units, this) > 0)
	{
		bFollowMeHeld = false;
		UE_LOG(LogSovereignRealms, Log, TEXT("follow me: on for %s"), *GetDisplayName());
		AVLGameMode::PlayOrderSound(this);
		return true;
	}
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->PushAlert(TEXT("Follow me: select troops first (1-6, or R: command mode, and click one)"));
		Battle->Play2D(TEXT("S_UIError"), 0.4f);
	}
	return false;
}

// ------------------------------------------------------------------------------------------------ making way

int32 AVLKing::WayRank() const
{
	if (bHeroMode && Cast<APlayerController>(GetController()))
	{
		return 3;                   // the unit a player plays (the host's, or on the host the joining player's)
	}
	if (IsHero())
	{
		return 2;
	}
	if (KindId() == EVLUnitKind::Builder)
	{
		const UVLBuilderWork* W = FindComponentByClass<UVLBuilderWork>();
		return W && W->GetJob() ? 1 : 0;    // (on its way to a site, a repair, a rock, a tree; or at it)
	}
	return 0;
}

void AVLKing::MakeWay(float DeltaSeconds, bool bActive)
{
	UCapsuleComponent* Cap = GetCapsuleComponent();
	const UVLBattle* Battle = UVLBattle::Get(this);
	TArray<AVLKing*, TInlineAllocator<16>> Near;
	if (bActive && Battle && IsAlive() && Cap)
	{
		// (2026-12-09) by rank: the played unit as before (all of its own, and foes not fighting, at half); a hero or a
		// Builder walking (WayRank) only its own side's units of a lower rank
		const int32 Rank = WayRank();
		const bool bPlayed = Rank >= 3;
		const FVector Loc = GetActorLocation();
		const FVector2D Vel(GetVelocity());
		const float Speed = Vel.Size();
		const FVector2D Input(GetLastMovementInputVector());
		// the way it goes (or, against someone it has not got moving yet, the way the keys push it)
		const FVector2D Dir = Speed > 30.f ? Vel / Speed : (Input.SizeSquared() > 0.01f ? Input.GetSafeNormal() : FVector2D::ZeroVector);
		const float MyR = Cap->GetScaledCapsuleRadius();
		const float Look = FMath::Clamp(Speed * 0.45f, 0.f, 320.f);   // (a run clears the way further ahead)
		FVLUnits Others;
		Battle->UnitsNear(Loc, 600.f, Others);
		for (AVLKing* O : Others)
		{
			if (O == this || O->IsDead() || O->IsGarrisoned())
			{
				continue;           // (one on the tower's lookout is up there)
			}
			if (!bPlayed && (O->Team != Team || O->WayRank() >= Rank))
			{
				continue;           // (a hero's, a Builder's way: foes and equals are left as they are)
			}
			const FVector OL = O->GetActorLocation();
			const FVector2D Rel(OL - Loc);
			if (FMath::Abs(OL.Z - Loc.Z) > 160.f || Rel.SizeSquared() > FMath::Square(600.f))
			{
				continue;
			}
			const UVLSwordsmanCombat* OSw = UVLSwordsmanCombat::For(O, false);
			const UVLArcherCombat* OBw = UVLArcherCombat::For(O, false);
			const bool bFighting = (OSw && OSw->IsAttacking()) || (OBw && OBw->IsAttacking()) || UVLCatapultCombat::IsFighting(O) || GetWorld()->GetTimeSeconds() - O->LastStruckTime < 3.0;
			const bool bFoe = O->Team != Team;
			if (bFoe && bFighting)
			{
				continue;           // a foe in a fight holds its ground: solid, no yielding
			}
			if (!bFoe)
			{
				Near.Add(O);        // (one's own: walked through while it steps aside; a foe stays solid)
			}
			const float Touch = MyR + O->GetCapsuleComponent()->GetScaledCapsuleRadius() + 30.f;
			FVector2D Push = FVector2D::ZeroVector;
			float Strength = 0.f;
			if (!Dir.IsZero())
			{
				// in its path (or about to be): aside, off the side it is on, and a little ahead
				const float Along = FVector2D::DotProduct(Rel, Dir);
				const float Side = Dir.X * Rel.Y - Dir.Y * Rel.X;
				if (Along > -Touch * 0.5f && Along < Look + Touch && FMath::Abs(Side) < Touch)
				{
					const float Sgn = FMath::Abs(Side) > 4.f ? FMath::Sign(Side) : ((GetTypeHash(O->GetFName()) & 1) ? 1.f : -1.f);
					Push = FVector2D(-Dir.Y, Dir.X) * Sgn + Dir * 0.35f;
					Strength = FMath::Clamp(1.2f - Along / (Look + Touch), 0.35f, 1.f);
				}
			}
			const float D = Rel.Size();
			if (Strength <= 0.f && D < Touch - 10.f && D > 1.f)
			{
				Push = Rel / D;     // standing in it: straight out
				Strength = 0.5f;
			}
			if (Strength > 0.f)
			{
				// one of his own in a fight gives way only half as readily; so does a foe that is not fighting
				if (bFighting || bFoe)
				{
					Strength *= 0.5f;
				}
				if (!O->IsNetCopy())    // (multiplayer: the host moves them aside; the joining game only passes through them)
				{
					O->YieldTo(Push.GetSafeNormal(), Strength, FMath::Max(Speed, O->WalkSpeed), this);
				}
			}
		}
	}
	// its moves pass through those near it, and theirs through it; the rest are solid to it again
	for (AVLKing* O : Near)
	{
		if (!WayIgnored.Contains(O))
		{
			Cap->IgnoreActorWhenMoving(O, true);
			O->GetCapsuleComponent()->IgnoreActorWhenMoving(this, true);
			WayIgnored.Add(O);
		}
	}
	for (int32 i = WayIgnored.Num() - 1; i >= 0; --i)
	{
		AVLKing* O = WayIgnored[i].Get();
		if (O && Near.Contains(O))
		{
			continue;
		}
		if (O)
		{
			Cap->IgnoreActorWhenMoving(O, false);
			O->GetCapsuleComponent()->IgnoreActorWhenMoving(this, false);
		}
		WayIgnored.RemoveAt(i);
	}
}

void AVLKing::YieldTo(const FVector2D& Dir, float Strength, float Speed, AVLKing* From)
{
	YieldFrom = From;
	if (!bYielding)
	{
		bYielding = true;
		YieldHome = GetFeet();
		YieldHomeYaw = GetActorRotation().Yaw;
		bYieldReturn = !bAutoWalk;      // (one walking to an order walks on to it)
		UE_LOG(LogSovereignRealms, Log, TEXT("%s makes way at %.0f %.0f%s"), *DisplayName, YieldHome.X, YieldHome.Y, bYieldReturn ? TEXT("") : TEXT(" (on its order)"));
	}
	YieldWish += Dir * Strength;
	YieldSpeed = FMath::Max(YieldSpeed, Speed);
	YieldClock = 0.f;
}

bool AVLKing::YieldDirection(FVector2D& Dir, bool bTurn) const
{
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt())
	{
		return true;                    // (no grid in this level: as it is)
	}
	const FVector Feet = GetFeet();
	const int32 Here = Grid->NodeAt(Feet, 80.f);
	const int32 Region = Here != INDEX_NONE ? Grid->RegionOf(Here) : 0;
	static const float Turns[7] = { 0.f, 35.f, -35.f, 70.f, -70.f, 110.f, -110.f };
	for (int32 t = 0; t < (bTurn ? 7 : 1); ++t)
	{
		const FVector2D D = Dir.GetRotated(Turns[t]);
		bool bOpen = true;
		for (const float Step : { 45.f, 95.f })
		{
			const int32 N = Grid->NodeAt(Feet + FVector(D * Step, 0.f), 70.f);
			if (N == INDEX_NONE || (Region != 0 && Grid->RegionOf(N) != Region) || Grid->Submerged(Grid->NodePos(N)))
			{
				bOpen = false;          // a wall, a building, a drop, the water, other ground
				break;
			}
		}
		if (bOpen)
		{
			Dir = D;
			return true;
		}
	}
	return false;
}

bool AVLKing::TickYield(float DeltaSeconds, FVector& OutWish)
{
	if (!bYielding)
	{
		return false;
	}
	YieldClock += DeltaSeconds;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!YieldWish.IsNearlyZero())
	{
		// pushed this frame: aside, as quick as the one coming (no quicker than its run)
		FVector2D Dir = YieldWish.GetSafeNormal();
		const float Strength = FMath::Clamp(float(YieldWish.Size()), 0.25f, 1.f);
		YieldWish = FVector2D::ZeroVector;
		const float Speed = YieldSpeed;
		YieldSpeed = 0.f;
		if (!YieldDirection(Dir, true))
		{
			return false;               // nowhere to go: it lets the played unit pass through
		}
		Move->MaxWalkSpeed = FMath::Clamp(Speed * 1.1f, WalkSpeed, RunSpeed);
		OutWish = FVector(Dir * Strength, 0.f);
		return true;
	}
	if (!bYieldReturn || YieldClock > 8.f)
	{
		if (bYieldReturn)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s stays where it made way (its spot is still taken)"), *DisplayName);
		}
		bYielding = false;
		return false;
	}
	if (YieldClock < 0.6f)
	{
		return false;                   // a moment, then back to its spot
	}
	if (const AVLKing* From = YieldFrom.Get(); From && FVector::Dist2D(From->GetFeet(), YieldHome) < 125.f)
	{
		return false;                   // the played unit stands on its spot: it waits (up to the 8 s) rather than push back in
	}
	const FVector2D To(YieldHome - GetFeet());
	if (To.Size() < 30.f)
	{
		// back: it turns the way it faced before
		const float Yaw = GetActorRotation().Yaw;
		if (FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, YieldHomeYaw)) < 4.f || Move->IsFalling())
		{
			bYielding = false;
			UE_LOG(LogSovereignRealms, Log, TEXT("%s is back at its spot"), *DisplayName);
		}
		else
		{
			SetActorRotation(FRotator(0.f, FMath::FixedTurn(Yaw, YieldHomeYaw, 420.f * DeltaSeconds), 0.f));
		}
		return false;
	}
	FVector2D Dir = To.GetSafeNormal();
	if (!YieldDirection(Dir, true))     // (round a step or a post as the push does: the first way that can be walked)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s stays where it made way (no open way back)"), *DisplayName);
		bYielding = false;
		return false;
	}
	Move->MaxWalkSpeed = WalkSpeed;
	OutWish = FVector(Dir * FMath::Clamp(float(To.Size()) / 120.f, 0.35f, 1.f), 0.f);
	return true;
}

void AVLKing::BoxSelect(const FVector2D& A, const FVector2D& B, bool bShift)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	UVLCommand* Command = UVLCommand::Get(this);
	if (!PC || !Command)
	{
		return;
	}
	// everything whose feet or chest lies in the box (as the main game gathers them)
	const FVector2D Lo(FMath::Min(A.X, B.X) - 6.f, FMath::Min(A.Y, B.Y) - 6.f);
	const FVector2D Hi(FMath::Max(A.X, B.X) + 6.f, FMath::Max(A.Y, B.Y) + 6.f);
	TArray<AVLKing*> InBox;
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		if (It->IsDead() || !UVLBattle::Commands(It->Team) || AVLTroopShip::Of(*It))
		{
			continue;           // the box gathers only the player's own (dev mode: the sides its control switch gives; not those aboard a ship: the ship, below)
		}
		const FVector Probe[2] = { It->GetFeet(), It->GetActorLocation() + FVector(0.f, 0.f, 30.f) };
		for (const FVector& P : Probe)
		{
			FVector2D Screen;
			if (PC->ProjectWorldLocationToScreen(P, Screen) && Screen.X >= Lo.X && Screen.X <= Hi.X && Screen.Y >= Lo.Y && Screen.Y <= Hi.Y)
			{
				InBox.Add(*It);
				break;
			}
		}
	}
	// (2026-12-10) Shift with ships selected: the box adds ships, never troops to them (VLTroopShip.h: troops and ships
	// are not selected together)
	const bool bShipsSelected = Command->NumSelected() == 0 && AVLTroopShip::NumSelectedShips(this) > 0;
	if (bShift && bShipsSelected)
	{
		InBox.Reset();
	}
	if (InBox.Num() == 0 && (!bShift || Command->NumSelected() == 0))
	{
		// none of his troops in it: his ships in it (every one whose middle is in it), or the hull under a click that
		// slipped a few pixels and became a box. They are the selection (Shift: added to the ships selected).
		TArray<AVLTroopShip*> Ships;
		AVLTroopShip::AllInBox(PC, UVLBattle::Ctl(), Lo, Hi, Ships);
		if (Ships.Num() == 0 && UVLBattle::Control == EVLControl::Both)
		{
			AVLTroopShip::AllInBox(PC, 1 - UVLBattle::Ctl(), Lo, Hi, Ships);     // (dev mode, Both: either side's)
		}
		if (Ships.Num() > 0)
		{
			AVLTroopShip::SelectShips(this, Ships, bShift && bShipsSelected);
			return;
		}
	}
	if (InBox.Num() > 0 || !bShift)             // (an empty box lets everything go)
	{
		Command->Select(InBox, bShift);
		TArray<AVLKing*> Units;
		Command->GetSelection(Units);
		Selected = Units.Num() > 0 ? Units[0] : nullptr;
	}
}

bool AVLKing::ClickAt(const FVector2D& Point, bool bShift)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	UVLCommand* Command = UVLCommand::Get(this);
	if (!PC || !Command)
	{
		return false;
	}
	AActor* Hit = PickAt(PC, Point);
	AVLKing* HitUnit = Cast<AVLKing>(Hit);
	UVLBattle* Battle = UVLBattle::Get(this);
	// the side the click is for: this one's, or the one dev mode's control switch gives (the selection's under Both)
	const int32 Side = UVLBattle::Ctl();
	// the selection card's Attack ground, then a click: the spot, a foe's building or unit (AttackGroundOn; one of their
	// own: refused); a building's card's: where it shoots
	if (Command->IsAttackGroundArmed())
	{
		TArray<AVLKing*> Shooters;
		Command->GetSelection(Shooters);
		AActor* ArmedBuilding = Command->GetArmedBuilding();
		Command->ArmAttackGround(false);
		if (ArmedBuilding)
		{
			return BuildingFireAt(ArmedBuilding, Point);    // (the building card's Attack ground button, then a click)
		}
		FVector Ground = FVector::ZeroVector;
		AActor* On = PickAt(PC, Point, &Ground, false);
		return AttackGroundOn(Shooters, On, Ground, OrderRuns(PC, false));
	}
	// an armed click (P, V, A: the main game's patrol, guard, attack-move)
	if (const EVLArm Armed = Command->GetArmed(); Armed == EVLArm::Patrol || Armed == EVLArm::Guard || Armed == EVLArm::AttackMove)
	{
		TArray<AVLKing*> Sel;
		Command->GetSelection(Sel);
		Command->Arm(EVLArm::None);
		const int32 SelSide = Sel.Num() > 0 ? Sel[0]->Team : Side;
		if (Armed == EVLArm::Patrol && AVLTroopShip::PatrolClick(this, PC, Point, bShift))
		{
			if (bShift)
			{
				Command->Arm(EVLArm::Patrol);       // a troop ship's patrol: Shift, one more point, and P stays armed
			}
			return true;
		}
		if (Armed == EVLArm::Guard)
		{
			// (a troop too, since 2026-11-22: its platoon if it is in one and the guards are not all of it)
			if (HitUnit && HitUnit->Team == SelSide && HitUnit->IsTroop() && Command->CanBeGuarded(Hit, SelSide, true))
			{
				const int32 P = Command->PlatoonIndexOf(HitUnit);
				const bool bPlatoon = P != INDEX_NONE && Sel.ContainsByPredicate([Command, P](const AVLKing* U) { return Command->PlatoonIndexOf(U) != P; });
				if ((bPlatoon ? Command->OrderGuardPlatoon(Sel, P) : Command->OrderGuard(Sel, Hit, true)) > 0)
				{
					return true;
				}
			}
			else if (Hit && Command->CanBeGuarded(Hit, SelSide) && Command->OrderGuard(Sel, Hit) > 0)
			{
				return true;
			}
			if (Battle)
			{
				Battle->PushAlert(TEXT("Guard: click one of your buildings or units"));
				Battle->Play2D(TEXT("S_UIError"), 0.4f);
			}
			return false;
		}
		if (Armed == EVLArm::AttackMove && Hit && Battle && Battle->IsHostile(Hit, SelSide))
		{
			// A, then a click on a foe: attack it (pushed on their order stack: UVLCommand::MaxOrderStack)
			Command->OrderChain(Sel, Hit, Hit->GetActorLocation(), OrderRuns(PC, false), Command->SelectionFormation(), bShift);
			return true;
		}
		FVector Ground = FVector::ZeroVector;
		PickAt(PC, Point, &Ground, false);
		if (Ground.IsZero())
		{
			return false;
		}
		if (Armed == EVLArm::Patrol)
		{
			// Shift: one more point of the patrol, and P stays armed for the next
			if (bShift)
			{
				Command->ExtendPatrol(Sel, Ground, Command->SelectionFormation());
				Command->Arm(EVLArm::Patrol);
			}
			else
			{
				Command->OrderPatrol(Sel, { Ground }, false, Command->SelectionFormation());
			}
		}
		else
		{
			Command->OrderAttackMove(Sel, Ground, OrderRuns(PC, false), Command->SelectionFormation(), bShift);
			if (bShift)
			{
				Command->Arm(EVLArm::AttackMove);  // Shift: one more point of the way
			}
		}
		return true;
	}
	if (Hit && Battle && Battle->IsHostile(Hit, Side) && !UVLBattle::Commands(Battle->TeamOf(Hit)))
	{
		// a foe (a unit or a building), with fighters selected: they attack it (at a run: OrderRuns; Shift: queued after their
		// other orders, the owner 2026-11-30, it was at a run). Without: it is shown
		TArray<AVLKing*> Fighters;
		Command->GetSelection(Fighters);
		// (an attack, pushed on their order stack as a right click's is: UVLCommand::MaxOrderStack)
		if (Fighters.ContainsByPredicate([](const AVLKing* U) { return UVLCommand::CanAttack(U); })
			&& Command->OrderChain(Fighters, Hit, Hit->GetActorLocation(), OrderRuns(PC, false), Command->SelectionFormation(), bShift))
		{
			return true;
		}
		if (!bShift)
		{
			Command->ClearSelection();
			Selected = Hit;         // (read only: the player cannot command the enemy's)
			LastClicked = nullptr;
		}
		return false;
	}
	if (HitUnit && !UVLBattle::Commands(HitUnit->Team))
	{
		HitUnit = nullptr;          // (a fallen or neutral one)
		Hit = nullptr;
	}
	if (!HitUnit)
	{
		// a training dummy, with fighters selected: they attack it (at a run: OrderRuns). A unit in front of it is still
		// a unit to select; with nobody selected who can fight, the click is the usual one.
		if (AActor* Dummy = Command->DummyAt(PC, Point))
		{
			TArray<AVLKing*> Fighters;
			Command->GetSelection(Fighters);
			if (Command->OrderAttack(Fighters, Dummy, OrderRuns(PC, false)) > 0)
			{
				return true;
			}
		}
	}
	const double Now = GetWorld()->GetRealTimeSeconds();
	// (2026-12-10) one of his own ships: it is the selection (Shift: added or taken out); a double click: every ship of
	// its kind in view, as Alt + click (VLTroopShipSelect.cpp)
	if (AVLTroopShip* Ship = Cast<AVLTroopShip>(Hit); Ship && Ship->IsAfloat() && UVLBattle::Commands(Ship->GetTeam()))
	{
		if (!bShift && Hit == LastClicked.Get() && Now - LastClickTime < 0.4)
		{
			AVLTroopShip::SelectKindInView(this, PC, Ship, false);
			LastClicked = nullptr;
			return false;
		}
		LastClicked = Hit;
		LastClickTime = Now;
		AVLTroopShip::ClickShip(this, Ship, bShift);
		return false;
	}
	if (HitUnit && HitUnit->Team == Team && Hit == LastClicked.Get() && Now - LastClickTime < 0.4 && !bShift)
	{
		TakeControlOf(HitUnit);     // double click on a unit: take control of it
		return false;
	}
	LastClicked = Hit;
	LastClickTime = Now;
	if (HitUnit)
	{
		if (bShift)
		{
			Command->Toggle(HitUnit);
		}
		else
		{
			Command->Select({ HitUnit });
		}
		TArray<AVLKing*> Units;
		Command->GetSelection(Units);
		Selected = Units.Contains(HitUnit) ? HitUnit : (Units.Num() > 0 ? Units[0] : nullptr);
	}
	else if (!bShift)
	{
		Command->ClearSelection();  // a building, or the ground: the units are let go
		Selected = Hit;
	}
	return false;
}

bool AVLKing::SelectKindAt(const FVector2D& Point, bool bAdd)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	UVLCommand* Command = UVLCommand::Get(this);
	AActor* Picked = PC ? PickAt(PC, Point) : nullptr;
	if (AVLTroopShip* Ship = Cast<AVLTroopShip>(Picked); Ship && Command && Ship->IsAfloat() && UVLBattle::Commands(Ship->GetTeam()))
	{
		// (2026-12-10) a ship: every ship of its kind in view (Shift: added to the ships selected)
		AVLTroopShip::SelectKindInView(this, PC, Ship, bAdd && Command->NumSelected() == 0);
		LastClicked = nullptr;
		return true;
	}
	AVLKing* Of = Cast<AVLKing>(Picked);
	if (!Command || !Of || Of->IsDead() || !UVLBattle::Commands(Of->Team))
	{
		return false;
	}
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	TArray<AVLKing*> Same;
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		FVector2D Screen;
		if (It->IsAlive() && It->Team == Of->Team && It->GetKind() == Of->GetKind() && It->IsTroop() == Of->IsTroop()
			&& PC->ProjectWorldLocationToScreen(It->GetActorLocation(), Screen) && Screen.X >= 0.f && Screen.Y >= 0.f && Screen.X <= SizeX && Screen.Y <= SizeY)
		{
			Same.Add(*It);
		}
	}
	Command->Select(Same, bAdd);
	Selected = Of;
	LastClicked = nullptr;
	UE_LOG(LogSovereignRealms, Log, TEXT("selected every %s in view: %d"), *Of->GetKind(), Same.Num());
	return true;
}

void AVLKing::SelectPlatoon(int32 Index, bool bLook)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return;
	}
	TArray<AVLKing*> Members;
	Command->GetPlatoon(Index, Members);
	if (Members.Num() == 0)
	{
		return;
	}
	Command->Select(Members);
	TArray<AVLKing*> Taken;
	Command->GetSelection(Taken);
	Selected = Taken.Num() > 0 ? Taken[0] : nullptr;     // (those aboard a ship are not selected)
	if (bLook)
	{
		const FVector Centre = Command->PlatoonCentre(Index);
		OverviewFocus = FVector(Centre.X, Centre.Y, 0.f);
	}
}

void AVLKing::OverviewCommands(APlayerController* PC, AVLHUD* HUD, bool bRun)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return;
	}
	// building (VLConstruction.*): B the build menu, X repair, Delete a site / building; while a building is being
	// placed it has the mouse
	if (UVLConstruction* Construction = UVLConstruction::Get(this); Construction && Construction->OverviewInput(PC, HUD, this))
	{
		return;
	}
	float MX = 0.f, MY = 0.f;
	const bool bMouse = PC->GetMousePosition(MX, MY);
	const FVector2D Mouse(MX, MY);
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl) || PC->IsInputKeyDown(EKeys::LeftCommand)
		|| PC->IsInputKeyDown(EKeys::RightCommand);
	const bool bAlt = PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt);
	TArray<AVLKing*> Units;
	Command->GetSelection(Units);

	// (2026-12-01) a troop ship's Unload pick (its panel's Unload button): a left click on the ground lands its troops
	// and sends them there; a right click lets it go and gives no order (Esc: AVLHUD). The pointer: AVLHUD
	if (Command->GetArmed() == EVLArm::Unload)
	{
		if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && bMouse)
		{
			if (!(HUD && HUD->OnMousePress(Mouse, false)))
			{
				AVLTroopShip::UnloadPickClick(this, PC, Mouse);
			}
			return;
		}
		if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f)
		{
			Command->Arm(EVLArm::None);
			UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: cancelled (right click)"));
			return;
		}
	}

	if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && bMouse)
	{
		// the interface first (a press on a panel, the minimap, a button: AVLHUD answers it as it draws), then an
		// order (Ctrl / Cmd + click: for a trackpad), or the start of a click or of a box
		if (HUD && HUD->OnMousePress(Mouse, false))
		{
			// the interface took it: nothing in the world
		}
		else if (Command->IsPatrolDrafting())
		{
			// drafting a patrol (P): each click drops a point where it lands (Enter starts it)
			FVector Ground = FVector::ZeroVector;
			PickAt(PC, Mouse, &Ground, false);
			Command->AddPatrolDraftPoint(Ground);
		}
		else if (bCtrl && Units.Num() > 0)
		{
			if (OrderAt(Mouse, OrderRuns(PC, false), bShift))
			{
				AVLGameMode::PlayOrderSound(this);
			}
		}
		else
		{
			// a click off the build menu (on the world) puts it away; the click is then the usual one (the ground lets
			// the selection go)
			if (UVLConstruction* Construction = UVLConstruction::Get(this); Construction && Construction->IsMenuOpen())
			{
				Construction->SetMenu(false);
			}
			bLeftDown = true;
			bBoxing = false;
			PressPos = DragPos = Mouse;
		}
	}
	if (bLeftDown && bMouse)
	{
		DragPos = Mouse;
		bBoxing |= FVector2D::Distance(PressPos, DragPos) > 8.f;
	}
	if (bLeftDown && !PC->IsInputKeyDown(EKeys::LeftMouseButton))
	{
		bLeftDown = false;
		if (bBoxing)
		{
			bBoxing = false;
			BoxSelect(PressPos, DragPos, bShift);
		}
		else
		{
			if (bAlt && Command->GetArmed() == EVLArm::None && SelectKindAt(DragPos, bShift))
			{
				// Alt / Option + click: all of that kind in view (the main game's double click)
			}
			else if (ClickAt(DragPos, bShift))
			{
				AVLGameMode::PlayOrderSound(this);      // an order
			}
			if (PC->GetPawn() != this)
			{
				return;
			}
		}
		Command->GetSelection(Units);
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	AActor* SelBuilding = (Selected.IsValid() && !Cast<AVLKing>(Selected.Get()) && Battle && Battle->FindBuilding(Selected.Get()) && UVLBattle::Commands(Battle->TeamOf(Selected.Get()))) ? Selected.Get() : nullptr;
	if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && Command->IsPatrolDrafting())
	{
		Command->CancelPatrolDraft();       // a right click lets a patrol being drafted go
		UE_LOG(LogSovereignRealms, Log, TEXT("patrol draft: cancelled (right click)"));
	}
	else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && bMouse && HUD && HUD->OnMousePress(Mouse, true))
	{
		// a right click on the interface (the minimap: the selection goes there, or a barracks' / range's rally point;
		// a platoon's formation button): AVLHUD answers it; nothing in the world
	}
	else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && bMouse && Units.Num() == 0 && SelBuilding && Battle->FindBuilding(SelBuilding)
		&& Battle->CanShootGround(*Battle->FindBuilding(SelBuilding)) && (bCtrl || UVLBattle::TroopFor(SelBuilding).IsEmpty()))
	{
		// (2026-12-10) a building that shoots selected (a watch tower, a catapult tower; the castle with Ctrl / Cmd, its
		// plain right click being its rally point): it shoots where the click is, until another order
		if (BuildingFireAt(SelBuilding, Mouse))
		{
			AVLGameMode::PlayOrderSound(this);
		}
	}
	else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && bMouse && bCtrl && Units.Num() > 0)
	{
		// Ctrl / Cmd + right click: attack ground (classic force-fire): the selection's archers and catapults shoot there
		FVector Ground = FVector::ZeroVector;
		AActor* On = PickAt(PC, Mouse, &Ground, false);
		if (AttackGroundOn(Units, On, Ground, OrderRuns(PC, false)))
		{
			AVLGameMode::PlayOrderSound(this);
		}
	}
	else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && bMouse && bCtrl && Units.Num() == 0 && AVLTroopShip::Selected(this))
	{
		// (2026-12-10) Ctrl / Cmd + right click with ships selected: their galleons fire on a foe's thing there (as a
		// right click on it); ships have no fire at the bare ground, and are not sent sailing by it
		FVector Ground = FVector::ZeroVector;
		AActor* On = PickAt(PC, Mouse, &Ground, false);
		if (!AVLGalleon::OrderAttackFromView(this, On) && Battle)
		{
			Battle->PushAlert(TEXT("Attack ground: ships fire only on a foe's ship, building or troops (galleons)"));
			Battle->Play2D(TEXT("S_UIError"), 0.4f);
		}
	}
	else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && bMouse && Units.Num() == 0 && SelBuilding && !UVLBattle::TroopFor(SelBuilding).IsEmpty())
	{
		// a barracks / range selected and nobody: a right click on the ground is where its recruits muster; on the
		// building itself: no rally point (they wait in its yard again)
		FVector Ground = FVector::ZeroVector;
		AActor* On = PickAt(PC, Mouse, &Ground);
		if (On == SelBuilding)
		{
			Battle->SetRally(SelBuilding, FVector::ZeroVector, true);
			Battle->PushAlert(TEXT("No rally point: its recruits wait in its yard"));
			AVLGameMode::PlayOrderSound(this);
		}
		else if (!Ground.IsZero())
		{
			Battle->SetRally(SelBuilding, Ground);
			AVLGameMode::PlayOrderSound(this);
		}
	}
	else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && bMouse)
	{
		// Shift + right click: a point on their pathway (as in the main game). At a run (OrderRuns); Alt + right click: at a walk.
		const double Now = GetWorld()->GetRealTimeSeconds();
		const bool bDouble = Now - LastOrderClickTime < 0.35 && FVector2D::Distance(Mouse, LastOrderClickPos) < 30.f;
		LastOrderClickTime = Now;
		LastOrderClickPos = Mouse;
		if (OrderAt(Mouse, OrderRuns(PC, bDouble), bShift))
		{
			AVLGameMode::PlayOrderSound(this);      // the player's own orders only: not vl.Order / vl.RightClick
		}
	}

	// platoons: Ctrl / Cmd / Alt / Shift + 1..6 adds the selection to platoon N (forming it if it is empty), N selects it and the camera goes to it
	static const FKey Digits[UVLCommand::MaxPlatoons] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six };
	for (int32 i = 0; i < UVLCommand::MaxPlatoons; ++i)
	{
		if (!PC->WasInputKeyJustPressed(Digits[i]))
		{
			continue;
		}
		if ((bCtrl || bAlt) && Units.Num() == 0 && SelBuilding && !UVLBattle::TroopFor(SelBuilding).IsEmpty())
		{
			// a barracks / range selected: its recruits join platoon N (again: none)
			const FVLBuildingState* B = Battle->FindBuilding(SelBuilding);
			Battle->SetFeedPlatoon(SelBuilding, (B && B->FeedPlatoon == i) ? INDEX_NONE : i);
		}
		else if ((bCtrl || bAlt || bShift) && Units.Num() == 0 && AVLTroopShip::Selected(this))
		{
			AVLTroopShip::AddToGroup(this, i);     // (2026-12-10) ships selected: they join number N's group of ships
		}
		else if ((bCtrl || bAlt || bShift) && Units.Num() > 0 && AVLTroopShip::NumInGroup(this, i) > 0)
		{
			// (a number holds troops or ships, never both: VLTroopShip.h, "SEVERAL SHIPS SELECTED")
			if (Battle)
			{
				Battle->PushAlert(FString::Printf(TEXT("%d is a group of ships: give the troops a free number"), i + 1));
				Battle->Play2D(TEXT("S_UIError"), 0.4f);
			}
		}
		else if (bCtrl || bAlt || bShift)
		{
			// Ctrl / Cmd / Alt / Shift + N: the selection JOINS platoon N, which keeps its members (an empty one is
			// formed of them; a troop leaves the platoon it was in). It was: Ctrl re-formed the platoon of the selection only.
			Command->AddToPlatoon(i, Units);
		}
		else
		{
			const double Now = GetWorld()->GetRealTimeSeconds();
			TArray<AVLKing*> Members;
			Command->GetPlatoon(i, Members);
			if (Members.Num() > 0)
			{
				SelectPlatoon(i, true);     // the camera goes to it every time (the owner, 2026-12-01; it was: on a second press)
				LastPlatoonKey = i;
				LastPlatoonTime = Now;
			}
			else
			{
				AVLTroopShip::SelectGroup(this, i, true);     // (2026-12-10) a group of ships on that number
			}
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::Delete))
	{
		const int32 P = Command->PlatoonOf(Units);
		if (P != INDEX_NONE)
		{
			Command->DisbandPlatoon(P);     // Delete: break up the selected platoon (the troops stay selected)
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::F))
	{
		Command->CycleFormation();
	}
	if (PC->WasInputKeyJustPressed(EKeys::G))
	{
		Command->CycleStance();         // Aggressive > Defensive > Hold ground
	}
	if (PC->WasInputKeyJustPressed(EKeys::U) && SelBuilding && Battle)
	{
		Battle->Upgrade(SelBuilding);   // raise the selected building a level
	}
	else if (PC->WasInputKeyJustPressed(EKeys::U) && !Selected.IsValid() && Units.Num() == 0 && Battle && Battle->GetCastle(UVLBattle::Ctl()))
	{
		Battle->Upgrade(Battle->GetCastle(UVLBattle::Ctl()));      // nothing selected: the castle (the main game's U; dev mode: the controlled side's)
	}
	// ---- the main game's orders (the command card has them too)
	auto UIClick = [Battle]() { if (Battle) { Battle->Play2D(TEXT("S_UIClick"), 0.4f); } };
	if (PC->WasInputKeyJustReleased(EKeys::A) && !bTapKeyPanned[0] && TapKeyDownAt[0] >= 0.0 && !bCtrl && !bAlt && Units.Num() > 0)
	{
		Command->CycleAttackArm();      // a tap: attack-move
		UIClick();
	}
	if (PC->WasInputKeyJustReleased(EKeys::S) && !bTapKeyPanned[1] && TapKeyDownAt[1] >= 0.0 && !bCtrl && !bAlt && Units.Num() > 0)
	{
		Command->OrderStop(Units);      // a tap: stop (a hold pans)
		AVLGameMode::PlayOrderSound(this);
	}
	else if (PC->WasInputKeyJustPressed(EKeys::S) && !bCtrl && !bAlt && Units.Num() == 0 && SelBuilding && Battle && Battle->FindBuilding(SelBuilding) && Battle->FindBuilding(SelBuilding)->bForceAim)
	{
		Battle->OrderBuildingFire(SelBuilding, FVector::ZeroVector, nullptr, true);    // a building told to attack ground: it shoots by itself again
		Battle->PushAlert(FString::Printf(TEXT("The %s shoots by itself again"), *Battle->FindBuilding(SelBuilding)->Name));
		AVLGameMode::PlayOrderSound(this);
	}
	// (H, hold ground, is gone: the stance's cycle, G, has Hold ground)
	if (PC->WasInputKeyJustPressed(EKeys::P) && Units.Num() > 0)
	{
		Command->BeginPatrolDraft(Units);   // then left clicks drop the points, Enter starts it (Esc / right click: cancel)
		UIClick();
	}
	else if (PC->WasInputKeyJustPressed(EKeys::P) && AVLTroopShip::Selected(this))
	{
		Command->Arm(EVLArm::Patrol);   // a troop ship's: then a click (Shift: more points)
		UIClick();
	}
	if (PC->WasInputKeyJustPressed(EKeys::V) && VKeyGuards())
	{
		Command->Arm(EVLArm::Guard);    // then a click on a building or a unit of one's own
		UIClick();
		if (Battle)
		{
			Battle->PushAlert(TEXT("Guard: click one of your buildings or units"));
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::O) && Units.Num() > 0)
	{
		if (Command->OrderRoam(Units) > 0)
		{
			AVLGameMode::PlayOrderSound(this);
		}
		else if (Battle)
		{
			Battle->PushAlert(TEXT("Only the Spy roams"));
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::M) && Units.Num() > 1)
	{
		Command->ToggleMarchTogether();
		UIClick();
	}
	if (PC->WasInputKeyJustPressed(EKeys::K) && Units.Num() > 0)
	{
		Command->DismissCommand();      // the first press asks, a second does it
		UIClick();
	}
	else if (PC->WasInputKeyJustPressed(EKeys::K) && AVLTroopShip::Selected(this))
	{
		AVLTroopShip::DismissCommand(this);     // a ship: troops aboard, the warning asks; nobody, as the troops' (press again)
		UIClick();
	}
	if (PC->WasInputKeyJustPressed(EKeys::SpaceBar) || PC->WasInputKeyJustPressed(EKeys::Home))
	{
		// centre the view on the selected troops (or the selected ship); no troop selected: back to the castle
		// (the owner, 2026-12-01)
		FVector C = FVector::ZeroVector;
		for (const AVLKing* U : Units)
		{
			C += U->GetActorLocation();
		}
		if (Units.Num() > 0)
		{
			C /= Units.Num();
			OverviewFocus = FVector(C.X, C.Y, 0.f);
		}
		else if (Selected.IsValid() && Selected->IsA<AVLTroopShip>())
		{
			// (the ships selected: their middle)
			TArray<AVLTroopShip*> Ships;
			AVLTroopShip::GetSelectedShips(this, Ships);
			FVector S = Selected->GetActorLocation();
			if (Ships.Num() > 1)
			{
				S = FVector::ZeroVector;
				for (const AVLTroopShip* Ship : Ships)
				{
					S += Ship->GetActorLocation() / Ships.Num();
				}
			}
			OverviewFocus = FVector(S.X, S.Y, 0.f);
		}
		else if (Battle)
		{
			if (const AActor* Castle = Battle->GetCastle(UVLBattle::Ctl()))       // (dev mode: the controlled side's)
			{
				OverviewFocus = FVector(Castle->GetActorLocation().X, Castle->GetActorLocation().Y, 0.f);
			}
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::RightMouseButton) && Command->GetArmed() != EVLArm::Unload)
	{
		Command->Arm(EVLArm::None);     // a right click lets an armed click go (the Unload pick's: as it is let go, above)
	}
	// (armed: the main game's crosshair; the Unload pick: none, AVLHUD draws the Unload pointer in its place)
	PC->CurrentMouseCursor = Command->GetArmed() == EVLArm::Unload ? EMouseCursor::None : (Command->GetArmed() != EVLArm::None ? EMouseCursor::Crosshairs : EMouseCursor::Default);
	if (PC->WasInputKeyJustPressed(EKeys::Enter) && Command->IsPatrolDrafting())
	{
		if (Command->FinishPatrolDraft())
		{
			AVLGameMode::PlayOrderSound(this);  // Enter: the drafted patrol starts
		}
	}
	else if (PC->WasInputKeyJustPressed(EKeys::Enter))
	{
		if (AVLKing* Chosen = Cast<AVLKing>(Selected.Get()); Chosen && Chosen->Team == Team && Chosen->IsAlive())
		{
			TakeControlOf(Chosen);          // one of the player's own it can play: the heroes and the Spy (CanBePlayed)
		}
	}
}

namespace
{
	TAutoConsoleVariable<int32> CVarKeyTurn(TEXT("vl.Cam.KeyTurn"), 1, TEXT("1: Q turns the view clockwise (seen from above) and E anticlockwise, in both views. -1: the other way round (as before 2026-11-22)"));
	TAutoConsoleVariable<int32> CVarInputLog(TEXT("vl.InputLog"), 0, TEXT("1: log the clicks, wheel steps and trackpad gestures the player's unit sees, with the zoom and the attack's state"));
}

void AVLKing::PollInput(float DeltaSeconds)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (PC && !PC->IsLocalController())
	{
		// multiplayer, the host's side of the unit the joining player plays: its keys, its camera and its walking
		// are that game's (its moves arrive through the movement component); nothing to read here
		bCommandMode = bCommandChain = bChainHeldByTest = false;
		// (its own troops make way for it here as they do for the host's hero: that game's copy of it passes through
		// the same ones, so the two agree about where it can walk)
		MakeWay(DeltaSeconds, !bDead && (bHeroMode || bAutoWalk));     // (in the overview, walking an order: by its rank, WayRank)
		return;
	}
	if (!PC)
	{
		// not the player's: it walks to its orders by itself (under its AI controller)
		bCommandMode = bCommandChain = bChainHeldByTest = false;
		FVector Wish;
		if (GetController() && AutoSteer(DeltaSeconds, Wish))
		{
			GetCharacterMovement()->MaxWalkSpeed = bAutoRun ? RunSpeed : WalkSpeed;
			if (PaceCap > 0.f)
			{
				GetCharacterMovement()->MaxWalkSpeed = FMath::Min(PaceCap, FMath::Max(RunSpeed, WalkSpeed));     // marching together (slower ahead of the body, hurrying behind it)
			}
			if (!YieldWish.IsNearlyZero())
			{
				// in the way of the unit the player plays: nudged off its line, it walks on
				FVector2D Off = YieldWish.GetSafeNormal();
				YieldWish = FVector2D::ZeroVector;
				if (YieldDirection(Off, false))
				{
					Wish = (Wish + FVector(Off, 0.f) * 0.9f).GetSafeNormal();
				}
			}
			AddMovementInput(Wish, 1.f);
		}
		else if (GetController() && TickYield(DeltaSeconds, Wish))
		{
			AddMovementInput(Wish, 1.f);    // stepping out of the played unit's way, or back to its spot (MakeWay)
		}
		else if (bArriveTurn && GetController())
		{
			// (2026-12-10) back in its formation's place after a fight: it turns to face the formation's way
			// (UVLCommand::HoldsFormation), unless a fight has it again (its combat turns it to its foe)
			const UVLSwordsmanCombat* Blade = UVLSwordsmanCombat::For(this, false);
			const UVLArcherCombat* Bow = UVLArcherCombat::For(this, false);
			if (!(Blade && Blade->IsAttacking()) && !(Bow && Bow->IsAttacking()) && !UVLCatapultCombat::IsFighting(this) && !IsGarrisoned())
			{
				const float Yaw = GetActorRotation().Yaw;
				if (FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, ArriveYaw)) < 3.f)
				{
					bArriveTurn = false;
				}
				else
				{
					SetActorRotation(FRotator(0.f, FMath::FixedTurn(Yaw, ArriveYaw, 300.f * DeltaSeconds), 0.f));
				}
			}
		}
		if (MoveSpeedCap > 0.f)
		{
			// an archer drawing her bow as she walks (UVLArcherCombat::TickMoveShots): as slow as Jonathan and the Spy
			// drawing in hand. (2026-12-10: only the player-controlled branch below applied the cap, so troops on
			// orders, under their AI controllers, walked at full pace through every draw)
			GetCharacterMovement()->MaxWalkSpeed = FMath::Min(GetCharacterMovement()->MaxWalkSpeed, MoveSpeedCap);
		}
		// (2026-12-09) a hero walking an order, a Builder walking to its job or at it: the troops in its way step aside
		// (WayRank). The host's call (its moves are the host's; the joining game has no controller for it)
		const bool bWay = !bDead && GetController() && HasAuthority() && (bAutoWalk || UVLBuilderWork::IsAtWork(this)) && WayRank() > 0;
		if (bWay || WayIgnored.Num() > 0)
		{
			MakeWay(DeltaSeconds, bWay);    // (off: played no more, or arrived; what it passed through is solid again)
		}
		return;
	}
	// the menus: Esc (or P) opens the pause menu (and backs out of a screen); while one is up the world's input is not read
	AVLHUD* HUD = Cast<AVLHUD>(PC->GetHUD());
	if (bFirstPerson)
	{
		// first person ends by itself when he falls, when the match is over, behind the title screen
		const UVLBattle* FPBattle = UVLBattle::Get(this);
		if (bDead || (FPBattle && FPBattle->GetState() == EVLMatch::Ended) || (HUD && HUD->IsTitle()))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("first person: ends (%s)"), bDead ? TEXT("fallen") : (HUD && HUD->IsTitle() ? TEXT("the title") : TEXT("the match is over")));
			SetFirstPerson(false);
		}
	}
	else if (bFirstPersonOnPossess && PC->GetPawn() == this)
	{
		// the controls came to this unit by V (or J in first person): seen through as it is played
		bFirstPersonOnPossess = false;
		if (!bDead && GetWorld()->GetRealTimeSeconds() - FirstPersonAskedAt < 3.0)
		{
			SetFirstPerson(true, false);
		}
	}
	UpdateCursorMode(PC, HUD);
	if (HUD)
	{
		// (P: in the overview with units selected it is Patrol, OverviewCommands; the pause menu otherwise)
		const UVLCommand* Cmd = UVLCommand::Get(this);
		const bool bPatrolKey = !HUD->bMenu && Cmd && ((!bHeroMode && (Cmd->NumSelected() > 0 || AVLTroopShip::Selected(this))) || IsCommandMode());      // (a troop ship patrols too; command mode: P is its patrol)
		if (PC->WasInputKeyJustPressed(EKeys::Escape) && !HUD->bMenu && Cmd && Cmd->IsPatrolDrafting())
		{
			UVLCommand::Get(this)->CancelPatrolDraft();       // Esc lets a patrol being drafted go (and nothing else)
			UE_LOG(LogSovereignRealms, Log, TEXT("patrol draft: cancelled (Esc)"));
		}
		// (the title screen and its screens take no shortcut keys, only Esc: P and F1 there would clash with typing a
		// match's code, K7QP2X; owner's request 2026-11-28)
		else if (PC->WasInputKeyJustPressed(EKeys::Escape) || (PC->WasInputKeyJustPressed(EKeys::P) && !bPatrolKey && !HUD->IsTitle()))
		{
			HUD->OnEscape();
		}
		if (PC->WasInputKeyJustPressed(EKeys::F1) && !HUD->IsTitle())
		{
			HUD->ToggleLegend();            // the controls overlay (in the menus: the Controls screen)
		}
		if (HUD->bMenu)
		{
			HUD->MenuInput(PC, this);
			if (HUD->IsTitle())
			{
				// behind the title screen the overview drifts slowly round the realm
				if (bHeroMode)
				{
					SetHeroMode(false);
					OverviewZoom = 0.32f;
				}
				OverviewYaw += 3.f * DeltaSeconds;
				UpdateOverviewCamera(DeltaSeconds);
			}
			return;
		}
	}
	if (UVLPreview::IsOn(this))
	{
		return;         // (a preview, ?Preview=1: its own camera reads the keys and the mouse, VLPreview.h; he is put away)
	}
	if (bDead)
	{
		// the king fallen, waiting to rise again: the overview only
		if (bHeroMode)
		{
			SetHeroMode(false);
		}
	}

	// J: the other hero. From King David (or any unit, or the overview) the controls go to Jonathan, the archer prince,
	// once he is in the field (he comes to the castle at its third level: UVLBattle::TickJonathan); from Jonathan
	// they go back to King David. Enter / a double click on either in the overview does the same.
	if (PC->WasInputKeyJustPressed(EKeys::J))
	{
		AVLKing* Other = nullptr;
		if (IsJonathan())
		{
			for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
			{
				if (!It->IsTroop() && It->Team == Team)
				{
					Other = *It;
				}
			}
		}
		else if (const UVLBattle* Battle = UVLBattle::Get(this))
		{
			Other = Battle->GetJonathan(Team);
		}
		if (Other && Other != this && Other->IsAlive())
		{
			TakeControlOf(Other);
			return;
		}
	}
	if ((PC->WasInputKeyJustPressed(EKeys::Tab) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top)) && !bDead)
	{
		if (bFirstPerson && FPReturn.bValid && FPReturn.bOverview)
		{
			SetFirstPerson(false);  // (first person taken from the overview: Tab goes back to it as it was, as V does)
		}
		else
		{
			SetHeroMode(!bHeroMode);
		}
	}
	if (PC->WasInputKeyJustPressed(EKeys::V) && !VKeyGuards())
	{
		// V: first person on / off (the owner, 2026-12-07; it was the camera angle, which is in the Esc menu and the
		// settings). In the overview with troops selected V is still Guard, as in the main game: OverviewCommands
		ToggleFirstPerson();
		if (PC->GetPawn() != this)
		{
			return;                 // V took the controls to the selected hero
		}
	}
	// N: the postcard view on / off (it was C until 2026-12-07, when C became the hero's follow me, the owner's call)
	if (PC->WasInputKeyJustPressed(EKeys::N))
	{
		if (bFirstPerson)
		{
			SetFirstPerson(false, false);       // (the postcard: from the hero view)
		}
		SetView(ViewMode == 1 ? (bHeroMode ? 0 : 3) : 1);
	}

	float Fwd = (PC->IsInputKeyDown(EKeys::W) || PC->IsInputKeyDown(EKeys::Up) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::S) || PC->IsInputKeyDown(EKeys::Down) ? 1.f : 0.f);
	float Side = (PC->IsInputKeyDown(EKeys::D) || PC->IsInputKeyDown(EKeys::Right) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::A) || PC->IsInputKeyDown(EKeys::Left) ? 1.f : 0.f);
	Fwd += PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
	Side += PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
	if (TestMoveTime > 0.f)                     // vl.Move: as if the keys were held
	{
		TestMoveTime -= DeltaSeconds;
		Fwd += TestMove.X;
		Side += TestMove.Y;
	}
	const bool bTestRunNow = TestMoveTime > 0.f && bTestRun;
	// double-tap a direction to run (as in Minecraft): he keeps running until every direction key is let go
	{
		static const FKey MoveKeys[8] = { EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::Up, EKeys::Left, EKeys::Down, EKeys::Right };
		const double Now = GetWorld()->GetRealTimeSeconds();
		bool bAnyHeld = false;
		for (int32 i = 0; i < 8; ++i)
		{
			if (PC->WasInputKeyJustPressed(MoveKeys[i]))
			{
				if (LastTapKey == i && Now - LastTapTime < DoubleTapSeconds)
				{
					bTapRun = true;
				}
				LastTapKey = i;
				LastTapTime = Now;
			}
			bAnyHeld |= PC->IsInputKeyDown(MoveKeys[i]);
		}
		if (!bAnyHeld)
		{
			bTapRun = false;
		}
	}
	bool bRun = bTapRun || bTestRunNow || PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift) || PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis) > 0.4f;
	const FVector2D Stick(Fwd, Side);
	const bool bStick = Stick.SizeSquared() > 0.04f;

	// turning and zooming the view, whichever camera is in use
	float MouseX = 0.f, MouseY = 0.f;
	PC->GetInputMouseDelta(MouseX, MouseY);
	const float StickX = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
	const float StickY = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY);
	// Q / E: the owner's call of 2026-11-22 turned them round (Q now turns the view clockwise seen from above, E
	// anticlockwise: each the opposite of what it did), in both views; vl.Cam.KeyTurn -1 is the old way. The stick,
	// the mouse and the trackpad are as they were.
	const float KeyTurn = CVarKeyTurn.GetValueOnGameThread() < 0 ? -1.f : 1.f;
	float Turn = (KeyTurn * ((PC->IsInputKeyDown(EKeys::Q) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::E) ? 1.f : 0.f)) + StickX) * 80.f * DeltaSeconds;
	if (PC->WasInputKeyJustPressed(EKeys::RightMouseButton))
	{
		float MX = 0.f, MY = 0.f;
		PC->GetMousePosition(MX, MY);
		RightDownAt = FVector2D(MX, MY);
		RightTravel = 0.f;
	}
	if (bMouseLookActive)
	{
		// the hero view: the mouse looks round (up is up); the pointer is hidden, a crosshair shows where he aims
		// the setting (100% = MouseLookSpeed), and calmer the further out the view is
		// (through the spyglass, or a bow drawn in first person, the view turns slower by as much as the lens is narrowed)
		const float Speed = MouseLookSpeed * LookSpeedSetting * LookZoomScale() * (bFirstPerson ? 1.f : FMath::Lerp(1.f, LookSpeedFar, FMath::Clamp(Zoom, 0.f, 1.f)));
		// (the user found the first way round inverted on a trackpad: this is the default now; the Esc menu's
		// "Invert look" setting turns either axis back)
		const float SX = (LookInvert & 1) ? -1.f : 1.f;
		const float SY = (LookInvert & 2) ? -1.f : 1.f;
		Turn += SX * MouseX * Speed;
		if (bFirstPerson)
		{
			FPPitch = FMath::Clamp(FPPitch + SY * MouseY * Speed * 0.8f, -FirstPersonPitchLimit, FirstPersonPitchLimit);     // (the eyes' own pitch)
		}
		else
		{
			LookPitch = FMath::Clamp(LookPitch + SY * MouseY * Speed * 0.8f, -40.f, 32.f);
		}
	}
	else if (PC->IsInputKeyDown(EKeys::RightMouseButton) && !(bHeroMode && bRightMouseAims))      // (an archer's right button draws her bow)
	{
		Turn += MouseX * 0.9f;
		RightTravel += FMath::Abs(MouseX) + FMath::Abs(MouseY);
	}
	float Step = 0.f;
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		Step -= ZoomStep;
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		Step += ZoomStep;
	}
	Step += -StickY * 0.43f * DeltaSeconds;
	const bool bReset = PC->WasInputKeyJustPressed(bHeroMode ? EKeys::Home : EKeys::R);     // (the hero view's R commands: HeroCommands)

	// the trackpad: pinch zooms and the two-finger twist turns the view in both modes; a two-finger scroll pans the
	// overview (the ground follows the fingers) and, in hero mode, turns the view (sideways) and zooms (up and down)
	FVector2D Pad = FVector2D::ZeroVector;
	float Pinch = 0.f, Twist = 0.f;
	if (AVLPlayerController* VPC = Cast<AVLPlayerController>(PC))
	{
		VPC->TakeGestures(Pad, Pinch, Twist);
	}
	Step -= Pinch * 0.41f;        // (0.64 before the zoom range grew 1.55 times)
	Turn += Twist * 1.0f;
	if (bHeroMode)
	{
		Turn -= Pad.X * 0.12f;
		Step += Pad.Y * 0.0018f;
	}
	// (the wheel pushed in past the hero view's closest zoom goes to first person, and pushed out of it comes back:
	// VLKingFirstPerson.cpp)
	if (bHeroMode && PC->GetPawn() == this
		&& WheelToFirstPerson((PC->WasInputKeyJustPressed(EKeys::MouseScrollDown) ? 1 : 0) - (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp) ? 1 : 0)))
	{
		Step = 0.f;
	}
	if (bFirstPerson)
	{
		Step = 0.f;                 // (the eyes do not zoom: the hero camera's zoom is kept for V back)
	}
	if (Step != 0.f && ViewMode != (bHeroMode ? 0 : 3) && PC->GetPawn() == this)
	{
		// zooming while the postcard (C) or a test camera is up: back to this mode's own camera, which is the one
		// that zooms (otherwise the wheel seems dead)
		SetView(bHeroMode ? 0 : 3, 0.4f);
	}

	if (CVarInputLog.GetValueOnGameThread() != 0 && (Step != 0.f || Pinch != 0.f || !Pad.IsZero() || PC->WasInputKeyJustPressed(EKeys::LeftMouseButton)))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("input seen: %s step %.3f pinch %.3f pad %.1f %.1f click %d | zoom %.2f overview %.2f arm %.0f armed %d attack %.2f"), bHeroMode ? TEXT("hero") : TEXT("overview"),
			Step, Pinch, Pad.X, Pad.Y, PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) ? 1 : 0, Zoom, OverviewZoom, Boom ? Boom->TargetArmLength : 0.f, bArmed ? 1 : 0, AttackTime);
	}
	if (!bHeroMode)
	{
		// ---- overview: the camera roams, the mouse selects
		OverviewYaw += Turn;
		OverviewZoom = FMath::Clamp(OverviewZoom + Step * OverviewZoomStepScale, 0.f, 1.f);
		if (bReset)
		{
			OverviewYaw = HomeYaw;
		}
		const FRotator Yaw(0.f, OverviewYaw, 0.f);
		const FVector Ahead = FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
		// A and S are attack-move and Stop too (OverviewCommands): with units selected a quick tap is the order and a
		// hold pans once it has lasted CommandKeyTapSeconds; with nobody selected, or while another pan key is down,
		// they pan at once (the main game's rule)
		FVector2D PanStick = Stick;
		{
			const UVLCommand* Cmd = UVLCommand::Get(this);
			const bool bOrders = Cmd && Cmd->NumSelected() > 0;
			const double Now = GetWorld()->GetRealTimeSeconds();
			static const FKey TapKeys[2] = { EKeys::A, EKeys::S };
			const FVector2D Own[2] = { FVector2D(0.f, -1.f), FVector2D(-1.f, 0.f) };     // each one's part of the stick
			const bool bOtherKeys = PC->IsInputKeyDown(EKeys::W) || PC->IsInputKeyDown(EKeys::D) || PC->IsInputKeyDown(EKeys::Up) || PC->IsInputKeyDown(EKeys::Down)
				|| PC->IsInputKeyDown(EKeys::Left) || PC->IsInputKeyDown(EKeys::Right);
			for (int32 k = 0; k < 2; ++k)
			{
				if (PC->WasInputKeyJustPressed(TapKeys[k]))
				{
					TapKeyDownAt[k] = Now;
					bTapKeyPanned[k] = false;
				}
				if (!PC->IsInputKeyDown(TapKeys[k]))
				{
					continue;
				}
				if (!bOrders || bOtherKeys || bTapKeyPanned[1 - k] || bTapKeyPanned[k] || Now - TapKeyDownAt[k] >= CommandKeyTapSeconds)
				{
					bTapKeyPanned[k] = true;
				}
				else
				{
					PanStick -= Own[k];     // not yet: it may be a tap
				}
			}
		}
		if (PanStick.SizeSquared() > 0.04f)
		{
			const FVector Dir = (Ahead * PanStick.X + Right * PanStick.Y).GetClampedToMaxSize(1.f);
			const float Speed = FMath::Lerp(1400.f, 11900.f, OverviewZoom) * (bRun ? 1.8f : 1.f);
			OverviewFocus += Dir * Speed * DeltaSeconds;
		}
		if (!Pad.IsZero())
		{
			// the ground moves with the fingers: further out, a point of scroll covers more ground
			const float PerPoint = FMath::Lerp(1.f, 8.7f, OverviewZoom);
			OverviewFocus += (Ahead * Pad.Y - Right * Pad.X) * PerPoint;
		}
		FBox2D Roam(FVector2D(-9000.f, -9000.f), FVector2D(9000.f, 9000.f));
		if (const UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->IsBuilt())
		{
			Roam += Grid->GetBounds();      // (a map bigger than the town: as far as its ground goes)
		}
		OverviewFocus.X = FMath::Clamp(OverviewFocus.X, Roam.Min.X, Roam.Max.X);
		OverviewFocus.Y = FMath::Clamp(OverviewFocus.Y, Roam.Min.Y, Roam.Max.Y);
		// (and a little short of a side of the map where the land runs on, the more the further out the view is: the
		// map's edge, 2026-12-09, UVLCameraGround::KeepFocusIn. Nothing at a shore)
		if (UVLCameraGround* Ground = UVLCameraGround::Get(this))
		{
			FVector At = OverviewFocus;
			Ground->KeepFocusIn(OverviewFocus, OverviewDistance(OverviewZoom, At));
		}
		if (ViewMode == 3)
		{
			UpdateOverviewCamera(DeltaSeconds);
		}
		OverviewCommands(PC, HUD, bRun);
		if (PC->GetPawn() != this)
		{
			return;                 // took control of another unit
		}
	}
	else
	{
		// ---- hero: the camera holds the diorama angle and follows him
		CamYaw += Turn;
		if (bReset)
		{
			LookPitch = 0.f;
			FPPitch = 0.f;
			CamYaw = HomeYaw;
			ManualPitch = ManualArm = 0.f;
		}
		if (Step != 0.f)
		{
			Zoom = FMath::Clamp(Zoom + Step, 0.f, 1.f);
			ManualPitch = ManualArm = 0.f;
		}
		if (PC->WasInputKeyJustPressed(EKeys::SpaceBar) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom))
		{
			Jump();
		}
		if (PC->WasInputKeyJustReleased(EKeys::SpaceBar) || PC->WasInputKeyJustReleased(EKeys::Gamepad_FaceButton_Bottom))
		{
			StopJumping();
		}
		if (!bTroop && (PC->WasInputKeyJustPressed(EKeys::F) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Left)))
		{
			bArmed = !bArmed;
			bAttackQueued = false;
			if (AVLPlayerController* Mine = Cast<AVLPlayerController>(PC); Mine && IsNetCopy())
			{
				Mine->ServerSetArmed(this, bArmed);     // (multiplayer: the host's copy draws or sheathes too)
			}
		}
		// commanding from here: R turns command mode on (at the crosshair a left click selects, a right click orders,
		// Shift queues); out of it the right click (Ctrl / Cmd + click) orders the selection; 1..6 the platoons, G follow
		// me (a command's click is not a swing)
		// (the pointer shown in the hero view, C's postcard or mouse look off: the minimap and the platoon panel take
		// their clicks first, as in the overview)
		bool bHudClick = false;
		// (first person: the minimap and the panels take no clicks; the Test World's dev tools panel, open, does)
		if (HUD && !bMouseLookActive && (!bFirstPerson || UVLDevTools::IsPanelShown(this)))
		{
			float HX = 0.f, HY = 0.f;
			if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && PC->GetMousePosition(HX, HY))
			{
				bHudClick = HUD->OnMousePress(FVector2D(HX, HY), false);
			}
			else if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightTravel < 6.f && PC->GetMousePosition(HX, HY))
			{
				HUD->OnMousePress(FVector2D(HX, HY), true);
			}
		}
		const bool bCommandClick = HeroCommands(PC, bHudClick);
		if (PC->GetPawn() != this)
		{
			return;                 // took control of another unit
		}
		if (!bCommandClick && (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) || PC->WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder)))
		{
			// a swing turns him towards the pointer for FaceMouseHoldSeconds, then he faces his way of walking again
			float Yaw = 0.f;
			if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) && PointerYaw(PC, Yaw))
			{
				FaceYaw = Yaw;
				FaceMouseLeft = FaceMouseHoldSeconds;
			}
			Attack();
		}
	}
	// the hero camera keeps its angle up to date even while the overview is shown, so switching back is seamless
	{
		const float Curve = Zoom * Zoom;                    // fine steps close in, long ones far out
		TargetArm = ManualArm > 0.f ? ManualArm : FMath::Lerp(ArmNear, ArmFar, Curve);
		const float Pitch = FMath::Clamp((ManualPitch != 0.f ? ManualPitch : HeroPitch(Zoom)) + LookPitch, -80.f, 8.f);
		const FRotator Now = PC->GetControlRotation();
		float NewPitch = FMath::FInterpTo(Now.Pitch > 180.f ? Now.Pitch - 360.f : Now.Pitch, Pitch, DeltaSeconds, 6.f);
		float NewArm = Boom ? FMath::FInterpTo(Boom->TargetArmLength, TargetArm, DeltaSeconds, 6.f) : TargetArm;
		float NewYaw = CamYaw;
		if (bFirstPerson || FPBlend > 0.f || bFPBodyHidden)
		{
			TickFirstPerson(PC, DeltaSeconds, Pitch, NewPitch, NewArm, NewYaw);     // (VLKingFirstPerson.cpp)
		}
		PC->SetControlRotation(FRotator(NewPitch, NewYaw, 0.f));
		if (Boom)
		{
			Boom->TargetArmLength = NewArm;
		}
	}

	// ---- moving him: the keys in hero mode, or an order
	FVector Wish = FVector::ZeroVector;
	if (bAutoWalk && bHeroMode && bStick)
	{
		StopOrder();                // the player takes the controls
	}
	if (AutoSteer(DeltaSeconds, Wish))
	{
		bRun = bAutoRun;
	}
	else if (bHeroMode && bStick)
	{
		const FRotator Yaw(0.f, CamYaw, 0.f);
		Wish = (FRotationMatrix(Yaw).GetUnitAxis(EAxis::X) * Stick.X + FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y) * Stick.Y).GetClampedToMaxSize(1.f);
	}
	GetCharacterMovement()->MaxWalkSpeed = bRun ? RunSpeed : WalkSpeed;
	if (PaceCap > 0.f && bAutoWalk && !bHeroMode)
	{
		GetCharacterMovement()->MaxWalkSpeed = FMath::Min(PaceCap, FMath::Max(RunSpeed, WalkSpeed));     // on an order with his troops: the march's speed for him
	}
	if (MoveSpeedCap > 0.f && (bHeroMode || bAutoWalk))      // (on orders too: an archer shooting on the move, UVLArcherCombat::SetMoveTarget)
	{
		GetCharacterMovement()->MaxWalkSpeed = FMath::Min(GetCharacterMovement()->MaxWalkSpeed, MoveSpeedCap);     // an archer drawing her bow
	}
	if (IsNetCopy() && GetCharacterMovement()->MaxWalkSpeed != NetPaceSent)
	{
		// multiplayer: the host moves its copy at the same pace (walking, running, a march's), or the two would
		// disagree about where the unit is
		if (AVLPlayerController* Mine = Cast<AVLPlayerController>(PC))
		{
			NetPaceSent = GetCharacterMovement()->MaxWalkSpeed;
			Mine->ServerSetPace(this, NetPaceSent);
		}
	}
	if (!Wish.IsNearlyZero())
	{
		AddMovementInput(Wish, 1.f);
	}
	// his own way: the player's units he walks into step aside (foes do not)
	MakeWay(DeltaSeconds, !bDead && (bHeroMode || bAutoWalk));     // (in the overview, walking an order: by its rank, WayRank)
	// after a swing he faces where it was aimed (the pointer when clicked) for FaceMouseHoldSeconds, WASD strafing; then
	// he turns back to his way of walking (the movement component's own turn). Archers aim with their own component.
	if (!bTroop || !FindComponentByClass<UVLArcherCombat>())
	{
		FaceMouseLeft = FMath::Max(0.f, FaceMouseLeft - DeltaSeconds);
		if (bFirstPerson && bHeroMode)
		{
			FaceYaw = CamYaw;       // first person: he faces the way his eyes look (strafing with A / D)
			FaceMouseLeft = FMath::Max(FaceMouseLeft, 0.1f);
		}
		const bool bFace = bFaceMouseWhenArmed && bHeroMode && FaceMouseLeft > 0.f && !bAutoWalk;
		GetCharacterMovement()->bOrientRotationToMovement = !bFace;
		if (bFace)
		{
			const FRotator Now = GetActorRotation();
			SetActorRotation(FRotator(0.f, FMath::FixedTurn(Now.Yaw, FaceYaw, FaceMouseTurnRate * DeltaSeconds), 0.f));
		}
	}
}

float AVLKing::HeroPitch(float InZoom) const
{
	// the camera-angle setting, as in the main game: Classic (the tuned pitches), Low, Battlefield (shallow, more of
	// the land ahead). Near and far ends of the zoom each get their own pitch.
	// (Battlefield, 2026-12-05, the owner: "the shallow POV should be even more shallow, like really shallow": it was
	// -6 near and -23 far)
	static const float Hero[3][2] = { { 0.f, 0.f }, { -11.f, -36.f }, { -2.5f, -17.f } };
	const int32 A = FMath::Clamp(CameraAngle, 0, 2);
	const float Near = A == 0 ? PitchNear : Hero[A][0];
	const float Far = A == 0 ? PitchFar : Hero[A][1];
	return FMath::Lerp(Near, Far, FMath::Clamp(InZoom, 0.f, 1.f));
}

float AVLKing::ListenDistance(const FVector& At) const
{
	const float Flat = FVector::Dist2D(At, GetListenFocus());
	if (bHeroMode)
	{
		return Flat;
	}
	// the camera's pull beyond the default zoom (OverviewZoom starts at 0.18), on the zoom's own curve
	auto Pull = [this](float Z) { Z = FMath::Clamp(Z, 0.f, 1.f); return FMath::Lerp(OverviewNear, OverviewFar, Z * Z); };
	const float Extra = FMath::Max(0.f, Pull(OverviewZoom) - Pull(0.18f));
	return FMath::Sqrt(FMath::Square(Flat) + FMath::Square(Extra));
}

float AVLKing::OverviewDistance(float InZoom, FVector& InOutFocus) const
{
	const float Z = FMath::Clamp(InZoom, 0.f, 1.f);
	float Dist = FMath::Lerp(OverviewNear, OverviewFar, Z * Z);
	FVector2D Centre;
	const float Whole = WholeMapDistance(Centre);
	if (Whole > OverviewFar)
	{
		// the usual zoom untouched up to three quarters; from there out to the whole map, the focus to its middle
		const float E = FMath::SmoothStep(0.75f, 1.f, Z);
		Dist += (Whole - OverviewFar) * E;
		InOutFocus.X = FMath::Lerp(float(InOutFocus.X), float(Centre.X), E);
		InOutFocus.Y = FMath::Lerp(float(InOutFocus.Y), float(Centre.Y), E);
	}
	return Dist;
}

float AVLKing::WholeMapDistance(FVector2D& OutCentre) const
{
	const UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->IsBuilt())
	{
		return 0.f;
	}
	const FBox2D Ground = Grid->GetBounds();
	float Aspect = 16.f / 9.f;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
		if (Size.X > 0 && Size.Y > 0)
		{
			Aspect = float(Size.X) / float(Size.Y);
		}
	}
	const float Pitch = OverviewPitch(1.f);
	const TArray<float> Key = { float(Ground.Min.X), float(Ground.Min.Y), float(Ground.Max.X), float(Ground.Max.Y), Aspect, OverviewFOV, Pitch };
	if (Key == WholeMapKey)
	{
		OutCentre = WholeMapCentre;
		return WholeMapDist;
	}
	// The map's ground, a square of its larger side round its middle (with a 5% margin), must be inside the view's
	// frustum: every corner in front of the eye and within the half angles, for eight yaws (the furthest of them, so the
	// distance does not change as the view turns). Found by halving between the near limit and far past it.
	const FVector2D C = Ground.GetCenter();
	const float Half = 0.5f * FMath::Max(Ground.GetSize().X, Ground.GetSize().Y) * 1.05f;
	const float TanH = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(OverviewFOV, 5.f, 170.f) * 0.5f));
	const float TanV = TanH / FMath::Max(Aspect, 0.1f);
	auto Fits = [&](float D, float Yaw)
	{
		const FRotationMatrix M(FRotator(Pitch, Yaw, 0.f));
		const FVector F = M.GetUnitAxis(EAxis::X), R = M.GetUnitAxis(EAxis::Y), U = M.GetUnitAxis(EAxis::Z);
		const FVector Eye = -F * D;     // (the focus at the origin, on the ground)
		for (int32 k = 0; k < 4; ++k)
		{
			const FVector P((k & 1) ? Half : -Half, (k & 2) ? Half : -Half, 0.f);
			const FVector V = P - Eye;
			const float X = float(FVector::DotProduct(V, F));
			if (X <= 1.f || FMath::Abs(float(FVector::DotProduct(V, R))) > X * TanH || FMath::Abs(float(FVector::DotProduct(V, U))) > X * TanV)
			{
				return false;
			}
		}
		return true;
	};
	float Need = 0.f;
	for (int32 y = 0; y <= 8; ++y)
	{
		const float Yaw = y * 11.25f;   // (0 .. 90: a square repeats itself every quarter turn)
		float Lo = OverviewNear, Hi = FMath::Max(OverviewFar, Half * 40.f);
		if (!Fits(Hi, Yaw))
		{
			continue;                   // (never fits: a pitch too shallow for this view; left to the usual far limit)
		}
		for (int32 i = 0; i < 40; ++i)
		{
			const float Mid = 0.5f * (Lo + Hi);
			(Fits(Mid, Yaw) ? Hi : Lo) = Mid;
		}
		Need = FMath::Max(Need, Hi);
	}
	WholeMapKey = Key;
	WholeMapDist = Need;
	WholeMapCentre = C;
	OutCentre = C;
	UE_LOG(LogSovereignRealms, Log, TEXT("overview: the whole map (%.0f x %.0f m) is in view at %.0f m (usual far %.0f m; aspect %.2f, FOV %.0f, pitch %.0f)"),
		Ground.GetSize().X / 100.f, Ground.GetSize().Y / 100.f, Need / 100.f, OverviewFar / 100.f, Aspect, OverviewFOV, Pitch);
	return Need;
}

float AVLKing::OverviewPitch(float InZoom) const
{
	// Battlefield (shallow), 2026-12-05, the owner: "the shallow POV should be even more shallow, like really shallow".
	// Close in it now looks out across the land, 5 degrees under the horizontal (it was 11: the eye is then 2 m over
	// the ground at the nearest zoom, just over the 1.5 m the camera keeps clear of it, UVLCameraGround), and it stays
	// low for longer as the view pulls back (the zoom to the power 1.5: 7 degrees at the default zoom where it was
	// 14.5, 14 half way out where it was 21); all the way out it is the 30.5 degrees it was, so the whole map still fits.
	static const float Over[3][2] = { { 0.f, 0.f }, { -16.f, -43.f }, { -5.f, -30.5f } };
	const int32 A = FMath::Clamp(CameraAngle, 0, 2);
	const float Near = A == 0 ? OverviewPitchNear : Over[A][0];
	const float Far = A == 0 ? OverviewPitchFar : Over[A][1];
	const float Z = FMath::Clamp(InZoom, 0.f, 1.f);
	return FMath::Lerp(Near, Far, A == 2 ? FMath::Pow(Z, 1.5f) : Z);
}

const TCHAR* AVLKing::CameraAngleName(int32 Angle)
{
	static const TCHAR* Names[3] = { TEXT("Classic (steep)"), TEXT("Low"), TEXT("Battlefield (shallow)") };
	return Names[FMath::Clamp(Angle, 0, 2)];
}

const TCHAR* AVLKing::LookInvertName(int32 Invert)
{
	static const TCHAR* Names[4] = { TEXT("Off"), TEXT("Left / right"), TEXT("Up / down"), TEXT("Both") };
	return Names[FMath::Clamp(Invert, 0, 3)];
}

void AVLKing::CycleLookInvert()
{
	LookInvert = (FMath::Clamp(LookInvert, 0, 3) + 1) % 4;
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		It->LookInvert = LookInvert;
	}
	if (GConfig)
	{
		GConfig->SetInt(TEXT("SovereignRealms.Camera"), TEXT("LookInvertV2"), LookInvert, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void AVLKing::CycleLookSpeed()
{
	// 25% .. 150% in quarters; 75% is the original speed
	float Next = FMath::RoundToFloat(LookSpeedSetting * 4.f) / 4.f + 0.25f;
	if (Next > 1.5f + KINDA_SMALL_NUMBER)
	{
		Next = 0.25f;
	}
	SetLookSpeed(Next, true);
}

void AVLKing::SetLookSpeed(float Speed, bool bSave)
{
	LookSpeedSetting = FMath::Clamp(Speed, 0.1f, 2.f);
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		It->LookSpeedSetting = LookSpeedSetting;
	}
	if (bSave)
	{
		if (GConfig)
		{
			GConfig->SetFloat(TEXT("SovereignRealms.Camera"), TEXT("LookSpeed"), LookSpeedSetting, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("look speed: %.0f%%"), LookSpeedSetting * 100.f);
	}
}

void AVLKing::CycleCameraAngle()
{
	CameraAngle = (FMath::Clamp(CameraAngle, 0, 2) + 1) % 3;
	// every unit the player may take over looks the same way, and the choice is kept for the next session
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		It->CameraAngle = CameraAngle;
	}
	if (GConfig)
	{
		GConfig->SetInt(TEXT("SovereignRealms.Camera"), TEXT("CameraAngle"), CameraAngle, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	UpdateOverviewCamera(0.f, false);
	UE_LOG(LogSovereignRealms, Log, TEXT("camera angle: %s"), CameraAngleName(CameraAngle));
}

bool AVLKing::GetAimRay(APlayerController* PC, FVector& Origin, FVector& Dir) const
{
	if (!PC)
	{
		return false;
	}
	if (bMouseLookActive)
	{
		// through the crosshair (a little above the middle of the view, ahead of him)
		int32 SX = 0, SY = 0;
		PC->GetViewportSize(SX, SY);
		return SX > 0 && PC->DeprojectScreenPositionToWorld(SX * 0.5f, SY * CrosshairY(), Origin, Dir);
	}
	return PC->DeprojectMousePositionToWorld(Origin, Dir);
}

void AVLKing::UpdateCursorMode(APlayerController* PC, const AVLHUD* HUD)
{
	// (Alt / Option held: the pointer is free for as long, to click the hero view's buttons: Follow me, the minimap,
	// the platoon panel; their tooltips show while it is held too)
	const bool bAltFree = PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt);
	// (the Test World's dev tools panel open, F10: the pointer free for its buttons, as for the menu; 2026-12-07, its Fog
	// button "always off": a click on it in the hero view was the hero's swing)
	const bool bWant = bMouseLook && bHeroMode && ViewMode == 0 && !bAltFree && !(HUD && HUD->bMenu) && !UVLDevTools::IsPanelShown(this) && PC->GetPawn() == this;
	// At launch the window can come up without the keyboard and mouse focus (the input mode is applied before the
	// window is in front): until the game viewport really has the mouse, focus it and capture again, twice a second.
	if (bWant && bCursorModeSet)
	{
		UGameViewportClient* GVC = GetWorld()->GetGameViewport();
		const bool bCaptured = GVC && GVC->Viewport && GVC->Viewport->HasMouseCapture();
		CaptureRetry -= GetWorld()->GetDeltaSeconds();
		if (!bCaptured && CaptureRetry <= 0.f && FSlateApplication::IsInitialized())
		{
			CaptureRetry = 0.5f;
			TSharedPtr<SWindow> Window = GVC ? GVC->GetWindow() : nullptr;
			if (Window.IsValid() && Window->IsActive())
			{
				FSlateApplication::Get().SetAllUserFocusToGameViewport();
				FInputModeGameOnly Mode;
				Mode.SetConsumeCaptureMouseDown(false);
				PC->SetInputMode(Mode);
			}
		}
	}
	// (Windows: the pointer stays inside the game while it is full screen, so the lock follows the window mode)
	const EMouseLockMode Lock = UVLGraphics::PointerLock();
	if (bWant == bMouseLookActive && bCursorModeSet && (bWant || Lock == CursorLock))
	{
		return;
	}
	bCursorModeSet = true;
	bMouseLookActive = bWant;
	if (bWant)
	{
		FInputModeGameOnly Mode;
		Mode.SetConsumeCaptureMouseDown(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = false;
	}
	else
	{
		// the overview, the postcard and the menu: the pointer is back and free to leave the window (a full-screen
		// game on Windows keeps it: UVLGraphics::PointerLock)
		CursorLock = Lock;
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(Lock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = true;
	}
}

bool AVLKing::GetAimPoint(APlayerController* PC, FVector& OutPoint, float SkyDistance, bool* bOutSky) const
{
	FVector Origin, Dir;
	if (!GetWorld() || !GetAimRay(PC, Origin, Dir))
	{
		return false;
	}
	return GetAimPointAlong(Origin, Dir, OutPoint, SkyDistance, bOutSky);
}

bool AVLKing::GetAimPointAlong(const FVector& Origin, const FVector& Dir, FVector& OutPoint, float SkyDistance, bool* bOutSky, AActor** OutActor) const
{
	UWorld* World = GetWorld();
	if (bOutSky)
	{
		*bOutSky = false;
	}
	if (OutActor)
	{
		*OutActor = nullptr;
	}
	if (!World)
	{
		return false;
	}
	const FVector Me = GetActorLocation();
	const bool bLook = bMouseLookActive;
	// The crosshair's ray starts at the camera, behind him: whatever it meets before it has passed him (a tree, a roof
	// or a fence close to the lens) is drawn under the crosshair but is not what he aims at. Follow it only from
	// the point level with him onwards (and clear of his own body).
	const float Level = bLook ? FMath::Max(0.f, float(FVector::DotProduct(Me - Origin, Dir))) + GetCapsuleComponent()->GetScaledCapsuleRadius() + 40.f : 0.f;
	const float Far = Level + 60000.f;
	// (complex, as an arrow's trace is: what the aim meets is what the arrow meets)
	FCollisionQueryParams Params(TEXT("AimPoint"), true, this);
	bool bFound = false;
	FVector Point = FVector::ZeroVector;
	float Reach = Far;
	for (int32 Try = 0; Try < 12; ++Try)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Origin + Dir * Level, Origin + Dir * Far, ECC_Visibility, Params))
		{
			break;
		}
		const AActor* Struck = Hit.GetActor();
		if (Struck && (Struck->IsA<APawn>() || Struck->ActorHasTag(TEXT("Canopy"))))
		{
			Params.AddIgnoredActor(Struck);     // units (a foe is found below), and the leaves the camera cuts away: the aim passes through
			continue;
		}
		if (Hit.bStartPenetrating && Hit.GetComponent())
		{
			Params.AddIgnoredComponent(Hit.GetComponent());     // the ray starts inside it (he stands against it): not ahead
			continue;
		}
		Point = Hit.ImpactPoint;
		Reach = float(FVector::DotProduct(Point - Origin, Dir));
		bFound = true;
		if (OutActor)
		{
			*OutActor = Hit.GetActor();
		}
		break;
	}
	// A foe's body the ray passes through before that catches it (units do not stop a visibility trace; an arrow
	// strikes a foe's body, UVLArrows::UnitOnPath): the point on the ray in the middle of the body.
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		const FVector From = Origin + Dir * Level;
		for (TActorIterator<AVLKing> It(World); It; ++It)
		{
			const AVLKing* U = *It;
			if (U == this || !Battle->IsHostile(U, Team))
			{
				continue;
			}
			const UCapsuleComponent* Cap = U->GetCapsuleComponent();
			const float Half = Cap->GetScaledCapsuleHalfHeight(), Rad = Cap->GetScaledCapsuleRadius();
			const FVector C = U->GetActorLocation();
			FVector OnRay, OnBody;
			FMath::SegmentDistToSegmentSafe(From, Origin + Dir * Reach, C - FVector(0.f, 0.f, Half * 0.9f), C + FVector(0.f, 0.f, Half * 0.9f), OnRay, OnBody);
			const float Along = float(FVector::DotProduct(OnRay - Origin, Dir));
			if (FVector::DistSquared(OnRay, OnBody) <= FMath::Square(Rad) && Along < Reach)
			{
				Reach = Along;
				Point = OnRay;
				bFound = true;
				if (OutActor)
				{
					*OutActor = const_cast<AVLKing*>(U);
				}
			}
		}
	}
	if (!bFound)
	{
		if (bLook)
		{
			Point = Origin + Dir * (Level + FMath::Max(SkyDistance, 300.f));        // nothing ahead: along the crosshair
			bFound = true;
			if (bOutSky)
			{
				*bOutSky = true;
			}
		}
		else if (Dir.Z < -0.01f)
		{
			Point = Origin + Dir * ((GetFeet().Z - Origin.Z) / Dir.Z);        // the pointer on the ground at his feet
			bFound = true;
		}
	}
	if (bFound && bLook)
	{
		// never behind him as the camera looks: at least a little ahead, flat, along the crosshair's way
		const FVector Ahead = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FRotator(0.f, CamYaw, 0.f).Vector());
		const FVector To(Point.X - Me.X, Point.Y - Me.Y, 0.f);
		const float Along = FVector::DotProduct(To, Ahead);
		if (Along < 60.f)
		{
			Point += Ahead * (60.f - Along);
		}
	}
	OutPoint = Point;
	return bFound;
}

bool AVLKing::PointerYaw(APlayerController* PC, float& OutYaw) const
{
	FVector To;
	if (bMouseLookActive)
	{
		// the crosshair: the way to what it points at ahead of him (never back towards the camera)
		FVector Point;
		if (!GetAimPoint(PC, Point))
		{
			return false;
		}
		To = Point - GetActorLocation();
	}
	else
	{
		FVector Origin, Dir;
		if (!GetAimRay(PC, Origin, Dir) || Dir.Z > -0.05f)
		{
			return false;           // the pointer is on the sky: its ray never comes down to the ground
		}
		// where the pointer's ray meets the ground at his feet
		const float FeetZ = GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		To = Origin + Dir * ((FeetZ - Origin.Z) / Dir.Z) - GetActorLocation();
	}
	if (To.SizeSquared2D() < 30.f * 30.f)
	{
		return false;
	}
	OutYaw = To.Rotation().Yaw;
	return true;
}

void AVLKing::OnRep_Health(float Old)
{
	if (Health < Old - 0.01f && !bDead)
	{
		ShowHurt();         // (the joining game: the host's blow landed)
	}
}

void AVLKing::ReceiveDamage(float Amount, AActor* From)
{
	if (Amount <= 0.f || bDead || IsNetCopy())
	{
		return;
	}
	SetMovementAwake(true);         // (hurt: awake for whatever follows)
	Health = FMath::Max(0.f, Health - Amount);
	ShowHurt();
	if (!bTroop)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("King hurt: %.0f from %s, health %.0f"), Amount, From ? *From->GetName() : TEXT("nobody"), Health);
	}
	if (Health <= 0.f)
	{
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->OnUnitKilled(this, From);
		}
		else
		{
			Die();
		}
	}
}

void AVLKing::ShowHurt()
{
	LastHurtTime = GetWorld()->GetTimeSeconds();
	HitPauseLeft = FMath::Max(0.f, HitPauseSeconds);
	FlashLeft = CVarHitFlash.GetValueOnGameThread() != 0 ? FMath::Max(0.f, HitFlashSeconds) : 0.f;
	if (FlashMID && FlashLeft > 0.f)
	{
		if (bRigInstanced)
		{
			bFlashOn = true;
			bRigFlashDirty = true;
		}
		else if (!bFlashOn)
		{
			for (UStaticMeshComponent* PartMesh : Meshes)
			{
				PartMesh->SetOverlayMaterial(FlashMID);
			}
			bFlashOn = true;
		}
	}
}

void AVLKing::OnRep_Dead()
{
	// the joining game: the host's copy fell (or, the king, rose again): what Die and Revive show
	if (bDead)
	{
		DeadTime = 0.f;
		{
			const TGuardValue<bool> Quiet(bNetQuiet, true);
			StopOrder();
		}
		ClearQueue();
		if (UVLArcherCombat* A = UVLArcherCombat::For(this, false))
		{
			A->LetDown();
		}
		GarrisonIn = nullptr;
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (UVLCommand* Command = UVLCommand::Get(this))
		{
			Command->OnUnitDied(this);          // (out of this game's selection and its platoons)
		}
		if (APlayerController* PC = Cast<APlayerController>(GetController()); PC && PC->IsLocalController())
		{
			// the unit this game plays has fallen: first person ends now (its hidden neighbours shown again), and the
			// view leaves it. The host hands the controls to the king and opens the overview over the castle
			// (AVLPlayerController::ClientShowCastle)
			if (bFirstPerson || FPBlend > 0.f)
			{
				ClearFirstPersonNow();
			}
			if (AVLPlayerController* Mine = Cast<AVLPlayerController>(PC))
			{
				// (fallen in the overview: where it looked, for the host's word to keep, ClientShowCastle)
				Mine->bLostFocusValid = !bHeroMode;
				Mine->LostFocus = OverviewFocus;
			}
			if (!bTroop && bHeroMode)
			{
				SetHeroMode(false);             // the king fallen: the overview until he rises again (the host sends
			}                                   // where it looks: the castle)
		}
	}
	else
	{
		DeadTime = 0.f;
		SetActorHiddenInGame(false);        // (the king risen again; the fog hides him again if he is out of sight)
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		RigSetFigure(FigureLocal.GetLocation(), FQuat::Identity);
		bRigForce = true;
	}
}

void AVLKing::Die()
{
	if (bDead)
	{
		return;
	}
	bDead = true;
	SetMovementAwake(true);         // (asleep on a lookout: awake to fall as any other does)
	DeadTime = 0.f;
	Health = 0.f;
	StopOrder();
	ClearQueue();
	if (UVLSwordsmanCombat* S = UVLSwordsmanCombat::For(this, false))
	{
		S->Stop();
	}
	if (UVLArcherCombat* A = UVLArcherCombat::For(this, false))
	{
		A->Stop();
		A->LetDown();
	}
	if (UVLCatapultCombat* C = UVLCatapultCombat::For(this, false))
	{
		C->Stop();
	}
	GarrisonIn = nullptr;
	PendingGarrison = nullptr;
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	// the player was playing it: back to the castle (the owner, 2026-12-10: "it should just go back to the castle", not
	// to King David). The overview is carried by the king, so a troop hands the controls to him, but nobody is played:
	// the overview opens over the castle. The king himself falling: the same, until he rises again there.
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		// (played: the hero view or first person. Fallen while the player was in the overview, carrying it: the
		// overview stays where it looked, as before, with no jump home in the middle of a battle elsewhere)
		const bool bPlayed = bHeroMode;
		const FVector Home = (bPlayed || !PC->IsLocalController()) ? CastleViewPoint() : FVector(OverviewFocus);
		AVLKing* King = nullptr;
		for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
		{
			if (!It->IsTroop() && It->Team == Team)
			{
				King = *It;
			}
		}
		if (bTroop && King && King != this)
		{
			if (bFirstPerson || FPBlend > 0.f)
			{
				ClearFirstPersonNow();          // (first person is not handed on to the king: it ends here)
			}
			TakeControlOf(King);
			King->bFirstPersonOnPossess = false;
		}
		AVLKing* InHand = Cast<AVLKing>(PC->GetPawn());
		(InHand ? InHand : this)->ShowCastle(Home, !bPlayed);
		UE_LOG(LogSovereignRealms, Log, TEXT("%s fell while played%s: the overview %s (%.0f %.0f)%s"), *DisplayName, bPlayed ? TEXT("") : TEXT(" (in the overview)"),
			bPlayed ? TEXT("over the castle") : TEXT("stays"), Home.X, Home.Y, PC->IsLocalController() ? TEXT("") : TEXT(", the joining player's"));
	}
}

FVector AVLKing::CastleViewPoint() const
{
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		if (const AActor* Castle = Battle->GetCastle(Team))
		{
			return Castle->GetActorLocation();
		}
	}
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		if (!It->IsTroop() && It->Team == Team && !It->IsDead())
		{
			return It->GetActorLocation();      // (no castle: a sandbox, or it has fallen)
		}
	}
	return GetActorLocation();
}

void AVLKing::ShowCastle(const FVector& At, bool bKeepView)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}
	if (!PC->IsLocalController())
	{
		// the host, the joining player's unit: the view is that game's; this side only stops playing it in the hero view
		NetSetHero(false);
		bCommandMode = bCommandChain = bChainHeldByTest = false;
		if (AVLPlayerController* Theirs = Cast<AVLPlayerController>(PC))
		{
			Theirs->ClientShowCastle(At, bKeepView);
		}
		return;
	}
	if (bFirstPerson || FPBlend > 0.f)
	{
		ClearFirstPersonNow();
	}
	bFirstPersonOnPossess = false;
	if (bHeroMode)
	{
		SetHeroMode(false);
	}
	LookAt(At, -1.f, TNumericLimits<float>::Max());     // (the zoom and the turn kept)
}

void AVLKing::Revive(const FVector& Feet)
{
	bDead = false;
	DeadTime = 0.f;
	Health = MaxHealth;
	SetActorHiddenInGame(false);
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SetActorLocation(Feet + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f), false, nullptr, ETeleportType::TeleportPhysics);
	RigSetFigure(FigureLocal.GetLocation(), FQuat::Identity);
	bRigForce = true;
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Post = Feet;
	LastStruckBy = nullptr;
	UE_LOG(LogSovereignRealms, Log, TEXT("%s rises again at %s"), *DisplayName, *Feet.ToCompactString());
}

void AVLKing::TickDeath(float DeltaSeconds)
{
	DeadTime += DeltaSeconds;
	// he topples over sideways (stiffly: a wooden toy), lies a moment, and is gone
	const float Fall = FMath::Clamp(DeadTime / 0.55f, 0.f, 1.f);
	const float Ease = Fall * Fall * (3.f - 2.f * Fall);
	if (IsSiege())
	{
		// a catapult does not fall over as a man does: it breaks down where it stands (a list to one side, its nose
		// down, its arm dropped: UVLCatapultCombat::PoseRig), then sinks into the ground and is gone
		RigSetFigure(FigureRest + FVector(0.f, 0.f, -8.f * Ease - FMath::Max(0.f, DeadTime - VLRules::CorpseSeconds + 0.8f) * 120.f), FRotator(7.f * Ease, 0.f, -13.f * Ease).Quaternion());
	}
	else
	RigSetFigure(FigureRest + FVector(0.f, 0.f, 18.f * Ease - FMath::Max(0.f, DeadTime - VLRules::CorpseSeconds + 0.8f) * 60.f), FRotator(0.f, 0.f, -84.f * Ease).Quaternion());
	if (DeadTime >= VLRules::CorpseSeconds)
	{
		if (bTroop)
		{
			if (IsNetCopy())
			{
				return;         // (the host takes it away, and with it this copy)
			}
			if (AController* C = GetController(); C && !Cast<APlayerController>(C))
			{
				C->UnPossess();
				C->Destroy();
			}
			Destroy();
		}
		else if (!IsHidden())
		{
			SetActorHiddenInGame(true);         // the king: until he rises again at his castle (UVLBattle)
		}
	}
}

float AVLKing::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Taken = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	ReceiveDamage(Taken, DamageCauser);
	return Taken;
}

void AVLKing::UpdateFlash(float Dt)
{
	if (!bFlashOn)
	{
		return;
	}
	FlashLeft -= Dt;
	if (FlashLeft <= 0.f || !FlashMID)
	{
		if (bRigInstanced)
		{
			bRigFlashDirty = true;
		}
		else
		{
			for (UStaticMeshComponent* PartMesh : Meshes)          // his own materials were never touched: just lift the overlay
			{
				PartMesh->SetOverlayMaterial(nullptr);
			}
		}
		bFlashOn = false;
		return;
	}
	if (bRigInstanced)
	{
		bRigFlashDirty = true;
		return;
	}
	const float T = 1.f - FlashLeft / FMath::Max(HitFlashSeconds, 0.001f);
	const float Fade = T < HitFlashHold ? 1.f : 1.f - Smooth((T - HitFlashHold) / FMath::Max(1.f - HitFlashHold, 0.001f));
	static const FName FlashName(TEXT("Flash"));
	FlashMID->SetScalarParameterValue(FlashName, Fade * HitFlashStrength);
}

namespace
{
	// ---- the pose: one number per channel, so poses blend by plain interpolation. Angles in degrees, lengths in cm.
	enum EPose
	{
		P_Drop, P_Shift,                     // the pelvis: down, forward (the feet stay where they are)
		P_PelvLean, P_PelvTwist, P_PelvSide, // lean forward +, twist to his right +, tip to his right +
		P_ChestLean, P_ChestTwist, P_ChestSide,   // the chest, measured against the figure (not against the pelvis)
		P_HeadLean, P_HeadTwist,             // the head, likewise
		P_ArmLP, P_ArmLIn, P_ArmLOut, P_ElbowL,   // shoulder: swing forward +, across the body +, away from the body +; elbow bend
		P_ArmRP, P_ArmRIn, P_ArmROut, P_ElbowR,
		P_FootLX, P_FootLY, P_FootLZ,        // where each sole stands, from its place at rest: forward, to his right, up
		P_FootRX, P_FootRY, P_FootRZ,
		P_AirThighL, P_AirKneeL, P_AirThighR, P_AirKneeR,   // the legs while nothing carries him
		P_Tilt,                              // the whole figure pitched forward about the hips (airborne only)
		P_BladeX, P_BladeY, P_BladeZ,        // where the blade points, chest space
		P_Count
	};
	static_assert(P_Count <= 40, "AVLKing::SwingShown and SwingCarry hold a pose each");

	bool IsLower(int32 C)
	{
		return C == P_Drop || C == P_Shift || (C >= P_FootLX && C <= P_FootRZ);
	}

	// The battle stance (References/king_stance.png): a wide lunge, right foot forward, knees bent, chest turned to
	// the left, the sword hand before his belt and the blade across his body, the free fist low and forward.
	void GuardPose(float* P)
	{
		P[P_Drop] = 8.f;
		P[P_Shift] = 0.f;
		P[P_FootRX] = 26.f;  P[P_FootRY] = 7.f;   P[P_FootRZ] = 0.f;
		P[P_FootLX] = -20.f; P[P_FootLY] = -9.f;  P[P_FootLZ] = 0.f;
		P[P_PelvLean] = 4.f;   P[P_PelvTwist] = -6.f;   P[P_PelvSide] = 0.f;
		P[P_ChestLean] = 10.f; P[P_ChestTwist] = -16.f; P[P_ChestSide] = 0.f;
		P[P_HeadLean] = 4.f;   P[P_HeadTwist] = -5.f;
		P[P_ArmRP] = 10.f; P[P_ArmRIn] = 12.f; P[P_ArmROut] = 8.f;  P[P_ElbowR] = 52.f;
		P[P_ArmLP] = 16.f; P[P_ArmLIn] = 10.f; P[P_ArmLOut] = 14.f; P[P_ElbowL] = 45.f;
		P[P_BladeX] = 0.8f; P[P_BladeY] = -0.56f; P[P_BladeZ] = 0.2f;
	}

	// ---- the swings. Each is a run of key poses over its length; the body is posed whole in every one (feet planted
	// in the lunge and the pelvis shifting over them, hips leading the chest, the chest the arm, the head staying on
	// the target, the free arm thrown the other way). The last four numbers of a pose are for the air: with nothing to
	// stand on the legs scissor instead and the whole figure tilts into the cut.
	enum ESwingPose
	{
		SP_Guard,
		SP_SideWind, SP_SideMid, SP_SideHit, SP_SideFollow,   // (a) the side slash: a broad sweep from his right across his body
		SP_DiagWind, SP_DiagHit, SP_DiagFollow,               // (b) the diagonal cut: from over the right shoulder down to his left
		SP_LowLeft, SP_FrontRise, SP_HighRight                // (c) the rising cut: from low at his left up across his front
	};

	struct FSwing
	{
		float Seconds;
		float ChainAt;        // from here on a queued next swing takes over (share of the swing)
		int32 Keys;
		float At[9];          // when each pose is reached (share of the swing)
		uint8 Pose[9];
		uint8 Ease[9];        // into pose i from the one before: 0 ease in and out, 1 gathering speed, 2 slowing, 3 even
		int32 Hits;
		float HitAt[3];       // when the blows land
	};

	const FSwing Swings[4] =
	{
		{ 0.46f, 0.80f, 6, { 0.f, 0.24f, 0.36f, 0.445f, 0.63f, 1.f }, { SP_Guard, SP_SideWind, SP_SideMid, SP_SideHit, SP_SideFollow, SP_Guard },
		  { 0, 0, 1, 3, 2, 0 }, 1, { 0.445f } },
		{ 0.46f, 0.80f, 5, { 0.f, 0.26f, 0.445f, 0.63f, 1.f }, { SP_Guard, SP_DiagWind, SP_DiagHit, SP_DiagFollow, SP_Guard },
		  { 0, 0, 1, 2, 0 }, 1, { 0.445f } },
		// (c) the rising cut, the combo's last: one wind-up (coiled low at his left, where the diagonal cut left the
		// blade), one blow rising across his front, the follow-through up at his right, back to the guard. It was
		// up-down-up, three blows in a second (the owner, 2026-11-24: "the third swing has two swings in it"): now one
		// blow, the whole swing's damage, landing as the blade passes his front. The way back from up at his right to
		// the guard is slow and eased (0.3 s), so it reads as lowering the sword and not as a second cut; a click
		// queued meanwhile chains from the top of it, where the side slash's wind-up begins anyway.
		{ 0.72f, 0.62f, 5, { 0.f, 0.26f, 0.42f, 0.58f, 1.f }, { SP_Guard, SP_LowLeft, SP_FrontRise, SP_HighRight, SP_Guard },
		  { 0, 0, 1, 2, 0 }, 1, { 0.42f } },
		// (d) the Builder's hammer at his work (and a played Builder's third blow): the old up-down-up, three blows
		// (VLConstruction's work calls for swing 2; StartSwing gives a Builder this one)
		{ 1.0f, 0.86f, 9, { 0.f, 0.10f, 0.19f, 0.29f, 0.43f, 0.53f, 0.64f, 0.75f, 1.f },
		  { SP_Guard, SP_LowLeft, SP_FrontRise, SP_HighRight, SP_DiagHit, SP_LowLeft, SP_FrontRise, SP_HighRight, SP_Guard },
		  { 0, 0, 1, 2, 1, 2, 1, 2, 0 }, 3, { 0.19f, 0.43f, 0.64f } },
	};

	void SwingPose(int32 K, float* P)
	{
		GuardPose(P);
		auto Body = [P](float Shift, float Drop, float PelvTwist, float PelvLean, float ChestTwist, float ChestLean, float ChestSide, float HeadTwist, float HeadLean)
		{
			P[P_Shift] = Shift; P[P_Drop] = Drop; P[P_PelvTwist] = PelvTwist; P[P_PelvLean] = PelvLean;
			P[P_ChestTwist] = ChestTwist; P[P_ChestLean] = ChestLean; P[P_ChestSide] = ChestSide; P[P_HeadTwist] = HeadTwist; P[P_HeadLean] = HeadLean;
		};
		auto Sword = [P](float Pitch, float In, float Out, float Elbow, float Bx, float By, float Bz)
		{
			P[P_ArmRP] = Pitch; P[P_ArmRIn] = In; P[P_ArmROut] = Out; P[P_ElbowR] = Elbow; P[P_BladeX] = Bx; P[P_BladeY] = By; P[P_BladeZ] = Bz;
		};
		auto Free = [P](float Pitch, float In, float Out, float Elbow)
		{
			P[P_ArmLP] = Pitch; P[P_ArmLIn] = In; P[P_ArmLOut] = Out; P[P_ElbowL] = Elbow;
		};
		auto InAir = [P](float ThighR, float KneeR, float ThighL, float KneeL, float Tilt)
		{
			P[P_AirThighR] = ThighR; P[P_AirKneeR] = KneeR; P[P_AirThighL] = ThighL; P[P_AirKneeL] = KneeL; P[P_Tilt] = Tilt;
		};
		switch (K)
		{
		// (a) wound up to his right: weight back, hips and chest turned right, the sword arm out to the side with the
		// hand by his ear and the blade cocked up and back, the free arm across his front
		case SP_SideWind:
			Body(-5.f, 7.f, 12.f, 2.f, 42.f, 3.f, -3.f, 10.f, 2.f);
			Sword(76.f, -78.f, 0.f, 62.f, -0.55f, 0.8f, 0.22f);
			Free(40.f, 22.f, 16.f, 60.f);
			InAir(45.f, 80.f, -15.f, 45.f, -6.f);
			break;
		case SP_SideMid:        // the hips have turned, the arm comes round level, the blade flat out to his right
			Body(2.f, 9.f, -2.f, 5.f, 14.f, 8.f, 0.f, 2.f, 5.f);
			Sword(76.f, -32.f, 0.f, 40.f, 0.5f, 0.85f, 0.08f);
			Free(10.f, 10.f, 22.f, 70.f);
			InAir(28.f, 55.f, -22.f, 58.f, 2.f);
			break;
		case SP_SideHit:        // the blow: across the front at chest height, weight on the front foot
			Body(7.f, 9.f, -12.f, 7.f, -22.f, 12.f, 2.f, -8.f, 7.f);
			Sword(78.f, 6.f, 0.f, 14.f, 0.95f, -0.3f, 0.f);
			Free(-20.f, 0.f, 26.f, 80.f);
			InAir(10.f, 30.f, -30.f, 70.f, 10.f);
			break;
		case SP_SideFollow:     // carried through to his left, the chest and the head turned after it
			Body(8.f, 9.f, -18.f, 8.f, -52.f, 14.f, 4.f, -24.f, 8.f);
			Sword(72.f, 58.f, 0.f, 42.f, -0.1f, -0.98f, -0.1f);
			Free(-36.f, 0.f, 30.f, 60.f);
			InAir(5.f, 25.f, -26.f, 60.f, 12.f);
			break;
		// (b) the sword up over the right shoulder (not straight overhead), weight back, the free arm forward
		case SP_DiagWind:
			Body(-6.f, 6.f, 10.f, 0.f, 34.f, -2.f, -4.f, 6.f, 0.f);
			Sword(135.f, -30.f, 15.f, 95.f, -0.45f, 0.4f, 0.8f);
			Free(50.f, 10.f, 22.f, 60.f);
			InAir(55.f, 85.f, -20.f, 50.f, -10.f);
			break;
		case SP_DiagHit:        // the blow: down and across, the arm long, the chest over the front leg
			Body(8.f, 10.f, -12.f, 8.f, -26.f, 20.f, 3.f, -8.f, 10.f);
			Sword(55.f, 12.f, 4.f, 12.f, 0.93f, -0.3f, -0.2f);
			Free(-28.f, 0.f, 28.f, 70.f);
			InAir(15.f, 30.f, -35.f, 75.f, 16.f);
			break;
		case SP_DiagFollow:     // the blade past his left knee
			Body(9.f, 10.f, -16.f, 9.f, -46.f, 24.f, 5.f, -14.f, 12.f);
			Sword(22.f, 42.f, 0.f, 25.f, 0.45f, -0.65f, -0.62f);
			Free(-40.f, 0.f, 30.f, 60.f);
			InAir(5.f, 25.f, -30.f, 60.f, 22.f);
			break;
		// (c) low at his left, coiled over the front leg
		case SP_LowLeft:
			Body(5.f, 10.f, -14.f, 8.f, -42.f, 18.f, 4.f, -12.f, 9.f);
			Sword(30.f, 50.f, 0.f, 45.f, 0.2f, -0.7f, -0.68f);
			Free(-30.f, 0.f, 28.f, 60.f);
			InAir(8.f, 30.f, -30.f, 65.f, 14.f);
			break;
		case SP_FrontRise:      // the rising blow, passing his front
			Body(3.f, 9.f, -2.f, 5.f, -6.f, 8.f, 0.f, -2.f, 5.f);
			Sword(75.f, 10.f, 4.f, 15.f, 0.96f, -0.1f, 0.25f);
			Free(5.f, 5.f, 24.f, 60.f);
			InAir(30.f, 55.f, -22.f, 55.f, 3.f);
			break;
		case SP_HighRight:      // up at his right, the chest opened, weight back: the top of the rise and the start of the next cut
			Body(-4.f, 6.f, 10.f, 0.f, 30.f, -3.f, -4.f, 6.f, 0.f);
			Sword(135.f, -30.f, 15.f, 70.f, -0.3f, 0.45f, 0.84f);
			Free(45.f, 10.f, 20.f, 55.f);
			InAir(50.f, 80.f, -15.f, 45.f, -8.f);
			break;
		default:
			break;
		}
	}

	FVector SlerpDir(const FVector& A, const FVector& B, float T)
	{
		const float Cos = FMath::Clamp(FVector::DotProduct(A, B), -1.f, 1.f);
		const float Angle = FMath::Acos(Cos);
		if (Angle < 0.02f || Angle > 3.1f)
		{
			return FMath::Lerp(A, B, T).GetSafeNormal(UE_SMALL_NUMBER, B);
		}
		return (A * FMath::Sin((1.f - T) * Angle) + B * FMath::Sin(T * Angle)) / FMath::Sin(Angle);
	}

	FQuat Rot(float Pitch, float Yaw, float Roll)
	{
		return FRotator(Pitch, Yaw, Roll).Quaternion();
	}

	/** A leg from hip to sole: where the sole should stand (from the hip, figure space) -> hip roll, thigh pitch (foot
	 *  forward +) and knee bend, all degrees. The foot is one piece with the shin, so a tilted shin digs its toe or heel
	 *  in: the sole is lifted by that much and the leg solved once more. */
	void SolveLeg(const FVector& ToSole, float Thigh, float Shin, float& Roll, float& Pitch, float& Knee)
	{
		FVector V = ToSole;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const float H = FMath::Sqrt(V.Y * V.Y + V.Z * V.Z);
			Roll = FMath::RadiansToDegrees(FMath::Atan2(-V.Y, -V.Z));
			const float D = FMath::Clamp(FMath::Sqrt(V.X * V.X + H * H), 10.f, Thigh + Shin - 0.05f);
			const float Inner = FMath::Acos(FMath::Clamp((Thigh * Thigh + Shin * Shin - D * D) / (2.f * Thigh * Shin), -1.f, 1.f));
			Knee = 180.f - FMath::RadiansToDegrees(Inner);
			const float Beta = FMath::Atan2(V.X, H);
			const float Alpha = FMath::Acos(FMath::Clamp((Thigh * Thigh + D * D - Shin * Shin) / (2.f * Thigh * D), -1.f, 1.f));
			Pitch = FMath::RadiansToDegrees(Beta + Alpha);
			if (Pass == 0)
			{
				const float ShinTilt = FMath::DegreesToRadians(Pitch - Knee);        // + : the toe is up and the heel is down
				V.Z += ShinTilt > 0.f ? 7.5f * FMath::Sin(ShinTilt) : 17.5f * FMath::Sin(-ShinTilt);
			}
		}
	}
}

bool AVLKing::IsSwingCommitted() const
{
	return !IsDead() && (bAttackQueued || (AttackTime >= 0.f && HitsLanded < Swings[FMath::Clamp(SwingKind, 0, 3)].Hits));
}

bool AVLKing::GetSwingCooldown(float& OutFill, bool& bOutReady) const
{
	OutFill = 1.f;
	bOutReady = true;
	if (IsDead() || !bArmed || (bTroop && !UVLSwordsmanCombat::CanFight(this)))
	{
		return false;
	}
	if (AttackTime >= 0.f)
	{
		const FSwing& Now = Swings[SwingKind];
		const float T = AttackTime / FMath::Max(Now.Seconds, 0.01f);
		OutFill = FMath::Clamp(T / FMath::Max(Now.ChainAt, 0.01f), 0.f, 1.f);
		bOutReady = T >= Now.ChainAt;
		return true;
	}
	// just after the swing: still shown, full and ready, for a moment (the battle stance's clock: GuardHold)
	return GuardHold > 0.f && GuardSeconds - GuardHold < 0.5f;
}

float AVLKing::SwingShare() const
{
	return SwingTime < 0.f ? -1.f : SwingTime / FMath::Max(Swings[FMath::Clamp(SwingKind, 0, 3)].Seconds, 0.01f);
}

void AVLKing::Animate(float Dt, float AnimDt)
{
	if (!Loaded || !Rig.Body || !Rig.Chest)
	{
		return;
	}
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	const FVector Velocity = GetVelocity();
	const float Speed = Velocity.Size2D();
	const bool bFalling = Move->IsFalling();

	// ---------------------------------------------------------------- the game's side: what happens, on the game's clock
	// (without a scabbard there is nothing to draw: "armed" is only how he carries the sword, and comes and goes quicker)
	const float DrawRate = Loaded->bHasSheath ? 1.f / DrawSeconds : (bArmed ? 1.f / 0.15f : 1.f / 0.4f);
	Draw = FMath::FInterpConstantTo(Draw, bArmed ? 1.f : 0.f, Dt, DrawRate);
	if (bAttackQueued && Draw >= 1.f)
	{
		bAttackQueued = false;
		StartSwing(0);
	}
	// the battle stance: up as a swing starts, held GuardSeconds after the last one, then back to the carry
	if (!bArmed)
	{
		GuardHold = 0.f;
	}
	else if (AttackTime >= 0.f || bAttackQueued)
	{
		GuardHold = GuardSeconds;
	}
	else
	{
		GuardHold = FMath::Max(0.f, GuardHold - Dt);
	}
	const bool bGuard = bArmed && GuardHold > 0.f;
	// drawn, back in the regular stance and left alone: after SheatheAfter seconds the sword goes back in
	if (bArmed && Draw >= 1.f && Guard <= 0.f && AttackTime < 0.f && !bAttackQueued)
	{
		RestingArmed += Dt;
		if (RestingArmed >= SheatheAfter)
		{
			bArmed = false;
		}
	}
	else
	{
		RestingArmed = 0.f;
	}
	if (AttackTime >= 0.f)
	{
		AttackTime += Dt;
		const FSwing& Now = Swings[SwingKind];
		const float T = AttackTime / Now.Seconds;
		while (HitsLanded < Now.Hits && T >= Now.HitAt[HitsLanded])
		{
			++HitsLanded;
			HitDummies(1.f / FMath::Max(Now.Hits, 1));     // every blow of a swing can land (its share of the swing's damage)
		}
		if (bComboQueued && T >= Now.ChainAt)
		{
			StartSwing(SwingKind >= 2 ? 0 : SwingKind + 1);
		}
		else if (T >= 1.f)
		{
			AttackTime = -1.f;
		}
	}
	// leaving the ground and coming back to it
	if (bFalling)
	{
		LastFallSpeed = FMath::Max(0.f, -Velocity.Z);
		if (!bWasFalling && Velocity.Z > 0.f)
		{
			bLeadLeft = FMath::Sin(Phase) > 0.f;        // the knee that was coming forward leads
		}
	}
	else if (bWasFalling)
	{
		CrouchVel += FMath::Min(LandImpulse * LastFallSpeed, 34.f);     // the landing: the knees take it
		if (bFootDust && Dust && LastFallSpeed > 320.f)
		{
			const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			Dust->Emit(Feet, -GetActorForwardVector(), 2 * Dust->PuffsPerStep + 1, 1.6f);     // and the ground gives up a puff
		}
		if (bFootsteps && LastFallSpeed > 150.f)
		{
			PlayFootstep(GetFeet(), 1.f);       // both feet, as one firm step
		}
		LastFallSpeed = 0.f;
	}
	bWasFalling = bFalling;

	// ---------------------------------------------------------------- what is shown, on the pose's clock
	const float WantGait = bFalling ? FMath::Min(Gait, 1.f) : (Speed < 12.f ? 0.f : FMath::GetMappedRangeValueClamped(FVector2D(WalkSpeed, RunSpeed), FVector2D(1.f, 2.f), Speed) * FMath::Clamp(Speed / (WalkSpeed * 0.8f), 0.f, 1.f));
	Gait = FMath::FInterpTo(Gait, WantGait, AnimDt, 9.f);
	const float Stride = FMath::Max(40.f, Loaded->StrideLength) * StrideScale * (1.f + 0.35f * FMath::Clamp(Gait - 1.f, 0.f, 1.f));
	Phase = FMath::Fmod(Phase + (Speed / Stride) * AnimDt * 2.f * PI, 2.f * PI);
	if (!FMath::IsFinite(Phase))
	{
		// (one frame of a NaN velocity, which the movement component logs and clears, left the stride's clock NaN for
		// good: every later pose of the unit built NaN rotations, and a Development build dumped a call stack for each,
		// nine a frame, 60-80 ms of the game thread at the overview)
		Phase = 0.f;
	}
	IdleTime += AnimDt;
	Air = FMath::FInterpConstantTo(Air, bFalling ? 1.f : 0.f, AnimDt, bFalling ? 9.f : 14.f);
	Rise = FMath::FInterpTo(Rise, FMath::Clamp(Velocity.Z / FMath::Max(Move->JumpZVelocity, 1.f), -1.f, 1.f), AnimDt, 14.f);
	if (FMath::Abs(Crouch) > 1e-4f || FMath::Abs(CrouchVel) > 1e-4f)
	{
		// the landing spring: sinks at once, comes back up with a little weight
		float Left = AnimDt;
		while (Left > 0.f)
		{
			const float H = FMath::Min(Left, 1.f / 90.f);
			Left -= H;
			CrouchVel += (-LandSpring * LandSpring * Crouch - 2.f * LandDamping * LandSpring * CrouchVel) * H;
			Crouch += CrouchVel * H;
		}
		if (Crouch > 1.f)
		{
			Crouch = 1.f;
			CrouchVel = FMath::Min(CrouchVel, 0.f);
		}
		Crouch = FMath::Max(Crouch, -0.08f);
	}
	else
	{
		Crouch = 0.f;
		CrouchVel = 0.f;
	}
	DrawVis = FMath::FInterpConstantTo(DrawVis, bArmed ? 1.f : 0.f, AnimDt, DrawRate);
	Guard = FMath::FInterpConstantTo(Guard, bGuard ? 1.f : 0.f, AnimDt, bGuard ? 1.f / 0.14f : 1.f / 0.4f);
	if (SwingTime >= 0.f)
	{
		SwingTime += AnimDt;
		if (SwingTime >= Swings[SwingKind].Seconds)
		{
			SwingTime = -1.f;
		}
	}

	// ---------------------------------------------------------------- the pose
	// Built now for a unit whose pose the game needs this frame (the player's, the King, an archer with a shot on the
	// way) and whenever the old path or "every unit, every frame" is asked for. Otherwise it is left to the late pass
	// (RigLate), which knows where the camera is: a unit out of view is not posed at all, a far one less often. The
	// clocks above have moved on either way, so the pose is right the moment it is built.
	RigPoseDt += AnimDt;
	RigSincePose += Dt;
	if (bRigLegacy || bRigDemand || bFootDust || bFootsteps || !bTroop || IsPlayerControlled() || !VLRigLodOn())
	{
		PoseNow(true);
	}
}

void AVLKing::PoseFigure(float AnimDt)
{
	const FVector Velocity = GetVelocity();
	const float Speed = Velocity.Size2D();
	const bool bFalling = GetCharacterMovement()->IsFalling();

	const float W = FMath::Clamp(Gait, 0.f, 1.f);
	const float R = FMath::Clamp(Gait - 1.f, 0.f, 1.f);
	const float Idle = 1.f - W;
	const float Sw = FMath::Sin(Phase), Cw = FMath::Cos(Phase);
	const float Breath = FMath::Sin(IdleTime * 1.9f);
	const float G = Smooth(Guard) * Smooth(DrawVis);
	const float CarryW = Smooth((DrawVis - 0.6f) / 0.4f);
	const float Up = FMath::Max(Rise, 0.f), Down = FMath::Max(-Rise, 0.f);

	// ---- walking and running. The feet are placed (forward and back along the ground, lifted on the way forward)
	// and the legs solved to reach them; the pelvis rides lowest when the feet are furthest apart.
	float P[P_Count] = {};
	// (a longer stride, StrideScale: the feet reach further, so the pelvis drops further for the legs to reach them;
	// the reach stays Stride / 2 pi, which keeps a planted foot still on the ground)
	P[P_Drop] = W * ((0.5f + 1.5f * R) + (3.4f + 1.6f * R) * StrideScale * StrideScale * StrideScale * Sw * Sw);     // (~ what a 67 cm leg needs at that reach)
	const float LiftCos = FMath::Cos(Phase + 0.3f);
	{
		const float Reach = W * (23.f + 7.f * R) * StrideScale, Lift = W * (6.f + 10.f * R) * FMath::Sqrt(StrideScale);
		P[P_FootLX] = Reach * Sw;
		P[P_FootLZ] = (Lift > 0.f && LiftCos > 0.f) ? Lift * FMath::Pow(LiftCos, 1.2f) : 0.f;
		P[P_FootRX] = -Reach * Sw;
		P[P_FootRZ] = (Lift > 0.f && LiftCos < 0.f) ? Lift * FMath::Pow(-LiftCos, 1.2f) : 0.f;
	}
	P[P_PelvLean] = W * (2.f + 4.f * R);
	P[P_PelvTwist] = Sw * (5.f + 3.f * R) * W;                 // the hip goes forward with its leg ..
	P[P_ChestLean] = W * FMath::Lerp(5.f, RunLean, R) + Breath * 0.8f * Idle;
	P[P_ChestTwist] = -Sw * (6.f + 6.f * R) * W;               // .. and the shoulders against it
	P[P_ChestSide] = Cw * 2.f * W;
	P[P_HeadLean] = P[P_ChestLean] * 0.35f + Breath * 0.5f * Idle;
	P[P_HeadTwist] = FMath::Sin(IdleTime * 0.45f) * 5.f * Idle;
	{
		// the arms swing against the legs; at a run the elbows fold and the fists pump before the chest
		const float Swing = W * (22.f + 14.f * R), Back = W * R * 14.f, Pump = W * (6.f + 10.f * R);
		const float Fold = W * FMath::Lerp(28.f, RunElbow, R);
		P[P_ArmLP] = -Sw * Swing - Back;
		P[P_ArmRP] = Sw * Swing - Back;
		P[P_ArmLOut] = P[P_ArmROut] = 2.f + Breath * 1.2f * Idle + 5.f * W * R;
		P[P_ArmLIn] = P[P_ArmRIn] = 8.f * W * R;
		P[P_ElbowL] = Idle * 16.f + Fold - Pump * Sw;
		P[P_ElbowR] = Idle * 22.f + Fold + Pump * Sw;
		// sword out: carried low at his side, the arm nearly straight, swinging a little with the stride
		P[P_ArmRP] = FMath::Lerp(P[P_ArmRP], -8.f + Sw * Swing * 0.6f - W * R * 10.f, CarryW);
		P[P_ElbowR] = FMath::Lerp(P[P_ElbowR], 10.f + W * (8.f + 40.f * R), CarryW);
		P[P_ArmROut] = FMath::Lerp(P[P_ArmROut], 4.f, CarryW);
		P[P_ArmRIn] = FMath::Lerp(P[P_ArmRIn], 0.f, CarryW);
	}
	P[P_BladeX] = 1.f; P[P_BladeY] = 0.22f; P[P_BladeZ] = -0.42f + 0.27f * W * R;       // the carry: tip forward and down

	// ---- in the air: rising with the leading knee up, opening out over the top, reaching down for the ground
	{
		const float LeadThigh = Rise > 0.f ? FMath::Lerp(40.f, 50.f, Up) : FMath::Lerp(40.f, 18.f, Down);
		const float LeadKnee = Rise > 0.f ? FMath::Lerp(65.f, 75.f, Up) : FMath::Lerp(65.f, 22.f, Down);
		const float TrailThigh = Rise > 0.f ? FMath::Lerp(5.f, -12.f, Up) : FMath::Lerp(5.f, -8.f, Down);
		const float TrailKnee = Rise > 0.f ? FMath::Lerp(55.f, 30.f, Up) : FMath::Lerp(55.f, 28.f, Down);
		P[P_AirThighL] = bLeadLeft ? LeadThigh : TrailThigh;
		P[P_AirKneeL] = bLeadLeft ? LeadKnee : TrailKnee;
		P[P_AirThighR] = bLeadLeft ? TrailThigh : LeadThigh;
		P[P_AirKneeR] = bLeadLeft ? TrailKnee : LeadKnee;
		const float ArmP = Rise > 0.f ? FMath::Lerp(10.f, 32.f, Up) : FMath::Lerp(10.f, -6.f, Down);
		const float ArmOut = Rise > 0.f ? FMath::Lerp(30.f, 18.f, Up) : FMath::Lerp(30.f, 42.f, Down);
		const float Elbow = Rise > 0.f ? FMath::Lerp(45.f, 55.f, Up) : FMath::Lerp(45.f, 35.f, Down);
		const float ArmedAir = Air * (1.f - 0.6f * CarryW);            // the sword arm joins in less
		P[P_ArmLP] = FMath::Lerp(P[P_ArmLP], ArmP + 6.f, Air);
		P[P_ArmLOut] = FMath::Lerp(P[P_ArmLOut], ArmOut, Air);
		P[P_ElbowL] = FMath::Lerp(P[P_ElbowL], Elbow, Air);
		P[P_ArmRP] = FMath::Lerp(P[P_ArmRP], ArmP - 6.f, ArmedAir);
		P[P_ArmROut] = FMath::Lerp(P[P_ArmROut], ArmOut, ArmedAir);
		P[P_ElbowR] = FMath::Lerp(P[P_ElbowR], Elbow, ArmedAir);
		P[P_ChestLean] = FMath::Lerp(P[P_ChestLean], Rise > 0.f ? FMath::Lerp(4.f, -2.f, Up) : FMath::Lerp(4.f, 9.f, Down), Air);
		P[P_ChestTwist] *= 1.f - Air;
		P[P_PelvTwist] *= 1.f - Air;
		P[P_HeadLean] = FMath::Lerp(P[P_HeadLean], 10.f * Down, Air);
	}

	// ---- the battle stance: held fully while standing, the feet less so while he walks
	const float StanceFeet = 1.f - 0.6f * W;
	if (G > 0.f)
	{
		float S[P_Count];
		FMemory::Memcpy(S, P, sizeof(P));
		GuardPose(S);
		for (int32 C = 0; C < P_Count; ++C)
		{
			P[C] = FMath::Lerp(P[C], S[C], IsLower(C) ? G * StanceFeet : G);
		}
	}
	// ---- the swing
	float SwingW = 0.f;
	if (SwingTime >= 0.f)
	{
		const FSwing& Now = Swings[SwingKind];
		const float T = FMath::Clamp(SwingTime / Now.Seconds, 0.f, 1.f);
		int32 K = 0;
		while (K < Now.Keys - 2 && T >= Now.At[K + 1])
		{
			++K;
		}
		float A = FMath::Clamp((T - Now.At[K]) / (Now.At[K + 1] - Now.At[K]), 0.f, 1.f);
		const uint8 Ease = Now.Ease[K + 1];
		A = Ease == 1 ? FMath::Pow(A, 1.8f)                    // a strike gathers speed into the blow ..
			: Ease == 2 ? 1.f - FMath::Pow(1.f - A, 1.8f)      // .. which carries on and slows ..
			: Ease == 3 ? A
			: Smooth(A);                                       // .. the wind-up and the recovery ease in and out
		float From[P_Count], To[P_Count];
		FMemory::Memcpy(From, P, sizeof(P));
		FMemory::Memcpy(To, P, sizeof(P));
		SwingPose(Now.Pose[K], From);
		SwingPose(Now.Pose[K + 1], To);
		for (int32 C = 0; C < P_Count; ++C)
		{
			SwingShown[C] = FMath::Lerp(From[C], To[C], A);
		}
		const FVector Blade = SlerpDir(FVector(From[P_BladeX], From[P_BladeY], From[P_BladeZ]).GetSafeNormal(), FVector(To[P_BladeX], To[P_BladeY], To[P_BladeZ]).GetSafeNormal(), A);
		SwingShown[P_BladeX] = Blade.X; SwingShown[P_BladeY] = Blade.Y; SwingShown[P_BladeZ] = Blade.Z;
		const float In = Smooth(SwingTime / 0.07f);
		if (bSwingCarry)
		{
			// following on from the swing before: out of where that one had got to
			for (int32 C = 0; C < P_Count; ++C)
			{
				SwingShown[C] = FMath::Lerp(SwingCarry[C], SwingShown[C], In);
			}
			SwingW = 1.f;
		}
		else
		{
			SwingW = In;
		}
		for (int32 C = 0; C < P_Count; ++C)
		{
			P[C] = FMath::Lerp(P[C], SwingShown[C], IsLower(C) ? SwingW * StanceFeet : SwingW);
		}
	}
	// ---- the landing: knees, a bow of the chest, the arms down and out
	{
		const float C = Crouch, Free = 1.f - 0.7f * FMath::Max(G, SwingW);
		P[P_Drop] += LandDepth * C;
		P[P_PelvLean] += 6.f * C;
		P[P_ChestLean] += 15.f * C;
		P[P_HeadLean] += 3.f * C;
		P[P_ArmLP] -= 12.f * C * Free;  P[P_ArmLOut] += 10.f * C * Free;  P[P_ElbowL] += 22.f * C * Free;
		P[P_ArmRP] -= 12.f * C * Free;  P[P_ArmROut] += 10.f * C * Free;  P[P_ElbowR] += 22.f * C * Free;
	}
	// ---- drawing and sheathing: the chest turns the sword shoulder towards the hip
	const float DrawTravel = Smooth((DrawVis - 0.42f) / 0.48f);
	const float ReachW = (Loaded->bHasSheath && SwordJoint) ? FMath::Min(Smooth((DrawVis - 0.05f) / 0.33f), 1.f - Smooth((DrawVis - 0.82f) / 0.18f)) : 0.f;
	P[P_ChestTwist] -= 24.f * ReachW * (1.f - DrawTravel);
	P[P_ChestLean] += 5.f * ReachW * (1.f - DrawTravel);

	// ---------------------------------------------------------------- pose the figure
	const float Tilt = P[P_Tilt] * Air;
	const FQuat TiltQ = Rot(-Tilt, 0.f, 0.f);
	const FVector HipMid(0.f, 0.f, Rig.HipHeight);
	const float DropNow = P[P_Drop] * (1.f - Air), ShiftNow = P[P_Shift] * (1.f - Air);
	FVector NetShift = FVector::ZeroVector;
	FQuat NetTurn = FQuat::Identity;
	if (IsNetCopy())
	{
		NetEase(AnimDt, NetShift, NetTurn);
	}
	RigSetFigure(NetTurn.RotateVector(FigureRest + FVector(ShiftNow, 0.f, -DropNow) + HipMid - TiltQ.RotateVector(HipMid)) + NetShift, NetTurn * TiltQ);
	const FQuat PelvisQ = Rot(-P[P_PelvLean], P[P_PelvTwist], P[P_PelvSide]);
	const FQuat ChestQ = Rot(-P[P_ChestLean], P[P_ChestTwist], P[P_ChestSide]);
	const FQuat HeadQ = Rot(-P[P_HeadLean], P[P_HeadTwist], 0.f);
	RigSetRelRot(Rig.iBody, PelvisQ);
	RigSetRelRot(Rig.iChest, PelvisQ.Inverse() * ChestQ);
	if (Rig.Head)
	{
		RigSetRelRot(Rig.iHead, ChestQ.Inverse() * HeadQ);
	}
	if (Rig.ArmL && Rig.ForeL)
	{
		RigSetRelRot(Rig.iArmL, Rot(P[P_ArmLP], P[P_ArmLIn], P[P_ArmLOut]));
		RigSetRelRot(Rig.iForeL, Rot(P[P_ElbowL] - Loaded->ElbowRestL, 0.f, 0.f));
	}
	if (Rig.ArmR && Rig.ForeR)
	{
		RigSetRelRot(Rig.iArmR, Rot(P[P_ArmRP], -P[P_ArmRIn], -P[P_ArmROut]));
		RigSetRelRot(Rig.iForeR, Rot(P[P_ElbowR] - Loaded->ElbowRestR, 0.f, 0.f));
	}
	// legs: solved to their footholds on the ground, taken over by the airborne angles as he leaves it
	KneeBack = FVector(1000.f, 0.f, 0.f);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 Leg = Side == 0 ? Rig.iLegL : Rig.iLegR;
		const int32 Shin = Side == 0 ? Rig.iShinL : Rig.iShinR;
		if (Leg < 0 || Shin < 0)
		{
			continue;
		}
		const FVector& Hip = Side == 0 ? Rig.HipL : Rig.HipR;
		const float* F = &P[Side == 0 ? P_FootLX : P_FootRX];
		float Roll, Pitch, Knee;
		SolveLeg(FVector(F[0] - ShiftNow, F[1], F[2] + DropNow - Hip.Z), Rig.Thigh, Rig.Shin, Roll, Pitch, Knee);
		Pitch = FMath::Lerp(Pitch, P[Side == 0 ? P_AirThighL : P_AirThighR], Air);
		Knee = FMath::Lerp(Knee, P[Side == 0 ? P_AirKneeL : P_AirKneeR], Air);
		Roll = FMath::Lerp(Roll, Side == 0 ? 4.f : -4.f, Air);
		const FQuat ThighQ = Rot(0.f, 0.f, Roll) * Rot(Pitch, 0.f, 0.f);
		RigSetRelRot(Leg, ThighQ);
		RigSetRelRot(Shin, Rot(-Knee, 0.f, 0.f));
		const FVector KneeAt = Hip + ThighQ.RotateVector(FVector(0.f, 0.f, -Rig.Thigh));
		const FVector Heel = KneeAt + (ThighQ * Rot(-Knee, 0.f, 0.f)).RotateVector(FVector(-9.f, 0.f, -Rig.Shin));
		KneeBack.X = FMath::Min3(KneeBack.X, KneeAt.X - 8.f, Heel.X);
	}
	KneeBack.X += ShiftNow;
	// footfalls: a step sound (louder and snappier at a run), and dust where a running foot comes down; dust under both
	// feet while he brakes hard out of a run. A foot is in the air for the half of the gait's cycle in which it is
	// lifted (the cosine below is the one that lifts it, above), and comes down as that half ends: read from the
	// cycle and not from the height of the sole, so that it holds at any speed and frame rate (a slow walk hardly
	// lifts the feet). Two steps a cycle: one every Stride / (2 Speed) seconds.
	if (((bFootDust && Dust) || bFootsteps) && AnimDt > 0.f)
	{
		const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		const FVector Back = Speed > 1.f ? -FVector(Velocity.X, Velocity.Y, 0.f).GetSafeNormal() : -GetActorForwardVector();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const bool bDown = Side == 0 ? LiftCos <= 0.f : LiftCos >= 0.f;
			if (bDown && !bFootDown[Side] && !bFalling && Speed > 60.f)
			{
				const FVector& Hip = Side == 0 ? Rig.HipL : Rig.HipR;
				const FVector Foot = Feet + GetActorQuat().RotateVector(FVector(P[Side == 0 ? P_FootLX : P_FootRX] - 6.f, Hip.Y, 0.f));
				if (bFootDust && Dust && R > 0.5f)
				{
					Dust->Emit(Foot, Back, Dust->PuffsPerStep);
				}
				if (bFootsteps)
				{
					PlayFootstep(Foot, R);
				}
			}
			bFootDown[Side] = bDown;
		}
		SkidTimer -= AnimDt;
		if (!bFalling && LastSpeed > WalkSpeed && (LastSpeed - Speed) / AnimDt > 1500.f * (RunSpeed / 760.f) && SkidTimer <= 0.f)
		{
			SkidTimer = 0.07f;
			if (Dust)
			{
				Dust->Emit(Feet - Back * 14.f, -Back, 2, 1.2f);        // thrown ahead of him, the way he was going
			}
		}
	}
	LastSpeed = Speed;
	if (Dust)
	{
		Dust->Advance(AnimDt);
	}
	UpdateSword(P, AnimDt);
	UpdateCape(bRigCapeHeld ? 0.f : AnimDt);        // (far off, RigLate: the cloth holds its shape)
}

void AVLKing::UpdateSword(const float* Pose, float AnimDt)
{
	if (!SwordJoint || !Rig.HandR || !Rig.ForeR || !Rig.ArmR || !Loaded)
	{
		return;
	}
	// The wrist. The sword is one with the fist, so the blade is aimed by the hand: turned about the forearm as far as
	// it takes (nothing shows of that), then bent sideways towards the wanted line, as far as a wrist bends.
	{
		const FVector Want = RigWorldRot(Rig.iForeR).UnrotateVector(RigWorldRot(Rig.iChest).RotateVector(FVector(Pose[P_BladeX], Pose[P_BladeY], Pose[P_BladeZ]).GetSafeNormal()));
		const FVector A = Rig.ForeAxis;
		const FVector B0 = (Rig.Blade - A * FVector::DotProduct(Rig.Blade, A)).GetSafeNormal();
		FVector B1 = Want - A * FVector::DotProduct(Want, A);
		B1 = B1.SizeSquared() < 1e-4f ? B0 : B1.GetSafeNormal();
		const float Turn = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(B0, B1), A), FVector::DotProduct(B0, B1));
		FQuat TwistQ(A, Turn);
		if (FVector::DotProduct(TwistQ.RotateVector(B0), B1) < FVector::DotProduct(FQuat(A, -Turn).RotateVector(B0), B1))
		{
			TwistQ = FQuat(A, -Turn);
		}
		const float Bend = FMath::Clamp(FMath::Asin(FMath::Clamp(FVector::DotProduct(Want, A), -1.f, 1.f)), FMath::DegreesToRadians(-25.f), FMath::DegreesToRadians(50.f));
		const FQuat BendQ = FQuat::FindBetweenNormals(B1, (B1 * FMath::Cos(Bend) + A * FMath::Sin(Bend)).GetSafeNormal());
		const FQuat WantQ = BendQ * TwistQ;
		WristQ = bRigResume ? WantQ : FQuat::Slerp(WristQ, WantQ, 1.f - FMath::Exp(-AnimDt * 28.f)).GetNormalized();     // (posed again after a gap: where it should be)
		RigSetRelRot(Rig.iHandR, WristQ);
	}
	if (!Loaded->bHasSheath)
	{
		const FTransform Hand = RigWorld(Rig.iHandR);
		RigSetWorldLocRot(Rig.iSword, Hand.TransformPosition(Rig.GripOff), Hand.GetRotation());
		return;
	}
	const FTransform Hip = RigWorld(Rig.iBody);
	const FVector SheathPos = Hip.TransformPosition(Loaded->SwordSheathPos - RigRelLoc(Rig.iBody));
	const FVector4 Q = Loaded->SwordSheathQuat;
	const FQuat Delta(Q.X, Q.Y, Q.Z, Q.W);
	const FQuat SheathRot = Hip.GetRotation() * Delta;
	if (DrawVis <= 0.f)
	{
		RigSetWorldLocRot(Rig.iSword, SheathPos, SheathRot);
		return;
	}
	// Drawing (and, backwards, sheathing): the hand goes to the hilt in the scabbard, closes on it, and from then on
	// the sword is in the fist: it comes straight out along the scabbard, then round in front of him to the carry.
	const float Travel = Smooth((DrawVis - 0.42f) / 0.48f);
	const float ReachW = FMath::Min(Smooth((DrawVis - 0.05f) / 0.33f), 1.f - Smooth((DrawVis - 0.82f) / 0.18f));
	if (ReachW > 0.f)
	{
		const FTransform CarryHand = RigWorld(Rig.iHandR);
		const FQuat CarryRot = CarryHand.GetRotation();
		const FVector CarryPos = CarryHand.TransformPosition(Rig.GripOff);
		const FVector Along = Delta.RotateVector(Rig.Blade);                               // down the scabbard, body space
		FVector GripPos = FMath::Lerp(SheathPos, CarryPos, Travel);
		GripPos += Hip.GetRotation().RotateVector(-Along * 34.f + FVector(46.f, 0.f, 10.f)) * FMath::Sin(Travel * PI);
		const FQuat GripRot = FQuat::Slerp(SheathRot, CarryRot, Travel);
		const FQuat HandRot = FQuat::Slerp(CarryRot, GripRot, ReachW);
		// the arm: shoulder and elbow solved so the wrist is where that hold puts it (chest space)
		const FTransform Chest = RigWorld(Rig.iChest);
		const FVector Target = Chest.InverseTransformPosition(GripPos - GripRot.RotateVector(Rig.GripOff)) - Rig.ShoulderR;
		const float Lu = Rig.UpperR.Size(), Lf = Rig.ForeVecR.Size();
		const float D = FMath::Clamp(Target.Size(), FMath::Abs(Lu - Lf) + 2.f, Lu + Lf - 0.3f);
		const float Bent = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((D * D - Lu * Lu - Lf * Lf) / (2.f * Lu * Lf), -1.f, 1.f)));
		const float Bent0 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Rig.UpperR.GetSafeNormal(), Rig.ForeVecR.GetSafeNormal()), -1.f, 1.f)));
		const float Elbow = Bent - Bent0;                                                  // on top of the bend it is modelled with
		const FVector Reach = Rig.UpperR + Rot(Elbow, 0.f, 0.f).RotateVector(Rig.ForeVecR);
		const FVector Dir = Target.GetSafeNormal();
		FQuat ShoulderQ = FQuat::FindBetweenNormals(Reach.GetSafeNormal(), Dir);
		{
			// the elbow hangs down and out, a little behind
			const FVector Pole(-0.3f, 0.6f, -0.74f);
			const FVector E = ShoulderQ.RotateVector(Rig.UpperR);
			const FVector E1 = (E - Dir * FVector::DotProduct(E, Dir)).GetSafeNormal();
			const FVector P1 = (Pole - Dir * FVector::DotProduct(Pole, Dir)).GetSafeNormal();
			if (!E1.IsNearlyZero() && !P1.IsNearlyZero())
			{
				ShoulderQ = FQuat::FindBetweenNormals(E1, P1) * ShoulderQ;
			}
		}
		const FQuat ShoulderNow = RigRelRot(Rig.iArmR);
		RigSetRelRot(Rig.iArmR, FQuat::Slerp(ShoulderNow, ShoulderQ, ReachW));
		RigSetRelRot(Rig.iForeR, Rot(FMath::Lerp(Pose[P_ElbowR] - Loaded->ElbowRestR, Elbow, ReachW), 0.f, 0.f));
		RigSetWorldRot(Rig.iHandR, HandRot);
	}
	if (Travel <= 0.f)
	{
		RigSetWorldLocRot(Rig.iSword, SheathPos, SheathRot);
		return;
	}
	const FTransform HandNow = RigWorld(Rig.iHandR);
	const FVector InHand = HandNow.TransformPosition(Rig.GripOff);
	const float Taken = Smooth(Travel / 0.12f);         // the moment the hand closes: the last of any gap is taken up
	RigSetWorldLocRot(Rig.iSword, FMath::Lerp(SheathPos, InHand, Taken), FQuat::Slerp(SheathRot, HandNow.GetRotation(), Taken));
}

void AVLKing::UpdateCape(float AnimDt)
{
	if (CapeCols <= 0 || CapeRows <= 0)
	{
		return;
	}
	const FQuat ActorQ = GetActorQuat();
	const FVector Origin = GetActorLocation();
	const FVector Fwd = ActorQ.GetForwardVector(), Right = ActorQ.GetRightVector();
	const float Ground = Origin.Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float ChestYaw = FRotator::NormalizeAxis((ActorQ.Inverse() * RigWorldRot(Rig.iChest)).Rotator().Yaw);
	const FVector ChestFwd = (ActorQ * FRotator(0.f, ChestYaw, 0.f).Quaternion()).GetForwardVector();
	const float CapeShift = FigureLocal.GetLocation().X - FigureRest.X;
	const bool bStep = AnimDt > 1e-5f && bCapeStarted;
	if (bRigResume)
	{
		// posed again after a gap (it was out of view): the cloth hangs as it did, at rest
		for (int32 C = 0; C < CapeCols; ++C)
		{
			for (int32 Row = 0; Row < CapeRows; ++Row)
			{
				FCapePanel& N = Cape[C][Row];
				N.Vel = N.Acc = FVector::ZeroVector;
				N.PitchVel = N.RollVel = 0.f;
			}
		}
	}
	if (bStep)
	{
		CapeTime += AnimDt;
		// what the cape may not swing into: the back of the hips for the upper rows; for the lower ones the back of
		// the legs too (a heel kicked up pushes it out at once; it comes back in more slowly)
		CapeBackUpper = -17.f;                                   // (both measured from the pelvis)
		const float Lower = FMath::Min(-14.f, KneeBack.X - CapeShift - 5.f);
		CapeBackLower = Lower < CapeBackLower ? Lower : FMath::Min(Lower, CapeBackLower + 90.f * AnimDt);
	}
	const float SpeedShare = FMath::Clamp(GetVelocity().Size() / FMath::Max(RunSpeed, 1.f), 0.f, 1.2f);
	const float InvDt = bStep ? (1.f / AnimDt) : 0.f;
	const float VelAlpha = bStep ? (1.f - FMath::Exp(-AnimDt * 18.f)) : 0.f;
	const float AccAlpha = bStep ? (1.f - FMath::Exp(-AnimDt * 10.f)) : 0.f;
	for (int32 C = 0; C < CapeCols; ++C)
	{
		float YawAbove = ChestYaw;
		for (int32 Row = 0; Row < CapeRows; ++Row)
		{
			FCapePanel& N = Cape[C][Row];
			if (!N.Joint || N.Node < 0)
			{
				break;
			}
			const FVector Hinge = RigWorldLoc(N.Node);       // the panel above has been turned already
			if (bStep)
			{
				const float Deep = float(Row + 1) / float(CapeRows);
				const FVector V = (Hinge - N.Prev) * InvDt;
				const FVector Was = N.Vel;
				N.Vel = FMath::Lerp(N.Vel, V, VelAlpha);
				N.Acc = FMath::Lerp(N.Acc, (N.Vel - Was) * InvDt, AccAlpha);
				const float Vf = FVector::DotProduct(N.Vel, Fwd), Vr = FVector::DotProduct(N.Vel, Right), Vz = N.Vel.Z;
				const float Af = FVector::DotProduct(N.Acc, Fwd), Ar = FVector::DotProduct(N.Acc, Right);
				// where it wants to hang: streamed back by his speed, thrown by his acceleration, lifted by a fall,
				// with a ripple that runs down and across it, and drawn towards its neighbours (it is one cloth)
				float WantPitch = CapeTrail * Vf * (0.55f + 0.45f * Deep) + CapeInertia * FMath::Clamp(Af, -3000.f, 3000.f) * Deep
					+ (Vz < 0.f ? -CapeFall * Vz : -0.012f * Vz) * Deep
					+ CapeFlutter * SpeedShare * FMath::Sin(CapeTime * 9.f - Row * 1.1f + C * 0.9f) * (0.4f + 0.6f * Deep)
					+ 1.2f * FMath::Sin(CapeTime * 1.3f + C * 0.7f - Row * 0.5f) * Deep;
				float WantRoll = (0.035f * Vr + 0.004f * FMath::Clamp(Ar, -3000.f, 3000.f)) * Deep
					+ 0.4f * CapeFlutter * SpeedShare * FMath::Sin(CapeTime * 7.f - Row * 0.9f + C * 1.7f) * Deep;
				WantPitch = 60.f * FMath::Tanh(WantPitch / 60.f);
				WantRoll = FMath::Clamp(WantRoll, -25.f, 25.f);
				const float Near = 0.5f * ((C > 0 ? Cape[C - 1][Row].Pitch : N.Pitch) + (C + 1 < CapeCols ? Cape[C + 1][Row].Pitch : N.Pitch));
				WantPitch += 0.3f * (Near - N.Pitch);
				const float Stiff = FMath::Lerp(CapeStiffTop, CapeStiffHem, Deep);
				float Left = AnimDt;
				while (Left > 0.f)
				{
					const float H = FMath::Min(Left, 1.f / 90.f);
					Left -= H;
					N.PitchVel += (Stiff * Stiff * (WantPitch - N.Pitch) - 2.f * CapeDamping * Stiff * N.PitchVel) * H;
					N.Pitch += N.PitchVel * H;
					N.RollVel += (Stiff * Stiff * (WantRoll - N.Roll) - 2.f * CapeDamping * Stiff * N.RollVel) * H;
					N.Roll += N.RollVel * H;
				}
				N.Yaw += FRotator::NormalizeAxis(YawAbove - N.Yaw) * (1.f - FMath::Exp(-AnimDt * FMath::Lerp(CapeYawLag * 1.6f, CapeYawLag, Deep)));
			}
			else if (!bCapeStarted)
			{
				N.Yaw = YawAbove;
			}
			// kept out of his body and off the ground: the foot of the panel may not pass in front of his back and legs,
			// nor sink into the floor (it lies back along it instead)
			{
				// (measured the way the chest faces: when he twists, the cape's edges come round with his shoulders)
				const float Hx = FVector::DotProduct(Hinge - Origin, ChestFwd) - CapeShift;
				const float Hz = Hinge.Z - Ground - 3.f;
				const float Back = Row * 2 >= CapeRows ? CapeBackLower : CapeBackUpper;
				float Least = FMath::Min(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((Hx - Back) / N.Length, -1.f, 1.f))) - N.Slope, 50.f);   // (a heel kicked high lifts it no further than this)
				if (Hz < N.Length)
				{
					Least = FMath::Max(Least, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Hz / N.Length, 0.f, 1.f))) - N.Slope);
				}
				Least = FMath::Min(Least, 85.f);
				if (N.Pitch < Least)
				{
					N.Pitch = Least;
					N.PitchVel = FMath::Max(N.PitchVel, 0.f);
				}
				N.Pitch = FMath::Min(N.Pitch, 88.f);
			}
			RigSetWorldRot(N.Node, ActorQ * Rot(0.f, N.Yaw, 0.f) * Rot(0.f, 0.f, N.Roll) * Rot(-N.Pitch, 0.f, 0.f));
			N.Prev = Hinge;
			YawAbove = N.Yaw;
		}
	}
	bCapeStarted = true;
}

namespace
{
	TAutoConsoleVariable<int32> CVarStepLog(TEXT("vl.StepLog"), 0, TEXT("1: log every footstep (surface, material, clip, volume) and every shuffle step of marching troops"));

	const TCHAR* StepSurfaceName(EVLStepSurface S)
	{
		static const TCHAR* Names[] = { TEXT("Dirt"), TEXT("Cement"), TEXT("Wood"), TEXT("Carpet") };
		return Names[FMath::Clamp(int32(S), 0, 3)];
	}
}

USoundBase* FVLStepSet::Pick(EVLStepSurface Surface, int32* OutIndex)
{
	if (!bLoaded)
	{
		bLoaded = true;
		for (int32 i = 1; i <= 12; ++i)
		{
			const FString Name = FString::Printf(TEXT("S_Step_%s_%d"), StepSurfaceName(Surface), i);
			if (USoundBase* S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Sounds.Add(S);
			}
		}
		if (Sounds.Num() == 0)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("no step sounds for %s (Tools/ue/import_audio.py)"), StepSurfaceName(Surface));
		}
	}
	if (Sounds.Num() == 0)
	{
		return nullptr;
	}
	int32 Index = FMath::RandRange(0, Sounds.Num() - 1);
	if (Index == Last && Sounds.Num() > 1)
	{
		Index = (Index + FMath::RandRange(1, Sounds.Num() - 1)) % Sounds.Num();
	}
	Last = Index;
	if (OutIndex)
	{
		*OutIndex = Index + 1;
	}
	return Sounds[Index];
}

EVLStepSurface AVLKing::SurfaceUnder(const FVector& Foot, FString* OutMaterial) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLStep), true, this);
	Params.bReturnFaceIndex = true;         // the meshes collide with their own triangles: the one hit names its material
	const UWorld* World = GetWorld();
	FHitResult Hit;
	// under the foot; if that is over an edge (a kerb, the side of the bridge), under the body
	const FVector Mid = GetFeet();
	bool bHit = World->LineTraceSingleByChannel(Hit, Foot + FVector(0.f, 0.f, 45.f), Foot - FVector(0.f, 0.f, 60.f), ECC_Visibility, Params) && !Cast<APawn>(Hit.GetActor());
	bHit = bHit || (World->LineTraceSingleByChannel(Hit, Mid + FVector(0.f, 0.f, 45.f), Mid - FVector(0.f, 0.f, 90.f), ECC_Visibility, Params) && !Cast<APawn>(Hit.GetActor()));
	const UPrimitiveComponent* Comp = bHit ? Hit.GetComponent() : nullptr;
	int32 Section = 0;
	const UMaterialInterface* Material = Comp ? Comp->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section) : nullptr;
	if (!Material)
	{
		if (OutMaterial)
		{
			*OutMaterial = Comp ? FString::Printf(TEXT("(none: %s)"), *GetNameSafe(Comp->GetOwner())) : TEXT("(nothing under the foot)");
		}
		return FootstepDefault;
	}
	FString Slot = Material->GetName();
	Slot.RemoveFromStart(TEXT("MI_Vox_")) || Slot.RemoveFromStart(TEXT("MI_Sway_")) || Slot.RemoveFromStart(TEXT("MI_"));
	if (OutMaterial)
	{
		*OutMaterial = Slot;
	}
	if (const EVLStepSurface* Found = FootstepSurfaces.Find(FName(*Slot)))
	{
		return *Found;
	}
	// not listed: the longest entry its name contains (stone_mossy_dark -> stone_mossy)
	const EVLStepSurface* Best = nullptr;
	int32 BestLen = 0;
	for (const TPair<FName, EVLStepSurface>& Entry : FootstepSurfaces)
	{
		const FString Key = Entry.Key.ToString();
		if (Key.Len() > BestLen && Slot.Contains(Key))
		{
			Best = &Entry.Value;
			BestLen = Key.Len();
		}
	}
	return Best ? *Best : FootstepDefault;
}

void AVLKing::PlayFootstep(const FVector& At, float RunBlend)
{
	FString Material;
	const bool bLog = CVarStepLog.GetValueOnGameThread() != 0;
	const EVLStepSurface Surface = SurfaceUnder(At, bLog ? &Material : nullptr);
	const int32 Set = FMath::Clamp(int32(Surface), 0, 2);      // (carpet is not a floor of this world: as dirt)
	int32 Clip = 0;
	USoundBase* Sound = StepSets[Set].Pick(EVLStepSurface(Set), &Clip);
	if (!Sound)
	{
		return;
	}
	const float Run = FMath::Clamp(RunBlend, 0.f, 1.f);
	// As the troops' shuffle (AVLGameMode::TickShuffle): full within ShuffleNear of where the player is looking (the
	// unit played in the hero view, the overview's focus), fading to nothing at ShuffleRange. The unit the player
	// plays in the hero view is always at full volume.
	float Fade = 1.f, Far = 0.f;
	{
		const APlayerController* LPC = GetWorld()->GetFirstPlayerController();
		const AVLKing* Listener = LPC ? Cast<AVLKing>(LPC->GetPawn()) : nullptr;
		const AVLGameMode* GM = AVLGameMode::Local(this);
		if (Listener && !(Listener == this && bHeroMode))
		{
			const float Near = GM ? GM->ShuffleNear : 900.f, Range = GM ? GM->ShuffleRange : 4500.f;
			Far = Listener->ListenDistance(At);
			Fade = FMath::Square(FMath::GetMappedRangeValueClamped(FVector2D(Near, FMath::Max(Range, Near + 1.f)), FVector2D(1.f, 0.f), Far));
		}
	}
	if (Fade <= 0.004f)
	{
		if (bLog)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("step t=%.3f %s (out of range: %.0f cm from the focus)"), GetWorld()->GetTimeSeconds(), *GetDisplayName(), Far);
		}
		return;
	}
	const float Volume = Fade * FMath::Lerp(FootstepWalkVolume, FootstepRunVolume, Run) * (1.f - FMath::FRandRange(0.f, FootstepVolumeJitter)) * UVLBattle::EffectsVolume;      // (Settings > Sound effects)
	const float Pitch = FMath::Lerp(1.f, FootstepRunPitch, Run) * (1.f + FMath::FRandRange(-FootstepPitchJitter, FootstepPitchJitter));
	UGameplayStatics::PlaySoundAtLocation(this, Sound, At, Volume, Pitch);
	if (bLog)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("step t=%.3f %s (%s) clip %d vol %.2f pitch %.2f speed %.0f run %.2f at %.0f %.0f %.0f, %.0f cm from the focus (fade %.2f)"), GetWorld()->GetTimeSeconds(),
			StepSurfaceName(EVLStepSurface(Set)), *Material, Clip, Volume, Pitch, GetVelocity().Size2D(), Run, At.X, At.Y, At.Z, Far, Fade);
	}
}

void AVLKing::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	bRigPosedAtTick = false;
	UpdateWading();
	if (GetWorld()->IsPaused())
	{
		// the pause menu is up: only its input
		if (Cast<APlayerController>(GetController()))
		{
			PollInput(DeltaSeconds);
		}
		return;
	}
	if (bDead)
	{
		if (Cast<APlayerController>(GetController()))
		{
			PollInput(DeltaSeconds);        // (the king in the overview, waiting to rise again)
		}
		TickDeath(DeltaSeconds);
		return;
	}
	PollInput(DeltaSeconds);
	if (!IsNetCopy())
	{
		UpdateMovementSleep();
		UpdateSafety(DeltaSeconds);
		UpdateStuck(DeltaSeconds);      // (VLKingStuck.cpp)
	}
	else if (NetGarrison != 0 && !GarrisonIn.IsValid())
	{
		OnRep_NetGarrison();        // (the tower's copy was not there yet when the unit's was)
	}
	// Being hurt holds the POSE for a moment, nothing else: the pose's clock stops while the game's runs on, and
	// afterwards runs a little fast until it has caught up.
	float AnimDt = DeltaSeconds;
	if (HitPauseLeft > 0.f)
	{
		const float Held = FMath::Min(HitPauseLeft, DeltaSeconds);
		HitPauseLeft -= Held;
		AnimLag += Held;
		AnimDt -= Held;
	}
	else if (AnimLag > 0.f)
	{
		const float Catch = FMath::Min(AnimLag, DeltaSeconds * HitCatchUp);
		AnimLag -= Catch;
		AnimDt += Catch;
	}
	Animate(DeltaSeconds, AnimDt);
	UpdateFlash(DeltaSeconds);
}

namespace
{
	// vl.FireAt: attack ground as the player gives it (Ctrl + right click with troops selected; a right click with a
	// building that shoots selected), at a point of the world or on something named; the same code as the input's
	FAutoConsoleCommandWithWorldAndArgs CmdFireAt(TEXT("vl.FireAt"),
		TEXT("vl.FireAt [from tower|cat|castle] X Y [Z] | on <building name or unit name> | stop: the selection (its archers and catapults; else the selected building of yours that shoots; from: your building of that kind nearest the mark, selected) attacks ground there, as Ctrl + right click / a building's right click"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			AVLKing* Me = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
			UVLCommand* Command = UVLCommand::Get(World);
			UVLBattle* Battle = UVLBattle::Get(World);
			TArray<FString> Args(InArgs);
			EVLBuilding From = EVLBuilding::None;
			if (Args.Num() >= 2 && Args[0] == TEXT("from"))
			{
				From = Args[1].StartsWith(TEXT("cat")) ? EVLBuilding::CatapultTower : (Args[1].StartsWith(TEXT("castle")) ? EVLBuilding::Castle : EVLBuilding::Tower);
				Args.RemoveAt(0, 2);
			}
			if (!Me || !Command || !Battle || Args.Num() == 0)
			{
				return;
			}
			// what is aimed at: a thing by its name, or a point (the ground there, and a building it is in)
			AActor* Hit = nullptr;
			FVector Ground = FVector::ZeroVector;
			const bool bStop = Args[0] == TEXT("stop");
			if (Args[0] == TEXT("on") && Args.Num() > 1)
			{
				const FString Name = FString::Join(TArray<FString>(Args.GetData() + 1, Args.Num() - 1), TEXT(" "));
				const FName Tag(*(TEXT("Name:") + Name));
				for (TActorIterator<AActor> It(World); It && !Hit; ++It)
				{
					const AVLKing* U = Cast<AVLKing>(*It);
					if (It->ActorHasTag(Tag) || (U && U->IsAlive() && U->GetDisplayName() == Name) || It->GetName() == Name)
					{
						Hit = *It;
					}
				}
				if (!Hit)
				{
					UE_LOG(LogSovereignRealms, Warning, TEXT("vl.FireAt: nothing named %s"), *Name);
					return;
				}
				Ground = Hit->GetActorLocation();
			}
			else if (!bStop && Args.Num() >= 2)
			{
				const float X = FCString::Atof(*Args[0]), Y = FCString::Atof(*Args[1]);
				Ground = FVector(X, Y, Args.Num() >= 3 ? FCString::Atof(*Args[2]) : 0.f);
				if (Args.Num() < 3)
				{
					FHitResult Down;
					FCollisionQueryParams Params(SCENE_QUERY_STAT(VLFireAt), false);
					if (World->LineTraceSingleByChannel(Down, FVector(X, Y, 100000.f), FVector(X, Y, -100000.f), ECC_Visibility, Params))
					{
						Ground = Down.ImpactPoint;
						Hit = Battle->FindBuilding(Down.GetActor()) ? Down.GetActor() : Battle->AnyBuildingAt(Down.ImpactPoint, 60.f);
					}
				}
			}
			// who shoots: the selection's units, else the selected building of the player's (from: picked here)
			TArray<AVLKing*> Units;
			AActor* Building = nullptr;
			if (From != EVLBuilding::None)
			{
				// (the player's own building of that kind nearest the mark: two players' towers share their names)
				float Best = TNumericLimits<float>::Max();
				for (const FVLBuildingState& B : Battle->GetBuildings())
				{
					const float D = B.Actor.IsValid() ? float(FVector::Dist2D(B.Actor->GetActorLocation(), Ground)) : 0.f;
					if (B.Kind == From && B.IsAlive() && B.Team == UVLBattle::Mine() && B.Actor.IsValid() && D < Best)
					{
						Best = D;
						Building = B.Actor.Get();
					}
				}
			}
			else
			{
				Command->GetSelection(Units);
				AActor* Sel = Me->GetSelected();
				Building = Units.Num() == 0 && Sel && Battle->FindBuilding(Sel) && UVLBattle::Commands(Battle->TeamOf(Sel)) ? Sel : nullptr;
			}
			if (bStop)
			{
				if (Units.Num() > 0)
				{
					Command->OrderStop(Units);
				}
				else if (Building)
				{
					Battle->OrderBuildingFire(Building, FVector::ZeroVector, nullptr, true);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.FireAt stop: %d unit(s)%s"), Units.Num(), Building ? *FString::Printf(TEXT(", %s"), *Building->GetName()) : TEXT(""));
				return;
			}
			const bool bOk = Units.Num() > 0 ? Me->AttackGroundOn(Units, Hit, Ground, false) : (Building && Me->BuildingFireOn(Building, Hit, Ground));
			UE_LOG(LogSovereignRealms, Log, TEXT("vl.FireAt %s (on %s) by %s: %s"), *Ground.ToCompactString(), *GetNameSafe(Hit),
				Units.Num() > 0 ? *FString::Printf(TEXT("%d unit(s)"), Units.Num()) : *GetNameSafe(Building), bOk ? TEXT("ordered") : TEXT("refused"));
		}));
}
