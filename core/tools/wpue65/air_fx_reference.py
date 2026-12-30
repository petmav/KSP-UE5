#!/usr/bin/env python3
"""WP-UE-65 independent reference: AerodynamicsFX.LateUpdate's drawn values, ModuleSurfaceFX, SurfaceFX, LaunchPadFX.

Written from the decompiled C# (decompiled/KSP-Decompiled/Assembly-CSharp/{AerodynamicsFX, FXCamera, MinMaxColor, MinMaxFloat,
ModuleSurfaceFX, SurfaceFX, LaunchPadFX}.cs), not from the C++ port. The serialized values come from
core/tests/data/wpue65_prefabs.json. Mono rule: float expressions are evaluated in double and rounded when stored. It writes
core/tests/data/wpue65_reference.json (inputs and expected float32 bit patterns); tests/test_air_fx_wpue65.cpp replays it.

Usage: python -I core/tools/wpue65/air_fx_reference.py [--out PATH] [--check]
"""
import argparse
import json
import math
import os
import random
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(CORE, "tests", "data", "wpue65_reference.json")
PREFABS = os.path.join(CORE, "tests", "data", "wpue65_prefabs.json")


def F(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]


def bits(v):
    return struct.unpack("<I", struct.pack("<f", v))[0]


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def clamp01(v):
    return clamp(v, 0.0, 1.0)


def lerp(a, b, t):  # Mathf.Lerp
    return F(a + (b - a) * clamp01(t))


def V(x, y, z):
    return (F(x), F(y), F(z))


def add(a, b):
    return V(a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return V(a[0] - b[0], a[1] - b[1], a[2] - b[2])


def mul(a, s):
    return V(a[0] * s, a[1] * s, a[2] * s)


def div(a, s):
    return V(a[0] / s, a[1] / s, a[2] / s)


def dot(a, b):
    return F(a[0] * b[0] + a[1] * b[1] + a[2] * b[2])


def normalized(v):  # Vector3.Normalize
    m = F(math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]))
    return div(v, m) if m > F(1e-5) else (0.0, 0.0, 0.0)


def project_on_plane(v, n):  # Vector3.ProjectOnPlane
    sq = dot(n, n)
    if sq < 1.401298464324817e-45:  # Mathf.Epsilon
        return v
    d = dot(v, n)
    return V(v[0] - n[0] * d / sq, v[1] - n[1] * d / sq, v[2] - n[2] * d / sq)


def fb(v):
    return [bits(x) for x in v]


# ---- AerodynamicsFX -------------------------------------------------------------------------------------------------------------
STATE_KEYS = ["length", "edgeFade", "falloff1", "falloff2", "falloff3", "intensity", "wobble"]


def mm(m, t):  # MinMaxFloat.GetLerp
    return lerp(F(m[0]), F(m[1]), t)


def color_lerp(a, b, t):  # Color.Lerp
    t = clamp01(t)
    return [F(F(a[i]) + (F(b[i]) - F(a[i])) * t) for i in range(4)]


def aero_case(rng, prefabs):
    c, r = prefabs["AerodynamicsFX"]["states"]["Condensation"], prefabs["AerodynamicsFX"]["states"]["ReentryHeat"]
    scalar = F(rng.choice([rng.uniform(-0.2, 1.0), rng.uniform(0.0, 1.0), 1.0, 0.0, 1e-4]))
    state = F(rng.choice([0.0, 1.0, rng.random()]))
    vel = normalized(V(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)))
    detail = rng.choice([3, 3, 2, 1, 0])
    mapon = rng.random() < 0.15
    debug = rng.random() < 0.05
    ambience = F(rng.choice([0.5, 1.0, 0.0, rng.random()]))
    on = scalar > 0.0 and not mapon
    e = {"flames": on and detail > 0 and not debug, "light": on, "noise": on}

    def both(key):
        return lerp(mm(c[key], scalar), mm(r[key], scalar), state)

    def colour():
        a = color_lerp(c["color"][0], c["color"][1], scalar)
        b = color_lerp(r["color"][0], r["color"][1], scalar)
        return color_lerp(a, b, state)

    if e["flames"]:
        lod = min(3 - detail, 2)
        col = colour()
        col[3] = 1.0
        e.update({k: bits(both(k)) for k in STATE_KEYS})
        e["color"] = fb(col)
        e["direction"] = fb((-vel[0], -vel[1], -vel[2]))
        e["shaderLOD"] = lod
        e["shaderIntensity"] = bits(F(both("intensity") * F(lod + 1)))
    if on:
        e["lightColor"] = fb(colour())
        e["lightIntensity"] = bits(both("lightPower"))
        e["volume"] = bits(F(both("airspeedNoiseVolume") * ambience))
        e["pitch"] = bits(both("airspeedNoisePitch"))
    return {"in": {"FxScalar": bits(scalar), "state": bits(state), "velocity": fb(vel), "detail": detail, "map": mapon,
                   "debug": debug, "ambience": bits(ambience)}, "out": e}


# ---- ModuleSurfaceFX, SurfaceFX, LaunchPadFX ------------------------------------------------------------------------------------
BODY = (0.0, -600000.0, 0.0)  # body.position (double), Kerbin's radius below the origin
RADIUS = 600000.0
NONE, TERRAIN, WATER, PAD = 0, 1, 2, 3


def altitude(p):  # FlightGlobals.getAltitudeAtPos: Vector3d.Distance - Radius
    d = [p[i] - BODY[i] for i in range(3)]
    return math.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - RADIUS


def sqr_altitude(p):
    d = [p[i] - BODY[i] for i in range(3)]
    return d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - RADIUS * RADIUS


class Mod:
    def __init__(self):
        self.hit, self.fxScale, self.distance, self.scaledDistance, self.ScaledFX = NONE, 1.0, 0.0, 0.0, 0.0
        self.Vsrf, self.point, self.normal = (0, 0, 0), (0, 0, 0), (0, 0, 0)
        self.srf, self.padFX, self.lastPad = None, None, -1


class Fx:
    def __init__(self, ident, kind):
        self.id, self.kind = ident, kind
        self.sources, self.lead = [], None
        self.fxScale, self.position, self.Vsrf, self.upAxis = 0.5, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), (0.0, 1.0, 0.0)
        self.forward, self.up = (0.0, 0.0, 1.0), (0.0, 1.0, 0.0)
        self.lastUpdate, self.atmosphere, self.started = 0.0, False, False
        self.playing, self.emitting, self.alpha = False, False, 0.0


class World:
    def __init__(self, prefabs):
        self.fxs, self.pads, self.next = [], {}, 1
        self.maxfx = {p["gameObject"]: F(p["maxFX"]) for p in prefabs["LaunchPadFX"]}
        sfx = {s["name"]: s for s in prefabs["SurfaceFX"]}
        self.push = {TERRAIN: F(sfx["SurfaceFX"]["pushScale"]), WATER: F(sfx["WaterFX"]["pushScale"])}
        self.linger = {TERRAIN: F(sfx["SurfaceFX"]["linger"]), WATER: F(sfx["WaterFX"]["linger"])}

    def nearest(self, src, p):  # SurfaceFX.FindNearestFX
        result = None
        for f in reversed(self.fxs):
            d = sub(f.position, p)
            if f.lead is not src and dot(d, d) < 5.0:
                result = f
        return result

    def get_fx(self, m, cur, kind, p):  # ModuleSurfaceFX.GetSurfaceFX
        near = self.nearest(m, p)
        if near is not None:
            if cur is None:
                return near
            return near if cur.fxScale < near.fxScale else cur
        if cur is not None and cur.lead is m and cur.kind == kind:
            return cur
        f = Fx(self.next, kind)
        self.next += 1
        self.fxs.append(f)
        return f

    def update(self, m, i, ray):  # ModuleSurfaceFX.Update + UpdateSrfFX
        fx_max, max_d, falloff = i["fxMax"], i["maxDistance"], i["falloff"]
        trf, fwd = i["position"], i["forward"]
        m.fxScale = F(i["thrust"] / i["maxThrust"] * fx_max) if i["engine"] else 0.0
        if m.fxScale > 0.0 and (not i["ocean"] or altitude(trf) > 0.0):
            up = i["up"]
            hit = ray
            if hit is not None and sqr_altitude(hit["point"]) >= 0.0:
                if hit["pad"] >= 0:
                    m.hit = PAD
                    m.lastPad = hit["pad"]
                elif hit["piston"]:
                    m.hit, m.Vsrf, m.ScaledFX = NONE, (0, 0, 0), 0.0
                else:
                    m.hit = TERRAIN
                m.point, m.normal, m.distance = hit["point"], hit["normal"], hit["distance"]
            else:
                num = dot(fwd, V(-up[0], -up[1], -up[2])) if i["ocean"] else 0.0
                alt = F(altitude(trf))
                if i["ocean"] and num > 0.0 and alt < max_d and alt > 0.0:
                    m.normal = V(*up)
                    m.distance = F(alt / num)
                    m.point = add(trf, mul(fwd, m.distance))
                    m.hit = WATER
                else:
                    m.hit = NONE
            base = F(1.0 - m.distance / max_d)
            m.scaledDistance = F(math.pow(base, falloff)) if base >= 0.0 or falloff == int(falloff) else float("nan")
            m.ScaledFX = F(m.fxScale * m.scaledDistance)
            r = sub(m.point, trf)
            m.Vsrf = mul(normalized(project_on_plane(r, m.normal)), m.fxScale)
        else:
            m.hit, m.Vsrf, m.ScaledFX = NONE, (0.0, 0.0, 0.0), 0.0
        nxt = None
        if m.hit in (TERRAIN, WATER):
            nxt = self.get_fx(m, m.srf, m.hit, m.point)
            m.padFX = None
        elif m.hit == PAD:
            if m.padFX is None:
                m.padFX = m.lastPad
        else:
            m.padFX = None
        if nxt is not m.srf:
            if m.srf is not None:
                self.remove(m.srf, m)
            if nxt is not None:
                if not nxt.sources:
                    nxt.lead = m
                if m not in nxt.sources:
                    nxt.sources.append(m)
            m.srf = nxt
        if m.padFX is not None:
            p = self.pad(m.padFX)
            p["total"] = F(clamp(F(p["total"] + m.ScaledFX), 0.0, p["max"]))
            p["scale"] = F(p["total"] / p["max"])

    def pad(self, ident):
        if ident not in self.pads:
            self.pads[ident] = {"id": ident, "max": self.maxfx.get(ident, 5.0), "total": 0.0, "scale": 0.0, "shown": 0.0,
                                "playing": False, "emitting": False, "alpha": 0.0}
        return self.pads[ident]

    def remove(self, f, m):  # SurfaceFX.RemoveSource
        if m in f.sources:
            f.sources.remove(m)
        if m is f.lead:
            f.lead = f.sources[0] if f.sources else None

    def late(self, now, active_up, atmosphere):
        for f in list(self.fxs):
            if not f.started:
                f.upAxis, f.Vsrf, f.started = V(*active_up), (0.0, 0.0, 0.0), True
            f.fxScale = 0.0
            for s in reversed(f.sources):
                f.lastUpdate = F(now)
                f.fxScale = F(clamp01(F(f.fxScale + s.ScaledFX)))
            if f.sources:
                f.atmosphere = atmosphere
                if len(f.sources) > 1:
                    def average(attr):
                        total, weight = (0.0, 0.0, 0.0), 0.0
                        for s in reversed(f.sources):
                            w = s.ScaledFX
                            total = add(total, mul(getattr(s, attr), w))
                            weight = F(weight + w)
                        return div(total, weight) if weight != 0.0 else total
                    pos = average("point")
                    f.upAxis = average("normal")
                    f.Vsrf = mul(average("Vsrf"), self.push[f.kind])
                else:
                    pos, f.upAxis, f.Vsrf = f.lead.point, f.lead.normal, f.lead.Vsrf
                f.position = pos
                if f.Vsrf[0] ** 2 + f.Vsrf[1] ** 2 + f.Vsrf[2] ** 2 >= F(9.9999994e-11):
                    f.forward, f.up = normalized(f.Vsrf), f.upAxis
                else:
                    f.forward, f.up = (0.0, 0.0, 1.0), (0.0, 1.0, 0.0)
            if now > f.lastUpdate + self.linger[f.kind]:
                for s in f.sources:
                    s.srf = None
                self.fxs.remove(f)
                continue
            if f.fxScale > 0.0:
                f.playing = f.emitting = True
                f.alpha = lerp(0.0, 0.5, f.fxScale)
            else:
                f.emitting = False
        for p in self.pads.values():
            p["shown"] = p["scale"]
            if p["scale"] > 0.0:
                p["playing"] = p["emitting"] = True
                p["alpha"] = lerp(0.0, 0.5, p["scale"])
            if p["scale"] == 0.0:
                p["emitting"] = False
            p["total"] = p["scale"] = 0.0


def scenario(rng, prefabs, nmod):
    world = World(prefabs)
    mods = [Mod() for _ in range(nmod)]
    pads = [p["gameObject"] for p in prefabs["LaunchPadFX"]]
    ocean = rng.random() < 0.6
    ground = F(rng.choice([1.0, 5.0, -5.0]))  # the ground plane y = ground: land above the sea, or a sea bed
    spread = rng.choice([0.5, 1.5, 6.0])
    offs = [V(rng.uniform(-spread, spread), 0, rng.uniform(-spread, spread)) for _ in range(nmod)]
    frames = []
    height, now = F(rng.uniform(2.0, 30.0)), 100.0
    throttle = 1.0
    removed = set()
    for n in range(rng.randint(40, 80)):
        now += rng.choice([0.02, 0.02, 0.5, 6.0])
        height = F(max(-2.0, height + rng.uniform(-3.0, 3.5)))
        if rng.random() < 0.1:
            throttle = F(rng.choice([0.0, 1.0, rng.random()]))
        kind = rng.choice(["ground", "ground", "none", "pad", "piston"]) if n % 7 == 0 or n == 0 else frames[-1]["kind"]
        calls = []
        for k, m in enumerate(mods):
            if k in removed:
                continue
            if rng.random() < 0.01:
                if m.srf is not None:
                    world.remove(m.srf, m)
                removed.add(k)
                calls.append({"module": k, "destroy": True})
                continue
            pos = add(offs[k], V(0, F(height + max(ground, 0.0)), 0))
            fwd = normalized(V(rng.uniform(-0.2, 0.2), rng.choice([-1.0, -1.0, -1.0, 0.3]), rng.uniform(-0.2, 0.2)))
            i = {"fxMax": F(rng.choice([1.0, 0.5])), "maxDistance": F(rng.choice([50.0, 25.0])), "falloff": F(rng.choice([2.0, 1.7])),
                 "engine": rng.random() > 0.03, "thrust": F(throttle * 200.0), "maxThrust": F(200.0), "position": pos,
                 "forward": fwd, "ocean": ocean, "up": (0.0, 1.0, 0.0)}
            ray = None
            if fwd[1] < 0 and kind != "none":
                d = F((pos[1] - ground) / -fwd[1])
                if 0 <= d <= i["maxDistance"]:
                    ray = {"point": add(pos, mul(fwd, d)), "normal": (0.0, 1.0, 0.0), "distance": d,
                           "pad": rng.choice(pads[:2]) if kind == "pad" else -1, "piston": kind == "piston"}
            world.update(m, i, ray)
            calls.append({"module": k, "in": {**{x: bits(i[x]) for x in ("fxMax", "maxDistance", "falloff", "thrust", "maxThrust")},
                                               "engine": i["engine"], "position": fb(pos), "forward": fb(fwd), "ocean": ocean},
                          "ray": None if ray is None else {"point": fb(ray["point"]), "normal": fb(ray["normal"]),
                                                           "distance": bits(ray["distance"]), "pad": ray["pad"],
                                                           "piston": ray["piston"]},
                          "out": {"hit": m.hit, "ScaledFX": bits(m.ScaledFX), "Vsrf": fb(m.Vsrf)}})
        atmosphere = rng.random() < 0.8
        world.late(now, (0.0, 1.0, 0.0), atmosphere)
        state = {"fx": [{"id": f.id, "kind": f.kind, "fxScale": bits(f.fxScale), "position": fb(f.position),
                         "forward": fb(f.forward), "up": fb(f.up), "Vsrf": fb(f.Vsrf), "playing": f.playing,
                         "emitting": f.emitting, "atmosphere": f.atmosphere, "alpha": bits(f.alpha)} for f in world.fxs],
                 "pads": [{"id": p["id"], "shown": bits(p["shown"]), "emitting": p["emitting"], "playing": p["playing"],
                           "alpha": bits(p["alpha"])} for p in world.pads.values()]}
        frames.append({"kind": kind, "now": now, "atmosphere": atmosphere, "calls": calls, "after": state})
    return {"modules": nmod, "frames": frames}


def build():
    with open(PREFABS, encoding="utf-8") as h:
        prefabs = json.load(h)
    rng = random.Random(65)
    return {"aero": [aero_case(rng, prefabs) for _ in range(300)],
            "surface": [scenario(rng, prefabs, 1 + i % 5) for i in range(24)]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    text = json.dumps(build(), separators=(",", ":")) + "\n"
    if a.check:
        with open(a.out, encoding="utf-8") as h:
            if h.read() != text:
                print("differs:", a.out)
                return 1
        return 0
    with open(a.out, "w", encoding="utf-8", newline="\n") as h:
        h.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
