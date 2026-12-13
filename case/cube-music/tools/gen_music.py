# Generates the SolidCraft batch for the Cube Music: the Cube's head, camera and hinge (written by the Cube's own
# generator, so those parts stay identical) on a bigger base with a Dayton ND65-4 firing down into a sound chamber, two
# DMA58-PR passive radiators facing left and right, and the amplifier kit (USB-C PD trigger, 5 V buck, I2S amplifier)
# outside the sealed box.
#   python3 gen_music.py <outdir/>      writes head.json, checks.json, place.json, hinge.json (from ../../cube/tools/
#                                       gen_cube.py), base.json and hinge_music.json (this file), all.json (all of
#                                       them in order), verify.json and verify_walls.json (the checks), export.json
#                                       (STEP and STL) and meshes_0/15/30.json (the meshes for the renders)
#   solidcraft-cli run <outdir>/all.json --save <outdir>/cube-music.sc
#   solidcraft-cli run <outdir>/verify.json --in <outdir>/cube-music.sc --results --json-out verify.out.json
#                                       (and verify_walls.json, which takes much longer)
#   solidcraft-cli script <outdir>/cube-music.sc --out cube-music.solidcraft.json      (the timeline kept in git)
#   solidcraft-cli run <outdir>/export.json --in <outdir>/cube-music.sc                (from case/cube-music)
#   solidcraft-cli run <outdir>/meshes_15.json --in <outdir>/cube-music.sc             (from the mesh folder; also 0, 30)
# (In an MCP session, call new_design before sending all.json as a batch.)
import json
import math
import os
import subprocess
import sys

OUT = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
GEN = os.path.join(HERE, "..", "..", "cube", "tools", "gen_cube.py")
for part in ("head", "checks", "place", "hinge"):
    subprocess.run([sys.executable, GEN, part, OUT], check=True, stdout=subprocess.DEVNULL)

cmds = []
def c(cmd, **p): cmds.append({"command": cmd, "params": p})
def box(name, corner, L, W, H, op, body=None, new=None):
    p = dict(name=name, corner=[round(v, 4) for v in corner], length=round(L, 4), width=round(W, 4), height=round(H, 4), operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.box", **p)
def cyl(name, base, r, h, axis, op, body=None, new=None):
    p = dict(name=name, base=[round(v, 4) for v in base], radius=r, height=round(h, 4), axis=axis, operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.cylinder", **p)
def cone(name, base, r, rt, h, axis, op, body=None, new=None):
    p = dict(name=name, base=[round(v, 4) for v in base], radius=r, top_radius=rt, height=round(h, 4), axis=axis, operation=op)
    if new: p["body_name"] = new
    if body: p["participants"] = [body]
    c("solid.cone", **p)
def comb(name, target, tools, op, keep=True):
    c("solid.combine", name=name, target=target, tools=tools, operation=op, keep_tools=keep)

# shared with the Cube (gen_cube.py): the head's tilt, lift and hinge axis, the wires' height under the axis
S, C = math.sin(math.radians(15)), math.cos(math.radians(15))
Z0 = 73.5695
YA, WZ, FLOOR = 28.4, -7.0, 21.9 + 11.5 + 3.5
def world(yd, zd):
    return (yd * C + zd * S, -yd * S + zd * C + Z0)

# The base: a round dome like the Cube's (a cylinder rising into a half sphere, a perforated band round its foot), D142.
# Its size was set by the first radiators (ND65-PR with their weights) and is kept: the two DMA58-PR face left and right
# on one axis so their forces cancel, mounted from inside onto flat seats behind grilles in the curved wall, and their
# 7 mm stroke fits both ways (rods 11 mm apart at full inward stroke, the cone's envelope 1.5 mm behind the grille at
# full outward stroke). The driver sits 26 mm forward of the dome's axis and the radiators 5 mm back, so the radiators'
# baskets pass behind the driver's and the radiators can sit low (axis 54 mm up); the half sphere then starts at 63 mm
# and clears the head's top edge at 30 degrees. Everything above the box's 45 degree roof is printed solid (infill).
R, WALL = 71.0, 2.4                  # dome radius and wall
RI = R - WALL
YC = round(33.4 * C + R, 4)          # dome axis: its front meets the boss axis 11.5 mm behind the head (as on the Cube)
ZC = 63.0                            # centre of the half sphere; the dome's top at ZC + R = 134
ZB, ZD = 16.0, 18.9                  # top of the bottom part (underside of the baffle); underside of the dome
YD = YC - 26.0                       # driver axis
YR, ZP = YC + 5.0, 54.0              # radiators' axis
# Dayton DMA58-PR: 56 mm square flange (3.0 mm in the drawing, 3.5 mm in Dayton's model: the model's value is used, it
# is the worse case inside the box), 2 mm gasket on its rear, body D50 to 21 mm behind the flange, rod to 35 mm at rest
# and 42 mm at the 7 mm inward stroke, surround D48 with its crest at most 9.5 mm in front of the flange at the 7 mm
# outward stroke; four D3.3 holes on a 45.5 mm square
XF, TF = 51.0, 3.5                   # the flange's front face (x, mirrored) and thickness
XS = XF + 1.0                        # seat face: 1 mm foam between it and the flange
PRQ = 45.5 / 2                       # the radiators' screws
PRB, PRT = 31.0, 42.0                # seat blocks: from PRB in front of the radiators' axis (y) and to PRT above it
RIDGE = 119.5                        # the box's roof: 45 degree slopes from a ridge along x above the radiators' axis
YCH = 41.6                           # the box's back wall (a chord at y = YC + YCH); behind it the dome is solid
pads = [(46.0, YC - 42.0), (-46.0, YC - 42.0), (30.0, YC + 58.0), (-30.0, YC + 58.0)]
d = 33 / math.sqrt(2)                # D66 bolt circle at 45 degrees (driver)
S2 = math.sqrt(2)
# The bay for the amplifier kit: a shaft in the dome's solid back, behind the box's back wall (4.36 mm thick here) and
# open to the dome's underside. The amplifier module hangs in it upside down (its speaker terminal's screws face down,
# its header up), held by two M2 screws through its edge notches into two ledges; the buck sticks to the side wall of
# the wing beside it. Two holes through the back wall lead the wires into the box.
YW = YC + YCH                        # the back wall's face in the box
BY1 = YC + 45.96                     # bay front face
AX0, AX1 = -15.3, 9.3                # amplifier pocket (x): the 24 mm board with 0.3 mm play
BY2 = BY1 + 20.6                     # amplifier pocket's back face: the 20 mm board with 0.3 mm play
WX0, WX1, BY3 = -24.0, 24.5, YC + 64.0   # the two wings beside it and their back face
BYM = (BY1 + BY2) / 2
BAY_RIDGE = 65.0                     # the bay's 45 degree roof, ridge along x
ZPCB = 32.0                          # the amplifier board's header side (its seat on the ledges)
AXM = (AX0 + AX1) / 2                # the board's notches: middle of its long edges
PF, PB = BY1 + 0.3, BY2 - 0.3        # the board's long edges
SF, SB = PF - 0.5, PB + 0.5          # the two M2 screws: 0.5 mm outside the edges, so 1.65 mm of ledge is left inside
                                     # the pilots; their shanks pass in the notches, their heads hold the board
BUNDLE = (13.5, 27.0)                # hole for the head's 8 wires through the back wall (x, z), D5.5
PAIR = (-19.7, 25.0)                 # hole for the driver's pair (x, z), D3.5
RB = 2.2                             # the head's 8 wires as a round bundle: 2 x D1.6 and 6 x D1.2 (AWG 28) pack into D4.4
RBEND = RB + 0.15

def dome_solid(name, r, z0, body):
    """A cylinder of radius r from z0 to ZC with a sphere on top, cut flat at z0 (the sphere reaches below it)."""
    cyl(f"{name}Wall", [0, YC, z0], r, ZC - z0, "Z", "new_body", new=body)
    c("solid.sphere", name=f"{name}Top", center=[0, YC, ZC], radius=r, operation="join", participants=[body])
    box(f"{name}Floor", [-r - 5, YC - r - 5, z0 - 100], 2 * r + 10, 2 * r + 10, 100, "cut", body)

def gable(name, body, ridge_y, ridge_z, half=R + 10, sq=200.0):
    """Keep of `body` only what lies under two 45 degree slopes meeting in a ridge along x."""
    box(f"{name}KeepBody", [-half, ridge_y - sq / 2, ridge_z - sq / S2 - sq / 2], 2 * half, sq, sq, "new_body", new=f"{name}Keep")
    c("solid.move", name=f"{name}KeepTurn", bodies=[f"{name}Keep"], angle="45 deg", axis=[1, 0, 0],
      origin=[0, round(ridge_y, 4), round(ridge_z - sq / S2, 4)])
    comb(name, body, [f"{name}Keep"], "intersect", keep=False)

# Lower: floor with a foot ring, sound chamber, deflector, four rows of holes all round; the baffle sits on its rim
cyl("LowerOuter", [0, YC, 2.0], R, ZB - 2.0, "Z", "new_body", new="Lower")
cyl("Foot", [0, YC, 0], R - 0.8, 2.01, "Z", "join", "Lower")
cyl("LowerCavity", [0, YC, 2.4], R - 3.6, ZB - 2.4 + 0.05, "Z", "cut", "Lower")
for i, (x, y) in enumerate(pads):
    cyl(f"Spacer{i+1}", [x, y, 2.3], 4, ZB - 2.3, "Z", "join", "Lower")
    # a D10.4 foot round the D7.2 counterbore's top (1.4 mm of wall); the front two reach the bottom part's wall
    cyl(f"SpacerFoot{i+1}", [x, y, 2.3], 5.2, 2.0, "Z", "join", "Lower")
cone("Deflector", [0, YD, 2.3], 16, 0.5, 9, "Z", "join", "Lower")
for i, (x, y) in enumerate(pads):
    cyl(f"SpacerHole{i+1}", [x, y, -0.1], 1.7, ZB + 0.2, "Z", "cut", "Lower")
    cyl(f"SpacerCbore{i+1}", [x, y, -0.1], 3.6, 3.4, "Z", "cut", "Lower")   # D7.2: a D6 driver has 0.6 mm
N = 112
rows = (4.6, 7.6, 10.6, 13.6)
seeds = []
for k, z in enumerate(rows):
    phi = math.radians((k % 2) * 180.0 / N + 0.5 * 360.0 / N + 180.0)   # seeds at the front
    nm = f"Hole{k+1}"
    seeds.append(nm)
    cyl(nm, [(R + 0.6) * math.sin(phi), YC + (R + 0.6) * math.cos(phi), z], 1.0, 4.8,
        [round(-math.sin(phi), 6), round(-math.cos(phi), 6), 0], "cut", "Lower")
# the copies turn counter-clockwise seen from above; leave out the lower three rows round the power socket at the back
# (8.5 degrees either side: 17 holes, four more than under the Cube's narrower mouth, so 431 stay)
skip = []
for k, z in enumerate(rows[:3]):
    phi0 = (k % 2) * 180.0 / N + 0.5 * 360.0 / N + 180.0
    for i in range(1, N):
        a = (phi0 + i * 360.0 / N) % 360.0      # angle from +y (the back) seen as in the seed's formula
        if min(a, 360 - a) < 8.5:
            skip.append([i + 1, f"Hole{k+1}", 0])
c("solid.pattern.circular", name="HolesRound", features=seeds, axis={"origin": [0, YC, 0], "dir": [0, 0, 1]},
  count=N, skip_members=skip)
# power: two standoffs 15.24 mm apart take the USB-C PD trigger (Adafruit 5807) or, without the amplifier kit, the
# Cube's plain USB-C breakout (Adafruit 4090): both have their two D2.5 holes there. The standoffs stay where the Cube's
# are (the 4090's socket face 5.6 mm inside the base's edge); the trigger's socket then ends 1.04 mm further out, still
# inside the mouth. A low rib carries the far end of the longer trigger board under its unused header holes.
F, BZ = R - 5.6, 4.4
YH = YC + F - 2.64                   # the two holes' line
for s_, n in ((1, "R"), (-1, "L")):
    cyl(f"UsbStandoff{n}", [s_ * 7.62, YH, 2.3], 2.3, BZ - 2.3, "Z", "join", "Lower")
    cyl(f"UsbPilot{n}", [s_ * 7.62, YH, BZ + 0.1], 0.8, 4.0, [0, 0, -1], "cut", "Lower")
box("UsbRest", [-8.0, YH - 20.555, 2.3], 16.0, 2.0, BZ - 2.3, "join", "Lower")
UZ = BZ + 1.57 + 1.6
# the mouth is 14.4 x 8 mm (the Cube's is 14 x 8): the trigger's socket sits 0.13 mm off the middle of its two holes
box("UsbMouthBody", [-7.2, YC + F - 1.0, UZ - 4.0], 14.4, R - F + 3.0, 8.0, "new_body", new="UsbMouth")
c("solid.fillet", name="UsbMouthRound", body="UsbMouth", radius=2.5,
  edges=[[7.2, YC + F + 2, UZ - 4.0], [-7.2, YC + F + 2, UZ - 4.0], [7.2, YC + F + 2, UZ + 4.0], [-7.2, YC + F + 2, UZ + 4.0]])
comb("UsbMouthCut", "Lower", ["UsbMouth"], "cut", keep=False)
c("solid.fillet", name="FootRound", body="Lower", radius=0.5, edges=[[0, YC - R + 0.8, 0]])

# Baffle: a disc as wide as the dome, between the bottom and the dome; carries the ND65-4 face down (64 mm square
# frame, 4 x D4.2 on D66). A 1 mm EVA sheet of the same outline seals the dome to it (pressed to 0.5 mm by the dome's
# floor and its two front pads) and is the driver's gasket too; full width, it keeps 2.7 mm of seal at the corners of
# the floor's notch for the driver's frame. Under the bay it has a window below the amplifier's terminal (for a
# screwdriver and for the eye) and a hole for the two supply wires; both lie outside the sealed box.
cyl("BaffleDisc", [0, YC, ZB], R, 2.4, "Z", "new_body", new="Baffle")
cyl("DriverHole", [0, YD, ZB - 0.1], 26, 2.6, "Z", "cut", "Baffle")
for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    cyl(f"DriverScrew{i+1}", [sx * d, YD + sy * d, ZB - 0.1], 2.2, 2.6, "Z", "cut", "Baffle")
for i, (x, y) in enumerate(pads):
    cyl(f"BaffleScrew{i+1}", [x, y, ZB - 0.1], 1.7, 2.6, "Z", "cut", "Baffle")
box("TerminalWindow", [-23.0, YC + 48.5, ZB - 0.1], 15.0, 14.0, 2.6, "cut", "Baffle")
cyl("SupplyHole", [BUNDLE[0], YC + 52.0, ZB - 0.1], 2.5, 2.6, "Z", "cut", "Baffle")

# Dome (the body keeps the Cube's name, so the checks and render batches work for both; base_dome.stl). The box inside
# is the dome's cavity below a 45 degree roof and in front of a back wall; its foot is 4 mm wider inside (a seat for
# the gasket on the baffle), cleared round the driver's frame; flat seats for the radiators fill the sides.
dome_solid("Dome", R, ZD, "Dome")
dome_solid("Inner", RI, ZD - 0.1, "Inner")          # the inside of the wall, for the radiators' front chambers
dome_solid("DomeCav", RI, ZD + 6.0, "DomeCav")
cyl("CavFoot", [0, YC, ZD - 0.1], RI - 4.0, 2.1, "Z", "join", "DomeCav")
cone("CavFootSlope", [0, YC, ZD + 2.0], RI - 4.0, RI, 4.0, "Z", "join", "DomeCav")
box("CavDriverNotch", [-33.5, YD - 33.5, ZD - 0.1], 67, 67, 4.0, "join", "DomeCav")
gable("Roof", "DomeCav", YR, RIDGE)
box("BackWall", [-R - 5, YW, ZD - 5], 2 * R + 10, R, 150, "cut", "DomeCav")
for s_, n in ((1, "R"), (-1, "L")):
    # each block runs back to the back wall, so no narrow slot is left behind it
    box(f"PrSeatBlock{n}", [XS if s_ > 0 else -R - 5, YR - PRB, ZD - 5], R + 5 - XS, YW + 1.0 - YR + PRB, ZP + PRT - ZD + 5, "cut", "DomeCav")
comb("DomeHollow", "Dome", ["DomeCav"], "cut", keep=True)
for i, (x, y) in enumerate(pads):
    if y < YC:   # the front pair stands in the box; the back pair's pilots go into the solid behind the back wall
        cyl(f"DomePad{i+1}", [x, y, ZD], 4, 10, "Z", "join", "Dome")
        cone(f"DomePadTaper{i+1}", [x, y, ZD + 9.99], 4, 0.5, 3.5, "Z", "join", "Dome")
    cyl(f"DomePadPilot{i+1}", [x, y, ZD - 0.1], 1.25, 10.1, "Z", "cut", "Dome")
# radiators: each seat is a 3 mm plate with a D51 hole (1.5 mm round the D48 surround at full stroke, 2.5 mm of gasket
# left to the flange's edge); in front of it a chamber reaching to the wall, D55 with a 45 degree roof (it prints
# upright), and the wall in front of the cone is the grille: seven rings of D2 holes at 3.6 mm round a centre hole
# (1.6 mm webs, 173 holes, 543 mm2 open). Four blind D2.5 pilots take M3 screws from inside.
RCH = 27.5
for s_, n in ((1, "R"), (-1, "L")):
    cyl(f"PrPlateHole{n}", [s_ * (XS - 0.1), YR, ZP], 25.5, 3.2, [s_, 0, 0], "cut", "Dome")
    x0 = XS + 3.0 if s_ > 0 else -R - 5
    cyl(f"PrChamberRound{n}", [s_ * (XS + 3.0), YR, ZP], RCH, R + 5 - XS - 3.0, [s_, 0, 0], "new_body", new=f"PrChamber{n}")
    box(f"PrChamberRoof{n}", [x0, YR - RCH, ZP - RCH], R + 5 - XS - 3.0, 2 * RCH, 2 * RCH, "new_body", new=f"PrRoof{n}")
    c("solid.move", name=f"PrChamberRoofTurn{n}", bodies=[f"PrRoof{n}"], angle="45 deg", axis=[1, 0, 0], origin=[0, YR, ZP])
    box(f"PrChamberRoofLow{n}", [x0 - 1, YR - 50, ZP - 60], R + 7 - XS - 3.0, 100, 60, "cut", f"PrRoof{n}")
    comb(f"PrChamberJoin{n}", f"PrChamber{n}", [f"PrRoof{n}"], "join", keep=False)
    comb(f"PrChamberInside{n}", f"PrChamber{n}", ["Inner"], "intersect", keep=s_ > 0)   # the second one uses it up
    comb(f"PrChamberCut{n}", "Dome", [f"PrChamber{n}"], "cut", keep=False)
    for i, (sy, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        cyl(f"PrPilot{n}{i+1}", [s_ * (XS - 0.1), YR + sy * PRQ, ZP + sz * PRQ], 1.25, 9.1, [s_, 0, 0], "cut", "Dome")
    cyl(f"Grille{n}0", [s_ * (XS + 6.0), YR, ZP], 1.0, R + 4 - XS - 6.0, [s_, 0, 0], "cut", "Dome")
    for k in range(1, 8):
        rk = 3.6 * k
        cyl(f"Grille{n}{k}", [s_ * (XS + 6.0), YR, ZP + rk], 1.0, R + 4 - XS - 6.0, [s_, 0, 0], "cut", "Dome")
        c("solid.pattern.circular", name=f"GrilleRing{n}{k}", features=[f"Grille{n}{k}"],
          axis={"origin": [0, YR, ZP], "dir": [1, 0, 0]}, count=int(2 * math.pi * rk / 3.6))
# the bay: the amplifier's pocket and the two wings under a 45 degree roof, less the two ledges the board seats on
# (2.3 mm deep, the only flat overhangs), plus a round groove under each ledge for the M2 screw and its head
def bay_void(body, pre=""):
    box(pre + "BayAmp", [AX0, BY1, ZD - 0.1], AX1 - AX0, BY2 - BY1, 80, "new_body", new=body)
    box(pre + "BayWings", [WX0, BY1, ZD - 0.1], WX1 - WX0, BY3 - BY1, 80, "join", body)
    gable(pre + "BayRoof", body, BYM, BAY_RIDGE, half=40.0, sq=120.0)
    box(pre + "AmpLedgeFront", [AXM - 3.5, BY1 - 1.0, ZPCB], 7.0, 3.3, 6.5, "cut", body)
    box(pre + "AmpLedgeBack", [AXM - 3.5, BY2 - 2.3, ZPCB], 7.0, 3.3, 6.5, "cut", body)
    cyl(pre + "AmpGrooveFront", [AXM, SF, ZD - 0.1], 2.55, ZPCB - ZD + 0.1, "Z", "join", body)  # D5.1: a D4 driver
    cyl(pre + "AmpGrooveBack", [AXM, SB, ZD - 0.1], 2.55, ZPCB - ZD + 0.1, "Z", "join", body)   # has 0.55 mm
bay_void("Bay")
comb("BayCut", "Dome", ["Bay"], "cut", keep=False)
cyl("AmpPilotFront", [AXM, SF, ZPCB - 0.1], 0.85, 4.8, "Z", "cut", "Dome")   # blind: 1.8 mm of the 6.5 mm ledge above
cyl("AmpPilotBack", [AXM, SB, ZPCB - 0.1], 0.85, 4.8, "Z", "cut", "Dome")
cyl("BundleHole", [BUNDLE[0], YW - 0.5, BUNDLE[1]], 2.75, BY1 - YW + 1.0, [0, 1, 0], "cut", "Dome")
cyl("PairHole", [PAIR[0], YW - 0.5, PAIR[1]], 1.75, BY1 - YW + 1.0, [0, 1, 0], "cut", "Dome")
# stand-ins: the ND65-4 face down on 1 mm foam (frame, basket D52 x 20, magnet D38 to 43 mm behind the frame)
DZ = ZB + 2.4 + 1.0
box("DriverFrame", [-32, YD - 32, DZ], 64, 64, 2.0, "new_body", new="Driver")
cyl("DriverBasket", [0, YD, DZ], 26, 20, "Z", "join", "Driver")
cyl("DriverMagnet", [0, YD, DZ + 20], 19, 23, "Z", "join", "Driver")
# the two DMA58-PR, mounted from inside on 1 mm foam, cones out, at both ends of their 7 mm stroke: the flange with the
# gasket on its rear, the body D50 x 21, the rod (D3.9, wing nut removed) to 42 mm behind the flange, and the cone and
# surround as a D48 envelope to 9.5 mm in front of the flange
for s_, n in ((1, "R"), (-1, "L")):
    box(f"PrFlange{n}", [XF - TF if s_ > 0 else -XF, YR - 28, ZP - 28], TF, 56, 56, "new_body", new=f"Pr{n}")
    box(f"PrGasket{n}", [XF - TF - 2.0 if s_ > 0 else -XF + TF, YR - 27.75, ZP - 27.75], 2.0, 55.5, 55.5, "join", f"Pr{n}")
    cyl(f"PrBasket{n}", [s_ * (XF - TF + 0.01), YR, ZP], 25, 21.01, [-s_, 0, 0], "join", f"Pr{n}")
    cyl(f"PrRod{n}", [s_ * (XF - TF - 20.99), YR, ZP], 1.95, 21.0, [-s_, 0, 0], "join", f"Pr{n}")
    cyl(f"PrCone{n}", [s_ * (XF - 0.01), YR, ZP], 24, 9.51, [s_, 0, 0], "join", f"Pr{n}")
# power socket stand-ins. Without the amplifier kit, as on the Cube: the 4090 breakout and a plug in it
box("UsbBoardBody", [-10.16, YC + F - 13.97, BZ], 20.32, 13.97, 1.57, "new_body", new="UsbBoard")
box("UsbSocket", [-4.47, YC + F - 7.3, BZ + 1.57], 8.94, 7.3, 3.2, "join", "UsbBoard")
box("UsbPlugBody", [-6.175, YC + F + 0.05, UZ - 3.25], 12.35, 20, 6.5, "new_body", new="UsbPlug")
# with the kit: the PD trigger (Adafruit 5807, board file: 20.32 x 23.495 mm, holes 2.413 and 17.653 mm from its left
# edge and 2.54 mm from its socket edge, the socket 8.94 x 7.35 mm reaching 1.14 mm past that edge) with the 3.5 mm
# terminal block soldered on top at its far end (7.2 x 7 x 8.6 mm, wires in from the front), and a plug in it
TX = -10.033
box("TriggerBoard", [TX, YH - 20.955, BZ], 20.32, 23.495, 1.6, "new_body", new="Trigger")
box("TriggerSocket", [TX + 10.16 - 4.47, YH - 3.667, BZ + 1.6], 8.94, 7.35, 3.2, "join", "Trigger")
box("TriggerTerminal", [TX + 10.16 - 3.6, YH - 16.383 - 3.6, BZ + 1.6], 7.2, 7.0, 8.6, "join", "Trigger")
box("TriggerPlugBody", [TX + 10.16 - 6.175, YH + 3.683 + 0.05, BZ + 3.2 - 3.25], 12.35, 20, 6.5, "new_body", new="TriggerPlug")
# the amplifier module (Pimoroni PIM689, 24 x 20 x 15.3 mm) upside down in its pocket: the board, the speaker terminal
# under its left end (7.5 x 10 x 10 mm, wires in from the left), the 2 x 9 header and its soldered wires on top of its
# right end (to 3.7 mm), the chip and capacitors (1.5 mm)
box("AmpBoard", [AX0 + 0.3, PF, ZPCB - 1.6], 24.0, 20.0, 1.6, "new_body", new="Amp")
box("AmpTerminal", [AX0 + 0.3, BYM - 5.0, ZPCB - 11.6], 7.5, 10.0, 10.01, "join", "Amp")
box("AmpHeader", [AX0 + 0.3 + 19.5, BYM - 9.0, ZPCB - 0.01], 4.5, 18.0, 3.71, "join", "Amp")
box("AmpChips", [AX0 + 0.3 + 6.0, BYM - 7.0, ZPCB - 0.01], 12.0, 14.0, 1.51, "join", "Amp")
# the buck (Waveshare, 33 x 16 x 5.7 mm) on 1 mm foam tape on the right wing's side wall
box("BuckBody", [WX1 - 1.0 - 5.7, BY1 + 1.0, 21.5], 5.7, 16.0, 33.0, "new_body", new="Buck")
# the head's 8 wires through the box: from the hinge's lead hole down beside the driver's magnet, along the baffle
# under the radiators' rods and through the back wall into the bay, up to the amplifier's header
p0 = world(52.0, WZ)
route = [(0.0, p0[0], p0[1]), (22.0, YC - 50.0, 52.0), (30.0, YC - 24.0, 46.0), (31.0, YC - 18.0, 30.0),
         (25.0, YC - 8.0, 26.0), (20.0, YC - 1.0, 26.0), (20.0, YC + 8.0, 26.0), (BUNDLE[0], YC + 36.0, BUNDLE[1]),
         (BUNDLE[0], YC + 50.0, BUNDLE[1]), (BUNDLE[0], YC + 52.0, 37.0)]
for i in range(len(route) - 1):
    a, b = route[i], route[i + 1]
    L = math.dist(a, b)
    if i:   # a ball a little wider than the wires at each bend, so the runs join cleanly
        c("solid.sphere", name=f"HarnessBend{i}", center=[round(v, 4) for v in a], radius=RBEND, operation="join",
          participants=["Harness"])
    cyl(f"HarnessRun{i+1}", list(a), RB, L, [round((b[k] - a[k]) / L, 6) for k in range(3)],
        "new_body" if i == 0 else "join", None if i == 0 else "Harness", "Harness" if i == 0 else None)
# the air in the box: the cavity less the driver, the radiators and the pads
comb("Air", "DomeCav", ["Driver", "PrR", "PrL", "Dome"], "cut", keep=True)
# the seat for the yoke (the Cube's tools: flat seat, two pilots, the wires' lead), cut after the air is measured so the
# yoke checks against it show whether the seat breaks into the box. The dome's front is a cylinder of R 71 where the
# Cube's is a sphere of R 38, so it curves away less beside the seat: a relief (head coordinates, moved like the head)
# clears the yoke's cheeks, and a second one 28 mm wide the boss's upper edge as the head tilts back to 30 degrees.
# The 8-wire bundle (head coordinates too) is a stand-in beside the Cube's own D3 one for four wires: the head's half
# from the module's header P3 (2 x 7, 14 mm above the wires' hole, on the side of the USB ports; its pins and wires to
# 4 mm behind the module) through the cover's hole and the boss to the axis, and the dome's half from the axis through
# the yoke's slot and the dome's lead hole into the box
box("CheekReliefBody", [-18.6, YA - 6.5, -6.2], 37.2, FLOOR - YA + 6.5, 12.4, "new_body", new="CheekRelief")
box("SwingReliefBody", [-14, YA - 17, -19], 28, 24, 38, "new_body", new="SwingRelief")
cyl("BundleHeadBody", [0, 15.5, WZ], RB, YA - 15.5, [0, 1, 0], "new_body", new="BundleHead")
# Keep P2 clear for the radio by taking the amplifier loom up under P3.
cyl("BundleHeadAcross", [0.5, 17.0, WZ], RB, 23.3, "X", "join", "BundleHead")
c("solid.sphere", name="BundleHeadBend1", center=[23.8, 17.0, WZ], radius=RBEND, operation="join", participants=["BundleHead"])
cyl("BundleHeadUp", [23.8, 17.0, WZ], RB, 20.4 - WZ, "Z", "join", "BundleHead")
c("solid.sphere", name="BundleHeadBend2", center=[23.8, 17.0, 20.4], radius=RBEND, operation="join", participants=["BundleHead"])
cyl("BundleHeadToHeader", [23.8, 17.0, 20.4], RB, 4.1, "X", "join", "BundleHead")
box("HeaderPins", [20.9, 14.6, 18.3], 14.0, 4.0, 4.1, "join", "BundleHead")
cyl("BundleDomeBody", [0, YA, WZ], RB, 52.0 - YA, [0, 1, 0], "new_body", new="BundleDome")
moved = ["CheekRelief", "SwingRelief", "BundleHead", "BundleDome"]
c("solid.move", name="ReliefTilt", bodies=moved, angle="-15 deg", axis=[1, 0, 0], origin=[0, 0, 0])
c("solid.move", name="ReliefLift", bodies=moved, translate=[0, 0, Z0])
comb("BossSeat", "Dome", ["SeatCut", "DomePilotR", "DomePilotL", "DomeLead", "CheekRelief", "SwingRelief"], "cut", keep=False)
json.dump({"commands": cmds}, open(OUT + "base.json", "w"), indent=0)

# after the Cube's Hinge step: the head's half of the 8-wire bundle turns with the head
A = world(YA, 0)
hinge_music = [{"command": "solid.move", "params": dict(name="HingeMusic", bodies=["BundleHead"], angle="-hinge",
                axis=[1, 0, 0], origin=[0, round(A[0], 4), round(A[1], 4)])}]
json.dump({"commands": hinge_music}, open(OUT + "hinge_music.json", "w"), indent=0)
allc = []
for part in ("head", "checks", "place", "base", "hinge", "hinge_music"):
    allc += json.load(open(OUT + f"{part}.json"))["commands"]
json.dump({"commands": allc}, open(OUT + "all.json", "w"))

# verify.json: the README's checks, run on the saved design
real = ["Shell", "Cover", "Boss", "Yoke", "Bolt", "WasherHead", "DiscSprings", "WasherR", "WasherL", "Nut", "Module",
        "Adapter", "CamHead", "Flex", "Plug", "Radio", "RadioLead", "RadioTape", "Lower", "Baffle", "Dome", "Driver", "PrR", "PrL"]
kit = real + ["Trigger", "TriggerPlug", "Amp", "Buck", "BundleHead", "BundleDome", "Harness"]
plain = real + ["UsbBoard", "UsbPlug", "WireBoss", "WireDome"]
ver = []
def v(cmd, **p): ver.append({"command": cmd, "params": p})
def probe(name, base, r, h, axis):
    v("solid.cylinder", name=name + "Body", base=[round(q, 4) for q in base], radius=r, height=h, axis=axis,
      operation="new_body", body_name=name)
for h in (-15, -7.5, 0, 7.5, 15):
    v("parameters.change", name="hinge", expression=f"{h} deg")
    # every pair of bodies: overlaps (the two halves of a bundle are one flexible bundle, and the harness continues
    # the dome's half, so those two pairs do overlap) and contacts
    v("inspect.clearance", clearance=0, bodies=kit)
    v("inspect.clearance", clearance=0, bodies=plain)
    v("inspect.clearance", clearance=8, pairs=[
        ["Boss", "Dome"], ["Bolt", "Dome"], ["WasherHead", "Dome"], ["Nut", "Dome"],
        ["BundleHead", "Yoke"], ["BundleHead", "Boss"], ["BundleHead", "Cover"], ["BundleHead", "Module"],
        ["BundleHead", "Adapter"], ["BundleHead", "Flex"], ["BundleDome", "Boss"], ["BundleDome", "Yoke"],
        ["BundleDome", "Dome"], ["WireBoss", "Yoke"], ["WireBoss", "Boss"], ["WireDome", "Boss"], ["WireDome", "Yoke"]])
    v("inspect.clearance", clearance=50, pairs=[["Shell", "Dome"], ["Cover", "Dome"], ["Fov", "Dome"], ["FovWide", "Dome"]])
v("parameters.change", name="hinge", expression="0 deg")
v("inspect.clearance", bodies=["Radio", "RadioLead", "RadioTape"],
  against=["Shell", "Cover", "Module", "Flex", "Adapter", "CamHead", "BundleHead", "WireBoss"], clearance=10)
# probes for single clearances: the right radiator's rod, its body, its cone envelope and the envelope's front face
probe("RodProbe", [XF - TF - 20.99, YR, ZP], 1.95, 21.0, [-1, 0, 0])
probe("BodyProbe", [XF - TF + 0.01, YR, ZP], 25, 21.01, [-1, 0, 0])
probe("ConeProbe", [XF + 0.01, YR, ZP], 24, 9.49, [1, 0, 0])
probe("ConeFrontProbe", [XF + 9.4, YR, ZP], 24, 0.1, [1, 0, 0])
# the bay's void again, and everything outside the dome, for the walls round the bay
saved, cmds = cmds, ver
bay_void("BayProbe", "Probe")
box("OutsideBox", [-90, YC - 90, ZD], 180, 180, 130, "new_body", new="OutsideProbe")
dome_solid("ProbeDome", R, ZD - 1, "ProbeDome")
comb("OutsideCut", "OutsideProbe", ["ProbeDome"], "cut", keep=False)
cmds = saved
v("inspect.clearance", clearance=8, pairs=[["BayProbe", "DomeCav"], ["BayProbe", "OutsideProbe"]])
v("inspect.clearance", clearance=12, pairs=[
    ["PrR", "PrL"], ["RodProbe", "Driver"], ["BodyProbe", "Driver"], ["ConeProbe", "Dome"], ["ConeFrontProbe", "Dome"],
    ["PrR", "Dome"], ["PrL", "Dome"], ["PrR", "Driver"], ["PrL", "Driver"], ["Driver", "Dome"], ["Driver", "Baffle"],
    ["Yoke", "DomeCav"], ["Harness", "Driver"], ["Harness", "PrR"], ["Harness", "PrL"], ["Harness", "Dome"],
    ["Harness", "Baffle"], ["Harness", "Amp"], ["Harness", "Buck"], ["Amp", "Dome"], ["Amp", "Baffle"], ["Amp", "Buck"],
    ["Amp", "Lower"], ["Buck", "Dome"], ["Buck", "Baffle"], ["Trigger", "Lower"], ["Trigger", "Baffle"],
    ["TriggerPlug", "Lower"], ["UsbBoard", "Lower"], ["UsbBoard", "Baffle"], ["UsbPlug", "Lower"], ["Amp", "Trigger"]])
v("inspect.measure", bodies=["Lower", "Baffle", "Dome", "DomeCav", "Driver", "PrR", "PrL", "Yoke", "Trigger", "Amp", "Buck"])
json.dump({"commands": ver}, open(OUT + "verify.json", "w"))
# verify_walls.json: the overhangs and the wall thickness, one printed part at a time (the dome and the bottom part,
# with their hundreds of holes, take tens of minutes each)
ver = []
v("inspect.overhang.report", body="Dome", direction=[0, 0, 1], angle=45)
v("inspect.overhang.report", body="Lower", direction=[0, 0, 1], angle=45)
for body in ("Baffle", "Dome", "Lower"):
    v("browser.visibility", visible=True, items=[body], isolate=True)
    v("inspect.thickness", min=1.6)
json.dump({"commands": ver}, open(OUT + "verify_walls.json", "w"))

# export.json: the printed parts as STEP, and the base's three parts as STL in their print position (already upright;
# moved onto the bed, centred), run on the saved design from this case's folder. meshes_<tag>.json: the meshes the
# render scripts read, run from the folder they should land in
printed = ["Shell", "Cover", "Boss", "Yoke", "Lower", "Baffle", "Dome"]
exp = []
def e(cmd, **p): exp.append({"command": cmd, "params": p})
e("file.export", path="cube-music.step", bodies=printed)
for body, z, name in (("Dome", ZD, "base_dome"), ("Baffle", ZB, "base_baffle"), ("Lower", 0.0, "base_bottom")):
    e("solid.move", name=f"{body}ToBed", bodies=[body], translate=[0, -YC, -z])
    e("file.export", path=f"stl/{name}.stl", bodies=[body])
json.dump({"commands": exp}, open(OUT + "export.json", "w"))
hardware = ["Bolt", "WasherHead", "DiscSprings", "WasherR", "WasherL", "Nut"]
for tag, h in (("0", -15), ("15", 0), ("30", 15)):
    exp = []
    e("parameters.change", name="hinge", expression=f"{h} deg")
    e("file.export", path=f"case_{tag}.stl", bodies=printed[1:])
    e("file.export", path=f"shell_{tag}.stl", bodies=["Shell"])
    e("file.export", path=f"hw_{tag}.stl", bodies=hardware)
    e("file.export", path=f"wires_{tag}.stl", bodies=["BundleHead", "BundleDome", "Harness"])
    e("file.export", path=f"extra_{tag}.stl", bodies=["PrR", "PrL", "Trigger"])
    if tag == "15":   # for render_kit.py: the boards, and the base cut open across the bay
        e("file.export", path="kit_boards.stl", bodies=["Trigger", "Amp", "Buck"])
        e("solid.box", name="KitCut", corner=[-200, round(BYM, 4), -50], length=400, width=200, height=400,
          operation="cut", targets=["Lower", "Baffle", "Dome"])
        e("file.export", path="kit_case.stl", bodies=["Lower", "Baffle", "Dome"])
        e("timeline.delete", features=["KitCut"])
    e("file.export", path=f"radio_{tag}.stl", bodies=["Radio"])
    e("file.export", path=f"radio_lead_{tag}.stl", bodies=["RadioLead"])
    e("file.export", path=f"radio_pad_{tag}.stl", bodies=["RadioTape"])
    # the x >= 0 half
    e("solid.box", name="HalfCut", corner=[-300, -300, -100], length=300, width=800, height=500, operation="cut",
      targets=printed + ["Bolt", "Driver", "Trigger", "Amp"])
    e("file.export", path=f"half_case_{tag}.stl", bodies=printed[1:])
    e("file.export", path=f"half_shell_{tag}.stl", bodies=["Shell"])
    e("file.export", path=f"half_hw_{tag}.stl", bodies=["Bolt", "WasherHead", "DiscSprings", "WasherR"])
    e("file.export", path=f"half_driver_{tag}.stl", bodies=["Driver", "PrR", "Trigger", "Amp", "Buck"])
    json.dump({"commands": exp}, open(OUT + f"meshes_{tag}.json", "w"))
print("base", len(cmds), "all", len(allc), "YC", YC, "front", round(YC - R, 3), "top", ZC + R,
      "PR rods' tips at", XF - TF - 35.0, "(at rest),", XF - TF - 42.0, "(full inward stroke)")
