#include "VLDevTools.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLConstruction.h"
#include "VLDock.h"
#include "VLDayNight.h"
#include "VLFog.h"
#include "VLKing.h"
#include "VLNet.h"
#include "VLTroopShip.h"
#include "VLSwordsmanCombat.h"
#include "VLArcherCombat.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const AVLGameState* DevDayState(const UObject* Context)
	{
		const UWorld* World = Context ? Context->GetWorld() : nullptr;
		return World ? World->GetGameState<AVLGameState>() : nullptr;
	}

	IConsoleVariable* DevCVar(const TCHAR* Name)
	{
		return IConsoleManager::Get().FindConsoleVariable(Name);
	}

	/** "1", "on", "yes": on; "0", "off", "no": off; nothing: Default. */
	bool DevOnOff(const TArray<FString>& Args, bool bDefault)
	{
		if (Args.Num() == 0)
		{
			return bDefault;
		}
		const FString& A = Args[0];
		return !(A == TEXT("0") || A.Equals(TEXT("off"), ESearchCase::IgnoreCase) || A.Equals(TEXT("no"), ESearchCase::IgnoreCase) || A.Equals(TEXT("false"), ESearchCase::IgnoreCase));
	}

	/** The panel's (and vl.Dev.Time's) times of day, seconds into the cycle of 1200 (vl.Time's words: VLDayNight.cpp). */
	bool DevTimeWord(const FString& Word, float& Out)
	{
		static const TPair<const TCHAR*, float> Words[] = {
			{ TEXT("dawn"), 12.f }, { TEXT("sunrise"), 0.f }, { TEXT("morning"), 120.f }, { TEXT("noon"), 300.f }, { TEXT("day"), 300.f },
			{ TEXT("golden"), 548.f }, { TEXT("goldenhour"), 548.f }, { TEXT("sunset"), 592.f }, { TEXT("dusk"), 606.f }, { TEXT("night"), 780.f }, { TEXT("midnight"), 900.f } };
		for (const auto& W : Words)
		{
			if (Word.Equals(W.Key, ESearchCase::IgnoreCase))
			{
				Out = W.Value;
				return true;
			}
		}
		return false;
	}

	UVLDevTools* DevFor(UWorld* World)
	{
		return UVLDevTools::Get(World);
	}

	// ---- vl.Dev.*: everything the panel does, from the console (Test Worlds only)
	FAutoConsoleCommandWithWorldAndArgs CmdDev(TEXT("vl.Dev"), TEXT("vl.Dev [0|1]: the Test World's dev tools panel (F10) shown / hidden (no argument: toggled)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->bPanelOpen = DevOnOff(Args, !Dev->bPanelOpen) && Dev->IsAvailable();
				UE_LOG(LogSovereignRealms, Log, TEXT("dev: panel %s%s"), Dev->bPanelOpen ? TEXT("open") : TEXT("closed"), Dev->IsAvailable() ? TEXT("") : TEXT(" (not a Test World)"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevTime(TEXT("vl.Dev.Time"), TEXT("vl.Dev.Time <dawn|noon|golden|dusk|night|seconds 0..1200>: jump to that time of day (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World); Dev && Args.Num() > 0)
			{
				float Seconds = 0.f;
				if (!DevTimeWord(Args[0], Seconds))
				{
					Seconds = FCString::Atof(*Args[0]);
				}
				Dev->SetTimeOfDay(Seconds);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevPause(TEXT("vl.Dev.TimePause"), TEXT("vl.Dev.TimePause [0|1]: the day's cycle held / running (no argument: toggled) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->SetTimePaused(DevOnOff(Args, !Dev->IsTimePaused()));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevSpeed(TEXT("vl.Dev.TimeSpeed"), TEXT("vl.Dev.TimeSpeed <x>: the day's cycle x times as fast (1, 10, 60) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World); Dev && Args.Num() > 0)
			{
				Dev->SetTimeSpeed(FCString::Atof(*Args[0]));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevGold(TEXT("vl.Dev.Gold"), TEXT("vl.Dev.Gold [N 1000]: gold for your side, past the stores (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->Give(EVLRes::Gold, Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1000);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevFood(TEXT("vl.Dev.Food"), TEXT("vl.Dev.Food [N 1000]: food for your side, past the stores (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->Give(EVLRes::Food, Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1000);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevInfinite(TEXT("vl.Dev.Infinite"), TEXT("vl.Dev.Infinite [0|1]: gold and food kept topped up (no argument: toggled) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->SetInfinite(DevOnOff(Args, !Dev->IsInfinite()));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevInstant(TEXT("vl.Dev.InstantBuild"), TEXT("vl.Dev.InstantBuild [0|1]: sites, upgrades, troops and ships finish at once (no argument: toggled) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->SetInstantBuild(DevOnOff(Args, !Dev->IsInstantBuild()));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevFinish(TEXT("vl.Dev.FinishAll"), TEXT("vl.Dev.FinishAll: every site, upgrade, training queue and ship order of your side finished now (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->FinishAllBuilds();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevFog(TEXT("vl.Dev.Fog"), TEXT("vl.Dev.Fog [0|1]: the fog of war on this Test World: Settings > Fog of war, the same switch (no argument: toggled)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->SetFog(DevOnOff(Args, !Dev->IsFogOn()));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevFootprints(TEXT("vl.Dev.Footprints"), TEXT("vl.Dev.Footprints: how many of each side's troops stand on a building's footprint (fields included; garrisons not counted). Read-only, any map"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const UVLBattle* Battle = UVLBattle::Get(World);
			const UVLConstruction* Construction = UVLConstruction::Get(World);
			if (!Battle || !Construction)
			{
				return;
			}
			for (int32 t = 0; t < 2; ++t)
			{
				TArray<AVLKing*> Units;
				Battle->GetUnits(t, Units, true);
				int32 On = 0;
				TMap<FString, int32> Where;
				int32 Fighting = 0, Walking = 0;
				FString Resting;
				for (AVLKing* U : Units)
				{
					const FVLBuildingState* B = nullptr;
					if (U && U->IsAlive() && !U->IsGarrisoned() && Construction->OnFootprint(U->GetFeet(), 0.f, &B))
					{
						++On;
						++Where.FindOrAdd(B ? FString::Printf(TEXT("%s of team %d"), *B->Name, B->Team) : FString(TEXT("?")));
						const UVLSwordsmanCombat* Sw = UVLSwordsmanCombat::For(U, false);
						const UVLArcherCombat* Ar = UVLArcherCombat::For(U, false);
						const bool bFight = (Sw && Sw->GetTarget()) || (Ar && Ar->GetTarget());
						Fighting += bFight ? 1 : 0;
						Walking += !bFight && U->IsOnOrder() ? 1 : 0;
						if (!bFight && !U->IsOnOrder() && Resting.Len() < 400)
						{
							Resting += FString::Printf(TEXT(" %s (%.0f %.0f)"), *U->GetDisplayName(), U->GetFeet().X, U->GetFeet().Y);
						}
					}
				}
				FString First;
				for (const TPair<FString, int32>& W : Where)
				{
					First += FString::Printf(TEXT("%s%d on the %s"), First.IsEmpty() ? TEXT(": ") : TEXT(", "), W.Value, *W.Key);
				}
				// (how far in: a troop at the field's fence is not one in the crops)
				float Deepest = 0.f;
				int32 Deep = 0;         // (more than 1.5 m in: in the crops, not against the fence outside)
				for (const AVLKing* U : Units)
				{
					if (!U || !U->IsAlive() || U->IsGarrisoned())
					{
						continue;
					}
					const FVector2D P(U->GetFeet());
					TArray<UVLConstruction::FFootprint> Prints;
					Construction->FootprintsIn(FBox2D(P, P), 0.f, Prints);
					float In = 0.f;
					for (const UVLConstruction::FFootprint& F : Prints)
					{
						const FVector2D L = (P - F.Centre).GetRotated(-F.Yaw);
						In = FMath::Max(In, FMath::Min(F.Half.X - FMath::Abs(L.X), F.Half.Y - FMath::Abs(L.Y)));
					}
					Deepest = FMath::Max(Deepest, In);
					Deep += In > 150.f ? 1 : 0;
				}
				if (On > 0)
				{
					First += FString::Printf(TEXT("; %d more than 1.5 m in, the deepest %.0f cm in from the edge; %d fighting, %d walking, %d at rest:%s"), Deep, Deepest, Fighting, Walking, On - Fighting - Walking, *Resting);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("dev: footprints: team %d has %d of %d troop(s) on a building's footprint%s"), t, On, Units.Num(), *First);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevControl(TEXT("vl.Dev.Control"), TEXT("vl.Dev.Control [player|enemy|both]: which side you command (no argument: the next, as F7) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				EVLControl Mode = EVLControl(((int32)Dev->GetControl() + 1) % 3);
				if (Args.Num() > 0)
				{
					const FString& A = Args[0];
					Mode = (A.StartsWith(TEXT("e"), ESearchCase::IgnoreCase) || A == TEXT("1")) ? EVLControl::Enemy
						: (A.StartsWith(TEXT("b"), ESearchCase::IgnoreCase) || A == TEXT("2")) ? EVLControl::Both : EVLControl::Player;
				}
				Dev->SetControl(Mode);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevEnemyAI(TEXT("vl.Dev.EnemyAIPause"), TEXT("vl.Dev.EnemyAIPause [0|1]: the enemy's commander held while you control its side (no argument: toggled) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->SetEnemyAIPaused(DevOnOff(Args, !Dev->IsEnemyAIPaused()));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevHeal(TEXT("vl.Dev.Heal"), TEXT("vl.Dev.Heal: heal & repair: every unit of your side back to full health, its buildings (the castle's corners too) and ships mended (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->HealAll();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDevUnstick(TEXT("vl.Dev.Unstick"), TEXT("vl.Dev.Unstick: the selected units (either side's; none: the unit you play) back to the last good point of their trail, their routes planned again (F8) (Test World)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UVLDevTools* Dev = DevFor(World))
			{
				Dev->UnstickSelected();
			}
		}));
}

UVLDevTools* UVLDevTools::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLDevTools>() : nullptr;
}

bool UVLDevTools::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLDevTools::Deinitialize()
{
	ApplyShipScale(false);          // (vl.Ship.BuildScale is the process's: put back as the map goes)
	Super::Deinitialize();
}

bool UVLDevTools::IsAvailable() const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	return Battle && Battle->IsTestWorld() && !Battle->IsNetGame();
}

bool UVLDevTools::IsPanelShown(const UObject* WorldContext)
{
	const UVLDevTools* Dev = Get(WorldContext);
	const UVLBattle* Battle = UVLBattle::Get(WorldContext);
	return Dev && Dev->bPanelOpen && Battle && Battle->GetState() != EVLMatch::Idle && Dev->IsAvailable();
}

bool UVLDevTools::Check(const TCHAR* What) const
{
	if (IsAvailable())
	{
		return true;
	}
	UE_LOG(LogSovereignRealms, Warning, TEXT("dev: %s refused: the dev tools are for Test Worlds only (New Game > Test Worlds), never a multiplayer match"), What);
	return false;
}

// ------------------------------------------------------------------------------------------------ time of day

void UVLDevTools::SetTimeOfDay(float Seconds)
{
	UVLDayNight* DN = UVLDayNight::Get(this);
	if (!Check(TEXT("time")) || !DN)
	{
		return;
	}
	DN->SetTime(Seconds);
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: time of day %.0f s of the cycle (0 sunrise, 300 noon, 600 sunset, 900 midnight)"), Seconds);
}

bool UVLDevTools::IsTimePaused() const
{
	const AVLGameState* State = DevDayState(this);
	return State && State->DayScale <= 0.f;
}

float UVLDevTools::GetTimeSpeed() const
{
	const AVLGameState* State = DevDayState(this);
	return !State ? 1.f : State->DayScale > 0.f ? State->DayScale : HeldSpeed;
}

void UVLDevTools::SetTimePaused(bool bPause)
{
	UVLDayNight* DN = UVLDayNight::Get(this);
	if (!Check(TEXT("time pause")) || !DN || bPause == IsTimePaused())
	{
		return;
	}
	if (bPause)
	{
		HeldSpeed = GetTimeSpeed();
		DN->SetScale(0.f);
	}
	else
	{
		DN->SetScale(FMath::Max(HeldSpeed, 0.01f));
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: the day's cycle %s (x%g)"), bPause ? TEXT("held") : TEXT("running"), HeldSpeed);
}

void UVLDevTools::SetTimeSpeed(float Speed)
{
	UVLDayNight* DN = UVLDayNight::Get(this);
	if (!Check(TEXT("time speed")) || !DN)
	{
		return;
	}
	HeldSpeed = FMath::Clamp(Speed, 0.01f, 600.f);
	DN->SetScale(HeldSpeed);
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: the day's cycle x%g"), HeldSpeed);
}

FString UVLDevTools::DescribeTime() const
{
	const UVLDayNight* DN = UVLDayNight::Get(this);
	if (!DN || !DN->IsRunning())
	{
		return TEXT("no sun on this map");
	}
	const float T = DN->GetTime();
	// (the cycle's 1200 s as a 24-hour clock: 0 sunrise is 6:00, 300 noon, 600 sunset 18:00, 900 midnight)
	const int32 Minutes = FMath::FloorToInt(FMath::Fmod(T / UVLDayNight::CycleSeconds * 24.f * 60.f + 6.f * 60.f, 24.f * 60.f));
	const TCHAR* Phase = T < 60.f ? TEXT("Dawn") : T < 240.f ? TEXT("Morning") : T < 360.f ? TEXT("Noon") : T < 520.f ? TEXT("Afternoon")
		: T < 590.f ? TEXT("Golden hour") : T < 660.f ? TEXT("Dusk") : T < 1140.f ? TEXT("Night") : TEXT("Dawn");
	return FString::Printf(TEXT("%s  %d:%02d"), Phase, Minutes / 60, Minutes % 60);
}

// ------------------------------------------------------------------------------------------------ resources

void UVLDevTools::Give(EVLRes Res, int32 Amount)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Check(TEXT("give")) || !Battle)
	{
		return;
	}
	const int32 Me = UVLBattle::Ctl();      // (the side the interface commands: dev control's)
	Battle->AddStock(Me, Res, Amount, true);
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: +%d %s: %d gold, %d food"), Amount, Res == EVLRes::Gold ? TEXT("gold") : TEXT("food"), Battle->GetStock(Me, EVLRes::Gold), Battle->GetStock(Me, EVLRes::Food));
}

void UVLDevTools::SetInfinite(bool bOn)
{
	if (!Check(TEXT("infinite resources")))
	{
		return;
	}
	bInfinite = bOn;
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: infinite resources %s"), bOn ? TEXT("on") : TEXT("off"));
}

// ------------------------------------------------------------------------------------------------ builds

void UVLDevTools::SetInstantBuild(bool bOn)
{
	if (!Check(TEXT("instant build")))
	{
		return;
	}
	bInstantBuild = bOn;
	ApplyShipScale(bOn);
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: instant build %s"), bOn ? TEXT("on") : TEXT("off"));
	if (bOn)
	{
		FinishNowStep(true);        // (what is under way now, too)
	}
}

int32 UVLDevTools::FinishAllBuilds()
{
	if (!Check(TEXT("finish all")))
	{
		return 0;
	}
	FlushFrames = 30;               // (the training queues let out one a tick, the harbours launch theirs)
	ApplyShipScale(true);
	return FinishNowStep(true);
}

int32 UVLDevTools::FinishNowStep(bool bLog)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* Construction = UVLConstruction::Get(this);
	if (!Battle || !Construction || !Battle->IsPlaying())
	{
		return 0;
	}
	// the sites (gathered first: finishing one changes the list's entries)
	TArray<TWeakObjectPtr<AActor>> Sites;
	int32 Upgrades = 0, Training = 0;
	for (FVLBuildingState& B : Battle->GetBuildingsMutable())
	{
		if (!UVLBattle::Commands(B.Team) || !B.IsAlive())      // (the sides the interface commands: dev control's)
		{
			continue;
		}
		if (B.IsSite())
		{
			Sites.Add(B.Actor);
			continue;
		}
		if (B.UpgradeLeft > 0.f)
		{
			B.UpgradeLeft = 0.f;    // (UVLBattle::TickUpgrades raises it this tick, with its alert)
			++Upgrades;
		}
		if (B.Queue.Num() > 0)
		{
			B.TrainClock = 1.0e6f;  // (UVLBattle's training tick lets the first out)
			++Training;
		}
	}
	int32 Finished = 0;
	for (const TWeakObjectPtr<AActor>& S : Sites)
	{
		Finished += (S.IsValid() && Construction->FinishNow(S.Get())) ? 1 : 0;
	}
	if (bLog || Finished > 0 || Upgrades > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("dev: finished %d site(s), %d upgrade(s); %d training queue(s) let out"), Finished, Upgrades, Training);
	}
	return Finished + Upgrades;
}

void UVLDevTools::ApplyShipScale(bool bInstant)
{
	IConsoleVariable* Scale = DevCVar(TEXT("vl.Ship.BuildScale"));
	if (!Scale)
	{
		return;
	}
	if (bInstant && !bShipScaleSet)
	{
		SavedShipScale = Scale->GetFloat();
		bShipScaleSet = true;
		Scale->Set(0.f, ECVF_SetByConsole);
	}
	else if (!bInstant && bShipScaleSet)
	{
		bShipScaleSet = false;
		Scale->Set(SavedShipScale, ECVF_SetByConsole);
	}
}

// ------------------------------------------------------------------------------------------------ the map

bool UVLDevTools::IsFogOn() const
{
	// (what the fog goes by, UVLFog::Tick: the setting and vl.Fog; the button shows it selected exactly when it is on)
	const IConsoleVariable* Fog = DevCVar(TEXT("vl.Fog"));
	return UVLFog::FogWantedHere(this) && (!Fog || Fog->GetInt() != 0);
}

void UVLDevTools::SetFog(bool bOn)
{
	if (!Check(TEXT("fog")))
	{
		return;
	}
	// the one fog setting, Settings > Fog of war (saved, as the Settings screen saves it): the button and the Settings
	// row are the same switch, on the Test World and in the battles that follow
	UVLFog::SetFogSetting(bOn);
	IConsoleVariable* Fog = DevCVar(TEXT("vl.Fog"));
	if (bOn && Fog && Fog->GetInt() == 0)
	{
		Fog->Set(1, ECVF_SetByConsole);      // (turned off from the console: the button turns it on for real)
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: fog of war %s"), bOn ? TEXT("on") : TEXT("off (the map revealed)"));
}

int32 UVLDevTools::HealAll()
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Check(TEXT("heal")) || !Battle)
	{
		return 0;
	}
	// (the sides the interface commands: dev control's)
	TArray<AVLKing*> Units;
	for (int32 t = 0; t < 2; ++t)
	{
		if (UVLBattle::Commands(t))
		{
			TArray<AVLKing*> Side;
			Battle->GetUnits(t, Side, false);
			Units.Append(Side);
		}
	}
	int32 Hurt = 0;
	for (AVLKing* U : Units)
	{
		if (U && U->IsAlive() && U->GetHealthFrac() < 1.f)
		{
			U->HealFull();
			++Hurt;
		}
	}
	// the buildings whole: their smoke and fire go out with it (UVLDestruction's states follow the health), a repair
	// under way ends (UVLConstruction's tick: nothing left to mend), the castle's corners whole with their archers up
	// (as at a new level: UVLBattle::TickCastleCorners). A site: the health its walls have so far
	int32 Mended = 0;
	for (FVLBuildingState& B : Battle->GetBuildingsMutable())
	{
		if (!UVLBattle::Commands(B.Team) || !B.IsAlive())
		{
			continue;
		}
		const float Whole = B.IsSite() ? B.MaxHealth * (VLBuild::StartHealth + (1.f - VLBuild::StartHealth) * B.Build) : B.MaxHealth;
		bool bDid = false;
		if (B.Health < Whole)
		{
			B.Health = Whole;
			bDid = true;
		}
		if (B.Kind == EVLBuilding::Castle && !B.IsSite())
		{
			bool bCorners = false;
			for (int32 i = 0; i < VLRules::MaxCorners; ++i)
			{
				bCorners |= B.bCornerDown[i] || B.bCornerRepair[i] || (B.CornerHealth[i] > 0.f && B.CornerHealth[i] < Battle->CornerMaxHealth(B));
			}
			if (bCorners)
			{
				B.CornerLevel = 0;
				bDid = true;
			}
		}
		Mended += bDid ? 1 : 0;
	}
	// the ships' hulls (as a harbour's repair: UVLHarbours::Repair)
	int32 Hulls = 0;
	if (const UVLFleet* Fleet = UVLFleet::Get(this))
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			AVLTroopShip* Ship = S.Get();
			if (Ship && UVLBattle::Commands(Ship->GetTeam()) && Ship->IsAfloat() && Ship->Health < Ship->GetMaxHealth())
			{
				Ship->Health = Ship->GetMaxHealth();
				Ship->ForceNetUpdate();
				++Hulls;
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: heal & repair: %d of %d unit(s) healed, %d building(s) and %d ship(s) mended"), Hurt, Units.Num(), Mended, Hulls);
	return Hurt + Mended + Hulls;
}

// ------------------------------------------------------------------------------------------------ the tick

void UVLDevTools::Tick(float DeltaSeconds)
{
	if (!IsAvailable())
	{
		bPanelOpen = false;
		if (UVLBattle::Control != EVLControl::Player)
		{
			UVLBattle::ResetControl();          // (never outside a single-player Test World)
		}
		return;
	}
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		SyncControlSide(Cast<AVLKing>(PC->GetPawn()));
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || !Battle->IsPlaying())
	{
		return;
	}
	if (bInfinite)
	{
		for (int32 Me = 0; Me < 2; ++Me)
		{
			if (!UVLBattle::Commands(Me))
			{
				continue;           // (the sides the interface commands: dev control's)
			}
			for (const EVLRes Res : { EVLRes::Gold, EVLRes::Food })
			{
				const int32 Want = FMath::Max(Battle->GetStorage(Me, Res), TopUpFloor);
				const int32 Have = Battle->GetStock(Me, Res);
				if (Have < Want)
				{
					Battle->AddStock(Me, Res, Want - Have, true);
				}
			}
		}
	}
	if (bInstantBuild || FlushFrames > 0)
	{
		FinishNowStep(false);
	}
	if (FlushFrames > 0 && --FlushFrames == 0 && !bInstantBuild)
	{
		ApplyShipScale(false);
	}
}

// ------------------------------------------------------------------------------------------------ control

const TCHAR* UVLDevTools::ControlName(EVLControl Mode)
{
	return Mode == EVLControl::Enemy ? TEXT("Enemy") : Mode == EVLControl::Both ? TEXT("Both") : TEXT("Player");
}

EVLControl UVLDevTools::GetControl() const
{
	return UVLBattle::Control;
}

bool UVLDevTools::IsEnemyAIPaused() const
{
	return UVLBattle::bDevAIPause;
}

int32 UVLDevTools::UnstickSelected()
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Check(TEXT("unstick")) || !Command)
	{
		return 0;
	}
	TArray<AVLKing*> Units;
	Command->GetSelection(Units);
	if (Units.Num() == 0)
	{
		// nothing selected: the unit you play
		const UWorld* World = GetWorld();
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (AVLKing* Played = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr; Played && Played->IsAlive())
		{
			Units.Add(Played);
		}
	}
	int32 Moved = 0, Left = 0;
	for (AVLKing* U : Units)
	{
		if (!U || U->IsGarrisoned() || AVLTroopShip::DeckOf(U))
		{
			++Left;
			continue;
		}
		Moved += U->UnstickNow(150.f, TEXT("dev Unstick")) ? 1 : 0;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: unstick: %d of %d unit(s) put back%s"), Moved, Units.Num(), Left > 0 ? *FString::Printf(TEXT(" (%d on a tower or a ship left be)"), Left) : TEXT(""));
	return Moved;
}

void UVLDevTools::SetControl(EVLControl Mode)
{
	if (!Check(TEXT("control")))
	{
		return;
	}
	const EVLControl Was = UVLBattle::Control;
	UVLBattle::Control = Mode;
	UVLBattle::ControlTeam = Mode == EVLControl::Enemy ? UVLBattle::Foe() : UVLBattle::Mine();
	if (Mode != Was)
	{
		UVLBattle::bDevAIPause = Mode == EVLControl::Enemy;      // (the owner's default: held on Enemy, running on Both)
	}
	// what was selected and may no longer be commanded is let go; an armed click, a patrol being drafted and a
	// building being placed go with it (they were for the other side)
	UVLCommand* Command = UVLCommand::Get(this);
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	AVLKing* Commander = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	if (Command)
	{
		TArray<AVLKing*> Sel;
		Command->GetSelection(Sel);
		Command->Select(Sel);           // (Select keeps only those the switch lets the interface command)
		Command->Arm(EVLArm::None);
		if (Command->IsPatrolDrafting())
		{
			Command->CancelPatrolDraft();
		}
	}
	if (UVLConstruction* Construction = UVLConstruction::Get(this))
	{
		Construction->CancelPlacement();
	}
	if (Commander && Commander->GetSelected() && !Cast<AVLKing>(Commander->GetSelected()))
	{
		const UVLBattle* Battle = UVLBattle::Get(this);
		const int32 T = Battle ? Battle->TeamOf(Commander->GetSelected()) : UVLBattle::Neutral;
		if ((T == UVLBattle::Player || T == UVLBattle::Enemy) && !UVLBattle::Commands(T) && Cast<AVLTroopShip>(Commander->GetSelected()))
		{
			Commander->SetSelected(nullptr);        // (a ship of the side let go; a building stays, shown read-only)
		}
	}
	if (Commander && Command && Command->NumSelected() > 0)
	{
		TArray<AVLKing*> Sel;
		Command->GetSelection(Sel);
		Commander->SetSelected(Sel[0]);
	}
	else if (Commander && Cast<AVLKing>(Commander->GetSelected()))
	{
		Commander->SetSelected(nullptr);
	}
	SyncControlSide(Commander);
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: control %s (the interface acts for team %d); the enemy's commander %s"), ControlName(Mode), UVLBattle::Ctl(),
		Mode == EVLControl::Player ? TEXT("runs") : (UVLBattle::bDevAIPause ? TEXT("held") : TEXT("runs")));
}

void UVLDevTools::SetEnemyAIPaused(bool bPause)
{
	if (!Check(TEXT("enemy AI pause")))
	{
		return;
	}
	UVLBattle::bDevAIPause = bPause;
	UE_LOG(LogSovereignRealms, Log, TEXT("dev: the enemy's commander %s while its side is controlled%s"), bPause ? TEXT("held") : TEXT("running"),
		UVLBattle::Control == EVLControl::Player ? TEXT(" (control is Player now: it runs)") : TEXT(""));
}

void UVLDevTools::SyncControlSide(const AVLKing* Commander) const
{
	if (UVLBattle::Control != EVLControl::Both)
	{
		return;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	const UVLCommand* Command = UVLCommand::Get(this);
	if (!Battle || !Command)
	{
		return;
	}
	int32 T = UVLBattle::Neutral;
	TArray<AVLKing*> Sel;
	Command->GetSelection(Sel);
	if (Sel.Num() > 0)
	{
		T = Sel[0]->Team;
	}
	else if (const AActor* S = Commander ? Commander->GetSelected() : nullptr)
	{
		T = Battle->TeamOf(S);
		if (T == UVLBattle::Neutral)
		{
			UVLHarbours* Harbours = UVLHarbours::Get(this);
			const int32 H = Harbours ? Harbours->IndexOf(S) : INDEX_NONE;
			T = H != INDEX_NONE ? Harbours->GetHarbours()[H].Team : UVLBattle::Neutral;
		}
	}
	if (T == UVLBattle::Player || T == UVLBattle::Enemy)
	{
		UVLBattle::ControlTeam = T;
	}
}
