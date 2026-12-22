"""WP-UE-16c: independent model of the legacy effect objects (kspcore_fx_legacy) for ctest capi.fx*_reference, written from the
decompiled C# (PartLoader.cs:824-888, FXGroup.cs, ModuleEngines.cs:917-1127), sharing no code with the C++.

One GameObject per fx_* line, shared by the groups the line names; ModuleEngines.SetupFXGroups clones them per group and thrust
transform (Instantiate keeps the local values and drops the parent), AutoPlaceFXGroup puts the clones under the thrust transform and
destroys the originals of the flameout / power / running groups. The prefab values come from <data>/fx/particles.json (the file the
core reads too: an input of both, here a SYNTHETIC one); without it every object is unresolved.
"""
import json
import math
import os

import effects_reference as R

f32, bits = R.f32, R.bits

# KSPCORE_FX_LEGACY_* (kspcore_fx.h)
PARTICLE, LIGHT, UNKNOWN = 1, 2, 0
PLAYING, ENABLED, KEEP_POS, PLACED, DETACHED, RESOLVED, SIZES, HIDDEN = 1, 2, 4, 8, 16, 32, 64, 128


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def quat_rotate(q, v):
    x, y, z, w = q
    return quat_mul(quat_mul(q, (v[0], v[1], v[2], 0.0)), (-x, -y, -z, w))[:3]


def from_up(up):
    """transform.up = up: the shortest rotation taking (0, 1, 0) to up. Antiparallel: the axis is Unity's choice, not modelled."""
    n = math.sqrt(sum(c * c for c in up))
    if n < 1e-5:
        return (0.0, 0.0, 0.0, 1.0)
    u = [c / n for c in up]
    d = u[1]
    if d < -1.0 + 1e-6:
        return None
    q = (u[2], 0.0, -u[0], 1.0 + d)  # cross((0,1,0), u), 1 + dot
    m = math.sqrt(sum(c * c for c in q))
    return tuple(c / m for c in q)


class Obj:
    def __init__(self, kind, prefab, path):
        self.kind, self.prefab, self.path = kind, prefab, path
        self.pos, self.rot, self.scale = (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), (1.0, 1.0, 1.0)
        self.holder = None  # (pos, rot, scale) of the prefab root a child object hangs under
        self.flags = RESOLVED
        self.tname, self.tindex = '', -1
        self.destroyed = False
        self.power = 0.0
        self.playing = False
        self.plays = 0
        self.smin = self.smax = self.lmin = self.lmax = 0.0
        self.two = False
        self.enabled = True
        self.intensity = 0.0 if kind == LIGHT else 1.0
        self.up = None  # the line's up, for an original whose rotation is antiparallel

    def instantiate(self):
        c = Obj(self.kind, self.prefab, self.path)
        c.__dict__.update(self.__dict__)
        c.holder, c.playing, c.plays, c.tname, c.tindex, c.up = None, False, 0, '', -1, None
        c.flags = (c.flags | DETACHED) & ~PLACED
        return c


class Prefabs:
    def __init__(self, data_dir):
        self.prefabs = None
        if data_dir:
            with open(os.path.join(data_dir, 'fx', 'particles.json'), encoding='utf-8') as f:
                self.prefabs = json.load(f)['prefabs']

    def instantiate(self, name):
        """The objects one fx_ line adds (PartLoader.cs:838 ff.), in prefab-local values."""
        if self.prefabs is None or name not in self.prefabs:
            o = Obj(PARTICLE, name, '')
            o.flags &= ~RESOLVED
            return [o]
        objs = self.prefabs[name]['objects']
        root = objs[0]
        picked = [root] if root['particleSystem'] else [x for x in objs if x['particleSystem'] and x['active']]
        kind = PARTICLE
        if not picked and root['light']:
            picked, kind = [root], LIGHT
        out = []
        for x in picked:
            o = Obj(kind, name, x['path'])
            o.pos = tuple(f32(v) for v in x['position'])
            o.rot = tuple(f32(v) for v in x['rotation'])
            o.scale = tuple(f32(v) for v in x['scale'])
            o.root_scale = tuple(f32(v) for v in root['scale'])
            if kind == PARTICLE:
                base = x['particleSystem']['base']
                o.smin, o.smax = f32(base['startSizeMin']), f32(base['startSizeMax'])
                o.lmin, o.lmax = f32(base['startLifetimeMin']), f32(base['startLifetimeMax'])
            else:
                o.intensity = f32(x['light']['intensity'])
            out.append(o)
        return out


class Group(R.FXGroup):
    """R.FXGroup over shared objects: ps holds the particle objects, lights the light objects."""

    def set_power(self, pwr):
        super().set_power(pwr)
        if self.valid:
            for o in self.ps + self.lights:
                o.power = self.power

    def set_power_latch(self, pwr):
        super().set_power_latch(pwr)
        if self.latch and self.valid:
            for o in self.ps + self.lights:
                o.power = self.power


def part_scale(node):
    """PartLoader.cs:664-671 and :727: num2 = rescaleFactor, or scale x rescaleFactor."""
    num = f32(1.25)
    v = node.get('rescaleFactor')
    if v is not None:
        num = f32(float(v))
    num2 = num
    for k, v in node.values:
        if k in ('scale', 'exportScale'):
            num2 = f32(f32(float(v)) * num)
    return num2


def groups_of(node, prefabs):
    """Part.OnLoad's four groups, then the fx_ lines, then the sound_ lines."""
    order = ['prelaunch', 'activate', 'active', 'deactivate']
    groups = {n: Group(n) for n in order}

    def group(n):
        if n not in groups:
            groups[n] = Group(n)
            order.append(n)
        return groups[n]

    if node is None:
        return groups, order
    num2 = part_scale(node)
    for k, v in node.values:
        if not k.startswith('fx'):
            continue
        a = v.split(',')
        if len(a) < 7:
            continue
        pos = tuple(f32(f32(float(a[i])) * num2) for i in (0, 1, 2))
        up = tuple(f32(f32(float(a[i])) * num2) for i in (3, 4, 5))
        keep = len(a) > 7 and a[7].strip() == 'true'
        objects = prefabs.instantiate(k)
        for o in objects:
            if keep:
                o.flags |= KEEP_POS
            if o.path == '':
                o.pos, o.rot, o.up = pos, from_up(up), up
            else:
                o.holder = (pos, from_up(up), getattr(o, 'root_scale', (1.0, 1.0, 1.0)))
        for t in (x.strip() for x in a[6:]):
            if t == 'true':
                continue
            g = group(t)
            g.ps += [o for o in objects if o.kind == PARTICLE]
            g.lights += [o for o in objects if o.kind == LIGHT]
    for k, v in node.values:
        if k.startswith('sound') and R.FIX_clip_exists(k):
            for text in v.split(','):
                t = text.strip()
                if t not in groups:
                    group(text).sfx = k
                else:
                    groups[t].sfx = k
    return groups, order


def setup_engines(node, groups, order, count_transforms):
    """ModuleEngines.InitializeFX -> SetupFXGroups (ModuleEngines.cs:942) of every legacy ModuleEngines of the part."""
    for m in (node.nodes if node is not None else []):
        if m.name != 'MODULE' or m.get('name') != 'ModuleEngines':
            continue

        def add(name):
            if name not in groups:
                groups[name] = Group(name)
                order.append(name)
            return groups[name]

        originals = {n: groups.get(n) for n in ('flameout', 'engage', 'disengage', 'running', 'power')}
        for n in ('flameout', 'engage', 'disengage', 'running', 'power'):  # HijackFX (:917): unused clones
            if originals[n] is not None:
                g = add('thruster_' + n)
                g.ps += [o.instantiate() for o in originals[n].ps]
                g.lights += [o.instantiate() for o in originals[n].lights]
                g.sfx = originals[n].sfx
        tname = (m.get('thrustVectorTransformName') or 'thrustTransform').strip()
        offset = tuple(f32(float(x)) for x in (m.get('fxOffset') or '0,0,0').split(','))
        for i in range(count_transforms(tname)):
            for kind, title in (('flameout', 'Flameout'), ('running', 'Running'), ('power', 'Power')):
                src = originals[kind]
                if src is None:
                    continue
                g = add('thruster_%s%d' % (title, i))
                g.ps += [o.instantiate() for o in src.ps]
                g.lights += [o.instantiate() for o in src.lights]
                # AutoPlaceFXGroup (:1085)
                lights = g.lights if originals['flameout'] is not None else []
                for o in lights + g.ps:
                    o.flags = (o.flags | PLACED) & ~DETACHED
                    o.tname, o.tindex = tname, i
                    if not o.flags & KEEP_POS:
                        o.pos = offset
                    o.rot = (0.0, 0.0, 0.0, 1.0)
                for o in g.ps:
                    s = math.sin(math.radians(45.0))
                    o.rot = (-s, 0.0, 0.0, s)  # Rotate(-90, 0, 0) from identity
        for n in ('flameout', 'power', 'running'):
            if originals[n] is not None:
                for o in originals[n].ps + originals[n].lights:
                    o.destroyed = True
                originals[n].ps, originals[n].lights = [], []


def rows(part_id, groups, order, find_nodes):
    """(exact columns, rotation or None, up) per live object of the part."""
    seen, listed = {}, []
    for n in order:
        for o in groups[n].ps + groups[n].lights:
            if o.destroyed:
                continue
            if id(o) not in seen:
                seen[id(o)] = len(listed)
                listed.append((o, [n]))
            else:
                listed[seen[id(o)]][1].append(n)
    out = []
    for o, names in listed:
        flags = o.flags
        kind = o.kind if flags & RESOLVED else UNKNOWN
        node = -1
        if o.tname:
            found = find_nodes(o.tname)
            node = found[o.tindex] if o.tindex < len(found) else -1
        vals = [0.0] * 4
        intensity, plays = 0.0, 0
        if o.kind == PARTICLE:
            flags |= (PLAYING if o.playing else 0) | (SIZES if o.two else 0)
            vals, plays = [o.smin, o.smax, o.lmin, o.lmax], o.plays
        else:
            flags |= ENABLED if o.enabled else 0
            intensity = o.intensity
        pos, rot, scale = o.pos, o.rot, o.scale
        if o.holder is not None:
            hpos, hrot, hscale = o.holder
            rotated = quat_rotate(hrot, [hscale[i] * pos[i] for i in range(3)])
            pos = tuple(f32(hpos[i] + rotated[i]) for i in range(3))
            rot = quat_mul(hrot, rot)
            scale = tuple(f32(hscale[i] * scale[i]) for i in range(3))
        exact = '%d|%s|%s|%s|%d|%d|%d|%d|%s|%08x|%08x|%08x|%08x|%08x|%08x|%d' % (
            part_id, o.prefab, o.path, ','.join(names), kind, flags, node, o.tindex, o.tname, bits(o.power),
            bits(vals[0]), bits(vals[1]), bits(vals[2]), bits(vals[3]), bits(intensity), plays)
        out.append((exact, o.holder is not None, pos, rot, scale, o.up))
    return out


def compare(got, want):
    """got: parsed L rows (exact, pos, rot, scale). Positions and scales exact (1e-5 for a child composite), rotations to 1e-6."""
    if len(got) != len(want):
        return 'legacy rows: core %d, reference %d' % (len(got), len(want))
    remaining = list(want)
    for exact, pos, rot, scale in got:
        for i, (e, child, wpos, wrot, wscale, up) in enumerate(remaining):
            if e != exact:
                continue
            tol = 1e-5 if child else 0.0
            if any(abs(a - b) > tol for a, b in zip(pos, wpos)) or any(abs(a - b) > tol for a, b in zip(scale, wscale)):
                continue
            if wrot is None:  # up = -y: only where the y axis goes is compared
                n = math.sqrt(sum(c * c for c in up))
                if any(abs(a - b / n) > 1e-6 for a, b in zip(quat_rotate(rot, (0.0, 1.0, 0.0)), up)):
                    continue
            elif abs(abs(sum(a * b for a, b in zip(rot, wrot))) - 1.0) > 1e-6:
                continue
            del remaining[i]
            break
        else:
            same = [w for w in remaining if w[0].split('|')[:4] == exact.split('|')[:4]]
            return 'no reference row for\n  core: %s %s %s %s\n  near: %s' % (exact, pos, rot, scale, same[:2])
    return None
