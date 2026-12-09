#include "VLTroop.h"
#include "VLCharacterData.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLBattle.h"
#include "VLSpy.h"
#include "SovereignRealms.h"
#include "GameFramework/CharacterMovementComponent.h"

AVLTroop::AVLTroop(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bTroop = true;
	bFootDust = false;
	bFootsteps = false;
	GetCharacterMovement()->JumpZVelocity = VLRules::TroopJumpZ;   // (an archer: VLRules::ArcherJumpZ, Jonathan: VLRules::JonathanJumpZ, the catapult: 0, in BeginPlay)
	DisplayName = TEXT("Troop");
	UnitKind = TEXT("Swordsman");
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void AVLTroop::BeginPlay()
{
	Super::BeginPlay();
	UVLArcherCombat::For(this);         // an archer: her bow (how she carries it, and shooting); nothing for the others
	UVLSpy::For(this);                  // a spy: its spyglass, its hood's tail, its lantern
	UVLCatapultCombat::For(this);       // a catapult: its arm, its wheels, its stones (VLCatapult.*)
	// a kind with a pace of its own (the Spy: very fast)
	const VLRules::FTroop& Rules = VLRules::Troop(UnitKind);
	if (IsJonathan())
	{
		// JONATHAN, the archer prince (VLRules::Jonathan*): his pace is already his own (AVLKing::BeginPlay took it from
		// his rules, with the stride and the getting up to speed that go with it); here his higher jump and his bow.
		// The bow is the played archer's (UVLArcherCombat: the draw bar, the arrows and their streaks, the same
		// buttons), with a longer draw and a faster arrow. The aim, the arcs and the lead on a moving target are
		// solved from the component's own ArrowSpeed, so they hold at his speed as they do at hers.
		GetCharacterMovement()->JumpZVelocity = VLRules::JonathanJumpZ;
		if (UVLArcherCombat* Bow = UVLArcherCombat::For(this))
		{
			Bow->DrawSeconds = VLRules::JonathanDrawSeconds;
			Bow->ReachSeconds = VLRules::JonathanReachSeconds;
			Bow->NockSeconds = VLRules::JonathanReachSeconds;
			Bow->LooseSeconds = VLRules::JonathanLooseSeconds;
			Bow->ArrowSpeed = VLRules::JonathanArrowSpeed;
			Bow->ArrowDamage = Rules.Damage;
			Bow->ShotInterval = VLRules::JonathanShotInterval;
			// his quiver (SM_Jonathan.json "quiver"): bigger than hers, slung across the back outside the cape, its
			// mouth over his LEFT shoulder (the bow is in his right hand, the owner 2026-12-07: his left takes the arrows)
			Bow->QuiverAxis = FVector(0.15643f, -0.49384f, 0.85543f);
			Bow->QuiverMouth = 33.75f;
			Bow->GrabAbove = 26.f;
			// the bow carried a little further out and forward: clear of the fur mantle on his shoulders
			Bow->CarryArmOut = 16.f;
			Bow->CarryArmPitch = 32.f;
			// Minecraft's draw: the string comes back in its bow's three pulling stages
			Bow->DrawStages = 3;
		}
	}
	else if (KindId() == EVLUnitKind::Archer)
	{
		GetCharacterMovement()->JumpZVelocity = VLRules::ArcherJumpZ;   // a regular archer: as high as the other troops (1.12 m since 2026-12-01)
	}
	else if (KindId() == EVLUnitKind::Spy)
	{
		// THE SPY's weak bow (VLRules::Spy*): the archer's, weaker, slower and shorter
		if (UVLArcherCombat* Bow = UVLArcherCombat::For(this))
		{
			Bow->ArrowDamage = Rules.Damage;
			Bow->ShotInterval = VLRules::SpyShotInterval;
			Bow->Range = VLRules::SpyBowRange;
			Bow->TowerRange = VLRules::SpyTowerRange;
			Bow->ArrowSpeed = VLRules::SpyArrowSpeed;
			Bow->BashDamage = 4.f;
			// played: the left button held draws and keeps the bow drawn, trembling a little at full draw; let go, it
			// looses, a part-drawn arrow weaker (VLRules::SpyMinCharge .. 1 of the damage and the speed)
			Bow->bChargedDraw = true;
			Bow->MinCharge = VLRules::SpyMinCharge;
			Bow->HoldTremble = 1.2f;
			// its quiver (SM_Spy.json "quiver"): small, low on the back, its mouth leaning to the LEFT shoulder (22 degrees)
			Bow->QuiverAxis = FVector(0.f, -0.37461f, 0.92718f);
			Bow->QuiverMouth = 16.25f;
			Bow->GrabAbove = 12.f;
			UE_LOG(LogSovereignRealms, Log, TEXT("%s: a weak bow: %.0f an arrow every %.1f s to %.0f m (an archer: 40 every 2.4 s to 31 m)"), *GetDisplayName(), Bow->ArrowDamage, Bow->ShotInterval, Bow->Range / 100.f);
		}
	}
	if (!IsJonathan() && Rules.WalkSpeed > 0.f)
	{
		WalkSpeed = Rules.WalkSpeed;
		RunSpeed = FMath::Max(Rules.RunSpeed, Rules.WalkSpeed);
		GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
		GetCharacterMovement()->MaxAcceleration = 3600.f;              // (the main game's Scout: quick off the mark)
		GetCharacterMovement()->BrakingDecelerationWalking = 3800.f;
	}
	if (IsSiege())
	{
		// THE CATAPULT: a heavy machine on wheels. It gets under way and comes to a halt slowly, turns slowly, and
		// does not jump (its pace, 378 / 684 cm/s, 90% of a swordsman's, is its rules': the block above). Its pace was 210 /
		// 280 until 2026-11-30: acceleration and braking went up with it (x1.8, from 420 / 900), so it gets under way
		// and halts in the same time as before (0.5 s to its walking pace).
		GetCharacterMovement()->MaxAcceleration = 756.f;
		GetCharacterMovement()->BrakingDecelerationWalking = 1620.f;
		GetCharacterMovement()->RotationRate = FRotator(0.f, 110.f, 0.f);
		GetCharacterMovement()->JumpZVelocity = 0.f;
	}
}

TSoftObjectPtr<UVLCharacterData> AVLTroop::DataFor(const FString& Kind)
{
	const FString Path = FString::Printf(TEXT("/Game/Voxel/Troops/%s/DA_%s.DA_%s"), *Kind, *Kind, *Kind);
	return TSoftObjectPtr<UVLCharacterData>(FSoftObjectPath(Path));
}
