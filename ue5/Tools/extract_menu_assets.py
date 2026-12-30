#!/usr/bin/env python
"""Extracts the game's dialog skin, loading screens and main menu scene (WP-UE-68) from the user's own game copy.

    python -I ue5/Tools/extract_menu_assets.py --game "<vanilla game>" --lib <repo>/harness/lib --out <new folder> \\
        [--only skin,loading,menu] [--into <repo>/ue5/GameAssets]

Nothing extracted is committed (ue5/GameAssets is gitignored). --out must be empty or absent; --into copies the folders written into an
extraction, replacing only these three folders.

  skin/     the dialog skins "KSP window 7" (UISkinManager.defaultSkin, UISkinManager.cs:69) and "MainMenuSkin" (MainMenu.guiSkinDef):
            skin.json and the sprites of every state, cut from their textures, top row first.
  loading/  LoadingScreen's four states (LoadingScreen.cs): loading.json and its pictures, top row first.
  menu/     the scene kspMainMenu (level2): the two areas of MainMenuEnvLogic (MainMenuEnvLogic.cs), its camera and stages, lights,
            animated kerbals, planets, terrain, logo, the TextProButton3D labels and their font. Models in the format of
            extract_eva_models.py ("ksp-ue5-eva-part/1", so that the kerbals' reader loads them), scene.json for the rest.

Every folder has manifest.json with the sha256 and origin of each file.

The main menu's Terrain is a Unity Terrain: it is written as two meshes (a patch of 128 m around the camera and the whole field with a
hole there), each with one texture composed from the splat layers at their tile sizes (quality High, the game's default).
"""
import argparse
import math
import io
import os
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

SCENE = "level2"
DEFAULT_SKIN, MENU_SKIN = "KSP window 7", "MainMenuSkin"
STATES = ("normal", "active", "highlight", "disabled")
ELEMENTS = ("window", "box", "button", "toggle", "label", "textArea", "textField", "scrollView", "horizontalSlider", "horizontalSliderThumb",
            "verticalScrollbar", "verticalScrollbarThumb")
ZERO_FX = {v: 0.0 for v in ("linFXMinPower", "linFXMaxPower", "rotFXMinPower", "rotFXMaxPower")}
NEAR_SIZE, TERRAIN_PIXELS = 128.0, 2048


def png_bytes(image):
    buffer = io.BytesIO()
    image.save(buffer, "PNG")
    return buffer.getvalue()


def rgba(c):
    return [float(c[a]) for a in "rgba"]


def vec(v, axes="xyz"):
    return [float(v[a]) for a in axes]


class Folder:
    """One output folder and its manifest."""

    def __init__(self, path):
        from ksp_unity import sha256_bytes
        self.path, self.files, self.hash = path, {}, sha256_bytes
        os.makedirs(path, exist_ok=True)

    def put(self, rel, data, origin):
        full = os.path.join(self.path, rel)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as f:
            f.write(data)
        self.files[rel] = {"path": rel, "origin": origin, "bytes": len(data), "sha256": self.hash(data)}
        return rel

    def close(self, what, missing):
        from extract_eva_models import dump
        with open(os.path.join(self.path, "manifest.json"), "wb") as f:
            f.write(dump({"schema": "ksp-ue5-%s-manifest/1" % what, "tool": "ue5/Tools/extract_menu_assets.py",
                          "files": [self.files[k] for k in sorted(self.files)], "missing": sorted(missing)}))
        return len(self.files)


def origin(key):
    return {"file": key[0], "pathID": key[1]}


# ---- the dialog skin ----------------------------------------------------------------------------------------------------------------

def sprite_image(g, key):
    """The sprite's whole rectangle (Unity trims empty borders from textureRect; uGUI draws the rectangle), top row first."""
    t = g.tt(key)
    texture = g.ptr(key[0], t["m_RD"]["texture"])
    image = g.objs[texture].read().image.convert("RGBA")
    rd, r = t["m_RD"], t["m_Rect"]
    if image.size == (int(r["width"]), int(r["height"])):
        return image
    x, y = rd["textureRect"]["x"] - rd["textureRectOffset"]["x"], rd["textureRect"]["y"] - rd["textureRectOffset"]["y"]
    w, h = int(round(r["width"])), int(round(r["height"]))
    left, bottom = int(round(x)), int(round(y))
    return image.crop((left, image.size[1] - bottom - h, left + w, image.size[1] - bottom))


def skin(g, out):
    folder, missing, sprites, doc = Folder(os.path.join(out, "skin")), [], {}, {}
    manager = [k for k in g.all("MonoBehaviour", file="level0") if (g.mb_class(k) or "").endswith("UISkinManager")]
    fields = g.mb_fields(manager[0], g.mb_class(manager[0]))
    wanted = {DEFAULT_SKIN: "default", MENU_SKIN: "menu"}
    for p in fields["skins"]:
        key = g.ptr(manager[0][0], p)
        definition = g.mb_fields(key, g.mb_class(key))["skinDef"]
        if definition["name"] not in wanted:
            continue
        elements = {}
        for element in ELEMENTS:
            style = definition[element]
            entry = {"fixedWidth": float(style["fixedWidth"]), "fixedHeight": float(style["fixedHeight"]), "fontSize": int(style["fontSize"])}
            for state in STATES:
                value = style[state]
                sprite = g.ptr(key[0], value["background"])
                state_entry = {"textColor": rgba(value["textColor"]), "sprite": None}
                if sprite is not None:
                    if sprite not in sprites:
                        t = g.tt(sprite)
                        b = t["m_Border"]
                        image = sprite_image(g, sprite)
                        rel = folder.put("%s_%d_%s.png" % (sprite[0].split(".")[0], sprite[1], t["m_Name"]), png_bytes(image), origin(sprite))
                        # Unity's border: x left, y bottom, z right, w top, in texture pixels
                        sprites[sprite] = {"file": rel, "size": list(image.size), "border": [float(b["x"]), float(b["w"]), float(b["z"]), float(b["y"])],
                                           "pixelsPerUnit": float(t["m_PixelsToUnits"])}
                    state_entry["sprite"] = sprites[sprite]
                entry[state] = state_entry
            elements[element] = entry
        # the grey of the lists' third line, the dialogs' quiet text
        muted = [s for s in definition["customStyles"] if s["name"] == "List Item 3rd line"]
        if muted:
            elements["muted"] = {"normal": {"textColor": rgba(muted[0]["normal"]["textColor"]), "sprite": None}}
        doc[wanted[definition["name"]]] = {"name": definition["name"], "origin": origin(key), "elements": elements}
    for name in wanted:
        if wanted[name] not in doc:
            missing.append("skin %s: not among UISkinManager's skins" % name)
    from extract_eva_models import dump
    folder.put("skin.json", dump({"schema": "ksp-ue5-skin/1", "skins": doc}), origin(manager[0]))
    return folder.close("skin", missing), missing


# ---- the loading screens ------------------------------------------------------------------------------------------------------------

def loading(g, out, game):
    folder, missing = Folder(os.path.join(out, "loading")), []
    screen = [k for k in g.all("MonoBehaviour", file="level0") if g.mb_class(k) == "LoadingScreen"][0]
    fields = g.mb_fields(screen, "LoadingScreen")
    states, done = [], {}
    for s in fields["screens"]:
        images = []
        for p in s["screens"]:
            key = g.ptr(screen[0], p)
            if key is None or g.type_of(key) != "Texture2D":
                missing.append("a loading screen that is not a picture")
                continue
            if key not in done:
                image = g.objs[key].read().image.convert("RGB")
                done[key] = {"file": folder.put("%d_%s.png" % (key[1], g.tt(key)["m_Name"].replace(" ", "_")), png_bytes(image), origin(key)),
                             "width": image.size[0], "height": image.size[1]}
            images.append(done[key])
        states.append({"fadeInTime": float(s["fadeInTime"]), "displayTime": float(s["displayTime"]), "fadeOutTime": float(s["fadeOutTime"]),
                       "tipTime": float(s["tipTime"]), "tips": list(s["tips"]), "images": images})
    # the English texts of the tips: the pictures are up before anything has read the game's localisation
    tips = {t for s in states for t in s["tips"]}
    english = {}
    with open(os.path.join(game, "GameData", "Squad", "Localization", "dictionary.cfg"), encoding="utf-8-sig") as f:
        for line in f:
            key, equals, value = line.strip().partition(" = ")
            if equals and key in tips:
                english.setdefault(key, value.strip())
    missing.extend("tip %s: not in the dictionary" % t for t in sorted(tips - set(english)))
    from extract_eva_models import dump
    folder.put("loading.json", dump({"schema": "ksp-ue5-loading/1", "randomState": int(fields["loadingScreensListIndex"]), "states": states,
                                     "english": english}),
               origin(screen))
    return folder.close("loading", missing), missing


# ---- the main menu scene ------------------------------------------------------------------------------------------------------------

def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz]


def rotate(q, v):
    x, y, z, w = q
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0]]


class Scene:
    def __init__(self, g, ex, clips, skins):
        self.g, self.ex, self.clips, self.skins = g, ex, clips, skins
        self.roots = {}
        for k in sorted(g.objs):
            if k[0] == SCENE and g.objs[k].type.name in ("Transform", "RectTransform") and g.tt(k)["m_Father"]["m_PathID"] == 0:
                go = g.ptr(SCENE, g.tt(k)["m_GameObject"])
                self.roots[g.tt(go)["m_Name"]] = go

    def child(self, go, name):
        for c in self.g.children(go):
            if self.g.tt(c)["m_Name"] == name:
                return c
        raise KeyError(name)

    def find(self, path):
        parts = path.split("/")
        chain = [self.roots[parts[0]]]
        for name in parts[1:]:
            chain.append(self.child(chain[-1], name))
        return chain

    def local(self, go):
        t = self.g.tt(self.g.transform_of(go))
        return vec(t["m_LocalPosition"]), vec(t["m_LocalRotation"], "xyzw"), vec(t["m_LocalScale"])

    def world(self, chain):
        """Position, rotation and scale of the last object (the scene's scales are uniform)."""
        position, rotation, scale = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0, 1.0], [1.0, 1.0, 1.0]
        for go in chain:
            p, q, s = self.local(go)
            r = rotate(rotation, [p[i] * scale[i] for i in range(3)])
            position = [position[i] + r[i] for i in range(3)]
            rotation = quat_mul(rotation, q)
            scale = [scale[i] * s[i] for i in range(3)]
        return position, rotation, scale

    def component(self, go, kind):
        for n, k in self.g.components(go):
            if n == kind or (n == "MonoBehaviour" and (self.g.mb_class(k) or "").split(".")[-1] == kind):
                return k
        return None

    def behaviour(self, go, kind):
        key = self.component(go, kind)
        if key is None:
            return None, None
        fields = self.g.mb_fields(key, self.g.mb_class(key))
        return (key, fields) if fields.get("m_Enabled", 1) else (None, None)


class Model:
    """One model in the eva format: the chain of parents of an object, then its tree."""

    def __init__(self, scene, name, chain, skip=()):
        from extract_eva_models import Kerbal
        self.scene, self.name = scene, name
        self.g = scene.g
        self.ex, self.skip = scene.ex, set(skip)
        inner = Kerbal.__new__(Kerbal)
        inner.g, inner.ex, inner.name, inner.clips = scene.g, scene.ex, name, scene.clips
        inner.skin = lambda m: self.export_skin(m)
        inner.missing, inner.nodes, inner.order, inner.of_component = [], {}, [], {}
        self.inner = inner
        parent, path = -1, ""
        for go in chain[:-1]:
            self.add(go, parent, "")
            parent = len(inner.order) - 1
        self.root_node = len(inner.order)
        self.walk(chain[-1], parent, "")

    def export_skin(self, mesh):
        from extract_eva_models import export_skin
        return export_skin(self.ex, mesh, self.scene.skins)

    def add(self, go, parent, path):
        g, inner = self.g, self.inner
        t = g.tt(go)
        tk = g.transform_of(go)
        tr = g.tt(tk)
        index = len(inner.order)
        inner.nodes[go] = index
        inner.of_component[tk] = index
        for _, k in g.components(go):
            inner.of_component[k] = index
        inner.order.append({"go": go, "path": path, "name": t["m_Name"], "parent": parent, "active": bool(t["m_IsActive"]),
                            "tag": g.tag_name(int(t["m_Tag"])), "position": vec(tr["m_LocalPosition"]),
                            "rotation": vec(tr["m_LocalRotation"], "xyzw"), "scale": vec(tr["m_LocalScale"])})
        return index

    def walk(self, go, parent, path):
        index = self.add(go, parent, path)
        for c in self.g.children(go):
            if c in self.skip:
                continue
            name = self.g.tt(c)["m_Name"]
            self.walk(c, index, path + "/" + name if path else name)

    def node_of(self, go):
        return self.inner.nodes[go]

    def document(self, clips=None):
        doc = {"schema": "ksp-ue5-eva-part/1", "part": self.name, "origin": {"file": SCENE, "pathID": 0, "name": self.name},
               "nodes": [{k: n[k] for k in ("name", "parent", "active", "tag", "position", "rotation", "scale")} for n in self.inner.order],
               "renderers": self.inner.renderers(), "tracks": [], "lights": [], "roles": {}, "clips": clips or {},
               "states": [], "syncLayers": [], "chutes": [], "animationRoot": self.root_node,
               "fx": {"groups": {}, "values": ZERO_FX, "objects": {}, "prefab": self.name}}
        if clips:
            doc["states"] = [{"animationName": name, "hasJpVariant": False, "layer": 0, "blendMode": 0, "mixing": [],
                              "wrapMode": self.scene.clips.entries[number]["wrapMode"]} for name, number in sorted(clips.items())]
        return doc


def animation_clips(scene, go):
    key = scene.component(go, "Animation")
    out = {}
    if key is None:
        return out, None
    a = scene.g.tt(key)
    default = None
    for p in [a["m_Animation"]] + list(a["m_Animations"]):
        clip = scene.g.ptr(key[0], p)
        if clip is None:
            continue
        name = scene.g.tt(clip)["m_Name"]
        out[name] = scene.clips.add(clip)
        default = default or name
    return out, default


def terrain(scene, folder, go, camera, category):
    """A Unity Terrain -> [(object name, mesh file, material file)]; quality High's splat layers composed into one texture each."""
    from PIL import Image, ImageChops
    from extract_eva_models import dump
    g = scene.g
    key = scene.component(go, "Terrain")
    data = g.ptr(SCENE, g.tt(key)["m_TerrainData"])
    d = g.tt(data)
    hm = d["m_Heightmap"]
    res, step, height = int(hm["m_Resolution"]), float(hm["m_Scale"]["x"]), float(hm["m_Scale"]["y"])
    size = (res - 1) * step
    heights = [h / 32766.0 * height for h in hm["m_Heights"]]
    position, _, _ = scene.world([go])
    database = d["m_SplatDatabase"]
    layers = []
    for p in database["m_TerrainLayers"]:
        lk = g.ptr(data[0], p)
        t = g.tt(lk)
        tk = g.ptr(lk[0], t["m_DiffuseTexture"])
        # Unity's row order (v = 0 first), as every texture of the extraction
        image = g.objs[tk].read().image.convert("RGB").transpose(Image.FLIP_TOP_BOTTOM)
        layers.append((image, (float(t["m_TileSize"]["x"]), float(t["m_TileSize"]["y"])), origin(tk)))
    weights = []
    for p in database["m_AlphaTextures"]:
        ak = g.ptr(data[0], p)
        weights += list(g.objs[ak].read().image.convert("RGBA").transpose(Image.FLIP_TOP_BOTTOM).split())
    weights = weights[:len(layers)]

    def compose(x0, z0, extent):
        """The layers over [x0, x0 + extent] x [z0, z0 + extent] of the terrain, first row at z0."""
        texel = extent / TERRAIN_PIXELS
        total = Image.new("RGB", (TERRAIN_PIXELS, TERRAIN_PIXELS))
        for (image, tile, _), weight in zip(layers, weights):
            w, h = max(1, int(round(tile[0] / texel))), max(1, int(round(tile[1] / texel)))
            one = image.resize((w, h), Image.LANCZOS)
            canvas = Image.new("RGB", total.size)
            ox, oz = -int(round((x0 % tile[0]) / texel)), -int(round((z0 % tile[1]) / texel))
            for y in range(oz, TERRAIN_PIXELS, h):
                for x in range(ox, TERRAIN_PIXELS, w):
                    canvas.paste(one, (x, y))
            # the alpha map's texel centres lie on the terrain's corners: n texels over size * n / (n - 1)
            scale = (weight.size[0] - 1) / size
            box = (x0 * scale + 0.5, z0 * scale + 0.5, (x0 + extent) * scale + 0.5, (z0 + extent) * scale + 0.5)
            mask = weight.resize(total.size, Image.BILINEAR, box=box)
            total = ImageChops.add(total, ImageChops.multiply(canvas, Image.merge("RGB", (mask, mask, mask))))
        return total

    def at(ix, iz):
        return heights[min(max(iz, 0), res - 1) * res + min(max(ix, 0), res - 1)]

    def mesh(name, ix0, iz0, ix1, iz1, hole):
        x0, z0, extent = ix0 * step, iz0 * step, max(ix1 - ix0, iz1 - iz0) * step
        positions, normals, tangents, uvs, indices = [], [], [], [], []
        width = ix1 - ix0 + 1
        for iz in range(iz0, iz1 + 1):
            for ix in range(ix0, ix1 + 1):
                positions += [ix * step, at(ix, iz), iz * step]
                n = [at(ix - 1, iz) - at(ix + 1, iz), 2.0 * step, at(ix, iz - 1) - at(ix, iz + 1)]
                length = math.sqrt(sum(v * v for v in n))
                n = [v / length for v in n]
                normals += n
                t = [n[1], -n[0], 0.0]
                length = math.sqrt(t[0] * t[0] + t[1] * t[1])
                tangents += [t[0] / length, t[1] / length, 0.0, -1.0]
                uvs += [(ix * step - x0) / extent, (iz * step - z0) / extent]
        for iz in range(iz0, iz1):
            for ix in range(ix0, ix1):
                if hole and hole[0] <= ix < hole[2] and hole[1] <= iz < hole[3]:
                    continue
                a = (iz - iz0) * width + (ix - ix0)
                b, c, e = a + 1, a + width, a + width + 1
                indices += [a, c, b, b, c, e]     # clockwise seen from above, Unity's front
        count = len(positions) // 3
        blob, arrays = bytearray(), {}
        for array, values, components in (("position", positions, 3), ("normal", normals, 3), ("tangent", tangents, 4), ("uv0", uvs, 2)):
            arrays[array] = {"offset": len(blob), "components": components}
            blob += struct.pack("<%df" % len(values), *values)
        index_offset = len(blob)
        blob += struct.pack("<%dI" % len(indices), *indices)
        folder.put("meshes/%s.kmesh" % name, bytes(blob), origin(data))
        folder.put("meshes/%s.json" % name, dump({"binary": "%s.kmesh" % name, "vertexCount": count, "arrays": arrays,
                                                  "indexOffset": index_offset, "indexCount": len(indices),
                                                  "submeshes": [{"firstIndex": 0, "indexCount": len(indices), "baseVertex": 0}]}), origin(data))
        texture = folder.put("textures/%s.png" % name, png_bytes(compose(x0, z0, extent)), [layer[2] for layer in layers])
        material = folder.put("materials/%s.json" % name, dump({
            "name": name, "shader": "KSP/Diffuse", "colors": {}, "floats": {},
            "textures": {"_MainTex": {"texture": texture, "scale": [1.0, 1.0], "offset": [0.0, 0.0]}}}), origin(data))
        return {"name": name, "position": position, "mesh": "meshes/%s.json" % name, "material": material}

    cells = int(round(NEAR_SIZE / step))
    cx, cz = int((camera[0] - position[0]) / step), int((camera[2] - position[2]) / step)
    ix0, iz0 = max(0, cx - cells // 2), max(0, cz - cells // 3)
    hole = (ix0, iz0, min(res - 1, ix0 + cells), min(res - 1, iz0 + cells))
    return [mesh("terrain_near", hole[0], hole[1], hole[2], hole[3], None), mesh("terrain_far", 0, 0, res - 1, res - 1, hole)]


def lights(scene, chain_names, areas):
    """Every light below the object, in the scene's frame."""
    out = []

    def walk(chain):
        go = chain[-1]
        key = scene.component(go, "Light")
        if key is not None:
            t = scene.g.tt(key)
            position, rotation, _ = scene.world(chain)
            if t["m_Enabled"]:
                out.append({"name": scene.g.tt(go)["m_Name"], "type": int(t["m_Type"]), "color": rgba(t["m_Color"]),
                            "intensity": float(t["m_Intensity"]), "range": float(t["m_Range"]), "mask": int(t["m_CullingMask"]["m_Bits"]),
                            "position": position, "rotation": rotation, "origin": origin(key)})
        for c in scene.g.children(go):
            walk(chain + [c])

    walk(chain_names)
    return out


def labels(scene, folder):
    """The TextProButton3D entries (and the second stage's header) with their places, colours and boxes; the font they are written in."""
    out, fonts = [], {}
    for stage in (1, 2):
        chain = scene.find("MainMenu/stage %d" % stage)

        def walk(chain):
            go = chain[-1]
            text = scene.component(go, "TextMeshPro")
            if text is not None and scene.g.tt(go)["m_IsActive"]:
                f = scene.g.mb_fields(text, scene.g.mb_class(text))
                position, rotation, scale = scene.world(chain)
                entry = {"name": scene.g.tt(go)["m_Name"], "stage": stage - 1, "text": f["m_text"], "fontSize": float(f["m_fontSize"]),
                         "color": rgba(f["m_fontColor"]), "position": position, "rotation": rotation, "scale": scale, "button": None,
                         "origin": origin(text)}
                _, button = scene.behaviour(go, "TextProButton3D")
                box = scene.component(go, "BoxCollider")
                if button is not None and box is not None:
                    c = scene.g.tt(box)
                    entry["button"] = {"normal": rgba(button["normalColor"]), "hover": rgba(button["hoverColor"]),
                                       "down": rgba(button["downColor"]), "disabled": rgba(button["disabledColor"]),
                                       "center": vec(c["m_Center"]), "size": vec(c["m_Size"])}
                fonts[scene.g.ptr(text[0], f["m_fontAsset"])] = True
                out.append(entry)
            for child in scene.g.children(go):
                if scene.g.tt(child)["m_IsActive"]:
                    walk(chain + [child])

        walk(chain)
    if len(fonts) != 1:
        raise RuntimeError("the menu's labels use %d fonts" % len(fonts))
    key = next(iter(fonts))
    a = scene.g.mb_fields(key, scene.g.mb_class(key))
    atlas = scene.g.ptr(key[0], a["atlas"])
    image = scene.g.objs[atlas].read().image
    alpha = image.split()[-1] if image.mode in ("RGBA", "LA") else image.convert("L")
    info = a["m_fontInfo"]
    font = {"name": info["Name"], "pointSize": float(info["PointSize"]), "scale": float(info["Scale"]), "ascender": float(info["Ascender"]),
            "descender": float(info["Descender"]), "padding": float(info["Padding"]),
            "atlas": folder.put("textures/font_atlas.png", png_bytes(alpha), origin(atlas)),
            "glyphs": {str(int(x["id"])): [float(x[k]) for k in ("x", "y", "width", "height", "xOffset", "yOffset", "xAdvance", "scale")]
                       for x in a["m_glyphInfoList"]}}
    return out, font


def menu(g, out, game_root):
    from PIL import Image
    from extract_game_assets import Exporter, stem
    from extract_eva_models import Clips, dump
    path = os.path.join(out, "menu")
    ex = Exporter(g, path)
    os.makedirs(path, exist_ok=True)
    clips, skins = Clips(g), {}
    scene = Scene(g, ex, clips, skins)
    missing = []
    folder = Folder(path)

    env_key, env = scene.behaviour(scene.roots["EnvLogic"], "MainMenuEnvLogic")

    def object_of(pointer):
        k = g.ptr(SCENE, pointer)
        return k if g.type_of(k) == "GameObject" else g.ptr(SCENE, g.tt(k)["m_GameObject"])

    camera_go = object_of(env["landscapeCamera"])
    camera = g.tt(scene.component(camera_go, "Camera"))

    def chain_of(go):
        chain = [go]
        while True:
            parent = g.tt(g.transform_of(chain[0]))["m_Father"]
            if parent["m_PathID"] == 0:
                return chain
            chain.insert(0, g.ptr(SCENE, g.tt(g.ptr(SCENE, parent))["m_GameObject"]))

    def pose(go):
        position, rotation, _ = scene.world(chain_of(go))
        return {"position": position, "rotation": rotation}

    stages = [{"target": pose(object_of(s["targetPoint"])), "initial": pose(object_of(s["initialPoint"]))} for s in env["camPivots"]]
    areas, models = {}, {}

    def add_model(area, name, model, clips_of=None, behaviours=()):
        doc = model.document(clips_of)
        models[name] = "parts/%s.json" % name
        folder.put(models[name], dump(doc), origin(env_key))
        areas[area]["models"].append({"model": name, "behaviours": list(behaviours)})
        missing.extend("%s: %s" % (name, m) for m in model.inner.missing)

    def bobbers(model, go):
        _, b = scene.behaviour(go, "Bobber")
        return [] if b is None else [{"type": "bobber", "node": model.node_of(go), "seed": float(b["seed"]),
                                      "ofs": [float(b["ofs1"]), float(b["ofs2"]), float(b["ofs3"])]}]

    for pointer in env["areas"]:
        area_go = object_of(pointer)
        area = g.tt(area_go)["m_Name"]
        areas[area] = {"models": [], "lights": lights(scene, [area_go], areas), "terrain": []}
        kerbals = scene.child(area_go, "Kerbals")
        skip, planets = [kerbals], []
        castles = [c for c in g.children(area_go) if scene.component(c, "SandCastleLogic") is not None]
        terrains = [c for c in g.children(area_go) if scene.component(c, "Terrain") is not None]
        skip += castles + terrains
        for child in g.children(area_go):
            _, spin = scene.behaviour(child, "Rotato")
            if spin is not None:
                planets.append((child, float(spin["speed"])))
                skip.append(child)
        add_model(area, area, Model(scene, area, [area_go], skip))
        for child, speed in planets:
            name = "%s_%s" % (area, g.tt(child)["m_Name"])
            model = Model(scene, name, [area_go, child])
            add_model(area, name, model, behaviours=[{"type": "rotato", "node": model.node_of(child), "speed": speed}])
        for kerbal in g.children(kerbals):
            name = "%s_%s" % (area, g.tt(kerbal)["m_Name"])
            model = Model(scene, name, [area_go, kerbals, kerbal])
            of_clips, default = animation_clips(scene, kerbal)
            behaviours = bobbers(model, kerbal)
            behaviours.append({"type": "clip", "name": default})
            _, random = scene.behaviour(kerbal, "MenuRandomKerbalAnims")
            if random is not None:
                behaviours.append({"type": "randomAnims", "idle": random["idle"], "anims": list(random["anims"])})
            add_model(area, name, model, of_clips, behaviours)
        # MainMenuTerrainSelector.Start (MainMenuTerrainSelector.cs): quality High's castle and ground
        _, selector = scene.behaviour(area_go, "MainMenuTerrainSelector")
        shown = [] if selector is None else [object_of(p) for p in selector["highQualityTerrainShaderDisplayObjects"]]
        for castle in castles:
            if castle in shown or (g.tt(castle)["m_IsActive"]):
                name = "%s_%s" % (area, g.tt(castle)["m_Name"])
                model = Model(scene, name, [area_go, castle])
                model.inner.order[model.node_of(castle)]["active"] = True
                # SandCastleLogic.Start (SandCastleLogic.cs): one visit in forty
                add_model(area, name, model, behaviours=[{"type": "chance", "one_in": 40}])
        for ground in terrains:
            if ground in shown:
                areas[area]["terrain"] = terrain(scene, folder, ground, stages[0]["initial"]["position"], "menu")

    # MunOrBustLogic.Start (MunOrBustLogic.cs): the tank's picture is GameData/Squad/MenuProps/MunOrBust
    for name in os.listdir(os.path.join(game_root, "GameData", "Squad", "MenuProps")):
        if os.path.splitext(name)[0] == "MunOrBust":
            source = os.path.join(game_root, "GameData", "Squad", "MenuProps", name)
            image = Image.open(source).convert("RGBA").transpose(Image.FLIP_TOP_BOTTOM)
            texture = folder.put("textures/MunOrBust.png", png_bytes(image), "GameData/Squad/MenuProps/" + name)
            for rel in [r for r in ex.entries if r.startswith("materials/") and r.endswith("tank_munorbust.json")]:
                full = os.path.join(path, rel)
                import json
                with open(full, "r", encoding="utf-8") as f:
                    doc = json.load(f)
                doc["textures"]["_MainTex"]["texture"] = texture
                data = dump(doc)
                with open(full, "wb") as f:
                    f.write(data)
                ex.entries[rel].update(sha256=folder.hash(data), bytes=len(data))

    logo = Model(scene, "logo", scene.find("MainMenu/stage 1/logo"))
    models["logo"] = "parts/logo.json"
    folder.put(models["logo"], dump(logo.document()), origin(env_key))
    missing.extend("logo: %s" % m for m in logo.inner.missing)

    entries, font = labels(scene, folder)
    ambient = g.tt(g.all("RenderSettings", file=SCENE)[0])["m_AmbientSkyColor"]
    logo_position, _, _ = scene.world(scene.find("MainMenu/stage 1/logo"))
    folder.put("scene.json", dump({
        "schema": "ksp-ue5-menu/1", "origin": origin(env_key), "areas": areas, "startingArea": g.tt(object_of(env["startingArea"]))["m_Name"],
        "randomAreaAtStartup": bool(env["randomAreaAtStartup"]), "cameraChaseSpeed": float(env["cameraChaseSpeed"]),
        "fadeStartDistance": float(env["fadeStartDistance"]), "fadeEndDistance": float(env["fadeEndDistance"]),
        "camera": {"verticalFov": float(camera["field of view"]), "near": float(camera["near clip plane"])},
        "stages": stages, "ambient": rgba(ambient), "labels": entries, "font": font, "logoPosition": logo_position}), origin(env_key))

    for m in ex.missing:
        missing.append("%s: %s" % (m["what"], m["reason"]))
    blob = bytes(clips.blob)
    folder.put("clips.bin", blob, origin(env_key))
    paths = sorted(clips.paths, key=clips.paths.get)
    folder.put("clips.json", dump({"schema": "ksp-ue5-eva-clips/1", "binary": "clips.bin", "binarySha256": folder.hash(blob), "paths": paths,
                                   "clips": clips.entries}), origin(env_key))
    folder.put("models.json", dump({"schema": "ksp-ue5-eva-models/1", "about": "ue5/Tools/extract_menu_assets.py", "parts": models,
                                    "combos": [], "missing": sorted(missing)}), origin(env_key))
    folder.put("particles.json", dump({"schema": "ksp-ue5-fx/1", "tool": "ue5/Tools/extract_menu_assets.py", "requested": [], "prefabs": {},
                                       "missing": []}), origin(env_key))
    for rel, entry in ex.entries.items():
        folder.files[rel] = {"path": rel, "origin": entry["origin"], "bytes": entry["bytes"], "sha256": entry["sha256"]}
    return folder.close("menu", missing), missing


# ======================================================================================================================================

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--lib")
    ap.add_argument("--only", default="skin,loading,menu")
    ap.add_argument("--into", help="copy the folders written into this extraction")
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    if os.path.isdir(out) and os.listdir(out):
        raise SystemExit("output directory %s is not empty" % out)
    from ksp_unity import Game
    start = time.time()
    g = Game(a.game, a.lib)
    wanted, gone = a.only.split(","), []
    for name in wanted:
        if name == "skin":
            count, missing = skin(g, out)
        elif name == "loading":
            count, missing = loading(g, out, a.game)
        elif name == "menu":
            count, missing = menu(g, out, a.game)
        else:
            raise SystemExit("unknown category " + name)
        gone += missing
        print("%s: %d files, %d missing, %.1f s" % (name, count, len(missing), time.time() - start))
    for m in gone:
        print("MISSING " + m)
    if a.into:
        for name in wanted:
            target = os.path.join(os.path.abspath(a.into), name)
            # removing first: a file there may be a hard link another worktree shares, which must not be written to
            shutil.rmtree(target, ignore_errors=True)
            shutil.copytree(os.path.join(out, name), target)
    return 0


if __name__ == "__main__":
    sys.exit(main())
