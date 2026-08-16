"""Generate the reproducible fantasy cubemap bootstrap asset in Blender.

Run inside Blender (GUI, background mode, or Blender MCP).  The six output
faces use DirectX cubemap names and are assembled by scripts/build-assets.ps1.
"""

from pathlib import Path
import json

import bpy
from mathutils import Matrix, Vector


ROOT = Path(__file__).resolve().parents[3]
SOURCE_DIR = ROOT / "Assets" / "Blender" / "Environment"
EXPORT_DIR = ROOT / "Assets" / "Export" / "Environment"
HDRI_PATH = SOURCE_DIR / "Textures" / "belfast_sunset_puresky_4k.exr"
SOURCE_DIR.mkdir(parents=True, exist_ok=True)
EXPORT_DIR.mkdir(parents=True, exist_ok=True)


def orient_camera(camera, direction, up):
    forward = Vector(direction).normalized()
    z_axis = -forward
    x_axis = Vector(up).normalized().cross(z_axis).normalized()
    y_axis = z_axis.cross(x_axis).normalized()
    camera.rotation_euler = Matrix((x_axis, y_axis, z_axis)).transposed().to_euler()


# Do not call read_factory_settings here: it disables the MCP add-on in an
# interactive Blender session.  Remove data blocks explicitly instead.
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)
for datablocks in (bpy.data.meshes, bpy.data.curves, bpy.data.materials,
                   bpy.data.cameras, bpy.data.lights, bpy.data.worlds):
    for datablock in list(datablocks):
        datablocks.remove(datablock)
scene = bpy.context.scene
scene.unit_settings.system = "METRIC"
scene.unit_settings.scale_length = 1.0
try:
    scene.render.engine = "BLENDER_EEVEE_NEXT"
except TypeError:  # Blender 3.x
    scene.render.engine = "BLENDER_EEVEE"
scene.render.resolution_x = 2048
scene.render.resolution_y = 2048
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGB"
scene.render.film_transparent = False
scene.render.use_file_extension = True
scene.view_settings.exposure = 0.35

# Prefer the CC0 4K HDRI fetched through Blender MCP.  The procedural Nishita
# branch remains a deterministic offline fallback for contributors who have not
# pulled LFS objects yet.
world = bpy.data.worlds.new("ENV_FantasySky_01_World")
world.use_nodes = True
nodes = world.node_tree.nodes
nodes.clear()
background = nodes.new("ShaderNodeBackground")
output = nodes.new("ShaderNodeOutputWorld")
if HDRI_PATH.is_file():
    environment = nodes.new("ShaderNodeTexEnvironment")
    environment.image = bpy.data.images.load(str(HDRI_PATH), check_existing=True)
    environment.interpolation = "Linear"
    background.inputs["Strength"].default_value = 0.85
    world.node_tree.links.new(environment.outputs["Color"], background.inputs["Color"])
    environment_source = "Poly Haven Belfast Sunset (Pure Sky), CC0, 4K EXR via Blender MCP"
else:
    sky = nodes.new("ShaderNodeTexSky")
    try:
        sky.sky_type = "NISHITA"
    except TypeError:
        sky.sky_type = "HOSEK_WILKIE"
    if hasattr(sky, "sun_disc"):
        for attribute, value in {
            "sun_disc": True, "sun_size": 0.035, "sun_intensity": 2.0,
            "sun_elevation": 0.32, "sun_rotation": 2.25, "altitude": 0.1,
            "air_density": 1.15, "dust_density": 2.4, "ozone_density": 1.05,
        }.items():
            if hasattr(sky, attribute): setattr(sky, attribute, value)
    else:
        sky.sun_direction = Vector((0.6, -0.7, 0.35)).normalized()
        sky.turbidity = 4.5
        sky.ground_albedo = 0.18
    background.inputs["Strength"].default_value = 1.1
    world.node_tree.links.new(sky.outputs["Color"], background.inputs["Color"])
    environment_source = "Blender Nishita procedural fallback"
world.node_tree.links.new(background.outputs["Background"], output.inputs["Surface"])
scene.world = world

camera_data = bpy.data.cameras.new("CubemapCamera")
camera_data.type = "PERSP"
camera_data.lens_unit = "FOV"
camera_data.angle = 1.5707963267948966
camera_data.clip_start = 0.01
camera_data.clip_end = 1000.0
camera = bpy.data.objects.new("CubemapCamera", camera_data)
bpy.context.collection.objects.link(camera)
scene.camera = camera

# DirectXTex texassemble order: +X, -X, +Y, -Y, +Z, -Z.
faces = [
    ("px", (1, 0, 0), (0, 1, 0)),
    ("nx", (-1, 0, 0), (0, 1, 0)),
    ("py", (0, 1, 0), (0, 0, -1)),
    ("ny", (0, -1, 0), (0, 0, 1)),
    ("pz", (0, 0, 1), (0, 1, 0)),
    ("nz", (0, 0, -1), (0, 1, 0)),
]

outputs = []
for name, direction, up in faces:
    orient_camera(camera, direction, up)
    target = EXPORT_DIR / f"ENV_FantasySky_01_{name}.png"
    scene.render.filepath = str(target)
    bpy.ops.render.render(write_still=True)
    outputs.append(target.relative_to(ROOT).as_posix())

# Runtime missing-texture fallback, generated here so every bootstrap visual is
# repository-owned and reproducible through Blender MCP.
checker_path = EXPORT_DIR / "TEX_Checkerboard.png"
checker = bpy.data.images.new("TEX_Checkerboard", width=64, height=64, alpha=True)
checker.colorspace_settings.name = "sRGB"
checker.filepath_raw = str(checker_path)
checker.file_format = "PNG"
checker_pixels = []
for y in range(64):
    for x in range(64):
        bright = ((x // 8) + (y // 8)) % 2 == 0
        checker_pixels.extend((1.0, 0.05, 0.8, 1.0) if bright else (0.04, 0.04, 0.04, 1.0))
checker.pixels.foreach_set(checker_pixels)
checker.update()
checker.save()

bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE_DIR / "ENV_FantasySky_01.blend"))

manifest = {
    "assetId": "ENV_FantasySky_01",
    "faceSize": 2048,
    "faceOrder": [face[0] for face in faces],
    "colorSpace": "sRGB",
    "source": environment_source,
    "sourceUrl": "https://polyhaven.com/a/belfast_sunset_puresky",
    "license": "CC0",
    "outputs": outputs,
    "fallback": checker_path.relative_to(ROOT).as_posix(),
}
(SOURCE_DIR / "ENV_FantasySky_01.json").write_text(
    json.dumps(manifest, indent=2), encoding="utf-8"
)
print("DX_ENVIRONMENT_COMPLETE " + json.dumps(manifest))
