# Tipping, sliding and hinge-friction estimates for the Cube at the hinge's 0, 15 and 30 degree positions.
# Volumes and centres of mass are SolidCraft's measurements of cube.solidcraft.json (`measure` with the parameter
# `hinge` at -15, 0 and +15 deg); masses of bought parts are estimates (see README, Stability).
# Run: python3 stability.py   (prints a table; no arguments; RHO=1.24 for PLA, INFILL=0.95 for a 95% solid print).
#
# The Cube (cube_report, at the end) is printed solid in PETG and stands on its plinth, nothing loose; it tips about an
# edge of the silicone sheet under the plinth, and every edge of that outline is tried for every load.
# The Cube Music's stability.py imports this file and swaps in its own base (YC, R_FOOT, BASE, BALLAST) for the older
# round-foot method above cube_report (report, tip_forces), with the head as it prints there (PLA, 15% infill).
import math
import os

G = 9.81
RHO, FILL = 1.24, 0.85          # PLA g/cm3; printed parts at 3 walls and 15% gyroid weigh about 85% of solid
SOLID = 0.95                    # a part printed at 100% infill (the Cube's dome) weighs about 95% of solid
YC, R_FOOT = 68.9671, 37.2      # base axis (y) and the foot ring's outer radius
AXIS = (27.4323, 66.219)        # hinge axis (y, z), world
F_TAP = 2.0                     # design tap on the glass, N (Asakawa 2017: taps average 0.5 N, a two-finger stretch 2.05 N)
MU_FEET = 0.6                   # rubber feet on a desk (conservative)
MU_HINGE = 0.3                  # PLA on steel washers (pin-on-disc studies: 0.26 to 0.67)
R_IN, R_OUT = 2.2, 4.5          # bearing annulus of the washers on the tongue and the cheeks

def printed(v): return v / 1000 * RHO * FILL
def solid(v): return v / 1000 * RHO * SOLID

# head parts (move with the hinge): name -> (grams, {hinge: (y, z) centre of mass})
HEAD = {
    "shell":  (printed(19747.49), {-15: (7.760, 78.802), 0: (11.687, 83.465), 15: (16.687, 86.953)}),
    "cover":  (printed(21289.55), {-15: (19.446, 68.894), 0: (20.410, 70.870), 15: (21.853, 72.529)}),
    "boss":   (printed(3864.16),  {-15: (25.187, 66.219), 0: (25.263, 66.800), 15: (25.488, 67.342)}),
    "module": (150.0,             {-15: (6.282, 66.225), 0: (7.005, 71.699), 15: (9.119, 76.799)}),
    "camera adapter": (4.0,       {-15: (16.032, 81.719), 0: (20.432, 84.141), 15: (25.310, 85.342)}),
    "camera": (3.0,               {-15: (4.000, 114.869), 0: (17.390, 119.276), 15: (31.464, 120.067)}),
}
# The Cube Music's base, set by its own stability.py: fixed parts name -> (grams, (y, z)), and its optional ballast
BASE = {}
BALLAST = (0.0, (0.0, 0.0))
BALLAST_LABEL = "100 g ballast"

def tilt(h): return math.radians(15 + h)

def glass_point(h, zd):
    """World (y, z) of a point on the glass's front at zd above the module's centre, hinge at h."""
    t = tilt(h)
    # device (yd, zd) -> world at 15 degrees, then about the axis by the hinge
    y15, z15 = zd * math.sin(math.radians(15)), zd * math.cos(math.radians(15)) + 73.5695
    a = math.radians(h)                      # positive h turns the top backward
    dy, dz = y15 - AXIS[0], z15 - AXIS[1]
    return AXIS[0] + dy * math.cos(a) + dz * math.sin(a), AXIS[1] - dy * math.sin(a) + dz * math.cos(a)

def com(h, ballast):
    parts = [(m, p[h]) for m, p in HEAD.values()] + list(BASE.values()) + ([BALLAST] if ballast else [])
    m = sum(p[0] for p in parts)
    return m, sum(p[0] * p[1][0] for p in parts) / m, sum(p[0] * p[1][1] for p in parts) / m

def tip_forces(h, ballast):
    """Smallest push that tips the device: square to the glass at the picture's lower or upper edge, or straight down."""
    m, yc, _ = com(h, ballast)
    W = m / 1000 * G
    t = tilt(h)
    yf, yb = YC - R_FOOT, YC + R_FOOT
    out = {}
    for edge, zd in (("lower", -36.3), ("upper", 36.3)):
        yp, zp = glass_point(h, zd)
        fwd = (yf - yp) * math.sin(t) - zp * math.cos(t)       # per newton, about the front edge
        back = zp * math.cos(t) - (yb - yp) * math.sin(t)      # per newton, about the back edge
        out[edge] = (W * (yc - yf) / fwd if fwd > 0 else math.inf, W * (yb - yc) / back if back > 0 else math.inf)
    # the README's first case: a finger pressing straight down on the picture's lower edge
    yp, _ = glass_point(h, -36.3)
    out["down"] = W * (yc - yf) / (yf - yp)
    return m, yc, out

def hinge_torques(h):
    """Torque about the axis from the head's weight (N mm, + tilts it forward) and from the design tap."""
    g = sum(m / 1000 * G * (AXIS[0] - p[h][0]) for m, p in HEAD.values())
    return g, F_TAP * 36.3

def report():
    r_eff = 2 / 3 * (R_OUT**3 - R_IN**3) / (R_OUT**2 - R_IN**2)
    print(f"washer friction radius {r_eff:.2f} mm; torque per newton of clamp {2 * MU_HINGE * r_eff:.2f} N mm (two faces, mu {MU_HINGE})")
    for ballast in (False, True):
        print(f"\nwith {BALLAST_LABEL}" if ballast else "\nwithout ballast")
        for h in (-15, 0, 15):
            m, yc, out = tip_forces(h, ballast)
            W = m / 1000 * G
            t = tilt(h)
            slide = MU_FEET * W / (math.cos(t) - MU_FEET * math.sin(t))
            lo, up = out["lower"], out["upper"]
            print(f"  {15 + h:2d} deg: {m:5.0f} g, COM {yc - (YC - R_FOOT):5.1f} mm behind the front edge; tips forward at "
                  f"{out['down']:.2f} N pressing down on the lower edge (a tap square to the glass never tips it forward), "
                  f"backward at {min(lo[1], up[1]):.2f} N square to the glass at the upper edge; slides at {slide:.1f} N")
    print()
    for h in (-15, 0, 15):
        g, tap = hinge_torques(h)
        need = g + tap
        print(f"  {15 + h:2d} deg: head weight {g:5.1f} N mm forward, 2 N tap {tap:.1f} N mm; needs {need:5.1f} N mm, "
              f"clamp {need / (2 * MU_HINGE * r_eff):5.0f} N (x1.5 margin: {1.5 * need / (2 * MU_HINGE * r_eff):5.0f} N)")


# ------------------------------------------------------------------------------------------------ the Cube itself
PETG = float(os.environ.get("RHO", 1.27))      # PETG g/cm3 (the owner's value; PLA 1.24)
INFILL = float(os.environ.get("INFILL", 1.0))  # every part at 100% infill, counted as solid
T_PL, R_PL, PL_YF, PL_RC = 5.0, 41.0, 24.0, 30.0   # the plinth (gen_cube.py); the desk is z = -T_PL
SHEET_IN = 1.0                  # the silicone sheet's contact edge, in from the plinth's edge
MU = (("harder rubber", 0.6), ("soft silicone", 0.95))
PIC = 36.25                     # half the 72.5 mm picture
# before (main a9cfb01): PLA at 85% (the dome 95%), 162 g of steel balls at 4.2 g/cm3, on the D74.4 foot ring
BEFORE = {"mass": 654, "forward": (4.43, 3.59, 3.25), "backward": (3.24, 4.13, 5.98), "slide 0.6": (3.9, 4.8, 6.8)}


def solid_g(v): return v / 1000 * PETG * INFILL


CUBE_HEAD = {
    "shell":  (solid_g(19747.49), HEAD["shell"][1]),
    "cover":  (solid_g(21289.55), HEAD["cover"][1]),
    "boss":   (solid_g(3864.16), HEAD["boss"][1]),
    "module": HEAD["module"], "camera adapter": HEAD["camera adapter"], "camera": HEAD["camera"],
}
CUBE_BASE = {
    "yoke":   (solid_g(4092.16), (32.230, 65.448)),
    "dome, solid at the back": (solid_g(126849.65), (73.931, 58.308)),
    "bottom with the plinth": (solid_g(49635.88), (66.508, 0.778)),
    "baffle": (solid_g(6745.11), (69.218, 17.2)),
    "gasket and putty": (3.0, (66.2, 18.8)),       # 1 mm EVA disc D76 (about 0.5 g) and a few grams of putty
    "driver FRS 5 X": (140.0, (68.967, 36.704)),   # Visaton: 0.14 kg
    "socket board": (2.0, (95.446, 5.946)),
    "hinge hardware": (7.5, AXIS),                 # M4 x 40 button head, nylock, 3 washers, 2 disc springs, M3 screws
    "silicone sheet, 1 mm": (7.0, (65.0, -T_PL)),  # cut to the plinth, about 62 cm2
}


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


def plinth_outline(inset, n=48):
    """The plinth: a half round R_PL about the base's axis at the back, straight sides, a straight front at PL_YF with
    R PL_RC corners; inset, as points on the desk."""
    r, rc, yf = R_PL - inset, PL_RC - inset, PL_YF + inset
    pts = [(r * math.cos(math.pi * k / n), YC + r * math.sin(math.pi * k / n)) for k in range(n + 1)]
    for sx in (1, -1):
        cx, cy = sx * (r - rc), yf + rc
        pts += [(cx + sx * rc * math.cos(math.pi / 2 * k / n), cy - rc * math.sin(math.pi / 2 * k / n))
                for k in range(n + 1)]
    return hull(pts)


def tip_force(poly, com, W, P, d):
    """Smallest force along d at P (x, y, z above the desk) that tips the body off the support poly."""
    best = math.inf
    for i in range(len(poly)):
        (ax, ay), (bx, by) = poly[i], poly[(i + 1) % len(poly)]
        L = math.hypot(bx - ax, by - ay)
        e = ((bx - ax) / L, (by - ay) / L, 0.0)
        def moment(r, F):
            rx, ry, rz = r[0] - ax, r[1] - ay, r[2]
            m = (ry * F[2] - rz * F[1], rz * F[0] - rx * F[2], rx * F[1] - ry * F[0])
            return m[0] * e[0] + m[1] * e[1] + m[2] * e[2]
        mw, mf = moment(com, (0, 0, -W)), moment(P, d)
        if mf > 1e-12 and mw < 0:
            best = min(best, -mw / mf)
    return best


def cube_report():
    poly = plinth_outline(SHEET_IN)
    print(f"Cube: printed parts at {PETG} g/cm3 x {INFILL}, on a {T_PL:.0f} mm plinth "
          f"{2 * R_PL:.0f} x {YC + R_PL - PL_YF:.0f} mm, nothing loose")
    for h in (-15, 0, 15):
        parts = [(m, p[h]) for m, p in CUBE_HEAD.values()] + list(CUBE_BASE.values())
        m = sum(p[0] for p in parts)
        W = m / 1000 * G
        com = (0.0, sum(p[0] * p[1][0] for p in parts) / m, sum(p[0] * p[1][1] for p in parts) / m + T_PL)
        t = tilt(h)
        push = (0.0, math.cos(t), -math.sin(t))
        def at(x, zd):
            y, z = glass_point(h, zd)
            return x, y, z + T_PL
        xs = [PIC * k / 6 for k in range(-6, 7)]
        down = min(tip_force(poly, com, W, at(x, -PIC), (0, 0, -1)) for x in xs)
        square = min(tip_force(poly, com, W, at(x, zd), push) for x in xs for zd in [PIC * k / 6 for k in range(-6, 7)])
        slides = [mu * W / (math.cos(t) - mu * math.sin(t)) for _, mu in MU]
        i = h // 15 + 1
        print(f"  {15 + h:2d} deg: {m:5.0f} g, centre of mass {com[1] - PL_YF:5.1f} mm behind the plinth's front; "
              f"pressed down anywhere on the picture's lower edge it tips forward at {down:.2f} N "
              f"(before {BEFORE['forward'][i]}); square to the glass anywhere on the picture it tips backward at "
              f"{square:.2f} N (before {BEFORE['backward'][i]}); slides at " +
              ", ".join(f"{f:.1f} N ({n}, mu {mu})" for f, (n, mu) in zip(slides, MU)) +
              f" (before {BEFORE['slide 0.6'][i]} N at mu 0.6)")
    r_eff = 2 / 3 * (R_OUT**3 - R_IN**3) / (R_OUT**2 - R_IN**2)
    for h in (-15, 0, 15):
        g = sum(m / 1000 * G * (AXIS[0] - p[h][0]) for m, p in CUBE_HEAD.values())
        need = g + F_TAP * 36.3
        print(f"  hinge at {15 + h:2d} deg: head weight {g:5.1f} N mm forward, 2 N tap {F_TAP * 36.3:.1f} N mm; needs "
              f"{need:5.1f} N mm, clamp {need / (2 * MU_HINGE * r_eff):5.0f} N (x1.5 margin: "
              f"{1.5 * need / (2 * MU_HINGE * r_eff):5.0f} N)")


if __name__ == "__main__":
    cube_report()
