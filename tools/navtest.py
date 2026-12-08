"""Load dsaccess-nav.bin and test routes. usage: navtest.py x y z  x y z"""
import struct, sys, math, heapq, collections

def load(path):
    b = open(path, 'rb').read()
    assert b[:4] == b'DSNV'
    p = 12
    mid, nv, nc, ncorner, nl = struct.unpack_from('<5I', b, p); p += 20
    verts = [struct.unpack_from('<3f', b, p + i * 12) for i in range(nv)]; p += nv * 12
    cells = [struct.unpack_from('<5I', b, p + i * 20) for i in range(nc)]; p += nc * 20
    corners = struct.unpack_from('<%di' % ncorner, b, p); p += ncorner * 4
    links = [struct.unpack_from('<ii', b, p + i * 8) for i in range(nl)]
    cent = []
    for c in cells:
        vs = [verts[corners[c[0] + k]] for k in range(c[1])]
        cent.append(tuple(sum(v[i] for v in vs) / len(vs) for i in range(3)))
    return verts, cells, corners, links, cent

def find_cell(cent, p):
    best, bd = -1, 1e9
    for i, c in enumerate(cent):
        d = math.dist(c, p)
        if d < bd: bd, best = d, i
    return best, bd

def components(cells, links):
    comp = [-1] * len(cells); n = 0
    for s in range(len(cells)):
        if comp[s] >= 0: continue
        q = [s]; comp[s] = n
        while q:
            c = q.pop()
            for t, _ in links[cells[c][2]:cells[c][2] + cells[c][3]]:
                if comp[t] < 0: comp[t] = n; q.append(t)
        n += 1
    return comp, n

if __name__ == '__main__':
    verts, cells, corners, links, cent = load(r'..\data\dsaccess-nav.bin')
    comp, n = components(cells, links)
    sizes = collections.Counter(comp)
    print('components', n, 'largest', sizes.most_common(8))
    a = tuple(map(float, sys.argv[1:4])); b = tuple(map(float, sys.argv[4:7]))
    ca, da = find_cell(cent, a); cb, db = find_cell(cent, b)
    print('from cell', ca, 'dist %.1f' % da, 'comp', comp[ca], 'size', sizes[comp[ca]])
    print('to cell', cb, 'dist %.1f' % db, 'comp', comp[cb], 'size', sizes[comp[cb]])
