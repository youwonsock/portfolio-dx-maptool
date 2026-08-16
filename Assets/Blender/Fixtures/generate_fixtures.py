import bpy
import json
import math
import os

ROOT = os.path.dirname(os.path.abspath(__file__))
TEXTURE_DIR = os.path.join(ROOT, "Textures")
os.makedirs(TEXTURE_DIR, exist_ok=True)


def clear_scene():
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    for datablocks in (bpy.data.meshes, bpy.data.curves, bpy.data.armatures,
                       bpy.data.materials, bpy.data.cameras, bpy.data.lights):
        for datablock in list(datablocks):
            if datablock.users == 0:
                datablocks.remove(datablock)


def solid_material(name, rgba):
    material = bpy.data.materials.new(name)
    material.diffuse_color = rgba
    material.use_nodes = True
    shader = next(node for node in material.node_tree.nodes if node.type == 'BSDF_PRINCIPLED')
    shader.inputs['Base Color'].default_value = rgba
    return material


def create_image(name, filename, pixel_function, size=16, colorspace='sRGB'):
    image = bpy.data.images.new(name, width=size, height=size, alpha=True)
    image.colorspace_settings.name = colorspace
    image.filepath_raw = os.path.join(TEXTURE_DIR, filename)
    image.file_format = 'PNG'
    pixels = []
    for y in range(size):
        for x in range(size):
            pixels.extend(pixel_function(x, y, size))
    image.pixels = pixels
    image.update()
    image.save()
    return image


def apply_and_triangulate(obj):
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    modifier = obj.modifiers.new('Fixture_Triangulate', 'TRIANGULATE')
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    obj.select_set(False)


def export_fbx(path, objects, bake_anim=False):
    bpy.ops.object.select_all(action='DESELECT')
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.export_scene.fbx(
        filepath=path,
        use_selection=True,
        object_types={'ARMATURE', 'MESH'},
        apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_UNITS',
        axis_forward='-Z',
        axis_up='Y',
        use_mesh_modifiers=True,
        use_triangles=True,
        add_leaf_bones=False,
        path_mode='RELATIVE',
        embed_textures=False,
        bake_anim=bake_anim,
        bake_anim_use_all_bones=True,
        bake_anim_use_nla_strips=False,
        bake_anim_use_all_actions=False,
        bake_anim_force_startend_keying=True,
        bake_anim_step=1.0,
        bake_anim_simplify_factor=0.0,
    )
    bpy.ops.object.select_all(action='DESELECT')


def make_axis_fixture():
    materials = {
        'body': solid_material('MAT_AxisBody', (0.35, 0.35, 0.38, 1.0)),
        'x': solid_material('MAT_AxisX_Red', (1.0, 0.05, 0.05, 1.0)),
        'y': solid_material('MAT_AxisY_Green', (0.05, 1.0, 0.05, 1.0)),
        'z': solid_material('MAT_AxisZ_Blue', (0.05, 0.2, 1.0, 1.0)),
    }
    objects = []
    bpy.ops.mesh.primitive_cube_add(location=(0.5, 1.0, 1.5), scale=(0.5, 1.0, 1.5))
    body = bpy.context.object
    body.name = 'TEST_AxisStatic_Body_1x2x3m'
    body.data.materials.append(materials['body'])
    apply_and_triangulate(body)
    objects.append(body)

    bars = [
        ('TEST_Axis_X', (0.45, 0.04, 0.04), (0.5, 0.04, 0.04), materials['x']),
        ('TEST_Axis_Y', (0.04, 0.9, 0.04), (0.04, 1.0, 0.04), materials['y']),
        ('TEST_Axis_Z', (0.04, 0.04, 1.35), (0.04, 0.04, 1.5), materials['z']),
    ]
    for name, scale, location, material in bars:
        bpy.ops.mesh.primitive_cube_add(location=location, scale=scale)
        bar = bpy.context.object
        bar.name = name
        bar.data.materials.append(material)
        apply_and_triangulate(bar)
        objects.append(bar)
    return objects


def make_material_fixture():
    albedo = create_image(
        'TEST_Albedo_Directional', 'TEST_Material_Albedo.png',
        lambda x, y, size: (1.0, x / (size - 1), y / (size - 1), 1.0))
    normal = create_image(
        'TEST_Normal_Directional', 'TEST_Material_Normal.png',
        lambda x, y, size: (0.35 + 0.3 * x / (size - 1),
                            0.35 + 0.3 * y / (size - 1), 1.0, 1.0),
        colorspace='Non-Color')
    specular = create_image(
        'TEST_Specular_Directional', 'TEST_Material_Specular.png',
        lambda x, y, size: (x / (size - 1), x / (size - 1), x / (size - 1), 1.0),
        colorspace='Non-Color')

    material = bpy.data.materials.new('MAT_TEST_Material')
    material.use_nodes = True
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    shader = next(node for node in nodes if node.type == 'BSDF_PRINCIPLED')
    albedo_node = nodes.new('ShaderNodeTexImage')
    albedo_node.name = 'Albedo_Direction_XY'
    albedo_node.image = albedo
    links.new(albedo_node.outputs['Color'], shader.inputs['Base Color'])
    normal_node = nodes.new('ShaderNodeTexImage')
    normal_node.name = 'Normal_Direction_XY'
    normal_node.image = normal
    normal_map = nodes.new('ShaderNodeNormalMap')
    links.new(normal_node.outputs['Color'], normal_map.inputs['Color'])
    links.new(normal_map.outputs['Normal'], shader.inputs['Normal'])
    specular_node = nodes.new('ShaderNodeTexImage')
    specular_node.name = 'Specular_Direction_X'
    specular_node.image = specular
    if 'Specular IOR Level' in shader.inputs:
        links.new(specular_node.outputs['Color'], shader.inputs['Specular IOR Level'])

    bpy.ops.mesh.primitive_cube_add(location=(3.0, 0.5, 0.5), scale=(0.5, 0.5, 0.5))
    obj = bpy.context.object
    obj.name = 'TEST_Material_UV_Cube'
    obj.data.materials.append(material)
    apply_and_triangulate(obj)
    return [obj]


def create_skinned_mesh():
    vertices = []
    for z in (0.0, 1.0, 2.0):
        vertices.extend([(-0.25, -0.25, z), (0.25, -0.25, z),
                         (0.25, 0.25, z), (-0.25, 0.25, z)])
    faces = [(0, 1, 2, 3), (8, 11, 10, 9)]
    for layer in (0, 1):
        a = layer * 4
        b = (layer + 1) * 4
        faces.extend([(a, a + 1, b + 1, b), (a + 1, a + 2, b + 2, b + 1),
                      (a + 2, a + 3, b + 3, b + 2), (a + 3, a, b, b + 3)])
    mesh = bpy.data.meshes.new('TEST_Skeleton_MeshData')
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new('TEST_Skeleton_Mesh', mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(solid_material('MAT_TEST_Skeleton', (0.55, 0.6, 0.7, 1.0)))

    uv_layer = mesh.uv_layers.new(name='UVMap')
    for loop in mesh.loops:
        vertex = mesh.vertices[loop.vertex_index].co
        uv_layer.data[loop.index].uv = ((vertex.x + 0.25) * 2.0, vertex.z * 0.5)
    for polygon in mesh.polygons:
        polygon.use_smooth = True
    apply_and_triangulate(obj)
    return obj


def make_skeleton_fixture():
    bpy.ops.object.armature_add(enter_editmode=True, location=(0, 0, 0))
    armature = bpy.context.object
    armature.name = 'TEST_Skeleton_Armature'
    armature.data.name = 'TEST_Skeleton_ArmatureData'
    root = armature.data.edit_bones[0]
    root.name = 'Root'
    root.head = (0, 0, 0)
    root.tail = (0, 0, 1)
    tip = armature.data.edit_bones.new('Tip')
    tip.head = (0, 0, 1)
    tip.tail = (0, 0, 2)
    tip.parent = root
    tip.use_connect = True
    bpy.ops.object.mode_set(mode='OBJECT')

    mesh = create_skinned_mesh()
    modifier = mesh.modifiers.new('Armature', 'ARMATURE')
    modifier.object = armature
    root_group = mesh.vertex_groups.new(name='Root')
    tip_group = mesh.vertex_groups.new(name='Tip')
    root_group.add(list(range(0, 4)), 1.0, 'REPLACE')
    root_group.add(list(range(4, 8)), 0.5, 'REPLACE')
    tip_group.add(list(range(4, 8)), 0.5, 'REPLACE')
    tip_group.add(list(range(8, 12)), 1.0, 'REPLACE')
    mesh.parent = armature

    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    root_pose = armature.pose.bones['Root']
    tip_pose = armature.pose.bones['Tip']
    root_pose.rotation_mode = 'XYZ'
    tip_pose.rotation_mode = 'XYZ'

    idle = bpy.data.actions.new('Idle')
    armature.animation_data_create()
    armature.animation_data.action = idle
    for frame, angle in ((1, 0.0), (30, math.radians(6.0)), (60, 0.0)):
        tip_pose.rotation_euler = (0.0, angle, 0.0)
        tip_pose.keyframe_insert(data_path='rotation_euler', frame=frame, group='Tip')
    idle.frame_range = (1, 60)

    walk = bpy.data.actions.new('Walk')
    armature.animation_data.action = walk
    for frame, x, angle in ((1, -0.2, math.radians(-18.0)),
                            (15, 0.2, math.radians(18.0)),
                            (30, -0.2, math.radians(-18.0))):
        root_pose.location = (x, 0.0, 0.0)
        root_pose.keyframe_insert(data_path='location', frame=frame, group='Root')
        tip_pose.rotation_euler = (0.0, angle, 0.0)
        tip_pose.keyframe_insert(data_path='rotation_euler', frame=frame, group='Tip')
    walk.frame_range = (1, 30)
    bpy.ops.object.mode_set(mode='OBJECT')
    return armature, mesh, idle, walk


clear_scene()
bpy.context.scene.unit_settings.system = 'METRIC'
bpy.context.scene.unit_settings.scale_length = 1.0
bpy.context.scene.render.fps = 30
bpy.context.scene.render.fps_base = 1.0

axis_objects = make_axis_fixture()
material_objects = make_material_fixture()
armature, skeleton_mesh, idle_action, walk_action = make_skeleton_fixture()

export_fbx(os.path.join(ROOT, 'TEST_AxisStatic.fbx'), axis_objects, bake_anim=False)
export_fbx(os.path.join(ROOT, 'TEST_Material.fbx'), material_objects, bake_anim=False)
export_fbx(os.path.join(ROOT, 'TEST_Skeleton_Mesh.fbx'), [armature, skeleton_mesh], bake_anim=False)

armature.animation_data.action = idle_action
bpy.context.scene.frame_start = 1
bpy.context.scene.frame_end = 60
export_fbx(os.path.join(ROOT, 'TEST_Skeleton_Idle.fbx'), [armature, skeleton_mesh], bake_anim=True)

armature.animation_data.action = walk_action
bpy.context.scene.frame_start = 1
bpy.context.scene.frame_end = 30
export_fbx(os.path.join(ROOT, 'TEST_Skeleton_Walk.fbx'), [armature, skeleton_mesh], bake_anim=True)

bpy.ops.wm.save_as_mainfile(filepath=os.path.join(ROOT, 'DX_Fixtures.blend'))

expectations = {
    'units': 'meters',
    'axis_forward': '-Z',
    'axis_up': 'Y',
    'axis_body_dimensions_m': [1.0, 2.0, 3.0],
    'skeleton_bones': {'Root': None, 'Tip': 'Root'},
    'maximum_vertex_influences': 2,
    'clips': {
        'Idle': {'fps': 30, 'source_frames': 60},
        'Walk': {'fps': 30, 'source_frames': 30},
    },
}
with open(os.path.join(ROOT, 'fixture_expectations.json'), 'w', encoding='utf-8') as output:
    json.dump(expectations, output, indent=2)

print(json.dumps({'ok': True, 'fixture_root': ROOT, 'objects': len(bpy.context.scene.objects)}))
