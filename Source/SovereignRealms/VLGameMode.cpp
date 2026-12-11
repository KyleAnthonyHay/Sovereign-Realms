#include "VLGameMode.h"
#include "VLNet.h"
#include "VLOnline.h"
#include "VLTroop.h"
#include "VLMatchLog.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "VLHUD.h"
#include "VLTroop.h"
#include "VLGrid.h"
#include "VLCommand.h"
#include "VLBattle.h"
#include "VLSoundscape.h"
#include "VLGraphics.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "VLCharacterData.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "VLPlayerController.h"
#include "VLRocks.h"
#include "VLTrees.h"
#include "Engine/NetConnection.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/GameUserSettings.h"
#include "UnrealClient.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"
#include "Engine/GameViewportClient.h"
#include "TimerManager.h"

extern ENGINE_API float GAverageFPS;
extern ENGINE_API float GAverageMS;

namespace
{
	// vl.Record: a frame sequence at a fixed time step, with commands timed to its frames (for motion previews)
	struct FRecording
	{
		FString Name;
		int32 Frames = 0;
		int32 Index = 0;
		bool bActive = false;
		TArray<TPair<int32, FString>> At;
		TWeakObjectPtr<AWorldSettings> Settings;      // its frame-time limits are pinned to the step while recording
		float MinFrame = 0.f, MaxFrame = 0.f;
	};
	FRecording GRecording;

	void StopRecording()
	{
		if (GRecording.bActive)
		{
			if (AWorldSettings* WS = GRecording.Settings.Get())
			{
				WS->MinUndilatedFrameTime = GRecording.MinFrame;
				WS->MaxUndilatedFrameTime = GRecording.MaxFrame;
			}
			GRecording.bActive = false;
			GRecording.At.Reset();
			UE_LOG(LogSovereignRealms, Log, TEXT("recorded %d frames of %s"), GRecording.Index, *GRecording.Name);
		}
	}

	AVLKing* FindKing(UWorld* World)
	{
		return World ? Cast<AVLKing>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
	}

	float Arg(const TArray<FString>& Args, int32 Index, float Default)
	{
		return Args.IsValidIndex(Index) ? FCString::Atof(*Args[Index]) : Default;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdShot(TEXT("vl.Shot"), TEXT("vl.Shot <name> [ui]: save the view to Saved/Screenshots/VL/<name>.png (ui: with the interface, as the window shows it)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			const FString Name = Args.Num() > 0 ? Args[0] : TEXT("shot");
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/VL") / (Name + TEXT(".png")));
			IFileManager::Get().Delete(*Path);
			FScreenshotRequest::RequestScreenshot(Path, Args.Num() > 1 && Args[1] == TEXT("ui"), false);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdView(TEXT("vl.View"), TEXT("vl.View follow | postcard | free X Y Z Pitch Yaw [FOV]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AVLKing* King = FindKing(World);
			if (!King || Args.Num() == 0)
			{
				return;
			}
			if (Args[0] == TEXT("postcard"))
			{
				King->SetView(1, 0.f);
			}
			else if (Args[0] == TEXT("free") && Args.Num() >= 6)
			{
				King->SetFreeCamera(FVector(Arg(Args, 1, 0), Arg(Args, 2, 0), Arg(Args, 3, 0)), FRotator(Arg(Args, 4, 0), Arg(Args, 5, 0), 0.f), Arg(Args, 6, 50.f));
			}
			else
			{
				King->SetView(0, 0.f);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdTeleport(TEXT("vl.Teleport"), TEXT("vl.Teleport X Y Z [Yaw]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->SetActorLocationAndRotation(FVector(Arg(Args, 0, 0), Arg(Args, 1, 0), Arg(Args, 2, 300)), FRotator(0.f, Arg(Args, 3, King->GetActorRotation().Yaw), 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdWalk(TEXT("vl.Walk"), TEXT("vl.Walk X Y [run]: the king walks there by himself"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->WalkTo(FVector2D(Arg(Args, 0, 0), Arg(Args, 1, 0)), Args.Num() > 2);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMove(TEXT("vl.Move"), TEXT("vl.Move Forward Right Seconds [run]: as if the walk keys (and Shift) were held"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->TestInput(Arg(Args, 0, 1), Arg(Args, 1, 0), Arg(Args, 2, 2), Args.Num() > 3);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDraw(TEXT("vl.Draw"), TEXT("vl.Draw 0|1: sheathe / draw the sword"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->SetArmed(Arg(Args, 0, 1) > 0.5f);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdAttack(TEXT("vl.Attack"), TEXT("vl.Attack [1|2|3]: a click (draws first if need be; in the battle stance the next swing of the combo), or that swing: 1 side slash, 2 diagonal cut, 3 rising cut"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->Attack(Args.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Args[0]) - 1, 0, 2) : -1);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdCamLag(TEXT("vl.CamLag"), TEXT("vl.CamLag 0|1: the follow camera keeps him dead centre / trails him as usual"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->SetCameraLag(Arg(Args, 0, 1) > 0.5f);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdJump(TEXT("vl.Jump"), TEXT("as if Space were pressed"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->Jump();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHurt(TEXT("vl.Hurt"), TEXT("vl.Hurt [Amount]: the king takes damage (white flash, a held pose)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->ReceiveDamage(Arg(Args, 0, 10.f));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHitTune(TEXT("vl.HitTune"), TEXT("vl.HitTune PauseSeconds [FlashSeconds [FlashStrength]]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->HitPauseSeconds = Arg(Args, 0, King->HitPauseSeconds);
				King->HitFlashSeconds = Arg(Args, 1, King->HitFlashSeconds);
				King->HitFlashStrength = Arg(Args, 2, King->HitFlashStrength);
				UE_LOG(LogSovereignRealms, Log, TEXT("hit: pause %.3f s, flash %.3f s at %.2f"), King->HitPauseSeconds, King->HitFlashSeconds, King->HitFlashStrength);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdRecord(TEXT("vl.Record"), TEXT("vl.Record Name Frames [Fps]: save Frames screenshots Saved/Screenshots/VL/Name_000.png .. at a fixed time step (default 30 a second)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2 || !World || !World->GetWorldSettings())
			{
				return;
			}
			StopRecording();                    // (the commands queued with vl.At stay: they were given for this recording)
			GRecording.Name = Args[0];
			GRecording.Frames = FMath::Clamp(FCString::Atoi(*Args[1]), 1, 2000);
			GRecording.Index = 0;
			GRecording.bActive = true;
			// every frame is one step of game time, however long it really took: the world clamps its frame time to this
			AWorldSettings* WS = World->GetWorldSettings();
			GRecording.Settings = WS;
			GRecording.MinFrame = WS->MinUndilatedFrameTime;
			GRecording.MaxFrame = WS->MaxUndilatedFrameTime;
			WS->MinUndilatedFrameTime = WS->MaxUndilatedFrameTime = 1.f / FMath::Clamp(Arg(Args, 2, 30.f), 5.f, 240.f);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdAt(TEXT("vl.At"), TEXT("vl.At Frame <command>: run a command when the recording reaches that frame"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			if (Args.Num() >= 2)
			{
				TArray<FString> Rest(Args);
				Rest.RemoveAt(0);
				GRecording.At.Emplace(FCString::Atoi(*Args[0]), FString::Join(Rest, TEXT(" ")));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMode(TEXT("vl.Mode"), TEXT("vl.Mode hero|overview"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->SetHeroMode(Args.Num() == 0 || Args[0] != TEXT("overview"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdSelect(TEXT("vl.Select"), TEXT("vl.Select king|<building name>|none"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->SelectByName(Args.Num() ? FString::Join(Args, TEXT(" ")) : FString());
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdTrain(TEXT("vl.Train"), TEXT("vl.Train <building name> [count]: queue troops there (Barracks: swordsmen, Archery Range: archers)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AVLGameMode* GM = AVLGameMode::Local(World);
			if (!GM || Args.Num() == 0)
			{
				return;
			}
			int32 Count = 1;
			TArray<FString> Words(Args);
			if (Words.Num() > 1 && Words.Last().IsNumeric())
			{
				Count = FCString::Atoi(*Words.Last());
				Words.Pop();
			}
			const FName Tag(*(TEXT("Name:") + FString::Join(Words, TEXT(" "))));
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->ActorHasTag(Tag))
				{
					for (int32 i = 0; i < Count; ++i)
					{
						GM->Train(*It);
					}
					return;
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdTakeControl(TEXT("vl.Control"), TEXT("vl.Control king|<unit name>: take control of one of the player's units"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AVLKing* Me = FindKing(World);
			if (!Me)
			{
				return;
			}
			const FString Name = (Args.Num() ? FString::Join(Args, TEXT(" ")) : FString(TEXT("king"))).Replace(TEXT("_"), TEXT(" "));
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				if (It->Team != UVLBattle::Mine() || It->IsDead())
				{
					continue;       // never the enemy's
				}
				if (Name.Equals(TEXT("king"), ESearchCase::IgnoreCase) ? !It->IsTroop() : It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
				{
					Me->TakeControlOf(*It);
					return;
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMenu(TEXT("vl.Menu"), TEXT("vl.Menu 0|1|main|new|multiplayer|load|save|pause|settings|controls|end|leave|yes: close the menu / the pause menu / that screen; leave: the pause menu's Leave question; yes: answer the question that is up"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
			{
				if (AVLHUD* HUD = Cast<AVLHUD>(PC->GetHUD()))
				{
					const FString W = Args.Num() ? Args[0].ToLower() : FString(TEXT("1"));
					if (W == TEXT("leave") || W == TEXT("yes"))
					{
						W == TEXT("leave") ? HUD->TestAskLeave() : HUD->TestConfirm();
						return;
					}
					const EVLScreen Screen = W == TEXT("main") ? EVLScreen::Main : W == TEXT("new") ? EVLScreen::NewGame : W == TEXT("settings") ? EVLScreen::Settings
						: W == TEXT("end") ? EVLScreen::End : W == TEXT("controls") ? EVLScreen::Controls : W == TEXT("stats") ? EVLScreen::Stats
						: W == TEXT("multiplayer") ? EVLScreen::Multiplayer : W == TEXT("load") ? EVLScreen::LoadGame : W == TEXT("save") ? EVLScreen::SaveGame
						: (W == TEXT("0") ? EVLScreen::None : EVLScreen::Pause);
					HUD->SetScreen(Screen);
					UE_LOG(LogSovereignRealms, Log, TEXT("menu: screen %d"), int32(Screen));
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdRestart(TEXT("vl.Restart"), TEXT("vl.Restart [0|1|2]: this map again with a new match (difficulty: this one's)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UVLBattle* Battle = UVLBattle::Get(World);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			const AVLHUD* HUD = PC ? Cast<AVLHUD>(PC->GetHUD()) : nullptr;
			if (HUD)
			{
				AVLHUD::OpenMatch(World, HUD->CurrentMap(), Args.Num() ? FCString::Atoi(*Args[0]) : (Battle ? Battle->GetDifficulty() : 1), HUD->CurrentDev());
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdOrbit(TEXT("vl.Orbit"), TEXT("vl.Orbit Yaw Pitch Distance: aim the follow camera"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->SetOrbit(Arg(Args, 0, 0), Arg(Args, 1, -20), Arg(Args, 2, 520));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdPerf(TEXT("vl.Perf"), TEXT("log the smoothed frame rate"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld*)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("perf: %.1f fps, %.2f ms | game %.2f ms, draw %.2f ms, gpu %.2f ms"), GAverageFPS, GAverageMS,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdWhere(TEXT("vl.Where"), TEXT("log the king's position"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("King at %s yaw %.0f speed %.0f"), *King->GetActorLocation().ToString(), King->GetActorRotation().Yaw, King->GetVelocity().Size2D());
			}
		}));

	// ---- orders, platoons, the tower: for tests (Tools/pie.py run "...")
	void FindUnits(UWorld* World, const FString& Who, TArray<AVLKing*>& Out)
	{
		Out.Reset();
		UVLCommand* Command = UVLCommand::Get(World);
		if (Who.Equals(TEXT("selection"), ESearchCase::IgnoreCase) || Who.Equals(TEXT("sel"), ESearchCase::IgnoreCase))
		{
			if (Command)
			{
				Command->GetSelection(Out);
			}
			return;
		}
		const FString Name = Who.Replace(TEXT("_"), TEXT(" "));
		for (TActorIterator<AVLKing> It(World); It; ++It)
		{
			const bool bKing = !It->IsTroop();
			if (It->IsDead() || It->bAmbient)       // (the farms' hands: vl.Farmhands)
			{
				continue;
			}
			if (Who.Equals(TEXT("enemy"), ESearchCase::IgnoreCase))
			{
				if (It->Team != UVLBattle::Mine())
				{
					Out.Add(*It);
				}
				continue;
			}
			if (It->Team != UVLBattle::Mine() && !It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
			{
				continue;       // (the group words mean the player's own units)
			}
			if (Who.Equals(TEXT("all"), ESearchCase::IgnoreCase)
				|| (Who.Equals(TEXT("troops"), ESearchCase::IgnoreCase) && !bKing)
				|| (Who.Equals(TEXT("king"), ESearchCase::IgnoreCase) && bKing)
				|| (Who.Equals(TEXT("archers"), ESearchCase::IgnoreCase) && It->GetKind() == TEXT("Archer"))
				|| (Who.Equals(TEXT("swordsmen"), ESearchCase::IgnoreCase) && It->GetKind() == TEXT("Swordsman"))
				|| It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
			{
				Out.Add(*It);
			}
		}
		Out.Sort([](const AVLKing& A, const AVLKing& B) { return A.GetDisplayName() < B.GetDisplayName(); });
	}

	AActor* FindBuilding(UWorld* World, const FString& Name)
	{
		const FName Tag(*(TEXT("Name:") + Name.Replace(TEXT("_"), TEXT(" "))));
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(Tag))
			{
				return *It;
			}
		}
		return nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdOrder(TEXT("vl.Order"), TEXT("vl.Order <who> X Y [Z] [run] [click] [shift]: an order as a right click gives it (click: through the king's own right click, AVLKing::OrderOn: the order stack, the snap to the map's ground; shift: a Shift + right click, on the end of their queue). who: selection | all | troops | king | archers | swordsmen | a name (Swordsman_2)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](TArray<FString> Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			const bool bShift = Args.RemoveAll([](const FString& A) { return A.Equals(TEXT("shift"), ESearchCase::IgnoreCase); }) > 0;
			const bool bClick = Args.RemoveAll([](const FString& A) { return A.Equals(TEXT("click"), ESearchCase::IgnoreCase); }) > 0 || bShift;
			if (!Command || Args.Num() < 3)
			{
				return;
			}
			TArray<AVLKing*> Units;
			FindUnits(World, Args[0], Units);
			const bool bRun = Args.Last().Equals(TEXT("run"), ESearchCase::IgnoreCase);
			const bool bHasZ = Args.Num() > 3 && Args[3].IsNumeric();
			FVector Ground(Arg(Args, 1, 0), Arg(Args, 2, 0), bHasZ ? Arg(Args, 3, 0) : 0.f);
			if (!bHasZ)
			{
				// the ground under that point, as the mouse would find it
				FHitResult Hit;
				FCollisionQueryParams Params(TEXT("OrderGround"), false);
				for (TActorIterator<APawn> It(World); It; ++It)
				{
					Params.AddIgnoredActor(*It);
				}
				if (World->LineTraceSingleByChannel(Hit, Ground + FVector(0.f, 0.f, 6000.f), Ground - FVector(0.f, 0.f, 3000.f), ECC_Visibility, Params))
				{
					Ground = Hit.ImpactPoint;
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("order: %d unit(s) to %s in %s%s"), Units.Num(), *Ground.ToCompactString(), UVLCommand::FormationName(Command->SelectionFormation()), bClick ? TEXT(" (as a right click)") : TEXT(""));
			if (bClick)
			{
				for (TActorIterator<AVLKing> It(World); It; ++It)
				{
					if (Cast<APlayerController>(It->GetController()))
					{
						It->OrderOn(Units, nullptr, Ground, bRun, bShift);
						return;
					}
				}
			}
			Command->OrderMove(Units, Ground, bRun, Units.Num() > 1 ? Command->SelectionFormation() : EVLFormation::Line);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdSelectUnits(TEXT("vl.SelectUnits"), TEXT("vl.SelectUnits <who> [add]: all | troops | king | archers | swordsmen | a name | none"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			if (!Command || Args.Num() == 0)
			{
				return;
			}
			TArray<AVLKing*> Units;
			FindUnits(World, Args[0], Units);
			Command->Select(Units, Args.Num() > 1);
			UE_LOG(LogSovereignRealms, Log, TEXT("selected %d unit(s)"), Command->NumSelected());
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdFormation(TEXT("vl.Formation"), TEXT("vl.Formation smart|line|column|wedge|square|loose: the formation of the selection (of its platoon, if it is one); they form up in it at once"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLCommand* Command = UVLCommand::Get(World))
			{
				if (Args.Num() > 0)
				{
					Command->SetFormationByName(Args[0]);
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdPlatoon(TEXT("vl.Platoon"), TEXT("vl.Platoon assign|add|select|recruits N: platoon N (1..6) from / with the selection; recruits: new troops join it (the panel's flag; 0: none)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			if (!Command || Args.Num() < 2)
			{
				return;
			}
			const int32 Index = FCString::Atoi(*Args[1]) - 1;
			TArray<AVLKing*> Units;
			Command->GetSelection(Units);
			if (Args[0] == TEXT("assign"))
			{
				Command->AssignPlatoon(Index, Units);
			}
			else if (Args[0] == TEXT("add"))
			{
				Command->AddToPlatoon(Index, Units);
			}
			else if (Args[0] == TEXT("recruits"))
			{
				Command->SetRallyPlatoon(Index);
			}
			else
			{
				Command->GetPlatoon(Index, Units);
				Command->Select(Units);
			}
			Command->GetPlatoon(Index, Units);
			UE_LOG(LogSovereignRealms, Log, TEXT("platoon %d: %s, %s"), Index + 1, *Command->PlatoonName(Index), UVLCommand::FormationName(Command->PlatoonFormation(Index)));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdGarrison(TEXT("vl.Garrison"), TEXT("vl.Garrison <who> [building name]: order them onto the watch tower (default: Watch Tower)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			if (!Command || Args.Num() == 0)
			{
				return;
			}
			TArray<AVLKing*> Units;
			FindUnits(World, Args[0], Units);
			TArray<FString> Rest(Args);
			Rest.RemoveAt(0);
			AActor* Tower = FindBuilding(World, Rest.Num() ? FString::Join(Rest, TEXT(" ")) : TEXT("Watch Tower"));
			if (Tower)
			{
				Command->OrderGarrison(Units, Tower, false);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("garrison: %d unit(s) ordered to %s"), Units.Num(), Tower ? *Tower->GetName() : TEXT("(no such building)"));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdEmptyTower(TEXT("vl.EmptyTower"), TEXT("vl.EmptyTower [building name]: everyone on the lookout comes down"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			AActor* Tower = FindBuilding(World, Args.Num() ? FString::Join(Args, TEXT(" ")) : TEXT("Watch Tower"));
			if (Command && Tower)
			{
				Command->EmptyTower(Tower);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdSpawn(TEXT("vl.Spawn"), TEXT("vl.Spawn Swordsman|Archer X Y [count]: troops on the ground there, without training (rows of five)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AVLGameMode* GM = AVLGameMode::Local(World);
			UVLGrid* Grid = UVLGrid::Get(World);
			if (!GM || Args.Num() < 3)
			{
				return;
			}
			const int32 Count = FMath::Clamp(int32(Arg(Args, 3, 1)), 1, 40);
			for (int32 i = 0; i < Count; ++i)
			{
				FVector P(Arg(Args, 1, 0) + (i % 5) * 130.f, Arg(Args, 2, 0) + (i / 5) * 130.f, 0.f);
				if (Grid && Grid->EnsureBuilt())
				{
					const int32 Node = Grid->NearestNode(FVector(P.X, P.Y, 100000.f), 20, Grid->MainRegion());
					if (Node != INDEX_NONE)
					{
						P = Grid->NodePos(Node);
					}
				}
				GM->SpawnTroopAt(Args[0], P);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdUnits(TEXT("vl.Units"), TEXT("log every unit: where it is, what it is doing, how far from its goal"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			TArray<AVLKing*> Units;
			FindUnits(World, TEXT("all"), Units);
			UVLCommand* Command = UVLCommand::Get(World);
			for (const AVLKing* U : Units)
			{
				const FVector F = U->GetFeet();
				const FString State = U->IsGarrisoned() ? TEXT("on the tower") : (U->HasOrder() ? FString::Printf(TEXT("walking, %d corners left, %.0f cm to go"), U->GetWaypoints().Num(),
					FVector::Dist2D(F, U->GetWaypoints().Last())) : TEXT("idle"));
				UE_LOG(LogSovereignRealms, Log, TEXT("unit %-14s at %6.0f %6.0f %5.0f  %s%s"), *U->GetDisplayName(), F.X, F.Y, F.Z, *State, (Command && Command->IsSelected(U)) ? TEXT("  [selected]") : TEXT(""));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdPath(TEXT("vl.Path"), TEXT("vl.Path X0 Y0 X1 Y1: log the route between two points of the ground (and draw it for 20 s)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLGrid* Grid = UVLGrid::Get(World);
			if (!Grid || !Grid->EnsureBuilt() || Args.Num() < 4)
			{
				return;
			}
			const int32 A = Grid->NearestNode(FVector(Arg(Args, 0, 0), Arg(Args, 1, 0), 100000.f), 20, Grid->MainRegion());
			const int32 B = Grid->NearestNode(FVector(Arg(Args, 2, 0), Arg(Args, 3, 0), 100000.f), 20, Grid->MainRegion());
			if (A == INDEX_NONE || B == INDEX_NONE)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("path: no walkable ground there"));
				return;
			}
			TArray<FVector> Path;
			const double T0 = FPlatformTime::Seconds();
			const bool bOk = Grid->FindPath(Grid->NodePos(A), Grid->NodePos(B), Path);
			const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
			float Length = 0.f;
			FVector Prev = Grid->NodePos(A);
			FString Corners;
			for (const FVector& P : Path)
			{
				Length += FVector::Dist2D(Prev, P);
				DrawDebugLine(World, Prev + FVector(0.f, 0.f, 40.f), P + FVector(0.f, 0.f, 40.f), FColor::Cyan, false, 20.f, 0, 8.f);
				Prev = P;
				Corners += FString::Printf(TEXT(" (%.0f %.0f %.0f)"), P.X, P.Y, P.Z);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("path: %s, %d corners, %.1f m (straight %.1f m), %.2f ms:%s"), bOk ? TEXT("found") : TEXT("NONE"), Path.Num(), Length / 100.f,
				FVector::Dist2D(Grid->NodePos(A), Grid->NodePos(B)) / 100.f, Ms, *Corners);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdGrid(TEXT("vl.Grid"), TEXT("vl.Grid [X Y [Radius]] | rebuild: draw the path grid round a point (default: the king) for 20 s"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLGrid* Grid = UVLGrid::Get(World);
			AVLKing* King = FindKing(World);
			if (!Grid)
			{
				return;
			}
			if (Args.Num() > 0 && Args[0] == TEXT("rebuild"))
			{
				Grid->Build();
				return;
			}
			Grid->EnsureBuilt();
			const FVector At = Args.Num() >= 2 ? FVector(Arg(Args, 0, 0), Arg(Args, 1, 0), 0.f) : (King ? King->GetActorLocation() : FVector::ZeroVector);
			Grid->DebugDraw(At, Arg(Args, 2, 1500.f), 20.f);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdShowPaths(TEXT("vl.ShowPaths"), TEXT("vl.ShowPaths [Seconds]: draw every unit's route as it is now"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				FVector Prev = It->GetFeet();
				for (const FVector& P : It->GetWaypoints())
				{
					DrawDebugLine(World, Prev + FVector(0.f, 0.f, 40.f), P + FVector(0.f, 0.f, 40.f), FColor::Yellow, false, Arg(Args, 0, 8.f), 0, 7.f);
					Prev = P;
				}
			}
		}));

	// the mouse, at a point of the view given as fractions of its width and height (0 0 = top left)
	bool ViewPoint(UWorld* World, const TArray<FString>& Args, int32 At, FVector2D& Out)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		int32 SX = 0, SY = 0;
		if (!PC || Args.Num() < At + 2)
		{
			return false;
		}
		PC->GetViewportSize(SX, SY);
		Out = FVector2D(Arg(Args, At, 0.5f) * SX, Arg(Args, At + 1, 0.5f) * SY);
		return true;
	}

	// The real thing, for testing the controls: the event goes in where the operating system's would (Slate, with the
	// pointer over the middle of the game's view, or at U V), so that it passes focus, capture and the input mode.
	FAutoConsoleCommandWithWorldAndArgs CmdInput(TEXT("vl.Input"), TEXT("vl.Input click|rclick|wheel D|pinch D|scroll DX DY|key NAME | chord MOD KEY [U V]: a real mouse / trackpad / key event through Slate"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UGameViewportClient* GVC = World ? World->GetGameViewport() : nullptr;
			TSharedPtr<SViewport> Widget = GVC ? GVC->GetGameViewportWidget() : nullptr;
			if (!Widget.IsValid() || Args.Num() < 1 || !FSlateApplication::IsInitialized())
			{
				return;
			}
			FSlateApplication& Slate = FSlateApplication::Get();
			const FString What = Args[0].ToLower();
			const int32 Extra = (What == TEXT("click") || What == TEXT("rclick")) ? 1 : (What == TEXT("scroll") || What == TEXT("chord") ? 3 : 2);
			const FGeometry& Geo = Widget->GetTickSpaceGeometry();
			const FVector2D At = Geo.LocalToAbsolute(Geo.GetLocalSize() * FVector2D(Arg(Args, Extra, 0.5f), Arg(Args, Extra + 1, 0.5f)));
			Slate.SetCursorPos(At);
			Slate.OnMouseMove();
			{
				// what the event will reach: the innermost widget under the pointer, and who has the keyboard
				const FWidgetPath Under = Slate.LocateWindowUnderMouse(At, Slate.GetInteractiveTopLevelWindows());
				const TSharedPtr<SWidget> Focus = Slate.GetUserFocusedWidget(0);
				UE_LOG(LogSovereignRealms, Log, TEXT("input: under the pointer %s (%s, game view %s); keyboard focus %s; capture %d"),
					Under.IsValid() ? *Under.GetLastWidget()->GetTypeAsString() : TEXT("nothing"), Under.IsValid() ? *Under.GetWindow()->GetTitle().ToString() : TEXT("-"),
					Under.IsValid() && Under.ContainsWidget(Widget.Get()) ? TEXT("yes") : TEXT("NO"), Focus.IsValid() ? *Focus->GetTypeAsString() : TEXT("none"), Slate.HasAnyMouseCaptor() ? 1 : 0);
			}
			const float D = Arg(Args, 1, 1.f);
			if (What == TEXT("click") || What == TEXT("rclick"))
			{
				const EMouseButtons::Type Button = What == TEXT("click") ? EMouseButtons::Left : EMouseButtons::Right;
				Slate.OnMouseDown(nullptr, Button, At);
				FTimerHandle Handle;
				World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Button, At]() { FSlateApplication::Get().OnMouseUp(Button, At); }), 0.08f, false);
			}
			else if (What == TEXT("wheel"))
			{
				Slate.OnMouseWheel(D, At);
			}
			else if (What == TEXT("pinch"))
			{
				Slate.OnTouchGesture(EGestureEvent::Magnify, FVector2D(D, D), 0.f, false);
			}
			else if (What == TEXT("scroll"))
			{
				Slate.OnTouchGesture(EGestureEvent::Scroll, FVector2D(D, Arg(Args, 2, 0.f)), Arg(Args, 2, 0.f), false);
			}
			else if (What == TEXT("key") && Args.Num() > 1)
			{
				const FKey Key(*Args[1]);
				const uint32* Code = nullptr; const uint32* Char = nullptr;
				FInputKeyManager::Get().GetCodesFromKey(Key, Code, Char);
				const uint32 C = Code ? *Code : 0, Ch = Char ? *Char : 0;
				Slate.OnKeyDown(C, Ch, false);
				FTimerHandle Handle;
				World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([C, Ch]() { FSlateApplication::Get().OnKeyUp(C, Ch, false); }), 0.08f, false);
			}
			else if (What == TEXT("chord") && Args.Num() > 2)
			{
				// a modifier held while a key is pressed (vl.Input chord LeftControl One: Ctrl + 1)
				auto Codes = [](const FString& Name, uint32& OutC, uint32& OutCh)
				{
					const uint32* Code = nullptr; const uint32* Char = nullptr;
					FInputKeyManager::Get().GetCodesFromKey(FKey(*Name), Code, Char);
					OutC = Code ? *Code : 0; OutCh = Char ? *Char : 0;
				};
				uint32 MC, MCh, KC, KCh;
				Codes(Args[1], MC, MCh);
				Codes(Args[2], KC, KCh);
				Slate.OnKeyDown(MC, MCh, false);
				Slate.OnKeyDown(KC, KCh, false);
				FTimerHandle Handle;
				World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([MC, MCh, KC, KCh]()
				{
					FSlateApplication::Get().OnKeyUp(KC, KCh, false);
					FSlateApplication::Get().OnKeyUp(MC, MCh, false);
				}), 0.15f, false);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("input: %s at %.0f %.0f"), *What, At.X, At.Y);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdClick(TEXT("vl.Click"), TEXT("vl.Click U V [shift]: a left click in the overview at that point of the view (fractions 0..1)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FVector2D P;
			if (AVLKing* King = FindKing(World); King && ViewPoint(World, Args, 0, P))
			{
				King->ClickAt(P, Args.Num() > 2);
				UE_LOG(LogSovereignRealms, Log, TEXT("click: %s selected, %d unit(s)"), King->GetSelected() ? *King->GetSelectedName() : TEXT("nothing"), UVLCommand::Get(World)->NumSelected());
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdUIClick(TEXT("vl.UIClick"), TEXT("vl.UIClick U V [right]: a click on the interface at that point of the view (fractions 0..1), as the mouse's would be"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			AVLHUD* HUD = PC ? Cast<AVLHUD>(PC->GetHUD()) : nullptr;
			FVector2D P;
			if (HUD && ViewPoint(World, Args, 0, P))
			{
				const bool bTaken = HUD->OnMousePress(P, Args.Num() > 2);
				UE_LOG(LogSovereignRealms, Log, TEXT("uiclick: %.3f %.3f %s"), Arg(Args, 0, 0.5f), Arg(Args, 1, 0.5f), bTaken ? TEXT("taken by the interface") : TEXT("not on the interface"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdHUD(TEXT("vl.HUD"), TEXT("vl.HUD: log the interface's buttons of the last frame (id, centre as fractions of the view) and its screen"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (const AVLHUD* HUD = PC ? Cast<AVLHUD>(PC->GetHUD()) : nullptr)
			{
				HUD->LogButtons();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdBox(TEXT("vl.Box"), TEXT("vl.Box U0 V0 U1 V1 [shift]: drag a selection box between two points of the view (fractions 0..1)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FVector2D A, B;
			if (AVLKing* King = FindKing(World); King && ViewPoint(World, Args, 0, A) && ViewPoint(World, Args, 2, B))
			{
				King->BoxSelect(A, B, Args.Num() > 4);
				UE_LOG(LogSovereignRealms, Log, TEXT("box: %d unit(s) selected, %s"), UVLCommand::Get(World)->NumSelected(), King->GetSelected() ? *King->GetSelectedName() : TEXT("nothing"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdRightClick(TEXT("vl.RightClick"), TEXT("vl.RightClick U V [run]: a right click in the overview at that point of the view: an order for the selection"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FVector2D P;
			if (AVLKing* King = FindKing(World); King && ViewPoint(World, Args, 0, P))
			{
				King->OrderAt(P, Args.Num() > 2);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdScreen(TEXT("vl.Screen"), TEXT("vl.Screen <who | X Y Z>: log where units (or a world point) show in the view, as fractions of it"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			int32 SX = 0, SY = 0;
			if (!PC || Args.Num() == 0)
			{
				return;
			}
			PC->GetViewportSize(SX, SY);
			FVector2D S;
			if (Args.Num() >= 3)
			{
				const bool bOk = PC->ProjectWorldLocationToScreen(FVector(Arg(Args, 0, 0), Arg(Args, 1, 0), Arg(Args, 2, 0)), S);
				UE_LOG(LogSovereignRealms, Log, TEXT("screen: point at %.3f %.3f%s"), S.X / SX, S.Y / SY, bOk ? TEXT("") : TEXT(" (off the view)"));
				return;
			}
			TArray<AVLKing*> Units;
			FindUnits(World, Args[0], Units);
			for (const AVLKing* U : Units)
			{
				if (PC->ProjectWorldLocationToScreen(U->GetActorLocation(), S))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("screen: %s at %.3f %.3f"), *U->GetDisplayName(), S.X / SX, S.Y / SY);
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMusic(TEXT("vl.Music"), TEXT("vl.Music [0..1]: the music setting, applied but not saved (0: nothing plays, no song stays loaded); alone: what the music is doing"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLGameMode* GM = AVLGameMode::Local(World))
			{
				if (Args.Num() > 0)
				{
					GM->ApplyMusicSetting(FCString::Atof(*Args[0]));
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("MUSIC: %s"), *GM->DescribeMusic());
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMusicTrack(TEXT("vl.MusicTrack"), TEXT("vl.MusicTrack auto|<1..n>|pause|play|next|prev|seek <s>: Settings > Music (Auto or Select song and its player; saved); alone: the mode, the song playing and every song's length"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLGameMode* GM = AVLGameMode::Local(World))
			{
				const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
				if (Verb == TEXT("auto")) { GM->SetMusicPick(AVLGameMode::MusicAuto); }
				else if (Verb == TEXT("pause")) { GM->SetMusicPaused(true); }
				else if (Verb == TEXT("play")) { GM->SetMusicPaused(false); }
				else if (Verb == TEXT("next")) { GM->StepMusicSong(1); }
				else if (Verb == TEXT("prev")) { GM->StepMusicSong(-1); }
				else if (Verb == TEXT("seek") && Args.Num() > 1) { GM->SeekMusic(FCString::Atof(*Args[1])); }
				else if (!Verb.IsEmpty()) { GM->SetMusicPick(FCString::Atoi(*Verb) - 1); }
				FString Lengths;
				for (int32 i = 0; i < AVLGameMode::NumMusicTracks(); ++i)
				{
					Lengths += FString::Printf(TEXT("%s%d %s %.1f s"), i ? TEXT(", ") : TEXT(""), i + 1, *AVLGameMode::MusicPickName(i), AVLGameMode::SongLength(i));
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("MUSIC TRACK: %s, playing \"%s\" at %.1f s%s; %s; songs: %s"), GM->IsMusicSelect() ? TEXT("Select song") : TEXT("Auto"), *GM->SongPlayingName(),
					GM->GetSongPosition(), GM->IsMusicPaused() ? TEXT(" (paused)") : TEXT(""), *GM->DescribeMusic(), *Lengths);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdMap(TEXT("vl.Map"), TEXT("vl.Map <key or name>: open that map with a match (realm|realmv2|realmv3|highlands|flatlands|test ..., vl.Maps lists them; test: the Test World, Realm v2 with both sides at their most)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 0 && World)
			{
				const int32 Map = AVLHUD::MapByName(Args[0]);      // (the map table, VLMaps.cpp)
				const UVLBattle* Battle = UVLBattle::Get(World);
				AVLHUD::OpenMatch(World, Map, Battle ? Battle->GetDifficulty() : 1);       // a match there at once (no title screen)
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdLook(TEXT("vl.Look"), TEXT("vl.Look X Y [Zoom 0..1] [Yaw]: the overview camera over that point"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (AVLKing* King = FindKing(World))
			{
				King->LookAt(FVector(Arg(Args, 0, 0), Arg(Args, 1, 0), 0.f), Arg(Args, 2, -1.f), Args.Num() > 3 ? Arg(Args, 3, 0.f) : TNumericLimits<float>::Max());
			}
		}));
}

AVLGameMode::AVLGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;        // (the command inbox works while the game is paused)
	DefaultPawnClass = AVLKing::StaticClass();
	HUDClass = AVLHUD::StaticClass();
	PlayerControllerClass = AVLPlayerController::StaticClass();     // the trackpad's gestures
	GameStateClass = AVLGameState::StaticClass();                   // what a joining player's game is told of the match (VLNet.h)
}

void AVLGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopRecording();
	StopMusic();
	Super::EndPlay(EndPlayReason);
}

FString AVLGameMode::TroopFor(const AActor* Building)
{
	return UVLBattle::TroopFor(Building);
}

void AVLGameMode::Train(AActor* Building)
{
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->Train(Building, 1);
	}
}

int32 AVLGameMode::Queued(const AActor* Building) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	return Battle ? Battle->QueueLength(Building) : 0;
}

float AVLGameMode::Progress(const AActor* Building) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	return Battle ? Battle->TrainProgress(Building) : 0.f;
}

AVLTroop* AVLGameMode::SpawnTroopAt(const FString& Kind, const FVector& Ground, float Yaw)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	return Battle ? Battle->SpawnTroop(Kind, UVLBattle::Mine(), Ground, Yaw) : nullptr;
}

void AVLGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	bMatchOption = UGameplayStatics::HasOption(Options, TEXT("Match"));
	bMPOption = UGameplayStatics::HasOption(Options, TEXT("MP")) && UGameplayStatics::HasOption(Options, TEXT("listen"));
	if (bMPOption)
	{
		// a battle has hundreds of units: one that is not changing is sent less often (down to its MinNetUpdateFrequency)
		if (IConsoleVariable* Adaptive = IConsoleManager::Get().FindConsoleVariable(TEXT("net.UseAdaptiveNetUpdateFrequency")))
		{
			Adaptive->Set(1, ECVF_SetByCode);
		}
	}
	OptionDifficulty = FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("Difficulty"), 1), 0, 2);
	bTestWorldOption = UGameplayStatics::HasOption(Options, TEXT("TestWorld"));     // (New Game > Test World: both sides start at their most)
	// balance runs (Tools/aivsai.py): ?AIvsAI=<difficulty of the player's side>?TimeScale=N?MatchLog=1?MaxMinutes=N?Quit=1?Tag=name?King=1
	bDuelsOption = UGameplayStatics::HasOption(Options, TEXT("Duels"));
	OptionAIvsAI = UGameplayStatics::HasOption(Options, TEXT("AIvsAI")) ? FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("AIvsAI"), 1), 0, 2) : -1;
	OptionTimeScale = UGameplayStatics::HasOption(Options, TEXT("TimeScale")) ? FCString::Atof(*UGameplayStatics::ParseOption(Options, TEXT("TimeScale"))) : 0.f;
	auto SetVar = [&Options](const TCHAR* Option, const TCHAR* Var)
	{
		if (UGameplayStatics::HasOption(Options, Option))
		{
			if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Var))
			{
				const FString Value = UGameplayStatics::ParseOption(Options, Option);
				V->Set(Value.IsEmpty() ? TEXT("1") : *Value, ECVF_SetByCode);
			}
		}
	};
	SetVar(TEXT("MatchLog"), TEXT("vl.MatchLog"));
	SetVar(TEXT("MaxMinutes"), TEXT("vl.MatchLog.MaxMinutes"));
	SetVar(TEXT("Quit"), TEXT("vl.MatchLog.Quit"));
	SetVar(TEXT("King"), TEXT("vl.AIvsAI.King"));
	if (OptionAIvsAI >= 0)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.MatchLog")))
		{
			V->Set(1, ECVF_SetByCode);      // (a computer-against-computer match is always logged)
		}
	}
	if (UGameplayStatics::HasOption(Options, TEXT("Tag")))
	{
		FVLMatchLog::Tag = UGameplayStatics::ParseOption(Options, TEXT("Tag"));
	}
}

void AVLGameMode::BeginPlay()
{
	Super::BeginPlay();
	// A size or mode given on the command line (the capture scripts' -windowed -ResX= -ResY=, -fullscreen) is left
	// alone on every platform, and does not use the once-per-install default below up.
	int32 IgnoredSize = 0;
	const bool bCommandLine = FParse::Param(FCommandLine::Get(), TEXT("windowed")) || FParse::Param(FCommandLine::Get(), TEXT("fullscreen"))
		|| FParse::Value(FCommandLine::Get(), TEXT("ResX="), IgnoredSize) || FParse::Value(FCommandLine::Get(), TEXT("ResY="), IgnoredSize);
#if PLATFORM_WINDOWS
	// Windows: borderless full screen at the desktop's own resolution by default (user request 2026-11-23; a fresh
	// install starts that way: Config/Windows/WindowsGameUserSettings.ini). Once per install, under a key of its own,
	// a saved window is made full screen: the installs from before, which the Mac's rule below had put in a window.
	// From then on the player's choice is kept (Settings > Display mode, F11 / Alt+Enter).
	if (!GIsEditor && GEngine && GConfig)
	{
		bool bDone = false;
		GConfig->GetBool(TEXT("SovereignRealms.Video"), TEXT("FullscreenByDefault"), bDone, GGameUserSettingsIni);
		if (!bDone && !bCommandLine)
		{
			UVLGraphics::SetDisplay(UVLGraphics::DisplayBorderless, FIntPoint::ZeroValue);     // (made in UVLGraphics' next tick, and saved)
			UE_LOG(LogSovereignRealms, Log, TEXT("window: full screen by default (once per install)"));
			GConfig->SetBool(TEXT("SovereignRealms.Video"), TEXT("FullscreenByDefault"), true, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}
#else
	// A window by default, not full screen (full screen grabbed the mouse badly on the Mac, user request 2026-11-21):
	// once per install, a saved full-screen mode is put back to a window (16:9, 85% of the desktop, at most 1600 x 900).
	// F11 / Alt+Enter still toggle full screen, and that choice is kept from then on. As on Windows, a run with its
	// own size or mode on the command line keeps it (it used to be replaced here on a fresh install).
	if (!GIsEditor && GEngine && GConfig)
	{
		bool bDone = false;
		GConfig->GetBool(TEXT("SovereignRealms.Video"), TEXT("WindowedByDefault"), bDone, GGameUserSettingsIni);
		if (!bDone && !bCommandLine)
		{
			if (UGameUserSettings* S = GEngine->GetGameUserSettings())
			{
				const FIntPoint Desk = S->GetDesktopResolution();
				int32 W = FMath::Min(1600, FMath::RoundToInt(Desk.X * 0.85f));
				int32 H = FMath::RoundToInt(W * 9.f / 16.f);
				if (Desk.Y > 0 && H > Desk.Y * 0.85f)
				{
					H = FMath::RoundToInt(Desk.Y * 0.85f);
					W = FMath::RoundToInt(H * 16.f / 9.f);
				}
				S->SetFullscreenMode(EWindowMode::Windowed);
				if (W >= 640 && H >= 360)
				{
					S->SetScreenResolution(FIntPoint(W, H));
				}
				S->ApplyResolutionSettings(false);
				S->ConfirmVideoMode();
				S->SaveSettings();
				UE_LOG(LogSovereignRealms, Log, TEXT("window: windowed by default, %d x %d"), W, H);
			}
			GConfig->SetBool(TEXT("SovereignRealms.Video"), TEXT("WindowedByDefault"), true, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}
#endif
	// the music: at 50% by default (the owner, 2026-11-24); the player's own choice (Settings > Music, U in the pause
	// menu: off included) is kept. (MusicV2: the old key may hold the 0 of the days it was off by default, which was
	// nobody's choice)
	float SavedMusic = 0.5f;
	if (GConfig && GConfig->GetFloat(TEXT("SovereignRealms.Audio"), TEXT("MusicV2"), SavedMusic, GGameUserSettingsIni))
	{
		MusicSetting = FMath::Clamp(SavedMusic, 0.f, 1.f);
	}
	// Settings > Music: Auto or Select song, and its song by the asset's name (S_Music_<n>: the playlist's own name for
	// it). (Before MusicMode: MusicTrack, Auto / Shuffle / S_Music_<n>; Shuffle is gone and reads as Auto.)
	if (GConfig)
	{
		auto SongOf = [](const FString& Name)
		{
			const int32 N = Name.StartsWith(TEXT("S_Music_")) ? FCString::Atoi(*Name.Mid(8)) : 0;
			return N >= 1 && N <= NumSongs ? N - 1 : INDEX_NONE;
		};
		FString Mode, Saved;
		if (GConfig->GetString(TEXT("SovereignRealms.Audio"), TEXT("MusicMode"), Mode, GGameUserSettingsIni))
		{
			bMusicSelect = Mode == TEXT("Select");
			GConfig->GetString(TEXT("SovereignRealms.Audio"), TEXT("MusicSong"), Saved, GGameUserSettingsIni);
			MusicChoice = FMath::Max(SongOf(Saved), 0);
		}
		else if (GConfig->GetString(TEXT("SovereignRealms.Audio"), TEXT("MusicTrack"), Saved, GGameUserSettingsIni) && SongOf(Saved) != INDEX_NONE)
		{
			bMusicSelect = true;
			MusicChoice = SongOf(Saved);
		}
	}
	auto Load = [](const FString& Name) { return LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet); };
	if (USoundBase* Loop = Load(TEXT("S_AmbientLoop")))
	{
		// (an ambience bed: it follows Settings > Atmosphere, UVLSoundscape::AmbienceVolume, as Tick keeps it)
		AmbientAtmosphere = UVLSoundscape::AmbienceVolume;
		Ambient = UGameplayStatics::CreateSound2D(this, Loop, AmbientVolume * AmbientAtmosphere, 1.f, 0.f, nullptr, true, false);
		if (Ambient)
		{
			Ambient->FadeIn(2.5f, AmbientVolume);
		}
	}
	// the soundtrack starts at a song picked by chance; no song is loaded (and nothing is played) while the music is off
	Song = FMath::RandRange(0, NumSongs - 1) - 1;
	if (MusicSetting > 0.f)
	{
		NextSong();
	}
	OrderSound = Load(TEXT("S_OrderMove"));
	// the shuffle is placed left and right by where the group is; how loud it is, is worked out here (TickShuffle)
	ShufflePan = NewObject<USoundAttenuation>(this);
	ShufflePan->Attenuation.bAttenuate = false;
	ShufflePan->Attenuation.bSpatialize = true;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("Spin")))
		{
			Spinners.Add(*It);
		}
	}
	if (UVLGrid* Grid = UVLGrid::Get(this))
	{
		Grid->EnsureBuilt();            // where units can walk (once, at the start of play)
	}
}

// ------------------------------------------------------------------------------------------------ multiplayer (VLNet.h)

void AVLGameMode::PreInitializeComponents()
{
	if (VLNet::IsClient(this))
	{
		// the joining player's game: this is the local stand-in (Local). It must not do what a real game mode does as
		// it comes up (a game state and a network manager of its own): only an actor's part.
		bStandIn = true;
		bMatchOption = true;
		bMPOption = true;
		AInfo::PreInitializeComponents();
		return;
	}
	Super::PreInitializeComponents();
}

AVLGameMode* AVLGameMode::Local(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	if (AVLGameMode* Mode = World->GetAuthGameMode<AVLGameMode>())
	{
		return Mode;
	}
	// (the first one there is: a joining game has its own stand-in, SpawnClientStandIn)
	TActorIterator<AVLGameMode> It(World);
	return It ? *It : nullptr;
}

void AVLGameMode::SpawnClientStandIn(UWorld* World)
{
	if (!World || !VLNet::IsClient(World) || Local(World))
	{
		return;
	}
	FActorSpawnParameters SP;
	SP.ObjectFlags |= RF_Transient;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World->SpawnActor<AVLGameMode>(AVLGameMode::StaticClass(), FTransform::Identity, SP);
}

void AVLGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (!ErrorMessage.IsEmpty())
	{
		return;
	}
	// a game from another build is refused, with a line its player can read (the title screen shows it)
	const FString Theirs = UGameplayStatics::ParseOption(Options, TEXT("VLVer"));
	const FString Who = JoinerIdentity(Options, Address);
	const UVLBattle* Battle = UVLBattle::Get(this);
	const bool bUnderWay = bMatchStarted && Battle && Battle->IsPlaying();
	if (Theirs != VLNet::Version())
	{
		ErrorMessage = FString::Printf(TEXT("Different versions: the host runs %s, this game is %s. Both players need the same build."), *VLNet::Version(),
			Theirs.IsEmpty() ? TEXT("another build") : *Theirs);
	}
	else if (!bMPOption)
	{
		ErrorMessage = TEXT("That game is not hosting a multiplayer match");
	}
	else if (Who.IsEmpty())
	{
		ErrorMessage = TEXT("That game did not say who its player is: both players need the same build");
	}
	else if (AVLPlayerController* Remote = VLNet::RemoteController(this))
	{
		if (bUnderWay && Who == SeatOwner && Remote->GetNetConnection())
		{
			// the same player back while their old connection has not timed out yet (their game was closed or its
			// network dropped a moment ago): the old one is let go (their side is kept: Logout), and they come in
			UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the other player is back before their old connection timed out: it is closed"));
			Remote->GetNetConnection()->Close();
		}
		else
		{
			ErrorMessage = TEXT("The match is full: it is for two players");
		}
	}
	else if (bMatchStarted && !bRejoinPending)
	{
		ErrorMessage = TEXT("That match is over: ask the host to start a new one");
	}
	else if (bRejoinPending && Who != SeatOwner)
	{
		// the code (or the address) alone is not enough: the side is kept for the player who left
		ErrorMessage = TEXT("That side belongs to the player who left the match: only they can rejoin it");
	}
	// (a match under way whose other player left: they are let back in, to their own side: RestartPlayer, PostLogin)
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: a game at %s asks to join (version %s, %s): %s"), *Address, *Theirs,
		Who.IsEmpty() ? TEXT("unknown player") : (Who == SeatOwner ? TEXT("the seat's player") : (SeatOwner.IsEmpty() ? TEXT("a new player") : TEXT("another player"))),
		ErrorMessage.IsEmpty() ? TEXT("let in") : *ErrorMessage);
}

FString AVLGameMode::JoinerIdentity(const FString& Options, const FString& Address)
{
	if (Address.StartsWith(TEXT("EOS:")) && Address.Len() > 4)
	{
		return TEXT("eos:") + Address.Mid(4);       // (an EOS P2P connection: "EOS:<product user id>", EOS's own word)
	}
	const FString Token = UGameplayStatics::ParseOption(Options, TEXT("VLId"));
	return Token.IsEmpty() ? FString() : TEXT("lan:") + Token;
}

APlayerController* AVLGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal, const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	APlayerController* PC = Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
	if (AVLPlayerController* VPC = Cast<AVLPlayerController>(PC); VPC && bMPOption)
	{
		UNetConnection* Connection = Cast<UNetConnection>(NewPlayer);
		VPC->NetIdentity = JoinerIdentity(Options, Connection ? Connection->LowLevelGetRemoteAddress() : FString());
	}
	return PC;
}

bool AVLGameMode::AllowPausing(APlayerController* PC)
{
	if (bMPOption)
	{
		return !PC || PC->IsLocalController();     // (the host's own: the joining game cannot pause the match)
	}
	return Super::AllowPausing(PC);
}

void AVLGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);        // (RestartPlayer: a player coming back gets their own unit again)
	if (NewPlayer && !NewPlayer->IsLocalController())
	{
		// (the match's code stays open for the whole match, so that a player whose connection drops can come back
		// with it: it is closed when the match is over or the host leaves. A third player is refused: PreLogin)
		UVLBattle* Battle = UVLBattle::Get(this);
		if (const AVLPlayerController* VPC = Cast<AVLPlayerController>(NewPlayer); VPC && SeatOwner.IsEmpty())
		{
			SeatOwner = VPC->NetIdentity;       // (the seat is theirs: only they may take it back after leaving: PreLogin)
			UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the joining seat belongs to this player now (%s)"), SeatOwner.StartsWith(TEXT("eos:")) ? TEXT("their EOS user") : TEXT("their game's token"));
		}
		if (bRejoinPending)
		{
			bRejoinPending = false;
			bRemoteLeftOnPurpose = false;
			UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the other player has rejoined (team %d), playing %s"), VLNet::TeamOf(NewPlayer),
				NewPlayer->GetPawn() ? *NewPlayer->GetPawn()->GetName() : TEXT("nothing"));
			if (Battle)
			{
				Battle->PushAlert(TEXT("The other player is back in the match"), EVLAlert::Good);
			}
			// what their game cannot learn from the units and the building list: their platoons (each unit is told
			// its platoon: AVLKing::NetPlatoon; the platoons' stances and the recruits' platoon come here) and the
			// rocks cleared so far
			TArray<uint8> Stances;
			int32 Rally = INDEX_NONE;
			if (UVLCommand* Command = UVLCommand::Get(this))
			{
				Command->NetMarkRemotePlatoons(VLNet::TeamOf(NewPlayer), Stances, Rally);
			}
			TArray<FString> RocksCleared, RockWorkNames;
			TArray<float> RockWork;
			if (const UVLRocks* Rocks = UVLRocks::Get(this))
			{
				Rocks->SaveTo(RocksCleared, RockWorkNames, RockWork);
			}
			if (AVLPlayerController* Back = Cast<AVLPlayerController>(NewPlayer))
			{
				Back->ClientRejoined(Stances, int8(Rally), RocksCleared, RockWorkNames, RockWork);
				if (const UVLTrees* Trees = UVLTrees::Get(this); Trees && Trees->GetCleared().Num() > 0)
				{
					Back->ClientTreesRejoined(Trees->GetCleared());     // (and the trees felled so far)
				}
			}
		}
		else
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the other player has joined (team %d)"), VLNet::TeamOf(NewPlayer));
			if (Battle)
			{
				Battle->PushAlert(TEXT("The other player has joined"), EVLAlert::Good);
			}
		}
	}
}

void AVLGameMode::Logout(AController* Exiting)
{
	const APlayerController* PC = Cast<APlayerController>(Exiting);
	const bool bRemote = PC && !PC->IsLocalController() && bMPOption;
	const AVLPlayerController* VPC = Cast<AVLPlayerController>(PC);
	const bool bOnPurpose = VPC && VPC->bLeftOnPurpose;
	Super::Logout(Exiting);
	if (!bRemote)
	{
		return;
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	if (KeepsSideForRejoin())
	{
		// the other player left a match under way (on purpose, or their connection dropped): the match goes on, their
		// side stands as it is, and they may come back with the same code until the match ends (PreLogin lets them in,
		// them alone; RestartPlayer gives them their unit again)
		bRejoinPending = true;
		bRemoteLeftOnPurpose = bOnPurpose;
		if (UVLCommand* Command = UVLCommand::Get(this))
		{
			Command->NetSetRemoteGuard(TArray<AVLKing*>(), UVLBattle::Enemy);     // (nobody plays a leader of theirs now)
		}
		const FString Hint = RejoinHint();
		UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the other player has %s; their side is kept until the match ends (%s)"), bOnPurpose ? TEXT("left the match") : TEXT("disconnected"), *Hint);
		Battle->PushAlert(FString::Printf(TEXT("The other player has %s: they can rejoin with %s"), bOnPurpose ? TEXT("left the match") : TEXT("disconnected"), *Hint), EVLAlert::Lost);
		return;
	}
	if (!bMatchStarted)
	{
		SeatOwner.Reset();          // (left before the match began: the seat is free for whoever comes)
	}
	// the other player is gone (left before the match began, or as it ended): the host is told
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the other player has left%s"), bOnPurpose ? TEXT(" (on purpose)") : TEXT(""));
	if (Battle)
	{
		Battle->PushAlert(TEXT("The other player has left the match"), EVLAlert::Lost);
		if (Battle->IsPlaying())
		{
			Battle->EndAbandoned(UVLBattle::Mine());
		}
	}
}

bool AVLGameMode::KeepsSideForRejoin() const
{
	const UWorld* World = GetWorld();
	const UVLBattle* Battle = UVLBattle::Get(this);
	return bMPOption && bMatchStarted && !bStandIn && World && !World->bIsTearingDown && Battle && Battle->IsPlaying();
}

FString AVLGameMode::RejoinHint() const
{
	if (const UVLOnline* Online = UVLOnline::Get(this); Online && !Online->GetMatchCode().IsEmpty())
	{
		return FString::Printf(TEXT("the code %s"), *Online->GetMatchCode());
	}
	const FString Mine = VLNet::LocalAddresses();
	return Mine.IsEmpty() ? FString(TEXT("this computer's address")) : FString::Printf(TEXT("the address %s"), *Mine);
}

void AVLGameMode::RestartPlayer(AController* NewPlayer)
{
	// a player coming back to a match under way (IsRejoinPending): their own unit again, not a new King David. The unit
	// they played when they dropped if it lives, else their King David (fallen or not: he rises at his castle as ever).
	const APlayerController* PC = Cast<APlayerController>(NewPlayer);
	const UVLBattle* Battle = UVLBattle::Get(this);
	AVLKing* Unit = nullptr;
	if (bRejoinPending && PC && !PC->IsLocalController() && !NewPlayer->GetPawn() && Battle)
	{
		const int32 Team = VLNet::TeamOf(PC);
		if (AVLKing* Was = RemoteUnit.Get(); Was && IsValid(Was) && Was->IsAlive() && Was->Team == Team && !Was->bAmbient && !Was->bTowerGuard)
		{
			Unit = Was;
		}
		for (AVLKing* U : Battle->AllUnits())
		{
			if (!Unit && U && IsValid(U) && U->Team == Team && !U->IsTroop() && !U->bAmbient)
			{
				Unit = U;
			}
		}
		if (Unit && Cast<APlayerController>(Unit->GetController()))
		{
			Unit = nullptr;         // (played by someone already: cannot be)
		}
	}
	if (!Unit)
	{
		Super::RestartPlayer(NewPlayer);
		return;
	}
	if (AController* Old = Unit->GetController())
	{
		Old->UnPossess();           // (the controller that kept it standing meanwhile)
		Old->Destroy();
	}
	Unit->StopOrder();
	Unit->NetSetHero(Unit->IsAlive());      // (played in the hero view, as a player's unit starts; the overview if he is down)
	NewPlayer->SetPawn(Unit);
	FinishRestartPlayer(NewPlayer, Unit->GetActorRotation());
	RemoteUnit = nullptr;
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the player coming back plays %s again (%s)"), *Unit->GetDisplayName(), Unit->IsAlive() ? TEXT("alive") : TEXT("fallen"));
}

APawn* AVLGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform)
{
	const APlayerController* PC = Cast<APlayerController>(NewPlayer);
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!PC || PC->IsLocalController() || !World || !Battle || GetNetMode() != NM_ListenServer)
	{
		return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
	}
	// the joining player's King David: team 1's, on that side's start (the level's TeamStart:1, else Rally:1, else in
	// front of its castle), as the host's stands on the PlayerStart
	const int32 Team = UVLBattle::Enemy;
	FVector Where = SpawnTransform.GetLocation(), Door, CastleRally, Front = FVector::ForwardVector;
	bool bFound = false;
	for (const FName& Tag : { FName(TEXT("TeamStart:1")), FName(TEXT("Rally:1")) })
	{
		for (TActorIterator<AActor> It(World); It && !bFound; ++It)
		{
			if (It->ActorHasTag(Tag))
			{
				Where = It->GetActorLocation();
				bFound = true;
			}
		}
	}
	if (AActor* Castle = Battle->GetCastle(Team))
	{
		Battle->FrontOf(Castle, Door, CastleRally, Front);
		if (!bFound)
		{
			Where = CastleRally;
			bFound = true;
		}
	}
	if (UVLGrid* Grid = UVLGrid::Get(this); bFound && Grid && Grid->EnsureBuilt())
	{
		const int32 Node = Grid->NearestNode(FVector(Where.X, Where.Y, Where.Z + 300.f), 30, Grid->MainRegion());
		if (Node != INDEX_NONE)
		{
			Where = Grid->NodePos(Node);
		}
	}
	const FTransform At(FRotator(0.f, Front.Rotation().Yaw, 0.f), bFound ? Where + FVector(0.f, 0.f, 95.f) : SpawnTransform.GetLocation());
	AVLKing* King = World->SpawnActorDeferred<AVLKing>(AVLKing::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!King)
	{
		return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
	}
	King->Team = Team;
	King->FinishSpawning(At);
	King->RefreshSilhouette();
	UE_LOG(LogSovereignRealms, Log, TEXT("multiplayer: the joining player's King David stands at %s"), *At.GetLocation().ToCompactString());
	return King;
}

void AVLGameMode::CycleMusicVolume()
{
	// 0, 25, 50, 75, 100%
	float Next = FMath::RoundToFloat(MusicSetting * 4.f) / 4.f + 0.25f;
	if (Next > 1.f + KINDA_SMALL_NUMBER)
	{
		Next = 0.f;
	}
	SetMusicSetting(Next);
}

void AVLGameMode::SetMusicSetting(float Setting)
{
	ApplyMusicSetting(Setting);
	if (GConfig)
	{
		GConfig->SetFloat(TEXT("SovereignRealms.Audio"), TEXT("MusicV2"), MusicSetting, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

namespace
{
	// The soundtrack's titles, S_Music_1..11 in turn: Tools/audio/prep_recorded.py made S_Music_<n> from
	// SourceArt/Audio/Music/*.mp3 in name order (the first eight), and the last three were added after them
	// (e19cb6be). A song past this table is shown as "Song <n>".
	const TCHAR* const SongTitles[] = {
		TEXT("Elohim"), TEXT("He Loves Us"), TEXT("Holy Lord God"), TEXT("Open the Scroll"), TEXT("Room"), TEXT("Ruach"),
		TEXT("Yahweh Rafa"), TEXT("The Cost"), TEXT("Don't Pass Me By"), TEXT("Names of God"), TEXT("Santo") };
}

FString AVLGameMode::MusicPickName(int32 Pick)
{
	if (Pick < 0) { return TEXT("Auto"); }
	return Pick >= 0 && Pick < int32(UE_ARRAY_COUNT(SongTitles)) ? FString(SongTitles[Pick]) : FString::Printf(TEXT("Song %d"), Pick + 1);
}

FString AVLGameMode::SongPlayingName() const
{
	return SongPlaying && Song >= 0 ? MusicPickName(Song) : FString();
}

float AVLGameMode::SongLength(int32 Index)
{
	// read once per song: the asset registry's Duration tag (USoundBase::Duration is AssetRegistrySearchable), else the
	// asset itself, loaded in the background (only the asset: its sound streams from disk) and let go of again
	static float Lengths[NumSongs] = {};
	static bool bAsked[NumSongs] = {};
	if (Index < 0 || Index >= NumSongs)
	{
		return 0.f;
	}
	if (Lengths[Index] > 0.f || bAsked[Index])
	{
		return Lengths[Index];
	}
	bAsked[Index] = true;
	const FString Name = FString::Printf(TEXT("S_Music_%d"), Index + 1);
	const FSoftObjectPath Path(FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name));
	if (const USoundBase* Loaded = Cast<USoundBase>(Path.ResolveObject()))
	{
		Lengths[Index] = FMath::Max(Loaded->GetDuration(), 0.f);
		return Lengths[Index];
	}
	const FAssetData Data = UAssetManager::Get().GetAssetRegistry().GetAssetByObjectPath(Path);
	FString Tag;
	if (Data.IsValid() && Data.GetTagValue(TEXT("Duration"), Tag) && FCString::Atof(*Tag) > 0.f)
	{
		Lengths[Index] = FCString::Atof(*Tag);
		return Lengths[Index];
	}
	UAssetManager::GetStreamableManager().RequestAsyncLoad(Path, FStreamableDelegate::CreateLambda([Path, Index]()
	{
		if (const USoundBase* Sound = Cast<USoundBase>(Path.ResolveObject()))
		{
			Lengths[Index] = FMath::Max(Sound->GetDuration(), 0.f);
		}
	}), FStreamableManager::AsyncLoadHighPriority);
	return 0.f;
}

void AVLGameMode::SaveMusicPick() const
{
	if (GConfig)
	{
		GConfig->SetString(TEXT("SovereignRealms.Audio"), TEXT("MusicMode"), bMusicSelect ? TEXT("Select") : TEXT("Auto"), GGameUserSettingsIni);
		GConfig->SetString(TEXT("SovereignRealms.Audio"), TEXT("MusicSong"), *FString::Printf(TEXT("S_Music_%d"), MusicChoice + 1), GGameUserSettingsIni);
		GConfig->RemoveKey(TEXT("SovereignRealms.Audio"), TEXT("MusicTrack"), GGameUserSettingsIni);       // (the old key, read in their place)
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void AVLGameMode::SetMusicPick(int32 Pick)
{
	const bool bWasSelect = bMusicSelect;
	bMusicSelect = Pick >= 0;
	if (bMusicSelect)
	{
		MusicChoice = FMath::Clamp(Pick, 0, NumSongs - 1);
	}
	SaveMusicPick();
	UE_LOG(LogSovereignRealms, Log, TEXT("music: %s"), bMusicSelect ? *FString::Printf(TEXT("Select song, %s"), *MusicPickName(MusicChoice)) : TEXT("Auto"));
	if (!bMusicSelect)
	{
		// the song playing goes on and the soundtrack follows it in turn; multiplayer: back to the match's song
		SetMusicPaused(false);
		NetSongSeen = -1.0;
		return;
	}
	if (MusicSetting <= 0.f)
	{
		return;                     // (the music off: the choice is kept for when it is turned on)
	}
	if (MusicChoice == Song && SongPlaying && !SongOver())
	{
		if (!bWasSelect) {}                         // (Auto was playing that very song: it goes on)
		else if (bMusicPaused) { SetMusicPaused(false); }      // (its row clicked while paused: it plays on)
		else { SeekMusic(0.f); }                    // (the row of the song playing: from its start)
		return;
	}
	// the chosen song now, in place of the one playing or on its way
	if (SongLoad.IsValid())
	{
		SongLoad->CancelHandle();
		SongLoad.Reset();
	}
	bSongLoading = false;
	SongFailures = 0;
	NextSong(true);
}

void AVLGameMode::StepMusicSong(int32 Dir)
{
	const int32 From = bMusicSelect ? MusicChoice : FMath::Max(Song, 0);
	SetMusicPick(((From + (Dir < 0 ? -1 : 1)) % NumSongs + NumSongs) % NumSongs);
}

void AVLGameMode::SetMusicPaused(bool bPause)
{
	bPause = bPause && bMusicSelect && SongPlaying != nullptr;
	if (bPause == bMusicPaused)
	{
		return;
	}
	bMusicPaused = bPause;
	const double Now = FPlatformTime::Seconds();
	if (bPause)
	{
		MusicPausedReal = Now;
	}
	else
	{
		SongStartedReal += Now - MusicPausedReal;      // (the song's clock stood still while it was paused)
	}
	if (Music)
	{
		Music->SetPaused(bPause);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("music: %s at %.1f s"), bPause ? TEXT("paused") : TEXT("playing on"), GetSongPosition());
}

float AVLGameMode::GetSongPosition() const
{
	if (!SongPlaying)
	{
		return 0.f;
	}
	const float At = SongStartOffset + float((bMusicPaused ? MusicPausedReal : FPlatformTime::Seconds()) - SongStartedReal);
	const float Length = SongPlaying->GetDuration();
	return FMath::Clamp(At, 0.f, Length > 0.f && Length < 10000.f ? Length : FMath::Max(At, 0.f));
}

void AVLGameMode::SeekMusic(float Seconds)
{
	if (!SongPlaying || !bMusicSelect)
	{
		return;
	}
	const float Length = SongPlaying->GetDuration();
	const float At = FMath::Clamp(Seconds, 0.f, Length > 1.f && Length < 10000.f ? Length - 0.5f : 0.f);
	const double Now = FPlatformTime::Seconds();
	SongStartOffset = At;
	SongStartedReal = Now;
	if (bMusicPaused)
	{
		MusicPausedReal = Now;
	}
	if (Music)
	{
		Music->Play(At);
		Music->SetPaused(bMusicPaused);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("music: to %.1f s of S_Music_%d"), At, Song + 1);
}

FString AVLGameMode::DescribeMusic() const
{
	FString InMemory;
	for (int32 i = 1; i <= NumSongs; ++i)
	{
		const FString Name = FString::Printf(TEXT("S_Music_%d"), i);
		if (FindObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name)))
		{
			InMemory += FString::Printf(TEXT(" %d"), i);
		}
	}
	return FString::Printf(TEXT("setting %.2f, %s, %s; songs in memory:%s"), MusicSetting, Music ? (Music->IsPlaying() ? TEXT("a component, playing") : TEXT("a component, silent")) : TEXT("no component"),
		bSongLoading ? *FString::Printf(TEXT("loading S_Music_%d"), Song + 1) : (SongPlaying ? *SongPlaying->GetName() : TEXT("no song")), InMemory.IsEmpty() ? TEXT(" none") : *InMemory);
}

void AVLGameMode::ApplyMusicSetting(float Setting)
{
	MusicSetting = FMath::Clamp(Setting, 0.f, 1.f);
	if (MusicSetting <= 0.f)
	{
		StopMusic();                // off: nothing plays, nothing stays loaded
	}
	else if (Music && Music->IsPlaying())
	{
		Music->SetVolumeMultiplier(MusicVolume * MusicSetting);     // a song is playing: only its volume changes
	}
	else if (!bSongLoading)
	{
		NextSong(true);             // turned on: a song starts now (not after the next timer or the next song)
	}
	else if (Music)
	{
		Music->SetVolumeMultiplier(MusicVolume * MusicSetting);     // (the one on its way fades in to this volume)
	}
}

void AVLGameMode::StopMusic()
{
	if (Music)
	{
		Music->Stop();
		Music->DestroyComponent();
		Music = nullptr;
	}
	if (SongLoad.IsValid())
	{
		SongLoad->CancelHandle();       // (a load still under way, or the hold on the song loaded)
		SongLoad.Reset();
	}
	SongPlaying = nullptr;
	bSongLoading = false;
	bMusicPaused = false;
}

void AVLGameMode::StartSong(USoundBase* Sound, float FadeSeconds)
{
	SongFailures = 0;
	SongPlaying = Sound;
	SongStartedReal = FPlatformTime::Seconds();
	bMusicPaused = false;           // (a new song plays: a pause was the song before's)
	if (!Music)
	{
		Music = UGameplayStatics::CreateSound2D(this, Sound, MusicVolume * MusicSetting, 1.f, 0.f, nullptr, true, false);
		if (Music)
		{
			Music->bIsUISound = true;       // it plays on through the pause menu
		}
	}
	// multiplayer: the match's song (the host's word, AVLGameState::MusicSong) starts where it is now, in both games
	float StartAt = 0.f;
	if (const AVLGameState* Net = !bMusicSelect && VLNet::IsMultiplayer(this) ? VLNet::State(this) : nullptr; Net && Net->MusicSong == Song)
	{
		NetSongSeen = Net->MusicStartedAt;
		StartAt = float(FMath::Max(0.0, Net->GetServerWorldTimeSeconds() - Net->MusicStartedAt));
		const float Length = Sound->GetDuration();
		if (Length > 0.f && Length < 10000.f && StartAt >= Length - 1.f)
		{
			StartAt = 0.f;          // (its end: the host's next one is on its way)
		}
		if (StartAt > 1.f)
		{
			FadeSeconds = FMath::Min(FadeSeconds, 1.f);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("music: the match's song, S_Music_%d, from %.1f s"), Song + 1, StartAt);
	}
	SongStartOffset = StartAt;
	UE_LOG(LogSovereignRealms, Log, TEXT("music: playing S_Music_%d \"%s\" (%.0f s; track %s)"), Song + 1, *MusicPickName(Song), Sound->GetDuration(), bMusicSelect ? TEXT("Select song") : TEXT("Auto"));
	if (Music)
	{
		Music->SetPaused(false);
		Music->SetSound(Sound);
		Music->FadeIn(FadeSeconds, MusicVolume * MusicSetting, StartAt);      // (as loud as a song has always started)
	}
}

bool AVLGameMode::SongOver() const
{
	if (GEngine && GEngine->UseSound())
	{
		return !Music || !Music->IsPlaying();
	}
	// no sound device (-nosound, as the scripted tests run): nothing plays, the song lasts its length all the same
	if (!SongPlaying)
	{
		return true;
	}
	const float Length = SongPlaying->GetDuration();
	return FPlatformTime::Seconds() - SongStartedReal >= ((Length > 1.f && Length < 10000.f) ? double(Length) : 180.0);
}

void AVLGameMode::TickNetMusic()
{
	AVLGameState* Net = VLNet::State(this);
	if (!Net)
	{
		return;
	}
	// the host: the match's soundtrack goes on at its own pace, its music on or off (the other player hears it)
	if (VLNet::IsHost(this) && !bNetSongLoading && NetSongFailures < NumSongs
		&& (Net->MusicSong < 0 || (NetSongLength > 0.f && FPlatformTime::Seconds() - NetSongStartReal >= NetSongLength)))
	{
		HostNextSong();
	}
	// both: this game's music, on, plays the match's song (until the host's word has come: nothing); Select song is
	// this game's own, played by the tick as in a game alone
	if (bMusicSelect || Net->MusicSong < 0 || Net->MusicSong >= NumSongs || MusicSetting <= 0.f || bSongLoading || SongFailures >= NumSongs)
	{
		return;
	}
	// (just joined, the host's clock is not known here yet: the game state's server time comes a moment after it)
	if (VLNet::IsClient(this) && (GetWorld()->GetTimeSeconds() < 2.0 || Net->GetServerWorldTimeSeconds() + 1.0 < Net->MusicStartedAt))
	{
		return;
	}
	if (Net->MusicSong != Song || Net->MusicStartedAt != NetSongSeen || !SongPlaying)
	{
		NetSongSeen = Net->MusicStartedAt;
		Song = Net->MusicSong - 1;          // (NextSong steps on to it)
		NextSong();
	}
	// (its song over before the host's next is told: it waits for it)
}

void AVLGameMode::HostNextSong()
{
	AVLGameState* Net = VLNet::State(this);
	if (!Net)
	{
		return;
	}
	// the next of the eight (the first: the one picked by chance at the start); loaded for its length, then told
	const int32 Next = ((Net->MusicSong >= 0 ? int32(Net->MusicSong) : Song) + 1 + NumSongs) % NumSongs;
	const FString Name = FString::Printf(TEXT("S_Music_%d"), Next + 1);
	const FSoftObjectPath Path(FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name));
	bNetSongLoading = true;
	TWeakObjectPtr<AVLGameMode> Weak(this);
	TSharedPtr<FStreamableHandle> Load = UAssetManager::GetStreamableManager().RequestAsyncLoad(Path, FStreamableDelegate::CreateLambda([Weak, Path, Next]()
	{
		AVLGameMode* GM = Weak.Get();
		AVLGameState* State = GM ? VLNet::State(GM) : nullptr;
		if (!GM || !State || !GM->bNetSongLoading)
		{
			return;
		}
		GM->bNetSongLoading = false;
		const USoundBase* Sound = Cast<USoundBase>(Path.ResolveObject());
		const float Length = Sound ? Sound->GetDuration() : 0.f;
		State->MusicSong = int8(Next);
		State->MusicStartedAt = State->GetServerWorldTimeSeconds();
		GM->NetSongStartReal = FPlatformTime::Seconds();       // (its end by real time, as it is heard: a long frame slows the world's clock)
		GM->NetSongLength = !Sound ? 1.f : (Length > 1.f && Length < 10000.f ? Length : 180.f);      // (none: on to the next one at once)
		GM->NetSongFailures = Sound ? 0 : GM->NetSongFailures + 1;
		UE_LOG(LogSovereignRealms, Log, TEXT("music: the match's song is S_Music_%d (%.0f s), from %.1f"), Next + 1, GM->NetSongLength, State->MusicStartedAt);
	}), FStreamableManager::AsyncLoadHighPriority);
	NetSongLoad = Load;         // (holds it while it is the match's song; the one before goes with the old handle)
	if (!Load.IsValid())
	{
		bNetSongLoading = false;
		++NetSongFailures;
	}
}

FString AVLGameMode::DescribeSongForNet() const
{
	if (!SongPlaying)
	{
		return TEXT("song=-1 pos=0.0");
	}
	return FString::Printf(TEXT("song=%d pos=%.1f"), Song, SongStartOffset + float(FPlatformTime::Seconds() - SongStartedReal));
}

void AVLGameMode::NextSong(bool bNow)
{
	if (MusicSetting <= 0.f || bSongLoading)
	{
		return;
	}
	if (const AVLGameState* Net = !bMusicSelect && VLNet::IsMultiplayer(this) ? VLNet::State(this) : nullptr)
	{
		if (Net->MusicSong < 0)
		{
			return;                 // (multiplayer: the match's song, once the host has told it: TickNetMusic)
		}
		Song = Net->MusicSong - 1;  // (turned on mid-song: that song, from where it is)
	}
	if (bMusicSelect)
	{
		Song = FMath::Clamp(MusicChoice, 0, NumSongs - 1);     // Select song: the chosen one (the tick moves it on as each ends)
	}
	else
	{
		Song = (Song + 1) % NumSongs;
	}
	const FString Name = FString::Printf(TEXT("S_Music_%d"), Song + 1);
	const FSoftObjectPath Path(FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name));
	if (bNow)
	{
		// The player turned the music on: the song is loaded here and now (only the asset: its sound streams from
		// disk as it plays, so this is quick), its first chunk asked for, and it starts with a short fade.
		TSharedPtr<FStreamableHandle> Load = UAssetManager::GetStreamableManager().RequestSyncLoad(Path);
		USoundBase* Sound = Cast<USoundBase>(Path.ResolveObject());
		if (Sound)
		{
			SongLoad = Load;        // (holds the song while it plays; the one before goes with the old handle)
			UGameplayStatics::PrimeSound(Sound);
			StartSong(Sound, 0.35f);
			return;
		}
		UE_LOG(LogSovereignRealms, Warning, TEXT("music: %s could not be loaded"), *Path.ToString());
		++SongFailures;             // (the game mode's tick tries the next one)
		return;
	}
	// one song after another: loaded in the background (a song is streamed from disk as it plays:
	// Tools/ue/import_audio.py), then played
	bSongLoading = true;
	TWeakObjectPtr<AVLGameMode> Weak(this);
	const int32 Wanted = Song;
	TSharedPtr<FStreamableHandle> Load = UAssetManager::GetStreamableManager().RequestAsyncLoad(Path, FStreamableDelegate::CreateLambda([Weak, Path, Wanted]()
	{
		AVLGameMode* GM = Weak.Get();
		if (!GM || !GM->bSongLoading || GM->Song != Wanted)
		{
			return;
		}
		GM->bSongLoading = false;
		USoundBase* Sound = Cast<USoundBase>(Path.ResolveObject());
		if (GM->MusicSetting <= 0.f || !Sound)
		{
			GM->SongLoad.Reset();
			if (!Sound)
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("music: %s could not be loaded"), *Path.ToString());
				GM->SongFailures++;
			}
			return;
		}
		GM->StartSong(Sound, 3.f);
	}), FStreamableManager::AsyncLoadHighPriority);
	// (the hold on the song before this one goes with the old handle)
	SongLoad = Load;
	if (!Load.IsValid())
	{
		bSongLoading = false;
		++SongFailures;
	}
}

void AVLGameMode::PlayOrderSound(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	AVLGameMode* GM = AVLGameMode::Local(World);
	if (GM && GM->OrderSound && GM->OrderVolume > 0.f && UVLBattle::EffectsVolume > 0.f)
	{
		const float Pitch = 1.f + FMath::FRandRange(-GM->OrderPitchJitter, GM->OrderPitchJitter);
		UGameplayStatics::PlaySound2D(GM, GM->OrderSound, GM->OrderVolume * UVLBattle::EffectsVolume, Pitch);      // (Settings > Sound effects)
		static const IConsoleVariable* Log = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.StepLog"));
		if (Log && Log->GetInt() != 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("order sound t=%.3f vol %.2f pitch %.3f"), World->GetTimeSeconds(), GM->OrderVolume, Pitch);
		}
	}
}

void AVLGameMode::TickShuffle(float DeltaSeconds)
{
	// troops on the march, gathered into groups: each joins the first group whose first member is near enough
	struct FGroup
	{
		AVLKing* First = nullptr;
		TArray<AVLKing*, TInlineAllocator<16>> Members;
		int32 Running = 0;
	};
	TArray<FGroup, TInlineAllocator<8>> Groups;
	const float Radius2 = FMath::Square(ShuffleGroupRadius);
	// (B: the units from the battle's registry, in the order they came into the world)
	FVLOptTiming::FScope Timing(FVLOptTiming::Shuffle);
	const UVLBattle* ShuffleBattle = UVLBattle::Get(this);
	if (!ShuffleBattle)
	{
		ShuffleTimers.Reset();
		return;
	}
	for (AVLKing* U : ShuffleBattle->AllUnits())
	{
		if (!U->IsTroop() || U->IsGarrisoned())
		{
			continue;
		}
		const float Speed = U->GetVelocity().Size2D();
		if (Speed < 40.f || U->GetCharacterMovement()->IsFalling())
		{
			continue;
		}
		FGroup* Group = Groups.FindByPredicate([U, Radius2](const FGroup& G) { return FVector::DistSquared2D(G.First->GetActorLocation(), U->GetActorLocation()) < Radius2; });
		if (!Group)
		{
			Group = &Groups.AddDefaulted_GetRef();
			Group->First = U;
		}
		Group->Members.Add(U);
		Group->Running += Speed > (U->WalkSpeed + U->RunSpeed) * 0.5f ? 1 : 0;
	}
	if (Groups.Num() == 0)
	{
		ShuffleTimers.Reset();              // everyone has stopped: silence
		return;
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AVLKing* Player = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	TMap<TWeakObjectPtr<AVLKing>, float> Next;
	for (const FGroup& G : Groups)
	{
		const int32 N = G.Members.Num();
		const bool bRun = G.Running * 2 > N;
		const float Rate = FMath::Min(ShuffleRate * FMath::Sqrt(float(N)), ShuffleMaxRate) * (bRun ? ShuffleRunBoost : 1.f);
		const float Gap = 1.f / FMath::Max(Rate, 0.1f);
		const float* Had = ShuffleTimers.Find(G.First);
		float Left = (Had ? FMath::Min(*Had, Gap * 1.3f) : FMath::FRandRange(0.f, Gap * 0.5f)) - DeltaSeconds;
		if (Left <= 0.f)
		{
			Left = Gap * FMath::FRandRange(0.75f, 1.25f);       // (at most one a frame per group)
			const AVLKing* From = G.Members[FMath::RandRange(0, N - 1)];
			const FVector At = From->GetFeet();
			const float Far = Player ? Player->ListenDistance(At) : 0.f;
			const float Fade = FMath::Square(FMath::GetMappedRangeValueClamped(FVector2D(ShuffleNear, FMath::Max(ShuffleRange, ShuffleNear + 1.f)), FVector2D(1.f, 0.f), Far));
			// a few sound thinner than a company
			const float Volume = ShuffleVolume * Fade * FMath::GetMappedRangeValueClamped(FVector2D(1.f, 6.f), FVector2D(0.7f, 1.f), float(N)) * (bRun ? ShuffleRunBoost : 1.f) * FMath::FRandRange(0.8f, 1.f)
				* UVLBattle::EffectsVolume;      // (Settings > Sound effects)
			int32 Clip = 0;
			USoundBase* Sound = Volume > 0.004f ? ShuffleSteps.Pick(EVLStepSurface::Carpet, &Clip) : nullptr;
			if (Sound)
			{
				UGameplayStatics::PlaySoundAtLocation(this, Sound, At, Volume, (bRun ? 1.06f : 1.f) * FMath::FRandRange(0.9f, 1.1f), 0.f, ShufflePan);
			}
			static const IConsoleVariable* Log = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.StepLog"));
			if (Log && Log->GetInt() != 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("shuffle t=%.3f group of %d (%s, first %s) %s clip %d vol %.3f rate %.1f/s, %.0f cm from the focus"), GetWorld()->GetTimeSeconds(), N,
					bRun ? TEXT("running") : TEXT("walking"), *G.First->GetDisplayName(), Sound ? TEXT("Carpet") : TEXT("(out of range)"), Clip, Volume, Rate, Far);
			}
		}
		Next.Add(G.First, Left);
	}
	ShuffleTimers = MoveTemp(Next);
}

void AVLGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Ambient && AmbientAtmosphere != UVLSoundscape::AmbienceVolume)
	{
		// Settings > Atmosphere moved: the ambient loop follows at once (its fade-in, if still going, is kept)
		AmbientAtmosphere = UVLSoundscape::AmbienceVolume;
		Ambient->SetVolumeMultiplier(AmbientVolume * AmbientAtmosphere);
	}
	if (!bStartupArgs && !bStandIn)
	{
		// -VLHost=<map> / -VLJoin=<address>: straight into a multiplayer match from the command line (once, from the
		// title screen's world)
		bStartupArgs = true;
		static bool bArgsDone = false;
		if (!bArgsDone && !bMatchOption && !GIsEditor)
		{
			bArgsDone = true;
			FString StartArg;
			if (UVLNetSession* Session = UVLNetSession::Get(this))
			{
				if (FParse::Value(FCommandLine::Get(), TEXT("VLHost="), StartArg))
				{
					Session->Host(this, AVLHUD::MapByName(StartArg));
				}
				else if (FParse::Value(FCommandLine::Get(), TEXT("VLJoin="), StartArg))
				{
					Session->Join(this, StartArg);
				}
			}
		}
	}
	bool bStartNow = !bMatchStarted && bMatchOption && !bStandIn;
	if (bStartNow && bMPOption)
	{
		// a multiplayer match starts when the other player's game has the level up and its King in hand
		const AVLPlayerController* Remote = VLNet::RemoteController(this);
		bStartNow = Remote && Remote->bNetReady && Remote->GetPawn();
	}
	if (bStartNow)
	{
		// opened from the New Game screen (Restart, vl.Map): the match starts at once
		bMatchStarted = true;
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->StartMatch(OptionDifficulty);
			if (bTestWorldOption)
			{
				Battle->SetupTestWorld();
			}
			if (OptionAIvsAI >= 0)
			{
				Battle->SetPlayerAI(true, OptionAIvsAI);
			}
			if (bDuelsOption)
			{
				// (balance: the standard duels on the map's middle ground, then quit: Tools/aivsai.py duels)
				const FString W = UGameplayStatics::ParseOption(OptionsString, TEXT("DuelAt"));
				TArray<FString> XY;
				W.ParseIntoArray(XY, TEXT(","));
				if (XY.Num() == 2)
				{
					FVLDuels::Where = FVector(FCString::Atof(*XY[0]), FCString::Atof(*XY[1]), 0.f);
				}
				// ?Duels=1: the standard set; ?Duels=10.0.0.16_6.5.10.0: those (swordsmen.archers of team 0, then of team 1)
				const FString Set = UGameplayStatics::ParseOption(OptionsString, TEXT("Duels"));
				TArray<FString> Each;
				Set.ParseIntoArray(Each, TEXT("_"));
				bool bAny = false;
				for (const FString& E : Each)
				{
					TArray<FString> N;
					E.ParseIntoArray(N, TEXT("."));
					if (N.Num() == 4 && N[0].StartsWith(TEXT("t")))
					{
						// t<level>.S.A.repeats: swordsmen and archers against a watch tower of that level
						FVLDuels::QueueTower(FCString::Atoi(*N[0].Mid(1)), FCString::Atoi(*N[1]), FCString::Atoi(*N[2]), FMath::Max(1, FCString::Atoi(*N[3])));
						bAny = true;
					}
					else if (N.Num() == 4)
					{
						FVLDuels::Queue(FCString::Atoi(*N[0]), FCString::Atoi(*N[1]), FCString::Atoi(*N[2]), FCString::Atoi(*N[3]), 4);
						bAny = true;
					}
				}
				if (!bAny)
				{
					FVLDuels::QueueStandard();
				}
				FVLDuels::QuitWhenDone();
			}
			if (OptionTimeScale > 0.f && GetWorld()->GetWorldSettings())
			{
				GetWorld()->GetWorldSettings()->SetTimeDilation(FMath::Clamp(OptionTimeScale, 0.1f, 8.f));
			}
		}
	}
	if (bMPOption && bMatchStarted && !bStandIn)
	{
		// the host of a match under way: a side kept for the other player is kept until the match ends (no deadline),
		// and a match that is over closes its code
		UVLBattle* Battle = UVLBattle::Get(this);
		if (bRejoinPending && (!Battle || !Battle->IsPlaying()))
		{
			bRejoinPending = false;
		}
		if (!bLobbyClosed && Battle && Battle->GetState() == EVLMatch::Ended)
		{
			bLobbyClosed = true;
			if (UVLOnline* Online = UVLOnline::Get(this))
			{
				Online->CloseLobby();       // (nobody can join a match that is over: its code finds nothing now)
			}
		}
	}
	if (GetWorld()->IsPaused())
	{
		PollTimer = 1.f;            // only the command inbox, below
	}
	else if (bTroopShuffle)
	{
		TickShuffle(DeltaSeconds);
	}
	const bool bNetMusic = VLNet::IsMultiplayer(this);
	if (bNetMusic)
	{
		TickNetMusic();                         // (multiplayer: the match's song, from where it is)
	}
	if ((!bNetMusic || bMusicSelect) && MusicSetting > 0.f && !bSongLoading && !bMusicPaused && SongFailures < NumSongs && SongOver())
	{
		if (bMusicSelect && SongPlaying)
		{
			// Select song: the song has ended, the next in the list follows (wrapping round) and is the one kept
			MusicChoice = (FMath::Clamp(Song, 0, NumSongs - 1) + 1) % NumSongs;
			SaveMusicPick();
		}
		NextSong();                             // one song after another (Select song: on down the list)
	}
	for (const TWeakObjectPtr<AActor>& Spinner : Spinners)
	{
		if (Spinner.IsValid())
		{
			Spinner->AddActorLocalRotation(FRotator(22.f * DeltaSeconds, 0.f, 0.f));    // the sails, about their axle
		}
	}
#if !UE_BUILD_SHIPPING
	// (recordings and the command inbox are for tests: neither is in a Shipping build)
	if (GRecording.bActive)
	{
		APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
		for (int32 i = GRecording.At.Num() - 1; i >= 0; --i)
		{
			if (GRecording.At[i].Key <= GRecording.Index)
			{
				const FString Cmd = GRecording.At[i].Value;
				GRecording.At.RemoveAt(i);
				if (PC)
				{
					PC->ConsoleCommand(Cmd, true);
				}
			}
		}
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/VL") / FString::Printf(TEXT("%s_%03d.png"), *GRecording.Name, GRecording.Index));
		FScreenshotRequest::RequestScreenshot(Path, false, false);
		if (++GRecording.Index >= GRecording.Frames)
		{
			StopRecording();
		}
	}
	PollTimer += DeltaSeconds;
	if (PollTimer < 0.05f)
	{
		return;
	}
	PollTimer = 0.f;
	// (-VLInbox=<file name>: another inbox, so that two games started from one folder, the host and the joining game of a
	// multiplayer test, each take their own commands)
	static FString InboxName;
	if (InboxName.IsEmpty() && !FParse::Value(FCommandLine::Get(), TEXT("VLInbox="), InboxName))
	{
		InboxName = TEXT("VLCommands.txt");
	}
	const FString Inbox = FPaths::ProjectSavedDir() / FPaths::GetCleanFilename(InboxName);
	if (!IFileManager::Get().FileExists(*Inbox))
	{
		return;
	}
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *Inbox);
	IFileManager::Get().Delete(*Inbox);
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	for (const FString& Raw : Lines)
	{
		const FString Line = Raw.TrimStartAndEnd();
		if (Line.IsEmpty())
		{
			continue;
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("command: %s"), *Line);
		if (PC)
		{
			PC->ConsoleCommand(Line, true);
		}
		else if (GEngine)
		{
			GEngine->Exec(GetWorld(), *Line);
		}
	}
#endif
}
