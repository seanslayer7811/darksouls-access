"""Write dsaccess-places.txt: what the scanner lists and what labels beacons, from every map's MSB.
usage: places.py <out.txt>
Line: category | x y z | hide flag | state flag | name
  categories: B bonfire, I item, D door/lever/chest/elevator, P person, O boss, F fog wall, M message
  hide flag: once set, the place is left out (an item picked up, a boss killed). state flag: "open" when set.
"""
import sys, struct, collections, re
import msb, params, fmg
from areas import AREA, area_name

MAPS = list(AREA)
npcnames = fmg.table('item', 'NPC名')
bloodmsg = fmg.table('menu', '血文字')
# button tags in the game's texts, as named on an Xbox controller
BUTTONS = {'startMenuSwitch': 'Start', 'categoryChangeR': 'RB', 'shortCutR': 'RT', 'categoryChangeL': 'LB', 'shortCutL': 'LT',
           'cancel': 'B', 'commando': 'X', 'spinReset': 'Right stick click', 'decide': 'A', 'jump': 'B', 'itemChange': 'D-pad down',
           'magicChange': 'D-pad up', 'weaponChangeR': 'D-pad right', 'weaponChangeL': 'D-pad left', 'action': 'A', 'twoHand': 'Y'}
BOSS_FLAGS = {2232: 16, 2250: 11010901, 5350: 3, 2240: 11010902, 5260: 2, 3230: 11200900, 5280: 9, 2320: 11, 2360: 12,
              5270: 12, 5210: 5, 3320: 6, 5220: 7, 2730: 4, 5390: 13, 5290: 14, 5370: 15, 5400: 10, 5250: 11410900,
              2230: 11410410, 5200: 11410901, 2231: 11810900, 5320: 11510900}

# Sub-objectives (category S) are what's worth doing beside the main quest: keys, Fire Keeper Souls (Estus),
# embers for the blacksmiths, rings, and the bosses the main quest doesn't need. Main-quest bosses are its steps.
MAIN_BOSS_FLAGS = {16, 11010901, 3, 11010902, 2, 9, 11, 12, 5, 13, 6, 7, 14, 10, 15}
GOODS, RING = 0x40000000, 0x20000000
def sub_name(cat, iid, name):
    if name.startswith('?'): return None
    if cat == GOODS and 2000 <= iid < 2200: return 'Get the %s, a key' % name
    if cat == GOODS and iid == 384: return 'Get the Peculiar Doll: with it, the painting in Anor Londo takes you to the Painted World'
    if cat == GOODS and iid == 390: return 'Get the Fire Keeper Soul: a Fire Keeper can strengthen your Estus with it'
    if cat == GOODS and 800 <= iid < 820: return 'Get the %s, so a blacksmith can upgrade further' % name
    if cat == RING: return 'Get the %s, a ring' % name
    return None

def objact_name(n):
    if '宝箱' in n: return 'Chest'
    if 'エレベ' in n: return 'Elevator lever' if 'レバー' in n else 'Elevator'
    if '鐘' in n: return 'Bell lever'
    if 'レバー' in n:
        if '橋' in n: return 'Bridge lever'
        if '門' in n: return 'Gate lever'
        return 'Lever'
    if '扉' in n or '門' in n: return 'Door'
    if '篝火' in n: return None
    return 'Mechanism'

# What the main quest's steps already lead to is not a sub-objective: an item a step names (the Dungeon Cell
# Key, the Basement Key for the Capra Demon's door) or a spot within 3 m of a step.
import os
steps = []
for ln in open(os.path.join(os.path.dirname(__file__), '..', 'data', 'dsaccess-goals.txt'), encoding='utf-8'):
    if ln.startswith('sub |'):
        f = [s.strip() for s in ln.split('|')]
        steps.append((tuple(float(v) for v in f[2].split()), f[6]))
def in_main(p, name):
    for q, text in steps:
        if sum((a - b) ** 2 for a, b in zip(p, q)) < 9: return True
    m = re.match(r'Get the (.+?)(,|:)', name)
    return bool(m) and any(m.group(1) in text for _, text in steps)

out = []
seen = set()
def add(cat, p, hide, state, name):
    key = (cat, round(p[0], 1), round(p[1], 1), round(p[2], 1), name)
    if cat == 'S':
        if in_main(p, name): return
        key = (cat, name, hide)    # a boss with several spawn spots once
    if key in seen: return
    seen.add(key); out.append((cat, p, hide, state, name))

for mid in MAPS:
    m = msb.load(mid); P = m['parts']
    for p in P:
        if p['name'].startswith('o0200') and p['entity'] > 0:
            add('B', p['pos'], 0, 0, 'Bonfire, ' + area_name(mid, p['pos']))
        if p['type'] == 'Enemy' and p['name'].startswith('c'):
            cid = int(p['name'][1:5])
            d = p['data'].ljust(0x40, b'\0'); talk = struct.unpack_from('<i', d, 0x10)[0]
            # the two demons' models and names are crossed: the Asylum's Stray Demon is c2230 (named Demon Firesage
            # in the name table) and the Demon Ruins' Demon Firesage is c2231 (named Stray Demon)
            if cid in (2230, 2231): cid = 4461 - cid
            if cid in BOSS_FLAGS and cid in npcnames:
                add('O', p['pos'], BOSS_FLAGS[cid], 0, npcnames[cid])
                if BOSS_FLAGS[cid] not in MAIN_BOSS_FLAGS: add('S', p['pos'], BOSS_FLAGS[cid], 0, 'Optional boss: ' + npcnames[cid])
            elif talk > 0 and cid != 1000:
                add('P', p['pos'], 0, 0, npcnames.get(cid, 'Person' if cid == 0 else 'Creature') + ', you can talk')
    # items: group lots lying at one spot (the class's starting items share a corpse)
    spots = collections.defaultdict(list)
    for e in m['events']:
        if e['type'] == 'Treasure':
            tp = struct.unpack_from('<i', e['data'], 4)[0]; lot = struct.unpack_from('<i', e['data'], 8)[0]
            if 0 <= tp < len(P) and lot > 0:
                l = params.lot(lot)
                if l: l['rescue'] = '救済' in e['name']   # Firelink's backup chests of spare keys
                if l and l['items']: spots[tuple(round(v, 1) for v in P[tp]['pos'])].append((P[tp]['pos'], l))
    for k, lots in spots.items():
        pos = lots[0][0]
        if len(lots) > 3: add('I', pos, 0, 0, 'Item for your class'); continue
        for _, l in lots:
            names = ', '.join(n if c <= 1 else '%s x%d' % (n, c) for n, c in l['items'])
            add('I', pos, l['flag'], 0, names)
            for cat, iid, nm in l.get('raw', []):
                s = sub_name(cat, iid, nm)
                if s and not l.get('rescue'): add('S', pos, l['flag'], 0, s)
    for e in m['events']:
        if e['type'] == 'ObjAct':
            oe, opi, prm, st, _, flag = struct.unpack_from('<iihbbi', e['data'].ljust(16, b'\0'))
            name = objact_name(e['name'])
            if name and 0 <= opi < len(P): add('D', P[opi]['pos'], 0, flag if flag > 0 else 0, name)
    for r in m['regions']:
        n = r['name'].replace('　', ' ')
        if n.startswith('SFX') and '光の壁' in n and 'マルチ' not in n:
            add('F', r['pos'], 0, 0, 'Boss fog wall' if 'ボス前' in n or 'ボス(前)' in n else 'Fog wall')
        pass
    # messages written on the floor: the game's own (tutorial hints and others), with button tags named
    for e in m['events']:
        if e['type'] == 'Message' and 0 <= e['region'] < len(m['regions']):
            mid_, _, hidden = struct.unpack_from('<hhb', e['data'].ljust(8, b'\0'))
            text = bloodmsg.get(mid_)
            if not text or hidden: continue
            for tag, name in BUTTONS.items(): text = text.replace('<?%s?>' % tag, name)
            text = re.sub(r'<\?[^?]*\?>', '', text).replace('\n', ' / ')
            add('M', m['regions'][e['region']]['pos'], 0, 0, 'Message: ' + text)

# Where to stand: a place off the walkable nav mesh (an item on a ledge, a lever on a wall, a boss spawning in
# the air) gets the nearest walkable point within 12 m as its standing spot; beacons end there.
import audit
idx = audit.Index(audit.load())
stands = []
for cat, p, hide, state, name in out:
    i, d, q = idx.closest(p, reach=12)
    stands.append(q if (q is not None and d > 1.0 and d < 12) else p)
with open(sys.argv[1], 'w', encoding='utf-8', newline='\r\n') as f:
    f.write('# Dark Souls Access places, made by tools\\places.py. category | x y z | stand x y z | hide flag | state flag | name\n')
    for (cat, p, hide, state, name), q in zip(out, stands):
        f.write('%s | %.2f %.2f %.2f | %.2f %.2f %.2f | %d | %d | %s\n' % (cat, p[0], p[1], p[2], q[0], q[1], q[2], hide, state, name))
print(len(out), 'places', collections.Counter(o[0] for o in out))
