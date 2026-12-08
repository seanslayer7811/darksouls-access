"""Static helpers over DARKSOULS.exe. usage:
 dis.py d <va> [count]        disassemble
 dis.py back <va> [bytes]     disassemble from va-bytes (tries to sync)
 dis.py xref <va>             find call/jmp rel32 and absolute imm32 references to va
 dis.py imm <hexval>          find instructions containing imm32 value (raw byte search)
"""
import sys, struct, capstone
EXE = r"C:\Program Files (x86)\Steam\steamapps\common\Dark Souls Prepare to Die Edition\DATA\DARKSOULS.exe"
data = open(EXE, 'rb').read()
pe = struct.unpack_from('<I', data, 0x3c)[0]
nsec = struct.unpack_from('<H', data, pe + 6)[0]
opt = struct.unpack_from('<H', data, pe + 20)[0]
BASE = 0x400000
secs = []
for i in range(nsec):
    o = pe + 24 + opt + i * 40
    name = data[o:o+8].rstrip(b'\0').decode()
    vsz, va, rsz, raw = struct.unpack_from('<IIII', data, o + 8)
    secs.append((name, BASE + va, vsz, raw, rsz))

def off(v):
    for n, va, vsz, raw, rsz in secs:
        if va <= v < va + max(vsz, rsz): return raw + v - va
    return None

def va_of(o):
    for n, va, vsz, raw, rsz in secs:
        if raw <= o < raw + rsz: return va + o - raw
    return None

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)

def dis(v, count=40):
    o = off(v)
    for i, ins in enumerate(md.disasm(data[o:o + count * 15], v)):
        if i >= count: break
        print('%08x  %-24s %s %s' % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))

if __name__ == '__main__':
    c = sys.argv[1]
    if c == 'd':
        dis(int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 40)
    elif c == 'back':
        v = int(sys.argv[2], 16); b = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0x60
        dis(v - b, b // 2 + 10)
    elif c == 'xref':
        tgt = int(sys.argv[2], 16)
        text = [s for s in secs if s[0] == '.text'][0]
        _, tva, tvsz, traw, trsz = text
        import re
        # rel32 calls/jmps
        for m in re.finditer(rb'[\xe8\xe9]', data[traw:traw + trsz]):
            o = traw + m.start()
            src = va_of(o)
            rel = struct.unpack_from('<i', data, o + 1)[0]
            if src + 5 + rel == tgt: print('%08x %s' % (src, 'call' if data[o] == 0xe8 else 'jmp'))
        pat = struct.pack('<I', tgt)
        i = data.find(pat)
        while i >= 0:
            print('abs %08x (%s)' % (va_of(i) or 0, [s[0] for s in secs if s[3] <= i < s[3] + s[4]]))
            i = data.find(pat, i + 1)
    elif c == 'imm':
        pat = struct.pack('<I', int(sys.argv[2], 16))
        i = data.find(pat)
        while i >= 0:
            print('%08x' % (va_of(i) or 0)); i = data.find(pat, i + 1)
    elif c == 'str':  # va of an ascii string
        s = sys.argv[2].encode() + b'\0'
        i = data.find(s)
        while i >= 0:
            print('%08x' % va_of(i)); i = data.find(s, i + 1)
