#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpringArmComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLCameraGround.generated.h"

class UStaticMeshComponent;

/** What a camera remembers of the ground under it from one frame to the next (UVLCameraGround::KeepAbove). */
struct FVLCameraFloor
{
	float Soft = 0.f;                       // the smoothed floor: it comes up fast and sinks slowly
	FVector LastEye = FVector::ZeroVector;
	bool bValid = false;
};

/**
 * Keeps the cameras out of the ground.
 *
 * THE RULE: a camera's eye is never lower than Clearance over the ground at its own place on the map. "The ground" is
 * the terrain (the actors the path grid stops at: tagged Ground, or SM_Terrain* / SM_Flat_* meshes) and the water's
 * surface; trees, units, buildings and the hidden walls do not count (a camera has always passed through those, and a
 * roof must not throw the view about). Where the terrain hangs over open air (an arch, an overhang, a cave) and the
 * eye is in that air, the floor is the ground under the eye, not the top of what hangs over it: the camera may go
 * under a mountain, never into it. Beyond the terrain's edge the floor is the edge's.
 *
 * An eye that would be too low is LIFTED straight up, and its owner turns the view down to what it was looking at
 * (AVLKing::UpdateOverviewCamera, UVLHeroBoom), so nothing is pulled in or cut short. The lift is smooth: the eye
 * rides on a smoothed floor Clearance over the ground (rising at RiseRate, sinking at FallRate, and looking
 * LookAheadSeconds along its own way so a hillside is climbed before it is met), which a 50 cm step of the voxel
 * ground moves without a jolt; only at HardShare of the clearance is it held up at once.
 *
 * Cost: nothing for an eye higher than everything on the map; else one short trace against the piece of terrain
 * under the eye, a second while the eye moves, two more only while it is lower than the terrain's top. The overview's pivot
 * (FocusZ) is one trace whenever it has moved.
 *
 * vl.Cam.Ground 0 switches all of it off, vl.Cam.Clearance <cm> is the overview's clearance, vl.Cam.Overhang 0 keeps
 * the eye over the top of the terrain everywhere, vl.Cam.Log 1 logs every half second a camera is being held up.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLCameraGround : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLCameraGround* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	/** Is it on, and does this level have ground? */
	bool IsActive();
	/** The overview's clearance, cm (vl.Cam.Clearance). */
	static float OverviewClearance();

	/** The top of the terrain over this point of the map. False: there is none here. */
	bool TopAt(const FVector2D& At, float& OutZ);
	/** The surface a view's pivot rests on over this point: the terrain's top or the water's, the terrain's edge
	 *  beyond it (OutTerrain, OutWater: each by itself). False: this level has no ground. */
	bool SurfaceAt(const FVector2D& At, float& OutZ, float* OutTerrain = nullptr, float* OutWater = nullptr);
	/** The floor under an eye (see the class comment). False: none. */
	bool FloorAt(const FVector& Eye, float Clearance, float& OutZ);

	/**
	 * Lifts Eye to Clearance over the ground under it if it is lower; returns by how much (0: it was clear). State is
	 * the camera's own, from frame to frame; bSnap: the camera was put somewhere new (nothing to smooth from).
	 */
	float KeepAbove(FVector& Eye, FVLCameraFloor& State, float DeltaSeconds, bool bSnap, float Clearance, const TCHAR* Who);

	/**
	 * The Battlefield (shallow) overview and what stands in its way (the owner, 2026-12-06: "go over big things, fade
	 * small things"). Big: the terrain and whatever stands 3 m high and 2.5 m wide on it that is not a tree, a bush, a
	 * rock or a unit (buildings, towers, bridges, ruins, ships). Small: the trees, bushes, rocks and tall grass, whose
	 * materials fade out of the cone between the eye and the place it looks at (SetSight; Tools/ue/build_sight_fade.py).
	 *
	 * SightRise: how far under the horizontal (degrees) the view from Dist behind Focus, turned Yaw, must look to see
	 * Focus over every big thing between and to have its eye over what is under it: BasePitch where nothing is in the
	 * way, at most vl.Cam.RiseCap more. The tops are read with a dozen traces down along the line (closer together
	 * near the focus) and four round the eye; a top counts with vl.Cam.RiseMargin over it at the eye, tapering to
	 * nothing at the focus, so flat ground asks for nothing.
	 */
	float SightRise(const FVector& Focus, float Yaw, float BasePitch, float Dist);
	/**
	 * The overview at the map's edge (the owner, 2026-12-09: panned to the edge of a map that is not an island, the
	 * camera "runs into the mountain and ends up becoming behind the mountain"). The focus may go to the map's very
	 * side, and the eye is Dist behind it: past a side where the land runs on, that is in the lands round the map (the
	 * Backdrop's wooded hills, which have no collision: KeepAbove knows nothing of them) or over the mountains the map
	 * itself ends in, with their shoulder between the eye and the place looked at. So near such a side (UVLGrid::
	 * LandEdgeNear: within vl.Cam.EdgeBand of it, fading out over as much again) the view is steepened, at the same
	 * distance, in every camera angle:
	 *  - the eye leaves the map only high over the lands beyond the side: vl.Cam.EdgeHead (22 m: the woods' canopy
	 *    from well above, not from among its blocks) over the side's own height, and vl.Cam.EdgeSlope more a metre out
	 *    (how fast those lands may rise). Close in, where the view is not that high, it stays over the map and looks
	 *    down steeply; further out it floats over the forest beyond the side, a little steeper than usual;
	 *  - and it sees the focus over the map's own ground between (the terrain only, vl.Cam.RiseSlack over the line).
	 * It comes on as the focus nears the side (from 40 m before the eye has reached it), so a pan to the
	 * edge tilts the view smoothly; AVLKing damps it like the Battlefield view's rise.
	 * Returns the degrees under the horizontal the view must look, BasePitch (nothing in the way, a shore, an island
	 * map, vl.Cam.Edge 0) to 78. A dozen short traces against the terrain while the eye is near such a side, else none.
	 */
	float EdgeRise(const FVector& Focus, float Yaw, float BasePitch, float Dist);
	/**
	 * And the overview's focus stops short of such a side, by vl.Cam.EdgeInset of the view's distance (a fifth: 5 m
	 * close in, 9 m at the usual zoom, 40 m at most): the side is then still in the picture whichever way the view is
	 * turned (the picture is wider than that on either hand of the focus), and less of it is the woods beyond the map.
	 * At a shore the focus goes to the side as before. True: Focus was brought in.
	 */
	bool KeepFocusIn(FVector& Focus, float Dist);
	/** The top of the big things at and round an eye (within 1.2 m of it). False: nothing there. */
	bool RoofAt(const FVector& Eye, float& OutZ);
	/** Tells the fading materials the view (MPC_Sight): On 0 fades nothing. */
	void SetSight(const FVector& Eye, const FVector& Focus, float Dist, float On);
	/** cm an eye stays over a roof it has ended up over (AVLKing::UpdateOverviewCamera holds it there at once). */
	static float RoofClearance();
	/** Seconds the rise takes going up and coming down (critically damped), the most it adds (degrees). */
	static float RiseUpTime();
	static float RiseDownTime();

	/** The floor comes up at this rate and sinks at that one (1 / seconds, as FInterpTo's speed). */
	float RiseRate = 12.f;
	float FallRate = 2.5f;
	/** The eye is held at once at this share of its clearance (the rest of it is the room the smoothing has). */
	float HardShare = 0.45f;
	/** The floor is also read this far along the eye's way over the map (seconds of its speed, at most LookAheadMax cm). */
	float LookAheadSeconds = 0.35f;
	float LookAheadMax = 3000.f;

private:
	struct FPiece
	{
		TWeakObjectPtr<UStaticMeshComponent> Comp;
		FBox Box;
	};
	bool Collect();
	/** The nearest thing of the terrain between two points, one over the other. */
	bool Trace(const FVector2D& At, float FromZ, float ToZ, FHitResult& Out);

	/** The top of the big things over a point, from FromZ down (trees, rocks, units and hidden walls passed through). */
	bool BigTopAt(const FVector2D& At, float FromZ, float& OutZ, bool* bOutGround = nullptr);
	bool IsBig(const FHitResult& Hit, bool* bOutGround = nullptr);

	TMap<uint32, uint8> BigKnown;       // (a component's unique id: 0 small, 1 big, 2 the ground)
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialParameterCollection> SightParams;
	bool bSightLooked = false;
	float SightOnNow = -1.f;

	TArray<FPiece> Pieces;
	FBox Bounds = FBox(ForceInit);
	bool bLandsRound = false;           // the level has scenery (Backdrop) reaching out past its ground
	double NextCollect = 0.0;
	double NextLog = 0.0;

	// Per-frame query caches for steady overview camera (invalidated on camera move or grid/building revision change)
	struct FRiseCache
	{
		bool bValid = false;
		FVector Focus = FVector::ZeroVector;
		float Yaw = 0.f, BasePitch = 0.f, Dist = 0.f;
		uint32 GridRev = MAX_uint32;
		float Result = 0.f;
	};
	FRiseCache SightCache;
	FRiseCache EdgeCache;
	struct FRoofCache
	{
		bool bValid = false;
		FVector Eye = FVector::ZeroVector;
		uint32 GridRev = MAX_uint32;
		bool bHit = false;
		float Z = 0.f;
	};
	FRoofCache RoofCache;
};

/**
 * The hero camera's arm (AVLKing::Boom): a spring arm whose far end is kept out of the ground (UVLCameraGround). Its
 * probe against the world stays off (trees and roofs must not yank a diorama camera in); instead an eye that would be
 * in a hillside, or under the ground because the view was turned up, is lifted over it and turned to look at what
 * the arm was looking at, so the unit stays where it was in the picture.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLHeroBoom : public USpringArmComponent
{
	GENERATED_BODY()

public:
	/** cm over the ground. (Less than the overview's: looking up from behind the unit on flat ground, the eye is 80 cm
	 *  over it, and that view is to stay as it was.) */
	UPROPERTY(EditAnywhere, Category = "Voxel|Camera")
	float GroundClearance = 60.f;

	/** First person (AVLKing, V): the camera is at the unit's eyes, kept neither over the ground nor out of a ship. */
	bool bEyeView = false;

protected:
	virtual void UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime) override;

private:
	FVLCameraFloor Floor;
	float ShipArm = -1.f, ShipLift = 0.f, ShipSwing = 0.f;     // (2026-12-02) held in by a ship's mast or castle, turned over or round it: AVLTroopShip::KeepCameraOut
};
