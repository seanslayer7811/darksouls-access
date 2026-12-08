"""How far each objective and place lies from walkable nav mesh: the closest point on any triangle.
usage: audit.py [limit metres, default 1.5]   (lists the ones farther than the limit)"""
import struct, math, sys, collections

def load(path=r'..\data\dsaccess-nav.bin'):
    b = open(path, 'rb').read(); p = 12
    mid, nv, nc, ncorner, nl = struct.unpack_from('<5I', b, p); p += 20
    verts = [struct.unpack_from('<3f', b, p + i * 12) for i in range(nv)]; p += nv * 12
    cells = [struct.unpack_from('<5I', b, p + i * 20) for i in range(nc)]; p += nc * 20
    corners = struct.unpack_from('<%di' % ncorner, b, p)
    tris = [tuple(verts[corners[c[0] + k]] for k in range(3)) + (c[4],) for c in cells]
    return tris

def closest_on_tri(p, a, b, c):
    # Ericson, Real-Time Collision Detection 5.1.5
    def sub(u, v): return (u[0] - v[0], u[1] - v[1], u[2] - v[2])
    def dot(u, v): return u[0] * v[0] + u[1] * v[1] + u[2] * v[2]
    def add(u, v, s): return (u[0] + v[0] * s, u[1] + v[1] * s, u[2] + v[2] * s)
    ab, ac, ap = sub(b, a), sub(c, a), sub(p, a)
    d1, d2 = dot(ab, ap), dot(ac, ap)
    if d1 <= 0 and d2 <= 0: return a
    bp = sub(p, b); d3, d4 = dot(ab, bp), dot(ac, bp)
    if d3 >= 0 and d4 <= d3: return b
    vc = d1 * d4 - d3 * d2
    if vc <= 0 and d1 >= 0 and d3 <= 0: return add(a, ab, d1 / (d1 - d3))
    cp = sub(p, c); d5, d6 = dot(ab, cp), dot(ac, cp)
    if d6 >= 0 and d5 <= d6: return c
    vb = d5 * d2 - d1 * d6
    if vb <= 0 and d2 >= 0 and d6 <= 0: return add(a, ac, d2 / (d2 - d6))
    va = d3 * d6 - d5 * d4
    if va <= 0 and (d4 - d3) >= 0 and (d5 - d6) >= 0: return add(b, sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6)))
    denom = 1 / (va + vb + vc); v, w = vb * denom, vc * denom
    return add(add(a, ab, v), ac, w)

class Index:
    def __init__(self, tris):
        self.tris = tris; self.grid = collections.defaultdict(list)
        for i, t in enumerate(tris):
            xs = [v[0] for v in t[:3]]; zs = [v[2] for v in t[:3]]
            for gx in range(int(math.floor(min(xs) / 4)), int(math.floor(max(xs) / 4)) + 1):
                for gz in range(int(math.floor(min(zs) / 4)), int(math.floor(max(zs) / 4)) + 1):
                    self.grid[(gx, gz)].append(i)
    def closest(self, p, reach=8):
        best, bd, bq = -1, 1e9, None
        gx, gz = int(math.floor(p[0] / 4)), int(math.floor(p[2] / 4)); r = int(reach // 4) + 1
        seen = set()
        for dx in range(-r, r + 1):
            for dz in range(-r, r + 1):
                for i in self.grid.get((gx + dx, gz + dz), []):
                    if i in seen: continue
                    seen.add(i); t = self.tris[i]
                    q = closest_on_tri(p, t[0], t[1], t[2])
                    d = math.dist(p, q)
                    if d < bd: bd, best, bq = d, i, q
        return best, bd, bq

if __name__ == '__main__':
    limit = float(sys.argv[1]) if len(sys.argv) > 1 else 1.5
    idx = Index(load())
    print('objectives:')
    for line in open(r'..\data\dsaccess-goals.txt', encoding='utf-8'):
        if not line.startswith('sub'): continue
        parts = [s.strip() for s in line.split('|')]
        p = tuple(map(float, parts[2].split()))
        i, d, q = idx.closest(p)
        if d > limit: print('  %5.1f m  (dy %+.1f)  %s' % (d, (q[1] - p[1]) if q else 0, parts[5][:80]))
    print('places:')
    far = collections.Counter(); n = 0
    for line in open(r'..\data\dsaccess-places.txt', encoding='utf-8'):
        if line.startswith('#'): continue
        parts = [s.strip() for s in line.split('|')]
        p = tuple(map(float, parts[1].split()))
        i, d, q = idx.closest(p); n += 1
        if d > limit:
            far[parts[0]] += 1
            if far[parts[0]] <= 6: print('  %5.1f m  (dy %+.1f)  %s %s' % (d, (q[1] - p[1]) if q else 0, parts[0], parts[4][:60]))
    print('places farther than %.1f m: %s of %d' % (limit, dict(far), n))
