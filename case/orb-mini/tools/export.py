# Exports the Orb Mini from the SolidCraft model: the STEP of the printed parts (standing pose), one STL per printed
# part laid on its print face, the fit test, and the meshes render.py needs (the assembly and the x >= 0 halves of
# the case, of the bought parts and of the cables).
#
# Usage: python3 export.py <work_dir> <case_dir> [solidcraft-cli]
#   needs work_dir/mini.sc (checks.py builds it); writes case_dir/orb-mini.step, case_dir/stl/*.stl and
#   work_dir/render/*.stl
import json
import os
import subprocess
import sys

import gen_mini as g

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


STAND_INS = ["PCB", "PcbBack", "LCM", "Standoff1", "Standoff2", "Standoff3", "Header", "FpcSocket", "Camera", "Board",
             "SpkPlug", "MicFoamR", "MicFoamL", "Speaker"] + g.SCREWS

# the assembly and the bought parts for the renders (standing pose)
# Keep the front separate so its black finish can follow the same part boundary in the cutaway.
BODY = [b for b in g.PRINTED if b != "Bezel"]
c("file.export_stl", path=os.path.join(RENDER, "assembly.stl"), bodies=BODY)
c("file.export_stl", path=os.path.join(RENDER, "bezel.stl"), bodies=["Bezel"])
c("file.export_stl", path=os.path.join(RENDER, "parts.stl"), bodies=STAND_INS)
c("file.export_step", path=os.path.join(CASE, "orb-mini.step"), bodies=g.PRINTED)

# fit test: the bezel's front 4.5 mm (the lip, the glass seat and the start of the PCB cavity), cut from a copy
c("solid.move", name="FitCopy", bodies=["Bezel"], copy=True, translate=[0, 0, 0], body_name="FitTest")
c("solid.box", name="FitSlabBox", corner=[-45, -g.F - 1, -45], length=90, width=g.F + 1 + g.GF + 3.3, height=90,
  operation="new_body", body_name="FitSlab")
c("solid.move", name="FitSlabTilt", bodies=["FitSlab"], angle=f"{-g.TILT} deg", axis=[1, 0, 0], origin=[0, 0, 0])
c("solid.combine", name="FitCut", target="FitTest", tools=["FitSlab"], operation="intersect", keep_tools=False)

# print faces: bezel and fit test on the face, ring on its back
face_pt = world(-g.F, -g.DZ, x=(g.OPEN + g.RF) / 2)   # on the face, beside the opening
c("body.print_face", body="Bezel", point=face_pt)
c("body.print_face", body="FitTest", point=face_pt)
# (the dome stands on its foot already: its foot is one face of several features, which print_face cannot name, so a
# copy is lifted onto z = 0 and exported as it stands)
c("solid.move", name="DomePlaced", bodies=["Dome"], copy=True, translate=[0, 0, round(g.ZF, 4)], body_name="DomeOnBed")
c("body.print_face", body="Ring", point=world(g.S + g.RING_T - 0.01, -g.DZ + 10.0))         # its back, the rim up
# (the lid's front is one plane of the panel and the block, which print_face cannot name either: a copy is turned so
# that this plane lies on z = 0)
c("solid.move", name="LidTurned", bodies=["Lid"], copy=True, angle=f"{90 + g.TILT} deg", axis=[1, 0, 0], origin=[0, 0, 0],
  body_name="LidOnBed")
c("solid.move", name="LidLifted", bodies=["LidOnBed"], translate=[0, 0, round(g.N_P1, 4)])
LAID = [b for b in g.PRINTED if b not in ("Dome", "Lid")] + ["FitTest"]
c("body.print_faces", bodies=LAID)
for name in LAID:
    fn = "fit_test" if name == "FitTest" else name.lower()
    c("file.export_stl", path=os.path.join(CASE, "stl", fn + ".stl"), bodies=[name], lay_on_print_faces=True)
c("file.export_stl", path=os.path.join(CASE, "stl", "dome.stl"), bodies=["DomeOnBed"])
c("file.export_stl", path=os.path.join(CASE, "stl", "lid.stl"), bodies=["LidOnBed"])

# halves for the cutaway (x >= 0), cut from copies
HALF_STL = {"CaseHalf": "half", "BezelHalf": "bezel_half", "PartsHalf": "parts_half", "CablesHalf": "cables_half"}
for src, dst in ((BODY, "CaseHalf"), (["Bezel"], "BezelHalf"), (STAND_INS, "PartsHalf"), (g.CABLES, "CablesHalf")):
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
        c("solid.box", name=f"Keep{n}", corner=[0, -80, -80], length=80, width=160, height=160, operation="new_body",
          body_name=f"Keep{n}")
        c("solid.combine", name=f"Half{n}", target=n, tools=[f"Keep{n}"], operation="intersect", keep_tools=False)
    c("file.export_stl", path=os.path.join(RENDER, HALF_STL[dst] + ".stl"), bodies=names)

path = os.path.join(WORK, "export.json")
with open(path, "w") as f:
    json.dump({"commands": cmds}, f, indent=1)
out = os.path.join(WORK, "export.out.json")
subprocess.run([SC, "run", path, "--in", os.path.join(WORK, "mini.sc"), "--results", "--json-out", out, "--quiet"],
               check=False)
with open(out) as f:
    res = json.load(f)
if isinstance(res, dict) and "error" in res:
    raise SystemExit(res["error"])
for step, r in zip(cmds, res):
    if step["command"] == "body.print_faces":
        print("print faces:", json.dumps(r)[:600])
print("written:", sorted(os.listdir(os.path.join(CASE, "stl"))), sorted(os.listdir(RENDER)))
