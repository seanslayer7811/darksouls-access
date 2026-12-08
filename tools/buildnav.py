r"""Build dsaccess-nav.bin: every map's nav mesh in world space, as one mesh, with the pieces joined.
usage: buildnav.py <out.bin>

Sources: map\MapStudio\<map>.msb (Navmesh parts: model name and position) and map\<map>\<map>.nvmbnd.dcx
(the .nvm files, named <model>A<area>.nvm). NVM: header ints [1, vertex count, vertex offset, triangle
count, triangle offset, ...]; vertices f32 x y z; triangles 7 ints: vertex a b c, neighbour across a-b,
b-c, c-a (-1 none), flags.

Pieces are separate files, and connected maps share one coordinate space (bonfires on a border appear in
both maps at the same place), so open edges of different pieces that lie on each other are joined.
"""
import struct, sys, math, collections
import dvdbnd, msb

MAPS = ['m10_00_00_00', 'm10_01_00_00', 'm10_02_00_00', 'm11_00_00_00', 'm12_00_00_01', 'm12_01_00_00',
        'm13_00_00_00', 'm13_01_00_00', 'm13_02_00_00', 'm14_00_00_00', 'm14_01_00_00', 'm15_00_00_00',
        'm15_01_00_00', 'm16_00_00_00', 'm17_00_00_00', 'm18_00_00_00', 'm18_01_00_00']

def rot_y(v, deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return (v[0] * c + v[2] * s, v[1], -v[0] * s + v[2] * c)

def load_pieces():
    pieces = []  # (map, part name, verts, tris)
    for mid in MAPS:
        area = mid[1:3]
        files = {}
        for name, data in dvdbnd.bnd3(dvdbnd.read('/map/%s/%s.nvmbnd.dcx' % (mid, mid))):
            files[name.split('\\')[-1][:-4].lower()] = data
        m = msb.load(mid)
        for p in m['parts']:
            if p['type'] != 'Navmesh': continue
            model = m['models'][p['model']]['name']
            data = files.get((model + 'A' + area).lower())
            if data is None:
                print('missing nvm', mid, model); continue
            h = struct.unpack_from('<5i', data, 0)
            nv, vo, nt, to = h[1], h[2], h[3], h[4]
            verts = []
            for i in range(nv):
                v = struct.unpack_from('<3f', data, vo + i * 12)
                if p['rot'][1]: v = rot_y(v, p['rot'][1])
                verts.append((v[0] + p['pos'][0], v[1] + p['pos'][1], v[2] + p['pos'][2]))
            tris = [struct.unpack_from('<7i', data, to + i * 28) for i in range(nt)]
            pieces.append((mid, p['name'], verts, tris))
    return pieces

def build(out):
    pieces = load_pieces()
    verts, cells, links = [], [], []   # cells: [corner verts (3), flags, piece]; links: per cell list of (to, edge)
    flag_hist = collections.Counter()
    for pi, (mid, pname, pv, tris) in enumerate(pieces):
        base_v, base_c = len(verts), len(cells)
        verts.extend(pv)
        for t in tris:
            cells.append(([base_v + t[0], base_v + t[1], base_v + t[2]], (t[6] >> 16) & 0xFFFF, pi))
            links.append([(base_c + t[3 + k], k) for k in range(3) if t[3 + k] >= 0])
            flag_hist[(t[6] >> 16) & 0xFFFF] += 1
    # Join open edges that lie on each other: same two end points to within 10 cm, either direction; then
    # edges that overlap along most of their length (a long edge facing two short ones).
    def key(v): return (round(verts[v][0] * 10), round(verts[v][1] * 10), round(verts[v][2] * 10))
    open_edges = []
    for ci, (cv, fl, pi) in enumerate(cells):
        have = {e for _, e in links[ci]}
        for k in range(3):
            if k not in have: open_edges.append((ci, k, cv[k], cv[(k + 1) % 3]))
    by_pair = collections.defaultdict(list)
    for ci, k, a, b in open_edges:
        by_pair[frozenset((key(a), key(b)))].append((ci, k))
    joined = 0
    matched = set()
    for lst in by_pair.values():
        for i in range(len(lst)):
            for j in range(len(lst)):
                if i == j: continue
                (ca, ka), (cb, kb) = lst[i], lst[j]
                if cells[ca][2] == cells[cb][2]: continue
                links[ca].append((cb, ka)); matched.add((ca, ka)); joined += 1
    # overlapping edges (grid on midpoints)
    grid = collections.defaultdict(list)
    rest = [(ci, k, a, b) for ci, k, a, b in open_edges if (ci, k) not in matched]
    for e in rest:
        _, _, a, b = e
        for t in (0.0, 0.5, 1.0):
            p = [verts[a][i] + (verts[b][i] - verts[a][i]) * t for i in range(3)]
            grid[(math.floor(p[0]), math.floor(p[1]), math.floor(p[2]))].append(e)
    def seg_dist(p, a, b):
        ab = [b[i] - a[i] for i in range(3)]; ap = [p[i] - a[i] for i in range(3)]
        L = sum(x * x for x in ab) or 1e-9
        t = max(0, min(1, sum(ab[i] * ap[i] for i in range(3)) / L))
        q = [a[i] + ab[i] * t for i in range(3)]
        return math.dist(p, q), t
    overlap = 0
    for e in rest:
        ci, k, a, b = e
        A, B = verts[a], verts[b]
        mid = [(A[i] + B[i]) / 2 for i in range(3)]
        cand = set()
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    cand.update(grid.get((math.floor(mid[0]) + dx, math.floor(mid[1]) + dy, math.floor(mid[2]) + dz), []))
        for f in cand:
            cj, kj, c, d = f
            if cj == ci or cells[cj][2] == cells[ci][2]: continue
            C, D = verts[c], verts[d]
            # parallel and on each other: both ends of the shorter within 15 cm of the longer, or midpoints so
            if math.dist(A, B) < 0.05 or math.dist(C, D) < 0.05: continue
            d1, _ = seg_dist(mid, C, D)
            mid2 = [(C[i] + D[i]) / 2 for i in range(3)]
            d2, _ = seg_dist(mid2, A, B)
            if min(d1, d2) > 0.15: continue
            u = [B[i] - A[i] for i in range(3)]; w = [D[i] - C[i] for i in range(3)]
            cos = abs(sum(u[i] * w[i] for i in range(3))) / (math.dist(A, B) * math.dist(C, D))
            if cos < 0.97: continue
            if any(t == cj for t, _ in links[ci]): continue
            links[ci].append((cj, k)); overlap += 1
    # write
    corners = []
    cell_rec = []
    link_rec = []
    for ci, (cv, fl, pi) in enumerate(cells):
        cell_rec.append((len(corners), 3, len(link_rec), len(links[ci]), fl))
        corners.extend(cv)
        link_rec.extend(links[ci])
    with open(out, 'wb') as f:
        f.write(b'DSNV' + struct.pack('<II', 1, 1))
        f.write(struct.pack('<5I', 0xFFFFFFFF, len(verts), len(cells), len(corners), len(link_rec)))
        f.write(b''.join(struct.pack('<3f', *v) for v in verts))
        f.write(b''.join(struct.pack('<5I', *c) for c in cell_rec))
        f.write(b''.join(struct.pack('<i', c) for c in corners))
        f.write(b''.join(struct.pack('<ii', t, e) for t, e in link_rec))
    print('pieces', len(pieces), 'verts', len(verts), 'cells', len(cells), 'joined', joined, 'overlap joins', overlap)
    print('flag values', flag_hist.most_common(20))

if __name__ == '__main__':
    build(sys.argv[1])


