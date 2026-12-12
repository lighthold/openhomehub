# Render preview images of the Cube Mini with Blender (headless), in the Cube's light and materials:
#   /Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube-mini/tools/render.py -- <assembly.stl> <out_dir> [<half.stl> <parts_half.stl> [<cables_half.stl>]]
# The STLs are in place as export.py writes them from SolidCraft (mm, up +Z, the body's underside at z = 0, the
# screen looking toward -Y and leaning back by TILT). The glass, the picture and the lens are placed in face
# coordinates and tilted the same way, with gen_cube_mini.py's numbers; the cutaway shows SolidCraft's stand-ins for
# the bought parts (blue) and the two cables (orange).
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import crescent_face  # noqa: E402  (case/crescent_face.py)

argv = sys.argv[sys.argv.index("--") + 1:]
sys.argv = sys.argv[:1]     # gen_cube_mini reads its own arguments
import gen_cube_mini as g  # noqa: E402  (the case's numbers)

stl, out_dir = argv[0], argv[1]
TILT = math.radians(g.TILT)
DESK = -(1.0 - g.PAD_T)   # under the silicone strips
CY, CZ = g.DEPTH / 2, 26.0   # aim point: the middle of the device
# Waveshare 1.54" Touch LCD Module, upside down: 40.2 mm glass, 27.72 mm picture whose upper edge is 6.0 mm below
# the glass's
GLASS, GLASS_T = 2 * g.G, 0.7
PIC, PIC_Z = 27.72, g.Z_G0 + 2 * g.G - 6.0 - 27.72 / 2
LENS = (0.0, g.GF, g.CAM_Z)  # front of the camera lens, face coordinates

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


FACE = Matrix.Rotation(-TILT, 4, "X")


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


def place(objs):
    bpy.context.view_layer.update()  # matrix_world is stale for an object scaled since the last update
    for o in objs:
        o.matrix_world = FACE @ o.matrix_world
    return objs


body_mat, bezel_mat = crescent_face.case_materials(material)
parts_mat = material("Parts", (0.12, 0.35, 0.75), 0.5)
flex_mat = material("Flex", (0.85, 0.45, 0.05), 0.5)
glass_mat = material("Glass", (0.0, 0.0, 0.0), 0.05)
picture_mat = material("Picture", crescent_face.GROUND, 0.15)
lens_mat = material("Lens", (0.01, 0.012, 0.02), 0.05)

crescent_face.display_finish(glass_mat, picture_mat, lens_mat)
groups = {}


def show(*keys):
    for k, objs in groups.items():
        for o in objs:
            o.hide_render = k not in keys


def front_standins(with_picture=True):
    gz = g.Z_G0 + g.G
    objs = [box((0, g.GF + GLASS_T / 2, gz), (GLASS, GLASS_T, GLASS), glass_mat)]
    if with_picture:
        objs += [box((0, g.GF - 0.05, PIC_Z), (PIC, 0.1, PIC), picture_mat),
                 cylinder((LENS[0], LENS[1] + 0.3, LENS[2]), 1.5, 0.6, lens_mat)]
        objs += crescent_face.add_idle_face(PIC, (0, g.GF - 0.15, PIC_Z), mini=True)
    return place(objs)


groups["case"] = [import_stl(stl, body_mat), import_stl(os.path.join(os.path.dirname(stl), "bezel.stl"), bezel_mat)]
groups["front"] = front_standins()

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


whole = ("case", "front")
shot("front", whole, (0, -330, 105))
shot("three_quarter", whole, (-230, -225, 150))
shot("side", whole, (-360, CY, 34))
shot("back", whole, (190, 330, 135))
shot("base", whole, (290, 270, 40), target=(0, CY + 6, 18))  # low from behind: the sound slots and the USB-C opening
# Cutaway (optional: the printed parts cut at x = 0, the x >= 0 half, and the bought parts' stand-ins cut the same
# way): the case cut in half with the display, the camera, the board, the speaker and the two cables in place.
if len(argv) > 3:
    half = [import_stl(argv[2], body_mat), import_stl(argv[3], parts_mat),
            import_stl(os.path.join(os.path.dirname(argv[2]), "bezel_half.stl"), bezel_mat)]
    if len(argv) > 4:
        half.append(import_stl(argv[4], flex_mat))
    glass = front_standins(with_picture=False)
    bpy.context.view_layer.objects.active = glass[0]
    bpy.ops.object.select_all(action="DESELECT")
    glass[0].select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    for v in glass[0].data.vertices:  # keep the x >= 0 half so it matches the cut case
        v.co.x = max(v.co.x, 0.0)
    groups["half"] = half + glass
    shot("cutaway", ("half",), (-340, CY, 36))
