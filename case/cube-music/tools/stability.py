# Tipping, sliding and hinge-friction estimates for the Cube Music at the hinge's 0, 15 and 30 degree positions.
# The head, its hinge and the method are the Cube's (../../cube/tools/stability.py, imported here); only the base
# changes. Volumes and centres of mass are SolidCraft's measurements of cube-music.solidcraft.json; masses of bought
# parts: ND65-4 181 g (Audiophonics' listing), ND65-PR 45 g (Amazon's listing) plus its 4.3 g disc and about 1 g nut.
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
# The dome prints with its corners, the radiators' seat blocks and everything above the box's roof as closed solid
# regions, which the slicer fills with infill, so its 512.5 cm3 are far from 85 % plastic: its 110 700 mm2 of surface
# at about 1.2 mm of walls and skins is 133 cm3, and the other 380 cm3 at 15 % gyroid add 57 cm3 (190 cm3, 235 g).
DOME_V, DOME_A = 512478.74, 110699.81      # mm3, mm2 (SolidCraft)
SKIN = DOME_A * 1.2
DOME_G = (SKIN + (DOME_V - SKIN) * 0.15) / 1000 * cube.RHO
cube.BASE = {
    "yoke":   (printed(4098.18), (32.230, 65.447)),
    "dome":   (DOME_G, (104.915, 83.299)),           # the solid's centre of mass, higher than the printed part's
    "bottom": (printed(57290.19), (101.930, 3.874)),
    "baffle": (printed(32655.10), (107.394, 17.2)),
    "driver ND65-4": (181.0, (YD, 45.0)),             # face down on the baffle; most of it is the magnet above the frame
    "2 x ND65-PR with weights": (2 * (45.0 + 5.3), (YR, 54.0)),
    "socket board": (2.0, (162.741, 5.946)),
    "hinge hardware": (7.5, cube.AXIS),
    "screws, nuts and gaskets": (25.0, (cube.YC, 30.0)),
}
# Optional ballast, not needed (see the README): 100 g of steel washers screwed to the floor behind the sound chamber.
cube.BALLAST = (100.0, (cube.YC + 45.0, 4.0))

if __name__ == "__main__":
    print(f"dome {DOME_G:.0f} g as printed")
    cube.report()
