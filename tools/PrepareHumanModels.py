"""Run Blender in background with the source .blend and --python this script.

Only rest geometry and deform bones are copied. Use --disable-autoexec when
opening the source. The binary payload is embedded in minvex::assets.
"""

from pathlib import Path
import struct

import bpy
from mathutils import Matrix


# Blender Z-up to Minvex Y-up. The figures face +Z after conversion.
AXES = Matrix(((1, 0, 0), (0, 0, 1), (0, -1, 0)))


def position(point):
    return tuple(round(component * 12000) for component in AXES @ point)


def make_payload(mesh_object):
    mesh = mesh_object.data
    rig = mesh_object.parent.data
    bones = [bone for bone in rig.bones if bone.use_deform]
    joint_ids = {bone.name: i for i, bone in enumerate(bones)}
    group_joints = [joint_ids[group.name] for group in mesh_object.vertex_groups]

    def pack_vertex(vertex):
        influences = sorted(((g.weight, group_joints[g.group]) for g in vertex.groups if g.weight > 0),
                            reverse=True)[:4]
        total = sum(weight for weight, _ in influences)
        if not total:
            raise ValueError(f"Unweighted vertex {vertex.index}")
        joints = [joint for _, joint in influences]
        ideal = [255 * weight / total for weight, _ in influences]
        weights = [int(weight) for weight in ideal]
        remainders = sorted(range(len(ideal)), key=lambda i: ideal[i] - weights[i], reverse=True)
        for index in remainders[:255 - sum(weights)]:
            weights[index] += 1
        padding = [0] * (4 - len(influences))
        return struct.pack("<3h8B", *position(vertex.co), *joints, *padding, *weights, *padding)

    source_vertices = [pack_vertex(vertex) for vertex in mesh.vertices]
    mesh.calc_loop_triangles()
    vertices = {}
    indices = []
    faces = set()
    for triangle in mesh.loop_triangles:
        corners = [source_vertices[i] for i in triangle.vertices]
        face = tuple(sorted(corners))
        if len({corner[:6] for corner in corners}) != 3 or face in faces or triangle.area == 0:
            continue
        faces.add(face)
        indices.extend(vertices.setdefault(corner, len(vertices)) for corner in corners)

    payload = bytearray(struct.pack("<HHB", len(vertices), len(indices), len(bones)))
    for bone in bones:
        # Reparent feet from the Blender IK controls to their deform chains.
        parent = rig.bones["Shin" + bone.name[-2:]] if bone.name.startswith("Foot.") else bone.parent
        matrix = AXES @ bone.matrix_local.to_3x3()
        relative = (AXES @ parent.matrix_local.to_3x3()).inverted() @ matrix if parent else matrix
        rotation = relative.to_quaternion()
        name = bone.name.encode("ascii")
        payload.extend(struct.pack("<BB7h", joint_ids[parent.name] if parent else 255, len(name),
                                   *position(bone.head_local),
                                   *(round(c * 32767) for c in (rotation.x, rotation.y, rotation.z, rotation.w))))
        payload.extend(name)
    payload.extend(b"".join(vertices))
    payload.extend(struct.pack(f"<{len(indices)}H", *indices))
    print(f"{mesh_object.name}: {len(vertices)} vertices, {len(indices) // 3} triangles, {len(bones)} joints")
    return payload


def main():
    destination = Path(__file__).resolve().parents[1] / "assets" / "humans"
    destination.mkdir(parents=True, exist_ok=True)
    for preset, object_name in (("Male", "Character.001"), ("Female", "Character")):
        (destination / f"{preset}.bin").write_bytes(make_payload(bpy.data.objects[object_name]))


main()
