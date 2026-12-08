# Tipping, sliding and hinge-friction estimates for the Cube Music at the hinge's 0, 15 and 30 degree positions.
# The head, its hinge and the method are the Cube's (../../cube/tools/stability.py, imported here); only the base
# changes. Volumes and centres of mass are SolidCraft's measurements of cube-music.solidcraft.json; masses of bought
# parts: ND65-4 181 g (Audiophonics' listing), DMA58-PR 68 g each (Dayton's page, 0.15 lb; it does not say whether that
# is the part or the parcel, and the heavier figure is used), the amplifier kit (trigger, amplifier, buck and their
# wires) about 20 g.
# Run: python3 stability.py   (prints a table; no arguments)
import importlib.util
import os

spec = importlib.util.spec_from_file_location(
    "cube_stability", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "cube", "tools", "stability.py"))
cube = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cube)
printed = cube.printed

cube.YC, cube.R_FOOT = 103.2619, 70.2      # base axis (y) and the foot ring's outer radius (front and back)
YD, YR = cube.YC - 26.0, cube.YC + 5.0     # the driver's axis and the radiators' axis (y)
# The dome prints with its corners, the radiators' seat blocks, its back round the bay and everything above the box's
# roof as closed solid regions, which the slicer fills with infill, so its volume is far from 85 % plastic: its surface
# at about 1.2 mm of walls and skins, and the rest at 15 % gyroid.
DOME_V, DOME_A = 541043.7, 117240.8        # mm3, mm2 (SolidCraft)
SKIN = DOME_A * 1.2
DOME_G = (SKIN + (DOME_V - SKIN) * 0.15) / 1000 * cube.RHO
cube.BASE = {
    "yoke":   (printed(4092.16), (32.230, 65.448)),
    "dome":   (DOME_G, (106.347, 82.077)),           # the solid's centre of mass, higher than the printed part's
    "bottom": (printed(57498.7), (101.977, 3.876)),
    "baffle": (printed(32127.1), (106.536, 17.2)),
    "driver ND65-4": (181.0, (YD, 45.0)),             # face down on the baffle; most of it is the magnet above the frame
    "2 x DMA58-PR": (2 * 68.0, (YR, 54.0)),
    "amplifier kit": (20.0, (cube.YC + 56.0, 25.0)),  # trigger in the bottom part, amplifier and buck in the bay
    "hinge hardware": (7.5, cube.AXIS),
    "screws, nuts and gaskets": (25.0, (cube.YC, 30.0)),
}
# Optional ballast, not needed (see the README): 100 g of steel washers screwed to the floor behind the sound chamber.
cube.BALLAST = (100.0, (cube.YC + 45.0, 4.0))

if __name__ == "__main__":
    print(f"dome {DOME_G:.0f} g as printed")
    cube.report()
    # the same with the dome printed lighter, and with the radiators at 30 g each (if Dayton's 68 g is the parcel)
    base = cube.BASE
    for label, dome_g, pr_g in (("dome 150 g", 150.0, 68.0), ("radiators 30 g each", DOME_G, 30.0)):
        cube.BASE = dict(base, dome=(dome_g, base["dome"][1]), **{"2 x DMA58-PR": (2 * pr_g, (YR, 54.0))})
        low = []
        for h in (-15, 0, 15):
            m, _, out = cube.tip_forces(h, False)
            low += [out["down"], out["lower"][1], out["upper"][1]]
        print(f"{label}: {m:.0f} g, tips at {min(low):.2f} N or more")
    cube.BASE = base
