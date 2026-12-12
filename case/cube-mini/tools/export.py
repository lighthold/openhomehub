# Exports the Cube Mini from the SolidCraft model: the STEP of the printed parts (in place), one STL per printed part
# laid on its print face, the fit test, and the meshes render.py needs (the assembly and the x >= 0 halves of the
# case, of the bought parts and of the cables).
#
# Usage: python3 export.py <work_dir> <case_dir> [solidcraft-cli]
#   needs work_dir/cube.sc and work_dir/checks.json (checks.py writes both); writes case_dir/cube-mini.step,
#   case_dir/stl/*.stl and work_dir/render/*.stl
import json
import os
import subprocess
import sys

import gen_cube_mini as g

WORK, CASE = sys.argv[1], sys.argv[2]
SC = sys.argv[3] if len(sys.argv) > 3 else "/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli"
CASE, WORK = os.path.abspath(CASE), os.path.abspath(WORK)
RENDER = os.path.join(WORK, "render")
os.makedirs(os.path.join(CASE, "stl"), exist_ok=True)
os.makedirs(RENDER, exist_ok=True)
cmds = []
with open(os.path.join(WORK, "checks.json")) as f:
    BBOX = {k: v["bbox"] for k, v in json.load(f)["bodies"].items()}


def c(cmd, **p):
    cmds.append({"command": cmd, "params": p})


def world(yd, zd, x=0.0):
    y, z = g.dev2world(yd, zd)
    return [x, round(y, 4), round(z, 4)]


STAND_INS = ["LCM", "PCB", "PcbBack", "Standoff1", "Standoff2", "Standoff3", "Standoff4", "Header", "FpcSocket",
             "Camera", "Board", "SpkPlug", "MicFoamR", "MicFoamL", "Speaker"] + g.SCREWS

# the assembly and the bought parts for the renders (in place)
# Keep the front separate so its black finish can follow the same part boundary in the cutaway.
BODY = [b for b in g.PRINTED if b != "Shell"]
c("file.export_stl", path=os.path.join(RENDER, "assembly.stl"), bodies=BODY)
c("file.export_stl", path=os.path.join(RENDER, "bezel.stl"), bodies=["Shell"])
c("file.export_step", path=os.path.join(CASE, "cube-mini.step"), bodies=g.PRINTED)

# fit test: the bezel's front 5 mm (the skin, the window and the start of the glass pocket), cut from a copy
c("solid.move", name="FitCopy", bodies=["Shell"], copy=True, translate=[0, 0, 0], body_name="FitTest")
c("solid.box", name="FitSlabBox", corner=[-60, -60, -60], length=120, width=60 + g.GF + 3.4, height=180,
  operation="new_body", body_name="FitSlab")
c("solid.move", name="FitSlabTilt", bodies=["FitSlab"], angle=f"{-g.TILT} deg", axis=[1, 0, 0], origin=[0, 0, 0])
c("solid.combine", name="FitCut", target="FitTest", tools=["FitSlab"], operation="intersect", keep_tools=False)

# print faces: the bezel and the fit test on the face, the plate on its inner face, the body on its underside (its
# rim, outside the recess), the cap on its front end, the lid on its underside
face_pt = world(0.0, g.O1 + 1.0, x=12.0)           # on the face, between the window and the camera
c("body.print_face", body="Shell", point=face_pt)
c("body.print_face", body="FitTest", point=face_pt)
c("body.print_face", body="Plate", point=world(g.SO, g.GZ, x=5.0))
c("body.print_face", body="Base", point=[g.W2 - 1.0, 30.0, 0.0])
c("body.print_face", body="Cap", point=[0.0, *[round(v, 4) for v in g.brd2world(g.TAU_S, g.W_IN + 1.0)]])
c("body.print_face", body="Lid", point=[19.0, 45.0, g.LID_B])
c("body.print_faces", bodies=g.PRINTED + ["FitTest"])
for name in g.PRINTED + ["FitTest"]:
    fn = {"FitTest": "fit_test", "Shell": "bezel", "Base": "body"}.get(name, name.lower())
    c("file.export_stl", path=os.path.join(CASE, "stl", fn + ".stl"), bodies=[name], lay_on_print_faces=True)

# halves for the cutaway (x >= 0), cut from copies
HALF_STL = {"CaseHalf": "half", "BezelHalf": "bezel_half", "PartsHalf": "parts_half", "CablesHalf": "cables_half"}
for src, dst in ((BODY, "CaseHalf"), (["Shell"], "BezelHalf"), (STAND_INS, "PartsHalf"), (g.CABLES, "CablesHalf")):
    names = []
    for b in src:
        lo, hi = BBOX[b]
        if hi[0] <= 0:
            continue                    # wholly on the cut-away side
        c("solid.move", name=f"Copy{b}{dst}", bodies=[b], copy=True, translate=[0, 0, 0], body_name=f"{b}{dst}")
        names.append(f"{b}{dst}")
    for n in names:
        if BBOX[n[:-len(dst)]][0][0] >= 0:
            continue                    # wholly on the kept side
        c("solid.box", name=f"Keep{n}", corner=[0, -80, -80], length=80, width=200, height=200, operation="new_body",
          body_name=f"Keep{n}")
        c("solid.combine", name=f"Half{n}", target=n, tools=[f"Keep{n}"], operation="intersect", keep_tools=False)
    c("file.export_stl", path=os.path.join(RENDER, HALF_STL[dst] + ".stl"), bodies=names)

path = os.path.join(WORK, "export.json")
with open(path, "w") as f:
    json.dump({"commands": cmds}, f, indent=1)
out = os.path.join(WORK, "export.out.json")
subprocess.run([SC, "run", path, "--in", os.path.join(WORK, "cube.sc"), "--results", "--json-out", out, "--quiet"],
               check=False)
with open(out) as f:
    res = json.load(f)
if isinstance(res, dict) and "error" in res:
    raise SystemExit(res["error"])
for step, r in zip(cmds, res):
    if step["command"] == "body.print_faces":
        print("print faces:", json.dumps(r)[:600])
print("written:", sorted(os.listdir(os.path.join(CASE, "stl"))), sorted(os.listdir(RENDER)))
