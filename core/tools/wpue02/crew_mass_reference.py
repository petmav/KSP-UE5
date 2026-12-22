"""The crew's share of a part's mass in flight (WP-UE-02), worked out from the game's config files and the C# rules, without kspcore.

Inputs: Physics.cfg, the part and resource .cfg files of the GameData mirror (byte copies of the game's files, MANIFEST.json there) and the
stock craft Jumping Flea; the in-game C5 capture checks the mass of a kerbal. Rules, all in Assembly-CSharp:

  UrlDir.cs:627                the folder zDeprecated is not loaded
  PartLoader.cs:1226, 1282     mass -= PerSeatReduction * CrewCapacity (PerCommandSeatReduction with a ModuleCommand), if applyKerbalMassModification
  Part.cs:4026 UpdateMass      mass = prefabMass + the modules' mass (0 for a new part of the kinds below)
  Part.cs:4165-4190            kerbalMass = Count * KerbalCrewMass; mass += kerbalMass; per kerbal mass += ResourceMass, mass += InventoryMass
  ProtoCrewMember.cs:775, 789  0 for a tourist, else the EVA part's resources and its inventory module
  ModuleInventoryPart.cs:1928  per stored part: mass * quantity, then its resources
  FlightIntegrator.cs:452-497  rb.mass = mass + resourceMass (every part of the Flea has a Rigidbody), rb.centerOfMass = CoMOffset

Float rule of the game's Mono: float operands widened to double, one rounding to binary32 at every store.

    python -I core/tools/wpue02/crew_mass_reference.py        writes core/tests/data/wpue02_crew_mass.json
"""
import hashlib
import json
import pathlib
import re
import struct

ROOT = pathlib.Path(__file__).resolve().parents[3]
MIRROR = ROOT / "core/testdata/GameData-mirror"
CRAFT = ROOT / "harness/inputs/Ships/VAB/Jumping Flea.craft"
OUT = ROOT / "core/tests/data/wpue02_crew_mass.json"

used = {}


def read(path):
    raw = path.read_bytes()
    used[path.relative_to(ROOT).as_posix()] = hashlib.sha256(raw).hexdigest()
    return raw.decode("utf-8-sig", errors="replace")


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x):
    return "%08X" % struct.unpack("<I", struct.pack("<f", x))[0]


def parse(text):
    """A ConfigNode file as nested (values, nodes) lists."""
    root = ([], [])
    stack = [root]
    pending = None
    for line in text.replace("{", "\n{\n").replace("}", "\n}\n").splitlines():
        line = line.split("//")[0].strip()
        if not line:
            continue
        if line == "{":
            node = ([], [])
            stack[-1][1].append((pending, node))
            stack.append(node)
        elif line == "}":
            stack.pop()
        elif "=" in line:
            k, v = line.split("=", 1)
            stack[-1][0].append((k.strip(), v.strip()))
        else:
            pending = line
    return root


def value(node, key, default=None):
    found = [v for k, v in node[0] if k == key]
    return found[-1] if found else default


def nodes(node, name):
    return [n for k, n in node[1] if k == name]


physics = parse(read(MIRROR / "Physics.cfg"))
physics = physics if value(physics, "kerbalCrewMass") else physics[1][0][1]
KERBAL = f32(float(value(physics, "kerbalCrewMass")))
SEAT = f32(float(value(physics, "perSeatReduction")))
COMMAND_SEAT = f32(float(value(physics, "perCommandSeatReduction")))

density = {}
for cfg in sorted((MIRROR / "GameData/Squad/Resources").glob("*.cfg")):
    text = cfg.read_text(encoding="utf-8-sig", errors="replace")
    if "RESOURCE_DEFINITION" in text:
        for d in nodes(parse(read(cfg)), "RESOURCE_DEFINITION"):
            density[value(d, "name")] = f32(float(value(d, "density")))

part_cfg = {}
for cfg in sorted((MIRROR / "GameData").rglob("*.cfg")):
    if "zDeprecated" in cfg.parts:
        continue
    text = cfg.read_text(encoding="utf-8-sig", errors="replace")
    if re.search(r"(?m)^\s*PART\s*\{?\s*(//.*)?$", text):
        for p in nodes(parse(text), "PART"):
            part_cfg.setdefault(value(p, "name").replace("_", "."), (cfg, p))


def part(name):
    cfg, node = part_cfg[name]
    read(cfg)
    return node


def prefab_mass(node):
    mass = f32(float(value(node, "mass")))
    seats = int(value(node, "CrewCapacity", "0"))
    if value(node, "applyKerbalMassModification", "true").lower() == "true" and seats > 0:
        command = any(value(m, "name") == "ModuleCommand" for m in nodes(node, "MODULE"))
        reduction = f32((COMMAND_SEAT if command else SEAT) * float(seats))
        mass = f32(mass - reduction)
    return mass


def resources_mass(amounts):
    """float sum += density * (float)amount"""
    num = 0.0
    for name, amount in amounts:
        num = f32(num + density[name] * f32(amount))
    return num


def amounts(node):
    return [(value(r, "name"), float(value(r, "amount"))) for r in nodes(node, "RESOURCE")]


# ---- what one kerbal carries: the EVA part's DEFAULTPARTS in slot order, one of each
eva = part("kerbalEVA")
inventory_module = [m for m in nodes(eva, "MODULE") if value(m, "name") == "ModuleInventoryPart"][0]
stored = [v for k, v in nodes(inventory_module, "DEFAULTPARTS")[0][0] if k == "name"]
INVENTORY = 0.0
for name in stored:
    cargo = part(name)
    INVENTORY = f32(INVENTORY + prefab_mass(cargo) * 1.0)
    INVENTORY = f32(INVENTORY + resources_mass(list(reversed(amounts(cargo)))) * 1.0)
RESOURCES = resources_mass(amounts(eva))


def crewed(prefab, kerbals):
    """kerbals: 'c' crew, 't' tourist, in seat order -> the fields after one Part.FixedUpdate of a part that is not ACTIVE"""
    mass = prefab
    kerbal_mass = f32(float(len(kerbals)) * KERBAL)
    mass = f32(mass + kerbal_mass)
    resource = inventory = 0.0
    for k in kerbals:
        r, i = (0.0, 0.0) if k == "t" else (RESOURCES, INVENTORY)
        mass = f32(mass + r)
        resource = f32(resource + r)
        mass = f32(mass + i)
        inventory = f32(inventory + i)
    return {"mass": mass, "kerbalMass": kerbal_mass, "kerbalResourceMass": resource, "inventoryMass": inventory}


rows = []
for name in sorted(part_cfg):
    cfg, node = part_cfg[name]
    seats = int(value(node, "CrewCapacity", "0"))
    if seats == 0 or name.startswith("kerbalEVA"):
        continue
    # the part's own cargo counts through ModuleInventoryPart.GetModuleMass; a new part has none, unless its cfg names default parts
    assert not any(nodes(m, "DEFAULTPARTS") for m in nodes(node, "MODULE")), name
    read(cfg)
    prefab = prefab_mass(node)
    for kerbals in sorted({"", "c", "t", "c" * seats, "c" * (seats - 1) + "t", "t" * (seats - 1) + "c"}):
        r = crewed(prefab, kerbals)
        rows.append({"part": name, "kerbals": kerbals, "prefabMass": bits(prefab), **{k: bits(v) for k, v in r.items()}})


# ---- the Jumping Flea with its pilot: rigid body masses and the centre of mass relative to the pod
def vec(s):
    return [float(x) for x in s.split(",")]


def rotate(q, v):
    x, y, z, w = q
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0]]


craft = nodes(parse(read(CRAFT)), "PART")
flea = []
for crew in ("", "c"):
    total, moment, parts = 0.0, [0.0, 0.0, 0.0], []
    root = vec(value(craft[0], "pos"))
    for p in craft:
        name = value(p, "part").rsplit("_", 1)[0]
        node = part(name)
        offset = vec(value(node, "CoMOffset", "0,0,0"))
        mass = crewed(prefab_mass(node), crew if int(value(node, "CrewCapacity", "0")) else "")["mass"]
        rb = f32(mass + resources_mass(amounts(p)))
        com = [a - b + c for a, b, c in zip(vec(value(p, "pos")), root, rotate(vec(value(p, "rot")), offset))]
        parts.append({"part": name, "mass": bits(mass), "rbMass": bits(rb)})
        total += rb
        moment = [m + rb * c for m, c in zip(moment, com)]
    flea.append({"kerbals": crew, "parts": parts, "totalMass": total, "centerOfMass": [m / total for m in moment]})

# ---- what the game itself added for the three kerbals of the editor's crew manifest: the captured mass of the Kerbal X less its parts
CAPTURE = ROOT / "harness/captures/out2/deltav_readout.json"
tables = {t["name"]: t for t in json.loads(read(CAPTURE))["tables"]}


def table(name):
    columns = [c["name"] for c in tables[name]["columns"]]
    return [r if isinstance(r, dict) else dict(zip(columns, r)) for r in tables[name]["rows"]]


captured = [r for r in table("craft") if r["craft_id"] == "craft_Kerbal_X"][0]["total_mass"]
captured -= sum(p["mass"] + p["resource_mass"] for p in table("parts") if p["craft_id"] == "craft_Kerbal_X")
computed = 3.0 * (KERBAL + RESOURCES + INVENTORY)
assert abs(captured - computed) < 1e-5, (captured, computed)  # binary32 near 128 t: 7.6e-6

OUT.write_text(json.dumps({
    "about": "WP-UE-02: written by core/tools/wpue02/crew_mass_reference.py from the files below (float32 values as bit patterns)",
    "origins": [{"path": k, "sha256": v} for k, v in sorted(used.items())],
    "kerbal": {"crewMass": bits(KERBAL), "resourceMass": bits(RESOURCES), "inventoryMass": bits(INVENTORY), "inventory": stored},
    "capturedCrewOfThree": captured,
    "parts": rows,
    "jumpingFlea": flea,
}, indent=1) + "\n", encoding="utf-8", newline="\n")
print("three kerbals: captured", captured, "computed", computed)
print(len(rows), "rows of", len({r["part"] for r in rows}), "parts; one kerbal", f32(KERBAL + f32(RESOURCES + INVENTORY)), "t")
for f in flea:
    print(f["kerbals"] or "-", f["totalMass"], f["centerOfMass"])
