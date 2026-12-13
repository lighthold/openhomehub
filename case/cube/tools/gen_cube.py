# Generates SolidCraft batch JSON for Cube v5: a square head (Waveshare ESP32-P4-WIFI6-Touch-LCD-4B) held by a round
# boss in the middle of its back in front of a domed speaker base, in the way of Apple's HomeView. The head and the boss
# are built in device coordinates (x right, y back, z up the screen; glass front y = 0, module centre x = z = 0), then
# tilted back by TILT and lifted by Z0 into world coordinates (the base's foot ring at z = 0), where the base is built.
# The base's bottom part stands on a solid plinth under it (the desk is z = -T_PL): its weight and its footprint, with
# the dome's solid back, keep the Cube standing when the screen is tapped; nothing loose.
import json, math, sys
OUT = sys.argv[2] if len(sys.argv) > 2 else "./"  # folder for the batch files (gen_music.py always passes one)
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

TILT = 15.0
S, C = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
G, MD = 43.25, 14.5                      # module half size (86.5 square glass front) and depth (Waveshare drawing)
PLAY, WALL, LIP = 0.2, 2.0, 1.5
I = G + PLAY                              # inside of the walls
O = I + WALL                              # outside
OPEN = G - 1.5                            # screen opening (the lip covers 1.5 mm of glass)
ZC = 48.65                                # camera lens axis (SC2336 head 10 x 10 with its flex up, resting on the module)
ZT = 2 * ZC - OPEN + 0.1                  # top outside: the lens is centred in the band above the opening
IZT = ZT - WALL
CIN, BACK = 19.5, 21.9                    # cover's inner face, back face of shell and cover
RC, RC_TOP = 5.0, 9.0                    # only the camera band has room to soften the corners beyond R5
BOSS_R, BOSS_OUT, SEAT = 15.0, 11.5, 3.5  # boss radius, gap from the head to the dome's seat, depth of the seat
# hinge: a horizontal M4 bolt along x through the boss's tongue and the yoke's two cheeks (device coordinates)
YA = 28.4                                 # hinge axis: y in the head's frame, z = 0
RT, RTR, RCH = 5.0, 5.5, 5.5              # tongue radius round the axis, the yoke's trough for it, the cheeks' radius
XT, XC, XO = 12.0, 12.9, 17.9             # the tongue's half width; the cheeks from XC to XO (a 0.8 mm washer each side)
WZ = -7.0                                 # the four wires cross the hinge 7 mm below the axis
FLOOR = BACK + BOSS_OUT + SEAT            # the dome's seat, where the yoke's back sits
LOW = 24.0                                # lowest edge of the head above the desk
Z0 = LOW + BACK * S + O * C
R, RI = 38.0, 35.6                        # dome outside / inside radius
# the boss axis runs along the head's y; the dome's centre lies on it so the boss meets the dome square
B = (BACK * C, Z0 - BACK * S)             # back centre of the head (world y, z)
YC = B[0] + (BOSS_OUT + R) * C
ZS = B[1] - (BOSS_OUT + R) * S            # height of the dome's centre (top of the round part)
def world(yd, zd):
    return (yd * C + zd * S, -yd * S + zd * C + Z0)

# the base's stack: the bottom part up to ZB, the 2.4 mm baffle, a 1 mm EVA gasket pressed to 0.5 mm, the dome from ZD
ZB, ZD = 16.0, 18.9
# the dome's solid back (base): behind a plane PY mm behind the dome's axis (clear of the driver's lugs), less the
# driver's space RK, from the dome's rim ZL0 up; the base's back two screw posts move to the sides, in front of the lugs
PY, RK, ZL0 = 4.4, 28.0, ZD
SIDE_POST = (31.0, -8.0)                  # (x, y - YC) of the two side posts, mirrored
# the plinth under the bottom part: T_PL thick, round at the back (R_PL about the dome's axis), straight at the front
# (PL_YF, world y) under the head, with R PL_RC corners
T_PL, R_PL, PL_YF, PL_RC = 5.0, 41.0, 24.0, 30.0


def back_fill(name, body, y0, z0):
    """The dome's inside (D2*RI cylinder, half sphere on top) behind y0, above z0, less the driver's space (a D2*RK
    cylinder up to the magnet's top, a 45 degree cone above)."""
    cyl(name + "Cyl", [0, YC, z0], RI, ZS - z0, "Z", "new_body", new=body)
    c("solid.sphere", name=name + "Top", center=[0, round(YC, 4), round(ZS, 4)], radius=RI, operation="join",
      participants=[body])
    box(name + "Front", [-40, YC - 40, z0 - 1], 80, 40 + y0, 90, "cut", body)
    cyl(name + "KeepCyl", [0, YC, z0 - 0.1], RK, ZS - z0 + 0.1, "Z", "new_body", new=body + "Keep")
    cone(name + "KeepCone", [0, YC, ZS], RK, 0.01, RK - 0.01, "Z", "join", body + "Keep")
    comb(name + "Keep", body, [body + "Keep"], "cut", keep=False)


part = sys.argv[1]
if part == "head":
    box("Outer", [-O, -LIP, -O], 2 * O, BACK + LIP, ZT + O, "new_body", new="Shell")
    k = RC * (1 - 1 / math.sqrt(2))
    kt = RC_TOP * (1 - 1 / math.sqrt(2))
    c("solid.fillet", name="CornerRound", body="Shell", radius=RC_TOP, edges=[[O, 10, ZT], [-O, 10, ZT]])
    c("solid.fillet", name="BottomRound", body="Shell", radius=RC, edges=[[O, 10, -O], [-O, 10, -O]])
    def loop(y):
        return [[0, y, ZT], [0, y, -O], [O, y, 6], [-O, y, 6], [O - kt, y, ZT - kt], [-O + kt, y, ZT - kt],
                [O - k, y, -O + k], [-O + k, y, -O + k]]
    c("solid.fillet", name="FrontRound", body="Shell", radius=2, edges=loop(-LIP))
    c("solid.fillet", name="BackRound", body="Shell", radius=1, edges=loop(BACK))
    box("CavityBox", [-I, 0, -I], 2 * I, BACK + 1, IZT + I, "new_body", new="Cav")
    c("solid.fillet", name="CavBottom", body="Cav", radius=1.2, edges=[[I, 10, -I], [-I, 10, -I]])
    c("solid.fillet", name="CavTop", body="Cav", radius=RC_TOP - WALL, edges=[[I, 10, IZT], [-I, 10, IZT]])
    comb("Hollow", "Shell", ["Cav"], "cut", keep=False)
    box("Window", [-OPEN, -LIP - 1, -OPEN], 2 * OPEN, LIP + 1.5, 2 * OPEN, "cut", "Shell")
    c("solid.fillet", name="WindowCorners", body="Shell", radius=RC, edges=[[OPEN, -0.75, OPEN], [-OPEN, -0.75, OPEN],
      [OPEN, -0.75, -OPEN], [-OPEN, -0.75, -OPEN]])
    # camera: SC2336 (Espressif kit camera) with its flex up, lens front in the glass plane
    box("CamBlock", [-8.1, 0, I], 16.2, 10.5, IZT - I + 0.4, "join", "Shell")
    cone("CamCone", [0, 0.2, ZC], 2.75, 4.05, 1.8, [0, -1, 0], "cut", "Shell")
    cyl("CamRing", [0, 0, ZC], 4.45, 2.7, [0, 1, 0], "cut", "Shell")
    cyl("CamThread", [0, 2.6, ZC], 4.9, 2.5, [0, 1, 0], "cut", "Shell")
    box("CamHolder", [-5.2, 5.0, ZC - 5.3], 10.4, 7, 10.5, "cut", "Shell")
    box("FlexSlot", [-4.6, 5.0, ZC + 4.9], 9.2, 12.2, 1.1, "cut", "Shell")
    box("RibLeft", [-5.3, 5.3, ZC - 0.5], 0.45, 2.7, 1, "join", "Shell")
    box("RibRight", [4.85, 5.3, ZC - 0.5], 0.45, 2.7, 1, "join", "Shell")
    # Flat land for removable H2 tape, grown from the front wall so the shell still prints face down.
    box("RadioLand", [15, 0, IZT - 0.6], 12, 18.75, 0.7, "join", "Shell")
    # two bosses in the band for the cover's top screws
    for s, n in ((1, "R"), (-1, "L")):
        cyl(f"Boss{n}", [s * 38, 0, ZC], 3.25, CIN, [0, 1, 0], "join", "Shell")
        cyl(f"Pilot{n}", [s * 38, CIN + 0.1, ZC], 1.25, 10.1, [0, -1, 0], "cut", "Shell")
    box("HookGroove", [-40.6, 14.2, -I - 1.1], 81.2, 18.6 - 14.2, 1.11, "cut", "Shell")
    # right side, where the module has its ports, buttons and microphones (Waveshare drawing dim.dxf)
    box("UsbHole", [I - 0.5, 8.3 - 4.75, -15.0 - 7], WALL + 1, 9.5, 14, "cut", "Shell")       # USB-C (UART): power and flashing
    for nm, z in (("MicHole1", 29.75), ("LedHole", 8.0), ("MicHole2", -30.75)):
        cyl(nm, [I - 0.1, 7.2, z], 0.75, WALL + 0.3, "X", "cut", "Shell")
    for nm, z in (("Boot", 23.0), ("Reset", 13.5)):
        cyl(f"{nm}PinHole", [I - 0.1, 7.25, z], 1.1, WALL + 0.3, "X", "cut", "Shell")
        box(f"{nm}Groove", [I - 0.01, 7.25 - 3.0, z - 3.0], 1.21, BACK - 4.25 + 0.1, 6, "cut", "Shell")
    # Cover: inset back plate, hook at the bottom, two screws at the top, pads on the module's back
    box("CoverPlate", [-G, CIN, -G], 2 * G, BACK - CIN, IZT - PLAY + G, "new_body", new="Cover")
    c("solid.fillet", name="CoverBottom", body="Cover", radius=1.0, edges=[[G, 20.7, -G], [-G, 20.7, -G]])
    c("solid.fillet", name="CoverTop", body="Cover", radius=RC_TOP - WALL - PLAY, edges=[[G, 20.7, IZT - PLAY], [-G, 20.7, IZT - PLAY]])
    box("HookBar", [-40, 15.0, -G], 80, CIN - 15.0 + 0.01, 3, "join", "Cover")
    box("HookLip", [-40, 15.0, -I - 0.6], 80, 3.3, 0.81, "join", "Cover")
    # the cover's lower back edge is raised 1.2 mm across its width, so the head's floor behind the hook clears it while
    # the head swings shut
    box("SwingRelief", [-G - 0.1, CIN - 0.1, -G - 0.1], 2 * G + 0.2, BACK - CIN + 0.2, 1.2, "cut", "Cover")
    box("BarRelief", [-40.1, 18.3, -G - 0.1], 80.2, CIN - 18.3 + 0.2, 0.9, "cut", "Cover")   # over the groove's back wall
    for s, n in ((1, "R"), (-1, "L")):
        cyl(f"TopScrew{n}", [s * 38, CIN - 0.1, ZC], 1.7, BACK - CIN + 0.2, [0, 1, 0], "cut", "Cover")
    for i, (x, z) in enumerate(((29, 31), (29, -31), (-29, -31), (-29, 31))):
        cyl(f"Pad{i+1}", [x, CIN + 0.01, z], 3.0, CIN + 0.01 - 15.1, [0, -1, 0], "join", "Cover")
    for i, (x, z) in enumerate(((8, 10), (-8, 10), (-8, -10), (8, -10))):
        cyl(f"BossScrew{i+1}", [x, CIN - 0.1, z], 1.7, BACK - CIN + 0.2, [0, 1, 0], "cut", "Cover")
        cone(f"BossSink{i+1}", [x, CIN - 0.01, z], 2.95, 1.6, 1.36, [0, 1, 0], "cut", "Cover")
    cyl("CoverLead", [0, CIN - 0.1, WZ], 2.5, BACK - CIN + 0.2, [0, 1, 0], "cut", "Cover")
    # Boss: the head's half of the hinge, a D30 disc cut to 24 mm wide whose back ends in a tongue round the axis; a
    # window through its middle (with a sleeve round the bolt) lets the wires pass under the axis
    cyl("BossBody", [0, BACK, 0], BOSS_R, YA - BACK, [0, 1, 0], "new_body", new="Boss")
    for s_, n in ((1, "R"), (-1, "L")):
        box(f"BossFlat{n}", [XT if s_ > 0 else -XT - 4, BACK - 0.1, -BOSS_R - 1], 4, YA - BACK + 0.2, 2 * BOSS_R + 2, "cut", "Boss")
    cyl("Tongue", [-XT, YA, 0], RT, 2 * XT, "X", "join", "Boss")
    box("BossWindow", [-3, BACK - 0.1, -11], 6, YA - BACK + RT + 0.2, 22, "cut", "Boss")
    cyl("Sleeve", [-3.05, YA, 0], 4.5, 6.1, "X", "join", "Boss")
    cyl("BossBore", [-XT - 0.1, YA, 0], 2.2, 2 * XT + 0.2, "X", "cut", "Boss")
    for i, (x, z) in enumerate(((8, 10), (-8, 10), (-8, -10), (8, -10))):
        cyl(f"CoverPilot{i+1}", [x, BACK - 0.1, z], 1.25, 6.1, [0, 1, 0], "cut", "Boss")
    # Yoke: the dome's half, sunk in the seat and screwed to the dome; V faces 15 degrees either side of the boss's back
    # face are the end stops (0 and 30 degrees), a trough takes the tongue and two cheeks carry the bolt
    cyl("YokeBase", [0, YA, 0], BOSS_R, FLOOR - YA, [0, 1, 0], "new_body", new="Yoke")
    box("StopUpBody", [-25, YA - 30, 0], 50, 30, 30, "new_body", new="StopUp")
    c("solid.move", name="StopUpTurn", bodies=["StopUp"], angle="-15 deg", axis=[1, 0, 0], origin=[0, YA, 0])
    box("StopDownBody", [-25, YA - 30, -30], 50, 30, 30, "new_body", new="StopDown")
    c("solid.move", name="StopDownTurn", bodies=["StopDown"], angle="15 deg", axis=[1, 0, 0], origin=[0, YA, 0])
    comb("StopFaces", "Yoke", ["StopUp", "StopDown"], "cut", keep=False)
    for s_, n in ((1, "R"), (-1, "L")):
        x0 = XC if s_ > 0 else -XO
        cyl(f"Cheek{n}", [x0, YA, 0], RCH, XO - XC, "X", "join", "Yoke")
        box(f"CheekArm{n}", [x0, YA, -RCH], XO - XC, 7.0, 2 * RCH, "join", "Yoke")
    cyl("Trough", [-XC, YA, 0], RTR, 2 * XC, "X", "cut", "Yoke")
    cyl("YokeBore", [-XO - 1, YA, 0], 2.2, 2 * XO + 2, "X", "cut", "Yoke")
    box("WireSlot", [-3, YA - 1, -11], 6, FLOOR - YA + 1.1, 8, "cut", "Yoke")
    for s_, n in ((1, "R"), (-1, "L")):
        cyl(f"YokeScrew{n}", [s_ * 7, YA + 5.4, 0], 1.7, FLOOR - YA - 5.3, [0, 1, 0], "cut", "Yoke")
        cone(f"YokeSink{n}", [s_ * 7, YA + 5.0, 0], 3.6, 1.6, 2.0, [0, 1, 0], "cut", "Yoke")
    # a D7.2 recess over each countersink through the trough's curved floor, so a D6 screwdriver reaches the head
    for s_, n in ((1, "R"), (-1, "L")):
        cyl(f"YokeRecess{n}", [s_ * 7, YA + 5.01, 0], 3.6, 4.0, [0, -1, 0], "cut", "Yoke")
    c("sketch.create", plane="YZ", offset=str(-XO), name="NutPocketSketch")
    c("sketch.draw.dimensioned", command="sketch.polygon.circumscribed", params=dict(center=[YA, 0], radius=3.55, sides=6, angle=0), as_drawn=True)
    c("sketch.constraint.fix", entity="c1.center")
    c("sketch.constraint.vertical", line="l3")
    c("sketch.finish")
    c("solid.extrude", name="NutPocket", distance=3.0, operation="cut", targets=["Yoke"])
    # a 1 mm recess in the right cheek takes the washer and the disc springs under the bolt's head
    cyl("HeadRecess", [XO - 1.0, YA, 0], 5.0, 1.1, "X", "cut", "Yoke")
    # hardware stand-ins: M4 x 40 button head bolt on a DIN 125 washer and two DIN 2093 8 x 4.2 x 0.3 disc springs
    # (at their working load), a washer either side of the tongue, nylock nut in the pocket; the wires, in two halves
    # that meet under the axis
    HU = XO - 1.0 + 0.8 + 0.72                  # underside of the bolt's head
    cyl("BoltShank", [HU - 40, YA, 0], 2.0, 40, "X", "new_body", new="Bolt")
    cyl("BoltHead", [HU, YA, 0], 3.8, 2.2, "X", "join", "Bolt")
    cyl("WasherHeadBody", [XO - 1.0, YA, 0], 4.5, 0.8, "X", "new_body", new="WasherHead")
    cyl("WasherHeadHole", [XO - 1.1, YA, 0], 2.2, 1.0, "X", "cut", "WasherHead")
    cyl("DiscSpringsBody", [XO - 0.2, YA, 0], 4.0, 0.72, "X", "new_body", new="DiscSprings")
    cyl("DiscSpringsHole", [XO - 0.3, YA, 0], 2.1, 0.92, "X", "cut", "DiscSprings")
    for s_, n in ((1, "R"), (-1, "L")):
        cyl(f"Washer{n}Body", [XT + 0.05 if s_ > 0 else -XT - 0.85, YA, 0], 4.5, 0.8, "X", "new_body", new=f"Washer{n}")
        cyl(f"Washer{n}Hole", [XT - 0.05 if s_ > 0 else -XT - 0.95, YA, 0], 2.2, 1.0, "X", "cut", f"Washer{n}")
    c("sketch.create", plane="YZ", offset=str(-XO - 2.0), name="NutSketch")
    c("sketch.draw.dimensioned", command="sketch.polygon.circumscribed", params=dict(center=[YA, 0], radius=3.5, sides=6, angle=0), as_drawn=True)
    c("sketch.constraint.fix", entity="c1.center")
    c("sketch.constraint.vertical", line="l3")
    c("sketch.finish")
    c("solid.extrude", name="NutBody", distance=5.0, operation="new_body", body_name="Nut")
    cyl("NutHole", [-XO - 2.1, YA, 0], 2.05, 5.2, "X", "cut", "Nut")
    cyl("WireHeadSide", [0, 15.5, WZ], 1.5, YA - 15.5, [0, 1, 0], "new_body", new="WireBoss")
    cyl("WireDomeSide", [0, YA, WZ], 1.5, 18.0, [0, 1, 0], "new_body", new="WireDome")
    # tools for the dome (device coordinates, moved with the head): the flat seat, two pilots and the lead hole
    L = BOSS_OUT + SEAT
    cyl("SeatCutBody", [0, BACK + L, 0], BOSS_R + 0.2, 30, [0, -1, 0], "new_body", new="SeatCut")
    for s, n in ((1, "R"), (-1, "L")):
        cyl(f"DomePilotBody{n}", [s * 7, BACK + L - 0.1, 0], 1.25, 10.1, [0, 1, 0], "new_body", new=f"DomePilot{n}")
    cyl("DomeLeadBody", [0, BACK + L - 0.1, WZ], 2.5, 16, [0, 1, 0], "new_body", new="DomeLead")
elif part == "checks":
    # stand-ins: the module (drawing: 86.5 x 86.5 x 14.5, corners R1), the camera adapter on its back, the camera head
    box("ModuleBody", [-G, 0, -G], 2 * G, MD, 2 * G, "new_body", new="Module")
    c("solid.fillet", name="ModuleCorners", body="Module", radius=1.0, edges=[[G, 7, G], [-G, 7, G], [G, 7, -G], [-G, 7, -G]])
    for nm, z in (("Boot", 23.0), ("Reset", 13.5)):   # buttons: 0.9 mm proud of the right side
        box(f"{nm}Button", [G - 0.01, 7.25 - 2.0, z - 2.5], 0.91, 4, 5, "join", "Module")
    # Optional ESP32-H2-Zero above the module. Allow 5.5 mm total thickness and 1.5 mm USB overhang.
    box("RadioTapeBody", [15, 3.75, IZT - 1.6], 12, 12, 1, "new_body", new="RadioTape")
    box("RadioBoard", [9.25, 0.75, 50.45], 23.5, 18, 1.6, "new_body", new="Radio")
    box("RadioDevices", [9.25, 0.75, 46.55], 16, 18, 4, "join", "Radio")
    box("RadioUSB", [25, 4.75, 46.55], 9.25, 10, 4, "join", "Radio")
    # Swept space for four leads gathered under the USB end, then down to the inner header P2.
    box("RadioPins", [7.1, 14.6, 18.3], 13.6, 4, 4.1, "new_body", new="RadioLead")
    box("RadioDown", [16.5, 15.75, 22], 2, 2, 23.9, "join", "RadioLead")
    box("RadioAcross", [18, 15.75, 43.9], 13.5, 2, 2, "join", "RadioLead")
    box("RadioGather", [29.5, 1.75, 43.9], 2, 14.5, 2, "join", "RadioLead")
    for nm, y in (("Front", 1.75), ("Back", 15.75)):
        box(f"RadioSolder{nm}", [29.5, y, 45.8], 2, 2, 4.65, "join", "RadioLead")
    # camera adapter below the module's camera slot (x -13.5..14.5, z 27.5..32.5), left of its pin header
    box("AdapterBody", [-28, 15.0, 3.5], 32, 4, 24, "new_body", new="Adapter")
    cyl("HeadRing", [0, 0, ZC], 4.25, 1.2, [0, 1, 0], "new_body", new="CamHead")
    cyl("HeadNeck", [0, 1.2, ZC], 3.85, 1.45, [0, 1, 0], "join", "CamHead")
    cyl("HeadThread", [0, 2.65, ZC], 4.65, 2.4, [0, 1, 0], "join", "CamHead")
    box("HeadHolder", [-5, 5.05, ZC - 5], 10, 3.62, 10, "join", "CamHead")
    box("FlexTop", [-4.2, 5.2, ZC + 5.35], 8.4, 11.0, 0.5, "new_body", new="Flex")
    box("FlexDown", [-4.2, 15.7, 27.5], 8.4, 0.5, ZC + 5.85 - 27.5, "join", "Flex")
    box("Plug", [G, 8.27 - 3.25, -15.04 - 6], 20, 6.5, 12, "new_body", new="Plug")   # 90 degree plug in the real port
    for nm, half in (("Fov", 33.0), ("FovWide", 40.0)):
        cone(f"{nm}Cone", [0, 2.0, ZC], 1.15, round(1.15 + 25 * math.tan(math.radians(half)), 3), 25, [0, -1, 0], "new_body", new=nm)
        box(f"{nm}Start", [-30, -0.1, ZC - 30], 60, 3, 60, "cut", nm)
elif part == "place":
    names = ["Shell", "Cover", "Boss", "Yoke", "Bolt", "WasherHead", "DiscSprings", "WasherR", "WasherL", "Nut", "WireBoss",
             "WireDome", "SeatCut", "DomePilotR", "DomePilotL", "DomeLead", "Module", "Adapter", "CamHead", "Flex",
             "Plug", "Fov", "FovWide", "Radio", "RadioTape", "RadioLead"]
    c("solid.move", name="Tilt", bodies=names, angle=f"{-TILT} deg", axis=[1, 0, 0], origin=[0, 0, 0])
    c("solid.move", name="Lift", bodies=names, translate=[0, 0, round(Z0, 4)])
elif part == "base":
    q = 32 / math.sqrt(2)
    bx, by = SIDE_POST
    posts = [(q, YC - q), (-q, YC - q), (bx, YC + by), (-bx, YC + by)]
    # Lower: floor with a foot ring, sound chamber, deflector, four rows of holes all round
    cyl("LowerOuter", [0, YC, 2.0], R, 14.0, "Z", "new_body", new="Lower")
    cyl("Foot", [0, YC, 0], R - 0.8, 2.01, "Z", "join", "Lower")
    # the plinth: a solid slab under the foot ring, part of the bottom part; R3 round its top edge, R0.6 at the bed
    cyl("PlinthRound", [0, YC, -T_PL], R_PL, T_PL, "Z", "new_body", new="Plinth")
    box("PlinthFront", [-R_PL, PL_YF, -T_PL], 2 * R_PL, YC - PL_YF, T_PL, "join", "Plinth")
    c("solid.fillet", name="PlinthCorners", body="Plinth", radius=PL_RC,
      edges=[[R_PL, PL_YF, -T_PL / 2], [-R_PL, PL_YF, -T_PL / 2]])
    c("solid.fillet", name="PlinthTopRound", body="Plinth", radius=3.0, edges=[[0, PL_YF, 0]])
    c("solid.fillet", name="PlinthBedRound", body="Plinth", radius=0.6, edges=[[0, PL_YF, -T_PL]])
    comb("PlinthJoin", "Lower", ["Plinth"], "join", keep=False)
    cyl("LowerCavity", [0, YC, 2.4], 34.4, 13.7, "Z", "cut", "Lower")
    for i, (x, y) in enumerate(posts):
        cyl(f"Spacer{i+1}", [x, y, 2.3], 4, 16.0 - 2.3, "Z", "join", "Lower")
    cone("Deflector", [0, YC, 2.3], 11, 0.5, 12, "Z", "join", "Lower")
    for i, (x, y) in enumerate(posts):
        cyl(f"SpacerHole{i+1}", [x, y, -T_PL - 0.1], 1.7, 16.2 + T_PL, "Z", "cut", "Lower")
        cyl(f"SpacerCbore{i+1}", [x, y, -T_PL - 0.1], 3.6, 3.4 + T_PL, "Z", "cut", "Lower")   # D7.2: a D6 driver
    N = 66
    rows = (4.6, 7.6, 10.6, 13.6)
    seeds = []
    for k, z in enumerate(rows):
        phi = math.radians((k % 2) * 180.0 / N + 0.5 * 360.0 / N + 180.0)   # seeds at the front
        nm = f"Hole{k+1}"
        seeds.append(nm)
        cyl(nm, [38.6 * math.sin(phi), YC + 38.6 * math.cos(phi), z], 1.0, 4.8,
            [round(-math.sin(phi), 6), round(-math.cos(phi), 6), 0], "cut", "Lower")
    # the copies turn counter-clockwise seen from above, so copy k sits (k - 1) * 360 / N clockwise of the seed's front
    # position; leave out the lower three rows round the power socket at the back (rows 1 and 3: k 33-36, row 2: k 33-37)
    skip = [[k, "Hole1", 0] for k in range(33, 37)] + [[k, "Hole3", 0] for k in range(33, 37)] + \
           [[k, "Hole2", 0] for k in range(33, 38)]
    c("solid.pattern.circular", name="HolesRound", features=seeds, axis={"origin": [0, round(YC, 4), 0], "dir": [0, 0, 1]},
      count=N, skip_members=skip)
    # power: Adafruit 4090 USB-C breakout (20.32 x 13.97 x 1.57 board, 5.1k on CC1 and CC2) on two standoffs, its socket
    # 32.4 mm behind the base's centre; a 14 x 8 mouth in the back of the grille band takes the plug
    F, BZ = 32.4, 4.4                     # socket face from the base centre, underside of the board
    for s_, n in ((1, "R"), (-1, "L")):
        cyl(f"UsbStandoff{n}", [s_ * 7.62, YC + F - 2.64, 2.3], 2.3, BZ - 2.3, "Z", "join", "Lower")
        cyl(f"UsbPilot{n}", [s_ * 7.62, YC + F - 2.64, BZ + 0.1], 0.8, 4.0, [0, 0, -1], "cut", "Lower")
    UZ = BZ + 1.57 + 1.6                  # socket centre height
    box("UsbMouthBody", [-7.0, YC + F - 1.0, UZ - 4.0], 14.0, R - F + 3.0, 8.0, "new_body", new="UsbMouth")
    c("solid.fillet", name="UsbMouthRound", body="UsbMouth", radius=2.5,
      edges=[[7.0, YC + F + 2, UZ - 4.0], [-7.0, YC + F + 2, UZ - 4.0], [7.0, YC + F + 2, UZ + 4.0], [-7.0, YC + F + 2, UZ + 4.0]])
    comb("UsbMouthCut", "Lower", ["UsbMouth"], "cut", keep=False)
    # Baffle: a disc as wide as the dome, clamped between the bottom part and the dome by the bottom's four screws, so
    # nothing is glued; it carries the driver face down. A 1 mm EVA disc of the same outline on it seals the dome
    # (pressed to 0.5 mm under the dome's rim, its solid back and its four pads) and is the driver's gasket too.
    cyl("BaffleDisc", [0, YC, ZB], R, 2.4, "Z", "new_body", new="Baffle")
    holes = [("DriverHole", 0, YC, 23)] + [(f"BaffleScrew{i+1}", x, y, 1.7) for i, (x, y) in enumerate(posts)] + \
            [("LugHoleR", 30, YC, 1.7), ("LugHoleL", -30, YC, 1.7)] + \
            [("PowerWireHole", -27.0, YC - 15.5, 1.75)]   # the two power wires, sealed with putty: front left, clear of the solid back
    for nm, x, y, r in holes:
        cyl(nm, [x, y, ZB - 0.1], r, 2.6, "Z", "cut", "Baffle")
    # Dome: the sealed box, a cylinder with a half sphere on top; inside, a 45 degree cone roof so it prints upright
    cyl("DomeWall", [0, YC, ZD], R, ZS - ZD, "Z", "new_body", new="Dome")
    c("solid.sphere", name="DomeTop", center=[0, round(YC, 4), round(ZS, 4)], radius=R, operation="join", participants=["Dome"])
    # (the cavity starts 2 mm below the rim: the outer half sphere reaches 1.8 mm below it, and that cap goes too)
    cyl("DomeCavity", [0, YC, ZD - 2.0], RI, ZS - ZD + 2.0, "Z", "new_body", new="DomeCav")
    cone("DomeRoof", [0, YC, ZS], RI, 0.01, RI - 0.01, "Z", "join", "DomeCav")
    comb("DomeHollow", "Dome", ["DomeCav"], "cut", keep=False)
    for i, (x, y) in enumerate(posts):
        cyl(f"DomePad{i+1}", [x, y, ZD], 4, 10, "Z", "join", "Dome")
        cone(f"DomePadTaper{i+1}", [x, y, ZD + 9.99], 4, 0.5, 3.5, "Z", "join", "Dome")
        cyl(f"DomePadPilot{i+1}", [x, y, ZD - 0.1], 1.25, 10.1, "Z", "cut", "Dome")   # 10 mm for an M3 x 25
    # solid block inside the front wall behind the boss seat, for the two pilots; its underside slopes 45 degrees to
    # the wall so it prints without supports, and it stays clear of the driver's magnet (front at y = YC - 25)
    yf = YC - 36.1
    zb = ZS - 55.9957                     # the block keeps its place in the dome when the dome moves along the boss axis
    box("SeatBlockLow", [-10, yf, 36 + zb], 20, YC - 27.1 - yf, 29, "new_body", new="SeatBlockA")
    c("solid.chamfer", name="SeatBlockLowSlope", body="SeatBlockA", distance=round(YC - 27.1 - yf - 0.01, 3),
      edges=[[0, YC - 27.1, 36 + zb]], tangent_chain=False)
    box("SeatBlockHigh", [-10, yf, 57 + zb], 20, YC - 19.6 - yf, 8, "new_body", new="SeatBlockB")
    c("solid.chamfer", name="SeatBlockHighSlope", body="SeatBlockB", distance=7.49, edges=[[0, YC - 19.6, 57 + zb]], tangent_chain=False)
    comb("SeatBlock", "Dome", ["SeatBlockA", "SeatBlockB"], "join", keep=False)
    comb("BossSeat", "Dome", ["SeatCut", "DomePilotR", "DomePilotL", "DomeLead"], "cut", keep=False)
    # The dome's back is printed solid: everything inside it behind a plane PY mm behind the axis, from the rim up the
    # back wall and over the magnet into the dome's thick roof, except a D56 space round the driver (1.75 mm round its
    # basket, so its back can breathe) up to just over the magnet, with a 45 degree roof above it. It stands on the bed,
    # so the dome still prints without supports; it presses the gasket onto the baffle like the rim.
    back_fill("BackFill", "BackFill", PY, ZL0)
    comb("BackFillJoin", "Dome", ["BackFill"], "join", keep=False)
    # the gasket: 1 mm EVA, D76 like the baffle (0.05 mm smaller here, so its edge is not the dome's own face), with the
    # baffle's holes; where the dome stands on it, it is pressed to 0.5 mm
    cyl("GasketDisc", [0, YC, ZB + 2.4], R - 0.05, 1.0, "Z", "new_body", new="Gasket")
    for nm, x, y, r in holes:
        cyl("Gasket" + nm, [x, y, ZB + 2.3], r, 1.2, "Z", "cut", "Gasket")
    comb("GasketPressed", "Gasket", ["Dome"], "cut")
    # driver stand-in: Visaton FRS 5 X face down on 1 mm foam on the baffle
    cyl("DriverBasket", [0, YC, 19.4], 26.25, 15.2, "Z", "new_body", new="Driver")
    cyl("DriverMagnet", [0, YC, 34.6], 25, 20.3, "Z", "join", "Driver")
    for s, nm in ((1, "R"), (-1, "L")):
        box(f"DriverLug{nm}", [26 if s > 0 else -33, YC - 3, 19.4], 7, 6, 1, "join", "Driver")
    # power socket stand-ins: the board with its socket, and the largest plug overmold USB-C allows (12.35 x 6.5)
    box("UsbBoardBody", [-10.16, YC + F - 13.97, BZ], 20.32, 13.97, 1.57, "new_body", new="UsbBoard")
    box("UsbSocket", [-4.47, YC + F - 7.3, BZ + 1.57], 8.94, 7.3, 3.2, "join", "UsbBoard")
    box("UsbPlugBody", [-6.175, YC + F + 0.05, UZ - 3.25], 12.35, 20, 6.5, "new_body", new="UsbPlug")
elif part == "verify":
    # run on the saved Cube: the base's parts against each other and the bought parts in it, at the hinge's three
    # positions every part against every other, the bottom's four screw paths through the plinth, the box's air
    base = ["Lower", "Baffle", "Gasket", "Dome", "Driver", "UsbBoard", "UsbPlug", "Yoke", "WireDome"]
    for h in ("-15 deg", "-7.5 deg", "0 deg", "7.5 deg", "15 deg"):
        c("parameters.change", name="hinge", expression=h)
        c("inspect.interference", bodies=["Shell", "Cover", "Boss", "Yoke", "Bolt", "WasherHead", "DiscSprings",
          "WasherR", "WasherL", "Nut", "WireBoss", "WireDome", "Module", "Adapter", "CamHead", "Flex", "Plug", "Radio", "RadioTape", "RadioLead", "Lower",
          "Baffle", "Gasket", "Dome", "Driver", "UsbBoard", "UsbPlug"])
    c("parameters.change", name="hinge", expression="0 deg")
    c("inspect.clearance", bodies=["Radio", "RadioLead", "RadioTape"],
      against=["Shell", "Cover", "Module", "Flex", "Adapter", "CamHead", "WireBoss"], clearance=10)
    c("inspect.clearance", pairs=[[a, b] for i, a in enumerate(base) for b in base[i + 1:]], clearance=5)
    q = 32 / math.sqrt(2)
    bx, by = SIDE_POST
    for i, (x, y) in enumerate([(q, YC - q), (-q, YC - q), (bx, YC + by), (-bx, YC + by)]):
        cyl(f"ScrewProbe{i+1}", [x, y, -T_PL + 0.05], 1.6, T_PL + 16.0 - 0.1, "Z", "new_body", new=f"ScrewProbe{i+1}")
        cyl(f"HeadProbe{i+1}", [x, y, -T_PL + 0.05], 3.2, T_PL + 3.4 - 0.2, "Z", "new_body", new=f"HeadProbe{i+1}")
        comb(f"ScrewPath{i+1}", f"ScrewProbe{i+1}", ["Lower"], "cut")
        comb(f"HeadPath{i+1}", f"HeadProbe{i+1}", ["Lower"], "cut")
        # on through the baffle and the gasket (D3.2: all of it should stay), and the M3 x 25's last 9.4 mm in the
        # dome's pad (head at z 3.3, tip at 28.3): a D3 probe there keeps only the D2.5 pilot (45.9 mm3) when the
        # plastic round it is whole
        cyl(f"StackProbe{i+1}", [x, y, ZB + 0.05], 1.6, ZD - ZB - 0.1, "Z", "new_body", new=f"StackProbe{i+1}")
        comb(f"StackPath{i+1}", f"StackProbe{i+1}", ["Baffle", "Gasket"], "cut")
        cyl(f"BiteProbe{i+1}", [x, y, ZD + 0.05], 1.5, 28.3 - ZD - 0.05, "Z", "new_body", new=f"BiteProbe{i+1}")
        comb(f"BitePath{i+1}", f"BiteProbe{i+1}", ["Dome"], "cut")
    # the box's air: the dome's inside above the baffle, less the dome's own plastic (pads and block included) and the
    # gasket (the driver not taken out)
    cyl("AirCyl", [0, YC, ZB + 2.4], RI, ZS - ZB - 2.4, "Z", "new_body", new="Air")
    c("solid.sphere", name="AirTop", center=[0, round(YC, 4), round(ZS, 4)], radius=RI, operation="join", participants=["Air"])
    comb("AirLessDome", "Air", ["Dome", "Gasket"], "cut")
    c("inspect.measure", bodies=["Air"] + [f"{k}Probe{i}" for k in ("Screw", "Head", "Stack", "Bite") for i in range(1, 5)] +
      ["Lower", "Baffle", "Gasket", "Dome"])
    c("browser.visibility", visible=True, items=["Lower", "Dome", "Baffle"], isolate=True)
    c("inspect.thickness", min=1.55)
    c("inspect.overhang.report", body="Dome", direction=[0, 0, 1], angle=45)
    c("inspect.overhang.report", body="Lower", direction=[0, 0, 1], angle=45)
    c("inspect.overhang.report", body="Baffle", direction=[0, 0, 1], angle=45)
elif part == "hinge":
    # the hinge: `hinge` turns the head about the bolt, 0 = the 15 degree middle, -15 = upright, +15 = 30 degrees back
    c("parameters.add", name="hinge", expression="0 deg", comment="screen tilt from the 15 degree middle, -15 to 15")
    A = world(YA, 0)
    c("solid.move", name="Hinge", bodies=["Shell", "Cover", "Boss", "WireBoss", "Module", "Adapter", "CamHead", "Flex",
      "Plug", "Fov", "FovWide", "Radio", "RadioTape", "RadioLead"], angle="-hinge", axis=[1, 0, 0], origin=[0, round(A[0], 4), round(A[1], 4)])
elif part == "export":
    # The shell prints face down, the cover back down. Cut the fit sample from the same shell in bed coordinates.
    printed = ["Shell", "Cover", "Boss", "Yoke", "Lower", "Baffle", "Dome"]
    c("file.export", path="cube.step", bodies=printed)
    c("solid.move", name="LowerHead", bodies=["Shell", "Cover"], translate=[0, 0, round(-Z0, 4)])
    for body, angle, z in (("Shell", 90 + TILT, LIP), ("Cover", -90 + TILT, BACK)):
        c("solid.move", name=body + "Turn", bodies=[body], angle=f"{angle} deg", axis=[1, 0, 0], origin=[0, 0, 0])
        c("solid.move", name=body + "ToBed", bodies=[body], translate=[0, 0, z])
        c("file.export", path=f"stl/{body.lower()}.stl", bodies=[body])
    box("FitSample", [-50, -60, 16], 100, 120, 10, "cut", "Shell")
    c("file.export", path="stl/fit_test.stl", bodies=["Shell"])
    for body, z, name in (("Dome", ZD, "base_dome"), ("Baffle", ZB, "base_baffle"), ("Lower", -T_PL, "base_bottom")):
        c("solid.move", name=f"{body}ToBed", bodies=[body], translate=[0, round(-YC, 4), -z])
        c("file.export", path=f"stl/{name}.stl", bodies=[body])
elif part.startswith("meshes_"):
    # meshes_<tag>: the meshes render.py reads, run on the saved Cube from the folder they should land in
    tag = part.split("_")[1]
    printed = ["Shell", "Cover", "Boss", "Yoke", "Lower", "Baffle", "Gasket", "Dome"]
    c("parameters.change", name="hinge", expression=f"{int(tag) - 15} deg")
    c("file.export", path=f"case_{tag}.stl", bodies=printed[1:])
    c("file.export", path=f"shell_{tag}.stl", bodies=["Shell"])
    c("file.export", path=f"hw_{tag}.stl", bodies=["Bolt", "WasherHead", "DiscSprings", "WasherR", "WasherL", "Nut"])
    c("file.export", path=f"wires_{tag}.stl", bodies=["WireBoss", "WireDome"])
    c("file.export", path=f"radio_{tag}.stl", bodies=["Radio"])
    c("file.export", path=f"radio_lead_{tag}.stl", bodies=["RadioLead"])
    c("file.export", path=f"radio_pad_{tag}.stl", bodies=["RadioTape"])
    c("solid.box", name="HalfCut", corner=[-300, -300, -100], length=300, width=800, height=500, operation="cut",
      targets=printed + ["Bolt", "Driver"])
    c("file.export", path=f"half_case_{tag}.stl", bodies=printed[1:])
    c("file.export", path=f"half_shell_{tag}.stl", bodies=["Shell"])
    c("file.export", path=f"half_hw_{tag}.stl", bodies=["Bolt", "WasherHead", "DiscSprings", "WasherR"])
    c("file.export", path=f"half_driver_{tag}.stl", bodies=["Driver"])
json.dump({"commands": cmds}, open(OUT + f"{part}.json", "w"), indent=0)
top_front = world(-LIP, ZT)
print(part, len(cmds), "axis", [round(v, 4) for v in world(YA, 0)], "Z0", round(Z0, 4), "YC", round(YC, 4), "ZS", round(ZS, 4), "top", round(top_front[1], 2),
      "front", round(world(-LIP, -O)[0], 2), "dome", round(ZS + R, 2), round(YC + R, 2))
