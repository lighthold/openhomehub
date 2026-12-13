# Tool-access check for the Orb Music: can every screw be driven, every nut held and every connector plugged, at the
# assembly step where that happens, with the parts fitted before it in place and the parts fitted after it absent?
# Writes a SolidCraft command script that adds the tools as bodies to the saved design and measures them with
# inspect.clearance against the parts present at that step, and reads the results back into the README's table.
#   python3 tool_access.py write <outdir>/tool_access.json
#   solidcraft-cli run case/orb-music/orb-music.solidcraft.json --save <outdir>/orb-music.sc
#   solidcraft-cli run <outdir>/tool_access.json --in <outdir>/orb-music.sc --results --json-out <outdir>/tool_access.out.json
#   python3 tool_access.py report <outdir>/tool_access.out.json        (prints the table; exit status 1 on a failure)
# The script only adds tool bodies; the design it runs on is never saved.
#
# The tools (the owner's rules for the Music cases):
# - driver: a straight shaft along the screw's axis out from its head, D4 for M2/M2.5 and D6 for M3/M4, 60 mm (75 for the bezel), then a
#   D25 x 80 mm handle, swept out over the screw's travel (twice its length + 10 mm). It must touch nothing; where the shaft runs in a hole it needs 0.5 mm all round.
# - where only an L hex key fits: the key (20 mm and 60 mm legs, as thick as its hex's corners) with one leg in the
#   screw and the other at every 15 degrees round the screw's axis; it passes with 60 degrees or more of free swing.
# - the screw on the tool's tip: its head's diameter, from the seated head's top out by twice its length + 10 mm (it
#   travels its own length + 10 mm before its tip meets the hole).
# - connectors: a finger, a D16 rod with a round end, 60 mm long, whose tip comes to 0.5 mm of the connector from an
#   open side; a latch: the same at D5.
# A tool's distance to the part it works on (the stand-in carrying the screw's head) is left out of its smallest
# clearance, since the tool sits on that head; an overlap with that part still fails it.
import json
import math
import sys

TILT = math.radians(24.0)
C, S = math.cos(TILT), math.sin(TILT)
OY = 18.7431                  # the ball's centre in device coordinates (y); the tilt turns about it


def W(p):
    """Device coordinates (y back from the screen, z up the screen) to the standing pose (z up, ball centre at 0)."""
    x, y, z = p
    y -= OY
    return [x, C * y + S * z, -S * y + C * z]


def Wd(v):
    x, y, z = v
    return [x, C * y + S * z, -S * y + C * z]


def unit(v):
    n = math.sqrt(sum(a * a for a in v))
    return [a / n for a in v]


def add(p, v, k=1.0):
    return [p[i] + k * v[i] for i in range(3)]


cmds = []
items = []      # {name, step, kind, tool, bodies: {tool body: role}, against, own, keys}


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


def rnd(v):
    return [round(a, 4) for a in v]


def cyl(body, base, axis, r, h, join=False):
    p = dict(name=body + ("J%d" % len(cmds)), base=rnd(base), axis=rnd(unit(axis)), radius=r, height=round(h, 4))
    if join:
        p.update(operation="join", participants=[body])
    else:
        p.update(operation="new_body", body_name=body)
    c("solid.cylinder", **p)


def sphere(body, centre, r):
    c("solid.sphere", name=body + ("S%d" % len(cmds)), center=rnd(centre), radius=r, operation="join",
      participants=[body])


def driver(nm, top, axis, shaft_r, travel=0.0, reach=60.0):
    """Straight driver: shaft from 0.05 mm off the head's top, then the handle, swept out over the screw's travel."""
    axis = unit(axis)
    s0 = add(top, axis, 0.05)
    cyl(nm + "_shaft", s0, axis, shaft_r, reach)
    cyl(nm + "_handle", add(s0, axis, reach), axis, 12.5, 80.0 + travel)
    return {nm + "_shaft": "shaft", nm + "_handle": "handle"}


def sweep(nm, top, axis, head_r, length):
    """The screw on the tool's tip, travelling out from its seat: head top + 2 L + 10 mm."""
    cyl(nm + "_screw", add(top, unit(axis), 0.05), axis, head_r, 2 * length + 10.0)
    return {nm + "_screw": "screw"}


def lkey(nm, top, axis, leg_in, leg_out, r, step=15):
    """L key with leg_in along the axis from the head's top and leg_out at every `step` degrees round it."""
    axis = unit(axis)
    s0 = add(top, axis, 0.05)
    cyl(nm + "_keyin", s0, axis, r, leg_in)
    corner = add(s0, axis, leg_in)
    a = [1, 0, 0] if abs(axis[0]) < 0.9 else [0, 1, 0]
    u = unit([axis[1] * a[2] - axis[2] * a[1], axis[2] * a[0] - axis[0] * a[2], axis[0] * a[1] - axis[1] * a[0]])
    v = [axis[1] * u[2] - axis[2] * u[1], axis[2] * u[0] - axis[0] * u[2], axis[0] * u[1] - axis[1] * u[0]]
    out = {nm + "_keyin": "key"}
    for deg in range(0, 360, step):
        t = math.radians(deg)
        d = [math.cos(t) * u[i] + math.sin(t) * v[i] for i in range(3)]
        b = "%s_k%03d" % (nm, deg)
        cyl(b, corner, d, r, leg_out)
        sphere(b, corner, r)
        out[b] = "swing"
    return out


def finger(nm, tip, toward, r=8.0, length=60.0, gap=0.5, normal=None):
    """A round-ended rod whose end comes to `gap` of `tip` on a face with the outward `normal` (default: `toward`),
    reaching in along -toward (toward points out of the case)."""
    d = unit(toward)
    ctr = add(tip, unit(normal or toward), r + gap)
    cyl(nm, ctr, d, r, length - r)
    sphere(nm, ctr, r)
    return {nm: "finger" if r > 4 else "latch"}


def item(name, step, kind, tool, bodies, against, own=(), note=""):
    items.append(dict(name=name, step=step, kind=kind, tool=tool, bodies=bodies, against=list(against),
                      own=list(own), note=note))
    # measured at once, so a later move of the bezel's parts does not change what this item saw
    c("inspect.clearance", bodies=list(bodies), against=list(against), nearest=len(against), clearance=0)


# The parts present at each step of the README's assembly order (the stand-ins named as in the timeline)
BOX2 = ["Box", "PrR", "PrL"]                                   # 2: radiators in the open box
BOX3 = BOX2 + ["Driver"]                                       # 3: driver under the floor
BOX5 = BOX3 + ["BoxLid", "HeaderCup", "LidGasket", "CupGasket"]  # 5: cup on the lid, the lid on the box
BOX6 = BOX5 + ["LidScrews", "Amp", "Buck", "Harness"]         # 6: lid screwed on, the kit on the back
DOME7 = ["Orb", "Trigger"]                                     # 7: trigger in the dome, the box outside
RADIO = ["Radio", "RadioParts", "RadioUSB", "RadioAntenna", "RadioTape"]
ALL12 = BOX6 + RADIO + ["RadioPins", "RadioPower", "Ribbon", "Orb", "Trigger", "J8Plug", "J8PlugB", "Adapter", "Bezel", "Glass", "PCB", "Head"]  # 11, 12: closed

# 2. radiators: from inside the box, four ISO 4762 M3 x 8 each into blind pilots in the side wall; the head (D5.5 x 3)
# on the flange's rear at x = 49.7. A straight driver has the other radiator in its way; the 2.5 mm key's long leg
# goes in the screw.
PR_HOLES = [(49.8931, 25.35), (4.3931, 25.35), (4.3931, -20.15), (49.8931, -20.15)]
for s, side in ((1, "R"), (-1, "L")):
    for i, (y, z) in enumerate(PR_HOLES):
        top = W((s * 46.7, y, z))
        ax = [-s, 0, 0]
        nm = "TaPr%s%d" % (side, i + 1)
        b = lkey(nm, top, ax, 60.0, 20.0, 1.45)
        b.update(sweep(nm, top, ax, 2.75, 8.0))
        item("Radiator %s screw %d (M3 x 8)" % ("right" if s > 0 else "left", i + 1), 2, "screw", "2.5 mm L key",
             b, BOX2, own=["Pr" + side])

# The deeper seat blocks a finger at the tabs once the driver is installed. Solder it on the bench.
item("Speaker pair at the loose driver's tabs (solder)", 3, "connector", "finger",
     finger("TaTabs", [0.0, -26.0, -39.0], [0, -1, 0]), ["Driver"])

# 3. driver: four M3 x 12 from below, cutting their thread in blind pilots in four bosses on the box's floor
for i, (x, y) in enumerate(((23.335, 23.335), (-23.335, 23.335), (-23.335, -23.335), (23.335, -23.335))):
    top = [x, y, -56.4]
    nm = "TaDrv%d" % (i + 1)
    b = driver(nm, top, [0, 0, -1], 3.0, 34.0)
    b.update(sweep(nm, top, [0, 0, -1], 2.8, 12.0))
    item("Driver screw %d (M3 x 12)" % (i + 1), 3, "screw", "screwdriver", b, BOX3, own=["Driver"])

# 5. the header cup: two M2 x 8 countersunk screws (DIN 965, head D3.8 flush in the lid's front) through the lid and
# its gasket into blind pilots in the cup's bosses; then the lid: seven ISO 7045 M3 x 10 pan heads (D6 x 2.4) through
# the lid and its gasket into blind pilots in bosses inside the box's rim, all driven from in front
for i, (x, z) in enumerate(((11.0, 9.5), (32.0, 27.5))):
    top = W((x, -4.3, z))
    ax = Wd((0, -1, 0))
    nm = "TaCup%d" % (i + 1)
    b = driver(nm, top, ax, 2.0, 26.0)
    b.update(sweep(nm, top, ax, 1.9, 8.0))
    item("Cup screw %d (M2 x 8 countersunk)" % (i + 1), 5, "screw", "screwdriver", b, ["BoxLid", "HeaderCup", "CupGasket"],
         own=["BoxLid"])
for i, (x, z) in enumerate(((0, 61.5), (39.5, 47.1), (-39.5, 47.1), (-39.5, -47.1), (39.5, -47.1), (15.0, -53.0),
                             (-15.0, -53.0))):
    top = W((x, -4.3 - 2.4, z))
    ax = Wd((0, -1, 0))
    nm = "TaLid%d" % (i + 1)
    b = driver(nm, top, ax, 3.0, 30.0)
    b.update(sweep(nm, top, ax, 3.0, 10.0))
    item("Lid screw %d (M3 x 10)" % (i + 1), 5, "screw", "screwdriver", b, BOX5, own=["BoxLid"])

# 6. amplifier: two M2 x 6 pan heads in its edge notches (head D4 x 1.6 on the board's top), and its terminal's two
# screws (the driver's leads), both along the box's back normal
for i, z in enumerate((2.0, 22.0)):
    top = W((0.0, 72.3431 + 1.6, z))
    ax = Wd((0, 1, 0))
    nm = "TaAmp%d" % (i + 1)
    b = driver(nm, top, ax, 2.0, 22.0)
    b.update(sweep(nm, top, ax, 2.0, 6.0))
    item("Amplifier screw %d (M2 x 6)" % (i + 1), 6, "screw", "screwdriver", b, BOX6)
for i, z in enumerate((9.5, 14.5)):
    top = W((-8.25, 82.3431, z))
    nm = "TaTerm%d" % (i + 1)
    item("Amplifier terminal screw %d" % (i + 1), 6, "screw", "screwdriver",
         driver(nm, top, Wd((0, 1, 0)), 2.0), BOX6, own=["Amp"])

# 7. trigger board: two ISO 4762 M2.5 x 5 (head D4.5 x 2.5) into the dome's posts, the box still outside. A straight
# driver is too long for the dome; the 2 mm key's short leg goes in the screw and the long one swings level.
for i, x in enumerate((-7.62, 7.62)):
    top = [x, 46.96, -60.1 + 2.5]
    nm = "TaTrig%d" % (i + 1)
    b = lkey(nm, top, [0, 0, 1], 20.0, 60.0, 1.15)
    b.update(sweep(nm, top, [0, 0, 1], 2.25, 5.0))
    item("Trigger screw %d (M2.5 x 5)" % (i + 1), 7, "screw", "2 mm L key", b, DOME7)

# 11. box to the floor posts: four M3 x 16 from below, the heads in D7.2 counterbores 9.8 mm deep
for i, (x, y) in enumerate(((38.0, 20.0), (-38.0, 20.0), (-38.0, -20.0), (38.0, -20.0))):
    top = [x, y, -56.4 - 2.4]
    nm = "TaPost%d" % (i + 1)
    b = driver(nm, top, [0, 0, -1], 3.0, 42.0)
    b.update(sweep(nm, top, [0, 0, -1], 2.8, 16.0))
    item("Box screw %d (M3 x 16)" % (i + 1), 11, "screw", "screwdriver", b, ALL12)

# 12. bezel: four M3 pan heads from the back through the dome's tubes, their heads on seats 21 mm (top two) and 16 mm
# (bottom two) behind the device origin, so the handle starts outside the ball
BEZEL = [((43.134, 37.134), 21.0, 40), ((-43.134, 37.134), 21.0, 40), ((-49.559, -40.702), 16.0, 35),
         ((49.559, -40.702), 16.0, 35)]
for i, ((x, z), seat, L) in enumerate(BEZEL):
    top = W((x, seat + 2.4, z))
    ax = Wd((0, 1, 0))
    nm = "TaBezel%d" % (i + 1)
    b = driver(nm, top, ax, 3.0, 2.0 * L + 10, reach=75.0)
    b.update(sweep(nm, top, ax, 2.8, float(L)))
    item("Bezel screw %d (M3 x %d)" % (i + 1, L), 12, "screw", "screwdriver", b, ALL12)

# Connectors
item("Speaker pair into the amplifier's terminal", 6, "connector", "finger",
     finger("TaTermWire", W((-8.25, 82.3431, 12.0)), Wd((0, 1, 0))), BOX6, own=["Amp"])
# 10. the connections between the bezel and the box are made with the box still outside the dome, its lid up beside the
# bezel lying face down (the camera's 50 mm flex spans the two top edges): every connector faces up, with only its own
# part round it. Pin strips into J8 and the ribbon into the board's camera port, on the bezel's side ...
BEZELSIDE = ["Bezel", "Glass", "PCB", "Head"]
LIDSIDE = RADIO + ["Box", "BoxLid", "HeaderCup", "PrR", "PrL", "Driver", "Amp", "Buck", "Harness", "Adapter", "LidScrews",
           "LidGasket", "CupGasket"]
BACK, FRONT = Wd((0, 1, 0)), Wd((0, -1, 0))
item("H2 contacts on J8 (pins 3 and 7)", 10, "connector", "finger",
     finger("TaRadio", W((-9, -4.4, 17.23)), BACK), BEZELSIDE + ["RadioPins"], own=["RadioPins"])
item("Pin strip A on J8 (pins 19-24)", 10, "connector", "finger",
     finger("TaJ8A", W((11.515, -0.3, 18.5)), BACK), BEZELSIDE + ["J8Plug"], own=["J8Plug"])
item("Pin strip B on J8 (pins 35-40)", 10, "connector", "finger",
     finger("TaJ8B", W((31.85, -0.3, 18.5)), BACK), BEZELSIDE + ["J8PlugB"], own=["J8PlugB"])
# the board's ports (Waveshare's model): the camera port on the bottom edge from 14.65 mm left to 6.7 mm right, the
# plug from below; the finger keeps behind the bezel's back (its axis 8 mm behind the board's back)
DOWN = Wd((0, 0, -1))
item("Ribbon into the board's camera port", 10, "connector", "finger",
     finger("TaPort", W((-4.0, -6.0, -34.0)), DOWN), BEZELSIDE, own=["PCB"])
item("The camera port's latch", 10, "connector", "latch",
     finger("TaPortL", W((-4.0, -10.5, -34.0)), DOWN, r=2.5), BEZELSIDE, own=["PCB"])
# without the kit: the 90-degree USB-C plug into the "USB" port (12.4 mm right, bottom edge) and the speaker lead's
# plug into the SPK header (left edge, 16.7 to 24.6 mm above the glass's centre, which is at device z = -6), from
# below and from the left
item("Without the kit: USB-C plug into the board", 10, "connector", "finger",
     finger("TaUsbB", W((12.4, -6.0, -46.65)), DOWN), BEZELSIDE, own=["PCB"])
item("Without the kit: speaker plug into the SPK header", 10, "connector", "finger",
     finger("TaSpk", W((-49.5, -6.0, 14.65)), Wd((-1, 0, 0))), BEZELSIDE, own=["PCB"])
# ... and the camera's flex and the ribbon into the adapter on the lid, anywhere on its face
for zc in (52.0, 44.0, 36.0):
    item("Camera flex or ribbon into the adapter (%d mm up)" % zc, 10, "connector", "finger",
         finger("TaFlex%d" % zc, W((0.0, -8.4, zc)), FRONT), LIDSIDE, own=["Adapter"])
    item("Adapter's latches (%d mm up)" % zc, 10, "connector", "latch",
         finger("TaLatch%d" % zc, W((0.0, -8.4, zc)), FRONT, r=2.5), LIDSIDE, own=["Adapter"])
# the USB-C plug goes into the trigger from outside, along its axis: the largest plug's body (12.35 x 6.5 mm) to 55 mm
# behind the socket
c("solid.box", name="TaUsbBody", corner=[-6.175, 50.4, -61.75], length=12.35, width=55.0, height=6.5,
  operation="new_body", body_name="TaUsb")
item("USB-C plug into the trigger, from outside", 12, "connector", "plug", {"TaUsb": "plug"}, ["Orb", "Box"],
     own=[], note="the hand stays outside")


def report(path):
    res = [r for r in json.load(open(path)) if isinstance(r, dict) and "nearest" in r]
    assert len(res) == len(items), (len(res), len(items))
    fails = 0
    print("| Step | Item | Tool | Smallest clearance | Result |")
    print("|---|---|---|---|---|")
    for it, r in zip(items, res):
        over = {}
        for o in r.get("overlaps", []):
            if o["volume_mm3"] > 1e-3:
                b = o["b"] if o["b"] in it["bodies"] else o["a"]
                other = o["a"] if b == o["b"] else o["b"]
                over.setdefault(b, []).append("%s %.1f mm3" % (other, o["volume_mm3"]))
        dist = {}
        for b, lst in r["nearest"].items():
            ds = [e for e in lst if e["body"] not in it["own"]]
            dist[b] = min(ds, key=lambda e: e["distance_mm"]) if ds else None
        ok = True
        notes = []
        swing = [b for b, role in it["bodies"].items() if role == "swing"]
        fixed = [b for b, role in it["bodies"].items() if role != "swing"]
        for b in fixed:
            role = it["bodies"][b]
            if b in over:
                ok = False
                notes.append("%s hits %s" % (role, ", ".join(over[b])))
            elif role == "shaft" and dist[b] and dist[b]["distance_mm"] < 0.499:
                ok = False
                notes.append("shaft %.2f mm from %s (0.5 needed)" % (dist[b]["distance_mm"], dist[b]["body"]))
        mins = [(dist[b]["distance_mm"], dist[b]["body"], it["bodies"][b]) for b in fixed if b not in over and dist[b]]
        if swing:
            free = [b not in over for b in swing]
            n = len(free)
            best, run = 0, 0
            for k in range(2 * n):
                run = run + 1 if free[k % n] else 0
                best = max(best, min(run, n))
            arc = (best - 1) * 360 // n if best else 0
            if best == n:
                arc = 360
            if arc < 60:
                ok = False
            notes.append("key swings %d deg" % arc)
            mins += [(dist[b]["distance_mm"], dist[b]["body"], "key") for b in swing if b not in over and dist[b]]
        m = min(mins) if mins else None
        txt = "%.1f mm (%s to %s)" % (m[0], m[2], m[1]) if m else "-"
        if not ok:
            fails += 1
        print("| %d | %s | %s | %s | %s |" % (it["step"], it["name"], it["tool"], txt,
                                              ("pass" if ok else "FAIL") + ("; " + "; ".join(notes) if notes else "")))
    print("\n%d items, %d fail" % (len(items), fails))
    return fails


if __name__ == "__main__":
    if sys.argv[1] == "write":
        json.dump({"commands": cmds}, open(sys.argv[2], "w"))
        print(len(items), "items,", len(cmds), "commands")
    else:
        sys.exit(1 if report(sys.argv[2]) else 0)
