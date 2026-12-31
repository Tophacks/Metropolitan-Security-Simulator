# SPDX-License-Identifier: Apache-2.0
"""Everything that needs Blender: materials, armatures, actions, GLB export and review renders. Works with `pip install bpy`."""
from __future__ import annotations

import math
import os

import bpy
import bmesh  # only exists once bpy is loaded
import mathutils
import numpy as np

from .core.materials import FINISHES, finish_for
from .core.skeleton import ANIMATIONS, HOLDS, STRIDES, grounded, turned
from .core.texture import TILES, strands, tile

FPS = 30
SUBSURFACE = True  # review renders scatter light in skin; glTF cannot store it, so exports switch it off


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = FPS


def image(name, pixels, colour=True, alpha=False):
    """Pack an array of 0..1 values (row 0 at the bottom) as an image inside the file."""
    if name in bpy.data.images:
        return bpy.data.images[name]
    h, w = pixels.shape[:2]
    im = bpy.data.images.new(name, w, h, alpha=alpha)
    if not colour:
        im.colorspace_settings.name = "Non-Color"
    out = np.ones((h, w, 4), np.float32)
    out[..., :pixels.shape[2]] = pixels
    im.pixels.foreach_set(out.ravel())
    im.file_format = "PNG" if alpha or not colour else "JPEG"
    im.pack()
    return im


def material(finish, asset=None):
    """Principled material for a finish. Painted finishes take their images from the asset, so they are separate for each one."""
    f = FINISHES[finish]
    own = asset is not None and f.get("image") and f["image"] != "strands"
    name = f"M_{finish}_{asset.id}_{asset.lod}" if own else f"M_{finish}"
    flat = asset is not None and asset.lod == 2  # distant models skip surface relief
    if flat and not own:
        name += "_far"
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    tree = m.node_tree
    n = tree.nodes.get("Principled BSDF")
    n.inputs["Base Color"].default_value = (*f["color"], 1)
    n.inputs["Metallic"].default_value = f.get("metal", 0.0)
    n.inputs["Roughness"].default_value = f["rough"]
    n.inputs["Coat Weight"].default_value = f.get("coat", 0.0)
    if "spec" in f:
        n.inputs["Specular IOR Level"].default_value = f["spec"]
    if "alpha" in f:
        n.inputs["Alpha"].default_value = f["alpha"]
        m.surface_render_method = "BLENDED"
    if "emit" in f:
        n.inputs["Emission Color"].default_value = (*f["emit"], 1)
        n.inputs["Emission Strength"].default_value = f.get("power", 1.0)
    if f.get("sheen") and not flat:
        n.inputs["Sheen Weight"].default_value = f["sheen"]
        n.inputs["Sheen Roughness"].default_value = 0.45
        n.inputs["Sheen Tint"].default_value = (*(min(1.0, 0.25 + 2.0 * c) for c in f["color"]), 1)
    if f.get("skin") and SUBSURFACE:
        n.inputs["Subsurface Weight"].default_value = 0.85
        n.inputs["Subsurface Radius"].default_value = (1.0, 0.65, 0.50)
        n.inputs["Subsurface Scale"].default_value = 0.0020

    def picture(im, scale=None):
        t = tree.nodes.new("ShaderNodeTexImage")
        t.image = im
        if scale:
            uv, mp = tree.nodes.new("ShaderNodeUVMap"), tree.nodes.new("ShaderNodeMapping")
            uv.uv_map = "UVMap"
            mp.inputs["Scale"].default_value = (scale, scale, 1)
            tree.links.new(uv.outputs[0], mp.inputs[0])
            tree.links.new(mp.outputs[0], t.inputs[0])
        return t

    def relief(im, scale=None, strength=1.0):
        t, nm = picture(im, scale), tree.nodes.new("ShaderNodeNormalMap")
        nm.inputs["Strength"].default_value = strength
        tree.links.new(t.outputs[0], nm.inputs["Color"])
        tree.links.new(nm.outputs[0], n.inputs["Normal"])

    if f.get("image") == "strands":
        t = picture(image("T_strands", strands(), alpha=True))
        mix = tree.nodes.new("ShaderNodeMix")
        mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
        mix.inputs["Factor"].default_value = 1.0
        mix.inputs["B"].default_value = (*f["color"], 1)
        tree.links.new(t.outputs[0], mix.inputs["A"])
        tree.links.new(mix.outputs["Result"], n.inputs["Base Color"])
        cut = tree.nodes.new("ShaderNodeMath")
        cut.operation, cut.inputs[1].default_value = "GREATER_THAN", 0.4
        tree.links.new(t.outputs[1], cut.inputs[0])
        tree.links.new(cut.outputs[0], n.inputs["Alpha"])
        # Hair is shaded as the mass it belongs to, so the back of a lock keeps the same normal instead of a flipped, black one.
        geo, sign, keep = tree.nodes.new("ShaderNodeNewGeometry"), tree.nodes.new("ShaderNodeMath"), tree.nodes.new("ShaderNodeVectorMath")
        sign.operation, sign.inputs[1].default_value, sign.inputs[2].default_value = "MULTIPLY_ADD", -2.0, 1.0
        keep.operation = "SCALE"
        tree.links.new(geo.outputs["Backfacing"], sign.inputs[0])
        tree.links.new(geo.outputs["Normal"], keep.inputs[0])
        tree.links.new(sign.outputs[0], keep.inputs["Scale"])
        tree.links.new(keep.outputs[0], n.inputs["Normal"])
    elif own:
        pixels = asset.images[f["image"]]()
        tree.links.new(picture(image(f"T_{asset.id}_{asset.lod}_{f['image']}", pixels)).outputs[0], n.inputs["Base Color"])
        if f.get("normal") and not flat:
            relief(image(f"T_{asset.id}_{asset.lod}_{f['normal']}", asset.images[f["normal"]](), colour=False))
    if f.get("tile") and asset is not None and not flat:
        relief(image(f"T_{f['tile']}", tile(f["tile"]), colour=False), 1 / TILES[f["tile"]][0])
    m.use_backface_culling = not f.get("two_sided", False)
    m.diffuse_color = (*f["color"], 1)
    return m


def mesh_object(part, livery, prefix="", asset=None):
    me = bpy.data.meshes.new(prefix + part.name)
    me.from_pydata(part.verts, [], part.faces)
    slots = {}
    index = []
    for r in part.roles:
        fin = finish_for(r, livery)
        if fin not in slots:
            slots[fin] = len(slots)
            me.materials.append(material(fin, asset))
        index.append(slots[fin])
    me.polygons.foreach_set("material_index", index)
    me.polygons.foreach_set("use_smooth", part.smooth)
    # Box projection at one UV unit per metre, so tiling engine materials keep their scale.
    count = np.array([len(f) for f in part.faces])
    corner = np.fromiter((i for f in part.faces for i in f), int, count.sum())
    normals = np.empty(len(me.polygons) * 3, np.float32)
    me.polygons.foreach_get("normal", normals)
    n = np.abs(normals.reshape(-1, 3))
    # Two of the three axes per face; the first of equal ones wins.
    pair = np.array(((1, 2), (0, 2), (0, 1)))[np.argmax(n, axis=1)].repeat(count, axis=0)
    at = np.array(part.verts, np.float32)[corner]
    flat = np.stack((at[np.arange(len(at)), pair[:, 0]], at[np.arange(len(at)), pair[:, 1]]), 1)
    if part.uvs:
        start = np.concatenate(([0], np.cumsum(count)[:-1]))
        own = [k for k, u in enumerate(part.uvs) if u]
        if own:
            where = np.concatenate([np.arange(start[k], start[k] + count[k]) for k in own])
            flat[where] = np.array([c for k in own for c in part.uvs[k]], np.float32)
    me.uv_layers.new(name="UVMap").data.foreach_set("uv", flat.astype(np.float32).ravel())
    if part.shading:
        me.normals_split_custom_set_from_vertices(part.shading)
    elif any(part.smooth) and not part.morphs:  # skin that moves has no hard edges
        me.set_sharp_from_angle(angle=math.radians(95 if part.name == "arms" else 42))  # bent fingers stay round
    if not part.morphs and not part.shading:
        me.validate()
    ob = bpy.data.objects.new(prefix + part.name, me)
    bpy.context.collection.objects.link(ob)
    if part.morphs:
        ob.shape_key_add(name="Basis", from_mix=False)
        rest = np.array(part.verts)
        for name, delta in part.morphs.items():
            key = ob.shape_key_add(name=name, from_mix=False)
            key.data.foreach_set("co", (rest + delta).astype(np.float32).ravel())
            key.value = 0.0
    if part.bones:
        groups = {}
        for i, w in enumerate(part.bones):
            for name, weight in w:
                groups.setdefault(name, []).append((i, weight))
        for name, items in groups.items():
            g = ob.vertex_groups.new(name=name)
            for i, weight in items:
                g.add([i], weight, "REPLACE")
    return ob


def armature(sk, name):
    arm = bpy.data.armatures.new(name)
    ob = bpy.data.objects.new(name, arm)
    bpy.context.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.mode_set(mode="EDIT")
    for n, p in sk.parent.items():
        b = arm.edit_bones.new(n)
        b.head, b.tail = sk.head[n], sk.tail[n]
        if p:
            b.parent = arm.edit_bones[p]
        if n in sk.roll:
            b.align_roll(mathutils.Vector(sk.roll[n]))
    bpy.ops.object.mode_set(mode="OBJECT")
    return ob


def attach(tool, person, bone="grip_r"):
    """Put a built tool in a hand: its Z runs along the bone and its -Y out of the palm."""
    person.update_tag()
    bpy.context.view_layer.update()
    tool.matrix_world = person.matrix_world @ person.pose.bones[bone].matrix @ mathutils.Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, -1, 0, 0), (0, 0, 0, 1)))


def trim(ob, keep):
    """Remove the vertices for which `keep` is false; used to show a part of a model."""
    b = bmesh.new()
    b.from_mesh(ob.data)
    bmesh.ops.delete(b, geom=[v for v in b.verts if not keep(v.co)], context="VERTS")
    b.to_mesh(ob.data)
    b.free()


def turn(ob, axes, centre, at):
    """Rotate so that the rows of `axes` become x, y and z, with `centre` of the model placed at `at`."""
    shift = [at[i] - sum(axes[i][k] * centre[k] for k in range(3)) for i in range(3)]
    ob.matrix_world = mathutils.Matrix([[*axes[i], shift[i]] for i in range(3)] + [[0, 0, 0, 1]])


def set_pose(ob, pose):
    """Turn character-space rotations into bone-local ones."""
    for pb in ob.pose.bones:
        rest = pb.bone.matrix_local.to_quaternion()
        q = mathutils.Matrix(turned(pb.name, pose.get(pb.name, (0, 0, 0))).tolist()).to_quaternion()
        pb.rotation_mode = "QUATERNION"
        q = rest.inverted() @ q @ rest
        pb.rotation_quaternion = -q if q.dot(pb.rotation_quaternion) < 0 else q  # neighbouring keys stay on the short way round
        if pb.name == "pelvis":
            pb.location = rest.inverted() @ mathutils.Vector(pose.get("offset", (0, 0, 0)))


def add_actions(ob, sk):
    ob.animation_data_create()
    for name, (seconds, _) in ANIMATIONS.items():
        act = bpy.data.actions.new(name)
        ob.animation_data.action = act
        frames = round(seconds * FPS)
        step = 4 if frames > 60 else 1 if name in HOLDS or name in STRIDES else 2  # a fast swing needs every frame, or a hand drifts off the handle
        marks = sorted(set(range(0, frames, step)) | {frames})
        for fr in marks:
            set_pose(ob, grounded(sk, name, fr / frames))
            for pb in ob.pose.bones:
                pb.keyframe_insert("rotation_quaternion", frame=fr)
            ob.pose.bones["pelvis"].keyframe_insert("location", frame=fr)
        track = ob.animation_data.nla_tracks.new()
        track.name = name
        strip = track.strips.new(name, 0, act)
        strip.name = name
        track.mute = True
        ob.animation_data.action = None
    set_pose(ob, {})


def build(asset, animate=False, livery=None):
    """Create the scene objects of an asset under one parent and return it."""
    livery = {**asset.livery, **(livery or {})}
    if asset.skeleton:
        root = armature(asset.skeleton, asset.id)
    else:
        root = bpy.data.objects.new(asset.id, None)
        bpy.context.collection.objects.link(root)
    for part in asset.parts:
        ob = mesh_object(part, livery, asset=asset if asset.skeleton else None)
        ob.parent = root
        if part.name in asset.pivots:
            ob.location = asset.pivots[part.name]
        if asset.skeleton:
            mod = ob.modifiers.new("Armature", "ARMATURE")
            mod.object = root
    for name, at in asset.sockets.items():
        if name in asset.mounts:  # that point follows a bone
            continue
        e = bpy.data.objects.new(f"SOCKET_{name}", None)
        bpy.context.collection.objects.link(e)
        e.parent, e.location = root, at
    for name, (bone, at, axes, scale) in asset.mounts.items():
        e = bpy.data.objects.new(f"SOCKET_{name}", None)
        bpy.context.collection.objects.link(e)
        e.parent, e.parent_type, e.parent_bone = root, "BONE", bone
        b = root.data.bones[bone]
        want = mathutils.Matrix.LocRotScale(mathutils.Vector(at), mathutils.Matrix([list(map(float, r)) for r in axes]), mathutils.Vector(scale))
        e.matrix_basis = (b.matrix_local @ mathutils.Matrix.Translation((0, b.length, 0))).inverted() @ want
    if animate and asset.skeleton:
        add_actions(root, asset.skeleton)
    return root


def export_glb(asset, path):
    global SUBSURFACE
    SUBSURFACE = False
    reset()
    clips = bool(asset.skeleton) and asset.lod != 1  # the lightest level carries clips too, for viewers that never load the full model
    build(asset, animate=clips)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(path), export_format="GLB", export_animations=clips, export_animation_mode="NLA_TRACKS", export_yup=True, export_apply=False)


def load(path):
    """Import a GLB and return its top object."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(path))
    new = [o for o in bpy.data.objects if o not in before]
    for o in new:  # importers add a helper shape for bones
        if o.type == "MESH" and o.parent is None and o.name.startswith("Icosphere"):
            o.hide_render = True
    root = next(o for o in new if o.parent is None and not o.hide_render)
    root.rotation_mode = "XYZ"
    return root


# --- review renders -------------------------------------------------------------------------------------------------------------------
def stage(size, camera, target, lens=50, samples=48, sun=3.2, ground=(0.30, 0.31, 0.32), sky=(0.55, 0.66, 0.80), ground_z=0.0, elevation=42, azimuth=-55):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 5
    sc.render.resolution_x, sc.render.resolution_y = size
    sc.view_settings.view_transform = "AgX"
    w = bpy.data.worlds.new("sky")
    sc.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value, bg.inputs[1].default_value = (*sky, 1), 0.75
    light = bpy.data.lights.new("sun", "SUN")
    light.energy, light.angle, light.color = sun, math.radians(2.5), (1.0, 0.94, 0.85)
    lo = bpy.data.objects.new("sun", light)
    lo.rotation_euler = (math.radians(90 - elevation), 0, math.radians(azimuth + 90))
    sc.collection.objects.link(lo)
    me = bpy.data.meshes.new("ground")
    r = 4000
    me.from_pydata([(-r, -r, ground_z), (r, -r, ground_z), (r, r, ground_z), (-r, r, ground_z)], [], [(0, 1, 2, 3)])
    gm = bpy.data.materials.new("ground")
    gm.use_nodes = True
    gm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (*ground, 1)
    gm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.9
    me.materials.append(gm)
    sc.collection.objects.link(bpy.data.objects.new("ground", me))
    cam = bpy.data.cameras.new("cam")
    cam.lens, cam.clip_end = lens, 6000
    co = bpy.data.objects.new("cam", cam)
    co.location = camera
    co.rotation_euler = (mathutils.Vector(target) - mathutils.Vector(camera)).to_track_quat("-Z", "Y").to_euler()
    sc.collection.objects.link(co)
    sc.camera = co


def render(path):
    bpy.context.scene.render.filepath = str(path)
    bpy.context.scene.render.image_settings.file_format = "JPEG" if str(path).endswith(".jpg") else "PNG"
    bpy.context.scene.render.image_settings.quality = 88
    bpy.ops.render.render(write_still=True)
