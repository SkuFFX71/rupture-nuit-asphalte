"""Normalize and optimize the GS4 reference generated in Meshy 6 Lite."""
from pathlib import Path
import sys

import bpy

sys.path.insert(0, str(Path(__file__).parent))
from build_models import PALETTE, material


def galvanized_steel():
    steel = material("galva", *PALETTE["galva"])
    steel.name = "Acier galvanisé GS4"
    size = 64
    image = bpy.data.images.new("GS4 rugosité", width=size, height=size, alpha=False)
    image.colorspace_settings.name = "Non-Color"
    pixels = []
    for row in range(size):
        for col in range(size):
            seed = ((col * 907633) ^ (row * 247597) ^ (col * row * 9691)) % 256
            tone = .35 + .16 * seed / 255
            pixels.extend((tone, tone, tone, 1))
    image.pixels.foreach_set(pixels)
    image.pack()
    nodes = steel.node_tree.nodes
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = image
    steel.node_tree.links.new(texture.outputs["Color"], nodes["Principled BSDF"].inputs["Roughness"])
    return steel


def make_levels(source_path, output_path):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source_path))
    source, = (obj for obj in bpy.context.scene.objects if obj.type == "MESH")
    source.data.transform(source.matrix_world)
    points = [vertex.co.copy() for vertex in source.data.vertices]
    lo = [min(point[axis] for point in points) for axis in range(3)]
    hi = [max(point[axis] for point in points) for axis in range(3)]
    extent = [b - a for a, b in zip(lo, hi)]
    mid = (lo[0] + hi[0]) / 2
    for vertex, (along, depth, height) in zip(source.data.vertices, points):
        vertex.co = (
            .085 - .275 * (depth - lo[1]) / extent[1],
            4 * (along - mid) / extent[0],
            .815 * (height - lo[2]) / extent[2],
        )
    source.data.update()
    steel = galvanized_steel()
    for lod, target in enumerate((1280, 500, 198)):
        model = bpy.data.objects.new(f"gs4_meshy__lod{lod}", source.data.copy())
        bpy.context.collection.objects.link(model)
        bpy.context.view_layer.objects.active = model
        modifier = model.modifiers.new("Simplification", "DECIMATE")
        modifier.ratio = min(1, target / len(model.data.polygons))
        bpy.ops.object.modifier_apply(modifier=modifier.name)
        uv = model.data.uv_layers.new(name="UVMap")
        for polygon in model.data.polygons:
            polygon.use_smooth = True
            plane = max(range(3), key=lambda axis: abs(polygon.normal[axis]))
            axes = ((1, 2), (0, 2), (0, 1))[plane]
            for index in polygon.loop_indices:
                point = model.data.vertices[model.data.loops[index].vertex_index].co
                uv.data[index].uv = tuple(point[axis] * 1.7 for axis in axes)
        model.data.materials.clear()
        model.data.materials.append(steel)
        print(model.name, len(model.data.polygons), "triangles", flush=True)
    bpy.data.objects.remove(source, do_unlink=True)
    bpy.ops.export_scene.gltf(filepath=str(output_path), export_format="GLB", export_yup=True)


source_path, output_path = map(lambda arg: Path(arg).resolve(), sys.argv[sys.argv.index("--") + 1:])
make_levels(source_path, output_path)
