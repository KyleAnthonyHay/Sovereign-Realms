#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLSwordsmanCombat.generated.h"

class AVLKing;
class USoundBase;
class USoundAttenuation;

/**
 * What a sword blow does to the world, for every sword in it (King David's and the swordsmen's): the whoosh of a
 * swing, the thunk of a blow on a training dummy, and the dummy rocking on its foot. One place, so that a dummy hit
 * by several fighters rocks once (about its own rest pose) and a company swinging together does not pile its sounds
 * up: a whoosh or a thunk that would come within vl.Sword.SoundGap seconds of the last is left out.
 *
 * Volumes fade with the distance from where the player is looking (AVLKing::ListenDistance), as the troops' shuffle
 * does. Console variables: vl.Sword.SwingVolume, vl.Sword.HitVolume, vl.Sword.TroopVolume, vl.Sword.SoundGap,
 * vl.Sword.Near, vl.Sword.Range; vl.CombatLog 1 logs every swing, hit and sound.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLSwordFx : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLSwordFx* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLSwordFx, STATGROUP_Tickables); }

	/** A swing starts: its whoosh. */
	void Swing(const AVLKing* By);
	/** A blow lands on a training dummy: it is knocked Away (a direction on the ground) and rocks until it settles;
	 *  the thunk. By may be null (anything else that hits a dummy can call this too). */
	void HitDummy(AActor* Dummy, const FVector& Away, const AVLKing* By = nullptr);

private:
	struct FWobble
	{
		TWeakObjectPtr<AActor> Actor;
		FRotator Base;
		FVector Away;
		float Time = 0.f;
	};
	TArray<FWobble> Wobbles;

	void Load();
	/** Played unless one of its kind was played a moment ago. Volume: before the fade with distance. */
	void Play(TArray<TObjectPtr<USoundBase>>& Set, int32& Last, double& LastTime, const TCHAR* What, const FVector& At, float Volume, const AVLKing* By);

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> SwingSounds;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> ThunkSounds;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> Pan;

	bool bLoaded = false;
	int32 LastSwing = -1, LastThunk = -1;
	double LastSwingTime = -1.0, LastThunkTime = -1.0;
};

/**
 * A swordsman fighting on orders (not the player's hands: a troop the player controls swings on the left click, as
 * King David does, through AVLKing::Attack).
 *
 * Ordered to attack a training dummy (UVLCommand::OrderAttack: a left click on a dummy in the overview, or
 * vl.AttackDummy) the swordsmen each get a place on a ring round it, walk there by the usual routes (UVLGrid), turn
 * to it and swing at a steady rate, each on its own beat: the King's three swings in turn, in the battle stance, the
 * blows landing through AVLKing::HitDummies. They keep at it until given another order (UVLCommand::StopAttack) or
 * taken over by the player.
 *
 * MELEE APPROACH (the owner's decisions of 2026-11-30). Out of striking range (BlowReach) a fighter keeps walking to a
 * place it can strike from, with no wait: a foe is run down (Chase) to its own slot round it (attackers of one foe each
 * take a different bearing, RingRadius out, all within reach), a building or a dummy to a place by it. It stops once
 * within Reach and swings from anywhere within BlowReach, so it is never parked out of reach (Reach < BlowReach is the
 * only hysteresis). An approach that makes no headway (it stands, and comes no closer) tries the next slot round the
 * target; after StallSlots slots without headway the target counts as out of its reach and it lets go (Stop), as the
 * chase always did; its own fights do not take that target up again for UnreachableSeconds (UVLBattle::PickFoe passes
 * it over meanwhile: CannotReach).
 *
 * THE PERMITTED AREA (UVLBattle::IsInPermittedArea, the troop hierarchy): in a fight of its own (bAutoAttack; never on
 * its commander's order) a slot outside the unit's permitted area is not walked to: another slot round the target, else
 * the area's nearest point to the target if a blow reaches from there. None: it lets the target go (and walks back to
 * its post as UVLBattle's leash would; one fighting back on an order or a walk goes back to it on the battle's next
 * look). A Guard's or a ward's area always holds; an aggressive unit's only while nobody strikes it (IsBounded), as
 * UVLBattle lets an aggressive chase go only then.
 *
 * TIMING belongs to the troop: one swing every SwingInterval (+- SwingJitter) whatever it swings at. A new target
 * neither restarts nor skips that wait. Only a fight taken up fresh (no swing for FreshFightSeconds) waits a random
 * 0.05..FirstSwingDelay first, so a group that reaches a foe together does not swing in lockstep.
 *
 * A SWING UNDER WAY is finished: a new target asked for while a swing's blow has yet to land (AVLKing::
 * IsSwingCommitted) is taken up once it has landed; the blow goes to the target it was aimed at. GetTarget is the
 * target it goes for (the new one at once), GetStrikeTarget the one its blade is on.
 *
 * The component is made the first time a swordsman is ordered to attack (For).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLSwordsmanCombat : public UActorComponent
{
	GENERATED_BODY()

public:
	UVLSwordsmanCombat();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Can this unit fight with a sword on orders (a swordsman troop, or King David)? */
	static bool CanFight(const AVLKing* Unit);
	/** The unit's component; made if it has none yet (and it is a swordsman). */
	static UVLSwordsmanCombat* For(AVLKing* Unit, bool bCreate = true);
	/** The swordsmen among Units go and attack Target, spread round it. Returns how many were ordered. */
	static int32 OrderAttack(const TArray<AVLKing*>& Units, AActor* Target, bool bRun);

	/** Attack Target once the order the unit is on (the walk to its place) has ended. */
	void Begin(AActor* InTarget);
	/** No more swings (the one in the air finishes, the stance lapses by itself). */
	void Stop();
	bool IsAttacking() const { return Target.IsValid() || Pending.IsValid(); }
	/** When it last swung (the world's seconds; long ago: never). For the battle recorder (VLCombatSim). */
	double GetLastSwingAt() const { return LastSwingAt; }
	/** What it goes for: a target taken up while a swing was under way already (it strikes once the swing is done). */
	AActor* GetTarget() const { return Pending.IsValid() ? Pending.Get() : Target.Get(); }
	/** What its blade is on now (the swing under way lands on this one). */
	AActor* GetStrikeTarget() const { return Target.Get(); }
	/** It gave up on this target a moment ago (no way to get at it): its own fights pass it over for a while. */
	bool CannotReach(const AActor* Other) const;

	/** Seconds from one swing to the next (the three swings take 0.46, 0.46 and 1 s; under about 1.4 the battle
	 *  stance holds between them and the combo goes round). The troop's own beat: a new target does not reset it. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float SwingInterval = 1.25f;

	/** Each gap is off by up to this share either way. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float SwingJitter = 0.12f;

	/** A fight taken up fresh (no swing for FreshFightSeconds): the first swing comes after a random 0.05 to this many
	 *  seconds, so those that reach a foe together swing each on its own beat. Never on a mere change of target. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float FirstSwingDelay = 0.4f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float FreshFightSeconds = 3.f;

	/** Where they stand: the first ring's radius round the dummy (cm), the room each takes along a ring, and how much
	 *  further out each further ring is. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float RingRadius = 150.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float RingSpacing = 105.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float RingStep = 65.f;

	/** It swings at anything within BlowReach (cm; a blow lands within 240 of a unit, 230 of a dummy:
	 *  AVLKing::HitDummies, so a foe that moves a little during the wind-up is still struck). Further off it walks in,
	 *  and stops once within Reach; it walks again only once the target is beyond BlowReach. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float Reach = 205.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float BlowReach = 228.f;

	/** An approach that has not moved it StallMove cm nor brought it StallMove cm closer for StallSeconds is blocked:
	 *  it tries another slot round the target; after StallSlots slots that all came to nothing it gives the target up
	 *  (and its own fights leave that target alone for UnreachableSeconds). */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float StallSeconds = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float StallMove = 40.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	int32 StallSlots = 4;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float UnreachableSeconds = 5.f;

	/** Its walk ended further from the dummy than this (it could not get there): it drops the attack. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float GiveUpBeyond = 600.f;

	/** The charge: further than this (cm) from where it is going, a fighter sent at a foe goes at a run, the first
	 *  walk as well as every fresh route of a chase. The archers' walk into range keeps the same rule
	 *  (UVLArcherCombat::Approach), so a mixed group sent at one foe travels together. */
	static constexpr float ChargeBeyond = 700.f;

	/** Degrees a second it turns to face the dummy; it swings once within FaceWithin degrees of it. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float TurnRate = 540.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float FaceWithin = 20.f;

private:
	TWeakObjectPtr<AActor> Target;
	bool bEngaged = false;      // at its place: turning, swinging
	int32 Swings = 0;
	// the troop's own beat (world seconds): when it may swing next, and when it last swung
	double ReadyAt = 0.0;
	double LastSwingAt = -1000.0;
	double LastFightAt = -1000.0;   // (the last tick it had a target)
	bool bFresh = false;            // this fight was taken up fresh: its first swing waits a moment (FirstSwingDelay)
	// a target asked for while a swing's blow was yet to land: taken up once it has (TakePending)
	TWeakObjectPtr<AActor> Pending;
	TArray<FVector> PendingPath;    // (a building's or a dummy's: the walk to its place; empty for a foe: a chase)
	bool bPendingRun = false;
	bool bPendingStay = false;
	// HOLD POSITION (EVLStance::Hold, or a hold order) in a fight of its own: it never walks to its target, it strikes
	// only what is within BlowReach (UVLBattle lets go of a foe that is no longer in reach). A player's order walks.
	bool bStayPut = false;
	// walking in (a chase of a foe, or to a place by a building or a dummy) while out of striking range: a fresh route
	// every RepathSeconds while the foe moves; blocked (StallSeconds) it tries the next slot
	bool bChasing = false;
	bool bApproached = false;   // it has walked in on its own since Begin (a building's or a dummy's: past its first walk)
	FVector ChasedAt = FVector::ZeroVector;     // where the foe stood when the route was planned
	FVector ChasePoint = FVector::ZeroVector;   // the place it is walking to (its slot)
	bool bAreaChecked = false;  // that place was weighed against its permitted area (IsBounded at the time)
	float RepathIn = 0.f;
	int32 Slot = 0;             // the slot round the target it is trying (0: its own; each blocked try, the next)
	// a building's: its place along the walls (UVLBattle::SiegeSlot) is where it walks to (not merely into reach: it
	// would stop at the first wall it came within reach of, all in one heap); the try that place was given for
	mutable bool bSiegeSpot = false;
	mutable int32 SiegeTry = 0;
	float StallClock = 0.f;
	FVector2D StallAt = FVector2D::ZeroVector;
	float StallDist = 1e9f;
	// the target it last gave up on, and when
	TWeakObjectPtr<AActor> GaveUpOn;
	double GaveUpAt = -1000.0;
	/** Walk to a place it can strike Goal from (a foe: its slot round it; a building or a dummy: by it). False: there is
	 *  none within its permitted area, and it has let Goal go (LetGo). */
	bool Chase(AVLKing* Unit, const AActor* Goal);
	/** The place: its slot round a foe or a dummy (the attackers spread by their bearings), or a building's wall; while
	 *  IsBounded, one within its permitted area. False: none there. */
	bool ApproachPoint(const AVLKing* Unit, const AActor* Goal, FVector& OutPoint) const;
	/** A fight of its own (not its commander's order) that its permitted area bounds (UVLBattle::IsInPermittedArea). */
	bool IsBounded(const AVLKing* Unit) const;
	/** No place to strike Goal from within its permitted area: it lets Goal go (and walks back as UVLBattle's leash). */
	void LetGo(AVLKing* Unit, const AActor* Goal);
	/** Out of striking range: is the approach getting anywhere? False: it has given the target up (Stop was called). */
	bool CheckHeadway(AVLKing* Unit, float Dist, float DeltaTime);
	/** Take up the target asked for during the swing (the walk or chase it was to start). */
	void TakePending(AVLKing* Unit);
	/** A new target while a swing's blow is yet to land: kept for TakePending (true), or nothing to wait for (false). */
	bool Defer(const AVLKing* Unit, AActor* InTarget, const TArray<FVector>& Path, bool bRun, bool bStay);
	/** Start on InTarget at once: the walk (Path, a building's or a dummy's place) or the chase (a foe). */
	void Start(AVLKing* Unit, AActor* InTarget, const TArray<FVector>& Path, bool bRun, bool bStay);
	/** How far it is from the target, as the reach is measured: centre to centre for a unit or a dummy, the walls for a
	 *  building (plus 100, so the same reach numbers serve). */
	float DistanceTo(const AVLKing* Unit, const AActor* To) const;

public:
	UPROPERTY(EditAnywhere, Category = "Voxel|Combat")
	float RepathSeconds = 0.6f;
};
