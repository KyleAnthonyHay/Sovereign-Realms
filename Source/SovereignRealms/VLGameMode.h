#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VLKing.h"
#include "VLGameMode.generated.h"

/** Puts King David in the scene, and runs console commands dropped into Saved/VLCommands.txt (Tools/pie.py). */
UCLASS()
class SOVEREIGNREALMS_API AVLGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AVLGameMode();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void BeginPlay() override;

	// ---- sound: the soundtrack of the main game (S_Music_1..11, one after another) and its ambience
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio")
	float MusicVolume = 0.32f;

	/** The player's music volume (Esc menu / U): 0..100% of MusicVolume, saved ([SovereignRealms.Audio] Music); on (100%)
	 *  until the player turns it down. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio")
	float MusicSetting = 0.5f;      // (50% for a new player, the owner's call 2026-11-24; the player's own choice is kept: MusicV2)

	void CycleMusicVolume();
	/** Settings > Music: 0..1, applied at once and saved. */
	void SetMusicSetting(float Setting);
	float GetMusicSetting() const { return MusicSetting; }
	/** The same without saving it (vl.Music, for tests); and what the music is doing now, for the log. */
	void ApplyMusicSetting(float Setting);
	FString DescribeMusic() const;
	/** Settings > Music (the owner, 2026-12-10: "it should be auto or select song ... kind of like a little audio
	 *  player"). Two modes. Auto (the default): the soundtrack in turn from a song picked by chance, and in multiplayer
	 *  the match's song (the host's). Select song: the player's song (0..NumSongs-1), played at once (on the title
	 *  screen as in a match), with pause, previous / next and seeking; when it ends the NEXT song in the list follows
	 *  (the list wraps round), as an album plays, so a long match is not one song over and over. It is this game's own
	 *  (multiplayer: it leaves the match's soundtrack for this game only). Saved: [SovereignRealms.Audio] MusicMode
	 *  (Auto / Select) and MusicSong (S_Music_<n>, kept while Auto is on; follows the song playing in Select). The old
	 *  MusicTrack key (Auto, Shuffle or S_Music_<n>) is read once when these are missing. */
	static constexpr int32 MusicAuto = -1;
	/** Auto, or Select song with that song (0..NumSongs-1): played at once and saved. */
	void SetMusicPick(int32 Pick);
	/** MusicAuto, or the selected song (Select song mode). */
	int32 GetMusicPick() const { return bMusicSelect ? MusicChoice : MusicAuto; }
	bool IsMusicSelect() const { return bMusicSelect; }
	/** Select song: the song chosen (also while Auto is on: the one Select song comes back to). */
	int32 GetMusicChoice() const { return MusicChoice; }
	/** Select song: the song before / after the chosen one (Dir -1 / +1), played at once. */
	void StepMusicSong(int32 Dir);
	/** Select song: pause / play. Paused, the song keeps its place; a new song plays unpaused. */
	void SetMusicPaused(bool bPause);
	bool IsMusicPaused() const { return bMusicPaused; }
	/** Select song: to that many seconds into the song playing. */
	void SeekMusic(float Seconds);
	/** The song playing (0-based; -1: none, or one loading) and how far into it (seconds; paused: where it stopped). */
	int32 GetSongPlaying() const { return SongPlaying ? Song : -1; }
	float GetSongPosition() const;
	bool IsSongLoading() const { return bSongLoading; }
	static int32 NumMusicTracks() { return NumSongs; }
	/** "Auto" or the song's title (a song past the titles' table: "Song <n>"). */
	static FString MusicPickName(int32 Pick);
	/** A song's length in seconds, read from its sound asset (the asset registry's Duration tag; failing that the asset,
	 *  loaded once in the background): 0 while not known yet. */
	static float SongLength(int32 Index);
	/** The title of the song playing now (empty: none). */
	FString SongPlayingName() const;
	/** "song=<0-based, -1 none> pos=<seconds into it>": what this game plays now (vl.NetDump, the tests). */
	FString DescribeSongForNet() const;

	UPROPERTY(EditAnywhere, Category = "Voxel|Audio")
	float AmbientVolume = 0.15f;    // S_AmbientLoop's level (low: the owner, 2026-11-21; 0.4 before), times Settings > Atmosphere

	// ---- the order click: the player sends units somewhere from the overview (S_OrderMove, not in space)
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio")
	float OrderVolume = 0.6f;

	/** Its pitch is off by up to this share either way. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio")
	float OrderPitchJitter = 0.03f;

	/** Once, for an order the player gave by hand (a right click, Ctrl / Cmd + click, "Send them out"). */
	static void PlayOrderSound(const UObject* WorldContext);

	// ---- the shuffle of marching troops (S_Step_Carpet_<n>): troops on the move are gathered into groups, and each
	// group makes soft steps at its own pace from somewhere among its members: not a sound per foot per troop
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	bool bTroopShuffle = true;

	/** Volume of a shuffle step heard from close by (the hero's walk is 0.16). (Halved with the hero's steps, the owner
	 *  2026-11-30: 0.2 before.) */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleVolume = 0.1f;

	/** Steps a second from one troop walking alone. A group of N makes sqrt(N) times as many, up to ShuffleMaxRate. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleRate = 2.2f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleMaxRate = 6.5f;

	/** At a run: this much faster and louder. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleRunBoost = 1.3f;

	/** Full volume within ShuffleNear (cm) of where the player is looking (the hero, or the overview's focus),
	 *  fading to silence at ShuffleRange. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleNear = 900.f;

	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleRange = 4500.f;

	/** Troops within this distance (cm) of a group's first member march as that group. */
	UPROPERTY(EditAnywhere, Category = "Voxel|Audio|Shuffle")
	float ShuffleGroupRadius = 700.f;

	// ---- training troops: the barracks trains swordsmen, the archery range archers (the rules: UVLBattle)
	/** "Swordsman", "Archer", or empty if the building trains nothing. */
	static FString TroopFor(const AActor* Building);
	/** Queue one at that building (paid for and housed: UVLBattle::Train); it walks out of the front when trained. */
	void Train(AActor* Building);
	/** How many are queued there (the one in training included), and how far the current one is (0..1). */
	int32 Queued(const AActor* Building) const;
	float Progress(const AActor* Building) const;

	// ---- the match: the level is opened with ?Match=1?Difficulty=N from the New Game screen (or Restart, vl.Map); without
	// them the title screen comes up over it (AVLHUD)
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	bool HasMatchOption() const { return bMatchOption; }

	// ---- multiplayer (VLNet.h): a match hosted with ?listen?MP=1 (UVLNetSession::Host) waits for the other player,
	// who is checked at the door (the same version, room for one), given King David of team 1, and whose leaving ends it
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal, const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	/** A multiplayer match: only the host pauses it (UVLNetSession::SetMatchPaused), for both games. */
	virtual bool AllowPausing(APlayerController* PC = nullptr) override;
	virtual void Logout(AController* Exiting) override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void PreInitializeComponents() override;
	bool IsMultiplayerMatch() const { return bMPOption; }

	/**
	 * A rejoin (the host): the other player left a match under way (Quit to main menu, Quit game, or their connection
	 * dropped). The match goes on, their side stands as it was (their troops keep to their orders and defend
	 * themselves; nobody commands them), the code stays open, and they may come back at any time until the match ends:
	 * they get their own unit back (KeepRemoteUnit, RestartPlayer), their platoons, and the match as it is now. Only
	 * the same player may take the side back (SeatOwner: JoinerIdentity); anyone else is refused at the door.
	 */
	bool IsRejoinPending() const { return bRejoinPending; }
	/** The other player said they were leaving (rather than their connection dropping). */
	bool DidRemoteLeaveOnPurpose() const { return bRemoteLeftOnPurpose; }
	/** What the other player types to come back: the match's code, or this machine's address on a home network. */
	FString RejoinHint() const;
	/** The host: the unit the other player played as their connection dropped, kept standing (AVLPlayerController::PawnLeavingGame). */
	void KeepRemoteUnit(AVLKing* Unit) { RemoteUnit = Unit; }
	/** The host: does a match under way keep the leaving player's side for a rejoin? */
	bool KeepsSideForRejoin() const;
	/** A hosted match that has not begun: the other player is not in yet. */
	bool IsWaitingForPlayer() const { return bMPOption && !bMatchStarted && !bStandIn; }
	/**
	 * This game's own game mode for what a game mode does locally (the music, the ambience, the marching shuffle, the
	 * command inbox, the windmill's sails): the world's, or in the joining player's game, which has no game mode of
	 * its own, a stand-in that does only those (SpawnClientStandIn). Null only while a world is coming up.
	 */
	static AVLGameMode* Local(const UObject* WorldContext);
	static void SpawnClientStandIn(UWorld* World);
	bool IsStandIn() const { return bStandIn; }
	/** Opened as the Test World (?TestWorld=1: UVLBattle::SetupTestWorld right after the match starts). */
	bool IsTestWorld() const { return bTestWorldOption; }

private:
	float PollTimer = 0.f;
	bool bMatchOption = false;
	int32 OptionDifficulty = 1;
	bool bTestWorldOption = false;
	int32 OptionAIvsAI = -1;            // ?AIvsAI=<difficulty>: a commander for the player's side too (balance runs)
	float OptionTimeScale = 0.f;        // ?TimeScale=N
	bool bDuelsOption = false;          // ?Duels=1[?DuelAt=X,Y]: the standard duels (FVLDuels), then quit
	bool bMatchStarted = false;
	bool bMPOption = false;             // ?MP=1: a multiplayer match (the map is a listen server)
	bool bStandIn = false;              // the joining player's game: the local stand-in (see Local)
	bool bStartupArgs = false;          // -VLHost= / -VLJoin= looked at
	bool bRejoinPending = false;        // the other player left: their place is kept (IsRejoinPending)
	bool bRemoteLeftOnPurpose = false;  // ... and they said so (DidRemoteLeaveOnPurpose)
	/** Who holds the joining player's seat (JoinerIdentity of the first to come in); empty until then, and again if
	 *  they leave before the match starts. */
	FString SeatOwner;
	/** Who a joining game is: online, the EOS user its connection comes from ("eos:<product user id>": EOS vouches for
	 *  it); on a home network, its install's secret token ("lan:<token>", ?VLId=, VLNet::PlayerToken). Empty: unknown. */
	static FString JoinerIdentity(const FString& Options, const FString& Address);
	bool bLobbyClosed = false;          // the match is over: its code has been closed
	TWeakObjectPtr<AVLKing> RemoteUnit; // the unit the other player played when they dropped (KeepRemoteUnit)

	UPROPERTY(Transient)
	TObjectPtr<class UAudioComponent> Music;
	UPROPERTY(Transient)
	TObjectPtr<class UAudioComponent> Ambient;
	float AmbientAtmosphere = 1.f;      // (the Settings > Atmosphere the ambient loop was last set to: Tick follows it)
	/** The song playing (or fading in). The songs are not loaded while the music setting is 0: the next one is loaded
	 *  when it is wanted (in the background), and let go of when the music is turned off. */
	UPROPERTY(Transient)
	TObjectPtr<class USoundBase> SongPlaying;
	TSharedPtr<struct FStreamableHandle> SongLoad;
	bool bSongLoading = false;
	int32 SongFailures = 0;         // songs in a row that would not load (all of them: the music gives up)
	static constexpr int32 NumSongs = 11;       // S_Music_1..11
	int32 Song = -1;
	bool bMusicSelect = false;      // Settings > Music: Select song (SetMusicPick)
	int32 MusicChoice = 0;          // ... its song
	bool bMusicPaused = false;      // ... paused (SetMusicPaused)
	double MusicPausedReal = 0.0;   // the real time it was paused
	/** MusicMode / MusicSong into GameUserSettings. */
	void SaveMusicPick() const;
	/** The next song (Auto: the next in turn; Select song: the chosen one). bNow (the player has just turned the music on): loaded at once and started with a short fade;
	 *  otherwise loaded in the background and faded in (one song after another). */
	void NextSong(bool bNow = false);
	/** Plays a loaded song on the music's component (made if need be), fading in over FadeSeconds. */
	void StartSong(class USoundBase* Sound, float FadeSeconds);
	/** Multiplayer, both games: the host keeps the match's soundtrack, a song after another at their lengths whether
	 *  or not its own music is on (AVLGameState::MusicSong, MusicStartedAt: the server's world time it began); each
	 *  game, its music on, plays that song from where it is now. */
	void TickNetMusic();
	/** The host: the next song of the match's soundtrack, told once it is loaded (its length is wanted). */
	void HostNextSong();
	double NetSongSeen = -1.0;      // the host's start time of the song this game last started for it
	float NetSongLength = 0.f;      // the host: the length of the song told
	double NetSongStartReal = 0.0;  // ... and the real time it was told (FPlatformTime::Seconds)
	bool bNetSongLoading = false;
	int32 NetSongFailures = 0;
	TSharedPtr<struct FStreamableHandle> NetSongLoad;
	float SongStartOffset = 0.f;    // how far into the song playing it was started (multiplayer: where the host's was)
	/** The song is over (or none has started): its component has stopped; with no sound device (-nosound: no
	 *  component is ever made), once its length has gone by since it began, so the songs still follow one another at
	 *  their pace (and the host's game, telling the joining one its song, does not step to a new one every frame). */
	bool SongOver() const;
	double SongStartedReal = 0.0;   // the real time (FPlatformTime::Seconds) the song playing began
	void StopMusic();

	UPROPERTY(Transient)
	TObjectPtr<class USoundBase> OrderSound;
	UPROPERTY(Transient)
	FVLStepSet ShuffleSteps;
	UPROPERTY(Transient)
	TObjectPtr<class USoundAttenuation> ShufflePan;
	/** Seconds until each marching group's next step, by its first member. */
	TMap<TWeakObjectPtr<AVLKing>, float> ShuffleTimers;
	void TickShuffle(float DeltaSeconds);


	/** The windmill's sails (actors tagged Spin), turned a little every frame. */
	TArray<TWeakObjectPtr<AActor>> Spinners;


public:
	/** Puts a troop on the ground at a point, with no training (vl.Spawn: for tests). */
	class AVLTroop* SpawnTroopAt(const FString& Kind, const FVector& Ground, float Yaw = 0.f);
};
