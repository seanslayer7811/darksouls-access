// ---------- places, characters, the scanner and fights ----------
// Places: dsaccess-places.txt (tools\places.py), every map's bonfires, items, doors and levers, people,
// bosses, fog walls and floor messages. Characters: the live ones in WorldChrMan's list.
//
// Character records (ChrIns, checked in the running game): +28 controller, +60 ChrTaeAnimEvent, +6C model
// number (2500 for a hollow), +74 team (4 you, 6 enemy, 7 boss, 8/9 friendly or neutral), +208 map entity ID,
// +2D4/+2D8 HP and max HP. An enemy's controller +2C is its ActionCtrl; ActionCtrl+60 is the action it's
// doing: an attack is 3000-3999 (the Asylum Demon's swings were 3002, 3003, 3013), -1 none.

// Line: category | x y z | stand x y z | hide flag | state flag | name. "stand" is where beacons end.
struct Place { char cat; V3 p, stand; int hide, state; std::wstring name; };
static std::vector<Place> places;
static bool LoadPlaces(const std::wstring& path) {
    FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\r' || line[0] == '\n') continue;
        Place p{}; char cat[4] = "", name[400] = "";
        if (sscanf_s(line, "%3s | %f %f %f | %f %f %f | %d | %d | %399[^\r\n]", cat, (unsigned)sizeof cat, &p.p.x, &p.p.y, &p.p.z,
                     &p.stand.x, &p.stand.y, &p.stand.z, &p.hide, &p.state, name, (unsigned)sizeof name) < 10) continue;
        p.cat = cat[0]; p.name = Wide(name); places.push_back(p);
    }
    fclose(f);
    return !places.empty();
}

// ---- locked doors ----
// dsaccess-locks.txt (tools\locks.py): door x y z | open flags (two) | key IDs (main, alternative) | key name |
// key x y z | key pickup flag | how to get it. A door is open when either flag is set; you can open it when you
// carry either key.
struct Lock { V3 door; int open1, open2, key, alt; std::wstring keyName; V3 keyAt; bool keyKnown; int keyFlag; std::wstring how; };
static std::vector<Lock> locks;
static bool LoadLocks(const std::wstring& path) {
    FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    char line[1200];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\r' || line[0] == '\n') continue;
        Lock L{}; char name[200] = "", how[600] = "";
        if (sscanf_s(line, "%f %f %f | %d,%d | %d,%d | %199[^|]| %f %f %f | %d | %599[^\r\n]", &L.door.x, &L.door.y, &L.door.z, &L.open1, &L.open2,
                     &L.key, &L.alt, name, (unsigned)sizeof name, &L.keyAt.x, &L.keyAt.y, &L.keyAt.z, &L.keyFlag, how, (unsigned)sizeof how) < 13) continue;
        std::wstring n = Wide(name); while (!n.empty() && n.back() == L' ') n.pop_back();
        L.keyName = n; L.how = Wide(how); L.keyKnown = !(L.keyAt.x == 0 && L.keyAt.y == 0 && L.keyAt.z == 0);
        locks.push_back(L);
    }
    fclose(f);
    return true;
}
static bool LockOpen(const Lock& L) { return (L.open1 && FlagSet(L.open1)) || (L.open2 && FlagSet(L.open2)); }
static bool LockKeyHeld(const Lock& L) { return HasGoods(L.key) || (L.alt && HasGoods(L.alt)); }
// The first locked door the route goes through that you can't open yet (-1: none).
static int LockOnRoute(const std::vector<V3>& route) {
    for (size_t i = 0; i < locks.size(); i++) {
        const Lock& L = locks[i];
        bool on = false;
        for (size_t k = 1; k < route.size() && !on; k++) {
            if (fabsf(route[k].y - L.door.y) > 3 && fabsf(route[k - 1].y - L.door.y) > 3) continue;
            if (SegDist(L.door, route[k - 1], route[k]) < 1.2f) on = true;
        }
        if (on && !LockOpen(L) && !LockKeyHeld(L)) return (int)i;
    }
    return -1;
}

struct Chr { DWORD ins; V3 p; int hp, maxHp, team, model, action; };
static std::vector<Chr> ReadChrs() {
    std::vector<Chr> out;
    DWORD w = U32(WORLD_CHR_MAN), b = U32(w + 4), e = U32(w + 8);
    if (!b || e < b || e - b > 4 * 2000) return out;
    for (DWORD a = b + 4; a < e; a += 4) {             // the first is you
        DWORD ins = U32(a); if (!ins) continue;
        DWORD t = U32(U32(ins + 0x28) + 0x1C); if (!t) continue;
        Chr c{}; c.ins = ins;
        if (!Rd(t + 0x10, &c.p, 12)) continue;
        c.hp = I32(ins + 0x2D4); c.maxHp = I32(ins + 0x2D8); c.team = I32(ins + 0x74); c.model = I32(ins + 0x6C);
        c.action = -1;
        if (c.team == 6 || c.team == 7) c.action = I32(U32(U32(ins + 0x28) + 0x2C) + 0x60);
        out.push_back(c);
    }
    return out;
}
static const int CAT_NPC_NAME = 18;   // the game's character-name messages (2232: Asylum Demon)
// Two demons' models and names are crossed: the Asylum's Stray Demon is model 2230 (named Demon Firesage in
// the table), the Demon Ruins' Demon Firesage is 2231 (named Stray Demon).
static std::wstring ChrName(int model) { if (model == 2230 || model == 2231) model = 4461 - model; return FmgGet(CAT_NPC_NAME, model); }

// The boss of the fight on now: the game shows its health bar (FrpgMenuDlgBossGauge, name in its text).
static bool BossShown(std::wstring& name) { std::lock_guard<std::mutex> g(bossLock); if (GetTickCount() - bossGaugeTick > 1500) return false; name = bossName; return true; }
// Which character it is: a boss (team 7) alive whose name matches the bar, else the nearest boss that's hurt,
// else the nearest boss.
static bool FindBoss(const std::vector<Chr>& chrs, const V3& pos, const std::wstring& name, Chr& out) {
    const Chr* best = nullptr; int bestScore = INT_MAX;
    for (auto& c : chrs) {
        if (c.team != 7 || c.hp <= 0) continue;
        float d = Dist3(c.p, pos); if (d > 120) continue;
        int score = (int)d + (ChrName(c.model) == name ? 0 : 1000) + (c.hp < c.maxHp ? 0 : 500);
        if (score < bestScore) { bestScore = score; best = &c; }
    }
    if (!best) return false;
    out = *best; return true;
}

// ---- the scanner ----
// Hold L3 for a second: the scanner. The D-pad then belongs to it, not the game: left and right choose a
// category, up and down step through what's in it, nearest first. Tap L3 to send the beacons there; hold L3
// again to close the scanner.
// kind: 0 a place or sub-objective (beacons end at stand), 1 a main objective (index into mainGoals), -1 nothing.
struct ScanItem { std::wstring name; V3 p, stand; int kind = 0, index = -1; };
static const wchar_t* const kScanCats[] = { L"Objectives", L"Bonfires", L"Items", L"Doors and levers", L"People", L"Enemies", L"Bosses and fog walls", L"Messages" };
static const int kScanCatCount = 8;
static std::vector<ScanItem> ScanList(int cat, const V3& pos, int goal) {
    std::vector<ScanItem> out;
    if (cat == 0) {
        // Main objectives are the main quest: the step you're on, then the next step of each other chapter open
        // now (pick one to switch to that chapter, such as the other Bell of Awakening). Sub-objectives are what's
        // worth doing beside it (places of category S: keys, Estus upgrades, embers, rings, optional bosses),
        // nearest first within 250 m; pick one and the beacons lead there.
        int cur = CurrentMain();
        auto nextSub = [](int m) { const MainGoal& M = mainGoals[m]; for (int k = M.first; k < M.first + M.count; k++) if (!GoalDone(k)) return k; return -1; };
        if (cur >= 0) {
            int s = goal >= 0 ? goal : nextSub(cur);
            ScanItem it; it.kind = 1; it.index = cur;
            it.name = L"Main objective: " + (s >= 0 ? goals[s].text : mainGoals[cur].name);
            if (s >= 0) { it.p = goals[s].p; it.stand = goals[s].stand; }
            out.push_back(it);
        }
        for (size_t m = 0; m < mainGoals.size(); m++) {
            if ((int)m == cur || !MainOpen((int)m)) continue;
            int s = nextSub((int)m);
            ScanItem it; it.kind = 1; it.index = (int)m; it.name = L"Main objective, " + mainGoals[m].name;
            if (s >= 0) { it.p = goals[s].p; it.stand = goals[s].stand; it.name += L": " + goals[s].text; }
            out.push_back(it);
        }
        std::vector<ScanItem> subs;
        for (auto& pl : places) {
            if (pl.cat != 'S' || Dist3(pl.p, pos) > 250) continue;
            if (pl.hide && FlagSet(pl.hide)) continue;
            ScanItem it; it.name = L"Sub objective: " + pl.name; it.p = pl.p; it.stand = pl.stand;
            subs.push_back(it);
        }
        std::sort(subs.begin(), subs.end(), [&](const ScanItem& a, const ScanItem& b) { return Dist3(a.p, pos) < Dist3(b.p, pos); });
        if (subs.size() > 15) subs.resize(15);
        out.insert(out.end(), subs.begin(), subs.end());
        if (out.empty()) { ScanItem none; none.name = L"No objectives here."; none.p = none.stand = pos; none.kind = -1; out.push_back(none); }
        return out;
    }
    if (cat == 5) {
        for (auto& c : ReadChrs()) {
            if ((c.team != 6 && c.team != 7) || c.hp <= 0 || Dist3(c.p, pos) > 50) continue;
            std::wstring n = ChrName(c.model); if (n.empty() || c.team == 6) n = L"Enemy";
            int pct = c.maxHp > 0 ? c.hp * 100 / c.maxHp : 0;
            ScanItem it; it.name = n + (pct < 100 ? L", " + std::to_wstring(pct) + L" percent" : L""); it.p = it.stand = c.p;
            out.push_back(it);
        }
    } else {
        static const char cats[] = { 0, 'B', 'I', 'D', 'P', 0, 'O', 'M' };
        for (auto& pl : places) {
            if (pl.cat != cats[cat] && !(cat == 6 && pl.cat == 'F')) continue;
            if (pl.hide && FlagSet(pl.hide)) continue;
            if (Dist3(pl.p, pos) > 150) continue;
            std::wstring n = pl.name; if (pl.state && FlagSet(pl.state)) n += L", open";
            if (cat == 2) n = L"Item: " + n;
            ScanItem it; it.name = n; it.p = pl.p; it.stand = pl.stand;
            out.push_back(it);
        }
    }
    std::sort(out.begin(), out.end(), [&](const ScanItem& a, const ScanItem& b) { return Dist3(a.p, pos) < Dist3(b.p, pos); });
    if (out.size() > 40) out.resize(40);
    return out;
}

// ---- labels for beacons ----
// A beacon close to something worth knowing is named: the ladder it climbs, the door, lever, fog wall or
// bonfire it passes, an item lying beside the route.
static std::wstring BeaconLabel(const V3& b, int kind) {
    if (kind == BK_LADDER) return L"Ladder";
    if (kind == BK_ELEVATOR) return L"Elevator";
    if (kind == BK_DROP) return L"Drop";
    const Place* best = nullptr; float bd = 2.5f;
    for (auto& pl : places) {
        if (pl.cat != 'D' && pl.cat != 'F' && pl.cat != 'B' && pl.cat != 'I') continue;
        if (fabsf(pl.p.y - b.y) > 3) continue;
        float d = FlatDist(pl.p, b); if (d >= bd) continue;
        if (pl.hide && FlagSet(pl.hide)) continue;
        bd = d; best = &pl;
    }
    if (!best) return L"";
    if (best->cat == 'I') return L"Item beside the path: " + best->name;
    return best->name + (best->state && FlagSet(best->state) ? L", open" : L"");
}
