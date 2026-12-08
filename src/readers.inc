// ----- list readers -----
// Most menus are a column of labels, each with its value on the same row to the right. Each dialog class
// keeps its cursor in its own field. The label of item N is found either as child (labelBase + N) of the
// dialog itself, or, when the labels sit in a nested dialog, by its FMG message id in any open dialog. The
// value is whatever text of the label's dialog overlaps that row and starts to the right of the label.
// For a dialog whose cursor field is unknown, the item is the label under the FrpgMenuDlgCursor highlight.
static const int SEL_FROM_CURSOR = -1;
struct ClassInfo {
    const char* name; const wchar_t* screen;
    int selOffset;                 // dword holding the cursor, or SEL_FROM_CURSOR
    int selMin, selMax;
    int labelBase;                 // label child = labelBase + (sel - selMin), or -1 to use labelIds
    std::vector<int> labelIds;     // FMG ids of the labels, item selMin first
    int readyOffset = -1;          // byte that must be non-zero before the list is live
    const wchar_t* notReadyText = nullptr;  // spoken while that byte is zero
    int watchChild = -1;           // child whose text is spoken when it changes (a tab name)
    int descChild = -1;            // child read after the item when it changes (a description box)
    int numIndex = -1, numOffset = 0;  // item whose value is the number at dialog+numOffset (a slider)
    int titleChild = -1;           // child read with the screen name when the dialog opens (a message)
    const wchar_t* firstLabel = nullptr;  // item selMin's label when its row shows only a value (Name)
};
static const ClassInfo classes[] = {
    // Title: +100 is 2 NEW GAME, 3 LOAD GAME (skipped without a save), 4 PC settings, 5 Key settings,
    // 6 Quit Dark Souls, 7 Steam; texts are children 19-24. +10C is 0 while PRESS START BUTTON shows.
    { "FrpgMenuDlgTitle", L"Main menu", 0x100, 2, 7, 19, {}, 0x10C, L"Press start button" },
    // PC settings: +130 is 0 Resolution, 1 Frequency, 2 Full screen, 3 Anti-Aliasing, 4 Motion Blur, 5 OK, 6 Initialize.
    { "FrpgMenuDlgPcOption", L"PC settings", 0x130, 0, 6, 10 },
    // Key settings: +F4 is rows 0-9 of the current tab, 10 OK, 11 Initialize; child 13 is the tab's name.
    { "FrpgMenuDlgKeyOption", L"Key settings", 0xF4, 0, 11, 14, {}, -1, nullptr, 13 },
    // Brightness (shown before a new game): +10C is 0 Brightness, 1 OK, 2 Initialize; +F4 is the brightness.
    { "FrpgMenuDlgDispOption", L"Brightness. Adjust brightness until flame is visible and dragon invisible.", 0x10C, 0, 2, -1,
      { 114103, 114301, 114300 }, -1, nullptr, -1, -1, 0, 0xF4 },
    // Game options (controls, display, sound): the cursor field is not known yet, so the highlight is used.
    { "FrpgMenuDlgEnvOption", L"Options", SEL_FROM_CURSOR, 0, 14, -1,
      { 114002, 114003, 114004, 114007, 114008, 114006, 114101, 114102, 114104, 114202, 114203, 114204, 114251, 114301, 114300 } },
    // Character creation: +100 is 0 Name, 1 Sex, 2 Class, 3 Gift, 4 Physique, 5 Face, 6 Hair, 7 Color,
    // 8 Customize, 9 ACCEPT (left of ACCEPT is Physique). The labels are in a nested dialog; the name row
    // has only the name itself.
    { "FrpgMenuDlgCharacterSeat", L"Create character", 0x100, 0, 9, -1,
      { 201000, 101001, 101017, 101014, 133100, 133101, 133102, 133103, 133104, 3004 },
      -1, nullptr, -1, -1, -1, 0, -1, L"Name" },
    // A choice list opened from character creation (sex, class, gift, ...): +100 is the row, labels are
    // children 35-44, child 45 describes the highlighted choice.
    { "FrpgMenuDlgSelectSeat", nullptr, 0x100, 0, 9, 35, {}, -1, nullptr, -1, 45 },
};
static const ClassInfo* FindClass(const std::string& n) {
    for (auto& c : classes) if (n == c.name) return &c;
    return nullptr;
}

// Dialogs updated within the last few frames.
static std::vector<DWORD> OpenDialogs() {
    std::vector<DWORD> out; DWORD now = GetTickCount();
    for (auto& d : dialogs) if (now - d.second.lastSeen < 200) out.push_back(d.first);
    return out;
}
struct Found { DWORD dlg = 0; int child = -1; TextItem t; };
static bool FindTextById(int id, Found& f) {
    for (DWORD dlg : OpenDialogs()) {
        int n = ChildCount(dlg);
        for (int i = 0; i < n; i++) {
            TextItem t;
            if (ChildText(dlg, i, t) && t.msgId == id) { f.dlg = dlg; f.child = i; f.t = t; return true; }
        }
    }
    return false;
}

// Texts of the label's dialog on the label's row, right of it; other labels of the list are not values.
static std::wstring RowValue(DWORD dlg, int labelChild, const std::vector<int>& otherIds, int firstLabel, int lastLabel) {
    TextItem label; if (!ChildText(dlg, labelChild, label)) return L"";
    std::wstring v; int n = ChildCount(dlg);
    for (int i = 0; i < n; i++) {
        if (i == labelChild || (i >= firstLabel && i <= lastLabel)) continue;
        TextItem t; if (!ChildText(dlg, i, t) || t.text.empty()) continue;
        bool isLabel = false; for (int id : otherIds) if (id == t.msgId) isLabel = true;
        if (isLabel) continue;
        int overlap = min(t.y1, label.y1) - max(t.y0, label.y0);
        if (overlap < (label.y1 - label.y0) / 2 || t.x0 <= label.x0) continue;
        if (!v.empty()) v += L" ";
        v += t.text;
    }
    return v;
}

// The highlight bar: the rectangle (floats at +78) of the FrpgMenuDlgCursor that best covers one of the labels.
static int SelFromCursor(const ClassInfo& ci) {
    int best = INT_MIN; float bestArea = 0;
    for (DWORD dlg : OpenDialogs()) {
        if (dialogs[dlg].cls != "FrpgMenuDlgCursor") continue;
        float r[4]; if (!Rd(dlg + 0x78, r, sizeof r)) continue;
        for (size_t k = 0; k < ci.labelIds.size(); k++) {
            Found f; if (!FindTextById(ci.labelIds[k], f)) continue;
            float w = min(r[2], (float)f.t.x1) - max(r[0], (float)f.t.x0), h = min(r[3], (float)f.t.y1) - max(r[1], (float)f.t.y0);
            if (w > 0 && h > 0 && w * h > bestArea) { bestArea = w * h; best = ci.selMin + (int)k; }
        }
    }
    return best;
}

static std::wstring ItemText(DWORD dlg, const ClassInfo& ci, int sel, std::wstring& label) {
    std::wstring value;
    if (ci.labelBase >= 0) {
        int child = ci.labelBase + (sel - ci.selMin);
        label = ChildString(dlg, child);
        value = RowValue(dlg, child, ci.labelIds, ci.labelBase, ci.labelBase + (ci.selMax - ci.selMin));
    } else if (sel - ci.selMin < (int)ci.labelIds.size()) {
        Found f;
        if (FindTextById(ci.labelIds[sel - ci.selMin], f)) { label = f.t.text; value = RowValue(f.dlg, f.child, ci.labelIds, -1, -1); }
    }
    if (sel == ci.numIndex) value = std::to_wstring(I32(dlg + ci.numOffset));
    if (sel == ci.selMin && ci.firstLabel) { value = label.empty() ? L"blank" : label; label = ci.firstLabel; }
    if (label.empty() && !value.empty()) { label = value; value.clear(); }
    if (label.empty()) label = L"blank";
    return value.empty() ? label : label + L", " + value;
}

static std::wstring lastHelp;
static void Announce(DWORD dlg, DlgState& st);
// Only the newest open menu speaks (a choice list over character creation, a message box over a screen).
// When it closes, the menu underneath gets the focus back and reads its current item again.
static DWORD focusDlg;
static bool TakeFocus(DWORD dlg, DlgState& st) {
    DWORD now = GetTickCount();
    auto it = dialogs.find(focusDlg);
    // Message boxes have their own reader (ReadGeneral) and count as open menus too; without this a message box
    // lost and retook the focus every frame and said its button 30 times a second.
    bool alive = it != dialogs.end() && now - it->second.lastSeen < 250 && (FindClass(it->second.cls) || it->second.cls == "FrpgMenuDlgGeneral");
    if (dlg == focusDlg && alive) return true;
    if (!alive || st.firstSeen > it->second.firstSeen) {
        if (focusDlg && !alive && st.lastSel != INT_MIN && st.lastSel != INT_MIN + 1) st.lastSel = INT_MIN + 3; // re-read the item
        focusDlg = dlg;
        return true;
    }
    return false;
}
static void ReadList(DWORD dlg, DlgState& st, const ClassInfo& ci) {
    if (!TakeFocus(dlg, st)) return;
    if (ci.readyOffset >= 0 && !U8(dlg + ci.readyOffset)) {
        if (st.lastSel != INT_MIN + 1) { st.lastSel = INT_MIN + 1; st.lastText.clear(); if (ci.notReadyText) Speak(ci.notReadyText, true); }
        return;
    }
    // Finding the label under the highlight searches every open dialog, so it runs ten times a second.
    if (ci.selOffset == SEL_FROM_CURSOR) { DWORD now = GetTickCount(); if (now - st.lastPoll < 100) return; st.lastPoll = now; }
    int sel = ci.selOffset == SEL_FROM_CURSOR ? SelFromCursor(ci) : I32(dlg + ci.selOffset);
    bool announceScreen = st.lastSel == INT_MIN || st.lastSel == INT_MIN + 1;
    std::wstring speech;
    if (announceScreen && ci.screen) speech = ci.screen;
    if (ci.titleChild >= 0) {
        // A message box is reused for different messages, so a new message counts as a new screen.
        std::wstring msg = ChildString(dlg, ci.titleChild);
        // A box without buttons ("Used Dungeon Cell Key") has its few texts elsewhere: read them all.
        if (msg.empty()) { if (ChildCount(dlg) < 5) Announce(dlg, st); else st.lastSel = INT_MIN; return; }
        if (msg != st.lastTab) { st.lastTab = msg; announceScreen = true; speech = msg; }
    }
    std::wstring tabSpeech;
    if (ci.watchChild >= 0) {
        std::wstring tab = ChildString(dlg, ci.watchChild);
        // A tab's name can fill in a frame after the dialog opens, so it is queued after the item.
        if (tab != st.lastTab) { st.lastTab = tab; tabSpeech = tab; }
    }
    if (sel >= ci.selMin && sel <= ci.selMax) {
        std::wstring label, item = ItemText(dlg, ci, sel, label);
        if (sel != st.lastSel || announceScreen) speech += (speech.empty() ? L"" : L", ") + item;
        else if (item != st.lastText && item.size() > label.size() + 2) speech += (speech.empty() ? L"" : L", ") + item.substr(label.size() + 2); // value changed in place
        st.lastText = item;
        st.lastSel = sel;
    } else if (announceScreen) st.lastSel = INT_MIN + 2;
    if (!speech.empty()) Speak(speech, true);
    if (!tabSpeech.empty()) Speak(tabSpeech, false);
    if (ci.descChild >= 0) {
        std::wstring desc = ChildString(dlg, ci.descChild);
        if (desc != st.lastDesc) { st.lastDesc = desc; if (!desc.empty()) Speak(desc, false); }
    }
    // The help line at the top changes with the selected item; it is read after the item.
    std::wstring help = Clean(TagValue(L"lineHelp"));
    if (help != lastHelp) { if (!help.empty()) Speak(help, false); lastHelp = help; }
}


// ----- announced dialogs -----
// Dialogs whose texts are read whenever they change: action prompts ("Open", "Pillage corpse"), items picked
// up, what people say, messages on the floor.
static const char* const kAnnounced[] = { "FrpgMenuDlgMapAction", "FrpgMenuDlgBossGauge","FrpgMenuDlgGetItem", "FrpgMenuDlgItemGet", "FrpgMenuDlgItemGetPlate", "FrpgMenuDlgTalk", "FrpgMenuDlgTalkMsgbox",
    "FrpgMenuDlgBloodMsgDisplay", "FrpgMenuDlgSOSMsgDisplay", "FrpgMenuDlgInfo", "FrpgMenuDlgSimpleInfo", "FrpgMenuDlgObjScrollMsg" };
// The action prompt on screen now (refreshed every frame it shows), for the guide's "Blocked" advice.
static std::mutex promptLock; static std::wstring lastPrompt; static DWORD lastPromptTick;
// The boss health bar on screen now and its name, for the guide.
static std::mutex bossLock; static std::wstring bossName; static DWORD bossGaugeTick;
static bool IsAnnounced(const std::string& cls) { for (auto a : kAnnounced) if (cls == a) return true; return false; }
static void Announce(DWORD dlg, DlgState& st) {
    std::wstring all; int n = ChildCount(dlg);
    for (int i = 0; i < n; i++) {
        TextItem t; if (!ChildText(dlg, i, t)) continue;
        if (t.raw.find(L"keyGuide") != std::wstring::npos) continue;   // the button guide line (:Select :Enter :Close)
        std::wstring s = t.text;
        while (!s.empty() && (s[0] == L':' || s[0] == L' ')) s.erase(0, 1);   // ":Pillage corpse" after its button glyph
        if (s.empty() || all.find(s) != std::wstring::npos) continue;
        if (!all.empty()) all += L", ";
        all += s;
    }
    // The same words from two dialogs at once (the game keeps two prompt dialogs) are said once.
    static std::wstring lastAll; static DWORD lastAllTick;
    if (st.cls == "FrpgMenuDlgBossGauge" && !all.empty()) {
        // The bar also shows the damage of each hit; only its name is said (health comes from the guide).
        size_t c = all.find(L", "); if (c != std::wstring::npos) all.resize(c);
        std::lock_guard<std::mutex> g(bossLock); bossName = all; bossGaugeTick = GetTickCount();
    }
    if (st.cls == "FrpgMenuDlgMapAction" && !all.empty()) { std::lock_guard<std::mutex> g(promptLock); lastPrompt = all; lastPromptTick = GetTickCount(); }
    if (all != st.lastText) {
        st.lastText = all;
        if (!all.empty() && !(all == lastAll && GetTickCount() - lastAllTick < 1500)) { Speak(all, false); Log("ANNOUNCE " + st.cls + ": " + Utf8(all)); }
        if (!all.empty()) { lastAll = all; lastAllTick = GetTickCount(); }
    }
}

// ----- message boxes (FrpgMenuDlgGeneral, the game's GenDialog) -----
// Their layouts differ (a notice with OK, a question with OK and CANCEL, a one-line note with no button), so
// texts are sorted by what they are: a <?sysmsg@N?> text is a button, the rest is the message. +130 is the
// button chosen, counted from the left.
static std::atomic<DWORD> doorRefusedTick{ 0 };
static void ReadGeneral(DWORD dlg, DlgState& st) {
    if (!TakeFocus(dlg, st)) return;
    std::wstring msg; std::vector<std::wstring> buttons;
    int n = ChildCount(dlg);
    for (int i = 0; i < n; i++) {
        TextItem t; if (!ChildText(dlg, i, t) || t.text.empty()) continue;
        if (t.raw.compare(0, 9, L"<?sysmsg@") == 0) buttons.push_back(t.text);
        else { if (!msg.empty()) msg += L" "; msg += t.text; }
    }
    if (msg.empty() && buttons.empty()) { st.lastSel = INT_MIN; return; }
    int sel = buttons.size() > 1 ? I32(dlg + 0x130) : 0;
    std::wstring button = sel >= 0 && sel < (int)buttons.size() ? buttons[sel] : L"";
    if (msg != st.lastTab) {
        st.lastTab = msg; st.lastSel = sel;
        if (msg.find(L"open from this side") != std::wstring::npos || msg.find(L"ocked") != std::wstring::npos) doorRefusedTick = GetTickCount();
        Speak(msg + (button.empty() ? L"" : L", " + button), true);
        Log("MESSAGE " + Utf8(msg));
    } else if (sel != st.lastSel) { st.lastSel = sel; if (!button.empty()) Speak(button, true); }
}
