r"""Write dsaccess-lifts.txt: the game's elevators, from the maps' regions.
usage: lifts.py <out.txt>
Line: x z | bottom y | top y | name
Each elevator has event regions named for it (エレベータ, エレベ) at its stops: where it starts when you step on
(起動), where you call it (呼び), where you ride (乗り). Regions of one elevator stand in a column; the lowest
and highest give its stops. Anor Londo's rotating elevator has a single region (回転エレベータ初回用), at its top;
its bottom is the floor of its shaft on the nav mesh (131 m).
"""
import sys, os, math, collections
import msb
from areas import AREA, area_name

NAMES = {'拠点': 'Firelink Shrine to New Londo Ruins', '森庭': 'New Londo Ruins to Darkroot Garden', '水門': 'New Londo Ruins, the floodgate',
         '聖堂': 'New Londo Ruins, the cathedral', '神殿': "Quelaag's Domain to the Demon Ruins", 'SC': "Sen's Fortress", 'シース': "the Duke's Archives",
         '回転': 'Anor Londo, the rotating elevator'}
cols = []
for mid in AREA:
    m = msb.load(mid)
    for r in m['regions']:
        n = r['name']
        if 'エレベ' not in n or '死亡' in n or 'の光' in n: continue
        p = r['pos']
        for c in cols:
            if c['map'] == mid and math.dist((c['x'], c['z']), (p[0], p[2])) < 6:
                c['ys'].append(p[1]); c['names'].append(n); break
        else:
            cols.append({'map': mid, 'x': p[0], 'z': p[2], 'ys': [p[1]], 'names': [n]})
# The Duke's Archives' two elevators have one region each (エレベータ敵壁ON/OFF, at the top): their stops are
# the floors of their shafts on the nav mesh, beside their platforms (o7240, o7241).
HAND = [(301.10, 545.60, 288.40, 363.00, "the Duke's Archives, the tower elevator"),
        (244.20, 488.70, 202.50, 275.00, "the Duke's Archives, the elevator by the stairs")]
out = list(HAND)
for c in cols:
    if c['map'] == 'm17_00_00_00': continue
    if c['map'] == 'm10_02_00_00' and abs(c['x'] + 7.2) < 3: c['names'].append('Firelink Shrine to Undead Parish')
    lo, hi = min(c['ys']), max(c['ys'])
    joined = ' '.join(c['names'])
    if any('回転' in n for n in c['names']): lo = 131.0
    if hi - lo < 6: continue
    name = next((v for k, v in NAMES.items() if k in joined), None) or ('Firelink Shrine to Undead Parish' if 'Undead Parish' in joined else 'Elevator, ' + area_name(c['map'], (c['x'], lo, c['z'])))
    out.append((c['x'], c['z'], lo, hi, name))
# Ladders the nav mesh doesn't flag: Blighttown's wooden ladders (objects o4404, o4405) stand on upright WALL
# cells, so routes took them for walls. Each object marks the wall beside it (1.5 m) as a ladder, from 60 m
# below it to 3 m above.
ladders = []
for mid in AREA:
    for p in msb.load(mid)['parts']:
        if p['type'] == 'Object' and p['name'][:5] in ('o4404', 'o4405'):
            ladders.append((p['pos'][0], p['pos'][2], p['pos'][1] - 60, p['pos'][1] + 3, 'Ladder, ' + area_name(mid, p['pos'])))
# Every ladder: the game flags a ladder's foot and its top on the nav mesh (LADDER 20h cells). Joined clusters of
# them are a ladder's ends; a cluster with another 1.5 m or more above it, within 2.5 m across, is a ladder's foot
# and the nearest such one above is its top. The mod joins each foot to its top directly, so every ladder is in
# the beacon network whatever the wall cells between them are flagged.
import navtest
verts, cells, corners, links, cent = navtest.load(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'dsaccess-nav.bin'))
def nb(i): c = cells[i]; return [t for t, _ in links[c[2]:c[2] + c[3]] if t >= 0]
lad = [i for i in range(len(cells)) if cells[i][4] & 0x20]
seen, ends = set(), []
for s in lad:
    if s in seen: continue
    g = [s]; seen.add(s); k = 0
    while k < len(g):
        for t in nb(g[k]):
            if t not in seen and cells[t][4] & 0x20 and abs(cent[t][1] - cent[g[k]][1]) < 1.0: seen.add(t); g.append(t)
        k += 1
    ends.append(tuple(sum(cent[i][j] for i in g) / len(g) for j in range(3)))
runs = []
for a in ends:
    above = [b for b in ends if math.dist((a[0], a[2]), (b[0], b[2])) < 2.5 and b[1] - a[1] > 1.5]
    if above: runs.append((a, min(above, key=lambda b: b[1] - a[1])))
# a ladder's area: the nearest bonfire's
bonf = []
for ln in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'dsaccess-places.txt'), encoding='utf-8'):
    if ln.startswith('B |'):
        f = [s.strip() for s in ln.split('|')]
        bonf.append((tuple(map(float, f[1].split())), f[5].replace('Bonfire, ', '')))
def where(p): return min(bonf, key=lambda b: math.dist(b[0], p))[1] if bonf else 'somewhere'
with open(sys.argv[1], 'w', encoding='utf-8', newline='\r\n') as f:
    f.write('# Dark Souls Access elevators and ladders, made by tools\\lifts.py. kind (E elevator, L ladder) | x z | bottom y | top y | name\n')
    for x, z, lo, hi, name in out: f.write('E | %.2f %.2f | %.2f | %.2f | %s\n' % (x, z, lo, hi, name))
    for x, z, lo, hi, name in ladders: f.write('L | %.2f %.2f | %.2f | %.2f | %s\n' % (x, z, lo, hi, name))
    f.write('# ladders: R | foot x y z | top x y z | where\n')
    for a, b in runs: f.write('R | %.2f %.2f %.2f | %.2f %.2f %.2f | %s\n' % (*a, *b, where(a)))
print(len(out), 'elevators,', len(ladders), 'Blighttown ladder objects,', len(runs), 'ladders')
print(collections.Counter(where(a) for a, b in runs).most_common())
for o in out: print(' %-45s (%.0f, %.0f) from %.0f to %.0f' % (o[4], o[0], o[1], o[2], o[3]))
