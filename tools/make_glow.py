# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes assets/glow.glb (a unit sphere, white) and assets/glow.png (its white picture): the mesh
Encore tints yellow and adds to the frame at a rematch point. A sphere looks the same whichever way
the port reads the axes. Run: python3 tools/make_glow.py"""
import json, math, pathlib, struct, zlib

out = pathlib.Path(__file__).resolve().parent.parent / 'assets'
out.mkdir(exist_ok=True)

# The picture: 4 by 4 white, opaque.
def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
raw = b''.join(b'\x00' + b'\xff\xff\xff\xff' * 4 for _ in range(4))
png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 4, 4, 8, 6, 0, 0, 0))
       + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
(out / 'glow.png').write_bytes(png)

# The sphere: 24 around, 12 down.
SEG, RING = 24, 12
pos, nrm, uv, idx = [], [], [], []
for r in range(RING + 1):
    th = math.pi * r / RING
    for s in range(SEG + 1):
        ph = 2 * math.pi * s / SEG
        n = (math.sin(th) * math.cos(ph), math.sin(th) * math.sin(ph), math.cos(th))
        pos += n; nrm += n; uv += (s / SEG, r / RING)
for r in range(RING):
    for s in range(SEG):
        a = r * (SEG + 1) + s; b = a + SEG + 1
        idx += (a, b, a + 1, a + 1, b, b + 1)
P = struct.pack(f'<{len(pos)}f', *pos); N = struct.pack(f'<{len(nrm)}f', *nrm)
T = struct.pack(f'<{len(uv)}f', *uv); I = struct.pack(f'<{len(idx)}H', *idx)
I += b'\x00' * (-len(I) % 4)
blob = P + N + T + I
count = len(pos) // 3
gltf = {
    'asset': {'version': '2.0', 'generator': 'Encore tools/make_glow.py'},
    'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0}],
    'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}, 'indices': 3, 'material': 0}]}],
    'materials': [{'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}, 'metallicFactor': 0, 'roughnessFactor': 1},
                   'alphaMode': 'BLEND', 'doubleSided': True}],
    'textures': [{'source': 0}], 'images': [{'uri': 'glow.png'}],
    'buffers': [{'byteLength': len(blob)}],
    'bufferViews': [
        {'buffer': 0, 'byteOffset': 0, 'byteLength': len(P), 'target': 34962},
        {'buffer': 0, 'byteOffset': len(P), 'byteLength': len(N), 'target': 34962},
        {'buffer': 0, 'byteOffset': len(P) + len(N), 'byteLength': len(T), 'target': 34962},
        {'buffer': 0, 'byteOffset': len(P) + len(N) + len(T), 'byteLength': len(idx) * 2, 'target': 34963},
    ],
    'accessors': [
        {'bufferView': 0, 'componentType': 5126, 'count': count, 'type': 'VEC3', 'min': [-1, -1, -1], 'max': [1, 1, 1]},
        {'bufferView': 1, 'componentType': 5126, 'count': count, 'type': 'VEC3'},
        {'bufferView': 2, 'componentType': 5126, 'count': count, 'type': 'VEC2'},
        {'bufferView': 3, 'componentType': 5123, 'count': len(idx), 'type': 'SCALAR'},
    ],
}
js = json.dumps(gltf, separators=(',', ':')).encode()
js += b' ' * (-len(js) % 4)
glb = struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob))
glb += struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(blob), 0x004E4942) + blob
(out / 'glow.glb').write_bytes(glb)
print('wrote', out / 'glow.glb', len(glb), 'bytes and glow.png')
