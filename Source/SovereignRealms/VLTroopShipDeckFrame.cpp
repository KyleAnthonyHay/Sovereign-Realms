// THE DECK FRAME (2026-12-02, the owner: "they are now on that platform, and they're moving on that platform. We
// shouldn't be calculating the boat's moving, and then they're moving on top of it and trying to keep it together.
// They are now... them and the boat are one entity, and then they're moving on top of the boat. Then, if they touch
// land or another surface or whatever, they're no longer on that boat entity").
//
// ONE MECHANISM for everyone on a ship: seated at a place, walking up or down its gangplank, a deck hand storming it
// or throwing boarders off, a body fallen on it, and the hero his player walks on it in the hero view. Such a unit is
// IN THE SHIP'S FRAME:
//   - it is attached to the ship's Hull (DeckEnter), whose transform is where the ship lies, its heading and its heave,
//     pitch and roll; its movement component is off (MOVE_None). Its pose is a LOCAL one, in the hull's own space: its
//     feet (X along the keel to the bow, Y to starboard, Z over the waterline) and its yaw (0: facing the bow), the
//     attachment's relative transform. DeckPut is the only thing that puts anyone aboard anywhere: places
//     (AVLTroopShip::Seat), the gangplank walks (TickWalks, TickHandWalks), the fight on the deck (DeckFight), the
//     riders (below). Nothing aboard is ever put somewhere in the world;
//   - the ship moves (sailing, docking, its bob) and the engine composes each unit's local pose with the hull's new
//     transform in that same call (USceneComponent's attachment): they ride exactly, with no lag, slide or re-snap;
//   - it ticks after its ship (a tick prerequisite), so its own tick (its pose, its aim, the camera, its input) sees the
//     deck where it is this frame;
//   - it leaves the frame only by AVLTroopShip::Release (onto the ground: attached no more, its movement on again) or
//     by stepping onto another ship's deck (that ship's frame: DeckEnter there);
//   - a body fallen on the deck stays in the frame (Fallen) until it is gone or the King rises again at his castle;
//   - multiplayer: the attachment replicates as the relative transform (AActor's AttachmentReplication), so the joining
//     game's units ride its own eased copy of the ship; their steps on the deck are smoothed there in the hull's space
//     (NetSmoothDeck: the host's word comes ten times a second).
//
// THE RIDER: the unit its player walks in the hero view (King David, Jonathan, the Spy) while it is in a ship's frame
// (at its place, or a boarder on a foe's deck). Its stick (the pawn's movement input, which its movement component no
// longer takes) is turned into the hull's space and walked there at its own walk or run, acceleration and braking,
// turning to its way (or to its swing), on the deck's own levels and stairs (DeckClamp, DeckZ: as the deck hands walk);
// Space hops. The hero camera turns with the ship (vl.Deck.CamTurn), so W walks on toward the same part of the deck
// while the ship comes round, and it does not trail (its lag is off in the frame). It LEAVES THE FRAME:
//   - by a gangplank (the ship landed): out through its entry port onto it, down it, and off its foot: a unit of the
//     ground again, walking on;
//   - over the side: pushed against the bulwark for RiderOver seconds where ground (a pier, a quay, a beach: the path
//     grid's land) lies beyond within 2.5 m under or 0.7 m over its feet: it steps onto it;
//   - onto another ship's deck lying alongside (pushed the same way): it is in THAT ship's frame (its side's: a place of
//     its own; a foe's that can be stormed: a boarder, room permitting).
// Ashore, the unit played in the hero view comes INTO a ship's frame by the foot of a gangplank (heading up it), or over
// the side from ground about the deck's height (pushed toward the deck for RiderOver seconds; or landing on it from a
// jump). Room as for anyone: his side's ship a place of his own (a hero: the stern castle), a foe's its StormRoom.
// Leaving the hero view on a deck (Tab), he is carried again: back to his place (DeckFight walks him there).
// Multiplayer: the host runs every rider; the joining player's stick goes to the host (AVLPlayerController::
// ServerDeckWish, unreliable, on change and ten times a second) and its own game walks it the same way meanwhile
// (NetTickOwnRider), taking the host's word when they part by more than a stride.
//
// vl.Deck track [who] [seconds] [verbose]: the measure of it. For each unit tracked (who: a unit's name, 'played'
// (default), 'aboard' (everyone on a ship)) its body and, for the unit played, the camera are taken in the ship's own
// space (its hull's transform as drawn) at the start of every frame, i.e. as the last frame was drawn. A unit standing
// still on a deck must keep its place there exactly however the ship moves, turns and bobs; the record at the end:
//   deck track: <unit> on <ship>: frames N (standing S), the ship went X m and turned Y deg; body in the ship's space
//   while standing: max A cm a frame (mean B), drift C cm; camera in the ship's space: max D cm a frame, spread E cm
// verbose: a line every frame. vl.Deck.Log 1: a line as a rider gets on, off, over the side, onto another deck.
#include "VLTroopShip.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLPlayerController.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"

namespace
{
	constexpr float RiderOver = 0.25f;      // seconds pushed against the side (or toward a deck from ashore) to go over it
	constexpr float PortReach = 80.f;       // cm along the keel from an entry port's middle within which one goes out onto its gangplank
	constexpr float BoardReach = 300.f;     // cm (on the ground plane) from a deck's walkable edge within which one ashore steps onto it (over the bulwark and a stride of water)
	constexpr float OverReach = 300.f;      // ... and from it to the ground (or another deck) one on it steps onto over the side
	constexpr float FootReach = 100.f;      // ... from a gangplank's foot within which one ashore goes up it

	TAutoConsoleVariable<int32> CVarDeckRide(TEXT("vl.Deck.Ride"), 1,
		TEXT("1: the unit played in the hero view walks a ship's deck in its frame, and onto and off it (VLTroopShipDeckFrame.cpp); 0: carried as anyone aboard"));
	TAutoConsoleVariable<int32> CVarDeckCamTurn(TEXT("vl.Deck.CamTurn"), 1,
		TEXT("1: the hero camera of a unit on a ship's deck turns with the ship (so the keys keep walking the same way on the deck); 0: it keeps its heading in the world"));

	/** The unit whose camera lag the deck frame holds off (the played unit aboard), and what it was. */
	TWeakObjectPtr<AVLKing> GLagUnit;
	bool GLagWas = true;

	int32 DeckLog()
	{
		static IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.Deck.Log"));
		return Var ? Var->GetInt() : 1;
	}
}

// ------------------------------------------------------------------------------------------------ the frame

void AVLTroopShip::DeckEnter(AVLKing* Unit)
{
	if (!Unit || Unit->GetRootComponent()->GetAttachParent() == Hull)
	{
		return;
	}
	if (AActor* Was = Unit->GetAttachParentActor())
	{
		Unit->RemoveTickPrerequisiteActor(Was);
	}
	Unit->SetMovementAwake(true);
	UCharacterMovementComponent* Move = Unit->GetCharacterMovement();
	Move->StopMovementImmediately();
	Move->DisableMovement();            // (the deck has no collision: it stands where its ship's frame puts it)
	Unit->AttachToComponent(Hull, FAttachmentTransformRules::KeepWorldTransform);
	Unit->AddTickPrerequisiteActor(this);
}

void AVLTroopShip::DeckPut(AVLKing* Unit, const FVector& LocalFeet, float LocalYaw, const FVector& LocalVelocity)
{
	if (!Unit)
	{
		return;
	}
	DeckEnter(Unit);
	const float Half = Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Unit->GetRootComponent()->SetRelativeLocationAndRotation(LocalFeet + FVector(0.f, 0.f, Half + 2.f), FRotator(0.f, LocalYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	Unit->GetCharacterMovement()->Velocity = Hull->GetComponentTransform().TransformVectorNoScale(LocalVelocity);
}

FVector AVLTroopShip::DeckFeetOf(const AVLKing* Unit) const
{
	if (!Unit || Unit->GetRootComponent()->GetAttachParent() != Hull)
	{
		return Unit ? Hull->GetComponentTransform().InverseTransformPosition(Unit->GetFeet()) : FVector::ZeroVector;
	}
	return Unit->GetRootComponent()->GetRelativeLocation() - FVector(0.f, 0.f, Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f);
}

float AVLTroopShip::DeckYawOf(const AVLKing* Unit) const
{
	if (!Unit)
	{
		return 0.f;
	}
	if (Unit->GetRootComponent()->GetAttachParent() != Hull)
	{
		return Hull->GetComponentTransform().InverseTransformVectorNoScale(Unit->GetActorForwardVector()).Rotation().Yaw;
	}
	return Unit->GetRootComponent()->GetRelativeRotation().Yaw;
}

AVLTroopShip* AVLTroopShip::DeckOf(const AVLKing* Unit)
{
	AVLTroopShip* Ship = Unit ? Cast<AVLTroopShip>(Unit->GetAttachParentActor()) : nullptr;
	return Ship && Unit->GetRootComponent()->GetAttachParent() == Ship->Hull ? Ship : nullptr;
}

int32 AVLTroopShip::RiderOf(const AVLKing* Unit) const
{
	return Riders.IndexOfByPredicate([Unit](const FRider& R) { return R.Unit.Get() == Unit; });
}

bool AVLTroopShip::IsRider(const AVLKing* Unit) const
{
	return Unit && RiderOf(Unit) != INDEX_NONE;
}

bool AVLTroopShip::PlankLocal(int32 Index, FVector& OutGate, FVector& OutFoot) const
{
	if (Index < 0 || Index >= NumPlanks())
	{
		return false;
	}
	OutGate = FVector(PlankGateX(Index), LandSide * (Plan().GateY - 40.f), Plan().GateZ);
	OutFoot = Hull->GetComponentTransform().InverseTransformPosition(PlankFoot(Index));
	return true;
}

void AVLTroopShip::DeckDrop(AVLKing* Unit)
{
	if (const int32 Place = PlaceOf(Unit); Place != INDEX_NONE)
	{
		Places[Place].Unit = nullptr;
		Places[Place].bAboard = false;
		if (DeckFeet.IsValidIndex(Place))
		{
			DeckFeet[Place] = FFoot();
		}
	}
	Hands.RemoveAll([Unit](const FHand& H) { return H.Unit.Get() == Unit; });
	Walks.RemoveAll([Unit](const FWalk& W) { return W.Unit.Get() == Unit; });
	Riders.RemoveAll([Unit](const FRider& R) { return R.Unit.Get() == Unit; });
	Unit->RemoveTickPrerequisiteActor(this);
	if (Unit->GarrisonIn.Get() == this)
	{
		Unit->GarrisonIn = nullptr;
	}
}

// ------------------------------------------------------------------------------------------------ each tick

void AVLTroopShip::TickDeckFrame(float Dt)
{
	const float YawNow = GetActorRotation().Yaw;
	const float DYaw = bLastFrameYaw ? FMath::FindDeltaAngleDegrees(LastFrameYaw, YawNow) : 0.f;
	LastFrameYaw = YawNow;
	bLastFrameYaw = true;

	// the fallen: lying on the deck until they are gone (or the King rises again at his castle)
	for (int32 i = Fallen.Num() - 1; i >= 0; --i)
	{
		AVLKing* U = Fallen[i].Get();
		if (U && U->IsDead() && !U->IsHidden() && U->GetAttachParentActor() == this)
		{
			continue;
		}
		if (U && U->GetAttachParentActor() == this && !IsRider(U) && U->GarrisonIn.Get() != this)
		{
			U->RemoveTickPrerequisiteActor(this);
			U->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		}
		Fallen.RemoveAt(i);
	}

	// who rides: a unit in this frame its player walks in the hero view (at its place, or a boarder on the deck)
	const bool bRide = CVarDeckRide.GetValueOnGameThread() != 0;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It && bRide; ++It)
	{
		AVLKing* P = Cast<AVLKing>(It->Get() ? It->Get()->GetPawn() : nullptr);
		if (!P || !P->IsAlive() || P->GarrisonIn.Get() != this || !P->IsHeroMode() || RiderOf(P) != INDEX_NONE
			|| Walks.ContainsByPredicate([P](const FWalk& W) { return W.Unit.Get() == P; }))
		{
			continue;
		}
		const int32 Place = PlaceOf(P), Hand = HandOf(P);
		if (!(Place != INDEX_NONE && Places[Place].bAboard) && !(Hand != INDEX_NONE && Hands[Hand].Stage == 2))
		{
			continue;               // (on its way up a gangplank: once on the deck)
		}
		FRider R;
		R.Unit = P;
		R.Local = FVector2D(DeckFeetOf(P));
		R.Yaw = DeckYawOf(P);
		R.bRemote = !P->IsLocallyControlled();
		P->GetCharacterMovement()->SetComponentTickEnabled(false);     // (its stick is the rider's now: TickRider takes it)
		Riders.Add(R);
		if (DeckLog() > 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s rides %s (%s): walked by its player on the deck at %s"), *P->GetDisplayName(), *GetName(), KindName(), *R.Local.ToString());
		}
	}
	for (int32 i = Riders.Num() - 1; i >= 0; --i)
	{
		const AVLKing* U = Riders[i].Unit.Get();
		if (!bRide || !U || U->IsDead() || U->GarrisonIn.Get() != this || !U->IsPlayerControlled() || !U->IsHeroMode())
		{
			EndRide(i);
		}
	}
	for (int32 i = Riders.Num() - 1; i >= 0; --i)
	{
		if (Riders.IsValidIndex(i))
		{
			TickRider(i, Dt);
		}
	}

	// the units played ashore (in the hero view): onto this deck by a gangplank's foot, or over the side
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It && bRide; ++It)
	{
		AVLKing* P = Cast<AVLKing>(It->Get() ? It->Get()->GetPawn() : nullptr);
		if (!P || !P->IsAlive() || !P->IsHeroMode() || P->IsGarrisoned() || P->bTowerGuard || DeckOf(P) || !IsAfloat()
			|| FVector::DistSquared2D(P->GetActorLocation(), GetActorLocation()) > FMath::Square(2500.f))
		{
			continue;
		}
		const UCharacterMovementComponent* Move = P->GetCharacterMovement();
		const FVector Feet = P->GetFeet();
		const FVector Heading = Move->GetCurrentAcceleration().GetSafeNormal2D();
		bool bDone = false;
		// a gangplank's foot, heading up it
		for (int32 k = 0; k < NumPlanks() && !bDone; ++k)
		{
			FVector Gate, Foot;
			PlankLocal(k, Gate, Foot);
			const FVector FootW = PlankFoot(k);
			const FVector Up = (Hull->GetComponentTransform().TransformPosition(Gate) - FootW).GetSafeNormal2D();
			if (FVector::Dist2D(Feet, FootW) < FootReach && FMath::Abs(Feet.Z - FootW.Z) < 120.f && FVector::DotProduct(Heading, Up) > 0.5f)
			{
				const float Len = float(FVector2D::Distance(FVector2D(Gate), FVector2D(Foot)));
				bDone = RiderJoin(P, FVector2D(Gate), k, FMath::Max(Len - 1.f, 0.f));
				BoardPush = 0.f;
			}
		}
		if (bDone)
		{
			continue;
		}
		bool bByPlank = false;
		for (int32 k = 0; k < NumPlanks(); ++k)
		{
			bByPlank |= FVector::Dist2D(Feet, PlankFoot(k)) < 250.f;      // (by a gangplank's foot: up it, not over the side)
		}
		// over the side, from ground about the deck's height (or down onto it from a jump)
		const FVector2D L = DeckLocal(Feet);
		const FVector2D C = DeckClamp(L, L);
		const float Gap = float(FVector2D::Distance(L, C));
		const FVector DeckAt = DeckWorld(C);
		const float Dz = float(DeckAt.Z - Feet.Z);
		if (Move->IsFalling() && Gap < 5.f && Move->Velocity.Z <= 0.f && Dz > -60.f && Dz < 20.f)
		{
			RiderJoin(P, C);
			BoardPush = 0.f;
			continue;
		}
		const bool bToward = !bByPlank && Gap > 0.5f && Gap < BoardReach && Dz > -150.f && Dz < 90.f && Move->IsMovingOnGround()
			&& FVector::DotProduct(Heading, (DeckAt - Feet).GetSafeNormal2D()) > 0.6f;
		BoardPush = bToward ? BoardPush + Dt : 0.f;
		if (BoardPush >= RiderOver)
		{
			BoardPush = 0.f;
			RiderJoin(P, C);
		}
	}

	DeckCamera(DYaw);
}

void AVLTroopShip::EndRide(int32 Index)
{
	FRider& R = Riders[Index];
	if (AVLKing* U = R.Unit.Get())
	{
		U->GetCharacterMovement()->SetComponentTickEnabled(true);
		if (U->IsAlive() && U->GarrisonIn.Get() == this)
		{
			// carried again: one with a place walks back to it (DeckFight), a boarder fights or stands as boarders do
			if (const int32 Place = PlaceOf(U); Place != INDEX_NONE && DeckFeet.IsValidIndex(Place))
			{
				DeckFeet[Place].bOff = true;
				DeckFeet[Place].Local = R.Local;
			}
			if (R.Plank != INDEX_NONE || R.Hop > 0.f)
			{
				const FVector2D On = DeckClamp(R.Local, R.Local);
				DeckPut(U, FVector(On, DeckZ(On)), R.Yaw);
			}
			if (DeckLog() > 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s no longer walked on %s (carried again)"), *U->GetDisplayName(), *GetName());
			}
		}
	}
	Riders.RemoveAt(Index);
}

int32 AVLTroopShip::RiderStep(FRider& R, AVLKing* U, const FVector2D& Wish, bool bJump, float Dt, FVector2D& OutOver)
{
	UCharacterMovementComponent* Move = U->GetCharacterMovement();
	// its own pace (its walk or run, as the hero view set it), gathered and lost as its movement component would
	const float MaxSpeed = R.bRemote ? (R.bNetRun ? U->RunSpeed : U->WalkSpeed) : Move->MaxWalkSpeed;
	const FVector2D Want = Wish * MaxSpeed;
	const float Rate = (Wish.IsNearlyZero() ? Move->BrakingDecelerationWalking : Move->MaxAcceleration) * Dt;
	FVector2D Dv = Want - R.Vel;
	if (Dv.Size() > Rate)
	{
		Dv = Dv.GetSafeNormal() * Rate;
	}
	R.Vel += Dv;
	// a hop
	if (bJump && R.Hop <= 0.f && R.Plank == INDEX_NONE)
	{
		R.HopV = Move->JumpZVelocity;
	}
	if (R.Hop > 0.f || R.HopV > 0.f)
	{
		R.HopV -= 980.f * Move->GravityScale * Dt;
		R.Hop = FMath::Max(R.Hop + R.HopV * Dt, 0.f);
		if (R.Hop <= 0.f)
		{
			R.HopV = 0.f;
		}
	}
	int32 Result = 0;
	FVector At = FVector::ZeroVector;
	if (R.Plank != INDEX_NONE)
	{
		// on a gangplank: along it, from the entry port (PlankT 0) to its foot
		FVector Gate, Foot;
		if (!PlankLocal(R.Plank, Gate, Foot))
		{
			R.Plank = INDEX_NONE;       // (it is drawn in: back onto the deck at the port)
			const FVector2D Port(PlankGateX(0), LandSide * (DeckWalk().MainHalfY - 20.f));
			R.Local = DeckClamp(Port, Port);
		}
		else
		{
			const FVector2D Dir = FVector2D(Foot - Gate).GetSafeNormal();
			const float Len = float(FVector2D::Distance(FVector2D(Gate), FVector2D(Foot)));
			const float Along = float(FVector2D::DotProduct(R.Vel, Dir));
			R.Vel = Dir * Along;
			R.PlankT += Along * Dt;
			if (R.PlankT >= Len)
			{
				R.PlankT = Len;
				Result = 1;             // off its foot
			}
			if (R.PlankT < 0.f)
			{
				R.Plank = INDEX_NONE;   // up through the port: on the deck
				const FVector2D In(Gate.X, Gate.Y - LandSide * 60.f);
				R.Local = DeckClamp(In, In);
			}
			else
			{
				At = FMath::Lerp(Gate, Foot, Len > 1.f ? R.PlankT / Len : 1.f);
			}
		}
	}
	if (R.Plank == INDEX_NONE)
	{
		const FVector2D Desired = R.Local + R.Vel * Dt;
		const FVector2D Clamped = DeckClamp(R.Local, Desired);
		const FVector2D Cut = Desired - Clamped;
		// out through an entry port onto its gangplank (the ship landed, the gangplank out)
		bool bOnPlank = false;
		if (!Wish.IsNearlyZero() && float(Wish.Y) * LandSide > 0.4f && DeckLevel(R.Local) == 0)
		{
			for (int32 k = 0; k < NumPlanks() && !bOnPlank; ++k)
			{
				FVector Gate, Foot;
				if (PlankLocal(k, Gate, Foot) && FMath::Abs(R.Local.X - Gate.X) < PortReach && R.Local.Y * LandSide > DeckWalk().MainHalfY - 30.f)
				{
					R.Plank = k;
					R.PlankT = 0.f;
					At = Gate;
					bOnPlank = true;
				}
			}
		}
		if (!bOnPlank)
		{
			if (Cut.Size() > 0.05f)
			{
				// against the side (a castle's front, the bulwark): along it; pushed on into it a while: over it?
				const FVector2D N = Cut.GetSafeNormal();
				R.Vel -= N * FMath::Max(float(FVector2D::DotProduct(R.Vel, N)), 0.f);
				const bool bPush = Wish.Size() > 0.3f && FVector2D::DotProduct(Wish.GetSafeNormal(), N) > 0.5f;
				R.Push = bPush ? R.Push + Dt : 0.f;
				if (R.Push >= RiderOver)
				{
					R.Push = 0.f;
					OutOver = N;
					Result = 2;
				}
			}
			else
			{
				R.Push = 0.f;
			}
			R.Local = Clamped;
			At = FVector(R.Local, DeckZ(R.Local));
		}
	}
	At.Z += R.Hop;
	// facing: its way (or, after a swing, where it swung: the hero view turns it in the world, read back here)
	if ((Move->bOrientRotationToMovement || R.bRemote) && R.Vel.Size() > 20.f)
	{
		R.Yaw = FMath::FixedTurn(R.Yaw, float(FVector(R.Vel, 0.f).Rotation().Yaw), Move->RotationRate.Yaw * Dt);
	}
	DeckPut(U, At, R.Yaw, FVector(R.Vel, R.HopV));
	R.Written = U->GetRootComponent()->GetRelativeLocation();
	return Result;
}

void AVLTroopShip::TickRider(int32 Index, float Dt)
{
	FRider& R = Riders[Index];
	AVLKing* U = R.Unit.Get();
	if (!U)
	{
		Riders.RemoveAt(Index);
		return;
	}
	// its stick: the pawn's movement input (its movement component no longer takes it), into the hull's space
	FVector2D Wish = FVector2D::ZeroVector;
	bool bJump = false;
	if (R.bRemote)
	{
		if (GetWorld()->GetTimeSeconds() - R.NetWishAt < 0.5)
		{
			Wish = R.NetWish.GetClampedToMaxSize(1.f);
		}
		bJump = R.bNetJump;
		R.bNetJump = false;
	}
	else
	{
		const FVector In = U->ConsumeMovementInputVector();
		Wish = FVector2D(Hull->GetComponentTransform().InverseTransformVectorNoScale(In)).GetClampedToMaxSize(1.f);
		bJump = U->bPressedJump;
		U->bPressedJump = false;        // (one hop a press)
	}
	if (!R.Written.IsZero() && FVector::Dist(U->GetRootComponent()->GetRelativeLocation(), R.Written) > 100.f)
	{
		// put somewhere else by something else (a teleport): no longer on the deck, where it is now
		const FVector Feet = U->GetFeet();
		if (DeckLog() > 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s was put elsewhere (%s): out of the frame of %s"), *U->GetDisplayName(), *Feet.ToCompactString(), *GetName());
		}
		DeckDrop(U);
		Release(U, Feet, U->GetActorRotation().Yaw);
		return;
	}
	R.Yaw = DeckYawOf(U);               // (the hero view may have turned it: a swing faces the pointer)
	FVector2D Over = FVector2D::ZeroVector;
	const int32 What = RiderStep(R, U, Wish, bJump, Dt, Over);
	// where it stands, for the fight on the deck (DeckFight) and the room
	if (const int32 Place = PlaceOf(U); Place != INDEX_NONE && DeckFeet.IsValidIndex(Place))
	{
		DeckFeet[Place].Local = R.Local;
		DeckFeet[Place].bOff = DeckFeet[Place].bOff || R.Plank != INDEX_NONE || FVector2D::Distance(R.Local, FVector2D(Places[Place].Local)) > 10.f;
	}
	else if (const int32 Hand = HandOf(U); Hand != INDEX_NONE)
	{
		Hands[Hand].Local = R.Local;
	}
	if (What == 1)
	{
		// off the foot of the gangplank: a unit of the ground again, walking on
		FVector Gate, Foot;
		PlankLocal(R.Plank, Gate, Foot);
		const FVector Out = Hull->GetComponentTransform().TransformVectorNoScale(Foot - Gate).GetSafeNormal2D();
		const FVector Ground = PlankFoot(R.Plank) + Out * 40.f;
		const FVector Vel = Out * R.Vel.Size();
		if (DeckLog() > 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s steps off the gangplank of %s (%s) at %s: ashore"), *U->GetDisplayName(), *GetName(), KindName(), *Ground.ToCompactString());
		}
		DeckDrop(U);
		Release(U, Ground, Out.Rotation().Yaw);
		U->GetCharacterMovement()->Velocity = Vel;      // (walking on as it was)
	}
	else if (What == 2)
	{
		RiderStepOver(Index, Over);
	}
}

bool AVLTroopShip::RiderStepOver(int32 Index, const FVector2D& Out)
{
	FRider& R = Riders[Index];
	AVLKing* U = R.Unit.Get();
	if (!U)
	{
		return false;
	}
	const FTransform& Xf = Hull->GetComponentTransform();
	const FVector Feet = DeckWorld(R.Local);
	const FVector Way = Xf.TransformVectorNoScale(FVector(Out, 0.f)).GetSafeNormal2D();
	const UVLFleet* Fleet = UVLFleet::Get(this);
	const UVLGrid* Grid = UVLGrid::Get(this);
	static const TArray<TWeakObjectPtr<AVLTroopShip>> NoShips;
	const TArray<TWeakObjectPtr<AVLTroopShip>>& Ships = Fleet ? Fleet->GetShips() : NoShips;
	for (const float Reach : { 70.f, 120.f, 170.f, 230.f, OverReach })
	{
		const FVector P = Feet + Way * Reach;
		// another ship's deck lying alongside (its walkable edge within OverReach of this one's: two hulls kept SideGap apart): into its frame
		for (const TWeakObjectPtr<AVLTroopShip>& S : Ships)
		{
			AVLTroopShip* Other = S.Get();
			if (!Other || Other == this || !Other->IsAfloat())
			{
				continue;
			}
			const FVector2D L = Other->DeckLocal(P);
			const FVector2D C = Other->DeckClamp(L, L);
			if (FVector2D::Distance(L, C) < 5.f && FMath::Abs(Other->DeckWorld(C).Z - Feet.Z) < 170.f)
			{
				const FString Name = U->GetDisplayName();
				const FVector2D From = R.Local;
				if (Other->RiderJoin(U, C))
				{
					if (DeckLog() > 0)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s steps from %s (at %s) onto the deck of %s (%s, team %d) at %s"), *Name, *GetName(), *From.ToString(), *Other->GetName(), Other->KindName(), Other->GetTeam(), *C.ToString());
					}
					return true;
				}
				return false;
			}
		}
		// ground (a pier, a quay, a beach): the path grid's land, 2.5 m under its feet at most, 0.7 m over
		const int32 Node = Grid && Grid->IsBuilt() ? Grid->NodeAt(FVector(P.X, P.Y, Feet.Z - 90.f), 160.f) : INDEX_NONE;
		if (Node != INDEX_NONE && Grid->IsMajor(Grid->RegionOf(Node)))
		{
			const FVector Ground = Grid->NodePos(Node);
			if (Ground.Z < Feet.Z + 70.f && Ground.Z > Feet.Z - 250.f && !Grid->Submerged(Ground))
			{
				if (DeckLog() > 0)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s steps over the side of %s (%s) onto the ground at %s (%.0f cm from the deck)"), *U->GetDisplayName(), *GetName(), KindName(), *Ground.ToCompactString(), Ground.Z - Feet.Z);
				}
				DeckDrop(U);
				Release(U, Ground, Way.Rotation().Yaw);
				return true;
			}
		}
	}
	static double LastNothing = -10.0;
	if (DeckLog() > 0 && FMath::Abs(GetWorld()->GetTimeSeconds() - LastNothing) > 2.0)
	{
		LastNothing = GetWorld()->GetTimeSeconds();
		UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s pushes against the side of %s (%s) at %s: no ground nor deck to step onto within %.1f m (the deck at z %.0f)"), *U->GetDisplayName(), *GetName(), KindName(), *R.Local.ToString(), OverReach / 100.f, Feet.Z);
	}
	return false;
}

bool AVLTroopShip::RiderJoin(AVLKing* Unit, const FVector2D& Local, int32 OnPlank, float OnPlankT)
{
	if (!Unit || !IsAfloat() || !HasAuthority())
	{
		return false;
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	const FVector At = GetActorLocation();
	if (DeckFeet.Num() != Places.Num())
	{
		DeckFeet.SetNum(Places.Num());
	}
	AVLTroopShip* Was = DeckOf(Unit);
	if (Unit->Team == Team)
	{
		// one of its side: a place of its own (a hero: the stern castle), off it where he stands
		int32 Place = PlaceOf(Unit);
		if (Place == INDEX_NONE)
		{
			Place = FreePlace(Unit);
		}
		if (Place == INDEX_NONE)
		{
			if (Battle)
			{
				Battle->PushAlertTo(Unit->Team, TEXT("No room aboard"), EVLAlert::Info, &At);
			}
			return false;
		}
		if (Was && Was != this)
		{
			Was->DeckDrop(Unit);
		}
		Places[Place].Unit = Unit;
		Places[Place].bAboard = true;
		DeckFeet[Place] = FFoot();
		DeckFeet[Place].bOff = true;
		DeckFeet[Place].Local = Local;
	}
	else
	{
		// a foe's: a boarder (it can be stormed: landed; there is room)
		if (!CanStorm() || StormRoom() <= 0)
		{
			if (Battle)
			{
				Battle->PushAlertTo(Unit->Team, CanStorm() ? TEXT("The boat is full: no room aboard to storm it") : TEXT("The boat is not landed: it cannot be boarded"), EVLAlert::Info, &At);
			}
			return false;
		}
		if (Was && Was != this)
		{
			Was->DeckDrop(Unit);
		}
		FHand H;
		H.Unit = Unit;
		H.Stage = 2;
		H.Local = Local;
		Hands.Add(H);
	}
	Unit->StopOrder();
	Unit->ClearQueue();
	Unit->PendingGarrison = nullptr;
	Unit->GarrisonIn = this;
	FRider R;
	R.Unit = Unit;
	R.Local = DeckClamp(Local, Local);
	R.Plank = OnPlank;
	R.PlankT = OnPlankT;
	R.Yaw = DeckYawOf(Unit);
	R.bRemote = !Unit->IsLocallyControlled();
	const FVector Vel = Hull->GetComponentTransform().InverseTransformVectorNoScale(Unit->GetVelocity());
	R.Vel = FVector2D(Vel);
	DeckEnter(Unit);
	Unit->GetCharacterMovement()->SetComponentTickEnabled(false);
	Riders.Add(R);
	FVector2D Over;
	RiderStep(Riders.Last(), Unit, FVector2D::ZeroVector, false, 0.f, Over);       // (put there now)
	if (DeckLog() > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s (team %d) comes onto %s (%s, team %d) %s at %s: in its frame (%s)"), *Unit->GetDisplayName(), Unit->Team, *GetName(), KindName(), Team,
			OnPlank != INDEX_NONE ? TEXT("by its gangplank") : (Was ? TEXT("from another deck") : TEXT("over the side")), *R.Local.ToString(), Unit->Team == Team ? TEXT("a place of its own") : TEXT("a boarder"));
	}
	return true;
}

// ------------------------------------------------------------------------------------------------ the camera

void AVLTroopShip::DeckCamera(float DYaw)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AVLKing* P = PC && PC->IsLocalController() ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	if (!P || P->IsDead() || P->GetAttachParentActor() != this)
	{
		return;
	}
	// it turns with the ship (the deck is the ground under him: W walks on toward the same part of it)
	if (P->IsHeroMode() && CVarDeckCamTurn.GetValueOnGameThread() != 0)
	{
		P->CamYaw += DYaw;
	}
	// and does not trail it (the boom's lag is in the world: under way it would hang metres astern)
	if (GLagUnit.Get() != P && P->Boom)
	{
		DeckCameraLet(GLagUnit.Get());
		GLagWas = P->Boom->bEnableCameraLag;
		P->Boom->bEnableCameraLag = false;
		GLagUnit = P;
	}
}

void AVLTroopShip::DeckCameraLet(AVLKing* Unit)
{
	if (Unit && Unit == GLagUnit.Get())
	{
		if (Unit->Boom)
		{
			Unit->Boom->bEnableCameraLag = GLagWas;
		}
		GLagUnit = nullptr;
	}
}

// (2026-12-02, the owner: the close hero camera sat inside the masts and the rigging while the hero walked a deck) The
// hull has no collision (the units stand on it by the deck frame), so the camera has boxes of its own: each kind's
// solid parts in its hull's own space, from its model script's plan (Tools/blender/assets/*.py, voxels of 12.5 cm):
// the hull under the main deck, the bulwarks, the castles and their battlements, the masts and the crow's nest or
// fighting top. Ropes, yards and sails have none. Nothing but the hero camera's arm looks at them (no collision
// channel: UVLHeroBoom asks KeepCameraOut), so units, clicks and arrows are as before.
namespace
{
	struct FCamBox
	{
		FVector Min, Max;
		bool bThin;         // a mast, a top: no nearer the hero than MinArm for it (he may stand hard by it)
	};

	TAutoConsoleVariable<int32> CVarDeckCamBoxes(TEXT("vl.Deck.CamBoxes"), 1,
		TEXT("1: the hero camera is kept out of the ships' masts, castles, bulwarks and hulls (their camera boxes, VLTroopShipDeckFrame.cpp). 0: it passes through them (as before 2026-12-02). 2: and the boxes are drawn"));

	void CamBoxesOf(uint8 Kind, TArray<FCamBox, TInlineAllocator<16>>& Out)
	{
		constexpr float V = 12.5f;
		auto Box = [&Out](float X0, float X1, float Y, float Z0, float Z1, bool bThin = false)
		{
			Out.Add({ FVector(X0 * V, -Y * V, Z0 * V), FVector(X1 * V, Y * V, Z1 * V), bThin });
		};
		auto Wall = [&Out](float X0, float X1, float YIn, float YOut, float Z0, float Z1)
		{
			Out.Add({ FVector(X0 * V, YIn * V, Z0 * V), FVector(X1 * V, YOut * V, Z1 * V), false });
			Out.Add({ FVector(X0 * V, -YOut * V, Z0 * V), FVector(X1 * V, -YIn * V, Z1 * V), false });
		};
		switch (Kind)
		{
		case 1:     // the galleon (galleon.py): a stern castle, a main mast and its top, a mizzen on the castle
			Box(-90, 90, 26, -9, 12);                   // the hull under the main deck
			Wall(-44, 86, 24, 26, 12, 20);              // the low bulwark and its railing
			Box(-90, -44, 26, 12, 34);                  // the stern castle
			Wall(-90, -44, 24, 26, 34, 39);             // its railing
			Box(-90, -88, 26, 34, 39);                  // ... at the transom
			Box(-46, -44, 26, 34, 39);                  // ... at its front
			Box(7, 15, 4, 12, 164, true);               // the main mast
			Box(2, 20, 9, 109, 120, true);              // its crow's nest
			Box(-73, -67, 3, 34, 113, true);            // the mizzen
			break;
		case 2:     // the Hulk (transport.py): a stern castle, one mast with a fighting top
			Box(-90, 88, 28, -9, 12);
			Wall(-52, 84, 26, 28, 12, 19);
			Box(-90, -52, 28, 12, 30);
			Wall(-90, -52, 26, 28, 30, 36);
			Box(-90, -88, 28, 30, 36);
			Box(-54, -52, 28, 30, 35);
			Box(3, 11, 4, 12, 120, true);
			Box(-4, 18, 11, 94, 106, true);
			break;
		case 3:     // the scout boat (scoutboat.py): an open deck, a cabin forward of its mast
			Box(-40, 42, 12, -6, 8);
			Wall(-40, 40, 10, 12, 8, 12);
			Box(12, 31, 9, 8, 17);                      // the cabin
			Box(6, 10, 2, 8, 81, true);                 // the mast
			break;
		default:    // the troop ship (troopship.py): a stern castle, a forecastle, one mast and its crow's nest
			Box(-88, 88, 24, -9, 12);
			Wall(-46, 58, 22, 24, 12, 19);
			Box(-88, -46, 24, 12, 30);
			Wall(-88, -46, 22, 24, 30, 36);
			Box(-88, -86, 24, 30, 36);
			Box(-48, -46, 24, 30, 35);                  // the stern castle's rail at its front
			Box(58, 86, 20, 12, 25);                    // the forecastle
			Wall(58, 84, 18, 20, 25, 31);
			Box(3, 11, 4, 12, 128, true);
			Box(-3, 17, 10, 98, 109, true);
			break;
		}
	}

	/** Where a ray (O + D t, t in 0..1) enters and leaves a box; false: it misses it. */
	bool RayBox(const FVector& O, const FVector& D, const FVector& Min, const FVector& Max, float& OutIn, float& OutOut)
	{
		float T0 = -1e9f, T1 = 1e9f;
		for (int32 a = 0; a < 3; ++a)
		{
			if (FMath::Abs(D[a]) < 1e-4f)
			{
				if (O[a] < Min[a] || O[a] > Max[a])
				{
					return false;
				}
				continue;
			}
			float A = (Min[a] - O[a]) / D[a], B = (Max[a] - O[a]) / D[a];
			if (A > B)
			{
				Swap(A, B);
			}
			T0 = FMath::Max(T0, A);
			T1 = FMath::Min(T1, B);
			if (T0 > T1)
			{
				return false;
			}
		}
		OutIn = T0;
		OutOut = T1;
		return true;
	}
}

bool AVLTroopShip::KeepCameraOut(const UObject* WorldContext, const FVector& Pivot, FVector& InOutEye, float& InOutArm, float& InOutLift, float& InOutSwing, float DeltaTime)
{
	const UVLFleet* Fleet = UVLFleet::Get(WorldContext);
	const float L = FVector::Dist(Pivot, InOutEye);
	const int32 Mode = CVarDeckCamBoxes.GetValueOnGameThread();
	auto Off = [&InOutArm, &InOutLift, &InOutSwing]()
	{
		InOutArm = -1.f;
		InOutLift = 0.f;
		InOutSwing = 0.f;
		return false;
	};
	if (!Fleet || Mode == 0 || L < 1.f)
	{
		return Off();
	}
	constexpr float Probe = 22.f;           // (the camera's own room: its near plane and a little)
	constexpr float MinArm = 140.f;         // (a mast nearer the hero than this is not come in front of: the eye stays out of it)
	// the ships near enough to matter, each with its boxes and its hull's transform (as it heaves and rolls now)
	struct FNearShip
	{
		FTransform Xf;
		TArray<FCamBox, TInlineAllocator<16>> Boxes;
	};
	TArray<FNearShip, TInlineAllocator<4>> Near;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		const AVLTroopShip* Ship = S.Get();
		if (Ship && Ship->Hull && FVector::DistSquared(Ship->GetActorLocation(), Pivot) <= FMath::Square(Ship->Plan().StemX - Ship->Plan().SternX + L))
		{
			FNearShip& N = Near.AddDefaulted_GetRef();
			N.Xf = Ship->Hull->GetComponentTransform();
			CamBoxesOf(Ship->ShipKind(), N.Boxes);
			if (Mode >= 2)
			{
				for (const FCamBox& B : N.Boxes)
				{
					DrawDebugBox(Ship->GetWorld(), N.Xf.TransformPosition((B.Min + B.Max) * 0.5f), (B.Max - B.Min) * 0.5f, N.Xf.GetRotation(), B.bThin ? FColor::Orange : FColor::Cyan, false, -1.f, 0, 1.5f);
				}
			}
		}
	}
	if (Near.Num() == 0)
	{
		return Off();
	}
	// how far along the arm to an eye the camera may be: to the first box in the way. A mast hard by the hero (nearer
	// than MinArm) is not come in front of: the eye only kept out of it (bBehind: it stands between them)
	auto ReachTo = [&Near, &Pivot, L](const FVector& Eye, bool& bBehind, float Margin)
	{
		float Reach = L, Inside = -1.f;
		bBehind = false;
		for (const FNearShip& N : Near)
		{
			const FVector O = N.Xf.InverseTransformPosition(Pivot);
			const FVector D = N.Xf.InverseTransformPosition(Eye) - O;
			for (const FCamBox& B : N.Boxes)
			{
				float TIn = 0.f, TOut = 0.f;
				if (!RayBox(O, D, B.Min - FVector(Probe + Margin), B.Max + FVector(Probe + Margin), TIn, TOut) || TIn < 0.f || TIn > 1.f)
				{
					continue;       // (clear of it, or the hero stands in it: the arm starts there)
				}
				if (B.bThin && TIn * L < MinArm)
				{
					bBehind = bBehind || TOut < 1.f;
					Inside = TOut < 1.f ? Inside : FMath::Max(Inside, TOut * L);
					continue;
				}
				Reach = FMath::Min(Reach, TIn * L);
			}
		}
		return (Inside > 0.f && Inside < Reach + 150.f && Reach >= L) ? Inside : Reach;
	};
	// the arm turned up by Up degrees (over a castle) and round by Round (past a mast), the same length
	const FVector Dir = (InOutEye - Pivot) / L;
	const FVector Flat = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
	const float Elev = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(Dir.Z), -1.f, 1.f)));
	auto Turned = [&Dir, &Flat, Elev](float Up, float Round)
	{
		if (Flat.IsNearlyZero())
		{
			return Dir;
		}
		const float E = FMath::DegreesToRadians(FMath::Min(Elev + Up, 70.f));
		const FVector H = Flat.RotateAngleAxis(Round, FVector::UpVector);
		return FVector(H * FMath::Cos(E) + FVector::UpVector * FMath::Sin(E));
	};
	// (whether the arm has to turn is judged with the boxes grown by Margin: it starts turning a moment before a mast or
	// a castle comes between, so the eye is seldom brought in with a jump)
	constexpr float Margin = 50.f;
	auto Clear = [&](float Up, float Round)
	{
		bool bBehind = false;
		return ReachTo(Pivot + Turned(Up, Round) * L, bBehind, Margin) >= 0.92f * L && !bBehind;
	};
	// something in the way of the arm (a castle, a bulwark, the hull, a mast) or the hero hidden behind a mast he stands
	// by: the least turn of the arm that shows him clear at its own length, the view turned onto him: up over it first,
	// else round it, the way it last went round first. Reached in a moment, eased back
	bool bBehind = false;
	const float Reach0 = ReachTo(InOutEye, bBehind, Margin);
	float WantLift = 0.f, WantSwing = 0.f;
	if ((Reach0 < 0.92f * L || bBehind) && !Flat.IsNearlyZero())
	{
		bool bFound = false;
		for (float Up = 8.f; Up <= 56.f && !bFound; Up += 8.f)
		{
			if (Clear(Up, 0.f))
			{
				WantLift = Up;
				bFound = true;
			}
		}
		const float First = InOutSwing < 0.f ? -1.f : 1.f;
		for (float Round = 10.f; Round <= 70.f && !bFound; Round += 10.f)
		{
			for (const float Side : { First, -First })
			{
				if (!bFound && Clear(0.f, Side * Round))
				{
					WantSwing = Side * Round;
					bFound = true;
				}
			}
		}
	}
	if (Mode >= 2)
	{
		static double LastLog = 0.0;
		if (FPlatformTime::Seconds() - LastLog > 0.5)
		{
			LastLog = FPlatformTime::Seconds();
			UE_LOG(LogSovereignRealms, Log, TEXT("deck camera: arm %.0f, elevation %.0f, clear to %.0f%s; turn up %.0f round %.0f (now %.0f, %.0f), held in to %.0f"), L, Elev, Reach0, bBehind ? TEXT(" (behind a mast)") : TEXT(""),
				WantLift, WantSwing, InOutLift, InOutSwing, InOutArm);
		}
	}
	InOutLift = FMath::FInterpConstantTo(InOutLift, WantLift, DeltaTime, WantLift > InOutLift ? 120.f : 60.f);
	InOutSwing = FMath::FInterpConstantTo(InOutSwing, WantSwing, DeltaTime, FMath::Abs(WantSwing) > FMath::Abs(InOutSwing) ? 140.f : 70.f);
	const bool bTurned = InOutLift > 0.01f || FMath::Abs(InOutSwing) > 0.01f;
	const FVector Way = bTurned ? Turned(InOutLift, InOutSwing) : Dir;
	const float Reach = ReachTo(Pivot + Way * L, bBehind, 0.f);
	// in at once (it never shows the inside of a mast or a castle), out again eased (no flicker where a mast's edge
	// grazes the arm while the deck rolls)
	float Arm = Reach;
	if (InOutArm >= 0.f && Reach > InOutArm)
	{
		Arm = FMath::FInterpTo(InOutArm, Reach, DeltaTime, 6.f);
		Arm = Reach - Arm < 2.f ? Reach : Arm;
	}
	InOutArm = FMath::Abs(Arm - L) < 0.5f ? -1.f : Arm;      // (-1: not held in; the arm's own length, zoomed or not, at once)
	if (InOutArm < 0.f && !bTurned)
	{
		return false;
	}
	InOutEye = Pivot + Way * Arm;
	return true;
}

void AVLTroopShip::DeckFrameSinking()
{
	for (int32 i = Riders.Num() - 1; i >= 0; --i)
	{
		if (AVLKing* U = Riders[i].Unit.Get())
		{
			U->GetCharacterMovement()->SetComponentTickEnabled(true);
		}
	}
	Riders.Reset();
	if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (AVLKing* P = Cast<AVLKing>(PC->GetPawn()); P && P->GetAttachParentActor() == this)
		{
			DeckCameraLet(P);
		}
	}
}

// ------------------------------------------------------------------------------------------------ multiplayer

void AVLTroopShip::NetRiderWish(AVLKing* Unit, const FVector2D& Wish, bool bRun, bool bJump)
{
	const int32 i = RiderOf(Unit);
	if (i == INDEX_NONE || Wish.ContainsNaN())
	{
		return;
	}
	FRider& R = Riders[i];
	R.bRemote = true;
	R.NetWish = Wish.GetClampedToMaxSize(1.f);
	R.bNetRun = bRun;
	R.bNetJump |= bJump;
	R.NetWishAt = GetWorld()->GetTimeSeconds();
}

void AVLPlayerController::ServerDeckWish_Implementation(AVLTroopShip* Ship, AVLKing* Unit, FVector2D Wish, bool bRun, bool bJump)
{
	if (Ship && IsValid(Ship) && Unit && IsValid(Unit) && Unit->GetController() == this && AVLTroopShip::DeckOf(Unit) == Ship)
	{
		Ship->NetRiderWish(Unit, Wish, bRun, bJump);
	}
}

void AVLTroopShip::NetTickOwnRider(AVLKing* Own, float Dt)
{
	FRider& R = NetOwnRider;
	const FVector Rel = Own->GetRootComponent()->GetRelativeLocation();
	const bool bHostWord = !Rel.Equals(R.Written, 0.5f);        // (the host's replicated pose came in since this game last put it)
	if (!Own->IsHeroMode() || Own->GetRootComponent()->GetAttachParent() != Hull)
	{
		// carried: where the host has it (its place, or walked home)
		R.Local = FVector2D(DeckFeetOf(Own));
		R.Vel = FVector2D::ZeroVector;
		R.Plank = INDEX_NONE;
		R.Written = Rel;
		Own->ConsumeMovementInputVector();
		return;
	}
	// walked here as its player steers it (the host walks it the same way from the stick sent it)
	const FVector In = Own->ConsumeMovementInputVector();
	const FVector2D Wish = FVector2D(Hull->GetComponentTransform().InverseTransformVectorNoScale(In)).GetClampedToMaxSize(1.f);
	const bool bJump = Own->bPressedJump;
	Own->bPressedJump = false;
	if (bHostWord)
	{
		// the host's word: taken when the two have parted by more than a stride, or it stands still and they differ
		const FVector2D Host = FVector2D(Rel - FVector(0.f, 0.f, Own->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f));
		const float Off = float(FVector2D::Distance(Host, R.Local));
		if (Off > 150.f || (Wish.IsNearlyZero() && R.Vel.IsNearlyZero(5.f) && Off > 15.f))
		{
			R.Local = Host;
			R.Plank = INDEX_NONE;
		}
	}
	R.Yaw = DeckYawOf(Own);
	FVector2D Over;
	RiderStep(R, Own, Wish, bJump, Dt, Over);           // (off the gangplank's foot, over the side: the host's to say)
	R.Written = Own->GetRootComponent()->GetRelativeLocation();
	const bool bRun = Own->GetCharacterMovement()->MaxWalkSpeed > Own->WalkSpeed + 1.f;
	NetWishSend -= Dt;
	if (NetWishSend <= 0.f || bJump || FVector2D::Distance(Wish, NetWishSent) > 0.05f)
	{
		if (AVLPlayerController* PC = VLNet::LocalController(this))
		{
			PC->ServerDeckWish(this, Own, Wish, bRun, bJump);
		}
		NetWishSend = 0.1f;
		NetWishSent = Wish;
	}
}

void AVLTroopShip::NetSmoothDeck(float Dt)
{
	// the joining game: its player's camera on this deck turns with the ship and does not trail it (as the host's)
	const float YawNow = GetActorRotation().Yaw;
	DeckCamera(bLastFrameYaw ? FMath::FindDeltaAngleDegrees(LastFrameYaw, YawNow) : 0.f);
	LastFrameYaw = YawNow;
	bLastFrameYaw = true;
	// those on its deck (attached to its hull: the host's attachment) are put by the host ten times a second; between
	// its words they are eased to it here, in the hull's own space, and their walk drawn from that
	const float Ease = 1.f - FMath::Exp(-12.f * Dt);
	const FTransform& Xf = Hull->GetComponentTransform();
	for (USceneComponent* Child : Hull->GetAttachChildren())
	{
		AVLKing* U = Child ? Cast<AVLKing>(Child->GetOwner()) : nullptr;
		if (!U || U->GetRootComponent() != Child || U->IsLocallyControlled())
		{
			continue;
		}
		FNetDeckSmooth* E = NetSmooth.FindByPredicate([U](const FNetDeckSmooth& S) { return S.Unit.Get() == U; });
		const FVector Rel = Child->GetRelativeLocation();
		const FRotator RelRot = Child->GetRelativeRotation();
		if (!E)
		{
			FNetDeckSmooth S;
			S.Unit = U;
			S.Shown = S.Target = S.Written = Rel;
			S.ShownRot = S.TargetRot = RelRot;
			NetSmooth.Add(S);
			continue;
		}
		if (!Rel.Equals(E->Written, 0.01f))
		{
			E->Target = Rel;            // (the host's new word)
			E->TargetRot = RelRot;
		}
		const FVector Was = E->Shown;
		E->Shown = FVector::DistSquared(E->Target, E->Shown) > FMath::Square(300.f) ? E->Target : FMath::Lerp(E->Shown, E->Target, Ease);
		E->ShownRot = FMath::RInterpTo(E->ShownRot, E->TargetRot, Dt, 12.f);
		Child->SetRelativeLocationAndRotation(E->Shown, E->ShownRot);
		E->Written = Child->GetRelativeLocation();
		if (Dt > 0.f && !U->IsDead())
		{
			U->GetCharacterMovement()->Velocity = Xf.TransformVectorNoScale((E->Shown - Was) / Dt);
		}
	}
	NetSmooth.RemoveAll([this](const FNetDeckSmooth& S) { return !S.Unit.IsValid() || S.Unit->GetRootComponent()->GetAttachParent() != Hull; });
}

// ------------------------------------------------------------------------------------------------ vl.Deck

void AVLTroopShip::DeckReport() const
{
	int32 InFrame = 0;
	for (const USceneComponent* C : Hull->GetAttachChildren())
	{
		InFrame += C && Cast<AVLKing>(C->GetOwner()) ? 1 : 0;
	}
	const FVector At = GetActorLocation();
	UE_LOG(LogSovereignRealms, Log, TEXT("deck: ship %s (%s, team %d) at %.0f,%.0f,%.0f yaw %.1f: %d in its frame, %d aboard, %d riders, %d hands, %d fallen; room %d; landed %d side %d, planks %d, can storm %d, main half %.0f"), *GetName(), KindName(), Team,
		At.X, At.Y, At.Z, GetActorRotation().Yaw, InFrame, NumAboard(), Riders.Num(), Hands.Num(), Fallen.Num(), StormRoom(), bLanded ? 1 : 0, LandSide, NumPlanks(), CanStorm() ? 1 : 0, DeckWalk().MainHalfY);
	for (int32 k = 0; k < NumPlanks(); ++k)
	{
		FVector Gate, Foot;
		if (PlankLocal(k, Gate, Foot))
		{
			const FVector W = PlankFoot(k);
			UE_LOG(LogSovereignRealms, Log, TEXT("deck: ship %s plank %d gate %.0f,%.0f,%.0f foot %.0f,%.0f,%.0f world foot %.0f,%.0f,%.0f"), *GetName(), k, Gate.X, Gate.Y, Gate.Z, Foot.X, Foot.Y, Foot.Z, W.X, W.Y, W.Z);
		}
	}
	for (const FRider& R : Riders)
	{
		if (const AVLKing* U = R.Unit.Get())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("deck: ship %s rider %s team %d local %.0f,%.0f yaw %.0f plank %d t %.0f hop %.0f vel %.0f remote %d"), *GetName(), *U->GetDisplayName(), U->Team, R.Local.X, R.Local.Y, R.Yaw, R.Plank, R.PlankT, R.Hop,
				R.Vel.Size(), R.bRemote ? 1 : 0);
		}
	}
	for (const FHand& H : Hands)
	{
		if (const AVLKing* U = H.Unit.Get())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("deck: ship %s hand %s team %d stage %d local %.0f,%.0f health %.0f"), *GetName(), *U->GetDisplayName(), U->Team, H.Stage, H.Local.X, H.Local.Y, U->GetHealth());
		}
	}
}

namespace
{
	struct FDeckTrack
	{
		TWeakObjectPtr<AVLKing> Unit;
		TWeakObjectPtr<AVLTroopShip> Ship;
		FString ShipName;
		bool bHas = false;
		FVector LastL = FVector::ZeroVector, FirstStillL = FVector::ZeroVector, LastCam = FVector::ZeroVector;
		FVector LastShip = FVector::ZeroVector;
		float LastShipYaw = 0.f;
		bool bFirstStill = false, bCam = false;
		int32 Frames = 0, Still = 0, CamFrames = 0;
		double SumStill = 0.0, MaxStill = 0.0, Drift = 0.0, MaxCam = 0.0, Travel = 0.0, Turned = 0.0;
		// (2026-12-07) the figure as drawn (its parts hang from it; the rig's late pass places it in the world), in the
		// ship's space: the capsule can ride exactly while what is seen of the unit does not
		FVector LastFig = FVector::ZeroVector, FirstStillFig = FVector::ZeroVector;
		bool bFigSeen = false;
		double SumFig = 0.0, MaxFig = 0.0, FigDrift = 0.0, SumEye = 0.0;
		int32 FigHops = 0, EyeFrames = 0, FigSeen = 0;      // (FigSeen: the frames it was drawn in; a unit out of view is not posed)
		FBox CamBox = FBox(ForceInit);
	};
	TArray<FDeckTrack> GTracks;
	double GTrackEnd = 0.0;
	bool GTrackVerbose = false;
	FDelegateHandle GTrackHandle;
	TWeakObjectPtr<UWorld> GTrackWorld;

	AVLTroopShip* ShipUnder(const AVLKing* U)
	{
		if (AVLTroopShip* Ship = AVLTroopShip::DeckOf(U))
		{
			return Ship;
		}
		return AVLTroopShip::Of(U);
	}

	void TrackReport(FDeckTrack& T)
	{
		const AVLKing* U = T.Unit.Get();
		UE_LOG(LogSovereignRealms, Log, TEXT("deck track: %s on %s: frames %d (standing %d), the ship went %.1f m and turned %.0f deg; feet in the ship's space while standing: max %.2f cm a frame (mean %.3f), drift %.2f cm; camera in the ship's space: %s"),
			U ? *U->GetDisplayName() : TEXT("(gone)"), *T.ShipName, T.Frames, T.Still, T.Travel / 100.0, T.Turned, T.MaxStill, T.Still > 0 ? T.SumStill / T.Still : 0.0, T.Drift,
			T.CamFrames > 0 ? *FString::Printf(TEXT("max %.2f cm a frame, spread %.1f cm (%d frames)"), T.MaxCam, T.CamBox.GetSize().Size(), T.CamFrames) : TEXT("-"));
		UE_LOG(LogSovereignRealms, Log, TEXT("deck track figure: %s on %s: standing %d frames, %d seen; the figure as drawn in the ship's space: max %.2f cm a frame (mean %.3f), drift %.2f cm, frames it moved over 1 cm %d; the camera %.0f m off"),
			U ? *U->GetDisplayName() : TEXT("(gone)"), *T.ShipName, T.Still, T.FigSeen, T.MaxFig, T.FigSeen > 0 ? T.SumFig / T.FigSeen : 0.0, T.FigDrift, T.FigHops, T.EyeFrames > 0 ? T.SumEye / T.EyeFrames / 100.0 : 0.0);
	}

	void TrackStop()
	{
		for (FDeckTrack& T : GTracks)
		{
			TrackReport(T);
		}
		GTracks.Reset();
		if (GTrackHandle.IsValid())
		{
			FWorldDelegates::OnWorldTickStart.Remove(GTrackHandle);
			GTrackHandle.Reset();
		}
	}

	void TrackTick(UWorld* World, ELevelTick, float)
	{
		if (World != GTrackWorld.Get())
		{
			return;
		}
		if (World->GetTimeSeconds() > GTrackEnd)
		{
			TrackStop();
			return;
		}
		const APlayerController* PC = World->GetFirstPlayerController();
		const AVLKing* Played = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
		for (FDeckTrack& T : GTracks)
		{
			const AVLKing* U = T.Unit.Get();
			AVLTroopShip* Ship = ShipUnder(U);
			if (!U || !Ship || U->IsDead())
			{
				T.bHas = false;
				continue;
			}
			if (Ship != T.Ship.Get())
			{
				T.Ship = Ship;
				T.ShipName = FString::Printf(TEXT("%s (%s)"), *Ship->GetName(), Ship->KindName());
				T.bHas = false;
				T.bFirstStill = false;
			}
			const FTransform Xf = Ship->Hull->GetComponentTransform();
			// (the body's middle: its feet are its middle less half its height along the world's up, which leans with
			// the deck's roll and pitch by a few cm)
			const FVector L = Xf.InverseTransformPosition(U->GetActorLocation());
			const FVector Fig = U->Figure ? Xf.InverseTransformPosition(U->Figure->GetComponentLocation()) : L;
			const FVector ShipAt = Ship->GetActorLocation();
			const float ShipYaw = Ship->GetActorRotation().Yaw;
			const bool bStill = U->GetCharacterMovement()->Velocity.Size() < 5.f;
			const bool bCam = U == Played && PC->PlayerCameraManager;
			const FVector Cam = bCam ? Xf.InverseTransformPosition(PC->PlayerCameraManager->GetCameraLocation()) : FVector::ZeroVector;
			if (T.bHas)
			{
				++T.Frames;
				T.Travel += FVector::Dist2D(ShipAt, T.LastShip);
				T.Turned += FMath::Abs(FMath::FindDeltaAngleDegrees(T.LastShipYaw, ShipYaw));
				const double D = FVector::Dist(L, T.LastL);
				if (bStill)
				{
					++T.Still;
					T.SumStill += D;
					T.MaxStill = FMath::Max(T.MaxStill, D);
					if (!T.bFirstStill)
					{
						T.bFirstStill = true;
						T.FirstStillL = L;
					}
					T.Drift = FMath::Max(T.Drift, double(FVector::Dist(L, T.FirstStillL)));
					// (only while it is drawn: the rig leaves a unit out of view where it was, and puts it right as it comes in)
					const double DF = FVector::Dist(Fig, T.LastFig);
					if (U->WasRecentlyRendered(0.05f) && T.bFigSeen)
					{
						++T.FigSeen;
						T.SumFig += DF;
						T.MaxFig = FMath::Max(T.MaxFig, DF);
						T.FigHops += DF > 1.0 ? 1 : 0;
					}
					if (PC && PC->PlayerCameraManager)
					{
						T.SumEye += FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), U->GetActorLocation());
						++T.EyeFrames;
					}
					if (T.FirstStillFig.IsZero())
					{
						T.FirstStillFig = Fig;
					}
					T.FigDrift = FMath::Max(T.FigDrift, double(FVector::Dist(Fig, T.FirstStillFig)));
				}
				else
				{
					T.bFirstStill = false;
					T.FirstStillFig = FVector::ZeroVector;
				}
				if (bCam && T.bCam)
				{
					++T.CamFrames;
					T.MaxCam = FMath::Max(T.MaxCam, double(FVector::Dist(Cam, T.LastCam)));
					T.CamBox += Cam;
				}
				if (GTrackVerbose)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("deck track f: %s t=%.3f ship=%.0f,%.0f yaw=%.2f local=%.2f,%.2f,%.2f d=%.3f still=%d cam=%.1f,%.1f,%.1f fig=%.2f,%.2f,%.2f"), *U->GetDisplayName(), World->GetTimeSeconds(), ShipAt.X, ShipAt.Y, ShipYaw,
						L.X, L.Y, L.Z, D, bStill ? 1 : 0, Cam.X, Cam.Y, Cam.Z, Fig.X, Fig.Y, Fig.Z);
				}
			}
			T.bHas = true;
			T.LastL = L;
			T.LastFig = Fig;
			T.bFigSeen = U->WasRecentlyRendered(0.05f);
			T.LastShip = ShipAt;
			T.LastShipYaw = ShipYaw;
			T.LastCam = Cam;
			T.bCam = bCam;
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdDeck(TEXT("vl.Deck"),
		TEXT("vl.Deck track [who] [seconds] [verbose] | stop | riders: the deck frame (VLTroopShipDeckFrame.cpp). track: who (a unit's name, '_' for a space; 'played' (default); 'aboard') is taken in its ship's own space every frame; at the end (or stop) how far it moved there while it stood, and the camera. riders: who is walked on which deck, where"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : TEXT("track");
			if (Verb == TEXT("stop"))
			{
				TrackStop();
				return;
			}
			if (!World)
			{
				return;
			}
			if (Verb == TEXT("riders") || Verb == TEXT("state"))
			{
				// where the played unit stands (and in which frame), every ship's riders and fallen
				const APlayerController* PC = World->GetFirstPlayerController();
				const AVLKing* Played = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
				if (Played)
				{
					const AVLTroopShip* On = AVLTroopShip::DeckOf(Played);
					const UCharacterMovementComponent* Move = Played->GetCharacterMovement();
					const FVector Feet = Played->GetFeet();
					const FVector Local = On ? On->DeckFeetOf(Played) : FVector::ZeroVector;
					UE_LOG(LogSovereignRealms, Log, TEXT("deck: played %s at %.0f,%.0f,%.0f yaw %.0f, hero view %d, on %s riding %d, local %.0f,%.0f,%.0f yaw %.0f, movement %d ticking %d, health %.0f, cam yaw %.1f"), *Played->GetDisplayName().Replace(TEXT(" "), TEXT("_")),
						Feet.X, Feet.Y, Feet.Z, Played->GetActorRotation().Yaw, Played->IsHeroMode() ? 1 : 0, On ? *On->GetName() : TEXT("ground"), On && On->IsRider(Played) ? 1 : 0, Local.X, Local.Y, Local.Z,
						On ? On->DeckYawOf(Played) : 0.f, int32(Move->MovementMode.GetValue()), Move->IsComponentTickEnabled() ? 1 : 0, Played->GetHealth(), PC->GetControlRotation().Yaw);
				}
				if (const UVLFleet* Fleet = UVLFleet::Get(World))
				{
					for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
					{
						if (const AVLTroopShip* Ship = S.Get())
						{
							Ship->DeckReport();
						}
					}
				}
				return;
			}
			if (Verb == TEXT("steer") && Args.Num() >= 4)
			{
				// steer DX DY Seconds [run] [world]: as if the walk keys were held toward that way: in the hull's own space of
				// the ship the played unit is on (DX to the bow, DY to starboard), or in the world (ashore, or 'world')
				const APlayerController* PC = World->GetFirstPlayerController();
				AVLKing* Played = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
				if (!Played)
				{
					return;
				}
				FVector Way(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), 0.f);
				const AVLTroopShip* On = AVLTroopShip::DeckOf(Played);
				if (On && !Args.ContainsByPredicate([](const FString& A) { return A.ToLower() == TEXT("world"); }))
				{
					Way = On->Hull->GetComponentTransform().TransformVectorNoScale(Way);
				}
				Way = Way.GetSafeNormal2D();
				const float Cam = PC->GetControlRotation().Yaw;
				const FVector Fwd(FMath::Cos(FMath::DegreesToRadians(Cam)), FMath::Sin(FMath::DegreesToRadians(Cam)), 0.f);
				const FVector Right(-Fwd.Y, Fwd.X, 0.f);
				const bool bRun = Args.ContainsByPredicate([](const FString& A) { return A.ToLower() == TEXT("run"); });
				Played->TestInput(float(FVector::DotProduct(Way, Fwd)), float(FVector::DotProduct(Way, Right)), FCString::Atof(*Args[3]), bRun);
				return;
			}
			if (Verb != TEXT("track"))
			{
				return;
			}
			TrackStop();
			const FString Who = Args.Num() > 1 ? Args[1] : TEXT("played");
			const float Seconds = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 20.f;
			GTrackVerbose = Args.Num() > 3 && Args[3].ToLower() == TEXT("verbose");
			const APlayerController* PC = World->GetFirstPlayerController();
			AVLKing* Played = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
			if (const UVLBattle* Battle = UVLBattle::Get(World))
			{
				for (AVLKing* U : Battle->AllUnits())
				{
					const bool bWant = Who.ToLower() == TEXT("played") ? U == Played : (Who.ToLower() == TEXT("aboard") ? ShipUnder(U) != nullptr : U->GetDisplayName().Equals(Who.Replace(TEXT("_"), TEXT(" ")), ESearchCase::IgnoreCase));
					if (U && U->IsAlive() && bWant)
					{
						FDeckTrack T;
						T.Unit = U;
						GTracks.Add(T);
					}
				}
			}
			if (Who.ToLower() == TEXT("played") && Played && GTracks.Num() == 0)
			{
				FDeckTrack T;
				T.Unit = Played;
				GTracks.Add(T);
			}
			GTrackWorld = World;
			GTrackEnd = World->GetTimeSeconds() + Seconds;
			GTrackHandle = FWorldDelegates::OnWorldTickStart.AddStatic(&TrackTick);
			UE_LOG(LogSovereignRealms, Log, TEXT("deck track: %d unit(s) for %.0f s"), GTracks.Num(), Seconds);
		}));
}
