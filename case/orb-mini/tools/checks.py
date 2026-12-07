# Physical checks of the Orb Mini case, all run by SolidCraft on the model gen_mini.py builds: collisions, wall
# thickness, clearances (display seat, USB-C plug, camera, boards), the camera's view cone, the assembly order (each
# group of parts taken out the way it went in, checked for collisions at every step), the speaker box's air volume and
# the parts' volumes and centres of mass for stability.py.
#
# Usage: python3 checks.py <work_dir> [solidcraft-cli]
#   builds work_dir/mini.sc from gen_mini.py's script if it is missing, runs every check and writes
#   work_dir/checks.json (the raw SolidCraft results) and prints a summary.
import json
import math
import os
import subprocess
import sys

import gen_mini as g

WORK = sys.argv[1] if len(sys.argv) > 1 else "work"
SC = sys.argv[2] if len(sys.argv) > 2 else "/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli"
os.makedirs(WORK, exist_ok=True)
MODEL = os.path.join(WORK, "mini.sc")

PRINTED = g.PRINTED
BEZEL_GROUP = ["Bezel", "Ring", "Glass", "LCM", "PCB", "PcbBack", "Standoff1", "Standoff2", "Standoff3", "Standoff4",
               "Header", "Camera", "Flex"]
XIAO = ["XiaoBoard", "XiaoUnder", "XiaoUsb", "XiaoSense"]
LID_GROUP = ["Lid", "Amp"] + ["XiaoBoard", "XiaoUnder", "XiaoUsb", "XiaoSense"]
OUT_DIR = [0.0, -g.C_, g.S_]          # the face's normal, world: the way parts go in and out through the front


def run(cmds, name):
    path = os.path.join(WORK, name + ".json")
    out = os.path.join(WORK, name + ".out.json")
    with open(path, "w") as f:
        json.dump({"commands": cmds}, f)
    subprocess.run([SC, "run", path, "--in", MODEL, "--results", "--json-out", out, "--quiet"], check=False,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(out) as f:
        res = json.load(f)
    if isinstance(res, dict) and "error" in res:
        raise SystemExit(f"{name}: {res['error']}")
    return res


def interf(bodies, against):
    return {"command": "inspect.interference", "params": {"bodies": bodies, "against": against}}


def mv(bodies, translate=None, angle=None, axis=None, origin=None, name="Step"):
    p = {"bodies": bodies, "name": name}
    if translate:
        p["translate"] = [round(v, 4) for v in translate]
    else:
        p.update(angle=f"{angle} deg", axis=axis, origin=[round(v, 4) for v in origin])
    return {"command": "solid.move", "params": p}


def pairs_of(r):
    return sorted((x["a"], x["b"], round(x["volume_mm3"], 3)) for x in r.get("interferences", []))


if not os.path.exists(MODEL):
    with open(os.path.join(WORK, "mini.json"), "w") as f:
        json.dump({"commands": g.cmds}, f)
    subprocess.run([SC, "run", os.path.join(WORK, "mini.json"), "--save", MODEL, "--quiet"], check=True)

report = {}

# 1. collisions in the assembled state
r = run([interf(PRINTED, g.BOUGHT), {"command": "inspect.interference", "params": {"bodies": PRINTED}},
         interf(["ViewCone"], ["Bezel", "Dome", "Ring"]), interf(["UsbPlug"], PRINTED)], "chk_interference")
report["interference"] = {"printed_vs_bought": pairs_of(r[0]), "printed_vs_printed": pairs_of(r[1]),
                          "view_cone": pairs_of(r[2]), "usb_plug": pairs_of(r[3])}

# 2. wall thickness
r = run([{"command": "inspect.thickness", "params": {"min": "1.6 mm"}}], "chk_thickness")
report["thickness"] = {b["body"]: {"below_1_6": b["below_min"], "measured": b["measured"],
                                   "thinnest": round(b["thinnest"]["thickness"], 3),
                                   "at": [round(v, 1) for v in b["thinnest"]["point"]]}
                       for b in r[0]["bodies"] if b["body"] in PRINTED}

# the same without the mic holes and the crush ribs: their rims and the ribs themselves are thin by nature
variant = [c for c in g.cmds if not c["params"].get("name", "").startswith(("MicHole", "StubRib", "CamRib"))]
path = os.path.join(WORK, "variant.json")
with open(path, "w") as f:
    json.dump({"commands": variant + [{"command": "inspect.thickness", "params": {"min": "1.6 mm"}}]}, f)
out = os.path.join(WORK, "variant.out.json")
subprocess.run([SC, "run", path, "--results", "--json-out", out, "--quiet"], stdout=subprocess.DEVNULL,
               stderr=subprocess.DEVNULL)
with open(out) as f:
    res = [x for x in json.load(f) if isinstance(x, dict) and "analysis" in x][-1]
report["thickness_without_holes_and_ribs"] = {
    b["body"]: {"below_1_6": b["below_min"], "measured": b["measured"], "thinnest": round(b["thinnest"]["thickness"], 3),
                "at": [round(v, 1) for v in b["thinnest"]["point"]]} for b in res["bodies"] if b["body"] in PRINTED}

# 3. clearances: the nearest distance of each pair
PAIRS = [["Glass", "Bezel"], ["LCM", "Bezel"], ["PCB", "Bezel"], ["PcbBack", "Ring"], ["Header", "Ring"],
         ["DisplayWires", "Dome"], ["DisplayWires", "Lid"], ["Camera", "Dome"], ["Flex", "Dome"],
         ["UsbPlug", "Dome"], ["XiaoUsb", "Dome"], ["XiaoSense", "Dome"], ["Amp", "Dome"], ["Amp", "Lid"],
         ["Speaker", "Dome"], ["Speaker", "Lid"], ["Bezel", "Dome"], ["Lid", "Dome"], ["Ring", "Dome"]]
r = run([{"command": "inspect.clearance", "params": {"pairs": PAIRS, "clearance": 40}}], "chk_clearance")
near = {(x["a"], x["b"]): round(x["distance_mm"], 3) for x in r[0].get("near", [])}
near.update({(x["a"], x["b"]): 0.0 for x in r[0].get("overlaps", [])})
report["clearance"] = {f"{a} / {b}": near.get((a, b), near.get((b, a))) for a, b in PAIRS}

# 4. assembly order, checked backwards: every group comes out the way it went in, collisions after each step.
# The bezel (with the display, the ring and the camera) swings open about the seam's top edge (the lip and the ridge
# are arcs round it), 25 degrees, and comes out along the face's normal; then the lid, carrying the XIAO and the
# amplifier, slides out level (the USB-C plug is out first); then the speaker comes up through the hatch and out.
STAY_BEZEL = ["Dome", "Lid", "Amp", "Speaker"] + XIAO
hook_y, hook_z = g.dev2world(*g.HINGE)
steps = []          # (label, group, parts that stay, [commands]) run in one script, a check after each
done = 0.0
for a in (2, 4, 6, 8, 10, 15, 20, 25):
    steps.append((f"bezel swung open {a} deg about the seam's top edge", BEZEL_GROUP, STAY_BEZEL,
                  [mv(BEZEL_GROUP, angle=-(a - done), axis=[1, 0, 0], origin=[0, hook_y, hook_z])]))
    done = a
for d in (5, 10, 20, 30, 40, 50, 60):
    steps.append((f"bezel out {d} mm along the face's normal", BEZEL_GROUP, STAY_BEZEL,
                  [mv(BEZEL_GROUP, translate=[v * (5 if d <= 10 else 10) for v in OUT_DIR])]))
for d in (5, 10, 20, 30, 40, 50, 60):
    steps.append((f"lid with XIAO and amplifier out {d} mm, level", LID_GROUP, ["Dome", "Speaker"],
                  [mv(LID_GROUP, translate=[0, -(5 if d <= 10 else 10), 0])]))
for d in (5, 10, 15, 20):
    steps.append((f"speaker up {d} mm through the hatch", ["Speaker"], ["Dome"], [mv(["Speaker"], translate=[0, 0, 5])]))
for d in (10, 20, 30, 40, 50, 60):
    steps.append((f"speaker out {d} mm along the face's normal", ["Speaker"], ["Dome"],
                  [mv(["Speaker"], translate=[v * 10 for v in OUT_DIR])]))
cmds, index = [], []
for i, (label, group, stay, ms) in enumerate(steps):
    for m in ms:
        m["params"]["name"] = f"Asm{i}"
        cmds.append(m)
    cmds.append(interf(group, stay))
    index.append((label, len(cmds) - 1))
r = run(cmds, "chk_assembly")
report["assembly"] = [(label, pairs_of(r[k])) for label, k in index]

# the hook holds: a straight 0.5 mm pull along the face's normal must run the lip into the ridge
r = run([mv(BEZEL_GROUP, translate=[v * 0.5 for v in OUT_DIR], name="Pull"), interf(["Bezel"], ["Dome"])], "chk_hook")
report["hook_straight_pull_0_5mm"] = pairs_of(r[-1])

# the glass seat: the glass's edge (its back 1.25 mm, away from the lip it sits on) against the bezel
cmds = [{"command": "solid.cylinder", "params": {"name": "GlassEdgePart", "base": [0, g.GF + 0.6, -g.DZ],
                                                 "radius": 19.255, "height": 1.85 - 0.65, "axis": "Y",
                                                 "operation": "new_body", "body_name": "GlassEdge"}},
        mv(["GlassEdge"], angle=-g.TILT, axis=[1, 0, 0], origin=[0, 0, 0], name="GlassEdgeTilt"),
        {"command": "inspect.clearance", "params": {"pairs": [["GlassEdge", "Bezel"]], "clearance": 5}}]
r = run(cmds, "chk_glass")
report["clearance"]["glass edge / bezel seat (radial)"] = round(r[-1]["near"][0]["distance_mm"], 3)

# 5. the speaker box's air: the void under the roof and the hatch up to the lid, less the columns, the stops and the
# speaker (its body behind the baffle; the 0.6 mm gasket gap under the flange is counted as air)
B = []
def b(name, lo, hi, new):
    B.append({"command": "solid.box", "params": {"name": name, "corner": lo, "length": hi[0] - lo[0],
              "width": hi[1] - lo[1], "height": hi[2] - lo[2], "operation": "new_body", "body_name": new}})
b("AirBlock", [-40, g.Y_FW, g.Z_BAF], [40, 40, g.ROOF_U], "Air")
for nm, edge, along in (("R", g.UNDER_X, "x+"), ("L", g.UNDER_X, "x-"), ("B", g.UNDER_Y, "y")):
    if along == "x+":
        b("AirCut" + nm, [edge, -60, g.ROOF_U], [edge + 100, 60, g.ROOF_U + 100], "AirCut" + nm)
        B.append(mv(["AirCut" + nm], angle=45, axis=[0, 1, 0], origin=[edge, 0, g.ROOF_U], name="AirTurn" + nm))
    elif along == "x-":
        b("AirCut" + nm, [-edge - 100, -60, g.ROOF_U], [-edge, 60, g.ROOF_U + 100], "AirCut" + nm)
        B.append(mv(["AirCut" + nm], angle=-45, axis=[0, 1, 0], origin=[-edge, 0, g.ROOF_U], name="AirTurn" + nm))
    else:
        b("AirCut" + nm, [-60, edge, g.ROOF_U], [60, edge + 100, g.ROOF_U + 100], "AirCut" + nm)
        B.append(mv(["AirCut" + nm], angle=-45, axis=[1, 0, 0], origin=[0, edge, g.ROOF_U], name="AirTurn" + nm))
    B.append({"command": "solid.combine", "params": {"name": "AirRoof" + nm, "target": "Air", "tools": ["AirCut" + nm],
                                                      "operation": "cut", "keep_tools": False}})
B.append({"command": "solid.sphere", "params": {"name": "AirBallPart", "center": [0, 0, 0], "radius": g.RI,
                                                "operation": "new_body", "body_name": "AirBall"}})
B.append({"command": "solid.combine", "params": {"name": "AirInBall", "target": "Air", "tools": ["AirBall"],
                                                  "operation": "intersect", "keep_tools": False}})
b("AirHatch", [-g.HATCH_X, g.Y_FW, g.ROOF_U - 0.01], [g.HATCH_X, g.HATCH_Y, g.LID_B], "AirH")
B.append({"command": "solid.combine", "params": {"name": "AirJoinHatch", "target": "Air", "tools": ["AirH"],
                                                  "operation": "join", "keep_tools": False}})
B.append({"command": "inspect.measure", "params": {"body": "Air"}})
B.append({"command": "solid.combine", "params": {"name": "AirLessParts", "target": "Air",
                                                  "tools": ["Dome", "Lid", "Speaker"], "operation": "cut",
                                                  "keep_tools": True}})
B.append({"command": "inspect.measure", "params": {"body": "Air"}})
r = run(B, "chk_box")
def air(res):
    return round(next(x["volume_mm3"] for x in res["bodies"] if x["name"] == "Air"), 0)
report["box_air_mm3"] = {"gross": air(r[-3]), "net": air(r[-1])}

# 5b. the bezel screw's path through the puck, the foot and the pad must stay open: a D2.8 core less the dome keeps all
# its volume, and so does a D5 core in the counterbore (the screw's head goes in from under the puck)
B = []
z_desk = -g.ZF - g.T_PK
for nm, r, z0, h in (("ScrewProbe", 1.4, z_desk + 0.05, g.ZF + g.T_PK + g.Z_PAD - 0.1),
                     ("HeadProbe", 2.5, z_desk + 0.05, 2.7 + g.T_PK - 0.2)):
    B.append({"command": "solid.cylinder", "params": {"name": nm, "base": [0, g.TAB_Y, z0], "radius": r, "height": h,
              "axis": "Z", "operation": "new_body", "body_name": nm}})
    B.append({"command": "solid.combine", "params": {"name": nm + "LessDome", "target": nm, "tools": ["Dome"],
                                                      "operation": "cut", "keep_tools": True}})
B.append({"command": "inspect.measure", "params": {}})
r = run(B, "chk_screw_path")
vol = {x["name"]: round(x["volume_mm3"], 1) for x in r[-1]["bodies"]}
report["bezel_screw_path_open"] = {
    "shank": f"{vol.get('ScrewProbe', 0.0)} of {round(math.pi * 1.4 ** 2 * (g.ZF + g.T_PK + g.Z_PAD - 0.1), 1)} mm3",
    "head": f"{vol.get('HeadProbe', 0.0)} of {round(math.pi * 2.5 ** 2 * (2.7 + g.T_PK - 0.2), 1)} mm3"}

# 6. overhangs past 45 degrees in each part's print orientation: dome on its foot, bezel on its face, ring and lid flat
UP_BEZEL = [0.0, g.C_, -g.S_]
ORIENT = {"Dome": [0, 0, 1], "Bezel": UP_BEZEL, "Ring": UP_BEZEL, "Lid": [0, 0, 1]}
r = run([{"command": "inspect.overhang.report", "params": {"body": b, "direction": d, "angle": 45}}
         for b, d in ORIENT.items()], "chk_overhang")
report["overhang"] = {b: {"area_mm2": round(x["total_area_mm2"], 1), "complete": x["complete"],
                          "unchecked_faces": len(x.get("unchecked", [])),
                          "faces": [(round(f["area_mm2"], 1), round(f["steepest_angle_deg"], 1),
                                     [round(v, 1) for v in f["steepest_point_mm"]]) for f in x["faces"]]}
                      for b, x in zip(ORIENT, r)}

# 7. volumes, centres of mass and the foot for stability.py
r = run([{"command": "inspect.measure", "params": {}}], "chk_measure")
bodies = r[0]["bodies"]
report["bodies"] = {x["name"]: {"volume_mm3": round(x["volume_mm3"], 2), "com": [round(v, 3) for v in x["center_of_mass"]],
                                "bbox": [[round(v, 2) for v in x["bbox"]["min"]], [round(v, 2) for v in x["bbox"]["max"]]]}
                    for x in bodies}

with open(os.path.join(WORK, "checks.json"), "w") as f:
    json.dump(report, f, indent=1)

print("interference (assembled):")
for k, v in report["interference"].items():
    print(f"  {k}: {v if v else 'none'}")
print("thickness (min 1.6 mm): " + "; ".join(f"{k} {v['thinnest']} at {v['at']} ({v['below_1_6']}/{v['measured']} below)"
                                              for k, v in report["thickness"].items()))
print("thickness without the mic holes and crush ribs: " + "; ".join(
    f"{k} {v['thinnest']} at {v['at']} ({v['below_1_6']}/{v['measured']} below)"
    for k, v in report["thickness_without_holes_and_ribs"].items()))
print("clearances (mm):")
for k, v in report["clearance"].items():
    print(f"  {k}: {v}")
print("assembly, taken apart in reverse order:")
for label, p in report["assembly"]:
    print(f"  {label}: {p if p else 'clear'}")
print("overhangs past 45 deg (print orientation): " + "; ".join(
    f"{b} {v['area_mm2']} mm2 on {len(v['faces'])} faces ({v['unchecked_faces']} curved faces unchecked)"
    for b, v in report["overhang"].items()))
print(f"hook, straight 0.5 mm pull: {report['hook_straight_pull_0_5mm'] or 'NOT HELD'}")
print(f"speaker box air: {report['box_air_mm3']}")
print(f"bezel screw path: {report['bezel_screw_path_open']}")
