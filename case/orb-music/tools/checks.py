# Collision and assembly checks of the Orb Music, run by SolidCraft on the saved design (the README's Checks):
# collisions between every part and stand-in, the radiators at both ends of their stroke, the box with everything on it
# slid into the dome from in front, the air in the box, the box's overhangs, and the printed parts' volumes and centres.
#   python3 checks.py write <outdir>/checks.json
#   solidcraft-cli run <outdir>/checks.json --in <outdir>/orb-music.sc --results --json-out <outdir>/checks.out.json
#   python3 checks.py report <outdir>/checks.out.json
# The tool-access check is tool_access.py.
import json
import math
import sys

TILT = math.radians(24.0)
OUT = [0.0, -math.cos(TILT), math.sin(TILT)]       # the face's normal: the box goes in against it
RADIO = ["Radio", "RadioParts", "RadioUSB", "RadioAntenna", "RadioTape"]
REAL = RADIO + ["Ribbon", "RadioPins", "RadioPower",
        "Bezel", "Orb", "Box", "BoxLid", "HeaderCup", "PrR", "PrL", "Driver", "Glass", "PCB", "Adapter", "Head", "Amp",
        "Buck", "J8Plug", "J8PlugB", "Harness", "Trigger", "PlugC", "LidGasket", "CupGasket", "LidScrews"]
BOXGROUP = RADIO + ["Box", "BoxLid", "HeaderCup", "PrR", "PrL", "Driver", "Amp", "Buck", "Harness", "LidGasket", "CupGasket",
            "LidScrews"]
PRINTED = ["Bezel", "Orb", "Box", "BoxLid", "HeaderCup"]
STEPS = (5, 10, 15, 20, 25, 45, 75)

cmds, names = [], []


def c(cmd, label=None, **p):
    cmds.append({"command": cmd, "params": p})
    names.append(label)


c("inspect.clearance", "collisions", bodies=REAL, clearance=0)
c("inspect.clearance", "strokes", clearance=20, pairs=[
    ["PrInR", "PrInL"], ["PrInR", "Driver"], ["PrInL", "Driver"], ["PrInR", "BoxLid"], ["PrInL", "BoxLid"],
    ["PrInR", "HeaderCup"], ["PrInL", "HeaderCup"], ["PrInR", "Box"], ["PrInL", "Box"],
    ["PrOutR", "Orb"], ["PrOutL", "Orb"], ["PrOutR", "Box"], ["PrOutL", "Box"]])
c("inspect.clearance", "fitted", clearance=20, pairs=[
    ["PrR", "Orb"], ["PrL", "Orb"], ["PrR", "BoxLid"], ["PrL", "BoxLid"], ["Box", "Orb"], ["Driver", "Orb"],
    ["Radio", "Orb"], ["Radio", "PCB"], ["Radio", "BoxLid"], ["Radio", "PrOutR"],
    ["Radio", "PrInR"], ["RadioParts", "Bezel"], ["RadioParts", "Glass"], ["RadioUSB", "BoxLid"],
    ["RadioPins", "Ribbon"], ["RadioPins", "BoxLid"], ["RadioPower", "BoxLid"], ["Ribbon", "BoxLid"],
    ["Amp", "Orb"], ["Buck", "Orb"], ["Harness", "Orb"], ["Trigger", "Box"], ["Driver", "Box"],
    ["LidScrews", "PCB"], ["LidScrews", "Adapter"], ["LidScrews", "Bezel"], ["LidScrews", "Glass"],
    ["LidScrews", "Orb"], ["LidScrews", "Harness"], ["Box", "PrR"], ["Box", "PrL"], ["HeaderCup", "PrR"]])
prev = 0
for d in STEPS:
    k = d - prev
    prev = d
    c("solid.move", None, name="CheckSlide%d" % d, bodies=BOXGROUP,
      translate=[round(k * OUT[0], 4), round(k * OUT[1], 4), round(k * OUT[2], 4)])
    c("inspect.clearance", "slide %d mm" % d, bodies=BOXGROUP, against=["Orb", "Trigger"], nearest=2, clearance=0)
c("solid.move", None, name="CheckSlideBack", bodies=BOXGROUP,
  translate=[round(-prev * OUT[0], 4), round(-prev * OUT[1], 4), round(-prev * OUT[2], 4)])
c("inspect.overhang.report", "box overhangs", body="Box print", direction=[0, 0, 1], angle=45)
c("inspect.measure", "volumes", bodies=PRINTED + ["BoxAir", "PrR", "PrL", "Driver"])


def report(path):
    res = json.load(open(path))
    if len(res) != len(names):
        raise ValueError("incomplete SolidCraft run")
    bad = 0
    for label, r in zip(names, res):
        if not label:
            continue
        if label not in ("volumes", "box overhangs"):
            if r["truncated"]:
                raise ValueError("truncated clearance result for " + label)
            for pair in r["unchecked"]:
                print("  unresolved contact:", pair["a"], pair["b"])
                if label != "collisions" or {pair["a"], pair["b"]} != {"Box", "LidGasket"}:
                    bad += 1
        if label == "collisions":
            ov = [(o["a"], o["b"], round(o["volume_mm3"], 2)) for o in r["overlaps"]]
            print("collisions:", ov or "none")
            for o in r["overlaps"]:
                if {o["a"], o["b"]} != {"Bezel", "Head"} or o["volume_mm3"] > 0.55:
                    bad += 1
        elif label in ("strokes", "fitted"):
            if label == "strokes":
                for side in ("PrInL", "PrInR"):
                    if not any({p["a"], p["b"]} == {side, "Driver"} and p["distance_mm"] >= 1.0 for p in r["near"]):
                        print("  missing or below 1 mm at full stroke:", side)
                        bad += 1
            for p in r["near"]:
                print("  %s - %s: %.2f mm" % (p["a"], p["b"], p["distance_mm"]))
            for o in r.get("overlaps", []):
                bad += 1
                print("  OVERLAP %s - %s %.2f mm3" % (o["a"], o["b"], o["volume_mm3"]))
        elif label.startswith("slide"):
            m = min((e["distance_mm"], e["body"], b) for b, lst in r["nearest"].items() for e in lst)
            ov = [(o["a"], o["b"], round(o["volume_mm3"], 2)) for o in r.get("overlaps", [])]
            bad += bool(ov)
            print("%s: closest %.2f mm (%s to %s)%s" % (label, m[0], m[2], m[1], " OVERLAP %s" % ov if ov else ""))
        elif label == "box overhangs":
            print("box overhangs:", {k: v for k, v in r.items() if "area" in k or "count" in k})
            print("  unmeasured faces:", len(r["unchecked"]))
        elif label == "volumes":
            for b in r["bodies"]:
                print("  %s: %.1f mm3, centre %s" % (b["name"], b["volume_mm3"],
                                                    [round(v, 2) for v in b.get("center_of_mass", b.get("centroid", []))]))
    return bad


if __name__ == "__main__":
    if sys.argv[1] == "write":
        json.dump({"commands": cmds}, open(sys.argv[2], "w"))
    else:
        sys.exit(1 if report(sys.argv[2]) else 0)
