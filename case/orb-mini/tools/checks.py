# Physical checks of the Orb Mini case, all run by SolidCraft on the model gen_mini.py builds: collisions, wall
# thickness, clearances (display seat, USB-C plug, camera, board), the camera's view cone, the assembly order (each
# group of parts taken out the way it went in, checked for collisions at every step), the speaker box's air volume,
# the cable lengths, the parts' volumes and centres of mass for stability.py, and tool access (access.py: every screw
# driven and every connector plugged at its step of the assembly order).
#
# Usage: python3 checks.py <work_dir> [solidcraft-cli]
#   builds work_dir/mini.sc from gen_mini.py's script if it is missing, runs every check and writes
#   work_dir/checks.json (the raw SolidCraft results) and prints a summary.
import json
import math
import os
import subprocess
import sys

import access
import gen_mini as g

WORK = sys.argv[1] if len(sys.argv) > 1 else "work"
SC = sys.argv[2] if len(sys.argv) > 2 else "/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli"
os.makedirs(WORK, exist_ok=True)
MODEL = os.path.join(WORK, "mini.sc")

PRINTED = g.PRINTED
BEZEL_GROUP = ["Bezel", "Ring", "RingScrew1", "RingScrew2", "RingScrew3"] + g.DISPLAY + ["Camera"]
LID_GROUP = ["Lid", "Board", "SpkPlug", "MicFoamR", "MicFoamL", "BoardScrew1", "BoardScrew2"]
SPK_GROUP = ["Speaker"]
OUT_DIR = [0.0, -g.C_, g.S_]          # the face's normal, world: the way the bezel goes on and off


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
    with open(os.path.join(WORK, "mini.json"), "w") as f:
        json.dump({"commands": g.cmds}, f)
    subprocess.run([SC, "run", os.path.join(WORK, "mini.json"), "--save", MODEL, "--quiet"], check=True)

report = {"lengths_mm": {"flat cable path": round(g.CABLE_LEN, 1), "flat cable": 200.0,
                         "camera flex path": round(g.FLEX_LEN, 1), "camera flex, head to end": 62.0,
                         "speaker lead, plug to lugs": round(g.LEAD_LEN, 1),
                         "speaker lead, shortest way": round(g.LEAD_MIN, 1)}}

# 1. collisions in the assembled state
r = run([interf(PRINTED, g.BOUGHT), {"command": "inspect.interference", "params": {"bodies": PRINTED}},
         interf(["ViewCone"], ["Bezel", "Dome", "Ring"]), interf(["UsbPlug"], PRINTED),
         interf(g.CABLES, PRINTED + ["Speaker"]), interf(["ViewWide"], ["Bezel"])], "chk_interference")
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

# the same without the mic holes and the crush ribs: their rims and the ribs themselves are thin by nature
variant = [c for c in g.cmds if not (c["params"].get("name", "") == "MicHoles" or
                                     c["params"].get("name", "").startswith("CamRib"))]
path = os.path.join(WORK, "variant.json")
with open(path, "w") as f:
    json.dump({"commands": variant + thickness}, f)
out = os.path.join(WORK, "variant.out.json")
subprocess.run([SC, "run", path, "--results", "--json-out", out, "--quiet"], stdout=subprocess.DEVNULL,
               stderr=subprocess.DEVNULL)
with open(out) as f:
    report["thickness_without_holes_and_ribs"] = samples(json.load(f))

# 3. clearances: the nearest distance of each pair
PAIRS = [["Glass", "Bezel"], ["LCM", "Bezel"], ["PCB", "Bezel"], ["PcbBack", "Ring"], ["Header", "Ring"],
         ["FpcSocket", "Ring"], ["Camera", "Dome"], ["Camera", "Board"], ["Board", "Dome"], ["Board", "Bezel"],
         ["Board", "Lid"], ["BoardScrew1", "Dome"], ["UsbPlug", "Dome"], ["UsbPlug", "Lid"],
         ["SpkPlug", "Lid"], ["Speaker", "Dome"], ["Speaker", "Lid"], ["Bezel", "Dome"], ["Lid", "Dome"],
         ["Lid", "Bezel"], ["Ring", "Dome"], ["Ring", "Lid"], ["Flex", "Bezel"], ["Flex", "Dome"], ["FlexMid", "Dome"],
         ["CableB", "Ring"], ["CableB", "Dome"], ["CableC", "Lid"], ["CableD", "Board"], ["CablePack", "Lid"],
         ["CablePack", "Board"], ["CableE", "Dome"], ["CableTurn", "Bezel"], ["Glass", "Dome"], ["LCM", "Dome"],
         ["PCB", "Dome"], ["Ring", "Dome"], ["RingScrew3", "Dome"], ["CableC", "Dome"], ["CableC", "Board"],
         ["Flex", "Board"], ["TabScrewR", "Bezel"], ["SpkLead", "Lid"], ["SpkLead", "Speaker"], ["SpkLead", "Dome"],
         ["LidScrewR", "Board"]]
r = run([{"command": "inspect.clearance", "params": {"pairs": PAIRS, "clearance": 40}}], "chk_clearance")
near = {(x["a"], x["b"]): round(x["distance_mm"], 3) for x in r[0].get("near", [])}
near.update({(x["a"], x["b"]): 0.0 for x in r[0].get("overlaps", [])})
report["clearance"] = {f"{a} / {b}": near.get((a, b), near.get((b, a))) for a, b in PAIRS}

# 4. assembly order, checked backwards: every group comes out the way it went in, collisions after each step.
# The two screws under the foot are out first. The bezel (with the display, the ring and the camera) swings open
# about the seam's top edge (the lip and the ridge are arcs round it), 25 degrees, and comes out along the face's
# normal; then the lid, carrying the board, slides out level (the USB-C plug is out first); then the speaker lifts
# straight up out of the box, through the hatch in the roof and the front wall, and comes out through the front.
STAY_BEZEL = ["Dome"] + LID_GROUP + ["Speaker"]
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
for d in (1, 2, 5, 10, 20, 30, 40, 50, 60, 70):
    prev = {1: 0, 2: 1, 5: 2, 10: 5}.get(d, d - 10)
    steps.append((f"lid with the board out {d} mm, level", LID_GROUP, ["Dome", "Speaker"],
                  [mv(LID_GROUP, translate=[0, -(d - prev), 0])]))
for d in (5, 10, 20):
    prev = {5: 0, 10: 5}.get(d, d - 10)
    steps.append((f"speaker up {d} mm out of the box", SPK_GROUP, ["Dome"], [mv(SPK_GROUP, translate=[0, 0, d - prev])]))
for d in (10, 20, 30, 40, 50, 60):
    steps.append((f"speaker out {d} mm along the face's normal", SPK_GROUP, ["Dome"],
                  [mv(SPK_GROUP, translate=[v * 10 for v in OUT_DIR])]))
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

# the glass seat: the glass's edge against the bezel
cmds = [{"command": "solid.cylinder", "params": {"name": "GlassEdgePart", "base": [0, g.GF + 0.2, -g.DZ],
                                                 "radius": g.GLASS_R, "height": 0.5, "axis": "Y",
                                                 "operation": "new_body", "body_name": "GlassEdge"}},
        mv(["GlassEdge"], angle=-g.TILT, axis=[1, 0, 0], origin=[0, 0, 0], name="GlassEdgeTilt"),
        {"command": "inspect.clearance", "params": {"pairs": [["GlassEdge", "Bezel"]], "clearance": 5}}]
r = run(cmds, "chk_glass")
report["clearance"]["glass edge / bezel seat (radial)"] = round(r[-1]["near"][0]["distance_mm"], 3)

# 5. the speaker box's air: the void behind the leaning wall, under the roof and its 45-degree sides and back, and
# the hatch up to the lid, less the columns, the stops, the speaker, its screws and its lead (the 0.6 mm gasket gap
# under the flange is counted as air)
B = [bx("AirBlock", [-45, -45, g.Z_BAF], [45, 45, g.ROOF_U], "Air"),
     bx("AirFrontBox", [-70, -70, -70], [70, -g.N_WI, 70], "AirFront"),
     bx("AirPanelBox", [-70, -70, -70], [70, -g.N_P0, 70], "AirPanel"),
     mv(["AirFront", "AirPanel"], angle=-g.TILT, axis=[1, 0, 0], origin=[0, 0, 0], name="AirFrontTilt"),
     bx("AirBackBox", [-70, -90, g.W_RU], [70, 90, 120], "AirBack"),
     mv(["AirBack"], angle=-g.PHI, axis=[1, 0, 0], origin=[0, 0, 0], name="AirBackTilt"),
     bx("AirCutR", [g.ROOF_XU, -70, g.ROOF_U], [g.ROOF_XU + 100, 70, g.ROOF_U + 100], "AirCutR"),
     mv(["AirCutR"], angle=45, axis=[0, 1, 0], origin=[g.ROOF_XU, 0, g.ROOF_U], name="AirTurnR"),
     bx("AirCutL", [-g.ROOF_XU - 100, -70, g.ROOF_U], [-g.ROOF_XU, 70, g.ROOF_U + 100], "AirCutL"),
     mv(["AirCutL"], angle=-45, axis=[0, 1, 0], origin=[-g.ROOF_XU, 0, g.ROOF_U], name="AirTurnL"),
     cb("AirTrim", "Air", ["AirFront", "AirBack", "AirCutR", "AirCutL"], "cut", keep=True),
     {"command": "solid.sphere", "params": {"name": "AirBallPart", "center": [0, 0, 0], "radius": g.RI,
                                            "operation": "new_body", "body_name": "AirBall"}},
     cb("AirInBall", "Air", ["AirBall"], "intersect"),
     # the hatch: through the roof up to the lid, and through the front wall up to the lid's panel
     bx("AirHatch", [-g.HATCH_X, -32, g.Z_NOTCH], [g.HATCH_X, g.Y_H1, g.LID_B], "AirH"),
     cb("AirHatchFront", "AirH", ["AirPanel"], "cut"),
     cb("AirJoinHatch", "Air", ["AirH"], "join"),
     {"command": "inspect.measure", "params": {"body": "Air"}},
     cb("AirLessParts", "Air", ["Dome", "Lid", "Speaker", "SpkScrewR", "SpkScrewL", "SpkLead"], "cut", keep=True),
     {"command": "inspect.measure", "params": {"body": "Air"}}]
r = run(B, "chk_box")


def air(res):
    return round(next(x["volume_mm3"] for x in res["bodies"] if x["name"] == "Air"), 0)


report["box_air_mm3"] = {"gross": air(r[-3]), "net": air(r[-1])}

# 5b. the two tab screws' paths through the foot must stay open: a D1.9 core through the floor less the dome keeps
# all its volume, and so does a cone the size of the countersunk head
B = []
z_foot = -g.ZF
L_SHANK = g.ZF + g.Z_TONGUE - 0.1
for sx, n in ((g.TAB_X, "R"), (-g.TAB_X, "L")):
    B.append({"command": "solid.cylinder", "params": {"name": "ScrewProbe" + n, "base": [sx, g.TAB_Y, z_foot + 0.05],
              "radius": 0.95, "height": L_SHANK, "axis": "Z", "operation": "new_body", "body_name": "ScrewProbe" + n}})
    B.append({"command": "solid.cone", "params": {"name": "HeadProbe" + n, "base": [sx, g.TAB_Y, z_foot], "radius": 1.9,
              "top_radius": 1.0, "height": 0.9, "axis": "Z", "operation": "new_body", "body_name": "HeadProbe" + n}})
B.append({"command": "inspect.measure", "params": {}})
for n in ("R", "L"):
    B.append(cb("ScrewProbeLessDome" + n, "ScrewProbe" + n, ["Dome"], "cut", keep=True))
    B.append(cb("HeadProbeLessDome" + n, "HeadProbe" + n, ["Dome"], "cut", keep=True))
B.append({"command": "inspect.measure", "params": {}})
r = run(B, "chk_screw_path")
measured = [x for x in r if isinstance(x, dict) and x.get("bodies") and isinstance(x["bodies"][0], dict)]
vol0 = {x["name"]: round(x["volume_mm3"], 2) for x in measured[0]["bodies"]}
vol1 = {x["name"]: round(x["volume_mm3"], 2) for x in measured[-1]["bodies"]}
report["bezel_screw_path_open"] = {k: f"{vol1.get(k, 0.0)} of {vol0[k]} mm3" for k in sorted(vol0) if "Probe" in k}

# 6. overhangs past 45 degrees in each part's print orientation: dome on its foot, bezel on its face and lid on its
# panel's front (both: up is into the device along the face's normal), ring on its back (up is out of the device). The report counts the face on the
# bed too, where it is not the lowest one.
UP_BEZEL = [0.0, g.C_, -g.S_]
ORIENT = {"Dome": [0, 0, 1], "Bezel": UP_BEZEL, "Ring": OUT_DIR, "Lid": UP_BEZEL}
r = run([{"command": "inspect.overhang.report", "params": {"body": b, "direction": d, "angle": 45}}
         for b, d in ORIENT.items()], "chk_overhang")
report["overhang"] = {b: {"area_mm2": round(x["total_area_mm2"], 1), "complete": x["complete"],
                          "unchecked_faces": len(x.get("unchecked", [])),
                          "faces": [(round(f["area_mm2"], 1), round(f["steepest_angle_deg"], 1),
                                     [round(v, 1) for v in f["steepest_point_mm"]]) for f in x["faces"]]}
                      for b, x in zip(ORIENT, r)}

# 7. volumes, centres of mass and bounding boxes for stability.py and export.py; the plug's height above the desk
r = run([{"command": "inspect.measure", "params": {}}], "chk_measure")
bodies = r[0]["bodies"]
report["bodies"] = {x["name"]: {"volume_mm3": round(x["volume_mm3"], 2), "com": [round(v, 3) for v in x["center_of_mass"]],
                                "bbox": [[round(v, 2) for v in x["bbox"]["min"]], [round(v, 2) for v in x["bbox"]["max"]]]}
                    for x in bodies}
report["usb_plug_lowest_above_desk_mm"] = round(report["bodies"]["UsbPlug"]["bbox"][0][2] + g.ZF, 2)
# the microphone holes: from the microphone's top to the ball's surface, along the board's normal
r_m = math.hypot(16.7, g.TAU_M)
y_lo, z_lo = g.dev2world(-g.F, -g.RF)
report["face_mm"] = {"lean (deg)": g.TILT, "lowest point above the desk": round(z_lo + g.ZF, 2),
                     "glass's lower edge above the desk": round(g.dev2world(g.GF, -g.DZ - g.GLASS_R)[1] + g.ZF, 2),
                     "depth, the face's lower edge to the ball's back": round(g.R - y_lo, 2),
                     "height": round(g.R + g.ZF, 2)}
report["mic_hole_mm"] = {"microphone top to the surface": round(math.sqrt(g.R ** 2 - r_m ** 2) - (g.D_B + 0.98), 2),
                         "of that in plastic (boss and shell)": round(math.sqrt(g.R ** 2 - r_m ** 2) - g.BOSS_W, 2)}

# 8. tool access: every screw driven and every connector plugged at its step, with the parts then in place
report["access"] = access.check(WORK, SC, MODEL)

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
print(f"face: {report['face_mm']}")
print(f"lengths: {report['lengths_mm']}; mic holes: {report['mic_hole_mm']}; "
      f"USB plug's lowest point {report['usb_plug_lowest_above_desk_mm']} mm above the desk")
print(access.summary(report["access"]))
