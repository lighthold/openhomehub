# Tipping and sliding estimates for the Cube Mini. Volumes and centres of mass (y, z) are SolidCraft's measurements of
# cube-mini.solidcraft.json; masses of bought parts are estimates (README, Stability). Nothing loose: the weight is the
# printed plastic (100% infill) and the parts.
#
# The device stands on its plinth, whose underside is covered by a soft silicone sheet cut to its outline; it tips
# about an edge of that outline (taken 1 mm in from the plinth's edge: the sheet is cut a little smaller and the edge
# is rounded). For every load the script tries every edge of that outline and reports the smallest force that tips it.
# Run: python3 stability.py   (RHO=1.24 for PLA, INFILL=0.95 for a print that is 95% solid)
import math
import os

G = 9.81
RHO = float(os.environ.get("RHO", 1.27))       # PETG g/cm3 (the owner's value; PLA 1.24)
FILL = float(os.environ.get("INFILL", 1.0))    # 100% infill, counted as solid
TILT = math.radians(15)
S, C = math.sin(TILT), math.cos(TILT)
Z0 = 44.976                     # the head's lift (gen_cube_mini.py)
YC = 45.027                     # the base's axis (y)
T_PL, R_PL, PL_Y0, PL_Y1 = 6.0, 29.0, -4.0, 82.0   # the plinth (gen_cube_mini.py); the desk is z = -T_PL
SHEET_IN = 1.0                  # the silicone sheet's contact edge, in from the plinth's edge
MU_FEET = (0.4, 0.6, 0.95)      # bare PETG on a desk, harder rubber, soft silicone (soft rubber on dry wood,
                                # engineerlaboratory.com friction table)
# the picture (Waveshare 1.54": 27.72 mm square, its lower edge 6.0 mm above the glass's), head coordinates
PIC_X, PIC_ZT, PIC_ZB = 13.86, 13.62, -14.1
# the head's lower front edge: 1.6 mm in front of the glass, 26.3 mm below its centre, 44.2 wide with R3 corners
EDGE_Y, EDGE_Z, EDGE_X, EDGE_R = -1.6, -26.3, 22.1, 3.0


def printed(v): return v / 1000 * RHO * FILL


# name -> (grams, (y, z) centre of mass), z from the pod's foot (SolidCraft)
PARTS = {
    "shell": (printed(7330.0), (6.113, 50.017)),
    "back plate": (printed(9417.7), (14.338, 46.660)),
    "pod with the plinth": (printed(41985.7), (41.372, 2.505)),
    "deck": (printed(10029.1), (41.834, 33.272)),
    "cap, solid at the back": (printed(16597.5), (51.689, 48.922)),
    "display module": (10.0, (2.904, 43.381)),      # Waveshare lists no weight: 40 mm glass, LCD and PCB, estimated
    "camera and flex": (1.5, (9.611, 69.680)),
    "Visaton BF 32": (28.0, (45.027, 17.112)),     # MINIS.md (Visaton datasheet)
    "XIAO ESP32-S3 Sense": (5.0, (47.527, 40.002)),
    "MAX98357A": (1.5, (48.627, 36.892)),
    "11 M2 screws, wires, foam, silicone sheet": (5.5, (38.0, 22.0)),
}
# before (main a9cfb01): the same parts at 95% of solid PLA, the cap with its pocket, 22 g of steel balls at 4.2 g/cm3
BEFORE = {"mass": 138, "top": 1.10, "centre": 1.71, "lower": 3.84, "down": 0.92, "slide": 1.78}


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


def outline(inset, n=48):
    """The plinth's stadium, inset, as points on the desk."""
    r, y0, y1 = R_PL - inset, PL_Y0 + R_PL, PL_Y1 - R_PL
    pts = [(r * math.cos(math.pi * k / n), y1 + r * math.sin(math.pi * k / n)) for k in range(n + 1)]
    pts += [(-r * math.cos(math.pi * k / n), y0 - r * math.sin(math.pi * k / n)) for k in range(n + 1)]
    return hull(pts)


def tip_force(poly, com, W, P, d):
    """Smallest force along d at P (x, y, z above the desk) that tips the body off the support poly."""
    best = math.inf
    for i in range(len(poly)):
        (ax, ay), (bx, by) = poly[i], poly[(i + 1) % len(poly)]
        L = math.hypot(bx - ax, by - ay)
        e = (-(ax - bx) / L, -(ay - by) / L, 0.0)     # the edge's direction, so tipping outward is a positive turn
        def moment(r, F):
            rx, ry, rz = r[0] - ax, r[1] - ay, r[2]
            m = (ry * F[2] - rz * F[1], rz * F[0] - rx * F[2], rx * F[1] - ry * F[0])
            return m[0] * e[0] + m[1] * e[1] + m[2] * e[2]
        mw, mf = moment(com, (0, 0, -W)), moment(P, d)
        if mf > 1e-12 and mw < 0:
            best = min(best, -mw / mf)
    return best


def head_point(x, yd, zd):
    """World (x, y, z above the desk) of a point in head coordinates."""
    return x, yd * C + zd * S, -yd * S + zd * C + Z0 + T_PL


def report():
    m = sum(p[0] for p in PARTS.values())
    W = m / 1000 * G
    com = (0.0, sum(p[0] * p[1][0] for p in PARTS.values()) / m, sum(p[0] * p[1][1] for p in PARTS.values()) / m + T_PL)
    poly = outline(SHEET_IN)
    push = (0.0, C, -S)                                 # square to the glass, into the screen
    print(f"{m:.0f} g at {RHO} g/cm3 x {FILL}; centre of mass {com[1] - PL_Y0:.1f} mm behind the plinth's front, "
          f"{PL_Y1 - com[1]:.1f} mm in front of its back, {com[2]:.1f} mm up; footprint {2 * R_PL:.0f} x "
          f"{PL_Y1 - PL_Y0:.0f} mm")
    rows = {}
    for name, zd in (("top", PIC_ZT), ("centre", (PIC_ZT + PIC_ZB) / 2), ("lower", PIC_ZB)):
        rows[name] = min(tip_force(poly, com, W, head_point(x, 0.0, zd), push) for x in (-PIC_X, 0.0, PIC_X))
    rows["picture"] = min(tip_force(poly, com, W, head_point(x, 0.0, zd), push)
                          for x in [PIC_X * k / 4 for k in range(-4, 5)] for zd in [PIC_ZB + (PIC_ZT - PIC_ZB) * k / 6 for k in range(7)])
    # straight down anywhere along the head's lower front edge, its rounded corners included
    xs = [EDGE_X * k / 10 for k in range(-10, 11)]
    rows["down"] = min(tip_force(poly, com, W, head_point(x, EDGE_Y, EDGE_Z + (EDGE_R - math.sqrt(max(EDGE_R ** 2 - (abs(x) - EDGE_X + EDGE_R) ** 2, 0)) if abs(x) > EDGE_X - EDGE_R else 0)), (0, 0, -1)) for x in xs)
    for mu in MU_FEET:
        rows[f"slide {mu}"] = mu * W / (C - mu * S)
    print(f"  square to the glass, picture's top edge: tips at {rows['top']:.2f} N (before {BEFORE['top']})")
    print(f"  picture's centre: {rows['centre']:.2f} N (before {BEFORE['centre']}); lower edge {rows['lower']:.2f} N "
          f"(before {BEFORE['lower']}); anywhere on the picture at least {rows['picture']:.2f} N")
    print(f"  pressed straight down on the head's lower front edge: tips forward at {rows['down']:.2f} N "
          f"(before {BEFORE['down']})")
    print("  slides at " + ", ".join(f"{rows[f'slide {mu}']:.2f} N (mu {mu})" for mu in MU_FEET) +
          f" (before {BEFORE['slide']} N on soft silicone)")
    return m, rows


if __name__ == "__main__":
    report()
