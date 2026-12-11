#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLSoundscape.generated.h"

class AActor;
class AVLKing;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;

/**
 * THE SOUNDSCAPE (the owner's sounds of 9 Dec 2026, /Game/Voxel/Audio/Owner: Tools/audio/prep_owner_audio.py,
 * Tools/ue/import_owner_audio.py). Each game of a match makes its own from what it already shows: no word on the wire.
 *
 *   by the sea      S_CoastLoop: waves and gulls, from the point of the SEA's shoreline nearest where the player looks
 *   by a river      S_RiverLoop: a stream, from the nearest point of a river, a brook or a pond
 *   at night        S_NightLoop: a 2D bed, faded in and out with UVLDayNight::Night()
 *   a ship moving   S_BoatLoop on each of the nearest few ships under way, as loud as it is fast
 *   a catapult      S_CatapultRollLoop on each of the nearest few mobile catapults rolling (not carried on a deck)
 *   loading         S_CatapultLoad as a catapult's arm comes down onto its latch (UVLCatapultCombat, UVLTowerCatapult:
 *                   PlayCatapultLoad), once a reload
 *
 * The sea and the rivers are told apart from the path grid's water (UVLGrid::WaterLevelAt), sampled once on a 2 m
 * lattice: the sea is the lowest water of the level (as UVLShore takes it) where it is open (a circle of SeaRoom cm of
 * it fits; a band that narrow along its edge is open too) in a body that reaches the map's side (else the largest);
 * all other water, higher or narrow (rivers, brooks, falls' pools, ponds, a river's mouth), is river. One audio
 * component each follows the nearest point of its kind, gliding there.
 *
 * Loudness: as the battle's sounds, by AVLKing::ListenDistance (the hero's or the overview focus's distance, the
 * camera's pull beyond the default zoom); the beds by the focus's flat distance to their water, times a zoom fade.
 * Volumes: the master (AVLHUD), the units' sounds x UVLBattle::EffectsVolume (Settings > Sound effects), the beds x
 * AmbienceVolume (Settings > Atmosphere, saved as [SovereignRealms.Audio] Atmosphere; the game mode's S_AmbientLoop
 * follows it too). Console: vl.Soundscape (state; look X Y [zoom]; go coast |
 * river | land), vl.Soundscape.Log 1 (the state every second), vl.Soundscape.* (the levels).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLSoundscape : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLSoundscape* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLSoundscape, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** The beds' share of their own level, 0..1 (Settings > Atmosphere: the sea and its gulls, the rivers and falls, the
	 *  night, AVLGameMode's S_AmbientLoop). */
	static float AmbienceVolume;

	/** A catapult's arm caught on its latch at At (this game only: every game plays its own). bTower: a Catapult Tower's. */
	static void PlayCatapultLoad(const UObject* WorldContext, const FVector& At, bool bTower);

	FString Describe() const;
	/** The overview to the nearest point of that kind (0 the sea's shore, 1 a river, 2 the dry land farthest from water). */
	bool GoTo(int32 Kind);

private:
	struct FLoop
	{
		TObjectPtr<UAudioComponent> Comp;
		TWeakObjectPtr<AActor> Source;
		float Vol = 0.f;
		float Want = 0.f;
		float Pitch = 1.f;
	};
	struct FWant
	{
		AActor* Actor = nullptr;
		float Vol = 0.f;
		float Pitch = 1.f;
	};
	struct FTrack
	{
		FVector Last = FVector::ZeroVector;
		float Speed = 0.f;
		bool bSet = false;
	};

	void Start();
	bool BuildWater();
	AVLKing* Listener() const;
	void TickBed(FLoop& Bed, const TArray<FVector>& Points, int32 Nearest, FVector& At, float& OutFlat, float Dt, float Base, float Near, float Range, float ZoomFade, const FVector& Focus);
	static int32 NearestOf(const TArray<FVector>& Points, const FVector& Focus);
	void TickUnits(float Dt, AVLKing* Me);
	void TickPool(TArray<FLoop>& Pool, TArray<FWant>& Wants, float Dt, float Speed);
	UAudioComponent* MakeComp(USoundBase* Sound, bool b3D, USoundAttenuation* Att);
	void SetLoop(FLoop& L, float Dt, float InterpSpeed);
	float Speed(AActor* Actor, float Dt);

	bool bStarted = false;
	bool bWaterTried = false;
	float WaitGrid = 0.f;
	float SearchIn = 0.f;
	float LogIn = 0.f;
	double LastLoad = -1.0;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> Pan;          // placed by where it is, its loudness worked out here
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> WidePan;      // ... the beds: their two channels spread wide round the point
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> CoastSound;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> RiverSound;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> NightSound;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> BoatSound;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> RollSound;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LoadSound;

	FLoop Coast, River, Night;
	TArray<FLoop> Boats, Rolls;
	FVector CoastAt = FVector::ZeroVector, RiverAt = FVector::ZeroVector;
	int32 CoastNear = INDEX_NONE, RiverNear = INDEX_NONE;
	float CoastFlat = -1.f, RiverFlat = -1.f;
	TMap<TWeakObjectPtr<AActor>, FTrack> Tracks;
	float TrackSweep = 0.f;

	// the water, as sampled (BuildWater)
	TArray<FVector> CoastPoints;        // sea cells by the land (their middle, at the water's surface)
	TArray<FVector> RiverPoints;        // every cell of other water
	FVector LandFar = FVector::ZeroVector;      // the dry cell farthest from any water (vl.Soundscape go land)
	float SeaZ = 0.f;
	int32 LatticeX = 0, LatticeY = 0, SeaCells = 0, RiverCells = 0;
	FVector2D LatticeMin = FVector2D::ZeroVector;
	/** Per lattice cell (vl.Soundscape map): 0 land, 1 the sea, 2 the sea's shore, 3 water at the sea's level too narrow
	 *  to be the sea, 4 higher water (both river). */
	TArray<uint8> Kinds;
public:
	/** Writes Kinds as a picture, Saved/Soundscape_<level>.pgm (north up), and says where. */
	FString WriteMap() const;
};
