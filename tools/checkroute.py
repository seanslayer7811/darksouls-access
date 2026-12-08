"""Check every objective in dsaccess-goals.txt against the nav mesh: is there a cell near it, and does a route
join it to the objective before? usage: checkroute.py"""
import math, heapq, collections, sys
import navtest

verts, cells, corners, links, cent = navtest.load(r'..\data\dsaccess-nav.bin')
comp, n = navtest.components(cells, links)
# grid of cell centres for nearest lookups
grid = collections.defaultdict(list)
for i, c in enumerate(cent): grid[(int(c[0] // 4), int(c[2] // 4))].append(i)
def nearest(p, maxd=8.0):
    best, bd = -1, 1e9
    gx, gz = int(p[0] // 4), int(p[2] // 4)
    for dx in range(-3, 4):
        for dz in range(-3, 4):
            for i in grid.get((gx + dx, gz + dz), []):
                c = cent[i]; d = math.dist((c[0], c[2]), (p[0], p[2])) + abs(c[1] - p[1]) * 2
                if d < bd: bd, best = d, i
    return (best, bd) if bd <= maxd * 2 else (-1, bd)
def astar(a, b, want_path=False):
    g = {a: 0.0}; prev = {}; q = [(0.0, a)]
    goal = cent[b]
    while q:
        f, c = heapq.heappop(q)
        if c == b: break
        for t, _ in links[cells[c][2]:cells[c][2] + cells[c][3]]:
            ng = g[c] + math.dist(cent[c], cent[t])
            if ng < g.get(t, 1e30):
                g[t] = ng; prev[t] = c; heapq.heappush(q, (ng + math.dist(cent[t], goal), t))
    if not want_path: return g.get(b)
    if b not in g: return None
    path = [b]
    while path[-1] != a: path.append(prev[path[-1]])
    return [cent[c] for c in reversed(path)]

def main():
    goals = []
    for line in open(r'..\data\dsaccess-goals.txt', encoding='utf-8'):
        if not line.startswith('sub'): continue
        parts = [s.strip() for s in line.split('|')]
        goals.append((parts[1], tuple(map(float, parts[3].split())), parts[5], parts[6][:50]))
    prev = None
    for i, (mp, p, done, text) in enumerate(goals):
        c, d = nearest(p)
        status = 'no mesh near (%.1f)' % d if c < 0 else 'cell %d comp %d' % (c, comp[c])
        leg = ''
        if prev is not None and c >= 0 and prev >= 0:
            if comp[prev] != comp[c]: leg = 'NOT CONNECTED to previous (another piece: warp/cutscene)'
            else:
                L = astar(prev, c); leg = 'route %.0f m' % L if L else 'no route'
        print('%2d %s %-30s %s | %s' % (i, mp, status, leg, text))
        prev = c if c >= 0 else prev

if __name__ == '__main__':
    main()
