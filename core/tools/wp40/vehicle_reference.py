#!/usr/bin/env python
"""WP-40d reference for tests/capi/capi_editor_vehicle.c: what the editor's action group panel, resource sliders, variant selector, part switches and
subassemblies have to show and save for the stock craft Kerbal X. Everything expected here comes from the craft file, the part and resource .cfg files
and the decompiled C# rules named in the comments (KSP/UI/Screens/EditorActionGroups.cs, UIPartActionResourceEditor.cs, SubassemblyDropZone.cs,
ShipConstruct.cs:165, BaseAction.cs:184, BaseAxisField.cs:187). Nothing comes from kspcore.

  vehicle_reference.py --mirror <GameData mirror> --craft <Kerbal X.craft> --dump <dump.tsv> --saves <saves>/wp40d
"""
import argparse
import pathlib
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "wp41"))
from editor_reference import parse_cfg  # noqa: E402  (that script's own .cfg reader)

ACTION = ["Stage", "Gear", "Light", "RCS", "SAS", "Brakes", "Abort"] + [f"Custom{i:02d}" for i in range(1, 11)]  # KSPActionGroup.cs
AXIS = ["Pitch", "Yaw", "Roll", "TranslateX", "TranslateY", "TranslateZ", "MainThrottle", "WheelSteer", "WheelThrottle",
        "Custom01", "Custom02", "Custom03", "Custom04"]  # KSPAxisGroup.cs
SPEEDS = "0.01,0.02,0.0333,0.05,0.0666,0.08,0.10,0.125,0.15,0.2,0.25,0.333,0.4,0.5,0.666,1,2,3".split(",")  # GameSettings.cs:1368
TITLE, ACT, AXISITEM, RESET = 0, 1, 2, 3

counts = {}


def check(ok, what, table):
    n, bad = counts.get(table, (0, 0))
    counts[table] = (n + 1, bad + (not ok))
    if not ok and counts[table][1] <= 8:
        print(f"FAIL [{table}] {what}")


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def mask(text, names):
    if text is None or text in ("None", ""):
        return 0
    return sum(1 << names.index(t.strip()) for t in text.split(","))


class Craft:
    def __init__(self, path):
        root = parse_cfg(path)
        self.head = dict(root.values)
        self.parts = root.sub("PART")
        self.ids = [p.get("part") for p in self.parts]
        self.names = [i.rsplit("_", 1)[0] for i in self.ids]
        self.sym = [[self.ids.index(s) for s in p.all("sym")] for p in self.parts]
        self.links = [[self.ids.index(s) for s in p.all("link")] for p in self.parts]

    def modules(self, i):
        return self.parts[i].sub("MODULE")

    def node(self, i, module):
        return self.parts[i] if module < 0 else self.modules(i)[module]

    def action(self, i, module, name):
        acts = self.node(i, module).sub("ACTIONS")
        found = acts[0].sub(name) if acts else []
        return found[0] if found else None

    def axis(self, i, module, name):
        axes = self.node(i, module).sub("AXISGROUPS")
        found = axes[0].sub(name) if axes else []
        return found[0] if found else None

    def actions(self):
        """(part, module, name) -> (actionGroup mask, override masks of sets 1..4) of every saved action"""
        out = {}
        for i, p in enumerate(self.parts):
            for m in range(-1, len(self.modules(i))):
                for block in self.node(i, m).sub("ACTIONS"):
                    for a in block.nodes:
                        out[(i, m, a.name)] = (mask(a.get("actionGroup"), ACTION), tuple(mask(a.get(f"overrideGroup{k}"), ACTION) for k in range(4)))
        return out

    def axes(self):
        out = {}
        for i, p in enumerate(self.parts):
            for m, mod in enumerate(self.modules(i)):
                for block in mod.sub("AXISGROUPS"):
                    for a in block.nodes:
                        out[(i, m, a.name)] = tuple((k, v if k == "axisSpeedMultiplier" else mask(v, AXIS)) for k, v in a.values)
        return out


class Dump:
    def __init__(self, path):
        self.rows = [line.rstrip("\n").split("\t") for line in open(path, encoding="utf-8")]

    def of(self, kind, label=None):
        return [r[1:] if label is None else r[2:] for r in self.rows if r[0] == kind and (label is None or r[1] == label)]

    def ids(self, tag):
        r = next(r for r in self.rows if r[0] == "ids" and tag in r)
        return r[r.index(tag) + 1:]

    def ship(self, label):
        total = self.of("ship", label)[0]
        parts = [dict(id=int(r[0]), name=r[1], flags=int(r[2]), mass=float(r[3]), cost=float(r[4]), sym=int(r[5]),
                      pos=tuple(float(x) for x in r[6:9])) for r in self.of("part", label)]
        return dict(count=int(total[0]), mass=float(total[1]), cost=float(total[2]), mass_dry=float(total[3]), cost_dry=float(total[4])), parts


def item(r):
    return dict(kind=int(r[0]), part=int(r[1]), module=int(r[2]), name=r[3], groups=int(r[4]), default=int(r[5]), inverted=int(r[6]),
                incremental=int(r[7]), speed=float(r[8]), label=r[9] if len(r) > 9 else "")


def expected_column(craft, actions, flag, set_no):
    """EditorActionGroups.cs:779 ConstructGroupActionList: the rows of one group; a part whose symmetry counterpart is shown is skipped"""
    rows, shown, skip = [], None, set()
    for (i, m, name), (group, over) in sorted(actions.items(), key=lambda kv: (kv[0][0], kv[0][1])):
        g = group if set_no == 0 else (over[set_no - 1] if int(craft.head.get("OverrideDefault", "False,False,False,False").split(",")[set_no - 1] == "True") else group | over[set_no - 1])
        if not g & flag:
            continue
        if i != shown:
            if i in skip:
                continue
            shown = i
            skip.update(craft.sym[i])
            rows.append((TITLE, i, -1, ""))
        rows.append((ACT, i, m, name))
    return rows


def main():
    ap = argparse.ArgumentParser()
    for a in ("mirror", "craft", "dump", "saves"):
        ap.add_argument("--" + a, required=True)
    args = ap.parse_args()
    mirror = pathlib.Path(args.mirror)
    saves = pathlib.Path(args.saves)
    stock = Craft(args.craft)
    dump = Dump(args.dump)

    # ---- the ship: the view's parts are the craft's, in its order
    head, parts = dump.ship("stock")
    check(len(parts) == len(stock.parts), f"{len(parts)} parts, craft has {len(stock.parts)}", "ship")
    # SaveUpgradePipeline/v1120_liquidEngine1_2.cs:20: the craft's old Mainsail comes in as the new part, whose modules are its own
    upgraded = {i for i, n in enumerate(stock.names) if n == "liquidEngine1-2"}
    for i in upgraded:
        stock.names[i] = "liquidEngineMainsail.v2"
    for i, p in enumerate(parts):
        check(p["name"] == stock.names[i], f"part {i} is {p['name']}, craft {stock.names[i]}", "ship")
        check(p["sym"] == len(stock.sym[i]), f"part {i} symmetry", "ship")
    index = {p["id"]: i for i, p in enumerate(parts)}
    saved = {k: v for k, v in stock.actions().items() if k[0] not in upgraded}

    def current(label_parts):
        return {p["id"]: i for i, p in enumerate(label_parts)}

    # ---- every action of every part as the panel reports it: the groups the craft file saved (BaseAction.OnLoad), else the attribute default
    listed, matched = {}, 0
    for r in map(item, dump.of("of", "stock")):
        i = index[r["part"]]
        if r["kind"] == ACT:
            key = (i, r["module"], r["name"])
            listed[key] = r
            if key in saved:
                matched += 1
                check(r["groups"] == saved[key][0], f"{stock.ids[i]} {key[1]} {r['name']}: {r['groups']} != {saved[key][0]}", "actions")
            else:
                check(r["groups"] == r["default"], f"{stock.ids[i]} {r['name']} not in the craft but not at its default", "actions")
        else:
            check(r["groups"] == r["default"], f"axis {r['name']} of {stock.ids[i]} (no AXISGROUPS in the craft)", "axes")
    check(matched == len([k for k in saved if k in listed]) and matched > 100, f"only {matched} actions of the craft found", "actions")
    legs = [i for i, n in enumerate(stock.names) if n == "landingLeg1-2"]
    for i in legs:  # ModuleWheelDeployment.cs:764 [KSPAction(..., KSPActionGroup.Gear)]
        key = next(k for k in listed if k[0] == i and k[2] == "ActionToggle")
        check(listed[key]["default"] == 2, "the landing leg's default group is Gear", "actions")
    truth = {k: saved.get(k, (r["default"], (0, 0, 0, 0))) for k, r in listed.items()}  # what the panel's columns work on

    # ---- the panel
    def panel(label):
        groups = {(int(r[0]), int(r[1])): (r[2], int(r[3]), int(r[4])) for r in dump.of("group", label)}
        p = dump.of("panel", label)[0]
        out = dict(unlocked=int(p[0]), additional=int(p[1]), control=int(p[2]), type=int(p[3]), group=int(p[4]), set=int(p[5]), selected=int(p[6]),
                   override=p[7], control_masks=[int(x) for x in p[8].split(",")], names=p[9].split("|"), groups=groups,
                   column=[item(r) for r in dump.of("column", label)], rows=[item(r) for r in dump.of("selected", label)])
        check(len(groups) == len(ACTION) + len(AXIS), f"{label}: {len(groups)} groups", "panel")
        for (t, g), (name, used, sel) in groups.items():
            names = AXIS if t else ACTION
            check(name == names[g.bit_length() - 1], f"{label}: group name {name}", "panel")
            check(sel == (t == out["type"] and g == out["group"]), f"{label}: selected flag of {name}", "panel")
        return out

    def rows_of(items, ix):
        return [(r["kind"], ix[r["part"]] if r["part"] else -1, r["module"] if r["kind"] in (ACT, AXISITEM) else -1,
                 r["name"] if r["kind"] in (ACT, AXISITEM) else "") for r in items]

    def column_matches(label, p, flag, set_no, actions, ix):
        got = rows_of(p["column"], ix)
        want = expected_column(stock, actions, flag, set_no)
        check(sorted(got) == sorted(want), f"{label} column: {got} != {want}", "columns")
        check([r[1] for r in got] == [r[1] for r in want], f"{label} column: part order", "columns")

    p = panel("nothing")
    check((p["unlocked"], p["type"], p["group"], p["set"], p["selected"]) == (1, 0, 1, 0, 0), "initial panel state", "panel")
    check(all(used == 0 for _, used, _ in p["groups"].values()), "nothing selected, nothing used", "panel")
    check(p["rows"] == [], "nothing selected, no rows", "panel")
    column_matches("nothing", p, 1, 0, truth, index)

    p = panel("gear")
    column_matches("gear", p, 2, 0, truth, index)
    check([r["kind"] for r in p["column"]].count(TITLE) >= 2, "Gear holds the legs and the ladder", "columns")

    leg_id, dish_id = int(dump.ids("leg")[0]), int(dump.ids("dish")[0])
    leg, dish = index[leg_id], index[dish_id]
    check(stock.names[leg] == "landingLeg1-2" and stock.names[dish] == "mediumDishAntenna", "the parts picked", "panel")
    family = [leg] + stock.sym[leg]

    def used_of(selected, actions):
        u = 0
        for (i, _, _), (g, _) in list(saved.items()) + list(actions.items()):
            if i in selected:
                u |= g
        return u

    def selected_rows(label, p, selected, flag, actions, ix):
        """EditorActionGroups.cs:961 ConstructPartActionList"""
        want, resets = [], 0
        for i in selected:
            want.append((TITLE, i, -1, ""))
            want += [(ACT, i, m, n) for (j, m, n), (g, _) in actions.items() if j == i and not g & flag]
            unlisted = any(v[0] for k, v in saved.items() if k[0] == i and k not in listed)  # ContainsNonDefaultActions sees those too
            if unlisted or any(actions[k][0] != listed[k]["default"] for k in actions if k[0] == i):
                want.append((RESET, i, -1, ""))
                resets += 1
        if resets > 1:
            want.append((RESET, -1, -1, ""))
        got = rows_of(p["rows"], ix)
        check(sorted(got) == sorted(want), f"{label} selected rows: {sorted(got)} != {sorted(want)}", "columns")

    p = panel("two_selected")
    check((p["group"], p["selected"]) == (0x80, 2), "Custom01 with two parts", "panel")
    u = used_of([leg, dish], truth)
    for (t, g), (name, used, _) in p["groups"].items():
        if t == 0:
            check(used == bool(u & g), f"used flag {name}", "panel")
    column_matches("two_selected", p, 0x80, 0, truth, index)
    selected_rows("two_selected", p, [leg, dish], 0x80, truth, index)

    # ---- add to Custom01: the legs take it together, the dish alone
    added = {r[0]: (int(r[1]), r[2]) for r in dump.of("added")}
    want = {k: v for k, v in truth.items() if k[0] not in upgraded}
    want.update(saved)
    for i in family:
        k = (i,) + added["leg"]
        want[k] = (want[k][0] | 0x80, want[k][1])
    for i in [dish] + stock.sym[dish]:
        k = (i,) + added["dish"]
        want[k] = (want[k][0] | 0x80, want[k][1])

    def craft_is(label, file, want_actions):
        c = Craft(saves / "Ships" / "VAB" / f"{file}.craft")
        check(c.names == stock.names, f"{file}: same parts", "saved")
        got = c.actions()
        for k, v in want_actions.items():
            check(got.get(k) == v, f"{file}: {c.ids[k[0]]} {k[1]} {k[2]}: {got.get(k)} != {v}", "saved")
        check(all(v == (listed[k]["default"], (0, 0, 0, 0)) for k, v in got.items() if k not in want_actions and k in listed and k[0] not in upgraded),
              f"{file}: actions the old craft lacked are at their defaults", "saved")
        return c

    craft_is("added", "Gate Added", want)
    p = panel("added")
    cur = {k: want.get(k, truth[k]) for k in listed}
    column_matches("added", p, 0x80, 0, cur, index)
    check(any(r["kind"] == ACT for r in p["column"]), "the group shows what was added", "columns")
    selected_rows("added", p, [leg, dish], 0x80, cur, index)

    for i in family:
        k = (i,) + added["leg"]
        want[k] = (want[k][0] & ~2, want[k][1])
    craft_is("removed", "Gate Removed", want)

    # ---- the saved craft loads with the same groups
    ids2 = []
    for r in map(item, dump.of("of", "reloaded")):
        if r["part"] not in ids2:
            ids2.append(r["part"])
    # the parts without any action have no line: match by the order of those that have one
    with_lines = []
    seen = set()
    for r in map(item, dump.of("of", "stock")):
        if index[r["part"]] not in seen:
            seen.add(index[r["part"]])
            with_lines.append(index[r["part"]])
    check(len(ids2) == len(with_lines), f"reloaded: {len(ids2)} parts with actions, before {len(with_lines)}", "reload")
    reix = dict(zip(ids2, with_lines))
    n = 0
    for r in map(item, dump.of("of", "reloaded")):
        if r["kind"] == ACT:
            k = (reix[r["part"]], r["module"], r["name"])
            exp = want[k][0] if k in want else r["default"]
            check(r["groups"] == exp, f"reloaded {stock.ids[k[0]]} {r['name']}: {r['groups']} != {exp}", "reload")
            n += 1
    check(n == len(listed), "reloaded: the same actions", "reload")

    # ---- reset of one leg takes its counterparts along
    before, after = panel("before_reset"), panel("after_reset")
    check(sum(r["kind"] == RESET for r in before["rows"]) == 1, "a changed part offers a reset", "panel")
    check(sum(r["kind"] == RESET for r in after["rows"]) == 0, "and not after it", "panel")
    for i in family:
        k = (i,) + added["leg"]
        want[k] = (listed[k]["default"], (0, 0, 0, 0))
    reset = craft_is("reset", "Gate Reset", want)

    # ---- an axis group on a part with counterparts
    r = dump.ids("axis")
    module, field = int(r[1]), r[2]
    axis_file = craft_is("axis", "Gate Axis", want)
    before_axes, after_axes = reset.axes(), axis_file.axes()
    changed = sorted(k for k in after_axes if after_axes[k] != before_axes.get(k))
    check(len(changed) >= 2, f"axis: the part and its counterparts changed: {changed}", "axis")
    if changed:
        i0 = changed[0][0]
        check(changed == sorted((i, module, field) for i in [i0] + stock.sym[i0]), f"axis: exactly one symmetry family: {changed}", "axis")
        for k in changed:
            was, now = dict(before_axes[k]), dict(after_axes[k])
            check(now["axisGroup"] == was["axisGroup"] | 0x200, f"axisGroup {now} {was}", "axis")
            # BaseAxisField.cs:63-72: an axis of incremental mode starts with every group but MainThrottle incremental
            check(now["axisInverted"] == was["axisInverted"] | 0x200 and now["axisIncremental"] == was["axisIncremental"] | 0x200,
                  f"invert / incremental {now} {was}", "axis")
            check(f32(float(now["axisSpeedMultiplier"])) == f32(float(SPEEDS[3])), f"speed {now['axisSpeedMultiplier']}", "axis")
    p = panel("axis_added")
    row = [r for r in p["column"] if r["kind"] == AXISITEM]
    check(len(row) == 1 and row[0]["name"] == field and row[0]["inverted"] == 1 and row[0]["incremental"] == 1 and f32(row[0]["speed"]) == f32(float(SPEEDS[3])),
          f"the axis column: {row}", "axis")

    # ---- the extra action sets
    dk = (dish,) + added["dish"]
    want[dk] = (want[dk][0], (0, 0x10, 0, 0))
    sets = craft_is("sets", "Gate Sets", want)
    check(sets.head.get("OverrideDefault") == "False,True,False,False", f"OverrideDefault {sets.head.get('OverrideDefault')}", "sets")
    check(sets.head.get("OverrideActionControl") == "0,16,0,0", f"OverrideActionControl {sets.head.get('OverrideActionControl')}", "sets")
    check(sets.head.get("OverrideAxisControl") == "0,0,0,0", "OverrideAxisControl", "sets")
    check(sets.head.get("OverrideGroupNames") == ",Landing,,", f"OverrideGroupNames {sets.head.get('OverrideGroupNames')}", "sets")
    for label in ("set2", "set2_reloaded"):
        p = panel(label)
        check((p["additional"], p["set"], p["group"], p["control"]) == (1, 2, 0x10, 1), f"{label}: panel {p}", "sets")
        check(p["override"] == "0100" and p["control_masks"] == [0, 16, 0, 0] and p["names"][1] == "Landing", f"{label}: set flags", "sets")
        col = [(r["kind"], r["module"], r["name"]) for r in p["column"]]
        check(col == [(TITLE, -1, ""), (ACT,) + added["dish"]], f"{label}: column of set 2 {col}", "sets")

    # ---- resources (UIPartActionResourceEditor.cs)
    defs = {}
    for f in (mirror / "GameData" / "Squad" / "Resources").glob("*.cfg"):
        for d in parse_cfg(f).sub("RESOURCE_DEFINITION"):
            defs[d.get("name")] = (float(d.get("density", "0")), float(d.get("unitCost", "0")))

    def stock_res(i):
        return {r.get("name"): (float(r.get("amount")), float(r.get("maxAmount")), r.get("flowState", "True")) for r in stock.parts[i].sub("RESOURCE")}

    head_full, full = dump.ship("full")
    fix = current(full)
    tank, big = fix[int(dump.ids("tank")[0])], fix[int(dump.ids("big")[0])]
    check(stock.names[tank] == "fuelTank" and stock.sym[tank] and stock.names[big] == "Rockomax32.BW", "the tanks picked", "resources")
    want_res = {i: stock_res(i) for i in range(len(stock.parts))}
    slid = float(f32(round(f32(f32(0.37) * 10)) / 10.0))
    for i in [tank] + stock.sym[tank]:
        a, m, _ = want_res[i]["LiquidFuel"]
        want_res[i]["LiquidFuel"] = (slid * m, m, "True")
        a, m, _ = want_res[i]["Oxidizer"]
        want_res[i]["Oxidizer"] = (a, m, "False")
    typed = f32(123.4)
    for i in [big] + stock.sym[big]:
        a, m, fl = want_res[i]["Oxidizer"]
        want_res[i]["Oxidizer"] = (float(f32(typed / m)) * m, m, fl)
    head_dr, drained = dump.ship("drained")
    dix = current(drained)
    got_res = {}
    for r in dump.of("resource", "drained"):
        got_res.setdefault(dix[int(r[0])], {})[r[1]] = (float(r[2]), float(r[3]), "True" if r[4] == "1" else "False")
    for i, res in want_res.items():
        for name, v in res.items():
            if name in got_res.get(i, {}):
                check(got_res[i][name] == v, f"{stock.ids[i]} {name}: {got_res[i][name]} != {v}", "resources")
    check(all(i in got_res for i in [tank, big] + stock.sym[tank]), "rows of the changed tanks", "resources")
    dm = sum((want_res[i][n][0] - stock_res(i)[n][0]) * defs[n][0] for i in want_res for n in want_res[i])
    dc = sum((want_res[i][n][0] - stock_res(i)[n][0]) * defs[n][1] for i in want_res for n in want_res[i])
    check(abs((head_dr["mass"] - head_full["mass"]) - dm) < 1e-4, f"ship mass {head_dr['mass'] - head_full['mass']} != {dm}", "resources")
    check(abs((head_dr["cost"] - head_full["cost"]) - dc) < 1e-2, f"ship cost {head_dr['cost'] - head_full['cost']} != {dc}", "resources")
    check(head_dr["mass_dry"] == head_full["mass_dry"], "dry mass unchanged", "resources")
    for i, (a, b) in enumerate(zip(full, drained)):
        d = sum((want_res[i][n][0] - stock_res(i)[n][0]) * defs[n][1] for n in want_res[i])
        check(abs((b["cost"] - a["cost"]) - d) < 1e-2, f"{stock.ids[i]} cost", "resources")
    for r in dump.of("resource", "clamped"):
        if r[1] == "LiquidFuel":
            check(float(r[2]) == float(r[3]), "a typed number beyond the capacity", "resources")
    rc = Craft(saves / "Ships" / "VAB" / "Gate Resources.craft")
    for i in range(len(stock.parts)):
        for res in rc.parts[i].sub("RESOURCE"):
            a, m, fl = want_res[i][res.get("name")]
            if i == big and res.get("name") == "LiquidFuel":
                a = m
            check(float(res.get("amount")) == a and res.get("flowState") == fl,
                  f"saved {stock.ids[i]} {res.get('name')}: {res.get('amount')} {res.get('flowState')} != {a} {fl}", "resources")

    # ---- variants (ModulePartVariants) and the UI_Cycle switches
    cfg = parse_cfg(mirror / "GameData" / "Squad" / "Parts" / "FuelTank" / "Size1_Tanks" / "fuelTankT400.cfg").sub("PART")[0]
    mpv = next(m for m in cfg.sub("MODULE") if m.get("name") == "ModulePartVariants")
    cfg_variants = mpv.sub("VARIANT")
    rows = dump.of("variant", "before")
    names = [r[2] for r in rows]
    check(names[1:] == [v.get("name") for v in cfg_variants], f"variant names {names}", "variants")
    for r, v in zip(rows[1:], cfg_variants):
        check(r[4] == v.get("primaryColor") and r[5] == v.get("secondaryColor"), "variant colours", "variants")
    head_v, vparts = dump.ship("variant")
    vix = current(vparts)
    tank = vix[int(dump.ids("variant")[0])]
    was = next((m.get("selectedVariant") for m in stock.modules(tank) if m.get("name") == "ModulePartVariants"), None)
    now = dump.of("selected_variant")[0]
    chosen = int(now[1])
    check([int(r[8]) for r in rows] == [int(n == (was or names[0])) for n in names], "the craft's variant is selected", "variants")
    check(chosen != names.index(was or names[0]) and now[2] == names[chosen], "another one is selected", "variants")
    vc = Craft(saves / "Ships" / "VAB" / "Gate Variant.craft")
    bases = {}
    for f in (mirror / "GameData" / "Squad" / "Parts").rglob("*.cfg"):
        for part_node in parse_cfg(f).sub("PART"):
            m = next((m for m in part_node.sub("MODULE") if m.get("name") == "ModulePartVariants"), None)
            if m is not None:
                bases[part_node.get("name").replace("_", ".")] = m.get("baseVariant")

    def base_variant(name):
        return bases.get(name)
    for i in range(len(stock.parts)):
        for ma, mb in zip(stock.modules(i), vc.modules(i)):
            if ma.get("name") == "ModulePartVariants":
                exp = names[chosen] if i in [tank] + stock.sym[tank] else ma.get("selectedVariant")
                if exp == base_variant(stock.names[i]):  # ModulePartVariants.cs:465: the first of the list is not written
                    exp = None
                check(mb.get("selectedVariant") == exp, f"{stock.ids[i]} selectedVariant {mb.get('selectedVariant')} != {exp}", "variants")
    pod = vix[int(dump.ids("pod")[0])]
    r = dump.of("option")
    # ModuleReactionWheel.cs:37 [UI_Cycle(stateNames = 3 tags)]: the states' names come from the mirror's dictionary
    loc = parse_cfg(mirror / "GameData" / "Squad" / "Localization" / "dictionary.cfg")
    words = dict(loc.sub("Localization")[0].sub("en-us")[0].values)
    check(len(r) == 1 and r[0][3] == "actuatorModeCycle" and r[0][4] == "0" and r[0][5] == "3", f"pod: {r}", "options")
    check(r[0][6] == words["#autoLOC_6001075"], f"first state {r[0][6]!r}", "options")
    wheel = next(m for m in vc.modules(pod) if m.get("name") == "ModuleReactionWheel")
    check(wheel.get("actuatorModeCycle") == "1", f"saved actuatorModeCycle = {wheel.get('actuatorModeCycle')}", "options")
    check(dump.of("options", "chute")[0][0] == "0", "ModuleParachute.cs:125 advancedTweakable: hidden by default", "options")

    # ---- subassemblies (SubassemblyDropZone.cs)
    check(dump.of("subassemblies", "none")[0][0] == "0", "none at first", "subassemblies")
    one = dump.of("sub", "one")
    check(len(one) == 1, "one after saving", "subassemblies")
    name, desc, count = one[0][0], one[0][1], one[0][2]
    check(name == "Gate  Sub.(1)", f"name {name!r}", "subassemblies")
    check(desc == "two lines  of  text.", f"description {desc!r}", "subassemblies")
    check(count == "1", "one part", "subassemblies")
    check(pathlib.Path(one[0][4]).parent == saves / "Subassemblies" or pathlib.Path(one[0][4]).parent.name == "Subassemblies", "in the save's folder", "subassemblies")
    _, gone = dump.ship("parachute_gone")
    check(len(gone) == len(stock.parts) - 1 and all(p["name"] != "parachuteLarge" for p in gone), "the held parachute was thrown away", "subassemblies")
    _, held = dump.ship("loaded_held")
    hid = int(dump.of("held")[0][0])
    check(len(held) == len(stock.parts) and [p["name"] for p in held if p["id"] == hid] == ["parachuteLarge"], "the loaded one is in the hand", "subassemblies")
    check(dump.of("subassemblies", "deleted")[0][0] == "0", "deleted", "subassemblies")

    total = sum(n for n, _ in counts.values())
    bad = sum(b for _, b in counts.values())
    for t, (n, b) in counts.items():
        print(f"{t}: {n} checks, {b} failed")
    print(f"vehicle_reference: {total} checks, {bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
