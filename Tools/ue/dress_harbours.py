"""Dresses the harbours of the level that is open in the editor (the facelift of 2026-12-01, after the owner's
picture of a harbour: finger piers beside the T pier, a plank walk along the quay, bollards, lanterns, goods by the
harbour house and the crane, nets drying, a rowing boat between the piers):

    python3 Tools/ue_py.py -c "import unreal; unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level('/Game/Maps/L_RealmV2')"
    python3 Tools/ue_py.py Tools/ue/dress_harbours.py          (a call of its own: a level just loaded answers no traces yet)
    ... -c "SAVE=False; exec(open(r'<abs>/Tools/ue/dress_harbours.py').read())"     look first, save nothing
    ... -c "CLEAR=True; exec(...)"                                                   only take the dressing away

A harbour is each SM_Dock of the level (the T pier, tagged Name:Dock). Everything is laid out in the pier's own frame
(x along the quay, y out to sea, the quay's edge at y = 0) and only where the level has room for it: every piece is
tried against the level itself (traces from above), so the same rules dress every map, and a map with no quay (the
pier at the foot of a stair: The Realm, Crownfall) gets the boat only. What is laid:
  SM_Port_PierLong   (2026-12-02, the owner: "the boats should dock parallel with the extended wood planks ... how else
                     would three boats fit at one time? widen the planks a little bit so that the boats can fit in
                     between"; "the dock plank extensions probably have to be a bit longer too") two long finger piers,
                     22 m out, laid so that the T pier and the two fingers make THREE SLIPS, one for each ship a side may
                     have (UVLHarbours::MaxShips): between the T pier and the first finger, between the two fingers, and
                     along the outer side of the last one. A slip is 9 m of clear water between the piles (a Hulk, 7.9 m
                     over its shields, with half a metre either side), so the fingers stand 14.9 and 27.1 m from the T
                     pier (one side of it), or 14.9 m either side of it. Every such layout is tried against the level
                     (the quay whole behind each finger, open water under each finger, in each slip out to 27.5 m where
                     the longest hull's stern lies, and before it out to 55 m where a ship lines up to come in) and the
                     one with the most slips, then the most quay at their heads, then the most compact, is laid. They
                     are solid, as SM_Dock is: units walk on them; the ships glide in and out of the slips
                     (VLTroopShip.cpp).
  HD_Slip<n>         a TargetPoint per slip (tags HarbourSlip, Slip:<n>, SlipW:<cm>, SlipLen:<cm>, SlipSide:<+-1>): the
                     middle of the slip's head on the quay's edge, turned out to sea; SlipSide the side (of the point's
                     right) of the finger the ship's gangplank goes to. The game finds the slips by these (UVLFleet).
  SM_Port_Boardwalk  a plank walk 2 m deep along the quay's edge from pier to pier (no collision)
  SM_Port_Bollard, SM_LanternPost (with its lamp), SM_CrateStack / SM_Barrel / SM_Sacks / SM_Crate, SM_Port_Nets,
  SM_Port_Rowboat    no collision, all of them: they change no path, no berth and no chart
  point lights       for the harbour house's own two lanterns (SM_Port_Warehouse.json)
Everything it spawns is tagged HarbourDress and filed under <the level's folder>/HarbourDress; running it again takes
the old dressing away first. It moves, retags and resaves nothing else: the harbour house (SM_Port_Warehouse, the
harbour's click target: UVLHarbours, VLDock.cpp), the T pier and the TroopShip marks stay exactly as they are.
"""
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
MESH = "/Game/Voxel/Meshes/"
TAG = "HarbourDress"
SAVE = globals().get("SAVE", True)
CLEAR = globals().get("CLEAR", False)
eal = unreal.EditorAssetLibrary
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
# The slips (m, the pier's frame): T_HALF the T pier's head with its piles (SM_Dock.json), FING_HALF a finger with its
# piles and lamps (SM_Port_PierLong.json), SLIP_W the clear water of a slip, FING_LEN a finger's length, STERN where the
# longest hull's stern lies (its stem 1.5 m off the quay), LANE how far out a ship lines up to come in.
T_HALF, FING_HALF, SLIP_W, FING_LEN, STERN, LANE = 4.25, 1.625, 9.0, 22.0, 27.5, 55.0
LAMP = dict(lumens=9.0, radius=480.0, draw=30000.0, fade=8000.0, color=(1.0, 0.76, 0.48))       # build_level.py's lamps


def mesh_of(a):
    if isinstance(a, unreal.StaticMeshActor) and a.static_mesh_component and a.static_mesh_component.static_mesh:
        return a.static_mesh_component.static_mesh.get_name()
    return ""


def meta(name):
    p = os.path.join(ROOT, "SourceArt", "Meshes", name + ".json")
    return json.load(open(p)) if os.path.exists(p) else {}


class Frame:
    """An actor's own frame on the ground plane, in metres: (x, y) -> the world."""
    def __init__(self, actor):
        self.o = actor.get_actor_location()
        self.yaw = actor.get_actor_rotation().yaw
        r = math.radians(self.yaw)
        self.c, self.s = math.cos(r), math.sin(r)

    def world(self, x, y, z=0.0):
        return unreal.Vector(self.o.x + (x * self.c - y * self.s) * 100.0, self.o.y + (x * self.s + y * self.c) * 100.0, self.o.z + z * 100.0)

    def local(self, v):
        dx, dy = (v.x - self.o.x) / 100.0, (v.y - self.o.y) / 100.0
        return dx * self.c + dy * self.s, -dx * self.s + dy * self.c


def probe(f, x, y, top=40.0):
    """What lies under (x, y) of the frame, seen from above: ('quay', z) the level's ground within 30 cm of the frame's
    height, ('water', z) nothing or anything a hand under it, ('thing', z) whatever else (a building, a prop, a cliff).
    top (m over the frame): what stands higher is not seen (the crane's jib over the quay's edge)."""
    p = f.world(x, y)
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(p.x, p.y, f.o.z + top * 100.0), unreal.Vector(p.x, p.y, f.o.z - 1200.0),
                                                 unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
    if hit is None:
        return ("water", -12.0)
    t = hit.to_tuple()
    z = (t[5].z - f.o.z) / 100.0
    a = t[9]
    if z < -0.6:
        return ("water", z)
    if a is not None and a.actor_has_tag("Ground") and abs(z) < 0.3:
        return ("quay", z)
    return ("thing", z)


def all_are(f, kind, pts, top=40.0):
    return all(probe(f, x, y, top if y < 3.0 else 40.0)[0] == kind for (x, y) in pts)


SPAWNED = []


def put(name, f, x, y, z=0.0, yaw=0.0, scale=(1.0, 1.0, 1.0), solid=False, folder="HarbourDress"):
    sm = eal.load_asset(MESH + name)
    if sm is None:
        print("  no mesh", name)
        return None
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, f.world(x, y, z), unreal.Rotator(roll=0.0, pitch=0.0, yaw=f.yaw + yaw))
    a.set_actor_label(name.replace("SM_", "HD_"))
    a.set_folder_path(folder)
    a.set_actor_scale3d(unreal.Vector(*scale))
    c = a.static_mesh_component
    c.set_static_mesh(sm)
    c.set_mobility(unreal.ComponentMobility.STATIC)
    a.tags = [unreal.Name(TAG)]
    if not solid:
        c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        c.set_editor_property("affect_distance_field_lighting", False)
    SPAWNED.append(a)
    for (lx, ly, lz, vol) in meta(name).get("lights", []):
        if vol >= 0.004:
            r = math.radians(yaw)
            ux, uy = lx * scale[0], -ly * scale[1]                           # Blender's y is Unreal's -y
            lamp(f, x + ux * math.cos(r) - uy * math.sin(r), y + ux * math.sin(r) + uy * math.cos(r), z + lz * scale[2], vol, folder)
    return a


def lamp(f, x, y, z, vol, folder="HarbourDress"):
    a = eas.spawn_actor_from_class(unreal.PointLight, f.world(x, y, z), unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0))
    a.set_folder_path(folder)
    a.set_actor_label("HD_Lamp")
    a.tags = [unreal.Name(TAG)]
    lc = a.get_component_by_class(unreal.PointLightComponent)
    lc.set_mobility(unreal.ComponentMobility.STATIONARY)
    size = min(1.0, max(0.25, (vol / 0.12) ** 0.5))
    lc.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
    lc.set_editor_property("intensity", LAMP["lumens"] * size)
    lc.set_editor_property("attenuation_radius", LAMP["radius"] * (0.6 + 0.4 * size))
    lc.set_editor_property("light_color", unreal.Color(int(LAMP["color"][2] * 255), int(LAMP["color"][1] * 255), int(LAMP["color"][0] * 255), 255))
    lc.set_editor_property("source_radius", 12.0)
    lc.set_editor_property("cast_shadows", False)
    lc.set_editor_property("volumetric_scattering_intensity", 0.6)
    lc.set_editor_property("max_draw_distance", LAMP["draw"])
    lc.set_editor_property("max_distance_fade_range", LAMP["fade"])
    SPAWNED.append(a)
    return a


def free(f, x, y, r=0.6):
    """Is there bare quay under a prop of radius r at (x, y)?"""
    return all_are(f, "quay", [(x, y), (x - r, y - r), (x + r, y - r), (x - r, y + r), (x + r, y + r)])


def goods(f, items, folder, dock=None, roots=()):
    """Props on bare quay; none in the way out of a pier (within 2.6 m of its root along the quay, near the edge)."""
    n = 0
    for (name, x, y, yaw, r) in items:
        if dock is not None:
            dx, dy = dock.local(f.world(x, y))
            if dy > -3.2 and any(abs(dx - rx) < 2.6 for rx in roots):
                continue
        if free(f, x, y, r):
            put(name, f, x, y, 0.0, yaw, folder=folder)
            n += 1
    return n


def layouts(side):
    """Every layout of two fingers and three slips round the T pier at x = 0: [(fingers, [(slip middle, its finger)])].
    One side (d): the fingers at d * 14.875 and d * 27.125, the slips between the T pier and the first, between the
    two, and outside the second. Both sides: a finger 14.875 m either side, a slip each side of the T pier and one
    outside a finger (either; where a slip by the T pier is not clear, outside both). The harbour house's side first.
    The first three slips of a layout that are clear are laid."""
    f1 = T_HALF + SLIP_W + FING_HALF
    pitch = SLIP_W + 2.0 * FING_HALF
    s0 = T_HALF + SLIP_W * 0.5
    out = []
    for d in (side, -side):
        out.append(([d * f1, d * (f1 + pitch)], [(d * s0, d * f1), (d * (s0 + pitch), d * f1), (d * (f1 + pitch + FING_HALF + SLIP_W * 0.5), d * (f1 + pitch))]))
    for d in (side, -side):
        outer = f1 + FING_HALF + SLIP_W * 0.5
        out.append(([d * f1, -d * f1], [(d * s0, d * f1), (-d * s0, -d * f1), (d * outer, d * f1), (-d * outer, -d * f1)]))
    return out


def root_ok(f, x, crane_x):
    """Bare quay behind a finger's root (where its troops come ashore), the crane's foot not on it."""
    if any(abs(x - cx) < FING_HALF + 1.8 and cy > -3.6 for (cx, cy) in crane_x):
        return False
    return all_are(f, "quay", [(x + dx, y) for dx in (-1.2, 0.0, 1.2) for y in (-0.6, -1.2)], top=6.0)      # (the crane's jib may reach over it)


def finger_ok(f, x):
    """Open water under the finger (what hangs over its root, the crane's crate on its chain, is no matter)."""
    return all_are(f, "water", [(x + dx, y) for dx in (-1.6, 0.0, 1.6) for y in (1.0, 3.5, 6.0, 8.5, 11.0, 13.5, 16.0, 18.5, 21.0, FING_LEN + 0.5)], top=2.6)


def slip_ok(f, c):
    """Open water where a hull lies in the slip (out to STERN) and where it lines up before it (out to LANE)."""
    hw = SLIP_W * 0.5 - 0.3
    lie = [(c + dx, y) for dx in (-hw, -hw * 0.5, 0.0, hw * 0.5, hw) for y in (1.0, 3.5, 6.0, 8.5, 11.0, 13.5, 16.0, 18.5, 21.0, 23.5, 26.0, STERN)]
    lane = [(c + dx, y) for dx in (-6.0, 0.0, 6.0) for y in (31.0, 37.0, 43.0, 49.0, LANE)]
    return all_are(f, "water", lie + lane, top=6.0)     # (a ship's bow lies under the crane's jib)


def slip_mark(f, k, c, land, folder):
    """The slip's mark for the game (UVLFleet finds the slips by it): the middle of its head on the quay's edge, turned
    out to sea; SlipSide +1: its finger lies to the mark's right (the frame's -x), -1 to its left."""
    a = eas.spawn_actor_from_class(unreal.TargetPoint, f.world(c, 0.0, 0.0), unreal.Rotator(roll=0.0, pitch=0.0, yaw=f.yaw + 90.0))
    a.set_actor_label("HD_Slip%d" % k)
    a.set_folder_path(folder)
    a.tags = [unreal.Name(TAG), unreal.Name("HarbourSlip"), unreal.Name("Slip:%d" % k), unreal.Name("SlipW:%d" % int(round(SLIP_W * 100.0))),
              unreal.Name("SlipLen:%d" % int(round(FING_LEN * 100.0))), unreal.Name("SlipSide:%d" % (1 if land < c else -1))]
    SPAWNED.append(a)
    return a


def dress(dock, actors, folder):
    f = Frame(dock)
    here = [a for a in actors if abs(f.local(a.get_actor_location())[0]) < 60 and abs(f.local(a.get_actor_location())[1]) < 45]
    huts = [a for a in here if mesh_of(a) == "SM_Port_Warehouse"]
    cranes = [a for a in here if mesh_of(a) == "SM_Port_Crane"]
    hut = min(huts, key=lambda a: abs(f.local(a.get_actor_location())[0])) if huts else None
    side = 1.0
    if hut is not None and f.local(hut.get_actor_location())[0] < 0:
        side = -1.0
    crane_x = [f.local(a.get_actor_location()) for a in cranes]
    out = dict(piers=[], slips=[], walk=0, bollards=0, lanterns=0, goods=0, nets=0, boat=0, lamps=0)

    # ---- the slips and their finger piers (see the docstring): each layout tried, the best laid
    best = None
    for (fingers, slips) in layouts(side):
        ok = all(root_ok(f, x, crane_x) and finger_ok(f, x) for x in fingers)
        good = [(c, land) for (c, land) in slips if ok and slip_ok(f, c)][:3]
        if not ok or len(good) < 2:
            continue
        heads = sum(1 for (c, _) in good for dx in (-3.0, 0.0, 3.0) if probe(f, c + dx, -1.0)[0] == "quay")
        extent = max(abs(c) + SLIP_W * 0.5 for (c, _) in good)
        key = (len(good), heads, -extent)
        if best is None or key > best[0]:
            best = (key, fingers, good)
    if best is None:
        print("  %s: no room for the slips here: no finger piers" % dock.get_actor_label())
    else:
        _key, fingers, good = best
        for x in fingers:
            put("SM_Port_PierLong", f, x, 0.0, 0.0, 0.0, solid=True, folder=folder)
            out["piers"].append(x)
        for k, (c, land) in enumerate(good):
            slip_mark(f, k, c, land, folder)
            out["slips"].append(c)
    roots = sorted([0.0] + out["piers"])

    # ---- the plank walk along the quay's edge, from 3 m before the first pier to 3 m past the last
    if out["piers"]:
        x = roots[0] - 3.0
        while x < roots[-1] + 3.0 - 0.01:
            pts = [(x + dx, y) for dx in (0.3, 3.0, 5.7) for y in (-0.25, -1.0, -1.8)]
            if all_are(f, "quay", pts):
                put("SM_Port_Boardwalk", f, x + 3.0, -1.0, 0.0, 90.0, scale=(2.0 / 3.0, 1.0, 1.0), folder=folder)
                out["walk"] += 1
            x += 6.0
    # ---- bollards at each pier's root, lanterns half way between the piers
    if out["piers"]:
        for r in roots:
            for dx in (-2.5, 2.5):
                if free(f, r + dx, -0.55, 0.3):
                    put("SM_Port_Bollard", f, r + dx, -0.55, 0.0, 90.0 if dx > 0 else -90.0, folder=folder)
                    out["bollards"] += 1
        for a, b in zip(roots[:-1], roots[1:]):
            m = (a + b) * 0.5
            if free(f, m, -2.6, 0.35):
                put("SM_LanternPost", f, m, -2.6, 0.0, 0.0, folder=folder)
                out["lanterns"] += 1
        for e in (roots[0] - 5.0, roots[-1] + 5.0):
            if free(f, e, -2.6, 0.35):
                put("SM_LanternPost", f, e, -2.6, 0.0, 0.0, folder=folder)
                out["lanterns"] += 1

    # ---- the harbour house: goods at its corners and before its deck, the nets beside it, its lanterns' light
    if hut is not None:
        h = Frame(hut)
        h.o = unreal.Vector(h.o.x, h.o.y, f.o.z if abs(h.o.z - f.o.z) < 30.0 else h.o.z)
        out["goods"] += goods(h, [("SM_CrateStack", -6.6, 3.1, 20.0, 0.8), ("SM_Barrel", -6.5, 1.5, 0.0, 0.4), ("SM_Sacks", -3.4, 5.4, 10.0, 0.7),
                                  ("SM_Barrel", -4.7, 5.2, 30.0, 0.4), ("SM_CrateStack", 3.6, 5.5, -100.0, 0.8), ("SM_Crate", 5.0, 5.2, 12.0, 0.35),
                                  ("SM_Sacks", 6.7, 3.0, -80.0, 0.7), ("SM_Barrel", 6.5, 1.4, 0.0, 0.4), ("SM_Barrel", 7.3, 1.9, 50.0, 0.4)], folder, f, roots)
        for (nx, yaw) in ((-side * 8.6, 90.0), (side * 8.6, 90.0)):
            if out["nets"] == 0 and all_are(h, "quay", [(nx + dx, dy) for dx in (-0.8, 0.0, 0.8) for dy in (-2.4, -1.0, 0.5, 2.0, 2.4)]):
                put("SM_Port_Nets", h, nx, 0.0, 0.0, yaw if nx > 0 else -yaw, folder=folder)
                out["nets"] += 1
        for (lx, ly, lz, vol) in meta("SM_Port_Warehouse").get("lights", []):
            hl = Frame(hut)
            lamp(hl, lx, -ly, lz, vol, folder)
            out["lamps"] += 1
    # ---- the crane: what it has landed
    for c in cranes:
        cf = Frame(c)
        out["goods"] += goods(cf, [("SM_CrateStack", -2.7, 1.0, 35.0, 0.8), ("SM_Barrel", -2.5, -1.0, 0.0, 0.4), ("SM_Sacks", 0.2, -2.6, 15.0, 0.7),
                                   ("SM_Crate", 1.9, -2.3, -20.0, 0.35), ("SM_Barrel", -0.3, 2.5, 0.0, 0.4)], folder, f, roots)

    # ---- the rowing boat: alongside the T pier's walkway or outside the last finger, never in a slip
    edge = max([abs(p) for p in out["piers"]] + [0.0])
    spots = [(side * 3.9, 4.2, 88.0), (-side * 3.9, 4.2, 92.0), (edge + FING_HALF + 1.6, 4.6, 88.0), (-edge - FING_HALF - 1.6, 4.6, 92.0)]
    for (x, y, yaw) in spots:
        if any(abs(x - c) < SLIP_W * 0.5 + 1.2 for c in out["slips"]):
            continue
        if all_are(f, "water", [(x + dx, y + dy) for dx in (-0.9, 0.0, 0.9) for dy in (-2.2, 0.0, 2.2)]):
            put("SM_Port_Rowboat", f, x, y, -1.0, yaw, folder=folder)
            out["boat"] += 1
            break
    return out


def main():
    name = world.get_name()
    old = [a for a in eas.get_all_level_actors() if a.actor_has_tag(TAG)]
    for a in old:
        eas.destroy_actor(a)
    if CLEAR:
        print("%s: %d pieces of dressing taken away" % (name, len(old)))
    else:
        actors = [a for a in eas.get_all_level_actors() if isinstance(a, unreal.StaticMeshActor)]
        docks = [a for a in actors if mesh_of(a) == "SM_Dock"]
        if not docks:
            print("%s: no SM_Dock: nothing to dress" % name)
        for d in docks:
            root = str(d.get_folder_path()).split("/")[0] or "Harbour"
            o = dress(d, actors, root + "/HarbourDress")
            l = d.get_actor_location()
            print("%s: %s at (%.0f, %.0f) m: piers at x = %s, slips at x = %s, %d walk, %d bollards, %d lanterns, %d goods, %d nets, %d boat, %d house lamps" % (
                name, d.get_actor_label(), l.x / 100.0, l.y / 100.0, o["piers"], o["slips"], o["walk"], o["bollards"], o["lanterns"], o["goods"], o["nets"], o["boat"], o["lamps"]))
        print("%s: %d pieces laid (%d taken away first)" % (name, len(SPAWNED), len(old)))
    if SAVE and (SPAWNED or old):
        les.save_current_level()
        print("saved", name)


main()
