#!/usr/bin/env python
"""WP-UE-16b: independent replay of the effects view of a hosted flight (ctest capi.fx_reference).

tests/capi/capi_fx.c writes a dump: the parts (part type and model transform names), in order every call the modules and the host made on
the parts' effects (Part.Effect, the FXGroup calls, Part.Start's fxGroups.begin / InitializeEffects, the per-frame Update, pause), and
after every frame the rows of kspcore_fx(). This program replays the calls on the Python model of KSP's effect classes of WP-UE-16a
(tools/wpue16/effects_reference.py, written from the decompiled C#, no code shared with the C++), with the answers the game data gives in
the repository's mirror, and compares every row of every frame bit for bit. The calls are inputs (the modules that make them are gated by
WP-UE-16a and the engine gates); the compared values are what the effects and the host make of them.

    python -I tools/wpue16b/fx_reference.py --mirror testdata/GameData-mirror --dump <build>/tests/capi_fx_work/fx_dump.tsv
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'wpue16'))
import effects_reference as R  # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'wpue16c'))
import legacy_fx as L  # noqa: E402  (WP-UE-16c)

f32, bits = R.f32, R.bits
SHIP_VOLUME = 0.5  # GameSettings.cs:1174
# GameSettings.SetDefaultValues (GameSettings.cs:1174-1178)
R.VOL.update({'Ship': 0.5, 'Voice': 0.5, 'Ambient': 0.5, 'Music': f32(0.35), 'UI': 0.5})


def from_bits(h):
    return struct.unpack('<f', struct.pack('<I', int(h, 16)))[0]


# ---- what the game data answers ---------------------------------------------------------------------------------------

class Data:
    def __init__(self, mirror):
        gd = os.path.join(mirror, 'GameData')
        self.clips, self.models = set(), set()
        for d, _, files in os.walk(gd):
            for f in files:
                stem, ext = os.path.splitext(f)
                url = os.path.relpath(os.path.join(d, stem), gd).replace('\\', '/')
                if ext.lower() in ('.wav', '.ogg'):
                    self.clips.add(url)
                elif ext.lower() in ('.mu', '.dae'):
                    self.models.add(url)
        self.parts = {}
        for _, node, effects in R.collect_parts(mirror):
            name = node.get('name')
            if name is not None:
                self.parts.setdefault(name.replace('_', '.'), (node, effects))
        self.nodes = {}  # part id -> model transform names by rig node

    def clip_exists(self, url):  # PartLoader.LoadSound for a bare name (Resources "Sounds/"), GameDatabase.GetAudioClip for a url
        return bool(url) and ('/' not in url or url in self.clips)

    def find(self, part_id, name):
        return [i for i, n in enumerate(self.nodes.get(part_id, [])) if n == name]


DATA = None


def install(data):
    global DATA
    DATA = data
    R.FIX_count = lambda part, tname: len(data.find(part, tname))
    R.FIX_active = lambda part, tname, idx: True
    R.FIX_clip_exists = data.clip_exists
    R.FIX_clip_length = lambda clip: 0.0  # the mirror's audio files are zero-byte stubs
    R.FIX_model = lambda name: (name in data.models, True, 0.0, 0.0, 0.0, 0.0, (0.0, 0.0, 0.0))  # .mu stubs: base values unknown
    R.FIX_prefab = lambda name: (True, True, 0, 0.0, 0.0, 0.0, (0.0, 0.0, 0.0))
    R.FIX_prefab_exists = lambda name: True
    play = R.Src.play

    def counted(self):
        self.plays = getattr(self, 'plays', 0) + 1
        play(self)
    R.Src.play = counted


# ---- FXGroup calls WP-UE-16a's scripts do not use ----------------------------------------------------------------------

def fade_step(g, now):
    """FXGroup.VolumeFade (FXGroup.cs:222), one resume of the coroutine."""
    if g.fade is None:
        return
    start, v0, v1, length = g.fade
    a = g.audio
    if a.playing and not now >= start + length:  # the float sum is compared unrounded (Mono)
        num = f32((start + length - now) / length)
        num = f32(num * num)
        a.volume = f32(num * v0 + v1 * (1.0 - num))
        return
    a.volume = v1
    if v1 == 0.0:
        a.stop()
    g.fade = None


def fade_call(g, value, length, now):
    """FXGroup.setActiveWithAudioFade (FXGroup.cs:173)."""
    if not g.valid:
        return
    for l in g.lights:
        l.enabled = value
    for p in g.ps:
        p.playing = value
        if value:
            p.plays += 1
    if g.sfx and g.audio is not None:
        g.audio.clip = g.sfx
        g.fade = (now, g.audio.volume, SHIP_VOLUME if value else 0.0, length)
        fade_step(g, now)
        if value and not g.audio.playing:
            g.audio.play()
            g.audio.elapsed = 0.0
    g.active = value


class Part:
    def __init__(self, part_id, name):
        self.id = part_id
        node, effects = DATA.parts.get(name, (None, []))
        self.env = R.Env(part_id)
        self.list = R.build_list(self.env, effects)
        self.node = node
        self.groups, self.order = L.groups_of(node, DATA.prefabs)
        # the modules' OnStart (before Part.Start's begin loop): ModuleEngines.SetupFXGroups
        L.setup_engines(node, self.groups, self.order, lambda name: len(DATA.find(part_id, name)))
        self.own = self.env.get_part_audio()
        self.started = False
        self.bursts = []

    def group(self, name):
        if name not in self.groups:
            self.groups[name] = L.Group(name)
            self.order.append(name)
        return self.groups[name]


def apply(part, group, name, op, has_a, a, b, idx, now):
    if group == 0:  # Part.Effect
        part.list.event(name, a if has_a else None, idx)
    elif group == 2:  # the host's calls
        if op == 'begin':  # Part.cs:1698 and :1783
            part.own.loop, part.own.volume, part.own.spatial = True, SHIP_VOLUME, 1.0
            for n in reversed(part.order):
                part.groups[n].begin(part.own)
            part.started = True
        elif op == 'init':
            part.list.initialize()
        elif op == 'update':
            part.list.update(a)
            for n in part.order:
                fade_step(part.groups[n], now)
        elif op == 'pause':  # Part.cs:4644
            part.own.volume = 0.0
            part.list.pause()
        elif op == 'unpause':
            part.own.volume = SHIP_VOLUME
            part.list.unpause()
    else:  # FXGroup
        g = part.group(name)
        g.now = now
        if op == 'active':
            g.set_active(a != 0.0)
        elif op == 'fade':
            fade_call(g, a != 0.0, b, now)
        elif op == 'power':
            g.set_power(a)
        elif op == 'powerLatch':
            g.set_power_latch(a)
        elif op == 'latch':
            if g.valid and a != 0.0:
                g.set_active(True)
                g.latch = True
        elif op == 'unlatch':
            g.unlatch()
        elif op == 'visualMinMax':
            g.minv, g.maxv, g.clamp = a, b, True
        elif op == 'burst':
            before = g.oneshots
            g.burst()
            if g.valid:  # ParticleSystem.Play() of every system of the group
                part.bursts += ['X\t%d|6|-1||%08x|%08x|%08x' % (part.id, 0, bits(1.0), 0)] * len(g.ps)
            if g.oneshots != before:  # AudioSource.PlayOneShot(sfx) on the part's source
                part.bursts.append('X\t%d|5|-1|%s|%08x|%08x|%08x' % (part.id, g.sfx, bits(g.audio.volume), bits(g.audio.pitch), 0))
        else:
            raise SystemExit('unknown group op ' + op)


# ---- the view ----------------------------------------------------------------------------------------------------------

def emitter_row(part, b, e, i):
    prefab = isinstance(b, R.PrefabParticleBase)
    model = b.prefab if prefab else b.model
    found = DATA.find(part.id, b.tname)
    node = found[i] if i < len(found) else -1
    flags = e['emit'] | e['playing'] << 1 | e['burst'] << 2 | (16 if prefab else 0)
    # the mirror's effect models are stubs: nothing is resolved, the emission / energy / velocity values stay zero
    return 'E\t%d|%s|%s|%s|%d|%d|%d|0|0|%08x|%08x|%08x|%08x|%08x|%08x|%08x|%08x' % (
        part.id, b.effect_name, b.NODE, model, i, node, flags, 0, 0, 0, 0, 0, bits(e['ep']), bits(e['enp']), bits(e['sp']))


def audio_row(part, s, node, legacy):
    flags = (1 if s.loop else 0) | (2 if s.playing else 0) | (4 if s.paused else 0) | legacy
    return 'A\t%d|%d|%s|%d|%08x|%08x|%08x|%08x|%08x|%d' % (part.id, flags, s.clip, node, bits(s.volume), bits(s.pitch), bits(s.spatial), bits(1.0),
                                                       bits(s.maxdist), getattr(s, 'plays', 0))


def part_rows(part):
    rows = []
    for _, behaviours in part.list.entries:
        for b in behaviours:
            found = DATA.find(part.id, getattr(b, 'tname', ''))
            sources = []
            if isinstance(b, (R.AudioFX, R.AudioSingleFX)):
                sources = [(s, -1) for s in b.sources]
            elif isinstance(b, R.AudioLoopFX):
                sources = [(b.src, -1)] if b.src is not None else []
            elif isinstance(b, R.AudioMultiFX):
                if b.source is not None:
                    sources = [(b.source, found[0] if found else -1)]
            elif isinstance(b, R.AudioMultiPooledFX):
                if b.source >= 0:
                    s = part.env.pool_arena[b.source]['src']
                    sources = [(s, found[s.tidx] if 0 <= s.tidx < len(found) else -1)]
            rows += [audio_row(part, s, node, 0) for s, node in sources]
            if isinstance(b, (R.ModelParticleBase, R.PrefabParticleBase)):
                rows += [emitter_row(part, b, e, i) for i, e in enumerate(b.emitters)]
    if part.own.clip:
        rows.append(audio_row(part, part.own, -1, 8))
    kinds = {'audioPlay': 1, 'audioStop': 2, 'emit': 3, 'play': 4}
    for ev in part.env.events:
        kind, effect, _, _, _, emitter, _, power = ev
        k = kinds.get(kind)
        if k is None:
            continue
        clip, volume, pitch, emitter_index = '', 0.0, 1.0, -1
        if k in (1, 2):
            clip, volume, pitch = part.sent[(effect, emitter)]
        else:
            emitter_index = emitter
        rows.append('X\t%d|%d|%d|%s|%08x|%08x|%08x' % (part.id, k, emitter_index, clip, bits(volume), bits(pitch), bits(power)))
    part.env.events = []
    rows += part.bursts
    part.bursts = []
    return rows


def watch_audio_events(data):
    """An audio event carries the source as it was at the call."""
    event = R.Env.event

    def recorded(self, beh, kind, tidx, emi, has_power, power):
        if kind in ('audioPlay', 'audioStop'):
            src = None
            for attr in ('sources',):
                for s in getattr(beh, attr, []) or []:
                    if s.id == emi:
                        src = s
            for attr in ('src', 'source'):
                s = getattr(beh, attr, None)
                if isinstance(s, R.Src) and s.id == emi:
                    src = s
            if src is None and isinstance(getattr(beh, 'source', None), int):
                src = self.pool_arena[beh.source]['src']
            if src is None:
                src = self.part_audio
            self.owner.sent[(beh.effect_name, emi)] = (src.clip, src.volume, src.pitch)
        event(self, beh, kind, tidx, emi, has_power, power)
    R.Env.event = recorded


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mirror', required=True)
    ap.add_argument('--dump', required=True)
    ap.add_argument('--fx-data', help='extraction root holding fx/particles.json (WP-UE-16c); without it nothing is resolved')
    ap.add_argument('--legacy-only', action='store_true', help='a craft without EFFECTS emitters (the Kerbal X)')
    args = ap.parse_args()
    data = Data(args.mirror)
    data.prefabs = L.Prefabs(args.fx_data)
    install(data)
    watch_audio_events(data)
    parts, order = {}, []
    pending, got, present = [], [], set()
    now, ticked = 0.0, False
    frames = rows_compared = calls = 0
    values = {'emitters': 0, 'audio': 0, 'events': 0}
    legacy_got, legacy_rows, legacy_playing = [], 0, 0
    with open(args.dump, encoding='utf-8') as f:
        for line in f:
            line = line.rstrip('\r\n')
            t = line.split('\t')
            if t[0] == 'C':
                pending.append((int(t[1]), int(t[2]), t[3], t[4], int(t[5]), from_bits(t[6]), from_bits(t[7]), int(t[8])))
            elif t[0] == 'P':
                pid = int(t[1])
                parts[pid] = (t[2], None)
                order.append(pid)
            elif t[0] == 'S':
                present = {int(x) for x in t[1:]}
            elif t[0] == 'N':
                data.nodes.setdefault(int(t[1]), []).append(t[4])
            elif t[0] == 'L':
                c = t[1].split('|')
                floats = [from_bits(x) for x in c[-10:]]
                exact = c[:-10]
                exact[5] = str(int(exact[5]) & ~L.HIDDEN)  # the model's own state, as NODE_HIDDEN of the emitters
                legacy_got.append(('|'.join(exact), floats[0:3], floats[3:7], floats[7:10]))
            elif t[0] in ('E', 'A', 'X'):
                if t[0] == 'E':
                    # NODE_HIDDEN (32) is the model's own state (WP-UE-10), not the effects': not compared here
                    cols = t[1].split('|')
                    cols[6] = str(int(cols[6]) & ~32)
                    line = 'E\t' + '|'.join(cols)
                got.append(line)
            elif t[0] == 'V':
                # the frame is complete (and its parts are known): replay its calls, then compare
                ticked = False
                for group, pid, name, op, has_a, a, b, idx in pending:
                    if pid not in parts:
                        continue  # a part that never reached the snapshot (a craft being loaded)
                    pname, part = parts[pid]
                    if part is None:
                        part = Part(pid, pname)
                        part.sent = {}
                        part.env.owner = part
                        parts[pid] = (pname, part)
                    if group == 2 and op == 'update' and not ticked:
                        now = f32(now + f32(0.02))  # Time.unscaledTime: the frame's real delta
                        ticked = True
                    apply(part, group, name, op, has_a, a, b, idx, now)
                    calls += 1
                pending = []
                want = []
                for pid in order:
                    part = parts[pid][1]
                    if part is None or not part.started:
                        continue
                    rows = part_rows(part)
                    if pid in present:  # a part that left the flight (destroyed, or its vessel unloaded) has no rows any more
                        want += rows
                if sorted(want) != sorted(got):
                    extra = sorted(set(got) - set(want))[:5]
                    missing = sorted(set(want) - set(got))[:5]
                    print('frame %s (view %d): %d rows, reference %d' % (t[1], frames, len(got), len(want)))
                    for r in extra:
                        print('  core only:      ' + r)
                    for r in missing:
                        print('  reference only: ' + r)
                    return 1
                for r in got:
                    values[{'E': 'emitters', 'A': 'audio', 'X': 'events'}[r[0]]] += 1
                legacy_want = []
                for pid in order:
                    part = parts[pid][1]
                    if part is not None and part.started and pid in present:
                        legacy_want += L.rows(pid, part.groups, part.order, lambda name, pid=pid: data.find(pid, name))
                error = L.compare(legacy_got, legacy_want)
                if error:
                    print('frame %s (view %d): %s' % (t[1], frames, error))
                    return 1
                legacy_rows += len(legacy_got)
                legacy_playing += sum(1 for r in legacy_got if int(r[0].split('|')[5]) & L.PLAYING)
                legacy_got = []
                rows_compared += len(got)
                frames += 1
                got = []
    print('capi.fx_reference: %d views, %d calls replayed, %d rows compared (%d emitter, %d audio, %d event), 0 mismatches' % (
        frames, calls, rows_compared, values['emitters'], values['audio'], values['events']))
    print('  legacy objects: %d rows compared, %d of them playing' % (legacy_rows, legacy_playing))
    emitters_ok = args.legacy_only or values['emitters'] > 0
    legacy_ok = not args.legacy_only or legacy_playing > 0
    return 0 if frames > 100 and emitters_ok and legacy_ok and values['audio'] > 0 and values['events'] > 0 else 1


if __name__ == '__main__':
    sys.exit(main())
