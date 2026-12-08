# Tipping and sliding estimate for the Orb Mini under a tap on the screen and a press on its lower front edge.
# Volumes and centres of mass of the printed parts and of the bought parts' stand-ins are SolidCraft's measurements
# (checks.py writes them to checks.json); the bought parts' masses are data-sheet values or estimates (see README).
# Nothing loose: the weight is the printed plastic (100% infill) and the parts.
#
# The ball stands on its own flat foot, in which a soft silicone ring is recessed (open at the front, where the
# bezel's rim is); the ring stands 0.4 mm proud, so the ball tips about the ring's outer edge. For every load the script tries every edge of that outline and reports the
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
PROUD = 1.0 - g.PAD_T                           # the 1 mm silicone ring stands this far out of its groove
PIC_R = 22.84                                   # the picture (D45.68)
# before (main 26d8629): the D72 ball on its D60 puck, with the previous electronics, 141 g
BEFORE = {"mass": 141, "centre": 5.32, "top": 1.71, "anywhere": 1.71, "bottom": math.inf, "down": 3.95, "slide": 2.49}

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
    ("Waveshare 1.85in Touch LCD Module", 20.0, at("Glass", "LCM", "PCB")),   # estimate: glass, display, PCB, standoffs
    ("Waveshare ESP32-S3-CAM board", 9.0, at("Board")),                       # estimate, without its camera
    ("camera with long flex", 2.0, at("Camera")),                             # estimate
    ("Visaton BF 32", 28.0, at("Speaker")),                                   # Visaton data sheet: 28 g
    ("screws, cables, foam, silicone ring", 7.0, (0.0, -10.0)),
]
m = sum(p[1] for p in parts)
yc = sum(p[1] * p[2][0] for p in parts) / m
zc = sum(p[1] * p[2][1] for p in parts) / m
W = m / 1000 * G
Z_DESK = -g.ZF - PROUD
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


r_disc = g.R_PAD
ring = [(r_disc * math.cos(2 * math.pi * k / 360), r_disc * math.sin(2 * math.pi * k / 360)) for k in range(360)]
poly = hull([(x, y) for x, y in ring if not (abs(x) < g.GAP_X and y < 0)])      # the ring is open at the front

print("mass:")
for name, grams, (y, z) in parts:
    print(f"  {name:36s} {grams:5.1f} g  at y {y:6.1f}, z {z:6.1f}")
print(f"  total {m:.0f} g at {RHO} g/cm3 x {FILL}, centre of mass y {yc:.1f}, z {zc:.1f} (ball's centre 0, 0); "
      f"{com[2]:.1f} mm above the desk; foot D{2 * g.R_FOOT:.1f}, silicone ring D{2 * g.R_PAD:.1f}, open "
      f"{2 * g.GAP_X:.0f} mm wide at the front; the face leans {g.TILT:.0f} degrees")

push = (0.0, g.C_, -g.S_)                       # (x, y, z) of a unit push into the screen


def glass_point(x, zd):
    y, z = g.dev2world(g.GF, -g.DZ + zd)
    return x, y, z - Z_DESK


print("tap square to the glass, into the screen:")
res = {}
for label, zd in (("centre", 0.0), ("top", PIC_R), ("bottom", -PIC_R)):
    res[label] = tip_force(poly, glass_point(0.0, zd), push)
# anywhere on the picture: its rim and a grid inside
pts = [(PIC_R * math.cos(math.radians(a)), PIC_R * math.sin(math.radians(a))) for a in range(0, 360, 10)]
pts += [(x, z) for x in range(-20, 21, 4) for z in range(-20, 21, 4) if x * x + z * z <= PIC_R ** 2]
res["anywhere"] = min(tip_force(poly, glass_point(x, z), push) for x, z in pts)
# and anywhere on the glass the opening shows (D52), which is more than the picture
pts = [(g.OPEN * math.cos(math.radians(a)), g.OPEN * math.sin(math.radians(a))) for a in range(0, 360, 10)]
res["opening"] = min(tip_force(poly, glass_point(x, z), push) for x, z in pts)
for k in ("centre", "top", "bottom", "anywhere", "opening"):
    print(f"  {k:9s}: tips at {res[k]:.2f} N (before {BEFORE.get(k, '-')})")
# a finger pressing straight down on the bezel's lowest front point and along its lower rim
y_lip, z_lip = g.dev2world(-g.F, -g.RF)


def rim_point(a):
    """The face circle's edge, a degrees round from its lowest point, as (x, y, z above the desk)."""
    y, z = g.dev2world(-g.F, -g.RF * math.cos(math.radians(a)))
    return g.RF * math.sin(math.radians(a)), y, z - Z_DESK


res["down"] = min(tip_force(poly, rim_point(a), (0, 0, -1)) for a in range(-60, 61, 5))
print(f"press straight down on the bezel's lower front edge (y {y_lip:.1f}, {z_lip - Z_DESK:.1f} mm above the desk): "
      f"tips forward at {res['down']:.2f} N (before {BEFORE['down']})")


def slide(mu):
    return mu * W / (push[1] - mu * (-push[2]))


print("  slides at " + ", ".join(f"{slide(mu):.2f} N on {n} (mu {mu})" for n, mu in MU) +
      f" (before {BEFORE['slide']} N on soft silicone)")
# Past the foot's edge the ball rests on its sphere: it comes back by itself when its centre of mass lies below the
# ball's centre
print(f"rocking: the centre of mass is {-zc:.1f} mm below the ball's centre, so a ball tipped past its foot rolls back")
