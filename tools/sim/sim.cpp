// Dark Souls Access: the beacon simulator. A virtual player walks the whole game on the nav mesh, following the
// beacons exactly as the mod plans and places them (src\nav.inc is compiled in unchanged), and reports where it
// gets stuck. usage: sim.exe <data dir> [report.txt]
//
// Legs walked: every main-quest step from the one before (a leg the mesh doesn't join, like the crow flight,
// starts at the bonfire nearest the step instead), every sub-objective from the nearest bonfire, and every
// locked door's key from the door.
//
// The walker moves 0.25 m per tick toward the next beacon on the ground plan and stays on the mesh: each step
// must land on the cell it's on or one joined to it. It reaches a beacon as the mod counts one (1.4 m across,
// 2 m in height). Sticking points:
//   PARTIAL   the route can't reach the target (it ends nearest it).
//   OFFMESH   the straight line to the next beacon leaves the mesh (a wall, a gap, a corner cut too close).
//   CLIMB     the line climbs more than 0.6 m in a 0.25 m step off a ladder (a ledge you'd have to jump up).
//   DROP      the line drops more than 3 m in one step (a fall; past 15 m it would kill you).
//   COSTLY    the route goes over a cell it should avoid (wall, inside wall, switched off, hole, upright).
//   HEIGHT    the walker stands under or over a beacon by 2 m or more and can't count it reached.
//   NOTARGET  the walk ends outside the objective's radius.
//   DETOUR    the route is over 3 times the straight distance and over 150 m.
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <string>
#include <vector>
#include <queue>
#include <deque>
#include <unordered_map>
#include <algorithm>
#include "..\..\src\nav.inc"

struct Target { std::string kind, text; V3 p, stand; float radius; int ch = 0; };
struct Place { char cat; V3 p, stand; std::string name; };
static std::vector<Place> places;
static Mesh* M;
static std::vector<int> comp;

static void Components() {
    comp.assign(M->cells.size(), -1); int n = 0;
    for (size_t s = 0; s < M->cells.size(); s++) {
        if (comp[s] >= 0) continue;
        std::deque<int> q{ (int)s }; comp[s] = n;
        while (!q.empty()) {
            int c = q.front(); q.pop_front(); const Cell& C = M->cells[c];
            for (int k = 0; k < C.nl; k++) { int t = M->links[C.l0 + k].to; if (t >= 0 && comp[t] < 0) { comp[t] = n; q.push_back(t); } }
        }
        n++;
    }
}
static float GroundY(int c, const V3& p) { return ClosestOnCell(*M, M->cells[c], p).y; }
// The cell the walker steps onto at p: its own or one within 3 joins, containing p on the ground plan, nearest
// in height to where it was (a ladder cell may be at any height).
static int Step(int cur, const V3& p, float y) {
    std::vector<std::pair<int, int>> q{ { cur, 0 } }; std::unordered_map<int, char> seen{ { cur, 1 } };
    int best = -1; float bd = 1e9f;
    for (size_t i = 0; i < q.size(); i++) {
        int c = q[i].first; const Cell& C = M->cells[c];
        if (Inside(*M, C, p)) {
            float d = fabsf(GroundY(c, p) - y);
            if ((C.flags & 0x20) || (M->cells[cur].flags & 0x20)) d *= 0.1f;
            if (d < bd) { bd = d; best = c; }
        }
        if (q[i].second >= 5) continue;
        for (int k = 0; k < C.nl; k++) { int t = M->links[C.l0 + k].to; if (t >= 0 && !seen[t]) { seen[t] = 1; q.push_back({ t, q[i].second + 1 }); } }
    }
    return best;
}
static std::string Near(const V3& p) {
    const Place* b = nullptr; float bd = 25;
    for (auto& pl : places) { float d = Dist3(pl.p, p); if (d < bd && pl.cat != 'M') { bd = d; b = &pl; } }
    if (!b) return "";
    char s[400]; sprintf_s(s, " [%.0f m from %s]", bd, b->name.c_str()); return s;
}
struct Issue { std::string leg, kind, detail; V3 p; };
static std::vector<Issue> issues;
static void Report(const std::string& leg, const char* kind, const V3& p, const char* fmt, ...) {
    char b[600]; va_list a; va_start(a, fmt); vsprintf_s(b, fmt, a); va_end(a);
    // the same kind at the same spot once per leg
    for (auto& i : issues) if (i.leg == leg && i.kind == kind && Dist3(i.p, p) < 3) return;
    issues.push_back({ leg, kind, b, p });
}

struct Stats { int legs = 0, ok = 0; double metres = 0; };
static Stats st;
// Walk one leg; returns where the walker ended.
static const char* debugFilter = nullptr;
static V3 Walk(const std::string& leg, V3 from, const Target& t) {
    st.legs++;
    bool partial = false; std::vector<int> cells;
    std::vector<V3> route = PlanRoute(*M, from, t.stand, partial, &cells);
    bool debugLeg = debugFilter && leg.find(debugFilter) != std::string::npos;
    if (debugLeg) {
        printf("%s\n  route %d corners over %d cells%s:\n", leg.c_str(), (int)route.size(), (int)cells.size(), partial ? " (partial)" : "");
        for (auto& r : route) printf("    %.2f %.2f %.2f\n", r.x, r.y, r.z);
    }
    size_t before = issues.size();
    if (partial) {
        Report(leg, "PARTIAL", route.back(), "route ends %.1f m from the target", Dist3(route.back(), t.stand));
        // would it join if walls could be climbed? then name the climbs it would need
        std::vector<char> keep = M->oneWay; M->oneWay.clear();
        bool p2 = false; std::vector<int> c2; PlanRoute(*M, from, t.stand, p2, &c2);
        M->oneWay = keep;
        if (!p2)
            for (size_t i = 1; i < c2.size(); i++) {
                int a = c2[i - 1], b = c2[i];
                if (keep[a] != keep[b] && M->cells[b].c.y > M->cells[a].c.y + 0.3f) {
                    // the column climbed: its height
                    size_t j = i; float top = M->cells[b].c.y; while (j < c2.size() && keep[c2[j]]) { top = fmaxf(top, M->cells[c2[j]].c.y); j++; }
                    if (j < c2.size()) top = fmaxf(top, M->cells[c2[j]].c.y);
                    if (keep[b]) Report(leg, "CLIMBWALL", M->cells[a].c, "the only way on climbs %.1f m up a wall the mesh joins (flags %04X)", top - M->cells[a].c.y, M->cells[b].flags & 0xFFFF);
                }
            }
    }
    // vertical runs: upright cells climbed or descended in a row (ladders, and whatever else the mesh joins up a wall)
    std::vector<char> inRun(cells.size(), 0);
    for (size_t i = 0; i < cells.size();) {
        if (!Upright(*M, M->cells[cells[i]])) { i++; continue; }
        size_t j = i; float lo = 1e9f, hi = -1e9f; DWORD fl = 0; bool lad = true;
        while (j < cells.size() && Upright(*M, M->cells[cells[j]])) {
            const Cell& C = M->cells[cells[j]]; lo = fminf(lo, C.c.y); hi = fmaxf(hi, C.c.y); fl |= C.flags & 0xFFFF; if (!(C.flags & 0x20)) lad = false; j++;
        }
        bool ele = false; for (size_t k = i; k < j; k++) if (M->cells[cells[k]].flags & NAV_ELEVATOR) ele = true;
        if (hi - lo > 2.0f && (lad || ele)) { for (size_t k = i; k < j; k++) inRun[k] = 1; }
        else if (hi - lo > 2.0f) {
            for (size_t k = i; k < j; k++) inRun[k] = 1;
            Report(leg, "VERTICAL", M->cells[cells[i]].c, "%s %.0f m over %d upright cells, flags %04X%s", M->cells[cells[j - 1]].c.y > M->cells[cells[i]].c.y ? "up" : "down",
                   hi - lo, (int)(j - i), fl, lad ? " (ladder)" : " (not a known ladder)");
        }
        i = j;
    }
    for (size_t i = 0; i < cells.size(); i++) if (M->extra[cells[i]] >= 40 && !inRun[i]) Report(leg, "COSTLY", M->cells[cells[i]].c, "cell flags %04X", M->cells[cells[i]].flags & 0xFFFF);
    float len = 0; for (size_t i = 1; i < route.size(); i++) len += Dist3(route[i - 1], route[i]);
    st.metres += len;
    float straight = Dist3(from, t.stand);
    if (len > 150 && len > straight * 3) Report(leg, "DETOUR", from, "route %.0f m for %.0f m straight", len, straight);
    std::vector<V3> beacons; std::vector<char> kinds; Beacons(*M, cells, route, beacons, &kinds);
    for (size_t k = 0; k < beacons.size(); k++)
        if (kinds[k] == BK_ELEVATOR && (k == 0 || kinds[k - 1] != BK_ELEVATOR)) { const Lift* L = LiftAt(beacons[k]); Report(leg, "ELEVATOR", beacons[k], "rides %s", L ? L->name.c_str() : "an elevator that isn't in the list"); }
    int cur = FindCell(*M, from); V3 pos = from;
    if (cur < 0) { Report(leg, "OFFMESH", from, "no mesh at the start"); return t.stand; }
    pos.y = GroundY(cur, pos);
    size_t next = 0; int ticks = 0, offs = 0, sinceBest = 0; float slid = 0, bestFd = 1e9f;
    while (next < beacons.size() && ticks < 40000) {
        ticks++;
        size_t nn = (size_t)AdvanceBeacon(*M, cells, beacons, (int)next, pos, &kinds);
        if (nn != next) { next = nn; bestFd = 1e9f; sinceBest = 0; continue; }
        const V3& B = beacons[next];
        float fd = FlatDist(pos, B);
        bool ladder = (M->cells[cur].flags & 0x20) != 0;
        const V3& P = next > 0 ? beacons[next - 1] : route.front();
        bool steep = fabsf(B.y - P.y) > FlatDist(B, P) * 1.2f;
        int kind = kinds.empty() ? 0 : kinds[next];
        if (kind == BK_WALK && next > 0 && !kinds.empty() && kinds[next - 1] == BK_DROP) kind = BK_DROP;   // the fall after a Drop beacon
        if ((fd < 1.4f && (steep || ladder)) || ((kind == BK_ELEVATOR) && fd < 3.0f)) {
            // a ladder climbed or an elevator ridden to the beacon, onto the cell there if there is one
            pos = B; int c = RouteCellAt(*M, cells, B, 1.0f); if (c >= 0) { cur = c; pos.y = GroundY(c, B); }
            next++; continue;
        }
        if (fd < 0.3f) {
            Report(leg, "HEIGHT", B, "beacon %d is %.1f m %s the ground", (int)next + 1, fabsf(B.y - pos.y), B.y > pos.y ? "above" : "below");
            next++; continue;
        }
        float s = fminf(0.25f, fd);
        V3 np{ pos.x + (B.x - pos.x) / fd * s, pos.y, pos.z + (B.z - pos.z) / fd * s };
        int c = Step(cur, np, pos.y);
        if (c >= 0 && GroundY(c, np) - pos.y > 0.6f && !(M->cells[c].flags & 0x20) && !ladder) c = -1;   // a ledge: like a wall
        if (c < 0) {
            // off an edge: a route cell below to land on is a fall (said ahead when it's a Drop beacon)
            int lc = -1; float ly = -1e9f;
            for (int rc : cells) { const Cell& C = M->cells[rc]; if (C.c.y < pos.y - 25 || C.c.y > pos.y || !Inside(*M, C, np)) continue;
                float y = GroundY(rc, np); if (y < pos.y - 0.5f && y > ly) { ly = y; lc = rc; } }
            if (lc >= 0) {
                if (kind != BK_DROP && pos.y - ly > 2.5f) Report(leg, "FALL", np, "falls %.1f m off an edge without a Drop label%s", pos.y - ly, pos.y - ly > 15 ? " (deadly)" : "");
                else if (pos.y - ly > 15) Report(leg, "FALL", np, "the Drop is %.1f m: deadly", pos.y - ly);
                pos = np; pos.y = ly; cur = lc; continue;
            }
        }
        if (c < 0 && !(next + 1 == beacons.size() && fd < 2.6f)) {
            // Against a wall the character slides along it: the nearest direction to the pushed one that moves.
            float ang = atan2f(B.x - pos.x, B.z - pos.z);
            for (int k = 1; k <= 8 && c < 0; k++) {
                for (int sgn = -1; sgn <= 1 && c < 0; sgn += 2) {
                    float a = ang + sgn * k * 0.1745f; float s2 = s * cosf(k * 0.1745f);
                    if (s2 < 0.03f) continue;
                    V3 tp{ pos.x + sinf(a) * s2, pos.y, pos.z + cosf(a) * s2 };
                    int tc = Step(cur, tp, pos.y);
                    if (tc >= 0 && (GroundY(tc, tp) - pos.y <= 0.6f || (M->cells[tc].flags & 0x20))) { c = tc; np = tp; }
                }
            }
            if (c >= 0) { slid += s; if (slid > 2.0f) { Report(leg, "WALL", np, "slides along a wall or ledge for 2 m heading for beacon %d", (int)next + 1); } }
        } else slid = 0;
        // no headway toward the beacon for 6 s (24 ticks of 0.25 s): pinned in a corner
        if (fd < bestFd - 0.05f) { bestFd = fd; sinceBest = 0; } else if (++sinceBest > 24 && c >= 0) c = -1;
        // the last beacon may stand off the mesh on the target itself (a lever, a door): 2.5 m from the mesh
        if (c < 0 && next + 1 == beacons.size() && fd < 2.6f) { pos = B; next++; continue; }
        if (c < 0) {
            // a cell under the point that isn't joined to this one: a seam between mesh pieces, or another floor
            int g = -1; float gd = 1e9f;
            for (size_t i = 0; i < M->cells.size(); i++) {
                const Cell& C = M->cells[i]; if (fabsf(C.c.y - pos.y) > 4 || FlatDist(C.c, np) > 6 || !Inside(*M, C, np)) continue;
                float d = fabsf(GroundY((int)i, np) - pos.y); if (d < gd) { gd = d; g = (int)i; }
            }
            if (debugLeg) {
                printf("  OFFMESH at (%.2f %.2f %.2f) from cell %d flags %04X (%d links); nearest cell under it %d dy %.2f flags %04X; on route: %s\n",
                       np.x, pos.y, np.z, cur, M->cells[cur].flags & 0xFFFF, M->cells[cur].nl, g, gd, g >= 0 ? M->cells[g].flags & 0xFFFF : 0,
                       g >= 0 && std::find(cells.begin(), cells.end(), g) != cells.end() ? "yes" : "no");
                printf("    heading for beacon %d (%.2f %.2f %.2f) from prev (%.2f %.2f %.2f); off the line by %.2f; cur cell on route: %s; cur centre (%.2f %.2f %.2f)\n",
                       (int)next, B.x, B.y, B.z, P.x, P.y, P.z, SegDist(pos, P, B), std::find(cells.begin(), cells.end(), cur) != cells.end() ? "yes" : "no",
                       M->cells[cur].c.x, M->cells[cur].c.y, M->cells[cur].c.z);
                const Cell& C = M->cells[cur];
                for (int k = 0; k < C.nv; k++) { const V3& v = M->verts[M->pv[C.v0 + k]]; printf("      v (%.2f %.2f %.2f)\n", v.x, v.y, v.z); }
                for (int k = 0; k < C.nl; k++) printf("      link edge %d -> %d\n", M->links[C.l0 + k].edge, M->links[C.l0 + k].to);
            }
            if (g >= 0 && gd < 1.0f) { Report(leg, "SEAM", np, "steps onto cell %d not joined to cell %d", g, cur); pos = np; pos.y = GroundY(g, np); cur = g; continue; }
            if (kind == BK_DROP && B.y < pos.y - 1) {
                // a labelled drop: jump off toward the beacon below
                if (pos.y - B.y > 15) Report(leg, "FALL", np, "the Drop is %.1f m: deadly", pos.y - B.y);
                pos = B; int lc = RouteCellAt(*M, cells, B, 1.5f); if (lc >= 0) { cur = lc; pos.y = GroundY(lc, B); }
                next++; bestFd = 1e9f; sinceBest = 0; continue;
            }
            Report(leg, "PINNED", np, "can't get closer to beacon %d of %d (%.1f m away, %.1f m %s): walled off", (int)next + 1, (int)beacons.size(), fd, fabsf(B.y - pos.y), B.y > pos.y ? "up" : "down");
            bestFd = 1e9f; sinceBest = 0;
            // the mod's answer: off the path, new beacons from here
            if (++offs > 6) { Report(leg, "STUCK", pos, "gave up after 6 new routes"); break; }
            int cc = FindCell(*M, pos);
            route = PlanRoute(*M, pos, t.stand, partial, &cells); Beacons(*M, cells, route, beacons, &kinds); next = 0;
            // nudge onto the next cell along the new route so it doesn't fail at the same spot forever
            if (beacons.size() > 1) { V3 b0 = beacons[0]; int c2 = FindCell(*M, b0); if (c2 >= 0) { pos = b0; pos.y = GroundY(c2, b0); cur = c2; } }
            (void)cc;
            continue;
        }
        float ny = GroundY(c, np), dy = ny - pos.y;
        bool lad = ladder || (M->cells[c].flags & 0x20);
        if (dy > 0.6f && !lad) Report(leg, "CLIMB", np, "%.1f m up in one step", dy);
        if (dy < -3.0f && kind != BK_DROP) Report(leg, "FALL", np, "falls %.1f m off an edge without a Drop label%s", -dy, dy < -15 ? " (deadly)" : "");
        if (M->extra[c] >= 40 && M->extra[cur] < 40) Report(leg, "COSTLY", np, "walks onto cell flags %04X", M->cells[c].flags & 0xFFFF);
        pos = np; pos.y = ny; cur = c;
    }
    if (ticks >= 40000) Report(leg, "STUCK", pos, "walk timed out");
    bool at = (FlatDist(pos, t.p) < t.radius && fabsf(pos.y - t.p.y) < 3.5f) || (FlatDist(pos, t.stand) < t.radius && fabsf(pos.y - t.stand.y) < 2.5f);
    if (!at && !partial) Report(leg, "NOTARGET", pos, "walk ended %.1f m from the target", Dist3(pos, t.stand));
    if (issues.size() == before) st.ok++;
    return pos;
}

static std::string Read(const std::string& path) {
    FILE* f = nullptr; if (fopen_s(&f, path.c_str(), "rb") || !f) return "";
    std::string s; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f); return s;
}
static std::vector<std::string> Lines(const std::string& s) {
    std::vector<std::string> out; size_t a = 0;
    while (a < s.size()) { size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size(); std::string l = s.substr(a, e - a); if (!l.empty() && l.back() == '\r') l.pop_back(); out.push_back(l); a = e + 1; }
    return out;
}
static const Place* NearestBonfire(const V3& p) {
    int tc = FindCell(*M, p); const Place* b = nullptr; float bd = 1e9f;
    for (auto& pl : places) {
        if (pl.cat != 'B') continue;
        int c = FindCell(*M, pl.stand); if (c < 0 || tc < 0 || comp[c] != comp[tc]) continue;
        float d = Dist3(pl.p, p); if (d < bd) { bd = d; b = &pl; }
    }
    return b;
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "..\\..\\data";
    debugFilter = getenv("SIMLEG");
    std::wstring wdir(dir.begin(), dir.end());
    LoadLifts(wdir + L"\\dsaccess-lifts.txt");
    if (!LoadMeshes(wdir + L"\\dsaccess-nav.bin")) { printf("no nav mesh\n"); return 1; }
    M = &meshes.begin()->second; Components();
    for (auto& l : Lines(Read(dir + "\\dsaccess-places.txt"))) {
        if (l.empty() || l[0] == '#') continue;
        Place p{}; char cat[4] = "", name[400] = ""; int h, s;
        if (sscanf_s(l.c_str(), "%3s | %f %f %f | %f %f %f | %d | %d | %399[^\r\n]", cat, 4, &p.p.x, &p.p.y, &p.p.z, &p.stand.x, &p.stand.y, &p.stand.z, &h, &s, name, 400) < 10) continue;
        p.cat = cat[0]; p.name = name; places.push_back(p);
    }
    // main quest
    std::vector<Target> steps;
    std::string chapter; int chapterNo = -1;
    for (auto& l : Lines(Read(dir + "\\dsaccess-goals.txt"))) {
        if (l.rfind("main |", 0) == 0) { chapter = l.substr(l.rfind('|') + 2); chapterNo++; continue; }
        if (l.rfind("sub |", 0) != 0) continue;
        Target t; int map; char done[32], text[1500];
        if (sscanf_s(l.c_str(), "sub | %d | %f %f %f | %f %f %f | %f | %31s | %1499[^\r\n]", &map, &t.p.x, &t.p.y, &t.p.z, &t.stand.x, &t.stand.y, &t.stand.z, &t.radius, done, 32, text, 1500) < 10) continue;
        t.kind = "main"; t.ch = chapterNo; t.text = chapter + " / " + std::string(text).substr(0, 70); steps.push_back(t);
    }
    V3 at = steps[0].stand;
    { const Place* b = nullptr; (void)b; }
    // the game starts in the cell: the first step is the key on its floor
    std::vector<V3> bfStands; std::vector<const Place*> bfs;
    for (auto& pl : places) if (pl.cat == 'B') { bfStands.push_back(pl.stand); bfs.push_back(&pl); }
    for (size_t i = 0; i < steps.size(); i++) {
        char leg[200]; sprintf_s(leg, "main %02d", (int)i);
        int a = FindCell(*M, at), b = FindCell(*M, steps[i].stand);
        if (a < 0 || b < 0 || comp[a] != comp[b]) {
            const Place* bf = NearestBonfire(steps[i].stand);
            printf("leg %2d: not joined to the step before (a warp or cutscene); starting at %s\n", (int)i, bf ? bf->name.c_str() : "the step");
            at = bf ? bf->stand : steps[i].stand;
        } else {
            // as the mod does: far on foot or no way on foot, the bonfire to warp to (once there's the Lordvessel)
            bool p = false; std::vector<V3> r = PlanRoute(*M, at, steps[i].stand, p); float L = RouteLength(r);
            if (p || (L > 400 && L > Dist3(at, steps[i].stand) * 2.5f)) {
                float bl = 0; int bi = BestStart(*M, bfStands, steps[i].stand, bl);
                bool warp = steps[i].ch > 4;   // after Anor Londo's Lordvessel
                if (bi >= 0 && (p || (warp && bl + 50 < L))) {
                    Report(std::string(leg) + " " + steps[i].text, warp ? "WARP" : "NOFOOT", at, "%s; %s %s (%.0f m from there)",
                           p ? "no way on foot from the step before" : "far on foot", warp ? "the guide says to warp to" : "before the Lordvessel there's no warping: the player must find",
                           bfs[bi]->name.c_str(), bl);
                    at = bfStands[bi];
                }
            }
        }
        at = Walk(std::string(leg) + " " + steps[i].text, at, steps[i]);
        if (FlatDist(at, steps[i].stand) > steps[i].radius + 2) at = steps[i].stand;   // carry on from the step itself
    }
    int mainIssues = (int)issues.size();
    // sub-objectives from the nearest bonfire
    for (auto& pl : places) {
        if (pl.cat != 'S') continue;
        const Place* bf = NearestBonfire(pl.stand);
        Target t{ "sub", pl.name, pl.p, pl.stand, 2.0f };
        if (!bf) { Report("sub " + pl.name, "PARTIAL", pl.p, "no bonfire on the same mesh piece"); continue; }
        Walk("sub " + pl.name + " (from " + bf->name + ")", bf->stand, t);
    }
    // locked doors' keys
    for (auto& l : Lines(Read(dir + "\\dsaccess-locks.txt"))) {
        if (l.empty() || l[0] == '#') continue;
        V3 d{}, k{}; int o1, o2, k1, k2, kf; char name[200] = "";
        if (sscanf_s(l.c_str(), "%f %f %f | %d,%d | %d,%d | %199[^|]| %f %f %f | %d", &d.x, &d.y, &d.z, &o1, &o2, &k1, &k2, name, 200, &k.x, &k.y, &k.z, &kf) < 12) continue;
        if (k.x == 0 && k.y == 0 && k.z == 0) continue;
        int a = FindCell(*M, d), b = FindCell(*M, k); if (a < 0 || b < 0 || comp[a] != comp[b]) continue;
        Target t{ "key", name, k, k, 2.5f };
        Walk(std::string("key ") + name + "from its door", d, t);
    }

    // every ladder, up and down: the route must climb it (not walk around), with Ladder beacons, and the walker
    // must get to the other end
    int ladOk = 0, ladBad = 0;
    for (auto& R : ladderRuns) {
        for (int dir = 0; dir < 2; dir++) {
            V3 a = dir ? R.top : R.foot, b = dir ? R.foot : R.top;
            char leg[300]; sprintf_s(leg, "ladder %s %s (%.1f %.1f %.1f), %.1f m", dir ? "down" : "up", R.where.c_str(), R.foot.x, R.foot.y, R.foot.z, R.top.y - R.foot.y);
            bool p = false; std::vector<int> cs; std::vector<V3> r = PlanRoute(*M, a, b, p, &cs);
            std::vector<V3> bc; std::vector<char> ks; Beacons(*M, cs, r, bc, &ks);
            bool labelled = std::find(ks.begin(), ks.end(), (char)BK_LADDER) != ks.end();
            float L = RouteLength(r), h = fabsf(b.y - a.y);
            size_t before = issues.size();
            if (p) Report(leg, "LADDER", a, "no route from one end to the other");
            else if (L > h + 10) Report(leg, "LADDER", a, "the route walks %.0f m instead of climbing %.1f m", L, h);
            else if (!labelled) Report(leg, "LADDER", a, "climbed, but no beacon is labelled Ladder");
            if (issues.size() == before) {
                Target t{ "ladder", leg, b, b, 2.0f };
                Walk(leg, a, t);
            }
            if (issues.size() == before) ladOk++; else ladBad++;
        }
    }
    printf("ladders: %d climbs fine, %d with a problem\n", ladOk, ladBad);

    FILE* out = stdout; if (argc > 2) fopen_s(&out, argv[2], "w");
    fprintf(out, "Beacon simulation: %d legs, %d without a sticking point, %.1f km walked. %d sticking points (%d on the main quest).\n\n",
            st.legs, st.ok, st.metres / 1000, (int)issues.size(), mainIssues);
    std::unordered_map<std::string, int> kinds; for (auto& i : issues) kinds[i.kind]++;
    for (auto& k : kinds) fprintf(out, "  %-9s %d\n", k.first.c_str(), k.second);
    fprintf(out, "\n");
    // by place: the same kind within 6 m is one sticking point, with the legs that meet it
    struct Spot { std::string kind, detail; V3 p; std::vector<std::string> legs; bool main = false; };
    std::vector<Spot> spots;
    for (auto& i : issues) {
        Spot* s = nullptr;
        for (auto& sp : spots) if (sp.kind == i.kind && Dist3(sp.p, i.p) < 6) { s = &sp; break; }
        if (!s) { spots.push_back({ i.kind, i.detail, i.p, {} }); s = &spots.back(); }
        s->legs.push_back(i.leg.substr(0, 60)); if (i.leg.rfind("main", 0) == 0) s->main = true;
    }
    const char* order[] = { "LADDER", "STUCK", "PINNED", "NOTARGET", "PARTIAL", "NOFOOT", "CLIMBWALL", "FALL", "HEIGHT", "DROP", "CLIMB", "WALL", "SEAM", "VERTICAL", "COSTLY", "DETOUR", "ELEVATOR", "WARP" };
    for (const char* k : order) {
        int n = 0; for (auto& s : spots) if (s.kind == k) n++;
        if (!n) continue;
        fprintf(out, "== %s: %d places ==\n", k, n);
        for (int pass = 0; pass < 2; pass++)
            for (auto& s : spots) {
                if (s.kind != k || s.main != (pass == 0)) continue;
                fprintf(out, "  %s(%.1f %.1f %.1f) %s%s\n    %d legs: %s%s\n", s.main ? "MAIN " : "", s.p.x, s.p.y, s.p.z, s.detail.c_str(), Near(s.p).c_str(),
                        (int)s.legs.size(), s.legs[0].c_str(), s.legs.size() > 1 ? " ..." : "");
            }
        fprintf(out, "\n");
    }
    if (out != stdout) fclose(out);
    printf("%d legs, %d clean, %d sticking points\n", st.legs, st.ok, (int)issues.size());
    return 0;
}
