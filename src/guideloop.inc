// ---------- the guide's loop ----------
// Every 30 ms: your state, the fight (boss, attacks), the controller (L3, R3, the scanner's D-pad), then the
// route to the current target (the objective, or what the scanner sent the beacons to), the beacons, turning
// the camera and the ping.
static std::wstring Where(const V3& pos, const V3& p, float camYaw) {
    return Meters(Dist3(pos, p)) + L" " + Direction(Wrap(YawTo(pos, p) - camYaw)) + Height(p.y - pos.y);
}
// A game prompt that opens the way on: a door, gate, lever, ladder, or a fog wall.
static bool PassagePrompt(const std::wstring& p) {
    static const wchar_t* const k[] = { L"Open", L"open", L"adder", L"ever", L"white light", L"Traverse", L"Push", L"Pull", L"Use" };
    for (auto s : k) if (p.find(s) != std::wstring::npos) return true;
    return false;
}
// A route on the world's nav mesh (nav.inc).
static std::vector<V3> PlanRoute(const V3& pos, const V3& T, bool& partial, std::vector<int>* cells = nullptr) { return PlanRoute(*world, pos, T, partial, cells); }
// A locked door's nav mesh closed to routes (on) or open again (off).
static std::vector<char> lockShut;
static void ShutLock(int i, bool on) {
    if ((int)lockShut.size() < (int)locks.size()) lockShut.resize(locks.size(), 0);
    if (lockShut[i] == (char)on) return;
    lockShut[i] = on;
    const V3& d = locks[i].door;
    for (size_t c = 0; c < world->cells.size(); c++)
        if (FlatDist(world->cells[c].c, d) < 1.5f && fabsf(world->cells[c].c.y - d.y) < 2.5f) world->blocked[c] = on;
}
static DWORD WINAPI GuideWorker(void*) {
    Sleep(2000);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (HookImport("XINPUT1_3.dll", "XInputGetState", 2, (void*)&XGetHook, (void**)&realXGet)) Log("GUIDE pad hook on");
    else Log("GUIDE pad hook failed: L3 and camera turning are off");
    LoadLifts(dllDir + L"dsaccess-lifts.txt");   // before the meshes: their shafts are marked as they load
    bool meshOk = LoadMeshes(dllDir + L"dsaccess-nav.bin"), goalsOk = LoadGoals(dllDir + L"dsaccess-goals.txt");
    bool placesOk = LoadPlaces(dllDir + L"dsaccess-places.txt");
    LoadLocks(dllDir + L"dsaccess-locks.txt"); lockShut.assign(locks.size(), 0);
    Log(std::string("GUIDE nav mesh ") + (meshOk ? "loaded" : "missing") + ", " + std::to_string(goals.size()) + " goals, " + std::to_string(places.size()) + " places, " + std::to_string(locks.size()) + " locked doors");
    if (!meshOk || !goalsOk) return 0;
    (void)placesOk;
    world = &meshes.begin()->second;
    HWND wnd = nullptr; for (int i = 0; i < 50 && !wnd; i++) { wnd = FindWindowW(nullptr, L"DARK SOULS"); if (!wnd) Sleep(200); }
    Sound snd; Log(snd.Init(wnd) ? "GUIDE sounds ready" : "GUIDE sounds unavailable");
    bool pingOn = GetPrivateProfileIntW(L"Beacons", L"Ping", 1, iniPath.c_str()) != 0;
    bool cuesOn = GetPrivateProfileIntW(L"Beacons", L"AttackCues", 1, iniPath.c_str()) != 0;
    int turnSign = GetPrivateProfileIntW(L"Beacons", L"TurnSign", 0, iniPath.c_str());   // 0: not measured yet
    testKeys = GetPrivateProfileIntW(L"Beacons", L"TestKeys", 0, iniPath.c_str()) != 0;

    int goal = -2; std::vector<V3> route, beacons; std::vector<int> routeCells; std::vector<char> beaconKinds; std::vector<std::wstring> labels; int next = 0; bool partial = false;
    int toldLabel = -1; DWORD lastDoorRefused = GetTickCount();
    std::wstring pickSpeech; DWORD lastPadLog = 0;
    struct Told { V3 p; std::wstring label; DWORD tick; }; std::vector<Told> toldPlaces;
    DWORD lastPlan = 0, lastPing = 0, offSince = 0, lastOffSay = 0, lastMove = 0, lastIdle = 0, wrongSince = 0, lastWrong = 0;
    V3 lastMovePos{}; float walkYaw = 0; bool quiet = true; int lastMapSeen = -1; std::wstring loadedFor;
    bool l3Was = false, l3Held = false, r3Was = false; DWORD l3Down = 0; WORD dpadWas = 0;
    bool toldBonfire = false;
    V3 blockPos{}; DWORD pushSince = 0, lastBlocked = 0; V3 firstBlockPos{}; DWORD firstBlockTick = 0;
    std::vector<int> autoShut;   // cells closed by being blocked twice: open again when the objective changes
    int lastHp = -1; bool toldLowHp = false;
    DWORD snapUntil = 0; float snapTarget = 0; DWORD snapStart = 0; float snapStartYaw = 0; bool snapMeasured = false; int snapDir = 0, snapPushed = 0; float snapLastErr = 0;
    bool pendingSnap = false;
    // scanner
    int scanCat = 0, scanIdx = 0; std::vector<ScanItem> scanItems; bool targetOn = false; ScanItem target;
    // fights
    std::vector<Chr> chrs; DWORD lastChrs = 0; std::unordered_map<DWORD, int> lastAction; DWORD bossIns = 0; int bossStep = 10, lastBossHp = 0; DWORD lastBossSay = 0;
    // locked doors: detour is the lock whose key the beacons lead to first (for the target at detourFor)
    V3 hintFor{ 1e9f, 0, 0 };
    int detour = -1; V3 detourFor{}; bool toldKeyHere = false; DWORD lastLockCheck = 0; std::vector<char> lockTold(locks.size(), 0);
    // infinite health (numpad 1)
    bool godMode = false, np1Was = false; DWORD followPress = 0;
    // The door at lock i blocks the way: say what it needs, and lead to the key first when it can be reached.
    auto needKey = [&](int i, const V3& pos, const V3& T) -> bool {
        const Lock& L = locks[i];
        bool p = true; std::vector<V3> toKey;
        if (L.keyKnown) toKey = PlanRoute(pos, L.keyAt, p);
        std::wstring s = L"The door ahead is locked: it needs the " + L.keyName + L". ";
        if (L.keyKnown && !p) {
            detour = i; detourFor = T; toldKeyHere = false;
            Speak(s + (L.keyFlag ? std::wstring(L"Beacons lead to the key first.") : L.how + L" Beacons lead there first."), false);
            Log("GUIDE locked door needs " + Utf8(L.keyName) + ": leading to the key");
            return true;
        }
        if (!lockTold[i]) { lockTold[i] = 1; Speak(s + (L.keyFlag ? std::wstring(L"You can't reach it from here yet.") : L.how), false); }
        Log("GUIDE locked door needs " + Utf8(L.keyName) + ": key not reachable from here");
        return false;
    };
    auto startSnap = [&](float yaw, DWORD now, float camYaw) {
        snapTarget = yaw; snapUntil = now + 3000; snapStart = now; snapStartYaw = camYaw; snapMeasured = turnSign != 0; snapDir = 0; snapLastErr = 0;
    };
    for (;;) {
        Sleep(30);
        DWORD now = GetTickCount();
        if (testKeys) TestInput(now);
        V3 pos; float heading;
        bool inGame = PlayerPos(pos, heading);
        bool menu = now - menuSeen < 250;
        // Numpad 1 (with the game in front): infinite health on or off. While on, it's set again every loop (a
        // new character instance after a load or a death screen doesn't carry the flags).
        { bool np1 = (GetAsyncKeyState(VK_NUMPAD1) & 0x8000) != 0 && wnd && GetForegroundWindow() == wnd;
          int tg = testGod.exchange(-1); bool flip = np1 && !np1Was; if (tg >= 0 && (tg == 1) != godMode) flip = true;
          if (flip) {
              godMode = !godMode;
              if (!godMode) SetGodMode(PlayerIns(), false);
              Speak(godMode ? L"Infinite health on." : L"Infinite health off.", true);
              Log(godMode ? "GUIDE infinite health on" : "GUIDE infinite health off");
          }
          np1Was = np1;
          if (godMode && inGame) SetGodMode(PlayerIns(), true); }
        if (!inGame || menu) {
            if (!quiet) { injectRX = 0; snapUntil = 0; Log(inGame ? "GUIDE quiet: menu" : "GUIDE quiet: loading"); }
            quiet = true; continue;
        }
        float camYaw = heading; CamYaw(camYaw);
        std::wstring name = CharName();
        if (name != loadedFor && !name.empty()) { loadedFor = name; progressKey = L"Progress-" + name; LoadReached(); LoadChosenMain(); goal = -2; Log("GUIDE character " + Utf8(name)); }
        if (quiet) { quiet = false; route.clear(); lastPlan = 0; lastMove = now; lastMovePos = pos; lastIdle = now; lastAction.clear(); Log("GUIDE active"); }
        int map = CurrentMap();
        if (map != lastMapSeen) { lastMapSeen = map; lastPlan = 0; }
        // Health: "You died" at 0, "Health low" under 30% (again only after healing above 60%).
        { DWORD ins = PlayerIns(); int hp = I32(ins + 0x2D4), maxHp = I32(ins + 0x2D8);
          if (maxHp > 0 && hp >= 0 && hp <= maxHp) {
              if (hp == 0 && lastHp > 0) Speak(L"You died.", true);
              else if (hp > 0 && hp < maxHp * 3 / 10 && !toldLowHp) { toldLowHp = true; Speak(L"Health low.", true); }
              if (hp > maxHp * 6 / 10) toldLowHp = false;
              lastHp = hp;
          } }

        // ---- the fight ----
        if (now - lastChrs > 60) { lastChrs = now; chrs = ReadChrs(); }
        std::wstring bossShownName; Chr boss{}; bool haveBoss = BossShown(bossShownName) && FindBoss(chrs, pos, bossShownName, boss);
        std::wstring bossLabel = haveBoss ? (bossShownName.empty() ? ChrName(boss.model) : bossShownName) : L"";
        if (haveBoss && testKeys) {
            int want = testBossHp.exchange(-1);
            if (want > 0 && want <= 100 && boss.maxHp > 0) { int hp = boss.maxHp * want / 100; if (hp < 1) hp = 1; Wr(boss.ins + 0x2D4, &hp, 4); Log("TEST boss health set to " + std::to_string(hp)); }
        }
        if (haveBoss) {
            // rounded down (a scratch off full health is 99, not 100), but never 0 while it lives
            int pct = boss.maxHp > 0 ? boss.hp * 100 / boss.maxHp : 0; if (pct == 0 && boss.hp > 0) pct = 1;
            if (boss.ins != bossIns) { bossIns = boss.ins; bossStep = (pct + 9) / 10; lastBossHp = boss.hp; }
            // Its health when you hit it (at most every 2.5 s), and always when it falls past a tenth.
            int step = (pct + 9) / 10;
            if (boss.hp < lastBossHp && (step < bossStep || now - lastBossSay > 2500)) {
                lastBossSay = now; bossStep = step;
                Speak(std::to_wstring(pct) + L" percent.", false);
            }
            lastBossHp = boss.hp;
        } else if (bossIns) {
            // The bar has gone: the boss is dead (or you left).
            // Defeated: it's gone from the list, at 0, or the bar went with it under a tenth (and you're alive).
            DWORD ins = bossIns; bossIns = 0;
            bool found = false, dead = false;
            for (auto& c : chrs) if (c.ins == ins) { found = true; if (c.hp <= 0) dead = true; }
            DWORD me = PlayerIns(); bool alive = me && I32(me + 0x2D4) > 0;
            if (alive && (dead || !found || lastBossHp <= 0 || bossStep <= 1)) { Speak(L"Boss defeated.", true); snd.Play(snd.goal, 0, 0.8f, 1); Log("GUIDE boss defeated"); }
        }
        // Attacks: when an enemy near you starts an attack, a high tone if it can be blocked or parried, a low
        // tone to dodge (bosses and big enemies), from the enemy's direction.
        if (cuesOn) {
            for (auto& c : chrs) {
                if ((c.team != 6 && c.team != 7) || c.hp <= 0) continue;
                bool attacking = c.action >= 3000 && c.action < 4000;
                int& was = lastAction[c.ins];
                bool started = attacking && !(was >= 3000 && was < 4000);
                if (started || (attacking && c.action != was)) {
                    float d = Dist3(c.p, pos), reach = (c.team == 7 || c.maxHp > 1200) ? 12.f : 6.f;
                    if (d < reach) {
                        bool dodge = c.team == 7 || c.maxHp > 1200;
                        float rel = Wrap(YawTo(pos, c.p) - camYaw);
                        snd.Play(dodge ? snd.dodge : snd.block, sinf(rel), 1.0f, 1.0f);
                    }
                }
                was = c.action;
            }
        }

        // ---- the controller ----
        WORD buttons = padButtons; bool padFresh = now - padTick < 500;
        bool l3 = padFresh && (buttons & 0x0040);
        if (testKeys) l3 = l3 || (GetAsyncKeyState(VK_F5) & 0x8000) != 0;
        bool r3 = padFresh && (buttons & 0x0080);
        // R3 is the game's lock-on: on a boss, its name and health are said.
        if (r3 && !r3Was && haveBoss && Dist3(boss.p, pos) < 30) {
            int pct = boss.maxHp > 0 ? boss.hp * 100 / boss.maxHp : 0;
            Speak(bossLabel + L", " + std::to_wstring(pct) + L" percent, " + Meters(Dist3(boss.p, pos)) + L".", true);
        }
        r3Was = r3;
        bool l3Tap = false;
        if (l3 && !l3Was) { l3Down = now; l3Held = false; }
        if (l3 && !l3Held && now - l3Down > 1000) {
            // Hold: the scanner on or off.
            l3Held = true;
            scannerOn = !scannerOn; scanPad = 0; dpadWas = 0;
            if (scannerOn) {
                scanItems = ScanList(scanCat, pos, goal); scanIdx = 0;
                std::wstring s = L"Scanner. " + std::wstring(kScanCats[scanCat]) + L", " + std::to_wstring(scanItems.size()) + L".";
                if (!scanItems.empty()) s += L" " + scanItems[0].name + L", " + Where(pos, scanItems[0].p, camYaw) + L".";
                Speak(s, true);
            } else Speak(L"Scanner off.", true);
        }
        if (!l3 && l3Was && !l3Held) l3Tap = true;
        l3Was = l3;
        // The scanner's D-pad: left and right the category, up and down the item.
        if (scannerOn) {
            WORD dp = scanPad, edge = dp & ~dpadWas; dpadWas = dp;
            if (edge & (4 | 8)) {
                scanCat = (scanCat + ((edge & 8) ? 1 : kScanCatCount - 1)) % kScanCatCount;
                scanItems = ScanList(scanCat, pos, goal); scanIdx = 0;
                std::wstring s = std::wstring(kScanCats[scanCat]) + L", " + (scanItems.empty() ? L"nothing near." : std::to_wstring(scanItems.size()) + L".");
                if (!scanItems.empty()) s += L" " + scanItems[0].name + L", " + Where(pos, scanItems[0].p, camYaw) + L".";
                Speak(s, true);
            } else if ((edge & (1 | 2)) && !scanItems.empty()) {
                scanIdx = (scanIdx + ((edge & 2) ? 1 : (int)scanItems.size() - 1)) % (int)scanItems.size();
                Speak(std::to_wstring(scanIdx + 1) + L". " + scanItems[scanIdx].name + L", " + Where(pos, scanItems[scanIdx].p, camYaw) + L".", true);
            } else if (edge & (1 | 2)) Speak(L"Nothing near.", true);
        }
        if (l3Tap) {
            if (haveBoss && Dist3(boss.p, pos) < 60 && !scannerOn) {
                // In a boss fight, L3 faces the boss.
                startSnap(YawTo(pos, boss.p), now, camYaw);
                int pct = boss.maxHp > 0 ? boss.hp * 100 / boss.maxHp : 0;
                Speak(bossLabel + L", " + std::to_wstring(pct) + L" percent, " + Meters(Dist3(boss.p, pos)) + L".", true);
            } else if (scannerOn && scanIdx < (int)scanItems.size()) {
                // In the scanner, L3 sends the beacons to the item heard last.
                const ScanItem& it = scanItems[scanIdx];
                if (it.kind == 1) {
                    // A main objective: follow it from now on (kept per character).
                    bool wasTarget = targetOn; targetOn = false; chosenSub = -1;
                    if (it.index != CurrentMain()) { chosenMain = it.index; SaveChosenMain(); pickSpeech = L"Following: " + mainGoals[it.index].name + L". "; goal = -3; }
                    else Speak(wasTarget ? L"Beacons lead to the objective again." : L"Already following " + mainGoals[it.index].name + L".", true);
                } else if (it.kind < 0) { Speak(L"Nothing to send the beacons to.", true); continue;
                } else { targetOn = true; target = it; Speak(L"Beacons lead to " + it.name + L", " + Where(pos, it.p, camYaw) + L".", true); }
                route.clear(); pendingSnap = true;
            } else pendingSnap = true;
        }

        // ---- the target: the objective, or a place picked in the scanner ----
        int g = CurrentGoal();
        if (g != goal) {
            for (int c : autoShut) world->blocked[c] = 0;
            autoShut.clear();
            bool picked = goal == -2;   // a new character: no "done" melody
            if (goal == -3) {
                // Chosen in the scanner: said once, short.
                goal = g; route.clear(); lastPlan = 0;
                if (g >= 0) { Speak(pickSpeech + L"Next: " + goals[g].text + L" " + Where(pos, goals[g].p, camYaw) + L".", true); Log("GUIDE goal " + std::to_string(g) + " (chosen)"); }
                continue;
            }
            if (goal >= 0 && g != goal) snd.Play(snd.goal, 0, 0.8f, 1);
            int oldMain = goal >= 0 ? goals[goal].main : -1;
            goal = g; if (!targetOn) route.clear(); lastPlan = 0;
            if (g < 0) { Speak(L"No more objectives in the guide.", false); Log("GUIDE no objective"); }
            else {
                // A finished main objective is said, with the main ones open now when there's a choice.
                std::wstring s;
                int newMain = goals[g].main;
                if (!picked && oldMain >= 0 && oldMain != newMain && MainDone(oldMain)) {
                    s = L"Main objective complete: " + mainGoals[oldMain].name + L". ";
                    int open = 0; std::wstring list;
                    for (size_t m = 0; m < mainGoals.size(); m++) if (MainOpen((int)m)) { open++; list += (list.empty() ? L"" : L"; ") + mainGoals[m].name; }
                    if (open > 1) s += L"Open main objectives: " + list + L". Choose in the scanner. ";
                }
                if (oldMain != newMain || picked) s += L"Main objective: " + mainGoals[newMain].name + L". ";
                Speak(s + L"Next: " + goals[g].text + L" " + Where(pos, goals[g].p, camYaw) + L".", false);
                Log("GUIDE goal " + std::to_string(g) + ": " + Utf8(goals[g].text));
            }
        }
        bool haveTarget = targetOn || g >= 0;
        // Beacons end where you can stand at the target; distances and directions are said to the target itself.
        V3 T = targetOn ? target.stand : (g >= 0 ? goals[g].stand : pos);
        if (targetOn && FlatDist(pos, T) < 2.0f && fabsf(pos.y - T.y) < 3.f) {
            Speak(L"Arrived: " + target.name + L". Beacons lead to the objective again.", false);
            snd.Play(snd.goal, 0, 0.8f, 1); targetOn = false; route.clear(); continue;
        }
        if (!targetOn && g >= 0) {
            const Goal& G = goals[g];
            bool atGoal = (FlatDist(pos, G.p) < G.radius && fabsf(pos.y - G.p.y) < 3.5f) || (FlatDist(pos, G.stand) < G.radius && fabsf(pos.y - G.stand.y) < 2.5f);
            if (!G.flag && !G.bonfire && !G.item && atGoal) { reached[g] = 1; SaveReached(); Log("GUIDE reached goal " + std::to_string(g)); continue; }
            if (G.bonfire && atGoal && !toldBonfire) { toldBonfire = true; Speak(L"At the bonfire. Press the action button to light it and rest.", false); }
            if (!atGoal) toldBonfire = false;
        }
        // Locked doors (every half second): one you've opened, or have the key for, is open to routes again; the
        // key the beacons lead to, once you have it, sends them back on to the target.
        if (haveTarget && now - lastLockCheck > 500) {
            lastLockCheck = now;
            for (size_t i = 0; i < locks.size(); i++)
                if (lockShut[i] && (LockOpen(locks[i]) || LockKeyHeld(locks[i]))) { ShutLock((int)i, false); route.clear(); }
            if (detour >= 0) {
                const Lock& L = locks[detour];
                if (LockKeyHeld(L) || LockOpen(L)) {
                    Speak(L"You have the " + L.keyName + L". Beacons lead on through the door.", false);
                    snd.Play(snd.goal, 0, 0.8f, 1); detour = -1; route.clear();
                } else if (Dist3(detourFor, T) > 1.0f) { detour = -1; route.clear(); }   // the target changed
                else if (!toldKeyHere && FlatDist(pos, L.keyAt) < 2.5f && fabsf(pos.y - L.keyAt.y) < 3.f) {
                    toldKeyHere = true;
                    Speak(L.keyFlag ? L"The " + L.keyName + L" is here. Press the action button when the prompt says Pick up." : L.how, false);
                }
            }
        }
        bool haveBeacon = false; V3 B = pos; float rel = 0, dist = 0;
        if (haveTarget) {
            if (route.empty() || now - lastPlan > 15000) {
                lastPlan = now;
                route = PlanRoute(pos, detour >= 0 ? locks[detour].keyAt : T, partial, &routeCells);
                // A locked door on the route that you can't open yet: the way around it if there is one, else the
                // key first.
                for (int tries = 0; detour < 0 && tries < 3; tries++) {
                    int li = LockOnRoute(route); if (li < 0) break;
                    ShutLock(li, true);
                    bool p2 = false; std::vector<int> aroundCells; std::vector<V3> around = PlanRoute(pos, T, p2, &aroundCells);
                    if (!p2) { route = around; routeCells = aroundCells; partial = false; Log("GUIDE route goes around the locked door (" + Utf8(locks[li].keyName) + ")"); continue; }
                    ShutLock(li, false);
                    if (needKey(li, pos, T)) route = PlanRoute(pos, locks[li].keyAt, partial, &routeCells);
                    break;
                }
                // Far on foot, or no way on foot at all: once per target, the bonfire to warp to (once you can
                // warp, with the Lordvessel), or what the beacons do.
                if (detour < 0 && Dist3(hintFor, T) > 1.0f) {
                    hintFor = T;
                    float len = RouteLength(route), straight = Dist3(pos, T);
                    if (partial || (len > 400 && len > straight * 2.5f)) {
                        std::vector<V3> bf; std::vector<const Place*> bfp;
                        for (auto& pl : places) if (pl.cat == 'B') { bf.push_back(pl.stand); bfp.push_back(&pl); }
                        float blen = 0; int b = BestStart(*world, bf, T, blen);
                        bool canWarp = FlagSet(50000090) || HasGoods(2510);
                        if (b >= 0 && canWarp && (partial || blen + 50 < len) && Dist3(bf[b], pos) > 30) {
                            std::wstring bn = bfp[b]->name; if (bn.rfind(L"Bonfire, ", 0) == 0) bn = L"bonfire in " + bn.substr(9);
                            Speak(L"Far on foot" + (partial ? std::wstring(L"; there's no way on foot from here") : L", " + Meters(len)) + L". Warp to the " + bn +
                                  L": rest at a bonfire and choose Warp. From there it's " + Meters(blen) + L".", false);
                            Log("GUIDE warp hint: " + Utf8(bfp[b]->name));
                        } else if (partial) {
                            Speak(std::wstring(L"The beacons can't find a way on foot from here, so they lead as near as they can. The way on may be a scripted ride, a drop, or a door to open.") +
                                  (canWarp ? L"" : L" A Homeward Bone takes you back to the last bonfire you rested at."), false);
                        }
                    }
                }
                std::vector<char>& kinds = beaconKinds;
                Beacons(*world, routeCells, route, beacons, &kinds); next = 0; toldLabel = -1;
                // Labels: a ladder, an elevator or a drop (from the route itself), or a door, lever, fog wall,
                // bonfire or item at the beacon. A labelled thing the route passes gets its own beacon.
                labels.assign(beacons.size(), L"");
                for (size_t k = 0; k < beacons.size(); k++) labels[k] = BeaconLabel(beacons[k], kinds[k]);
                char b[300]; sprintf_s(b, "GUIDE route to %s: %d corners, %d beacons%s, from (%.1f %.1f %.1f) to (%.1f %.1f %.1f), last beacon (%.1f %.1f %.1f)", detour >= 0 ? "key for a locked door" : targetOn ? "scanner target" : ("goal " + std::to_string(g)).c_str(), (int)route.size(), (int)beacons.size(), partial ? " (partial)" : "", pos.x, pos.y, pos.z, T.x, T.y, T.z, beacons.empty() ? 0.f : beacons.back().x, beacons.empty() ? 0.f : beacons.back().y, beacons.empty() ? 0.f : beacons.back().z);
                Log(b);
            }
            { int nn = AdvanceBeacon(*world, routeCells, beacons, next, pos, &beaconKinds);
              if (nn > next) { if (nn < (int)beacons.size()) snd.Play(snd.chime, 0, 0.5f, 1); next = nn; } }
            if (next >= (int)beacons.size()) { if (partial) route.clear(); next = beacons.empty() ? 0 : (int)beacons.size() - 1; }
            if (!beacons.empty() && !route.empty()) {
                haveBeacon = true; B = beacons[next]; rel = Wrap(YawTo(pos, B) - camYaw); dist = Dist3(pos, B);
            }
        }
        if (haveBeacon && doorRefusedTick > lastDoorRefused) {
            // A door that won't open ("Does not open from this side", locked): the nav mesh around it is closed
            // to routes for the rest of this session, and the route is planned again.
            lastDoorRefused = doorRefusedTick;
            // A door that needs a key the guide knows: lead to the key.
            int li = -1; float ld = 4.f;
            for (size_t i = 0; i < locks.size(); i++)
                if (fabsf(locks[i].door.y - pos.y) < 3 && FlatDist(locks[i].door, pos) < ld && !LockKeyHeld(locks[i])) { ld = FlatDist(locks[i].door, pos); li = (int)i; }
            if (li >= 0 && detour < 0) { lockTold[li] = 0; if (needKey(li, pos, T)) { route.clear(); continue; } }
            V3 at = B; float bd = 4.f;
            for (auto& pl : places) if (pl.cat == 'D' && fabsf(pl.p.y - pos.y) < 3 && FlatDist(pl.p, pos) < bd) { bd = FlatDist(pl.p, pos); at = pl.p; }
            int shut = 0;
            for (size_t c = 0; c < world->cells.size(); c++)
                if (FlatDist(world->cells[c].c, at) < 2.0f && fabsf(world->cells[c].c.y - at.y) < 2.5f) { world->blocked[c] = 1; shut++; }
            route.clear();
            Speak(L"This door won't open. Finding another way.", false);
            char b[120]; sprintf_s(b, "GUIDE door refused at %.1f %.1f %.1f: %d cells closed", at.x, at.y, at.z, shut); Log(b);
            continue;
        }
        if (haveBeacon) {
            // A labelled beacon among the next three, within 10 m: said once.
            for (int k = next; k < next + 3 && k < (int)beacons.size(); k++) {
                if (labels[k].empty() || k <= toldLabel || Dist3(pos, beacons[k]) > 10) continue;
                int end = k; while (end + 1 < (int)beacons.size() && labels[end + 1] == labels[k]) end++;
                toldLabel = end;
                // The same thing in the same place isn't said again for 30 s (a new route finds it again).
                bool recent = false;
                for (auto& t : toldPlaces) if (t.label == labels[k] && Dist3(t.p, beacons[k]) < 4 && now - t.tick < 30000) recent = true;
                if (recent) break;
                toldPlaces.push_back({ beacons[k], labels[k], now });
                if (toldPlaces.size() > 30) toldPlaces.erase(toldPlaces.begin());
                // a ladder's, elevator's or drop's height: from its first beacon to the end of the run, plus the corner after
                float rise = beacons[end + 1 < (int)beacons.size() ? end + 1 : end].y - beacons[k].y;
                if (labels[k] == L"Ladder") {
                    Speak(L"Ladder ahead, " + Meters(Dist3(pos, beacons[k])) + L", " + (rise < -1 ? L"down " : L"up ") + Meters(fabsf(rise)) + L". At its " +
                          (rise < -1 ? L"top" : L"foot") + L", face it and press the action button to get on, then hold the stick " + (rise < -1 ? L"down" : L"up") +
                          L" until you step off.", false);
                } else if (labels[k] == L"Elevator") {
                    const Lift* lf = LiftAt(beacons[k]); std::wstring ln = lf ? L" (" + Wide(lf->name.c_str()) + L")" : L"";
                    Speak(L"Elevator ahead" + ln + L", " + Meters(Dist3(pos, beacons[k])) + L". Step onto it and stand still: it takes you " + (rise > 0 ? L"up " : L"down ") +
                          Meters(fabsf(rise)) + L". If it doesn't move, it may be at the other end: step off and back on, or look for a lever beside it.", false);
                } else if (labels[k] == L"Drop") {
                    Speak(L"Drop ahead, " + Meters(Dist3(pos, beacons[k])) + L": walk off the edge, " + Meters(fabsf(rise)) + L" down" +
                          (rise < -8 ? L". It's a long fall: you take damage." : L"."), false);
                } else if (labels[k].find(L"og wall") != std::wstring::npos) {
                    Speak(labels[k] + L" ahead, " + Meters(Dist3(pos, beacons[k])) + L". Face it and press the action button to walk through.", false);
                } else Speak(labels[k] + L" ahead, " + Meters(Dist3(pos, beacons[k])) + L".", false);
                break;
            }
            // Blocked: pushing the stick for 2.5 s without moving 40 cm (at most every 6 s; the route is planned again).
            bool pushing = abs((int)padLX) > 20000 || abs((int)padLY) > 20000;
            if (pushing && FlatDist(pos, blockPos) < 0.4f && fabsf(pos.y - blockPos.y) < 0.4f) {
                if (!pushSince) pushSince = now;
                else if (now - pushSince > 2500 && now - lastBlocked > 6000) {
                    lastBlocked = now; pushSince = 0; route.clear();
                    std::wstring prompt; { std::lock_guard<std::mutex> lk(promptLock); if (now - lastPromptTick < 1500) prompt = lastPrompt; }
                    size_t comma = prompt.find(L", "); if (comma != std::wstring::npos) prompt.resize(comma);
                    // only a prompt that can open the way (a door, gate, lever, ladder, the fog) is said: a floor
                    // message or a bonfire beside you isn't what's blocking
                    if (!PassagePrompt(prompt)) prompt.clear();
                    // Blocked again at the same spot with nothing to press: something shut stands there (a
                    // portcullis, a gate, bars) that the nav mesh doesn't know about. The mesh just ahead, toward
                    // the beacon, is closed to routes for this session, and a new route is planned.
                    bool again = prompt.empty() && now - firstBlockTick < 60000 && FlatDist(pos, firstBlockPos) < 3.0f && fabsf(pos.y - firstBlockPos.y) < 2.0f;
                    // not beside a fog wall or a door (those open with the action button), nor with an enemy in
                    // the way (it moves)
                    for (auto& pl : places)
                        if ((pl.cat == 'F' || pl.cat == 'D') && FlatDist(pl.p, pos) < 3.5f && fabsf(pl.p.y - pos.y) < 3) again = false;
                    for (auto& c : chrs) if ((c.team == 6 || c.team == 7) && c.hp > 0 && Dist3(c.p, pos) < 3.0f) again = false;
                    if (again) {
                        float yaw = YawTo(pos, B); V3 ahead{ pos.x + sinf(yaw) * 1.5f, pos.y, pos.z + cosf(yaw) * 1.5f };
                        int shut = 0;
                        for (size_t c = 0; c < world->cells.size(); c++)
                            if (FlatDist(world->cells[c].c, ahead) < 1.5f && fabsf(world->cells[c].c.y - pos.y) < 2.5f && FlatDist(world->cells[c].c, pos) > 0.6f && !world->blocked[c]) { world->blocked[c] = 1; autoShut.push_back((int)c); shut++; }
                        firstBlockTick = 0;
                        Speak(L"The way ahead is shut. Finding another way.", false);
                        char b[160]; sprintf_s(b, "GUIDE blocked twice at %.1f %.1f %.1f: %d cells closed ahead", pos.x, pos.y, pos.z, shut); Log(b);
                    } else {
                        firstBlockTick = now; firstBlockPos = pos;
                        if (!prompt.empty()) Speak(L"Blocked. The prompt says " + prompt + L": press the action button.", false);
                        else Speak(L"Blocked. Beacon " + Direction(rel) + L", " + Meters(dist) + Height(B.y - pos.y) + L". Press L3 to face it.", false);
                        Log("GUIDE blocked");
                    }
                }
            } else { pushSince = 0; blockPos = pos; }
            // Test follow: the left stick pushed toward the beacon, relative to the camera (rel > 0: right).
            if (followUntil && now < followUntil) {
                bool last = next + 1 == (int)beacons.size();
                float v = last && FlatDist(pos, B) < 0.8f ? 0.f : 30000.f;
                testLX = (int)(sinf(rel) * v); testLY = (int)(cosf(rel) * v);
                // a ladder: past its start beacon, push toward it (onto the ladder), press the action button when
                // the game's prompt names a ladder, and once on it hold the stick up or down
                bool rung = next > 0 && next < (int)beaconKinds.size() && beaconKinds[next] == BK_LADDER && beaconKinds[next - 1] == BK_LADDER;
                if (rung) {
                    std::wstring pr; { std::lock_guard<std::mutex> lk(promptLock); if (now - lastPromptTick < 1500) pr = lastPrompt; }
                    bool offer = pr.find(L"adder") != std::wstring::npos;
                    if (offer && now - followPress > 1500) { followPress = now; testButtons = 0x1000; Log("TEST follow: ladder prompt, action button"); }
                    if (FlatDist(pos, B) < 1.0f) { testLX = 0; testLY = B.y > pos.y ? 30000 : -30000; }
                }
                // a door or fog wall the walker is pushing against: press when the prompt offers the way through
                if (!rung) {
                    std::wstring pr; { std::lock_guard<std::mutex> lk(promptLock); if (now - lastPromptTick < 1500) pr = lastPrompt; }
                    bool way = pr.find(L"white light") != std::wstring::npos || pr.find(L"Traverse") != std::wstring::npos || pr == L"Open";
                    if (way && now - lastMove > 1200 && now - followPress > 2500) { followPress = now; testButtons = 0x1000; Log("TEST follow: prompt " + Utf8(pr) + ", action button"); }
                }
                if (testButtons && now - followPress > 150) testButtons = 0;
            }
            if (FlatDist(pos, lastMovePos) > 0.5f) { walkYaw = YawTo(lastMovePos, pos); lastMovePos = pos; lastMove = now; }
            // Off the route: more than 4 m from the line to the next beacon for 1.5 s (not in a boss fight).
            V3 prev = next > 0 ? beacons[next - 1] : route.front();
            // ... or more than 4 m above or below the beacon you're heading for (you fell, or dropped off before its
            // edge), unless it's up or down a ladder or an elevator
            int nk = next < (int)beaconKinds.size() ? beaconKinds[next] : BK_WALK;
            bool offHeight = fabsf(pos.y - B.y) > 4.0f && nk != BK_LADDER && nk != BK_ELEVATOR;
            if ((!haveBoss || offHeight) && (SegDist(pos, prev, B) > 4.0f || offHeight)) {
                if (!offSince) offSince = now;
                else if (now - offSince > 1500) {
                    offSince = 0; route.clear();
                    if (now - lastOffSay > 8000) { lastOffSay = now; snd.Play(snd.low, 0, 0.6f, 1); Speak(L"Off the path. New beacons lead back.", false); }
                }
            } else offSince = 0;
            if (!haveBoss && now - lastMove < 500 && fabsf(Wrap(walkYaw - YawTo(pos, B))) > 1.9f) {
                if (!wrongSince) wrongSince = now;
                else if (now - wrongSince > 3000 && now - lastWrong > 10000) { lastWrong = now; wrongSince = 0; Speak(L"Wrong way. Beacon " + Direction(rel) + L".", false); }
            } else wrongSince = 0;
            if (now - lastMove > 20000 && now - lastIdle > 20000) {
                lastIdle = now;
                Speak(L"Beacon " + std::to_wstring(next + 1) + L" of " + std::to_wstring(beacons.size()) + L", " + Where(pos, B, camYaw) + L".", false);
            }
            if (pendingSnap) {
                pendingSnap = false;
                startSnap(YawTo(pos, B), now, camYaw);
                std::wstring s = L"Beacon " + std::to_wstring(next + 1) + L" of " + std::to_wstring(beacons.size()) + L", " + Meters(dist) + Height(B.y - pos.y);
                if (!labels[next].empty()) { s += L", " + labels[next]; if (next > toldLabel) toldLabel = next; toldPlaces.push_back({ B, labels[next], now }); }
                Speak(s + L".", false);
            }
        } else if (pendingSnap && now - l3Down > 3000) pendingSnap = false;

        // Turning: the right stick is pushed until the camera faces the target. The first time, which way the
        // stick turns the camera is measured and kept as TurnSign.
        if (snapUntil && now < snapUntil) {
            float err = Wrap(snapTarget - camYaw);
            // The way to turn is chosen once and kept until within 60 degrees: a target right behind would
            // otherwise flip between +180 and -180 and the camera would rock in place.
            if (!snapDir || fabsf(err) < 1.05f) snapDir = err >= 0 ? 1 : -1;
            int sign = turnSign ? turnSign : 1;
            if (!snapMeasured && now - snapStart > 200) {
                float moved = Wrap(camYaw - snapStartYaw);
                if (fabsf(moved) > 0.03f) {
                    turnSign = ((moved > 0) == (snapPushed > 0)) ? 1 : -1;
                    WritePrivateProfileStringW(L"Beacons", L"TurnSign", std::to_wstring(turnSign).c_str(), iniPath.c_str());
                    snapMeasured = true; Log("GUIDE turn sign " + std::to_string(turnSign));
                }
            }
            bool passed = snapLastErr != 0 && fabsf(err) < 0.5f && ((err > 0) != (snapLastErr > 0));
            snapLastErr = err;
            bool yours = now - userRXTick < 300 && userRXTick > snapStart;   // you moved the right stick: it's yours
            if (fabsf(err) < 0.087f || passed || yours) {
                injectRX = 0; snapUntil = 0; if (!yours) snd.Play(snd.click, 0, 0.6f, 1);
                char b[120]; sprintf_s(b, "GUIDE snap %s: off by %.1f degrees", yours ? "given up to your stick" : "done", err * 57.3f); Log(b);
            } else {
                float push = fabsf(err) > 0.44f ? 1.f : 0.5f + fabsf(err);
                snapPushed = (int)(push * 32000) * snapDir * sign;
                injectUntil = now + 150; injectRX = snapPushed;
            }
        } else if (snapUntil) {
            injectRX = 0; snapUntil = 0;
            char b[120]; sprintf_s(b, "GUIDE snap timed out: off by %.1f degrees", Wrap(snapTarget - camYaw) * 57.3f); Log(b);
        }

        // Your right stick, for the log (at most every 10 s): shows the game is getting your camera input.
        if (userRXMax && now - lastPadLog > 10000) { lastPadLog = now; Log("PAD right stick used, largest push " + std::to_string((int)userRXMax) + " (resting at " + std::to_string((int)padRest) + ")"); userRXMax = 0; }

        // The ping: from the beacon's direction, quicker when it's near, higher when ahead, lower behind.
        // Quiet during a boss fight unless a place was picked in the scanner.
        if (haveBeacon && pingOn && (!haveBoss || targetOn)) {
            float interval = fminf(1300.f, fmaxf(380.f, 380 + dist * 45));
            if (now - lastPing > interval) {
                lastPing = now;
                float pan = sinf(rel), vol = fmaxf(0.3f, fminf(1.f, 1.2f - dist / 40)), pitch = 1.0f + 0.22f * cosf(rel);
                float dy = B.y - pos.y; if (dy > 1.5f) pitch *= 1.12f; else if (dy < -1.5f) pitch *= 0.9f;
                if (next + 1 == (int)beacons.size() && !partial) pitch *= 1.3f;
                snd.Play(snd.ping, pan, vol, pitch);
            }
        }
    }
}
static void StartGuide() { CloseHandle(CreateThread(nullptr, 0, GuideWorker, nullptr, 0, nullptr)); }
