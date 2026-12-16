#!/usr/bin/env python3
"""Bake the supplied Christmas GLB to indexed, coloured meshes for the test room."""

import argparse
from io import BytesIO
import json
import math
from pathlib import Path
import struct

from PIL import Image


def read_glb(path):
    data = path.read_bytes()
    magic, version, size, json_size, kind = struct.unpack_from("<4sIII4s", data)
    if (magic, version, size, kind) != (b"glTF", 2, len(data), b"JSON"):
        raise ValueError("expected a glTF 2.0 binary")
    end = 20 + json_size
    binary_size, kind = struct.unpack_from("<I4s", data, end)
    if kind != b"BIN\0" or end + 8 + binary_size != len(data):
        raise ValueError("expected one embedded buffer")
    return json.loads(data[20:end]), data[end + 8:]


def read_accessor(scene, data, index):
    accessor = scene["accessors"][index]
    view = scene["bufferViews"][accessor["bufferView"]]
    channels = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[accessor["type"]]
    reader = struct.Struct("<" + {5121: "B", 5123: "H", 5125: "I", 5126: "f"}[accessor["componentType"]] * channels)
    stride = view.get("byteStride", reader.size)
    first = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    return [reader.unpack_from(data, first + i * stride) for i in range(accessor["count"])]


def transform(point, matrices):
    for matrix in matrices:
        point = tuple(sum(matrix[col * 4 + row] * value for col, value in enumerate((*point, 1)))
                      for row in range(3))
    return point


def bake(scene, data):
    material = scene["materials"][0]["pbrMetallicRoughness"]
    image = scene["images"][scene["textures"][material["baseColorTexture"]["index"]]["source"]]
    view = scene["bufferViews"][image["bufferView"]]
    start = view.get("byteOffset", 0)
    atlas = Image.open(BytesIO(data[start:start + view["byteLength"]])).convert("RGB")
    models = {}

    def visit(index, matrices=()):
        node = scene["nodes"][index]
        if "matrix" in node:
            matrices = (node["matrix"], *matrices)
        if "mesh" in node:
            model = scene["meshes"][node["mesh"]]
            primitive, = model["primitives"]
            if primitive.get("mode", 4) != 4 or primitive.get("material", 0) != 0:
                raise ValueError("expected triangles with the Christmas atlas")
            xyz = [transform(p, matrices) for p in read_accessor(scene, data, primitive["attributes"]["POSITION"])]
            uv = read_accessor(scene, data, primitive["attributes"]["TEXCOORD_0"])
            indices = [v for v, in read_accessor(scene, data, primitive["indices"])]
            models[model["name"].split("_WBA_MAT_", 1)[0]] = xyz, uv, indices
        for child in node.get("children", ()):
            visit(child, matrices)

    for index in scene["scenes"][scene.get("scene", 0)]["nodes"]:
        visit(index)
    return models, atlas


def gingerbread_parts(scene, data):
    materials = []
    atlas_cache = {}

    def load_atlas(texture):
        if texture is None:
            return None
        image_index = scene["textures"][texture["index"]]["source"]
        if image_index not in atlas_cache:
            image = scene["images"][image_index]
            view = scene["bufferViews"][image["bufferView"]]
            start = view.get("byteOffset", 0)
            atlas_cache[image_index] = Image.open(BytesIO(data[start:start + view["byteLength"]])).convert("RGB")
        return atlas_cache[image_index]

    for material in scene["materials"]:
        pbr = material.get("pbrMetallicRoughness", {})
        base = pbr.get("baseColorFactor", [1, 1, 1, 1])[:3]
        atlas = load_atlas(pbr.get("baseColorTexture"))
        emissive_atlas = load_atlas(material.get("emissiveTexture"))
        emission = material.get("emissiveFactor", [0, 0, 0])
        materials.append((atlas, base, emissive_atlas, emission))

    parts = []

    def visit(index, matrices=()):
        node = scene["nodes"][index]
        if "matrix" in node:
            matrices = (node["matrix"], *matrices)
        if "mesh" in node:
            for primitive in scene["meshes"][node["mesh"]]["primitives"]:
                material = primitive["material"]
                if primitive.get("mode", 4) != 4:
                    raise ValueError("expected a triangle mesh")
                attrs = primitive["attributes"]
                xyz = [transform(p, matrices) for p in read_accessor(scene, data, attrs["POSITION"])]
                # The sign and front door face the near end of the corridor.
                xyz = [(z, y, -x) for x, y, z in xyz]
                uv = read_accessor(scene, data, attrs["TEXCOORD_0"]) if "TEXCOORD_0" in attrs else None
                indices = [v for v, in read_accessor(scene, data, primitive["indices"])]
                parts.append((xyz, uv, indices, materials[material]))
        for child in node.get("children", ()):
            visit(child, matrices)

    for index in scene["scenes"][scene.get("scene", 0)]["nodes"]:
        visit(index)
    return parts


def make_mesh(parts, atlas, step, height, *, world_step=False):
    points = [point for part in parts for point in part[0]]
    lower, upper = zip(*((min(axis), max(axis)) for axis in zip(*points)))
    origin = ((lower[0] + upper[0]) * 0.5, lower[1], (lower[2] + upper[2]) * 0.5)
    scale = height / (upper[1] - lower[1])
    if world_step:
        step /= scale
    vertices, faces, seen = [], [], set()
    for part in parts:
        xyz, uv, indices = part[:3]
        texture, base, emissive_atlas, emission = part[3] if len(part) == 4 else (atlas, [1, 1, 1], None, [0, 0, 0])
        clusters = {}
        lookup = []
        for p in xyz:
            key = tuple(round((value - base) / step) for value, base in zip(p, origin))
            if key not in clusters:
                clusters[key] = len(vertices)
                vertices.append(tuple(round((value - base) * scale * 1000) for value, base in zip(p, origin)))
            lookup.append(clusters[key])
        for a, b, c in zip(indices[::3], indices[1::3], indices[2::3]):
            triangle = (lookup[a], lookup[b], lookup[c])
            key = tuple(sorted(triangle))
            if len(set(triangle)) != 3 or key in seen:
                continue
            seen.add(key)
            rgb = (255, 255, 255)
            emissive_rgb = (255, 255, 255)
            if uv is not None and (texture is not None or emissive_atlas is not None):
                u, v = (sum(uv[i][axis] for i in (a, b, c)) / 3 % 1 for axis in (0, 1))
                if texture is not None:
                    rgb = texture.getpixel((int(u * texture.width), int(v * texture.height)))
                if emissive_atlas is not None:
                    emissive_rgb = emissive_atlas.getpixel((int(u * emissive_atlas.width), int(v * emissive_atlas.height)))
            p, q, r = (vertices[i] for i in triangle)
            x, y, z = (q[k] - p[k] for k in range(3))
            a1, b1, c1 = (r[k] - p[k] for k in range(3))
            normal = (y * c1 - z * b1, z * a1 - x * c1, x * b1 - y * a1)
            length = math.sqrt(sum(n * n for n in normal))
            if not length:
                continue
            light = 0.72 + 0.28 * max(0, (0.28 * normal[0] + 0.85 * normal[1] - 0.40 * normal[2]) / length)
            colour = 0
            for channel, factor, emit, glow, shift in zip(rgb, base, emissive_rgb, emission, (16, 8, 0)):
                value = max(channel * factor ** (1 / 2.2) * light, emit * glow ** (1 / 2.2))
                colour |= round(min(value, 255)) << shift
            faces.append((*triangle, colour))
    if len(vertices) > 65535:
        raise ValueError("mesh exceeds the 16-bit index range")
    return vertices, faces


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("glb", type=Path)
    parser.add_argument("header", type=Path)
    parser.add_argument("--model", choices=("tree", "gingerbread_house"), default="tree")
    args = parser.parse_args()
    name = args.model
    if name == "tree":
        models, atlas = bake(*read_glb(args.glb))
        tree = [mesh for key, mesh in models.items() if key.startswith("WBA_Environment_ChristmasTree_")]
        vertices, faces = make_mesh(tree, atlas, 0.075, 6.2)
    else:
        parts = gingerbread_parts(*read_glb(args.glb))
        vertices, faces = make_mesh(parts, None, 0.13, 4.6, world_step=True)
    bounds = tuple(round((max(a) - min(a)) / 1000, 2) for a in zip(*vertices))
    print(f"{name}: {len(vertices)} vertices, {len(faces)} triangles, dimensions {bounds}")
    with args.header.open("w", encoding="utf-8") as out:
        out.write("// Generated by tools/prepare-course-decor.py. See NOTICE.txt for attribution.\n"
                  "#pragma once\n")
        if name != "tree":
            out.write('#include "christmas_meshes.hpp"\n')
        else:
            out.write("#include <cstdint>\n")
        out.write("\nnamespace m3::course_decor {\n")
        if name == "tree":
            out.write("struct Vertex { int16_t x, y, z; };\n"
                      "struct Face { uint16_t a, b, c; uint32_t rgb; };\n")
        out.write(f"inline constexpr Vertex {name}_vertices[] = {{\n")
        for start in range(0, len(vertices), 6):
            out.write("    " + ", ".join("{%d, %d, %d}" % v for v in vertices[start:start + 6]) + ",\n")
        out.write(f"}};\ninline constexpr Face {name}_faces[] = {{\n")
        for start in range(0, len(faces), 4):
            out.write("    " + ", ".join("{%d, %d, %d, 0x%06x}" % f for f in faces[start:start + 4]) + ",\n")
        out.write("};\n")
        out.write("} // namespace m3::course_decor\n")


if __name__ == "__main__":
    main()
