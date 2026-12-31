# WP-UE-71: an independent Python port of OverlayGenerator.CreateTexture (decompiled Assembly-CSharp/OverlayGenerator.cs) for
# core/tests/test_map_overlay.cpp. Writes core/testdata/reference/wpue71_overlay.json: for a few settings over a synthetic abundance
# function (the same one in the test) the FNV-1a 64 of the RGBA bytes and some pixels. Run: python -I overlay_reference.py
import json
import math
import os
import struct


def f32(v):
    return struct.unpack("f", struct.pack("f", v))[0]


class KspRandom:
    """KSPRandom.cs: System.Random's seeding, its own sampling (second index starts at 31)."""

    def __init__(self, seed):
        big = 2147483647
        sub = abs(seed)
        arr = [0] * 56
        mj = 161803398 - sub
        arr[55] = mj
        mk = 1
        for i in range(1, 55):
            ii = (21 * i) % 55
            arr[ii] = mk
            mk = mj - mk
            if mk < 0:
                mk += big
            mj = arr[ii]
        for _ in range(4):
            for i in range(1, 56):
                arr[i] -= arr[1 + (i + 30) % 55]
                arr[i] = ((arr[i] + 2**31) % 2**32) - 2**31
                if arr[i] < 0:
                    arr[i] += big
        self.arr, self.i, self.p = arr, 0, 31

    def next(self, n):
        self.i = self.i + 1 if self.i < 55 else 1
        self.p = self.p + 1 if self.p < 55 else 1
        r = self.arr[self.i] - self.arr[self.p]
        if r < 0:
            r += 2147483647
        self.arr[self.i] = r
        return int(r * 4.6566128752458e-10 * n)


def clamp01(v):
    return 0.0 if v < 0 else (1.0 if v > 1 else v)


def lerp(a, b, t):
    t = clamp01(t)
    return tuple(f32(a[k] + (b[k] - a[k]) * t) for k in range(4))


def scaled(c, k):
    return tuple(f32(c[n] * k) for n in range(4))


class Tex:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.p = bytearray(w * h * 4)

    def at(self, x, y):
        return ((y % self.h) * self.w + (x % self.w)) * 4

    def get(self, x, y):
        o = self.at(x, y)
        return tuple(f32(self.p[o + k] / 255.0) for k in range(4))

    def set(self, x, y, c):
        o = self.at(x, y)
        for k in range(4):
            self.p[o + k] = int(f32(f32(clamp01(c[k]) * 255.0) + 0.5))


def rem(a, b):
    return math.fmod(a, b)


def rad2lat(r):
    n = rem(r, math.pi * 2)
    if n < 0:
        n = math.pi * 2 + n
    n2 = rem(n, math.pi)
    if n2 > math.pi / 2:
        n2 = math.pi - n2
    if n > math.pi:
        n2 = -n2
    return n2 / math.pi * 180.0


def rad2lon(r):
    n = rem(r, math.pi * 2)
    if n < 0:
        n = math.pi * 2 + n
    n2 = rem(n, math.pi * 2)
    if n2 > math.pi:
        n2 = math.pi * 2 - n2
    if n > math.pi:
        n2 = -n2
    return n2 / math.pi * 180.0


def scan_point(lon, lat):
    x, y = lon, f32(lat - 90.0)
    x = f32(180.0 - lon) if lon <= 180.0 else f32((lon - 180.0) * -1.0)
    x = f32(x - 90.0)
    if x < -180.0:
        x = f32(x + 360.0)
    clat = rem(y + 180.0 + 90.0, 180.0) - 90.0
    clon = rem(x + 360.0 + 180.0, 360.0) - 180.0
    return f32(clon * math.pi / 180.0), f32(clat * math.pi / 180.0)


def abundance(lat, lon, bypass):
    a = (math.floor(lat) + 90) * 7 + (math.floor(lon) + 180) * 3
    return f32((a % 101) / 400.0 + (0.01 if bypass else 0.0))


def create(cfg, style, mode, cutoff, color, lo, hi, seed):
    rng = KspRandom(seed)
    h = cfg["MapResolution"]
    w = h * 2
    spacing = int(2 ** cfg["InterpolationLevel"])
    lon_step, lat_step = f32(360.0 / w), f32(180.0 / h)
    if mode != 0:
        d = [color[k] - 1.0 for k in range(4)]
        color = (1.0, 0.0, 1.0, 1.0) if sum(v * v for v in d) < 9.99999944e-11 else (
            f32(1 - color[0]), f32(1 - color[1]), f32(1 - color[2]), color[3])
    if abs(f32(hi - lo)) < 1e-9:
        hi, lo = f32(hi * f32(1.1)), f32(lo * f32(0.9))
    start = scaled(color, f32(cfg["LoColor"]))[:3] + (f32(cfg["LoOpacity"]),)
    end = scaled(color, f32(cfg["HiColor"]))[:3] + (f32(cfg["HiOpacity"]),)

    def get_lerp(step):
        if step == 0:
            return 0.5
        return f32(f32(step / 100.0) + rng.next(100 - step * 2) / 100.0)

    def get_point(x, y, bypass):
        lon, lat = rad2lon(x), rad2lat(y)
        low = f32(lo + hi * (cutoff / 100.0))
        a = abundance(lat, lon, bypass)
        if a <= low:
            return 0.0
        return f32(f32(a - low) / f32(hi - low))

    def get_color(point):
        if not point > 1e-9:
            return (0.0, 0.0, 0.0, 0.0)
        a = f32((f32(cfg["HiOpacity"]) * 2) / 2.0)
        if mode == 3:
            return (f32(2 * point), 0.0, f32(2 * (1 - point)), a)
        if mode == 2:
            return (f32(2 * point), f32(2 * (1 - point)), 0.0, a)
        return lerp(start, end, point)

    tex = Tex(w, h)

    def interpolate(fuzzy, x_off, y_off, step, x_only=False):
        for i in range(y_off, h + y_off, 2 * step):
            for j in range(x_off, w + x_off, 2 * step):
                left = j - step + (w if j - step < 0 else 0)
                right = j + step - (w if j + step >= w else 0)
                below = max(i - step, 0)
                above = min(i + step, h - 1)
                ls = step * 2 if fuzzy else 0
                a = lerp(tex.get(j, below), tex.get(j, above), get_lerp(ls))
                b = lerp(tex.get(right, i), tex.get(left, i), get_lerp(ls))
                if x_off == y_off:
                    a = lerp(tex.get(left, below), tex.get(right, above), get_lerp(ls))
                    b = lerp(tex.get(right, below), tex.get(left, above), get_lerp(ls))
                if x_only:
                    a = b
                tex.set(j, i, lerp(a, b, get_lerp(ls)))

    for i in range(h):
        for j in range(w):
            pixel = (0.0, 0.0, 0.0, 0.0)
            if j % spacing == 0 and i % spacing == 0:
                x, y = scan_point(f32(lon_step * j), f32(lat_step * i))
                pixel = get_color(get_point(x, y, False))
            tex.set(j, i, pixel)
    x, y = scan_point(89.0, 89.0)
    point = get_point(x, y, True)
    for k in range(cfg["CapPixels"]):
        for col in range(w):
            c = get_color(point)
            tex.set(col, k, c)
            tex.set(col, h - k, c)
    step = spacing // 2
    while step > 1:
        interpolate(True, step, step, step)
        interpolate(True, 0, step, step)
        interpolate(True, step, 0, step)
        step //= 2
    grid = f32(cfg["GridWeight"])
    if style == 1:
        interpolate(True, 1, 0, 1, x_only=True)
        for i in range(1, h, 2):
            for j in range(w):
                tex.set(j, i, scaled(tex.get(j, i + 1), grid))
    if style == 2:
        for i in range(h):
            for j in range(w):
                if i % 2 or j % 2:
                    tex.set(j, i, scaled(tex.get(j, i + 1), grid))
    if style == 3:
        interpolate(True, 1, 1, 1)
        interpolate(True, 0, 1, 1)
        interpolate(True, 1, 0, 1)
    return tex


def fnv(data):
    h = 0xcbf29ce484222325
    for b in data:
        h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
    return "%016x" % h


def main():
    base = {"MapResolution": 64, "InterpolationLevel": 3, "LoOpacity": 0.5, "HiOpacity": 0.75, "GridWeight": 0.5, "LoColor": 0.01,
            "HiColor": 1.5, "CapPixels": 8, "FilterMode": 2}
    cases = []
    for name, style, mode, cutoff, color, seed, res in (
            ("lines_mono", 1, 0, 0, (0.2, 0.4, 0.8, 1.0), 12345, 64), ("dots_inverse", 2, 1, 20, (1.0, 1.0, 1.0, 1.0), 7, 64),
            ("solid_green", 3, 2, 50, (0.9, 0.1, 0.3, 1.0), 99, 64), ("solid_blue_ksp_size", 3, 3, 0, (0.9, 0.1, 0.3, 1.0), 5, 256)):
        cfg = dict(base, MapResolution=res)
        if res == 256:
            cfg.update(InterpolationLevel=4, CapPixels=32)
        color = tuple(f32(c) for c in color)
        t = create(cfg, style, mode, cutoff, color, f32(0.02), f32(0.25), seed)
        pixels = {("%d,%d" % (x, y)): list(t.p[t.at(x, y):t.at(x, y) + 4]) for x, y in ((0, 0), (5, 9), (64, 32), (100, 41), (3, 61))}
        cases.append({"name": name, "config": cfg, "style": style, "mode": mode, "cutoff": cutoff, "color": list(color),
                      "min": f32(0.02), "max": f32(0.25), "seed": seed, "fnv1a64": fnv(t.p), "pixels": pixels})
    out = os.path.join(os.path.dirname(__file__), "..", "..", "testdata", "reference", "wpue71_overlay.json")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", newline="\n") as f:
        json.dump({"origin": "core/tools/wpue71/overlay_reference.py (decompiled Assembly-CSharp/OverlayGenerator.cs)", "cases": cases}, f, indent=1)
        f.write("\n")


if __name__ == "__main__":
    main()
