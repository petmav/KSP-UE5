#!/usr/bin/env python3
"""WP-34a: the synthetic flight scenario of the interior gate (no game data in it). `python scenario.py <out.txt>` writes the text the
C++ dump (interior_dump) reads; interior_reference.py imports FRAMES etc. from here, so both sides start from the same inputs and
never from each other's outputs."""
import sys

# one line per frame: dt alt vs hdg throttle pitch roll yaw radar hft speedMode(0 orbit 1 surface 2 target) obt srf tgt g rcs sas gear
# atmDensity verticalSpeed
FRAMES = []
_base = [
    (0.02, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, -1.0, 3.5, 1, 174.9, 0.0, 0.0, 1.0, 0, 0, 1, 1.2),
    (0.02, 75.0, 3.0, 90.0, 1.0, 0.5, -0.5, 0.25, -1.0, 7.0, 1, 250.0, 31.5, 0.0, 2.5, 1, 1, 0, 1.19),
    (0.10, 812.5, 42.0, 135.5, 0.75, 1.0, 1.0, -1.0, 800.0, -1.0, 0, 640.25, 402.0, 0.0, 9.5, 0, 1, 0, 0.9),
    (0.50, 1234.0, -7.5, 350.0, 0.25, -1.0, -0.25, 1.0, 1100.0, -1.0, 1, 1500.0, 1250.0, 0.0, 0.2, 1, 0, 1, 0.5),
    (0.02, 34567.0, -250.0, 5.0, 0.0, -0.3, 0.7, 0.0, 33000.0, -1.0, 2, 2295.5, 2100.0, 55.5, 4.0, 0, 0, 0, 0.001),
    (1.00, 100000.0, 1500.0, 180.0, 0.6, 0.0, 0.0, 0.0, 99000.0, -1.0, 0, 12345.0, 11111.0, 0.0, 0.0, 1, 1, 1, 0.0),
    (0.02, 75000.0, 0.0, 181.0, 0.6, 0.0, 0.0, 0.0, 74000.0, -1.0, 1, 2300.0, 10500000.0, 0.0, 1.0, 0, 0, 0, 0.0),
    (0.02, -5.0, -0.25, 270.0, 0.1, 0.1, 0.1, 0.1, -2.0, 4.0, 2, 0.05, 0.02, 0.05, 1.0, 0, 0, 0, 1.3),
]
for rep in range(2):
    FRAMES.extend(_base)

# button events applied before the frame of that number: (frame, "tap"|"drag", space, target transform, dx, dy)
BUTTONS = [
    (2, "tap", "*", "toggleButton", 0.0, 0.0),
    (3, "tap", "*", "button", 0.0, 0.0),
    (5, "drag", "*", "throttleLever", 4.0, 2.0),
    (6, "tap", "*", "toggleButton", 0.0, 0.0),
    (7, "tap", "*", "button", 0.0, 0.0),
    (9, "drag", "*", "throttleLever", -50.0, -50.0),
    (10, "tap", "*", "toggleButton", 0.0, 0.0),
]

# the camera script: per frame: dt, mouse look (button 1 held), mouse X, mouse Y, wheel, middle button held, female, seat
CAMERA = [
    (0.02, 0, 0.0, 0.0, 0.0, 0), (0.02, 1, 1.0, 0.5, 0.0, 0), (0.10, 1, 5.0, -20.0, 0.0, 0), (0.02, 1, -9.0, 40.0, 0.1, 0),
    (0.02, 0, 3.0, 3.0, -0.3, 0), (0.05, 0, 0.0, 0.0, 0.0, 1), (0.50, 0, 0.0, 0.0, 2.0, 0), (0.02, 0, 0.0, 0.0, -5.0, 0),
]

# seat cases on the space "Mk1-3" (3 seats): initial (name, seatIdx) crew, then operations
SEAT_SPACE = "Mk1-3"
SEAT_CASES = [
    ([("A", -1), ("B", 2), ("C", -1)], [("remove", "B"), ("add", "D"), ("respawn",), ("remove", "A"), ("remove", "D"), ("addat", "E", 0), ("addat", "F", 7)]),
    ([("A", 5), ("B", -1)], [("add", "C"), ("add", "D"), ("add", "E")]),
    ([], [("add", "A"), ("addat", "B", 2), ("add", "C"), ("add", "D"), ("remove", "B"), ("respawn",)]),
]


def write(path):
    with open(path, "w", newline="\n") as f:
        for fr in FRAMES:
            f.write("frame " + " ".join(repr(float(x)) for x in fr) + "\n")
        for b in BUTTONS:
            f.write("button %d %s %s %s %r %r\n" % b)
        for c in CAMERA:
            f.write("camera " + " ".join(repr(float(x)) for x in c) + "\n")
        for i, (crew, ops) in enumerate(SEAT_CASES):
            f.write("case %d %s\n" % (i, SEAT_SPACE))
            for n, s in crew:
                f.write("crew %s %d\n" % (n, s))
            for op in ops:
                f.write("op " + " ".join(str(x) for x in op) + "\n")
            f.write("endcase\n")


if __name__ == "__main__":
    write(sys.argv[1])
