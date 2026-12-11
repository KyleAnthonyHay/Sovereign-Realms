#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "VLNet.h"
#include "VLPlayerController.generated.h"

/**
 * Collects the Mac trackpad's gestures for AVLKing, which reads and clears them once a frame (TakeGestures):
 * two-finger scroll (it arrives as a gesture, not as mouse wheel clicks), pinch and rotate.
 */
UCLASS()
class SOVEREIGNREALMS_API AVLPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual bool InputGesture(const FInputDeviceId DeviceId, EGestureEvent GestureType, EGesturePhase GesturePhase, const FVector2D& GestureDelta,
		bool bIsDirectionInvertedFromDevice, const uint64 Timestamp) override;

	/** Since the last call: Scroll in points (x right, y down the screen as the content moves: it follows the OS
	 *  scrolling direction), Pinch (+ spreads the fingers: closer), Rotate (degrees, + anticlockwise). */
	void TakeGestures(FVector2D& OutScroll, float& OutPinch, float& OutRotate);

	// ---- multiplayer (VLNet.h). The joining player's game asks the host for everything its player does through these;
	// the host checks whose the units and buildings are (VLNet::TeamOf(this)) and then calls the same function the
	// single-player game calls. None of this is used in a single-player game.
	/** An order for units (UVLCommand's and UVLConstruction's order functions). */
	UFUNCTION(Server, Reliable)
	void ServerOrder(const FVLNetOrder& Order);

	/** Something asked of a building, or of the kingdom (train, upgrade, rally, cancel, demolish, turn ...). */
	UFUNCTION(Server, Reliable)
	void ServerBuilding(EVLNetBuildingAsk Ask, const FVLNetRef& Building, int32 Arg, const FString& Kind, const FVector& Ground);

	/** A building laid (UVLConstruction::PlaceBuilding): checked and paid for on the host. */
	UFUNCTION(Server, Reliable)
	void ServerPlace(uint8 Kind, const FVector& Location, float Yaw, const TArray<AVLKing*>& Builders, bool bQueue);

	/** The unit the joining player plays: a click of its sword (Kind < 0: the next of the combo), facing Yaw. */
	UFUNCTION(Server, Reliable)
	void ServerSwing(AVLKing* Unit, int32 Kind, bool bFace, float Yaw);

	/** ... its sword drawn or put away (F), and its pace (walking, running, or held to a cap). */
	UFUNCTION(Server, Reliable)
	void ServerSetArmed(AVLKing* Unit, bool bArmed);

	UFUNCTION(Server, Unreliable)
	void ServerSetPace(AVLKing* Unit, float MaxSpeed);

	/** ... and which view it is played in (the hero view: its player's hands; the overview: it takes orders). */
	UFUNCTION(Server, Reliable)
	void ServerSetHero(AVLKing* Unit, bool bHero);

	/** ... and the walk it was sent on (it walks it on its own machine: ClientFollowPath) is over, or dropped. */
	UFUNCTION(Server, Reliable)
	void ServerOrderDone(AVLKing* Unit, bool bArrived, bool bStopped);

	/** The joining player takes control of another of its own units (AVLKing::TakeControlOf: Enter, a double click,
	 *  the hero view's Tab back to the king ...): the host moves the possession, as in a single-player game. */
	UFUNCTION(Server, Reliable)
	void ServerTakeControl(AVLKing* Unit);

	/** The archer (Jonathan, the Spy) the joining player plays: its buttons and its aim, as they are on that machine
	 *  (UVLArcherCombat::TickHands runs on the host from these). Bits: 1 the draw button held, 2 a menu open, 4 command
	 *  mode, 8 Aim is valid. Clicks: a running count of the left button's presses (a lost packet loses none). From:
	 *  looking through his eyes, where his arrow leaves his view model's bow, from the unit (zero: from its hands). */
	UFUNCTION(Server, Unreliable)
	void ServerBowInput(AVLKing* Unit, uint8 Bits, uint8 Clicks, const FVector_NetQuantize10& Aim, const FVector_NetQuantize10& From);

	/** The troops that keep with the unit the joining player plays (its platoon, when it leads it: UVLCommand::NetTickGuard). */
	UFUNCTION(Server, Reliable)
	void ServerGuard(const TArray<AVLKing*>& Members);

	/** That player's platoons, as its game has them (whenever they change; Rally: the recruits' platoon, -1 none). */
	UFUNCTION(Server, Reliable)
	void ServerPlatoons(const TArray<FVLNetPlatoon>& Platoons, int8 Rally);

	/** Something asked of a troop ship of that player's own (AVLTroopShip: board, unload, sail, patrol, dock). */
	UFUNCTION(Server, Reliable)
	void ServerShip(class AVLTroopShip* Ship, uint8 Ask, const TArray<AVLKing*>& Units, const FVector& Point, bool bFlag);

	/** (2026-12-02) The stick of the unit that player walks on a ship's deck in the hero view, in the hull's own space
	 *  (the deck frame: AVLTroopShip::NetRiderWish, VLTroopShipDeckFrame.cpp, where this is done). Unreliable: sent on
	 *  every change and ten times a second, the next makes up for a lost one. */
	UFUNCTION(Server, Unreliable)
	void ServerDeckWish(class AVLTroopShip* Ship, AVLKing* Unit, FVector2D Wish, bool bRun, bool bJump);

	/** Something asked at that player's harbour (Ask 0: a new ship of the kind UVLHarbours::Offers()[Offer], 1: Ship
	 *  repaired, 2: the ship on order whose Id's low byte is Offer cancelled), the harbour by its hut or pier (a level actor: the same in both games). Done in VLDock.cpp (UVLHarbours::NetAsk). */
	UFUNCTION(Server, Reliable)
	void ServerHarbour(uint8 Ask, uint8 Offer, AActor* Harbour, class AVLTroopShip* Ship);

	/** The host is told the joining game has the level up and its unit in hand: the match can start. */
	UFUNCTION(Server, Reliable)
	void ServerReady();

	// the host tells the joining player what its own game cannot know
	UFUNCTION(Client, Reliable)
	void ClientAlert(const FString& Text, uint8 Kind, bool bHasAt, const FVector& At);

	UFUNCTION(Client, Unreliable)
	void ClientSound(FName Base, bool bAt, const FVector& At, float Volume, float Range);

	UFUNCTION(Client, Unreliable)
	void ClientPopup(const FVector& At, int32 Amount, bool bGold);

	UFUNCTION(Client, Unreliable)
	void ClientArrows(const TArray<FVLNetArrow>& Arrows);

	/** The unit the joining player plays was given a walk by the host (an order, a fight's approach): it walks it here,
	 *  where its movement is predicted; or the walk is taken back. */
	UFUNCTION(Client, Reliable)
	void ClientFollowPath(AVLKing* Unit, const TArray<FVector>& Points, bool bRun);

	UFUNCTION(Client, Reliable)
	void ClientStopOrder(AVLKing* Unit);

	/** A rock of the level was cleared on the host: it goes here too. */
	UFUNCTION(Client, Reliable)
	void ClientRockCleared(AActor* Rock);

	/** A tree of the forest was felled on the host (by where its trunk stood): it falls here too (VLTrees.h). */
	UFUNCTION(Client, Reliable)
	void ClientTreeCleared(FVector Foot);

	/** Back in a match after a dropped connection (with ClientRejoined): the trees Builders felled so far. */
	UFUNCTION(Client, Reliable)
	void ClientTreesRejoined(const TArray<FVector>& Felled);

	/** The match is over for this player without a castle falling (the host has left): back to the title, with Why. */
	UFUNCTION(Client, Reliable)
	void ClientMatchClosed(const FString& Why);

	/** The unit the joining player played has fallen: the host has handed the controls to their king; the overview
	 *  opens over their castle, At (AVLKing::ShowCastle). Sent after the possession, so it normally finds the king in
	 *  hand; if not yet, the king's PawnClientRestart takes it up (bCastlePending). */
	UFUNCTION(Client, Reliable)
	void ClientShowCastle(FVector_NetQuantize At, bool bKeepView);
	bool bCastlePending = false;
	FVector CastlePendingAt = FVector::ZeroVector;
	/** The joining game: where the overview looked as its unit fell in it (AVLKing::OnRep_Dead), kept for bKeepView. */
	bool bLostFocusValid = false;
	FVector LostFocus = FVector::ZeroVector;

	/**
	 * The joining player is back in a match under way after their connection dropped (AVLGameMode::IsRejoinPending):
	 * what their game cannot learn from the units and the building list. Stances: each platoon's (UVLCommand::MaxPlatoons;
	 * who is in which comes with the units, AVLKing::NetPlatoon); Rally: the recruits' platoon (-1 none); the rocks
	 * cleared so far and the work on those being cleared (UVLRocks::SaveTo).
	 */
	UFUNCTION(Client, Reliable)
	void ClientRejoined(const TArray<uint8>& Stances, int8 Rally, const TArray<FString>& RocksCleared, const TArray<FString>& RockWorkNames, const TArray<float>& RockWork);

	/** The joining player leaves the match on purpose (Quit to main menu, Quit game): the host keeps their side for a
	 *  rejoin as it does when a connection drops, and says they left rather than disconnected. */
	UFUNCTION(Server, Reliable)
	void ServerLeaving();

	/** Lightweight unreliable view report from remote client -> host (~5 Hz or immediately on zoom change) so server-side
	 *  simulation LOD (AVLKing::UpdateMoveLod) takes the union of ALL players' views and never degrades troops the joining
	 *  player is looking at or zooming in on. */
	UFUNCTION(Server, Unreliable)
	void ServerReportView(FVector_NetQuantize Eye, FVector_NetQuantizeNormal Forward, float TanHalfVFov);

	/** Called on the client from AVLKing::RigLateUpdate to report camera view changes to the host at low bandwidth. */
	void MaybeReportView(const FVector& Eye, const FVector& Forward, float TanHalfVFov);

	virtual void BeginPlay() override;
	/** The host, the other player's controller: their connection has gone. In a match under way their unit is kept
	 *  standing for a rejoin (AVLGameMode::KeepRemoteUnit), not destroyed with them. */
	virtual void PawnLeavingGame() override;
	bool bNetReady = false;
	/** The host: this player said it is leaving on purpose (ServerLeaving). */
	bool bLeftOnPurpose = false;
	/** The host: who this player is (AVLGameMode::JoinerIdentity), set as they log in: their seat is theirs alone. */
	FString NetIdentity;
	/** The host: arrows loosed this frame, sent to the joining player in one call (AVLGameState::Tick). */
	TArray<FVLNetArrow> ArrowsOut;
	/** The host: last reported camera view from this remote client (valid when WorldTime - NetViewTime < 5 s). */
	FVector NetViewEye = FVector::ZeroVector;
	FVector NetViewForward = FVector::ForwardVector;
	float NetViewTanHalfVFov = 0.7002f;
	double NetViewTime = -1000.0;

private:
	FVector2D Scroll = FVector2D::ZeroVector;
	float Pinch = 0.f;
	float Rotate = 0.f;
	double LastViewSentTime = -1000.0;
	FVector LastViewSentEye = FVector::ZeroVector;
	FVector LastViewSentFwd = FVector::ForwardVector;
	float LastViewSentTan = -1.f;
};
