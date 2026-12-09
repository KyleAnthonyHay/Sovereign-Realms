// The preview viewer (the owner, 2026-12-09: "add the different previews we made ... so we can view it ... change the
// camera perspective on those"). A level of New Game's PREVIEWS section (EVLMapKind::Preview, VLMaps.cpp) opens with
// ?Preview=1: no match is started (no kingdoms, no commander, no economy, no win or loss), King David is put away, the
// interface is only a small help panel (AVLHUD::DrawPreviewOverlay, VLHUDPreview.cpp), and this camera is the view:
//
//   the showcase   the level's own picture camera first: a reference scene's matched CineCamera (tag RefCam), else the
//                  postcard camera (tag Postcard, N's view in a match), else the first camera placed in the level, else
//                  a three-quarter view over the level's ground. Its vertical angle is kept on any window shape (the
//                  reference scenes' cameras are portrait). R comes back to it.
//   orbit          (the default) round a point on the ground: left drag orbits, right or middle drag pans, the wheel
//                  (or + / -) zooms; W A S D / the arrows pan, Q / E turn, Z / X tilt; the trackpad's pinch, twist and
//                  two-finger scroll as in the overview.
//   free fly       Tab: the pointer is hidden and the mouse looks round (the look speed and invert of Settings), W A S D
//                  fly where the view points, Space / E up, Ctrl / Q down, Shift four times as fast, the wheel the speed.
//                  Tab again: orbit round the point ahead.
//   both           [ / ] the field of view (10 to 120 degrees), T the time of day (as built, golden hour, dusk, night,
//                  dawn: UVLDayNight::SetTime, held there), H or F1 the help panel, Esc the menu (Resume, New Game,
//                  Settings, Back to menu, Quit).
//
// Nothing of a normal game changes: this is only on in a world opened with ?Preview=1. Console: vl.Preview (its state),
// vl.Preview showcase | orbit | fly | help | time | shot (the showcase with no panel, for the map pictures) | overlay 0|1,
// vl.Preview hold <forward> <right> <up> <turn> <tilt> <seconds> (as if keys were held: tests).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLPreview.generated.h"

class ACameraActor;
class APlayerController;

UCLASS()
class SOVEREIGNREALMS_API UVLPreview : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLPreview* Get(const UObject* WorldContext);
	/** That world was opened as a preview (?Preview=1). */
	static bool IsOn(const UObject* WorldContext);
	/** The options a preview's level is opened with: ?Preview=1, and this game's own game mode whatever the level's World
	 *  Settings say (the reference scenes are built with the engine's plain GameModeBase: without it they would have no
	 *  HUD, no menu and no King to put away). */
	static FString TravelOptions();

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLPreview, STATGROUP_Tickables); }

	bool IsActive() const { return bOn; }
	bool IsFlying() const { return bFly; }
	float GetFOV() const { return FOV; }
	/** Metres a second the free fly goes (Shift: four times). */
	float GetFlySpeed() const { return FlySpeed / 100.f; }
	/** The help panel's keys shown (H / F1); off, only its one line. */
	bool IsHelpShown() const { return bHelp; }
	void ToggleHelp() { bHelp = !bHelp; }
	/** No panel at all (vl.Preview shot / overlay 0: the map pictures). */
	bool IsOverlayHidden() const { return bNoOverlay; }
	/** The time of day held: "As built", "Golden hour" ... */
	const TCHAR* GetTimeName() const;
	/** Where the showcase view came from ("RefCam", "Postcard", "a camera", "the ground"). */
	const FString& GetShowcaseFrom() const { return ShowFrom; }

	/** Back to the showcase view (R). */
	void GoShowcase();
	/** Free fly on or off (Tab). */
	void SetFly(bool bOnNow);
	/** The next time of day (T). */
	void NextTime();
	void SetOverlayHidden(bool bHidden) { bNoOverlay = bHidden; }
	/** As if keys were held for a while (tests): forward / right / up in the free fly's sense (orbit: forward / right pan,
	 *  up raises the point), turn and tilt in degrees a second. */
	void TestHold(const FVector& Move, const FVector2D& Look, float Seconds);
	/** One line for the log: the mode, the eye, the view, the field of view. */
	FString Describe() const;

private:
	/** Once the player has a pawn: King David put away, the camera made, the showcase found and gone to. */
	void Setup(APlayerController* PC);
	void FindShowcase();
	void ReadInput(APlayerController* PC, float Dt);
	/** The camera put where the state says. */
	void Apply();
	/** The pointer hidden and held for the free fly's mouse look, or free (orbit, the menus). */
	void SetCaptured(APlayerController* PC, bool bCapture);
	/** The ground (or anything) straight ahead of the eye, within Max cm: its distance, or -1. */
	float DistanceAhead(const FVector& Eye, const FVector& Dir, float Max) const;
	FVector Eye() const;

	bool bOn = false;
	bool bSetUp = false;
	bool bFly = false;
	bool bHelp = true;
	bool bNoOverlay = false;
	bool bCaptured = false;

	// the view: Pitch / Yaw of the camera, looking at Focus from Dist away (the free fly moves both together)
	FVector Focus = FVector::ZeroVector;
	float Yaw = 0.f;
	float Pitch = -30.f;
	float Dist = 5000.f;
	float FOV = 60.f;
	float FlySpeed = 1500.f;            // cm/s

	// the showcase
	FVector ShowFocus = FVector::ZeroVector;
	float ShowYaw = 0.f, ShowPitch = -30.f, ShowDist = 5000.f, ShowFOV = 60.f;
	FString ShowFrom;

	int32 TimePreset = 0;

	// vl.Preview hold
	FVector TestMove = FVector::ZeroVector;
	FVector2D TestLook = FVector2D::ZeroVector;
	float TestLeft = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;
	TWeakObjectPtr<APlayerController> Player;
};
