// The Test World's dev tools (the owner, 2026-12-03): time of day, resources, instant builds, the fog, healing. Only in a
// Test World (New Game > TEST WORLDS, ?TestWorld=1: UVLBattle::IsTestWorld) and never in a multiplayer match. The HUD's
// panel (F10 or its DEV button, VLHUDDev.cpp) and the vl.Dev.* console commands both call this.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLDevTools.generated.h"

enum class EVLRes : uint8;
enum class EVLControl : uint8;
class AVLKing;

UCLASS()
class SOVEREIGNREALMS_API UVLDevTools : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLDevTools* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLDevTools, STATGROUP_Tickables); }

	/** The dev tools may be used here: a Test World, not a multiplayer match. */
	bool IsAvailable() const;
	/** The HUD's panel is open (F10, its DEV button, vl.Dev 0|1). */
	bool bPanelOpen = false;
	/** The panel is up in this world (open, a Test World, a match on): the hero view and first person free the pointer
	 *  for it and let its buttons take their clicks (AVLKing::UpdateCursorMode), as the menu does. */
	static bool IsPanelShown(const UObject* WorldContext);

	// ---- time of day (through UVLDayNight's SetTime / SetScale, as vl.Time)
	/** Jumps to that second of the day's cycle (0 sunrise, 300 noon, 600 sunset, 900 midnight). */
	void SetTimeOfDay(float Seconds);
	/** The cycle held (its speed kept for Resume) or running again. */
	void SetTimePaused(bool bPause);
	bool IsTimePaused() const;
	/** The cycle that many times as fast (1, 10, 60); it runs again if it was held. */
	void SetTimeSpeed(float Speed);
	/** The speed it runs at, or would run at once resumed. */
	float GetTimeSpeed() const;
	/** "Noon 5:00" style: the time of day for the panel. */
	FString DescribeTime() const;

	// ---- resources (the side the interface commands, UVLBattle::Ctl: the player's unless dev control says otherwise)
	void Give(EVLRes Res, int32 Amount);
	/** Gold and food kept at the full stores, at least TopUpFloor (each tick). */
	void SetInfinite(bool bOn);
	bool IsInfinite() const { return bInfinite; }
	static constexpr int32 TopUpFloor = 10000;

	// ---- builds (the sides the interface commands: UVLBattle::Commands)
	/** Every new site finishes as it is laid, an upgrade the moment it starts, troops and ships as they are ordered. */
	void SetInstantBuild(bool bOn);
	bool IsInstantBuild() const { return bInstantBuild; }
	/** Every site under construction finished now (UVLConstruction::FinishNow), every upgrade done, the training queues
	 *  and the harbours' orders emptied over the next frames. Returns the sites and upgrades finished. */
	int32 FinishAllBuilds();

	// ---- the map
	/** The fog of war on this Test World: Settings > Fog of war itself (UVLFog::SetFogSetting, saved), so the panel's
	 *  button and the Settings row are one switch; IsFogOn is whether the fog is on (the setting and vl.Fog). */
	void SetFog(bool bOn);
	bool IsFogOn() const;
	/** Heal & repair: every unit of the player's side back to full health, its buildings whole (their smoke and fire
	 *  out, the castle's corners and their archers back; a site to what its walls have so far) and its ships' hulls.
	 *  Returns how many were mended. */
	int32 HealAll();
	/** (2026-12-09) Unstick: the selected units (either side's; none selected: the unit you play) put back at once on
	 *  the last good point of their trail, 1.5 m or more from where they stand, their orders' routes planned again
	 *  (AVLKing::UnstickNow, VLKingStuck.cpp). Units on a tower or a ship are left be. F8, vl.Dev.Unstick. Returns how many moved. */
	int32 UnstickSelected();

	// ---- control (the owner, 2026-12-09: "control the enemy troops as well in dev mode, the buildings, make troops")
	/** Which side the interface commands (UVLBattle::Control): Player as ever; Enemy, the enemy's kingdom played as if
	 *  it were the player's (its units, buildings, gold and food, build menu, limits); Both, either side's (each order
	 *  to the unit's own side, the interface showing the selection's side). Its commander is held under Enemy and runs
	 *  under Both until SetEnemyAIPaused says otherwise. The selection keeps only what may still be commanded; Player
	 *  again is normal play (the commander runs). F7 cycles it, the panel's CONTROL row, vl.Dev.Control. */
	void SetControl(EVLControl Mode);
	EVLControl GetControl() const;
	static const TCHAR* ControlName(EVLControl Mode);
	/** The enemy's commander held while its side is controlled (no effect under Player). */
	void SetEnemyAIPaused(bool bPause);
	bool IsEnemyAIPaused() const;
	/** Under Both: the side the interface acts for (UVLBattle::Ctl) follows the selection: the first selected unit's,
	 *  else the selected building's, ship's or harbour's. The HUD calls it as it draws; the tick too. */
	void SyncControlSide(const AVLKing* Commander) const;

private:
	/** Says why not in the log (a refused console command) and returns false outside a Test World. */
	bool Check(const TCHAR* What) const;
	/** Sites and upgrades finished now; the training clocks run out. */
	int32 FinishNowStep(bool bLog);
	/** vl.Ship.BuildScale at 0 while builds are instant (or being flushed), put back after. */
	void ApplyShipScale(bool bInstant);

	bool bInfinite = false;
	bool bInstantBuild = false;
	/** Frames still to finish training and ship orders in after Finish all (a queue lets one out a tick). */
	int32 FlushFrames = 0;
	/** The cycle's speed while it is held, for Resume. */
	float HeldSpeed = 1.f;
	bool bShipScaleSet = false;
	float SavedShipScale = 1.f;
};
