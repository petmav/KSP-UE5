"""Independent Python port of the decisions of VesselAutopilotUI.cs (LateUpdate) and PatchRendering.cs (relativity, node visibility).

Writes core/tests/data/wpue02_panels.csv, replayed by core/tests/test_flight_panels.cpp.

    python -I core/tools/wpue02/flight_panels_reference.py
"""
import itertools
import pathlib
import random

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT = ROOT / "core/tests/data/wpue02_panels.csv"
LOCAL_TO_BODIES, ENTRY, EXIT, RELATIVE, DYNAMIC = range(5)
INITIAL, FINAL, ENCOUNTER, ESCAPE, MANEUVER, IMPACT = range(6)


def sas_ui(buttons, active, sas, controllable, eva, enabled, mode, can):
    """buttons: list of [shown, interactable, state]; returns (ui visible, disable, set mode)"""
    if not (sas and controllable and not eva):
        return False, False, -1
    if not active:
        return False, enabled, -1
    if len(active) == 1:
        buttons[0][0] = buttons[0][2] = True
        for b in buttons[1:]:
            b[0] = False
        return True, False, 0 if mode != 0 else -1
    for j, b in enumerate(buttons):
        b[0] = j in active
        if b[0]:
            b[1] = bool(can >> j & 1)
            if b[1]:
                b[2] = mode == j
    return True, False, -1


def relativity(mode, final, parent, is_main, focus):
    if mode == RELATIVE and final:
        mode = ENTRY
    return LOCAL_TO_BODIES if parent or is_main or focus else mode


def nodes(visible, start, end, ecc, t_ap, t_pe, t0, t1, speed2, per, radius):
    n = 0
    if visible and end in (ENCOUNTER, ESCAPE):
        n |= 4
    if visible and ecc < 1.0 and t_ap > 0 and (t0 + t_ap < t1 or end == FINAL) and (start != INITIAL or not speed2 < 25.0):
        n |= 1
    if visible and t_pe > 0 and (t0 + t_pe < t1 or end == FINAL) and per > radius:
        n |= 2
    if visible and (start == ENCOUNTER or end == MANEUVER):
        n |= 8
    return n


def mask(buttons, pick):
    return sum(1 << i for i, b in enumerate(buttons) if pick(b))


lines = ["# written by core/tools/wpue02/flight_panels_reference.py (VesselAutopilotUI.cs:50, PatchRendering.cs:316, :483)"]
rng = random.Random(20261222)
levels = [[], [0], [0, 1, 2], [0, 1, 2, 3, 4], list(range(7)), list(range(10))]
buttons = [[True, True, False] for _ in range(10)]
buttons[0][2] = True  # Start: SetButtonTrue(0)
active = levels[0]
for step in range(600):  # the button objects keep their state from frame to frame, so the rows are one sequence
    if step % 20 == 0:
        active = levels[rng.randrange(len(levels))]
    sas, controllable, eva, enabled = rng.random() < 0.85, rng.random() < 0.9, rng.random() < 0.05, rng.random() < 0.5
    mode, can = rng.randrange(10), rng.getrandbits(10)
    ui, disable, set_mode = sas_ui(buttons, active, sas, controllable, eva, enabled, mode, can)
    lines.append("S,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d" % (
        sum(1 << i for i in active), sas, controllable, eva, enabled, mode, can, ui, disable, set_mode,
        mask(buttons, lambda b: b[0]), mask(buttons, lambda b: b[1]), mask(buttons, lambda b: b[2])))
for mode, final, parent, is_main, focus in itertools.product(range(5), (0, 1), (0, 1), (0, 1), (0, 1)):
    lines.append("R,%d,%d,%d,%d,%d,%d" % (mode, final, parent, is_main, focus, relativity(mode, final, parent, is_main, focus)))
for row in range(3000):
    visible = rng.random() < 0.9
    start, end = rng.randrange(6), rng.randrange(6)
    ecc = rng.choice([0.0, 0.5, 0.999, 1.0, 1.5])
    t_ap, t_pe = rng.choice([-5.0, 0.0, 10.0, 200.0]), rng.choice([-5.0, 0.0, 10.0, 200.0])
    t0, t1 = 1000.0, 1000.0 + rng.choice([5.0, 100.0, 500.0])
    vel = rng.choice([0.0, 4.0, 5.0, 2000.0])
    sma = rng.choice([-2000000.0, 1000.0, 600000.0, 700000.0, 2000000.0])
    per = (1.0 - ecc) * sma
    radius = 600000.0
    lines.append("N,%d,%d,%d,%r,%r,%r,%r,%r,%r,%r,%d" % (
        visible, start, end, ecc, t_ap, t_pe, t0, t1, vel, sma,
        nodes(visible, start, end, ecc, t_ap, t_pe, t0, t1, vel * vel, per, radius)))
OUT.write_bytes(("\n".join(lines) + "\n").encode())
print(len(lines) - 1, "rows")
