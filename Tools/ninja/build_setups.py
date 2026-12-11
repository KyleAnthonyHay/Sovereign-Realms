"""Builds the game's FluidNinja templates, /Game/FX/ninja/L_NinjaSetups (run in the open editor):

    python Tools/ue_py.py Tools/ninja/build_setups.py 900

The manual's own porting method (chapter 3): the setups are copied out of FluidNinja's demo levels and pasted into a
level of the game. That level is never played: UVLNinja (VLNinja.*) loads it hidden and uses its actors as TEMPLATES,
spawning a copy of one wherever an effect is wanted. So:
  - nothing of the product is edited, and no asset of it is named in C++: what the templates reference is cooked with
    the level (/Game/FX is always cooked);
  - a setup is retuned HERE (TUNE below) or by hand in the level in the editor (the owner can open it, change a
    template's Details and save); the game picks it up at its next start.

A template is found by its tag: VLNinja.<Name> (a NinjaLive actor: a simulation container) or VLNinjaSrc.<Name> (a
Niagara actor: a particle source that writes to FluidNinja's data channel; the game spawns its system).

SETUPS: name -> (demo level, the demo actor's label, what is changed on the copy). A setup made here from a demo
actor that used a Heterogeneous Volume has that switched off: the game draws surface materials only
(Docs/UE59/FLUIDNINJA.md, Decisions).
ONLY = ['Dust', ...] before exec: just those (the others are kept as they are in the level).
"""
import unreal

LEVEL = "/Game/FX/ninja/L_NinjaSetups"
DEMO = "/Game/FluidNinjaLive/Levels/"
MAT = "/Game/FluidNinjaLive/OutputMaterials/"
SRC = "/Game/FluidNinjaLive/Input/Niagara/"

# The game's own output materials: instances of the product's, in /Game/FX/ninja (the product's are never edited).
# name: (parent, scalars, vectors). "Color 1" is the fluid where it is dense, "Color 2" where it thins out: the game sets
# both at run time from what was struck (UVLNinja::Tint), so the values here are only what the editor shows.
MATERIALS = dict(
    MI_VLNinja_Smoke=(MAT + "Surface_Various/MI_SimOutput_DetailMappedSmoke", {}, {"Color 1": (0.05, 0.05, 0.055, 1.0), "Color 2": (0.20, 0.20, 0.21, 1.0)}),
    MI_VLNinja_Dust=(MAT + "Surface_Various/MI_SimOutput_DetailMappedSmoke", {}, {"Color 1": (0.34, 0.26, 0.17, 1.0), "Color 2": (0.52, 0.44, 0.33, 1.0)}),
    MI_VLNinja_FallWater=(MAT + "Surface_Various/MI_SimOutput_DetailMappedSmoke", {}, {"Color 1": (0.80, 0.86, 0.90, 1.0), "Color 2": (0.93, 0.96, 0.98, 1.0)}),
    MI_VLNinja_GroundDust=(MAT + "Surface_Various/MI_SimOutput_DetailMappedSmoke", {}, {"Color 1": (0.34, 0.26, 0.17, 1.0), "Color 2": (0.52, 0.44, 0.33, 1.0)}),
)

# name: dict(level, actor (the demo actor's label), at (cm, where the template stands in the template level), props
# (properties of the NinjaLive actor), comp (properties of its NinjaLiveComponent), mat (its output material, one of
# MATERIALS; none: the demo's own), pool (how many of it the level holds: the most that can run at once))
SETUPS = dict(
    # a flame with its smoke, camera facing, 4 m: the bonfire fed by particles (Fire_Smoke_Explosive, stage 2)
    Fire=dict(level="Fire_Smoke_Explosive", actor="BonfireSim2", at=(0, 0, 0), pool=4),
    # a column of smoke, camera facing, 16 m (stage 6's, without its smoke volume: a surface material instead)
    Smoke=dict(level="Fire_Smoke_Explosive", actor="BonfireSmoke2", at=(3000, 0, 0), mat="MI_VLNinja_Smoke", pool=4,
               comp=dict(SVolumeRender=False, ForceHideVisualizationMesh=False, ResolutionX=384, ResolutionY=384, ComponentActivatedByPawnProximity=False)),
    # a burst of dust in the air, camera facing, 10 m: stage 6's smoke column again, made to hang instead of rise and
    # to keep its density for some seconds (tried and left: stage 16's airborne smoke, which stays empty without its
    # heterogeneous volume and its pawn)
    Dust=dict(level="Fire_Smoke_Explosive", actor="BonfireSmoke2", at=(6000, 0, 0), mat="MI_VLNinja_Dust", pool=3,
              props=dict(TraceMeshSize=unreal.Vector(10, 10, 10), InteractionVolumeSize=unreal.Vector(10, 10, 10)),
              comp=dict(SVolumeRender=False, ForceHideVisualizationMesh=False, ResolutionX=256, ResolutionY=256, ComponentActivatedByPawnProximity=False,
                        ExtentsXYZ=unreal.Vector(10, 10, 10), DirectVelocityZ=0.06, DensityAccumulation=1.02, SimSpeed=0.7,
                        ParticleBrushSize=1.2, BrushStrength=0.3, DestructibleBrushSize=2.0)),
    # dust rolling out over the ground, flat, 15 m: the same column laid down (tried and left: stage 16's ground smoke)
    GroundDust=dict(level="Fire_Smoke_Explosive", actor="BonfireSmoke2", at=(9000, 0, 0), mat="MI_VLNinja_GroundDust", pool=2,
                    props=dict(TraceMeshSize=unreal.Vector(15, 15, 2), InteractionVolumeSize=unreal.Vector(15, 15, 2)),
                    comp=dict(SVolumeRender=False, ForceHideVisualizationMesh=False, ResolutionX=384, ResolutionY=384, ComponentActivatedByPawnProximity=False,
                              ExtentsXYZ=unreal.Vector(15, 15, 2), CameraFacing=False, DirectVelocityZ=0.0, DirectVelocityInWorldSpace=False,
                              DensityAccumulation=1.02, DestructibleBrushSize=2.0)),
    # the water round wading troops and boats, flat on the water, 24 m: the ship's sea of Misc/Water_Sparse_Sea_Ship
    # made small. It is never drawn itself (its mesh is hidden, so it must not pause when "not visible"): the game's own
    # water material reads its density target inside a round patch (UVLNinja::TickWater, M_W2_Water's SimKind)
    Water=dict(level="Misc/Water_Sparse_Sea_Ship", actor="NinjaLive_Area_Water", at=(12000, 0, 0), pool=2,
               props=dict(TraceMeshSize=unreal.Vector(24, 24, 1), InteractionVolumeSize=unreal.Vector(24, 24, 6), OverlapBasedInteraction=False),
               comp=dict(ExtentsXYZ=unreal.Vector(24, 24, 6), ResolutionX=512, ResolutionY=512, ForceHideVisualizationMesh=True, PauseSimWhenNotVisible=False,
                         EnableMeshDistanceFieldReader=False, DriveNiagaraComponentInTaggedActors="", ExposeOutputMaterialToSurfaceAlignedNiagaraMeshes=False,
                         ComponentActivatedByPawnProximity=False, SimSpeed=0.6)),
    # THE DEMO'S OWN CHARACTER-IN-THE-SEA SETUP (11 Dec 2026, the owner, on Baal-Perazim: "use Fluid Ninja's library for
    # making the water interactable and splash like it does in the demo"). Only the maps UVLNinjaSettings::DemoWaterMaps
    # names use these (Baal-Perazim); every other map keeps Water above. Both are copied whole out of
    # Water_Sparse_Sea_Quiet, with the Niagara systems the demo attached to them, and who disturbs them is found the
    # product's way: by overlap of their interaction volume (pawns, as the demo's character; UVLNinja::RegisterWaders).
    # Changed on the copies, and why: the demo's landscape height field and its fixed sim height are off (our ground is
    # static blocks and our water a Water System body: the plane is where the game puts it), and so is the
    # distance-field reader; their own meshes stay hidden (the area water is drawn by the game's water material through
    # its velocity/density target, UVLNinja::TickWater, M_W2_Water's SimKind 1).
    #   WadeArea: NinjaLive_Area_Water with NS_WaterSplash_Area (spray where the fluid moves fast) and
    #             NS_WaterBubbles_Area (foam bubbles): the wake and the trail. 80 m at 2048^2 in the demo; 24 m at 512^2
    #             here (the budget's), the size and texel of Water.
    #   Wade:     NinjaLive_Niagara with NS_WaterSplash_Local: the 20 m simulation the demo parents to its character,
    #             the splash at the legs. The game moves it with the played hero, or the nearest wading troops.
    WadeArea=dict(level="Water_Sparse_Sea_Quiet", actor="NinjaLive_Area_Water", at=(33000, 0, 0), pool=2,
                  props=dict(TraceMeshSize=unreal.Vector(24, 24, 1), InteractionVolumeSize=unreal.Vector(24, 24, 3)),
                  comp=dict(ExtentsXYZ=unreal.Vector(24, 24, 1), ResolutionX=512, ResolutionY=512, ForceHideVisualizationMesh=True, PauseSimWhenNotVisible=False,
                            EnableMeshDistanceFieldReader=False, EnableHeightField=False, DriveNiagaraComponentInTaggedActors="",
                            ExposeOutputMaterialToSurfaceAlignedNiagaraMeshes=False, ComponentActivatedByPawnProximity=False)),
    Wade=dict(level="Water_Sparse_Sea_Quiet", actor="NinjaLive_Niagara", at=(36000, 0, 0), pool=2,
              comp=dict(PauseSimWhenNotVisible=False, EnableHeightField=False, UseHeightAsCollisionMask=False, ForceSimInitialZPosition=False,
                        ComponentActivatedByPawnProximity=False)),
    # THE DEMO BEACH'S WHITEWATER (Water_Dense_Sea, the beach the owner walked: its NinjaLive_Water_100m carries
    # SurfaceAlignedParticles as "PARTICLES 100m simdriven - whitewater"). A DONOR, never run: UVLNinja takes a copy of
    # that component, with all the demo's settings, and gives it to the WadeArea containers as they wake; the donor
    # itself is switched off when the level comes in. Its own simulation is made as small as it goes meanwhile.
    Whitewater=dict(level="Water_Dense_Sea", actor="NinjaLive_Water_100m", at=(39000, 0, 0), pool=1, tag="VLNinjaFx.",
                    props=dict(TraceMeshSize=unreal.Vector(2, 2, 1), InteractionVolumeSize=unreal.Vector(2, 2, 1), OverlapBasedInteraction=False),
                    comp=dict(ExtentsXYZ=unreal.Vector(2, 2, 1), ResolutionX=32, ResolutionY=32, ForceHideVisualizationMesh=True, PauseSimWhenNotVisible=True,
                              EnableMeshDistanceFieldReader=False, EnableHeightField=False, DriveNiagaraComponentInTaggedActors="",
                              ExposeOutputMaterialToSurfaceAlignedNiagaraMeshes=False, ComponentActivatedByPawnProximity=True)),
    # the water round BOATS (the owner, 10 Dec 2026: "we want the boats to be able to integrate and interact with this new
    # water system"): the same sea, 48 m, so a hull of 25 m has its bow wave before it and its wake behind it inside one
    # simulation (9 cm a texel; the waders' is 5). UVLNinja::TickWater starts it for a boat and Water for a wader.
    Sea=dict(level="Misc/Water_Sparse_Sea_Ship", actor="NinjaLive_Area_Water", at=(24000, 0, 0), pool=2, spacing=6000.0,
             props=dict(TraceMeshSize=unreal.Vector(48, 48, 1), InteractionVolumeSize=unreal.Vector(48, 48, 6), OverlapBasedInteraction=False),
             comp=dict(ExtentsXYZ=unreal.Vector(48, 48, 6), ResolutionX=512, ResolutionY=512, ForceHideVisualizationMesh=True, PauseSimWhenNotVisible=False,
                       EnableMeshDistanceFieldReader=False, DriveNiagaraComponentInTaggedActors="", ExposeOutputMaterialToSurfaceAlignedNiagaraMeshes=False,
                       ComponentActivatedByPawnProximity=False, SimSpeed=0.6)),
    # A WATERFALL (the owner, 2026-12-09: "a real FluidNinja setup at each waterfall ... the fall itself, its plunge
    # pool, the mist and spray, and the churn where it hits the river"): the product's own waterfall, stage 2 of
    # Water_Sparse_River, its two simulations. The game stands the first on a fall's face and lays the second on its
    # pool (UVLNinja::TickWater), and feeds both itself along the fall's crest and foot, so each fits its fall's width:
    # the demo's bitmap sources are off (DensityTxtMult 0), and so are its rocks' distance fields and its volumes.
    # Each draws its own mesh as white water (MI_VLNinja_FallWater): the product's own waterfall material (MI_Waterfall2)
    # refracts what is behind it and stood as a dark pane over the block art's bright fall.
    FallFace=dict(level="Water_Sparse_River", actor="Waterfall1base", at=(15000, 0, 0), pool=2, mat="MI_VLNinja_FallWater",
                  comp=dict(HVolumeRender=False, ForceHideVisualizationMesh=False, Apply1stOutMatToActorsWithTag="", EnableMeshDistanceFieldReader=False,
                            UseAsCollisionMask=False, ComponentActivatedByPawnProximity=False, DensityTxtMult=0.0, PauseSimWhenNotVisible=True)),
    FallPool=dict(level="Water_Sparse_River", actor="Waterfall1splashbottom", at=(18000, 0, 0), pool=2, mat="MI_VLNinja_FallWater",
                  comp=dict(HVolumeRender=False, SVolumeRender=False, ForceHideVisualizationMesh=False, Apply2ndOutMatToActorsWithTag="",
                            ComponentActivatedByPawnProximity=False, DensityTxtMult=0.0, PauseSimWhenNotVisible=True)),
    # A GREAT FIRE (the owner, 2026-12-09: "fire must be spectacular"; References/FluidNinja/fire_reference.png): the
    # particle-fed bonfire of stage 2 again, three times the size. The game feeds it itself, a point of fire a frame
    # from every burning place of a building, from a burning shot in flight, from the falling fragments of a building
    # that fell while it burned (UVLNinja::Point), so its flames rise from all of them and roll together.
    Blaze=dict(level="Fire_Smoke_Explosive", actor="BonfireSim2", at=(21000, 0, 0), pool=6,      # (6: four burning buildings leave two for a shot's trail and its fireball)
               props=dict(TraceMeshSize=unreal.Vector(12, 12, 12), InteractionVolumeSize=unreal.Vector(12, 12, 12)),
               comp=dict(ExtentsXYZ=unreal.Vector(12, 12, 12), ResolutionX=512, ResolutionY=512, ParticleBrushSize=3.5, BrushStrength=0.32, DensityAccumulation=1.0, DestructibleBrushSize=3.0)),      # (0.6 burnt out to a white ball once a burning fire was no longer held in its fade: 2026-12-10)
)
# HOW LONG DUST HANGS is DensityAccumulation, and it is touchy (measured 2026-12-09 with `vl.Ninja probe`, one burst
# into the 10 m dust container): 1.0 and below, the dust is gone in three seconds; 1.02, it spreads and halves in
# about seven; 1.04 and above, it feeds on itself and fills the container. Keep it between 1.01 and 1.025.
# every template: it runs wherever the game puts it, never waiting for a pawn to come near
ALWAYS_ACTOR = dict(SimActivatedByPawnProximity=False, ShowTraceMeshInEditor=False, ShowInteractionVolumeInEditor=False)
ALWAYS_COMP = dict(DataChannelPointReaderEnabled=True)
# the particle sources: name -> the product's system
SOURCES = dict(
    Fire=SRC + "NS_WriteDataCh_GPU_Bonfire",
    Smoke=SRC + "NS_WriteDataCh_GPU_BonfireSmoke",
    Burst=SRC + "NS_WriteDataCh_GPU_Source_BurstRadial",
    Puff=SRC + "NS_WriteDataCh_GPU_Source_Burst",
)

ONLY = globals().get("ONLY")
LES = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
UES = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)


def cmd(text):
    unreal.SystemLibrary.execute_console_command(UES.get_editor_world(), text)


def by_label(label):
    return [a for a in EAS.get_all_level_actors() if a.get_actor_label() == label]


def by_tag(tag):
    return [a for a in EAS.get_all_level_actors() if unreal.Name(tag) in a.tags]


def set_props(obj, props):
    for k, v in (props or {}).items():
        try:
            obj.set_editor_property(k, v)
        except Exception as e:      # (a property the product renamed: say so, carry on)
            print("  ! %s.%s = %r: %s" % (obj.get_name(), k, v, e))


def load(path, keep=False):
    """Opens a level. keep: what was changed in the one that is open is saved first (the template level); else thrown away
    (a demo level is only read)."""
    P = unreal.LevelEditorUnsavedChangesPolicy
    LES.load_level(path, P.SAVE if keep else P.DISCARD)


def open_target():
    if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
        load(LEVEL)
    else:
        LES.new_level(LEVEL)


def ensure_material(name):
    """The game's instance of one of the product's output materials (made once; its values set again every run)."""
    parent, scalars, vectors = MATERIALS[name]
    path = "/Game/FX/ninja/" + name
    mi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not mi:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, "/Game/FX/ninja", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    L = unreal.MaterialEditingLibrary
    L.set_material_instance_parent(mi, unreal.load_asset(parent))
    for k, v in scalars.items():
        L.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in vectors.items():
        L.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(*v))
    L.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, False)
    return mi


wanted = {n: s for n, s in SETUPS.items() if not ONLY or n in ONLY}
# (with ONLY: just the materials those templates use, so a partial run saves nothing else)
for name in MATERIALS:
    if not ONLY or any(s.get("mat") == name for s in wanted.values()):
        ensure_material(name)

if unreal.EditorAssetLibrary.does_asset_exist(LEVEL) and not ONLY:
    load(LEVEL, keep=True)
    for a in list(EAS.get_all_level_actors()):
        for t in a.tags:
            if str(t).startswith("VLNinja.") and str(t)[8:] not in SETUPS:
                print("gone from the table: %s" % a.get_actor_label())
                EAS.destroy_actor(a)
                break
    LES.save_current_level()
for n, s in wanted.items():
    # one at a time (the demo level is opened again for each: a reload makes the actors found before it stale)
    load(DEMO + s["level"], keep=True)
    found = by_label(s["actor"])
    if not found:
        print("! %s: no actor labelled %s in %s" % (n, s["actor"], s["level"]))
        continue
    EAS.set_selected_level_actors([found[0]])
    cmd("EDIT COPY")
    open_target()
    tag = s.get("tag", "VLNinja.") + n       # (VLNinjaFx.<Name>: a donor of Niagara systems, never run itself)
    for old in by_tag(tag):
        EAS.destroy_actor(old)
    EAS.set_selected_level_actors([])
    cmd("EDIT PASTE TO=ORIGINAL")
    new = EAS.get_selected_level_actors()
    if len(new) != 1:
        print("! %s: the paste gave %d actors" % (n, len(new)))
        continue
    t = new[0]
    t.set_actor_label("VLNinja_" + n)
    t.set_folder_path("Templates")
    t.tags = [unreal.Name(tag)]
    t.set_actor_location_and_rotation(unreal.Vector(*s["at"]), t.get_actor_rotation(), False, True)
    set_props(t, ALWAYS_ACTOR)
    set_props(t, s.get("props"))
    comp = t.get_editor_property("NinjaLiveComponent")
    set_props(comp, ALWAYS_COMP)
    set_props(comp, s.get("comp"))
    if s.get("mat"):
        set_props(comp, dict(PrimaryOutputMaterials=[unreal.load_asset("/Game/FX/ninja/" + s["mat"])], PrimaryOutputMaterialSelected=0))
    # the pool: copies of it side by side (each a simulation of its own)
    for k in range(1, int(s.get("pool", 1))):
        d = EAS.duplicate_actor(t, None, unreal.Vector(0.0, float(s.get("spacing", 2000.0)) * k, 0.0))
        d.set_actor_label("VLNinja_%s_%d" % (n, k + 1))
    print("%s: %s of %s -> %s at %s, %d in the pool" % (n, s["actor"], s["level"], t.get_name(), s["at"], int(s.get("pool", 1))))
    LES.save_current_level()

if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
    load(LEVEL, keep=True)
else:
    LES.new_level(LEVEL)
i = 0
for n, path in SOURCES.items():
    if ONLY and n not in ONLY:
        continue
    for old in by_tag("VLNinjaSrc." + n):
        EAS.destroy_actor(old)
    sys = unreal.load_asset(path)
    if not sys:
        print("! source %s: no system %s" % (n, path))
        continue
    a = EAS.spawn_actor_from_object(sys, unreal.Vector(i * 500.0, -3000.0, 0.0))
    a.set_actor_label("VLNinjaSrc_" + n)
    a.set_folder_path("Sources")
    a.tags = [unreal.Name("VLNinjaSrc." + n)]
    nc = a.get_component_by_class(unreal.NiagaraComponent)
    nc.set_editor_property("auto_activate", False)       # (a template: it never plays in the template level)
    print("source %s: %s" % (n, path))
    i += 1
LES.save_current_level()
print("templates:", sorted(str(t) for a in EAS.get_all_level_actors() for t in a.tags if str(t).startswith("VLNinja")))
