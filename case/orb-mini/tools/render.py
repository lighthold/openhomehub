# Render preview images of the Orb Mini case with Blender (headless), adapted from case/orb/tools/render.py:
#   /Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb-mini/tools/render.py -- <assembly.stl> <out_dir> [<half.stl> <parts_half.stl> [<cables_half.stl>]]
# The STLs are in the standing pose as export.py writes them from SolidCraft (mm, up +Z, the desk at z = FLOOR, the
# face looking toward -Y and leaning back by TILT). The glass, the picture and the lens are placed in device
# coordinates (screen faces -Y) and tilted the same way, with gen_mini.py's numbers; the cutaway shows SolidCraft's
# stand-ins for the bought parts (blue) and the two cables (orange).
import math
import os
import sys

import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import crescent_face  # noqa: E402  (case/crescent_face.py)

argv = sys.argv[sys.argv.index("--") + 1:]
sys.argv = sys.argv[:1]     # gen_mini reads its own arguments
import gen_mini as g  # noqa: E402  (the case's numbers)

stl, out_dir = argv[0], argv[1]
TILT = math.radians(g.TILT)
# Waveshare 1.85inch Touch LCD Module: glass D55 x 0.7 mm whose front sits at GLASS_Y, centred GLASS_Z below the
# ball's centre, 45.68 mm picture (360 x 360 round).
GLASS_Y, GLASS_Z, GLASS_R, GLASS_T, ACTIVE_R = g.GF, -g.DZ, g.GLASS_R, 0.7, 22.84
LENS = (0.0, g.GF, g.ZC)    # front of the camera lens, device coordinates
FLOOR = -g.ZF               # the desk, under the ball's own foot
SCALE = g.R / 52            # camera distances were set for the 104 mm ball

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 96
scene.cycles.use_denoising = True
scene.render.resolution_x = 1200
scene.render.resolution_y = 900
scene.unit_settings.scale_length = 0.001
# No render metadata (date, time, file, scene names) in the PNGs.
for _k in ("date", "time", "render_time", "frame", "frame_range", "memory", "hostname", "camera", "lens", "scene",
           "marker", "filename", "sequencer_strip", "note"):
    if hasattr(scene.render, "use_stamp_" + _k):
        setattr(scene.render, "use_stamp_" + _k, False)

world = bpy.data.worlds.new("World")
scene.world = world
world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.93, 0.93, 0.92, 1)
world.node_tree.nodes["Background"].inputs[1].default_value = 0.6


def material(name, color, rough=0.35, emit=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = rough
    if emit:
        b.inputs["Emission Color"].default_value = (*emit, 1)
        b.inputs["Emission Strength"].default_value = 4.0
    return m


def import_stl(path, mat):
    bpy.ops.wm.stl_import(filepath=path)
    o = bpy.context.selected_objects[0]
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.remove_doubles(threshold=0.001)
    bpy.ops.object.mode_set(mode="OBJECT")
    o.data.materials.append(mat)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(30))
    return o


def disc(radius, depth, y, z, mat):
    bpy.ops.mesh.primitive_cylinder_add(vertices=192, radius=radius, depth=depth, location=(0, y, z),
                                        rotation=(math.radians(90), 0, 0))
    o = bpy.context.object
    o.data.materials.append(mat)
    return o


body_mat, bezel_mat = crescent_face.case_materials(material)
glass_mat = material("Glass", (0.0, 0.0, 0.0), 0.05)
case = import_stl(stl, body_mat)
bezel = import_stl(os.path.join(os.path.dirname(stl), "bezel.stl"), bezel_mat)

# Stand-ins in device coordinates, parented to a pivot that tilts them into the standing pose.
pivot = bpy.data.objects.new("Pivot", None)
scene.collection.objects.link(pivot)
glass = disc(GLASS_R, GLASS_T, GLASS_Y + GLASS_T / 2, GLASS_Z, glass_mat)
picture = disc(ACTIVE_R, 0.2, GLASS_Y - 0.05, GLASS_Z, material("Picture", crescent_face.GROUND, 0.15))
eyes = crescent_face.add_idle_face(2 * ACTIVE_R, (0, GLASS_Y - 0.25, GLASS_Z), mini=True)
lens = disc(1.5, 0.6, LENS[1] + 0.3, LENS[2], material("Lens", (0.01, 0.012, 0.02), 0.05))
crescent_face.display_finish(glass_mat, picture.data.materials[0], lens.data.materials[0])
for o in [glass, picture, lens] + eyes:
    o.parent = pivot
pivot.rotation_euler = (-TILT, 0, 0)

bpy.ops.mesh.primitive_plane_add(size=2000, location=(0, 0, FLOOR))
bpy.context.object.data.materials.append(material("Desk", (0.75, 0.72, 0.68), 0.6))

for name, energy, size, loc in (("Key", 9e6, 400, (-250, -300, 350)), ("Fill", 4e6, 600, (350, -150, 150)),
                                ("Rim", 5e6, 300, (0, 350, 250))):
    light = bpy.data.lights.new(name, "AREA")
    light.energy = energy
    light.size = size
    o = bpy.data.objects.new(name, light)
    o.location = loc
    scene.collection.objects.link(o)
    o.rotation_euler = (Vector((0, 0, 0)) - o.location).to_track_quat("-Z", "Y").to_euler()

cam_data = bpy.data.cameras.new("Cam")
cam_data.lens = 85
cam = bpy.data.objects.new("Cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam


def shot(name, loc, target=(0, 0, -3)):
    loc = tuple(c * SCALE for c in loc)
    target = tuple(c * SCALE for c in target)
    cam.location = loc
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    scene.render.filepath = f"{out_dir}/{name}.png"
    bpy.ops.render.render(write_still=True)


shot("front", (0, -430, 40))
shot("three_quarter", (-300, -320, 120))
shot("side", (-460, 0, 20))
shot("back", (200, 400, 110))
shot("base", (-330, 300, -20), target=(0, 0, 2))      # low from behind: the sound slots and the USB-C opening

# Cutaway (optional: the printed parts cut at x = 0, the x >= 0 half, and the bought parts' stand-ins cut the same way):
# the case cut in half with the display, the camera, the board, the speaker and the two cables in place.
if len(argv) > 3:
    case.hide_render = bezel.hide_render = True
    for o in [picture, lens] + eyes:
        o.hide_render = True
    import_stl(argv[2], body_mat)
    import_stl(os.path.join(os.path.dirname(argv[2]), "bezel_half.stl"), bezel_mat)
    import_stl(argv[3], material("Parts", (0.12, 0.35, 0.75), 0.5))
    if len(argv) > 4:
        import_stl(argv[4], material("Cables", (0.85, 0.45, 0.08), 0.5))
    for part in (glass,):
        part.parent = None
        bpy.context.view_layer.objects.active = part
        bpy.ops.object.select_all(action="DESELECT")
        part.select_set(True)
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        for v in part.data.vertices:  # keep the x >= 0 half so it matches the cut case
            v.co.x = max(v.co.x, 0.0)
        part.rotation_euler = (-TILT, 0, 0)
    shot("cutaway", (-430, -60, 30))
