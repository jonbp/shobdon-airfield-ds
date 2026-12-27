// Headless melonDS frontend used for automated testing.
//
//   dsrun game.nds script.txt outdir [--elf game.elf] [--jit] [--fast] [--sd card.img] [--link script2.txt]...
//
// --sd puts a memory card in the console, kept in that file from one run to the next (1 GB, but only what is written takes up room).  The
// ROM is copied to it and runs from there, as on a flashcart.  Without it there is no card, and nothing can be saved.
//
// Every --link adds another console within wireless range, with its own script (at most four in all).  Each runs in its own thread;
// their output lines start with the console's letter, and their pictures and recordings get it as a suffix (NAME-b.ppm).
//
// Script commands (one per line, '#' comments):
//   wait N              run N frames
//   hold KEYS / rel     set / clear held keys (e.g. hold UP+A)
//   press KEYS [N]      hold for N frames (default 4) then release for 4
//   touch X Y [N]       touch for N frames (default 4) then release
//   shot NAME           save both screens to outdir/NAME.ppm
//   poke SYM[+off] SIZE VALUE     write main RAM (SIZE 1/2/4, f float, d double)
//   peek SYM[+off] SIZE [LABEL]   print value
//   until SYM[+off] SIZE OP VALUE MAXFRAMES   run until condition (OP: == != < >)
//   wav NAME / endwav   record audio
//   prof N               run N frames, print mean / worst of each dbgT section and dropped frames
//   audit on LABEL / audit off   check every frame in between: is each runway, building and tree standing on the
//                        ground that is actually drawn?  Works on the polygons sent to the GPU, not on game variables.
//   monkey SEED FRAMES   press random buttons and touch random places like an impatient player; fails if the game stops
//   clock Y M D H MIN    set the console's clock; on the first line, it is right before the game starts
//   echo TEXT
//   sync NAME            run on until every linked console has reached the sync of the same name (or its script has ended)
//   where                print where each of the two processors is in its program
//   off                  switch this console off for good: its players see it vanish from the air
// Autopilot (presses real buttons; reads the game's Flight structure; expects Easy handling):
//   takeoff VR HDG MAXFRAMES            VR in m/s, HDG in degrees
//   goto X Z ALT RADIUS SPEED MAXFRAMES metres and m/s
//   race FRAMES [BANK] [LAST]            flies the King's Cup from the air to the finish, or to turning point LAST (see racePilot)
//   fight MAXFRAMES [LAG]               flies the Dogfight mission until it is over; LAG = frames between decisions (default 7)
//   land AX AZ BX BZ ELEV VAPP MAXFRAMES  land on the runway starting at A, ending at B
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#define private public                  // the audit reads the renderer's per-pixel polygon ids
#include "Args.h"
#include "GPU.h"
#include "GPU3D_Soft.h"
#include "NDS.h"
#include "NDSCart.h"
#include "SPU.h"
#undef private

using namespace melonDS;

// every console has its own thread, and so its own copy of all this
static thread_local std::map<std::string, u32> syms;
static thread_local std::unique_ptr<NDS> nds;
static thread_local std::vector<s16> wav;
static thread_local bool recording = false;
static thread_local std::string wavName = "audio";
static thread_local long frames = 0;
static thread_local int me = 0;
static std::string outdir, sdcard;
void linkSetup(int consoles);                               // in platform.cpp
void linkLeave(int inst);
bool linkHeard(int inst);                                    // has it listened for a host since the last call?

// ---------------------------------------------------------------- several consoles at once
static int consoles = 1;
static std::mutex paceLock;
static std::condition_variable paceMove;
static long paceAt[4];
static bool paceDone[4], paceFree[4];
static std::map<std::string, u32> syncAt;                   // who has reached which rendezvous
static std::string suffix() { return consoles > 1 ? std::string("-") + (char)('a' + me) : ""; }
static void say(const char* fmt, ...)                       // whole lines, so that the consoles do not talk through each other
{
    char b[1024];
    int n = consoles > 1 ? snprintf(b, sizeof b, "%c ", 'a' + me) : 0;
    va_list a; va_start(a, fmt); vsnprintf(b + n, sizeof b - n, fmt, a); va_end(a);
    fputs(b, stdout);
    fflush(stdout);
}
// Nobody runs far ahead of the slowest.  A console that has joined another is left out: melonDS holds it to the clock of its host.
static void pace()
{
    if (consoles == 1) return;
    static thread_local int joined = 0;
    static thread_local long shift = 0;
    std::unique_lock l(paceLock);
    if (linkHeard(me)) joined = 60;
    else if (joined && !--joined) {                         // on its own again: carry on level with the others
        long top = 0;
        for (int i = 0; i < consoles; i++) if (i != me && !paceDone[i]) top = std::max(top, paceAt[i]);
        shift = top - frames;
    }
    paceFree[me] = joined;
    paceAt[me] = frames + shift;
    paceMove.notify_all();
    if (joined) return;
    paceMove.wait_for(l, std::chrono::milliseconds(500), [&] {
        for (int i = 0; i < consoles; i++) if (!paceDone[i] && !paceFree[i] && paceAt[me] > paceAt[i] + 6) return false;
        return true;
    });
}

static void loadSyms(const char* path)
{
    // Minimal ELF32 little-endian symbol table reader.
    std::ifstream f(path, std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    if (d.size() < 52) { fprintf(stderr, "bad elf\n"); exit(2); }
    auto r32 = [&](size_t o) { u32 v; memcpy(&v, &d[o], 4); return v; };
    auto r16 = [&](size_t o) { u16 v; memcpy(&v, &d[o], 2); return v; };
    u32 sh = r32(32); u16 es = r16(46), n = r16(48);
    for (int i = 0; i < n; i++) {
        size_t s = sh + i * es;
        if (r32(s + 4) != 2) continue;
        u32 off = r32(s + 16), size = r32(s + 20), link = r32(s + 24);
        u32 str = r32(sh + link * es + 16);
        for (u32 o = off; o < off + size; o += 16)
            syms[std::string(&d[str + r32(o)])] = r32(o + 4);
    }
}

static u32 addrOf(std::string s)
{
    u32 off = 0;
    auto p = s.find('+');
    if (p != std::string::npos) { off = strtoul(s.c_str() + p + 1, nullptr, 0); s = s.substr(0, p); }
    if (s.rfind("0x", 0) == 0) return strtoul(s.c_str(), nullptr, 16) + off;
    auto it = syms.find(s);
    if (it == syms.end()) { fprintf(stderr, "unknown symbol %s\n", s.c_str()); exit(2); }
    return it->second + off;
}

static double readMem(u32 a, const std::string& t)
{
    if ((a >> 24) != 2) { // DTCM/ITCM etc.
        u32 v = nds->ARM9Read32(a & ~3u) >> ((a & 3) * 8);
        if (t == "f") { float f; memcpy(&f, &v, 4); return f; }
        return t == "1" ? (u8)v : t == "2" ? (s16)v : (s32)v;
    }
    u8* p = nds->MainRAM + (a & nds->MainRAMMask);
    if (t == "1") return *p;
    if (t == "2") { s16 v; memcpy(&v, p, 2); return v; }
    if (t == "f") { float v; memcpy(&v, p, 4); return v; }
    s32 v; memcpy(&v, p, 4); return v;
}

static bool holds(u32 a, const std::string& t, const std::string& op, const std::string& val)
{
    double x = readMem(a, t), v = atof(val.c_str());
    if (op == "==") return x == v;
    if (op == "!=") return x != v;
    if (op == "<") return x < v;
    if (op == ">") return x > v;
    if (op == "&") return ((long)x & (long)v) != 0;         // any of these bits
    if (op == "!&") return ((long)x & (long)v) == 0;        // none of them
    fprintf(stderr, "unknown comparison %s\n", op.c_str()); exit(2);
}

static void writeMem(u32 a, const std::string& t, const char* val)
{
    u8* p = nds->MainRAM + (a & nds->MainRAMMask);
    if (t == "f") { float v = atof(val); memcpy(p, &v, 4); return; }
    if (t == "d") { double v = atof(val); memcpy(p, &v, 8); return; }
    s32 v = strtol(val, nullptr, 0);
    memcpy(p, &v, t == "1" ? 1 : t == "2" ? 2 : 4);
}

// ---------------------------------------------------------------- drawn-geometry audit
struct Audit {
    struct Kind { const char* name; long pts = 0, bad = 0, noGround = 0; double hi = 0, lo = 0; long hiF = 0, loF = 0, ngF = 0; double hiD = 0, loD = 0; };
    std::map<int, Kind> k;
    long skyF = 0, skyN = 0, skyMax = 0, skyAt = 0;
    long tornF = 0, tornMax = 0, tornAt = 0, holesFar = 0; double holeD = 1e9;
    long n = 0, hidden = 0, holes = 0, holeF = 0, maxPoly = 0, maxVtx = 0, full = 0;
    std::string label;
    bool on = false;
};
static thread_local Audit audit;

static thread_local SoftRenderer* soft;
static thread_local std::set<long> shotAt;                               // SHOTS=frame,frame,... photographs those frames as well
static thread_local bool drawing = true;
static bool fast = false;
static void auditFrame()
{
    auto& g = nds->GPU.GPU3D;
    auto& d2 = nds->GPU.GPU2D_A;
    if (!(d2.DispCnt & (1 << 8)) || ((d2.MasterBrightness >> 14) == 2 && (d2.MasterBrightness & 31) >= 16)) { audit.hidden++; return; }   // 3D layer off or faded to black
    static thread_local u32 camA = addrOf("cam"), noTex = addrOf("statNoTex"), noTexD = addrOf("statNoTexNear");
    double R[3], U[3], B[3];
    for (int i = 0; i < 3; i++) { R[i] = readMem(camA + 12 + i * 4, "4") / 4096; U[i] = readMem(camA + 24 + i * 4, "4") / 4096; B[i] = readMem(camA + 36 + i * 4, "4") / 4096; }
    double fov = readMem(camA + 60, "4") / 4096, kx = floor((floor(5851 * fov) + 32) / 64) / 64, ky = floor((floor(7802 * fov) + 32) / 64) / 64;
    struct P3 { double x, y, z; };
    auto world = [&](const Vertex* v) {                     // clip space -> metres relative to the camera
        // runways are drawn with the whole projection scaled by k (see projection() in scene.c); w - z = 4 k gives it back
        double k = std::clamp((v->Position[3] - v->Position[2]) / 256.0, 0.2, 1.0);
        double w = v->Position[3] / 4096.0 / k, x = v->Position[0] / 4096.0 / kx / k, y = v->Position[1] / 4096.0 / ky / k;
        return P3{(R[0] * x + U[0] * y - B[0] * w) * 16, (R[1] * x + U[1] * y - B[1] * w) * 16, (R[2] * x + U[2] * y - B[2] * w) * 16};
    };
    struct Tri { P3 p[10]; int n; double x0, x1, z0, z1, a, b, c; };
    static thread_local std::vector<Tri> ground;
    ground.clear();
    audit.n++;
    u32 np = g.RenderNumPolygons;
    if ((long)np > audit.maxPoly) audit.maxPoly = np;
    if (np >= 2040) audit.full++;
    if (readMem(noTex, "4") > 0) {                          // shown in plain overview colours; only worth a complaint when close
        double d = readMem(noTexD, "4");
        audit.holesFar++;
        if (d < audit.holeD) audit.holeD = d, audit.holeF = frames;
        if (d < 9000) audit.holes++;
    }
    for (u32 i = 0; i < np; i++) {
        Polygon* q = g.RenderPolygonRAM[i];
        if ((q->Attr >> 24 & 63) != 1) continue;
        Tri t; t.n = q->NumVertices; t.x0 = t.z0 = 1e9; t.x1 = t.z1 = -1e9;
        for (int k = 0; k < t.n; k++) { t.p[k] = world(q->Vertices[k]); t.x0 = std::min(t.x0, t.p[k].x); t.x1 = std::max(t.x1, t.p[k].x); t.z0 = std::min(t.z0, t.p[k].z); t.z1 = std::max(t.z1, t.p[k].z); }
        double nx = 0, ny = 0, nz = 0;                      // Newell normal
        for (int k = 0; k < t.n; k++) { P3 &a = t.p[k], &b = t.p[(k + 1) % t.n]; nx += (a.y - b.y) * (a.z + b.z); ny += (a.z - b.z) * (a.x + b.x); nz += (a.x - b.x) * (a.y + b.y); }
        double l = sqrt(nx * nx + ny * ny + nz * nz);
        if (l < 1 || fabs(ny) < 0.25 * l) continue;         // skirts and slivers
        t.a = -nx / ny; t.b = -nz / ny; t.c = t.p[0].y - t.a * t.p[0].x - t.b * t.p[0].z;
        ground.push_back(t);
    }
    auto under = [&](const P3& p, double& h) {              // nearest ground surface above or below p
        bool ok = false; double best = 1e9;
        for (auto& t : ground) {
            if (p.x < t.x0 - .5 || p.x > t.x1 + .5 || p.z < t.z0 - .5 || p.z > t.z1 + .5) continue;
            int pos = 0, neg = 0;
            for (int k = 0; k < t.n; k++) {
                const P3 &a = t.p[k], &b = t.p[(k + 1) % t.n];
                double e = (b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x), len = hypot(b.x - a.x, b.z - a.z);
                if (e > .5 * len) pos++; else if (e < -.5 * len) neg++;
            }
            if (pos && neg) continue;
            double y = t.a * p.x + t.b * p.z + t.c;
            if (fabs(p.y - y) < best) best = fabs(p.y - y), h = y, ok = true;
        }
        return ok;
    };
    // sky seen where there must be ground: cracks between chunks, missing chunks, or a camera under the surface
    if (soft && drawing) {                                   // (a frame named in SHOTS also gets a map of what covers each pixel)
        // the game may already have set up its next camera, so a pixel only counts if this one and the last two all say "ground"
        static thread_local double cams[3][12];
        memmove(cams[1], cams[0], 2 * sizeof cams[0]);
        double cur[12] = {R[1], U[1], B[1], kx, ky, -(atan(std::max(0.0, readMem(camA + 4, "4") / 4096) / 15000) + 0.02)};
        memcpy(cams[0], cur, sizeof cur);
        auto down = [&](const double* c, int x, int y) {
            double dx = (x - 127.5) / 128 / c[3], dy = (95.5 - y) / 96 / c[4];
            return c[3] > 0 && asin((c[0] * dx + c[1] * dy - c[2]) / sqrt(dx * dx + dy * dy + 1)) < c[5];
        };
        long n = 0;
        std::vector<char> img;
        bool dump = shotAt.count(frames);
        for (int y = 0; y < 192; y++)
            for (int x = 0; x < 256; x++) {
                int id = soft->AttrBuffer[SoftRenderer::FirstPixelOffset + y * SoftRenderer::ScanlineWidth + x] >> 24 & 63;
                if (dump) { char c = (char)(id == 1 ? 60 + (soft->DepthBuffer[SoftRenderer::FirstPixelOffset + y * SoftRenderer::ScanlineWidth + x] >> 7) % 120 : id == 0 || id == 63 ? 0 : 230); img.insert(img.end(), {c, c, c}); }
                if (id != 0 && id != 63) continue;
                if (down(cams[0], x, y) && down(cams[1], x, y) && down(cams[2], x, y)) { n++; if (dump) { img[img.size() - 3] = (char)255; img[img.size() - 2] = 0; img[img.size() - 1] = (char)255; } }
            }
        // ground showing through a runway: pixels of terrain with runway a pixel or two away on both sides
        auto at = [&](int x, int y) { return SoftRenderer::FirstPixelOffset + y * SoftRenderer::ScanlineWidth + x; };
        auto rw = [&](int x, int y) { return (soft->AttrBuffer[at(x, y)] >> 24 & 63) == 3; };
        long torn = 0;
        for (int y = 2; y < 190; y++)
            for (int x = 2; x < 254; x++)
                if ((soft->AttrBuffer[at(x, y)] >> 24 & 63) == 1 && soft->DepthBuffer[at(x, y)] < 90 * 256 &&
                    (((rw(x, y - 1) || rw(x, y - 2)) && (rw(x, y + 1) || rw(x, y + 2))) || ((rw(x - 1, y) || rw(x - 2, y)) && (rw(x + 1, y) || rw(x + 2, y))))) { torn++; if (dump) { img[(y * 256 + x) * 3] = (char)255; img[(y * 256 + x) * 3 + 1] = img[(y * 256 + x) * 3 + 2] = 0; } }
        if (dump) { std::ofstream o(outdir + "/holes" + std::to_string(frames) + ".ppm", std::ios::binary); o << "P6 256 192 255\n"; o.write(img.data(), img.size()); }
        if (torn > 140) { audit.tornF++; if (torn > audit.tornMax) audit.tornMax = torn, audit.tornAt = frames; }
        if (n > 4) { audit.skyF++; audit.skyN += n; if (n > audit.skyMax) audit.skyMax = n, audit.skyAt = frames; }
    }
    std::vector<std::pair<P3, int>> solid;                                  // every corner of buildings and trees, to find the foot of each
    for (u32 i = 0; i < np; i++) {
        Polygon* q = g.RenderPolygonRAM[i];
        int id = q->Attr >> 24 & 63;
        if (id == 6 || id == 2) for (u32 v = 0; v < q->NumVertices; v++) solid.push_back({world(q->Vertices[v]), id});
    }
    static const std::map<int, const char*> kinds = {{3, "runway"}, {35, "paint"}, {6, "building"}, {2, "tree/house"}};
    for (u32 i = 0; i < np; i++) {
        Polygon* q = g.RenderPolygonRAM[i];
        int id = q->Attr >> 24 & 63;
        auto it = kinds.find(id);
        if (it == kinds.end()) continue;
        auto& K = audit.k[id]; K.name = it->second;
        P3 low{0, 1e9, 0};
        bool flat = id == 3 || id == 35;
        for (u32 v = 0; v < q->NumVertices; v++) {
            P3 p = world(q->Vertices[v]);
            if (!flat) { if (p.y < low.y) low = p; if (v + 1 < q->NumVertices) continue; p = low; }
            double w = q->Vertices[v]->Position[3] / 256.0;
            if (q->Vertices[v]->Clipped || w < 2) continue;
            double h;
            K.pts++;
            double d = sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            if (!under(p, h)) { if (d < 5000) K.noGround++, K.ngF = frames; continue; }     // far off, the ground may lie behind a crest
            double e = p.y - h, tol = 1.5 + d * 0.003;
            if (!flat) {                                    // roofs and windsocks are held up by what is under them (not by the house next door)
                for (auto& [o, oid] : solid) if ((id != 6 || oid == 6) && hypot(o.x - p.x, o.z - p.z) < 5 && o.y - h < e) e = o.y - h;
                if (e < 0 && e > -4) continue;              // foundations are sunk into slopes on purpose
            }
            if (fabs(e) > tol) K.bad++;
            if (getenv("WHY") && id == atoi(getenv("WHY")) && fabs(e) > tol && shotAt.count(frames))
                say("  why: foot %.1f %.1f %.1f, ground %.1f, w %.0f, attr %08x, verts %d\n", p.x, p.y, p.z, h, w, q->Attr, q->NumVertices);
            if (e > K.hi) K.hi = e, K.hiF = frames, K.hiD = d;
            if (e < K.lo) K.lo = e, K.loF = frames, K.loD = d;
        }
    }
}

static void auditReport()
{
    say("[%ld] audit %s: %ld frames, most polygons %ld, frames with missing ground %ld", frames, audit.label.c_str(), audit.n, audit.maxPoly, audit.holes);
    if (audit.holesFar) say(" (%ld at any distance, nearest %.0f m at %ld)", audit.holesFar, audit.holeD, audit.holeF);
    if (audit.hidden) say(", picture hidden in %ld", audit.hidden);
    if (audit.full) say(", OVER POLYGON LIMIT in %ld", audit.full);
    if (audit.skyF) say(", SKY THROUGH GROUND in %ld (worst %ld pixels at %ld)", audit.skyF, audit.skyMax, audit.skyAt);
    if (audit.tornF) say(", TORN RUNWAY in %ld (worst %ld pixels at %ld)", audit.tornF, audit.tornMax, audit.tornAt);
    say("\n");
    for (auto& [id, K] : audit.k)
        say("[%ld]   %-10s highest above ground %6.1f m (frame %ld, %.0f m away), deepest below %6.1f m (frame %ld, %.0f m away), off by too much %.1f%%, nothing beneath %.1f%% (last %ld)\n", frames,
               K.name, K.hi, K.hiF, K.hiD, K.lo, K.loF, K.loD, 100.0 * K.bad / std::max(1L, K.pts), 100.0 * K.noGround / std::max(1L, K.pts), K.ngF);
    audit = Audit();
}

static void shot(const std::string& name);

static void frame()
{
    if (audit.on) drawing = true;
    else if (fast && !shotAt.empty()) drawing = shotAt.count(frames + 1) || shotAt.count(frames + 2) || shotAt.count(frames + 3);
    nds->RunFrame();
    frames++;
    pace();
    if (shotAt.count(frames)) shot("frame" + std::to_string(frames));
    if (audit.on) auditFrame();
    s16 buf[4096];
    int n = nds->SPU.ReadOutput(buf, 2048);
    if (recording) wav.insert(wav.end(), buf, buf + n * 2);
}

// --fast: skip 3D rasterisation except around screenshots.  Emulated timing is unaffected: melonDS
// charges geometry time when commands execute, and the rasteriser runs outside emulated time.
class LazyRenderer : public SoftRenderer
{
public:
    void RenderFrame(GPU& gpu) override { if (drawing) SoftRenderer::RenderFrame(gpu); }
};

static u32 keymask(const std::string& s)
{
    static const std::map<std::string, int> k = {{"A",0},{"B",1},{"SELECT",2},{"START",3},{"RIGHT",4},
        {"LEFT",5},{"UP",6},{"DOWN",7},{"R",8},{"L",9},{"X",10},{"Y",11}};
    u32 m = 0xFFF;
    std::stringstream ss(s);
    std::string t;
    while (std::getline(ss, t, '+')) {
        auto it = k.find(t);
        if (it == k.end()) { fprintf(stderr, "bad key %s\n", t.c_str()); exit(2); }
        m &= ~(1u << it->second);
    }
    return m;
}

static void shot(const std::string& name)
{
    std::ofstream f(outdir + "/" + name + suffix() + ".ppm", std::ios::binary);
    f << "P6 256 384 255\n";
    int fb = nds->GPU.FrontBuffer;
    for (int s = 0; s < 2; s++) {
        const u32* p = nds->GPU.Framebuffer[fb][s].get();
        for (int i = 0; i < 256 * 192; i++) {
            char c[3] = {(char)(p[i] >> 16), (char)(p[i] >> 8), (char)p[i]};
            f.write(c, 3);
        }
    }
}

static void saveWav(const std::string& name)
{
    std::ofstream f(outdir + "/" + name + suffix() + ".wav", std::ios::binary);
    u32 rate = 48000, n = wav.size() * 2;
    auto w32 = [&](u32 v) { f.write((char*)&v, 4); };
    auto w16 = [&](u16 v) { f.write((char*)&v, 2); };
    f << "RIFF"; w32(36 + n); f << "WAVEfmt "; w32(16); w16(1); w16(2); w32(rate); w32(rate * 4); w16(4); w16(16);
    f << "data"; w32(n); f.write((char*)wav.data(), n);
}

// ---------------------------------------------------------------- autopilot
struct State { double x, y, z; float fx, fy, fz, vx, vy, vz, ias, agl, bank, hdg, gs, hold, thr; bool ground; int crash, state; };
static State readState()
{
    static thread_local u32 fl = addrOf("fl"), ct = addrOf("ct"), st = addrOf("g_state");
    auto F = [](u32 a) { return (float)readMem(a, "f"); };
    auto D = [](u32 a) { double d; memcpy(&d, nds->MainRAM + (a & nds->MainRAMMask), 8); return d; };
    State s;
    s.x = D(fl + 8); s.y = D(fl + 16); s.z = D(fl + 24);
    s.fx = F(fl + 32); s.fy = F(fl + 36); s.fz = F(fl + 40);
    s.vx = F(fl + 68); s.vy = F(fl + 72); s.vz = F(fl + 76);
    s.bank = atan2f(-F(fl + 48), F(fl + 60)) * 57.3f;
    s.ias = F(fl + 140); s.agl = F(fl + 168); s.crash = (int)readMem(fl + 200, "4"); s.hold = F(fl + 224);
    s.ground = readMem(fl + 184, "1") != 0;
    s.hdg = atan2f(s.fx, -s.fz) * 57.3f;
    s.gs = hypotf(s.vx, s.vz);
    s.thr = F(ct + 12);
    s.state = (int)readMem(st, "4");
    return s;
}
static float wrap(float a) { while (a > 180) a -= 360; while (a < -180) a += 360; return a; }
// On Realistic nothing holds the attitude, so it has to be flown: a few presses a second, each one judged by how fast the nose and the
// wings are already moving, and the rudder to keep the nose straight in the turns.
static u32 byHand(const State& s, float track, float vs, float speed, float maxBank)
{
    static thread_local u32 fl = addrOf("fl"), last = 0;
    static thread_local long next = 0;
    auto F = [](u32 a) { return (float)readMem(a, "f"); };
    if (frames < next && frames > next - 5) return last;
    next = frames + 4;
    float p = F(fl + 80), q = F(fl + 84), r = F(fl + 88), V = std::max(15.0f, s.gs), drift = s.gs > 5 ? wrap(atan2f(s.vx, -s.vz) * 57.3f - s.hdg) : 0;
    float err = wrap(track - s.hdg - drift), want = std::max(-maxBank, std::min(maxBank, err * 1.3f)), bank = s.bank + p * 57.3f * 0.35f;
    float up = std::max(-0.12f, std::min(0.12f, (vs - s.vy) / V)) * 0.9f - q * 0.45f;
    u32 k = 0;
    if (bank < want - 3) k |= 1 << 4; else if (bank > want + 3) k |= 1 << 5;
    if (up > 0.02f) k |= 1 << 7; else if (up < -0.02f) k |= 1 << 6;
    float yaw = 9.81f * sinf(s.bank / 57.3f) / V - r;       // what a clean turn at this bank needs
    if (yaw > 0.06f) k |= 1 << 8; else if (yaw < -0.06f) k |= 1 << 9;
    if (s.ias < speed - 1.0f) k |= 1; else if (s.ias > speed + 1.0f) k |= 2;
    return last = k;
}
static u32 pilot(const State& s, float track, float vs, float speed, float maxBank = 24)   // returns pressed-key bits
{
    static thread_local u32 setup = addrOf("setup");
    if ((int)readMem(setup + 24, "4") == 0) return byHand(s, track, vs, speed, maxBank);
    u32 k = 0;
    float drift = s.gs > 5 ? wrap(atan2f(s.vx, -s.vz) * 57.3f - s.hdg) : 0;
    float err = wrap(track - s.hdg - drift), want = std::max(-maxBank, std::min(maxBank, err * 1.3f));
    if (s.bank < want - 3) k |= 1 << 4; else if (s.bank > want + 3) k |= 1 << 5;
    float V = std::max(15.0f, s.gs), wp = s.fy + (vs - s.vy) / V * 0.8f;
    if (wp - s.hold > 0.010f) k |= 1 << 7; else if (wp - s.hold < -0.010f) k |= 1 << 6;
    float lead = s.ias;
    if (lead < speed - 1.2f) k |= 1; else if (lead > speed + 1.2f) k |= 2;
    return k;
}
// An average player: looks at the picture a few times a second, steers for the ring, fires when it is about right.
static void fightPilot(std::stringstream& ss)
{
    int maxf = 0, lag = 7, n = 0, shotAtMe = 0, last = -1;
    ss >> maxf; if (!(ss >> lag)) lag = 7;
    u32 aim = addrOf("dbgAim"), f = addrOf("fight");
    auto I = [&](int o) { return (int)readMem(f + o, "4"); };
    auto A = [&](int i) { return (float)(int)readMem(aim + i * 4, "4") / (i < 3 ? 4096.0f : 1.0f); };
    u32 k = 0;
    int assist = (int)readMem(addrOf("setup") + 24, "4"), type = (int)readMem(addrOf("setup") + 4, "4");
    bool big = (int)readMem(addrOf("setup"), "4") == 12;
    int away = 0;
    bool heavy = type >= 8 && type <= 10;                   // airliners: wide turns, well above the ground, and missiles from far away
    State s = readState();
    for (; n < maxf; n++) {
        s = readState();
        if (s.crash || s.state != 2) break;
        if (I(0) != last || (n % 1800) == 0) {
            last = I(0);
            say("[%ld]   %3d s: down %d of %d, raid %d, damage %.0f%%, rounds %d, hits %d, range %.0f, agl %.0f, %.0f kt\n", frames, n / 60, I(0), I(4), I(8),
                   readMem(f + 24, "f"), I(16), I(20), A(3), s.agl, s.ias * 1.944f);
        }
        if (n % lag == 0) {
            float x = A(0), y = A(1), z = A(2), range = A(3);
            k = 0;
            float wx = s.fx * z, up;                        // the wanted direction back in world axes
            static thread_local u32 fl = addrOf("fl");
            float rx = readMem(fl + 44, "f"), ry = readMem(fl + 48, "f"), rz = readMem(fl + 52, "f"), ux = readMem(fl + 56, "f"), uy = readMem(fl + 60, "f"), uz = readMem(fl + 64, "f");
            wx = s.fx * z + rx * x + ux * y; up = s.fy * z + ry * x + uy * y;
            float wz = s.fz * z + rz * x + uz * y;
            if (range < 0) { wx = s.fx; wz = s.fz; up = std::max(-0.2f, std::min(0.2f, (float)(850 - s.y) * 0.002f)); }
            if (s.agl < (heavy ? 450 : 170)) up = std::max(up, 0.25f);
            if (big && away <= 0 && ((int)readMem(addrOf("looming"), "1") || (range > 0 && range < (heavy ? 1500 : s.gs > 65 ? 480 : 300)))) away = heavy ? 1500 : 420;                                  // the airship is very big: turn off in good time, and come back
            if (away > 0) { away -= lag; float t = wx; wx = -wz; wz = t; if (away < (heavy ? 900 : 240)) { wx = s.fx; wz = s.fz; } up = 0.1f; range = -1; }
            float err = wrap(atan2f(wx, -wz) * 57.3f - s.hdg) - 9.81f * tanf(std::max(-75.0f, std::min(75.0f, s.bank)) / 57.3f) / std::max(50.0f, s.gs) * 57.3f * 0.45f, top = heavy ? 45 : assist == 2 ? 85 : 66, want = std::max(-top, std::min(top, err * (fabsf(err) < 4 ? 2.0f : 4.0f))), dp = up - s.fy;
            float bk = s.bank + (assist == 2 ? 0 : (float)readMem(fl + 80, "f") * 57.3f * 0.45f);      // where the roll is taking it
            if (bk < want - 5) k |= 1 << 4; else if (bk > want + 5) k |= 1 << 5;
            if (fabsf(err) < 6) { if (err > 1) k |= 1 << 8; else if (err < -1) k |= 1 << 9; }
            if (assist == 2) { if (up - s.hold > 0.02f) k |= 1 << 7; else if (up - s.hold < -0.02f) k |= 1 << 6; }
            else {                                          // by hand: pull what the bank needs, but not into a stall
                float V = std::max(40.0f, s.gs), n = std::max(-0.5f, std::min(4.5f, 1 / std::max(0.35f, uy) + dp * V * 0.2f)), q = readMem(fl + 84, "f"), wq = (n - uy) * 9.81f / V;
                if (readMem(fl + 144, "f") > 0.24f) wq = std::min(wq, q - 0.1f);
                if (q < wq - 0.03f) k |= 1 << 7; else if (q > wq + 0.05f) k |= 1 << 6;
            }
            int arm = (int)readMem(addrOf("own") + (int)readMem(addrOf("at_"), "1"), "1");
            if (arm == 4 || arm == 5) { if (range > 0 && range < 2100 && z > 0.92f && (n / lag & 1)) k |= 1; }        // homing, swarm: any direction will do, but every shot is a press of its own
            else if (range > 0 && range < (big ? 780 : 620) && z > (big ? 0.99f : 0.9965f)) k |= 1;
            if (getenv("TRACE") && n % (lag * 6) == 0)
                say("  %5.1f s range %5.0f aim %.2f %.2f %.2f err %4.0f bank %4.0f want %4.0f up %.2f nose %.2f hold %.2f agl %4.0f %3.0f kt keys %03x\n", n / 60.0, range, x, y, z, err, s.bank, want, up, s.fy, s.hold, s.agl, s.ias * 1.944f, k);
        }
        if (assist == 0 && n % 40 == 0) {                   // power lever on the touch screen
            float thr = std::max(0.0f, std::min(1.0f, 0.62f + (108 - s.ias) * 0.06f));
            nds->TouchScreen(getenv("LEVERX") ? atoi(getenv("LEVERX")) : 234, (int)(181 - thr * 44));
        } else if (assist == 0 && n % 40 == 4) nds->ReleaseScreen();
        nds->SetKeyMask(0xFFF & ~k);
        frame();
    }
    nds->SetKeyMask(0xFFF);
    say("[%ld] fight: %s after %d s, down %d of %d, damage %.0f%%, rounds %d, hits %d, crash %d\n", frames, s.state == 4 && !s.crash ? "WON" : s.state == 2 && !s.crash ? "UNFINISHED" : "LOST", n / 60, I(0), I(4),
           readMem(f + 24, "f"), I(16), I(20), s.crash);
    (void)shotAtMe;
}

// Somebody who has flown the King's Cup before: full power, steep turns, and straight for the next turning point.
//   race FRAMES [BANK] [LAST]    from the air to the finish, or to turning point LAST; BANK 0: the usual.  Not on Some help: nobody has taught it that
static void racePilot(std::stringstream& ss)
{
    int maxf = 0, last = 8, n = 0, was = -1, since = 0;
    bool wide = false;
    float top = 0;
    ss >> maxf; if (!(ss >> top)) top = 0; else if (!(ss >> last)) last = 8;
    bool usual = top <= 0;
    u32 passed = addrOf("passed"), course = addrOf("raceCourse");
    State s = readState();
    float ground = readMem(addrOf("field0"), "f");
    bool easy = (int)readMem(addrOf("setup") + 24, "4") == 2;
    for (; n < maxf; n++) {
        s = readState();
        if (usual) top = s.ias > 90 ? 74 : 62;
        int i = (int)readMem(passed, "4");
        if (i != was) { was = i; since = n; say("[%ld]   turning point %d at %.1f s, place %d, %.0f kt\n", frames, i, readMem(addrOf("raceT"), "f"), (int)readMem(addrOf("rank"), "4"), s.ias * 1.944f); }
        if (i >= last || s.crash || s.state != 2 || n - since > 90 * 60) break;      // (lost)
        float x = readMem(course + i * 16, "f"), z = readMem(course + i * 16 + 4, "f"), ft = readMem(course + i * 16 + 8, "f");
        float dx = x - (float)s.x, dz = z - (float)s.z, d = hypotf(dx, dz), want = atan2f(dx, -dz) * 57.3f, err = wrap(want - s.hdg);
        float R = s.gs * s.gs / (9.81f * tanf(top / 57.3f)) * 1.15f, side = err < 0 ? -1 : 1, h = s.hdg / 57.3f;
        float cx = cosf(h) * R * side, cz = sinf(h) * R * side;     // the middle of the tightest turn towards it
        float room = hypotf(dx - cx, dz - cz);
        wide = room < (wide ? R * 1.25f : R - 150);         // it is inside: straight on for now
        want = wide ? s.hdg : s.hdg + std::max(-170.0f, std::min(170.0f, err * 3));       // as steep as it takes, not a long lazy curve
        if (getenv("TRACE") && n % 60 == 0) say("  %3d s to %d: d %.0f err %.0f bank %.0f %.0f kt agl %.0f%s\n", n / 60, i, d, err, s.bank, s.ias * 1.944f, s.agl, wide ? " wide" : "");
        float vs = std::max(-6.0f, std::min(8.0f, (ground + ft * 0.3048f - (float)s.y) * 0.2f));
        nds->SetKeyMask(0xFFF & ~((easy ? pilot : byHand)(s, want, vs, 999, top) & ~2u));
        frame();
    }
    nds->SetKeyMask(0xFFF);
    say("[%ld] race: %s after %d frames  pos %.0f,%.0f agl %.0f crash %d\n", frames, was >= last && !s.crash ? "OK" : "FAILED", n, s.x, s.z, s.agl, s.crash);
}

static void apilot(const std::string& cmd, std::stringstream& ss)
{
    int n = 0, maxf = 0;
    bool ok = false;
    State s = readState();
    if (cmd == "takeoff") {
        float vr, hdg; ss >> vr >> hdg >> maxf;
        for (; n < maxf; n++) {
            s = readState();
            if (s.crash || s.state != 2 || s.agl > 25) { ok = s.agl > 25; break; }
            u32 k = 1;
            if (s.ias > vr) k |= 1 << 7;
            if (s.agl > 3) k &= ~(1u << 7), k |= pilot(s, hdg, 3.0f, 999) & ~2u;
            float e = wrap(hdg - s.hdg);
            if (s.ground) { if (e > 0.6f) k |= 1 << 8; else if (e < -0.6f) k |= 1 << 9; }
            nds->SetKeyMask(0xFFF & ~k);
            frame();
        }
    } else if (cmd == "goto") {
        float x, z, alt, r, sp; ss >> x >> z >> alt >> r >> sp >> maxf;
        for (; n < maxf; n++) {
            s = readState();
            double dx = x - s.x, dz = z - s.z;
            if (hypot(dx, dz) < r) { ok = true; break; }
            if (s.crash || s.state != 2) break;
            float vs = std::max(-4.5f, std::min(6.0f, (float)(alt - s.y) * 0.15f));
            float want = atan2(dx, -dz) * 57.3f, err = fabsf(wrap(want - s.hdg));
            if (err > 45 && hypot(dx, dz) < 2.4 * s.gs * s.gs / (9.81 * 0.55)) want = s.hdg;     // inside the turning circle: extend first
            nds->SetKeyMask(0xFFF & ~pilot(s, want, vs, sp, 32));
            frame();
        }
    } else {
        double ax, az, bx, bz; float elev, va; ss >> ax >> az >> bx >> bz >> elev >> va >> maxf;
        double L = hypot(bx - ax, bz - az), ux = (bx - ax) / L, uz = (bz - az) / L;
        float hdg = atan2(ux, -uz) * 57.3f;
        u32 fl = addrOf("fl");
        bool real = (int)readMem(addrOf("setup") + 24, "4") == 0;
        int type = (int)readMem(addrOf("setup") + 4, "4");
        bool tail = type == 4 || type == 5 || type == 6 || type == 13 || type == 14;     // Chipmunk, Pitts, Spitfire, Mustang, Mosquito
        for (; n < maxf; n++) {
            s = readState();
            if (s.state == 4) { ok = !s.crash; break; }
            double t = (s.x - ax) * ux + (s.z - az) * uz, c = -(s.x - ax) * uz + (s.z - az) * ux;    // c > 0: right of the centreline
            float flare = 7;
            u32 k;
            if (s.ground) {
                k = 2;
                float e = wrap(hdg - s.hdg) - (float)c * 0.8f;
                if (real && tail) {                         // stick back, no brakes until it is slow (they would tip it over), and stop each swing early
                    e -= (float)readMem(fl + 88, "f") * 57.3f * 0.5f;
                    k = (s.ias < va * 0.7f ? 1 << 7 : 0) | (s.gs < 22 || s.thr > 0.02f ? 2 : 0) | (s.bank < -3 ? 1 << 4 : s.bank > 3 ? 1 << 5 : 0);
                }
                if (e > 0.8f) k |= 1 << 8; else if (e < -0.8f) k |= 1 << 9;
            } else {
                float along = 130 - t, want = elev + std::max(0.0f, along) * 0.061f;
                float vs = -s.gs * 0.061f + (want - (float)(s.y - 1.2)) * 0.25f;
                vs = std::max(-5.5f, std::min(1.5f, vs));
                flare = real ? std::max(8.0f, s.gs * (tail ? 0.32f : 0.2f)) : 7;      // by hand it takes longer to round out, and more so at speed
                if (s.agl < flare) vs = -(0.30f + s.agl * 0.24f * (real ? 6 / flare : 1));
                float most = real && s.agl < flare ? 3 : 30;           // (straight along the runway when the wheels touch)
                float track = hdg - std::max(-most, std::min(most, (float)c * (t > -700 ? 0.8f : 0.35f)));
                k = pilot(s, track, vs, s.agl < (tail && real ? flare : real ? 4 : 7) ? 0 : va, real && s.agl < 25 ? 10 : 24);      // (a big wing low down)
            }
            if (getenv("TRACE") && s.agl < 16 && n % 8 == 0)
                say("  %s hdg %.0f bank %.0f c %.0f t%.0f agl %.1f vs %.1f ias %.0fkt pitch %.1f hold %.1f thr %.2f keys %s%s%s%s\n", s.ground ? "ground" : "air", wrap(s.hdg - hdg), s.bank, c, t, s.agl, s.vy, s.ias * 1.944f, asinf(s.fy) * 57.3f,
                       s.hold * 57.3f, s.thr, k & 128 ? "back " : "", k & 64 ? "fwd " : "", k & 1 ? "A" : "", k & 2 ? "B" : "");
            nds->SetKeyMask(0xFFF & ~k);
            frame();
        }
    }
    nds->SetKeyMask(0xFFF);
    say("[%ld] %s: %s after %d frames  pos %.0f,%.0f alt %.0f m agl %.0f ias %.0f kt crash %d\n", frames, cmd.c_str(), ok ? "OK" : "FAILED", n, s.x, s.z, s.y,
           s.agl, s.ias * 1.944f, s.crash);
}

// The ROM, padded once to the size melonDS wants, is shared by every console: none of them writes to it.
struct Rom { u8* data; u32 len; };
static Rom loadRom(const char* path)
{
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    u32 len = f.tellg(), size = 0x20000;
    while (size < len) size *= 2;
    u8* d = new u8[size]();
    f.seekg(0);
    f.read((char*)d, len);
    return {d, size};
}

static void console(int id, Rom rom, const char* elf, std::string script, bool jit)
{
    me = id;
    if (elf) loadSyms(elf);
    NDSArgs args;
    if (!jit) args.JIT = std::nullopt;
    if (consoles > 1) {                                     // its own wireless address, the way melonDS does it for a second window, and its own player
        static const char16_t* const names[4] = {u"Ann", u"Ben", u"Cat", u"Dan"};
        auto& h = args.Firmware.GetHeader();
        MacAddress mac = h.MacAddr;
        mac[3] += id; mac[4] += id * 0x44; mac[5] += id * 0x10; mac[0] &= 0xFC;
        h.MacAddr = mac;
        h.UpdateChecksum();
        for (auto& u : args.Firmware.GetUserData()) { memset(u.Nickname, 0, sizeof u.Nickname); memcpy(u.Nickname, names[id], 6); u.NameLength = 3; }
        args.Firmware.UpdateChecksums();
    }
    static std::mutex building;                             // one at a time: melonDS names its shared memory after the process
    std::unique_lock own(building);
    nds = std::make_unique<NDS>(std::move(args), (void*)(intptr_t)id);
    std::optional<NDSCart::NDSCartArgs> with;
    if (!sdcard.empty()) { with.emplace(); with->SDCard = FATStorageArgs{sdcard + suffix(), 1ull << 30, false, std::nullopt}; }
    auto cart = NDSCart::ParseROM(std::unique_ptr<u8[]>(rom.data), rom.len, nullptr, std::move(with));
    if (!cart) { fprintf(stderr, "bad rom\n"); exit(2); }
    nds->SetNDSCart(std::move(cart));
    nds->Reset();
    nds->SetupDirectBoot("game.nds");
    nds->Start();
    own.unlock();
    nds->SetKeyMask(0xFFF);
    if (fast) { auto q = std::make_unique<LazyRenderer>(); soft = q.get(); nds->GPU.SetRenderer3D(std::move(q)); drawing = false; }

    if (const char* e = getenv("SHOTS")) { std::stringstream q(e); std::string t; while (std::getline(q, t, ',')) shotAt.insert(atol(t.c_str())); }
    std::ifstream sc(script);
    if (!sc) { fprintf(stderr, "cannot open %s\n", script.c_str()); exit(2); }
    std::string line;
    while (std::getline(sc, line)) {
        std::stringstream ss(line.substr(0, line.find('#')));
        std::string cmd, a, b, c, d, e;
        if (!(ss >> cmd)) continue;
        if (cmd == "wait") { int n = 1; ss >> n; while (n-- > 0) frame(); }
        else if (cmd == "hold") { ss >> a; nds->SetKeyMask(keymask(a)); }
        else if (cmd == "rel") nds->SetKeyMask(0xFFF);
        else if (cmd == "press") {
            int n = 4; ss >> a >> n;
            nds->SetKeyMask(keymask(a));
            while (n-- > 0) frame();
            nds->SetKeyMask(0xFFF);
            for (int i = 0; i < 4; i++) frame();
        }
        else if (cmd == "touch") {
            int x, y, n = 4; ss >> x >> y >> n;
            nds->TouchScreen(x, y);
            while (n-- > 0) frame();
            nds->ReleaseScreen();
            for (int i = 0; i < 4; i++) frame();
        }
        else if (cmd == "prof") {
            int n; ss >> n;
            static const char* nm[] = {"sim", "stream", "aircraft", "sky", "terrain", "field", "cloud", "obj", "sub", "total"};
            double sum[10] = {}, mx[10] = {}, at[10] = {};
            u32 t = addrOf("dbgT"), gf = addrOf("g_frame");
            long f0 = (long)readMem(gf, "4"), last = f0;
            int k = 0;
            for (int i = 0; i < n; i++) {
                frame();
                long g = (long)readMem(gf, "4");
                if (g == last) continue;
                last = g; k++;
                double tot = readMem(t + 36, "4");
                for (int j = 0; j < 10; j++) {
                    double v = readMem(t + j * 4, "4");
                    sum[j] += v;
                    if (v > mx[j]) mx[j] = v;
                    if (tot >= mx[9]) at[j] = v;
                }
            }
            say("[%ld] prof: %d frames drawn in %d vblanks\n", frames, k, n);
            for (int j = 0; j < 10; j++) say("[%ld]   %-9s mean %6.0f  worst %6.0f  in-worst-frame %6.0f us\n", frames, nm[j], sum[j] / (k ? k : 1), mx[j], at[j]);
        }
        else if (cmd == "takeoff" || cmd == "goto" || cmd == "land") apilot(cmd, ss);
        else if (cmd == "fight") fightPilot(ss);
        else if (cmd == "race") racePilot(ss);
        else if (cmd == "shot") {
            ss >> a;
            if (fast) { drawing = true; frame(); frame(); frame(); }
            shot(a);
            if (fast) drawing = false;
        }
        else if (cmd == "poke") { ss >> a >> b >> c; writeMem(addrOf(a), b, c.c_str()); }
        else if (cmd == "peek") {
            ss >> a >> b; c = a; ss >> c;
            if (b == "s") {                         // char* variable: print the string it points to
                u32 q = (u32)(s32)readMem(addrOf(a), "4");
                std::string t;
                for (int i = 0; i < 200 && (q >> 24) == 2; i++) {
                    char ch = nds->MainRAM[(q + i) & nds->MainRAMMask];
                    if (!ch) break;
                    t += ch;
                }
                say("[%ld] %s = \"%s\"\n", frames, c.c_str(), t.c_str());
            } else if (b == "f") say("[%ld] %s = %g\n", frames, c.c_str(), readMem(addrOf(a), b));
            else say("[%ld] %s = %ld\n", frames, c.c_str(), (long)readMem(addrOf(a), b));
        }
        else if (cmd == "until" || cmd == "never") {        // never: it must not happen in that time
            int maxf; ss >> a >> b >> c >> d >> maxf;
            u32 ad = addrOf(a); int n = 0; bool ok = false;
            for (; n < maxf && !ok; n++) if (!(ok = holds(ad, b, c, d))) frame();
            say("[%ld] %s %s %s %s: %s\n", frames, cmd.c_str(), a.c_str(), c.c_str(), d.c_str(), cmd == "never" ? ok ? "FAILED" : "OK" : ok ? "OK" : "TIMEOUT");
        }
        else if (cmd == "either") {                         // one or the other: SYM SIZE OP VAL SYM SIZE OP VAL FRAMES
            std::string a2, b2, c2, d2; int maxf; ss >> a >> b >> c >> d >> a2 >> b2 >> c2 >> d2 >> maxf;
            u32 ad = addrOf(a), ad2 = addrOf(a2); int n = 0; bool ok = false;
            for (; n < maxf && !ok; n++) if (!(ok = holds(ad, b, c, d) || holds(ad2, b2, c2, d2))) frame();
            say("[%ld] either %s %s %s or %s %s %s: %s\n", frames, a.c_str(), c.c_str(), d.c_str(), a2.c_str(), c2.c_str(), d2.c_str(), ok ? "OK" : "TIMEOUT");
        }
        else if (cmd == "monkey") {
            unsigned seed; int n; ss >> seed >> n;
            std::mt19937 rng(seed);
            auto rnd = [&](int k) { return (int)(rng() % k); };
            u32 gf = addrOf("g_frame"), gs = addrOf("g_state");
            long last = (long)readMem(gf, "4"), still = 0, worst = 0, seen[5] = {}, moves = 0;
            for (int i = 0; i < n;) {
                int st = (int)readMem(gs, "4"), hold = 2 + rnd(st == 2 ? 90 : 8), what = rnd(100);
                u32 k = 0; bool pen = false;
                if (what < 12) { nds->TouchScreen(rnd(256), rnd(192)); pen = true; }
                else if (st == 2) {                         // flying: mostly stick and power, now and then a view, the map, flaps or a pause
                    if (what < 60) k = 1u << (4 + rnd(4)) | (rnd(3) ? 1u : 0);
                    else if (what < 72) k = 1u << rnd(2);
                    else if (what < 80) k = 1u << 10, hold = 3;
                    else if (what < 85) k = 1u << 2, hold = 3;
                    else if (what < 92) k = 1u << 11 | 1u << (4 + rnd(4)), hold = 4;
                    else if (what < 94) k = 1u << 3, hold = 3;
                    else k = 1u << (8 + rnd(2));
                } else k = 1u << (what < 70 ? 4 + rnd(4) : what < 82 ? 0 : what < 86 ? 1 : what < 92 ? 3 : rnd(12));
                nds->SetKeyMask(0xFFF & ~k);
                moves++;
                for (int j = 0; j < hold + 3 && i < n; j++, i++) {
                    if (j == hold) { nds->SetKeyMask(0xFFF); if (pen) nds->ReleaseScreen(); }
                    frame();
                    long g = (long)readMem(gf, "4");
                    still = g == last ? still + 1 : 0; last = g;
                    if (still > worst) worst = still;
                    int q = (int)readMem(gs, "4"); if (q >= 0 && q < 5) seen[q]++;
                }
                if (still > 600) break;
            }
            nds->SetKeyMask(0xFFF); nds->ReleaseScreen();
            say("[%ld] monkey %u: %ld moves, longest standstill %ld frames%s; frames in title %ld menu %ld flight %ld pause %ld result %ld\n", frames, seed, moves, worst,
                   still > 600 ? " GAME STOPPED" : "", seen[0], seen[1], seen[2], seen[3], seen[4]);
        }
        else if (cmd == "audit") {
            ss >> a;
            if (a == "off") { auditReport(); if (fast) drawing = false; continue; }
            audit = Audit(); audit.on = true; std::getline(ss >> std::ws, audit.label);
        }
        else if (cmd == "wav") { ss >> wavName; recording = true; wav.clear(); }
        else if (cmd == "endwav") { saveWav(wavName); recording = false; }
        else if (cmd == "sync") {
            ss >> a;
            auto all = [&] {
                std::lock_guard l(paceLock);
                u32 in = syncAt[a] |= 1u << me;
                for (int i = 0; i < consoles; i++) if (!(in >> i & 1) && !paceDone[i]) return false;
                return true;
            };
            while (!all()) frame();
        }
        else if (cmd == "clock") { int y, mo, d, h, mi; ss >> y >> mo >> d >> h >> mi; nds->RTC.SetDateTime(y, mo, d, h, mi, 0); }
        else if (cmd == "where") say("[%ld] ARM9 at %08X, ARM7 at %08X\n", frames, nds->ARM9.R[15], nds->ARM7.R[15]);
        else if (cmd == "off") break;
        else if (cmd == "echo") say("[%ld]%s\n", frames, line.substr(4).c_str());
        else { fprintf(stderr, "bad command %s\n", cmd.c_str()); exit(2); }
    }
    // out of commands: this console is off, unless the others are still busy with it and it did not ask to go
    linkLeave(id);
    { std::lock_guard l(paceLock); paceDone[id] = true; }
    paceMove.notify_all();
    nds.release();                                          // skip the destructor: melonDS threads may outlive us, and the ROM is shared
}

int main(int argc, char** argv)
{
    if (argc < 4) { fprintf(stderr, "usage: dsrun rom script outdir [--elf f] [--jit] [--fast] [--sd image] [--link script]...\n"); return 2; }
    outdir = argv[3];
    bool jit = false;
    const char* elf = nullptr;
    std::vector<std::string> scripts = {argv[2]};
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--jit")) jit = true;
        else if (!strcmp(argv[i], "--fast")) fast = true;
        else if (!strcmp(argv[i], "--elf") && i + 1 < argc) elf = argv[++i];
        else if (!strcmp(argv[i], "--sd") && i + 1 < argc) sdcard = argv[++i];
        else if (!strcmp(argv[i], "--link") && i + 1 < argc) scripts.push_back(argv[++i]);
    }
    consoles = (int)scripts.size();
    if (consoles > 4) { fprintf(stderr, "four consoles at most\n"); return 2; }
    linkSetup(consoles);
    const Rom rom = loadRom(argv[1]);
    std::vector<std::thread> run;
    for (int i = 0; i < consoles; i++) run.emplace_back(console, i, rom, elf, scripts[i], jit);
    for (auto& t : run) t.join();
    fflush(stdout);
    _Exit(0);   // skip static destructors: melonDS threads may outlive our globals
}
