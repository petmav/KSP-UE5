#!/usr/bin/env python3
"""WP-54d independent reference for MissionSystem and the PRELAUNCH spawn placement, written from the decompiled C# only
(Expansions/Missions/Runtime/MissionSystem.cs, Expansions/Missions/MissionsUtils.cs, Contracts/ContractSystem.cs:1213-1330, CelestialBody.cs:763).

    python -I core/tools/wp54d/ref54d.py > core/tests/data/wp54d_reference.json

The missions, game trees, camera scripts and placement matrices are SYNTHETIC (the stock mission files of the repository are empty). The KSC
spawn point poses are computed from game data: core/data/scenery/scenery_colliders.json (WP-12c extraction of the PQSCity hierarchy) and
core/tests/data/wp42_reference.json (the independent PQSCity.Orientate reference: KSC local position / rotation).
"""
import json
import math
import os
import random
import struct
import sys

CORE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCENERY = os.path.join(CORE, "data", "scenery", "scenery_colliders.json")
WP42 = os.path.join(CORE, "tests", "data", "wp42_reference.json")
RNG = random.Random(5404)
R = 600000.0


def f32(v):
    return struct.unpack("f", struct.pack("f", v))[0]


def latlonalt(p, radius):
    """CelestialBody.GetLatLonAlt with an identity body frame at the origin: WorldToLocal(p.xzy) = (x, z, y)."""
    r = (p[0], p[2], p[1])
    m = math.sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2])
    if m == 0.0:
        return 0.0, 0.0, -radius
    u = (r[0] / m, r[1] / m, r[2] / m)
    return math.asin(u[2]) * (180.0 / math.pi), math.atan2(u[1], u[0]) * (180.0 / math.pi), m - radius


# ---- MissionsUtils.GetFacilityLimit (MissionsUtils.cs:177) --------------------------------------------------------------------------
FACILITY_PARAMS = [("ResearchAndDevelopment", "RD"), ("AstronautComplex", "AC"), ("Runway", "Runway"), ("LaunchPad", "Launchpad"),
                   ("Administration", "Admin"), ("TrackingStation", "TS"), ("SpaceplaneHangar", "SPH"), ("MissionControl", "MC"),
                   ("VehicleAssemblyBuilding", "VAB")]


def facility_cases():
    out = []
    names = [n for n, _ in FACILITY_PARAMS] + ["Runway27", "Island_Airfield", "launchpad", "", "Woomerang_Launch_Site"]
    for i in range(60):
        values = {k: RNG.randint(1, 7) for _, k in FACILITY_PARAMS}
        name = names[i % len(names)]
        default = RNG.randint(1, 5)
        member = dict(FACILITY_PARAMS).get(name)
        out.append({"name": name, "default": default, "values": values, "expect": values[member] if member else default})
    return out


# ---- camera locks (MissionSystem.cs:1717-1807) ------------------------------------------------------------------------------------
NOCHANGE_M, FLIGHT, IVA = 0, 1, 2  # MissionCameraModeOptions
NOCHANGE_L, ALLOWMAP, DISABLEMAP, UNLOCK = 0, 1, 2, 3  # MissionCameraLockOptions
CM_FLIGHT, CM_MAP, CM_EXTERNAL, CM_IVA, CM_INTERNAL = 0, 1, 2, 3, 4


class Cameras:
    def __init__(self):
        self.lock_mode, self.lock_options = NOCHANGE_M, UNLOCK
        self.missions = [[FLIGHT, UNLOCK], [FLIGHT, UNLOCK]]  # Mission.cameraLockMode / Options
        self.camera = CM_FLIGHT
        self.calls = []

    def update(self, mission, mode, lock):
        for i in range(len(self.missions)):
            if mission is not None and i != mission:
                if lock != 0:
                    self.missions[mission][1] = NOCHANGE_L
                if mode != 0:
                    self.missions[mission][0] = NOCHANGE_M
        if lock != 0:
            self.lock_options = lock
        if mode != 0:
            self.lock_mode = mode
        elif self.lock_options in (ALLOWMAP, DISABLEMAP) and self.camera is not None:
            if self.camera == CM_FLIGHT:
                self.lock_mode = FLIGHT
                if mission is not None:
                    self.missions[mission][0] = FLIGHT
            elif self.camera in (CM_IVA, CM_INTERNAL):
                self.lock_mode = IVA
                if mission is not None:
                    self.missions[mission][0] = FLIGHT

    def allow(self, cm):
        unlocked = self.lock_options in (NOCHANGE_L, UNLOCK)
        if cm == CM_FLIGHT:
            return unlocked or self.lock_mode == FLIGHT
        if cm == CM_MAP:
            return self.lock_options != DISABLEMAP
        if cm in (CM_IVA, CM_INTERNAL):
            return unlocked or self.lock_mode == IVA
        return False

    def clear(self):
        self.lock_mode, self.lock_options = NOCHANGE_M, NOCHANGE_L
        self.update(None, NOCHANGE_M, NOCHANGE_L)

    def enforce(self):
        if self.camera is None or (self.lock_options == ALLOWMAP and self.camera == CM_MAP):
            return
        want = {FLIGHT: CM_FLIGHT, IVA: CM_IVA}.get(self.lock_mode)
        if want is None:
            return
        if self.camera != want:
            self.calls.append(want)
            self.camera = want  # the host's SetCameraMode
        elif self.lock_options == UNLOCK:
            self.clear()


def camera_cases():
    out = []
    for _ in range(40):
        c = Cameras()
        steps = []
        for _ in range(25):
            kind = RNG.choice(["set", "set", "camera", "enforce"])
            step = {"op": kind}
            if kind == "set":
                m = RNG.choice([None, 0, 1])
                mode, lock = RNG.randint(0, 2), RNG.randint(0, 3)
                step.update({"mission": -1 if m is None else m, "mode": mode, "lock": lock})
                c.update(m, mode, lock)
            elif kind == "camera":
                cm = RNG.choice([None, 0, 1, 2, 3, 4])
                c.camera = cm
                step["camera"] = -1 if cm is None else cm
            else:
                c.enforce()
            step["state"] = [c.lock_mode, c.lock_options, c.missions[0][0], c.missions[0][1], c.missions[1][0], c.missions[1][1]]
            step["allow"] = [int(c.allow(k)) for k in range(5)]
            step["calls"] = list(c.calls)
            step["camera_after"] = -1 if c.camera is None else c.camera
            steps.append(step)
        out.append(steps)
    return out


# ---- OnLoadRoutine's TryGetEnum (ConfigNode.cs:4298: Enum.IsDefined on the string: member names only) ------------------------------
LOCK_NAMES = ["NoChange", "LockAllowMap", "LockDisableMap", "Unlock"]
MODE_NAMES = ["NoChange", "Flight", "IVA"]


def onload_cases():
    words = LOCK_NAMES + MODE_NAMES + ["1", "3", "unlock", "Flight, IVA", "", " Unlock", None]
    out = []
    for a in words:
        for b in [None, "IVA", "Flight", "2", "iva", "LockAllowMap"]:
            out.append({"options": a, "mode": b,
                        "expect": [LOCK_NAMES.index(a) if a in LOCK_NAMES else 0, MODE_NAMES.index(b) if b in MODE_NAMES else 0]})
    return out


# ---- extractmissionNode (MissionSystem.cs:228) --------------------------------------------------------------------------------------
def node(name, values=(), nodes=()):
    return {"name": name, "values": [list(v) for v in values], "nodes": list(nodes)}


def extract_cases():
    out = []
    marker = [0]

    def mission(name="MISSION"):
        marker[0] += 1
        return node(name, [("marker", str(marker[0]))])

    def scenario(kind):
        values = [("name", kind)] if kind else []
        subs = []
        if RNG.random() < 0.7:
            subs.append(node("MISSIONS", nodes=[mission() for _ in range(RNG.randint(0, 2))]))
        return node("SCENARIO", values, subs)

    for _ in range(80):
        scenarios = [scenario(RNG.choice(["MissionSystem", "Funding", None, "MissionSystem"])) for _ in range(RNG.randint(0, 4))]
        extra = [mission("MISSIONTOSTART")] if RNG.random() < 0.4 else []
        top = node("root", nodes=[node("GAME" if RNG.random() < 0.9 else "OTHER", nodes=scenarios + extra)])
        # the C#
        found = None
        for g in top["nodes"]:
            if g["name"] != "GAME":
                continue
            for s in [n for n in g["nodes"] if n["name"] == "SCENARIO"]:
                value = dict((k, v) for k, v in s["values"]).get("name", "")
                ms = [n for n in s["nodes"] if n["name"] == "MISSIONS"]
                if value == "MissionSystem" and ms:
                    inner = [n for n in ms[0]["nodes"] if n["name"] == "MISSION"]
                    if inner:
                        found = inner[0]
                        break
            if found is None:
                to_start = [n for n in g["nodes"] if n["name"] == "MISSIONTOSTART"]
                if to_start:
                    found = to_start[0]
            break
        out.append({"tree": top, "expect": None if found is None else found["values"][0][1]})
    return out


# ---- ValidateCrewAssignments without a craft (MissionSystem.cs:1378) --------------------------------------------------------------
def crew_cases():
    names = ["Jebediah Kerman", "Bill Kerman", "Bob Kerman", "Valentina Kerman", "Gus Kerman", "Nobody Kerman"]
    out = []
    for _ in range(30):
        initial = {n: RNG.randint(0, 3) for n in names[:5]}  # ProtoCrewMember.RosterStatus
        vessels = [[[RNG.choice(names) for _ in range(RNG.randint(0, 3))] for _ in range(RNG.randint(0, 2))] for _ in range(RNG.randint(1, 3))]
        status = dict(initial)
        for v in vessels:  # no craft for the vessel id: everybody listed -> Available, then vesselCrew is cleared
            for part in v:
                for n in part:
                    if n in status:
                        status[n] = 0
        out.append({"initial": initial, "vessels": vessels, "expect": status})
    return out


# ---- onVesselLoaded (MissionSystem.cs:1595); DiscoveryLevels.Owned = -1, None = 0 ----------------------------------------------------
def discovery_cases():
    out = []
    for eva in (False, True):
        for loaded in (False, True):
            for level in (-1, 0, 1, 7, 29):
                for state in (None, -1, 0, 1, 29):
                    e_level, e_state = level, state
                    if eva and level != -1:
                        if loaded:
                            e_level = -1
                        else:
                            if (0 if state is None else state) != -1:
                                e_state = -1
                    out.append({"eva": eva, "loaded": loaded, "level": level, "state": state, "expectLevel": e_level, "expectState": e_state})
    return out


# ---- PRELAUNCH placement (ContractSystem.cs:1264-1360) --------------------------------------------------------------------------------
def magnitude_f(v):
    """Vector3.magnitude: float sum, then Math.Sqrt as float."""
    s = f32(f32(f32(v[0] * v[0]) + f32(v[1] * v[1])) + f32(v[2] * v[2]))
    return f32(math.sqrt(s))


def place(case, city):
    res = {"error": None, "lat": 0.0, "lon": 0.0, "alt": 0.0, "set": False, "pos": [0.0, 0.0, 0.0]}
    kind = case["kind"]
    if kind == "none":
        res["error"] = "site"
        return res
    if kind == "nocity":
        res["error"] = "city"
        return res
    if not case["spawnPoint"]:
        res["error"] = "spawnPoint"
        return res
    if not case["transform"]:
        return res
    pose = case["pose"]
    num = magnitude_f(pose["position"])
    far = num > 10000.0
    body = case["bodyPos"]
    if far:
        res["set"] = True
        res["pos"] = [body[i] + city["planetRel"][i] + pose["local"][i] for i in range(3)]
    if kind == "facility":
        if case["latlonaltSet"]:
            la, lo, al = latlonalt([case["spawnWorld"][i] - body[i] for i in range(3)], R)
            res["lat"], res["lon"], res["alt"] = f32(la), f32(lo), f32(al)
        else:
            res["alt"] = latlonalt([res["pos"][i] - body[i] for i in range(3)], R)[2]
        return res
    sp = case["sp"]
    if sp is not None:
        res["lat"], res["lon"] = f32(sp[0]), f32(sp[1])
        if far:
            res["alt"] = f32(sp[2])
    else:
        res["lat"], res["lon"] = f32(city["lat"]), f32(city["lon"])
        if far:
            res["alt"] = f32(city["alt"])
    return res


def placement_cases():
    rows = json.load(open(WP42))["cities"]
    ksc = next(r for r in rows if r["body"] == "Kerbin" and r["name"] == "KSC")
    crater = next(r for r in rows if r["body"] == "Kerbin" and r["name"] == "Crater_Launch_Site")
    cities = {
        "facility": {"planetRel": ksc["local"], "lat": ksc["lat"], "lon": ksc["lon"], "alt": ksc["alt"]},
        "city": {"planetRel": ksc["local"], "lat": ksc["lat"], "lon": ksc["lon"], "alt": ksc["alt"]},
        "city2": dict(zip(("lat", "lon", "alt"), latlonalt(crater["local"], R)), planetRel=crater["local"]),  # Orientate ends with LatLonAlt
    }
    out = []
    kinds = ["facility"] * 40 + ["city"] * 30 + ["city2"] * 30 + ["none", "nocity"] * 2
    for kind in kinds:
        far = RNG.random() < 0.7
        scale = RNG.uniform(3.0e4, 9.0e5) if far else RNG.uniform(1.0, 9000.0)
        d = [RNG.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in d))
        pos = [f32(c / n * scale) for c in d]
        case = {
            "kind": kind,
            "spawnPoint": RNG.random() > 0.06,
            "transform": RNG.random() > 0.1,
            "pose": {"position": pos, "local": [f32(RNG.uniform(-50, 50)) for _ in range(3)]},
            "bodyPos": RNG.choice([[0.0, 0.0, 0.0], [1500.25, -20.5, 333.0]]),
            # the facility's spawn point world position as facilityTransform.Find returns it (the KSC area)
            "spawnWorld": [ksc["local"][i] + f32(RNG.uniform(-2000, 2000)) for i in range(3)],
            "latlonaltSet": RNG.random() > 0.25,
            "sp": [RNG.uniform(-89, 89), RNG.uniform(-180, 180), RNG.uniform(0, 5000)] if RNG.random() > 0.4 else None,
        }
        case["expect"] = place(case, cities.get(kind, cities["city"]))
        out.append(case)
    return out


# ---- the KSC spawn points from the game's scenery data --------------------------------------------------------------------------------
def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def qrot(q, v):
    x, y, z, w = q
    t = (2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0]))
    return (v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0])


def city_pose(objects, index):
    chain = []
    while index > 0:  # object 0 is the city root (the city frame)
        chain.append(objects[index])
        index = objects[index]["parent"]
    pos, rot, scale = (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), (1.0, 1.0, 1.0)
    for o in reversed(chain):
        p = qrot(rot, tuple(scale[i] * o["position"][i] for i in range(3)))
        pos = tuple(pos[i] + p[i] for i in range(3))
        rot = qmul(rot, tuple(o["rotation"]))
        scale = tuple(scale[i] * o["scale"][i] for i in range(3))
    return pos, rot


def ksc_cases():
    scenery = json.load(open(SCENERY))
    ksc = next(c for c in scenery["cities"] if c["name"] == "Kerbin/KSC")
    row = next(r for r in json.load(open(WP42))["cities"] if r["body"] == "Kerbin" and r["name"] == "KSC")
    cpos, crot = row["local"], tuple(row["rotation_double"])
    out = []
    for site, path, limit_member in (("LaunchPad", "KSC/SpaceCenter/LaunchPad/Facility/LaunchPad_spawn", "Launchpad"),
                                     ("Runway", "KSC/SpaceCenter/Runway/Facility/End09/SpawnPoint", "Runway")):
        indices = [i for i, o in enumerate(ksc["objects"]) if o["path"] == path]
        assert len(indices) == 3, (path, indices)  # one object per facility level, in document order
        for level, index in enumerate(indices):
            p, q = city_pose(ksc["objects"], index)
            body_local = tuple(cpos[i] + qrot(crot, p)[i] for i in range(3))
            la, lo, al = latlonalt(body_local, R)
            out.append({"site": site, "member": limit_member, "limit": level + 1, "object": index, "lat": la, "lon": lo, "alt": al,
                        "cityPosition": list(p), "localPosition": ksc["objects"][index]["position"], "rotation": list(qmul(crot, q))})
    return out


# ---- ORBITING vessels (MissionOrbit.cs:218 RelativeOrbit, MissionSystem.cs:1312 setVesselOrbitPosition) --------------------------------
KERBIN = {"mu": 3.5316e12, "radius": 600000.0, "soi": 84159286.0}  # game values; the test REQUIREs the body to have them


def kepler_position(a, e, inc, lan, argpe, mna, epoch, ut):
    """Keplerian position in the reference body's inertial frame (z = polar axis); inc / lan / argpe in degrees, mna in radians."""
    n = math.sqrt(KERBIN["mu"] / a ** 3)
    m = math.remainder(mna + n * (ut - epoch), 2.0 * math.pi)
    big_e = m if e < 0.8 else math.pi
    for _ in range(100):
        big_e -= (big_e - e * math.sin(big_e) - m) / (1.0 - e * math.cos(big_e))
    x, y = a * (math.cos(big_e) - e), a * math.sqrt(1.0 - e * e) * math.sin(big_e)
    cw, sw = math.cos(math.radians(argpe)), math.sin(math.radians(argpe))
    x, y = cw * x - sw * y, sw * x + cw * y
    ci, si = math.cos(math.radians(inc)), math.sin(math.radians(inc))
    y, z = ci * y, si * y
    co, so = math.cos(math.radians(lan)), math.sin(math.radians(lan))
    return (co * x - so * y, so * x + co * y, z)


def orbit_cases():
    out = []
    for i in range(12):
        big = i % 4 == 3  # beyond 0.99 of the sphere of influence: setVesselOrbitPosition clamps the semi-major axis
        a = RNG.uniform(9.0e7, 2.0e8) if big else RNG.uniform(7.0e5, 1.2e7)
        c = {"sma": a, "ecc": RNG.uniform(0.0, 0.05 if a < 2.0e6 else 0.4), "inc": RNG.uniform(1.0, 170.0), "lan": RNG.uniform(0.0, 360.0),
             "argpe": RNG.uniform(0.0, 360.0), "mna": RNG.uniform(0.0, 6.0), "epoch": RNG.uniform(0.0, 5000.0),
             "startUT": RNG.uniform(0.0, 20000.0), "ut": RNG.uniform(0.0, 40000.0)}
        period = 2.0 * math.pi * math.sqrt(a ** 3 / KERBIN["mu"])
        mna = c["mna"] - (c["startUT"] * 360.0 / period) * (math.pi / 180.0)
        pos = kepler_position(a, c["ecc"], c["inc"], c["lan"], c["argpe"], mna, c["epoch"], c["ut"])
        r = math.sqrt(sum(v * v for v in pos))
        c["relative"] = {"mna": mna}
        c["spawned"] = {"sma": min(KERBIN["soi"] * 0.99, a), "epoch": c["ut"], "lat": math.degrees(math.asin(pos[2] / r)),
                        "lonInertial": math.degrees(math.atan2(pos[1], pos[0])), "alt": r - KERBIN["radius"], "pos": list(pos)}
        # ConstructShip: RelativeOrbit changes meanAnomalyAtEpoch on a copy without Init() (MissionOrbit.cs:223, Orbit.cs:321-332), so the
        # assembled vessel is positioned with the STORED mean anomaly; the ORBIT node is the snapshot taken at assembly (ProtoVessel.cs:163)
        raw = kepler_position(a, c["ecc"], c["inc"], c["lan"], c["argpe"], c["mna"], c["epoch"], c["ut"])
        d = math.sqrt(sum(v * v for v in raw))
        c["assembled"] = {"lat": math.degrees(math.asin(raw[2] / d)), "alt": d - KERBIN["radius"]}
        out.append(c)
    return out


# ---- LANDED placement (MissionSystem.cs:836-960) --------------------------------------------------------------------------------------
def euler(x, y, z):
    """Quaternion.Euler: z, then x, then y (degrees)."""
    def axis(i, deg):
        q = [0.0, 0.0, 0.0, math.cos(math.radians(deg) / 2)]
        q[i] = math.sin(math.radians(deg) / 2)
        return tuple(q)
    return qmul(qmul(axis(1, y), axis(0, x)), axis(2, z))


def look_rotation(f, up=(0.0, 1.0, 0.0)):
    def norm(v):
        n = math.sqrt(sum(c * c for c in v))
        return tuple(c / n for c in v)

    def cross(a, b):
        return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])

    f = norm(f)
    r = norm(cross(up, f))
    u = cross(f, r)
    m = ((r[0], u[0], f[0]), (r[1], u[1], f[1]), (r[2], u[2], f[2]))
    tr = m[0][0] + m[1][1] + m[2][2]
    if tr > 0:
        s = math.sqrt(tr + 1.0) * 2
        return ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, s / 4)
    i = max(range(3), key=lambda k: m[k][k])
    j, k = (i + 1) % 3, (i + 2) % 3
    s = math.sqrt(m[i][i] - m[j][j] - m[k][k] + 1.0) * 2
    q = [0.0, 0.0, 0.0, (m[k][j] - m[j][k]) / s]
    q[i], q[j], q[k] = s / 4, (m[j][i] + m[i][j]) / s, (m[k][i] + m[i][k]) / s
    return tuple(q)


def landed_cases():
    out = []
    for i in range(16):
        c = {"lat": RNG.uniform(-80.0, 80.0), "lon": RNG.uniform(-180.0, 180.0), "drot": RNG.uniform(0.0, 360.0),
             "height": RNG.uniform(-900.0, -1.0) if i % 3 == 0 else RNG.uniform(1.0, 3000.0), "splashed": i % 2 == 0,
             "rotation": [RNG.uniform(0.0, 360.0) for _ in range(3)], "brakes": RNG.random() > 0.5}
        alt = (KERBIN["radius"] + c["height"]) - KERBIN["radius"]
        splashed = c["splashed"]
        if splashed:
            if alt < 0.0:
                alt = 0.0
            else:
                splashed = False
        lat, lon = f32(c["lat"]), f32(c["lon"])
        la, lo = math.radians(lat), math.radians(lon + c["drot"])
        rel = [(KERBIN["radius"] + alt) * v for v in (math.cos(la) * math.cos(lo), math.sin(la), math.cos(la) * math.sin(lo))]
        q = qmul(qmul(look_rotation(rel), euler(*[f32(v) for v in c["rotation"]])), euler(-90.0, -90.0, -90.0))  # the craft is a VAB craft
        c["expect"] = {"lat": lat, "lon": lon, "alt": alt, "splashed": splashed, "rel": rel, "quat": list(q)}
        out.append(c)
    return out


# ---- SetupFlight's vessel loop (MissionSystem.cs:679-807) ------------------------------------------------------------------------------
def flight_cases():
    scripts = []
    fixed = [[(False, True, False)], [(False, True, False), (False, True, False)], [(True, False, False), (False, True, False)]]
    for i in range(14):
        if i < len(fixed):
            vessels = [{"ok": ok, "ready": r, "launched": l} for ok, r, l in [(a, b, c) for a, b, c in fixed[i]]]
        else:
            vessels = [{"ok": RNG.random() > 0.3, "ready": RNG.random() > 0.25, "launched": RNG.random() > 0.85} for _ in range(RNG.randint(1, 4))]
        scripts.append({"vessels": vessels, "start": RNG.randrange(len(vessels)), "flags": RNG.randint(0, 2), "trackingStation": i % 6 == 5,
                        "startUT": float(RNG.randint(0, 100000))})
    for c in scripts:
        names, start_index, failed, remaining = [], 0, False, []
        for n, v in enumerate(c["vessels"]):
            if (v["ready"] and not v["launched"]) or c["trackingStation"]:
                if v["ok"]:
                    if n == c["start"]:
                        start_index = len(names)
                    names.append("Vessel %d" % n)
                else:
                    failed = True
            elif not v["launched"]:
                remaining.append("Vessel %d" % n)
        if failed and not names:
            c["expect"] = {"failed": True}
            continue
        c["expect"] = {"failed": False, "activeVessel": start_index, "vessels": names, "flags": c["flags"], "remaining": remaining}
    return scripts


# ---- SetupCraftSaveFiles (MissionSystem.cs:558-615) and CreateCheckpoint's file names (MissionSystem.cs:1509) --------------------------
def craft_copy_case():
    inputs = ["Ships/VAB/a.craft", "Ships/VAB/B.CRAFT", "Ships/VAB/notes.txt", "Ships/SPH/plane.craft", "Ships/SPH/plane.loadmeta",
              "Ships/other.craft", "Banners/Menu/default.png", "Banners/Success/default.png", "Banners/Fail/unused.png"]
    files = [p for p in inputs if p.startswith(("Ships/VAB/", "Ships/SPH/")) and p.lower().endswith(".craft")]
    # every MEBannerType gets a folder; only the banner the mission names (default.png of its type) is copied when it exists
    files += [p for p in inputs if p.startswith("Banners/") and p.endswith("/default.png")]
    return {"inputs": inputs, "files": sorted(files), "dirs": ["Banners/Fail", "Banners/Menu", "Banners/Success", "Ships/SPH", "Ships/VAB"]}


def checkpoint_cases():
    out = []
    for _ in range(12):
        guid = "%08x-%04x-%04x-%04x-%012x" % (RNG.getrandbits(32), RNG.getrandbits(16), RNG.getrandbits(16), RNG.getrandbits(16), RNG.getrandbits(48))
        ut = RNG.uniform(0.0, 1.0e6)
        stamp = RNG.random() > 0.4
        out.append({"id": guid, "ut": ut, "stamp": stamp, "name": "checkpoint_%s" % guid + ("_%.2f" % ut if stamp else "")})
    return out


json.dump({
    "comment": "generated by core/tools/wp54d/ref54d.py (from the C# only); synthetic scenarios except 'ksc' (game scenery data)",
    "facility": facility_cases(), "camera": camera_cases(), "onload": onload_cases(), "extract": extract_cases(), "crew": crew_cases(),
    "discovery": discovery_cases(), "placement": placement_cases(), "ksc": ksc_cases(),
    "orbit": orbit_cases(), "landed": landed_cases(), "flight": flight_cases(), "craftCopy": craft_copy_case(), "checkpoint": checkpoint_cases(),
}, sys.stdout, separators=(",", ":"))
sys.stdout.write("\n")
