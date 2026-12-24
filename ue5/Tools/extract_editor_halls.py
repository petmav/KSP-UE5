"""Extracts the insides of the Vehicle Assembly Building and the Spaceplane Hangar (WP-UE-47) from the user's own game copy.

    python -I ue5/Tools/extract_editor_halls.py --game "<vanilla game>" --lib <repo>/harness/lib --out <repo>/ue5/GameAssets/editor_halls \\
        [--summary ue5/Tools/editor_halls_summary.json]

The output stays on this PC (ue5/GameAssets is gitignored). `--out` must be empty or absent; nothing outside it is written.
Sources: the scenes EditorDriver loads (decompiled/KSP-Decompiled/Assembly-CSharp/EditorDriver.cs:96-105, "VABscenery" / "SPHscenery",
added to the flight of objects) and, for each, the interior scenes UpgradeableInteriorScene names, one per building level
(Upgradeables/UpgradeableInteriorScene.cs). Scenes are found by name in BuildSettings; every output records asset file and pathID.

Written:
  halls.json                per facility: scenery scene and the three level scenes
  scenes/<scene>.json       object tree (Unity frame, metres), renderers, lights, lightmaps, ambient, EditorBounds
  textures/ meshes/ materials/   in the formats of extract_game_assets.py
  manifest.json             sha256 and origin of every file, the source asset files, everything missing

Not taken over: the crew (the VABCrew / SPHCrew subtrees: skinned, animated kerbals), particle systems, animators (the objects stand
in their authored pose). A static batched renderer gets a mesh of its own cut from the scene's combined mesh; its vertices are in scene
coordinates and its lightmap coordinates already carry the tiling, so the object says "world": true and lightmapST is the identity.
"""
import argparse
import json
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import extract_game_assets as E          # noqa: E402
import ksc_scenery as KSC                # noqa: E402
import ksp_mesh as M                     # noqa: E402
from ksp_unity import Game, sha256_bytes, sha256_file   # noqa: E402

SCENES = {"VAB": "VABscenery", "SPH": "SPHscenery"}
CREW_ROOTS = ("VABCrew", "SPHCrew")
NO_LIGHTMAP = 65534                      # m_LightmapIndex from here on: not lightmapped
LIGHT_BAKED = 2                          # Light.m_Lightmapping: 4 realtime, 1 mixed, 2 baked (only in the lightmaps)


def col(c):
    return [c["r"], c["g"], c["b"], c["a"]]


def vec(v):
    return [v["x"], v["y"], v["z"]]


class Halls:
    def __init__(self, game, out):
        self.g = game
        self.ex = E.Exporter(game, out)
        self.combined = {}               # mesh key -> (blob, desc)
        self.counts = {}
        self.empty = []                  # renderers whose mesh pointer is null in the game

    def scene_files(self):
        """Scene name -> serialized file, from BuildSettings."""
        scenes = self.g.tt(self.g.first("BuildSettings"))["scenes"]
        return {os.path.splitext(os.path.basename(s))[0]: "level%d" % i for i, s in enumerate(scenes)}

    def roots(self, file):
        g = self.g
        out = []
        for key in sorted(g.objs):
            if key[0] == file and g.objs[key].type.name == "Transform" and g.tt(key)["m_Father"]["m_PathID"] == 0:
                out.append(g.ptr(file, g.tt(key)["m_GameObject"]))
        return out

    # ---- meshes of static batches --------------------------------------------------------------------------------------------
    def batch_mesh(self, mesh_key, first, count):
        """Submeshes [first, first + count) of a combined mesh as a mesh of their own (same layout as ksp_mesh.py)."""
        if mesh_key not in self.combined:
            self.combined[mesh_key] = M.export_mesh(self.g.objs[mesh_key])
        blob, desc = self.combined[mesh_key]
        ni = desc["indexCount"]
        indices = struct.unpack_from("<%dI" % ni, blob, desc["indexOffset"])
        used, order, subs, out_indices = {}, [], [], []
        for sm in desc["submeshes"][first:first + count]:
            start = len(out_indices)
            for i in indices[sm["firstIndex"]:sm["firstIndex"] + sm["indexCount"]]:
                v = i + sm["baseVertex"]
                if v not in used:
                    used[v] = len(order)
                    order.append(v)
                out_indices.append(used[v])
            subs.append({"firstIndex": start, "indexCount": sm["indexCount"], "topology": sm["topology"], "baseVertex": 0,
                         "firstVertex": 0, "vertexCount": 0})
        out = bytearray()
        arrays = {}
        for name, a in desc["arrays"].items():
            stride = a["components"] * 4
            arrays[name] = dict(a, offset=len(out))
            for v in order:
                out += blob[a["offset"] + v * stride:a["offset"] + (v + 1) * stride]
        offset = len(out)
        out += struct.pack("<%dI" % len(out_indices), *out_indices)
        name = "batch_%d_%d_%s" % (first, count, desc["name"])
        new = dict(desc, name=name, vertexCount=len(order), indexCount=len(out_indices), indexOffset=offset, arrays=arrays, submeshes=subs)
        base = "meshes/%s_%d_%s" % (E.stem(mesh_key[0]), mesh_key[1], E.safe("batch_%d_%d" % (first, count)))
        new["binary"] = os.path.basename(base) + ".kmesh"
        new["binarySha256"] = sha256_bytes(bytes(out))
        meta = {"vertexCount": len(order), "indexCount": len(out_indices), "channels": sorted(arrays)}
        self.ex.emit(base + ".kmesh", bytes(out), "mesh-binary", "editor_halls", mesh_key, meta)
        return self.ex.emit_json(base + ".json", new, "editor_halls", mesh_key, kind="mesh-description")

    # ---- compressed meshes (ksp_mesh.py refuses them; UnityPy's handler unpacks them) ------------------------------------------
    def plain_mesh(self, mesh_key):
        mesh = self.g.objs[mesh_key].read()
        if mesh.m_MeshCompression == 0:
            return self.ex.mesh(mesh_key, "editor_halls")
        h = M.MeshHandler(mesh)
        h.process()
        count = len(h.m_Vertices)
        out, arrays = bytearray(), {}
        for name, rows, n in (("position", h.m_Vertices, 3), ("normal", h.m_Normals, 3), ("tangent", h.m_Tangents, 4),
                              ("uv0", h.m_UV0, 2), ("uv1", h.m_UV1, 2)):
            if not rows or len(rows) != count:
                continue
            arrays[name] = {"offset": len(out), "components": n, "sourceComponents": len(rows[0]), "sourceFormat": "compressed"}
            for r in rows:
                row = list(r)[:n]
                out += struct.pack("<%df" % n, *(row + [1.0] * (n - len(row))))
        offset, subs, indices = len(out), [], []
        for triangles in h.get_triangles():
            flat = [i for t in triangles for i in t]
            subs.append({"firstIndex": len(indices), "indexCount": len(flat), "topology": 0, "baseVertex": 0, "firstVertex": 0,
                         "vertexCount": count})
            indices += flat
        out += struct.pack("<%dI" % len(indices), *indices)
        base = "meshes/%s_%d_%s" % (E.stem(mesh_key[0]), mesh_key[1], E.safe(mesh.m_Name))
        desc = {"schema": "ksp-ue5-mesh/1", "name": mesh.m_Name, "vertexCount": count, "indexCount": len(indices), "indexOffset": offset,
                "arrays": arrays, "submeshes": subs, "binary": os.path.basename(base) + ".kmesh", "binarySha256": sha256_bytes(bytes(out))}
        self.ex.emit(base + ".kmesh", bytes(out), "mesh-binary", "editor_halls", mesh_key,
                     {"vertexCount": count, "indexCount": len(indices), "channels": sorted(arrays)})
        return self.ex.emit_json(base + ".json", desc, "editor_halls", mesh_key, kind="mesh-description")

    # ---- one scene ------------------------------------------------------------------------------------------------------------
    def renderer(self, node, r, path):
        g, ex = self.g, self.ex
        key = (r["file"], r["pathID"])
        t = g.tt(key)
        mk = r["mesh"]
        if mk is None or mk not in g.objs:
            # the game's own data: such a renderer draws nothing there either
            self.empty.append(path[-80:])
            return None
        materials = []
        for m in r["materials"]:
            if m is None or m not in g.objs:
                ex.miss("material of %s" % path[-60:], None, "material PPtr is null")
                materials.append(None)
            else:
                materials.append(ex.material(m, "editor_halls"))
        batch = t.get("m_StaticBatchInfo") or {}
        world = bool(batch.get("subMeshCount"))
        if world:
            mesh = self.batch_mesh(mk, int(batch["firstSubMesh"]), int(batch["subMeshCount"]))
        else:
            mesh = self.plain_mesh(mk)
        out = {"mesh": mesh, "meshOrigin": {"file": mk[0], "pathID": mk[1]}, "rendererOrigin": {"file": key[0], "pathID": key[1]},
               "materials": materials, "castShadows": r["castShadows"], "receiveShadows": r["receiveShadows"], "world": world,
               "skinned": r["component"] == "SkinnedMeshRenderer", "lightmap": -1, "lightmapST": [1.0, 1.0, 0.0, 0.0]}
        index = int(t.get("m_LightmapIndex", 65535))
        if index < NO_LIGHTMAP:
            out["lightmap"] = index
            if not world:
                s = t["m_LightmapTilingOffset"]
                out["lightmapST"] = [s["x"], s["y"], s["z"], s["w"]]
        return out

    def light(self, key):
        t = self.g.tt(key)
        return {"type": int(t["m_Type"]), "enabled": bool(t["m_Enabled"]), "color": col(t["m_Color"]), "intensity": t["m_Intensity"],
                "range": t["m_Range"], "spotAngle": t["m_SpotAngle"], "innerSpotAngle": t.get("m_InnerSpotAngle", 0.0),
                "lightmapping": int(t["m_Lightmapping"]), "cullingMask": int(t["m_CullingMask"]["m_Bits"]) & 0xFFFFFFFF,
                "shadows": int(t["m_Shadows"]["m_Type"]), "origin": {"file": key[0], "pathID": key[1]}}

    def scene(self, name, file):
        g, ex = self.g, self.ex
        sc = KSC.Scenery(g)
        keymap, roots = {}, []
        for go in self.roots(file):
            local, mbs = {}, []
            root = sc.build(go, local, mbs)
            sc.replay(root, local, mbs, 0)
            keymap.update(local)
            roots.append(root)
        nodes = []
        counts = {"objects": 0, "renderers": 0, "skinnedDropped": 0, "runtimeLights": 0, "bakedOnlyLights": 0, "inactive": 0}

        def crew_renderers(n):
            return sum(1 for r in n.renderers if r["component"] == "SkinnedMeshRenderer") + sum(crew_renderers(c) for c in n.children)

        def visit(n, parent, path, active):
            if n.name in CREW_ROOTS:
                counts["skinnedDropped"] += crew_renderers(n)
                return
            n.index = len(nodes)
            active = active and n.active
            doc = {"name": n.name, "parent": parent, "active": n.active, "layer": n.layer, "position": n.pos, "rotation": n.rot,
                   "scale": n.scl, "levelGroup": n.level_group, "level": n.level, "renderers": [], "lights": []}
            nodes.append(doc)
            if not active:
                counts["inactive"] += 1
            # an inactive or disabled renderer is never drawn: nothing of it is extracted
            if active:
                for r in n.renderers:
                    if r["enabled"]:
                        item = self.renderer(n, r, path)
                        if item:
                            doc["renderers"].append(item)
                            counts["renderers"] += 1
                for type_name, k in g.components(n.src):
                    if type_name == "Light":
                        light = self.light(k)
                        if not light["enabled"]:
                            continue
                        if light["lightmapping"] == LIGHT_BAKED:
                            counts["bakedOnlyLights"] += 1
                        else:
                            doc["lights"].append(light)
                            counts["runtimeLights"] += 1
            for c in n.children:
                visit(c, n.index, path + "/" + c.name, active)

        for root in roots:
            visit(root, -1, root.name, True)
        counts["objects"] = len(nodes)

        doc = {"schema": "ksp-ue5-editor-scene/1", "scene": name, "file": file, "objects": nodes, "lightmaps": [], "warnings": sc.warnings}
        for key in sorted(k for k in g.objs if k[0] == file):
            type_name = g.objs[key].type.name
            if type_name == "LightmapSettings":
                t = g.tt(key)
                for i, lm in enumerate(t["m_Lightmaps"]):
                    tk = g.ptr(file, lm["m_Lightmap"])
                    rel = ex.texture(tk, "editor_halls") if tk else None
                    if rel is None:
                        ex.miss("lightmap %d of %s" % (i, name), tk, "no texture")
                    doc["lightmaps"].append(rel)
            elif type_name == "MonoBehaviour":
                cls = g.mb_class(key)
                if cls == "EditorBounds":
                    f = g.mb_fields(key, cls)
                    center = keymap.get(g.ptr(file, f["sceneryCenter"]))
                    box = lambda b: {"center": vec(b["m_Center"]), "extent": vec(b["m_Extent"])}     # noqa: E731
                    doc["editorBounds"] = {
                        "constructionBounds": box(f["constructionBounds"]), "cameraOffsetBounds": box(f["cameraOffsetBounds"]),
                        "cameraStartDistance": f["cameraStartDistance"], "cameraMaxDistance": f["cameraMaxDistance"],
                        "cameraMinDistance": f["cameraMinDistance"], "rootPartSpawnPoint": vec(f["rootPartSpawnPoint"]),
                        "sceneryCenter": center.index if center else -1, "origin": {"file": file, "pathID": key[1]}}
                elif cls == "Upgradeables.UpgradeableInteriorScene":
                    doc["interiorScenes"] = list(g.mb_fields(key, cls)["scenes"])
        for n in doc["objects"]:
            n["active"] = bool(n["active"])
        rel = ex.emit_json("scenes/%s.json" % name, doc, "editor_halls", roots[0].src)
        self.counts[name] = counts
        return doc, rel


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="game copy root")
    ap.add_argument("--out", required=True, help="output directory (ue5/GameAssets/editor_halls); must be empty or absent")
    ap.add_argument("--lib", help="harness/lib")
    ap.add_argument("--summary", help="write the small summary JSON here")
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    if os.path.isdir(out) and os.listdir(out):
        raise SystemExit("output directory %s is not empty" % out)
    t0 = time.time()
    g = Game(args.game, args.lib)
    print("loaded %d objects in %.1f s" % (len(g.objs), time.time() - t0))
    h = Halls(g, out)
    files = h.scene_files()
    halls = {}
    for facility, scenery in SCENES.items():
        doc, rel = h.scene(scenery, files[scenery])
        levels = []
        for name in doc["interiorScenes"]:
            _, level_rel = h.scene(name, files[name])
            levels.append({"scene": name, "file": level_rel})
        halls[facility] = {"scenery": {"scene": scenery, "file": rel}, "levels": levels}
    ex = h.ex
    # the two editor cameras of the editor scene, with the values it serializes (VABCamera.cs:10-56, SPHCamera.cs:10-64)
    cameras = {}
    for key in sorted(g.objs):
        if g.objs[key].type.name == "MonoBehaviour" and g.mb_class(key) in ("VABCamera", "SPHCamera"):
            cls = g.mb_class(key)
            fields = {k: v for k, v in g.mb_fields(key, cls).items() if isinstance(v, (int, float)) and not k.startswith("m_")}
            cameras[cls[:3]] = dict(fields, origin={"file": key[0], "pathID": key[1]})
    # RenderSettings of the editor scene itself: Unity keeps the active scene's ambient and fog when scenes are loaded additively
    settings = None
    if cameras:
        editor_file = next(iter(cameras.values()))["origin"]["file"]
        for key in sorted(g.objs):
            if key[0] == editor_file and g.objs[key].type.name == "RenderSettings":
                t = g.tt(key)
                settings = {"ambient": {"mode": int(t["m_AmbientMode"]), "intensity": t["m_AmbientIntensity"],
                                        "sky": col(t["m_AmbientSkyColor"]), "equator": col(t["m_AmbientEquatorColor"]),
                                        "ground": col(t["m_AmbientGroundColor"])},
                            "fog": {"on": bool(t["m_Fog"]), "mode": int(t["m_FogMode"]), "color": col(t["m_FogColor"]),
                                    "density": t["m_FogDensity"], "start": t["m_LinearFogStart"], "end": t["m_LinearFogEnd"]},
                            "origin": {"file": key[0], "pathID": key[1]}}
    if settings is not None:
        # the sky outside the hall's gate: sceneryCam of the editor scene clears with the skybox (Camera.m_ClearFlags 1), which is
        # RenderSettings.m_SkyboxMaterial of that scene
        k = (settings["origin"]["file"], settings["origin"]["pathID"])
        sky = g.ptr(k[0], g.tt(k)["m_SkyboxMaterial"])
        if sky:
            settings["skybox"] = ex.material(sky, "editor_halls")
        else:
            ex.miss("skybox material of the editor scene", k, "none")
    if settings is None:
        ex.miss("RenderSettings of the editor scene", None, "not found")
    if set(cameras) != set(SCENES):
        ex.miss("editor cameras", None, "found %s" % sorted(cameras))
    ex.emit_json("halls.json", {"schema": "ksp-ue5-editor-halls/1", "halls": halls, "cameras": cameras, "renderSettings": settings}, "editor_halls", g.first("BuildSettings"))

    sources = {}
    for f in sorted(ex.used_sources):
        p = os.path.join(g.data_dir, f)
        if os.path.isfile(p):
            sources[f] = sha256_file(p)
    entries = [ex.entries[k] for k in sorted(ex.entries)]
    manifest = {"schema": "ksp-ue5-editor-halls-manifest/1", "tool": "ue5/Tools/extract_editor_halls.py", "unityVersion": "2019.4.18f1",
                "gameRoot": g.game_root.replace("\\", "/"), "sourceFiles": sources, "files": entries,
                "renderersWithoutMesh": sorted(set(h.empty)), "missing": sorted(ex.missing, key=lambda m: (m["what"], json.dumps(m["origin"]))), "warnings": sorted(set(ex.warnings))}
    mdata = (json.dumps(manifest, indent=1, sort_keys=True) + "\n").encode("utf-8")
    with open(os.path.join(out, "manifest.json"), "wb") as f:
        f.write(mdata)
    total = sum(e["bytes"] for e in entries)
    kinds = {}
    for e in entries:
        kinds[e["kind"]] = kinds.get(e["kind"], 0) + 1
    print("files %d, %.1f MB, missing %d, %.1f s" % (len(entries), total / 1e6, len(ex.missing), time.time() - t0))
    for name, c in h.counts.items():
        print("  %-11s %s" % (name, c))
    for m in manifest["missing"]:
        print("MISSING", m["what"], m["origin"], m["reason"])
    if args.summary:
        s = {"schema": "ksp-ue5-editor-halls-summary/1", "tool": "ue5/Tools/extract_editor_halls.py",
             "gameRoot": g.game_root.replace("\\", "/"), "files": len(entries), "bytes": total, "kinds": kinds,
             "missing": len(ex.missing), "renderersWithoutMesh": len(set(h.empty)), "scenes": h.counts, "manifestSha256": sha256_bytes(mdata), "sourceFiles": sources}
        with open(args.summary, "w", encoding="utf-8", newline="\n") as f:
            json.dump(s, f, indent=1, sort_keys=True)
            f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
