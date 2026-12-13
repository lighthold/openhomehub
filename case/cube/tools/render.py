# Render preview images of the Cube (or the Cube Music, same head and hinge) with Blender (headless):
#   /Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube/tools/render.py -- <mesh_dir> <out_dir> [<y> [<desk>]]
# <mesh_dir> holds STLs exported from SolidCraft with the parameter `hinge` at -15, 0 and +15 deg (screen at 0, 15 and
# 30 degrees), tagged 0, 15 and 30:
#   case_<t>.stl        the cover, boss, yoke and base parts
#   shell_<t>.stl       the black shell framing the display
#   hw_<t>.stl          the hinge hardware (bolt, washers, disc springs, nut)
#   wires_<t>.stl       the four-wire bundle through the hinge
#   half_case_<t>.stl, half_shell_<t>.stl, half_hw_<t>.stl, half_driver_<t>.stl   the same cut at x = 0, the x >= 0 half
#   radio_<t>.stl, radio_pad_<t>.stl, radio_lead_<t>.stl   H2 board envelope, foam tape and lead
#   extra_<t>.stl       optional: bought parts seen from outside (the Cube Music's passive radiators)
# <y> moves the whole-device shots' aim point back (default 45; the Cube Music's bigger base: 80).
# <desk> is the desk's height (default 0; the Cube stands on its 5 mm plinth: -5).
# The STLs are in the standing pose as SolidCraft exports them (mm, up +Z, the desk at z = <desk>, the screen looking
# toward -Y). Stand-ins for the glass, the picture and the camera lens are placed in head coordinates (glass front y = 0,
# glass centre x = z = 0), tilted back 15 degrees and lifted by LIFT, then turned about the hinge axis like the head.
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import crescent_face

argv = sys.argv[sys.argv.index("--") + 1:]
mesh_dir, out_dir = argv[0], argv[1]
CY = float(argv[2]) if len(argv) > 2 else 45.0
DESK = float(argv[3]) if len(argv) > 3 else 0.0
TILT = math.radians(15)
LIFT = 73.5695
AXIS = Vector((0, 27.4323, 66.219))   # the hinge axis (along x), world, at y and z
HINGE = {"0": -15, "15": 0, "30": 15}  # tag -> the model's `hinge` parameter
# Waveshare ESP32-P4-WIFI6-Touch-LCD-4B: a closed 86.5 x 86.5 x 14.5 mm module, its 72.53 mm picture centred on the glass.
GLASS_W, GLASS_H, GLASS_T = 86.5, 86.5, 1.6
PIC_W, PIC_H = 72.53, 72.53
LENS = (0.0, 0.0, 48.65)  # front of the camera lens, head coordinates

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


def material(name, color, rough=0.35, emit=None, metal=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if emit:
        b.inputs["Emission Color"].default_value = (*emit, 1)
        b.inputs["Emission Strength"].default_value = 4.0
    return m


def head_matrix(tag):
    """Head coordinates -> world for the screen angle `tag`: tilt 15 deg, lift, then turn about the hinge axis."""
    a = math.radians(HINGE[tag])
    turn = Matrix.Translation(AXIS) @ Matrix.Rotation(-a, 4, "X") @ Matrix.Translation(-AXIS)
    return turn @ Matrix.Translation((0, 0, LIFT)) @ Matrix.Rotation(-TILT, 4, "X")


def box(center, size, mat):
    bpy.ops.mesh.primitive_cube_add(size=1, location=center)
    o = bpy.context.object
    o.scale = size
    o.data.materials.append(mat)
    return o


def cylinder(center, radius, depth, mat):
    bpy.ops.mesh.primitive_cylinder_add(vertices=96, radius=radius, depth=depth, location=center,
                                        rotation=(math.radians(90), 0, 0))
    o = bpy.context.object
    o.data.materials.append(mat)
    return o


def import_stl(name, mat):
    bpy.ops.wm.stl_import(filepath=os.path.join(mesh_dir, name))
    o = bpy.context.selected_objects[0]
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.remove_doubles(threshold=0.001)
    bpy.ops.object.mode_set(mode="OBJECT")
    o.data.materials.append(mat)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(30))
    return o


def place(objs, tag, half=False):
    """Move stand-ins built in head coordinates into the world; with half, keep only their x >= 0 half."""
    m = head_matrix(tag)
    bpy.context.view_layer.update()  # matrix_world is stale for an object scaled since the last update
    for o in objs:
        o.matrix_world = m @ o.matrix_world
        if half:  # bake the placement into the mesh, then clamp it to x >= 0
            bpy.ops.object.select_all(action="DESELECT")
            o.select_set(True)
            bpy.context.view_layer.objects.active = o
            bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
            for v in o.data.vertices:
                v.co.x = max(v.co.x, 0.0)
    return objs


body_mat, bezel_mat = crescent_face.case_materials(material)
steel = material("Steel", (0.03, 0.03, 0.035), 0.3, metal=1.0)  # black-oxide hardware
steel_cut = material("SteelCut", (0.55, 0.56, 0.58), 0.3, metal=1.0)  # light, so the cutaways show it
wire_mat = material("Wire", (0.75, 0.08, 0.05), 0.5)
glass_mat = material("Glass", (0.0, 0.0, 0.0), 0.05)
picture_mat = material("Picture", crescent_face.GROUND, 0.15)
lens_mat = material("Lens", (0.01, 0.012, 0.02), 0.05)
crescent_face.display_finish(glass_mat, picture_mat, lens_mat)
driver_mat = material("Driver", (0.2, 0.2, 0.22), 0.4)
board_mat = material("Board", (0.12, 0.35, 0.75), 0.5)
camhead_mat = material("Head", (0.05, 0.05, 0.06), 0.4)
frame_mat = material("Frame", (0.025, 0.025, 0.028), 0.45)  # bought parts seen from outside: black frames


def front_standins(tag):
    objs = [box((0, GLASS_T / 2, 0), (GLASS_W, GLASS_T, GLASS_H), glass_mat),
            box((0, -0.05, 0), (PIC_W, 0.1, PIC_H), picture_mat),
            cylinder((LENS[0], LENS[1] + 0.5, LENS[2]), 3.4, 1.0, lens_mat)]
    objs += crescent_face.add_idle_face(PIC_W, (0, -0.15, 0))
    return place(objs, tag)


def cut_standins(tag):
    objs = [box((0, GLASS_T / 2, 0), (GLASS_W, GLASS_T, GLASS_H), glass_mat),
            box((0, GLASS_T + 6.45, 0), (86.5, 12.9, 86.5), board_mat),
            box((0, 4.3, LENS[2]), (10.0, 8.6, 10.0), camhead_mat)]
    return place(objs, tag, half=True)


groups = {}


def group(key, build):
    if key not in groups:
        groups[key] = build()
    return groups[key]


def show(*keys):
    for k, objs in groups.items():
        for o in objs:
            o.hide_render = k not in keys


def whole(tag):
    extra = [f"extra_{tag}.stl"] if os.path.exists(os.path.join(mesh_dir, f"extra_{tag}.stl")) else []
    group(f"case{tag}", lambda: [import_stl(f"case_{tag}.stl", body_mat), import_stl(f"shell_{tag}.stl", bezel_mat),
                               import_stl(f"hw_{tag}.stl", steel)] +
          [import_stl(e, frame_mat) for e in extra])
    group(f"front{tag}", lambda: front_standins(tag))
    return f"case{tag}", f"front{tag}"


def radio(tag):
    return group(f"radio{tag}", lambda: [import_stl(f"radio_{tag}.stl", board_mat),
                                         import_stl(f"radio_lead_{tag}.stl", wire_mat),
                                         import_stl(f"radio_pad_{tag}.stl", steel_cut)])


def cut(tag):
    radio(tag)
    group(f"half{tag}", lambda: [import_stl(f"half_case_{tag}.stl", body_mat), import_stl(f"half_shell_{tag}.stl", bezel_mat),
                                 import_stl(f"half_hw_{tag}.stl", steel_cut),
                                 import_stl(f"half_driver_{tag}.stl", driver_mat), import_stl(f"wires_{tag}.stl", wire_mat)])
    group(f"cutin{tag}", lambda: cut_standins(tag))
    return f"half{tag}", f"cutin{tag}", f"radio{tag}"


bpy.ops.mesh.primitive_plane_add(size=2000, location=(0, 0, DESK))
bpy.context.object.data.materials.append(material("Desk", (0.75, 0.72, 0.68), 0.6))

for name, energy, size, loc in (("Key", 9e6, 400, (-250, -300, 400)), ("Fill", 4e6, 600, (350, -150, 200)),
                                ("Rim", 5e6, 300, (0, 400, 300)), ("Side", 3e6, 400, (-450, 60, 150))):
    light = bpy.data.lights.new(name, "AREA")
    light.energy = energy
    light.size = size
    o = bpy.data.objects.new(name, light)
    o.location = loc
    scene.collection.objects.link(o)
    o.rotation_euler = (Vector((0, 45, 62)) - o.location).to_track_quat("-Z", "Y").to_euler()

cam_data = bpy.data.cameras.new("Cam")
cam_data.lens = 85
cam = bpy.data.objects.new("Cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam


def shot(name, keys, loc, target=(0, 45, 62), lens=None):
    show(*keys)
    cam_data.lens = lens or (125 if CY == 45 else 102)
    cam.location = loc
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    scene.render.filepath = f"{out_dir}/{name}.png"
    bpy.ops.render.render(write_still=True)


group("head", lambda: [import_stl("shell_15.stl", bezel_mat)] +
      place([box((0, 7.25, 0), (86.5, 14.5, 86.5), frame_mat),
             box((0, 4.3, LENS[2]), (10.0, 8.6, 10.0), camhead_mat),
             box((-12, 17, 15.5), (32, 4, 24), board_mat)], "15"))
radio("15")
shot("thread", ("head", "radio15"), (38, 182, 38), target=(12, 23, 106), lens=110)
shot("front", whole("15"), (0, -760, 240), target=(0, CY, 62))
shot("three_quarter", whole("15"), (-520, -560, 330), target=(0, CY, 62))
shot("back", whole("15"), (560, 680, 300), target=(0, CY, 62))
shot("base", whole("15"), (-520, 460, 70), target=(0, CY + 17, 50), lens=100 if CY == 45 else 80)
for tag in ("0", "15", "30"):
    shot(f"side_{tag}", whole(tag), (-820, CY, 75), target=(0, CY, 66))
shot("cutaway", cut("15"), (-760, CY, 75), target=(0, CY, 62))
for tag in ("0", "15", "30"):
    shot(f"hinge_{tag}", cut(tag), (-330, 30, 64), target=(0, 30, 64), lens=85)
