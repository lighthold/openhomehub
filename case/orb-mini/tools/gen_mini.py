# Generates the SolidCraft command script for the Orb Mini case: an 80 mm ball cut low so it stands on its own flat
# rear-biased foot (no puck, no plate), round the Waveshare 1.85inch Touch LCD Module, a Waveshare ESP32-S3-CAM board,
# a camera stand-in and a Visaton BF 32 firing down into the base.
# The long flex only defines the mechanical envelope. See MINIS.md for the conflicting power pins.
#
# Why it is laid out this way: the face leans back 20 degrees and takes the ball's front, so the 37 mm board cannot
# lie level under the top. It lies at 45 degrees under the upper back instead, microphone side out: both microphones
# sit 9 mm under the shell (two straight holes), and the board's own USB-C socket points down and back through a
# tunnel in the back wall. At 20 degrees the glass comes down to 2.6 mm above the desk, so the bezel has no floor
# behind its lower rim: the dome's foot reaches forward under the display instead, and two tabs on the bezel are
# screwed to it from below. Nothing is loose: the weight is the printed plastic and the parts, and everything in front
# of the speaker box and under the display's back is printed solid.
#
# Three frames, all with the ball's centre as origin and x to the right seen from the front:
#   device: y back from the screen, z up the screen (the face is the plane y = -F); turned by -TILT about x into
#   world:  y back, z up, the desk at z = -ZF;
#   board:  y ("tau") down the board toward its USB-C edge, z ("w") out through its microphone side; turned by -PHI
#           about x into the world.
#
# Usage: python3 gen_mini.py [out_dir]   writes out_dir/mini.json (the model, the stand-ins for the bought parts and
# the cables). Build it with
#   solidcraft-cli run out_dir/mini.json --save out_dir/mini.sc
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


def copy(name, body, new):
    c("solid.move", name=name, bodies=[body], copy=True, translate=[0, 0, 0], body_name=new)


# ---------------------------------------------------------------- numbers
R, WALL = 40.0, 1.8            # ball radius, shell. 80 mm is the smallest ball the board fits (see D_B)
RI = R - WALL
TILT = 20.0                    # the face leans back. At 15 degrees the face circle, which is as small as the glass
                               # and the camera allow, would run 1.6 mm into the foot. At 20 it clears the foot plane by 1 mm.
S_, C_ = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
R_FOOT = 30.3                  # radius of the unreinforced sphere at the desk
ZF = math.sqrt(R * R - R_FOOT * R_FOOT)   # the desk is z = -ZF
# Waveshare 1.85inch Touch LCD Module (drawing 1_85inch_touch_lcd_module.pdf and its STEP): glass D55 x 0.7, the
# display under it to 3.2 behind the glass's front, PCB (D48.5) 3.5 to 5.1, three M2 standoffs (D4) to 9.1 at
# (0, 20.94) and (+-14.85, -14.91) from the centre, the 18-pin FPC connector on the right (x 16.0 to 21.4, 12.3
# long, 5.1 to 7.1) with its cable leaving to the right, a 15-pin GH1.25 header on the left to 9.35 (not used)
GLASS_R, PCB_R = 27.5, 24.3
STAND = ((0.0, 20.94), (14.85, -14.91), (-14.85, -14.91))
CAM_H = 4.4                    # half the camera pocket (8.5 mm head)
LIP = 1.2                      # lip in front of the glass (the Orb's 1.2)
SEAT = GLASS_R + 0.25          # glass seat radius; the cavity behind it has the same radius
OPEN = GLASS_R - 1.5           # opening: the lip covers 1.5 mm of the glass's black border (the picture is D45.7)
# the smallest flat face that holds the glass seat and, above it, the camera pocket (1.75 mm of plastic below the
# seat, 1 mm between the seat and the pocket, 1.4 mm above the pocket)
_low = SEAT + 1.75
ZL = GLASS_R + 1.0 + CAM_H     # lens axis above the glass's centre
_pz = ZL + CAM_H + 1.4
DZ = (CAM_H ** 2 + _pz ** 2 - _low ** 2) / (2 * (_pz + _low))   # the glass's centre sits DZ below the face's
RF = DZ + _low                 # face circle radius
ZC = ZL - DZ                   # lens axis, device z
F = math.sqrt(R * R - RF * RF)  # the face is the plane y = -F
GF = -F + LIP                  # glass front
S = GF + 9.1 - 0.2             # seam: the bezel's back face, 0.2 in front of the standoff ends (the ring's preload)
RING_OUT, RING_RIM, RING_T = 27.5, 25.3, 2.6   # the clamp: a disc on the three standoffs with a rim round the display's
                               # PCB, as far out as the glass's cavity lets it go: printed weight at the front
RING_LOW = 18.3                # it is cut off straight this far below the glass's centre, above the bezel's tabs
EAR_R, EAR_A = 30.0, (30.0, 150.0, 198.0)     # its three screws: where there is room between the glass and the spigot,
                                              # clear of the flat cable on the right
SPIG_O = math.sqrt(RI * RI - S * S) - 0.3     # spigot ring round the seam, inside the dome's wall
SPIG_I = SPIG_O - 1.6
Y_REL, Z_REL0, Z_REL1 = GF + 5.48, 22.5, 34.2   # relief in the bezel's back for the camera's flex
# the board: Waveshare ESP32-S3-CAM (its STEP model): PCB 37 x 37 x 1.6, holes on 32.6; microphone side: two
# microphones 33.4 apart and 20.3 from the USB edge (1 tall), camera socket 8.2 to 13.5 from that edge (2.0), card
# slot (1.85), two buttons at the USB edge (2.5); other side: USB-C in the middle of the edge (3.25 tall, 1.24
# proud), two 4-pin sockets beside it (3.14), two upright 2-pin sockets at the left edge (4.7; the speaker's is
# 21.7 to 29.3 from the USB edge), the 18-pin display socket at the right edge (2.0), its cable leaving sideways
PHI = 45.0                     # the board's tilt: its microphone side faces up and back
D_B = 25.4                     # microphone side of the PCB, from the ball's centre: its lower corners are then
                               # 0.8 mm inside the shell, which is what fixes the ball at 80 mm
S_B = 1.5                      # the board's centre, down its slope from the foot of the normal (clears the camera)
TAU_U = S_B + 18.5             # its USB edge
W_E = D_B - 1.6                # its other face
W_USB = W_E - 1.62             # USB-C axis
TAU_M = TAU_U - 20.34          # microphones
BOSS_W = D_B + 1.8             # the mic bosses end here: a 2 mm foam ring squeezed to 1.8 between them and the PCB
HOLES = ((16.3, TAU_U - 2.2), (-16.3, TAU_U - 2.2))   # the two screws used, at the USB side; the far corners rest on
                               # two struts on the bezel's back (a post from the lid under them would not print with it)
# base and speaker box (world)
FLOOR_T = 3.4                  # floor under the sound chamber
Z_FLOOR = -ZF + FLOOR_T        # its top
Z_TONGUE = -ZF + 2.4           # top of the floor where it reaches forward under the display (the tongue)
Y_T = -27.7                    # the tongue's front edge: in front of it the bezel's own lower rim (1.6 mm under the
                               # glass's cavity at its thinnest) comes down to the desk plane
Z_BAF_B = Z_FLOOR + 3.65       # baffle underside (sound chamber 3.65 tall)
Z_BAF = Z_BAF_B + 1.6          # baffle top
YS = 7.65                      # speaker axis (world y): its flange 0.25 mm behind the front wall's notch on the way in
Y_CH = -9.0                    # the chamber's front; in front of it the base is solid up to the display's back
FL_B = Z_BAF + 0.6             # speaker flange underside, on a 1 mm gasket squeezed to 0.6
Z_SPK = FL_B + 15.0            # top of its lugs
LID_B = Z_SPK + 1.5            # lid underside (3 mm soft foam on the magnet, squeezed by half). Higher, the lid
                               # would not pass under the board's USB-C socket on its way in
LID_T = LID_B + 2.8             # 0.4 mm under the board's sockets at its back edge
ROOF_T = LID_B - 0.6           # box roof top (1 mm foam frame under the lid, squeezed to 0.6)
ROOF_U = ROOF_T - 1.6
# planes parallel to the screen, by their distance n.p in front of the ball's centre: the solid base and the lid's
# panel start 0.4 mm behind the flat cable on the display's back; the panel is 1.8 mm, then 0.3 mm of squeezed foam,
# then the box's front wall (1.6 mm), which leans with the screen
N_FILL = -S - RING_T - 0.6 - 0.1 - 0.4
N_P1 = N_FILL
N_P0 = N_P1 - 1.8
N_WO = N_P0 - 0.3
N_WI = N_WO - 1.6
ROOF_X = 23.0                  # flat part of the roof (and the lid): |x| <= ROOF_X, then 45 degrees down
Z_NOTCH = FL_B + 2.5           # the hatch runs on down the front wall to here, just above the speaker's flange,
                               # so the speaker goes straight down into the box
HATCH_X, Y_H1 = 17.2, 24.0     # hatch half width and back edge (its front edge is the front wall)
ROOF_XU = HATCH_X              # flat part of the roof's underside: the hatch's width, so no ledge is left to print
W_RT = 18.3                    # the roof's back falls at 45 degrees, parallel to the board: its top, board w
W_RU = (Y_H1 + ROOF_U) / math.sqrt(2)   # and its underside, which starts at the hatch's back edge: no ledge to print
COL_X, COL_Y = 20.5, -3.0      # lid screw columns: far enough forward that a screwdriver held straight up passes in
                               # front of the shell's top (0.9 mm to spare round a D5 shaft), and no further, or they
                               # would reach into the lid's panel
SPK_HOLES = ((12.25, YS - 12.25), (-12.25, YS - 12.25))   # the speaker's two front flange holes: straight up from them
                               # a screwdriver passes through the open hatch and the open front (the back ones lie
                               # under the closed top of the shell)
LID_Y = 26.0                   # lid back edge
Y_WR = 10.0                    # the lid's two wedges under the board start here and rise at 20 degrees
TAB_X, TAB_Y = 17.5, -13.0     # the bezel's two tabs: a countersunk M2 x 6 from under the foot into each
TAB_TOP = -19.6                # their top, under the clamp ring
HEEL_Y, HEEL_R = 4.5, 32.5     # extend the footprint only where a push on the top of the glass lifts the front
R_PAD, R_PAD_IN, PAD_T = 31.5, 27.5, 0.6   # groove in the foot for a silicone ring D63 / D55 x 1 mm (it stands 0.4
                               # proud). A 4 mm groove can bridge across the bed. A full recess would need support.
GAP_X = 15.0                   # the ring is open at the front, |x| < GAP_X: the bezel's rim and the thin floor under the
                               # display's flex tail are there


def dev2world(yd, zd):
    return yd * C_ + zd * S_, -yd * S_ + zd * C_


def brd2world(tau, w):
    k = math.radians(PHI)
    return tau * math.cos(k) + w * math.sin(k), -tau * math.sin(k) + w * math.cos(k)


def world2brd(y, z):
    k = math.radians(PHI)
    return y * math.cos(k) - z * math.sin(k), y * math.sin(k) + z * math.cos(k)


def dev2brd(yd, zd):
    return world2brd(*dev2world(yd, zd))


# ---------------------------------------------------------------- device frame
# Bezel: the front slab of the ball, from the face to the seam
sphere("BezelBall", R, "Bezel")
box("BezelSlab", [-45, -F, -45], [45, S, 45], "new_body", new="Slab")
comb("BezelCut", "Bezel", ["Slab"], "intersect", keep=False)
c("solid.fillet", name="FaceRound", body="Bezel", radius=0.8, edges=[[0, -F, RF]])
cyl("Opening", [0, -F - 1, -DZ], OPEN, LIP + 1.1, "Y", "cut", "Bezel")
c("solid.chamfer", name="OpeningChamfer", body="Bezel", distance=0.4, edges=[[0, -F, -DZ + OPEN]])
cyl("GlassSeat", [0, GF, -DZ], SEAT, S - GF + 0.1, "Y", "cut", "Bezel")
# room for the flat cable's turn beside its connector
box("CableRelief", [20.0, GF + 3.0, -DZ - 6.5], [29.6, S + 0.1, -DZ + 6.5], "cut", "Bezel")
# camera: an 8.5 x 8.5 x 5.4 head, its lens front at the glass's front, its flex leaving the top edge
box("CamPocket", [-CAM_H, GF, ZC - CAM_H], [CAM_H, S + 0.1, ZC + CAM_H], "cut", "Bezel")
cone("LensHole", [0, GF + 0.05, ZC], 1.7, 2.45, LIP + 0.2, [0, -1, 0], "cut", "Bezel")
# behind the camera the bezel is cut back to the shell: the camera's flex runs back to the board there
box("BoardReliefBox", [-6.0, Y_REL, Z_REL0], [6.0, S + 0.1, Z_REL1], "new_body", new="Relief")
sphere("ReliefBallPart", RI, "ReliefBall")
comb("ReliefInBall", "Relief", ["ReliefBall"], "intersect", keep=False)
comb("BoardRelief", "Bezel", ["Relief"], "cut", keep=False)
# a slot above the pocket for the flex, which leaves the head's top edge 0.4 mm in front of its back
box("FlexSlot", [-4.2, GF + 4.4, ZC + CAM_H - 0.1], [4.2, Y_REL + 0.1, Z_REL1 - 0.3], "cut", "Bezel")
for s, n in ((1, "R"), (-1, "L")):
    for zr, m in ((ZC - 2.6, "Low"), (ZC + 2.6, "High")):
        box(f"CamRib{n}{m}", [s * CAM_H - (0.35 if s > 0 else 0), GF + 1.5, zr - 0.5],
            [s * CAM_H + (0.35 if s < 0 else 0), Y_REL, zr + 0.5], "join", "Bezel")
EARS = [(EAR_R * math.cos(math.radians(a)), -DZ + EAR_R * math.sin(math.radians(a))) for a in EAR_A]
for i, (ex, ez) in enumerate(EARS):
    cyl(f"RingPilot{i + 1}", [ex, S + 0.1, ez], 0.8, 5.1, [0, -1, 0], "cut", "Bezel")
    # M2 x 6 pan head through the ring's ear
    cyl(f"RingScrewHead{i + 1}", [ex, S + RING_T, ez], 1.9, 1.3, "Y", "new_body", new=f"RingScrew{i + 1}")
    cyl(f"RingScrewShank{i + 1}", [ex, S + RING_T + 0.01, ez], 0.8, 6.0, [0, -1, 0], "join", f"RingScrew{i + 1}")
# Two struts on the bezel's back, under the far corners of the board (the board's inner face cuts their ends, further
# down), and two tabs low at the sides that reach back over the dome's floor, one screw from below into each. Tabs and
# struts grow out of the bezel's back as it prints face down; the tabs' inner sides start at 45 degrees, because they
# reach in over the display's cavity.
for s, n in ((1, "R"), (-1, "L")):
    box(f"Rest{n}", [min(s * 13.5, s * 19.0), S - 0.2, 24.0], [max(s * 13.5, s * 19.0), -1.5, 30.0], "new_body",
        new=f"Rest{n}")
    box(f"Tab{n}", [min(s * 15.3, s * 23.5), S - 0.05, -32.0], [max(s * 15.3, s * 23.5), -1.0, -17.0], "new_body",
        new=f"Tab{n}")
    c("solid.chamfer", name=f"TabSlope{n}", body=f"Tab{n}", distance=4.0, edges=[[s * 15.3, S - 0.05, -25.0]])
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
cyl("LipOuter", [0, S + 2.0, 0], SPIG_O + 0.9, 1.6, "Y", "new_body", new="Lip")   # 0.1 inside the dome's wall there
cyl("LipInner", [0, S + 1.9, 0], SPIG_O - 0.3, 1.8, "Y", "cut", "Lip")
box("HookKeep", [-6, S - 1, 24], [6, S + 6, 44], "new_body", new="HookBox")
comb("TongueTrim", "Tongue", ["HookBox"], "intersect", keep=True)
comb("LipTrim", "Lip", ["HookBox"], "intersect", keep=False)
cyl("LipArc", [-10, HINGE[0], HINGE[1]], HOOK_LIP, 20, "X", "cut", "Lip")
comb("SpigotJoin", "Bezel", ["Spigot", "Tongue", "Lip"], "join", keep=False)
# Round the clamp the bezel's back is 3.3 mm thicker, out to the spigot: printed weight at the front. Pockets for the
# clamp's three ears, the flat cable's turn and the camera's flex.
BACK_T = 3.3
cyl("BackRimOuter", [0, S - 0.01, 0], SPIG_I + 0.1, BACK_T + 0.01, "Y", "new_body", new="BackRim")
cyl("BackRimInner", [0, S - 0.1, -DZ], RING_OUT + 0.3, BACK_T + 0.2, "Y", "cut", "BackRim")
for i, a_ear in enumerate(EAR_A):
    box(f"EarPocket{i + 1}", [RING_OUT - 2.5, S - 0.1, -3.2], [EAR_R, S + BACK_T + 0.1, 3.2], "new_body", new=f"EarPocket{i + 1}")
    cyl(f"EarPocketEnd{i + 1}", [EAR_R, S - 0.1, 0], 3.2, BACK_T + 0.2, "Y", "join", f"EarPocket{i + 1}")
    move(f"EarPocketTurn{i + 1}", [f"EarPocket{i + 1}"], -a_ear, [0, 1, 0], [0, 0, 0])
    c("solid.move", name=f"EarPocketDrop{i + 1}", bodies=[f"EarPocket{i + 1}"], translate=[0, 0, round(-DZ, 4)])
comb("BackRimEars", "BackRim", ["EarPocket1", "EarPocket2", "EarPocket3"], "cut", keep=False)
box("BackRimCable", [20.0, S - 0.1, -DZ - 6.9], [40, S + BACK_T + 0.1, -DZ + 6.9], "cut", "BackRim")
box("BackRimFlex", [-6.0, S - 0.1, Z_REL0], [6.0, S + BACK_T + 0.1, 45], "cut", "BackRim")
comb("BackRimJoin", "Bezel", ["BackRim"], "join", keep=False)

# Display clamp: a disc on the three standoffs, three M2 x 6 screws into the bezel, with a rim that reaches forward
# round the display's PCB to 0.6 mm behind the glass. It is cut off straight at the bottom and open on the right,
# where the flat cable turns round its edge; a recess clears the module's unused GH1.25 header, which stands 0.25 mm
# higher than the standoffs. It prints on its back, the rim up.
cyl("RingOuter", [0, GF + 1.3, -DZ], RING_OUT, S + RING_T - GF - 1.3, "Y", "new_body", new="Ring")
cyl("RingHollow", [0, GF + 1.2, -DZ], RING_RIM, S - GF - 1.2, "Y", "cut", "Ring")
# inside the rim the disc is 1 mm thicker toward the PCB (2.8 mm stay free above the PCB's back), except round the
# three standoffs
cyl("RingFront", [0, S - 1.0, -DZ], RING_RIM + 0.1, 1.1, "Y", "join", "Ring")
for i, (sx, sz) in enumerate(STAND):
    cyl(f"RingStandPocket{i + 1}", [sx, S - 1.1, -DZ + sz], 2.6, 1.1, "Y", "cut", "Ring")
    if sz < 0:                 # the two lower pockets run out to the disc's lower edge: no thin wall between them
        box(f"RingStandSlot{i + 1}", [sx - 2.8, S - 1.1, -DZ - RING_LOW - 1], [sx + 2.8, S, -DZ + sz], "cut", "Ring")
box("RingLowCut", [-40, GF, -DZ - 40], [40, S + RING_T + 1, -DZ - RING_LOW], "cut", "Ring")
box("RingCableNotch", [23.9, GF, -DZ - 6.9], [40, S + RING_T + 1, -DZ + 6.9], "cut", "Ring")
for i, (ex, ez) in enumerate(EARS):
    box(f"Ear{i + 1}", [RING_OUT - 2.0, S, -2.8], [EAR_R, S + RING_T, 2.8], "new_body", new=f"Ear{i + 1}")
    cyl(f"EarEnd{i + 1}", [EAR_R, S, 0], 2.8, RING_T, "Y", "join", f"Ear{i + 1}")
    cyl(f"EarHole{i + 1}", [EAR_R, S - 0.1, 0], 1.2, RING_T + 0.2, "Y", "cut", f"Ear{i + 1}")
    move(f"EarTurn{i + 1}", [f"Ear{i + 1}"], -EAR_A[i], [0, 1, 0], [0, 0, 0])
    c("solid.move", name=f"EarDrop{i + 1}", bodies=[f"Ear{i + 1}"], translate=[0, 0, round(-DZ, 4)])
comb("EarJoin", "Ring", ["Ear1", "Ear2", "Ear3"], "join", keep=False)
# the head of the screw in the lowest ear stands 0.2 mm into the solid wall beside the lid's panel: a pocket for it
cyl("EarScrewRelief", [EARS[2][0], S + RING_T - 0.1, EARS[2][1]], 2.6, 1.9, "Y", "new_body", new="EarRelief")
box("RingHeaderRelief", [-19.2, S - 1.1, -DZ - 11.8], [-13.0, S + 0.9, -DZ + 11.8], "cut", "Ring")
# between the header's recess and the pocket of the standoff below it no 0.5 mm strip is left standing
box("RingHeaderGap", [-19.2, S - 1.1, -DZ - 17.5], [-12.25, S, -DZ - 11.7], "cut", "Ring")
# one cut across the whole back: the face the ring prints on (0.01 mm off, so that it is one face of one feature)
box("RingBackTrim", [-45, S + RING_T - 0.01, -45], [45, S + RING_T + 5, 45], "cut", "Ring")

# Dome: the rest of the shell, behind the seam, with the ridge the bezel's lip hooks behind
sphere("DomeBall", R, "Dome")
sphere("DomeHollow", RI, "DomeIn")
comb("DomeShell", "Dome", ["DomeIn"], "cut", keep=False)
sphere("TrimBall", R, "TrimR")
box("RidgeBlock", [-7, S + 0.8, 30], [7, S + 1.9, 41], "new_body", new="Ridge")   # in front of S + 0.8 it would be a sliver
cyl("RidgeInside", [0, S - 0.1, 0], SPIG_O + 0.2, 2.1, "Y", "cut", "Ridge")
comb("RidgeTrim", "Ridge", ["TrimR"], "intersect", keep=False)
cyl("RidgeArc", [-10, HINGE[0], HINGE[1]], HOOK_RIDGE, 20, "X", "new_body", new="RidgeCyl")
comb("RidgeArcTrim", "Ridge", ["RidgeCyl"], "intersect", keep=False)
comb("RidgeJoin", "Dome", ["Ridge"], "join", keep=False)
# half spaces the world frame needs: in front of the seam, behind the plane the solid base starts at, and in front of
# the box wall's and the lid panel's faces
box("FrontOfSeamBox", [-70, -70, -70], [70, S, 70], "new_body", new="FrontOfSeam")
box("BehindFillBox", [-70, -N_FILL, -70], [70, 70, 70], "new_body", new="BehindFill")
box("BehindEarsBox", [-70, -N_FILL + 2.0, -70], [70, 70, 70], "new_body", new="BehindEars")   # 1.5 mm behind the ears' screws
box("FrontOfWallOuterBox", [-70, -70, -70], [70, -N_WO, 70], "new_body", new="FrontWO")
box("FrontOfWallInnerBox", [-70, -70, -70], [70, -N_WI, 70], "new_body", new="FrontWI")
box("FrontOfPanelBackBox", [-70, -70, -70], [70, -N_P0, 70], "new_body", new="FrontP0")
box("FrontOfPanelFrontBox", [-70, -70, -70], [70, -N_P1, 70], "new_body", new="FrontP1")

# Stand-ins for the bought parts (device frame)
cyl("GlassPart", [0, GF, -DZ], GLASS_R, 0.7, "Y", "new_body", new="Glass")
cyl("LcmPart", [0, GF + 0.7, -DZ], 24.85, 2.5, "Y", "new_body", new="LCM")
box("LcmTail", [-8.0, GF + 0.7, -DZ - 26.0], [8.0, GF + 5.6, -DZ - 19.0], "join", "LCM")   # its flex round the PCB's edge
cyl("PcbPart", [0, GF + 3.5, -DZ], PCB_R, 1.6, "Y", "new_body", new="PCB")
cyl("PcbParts", [0, GF + 5.1, -DZ], 12.5, 1.1, "Y", "new_body", new="PcbBack")
for i, (sx, sz) in enumerate(STAND):
    cyl(f"Standoff{i + 1}", [sx, GF + 5.1, -DZ + sz], 2.0, 4.0, "Y", "new_body", new=f"Standoff{i + 1}")
box("GhHeader", [-18.55, GF + 5.1, -DZ - 11.0], [-13.55, GF + 9.35, -DZ + 11.0], "new_body", new="Header")
box("FpcSocket", [16.0, GF + 5.1, -DZ - 6.13], [21.4, GF + 7.1, -DZ + 6.13], "new_body", new="FpcSocket")
box("CameraPart", [-4.25, GF, ZC - 4.25], [4.25, GF + 5.4, ZC + 4.25], "new_body", new="Camera")
# 69 degree (diagonal, the module's data sheet) view cone from the lens's pupil, 0.8 mm behind its front, out to
# 12 mm in front of the face, and a 110 degree one that must hit the bezel (the control)
PUP = GF + 0.8
L_CONE = PUP + F + 12
cone("ViewConePart", [0, PUP, ZC], 0.4, 0.4 + L_CONE * math.tan(math.radians(34.5)), L_CONE, [0, -1, 0], "new_body",
     new="ViewCone")
cone("ViewWidePart", [0, PUP, ZC], 0.4, 0.4 + L_CONE * math.tan(math.radians(55.0)), L_CONE, [0, -1, 0], "new_body",
     new="ViewWide")
# the display's 18-pin flat cable (9.5 wide), first half: out of the connector to the right, round in a half turn
# (radius 2.4) and back to the left behind the ring, then folded upward at 45 degrees and up the back of the display
Y_C0 = GF + 6.1                # the cable in its connector
Y_C1 = S + RING_T + 0.6        # and behind the ring
X_TURN = 24.2
box("CableOut", [21.4, Y_C0 - 0.1, -DZ - 4.75], [X_TURN, Y_C0 + 0.1, -DZ + 4.75], "new_body", new="CableA")
cyl("CableTurnOuter", [X_TURN, (Y_C0 + Y_C1) / 2, -DZ - 4.75], (Y_C1 - Y_C0) / 2 + 0.1, 9.5, "Z", "new_body", new="CableTurn")
cyl("CableTurnInner", [X_TURN, (Y_C0 + Y_C1) / 2, -DZ - 4.85], (Y_C1 - Y_C0) / 2 - 0.1, 9.7, "Z", "cut", "CableTurn")
box("CableTurnHalf", [X_TURN - 10, Y_C0 - 1, -DZ - 5], [X_TURN, Y_C1 + 1, -DZ + 5], "cut", "CableTurn")
box("CableBack", [-4.75, Y_C1 - 0.1, -DZ - 4.75], [X_TURN, Y_C1 + 0.1, -DZ + 4.75], "new_body", new="CableB")
Z_CUP = 25.0                   # it leaves the display's back here, under the board's far edge
box("CableUp", [-4.75, Y_C1 - 0.1, -DZ + 4.75], [4.75, Y_C1 + 0.1, Z_CUP], "new_body", new="CableC")
CABLE_DEV = (X_TURN - 21.4) + math.pi * (Y_C1 - Y_C0) / 2 + (X_TURN + 4.75) + (Z_CUP + DZ - 4.75)

DEVICE = ["Bezel", "Ring", "Dome", "FrontOfSeam", "BehindFill", "BehindEars", "FrontWO", "FrontWI", "FrontP0", "FrontP1", "Glass", "LCM",
          "PCB", "PcbBack", "Standoff1", "Standoff2", "Standoff3", "Header", "FpcSocket", "Camera", "ViewCone", "ViewWide",
          "CableA", "CableTurn", "CableB", "CableC", "RestR", "RestL", "TabR", "TabL", "RingScrew1", "RingScrew2",
          "RingScrew3", "EarRelief"]
move("Tilt", DEVICE, -TILT, [1, 0, 0], [0, 0, 0])

# ---------------------------------------------------------------- board frame
# tools: everything above the roof's sloping back (its top and its underside), the USB-C collar and its tunnel, the
# two microphone bosses and their holes, everything above the board's inner face (to trim the lid's supports)
box("AboveRoofTopBox", [-70, -90, W_RT], [70, 90, 120], "new_body", new="AboveRoofTop")
box("AboveRoofUnderBox", [-70, -90, W_RU], [70, 90, 120], "new_body", new="AboveRoofUnder")
box("AboveBoardBox", [-70, -90, W_E], [70, 90, 120], "new_body", new="AboveBoard")
box("AboveRestBox", [-70, -90, W_E - 0.1], [70, 90, 120], "new_body", new="AboveRest")
box("AbovePackBox", [-70, -90, W_E - 3.6 - 3.8 - 0.5], [70, 90, 120], "new_body", new="AbovePack")    # under the cable's stack
box("AboveSideBox", [-70, -90, W_E - 4.68 - 4.5 - 1.6], [70, 90, 120], "new_body", new="AboveSide")   # under the speaker's plug
box("AboveRibsBox", [-70, -90, W_E - 3.6 - 0.7], [70, 90, 120], "new_body", new="AboveRibs")           # under the cable's run
TAU_F = TAU_U + 1.24           # the socket's mouth
box("UsbCollar", [-8.2, TAU_F + 0.5, W_USB - 5.4], [8.2, 48, W_USB + 5.4], "new_body", new="Collar")
box("UsbSlotBox", [-6.6, TAU_F - 0.6, W_USB - 3.8], [6.6, 52, W_USB + 3.8], "new_body", new="UsbCut")
c("solid.fillet", name="UsbSlotRound", body="UsbCut", radius=2.0,
  edges=[[6.6, 40, W_USB + 3.8], [-6.6, 40, W_USB + 3.8], [6.6, 40, W_USB - 3.8], [-6.6, 40, W_USB - 3.8]])
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"MicBoss{n}", [s * 16.7, TAU_M, BOSS_W], 4.0, 20, "Z", "new_body", new=f"MicBoss{n}")
    cyl(f"MicHole{n}", [s * 16.7, TAU_M, D_B + 1.0], 1.0, 22, "Z", "new_body", new=f"MicHole{n}")
    # a 2 mm foam ring round each microphone, between the PCB and the boss
    cyl(f"MicFoam{n}", [s * 16.7, TAU_M, D_B], 4.0, 1.8, "Z", "new_body", new=f"MicFoam{n}")
    cyl(f"MicFoamHole{n}", [s * 16.7, TAU_M, D_B - 0.1], 2.4, 2.0, "Z", "cut", f"MicFoam{n}")
# the lid's supports under the board's two holes at the USB side
for i, (hx, ht) in enumerate(HOLES):
    cyl(f"SupportPilot{i + 1}", [hx, ht, W_E + 0.1], 0.8, 5.0, [0, 0, -1], "new_body", new=f"SupPilot{i + 1}")
    # M2 x 6 pan head from the microphone side
    cyl(f"BoardScrewHead{i + 1}", [hx, ht, D_B], 1.9, 1.3, "Z", "new_body", new=f"BoardScrew{i + 1}")
    cyl(f"BoardScrewShank{i + 1}", [hx, ht, D_B + 0.01], 0.8, 6.0, [0, 0, -1], "join", f"BoardScrew{i + 1}")
T_FAR = TAU_U - 37.0           # the board's far edge

# the board, as its STEP model measures
box("BoardPcb", [-18.5, TAU_U - 37.0, W_E], [18.5, TAU_U, D_B], "new_body", new="Board")
c("solid.fillet", name="BoardCorners", body="Board", radius=2.25,
  edges=[[18.5, TAU_U, D_B - 0.8], [-18.5, TAU_U, D_B - 0.8], [18.5, TAU_U - 37, D_B - 0.8], [-18.5, TAU_U - 37, D_B - 0.8]])
for i, (sx, st) in enumerate(((16.3, 2.2), (-16.3, 2.2), (16.3, 34.8), (-16.3, 34.8))):
    cyl(f"BoardHole{i + 1}", [sx, TAU_U - st, W_E - 0.1], 1.1, 1.8, "Z", "cut", "Board")


def brd(name, xb0, xb1, yb0, yb1, h, mic=False, body="Board", op="join", new=None):
    """A part on the board from its STEP coordinates (x 0..37, y from the USB edge), h tall, on the microphone side
    or the other one."""
    lo = [xb0 - 18.5, TAU_U - yb1, D_B - 0.01 if mic else W_E - h]
    hi = [xb1 - 18.5, TAU_U - yb0, D_B + h if mic else W_E + 0.01]
    box(name, lo, hi, "new_body" if new else op, None if new else body, new)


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
# the pocket in the lid's block under the plug (0.4 mm round it, 3 mm below it): the plug and the bend of its wire,
# which goes on straight down through a hole in the lid into the box
X_LEAD, T_LEAD = -16.05, TAU_U - 25.5        # the plug's middle
W_PLUG = W_E - 9.18                          # its wire end
LEAD_R = 0.8                                 # the lead: two wires, D1.6 together
Y_LEAD, Z_LEAD_TOP = brd2world(T_LEAD, W_PLUG - 1.2)   # where the wire turns down: the hole's axis and top
X_HOLE = -14.3                               # the hole: 1.6 mm of the block left beside it
box("LeadPocketBox", [-18.3, TAU_U - 29.2, W_PLUG - 3.0], [-12.3, TAU_U - 21.8, W_E - 4.0], "new_body", new="LeadPocket")
# a USB-C plug with the largest overmould the standard allows (12.35 x 6.5), 30 mm long with its strain relief
box("UsbPlugPart", [-6.175, TAU_F + 0.3, W_USB - 3.25], [6.175, TAU_F + 30.3, W_USB + 3.25], "new_body", new="UsbPlug")
c("solid.fillet", name="UsbPlugRound", body="UsbPlug", radius=1.5,
  edges=[[6.175, TAU_F + 15, W_USB + 3.25], [-6.175, TAU_F + 15, W_USB + 3.25], [6.175, TAU_F + 15, W_USB - 3.25],
         [-6.175, TAU_F + 15, W_USB - 3.25]])
# the camera's flex (6 wide, 62 mm from the head to its end): from the head's top edge straight back and up to the
# board's far edge, then three layers over the card slot (the spare length, folded once back and once forth) and into
# the socket
T_H, W_H = dev2brd(GF + 5.0, ZC + 4.25)       # where it leaves the head, board frame
T_S = TAU_U - 13.48            # the socket's mouth
W_L1, W_L2, W_L3 = D_B + 2.2, D_B + 3.3, D_B + 4.4   # folds of 0.55 mm radius
T_K = T_FAR + 2.0              # the top layer starts here
T_A = TAU_U - 33.5             # the far fold
L_LINK = math.hypot(T_K - T_H, W_L3 - W_H)
T_B = (59.0 - L_LINK + T_K - 2 * math.pi * 0.55 + 2 * T_A - (T_S + 3.0)) / 2   # the near fold, so that 59 mm are used
box("FlexLinkBox", [-3.0, T_H, W_H - 0.1], [3.0, T_H + L_LINK, W_H + 0.1], "new_body", new="Flex")
move("FlexLinkLean", ["Flex"], math.degrees(math.atan2(W_L3 - W_H, T_K - T_H)), [1, 0, 0], [0, T_H, W_H])
box("FlexTop", [-3.0, T_K - 0.2, W_L3 - 0.1], [3.0, T_B, W_L3 + 0.1], "join", "Flex")
box("FlexMid", [-3.0, T_A, W_L2 - 0.1], [3.0, T_B, W_L2 + 0.1], "new_body", new="FlexMid")
box("FlexLow", [-3.0, T_A, W_L1 - 0.1], [3.0, T_S + 3.0, W_L1 + 0.1], "new_body", new="FlexLow")
FLEX_LEN = L_LINK + (T_B - T_K) + math.pi * 0.55 + (T_B - T_A) + math.pi * 0.55 + (T_S + 3.0 - T_A)
# the flat cable, second half: under the board from the display's back, a 45 degree fold toward the right, a half
# turn up beside the board's edge and into its socket; the spare length lies under the board as a flat stack
T_C0, W_C0 = dev2brd(S + RING_T + 0.6, Z_CUP)         # where the first half ends
W_CB = W_E - 3.6               # it runs here, under the socket (2.0 tall)
T_CC = TAU_U - 18.5            # the socket's middle
box("CableUnder", [-4.75, T_C0, W_CB - 0.1], [4.75, T_CC + 4.75, W_CB + 0.1], "new_body", new="CableD")
box("CableAcross", [-4.75, T_CC - 4.75, W_CB - 0.1], [22.3, T_CC + 4.75, W_CB + 0.1], "join", "CableD")
cyl("CableUpTurnOuter", [22.3, T_CC - 4.75, W_CB + 1.3], 1.4, 9.5, "Y", "new_body", new="CableE")
cyl("CableUpTurnInner", [22.3, T_CC - 4.85, W_CB + 1.3], 1.2, 9.7, "Y", "cut", "CableE")
box("CableUpTurnHalf", [12, T_CC - 5, W_CB - 1], [22.3, T_CC + 5, W_CB + 4], "cut", "CableE")
box("CableIn", [15.5, T_CC - 4.75, W_CB + 2.5], [22.3, T_CC + 4.75, W_CB + 2.7], "join", "CableE")
CABLE_BRD = (T_CC + 4.75 - T_C0) + (22.3 + 4.75) + math.pi * 1.3 + (22.3 - 15.5)
PACK_N = 4                     # the stack: PACK_N layers PACK_L long, as much as the 200 mm leave
PACK_L = math.floor((199.5 - CABLE_DEV - 3.0 - CABLE_BRD) / PACK_N * 2) / 2
box("CablePack", [-4.75, T_C0 + 1.0, W_CB - 3.8], [4.75, T_C0 + 1.0 + PACK_L, W_CB - 0.5], "new_body", new="CablePack")
CABLE_LEN = CABLE_DEV + 3.0 + CABLE_BRD + PACK_N * PACK_L      # + 3 mm for the turn between the two halves

BOARD = ["AboveRoofTop", "AboveRoofUnder", "AboveBoard", "Collar", "UsbCut", "MicBossR", "MicBossL", "MicHoleR",
         "MicHoleL", "MicFoamR", "MicFoamL", "Board", "SpkPlug", "UsbPlug", "Flex", "FlexMid", "FlexLow", "CableD",
         "CableE", "CablePack", "AboveRest", "AbovePack", "AboveSide", "AboveRibs", "LeadPocket"] + [f"{b}{i + 1}" for i in range(len(HOLES)) for b in ("SupPilot", "BoardScrew")]
move("BoardTilt", BOARD, -PHI, [1, 0, 0], [0, 0, 0])

# ---------------------------------------------------------------- world frame
# The dome is the shell behind the seam, and below Z_TONGUE the whole foot back from Y_T: the display's glass comes
# down to 2.6 mm above the desk, so the floor under it belongs to the dome, and the bezel stands on it.
box("LowFrontBox", [-70, Y_T, -70], [70, 70, Z_TONGUE], "new_body", new="LowFront")
comb("FrontOfSeamHigh", "FrontOfSeam", ["LowFront"], "cut", keep=False)
comb("DomeFront", "Dome", ["FrontOfSeam"], "cut", keep=False)
box("FloorCut", [-70, -70, -70], [70, 70, -ZF], "cut", "Dome")
box("BezelFloorCut", [-70, -70, -70], [70, 70, -ZF], "cut", "Bezel")
box("BezelLowCut", [-70, Y_T - 0.2, -70], [70, 70, Z_TONGUE + 0.2], "cut", "Bezel")
# the bezel's struts end at the board's inner face (0.1 mm under it); its tabs lie on the floor, end under the ring
# and stay 1 mm off the shell, which they swing past
sphere("TabBallPart", RI - 1.0, "TabBall")
for n in ("R", "L"):
    comb(f"RestTrim{n}", f"Rest{n}", ["AboveRest"], "cut", keep=True)
    box(f"TabLow{n}", [-70, -70, -70], [70, 70, Z_TONGUE], "cut", f"Tab{n}")
    box(f"TabHigh{n}", [-70, -70, TAB_TOP], [70, 70, 70], "cut", f"Tab{n}")
    box(f"TabBack{n}", [-70, TAB_Y + 1.7, -70], [70, 70, 70], "cut", f"Tab{n}")
    comb(f"TabInBall{n}", f"Tab{n}", ["TabBall"], "intersect", keep=True)
comb("BezelRests", "Bezel", ["RestR", "RestL"], "join", keep=False)
comb("TabJoin", "Bezel", ["TabR", "TabL"], "join", keep=False)
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"TabPilot{n}", [s * TAB_X, TAB_Y, Z_TONGUE - 0.1], 0.8, 4.1, "Z", "cut", "Bezel")

sphere("InnerBallPart", RI + 0.3, "InnerBall")
sphere("InnerTightPart", RI - 0.3, "InnerTight")
# base: solid from the desk to the baffle's top behind the plane the display's back needs, the floor on forward
# under the display (the tongue), and in it the sound chamber
box("BaseBlock", [-45, -45, -ZF], [45, 45, Z_BAF], "new_body", new="Base")
comb("BaseInBall", "Base", ["InnerBall"], "intersect", keep=True)
comb("BaseBehindFill", "Base", ["BehindFill"], "intersect", keep=True)
box("TongueBlock", [-45, Y_T, -ZF], [45, 45, Z_TONGUE], "new_body", new="Tongue")
comb("TongueInBall", "Tongue", ["InnerBall"], "intersect", keep=True)
comb("BaseTongue", "Base", ["Tongue"], "join", keep=False)
box("ChamberCut", [-45, Y_CH, Z_FLOOR], [45, 45, Z_BAF_B], "cut", "Base")
cone("Deflector", [0, YS, Z_FLOOR - 0.05], 5.0, 0.8, 3.3, "Z", "join", "Base")
# fins under the baffle (they carry its bridges while printing): from the speaker's axis to the belt at 0, +-45 and
# +-90 degrees round the ball's axis; the sound slots sit between them, 9 degrees apart
R_BELT = math.sqrt(RI * RI - ((Z_FLOOR + Z_BAF_B) / 2) ** 2)   # inside of the belt at the chamber's mid-height
FIN_PSI = (0.0, 45.0, -45.0, 90.0, -90.0)
for i, psi in enumerate(FIN_PSI):
    px, py = R_BELT * math.sin(math.radians(psi)), R_BELT * math.cos(math.radians(psi))
    a = math.degrees(math.atan2(px, py - YS))      # direction of the fin from the speaker's axis, from +y
    box(f"Fin{i + 1}", [-0.8, YS + 15.2, Z_FLOOR - 0.05], [0.8, YS + 50, Z_BAF_B + 0.05], "new_body", new=f"Fin{i + 1}")
    if a:
        move(f"FinTurn{i + 1}", [f"Fin{i + 1}"], -a, [0, 0, 1], [0, YS, 0])
    comb(f"FinTrim{i + 1}", f"Fin{i + 1}", ["InnerBall"], "intersect", keep=True)
    comb(f"FinJoin{i + 1}", "Base", [f"Fin{i + 1}"], "join", keep=False)
# the speaker: two stops in front of its flange, one at each side, and two bosses under the baffle for the two
# screws through its front holes
for s, n in ((1, "R"), (-1, "L")):
    box(f"StopSide{n}", [min(s * 16.4, s * 18.0), YS - 4, Z_BAF - 0.05], [max(s * 16.4, s * 18.0), YS + 4, Z_BAF + 2.0], "join", "Base")
    box(f"StopFront{n}", [s * 9.0 - 2.5, YS - 18.0, Z_BAF - 0.05], [s * 9.0 + 2.5, YS - 16.4, Z_BAF + 2.0], "join", "Base")
    cyl(f"SpkBoss{n}", [*SPK_HOLES[s < 0], Z_FLOOR - 0.05], 3.2, Z_BAF_B - Z_FLOOR + 0.1, "Z", "join", "Base")
comb("BaseJoin", "Dome", ["Base"], "join", keep=False)


# speaker box: a front wall that leans with the screen, the shell at the sides and back, and a roof whose sides and
# back fall at 45 degrees (everything prints without support inside the box)
def roof_cut(name, body, x_edge, z_edge, side):
    """Cut everything above a 45-degree roof plane through the line |x| = x_edge at height z_edge, falling outward."""
    if side > 0:
        box(name, [x_edge, -70, z_edge], [x_edge + 100, 70, z_edge + 100], "new_body", new=name)
        move(name + "Turn", [name], 45, [0, 1, 0], [x_edge, 0, z_edge])
    else:
        box(name, [-x_edge - 100, -70, z_edge], [-x_edge, 70, z_edge + 100], "new_body", new=name)
        move(name + "Turn", [name], -45, [0, 1, 0], [-x_edge, 0, z_edge])
    comb(name + "Cut", body, [name], "cut", keep=False)


box("BoxOuterBlock", [-45, -45, Z_BAF_B], [45, 45, ROOF_T], "new_body", new="BoxOuter")
comb("BoxOuterFront", "BoxOuter", ["FrontWO"], "cut", keep=True)
roof_cut("RoofTopR", "BoxOuter", ROOF_X, ROOF_T, 1)
roof_cut("RoofTopL", "BoxOuter", ROOF_X, ROOF_T, -1)
comb("RoofTopBack", "BoxOuter", ["AboveRoofTop"], "cut", keep=False)
comb("BoxOuterInBall", "BoxOuter", ["InnerBall"], "intersect", keep=True)
comb("BoxOuterJoin", "Dome", ["BoxOuter"], "join", keep=False)
# beside the lid's panel the wall is solid out to the plane of the panel's front
for s, n in ((1, "R"), (-1, "L")):
    box(f"WallSide{n}", [min(s * (HATCH_X + 2.3), s * 45), -45, Z_BAF_B], [max(s * (HATCH_X + 2.3), s * 45), 45, ROOF_T],
        "new_body", new=f"WallSide{n}")
    comb(f"WallSideBehind{n}", f"WallSide{n}", ["BehindFill"], "intersect", keep=True)
    comb(f"WallSideFront{n}", f"WallSide{n}", ["FrontWI"], "intersect", keep=True)
    comb(f"WallSideInBall{n}", f"WallSide{n}", ["InnerBall"], "intersect", keep=True)
    comb(f"WallSideJoin{n}", "Dome", [f"WallSide{n}"], "join", keep=False)
    # and on the roof's side, beside the lid, stands a block of printed weight, 1.5 mm under the clamp's ear
    box(f"RoofBlock{n}", [min(s * 23.4, s * 45), -45, Z_BAF_B], [max(s * 23.4, s * 45), 11.0, 8.0], "new_body",
        new=f"RoofBlock{n}")
    comb(f"RoofBlockBehind{n}", f"RoofBlock{n}", ["BehindFill"], "intersect", keep=True)
    comb(f"RoofBlockInBall{n}", f"RoofBlock{n}", ["InnerBall"], "intersect", keep=True)
    comb(f"RoofBlockJoin{n}", "Dome", [f"RoofBlock{n}"], "join", keep=False)
    box(f"RoofBlockHigh{n}", [min(s * 23.4, s * 45), -45, 7.9], [max(s * 23.4, s * 45), 11.0, 20.0], "new_body",
        new=f"RoofHigh{n}")                       # and on up behind the ear, beside the board
    comb(f"RoofHighBehind{n}", f"RoofHigh{n}", ["BehindEars"], "intersect", keep=True)
    comb(f"RoofHighInBall{n}", f"RoofHigh{n}", ["InnerBall"], "intersect", keep=True)
    comb(f"RoofHighJoin{n}", "Dome", [f"RoofHigh{n}"], "join", keep=False)
comb("EarScrewPocket", "Dome", ["EarRelief"], "cut", keep=False)
box("BoxVoidBlock", [-45, -45, Z_BAF], [45, 45, ROOF_U], "new_body", new="BoxVoid")
comb("BoxVoidFront", "BoxVoid", ["FrontWI"], "cut", keep=True)
roof_cut("RoofUnderR", "BoxVoid", ROOF_XU, ROOF_U, 1)
roof_cut("RoofUnderL", "BoxVoid", ROOF_XU, ROOF_U, -1)
comb("RoofUnderBack", "BoxVoid", ["AboveRoofUnder"], "cut", keep=False)
sphere("BoxBallPart", RI, "BoxBall")
comb("BoxVoidInBall", "BoxVoid", ["BoxBall"], "intersect", keep=False)
comb("BoxHollow", "Dome", ["BoxVoid"], "cut", keep=False)
cyl("SpeakerHole", [0, YS, Z_BAF_B - 0.1], 14.75, Z_BAF - Z_BAF_B + 0.2, "Z", "cut", "Dome")
# the hatch: through the roof and on down the front wall (the lid closes both)
box("HatchBox", [-HATCH_X, -32, Z_NOTCH], [HATCH_X, Y_H1, ROOF_T + 0.5], "cut", "Dome")
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"Column{n}", [s * COL_X, COL_Y, Z_BAF - 0.05], 2.7, ROOF_T - Z_BAF + 0.05 - 0.01, "Z", "join", "Dome")
    cyl(f"LidPilot{n}", [s * COL_X, COL_Y, ROOF_T + 0.1], 0.8, 8.1, [0, 0, -1], "cut", "Dome")
    cyl(f"SpkPilot{n}", [*SPK_HOLES[s < 0], Z_BAF + 0.1], 0.8, 6.0, [0, 0, -1], "cut", "Dome")

# Thicken the curved back out to the silicone ring while leaving the air chamber and the bezel swing clear.
cone("HeelTaper", [0, HEEL_Y, -ZF], HEEL_R, HEEL_R + 2.0, 20, "Z", "new_body", new="Heel")
sphere("HeelInside", R - 0.5, "HeelTrim")
comb("HeelHollow", "Heel", ["HeelTrim"], "cut", keep=False)
comb("HeelJoin", "Dome", ["Heel"], "join", keep=False)

# sound slots round the base: 18 holes, 3.0 x 3.05, radial from the ball's axis, 9 degrees apart, skipping the fins;
# none in the front, where the base is solid
Z_SLOT_LO, Z_SLOT_HI = Z_FLOOR + 0.3 + 1.5, Z_BAF_B - 0.3 - 1.5
slot_names = []
for k in (1, 2, 3, 4, 6, 7, 8, 9, 11):
    for sgn in (1, -1):
        a = sgn * 9.0 * k
        nm = f"Slot{len(slot_names) + 1}"
        box(nm, [-1.5, 27, Z_SLOT_LO], [1.5, 45, Z_SLOT_HI], "new_body", new=nm)
        cyl(nm + "Lo", [0, 27, Z_SLOT_LO], 1.5, 18, "Y", "join", nm)
        cyl(nm + "Hi", [0, 27, Z_SLOT_HI], 1.5, 18, "Y", "join", nm)
        move(nm + "Turn", [nm], -a, [0, 0, 1], [0, 0, 0])
        slot_names.append(nm)
comb("SoundSlots", "Dome", slot_names, "cut", keep=False)

# USB-C: a collar from the back wall to the board's edge with a tunnel for the plug, both along the board's slope
comb("CollarInBall", "Collar", ["InnerBall"], "intersect", keep=True)
comb("CollarJoin", "Dome", ["Collar"], "join", keep=False)
comb("UsbSlot", "Dome", ["UsbCut"], "cut", keep=False)
# microphones: a boss from the shell down to each one, a 2 mm hole through it
for n in ("R", "L"):
    comb(f"MicBossTrim{n}", f"MicBoss{n}", ["InnerBall"], "intersect", keep=True)
    comb(f"MicBossJoin{n}", "Dome", [f"MicBoss{n}"], "join", keep=False)
comb("MicHoles", "Dome", ["MicHoleR", "MicHoleL"], "cut", keep=False)

# the bezel's tabs: a channel for each through the solid front (0.5 mm round it, open to the front and the top, so the
# bezel can swing out), and a countersunk M2 x 6 through the floor
for s, n in ((1, "R"), (-1, "L")):
    box(f"TabChannel{n}", [min(s * 14.8, s * 24.0), -30, Z_TONGUE], [max(s * 14.8, s * 24.0), TAB_Y + 2.2, TAB_TOP + 2.6],
        "new_body", new=f"TabChan{n}")
    comb(f"TabChanBehind{n}", f"TabChan{n}", ["BehindFill"], "intersect", keep=True)
    comb(f"TabChanCut{n}", "Dome", [f"TabChan{n}"], "cut", keep=False)
    cyl(f"TabScrewHole{n}", [s * TAB_X, TAB_Y, -ZF - 0.1], 1.1, ZF + Z_TONGUE + 0.2, "Z", "cut", "Dome")
    cone(f"TabScrewSink{n}", [s * TAB_X, TAB_Y, -ZF - 0.01], 2.1, 1.1, 1.01, "Z", "cut", "Dome")
    cone(f"TabScrewHead{n}", [s * TAB_X, TAB_Y, -ZF], 1.9, 1.0, 0.9, "Z", "new_body", new=f"TabScrew{n}")
    cyl(f"TabScrewShank{n}", [s * TAB_X, TAB_Y, -ZF + 0.89], 0.8, 5.11, "Z", "join", f"TabScrew{n}")
# the foot: a shallow groove for the silicone ring, open at the front, and a shallow pocket in the tongue under the
# display's flex tail
cyl("FootGrooveOuter", [0, HEEL_Y, -ZF - 0.01], R_PAD + 0.3, PAD_T + 0.01, "Z", "new_body", new="FootGroove")
cyl("FootGrooveInner", [0, HEEL_Y, -ZF - 0.02], R_PAD_IN - 0.3, PAD_T + 0.03, "Z", "cut", "FootGroove")
box("FootGrooveGap", [-GAP_X, -45, -ZF - 1], [GAP_X, -10, -ZF + 2], "cut", "FootGroove")
comb("FootRecess", "Dome", ["FootGroove"], "cut", keep=False)
box("TailPocket", [-9.0, -25.9, Z_TONGUE - 0.8], [9.0, -22.6, Z_TONGUE + 1.0], "cut", "Dome")

# Lid: closes the box on a 1 mm foam frame, two M2 x 8 screws: a plate on the roof and a panel down the front wall,
# over the part of the hatch that is cut into it. It carries the board on two fingers past its back edge, each with a
# wedge under one of the board's holes at the USB side, cut to the board's slope. It prints lying on the panel's
# front; for that the wedges start far forward and rise at 20 degrees.
box("LidPlate", [-ROOF_X, -30, LID_B], [ROOF_X, LID_Y, LID_T], "new_body", new="Lid")
box("LidPanelBox", [-HATCH_X - 2.0, -32, Z_NOTCH - 2.5], [HATCH_X + 2.0, 10, LID_T], "new_body", new="Panel")
comb("LidPanelBack", "Panel", ["FrontP0"], "intersect", keep=False)
comb("LidPanelJoin", "Lid", ["Panel"], "join", keep=False)
# printed weight on the lid: a block that fills the room under the flat cable's stack, lower at the sides (under the
# speaker's plug and clear of the bezel's struts as they swing out), with its front in the plane of the panel's front
box("LidBlockMid", [-12.0, -20, LID_T - 0.01], [12.0, 24, 30], "new_body", new="LidBlock")
comb("LidBlockMidTop", "LidBlock", ["AbovePack"], "cut", keep=True)
box("LidBlockSides", [-17.0, -20, LID_T - 0.01], [17.0, 24, 30], "new_body", new="LidBlockS")
comb("LidBlockSidesTop", "LidBlockS", ["AboveSide"], "cut", keep=True)
for s, n in ((1, "R"), (-1, "L")):                # higher beside the cable's stack, up to the flat cable's run
    box(f"LidBlockRib{n}", [min(s * 5.5, s * 12.0), -20, LID_T - 0.01], [max(s * 5.5, s * 12.0), 24, 40], "new_body",
        new=f"LidBlockRib{n}")
    comb(f"LidBlockRibTop{n}", f"LidBlockRib{n}", ["AboveRibs"], "cut", keep=True)
    comb(f"LidBlockRibJoin{n}", "LidBlock", [f"LidBlockRib{n}"], "join", keep=False)
comb("LidBlockBoth", "LidBlock", ["LidBlockS"], "join", keep=False)
comb("LidBlockJoin", "Lid", ["LidBlock"], "join", keep=False)
comb("LidFront", "Lid", ["FrontP1"], "cut", keep=False)
c("solid.fillet", name="LidCorners", body="Lid", radius=5.0,
  edges=[[ROOF_X, LID_Y, (LID_B + LID_T) / 2], [-ROOF_X, LID_Y, (LID_B + LID_T) / 2]])
box("RampBox", [-30, Y_WR - 40, LID_T], [30, Y_WR + 60, LID_T + 60], "new_body", new="Ramp")
move("RampLean", ["Ramp"], 20, [1, 0, 0], [0, Y_WR, LID_T])
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"LidHole{n}", [s * COL_X, COL_Y, LID_B - 0.1], 1.2, LID_T - LID_B + 0.2, "Z", "cut", "Lid")
    # M2 x 8 pan head through the lid into the column
    cyl(f"LidScrewHead{n}", [s * COL_X, COL_Y, LID_T], 1.9, 1.3, "Z", "new_body", new=f"LidScrew{n}")
    cyl(f"LidScrewShank{n}", [s * COL_X, COL_Y, LID_T + 0.01], 0.8, 8.0, [0, 0, -1], "join", f"LidScrew{n}")
    box(f"Finger{n}", [min(s * 13.55, s * 19.05), LID_Y - 6, LID_B], [max(s * 13.55, s * 19.05), 31.6, LID_T], "join", "Lid")
    box(f"Wedge{n}", [min(s * 13.55, s * 19.05), Y_WR, LID_T - 0.01], [max(s * 13.55, s * 19.05), 31.6, LID_T + 8.5],
        "new_body", new=f"Wedge{n}")
    comb(f"WedgeRamp{n}", f"Wedge{n}", ["Ramp"], "cut", keep=True)
    comb(f"WedgeJoin{n}", "Lid", [f"Wedge{n}"], "join", keep=False)
comb("LidInBall", "Lid", ["InnerTight"], "intersect", keep=False)
comb("SupportTrim", "Lid", ["AboveBoard"], "cut", keep=False)
comb("SupportPilots", "Lid", ["SupPilot1", "SupPilot2"], "cut", keep=False)
comb("LeadPocketCut", "Lid", ["LeadPocket"], "cut", keep=False)
cyl("LeadHole", [X_HOLE, Y_LEAD, LID_B - 0.1], LEAD_R + 0.1, Z_LEAD_TOP - LID_B + 0.1, "Z", "cut", "Lid")

# Stand-ins (world): Visaton BF 32 on a 1 mm gasket (0.6 squeezed): flange 32 x 32 x 1.7, body 11 behind the flange,
# lugs to 15; two M2 x 6 pan heads through its front holes
box("SpkFlange", [-16, YS - 16, FL_B], [16, YS + 16, FL_B + 1.7], "new_body", new="Speaker")
cyl("SpkFrame", [0, YS, FL_B + 1.7 - 0.01], 13.5, 6.0, "Z", "join", "Speaker")
cyl("SpkMagnet", [0, YS, FL_B + 7.69], 8.5, 5.01, "Z", "join", "Speaker")
box("SpkLugs", [-6, YS - 2, FL_B + 12.6], [6, YS + 2, FL_B + 15.0], "join", "Speaker")
cyl("SpkCone", [0, YS, FL_B - 1.2], 14.5, 1.21, "Z", "join", "Speaker")
for s, n in ((1, "R"), (-1, "L")):
    cyl(f"SpkFlangeHole{n}", [*SPK_HOLES[s < 0], FL_B - 0.1], 1.1, 1.9, "Z", "cut", "Speaker")
    cyl(f"SpkScrewHead{n}", [*SPK_HOLES[s < 0], FL_B + 1.7], 1.9, 1.3, "Z", "new_body", new=f"SpkScrew{n}")
    cyl(f"SpkScrewShank{n}", [*SPK_HOLES[s < 0], FL_B + 1.71], 0.8, 6.0, [0, 0, -1], "join", f"SpkScrew{n}")

# the speaker's lead (D1.6): out of the plug, down through the lid's hole into the box, a loop of spare length beside
# and behind the speaker, over the magnet to the lugs. LEAD_LEN is the wire from the plug to the lugs; LEAD_MIN the
# shortest way it could take, plug to hole to lugs: the rest lets the lid be held out of the box while it is plugged
LEAD_PTS = [[X_LEAD, *brd2world(T_LEAD, W_PLUG)], [X_LEAD, Y_LEAD, Z_LEAD_TOP], [X_HOLE, Y_LEAD, Z_LEAD_TOP - 1.5],
            [X_HOLE, Y_LEAD, LID_B - 1.5], [X_LEAD, Y_LEAD, -12.0], [X_LEAD, 20.0, -12.0], [X_LEAD, 20.0, -3.5],
            [-6.0 - LEAD_R - 0.05, YS, FL_B + 13.8]]
for i in range(len(LEAD_PTS) - 1):
    a, b = LEAD_PTS[i], LEAD_PTS[i + 1]
    d = [b[k] - a[k] for k in range(3)]
    n = math.sqrt(sum(v * v for v in d))
    cyl(f"SpkLeadRun{i + 1}", a, LEAD_R, n, [round(v / n, 6) for v in d], "new_body", new="SpkLead" if i == 0 else f"SpkLead{i + 1}")
    if i:
        c("solid.sphere", name=f"SpkLeadBend{i}", center=r4(a), radius=LEAD_R + 0.03, operation="new_body", body_name=f"SpkLeadB{i}")
        comb(f"SpkLeadJoin{i}", "SpkLead", [f"SpkLead{i + 1}", f"SpkLeadB{i}"], "join", keep=False)


def _dist(a, b):
    return math.sqrt(sum((a[k] - b[k]) ** 2 for k in range(3)))


LEAD_LEN = 3.0 + sum(_dist(LEAD_PTS[i], LEAD_PTS[i + 1]) for i in range(len(LEAD_PTS) - 1))   # + 3 mm in the plug
LEAD_MIN = 3.0 + _dist(LEAD_PTS[0], LEAD_PTS[1]) + _dist(LEAD_PTS[1], LEAD_PTS[2]) + (LEAD_PTS[2][2] - LID_B) + \
    _dist([X_HOLE, Y_LEAD, LID_B], LEAD_PTS[-1])

PRINTED = ["Bezel", "Ring", "Dome", "Lid"]
DISPLAY = ["Glass", "LCM", "PCB", "PcbBack", "Standoff1", "Standoff2", "Standoff3", "Header", "FpcSocket"]
SCREWS = ["BoardScrew1", "BoardScrew2", "SpkScrewR", "SpkScrewL", "RingScrew1", "RingScrew2", "RingScrew3", "TabScrewR",
          "TabScrewL", "LidScrewR", "LidScrewL"]
CABLES = ["CableA", "CableTurn", "CableB", "CableC", "CableD", "CableE", "CablePack", "Flex", "FlexMid", "FlexLow", "SpkLead"]
BOUGHT = DISPLAY + ["Camera", "Board", "SpkPlug", "MicFoamR", "MicFoamL", "UsbPlug", "Speaker"] + SCREWS

if __name__ == "__main__":
    with open(os.path.join(OUT, "mini.json"), "w") as f:
        json.dump({"commands": cmds}, f, indent=1)
    print(f"{len(cmds)} commands; RF = {RF:.3f}, DZ = {DZ:.3f}, F = {F:.3f}, S = {S:.3f}, GF = {GF:.3f}, ZC = {ZC:.3f}, "
          f"ZF = {ZF:.3f}, spigot {SPIG_I:.2f}..{SPIG_O:.2f}, T_B = {T_B:.2f}, PACK_L = {PACK_L}, cable {CABLE_LEN:.1f} mm, "
          f"flex {FLEX_LEN:.0f} mm, speaker lead {LEAD_LEN:.1f} mm (shortest {LEAD_MIN:.1f})")
