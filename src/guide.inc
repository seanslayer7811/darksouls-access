// ---------- the guide: objectives and beacons ----------
// A Last of Us style guide (ported from RE5 Access): the route to the current objective over the game's nav
// meshes, beacons along it every few metres, a ping from the next beacon's direction, and L3 to face it.
//
// Where everything comes from (DARKSOULS.exe 1.0.2.0, Steam release; addresses from DS-Gadget, DSCM and
// DarkSoulsScripting, each checked in the running game):
// - Player: ChrIns = [[[0137DC70]+4]+0]; its movement module [+28], position module [+1C]: heading f32 at +4,
//   position f32 x y z at +10 (metres, Y up, the same world space as the maps' MSB files). 0 while loading.
// - Map: [0137E204] +A13 area (world) byte, +A12 block byte (18 and 1 for m18_01, the Asylum).
// - Camera: ChrFollowCam = [[[0137D6DC]+3C]+60]; +100 position, +144 yaw (0 facing +Z, atan2(dx, dz)). The
//   game rebuilds the yaw every frame (writes at 00F06C46 and 00F0795B), so the camera is turned by feeding the
//   right stick through a hook on the game's import of XInputGetState.
// - Event flags: [[0137D7D4]+0]; see FlagSet.
// - Objectives: dsaccess-goals.txt (made by tools\route.py from the maps' MSB and the game's params).
// - Nav mesh: dsaccess-nav.bin (tools\buildnav.py).

static const DWORD WORLD_CHR_MAN = 0x0137DC70, MAP_STATE = 0x0137E204, CAM_ROOT = 0x0137D6DC, FLAGS_ROOT = 0x0137D7D4,
                   GAME_DATA_MAN = 0x01378700;

static DWORD PlayerIns() { return U32(U32(U32(WORLD_CHR_MAN) + 4)); }
// A write to the game's memory (false if the address isn't writable).
static bool Wr(DWORD a, const void* v, size_t n) { if (!a) return false; __try { memcpy((void*)(uintptr_t)a, v, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
// Infinite health: the game's own debug switches. PlayerNoDead (a bool at 13784D2) keeps you from dying, and
// the character's flags at ChrIns+3C4 (20h no death, 40h no damage) keep your health from falling; health
// lost anyway is put back to full.
static const DWORD PLAYER_NO_DEAD = 0x13784D2;
static void SetGodMode(DWORD ins, bool on) {
    BYTE b = on ? 1 : 0; Wr(PLAYER_NO_DEAD, &b, 1);
    if (!ins) return;
    DWORD f = U32(ins + 0x3C4), nf = on ? (f | 0x60) : (f & ~0x60u);
    if (nf != f) Wr(ins + 0x3C4, &nf, 4);
    if (on) { int hp = I32(ins + 0x2D4), maxHp = I32(ins + 0x2D8); if (hp > 0 && maxHp > 0 && hp < maxHp && maxHp < 100000) Wr(ins + 0x2D4, &maxHp, 4); }
}
static bool PlayerPos(V3& p, float& heading) {
    DWORD ins = PlayerIns(); if (!ins) return false;
    DWORD t = U32(U32(ins + 0x28) + 0x1C); if (!t) return false;
    float h; if (!Rd(t + 4, &h, 4) || !Rd(t + 0x10, &p, 12)) return false;
    heading = h;
    return !(p.x == 0 && p.y == 0 && p.z == 0) && _finite(p.x) && _finite(p.y) && _finite(p.z);
}
static int CurrentMap() { DWORD u = U32(MAP_STATE); return u ? U8(u + 0xA13) * 100 + U8(u + 0xA12) : -1; }
static DWORD FollowCam() { return U32(U32(U32(CAM_ROOT) + 0x3C) + 0x60); }
static bool CamYaw(float& yaw) { DWORD c = FollowCam(); return c && Rd(c + 0x144, &yaw, 4) && _finite(yaw); }
static int PlayerHP() { DWORD ins = PlayerIns(); return ins ? I32(ins + 0x2D4) : 0; }
static std::wstring CharName() { DWORD g = U32(U32(GAME_DATA_MAN) + 8); return g ? WStr(g + 0xA0, 16) : L""; }

// Event flag N: its 8 digits are group, area (3), section, number (3). The flag is bit (31 - number % 32) of
// the dword at base + group offset + area index * 500h + section * 80h + (number / 32) * 4 (DS-Gadget).
static bool FlagSet(int id) {
    if (id <= 0) return false;
    char s[16]; sprintf_s(s, "%08d", id);
    int group;
    switch (s[0]) { case '0': group = 0; break; case '1': group = 0x500; break; case '5': group = 0x5F00; break;
                    case '6': group = 0xB900; break; case '7': group = 0x11300; break; default: return false; }
    static const int areas[] = { 0, 100, 101, 102, 110, 120, 121, 130, 131, 132, 140, 141, 150, 151, 160, 170, 180, 181 };
    int a = (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0'), ai = -1;
    for (int i = 0; i < 18; i++) if (areas[i] == a) ai = i;
    if (ai < 0) return false;
    int n = atoi(s + 5);
    DWORD f = U32(U32(FLAGS_ROOT)); if (!f) return false;
    DWORD v = U32(f + group + ai * 0x500 + (s[4] - '0') * 0x80 + (n / 32) * 4);
    return (v >> (31 - n % 32)) & 1;
}

// ---- objectives ----
// dsaccess-goals.txt (tools\route.py): main objectives, each followed by its sub-objectives.
//   main | key | needs (keys of other mains, or -) | done flag | name
//   sub | map | x y z | stand x y z | radius | done | text
// A main opens once the mains it needs are done, so several can be open at once and you choose which to
// follow in the scanner. A sub-objective is done by its event flag, or (b<warp ID>) once you've rested at that
// bonfire, or (0) when you come within its radius. "stand" is where the beacons end: the nearest walkable spot
// to x y z when that is off the nav mesh (a lever on a wall).
struct Goal { int map; V3 p, stand; float radius; int flag; int bonfire; int item; std::wstring text; int main; };
struct MainGoal { std::string key; std::vector<std::string> needs; int flag; std::wstring name; int first = 0, count = 0; };
static std::vector<Goal> goals;
static std::vector<MainGoal> mainGoals;
static bool LoadGoals(const std::wstring& path) {
    FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\r' || line[0] == '\n') continue;
        if (!strncmp(line, "main", 4)) {
            MainGoal m; char key[64] = "", needs[256] = "", name[1000] = "";
            if (sscanf_s(line, "main | %63s | %255s | %d | %999[^\r\n]", key, (unsigned)sizeof key, needs, (unsigned)sizeof needs, &m.flag, name, (unsigned)sizeof name) < 4) continue;
            m.key = key; m.name = Wide(name); m.first = (int)goals.size();
            if (strcmp(needs, "-")) for (char* t = strtok(needs, ","); t; t = strtok(nullptr, ",")) m.needs.push_back(t);
            mainGoals.push_back(m);
        } else if (!strncmp(line, "sub", 3) && !mainGoals.empty()) {
            Goal g{}; char text[1500] = "", done[32] = "";
            if (sscanf_s(line, "sub | %d | %f %f %f | %f %f %f | %f | %31s | %1499[^\r\n]", &g.map, &g.p.x, &g.p.y, &g.p.z, &g.stand.x, &g.stand.y, &g.stand.z,
                         &g.radius, done, (unsigned)sizeof done, text, (unsigned)sizeof text) < 10) continue;
            if (done[0] == 'b') g.bonfire = atoi(done + 1); else if (done[0] == 'i') g.item = atoi(done + 1); else g.flag = atoi(done);
            g.text = Wide(text); g.main = (int)mainGoals.size() - 1;
            goals.push_back(g); mainGoals.back().count++;
        }
    }
    fclose(f);
    return !goals.empty();
}

// ---- input: the game's XInputGetState, through its import table ----
struct XPad { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
struct XState { DWORD packet; XPad pad; };
using XGetFn = DWORD(WINAPI*)(DWORD, XState*);
static XGetFn realXGet;
static std::atomic<int> injectRX{ 0 };
static std::atomic<DWORD> injectUntil{ 0 }, userRXTick{ 0 };
static std::atomic<int> userRXMax{ 0 };   // your right stick's largest push since the last log line
static std::atomic<WORD> padButtons{ 0 };
static std::atomic<int> padRX{ 0 }, padLX{ 0 }, padLY{ 0 }, padRest{ 0 };
static std::atomic<DWORD> padTick{ 0 };
// Test input (TestKeys=1 only): left stick and buttons fed in by the test file, as if pressed on a controller.
static std::atomic<int> testLX{ 0 }, testLY{ 0 }, testRX{ 0 };
static std::atomic<WORD> testButtons{ 0 };
static std::atomic<bool> testNeutral{ false };   // neutral 1: the real controller's sticks are ignored (testing only)
// The scanner (scan.inc) holds the D-pad while it's on: kept here for it, hidden from the game.
static std::atomic<bool> scannerOn{ false };
static std::atomic<WORD> scanPad{ 0 };
static DWORD WINAPI XGetHook(DWORD i, XState* s) {
    DWORD r = realXGet(i, s);
    if (i == 0 && s && (testLX || testLY || testButtons || testRX) && r != 0) {   // no controller: make one
        memset(s, 0, sizeof *s); r = 0;
    }
    if (r == 0 && s && i == 0) {
        padButtons = s->pad.buttons | testButtons; padRX = s->pad.rx; padLX = s->pad.lx; padLY = s->pad.ly; padTick = GetTickCount();
        // L3's camera turn: the right stick is fed only while the guide keeps renewing it (injectUntil, 150 ms),
        // and never against your own stick: moving it at all past a small dead zone ends the turn at once.
        DWORD now = GetTickCount();
        // A stick that drifts rests off centre (one here sat at 8,150 untouched): its resting value is learnt
        // (steady within 1,500 for a second, and under 12,000), and only a move 6,000 away from it is you.
        static int restRX = 0, lastRX = 0; static DWORD steadySince = 0;
        int v = s->pad.rx;
        if (abs(v - lastRX) < 1500) { if (!steadySince) steadySince = now; else if (now - steadySince > 1000 && abs(v) < 12000) restRX = v; }
        else steadySince = 0;
        lastRX = v;
        int dev = abs(v) >= 12000 ? abs(v) : abs(v - restRX);
        if (dev >= 6000) { if (injectRX) injectRX = 0; userRXTick = now; if (dev > abs((int)userRXMax)) userRXMax = v; }
        padRest = restRX;
        int rx = injectRX;
        if (rx && now < injectUntil && dev < 6000) s->pad.rx = (SHORT)rx;
        if (testNeutral) { s->pad.lx = s->pad.ly = s->pad.rx = s->pad.ry = 0; padLX = padLY = 0; }   // tests: a stuck real stick ignored
        if (testLX || testLY) { s->pad.lx = (SHORT)testLX; s->pad.ly = (SHORT)testLY; padLX = s->pad.lx; padLY = s->pad.ly; }
        if (testRX) s->pad.rx = (SHORT)testRX;
        s->pad.buttons |= testButtons;
        if (scannerOn) { scanPad = s->pad.buttons & 0x000F; s->pad.buttons &= ~0x000F; }
        if (testButtons) s->packet++;
    }
    return r;
}
static bool HookImport(const char* dll, const char* func, WORD ordinal, void* hook, void** real) {
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS32*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; imp++) {
        if (_stricmp((char*)(base + imp->Name), dll) != 0) continue;
        auto names = (IMAGE_THUNK_DATA32*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto slots = (IMAGE_THUNK_DATA32*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            bool match = (names->u1.Ordinal & IMAGE_ORDINAL_FLAG32) ? IMAGE_ORDINAL32(names->u1.Ordinal) == ordinal
                : strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData))->Name, func) == 0;
            if (!match) continue;
            DWORD old; VirtualProtect(&slots->u1.Function, 4, PAGE_READWRITE, &old);
            *real = (void*)slots->u1.Function; slots->u1.Function = (DWORD)hook;
            VirtualProtect(&slots->u1.Function, 4, old, &old);
            return true;
        }
    }
    return false;
}

// ---- helpers ----
static float Wrap(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }
static float YawTo(const V3& from, const V3& to) { return atan2f(to.x - from.x, to.z - from.z); }
static std::wstring Direction(float rel) {   // rel: radians, positive = to the right
    float a = fabsf(rel) * 57.29578f; const wchar_t* side = rel > 0 ? L"right" : L"left";
    if (a < 20) return L"ahead"; if (a < 70) return std::wstring(L"ahead ") + side; if (a < 110) return side;
    if (a < 160) return std::wstring(L"behind ") + side; return L"behind";
}
static std::wstring Meters(float m) { int n = (int)(m + 0.5f); return n <= 1 ? L"1 meter" : std::to_wstring(n) + L" meters"; }
static std::wstring Height(float dy) {
    if (dy > 2.5f) return L", " + Meters(dy) + L" up"; if (dy < -2.5f) return L", " + Meters(-dy) + L" down"; return L"";
}

// Menus that pause the guide (it says nothing and doesn't turn the camera while one is open).
static std::atomic<DWORD> menuSeen{ 0 };
static const char* const kGuideMenus[] = { "FrpgMenuDlgStartTab", "FrpgMenuDlgInventory", "FrpgMenuDlgEquip", "FrpgMenuDlgEquipment",
    "FrpgMenuDlgStatus", "FrpgMenuDlgIngameStatus", "FrpgMenuDlgGeneral", "FrpgMenuDlgEnvOption", "FrpgMenuDlgKeyOption",
    "FrpgMenuDlgPcOption", "FrpgMenuDlgDispOption", "FrpgMenuDlgSoulStatusUp", "FrpgMenuDlgBasicShop", "FrpgMenuDlgSellShop",
    "FrpgMenuDlgFixShop", "FrpgMenuDlgCustomShopSimple", "FrpgMenuDlgEquipCustomShop", "FrpgMenuDlgRepository",
    "FrpgMenuDlgSubMenu", "FrpgMenuDlgInvenCmdMenu", "FrpgMenuDlgYesNoMsgbox", "FrpgMenuDlgTitle", "FrpgMenuDlgCharacterSeat",
    "FrpgMenuDlgProfileSelect", "FrpgMenuDlgBloodMsgList", "FrpgMenuDlgItemSelect" };
static bool IsGuideMenu(const std::string& cls) { for (auto m : kGuideMenus) if (cls == m) return true; return false; }

// ---- progress ----
// A goal with a flag is done when the flag is set. A goal reached by walking is remembered in dsaccess.ini
// under [Progress-<character name>], so it stays done after the game restarts. A set flag of a later goal
// also means every goal before it is done (a save loaded mid-game).
// Goals are kept by where they are (whole metres, "x:y:z" separated by spaces), not by their number, so a
// changed goals file doesn't mix up what was done. A bonfire that appears in two goals counts for both.
static std::vector<char> reached;
static std::wstring progressKey;
static std::wstring GoalKey(const Goal& g) { wchar_t b[64]; swprintf_s(b, L"%d:%d:%d", (int)floorf(g.p.x + 0.5f), (int)floorf(g.p.y + 0.5f), (int)floorf(g.p.z + 0.5f)); return b; }
static void LoadReached() {
    reached.assign(goals.size(), 0);
    wchar_t buf[16384] = L""; GetPrivateProfileStringW(progressKey.c_str(), L"Reached", L"", buf, 16384, iniPath.c_str());
    std::wstring all = L" " + std::wstring(buf) + L" ";
    for (size_t i = 0; i < goals.size(); i++) if (all.find(L" " + GoalKey(goals[i]) + L" ") != std::wstring::npos) reached[i] = 1;
}
static void SaveReached() {
    std::wstring s; for (size_t i = 0; i < reached.size(); i++) if (reached[i]) { if (!s.empty()) s += L" "; s += GoalKey(goals[i]); }
    WritePrivateProfileStringW(progressKey.c_str(), L"Reached", s.c_str(), iniPath.c_str());
}
// The bonfire you last rested at: its warp ID (the bonfire's entity ID + 1000, e.g. 1812960 for the
// Asylum courtyard), [GameMan 013784A0] + B04 (DS-Gadget LastBonfire).
static int LastBonfire() { DWORD g = U32(0x013784A0); return g ? I32(g + 0xB04) : 0; }
// A sub-objective's own state: its flag, its bonfire rested at, or reached.
// Goods you carry: the inventory at [[01378700]+8]: +2C8 slot count, +2CC slots of 1Ch bytes (+3 category,
// 40h goods; +4 item ID; +8 count). Read at most once a second.
static bool HasGoods(int id) {
    static std::vector<int> held; static DWORD lastRead;
    DWORD now = GetTickCount();
    if (now - lastRead > 1000) {
        lastRead = now; held.clear();
        DWORD g = U32(U32(GAME_DATA_MAN) + 8); int n = g ? I32(g + 0x2C8) : 0; DWORD a = g ? U32(g + 0x2CC) : 0;
        if (a && n > 0 && n <= 4096) {
            std::vector<BYTE> buf((size_t)n * 0x1C);
            if (Rd(a, buf.data(), buf.size()))
                for (int k = 0; k < n; k++) { const BYTE* e = &buf[(size_t)k * 0x1C]; if ((e[3] & 0xF0) == 0x40 && *(const int*)(e + 8) > 0) held.push_back(*(const int*)(e + 4)); }
        }
    }
    return std::find(held.begin(), held.end(), id) != held.end();
}
static bool OwnDone(int i) {
    const Goal& g = goals[i];
    if (g.flag) return FlagSet(g.flag);
    if (g.item) return HasGoods(g.item);
    if (g.bonfire && !reached[i] && LastBonfire() == g.bonfire) { reached[i] = 1; SaveReached(); }
    return reached[i] != 0;
}
static bool MainDone(int m);
// Done: its own state, or a later sub-objective of the same main is done (you got past it), or its main is.
static bool GoalDone(int i) {
    if (OwnDone(i)) return true;
    const MainGoal& m = mainGoals[goals[i].main];
    for (int k = i + 1; k < m.first + m.count; k++) if (OwnDone(k)) return true;
    return m.flag && FlagSet(m.flag);
}
// A main is done when its flag is set, or its last sub-objective is done, or a main that needs it has begun
// (you rested at the Firelink bonfire: you've left the Asylum, wherever the crow picked you up).
static bool MainDone(int m) {
    const MainGoal& M = mainGoals[m];
    if (M.flag && FlagSet(M.flag)) return true;
    if (M.count && OwnDone(M.first + M.count - 1)) return true;
    for (auto& J : mainGoals) {
        if (std::find(J.needs.begin(), J.needs.end(), M.key) == J.needs.end()) continue;
        if (J.flag && FlagSet(J.flag)) return true;
        for (int k = J.first; k < J.first + J.count; k++) if (OwnDone(k)) return true;
    }
    return false;
}
static bool MainOpen(int m) {
    if (MainDone(m)) return false;
    for (auto& n : mainGoals[m].needs) for (size_t j = 0; j < mainGoals.size(); j++) if (mainGoals[j].key == n && !MainDone((int)j)) return false;
    return true;
}
// The main you follow (chosen in the scanner; kept per character as Main= in dsaccess.ini), else the first open
// one. A sub-objective picked in the scanner is followed until it's done.
static std::atomic<int> chosenMain{ -1 }, chosenSub{ -1 };
static void SaveChosenMain() {
    int m = chosenMain; WritePrivateProfileStringW(progressKey.c_str(), L"Main", m >= 0 ? Wide(mainGoals[m].key).c_str() : L"", iniPath.c_str());
}
static void LoadChosenMain() {
    wchar_t buf[64] = L""; GetPrivateProfileStringW(progressKey.c_str(), L"Main", L"", buf, 64, iniPath.c_str());
    chosenMain = -1; chosenSub = -1;
    for (size_t j = 0; j < mainGoals.size(); j++) if (Wide(mainGoals[j].key) == buf) chosenMain = (int)j;
}
static int CurrentMain() {
    int m = chosenMain;
    if (m >= 0 && m < (int)mainGoals.size() && MainOpen(m)) return m;
    for (size_t j = 0; j < mainGoals.size(); j++) if (MainOpen((int)j)) return (int)j;
    return -1;
}
static std::atomic<int> testGoal{ -1 };
static int CurrentGoal() {
    int t = testGoal;
    if (t >= 0 && t < (int)goals.size()) { if (!GoalDone(t)) return t; testGoal = -1; }
    int m = CurrentMain(); if (m < 0) return -1;
    int s = chosenSub;
    if (s >= 0 && s < (int)goals.size() && goals[s].main == m && !GoalDone(s)) return s;
    chosenSub = -1;
    const MainGoal& M = mainGoals[m];
    for (int k = M.first; k < M.first + M.count; k++) if (!GoalDone(k)) return k;
    return -1;
}

static Mesh* world;

static std::atomic<bool> testKeys{ false };
// ---- test input (TestKeys=1) ----
// %LOCALAPPDATA%\Dark Souls Access\test-input.txt holds commands, one per line, run in order; the file is
// deleted once read. stick LX LY MS | rstick RX MS | button NAME MS | wait MS | follow SECONDS (walk toward
// the next beacon as a player following the pings would).
// goal N makes objective N the current one until it's done (-1 ends that). god 1|0: infinite health on or off.
// While following, a ladder is climbed: when the game's prompt names a ladder the action button is pressed, and
// up the rungs the stick is held up (or down).
struct TestCmd { std::string op; int a = 0, b = 0, c = 0; };
static std::deque<TestCmd> testQueue;
static DWORD testUntil = 0, followUntil = 0;
static std::atomic<int> testGod{ -1 };   // god 1/0: infinite health on/off, as numpad 1 (-1: no change asked)
static std::atomic<int> testBossHp{ -1 }; // bosshp P: the boss in the fight now set to P percent health (testing only)
static WORD ButtonBit(const char* n) {
    static const struct { const char* n; WORD b; } t[] = { {"UP",1},{"DOWN",2},{"LEFT",4},{"RIGHT",8},{"START",0x10},{"BACK",0x20},{"L3",0x40},{"R3",0x80},
        {"LB",0x100},{"RB",0x200},{"A",0x1000},{"B",0x2000},{"X",0x4000},{"Y",0x8000} };
    for (auto& e : t) if (!_stricmp(e.n, n)) return e.b;
    return 0;
}
static void TestInput(DWORD now) {
    std::wstring path = dataDir + L"test-input.txt";
    FILE* f = nullptr;
    if (!_wfopen_s(&f, path.c_str(), L"rb") && f) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            char op[32] = "", name[32] = ""; int a = 0, b = 0, c = 0; TestCmd t;
            if (sscanf_s(line, "%31s", op, (unsigned)sizeof op) != 1) continue;
            t.op = op;
            if (t.op == "button") { sscanf_s(line, "%*s %31s %d", name, (unsigned)sizeof name, &b); t.a = ButtonBit(name); t.b = b; }
            else { sscanf_s(line, "%*s %d %d %d", &a, &b, &c); t.a = a; t.b = b; t.c = c; }
            testQueue.push_back(t);
        }
        fclose(f); DeleteFileW(path.c_str());
        Log("TEST queued " + std::to_string(testQueue.size()) + " commands");
    }
    if (testUntil && now < testUntil) return;
    if (testUntil) { testLX = 0; testLY = 0; testRX = 0; testButtons = 0; testUntil = 0; }
    if (followUntil && now < followUntil) return;
    if (followUntil) { followUntil = 0; testLX = 0; testLY = 0; Log("TEST follow ended"); }
    if (testQueue.empty()) return;
    TestCmd t = testQueue.front(); testQueue.pop_front();
    if (t.op == "stick") { testLX = t.a; testLY = t.b; testUntil = now + t.c; }
    else if (t.op == "rstick") { testRX = t.a; testUntil = now + t.b; }
    else if (t.op == "button") { testButtons = (WORD)t.a; testUntil = now + (t.b ? t.b : 150); }
    else if (t.op == "wait") { testUntil = now + t.a; }
    else if (t.op == "follow") { followUntil = now + t.a * 1000; Log("TEST follow " + std::to_string(t.a) + " s"); }
    else if (t.op == "goal") { testGoal = t.a; }
    else if (t.op == "god") { testGod = t.a ? 1 : 0; }
    else if (t.op == "bosshp") { testBossHp = t.a; }
    else if (t.op == "neutral") { testNeutral = t.a != 0; }
    Log("TEST " + t.op + " " + std::to_string(t.a) + " " + std::to_string(t.b));
}
