"""Dark Souls FMG message tables from the archives.
usage: fmg.py list                         list the FMGs in item.msgbnd and menu.msgbnd
       fmg.py dump <archive> <name part> [filter]   e.g. fmg.py dump item 地名
"""
import struct, sys
import dvdbnd

def parse(d):
    groups, strings, table = struct.unpack_from('<iii', d, 0x0C)
    out = {}
    for g in range(groups):
        first, lo, hi = struct.unpack_from('<iii', d, 0x1C + g * 12)
        for i in range(hi - lo + 1):
            off = struct.unpack_from('<i', d, table + (first + i) * 4)[0]
            if off:
                e = off
                while d[e:e + 2] != b'\0\0': e += 2
                out[lo + i] = d[off:e].decode('utf-16le')
    return out

def archive(which):
    return dvdbnd.bnd3(dvdbnd.read('/msg/ENGLISH/%s.msgbnd.dcx' % which))

def table(which, part):
    """merge an FMG with its patch (パッチ) FMG, the patch winning."""
    base, patch = {}, {}
    for n, b in archive(which):
        leaf = n.split('\\')[-1][:-4]
        if leaf == part: base = parse(b)
        elif leaf == part + 'パッチ': patch = parse(b)
    base.update(patch)
    return base

if __name__ == '__main__':
    if sys.argv[1] == 'list':
        for w in ('item', 'menu'):
            for n, b in archive(w): print(w, n.split('\\')[-1], len(parse(b)))
    else:
        t = table(sys.argv[2], sys.argv[3]); flt = sys.argv[4].lower() if len(sys.argv) > 4 else ''
        for k, v in sorted(t.items()):
            if flt in v.lower() or flt in str(k): print(k, v.replace('\n', ' / '))
