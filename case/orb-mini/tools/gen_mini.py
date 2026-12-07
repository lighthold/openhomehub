# Generates the SolidCraft command script for the Orb Mini case: a 72 mm ball round the Waveshare 1.28inch Touch LCD,
# a Seeed XIAO ESP32-S3 Sense, an Adafruit MAX98357A and a Visaton BF 32 firing down into the base. The ball stands on
# a solid round puck, part of the dome, a little behind its centre: its weight and its footprint keep it standing when
# the screen is tapped (no loose ballast anywhere).
#
# Coordinates: the ball's centre is the origin. The face, the display, the camera and the clamp ring are built in
# device coordinates (x right, y back from the screen, z up the screen; the face is the plane y = -F) and then tilted
# back by TILT about x into the standing pose, where everything else is built: world coordinates, z up, the desk at
# z = -ZF - T_PK (under the puck; the ball's own flat foot is z = -ZF), the face looking toward -y.
#
# Usage: python3 gen_mini.py [out_dir]   writes out_dir/mini.json (the model, the stand-ins for the bought parts and
# the checks). Build it with
#   solidcraft-cli run out_dir/mini.json --results --json-out out_dir/results.json --save out_dir/mini.sc
import json
import math
import os
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 and __name__ == "__main__" else "."
cmds = []


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


def r4(v):
    return [round(x, 4) for x in v]


def box(name, lo, hi, op, body=None, new=None):
    p = dict(name=name, corner=r4(lo), length=round(hi[0] - lo[0], 4), width=round(hi[1] - lo[1], 4),
             height=round(hi[2] - lo[2], 4), operation=op)
    if new:
        p["body_name"] = new
    if body:
        p["participants"] = [body]
    c("solid.box", **p)


def cyl(name, base, r, h, axis, op, body=None, new=None):
    p = dict(name=name, base=r4(base), radius=round(r, 4), height=round(h, 4), axis=axis, operation=op)
    if new:
        p["body_name"] = new
    if body:
        p["participants"] = [body]
    c("solid.cylinder", **p)


def cone(name, base, r, rt, h, axis, op, body=None, new=None):
    p = dict(name=name, base=r4(base), radius=round(r, 4), top_radius=round(rt, 4), height=round(h, 4), axis=axis,
             operation=op)
    if new:
        p["body_name"] = new
    if body:
        p["participants"] = [body]
    c("solid.cone", **p)


def sphere(name, r, new):
    c("solid.sphere", name=name, center=[0, 0, 0], radius=round(r, 4), operation="new_body", body_name=new)


def comb(name, target, tools, op, keep=True):
    c("solid.combine", name=name, target=target, tools=tools, operation=op, keep_tools=keep)


def move(name, bodies, angle, axis, origin):
    c("solid.move", name=name, bodies=bodies, angle=f"{angle} deg", axis=axis, origin=r4(origin))


# ---------------------------------------------------------------- numbers
R, WALL = 36.0, 1.8            # ball radius, shell
RI = R - WALL
TILT = 24.0                    # the face leans back like the Orb's
S_, C_ = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
DZ = 6.0                       # the glass's centre sits DZ below the face's centre (room for the camera above it)
RF = 27.25                     # face circle radius: 3.5 mm of plastic below the opening, 9.5 at the sides
F = math.sqrt(R * R - RF * RF)  # the face is the plane y = -F
LIP = 1.2                      # lip in front of the glass (the Orb's 1.2)
GF = -F + LIP                  # glass front
# Waveshare 1.28inch Touch LCD (2D drawing 1_28inch-touch-lcd-sku24155.dxf): glass D38.51 x 1.85, LCM D35.67 to
# 3.575, PCB D38.51 with a tab down to 20.72 below the centre, 1.0 thick, its back 5.0 behind the glass front;
# four M2 standoffs (D3.5, 2.5 tall) on 26.50 x 18.65; the 13-pin GH1.25 header 19.5 x 4 at 4.81..8.81 above the
# centre, 4.3 tall
SO_X, SO_Z = 13.25, 9.325
S = GF + 7.5 - 0.2             # seam: the bezel's back face, 0.2 in front of the standoff tops (the ring's preload)
OPEN, SEAT, CAV = 17.75, 19.5, 19.9   # opening (covers 1.5 mm of glass), glass seat, PCB cavity radii
ZC = 20.0                      # camera lens axis, device z
CAM_H = 4.4                    # half size of the camera pocket (8.5 mm module)
RING_IN, RING_OUT, EAR_X = 13.6, 18.6, 24.8
SPIG_O = math.sqrt(RI * RI - S * S) - 0.3   # spigot ring round the seam, inside the dome's wall
SPIG_I = SPIG_O - 1.6
ZF = 27.0                      # the ball's flat foot is at z = -ZF
T_PK, R_PK, Y_PK = 3.0, 30.0, 3.0   # the puck under it: thickness, radius, its centre behind the ball's (world y)
FLOOR_T = 1.8
Z_FLOOR = -ZF + FLOOR_T        # top of the floor
Z_BAF_B, Z_BAF = -20.2, -18.6  # baffle underside and top (chamber 5.0 tall)
YS = 6.8                       # speaker axis (world y)
Y_FW, Y_FWO = YS - 17.0, YS - 19.4   # box front wall: inner and outer face (2.4 thick)
Z_PAD = -22.5                  # top of the front pad the bezel's tab sits on
ROOF_T, ROOF_U = -0.7, -2.3    # box roof: top and underside of its flat part
ROOF_X, ROOF_Y = 23.0, YS + 20.2   # flat part of the roof (and the lid): |x| <= ROOF_X, y <= ROOF_Y
HATCH_X, HATCH_Y = 17.2, YS + 17.2
UNDER_X, UNDER_Y = HATCH_X, HATCH_Y   # the roof's underside falls at 45 degrees from the hatch's edges: no ledge to print
COL_X = 20.2                   # lid screw columns at (+-COL_X, YS)
LID_B, LID_T, LID_Y = ROOF_T + 0.6, ROOF_T + 0.6 + 2.0, 26.2   # lid underside, top, back edge
XB = LID_T + 5.4               # XIAO main board underside
Z_USB = XB - 1.63              # USB-C axis (the receptacle hangs 3.26 below the board)
X_BACK = 26.5                  # XIAO board back edge; the receptacle front is 0.9 further back
X_FRONT = X_BACK - 21.0
TAB_Y = -20.5                  # bezel screw, world y


def dev2world(yd, zd):
    return yd * C_ + zd * S_, -yd * S_ + zd * C_


# ---------------------------------------------------------------- device frame
# Bezel: the front slab of the ball, from the face to the seam
sphere("BezelBall", R, "Bezel")
box("BezelSlab", [-40, -F, -40], [40, S, 40], "new_body", new="Slab")
comb("BezelCut", "Bezel", ["Slab"], "intersect", keep=False)
c("solid.fillet", name="FaceRound", body="Bezel", radius=0.8, edges=[[0, -F, RF]])
cyl("Opening", [0, -F - 1, -DZ], OPEN, LIP + 1.1, "Y", "cut", "Bezel")
c("solid.chamfer", name="OpeningChamfer", body="Bezel", distance=0.4, edges=[[0, -F, -DZ + OPEN]])
cyl("GlassSeat", [0, GF, -DZ], SEAT, 2.0, "Y", "cut", "Bezel")
cyl("PcbCavity", [0, GF + 2.0, -DZ], CAV, S - GF - 2.0 + 0.1, "Y", "cut", "Bezel")
box("PcbTab", [-10, GF + 2.0, -DZ - 21.1], [10, S + 0.1, -DZ - 15.5], "cut", "Bezel")
# camera: an 8.5 x 8.5 module (OV3660 or OV5640 head) with its flex leaving the top edge, lens front at GF
box("CamPocket", [-CAM_H, GF, ZC - CAM_H], [CAM_H, S + 0.1, ZC + CAM_H], "cut", "Bezel")
box("FlexSlot", [-4.2, GF + 1.0, ZC + CAM_H - 0.1], [4.2, S + 0.1, ZC + CAM_H + 1.2], "cut", "Bezel")
cone("LensHole", [0, GF + 0.05, ZC], 1.7, 2.45, LIP + 0.2, [0, -1, 0], "cut", "Bezel")
for s, n in ((1, "R"), (-1, "L")):
    for zr, m in ((ZC - 2.6, "Low"), (ZC + 2.6, "High")):
        box(f"CamRib{n}{m}", [s * CAM_H - (0.35 if s > 0 else 0), GF + 1.5, zr - 0.5],
            [s * CAM_H + (0.35 if s < 0 else 0), S, zr + 0.5], "join", "Bezel")
    cyl(f"RingPilot{n}", [s * EAR_X, S + 0.1, -DZ], 0.8, 5.1, [0, -1, 0], "cut", "Bezel")
# spigot ring behind the seam, a tongue at the top with a lip that hooks behind the dome's ridge. The bezel comes off by
# swinging about HINGE, the seam's top outer edge (a line along x): the lip's front face and the ridge's back face are
# arcs round it (radii HOOK_LIP and HOOK_RIDGE), so the swing is free while a straight pull is not, and the screw at the
# bottom stops the swing
HINGE = (S, math.sqrt(R * R - S * S))
HOOK_LIP, HOOK_RIDGE = 3.0, 2.8
cyl("SpigotOuter", [0, S - 0.05, 0], SPIG_O, 1.55, "Y", "new_body", new="Spigot")
cyl("SpigotInner", [0, S - 0.1, 0], SPIG_I, 1.7, "Y", "cut", "Spigot")
cyl("TongueOuter", [0, S + 1.4, 0], SPIG_O, 2.2, "Y", "new_body", new="Tongue")
cyl("TongueInner", [0, S + 1.3, 0], SPIG_I, 2.4, "Y", "cut", "Tongue")
cyl("LipOuter", [0, S + 2.0, 0], SPIG_O + 1.1, 1.6, "Y", "new_body", new="Lip")
cyl("LipInner", [0, S + 1.9, 0], SPIG_O - 0.3, 1.8, "Y", "cut", "Lip")
box("HookKeep", [-6, S - 1, 20], [6, S + 6, 40], "new_body", new="HookBox")
comb("TongueTrim", "Tongue", ["HookBox"], "intersect", keep=True)
comb("LipTrim", "Lip", ["HookBox"], "intersect", keep=False)
cyl("LipArc", [-10, HINGE[0], HINGE[1]], HOOK_LIP, 20, "X", "cut", "Lip")
comb("SpigotJoin", "Bezel", ["Spigot", "Tongue", "Lip"], "join", keep=False)

# Display clamp ring: presses the four standoffs, two M2 x 6 screws into the bezel
cyl("RingOuter", [0, S, -DZ], RING_OUT, 2.0, "Y", "new_body", new="Ring")
cyl("RingInner", [0, S - 0.1, -DZ], RING_IN, 2.2, "Y", "cut", "Ring")
for s, n in ((1, "R"), (-1, "L")):
    box(f"Ear{n}", [min(s * 16.5, s * EAR_X), S, -DZ - 3.0], [max(s * 16.5, s * EAR_X), S + 2.0, -DZ + 3.0], "join", "Ring")
    cyl(f"EarEnd{n}", [s * EAR_X, S, -DZ], 3.0, 2.0, "Y", "join", "Ring")
    cyl(f"EarHole{n}", [s * EAR_X, S - 0.1, -DZ], 1.2, 2.2, "Y", "cut", "Ring")

# Dome: the rest of the shell, behind the seam, with the ridge the bezel's lip hooks behind
sphere("DomeBall", R, "Dome")
sphere("DomeHollow", RI, "DomeIn")
comb("DomeShell", "Dome", ["DomeIn"], "cut", keep=False)
box("DomeFront", [-40, -40, -40], [40, S, 40], "cut", "Dome")
sphere("TrimBall", R, "TrimR")
box("RidgeBlock", [-7, S + 0.8, 26], [7, S + 1.9, 37], "new_body", new="Ridge")   # in front of S + 0.8 it would be a sliver
cyl("RidgeInside", [0, S - 0.1, 0], SPIG_O + 0.2, 2.1, "Y", "cut", "Ridge")
comb("RidgeTrim", "Ridge", ["TrimR"], "intersect", keep=False)
cyl("RidgeArc", [-10, HINGE[0], HINGE[1]], HOOK_RIDGE, 20, "X", "new_body", new="RidgeCyl")
comb("RidgeArcTrim", "Ridge", ["RidgeCyl"], "intersect", keep=False)
comb("RidgeJoin", "Dome", ["Ridge"], "join", keep=False)
box("BehindSeamBox", [-60, S, -60], [60, 60, 60], "new_body", new="BehindSeam")

# Stand-ins for the bought parts (device frame)
cyl("GlassPart", [0, GF, -DZ], 19.255, 1.85, "Y", "new_body", new="Glass")
cyl("LcmPart", [0, GF + 1.85, -DZ], 17.835, 3.575 - 1.85, "Y", "new_body", new="LCM")
cyl("PcbPart", [0, GF + 4.0, -DZ], 19.255, 1.0, "Y", "new_body", new="PCB")
box("PcbTabUpper", [-8.9, GF + 4.0, -DZ - 18.4], [8.9, GF + 5.0, -DZ - 13.6], "join", "PCB")
box("PcbTabLower", [-7.1, GF + 4.0, -DZ - 20.72], [7.1, GF + 5.0, -DZ - 18.3], "join", "PCB")
cyl("PcbParts", [0, GF + 5.0, -DZ], 12.5, 1.2, "Y", "new_body", new="PcbBack")
for i, (sx, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    cyl(f"Standoff{i + 1}", [sx * SO_X, GF + 5.0, -DZ + sz * SO_Z], 1.75, 2.5, "Y", "new_body", new=f"Standoff{i + 1}")
box("GhHeader", [-9.75, GF + 5.0, -DZ + 4.81], [9.75, GF + 9.3, -DZ + 8.81], "new_body", new="Header")
# the mated GH plug (6.5 mm above the PCB) and the first 2 mm of its wires before they bend
box("GhPlugWires", [-8.0, GF + 9.3, -DZ + 4.81], [8.0, GF + 13.5, -DZ + 8.81], "new_body", new="DisplayWires")
box("CameraPart", [-4.25, GF, ZC - 4.25], [4.25, GF + 5.4, ZC + 4.25], "new_body", new="Camera")
box("CameraFlex", [-4.0, GF + 1.0, ZC + 4.25], [4.0, S + 4.0, ZC + 4.55], "new_body", new="Flex")
# 75 degree (diagonal) view cone from the lens's pupil, 0.8 mm behind its front, out to 12 mm in front of the face
PUP = GF + 0.8
L_CONE = PUP + F + 12
cone("ViewConePart", [0, PUP, ZC], 0.4, 0.4 + L_CONE * math.tan(math.radians(37.5)), L_CONE, [0, -1, 0], "new_body",
     new="ViewCone")

DEVICE = ["Bezel", "Ring", "Dome", "BehindSeam", "Glass", "LCM", "PCB", "PcbBack", "Standoff1", "Standoff2",
          "Standoff3", "Standoff4", "Header", "DisplayWires", "Camera", "Flex", "ViewCone"]
move("Tilt", DEVICE, -TILT, [1, 0, 0], [0, 0, 0])

# ---------------------------------------------------------------- world frame
box("FloorCut", [-60, -60, -60], [60, 60, -ZF], "cut", "Dome")
sphere("InnerBallPart", RI + 0.3, "InnerBall")
sphere("InnerTightPart", RI - 0.3, "InnerTight")
# base: floor, front pad, chamber and baffle
box("BaseBlock", [-40, -40, -ZF], [40, 40, Z_BAF], "new_body", new="Base")
comb("BaseInBall", "Base", ["InnerBall"], "intersect", keep=True)
comb("BaseBehindSeam", "Base", ["BehindSeam"], "intersect", keep=True)
box("Chamber", [-40, Y_FW, Z_FLOOR], [40, 40, Z_BAF_B], "cut", "Base")
box("FrontPocket", [-40, -40, Z_PAD], [40, Y_FWO, Z_BAF + 0.1], "cut", "Base")
cone("Deflector", [0, YS, Z_FLOOR - 0.05], 5.0, 0.8, 3.3, "Z", "join", "Base")
# fins under the baffle (they carry its bridges while printing): from the speaker's axis to the belt at 0, +-45 and
# +-90 degrees round the ball's axis; the sound slots sit between them, 9 degrees apart
R_BELT = math.sqrt(RI * RI - ((Z_FLOOR + Z_BAF_B) / 2) ** 2)   # inside of the belt at the chamber's mid-height
FIN_PSI = (0.0, 45.0, -45.0, 90.0, -90.0)
for i, psi in enumerate(FIN_PSI):
    px, py = R_BELT * math.sin(math.radians(psi)), R_BELT * math.cos(math.radians(psi))
    a = math.degrees(math.atan2(px, py - YS))      # direction of the fin from the speaker's axis, from +y
    box(f"Fin{i + 1}", [-0.8, YS + 15.2, Z_FLOOR - 0.05], [0.8, YS + 45, Z_BAF_B + 0.05], "new_body", new=f"Fin{i + 1}")
    if a:
        move(f"FinTurn{i + 1}", [f"Fin{i + 1}"], -a, [0, 0, 1], [0, YS, 0])
    comb(f"FinTrim{i + 1}", f"Fin{i + 1}", ["InnerBall"], "intersect", keep=True)
    comb(f"FinJoin{i + 1}", "Base", [f"Fin{i + 1}"], "join", keep=False)
# speaker locating stops on the baffle
for s, n in ((1, "R"), (-1, "L")):
    box(f"Stop{n}", [min(s * 16.4, s * 18.0), YS - 4, Z_BAF - 0.05], [max(s * 16.4, s * 18.0), YS + 4, Z_BAF + 2.0], "join", "Base")
box("StopBack", [-4, YS + 16.4, Z_BAF - 0.05], [4, YS + 18.0, Z_BAF + 2.0], "join", "Base")
comb("BaseJoin", "Dome", ["Base"], "join", keep=False)

# speaker box: walls and a roof whose sides and back slope at 45 degrees (prints without support inside the box)
def roof_cut(name, body, xy_edge, z_edge, along):
    """Cut everything above a 45-degree roof plane through the line |x| = xy_edge (along = x) or y = xy_edge
    (along = y) at height z_edge, falling away outward."""
    if along == "x+":
        box(name, [xy_edge, -60, z_edge], [xy_edge + 100, 60, z_edge + 100], "new_body", new=name)
        move(name + "Turn", [name], 45, [0, 1, 0], [xy_edge, 0, z_edge])
    elif along == "x-":
        box(name, [-xy_edge - 100, -60, z_edge], [-xy_edge, 60, z_edge + 100], "new_body", new=name)
        move(name + "Turn", [name], -45, [0, 1, 0], [-xy_edge, 0, z_edge])
    else:
        box(name, [-60, xy_edge, z_edge], [60, xy_edge + 100, z_edge + 100], "new_body", new=name)
        move(name + "Turn", [name], -45, [1, 0, 0], [0, xy_edge, z_edge])
    comb(name + "Cut", body, [name], "cut", keep=False)


box("BoxOuterBlock", [-40, Y_FWO, Z_BAF_B], [40, 40, ROOF_T], "new_body", new="BoxOuter")
roof_cut("RoofTopR", "BoxOuter", ROOF_X, ROOF_T, "x+")
roof_cut("RoofTopL", "BoxOuter", ROOF_X, ROOF_T, "x-")
roof_cut("RoofTopB", "BoxOuter", ROOF_Y, ROOF_T, "y")
comb("BoxOuterInBall", "BoxOuter", ["InnerBall"], "intersect", keep=True)
comb("BoxOuterJoin", "Dome", ["BoxOuter"], "join", keep=False)
box("BoxVoidBlock", [-40, Y_FW, Z_BAF], [40, 40, ROOF_U], "new_body", new="BoxVoid")
roof_cut("RoofUnderR", "BoxVoid", UNDER_X, ROOF_U, "x+")
roof_cut("RoofUnderL", "BoxVoid", UNDER_X, ROOF_U, "x-")
roof_cut("RoofUnderB", "BoxVoid", UNDER_Y, ROOF_U, "y")
sphere("BoxBallPart", RI, "BoxBall")
comb("BoxVoidInBall", "BoxVoid", ["BoxBall"], "intersect", keep=False)
comb("BoxHollow", "Dome", ["BoxVoid"], "cut", keep=False)
cyl("SpeakerHole", [0, YS, Z_BAF_B - 0.1], 14.75, Z_BAF - Z_BAF_B + 0.2, "Z", "cut", "Dome")
box("Hatch", [-HATCH_X, Y_FW - 0.01, ROOF_U - 0.5], [HATCH_X, HATCH_Y, ROOF_T + 0.5], "cut", "Dome")
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"Column{n}", [s * COL_X, YS, Z_BAF - 0.05], 2.7, ROOF_T - Z_BAF + 0.05 - 0.01, "Z", "join", "Dome")
    cyl(f"LidPilot{n}", [s * COL_X, YS, ROOF_T + 0.1], 0.8, 8.1, [0, 0, -1], "cut", "Dome")
box("WireNotch", [-15.0, Y_FWO - 0.1, ROOF_T - 1.0], [-13.0, Y_FW + 0.1, ROOF_T + 0.1], "cut", "Dome")

# sound slots round the base: 20 slots, 2.4 x 4.4, radial from the ball's axis, 9 degrees apart (1.6 mm webs at the
# inside of the belt), skipping the fins
Z_SLOT_LO, Z_SLOT_HI = Z_FLOOR + 0.3 + 1.2, Z_BAF_B - 0.3 - 1.2
slot_names = []
for k in (1, 2, 3, 4, 6, 7, 8, 9, 11, 12):
    for sgn in (1, -1):
        a = sgn * 9.0 * k
        nm = f"Slot{len(slot_names) + 1}"
        box(nm, [-1.2, 20, Z_SLOT_LO], [1.2, 40, Z_SLOT_HI], "new_body", new=nm)
        cyl(nm + "Lo", [0, 20, Z_SLOT_LO], 1.2, 20, "Y", "join", nm)
        cyl(nm + "Hi", [0, 20, Z_SLOT_HI], 1.2, 20, "Y", "join", nm)
        move(nm + "Turn", [nm], -a, [0, 0, 1], [0, 0, 0])
        slot_names.append(nm)
comb("SoundSlots", "Dome", slot_names, "cut", keep=False)

# USB-C: a collar from the back wall to the XIAO's back edge, with a slot for a straight 12 x 6.5 mm overmould
box("UsbCollar", [-8.2, X_BACK + 0.1, ROOF_T - 12], [8.2, 37, Z_USB + 5.4], "new_body", new="Collar")
# its underside follows the box's back slope (45 degrees): no ceiling to print, nothing in the box
box("CollarUnderBlock", [-10, ROOF_Y, ROOF_T - 100], [10, ROOF_Y + 100, ROOF_T], "new_body", new="CollarUnder")
move("CollarUnderTurn", ["CollarUnder"], -45, [1, 0, 0], [0, ROOF_Y, ROOF_T])
comb("CollarUnderCut", "Collar", ["CollarUnder"], "cut", keep=False)
comb("CollarInBall", "Collar", ["InnerBall"], "intersect", keep=False)
comb("CollarJoin", "Dome", ["Collar"], "join", keep=False)
box("UsbSlotBox", [-6.6, X_BACK - 0.5, Z_USB - 3.8], [6.6, 40, Z_USB + 3.8], "new_body", new="UsbCut")
c("solid.fillet", name="UsbSlotRound", body="UsbCut", radius=2.0,
  edges=[[6.6, 33, Z_USB + 3.8], [-6.6, 33, Z_USB + 3.8], [6.6, 33, Z_USB - 3.8], [-6.6, 33, Z_USB - 3.8]])
comb("UsbSlot", "Dome", ["UsbCut"], "cut", keep=False)
# microphone: five 1.2 mm holes in the top, above the Sense board
for i, (x, y) in enumerate(((0, 16), (2.8, 16), (-2.8, 16), (0, 13.2), (0, 18.8))):
    cyl(f"MicHole{i + 1}", [x, y, 26], 0.6, 12, "Z", "cut", "Dome")

# bezel tab at the bottom: sits on the front pad, one M2.5 x 6 screw from below
box("TabBlock", [-8, -32, Z_PAD], [8, Y_FWO - 0.8, -17.6], "new_body", new="Tab")
comb("TabBehindSeam", "Tab", ["BehindSeam"], "intersect", keep=False)
sphere("TabBallPart", RI - 1.0, "TabBall")      # 1 mm off the shell: the tab swings forward past it
comb("TabInBall", "Tab", ["TabBall"], "intersect", keep=False)
comb("TabJoin", "Bezel", ["Tab"], "join", keep=False)
cyl("TabPilot", [0, TAB_Y, Z_PAD - 0.1], 1.05, 4.6, "Z", "cut", "Bezel")

# The dome's front below the box's roof, in front of the box's front wall and beside and above the bezel's tab, is
# printed solid (it was a pocket for steel balls): its front face runs parallel to the seam, 2.5 mm behind it (0.5 mm
# behind the clamp ring), and it stands on the floor, so the dome still prints without supports.
YW_B = S + 2.5                 # its front face, device y
Z_BTOP = -3.0                  # its top (clear of the speaker-wire notch above)
TAB_CLR, TAB_TOP = 8.5, -15.0  # the bezel's tab (|x| <= 8, top at -17.6) keeps 0.5 mm, and room to swing out


def front_cut(name, body, yd):
    """Cut everything in front of the device plane y = yd (parallel to the seam) from body."""
    box(name, [-60, -60, -60], [60, yd, 60], "new_body", new=name)
    move(name + "Tilt", [name], -TILT, [1, 0, 0], [0, 0, 0])
    comb(name + "Cut", body, [name], "cut", keep=False)


box("FrontFillBlock", [-40, -40, Z_FLOOR], [40, Y_FWO, Z_BTOP], "new_body", new="FrontFill")
front_cut("FrontFillFront", "FrontFill", YW_B)
sphere("FrontFillBallPart", RI + 0.3, "FrontFillBall")
comb("FrontFillInBall", "FrontFill", ["FrontFillBall"], "intersect", keep=False)
box("FrontFillTab", [-TAB_CLR, -40, Z_PAD], [TAB_CLR, Y_FWO + 0.1, TAB_TOP], "cut", "FrontFill")
comb("FrontFillJoin", "Dome", ["FrontFill"], "join", keep=False)
# the puck: a solid disc under the ball's flat foot, R1 round its top edge and R0.6 round the bed
cyl("PuckDisc", [0, Y_PK, -ZF - T_PK], R_PK, T_PK + 0.01, "Z", "new_body", new="Puck")
c("solid.fillet", name="PuckTopRound", body="Puck", radius=1.0, edges=[[0, Y_PK - R_PK, -ZF + 0.01]])
c("solid.fillet", name="PuckBedRound", body="Puck", radius=0.6, edges=[[0, Y_PK - R_PK, -ZF - T_PK]])
comb("PuckJoin", "Dome", ["Puck"], "join", keep=False)
# the bezel screw through the puck, the foot and the pad, cut after the fill that rebuilds the pad; the counterbore is
# deeper by the puck, so the same M2.5 x 6 reaches
cyl("TabScrewHole", [0, TAB_Y, -ZF - T_PK - 0.1], 1.45, ZF + T_PK + Z_PAD + 0.3, "Z", "cut", "Dome")
cyl("TabScrewHead", [0, TAB_Y, -ZF - T_PK - 0.1], 2.6, 2.7 + T_PK, "Z", "cut", "Dome")

# Lid: closes the box on a 1 mm foam gasket, two M2 x 8 screws; carries the XIAO and the amplifier
box("LidPlate", [-ROOF_X, Y_FWO, LID_B], [ROOF_X, LID_Y, LID_T], "new_body", new="Lid")
c("solid.fillet", name="LidCorners", body="Lid", radius=5.0,
  edges=[[ROOF_X, LID_Y, (LID_B + LID_T) / 2], [-ROOF_X, LID_Y, (LID_B + LID_T) / 2]])   # stays clear of the shell, no slivers
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"LidHole{n}", [s * COL_X, YS, LID_B - 0.1], 1.2, 2.2, "Z", "cut", "Lid")
    # XIAO tray: front corner ledges, side stubs with crush ribs
    box(f"Ledge{n}", [min(s * 6.0, s * 8.9), X_FRONT - 0.01, LID_T - 0.01], [max(s * 6.0, s * 8.9), X_FRONT + 1.8, XB], "join", "Lid")
    box(f"Stub{n}", [min(s * 9.05, s * 10.65), X_FRONT - 1.6, LID_T - 0.01], [max(s * 9.05, s * 10.65), X_FRONT + 3.0, XB + 4.0], "join", "Lid")
    box(f"StubRib{n}", [min(s * 8.8, s * 9.06), X_FRONT + 0.8, XB + 0.5], [max(s * 8.8, s * 9.06), X_FRONT + 1.6, XB + 3.8], "join", "Lid")
    # amplifier posts with a slot for the board's edge
    box(f"AmpPost{n}", [min(s * 8.4, s * 11.0), -1.4, LID_T - 0.01], [max(s * 8.4, s * 11.0), 3.7, LID_T + 6.0], "join", "Lid")
    box(f"AmpFoot{n}", [min(s * 8.0, s * 8.41), -1.4, LID_T - 0.01], [max(s * 8.0, s * 8.41), 3.7, LID_T + 1.0], "join", "Lid")
    box(f"AmpSlot{n}", [min(s * 8.0, s * 9.3), 0.25, LID_T + 1.0], [max(s * 8.0, s * 9.3), 2.05, LID_T + 6.1], "cut", "Lid")
comb("LidInBall", "Lid", ["InnerTight"], "intersect", keep=False)
box("TrayFront", [-10.65, X_FRONT - 1.6, LID_T - 0.01], [10.65, X_FRONT, XB + 1.5], "join", "Lid")

# Stand-ins (world)
box("XiaoBoard", [-8.9, X_FRONT, XB], [8.9, X_BACK, XB + 1.0], "new_body", new="XiaoBoard")
box("XiaoUnder", [-7.4, X_FRONT + 2.0, LID_T + 2.1], [7.4, X_BACK, XB], "new_body", new="XiaoUnder")
box("XiaoUsb", [-4.47, X_BACK - 7.4, Z_USB - 1.63], [4.47, X_BACK + 0.9, Z_USB + 1.63], "new_body", new="XiaoUsb")
box("XiaoSense", [-8.9, X_FRONT, XB + 1.0], [8.9, X_BACK, LID_T + 17.1], "new_body", new="XiaoSense")
# MAX98357A breakout, 17.8 x 19.4 (Adafruit 3006), header edge on top: the 1.6 mm board in the slots, its parts on
# the front face kept 0.6 mm in from the side edges
box("AmpPart", [-8.9, 0.25, LID_T + 1.0], [8.9, 1.85, LID_T + 1.0 + 19.4], "new_body", new="Amp")
box("AmpParts", [-8.3, 1.85, LID_T + 1.0], [8.3, 3.5, LID_T + 1.0 + 19.4], "join", "Amp")
box("UsbPlugPart", [-6.0, X_BACK + 0.9, Z_USB - 3.25], [6.0, X_BACK + 0.9 + 28, Z_USB + 3.25], "new_body", new="UsbPlug")
c("solid.fillet", name="UsbPlugRound", body="UsbPlug", radius=1.5,
  edges=[[6.0, X_BACK + 15, Z_USB + 3.25], [-6.0, X_BACK + 15, Z_USB + 3.25], [6.0, X_BACK + 15, Z_USB - 3.25],
         [-6.0, X_BACK + 15, Z_USB - 3.25]])
# Visaton BF 32 on a 1 mm gasket (0.6 squeezed): flange 32 x 32 x 1.7, body 11 behind the flange, lugs to 15
FL_B = Z_BAF + 0.6
box("SpkFlange", [-16, YS - 16, FL_B], [16, YS + 16, FL_B + 1.7], "new_body", new="Speaker")
cyl("SpkFrame", [0, YS, FL_B + 1.7 - 0.01], 13.5, 6.0, "Z", "join", "Speaker")
cyl("SpkMagnet", [0, YS, FL_B + 7.69], 8.5, 5.01, "Z", "join", "Speaker")
box("SpkLugs", [-6, YS - 2, FL_B + 12.6], [6, YS + 2, FL_B + 15.0], "join", "Speaker")
cyl("SpkCone", [0, YS, FL_B - 1.2], 14.5, 1.21, "Z", "join", "Speaker")

PRINTED = ["Bezel", "Ring", "Dome", "Lid"]
BOUGHT = ["Glass", "LCM", "PCB", "PcbBack", "Standoff1", "Standoff2", "Standoff3", "Standoff4", "Header",
          "DisplayWires", "Camera", "Flex", "XiaoBoard", "XiaoUnder", "XiaoUsb", "XiaoSense", "Amp", "UsbPlug", "Speaker"]

if __name__ == "__main__":
    with open(os.path.join(OUT, "mini.json"), "w") as f:
        json.dump({"commands": cmds}, f, indent=1)
    print(f"{len(cmds)} commands; F = {F:.3f}, S = {S:.3f}, GF = {GF:.3f}, spigot {SPIG_I:.2f}..{SPIG_O:.2f}, Z_USB = {Z_USB:.2f}")
