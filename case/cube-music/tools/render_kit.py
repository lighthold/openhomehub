# Render the Cube Music's amplifier kit in its base with Blender (headless): the base cut open across the bay and seen
# from behind, with the PD trigger in the bottom part and the amplifier and the buck in the bay behind the sealed box.
#   /Applications/Blender.app/Contents/MacOS/Blender -b -P case/cube-music/tools/render_kit.py -- <mesh_dir> <out_dir>
# <mesh_dir> holds what gen_music.py's meshes_15.json exports: kit_case.stl (bottom, baffle and dome, cut at the middle
# of the bay), kit_boards.stl (trigger, amplifier, buck) and wires_15.stl (the head's wires). The look (materials,
# lights, desk) follows the Cube's render.py, so the picture sits beside the others.
import math
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
import crescent_face

argv = sys.argv[sys.argv.index("--") + 1:]
mesh_dir, out_dir = argv[0], argv[1]
BAY_Y = 159.52                        # the cut through the middle of the bay (y)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 96
scene.cycles.use_denoising = True
scene.render.resolution_x = 1200
scene.render.resolution_y = 900
scene.unit_settings.scale_length = 0.001
for _k in ("date", "time", "render_time", "frame", "frame_range", "memory", "hostname", "camera", "lens", "scene",
           "marker", "filename", "sequencer_strip", "note"):
    if hasattr(scene.render, "use_stamp_" + _k):
        setattr(scene.render, "use_stamp_" + _k, False)

world = bpy.data.worlds.new("World")
scene.world = world
world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.93, 0.93, 0.92, 1)
world.node_tree.nodes["Background"].inputs[1].default_value = 0.6


def material(name, color, rough=0.35):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = rough
    return m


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


body_mat, _ = crescent_face.case_materials(material)
import_stl("kit_case.stl", body_mat)
import_stl("kit_boards.stl", material("Board", (0.12, 0.35, 0.75), 0.5))
import_stl("wires_15.stl", material("Wire", (0.75, 0.08, 0.05), 0.5))

bpy.ops.mesh.primitive_plane_add(size=2000, location=(0, 0, 0))
bpy.context.object.data.materials.append(material("Desk", (0.75, 0.72, 0.68), 0.6))

target = Vector((0, BAY_Y, 33))
for name, energy, size, loc in (("Key", 9e6, 400, (250, BAY_Y + 420, 300)), ("Fill", 4e6, 600, (-350, BAY_Y + 250, 150)),
                                ("Low", 4e6, 300, (60, BAY_Y + 380, 20)), ("Side", 3e6, 400, (450, BAY_Y + 60, 150))):
    light = bpy.data.lights.new(name, "AREA")
    light.energy = energy
    light.size = size
    o = bpy.data.objects.new(name, light)
    o.location = loc
    scene.collection.objects.link(o)
    o.rotation_euler = (target - o.location).to_track_quat("-Z", "Y").to_euler()

cam_data = bpy.data.cameras.new("Cam")
cam_data.lens = 85
cam = bpy.data.objects.new("Cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam
cam.location = (55, BAY_Y + 300, 62)
cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
scene.render.filepath = f"{out_dir}/electronics.png"
bpy.ops.render.render(write_still=True)
