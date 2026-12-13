# Tool access for the Cube Music: for every screw, nut and plug, at the assembly step where it goes in, with only the
# parts fitted by then in place, a stand-in for the tool (screwdriver, L hex key, pliers, finger, latch probe) and for
# the screw on its way in, measured against those parts with SolidCraft. The structure is the Cube's
# (../../cube/tools/tool_access.py); the head's rows are the Cube's, the base's are this case's. Write the script, run
# it on the saved design, then read the results:
#   python3 case/cube-music/tools/tool_access.py write tools.json
#   solidcraft-cli run case/cube-music/cube-music.solidcraft.json --save cube-music.sc
#   solidcraft-cli run tools.json --in cube-music.sc --results --json-out tools_out.json
#   python3 case/cube-music/tools/tool_access.py report tools_out.json      (exit status 1 on a failure)
# The tools: a screwdriver is a shaft 60 mm long from the head (D4 for M2, D6 for M3 and M4, never thinner than the
# head), then a D25 handle 80 mm long, swept over the screw's whole way in; the screw (shank and head) is swept over
# its own length plus 10 mm before its tip meets the thread; where only an L hex key fits, the key (legs 20 and 60 mm,
# as thick as its hex's corners) has one leg in the screw and the other at every 15 degrees round the screw's axis,
# and needs 60 degrees of free swing in one piece; flat pliers are a 10.5 x 6 mm nose 35 mm long and a 25 x 15 mm
# grip 90 mm long; a finger is a D16 probe with a round end, 60 mm long; a latch probe (an FFC socket's flip lock) is
# D5. A shaft must keep 0.5 mm from everything (from the walls of a hole it goes through); the handle, the key, the
# screw, the pliers and the probes must not touch anything but the part they work on.
# Positions in the head are device coordinates (x right, y back from the glass, z up the screen, module centre at
# x = z = 0), turned into the world as gen_cube.py places the head (tilted back 15 degrees, lifted by Z0); the head's
# parts turn about the hinge with the parameter `hinge`, and so do the tools that work on them. Positions in the base
# are gen_music.py's world coordinates.
import json
import math
import sys

TILT = math.radians(15.0)
S, C = math.sin(TILT), math.cos(TILT)
Z0 = 73.5695                               # gen_cube.py: the head's lift
YA, XO, ZC, CIN, BACK = 28.4, 17.9, 48.65, 19.5, 21.9
HINGE = [0, round(YA * C, 4), round(-YA * S + Z0, 4)]     # the hinge's axis, world (y, z) at x = 0
# gen_music.py
YC, R = 103.2619, 71.0                     # the base's axis (y) and radius
ZB, ZD = 16.0, 18.9                        # the baffle's underside and the dome's
YD, YR, ZP = YC - 26.0, YC + 5.0, 54.0     # the driver's axis, the radiators' axis
XF, TF, PRQ = 51.0, 3.5, 45.5 / 2          # the radiators' flange (front face, thickness) and screws
F, BZ = R - 5.6, 4.4
YH = YC + F - 2.64                         # the trigger's two holes
TX = -10.033                               # the trigger board's left edge
BY1, BY2 = YC + 45.96, YC + 45.96 + 20.6   # the amplifier's pocket (front and back face)
BYM = (BY1 + BY2) / 2
AX0, ZPCB = -15.3, 32.0
AXM = (AX0 + 9.3) / 2
SF, SB = BY1 + 0.3 - 0.5, BY2 - 0.3 + 0.5  # the amplifier's two M2 screws
PADS = [(46.0, YC - 42.0), (-46.0, YC - 42.0), (30.0, YC + 58.0), (-30.0, YC + 58.0)]
DD = 33 / math.sqrt(2)                     # the driver's D66 bolt circle at 45 degrees


def w(p):
    """A head (device) point in the world at hinge 0."""
    x, y, z = p
    return [round(x, 4), round(y * C + z * S, 4), round(-y * S + z * C + Z0, 4)]


def wd(d):
    """A head (device) direction in the world at hinge 0."""
    x, y, z = d
    return [x, round(y * C + z * S, 6), round(-y * S + z * C, 6)]


cmds = []
rows = []        # (what, step, tool, body names, parts it may not touch, the limit, hinge values, swing bodies)


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


def add(a, b, k):
    return [a[i] + k * b[i] for i in range(3)]


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def cyl(name, base, axis, d, h, body):
    c("solid.cylinder", name=name, base=[round(v, 4) for v in base], axis=[round(v, 6) for v in axis], radius=d / 2,
      height=round(h, 4), operation="new_body", body_name=body)


def join(name, target, tools):
    c("solid.combine", name=name, target=target, tools=tools, operation="join", keep_tools=False)


def with_head(names):
    """Turn tool bodies with the head about the hinge (they follow the parameter `hinge`)."""
    c("solid.move", name="Turn" + names[0], bodies=names, angle="-hinge", axis=[1, 0, 0], origin=HINGE)


def screw_body(rid, seat, u, size, length, m, head_d, head_k):
    """The screw on its way in: shank and head swept over its length plus 10 mm before the thread."""
    cyl(f"{rid}Shank", add(seat, u, -m + 0.1), u, size, 2 * length + 10 - 0.1, f"{rid}Screw")
    cyl(f"{rid}Head", add(seat, u, -m + length), u, head_d, length + 10 + head_k, f"{rid}ScrewHead")
    join(f"{rid}ScrewJoin", f"{rid}Screw", [f"{rid}ScrewHead"])


def screw(rid, what, step, seat, u, size, length, m, head_d, head_k, present, thread, hinge=None, turn=False,
          through=True, sunk=False):
    """A screw whose head bears at `seat` (world, hinge 0) with the driver on the `u` side; its thread starts `m` mm
    from the seat in `thread` (a part, or parts, the screw passes or cuts its thread in); `present`: the parts fitted
    at its step. For a countersunk screw `seat` is the plane under its head's top face and `head_k` its depth;
    `through`: the driver goes down a hole (0.5 mm all round), not onto a head on an open face; `sunk`: a countersunk
    head at the bottom of such a hole, where the driver's first 0.5 mm stands in the countersink (the head's seat,
    whose rim a shaft as wide as the head always meets), so the 0.5 mm all round is measured on the shaft above that
    and its tip only must not cut into the seat."""
    shaft_d = max(6.0 if size >= 3 else 4.0, head_d)
    travel = (length + 10) + (length - m)
    screw_body(rid, seat, u, size, length, m, head_d, head_k)
    tip = 0.5 if sunk else 0.0
    cyl(f"{rid}ShaftBody", add(seat, u, head_k + tip), u, shaft_d, 60 - tip, f"{rid}Shaft")
    if sunk:
        cyl(f"{rid}TipBody", add(seat, u, head_k), u, shaft_d, tip, f"{rid}Tip")
    cyl(f"{rid}HandleBody", add(seat, u, head_k + 60), u, 25, 80 + travel, f"{rid}Handle")
    if turn:
        with_head([f"{rid}Screw", f"{rid}Shaft", f"{rid}Handle"] + ([f"{rid}Tip"] if sunk else []))
    rows.append((what, step, f"screwdriver D{shaft_d:g} × 60" + (", above the countersink" if sunk else ""),
                 [f"{rid}Shaft"], present, 0.5 if through else 0.0, hinge, None))
    if sunk:
        rows.append((what + ": driver's tip in the countersink", step, f"screwdriver D{shaft_d:g}, first 0.5 mm",
                     [f"{rid}Tip"], present, 0.0, hinge, None))
    rows.append((what + ": handle", step, "handle D25", [f"{rid}Handle"], present, 0.0, hinge, None))
    rows.append((what + ": screw on its way in", step, f"M{size:g} × {length:g}, {length + 10:g} mm in",
                 [f"{rid}Screw"], [p for p in present if p not in thread], 0.0, hinge, None))


def captive(rid, what, step, top, u, present, target):
    """A terminal block's own screw (M2 class, so a D4 shaft), turned from `top` along `u`; only the driver is swept,
    and it may not touch anything but the block it works on."""
    s0 = add(top, u, 0.05)
    cyl(f"{rid}ShaftBody", s0, u, 4.0, 60, f"{rid}Shaft")
    cyl(f"{rid}HandleBody", add(s0, u, 60), u, 25, 80, f"{rid}Handle")
    against = [p for p in present if p not in target]
    rows.append((what, step, "screwdriver D4 × 60", [f"{rid}Shaft"], against, 0.0, None, None))
    rows.append((what + ": handle", step, "handle D25", [f"{rid}Handle"], against, 0.0, None, None))


def lkey_screw(rid, what, step, seat, u, size, length, m, head_d, head_k, present, thread, key, leg_in, leg_out):
    """A socket-head screw turned with an L hex key: `leg_in` along the screw's axis from the head, `leg_out` at every
    15 degrees round it (the hex's corners as the key's diameter)."""
    screw_body(rid, seat, u, size, length, m, head_d, head_k)
    d = key / math.cos(math.radians(30))
    s0 = add(seat, u, head_k)
    cyl(f"{rid}KeyIn", s0, u, d, leg_in, f"{rid}Key")
    corner = add(s0, u, leg_in)
    a = [1, 0, 0] if abs(u[0]) < 0.9 else [0, 1, 0]
    e1 = cross(u, a)
    n = math.sqrt(sum(v * v for v in e1))
    e1 = [v / n for v in e1]
    e2 = cross(u, e1)
    swing = []
    for deg in range(0, 360, 15):
        t = math.radians(deg)
        dirn = [round(math.cos(t) * e1[i] + math.sin(t) * e2[i], 6) for i in range(3)]
        b = f"{rid}Swing{deg:03d}"
        cyl(f"{b}Leg", corner, dirn, d, leg_out, b)
        c("solid.sphere", name=f"{b}Bend", center=[round(v, 4) for v in corner], radius=d / 2, operation="join",
          participants=[b])
        swing.append(b)
    rows.append((what, step, f"{key:g} mm L hex key, the {leg_in:g} mm leg in the screw",
                 [f"{rid}Key"] + swing, present, 0.0, None, swing))
    rows.append((what + ": screw on its way in", step, f"M{size:g} × {length:g}, {length + 10:g} mm in",
                 [f"{rid}Screw"], [p for p in present if p not in thread], 0.0, None, None))


def probe(rid, what, step, tip, d, dia, present, target, hinge=None, turn=False, normal=None):
    """A straight probe with a round end touching `tip`, coming from direction `d` (world, hinge 0); its end's centre
    stands off along `normal` (default `d`), the outward normal of the face it touches."""
    r = dia / 2
    ctr = add(tip, normal or d, r)
    c("solid.sphere", name=f"{rid}End", center=[round(v, 4) for v in ctr], radius=r, operation="new_body",
      body_name=f"{rid}Probe")
    cyl(f"{rid}Stem", ctr, d, dia, 60 - r, f"{rid}Stem")
    join(f"{rid}Join", f"{rid}Probe", [f"{rid}Stem"])
    if turn:
        with_head([f"{rid}Probe"])
    tool = "finger D16" if dia >= 16 else f"latch probe D{dia:g}"
    rows.append((what, step, tool, [f"{rid}Probe"], [p for p in present if p not in target], 0.0, hinge, None))


def pliers(rid, what, step, tip, out, up, present):
    """Flat pliers gripping a nut across two flats: the nose's end at `tip`, the pliers along `out`, the nose's
    height along `up`."""
    side = cross(out, up)
    for part, (wd_, ht, ln, s0) in (("Nose", (10.5, 6.0, 35.0, 0.0)), ("Grip", (25.0, 15.0, 90.0, 35.0))):
        c("solid.box", name=f"{rid}{part}Box", corner=[-wd_ / 2, 0, -ht / 2], length=wd_, width=ln, height=ht,
          operation="new_body", body_name=f"{rid}{part}")
        o = add(add(tip, out, s0), up, 3.0)
        c("solid.move", name=f"{rid}{part}Place", bodies=[f"{rid}{part}"],
          matrix=[[side[0], out[0], up[0], o[0]], [side[1], out[1], up[1], o[1]], [side[2], out[2], up[2], o[2]]])
    join(f"{rid}Join", f"{rid}Nose", [f"{rid}Grip"])
    rows.append((what, step, "flat pliers", [f"{rid}Nose"], present, 0.0, None, None))


def plug(what, step, body, present):
    """A plug stand-in already in the design, pushed home: it must not touch the case on its way."""
    rows.append((what, step, "the plug", [body], present, 0.0, None, None))


KIT = ["Trigger", "Amp", "Buck", "Harness"]
BASE = ["Lower", "Baffle", "Dome", "Driver", "PrR", "PrL"] + KIT
HEAD = ["Shell", "Cover", "Boss", "BundleHead", "Module", "Adapter", "CamHead", "Flex", "Radio", "RadioTape", "RadioLead"]
HW = ["Bolt", "WasherHead", "DiscSprings", "WasherR", "WasherL", "Nut", "BundleDome"]
side = {1: "right", -1: "left"}

# 2. Trigger: on the bottom part's two standoffs, two M2 x 5 pan heads (D4 x 1.6) from above
for s in (1, -1):
    screw(f"Trig{side[s]}", f"trigger screw, {side[s]}", 2, [s * 7.62, YH, BZ + 1.6], [0, 0, 1], 2, 5, 1.6, 4.0, 1.6,
          ["Lower", "Trigger"], ["Lower", "Trigger"])
# ... without the kit, the Cube's socket board on the same standoffs
for s in (1, -1):
    screw(f"Usb{side[s]}", f"without the kit: socket board screw, {side[s]}", 2, [s * 7.62, YH, BZ + 1.57], [0, 0, 1],
          2, 5, 1.57, 4.0, 1.6, ["Lower", "UsbBoard"], ["Lower", "UsbBoard"])
# 4. Radiators: the dome upside down and empty; four ISO 4762 M3 x 12 (D5.5 x 3) with washers (0.5 mm) from inside,
# their heads on the flange's rear gasket at x = 45.0, into blind pilots in the seat. 90 mm between the two
# radiators' gaskets leaves no room for a straight driver: the 2.5 mm key's long leg goes in the screw. The right
# radiator first, then the left with the right in place.
for s, n in ((1, "R"), (-1, "L")):
    present = ["Dome", "PrR"] + (["PrL"] if s < 0 else [])
    for i, (sy, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        lkey_screw(f"Pr{n}{i+1}", f"{side[s]} radiator screw {i+1}", 4, [s * (XF - TF - 2.0 - 0.5), YR + sy * PRQ,
                   ZP + sz * PRQ], [-s, 0, 0], 3, 12, (XF + 1.0 - 0.1) - (XF - TF - 2.5), 5.5, 3.0, present,
                   ["Dome", f"Pr{n}"], 2.5, 60.0, 20.0)
# 5. Speaker: the driver face down on the baffle on the bench, four M4 x 10 pan heads (D8 x 3.1) from below through
# the baffle and its frame, the nuts (7 mm across flats) on the frame held with flat pliers from the corners; the
# driver stand-in's frame has no holes, so the screw's sweep is not checked against it. The pliers come in tilted up
# by 20 degrees, so their grip passes over the baffle.
for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    screw(f"Drv{i+1}", f"driver screw {i+1}", 5, [sx * DD, YD + sy * DD, ZB], [0, 0, -1], 4, 10, 5.8, 8.0, 3.1,
          ["Baffle", "Driver"], ["Driver"], through=False)
    ca, sa = math.cos(math.radians(20)), math.sin(math.radians(20))
    out = [ca * sx / math.sqrt(2), ca * sy / math.sqrt(2), sa]
    up = [-sa * sx / math.sqrt(2), -sa * sy / math.sqrt(2), ca]
    pliers(f"DrvNut{i+1}", f"driver nut {i+1}: held from the corner, tilted up 20°", 5,
           [sx * (DD - 4.0 / math.sqrt(2)), YD + sy * (DD - 4.0 / math.sqrt(2)), ZB + 2.4 + 1.0 + 2.0 + 0.1], out,
           up, ["Baffle", "Driver"])
# 6. Bay: the driver's pair is clamped in the amplifier's terminal with the module in hand (the terminal faces down
# into the bay's narrow wing, 8.7 mm wide), its two screws (M2, from below) too; then the module goes into its pocket
# and two M2 x 6 pan heads (D4 x 1.6) go up the round grooves into the ledges, their heads under the board's edges
probe("AmpWire", "speaker pair into the amplifier's terminal", 6, [AX0 + 0.3 - 0.01, BYM, ZPCB - 6.6], [-1, 0, 0],
      16, ["Amp"], ["Amp"])
for i, dy in enumerate((-2.5, 2.5)):
    captive(f"AmpTerm{i+1}", f"amplifier terminal screw {i+1}", 6, [AX0 + 0.3 + 3.75, BYM + dy, ZPCB - 11.6],
            [0, 0, -1], ["Amp"], ["Amp"])
for i, y in enumerate((SF, SB)):
    screw(f"Amp{i+1}", f"amplifier screw {'front' if i == 0 else 'back'}", 6, [AXM, y, ZPCB - 1.6], [0, 0, -1], 2, 6,
          1.6, 4.0, 1.6, ["Dome", "PrR", "PrL", "Amp", "Buck"], ["Dome", "Amp"])
# 7. Close the box: the 9 V pair into the trigger's terminal block and its two screws, with the dome and the baffle
# held aside on the 10 cm wires; then the four M3 x 25 socket heads (D5.5 x 3) from below through the bottom part's
# counterbores and the baffle into the dome's pads
TB = [TX + 10.16, YH - 16.383]             # the terminal block's middle (x, y); its wire openings face -y
probe("TrigWire", "9 V pair into the trigger's terminal block", 7, [TB[0], TB[1] - 3.6 - 0.01, BZ + 1.6 + 5.0],
      [0, -math.sqrt(0.5), math.sqrt(0.5)], 16, ["Lower", "Trigger"], ["Trigger"], normal=[0, -1, 0])
for i, dx in enumerate((-1.75, 1.75)):
    captive(f"TrigTerm{i+1}", f"trigger terminal screw {i+1}", 7, [TB[0] + dx, TB[1], BZ + 1.6 + 8.6], [0, 0, 1],
            ["Lower", "Trigger"], ["Trigger"])
for i, (x, y) in enumerate(PADS):
    screw(f"Bottom{i+1}", f"bottom screw {i+1}", 7, [x, y, 3.3], [0, 0, -1], 3, 25, ZD - 3.3, 5.5, 3.0, BASE, ["Dome"])
plug("USB-C plug into the trigger, from outside", 7, "TriggerPlug", ["Lower", "Baffle", "Dome"])
plug("without the kit: USB-C plug into the socket board", 7, "UsbPlug", ["Lower", "Baffle", "Dome"])
# 8. Yoke (the Cube's step 6, without the boss): two M3 x 12 countersunk from the front into the dome's seat, and the
# nylock into the pocket in its left cheek
s8 = BASE + ["Yoke"]
for s in (1, -1):
    screw(f"Yoke{side[s]}", f"yoke screw, {side[s]}", 8, w([s * 7.0, YA + 5.0 + 1.86, 0]), wd([0, -1, 0]), 3, 12,
          36.9 - (YA + 5.0 + 1.86), 6.0, 1.86, s8, ["Dome"], sunk=True)
probe("NutIn", "M4 nylock into the yoke's pocket", 8, w([-XO, YA, 0]), [-1, 0, 0], 16, s8, ["Yoke"])
# 9. Head, on the bench (the Cube's steps 6, 8 to 11): the cover onto the boss (four M3 x 8 countersunk from the
# cover's front), the ribbon into the module's camera port, the camera flex and the ribbon into the adapter held 30 mm
# behind the module, the eight pins into P3 (2 x 7, 2.0 mm pitch, x 20.9 to 34.9, its pins to 18.6 mm behind the
# glass), then the head onto the cover and its two M3 x 10 at the top. Behind the head the Music's dome stands where
# the screwdriver goes (at every hinge angle), so the head is closed before it goes onto the yoke.
for i, (x, z) in enumerate(((8, 10), (-8, 10), (-8, -10), (8, -10))):
    screw(f"Cover{i+1}", f"cover screw {i+1}", 9, w([x, CIN + 1.36, z]), wd([0, -1, 0]), 3, 8, BACK - (CIN + 1.36),
          5.9, 1.36, ["Cover", "Boss"], ["Boss"], through=False)
probe("Port", "ribbon into the module's camera port", 9, w([0.5, 14.5, 30.0]), wd([0, 1, 0]), 16, ["Module"],
      ["Module"])
probe("PortL", "the camera port's latch", 9, w([0.5, 14.5, 30.0]), wd([0, 1, 0]), 5, ["Module"], ["Module"])
c("solid.move", name="HoldAdapter", bodies=["Adapter"], copy=True, body_names=["AdapterOut"],
  translate=[round(30 * v, 4) for v in wd([0, 1, 0])])
s9o = ["Shell", "Module", "CamHead", "AdapterOut", "Radio", "RadioTape"]
for rid, what, z in (("Flex24", "camera flex into the adapter's 24-pin socket", 25.5),
                     ("Rib15", "ribbon into the adapter's 15-pin socket", 5.5)):
    probe(rid, what, 9, w([-12.0, 49.0, z]), wd([0, 1, 0]), 16, s9o, ["AdapterOut"])
    probe(rid + "L", f"the {what.split()[-2]} socket's latch", 9, w([-12.0, 49.0, z]), wd([0, 1, 0]), 5, s9o,
          ["AdapterOut"])
s9 = ["Shell", "Module", "CamHead", "Adapter", "Flex", "Radio", "RadioTape"]
probe("Pins", "the eight pins into P3", 9, w([27.9, 18.6, 20.35]), wd([0, 1, 0]), 16, s9, ["Module"])
for pin in (2, 10, 12, 14):
    probe("ThreadPin" + str(pin), f"H2 lead into P2 pin {pin}", 9, w([21.9 - pin, 18.6, 19.4]),
          wd([0, 1, 0]), 2, s9 + ["BundleHead"], ["Module"])
for s in (1, -1):
    screw(f"Top{side[s]}", f"top screw, {side[s]}", 9, w([s * 38.0, BACK, ZC]), wd([0, 1, 0]), 3, 10, 2.4, 5.6, 2.4,
          HEAD, ["Shell"])
# 10. Hinge: the closed head's tongue into the yoke's trough from the front, a washer either side, the M4 x 40 bolt
# from the right through the disc springs, the right cheek, the tongue and the left cheek into the nylock; checked at
# the hinge's three positions (it can go in at any)
HU = XO - 1.0 + 0.8 + 0.72
s10 = BASE + ["Yoke"] + HEAD + HW
screw("Bolt", "hinge bolt (M4 × 40), with the head on", 10, w([HU, YA, 0]), [1, 0, 0], 4, 40, HU + 14.9, 7.6, 2.2,
      [p for p in s10 if p != "Bolt"], ["Nut"], hinge=("-15 deg", "0 deg", "15 deg"))

checks = []      # (row index, hinge value or None)
for k, row in enumerate(rows):
    if row[6] is None:
        c("inspect.clearance", bodies=row[3], against=row[4], clearance=40)
        checks.append((k, None))
for h in ("-15 deg", "0 deg", "15 deg"):
    c("parameters.change", name="hinge", expression=h)
    for k, row in enumerate(rows):
        if row[6] is not None and h in row[6]:
            c("inspect.clearance", bodies=row[3], against=row[4], clearance=40)
            checks.append((k, h))
c("parameters.change", name="hinge", expression="0 deg")
# ... and the head on its way onto the yoke: the closed head (without its wires, which bend) moved 2 to 40 mm to the
# front of its place at hinge 0 must not touch the base, the yoke or the nut
SLIDE = ["Shell", "Cover", "Boss", "Module", "Adapter", "CamHead", "Flex", "Radio", "RadioTape", "RadioLead"]
FWD = wd([0, -1, 0])
prev = 0
for dist in (2, 5, 10, 20, 40):
    c("solid.move", name=f"HeadOff{dist}", bodies=SLIDE, translate=[round((dist - prev) * v, 4) for v in FWD])
    prev = dist
    rows.append((f"the closed head {dist} mm in front of its place on the yoke", 10, "the head itself", SLIDE,
                 BASE + ["Yoke", "Nut"], 0.0, "slide", None))
    c("inspect.clearance", bodies=SLIDE, against=BASE + ["Yoke", "Nut"], clearance=40)
    checks.append((len(rows) - 1, None))
c("solid.move", name="HeadBack", bodies=SLIDE, translate=[round(-prev * v, 4) for v in FWD])


def free_swing(swing, hit):
    """The longest run of free key positions round the circle, in degrees."""
    free = [b not in hit for b in swing]
    if all(free):
        return 360
    best = run = 0
    for f in free + free:
        run = run + 1 if f else 0
        best = max(best, run)
    return min(best, len(swing)) * 360 // len(swing)


if __name__ == "__main__":
    if sys.argv[1] == "write":
        json.dump({"commands": cmds}, open(sys.argv[2], "w"), indent=0)
        print(len(cmds), "commands,", len(checks), "checks")
    else:
        res = json.load(open(sys.argv[2]))
        res = res["results"] if isinstance(res, dict) else res
        out = [r.get("result", r) for r in res if isinstance(r, dict) and "near" in r.get("result", r)]
        bad = 0
        print("| Check | Step | Hinge | Tool | Nearest part | Clearance |")
        print("|---|---|---|---|---|---|")
        for (k, h), r in zip(checks, out):
            what, step, tool, bodies, against, limit, _, swing = rows[k]
            note = ""
            if swing:
                hit = {o["a"] for o in r.get("overlaps", [])} | {o["b"] for o in r.get("overlaps", [])}
                deg = free_swing(swing, hit)
                keep = [b for b in bodies if b not in hit]
                note = f", swings {deg}°"
                ok_swing = bodies[0] not in hit and deg >= 60
                r = dict(r, overlaps=[o for o in r.get("overlaps", []) if bodies[0] in (o["a"], o["b"])],
                         near=[n for n in r.get("near", []) if n["a"] in keep or n["b"] in keep])
            if r.get("overlaps"):
                o = r["overlaps"][0]
                gap, near = -o.get("volume_mm3", 0), (o["b"] if o["a"] in bodies else o["a"])
            elif r.get("near"):
                n = min(r["near"], key=lambda x: x["distance_mm"])
                gap, near = n["distance_mm"], (n["b"] if n["a"] in bodies else n["a"])
            else:
                gap, near = None, "nothing within 40 mm"
            ok = gap is None or (gap >= limit if limit > 0 else gap > 0)
            if swing:
                ok = ok_swing and (gap is None or gap > 0 or not r.get("overlaps"))
            bad += not ok
            g_txt = "> 40 mm" if gap is None else (f"overlaps {-gap:.2f} mm³" if gap < 0 else f"{gap:.2f} mm")
            hh = "" if h is None else h.replace(" deg", "°")
            print(f"| {what} | {step} | {hh} | {tool}{note} | {near} | {g_txt}{'' if ok else ' FAIL'} |")
        print(f"\n{len(checks)} checks, {bad} failed")
        sys.exit(1 if bad else 0)
