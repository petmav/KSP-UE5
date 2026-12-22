"""WP-UE-04c reference: the maneuver burn read-outs (KSP/UI/Screens/Flight/NavBallBurnVector.cs), the target markers and the
reference-patch selection (OrbitTargeter.cs), the vessel type filter (MapViewFiltering.cs) and the orbit line opacity
(OrbitRendererBase.cs:351). Independent Python written from the C#: no kspcore import, never fed a C++ output.

All inputs are SCRIPTED (generated here from a fixed seed), not recorded: no capture of the flight UI exists. The Orbit and
PatchRendering answers OrbitTargeter asks for are scripted as closed forms in + - * / only (class Patch below; the C++ test builds
the same closed forms from the same parameters), so both sides see identical doubles. The stage time CalculateTimeRequiredDV
(gated elsewhere) is the closed form dv / (stage + 3) * (2 if running else 1), and every call is recorded and compared.

    python -I core/tools/wpue04/burn_target_reference.py  ->  core/tests/data/wpue04c_reference.json
"""
import hashlib
import json
import math
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hud_ref_math as M  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
DICTIONARY = os.path.join(ROOT, "core", "testdata", "GameData-mirror", "GameData", "Squad", "Localization", "dictionary.cfg")
F32_EPS_NODE = 1e-10
DBL_MAX = sys.float_info.max
f32 = M.f32
D = M.dhex
R = random.Random(20261223)


def num(value, fmt, is_float=False):
    return M.fmt_custom(value, fmt, is_float)


def trunc_div(a, b):  # C# integer division
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def trunc_mod(a, b):
    return a - b * trunc_div(a, b)


def print_time(time, values, explicit_positive):  # KSPUtil.cs:209 with KERBIN_TIME
    if math.isnan(time):
        return "NaN"
    if math.isinf(time):
        return "+Inf" if time > 0 else "-Inf"
    negative = time < 0.0
    year_len, day_len = 9201600, 21600
    years = int(time / year_len)
    time -= years * year_len
    s = int(time)
    holder = [trunc_mod(s, 60), trunc_mod(trunc_div(s, 60), 60), trunc_mod(trunc_div(s, 3600), day_len // 3600),
              trunc_div(s, day_len), years]
    units = ["#autoLOC_6002317", "#autoLOC_6002318", "#autoLOC_6002319", "#autoLOC_6002320", "#autoLOC_6002321"]
    out = "- " if negative else ("+ " if explicit_positive else "")
    for i in range(4, -1, -1):
        if holder[i] == 0:
            continue
        low = max(i - values, -1)
        for j in range(i, low, -1):
            out += str(abs(holder[j])) + M.loc(units[j])
            if j - 1 > low:
                out += ", "
        break
    return out or "0"


# ---------------------------------------------------------------------------------------------------------------- burn readouts
class Burn:  # NavBallBurnVector.cs
    def __init__(self, percentage):  # :98 Awake
        self.percent = int(round(f32(percentage * 100.0) / 10.0)) * 10  # round(): to even, as Math.Round
        self.shown = False
        self.node_changed, self.total_changed = True, False
        self.node_dv, self.total_dv = DBL_MAX, 0.0
        self.gauge, self.gauge_max = 0.0, 1.0
        self.red, self.red_value, self.red_max = False, 0.0, 1.0
        self.estimated, self.start_time, self.start_in = 0.0, 0.0, 0.0
        self.accuracy, self.enough = 0.0, False
        self.ebt = self.tdn = self.sbt = ""
        self.sbt_shown = self.before_shown = self.percent_buttons = False
        self.accept = self.dismiss = self.warp = False
        self.markers = []
        self.calls = []

    def stage_dv(self, inp, s):
        active = inp["throttle"] > 0.0 and inp["currentStage"] <= s["stage"]
        return (s["dvActual"] if active else (s["dvAsl"] if inp["atmDensity"] > 0.0 else s["dvVac"])), active

    def time_required(self, inp, i, active, dv):
        self.calls.append([i, active, M.fhex(dv)])
        return dv / (inp["stages"][i]["stage"] + 3) * (2.0 if active else 1.0)

    def late_update(self, inp):  # :173
        self.calls = []
        if not (inp["hasNode"] and inp["expanded"]):
            self.shown = self.sbt_shown = self.before_shown = self.red = False
            self.markers = []
            self.start_in = 0.0
            self.node_dv = DBL_MAX
            return False
        self.shown = True
        self.sbt_shown = self.before_shown = self.percent_buttons = inp["extended"]
        direction = [f32(c) for c in inp["burnVector"]]
        self.dv_remaining = M.v_mag(direction)
        self.gauge = f32(self.dv_remaining)
        if abs(self.node_dv - inp["nodeDeltaV"]) > F32_EPS_NODE:
            self.node_changed = True
            self.node_dv = inp["nodeDeltaV"]
            self.gauge_max = f32(self.node_dv)
            if inp["hasDeltaV"] and inp["ready"]:
                for m in self.markers:
                    m["max"] = self.gauge_max
                    m["value"] = m["max"] - (m["max"] - self.node_dv) - m["dv"]
        if inp["hasDeltaV"]:
            if inp["throttle"] > 0.0 and inp["currentStage"] <= inp["lastStage"]:
                total = inp["totalActual"]
            else:
                total = inp["totalAsl"] if inp["atmDensity"] > 0.0 else inp["totalVac"]
            if abs(self.total_dv - total) > F32_EPS_NODE:
                self.total_changed = True
                self.total_dv = total
            if not inp["running"] and inp["ready"]:
                self.estimated = self.burn_time(inp)
                self.stage_markers(inp)
        self.accuracy = f32(1.0 - self.gauge / self.gauge_max) if self.gauge_max != 0.0 else float("nan")
        self.accept = self.accuracy > f32(0.99)
        self.dismiss = not self.accept
        self.texts(inp)
        step = inp["hasSecond"] and abs(inp["now"] - inp["nodeUT"]) > abs(inp["now"] - inp["secondUT"])
        self.warp = self.start_in > inp["margin"] and inp["warpUnlocked"]
        return step

    def burn_time(self, inp):  # :444
        num_ = 0.0
        total = 0.0
        self.start_time = 0.0
        num3 = 0.0
        self.enough = False
        found = False
        num4 = 0.0
        if self.percent not in (0, 100):
            num4 = f32(f32(self.dv_remaining) * float(self.percent) / 100.0)
        else:
            found = True
        for i, s in enumerate(inp["stages"]):
            dv, active = self.stage_dv(inp, s)
            if not self.enough:
                if num_ + dv > self.dv_remaining:
                    total += self.time_required(inp, i, active, f32(f32(self.dv_remaining) - num_))
                    self.enough = True
                else:
                    num_ = f32(num_ + f32(dv))
                    total += s["burnTime"]
            if not found:
                if num3 + f32(dv) > num4:
                    self.start_time += self.time_required(inp, i, active, f32(num4 - num3))
                    found = True
                else:
                    num3 = f32(num3 + f32(dv))
                    self.start_time += s["burnTime"]
            if self.enough and found:
                break
        return total

    def stage_markers(self, inp):  # :353
        if self.node_changed or self.total_changed:
            if self.total_dv < self.node_dv:
                self.red = True
                self.red_max = f32(self.node_dv)
                self.red_value = f32(self.red_max - (self.red_max - self.gauge) - f32(self.total_dv))
            else:
                self.red = False
            self.node_changed = self.total_changed = False
        if not inp["stages"]:
            self.markers = []
            return
        left = self.dv_remaining
        cumulated = 0.0
        processed = []
        k = 0
        while not left <= 0.0 and k < len(inp["stages"]):
            s = inp["stages"][k]
            dv, _ = self.stage_dv(inp, s)
            if dv <= 0.0:
                k += 1
                continue
            left -= dv
            m = next((m for m in self.markers if m["stage"] == s["stage"]), None)
            if m is None:
                m = {"stage": s["stage"], "dv": 0.0, "value": 0.0, "max": 0.0, "label": "", "offset": False}
                self.markers.append(m)
            m["max"] = self.gauge_max
            cumulated += dv
            if abs(cumulated - m["dv"]) > F32_EPS_NODE:
                m["dv"] = cumulated
                m["value"] = f32(m["max"] - (m["max"] - self.gauge)) - cumulated
            m["label"] = str(s["stage"])
            m["offset"] = s["stage"] != inp["lowest"] and left > 0.0
            processed.append(s["stage"])
            k += 1
        self.markers = [m for m in self.markers if m["stage"] in processed]

    def texts(self, inp):  # :327
        self.ebt = "<color=#FF0000>" if inp["estimateColors"] and not self.enough else "<color=#98EE00>"
        e = self.estimated
        text = ""
        if math.isinf(e):
            text = M.loc("#autoLOC_258912")
        elif e > 1.0:
            text = print_time(e, 2, False)
        elif e < 1.0 and e > 0.0:
            text = (num(e, "0.0") if not e < 0.10000000149011612 else "0.1") + M.loc("#autoLOC_6002317")
        self.ebt += M.loc("#autoLOC_460808", text) + "</color>"
        self.tdn = M.loc("#autoLOC_460809", print_time(inp["now"] - inp["nodeUT"], 3, True))
        if self.percent == 0:
            self.start_in = inp["nodeUT"] - inp["now"]
        elif self.percent == 100:
            self.start_in = inp["nodeUT"] - inp["now"] - e
        else:
            self.start_in = inp["nodeUT"] - inp["now"] - self.start_time
        if not inp["timeColors"]:
            self.sbt = "<color=#98EE00>"
        elif self.start_in <= 0.0 and inp["throttle"] <= 0.0:
            self.sbt = "<color=#FF0000>"
        elif self.start_in > 0.0 and self.start_in < 10.0:
            self.sbt = "<color=#FF9600>"
        else:
            self.sbt = "<color=#98EE00>"
        self.sbt += M.loc("#autoLOC_8002210", print_time(self.start_in, 2, False)) + "</color>"

    def press(self, plus):  # :560 / :571
        if plus and self.percent <= 90:
            self.percent += 10
        elif not plus and self.percent > 0:
            self.percent -= 10

    def state(self, step):
        out = {"shown": self.shown, "percent": self.percent, "percentText": M.loc("#autoLOC_8002209", str(self.percent)),
               "step": step}
        if not self.shown:
            return out
        out.update({
            "gauge": M.fhex(self.gauge), "gaugeMax": M.fhex(self.gauge_max), "red": self.red, "redValue": M.fhex(self.red_value),
            "redMax": M.fhex(self.red_max), "estimated": D(self.estimated), "startTime": D(self.start_time),
            "startIn": D(self.start_in), "accuracy": M.fhex(self.accuracy), "enough": self.enough, "ebt": self.ebt, "tdn": self.tdn,
            "sbt": self.sbt, "sbtShown": self.sbt_shown, "beforeShown": self.before_shown, "buttons": self.percent_buttons,
            "accept": self.accept, "dismiss": self.dismiss, "warp": self.warp, "calls": self.calls,
            "markers": [[m["stage"], D(m["dv"]), D(m["value"]), M.fhex(m["max"]), m["label"], m["offset"]] for m in self.markers]})
        return out


def burn_runs():
    runs = []
    for run in range(24):
        percentage = f32(R.choice([0.0, 0.1, 0.3, 0.5, 0.5, 0.7, 0.9, 1.0, 0.45, 0.25]))
        burn = Burn(percentage)
        count = R.choice([0, 1, 3, 4, 6])
        stages = []
        for i in range(count):
            vac = R.choice([0.0, f32(R.uniform(5, 2500)), f32(R.uniform(5, 2500))])
            stages.append({"stage": count - 1 - i, "dvVac": vac, "dvAsl": f32(vac * 0.8), "dvActual": f32(vac * 0.9),
                           "burnTime": R.uniform(0.0, 200.0)})
        total = sum(s["dvVac"] for s in stages)
        node_dv = R.choice([R.uniform(10, 900), R.uniform(10, max(20.0, total * 1.4)), total * 0.5 + 1.0, 0.05])
        node_ut = R.uniform(1e4, 1e8)
        inp = {"ready": True, "hasNode": True, "expanded": True, "burnVector": [0.0, 0.0, 0.0], "nodeDeltaV": node_dv,
               "nodeUT": node_ut, "now": node_ut - R.choice([5000000.0, 700.0, 40.0, 4.0]), "hasSecond": False, "secondUT": 0.0,
               "hasDeltaV": True, "running": False, "totalActual": total * 0.9, "totalAsl": total * 0.8, "totalVac": total,
               "lowest": stages[-1]["stage"] if stages else 0, "stages": stages, "throttle": 0.0, "currentStage": count,
               "lastStage": count, "atmDensity": R.choice([0.0, 0.0, 0.7]), "extended": R.random() < 0.6,
               "estimateColors": R.random() < 0.8, "timeColors": R.random() < 0.8, "margin": 60.0, "warpUnlocked": True}
        axis = [R.uniform(-1, 1) for _ in range(3)]
        length = math.sqrt(sum(a * a for a in axis))
        remaining = node_dv
        frames = []
        for step in range(40):
            press = None
            if step in (8, 9, 22):
                press = R.random() < 0.5
                burn.press(press)
            if step == 12:
                inp["throttle"] = f32(R.choice([0.5, 1.0]))
                inp["currentStage"] = R.randrange(0, count + 1)
            if step == 17:
                inp["running"] = True
            if step == 19:
                inp["running"] = False
            if step == 20:  # the node is edited
                node_dv *= R.uniform(0.5, 2.0)
                remaining = node_dv
                inp["nodeDeltaV"] = node_dv
            if step == 26:
                inp["hasSecond"] = True
                inp["secondUT"] = node_ut + 100.0
            if step == 30:
                inp["expanded"] = False
            if step == 32:
                inp["expanded"] = True
            if step == 34:
                inp["ready"] = R.random() < 0.5  # VesselDeltaV.IsReady
            if step >= 36:
                inp["now"] = node_ut + R.choice([1.0, 30.0, 90.0])
            else:
                inp["now"] += R.choice([0.02, 1.0, 17.0])
            if 12 <= step:
                remaining *= R.choice([0.9, 0.6, 0.97])
            if step == 38:
                remaining = node_dv * 0.001
            inp["burnVector"] = [a / length * remaining for a in axis]
            auto = burn.late_update(inp)
            stored = {k: v for k, v in inp.items() if k != "stages"}
            for k in ("nodeDeltaV", "nodeUT", "now", "secondUT", "totalActual", "totalAsl", "totalVac", "atmDensity", "margin"):
                stored[k] = D(stored[k])
            stored["burnVector"] = [D(c) for c in inp["burnVector"]]
            stored["throttle"] = M.fhex(inp["throttle"])
            stored["press"] = press
            frames.append({"in": stored, "out": burn.state(auto)})
        runs.append({"percentage": M.fhex(percentage),
                     "stages": [{"stage": s["stage"], "dvVac": M.fhex(s["dvVac"]), "dvAsl": M.fhex(s["dvAsl"]),
                                 "dvActual": M.fhex(s["dvActual"]), "burnTime": D(s["burnTime"])} for s in stages],
                     "frames": frames})
    return runs


# ---------------------------------------------------------------------------------------------------------------- target markers
def vadd(a, b):
    return [x + y for x, y in zip(a, b)]


def vsub(a, b):
    return [x - y for x, y in zip(a, b)]


def vscale(a, s):
    return [x * s for x in a]


def ddot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def dmag(a):
    return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def dnorm(a):  # Vector3d.Normalize
    m = dmag(a)
    return [c / m for c in a] if m > 0.0 else [0.0, 0.0, 0.0]


class Patch:
    """the scripted answers of an Orbit: closed forms of the parameters"""

    def __init__(self, p):
        self.p = p

    def ta_of_vector(self, v):
        return ddot(v, self.p["taAxis"])

    def within(self, ta):
        return self.p["lo"] <= ta <= self.p["hi"]

    def dt_of_ta(self, ta):
        return ta * self.p["dtPerRad"]

    def radius(self, ta):
        return self.p["radius"] + ta * self.p["radiusPerRad"]

    def ta_at(self, ut):
        return ut * self.p["taRate"]

    def rel_pos(self, ut):
        return vadd(self.p["r0"], vscale(self.p["v0"], ut))

    def velocity(self, ut):
        return vadd(self.p["v0"], vscale(self.p["a0"], ut))

    def position(self, ut):
        return vadd(self.p["body"], self.rel_pos(ut))


def random_patch(body_id, body, start, near=None):
    def vec(scale):
        return [R.uniform(-scale, scale) for _ in range(3)]

    base = near or {"r0": vec(7e5), "v0": vec(3.0)}
    return {"bodyId": body_id, "body": body, "startUT": start, "closestUT": R.choice([0.0, start + R.uniform(1, 500)]),
            "normal": vec(1.0), "taAxis": vec(3.0), "lo": R.uniform(-3.5, -1.0), "hi": R.uniform(1.0, 6.5),
            "dtPerRad": R.uniform(-300, 900), "radius": R.uniform(7e5, 2e6), "radiusPerRad": R.uniform(-1000, 1000),
            "taRate": R.uniform(-1e-4, 1e-4), "r0": vadd(base["r0"], vec(1000.0)), "v0": vadd(base["v0"], vec(0.3)),
            "a0": vec(1e-3), "peap": R.random() < 0.8, "count": R.choice([0, 1, 2, 2]),
            "ffp": R.uniform(-3, 3), "ffs": R.uniform(-3, 3), "sfp": R.uniform(-3, 3), "sfs": R.uniform(-3, 3)}


def hexed(v):
    if isinstance(v, bool):
        return v
    if isinstance(v, float):
        return D(v)
    if isinstance(v, list):
        return [hexed(x) for x in v]
    if isinstance(v, dict):
        return {k: hexed(x) for k, x in v.items()}
    return v


def marker(kind, **kw):
    m = {"kind": kind, "pos": [0.0, 0.0, 0.0], "pos2": [0.0, 0.0, 0.0], "line": False, "separation": 0.0, "relSpeed": 0.0,
         "angle": 0.0, "ut": 0.0, "inclination": 0.0, "header": "", "line1": "", "line2": "", "line3": ""}
    m.update(kw)
    return m


def render_point(render, ta, ut):  # the scripted PatchRendering
    return vadd(vadd(render["p"], vscale(render["a"], ta)), vscale(render["b"], ut))


def scaled(p, offset):  # ScaledSpace.cs:120
    inverse = f32(1.0 / 6000.0)
    return vscale(vsub(p, offset), inverse)


def target_markers(c):
    ref, tgt, render = Patch(c["ref"]), Patch(c["target"]), c["render"]
    out = []
    same = c["ref"]["bodyId"] == c["target"]["bodyId"]
    if same:
        n1, n2 = c["ref"]["normal"], c["target"]["normal"]
        line = dnorm([n2[1] * n1[2] - n2[2] * n1[1], n2[2] * n1[0] - n2[0] * n1[2], n2[0] * n1[1] - n2[1] * n1[0]])
        dot = M.v_dot([f32(x) for x in dnorm(n2)], [f32(x) for x in dnorm(n1)])  # OrbitTargeter.cs:886 (Vector3d cast)
        inclination = M.crt_acos(dot) * 57.295780181884766
        ta1, ta2 = ref.ta_of_vector(line), tgt.ta_of_vector(line)
        opposite = (math.fmod(ta1 + math.pi, math.pi * 2.0), math.fmod(ta2 + math.pi, math.pi * 2.0))
        for kind, (a, b), ascending in ((0, (ta1, ta2), True), (1, opposite, False)):
            if not (ref.within(a) and tgt.within(b)):
                continue
            xzy = [line[0], line[2], line[1]]
            offset = vscale(dnorm(xzy), tgt.radius(b))
            body = c["target"]["body"]
            header = M.loc("#autoLOC_6002405", num(inclination, "0.0")) if ascending else \
                M.loc("#autoLOC_6002406", num(0.0 - inclination, "0.0"))
            out.append(marker(kind, pos=render_point(render, a, c["ref"]["startUT"] + ref.dt_of_ta(a)),
                              pos2=vadd(body, offset) if ascending else vsub(body, offset), line=True,
                              inclination=inclination, header=header))
    if c["vessel"] and same and c["ref"]["peap"]:
        p = c["ref"]
        count, ffp, sfp = p["count"], p["ffp"], p["sfp"]
        a = p["startUT"] + ref.dt_of_ta(ffp)
        b = p["startUT"] + ref.dt_of_ta(sfp)
        if a > b:
            a, b, ffp, sfp = b, a, sfp, ffp
        pairs = [(1, a, ffp)] + ([(2, b, sfp)] if count > 1 else [])
        for n, ut, ta in pairs:
            if not ref.within(ta):
                continue
            index = -1 if ut < c["solver"]["cut"] else (0 if ut < c["solver"]["cut2"] else 1)
            if index < 0:
                continue
            point = render_point(render, ta, ut)
            s1 = [f32(x) for x in scaled(point, c["offset"])]
            position2 = tgt.position(ut)
            s2 = scaled(position2, c["offset"])
            cb = scaled(render["cb"], c["offset"])
            angle = M.crt_acos(ddot(dnorm(vsub(s1, cb)), dnorm(vsub(s2, cb))))
            separation = dmag(vsub(ref.rel_pos(ut), tgt.rel_pos(ut))) / 1000.0
            speed = dmag(vsub(ref.velocity(ut), tgt.velocity(ut)))
            out.append(marker(2 if n == 1 else 4, pos=point, separation=separation, relSpeed=speed, angle=angle, ut=ut,
                              header=M.loc("#autoLOC_197834", str(n)), line1=M.loc("#autoLOC_197835", num(separation, "N1")),
                              line2=M.loc("#autoLOC_7001350", num(speed, "N1")) if angle < 0.1 else "",
                              line3="T " + print_time(c["now"] - ut, 3, True)))
            out.append(marker(3 if n == 1 else 5, pos=position2, pos2=c["solver"]["cbs"][index], line=True, ut=ut,
                              header=M.loc("#autoLOC_197832", str(n))))
    if c["isBody"] and not c["encounters"] and c["ref"]["closestUT"] != 0.0:
        ut = c["ref"]["closestUT"]
        separation = dmag(vsub(ref.rel_pos(ut), tgt.rel_pos(ut))) * 0.001
        out.append(marker(6, pos=render_point(render, ref.ta_at(ut), ut), separation=separation, ut=ut,
                          header=M.loc("#autoLOC_7001352"), line1=M.loc("#autoLOC_197886", num(separation, "N1")),
                          line2="T " + print_time(c["now"] - ut, 3, True)))
        out.append(marker(7, pos=tgt.position(ut), ut=ut, header=M.loc("#autoLOC_7001351")))
    return out


def target_cases():
    cases = []
    for i in range(400):
        body = [R.uniform(-1e7, 1e7) for _ in range(3)]
        start = R.uniform(1e3, 1e7)
        ref = random_patch(1, body, start)
        is_body = i % 3 == 2
        same = R.random() < 0.85
        near = None if R.random() < 0.3 else {"r0": ref["r0"], "v0": ref["v0"]}
        tgt = random_patch(1 if same else 2, body if same else [R.uniform(-1e7, 1e7) for _ in range(3)], start, near)
        render = {"p": [R.uniform(-1e7, 1e7) for _ in range(3)], "a": [R.uniform(-1e5, 1e5) for _ in range(3)],
                  "b": [R.uniform(-1.0, 1.0) * 0.01 for _ in range(3)], "cb": [R.uniform(-1e7, 1e7) for _ in range(3)]}
        if i % 5 == 0:  # the points almost in line with the body: the intersect angle below 0.1
            render["cb"] = [R.uniform(-1e9, 1e9) for _ in range(3)]
        case = {"ref": ref, "target": tgt, "render": render, "vessel": not is_body, "isBody": is_body,
                "encounters": R.random() < 0.2, "now": start - R.uniform(-100.0, 5000.0),
                "offset": [R.choice([0.0, R.uniform(-1e8, 1e8)]) for _ in range(3)],
                "solver": {"cut": start + R.uniform(-2000, 500), "cut2": start + R.uniform(500, 3000),
                           "cbs": [[R.uniform(-1e7, 1e7) for _ in range(3)] for _ in range(2)]}}
        out = target_markers(case)
        cases.append({"in": hexed(case), "out": [hexed(m) for m in out]})
    return cases


# ------------------------------------------------------------------------------------------------------- reference patch select
def select(c):  # OrbitTargeter.cs:545, :570
    bodies = c["bodies"]
    count = len(bodies)
    encounters = False
    if c["flightPlan"]:
        num_ = count - 1
        value = min(max(c["last"], 0), count - 1)
    else:
        num_ = c["ahead"]
        value = 0

    def find(start, end, ref, target):
        nonlocal encounters
        result = start
        i = start
        while i >= end:
            is_target = target is not None and bodies[i] == target
            if bodies[i] != ref and not is_target:
                i -= 1
                continue
            result = i
            if is_target and i > end:
                result = i - 1
                encounters = True
            break
        return result

    if c["hasTarget"] and c["targetBody"] >= 0:
        t = c["targetBody"]
        if t == bodies[value]:
            for i in range(value, num_):
                if t != bodies[i]:
                    value = i
                    break
        if value > 0 and t == bodies[value - 1]:
            i = value - 1
            while i >= 0:
                if not t != bodies[i]:
                    i -= 1
                    continue
                num_ = i
                break
        while num_ > value and t == bodies[num_]:
            num_ -= 1
        index = find(num_, value, c["orbitBody"], t)
    elif c["hasTarget"]:
        index = find(num_, value, c["orbitBody"], None)
    else:
        index = num_
    return index, encounters


def select_cases():
    out = []
    while len(out) < 3000:
        count = R.randrange(1, 7)
        c = {"bodies": [R.randrange(0, 4) for _ in range(count)], "flightPlan": R.random() < 0.4, "ahead": R.randrange(0, count),
             "last": R.randrange(-1, count + 1), "hasTarget": R.random() < 0.9, "targetBody": R.choice([-1, 0, 1, 2, 3]),
             "orbitBody": R.randrange(0, 4)}
        try:
            index, encounters = select(c)
        except IndexError:
            continue
        if not 0 <= index < count:  # the C# would throw
            continue
        c["index"], c["encounters"] = index, encounters
        out.append(c)
    return out


# ---------------------------------------------------------------------------------------------------------- filter and opacity
# Vessel type (save order) -> filter bit (MapViewFiltering.cs:388)
BITS = [0x1, 0x4, 0x2, 0x8, 0x1000, 0x10, 0x20, 0x40, 0x800, 0x80, 0x100, 0x200, 0x400, 0x4000, None, 0x2, 0x2]


def filter_cases():
    checks, solos = [], []
    filters = [-1, 0, -1026] + [1 << i for i in range(15)] + [R.randrange(0, 0x8000) for _ in range(40)]
    for f in filters:
        for t in range(17):
            knows = R.random() < 0.85
            active, target = R.random() < 0.05, R.random() < 0.05
            bit = BITS[t if knows else 2]
            want = True if active or target else (bit is not None and (f & bit) != 0)
            checks.append([f, t, knows, active, target, want])
    for f in filters:
        for i in range(15):
            serenity = R.random() < 0.5
            button = 1 << i
            allowed = button ^ 0x4000 if button & 0x4000 and not serenity else button

            def set_filter(v):
                return v ^ 0x4000 if v & 0x4000 and not serenity else v

            solos.append([f, button, serenity, set_filter(allowed) if f != allowed else set_filter(-1), set_filter(f ^ button)])
    start = [[f, f if f != 0 else ~(0x1 | 0x400)] for f in filters]
    return {"checks": checks, "solos": solos, "start": start}


def opacity_runs():
    runs = []
    for _ in range(60):
        opacity = 1.0
        lower, upper = R.choice([(f32(0.03), 25.0), (f32(0.1), 4.0)])
        sma = R.choice([R.uniform(6e5, 1e8), -R.uniform(6e5, 1e7), 1.36e10])
        radius = R.uniform(1.3e4, 6e5)
        distance = f32(R.uniform(3.0, 20000.0))
        frames = []
        for i in range(60):
            if i % 9 == 0:
                distance = f32(R.choice([R.uniform(3.0, 150000.0), R.uniform(3.0, 30.0), 0.0]))
            active = i % 23 == 22
            focused = i % 31 == 30
            renderable = R.random() < 0.85
            landed = R.random() < 0.1
            dt = f32(R.choice([0.02, 0.0166667, 0.3, 1.7]))
            if active or focused:
                ratio = 0.0
                opacity = 1.0
            else:
                ratio = 0.0
                if renderable:
                    inverse = f32(1.0 / 6000.0)
                    q = distance / (abs(radius if landed else sma) * inverse)
                    ratio = 0.0 if math.isnan(q) else f32(q)
                if ratio > lower and ratio < upper and opacity < 1.0:
                    opacity = min(1.0, f32(opacity + f32(0.25 * dt)))
                elif opacity > 0.0:
                    opacity = max(0.0, f32(opacity - f32(0.25 * dt)))
            frames.append([active, focused, renderable, landed, M.fhex(distance), M.fhex(dt), M.fhex(opacity)])
        runs.append({"lower": M.fhex(lower), "upper": M.fhex(upper), "sma": D(sma), "radius": D(radius), "frames": frames})
    return runs


def main():
    out = {"origin": {"script": "core/tools/wpue04/burn_target_reference.py (scripted inputs, seed 20261223)",
                      "dictionary": os.path.relpath(DICTIONARY, ROOT).replace("\\", "/"),
                      "dictionary_sha256": hashlib.sha256(open(DICTIONARY, "rb").read()).hexdigest()},
           "libm": M.LIBM, "burn": burn_runs(), "targets": target_cases(), "select": select_cases(), "filter": filter_cases(),
           "opacity": opacity_runs()}
    path = os.path.join(ROOT, "core", "tests", "data", "wpue04c_reference.json")
    text = json.dumps(out, separators=(",", ":"))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text + "\n")
    frames = sum(len(r["frames"]) for r in out["burn"])
    markers = sum(len(c["out"]) for c in out["targets"])
    print("burn frames", frames, "target cases", len(out["targets"]), "markers", markers, "select", len(out["select"]),
          "filter checks", len(out["filter"]["checks"]), "opacity frames", sum(len(r["frames"]) for r in out["opacity"]))
    print(path, len(text), hashlib.sha256(open(path, "rb").read()).hexdigest())


if __name__ == "__main__":
    main()
