// Sovereign Realms: FluidNinja LIVE-2's simulations in the game (the second-generation maps only).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLNinja.generated.h"

class AActor;
class ULevelStreamingDynamic;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraDataChannelAsset;
class UNiagaraSystem;
class UPrimitiveComponent;
class UMaterialInterface;

/** The kinds of simulation container the game keeps (each a few pooled NinjaLive actors of the template level). */
UENUM()
enum class EVLNinjaSim : uint8
{
	Fire,           // a flame and its smoke: a pane that faces the camera, 4 m
	Smoke,          // a column of smoke: a pane that faces the camera, 16 m
	Dust,           // a burst of dust in the air: a pane that faces the camera, 10 m
	GroundDust,     // dust rolling out over the ground: flat on the ground, 15 m
	Water,          // the water round wading troops: flat on the water, 24 m, drawn by the water's own material
	FallFace,       // a waterfall itself: a sheet of falling water stood on the fall's face, 16 m down by 8 m across
	FallPool,       // the churn where a fall meets its pool: flat on the pool at its foot, 12 by 8 m
	Blaze,          // a great fire: rolling flames with their smoke, a pane that faces the camera, 12 m
	Sea,            // the water round boats (their bow wave, wake, turns, a hull going down): as Water, 48 m
	Wade,           // (DemoWaterMaps only) the demo's character splash: its 20 m simulation and NS_WaterSplash_Local, at a wader's legs
	WadeArea,       // (DemoWaterMaps only) the demo's area water with its splash and bubbles, in place of Water: 24 m
	Count
};

/** The particle sources that feed a simulation (Niagara systems of the product that write to its data channel). */
UENUM()
enum class EVLNinjaSrc : uint8
{
	Fire,           // a fire's fuel, looping
	Smoke,          // a smoke column's source, looping
	Burst,          // a burst thrown out all round, once
	Puff,           // a small burst, once
	Count
};

/** What a catapult's stone (or a falling section) struck: the dust takes its colour and character from it. */
UENUM()
enum class EVLNinjaSurface : uint8
{
	Dirt,           // open ground, a path, a field
	Grass,          // a meadow: earth under the green
	Sand,           // a beach
	Stone,          // masonry: a castle, a tower, a wall; bare rock
	Wood,           // timber buildings: pale splinters and old dust
	Thatch,         // a thatched roof: straw-yellow chaff
	Count
};

/** One kind of dust: how it looks and behaves (Project Settings > Game > Sovereign Realms: FluidNinja). */
USTRUCT()
struct FVLNinjaDust
{
	GENERATED_BODY()

	/** The dust's colour where it is thick. */
	UPROPERTY(Config, EditAnywhere, Category = "Dust")
	FLinearColor Dense = FLinearColor(0.42f, 0.36f, 0.28f);
	/** ... and where it thins out. */
	UPROPERTY(Config, EditAnywhere, Category = "Dust")
	FLinearColor Thin = FLinearColor(0.60f, 0.55f, 0.47f);
	/** How much is thrown up (1: as the template is tuned). */
	UPROPERTY(Config, EditAnywhere, Category = "Dust", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float Amount = 1.f;
	/** How long it hangs (a scale of the burst's seconds). */
	UPROPERTY(Config, EditAnywhere, Category = "Dust", meta = (ClampMin = "0.2", ClampMax = "4.0"))
	float Linger = 1.f;
};

/** One user parameter of one of the product's particle sources, as the game plays it. */
USTRUCT()
struct FVLNinjaSourceValue
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Source")
	EVLNinjaSrc Source = EVLNinjaSrc::Burst;
	/** The system's user parameter (`vl.Ninja` lists each source's, with the product's defaults). */
	UPROPERTY(Config, EditAnywhere, Category = "Source")
	FName Parameter;
	UPROPERTY(Config, EditAnywhere, Category = "Source")
	float Value = 1.f;
};

/**
 * The tuning that is not a template's (Project Settings > Game > Sovereign Realms: FluidNinja; Config/DefaultGame.ini,
 * [/Script/SovereignRealms.VLNinjaSettings]). A simulation's own look (its resolution, its fluid's behaviour, its output
 * material) is its template's in /Game/FX/ninja/L_NinjaSetups: open that level, change the actor's Details, save.
 * The console's `vl.Ninja.*` variables scale these at run time (VLNinja.cpp); `vl.Ninja.Enable 0` switches all of it off.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Sovereign Realms: FluidNinja"))
class SOVEREIGNREALMS_API UVLNinjaSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UVLNinjaSettings();
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---- a catapult's stone
	/** The burst's size where a stone lands (1: the template's brush). */
	UPROPERTY(Config, EditAnywhere, Category = "Impact", meta = (ClampMin = "0.2", ClampMax = "4.0"))
	float ImpactSize = 1.f;
	/** How much dust (a scale of every surface's Amount). */
	UPROPERTY(Config, EditAnywhere, Category = "Impact", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float ImpactIntensity = 1.f;
	/** Seconds a burst's container is held before it may be given to another place. */
	UPROPERTY(Config, EditAnywhere, Category = "Impact", meta = (ClampMin = "1.0", ClampMax = "20.0"))
	float ImpactSeconds = 9.f;
	/** How much one burst differs from the next in size and amount (0: none; 0.3: by up to 30 %). */
	UPROPERTY(Config, EditAnywhere, Category = "Impact", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float ImpactVariation = 0.3f;
	/** The dust of each surface, in EVLNinjaSurface's order: dirt, grass, sand, stone, wood, thatch. */
	UPROPERTY(Config, EditAnywhere, Category = "Impact", EditFixedSize)
	TArray<FVLNinjaDust> Surfaces;

	// ---- a burst (what a stone's dust, a collapse's and a fragment's are made of)
	/** Points one burst writes a frame into FluidNinja's data channel (each paints the fluid where it is). */
	UPROPERTY(Config, EditAnywhere, Category = "Burst", meta = (ClampMin = "4", ClampMax = "400"))
	int32 BurstPoints = 60;
	/** How fast the points are thrown out (cm/s; they slow down as they go). */
	UPROPERTY(Config, EditAnywhere, Category = "Burst", meta = (ClampMin = "50.0", ClampMax = "4000.0"))
	float BurstSpeed = 520.f;
	/** Seconds a burst goes on feeding the fluid. */
	UPROPERTY(Config, EditAnywhere, Category = "Burst", meta = (ClampMin = "0.05", ClampMax = "3.0"))
	float BurstSeconds = 0.45f;
	/** A point's size as the fluid's brush takes it (the product's own sources use 10). */
	UPROPERTY(Config, EditAnywhere, Category = "Burst", meta = (ClampMin = "1.0", ClampMax = "200.0"))
	float BurstPointSize = 10.f;

	// ---- a building on fire
	/** The smoke of a damaged building: 1 as the template is tuned (its source's rate). */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0.1", ClampMax = "4.0"))
	float SmokeAmount = 1.f;
	/** The fluid flame on a burning building's roof (its source's rate). */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0.1", ClampMax = "4.0"))
	float FlameAmount = 1.f;
	/** Seconds the smoke is still simulated after its fire is out or its building has fallen (it thins and drifts off). */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0.5", ClampMax = "30.0"))
	float SmokeFade = 7.f;
	/** The smoke's colour where it is thick, and where it thins out. */
	UPROPERTY(Config, EditAnywhere, Category = "Fire")
	FLinearColor SmokeDense = FLinearColor(0.030f, 0.028f, 0.027f);
	UPROPERTY(Config, EditAnywhere, Category = "Fire")
	FLinearColor SmokeThin = FLinearColor(0.20f, 0.19f, 0.185f);

	// ---- a building falling
	/** How much dust rolls out from the foot of a falling building (1: as tuned). */
	UPROPERTY(Config, EditAnywhere, Category = "Collapse", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float CollapseAmount = 1.f;
	/** Seconds the collapse's dust is simulated (it rolls out, hangs and thins). */
	UPROPERTY(Config, EditAnywhere, Category = "Collapse", meta = (ClampMin = "2.0", ClampMax = "30.0"))
	float CollapseSeconds = 12.f;
	/** How much dust a fragment throws where it strikes the ground. */
	UPROPERTY(Config, EditAnywhere, Category = "Collapse", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float DebrisAmount = 1.f;
	/** At most this many fragments a second throw dust (the rest land without). */
	UPROPERTY(Config, EditAnywhere, Category = "Collapse", meta = (ClampMin = "0", ClampMax = "60"))
	int32 DebrisPerSecond = 10;

	// ---- battle fire (the owner, 2026-12-09: "fire must be spectacular"; References/FluidNinja/fire_reference.png)
	/** How much fire a burning place feeds the blaze every frame (1: as tuned). */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float BlazeAmount = 1.f;
	/** The size of a point of fire to the fluid's brush. */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "1.0", ClampMax = "200.0"))
	float FlamePointSize = 22.f;
	/** Burning shots in flight that leave a trail of fluid flame at once (each is one simulation that follows it). */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0", ClampMax = "6"))
	int32 MaxTrails = 2;
	/** Seconds a burning shot's fireball, and the flames off a burning building's falling fragments, are simulated. */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "1.0", ClampMax = "20.0"))
	float FireballSeconds = 5.f;
	/** Lights that follow fluid fires other than a burning building's own (a shot's trail, a fireball, a burning
	 *  collapse) at once. They come out of UVLFX's budget of fire lights (vl.FX.FireLights). */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0", ClampMax = "8"))
	int32 MaxFluidLights = 4;
	/** Blazes that throw up embers at once (NS_Blaze_Embers: the picture's "heavy embers"). 0: none. */
	UPROPERTY(Config, EditAnywhere, Category = "Fire", meta = (ClampMin = "0", ClampMax = "6"))
	int32 MaxEmbers = 4;

	// ---- the water (wading troops, boats, great falls)
	/** Water simulations at once: the water's material shows two. 0: none (the particle ripples and wakes only). */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0", ClampMax = "2"))
	int32 MaxWaterSims = 2;
	/** Metres from the camera within which wading troops get a simulation ... */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "5.0"))
	float WadeDistance = 60.f;
	/** ... and boats (further off: the particle wakes of UVLWaterFX alone). */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "5.0"))
	float BoatDistance = 170.f;
	/** How strongly the simulation shows in the water (its foam and the tilt of the surface): 1 as tuned. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float WaterStrength = 1.f;
	/** The size of the point a wading man's legs are to the fluid's brush. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "1.0", ClampMax = "400.0"))
	float WadePointSize = 14.f;
	/** THE SHORE'S LAPPING (the owner, 10 Dec 2026: "near the camera, drive the lapping and wash from the FluidNinja
	 *  shallows sim"): in the hero's views, points of the still water within three metres of the shore round him are
	 *  written to a water simulation as each wave comes in, moving shorewards, so the simulation laps there and his
	 *  feet disturb the same water. How many a frame (0: none; the wash is then the material's alone, as it is from the
	 *  overhead view and further off), within how many metres of the camera, their size, and the wash's period and
	 *  wavelength (M_W2_Water's WashPeriod and WashLen: keep them the same). */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0", ClampMax = "24"))
	int32 ShoreLap = 8;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "4.0", ClampMax = "40.0"))
	float ShoreLapDistance = 13.f;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "2.0", ClampMax = "40.0"))
	float ShorePointSize = 11.f;
	/** WALKING THE BEACH (the owner, 10 Dec 2026: "the water reacts all the way"): a unit on the sand the wash runs over
	 *  disturbs the water too. Within how many metres of the water it counts as standing in the wash (0: only a unit
	 *  with water over its feet, as before), and within how many of the camera this is looked for. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float ShoreStep = 2.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "4.0", ClampMax = "120.0"))
	float ShoreStepDistance = 40.f;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "1.0", ClampMax = "30.0"))
	float WashPeriod = 5.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "50.0", ClampMax = "5000.0"))
	float WashLen = 520.f;
	/** ... and of a boat's hull points (its bow wave, its shoulders, its stern). */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "1.0", ClampMax = "400.0"))
	float BoatPointSize = 46.f;
	// ---- BOATS IN THE NEW WATER (the owner, 10 Dec 2026: "we want the boats to be able to integrate and interact with
	// this new water system": a bow wave and a wake, ripples when they turn or stop, a disturbance when docking, a
	// sinking ship churning the water). All of it is points written to a water simulation near the camera (the Sea
	// template, 48 m, where there is one; else the waders' Water), from each game's own copies of the ships: nothing
	// replicates. Further off, and over the budget: UVLWaterFX's particle wakes alone, as before.
	/** A hull turning this fast or faster (degrees a second) pushes water aside with its bow and its stern. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.5", ClampMax = "45.0"))
	float BoatTurnFrom = 3.f;
	/** Seconds the water runs on round a hull that has just lost its way (it was under way within the last few seconds). */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.2", ClampMax = "6.0"))
	float BoatStopSeconds = 1.6f;
	/** Seconds the water between a hull and the shore is disturbed as it comes to rest in its berth. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.2", ClampMax = "6.0"))
	float BoatDockSeconds = 1.2f;
	/** Seconds a hull going down churns the water over its length, and how many points a frame. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "1.0", ClampMax = "20.0"))
	float BoatSinkSeconds = 7.f;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0", ClampMax = "16"))
	int32 BoatChurn = 5;
	/** Seconds a water simulation stays after the last wader or boat has left it. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.5", ClampMax = "30.0"))
	float WaterLinger = 4.f;
	/** A fall within this many metres of the camera has its FluidNinja setup: the falling sheet on its face, the churn
	 *  on its pool, and under a great fall the mist and spray (0: none). Further off: the Niagara particles. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.0"))
	float FallMistDistance = 150.f;
	/** Falls with a FluidNinja setup at once, the nearest to the camera (each is two or three simulations of the
	 *  budget), in the overhead view and on foot. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0", ClampMax = "4"))
	int32 MaxFalls = 2;
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0", ClampMax = "4"))
	int32 MaxFallsOnFoot = 1;
	/** How much water the falling sheet, the churn and the spray are fed (1: as tuned). */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float FallAmount = 1.f;
	/** The mist's colour where it is thick, and where it thins out. */
	UPROPERTY(Config, EditAnywhere, Category = "Water")
	FLinearColor MistDense = FLinearColor(0.62f, 0.66f, 0.68f);
	UPROPERTY(Config, EditAnywhere, Category = "Water")
	FLinearColor MistThin = FLinearColor(0.80f, 0.83f, 0.85f);

	// ---- the particle sources (what feeds a simulation)
	/** The product's sources played with these values of their user parameters (the rest: the product's defaults). */
	UPROPERTY(Config, EditAnywhere, Category = "Sources")
	TArray<FVLNinjaSourceValue> SourceValues;

	// ---- THE DEMO'S WATER (the owner, 11 Dec 2026, on Baal-Perazim: "The water doesn't splash, move around, and react
	// to the character like it does in the Fluid Ninja demo"; then: "use Fluid Ninja's library ... you shouldn't have to
	// programmatically recreate it"). On these maps the waders' water is the product's own character-in-the-sea setup
	// of its demo Water_Sparse_Sea_Quiet (the template level's WadeArea and Wade: Tools/ninja/build_setups.py), which
	// finds who disturbs it by overlap as the demo's does and throws its own splash, spray and bubbles. Every other map
	// keeps the Water template as before. Docs/UE59/FLUIDNINJA.md, "11 Dec: characters in the water as the demo".
	/** The maps (FVLMap::Key) whose wading troops get the demo's water. */
	UPROPERTY(Config, EditAnywhere, Category = "Demo water")
	TArray<FString> DemoWaterMaps = { TEXT("perazim") };
	/** The demo's character splash (a Wade simulation at a wader's legs) at once: on foot, and in the overhead view.
	 *  0 by default (11 Dec 2026): wired and fed, but the product's NS_WaterSplash_Local threw no particles on our water
	 *  (counted 0 with its targets fed; why was not found), so it would only take two simulations of the
	 *  budget for nothing. The demo's area splash, bubbles and whitewater on WadeArea are what show. */
	UPROPERTY(Config, EditAnywhere, Category = "Demo water", meta = (ClampMin = "0", ClampMax = "2"))
	int32 MaxWadeSplash = 0;
	UPROPERTY(Config, EditAnywhere, Category = "Demo water", meta = (ClampMin = "0", ClampMax = "2"))
	int32 MaxWadeSplashOverhead = 0;
	/** Metres from the camera within which a wader can have the character splash. */
	UPROPERTY(Config, EditAnywhere, Category = "Demo water", meta = (ClampMin = "5.0", ClampMax = "200.0"))
	float WadeSplashDistance = 45.f;
	/** Metres within which waders share one character splash (its simulation is 20 m across). */
	UPROPERTY(Config, EditAnywhere, Category = "Demo water", meta = (ClampMin = "1.0", ClampMax = "10.0"))
	float WadeSplashShare = 6.f;
	/** The waders the product's setups see (as the demo's sees its character: by the overlap of their bodies with its
	 *  interaction volume) at once, the played hero and then the nearest to the camera. The game's units do not report
	 *  overlaps (AVLKing: nothing listened to them, and it costs every move a query), so only these few do, while they wade
	 *  near the camera. */
	UPROPERTY(Config, EditAnywhere, Category = "Demo water", meta = (ClampMin = "0", ClampMax = "128"))
	int32 MaxInteractingWaders = 24;

	// ---- the budget (all effects together)
	/** Simulations running at once, of every kind together, in the overhead view. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0", ClampMax = "16"))
	int32 MaxSims = 8;
	/** ... and in the on-foot views (the hero's camera, the first-person view): each fills more of the screen. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0", ClampMax = "16"))
	int32 MaxSimsOnFoot = 6;
	/** Metres from the camera beyond which nothing is simulated (the sprite effects of /Game/FX/vfx are shown instead). */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "10.0"))
	float Distance = 260.f;
	/** Of the budget, how many simulations are kept free for bursts (a stone's dust, a collapse): fires, which last,
	 *  never take the last ones. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0", ClampMax = "8"))
	int32 KeptForBursts = 2;
};

/**
 * FLUIDNINJA LIVE-2 IN THE GAME (the owner's brief, 2026-12-09; Docs/UE59/FLUIDNINJA.md). Only on a map whose
 * FVLMap::Gen is 2 (VLMaps.h): everywhere else this does nothing and every effect is as it was.
 *
 * FluidNinja simulates a fluid on a small 2D grid (a "container": a NinjaLive actor) and draws it. The game does not
 * make those actors: it has a TEMPLATE LEVEL, /Game/FX/ninja/L_NinjaSetups, in which a few containers of each kind
 * stand, pasted from the product's demo levels and tuned (Tools/ninja/build_setups.py: the manual's own way of porting
 * a setup). On a second-generation map that level is streamed in beside the map, far under it. Its containers are the
 * POOL: when an effect is wanted, an idle container of the right kind is moved to the place and switched on, and a
 * particle source of the product (a Niagara system that writes to its data channel) is played there: the stone's
 * burst, a fire's fuel. When the effect is over the container goes back under the map, hidden and paused. So:
 *   - the count of simulations is bounded by the level's contents and the budget below, never by the battle;
 *   - nothing of the product is edited, and nothing of it is named here: what the level references is cooked with it;
 *   - a look is retuned in the level, in the editor.
 *
 * Looks only. Nothing here moves, hurts or stops anything; nothing replicates and nothing is saved. Every game shows
 * its own from what its own copy of the battle does (a stone landing, a building's health, a collapse), exactly as
 * UVLFX and UVLDestruction do: the manual's "Ninja is not replicated".
 *
 * THE BUDGET: at most MaxSims containers run at once (MaxSimsOnFoot in the hero's views), none farther than Distance
 * from the camera; an effect that gets no container is simply the sprite effect it always was (UVLFX). Idle
 * containers are hidden and their simulation paused. `vl.Ninja` logs what runs.
 *
 * Console: `vl.Ninja` (what is loaded and running), `vl.Ninja show <Fire|Smoke|Dust|GroundDust> X Y Z [seconds]`,
 * `vl.Ninja src <Fire|Smoke|Burst|Puff> X Y Z [seconds]`, `vl.Ninja impact X Y Z [surface]`, `vl.Ninja clear`,
 * `vl.Ninja set <kind> <Property> <value>` (a property of that kind's containers' NinjaLiveComponent, as text: to
 * try a tuning before it goes into the template level).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLNinja : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLNinja* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLNinja, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** The template level is in, its containers were found and vl.Ninja.Enable is not 0: effects can be asked for. */
	bool IsOn() const;

	/** A catapult's stone came down at a point (Normal: out of what it struck). True: a burst of FluidNinja dust was
	 *  shown there (the caller may then leave out its own sprite dust). */
	bool Impact(const FVector& At, const FVector& Normal, EVLNinjaSurface Surface, float Big = 1.f);

	/** A building falls (its first frame): dust rolls out over the ground from its foot, FluidNinja's, and a cloud of
	 *  it rises over the rubble. Foot: the middle of its footprint on the ground; HalfSize: half its footprint (cm);
	 *  Height: how tall it stood; Yaw: how it stands. False: no simulation free or too far (the caller shows its
	 *  sprite dust). */
	bool Collapse(const FVector& Foot, const FVector2D& HalfSize, float Height, float Yaw, EVLNinjaSurface Surface);
	/** A falling fragment struck the ground at a point (Size 1: a block of two metres): a puff into the dust that is
	 *  already there. Nothing where no simulation runs (the caller's sprite puff comes when the fragment sinks). */
	void Debris(const FVector& At, float Size, EVLNinjaSurface Surface);

	/** A building smokes (bFlames: and burns) at a place on its roof: a column of fluid smoke rising from it and, if it
	 *  burns, a fluid flame at its foot. Returns its handle (0: no simulation free, too far: the caller shows its
	 *  sprite smoke instead). It runs until StopFire. Size: 1 a town building. */
	int32 StartFire(const FVector& At, float Size, bool bFlames, const FLinearColor* Dense = nullptr, const FLinearColor* Thin = nullptr);
	/** A burning shot in flight (Key: any number of its own): a blaze follows it and is fed where it is, so it leaves
	 *  a trail of flame behind it, and a light goes with it. Call it every frame the shot flies; it ends by itself. */
	void Trail(uint32 Key, const FVector& At, const FVector& Velocity);
	/** A burning shot bursts at a place: a ball of fluid flame there, and its light. */
	void Fireball(const FVector& At, float Big = 1.f);
	/** A burning shot breaks apart there (UVLSiege::Shatter; the owner, 10 Dec 2026: "break apart into red fire dust"):
	 *  the dust of that blow is the fire's glowing red, dark red-brown smoke where it thins, and more of it rolls out
	 *  low over the surface. The stone's own dust of the same blow (Impact) is in the same simulation and takes the
	 *  colour with it. False: none shown (off, over the budget). */
	bool FireDust(const FVector& At, const FVector& Normal, float Big = 1.f);
	/** A blaze put somewhere for some seconds, to be fed with Point (the flames off a burning building's falling
	 *  fragments). bLight: with a light of its own. Returns its handle (0: none free). */
	int32 Blaze(const FVector& Middle, float Seconds, bool bLight = true);
	/** A brief glow with no fire of its own (a catapult lighting and throwing its shot): a fluid fire's light at a
	 *  place for a moment. */
	void Flash(const FVector& At, float Size = 0.8f, float Seconds = 0.6f);
	/** One point in the water (or anywhere) for this frame, written with the bursts' into the data channel: where it
	 *  is, how it moves (cm/s), its size to the fluid's brush. Call it every frame the thing is there. */
	void Point(const FVector& At, const FVector& Velocity, float Size);
	/** FluidNinja's water runs here (the map's water material's two simulation places are its). */
	bool OwnsWaterPlaces() const;
	/** How much of a water simulation's own picture the water shows at that point, 0 .. 1 (0: none there; it fades at
	 *  a simulation's edge as the material's patch does). UVLWaterFX: a ship well inside one has its bow wave and wake
	 *  from the simulation, and its particle wake stands down. */
	float WaterHeldAt(const FVector& At) const;
	/** The fall whose foot is there has its FluidNinja setup now (its Niagara particles stand down). */
	bool HasFall(const FVector& Foot) const;
	/** Its sources stop; the smoke already in the air is simulated for the settings' SmokeFade more, then its
	 *  container is free again. The handle is cleared. */
	void StopFire(int32& Fire);
	/** A burning building that falls: its blaze is kept for the seconds given after StopFire (the fragments feed it as
	 *  they fall), with a light of its own. Returns the blaze's handle; 0: that fire has no blaze (the small flame, or none). */
	int32 HoldFlame(int32 Fire, float Seconds);
	/** A running simulation goes to another place (the fluid stays where it is in the world): a falling building's
	 *  blaze goes down with its fragments. */
	void MoveSim(int32 Handle, const FVector& At);
	/** Has that fire a fluid smoke column (a building in flames with a blaze has not: its smoke is the sprite column)? */
	bool HasSmoke(int32 Fire) const;
	bool HasFlames(int32 Fire) const;
	/** True when that fire's flame container is currently running and NOT paused off-screen. */
	bool IsFireActive(int32 Fire) const;
	/** Does that fire still run? Not when it was let go here: the camera left it out of reach, the budget shrank (the
	 *  overhead view to the hero's), vl.Ninja.Enable 0. Its owner then shows its sprite smoke again. */
	bool IsFire(int32 Fire) const;

	/** A container of a kind put at a place for some seconds (tests, and the building blocks of the effects).
	 *  Returns its handle (0: none free, too far, over the budget). bOutJoined: one of its kind already ran there and
	 *  was given the place (its handle is returned): the new effect goes into the same fluid. */
	int32 Show(EVLNinjaSim Kind, const FVector& At, float Seconds, bool* bOutJoined = nullptr);
	/** The same by a template's name (its tag VLNinja.<Name> in the template level): also one the game has no kind for,
	 *  put in the level to try it out (vl.Ninja show <Name> ...). */
	int32 ShowNamed(FName Name, const FVector& At, float Seconds, bool* bOutJoined = nullptr);
	/** Holds a container shown before for longer, or lets it go (Seconds 0: after its fade). */
	void Keep(int32 Handle, float Seconds);
	/** A burst of points thrown out from a place, written by the game itself into FluidNinja's data channel for
	 *  BurstSeconds (the product's own "burst" sources are demo emitters that pulse for ever: not used). Along: out of
	 *  the surface; Size: how far and how fast; Amount: how many points; UpShare: the share thrown up along Along (the
	 *  rest go out over the surface). Whatever simulation stands there takes it. */
	void Burst(const FVector& At, const FVector& Along, float Size = 1.f, float Amount = 1.f, float UpShare = 0.3f, float Seconds = 0.f);
	/** One of the product's particle sources played at a place for Seconds (they loop: every one is stopped; 0: one
	 *  second). Scale: how far and how fast it throws (its EmitSphereRadius and VeloMultiplier); Amount: how many
	 *  particles (its SpawnRate). */
	UNiagaraComponent* Source(EVLNinjaSrc Kind, const FVector& At, float Seconds = 0.f, float Scale = 1.f, float Amount = 1.f);
	/** One of a source's user parameters, for every one played from now on (the product's: SpawnRate, LifeTime,
	 *  VeloMultiplier, EmitSphereRadius ...: `vl.Ninja` lists them with their defaults). */
	void SetSourceParameter(EVLNinjaSrc Kind, FName Parameter, float Value);

	/** Two colours for a container's output material (the product's "Color 1" and "Color 2"). */
	void Tint(int32 Handle, const FLinearColor& Dense, const FLinearColor& Thin);
	/** A property of a kind's containers' NinjaLiveComponent set from text (vl.Ninja set). How many took it. */
	int32 SetProperty(FName Name, const FString& Property, const FString& Value);
	/** (tests) What each running simulation holds: its density target read back from the GPU (how much of it holds
	 *  fluid, the densest texel). The proof that an effect reached its simulation, where a picture is hard to judge. */
	FString Probe() const;
	/** (tests) One of the NinjaLiveComponent Blueprint's own functions without arguments (RePlay, Shutdown, "Restart
	 *  Sim"), or "reinit" (Niagara's ReinitializeSystem), on that template's containers that run. How many took it. */
	int32 CallOnRunning(FName Name, const FString& Function);

	void LogStats() const;
	/** A float user parameter of the Niagara systems a template's setups carry (vl.Ninja fxset). Returns how many took it. */
	int32 SetSetupFxParameter(FName Template, FName Parameter, float Value, FName OnlyTag = NAME_None);
	int32 SetSetupFxMaterial(FName Template, FName Parameter, UMaterialInterface* Material);
	/** (DemoWaterMaps) the demo beach's whitewater (SurfaceAlignedParticles as its NinjaLive_Water_100m carries it):
	 *  a copy of the donor component the template level holds (VLNinjaFx.Whitewater), or (tests) a system by path. */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> WhitewaterTemplate;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> WhitewaterSystem;
	TMap<FName, float> WhitewaterValues;
	int32 NumRunning() const;
	static const TCHAR* NameOf(EVLNinjaSim Kind);
	static const TCHAR* NameOf(EVLNinjaSrc Kind);
	static const TCHAR* NameOf(EVLNinjaSurface Surface);

private:
	struct FSim
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UNiagaraComponent> Comp;
		EVLNinjaSim Kind = EVLNinjaSim::Count;
		FName Name;                             // its template's name (the tag VLNinja.<Name>)
		FVector Home = FVector::ZeroVector;     // where it stands while idle (under the map)
		FVector Extent = FVector(500.f);        // half its simulation area, cm
		bool bCameraFacing = false;
		double Accumulation = 1.0;              // its template's DensityAccumulation: how long its fluid hangs
		bool bFading = false;                   // its last seconds: the fluid is made to thin out
		float InitZ = 1.e9f;                    // the height it was last initialised at (a simulation that lies on the ground keeps that plane)
		bool bDirty = false;                    // put away with fluid in it (not faded out): it starts again from nothing when next taken
		FRotator HomeRotation = FRotator::ZeroRotator;
		int32 Handle = 0;                       // 0: idle
		float Left = 0.f;                       // seconds until it is let go
		double Since = 0.0;                     // when it was taken (world seconds)
		bool bViewPaused = false;               // paused while outside the camera cone (no reinit on resume)
		float OutOfViewSec = 0.f;               // seconds spent outside the camera cone
	};
	struct FLoop
	{
		TWeakObjectPtr<UNiagaraComponent> Comp;
		float Left = 0.f;
	};
	/** A burst being written to the data channel. */
	struct FBurst
	{
		FVector At = FVector::ZeroVector;
		FVector Along = FVector::UpVector;
		float Size = 1.f, UpShare = 0.3f, Age = 0.f, Life = 0.45f;
		int32 Count = 0;
		int32 Seed = 0;
	};
	/** A building's fire: its smoke's container and source, its flame's container and source. */
	struct FFire
	{
		int32 Id = 0;
		int32 Smoke = 0, Flame = 0;
		TWeakObjectPtr<UNiagaraComponent> SmokeSrc, FlameSrc;
		FVector At = FVector::ZeroVector;
		float Hold = 0.f;       // HoldFlame: its blaze burns on this long after the fire is stopped
	};

	void Load();
	void Collect();
	/** Before the frame's actors tick (the data channel takes its last writes in the first tick group): this frame's
	 *  points of every burst. */
	void WriteBursts(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void Park(FSim& S);
	void DropFire(int32 Index);
	void EndSource(UNiagaraComponent* Source);
	/** The water round wading troops and boats near the camera, and the mist of a great fall. */
	void TickWater(float DeltaSeconds);
	void Wake(FSim& S, const FVector& At);
	FSim* Find(int32 Handle);
	/** An idle container of that kind, or one of that kind already running whose area holds the point. */
	FSim* Take(FName Name, const FVector& At, bool& bOutShared);
	UMaterialInstanceDynamic* OutputMaterial(const FSim& S) const;
	bool Eye(FVector& Out, bool& bOutOnFoot) const;
	bool EyeCone(FVector& Out, FVector& OutFwd, float& OutCosCone, bool& bOutOnFoot) const;
	void CacheCompProps(const UClass* CompClass) const;
	mutable const UClass* CachedCompClass = nullptr;
	mutable const FObjectProperty* PropRTVelDen = nullptr;
	mutable const FObjectProperty* PropRTPainter = nullptr;
	mutable const FObjectProperty* PropRTPressure = nullptr;
	mutable const FObjectProperty* PropOutputMat = nullptr;
	mutable const FStructProperty* PropSimPos = nullptr;
	mutable const FNumericProperty* PropAccum = nullptr;
	int32 Budget(bool bOnFoot) const;

	UPROPERTY(Transient)
	TObjectPtr<ULevelStreamingDynamic> Streaming;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> Sources[int32(EVLNinjaSrc::Count)];
	TArray<FSim> Sims;
	TArray<FLoop> Loops;
	TArray<FFire> Fires;
	TArray<FBurst> Bursts;
	struct FPoint
	{
		FVector At = FVector::ZeroVector, Velocity = FVector::ZeroVector;
		float Size = 10.f;
	};
	TArray<FPoint> Points;              // this frame's single points (cleared when written)
	/** A water simulation in one of the water material's two places. */
	struct FWater
	{
		int32 Handle = 0;
		FVector At = FVector::ZeroVector;
		float Idle = 0.f, Level = 0.f;  // seconds without a wader or a boat in it; how strongly it shows (eased)
		int32 Members = 0;
		float Half = 1200.f;            // half its side, cm (its template's: Water 12 m, Sea 24 m)
		bool bSea = false;              // the boats' (a wider patch, a later fade at its edge: M_W2_Water's SimKind 2)
	};
	FWater Waters[2];
	/** (DemoWaterMaps) the demo's character splash: a Wade simulation following a wader (the played hero first). */
	struct FWadeSplash
	{
		int32 Handle = 0;
		uint32 Follow = 0;          // the unit's unique id
		float Idle = 0.f;
		FVector At = FVector::ZeroVector;
	};
	FWadeSplash Splashes[2];
	bool bDemoWater = false;            // this map is one of DemoWaterMaps
	int32 SplashesStarted = 0;
	/** A wader as the splash looks for one: its unit's id, its feet on the water, how far from the camera, the played hero. */
	struct FWader
	{
		uint32 Id = 0;
		FVector At = FVector::ZeroVector;
		float Far = 0.f;
		bool bHero = false;
		UPrimitiveComponent* Body = nullptr;    // its capsule
	};
	/** (DemoWaterMaps) the bodies that report overlaps now, so the product's setups find them (MaxInteractingWaders). */
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Interacting;
	void RegisterWaders(bool bOn, const TArray<FWader>& Waders);
	void TickWadeSplash(float DeltaSeconds, bool bOn, bool bOnFoot, const TArray<FWader>& Waders);
	/** A fall's FluidNinja setup: the sheet on its face, the churn on its pool, its mist (a fire's handle, no flames). */
	struct FFallSetup
	{
		FVector Foot = FVector::ZeroVector;
		float Yaw = 0.f, Height = 0.f, Width = 0.f;
		int32 Face = 0, Pool = 0, Mist = 0;
	};
	TArray<FFallSetup> FallSetups;
	/** A burning shot's trail: its blaze and its light. */
	struct FTrail
	{
		uint32 Key = 0;
		int32 Handle = 0, Light = 0;
		double Seen = 0.0;
	};
	TArray<FTrail> Trails;
	/** A light that follows a blaze for as long as it runs (a fireball's, a burning collapse's). */
	struct FBlazeLight
	{
		int32 Handle = 0, Light = 0;
		float Size = 1.f, Settle = 1.f;     // it flares up as the fire bursts and settles to this
		float Flash = -1.f;                 // >= 0: no blaze of its own: seconds left of a brief glow
		FVector At = FVector::ZeroVector;
	};
	TArray<FBlazeLight> BlazeLights;
	/** A blaze's embers (NS_Blaze_Embers, a loop of UVLFX's that goes where the blaze is). */
	struct FEmber
	{
		int32 Handle = 0;
		TWeakObjectPtr<UNiagaraComponent> Loop;
	};
	TArray<FEmber> Embers;
	int32 NumFluidLights() const { return Trails.Num() + BlazeLights.Num(); }
	int32 TrailsStarted = 0, Fireballs = 0, FireDusts = 0;
	void StopFall(FFallSetup& F);
	int32 FallsStarted = 0;
	/** A ship as the water knows it: where it was a frame ago (its way and its turn), and what it has just done. */
	struct FShipWater
	{
		FVector Last = FVector::ZeroVector;
		float Yaw = 0.f;
		float SinceWay = 100.f;         // seconds since it was last under way (2.5 m/s and more)
		float StopT = -1.f, DockT = -1.f, SinkT = -1.f;     // seconds into: losing its way, settling in its berth, going down (-1: not)
		bool bLanded = false;
		bool bMet = false;
	};
	TMap<uint32, FShipWater> ShipState;
	int32 ShoreNow = 0;                  // the shore's lapping points written this frame
	int32 ShoreSteps = 0;                // units on the wash's sand (or over a bed the water sheet does not cover) whose steps disturbed the water this frame
	TMap<uint32, FVector> UnitLast;      // ... and each unit in the water (a unit the player drives may report no velocity)
	float WaterClock = 0.f;
	int32 WadersNow = 0, BoatsNow = 0, WaterPointsWritten = 0, WatersStarted = 0;
	int32 Reinits = 0;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraDataChannelAsset> Channel;
	FDelegateHandle TickStartHandle;
	bool bChannelPositions = true;      // the channel's Position is Niagara's position type (else a vector)
	int32 BurstsWritten = 0, PointsWritten = 0;
	TMap<FName, float> SourceSet[int32(EVLNinjaSrc::Count)];
	int32 NextFire = 1;
	int32 FiresStarted = 0, FiresRefused = 0, FiresDropped = 0;
	int32 Collapses = 0, CollapsesRefused = 0, DebrisShown = 0, DebrisLeftOut = 0;
	float DebrisTokens = 0.f;
	float CullClock = 0.f;
	bool bTried = false, bReady = false, bTriedAny = false;
	int32 NextHandle = 1;
	float LoadWait = 0.f;
	// (what was done, for vl.Ninja and the report)
	int32 Shown[int32(EVLNinjaSim::Count)] = {}, Refused[int32(EVLNinjaSim::Count)] = {}, Shared[int32(EVLNinjaSim::Count)] = {};
	int32 Played[int32(EVLNinjaSrc::Count)] = {};
	int32 MostRunning = 0;
};
