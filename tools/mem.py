"""Read-only memory inspection of DARKSOULS.exe.
usage: mem.py find-w <text> | find-a <text> | ptr <hexaddr> | dump <hexaddr> <len> | snap <name> | diff <a> <b> [mode]
"""
import ctypes, ctypes.wintypes as W, sys, struct, os, subprocess, pickle

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
PROCESS_QUERY_INFORMATION, PROCESS_VM_READ = 0x400, 0x10

class MBI(ctypes.Structure):
    _fields_ = [('BaseAddress', ctypes.c_void_p), ('AllocationBase', ctypes.c_void_p), ('AllocationProtect', W.DWORD),
                ('PartitionId', W.WORD), ('RegionSize', ctypes.c_size_t), ('State', W.DWORD), ('Protect', W.DWORD), ('Type', W.DWORD)]

def pid():
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq DARKSOULS.exe', '/FO', 'CSV', '/NH'], capture_output=True, text=True).stdout
    return int(out.split(',')[1].strip('"'))

H = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid())

def read(addr, n):
    buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
    if not k32.ReadProcessMemory(H, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)): return None
    return buf.raw[:got.value]

def regions(writable_only=False):
    a = 0; m = MBI()
    while a < 0x7fff0000 and k32.VirtualQueryEx(H, ctypes.c_void_p(a), ctypes.byref(m), ctypes.sizeof(m)):
        base = m.BaseAddress or 0
        if m.State == 0x1000 and not (m.Protect & 0x100) and m.Protect not in (1, 0):
            if not writable_only or m.Protect in (0x04, 0x40, 0x08, 0x80):
                yield base, m.RegionSize
        a = base + m.RegionSize

def search(pat, writable_only=False):
    for base, size in regions(writable_only):
        d = read(base, size)
        if not d: continue
        i = d.find(pat)
        while i >= 0:
            yield base + i
            i = d.find(pat, i + 1)

def u32(a): d = read(a, 4); return struct.unpack('<I', d)[0] if d else None

def wstr(a, n=200):
    d = read(a, n * 2) or b''
    s = d.decode('utf-16le', 'replace'); return s.split('\0')[0]

def astr(a, n=200):
    d = read(a, n) or b''
    return d.split(b'\0')[0].decode('latin1')

def rtti(vt):
    """class name for a vtable address, or None"""
    if not (0x01000000 <= vt < 0x015c0000): return None
    col = u32(vt - 4)
    if not col or not (0x01000000 <= col < 0x015c0000): return None
    td = u32(col + 12)
    if not td or not (0x01000000 <= td < 0x015c0000): return None
    n = astr(td + 8)
    return n if n.startswith('.?A') else None

def cls(obj):
    v = u32(obj)
    return rtti(v) if v else None

if __name__ == '__main__':
    cmd = sys.argv[1]
    snapdir = os.path.join(os.path.dirname(__file__), 'snaps')
    if cmd == 'find-w':
        for a in search(sys.argv[2].encode('utf-16le')): print('%08x' % a, repr(wstr(a - 0, 60)))
    elif cmd == 'find-a':
        for a in search(sys.argv[2].encode()): print('%08x' % a)
    elif cmd == 'ptr':
        for x in sys.argv[2:]:
            for a in search(struct.pack('<I', int(x, 16))): print('%s <- %08x' % (x, a))
    elif cmd == 'dump':
        a = int(sys.argv[2], 16); n = int(sys.argv[3], 0); d = read(a, n) or b''
        for i in range(0, len(d), 16):
            row = d[i:i+16]
            print('%08x  %s  %s' % (a + i, ' '.join('%08x' % v for v in struct.unpack('<%dI' % (len(row)//4), row[:len(row)//4*4])),
                  ''.join(chr(c) if 32 <= c < 127 else '.' for c in row)))
    elif cmd == 'objs':  # objs <hexaddr> <len>: annotate each dword that is a vtable or points to an object with RTTI
        a = int(sys.argv[2], 16); n = int(sys.argv[3], 0); d = read(a, n) or b''
        for i in range(0, len(d) // 4 * 4, 4):
            v = struct.unpack_from('<I', d, i)[0]
            note = rtti(v)
            if note: note = 'VTABLE ' + note
            elif 0x10000 < v < 0x7fff0000 and not (0x400000 <= v < 0x15c2000):
                c = cls(v)
                if c: note = '-> ' + c
                else:
                    w = wstr(v, 40)
                    if len(w) >= 3 and all(32 <= ord(ch) < 0x3000 for ch in w): note = '-> L"%s"' % w
            if note or os.environ.get('ALL'): print('%08x +%03x %08x %s' % (a + i, i, v, note or ''))
    elif cmd == 'wstr':
        print(repr(wstr(int(sys.argv[2], 16))))
    elif cmd == 'snap':
        os.makedirs(snapdir, exist_ok=True); snap = {}
        for base, size in regions(True):
            if size > 64 * 1024 * 1024: continue
            d = read(base, size)
            if d: snap[base] = d
        pickle.dump(snap, open(os.path.join(snapdir, sys.argv[2]), 'wb')); print('regions', len(snap), 'bytes', sum(map(len, snap.values())))
    elif cmd == 'ptrrange':  # ptrrange snap lo hi : dwords (aligned) whose value lies in [lo,hi]
        import numpy as np
        s = pickle.load(open(os.path.join(snapdir, sys.argv[2]), 'rb'))
        lo, hi = int(sys.argv[3], 16), int(sys.argv[4], 16)
        for base, d in sorted(s.items()):
            arr = np.frombuffer(d[:len(d) // 4 * 4], dtype='<u4')
            for i in np.nonzero((arr >= lo) & (arr <= hi))[0]:
                print('%08x -> %08x' % (base + int(i) * 4, int(arr[i])))
    elif cmd == 'pattern':  # pattern a0:A a1:B a2:C a3:A ... -> dwords equal within same label, different across labels
        import numpy as np
        specs = [s.split(':') for s in sys.argv[2:]]
        snaps = [pickle.load(open(os.path.join(snapdir, n), 'rb')) for n, _ in specs]
        labels = [l for _, l in specs]
        hits = []
        for base, d0 in snaps[0].items():
            ds = [s.get(base) for s in snaps]
            if any(d is None or len(d) != len(d0) for d in ds): continue
            arrs = [np.frombuffer(d[:len(d) // 4 * 4], dtype='<u4') for d in ds]
            mask = np.ones(len(arrs[0]), bool)
            for i in range(len(arrs)):
                for j in range(i + 1, len(arrs)):
                    mask &= (arrs[i] == arrs[j]) if labels[i] == labels[j] else (arrs[i] != arrs[j])
            for i in np.nonzero(mask)[0]: hits.append((base + int(i) * 4, [int(a[i]) for a in arrs]))
        print(len(hits))
        for h, v in hits[:300]: print('%08x' % h, ' '.join('%08x' % x for x in v))
    elif cmd == 'vals':  # vals name1=v1 name2=v2 ... : addresses (4-byte aligned, int32) whose value equals given value in each snapshot
        import numpy as np
        specs = [s.split('=') for s in sys.argv[2:]]
        snaps = [(pickle.load(open(os.path.join(snapdir, n), 'rb')), int(v)) for n, v in specs]
        dtype = '<i4'
        if os.environ.get('W') == '1': dtype = '<i1'
        hits = []
        for base, d0 in snaps[0][0].items():
            mask = None
            for s, v in snaps:
                d = s.get(base)
                if d is None or len(d) != len(d0): mask = None; break
                arr = np.frombuffer(d[:len(d) // 4 * 4] if dtype == '<i4' else d, dtype=dtype)
                m = arr == v
                mask = m if mask is None else mask & m
            if mask is None: continue
            step = 4 if dtype == '<i4' else 1
            for i in np.nonzero(mask)[0]: hits.append(base + int(i) * step)
        print(len(hits))
        for h in hits[:200]: print('%08x' % h, u32(h))
