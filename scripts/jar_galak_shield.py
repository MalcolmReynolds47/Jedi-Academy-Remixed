"""Bake the Jedi Outcast Galak shield profile for both multiplayer renderers."""
import math
import struct


def shield_md3():
    # The four Bezier controls and the radial normals match the Outcast lathe.
    rings, sectors = 20, 36
    triangles, uvs, vertices = bytearray(), bytearray(), bytearray()
    for row in range(rings + 1):
        t = row / rings
        u = 1 - t
        radius = .5*u**3 + 150*t*u*u + 405*t*t*u
        height = 255*t*u*u - 300*t*t*u - 90*t**3
        for col in range(sectors + 1):
            angle = math.tau * col / sectors
            x, y = radius * math.cos(angle), radius * math.sin(angle)
            polar = math.atan2(radius, height)
            normal = ((round(angle * 255 / math.tau) & 255) << 8) | round(polar * 255 / math.tau)
            vertices.extend(struct.pack('<3hH', round(x*64), round(y*64), round(height*64), normal))
            uvs.extend(struct.pack('<2f', col / sectors, t))
            if row < rings and col < sectors:
                a = row * (sectors + 1) + col
                b = a + sectors + 1
                triangles.extend(struct.pack('<6i', a, b, b+1, b+1, a+1, a))

    # MD3 v15 stores triangle indices, material, UVs and frame vertices per surface.
    material = struct.pack('<64si', b'gfx/effects/irid_shield', 0)
    shader_at = 108 + len(triangles)
    uv_at = shader_at + len(material)
    vertex_at = uv_at + len(uvs)
    size = vertex_at + len(vertices)
    surface = struct.pack('<4s64s10i', b'IDP3', b'shield', 0, 1, 1,
                          len(vertices)//8, len(triangles)//12, 108, shader_at, uv_at, vertex_at, size)
    frame = struct.pack('<10f16s', -80, -80, -100, 80, 80, 32, 0, 0, 0, 130, b'active')
    header = struct.pack('<4si64s9i', b'IDP3', 15, b'galak_shield', 0, 1, 0, 1, 0,
                         108, 164, 164, 164 + size)
    return header + frame + surface + triangles + material + uvs + vertices
