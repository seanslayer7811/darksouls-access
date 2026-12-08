"""List a dialog's DlgObjs: dlg.py <dialog_addr_hex> [vector_offset_hex=8]"""
import sys, struct
sys.argv, args = sys.argv[:1], sys.argv[1:]
from mem import u32, cls, wstr, read, rtti

dlg = int(args[0], 16); voff = int(args[1], 16) if len(args) > 1 else 8
vec = u32(dlg + voff + 4); n = u32(dlg + voff + 8)
print('dialog', hex(dlg), cls(dlg), 'objs', n)
for i in range(n):
    o = u32(vec + i * 4)
    owner, shape, oid = u32(o + 0x10), u32(o + 0x14), u32(o + 0x18)
    sc = cls(shape) or '?'
    extra = ''
    d = read(shape, 0x100) or b''
    for j in range(0, len(d) - 3, 4):
        v = struct.unpack_from('<I', d, j)[0]
        if 0x10000 < v < 0x7fff0000 and not (0x400000 <= v < 0x15c2000):
            w = wstr(v, 60)
            if len(w) >= 2 and all(32 <= ord(c) < 0xff00 for c in w): extra += ' +%x->"%s"' % (j, w)
    print('%2d obj %08x id %3d %-50s shape %08x%s' % (i, o, oid if oid < 100000 else -1, cls(o), shape, ' ' + sc + extra))
