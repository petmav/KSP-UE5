#!/usr/bin/env python
"""WP-32b: the SYNTHETIC data of the EVA gates (capi.eva, tests/test_eva_host.cpp).

Run:  python -I core/tools/wp32b/make_test_data.py            (writes core/tests/data/wp32b)

Nothing here comes from the game's asset files. The repository has no kerbal prefab and its GameData mirror keeps zero-byte .mu files, so
the gates run on made-up shapes: every length below is a test's choice, and the numbers a gate expects are derived from the part configs,
Physics.cfg and the C# formulas (reference.py next to this file), never from these shapes. Written files:

  eva/kerbals.json             the form core/tools/wp32b/extract_eva_kerbals.py writes for the real prefabs, "synthetic": true
  pod.mu                       a stand-in for Squad/Parts/Command/Mk1-3Pod/Mk1-3.mu: a box for the body, a hatch on a boom LADDER_X from
                               the axis and a ladder below it that ends just above the pad (Kerbal X: LADDER_LENGTH)
  mucollider_reference.json    the model list of core/tests/data plus that pod (kspcore_game_config.reduced_model_dir)
  short_pod.mu                 another stand-in: the hatch at its side, the ladder only there, as on a real pod (eva_real.py)
  hatch/, capped/              WP-32c (capi.eva_hatch): pods with a hatch on top, under Kerbal X's parachute, and a made-up box for that
                               parachute. hatch/ has the boom hatch too (the second one), capped/ only the one on top
"""
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(CORE, "tools", "mucollider"))
import mu_colliders_reference as mu  # noqa: E402  (the repository's own .mu writer)

OUT = os.path.join(CORE, "tests", "data", "wp32b")
S = 0.7071067811865476
FACE_SHIP = (0.0, S, 0.0, S)  # +90 degrees about y: forward = the part's +x (the hatch is on the -x side)

LADDER_X = -4.6         # m from the pod's axis: outside the boosters and the launch clamps of the stock Kerbal X
HATCH_Y = 0.2           # m above the pod's origin
LADDER_TOP = 0.75
LADDER_LENGTH = 24.05   # to 0.2 m above the pad under the stock Kerbal X
# the other pod: the hatch on another side and at another height, so that nothing in a test can lean on where it is
SHORT_Z, SHORT_HATCH_Y, SHORT_LENGTH = 1.2, 0.35, 1.0  # it stands on the pad with its origin 0.45 m up: the ladder ends 0.2 m above it
FACE_BACK = (0.0, 1.0, 0.0, 0.0)  # 180 degrees about y: forward = the part's -z


def pod(x, y, z, facing, ladder_length):
    root = mu.mk_node("wp32b_pod", tag="Untagged", layer=0)
    body = mu.add(root, mu.mk_node("body", pos=(0, 0.35, 0), tag="Untagged", layer=0))
    body.colliders = [mu.mk_collider(mu.w17.BoxCollider2, False, size=(1.8, 1.6, 1.8), center=(0, 0, 0))]
    hatch = mu.add(root, mu.mk_node("Airlock", pos=(x, y, z), rot=facing, tag="Airlock", layer=21))
    hatch.colliders = [mu.mk_collider(mu.w17.BoxCollider2, True, size=(0.6, 0.8, 0.6), center=(0, 0, 0))]
    ladder = mu.add(root, mu.mk_node("Ladder", pos=(x, LADDER_TOP - ladder_length / 2, z), rot=facing, tag="Ladder", layer=21))
    ladder.colliders = [mu.mk_collider(mu.w17.BoxCollider2, True, size=(0.4, ladder_length, 0.4), center=(0, 0, 0))]
    return mu.write_mu(5, root)


# WP-32c: a hatch whose way out another part stands in. TOP_HATCH_Y is below the pod's top attach node (node_stack_top, 1.19319 in
# mk1-3.cfg); the made-up parachute box lies above that node, within the 1 m + 0.5 m the obstruction ray reaches (Part.cs:
# hatchObstructionCheckOutwardDistance 1.0, FlightEVA.cs:89-92) from 0.5 m under the hatch
TOP_HATCH_Y = 1.0
CHUTE_BOX_CENTER, CHUTE_BOX_SIZE = (0.0, 0.3, 0.0), (1.2, 0.5, 1.2)  # in the parachute's frame


def blocked_pod(side_hatch):
    root = mu.mk_node("wp32c_pod", tag="Untagged", layer=0)
    body = mu.add(root, mu.mk_node("body", pos=(0, 0.35, 0), tag="Untagged", layer=0))
    body.colliders = [mu.mk_collider(mu.w17.BoxCollider2, False, size=(1.8, 1.6, 1.8), center=(0, 0, 0))]
    hatches = [(0.0, TOP_HATCH_Y, 0.0, FACE_BACK)] + ([(LADDER_X, HATCH_Y, 0.0, FACE_SHIP)] if side_hatch else [])
    for x, y, z, facing in hatches:  # the first one is "the part's own airlock"
        hatch = mu.add(root, mu.mk_node("Airlock", pos=(x, y, z), rot=facing, tag="Airlock", layer=21))
        hatch.colliders = [mu.mk_collider(mu.w17.BoxCollider2, True, size=(0.6, 0.8, 0.6), center=(0, 0, 0))]
    if side_hatch:
        ladder = mu.add(root, mu.mk_node("Ladder", pos=(LADDER_X, LADDER_TOP - LADDER_LENGTH / 2, 0), rot=FACE_SHIP, tag="Ladder", layer=21))
        ladder.colliders = [mu.mk_collider(mu.w17.BoxCollider2, True, size=(0.4, LADDER_LENGTH, 0.4), center=(0, 0, 0))]
    return mu.write_mu(5, root)


def parachute_box():
    root = mu.mk_node("wp32c_chute", tag="Untagged", layer=0)
    body = mu.add(root, mu.mk_node("body", pos=CHUTE_BOX_CENTER, tag="Untagged", layer=0))
    body.colliders = [mu.mk_collider(mu.w17.BoxCollider2, False, size=CHUTE_BOX_SIZE, center=(0, 0, 0))]
    return mu.write_mu(5, root)


def write_blocked(ref, folder, side_hatch):
    os.makedirs(os.path.join(OUT, folder), exist_ok=True)
    files = {"pod.mu": blocked_pod(side_hatch), "chute.mu": parachute_box()}
    parts = {n: {"mu": {"origin": p["mu"]["origin"]}, "reduced": {"file": "../../" + p["reduced"]["file"]}} for n, p in ref["parts"].items()}
    for part, origin, name in (("mk1-3pod", "GameData/Squad/Parts/Command/Mk1-3Pod/Mk1-3.mu", "pod.mu"),
                               ("parachuteLarge", "GameData/Squad/Parts/Utility/parachuteMk16-XL/Mk16-XL.mu", "chute.mu")):
        parts[part] = {"mu": {"origin": origin}, "reduced": {"file": name, "sha256": hashlib.sha256(files[name]).hexdigest(), "synthetic": True}}
    for name, content in files.items():
        with open(os.path.join(OUT, folder, name), "wb") as f:
            f.write(content)
    with open(os.path.join(OUT, folder, "mucollider_reference.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"about": "core/tools/wp32b/make_test_data.py: the entries of ../../mucollider_reference.json, a SYNTHETIC mk1-3pod and parachuteLarge", "parts": parts}, f, indent=1)
        f.write("\n")
    return [folder + "/" + n for n in ("pod.mu", "chute.mu", "mucollider_reference.json")]


def collider(name, kind, roles, trigger=False, enabled=True, node=-1, under=-1, layer=17, pos=(0, 0, 0), **shape):
    c = {"name": name, "roles": roles, "ragdollNode": node, "underNode": node if under < 0 else under, "tag": "Untagged", "layer": layer, "isTrigger": trigger, "enabled": enabled,
         "position": list(pos), "rotation": [0, 0, 0, 1], "scale": [1, 1, 1], "kind": kind, "center": [0, 0, 0]}
    c.update({k: list(v) if isinstance(v, tuple) else v for k, v in shape.items()})
    return c


def kerbal():
    fields = re.findall(r"KSP_KERBAL_ANIM\((\w+)\)", open(os.path.join(CORE, "include", "ksp", "eva", "kerbal_animations.inc"), encoding="utf-8").read())
    once = {"packExtend", "packStow", "standUpFaceDown", "standUpFaceUp", "JumpFwdStart", "JumpFwdEnd", "JumpStillStart", "JumpStillEnd",
            "swimUpFaceDown", "swimUpFaceUp", "ladderGrabGrounded", "ladderGrabSuspended", "ladderPushOff", "ladderRelease", "flagPlant", "clamber"}
    clips, animations = {}, {}
    for f in fields:
        clip = {"length": 1.0, "wrapMode": (0 if f.startswith("Jump") else 1) if f in once else 2}  # UnityEngine.WrapMode Default / Once / Loop
        clips["syn_" + f] = clip
        clips["jp_syn_" + f] = clip
        animations[f] = {"animationName": "syn_" + f, "hasJpVariant": True, "scaleWithGravity": False, "speedAt1Gee": 1.0, "start": 0.0,
                         "end": 1.0, "layer": 5 if f in once else 0, "weight": 1.0, "CutAnimationTime": 0.0, "startExpressionTime": 0.0}
    return {
        "footPivot": [0, -0.269, 0],
        "ladderPivot": [0, 0.05, 0.12],
        "halfHeight": 0.269,  # the default in KerbalEVA.cs:698
        "crewCapacity": 1,
        "transforms": ["canopy", "cap", "base"],
        "helmetColliderSetup": {"helmetOnRadius": 0.2, "helmetOnCenter": [0, 0.12, 0], "helmetOffRadius": 0.15, "helmetOffCenter": [0, 0.12, 0]},
        "colliders": [
            collider("capsuleCollider", "Capsule", ["character", "body"], radius=0.14, height=0.538, direction=1),
            collider("helmetCollider", "Sphere", ["character", "helmet"], radius=0.2, center=(0, 0.12, 0)),
            collider("ladderCollider", "Capsule", ["ladder"], layer=21, radius=0.15, height=0.4, direction=1, center=(0, 0, 0.1)),
            collider("ladderTop", "Sphere", ["ladderTop"], trigger=True, layer=21, pos=(0, 0.25, 0.12), radius=0.02),
            collider("ladderBottom", "Sphere", ["ladderBottom"], trigger=True, layer=21, pos=(0, -0.2, 0.12), radius=0.02),
            collider("torso", "Sphere", ["otherPhysic"], node=0, radius=0.15),
            collider("helmetRig", "Sphere", ["otherPhysic"], under=0, pos=(0, 0.12, 0), radius=0.2),
            collider("legs", "Capsule", ["otherPhysic"], node=1, pos=(0, -0.15, 0), radius=0.1, height=0.238, direction=1),
            collider("arms", "Capsule", ["otherPhysic"], node=2, pos=(0, 0.02, 0), radius=0.06, height=0.5, direction=0),
        ],
        "ragdollNodes": [{"name": "torso", "position": [0, 0, 0], "root": False}, {"name": "legs", "position": [0, -0.15, 0], "root": False},
                         {"name": "arms", "position": [0, 0.02, 0], "root": False}],
        "syncLayers": [],
        "clips": clips,
        "animations": animations,
    }


def main():
    os.makedirs(os.path.join(OUT, "eva"), exist_ok=True)
    matrix = [0xffffffff if i != 21 else 1 << 17 | 1 << 21 for i in range(32)]  # layer 21 (part triggers) meets kerbals and itself only
    matrix = [m if i in (17, 21) else m & ~(1 << 21) for i, m in enumerate(matrix)]
    doc = {"schema": "ksp-ue5-eva/2", "synthetic": True, "layerCollisionMatrix": matrix, "about": "made-up shapes and clip lengths (core/tools/wp32b/make_test_data.py); not the game's values",
           "parts": {n: kerbal() for n in ("kerbalEVA", "kerbalEVAfemale")}}
    with open(os.path.join(OUT, "eva", "kerbals.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")
    ref = json.load(open(os.path.join(CORE, "tests", "data", "mucollider_reference.json"), encoding="utf-8"))
    data = pod(LADDER_X, HATCH_Y, 0, FACE_SHIP, LADDER_LENGTH)
    for name, content in (("pod.mu", data), ("short_pod.mu", pod(0, SHORT_HATCH_Y, SHORT_Z, FACE_BACK, SHORT_LENGTH))):
        with open(os.path.join(OUT, name), "wb") as f:
            f.write(content)
    parts = {n: {"mu": {"origin": p["mu"]["origin"]}, "reduced": {"file": "../" + p["reduced"]["file"]}} for n, p in ref["parts"].items()}
    parts["mk1-3pod"] = {"mu": {"origin": "GameData/Squad/Parts/Command/Mk1-3Pod/Mk1-3.mu"},
                         "reduced": {"file": "pod.mu", "sha256": hashlib.sha256(data).hexdigest(), "synthetic": True}}
    with open(os.path.join(OUT, "mucollider_reference.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"about": "core/tools/wp32b/make_test_data.py: the entries of ../mucollider_reference.json and a SYNTHETIC mk1-3pod", "parts": parts}, f, indent=1)
        f.write("\n")
    blocked = write_blocked(ref, "hatch", True) + write_blocked(ref, "capped", False)
    for p in ["eva/kerbals.json", "pod.mu", "mucollider_reference.json", "short_pod.mu"] + blocked:
        print(hashlib.sha256(open(os.path.join(OUT, p), "rb").read()).hexdigest(), p)


if __name__ == "__main__":
    main()
