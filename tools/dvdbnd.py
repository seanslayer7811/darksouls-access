"""Read files out of Dark Souls PTDE's dvdbnd archives (BHD5 headers, unencrypted).
usage: dvdbnd.py has <path>...            does the archive have these paths?
       dvdbnd.py get <path> <outfile>      extract one file (DCX is unpacked)
Paths look like /map/MapStudio/m18_01_00_00.msb (the game's map:/ root is /map).
"""
import struct, sys, zlib, os

GAME = r"C:\Program Files (x86)\Steam\steamapps\common\Dark Souls Prepare to Die Edition\DATA"

def path_hash(p):
    h = 0
    for c in p.lower().replace('\\', '/'):
        h = (h * 37 + ord(c)) & 0xFFFFFFFF
    return h

_index = None
def index():
    global _index
    if _index is None:
        _index = {}
        for n in range(4):
            bhd = open(os.path.join(GAME, 'dvdbnd%d.bhd5' % n), 'rb').read()
            magic, _, ver, size, nb, boff = struct.unpack_from('<4siiiii', bhd, 0)
            assert magic == b'BHD5'
            for b in range(nb):
                cnt, off = struct.unpack_from('<ii', bhd, boff + b * 8)
                for e in range(cnt):
                    h, sz, fo = struct.unpack_from('<IIQ', bhd, off + e * 16)
                    _index[h] = (n, fo, sz)
    return _index

def read(path):
    ent = index().get(path_hash(path))
    if not ent: return None
    n, fo, sz = ent
    with open(os.path.join(GAME, 'dvdbnd%d.bdt' % n), 'rb') as f:
        f.seek(fo); data = f.read(sz)
    return undcx(data)

def undcx(data):
    if data[:4] != b'DCX\0': return data
    # DCX: header blocks DCS (sizes) and DCP (method) then DCA, then zlib stream
    i = data.find(b'DCS\0'); usize, csize = struct.unpack_from('>II', data, i + 4)
    j = data.find(b'DCA\0'); hdr = struct.unpack_from('>I', data, j + 4)[0]
    raw = data[j + hdr: j + hdr + csize]
    return zlib.decompress(raw)

def bnd3(data):
    """BND3 binder -> list of (name, bytes)."""
    assert data[:4] == b'BND3', data[:4]
    fmt = int('{:08b}'.format(data[0x0C])[::-1], 2)  # BND3 stores its format bits reversed
    count = struct.unpack_from('<i', data, 0x10)[0]
    out = []; pos = 0x20
    for _ in range(count):
        size = struct.unpack_from('<i', data, pos + 4)[0]
        off = struct.unpack_from('<i', data, pos + 8)[0]
        p = pos + 12; fid = None; name = None
        if fmt & 0x02: fid = struct.unpack_from('<i', data, p)[0]; p += 4
        if fmt & 0x0C:
            no = struct.unpack_from('<i', data, p)[0]; p += 4
            name = data[no:data.index(b'\0', no)].decode('shift_jis', 'replace')
        if fmt & 0x20: p += 4  # uncompressed size
        out.append((name or str(fid), data[off:off + size]))
        pos = p
    return out

if __name__ == '__main__':
    if sys.argv[1] == 'has':
        for p in sys.argv[2:]:
            e = index().get(path_hash(p)); print(p, e)
    elif sys.argv[1] == 'get':
        d = read(sys.argv[2]); open(sys.argv[3], 'wb').write(d); print(len(d), d[:16])
