# Tipping and sliding estimate for the Cube Mini under a tap on the screen and a press on its lower front edge.
# Volumes and centres of mass of the printed parts and of the bought parts' stand-ins are SolidCraft's measurements
# (checks.py writes them to checks.json); the bought parts' masses are data-sheet values or estimates (see README).
# Nothing loose: the weight is the printed plastic (100% infill) and the parts.
#
# The wedge stands on four strips of soft silicone recessed in its underside; they stand 0.4 mm proud, so the wedge
# tips about the strips' outer edges. For every load the script tries every edge of that outline and reports the smallest
# force that tips it: a tap pushes square to the glass (into the screen), a finger pressing straight down on the
# face's lower front edge pushes down. It slides when the tap's level part beats the friction (which the tap's
# downward part helps).
#
# Usage: python3 stability.py work/checks.json   (RHO=1.24 for PLA, INFILL=0.95 for a print that is 95% solid)
import json
import math
import os
import sys

import gen_cube_mini as g

G = 9.81
RHO = float(os.environ.get("RHO", 1.27))       # PETG g/cm3 (the owner's value; PLA 1.24)
FILL = float(os.environ.get("INFILL", 1.0))    # 100% infill, counted as solid
MU = (("bare PETG", 0.35), ("harder rubber", 0.6), ("soft silicone", 0.95))   # on a wooden desk; soft rubber on dry
                                                # wood is 0.95 (engineerlaboratory.com friction table)
PROUD = 1.0 - g.PAD_T                           # the 1 mm silicone strips stand this far out of their grooves
# the picture (27.72 mm square; the module is upside down, so its upper edge is 6.0 mm below the glass's), face z
PIC_X, PIC_ZT = 13.86, g.Z_G0 + 2 * g.G - 6.0
PIC_ZB = PIC_ZT - 27.72
# before (main 26d8629): the head on a neck in front of a D52 base on a 58 x 86 mm plinth, with the previous electronics, 160 g
BEFORE = {"mass": 160, "top": 1.65, "centre": 2.45, "lower": 4.76, "anywhere": 1.65, "down": 5.18, "slide": 2.07}

with open(sys.argv[1] if len(sys.argv) > 1 else "work/checks.json") as f:
    report = json.load(f)
bodies = report["bodies"]

parts = []                      # (name, grams, (y, z) world)
for name in g.PRINTED:
    b = bodies[name]
    label = {"Shell": "bezel", "Base": "body"}.get(name, name.lower())
    parts.append((label, b["volume_mm3"] / 1000 * RHO * FILL, tuple(b["com"][1:])))


def at(*names):
    """Volume-weighted centre of mass of some stand-ins, world (y, z)."""
    v = sum(bodies[n]["volume_mm3"] for n in names)
    return tuple(sum(bodies[n]["volume_mm3"] * bodies[n]["com"][i] for n in names) / v for i in (1, 2))


parts += [
    ("Waveshare 1.54in Touch LCD Module", 10.0, at("Glass", "LCM", "PCB")),   # estimate: Waveshare lists no weight
    ("Waveshare ESP32-S3-CAM board", 9.0, at("Board")),                       # estimate, without its camera
    ("camera with long flex", 2.0, at("Camera")),                             # estimate
    ("Visaton BF 32", 28.0, at("Speaker")),                                   # Visaton data sheet: 28 g
    ("screws, cables, foam, silicone strips", 7.0, (35.0, 20.0)),
]
m = sum(p[1] for p in parts)
yc = sum(p[1] * p[2][0] for p in parts) / m
zc = sum(p[1] * p[2][1] for p in parts) / m
W = m / 1000 * G
com = (0.0, yc, zc + PROUD)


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
    """Smallest force along d at P (x, y, z above the desk) that tips the wedge off the support poly."""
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


# the four strips' outline
pts = []
for nm, x0, y0, x1, y1 in g.PAD_STRIPS:
    pts += [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
poly = hull(pts)
y0, y1, hx = g.PAD_Y0, g.PAD_Y1, g.PAD_X

print("mass:")
for name, grams, (y, z) in parts:
    print(f"  {name:36s} {grams:5.1f} g  at y {y:6.1f}, z {z:6.1f}")
print(f"  total {m:.0f} g at {RHO} g/cm3 x {FILL}, centre of mass {yc:.1f} mm behind the face's lower edge "
      f"({yc - y0:.1f} behind the front strip's edge, {y1 - yc:.1f} in front of the back strip's edge), {com[2]:.1f} mm above "
      f"the desk; strips {2 * hx:.1f} x {y1 - y0:.1f} mm over all")

push = (0.0, g.C_, -g.S_)                       # (x, y, z) of a unit push into the screen


def glass_point(x, zd):
    y, z = g.dev2world(g.GF, zd)
    return x, y, z + PROUD


print("tap square to the glass, into the screen:")
res = {}
for label, zd in (("top", PIC_ZT), ("centre", (PIC_ZT + PIC_ZB) / 2), ("lower", PIC_ZB)):
    res[label] = min(tip_force(poly, glass_point(x, zd), push) for x in (-PIC_X, 0.0, PIC_X))
res["anywhere"] = min(tip_force(poly, glass_point(PIC_X * i / 4, PIC_ZB + (PIC_ZT - PIC_ZB) * k / 6), push)
                      for i in range(-4, 5) for k in range(7))
res["opening"] = min(tip_force(poly, glass_point(g.OX * i / 4, g.O0 + (g.O1 - g.O0) * k / 6), push)
                     for i in range(-4, 5) for k in range(7))
for k in ("top", "centre", "lower", "anywhere", "opening"):
    print(f"  {k:9s}: tips at {res[k]:.2f} N (before {BEFORE.get(k, '-')})")
# a finger pressing straight down anywhere along the face's lower front edge: the wedge would turn about the
# front strip's edge until that edge of the face, 0.4 mm above the desk, touches it; it cannot tip over forward
res["down"] = min(tip_force(poly, (g.W2 * i / 10, 0.0, PROUD), (0, 0, -1)) for i in range(-10, 11))
print(f"press straight down on the face's lower front edge: rocks onto that edge at {res['down']:.2f} N "
      f"(before: tips at {BEFORE['down']} N); it cannot tip over forward, the edge is on the desk after "
      f"{math.degrees(math.atan(PROUD / y0)):.1f} degrees")


def slide(mu):
    return mu * W / (push[1] - mu * (-push[2]))


print("  slides at " + ", ".join(f"{slide(mu):.2f} N on {n} (mu {mu})" for n, mu in MU) +
      f" (before {BEFORE['slide']} N on soft silicone)")
