"""WP-UE-11e: the colour of ground points near the space center, computed from the game's ground shader and the extracted textures,
beside what the shell's picture shows there.

The points come from the test KspUe5.Light.Flight (Saved/Shots/wpue11f/ground_points.txt): for each, seen straight down from 300 m,
the screen pixel, the quad's place, the vertex data, the normal the pixel was lit with and the sun. This script shares no code with the
material: the shader "Terrain/PQS/PQS Main Shader - Triplanar Zoom Rotation" as KspCreateSurfaceMaterials.cpp describes it is written
out again in Python, on the textures and numbers of the game's material, and lit by the game's sum
albedo * (ambient + intensity * diffuse) + intensity * highlight in gamma space, with the diffuse and highlight terms of Unity's Standard
shader that the game's one holds (print_shader.py). Needs Pillow.

    python -I ue5\\Tools\\ground_colour_check.py ue5\\GameAssets ue5\\Saved\\Shots\\wpue11f\\ground_points.txt
"""
import json
import math
import os
import sys

from PIL import Image

MATERIAL = os.path.join("materials", "sharedassets9_555_KerbinLocalSpaceHighQuality.json")   # PQS.highQualitySurfaceMaterial
FOV, ROWS, DISTANCE = 60.0, 720, 300.0


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def normalize(a):
    n = math.sqrt(dot(a, a))
    return [x / n for x in a]


def smoothstep(a, b, x):
    t = min(max((x - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)


class Texture:
    def __init__(self, path):
        img = Image.open(path).convert("RGBA")
        self.mips = []
        while True:
            self.mips.append((img.width, img.height, img.load()))
            if img.width == 1 and img.height == 1:
                break
            img = img.resize((max(img.width // 2, 1), max(img.height // 2, 1)), Image.BOX)

    def bilinear(self, level, u, v):
        w, h, px = self.mips[level]
        x, y = u * w - 0.5, v * h - 0.5
        x0, y0 = math.floor(x), math.floor(y)
        fx, fy = x - x0, y - y0
        out = [0.0] * 4
        for dx, wx in ((0, 1 - fx), (1, fx)):
            for dy, wy in ((0, 1 - fy), (1, fy)):
                p = px[(x0 + dx) % w, (y0 + dy) % h]
                for c in range(4):
                    out[c] += p[c] / 255.0 * wx * wy
        return out

    def sample(self, u, v, footprint):
        """footprint: how much of a tile one screen pixel covers."""
        lod = min(max(math.log2(max(footprint * self.mips[0][0], 1e-9)), 0.0), len(self.mips) - 1.0)
        lo = int(lod)
        a = self.bilinear(lo, u, v)
        if lo + 1 >= len(self.mips):
            return a
        b = self.bilinear(lo + 1, u, v)
        return [x + (y - x) * (lod - lo) for x, y in zip(a, b)]


def ground(point, m, textures):
    f, c = m["floats"], m["colors"]
    origin, local = point["origin"], point["local"]
    p0 = [origin[1], origin[2], origin[0]]
    p1 = [local[1], local[2], local[0]]
    n = normalize(point["normal"])
    n = [n[1], n[2], n[0]]
    w = [max(abs(x) ** 10, 1e-5) for x in n]
    w = [x / sum(w) for x in w]
    factor, last, nxt, count = f["_factor"], 1.0, 1.0, 0
    while nxt < DISTANCE and count < 15:
        last, nxt, count = nxt, nxt * factor, count + 1
    between = smoothstep(f["_factorBlendWidth"] * factor, (1 - f["_factorBlendWidth"]) * factor, DISTANCE / last)
    height, slope_data = point["data"]
    above_low = smoothstep(f["_lowStart"], f["_lowEnd"], height)
    high = smoothstep(f["_highStart"], f["_highEnd"], height)
    low, mid = 1 - above_low, above_low - high
    slope = min(max(slope_data * f["_steepPower"], 0.0), 1.0)
    flat, cliff = [0.0] * 4, [0.0] * 3
    pixel = 2 * DISTANCE * math.tan(math.radians(FOV / 2)) / ROWS
    for k, part in ((0, 1 - between), (1, between)):
        if part <= 0.002:
            continue
        angle = math.radians(f["_factorRotation"] * (count - 1 + k))
        si, co = math.sin(angle), math.cos(angle)
        scale = last if k == 0 else last * factor
        for i, pair in enumerate(((2, 1), (2, 0), (0, 1))):
            side = w[i] * part
            if w[i] <= 0.005:
                continue
            o2, l2 = [p0[a] for a in pair], [p1[a] for a in pair]
            turn = lambda x: (x[0] * co + x[1] * si, x[1] * co - x[0] * si)   # noqa: E731
            to, tl = turn(o2), turn(l2)
            u, v = (to[0] / scale) % 1.0 + tl[0] / scale, (to[1] / scale) % 1.0 + tl[1] / scale
            for name, weight in (("_lowTex", low), ("_midTex", mid), ("_highTex", high)):
                if weight > 0.004:
                    s = textures[name].sample(u, v, pixel / scale)
                    for ch in range(4):
                        flat[ch] += s[ch] * weight * side
            if slope > 0.004:
                s = textures["_steepTex"].sample(u, v, pixel / scale)
                for ch in range(3):
                    cliff[ch] += s[ch] * side
    colour = [x / 255.0 for x in point["colour"]]
    grey = dot(colour, (0.299, 0.587, 0.114))
    tint = c["_tintColor"]
    tinted = [(grey + (colour[ch] - grey) * f["_saturation"] - tint[ch] * tint[3]) * f["_contrast"] + tint[ch] * tint[3]
              for ch in range(3)]
    mixed = [flat[ch] * tinted[ch] + (cliff[ch] - flat[ch] * tinted[ch]) * slope for ch in range(3)]
    ramp = textures["_fogColorRamp"]
    far = ramp.bilinear(0, min(max(-dot(normalize(point["radial"]), point["sun"]), 0.5 / 512), 1 - 0.5 / 512), 0.5)
    haze = 1 - math.exp(DISTANCE * f["_globalDensity"] * math.exp(-6.75 * 100.0 / 150000.0))
    shine = 1 - max(c["_specularColor"][:3])
    return [min(max((mixed[ch] + (far[ch] - mixed[ch]) * haze) * f["_albedoBrightness"] * shine, 0.0), 1.0) for ch in range(3)], min(max(flat[3], 0.0), 1.0)


def standard(n, v, l, spec, smooth):
    """Unity's Standard shader (BRDF1, gamma space) for a light of 1: what the albedo gets and the highlight."""
    h = normalize([a + b for a, b in zip(l, v)])
    nl, nv, nh, lh = max(dot(n, l), 0.0), abs(dot(n, v)), max(dot(n, h), 0.0), max(dot(l, h), 0.0)
    rough = 1 - smooth
    fd90 = 0.5 + 2 * lh * lh * rough
    diffuse = nl * (1 + (fd90 - 1) * (1 - nl) ** 5) * (1 + (fd90 - 1) * (1 - nv) ** 5)
    a = max(rough * rough, 0.002)
    vis = 0.5 / (nl * (nv * (1 - a) + a) + nv * (nl * (1 - a) + a) + 1e-5)
    d = a * a / (nh * nh * (a * a - 1) + 1) ** 2
    return diffuse, [math.sqrt(max(vis * d, 1e-4)) * nl * (s + (1 - s) * (1 - lh) ** 5) for s in spec]


def main():
    assets, points = sys.argv[1], sys.argv[2]
    with open(os.path.join(assets, MATERIAL), encoding="utf-8") as fh:
        m = json.load(fh)
    names = ("_lowTex", "_midTex", "_highTex", "_steepTex", "_fogColorRamp")
    textures = {n: Texture(os.path.join(assets, m["textures"][n]["texture"])) for n in names}
    rows, light = [], None
    with open(points, encoding="utf-8-sig") as fh:
        for line in fh:
            t = line.split()
            if not t:
                continue
            if t[0] == "light":
                light = [float(x) for x in t[1:]]
                continue
            d = {}
            keys = {"seen": 3, "origin": 3, "local": 3, "normal": 3, "colour": 3, "data": 2, "bent": 3, "radial": 3, "sun": 3,
                    "distance": 1, "height": 1}
            i = 2
            while i < len(t):
                k = t[i]
                d[k] = [float(x) for x in t[i + 1:i + 1 + keys[k]]]
                i += 1 + keys[k]
            rows.append(d)
    ambient, intensity = light[:3], light[3]
    print("ambient %.4f %.4f %.4f, sun %.3f" % (*ambient, intensity))
    print("pt   computed (game)   shown (shell)   difference   N.L  smoothness")
    worst, total = 0.0, [0.0, 0.0, 0.0]
    for index, d in enumerate(rows):
        bent = d["bent"]
        if all(-0.001 <= x <= 1.001 for x in bent) and abs(math.sqrt(sum((2 * x - 1) ** 2 for x in bent)) - 1) < 0.02:
            bent = [2 * x - 1 for x in bent]
        ndl = max(dot(normalize(bent), d["sun"]), 0.0)
        albedo, smooth = ground(d, m, textures)
        diffuse, shine = standard(normalize(bent), normalize(d["radial"]), d["sun"], m["colors"]["_specularColor"][:3], smooth)
        want = [255.0 * min(albedo[ch] * (ambient[ch] + intensity * diffuse) + intensity * shine[ch], 1.0) for ch in range(3)]
        diff = [d["seen"][ch] - want[ch] for ch in range(3)]
        worst = max(worst, max(abs(x) for x in diff))
        total = [a + abs(b) for a, b in zip(total, diff)]
        print("%2d   %3.0f %3.0f %3.0f       %3.0f %3.0f %3.0f     %+4.0f %+4.0f %+4.0f   %.3f  %.2f"
              % (index, *want, *d["seen"], *diff, ndl, smooth))
    print("mean difference %.1f %.1f %.1f of 255, worst %.1f" % (*[x / len(rows) for x in total], worst))


if __name__ == "__main__":
    main()
