# SPDX-License-Identifier: Apache-2.0
"""Everything that needs Blender: materials, armatures, actions, GLB export and review renders. Works with `pip install bpy`."""
from __future__ import annotations

import math
import os

import bpy
import mathutils

from .core.materials import FINISHES, finish_for
from .core.skeleton import ANIMATIONS, grounded

FPS = 30


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = FPS


def material(finish):
    name = f"M_{finish}"
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    f = FINISHES[finish]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes.get("Principled BSDF")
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
    m.diffuse_color = (*f["color"], 1)
    return m


def mesh_object(part, livery, prefix=""):
    me = bpy.data.meshes.new(prefix + part.name)
    me.from_pydata(part.verts, [], part.faces)
    slots = {}
    index = []
    for r in part.roles:
        fin = finish_for(r, livery)
        if fin not in slots:
            slots[fin] = len(slots)
            me.materials.append(material(fin))
        index.append(slots[fin])
    me.polygons.foreach_set("material_index", index)
    me.polygons.foreach_set("use_smooth", part.smooth)
    # Box projection at one UV unit per metre, so tiling engine materials keep their scale.
    uv = me.uv_layers.new(name="UVMap")
    for p in me.polygons:
        n = [abs(c) for c in p.normal]
        a, b = ((1, 2), (0, 2), (0, 1))[n.index(max(n))]
        for li in p.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            uv.data[li].uv = (co[a], co[b])
    if any(part.smooth):
        me.set_sharp_from_angle(angle=math.radians(42))
    me.validate()
    ob = bpy.data.objects.new(prefix + part.name, me)
    bpy.context.collection.objects.link(ob)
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
    bpy.ops.object.mode_set(mode="OBJECT")
    return ob


def set_pose(ob, pose):
    """Turn character-space rotations into bone-local ones."""
    for pb in ob.pose.bones:
        rest = pb.bone.matrix_local.to_quaternion()
        rx, ry, rz = pose.get(pb.name, (0, 0, 0))
        q = mathutils.Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_quaternion()
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = rest.inverted() @ q @ rest
        if pb.name == "pelvis":
            pb.location = rest.inverted() @ mathutils.Vector(pose.get("offset", (0, 0, 0)))


def add_actions(ob, sk):
    ob.animation_data_create()
    for name, (seconds, _) in ANIMATIONS.items():
        act = bpy.data.actions.new(name)
        ob.animation_data.action = act
        frames = round(seconds * FPS)
        step = 4 if frames > 60 else 2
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
        ob = mesh_object(part, livery)
        ob.parent = root
        if part.name in asset.pivots:
            ob.location = asset.pivots[part.name]
        if asset.skeleton:
            mod = ob.modifiers.new("Armature", "ARMATURE")
            mod.object = root
    for name, at in asset.sockets.items():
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
    reset()
    build(asset, animate=asset.lod == 0)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(path), export_format="GLB", export_animations=bool(asset.skeleton) and asset.lod == 0, export_animation_mode="NLA_TRACKS", export_yup=True, export_apply=False)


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
