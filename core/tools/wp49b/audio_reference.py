"""WP-49b gate: the game's sound components written again from the decompiled C#, run over the same script as the core's
audio_trace program; every source's state after every frame must agree.

    python -I core/tools/wp49b/audio_reference.py <audio_trace exe> <audio_map.json> <script.txt>

Spec: MusicLogic.cs, PauseAudioFadeHandler.cs, AmbienceControl.cs, AlarmClockScenarioAudio.cs, VolumeNormalizer.cs,
AudioMuter.cs. Unity's coroutines are Python generators (run to the first yield at once, then once per frame after Update).
Not from the C#, shared with the port by definition: an AudioSource's clock (position advances by unscaled time x pitch while
playing), and the curves, which the script keeps piecewise linear.
"""
import json
import struct
import subprocess
import sys


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def clamp01(x):
    return 0.0 if x < 0.0 else 1.0 if x > 1.0 else x


class UnityRandom:
    def __init__(self, seed):
        self.s = [seed & 0xFFFFFFFF]
        for _ in range(3):
            self.s.append((self.s[-1] * 1812433253 + 1) & 0xFFFFFFFF)

    def range(self, lo, hi):
        if lo == hi:
            return lo
        x, y, z, w = self.s
        t = (x ^ (x << 11)) & 0xFFFFFFFF
        w = w ^ (w >> 19) ^ t ^ (t >> 8)
        self.s = [y, z, self.s[3], w]
        return lo + w % (hi - lo)


def ksp_random_first(seed):
    """new KSPRandom(seed).NextDouble(): .NET's subtractive generator with KSPRandom's second index starting at 31."""
    big = 2147483647
    arr = [0] * 56
    mj = 161803398 - abs(seed)
    arr[55], mk = mj, 1
    for i in range(1, 55):
        ii = 21 * i % 55
        arr[ii] = mk
        mk = mj - mk
        if mk < 0:
            mk += big
        mj = arr[ii]
    for _ in range(4):
        for i in range(1, 56):
            v = (arr[i] - arr[1 + (i + 30) % 55]) & 0xFFFFFFFF
            v -= 0x100000000 if v & 0x80000000 else 0
            arr[i] = v + big if v < 0 else v
    n = arr[1] - arr[32]
    if n < 0:
        n += big
    return n * 4.6566128752458e-10


def linear(keys, t):
    if t <= keys[0][0]:
        return keys[0][1]
    for a, b in zip(keys, keys[1:]):
        if t <= b[0]:
            return f32(a[1] + (b[1] - a[1]) * (t - a[0]) / (b[0] - a[0]))
    return keys[-1][1]


class Source:
    def __init__(self, clip=None, volume=1.0, pitch=1.0, alarm=False):
        self._clip, self.volume, self.pitch, self.alarm = clip, volume, pitch, alarm
        self.loop = self.started = self.paused = False
        self.time, self.plays, self.length = 0.0, 0, 0.0

    clip = property(lambda s: s._clip)

    def set_clip(self, c):
        if c != self._clip:
            self._clip = c
            self.stop()

    @property
    def playing(self):
        return self.started and not self.paused

    def play(self):
        if self._clip is None:
            return
        if self.paused:
            self.paused = False
            return
        self.started = True
        self.plays += 1

    def stop(self):
        self.started = self.paused = False
        self.time = 0.0

    def pause(self):
        if self.started:
            self.paused = True

    def vol(self, v):
        self.volume = f32(clamp01(v))


class Fade:
    """PauseAudioFadeHandler.cs"""

    def __init__(self, game, source):
        self.g, self.src = game, source
        self.clip, self.volume, self.time, self.loop = None, 0.0, 0.0, False
        self.paused = self.fading = False
        self.routine = None

    def pause_with_fade(self, duration, clip, volume, time, loop):
        if self.routine is not None:
            self.g.stop_routine(self.routine)
            self.fading = False
        self.paused = True
        self.routine = self.g.start(self.run(duration, clip, volume, time, loop))

    def run(self, duration, clip, volume, time, loop):
        self.fading = True
        self.clip, self.volume, self.loop = self.src.clip, self.src.volume, self.src.loop
        t = 0.0
        while t < duration:
            self.src.vol(f32(self.volume * clamp01(f32(1.0 - t / duration))))
            t = f32(t + self.g.i["udt"])
            yield
        self.src.vol(0.0)
        self.time = f32(self.src.time)
        self.src.set_clip(clip)
        self.src.time = time
        self.src.loop = loop
        self.src.play()
        t = 0.0
        while t < duration:
            self.src.vol(f32(volume * clamp01(f32(t / duration))))
            t = f32(t + self.g.i["udt"])
            yield
        self.src.vol(volume)
        self.routine = None
        self.fading = False

    def unpause(self):
        if self.routine is not None:
            self.g.stop_routine(self.routine)
            self.fading = False
        self.paused = False
        if self.clip is not None:
            self.routine = self.g.start(self.run(0.5, self.clip, self.volume, self.time, self.loop))


class Game:
    def __init__(self, doc):
        self.m = doc["music"]
        self.amb = doc["ambience"]
        self.cues = doc["cues"]
        self.lengths = {k: f32(v["length"]) for k, v in doc["clips"].items()}
        self.s = {"master": f32(0.8), "ambience": f32(0.5), "music": f32(0.4), "ui": f32(0.7), "normalizer": 0, "threshold": 1.0,
                  "response": 8.0}
        self.i = dict.fromkeys(["scene", "facility", "udt", "dt", "warp", "vessel", "home", "altitude", "ready", "atmosphere",
                                "camalt", "depth", "pressure", "packed", "srf", "gee", "map", "tick", "peak"], 0.0)
        self.i["localtime"] = 0.5
        self.a1, self.a2 = Source(), Source()
        src = self.amb["sources"]
        order = ["editorAmbience", "flightAmbienceHigh", "flightAmbienceLow", "airspeed", "gForceNoise"]
        self.editor, self.high, self.low, self.airspeed, self.gforce = [
            Source(src[n]["clip"], f32(src[n]["volume"]), f32(src[n]["pitch"])) for n in order]
        self.alarm = Source(alarm=True)
        self.all = [self.a1, self.a2, self.editor, self.high, self.low, self.airspeed, self.gforce, self.alarm]
        self.f1, self.f2 = Fade(self, self.a1), Fade(self, self.a2)
        self.set_volume = [1.0, 1.0]
        self.rng = UnityRandom(1234)
        self.routines = []
        self.time = 0.0
        self.paused = self.menu_once = self.from_settings = self.construction_once = self.play_list = self.muted = False
        self.before = [False, False]
        self.current = 2
        self.spawned = False
        self.listener = self.s["master"]
        self.sharpness = 8.0
        self.alarm_on, self.repeats, self.limit = False, 0, 0
        self.shots = []

    # ---- coroutines
    def start(self, gen):
        entry = [gen, None]  # generator, wake time
        if self.advance(entry):
            self.routines.append(entry)
        return entry

    def advance(self, entry):
        try:
            wait = next(entry[0])
        except StopIteration:
            return False
        entry[1] = None if wait is None else self.time + wait
        return True

    def stop_routine(self, entry):
        if entry in self.routines:
            self.routines.remove(entry)

    # ---- MusicLogic.cs
    def set_music_volume(self, v1, v2):
        self.set_volume = [v1, v2]
        self.a1.vol(v1)
        self.a2.vol(v2)

    def get_settings(self):
        if self.current == 6:
            self.set_music_volume(self.s["music"], self.s["ambience"])
        elif self.current != 5:
            self.set_music_volume(self.s["music"], self.s["music"])
        elif not self.spawned:
            self.set_music_volume(self.s["ambience"], self.s["ambience"])

    def on_pause(self):
        self.flight_stop()
        if self.spawned:
            self.before = [False, False]
            return
        self.before = [self.a1.playing, self.a2.playing]
        self.a1.pause()
        self.a2.pause()
        self.set_music_volume(0.0, 0.0)
        self.paused = True

    def on_unpause(self):
        self.flight_go()
        if self.before[0]:
            self.a1.play()
        if self.before[1]:
            self.a2.play()
        self.get_settings()
        self.paused = False

    def on_request(self, scene):
        self.muted = True
        self.paused = False
        self.current = scene
        self.get_settings()
        if scene == 2:
            if not self.from_settings:
                self.reset_const()
                self.a1.stop()
                self.a2.stop()
        elif scene != 3:
            self.a1.stop()
            self.a2.stop()

    def on_loaded(self, scene):
        self.spawned = False
        self.start(self.level_loaded(scene))
        if scene == 7:
            self.flight_go()
        if scene == 6:
            self.editor.loop = True
            self.editor.play()
        if scene != 21:
            self.muted = False

    def level_loaded(self, level):
        if 10 <= level <= 17:
            return
        self.paused = False
        if level not in (3, 2):
            self.a1.stop()
            self.a2.stop()
        yield
        yield
        if level == 21:
            self.a1.stop()
            self.start(self.play_from(self.m["missionBuilderPlayList"]))
        elif level == 2:
            if not self.from_settings:
                self.menu_music()
            else:
                self.from_settings = False
        elif level == 3:
            self.from_settings = True
            if not self.a1.playing:
                self.a1.play()
        elif level == 4:
            self.theme(self.a1, self.m["credits"])
        elif level == 5:
            self.reset_const()
            self.loop_clip(self.a1, self.m["spaceCenterAmbienceDay"], True)
            self.loop_clip(self.a2, self.m["spaceCenterAmbienceNight"], True)
            self.start(self.play_space_center())
        elif level == 6:
            self.construction(self.i["facility"])
        elif level == 7:
            self.reset_const()
            self.a1.stop()
            self.a2.stop()
            self.start(self.play_flight())
        elif level == 8:
            self.loop_clip(self.a1, self.m["trackingAmbience"], False)

    def theme(self, src, clip):
        src.set_clip(clip)
        src.loop = False
        src.time = 0.0
        src.play()

    def loop_clip(self, src, clip, randomize):
        src.set_clip(clip)
        src.loop = True
        src.time = f32(f32(ksp_random_first(int(self.i["tick"]))) * self.lengths[clip]) if randomize else 0.0
        src.play()

    def menu_music(self):
        if not self.menu_once:
            self.theme(self.a1, self.m["menuTheme"])
            self.start(self.wait_and_loop(self.lengths[self.m["menuTheme"]]))
            self.menu_once = True
        else:
            self.loop_clip(self.a1, self.m["menuAmbience"], False)

    def wait_and_loop(self, delay):
        yield delay
        if self.i["scene"] in (2, 3):
            self.a1.set_clip(self.m["menuAmbience"])
            self.a1.loop = True
            self.a1.play()

    def play_space_center(self):
        while self.i["scene"] == 5:
            if self.paused:
                yield
            if self.i["warp"]:
                step = f32(self.i["udt"] * 2.0)
                for a in (self.a1, self.a2):
                    a.vol(0.0 if abs(a.volume) <= step else f32(a.volume - step))
                yield
                continue
            t = f32(self.i["localtime"])
            if self.a1.playing and not self.f1.paused and not self.f1.fading:
                self.a1.vol(f32(self.set_volume[0] * linear(self.m["dayVolumeCurve"], t)))
            if self.a2.playing and not self.f2.paused and not self.f2.fading:
                self.a2.vol(f32(self.set_volume[1] * linear(self.m["nightVolumeCurve"], t)))
            yield

    def construction(self, facility):
        if not self.construction_once:
            self.a1.stop()
            self.editor_ambience(facility)
            self.start(self.play_from(self.m["constructionPlaylist"]))
            self.construction_once = True

    def editor_ambience(self, facility):
        if facility == 1:
            self.loop_clip(self.a2, self.m["VABAmbience"], True)
        elif facility == 2:
            self.loop_clip(self.a2, self.m["SPHAmbience"], True)

    def play_from(self, clips):
        if len(clips) <= 0:
            return
        while True:
            self.play_list = self.i["scene"] in (6, 21)
            if not self.a1.playing and self.play_list:
                self.theme(self.a1, clips[self.rng.range(0, len(clips))])
            yield
            if not self.play_list:
                break

    def play_flight(self):
        yield 2.0
        clips = self.m["spacePlaylist"]
        while self.i["scene"] == 7:
            while self.paused:
                yield
            if self.i["vessel"]:
                if self.i["home"]:
                    if self.i["altitude"] > self.m["flightMusicSpaceAltitude"] and clips:
                        index = self.rng.range(0, len(clips))
                        if not self.a1.playing:
                            self.theme(self.a1, clips[index])
                    elif self.a1.playing:
                        self.a1.stop()
                elif not self.a1.playing:
                    index = self.rng.range(0, len(clips))
                    self.theme(self.a1, clips[index])
            else:
                self.a1.stop()
            yield

    def reset_const(self):
        self.a2.stop()
        self.construction_once = False
        self.play_list = False

    def set_facility(self, theme):
        names = ["astroComplexAmbience", "researchComplexAmbience", "missionControlAmbience", "adminFacilityAmbience"]
        if theme >= 0:
            self.spawned = True
            self.f1.pause_with_fade(0.5, self.m[names[theme]], self.s["music"], 0.0, True)
            self.f2.pause_with_fade(0.5, None, self.set_volume[1], 0.0, True)
        elif self.spawned:
            self.spawned = False
            self.f1.unpause()
            self.f2.unpause()

    def editor_switch(self, facility):
        self.i["facility"] = facility
        self.a2.stop()
        self.editor_ambience(facility)

    # ---- AmbienceControl.cs
    def flight_go(self):
        for a in (self.low, self.high):
            a.loop = True
            a.play()
            a.vol(0.0)
        for a in (self.airspeed, self.gforce):
            a.loop = True
            a.vol(0.0)
            a.play()

    def flight_stop(self):
        for a in (self.high, self.low, self.airspeed, self.gforce):
            a.stop()

    def on_switch(self, frm, to):
        if frm == 7:
            self.flight_stop()
        elif frm == 6:
            self.editor.stop()

    def ambience_update(self):
        i = self.i
        if not i["ready"]:
            return
        if not i["atmosphere"]:
            for a in (self.airspeed, self.low, self.high, self.gforce):
                a.vol(0.0)
            return
        cam = f32(f32(i["camalt"]) / i["depth"])
        atm = f32(i["pressure"] / 101.325)
        setting = 0.0 if i["map"] else self.s["ambience"]
        gain = f32(self.amb["ambienceGain"])
        srf = f32(i["srf"])
        if not i["packed"]:
            self.airspeed.pitch = f32(f32(0.3) + min(f32(srf / 250.0), 2.0))
            self.airspeed.vol(f32(max(f32(0.1), min(f32(srf / 150.0), 3.0)) * atm))
            self.airspeed.vol(f32(self.airspeed.volume * setting))
        else:
            self.airspeed.vol(0.0)
        for a, curve in ((self.low, "flightLowAltitudeCurve"), (self.high, "flightHighAltitudeCurve")):
            a.vol(f32(linear(self.amb[curve], cam) * atm * gain))
            a.vol(f32(a.volume * setting))
        if not i["packed"]:
            g = abs(f32(f32(i["gee"]) - 1.0))
            shape = clamp01(f32(f32(g / 10.0) ** 2))
            self.gforce.vol(f32(shape * atm * gain))
            self.gforce.vol(f32(self.gforce.volume * setting))
        else:
            self.gforce.vol(0.0)

    # ---- VolumeNormalizer.cs, AlarmClockScenarioAudio.cs
    def normalizer_update(self):
        target = self.s["master"]
        if self.s["normalizer"]:
            self.sharpness = self.s["response"]
            level = abs(f32(self.i["peak"]))
            volume = f32(self.s["threshold"] / level) if level > self.s["threshold"] else 1.0
            target = f32(volume * self.s["master"])
        t = clamp01(f32(self.sharpness * self.i["dt"]))
        self.listener = clamp01(f32(self.listener + (target - self.listener) * t))

    def alarm_update(self):
        if self.alarm.playing or not self.alarm_on:
            return
        self.repeats += 1
        if self.repeats < self.limit:
            self.alarm.play()
            return
        self.alarm_on = False

    def play_alarm(self, name, length, repeats):
        self.alarm.stop()
        self.alarm.set_clip(name if "/" in name else "Squad/Alarms/Sounds/" + name)
        self.alarm.length = f32(length)
        self.alarm.loop = False
        self.alarm.vol(self.s["ui"])
        self.repeats, self.limit, self.alarm_on = 0, repeats, True
        self.alarm.play()

    def cue(self, name):
        key = "EditorLogic.partGrabClip" if name == "KspUi.click" else name
        found = key if key in self.cues else next((k for k in sorted(self.cues) if k.split(".")[-1] == key), None)
        if found is None:
            return 0
        volume = 1.0 if found.startswith("StageManager.") else self.s["ui"]
        self.shots.append((name if name == "KspUi.click" else found, self.cues[found], volume))
        return 1

    # ---- one frame
    def update(self):
        self.time += f32(self.i["dt"])
        for a in self.all:
            if not a.playing:
                continue
            length = a.length if a.alarm else self.lengths.get(a.clip, 0.0)
            a.time += f32(self.i["udt"]) * abs(a.pitch)
            if a.time < length:
                continue
            if a.loop and length > 0.0:
                a.time %= length
            else:
                a.started, a.time = False, 0.0
        self.ambience_update()
        self.normalizer_update()
        self.alarm_update()
        for entry in list(self.routines):
            if entry not in self.routines or (entry[1] is not None and self.time < entry[1]):
                continue
            if not self.advance(entry):
                self.routines.remove(entry)


def run(doc, script):
    g = Game(doc)
    out, frame = [], 0
    for line in script.splitlines():
        p = line.split()
        if not p or p[0].startswith("#"):
            continue
        op, args = p[0], p[1:]
        if op == "in":
            key, v = args[0], float(args[1])
            if key in ("normalizer", "threshold", "response"):
                g.s[key] = f32(v)
            else:
                g.i[key] = f32(v) if key in ("udt", "dt", "camalt", "peak") else v
        elif op == "request":
            g.on_request(int(args[0]))
        elif op == "switch":
            g.on_switch(int(args[0]), int(args[1]))
        elif op == "loaded":
            g.on_loaded(int(args[0]))
        elif op == "pause":
            g.on_pause()
        elif op == "unpause":
            g.on_unpause()
        elif op == "volumes":
            master, _, ambience, music, ui, _ = [f32(float(x)) for x in args]
            g.s.update(master=master, ambience=ambience, music=music, ui=ui)
            g.listener = clamp01(master)
            g.set_music_volume(music, music)
            g.get_settings()
        elif op == "facility":
            g.set_facility(int(args[0]))
        elif op == "editorswitch":
            g.editor_switch(int(args[0]))
        elif op == "cue":
            out.append(("C", frame, g.cue(args[0])))
        elif op == "alarm":
            g.play_alarm(args[0], float(args[1]), int(args[2]))
        elif op == "stopalarm":
            g.alarm.stop()
            g.alarm_on = False
        elif op == "frames":
            for _ in range(int(args[0])):
                g.update()
                out.append(("F", frame, g.listener, int(g.muted), int(g.alarm_on)))
                for n, a in enumerate(g.all):
                    out.append(("S", frame, n, a.clip or "-", int(a.started), int(a.paused), int(a.loop), a.volume, a.pitch,
                                a.time, a.plays))
                out.extend(("O", frame) + shot for shot in g.shots)
                g.shots = []
                frame += 1
        else:
            raise ValueError(line)
    return out


def main():
    exe, map_path, script_path = sys.argv[1:4]
    with open(map_path, encoding="utf-8") as f:
        doc = json.load(f)
    with open(script_path, encoding="utf-8") as f:
        script = f.read()
    got = subprocess.run([exe, map_path, script_path], capture_output=True, text=True, check=True).stdout.splitlines()
    want = run(doc, script)
    worst, bad, values = 0.0, 0, 0
    for n in range(max(len(got), len(want))):
        g = got[n].split() if n < len(got) else []
        w = list(want[n]) if n < len(want) else []
        same = len(g) == len(w)
        for a, b in zip(g, w):
            values += 1
            if isinstance(b, float):
                d = abs(float(a) - b)
                worst = max(worst, d)
                same = same and d <= 2e-6
            else:
                same = same and a == str(b)
        if not same:
            bad += 1
            if bad <= 8:
                print("row %d: core %s\n        reference %s" % (n, " ".join(g), w))
    print("%d rows, %d values, %d rows differ, largest float difference %.3g" % (len(want), values, bad, worst))
    return 1 if bad or not want else 0


if __name__ == "__main__":
    sys.exit(main())
