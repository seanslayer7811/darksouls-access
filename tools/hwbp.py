"""Attach to DARKSOULS.exe, set a hardware breakpoint, log hits, detach.
usage: hwbp.py <hexaddr> <seconds> [w|rw|x] [len]

DO NOT USE ON A GAME YOU CARE ABOUT. It crashed the game twice on 2026-11-08: once a minute after an execute
breakpoint run, and once right after a write breakpoint run (exception 80000004, single step, at the watched
code: a breakpoint stayed armed on a thread after detaching). Prefer the mod's Debug=1 log (DIFF/DUMP lines).
"""
import ctypes, ctypes.wintypes as W, sys, struct, time, subprocess

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
k32.OpenThread.restype = W.HANDLE

def pid():
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq DARKSOULS.exe', '/FO', 'CSV', '/NH'], capture_output=True, text=True).stdout
    return int(out.split(',')[1].strip('"'))

CTX_SIZE = 716
FLAGS = 0x10000 | 0x1 | 0x2 | 0x10
OFF = dict(Dr0=4, Dr6=20, Dr7=24, Edi=156, Esi=160, Ebx=164, Edx=168, Ecx=172, Eax=176, Ebp=180, Eip=184, Esp=196)

def getctx(h):
    buf = (ctypes.c_ubyte * CTX_SIZE)(); struct.pack_into('<I', buf, 0, FLAGS)
    if not k32.Wow64GetThreadContext(h, buf): return None
    return buf

def setbp(h, addr, rw, ln):
    c = getctx(h)
    if c is None: return False
    struct.pack_into('<I', c, 0, FLAGS)
    if addr is None:
        struct.pack_into('<I', c, OFF['Dr7'], 0)
    else:
        struct.pack_into('<I', c, OFF['Dr0'], addr)
        lenbits = {1: 0, 2: 1, 4: 3}[ln]
        struct.pack_into('<I', c, OFF['Dr7'], 1 | (rw << 16) | (lenbits << 18))
    struct.pack_into('<I', c, OFF['Dr6'], 0)
    return bool(k32.Wow64SetThreadContext(h, c))

def main():
    addr = int(sys.argv[1], 16); secs = float(sys.argv[2])
    rw = {'w': 1, 'rw': 3, 'x': 0}[sys.argv[3] if len(sys.argv) > 3 else 'w']
    ln = int(sys.argv[4]) if len(sys.argv) > 4 else (1 if rw == 0 else 4)
    p = pid()
    if not k32.DebugActiveProcess(p): print('attach failed', ctypes.get_last_error()); return
    k32.DebugSetProcessKillOnExit(False)
    threads = {}
    ev = (ctypes.c_ubyte * 256)()
    hits = {}
    global ecxs; ecxs = {}
    t_end = time.time() + secs
    armed = False
    try:
        while time.time() < t_end:
            if not k32.WaitForDebugEvent(ev, 100): continue
            code, epid, tid = struct.unpack_from('<III', ev, 0)
            status = 0x00010002  # DBG_CONTINUE
            if code == 3:  # create process
                k32.CloseHandle(ctypes.c_void_p(struct.unpack_from('<Q', ev, 16)[0]))
                threads[tid] = struct.unpack_from('<Q', ev, 32)[0]
            elif code == 2:
                threads[tid] = struct.unpack_from('<Q', ev, 16)[0]
                if armed: setbp(ctypes.c_void_p(threads[tid]), addr, rw, ln)
            elif code == 4:
                threads.pop(tid, None)
            elif code == 6:
                h = struct.unpack_from('<Q', ev, 16)[0]
                if h: k32.CloseHandle(ctypes.c_void_p(h))
            elif code == 1:
                exc = struct.unpack_from('<I', ev, 16)[0]
                if exc in (0x80000003, 0x4000001F) and not armed:
                    for t, h in threads.items(): setbp(ctypes.c_void_p(h), addr, rw, ln)
                    armed = True
                    print('armed on', len(threads), 'threads', flush=True)
                elif exc in (0x80000004, 0x4000001E):
                    h = threads.get(tid)
                    c = getctx(ctypes.c_void_p(h)) if h else None
                    if c:
                        regs = {k: struct.unpack_from('<I', c, o)[0] for k, o in OFF.items()}
                        key = regs['Eip']
                        if rw == 0:  # execute bp: count distinct ecx, then step over by setting RF flag
                            ecxs.setdefault(regs['Ecx'], 0); ecxs[regs['Ecx']] += 1
                            ef = struct.unpack_from('<I', c, 192)[0]
                            struct.pack_into('<I', c, 192, ef | 0x10000)
                            struct.pack_into('<I', c, OFF['Dr6'], 0); k32.Wow64SetThreadContext(ctypes.c_void_p(h), c)
                            k32.ContinueDebugEvent(epid, tid, status); continue
                        if key not in hits or hits[key][0] < 3:
                            print('hit eip=%08x eax=%08x ecx=%08x edx=%08x ebx=%08x esi=%08x edi=%08x ebp=%08x esp=%08x tid=%d' % (
                                regs['Eip'], regs['Eax'], regs['Ecx'], regs['Edx'], regs['Ebx'], regs['Esi'], regs['Edi'], regs['Ebp'], regs['Esp'], tid), flush=True)
                            # stack snapshot
                            buf = ctypes.create_string_buffer(64); got = ctypes.c_size_t()
                            hp = k32.OpenProcess(0x10, False, p)
                            if k32.ReadProcessMemory(hp, ctypes.c_void_p(regs['Esp']), buf, 64, ctypes.byref(got)):
                                print('   stack', ' '.join('%08x' % v for v in struct.unpack('<16I', buf.raw)), flush=True)
                            k32.CloseHandle(hp)
                        hits.setdefault(key, [0])[0] += 1
                        struct.pack_into('<I', c, OFF['Dr6'], 0); k32.Wow64SetThreadContext(ctypes.c_void_p(h), c)
                else:
                    status = 0x80010001  # DBG_EXCEPTION_NOT_HANDLED
            k32.ContinueDebugEvent(epid, tid, status)
    finally:
        for t, h in threads.items(): setbp(ctypes.c_void_p(h), None, 0, 4)
        # drain pending events briefly
        for _ in range(20):
            if not k32.WaitForDebugEvent(ev, 10): break
            code, epid, tid = struct.unpack_from('<III', ev, 0)
            st = 0x00010002
            if code == 1 and struct.unpack_from('<I', ev, 16)[0] not in (0x80000004, 0x4000001E, 0x80000003, 0x4000001F): st = 0x80010001
            k32.ContinueDebugEvent(epid, tid, st)
        print('detach', bool(k32.DebugActiveProcessStop(p)))
        for k, v in hits.items(): print('eip %08x count %d' % (k, v[0]))
        if ecxs:
            from mem import cls
            for k, v in sorted(ecxs.items()): print('ecx %08x count %d %s' % (k, v, cls(k)))

main()
