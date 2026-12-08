"""Dark Souls (MSB1) map layout reader.
usage: msb.py <map id e.g. m18_01_00_00> [section] [filter]
"""
import struct, sys
import dvdbnd

PART_TYPES = {0: 'MapPiece', 1: 'Object', 2: 'Enemy', 3: 'Item', 4: 'Player', 5: 'Collision', 6: 'NPCWander',
              7: 'Protoboss', 8: 'Navmesh', 9: 'DummyObject', 10: 'DummyEnemy', 11: 'ConnectCollision'}
EVENT_TYPES = {0: 'Light', 1: 'Sound', 2: 'SFX', 3: 'Wind', 4: 'Treasure', 5: 'Generator', 6: 'Message',
               7: 'ObjAct', 8: 'SpawnPoint', 9: 'MapOffset', 10: 'Navmesh', 11: 'Environment', 12: 'PseudoMultiplayer'}
SHAPES = {0: 'Point', 1: 'Circle', 2: 'Sphere', 3: 'Cylinder', 4: 'Rect', 5: 'Box'}

def cstr(d, o):
    e = d.index(b'\0', o)
    return d[o:e].decode('shift_jis', 'replace')

def params(d):
    """yield (param name, [entry offsets]) for each of the 4 params."""
    pos = 0
    while True:
        ver, name_off, count = struct.unpack_from('<iii', d, pos)
        offs = list(struct.unpack_from('<%di' % count, d, pos + 12))
        yield cstr(d, name_off), offs[:-1]
        nxt = offs[-1]
        if not nxt: break
        pos = nxt

def load(map_id):
    d = dvdbnd.read('/map/MapStudio/%s.msb' % map_id)
    out = {'models': [], 'events': [], 'regions': [], 'parts': []}
    for name, offs in params(d):
        if name == 'MODEL_PARAM_ST':
            for o in offs:
                no, mtype, idx = struct.unpack_from('<iii', d, o)
                out['models'].append({'name': cstr(d, o + no), 'type': mtype})
        elif name == 'POINT_PARAM_ST':
            for o in offs:
                no, _, idx, shape = struct.unpack_from('<iiii', d, o)
                pos = struct.unpack_from('<3f', d, o + 0x10); rot = struct.unpack_from('<3f', d, o + 0x1C)
                shape_off, ent_off = struct.unpack_from('<ii', d, o + 0x30)
                size = ()
                if shape in (1, 2): size = struct.unpack_from('<f', d, o + shape_off)
                elif shape == 3: size = struct.unpack_from('<2f', d, o + shape_off)
                elif shape == 5: size = struct.unpack_from('<3f', d, o + shape_off)
                ent = struct.unpack_from('<i', d, o + ent_off)[0] if ent_off else -1
                out['regions'].append({'name': cstr(d, o + no), 'index': idx, 'shape': SHAPES.get(shape, shape), 'pos': pos, 'rot': rot, 'size': size, 'entity': ent})
        elif name == 'EVENT_PARAM_ST':
            for o in offs:
                no, eidx, etype, tidx, base_off, type_off = struct.unpack_from('<iiiiii', d, o)
                part_i, region_i, ent = struct.unpack_from('<iii', d, o + base_off)
                td = d[o + type_off: o + type_off + 0x40] if type_off else b''
                out['events'].append({'name': cstr(d, o + no), 'type': EVENT_TYPES.get(etype, etype), 'entity': ent, 'part': part_i, 'region': region_i, 'data': td})
        elif name == 'PARTS_PARAM_ST':
            for o in offs:
                no, ptype, tidx, model = struct.unpack_from('<iiii', d, o)
                pos = struct.unpack_from('<3f', d, o + 0x14); rot = struct.unpack_from('<3f', d, o + 0x20)
                ent_off, type_off = struct.unpack_from('<ii', d, o + 0x58)
                ent = struct.unpack_from('<i', d, o + ent_off)[0] if ent_off else -1
                td = d[o + type_off: o + type_off + 0x40] if type_off else b''
                out['parts'].append({'name': cstr(d, o + no), 'type': PART_TYPES.get(ptype, ptype), 'model': model, 'pos': pos, 'rot': rot, 'entity': ent, 'data': td})
    return out

if __name__ == '__main__':
    m = load(sys.argv[1])
    sec = sys.argv[2] if len(sys.argv) > 2 else None
    flt = sys.argv[3].lower() if len(sys.argv) > 3 else ''
    for k, items in m.items():
        if sec and k != sec: continue
        print('==', k, len(items))
        for e in items:
            s = ' '.join('%s=%s' % (a, ('(%.1f %.1f %.1f)' % b if isinstance(b, tuple) and len(b) == 3 else b)) for a, b in e.items() if a != 'data')
            if flt in s.lower(): print(' ', s)

