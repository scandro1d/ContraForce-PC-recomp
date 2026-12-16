r"""Stages the 3D viewer's files (Settings > Extras) from 'box art\' into 'extras\':

  box_front/back/left/right/top/bottom.jpg   the six box faces (box art\box)
  cart.mesh                                  the cartridge model, read from the FBX inside
                                             box art\nes-cartridge\source\NESCartridge.zip
  cart_color.jpg, cart_normal.jpg,           its textures (box art\nes-cartridge\textures), with
  cart_orm.jpg                               box art\cartridge\label.jpg over the model's placeholder
                                             label; ORM = ambient occlusion, roughness, metallic
  manual_01..16.jpg                          the manual's pages in reading order, cut from the
                                             scans of two pages each (box art\manual)

Needs Pillow and numpy.
usage: python tools\prepare_extras.py [source dir] [output dir]
"""
import os, struct, sys, zipfile
_here = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _here]
import importlib.util
import numpy as np
from PIL import Image
_spec = importlib.util.spec_from_file_location('fbxfile', os.path.join(_here, 'fbxfile.py'))
fbxfile = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(fbxfile)

ROOT = os.path.dirname(_here)
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'box art')
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, 'extras')
os.makedirs(OUT, exist_ok=True)


def save_jpg(im, name, cap=None, q=92):
    im = im.convert('RGB')
    if cap and max(im.size) > cap:
        s = cap / max(im.size)
        im = im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS)
    im.save(os.path.join(OUT, name), quality=q, subsampling=0 if q >= 95 else 2)
    print('  %s %dx%d' % (name, im.width, im.height))


def find(folder, stem):
    for ext in ('.png', '.jpg', '.jpeg'):
        p = os.path.join(folder, stem + ext)
        if os.path.exists(p): return p
    raise FileNotFoundError(os.path.join(folder, stem + '.*'))


# ------------------------------------------------------------------ box
def do_box():
    d = os.path.join(SRC, 'box')
    print('box')
    for src, dst in (('front', 'box_front'), ('back', 'box_back'), ('side_1', 'box_left'), ('side_2', 'box_right'),
                     ('top', 'box_top'), ('bottom', 'box_bottom')):
        save_jpg(Image.open(find(d, src)), dst + '.jpg', cap=4096, q=93)


# ------------------------------------------------------------------ cartridge
def triangulate(P, corners):
    """ear clipping (the model has n-gons up to 16 sides, some concave); P: positions indexed by
    corner. Returns corner triples."""
    pts = P[corners]
    n = np.zeros(3)
    for k in range(1, len(corners) - 1):
        n += np.cross(pts[k] - pts[0], pts[k + 1] - pts[0])
    if len(corners) <= 4 or np.linalg.norm(n) < 1e-12:
        return [(corners[0], corners[k], corners[k + 1]) for k in range(1, len(corners) - 1)]
    n /= np.linalg.norm(n)
    u = np.cross(n, [1, 0, 0] if abs(n[0]) < 0.9 else [0, 1, 0]); u /= np.linalg.norm(u)
    v = np.cross(n, u)
    q = [(p @ u, p @ v) for p in pts]   # counter-clockwise seen from the front
    idx = list(range(len(corners)))
    out = []

    def cross2(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = q[i0], q[i1], q[i2]
            if cross2(a, b, c) <= 1e-12: continue          # reflex corner
            if any(cross2(a, b, q[j]) >= 0 and cross2(b, c, q[j]) >= 0 and cross2(c, a, q[j]) >= 0
                   for j in idx if j not in (i0, i1, i2)):
                continue                                     # another corner inside
            out.append((corners[i0], corners[i1], corners[i2]))
            idx.pop(k)
            break
        else:
            break                                            # degenerate: fan the rest
    for k in range(1, len(idx) - 1):
        out.append((corners[idx[0]], corners[idx[k]], corners[idx[k + 1]]))
    return out


def do_cart():
    print('cartridge')
    cdir = os.path.join(SRC, 'nes-cartridge')
    with zipfile.ZipFile(os.path.join(cdir, 'source', 'NESCartridge.zip')) as z:
        name = next(n for n in z.namelist() if n.lower().endswith('.fbx'))
        root = fbxfile.read(z.read(name))
    geo = root.find('Objects').find('Geometry')
    P = np.array(geo.find('Vertices').props[0], np.float64).reshape(-1, 3)   # Y up, label on +Z
    P -= (P.min(0) + P.max(0)) / 2
    pvi = np.array(geo.find('PolygonVertexIndex').props[0], np.int64)
    corner_vert = np.where(pvi < 0, -pvi - 1, pvi)
    nl = geo.find('LayerElementNormal')
    assert nl.find('MappingInformationType').props[0] == 'ByPolygonVertex'
    cn = np.array(nl.find('Normals').props[0], np.float64).reshape(-1, 3)
    if nl.find('ReferenceInformationType').props[0] == 'IndexToDirect':
        cn = cn[np.array(nl.find('NormalsIndex').props[0])]
    cn /= np.maximum(np.linalg.norm(cn, axis=1, keepdims=True), 1e-20)
    uvl = geo.find('LayerElementUV')
    uvs = np.array(uvl.find('UV').props[0], np.float64).reshape(-1, 2)[np.array(uvl.find('UVIndex').props[0])]
    uvs = np.stack([uvs[:, 0], 1 - uvs[:, 1]], axis=1)   # image rows top first
    ends = np.nonzero(pvi < 0)[0]
    offs = np.r_[0, ends + 1]
    tris = []
    PC = P[corner_vert]   # position of each polygon corner
    for f in range(len(ends)):
        tris += triangulate(PC, list(range(offs[f], offs[f + 1])))
    tris = np.array(tris)

    # vertices: position + the model's own normal + uv, with tangents accumulated per vertex
    key_index, verts, idx = {}, [], []
    for t in tris:
        p = P[corner_vert[t]]; w = uvs[t]
        e1, e2 = p[1] - p[0], p[2] - p[0]
        d1, d2 = w[1] - w[0], w[2] - w[0]
        r = d1[0] * d2[1] - d2[0] * d1[1]
        if abs(r) > 1e-20:
            T = (e1 * d2[1] - e2 * d1[1]) / r
            Bt = (e2 * d1[0] - e1 * d2[0]) / r
        else:
            T = np.zeros(3); Bt = np.zeros(3)
        for c in t:
            k = (int(corner_vert[c]), round(uvs[c][0] * 65536), round(uvs[c][1] * 65536),
                 round(cn[c][0] * 1000), round(cn[c][1] * 1000), round(cn[c][2] * 1000))
            i = key_index.get(k)
            if i is None:
                i = key_index[k] = len(verts)
                verts.append([P[corner_vert[c]], cn[c], uvs[c], np.zeros(3), np.zeros(3)])
            verts[i][3] += T; verts[i][4] += Bt
            idx.append(i)
    out = np.zeros((len(verts), 12), np.float32)
    for i, (p, n, w, T, Bt) in enumerate(verts):
        T = T - n * (n @ T)
        l = np.linalg.norm(T)
        if l < 1e-12:
            T = np.cross(n, [0, 1, 0] if abs(n[1]) < 0.9 else [1, 0, 0]); l = np.linalg.norm(T)
        T /= l
        # the normal map's green channel points up the image (OpenGL convention): sign from -Bt
        hand = -1.0 if np.cross(n, T) @ -Bt < 0 else 1.0
        out[i] = [*p, *n, *w, *T, hand]
    with open(os.path.join(OUT, 'cart.mesh'), 'wb') as f:
        f.write(b'CFMS' + struct.pack('<II', len(out), len(idx)))
        f.write(out.tobytes())
        f.write(np.array(idx, np.uint32).tobytes())
    print('  cart.mesh %d vertices, %d triangles, size %s' % (len(out), len(idx) // 3, np.round(P.max(0) - P.min(0), 3)))

    # the label: the faces that use the left part of the texture are the front (+Z) and the top
    # end (+Y). Their texture area is the whole label, turned 180 degrees (the end strip at the
    # bottom, upright), so label.jpg - end strip on top, printed upside down - goes in turned over.
    tex = os.path.join(cdir, 'textures')
    color = Image.open(os.path.join(tex, 'NESCartridge_BaseColor.png')).convert('RGB')
    W, H = color.size
    lab_corners = []
    for f in range(len(ends)):
        c = np.arange(offs[f], offs[f + 1])
        if uvs[c].mean(0)[0] < 0.5 and (cn[c].mean(0)[2] > 0.9 or cn[c].mean(0)[1] > 0.9): lab_corners += list(c)
    lo, hi = uvs[lab_corners].min(0), uvs[lab_corners].max(0)
    x0, y0, x1, y1 = round(lo[0] * W), round(lo[1] * H), round(hi[0] * W), round(hi[1] * H)
    print('  label at %d,%d-%d,%d of the texture' % (x0, y0, x1, y1))
    label = Image.open(os.path.join(SRC, 'cartridge', 'label.jpg')).convert('RGB').rotate(180)
    color.paste(label.resize((x1 - x0, y1 - y0), Image.LANCZOS), (x0, y0))
    save_jpg(color, 'cart_color.jpg', cap=4096, q=93)
    save_jpg(Image.open(os.path.join(tex, 'NESCartridge_NormalOpenGL.png')), 'cart_normal.jpg', cap=2048, q=95)
    ao = Image.open(os.path.join(tex, 'NESCartridge_AO.png')).convert('L')
    rough = Image.open(os.path.join(tex, 'NESCartridge_Roughness.png')).convert('L')
    metal = Image.open(os.path.join(tex, 'NESCartridge_Metallic.png')).convert('L')
    # the printed label is paper: matte, whatever the placeholder's roughness was
    rough.paste(200, (x0, y0, x1, y1))
    save_jpg(Image.merge('RGB', (ao, rough.resize(ao.size), metal.resize(ao.size))), 'cart_orm.jpg', cap=2048, q=92)


# ------------------------------------------------------------------ manual
# manual-1 is the back cover + the front cover, manual-2..8 pages 2-3 to 14-15. For each scan: the
# fold's x (it is off centre), and the pixels to drop at the outer left edge and either side of the
# fold (the scanner's shadow).
FOLDS = {1: (1629, 0, 1), 2: (1279, 8, 2), 3: (1303, 8, 2), 4: (1287, 8, 2),
         5: (1311, 2, 3), 6: (1646, 0, 2), 7: (1298, 6, 5), 8: (1313, 8, 6)}


def do_manual():
    print('manual')
    for n, (fold, left, gap) in FOLDS.items():
        im = Image.open(find(os.path.join(SRC, 'manual'), 'manual-%d' % n)).convert('RGB')
        lp = im.crop((left, 0, fold - gap, im.height))
        rp = im.crop((fold + gap, 0, im.width - 2, im.height))
        pages = (16, 1) if n == 1 else (2 * n - 2, 2 * n - 1)
        for pg, part in zip(pages, (lp, rp)): save_jpg(part, 'manual_%02d.jpg' % pg, q=90)


if __name__ == '__main__':
    what = set(os.environ.get('CF_EXTRAS', 'box,cart,manual').split(','))
    if 'box' in what: do_box()
    if 'cart' in what: do_cart()
    if 'manual' in what: do_manual()
