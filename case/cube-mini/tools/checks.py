# Physical checks of the Cube Mini case, all run by SolidCraft on the model gen_cube_mini.py builds: collisions, wall
# thickness, clearances, the camera's view cone, the assembly order (each group of parts taken out the way it went
# in, checked for collisions at every step), the speaker box's air volume, the cable lengths, the parts' volumes and
# centres of mass for stability.py, and tool access (access.py: every screw driven and every connector plugged at its
# step of the assembly order).
#
# Usage: python3 checks.py <work_dir> [solidcraft-cli]
#   builds work_dir/cube.sc from gen_cube_mini.py's script if it is missing, runs every check and writes
#   work_dir/checks.json (the raw SolidCraft results) and prints a summary.
import json
import math
import os
import subprocess
import sys

import access
import gen_cube_mini as g

WORK = sys.argv[1] if len(sys.argv) > 1 else "work"
SC = sys.argv[2] if len(sys.argv) > 2 else "/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli"
os.makedirs(WORK, exist_ok=True)
MODEL = os.path.join(WORK, "cube.sc")

PRINTED = g.PRINTED
PLATE_GROUP = ["Plate"] + g.DISPLAY + g.PLATE_SCREWS
BEZEL_GROUP = ["Shell", "Camera"] + PLATE_GROUP
CAP_GROUP = ["Cap", "Board", "SpkPlug", "MicFoamR", "MicFoamL"] + g.BOARD_SCREWS
HOOD_GROUP = BEZEL_GROUP + CAP_GROUP + ["HoodScrewR", "HoodScrewL"]
BACK = [0.0, g.C_, -g.S_]             # into the device along the face's normal: the way the module leaves the bezel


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


def bx(name, lo, hi, new):
    return {"command": "solid.box", "params": {"name": name, "corner": [round(v, 4) for v in lo],
            "length": round(hi[0] - lo[0], 4), "width": round(hi[1] - lo[1], 4), "height": round(hi[2] - lo[2], 4),
            "operation": "new_body", "body_name": new}}


def cb(name, target, tools, op, keep=False):
    return {"command": "solid.combine", "params": {"name": name, "target": target, "tools": tools, "operation": op,
                                                    "keep_tools": keep}}


def pairs_of(r):
    return sorted((x["a"], x["b"], round(x["volume_mm3"], 3)) for x in r.get("interferences", []))


if not os.path.exists(MODEL):
    with open(os.path.join(WORK, "cube.json"), "w") as f:
        json.dump({"commands": g.cmds}, f)
    subprocess.run([SC, "run", os.path.join(WORK, "cube.json"), "--save", MODEL, "--quiet"], check=True)

report = {"lengths_mm": {"flat cable path": round(g.CABLE_LEN, 1), "flat cable": 200.0,
                         "camera flex path": round(g.FLEX_LEN + g.FLEX_MID, 1), "camera flex, head to end": 62.0,
                         "speaker lead, plug to lugs": round(g.LEAD_LEN, 1),
                         "speaker lead, shortest way": round(g.LEAD_MIN, 1)}}

# 1. collisions in the assembled state
r = run([interf(PRINTED, g.BOUGHT), {"command": "inspect.interference", "params": {"bodies": PRINTED}},
         interf(["ViewCone"], PRINTED), interf(["UsbPlug"], PRINTED),
         interf(g.CABLES, PRINTED + ["Speaker"]), interf(["ViewWide"], ["Shell"])], "chk_interference")
report["interference"] = {"printed_vs_bought": pairs_of(r[0]), "printed_vs_printed": pairs_of(r[1]),
                          "view_cone": pairs_of(r[2]), "usb_plug": pairs_of(r[3]), "cables": pairs_of(r[4]),
                          "control_wide_cone": pairs_of(r[5])}

# SolidCraft budgets thickness by visible parts. Isolate each print so the stand-ins cannot exhaust its sample.
thickness = []
for body in PRINTED:
    thickness.append({"command": "browser.visibility", "params": {"visible": True, "isolate": True, "items": [body]}})
    thickness.append({"command": "inspect.thickness", "params": {"min": "1.6 mm"}})


def samples(results):
    measured = {}
    for result in results:
        if "analysis" not in result:
            continue
        b, = result["bodies"]
        thinnest = b["thinnest"]
        if not thinnest:
            raise SystemExit(f"No thickness sample for {b['body']}")
        measured[b["body"]] = {"below_1_6": b["below_min"], "measured": b["measured"],
                               "unmeasured": b["unmeasured"], "thinnest": round(thinnest["thickness"], 3),
                               "at": [round(v, 1) for v in thinnest["point"]]}
    if measured.keys() != set(PRINTED):
        raise SystemExit("Missing thickness results for printed parts")
    return measured


report["thickness"] = samples(run(thickness, "chk_thickness"))

# 3. clearances: the nearest distance of each pair
PAIRS = [["Glass", "Shell"], ["Board", "Plate"], ["LidScrew", "UsbPlug"], ["HoodScrewR", "Board"], ["LCM", "Shell"], ["PCB", "Shell"], ["PcbBack", "Plate"], ["Header", "Plate"],
         ["FpcSocket", "Plate"], ["Camera", "Board"], ["Camera", "Cap"], ["Board", "Cap"], ["Board", "Shell"],
         ["Board", "Base"], ["Board", "Lid"], ["SpkPlug", "Lid"], ["UsbPlug", "Base"], ["UsbPlug", "Cap"],
         ["Speaker", "Base"], ["Speaker", "Lid"], ["Shell", "Base"], ["Shell", "Cap"], ["Plate", "Base"],
         ["Plate", "Shell"], ["Cap", "Base"], ["Lid", "Base"], ["Lid", "Cap"], ["Glass", "Base"], ["LCM", "Base"],
         ["FlexRise", "Shell"], ["FlexLink", "Shell"], ["Flex", "Cap"], ["FlexMid", "Cap"], ["CableDown", "Plate"],
         ["CableDown", "Shell"], ["CableLink", "Shell"], ["CableLink", "Plate"], ["CableAcross", "Board"],
         ["CablePack", "Board"], ["CablePack", "Lid"], ["CableIn", "Cap"], ["CableIn", "Base"], ["LidScrew", "Board"],
         ["HoodScrewR", "LidScrewR"], ["HoodScrewR", "Plate"], ["SpkLead", "Lid"], ["SpkLead", "Speaker"],
         ["SpkLead", "Board"], ["SpkLead", "CablePack"], ["LidScrewR", "Speaker"], ["LidScrewR", "Plate"], ["Lid", "Plate"]]
r = run([{"command": "inspect.clearance", "params": {"pairs": PAIRS, "clearance": 40}}], "chk_clearance")
near = {(x["a"], x["b"]): round(x["distance_mm"], 3) for x in r[0].get("near", [])}
near.update({(x["a"], x["b"]): 0.0 for x in r[0].get("overlaps", [])})
report["clearance"] = {f"{a} / {b}": near.get((a, b), near.get((b, a))) for a, b in PAIRS}

# 4. assembly order, checked backwards: every group comes out the way it went in, collisions after each step.
# The hood (the bezel with the display and the camera, screwed to the cap with the board) lifts straight up off the
# body; the lid and the speaker lift out of the box. On the bench the cap slides back along the roof out of the
# bezel (the two hood screws are out) and lifts off, the plate with the display leaves the
# bezel backward along the face's normal, and the camera its pocket.
steps = []          # (label, group, parts that stay, [commands]) run in one script, a check after each
for d in (0.5, 1, 2, 5, 10, 20, 30, 40, 50, 60):
    prev = {0.5: 0, 1: 0.5, 2: 1, 5: 2, 10: 5}.get(d, d - 10)
    steps.append((f"hood up {d} mm", HOOD_GROUP, ["Base", "Lid", "Speaker", "LidScrew", "LidScrewR", "LidScrewL"],
                  [mv(HOOD_GROUP, translate=[0, 0, d - prev])]))
for d in (5, 10, 20, 30):
    prev = {5: 0, 10: 5}.get(d, d - 10)
    steps.append((f"lid up {d} mm", ["Lid"], ["Base", "Speaker"], [mv(["Lid"], translate=[0, 0, d - prev])]))
for d in (5, 10, 20, 30, 40):
    prev = {5: 0, 10: 5}.get(d, d - 10)
    steps.append((f"speaker up {d} mm", ["Speaker"], ["Base"], [mv(["Speaker"], translate=[0, 0, d - prev])]))
DOWN_ROOF = [0.0, g.CP, -g.SP]         # back along the roof's slope: the way the cap leaves the bezel
done = 0
for d in (1, 2, 4, 6):
    steps.append((f"cap with the board {d} mm back along the roof, out of the bezel", CAP_GROUP, BEZEL_GROUP,
                  [mv(CAP_GROUP, translate=[v * (d - done) for v in DOWN_ROOF])]))
    done = d
for d in (10, 20, 30):
    steps.append((f"cap with the board {d} mm up", CAP_GROUP, BEZEL_GROUP, [mv(CAP_GROUP, translate=[0, 0, 10])]))
done = 0
for d in (1, 3, 6, 10, 15):
    steps.append((f"plate with the display {d} mm back out of the bezel", PLATE_GROUP, ["Shell", "Camera"],
                  [mv(PLATE_GROUP, translate=[v * (d - done) for v in BACK])]))
    done = d
done = 0
for d in (3, 6, 10):
    steps.append((f"camera {d} mm back out of its pocket", ["Camera"], ["Shell"],
                  [mv(["Camera"], translate=[v * (d - done) for v in BACK])]))
    done = d
cmds, index = [], []
for i, (label, group, stay, ms) in enumerate(steps):
    for m in ms:
        m["params"]["name"] = f"Asm{i}"
        cmds.append(m)
    cmds.append(interf(group, stay))
    index.append((label, len(cmds) - 1))
r = run(cmds, "chk_assembly")
report["assembly"] = [(label, pairs_of(r[k])) for label, k in index]

# 5. the speaker box's air: the void behind the leaning wall, under the roof and its 45-degree sides, and the hatch
# up to the lid, less the columns, the speaker, its screws and its lead (the 0.6 mm gasket gap under the flange counts
# as air)
B = [bx("AirBlock", [-60, -60, g.Z_BAF], [60, 90, g.ROOF_U], "Air")]
for nm, edge, side in (("R", g.HATCH_X, "x+"), ("L", g.HATCH_X, "x-"), ("B", g.Y_H1, "y+"), ("F", g.Y_H0, "y-")):
    s = 1 if side[1] == "+" else -1
    if side[0] == "x":
        B.append(bx("AirCut" + nm, [min(s * edge, s * (edge + 100)), -60, g.ROOF_U],
                    [max(s * edge, s * (edge + 100)), 120, g.ROOF_U + 100], "AirCut" + nm))
        B.append(mv(["AirCut" + nm], angle=s * 45, axis=[0, 1, 0], origin=[s * edge, 0, g.ROOF_U], name="AirTurn" + nm))
    else:
        B.append(bx("AirCut" + nm, [-60, min(edge, edge + s * 100), g.ROOF_U], [60, max(edge, edge + s * 100), g.ROOF_U + 100],
                    "AirCut" + nm))
        B.append(mv(["AirCut" + nm], angle=-s * 45, axis=[1, 0, 0], origin=[0, edge, g.ROOF_U], name="AirTurn" + nm))
B += [cb("AirTrim", "Air", ["AirCutR", "AirCutL", "AirCutB", "AirCutF"], "cut"),
      cb("AirBehindWall", "Air", ["FrontW1"], "cut", keep=True),
      cb("AirInCav", "Air", ["Cav"], "intersect", keep=True),
      bx("AirHatch", [-g.HATCH_X, g.Y_H0, g.ROOF_U - 0.01], [g.HATCH_X, g.Y_H1, g.LID_B], "AirH"),
      cb("AirJoinHatch", "Air", ["AirH"], "join"),
      {"command": "inspect.measure", "params": {"body": "Air"}},
      cb("AirLessParts", "Air", ["Base", "Lid", "Speaker", "SpkLead"] + g.SPK_SCREWS, "cut", keep=True),
      {"command": "inspect.measure", "params": {"body": "Air"}}]
r = run(B, "chk_box")


def air(res):
    return round(next(x["volume_mm3"] for x in res["bodies"] if x["name"] == "Air"), 0)


report["box_air_mm3"] = {"gross": air(r[-3]), "net": air(r[-1])}

# 6. overhangs past 45 degrees in each part's print orientation: the body and the lid as they stand, the bezel on
# its face, the plate on its inner face, the cap on its front end (all three: up is into the device along the face)
ORIENT = {"Base": [0, 0, 1], "Shell": BACK, "Plate": BACK, "Cap": BACK, "Lid": [0, 0, 1]}
r = run([{"command": "inspect.overhang.report", "params": {"body": b, "direction": d, "angle": 45}}
         for b, d in ORIENT.items()], "chk_overhang")
report["overhang"] = {b: {"area_mm2": round(x["total_area_mm2"], 1), "complete": x["complete"],
                          "unchecked_faces": len(x.get("unchecked", [])),
                          "faces": [(round(f["area_mm2"], 1), round(f["steepest_angle_deg"], 1),
                                     [round(v, 1) for v in f["steepest_point_mm"]]) for f in x["faces"]]}
                      for b, x in zip(ORIENT, r)}

# 7. volumes, centres of mass and bounding boxes for stability.py and export.py; the plug's height above the desk
r = run([{"command": "inspect.measure", "params": {}}], "chk_measure")
report["bodies"] = {x["name"]: {"volume_mm3": round(x["volume_mm3"], 2), "com": [round(v, 3) for v in x["center_of_mass"]],
                                "bbox": [[round(v, 2) for v in x["bbox"]["min"]], [round(v, 2) for v in x["bbox"]["max"]]]}
                    for x in r[0]["bodies"]}
report["usb_plug_lowest_above_desk_mm"] = round(report["bodies"]["UsbPlug"]["bbox"][0][2] + 1.0 - g.PAD_T, 2)
bb = [report["bodies"][b]["bbox"] for b in PRINTED]
report["outer_size_mm"] = [round(max(b[1][i] for b in bb) - min(b[0][i] for b in bb), 2) for i in range(3)]
# the microphone holes: from the microphone's top straight up to the roof's outside
report["mic_hole_mm"] = {"microphone top to the surface": round(g.W_ROOF - (g.D_B + 0.98), 2),
                         "of that in plastic (boss and roof)": round(g.W_ROOF - g.BOSS_W, 2)}

# 8. tool access: every screw driven and every connector plugged at its step, with the parts then in place
report["access"] = access.check(WORK, SC, MODEL)

with open(os.path.join(WORK, "checks.json"), "w") as f:
    json.dump(report, f, indent=1)

print("interference (assembled):")
for k, v in report["interference"].items():
    print(f"  {k}: {v if v else 'none'}")
print("thickness (min 1.6 mm): " + "; ".join(f"{k} {v['thinnest']} at {v['at']} ({v['below_1_6']}/{v['measured']} below)"
                                              for k, v in report["thickness"].items()))
print("clearances (mm):")
for k, v in report["clearance"].items():
    print(f"  {k}: {v}")
print("assembly, taken apart in reverse order:")
for label, p in report["assembly"]:
    print(f"  {label}: {p if p else 'clear'}")
print("overhangs past 45 deg (print orientation): " + "; ".join(
    f"{b} {v['area_mm2']} mm2 on {len(v['faces'])} faces ({v['unchecked_faces']} curved faces unchecked)"
    for b, v in report["overhang"].items()))
print(f"speaker box air: {report['box_air_mm3']}")
print(f"outer size {report['outer_size_mm']}; lengths: {report['lengths_mm']}; mic holes: {report['mic_hole_mm']}; "
      f"USB plug's lowest point {report['usb_plug_lowest_above_desk_mm']} mm above the desk")
print(access.summary(report["access"]))
