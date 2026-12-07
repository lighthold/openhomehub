# Render preview images of the Cube Mini with Blender (headless), in the Cube's light and materials:
#   /Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube-mini/tools/render.py -- <mesh_dir> <out_dir>
# <mesh_dir> holds STLs exported from SolidCraft in place (mm, up +Z, the pod's foot at z = 0 and the desk under
# the plinth at z = DESK, the screen looking toward -Y),
# written by the export script `gen_cube_mini.py <dir>/ renders <mesh_dir>/` makes:
#   case.stl     the five printed parts          hw.stl          the eleven M2 screws
#   half_case.stl, half_hw.stl, half_parts.stl   the same and the bought parts (module, camera, XIAO, amp, driver),
#   half_flex.stl                                cut at x = 0, the x >= 0 half; the flex and the wires
# Stand-ins for the glass, the picture and the camera lens are placed in head coordinates (glass front y = 0, glass
# centre x = z = 0), tilted back 15 degrees and lifted by LIFT, as gen_cube_mini.py places the head.
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import crescent_face  # noqa: E402  (case/crescent_face.py)

argv = sys.argv[sys.argv.index("--") + 1:]
mesh_dir, out_dir = argv[0], argv[1]
TILT = math.radians(15)
LIFT = 44.976             # gen_cube_mini.py's Z0
DESK = -6.0               # the plinth's underside (gen_cube_mini.py: -T_PL)
CY, CZ = 31.0, 38.0       # aim point: the middle of the device
# Waveshare 1.54" Touch LCD Module: 40.2 mm glass, 27.72 mm picture whose lower edge is 6.0 mm above the glass's
GLASS, GLASS_T = 40.2, 1.0
PIC, PIC_Z = 27.72, -20.1 + 6.0 + 27.72 / 2
LENS = (0.0, 0.0, 26.35)  # front of the camera lens, head coordinates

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


HEAD = Matrix.Translation((0, 0, LIFT)) @ Matrix.Rotation(-TILT, 4, "X")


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


def place(objs):
    bpy.context.view_layer.update()  # matrix_world is stale for an object scaled since the last update
    for o in objs:
        o.matrix_world = HEAD @ o.matrix_world
    return objs


pla = material("PLA", (0.008, 0.008, 0.009), 0.38)  # black, as the Orb and the Cube
steel = material("Steel", (0.03, 0.03, 0.035), 0.3, metal=1.0)  # black-oxide screws
steel_cut = material("SteelCut", (0.55, 0.56, 0.58), 0.3, metal=1.0)  # light, so the cutaway shows them
parts_mat = material("Parts", (0.12, 0.35, 0.75), 0.5)
flex_mat = material("Flex", (0.85, 0.45, 0.05), 0.5)
glass_mat = material("Glass", (0.0, 0.0, 0.0), 0.05)
picture_mat = material("Picture", crescent_face.GROUND, 0.15)
lens_mat = material("Lens", (0.01, 0.012, 0.02), 0.05)

groups = {}


def group(key, build):
    if key not in groups:
        groups[key] = build()
    return groups[key]


def show(*keys):
    for k, objs in groups.items():
        for o in objs:
            o.hide_render = k not in keys


def front_standins():
    objs = [box((0, GLASS_T / 2, 0), (GLASS, GLASS_T, GLASS), glass_mat),
            box((0, -0.05, PIC_Z), (PIC, 0.1, PIC), picture_mat),
            cylinder((LENS[0], LENS[1] + 0.5, LENS[2]), 1.7, 1.0, lens_mat)]
    objs += crescent_face.add_idle_face(PIC, (0, -0.15, PIC_Z))  # the idle face, amber on warm black
    return place(objs)


def whole():
    group("case", lambda: [import_stl("case.stl", pla), import_stl("hw.stl", steel)])
    group("front", front_standins)
    return "case", "front"


def cut():
    group("half", lambda: [import_stl("half_case.stl", pla), import_stl("half_hw.stl", steel_cut),
                           import_stl("half_parts.stl", parts_mat), import_stl("half_flex.stl", flex_mat)])
    return ("half",)


bpy.ops.mesh.primitive_plane_add(size=2000, location=(0, 0, DESK))
bpy.context.object.data.materials.append(material("Desk", (0.75, 0.72, 0.68), 0.6))

for name, energy, size, loc in (("Key", 2.6e6, 220, (-140, -170, 220)), ("Fill", 1.1e6, 330, (190, -80, 110)),
                                ("Rim", 1.4e6, 170, (0, 220, 170)), ("Side", 0.8e6, 220, (-250, 30, 80))):
    light = bpy.data.lights.new(name, "AREA")
    light.energy = energy
    light.size = size
    o = bpy.data.objects.new(name, light)
    o.location = loc
    scene.collection.objects.link(o)
    o.rotation_euler = (Vector((0, CY, CZ)) - o.location).to_track_quat("-Z", "Y").to_euler()

cam_data = bpy.data.cameras.new("Cam")
cam_data.lens = 85
cam = bpy.data.objects.new("Cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam


def shot(name, keys, loc, target=(0, CY, CZ), lens=85):
    show(*keys)
    cam_data.lens = lens
    cam.location = loc
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    scene.render.filepath = f"{out_dir}/{name}.png"
    bpy.ops.render.render(write_still=True)


shot("front", whole(), (0, -420, 130))
shot("three_quarter", whole(), (-290, -310, 185))
shot("back", whole(), (-300, 380, 165))
shot("base", whole(), (360, 300, 46), target=(0, CY + 8, 30))  # from the right, the USB-C side
shot("side", whole(), (-450, CY, 40))
shot("cutaway", cut(), (-420, CY, 42))
