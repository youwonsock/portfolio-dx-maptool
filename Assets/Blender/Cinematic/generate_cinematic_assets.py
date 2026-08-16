"""Build the high-detail DX_MapTool fantasy asset set inside Blender.

This script is intended to be executed through Blender MCP.  It consumes the
2K CC0 PBR sources previously imported through the Blender MCP Poly Haven
integration and produces editable .blend sources plus reproducible FBX files.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import json
import math
import random

import bpy
from mathutils import Vector

try:
    import numpy as np
except ImportError as exc:  # Blender ships NumPy; make failures explicit.
    raise RuntimeError("NumPy is required to generate the rune texture set") from exc


ROOT = Path(__file__).resolve().parents[3]
SOURCE_DIR = ROOT / "Assets" / "Blender" / "Cinematic"
TEXTURE_DIR = SOURCE_DIR / "Textures" / "Models"
EXPORT_DIR = ROOT / "Assets" / "Export" / "Cinematic"
PREVIEW_DIR = ROOT / "Docs" / "Images" / "Assets"
for directory in (SOURCE_DIR, TEXTURE_DIR, EXPORT_DIR, PREVIEW_DIR):
    directory.mkdir(parents=True, exist_ok=True)

RNG = random.Random(0xD1CE2026)


def clear_scene() -> None:
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for collection in (
        bpy.data.meshes,
        bpy.data.curves,
        bpy.data.armatures,
        bpy.data.materials,
        bpy.data.cameras,
        bpy.data.lights,
        bpy.data.actions,
    ):
        for block in list(collection):
            if block.users == 0:
                collection.remove(block)


def load_image(path: Path, colorspace: str):
    if not path.is_file():
        raise RuntimeError(f"Required PBR image does not exist: {path}")
    image = bpy.data.images.load(str(path), check_existing=True)
    image.colorspace_settings.name = colorspace
    return image


def create_pbr_material(name: str, metallic: float = 0.0, roughness: float = 0.48):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    for node in list(nodes):
        nodes.remove(node)

    output = nodes.new("ShaderNodeOutputMaterial")
    shader = nodes.new("ShaderNodeBsdfPrincipled")
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    links.new(shader.outputs["BSDF"], output.inputs["Surface"])

    albedo = nodes.new("ShaderNodeTexImage")
    albedo.name = f"{name}_Albedo"
    albedo.image = load_image(TEXTURE_DIR / f"{name}_Albedo.png", "sRGB")
    links.new(albedo.outputs["Color"], shader.inputs["Base Color"])

    normal = nodes.new("ShaderNodeTexImage")
    normal.name = f"{name}_Normal"
    normal.image = load_image(TEXTURE_DIR / f"{name}_Normal.png", "Non-Color")
    normal_map = nodes.new("ShaderNodeNormalMap")
    normal_map.inputs["Strength"].default_value = 0.92
    links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])

    specular = nodes.new("ShaderNodeTexImage")
    specular.name = f"{name}_Specular"
    specular.image = load_image(TEXTURE_DIR / f"{name}_Specular.png", "Non-Color")
    specular_input = "Specular IOR Level" if "Specular IOR Level" in shader.inputs else "Specular"
    links.new(specular.outputs["Color"], shader.inputs[specular_input])
    return material


def create_rune_texture_set() -> None:
    size = 2048
    paths = [TEXTURE_DIR / f"MAT_HQ_Rune_{suffix}.png" for suffix in ("Albedo", "Normal", "Specular")]
    if all(path.is_file() for path in paths):
        return

    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    u = x / float(size - 1)
    v = y / float(size - 1)
    cx = u - 0.5
    cy = v - 0.5
    radius = np.sqrt(cx * cx + cy * cy)
    angle = np.arctan2(cy, cx)
    rings = np.exp(-np.square((np.mod(radius * 16.0, 1.0) - 0.5) / 0.075))
    spokes = np.exp(-np.square(np.sin(angle * 6.0) / 0.12)) * (radius > 0.16)
    glyph = np.clip(rings * 0.72 + spokes * 0.58, 0.0, 1.0)
    glyph *= np.clip(1.0 - radius * 1.45, 0.0, 1.0)
    stone_noise = 0.5 + 0.5 * np.sin(u * math.tau * 31.0) * np.sin(v * math.tau * 27.0)

    albedo = np.empty((size, size, 4), dtype=np.float32)
    albedo[:, :, 0] = 0.025 + stone_noise * 0.035 + glyph * 0.01
    albedo[:, :, 1] = 0.09 + stone_noise * 0.055 + glyph * 0.72
    albedo[:, :, 2] = 0.12 + stone_noise * 0.07 + glyph * 0.92
    albedo[:, :, 3] = 1.0

    grad_y, grad_x = np.gradient(glyph)
    nx = -grad_x * 9.0
    ny = grad_y * 9.0
    nz = np.ones_like(nx)
    length = np.sqrt(nx * nx + ny * ny + nz * nz)
    normal = np.empty_like(albedo)
    normal[:, :, 0] = nx / length * 0.5 + 0.5
    normal[:, :, 1] = ny / length * 0.5 + 0.5
    normal[:, :, 2] = nz / length * 0.5 + 0.5
    normal[:, :, 3] = 1.0

    specular = np.empty_like(albedo)
    spec = 0.18 + glyph * 0.78
    specular[:, :, :3] = spec[:, :, None]
    specular[:, :, 3] = 1.0

    for suffix, pixels, colorspace in (
        ("Albedo", albedo, "sRGB"),
        ("Normal", normal, "Non-Color"),
        ("Specular", specular, "Non-Color"),
    ):
        image = bpy.data.images.new(f"MAT_HQ_Rune_{suffix}", size, size, alpha=True)
        image.colorspace_settings.name = colorspace
        image.filepath_raw = str(TEXTURE_DIR / f"MAT_HQ_Rune_{suffix}.png")
        image.file_format = "PNG"
        image.pixels.foreach_set(pixels.ravel())
        image.save()
        bpy.data.images.remove(image)


def assign_material(obj, material) -> None:
    if len(obj.data.materials) == 0:
        obj.data.materials.append(material)
    else:
        obj.data.materials[0] = material


def ensure_uv(obj, tile: float = 1.0) -> None:
    if not obj.data.uv_layers:
        layer = obj.data.uv_layers.new(name="UVMap")
        for loop in obj.data.loops:
            co = obj.data.vertices[loop.vertex_index].co
            layer.data[loop.index].uv = (co.x * 0.18 + co.y * 0.13, co.z * 0.18 + co.y * 0.11)
    layer = obj.data.uv_layers.active
    for datum in layer.data:
        datum.uv *= tile


def finalize_mesh(obj, material, *, bevel: float = 0.0, segments: int = 2,
                  smooth: bool = True, tile: float = 1.0):
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if bevel > 0.0:
        modifier = obj.modifiers.new("HQ_Bevel", "BEVEL")
        modifier.width = bevel
        modifier.segments = segments
        modifier.limit_method = "ANGLE"
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    for polygon in obj.data.polygons:
        polygon.use_smooth = smooth
    ensure_uv(obj, tile)
    assign_material(obj, material)
    obj.select_set(False)
    return obj


def add_box(name, location, scale, material, *, rotation=(0.0, 0.0, 0.0),
            bevel=0.06, segments=2, tile=1.0):
    bpy.ops.mesh.primitive_cube_add(size=2.0, location=location, rotation=rotation, scale=scale)
    obj = bpy.context.object
    obj.name = name
    return finalize_mesh(obj, material, bevel=bevel, segments=segments, smooth=True, tile=tile)


def add_cylinder(name, location, radius, depth, material, *, vertices=24,
                 rotation=(0.0, 0.0, 0.0), bevel=0.04, tile=1.0):
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius, depth=depth,
                                       end_fill_type="NGON", location=location, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return finalize_mesh(obj, material, bevel=bevel, segments=2, smooth=True, tile=tile)


def add_cylinder_between(name, start, end, radius, material, *, vertices=20, bevel=0.035, tile=1.0):
    start_v = Vector(start)
    end_v = Vector(end)
    direction = end_v - start_v
    midpoint = (start_v + end_v) * 0.5
    rotation = direction.to_track_quat("Z", "Y").to_euler()
    return add_cylinder(name, midpoint, radius, direction.length, material, vertices=vertices,
                        rotation=rotation, bevel=bevel, tile=tile)


def add_ico(name, location, scale, material, *, subdivisions=3, distortion=0.0, tile=1.0):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=subdivisions, radius=1.0, location=location)
    obj = bpy.context.object
    obj.name = name
    for vertex in obj.data.vertices:
        co = vertex.co
        noise = math.sin(co.x * 9.1 + co.y * 5.3) * math.sin(co.z * 7.7 - co.x * 3.4)
        vertex.co *= 1.0 + distortion * noise
    obj.scale = scale
    return finalize_mesh(obj, material, smooth=True, tile=tile)


def add_torus(name, location, major_radius, minor_radius, material, *, rotation=(0.0, 0.0, 0.0), tile=1.0):
    bpy.ops.mesh.primitive_torus_add(major_radius=major_radius, minor_radius=minor_radius,
                                    major_segments=40, minor_segments=10,
                                    location=location, rotation=rotation)
    obj = bpy.context.object
    obj.name = name
    return finalize_mesh(obj, material, smooth=True, tile=tile)


def join_meshes(name: str, objects: list):
    objects = [obj for obj in objects if obj and obj.name in bpy.data.objects]
    if not objects:
        raise RuntimeError(f"No objects supplied for {name}")
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.object.join()
    result = bpy.context.object
    result.name = name
    result.select_set(False)
    return result


def build_watchtower(materials):
    stone = materials["stone"]
    wood = materials["wood"]
    metal = materials["metal"]
    stone_parts = []
    wood_parts = []
    metal_parts = []

    stone_parts.append(add_cylinder("Tower_Foundation", (0, 0, 0.45), 4.55, 0.9, stone,
                                    vertices=40, bevel=0.12, tile=2.5))
    stone_parts.append(add_cylinder("Tower_Core", (0, 0, 5.7), 3.35, 10.5, stone,
                                    vertices=40, bevel=0.08, tile=5.0))
    stone_parts.append(add_torus("Tower_BaseBand", (0, 0, 1.0), 3.45, 0.22, stone, tile=2.0))
    stone_parts.append(add_torus("Tower_TopBand", (0, 0, 10.65), 3.55, 0.24, stone, tile=2.0))

    for level in range(11):
        columns = 24
        z = 1.25 + level * 0.82
        offset = (math.pi / columns) if level % 2 else 0.0
        for column in range(columns):
            angle = math.tau * column / columns + offset
            radius = 3.43 + RNG.uniform(-0.035, 0.035)
            stone_parts.append(add_box(
                f"Tower_Brick_{level:02d}_{column:02d}",
                (math.cos(angle) * radius, math.sin(angle) * radius, z),
                (0.48, 0.32, 0.34), stone,
                rotation=(0.0, 0.0, angle + math.pi * 0.5),
                bevel=0.045, segments=2, tile=1.2))

    for index in range(8):
        angle = math.tau * index / 8.0
        radial = Vector((math.cos(angle), math.sin(angle), 0.0))
        tangent = Vector((-math.sin(angle), math.cos(angle), 0.0))
        center = radial * 3.85
        stone_parts.append(add_box(
            f"Tower_Buttress_{index}", (center.x, center.y, 3.25), (0.55, 0.85, 3.0), stone,
            rotation=(0.0, -0.08, angle), bevel=0.09, segments=3, tile=2.0))
        for step in range(3):
            p = center + radial * (0.65 + step * 0.34)
            stone_parts.append(add_box(
                f"Tower_ButtressStep_{index}_{step}", (p.x, p.y, 0.75 + step * 0.52),
                (0.55 + step * 0.1, 0.62, 0.38), stone,
                rotation=(0.0, 0.0, angle), bevel=0.06, tile=1.2))

        rail_center = radial * 4.0
        wood_parts.append(add_cylinder_between(
            f"Tower_RailPost_{index}", (rail_center.x, rail_center.y, 10.9),
            (rail_center.x, rail_center.y, 12.15), 0.13, wood, vertices=16, tile=1.5))
        next_angle = math.tau * (index + 1) / 8.0
        next_center = Vector((math.cos(next_angle) * 4.0, math.sin(next_angle) * 4.0, 0.0))
        wood_parts.append(add_cylinder_between(
            f"Tower_RailTop_{index}", (rail_center.x, rail_center.y, 11.9),
            (next_center.x, next_center.y, 11.9), 0.11, wood, vertices=16, tile=2.0))

        window_center = radial * 3.66
        for side in (-1.0, 1.0):
            p = window_center + tangent * side * 0.48
            metal_parts.append(add_cylinder_between(
                f"Tower_WindowFrame_{index}_{side:+.0f}",
                (p.x, p.y, 5.25), (p.x, p.y, 7.0), 0.095, metal, vertices=14, tile=1.2))
        metal_parts.append(add_torus(
            f"Tower_WindowArch_{index}", (window_center.x, window_center.y, 6.92),
            0.52, 0.095, metal, rotation=(math.pi * 0.5, angle, 0.0), tile=1.0))

    stone_parts.append(add_cylinder("Tower_Balcony", (0, 0, 10.95), 4.45, 0.46, stone,
                                    vertices=40, bevel=0.09, tile=2.4))
    for index in range(16):
        angle = math.tau * index / 16.0
        center = Vector((math.cos(angle) * 3.82, math.sin(angle) * 3.82, 11.45))
        stone_parts.append(add_box(f"Tower_Crenel_{index}", center, (0.34, 0.5, 0.52), stone,
                                   rotation=(0.0, 0.0, angle), bevel=0.06, tile=1.0))

    bpy.ops.mesh.primitive_cone_add(vertices=48, radius1=4.65, radius2=0.48, depth=4.6,
                                   location=(0, 0, 14.0))
    roof = bpy.context.object
    roof.name = "Tower_Roof"
    wood_parts.append(finalize_mesh(roof, wood, bevel=0.045, segments=2, smooth=True, tile=3.5))
    for ring, z in ((3.65, 12.25), (2.55, 13.35), (1.35, 14.65)):
        metal_parts.append(add_torus(f"Tower_RoofBand_{z}", (0, 0, z), ring, 0.09, metal, tile=1.5))
    metal_parts.append(add_cylinder("Tower_Spire", (0, 0, 17.05), 0.12, 2.2, metal,
                                    vertices=18, bevel=0.025, tile=1.0))
    metal_parts.append(add_ico("Tower_Crystal", (0, 0, 18.2), (0.55, 0.55, 1.05),
                               materials["rune"], subdivisions=3, distortion=0.06, tile=1.0))

    return [
        join_meshes("SM_WatchTower_01_Stone", stone_parts),
        join_meshes("SM_WatchTower_01_Timber", wood_parts),
        join_meshes("SM_WatchTower_01_Metal", metal_parts),
    ]


def build_pine(materials):
    bark = materials["bark"]
    foliage = materials["foliage"]
    bark_parts = []
    foliage_parts = []
    bark_parts.append(add_cylinder("Pine_Trunk", (0, 0, 4.0), 0.58, 8.0, bark,
                                   vertices=28, bevel=0.05, tile=4.0))
    for level in range(7):
        z = 1.0 + level * 1.0
        bark_parts.append(add_torus(f"Pine_BarkRing_{level}", (0, 0, z),
                                    0.57 - level * 0.025, 0.055, bark, tile=1.0))
    for level in range(9):
        z = 2.0 + level * 0.72
        branch_radius = 3.2 - level * 0.25
        branches = 6 if level < 5 else 5
        for branch in range(branches):
            angle = math.tau * branch / branches + level * 0.61
            start = Vector((0, 0, z))
            end = Vector((math.cos(angle) * branch_radius, math.sin(angle) * branch_radius,
                          z + 0.16 + level * 0.04))
            bark_parts.append(add_cylinder_between(
                f"Pine_Branch_{level}_{branch}", start, end, 0.11 + (8 - level) * 0.008,
                bark, vertices=14, bevel=0.025, tile=2.0))
            for segment in range(3):
                factor = 0.38 + segment * 0.28
                center = start.lerp(end, factor)
                center.z += 0.18 + segment * 0.08
                scale = (1.32 - level * 0.065, 0.44 - level * 0.018, 0.42 - level * 0.014)
                needles = add_ico(
                    f"Pine_Needles_{level}_{branch}_{segment}", center, scale, foliage,
                    subdivisions=2, distortion=0.12, tile=1.5)
                needles.rotation_euler = (RNG.uniform(-0.16, 0.10), RNG.uniform(-0.08, 0.08), angle)
                foliage_parts.append(needles)
    for crown_index, (z, radius) in enumerate(((7.7, 1.15), (8.35, 0.88), (8.9, 0.58))):
        foliage_parts.append(add_ico(
            f"Pine_Crown_{crown_index}", (0, 0, z), (radius, radius, 0.92), foliage,
            subdivisions=3, distortion=0.10, tile=1.5))
    return [join_meshes("SM_Pine_01_Bark", bark_parts),
            join_meshes("SM_Pine_01_Foliage", foliage_parts)]


def build_rock(material):
    pieces = []
    specs = (
        ((0.0, 0.0, 1.2), (2.2, 1.7, 1.4), 0.19),
        ((1.55, 0.35, 0.8), (1.35, 1.15, 0.9), 0.17),
        ((-1.4, -0.25, 0.72), (1.25, 1.4, 0.82), 0.21),
        ((0.15, -1.3, 0.58), (1.1, 0.9, 0.65), 0.16),
        ((-0.35, 1.25, 0.5), (0.85, 1.05, 0.58), 0.18),
    )
    for index, (location, scale, distortion) in enumerate(specs):
        obj = add_ico(f"Rock_Fragment_{index}", location, scale, material,
                      subdivisions=4, distortion=distortion, tile=2.0)
        obj.rotation_euler = (RNG.uniform(-0.25, 0.25), RNG.uniform(-0.25, 0.25),
                              RNG.uniform(-math.pi, math.pi))
        pieces.append(obj)
    return [join_meshes("SM_Rock_01_Fractured", pieces)]


@dataclass
class GolemPart:
    obj: object
    bone: str
    material_key: str


def create_golem_armature():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0, 0, 0))
    armature = bpy.context.object
    armature.name = "SK_StoneGolem_01_Armature"
    armature.data.name = "SK_StoneGolem_01_ArmatureData"
    root = armature.data.edit_bones[0]
    root.name = "Root"
    root.head = (0, 0, 0)
    root.tail = (0, 0, 0.9)

    def bone(name, head, tail, parent):
        item = armature.data.edit_bones.new(name)
        item.head = head
        item.tail = tail
        item.parent = parent
        item.use_connect = False
        return item

    pelvis = bone("Pelvis", (0, 0, 0.9), (0, 0, 2.15), root)
    spine1 = bone("Spine1", (0, 0, 2.15), (0, 0, 3.25), pelvis)
    spine2 = bone("Spine2", (0, 0, 3.25), (0, 0, 4.45), spine1)
    neck = bone("Neck", (0, 0, 4.45), (0, 0, 5.0), spine2)
    bone("Head", (0, 0, 5.0), (0, 0, 6.0), neck)
    for side, sign in (("L", -1.0), ("R", 1.0)):
        upper = bone(f"UpperArm.{side}", (0.68 * sign, 0, 4.12), (1.72 * sign, 0, 3.78), spine2)
        lower = bone(f"LowerArm.{side}", (1.72 * sign, 0, 3.78), (2.72 * sign, 0, 3.32), upper)
        bone(f"Hand.{side}", (2.72 * sign, 0, 3.32), (3.35 * sign, -0.06, 3.12), lower)
        thigh = bone(f"Thigh.{side}", (0.48 * sign, 0, 2.0), (0.58 * sign, 0, 1.15), pelvis)
        shin = bone(f"Shin.{side}", (0.58 * sign, 0, 1.15), (0.62 * sign, 0, 0.35), thigh)
        bone(f"Foot.{side}", (0.62 * sign, 0, 0.35), (0.62 * sign, -0.78, 0.18), shin)
    bpy.ops.object.mode_set(mode="OBJECT")
    armature.show_in_front = True
    return armature


def bind_rigid(obj, armature, bone_name: str) -> None:
    group = obj.vertex_groups.new(name=bone_name)
    group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
    modifier = obj.modifiers.new("Armature", "ARMATURE")
    modifier.object = armature
    obj.parent = armature
    obj.matrix_parent_inverse = armature.matrix_world.inverted()


def build_golem(materials):
    armature = create_golem_armature()
    parts: list[GolemPart] = []

    def box(name, location, scale, bone, key="stone", rotation=(0, 0, 0), bevel=0.12):
        obj = add_box(name, location, scale, materials[key], rotation=rotation,
                      bevel=bevel, segments=3, tile=1.8)
        parts.append(GolemPart(obj, bone, key))
        return obj

    def ico(name, location, scale, bone, key="stone", subdivisions=4, distortion=0.07):
        obj = add_ico(name, location, scale, materials[key], subdivisions=subdivisions,
                      distortion=distortion, tile=1.8)
        parts.append(GolemPart(obj, bone, key))
        return obj

    ico("Golem_Pelvis", (0, 0, 2.05), (1.05, 0.78, 0.62), "Pelvis")
    box("Golem_WaistRune", (0, -0.74, 2.35), (0.58, 0.10, 0.28), "Pelvis", "rune", bevel=0.06)
    ico("Golem_Abdomen", (0, 0, 2.9), (0.88, 0.66, 0.82), "Spine1")
    ico("Golem_Chest", (0, 0, 3.9), (1.46, 0.86, 1.06), "Spine2", distortion=0.055)
    box("Golem_ChestPlate", (0, -0.82, 4.0), (0.86, 0.11, 0.54), "Spine2", "rune", bevel=0.08)
    add_torus_obj = add_torus("Golem_ChestRing", (0, -0.91, 4.0), 0.63, 0.08,
                              materials["metal"], rotation=(math.pi * 0.5, 0, 0), tile=1.0)
    parts.append(GolemPart(add_torus_obj, "Spine2", "metal"))
    ico("Golem_Neck", (0, 0, 4.75), (0.48, 0.46, 0.45), "Neck", "metal", subdivisions=2)
    ico("Golem_Head", (0, -0.03, 5.45), (0.72, 0.68, 0.72), "Head", distortion=0.06)
    box("Golem_FaceRune", (0, -0.67, 5.43), (0.42, 0.10, 0.30), "Head", "rune", bevel=0.07)
    for side, sign in (("L", -1.0), ("R", 1.0)):
        box(f"Golem_Brow.{side}", (0.27 * sign, -0.69, 5.67), (0.26, 0.10, 0.08),
            "Head", "metal", rotation=(0, 0, -0.18 * sign), bevel=0.035)
        ico(f"Golem_Shoulder.{side}", (1.18 * sign, 0, 4.2), (0.72, 0.78, 0.70),
            f"UpperArm.{side}", subdivisions=3)
        box(f"Golem_Pauldron.{side}", (1.31 * sign, 0, 4.55), (0.72, 0.78, 0.22),
            f"UpperArm.{side}", "metal", rotation=(0.0, 0.12 * sign, 0.08 * sign), bevel=0.10)
        ico(f"Golem_UpperArm.{side}", (1.72 * sign, 0, 3.78), (0.60, 0.58, 0.82),
            f"UpperArm.{side}", subdivisions=3)
        box(f"Golem_ArmRune.{side}", (1.76 * sign, -0.55, 3.83), (0.28, 0.08, 0.44),
            f"UpperArm.{side}", "rune", bevel=0.055)
        ico(f"Golem_Elbow.{side}", (2.23 * sign, 0, 3.54), (0.48, 0.50, 0.48),
            f"LowerArm.{side}", "metal", subdivisions=2)
        ico(f"Golem_LowerArm.{side}", (2.70 * sign, 0, 3.30), (0.55, 0.56, 0.75),
            f"LowerArm.{side}", subdivisions=3)
        ico(f"Golem_Hand.{side}", (3.25 * sign, -0.03, 3.08), (0.68, 0.62, 0.52),
            f"Hand.{side}", subdivisions=3)
        for finger in range(3):
            box(f"Golem_Finger.{side}.{finger}",
                (3.43 * sign, -0.42 + finger * 0.38, 2.86), (0.16, 0.14, 0.25),
                f"Hand.{side}", "stone", rotation=(0, 0.0, 0.05 * sign), bevel=0.055)

        ico(f"Golem_Thigh.{side}", (0.55 * sign, 0, 1.48), (0.64, 0.68, 0.84),
            f"Thigh.{side}", subdivisions=3)
        box(f"Golem_ThighRune.{side}", (0.55 * sign, -0.62, 1.52), (0.28, 0.09, 0.37),
            f"Thigh.{side}", "rune", bevel=0.055)
        ico(f"Golem_Knee.{side}", (0.61 * sign, -0.03, 0.92), (0.52, 0.56, 0.48),
            f"Shin.{side}", "metal", subdivisions=2)
        ico(f"Golem_Shin.{side}", (0.62 * sign, 0.02, 0.56), (0.58, 0.64, 0.72),
            f"Shin.{side}", subdivisions=3)
        box(f"Golem_Foot.{side}", (0.62 * sign, -0.36, 0.18), (0.66, 0.96, 0.30),
            f"Foot.{side}", bevel=0.13)
        box(f"Golem_ToeMetal.{side}", (0.62 * sign, -1.18, 0.20), (0.62, 0.20, 0.16),
            f"Foot.{side}", "metal", bevel=0.06)

    for part in parts:
        bind_rigid(part.obj, armature, part.bone)

    grouped = []
    for key, output_name in (("stone", "SK_StoneGolem_01_Stone"),
                             ("metal", "SK_StoneGolem_01_Metal"),
                             ("rune", "SK_StoneGolem_01_Runes")):
        grouped.append(join_meshes(output_name, [part.obj for part in parts if part.material_key == key]))
    return armature, grouped


def reset_pose(armature):
    for pose_bone in armature.pose.bones:
        pose_bone.rotation_mode = "XYZ"
        pose_bone.rotation_euler = (0.0, 0.0, 0.0)
        pose_bone.location = (0.0, 0.0, 0.0)
        pose_bone.scale = (1.0, 1.0, 1.0)


def key_pose(armature, frame: int, rotations=None, locations=None):
    rotations = rotations or {}
    locations = locations or {}
    for bone_name, rotation in rotations.items():
        bone = armature.pose.bones[bone_name]
        bone.rotation_euler = rotation
        bone.keyframe_insert("rotation_euler", frame=frame)
    for bone_name, location in locations.items():
        bone = armature.pose.bones[bone_name]
        bone.location = location
        bone.keyframe_insert("location", frame=frame)


def build_golem_actions(armature):
    armature.animation_data_create()
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode="POSE")
    reset_pose(armature)

    idle = bpy.data.actions.new("Idle")
    armature.animation_data.action = idle
    for frame, sway, breathe in ((1, -0.035, 0.0), (23, 0.018, 0.025),
                                 (46, 0.04, 0.0), (68, -0.018, -0.018), (90, -0.035, 0.0)):
        key_pose(armature, frame, {
            "Spine1": (breathe, sway * 0.35, 0.0),
            "Spine2": (-breathe * 0.55, sway, 0.0),
            "Head": (0.0, -sway * 0.65, sway * 0.25),
            "UpperArm.L": (0.0, -0.10 + sway, -0.06),
            "UpperArm.R": (0.0, 0.10 - sway, 0.06),
        }, {"Root": (0.0, 0.0, breathe * 0.25)})

    walk = bpy.data.actions.new("Walk")
    armature.animation_data.action = walk
    reset_pose(armature)
    for frame, swing, lift in ((1, 0.58, 0.0), (16, 0.0, 0.12), (31, -0.58, 0.0),
                               (46, 0.0, 0.12), (61, 0.58, 0.0)):
        key_pose(armature, frame, {
            "Thigh.L": (swing, 0.0, 0.03), "Thigh.R": (-swing, 0.0, -0.03),
            "Shin.L": (-max(0.0, -swing) * 0.72, 0.0, 0.0),
            "Shin.R": (-max(0.0, swing) * 0.72, 0.0, 0.0),
            "UpperArm.L": (-swing * 0.58, -0.08, -0.05),
            "UpperArm.R": (swing * 0.58, 0.08, 0.05),
            "LowerArm.L": (-0.18 - abs(swing) * 0.15, 0.0, 0.0),
            "LowerArm.R": (-0.18 - abs(swing) * 0.15, 0.0, 0.0),
            "Spine2": (0.0, 0.0, -swing * 0.08),
        }, {"Root": (0.0, 0.0, lift)})

    attack = bpy.data.actions.new("Attack")
    armature.animation_data.action = attack
    reset_pose(armature)
    attack_poses = (
        (1, 0.0, 0.0, 0.0),
        (12, -0.72, 0.28, -0.24),
        (24, 1.02, -0.46, 0.38),
        (34, 0.30, -0.18, 0.14),
        (45, 0.0, 0.0, 0.0),
    )
    for frame, arm, torso, root_y in attack_poses:
        key_pose(armature, frame, {
            "Spine1": (torso * 0.32, 0.0, torso * 0.35),
            "Spine2": (torso * 0.65, 0.0, torso),
            "UpperArm.L": (arm, -0.32, -0.55),
            "UpperArm.R": (arm, 0.32, 0.55),
            "LowerArm.L": (-abs(arm) * 0.78, 0.0, 0.0),
            "LowerArm.R": (-abs(arm) * 0.78, 0.0, 0.0),
            "Head": (-torso * 0.25, 0.0, -torso * 0.30),
        }, {"Root": (0.0, root_y, max(0.0, torso) * 0.10)})

    for action in (idle, walk, attack):
        for fcurve in getattr(action, "fcurves", ()):
            for point in fcurve.keyframe_points:
                point.interpolation = "BEZIER"
    bpy.ops.object.mode_set(mode="OBJECT")
    return {"Idle": (idle, 1, 90), "Walk": (walk, 1, 61), "Attack": (attack, 1, 45)}


def export_fbx(path: Path, objects: list, *, bake_anim=False):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.export_scene.fbx(
        filepath=str(path), use_selection=True, object_types={"ARMATURE", "MESH"},
        apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
        axis_forward="-Z", axis_up="Y", use_mesh_modifiers=True, use_triangles=True,
        add_leaf_bones=False, path_mode="COPY", embed_textures=False,
        bake_anim=bake_anim, bake_anim_use_all_bones=True,
        bake_anim_use_nla_strips=False, bake_anim_use_all_actions=False,
        bake_anim_force_startend_keying=True, bake_anim_step=1.0,
        bake_anim_simplify_factor=0.0,
    )
    bpy.ops.object.select_all(action="DESELECT")


def look_at(obj, target):
    direction = Vector(target) - obj.location
    obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def create_preview_scene(watchtower, pine, rock, armature, golem_meshes, materials):
    for obj in watchtower:
        obj.location.x -= 12.0
    for obj in pine:
        obj.location.x -= 4.0
    for obj in rock:
        obj.location.x += 3.5
    armature.location.x += 10.0

    bpy.ops.mesh.primitive_plane_add(size=48.0, location=(0, 0, -0.04))
    ground = bpy.context.object
    ground.name = "Preview_Ground"
    assign_material(ground, materials["foliage"])

    bpy.ops.object.camera_add(location=(25.0, -34.0, 18.0))
    camera = bpy.context.object
    camera.name = "Preview_Camera"
    camera.data.lens = 52.0
    look_at(camera, (-1.0, 0.0, 5.6))
    bpy.context.scene.camera = camera

    bpy.ops.object.light_add(type="SUN", location=(4, -6, 18))
    sun = bpy.context.object
    sun.data.energy = 3.4
    sun.rotation_euler = (math.radians(28), math.radians(-24), math.radians(-32))
    bpy.ops.object.light_add(type="AREA", location=(-8, -10, 13))
    key = bpy.context.object
    key.data.energy = 1450.0
    key.data.shape = "DISK"
    key.data.size = 8.0
    look_at(key, (-1.0, 0.0, 4.0))
    bpy.ops.object.light_add(type="AREA", location=(13, 5, 9))
    rim = bpy.context.object
    rim.data.energy = 1100.0
    rim.data.color = (0.22, 0.62, 1.0)
    rim.data.size = 6.0
    look_at(rim, (8.0, 0.0, 4.0))

    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1600
    scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(PREVIEW_DIR / "HQ_CinematicAssets.png")
    scene.world.color = (0.018, 0.028, 0.055)
    scene.frame_set(32)
    bpy.ops.render.render(write_still=True)


def triangle_count(objects):
    return sum(len(obj.data.polygons) for obj in objects if obj.type == "MESH")


def main():
    clear_scene()
    create_rune_texture_set()
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    scene.render.fps = 30
    scene.render.fps_base = 1.0

    materials = {
        "stone": create_pbr_material("MAT_HQ_CastleStone", roughness=0.62),
        "wood": create_pbr_material("MAT_HQ_Timber", roughness=0.58),
        "metal": create_pbr_material("MAT_HQ_Verdigris", metallic=0.78, roughness=0.32),
        "bark": create_pbr_material("MAT_HQ_Bark", roughness=0.72),
        "foliage": create_pbr_material("MAT_HQ_Foliage", roughness=0.67),
        "fractured": create_pbr_material("MAT_HQ_FracturedStone", roughness=0.63),
        "rune": create_pbr_material("MAT_HQ_Rune", metallic=0.28, roughness=0.23),
    }

    watchtower = build_watchtower(materials)
    pine = build_pine(materials)
    rock = build_rock(materials["fractured"])
    armature, golem_meshes = build_golem({
        "stone": materials["fractured"], "metal": materials["metal"], "rune": materials["rune"]})
    actions = build_golem_actions(armature)

    export_fbx(EXPORT_DIR / "SM_WatchTower_01.fbx", watchtower)
    export_fbx(EXPORT_DIR / "SM_Pine_01.fbx", pine)
    export_fbx(EXPORT_DIR / "SM_Rock_01.fbx", rock)
    armature.animation_data.action = None
    export_fbx(EXPORT_DIR / "SK_StoneGolem_01_Mesh.fbx", [armature] + golem_meshes)
    for clip_name, (action, first_frame, last_frame) in actions.items():
        armature.animation_data.action = action
        scene.frame_start, scene.frame_end = first_frame, last_frame
        export_fbx(EXPORT_DIR / f"SK_StoneGolem_01_{clip_name}.fbx",
                   [armature] + golem_meshes, bake_anim=True)

    armature.animation_data.action = actions["Idle"][0]
    create_preview_scene(watchtower, pine, rock, armature, golem_meshes, materials)
    bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE_DIR / "DX_CinematicAssets.blend"))

    manifest = {
        "qualityTier": "cinematic-game-ready",
        "units": "meters",
        "axisForward": "-Z",
        "axisUp": "Y",
        "leafBones": False,
        "textureResolution": 2048,
        "assets": {
            "SM_WatchTower_01": {"triangles": triangle_count(watchtower), "meshObjects": len(watchtower)},
            "SM_Pine_01": {"triangles": triangle_count(pine), "meshObjects": len(pine)},
            "SM_Rock_01": {"triangles": triangle_count(rock), "meshObjects": len(rock)},
            "SK_StoneGolem_01": {
                "triangles": triangle_count(golem_meshes), "meshObjects": len(golem_meshes),
                "bones": len(armature.data.bones),
                "clips": {name: end - start + 1 for name, (_, start, end) in actions.items()},
            },
        },
    }
    (SOURCE_DIR / "cinematic_assets.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print("DX_CINEMATIC_ASSETS_COMPLETE " + json.dumps(manifest))


if __name__ == "__main__":
    main()
