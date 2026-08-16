"""Rebuild all repository-owned low-poly fantasy demo assets.

The script is intentionally self-contained and is executed through Blender MCP
by scripts/build-assets.ps1.  No downloaded model or texture is required.
"""

from pathlib import Path
import json
import math

import bpy

try:
    import numpy as np
except ImportError:
    np = None


ROOT = Path(__file__).resolve().parents[3]
SOURCE_DIR = ROOT / "Assets" / "Blender" / "Fantasy"
TEXTURE_DIR = SOURCE_DIR / "Textures"
EXPORT_DIR = ROOT / "Assets" / "Export" / "Fantasy"
for directory in (SOURCE_DIR, TEXTURE_DIR, EXPORT_DIR):
    directory.mkdir(parents=True, exist_ok=True)


def clear_scene():
    bpy.ops.object.mode_set(mode="OBJECT") if bpy.context.object and bpy.context.object.mode != "OBJECT" else None
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for datablocks in (
        bpy.data.meshes,
        bpy.data.curves,
        bpy.data.armatures,
        bpy.data.materials,
        bpy.data.cameras,
        bpy.data.lights,
        bpy.data.actions,
    ):
        for datablock in list(datablocks):
            if datablock.users == 0:
                datablocks.remove(datablock)


def save_texture(image):
    image.update()
    image.save()


def create_texture_set(asset_id, base_color, accent_color, specular_level):
    """Produce deterministic 1024px albedo/normal/specular texture bakes."""
    size = 1024
    names = {}
    if np is not None:
        y, x = np.mgrid[0:size, 0:size].astype(np.float32)
        u = x / float(size - 1)
        v = y / float(size - 1)
        checker = ((x // 128 + y // 128) % 2).astype(np.float32)
        grain = (np.sin(u * math.tau * 13.0) * np.sin(v * math.tau * 9.0) * 0.04).astype(np.float32)

        albedo_pixels = np.empty((size, size, 4), dtype=np.float32)
        for channel in range(3):
            albedo_pixels[:, :, channel] = np.clip(
                base_color[channel] * (1.0 - checker * 0.14)
                + accent_color[channel] * checker * 0.14
                + grain,
                0.0,
                1.0,
            )
        albedo_pixels[:, :, 3] = 1.0

        normal_pixels = np.empty((size, size, 4), dtype=np.float32)
        normal_pixels[:, :, 0] = 0.5 + np.sin(u * math.tau * 8.0) * 0.045
        normal_pixels[:, :, 1] = 0.5 + np.cos(v * math.tau * 8.0) * 0.045
        normal_pixels[:, :, 2] = 1.0
        normal_pixels[:, :, 3] = 1.0

        specular_pixels = np.empty((size, size, 4), dtype=np.float32)
        spec = np.clip(specular_level + checker * 0.035 + grain * 0.25, 0.0, 1.0)
        specular_pixels[:, :, 0] = spec
        specular_pixels[:, :, 1] = spec
        specular_pixels[:, :, 2] = spec
        specular_pixels[:, :, 3] = 1.0
    else:
        def pixel_arrays(kind):
            values = []
            for py in range(size):
                for px in range(size):
                    check = ((px // 128 + py // 128) % 2)
                    if kind == "albedo":
                        values.extend(tuple(base_color[c] * (0.86 if check else 1.0) for c in range(3)) + (1.0,))
                    elif kind == "normal":
                        values.extend((0.5, 0.5, 1.0, 1.0))
                    else:
                        values.extend((specular_level,) * 3 + (1.0,))
            return values
        albedo_pixels = pixel_arrays("albedo")
        normal_pixels = pixel_arrays("normal")
        specular_pixels = pixel_arrays("specular")

    for suffix, pixels, colorspace in (
        ("Albedo", albedo_pixels, "sRGB"),
        ("Normal", normal_pixels, "Non-Color"),
        ("Specular", specular_pixels, "Non-Color"),
    ):
        path = TEXTURE_DIR / f"{asset_id}_{suffix}.png"
        image = bpy.data.images.new(f"{asset_id}_{suffix}", width=size, height=size, alpha=True)
        image.colorspace_settings.name = colorspace
        image.filepath_raw = str(path)
        image.file_format = "PNG"
        flattened = pixels.ravel() if np is not None else pixels
        image.pixels.foreach_set(flattened)
        save_texture(image)
        names[suffix.lower()] = image
    return names


def create_material(asset_id, textures):
    material = bpy.data.materials.new(f"MAT_{asset_id}")
    material.use_nodes = True
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    shader = next(node for node in nodes if node.type == "BSDF_PRINCIPLED")

    albedo = nodes.new("ShaderNodeTexImage")
    albedo.name = f"{asset_id}_Albedo"
    albedo.image = textures["albedo"]
    links.new(albedo.outputs["Color"], shader.inputs["Base Color"])

    normal = nodes.new("ShaderNodeTexImage")
    normal.name = f"{asset_id}_Normal"
    normal.image = textures["normal"]
    normal.image.colorspace_settings.name = "Non-Color"
    normal_map = nodes.new("ShaderNodeNormalMap")
    normal_map.inputs["Strength"].default_value = 0.65
    links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])

    specular = nodes.new("ShaderNodeTexImage")
    specular.name = f"{asset_id}_Specular"
    specular.image = textures["specular"]
    specular.image.colorspace_settings.name = "Non-Color"
    specular_input = "Specular IOR Level" if "Specular IOR Level" in shader.inputs else "Specular"
    links.new(specular.outputs["Color"], shader.inputs[specular_input])
    return material


def finish_mesh(obj, material, smooth=False, bevel=0.0):
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if bevel > 0.0:
        modifier = obj.modifiers.new("LowPolyBevel", "BEVEL")
        modifier.width = bevel
        modifier.segments = 1
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    modifier = obj.modifiers.new("Triangulate", "TRIANGULATE")
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    for polygon in obj.data.polygons:
        polygon.use_smooth = smooth
    if not obj.data.uv_layers:
        uv = obj.data.uv_layers.new(name="UVMap")
        for loop in obj.data.loops:
            point = obj.data.vertices[loop.vertex_index].co
            uv.data[loop.index].uv = (point.x * 0.25 + 0.5, point.z * 0.25 + 0.5)
    obj.data.materials.append(material)
    obj.select_set(False)
    return obj


def add_cube(name, location, scale, material, bevel=0.0, rotation=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_cube_add(size=2.0, location=location, rotation=rotation, scale=scale)
    obj = bpy.context.object
    obj.name = name
    return finish_mesh(obj, material, bevel=bevel)


def add_cylinder(name, location, radius, depth, material, vertices=8, rotation=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius, depth=depth,
                                       location=location, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return finish_mesh(obj, material)


def add_cone(name, location, radius, depth, material, vertices=8):
    bpy.ops.mesh.primitive_cone_add(vertices=vertices, radius1=radius, radius2=0.08,
                                   depth=depth, location=location)
    obj = bpy.context.object
    obj.name = name
    return finish_mesh(obj, material)


def export_fbx(path, objects, bake_anim=False):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.export_scene.fbx(
        filepath=str(path),
        use_selection=True,
        object_types={"ARMATURE", "MESH"},
        apply_unit_scale=True,
        apply_scale_options="FBX_SCALE_UNITS",
        axis_forward="-Z",
        axis_up="Y",
        use_mesh_modifiers=True,
        use_triangles=True,
        add_leaf_bones=False,
        path_mode="COPY",
        embed_textures=False,
        bake_anim=bake_anim,
        bake_anim_use_all_bones=True,
        bake_anim_use_nla_strips=False,
        bake_anim_use_all_actions=False,
        bake_anim_force_startend_keying=True,
        bake_anim_step=1.0,
        bake_anim_simplify_factor=0.0,
    )
    bpy.ops.object.select_all(action="DESELECT")


def build_watchtower(material):
    objects = [
        add_cylinder("WatchTower_Foundation", (0, 0, 0.35), 2.4, 0.7, material, 10),
        add_cylinder("WatchTower_Platform", (0, 0, 4.8), 2.6, 0.45, material, 10),
        add_cone("WatchTower_Roof", (0, 0, 6.25), 3.15, 2.2, material, 10),
    ]
    for index, (x, y) in enumerate(((-1.65, -1.65), (1.65, -1.65), (1.65, 1.65), (-1.65, 1.65))):
        objects.append(add_cylinder(f"WatchTower_Post_{index}", (x, y, 2.6), 0.24, 4.5, material, 6))
    for index in range(8):
        angle = math.tau * index / 8.0
        objects.append(add_cube(f"WatchTower_Rail_{index}",
            (math.cos(angle) * 2.15, math.sin(angle) * 2.15, 5.25),
            (0.16, 0.55, 0.16), material, rotation=(0, 0, angle)))
    for index in range(8):
        objects.append(add_cube(f"WatchTower_Ladder_{index}", (0, -2.05, 0.8 + index * 0.48),
                                (0.7, 0.08, 0.07), material))
    return objects


def build_pine(material):
    objects = [add_cylinder("Pine_Trunk", (0, 0, 1.8), 0.38, 3.6, material, 7)]
    for index, (z, radius, depth) in enumerate(((2.8, 2.15, 2.4), (4.0, 1.7, 2.2), (5.0, 1.2, 1.9))):
        objects.append(add_cone(f"Pine_Foliage_{index}", (0, 0, z), radius, depth, material, 7))
    return objects


def build_rock(material):
    return [
        add_cube("Rock_Core", (0, 0, 0.85), (1.45, 1.1, 0.85), material, 0.25,
                 rotation=(0.08, -0.16, 0.22)),
        add_cube("Rock_Lobe_A", (0.95, 0.15, 0.55), (0.75, 0.72, 0.55), material, 0.2,
                 rotation=(-0.1, 0.24, -0.28)),
        add_cube("Rock_Lobe_B", (-0.8, -0.25, 0.48), (0.65, 0.7, 0.48), material, 0.18,
                 rotation=(0.18, 0.05, 0.35)),
    ]


def create_golem_armature():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0, 0, 0))
    armature = bpy.context.object
    armature.name = "SK_StoneGolem_01_Armature"
    armature.data.name = "SK_StoneGolem_01_ArmatureData"
    root = armature.data.edit_bones[0]
    root.name = "Root"
    root.head = (0, 0, 0)
    root.tail = (0, 0, 2.45)

    def bone(name, head, tail, parent):
        result = armature.data.edit_bones.new(name)
        result.head = head
        result.tail = tail
        result.parent = parent
        return result

    spine = bone("Spine", (0, 0, 2.45), (0, 0, 5.0), root)
    head = bone("Head", (0, 0, 5.0), (0, 0, 6.1), spine)
    bone("Arm.L", (0, 0, 4.5), (-2.4, 0, 3.7), spine)
    bone("Arm.R", (0, 0, 4.5), (2.4, 0, 3.7), spine)
    bone("Leg.L", (-0.45, 0, 2.45), (-0.65, 0, 0.15), root)
    bone("Leg.R", (0.45, 0, 2.45), (0.65, 0, 0.15), root)
    bpy.ops.object.mode_set(mode="OBJECT")
    return armature


def bind_rigid(obj, armature, bone_name):
    modifier = obj.modifiers.new("Armature", "ARMATURE")
    modifier.object = armature
    group = obj.vertex_groups.new(name=bone_name)
    group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
    obj.parent = armature


def build_golem(material):
    armature = create_golem_armature()
    parts = [
        (add_cube("Golem_Pelvis", (0, 0, 2.45), (0.95, 0.75, 0.55), material, 0.16), "Root"),
        (add_cube("Golem_Torso", (0, 0, 3.95), (1.25, 0.82, 1.25), material, 0.22), "Spine"),
        (add_cube("Golem_Head", (0, 0, 5.55), (0.72, 0.68, 0.62), material, 0.18), "Head"),
        (add_cube("Golem_Arm_L", (-1.65, 0, 3.75), (0.52, 0.52, 1.25), material, 0.16,
                  rotation=(0, -0.35, 0)), "Arm.L"),
        (add_cube("Golem_Arm_R", (1.65, 0, 3.75), (0.52, 0.52, 1.25), material, 0.16,
                  rotation=(0, 0.35, 0)), "Arm.R"),
        (add_cube("Golem_Leg_L", (-0.62, 0, 1.2), (0.55, 0.64, 1.15), material, 0.16), "Leg.L"),
        (add_cube("Golem_Leg_R", (0.62, 0, 1.2), (0.55, 0.64, 1.15), material, 0.16), "Leg.R"),
    ]
    for obj, bone_name in parts:
        bind_rigid(obj, armature, bone_name)
    return armature, [obj for obj, _ in parts]


def build_golem_actions(armature):
    bpy.context.view_layer.objects.active = armature
    armature.animation_data_create()
    bpy.ops.object.mode_set(mode="POSE")
    for pose_bone in armature.pose.bones:
        pose_bone.rotation_mode = "XYZ"

    idle = bpy.data.actions.new("Idle")
    armature.animation_data.action = idle
    for frame, sway in ((1, -0.045), (30, 0.045), (60, -0.045)):
        armature.pose.bones["Spine"].rotation_euler = (0, sway, 0)
        armature.pose.bones["Spine"].keyframe_insert("rotation_euler", frame=frame)
        armature.pose.bones["Arm.L"].rotation_euler = (0, -0.2 + sway, 0)
        armature.pose.bones["Arm.L"].keyframe_insert("rotation_euler", frame=frame)
        armature.pose.bones["Arm.R"].rotation_euler = (0, 0.2 - sway, 0)
        armature.pose.bones["Arm.R"].keyframe_insert("rotation_euler", frame=frame)
    idle.frame_range = (1, 60)

    walk = bpy.data.actions.new("Walk")
    armature.animation_data.action = walk
    poses = ((1, 0.55), (8, 0.0), (15, -0.55), (23, 0.0), (30, 0.55))
    for frame, swing in poses:
        for name, value in (("Leg.L", swing), ("Leg.R", -swing),
                            ("Arm.L", -swing * 0.7), ("Arm.R", swing * 0.7)):
            armature.pose.bones[name].rotation_euler = (0, value, 0)
            armature.pose.bones[name].keyframe_insert("rotation_euler", frame=frame)
        armature.pose.bones["Root"].location = (0, 0, 0.08 if frame in (8, 23) else 0)
        armature.pose.bones["Root"].keyframe_insert("location", frame=frame)
    walk.frame_range = (1, 30)
    bpy.ops.object.mode_set(mode="OBJECT")
    return idle, walk


clear_scene()
scene = bpy.context.scene
scene.unit_settings.system = "METRIC"
scene.unit_settings.scale_length = 1.0
scene.render.fps = 30
scene.render.fps_base = 1.0

asset_specs = {
    "SM_WatchTower_01": ((0.28, 0.13, 0.055), (0.55, 0.38, 0.12), 0.16),
    "SM_Pine_01": ((0.08, 0.29, 0.11), (0.24, 0.46, 0.12), 0.08),
    "SM_Rock_01": ((0.34, 0.37, 0.43), (0.52, 0.48, 0.39), 0.12),
    "SK_StoneGolem_01": ((0.31, 0.37, 0.42), (0.18, 0.48, 0.52), 0.18),
}
materials = {
    asset_id: create_material(asset_id, create_texture_set(asset_id, *spec))
    for asset_id, spec in asset_specs.items()
}

watchtower = build_watchtower(materials["SM_WatchTower_01"])
pine = build_pine(materials["SM_Pine_01"])
rock = build_rock(materials["SM_Rock_01"])
armature, golem_parts = build_golem(materials["SK_StoneGolem_01"])
idle_action, walk_action = build_golem_actions(armature)

export_fbx(EXPORT_DIR / "SM_WatchTower_01.fbx", watchtower)
export_fbx(EXPORT_DIR / "SM_Pine_01.fbx", pine)
export_fbx(EXPORT_DIR / "SM_Rock_01.fbx", rock)

armature.animation_data.action = None
export_fbx(EXPORT_DIR / "SK_StoneGolem_01_Mesh.fbx", [armature] + golem_parts)
armature.animation_data.action = idle_action
scene.frame_start, scene.frame_end = 1, 60
export_fbx(EXPORT_DIR / "SK_StoneGolem_01_Idle.fbx", [armature] + golem_parts, bake_anim=True)
armature.animation_data.action = walk_action
scene.frame_start, scene.frame_end = 1, 30
export_fbx(EXPORT_DIR / "SK_StoneGolem_01_Walk.fbx", [armature] + golem_parts, bake_anim=True)

# Keep the editable source scene readable without baking showcase offsets into
# any exported FBX.  The regeneration script always exports at world origin.
for obj in watchtower:
    obj.location.x -= 8.0
for obj in pine:
    obj.location.x -= 3.0
for obj in rock:
    obj.location.x += 2.0
armature.location.x += 7.0
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE_DIR / "DX_FantasyAssets.blend"))

objects_by_asset = {
    "SM_WatchTower_01": watchtower,
    "SM_Pine_01": pine,
    "SM_Rock_01": rock,
    "SK_StoneGolem_01": golem_parts,
}
manifest = {
    "units": "meters",
    "axisForward": "-Z",
    "axisUp": "Y",
    "leafBones": False,
    "textureSize": 1024,
    "assets": {},
}
for asset_id, objects in objects_by_asset.items():
    triangle_count = sum(len(obj.data.polygons) for obj in objects)
    manifest["assets"][asset_id] = {
        "triangles": triangle_count,
        "meshObjects": len(objects),
        "textures": [f"{asset_id}_{suffix}.png" for suffix in ("Albedo", "Normal", "Specular")],
    }
manifest["assets"]["SK_StoneGolem_01"].update({"bones": 7, "clips": {"Idle": 60, "Walk": 30}})
(SOURCE_DIR / "fantasy_assets.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
print("DX_FANTASY_ASSETS_COMPLETE " + json.dumps(manifest))
