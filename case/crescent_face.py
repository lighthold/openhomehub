# The Crescent idle face (docs/design/faces/README.md) as flat emissive meshes for the case renders in case/*/tools.
# Same geometry as Face::render() in firmware/openhomehub/ui.cpp at rest: in the 360-unit design space (centre
# 180,180, y down) each eye is a round-capped arc of centre-line radius 44, 100 degrees about 12 o'clock and 16 wide,
# centred at x = 180 -/+ 62. The minis scale radius and stroke by 1.15. The picture is `width` mm across, so one design
# unit is width / 360 mm on every screen (round or square). The face lies in the XZ plane at `y`, looking toward -Y.
import math
import os

import bpy

RADIUS, SWEEP, STROKE, EYE_DX, EYE_Y = 44.0, 100.0, 16.0, 62.0, 162.0
# The firmware's amber is #FFC56B. Blender's default AgX view turns bright light pale, so the emission is pushed
# toward orange: (1.0, 0.33, 0.0) at strength 2 comes out about #E5AE76 in these renders, which reads as the amber.
EMIT, EMIT_STRENGTH = (1.0, 0.33, 0.0), 2.0
GROUND = (0.0052, 0.0044, 0.0037)    # #100E0C in linear RGB


def case_materials(material):
    # The bezel is a separate print, so the lens surround can stay dark with any body filament.
    finishes = {"graphite": (0.036, 0.039, 0.043), "stone": (0.67, 0.64, 0.58), "sand": (0.43, 0.34, 0.24)}
    tint = finishes[os.getenv("OHH_FINISH", "graphite")]
    body = material("Body", tint, 0.54)
    bezel = material("Bezel", (0.004, 0.004, 0.005), 0.46)
    bezel.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = 0.18
    return body, bezel


def display_finish(glass, picture, lens):
    # Keep the softbox reflection off the face, as with a polarizer in a product shot.
    for mat, specular in ((glass, 0.065), (picture, 0.065), (lens, 0.12)):
        mat.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = specular


def _stroke_outline(cx, cy, scale, steps=40, cap_steps=12):
    """Polygon (design units, y down) of a round-capped arc around (cx, cy) from 270 - SWEEP/2 to 270 + SWEEP/2."""
    a0, a1 = math.radians(270 - SWEEP / 2), math.radians(270 + SWEEP / 2)
    radius, half = RADIUS * scale, STROKE * scale / 2
    r_out, r_in = radius + half, radius - half
    pts = []
    for i in range(steps + 1):                                   # outer edge, start to end
        a = a0 + (a1 - a0) * i / steps
        pts.append((cx + r_out * math.cos(a), cy + r_out * math.sin(a)))
    ex, ey = cx + radius * math.cos(a1), cy + radius * math.sin(a1)
    for i in range(1, cap_steps):                                # end cap, outside to inside
        a = a1 + math.pi * i / cap_steps
        pts.append((ex + half * math.cos(a), ey + half * math.sin(a)))
    for i in range(steps + 1):                                   # inner edge, end to start
        a = a1 - (a1 - a0) * i / steps
        pts.append((cx + r_in * math.cos(a), cy + r_in * math.sin(a)))
    sx, sy = cx + radius * math.cos(a0), cy + radius * math.sin(a0)
    for i in range(1, cap_steps):                                # start cap, inside to outside
        a = a0 + math.pi + math.pi * i / cap_steps
        pts.append((sx + half * math.cos(a), sy + half * math.sin(a)))
    return pts


def emissive(name, color, strength):
    """A light-emitting surface only (a screen's pixels glow; they do not reflect the room)."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.remove(nt.nodes["Principled BSDF"])
    glow = nt.nodes.new("ShaderNodeEmission")
    glow.inputs["Color"].default_value = (*color, 1)
    glow.inputs["Strength"].default_value = strength
    nt.links.new(glow.outputs["Emission"], nt.nodes["Material Output"].inputs["Surface"])
    return m


def add_idle_face(width, centre, strength=EMIT_STRENGTH, *, mini=False):
    """Two smiling eyes on a picture `width` mm wide whose centre is `centre` (x, y, z); returns the two objects."""
    k = width / 360.0
    scale = 1.15 if mini else 1.0
    sag = scale * RADIUS * (1 + math.cos(math.radians(SWEEP / 2))) / 2     # puts the middle of the arc's height on EYE_Y
    mat = emissive("Crescent", EMIT, strength)
    eyes = []
    for side in (-1, 1):
        outline = _stroke_outline(180 + side * EYE_DX, EYE_Y + sag, scale)
        verts = [(centre[0] + (x - 180) * k, centre[1], centre[2] - (y - 180) * k) for x, y in outline]
        mesh = bpy.data.meshes.new("CrescentEye")
        mesh.from_pydata(verts, [], [list(range(len(verts)))])
        mesh.update()
        o = bpy.data.objects.new("CrescentEye", mesh)
        bpy.context.scene.collection.objects.link(o)
        o.data.materials.append(mat)
        eyes.append(o)
    return eyes
