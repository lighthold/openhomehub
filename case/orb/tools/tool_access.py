# Tool access for the Orb: for every screw, nut and plug, at the assembly step where it goes in, with only the parts
# fitted by then in place, a stand-in for the tool (screwdriver, finger, latch probe) and for the screw on its way in,
# measured against those parts with SolidCraft. Write the script, run it on the saved design, then read the results:
#   python3 case/orb/tools/tool_access.py write tools.json
#   solidcraft-cli run case/orb/orb.solidcraft.json --save orb.sc
#   solidcraft-cli run tools.json --in orb.sc --results --json-out tools_out.json
#   python3 case/orb/tools/tool_access.py report tools_out.json
# The tools: a screwdriver is a D6 shaft (M3; D4 for M2/M2.5, never thinner than the head) 60 mm long from the head,
# then a D25 handle 80 mm long, swept over the screw's whole way in; the screw (shank and head) is swept over its own
# length plus 10 mm before its tip meets the thread; a finger is a D16 probe with a round end, 60 mm long; a latch
# probe (an FFC socket's flip lock) is D5. A shaft must keep 0.5 mm from everything (from the walls of a hole it goes
# through); the handle, the screw and the probes must not touch anything but the part they work on.
# Positions: device coordinates (x right, y back from the screen, z up the screen; the ball's centre is the origin) are
# turned into the standing pose (the device tilted back 24 degrees about x), where the design's parts are.
import json
import math
import sys

T = math.radians(24)
CO, SI = math.cos(T), math.sin(T)


def w(p):
    """A device point (or direction) in the standing pose."""
    x, y, z = p
    return [round(x, 4), round(CO * y + SI * z, 4), round(-SI * y + CO * z, 4)]


cmds = []
rows = []        # (row id, what, step, tool, body names checked, parts it may touch, the limit)


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


def add(a, b, k):
    return [a[i] + k * b[i] for i in range(3)]


def cyl(name, base, axis, d, h, body):
    c("solid.cylinder", name=name, base=[round(v, 4) for v in base], axis=[round(v, 6) for v in axis], radius=d / 2,
      height=round(h, 4), operation="new_body", body_name=body)


def join(name, target, tools):
    c("solid.combine", name=name, target=target, tools=tools, operation="join", keep_tools=False)


def screw(rid, what, step, seat, u, size, length, m, head_d, head_k, present, thread):
    """A screw whose head bears at `seat` (standing pose) with the driver on the `u` side; its thread starts `m` mm
    from the seat in `thread` (the nut or the part it cuts its thread in); `present`: the parts fitted at its step."""
    shaft_d = 6.0 if size >= 3 else 4.0
    shaft_d = max(shaft_d, head_d)
    travel = (length + 10) + (length - m)           # from its start to tight
    # the screw on its way in: tip from m + length + 10 to m from the seat (just clear of the thread's start)
    s0 = -m + 0.1
    cyl(f"{rid}Shank", add(seat, u, s0), u, size, 2 * length + 10 - 0.1, f"{rid}Screw")
    cyl(f"{rid}Head", add(seat, u, -m + length), u, head_d, length + 10 + head_k, f"{rid}ScrewHead")
    join(f"{rid}ScrewJoin", f"{rid}Screw", [f"{rid}ScrewHead"])
    # the driver, tight, and its handle over the whole way in
    cyl(f"{rid}ShaftBody", add(seat, u, head_k), u, shaft_d, 60, f"{rid}Shaft")
    cyl(f"{rid}HandleBody", add(seat, u, head_k + 60), u, 25, 80 + travel, f"{rid}Handle")
    rows.append((rid, what, step, f"screwdriver D{shaft_d:g} × 60, handle D25", [f"{rid}Shaft"], present, 0.5))
    rows.append((rid + "h", what + ": handle", step, "handle D25", [f"{rid}Handle"], present, 0.0))
    rows.append((rid + "s", what + ": screw on its way in", step, f"M{size:g} × {length:g}, {length + 10:g} mm in",
                 [f"{rid}Screw"], [p for p in present if p != thread], 0.0))


def probe(rid, what, step, tip, d, dia, present, target):
    """A straight probe with a round end touching `tip`, coming from direction `d` (standing pose)."""
    r = dia / 2
    ctr = add(tip, d, r)
    c("solid.sphere", name=f"{rid}End", center=[round(v, 4) for v in ctr], radius=r, operation="new_body",
      body_name=f"{rid}Probe")
    cyl(f"{rid}Stem", ctr, d, dia, 60 - r, f"{rid}Stem")
    join(f"{rid}Join", f"{rid}Probe", [f"{rid}Stem"])
    tool = "finger D16" if dia >= 16 else f"latch probe D{dia:g}"
    rows.append((rid, what, step, tool, [f"{rid}Probe"], [p for p in present if p not in target], 0.0))


def moved(tag, bodies, **move):
    """Copies of `bodies` moved as the step holds them (the bezel lifted or held away)."""
    names = [b + tag for b in bodies]
    c("solid.move", name="Hold" + tag, bodies=bodies, copy=True, body_names=names, **move)
    return names


DOWN = [0, 0, -1]
UP = [0, 0, 1]

# 2. Speaker box: the two nuts pressed into the clamp ring's pockets (the ring in your hand), the driver on its foam
# ring in the box, the clamp ring over it onto its lugs; the two M3 x 10 screws from below through the floor and the
# lugs into the nuts. The lid is not on yet.
s2 = ["Box", "Driver", "Clamp", "LugNutR", "LugNutL"]
for s, n in ((1, "R"), (-1, "L")):
    probe(f"Nut{n}", f"lug nut, {'right' if s > 0 else 'left'}: into the clamp ring's pocket", 2, [s * 30.0, 22.0, -34.6],
          UP, 16, ["Clamp"], [])
    screw(f"Lug{n}", f"driver lug screw, {'right' if s > 0 else 'left'}", 2, [s * 30.0, 22.0, -42.6], DOWN, 3, 10,
          5.5, 5.6, 2.4, s2, f"LugNut{n}")
# 2. (end) The lid on its foam gasket, six M3 x 10 pan head from the front through the lid into the bosses inside the
# box's rim (the box on the bench, lid up)
s2l = s2 + ["BoxLid", "LidGasket"]
for i, (x, z) in enumerate(((61.0, 0.0), (30.5, 52.83), (-30.5, 52.83), (-61.0, 0.0), (-30.0, -41.0), (30.0, -41.0))):
    screw(f"Lid{i+1}", f"lid screw {i+1}", 2, w([x, -4.3, z]), w([0, -1, 0]), 3, 10, 2.95, 5.6, 2.4, s2l, "Box")
# 4. Box into the dome: three M3 x 16 from below through the floor's posts into the box
s4 = ["Orb", "Box", "BoxLid", "LidGasket", "Driver", "Clamp", "LugNutR", "LugNutL"]
for i, (x, y) in enumerate(((36.0, 10.0), (-36.0, 10.0), (0.0, -16.0))):
    screw(f"Post{i+1}", f"box screw {i+1}", 4, [x, y, -51.0], DOWN, 3, 16, 8.4, 5.6, 2.4, s4, "Box")
# 5. The camera adapter on the lid's front, then the ribbon into its 15-pin socket (on its lower edge, assumed
# centred on its front face): nothing stands in front of the lid yet
RADIO = ["Radio", "RadioParts", "RadioUSB", "RadioAntenna", "RadioTape"]
s5 = s4 + RADIO + ["Adapter"]
probe("Rib15", "ribbon into the adapter's 15-pin socket", 5, w([0, -8.4, 36.0]), w([0, -1, 0]), 16, s5, ["Adapter"])
probe("Rib15L", "the 15-pin socket's latch", 5, w([0, -8.4, 36.0]), w([0, -1, 0]), 5, s5, ["Adapter"])
# Seat the contacts while the display assembly is separate from the dome.
for name, x, y, z in (("UART", -9, -4.4, 17.23), ("Power", 32, -4.05, 19.77)):
    probe(name, "H2 " + name + " on J8", 6, w([x, y, z]), w([0, 1, 0]), 16,
          ["Bezel", "Glass", "PCB", "Head"], [])
# 7. The bezel (camera and board in it) held swung up and over about its top edge, face up and back, while the camera flex goes into
# the adapter's 24-pin socket (on its upper edge): the hinge line is the top of the dome's opening
hinge = w([0, -14.2, 68.0])
up = moved("Up", ["Bezel", "Glass", "PCB", "Head"], angle="-120 deg", axis=[1, 0, 0], origin=hinge)
s7 = s5 + up
probe("Flex24", "camera flex into the adapter's 24-pin socket", 7, w([0, -8.4, 56.0]), w([0, -1, 0]), 16, s7,
      ["Adapter"])
probe("Flex24L", "the 24-pin socket's latch", 7, w([0, -8.4, 56.0]), w([0, -1, 0]), 5, s7, ["Adapter"])
# 8. The bezel held 25 mm in front of its place, face forward: the ribbon into the board's camera port (bottom edge,
# from below), the speaker plug into the SPK header (left edge, from the left), the USB-C plug into the "USB" port
# (bottom edge, from below)
g = 25.0
fwd = moved("Fwd", ["Bezel", "Glass", "PCB", "Head", "SpkPlug", "Plug"], translate=w([0, -g, 0]))
s8 = s5 + fwd
# (a finger keeps behind the bezel's back, 14.2 mm behind the face: its axis 8.2 mm further back)
probe("Csi", "ribbon into the board's camera port", 8, w([-4.0, -6.0 - g, -34.0]), w(DOWN), 16, s8, ["PCBFwd"])
probe("CsiL", "the camera port's latch", 8, w([-4.0, -10.5 - g, -34.0]), w(DOWN), 5, s8, ["PCBFwd"])
probe("Spk", "speaker plug into the SPK header", 8, w([-49.5, -6.0 - g, 14.65]), w([-1, 0, 0]), 16, s8,
      ["SpkPlugFwd", "PCBFwd"])
probe("Usb", "USB-C plug into the board", 8, w([12.4, -6.0 - g, -46.65]), w(DOWN), 16, s8, ["PlugFwd"])
# 9. Close: the bezel on the dome, four M3 x 12 from the back through the dome into the bezel
s9 = RADIO + ["RadioPins", "RadioPower", "Orb", "Bezel", "Box", "BoxLid", "LidGasket", "Driver", "Clamp", "LugNutR", "LugNutL", "Glass", "PCB", "Plug", "Adapter",
      "Head", "Ribbon", "SpkPlug"]
for i, (x, z) in enumerate(((43.134, 37.134), (-43.134, 37.134), (-57.321, -26.863), (57.321, -26.863))):
    screw(f"Bezel{i+1}", f"bezel screw {i+1}", 9, w([x, -7.5, z]), w([0, 1, 0]), 3, 12, 6.7, 5.6, 2.4, s9, "Bezel")

for rid, what, step, tool, bodies, against, limit in rows:
    c("inspect.clearance", bodies=bodies, against=against, clearance=40)

if __name__ == "__main__":
    if sys.argv[1] == "write":
        json.dump({"commands": cmds}, open(sys.argv[2], "w"), indent=0)
        print(len(cmds), "commands,", len(rows), "checks")
    else:
        res = json.load(open(sys.argv[2]))
        res = res["results"] if isinstance(res, dict) else res
        checks = [r.get("result", r) for r in res if isinstance(r, dict) and "near" in r.get("result", r)]
        bad = 0
        print("| Check | Step | Tool | Nearest part | Clearance |")
        print("|---|---|---|---|---|")
        for (rid, what, step, tool, bodies, against, limit), r in zip(rows, checks):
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
            print(f"| {what} | {step} | {tool} | {near} | {g_txt}{'' if ok else ' FAIL'} |")
        print(f"\n{len(rows)} checks, {bad} failed")
