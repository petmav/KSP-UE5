#!/usr/bin/env python3
"""WP-38e / WP-09b: writes <out>/space_objects/prefabs.cfg from the player's own game: the ProceduralAsteroid / ProceduralComet prefabs
"Procedural/PA_A".."PC_I" (radius, the mods that shape them and their order, the names of their visual, convex and optimised spheres and of
their materials), the spheres' vertices and triangles (SphereBaseSO) and the materials' shader, textures and numbers. ModuleAsteroid.OnStart
and ModuleComet.OnStart need it for an object's mass, mesh and colliders. Origin: <game>/KSP_x64_Data/resources.assets (and
globalgamemanagers.assets); the sha256 of resources.assets is written into the file. core/testdata/space_objects/prefabs.cfg is this tool's
output for the clean 1.12.5 install (tests only; every other folder of the repository is refused).

  python -I extract_space_object_prefabs.py <game folder> <folder of the harness' UnityPy type-tree DLLs> <extraction root>
"""
import hashlib
import os
import sys

# field types of the mods' classes (PQSMod_VertexSimplexHeight*.cs, PQSMod_VertexRidgedAltitudeCurve.cs)
FIELD_TYPES = {
    "PQSMod_VertexSimplexHeight": {"seed": "int", "deformity": "double", "octaves": "double", "persistence": "double", "frequency": "double"},
    "PQSMod_VertexSimplexHeightFlatten": {"seed": "int", "deformity": "double", "cutoff": "double", "octaves": "double",
                                          "persistence": "double", "frequency": "double"},
    "PQSMod_VertexRidgedAltitudeCurve": {"deformity": "float", "ridgedAddSeed": "int", "ridgedAddFrequency": "float",
                                         "ridgedAddLacunarity": "float", "ridgedAddOctaves": "int", "ridgedMinimum": "float"},
}
NOISE_FIELDS = ("seed", "deformity", "cutoff", "octaves", "persistence", "frequency")
MANAGED = ["mscorlib.dll", "System.dll", "System.Core.dll", "System.Xml.dll", "Mono.Security.dll", "System.Configuration.dll",
           "System.Security.dll"]


def material_lines(name, material):
    """the numbers of a UnityEngine.Material that the shell needs to draw the object"""
    saved = material.m_SavedProperties
    lines = ["MATERIAL", "{", "\tname = " + name, "\tshader = " + material.m_Shader.deref().read_typetree()["m_ParsedForm"]["m_Name"]]
    for prop, env in saved.m_TexEnvs:
        if env.m_Texture.m_PathID:
            texture = env.m_Texture.deref()
            lines.append("\ttexture = %s,%s,%.9g,%.9g,%.9g,%.9g" % (prop, texture.read().m_Name, env.m_Scale.x, env.m_Scale.y,
                                                                    env.m_Offset.x, env.m_Offset.y))
    lines += ["\tfloat = %s,%.9g" % (k, v) for k, v in saved.m_Floats]
    lines += ["\tcolor = %s,%.9g,%.9g,%.9g,%.9g" % (k, v.r, v.g, v.b, v.a) for k, v in saved.m_Colors]
    lines.append("}")
    return lines


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    game, lib, out = sys.argv[1:4]
    repo = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
    allowed = (os.path.join(repo, "core", "testdata"), os.path.join(repo, "ue5", "GameAssets"))  # tests' data; the gitignored extraction
    if os.path.realpath(out).startswith(repo + os.sep) and os.path.realpath(out) not in allowed:
        print("the output is game data: give a folder outside the repository")
        return 2
    import UnityPy
    from UnityPy.helpers.TypeTreeGenerator import TypeTreeGenerator

    data = os.path.join(game, "KSP_x64_Data")
    gen = TypeTreeGenerator("2019.4.18f1")
    for name in sorted(os.listdir(lib)):
        if name.endswith(".dll") and name != "Assembly-CSharp.dll":
            with open(os.path.join(lib, name), "rb") as f:
                gen.load_dll(f.read())
    for name in MANAGED:
        with open(os.path.join(data, "Managed", name), "rb") as f:
            gen.load_dll(f.read())
    env = UnityPy.load(os.path.join(data, "resources.assets"), os.path.join(data, "globalgamemanagers.assets"))
    env.typetree_generator = gen

    prefabs, spheres, materials = {}, {}, {}
    for obj in env.objects:
        if obj.type.name != "GameObject":
            continue
        go = obj.read()
        if not (len(go.m_Name) == 4 and go.m_Name[:3] in ("PA_", "PC_")):
            continue
        root, components = None, {}
        for c in go.m_Component:
            comp = c.component.deref()
            if comp.type.name != "MonoBehaviour":
                continue
            cls = comp.parse_monobehaviour_head().m_Script.deref().read().m_ClassName
            if cls in ("ProceduralAsteroid", "ProceduralComet"):
                root = comp
            else:
                components[cls] = comp.read_typetree()
        if root is None:
            continue
        tree = root.read_typetree()
        own = root.assets_file.objects
        for key in ("visualSphere", "convexSphere", "optimizedCollider"):
            pointer = tree.get(key)
            if pointer and pointer["m_PathID"]:
                assert pointer["m_FileID"] == 0
                sphere = own[pointer["m_PathID"]].read_typetree()
                spheres[sphere["m_Name"]] = sphere
                tree[key] = sphere["m_Name"]
        for key in ("primaryMaterial", "secondaryMaterial"):
            assert tree[key]["m_FileID"] == 0
            name = own[tree[key]["m_PathID"]].read().m_Name
            materials[name] = own[tree[key]["m_PathID"]]
            tree[key] = name
        prefabs[go.m_Name] = (tree, components)

    digest = hashlib.sha256()
    with open(os.path.join(data, "resources.assets"), "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    lines = ["// written by core/tools/wp38e/extract_space_object_prefabs.py from KSP_x64_Data/resources.assets",
             "// sha256 of resources.assets: " + digest.hexdigest()]
    for name, sphere in sorted(spheres.items()):
        lines += ["SPHERE", "{", "\tname = " + name]
        for v in sphere["verts"][: sphere["vCount"]]:
            p = v["position"]
            lines.append("\tv = %.9g,%.9g,%.9g" % (p["x"], p["y"], p["z"]))
        lines += ["\tt = %d,%d,%d" % (t["a"], t["b"], t["c"]) for t in sphere["tris"][: sphere["tCount"]]]
        lines.append("}")
    for name, obj in sorted(materials.items()):
        lines += material_lines(name, obj.read())
    for name, (tree, components) in sorted(prefabs.items()):
        lines += ["PREFAB", "{", "\tname = " + name, "\tradius = %.9g" % tree["radius"]]
        lines += ["\t%s = %s" % (k, tree[k]) for k in ("visualSphere", "convexSphere", "optimizedCollider", "primaryMaterial",
                                                        "secondaryMaterial") if isinstance(tree.get(k), str)]
        for mod in tree["mods"]:
            comp = components.get(mod["name"])
            if comp is None:  # GetComponent gives null: no draws either (ProceduralAsteroid.cs:39)
                continue
            lines += ["\tMOD", "\t{", "\t\ttype = " + mod["name"], "\t\tmodEnabled = %s" % bool(comp["modEnabled"]),
                      "\t\torder = %d" % comp["order"]]
            lines += ["\t\t%s = %.17g" % (k, comp[k]) for k in NOISE_FIELDS if k in comp]
            for value in mod["values"]:
                if value["name"] not in comp:  # field == null (ProceduralAsteroid.cs:56)
                    continue
                kind = FIELD_TYPES.get(mod["name"], {}).get(value["name"])
                if kind is None:
                    print("unknown field type: %s.%s of %s" % (mod["name"], value["name"], name))
                    return 1
                lines += ["\t\tVALUE", "\t\t{", "\t\t\tname = " + value["name"], "\t\t\ttype = " + kind,
                          "\t\t\tminValue = %.9g" % value["minValue"], "\t\t\tmaxValue = %.9g" % value["maxValue"],
                          "\t\t\tradiusFactor = %.9g" % value["radiusFactor"], "\t\t}"]
            lines.append("\t}")
        lines.append("}")
    os.makedirs(os.path.join(out, "space_objects"), exist_ok=True)
    with open(os.path.join(out, "space_objects", "prefabs.cfg"), "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote %d prefabs, %d spheres, %d materials" % (len(prefabs), len(spheres), len(materials)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
