r"""Write dsaccess-locks.txt: every door that needs a key, and where the key is.
usage: locks.py <out.txt>
Line: door x y z | open flags (ObjAct flag, param pass flag) | key IDs (main, alternative) | key name |
      key x y z (stand) | key pickup flag | how to get it
ObjActParam rows are 20h bytes: +08 pass flag (set once unlocked), +12 u16 key item, +14 u16 alternative key
(2100, the Master Key, where it also works). Keys lying in the world come from the maps' Treasure events and
ItemLotParam; keys given by someone are listed by hand below.
"""
import sys, struct, collections
import msb, params, dvdbnd
from areas import AREA
import audit

GOODS = 0x40000000
# keys given rather than found: item -> (map, region or part name, how)
GIVEN = {2012: ('m18_01_00_00', 'event NPC命尽きる判定', 'Oscar, the wounded knight, gives it: talk to him with the action button.'),
         2011: ('m18_01_00_00', 'event ハンマーデーモン飛び降り済み地点1', 'The Asylum Demon drops it when you defeat it.'),
         2014: ('m10_01_00_00', 'event 中ボス2 戦闘開始', 'The Capra Demon drops it when you defeat it.'),
         2007: ('m10_00_00_00', 'SFX 光の壁 ボス前', 'The Gaping Dragon drops it when you defeat it.'),
         # Ingward, the healer in New Londo's tower (NpcParam 6180, 癒し手)
         2013: ('m16_00_00_00', 'c0000_0003', 'Ingward, the healer at the top of the tower, gives it: talk to him with the action button.')}

objact = params.rows('ObjActParam.param')
lots = params.rows('ItemLotParam.param')
# item lots holding each key
key_lots = collections.defaultdict(list)
for lid, (d, o) in lots.items():
    ids = struct.unpack_from('<8i', d, o); cats = struct.unpack_from('<8i', d, o + 0x20)
    for k in range(8):
        if ids[k] > 0 and (cats[k] & 0xF0000000) == GOODS and 2000 <= ids[k] < 2200: key_lots[ids[k]].append(lid)

# where each lot lies (treasure events)
lot_pos = {}
for mid in AREA:
    m = msb.load(mid)
    for e in m['events']:
        if e['type'] == 'Treasure':
            tp = struct.unpack_from('<i', e['data'], 4)[0]; lot = struct.unpack_from('<i', e['data'], 8)[0]
            # backup chests in Firelink (named 救済用, "for rescue") hold spare keys; the real spot wins
            if 0 <= tp < len(m['parts']) and '救済' not in e['name']: lot_pos.setdefault(lot, (mid, m['parts'][tp]['pos']))

idx = audit.Index(audit.load())
def stand(p):
    i, d, q = idx.closest(p, reach=12)
    return q if (q is not None and 1.0 < d < 12) else p

out = []
for mid in AREA:
    m = msb.load(mid)
    for e in m['events']:
        if e['type'] != 'ObjAct': continue
        oe, opi, prm, st, _, flag = struct.unpack_from('<iihbbi', e['data'].ljust(16, b'\0'))
        if prm < 0 or prm not in objact or not (0 <= opi < len(m['parts'])): continue
        d, o = objact[prm]
        passflag = struct.unpack_from('<I', d, o + 8)[0]
        key, alt = struct.unpack_from('<HH', d, o + 0x12)
        if not (2000 <= key < 2200): continue
        door = m['parts'][opi]['pos']
        name = params.item_name(GOODS, key)
        where, kflag, how = None, 0, ''
        if key in GIVEN:
            gm, gname, how = GIVEN[key]
            mm = msb.load(gm)
            for r in mm['regions'] + mm['parts']:
                if r['name'] == gname: where = r['pos']
        else:
            for lid in key_lots.get(key, []):
                if lid in lot_pos:
                    where = lot_pos[lid][1]; kflag = params.lot(lid)['flag']; how = 'It lies at the spot the beacons lead to: pick it up.'
                    break
        flags = '%d,%d' % (flag if flag > 0 else 0, passflag if passflag not in (0, 0xFFFFFFFF) else 0)
        keys = '%d,%d' % (key, alt if alt == 2100 else 0)
        if where is None:
            out.append((door, flags, keys, name, None, 0, 'Where to find it is not known to the guide.'))
        else:
            out.append((door, flags, keys, name, stand(where), kflag, how))

with open(sys.argv[1], 'w', encoding='utf-8', newline='\r\n') as f:
    f.write('# Dark Souls Access locked doors, made by tools\\locks.py.\n')
    f.write('# door x y z | open flags | key IDs | key name | key x y z | key pickup flag | how\n')
    for door, flags, keys, name, where, kflag, how in out:
        w = '%.2f %.2f %.2f' % where if where else '0 0 0'
        f.write('%.2f %.2f %.2f | %s | %s | %s | %s | %d | %s\n' % (door[0], door[1], door[2], flags, keys, name, w, kflag, how))
print(len(out), 'locked doors;', sum(1 for o in out if o[4] is None), 'with the key\'s place unknown')
for o in out: print(' %-28s door (%.0f %.0f %.0f) key at %s' % (o[3], *o[0], ('(%.0f %.0f %.0f)' % o[4]) if o[4] else 'unknown'))
