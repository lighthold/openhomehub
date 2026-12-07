# Tipping and sliding estimate for the Orb Mini under a tap on the screen and a press on its lower front edge.
# Volumes and centres of mass of the printed parts and of the bought parts' stand-ins are SolidCraft's measurements
# (checks.py writes them to checks.json); the bought parts' masses are data-sheet values or estimates (see README).
# Nothing loose: the weight is the printed plastic (100% infill) and the parts.
#
# The ball stands on its puck, whose underside is covered by a soft silicone disc; it tips about the edge of that disc
# (taken 1 mm in from the puck's edge). For every load the script tries every edge of that outline and reports the
# smallest force that tips it: a tap pushes square to the glass (into the screen), a finger pressing straight down on
# the bezel's lower front edge pushes down. It slides when the tap's level part beats the friction (which the tap's
# downward part helps).
#
# Usage: python3 stability.py work/checks.json   (RHO=1.24 for PLA, INFILL=0.95 for a print that is 95% solid)
import json
import math
import os
import sys

import gen_mini as g

G = 9.81
RHO = float(os.environ.get("RHO", 1.27))       # PETG g/cm3 (the owner's value; PLA 1.24)
FILL = float(os.environ.get("INFILL", 1.0))    # 100% infill, counted as solid
MU = (("bare PETG", 0.35), ("harder rubber", 0.6), ("soft silicone", 0.95))   # on a wooden desk; soft rubber on dry
                                                # wood is 0.95 (engineerlaboratory.com friction table)
DISC_IN = 1.0                                   # the silicone disc's contact edge, in from the puck's edge
# before (main a9cfb01): 95% of solid PLA, 12.7 g of steel balls at 4.2 g/cm3 and two M4 plugs, on the D47 foot
BEFORE = {"mass": 132, "centre": 3.58, "top": 1.22, "bottom": math.inf, "down": 3.08, "slide": 2.34}

with open(sys.argv[1] if len(sys.argv) > 1 else "work/checks.json") as f:
    report = json.load(f)
bodies = report["bodies"]

parts = []                      # (name, grams, (y, z) world)
for name in g.PRINTED:
    b = bodies[name]
    parts.append((name.lower(), b["volume_mm3"] / 1000 * RHO * FILL, tuple(b["com"][1:])))


def at(*names):
    """Volume-weighted centre of mass of some stand-ins, world (y, z)."""
    v = sum(bodies[n]["volume_mm3"] for n in names)
    return tuple(sum(bodies[n]["volume_mm3"] * bodies[n]["com"][i] for n in names) / v for i in (1, 2))


parts += [
    ("Waveshare 1.28in Touch LCD", 12.0, at("Glass", "LCM", "PCB")),     # estimate: glass, LCM, PCB, standoffs
    ("XIAO ESP32-S3 Sense", 6.0, at("XiaoBoard", "XiaoSense")),          # estimate with the Sense board, no camera
    ("camera with long flex", 2.0, at("Camera")),
    ("MAX98357A breakout", 1.2, at("Amp")),                              # Adafruit 3006: 1.2 g
    ("Visaton BF 32", 28.0, at("Speaker")),                              # Visaton data sheet: 28 g
    ("screws, wires, foam, silicone disc", 6.5, (0.0, -12.0)),
]
m = sum(p[1] for p in parts)
yc = sum(p[1] * p[2][0] for p in parts) / m
zc = sum(p[1] * p[2][1] for p in parts) / m
W = m / 1000 * G
Z_DESK = -g.ZF - g.T_PK
com = (0.0, yc, zc - Z_DESK)


def hull(pts):
    pts = sorted(set(pts))
    def cr(o, a, b): return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lo, up = [], []
    for p in pts:
        while len(lo) >= 2 and cr(lo[-2], lo[-1], p) <= 0: lo.pop()
        lo.append(p)
    for p in reversed(pts):
        while len(up) >= 2 and cr(up[-2], up[-1], p) <= 0: up.pop()
        up.append(p)
    return lo[:-1] + up[:-1]          # counter-clockwise


def tip_force(poly, P, d):
    """Smallest force along d at P (x, y, z above the desk) that tips the ball off the support poly."""
    best = math.inf
    for i in range(len(poly)):
        (ax, ay), (bx, by) = poly[i], poly[(i + 1) % len(poly)]
        L = math.hypot(bx - ax, by - ay)
        e = ((bx - ax) / L, (by - ay) / L, 0.0)
        def moment(r, F):
            rx, ry, rz = r[0] - ax, r[1] - ay, r[2]
            mm = (ry * F[2] - rz * F[1], rz * F[0] - rx * F[2], rx * F[1] - ry * F[0])
            return mm[0] * e[0] + mm[1] * e[1] + mm[2] * e[2]
        mw, mf = moment(com, (0, 0, -W)), moment(P, d)
        if mf > 1e-12 and mw < 0:
            best = min(best, -mw / mf)
    return best


r_disc = g.R_PK - DISC_IN
poly = hull([(r_disc * math.cos(2 * math.pi * k / 180), g.Y_PK + r_disc * math.sin(2 * math.pi * k / 180))
             for k in range(180)])

print("mass:")
for name, grams, (y, z) in parts:
    print(f"  {name:34s} {grams:5.1f} g  at y {y:6.1f}, z {z:6.1f}")
print(f"  total {m:.0f} g at {RHO} g/cm3 x {FILL}, centre of mass y {yc:.1f}, z {zc:.1f} (ball's centre 0, 0); "
      f"{com[2]:.1f} mm above the desk; puck D{2 * g.R_PK:.0f} x {g.T_PK:.0f}, its centre y {g.Y_PK}")

push = (0.0, g.C_, -g.S_)                       # (x, y, z) of a unit push into the screen


def glass_point(x, zd):
    y, z = g.dev2world(g.GF, -g.DZ + zd)
    return x, y, z - Z_DESK


print("tap square to the glass, into the screen:")
res = {}
for label, zd in (("centre", 0.0), ("top", g.OPEN), ("bottom", -g.OPEN)):
    res[label] = tip_force(poly, glass_point(0.0, zd), push)
# anywhere in the opening: its rim and a grid inside
pts = [(g.OPEN * math.cos(math.radians(a)), g.OPEN * math.sin(math.radians(a))) for a in range(0, 360, 10)]
pts += [(x, z) for x in range(-16, 17, 4) for z in range(-16, 17, 4) if x * x + z * z <= g.OPEN ** 2]
res["anywhere"] = min(tip_force(poly, glass_point(x, z), push) for x, z in pts)
for k in ("centre", "top", "bottom", "anywhere"):
    print(f"  {k:9s}: tips at {res[k]:.2f} N (before {BEFORE.get(k, '-')})")
# a finger pressing straight down on the bezel's lowest front point and along its lower rim
y_lip, z_lip = g.dev2world(-g.F, -g.RF)
def rim_point(a):
    """The face circle's edge, a degrees round from its lowest point, as (x, y, z above the desk)."""
    y, z = g.dev2world(-g.F, -g.RF * math.cos(math.radians(a)))
    return g.RF * math.sin(math.radians(a)), y, z - Z_DESK


res["down"] = min(tip_force(poly, rim_point(a), (0, 0, -1)) for a in range(-60, 61, 5))
print(f"press straight down on the bezel's lower front edge (y {y_lip:.1f}): tips forward at {res['down']:.2f} N "
      f"(before {BEFORE['down']})")


def slide(mu):
    return mu * W / (push[1] - mu * (-push[2]))


print("  slides at " + ", ".join(f"{slide(mu):.2f} N on {n} (mu {mu})" for n, mu in MU) +
      f" (before {BEFORE['slide']} N on soft silicone)")
# Past the puck's edge the ball rests on its sphere: it comes back by itself when its centre of mass lies below the
# ball's centre
print(f"rocking: the centre of mass is {-zc:.1f} mm below the ball's centre, so a ball tipped past its puck rolls back")
