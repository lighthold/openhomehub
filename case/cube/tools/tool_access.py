# Tool access for the Cube: for every screw, nut and plug, at the assembly step where it goes in, with only the parts
# fitted by then in place, a stand-in for the tool (screwdriver, hex key bit, pliers, finger, latch probe) and for the
# screw on its way in, measured against those parts with SolidCraft. Write the script, run it on the saved design,
# then read the results:
#   python3 case/cube/tools/tool_access.py write tools.json
#   solidcraft-cli run case/cube/cube.solidcraft.json --save cube.sc
#   solidcraft-cli run tools.json --in cube.sc --results --json-out tools_out.json
#   python3 case/cube/tools/tool_access.py report tools_out.json
# The tools: a screwdriver is a shaft 60 mm long from the head (D4 for M2, D6 for M3 and M4, never thinner than the
# head), then a D25 handle 80 mm long, swept over the screw's whole way in; the screw (shank and head) is swept over
# its own length plus 10 mm before its tip meets the thread; flat pliers are a 10.5 × 6 mm nose 35 mm long and a
# 25 × 15 mm grip 90 mm long; a finger is a D16 probe with a round end, 60 mm long; a latch probe (an FFC socket's flip
# lock) is D5. A shaft must keep 0.5 mm from everything (from the walls of a hole it goes through); the handle, the
# screw, the pliers and the probes must not touch anything but the part they work on.
# Positions in the head are device coordinates (x right, y back from the glass, z up the screen, module centre at
# x = z = 0), turned into the world as gen_cube.py places the head (tilted back 15 degrees, lifted by Z0); the head's
# parts turn about the hinge with the parameter `hinge`, and so do the tools that work on them.
import json
import math
import sys

TILT = math.radians(15.0)
S, C = math.sin(TILT), math.cos(TILT)
Z0, YC = 73.5695, 68.9671                  # gen_cube.py: the head's lift, the base's axis (world y)
YA, XO, ZC, CIN, BACK = 28.4, 17.9, 48.65, 19.5, 21.9
HINGE = [0, round(YA * C, 4), round(-YA * S + Z0, 4)]     # the hinge's axis, world (y, z) at x = 0


def w(p):
    """A head (device) point in the world at hinge 0."""
    x, y, z = p
    return [round(x, 4), round(y * C + z * S, 4), round(-y * S + z * C + Z0, 4)]


def wd(d):
    """A head (device) direction in the world at hinge 0."""
    x, y, z = d
    return [x, round(y * C + z * S, 6), round(-y * S + z * C, 6)]


cmds = []
rows = []        # (what, step, tool, body names, parts it may not touch, the limit, hinge values)


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


def add(a, b, k):
    return [a[i] + k * b[i] for i in range(3)]


def cyl(name, base, axis, d, h, body):
    c("solid.cylinder", name=name, base=[round(v, 4) for v in base], axis=[round(v, 6) for v in axis], radius=d / 2,
      height=round(h, 4), operation="new_body", body_name=body)


def join(name, target, tools):
    c("solid.combine", name=name, target=target, tools=tools, operation="join", keep_tools=False)


def with_head(names):
    """Turn tool bodies with the head about the hinge (they follow the parameter `hinge`)."""
    c("solid.move", name="Turn" + names[0], bodies=names, angle="-hinge", axis=[1, 0, 0], origin=HINGE)


def screw(rid, what, step, seat, u, size, length, m, head_d, head_k, present, thread, hinge=None, turn=False,
          through=True, sunk=False):
    """A screw whose head bears at `seat` (world, hinge 0) with the driver on the `u` side; its thread starts `m` mm
    from the seat in `thread` (a part, or parts, the screw passes or cuts its thread in); `present`: the parts fitted
    at its step. For a countersunk screw `seat` is the plane under its head's top face and `head_k` its depth;
    `through`: the driver goes down a hole (0.5 mm all round), not onto a head flush with an open face; `sunk`: a
    countersunk head at the bottom of such a hole, where the driver's first 0.5 mm stands in the countersink (the
    head's seat, whose rim a shaft as wide as the head always meets), so the 0.5 mm all round is measured on the shaft
    above that and its tip only must not cut into the seat."""
    shaft_d = max(6.0 if size >= 3 else 4.0, head_d)
    travel = (length + 10) + (length - m)
    cyl(f"{rid}Shank", add(seat, u, -m + 0.1), u, size, 2 * length + 10 - 0.1, f"{rid}Screw")
    cyl(f"{rid}Head", add(seat, u, -m + length), u, head_d, length + 10 + head_k, f"{rid}ScrewHead")
    join(f"{rid}ScrewJoin", f"{rid}Screw", [f"{rid}ScrewHead"])
    tip = 0.5 if sunk else 0.0
    cyl(f"{rid}ShaftBody", add(seat, u, head_k + tip), u, shaft_d, 60 - tip, f"{rid}Shaft")
    if sunk:
        cyl(f"{rid}TipBody", add(seat, u, head_k), u, shaft_d, tip, f"{rid}Tip")
    cyl(f"{rid}HandleBody", add(seat, u, head_k + 60), u, 25, 80 + travel, f"{rid}Handle")
    if turn:
        with_head([f"{rid}Screw", f"{rid}Shaft", f"{rid}Handle"] + ([f"{rid}Tip"] if sunk else []))
    rows.append((what, step, f"screwdriver D{shaft_d:g} × 60" + (", above the countersink" if sunk else ""),
                 [f"{rid}Shaft"], present, 0.5 if through else 0.0, hinge))
    if sunk:
        rows.append((what + ": driver's tip in the countersink", step, f"screwdriver D{shaft_d:g}, first 0.5 mm",
                     [f"{rid}Tip"], present, 0.0, hinge))
    rows.append((what + ": handle", step, "handle D25", [f"{rid}Handle"], present, 0.0, hinge))
    rows.append((what + ": screw on its way in", step, f"M{size:g} × {length:g}, {length + 10:g} mm in",
                 [f"{rid}Screw"], [p for p in present if p not in thread], 0.0, hinge))


def probe(rid, what, step, tip, d, dia, present, target, hinge=None, turn=False):
    """A straight probe with a round end touching `tip`, coming from direction `d` (world, hinge 0)."""
    r = dia / 2
    ctr = add(tip, d, r)
    c("solid.sphere", name=f"{rid}End", center=[round(v, 4) for v in ctr], radius=r, operation="new_body",
      body_name=f"{rid}Probe")
    cyl(f"{rid}Stem", ctr, d, dia, 60 - r, f"{rid}Stem")
    join(f"{rid}Join", f"{rid}Probe", [f"{rid}Stem"])
    if turn:
        with_head([f"{rid}Probe"])
    tool = "finger D16" if dia >= 16 else f"latch probe D{dia:g}"
    rows.append((what, step, tool, [f"{rid}Probe"], [p for p in present if p not in target], 0.0, hinge))


def pliers(rid, what, step, tip, out, up, present):
    """Flat pliers gripping a nut across two flats: the nose's end at `tip`, the pliers along `out` (horizontal),
    the nose's height along `up`."""
    side = [out[1] * up[2] - out[2] * up[1], out[2] * up[0] - out[0] * up[2], out[0] * up[1] - out[1] * up[0]]
    for part, (wd_, ht, ln, s0) in (("Nose", (10.5, 6.0, 35.0, 0.0)), ("Grip", (25.0, 15.0, 90.0, 35.0))):
        c("solid.box", name=f"{rid}{part}Box", corner=[-wd_ / 2, 0, -ht / 2], length=wd_, width=ln, height=ht,
          operation="new_body", body_name=f"{rid}{part}")
        o = add(add(tip, out, s0), up, 3.0)
        c("solid.move", name=f"{rid}{part}Place", bodies=[f"{rid}{part}"],
          matrix=[[side[0], out[0], up[0], o[0]], [side[1], out[1], up[1], o[1]], [side[2], out[2], up[2], o[2]]])
    join(f"{rid}Join", f"{rid}Nose", [f"{rid}Grip"])
    rows.append((what, step, "flat pliers", [f"{rid}Nose"], present, 0.0, None))


BASE = ["Lower", "Baffle", "Gasket", "Dome", "Driver", "UsbBoard"]
HEAD = ["Shell", "Cover", "Boss", "WireBoss", "Module", "Adapter", "CamHead", "Flex", "Radio", "RadioTape", "RadioLead"]
HW = ["Bolt", "WasherHead", "DiscSprings", "WasherR", "WasherL", "Nut", "WireDome"]

# 2. Power socket: the board on the bottom part's two standoffs, two M2 x 5 from above into the standoffs
F, BZ = 32.4, 4.4
for s, n in ((1, "R"), (-1, "L")):
    screw(f"Usb{n}", f"socket board screw, {'right' if s > 0 else 'left'}", 2, [s * 7.62, YC + F - 2.64, BZ + 1.57],
          [0, 0, 1], 2, 5, 1.57, 4.0, 1.6, ["Lower", "UsbBoard"], ["Lower", "UsbBoard"])
# 3. Speaker: the gasket on the baffle and the driver face down on it (on the bench), two M3 x 10 from below through
# the baffle, the gasket and its lugs, the nuts on top held with flat pliers from outside (the basket leaves 0.6 mm
# beside them); the driver stand-in's lugs have no holes, so the screw's sweep is not checked against it
for s, n in ((1, "R"), (-1, "L")):
    screw(f"Lug{n}", f"driver lug screw, {'right' if s > 0 else 'left'}", 3, [s * 30.0, YC, 16.0], [0, 0, -1], 3, 10,
          4.4, 5.6, 2.4, ["Baffle", "Gasket", "Driver"], ["Driver"])
    pliers(f"LugNut{n}", f"lug nut, {'right' if s > 0 else 'left'}: held from outside", 3, [s * 27.0, YC, 20.5],
           [s, 0, 0], [0, 0, 1], ["Baffle", "Gasket", "Driver"])
# 5. Bottom: upside down, four M3 x 25 from below through the plinth, the baffle and the gasket into the dome's pads
# (the thread starts at the dome's underside, z 18.9)
q = 32 / math.sqrt(2)
for i, (x, y) in enumerate([(q, YC - q), (-q, YC - q), (31.0, YC - 8.0), (-31.0, YC - 8.0)]):
    screw(f"Bottom{i+1}", f"bottom screw {i+1}", 5, [x, y, 3.3], [0, 0, -1], 3, 25, 15.6, 5.6, 2.4, BASE, ["Dome"])
# 6. Yoke: two M3 x 12 countersunk from the front through its trough into the dome's seat
s6 = BASE + ["Yoke"]
for s, n in ((1, "R"), (-1, "L")):
    screw(f"Yoke{n}", f"yoke screw, {'right' if s > 0 else 'left'}", 6, w([s * 7.0, YA + 5.0 + 1.86, 0]),
          wd([0, -1, 0]), 3, 12, 36.9 - (YA + 5.0 + 1.86), 6.0, 1.86, s6, ["Dome"], sunk=True)
# ... the cover onto the boss (both in your hands): four M3 x 8 countersunk from the cover's front into the boss
for i, (x, z) in enumerate(((8, 10), (-8, 10), (-8, -10), (8, -10))):
    screw(f"Cover{i+1}", f"cover screw {i+1}", 6, w([x, CIN + 1.36, z]), wd([0, -1, 0]), 3, 8, BACK - (CIN + 1.36), 5.9, 1.36,
          ["Cover", "Boss"], ["Boss"], through=False)
# ... the nylock into the yoke's left cheek, from the left
probe("NutIn", "M4 nylock into the yoke's pocket", 6, w([-XO, YA, 0]), [-1, 0, 0], 16, s6, ["Yoke"])
# ... the hinge's M4 x 40 bolt from the right, turned with a 2.5 mm hex bit (button head D7.6)
HU = XO - 1.0 + 0.8 + 0.72
s6h = s6 + ["Boss", "Cover", "WireBoss"] + [p for p in HW if p != "Bolt"]
screw("Bolt", "hinge bolt (M4 × 40)", 6, w([HU, YA, 0]), [1, 0, 0], 4, 40, HU + 14.9, 7.6, 2.2, s6h, ["Nut"])
# 9. Module: the 5 cm ribbon into the module's camera port while the module lies on the bench, back up (in the shell
# the adapter and the camera flex lie over the port); then the module into the shell, and the camera flex and the
# ribbon's other end into the adapter held 30 mm behind its place (the flex and the ribbon reach), its sockets assumed
# centred on its back face (24-pin at the top edge, 15-pin at the bottom edge); then the adapter onto the module's back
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
# 10. Wire up: the power pair onto the 5V and GND pins at the header's end nearest the USB ports
probe("Pins", "power pair onto the header's 5V and GND pins", 10, w([33.5, 18.5, 20.4]), wd([0, 1, 0]), 16, s9,
      ["Module"])
for pin in (2, 10, 12, 14):
    probe("ThreadPin" + str(pin), f"H2 lead into P2 pin {pin}", 10, w([21.9 - pin, 18.6, 19.4]),
          wd([0, 1, 0]), 2, s9, ["Module"])
# 11. Close: the head hooked onto the cover and swung back, two M3 x 10 from behind at the top into the head's bosses;
# the hinge's bolt again, to set its friction with the head on. At each of the hinge's three positions.
s11 = BASE + ["Yoke"] + HEAD + HW
for s, n in ((1, "R"), (-1, "L")):
    screw(f"Top{n}", f"top screw, {'right' if s > 0 else 'left'}", 11, w([s * 38.0, BACK, ZC]), wd([0, 1, 0]), 3, 10,
          2.4, 5.6, 2.4, s11, ["Shell"], hinge=("-15 deg", "0 deg", "15 deg"), turn=True)
screw("BoltOn", "hinge bolt, friction set with the head on", 11, w([HU, YA, 0]), [1, 0, 0], 4, 40, HU + 14.9, 7.6,
      2.2, [p for p in s11 if p != "Bolt"], ["Nut"], hinge=("-15 deg", "0 deg", "15 deg"))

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
            what, step, tool, bodies, against, limit, _ = rows[k]
            if r.get("overlaps"):
                o = r["overlaps"][0]
                gap, near = -o.get("volume_mm3", 0), (o["b"] if o["a"] in bodies else o["a"])
            elif r.get("near"):
                n = min(r["near"], key=lambda x: x["distance_mm"])
                gap, near = n["distance_mm"], (n["b"] if n["a"] in bodies else n["a"])
            else:
                gap, near = None, "nothing within 40 mm"
            ok = gap is None or (gap >= limit if limit > 0 else gap > 0)
            bad += not ok
            g_txt = "> 40 mm" if gap is None else (f"overlaps {-gap:.2f} mm³" if gap < 0 else f"{gap:.2f} mm")
            hh = "" if h is None else h.replace(" deg", "°")
            print(f"| {what} | {step} | {hh} | {tool} | {near} | {g_txt}{'' if ok else ' FAIL'} |")
        print(f"\n{len(checks)} checks, {bad} failed")
