# Generates the SolidCraft batch for the Cube Music: the Cube's head, camera and hinge (written by the Cube's own
# generator, so those parts stay identical) on a bigger base with a Dayton ND65-4 firing down into a sound chamber and
# two ND65-PR passive radiators facing left and right.
#   python3 gen_music.py <outdir/>      writes head.json, checks.json, place.json, hinge.json (from ../../cube/tools/
#                                       gen_cube.py), base.json (this file) and all.json (new_design + all of them)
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

# shared with the Cube (gen_cube.py): the head's tilt, lift and hinge axis
S, C = math.sin(math.radians(15)), math.cos(math.radians(15))
Z0 = 73.5695
def world(yd, zd):
    return (yd * C + zd * S, -yd * S + zd * C + Z0)

# The base: a round dome like the Cube's (a cylinder rising into a half sphere, a perforated band round its foot), D142.
# Its size is set by the radiators: the two ND65-PR face left and right on one axis so their forces cancel, mounted from
# inside onto flat seats behind grilles in the curved wall. Their rods meet in the middle (2 mm apart at full inward
# stroke), so their mounting faces sit at x = +-49, and the cones' 5 mm outward stroke needs the wall 60 mm out: R 71.
# The driver sits 26 mm forward of the dome's axis and the radiators 5 mm back, so the radiators' rods and weights pass
# behind the driver's magnet and the radiators can sit low (axis 54 mm up); the half sphere then starts at 63 mm and
# clears the head's top edge at 30 degrees. Everything above the box's 45 degree roof is printed solid (infill).
R, WALL = 71.0, 2.4                  # dome radius and wall
RI = R - WALL
YC = round(33.4 * C + R, 4)          # dome axis: its front meets the boss axis 11.5 mm behind the head (as on the Cube)
ZC = 63.0                            # centre of the half sphere; the dome's top at ZC + R = 134
ZB, ZD = 16.0, 18.9                  # top of the bottom part (underside of the baffle); underside of the dome
YD = YC - 26.0                       # driver axis
YR, ZP = YC + 5.0, 54.0              # radiators' axis
X0 = 49.0                            # radiators' frame back (frame 2 mm, gasket 1 mm, seat face at 52)
XS = X0 + 3.0
RIDGE = 119.5                        # the box's roof: 45 degree slopes from a ridge along x above the radiators' axis
YCH = 52.0                           # the box's back wall (a chord at y = YC + YCH); behind it the dome is solid
pads = [(46.0, YC - 42.0), (-46.0, YC - 42.0), (30.0, YC + 58.0), (-30.0, YC + 58.0)]
d = 33 / math.sqrt(2)                # D66 bolt circle at 45 degrees (driver and radiators)
S2 = math.sqrt(2)

def dome_solid(name, r, z0, body):
    """A cylinder of radius r from z0 to ZC with a sphere on top, cut flat at z0 (the sphere reaches below it)."""
    cyl(f"{name}Wall", [0, YC, z0], r, ZC - z0, "Z", "new_body", new=body)
    c("solid.sphere", name=f"{name}Top", center=[0, YC, ZC], radius=r, operation="join", participants=[body])
    box(f"{name}Floor", [-r - 5, YC - r - 5, z0 - 100], 2 * r + 10, 2 * r + 10, 100, "cut", body)

# Lower: floor with a foot ring, sound chamber, deflector, four rows of holes all round; the baffle sits on its rim
cyl("LowerOuter", [0, YC, 2.0], R, ZB - 2.0, "Z", "new_body", new="Lower")
cyl("Foot", [0, YC, 0], R - 0.8, 2.01, "Z", "join", "Lower")
cyl("LowerCavity", [0, YC, 2.4], R - 3.6, ZB - 2.4 + 0.05, "Z", "cut", "Lower")
for i, (x, y) in enumerate(pads):
    cyl(f"Spacer{i+1}", [x, y, 2.3], 4, ZB - 2.3, "Z", "join", "Lower")
cone("Deflector", [0, YD, 2.3], 16, 0.5, 9, "Z", "join", "Lower")
for i, (x, y) in enumerate(pads):
    cyl(f"SpacerHole{i+1}", [x, y, -0.1], 1.7, ZB + 0.2, "Z", "cut", "Lower")
    cyl(f"SpacerCbore{i+1}", [x, y, -0.1], 3.3, 3.4, "Z", "cut", "Lower")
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
skip = []
for k, z in enumerate(rows[:3]):
    phi0 = (k % 2) * 180.0 / N + 0.5 * 360.0 / N + 180.0
    for i in range(1, N):
        a = (phi0 + i * 360.0 / N) % 360.0      # angle from +y (the back) seen as in the seed's formula
        if min(a, 360 - a) < 8.0:
            skip.append([i + 1, f"Hole{k+1}", 0])
c("solid.pattern.circular", name="HolesRound", features=seeds, axis={"origin": [0, YC, 0], "dir": [0, 0, 1]},
  count=N, skip_members=skip)
# power: the Cube's USB-C breakout, its socket face 5.6 mm inside the base's edge as on the Cube
F, BZ = R - 5.6, 4.4
for s_, n in ((1, "R"), (-1, "L")):
    cyl(f"UsbStandoff{n}", [s_ * 7.62, YC + F - 2.64, 2.3], 2.3, BZ - 2.3, "Z", "join", "Lower")
    cyl(f"UsbPilot{n}", [s_ * 7.62, YC + F - 2.64, BZ + 0.1], 0.8, 4.0, [0, 0, -1], "cut", "Lower")
UZ = BZ + 1.57 + 1.6
box("UsbMouthBody", [-7.0, YC + F - 1.0, UZ - 4.0], 14.0, R - F + 3.0, 8.0, "new_body", new="UsbMouth")
c("solid.fillet", name="UsbMouthRound", body="UsbMouth", radius=2.5,
  edges=[[7.0, YC + F + 2, UZ - 4.0], [-7.0, YC + F + 2, UZ - 4.0], [7.0, YC + F + 2, UZ + 4.0], [-7.0, YC + F + 2, UZ + 4.0]])
comb("UsbMouthCut", "Lower", ["UsbMouth"], "cut", keep=False)
c("solid.fillet", name="FootRound", body="Lower", radius=0.5, edges=[[0, YC - R + 0.8, 0]])

# Baffle: a disc as wide as the dome, between the bottom and the dome; carries the ND65-4 face down (64 mm square
# frame, 4 x D4.2 on D66). A 1 mm EVA sheet of the same outline seals the dome to it (pressed to 0.5 mm by the dome's
# floor and its two front pads) and is the driver's gasket too; full width, it keeps 2.7 mm of seal at the corners of
# the floor's notch for the driver's frame
cyl("BaffleDisc", [0, YC, ZB], R, 2.4, "Z", "new_body", new="Baffle")
cyl("DriverHole", [0, YD, ZB - 0.1], 26, 2.6, "Z", "cut", "Baffle")
for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    cyl(f"DriverScrew{i+1}", [sx * d, YD + sy * d, ZB - 0.1], 2.2, 2.6, "Z", "cut", "Baffle")
for i, (x, y) in enumerate(pads):
    cyl(f"BaffleScrew{i+1}", [x, y, ZB - 0.1], 1.7, 2.6, "Z", "cut", "Baffle")
cyl("PowerWireHole", [0, YC + 30.0, ZB - 0.1], 1.75, 2.6, "Z", "cut", "Baffle")

# Dome (the body keeps the Cube's name, so the checks and render batches work for both; base_dome.stl). The box inside
# is the dome's cavity below a 45 degree roof and in front of a back wall; its foot is 4 mm wider inside (a seat for
# the gasket on the baffle), cleared round the driver's frame; flat seats for the radiators fill the sides.
dome_solid("Dome", R, ZD, "Dome")
dome_solid("Inner", RI, ZD - 0.1, "Inner")          # the inside of the wall, for the radiators' front chambers
dome_solid("DomeCav", RI, ZD + 6.0, "DomeCav")
cyl("CavFoot", [0, YC, ZD - 0.1], RI - 4.0, 2.1, "Z", "join", "DomeCav")
cone("CavFootSlope", [0, YC, ZD + 2.0], RI - 4.0, RI, 4.0, "Z", "join", "DomeCav")
box("CavDriverNotch", [-33.5, YD - 33.5, ZD - 0.1], 67, 67, 4.0, "join", "DomeCav")
sq = 200.0
box("RoofKeepBody", [-R - 10, YR - sq / 2, RIDGE - sq / S2 - sq / 2], 2 * R + 20, sq, sq, "new_body", new="RoofKeep")
c("solid.move", name="RoofKeepTurn", bodies=["RoofKeep"], angle="45 deg", axis=[1, 0, 0], origin=[0, YR, RIDGE - sq / S2])
comb("Roof", "DomeCav", ["RoofKeep"], "intersect", keep=False)
box("BackWall", [-R - 5, YC + YCH, ZD - 5], 2 * R + 10, R, 150, "cut", "DomeCav")
for s_, n in ((1, "R"), (-1, "L")):
    box(f"PrSeatBlock{n}", [XS if s_ > 0 else -R - 5, YR - 34.0, ZD - 5], R + 5 - XS, 68.0, ZP + 45.0 - ZD + 5, "cut", "DomeCav")
comb("DomeHollow", "Dome", ["DomeCav"], "cut", keep=True)
for i, (x, y) in enumerate(pads):
    if y < YC:   # the front pair stands in the box; the back pair's pilots go into the solid behind the back wall
        cyl(f"DomePad{i+1}", [x, y, ZD], 4, 10, "Z", "join", "Dome")
        cone(f"DomePadTaper{i+1}", [x, y, ZD + 9.99], 4, 0.5, 3.5, "Z", "join", "Dome")
    cyl(f"DomePadPilot{i+1}", [x, y, ZD - 0.1], 1.25, 10.1, "Z", "cut", "Dome")
# radiators: each seat is a 3 mm plate with a D59 hole (the surround passes through it at full stroke); in front of it
# a chamber reaching to the wall, round with a 45 degree roof (it prints upright), and the wall in front of the cone is
# the grille: seven rings of D2 holes at 3.6 mm round a centre hole (1.6 mm webs, 173 holes, 543 mm2 open)
for s_, n in ((1, "R"), (-1, "L")):
    cyl(f"PrPlateHole{n}", [s_ * (XS - 0.1), YR, ZP], 29.5, 3.2, [s_, 0, 0], "cut", "Dome")
    x0 = XS + 3.0 if s_ > 0 else -R - 5
    cyl(f"PrChamberRound{n}", [s_ * (XS + 3.0), YR, ZP], 29.5, R + 5 - XS - 3.0, [s_, 0, 0], "new_body", new=f"PrChamber{n}")
    box(f"PrChamberRoof{n}", [x0, YR - 29.5, ZP - 29.5], R + 5 - XS - 3.0, 59.0, 59.0, "new_body", new=f"PrRoof{n}")
    c("solid.move", name=f"PrChamberRoofTurn{n}", bodies=[f"PrRoof{n}"], angle="45 deg", axis=[1, 0, 0], origin=[0, YR, ZP])
    box(f"PrChamberRoofLow{n}", [x0 - 1, YR - 50, ZP - 60], R + 7 - XS - 3.0, 100, 60, "cut", f"PrRoof{n}")
    comb(f"PrChamberJoin{n}", f"PrChamber{n}", [f"PrRoof{n}"], "join", keep=False)
    comb(f"PrChamberInside{n}", f"PrChamber{n}", ["Inner"], "intersect", keep=s_ > 0)   # the second one uses it up
    comb(f"PrChamberCut{n}", "Dome", [f"PrChamber{n}"], "cut", keep=False)
    for i, (sy, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        cyl(f"PrPilot{n}{i+1}", [s_ * (XS - 0.1), YR + sy * d, ZP + sz * d], 1.7, 8.1, [s_, 0, 0], "cut", "Dome")
    cyl(f"Grille{n}0", [s_ * (XS + 6.0), YR, ZP], 1.0, R + 4 - XS - 6.0, [s_, 0, 0], "cut", "Dome")
    for k in range(1, 8):
        rk = 3.6 * k
        cyl(f"Grille{n}{k}", [s_ * (XS + 6.0), YR, ZP + rk], 1.0, R + 4 - XS - 6.0, [s_, 0, 0], "cut", "Dome")
        c("solid.pattern.circular", name=f"GrilleRing{n}{k}", features=[f"Grille{n}{k}"],
          axis={"origin": [0, YR, ZP], "dir": [1, 0, 0]}, count=int(2 * math.pi * rk / 3.6))
# stand-ins: the ND65-4 face down on 1 mm foam (frame, basket D52 x 20, magnet D38 to 43 mm behind the frame)
DZ = ZB + 2.4 + 1.0
box("DriverFrame", [-32, YD - 32, DZ], 64, 64, 2.0, "new_body", new="Driver")
cyl("DriverBasket", [0, YD, DZ], 26, 20, "Z", "join", "Driver")
cyl("DriverMagnet", [0, YD, DZ + 20], 19, 23, "Z", "join", "Driver")
# the two ND65-PR, mounted from inside on 1 mm foam, cones out: the frame (2 mm), the cone and surround at full outward
# stroke (D56 to 7.5 mm and D44 to 10 mm in front of the frame's back), basket D52 x 20, and the rod with its 4.3 g
# disc (taken as D20) to 43 mm behind the frame plus 5 mm of inward stroke
for s_, n in ((1, "R"), (-1, "L")):
    box(f"PrFrame{n}", [X0 if s_ > 0 else -X0 - 2, YR - 32, ZP - 32], 2, 64, 64, "new_body", new=f"Pr{n}")
    cyl(f"PrSurround{n}", [s_ * (X0 + 1), YR, ZP], 28, 6.5, [s_, 0, 0], "join", f"Pr{n}")
    cyl(f"PrCone{n}", [s_ * (X0 + 1), YR, ZP], 22, 9.0, [s_, 0, 0], "join", f"Pr{n}")
    cyl(f"PrBasket{n}", [s_ * X0, YR, ZP], 26, 20, [-s_, 0, 0], "join", f"Pr{n}")
    cyl(f"PrRod{n}", [s_ * (X0 - 20), YR, ZP], 10, 28, [-s_, 0, 0], "join", f"Pr{n}")
# power socket stand-ins, as on the Cube
box("UsbBoardBody", [-10.16, YC + F - 13.97, BZ], 20.32, 13.97, 1.57, "new_body", new="UsbBoard")
box("UsbSocket", [-4.47, YC + F - 7.3, BZ + 1.57], 8.94, 7.3, 3.2, "join", "UsbBoard")
box("UsbPlugBody", [-6.175, YC + F + 0.05, UZ - 3.25], 12.35, 20, 6.5, "new_body", new="UsbPlug")
# the air in the box: the cavity less the driver, the radiators and the pads
comb("Air", "DomeCav", ["Driver", "PrR", "PrL", "Dome"], "cut", keep=True)
# the seat for the yoke (the Cube's tools: flat seat, two pilots, the wires' lead), cut after the air is measured so the
# yoke checks against it show whether the seat breaks into the box. The dome's front is a cylinder of R 71 where the
# Cube's is a sphere of R 38, so it curves away less beside the seat: a relief (head coordinates, moved like the head)
# clears the yoke's cheeks, and a second one 28 mm wide the boss's upper edge as the head tilts back to 30 degrees
YA, FLOOR = 28.4, 21.9 + 11.5 + 3.5
box("CheekReliefBody", [-18.6, YA - 6.5, -6.2], 37.2, FLOOR - YA + 6.5, 12.4, "new_body", new="CheekRelief")
box("SwingReliefBody", [-14, YA - 17, -19], 28, 24, 38, "new_body", new="SwingRelief")
c("solid.move", name="ReliefTilt", bodies=["CheekRelief", "SwingRelief"], angle="-15 deg", axis=[1, 0, 0], origin=[0, 0, 0])
c("solid.move", name="ReliefLift", bodies=["CheekRelief", "SwingRelief"], translate=[0, 0, Z0])
comb("BossSeat", "Dome", ["SeatCut", "DomePilotR", "DomePilotL", "DomeLead", "CheekRelief", "SwingRelief"], "cut", keep=False)

json.dump({"commands": cmds}, open(OUT + "base.json", "w"), indent=0)
allc = [{"command": "new_design", "params": {}}]
for part in ("head", "checks", "place", "base", "hinge"):
    allc += json.load(open(OUT + f"{part}.json"))["commands"]
json.dump({"commands": allc}, open(OUT + "all.json", "w"))
print("base", len(cmds), "all", len(allc), "YC", YC, "front", round(YC - R, 3), "top", ZC + R, "PR rods' tips at", X0 - 43, "(at rest)")
