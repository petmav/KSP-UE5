"""WP-UE-04 reference: the flight HUD and map view-models, written from the decompiled C# (independent of kspcore).

    python -I core/tools/wpue04/hud_reference.py            writes core/tests/data/wpue04_reference.json

Ported here a second time, from the same C# (cites per function): NavBall.Update / DrawOrbitalCues / SetVectorAlphaTint
(KSP/UI/Screens/Flight/NavBall.cs:93-238), the maneuver marker of NavBallBurnVector (NavBallBurnVector.cs:173-324), SpeedDisplay
(SpeedDisplay.cs:48-79), Tumbler / uGUITumblerObject (KSP/UI/Screens/Tumbler.cs, uGUITumblerObject.cs), AltitudeTumbler's value
(AltitudeTumbler.cs:102-167), VerticalSpeedGauge (VerticalSpeedGauge.cs:107), and the numeric / text part of OrbitRendererBase
(OrbitRendererBase.cs:276-310, :858-905; ScaledSpace.cs:28, :139).

INPUTS. Every input number is a value recorded in the running game (no value is made up here):
  * attitude / camera quaternions: the result quaternions of the CAPTURE-SPEC C3 rows Quaternion.Euler, LookRotation(fwd, up),
    AngleAxis, FromToRotation (harness/captures/out/math_shim_native.json), cycled over the states;
  * vessel position relative to the main body, orbital velocity, orbit elements, Planetarium.Zup: the C8 on-rails samples of the six
    probes (harness/captures/out2/orbit_rails_ingame.json, every 5th sample);
  * surface velocities and the vessel's offset from the world origin: the 20 C10 ascent states (out2/aero_forces_vessel.json:
    srf_velocity, ref_up);
  * altitude streams and frame times: the C6 thermal run (out2/thermal_step.json: altitude, fixedDeltaTime); vertical speed streams:
    the C8 velocity components;
  * body radii: harness/golden/body_catalog/body_catalog.json.
How they are COMBINED into one navball state (which quaternion goes with which position, which flags are set) is a fixed rule in
navball_states() below: the combinations are synthetic, the numbers are not. The C++ test reads the inputs from the JSON, so the rule
lives in one place.
"""
import hashlib
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hud_ref_math as M  # noqa: E402

ROOT = M.ROOT
CAP = os.path.join(ROOT, "harness", "captures")
SOURCES = {
    "c3": os.path.join(CAP, "out", "math_shim_native.json"),
    "c8": os.path.join(CAP, "out2", "orbit_rails_ingame.json"),
    "c10": os.path.join(CAP, "out2", "aero_forces_vessel.json"),
    "c6": os.path.join(CAP, "out2", "thermal_step.json"),
    "bodies": os.path.join(ROOT, "harness", "golden", "body_catalog", "body_catalog.json"),
    "dictionary": os.path.join(ROOT, "core", "testdata", "GameData-mirror", "GameData", "Squad", "Localization", "dictionary.cfg"),
}

F, D = M.fhex, M.dhex


def table(path, name):
    d = json.load(open(path, encoding="utf-8"))
    t = [t for t in d["tables"] if t["name"] == name][0]
    cols = [c["name"] for c in t["columns"]]
    return [dict(zip(cols, r)) for r in t["rows"]]


def hx(r, k):
    return M.from_dhex(r[k + "_hex"])


def hxf(r, k):
    return M.from_fhex(r[k + "_hex"])


def fv(v):
    return [F(c) for c in v]


def dv(v):
    return [D(c) for c in v]


def fq(q):
    return [F(c) for c in q]


# ======================================================================================================================
# NavBall (NavBall.cs) and the maneuver marker (NavBallBurnVector.cs)
# ======================================================================================================================
class Marker:
    def __init__(self):
        self.active = False
        self.pos = M.ZERO
        self.opacity = 0.0

    def out(self):
        return {"active": self.active, "pos": fv(self.pos), "opacity": F(self.opacity)}


def alpha_tint(v):  # NavBall.cs:178 SetVectorAlphaTint
    num = M.clamp01(M.v_dot(M.v_normalize(v), M.FORWARD))
    num2 = M.v_dot(M.v_normalize(v), M.UP)
    num3 = num
    if num2 >= M.f32(0.65):
        num3 = M.f32(num3 * M.clamp01(M.inverse_lerp(M.f32(0.9), M.f32(0.65), num2)))
    elif num2 <= M.f32(-0.75):
        num3 = M.f32(num3 * M.clamp01(M.inverse_lerp(M.f32(-0.95), M.f32(-0.75), num2)))
    return num3


class NavBall:
    NAMES = ("prograde", "retrograde", "normal", "antiNormal", "radialIn", "radialOut", "progradeWaypoint", "retrogradeWaypoint")

    def __init__(self):
        # serialized fields of the NavBall behaviour (not the C# initialisers), extracted from the game's UI prefab:
        # KSP_x64_Data/sharedassets7.assets, root NavBallController (pathID 699), by the asset extraction into ui/flight_hud.json
        self.scale = 112.0
        self.cutoff = M.f32(2.0)
        self.threshold = M.f32(0.1)
        self.offset_euler = (90.0, 0.0, 0.0)
        self.m = {n: Marker() for n in self.NAMES}
        self.attitude = M.IDENT
        self.relative = M.IDENT
        self.offset = M.IDENT
        self.display_velocity = M.ZERO
        self.initial_heading_set = False
        self.heading = ""

    def update(self, s):  # NavBall.cs:93
        if not s["ready"]:
            return
        self.offset = M.nq_euler((0.0, 0.0, 0.0) if s["isEVA"] else self.offset_euler)
        if s["isEVA"] and not s["mapIsEnabled"] and s["hasFlightCamera"]:
            hdg = M.nq_angle_axis(M.f32(s["camHdg"] * M.f32(57.29578)), M.UP)
            pitch = M.nq_angle_axis(M.f32(s["camPitch"] * M.f32(57.29578)), M.RIGHT)
            self.attitude = M.nq_inverse(M.q_mul(M.q_mul(s["cameraReferenceFrame"], hdg), pitch))
        else:
            self.attitude = M.q_mul(self.offset, M.nq_inverse(s["targetRotation"]))
        tp = s["targetPosition"]
        # (Vector3d)body.position + (Vector3d)up * Radius - target.position (Vector3 widened)
        north = M.d_sub(M.d_add(s["bodyPosition"], M.d_mul(s["bodyUp"], s["bodyRadius"])), tp)
        up = M.to_f(M.d_normalized(M.d_sub(tp, s["bodyPosition"])))
        fwd = M.v_normalize(M.v_project_on_plane(M.to_f(north), up))
        self.relative = M.q_mul(self.attitude, M.nq_look_rotation(fwd, up))
        mode = s["speedMode"]
        self.display_velocity = M.to_f((s["obtVelocity"], s["srfVelocity"], s["tgtVelocity"])[mode])
        m = self.m
        if s["isEVA"] and (s["landedOrSplashed"] or (s["heightFromTerrain"] >= 0.0 and s["heightFromTerrain"] <= 1.0)):
            for n in self.NAMES:
                m[n].active = False
        else:
            self.draw_orbital_cues(s, mode == 0)
            speed = M.v_mag(self.display_velocity)
            if speed == 0.0:
                speed = M.f32(1e-06)
            vdir = M.v_div(self.display_velocity, speed)
            m["prograde"].active = speed > self.threshold and m["prograde"].pos[2] >= self.cutoff
            m["prograde"].pos = M.q_rot(self.attitude, M.v_mul(vdir, self.scale))
            m["retrograde"].active = speed > self.threshold and m["retrograde"].pos[2] > self.cutoff
            m["retrograde"].pos = M.q_rot(self.attitude, M.v_mul(M.v_neg(vdir), self.scale))
            m["progradeWaypoint"].active = s["hasVesselTargetTransform"] and m["progradeWaypoint"].pos[2] >= self.cutoff
            if M.v_neq(s["vesselTargetDirection"], M.ZERO):
                m["progradeWaypoint"].pos = M.v_mul(M.q_rot(self.attitude, s["vesselTargetDirection"]), self.scale)
            m["retrogradeWaypoint"].active = s["hasVesselTargetTransform"] and m["retrogradeWaypoint"].pos[2] > self.cutoff
            if M.v_neq(s["vesselTargetDirection"], M.ZERO):
                m["retrogradeWaypoint"].pos = M.v_mul(M.q_rot(self.attitude, M.v_neg(s["vesselTargetDirection"])), self.scale)
            for n in ("prograde", "retrograde", "progradeWaypoint", "retrogradeWaypoint"):
                m[n].opacity = alpha_tint(m[n].pos)

        def heading():
            return M.fmt_custom(M.nq_euler_angles(M.nq_inverse(self.relative))[1], "000", is_float=True) + "\u00b0"

        if s["prelaunch"]:
            if s["ctrlPitch"] != 0.0 or s["ctrlYaw"] != 0.0 or s["ctrlRoll"] != 0.0 or not self.initial_heading_set:
                self.heading = heading()
                self.initial_heading_set = True
        else:
            self.heading = heading()
            self.initial_heading_set = True

    def draw_orbital_cues(self, s, draw):  # NavBall.cs:194
        m = self.m
        if s["hasOrbit"] and draw:
            com = s["CoM"]
            obt = M.to_f(s["orbitVel"])
            cb = M.to_f(s["mainBodyPosition"])
            radial = M.v_normalize(M.v_project_on_plane(M.v_normalize(M.v_sub(com, cb)), obt))
            normal = M.v_cross(radial, M.v_normalize(obt))
            radial = M.v_mul(M.q_rot(self.attitude, radial), self.scale)
            normal = M.v_mul(M.q_rot(self.attitude, normal), self.scale)
            m["antiNormal"].active = normal[2] > self.cutoff
            m["normal"].active = normal[2] < 0.0 - self.cutoff
            m["antiNormal"].pos = normal
            m["normal"].pos = M.v_neg(normal)
            m["antiNormal"].opacity = alpha_tint(m["antiNormal"].pos)
            m["normal"].opacity = alpha_tint(m["normal"].pos)
            m["radialIn"].active = radial[2] < 0.0 - self.cutoff
            m["radialOut"].active = radial[2] > self.cutoff
            m["radialIn"].pos = M.v_neg(radial)
            m["radialOut"].pos = radial
            m["radialIn"].opacity = alpha_tint(m["radialIn"].pos)
            m["radialOut"].opacity = alpha_tint(m["radialOut"].pos)
        else:
            for n in ("radialIn", "radialOut", "normal", "antiNormal"):
                m[n].active = False

    def out(self):
        o = {"rotation": fq(self.relative), "attitude": fq(self.attitude), "offset": fq(self.offset), "heading": self.heading}
        for n in self.NAMES:
            o[n] = self.m[n].out()
        return o


class BurnVector:  # NavBallBurnVector.cs (the maneuver marker part)
    def __init__(self):
        self.gauge = False
        self.vec = Marker()
        self.arrow_active = False
        self.arrow_pos = M.ZERO
        self.arrow_rot = M.IDENT
        self.direction = M.ZERO
        self.dv = 0.0
        self.readout = ""

    def late_update(self, s, nb):  # :173
        if not s["ready"]:
            return
        if s["hasManeuverNode"] and s["navBallExpanded"]:
            if not self.gauge:
                self.vec.active = True
                self.gauge = True
            self.direction = M.to_f(s["burnVector"])
            self.dv = M.v_mag(self.direction)
            self.update_vectors(nb)
            self.readout = M.loc("#autoLOC_460807", M.fmt_custom(self.dv, "0.0"))
        elif self.gauge:
            self.vec.active = False
            self.arrow_active = False
            self.gauge = False

    def update_vectors(self, nb):  # :282
        self.vec.pos = M.q_rot(nb.attitude, M.v_mul(M.v_normalize(self.direction), nb.scale))
        if M.v_mag(self.direction) > nb.threshold and self.vec.pos[2] >= nb.cutoff:
            self.vec.active = True
            self.arrow_active = False
            return
        self.vec.active = False
        self.arrow_active = True
        lp = self.vec.pos
        lp2 = M.v_sub(lp, M.v_mul(M.FORWARD, M.v_dot(lp, M.FORWARD)))
        lp2 = M.v_normalize(lp2)
        lp2 = M.v_mul(lp2, M.f32(nb.scale * M.f32(0.6)))
        self.arrow_pos = lp2
        sq = M.f32(math.sqrt(M.f32(lp2[0] * lp2[0] + lp2[1] * lp2[1])))
        ratio = M.f32(lp2[0] / sq) if sq != 0.0 else (float("nan") if lp2[0] == 0.0 else math.copysign(M.INF, lp2[0]))
        ac = M.f32(M.crt_acos(ratio)) if -1.0 <= ratio <= 1.0 else float("nan")
        num = M.f32(M.f32(57.29578) * ac)
        if lp2[1] < 0.0:
            num = M.f32(num + 2.0 * (180.0 - num))
        if num != num:
            num = 0.0
        self.arrow_rot = M.nq_euler((M.f32(num + 90.0), 270.0, 90.0))

    def out(self):
        return {"gauge": self.gauge, "vec": {"active": self.vec.active, "pos": fv(self.vec.pos)}, "arrowActive": self.arrow_active,
                "arrowPos": fv(self.arrow_pos), "arrowRot": fq(self.arrow_rot), "dv": D(self.dv), "readout": self.readout}


SPEED_TITLES = ("#autoLOC_7001217", "#autoLOC_7001218", "#autoLOC_7001219")  # FlightGlobals.cs:14-19 Description
SPEED_ALIGN = ("MidlineRight", "MidlineLeft", "Midline")  # SpeedDisplay.cs:64


def speed_text(display_speed):  # SpeedDisplay.cs:48
    value = M.math_round_digits(display_speed * 1.0, 1)
    return M.fmt_custom(value, "0.0") + M.loc("#autoLOC_180095")


def navball_states():
    """the fixed combination rule (see the module docstring); yields runs of states (one run per C8 probe)"""
    quats = M.c3_quaternions()
    eul = M.c3_euler_args()
    c10 = table(SOURCES["c10"], "states")
    c10v = [((hx(r, "srf_velocity_x"), hx(r, "srf_velocity_y"), hx(r, "srf_velocity_z")),
             (hxf(r, "ref_up_x"), hxf(r, "ref_up_y"), hxf(r, "ref_up_z")), hx(r, "altitude")) for r in c10]
    samples = table(SOURCES["c8"], "samples")
    frames = {r["frame"]: r for r in table(SOURCES["c8"], "frames")}
    radius = {r["name"]: r["Radius"] for r in table(SOURCES["bodies"], "bodies")}
    probes = [p for p in dict.fromkeys(r["id"] for r in samples) if not p.startswith("body:")]
    by = {}
    for r in samples:
        by.setdefault(r["id"], []).append(r)
    at = {(r["id"], r["frame"]): r for r in samples}
    runs = []
    k = 0
    for pi, pid in enumerate(probes):
        rows = by[pid][::5]
        states = []
        for j, r in enumerate(rows):
            rel = (hx(r, "world_rel_x"), hx(r, "world_rel_y"), hx(r, "world_rel_z"))
            vel = (hx(r, "vel_x"), hx(r, "vel_z"), hx(r, "vel_y"))  # orbit.vel (zup) -> world .xzy
            srf, refup, alt = c10v[k % 20]
            tp = M.to_f(c10v[(k + 3) % 20][0])  # the vessel's offset from the floating origin: a recorded vector
            body = M.d_sub(tp, rel)
            fr = frames[r["frame"]]
            bup = M.to_f((hx(fr, "Zup_Z_x"), hx(fr, "Zup_Z_z"), hx(fr, "Zup_Z_y")))
            # target: the next probe sampled in the same frame
            tgt = None
            for d in range(1, len(probes)):
                t = at.get((probes[(pi + d) % len(probes)], r["frame"]))
                if t is not None and t["ref_body"] == r["ref_body"]:
                    tgt = t
                    break
            if tgt is not None:
                tvel = (hx(tgt, "vel_x"), hx(tgt, "vel_z"), hx(tgt, "vel_y"))
                trel = (hx(tgt, "world_rel_x"), hx(tgt, "world_rel_y"), hx(tgt, "world_rel_z"))
                tgt_vel = M.d_sub(vel, tvel)
                tgt_dir = M.v_normalize(M.to_f(M.d_sub(trel, rel)))
            else:
                tgt_vel = (0.0, 0.0, 0.0)
                tgt_dir = M.ZERO
            nxt = rows[j + 1] if j + 1 < len(rows) else rows[0]
            nvel = (hx(nxt, "vel_x"), hx(nxt, "vel_z"), hx(nxt, "vel_y"))
            burn = vel if k % 10 == 0 else M.d_sub(nvel, vel)
            e = eul[k % len(eul)]
            s = {
                "ready": True,
                "targetRotation": quats[k % len(quats)],
                "targetPosition": tp,
                "bodyPosition": body,
                "bodyUp": bup,
                "bodyRadius": radius[r["ref_body"]],
                "isEVA": k % 13 == 0,
                "mapIsEnabled": k % 7 == 0,
                "hasFlightCamera": True,
                "cameraReferenceFrame": quats[(k * 5 + 3) % len(quats)],
                "camHdg": e[0],
                "camPitch": e[1],
                "speedMode": k % 3,
                "obtVelocity": vel,
                "srfVelocity": srf,
                "tgtVelocity": tgt_vel,
                "landedOrSplashed": k % 26 == 0,
                "heightFromTerrain": M.f32(alt) if k % 4 else -1.0,
                "hasOrbit": k % 17 != 0,
                "CoM": tp,
                "orbitVel": vel,
                "mainBodyPosition": body,
                "hasVesselTargetTransform": tgt is not None and (k % 3 == 2 or k % 5 == 0),
                "vesselTargetDirection": tgt_dir,
                "prelaunch": k % 11 == 0,
                "ctrlPitch": refup[0] if k % 33 == 0 else 0.0,
                "ctrlYaw": 0.0,
                "ctrlRoll": refup[2] if k % 66 == 0 else 0.0,
                "hasManeuverNode": k % 4 != 3,
                "navBallExpanded": k % 9 != 0,
                "burnVector": burn,
                "displaySpeed": M.d_mag((vel, srf, tgt_vel)[k % 3]),
            }
            states.append(s)
            k += 1
        runs.append((pid, states))
    return runs


def state_json(s):
    o = {}
    for key, v in s.items():
        if key in ("targetRotation", "cameraReferenceFrame"):
            o[key] = fq(v)
        elif key in ("targetPosition", "bodyUp", "CoM", "vesselTargetDirection"):
            o[key] = fv(v)
        elif key in ("bodyPosition", "obtVelocity", "srfVelocity", "tgtVelocity", "orbitVel", "mainBodyPosition", "burnVector"):
            o[key] = dv(v)
        elif key in ("bodyRadius", "displaySpeed"):
            o[key] = D(v)
        elif key in ("camHdg", "camPitch", "heightFromTerrain", "ctrlPitch", "ctrlYaw", "ctrlRoll"):
            o[key] = F(v)
        else:
            o[key] = v
    return o


def run_navball():
    out = []
    counts = {"states": 0, "markersActive": 0, "arrowStates": 0, "headings": set()}
    for pid, states in navball_states():
        nb = NavBall()
        bv = BurnVector()
        title = None
        last_mode = None
        rows = []
        for s in states:
            nb.update(s)
            bv.late_update(s, nb)
            if last_mode != s["speedMode"]:  # GameEvents.onSetSpeedMode -> SpeedDisplay.OnSetSpeedMode
                title = M.loc(SPEED_TITLES[s["speedMode"]])
                last_mode = s["speedMode"]
            o = nb.out()
            o["burn"] = bv.out()
            o["speedTitle"] = title
            o["speedAlign"] = SPEED_ALIGN[s["speedMode"]]
            o["speedText"] = speed_text(s["displaySpeed"])
            rows.append({"in": state_json(s), "out": o})
            counts["states"] += 1
            counts["markersActive"] += sum(1 for n in NavBall.NAMES if nb.m[n].active)
            counts["arrowStates"] += 1 if bv.arrow_active else 0
            counts["headings"].add(nb.heading)
        out.append({"run": pid, "states": rows})
    counts["headings"] = len(counts["headings"])
    return out, counts


# ======================================================================================================================
# Tumbler (Tumbler.cs, uGUITumblerObject.cs), AltitudeTumbler, VerticalSpeedGauge
# ======================================================================================================================
def tumble_to(o, n, tumble_down):  # Tumbler.cs:30 (Up = 0, Down = 1); uGUITumblerObject.cs:21 uses 1 = "n > N adds 360"
    n = math.floor(math.fmod(n, 10.0))
    o["tgt"] = 36.0 * n
    if tumble_down:
        if n > o["N"]:
            o["curr"] += 360.0
    else:
        if n < o["N"]:
            o["curr"] -= 360.0
    o["N"] = n


def drum_update(o, dt, sharp):  # Tumbler.cs:52 / uGUITumblerObject.cs:43
    k = M.f32(sharp * dt)
    if k > 1.0:
        o["curr"] = o["tgt"]
    else:
        o["curr"] += (o["tgt"] - o["curr"]) * k


def conv_i32(d):  # (int)d on x64
    if not (-2147483649.0 < d < 2147483648.0):
        return -2147483648
    return int(d)


class Tumbler:
    def __init__(self, digits, unit):
        self.d = [{"tgt": 0.0, "curr": 0.0, "N": 0.0, "rot": M.IDENT} for _ in range(digits)]
        self.unit = {"tgt": 0.0, "curr": 0.0, "N": 0.0, "idx": 0, "off": 0.0} if unit else None
        self.sharp = 1.0
        self.value = 0.0
        self.last_unit = 0
        self.max = M.f32(math.pow(10.0, float(digits)))  # Mathf.Pow(10f, n)
        self.negative = False

    def late_update(self, dt):  # Tumbler.cs:106
        for o in reversed(self.d):
            drum_update(o, dt, self.sharp)
            o["rot"] = M.nq_euler((M.f32(0.0 - o["curr"]), 0.0, 0.0))
        if self.unit is not None:
            u = self.unit
            drum_update(u, dt, self.sharp)
            num = math.floor(M.f32(M.f32(u["curr"]) / 36.0))
            u["idx"] = conv_i32(num)
            u["off"] = u["curr"] - M.f32(float(u["idx"]) * 36.0)

    def set_value(self, val):  # Tumbler.cs:121
        num = abs(val)
        if self.unit is not None:
            n2 = 0
            while num >= self.max:
                num /= 1000.0
                val /= 1000.0
                n2 += 1
            tumble_to(self.unit, float(n2), n2 <= self.last_unit)
            self.last_unit = n2
        if conv_i32(val) >= 0:
            self.negative = False
        else:
            self.negative = True
        for i in reversed(range(len(self.d))):
            tumble_to(self.d[i], num / math.pow(10.0, i), not (num > abs(self.value)))
        self.value = val

    def out(self):
        o = {"digits": [[D(x["tgt"]), D(x["curr"]), D(x["N"]), fq(x["rot"])] for x in self.d], "value": D(self.value),
             "negative": self.negative}
        if self.unit is not None:
            u = self.unit
            o["unit"] = [D(u["tgt"]), D(u["curr"]), D(u["N"]), u["idx"], D(u["off"])]
        return o


def run_tumblers():
    vessel = table(SOURCES["c6"], "vessel")
    alts = [hx(r, "altitude") for r in vessel]
    dts = [hxf(r, "fixedDeltaTime") for r in vessel]
    samples = table(SOURCES["c8"], "samples")
    vy = [hx(r, "vel_y") for r in samples if r["id"] == "kerbin_gto_a"]
    vx = [hx(r, "vel_x") for r in samples if r["id"] == "mun_incl_ell_a"]
    runs = []
    for digits, unit, stream, label in ((6, True, "alt", "c6 altitude"), (5, False, "alt", "c6 altitude"),
                                        (7, True, "vel", "c8 velocity"), (4, True, "vel", "c8 velocity")):
        t = Tumbler(digits, unit)
        mode = "ASL"
        steps = []
        if stream == "alt":
            n = len(alts)
            for i in range(0, n, 5):
                if i % 600 == 300:  # AltitudeTumbler.ChangeAltimeterMode
                    mode = "AGL" if mode == "ASL" else "ASL"
                asl, agl = alts[i], alts[(i + 1500) % n]
                value = agl if mode == "AGL" else asl * 1.0  # AltitudeTumbler.cs:159-165
                t.late_update(dts[i])
                t.set_value(value)
                steps.append({"dt": F(dts[i]), "asl": D(asl), "agl": D(agl), "mode": mode, "fed": D(value), "out": t.out()})
        else:
            seq = vy + vx
            for i, v in enumerate(seq):
                dt = dts[i % len(dts)]
                t.late_update(dt)
                t.set_value(v)
                steps.append({"dt": F(dt), "fed": D(v), "out": t.out()})
        runs.append({"digits": digits, "unit": unit, "source": label, "steps": steps})
    return runs


def run_vspeed():
    samples = table(SOURCES["c8"], "samples")
    seq = [hx(r, "vel_y") for r in samples if r["id"] in ("kerbin_gto_a", "kerbin_e081_sma4000km", "mun_incl_ell_a")]
    on = False
    steps = []
    for v in seq:  # VerticalSpeedGauge.cs:107
        if on:
            if v > -14.0:
                on = False
        elif v < -15.0:
            on = True
        steps.append([D(v), on])
    return steps


# ======================================================================================================================
# map view: OrbitRendererBase numbers and texts
# ======================================================================================================================
def run_map():
    samples = table(SOURCES["c8"], "samples")
    radius = {r["name"]: r["Radius"] for r in table(SOURCES["bodies"], "bodies")}
    isf = M.f32(1.0 / M.f32(6000.0))  # ScaledSpace.InverseScaleFactor
    cases = []
    by = {}
    for r in samples:
        by.setdefault(r["id"], []).append(r)
    for pid, rows in by.items():
        for r in rows[::30]:
            a, e = hx(r, "semiMajorAxis"), hx(r, "eccentricity")
            R = radius[r["ref_body"]]
            vel = (hx(r, "vel_x"), hx(r, "vel_y"), hx(r, "vel_z"))
            pos = (hx(r, "pos_x"), hx(r, "pos_y"), hx(r, "pos_z"))
            alt = M.d_mag(pos) - R  # Orbit.altitude = radius - referenceBody.Radius (Orbit.cs UpdateFromUT)
            apr = (1.0 + e) * a  # Orbit.cs:298
            per = (1.0 - e) * a  # Orbit.cs:296
            lan = hx(r, "LAN")
            m_ = M.loc("#autoLOC_7001411")
            c = {"id": pid, "frame": r["frame"], "body": r["ref_body"], "inc": D(hx(r, "inclination")), "e": D(e), "sma": D(a),
                 "LAN": D(lan), "argPe": D(hx(r, "argumentOfPeriapsis")), "mEp": D(hx(r, "meanAnomalyAtEpoch")),
                 "epoch": D(hx(r, "epoch")), "vel": dv(vel), "altitude": D(alt),
                 "ap": M.loc("#autoLOC_6002409", M.fmt_custom(apr - R, "N0"), m_),
                 "pe": M.loc("#autoLOC_6002408", M.fmt_custom(per - R, "N0"), m_),
                 "an": M.loc("#autoLOC_6002405", M.fmt_custom(lan, "0")),
                 "dn": M.loc("#autoLOC_6002406", M.fmt_custom(math.fmod(lan + 180.0, 360.0), "0")),
                 "line1": M.loc("#autoLOC_196899", M.fmt_custom(M.d_mag(vel), "0.0")),
                 "line2": M.loc("#autoLOC_196900", M.fmt_custom(alt, "N0")),
                 "apIcon": e < 1.0, "peIcon": per > R, "isf": F(isf)}
            if e < 1.0:  # OrbitRendererBase.cs:280
                n = int(math.floor(360.0 / 2.0))
                step = 2.0 * (math.pi / 180.0)
                c["Ei"] = [[i, D(float(i) * step)] for i in (0, 1, 45, 90, 179)]
                c["drawEnd"] = 181 - 1
            else:
                st = 0.0 - M.crt_acos(0.0 - 1.0 / e)
                end = M.crt_acos(0.0 - 1.0 / e)
                rng = end - st
                itv = rng / float(180 - 1)
                c["Ei"] = [[i, D(st + itv * float(i))] for i in range(180)]
                c["st"], c["end"], c["itv"] = D(st), D(end), D(itv)
                c["drawEnd"] = 181 - 2
            cases.append(c)
    return cases


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def main():
    natives = M.check_natives()
    navball, nb_counts = run_navball()
    out = {
        "about": "WP-UE-04 reference (core/tools/wpue04/hud_reference.py): independent Python port of the HUD / map view-models",
        "origin": {k: {"path": os.path.relpath(p, ROOT).replace(os.sep, "/"), "sha256": sha(p)} for k, p in SOURCES.items()},
        "libm": M.LIBM,
        "natives_vs_c3": {k: list(v) for k, v in natives.items()},
        "navball": navball,
        "navball_counts": nb_counts,
        "tumblers": run_tumblers(),
        "vspeed": run_vspeed(),
        "map": run_map(),
    }
    dst = os.path.join(ROOT, "core", "tests", "data", "wpue04_reference.json")
    with open(dst, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, separators=(",", ":"), ensure_ascii=False)
    print("libm:", M.LIBM, "natives vs C3:", natives)
    print("navball:", nb_counts, "tumbler runs:", len(out["tumblers"]), "vspeed steps:", len(out["vspeed"]), "map cases:",
          len(out["map"]))
    print("wrote", dst, os.path.getsize(dst), "bytes, sha256", sha(dst))


if __name__ == "__main__":
    main()
