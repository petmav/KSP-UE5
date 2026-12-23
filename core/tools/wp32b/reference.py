#!/usr/bin/env python
"""WP-32b: the numbers capi.eva expects, computed without the port.

Run:  python -I core/tools/wp32b/reference.py        (writes core/tests/data/wp32b/eva_reference.h; --check compares only)

Inputs: the stock part configs and Physics.cfg of the repository's GameData mirror, Kerbin's GeeASL / Radius / sidereal day
(the body prefab's serialized values, core/src/celestial/kerbol_system_data.cpp), and the C# formulas
cited at each value. No number here was read from a run of the port, and none depends on the SYNTHETIC shapes of make_test_data.py.

What does depend on the kerbal's prefab comes from kerbal_values(): it reads an extraction file (extract_eva_kerbals.py) at run time, for
eva_real.py; those values are never written into the repository.
"""
import json
import math
import os
import re
import sys

CORE = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MIRROR = os.path.join(CORE, "testdata", "GameData-mirror")
SQUAD = os.path.join(MIRROR, "GameData", "Squad")
OUT = os.path.join(CORE, "tests", "data", "wp32b", "eva_reference.h")
DT = 0.02  # Time.fixedDeltaTime


def text(*path):
    return open(os.path.join(*path), encoding="utf-8-sig").read()


def value(cfg, key):
    m = re.search(r"^\s*%s\s*=\s*([-+0-9.eE]+)" % re.escape(key), cfg, re.M)
    if not m:
        raise SystemExit("no " + key)
    return float(m.group(1))


def rotate(q, v):
    x, y, z, w = q
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0]]


def lowest(c):
    """The lowest y of a collider of the extraction file in the part's axes (Unity's rules for the scale of spheres and capsules)."""
    s = [abs(x) for x in c["scale"]]

    def at(p):
        return c["position"][1] + rotate(c["rotation"], [p[i] * c["scale"][i] for i in range(3)])[1]
    m = c["center"]
    if c["kind"] == "Sphere":
        return at(m) - c["radius"] * max(s)
    if c["kind"] == "Capsule":
        d = c["direction"]
        r = c["radius"] * max(s[i] for i in range(3) if i != d)
        half = max(c["height"] * s[d] / 2 - r, 0.0)
        axis = [half if i == d else 0.0 for i in range(3)]
        up = rotate(c["rotation"], axis)[1]
        return at(m) - abs(up) - r
    if c["kind"] == "Box":
        h = [x / 2 for x in c["size"]]
        return min(at([m[0] + a * h[0], m[1] + b * h[1], m[2] + d * h[2]]) for a in (-1, 1) for b in (-1, 1) for d in (-1, 1))
    raise SystemExit("%s: kind %s" % (c["name"], c["kind"]))


def kerbal_values(path, part="kerbalEVA"):
    """What capi.eva expects of the kerbal in `path`: {name: text}."""
    doc = json.load(open(path, encoding="utf-8"))
    k = doc["parts"][part]
    states = k["animations"]
    return {
        "synthetic": str(int(doc["synthetic"])),
        # an upright kerbal rests on the lowest of the colliders that are on outside the ragdoll (KerbalEVA.SetRagdoll, KerbalEVA.cs:5394)
        "stand_height": repr(-min(lowest(c) for c in k["colliders"] if "character" in c["roles"])),
        "walk_clip": states["walkFwd"]["animationName"],            # KerbalEVA.cs:2063
        "ladder_clip": states["ladderIdle"]["animationName"],       # KerbalEVA.cs:2602
        "ladder_clip_length": repr(k["clips"][states["ladderIdle"]["animationName"]]["length"]),
        # a kerbal that lies in the water is in "Recover" for the clip's length less 0.6 s (KerbalEVA.cs:2367 face up, :2383 face down)
        "swim_up_clip_length": repr(max(k["clips"][states[s]["animationName"]]["length"] for s in ("swimUpFaceUp", "swimUpFaceDown"))),
    }


def main():
    eva = text(SQUAD, "Parts", "Prebuilt", "kerbalEVA.cfg")
    physics = text(MIRROR, "Physics.cfg")
    chute = text(SQUAD, "Parts", "Cargo", "Parachute", "Parachute.cfg")
    pack = text(SQUAD, "Parts", "Cargo", "Jetpack", "Jetpack.cfg")
    resources = text(SQUAD, "Resources", "ResourcesGeneric.cfg")
    propellant = resources[resources.index("name = EVA Propellant"):]
    if "name = evaChute" not in eva or "name = evaJetpack" not in eva:
        raise SystemExit("kerbalEVA.cfg: the default inventory changed")

    # --- masses, t. A kerbal in a seat weighs kerbalCrewMass + ResourceMass() + InventoryMass() (Part.cs:4153-4190); outside, its part
    # carries the same things: the crew mass (KerbalEVA is a part without a config mass) and the default inventory with its propellant.
    units = value(pack, "amount")
    items = value(chute, "mass") + value(pack, "mass")
    fuel_mass = units * value(propellant, "density")
    kerbal = value(physics, "kerbalCrewMass") + items + fuel_mass

    # --- gravity at the pad in the rotating frame, m/s^2: GeeASL g0 R^2 / r^2 (CelestialBody.cs:461) less the centrifugal part
    gee_asl, radius, day, g0 = 1.0003416049313476, 600000.0, 21549.425183089825, value(physics, "gravitationalAcceleration") if "gravitationalAcceleration" in physics else 9.80665
    r = radius + 72.4  # the pad's surface; 1 m is 3e-5 m/s^2
    lat = math.radians(-0.0972)
    w = 2.0 * math.pi / day
    g = gee_asl * g0 * radius ** 2 / r ** 2 - w * w * r * math.cos(lat) ** 2

    # --- ladder: KerbalEVA sets rb.velocity = up * tgtSpeed in its FixedUpdate (KerbalEVA.cs:5798), FlightIntegrator then adds gravity
    # for the step, so the rung speed is short of / above ladderClimbSpeed by g dt.
    climb = value(eva, "ladderClimbSpeed")

    # --- walking: rb.velocity = direction * walkSpeed every FixedUpdate (KerbalEVA.cs:4788). In the step the ground's friction takes
    # mu g dt off it. mu: the kerbal's material (Physics.cfg kerbalEVADynamicFriction, combine Average) on the pad's (Physics.defaultMaterial
    # "Metal" 0.25, combine Maximum): PhysX takes the higher-ranked mode, Maximum.
    mu = max(value(physics, "kerbalEVADynamicFriction"), 0.25)
    slip = mu * g * DT
    walk, run = value(eva, "walkSpeed"), value(eva, "runSpeed")

    # --- jump: impulse (mass / perCommandSeatReduction)^jumpMultiplier * maxJumpForce * massMultiplier (KerbalEVA.cs:3868, :1773; jumpMultiplier
    # 0.5 is the field's default, KerbalEVA.cs:99, not in the config)
    mult = value(eva, "massMultiplier")
    jump = (kerbal / value(physics, "perCommandSeatReduction")) ** 0.5 * value(eva, "maxJumpForce") * mult / kerbal

    height, v = 0.0, jump
    while v > g * DT:  # gravity first, then the step (as PhysX integrates)
        v -= g * DT
        height += v * DT

    # --- jetpack: force = linPower * massMultiplier * thrust limit (100 %) along the command (KerbalEVA.cs:5051-5054, :1775); it uses
    # PropellantConsumption * |command| units per second (:5055, :5072)
    thrust = value(eva, "linPower") * mult
    rate = value(eva, "PropellantConsumption")

    # --- letting go in the lean state: impulse ladderPushoffForce * massMultiplier (KerbalEVA.cs:4102, :1772)

    rows = [
        ("KERBAL_MASS", kerbal, "t: kerbalCrewMass + evaChute + evaJetpack + 5 units of EVA Propellant"),
        ("PROPELLANT", units, "units: evaJetpack"),
        ("PROPELLANT_DENSITY", value(propellant, "density"), "t / unit"),
        ("GRAVITY_PAD", g, "m/s^2 in the rotating frame"),
        ("LADDER_UP_COMMAND", climb, "m/s: what KerbalEVA commands"),
        ("LADDER_UP", climb - g * DT, "m/s"),
        ("LADDER_DOWN", climb + g * DT, "m/s"),
        ("WALK_SPEED", walk, "m/s: what KerbalEVA commands"),
        ("WALK_AFTER_FRICTION", walk - slip, "m/s: what a fixed step leaves of it"),
        ("GROUND_FRICTION", mu, "the kerbal's sole on the pad"),
        ("RUN_SPEED", run, "m/s"),
        ("RUN_AFTER_FRICTION", run - slip, "m/s"),
        ("TURN_RATE", value(eva, "turnRate"), "rad/s (KerbalEVA.cs:4824)"),
        ("JUMP_SPEED", jump, "m/s at take-off"),
        ("JUMP_HEIGHT", height, "m, in fixed steps"),
        ("PACK_THRUST", thrust, "kN"),
        ("PACK_RATE", rate, "units/s"),
        ("SWIM_AFTER_DRAG", value(eva, "swimSpeed") * (1.0 - value(physics, "buoyancyWaterDragSlow") * DT), "m/s: rb.drag = buoyancyWaterDragSlow (PartBuoyancy.cs:589)"),
        ("CRASH_TOLERANCE", value(eva, "crashTolerance"), "m/s: Part.HandleCollision (Part.cs:3615)"),
    ]
    lines = ["/* written by core/tools/wp32b/reference.py: the expected values of capi.eva, from the part configs and the C# formulas (cited there) */",
             "#ifndef WP32B_EVA_REFERENCE_H", "#define WP32B_EVA_REFERENCE_H", ""]
    lines += ["#define EVA_REF_%s %s /* %s */" % (n, repr(float(v)), about) for n, v, about in rows]
    lines += ["", "#endif", ""]
    out = "\n".join(lines)
    if "--check" in sys.argv:
        if open(OUT, encoding="utf-8", newline="").read().replace("\r\n", "\n") != out:
            raise SystemExit(OUT + " differs from the computed values")
        print("eva_reference.h: ok")
        return
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    print(out)


if __name__ == "__main__":
    main()
