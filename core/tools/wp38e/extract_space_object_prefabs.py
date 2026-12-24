#!/usr/bin/env python3
"""WP-38e: writes <out>/space_objects/prefabs.cfg from the player's own game: the values of the ProceduralAsteroid / ProceduralComet prefabs
"Procedural/PA_A".."PC_I" (radius, the mods that shape them, the vertices of the visual sphere), which ModuleAsteroid.OnStart and
ModuleComet.OnStart need for an object's mass. Origin: <game>/KSP_x64_Data/resources.assets (and globalgamemanagers.assets).
The output is game data: it goes into the extraction root the host is given, never into the repository.

  python -I extract_space_object_prefabs.py <game folder> <folder of the harness' UnityPy type-tree DLLs> <extraction root>
"""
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


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    game, lib, out = sys.argv[1:4]
    repo = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
    if os.path.realpath(out).startswith(repo + os.sep):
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

    prefabs, spheres = {}, {}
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
        path = tree["visualSphere"]["m_PathID"]
        if path not in spheres:
            sphere = next(o for o in env.objects if o.path_id == path and o.type.name == "MonoBehaviour").read_typetree()
            spheres[path] = sphere
        prefabs[go.m_Name] = (tree, path, components)

    lines = ["// written by core/tools/wp38e/extract_space_object_prefabs.py from KSP_x64_Data/resources.assets"]
    for path, sphere in sorted(spheres.items(), key=lambda kv: kv[1]["m_Name"]):
        lines += ["SPHERE", "{", "\tname = " + sphere["m_Name"]]
        for v in sphere["verts"][: sphere["vCount"]]:
            p = v["position"]
            lines.append("\tv = %.9g,%.9g,%.9g" % (p["x"], p["y"], p["z"]))
        lines.append("}")
    for name, (tree, path, components) in sorted(prefabs.items()):
        lines += ["PREFAB", "{", "\tname = " + name, "\tradius = %.9g" % tree["radius"], "\tvisualSphere = " + spheres[path]["m_Name"]]
        for mod in tree["mods"]:
            comp = components.get(mod["name"])
            if comp is None:  # GetComponent gives null: no draws either (ProceduralAsteroid.cs:39)
                continue
            lines += ["\tMOD", "\t{", "\t\ttype = " + mod["name"], "\t\tmodEnabled = %s" % bool(comp["modEnabled"])]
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
    print("wrote %d prefabs, %d spheres" % (len(prefabs), len(spheres)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
