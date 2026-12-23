"""WP-33b gate: runs capi_inventory and computes the same records without the port.

The inputs are the part configs and Physics.cfg of the GameData tree (--root) and nothing of kspcore. The rules are written from the C#
(decompiled/KSP-Decompiled/Assembly-CSharp): UIPartActionInventorySlot.cs:92-375 (clicks), ModuleInventoryPart.cs PreviewLimits /
UpdateCapacityValues / GetPartMass, Part.cs:6547 GetResourceMass, ModuleCargoPart.cs:96 (a part with resources does not stack),
EVAConstructionModeController.cs:521 and UIPartActionWindow.cs:580 (reach). Floats follow the Mono rule (computed in double, stored as float32).

    python -I check_inventory.py --exe capi_inventory --root <GameData mirror> --data <data> --models <stand-in models> --craft <Kerbal X> --work <dir>
"""
import argparse
import math
import os
import shutil
import struct
import subprocess
import sys


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


# ---- configs -------------------------------------------------------------------------------------------------------------------

def parse(path):
    """A ConfigNode file: (values, [(name, node)])."""
    root = ([], [])
    stack, pending = [root], None
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        for line in f:
            line = line.split("//")[0].strip()
            while line:
                if line[0] == "{":
                    node = ([], [])
                    stack[-1][1].append((pending, node))
                    stack.append(node)
                    pending, line = None, line[1:].strip()
                elif line[0] == "}":
                    stack.pop()
                    line = line[1:].strip()
                elif "=" in line.split("{")[0]:
                    k, v = line.split("=", 1)
                    stack[-1][0].append((k.strip(), v.strip()))
                    line = ""
                else:
                    head = line.split("{")[0]
                    pending = head.strip()
                    line = line[len(head):].strip()
    return root


def value(node, key, default=None):
    for k, v in node[0]:
        if k == key:
            return v
    return default


def nodes(node, name):
    return [n for k, n in node[1] if k == name]


class Game:
    def __init__(self, root):
        self.parts, self.density = {}, {}
        for base, _, files in os.walk(os.path.join(root, "GameData")):
            for name in files:
                if not name.endswith(".cfg") or "zDeprecated" in base:  # deprecated parts are not loaded
                    continue
                cfg = parse(os.path.join(base, name))
                for p in nodes(cfg, "PART"):
                    if nodes(p, "MODULE") or value(p, "mass") is not None:  # Contracts.cfg has PART nodes that only name one
                        self.parts[value(p, "name", "").replace("_", ".")] = p
                for r in nodes(cfg, "RESOURCE_DEFINITION"):
                    self.density[value(r, "name")] = f32(float(value(r, "density", "0")))
        physics = parse(os.path.join(root, "Physics.cfg"))
        flat = dict(physics[0])
        for _, n in physics[1]:
            flat.update(dict(n[0]))
        # PhysicsGlobals.cs:413: the default, GravitationalAcceleration * 60, unless Physics.cfg sets it (:3330, float.Parse)
        limit = flat.get("constructionWeightLimit")
        self.weight_limit = 9.80665 * 60.0 if limit is None else f32(float(limit))

    def module(self, part, name):
        for m in nodes(self.parts[part], "MODULE"):
            if value(m, "name") == name:
                return m
        return None

    def cargo(self, part):
        """(mass of one with its resources, packed volume, stack capacity, has resources, deployable)"""
        p = self.parts[part]
        m, deployable = self.module(part, "ModuleCargoPart"), 0
        if m is None:
            m, deployable = self.module(part, "ModuleGroundPart"), 1
        resources = 0.0
        for r in reversed(nodes(p, "RESOURCE")):
            resources += float(value(r, "amount")) * self.density[value(r, "name")]
        mass = f32(f32(resources) + f32(float(value(p, "mass"))))
        stack = int(value(m, "stackableQuantity", "1"))
        if nodes(p, "RESOURCE"):
            stack = 1
        return mass, f32(float(value(m, "packedVolume"))), stack, bool(nodes(p, "RESOURCE")), deployable


# ---- the rules -------------------------------------------------------------------------------------------------------------------

OK, ERROR, NO_CONTAINER, NO_SLOT, EMPTY_SLOT, ALREADY, NOTHING, REACH, VOLUME, MASS, NOT_STORABLE = range(11)
NOT_PLACEABLE = 13
KERBAL, IN_REACH = 1, 2


class Slots(list):
    """The slots, remembering the order the parts went in: ModuleInventoryPart.storedParts is a DictionaryValueList, and
    UpdateCapacityValues adds up in its order, in float32."""

    def __init__(self, n):
        super().__init__([None] * n)
        self.order = []

    def __setitem__(self, i, value):
        super().__setitem__(i, value)
        if i in self.order:
            self.order.remove(i)
        if value is not None:
            self.order.append(i)


class Inventory:
    def __init__(self, game, part, kerbal):
        self.game, self.part, self.kerbal = game, part, kerbal
        m = game.module(part if not kerbal else "kerbalEVA", "ModuleInventoryPart")
        self.n = int(value(m, "InventorySlots"))
        self.volume_limit = f32(float(value(m, "packedVolumeLimit", "0")))
        self.mass_limit = f32(float(value(m, "massLimit", "0")))
        self.slot = Slots(self.n)  # [name, quantity]
        defaults = nodes(m, "DEFAULTPARTS")
        if kerbal and defaults:
            for i, (_, name) in enumerate(v for v in defaults[0][0] if v[0] == "name"):
                self.slot[i] = [name, 1]

    def occupied(self):
        volume = mass = 0.0
        for i in self.slot.order:
            s = self.slot[i]
            if s:
                m, v = self.game.cargo(s[0])[:2]
                volume = f32(volume + v * s[1])
                mass = f32(mass + m * s[1])
        return volume, mass


class Cursor:
    def __init__(self, game):
        self.game = game
        self.name, self.count, self.is_stack, self.clicked = None, 0, False, None

    def capacity(self, name):
        return self.game.cargo(name)[2]

    def set_quantity(self, inv, slot, n):
        inv.slot[slot][1] = max(1, min(n, self.capacity(inv.slot[slot][0])))

    # ModuleInventoryPart.PreviewLimits
    def preview(self, inv, slot, modifier):
        volume, mass = inv.occupied()
        m, v, cap = self.game.cargo(self.name)[:3]
        amount = cap if modifier else (self.count if self.count else 1)
        s = inv.slot[slot]
        if s is None:
            volume = f32(volume + v * amount)
            mass = f32(mass + m * amount)
        else:
            sm, sv = self.game.cargo(s[0])[:2]
            if not (s[0] == self.name and s[1] < cap):
                volume = f32(volume + v * amount - sv * s[1])
                mass = f32(mass + m * amount - sm * s[1])
            else:
                total = min(amount + s[1], cap)
                volume = f32(volume + f32(v * total) - f32(v * s[1]))
                mass = f32(mass + f32(m * total) - f32(m * s[1]))
        over_volume = inv.volume_limit > 0 and volume > inv.volume_limit
        over_mass = inv.mass_limit > 0 and mass > inv.mass_limit
        return volume, mass, int(over_volume), int(over_mass)

    def pick(self, inv, slot, modifier):
        s = inv.slot[slot]
        self.name, self.clicked = s[0], (inv, slot)
        if s[1] > 1 and modifier:
            self.count, self.is_stack = s[1], True
            inv.slot[slot] = None
        else:
            self.count, self.is_stack = 1, False
            if s[1] > 1:
                s[1] -= 1
            else:
                inv.slot[slot] = None

    def drop(self):
        self.name, self.clicked = None, None

    # UIPartActionInventorySlot.ProcessClickWithHeldPart; `over`: the limits of the hover
    def click(self, inv, slot, modifier, editor, over):
        if over != OK:
            return 0, over
        name, cap = self.name, self.capacity(self.name)
        s = inv.slot[slot]
        if s is None:
            inv.slot[slot] = [name, 1]
            self.set_quantity(inv, slot, cap if modifier and editor else 1)
            if self.is_stack:
                self.set_quantity(inv, slot, self.count)
                self.is_stack, self.count = False, 0
            self.drop()
            return 1, OK
        if s[0] == name and s[1] < cap:
            if (self.is_stack and self.count > 1) or modifier:
                num = cap - s[1] if modifier and editor else self.count
                while num > 0 and s[1] < cap:
                    s[1] = cap if modifier and editor else s[1] + 1
                    num -= 1
                self.count, self.is_stack = num, num > 1
                if num == 0:
                    self.drop()
                    return 1, OK
                return 2, OK
            if not self.game.cargo(name)[3]:
                s[1] += 1
                self.drop()
                return 1, OK
            return 0, NOT_STORABLE
        # swap
        was_count = self.count
        old_name, old_quantity = s
        inv.slot[slot] = [name, 1]
        self.set_quantity(inv, slot, was_count)
        self.name, self.count, self.is_stack, self.clicked = old_name, old_quantity, old_quantity > 1, None
        return 2, OK

    # the library's return: the slot picked from (KSP's ReturnHeldPart), after a swap that slot if empty, else a free one
    def back(self, origin):
        if self.clicked:
            inv, slot = self.clicked
            s = inv.slot[slot]
            if s is None:
                inv.slot[slot] = [self.name, 1]
                if self.is_stack:
                    self.set_quantity(inv, slot, self.count)
            else:
                assert s[0] == self.name
                self.set_quantity(inv, slot, s[1] + (self.count if self.is_stack else 1))
        else:
            inv, slot = origin
            if inv.slot[slot] is not None:
                slot = inv.slot.index(None)
            inv.slot[slot] = [self.name, 1]
            self.set_quantity(inv, slot, self.count)
        self.is_stack, self.count = False, 0
        self.drop()


# ---- the script of capi_inventory.c ------------------------------------------------------------------------------------------------

class Script:
    def __init__(self, game, names, craft_pod):
        self.game, self.cursor, self.lines = game, Cursor(game), []
        self.pod = Inventory(game, craft_pod, "")
        self.seats = [Inventory(game, craft_pod, n) for n in names]
        self.origin = None
        self.editor = True

    def out(self, *fields):
        self.lines.append("\t".join("%.9g" % x if isinstance(x, float) else str(x) for x in fields))

    def slots(self, tag, inv):
        for i, s in enumerate(inv.slot):
            if s:
                m, v, cap, _, deploy = self.game.cargo(s[0])
                self.out("slot", tag, inv.kerbal, i, s[0], s[1], cap, m, v, deploy)

    def dump(self, tag, containers):
        for inv, part, flags in containers:
            volume, mass = inv.occupied()
            self.out("container", tag, inv.kerbal, part, inv.n, inv.slot.count(None), volume, inv.volume_limit, mass, inv.mass_limit, flags)
        for inv, _, _ in containers:
            self.slots(tag, inv)

    def aboard(self, seats=None):
        return [(self.pod, self.pod.part, IN_REACH)] + [(s, self.pod.part, IN_REACH | KERBAL) for s in (self.seats if seats is None else seats)]

    def pick(self, inv, slot, modifier=0):
        self.cursor.pick(inv, slot, modifier)
        self.origin = (inv, slot)

    def put(self, tag, inv, slot, modifier=0):
        over_volume, over_mass = self.cursor.preview(inv, slot, modifier)[2:]
        result, reason = self.cursor.click(inv, slot, modifier, self.editor, VOLUME if over_volume else MASS if over_mass else OK)
        self.out("call", tag, result, reason)
        return result

    def move(self, tag, a, i, b, j, pick_modifier=0, put_modifier=0):
        self.pick(a, i, pick_modifier)
        if self.put(tag, b, j, put_modifier) != 1:
            self.cursor.back(self.origin)

    def add(self, tag, name, inv, slot, modifier=0):
        self.cursor.name, self.cursor.count, self.cursor.is_stack, self.cursor.clicked = name, 1, False, None
        volume, mass, over_volume, over_mass = self.cursor.preview(inv, slot, modifier)
        self.out("preview", tag, volume, mass, over_volume, over_mass)
        if self.put(tag, inv, slot, modifier) != 1:
            self.cursor.drop()  # discarded
            self.cursor.is_stack, self.cursor.count = False, 0

    def run(self):
        pod, seat = self.pod, self.seats
        self.dump("vab-start", self.aboard())
        self.out("call", "pick-empty", 0, EMPTY_SLOT)
        self.out("call", "pick-no-slot", 0, NO_SLOT)
        self.out("call", "put-nothing", 0, NOTHING)
        self.out("call", "hold-tank", 1, 0)
        # the tank's packed volume (its ModuleCargoPart) is more than the pod holds
        assert self.game.cargo("fuelTankSmall")[1] > pod.volume_limit
        self.out("call", "put-tank", 0, VOLUME)
        self.add("lamp", "groundLight1", pod, 0)
        self.add("kits", "evaRepairKit", pod, 1)
        self.add("kit-2", "evaRepairKit", pod, 1)
        self.add("kit-fill", "evaRepairKit", pod, 1, 1)
        self.add("anchor", "groundAnchor", pod, 2)
        self.add("kit-kerbal", "evaRepairKit", seat[0], 0)
        self.dump("vab-filled", self.aboard())
        pod.slot[2] = None
        self.move("split", pod, 1, pod, 2)
        self.slots("split", pod)
        self.move("unsplit", pod, 2, pod, 1)
        self.slots("unsplit", pod)
        self.move("stack-whole", pod, 1, pod, 2, 1)
        self.slots("stack-whole", pod)
        self.add("kit-full", "evaRepairKit", pod, 2)
        self.add("kit-again", "evaRepairKit", pod, 2)
        self.slots("refill", pod)
        self.add("kerbal-volume", "groundAnchor", seat[2], 0)
        self.add("kerbal-lamps", "groundLight1", seat[2], 1, 1)
        self.slots("kerbal-lamps", seat[2])
        self.move("chute-out", seat[1], 0, pod, 1)
        self.move("lamp-volume", pod, 0, seat[1], 0)
        self.add("lamp-2", "groundLight1", pod, 0)
        self.dump("vab-end", self.aboard())
        self.dump("vab-reloaded", self.aboard())

        # the craft carries the pod's inventory; the seats' are the roster's
        self.editor = False
        # the game keeps no kerbal inventories (Difficulty.persistKerbalInventories = False, GameParameters.cs:787): seating a kerbal
        # at launch gives the default one again (PartCrewManifest.cs:74-77)
        self.seats = seat = [Inventory(self.game, pod.part, s.kerbal) for s in seat]
        self.dump("pad-start", self.aboard())
        self.move("pad-kit", pod, 2, seat[0], 1, 1)
        self.move("pad-kit-back", seat[0], 1, pod, 2, 1)
        self.pick(pod, 1)  # on the cursor at the quicksave, and back into its slot: now the last of the stored parts
        self.cursor.back(self.origin)
        self.out("held", "after-quicksave", "-", 0, 0, 0)
        self.dump("pad-saved", self.aboard())
        self.dump("pad-loaded", self.aboard())
        self.move("bill-lamp", pod, 0, seat[1], 0)
        self.dump("bill-lamp", self.aboard())
        self.move("bill-chute", pod, 1, seat[1], 1)
        self.dump("bill-chute", self.aboard())

        # the third kerbal steps out of the hatch: the pod is within 5 m, its own inventory came with it
        outside = Inventory(self.game, pod.part, seat[2].kerbal)
        outside.slot, outside.kerbal = seat[2].slot, ""
        self.dump("eva-hatch", self.aboard(seat[:2]) + [(outside, "kerbalEVA", IN_REACH | KERBAL)])
        self.move("eva-take", pod, 2, outside, 1, 1)
        self.dump("eva-took", self.aboard(seat[:2]) + [(outside, "kerbalEVA", IN_REACH | KERBAL)])
        seat[2].slot = outside.slot
        self.dump("boarded", self.aboard())

        # the second kerbal climbs down
        walker = Inventory(self.game, pod.part, seat[1].kerbal)
        walker.slot, walker.kerbal = seat[1].slot, ""
        self.dump("grounded", [(pod, pod.part, 0)] + [(s, pod.part, KERBAL) for s in (seat[0], seat[2])] + [(walker, "kerbalEVA", IN_REACH | KERBAL)])
        self.out("call", "far-pick", 0, REACH)
        deploy = [i for i, s in enumerate(walker.slot) if s and self.game.cargo(s[0])[4]]
        assert len(deploy) == 1
        self.out("call", "place-chute", 0, NOT_PLACEABLE)
        self.out("call", "place", 1, 0)
        self.out("placement", walker.slot[deploy[0]][0], 1, 1, 1)
        self.out("turned", 1)
        lamp = walker.slot[deploy[0]]
        walker.slot[deploy[0]] = None
        self.out("vessels", "placed", 1)
        self.slots("after-place", walker)
        self.out("retrieve-button", 1)
        # ModuleInventoryPart.HasCapacity (:1576-1588) weighs the kerbal's own part (KerbalEVA.cs:142-145, :5355: initialMass * massMultiplier)
        # with what it carries against the mass limit, not the part taken back
        assert walker.occupied()[1] + f32(f32(1.5) * f32(0.03)) <= walker.mass_limit
        walker.slot[walker.slot.index(None)] = lamp
        self.out("vessels", "retrieved", 0)
        self.slots("retrieved", walker)


def normal(lines):
    """Containers of a dump and their slots come in the host's part and crew order: compared as a set within each tag."""
    out, group = [], []
    for line in lines:
        kind = line.split("\t")[0]
        if kind in ("container", "slot"):
            group.append(line)
        else:
            out += sorted(group) + [line]
            group = []
    return out + sorted(group)


def main():
    a = argparse.ArgumentParser()
    for name in ("exe", "root", "data", "models", "craft", "work"):
        a.add_argument("--" + name, required=True)
    a = a.parse_args()
    shutil.rmtree(a.work, ignore_errors=True)
    saves = os.path.join(a.work, "ksp", "saves")
    os.makedirs(saves)
    result = os.path.join(a.work, "records.txt")
    run = subprocess.run([a.exe, a.root, a.data, a.models, saves, a.craft, a.models, result])
    if run.returncode != 0:
        print("capi_inventory failed: %d" % run.returncode)
        return 1
    with open(result, encoding="utf-8") as f:
        got = f.read().splitlines()

    game = Game(a.root)
    # the seats' kerbals in the order the pod holds them when the craft is loaded
    names = []
    for line in got:
        f = line.split("\t")
        if f[0] == "container" and f[1] == "vab-start" and f[2]:
            names.append(f[2])
    if len(names) != 3 or len(set(names)) != 3:
        print("expected three crew inventories in the VAB, got %r" % names)
        return 1
    script = Script(game, names, "mk1-3pod")
    script.run()

    construction = [line for line in got if line.startswith("construction\t")]
    got = [line for line in got if not line.startswith("construction\t")]
    want, have = normal(script.lines), normal(got)
    bad = 0
    for i in range(max(len(want), len(have))):
        w = want[i] if i < len(want) else "(none)"
        h = have[i] if i < len(have) else "(none)"
        if w != h:
            bad += 1
            if bad <= 20:
                print("line %d\n  expected %s\n  got      %s" % (i, w, h))
    # one engineer's weight limit on Kerbin's surface: PhysicsGlobals.ConstructionWeightLimit, no assisting kerbal
    _, open_, mode, assisting, limit, gravity, mass = construction[0].split("\t")
    for what, ok in (("open", open_ == "1"), ("mode", mode == "0"), ("assisting", assisting == "0"), ("weight limit", float(limit) == game.weight_limit),
                     # landed at the pad: Kerbin's GM / r^2 less the turning, r about 600 070 m (GetConstructionGee, EVAConstructionUtil.cs:9)
                     ("gravity", abs(float(gravity) - (3.5316e12 / 600070.0 ** 2 - (2.0 * math.pi / 21549.425) ** 2 * 600070.0)) < 0.002),
                     ("mass limit", abs(float(mass) / (float(limit) / float(gravity)) - 1.0) < 1e-12)):
        if not ok:
            bad += 1
            print("construction: %s is wrong: %s" % (what, construction[0]))
    print("%d records compared, %d construction values, %d differences" % (len(want), 6, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
