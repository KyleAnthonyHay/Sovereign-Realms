#include "VLCombatSim.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLKing.h"
#include "VLTroop.h"
#include "VLGrid.h"
#include "VLSwordsmanCombat.h"
#include "VLArcherCombat.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

bool FVLCombatSim::bOn = false;

#if !UE_BUILD_SHIPPING

// (a namespace of its own, not an anonymous one: in a unity build this file shares a translation unit with others whose
// anonymous helpers have the same names, GroundAt in VLCommand.cpp and Esc in VLMatchLog.cpp)
namespace VLCombatSimImpl
{
	struct FSimLine
	{
		float Time = 0.f;
		FString Text;
	};

	struct FSimScenario
	{
		FString Name;
		float Seconds = 60.f;
		bool bWiped = false;
		bool bRazed = false;
		bool bQuiet = false;         // (quiet: it ends once nobody of it has walked or struck for 4 s)
		int32 Seed = -1;             // (seed=N: the random streams start from it, so a repeat is the same repeat for every build compared)
		FString DeadGroup;
		TArray<FSimLine> Lines;
	};

	struct FSimUnit
	{
		TWeakObjectPtr<AVLKing> Unit;
		FString Group, Name, Kind;     // (kept here: a fallen unit is gone before the record is written)
		int32 Team = -1;
		float MaxHealth = 0.f;
		bool bAdopted = false;      // (one of the match's own: not removed at the end)
		bool bDeadLogged = false;
	};

	struct FSimWatch
	{
		TWeakObjectPtr<AActor> Actor;
		FString Name;
		int32 Team = 0;
		float Health = 0.f;         // (as it was: mended to this at the end)
	};

	struct FSimState
	{
		TArray<FSimScenario> Scenarios;
		int32 Index = INDEX_NONE;       // the scenario under way
		bool bQuit = false;
		bool bRunning = false;
		float StartIn = -1.f;           // (-VLSim: seconds until the script starts)
		bool bLineChecked = false;
		// the scenario under way
		float Clock = 0.f;
		int32 NextLine = 0;
		float SampleIn = 0.f;
		float EndHold = 0.f;            // how long its end condition has held
		float QuietFor = 0.f;
		float Pause = 0.f;              // between two scenarios: the field is cleared, the fallen are gone
		TArray<FSimUnit> Units;
		TMap<const AActor*, int32> IndexOf;
		TMap<FString, TArray<int32>> Groups;
		TArray<FSimWatch> Watches;
		FString Samples, Damage, Events;
		int32 NumSamples = 0;
		// the cost: the timing slots as they stood when it began
		double T0[FVLOptTiming::Num] = {};
		int32 C0[FVLOptTiming::Num] = {};
		double Real0 = 0.0;
		int32 Frames = 0;
		bool bTimingWasOn = false;
	};

	FSimState GSim;

	FString Esc(const FString& S)
	{
		return S.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""));
	}

	FVector GroundAt(UWorld* World, float X, float Y)
	{
		FVector P(X, Y, 0.f);
		if (UVLGrid* Grid = UVLGrid::Get(World); Grid && Grid->EnsureBuilt())
		{
			const int32 Node = Grid->NearestNode(FVector(X, Y, 100000.f), 20, Grid->MainRegion());
			if (Node != INDEX_NONE)
			{
				P = Grid->NodePos(Node);
			}
		}
		return P;
	}

	void GroupUnits(const FString& Name, TArray<AVLKing*>& Out)
	{
		Out.Reset();
		if (const TArray<int32>* G = GSim.Groups.Find(Name))
		{
			for (const int32 i : *G)
			{
				if (AVLKing* U = GSim.Units[i].Unit.Get(); U && U->IsAlive())
				{
					Out.Add(U);
				}
			}
		}
	}

	FVector Middle(const TArray<AVLKing*>& Units)
	{
		FVector Sum = FVector::ZeroVector;
		for (const AVLKing* U : Units)
		{
			Sum += U->GetFeet();
		}
		return Units.Num() > 0 ? Sum / Units.Num() : Sum;
	}

	/** That side's standing building nearest X Y (within Within cm), or null. */
	AActor* BuildingAt(const UVLBattle* Battle, int32 Team, float X, float Y, float Within = 3000.f)
	{
		AActor* Best = nullptr;
		float BestD = Within;
		for (const FVLBuildingState& B : Battle->GetBuildings())
		{
			const AActor* A = B.Actor.Get();
			if (A && B.IsAlive() && B.Team == Team && FVector::Dist2D(A->GetActorLocation(), FVector(X, Y, 0.f)) < BestD)
			{
				BestD = FVector::Dist2D(A->GetActorLocation(), FVector(X, Y, 0.f));
				Best = B.Actor.Get();
			}
		}
		return Best;
	}

	void Note(const FString& Text)
	{
		GSim.Events += FString::Printf(TEXT("%s[%.2f,\"%s\"]"), GSim.Events.IsEmpty() ? TEXT("") : TEXT(","), GSim.Clock, *Esc(Text));
	}

	int32 AddUnit(AVLKing* U, const FString& Group, bool bAdopted)
	{
		if (const int32* Have = GSim.IndexOf.Find(U))
		{
			return *Have;
		}
		FSimUnit S;
		S.Unit = U;
		S.Group = Group;
		S.Name = U->GetDisplayName();
		S.Kind = U->GetKind();
		S.Team = U->Team;
		S.MaxHealth = U->KindRules().Health;
		S.bAdopted = bAdopted;
		const int32 i = GSim.Units.Add(S);
		GSim.IndexOf.Add(U, i);
		GSim.Groups.FindOrAdd(Group).Add(i);
		return i;
	}

	/** What an actor is called in the record: a unit of the scenario by its number, a building "B:<name>", else its name. */
	FString RefOf(const UVLBattle* Battle, const AActor* A)
	{
		if (!A)
		{
			return TEXT("null");
		}
		if (const int32* i = GSim.IndexOf.Find(A))
		{
			return FString::FromInt(*i);
		}
		if (const FVLBuildingState* B = Battle->FindBuilding(A))
		{
			return FString::Printf(TEXT("\"B:%s\""), *Esc(B->Name));
		}
		if (const AVLKing* K = Cast<AVLKing>(A))
		{
			return FString::Printf(TEXT("\"U:%s\""), *Esc(K->GetDisplayName()));
		}
		return FString::Printf(TEXT("\"A:%s\""), *Esc(A->GetName()));
	}

	void Run(UVLBattle* Battle, const FString& Line)
	{
		UWorld* World = Battle->GetWorld();
		UVLCommand* Command = UVLCommand::Get(World);
		TArray<FString> W;
		Line.ParseIntoArrayWS(W);
		if (W.Num() == 0 || !Command)
		{
			return;
		}
		const FString& Op = W[0];
		auto Has = [&W](const TCHAR* Word) { return W.ContainsByPredicate([Word](const FString& A) { return A.Equals(Word, ESearchCase::IgnoreCase); }); };
		auto Num = [&W](int32 i, float Default = 0.f) { return W.IsValidIndex(i) ? FCString::Atof(*W[i]) : Default; };
		TArray<AVLKing*> Units;
		if (W.Num() > 1)
		{
			GroupUnits(W[1], Units);
		}
		Note(Line);
		UE_LOG(LogSovereignRealms, Log, TEXT("sim %.2f: %s"), GSim.Clock, *Line);
		if (Op == TEXT("spawn") && W.Num() >= 7)
		{
			const int32 Team = FCString::Atoi(*W[3]);
			const int32 Count = FMath::Clamp(FCString::Atoi(*W[6]), 1, 400);
			const float Yaw = Num(7, Team == 0 ? 0.f : 180.f);
			const int32 Cols = FMath::Max(1, int32(Num(8, 5.f)));
			const int32 Rows = FMath::DivideAndRoundUp(Count, Cols);
			for (int32 i = 0; i < Count; ++i)
			{
				const float X = Num(4) + ((i / Cols) - (Rows - 1) * 0.5f) * 130.f * (Team == 0 ? -1.f : 1.f);     // (the first rank towards the foe)
				const float Y = Num(5) + ((i % Cols) - (FMath::Min(Cols, Count) - 1) * 0.5f) * 130.f;
				if (AVLTroop* T = Battle->SpawnTroop(W[2], Team, GroundAt(World, X, Y), Yaw))
				{
					AddUnit(T, W[1], false);
				}
			}
		}
		else if (Op == TEXT("adopt") && W.Num() >= 3)
		{
			const FString Name = FString::Join(TArrayView<const FString>(W).RightChop(2), TEXT(" "));
			for (TActorIterator<AVLKing> It(World); It; ++It)
			{
				if (It->IsAlive() && It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
				{
					AddUnit(*It, W[1], true);
				}
			}
		}
		else if (Op == TEXT("order") && Units.Num() > 0 && W.Num() >= 4)
		{
			Command->Select(Units);
			Units[0]->OrderOn(Units, nullptr, GroundAt(World, Num(2), Num(3)), Has(TEXT("run")), Has(TEXT("queue")));
		}
		else if (Op == TEXT("attack") && Units.Num() > 0 && W.Num() >= 3)
		{
			TArray<AVLKing*> Foes;
			GroupUnits(W[2], Foes);
			AVLKing* Foe = nullptr;
			if (W.IsValidIndex(3) && W[3].IsNumeric())
			{
				Foe = Foes.IsValidIndex(FCString::Atoi(*W[3])) ? Foes[FCString::Atoi(*W[3])] : nullptr;
			}
			else
			{
				const FVector Mid = Middle(Foes);
				float Best = TNumericLimits<float>::Max();
				for (AVLKing* F : Foes)
				{
					if (const float D = FVector::DistSquared2D(F->GetFeet(), Mid); D < Best)
					{
						Best = D;
						Foe = F;
					}
				}
			}
			if (Foe)
			{
				Command->Select(Units);
				Units[0]->OrderOn(Units, Foe, Foe->GetFeet(), Has(TEXT("run")), Has(TEXT("queue")));
				Note(FString::Printf(TEXT("target %d"), GSim.IndexOf.FindRef(Foe)));
			}
		}
		else if (Op == TEXT("attackb") && Units.Num() > 0 && W.Num() >= 5)
		{
			if (AActor* B = BuildingAt(Battle, FCString::Atoi(*W[2]), Num(3), Num(4)))
			{
				Command->Select(Units);
				Units[0]->OrderOn(Units, B, B->GetActorLocation(), false, Has(TEXT("queue")));
			}
			else
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("sim: no building of team %s near %s %s"), *W[2], *W[3], *W[4]);
			}
		}
		else if (Op == TEXT("needb") && W.Num() >= 5)
		{
			// a finished building of that side there: the one standing within 25 m, else a site laid and finished now
			const int32 Team = FCString::Atoi(*W[1]);
			if (!BuildingAt(Battle, Team, Num(2), Num(3), 2500.f))
			{
				// (away from its castle a site needs a Builder of that side: one for the moment it is laid)
				AVLTroop* Builder = nullptr;
				if (const AActor* Castle = Battle->GetCastle(Team))
				{
					Builder = Battle->SpawnTroop(TEXT("Builder"), Team, GroundAt(World, Castle->GetActorLocation().X + 1800.f, Castle->GetActorLocation().Y + 1800.f), 0.f);
				}
				const TCHAR* Side = Team == 1 ? TEXT(" enemy") : TEXT("");
				if (APlayerController* PC = World->GetFirstPlayerController())
				{
					PC->ConsoleCommand(FString::Printf(TEXT("vl.Give gold 3000%s"), Side), true);
					PC->ConsoleCommand(FString::Printf(TEXT("vl.Build %s %s %s 0%s near"), *W[4], *W[2], *W[3], Side), true);
					for (const TCHAR* Name : { TEXT("Barracks"), TEXT("Watch_Tower"), TEXT("Farm"), TEXT("Archery_Range") })
					{
						PC->ConsoleCommand(FString::Printf(TEXT("vl.FinishSite %s%s"), Name, Side), true);
					}
				}
				if (Builder)
				{
					Battle->Damage(Builder, 1e6f, nullptr, 1 - Team);
				}
			}
		}
		else if (Op == TEXT("amove") && Units.Num() > 0 && W.Num() >= 4)
		{
			Command->Select(Units);
			Command->OrderAttackMove(Units, GroundAt(World, Num(2), Num(3)), Has(TEXT("run")), Command->SelectionFormation(), Has(TEXT("queue")));
		}
		else if (Op == TEXT("hold") && Units.Num() > 0)
		{
			Command->OrderHold(Units);
		}
		else if (Op == TEXT("stop") && Units.Num() > 0)
		{
			Command->OrderStop(Units);
		}
		else if (Op == TEXT("stance") && W.Num() >= 3)
		{
			const EVLStance S = W[2].StartsWith(TEXT("d"), ESearchCase::IgnoreCase) ? EVLStance::Defensive : (W[2].StartsWith(TEXT("h"), ESearchCase::IgnoreCase) ? EVLStance::Hold : EVLStance::Aggressive);
			for (AVLKing* U : Units)
			{
				U->Stance = S;          // (as UVLCommand::CycleStance: the post is where it stands)
				U->Post = U->GetFeet();
			}
		}
		else if (Op == TEXT("form") && W.Num() >= 3)
		{
			Command->Select(Units);
			Command->SetFormationByName(W[2]);
		}
		else if (Op == TEXT("platoon") && W.Num() >= 3)
		{
			Command->AssignPlatoon(FCString::Atoi(*W[2]) - 1, Units);
		}
		else if (Op == TEXT("follow") && Units.Num() > 0 && W.Num() >= 3)
		{
			TArray<AVLKing*> Leaders;
			GroupUnits(W[2], Leaders);
			if (Leaders.Num() > 0)
			{
				Command->OrderFollow(Units, Leaders[0]);
			}
		}
		else if (Op == TEXT("sel"))
		{
			Command->Select(Units);
		}
		else if (Op == TEXT("watch") && W.Num() >= 4)
		{
			if (AActor* B = BuildingAt(Battle, FCString::Atoi(*W[1]), Num(2), Num(3)))
			{
				FSimWatch Watch;
				Watch.Actor = B;
				Watch.Name = Battle->FindBuilding(B)->Name;
				Watch.Team = FCString::Atoi(*W[1]);
				Watch.Health = Battle->FindBuilding(B)->MaxHealth;
				Battle->FindBuilding(B)->Health = Watch.Health;      // (whole at the start)
				GSim.Watches.Add(Watch);
			}
			else
			{
				UE_LOG(LogSovereignRealms, Warning, TEXT("sim: no building of team %s near %s %s to watch"), *W[1], *W[2], *W[3]);
			}
		}
		else if (Op == TEXT("cmd") && W.Num() >= 2)
		{
			const FString Cmd = Line.TrimStart().Mid(3).TrimStart();
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				PC->ConsoleCommand(Cmd, true);
			}
			else if (GEngine)
			{
				GEngine->Exec(World, *Cmd);
			}
		}
		else
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("sim: not understood (or nobody left to take it): %s"), *Line);
		}
	}

	void Sample(UVLBattle* Battle)
	{
		UWorld* World = Battle->GetWorld();
		const UVLCommand* Command = UVLCommand::Get(World);
		const double Now = World->GetTimeSeconds();
		FString Row;
		for (int32 i = 0; i < GSim.Units.Num(); ++i)
		{
			FSimUnit& S = GSim.Units[i];
			AVLKing* U = S.Unit.Get();
			if (!U || U->IsDead())
			{
				if (!S.bDeadLogged)
				{
					S.bDeadLogged = true;
					Row += FString::Printf(TEXT("%s[%d,0,0,0,0,0,null,16384,99,0]"), Row.IsEmpty() ? TEXT("") : TEXT(","), i);
				}
				continue;
			}
			const UVLSwordsmanCombat* Sword = UVLSwordsmanCombat::For(U, false);
			const UVLArcherCombat* Bow = UVLArcherCombat::For(U, false);
			AActor* Target = nullptr;
			bool bAttacking = false;
			double Last = -1000.0;
			if (Sword)
			{
				bAttacking |= Sword->IsAttacking();
				Target = Sword->IsAttacking() ? Sword->GetTarget() : nullptr;
				Last = FMath::Max(Last, Sword->GetLastSwingAt());
			}
			if (Bow)
			{
				bAttacking |= Bow->IsAttacking();
				Target = Target ? Target : (Bow->IsAttacking() ? Bow->GetTarget() : Bow->GetMoveTarget());
				Last = FMath::Max(Last, Bow->GetLastShotAt());
			}
			const FVector F = U->GetFeet();
			int32 Flags = 0;
			Flags |= U->HasOrder() ? 1 : 0;
			Flags |= U->bAttackMove ? 2 : 0;
			Flags |= U->bMoveOrder ? 4 : 0;
			Flags |= U->bAutoAttack ? 8 : 0;
			Flags |= U->IsHoldStance() ? 16 : 0;
			Flags |= U->IsGarrisoned() ? 32 : 0;
			Flags |= Command && Command->HasSavedWalk(U) ? 64 : 0;
			Flags |= Command && Command->HasSavedAttack(U) ? 128 : 0;
			Flags |= Battle->IsReturningToPost(U) ? 256 : 0;
			Flags |= Command && Command->IsFormationMarch(U) ? 512 : 0;
			Flags |= Command && Command->ApproachTargetOf(U) ? 1024 : 0;
			Flags |= Command && Command->FollowedBy(U) ? 2048 : 0;
			Flags |= bAttacking ? 4096 : 0;
			Flags |= U->Stance == EVLStance::Defensive ? 8192 : 0;
			const float ToTarget = Target ? Battle->DistanceTo(Target, F) : 0.f;
			Row += FString::Printf(TEXT("%s[%d,%d,%d,%d,%d,%d,%s,%d,%.1f,%d]"), Row.IsEmpty() ? TEXT("") : TEXT(","), i, FMath::RoundToInt32(F.X), FMath::RoundToInt32(F.Y), FMath::RoundToInt32(F.Z),
				FMath::RoundToInt32(U->GetHealth()), FMath::RoundToInt32(U->GetVelocity().Size2D()), *RefOf(Battle, Target), Flags, float(FMath::Min(Now - Last, 99.0)), FMath::RoundToInt32(ToTarget));
		}
		FString Watch;
		for (const FSimWatch& Wt : GSim.Watches)
		{
			const FVLBuildingState* B = Wt.Actor.IsValid() ? Battle->FindBuilding(Wt.Actor.Get()) : nullptr;
			Watch += FString::Printf(TEXT("%s%d"), Watch.IsEmpty() ? TEXT("") : TEXT(","), B && B->IsAlive() ? FMath::RoundToInt32(B->Health) : 0);
		}
		GSim.Samples += FString::Printf(TEXT("%s\n[%.2f,[%s],[%s]]"), GSim.NumSamples > 0 ? TEXT(",") : TEXT(""), GSim.Clock, *Row, *Watch);
		++GSim.NumSamples;
	}

	void Begin(UVLBattle* Battle)
	{
		const FSimScenario& Sc = GSim.Scenarios[GSim.Index];
		GSim.Clock = 0.f;
		GSim.NextLine = 0;
		GSim.SampleIn = 0.f;
		GSim.EndHold = 0.f;
		GSim.QuietFor = 0.f;
		GSim.Units.Reset();
		GSim.IndexOf.Reset();
		GSim.Groups.Reset();
		GSim.Watches.Reset();
		GSim.Samples.Reset();
		GSim.Damage.Reset();
		GSim.Events.Reset();
		GSim.NumSamples = 0;
		GSim.bTimingWasOn = FVLOptTiming::bOn;
		FVLOptTiming::bOn = true;
		for (int32 i = 0; i < FVLOptTiming::Num; ++i)
		{
			GSim.T0[i] = FVLOptTiming::Seconds[i];
			GSim.C0[i] = FVLOptTiming::Calls[i];
		}
		GSim.Real0 = FPlatformTime::Seconds();
		GSim.Frames = 0;
		if (Sc.Seed >= 0)
		{
			FMath::RandInit(Sc.Seed);
			FMath::SRandInit(Sc.Seed);
		}
		FVLCombatSim::bOn = true;
		UE_LOG(LogSovereignRealms, Log, TEXT("sim: scenario %s begins (%d of %d, %.0f s at most)"), *Sc.Name, GSim.Index + 1, GSim.Scenarios.Num(), Sc.Seconds);
	}

	void End(UVLBattle* Battle)
	{
		const FSimScenario& Sc = GSim.Scenarios[GSim.Index];
		UWorld* World = Battle->GetWorld();
		Sample(Battle);
		FVLCombatSim::bOn = false;
		const double Real = FPlatformTime::Seconds() - GSim.Real0;
		static const TCHAR* const Slots[FVLOptTiming::Num] = { TEXT("steer"), TEXT("battle_tick"), TEXT("auto_combat"), TEXT("arrows"), TEXT("hud_world"), TEXT("shuffle"), TEXT("ambience"), TEXT("minimap") };
		FString Perf = FString::Printf(TEXT("\"frames\":%d,\"real_seconds\":%.3f,\"frame_ms\":%.4f"), GSim.Frames, Real, GSim.Frames > 0 ? Real * 1000.0 / GSim.Frames : 0.0);
		for (int32 i = 0; i < FVLOptTiming::Num; ++i)
		{
			const double Sec = FVLOptTiming::Seconds[i] - GSim.T0[i];
			const int32 Calls = FVLOptTiming::Calls[i] - GSim.C0[i];
			Perf += FString::Printf(TEXT(",\"%s_ms_frame\":%.4f,\"%s_ms_call\":%.4f"), Slots[i], GSim.Frames > 0 ? Sec * 1000.0 / GSim.Frames : 0.0, Slots[i], Calls > 0 ? Sec * 1000.0 / Calls : 0.0);
		}
		FVLOptTiming::bOn = GSim.bTimingWasOn;
		FString UnitsJson;
		for (int32 i = 0; i < GSim.Units.Num(); ++i)
		{
			const FSimUnit& S = GSim.Units[i];
			UnitsJson += FString::Printf(TEXT("%s\n{\"i\":%d,\"group\":\"%s\",\"name\":\"%s\",\"team\":%d,\"kind\":\"%s\",\"maxhp\":%.0f}"), i > 0 ? TEXT(",") : TEXT(""), i, *Esc(S.Group),
				*Esc(S.Name), S.Team, *S.Kind, S.MaxHealth);
		}
		FString WatchJson;
		for (const FSimWatch& Wt : GSim.Watches)
		{
			WatchJson += FString::Printf(TEXT("%s{\"name\":\"%s\",\"team\":%d,\"health\":%.0f}"), WatchJson.IsEmpty() ? TEXT("") : TEXT(","), *Esc(Wt.Name), Wt.Team, Wt.Health);
		}
		const FString Json = FString::Printf(TEXT("{\"name\":\"%s\",\"map\":\"%s\",\"seconds\":%.2f,\"limit\":%.1f,\"perf\":{%s},\n\"units\":[%s],\n\"watch\":[%s],\n\"events\":[%s],\n\"damage\":[%s],\n\"samples\":[%s]}\n"),
			*Esc(Sc.Name), *World->GetMapName(), GSim.Clock, Sc.Seconds, *Perf, *UnitsJson, *WatchJson, *GSim.Events, *GSim.Damage, *GSim.Samples);
		const FString Path = FPaths::ProjectSavedDir() / TEXT("CombatSim") / (Sc.Name + TEXT(".json"));
		FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogSovereignRealms, Log, TEXT("sim: scenario %s ended after %.1f s: %d unit(s), %d sample(s) -> %s"), *Sc.Name, GSim.Clock, GSim.Units.Num(), GSim.NumSamples, *Path);
		// the field is cleared: everyone the scenario brought falls, the buildings it watched are mended
		for (const FSimUnit& S : GSim.Units)
		{
			if (AVLKing* U = S.Unit.Get(); U && U->IsAlive() && !S.bAdopted)
			{
				Battle->Damage(U, 1e6f, nullptr, 1 - U->Team);
			}
		}
		for (const FSimWatch& Wt : GSim.Watches)
		{
			if (FVLBuildingState* B = Wt.Actor.IsValid() ? Battle->FindBuilding(Wt.Actor.Get()) : nullptr; B && B->IsAlive())
			{
				B->Health = Wt.Health;
			}
		}
		if (UVLCommand* Command = UVLCommand::Get(World))
		{
			Command->ClearSelection();
		}
		GSim.Units.Reset();
		GSim.IndexOf.Reset();
		GSim.Groups.Reset();
		GSim.Pause = 5.f;
	}

	bool Load(const FString& InPath)
	{
		FString Path = InPath;
		if (!IFileManager::Get().FileExists(*Path))
		{
			Path = FPaths::ProjectSavedDir() / TEXT("CombatSim/scripts") / InPath;
		}
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("sim: no script %s"), *InPath);
			return false;
		}
		GSim = FSimState();
		for (const FString& Raw : Lines)
		{
			const FString Line = Raw.TrimStartAndEnd();
			if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
			{
				continue;
			}
			TArray<FString> W;
			Line.ParseIntoArrayWS(W);
			if (W[0] == TEXT("quit"))
			{
				GSim.bQuit = true;
			}
			else if (W[0] == TEXT("scenario") && W.Num() >= 3)
			{
				FSimScenario Sc;
				Sc.Name = W[1];
				Sc.Seconds = FCString::Atof(*W[2]);
				for (int32 i = 3; i < W.Num(); ++i)
				{
					Sc.bWiped |= W[i] == TEXT("wiped");
					Sc.bRazed |= W[i] == TEXT("razed");
					Sc.bQuiet |= W[i] == TEXT("quiet");
					if (W[i].StartsWith(TEXT("seed=")))
					{
						Sc.Seed = FCString::Atoi(*W[i].Mid(5));
					}
					if (W[i].StartsWith(TEXT("dead=")))
					{
						Sc.DeadGroup = W[i].Mid(5);
					}
				}
				GSim.Scenarios.Add(Sc);
			}
			else if (GSim.Scenarios.Num() > 0 && W.Num() >= 2 && W[0].IsNumeric())
			{
				FSimLine L;
				L.Time = FCString::Atof(*W[0]);
				L.Text = Line.Mid(W[0].Len()).TrimStart();
				GSim.Scenarios.Last().Lines.Add(L);
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("sim: %d scenario(s) from %s"), GSim.Scenarios.Num(), *Path);
		GSim.bRunning = GSim.Scenarios.Num() > 0;
		GSim.Index = INDEX_NONE;
		GSim.Pause = 0.5f;
		GSim.bLineChecked = true;
		return GSim.bRunning;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdSim(TEXT("vl.Sim"), TEXT("vl.Sim <script file> | stop: run a script of battle scenarios on the game's clock and record each to Saved/CombatSim/<name>.json (VLCombatSim.h; Tools/combat_sim.py)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLBattle* Battle = UVLBattle::Get(World);
			if (!Battle || Args.Num() == 0)
			{
				return;
			}
			if (Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase))
			{
				if (GSim.bRunning && GSim.Index != INDEX_NONE && FVLCombatSim::bOn)
				{
					End(Battle);
				}
				GSim.bRunning = false;
				return;
			}
			Load(FString::Join(Args, TEXT(" ")));
		}));
}

void FVLCombatSim::OnDamage(const UVLBattle* Battle, const AActor* Target, const AActor* By, float Amount)
{
	using namespace VLCombatSimImpl;
	if (!bOn || !Battle || !Target)
	{
		return;
	}
	// (only what touches the scenario: its units struck or striking, the buildings it watches)
	const bool bMine = GSim.IndexOf.Contains(Target) || (By && GSim.IndexOf.Contains(By)) || GSim.Watches.ContainsByPredicate([Target](const FSimWatch& W) { return W.Actor.Get() == Target; });
	if (bMine)
	{
		GSim.Damage += FString::Printf(TEXT("%s[%.2f,%s,%s,%.0f]"), GSim.Damage.IsEmpty() ? TEXT("") : TEXT(","), GSim.Clock, *RefOf(Battle, By), *RefOf(Battle, Target), Amount);
	}
}

void FVLCombatSim::Tick(UVLBattle* Battle, float Dt)
{
	using namespace VLCombatSimImpl;
	if (!Battle || Battle->GetState() != EVLMatch::Playing)
	{
		return;
	}
	if (!GSim.bLineChecked)
	{
		GSim.bLineChecked = true;
		FString Script;
		if (FParse::Value(FCommandLine::Get(), TEXT("VLSim="), Script))
		{
			GSim.StartIn = 3.f;
		}
	}
	if (GSim.StartIn >= 0.f)
	{
		GSim.StartIn -= Dt;
		if (GSim.StartIn < 0.f)
		{
			FString Script;
			FParse::Value(FCommandLine::Get(), TEXT("VLSim="), Script);
			if (!Load(Script) && FParse::Param(FCommandLine::Get(), TEXT("VLSimQuit")))
			{
				FPlatformMisc::RequestExit(false);
			}
		}
		return;
	}
	if (!GSim.bRunning)
	{
		return;
	}
	if (GSim.Pause > 0.f)
	{
		GSim.Pause -= Dt;
		if (GSim.Pause > 0.f)
		{
			return;
		}
		if (++GSim.Index >= GSim.Scenarios.Num())
		{
			GSim.bRunning = false;
			UE_LOG(LogSovereignRealms, Log, TEXT("sim: the script is through (%d scenario(s))"), GSim.Scenarios.Num());
			if (GSim.bQuit)
			{
				FPlatformMisc::RequestExit(false);
			}
			return;
		}
		Begin(Battle);
	}
	const FSimScenario& Sc = GSim.Scenarios[GSim.Index];
	while (GSim.NextLine < Sc.Lines.Num() && Sc.Lines[GSim.NextLine].Time <= GSim.Clock)
	{
		Run(Battle, Sc.Lines[GSim.NextLine++].Text);
	}
	GSim.SampleIn -= Dt;
	if (GSim.SampleIn <= 0.f)
	{
		GSim.SampleIn += 0.25f;
		Sample(Battle);
	}
	GSim.Clock += Dt;
	++GSim.Frames;
	// its end: the time is up, or (once every order has been given) its condition has held for a second
	bool bDone = false;
	if (GSim.NextLine >= Sc.Lines.Num() && GSim.Clock > 3.f)
	{
		if (Sc.bWiped)
		{
			int32 Alive[2] = { 0, 0 };
			bool bSide[2] = { false, false };
			for (const FSimUnit& S : GSim.Units)
			{
				if (const AVLKing* U = S.Unit.Get(); U && (U->Team == 0 || U->Team == 1))
				{
					bSide[U->Team] = true;
					Alive[U->Team] += U->IsAlive() ? 1 : 0;
				}
			}
			bDone |= (bSide[0] && Alive[0] == 0) || (bSide[1] && Alive[1] == 0);
		}
		if (!Sc.DeadGroup.IsEmpty())
		{
			TArray<AVLKing*> Left;
			GroupUnits(Sc.DeadGroup, Left);
			bDone |= Left.Num() == 0;
		}
		if (Sc.bQuiet)
		{
			bool bStill = GSim.Clock > 6.f;
			const double Now = Battle->GetWorld()->GetTimeSeconds();
			for (const FSimUnit& S : GSim.Units)
			{
				if (AVLKing* U = S.Unit.Get(); U && U->IsAlive())
				{
					const UVLSwordsmanCombat* Sword = UVLSwordsmanCombat::For(U, false);
					const UVLArcherCombat* Bow = UVLArcherCombat::For(U, false);
					bStill &= !U->HasOrder() && U->GetVelocity().Size2D() < 20.f && (!Sword || Now - Sword->GetLastSwingAt() > 4.0) && (!Bow || Now - Bow->GetLastShotAt() > 5.0)
						&& Now - U->LastStruckTime > 4.0;
				}
			}
			GSim.QuietFor = bStill ? GSim.QuietFor + Dt : 0.f;
			bDone |= GSim.QuietFor >= 3.f;
		}
		if (Sc.bRazed && GSim.Watches.Num() > 0)
		{
			bool bAll = true;
			for (const FSimWatch& Wt : GSim.Watches)
			{
				const FVLBuildingState* B = Wt.Actor.IsValid() ? Battle->FindBuilding(Wt.Actor.Get()) : nullptr;
				bAll &= !B || !B->IsAlive();
			}
			bDone |= bAll;
		}
	}
	GSim.EndHold = bDone ? GSim.EndHold + Dt : 0.f;
	if (GSim.Clock >= Sc.Seconds || GSim.EndHold >= 1.f)
	{
		End(Battle);
	}
}

#else

void FVLCombatSim::OnDamage(const UVLBattle*, const AActor*, const AActor*, float) {}
void FVLCombatSim::Tick(UVLBattle*, float) {}

#endif
