"""Write dsaccess-goals.txt, the guide's objectives, from the maps' MSB files and the game's params.
usage: route.py <out.txt>

Main objectives, each with sub-objectives. Each sub-objective names where it is by something in a map (a part, a region, an item lot's part) so positions come
from the game's data. Done: an event flag (boss killed, bell rung, door opened, item picked up), or 0 = when
you come within the radius. Boss and bell flags: SoulMemory Boss.cs / KnownFlag.cs, DS-Gadget; the Asylum
Demon's 16 is also set beside its entity in m18_01's event script. Door flags: the MSB's ObjAct EventFlagID.
Item flags: ItemLotParam getItemFlagId.
"""
import sys, struct
import msb, params

_maps = {}
def M(mid):
    if mid not in _maps: _maps[mid] = msb.load(mid)
    return _maps[mid]
def part(mid, name):
    for p in M(mid)['parts']:
        if p['name'] == name: return p['pos']
    raise KeyError(mid + ' part ' + name)
def region(mid, name):
    for r in M(mid)['regions']:
        if r['name'].replace('　', ' ').strip() == name: return r['pos']
    raise KeyError(mid + ' region ' + name)
def objact(mid, name):
    m = M(mid)
    for e in m['events']:
        if e['type'] == 'ObjAct' and e['name'] == name:
            oe, opi, prm, st, _, flag = struct.unpack_from('<iihbbi', e['data'].ljust(16, b'\0'))
            return m['parts'][opi]['pos'], flag
    raise KeyError(mid + ' objact ' + name)
def treasure(mid, lot):
    m = M(mid)
    for e in m['events']:
        if e['type'] == 'Treasure' and struct.unpack_from('<i', e['data'], 8)[0] == lot:
            tp = struct.unpack_from('<i', e['data'], 4)[0]
            l = params.lot(lot)
            return m['parts'][tp]['pos'], l['flag'], l['items'][0][0]
    raise KeyError(mid + ' lot %d' % lot)
def up(p, dy=0.0): return (p[0], p[1] + dy, p[2])

# ---- main objectives and their sub-objectives ----
# A main objective opens once the mains it needs are done, so several can be open at once (both Bells of
# Awakening; the four Lord Souls) and you choose the order in the scanner. It's done when its flag is set, or
# when all its sub-objectives are. A sub-objective is done by its flag, or (b<warp>) once you've rested at that
# bonfire, or (0) when you come within its radius.
mains = []   # [key, requires, flag, name, [subs]]
def MAIN(key, requires, flag, name):
    mains.append([key, requires, flag, name, []])
def G(mapid, pos, radius, flag, text):
    mains[-1][4].append((mapid, pos, radius, flag, text))

A = 'm18_01_00_00'
MAIN('asylum', [], 0, 'Escape the Northern Undead Asylum')
key, keyflag, keyname = treasure(A, 1810000)
G(1801, key, 1.2, keyflag, 'Pick up the %s on the floor of your cell. Press the action button when the prompt says Pick up.' % keyname)
door, doorflag = objact(A, 'ObjAct 牢屋扉03')
G(1801, door, 1.5, doorflag, 'Open your cell door: walk to it and press the action button.')
G(1801, part(A, 'o0200_0000'), 2.5, 'b1812960', 'Go along the corridor, up the ladder to the courtyard, and light the bonfire there.')
G(1801, (3.2, 198.1, -10.0), 3.0, 0, 'Go through the big double doors into the great hall.')
G(1801, region(A, 'event ボス部屋脱出判定'), 2.0, 0, 'The Asylum Demon drops in. Do not fight it now: run through the open gate on the left side of the hall.')
G(1801, part(A, 'o0200_0001'), 2.5, 'b1812961', 'Follow the passage to the next bonfire, and light it.')
# Done once you carry the key Oscar gives (item 2012, Undead Asylum F2 East Key), not just by walking there.
G(1801, region(A, 'event NPC命尽きる判定'), 3.0, 'i2012', 'Go up the stairs to the upper floor. A boulder rolls down; step aside. Behind the wall it breaks, talk to the wounded knight, Oscar, with the action button: he gives you the Estus Flask and a key.')
# Done on the balcony past the fog (the game's own move target there), not beside the fog: it takes the action button.
G(1801, region(A, 'event ボス部屋（地上） 移動目標'), 1.5, 0, 'Go along the upper floor to the fog door above the great hall. Face the fog and press the action button to walk through it, onto the balcony.')
G(1801, part(A, 'c2232_0000'), 4.0, 16, 'Walk off the ledge onto the Asylum Demon below to strike it as you land, then defeat it.')
# Done once you're outside past the door (the hint message there), not just beside it while it's shut.
G(1801, region(A, 'チュートリアルメッセージ_ヒント03'), 3.0, 0, 'Open the big door at the far end of the hall with the Big Pilgrim\'s Key, and go out through it.')
G(1801, region(A, 'event 崖の先'), 3.0, 0, 'Go up the path outside to the cliff edge and wait there: a giant crow carries you away.')

F, B = 'm10_02_00_00', 'm10_01_00_00'
MAIN('bell1', ['asylum'], 11010700, 'Ring the first Bell of Awakening, in Undead Parish')
G(1002, part(F, 'o0200_0000'), 3.0, 'b1022960', 'Light the bonfire in Firelink Shrine.')
G(1001, region(B, 'SFX 光の壁 CP1'), 3.0, 0, 'Climb out of Firelink Shrine to Undead Burg: up the stone stairs past the aqueduct.')
G(1001, region(B, 'SFX 光の壁 中ボス1前'), 2.5, 0, 'Make your way through Undead Burg to the top of the watchtower, to the fog door onto the bridge.')
G(1001, region(B, 'event 中ボス部屋 戦闘開始'), 6.0, 11010901, 'Defeat the Taurus Demon on the bridge.')
G(1001, region(B, 'SFX 光の壁 ボス前'), 2.5, 0, 'Cross the Hellkite bridge to Undead Parish and climb to the church roof, to the fog door.')
G(1001, region(B, 'event ボス部屋 戦闘開始'), 8.0, 3, 'Defeat the Bell Gargoyles on the church roof.')
lever, _ = objact(B, 'ObjAct 教会鐘レバー')
G(1001, lever, 2.0, 11010700, 'Climb the bell tower and pull the lever to ring the bell.')

MAIN('bell2', ['asylum'], 11400200, 'Ring the second Bell of Awakening, below Blighttown')
G(1001, region(B, 'event 中ボス2 戦闘開始'), 6.0, 11010902, 'Go down to Lower Undead Burg and defeat the Capra Demon. Its door opens with the Basement Key.')
G(1000, region('m10_00_00_00', 'SFX 光の壁 ボス前'), 8.0, 2, 'Go through the Depths and defeat the Gaping Dragon.')
G(1400, region('m14_00_00_00', 'event ボス部屋 戦闘開始'), 8.0, 9, 'Go down through Blighttown and defeat Chaos Witch Quelaag.')
lever2, _ = objact('m14_00_00_00', 'ObjAct 鐘レバー')
G(1400, lever2, 2.0, 11400200, 'Go past Quelaag\'s lair and pull the lever to ring the bell.')

MAIN('sens', ['bell1', 'bell2'], 11, 'Climb Sen\'s Fortress')
G(1500, region('m15_00_00_00', 'event ボス部屋 ボス戦闘開始'), 8.0, 11, 'Climb Sen\'s Fortress and defeat the Iron Golem on the roof. Then stay on the roof: a pair of batwing demons carry you to Anor Londo.')

MAIN('anor', ['sens'], 50000090, 'Anor Londo: receive the Lordvessel')
G(1501, region('m15_01_00_00', 'event ボス部屋 戦闘開始'), 10.0, 12, 'Cross Anor Londo to the cathedral and defeat Ornstein and Smough.')
G(1501, region('m15_01_00_00', 'SFX 光の壁 ボス後1'), 3.0, 50000090, 'Go on to Princess Gwynevere\'s chamber and receive the Lordvessel. Then place it at the altar in Firelink Shrine.')

MAIN('kings', ['anor'], 13, 'Lord Soul: the Four Kings, in the Abyss below New Londo')
G(1200, region('m12_00_00_01', 'event ボス部屋 戦闘開始'), 8.0, 5, 'In Darkroot Garden, defeat the Great Grey Wolf Sif, for the Covenant of Artorias that lets you walk in the Abyss.')
G(1600, region('m16_00_00_00', 'SFX 光の壁 ボス前'), 8.0, 13, 'Drain New Londo Ruins, open the seal, and defeat the Four Kings in the Abyss.')

MAIN('nito', ['anor'], 7, 'Lord Soul: Gravelord Nito, in the Tomb of the Giants')
G(1300, region('m13_00_00_00', 'SFX 光の壁 ボス前'), 8.0, 6, 'Go down through the Catacombs and defeat Pinwheel.')
G(1301, region('m13_01_00_00', 'SFX 光の壁 ボス前'), 8.0, 7, 'Go down through the Tomb of the Giants and defeat Gravelord Nito.')

MAIN('seath', ['anor'], 14, 'Lord Soul: Seath the Scaleless, in the Crystal Cave')
G(1700, region('m17_00_00_00', 'SFX 光の壁 ボス前'), 8.0, 14, 'Go through the Duke\'s Archives and the Crystal Cave and defeat Seath the Scaleless.')

MAIN('izalith', ['anor'], 10, 'Lord Soul: the Bed of Chaos, in Lost Izalith')
G(1401, region('m14_01_00_00', 'SFX 光の壁 ボス前'), 8.0, 10, 'Go through the Demon Ruins to Lost Izalith and defeat the Bed of Chaos.')

MAIN('gwyn', ['kings', 'nito', 'seath', 'izalith'], 15, 'Link the fire: defeat Gwyn, Lord of Cinder')
G(1800, region('m18_00_00_00', 'SFX 光の壁 ボス前'), 8.0, 15, 'Go down through the Kiln of the First Flame and defeat Gwyn, Lord of Cinder.')

# ---- bonfires on the way, inside each main ----
# A leg longer than 200 m between two sub-objectives is broken at the bonfires its route passes (within 10 m,
# at least 80 m apart), so each step ends somewhere you can rest. Boss-arena bonfires (entity ending 950) are
# left out. Reaching one counts.
from areas import AREA, area_name
bonfires = {}
for mid in AREA:
    for p in M(mid)['parts']:
        if p['name'].startswith('o0200') and p['entity'] > 0 and p['entity'] % 1000 != 950:
            key_ = (round(p['pos'][0]), round(p['pos'][1]), round(p['pos'][2]))
            bonfires.setdefault(key_, (p['pos'], area_name(mid, p['pos']), int(mid[1:3]) * 100 + int(mid[4:6])))
import math
import checkroute as cr
allpos = [s[1] for m in mains for s in m[4]]
for m in mains:
    subs = m[4]; out = [subs[0]]
    for i in range(1, len(subs)):
        a, b = subs[i - 1][1], subs[i][1]
        ca, _ = cr.nearest(a); cb, _ = cr.nearest(b)
        if ca >= 0 and cb >= 0 and cr.comp[ca] == cr.comp[cb]:
            path = cr.astar(ca, cb, want_path=True)
            if path:
                along = [0.0]
                for k in range(1, len(path)): along.append(along[-1] + math.dist(path[k - 1], path[k]))
                length = along[-1]
                if length > 200:
                    found = []
                    for pos, name, mapid in bonfires.values():
                        best = min(range(len(path)), key=lambda k: math.dist((path[k][0], path[k][2]), (pos[0], pos[2])) + abs(path[k][1] - pos[1]))
                        if math.dist((path[best][0], path[best][2]), (pos[0], pos[2])) < 10 and abs(path[best][1] - pos[1]) < 4:
                            if 60 < along[best] < length - 60 and all(math.dist(pos, q) > 15 for q in allpos):
                                found.append((along[best], pos, name, mapid))
                    found.sort(); last = 0.0
                    for d, pos, name, mapid in found:
                        if d - last < 80: continue
                        last = d
                        out.append((mapid, pos, 4.0, 0, 'On the way: go to the bonfire in %s, and light it.' % name))
        out.append(subs[i])
    m[4] = out

# Where to stand, as for places: a target off the walkable mesh by more than 1 m gets the nearest walkable point.
import audit
idx = audit.Index(audit.load())
def stand(p):
    i, d, q = idx.closest(p, reach=12)
    return q if (q is not None and 1.0 < d < 12) else p
with open(sys.argv[1], 'w', encoding='utf-8', newline='\r\n') as f:
    f.write('# Dark Souls Access objectives, made by tools\\route.py.\n')
    f.write('# main | key | needs (keys, or -) | done flag | name\n# sub | map | x y z | stand x y z | radius | done | text\n')
    for key_, req, flag, name, subs in mains:
        f.write('main | %s | %s | %d | %s\n' % (key_, ','.join(req) or '-', flag, name))
        for mapid, p, r, done, text in subs:
            q = stand(p)
            f.write('sub | %d | %.2f %.2f %.2f | %.2f %.2f %.2f | %.1f | %s | %s\n' % (mapid, p[0], p[1], p[2], q[0], q[1], q[2], r, done, text))
print(len(mains), 'main objectives,', sum(len(m[4]) for m in mains), 'sub-objectives')
for m in mains: print(m[0], len(m[4]), m[3])
