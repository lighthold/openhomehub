# Tool access for the Orb Mini: can every screw be driven and every connector be plugged by hand, at the step of the
# assembly order where it happens? The other checks test parts against parts; this one tests tools and fingers
# against the parts that are in place at that step (everything fitted later is absent), in SolidCraft.
#
# For every screw, in the order it is driven:
#   driver  a shaft D4 x 60 mm (never thinner than the head) and a handle D25 x 80 mm, straight out along the screw's
#           axis from its head: it touches no part present;
#   spare   the same shaft 0.5 mm larger all round (D5): the driver passes every hole and edge with 0.5 mm to spare
#           (only a countersunk head's own surface, flush with the shaft's end, may touch it);
#   sweep   the head carried out along the axis by the screw's length plus 10 mm: the screw, held on the driver's
#           tip, comes in touching nothing but the part its head bears on.
# For every connector plugged inside the case: a finger (D16, a round end, 60 mm long) reaches it from an open side,
# a 5 mm probe reaches its latch, and a plug that is pushed home has room to travel. A connector plugged while its
# cable already ties two parts together needs 30 mm of spare cable in the model, so that part can be held 30 mm off.
# A part that must be held while its first screw goes in either sits in a locating feature (moved 1 mm any way in
# its plane it runs into it) or can be held by a finger from outside while the driver is in place.
#
# Usage: python3 access.py <work_dir> [solidcraft-cli]   (checks.py runs it as well; both need work_dir/mini.sc)
import json
import math
import os
import subprocess
import sys

import gen_mini as g

SHAFT_R, SHAFT_L, HANDLE_R, HANDLE_L, SPARE = 2.0, 60.0, 12.5, 80.0, 0.5
FINGER_R, LATCH_R, PROBE_L, GAP = 8.0, 2.5, 60.0, 0.2
SHIFT, TETHER = 1.0, 30.0
HEAD_R, HEAD_H = 1.9, 1.3          # M2 pan head (D3.8 x 1.3); a countersunk head is D3.8 at the surface
TOOL = "Acc_"                      # every body this check makes starts with this


# ---------------------------------------------------------------- geometry
def add(a, b, k=1.0):
    return [a[i] + k * b[i] for i in range(3)]


def unit(v):
    n = math.sqrt(sum(x * x for x in v))
    return [x / n for x in v]


def d_dev(dy, dz):                 # a direction in the device frame (y back from the face, z up it), in the world
    return unit([0.0, dy * g.C_ + dz * g.S_, -dy * g.S_ + dz * g.C_])


def d_brd(dt, dw):                 # a direction in the board frame (tau down the board, w out of its microphone side)
    y, z = g.brd2world(dt, dw)
    return unit([0.0, y, z])


def p_dev(x, yd, zd):
    return [x, *g.dev2world(yd, zd)]


def p_brd(x, t, w):
    return [x, *g.brd2world(t, w)]


class Script:
    """The SolidCraft commands that build the tools and query them; query() returns the result's index."""

    def __init__(self):
        self.cmds = []

    def _p(self, stem, **p):
        p["name"] = f"{TOOL}{len(self.cmds)}{stem}"
        return p

    def cyl(self, base, axis, r, h, body):
        self.cmds.append({"command": "solid.cylinder", "params": self._p(
            "Cyl", base=[round(v, 4) for v in base], radius=r, height=round(h, 4), axis=[round(v, 6) for v in axis],
            operation="new_body", body_name=body)})

    def sphere(self, c, r, body):
        self.cmds.append({"command": "solid.sphere", "params": self._p(
            "Ball", center=[round(v, 4) for v in c], radius=r, operation="new_body", body_name=body)})

    def box(self, lo, hi, body):
        self.cmds.append({"command": "solid.box", "params": self._p(
            "Box", corner=[round(v, 4) for v in lo], length=round(hi[0] - lo[0], 4), width=round(hi[1] - lo[1], 4),
            height=round(hi[2] - lo[2], 4), operation="new_body", body_name=body)})

    def box_brd(self, lo, hi, body):
        """A box given in the board frame (x, tau, w), turned into the world as the board is."""
        self.box(lo, hi, body)
        self.cmds.append({"command": "solid.move", "params": self._p(
            "Turn", bodies=[body], angle=f"{-g.PHI} deg", axis=[1, 0, 0], origin=[0, 0, 0])})

    def shift(self, bodies, vec):
        self.cmds.append({"command": "solid.move", "params": self._p(
            "Shift", bodies=bodies, translate=[round(v, 4) for v in vec])})

    def join(self, target, tools):
        self.cmds.append({"command": "solid.combine", "params": self._p(
            "Join", target=target, tools=tools, operation="join", keep_tools=False)})

    def copy(self, bodies, vec, names):
        self.cmds.append({"command": "solid.move", "params": self._p(
            "Copy", bodies=bodies, copy=True, translate=[round(v, 4) for v in vec], body_names=names)})

    def query(self, cmd, params):
        self.cmds.append({"command": cmd, "params": params})
        return len(self.cmds) - 1

    def clearance(self, body, against):
        return self.query("inspect.clearance", {"bodies": [body], "against": against, "clearance": 60})


def probe(sc, body, target, approach, r):
    """A probe of radius r, 60 mm long with a round end, that comes along `approach` and stops GAP short of
    `target`."""
    a = unit(approach)
    c = add(target, a, -(r + GAP))
    sc.sphere(c, r, body)
    sc.cyl(c, [-v for v in a], r, PROBE_L - r, body + "Rod")
    sc.join(body, [body + "Rod"])


def other(x):
    return x["a"] if x["b"].startswith(TOOL) else x["b"]


def evaluate(res, allowed=(), target=None):
    """Overlaps, touches other than the allowed ones, the smallest clearance to anything but the target, and the
    distance to the target."""
    over = [(other(o), round(o["volume_mm3"], 3)) for o in res.get("overlaps", [])]
    touch, near, reach = [], [], None
    for x in res.get("near", []):
        o, d = other(x), x["distance_mm"]
        if d < 1e-3 and o not in allowed:
            touch.append(o)
        if o == target:
            reach = round(d, 2)
        elif d >= 1e-3:
            near.append((round(d, 2), o))
    if target and any(o == target for o, _ in over):
        reach = 0.0
    near.sort()
    return over, touch, (near[0] if near else (None, None)), reach


# ---------------------------------------------------------------- the check
def run(work, sc_bin, model, plan):
    screws, conns, holds = plan
    sc = Script()
    sc.box([-200, -200, -g.ZF - 0.4 - 20], [200, 200, -g.ZF - 0.4], TOOL + "Desk")   # under the 0.4 mm proud ring
    jobs, drv = [], {}
    for i, s in enumerate(screws):
        t = f"{TOOL}S{i}"
        ax = unit(s["axis"])
        sc.cyl(s["top"], ax, SHAFT_R, SHAFT_L, t + "Driver")
        sc.cyl(add(s["top"], ax, SHAFT_L), ax, HANDLE_R, HANDLE_L, t + "Handle")
        sc.join(t + "Driver", [t + "Handle"])
        sc.cyl(s["top"], ax, SHAFT_R + SPARE, SHAFT_L, t + "Spare")
        pan = s["head"] == "pan"
        sc.cyl(add(s["top"], ax, -HEAD_H) if pan else s["top"], ax, HEAD_R,
               s["length"] + 10 + (HEAD_H if pan else 0.0), t + "Sweep")
        drv[s["name"]] = t + "Driver"
        others = [b for b in s["present"] if b != s["name"]]
        jobs.append(("screw", s, {"driver": (sc.clearance(t + "Driver", others), ()),
                                  "spare": (sc.clearance(t + "Spare", others), () if pan else (s["bears"],)),
                                  "sweep": (sc.clearance(t + "Sweep", others), (s["bears"],) if pan else ())}))
    for i, c in enumerate(conns):
        p = f"{TOOL}C{i}"
        present, target, vec, ren = list(c["present"]), c["target"], [0.0, 0.0, 0.0], {}
        if "pose" in c:            # the part held off: copies of its bodies, moved
            moved, vec = c["pose"]
            names = [f"{b}_off{i}" for b in moved]
            sc.copy(moved, vec, names)
            ren = dict(zip(moved, names))
            present, target = [ren.get(b, b) for b in present], ren.get(target, target)
        q = {}
        for kind, (pt, ap) in c["probes"].items():
            probe(sc, p + kind, add(pt, vec), ap, FINGER_R if kind.startswith("finger") else LATCH_R)
            q[kind] = (sc.clearance(p + kind, present), ())
        if "travel" in c:          # the room a plug needs to be pushed home: its outline from 4 mm out to the socket
            lo, hi, skip = c["travel"]
            skip = [ren.get(b, b) for b in skip]
            sc.box_brd(lo, hi, p + "Travel")
            sc.shift([p + "Travel"], vec)
            q["travel"] = (sc.clearance(p + "Travel", [b for b in present if b not in skip]), tuple(skip))
        jobs.append(("conn", dict(c, target=target), q))
    for i, h in enumerate(holds):
        k = f"{TOOL}H{i}"
        q = {}
        if h["how"] == "locate":
            for j, d in enumerate(h["shifts"]):
                names = [f"{b}_shift{i}_{j}" for b in h["parts"]]
                sc.copy(h["parts"], [SHIFT * v for v in unit(d)], names)
                q[f"shift{j}"] = (sc.query("inspect.interference", {"bodies": names, "against": h["locators"]}), ())
        else:
            pt, ap = h["finger"]
            probe(sc, k + "Finger", pt, ap, FINGER_R)
            q["finger"] = (sc.clearance(k + "Finger", h["present"] + [drv[h["screw"]]]), ())
        jobs.append(("hold", h, q))

    path = os.path.join(work, "chk_access.json")
    out = os.path.join(work, "chk_access.out.json")
    with open(path, "w") as f:
        json.dump({"commands": sc.cmds}, f)
    subprocess.run([sc_bin, "run", path, "--in", model, "--results", "--json-out", out, "--quiet"], check=False,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(out) as f:
        res = json.load(f)
    if isinstance(res, dict) and "error" in res:
        raise SystemExit(f"access: {res['error']}")

    rep = {"screws": [], "connectors": [], "holding": [], "failures": []}
    fail = rep["failures"].append
    for kind, item, q in jobs:
        if kind == "screw":
            row = {"screw": item["name"], "step": item["step"], "tool": "driver D4 x 60 + D25 handle"}
            for test, (k, allowed) in q.items():
                over, touch, near, _ = evaluate(res[k], allowed, item["bears"])   # nearest: not the part it bears on
                row[test] = {"overlaps": over, "touches": touch, "clearance": near}
                if over or touch:
                    fail(f"{item['name']} (step {item['step']}): the {test} hits {over or touch}")
            rep["screws"].append(row)
        elif kind == "conn":
            row = {"connector": item["name"], "step": item["step"]}
            for test, (k, allowed) in q.items():
                over, touch, near, reach = evaluate(res[k], allowed, item["target"] if test != "travel" else None)
                row[test] = {"overlaps": over, "touches": touch, "clearance": near, "reach": reach}
                if over or touch:
                    fail(f"{item['name']} (step {item['step']}): the {test} probe hits {over or touch}")
                if test != "travel" and (reach is None or reach > 0.5):
                    fail(f"{item['name']} (step {item['step']}): the {test} probe does not reach it ({reach})")
            if "info" in item:          # a spare length that ties no part held in place (reported, not judged)
                cable, spare = item["info"]
                row["info"] = {"cable": cable, "spare_mm": round(spare, 1)}
            if "tether" in item:
                cable, spare = item["tether"]
                row["tether"] = {"cable": cable, "spare_mm": None if spare is None else round(spare, 1)}
                if spare is None or spare < TETHER:
                    fail(f"{item['name']} (step {item['step']}): the {cable} ties two parts together and has "
                         f"{'no modelled' if spare is None else round(spare, 1)} mm spare, {TETHER:.0f} needed")
            rep["connectors"].append(row)
        else:
            row = {"part": item["part"], "step": item["step"], "how": item["how"], "note": item["note"]}
            if item["how"] == "locate":
                free = [j for j, (t, (k, _)) in enumerate(q.items()) if not res[k].get("interferences")]
                row["blocked"] = f"{len(q) - len(free)} of {len(q)}"
                if free:
                    fail(f"{item['part']} (step {item['step']}): moves 1 mm freely along {[h_ for h_ in free]}")
            else:
                over, touch, near, _ = evaluate(res[q["finger"][0]], (), item["target"])
                row["finger"] = {"overlaps": over, "touches": touch, "clearance": near}
                if over or touch:
                    fail(f"{item['part']} (step {item['step']}): no room for a finger to hold it: {over or touch}")
            rep["holding"].append(row)
    return rep


# ---------------------------------------------------------------- the Orb Mini, in the order of the README
DISPLAY = g.DISPLAY
DISPLAY_CABLE = ["CableA", "CableTurn", "CableB", "CableC"]
BOTH = ((1, "R"), (-1, "L"))


def flex_spare():
    """The camera flex's 62 mm less the shortest way from the head to 3 mm inside the socket: its two folds over the
    card slot laid out straight."""
    return 62.0 - (g.L_LINK + (g.T_S + 3.0 - g.T_K))


def plan():
    screws, conns, holds = [], [], []
    bodies = set(g.PRINTED + g.BOUGHT + g.CABLES)

    def have(names):
        return [b for b in names if b in bodies]

    # 3. the speaker into its box: two M2 x 6 through its front flange holes (its lead already runs through the lid's
    #    hole; the lid lies beside the ball)
    present = ["Dome", "Speaker"]
    for (sx, sy), n in zip(g.SPK_HOLES, ("R", "L")):
        screws.append(dict(name=f"SpkScrew{n}", step="3", head="pan", top=[sx, sy, g.FL_B + 1.7 + HEAD_H],
                           axis=[0, 0, 1], length=6.0, bears="Speaker", present=list(present)))
        present.append(f"SpkScrew{n}")
    holds.append(dict(part="speaker", step="3", how="locate", parts=["Speaker"], locators=["Dome"],
                      shifts=[[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0]],
                      note="lowered between its four stops and the box's back"))
    in_dome = list(present)

    # 4. the bezel on the bench: the display into its seat, the flat cable into it (its other end is still free),
    #    the ring over it with three M2 x 6
    present = ["Bezel"] + DISPLAY
    t_x, t_z = 18.7, -g.DZ
    conns.append(dict(name="flat cable into the display", step="4", target="FpcSocket",
                      probes={"finger": (p_dev(t_x, g.GF + 7.1, t_z), d_dev(-1, 0)),
                              "latch": (p_dev(21.0, g.GF + 7.1, t_z), d_dev(-1, 0))},
                      present=list(present)))
    present += DISPLAY_CABLE + ["Ring"]
    for i, (ex, ez) in enumerate(g.EARS):
        screws.append(dict(name=f"RingScrew{i + 1}", step="4", head="pan", top=p_dev(ex, g.S + g.RING_T + HEAD_H, ez),
                           axis=d_dev(1, 0), length=6.0, bears="Ring", present=list(present)))
        present.append(f"RingScrew{i + 1}")
    holds.append(dict(part="ring", step="4", how="locate", parts=["Ring"], locators=["PCB", "Standoff1", "Standoff2",
                                                                                    "Standoff3", "Bezel"],
                      shifts=[[1, 0, 0], [-1, 0, 0], d_dev(0, 1), d_dev(0, -1)],
                      note="its rim round the display's PCB, its pockets round the three standoffs"))
    bezel = present + ["Camera"]

    # 5. the board in the hand: the flat cable, the camera's flex and the speaker's lead into it, then onto the lid
    #    with two M2 x 6. Nothing else is near the board while it is plugged.
    flat = ["CableD", "CableE", "CablePack"]
    flex = ["Flex", "FlexMid", "FlexLow"]
    free = ["Board", "MicFoamR", "MicFoamL"]
    t_lcd = g.TAU_U - (11.9 + 25.1) / 2
    conns.append(dict(name="flat cable into the board's display socket", step="5", target="Board",
                      probes={"finger": (p_brd(16.035, t_lcd, g.W_E - 2.0), d_brd(0, 1)),
                              "latch": (p_brd(18.4, t_lcd, g.W_E - 2.0), d_brd(0, 1))},
                      tether=("flat cable, to the bezel", g.PACK_N * g.PACK_L + 200.0 - g.CABLE_LEN), present=free))
    t_cam = g.TAU_U - (8.23 + 13.48) / 2
    conns.append(dict(name="camera flex into the board's socket", step="5", target="Board",
                      probes={"finger": (p_brd(0.0, t_cam, g.D_B + 2.0), d_brd(0, -1)),
                              "latch": (p_brd(0.0, g.T_S + 0.6, g.D_B + 2.0), d_brd(0, -1))},
                      info=("camera flex, the camera loose", flex_spare()), present=free + flat))
    plug_lo, plug_hi = [-17.9, g.TAU_U - 28.8, g.W_E - 9.18], [-14.2, g.TAU_U - 22.2, g.W_E - 4.0]
    conns.append(dict(name="speaker lead into the board", step="5", target="SpkPlug",
                      probes={"finger": (p_brd(plug_lo[0], g.TAU_U - 25.5, g.W_E - 6.59), [1, 0, 0])},
                      travel=([plug_lo[0], plug_lo[1], plug_lo[2] - 4.0], [plug_hi[0], plug_hi[1], g.W_E - 4.7],
                              ["Board", "SpkPlug"]),
                      tether=("speaker lead, to the lid and the speaker", g.LEAD_LEN - g.LEAD_MIN),
                      present=free + flat + flex + ["SpkPlug"]))
    present = ["Lid", "SpkLead"] + free + flat + flex + ["SpkPlug"]
    for i, (hx, ht) in enumerate(g.HOLES):
        screws.append(dict(name=f"BoardScrew{i + 1}", step="5", head="pan", top=p_brd(hx, ht, g.D_B + HEAD_H),
                           axis=d_brd(0, 1), length=6.0, bears="Board", present=list(present)))
        present.append(f"BoardScrew{i + 1}")
    holds.append(dict(part="board on the lid", step="5", how="finger", screw="BoardScrew1", target="Board",
                      finger=(p_brd(0.0, g.TAU_U - 26.7, g.D_B + 1.85), d_brd(0, -1)),
                      present=[b for b in present[:-2] if b not in flex],
                      note="a finger on the card slot presses it onto the lid's wedges"))
    on_lid = present

    # 6. the lid with the board into the dome, two M2 x 8 into the columns
    present = in_dome + on_lid
    for s, n in BOTH:
        screws.append(dict(name=f"LidScrew{n}", step="6", head="pan", top=[s * g.COL_X, g.COL_Y, g.LID_T + HEAD_H],
                           axis=[0, 0, 1], length=8.0, bears="Lid", present=have(present)))
        present.append(f"LidScrew{n}")
    z_p = (g.Z_NOTCH - 2.5 + g.LID_T) / 2
    holds.append(dict(part="lid", step="6", how="finger", screw="LidScrewR", target="Lid",
                      finger=([0.0, (-g.N_P1 + z_p * g.S_) / g.C_, z_p], d_dev(1, 0)), present=have(present[:-2]),
                      note="a finger through the open front presses its panel against the box's front wall"))
    in_dome = have(present)

    # 7. the camera into its pocket, the bezel hooked on and swung shut, two countersunk M2 x 6 from under the foot
    present = in_dome + bezel
    for s, n in BOTH:
        screws.append(dict(name=f"TabScrew{n}", step="7", head="csk", top=[s * g.TAB_X, g.TAB_Y, -g.ZF],
                           axis=[0, 0, -1], length=6.0, bears="Dome", present=have(present)))
        present.append(f"TabScrew{n}")
    holds.append(dict(part="bezel", step="7", how="finger", screw="TabScrewR", target="Glass",
                      finger=(p_dev(0.0, g.GF, -g.DZ), d_dev(1, 0)), present=have(present[:-2]),
                      note="a finger on the glass holds it shut"))

    # 8. USB-C from outside: a finger and a thumb on the plug's sides, outside the ball, the ball on the desk
    t_out = math.sqrt(g.R ** 2 - g.W_USB ** 2)
    t_mid = (t_out + g.TAU_F + 30.3) / 2
    for s, n in ((1, "right"), (-1, "left")):
        conns.append(dict(name=f"USB-C plug, {n} side", step="8", target="UsbPlug",
                          probes={"finger": (p_brd(s * 6.175, t_mid, g.W_USB), [-s, 0, 0])},
                          present=have(present) + ["UsbPlug", TOOL + "Desk"]))
    return screws, conns, holds


def check(work, sc_bin, model):
    return run(work, sc_bin, model, plan())


def summary(rep):
    lines = ["tool access (each screw at its step, the parts then in place):"]
    for r in rep["screws"]:
        d, w = r["driver"]["clearance"], r["sweep"]["clearance"]
        ok = not any(r[t]["overlaps"] or r[t]["touches"] for t in ("driver", "spare", "sweep"))
        lines.append(f"  step {r['step']} {r['screw']}: {'ok' if ok else 'FAILS'}; driver {d[0]} mm from {d[1]}, "
                     f"screw on its way in {w[0]} mm from {w[1]}")
    for r in rep["connectors"]:
        bits = []
        for t in ("finger", "latch", "travel"):
            if t in r:
                bits.append(f"{t} {r[t]['clearance'][0]} mm from {r[t]['clearance'][1]}"
                            + (f", reaches to {r[t]['reach']}" if r[t].get("reach") is not None else ""))
        if "tether" in r:
            bits.append(f"{r['tether']['cable']} spare {r['tether']['spare_mm']} mm")
        if "info" in r:
            bits.append(f"{r['info']['cable']}: {r['info']['spare_mm']} mm over its shortest way")
        lines.append(f"  step {r['step']} {r['connector']}: " + "; ".join(bits))
    for r in rep["holding"]:
        lines.append(f"  step {r['step']} {r['part']}: {r['how']} "
                     + (r.get("blocked", "") + " ways blocked" if r["how"] == "locate"
                        else f"finger {r['finger']['clearance'][0]} mm from {r['finger']['clearance'][1]}"))
    lines.append("  failures: " + ("none" if not rep["failures"] else ""))
    lines += [f"    {f}" for f in rep["failures"]]
    return "\n".join(lines)


if __name__ == "__main__":
    work = sys.argv[1] if len(sys.argv) > 1 else "work"
    sc_bin = sys.argv[2] if len(sys.argv) > 2 else "/Applications/SolidCraft.app/Contents/MacOS/solidcraft-cli"
    rep = check(work, sc_bin, os.path.join(work, "mini.sc"))
    with open(os.path.join(work, "access.json"), "w") as f:
        json.dump(rep, f, indent=1)
    print(summary(rep))
