# Render preview images of the Orb Music case with Blender (headless):
#   /Applications/Blender.app/Contents/MacOS/Blender -b -P case/orb-music/tools/render.py -- <assembly.stl> <out_dir> \
#       [<half.stl> <driver_half.stl> <radiator.stl>]
# The STLs are in the standing pose as SolidCraft exports them (mm, up +Z, the ball's centre at the origin, the desk at
# z = FLOOR, the face looking toward -Y and leaning back by TILT). The board stand-ins are placed in device coordinates
# (screen faces -Y, the ball's centre CTR behind the device origin) and tilted the same way.
import math
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import crescent_face  # noqa: E402  (case/crescent_face.py)

argv = sys.argv[sys.argv.index("--") + 1:]
stl, out_dir = argv[0], argv[1]
TILT = math.radians(24)
# Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C: glass D115 x 6 mm whose front sits at GLASS_Y, centred GLASS_Z below the
# ball's centre, 87.6 mm picture, PCB 85.5 x 65 mm in the 9.5 mm behind it.
GLASS_Y, GLASS_Z, GLASS_R, GLASS_T, ACTIVE_R = -20.8, -6.0, 57.5, 6.0, 43.8
LENS = (0.0, -20.5, 58.0)   # front of the camera lens, device coordinates
CTR = 18.7431               # the ball's centre lies this far behind the device origin (R 77.5, face circle of the Orb)
FLOOR = -60.2
SCALE = 77.5 / 52           # camera distances were set for the 104 mm ball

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


pla = material("PLA", (0.008, 0.008, 0.009), 0.38)
glass_mat = material("Glass", (0.0, 0.0, 0.0), 0.05)
case = import_stl(stl, pla)

# Stand-ins in device coordinates, parented to a pivot that tilts them into the standing pose.
pivot = bpy.data.objects.new("Pivot", None)
scene.collection.objects.link(pivot)
glass = disc(GLASS_R, GLASS_T, GLASS_Y - CTR + GLASS_T / 2, GLASS_Z, glass_mat)
picture = disc(ACTIVE_R, 0.2, GLASS_Y - CTR - 0.05, GLASS_Z, material("Picture", crescent_face.GROUND, 0.15))
eyes = crescent_face.add_idle_face(2 * ACTIVE_R, (0, GLASS_Y - CTR - 0.25, GLASS_Z))  # the idle face, amber on warm black
lens = disc(4.2, 1.0, LENS[1] - CTR + 0.5, LENS[2], material("Lens", (0.01, 0.012, 0.02), 0.05))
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
shot("back", (260, 360, 120))
shot("base", (-330, 300, -20), target=(0, 0, -25))

# Cutaway (optional: Bezel, Dome, speaker box and lid cut at x = 0, the x >= 0 half, the driver cut the same way and
# the +x passive radiator): the case cut in half with stand-ins for the glass and the PCB in place.
if len(argv) > 3:
    case.hide_render = True
    for o in [picture, lens] + eyes:
        o.hide_render = True
    import_stl(argv[2], pla)
    import_stl(argv[3], material("Driver", (0.35, 0.35, 0.37), 0.4))
    if len(argv) > 4:
        import_stl(argv[4], material("Radiator", (0.55, 0.42, 0.18), 0.35))
    bpy.ops.mesh.primitive_cube_add(size=1, location=(0, GLASS_Y - CTR + GLASS_T + 4.75, GLASS_Z))
    pcb = bpy.context.object
    pcb.scale = (85.5, 9.5, 65)
    pcb.data.materials.append(material("Board", (0.12, 0.35, 0.75), 0.5))
    for part in (glass, pcb):
        part.parent = None
        bpy.context.view_layer.objects.active = part
        bpy.ops.object.select_all(action="DESELECT")
        part.select_set(True)
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        for v in part.data.vertices:  # keep the x >= 0 half so it matches the cut case
            v.co.x = max(v.co.x, 0.0)
        part.rotation_euler = (-TILT, 0, 0)
    shot("cutaway", (-430, -60, 30))
