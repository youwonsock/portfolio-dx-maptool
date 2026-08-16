"""Generate reusable DX_MapTool stress-test textures, meshes, and animation clips.

The outputs are deterministic and repository-owned. Execute this script with
Blender 4.3+ directly or through Blender MCP.
"""

from pathlib import Path
import json
import math

import bpy

try:
    import numpy as np
except ImportError:
    np = None


REPOSITORY_ROOT = Path(__file__).resolve().parents[3]
SOURCE_ROOT = Path(__file__).resolve().parent
TEXTURE_ROOT = SOURCE_ROOT / "Textures"
TEXTURE_ROOT.mkdir(parents=True, exist_ok=True)


def clear_scene():
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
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
        bpy.data.images,
    ):
        for datablock in list(datablocks):
            if datablock.users == 0:
                datablocks.remove(datablock)


def save_image(name, filename, width, height, pixels, colorspace):
    image = bpy.data.images.new(name, width=width, height=height, alpha=True)
    image.colorspace_settings.name = colorspace
    image.filepath_raw = str(TEXTURE_ROOT / filename)
    image.file_format = "PNG"
    flattened = pixels.astype(np.float32, copy=False).ravel() if np is not None else pixels
    image.pixels.foreach_set(flattened)
    image.update()
    image.save()
    return image


def create_test_textures():
    if np is None:
        raise RuntimeError("The bundled Blender NumPy module is required to generate test textures")

    textures = {}

    size = 512
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    u = x / float(size - 1)
    v = y / float(size - 1)
    uv_grid = np.empty((size, size, 4), dtype=np.float32)
    uv_grid[:, :, 0] = 0.08 + u * 0.72
    uv_grid[:, :, 1] = 0.08 + v * 0.72
    uv_grid[:, :, 2] = 0.16 + (1.0 - u) * 0.34
    uv_grid[:, :, 3] = 1.0
    grid = ((x.astype(np.int32) % 64) < 3) | ((y.astype(np.int32) % 64) < 3)
    uv_grid[grid, :3] = 0.92
    uv_grid[:12, :, :3] = (0.1, 1.0, 0.1)
    uv_grid[-12:, :, :3] = (0.1, 0.2, 1.0)
    uv_grid[:, :12, :3] = (1.0, 0.1, 0.1)
    uv_grid[:, -12:, :3] = (1.0, 0.85, 0.1)
    textures["uv_grid"] = save_image(
        "TEX_TEST_UVGrid_512", "TEX_TEST_UVGrid_512.png", size, size, uv_grid, "sRGB")

    width, height = 256, 128
    y, x = np.mgrid[0:height, 0:width].astype(np.float32)
    u = x / float(width - 1)
    v = y / float(height - 1)
    non_square = np.empty((height, width, 4), dtype=np.float32)
    non_square[:, :, 0] = 0.12 + u * 0.78
    non_square[:, :, 1] = 0.12 + v * 0.78
    non_square[:, :, 2] = 0.18 + (((x // 32 + y // 32) % 2) * 0.45)
    non_square[:, :, 3] = 1.0
    non_square[:8, :, :3] = (0.1, 1.0, 0.1)
    non_square[-8:, :, :3] = (0.1, 0.2, 1.0)
    non_square[:, :8, :3] = (1.0, 0.1, 0.1)
    non_square[:, -8:, :3] = (1.0, 0.85, 0.1)
    textures["non_square"] = save_image(
        "TEX_TEST_NonSquare_256x128", "TEX_TEST_NonSquare_256x128.png",
        width, height, non_square, "sRGB")

    normal = np.empty((height, width, 4), dtype=np.float32)
    normal_x = np.sin(u * math.tau * 3.0) * 0.22
    normal_y = np.cos(v * math.tau * 2.0) * 0.22
    normal_z = np.sqrt(np.clip(1.0 - normal_x * normal_x - normal_y * normal_y, 0.0, 1.0))
    normal[:, :, 0] = normal_x * 0.5 + 0.5
    normal[:, :, 1] = normal_y * 0.5 + 0.5
    normal[:, :, 2] = normal_z
    normal[:, :, 3] = 1.0
    textures["normal_rg"] = save_image(
        "TEX_TEST_NormalRG_256x128", "TEX_TEST_NormalRG_256x128.png",
        width, height, normal, "Non-Color")

    specular = np.empty((height, width, 4), dtype=np.float32)
    ramp = np.clip(0.04 + u * 0.78 + (((x // 32 + y // 32) % 2) * 0.12), 0.0, 1.0)
    specular[:, :, 0] = ramp
    specular[:, :, 1] = ramp
    specular[:, :, 2] = ramp
    specular[:, :, 3] = 1.0
    textures["specular_ramp"] = save_image(
        "TEX_TEST_SpecularRamp_256x128", "TEX_TEST_SpecularRamp_256x128.png",
        width, height, specular, "Non-Color")

    anim_size = 256
    y, x = np.mgrid[0:anim_size, 0:anim_size].astype(np.float32)
    u = x / float(anim_size - 1)
    v = y / float(anim_size - 1)
    rings = (np.sin((u + v) * math.tau * 8.0) * 0.5 + 0.5).astype(np.float32)
    anim_albedo = np.empty((anim_size, anim_size, 4), dtype=np.float32)
    anim_albedo[:, :, 0] = 0.10 + rings * 0.12
    anim_albedo[:, :, 1] = 0.32 + rings * 0.28
    anim_albedo[:, :, 2] = 0.52 + (1.0 - rings) * 0.30
    anim_albedo[:, :, 3] = 1.0
    textures["anim_albedo"] = save_image(
        "TEST_AnimRig4_01_Albedo", "TEST_AnimRig4_01_Albedo.png",
        anim_size, anim_size, anim_albedo, "sRGB")

    anim_normal = np.empty((anim_size, anim_size, 4), dtype=np.float32)
    anim_normal[:, :, 0] = 0.5 + np.sin(u * math.tau * 6.0) * 0.055
    anim_normal[:, :, 1] = 0.5 + np.cos(v * math.tau * 6.0) * 0.055
    anim_normal[:, :, 2] = 1.0
    anim_normal[:, :, 3] = 1.0
    textures["anim_normal"] = save_image(
        "TEST_AnimRig4_01_Normal", "TEST_AnimRig4_01_Normal.png",
        anim_size, anim_size, anim_normal, "Non-Color")

    anim_specular = np.empty((anim_size, anim_size, 4), dtype=np.float32)
    anim_spec = 0.15 + rings * 0.18
    anim_specular[:, :, 0] = anim_spec
    anim_specular[:, :, 1] = anim_spec
    anim_specular[:, :, 2] = anim_spec
    anim_specular[:, :, 3] = 1.0
    textures["anim_specular"] = save_image(
        "TEST_AnimRig4_01_Specular", "TEST_AnimRig4_01_Specular.png",
        anim_size, anim_size, anim_specular, "Non-Color")

    return textures


def create_material(name, albedo, normal, specular):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    shader = next(node for node in nodes if node.type == "BSDF_PRINCIPLED")

    albedo_node = nodes.new("ShaderNodeTexImage")
    albedo_node.image = albedo
    links.new(albedo_node.outputs["Color"], shader.inputs["Base Color"])

    normal_node = nodes.new("ShaderNodeTexImage")
    normal_node.image = normal
    normal_node.image.colorspace_settings.name = "Non-Color"
    normal_map = nodes.new("ShaderNodeNormalMap")
    normal_map.inputs["Strength"].default_value = 0.7
    links.new(normal_node.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])

    specular_node = nodes.new("ShaderNodeTexImage")
    specular_node.image = specular
    specular_node.image.colorspace_settings.name = "Non-Color"
    specular_input = "Specular IOR Level" if "Specular IOR Level" in shader.inputs else "Specular"
    links.new(specular_node.outputs["Color"], shader.inputs[specular_input])
    return material


def finish_mesh(obj, material, apply_transform=True, bevel=0.0):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    if apply_transform:
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if bevel > 0.0:
        modifier = obj.modifiers.new("TestBevel", "BEVEL")
        modifier.width = bevel
        modifier.segments = 1
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    modifier = obj.modifiers.new("TestTriangulate", "TRIANGULATE")
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    for polygon in obj.data.polygons:
        polygon.use_smooth = False
    obj.data.materials.append(material)
    obj.select_set(False)
    return obj


def create_static_fixture(material_warm, material_cool):
    objects = []

    bpy.ops.mesh.primitive_cube_add(location=(0.0, 0.0, 0.45), scale=(2.4, 1.4, 0.45))
    base = bpy.context.object
    base.name = "TEST_Static_Base"
    objects.append(finish_mesh(base, material_warm, bevel=0.12))

    bpy.ops.mesh.primitive_cone_add(vertices=7, radius1=1.1, radius2=0.12, depth=2.6,
                                    location=(-0.9, 0.1, 2.2))
    beacon = bpy.context.object
    beacon.name = "TEST_Static_Beacon"
    objects.append(finish_mesh(beacon, material_cool))

    bpy.ops.mesh.primitive_cylinder_add(vertices=9, radius=0.65, depth=2.2,
                                        location=(1.25, 0.15, 1.6), rotation=(0.18, 0.28, 0.1))
    rotor = bpy.context.object
    rotor.name = "TEST_Static_RotatedCylinder"
    objects.append(finish_mesh(rotor, material_warm))

    # This marker intentionally retains a non-uniform node transform. The
    # runtime converter must bake it into model-space vertices and normals.
    bpy.ops.mesh.primitive_cube_add(location=(1.7, -0.85, 2.8),
                                    rotation=(0.22, -0.35, 0.4), scale=(0.32, 0.72, 1.05))
    marker = bpy.context.object
    marker.name = "TEST_Static_NodeTransformMarker"
    objects.append(finish_mesh(marker, material_cool, apply_transform=False))
    return objects


def create_animation_rig(material):
    bpy.ops.object.armature_add(enter_editmode=True, location=(0.0, 0.0, 0.0))
    armature = bpy.context.object
    armature.name = "TEST_AnimRig4_01_Armature"
    armature.data.name = "TEST_AnimRig4_01_ArmatureData"
    root = armature.data.edit_bones[0]
    root.name = "Root"
    root.head = (0.0, 0.0, 0.0)
    root.tail = (0.0, 0.0, 1.0)

    parent = root
    bones = [root]
    for index, name in enumerate(("MidA", "MidB", "Tip"), start=1):
        bone = armature.data.edit_bones.new(name)
        bone.head = (0.0, 0.0, float(index))
        bone.tail = (0.0, 0.0, float(index + 1))
        bone.parent = parent
        bone.use_connect = True
        bones.append(bone)
        parent = bone
    bpy.ops.object.mode_set(mode="OBJECT")

    ring_radius = 0.42
    vertices = []
    for ring in range(5):
        z = float(ring)
        vertices.extend((
            (-ring_radius, -ring_radius, z),
            (ring_radius, -ring_radius, z),
            (ring_radius, ring_radius, z),
            (-ring_radius, ring_radius, z),
        ))
    faces = [(0, 3, 2, 1), (16, 17, 18, 19)]
    for ring in range(4):
        lower = ring * 4
        upper = (ring + 1) * 4
        faces.extend((
            (lower, lower + 1, upper + 1, upper),
            (lower + 1, lower + 2, upper + 2, upper + 1),
            (lower + 2, lower + 3, upper + 3, upper + 2),
            (lower + 3, lower, upper, upper + 3),
        ))

    mesh_data = bpy.data.meshes.new("TEST_AnimRig4_01_MeshData")
    mesh_data.from_pydata(vertices, [], faces)
    mesh_data.update()
    mesh = bpy.data.objects.new("TEST_AnimRig4_01_Mesh", mesh_data)
    bpy.context.collection.objects.link(mesh)
    uv_layer = mesh_data.uv_layers.new(name="UVMap")
    for loop in mesh_data.loops:
        vertex = mesh_data.vertices[loop.vertex_index].co
        angle = math.atan2(vertex.y, vertex.x) / math.tau + 0.5
        uv_layer.data[loop.index].uv = (angle, vertex.z * 0.25)
    finish_mesh(mesh, material)

    modifier = mesh.modifiers.new("Armature", "ARMATURE")
    modifier.object = armature
    groups = {name: mesh.vertex_groups.new(name=name) for name in ("Root", "MidA", "MidB", "Tip")}
    for vertex_index in range(0, 4):
        groups["Root"].add([vertex_index], 1.0, "REPLACE")
    for vertex_index in range(4, 8):
        groups["Root"].add([vertex_index], 0.6, "REPLACE")
        groups["MidA"].add([vertex_index], 0.4, "REPLACE")
    for vertex_index in range(8, 12):
        groups["Root"].add([vertex_index], 0.1, "REPLACE")
        groups["MidA"].add([vertex_index], 0.2, "REPLACE")
        groups["MidB"].add([vertex_index], 0.3, "REPLACE")
        groups["Tip"].add([vertex_index], 0.4, "REPLACE")
    for vertex_index in range(12, 16):
        groups["MidB"].add([vertex_index], 0.4, "REPLACE")
        groups["Tip"].add([vertex_index], 0.6, "REPLACE")
    for vertex_index in range(16, 20):
        groups["Tip"].add([vertex_index], 1.0, "REPLACE")
    mesh.parent = armature

    armature.animation_data_create()
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode="POSE")
    for pose_bone in armature.pose.bones:
        pose_bone.rotation_mode = "XYZ"

    def reset_pose():
        for pose_bone in armature.pose.bones:
            pose_bone.location = (0.0, 0.0, 0.0)
            pose_bone.rotation_euler = (0.0, 0.0, 0.0)
            pose_bone.scale = (1.0, 1.0, 1.0)

    idle = bpy.data.actions.new("Idle")
    armature.animation_data.action = idle
    reset_pose()
    for frame, sway in ((1, -0.08), (30, 0.08), (60, -0.08)):
        armature.pose.bones["MidA"].rotation_euler = (0.0, sway, 0.0)
        armature.pose.bones["MidA"].keyframe_insert("rotation_euler", frame=frame)
        armature.pose.bones["MidB"].rotation_euler = (sway * -0.7, 0.0, 0.0)
        armature.pose.bones["MidB"].keyframe_insert("rotation_euler", frame=frame)
        armature.pose.bones["Tip"].rotation_euler = (0.0, sway * 1.25, 0.0)
        armature.pose.bones["Tip"].keyframe_insert("rotation_euler", frame=frame)
    idle.frame_range = (1, 60)

    bend = bpy.data.actions.new("Bend")
    armature.animation_data.action = bend
    reset_pose()
    for frame, amount in ((1, 0.0), (15, 0.38), (30, -0.28), (45, 0.0)):
        for name, factor in (("MidA", 1.0), ("MidB", 0.75), ("Tip", 0.55)):
            armature.pose.bones[name].rotation_euler = (amount * factor, amount * 0.35, 0.0)
            armature.pose.bones[name].keyframe_insert("rotation_euler", frame=frame)
    bend.frame_range = (1, 45)

    root_motion = bpy.data.actions.new("RootMotion")
    armature.animation_data.action = root_motion
    reset_pose()
    for frame, x_position, yaw in ((1, -1.0, -0.18), (15, 0.0, 0.18), (30, 1.0, -0.18)):
        armature.pose.bones["Root"].location = (x_position, 0.0, 0.0)
        armature.pose.bones["Root"].rotation_euler = (0.0, 0.0, yaw)
        armature.pose.bones["Root"].keyframe_insert("location", frame=frame)
        armature.pose.bones["Root"].keyframe_insert("rotation_euler", frame=frame)
    root_motion.frame_range = (1, 30)

    bpy.ops.object.mode_set(mode="OBJECT")
    return armature, mesh, {"Idle": idle, "Bend": bend, "RootMotion": root_motion}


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
        path_mode="RELATIVE",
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


clear_scene()
scene = bpy.context.scene
scene.unit_settings.system = "METRIC"
scene.unit_settings.scale_length = 1.0
scene.render.fps = 30
scene.render.fps_base = 1.0

textures = create_test_textures()
warm_material = create_material(
    "MAT_TEST_Static_Warm", textures["non_square"], textures["normal_rg"], textures["specular_ramp"])
cool_material = create_material(
    "MAT_TEST_Static_Cool", textures["uv_grid"], textures["normal_rg"], textures["specular_ramp"])
anim_material = create_material(
    "MAT_TEST_AnimRig4", textures["anim_albedo"], textures["anim_normal"], textures["anim_specular"])

static_objects = create_static_fixture(warm_material, cool_material)
armature, animated_mesh, actions = create_animation_rig(anim_material)

export_fbx(SOURCE_ROOT / "TEST_StaticMaterials_01.fbx", static_objects)
armature.animation_data.action = None
export_fbx(SOURCE_ROOT / "TEST_AnimRig4_01_Mesh.fbx", [armature, animated_mesh])
for clip_name, action in actions.items():
    armature.animation_data.action = action
    scene.frame_start = 1
    scene.frame_end = int(action.frame_range[1])
    export_fbx(SOURCE_ROOT / f"TEST_AnimRig4_01_{clip_name}.fbx", [armature, animated_mesh], bake_anim=True)

# Arrange the editable source scene after export without changing FBX data.
for obj in static_objects:
    obj.location.x -= 4.5
armature.location.x += 4.5
armature.animation_data.action = actions["Idle"]
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE_ROOT / "DX_TestAssets.blend"))

manifest = {
    "units": "meters",
    "axisForward": "-Z",
    "axisUp": "Y",
    "leafBones": False,
    "textures": {
        "TEX_TEST_UVGrid_512": {"size": [512, 512], "usage": "BC7 sRGB"},
        "TEX_TEST_NonSquare_256x128": {"size": [256, 128], "usage": "BC7 sRGB"},
        "TEX_TEST_NormalRG_256x128": {"size": [256, 128], "usage": "BC5"},
        "TEX_TEST_SpecularRamp_256x128": {"size": [256, 128], "usage": "BC4"},
    },
    "models": {
        "TEST_StaticMaterials_01": {
            "meshObjects": len(static_objects),
            "materials": 2,
            "containsUnappliedNodeTransform": True,
            "triangles": sum(len(obj.data.polygons) for obj in static_objects),
        },
        "TEST_AnimRig4_01": {
            "bones": ["Root", "MidA", "MidB", "Tip"],
            "maximumVertexInfluences": 4,
            "triangles": len(animated_mesh.data.polygons),
            "clips": {name: int(action.frame_range[1]) for name, action in actions.items()},
        },
    },
}
(SOURCE_ROOT / "test_assets.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
print("DX_TEST_ASSETS_COMPLETE " + json.dumps(manifest))
