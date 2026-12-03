// The shared Niagara library's player: pooled, culled by distance, capped. See VLFX.h.

#include "VLFX.h"
#include "SovereignRealms.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarFxEnable(TEXT("vl.FX.Enable"), 1, TEXT("0: no Niagara effects of the shared library (/Game/FX/vfx) at all"));
	TAutoConsoleVariable<float> CVarFxDistance(TEXT("vl.FX.Distance"), 1.f, TEXT("scales how far from the camera each effect of the shared library is still shown (1: as tuned)"));
	TAutoConsoleVariable<int32> CVarFxPerFrame(TEXT("vl.FX.PerFrame"), 12, TEXT("at most this many new one-shot effects a frame; the rest of that frame's are left out"));
	TAutoConsoleVariable<float> CVarFxCaps(TEXT("vl.FX.Caps"), 1.f, TEXT("scales how many of each effect may be alive at once (1: as tuned)"));

	struct FVLFxKind
	{
		const TCHAR* Name;      // the asset, /Game/FX/vfx/<Name>
		bool bLoop;
		float Seconds;          // a burst: how long it is counted alive (its longest particle)
		float Reach;            // cm from the camera beyond which it is not shown
		int32 MaxLive;          // of this kind at once
		bool bThin;             // small and frequent: every second one is left out beyond half its reach
	};

	const FVLFxKind& KindOf(EVLFx Kind)
	{
		// (the reaches: the overview camera stands 60 to 250 m from what it looks at)
		static const FVLFxKind K[int32(EVLFx::Count)] = {
			{ TEXT("NS_Dust_Puff"), false, 1.2f, 22000.f, 28, true },
			{ TEXT("NS_Dust_Burst"), false, 2.6f, 45000.f, 24, false },
			{ TEXT("NS_Smoke_Column"), true, 3.5f, 45000.f, 28, false },
			{ TEXT("NS_Fire_Small"), true, 1.0f, 30000.f, 32, false },
			{ TEXT("NS_Fire_Medium"), true, 1.2f, 40000.f, 20, false },
			{ TEXT("NS_Embers"), true, 2.0f, 25000.f, 12, false },
			{ TEXT("NS_Impact_Wood"), false, 1.2f, 20000.f, 20, true },
			{ TEXT("NS_Impact_Stone"), false, 1.2f, 20000.f, 20, true },
			{ TEXT("NS_Impact_Dirt"), false, 1.3f, 26000.f, 12, false },
			{ TEXT("NS_Debris_Burst"), false, 2.2f, 40000.f, 10, false },
		};
		return K[FMath::Clamp(int32(Kind), 0, int32(EVLFx::Count) - 1)];
	}
}

UVLFX* UVLFX::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLFX>() : nullptr;
}

bool UVLFX::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

const TCHAR* UVLFX::NameOf(EVLFx Kind)
{
	return KindOf(Kind).Name;
}

bool UVLFX::IsLoop(EVLFx Kind)
{
	return KindOf(Kind).bLoop;
}

EVLFx UVLFX::KindByName(const FString& Name)
{
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		const FString Full = KindOf(EVLFx(i)).Name;
		if (Full.Equals(Name, ESearchCase::IgnoreCase) || Full.RightChop(3).Equals(Name, ESearchCase::IgnoreCase))
		{
			return EVLFx(i);
		}
	}
	return EVLFx::Count;
}

UNiagaraSystem* UVLFX::System(EVLFx Kind)
{
	const int32 i = int32(Kind);
	if (i < 0 || i >= int32(EVLFx::Count))
	{
		return nullptr;
	}
	if (!bLooked[i])
	{
		bLooked[i] = true;
		const FString Name = KindOf(Kind).Name;
		Systems[i] = LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/FX/vfx/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Systems[i])
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("fx: /Game/FX/vfx/%s is missing: that effect is not shown"), *Name);
		}
	}
	return Systems[i];
}

FVector UVLFX::ViewPoint() const
{
	const UWorld* World = GetWorld();
	if (const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
	{
		FVector Eye;
		FRotator Rot;
		PC->GetPlayerViewPoint(Eye, Rot);
		return Eye;
	}
	return FVector::ZeroVector;
}

int32 UVLFX::NumLiveBursts() const
{
	int32 N = 0;
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		N += LiveUntil[i].Num();
	}
	return N;
}

void UVLFX::Tick(float DeltaSeconds)
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		LiveUntil[i].RemoveAllSwap([Now](double T) { return T <= Now; }, EAllowShrinking::No);
	}
	Loops.RemoveAllSwap([](const TObjectPtr<UNiagaraComponent>& C) { return !IsValid(C); }, EAllowShrinking::No);
}

bool UVLFX::Play(const UObject* WorldContext, EVLFx Kind, const FVector& At, const FRotator& Rotation, float Scale)
{
	UVLFX* Fx = Get(WorldContext);
	return Fx && Fx->Burst(Kind, At, Rotation, Scale);
}

bool UVLFX::Burst(EVLFx Kind, const FVector& At, const FRotator& Rotation, float Scale, const FLinearColor* Tint, const FLinearColor* Tint2)
{
	UWorld* World = GetWorld();
	const int32 i = int32(Kind);
	if (!World || i < 0 || i >= int32(EVLFx::Count) || CVarFxEnable.GetValueOnGameThread() == 0 || World->GetNetMode() == NM_DedicatedServer)
	{
		return false;
	}
	const FVLFxKind& K = KindOf(Kind);
	UNiagaraSystem* Sys = System(Kind);
	if (!Sys)
	{
		return false;
	}
	// by distance, by the cap of its kind, by this frame's budget
	const float Reach = K.Reach * FMath::Max(CVarFxDistance.GetValueOnGameThread(), 0.f);
	const float Far = ViewDistance(At);
	bool bShow = Far <= Reach;
	if (bShow && K.bThin && Far > Reach * 0.5f)
	{
		bShow = (++Alternate[i] & 1) != 0;
	}
	const double Now = World->GetTimeSeconds();
	LiveUntil[i].RemoveAllSwap([Now](double T) { return T <= Now; }, EAllowShrinking::No);
	bShow = bShow && LiveUntil[i].Num() < FMath::Max(1, FMath::RoundToInt(K.MaxLive * CVarFxCaps.GetValueOnGameThread()));
	if (bShow)
	{
		if (BudgetFrame != GFrameCounter)
		{
			BudgetFrame = GFrameCounter;
			BudgetUsed = 0;
		}
		bShow = BudgetUsed < CVarFxPerFrame.GetValueOnGameThread();
	}
	if (!bShow)
	{
		++LeftOut[i];
		return false;
	}
	UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, At, Rotation, FVector(Scale), true, true, ENCPoolMethod::AutoRelease, true);
	if (!C)
	{
		++LeftOut[i];
		return false;
	}
	C->SetVariableFloat(TEXT("Scale"), Scale);       // (User.Scale, where a system has it)
	if (Tint)
	{
		C->SetVariableLinearColor(TEXT("Tint"), *Tint);
	}
	if (Tint2)
	{
		C->SetVariableLinearColor(TEXT("Tint2"), *Tint2);
	}
	++BudgetUsed;
	++Shown[i];
	LiveUntil[i].Add(Now + K.Seconds);
	return true;
}

UNiagaraComponent* UVLFX::StartLoop(EVLFx Kind, const FVector& At, float Scale)
{
	UWorld* World = GetWorld();
	const int32 i = int32(Kind);
	if (!World || i < 0 || i >= int32(EVLFx::Count) || CVarFxEnable.GetValueOnGameThread() == 0 || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	UNiagaraSystem* Sys = System(Kind);
	if (!Sys)
	{
		return nullptr;
	}
	int32 Live = 0;
	for (const TObjectPtr<UNiagaraComponent>& C : Loops)
	{
		Live += (IsValid(C) && C->GetAsset() == Sys) ? 1 : 0;
	}
	if (Live >= FMath::Max(1, FMath::RoundToInt(KindOf(Kind).MaxLive * CVarFxCaps.GetValueOnGameThread())))
	{
		++LeftOut[i];
		return nullptr;
	}
	UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, At, FRotator::ZeroRotator, FVector(Scale), false, true, ENCPoolMethod::ManualRelease, false);
	if (C)
	{
		C->SetVariableFloat(TEXT("Scale"), Scale);
		Loops.Add(C);
		++Shown[i];
	}
	return C;
}

void UVLFX::StopLoop(UNiagaraComponent*& Loop)
{
	if (UNiagaraComponent* C = Loop)
	{
		Loops.RemoveSingleSwap(C);
		if (IsValid(C))
		{
			C->ReleaseToPool();         // (still running: it stops spawning, and goes back when its last particle is gone)
		}
	}
	Loop = nullptr;
}

void UVLFX::LogStats() const
{
	UE_LOG(LogSovereignRealms, Log, TEXT("fx: %d burst(s) alive, %d loop(s) running"), NumLiveBursts(), Loops.Num());
	for (int32 i = 0; i < int32(EVLFx::Count); ++i)
	{
		const FVLFxKind& K = KindOf(EVLFx(i));
		int32 Live = LiveUntil[i].Num();
		if (K.bLoop)
		{
			for (const TObjectPtr<UNiagaraComponent>& C : Loops)
			{
				Live += (IsValid(C) && C->GetAsset() == Systems[i]) ? 1 : 0;
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("fx:   %-16s %s alive %d of %d, shown %d, left out %d%s"), K.Name, K.bLoop ? TEXT("loop ") : TEXT("burst"), Live, K.MaxLive, Shown[i], LeftOut[i],
			(bLooked[i] && !Systems[i]) ? TEXT("  (ASSET MISSING)") : TEXT(""));
	}
}
