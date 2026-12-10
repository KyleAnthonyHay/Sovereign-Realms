#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "VLOnline.generated.h"

/**
 * Internet play through Epic Online Services (Docs/Multiplayer/ONLINE.md). The game signs in anonymously (a device id
 * EOS makes for this computer: no Epic account, no log-in screen), the host opens a lobby whose id is a short code
 * ("K7QM2X"), the other player types that code, and the match travels over EOS's peer-to-peer connections, relayed by
 * Epic's servers when the two networks cannot reach each other directly. No router set-up on either side.
 *
 * The match itself is the same listen server as on a home network (UVLNetSession): only how the two games find and
 * reach each other differs. A home-network host (Multiplayer > Host) is unchanged: it listens on UDP 7777 as before.
 *
 * The product's keys are compiled in from Source/SovereignRealms/VLOnlineKeys.h, which is not in git (the repository
 * is public): without it the game builds and plays as before, and online hosting says it is not set up in this build.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLOnline : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UVLOnline* Get(const UObject* WorldContext);
	virtual void Deinitialize() override;

	/** This build has the product's keys (VLOnlineKeys.h was there when it was compiled). */
	static bool IsConfigured();
	/** A code as typed, made canonical (upper case, no spaces or dashes); empty if it cannot be one. */
	static FString CleanCode(const FString& Typed);
	static constexpr int32 CodeLength = 6;

	/** Signs in, opens a lobby with a new code, then hosts Map (UVLNetSession::Host, online). */
	void Host(const UObject* WorldContext, int32 Map);
	/** Signs in, finds the lobby with this code, then joins its owner over EOS (UVLNetSession::Join). */
	void Join(const UObject* WorldContext, const FString& Code);
	/** Stops a Host or Join still on its way (the menu's Cancel). */
	void Cancel();
	/** The host's lobby is closed: the other player is in (nobody else may find the code) or the match is over. */
	void CloseLobby();

	/** Signing in, opening the lobby or looking for the code: the menu shows Status() and a Cancel button. */
	bool IsBusy() const;
	FString Status() const;
	/** Why the last Host or Join did not work, for the menu; empty when there is nothing to say. */
	const FString& GetError() const { return Error; }
	void ClearError() { Error.Reset(); }
	/** The code of the lobby this game hosts (the waiting banner shows it); empty when none. */
	const FString& GetCode() const { return Code; }
	/** The code of the online match this game is in, hosted or joined, kept for the whole match (the pause menu shows
	 *  it, to be shared again) even once the lobby is closed; empty for a home-network match or none. */
	const FString& GetMatchCode() const { return MatchCode; }
	void ForgetMatchCode() { MatchCode.Reset(); }
	/** This game is signed in to EOS: an EOS address ("EOS:<id>") can be listened on or reached. */
	bool IsSignedIn() const;
	/** (2026-12-10) The map of the match being joined by code, as its lobby advertises it (the "MAP" attribute: the map
	 *  table's key, VLMaps.h), for the Multiplayer screen's picture while it connects; INDEX_NONE: not known (yet). */
	int32 GetJoinMap() const { return JoinMap; }

private:
	enum class EStep : uint8 { Idle, SigningIn, OpeningLobby, Finding };
	void SignIn(TFunction<void(bool bOk, const FString& Why)> Done);
	void OpenLobby(int32 Map, int32 Attempt);
	/** Writes the map's key on the open lobby (the "MAP" attribute), for the joining game's picture of it. */
	void AdvertiseMap(int32 Map);
	void Fail(const FString& Why);
	bool EnsurePlatform(FString& Why);

	/** EOS state that the header does not show (the SDK's types stay in VLOnline.cpp). */
	TSharedPtr<struct FVLOnlineState> State;
	TWeakObjectPtr<UObject> Context;
	EStep Step = EStep::Idle;
	/** Bumped by Cancel: an answer from EOS for an older request is ignored. */
	int32 Request = 0;
	FString Code;
	FString MatchCode;
	FString Error;
	int32 JoinMap = INDEX_NONE;
};
