"""GameParam reader (PARAM files in GameParam.parambnd.dcx).
usage: params.py list | params.py lot <id>...
PARAM (DS1): +0x00 u32 strings offset, +0x04 u16 data start, +0x06 u16, +0x08 u16 paramdef version,
+0x0A u16 row count, +0x0C char[32] param type; rows from +0x30: u32 id, u32 data offset, u32 name offset.
"""
import struct, sys
import dvdbnd, fmg

_bnd = None
def files():
    global _bnd
    if _bnd is None:
        _bnd = {n.split('\\')[-1]: b for n, b in dvdbnd.bnd3(dvdbnd.read('/param/GameParam/GameParam.parambnd.dcx'))}
    return _bnd

def rows(name):
    d = files()[name]
    count = struct.unpack_from('<H', d, 0x0A)[0]
    out = {}
    for i in range(count):
        rid, off, _ = struct.unpack_from('<III', d, 0x30 + i * 12)
        out[rid] = (d, off)
    return out

# ItemLotParam (DS1): lotItemId01-08 i32 at 0x00, lotItemCategory01-08 i32 at 0x20, lotItemBasePoint01-08 u16
# at 0x40, cumulateLotPoint01-08 u16 at 0x50, getItemFlagId01-08 i32 at 0x60, getItemFlagId i32 at 0x80,
# cumulateNumFlagId i32 at 0x84, cumulateNumMax u8 at 0x88, lotItem_Rarity u8 at 0x89, lotItemNum01-08 u8 at 0x8A.
CATS = {0: ('武器名', 'weapon'), 0x10000000: ('防具名', 'armor'), 0x20000000: ('アクセサリ名', 'ring'), 0x40000000: ('アイテム名', 'goods')}
_names = {}
def item_name(cat, iid):
    t = CATS.get(cat)
    if not t: return '?'
    if t[0] not in _names: _names[t[0]] = fmg.table('item', t[0])
    n = _names[t[0]].get(iid)
    if n is None and cat == 0: n = _names[t[0]].get(iid - iid % 100)
    return n or '?%d' % iid

def lot(lid):
    r = rows('ItemLotParam.param').get(lid)
    if not r: return None
    d, o = r
    ids = struct.unpack_from('<8i', d, o); cats = struct.unpack_from('<8i', d, o + 0x20)
    flags = struct.unpack_from('<8i', d, o + 0x60); flag = struct.unpack_from('<i', d, o + 0x80)[0]
    nums = struct.unpack_from('<8B', d, o + 0x8A)
    items = [(item_name(cats[k] & 0xF0000000, ids[k]), nums[k]) for k in range(8) if ids[k] > 0]
    raw = [(cats[k] & 0xF0000000, ids[k], item_name(cats[k] & 0xF0000000, ids[k])) for k in range(8) if ids[k] > 0]
    return {'items': items, 'raw': raw, 'flag': flag, 'flags': [f for f in flags if f > 0]}

if __name__ == '__main__':
    if sys.argv[1] == 'list':
        for n in sorted(files()): print(n)
    else:
        for a in sys.argv[2:]: print(a, lot(int(a)))
