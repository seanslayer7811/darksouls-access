// Dark Souls Access: a screen reader mod for Dark Souls: Prepare to Die Edition (Steam, DARKSOULS.exe 1.0.2.0).
// Loaded as a dinput8.dll proxy next to DARKSOULS.exe. Speaks through NVDA, or the Windows voice when NVDA
// is not running. The speech, logging and proxy code come from RE5 Access.
//
// How menus are read (see README "How it works"):
// The game's menus are EzMenu dialogs (RTTI class names like FrpgMenuDlgTitle). Every frame the game calls
// EzMenuDialog::Update(float) at 00784380 once for each open dialog, derived classes included. The mod
// detours that function, so it sees every open dialog on the game's own thread. Each dialog holds a vector
// of EzMenuDlgObj (dialog+0C pointer, +10 count); each object's shape is at +14, and a CMenuSystemText shape
// (vtable 0110677C) holds its text at +30 and its FMG message id at +38. Which item is selected is kept
// differently by each dialog class, so each class has a small reader.
#include <windows.h>
#include <sapi.h>
#include <dsound.h>
#include <float.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <queue>
#include <deque>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define VERSION "0.1"

static HMODULE self;
static std::wstring dllDir, dataDir, iniPath;
static std::mutex lock;
static HANDLE wake;
static bool debugLog;

// ---------- logging ----------
static std::mutex logLock;
static void Log(const std::string& line) {
    std::lock_guard<std::mutex> guard(logLock);
    HANDLE f = CreateFileW((dataDir + L"dsaccess.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char stamp[32]; wsprintfA(stamp, "%010u ", (unsigned)GetTickCount());
    std::string s = stamp + line + "\r\n"; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static void RotateLogs() {
    std::wstring cur = dataDir + L"dsaccess.log", p1 = dataDir + L"dsaccess-previous.log", p2 = dataDir + L"dsaccess-previous2.log";
    MoveFileExW(p1.c_str(), p2.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(cur.c_str(), p1.c_str(), MOVEFILE_REPLACE_EXISTING);
}
static void CrashLog(const char* text) {
    HANDLE f = CreateFileW((dataDir + L"dsaccess.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char s[400]; wsprintfA(s, "%010u %s\r\n", (unsigned)GetTickCount(), text); DWORD w; WriteFile(f, s, lstrlenA(s), &w, nullptr); CloseHandle(f);
}
static LPTOP_LEVEL_EXCEPTION_FILTER previousFilter;
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e) {
    static volatile LONG once; if (InterlockedExchange(&once, 1)) return previousFilter ? previousFilter(e) : EXCEPTION_CONTINUE_SEARCH;
    void* at = e->ExceptionRecord->ExceptionAddress; HMODULE m = nullptr; char mod[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m) && m) {
        GetModuleFileNameA(m, mod, MAX_PATH); char* slash = strrchr(mod, '\\'); if (slash) memmove(mod, slash + 1, strlen(slash));
    }
    char s[400]; wsprintfA(s, "CRASH code=%08X at %08X (%s+%X) thread=%u", e->ExceptionRecord->ExceptionCode, (DWORD)at, mod, (DWORD)at - (DWORD)m, GetCurrentThreadId());
    CrashLog(s);
    CONTEXT* c = e->ContextRecord;
    wsprintfA(s, "CRASH eax=%08X ebx=%08X ecx=%08X edx=%08X esi=%08X edi=%08X ebp=%08X esp=%08X", c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp); CrashLog(s);
    return previousFilter ? previousFilter(e) : EXCEPTION_CONTINUE_SEARCH;
}
static std::wstring Wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
static std::string Utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string u(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &u[0], n, nullptr, nullptr); return u;
}
static std::string Hex(DWORD v) { char b[16]; wsprintfA(b, "%08X", v); return b; }

// ---------- speech ----------
static std::wstring pendingSpeech;
static bool pendingInterrupt;
static void Speak(const std::wstring& text, bool interrupt = true) {
    if (text.empty()) return;
    { std::lock_guard<std::mutex> guard(lock);
      if (interrupt || pendingSpeech.empty()) { pendingSpeech = text; pendingInterrupt = interrupt; }
      else { wchar_t last = pendingSpeech.back(); pendingSpeech += (last == L'.' || last == L'?' || last == L'!' ? L" " : L". ") + text; } }
    SetEvent(wake);
}
static DWORD WINAPI SpeechWorker(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE nvda = LoadLibraryW((dllDir + L"nvdaControllerClient.dll").c_str());
    using SpeakFn = long(WINAPI*)(const wchar_t*); using VoidFn = long(WINAPI*)();
    auto speak = nvda ? (SpeakFn)GetProcAddress(nvda, "nvdaController_speakText") : nullptr;
    auto cancel = nvda ? (VoidFn)GetProcAddress(nvda, "nvdaController_cancelSpeech") : nullptr;
    auto running = nvda ? (VoidFn)GetProcAddress(nvda, "nvdaController_testIfRunning") : nullptr;
    ISpVoice* voice = nullptr;
    CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&voice);
    Log(speak ? "NVDA client loaded" : "NVDA client missing, Windows voice only");
    for (;;) {
        WaitForSingleObject(wake, INFINITE);
        std::wstring text; bool interrupt;
        { std::lock_guard<std::mutex> guard(lock); text.swap(pendingSpeech); interrupt = pendingInterrupt; }
        if (text.empty()) continue;
        Log(std::string("SPOKEN") + (interrupt ? "! " : " ") + Utf8(text));
        if (speak && (!running || running() == 0)) {
            if (interrupt && cancel) cancel();
            if (speak(text.c_str()) == 0) continue;
        }
        if (voice) voice->Speak(text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML | (interrupt ? SPF_PURGEBEFORESPEAK : 0), nullptr);
    }
}

// ---------- safe memory reads ----------
static bool Rd(DWORD addr, void* out, size_t n) {
    if (addr < 0x10000) return false;
    __try { memcpy(out, (const void*)addr, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static DWORD U32(DWORD addr) { DWORD v = 0; Rd(addr, &v, 4); return v; }
static int I32(DWORD addr) { int v = 0; Rd(addr, &v, 4); return v; }
static BYTE U8(DWORD addr) { BYTE v = 0; Rd(addr, &v, 1); return v; }
static std::wstring WStr(DWORD addr, int max = 256) {
    std::wstring s; wchar_t buf[64];
    while ((int)s.size() < max) {
        if (!Rd(addr + (DWORD)s.size() * 2, buf, sizeof buf)) break;
        for (wchar_t c : buf) { if (!c) return s; s += c; }
    }
    return s;
}
static std::string AStr(DWORD addr, int max = 160) {
    std::string s; char c;
    while ((int)s.size() < max && Rd(addr + (DWORD)s.size(), &c, 1) && c) s += c;
    return s;
}

// ---------- game layout (DARKSOULS.exe 1.0.2.0) ----------
static const DWORD EXE_TIMESTAMP = 0x557F2FD0;
static const DWORD DIALOG_UPDATE = 0x00784380;            // EzMenuDialog::Update(float), thiscall
static const BYTE DIALOG_UPDATE_BYTES[7] = { 0xD9, 0x44, 0x24, 0x04, 0x83, 0xEC, 0x18 };
static const DWORD VT_SYSTEM_TEXT = 0x0110677C;           // EzMenu::DynamicUI::CMenuSystemText

// RTTI: vtable[-1] -> CompleteObjectLocator, +0C -> TypeDescriptor, +08 -> mangled name ".?AVName@NS@@"
static std::string ClassName(DWORD vt) {
    DWORD col = U32(vt - 4); if (col < 0x01000000 || col >= 0x015C0000) return "";
    DWORD td = U32(col + 12); if (td < 0x01000000 || td >= 0x015C0000) return "";
    std::string n = AStr(td + 8);
    if (n.compare(0, 4, ".?AV") != 0) return "";
    n = n.substr(4); size_t at = n.find('@'); return at == std::string::npos ? n : n.substr(0, at);
}

struct TextItem { std::wstring text, raw; short x0, y0, x1, y1; DWORD color; int msgId; DWORD shape; };

// Message tags. FMG text can hold tags like <?pcenvValue01?> that the game fills in when it draws the text.
// MsgTagManImp (pointer at 0137D8B8) holds them: entries of 1C bytes from +4, each a wide name pointer
// and a wide value pointer.
static const DWORD MSG_TAG_MAN = 0x0137D8B8;
static std::wstring TagValue(const std::wstring& name) {
    DWORD man = U32(MSG_TAG_MAN); if (!man) return L"";
    for (int i = 0; i < 2000; i++) {
        DWORD e = man + 4 + i * 0x1C, n = U32(e);
        if (n < 0x01000000 || n >= 0x015C0000) break;
        if (WStr(n, 64) == name) return WStr(U32(e + 4));
    }
    return L"";
}
// FMG message tables. MsgMan (pointer at 013785DC) holds one FMG per category at +4 + category*4. In memory
// an FMG keeps its header: +0C group count, +14 pointer to the string table; groups of (first index, first
// id, last id) start at +1C, and each string table entry points at the wide string.
static const DWORD MSG_MAN = 0x013785DC;
static const int CAT_SYSMSG = 92;
static std::wstring FmgGet(int category, int id) {
    DWORD man = U32(MSG_MAN); if (!man || category < 0 || category > 200) return L"";
    DWORD f = U32(man + 4 + category * 4); if (!f) return L"";
    int groups = I32(f + 0x0C); DWORD table = U32(f + 0x14);
    if (groups <= 0 || groups > 100000) return L"";
    if (table < f) table += f;
    for (int g = 0; g < groups; g++) {
        int r[3]; if (!Rd(f + 0x1C + g * 12, r, sizeof r)) return L"";
        if (id < r[1] || id > r[2]) continue;
        DWORD s = U32(table + (r[0] + id - r[1]) * 4);
        if (!s) return L"";
        return WStr(s < f ? f + s : s);
    }
    return L"";
}
// Button glyphs (U+2460-U+2473 in the game's font) are dropped; U+246C is also used as the copyright sign.
static std::wstring Clean(const std::wstring& in, int depth = 0) {
    std::wstring s;
    for (size_t i = 0; i < in.size(); i++) {
        if (in[i] == L'<' && i + 1 < in.size() && in[i + 1] == L'?') {
            size_t e = in.find(L"?>", i + 2);
            if (e != std::wstring::npos) {
                std::wstring name = in.substr(i + 2, e - i - 2);
                size_t at = name.find(L'@');
                if (depth < 3 && at == std::wstring::npos) s += Clean(TagValue(name), depth + 1);
                else if (depth < 3 && name.compare(0, at, L"sysmsg") == 0) s += Clean(FmgGet(CAT_SYSMSG, _wtoi(name.c_str() + at + 1)), depth + 1);
                i = e + 1; continue;
            }
        }
        s += in[i];
    }
    std::wstring out;
    for (size_t i = 0; i < s.size(); i++) {
        wchar_t c = s[i];
        if (c >= 0x2460 && c <= 0x2473) continue;
        if (c == L'\n' || c == L'\r' || c == L'\t') c = L' ';
        if (c == L' ' && (out.empty() || out.back() == L' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

static int ChildCount(DWORD dlg) { int n = I32(dlg + 0x10); return (n < 0 || n > 512) ? 0 : n; }
static DWORD ChildObj(DWORD dlg, int i) { return U32(U32(dlg + 0x0C) + i * 4); }
// TMenuDynamicText<N> (one vtable per buffer size) keeps the same rectangle and colour fields; its text is
// a string object at +30 whose buffer pointer is at +34.
static bool IsDynamicText(DWORD vt) {
    static std::unordered_map<DWORD, bool> known;
    auto it = known.find(vt); if (it != known.end()) return it->second;
    bool yes = ClassName(vt).compare(0, 18, "?$TMenuDynamicText") == 0;
    known[vt] = yes; return yes;
}
static bool ShapeText(DWORD shape, TextItem& t) {
    DWORD vt = U32(shape);
    if (vt != VT_SYSTEM_TEXT) {
        if (vt < 0x01000000 || vt >= 0x015C0000 || !IsDynamicText(vt)) return false;
        short r[4]; if (!Rd(shape + 8, r, 8)) return false;
        t.x0 = r[0]; t.y0 = r[1]; t.x1 = r[2]; t.y1 = r[3];
        t.color = U32(shape + 0x18); t.msgId = -1; t.shape = shape;
        t.raw = WStr(U32(shape + 0x34)); t.text = Clean(t.raw);
        return true;
    }
    short r[4]; if (!Rd(shape + 8, r, 8)) return false;
    t.x0 = r[0]; t.y0 = r[1]; t.x1 = r[2]; t.y1 = r[3];
    t.color = U32(shape + 0x18); t.msgId = I32(shape + 0x38); t.shape = shape;
    t.raw = WStr(U32(shape + 0x30));
    t.text = Clean(t.raw);
    return true;
}
static bool ChildText(DWORD dlg, int i, TextItem& t) {
    if (i < 0 || i >= ChildCount(dlg)) return false;
    return ShapeText(U32(ChildObj(dlg, i) + 0x14), t);
}
static std::wstring ChildString(DWORD dlg, int i) { TextItem t; return ChildText(dlg, i, t) ? t.text : L""; }

// ---------- dialogs ----------
struct DlgState {
    DWORD vt = 0; std::string cls; DWORD firstSeen = 0, lastSeen = 0; bool dumped = false;
    int lastSel = INT_MIN; std::wstring lastText, lastTab, lastDesc; DWORD lastPoll = 0;
    std::vector<DWORD> snap; std::unordered_map<int, int> changes;
};
static std::unordered_map<DWORD, DlgState> dialogs;   // touched only on the game's menu thread

static void DumpDialog(DWORD dlg, DlgState& st) {
    int n = ChildCount(dlg);
    char head[160]; sprintf_s(head, "DUMP %s@%08X children=%d flags e0=%d e4=%d", st.cls.c_str(), dlg, n, U8(dlg + 0xE0), I32(dlg + 0xE4));
    Log(head);
    for (int i = 0; i < n; i++) {
        DWORD obj = ChildObj(dlg, i), shape = U32(obj + 0x14);
        TextItem t;
        if (ShapeText(shape, t)) {
            char b[200]; sprintf_s(b, "  [%d] text (%d,%d)-(%d,%d) color=%08X id=%d: ", i, t.x0, t.y0, t.x1, t.y1, t.color, t.msgId);
            Log(b + Utf8(t.text) + (t.raw != t.text ? "   raw: " + Utf8(t.raw) : ""));
        } else if (debugLog) {
            std::string c = ClassName(U32(shape));
            if (c != "CMenuNullShape" && c != "CMenuMonoRect") { char b[120]; sprintf_s(b, "  [%d] %s obj=%08X shape=%08X", i, c.c_str(), obj, shape); Log(b); }
        }
    }
}

// Logs dword fields of a menu dialog that change between frames, to find where a dialog keeps its cursor.
// Only small integers are logged, and a field that keeps changing (a timer) is ignored after 12 changes.
static void DiffDialog(DWORD dlg, DlgState& st) {
    const int N = 0x800 / 4;
    std::vector<DWORD> cur(N);
    if (!Rd(dlg, cur.data(), N * 4)) return;
    if (st.snap.size() == (size_t)N) {
        for (int i = 1; i < N; i++) {
            if (cur[i] == st.snap[i]) continue;
            int a = (int)st.snap[i], b = (int)cur[i];
            if (a < -2 || a > 4096 || b < -2 || b > 4096) continue;
            int& count = st.changes[i]; if (++count > 12) continue;
            char s[160]; sprintf_s(s, "DIFF %s@%08X +%03X: %d -> %d", st.cls.c_str(), dlg, i * 4, a, b); Log(s);
        }
    }
    st.snap.swap(cur);
}

#include "readers.inc"
#include "sound.inc"
#include "nav.inc"
#include "guide.inc"
#include "scan.inc"
#include "guideloop.inc"

static void OnDialogUpdateInner(DWORD dlg) {
    DWORD now = GetTickCount(), vt = U32(dlg);
    DlgState& st = dialogs[dlg];
    if (st.vt != vt) { st = DlgState(); st.vt = vt; st.cls = ClassName(vt); }
    bool fresh = !st.lastSeen || now - st.lastSeen > 400;
    if (fresh) { st.firstSeen = now; st.dumped = false; st.lastSel = INT_MIN; st.lastText.clear(); st.lastTab.clear(); st.lastDesc.clear(); if (st.cls.compare(0, 4, "Frpg") == 0) Log("OPEN " + st.cls + "@" + Hex(dlg)); }
    st.lastSeen = now;
    const ClassInfo* ci = FindClass(st.cls);
    // Some dialogs get a one-frame update while hidden (the choice list when character creation opens), so a
    // dialog is read only once it has been updated for 150 ms.
    if (ci && now - st.firstSeen >= 150) ReadList(dlg, st, *ci);
    if (st.cls == "FrpgMenuDlgGeneral" && now - st.firstSeen >= 150) ReadGeneral(dlg, st);
    if (now - st.firstSeen >= 150) { if (IsGuideMenu(st.cls)) menuSeen = now; if (IsAnnounced(st.cls)) Announce(dlg, st); }
    if (!st.dumped && now - st.firstSeen > 600) { st.dumped = true; if (debugLog || st.cls.compare(0, 4, "Frpg") == 0) DumpDialog(dlg, st); }
    static const char* const steady[] = { "FrpgMenuDlgMovieDisplay", "FrpgMenuDlgFadePlate", "FrpgMenuDlgSaveIcon", "FrpgMenuDlgCaption", "FrpgMenuDlgGeneralOwner" };
    bool isSteady = false; for (auto s : steady) if (st.cls == s) isSteady = true;
    if (debugLog && !isSteady && st.cls.compare(0, 4, "Frpg") == 0) DiffDialog(dlg, st);
    // forget dialogs that have not been updated for a while (their memory gets reused)
    static DWORD lastSweep; if (now - lastSweep > 5000) { lastSweep = now;
        for (auto it = dialogs.begin(); it != dialogs.end();) { if (now - it->second.lastSeen > 5000) it = dialogs.erase(it); else ++it; } }
}
static void __cdecl OnDialogUpdate(DWORD dlg) {
    static volatile LONG faults;
    __try { OnDialogUpdateInner(dlg); }
    __except (EXCEPTION_EXECUTE_HANDLER) { if (InterlockedIncrement(&faults) <= 5) CrashLog("fault while reading a dialog (ignored)"); }
}

static DWORD dialogUpdateResume = DIALOG_UPDATE + 7;
static std::recursive_mutex hookLock; // the game updates menus on one thread; this guards against a second one
static void __cdecl OnDialogUpdateLocked(DWORD dlg) { std::lock_guard<std::recursive_mutex> guard(hookLock); OnDialogUpdate(dlg); }
__declspec(naked) static void DialogUpdateDetour() {
    __asm {
        pushad
        pushfd
        push ecx
        call OnDialogUpdateLocked
        add esp, 4
        popfd
        popad
        fld dword ptr [esp + 4]
        sub esp, 0x18
        jmp dword ptr [dialogUpdateResume]
    }
}

// ---------- startup ----------
static bool InstallHooks() {
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS32*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != EXE_TIMESTAMP) { Log("Unknown DARKSOULS.exe build " + Hex(nt->FileHeader.TimeDateStamp) + "; menus will not be read"); return false; }
    BYTE* at = (BYTE*)DIALOG_UPDATE;
    if (memcmp(at, DIALOG_UPDATE_BYTES, 7) != 0) { Log("Dialog update code differs; not hooked"); return false; }
    DWORD old; VirtualProtect(at, 7, PAGE_EXECUTE_READWRITE, &old);
    at[0] = 0xE9; *(DWORD*)(at + 1) = (DWORD)&DialogUpdateDetour - (DWORD)(at + 5); at[5] = 0x90; at[6] = 0x90;
    VirtualProtect(at, 7, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 7);
    Log("Dialog update hooked");
    return true;
}

static void Start() {
    wchar_t path[MAX_PATH]; GetModuleFileNameW(self, path, MAX_PATH);
    dllDir = path; dllDir = dllDir.substr(0, dllDir.find_last_of(L'\\') + 1);
    iniPath = dllDir + L"dsaccess.ini";
    wchar_t local[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    dataDir = (n ? std::wstring(local) : dllDir) + L"\\Dark Souls Access\\";
    CreateDirectoryW(dataDir.c_str(), nullptr);
    RotateLogs();
    SetUnhandledExceptionFilter(CrashFilter);
    Log("Dark Souls Access " VERSION " starting");
    if (!GetPrivateProfileIntW(L"DarkSoulsAccess", L"Enabled", 1, iniPath.c_str())) { Log("Disabled in dsaccess.ini"); return; }
    debugLog = GetPrivateProfileIntW(L"DarkSoulsAccess", L"Debug", 0, iniPath.c_str()) != 0;
    wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CloseHandle(CreateThread(nullptr, 0, SpeechWorker, nullptr, 0, nullptr));
    InstallHooks();
    StartGuide();
    Speak(L"Dark Souls Access loaded");
}

// ---------- dinput8 proxy ----------
using DI8Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID riid, LPVOID* out, LPUNKNOWN outer) {
    static DI8Create real = [] {
        wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
        HMODULE m = LoadLibraryW((std::wstring(sys) + L"\\dinput8.dll").c_str());
        return m ? (DI8Create)GetProcAddress(m, "DirectInput8Create") : nullptr;
    }();
    return real ? real(inst, ver, riid, out, outer) : E_FAIL;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        self = h; DisableThreadLibraryCalls(h);
        { HMODULE pinned = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)&DllMain, &pinned); }
        Start();
    } else if (reason == DLL_PROCESS_DETACH) {
        CrashLog("Game closing");
    }
    return TRUE;
}
