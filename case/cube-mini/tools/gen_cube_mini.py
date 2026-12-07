# Writes the SolidCraft command script for the Cube Mini: a small black Cube. A square head (Waveshare 1.54" Touch LCD
# Module) leans back 15 degrees on a short round neck in front of a D52 base. The base is three printed parts: the pod
# (the foot, the grille band and the Visaton BF 32's closed box, the driver firing down), the deck (the box's lid, with
# cradles for the XIAO ESP32-S3 Sense, the MAX98357A and the neck on top) and the cap (the dome over the electronics,
# with the slot the neck drops into, the USB-C slot and the mic hole). The pod stands on a solid plinth, a stadium
# that reaches forward under the head and back past the cap: printed solid, its weight and its footprint keep the
# device standing when the screen is tapped (no loose ballast anywhere).
#
#   python3 gen_cube_mini.py <outdir/>
#
# writes <outdir>build.json: the five printed parts in place on the desk, then the bought parts as stand-ins. Head
# coordinates: x right, y back from the glass's front (y = 0), z up the screen from the glass's centre; the head is
# built there, then tilted back TILT about x and lifted by Z0. World: the pod's foot is z = 0 and the desk, under the
# plinth, z = -T_PL; y points back, the base's axis is the vertical through (0, YC).
import json
import math
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "./"

cmds = []
def c(cmd, **p): cmds.append({"command": cmd, "params": p})
def r4(v): return [round(x, 4) for x in v]
def box(name, corner, L, W, H, op, body=None, new=None):
    p = dict(name=name, corner=r4(corner), length=round(L, 4), width=round(W, 4), height=round(H, 4), operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.box", **p)
def box2(name, lo, hi, op, body=None, new=None):     # a box from its two corners
    box(name, lo, hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], op, body, new)
def cyl(name, base, r, h, axis, op, body=None, new=None):
    p = dict(name=name, base=r4(base), radius=round(r, 4), height=round(h, 4), axis=axis if isinstance(axis, str) else r4(axis), operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.cylinder", **p)
def cone(name, base, r, rt, h, axis, op, body=None, new=None):
    p = dict(name=name, base=r4(base), radius=round(r, 4), top_radius=round(rt, 4), height=round(h, 4),
             axis=axis if isinstance(axis, str) else r4(axis), operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.cone", **p)
def sphere(name, center, r, op, body=None, new=None):
    p = dict(name=name, center=r4(center), radius=round(r, 4), operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.sphere", **p)
def comb(name, target, tools, op, keep=False):
    c("solid.combine", name=name, target=target, tools=tools, operation=op, keep_tools=keep)
def move(name, bodies, **kw):
    c("solid.move", name=name, bodies=bodies, **kw)
def bar(name, p0, p1, w, t, new):
    """A flat strip w wide and t thick from p0 to p1, its width kept level (a stand-in for a flex or a wire bundle)."""
    d = [p1[i] - p0[i] for i in range(3)]
    L = math.sqrt(sum(v * v for v in d))
    h = math.hypot(d[0], d[1])
    box(name, [-w / 2, 0, -t / 2], w, L, t, "new_body", new=new)
    pitch = math.degrees(math.atan2(d[2], h))
    yaw = math.degrees(math.atan2(-d[0], d[1]))
    if abs(pitch) > 1e-6: move(name + "Pitch", [new], angle=f"{pitch:.4f} deg", axis=[1, 0, 0], origin=[0, 0, 0])
    if abs(yaw) > 1e-6: move(name + "Yaw", [new], angle=f"{yaw:.4f} deg", axis=[0, 0, 1], origin=[0, 0, 0])
    move(name + "Place", [new], translate=r4(p0))
    return L

# ------------------------------------------------------------------------------------------------------------- numbers
TILT = 15.0
S, C = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
# head
G = 20.1                     # half the glass (Waveshare: 40.20 square)
P = G + 0.2                  # glass pocket, 0.2 mm play
WS = 1.8                     # side, top and bottom walls
O = P + WS                   # outside, left and right: 44.2 wide
LIP = 1.6                    # the front skin in front of the glass (the glass's front is y = 0)
OPEN = G - 1.2               # opening: the lip covers 1.2 mm of the glass all round (the picture starts 6.0 mm in)
ZB_IN = -24.5                # floor inside: 6.65 mm under the module's PCB for its GH1.25 plug and the wires' bend
ZB = ZB_IN - WS
ZC = 26.35                   # camera lens axis: OV5640 (8.5 x 8.5 x 5.4) in the band above the glass
CAMH = 4.45                  # half the camera pocket (8.5 module + 0.2 play each side)
ZT_IN = 32.0                 # ceiling inside
ZT = ZT_IN + WS
RC = 3.0                     # corners seen from the front
SO = 9.5                     # glass front to the ends of the module's M2 standoffs (6.0 + 3.5): the plate's inner face
BACK = 13.8                  # back face of the shell and of the back plate (a solid 4.3 mm plate, 9.5 to 13.8)
SNAP_Y = (SO + BACK) / 2     # the snap ridges and grooves, in the plate's middle so both lips stay 1.6 mm or more
STAND = [(13.0, 12.9), (-13.0, 12.9), (-13.0, -15.6), (13.0, -15.6)]   # 26 x 28.5, the top pair 7.2 below the glass top
PCB_T, PCB_B = 15.15, -17.85 # the module's 33 mm PCB, centred on the standoffs
FLEX_Z = 15.4                # the camera flex crosses above the PCB's top edge into the neck
NR, NRI = 8.5, 6.9           # neck outside / inside radius
NZ = 10.0                    # the neck's axis, above the glass's centre (higher, the tube meets the cap's roof)
GAP = 6.0                    # head's back to the cap, along the neck
# base
R, RI = 26.0, 24.0           # base outside / inside radius
Z_LOW = 16.0                 # the head's lowest edge above the pod's foot (22 above the desk, on the plinth)
FLOOR = 2.0                  # pod floor (top of)
Z_SEAT = 10.0                # underside of the driver's seat; the sound chamber is FLOOR..Z_SEAT
SEAT_T = 2.0
Z_POD = 29.5                 # top of the pod's wall
Z_DECK = 30.0                # deck underside (0.5 mm of squeezed foam on the pod's rim)
Z_RIM = 31.6                 # the cap's rim; the deck's lower 1.6 mm shows as a shadow line, 0.4 mm in
ZD = 34.0                    # deck top
ZS = 38.0                    # centre of the cap's half sphere; a cylinder below it
R_STEP = 23.75               # the deck's step inside the cap's skirt
Z0 = Z_LOW + BACK * S - ZB * C   # lift: the head's back bottom edge at Z_LOW

def world(yd, zd):
    return (yd * C + zd * S, -yd * S + zd * C + Z0)
def axis_at(u):              # world (y, z) of the neck's axis, u behind the head's back
    return world(BACK + u, NZ)

E = axis_at(GAP)             # where the axis meets the cap's outside
YC = E[0] + math.sqrt(R * R - max(E[1] - ZS, 0) ** 2)
V_FREE = -7.2                # the electronics start here (y - YC); the neck's tongue ends here
U_TONGUE = GAP + ((YC + V_FREE) - E[0]) / C      # the tongue's end, behind the head's back
U_END = U_TONGUE - 7.0       # the tube's end
U_PILOT = U_END + 3.5        # the neck screw
# the XIAO: lying flat on the deck, USB-C to the right (x), board centred at v = XV
XV = 2.5
XZ = ZD + 3.1                # underside of the XIAO's PCB (on 3.1 mm rails)
USB_X = 22.25                # the USB-C's face
USB_Z = XZ + 0.25 + 2.11     # its centre: 38.46
# the plinth under the pod: a stadium R_PL round, from PL_Y0 (under the head) to PL_Y1 (behind the cap), T_PL thick
T_PL, R_PL, PL_Y0, PL_Y1 = 6.0, 29.0, -4.0, 82.0
# the amp
AX0, AX1, AV0, AV1, AZ = -19.7, -1.9, -6.1, 13.3, ZD + 1.5
# deck screws at 45 and 225 degrees, the speaker's at 0, 90, 180, 270 (its square flange turned 45 degrees)
DS = [(21.5 * math.cos(math.radians(a)), 21.5 * math.sin(math.radians(a))) for a in (45, 225)]
SPK = [(17.32, 0), (0, 17.32), (-17.32, 0), (0, -17.32)]

# --------------------------------------------------------------------------------------------------------------- head
def build_head():
    # Shell: the frame, the glass seat, the camera band; open at the back
    box("Outer", [-O, -LIP, ZB], 2 * O, BACK + LIP, ZT - ZB, "new_body", new="Shell")
    k = RC * (1 - 1 / math.sqrt(2))
    c("solid.fillet", name="CornerRound", body="Shell", radius=RC,
      edges=[[O, 6, ZT], [-O, 6, ZT], [O, 6, ZB], [-O, 6, ZB]])
    def loop(y):
        zm = (ZT + ZB) / 2
        return [[0, y, ZT], [0, y, ZB], [O, y, zm], [-O, y, zm], [O - k, y, ZT - k], [-O + k, y, ZT - k],
                [O - k, y, ZB + k], [-O + k, y, ZB + k]]
    c("solid.fillet", name="FrontRound", body="Shell", radius=1.0, edges=loop(-LIP))
    c("solid.fillet", name="BackRound", body="Shell", radius=0.6, edges=loop(BACK))
    box("CavityBox", [-P, 0, ZB_IN], 2 * P, BACK + 1, ZT_IN - ZB_IN, "new_body", new="Cav")
    c("solid.fillet", name="CavCorners", body="Cav", radius=RC - WS,
      edges=[[P, 6, ZT_IN], [-P, 6, ZT_IN], [P, 6, ZB_IN], [-P, 6, ZB_IN]])
    comb("Hollow", "Shell", ["Cav"], "cut")
    box("Window", [-OPEN, -LIP - 1, -OPEN], 2 * OPEN, LIP + 1.5, 2 * OPEN, "cut", "Shell")
    c("solid.fillet", name="WindowCorners", body="Shell", radius=3.0, edges=[[OPEN, -0.8, OPEN], [-OPEN, -0.8, OPEN],
      [OPEN, -0.8, -OPEN], [-OPEN, -0.8, -OPEN]])
    # camera: Seeed's OV5640 long-cable module, 8.5 x 8.5, 5.4 deep with its lens, the lens's front in the glass plane,
    # behind a conical hole; it goes in from behind and two crush ribs hold it; its flex leaves its lower edge at the back
    box("CamBlock", [-7.2, 0, P], 14.4, 5.6, ZT_IN - P + 0.3, "join", "Shell")
    box("FlexRelief", [-4.6, 4.8, P - 0.1], 9.2, 1.0, ZC - CAMH - P + 0.2, "cut", "Shell")
    box("CamPocket", [-CAMH, 0.9, ZC - CAMH], 2 * CAMH, 5.0, 2 * CAMH, "cut", "Shell")
    cyl("BarrelPocket", [0, 0.0, ZC], 3.7, 1.0, [0, 1, 0], "cut", "Shell")
    cone("LensHole", [0, 0.01, ZC], 1.5, 1.5 + 1.62 * math.tan(math.radians(40)), 1.62, [0, -1, 0], "cut", "Shell")
    box("CamRibL", [-CAMH, 2.2, ZC - 0.5], 0.35, 3.0, 1.0, "join", "Shell")
    box("CamRibR", [CAMH - 0.35, 2.2, ZC - 0.5], 0.35, 3.0, 1.0, "join", "Shell")
    # round ridges inside the ceiling and the floor snap into grooves in the back plate's top and bottom edges (the
    # side walls stay smooth: the glass slides past them)
    cyl("SnapRidgeTop", [-16.0, SNAP_Y, ZT_IN + 0.1], 0.5, 32.0, "X", "join", "Shell")
    for s, n in ((1, "R"), (-1, "L")):
        cyl(f"SnapRidgeLow{n}", [s * 18.0 if s < 0 else 11.0, SNAP_Y, ZB_IN - 0.1], 0.5, 7.0, "X", "join", "Shell")

    # Back plate: a solid 4.3 mm plate in the shell's open back, its inner face on the module's standoffs; four
    # countersunk M2 x 6 into them; the neck (a D17 tube with a tongue at its end) stands on its outer face
    box("PlateBody", [-P + 0.2, SO, ZB_IN + 0.2], 2 * P - 0.4, BACK - SO, ZT_IN - ZB_IN - 0.4, "new_body", new="Back")
    c("solid.fillet", name="PlateCorners", body="Back", radius=1.0,
      edges=[[P - 0.2, 11, ZT_IN - 0.2], [-P + 0.2, 11, ZT_IN - 0.2], [P - 0.2, 11, ZB_IN + 0.2], [-P + 0.2, 11, ZB_IN + 0.2]])
    cyl("SnapGrooveTop", [-P, SNAP_Y, ZT_IN + 0.1], 0.55, 2 * P, "X", "cut", "Back")
    for s, n in ((1, "R"), (-1, "L")):
        cyl(f"SnapGrooveLow{n}", [-18.5 if s < 0 else 10.5, SNAP_Y, ZB_IN - 0.1], 0.55, 8.0, "X", "cut", "Back")
    c("solid.chamfer", name="PlateLead", body="Back", distance=0.4, tangent_chain=False,
      edges=[[0, SO, ZT_IN - 0.2], [14.5, SO, ZB_IN + 0.2], [-14.5, SO, ZB_IN + 0.2]])
    for i, (x, z) in enumerate(STAND):
        cyl(f"ScrewHole{i+1}", [x, SO - 0.1, z], 1.1, BACK - SO + 0.2, [0, 1, 0], "cut", "Back")
        cyl(f"ScrewSpot{i+1}", [x, BACK - 1.0, z], 2.1, 1.1, [0, 1, 0], "cut", "Back")
        cone(f"ScrewSink{i+1}", [x, BACK - 1.0, z], 2.1, 1.1, 1.0, [0, -1, 0], "cut", "Back")
    # a 1.5 mm recess in the inner face for the module's GH1.25 plug and the wires going up to the neck
    box("WireRecess", [-9.5, SO - 0.1, ZB_IN + 0.1], 19.0, 1.6, NZ - ZB_IN, "cut", "Back")
    cyl("NeckTube", [0, BACK - 0.01, NZ], NR, U_END + 0.01, [0, 1, 0], "join", "Back")
    cyl("NeckBore", [0, SO - 0.1, NZ], NRI, BACK - SO + U_END + 0.2, [0, 1, 0], "cut", "Back")
    box("NeckTongue", [-4.0, BACK + U_END, NZ - NR], 8.0, 7.0, 3.0, "join", "Back")
    cyl("TongueHole", [0, BACK + U_PILOT, NZ - NR - 0.1], 1.1, 3.2, "Z", "cut", "Back")

    # Neck cradle on the deck (joined to the deck once trimmed): a trough under the tube, a pad under the tongue
    box2("CradleBlock", [-10.3, BACK + GAP - 4, NZ - 30], [10.3, BACK + U_END, NZ], "new_body", new="Cradle")
    box2("CradlePad", [-5.0, BACK + U_END, NZ - 30], [5.0, BACK + U_TONGUE + 0.5, NZ - NR], "join", "Cradle")
    cyl("Trough", [0, BACK + GAP - 5, NZ], NR + 0.1, U_END - GAP + 5.01, [0, 1, 0], "cut", "Cradle")
    # the trough's sides end where they are 1.6 mm thick: 4.95 mm under the axis in the cap's slot (which trims them to
    # x = 8.65), and 1.6 mm thick above that inside the cap
    box2("TroughTop", [-NR - 0.2, BACK + GAP - 6, NZ - 4.95], [NR + 0.2, BACK + U_END + 1, NZ + 12], "cut", "Cradle")
    cyl("NeckPilotTool", [0, BACK + U_PILOT, NZ - NR + 0.01], 0.8, 6.0, [0, 0, -1], "new_body", new="NeckPilot")
    # the cap's slot over the neck: an arch round it, 0.25 mm clear
    cyl("SlotArchTool", [0, BACK + GAP - 4, NZ], NR + 0.25, 10.0, [0, 1, 0], "new_body", new="SlotArch")


def head_standins():
    # the module: glass and LCD (y 0 to 4.4, assumed), its 33 mm PCB to 6.0, the back's parts (1 mm, assumed), the
    # GH1.25 socket at the PCB's lower edge opening down, the LCD's flex round the bottom, the standoffs
    box2("ModuleGlass", [-G, 0, -G], [G, 4.4, G], "new_body", new="Module")
    box2("ModulePcb", [-16.5, 4.39, PCB_B], [16.5, 6.0, PCB_T], "join", "Module")
    box2("ModuleParts", [-12.0, 5.99, -14.0], [12.0, 7.0, 12.0], "join", "Module")
    box2("ModuleFpc", [-7.0, 1.5, -G - 0.8], [7.0, 5.5, -G + 0.01], "join", "Module")
    box2("GhSocket", [-8.75, 5.99, PCB_B], [8.75, 9.25, PCB_B + 4.25], "join", "Module")
    for i, (x, z) in enumerate(STAND):
        cyl(f"Standoff{i+1}", [x, 5.99, z], 2.0, SO - 5.99, [0, 1, 0], "join", "Module")
        cyl(f"StandoffThread{i+1}", [x, 6.5, z], 0.8, SO - 6.4, [0, 1, 0], "cut", "Module")
    box2("GhPlug", [-8.0, 6.3, PCB_B - 3.65], [8.0, 9.0, PCB_B], "new_body", new="Plug")
    # the 11 display wires: down out of the plug, a 180 degree bend under it, up the recess and into the neck
    box2("WiresBend", [-6.0, 6.6, ZB_IN + 0.15], [6.0, 10.9, PCB_B - 3.66], "new_body", new="Wires")
    box2("WiresUp", [-6.0, 9.55, ZB_IN + 0.15], [6.0, 10.9, NZ - 2.5], "join", "Wires")
    box2("WiresNeck", [-4.5, 9.55, NZ - 4.0], [4.5, BACK + U_END + 2.5, NZ - 2.5], "join", "Wires")
    # the camera: lens barrel D7 x 0.9 in front of the 8.5 mm square holder, 5.4 deep in all
    cyl("CamLens", [0, 0.0, ZC], 3.5, 0.91, [0, 1, 0], "new_body", new="Camera")
    box2("CamHolder", [-4.25, 0.9, ZC - 4.25], [4.25, 5.4, ZC + 4.25], "join", "Camera")
    # its flex (6 wide, 0.2 thick): down the relief behind the glass's top edge, back above the PCB into the neck
    box2("FlexDown", [-3.0, 5.0, FLEX_Z], [3.0, 5.2, ZC - 4.26], "new_body", new="Flex")
    box2("FlexBack", [-3.0, 5.0, FLEX_Z], [3.0, BACK + U_END + 0.5, FLEX_Z + 0.2], "join", "Flex")
    # 4 countersunk M2 x 6 from behind into the standoffs; the neck's M2 x 8 pan head
    for i, (x, z) in enumerate(STAND):
        cone(f"PlateScrewHead{i+1}", [x, BACK - 1.0, z], 1.9, 1.0, 0.9, [0, -1, 0], "new_body", new=f"PlateScrew{i+1}")
        cyl(f"PlateScrewShank{i+1}", [x, BACK - 1.0, z], 0.8, 6.0, [0, -1, 0], "join", f"PlateScrew{i+1}")
    cyl("NeckScrewHead", [0, BACK + U_PILOT, NZ - NR + 3.0], 1.9, 1.3, "Z", "new_body", new="NeckScrew")
    cyl("NeckScrewShank", [0, BACK + U_PILOT, NZ - NR + 3.0], 0.8, 8.0, [0, 0, -1], "join", "NeckScrew")


HEAD_PARTS = ["Shell", "Back", "Cradle", "NeckPilot", "SlotArch"]
HEAD_STANDINS = ["Module", "Plug", "Wires", "Camera", "Flex", "NeckScrew"] + [f"PlateScrew{i+1}" for i in range(4)]

# --------------------------------------------------------------------------------------------------------------- base
def build_pod():
    cyl("PodWall", [0, YC, 1.0], R, Z_POD - 1.0, "Z", "new_body", new="Pod")
    cyl("Foot", [0, YC, 0], R - 0.6, 1.01, "Z", "join", "Pod")
    build_plinth()
    cyl("Chamber", [0, YC, FLOOR], RI, Z_SEAT - FLOOR, "Z", "cut", "Pod")
    cyl("Box", [0, YC, Z_SEAT + SEAT_T], RI, Z_POD - Z_SEAT - SEAT_T + 0.1, "Z", "cut", "Pod")
    cyl("SeatHole", [0, YC, Z_SEAT - 0.1], 15.0, SEAT_T + 0.2, "Z", "cut", "Pod")
    # eight ribs under the seat; the four on the axes carry the driver's pilots
    box2("Rib", [15.4, YC - 0.6, FLOOR - 0.05], [RI + 0.05, YC + 0.6, Z_SEAT + 0.05], "join", "Pod")
    c("solid.pattern.circular", name="Ribs", features=["Rib"], axis={"origin": [0, round(YC, 4), 0], "dir": [0, 0, 1]}, count=8)
    for i, (x, y) in enumerate(SPK):
        cyl(f"SpkBoss{i+1}", [x, YC + y, FLOOR - 0.05], 2.4, Z_SEAT - FLOOR + 0.1, "Z", "join", "Pod")
    cone("Deflector", [0, YC, FLOOR - 0.01], 9.0, 0.5, 6.01, "Z", "join", "Pod")
    for i, (x, y) in enumerate(SPK):
        cyl(f"SpkPilot{i+1}", [x, YC + y, Z_SEAT + SEAT_T + 0.01], 0.8, 6.0, [0, 0, -1], "cut", "Pod")
    for i, (x, y) in enumerate(DS):
        cyl(f"DeckBoss{i+1}", [x, YC + y, Z_SEAT + SEAT_T - 0.01], 2.5, Z_POD - Z_SEAT - SEAT_T + 0.01, "Z", "join", "Pod")
        cyl(f"DeckPilot{i+1}", [x, YC + y, Z_POD + 0.01], 0.8, 8.0, [0, 0, -1], "cut", "Pod")
    # 136 holes D1.8 in three rows round the chamber, clear of the ribs: 17 in one 45 degree sector, turned eight times
    seeds = []
    for k, (z, angs) in enumerate(((3.6, [3.75 + 7.5 * j for j in range(6)]), (5.9, [7.5 * j for j in range(1, 6)]),
                                   (8.2, [3.75 + 7.5 * j for j in range(6)]))):
        for j, a in enumerate(angs):
            nm = f"Hole{k+1}_{j+1}"
            ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
            cyl(nm, [26.6 * ca, YC + 26.6 * sa, z], 0.9, 3.2, [round(-ca, 6), round(-sa, 6), 0], "cut", "Pod")
            seeds.append(nm)
    c("solid.pattern.circular", name="Holes", features=seeds, axis={"origin": [0, round(YC, 4), 0], "dir": [0, 0, 1]}, count=8)


def build_plinth():
    """A solid stadium under the pod, part of it: its front half-round under the head, its back half-round behind the
    cap. The pod's foot ring (0.6 mm in) stays as a shadow line on it. R1.5 round its top edge, R0.6 round the bed."""
    y0, y1 = PL_Y0 + R_PL, PL_Y1 - R_PL
    box2("PlinthMid", [-R_PL, y0, -T_PL], [R_PL, y1, 0], "new_body", new="Plinth")
    cyl("PlinthFront", [0, y0, -T_PL], R_PL, T_PL, "Z", "join", "Plinth")
    cyl("PlinthBack", [0, y1, -T_PL], R_PL, T_PL, "Z", "join", "Plinth")
    c("solid.fillet", name="PlinthTopRound", body="Plinth", radius=1.5, edges=[[R_PL, (y0 + y1) / 2, 0]])
    c("solid.fillet", name="PlinthBedRound", body="Plinth", radius=0.6, edges=[[R_PL, (y0 + y1) / 2, -T_PL]])
    comb("PlinthJoin", "Pod", ["Plinth"], "join")


def build_deck():
    cyl("DeckDisc", [0, YC, Z_DECK], R - 0.4, Z_RIM - Z_DECK, "Z", "new_body", new="Deck")
    cyl("DeckStep", [0, YC, Z_RIM - 0.01], R_STEP, ZD - Z_RIM + 0.01, "Z", "join", "Deck")
    # in the cap's slot the deck comes out flush with the cap
    box2("DeckFillBox", [-8.65, YC - R - 1, Z_RIM], [8.65, YC - 20, ZD], "new_body", new="DeckFill")
    cyl("DeckFillRound", [0, YC, Z_RIM - 0.1], R - 0.05, 3.0, "Z", "new_body", new="DeckFillCyl")
    comb("DeckFillTrim", "DeckFill", ["DeckFillCyl"], "intersect")
    comb("DeckFillJoin", "Deck", ["DeckFill"], "join")
    # six crush ribs round the step grip the cap's skirt (0.2 mm), with a lead-in at the top
    box2("DeckRib", [R_STEP - 0.1, YC - 0.3, Z_RIM + 0.2], [RI + 0.2, YC + 0.3, ZD], "join", "Deck")
    c("solid.chamfer", name="DeckRibLead", body="Deck", distance=0.35, tangent_chain=False, edges=[[RI + 0.2, YC, ZD]])
    c("solid.pattern.circular", name="DeckRibs", features=["DeckRib", "DeckRibLead"],
      axis={"origin": [0, round(YC, 4), 0], "dir": [0, 0, 1]}, count=6)
    # two countersunk M2 x 10 into the pod's bosses; two D1.2 holes for the speaker wires
    for i, (x, y) in enumerate(DS):
        cyl(f"DeckHole{i+1}", [x, YC + y, Z_DECK - 0.1], 1.1, ZD - Z_DECK + 0.2, "Z", "cut", "Deck")
        cone(f"DeckSink{i+1}", [x, YC + y, ZD + 0.01], 2.1, 1.1, 1.01, [0, 0, -1], "cut", "Deck")
    for i, x in enumerate((-14.0, -16.5)):
        cyl(f"SpeakerWireHole{i+1}", [x, YC - 10.0, Z_DECK - 0.1], 0.6, ZD - Z_DECK + 0.2, "Z", "cut", "Deck")
    # the XIAO: two rails under its long edges (its PCB 3.1 mm above the deck), an end stop, a post beside the USB-C
    # (clear of a 12.35 mm plug; on the other side the cap leaves no room for a 1.6 mm post), a fence behind with two crush ribs that push it against a short fence in front
    v0, v1 = XV - 8.9, XV + 8.9
    box2("XiaoRailF", [1.0, YC + v0 + 0.2, ZD - 0.01], [20.0, YC + v0 + 1.8, XZ], "join", "Deck")
    box2("XiaoRailB", [1.0, YC + v1 - 1.8, ZD - 0.01], [20.0, YC + v1 - 0.2, XZ], "join", "Deck")
    box2("XiaoEnd", [-1.85, YC + v0 + 1.0, ZD - 0.01], [-0.25, YC + v1 - 1.0, XZ + 2.1], "join", "Deck")
    box2("XiaoPostF", [20.9, YC + v0, ZD - 0.01], [22.5, YC + XV - 6.4, XZ + 1.2], "join", "Deck")
    box2("XiaoFenceF", [12.0, YC + v0 - 1.7, ZD - 0.01], [20.0, YC + v0 - 0.1, XZ + 1.5], "join", "Deck")
    box2("XiaoFenceB", [1.0, YC + v1 + 0.1, ZD - 0.01], [19.0, YC + v1 + 1.7, XZ + 1.5], "join", "Deck")
    for i, x in enumerate((6.0, 16.0)):
        box2(f"XiaoRib{i+1}", [x - 0.3, YC + v1 - 0.25, XZ - 0.5], [x + 0.3, YC + v1 + 0.11, XZ + 1.5], "join", "Deck")
    # the amp: two rails, a fence behind with two crush ribs, a post at the front left and one at the left with a rib;
    # the XIAO's end stop is its right fence
    box2("AmpRailL", [AX0 + 0.3, YC + AV0 + 1.0, ZD - 0.01], [AX0 + 1.9, YC + AV1 - 1.0, AZ], "join", "Deck")
    box2("AmpRailR", [AX1 - 1.9, YC + AV0 + 1.0, ZD - 0.01], [AX1 - 0.3, YC + AV1 - 1.0, AZ], "join", "Deck")
    box2("AmpFenceB", [-15.0, YC + AV1 + 0.1, ZD - 0.01], [-4.0, YC + AV1 + 1.7, AZ + 2.4], "join", "Deck")
    for i, x in enumerate((-12.0, -7.0)):
        box2(f"AmpRib{i+1}", [x - 0.3, YC + AV1 - 0.25, AZ], [x + 0.3, YC + AV1 + 0.11, AZ + 2.4], "join", "Deck")
    box2("AmpPostF", [AX0, YC + AV0 - 1.7, ZD - 0.01], [-14.0, YC + AV0 - 0.1, AZ + 2.4], "join", "Deck")
    box2("AmpPostL", [AX0 - 1.7, YC - 5.0, ZD - 0.01], [AX0 - 0.1, YC + 0.0, AZ + 2.4], "join", "Deck")
    box2("AmpRibL", [AX0 - 0.11, YC - 2.8, AZ], [AX0 + 0.25, YC - 2.2, AZ + 2.4], "join", "Deck")
    # the neck's cradle, made with the head and moved with it: trimmed to the deck's step (0.25 mm inside the cap), and flush with the
    # cap's outside where the cap's slot is
    cyl("AllowInCyl", [0, YC, ZD - 0.1], R_STEP, ZS - ZD + 0.1, "Z", "new_body", new="AllowIn")
    sphere("AllowInDome", [0, YC, ZS], R_STEP, "join", "AllowIn")
    box2("AllowInFloor", [-30, YC - 30, 0], [30, YC + 30, ZD - 0.1], "cut", "AllowIn")
    box2("AllowOutBox", [-8.65, YC - R - 1, ZD - 0.1], [8.65, YC - 15, 70], "new_body", new="AllowOut")
    cyl("AllowOutCyl", [0, YC, ZD - 0.2], R - 0.05, ZS - ZD + 0.2, "Z", "new_body", new="OutShape")
    sphere("AllowOutDome", [0, YC, ZS], R - 0.05, "join", "OutShape")
    comb("AllowOutTrim", "AllowOut", ["OutShape"], "intersect")
    comb("AllowJoin", "AllowIn", ["AllowOut"], "join")
    comb("CradleTrim", "Cradle", ["AllowIn"], "intersect")
    comb("CradleJoin", "Deck", ["Cradle"], "join")
    comb("NeckPilotCut", "Deck", ["NeckPilot"], "cut")


def build_cap():
    cyl("CapSkirt", [0, YC, Z_RIM], R, ZS - Z_RIM, "Z", "new_body", new="Cap")
    sphere("CapDome", [0, YC, ZS], R, "join", "Cap")
    box2("CapUnder", [-30, YC - 30, 0], [30, YC + 30, Z_RIM], "cut", "Cap")
    # inside: R24 up to 45 degrees, then a 45 degree cone to a flat D25.9 ceiling 21 mm above the centre, so it prints
    # upright without supports
    sphere("CavDome", [0, YC, ZS], RI, "new_body", new="CapCav")
    cone("CavCone", [0, YC, ZS], RI * math.sqrt(2), 0.01, RI * math.sqrt(2) - 0.01, "Z", "new_body", new="CavRoof")
    comb("CavRoofTrim", "CapCav", ["CavRoof"], "intersect")
    box2("CavCeiling", [-30, YC - 30, ZS + 21.0], [30, YC + 30, ZS + 30], "cut", "CapCav")
    cyl("CavSkirt", [0, YC, Z_RIM - 0.1], RI, ZS - Z_RIM + 0.11, "Z", "join", "CapCav")
    comb("CapHollow", "Cap", ["CapCav"], "cut")
    # the neck's slot: from the rim up, the arch round the neck on top
    ya, za = axis_at(GAP + 3.5)
    box2("SlotBox", [-NR - 0.25, YC - R - 2, Z_RIM - 0.5], [NR + 0.25, YC - 17, za], "new_body", new="Slot")
    comb("NeckSlot", "Cap", ["SlotArch", "Slot"], "cut")
    # USB-C: a 14 x 8 mouth with R2.5 corners (as on the Cube) for plugs up to the USB-C maximum of 12.35 x 6.5
    box2("UsbMouthBody", [21.0, YC + XV - 7.0, USB_Z - 4.0], [28.0, YC + XV + 7.0, USB_Z + 4.0], "new_body", new="UsbMouth")
    c("solid.fillet", name="UsbMouthRound", body="UsbMouth", radius=2.5,
      edges=[[24.5, YC + XV + 7.0, USB_Z + 4.0], [24.5, YC + XV - 7.0, USB_Z + 4.0], [24.5, YC + XV + 7.0, USB_Z - 4.0],
             [24.5, YC + XV - 7.0, USB_Z - 4.0]])
    comb("UsbMouthCut", "Cap", ["UsbMouth"], "cut")
    build_back_fill()
    # the microphone: a D1.5 hole in the top above the Sense board
    cyl("MicHole", [8.0, YC + XV, ZS + 15.0], 0.75, 15.0, "Z", "cut", "Cap")


# The dome's back: the cap's inside above a 45 degree slope that rises toward the front (it prints without supports and
# clears the boards, the flex and the neck, also while the cap goes on), with a short flat bottom above the deck's step
# at the back, is printed solid. It was a pocket for steel balls; solid plastic keeps the weight with nothing loose.
P0 = 56.4                    # z + (y - YC) on the slope: 45 mm up over the XIAO's back edge
ZPF = 34.6                   # the flat bottom near the back, 0.6 mm over the deck's step and its ribs


def cavity(nm, grow):
    """The cap's inside (as CapCav) grown by grow, as the new body nm."""
    sphere(nm + "Dome", [0, YC, ZS], RI + grow, "new_body", new=nm)
    cone(nm + "Cone", [0, YC, ZS], (RI + grow) * math.sqrt(2), 0.01, (RI + grow) * math.sqrt(2) - 0.01, "Z", "new_body",
         new=nm + "Roof")
    comb(nm + "RoofTrim", nm, [nm + "Roof"], "intersect")
    box2(nm + "Ceiling", [-30, YC - 30, ZS + 21.0 + grow], [30, YC + 30, ZS + 40], "cut", nm)
    cyl(nm + "Skirt", [0, YC, Z_RIM - 0.1], RI + grow, ZS - Z_RIM + 0.11, "Z", "join", nm)


def above_slope(nm, body, p0, z0):
    """Keep the part of body above the slope z + (y - YC) = p0 and above z = z0."""
    box2(nm + "Under", [-40, YC - 100, p0 - 200], [40, YC + 100, p0], "new_body", new=nm + "Under")
    move(nm + "UnderTurn", [nm + "Under"], angle="-45 deg", axis=[1, 0, 0], origin=[0, round(YC, 4), round(p0, 4)])
    box2(nm + "Low", [-40, YC - 40, -10], [40, YC + 40, z0], "join", nm + "Under")
    comb(nm + "Cut", body, [nm + "Under"], "cut")


def build_back_fill():
    cavity("PocketFill", 0.3)                      # 0.3 mm into the cap's wall, so the join leaves no seam
    above_slope("PocketFill", "PocketFill", P0, ZPF)
    comb("PocketFillJoin", "Cap", ["PocketFill"], "join")


def base_standins():
    # Visaton BF 32 face down on a 1 mm EVA gasket (0.5 squeezed) on the seat; flange 32 x 32 x 1.7, 15 mm to the
    # lugs (the body D26 and the lugs' places assumed); turned 45 degrees so its corners clear the deck's bosses
    zf = Z_SEAT + SEAT_T + 0.5
    box2("DriverFlange", [-16, YC - 16, zf], [16, YC + 16, zf + 1.7], "new_body", new="Driver")
    cyl("DriverBody", [0, YC, zf + 1.69], 13.0, 9.31, "Z", "join", "Driver")
    for s, n in ((1, "A"), (-1, "B")):
        box2(f"DriverLug{n}", [-1.25, YC + s * 9.5 - 0.5, zf + 10.99], [1.25, YC + s * 9.5 + 0.5, zf + 15.0], "join", "Driver")
    cyl("DriverSurround", [0, YC, Z_SEAT + SEAT_T - 0.3], 13.5, 0.81, "Z", "join", "Driver")
    box2("GasketBody", [-16, YC - 16, Z_SEAT + SEAT_T], [16, YC + 16, zf], "new_body", new="Gasket")
    cyl("GasketOpening", [0, YC, Z_SEAT + SEAT_T - 0.1], 14.5, 0.7, "Z", "cut", "Gasket")
    for i, (x, y) in enumerate([(12.25, 12.25), (-12.25, 12.25), (-12.25, -12.25), (12.25, -12.25)]):
        cyl(f"FlangeHole{i+1}", [x, YC + y, zf - 0.1], 1.1, 1.9, "Z", "cut", "Driver")
        cyl(f"GasketHole{i+1}", [x, YC + y, Z_SEAT + SEAT_T - 0.1], 1.1, 0.7, "Z", "cut", "Gasket")
    move("DriverTurn", ["Driver", "Gasket"], angle="45 deg", axis=[0, 0, 1], origin=[0, round(YC, 4), 0])
    for i, (x, y) in enumerate(SPK):
        cyl(f"SpkScrewHead{i+1}", [x, YC + y, zf + 1.7], 1.9, 1.3, "Z", "new_body", new=f"SpkScrew{i+1}")
        cyl(f"SpkScrewShank{i+1}", [x, YC + y, zf + 1.7], 0.8, 6.0, [0, 0, -1], "join", f"SpkScrew{i+1}")
    cyl("FoamRing", [0, YC, Z_POD], R - 0.4, Z_DECK - Z_POD, "Z", "new_body", new="Foam")
    cyl("FoamOpening", [0, YC, Z_POD - 0.1], RI + 0.2, 0.7, "Z", "cut", "Foam")
    for i, (x, y) in enumerate(DS):
        cyl(f"DeckHoleFoam{i+1}", [x, YC + y, Z_POD - 0.1], 1.1, 0.7, "Z", "cut", "Foam")
        cone(f"DeckScrewHead{i+1}", [x, YC + y, ZD], 1.9, 1.0, 0.9, [0, 0, -1], "new_body", new=f"DeckScrew{i+1}")
        cyl(f"DeckScrewShank{i+1}", [x, YC + y, ZD], 0.8, 10.0, [0, 0, -1], "join", f"DeckScrew{i+1}")
    # XIAO ESP32-S3 Sense from Seeed's STEP: PCB 21 x 17.8 x 1.25, the USB-C 1.53 mm past its end, the Sense board
    # on top with the 24-pin camera socket at the far end (its slot facing the USB end); components under the Sense
    # board and the two buttons as boxes
    v0 = XV - 8.9
    box2("XiaoPcb", [-0.23, YC + v0, XZ], [20.77, YC + v0 + 17.8, XZ + 1.25], "new_body", new="Xiao")
    box2("XiaoUsb", [14.95, YC + XV - 4.47, XZ + 0.26], [USB_X, YC + XV + 4.47, XZ + 4.46], "join", "Xiao")
    box2("XiaoParts", [0.5, YC + v0 + 0.9, XZ + 1.24], [14.0, YC + v0 + 16.9, XZ + 4.19], "join", "Xiao")
    box2("XiaoSense", [-0.53, YC + v0, XZ + 4.18], [14.14, YC + v0 + 17.8, XZ + 5.43], "join", "Xiao")
    box2("XiaoCamSocket", [-0.4, YC + XV - 8.1, XZ + 5.42], [4.94, YC + XV + 8.1, XZ + 7.43], "join", "Xiao")
    for s, n in ((1, "B"), (-1, "R")):
        vb = XV + s * 7.0
        box2(f"XiaoButton{n}", [17.5, YC + vb - 1.0, XZ + 1.24], [20.3, YC + vb + 1.0, XZ + 2.1], "join", "Xiao")
    # USB-C plug overmold, the largest the standard allows (12.35 x 6.5), in the socket
    box2("UsbPlugBody", [USB_X + 0.02, YC + XV - 6.175, USB_Z - 3.25], [USB_X + 20, YC + XV + 6.175, USB_Z + 3.25], "new_body", new="UsbPlug")
    # MAX98357A breakout (Adafruit 3006): 17.8 x 19.4 x 1.6 board, parts up to 1.5 mm on top, no terminal block
    box2("AmpPcb", [AX0, YC + AV0, AZ], [AX1, YC + AV1, AZ + 1.6], "new_body", new="Amp")
    box2("AmpParts", [AX0 + 1.5, YC + AV0 + 2.0, AZ + 1.59], [AX1 - 1.5, YC + AV1 - 2.0, AZ + 3.1], "join", "Amp")


def world_flex():
    """The camera flex and the display wires from the neck's end to the XIAO, as straight strips."""
    ye, ze = world(BACK + U_END + 0.5, FLEX_Z + 0.1)         # the flex leaves the tube near its top
    p_fold = (11.0, YC + XV, XZ + 6.6)                       # 45 degree fold above the Sense board
    p_end = (5.0, YC + XV, XZ + 6.6)                         # at the socket (2 mm more go in)
    l1 = bar("FlexOut", (0.0, ye, ze), p_fold, 6.0, 0.2, "FlexA")
    l2 = bar("FlexIn", p_fold, p_end, 6.0, 0.2, "FlexB")
    yw, zw = world(BACK + U_END + 2.0, NZ - 3.25)   # 2 mm past the tube, so the turn clears its rim
    bar("WiresOut", (4.5, yw, zw), (11.0, YC + XV - 11.0, XZ + 3.0), 4.0, 3.0, "WiresA")
    return l1, l2


def head_flex_len():
    # in the head: the module's lower edge down to z 17.1, then back to the neck's end
    return (ZC - 4.25 - FLEX_Z) + (BACK + U_END + 0.5 - 5.1)



PRINTED = ["Shell", "Back", "Pod", "Deck", "Cap"]
STANDINS = HEAD_STANDINS + ["Driver", "Gasket", "Foam", "Xiao", "UsbPlug", "Amp", "FlexA", "FlexB", "WiresA"] + \
    [f"SpkScrew{i+1}" for i in range(4)] + [f"DeckScrew{i+1}" for i in range(2)]


def head_move(names, tag="Chk"):
    move(tag + "Tilt", names, angle=f"{-TILT} deg", axis=[1, 0, 0], origin=[0, 0, 0])
    move(tag + "Lift", names, translate=[0, 0, round(Z0, 4)])


def checks():
    """Run on the saved design: every pair, the camera's view, and the parts on their way in."""
    c("inspect.clearance", name="All", clearance=0.3, min_volume=0.001)
    # the OV5640's 69 degree view (a round cone round the diagonal, from a D2.4 aperture) and a control at 94 degrees
    for nm, half in (("ViewCone", 34.5), ("ViewWide", 47.0)):
        cone(nm + "Body", [0, 0.02, ZC], 1.2, 1.2 + 80 * math.tan(math.radians(half)), 80, [0, -1, 0], "new_body", new=nm)
    head_move(["ViewCone", "ViewWide"])
    c("inspect.clearance", name="View", pairs=[["ViewCone", b] for b in PRINTED + ["Module"]], min_volume=0.001)
    c("inspect.clearance", name="ViewControl", pairs=[["ViewWide", "Shell"]], min_volume=0.001)
    # on the way in, as copies: the camera and the module from behind into the shell, the back plate onto them, the
    # head lowered with its neck into the cradle, the cap lowered over the neck onto the deck
    hy = [0, C, -S]                                       # the head's y in the world
    steps = []
    for nm, bodies, vec, against in (
            ("CamIn3", ["Camera"], [3 * v for v in hy], ["Shell"]),
            ("CamIn6", ["Camera"], [6 * v for v in hy], ["Shell"]),
            ("ModuleIn3", ["Module", "Plug"], [3 * v for v in hy], ["Shell", "Camera"]),
            ("ModuleIn7", ["Module", "Plug"], [7 * v for v in hy], ["Shell", "Camera"]),
            ("ModuleIn12", ["Module", "Plug"], [12 * v for v in hy], ["Shell", "Camera"]),
            ("PlateIn1", ["Back"], [1 * v for v in hy], ["Shell", "Module", "Camera", "Plug"]),
            ("PlateIn6", ["Back"], [6 * v for v in hy], ["Shell", "Module", "Camera", "Plug"]),
            ("HeadDown2", ["Shell", "Back", "Module", "Camera", "Plug"], [0, 0, 2], ["Deck", "Pod", "Xiao", "Amp"]),
            ("HeadDown6", ["Shell", "Back", "Module", "Camera", "Plug"], [0, 0, 6], ["Deck", "Pod", "Xiao", "Amp"]),
            ("HeadDown12", ["Shell", "Back", "Module", "Camera", "Plug"], [0, 0, 12], ["Deck", "Pod", "Xiao", "Amp"]),
            ("CapDown2", ["Cap"], [0, 0, 2], ["Back", "Deck", "Xiao", "Amp", "NeckScrew", "FlexA", "FlexB", "WiresA"]),
            ("CapDown8", ["Cap"], [0, 0, 8], ["Back", "Deck", "Xiao", "Amp", "NeckScrew", "FlexA", "FlexB", "WiresA"]),
            ("CapDown16", ["Cap"], [0, 0, 16], ["Back", "Deck", "Xiao", "Amp", "NeckScrew", "FlexA", "FlexB", "WiresA"]),
            ("CapDown22", ["Cap"], [0, 0, 22], ["Back", "Deck", "Xiao", "Amp", "NeckScrew", "FlexA", "FlexB", "WiresA"]),
            ("CapDown30", ["Cap"], [0, 0, 30], ["Back", "Deck", "Xiao", "Amp", "NeckScrew", "FlexA", "FlexB", "WiresA"])):
        copies = [f"{nm}_{b}" for b in bodies]
        move(nm, bodies, translate=r4(vec), copy=True, body_names=copies)
        c("inspect.clearance", name=nm + "Check", bodies=copies, against=against, min_volume=0.001)
        steps.append(nm)
    thickness_checks()
    return steps


def thickness_checks():
    """Walls: the printed parts only, at the 1.6 mm rule and just under it (a wall made exactly 1.6 can measure a hair
    thinner). Then the back plate and the deck cut into regions, so each region's thinnest place is reported."""
    c("browser.visibility", visible=True, items=PRINTED, isolate=True)
    c("inspect.thickness", min=1.6)
    c("inspect.thickness", min=1.55)
    regions = []
    def region(nm, body, lo, hi, head=False):
        box2(nm + "Box", lo, hi, "new_body", new=nm + "Cut")
        if head:
            head_move([nm + "Cut"], nm)
        move(nm + "Copy", [body], translate=[0, 0, 0], copy=True, body_names=[nm])
        comb(nm + "Trim", nm, [nm + "Cut"], "intersect")
        regions.append(nm)
    region("BackPlate", "Back", [-30, SO - 1, -40], [30, BACK, 40], head=True)
    region("BackTube", "Back", [-30, BACK, -40], [30, BACK + U_END, 40], head=True)
    region("BackTongue", "Back", [-30, BACK + U_END, -40], [30, BACK + 40, 40], head=True)
    region("DeckPlate", "Deck", [-30, 0, 0], [30, 90, ZD], )
    region("DeckNeck", "Deck", [-30, 0, ZD], [30, YC - 14, 80])
    region("DeckBoards", "Deck", [-30, YC - 14, ZD], [30, 90, 80])
    region("PodPlinth", "Pod", [-40, -10, -T_PL - 1], [40, 90, 0.95])
    region("CapSkirt", "Cap", [-30, 0, 0], [30, 90, ZS])
    region("CapDome", "Cap", [-30, 0, ZS], [30, 90, 80])
    c("browser.visibility", visible=True, items=regions, isolate=True)
    c("inspect.thickness", min=1.55)


def export(dst):
    """Each printed part laid on its print face, as the slicer gets it; the STEP of the printed parts."""
    hp = lambda yd, zd, x=0.0: [x, *r4(world(yd, zd))]
    c("body.print_face", body="Shell", point=hp(-LIP, -22.0, 0.0))             # the front face down
    c("body.print_face", body="Back", point=hp(SO, -5.0, 15.0))               # the inner face down, the neck up
    c("body.print_face", body="Pod", point=[0, round(YC, 4), -T_PL])          # upright on the plinth
    c("body.print_face", body="Deck", point=[0, round(YC, 4), Z_DECK])        # its underside down
    c("body.print_face", body="Cap", point=[0, round(YC + 25, 4), Z_RIM])     # upright on its rim
    for b in PRINTED:
        c("file.export_stl", path=f"{dst}stl/{b.lower()}.stl", bodies=[b], lay_on_print_faces=True, quality="standard")
    c("file.export_step", path=f"{dst}cube-mini.step", bodies=PRINTED)

def render_meshes(dst):
    """STLs for tools/render.py: the device in place, and the same cut at x = 0 (the x >= 0 half)."""
    screws = [f"PlateScrew{i+1}" for i in range(4)] + ["NeckScrew"] + [f"SpkScrew{i+1}" for i in range(4)] + \
        [f"DeckScrew{i+1}" for i in range(2)]
    parts = ["Module", "Plug", "Camera", "Xiao", "Amp", "Driver", "Gasket", "Foam"]
    c("file.export_stl", path=f"{dst}case.stl", bodies=PRINTED)
    c("file.export_stl", path=f"{dst}hw.stl", bodies=screws)
    c("file.export_stl", path=f"{dst}half_flex.stl", bodies=["Flex", "FlexA", "FlexB", "Wires", "WiresA"])
    box2("HalfBody", [0, -50, -T_PL - 1], [80, 120, 120], "new_body", new="Half")
    right = ["PlateScrew1", "PlateScrew4", "NeckScrew", "SpkScrew1", "SpkScrew2", "SpkScrew4", "DeckScrew1"]
    for grp, names in (("case", PRINTED), ("hw", right), ("parts", [b for b in parts if b != "Amp"])):
        halves = []
        for b in names:
            move(f"HalfCopy{b}", [b], translate=[0, 0, 0], copy=True, body_names=[f"H_{b}"])
            comb(f"HalfCut{b}", f"H_{b}", ["Half"], "intersect", keep=True)
            halves.append(f"H_{b}")
        c("file.export_stl", path=f"{dst}half_{grp}.stl", bodies=halves)


if __name__ == "__main__":
    mode = sys.argv[2] if len(sys.argv) > 2 else "build"
    if mode == "checks":
        checks()
        json.dump({"commands": cmds}, open(OUT + "checks.json", "w"), indent=0)
        sys.exit()
    if mode == "thick":
        thickness_checks()
        json.dump({"commands": cmds}, open(OUT + "thick.json", "w"), indent=0)
        sys.exit()
    if mode == "renders":
        render_meshes(sys.argv[3])
        json.dump({"commands": cmds}, open(OUT + "renders.json", "w"), indent=0)
        sys.exit()
    if mode == "export":
        export(sys.argv[3])
        json.dump({"commands": cmds}, open(OUT + "export.json", "w"), indent=0)
        sys.exit()
    build_head()
    head_standins()
    move("Tilt", HEAD_PARTS + HEAD_STANDINS, angle=f"{-TILT} deg", axis=[1, 0, 0], origin=[0, 0, 0])
    move("Lift", HEAD_PARTS + HEAD_STANDINS, translate=[0, 0, round(Z0, 4)])
    build_pod()
    build_deck()
    build_cap()
    base_standins()
    l1, l2 = world_flex()
    json.dump({"commands": cmds}, open(OUT + "build.json", "w"), indent=0)
    flex = head_flex_len() + l1 + l2 + 2.0                   # + 2 mm in the socket
    print(json.dumps({"Z0": round(Z0, 3), "YC": round(YC, 3), "E": [round(v, 3) for v in E], "U_END": round(U_END, 3),
                      "head_top": round(world(-LIP, ZT)[1], 2), "head_front": round(world(-LIP, ZB)[0], 2),
                      "head_low": round(world(BACK, ZB)[1] + T_PL, 2), "base_back": round(YC + R, 2), "cap_top": ZS + R,
                      "flex_mm": round(flex, 1), "commands": len(cmds)}))
