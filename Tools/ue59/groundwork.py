"""UE 5.9 groundwork checks for the new world (phase B of Docs/UE59/AUDIT.md), run inside the open 5.9 editor:

    python Tools/ue_py.py Tools/ue59/groundwork.py            (Tools/ue_py_bridge.py must be running in the editor)

What it makes (all under /Game/UE59, in the ue59 worktree only: nothing of the old worlds is touched):
  L_EngineTest                a scratch level from the engine's default template (sky, sun, fog, clouds)
  SM_NaniteTest               a copy of Realm v3's ground tile 5_5 with Nanite on (the original stays as it is),
                              placed beside the original for a side-by-side look at the RTS camera
  Terrain/SM_BlockChunk_<i>_<j>  block terrain generated from a heightfield with Geometry Script (Dynamic Mesh): one
                              mesh a chunk of 32 x 32 blocks of 50 cm, top faces and only the side faces that show
                              (hidden faces removed), the voxel materials by face, collision = the visible faces
                              (complex as simple), baked to static meshes; actors tagged Ground like the maps' tiles
  PCG_BlockForest             a PCG graph: the chunks' grass tops sampled (Mesh Sampler, material = grass), clustered
                              by noise, pruned, then trees (trunk + crown), rocks and flowers spawned as instances
The heightfield is a stand-in (a ridge, a winding valley, terraces), not the new world's: phase B authors that.
"""
import math

import unreal

ROOT = "/Game/UE59"
LEVEL = ROOT + "/L_EngineTest"
S = 50.0                      # one block, cm (the game's grid and every ground tile: 50 cm)
CHUNK = 32                    # blocks a side of one mesh
N = 96                        # blocks a side of the test terrain (3 x 3 chunks, 48 m)
ORIGIN = unreal.Vector(-2400.0, 6000.0, 0.0)    # where the terrain's corner sits in the test level
MATS = ["/Game/Voxel/Materials/MI_Vox_grass", "/Game/Voxel/Materials/MI_Vox_grass_side",
        "/Game/Voxel/Materials/MI_Vox_dirt", "/Game/Voxel/Materials/MI_Vox_stone"]
GRASS, GRASS_SIDE, DIRT, STONE = range(4)

eal = unreal.EditorAssetLibrary
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


# ------------------------------------------------------------------ the level
def make_level():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if eal.does_asset_exist(LEVEL):
        les.load_level(LEVEL)
    else:
        les.new_level_from_template(LEVEL, "/Engine/Maps/Templates/Template_Default")
    for a in actors.get_all_level_actors():
        # the template's floor goes; everything this script placed before goes too (it is placed again below)
        if (isinstance(a, unreal.StaticMeshActor) and "Floor" in a.get_actor_label()) or a.actor_has_tag("UE59Test"):
            actors.destroy_actor(a)


def tag(a, *names):
    a.tags = list(a.tags) + [unreal.Name(n) for n in names] + [unreal.Name("UE59Test")]


# ------------------------------------------------------------------ Nanite on a voxel tile
def nanite_test():
    src = "/Game/Voxel/Meshes/SM_RealmV3Ground_5_5"
    dst = ROOT + "/SM_NaniteTest"
    if not eal.does_asset_exist(dst):
        eal.duplicate_asset(src, dst)
    mesh = unreal.load_asset(dst)
    sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    ns = sms.get_nanite_settings(mesh)
    ns.enabled = True
    ns.keep_percent_triangles = 1.0          # every source triangle kept: the blocks' edges must stay where they are
    ns.fallback_percent_triangles = 1.0      # the non-Nanite fallback is the full mesh too (it is what a Mac with r.Nanite=0 draws)
    sms.set_nanite_settings(mesh, ns, apply_changes=True)
    eal.save_asset(dst, only_if_is_dirty=False)
    orig = unreal.load_asset(src)
    # (the tiles' vertices are in the map's own coordinates: 5_5 spans x -9600..-6400, y 6400..9600)
    a = actors.spawn_actor_from_object(orig, unreal.Vector(6000.0 - 1700.0, -8000.0 - 4000.0, 0.0))
    a.set_actor_label("NaniteTest_Original")
    tag(a)
    b = actors.spawn_actor_from_object(mesh, unreal.Vector(6000.0 + 1700.0, -8000.0 - 4000.0, 0.0))
    b.set_actor_label("NaniteTest_Nanite")
    tag(b)
    print("nanite: %s %d triangles, nanite %s; original %d triangles, %d LODs" % (
        dst, mesh.get_num_triangles(0), sms.get_nanite_settings(mesh).enabled, orig.get_num_triangles(0), orig.get_num_lods()))


# ------------------------------------------------------------------ the heightfield (a stand-in)
def _hash(ix, iy, seed):
    n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFFFF) / float(0xFFFFFF)


def _noise(x, y, seed):
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    sx, sy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a, b = _hash(ix, iy, seed), _hash(ix + 1, iy, seed)
    c, d = _hash(ix, iy + 1, seed), _hash(ix + 1, iy + 1, seed)
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy


def heightfield():
    """Heights in blocks, H[y][x]: the ground rises to a terraced ridge in the north, a valley winds across the south."""
    H = []
    for y in range(N):
        row = []
        for x in range(N):
            n = 0.55 * _noise(x / 34.0, y / 34.0, 1) + 0.3 * _noise(x / 13.0, y / 13.0, 2) + 0.15 * _noise(x / 5.0, y / 5.0, 3)
            rise = max(0.0, (y - 30.0) / (N - 30.0))
            valley = math.exp(-(((y - (24.0 + 7.0 * math.sin(x / 13.0))) / 6.0) ** 2))
            h = 4.0 + 30.0 * rise ** 1.4 * (0.55 + 0.8 * n) + 3.0 * n - 4.0 * valley
            step = 3.0                                      # terraces: flats of about three blocks' rise
            t = h / step
            h = (math.floor(t) + min(1.0, max(0.0, (t - math.floor(t) - 0.55) / 0.45))) * step
            row.append(max(1, int(round(h))))
        H.append(row)
    return H


# ------------------------------------------------------------------ the block mesh of one chunk
class _Buf:
    def __init__(self):
        self.v, self.n, self.uv, self.t = [], [], [], []

    def quad(self, p0, p1, p2, p3, normal, uvs):
        """p0..p3 around the face; front side towards `normal`."""
        k = len(self.v)
        self.v += [p0, p1, p2, p3]
        self.n += [normal] * 4
        self.uv += uvs
        # UE's Dynamic Mesh: the front of (a, b, c) faces along (b - a) x (c - a) in its left-handed frame
        e1 = [p1[i] - p0[i] for i in range(3)]
        e2 = [p2[i] - p0[i] for i in range(3)]
        cr = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        if cr[0] * normal[0] + cr[1] * normal[1] + cr[2] * normal[2] > 0:
            self.t += [(k, k + 2, k + 1), (k, k + 3, k + 2)]
        else:
            self.t += [(k, k + 1, k + 2), (k, k + 2, k + 3)]


def chunk_mesh(H, cx, cy):
    bufs = [_Buf() for _ in MATS]
    x0, y0 = cx * CHUNK, cy * CHUNK

    def h_at(x, y):
        return H[y][x] if 0 <= x < N and 0 <= y < N else 0

    for y in range(y0, y0 + CHUNK):
        for x in range(x0, x0 + CHUNK):
            h = H[y][x]
            z = h * S
            X0, X1, Y0, Y1 = x * S, (x + 1) * S, y * S, (y + 1) * S
            bufs[GRASS].quad((X0, Y0, z), (X1, Y0, z), (X1, Y1, z), (X0, Y1, z), (0, 0, 1),
                             [(0, 0), (1, 0), (1, 1), (0, 1)])
            # the four sides, where the neighbour is lower (hidden faces are never made)
            for dx, dy, a, b, nrm in ((1, 0, (X1, Y0), (X1, Y1), (1, 0, 0)), (-1, 0, (X0, Y1), (X0, Y0), (-1, 0, 0)),
                                      (0, 1, (X1, Y1), (X0, Y1), (0, 1, 0)), (0, -1, (X0, Y0), (X1, Y0), (0, -1, 0))):
                hn = h_at(x + dx, y + dy)
                if hn >= h:
                    continue
                # the top block of a drop shows the grass's side; below it dirt, or stone where the drop is a cliff
                zt, zm, zb = z, z - S, hn * S
                bufs[GRASS_SIDE].quad((a[0], a[1], zt), (b[0], b[1], zt), (b[0], b[1], zm), (a[0], a[1], zm), nrm,
                                      [(0, 0), (1, 0), (1, 1), (0, 1)])
                if zm > zb:
                    k = (zm - zb) / S
                    bufs[STONE if h - hn > 3 else DIRT].quad((a[0], a[1], zm), (b[0], b[1], zm), (b[0], b[1], zb), (a[0], a[1], zb), nrm,
                                                            [(0, 0), (1, 0), (1, k), (0, k)])
    dm = unreal.DynamicMesh()
    tris = 0
    for mat, b in enumerate(bufs):
        if not b.t:
            continue
        sb = unreal.GeometryScriptSimpleMeshBuffers()
        sb.vertices = [unreal.Vector(*p) for p in b.v]
        sb.normals = [unreal.Vector(*p) for p in b.n]
        sb.uv0 = [unreal.Vector2D(*p) for p in b.uv]
        sb.triangles = [unreal.IntVector(*t) for t in b.t]
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, sb, material_id=mat)
        tris += len(b.t)
    return dm, tris


def bake_terrain(nanite=False):
    H = heightfield()
    mats = [unreal.load_asset(m) for m in MATS]
    total = 0
    for cy in range(N // CHUNK):
        for cx in range(N // CHUNK):
            dm, tris = chunk_mesh(H, cx, cy)
            total += tris
            path = "%s/Terrain/SM_BlockChunk_%d_%d" % (ROOT, cx, cy)
            if eal.does_asset_exist(path):
                eal.delete_asset(path)
            opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
            opt.enable_recompute_normals = False
            opt.enable_recompute_tangents = True
            opt.enable_nanite = nanite
            if nanite:      # (5.9: the options' own Nanite settings are what the new mesh gets; see build_valley.py's bake)
                ns = opt.get_editor_property("nanite_settings")
                ns.enabled = True
                ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
                ns.fallback_percent_triangles = 1.0
                opt.set_editor_property("nanite_settings", ns)
            opt.enable_collision = True
            opt.collision_mode = unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE     # collision = the faces you see
            mesh, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
            if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
                raise RuntimeError("could not bake " + path)
            mesh.set_editor_property("static_materials", [unreal.StaticMaterial(material_interface=m, material_slot_name=unreal.Name(m.get_name())) for m in mats])
            eal.save_asset(path, only_if_is_dirty=False)
            a = actors.spawn_actor_from_object(mesh, ORIGIN)
            a.set_actor_label("BlockChunk_%d_%d" % (cx, cy))
            tag(a, "Ground", "UE59Terrain")
            print("chunk %d %d: %d triangles" % (cx, cy, tris))
    hs = [h for row in H for h in row]
    print("terrain: %d x %d blocks of %.0f cm in %d chunks, heights %d..%d blocks, %d triangles (a naive cube a block would be %d)" % (
        N, N, S, (N // CHUNK) ** 2, min(hs), max(hs), total, sum(hs) * 12))
    return H


def check_collision(H):
    """Line traces down onto the baked terrain: the hit must be the block's top."""
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    bad = 0
    pts = [(5, 5), (20, 40), (48, 48), (70, 80), (90, 12), (33, 66)]
    for x, y in pts:
        at = ORIGIN + unreal.Vector((x + 0.5) * S, (y + 0.5) * S, 0.0)
        hit = unreal.SystemLibrary.line_trace_single(world, at + unreal.Vector(0, 0, 10000), at - unreal.Vector(0, 0, 1000),
                                                     unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
        z = hit.to_tuple()[4].z if hit else None
        want = H[y][x] * S
        ok = z is not None and abs(z - want) < 1.0
        bad += 0 if ok else 1
        print("trace at block %d %d: hit z %s, top %.0f %s" % (x, y, "%.1f" % z if z is not None else "none", want, "ok" if ok else "WRONG"))
    print("collision: %d of %d traces on the block tops" % (len(pts) - bad, len(pts)))


# ------------------------------------------------------------------ PCG: trees, rocks and flowers on the grass tops
def _entry(mesh, weight=1):
    e = unreal.PCGMeshSelectorWeightedEntry()
    e.import_text('(Descriptor=(StaticMesh="%s.%s"),Weight=%d)' % (mesh, mesh.split("/")[-1], weight))
    return e


def _selector(name):
    sel = unreal.PCGAttributePropertyInputSelector()
    sel.import_text('(Selection=Attribute,AttributeName="%s")' % name)
    return sel


def pcg_forest():
    """The graph: every chunk's mesh sampled (a point a triangle, with its material slot), moved to where the chunks
    stand, only the grass tops kept; a 2D Perlin noise in the density makes the clusters. The densest become trees
    (Tree2_B: trunk and crown, both spawned on the same points), the middle band scattered rocks, the thinnest
    flowers. Strategic clearings and the rules for slope, water, paths and building sites are phase B's."""
    path = ROOT + "/PCG_BlockForest"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    graph = unreal.AssetToolsHelpers.get_asset_tools().create_asset("PCG_BlockForest", ROOT, unreal.PCGGraph, unreal.PCGGraphFactory())

    def node(cls, **props):
        n, settings = graph.add_node_of_type(cls)
        for k, v in props.items():
            settings.set_editor_property(k, v)
        return n

    merge = node(unreal.PCGMergeSettings)
    for cy in range(N // CHUNK):
        for cx in range(N // CHUNK):
            name = "SM_BlockChunk_%d_%d" % (cx, cy)
            n = node(unreal.PCGMeshSamplerSettings, output_material_info=True, synchronous_load=True)
            n.get_settings().set_editor_property("static_mesh", unreal.load_asset("%s/Terrain/%s" % (ROOT, name)))
            graph.add_edge(n, "Out", merge, "In")
    # (absolute: in the level's axes; a sampled point is turned to its triangle, and a relative offset turns with it)
    move = node(unreal.PCGTransformPointsSettings, offset_min=ORIGIN, offset_max=ORIGIN, absolute_offset=True)
    grass = node(unreal.PCGAttributeFilteringSettings, operator=unreal.PCGAttributeFilterOperator.EQUAL, use_constant_threshold=True,
                 target_attribute=_selector("MaterialId"))
    gs = grass.get_settings()
    t = gs.get_editor_property("attribute_types")
    t.import_text("(Type=Integer32,Int32Value=%d)" % GRASS)
    gs.set_editor_property("attribute_types", t)
    noise = node(unreal.PCGSpatialNoiseSettings, mode=unreal.PCGSpatialNoiseMode.PERLIN2D, iterations=3)
    nt = noise.get_settings().get_editor_property("transform")
    nt.scale3d = unreal.Vector(1200.0, 1200.0, 1200.0)      # clusters of about a dozen metres
    noise.get_settings().set_editor_property("transform", nt)
    graph.add_edge(merge, "Out", move, "In")
    graph.add_edge(move, "Out", grass, "In")
    graph.add_edge(grass, "InsideFilter", noise, "In")

    def band(lo, hi, extent, every):
        f = node(unreal.PCGDensityFilterSettings, lower_bound=lo, upper_bound=hi)
        graph.add_edge(noise, "Out", f, "In")
        # one in `every` of them (a random density, then a narrow band of it)
        r = node(unreal.PCGDensityNoiseSettings, noise_min=0.0, noise_max=1.0)
        graph.add_edge(f, "Out", r, "In")
        k = node(unreal.PCGDensityFilterSettings, lower_bound=1.0 - 1.0 / every, upper_bound=1.0)
        graph.add_edge(r, "Out", k, "In")
        b = node(unreal.PCGBoundsModifierSettings, mode=unreal.PCGBoundsModifierMode.SET,
                 bounds_min=unreal.Vector(-extent, -extent, 0.0), bounds_max=unreal.Vector(extent, extent, 100.0))
        graph.add_edge(k, "Out", b, "In")
        p = node(unreal.PCGSelfPruningSettings)
        graph.add_edge(b, "Out", p, "In")
        return p

    def spawn(src, meshes):
        sp = node(unreal.PCGStaticMeshSpawnerSettings)
        sel = sp.get_settings().get_editor_property("mesh_selector_parameters")
        sel.set_editor_property("mesh_entries", [_entry(m) for m in meshes])
        sp.get_settings().set_editor_property("apply_mesh_bounds_to_points", False)
        graph.add_edge(src, "Out", sp, "In")
        return sp

    trees = band(0.6, 1.0, 600.0, 2)          # (the game's Tree2 crowns are 13 m across)
    spawn(trees, ["/Game/Voxel/Meshes/SM_Tree2_B_Trunk"])
    spawn(trees, ["/Game/Voxel/Meshes/SM_Tree2_B_Leaves"])
    rocks = band(0.4, 0.6, 250.0, 25)
    spawn(rocks, ["/Game/Voxel/Meshes/SM_Rock_%s" % k for k in "ABCDE"])
    flowers = band(0.0, 0.4, 60.0, 12)
    spawn(flowers, ["/Game/Voxel/Meshes/SM_Flowers_%s" % k for k in "ABCD"] + ["/Game/Voxel/Meshes/SM_GrassTuft_%s" % k for k in "ABC"])
    eal.save_asset(path, only_if_is_dirty=False)

    vol = actors.spawn_actor_from_class(unreal.PCGVolume, ORIGIN + unreal.Vector(N * S / 2, N * S / 2, 1000.0))
    vol.set_actor_label("PCG_BlockForest")
    vol.set_actor_scale3d(unreal.Vector(N * S / 200.0 + 1, N * S / 200.0 + 1, 20.0))
    tag(vol)
    comp = vol.get_component_by_class(unreal.PCGComponent)
    comp.set_graph(graph)
    # (5.9's PCG editor subsystem, the same call its MCP toolset makes: it runs over the next editor ticks, so the
    # result is kept on the unreal module and the instances are counted by a later call: count_pcg_instances)
    pcg = unreal.get_editor_subsystem(unreal.PCGEditorSubsystem)
    unreal.ue59_pcg_result = pcg.execute_graph_instance(comp)
    print("pcg: graph %s, %d nodes, generating on %s" % (path, len(graph.nodes), vol.get_actor_label()))
    return vol


def count_pcg_instances():
    n = {}
    for a in actors.get_all_level_actors():
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            m = c.static_mesh.get_name() if c.static_mesh else "?"
            n[m] = n.get(m, 0) + c.get_instance_count()
    print("pcg instances: " + ", ".join("%s %d" % kv for kv in sorted(n.items())))
    return n


if __name__ == "__main__":
    make_level()
    nanite_test()
    H = bake_terrain()
    check_collision(H)
    pcg_forest()
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
