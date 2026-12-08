# Generates the SolidCraft command script for the Cube Mini case: one small black wedge, 44 x 69 x 56 mm. The square
# screen (Waveshare 1.54inch Touch LCD Module) is its front face, leaning back 15 degrees; the camera sits above the
# glass; the roof falls 13 degrees to a rounded back. A Waveshare ESP32-S3-CAM board hangs under the roof, microphone
# side up, with its own USB-C socket at the back wall; a Visaton BF 32 fires down behind the screen. It stands on its
# own floor: no plate, no neck, nothing loose.
#
# Why it is split this way: the body prints upright on its floor, so the roof cannot be part of it. The roof is a
# cap that carries the board (two short straight holes to the microphones); the face is a bezel that carries the
# display and the camera. Cap and bezel are screwed together on the bench into one hood, with every cable inside it;
# the hood is pressed onto the body from above and held by crush ribs, as the previous Cube Mini's cap was.
#
# Three frames, all with x to the right seen from the front and the face's lower front edge as the x axis:
#   face:  y back from the face, z up the face; turned by -TILT about x into
#   world: y back, z up, the body's underside at z = 0 (the desk is 0.3 lower, under the silicone sheet);
#   board: y ("tau") down the roof's slope toward the back, z ("w") out through the roof; turned by -PHI about x
#          into the world.
#
# Usage: python3 gen_cube_mini.py [out_dir]   writes out_dir/cube.json (the model, the stand-ins for the bought
# parts and the cables). Build it with
#   solidcraft-cli run out_dir/cube.json --save out_dir/cube.sc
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


def comb(name, target, tools, op, keep=True):
    c("solid.combine", name=name, target=target, tools=tools, operation=op, keep_tools=keep)


def move(name, bodies, angle, axis, origin):
    c("solid.move", name=name, bodies=bodies, angle=f"{angle} deg", axis=axis, origin=r4(origin))


def shift(name, bodies, vec):
    c("solid.move", name=name, bodies=bodies, translate=r4(vec))


def copy(name, body, new):
    c("solid.move", name=name, bodies=[body], copy=True, translate=[0, 0, 0], body_name=new)


def bar(name, p0, p1, w, t, new):
    """A flat strip w wide (along x) and t thick from p0 to p1 (world y, z), a stand-in for a stretch of cable."""
    dy, dz = p1[0] - p0[0], p1[1] - p0[1]
    L = math.hypot(dy, dz)
    box(name, [-w / 2, 0, -t / 2], [w / 2, L, t / 2], "new_body", new=new)
    move(name + "Pitch", [new], math.degrees(math.atan2(dz, dy)), [1, 0, 0], [0, 0, 0])
    shift(name + "Place", [new], [0, p0[0], p0[1]])
    return L


# ---------------------------------------------------------------- numbers
W2, WS = 22.1, 1.8             # half the width (44.2: the 40.2 mm glass, 0.2 play and a 1.8 wall each side), side walls
XI = W2 - WS                   # inside half width
DEPTH, WB = 69.2, 6.0          # depth at the desk; the back wall is 6 mm of solid plastic, and the floor 3.4:
                               # printed weight, so that a tap does not push the wedge away (no ballast)
YI = DEPTH - WB
TILT, PHI = 15.0, 13.0         # the face leans back, the roof falls toward the back
S_, C_ = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
SP, CP = math.sin(math.radians(PHI)), math.cos(math.radians(PHI))
R_BACK, R_TOP, RT = 12.0, 4.0, 2.0   # round back corners, round roof edges, roof wall
FLOOR_T = 3.4


def dev2world(yd, zd):
    return yd * C_ + zd * S_, -yd * S_ + zd * C_


def brd2world(tau, w):
    return tau * CP + w * SP, -tau * SP + w * CP


def world2brd(y, z):
    return y * CP - z * SP, y * SP + z * CP


def dev2brd(yd, zd):
    return world2brd(*dev2world(yd, zd))


# the face, from its lower edge up (face z): Waveshare 1.54inch Touch LCD Module, turned upside down so that its
# 18-pin connector is at the top and its flat cable leaves upward (there is no room for the turn below the glass).
# Glass 40.2 square x 0.7, the display under it (smaller), PCB 33 x 33 from 4.4 to 6.0 behind the glass's front,
# four M2 standoffs 3.5 long on 26 x 28.5 (Waveshare's dimension drawing)
GF = 1.6                       # glass front: a 1.6 mm skin in front of it
G = 20.1                       # half the glass
Z_G0 = 3.5                     # the glass's lower edge: high enough that the leaning module has a floor under it
GZ = Z_G0 + G                  # its centre
P0, P1 = Z_G0 - 0.2, Z_G0 + 2 * G + 0.25      # glass pocket
O0, O1, OX = Z_G0 + 1.5, Z_G0 + 2 * G - 1.5, G - 1.5   # opening: the skin covers 1.5 mm of the glass all round
CAM_H = 4.4                    # half the camera pocket (8.5 mm head)
CAM_Z = P1 + 1.25 + CAM_H      # lens axis: 1.25 mm of plastic between the glass pocket and the camera's
FLEX_Z = CAM_Z + CAM_H + 2.0   # the camera's flex turns back in the 2 mm above the head
HEAD_H = FLEX_Z + RT           # the face's height along its slope
SO = GF + 9.5                  # the ends of the module's standoffs: the back plate's inner face
BK = SO + 2.4                  # the bezel's back (the plate is 2.4 mm) and the seam to the body
STAND = ((13.0, GZ - 12.9), (-13.0, GZ - 12.9), (13.0, GZ + 15.6), (-13.0, GZ + 15.6))
TOP = dev2world(0.0, HEAD_H)   # the face's top edge, world (y, z)
W_ROOF = world2brd(*TOP)[1]    # the roof's outside, board w
W_IN = W_ROOF - RT             # its inside
W_SEAM = W_ROOF - 5.0          # the cap is everything above this plane, behind the bezel: 1 mm below the round edge
# the board: Waveshare ESP32-S3-CAM (its STEP model), as in case/orb-mini/tools/gen_mini.py
GAP_M = 4.8                    # microphone side to the roof's inside: room for the camera flex's spare length,
D_B = W_IN - GAP_M             # folded over the card slot
W_E = D_B - 1.6
W_USB = W_E - 1.62             # USB-C axis
# the board's USB edge: as far back as its corners go into the body's round back corners (0.4 mm clear), which
# leaves the socket's mouth 3 mm inside the back wall: the plug's overmould goes through the wall (9 mm in all) to
# reach it
_dy = math.sqrt((R_BACK - WS - 0.4 - 2.25) ** 2 - (18.5 - 2.25 - (XI - (R_BACK - WS))) ** 2)
TAU_U = (YI - (R_BACK - WS) + _dy + 2.25 - D_B * SP) / CP
TAU_F = TAU_U + 1.24           # the socket's mouth
TAU_M = TAU_U - 20.34          # microphones
BOSS_W = D_B + 1.8             # the mic bosses end here: a 2 mm foam ring squeezed to 1.8 between them and the PCB
HOLES = ((16.3, TAU_U - 2.2), (-16.3, TAU_U - 2.2))   # the two screws used; the far corners rest on the bezel
# base (world)
Z_FLOOR = FLOOR_T
Z_BAF_B = Z_FLOOR + 4.0        # baffle underside (sound chamber 4.0 tall)
Z_BAF = Z_BAF_B + 1.6
YS = 41.9                      # speaker axis
FL_B = Z_BAF + 0.6             # speaker flange underside, on a 1 mm gasket squeezed to 0.6
Z_SPK = FL_B + 15.0            # top of its lugs
LID_B = Z_SPK + 4.5            # lid underside (6 mm soft foam on the magnet, squeezed)
LID_T = LID_B + 2.0
ROOF_T = LID_B - 0.6           # box roof top (1 mm foam frame under the lid, squeezed to 0.6)
ROOF_U = ROOF_T - 1.6
Y_W0, Y_W1 = BK + 0.4, BK + 2.4   # the box's front wall leans with the screen: between these face planes
HATCH_X, Y_H0, Y_H1 = 17.2, YS - 16.5, YS + 16.5
COL_B = YI - 2.7               # the lid's three screw columns: at the back on the centre line, and one beside each
COL_FX, COL_FY = 17.7, Y_H0 - 0.8    # at the hatch's front corners, clear of the speaker's flange (0.24 mm from its
                               # corner) and 0.1 mm more than a D5 shaft in from the side walls, so that a screwdriver
                               # held straight up reaches the screws
PAD_T = 0.6                    # grooves for 4 mm strips of 1 mm silicone sheet (they stand 0.4 proud): strips, not
                               # one sheet, because a 4.6 mm groove bridges on the bed and a 39 x 60 mm recess does not
PAD_X, PAD_Y0, PAD_Y1, PAD_YS, PAD_XB = 19.0, 4.6, DEPTH - 1.6, 51.0, 9.0   # the strips' outer half width, front and
                               # back edges; the side strips end at PAD_YS, the back one is 2 x PAD_XB wide
SLOT_Y = tuple(YS - 17.5 + 5.0 * k for k in range(6))   # sound slots in each side, evenly spaced, the fin at
                               # the speaker's axis between the fourth and the fifth
SLOT_X = (-7.5, -2.5, 2.5, 7.5)                 # and in the back


def z_roof(y, w=None):
    """World z of the plane w (default the roof's outside) at y."""
    return ((W_ROOF if w is None else w) - y * SP) / CP


# the seam at the roof's inside: where the face plane y = BK meets it, board tau
_zd = (W_IN - BK * math.sin(math.radians(PHI - TILT))) / math.cos(math.radians(PHI - TILT))
TAU_S = dev2brd(BK, _zd)[0]
# the two screws that join cap and bezel: from below, along the board's normal, through the foot of a tab on the cap
# into a shelf on the bezel's block above it; a screwdriver reaches them through the hood's open underside, behind
# the back plate
# The foot and the shelf keep 1.6 mm of plastic beside the hole and the pilot, and the foot about 1.6 mm in front of
# its hole (it reaches forward to the seam). Behind the hole only 1.0 mm: the board's parts start just behind
# TAU_S + 4.4. The stem passes the board's edge (x 18.5) 0.1 mm off and the body's wall 0.15 mm off: 1.55 mm thick.
X_HS, T_HS = 16.0, TAU_S + 2.3
X_STEM = 18.6                               # the stem's inner face; the shelf stops 0.2 mm short of it
X_FOOT, T_FOOT = X_HS - 2.7, TAU_S + 4.4    # the foot's inner edge and back, which the shelf follows
W_FOOT0, W_FOOT1 = W_E - 6.55, W_E - 4.15   # the cap's foot
W_SH0 = W_FOOT1 + 0.1                       # the shelf's underside; its top is the block's

# ---------------------------------------------------------------- face frame
# tools: the seam's front half space, the half spaces in front of the box wall's two faces
box("SeamFrontBox", [-60, -60, -60], [60, BK, 120], "new_body", new="SeamFront")
box("FrontOfWallOuterBox", [-60, -60, -60], [60, Y_W0, 120], "new_body", new="FrontW0")
box("FrontOfWallInnerBox", [-60, -60, -60], [60, Y_W1, 120], "new_body", new="FrontW1")
# cuts in the bezel: the window, the glass pocket through to the back, the hollow behind the camera block
box("WindowBox", [-OX, -1.0, O0], [OX, GF + 0.1, O1], "new_body", new="Window")
c("solid.fillet", name="WindowCorners", body="Window", radius=2.0,
  edges=[[sx * OX, 0.3, z] for sx in (1, -1) for z in (O0, O1)])
box("PocketBox", [-XI, GF, P0], [XI, BK + 1, P1], "new_body", new="Pocket")
box("UpperBox", [-XI - 1, GF + 5.8, P1 - 0.05], [XI + 1, BK + 1, HEAD_H + 10], "new_body", new="Upper")
box("CamPocketBox", [-CAM_H, GF, CAM_Z - CAM_H], [CAM_H, GF + 6.0, CAM_Z + CAM_H], "new_body", new="CamPocket")
cone("LensHolePart", [0, GF + 0.05, CAM_Z], 1.7, 1.7 + (GF + 0.15) * math.tan(math.radians(40)), GF + 0.15,
     [0, -1, 0], "new_body", new="LensHole")
# a slot above the pocket for the flex, which leaves the head's top edge 0.4 mm in front of its back
box("FlexSlotBox", [-4.2, GF + 4.2, CAM_Z + CAM_H - 0.1], [4.2, GF + 6.0, FLEX_Z], "new_body", new="FlexSlot")
for s, n in ((1, "R"), (-1, "L")):
    for zr, m in ((CAM_Z - 2.6, "Low"), (CAM_Z + 2.6, "High")):
        box(f"CamRib{n}{m}", [s * CAM_H - (0.35 if s > 0 else 0), GF + 1.5, zr - 0.5],
            [s * CAM_H + (0.35 if s < 0 else 0), GF + 5.7, zr + 0.5], "new_body", new=f"CamRib{n}{m}")
CAM_RIBS = [f"CamRib{n}{m}" for n in "RL" for m in ("Low", "High")]
# Back plate: 2.4 mm, in the bezel's open back on the module's standoffs, four countersunk M2 x 5 into them; two
# crush ribs on each side edge hold it in the bezel
box("PlateBody", [-XI + 0.2, SO, -8], [XI - 0.2, BK, P1 - 0.25], "new_body", new="Plate")
for i, (x, z) in enumerate(STAND):
    cyl(f"PlateHole{i + 1}", [x, SO - 0.1, z], 1.1, BK - SO + 0.2, "Y", "cut", "Plate")
    cone(f"PlateSink{i + 1}", [x, BK + 0.01, z], 2.1, 1.1, 1.01, [0, -1, 0], "cut", "Plate")
    cone(f"PlateScrewHead{i + 1}", [x, BK, z], 1.9, 1.0, 0.9, [0, -1, 0], "new_body", new=f"PlateScrew{i + 1}")
    cyl(f"PlateScrewShank{i + 1}", [x, BK - 0.9, z], 0.8, 4.1, [0, -1, 0], "join", f"PlateScrew{i + 1}")
    cyl(f"StandoffThread{i + 1}", [x, BK - 5.2, z], 0.8, 5.3, "Y", "new_body", new=f"Thread{i + 1}")
for s, n in ((1, "R"), (-1, "L")):
    for zr, m in ((GZ - 10.0, "Low"), (GZ + 10.0, "High")):
        box(f"PlateRib{n}{m}", [min(s * (XI - 0.25), s * (XI + 0.15)), SO + 0.5, zr - 0.4],
            [max(s * (XI - 0.25), s * (XI + 0.15)), BK - 0.5, zr + 0.4], "join", "Plate")

# Stand-ins (face frame): the module, upside down
box("GlassPart", [-G, GF, Z_G0], [G, GF + 0.7, Z_G0 + 2 * G], "new_body", new="Glass")
box("LcmPart", [-17.0, GF + 0.7, GZ - 18.0], [17.0, GF + 4.4, GZ + 18.0], "new_body", new="LCM")
box("PcbPart", [-16.5, GF + 4.4, GZ - 15.15], [16.5, GF + 6.0, GZ + 17.85], "new_body", new="PCB")
box("PcbParts", [-9.0, GF + 6.0, GZ - 13.0], [9.0, GF + 7.0, GZ + 12.0], "new_body", new="PcbBack")
for i, (x, z) in enumerate(STAND):
    cyl(f"Standoff{i + 1}", [x, GF + 6.0, z], 2.0, 3.5, "Y", "new_body", new=f"Standoff{i + 1}")
    comb(f"StandoffTap{i + 1}", f"Standoff{i + 1}", [f"Thread{i + 1}"], "cut", keep=False)
box("FpcSocketPart", [-6.25, GF + 6.0, GZ + 13.35], [6.25, GF + 8.0, GZ + 17.85], "new_body", new="FpcSocket")
box("GhHeaderPart", [9.6, GF + 6.0, GZ - 9.0], [14.6, GF + 9.25, GZ + 10.0], "new_body", new="Header")
box("CameraPart", [-4.25, GF, CAM_Z - 4.25], [4.25, GF + 5.4, CAM_Z + 4.25], "new_body", new="Camera")
# 69 degree (diagonal, the module's data sheet) view cone from the lens's pupil, 0.8 mm behind its front, out to
# 12 mm in front of the face, and a 110 degree one that must hit the bezel (the control)
PUP = GF + 0.8
L_CONE = PUP + 12
cone("ViewConePart", [0, PUP, CAM_Z], 0.4, 0.4 + L_CONE * math.tan(math.radians(34.5)), L_CONE, [0, -1, 0], "new_body",
     new="ViewCone")
cone("ViewWidePart", [0, PUP, CAM_Z], 0.4, 0.4 + L_CONE * math.tan(math.radians(55.0)), L_CONE, [0, -1, 0], "new_body",
     new="ViewWide")
# the flat cable's last stretch, down into the module's connector, and the camera flex's first, up from the head
Y_CD = GF + 7.1
Z_CD = GZ + 17.85 + 5.0
box("CableDownPart", [-4.75, Y_CD - 0.1, GZ + 14.85], [4.75, Y_CD + 0.1, Z_CD], "new_body", new="CableDown")
box("FlexRisePart", [-3.0, GF + 4.9, CAM_Z + 4.25], [3.0, GF + 5.1, FLEX_Z - 0.4], "new_body", new="FlexRise")

FACE = ["SeamFront", "FrontW0", "FrontW1", "Window", "Pocket", "Upper", "CamPocket", "LensHole", "FlexSlot", "Plate",
        "Glass", "LCM", "PCB", "PcbBack", "FpcSocket", "Header", "Camera", "ViewCone", "ViewWide", "CableDown",
        "FlexRise"] + CAM_RIBS + [f"{b}{i + 1}" for i in range(4) for b in ("PlateScrew", "Standoff")]
move("Tilt", FACE, -TILT, [1, 0, 0], [0, 0, 0])

# ---------------------------------------------------------------- board frame
box("AboveRoofBox", [-60, -60, W_ROOF], [60, 140, 160], "new_body", new="AboveRoof")
box("AboveRoofInBox", [-60, -60, W_IN], [60, 140, 160], "new_body", new="AboveRoofIn")
box("AboveSeamBox", [-60, -60, W_SEAM], [60, 140, 160], "new_body", new="AboveSeam")
# USB-C: the opening for a straight plug (12 x 6.5 mm overmould): 13.2 x 7.6 with 2 mm corners, along the board
box("UsbSlotBox", [-6.6, TAU_F - 0.2, W_USB - 3.8], [6.6, TAU_F + 16, W_USB + 3.8], "new_body", new="UsbCut")
c("solid.fillet", name="UsbSlotRound", body="UsbCut", radius=2.0,
  edges=[[6.6, TAU_F + 5, W_USB + 3.8], [-6.6, TAU_F + 5, W_USB + 3.8], [6.6, TAU_F + 5, W_USB - 3.8],
         [-6.6, TAU_F + 5, W_USB - 3.8]])
CAP_ADD, CAP_CUT = [], []
for s, n in ((1, "R"), (-1, "L")):
    # microphones: a boss from the roof down to each one, a 2 mm hole through it; a 2 mm foam ring round the
    # microphone, between the PCB and the boss
    cyl(f"MicBoss{n}", [s * 16.7, TAU_M, BOSS_W], 3.4, W_IN - BOSS_W + 0.3, "Z", "new_body", new=f"MicBoss{n}")
    cyl(f"MicHole{n}", [s * 16.7, TAU_M, D_B + 1.0], 1.0, 12, "Z", "new_body", new=f"MicHole{n}")
    cyl(f"MicFoam{n}", [s * 16.7, TAU_M, D_B], 3.3, 1.8, "Z", "new_body", new=f"MicFoam{n}")
    cyl(f"MicFoamHole{n}", [s * 16.7, TAU_M, D_B - 0.1], 2.4, 2.0, "Z", "cut", f"MicFoam{n}")
    CAP_ADD += [f"MicBoss{n}"]
    CAP_CUT += [f"MicHole{n}"]
    # the cap's lips go 2.5 mm down inside the body's walls, one crush rib on each
    for k, (t0, t1) in enumerate(((TAU_S + 4.0, TAU_M - 5.0), (TAU_M + 5.0, TAU_U - 9.0))):
        nm = f"CapLip{n}{k + 1}"
        box(nm, [min(s * (XI - 1.55), s * (XI + 0.4)), t0, W_SEAM], [max(s * (XI - 1.55), s * (XI + 0.4)), t1, W_SEAM + 2.5],
            "new_body", new=nm)
        box(nm + "Down", [min(s * (XI - 1.55), s * (XI - 0.15)), t0, W_SEAM - 2.5],
            [max(s * (XI - 1.55), s * (XI - 0.15)), t1, W_SEAM + 0.01], "join", nm)
        box(nm + "Rib", [min(s * (XI - 0.2), s * (XI + 0.05)), (t0 + t1) / 2 - 0.3, W_SEAM - 2.2],
            [max(s * (XI - 0.2), s * (XI + 0.05)), (t0 + t1) / 2 + 0.3, W_SEAM - 0.3], "join", nm)
        CAP_ADD.append(nm)
    # the hood screws: a tab on the cap's front, flat against the seam, with a foot under the board's level; behind
    # the seam's plane a block on the bezel's wall, with a pilot, which is also what the board's far corner rests on
    # (its front grows out of the wall at 45 degrees: the bezel prints face down)
    nm = f"CapTab{n}"
    box(nm, [min(s * 18.9, s * (XI + 0.4)), TAU_S + 0.2, W_SEAM], [max(s * 18.9, s * (XI + 0.4)), TAU_S + 2.2, W_SEAM + 2.5],
        "new_body", new=nm)
    # the stem and the foot start in front of the seam and are cut back to it at the end: the cap prints standing on
    # the seam, so their front faces lie on the bed
    box(nm + "Stem", [min(s * X_STEM, s * (XI - 0.15)), TAU_S - 1.0, W_FOOT0], [max(s * X_STEM, s * (XI - 0.15)), TAU_S + 2.2, W_SEAM + 0.01],
        "join", nm)
    box(nm + "Foot", [min(s * X_FOOT, s * (XI - 0.15)), TAU_S - 1.0, W_FOOT0], [max(s * X_FOOT, s * (XI - 0.15)), T_FOOT, W_FOOT1],
        "join", nm)
    cyl(nm + "Hole", [s * X_HS, T_HS, W_FOOT0 - 0.1], 1.1, W_FOOT1 - W_FOOT0 + 0.2, "Z", "cut", nm)
    CAP_ADD.append(nm)
    box(f"Rest{n}", [min(s * 14.6, s * (XI + 0.3)), TAU_S - 10.4, W_E - 5.5], [max(s * 14.6, s * (XI + 0.3)), TAU_S + 0.5, W_E - 0.1],
        "new_body", new=f"Rest{n}")
    c("solid.chamfer", name=f"RestGusset{n}", body=f"Rest{n}", distance=5.8, edges=[[s * 14.6, TAU_S - 10.4, W_E - 3.0]])
    # the shelf: the block carried on back over the cap's foot, beside the cap's stem and under the board (it prints
    # straight up from the block's back), with the pilot
    box(f"Shelf{n}", [min(s * X_FOOT, s * (X_STEM - 0.2)), TAU_S - 2.0, W_SH0], [max(s * X_FOOT, s * (X_STEM - 0.2)), T_FOOT, W_E - 0.1],
        "new_body", new=f"Shelf{n}")
    cyl(f"ShelfPilot{n}", [s * X_HS, T_HS, W_SH0 - 0.05], 0.8, 3.8, "Z", "cut", f"Shelf{n}")
    cyl(f"HoodScrewHead{n}", [s * X_HS, T_HS, W_FOOT0 - 1.3], 1.9, 1.3, "Z", "new_body", new=f"HoodScrew{n}")
    cyl(f"HoodScrewShank{n}", [s * X_HS, T_HS, W_FOOT0 - 0.01], 0.8, 6.0, "Z", "join", f"HoodScrew{n}")
# the board's two bosses under the roof, at its USB side: square in section and turned 45 degrees, so that they print
# as they stand (the cap prints on its front end); two M2 x 6 from below
BOARD_SCREWS = []
for i, (hx, ht) in enumerate(HOLES):
    box(f"BoardBoss{i + 1}", [hx - 1.95, ht - 1.95, D_B], [hx + 1.95, ht + 1.95, W_IN + 0.3], "new_body", new=f"BoardBoss{i + 1}")
    move(f"BoardBossTurn{i + 1}", [f"BoardBoss{i + 1}"], 45, [0, 0, 1], [hx, ht, 0])
    cyl(f"BoardPilot{i + 1}", [hx, ht, D_B - 0.1], 0.8, GAP_M + 1.1, "Z", "new_body", new=f"BoardPilot{i + 1}")
    cyl(f"BoardScrewHead{i + 1}", [hx, ht, W_E - 1.3], 1.9, 1.3, "Z", "new_body", new=f"BoardScrew{i + 1}")
    cyl(f"BoardScrewShank{i + 1}", [hx, ht, W_E - 0.01], 0.8, 6.0, "Z", "join", f"BoardScrew{i + 1}")
    CAP_ADD.append(f"BoardBoss{i + 1}")
    CAP_CUT.append(f"BoardPilot{i + 1}")
    BOARD_SCREWS.append(f"BoardScrew{i + 1}")

# the board, as its STEP model measures
box("BoardPcb", [-18.5, TAU_U - 37.0, W_E], [18.5, TAU_U, D_B], "new_body", new="Board")
c("solid.fillet", name="BoardCorners", body="Board", radius=2.25,
  edges=[[18.5, TAU_U, D_B - 0.8], [-18.5, TAU_U, D_B - 0.8], [18.5, TAU_U - 37, D_B - 0.8], [-18.5, TAU_U - 37, D_B - 0.8]])
for i, (sx, st) in enumerate(((16.3, 2.2), (-16.3, 2.2), (16.3, 34.8), (-16.3, 34.8))):
    cyl(f"BoardHole{i + 1}", [sx, TAU_U - st, W_E - 0.1], 1.1, 1.8, "Z", "cut", "Board")


def brd(name, xb0, xb1, yb0, yb1, h, mic=False, new=None):
    """A part on the board from its STEP coordinates (x 0..37, y from the USB edge), h tall, on the microphone side
    or the other one."""
    lo = [xb0 - 18.5, TAU_U - yb1, D_B - 0.01 if mic else W_E - h]
    hi = [xb1 - 18.5, TAU_U - yb0, D_B + h if mic else W_E + 0.01]
    box(name, lo, hi, "new_body" if new else "join", None if new else "Board", new)


brd("BoardUsb", 14.03, 22.97, -1.24, 6.29, 3.25)
brd("BoardShL", 5.32, 11.68, 0.29, 5.34, 3.14)
brd("BoardShR", 25.32, 31.68, 0.29, 5.34, 3.14)
brd("BoardBat", 0.34, 4.54, 11.67, 19.32, 4.68)
brd("BoardSpk", 0.34, 4.54, 21.67, 29.32, 4.68)
brd("BoardLcdSocket", 31.91, 37.16, 11.9, 25.1, 2.0)
brd("BoardChips", 6.0, 31.0, 7.0, 31.0, 2.2)
brd("BoardAntenna", 6.0, 31.0, 31.0, 36.0, 1.3)
brd("BoardButtonL", 5.12, 9.77, 0.4, 3.4, 2.5, mic=True)
brd("BoardButtonR", 27.17, 31.82, 0.4, 3.4, 2.5, mic=True)
brd("BoardCamSocket", 10.4, 26.6, 8.23, 13.48, 2.0, mic=True)
brd("BoardCard", 10.65, 26.75, 19.21, 34.21, 1.85, mic=True)
brd("BoardRegs", 27.32, 36.72, 10.02, 12.52, 1.5, mic=True)
brd("BoardMicL", 0.47, 3.12, 18.59, 22.09, 0.98, mic=True)
brd("BoardMicR", 33.84, 36.49, 18.59, 22.09, 0.98, mic=True)
# the speaker lead's plug in its upright socket, and its first 3 mm of wire
brd("SpkPlugPart", 0.6, 4.3, 22.2, 28.8, 4.68 + 4.5, new="SpkPlug")
box("SpkPlugTrim", [-19, TAU_U - 30, W_E - 4.0], [-13, TAU_U - 21, W_E + 1], "cut", "SpkPlug")
# a USB-C plug with the largest overmould the standard allows (12.35 x 6.5), 30 mm long with its strain relief
box("UsbPlugPart", [-6.175, TAU_F + 0.3, W_USB - 3.25], [6.175, TAU_F + 30.3, W_USB + 3.25], "new_body", new="UsbPlug")
c("solid.fillet", name="UsbPlugRound", body="UsbPlug", radius=1.5,
  edges=[[6.175, TAU_F + 15, W_USB + 3.25], [-6.175, TAU_F + 15, W_USB + 3.25], [6.175, TAU_F + 15, W_USB - 3.25],
         [-6.175, TAU_F + 15, W_USB - 3.25]])
# the camera's flex (6 wide, 62 mm from the head to its end): from the top of its rise back over the board's front
# edge, then three layers over the card slot (the spare length, folded once back and once forth) and into the socket
T_H, W_H = dev2brd(GF + 5.0, FLEX_Z - 0.4)
T_S = TAU_U - 13.48            # the socket's mouth
T_A, T_B = TAU_U - 33.0, TAU_U - 21.5         # the two folds
W_L1, W_L2, W_L3 = D_B + 2.1, D_B + 3.2, D_B + 4.3    # folds of 0.55 mm radius
box("FlexTop", [-3.0, T_H - 0.1, W_L3 - 0.1], [3.0, T_B, W_L3 + 0.1], "new_body", new="Flex")
box("FlexMid", [-3.0, T_A, W_L2 - 0.1], [3.0, T_B, W_L2 + 0.1], "new_body", new="FlexMid")
box("FlexLow", [-3.0, T_A, W_L1 - 0.1], [3.0, T_S + 3.0, W_L1 + 0.1], "new_body", new="FlexLow")
FLEX_LEN = (FLEX_Z - 0.4 - CAM_Z - 4.25) + abs(W_H - W_L3) + (T_B - T_H) + math.pi * 0.55 + (T_B - T_A) + \
    math.pi * 0.55 + (T_S + 3.0 - T_A)
# the display's 18-pin flat cable (9.5 wide), from the board: out of the socket at the right edge, folded flat
# against itself, back under the board to the middle, a 45 degree fold toward the front and on to the board's front
# edge
T_CC = TAU_U - 18.5            # the socket's middle
W_CA = W_E - 2.9               # it runs here, under the chips (2.2 tall)
T_CF = TAU_U - 37.0 - 2.0      # and ends here, in front of the board
box("CableIn", [15.5, T_CC - 4.75, W_E - 1.1], [19.9, T_CC + 4.75, W_E - 0.9], "new_body", new="CableIn")
box("CableFold", [19.7, T_CC - 4.75, W_CA - 0.1], [19.9, T_CC + 4.75, W_E - 0.9], "join", "CableIn")
box("CableAcross", [-4.75, T_CC - 4.75, W_CA - 0.1], [19.9, T_CC + 4.75, W_CA + 0.1], "new_body", new="CableAcross")
box("CableForward", [-4.75, T_CF, W_CA - 0.1], [4.75, T_CC + 4.75, W_CA + 0.1], "join", "CableAcross")
CABLE_BRD = 4.4 + 2.0 + (19.9 + 4.75) + (T_CC + 4.75 - T_CF)

BOARD = ["AboveRoof", "AboveRoofIn", "AboveSeam", "UsbCut", "Board", "SpkPlug", "UsbPlug", "Flex", "FlexMid", "FlexLow",
         "CableIn", "CableAcross", "MicFoamR", "MicFoamL", "RestR", "RestL", "HoodScrewR", "HoodScrewL", "ShelfR", "ShelfL"] + \
    CAP_ADD + CAP_CUT + BOARD_SCREWS
move("BoardTilt", BOARD, -PHI, [1, 0, 0], [0, 0, 0])

# ---------------------------------------------------------------- world frame
# the outside, as the chosen concept: a block cut by the leaning face and the falling roof, round back corners, round
# roof edges all the way round the back, a rounded face edge
box("OuterBlock", [-W2, -40, 0], [W2, DEPTH, 90], "new_body", new="Outer")
box("FaceToolBox", [-60, -140, -60], [60, 0, 160], "new_body", new="FaceTool")
move("FaceToolTilt", ["FaceTool"], -TILT, [1, 0, 0], [0, 0, 0])
comb("FaceCut", "Outer", ["FaceTool"], "cut", keep=False)
comb("RoofCut", "Outer", ["AboveRoof"], "cut", keep=False)
c("solid.fillet", name="BackCorners", body="Outer", radius=R_BACK, edges=[[W2, DEPTH, 10], [-W2, DEPTH, 10]])
c("solid.fillet", name="RoofEdges", body="Outer", radius=R_TOP, edges=[[W2, 40, z_roof(40)], [-W2, 40, z_roof(40)]])
c("solid.fillet", name="FaceEdges", body="Outer", radius=1.2,
  edges=[[0, TOP[0], TOP[1]], [W2, *dev2world(0, 25)], [-W2, *dev2world(0, 25)]])
# the inside: the same shape, a wall in from it
box("CavBlock", [-XI, -40, Z_FLOOR], [XI, YI, 90], "new_body", new="Cav")
comb("CavRoof", "Cav", ["AboveRoofIn"], "cut", keep=False)
c("solid.fillet", name="CavCorners", body="Cav", radius=R_BACK - WS, edges=[[XI, YI, 20], [-XI, YI, 20]])
c("solid.fillet", name="CavRoofEdges", body="Cav", radius=R_TOP - WS,
  edges=[[XI, 40, z_roof(40, W_IN)], [-XI, 40, z_roof(40, W_IN)]])

# split: the bezel in front of the seam, the cap above the roof seam, the body below it
copy("ShellCopy", "Outer", "Shell")
comb("ShellFront", "Shell", ["SeamFront"], "intersect", keep=True)
comb("RearCut", "Outer", ["SeamFront"], "cut", keep=True)
copy("RearCopy", "Outer", "RearSolid")
copy("CapCopy", "Outer", "Cap")
comb("CapAbove", "Cap", ["AboveSeam"], "intersect", keep=True)
comb("BaseBelow", "Outer", ["AboveSeam"], "cut", keep=False)
c("body.rename", bodies=["Outer"], name="Base")
comb("CapHollow", "Cap", ["Cav"], "cut", keep=True)
comb("BaseHollow", "Base", ["Cav"], "cut", keep=True)

# ---- the bezel
comb("ShellWindow", "Shell", ["Window", "Pocket", "CamPocket", "LensHole", "FlexSlot"], "cut", keep=False)
comb("UpperInCav", "Upper", ["Cav"], "intersect", keep=True)
comb("ShellUpper", "Shell", ["Upper"], "cut", keep=False)
comb("ShellRibs", "Shell", CAM_RIBS, "join", keep=False)
# its underside is open behind the front wall's foot: the body's floor reaches forward under the module
box("TongueClear", [-XI, 3.4, -1], [XI, 60, Z_FLOOR + 0.2], "cut", "Shell")
for n in "RL":
    comb(f"RestInShell{n}", f"Rest{n}", ["SeamFront"], "intersect", keep=True)
comb("ShellRests", "Shell", ["RestR", "RestL"], "join", keep=False)
comb("ShellShelves", "Shell", ["ShelfR", "ShelfL"], "join", keep=False)
# the back plate: cut level under it
box("PlateUnder", [-60, -60, -60], [60, 60, Z_FLOOR + 0.3], "cut", "Plate")
for s, n in ((1, "R"), (-1, "L")):   # 0.5 mm of room round the front lid screws' heads, which sit under the plate's back
    cyl(f"PlateHeadRelief{n}", [s * COL_FX, COL_FY, LID_T - 0.1], 1.9 + 0.5, 1.3 + 0.6, "Z", "cut", "Plate")

# ---- the body
# box wall, baffle and roof as one block behind the wall's outer face, then the chamber and the box cut out of it
box("InnerBlock", [-60, -60, 0], [60, 90, ROOF_T], "new_body", new="Inner")
comb("InnerBehindWall", "Inner", ["FrontW0"], "cut", keep=True)
comb("InnerInBody", "Inner", ["RearSolid"], "intersect", keep=True)
box("ChamberBox", [-60, -60, Z_FLOOR], [60, 90, Z_BAF_B], "new_body", new="Chamber")
box("BoxVoidBox", [-60, -60, Z_BAF], [60, 90, ROOF_U], "new_body", new="BoxVoid")


def roof_cut(name, body, edge, z_edge, side):
    """Cut everything above a 45-degree plane through a hatch edge at height z_edge, falling away from the hatch:
    side is 'x+', 'x-', 'y+' or 'y-'."""
    if side[0] == "x":
        s = 1 if side[1] == "+" else -1
        box(name, [min(s * edge, s * (edge + 100)), -60, z_edge], [max(s * edge, s * (edge + 100)), 120, z_edge + 100],
            "new_body", new=name)
        move(name + "Turn", [name], s * 45, [0, 1, 0], [s * edge, 0, z_edge])
    else:
        s = 1 if side[1] == "+" else -1
        box(name, [-60, min(edge, edge + s * 100), z_edge], [60, max(edge, edge + s * 100), z_edge + 100],
            "new_body", new=name)
        move(name + "Turn", [name], -s * 45, [1, 0, 0], [0, edge, z_edge])
    comb(name + "Cut", body, [name], "cut", keep=False)


roof_cut("RoofUnderR", "BoxVoid", HATCH_X, ROOF_U, "x+")
roof_cut("RoofUnderL", "BoxVoid", HATCH_X, ROOF_U, "x-")
roof_cut("RoofUnderB", "BoxVoid", Y_H1, ROOF_U, "y+")
for nm in ("Chamber", "BoxVoid"):
    comb(nm + "BehindWall", nm, ["FrontW1"], "cut", keep=True)
    comb(nm + "InCav", nm, ["Cav"], "intersect", keep=True)
comb("InnerHollow", "Inner", ["Chamber", "BoxVoid"], "cut", keep=False)
cyl("SpeakerHole", [0, YS, Z_BAF_B - 0.1], 14.75, Z_BAF - Z_BAF_B + 0.2, "Z", "cut", "Inner")
box("HatchBox", [-HATCH_X, Y_H0, ROOF_U - 0.5], [HATCH_X, Y_H1, ROOF_T + 0.5], "cut", "Inner")
comb("InnerJoin", "Base", ["Inner"], "join", keep=False)
# in the chamber: eight fins under the baffle (they carry its bridges while printing), a deflector cone, four bosses
# for the speaker's screws; in the box two columns for the lid's screws
FINS = []
for i, a in enumerate((0.0, 45.0, -45.0, 90.0, -90.0, 140.0, -140.0, 180.0)):
    nm = f"Fin{i + 1}"
    box(nm, [-0.8, YS + 15.2, Z_FLOOR - 0.05], [0.8, YS + 60, Z_BAF_B + 0.05], "new_body", new=nm)
    if a:
        move(nm + "Turn", [nm], -a, [0, 0, 1], [0, YS, 0])
    FINS.append(nm)
cone("Deflector", [0, YS, Z_FLOOR - 0.05], 5.0, 0.8, 2.6, "Z", "new_body", new="Deflector")
# the chamber's front, between the box wall and the speaker's opening, is solid too (the slots are behind and beside it)
box("ChamberFill", [-15.0, 0, Z_FLOOR - 0.05], [15.0, YS - 15.5, Z_BAF_B + 0.05], "new_body", new="ChamberFill")
BOSSES = []
for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    cyl(f"SpkBoss{i + 1}", [sx * 12.25, YS + sy * 12.25, Z_FLOOR - 0.05], 3.2, Z_BAF_B - Z_FLOOR + 0.1, "Z", "new_body",
        new=f"SpkBoss{i + 1}")
    BOSSES.append(f"SpkBoss{i + 1}")
cyl("ColumnB", [0, COL_B, Z_BAF - 0.05], 2.4, ROOF_T - Z_BAF + 0.04, "Z", "new_body", new="ColumnB")
cyl("ColumnR", [COL_FX, COL_FY, Z_BAF - 0.05], 1.9, ROOF_T - Z_BAF + 0.04, "Z", "new_body", new="ColumnR")
cyl("ColumnL", [-COL_FX, COL_FY, Z_BAF - 0.05], 1.9, ROOF_T - Z_BAF + 0.04, "Z", "new_body", new="ColumnL")
INSIDE = FINS + ["Deflector", "ChamberFill", "ColumnB", "ColumnR", "ColumnL"] + BOSSES
for nm in INSIDE:
    comb(nm + "Trim", nm, ["RearSolid"], "intersect", keep=True)
comb("FinsBehindWall", "Fin8", ["FrontW1"], "cut", keep=True)
comb("FillBehindWall", "ChamberFill", ["FrontW1"], "cut", keep=True)
comb("InsideJoin", "Base", INSIDE, "join", keep=False)
for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    cyl(f"SpkPilot{i + 1}", [sx * 12.25, YS + sy * 12.25, Z_BAF + 0.1], 0.8, 6.0, [0, 0, -1], "cut", "Base")
    cyl(f"SpkScrewHead{i + 1}", [sx * 12.25, YS + sy * 12.25, FL_B + 1.7], 1.9, 1.3, "Z", "new_body", new=f"SpkScrew{i + 1}")
    cyl(f"SpkScrewShank{i + 1}", [sx * 12.25, YS + sy * 12.25, FL_B + 1.71], 0.8, 6.0, [0, 0, -1], "join", f"SpkScrew{i + 1}")
cyl("LidPilot", [0, COL_B, ROOF_T + 0.1], 0.8, 8.1, [0, 0, -1], "cut", "Base")
for s, n in ((1, "R"), (-1, "L")):                # two M2 x 8 pan heads at the front
    cyl(f"LidPilot{n}", [s * COL_FX, COL_FY, ROOF_T + 0.1], 0.8, 8.1, [0, 0, -1], "cut", "Base")
    cyl(f"LidScrewHead{n}", [s * COL_FX, COL_FY, LID_T], 1.9, 1.3, "Z", "new_body", new=f"LidScrew{n}")
    cyl(f"LidScrewShank{n}", [s * COL_FX, COL_FY, LID_T + 0.01], 0.8, 8.0, [0, 0, -1], "join", f"LidScrew{n}")
cone("LidScrewHead", [0, COL_B, LID_T], 1.9, 1.0, 0.9, [0, 0, -1], "new_body", new="LidScrew")   # countersunk M2 x 8
cyl("LidScrewShank", [0, COL_B, LID_T - 0.89], 0.8, 7.1, [0, 0, -1], "join", "LidScrew")
# the floor reaches forward under the bezel (a tongue inside its walls, a crush rib on each side)
box("TongueBox", [-XI + 0.3, 3.6, 0], [XI - 0.3, 40, Z_FLOOR], "new_body", new="Tongue")
comb("TongueFront", "Tongue", ["SeamFront"], "intersect", keep=True)
for s, n in ((1, "R"), (-1, "L")):
    box(f"TongueRib{n}", [min(s * (XI - 0.35), s * (XI + 0.15)), 8.0, 0.3], [max(s * (XI - 0.35), s * (XI + 0.15)), 8.6, Z_FLOOR],
        "join", "Tongue")
comb("TongueJoin", "Base", ["Tongue"], "join", keep=False)
# the foot: shallow grooves for the four silicone strips
PAD_STRIPS = (("PadL", -PAD_X, PAD_Y0, -PAD_X + 4.0, PAD_YS), ("PadR", PAD_X - 4.0, PAD_Y0, PAD_X, PAD_YS),
              ("PadF", -PAD_X + 4.0, PAD_Y0, PAD_X - 4.0, PAD_Y0 + 4.0), ("PadB", -PAD_XB, PAD_Y1 - 4.0, PAD_XB, PAD_Y1))
for nm, x0, y0, x1, y1 in PAD_STRIPS:
    box(nm, [x0 - 0.3, y0 - 0.3, -1], [x1 + 0.3, y1 + 0.3, PAD_T], "cut", "Base")
# sound slots: 3.0 x 3.4, six low in each side and four in the back
SLOT_R = 1.5
Z_SLOT_LO, Z_SLOT_HI = Z_FLOOR + 0.3 + SLOT_R, Z_BAF_B - 0.3 - SLOT_R
slot_names = []
for y in SLOT_Y:
    for s in (1, -1):
        nm = f"Slot{len(slot_names) + 1}"
        box(nm, [min(s * 17, s * 27), y - SLOT_R, Z_SLOT_LO], [max(s * 17, s * 27), y + SLOT_R, Z_SLOT_HI], "new_body", new=nm)
        cyl(nm + "Lo", [min(s * 17, s * 27), y, Z_SLOT_LO], SLOT_R, 10, "X", "join", nm)
        cyl(nm + "Hi", [min(s * 17, s * 27), y, Z_SLOT_HI], SLOT_R, 10, "X", "join", nm)
        slot_names.append(nm)
for x in SLOT_X:
    nm = f"Slot{len(slot_names) + 1}"
    box(nm, [x - SLOT_R, YI - 3, Z_SLOT_LO], [x + SLOT_R, DEPTH + 3, Z_SLOT_HI], "new_body", new=nm)
    cyl(nm + "Lo", [x, YI - 3, Z_SLOT_LO], SLOT_R, WB + 6, "Y", "join", nm)
    cyl(nm + "Hi", [x, YI - 3, Z_SLOT_HI], SLOT_R, WB + 6, "Y", "join", nm)
    slot_names.append(nm)
comb("SoundSlots", "Base", slot_names, "cut", keep=False)

# ---- the cap
for n in "RL":
    comb(f"CapTabSeam{n}", f"CapTab{n}", ["SeamFront"], "cut", keep=True)
comb("CapAdd", "Cap", CAP_ADD, "join", keep=False)
comb("CapCut", "Cap", CAP_CUT, "cut", keep=False)
comb("UsbSlotBase", "Base", ["UsbCut"], "cut", keep=False)

# ---- the lid: closes the box on a 1 mm foam frame; three M2 x 8 screws (the back one countersunk, under the plug)
box("LidPlate", [-XI + 0.3, 0, LID_B], [XI - 0.3, YI - 0.3, LID_T], "new_body", new="Lid")
comb("LidFront", "Lid", ["FrontW0"], "cut", keep=False)
c("solid.fillet", name="LidCorners", body="Lid", radius=R_BACK - WS - 0.3,
  edges=[[XI - 0.3, YI - 0.3, (LID_B + LID_T) / 2], [-XI + 0.3, YI - 0.3, (LID_B + LID_T) / 2]])
cyl("LidHole", [0, COL_B, LID_B - 0.1], 1.2, 2.2, "Z", "cut", "Lid")
cone("LidSink", [0, COL_B, LID_T + 0.01], 2.1, 1.1, 1.01, [0, 0, -1], "cut", "Lid")
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"LidHole{n}", [s * COL_FX, COL_FY, LID_B - 0.1], 1.2, 2.2, "Z", "cut", "Lid")
# the speaker's lead goes down through a hole in the lid, close round it
X_HOLE, Y_HOLE = -12.5, 36.0
LEAD_R = 0.8                   # two wires, D1.6 together
cyl("LeadHole", [X_HOLE, Y_HOLE, LID_B - 0.1], LEAD_R + 0.1, LID_T - LID_B + 0.2, "Z", "cut", "Lid")

# Stand-ins (world): Visaton BF 32 on a 1 mm gasket (0.6 squeezed): flange 32 x 32 x 1.7, body 11 behind the flange,
# lugs to 15
box("SpkFlange", [-16, YS - 16, FL_B], [16, YS + 16, FL_B + 1.7], "new_body", new="Speaker")
cyl("SpkFrame", [0, YS, FL_B + 1.7 - 0.01], 13.5, 6.0, "Z", "join", "Speaker")
cyl("SpkMagnet", [0, YS, FL_B + 7.69], 8.5, 5.01, "Z", "join", "Speaker")
box("SpkLugs", [-6, YS - 2, FL_B + 12.6], [6, YS + 2, FL_B + 15.0], "join", "Speaker")
cyl("SpkCone", [0, YS, FL_B - 1.2], 14.5, 1.21, "Z", "join", "Speaker")
for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    cyl(f"SpkFlangeHole{i + 1}", [sx * 12.25, YS + sy * 12.25, FL_B - 0.1], 1.1, 1.9, "Z", "cut", "Speaker")
# the flat cable between the board's front edge and the module's connector, and its spare length: a flat stack on
# the lid under the board; the camera flex between its rise and the board
P_A = brd2world(T_CF, W_CA)
P_B = dev2world(Y_CD, Z_CD)
CABLE_MID = bar("CableLink", P_A, P_B, 9.5, 0.2, "CableLink")
PACK_N, PACK_L = 5, 27.0       # the stack: PACK_N layers PACK_L long
box("CablePack", [-4.75, YS - 9.0, LID_T + 0.3], [4.75, YS - 9.0 + PACK_L, LID_T + 2.8], "new_body", new="CablePack")
CABLE_LEN = CABLE_BRD + CABLE_MID + (Z_CD - GZ - 14.85) + PACK_N * PACK_L
FLEX_MID = bar("FlexLink", dev2world(GF + 5.0, FLEX_Z - 0.4), brd2world(T_H, W_L3), 6.0, 0.2, "FlexLink")

# the speaker's lead (D1.6): out of the plug, down onto the lid, a loop of spare length on the lid beside the flat
# cable's stack, down through the lid's hole and over the magnet to the lugs. LEAD_LEN is the wire from the plug to
# the lugs; LEAD_MIN the shortest way it could take: the rest lets the hood be held up while the lead is plugged
X_LEAD, T_LEAD, W_PLUG = -16.05, TAU_U - 25.5, W_E - 9.18
_p1 = brd2world(T_LEAD, W_PLUG)
Z_LOOP = LID_T + LEAD_R + 0.15
LEAD_PTS = [[X_LEAD, *_p1], [X_LEAD, _p1[0] - 0.6, Z_LOOP], [X_LEAD, 52.0, Z_LOOP], [-9.0, 52.0, Z_LOOP],
            [-9.0, Y_HOLE, Z_LOOP], [X_HOLE, Y_HOLE, Z_LOOP], [X_HOLE, Y_HOLE, LID_B - 3.0],
            [-6.0 - LEAD_R - 0.05, YS, FL_B + 13.8]]
for i in range(len(LEAD_PTS) - 1):
    a, b = LEAD_PTS[i], LEAD_PTS[i + 1]
    d = [b[k] - a[k] for k in range(3)]
    n = math.sqrt(sum(v * v for v in d))
    cyl(f"SpkLeadRun{i + 1}", a, LEAD_R, n, [round(v / n, 6) for v in d], "new_body", new="SpkLead" if i == 0 else f"SpkLead{i + 1}")
    if i:
        c("solid.sphere", name=f"SpkLeadBend{i}", center=r4(a), radius=LEAD_R + 0.03, operation="new_body", body_name=f"SpkLeadB{i}")
        comb(f"SpkLeadBendJoin{i}", "SpkLead", [f"SpkLeadB{i}"], "join", keep=False)
        comb(f"SpkLeadJoin{i}", "SpkLead", [f"SpkLead{i + 1}"], "join", keep=False)


def _dist(a, b):
    return math.sqrt(sum((a[k] - b[k]) ** 2 for k in range(3)))


LEAD_LEN = 3.0 + sum(_dist(LEAD_PTS[i], LEAD_PTS[i + 1]) for i in range(len(LEAD_PTS) - 1))   # + 3 mm in the plug
LEAD_MIN = 3.0 + _dist(LEAD_PTS[0], LEAD_PTS[1]) + _dist(LEAD_PTS[1], LEAD_PTS[5]) + (Z_LOOP - LID_B) + \
    _dist([X_HOLE, Y_HOLE, LID_B], LEAD_PTS[-1])

PRINTED = ["Shell", "Plate", "Base", "Cap", "Lid"]
DISPLAY = ["Glass", "LCM", "PCB", "PcbBack", "Standoff1", "Standoff2", "Standoff3", "Standoff4", "Header", "FpcSocket"]
PLATE_SCREWS = [f"PlateScrew{i + 1}" for i in range(4)]
SPK_SCREWS = [f"SpkScrew{i + 1}" for i in range(4)]
SCREWS = PLATE_SCREWS + SPK_SCREWS + BOARD_SCREWS + ["LidScrew", "LidScrewR", "LidScrewL", "HoodScrewR", "HoodScrewL"]
CABLES = ["CableIn", "CableAcross", "CableLink", "CableDown", "CablePack", "FlexRise", "FlexLink", "Flex", "FlexMid",
          "FlexLow", "SpkLead"]
BOUGHT = DISPLAY + ["Camera", "Board", "SpkPlug", "MicFoamR", "MicFoamL", "UsbPlug", "Speaker"] + SCREWS

if __name__ == "__main__":
    with open(os.path.join(OUT, "cube.json"), "w") as f:
        json.dump({"commands": cmds}, f, indent=1)
    print(f"{len(cmds)} commands; face {HEAD_H:.1f} long, top edge at y {TOP[0]:.2f}, z {TOP[1]:.2f}; back top z "
          f"{z_roof(DEPTH):.2f}; D_B = {D_B:.2f}, TAU_U = {TAU_U:.2f}, TAU_S = {TAU_S:.2f}, USB axis at the back wall z "
          f"{brd2world(TAU_F, W_USB)[1]:.1f}; cable {CABLE_LEN:.0f} mm, flex {FLEX_LEN:.0f} mm, speaker lead {LEAD_LEN:.1f} mm "
          f"(shortest {LEAD_MIN:.1f}); flat cable spare {PACK_N * PACK_L + 200.0 - CABLE_LEN:.1f} mm")
