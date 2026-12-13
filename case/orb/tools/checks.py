# Writes the SolidCraft command script that checks the Orb: every part and bought-part stand-in against every other,
# the speaker box on its way into the dome, and, given Waveshare's own 3D model of the board, the real board against
# the case. Run it on the design saved from the timeline:
#   python3 case/orb/tools/checks.py checks.json [ESP32-P4-WIFI6-TOUCH-LCD-3_4C.stp]
#   solidcraft-cli run case/orb/orb.solidcraft.json --save orb.sc
#   solidcraft-cli run checks.json --in orb.sc --results --json-out checks_out.json
# The STEP comes from Waveshare's Resources page for the ESP32-P4-WIFI6-Touch-LCD-XC (ESP32-P4-WIFI6-TOUCH-LCD-3_4C.zip);
# it is not in this repository. Waveshare's model has the glass's centre at the origin, the glass's front at z = 3.75
# and the USB-C ports on +y; the Orb holds the board turned 180 degrees (USB-C at the bottom) with the glass's front at
# y = -20.8 and its centre at z = -6 in device coordinates, tilted back by 24 degrees to stand.
import json
import math
import sys

cmds = []


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


CASE = ["Bezel", "Orb", "Box", "BoxLid", "Clamp"]
RADIO = ["Radio", "RadioParts", "RadioUSB", "RadioAntenna", "RadioTape"]
STAND_INS = RADIO + ["RadioPins", "RadioPower",
             "Glass", "PCB", "Plug", "Adapter", "Head", "FOV", "Driver", "Ribbon", "SpkPlug", "LugNutR", "LugNutL",
             "LidGasket"]
c("inspect.interference", bodies=CASE + STAND_INS)

# the box slides in through the open front, back first: copies 10, 25 and 45 mm further forward along the screen's axis
t = math.radians(24)
for d in (10, 25, 45):
    c("solid.move", name=f"BoxIn{d}", bodies=["Box", "BoxLid", "LidGasket"], copy=True,
      body_names=[f"BoxAt{d}", f"LidAt{d}", f"GasketAt{d}"], translate=[0, round(-d * math.cos(t), 4), round(d * math.sin(t), 4)])
    c("inspect.interference", bodies=[f"BoxAt{d}", f"LidAt{d}", f"GasketAt{d}"], against=["Orb"])

c("inspect.clearance", pairs=[["Driver", "Box"], ["Driver", "BoxLid"]], clearance=2)

# The right lid screw sits under the USB end of the optional radio.
c("solid.cylinder", name="LidHead", body_name="LidHead", base=[61, -4.3, 0], axis=[0, -1, 0],
  radius=3, height=2.4, operation="new_body")
c("solid.move", name="TiltHead", bodies=["LidHead"], axis=[1, 0, 0], angle="-24 deg")
c("inspect.clearance", pairs=[[b, "LidHead"] for b in RADIO] + [
    ["Radio", "Orb"], ["Radio", "PCB"], ["Radio", "BoxLid"], ["RadioParts", "Orb"],
    ["RadioParts", "Bezel"], ["RadioParts", "Glass"], ["RadioUSB", "BoxLid"], ["RadioPins", "Ribbon"],
    ["RadioPins", "BoxLid"], ["RadioPower", "BoxLid"], ["Ribbon", "BoxLid"]], clearance=6)

# The radio passes the opening 3 mm inboard before moving out over its adhesive pad.
for dx, dy in ((-3, -8), (-3, -2), (0, -2)):
    c("solid.move", name=f"FitRadio{-dx}x{-dy}", bodies=RADIO, copy=True, body_names=["Fit" + b for b in RADIO],
      translate=[dx, round(dy * math.cos(t), 5), round(-dy * math.sin(t), 5)])
    c("inspect.clearance", bodies=["Fit" + b for b in RADIO], against=["Orb", "BoxLid", "LidHead"], clearance=3)
    c("solid.remove", name=f"RemoveRadio{-dx}x{-dy}", bodies=["Fit" + b for b in RADIO])

if len(sys.argv) > 2:
    # Waveshare's model, turned and placed as the Orb holds the board: device = (-x, -17.05 - z, -6 - y), then tilted
    co, si = math.cos(t), math.sin(t)
    m = [[-1, 0, 0, 0],
         [0, -si, -co, round(-17.05 * co - 6 * si, 4)],
         [0, -co, si, round(17.05 * si - 6 * co, 4)]]
    # leave only the case and the stand-ins, so every other body after the insert is one of the board's
    c("solid.remove", name="OnlyAssembly", bodies=["BoxFront", "BackHalf", "BossClear", "FitTest", "BezelPrint",
      "DomePrint", "BoxPrint", "LidPrint", "FitTestPrint", "ClampPrint", "HBz", "HDm", "HBx", "HLd", "HDr", "Glass", "PCB", "FOV"]
      + [f"{b}At{d}" for d in (10, 25, 45) for b in ("Box", "Lid", "Gasket")])
    c("file.insert_step", path=sys.argv[2], flatten=True, matrix=m)
    # the glass lies on the lip, face to face, which the exact intersection cannot decide: check a copy of the
    # display 0.05 mm further back instead (its distance to the bezel is then 0.05 mm when it lies on the lip)
    c("solid.move", name="DisplayOff", bodies=["3_4INCH-DSI-LCD-C_CASE"], copy=True, body_names=["DisplayOff"],
      translate=[0, round(0.05 * math.cos(t), 6), round(-0.05 * math.sin(t), 6)])
    c("solid.remove", name="DisplayOn", bodies=["3_4INCH-DSI-LCD-C_CASE"])
    c("inspect.clearance", pairs=[["Bezel", "DisplayOff"]], clearance=0.5)
    # every board body against the case and the stand-ins
    c("inspect.interference", against=CASE + RADIO + ["Plug", "Adapter", "Head", "Driver", "Ribbon", "SpkPlug", "LugNutR",
                                          "LugNutL"])

json.dump({"commands": cmds}, open(sys.argv[1], "w"), indent=0)
