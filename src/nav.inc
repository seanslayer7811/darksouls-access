// ---------- nav meshes and routes ----------
// Ported from RE5 Access (beacon.inl 0.18): A* over nav mesh cells, then string pulling through the shared
// edges. Dark Souls' meshes come from the game's own map archives (map\mAA_BB_CC_DD\*.nvmbnd), joined across
// their pieces and written to dsaccess-nav.bin by tools\buildnav.py. Units here are metres.
//
// dsaccess-nav.bin: "DSNV", u32 version 1, u32 map count; per map: u32 map id (0xAABBCCDD), u32 vertices,
// u32 cells, u32 corner indices, u32 links; f32 x y z per vertex; per cell u32 first corner, u32 corners,
// u32 first link, u32 links, u32 flags; u32 vertex per corner; per link u32 cell, u32 edge (corner k to k+1).
struct V3 { float x, y, z; };
struct Cell { int v0, nv, l0, nl; DWORD flags; V3 c; };
struct NLink { int to, edge; };
// A bridge joins cells the mesh doesn't: a ladder's foot and top, an elevator's two stops, a drop.
struct Bridge { int from, to; V3 a, b; int kind; float cost; };
struct Mesh {
    DWORD map = 0; std::vector<V3> verts; std::vector<int> pv; std::vector<Cell> cells; std::vector<NLink> links;
    std::vector<char> blocked; std::vector<Bridge> bridges; std::vector<std::vector<int>> bridgesFrom;
    std::vector<float> extra;   // added cost of entering a cell, in metres (see CellCosts)
    std::vector<char> oneWay;   // cells you can only go down (see MarkOneWay)
    std::vector<float> wallSpan; // a one-way wall's height: the fall
};
// What a route avoids. The nav mesh flags (high word of the NVM triangle field; names from SoulsFormats):
// WALL 1000h cells are mostly upright (1,250 of 1,682), INSIDE_WALL 1 inside geometry, DISABLE 8000h switched
// off by events, HOLE 10h gaps in the floor: each costs as much as 40 m of walking, so a route uses one only
// when there's no other way. An upright cell (normal under 53 degrees from up) costs the same. EDGE 80h runs
// along drops: 2 m, so routes keep to the middle. DEGENERATE 800h: 5 m. LADDER 20h cells are flat and free.
static bool Upright(const Mesh& m, const Cell& c) {
    if (c.nv < 3) return false;
    const V3& a = m.verts[m.pv[c.v0]]; const V3& b = m.verts[m.pv[c.v0 + 1]]; const V3& d = m.verts[m.pv[c.v0 + 2]];
    float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = d.x - a.x, vy = d.y - a.y, vz = d.z - a.z;
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, L = sqrtf(nx * nx + ny * ny + nz * nz);
    return L > 1e-6f && fabsf(ny) / L < 0.6f;
}
// dsaccess-lifts.txt (tools\lifts.py): kind | x z | bottom y | top y | name. Kind E: an elevator, from the maps'
// elevator regions. Kind L: a ladder object the mesh doesn't flag (Blighttown's: their walls become ladder
// cells, 2 m around). Loaded before the meshes.
// Kind R: a ladder, foot x y z | top x y z | where; each one's foot is joined to its top (a bridge), so every
// ladder is in the beacon network.
struct Lift { float x, z, lo, hi; std::string name; };
static std::vector<Lift> lifts, ladderObjs;
struct LadderRun { V3 foot, top; std::string where; };
static std::vector<LadderRun> ladderRuns;
static bool LoadLifts(const std::wstring& path) {
    FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    char line[400];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        if (line[0] == 'R') {
            LadderRun R{}; char where[200] = "";
            if (sscanf_s(line, "R | %f %f %f | %f %f %f | %199[^\r\n]", &R.foot.x, &R.foot.y, &R.foot.z, &R.top.x, &R.top.y, &R.top.z, where, (unsigned)sizeof where) >= 6) {
                R.where = where; ladderRuns.push_back(R);
            }
            continue;
        }
        Lift L{}; char kind[4] = "", name[200] = "";
        if (sscanf_s(line, "%3s | %f %f | %f | %f | %199[^\r\n]", kind, (unsigned)sizeof kind, &L.x, &L.z, &L.lo, &L.hi, name, (unsigned)sizeof name) < 6) continue;
        L.name = name; (kind[0] == 'L' ? ladderObjs : lifts).push_back(L);
    }
    fclose(f); return true;
}
// The elevator whose shaft is at p (within 8 m across, between its stops), or null.
static const Lift* LiftAt(const V3& p) {
    const Lift* best = nullptr; float bd = 8;
    for (auto& L : lifts) {
        float d = sqrtf((p.x - L.x) * (p.x - L.x) + (p.z - L.z) * (p.z - L.z));
        if (d < bd && p.y > L.lo - 3 && p.y < L.hi + 3) { bd = d; best = &L; }
    }
    return best;
}
// Ladders: the game flags only the flat cells at a ladder's foot and top (LADDER 20h); the climb between is a
// column of upright cells with no flags. Those joined to a ladder cell, directly or up the column, are flagged
// LADDER too, so routes climb ladders instead of walking far around them, and beacons there are labelled.
static void MarkLadders(Mesh& m) {
    std::vector<int> q;
    // ladder objects the mesh doesn't flag: the upright cells beside them
    for (auto& L : ladderObjs)
        for (size_t i = 0; i < m.cells.size(); i++) {
            Cell& C = m.cells[i];
            if (C.c.y < L.lo || C.c.y > L.hi || (C.flags & 0x8000)) continue;
            float dx = C.c.x - L.x, dz = C.c.z - L.z; if (dx * dx + dz * dz > 2.0f * 2.0f || !Upright(m, C)) continue;
            C.flags |= 0x20; q.push_back((int)i);
        }
    for (size_t i = 0; i < m.cells.size(); i++) if (m.cells[i].flags & 0x20) q.push_back((int)i);
    int marked = 0;
    for (size_t i = 0; i < q.size(); i++) {
        const Cell& C = m.cells[q[i]];
        for (int k = 0; k < C.nl; k++) {
            int t = m.links[C.l0 + k].to; if (t < 0) continue;
            Cell& T = m.cells[t];
            if ((T.flags & 0xFFFF) == 0 && Upright(m, T)) { T.flags |= 0x20; q.push_back(t); marked++; }
        }
    }
    (void)marked;
}
// Elevators: the mesh joins an elevator's stops with a shaft of upright cells. Those cells get ELEVATOR
// (10000h, the mod's own flag above the game's 16): cheap to route through (the ride), and beacons skip the shaft.
static const DWORD NAV_ELEVATOR = 0x10000;
static void MarkElevators(Mesh& m) {
    std::vector<char> seen(m.cells.size(), 0);
    for (size_t s = 0; s < m.cells.size(); s++) {
        if (seen[s] || (m.cells[s].flags & 0x20) || !Upright(m, m.cells[s])) continue;
        std::vector<int> g{ (int)s }; seen[s] = 1; bool lift = false;
        for (size_t i = 0; i < g.size(); i++) {
            const Cell& C = m.cells[g[i]];
            if (LiftAt(C.c)) lift = true;
            for (int k = 0; k < C.nl; k++) {
                int t = m.links[C.l0 + k].to; if (t < 0) continue;
                const Cell& T = m.cells[t];
                if (Upright(m, T) && !(T.flags & 0x20) && !seen[t]) { seen[t] = 1; g.push_back(t); }
            }
        }
        if (lift) for (int c : g) m.cells[c].flags |= NAV_ELEVATOR;
    }
}
// One way down: an upright cell that's neither a ladder nor an elevator is a wall you can only drop down (the
// Asylum's balcony onto its demon, the hole into the Abyss, the pit to Nito). Routes never climb one: a step
// that gains height between such a cell and a floor is closed (see AStar).
// Only walls over 2 m tall: lower upright faces are steps and steep bits of stair the mesh joins both ways.
static void MarkOneWay(Mesh& m) {
    m.oneWay.assign(m.cells.size(), 0); m.wallSpan.assign(m.cells.size(), 0.f);
    std::vector<char> seen(m.cells.size(), 0);
    auto wall = [&](int i) { const Cell& c = m.cells[i]; return !(c.flags & (0x20 | NAV_ELEVATOR)) && Upright(m, c); };
    for (size_t s = 0; s < m.cells.size(); s++) {
        if (seen[s] || !wall((int)s)) continue;
        std::vector<int> g{ (int)s }; seen[s] = 1; float lo = 1e9f, hi = -1e9f;
        for (size_t i = 0; i < g.size(); i++) {
            const Cell& C = m.cells[g[i]];
            for (int k = 0; k < C.nv; k++) { float y = m.verts[m.pv[C.v0 + k]].y; lo = fminf(lo, y); hi = fmaxf(hi, y); }
            for (int k = 0; k < C.nl; k++) { int t = m.links[C.l0 + k].to; if (t >= 0 && !seen[t] && wall(t)) { seen[t] = 1; g.push_back(t); } }
        }
        if (hi - lo > 2.0f) for (int c : g) { m.oneWay[c] = 1; m.wallSpan[c] = hi - lo; }
    }
}
static void CellCosts(Mesh& m) {
    MarkLadders(m); MarkElevators(m); MarkOneWay(m);
    m.extra.assign(m.cells.size(), 0.f);
    for (size_t i = 0; i < m.cells.size(); i++) {
        const Cell& c = m.cells[i]; float e = 0;
        if (c.flags & (0x1000 | 0x0001 | 0x8000 | 0x0010)) e += 40;
        if (c.flags & 0x0080) e += 2;
        if (c.flags & 0x0800) e += 5;
        if (!(c.flags & (0x20 | NAV_ELEVATOR)) && Upright(m, c) && e < 40) e += 40;
        if ((c.flags & 0x20) && Upright(m, c)) e += 1;   // climbing is slower than walking
        if (c.flags & NAV_ELEVATOR) e = 3;               // the ride (whatever the shaft's own flags)
        // a one-way wall: free inside (the fall itself is charged once, on the way in: see dropCost)
        if (!m.oneWay.empty() && m.oneWay[i]) e = 0;
        m.extra[i] = e;
    }
}
static float FlatDist(const V3& a, const V3& b) { float x = a.x - b.x, z = a.z - b.z; return sqrtf(x * x + z * z); }
static float Dist3(const V3& a, const V3& b) { float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return sqrtf(x * x + y * y + z * z); }

static std::unordered_map<DWORD, Mesh> meshes;
static void LinkLadders(Mesh& m);
static bool LoadMeshes(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(f, nullptr), got = 0; std::vector<BYTE> b(size);
    ReadFile(f, b.data(), size, &got, nullptr); CloseHandle(f);
    if (got != size || size < 12 || memcmp(b.data(), "DSNV", 4) != 0) return false;
    size_t p = 12; DWORD count = *(DWORD*)&b[8];
    auto u32 = [&](DWORD& v) { if (p + 4 > b.size()) return false; v = *(const DWORD*)&b[p]; p += 4; return true; };
    for (DWORD m = 0; m < count; m++) {
        DWORD id, nv, nc, ncorner, nl;
        if (!u32(id) || !u32(nv) || !u32(nc) || !u32(ncorner) || !u32(nl)) return false;
        Mesh& mesh = meshes[id]; mesh.map = id;
        if (p + (size_t)nv * 12 + (size_t)nc * 20 + (size_t)ncorner * 4 + (size_t)nl * 8 > b.size()) return false;
        mesh.verts.resize(nv); memcpy(mesh.verts.data(), &b[p], nv * 12); p += nv * 12;
        mesh.cells.resize(nc);
        for (DWORD i = 0; i < nc; i++) {
            const DWORD* c = (const DWORD*)&b[p]; p += 20;
            mesh.cells[i] = { (int)c[0], (int)c[1], (int)c[2], (int)c[3], c[4], {} };
        }
        mesh.pv.resize(ncorner); for (DWORD i = 0; i < ncorner; i++) { mesh.pv[i] = *(const int*)&b[p]; p += 4; }
        mesh.links.resize(nl); for (DWORD i = 0; i < nl; i++) { mesh.links[i] = { *(const int*)&b[p], *(const int*)&b[p + 4] }; p += 8; }
        for (auto& c : mesh.cells) {
            V3 s{}; for (int k = 0; k < c.nv; k++) { const V3& v = mesh.verts[mesh.pv[c.v0 + k]]; s.x += v.x; s.y += v.y; s.z += v.z; }
            c.c = { s.x / c.nv, s.y / c.nv, s.z / c.nv };
        }
        mesh.blocked.assign(nc, 0); mesh.bridgesFrom.assign(nc, {});
        CellCosts(mesh);
        LinkLadders(mesh);
    }
    return true;
}

static float Cross(const V3& a, const V3& b, const V3& c) { return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x); }
static bool Inside(const Mesh& m, const Cell& c, const V3& p) {
    bool pos = false, neg = false;
    for (int k = 0; k < c.nv; k++) {
        const V3& a = m.verts[m.pv[c.v0 + k]]; const V3& b = m.verts[m.pv[c.v0 + (k + 1) % c.nv]];
        float s = Cross(a, b, p); if (s > 0) pos = true; else if (s < 0) neg = true;
    }
    return !(pos && neg);
}
// The cell under a point: one that contains it on the ground plan and lies at most 2.5 m below or 1 m above it;
// otherwise the nearest cell centre within 8 m (goals often sit on a door or a ledge just off the mesh).
static int FindCell(const Mesh& m, const V3& p) {
    // Walls, steep and switched-off cells (extra cost 40 or more) only when nothing else fits.
    for (int pass = 0; pass < 2; pass++) {
        int best = -1; float bestDy = 1e9f;
        for (size_t i = 0; i < m.cells.size(); i++) {
            if (pass == 0 && !m.extra.empty() && m.extra[i] >= 40) continue;
            const Cell& c = m.cells[i]; float dy = p.y - c.c.y;
            if (dy < -1.0f || dy > 2.5f) continue;
            if (fabsf(dy) < bestDy && Inside(m, c, p)) { best = (int)i; bestDy = fabsf(dy); }
        }
        if (best >= 0) return best;
    }
    int best = -1;
    float bestD = 8;
    for (size_t i = 0; i < m.cells.size(); i++) {
        const Cell& c = m.cells[i]; float d = FlatDist(c.c, p) + fabsf(c.c.y - p.y) * 2;
        if (d < bestD) { bestD = d; best = (int)i; }
    }
    return best;
}
// The point of a cell nearest p (on the ground plan), at the cell's height there.
static V3 ClosestOnCell(const Mesh& m, const Cell& c, const V3& p) {
    if (Inside(m, c, p)) {
        // height from the cell's plane (its first three corners)
        const V3& a = m.verts[m.pv[c.v0]]; const V3& b = m.verts[m.pv[c.v0 + 1]]; const V3& d = m.verts[m.pv[c.v0 + 2]];
        float det = (b.x - a.x) * (d.z - a.z) - (d.x - a.x) * (b.z - a.z);
        if (fabsf(det) > 1e-6f) {
            float u = ((p.x - a.x) * (d.z - a.z) - (d.x - a.x) * (p.z - a.z)) / det, v = ((b.x - a.x) * (p.z - a.z) - (p.x - a.x) * (b.z - a.z)) / det;
            return { p.x, a.y + (b.y - a.y) * u + (d.y - a.y) * v, p.z };
        }
        return { p.x, c.c.y, p.z };
    }
    V3 best = c.c; float bd = 1e30f;
    for (int k = 0; k < c.nv; k++) {
        const V3& a = m.verts[m.pv[c.v0 + k]]; const V3& b = m.verts[m.pv[c.v0 + (k + 1) % c.nv]];
        float dx = b.x - a.x, dz = b.z - a.z, L = dx * dx + dz * dz;
        float t = L > 1e-9f ? ((p.x - a.x) * dx + (p.z - a.z) * dz) / L : 0; t = fmaxf(0, fminf(1, t));
        V3 q{ a.x + dx * t, a.y + (b.y - a.y) * t, a.z + dz * t };
        float d = FlatDist(q, p); if (d < bd) { bd = d; best = q; }
    }
    // a hair inside the cell, so the next route starts on it
    return { best.x + (c.c.x - best.x) * 0.05f, best.y + (c.c.y - best.y) * 0.05f, best.z + (c.c.z - best.z) * 0.05f };
}
static int NearCell(const Mesh& m, const V3& p, float maxFlat, float maxDy, int notCell = -1) {
    int best = -1; float bd = 1e30f;
    for (size_t i = 0; i < m.cells.size(); i++) {
        if ((int)i == notCell) continue;
        const V3& c = m.cells[i].c; float f = FlatDist(c, p), dy = fabsf(c.y - p.y);
        if (f > maxFlat || dy > maxDy) continue;
        float d = f + dy * 2; if (d < bd) { bd = d; best = (int)i; }
    }
    return best;
}
static void AddBridge(Mesh& m, const V3& pa, const V3& pb, int kind, bool twoWay) {
    int a = FindCell(m, pa), b = FindCell(m, pb);
    if (a < 0 || b < 0 || a == b) return;
    float cost = Dist3(pa, pb) + 3;
    m.bridgesFrom[a].push_back((int)m.bridges.size()); m.bridges.push_back({ a, b, pa, pb, kind, cost });
    if (twoWay) { m.bridgesFrom[b].push_back((int)m.bridges.size()); m.bridges.push_back({ b, a, pb, pa, kind, cost }); }
}
// A drop down a one-way wall, charged once as you go off the edge, in metres of walking: up to 5 m costs 10, up
// to 8 m 25, up to 15 m 40 (it hurts, but the Asylum's plunge onto its demon is 11 m), more 1,000 (it can kill:
// only when there's no other way).
static float DropCost(float span) { return span > 15 ? 1000.f : span > 8 ? 40.f : span > 5 ? 25.f : 10.f; }
// Every ladder's foot joined to its top, both ways (climbing costs its height plus 3 m).
static void LinkLadders(Mesh& m) {
    for (auto& R : ladderRuns) AddBridge(m, R.foot, R.top, 1, true);
}
// The ladder from a to b (its foot to its top, or back; each within 1.2 m), or null.
static const LadderRun* LadderBetween(const V3& a, const V3& b) {
    for (auto& R : ladderRuns)
        if ((Dist3(R.foot, a) < 1.2f && Dist3(R.top, b) < 1.2f) || (Dist3(R.foot, b) < 1.2f && Dist3(R.top, a) < 1.2f)) return &R;
    return nullptr;
}
// A* over cells. When the goal's cell can't be reached, the path goes to the reached cell nearest the goal
// and *partial is set.
static std::vector<int> AStar(const Mesh& m, int from, int to, bool* partial = nullptr) {
    std::vector<float> g(m.cells.size(), 1e30f); std::vector<int> prev(m.cells.size(), -1);
    typedef std::pair<float, int> Q; std::priority_queue<Q, std::vector<Q>, std::greater<Q>> open;
    g[from] = 0; open.push({ 0.f, from });
    const V3& goal = m.cells[to].c;
    int nearest = from; float nearestD = Dist3(m.cells[from].c, goal);
    if (partial) *partial = false;
    while (!open.empty()) {
        Q q = open.top(); open.pop(); int c = q.second;
        if (c == to) break;
        if (q.first > g[c] + Dist3(m.cells[c].c, goal) + 0.01f) continue;
        float d = Dist3(m.cells[c].c, goal);
        if (d < nearestD) { nearestD = d; nearest = c; }
        const Cell& cell = m.cells[c];
        for (int k = 0; k < cell.nl; k++) {
            const NLink& l = m.links[cell.l0 + k]; if (l.to < 0) continue;
            if (m.blocked[l.to] && l.to != to) continue;
            // up onto or off a one-way wall: closed (inside the wall, between its cells, is free)
            if (!m.oneWay.empty() && m.oneWay[l.to] != m.oneWay[c] && m.cells[l.to].c.y > cell.c.y + 0.3f) continue;
            float ng = g[c] + Dist3(cell.c, m.cells[l.to].c) + (l.to != to ? m.extra[l.to] : 0.f);
            if (!m.oneWay.empty() && m.oneWay[l.to] && !m.oneWay[c]) ng += DropCost(m.wallSpan[l.to]);
            if (ng < g[l.to]) { g[l.to] = ng; prev[l.to] = c; open.push({ ng + Dist3(m.cells[l.to].c, goal), l.to }); }
        }
        for (int bi : m.bridgesFrom[c]) {
            const Bridge& br = m.bridges[bi]; int t = br.to;
            if (m.blocked[t] && t != to) continue;
            float ng = g[c] + br.cost;
            if (ng < g[t]) { g[t] = ng; prev[t] = c; open.push({ ng + Dist3(m.cells[t].c, goal), t }); }
        }
    }
    std::vector<int> path;
    int end = to;
    if (g[to] >= 1e29f) { if (!partial || nearest == from) return path; *partial = true; end = nearest; }
    for (int c = end; c >= 0; c = prev[c]) path.push_back(c);
    std::reverse(path.begin(), path.end());
    return path;
}
// String pulling ("simple stupid funnel") through the shared edges, with corners pulled 0.4 m off walls.
static std::vector<V3> Funnel(const Mesh& m, const std::vector<int>& cells, const V3& start, const V3& end) {
    struct Portal { V3 l, r; };
    std::vector<Portal> portals; portals.push_back({ start, start });
    for (size_t i = 0; i + 1 < cells.size(); i++) {
        const Cell& c = m.cells[cells[i]]; int e = -1;
        for (int k = 0; k < c.nl; k++) if (m.links[c.l0 + k].to == cells[i + 1]) { e = m.links[c.l0 + k].edge; break; }
        if (e < 0) {
            for (int bi : m.bridgesFrom[cells[i]]) if (m.bridges[bi].to == cells[i + 1]) {
                portals.push_back({ m.bridges[bi].a, m.bridges[bi].a }); portals.push_back({ m.bridges[bi].b, m.bridges[bi].b }); break;
            }
            continue;
        }
        if (e >= c.nv) continue;
        V3 a = m.verts[m.pv[c.v0 + e]], b = m.verts[m.pv[c.v0 + (e + 1) % c.nv]];
        float len = FlatDist(a, b), pull = len > 0.8f ? 0.4f / len : 0.5f;
        V3 a2{ a.x + (b.x - a.x) * pull, a.y + (b.y - a.y) * pull, a.z + (b.z - a.z) * pull };
        V3 b2{ b.x + (a.x - b.x) * pull, b.y + (a.y - b.y) * pull, b.z + (a.z - b.z) * pull };
        V3 mid{ (a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2 };
        if (Cross(c.c, mid, a2) < 0) portals.push_back({ b2, a2 }); else portals.push_back({ a2, b2 });
    }
    portals.push_back({ end, end });
    std::vector<V3> pts; pts.push_back(start);
    V3 apex = start, left = portals[0].l, right = portals[0].r; size_t ai = 0, li = 0, ri = 0;
    for (size_t i = 1; i < portals.size() && pts.size() < 1024; i++) {
        const V3& l = portals[i].l; const V3& r = portals[i].r;
        if (Cross(apex, right, r) >= 0) {
            if ((apex.x == right.x && apex.z == right.z) || Cross(apex, left, r) < 0) { right = r; ri = i; }
            else { pts.push_back(left); apex = left; ai = li; left = right = apex; li = ri = ai; i = ai; continue; }
        }
        if (Cross(apex, left, l) <= 0) {
            if ((apex.x == left.x && apex.z == left.z) || Cross(apex, right, l) > 0) { left = l; li = i; }
            else { pts.push_back(right); apex = right; ai = ri; left = right = apex; li = ri = ai; i = ai; continue; }
        }
    }
    if (pts.empty() || Dist3(pts.back(), end) > 0.05f) pts.push_back(end);
    return pts;
}
// A route from pos to T. It ends exactly at T when T stands on the last cell; otherwise at the nearest point of
// that cell, then on to T itself if it's within 2.5 m (a lever, a door). partial: T can't be reached, the route
// goes as near as it can.
static std::vector<V3> PlanRoute(const Mesh& m, const V3& pos, const V3& T, bool& partial, std::vector<int>* cellsOut = nullptr) {
    partial = false;
    int from = FindCell(m, pos), to = FindCell(m, T);
    std::vector<int> cells;
    if (from >= 0 && to >= 0) cells = AStar(m, from, to, &partial);
    if (cellsOut) *cellsOut = cells;
    if (cells.empty()) { partial = true; return { pos, T }; }
    const Cell& last = m.cells[cells.back()];
    V3 end = ClosestOnCell(m, last, T);
    std::vector<V3> r = Funnel(m, cells, pos, end);
    if (!partial && Dist3(end, T) > 0.3f && FlatDist(end, T) < 2.5f && fabsf(end.y - T.y) < 2.5f) r.push_back(T);
    return r;
}
static float RouteLength(const std::vector<V3>& r) { float L = 0; for (size_t i = 1; i < r.size(); i++) L += Dist3(r[i - 1], r[i]); return L; }
// Of some starting points (bonfires to warp to), the one with the shortest route on foot to T, trying the
// tries nearest T; -1 if none reaches it. len: that route's length.
static int BestStart(const Mesh& m, const std::vector<V3>& starts, const V3& T, float& len, int tries = 6) {
    std::vector<int> order; for (size_t i = 0; i < starts.size(); i++) order.push_back((int)i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return Dist3(starts[a], T) < Dist3(starts[b], T); });
    int best = -1; len = 1e30f;
    for (int k = 0; k < tries && k < (int)order.size(); k++) {
        bool p = false; std::vector<V3> r = PlanRoute(m, starts[order[k]], T, p);
        if (p) continue;
        float L = RouteLength(r); if (L < len) { len = L; best = order[k]; }
    }
    return best;
}
// Height of the ground at p on a cell (its plane), for p inside it on the ground plan.
static float CellY(const Mesh& m, const Cell& c, const V3& p) { return ClosestOnCell(m, c, p).y; }
// The route cell under p: inside it on the ground plan, nearest in height (within 2.5 m), else -1.
static int RouteCellAt(const Mesh& m, const std::vector<int>& cells, const V3& p, float maxDy = 2.5f) {
    int best = -1; float bd = maxDy;
    for (int c : cells) {
        const Cell& C = m.cells[c];
        if (fabsf(C.c.y - p.y) > maxDy + 6 || !Inside(m, C, p)) continue;
        float d = fabsf(CellY(m, C, p) - p.y); if (d < bd) { bd = d; best = c; }
    }
    return best;
}
static void Beacons(const std::vector<V3>& line, std::vector<V3>& out) {
    out.clear();
    for (size_t i = 1; i < line.size(); i++) {
        const V3& a = line[i - 1]; const V3& b = line[i];
        float d = Dist3(a, b); int n = (int)ceilf(d / 3.5f);   // a beacon every 3.5 m at most, and at every corner
        for (int k = 1; k <= n; k++) { float t = (float)k / n; out.push_back({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }); }
    }
}
// Distance from p to the segment a-b on the ground plan.
static float SegDist(const V3& p, const V3& a, const V3& b) {
    float dx = b.x - a.x, dz = b.z - a.z, L = dx * dx + dz * dz;
    float t = L > 1e-6f ? ((p.x - a.x) * dx + (p.z - a.z) * dz) / L : 0; t = fmaxf(0, fminf(1, t));
    V3 q{ a.x + dx * t, 0, a.z + dz * t }; float x = p.x - q.x, z = p.z - q.z; return sqrtf(x * x + z * z);
}
// What a stretch of route between two corners is: walked, a ladder climbed, an elevator ridden, or a drop off
// a ledge (more than 2 m down, steeply).
enum { BK_WALK = 0, BK_LADDER = 1, BK_ELEVATOR = 2, BK_DROP = 3 };
static int SegmentKind(const Mesh& m, const std::vector<int>& cells, const V3& a, const V3& b) {
    float dy = b.y - a.y, fd = FlatDist(a, b);
    if (fabsf(dy) < 1.5f) return BK_WALK;
    // a ladder's foot to its top, or back (the bridge between them)
    if (LadderBetween(a, b)) return BK_LADDER;
    bool steep = fabsf(dy) > fd * 1.2f;
    float lo = fminf(a.y, b.y) - 1, hi = fmaxf(a.y, b.y) + 1; int lad = 0, ele = 0;
    for (int c : cells) {
        const Cell& C = m.cells[c];
        if (C.c.y < lo || C.c.y > hi || SegDist(C.c, a, b) > 2.0f) continue;
        if (C.flags & NAV_ELEVATOR) ele++; else if ((C.flags & 0x20) && Upright(m, C)) lad++;
    }
    if (ele && fabsf(dy) > 4) return BK_ELEVATOR;
    if (lad && steep) return BK_LADDER;
    if (dy < -2.5f && fabsf(dy) > fd * 0.5f) return BK_DROP;
    return BK_WALK;
}
// Beacons on the ground: one between two corners is put at the height of the floor under it (a straight line
// between corners floats over a floor that's flat then climbs a stair, by up to 6 m, and a beacon 2 m off the
// floor is never counted reached). A ladder keeps its beacons up the rungs; an elevator's shaft and a drop have
// none between their ends. kinds (if given): each beacon's BK_ kind; the corner where a ladder, elevator or drop
// begins has its kind too, so its label is said before you get there.
static void Beacons(const Mesh& m, const std::vector<int>& cells, const std::vector<V3>& line, std::vector<V3>& out, std::vector<char>* kinds = nullptr) {
    out.clear(); if (kinds) kinds->clear();
    for (size_t i = 1; i < line.size(); i++) {
        const V3& a = line[i - 1]; const V3& b = line[i];
        int kind = cells.empty() ? BK_WALK : SegmentKind(m, cells, a, b);
        float d = Dist3(a, b); int n = (kind == BK_ELEVATOR || kind == BK_DROP) ? 1 : (int)ceilf(d / 3.5f);
        if (kinds && kind != BK_WALK && !kinds->empty() && kinds->back() == BK_WALK) kinds->back() = (char)kind;
        bool steep = fabsf(b.y - a.y) > FlatDist(a, b) * 1.2f;
        for (int k = 1; k <= n; k++) {
            float t = (float)k / n; V3 p{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
            if (k < n && !steep && !cells.empty()) { int c = RouteCellAt(m, cells, p, 6.f); if (c >= 0) p.y = CellY(m, m.cells[c], p); }
            // a fall inside a walked stretch: the floor 2.5 m lower from one beacon to the next (a ledge)
            if (kinds && kind == BK_WALK && !out.empty() && kinds->back() == BK_WALK && out.back().y - p.y > 2.5f) kinds->back() = BK_DROP;
            out.push_back(p); if (kinds) kinds->push_back((char)kind);
        }
    }
}
// Can you walk straight from a to b on the mesh? Steps of 0.25 m, each onto the cell you're on or one joined to
// it (two joins), no more than 0.7 m up a step unless on a ladder cell. start: a's cell.
static bool MeshClear(const Mesh& m, int start, const V3& a, const V3& b) {
    if (start < 0) return false;
    float L = FlatDist(a, b); if (L < 0.05f) return true;
    int cur = start; float y = CellY(m, m.cells[start], a); int n = (int)ceilf(L / 0.25f);
    for (int s = 1; s <= n; s++) {
        float t = (float)s / n; V3 p{ a.x + (b.x - a.x) * t, y, a.z + (b.z - a.z) * t };
        int found = -1; float fy = 0, bd = 1e9f;
        int q[64]; int qn = 0, depth[64]; q[qn] = cur; depth[qn++] = 0;
        for (int i = 0; i < qn; i++) {
            const Cell& C = m.cells[q[i]];
            if (Inside(m, C, p)) {
                float cy = CellY(m, C, p), d = fabsf(cy - y);
                bool lad = (C.flags & 0x20) || (m.cells[cur].flags & 0x20);
                if ((cy - y < 0.7f || lad) && d < bd) { bd = d; found = q[i]; fy = cy; }
            }
            if (depth[i] >= 2) continue;
            for (int k = 0; k < C.nl && qn < 64; k++) {
                int to = m.links[C.l0 + k].to; if (to < 0) continue;
                bool dup = false; for (int j = 0; j < qn; j++) if (q[j] == to) { dup = true; break; }
                if (!dup) { q[qn] = to; depth[qn++] = depth[i] + 1; }
            }
        }
        if (found < 0) return false;
        cur = found; y = fy;
    }
    return true;
}
// Which beacon to head for. A beacon counts as reached within 1.4 m across and 2 m in height, and the guide moves
// on to the one after; but not while the straight line from where you stand to that one would leave the mesh
// (you'd cut the corner into a wall or a door frame): then it waits until you're within 0.5 m. cells: the
// route's cells.
// kinds (if given): a ladder, elevator or drop can't be skipped: nothing past the beacon where it starts counts
// until you've reached that one, within 1 m (at a ladder you must stand at its foot or top to get on).
static int AdvanceBeacon(const Mesh& m, const std::vector<int>& cells, const std::vector<V3>& beacons, int next, const V3& pos, const std::vector<char>* kinds = nullptr) {
    int last = (int)beacons.size() - 1;
    if (kinds && kinds->size() == beacons.size())
        for (int k = next; k <= last; k++) if ((*kinds)[k] != BK_WALK) { last = k; break; }
    for (int k = last; k >= next; k--) {
        const V3& b = beacons[k];
        float fd = FlatDist(pos, b);
        bool start = kinds && kinds->size() == beacons.size() && (*kinds)[k] != BK_WALK && (k == 0 || (*kinds)[k - 1] == BK_WALK);
        if (fd >= (start ? 1.0f : 1.4f) || fabsf(pos.y - b.y) >= 2.0f) continue;
        if (k + 1 >= (int)beacons.size() || fd < 0.5f || cells.empty()) return k + 1;
        const V3& nb = beacons[k + 1];
        if (fabsf(nb.y - b.y) > FlatDist(nb, b) * 1.2f) return k + 1;   // a ladder: climbing, not walking
        if (MeshClear(m, RouteCellAt(m, cells, pos), pos, nb)) return k + 1;
        return k;   // reached, but keep heading for it until the way on is clear
    }
    return next;
}
