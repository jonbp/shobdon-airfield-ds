// World streaming: region headers, ground pictures, trees and buildings, height queries.
//
// A second thread does all the reading and unpacking.  It runs only while the game waits for the screen, or while a card
// read is in progress, so slow cards cost no frames.  Orders pass through `job`: the game fills one in and marks it QUEUED,
// the loader works through them in turn and marks them DONE, the game takes the result.  Compressed pictures are kept in a
// large ring in main memory, and when the loader has no orders it reads ahead into the ring along the flight path.
#include <fcntl.h>
#include <malloc.h>
#include <nds/cothread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "asset.h"
#include "photo.h"
#include "world.h"

#ifdef LITE
#define NREG 36                                             // all there are (tools/lite/build.py); they stay where they are, in the program
#else
#define NREG 40
#endif
typedef struct { Mesh mesh[85]; u32 ofs[86]; u16 obj[66]; } Region;     // mirrors the file layout
_Static_assert(sizeof(Mesh) == 80, "mesh record");
_Static_assert(sizeof(Region) == 7276, "region header");
_Static_assert(sizeof(Bld) == 32 && sizeof(ObjSlot) % 32 == 0, "cache lines");
typedef struct { u8 type, x, z, rot, a, b, h, var; } Obj;               // as stored in the file

TexSlot texSlot[NTEX];
u16 farCol[FARCOL * FARCOL];
Mesh *l4mesh;
#ifndef LITE
static int fd = -1;
#endif
static u32 *l4ofs, *regOfs;
static Region *reg;                                         // [NREG]
static s16 regId[NREG];
static u32 regUsed[NREG];
static volatile u8 regMap[REGIONS * REGIONS];               // region -> slot, 0xFF = not loaded
static u8 nodeTex[NREG][85];                                // node -> texture slot
static u8 l4map[400];
static s16 l4id[NTEX4];
static u32 l4used[NTEX4];
static u8 mod10[REGIONS * 8];                               // i % OWIN
static ObjSlot *objs;                                       // [OWIN * OWIN], slot (ci % OWIN, cj % OWIN)

// ---------------------------------------------------------------- the loader's side
enum { J_FREE, J_QUEUED, J_DONE };
enum { K_REGION, K_TEX, K_L4, K_OBJ, K_MAP };
typedef struct {
    volatile u8 state;
    u8 kind, level, tag;
    bool ok;
    s16 slot, node, ci, cj;
    int id, prio;                                           // id: region, chunk or level 4 tile
    u32 since;
    u32 ofs, len, key, seq;
    u8 *dst;
    const Mesh *mesh[2];
    u16 pal[16];
    u8 data[8192] ALIGN(32);
} Job;
#define NJOB 4
static Job *job;
static cothread_t loader;
static volatile bool hurry;
#define SIG_WORK 0x5C01
static u8 *iobuf;
#define IOBUF 1024
#ifndef LITE
static struct { u32 key, pos; } tagTab[256][4];             // what is in the ring: tile key -> position (counted since the start)
static u8 *ring;
static u32 ringSize, ringHead;
#endif
static volatile s32 hereX, hereZ, aheadX, aheadZ;           // metres from the NW corner
static volatile bool regionNews;                            // another region header has arrived
#ifndef LITE
static int reach = 256;                                     // how far to read ahead, 256 = normal
#endif
int dbgSlow, dbgReads, dbgAhead;                            // test: extra microseconds per read; counters

#ifdef LITE                                                 // the scenery is a part of the program, and what is not there has no length
static const u8 *pack;
static bool readAt(u32 ofs, void *dst, u32 len) { memcpy(dst, pack + ofs, len); return true; }
static const u8 *fetch(u32 key, u32 ofs, u32 len) { (void)key; return len ? pack + ofs : NULL; }
static bool lacks(int kind, int slot, int node, int id)
{
    if (kind == K_TEX) return reg[slot].ofs[node] == reg[slot].ofs[node + 1];
    if (kind == K_L4) return l4ofs[id] == l4ofs[id + 1];
    return kind == K_REGION;
}
#else
static bool lacks(int kind, int slot, int node, int id) { (void)kind; (void)slot; (void)node; (void)id; return false; }
static bool readAt(u32 ofs, void *dst, u32 len)
{
    dbgReads++;
    if (dbgSlow) for (u32 t = cpuGetTiming(); (cpuGetTiming() - t) >> 5 < (u32)dbgSlow;) ;
    return lseek(fd, ofs, SEEK_SET) >= 0 && read(fd, dst, len) == (ssize_t)len;
}

static inline u32 setOf(u32 key) { return (key * 2654435761u) >> 24; }
static const u8 *cached(u32 key)
{
    u32 q = setOf(key);
    for (int w = 0; w < 4; w++)
        if (tagTab[q][w].key == key) return ringHead - tagTab[q][w].pos <= ringSize ? ring + (tagTab[q][w].pos & (ringSize - 1)) : NULL;
    return NULL;
}

static const u8 *fetch(u32 key, u32 ofs, u32 len)           // a tile's compressed data, from the ring or else the card
{
    const u8 *hit = cached(key);
    if (hit) return hit;
    u32 n = (len + 31) & ~31, at = ringHead & (ringSize - 1);
    if (n > 16384) return NULL;
    if (at + n > ringSize) ringHead += ringSize - at, at = 0;
    ringHead += n;                                          // whatever was there is gone from now on
    if (!readAt(ofs, ring + at, len)) return NULL;
    u32 q = setOf(key), w = 0;
    for (u32 i = 0; i < 4; i++) {                           // its own old entry, or else the oldest
        if (tagTab[q][i].key == key) { w = i; break; }
        if (ringHead - tagTab[q][i].pos > ringHead - tagTab[q][w].pos) w = i;
    }
    tagTab[q][w].key = key; tagTab[q][w].pos = ringHead - n;
    return ring + at;
}
#endif

// Interpolated height inside a mesh record; u,v in 0..4 cells (20.12), triangles split like the renderer.
static s32 meshHeight(const Mesh *m, s32 u, s32 v, int *gx, int *gz)
{
    int i = CLAMP(u >> 12, 0, 3), j = CLAMP(v >> 12, 0, 3);
    s32 fu = u - (i << 12), fv = v - (j << 12);
    const s16 *p = &m->h[j * 5 + i];
    int a = p[0], b = p[1], c = p[5], d = p[6], dx, dz;
    s32 h;
    if (fu + fv < 4096) { dx = b - a; dz = c - a; h = a * 128 + ((dx * fu + dz * fv) >> 5); }
    else { dx = d - c; dz = d - b; h = d * 128 - ((dx * (4096 - fu) + dz * (4096 - fv)) >> 5); }
    if (gx) *gx = dx, *gz = dz;
    return h;                                               // 20.12 metres
}

static void addBuilding(ObjSlot *s, const Job *j, int x, int z, int ori, int cs, int sn, int L, int W, int eave, int rise, int wall, int roof, int tv)
{
    if (s->nb >= MAX_BLD) return;
    Bld *b = &s->b[s->nb++];
    int gx, gz;
    b->x = x; b->z = z;
    b->y[0] = meshHeight(j->mesh[0], x, z, &gx, &gz) >> 7;
    b->y[1] = meshHeight(j->mesh[1], (x + (j->ci & 1) * 16384) >> 1, (z + (j->cj & 1) * 16384) >> 1, NULL, NULL) >> 7;
    b->ax = (L * cs) >> 8; b->az = (L * sn) >> 8;           // half of L metres, 4.12 -> 1/32 m
    b->bx = (-W * sn) >> 8; b->bz = (W * cs) >> 8;
    b->eave = eave; b->ridge = eave + rise;
    int slope = ((gx < 0 ? -gx : gx) + (gz < 0 ? -gz : gz)) * (L + W) >> 8;     // the ground's rise over half the building
    b->sink = 48 + (slope > 400 ? 400 : slope);
    int h = b->ridge >> 5, far = 560 + L * 11 + W * 6 + (h > 6 ? (h - 6) * (L > 6 ? 40 : 65) : 0);
    b->far = CLAMP(far, 640, 2300) >> 4;
    b->us = CLAMP(L >> 2, 1, 30); b->vs = CLAMP(W >> 2, 1, 16); b->tv = tv;
    b->wall = wall; b->roof = roof;
    b->ori = ori;
    b->vbase = tv * 32 + b->sink * tv * 32 / (eave > 32 ? eave : 32);
    if (b->y[0] + b->ridge > s->top) s->top = b->y[0] + b->ridge;
    Bld tmp = *b;                                           // keep those that show furthest at the front
    for (; b > s->b && b[-1].far < tmp.far; b--) *b = b[-1];
    *b = tmp;
}

static void buildObjects(Job *j)                            // iobuf -> ready-to-draw records
{
    ObjSlot *s = (ObjSlot *)j->dst;
    const Obj *o = (const Obj *)iobuf, *end = o + j->len / sizeof(Obj);
    s->nb = s->nt = 0;
    s->top = -32768;
    int x0 = j->ci * 512 - WORLD_HALF, z0 = j->cj * 512 - WORLD_HALF, mark = sightClear(x0, z0, 512);
    for (; o < end; o++) {
        int x = o->x << 6, z = o->z << 6;
        if (mark >= 0 && sightCovers(mark, x0 + (x >> 5), z0 + (z >> 5))) continue;
        if (o->type <= OBJ_BUSH) {
            if (s->nt >= MAX_TREE) continue;
            int far = (560 + (o->var & 7) * 90 + o->h * 5) >> 4;
            Tree *t = &s->t[s->nt++];
            for (; t > s->t && t[-1].far < far; t--) *t = t[-1];
            t->x = x; t->z = z; t->type = o->type; t->h = o->h; t->var = o->var;
            t->y[0] = meshHeight(j->mesh[0], x, z, NULL, NULL) >> 7;
            t->y[1] = meshHeight(j->mesh[1], (x + (j->ci & 1) * 16384) >> 1, (z + (j->cj & 1) * 16384) >> 1, NULL, NULL) >> 7;
            t->far = far;
            continue;
        }
        int ang = o->rot << 6, cs = cosLerp(ang), sn = sinLerp(ang), v = o->var, h = o->h * 16, L = o->a, W = o->b;
        switch (o->type) {
        case OBJ_HOUSE: {
            int rise = W * 32 * 3 >> 3;                     // a pitch of about 37 degrees
            addBuilding(s, j, x, z, o->rot >> 4, cs, sn, L, W, h, rise > 200 ? 200 : rise, v & 7, v >> 3 & 3, h > 6 * 32 ? 2 : 1);
            break;
        }
        case OBJ_BARN: addBuilding(s, j, x, z, o->rot >> 4, cs, sn, L, W, h, CLAMP(W * 5, 32, 160), 8, 4 + (v & 1), 1); break;
        case OBJ_SHED: addBuilding(s, j, x, z, o->rot >> 4, cs, sn, L, W, h, CLAMP(W * 3, 16, 96), 9 + (v & 1), 6 + (v >> 1 & 1), 1); break;
        case OBJ_BLOCK: addBuilding(s, j, x, z, o->rot >> 4, cs, sn, L, W, h, 0, 11 + (v & 3), 8 + (v >> 2 & 1), CLAMP(h / 192, 1, 20)); break;
        case OBJ_CHURCH: {                                  // with a west tower: a village landmark from the air
            int off = (L * 16 + 80), spire = v & 64;
            addBuilding(s, j, x, z, o->rot >> 4, cs, sn, L, W, h, 200, 15, 1, 1);
            addBuilding(s, j, x - (off * cs >> 12), z - (off * sn >> 12), o->rot >> 4, cs, sn, 5, 5, 16 * 32, spire ? 9 * 32 : 0, 15, 1, 2);
            break;
        }
        }
    }
}

static void doJob(Job *j)
{
    j->ok = false;
    if (j->kind == K_REGION) { j->ok = readAt(j->ofs, j->dst, sizeof(Region)); return; }
    if (j->kind == K_OBJ) {
        if (j->len && !readAt(j->ofs, iobuf, j->len)) return;
        buildObjects(j);
        j->ok = true;
        return;
    }
    const u8 *p = fetch(j->key, j->ofs, j->len);
    if (!p) return;
    memcpy(j->pal, p, 32);
    p += 32;
    if (j->kind == K_L4) lztDecompress(p + 2, j->data, 2048);
    else lztDecompress(j->level == 4 ? p + 2 + (p[0] | p[1] << 8) : p, j->dst, 8192);
    j->ok = true;
}

#ifdef LITE
static bool readAhead(void) { return false; }
#else
static bool readAhead(void)                                 // one more tile along the flight path; false if all are here
{
    static s32 last[4];
    static u32 spent;
    static bool full;
    const s32 at[4] = {hereX >> 8, hereZ >> 8, aheadX >> 9, aheadZ >> 9};
    if (memcmp(at, last, sizeof at) || regionNews) { memcpy(last, at, sizeof at); spent = 0; full = regionNews = false; }
    if (full || spent > ringSize * 3 / 4) return false;     // nothing new until the aircraft has moved on
    static const u16 radius[4] = {1200, 2300, 4400, 8600};  // a little more than where each level starts to show
    static const u8 order[4] = {2, 1, 0, 3};
    for (int c = 0; c < 2; c++) {
        int x = c ? aheadX : hereX, z = c ? aheadZ : hereZ;
        for (int k = 0; k < 4; k++) {
            int L = order[k], sh = 9 + L, r = (radius[L] * reach) >> 8, up = 3 - L, m = (1 << up) - 1, n = REGIONS << up;
            int i0 = (x - r) >> sh, i1 = (x + r) >> sh, j0 = (z - r) >> sh, j1 = (z + r) >> sh;
            for (int v = j0 < 0 ? 0 : j0; v <= j1 && v < n; v++)
                for (int u = i0 < 0 ? 0 : i0; u <= i1 && u < n; u++) {
                    int id = (v >> up) * REGIONS + (u >> up), s = regMap[id];
                    if (s == 0xFF) continue;
                    int node = L == 3 ? NODE_L3 : L == 2 ? NODE_L2(u & m, v & m) : L == 1 ? NODE_L1(u & m, v & m) : NODE_L0(u & m, v & m);
                    u32 key = id * 85 + node, a = reg[s].ofs[node], b = reg[s].ofs[node + 1];
                    if (cached(key)) continue;
                    dbgAhead++;
                    spent += b - a;
                    return fetch(key, regOfs[id] + a, b - a) != NULL;
                }
        }
    }
    full = true;
    return false;
}
#endif

static volatile u8 halt;                                    // 1: the loader is to stand still, 2: it does
static int loaderMain(void *arg)
{
    (void)arg;
    while (1) {
        if (halt) { halt = 2; while (halt) cothread_yield_irq(IRQ_VBLANK); }
        Job *j = NULL;
        for (int i = 0; i < NJOB; i++) if (job[i].state == J_QUEUED && (!j || (s32)(job[i].seq - j->seq) < 0)) j = &job[i];
        if (j) { doJob(j); __asm__ volatile("" ::: "memory"); j->state = J_DONE; }
        else if (hurry || !readAhead()) cothread_yield_irq_or_signal(IRQ_VBLANK, SIG_WORK);
    }
    return 0;
}

// ---------------------------------------------------------------- start-up
bool worldInit(void)
{
#ifdef LITE
    pack = assetData("world.bin", NULL);
    const u32 *hdr = (const u32 *)pack;
    if (!pack || memcmp(hdr, "SHBW", 4) || hdr[1] != 2 || hdr[2] != REGIONS || hdr[7] != NREG) return false;
    l4mesh = (Mesh *)(pack + hdr[3]);
    l4ofs = (u32 *)(pack + hdr[4]);
    regOfs = (u32 *)(pack + hdr[5]);
    reg = (Region *)(pack + hdr[6]);
#else
    u32 hdr[6];
    fd = open("nitro:/world.bin", O_RDONLY);
    if (fd < 0 || !readAt(0, hdr, sizeof hdr) || memcmp(hdr, "SHBW", 4) || hdr[1] != 2 || hdr[2] != REGIONS)
        return false;
    l4mesh = malloc(400 * sizeof(Mesh));
    l4ofs = malloc(401 * 4);
    regOfs = malloc((REGIONS * REGIONS + 1) * 4);
    reg = memalign(32, NREG * sizeof(Region));
#endif
    job = memalign(32, NJOB * sizeof(Job));
    objs = memalign(32, OWIN * OWIN * sizeof(ObjSlot));
    iobuf = memalign(32, IOBUF);
    if (!l4mesh || !l4ofs || !regOfs || !reg || !job || !objs || !iobuf)
        return false;
#ifndef LITE
    if (!readAt(hdr[3], l4mesh, 400 * sizeof(Mesh)) || !readAt(hdr[4], l4ofs, 401 * 4) ||
        !readAt(hdr[5], regOfs, (REGIONS * REGIONS + 1) * 4))
        return false;
#endif
    u8 *ov = malloc(512 + 192 * 192);                       // the whole map at 853 m per pixel
    FILE *f = assetOpen("nitro:/gfx/overview.bin");
    if (!ov || !f || fread(ov, 1, 512 + 192 * 192, f) != 512 + 192 * 192) return false;
    assetClose(f);
    for (int j = 0; j < FARCOL; j++)
        for (int i = 0; i < FARCOL; i++) {
            int r = 0, g = 0, b = 0, n = 0, x = i * 192 / 80, y = j * 192 / 80;
            for (int v = y - 1; v <= y + 1; v++)
                for (int u = x - 1; u <= x + 1; u++)
                    if ((unsigned)u < 192 && (unsigned)v < 192) { u16 c = ((u16 *)ov)[ov[512 + v * 192 + u]]; r += c & 31; g += c >> 5 & 31; b += c >> 10 & 31; n++; }
            farCol[j * FARCOL + i] = RGB15(r / n, g / n, b / n);
        }
    free(ov);
    memset((void *)regMap, 0xFF, sizeof regMap);
    memset(nodeTex, 0xFF, sizeof nodeTex);
    memset(l4map, 0xFF, sizeof l4map);
#ifndef LITE
    memset(tagTab, 0xFF, sizeof tagTab);
#endif
    for (int i = 0; i < NREG; i++) regId[i] = -1;
    for (int i = 0; i < NTEX4; i++) l4id[i] = -1;
    for (int i = 0; i < NTEX; i++) texSlot[i].region = -1;
    for (int i = 0; i < NJOB; i++) job[i].state = J_FREE;
    for (int i = 0; i < OWIN * OWIN; i++) objs[i].id = -1;
    for (int i = 0; i < REGIONS * 8; i++) mod10[i] = i % OWIN;
#ifdef LITE
    const u32 *id = regOfs + REGIONS * REGIONS + 1;
    for (int i = 0; i < NREG; i++) regId[i] = id[i], regMap[id[i]] = i;
#endif
    return true;
}

bool worldStart(void)                                       // once everything else has its memory: the ring takes a share of the rest
{
#ifndef LITE
    for (ringSize = 4 << 20; ringSize >= 256 << 10; ringSize >>= 1) {
        void *volatile spare = malloc(ringSize + (56 << 10));       // leave some for files, the hangar and the C library (volatile: or the compiler does away with the whole test)
        if (!spare) continue;
        free(spare);
        ring = memalign(32, ringSize);
        if (ring) break;
    }
    if (!ring) return false;
    if (ringSize > 2 << 20) reach = 400;                    // (a DSi has memory for a much wider area)
    else if (ringSize < 1 << 20) reach = 200;
    ringHead = ringSize;                                    // so that no position counts as filled yet
#endif
    loader = cothread_create_priority(loaderMain, NULL, 8192, -1, COTHREAD_DETACHED);
    return loader > 0;
}

#ifdef LITE
void worldShare(bool lend) { (void)lend; }
#else
void worldShare(bool lend)
{
    static u32 whole;
    if (!whole) whole = ringSize;
    u32 want = lend && whole > 1 << 20 && whole <= 2 << 20 ? whole >> 1 : whole;    // (a DSi has plenty)
    if (want == ringSize) return;
    halt = 1;
    cothread_send_signal(SIG_WORK);
    while (halt != 2) cothread_yield_irq(IRQ_VBLANK);
    free(ring);
    while (!(ring = memalign(32, want))) want >>= 1;
    ringSize = ringHead = want;
    memset(tagTab, 0xFF, sizeof tagTab);
    halt = 0;
}
#endif

static bool loading;                                        // behind a loading screen
static void push(bool on) { if (on != hurry) { hurry = on; cothread_set_priority(loader, on ? 1 : -1); } }
void worldHurry(bool on) { loading = on; push(on); }
void worldRest(void) { cothread_yield(); }

// ---------------------------------------------------------------- lookups and requests
typedef struct { int prio; u8 kind; s16 slot, node; int id; } Req;
#define NREQ 6
static Req want[NREQ];                                      // the most urgent of this frame, sorted
static int nwant, unmet;                                    // unmet: requests that matter for the picture on show

static bool inHand(int kind, int id, int node)              // is the loader on it already?
{
    for (int i = 0; i < NJOB; i++) if (job[i].state != J_FREE && job[i].kind == kind && job[i].id == id && job[i].node == node) return true;
    return false;
}

static void ask(int kind, int slot, int node, int id, int prio)
{
    if (lacks(kind, slot, node, id)) return;
    if (prio < PRIO_IDLE) unmet++;
    int k = nwant < NREQ ? nwant : NREQ - 1;
    if (nwant == NREQ && want[k].prio <= prio) return;
    if (inHand(kind, id, node)) return;
    for (int i = 0; i < nwant; i++) if (want[i].kind == kind && want[i].id == id && want[i].node == node) {
        if (prio >= want[i].prio) return;
        for (; i + 1 < nwant; i++) want[i] = want[i + 1];
        k = --nwant;
        break;
    }
    if (nwant < NREQ) nwant++;
    for (; k > 0 && want[k - 1].prio > prio; k--) want[k] = want[k - 1];
    want[k] = (Req){prio, kind, slot, node, id};
}

int regionSlot(int ri, int rj, int dist)
{
    if ((unsigned)ri >= REGIONS || (unsigned)rj >= REGIONS) return -1;
    int id = rj * REGIONS + ri, s = regMap[id];
    if (s == 0xFF) { ask(K_REGION, 0, 0, id, -20000 + dist); return -1; }       // nothing can be drawn sharply without it
    regUsed[s] = g_frame;
    return s;
}

u16 farShade(int x, int z, int light) { return mulColour(farCol[((z + 8) >> 4) * FARCOL + ((x + 8) >> 4)], lightLut[light]); }
const Mesh *regionMesh(int slot, int node) { return &reg[slot].mesh[node]; }

int nodeTexture(int slot, int node)
{
    int t = nodeTex[slot][node];
    return t == 0xFF ? -1 : t;
}

int l4Texture(int idx)
{
    int t = l4map[idx];
    if (t == 0xFF) return -1;
    l4used[t] = g_frame;
    return t;
}

void requestTex(int slot, int node, int prio) { ask(K_TEX, slot, node, regId[slot], prio); }
void requestL4(int idx, int prio) { ask(K_L4, 0, 0, idx, prio); }

const ObjSlot *objectsAt(int ci, int cj)
{
    if ((unsigned)ci >= REGIONS * 8 || (unsigned)cj >= REGIONS * 8) return NULL;
    const ObjSlot *s = &objs[mod10[cj] * OWIN + mod10[ci]];
    return s->id == cj * REGIONS * 8 + ci ? s : NULL;
}

void worldAhead(float vx, float vz)
{
    s32 x = cam.mx + WORLD_HALF, z = cam.mz + WORLD_HALF;
    hereX = x; hereZ = z;
    aheadX = x + (s32)CLAMP(vx * 14, -3000, 3000); aheadZ = z + (s32)CLAMP(vz * 14, -3000, 3000);
}

static void wantObjects(void)                               // the window around the camera, leaning a little towards where it is going
{
    int x = cam.mx + WORLD_HALF, z = cam.mz + WORLD_HALF, lx = (aheadX - x) >> 3, lz = (aheadZ - z) >> 3;
    int i0 = ((x + lx + 256) >> 9) - OWIN / 2, j0 = ((z + lz + 256) >> 9) - OWIN / 2;
    for (int j = j0; j < j0 + OWIN; j++)
        for (int i = i0; i < i0 + OWIN; i++) {
            if ((unsigned)i >= REGIONS * 8 || (unsigned)j >= REGIONS * 8 || objectsAt(i, j)) continue;
            int r = regMap[(j >> 3) * REGIONS + (i >> 3)];
            if (r == 0xFF) continue;                        // the terrain asks for the region
            int dx = x < i * 512 ? i * 512 - x : x > i * 512 + 512 ? x - i * 512 - 512 : 0;
            int dz = z < j * 512 ? j * 512 - z : z > j * 512 + 512 ? z - j * 512 - 512 : 0, d = dx > dz ? dx : dz;
            ask(K_OBJ, r, 0, j * REGIONS * 8 + i, d >> 3);
        }
}

// ---------------------------------------------------------------- the game's side
static void dropTex(int t)
{
    if (texSlot[t].region >= 0 && nodeTex[texSlot[t].region][texSlot[t].node] == t) nodeTex[texSlot[t].region][texSlot[t].node] = 0xFF;
    texSlot[t].region = -1;
}

static int pickTex(int prio)                                // the picture we can best do without, or -1
{
    int best = -1;
    u32 bestAge = 0;
    for (int i = 0; i < NTEX; i++) {
        TexSlot *t = &texSlot[i];
        if (t->region < 0) return i;
        if (t->used + 1 >= g_frame) continue;               // on screen right now
        u32 age = g_frame - t->used;
        if (t->wanted + 1 >= g_frame) {                     // part of the current surroundings
            if (prio >= PRIO_IDLE) continue;                // reading ahead may not evict those
            age = age > 100000 ? 0 : age >> 8;
        }
        if (best < 0 || age > bestAge) best = i, bestAge = age;
    }
    return best;
}

static int pickL4(void)
{
    int best = -1;
    for (int i = 0; i < NTEX4; i++) {
        if (l4id[i] < 0) return i;
        if (l4used[i] + 1 < g_frame && (best < 0 || l4used[i] < l4used[best])) best = i;
    }
    return best;
}

static int pickRegion(void)
{
    int best = -1;
    for (int i = 0; i < NREG; i++) {
        bool busy = false;
        for (int k = 0; k < NJOB; k++) busy |= job[k].state != J_FREE && job[k].kind == K_REGION && job[k].slot == i;
        if (busy) continue;
        if (regId[i] < 0) return i;
        if (regUsed[i] + 2 < g_frame && (best < 0 || regUsed[i] < regUsed[best])) best = i;
    }
    return best;
}

static Job *freeJob(void)                                   // (the last one is kept for the moving map)
{
    for (int i = 0; i < NJOB - 1; i++) if (job[i].state == J_FREE) return &job[i];
    return NULL;
}

static void post(Job *j, int kind, int id, int prio)
{
    static u32 seq;
    j->kind = kind; j->id = id; j->prio = prio; j->seq = seq++; j->since = g_vblanks;
    __asm__ volatile("" ::: "memory");
    j->state = J_QUEUED;
}

static bool start(Job *j, const Req *r)
{
    j->node = r->node; j->level = 0; j->dst = j->data;
    switch (r->kind) {
    case K_REGION: {
        int s = pickRegion();
        if (s < 0) return false;
        if (regId[s] >= 0) {
            regMap[regId[s]] = 0xFF;
            for (int t = 0; t < NTEX; t++) if (texSlot[t].region == s) dropTex(t);
            memset(nodeTex[s], 0xFF, 85);
            regId[s] = -1;
        }
        j->slot = s; j->ofs = regOfs[r->id]; j->dst = (u8 *)&reg[s];
        break;
    }
    case K_TEX:
        if (regId[r->slot] != r->id || nodeTex[r->slot][r->node] != 0xFF || pickTex(r->prio) < 0) return false;    // may be a frame stale
        j->slot = r->slot; j->key = r->id * 85 + r->node;
        j->ofs = regOfs[r->id] + reg[r->slot].ofs[r->node]; j->len = reg[r->slot].ofs[r->node + 1] - reg[r->slot].ofs[r->node];
        break;
    case K_L4: {
        if (l4map[r->id] != 0xFF || pickL4() < 0) return false;
        u32 n = l4ofs[r->id + 1] - l4ofs[r->id];
        j->key = 1000000 + r->id; j->ofs = l4ofs[r->id]; j->len = n > 2560 ? 2560 : n;     // the small picture comes first and never needs more
        break;
    }
    case K_OBJ: {
        int ci = r->id % (REGIONS * 8), cj = r->id / (REGIONS * 8), q = (cj & 7) * 8 + (ci & 7), rid = (cj >> 3) * REGIONS + (ci >> 3), s = regMap[rid];
        if (s == 0xFF) return false;
        ObjSlot *o = &objs[(cj % OWIN) * OWIN + ci % OWIN];
        for (int i = 0; i < NJOB; i++) if (job[i].state != J_FREE && job[i].kind == K_OBJ && job[i].dst == (u8 *)o) return false;
        o->id = -1;
        j->ci = ci; j->cj = cj; j->dst = (u8 *)o;
        j->mesh[0] = &reg[s].mesh[q]; j->mesh[1] = &reg[s].mesh[NODE_L1((ci & 7) >> 1, (cj & 7) >> 1)];
        j->ofs = regOfs[rid] + sizeof(Region) + reg[s].obj[q] * sizeof(Obj); j->len = (reg[s].obj[q + 1] - reg[s].obj[q]) * sizeof(Obj);
        if (j->len > IOBUF) j->len = IOBUF;
        break;
    }
    }
    post(j, r->kind, r->id, r->prio);
    return true;
}

bool worldMapTile(int tag, int level, int ci, int cj, u8 *out)
{
    int n = (REGIONS * 8) >> level;
    Job *j = &job[NJOB - 1];
    if (j->state != J_FREE || (unsigned)ci >= (unsigned)n || (unsigned)cj >= (unsigned)n) return false;
    j->tag = tag; j->level = level; j->ci = ci; j->cj = cj; j->dst = out; j->node = 0;
    if (level == 4) {
        int id = cj * 20 + ci;
        j->ofs = l4ofs[id]; j->len = l4ofs[id + 1] - l4ofs[id]; j->key = 2000000 + id;
    } else {
        int sh = 3 - level, m = (1 << sh) - 1, id = (cj >> sh) * REGIONS + (ci >> sh), s = regMap[id];
#ifdef LITE
        if (s == 0xFF) { static const u16 plain[16] = {RGB15(9, 14, 8)}; memset(out, 0, 8192); mapTileDone(tag, level, ci, cj, plain, true); return true; }
#endif
        if (s == 0xFF) { ask(K_REGION, 0, 0, id, 0); return false; }        // (the header says where the picture is)
        regUsed[s] = g_frame;
        int node = level == 3 ? NODE_L3 : level == 2 ? NODE_L2(ci & m, cj & m) : level == 1 ? NODE_L1(ci & m, cj & m) : NODE_L0(ci & m, cj & m);
        j->ofs = regOfs[id] + reg[s].ofs[node]; j->len = reg[s].ofs[node + 1] - reg[s].ofs[node]; j->key = id * 85 + node;
    }
#ifdef LITE                                                 // nothing there: a plain tile (the large picture of level 4 comes second, and may be missing as well)
    if (!j->len || (level == 4 && j->len < 2560)) {
        static const u16 plain[16] = {RGB15(9, 14, 8)};
        memset(out, 0, 8192);
        mapTileDone(tag, level, ci, cj, plain, true);
        return true;
    }
#endif
    post(j, K_MAP, tag, 0);
    cothread_send_signal(SIG_WORK);
    return true;
}

static bool settled;
bool worldSettled(void) { return settled; }

void worldFrame(void)
{
    for (int i = 0; i < NJOB; i++) {
        Job *j = &job[i];
        if (j->state != J_DONE) continue;
        if (j->kind == K_REGION) {
            if (j->ok) { regId[j->slot] = j->id; regMap[j->id] = j->slot; regionNews = true; regUsed[j->slot] = g_frame; }
        } else if (j->kind == K_OBJ) {
            if (j->ok) ((ObjSlot *)j->dst)->id = j->id;
        } else if (j->kind == K_MAP) mapTileDone(j->tag, j->level, j->ci, j->cj, j->pal, j->ok);
        else if (j->ok) continue;                           // pictures wait for the vblank
        j->state = J_FREE;
    }
    wantObjects();
    bool any = false;
    for (int i = 0; i < nwant && freeJob(); i++) any |= start(freeJob(), &want[i]);
    if (any) cothread_send_signal(SIG_WORK);
    bool behind = loading;                                  // a busy picture can leave the loader without any time: then it goes first
    for (int i = 0; i < NJOB; i++) behind |= job[i].state == J_QUEUED && g_vblanks - job[i].since > 20;
    push(behind);
    settled = !unmet;
    for (int i = 0; i < NJOB - 1; i++) if (job[i].state != J_FREE && job[i].prio < PRIO_IDLE) settled = false;
    nwant = unmet = 0;                                      // the next picture asks afresh
}

void worldVBlank(bool hidden)
{
    int todo = 0;
    for (int i = 0; i < NJOB; i++) todo += job[i].state == J_DONE && (job[i].kind == K_TEX || job[i].kind == K_L4);
    // the 3D engine reads its textures again from line 214 on: leave them alone unless there is time
    if (!todo || (!hidden && (REG_VCOUNT < 192 || REG_VCOUNT > 205))) return;
    VRAM_A_CR = VRAM_B_CR = VRAM_C_CR = VRAM_D_CR = VRAM_ENABLE | VRAM_A_LCD;
    VRAM_F_CR = VRAM_ENABLE | VRAM_F_LCD;
    for (int i = 0; i < NJOB; i++) {
        Job *j = &job[i];
        if (j->state != J_DONE || (j->kind != K_TEX && j->kind != K_L4)) continue;
        if (!hidden && REG_VCOUNT > 208) break;             // the rest next time
        bool tex = j->kind == K_TEX;
        int s = tex ? regId[j->slot] == j->id && nodeTex[j->slot][j->node] == 0xFF ? pickTex(j->prio) : -1 : pickL4();
        j->state = J_FREE;
        if (s < 0) continue;                                // no longer needed
        u32 size = tex ? 8192 : 2048;
        u8 *dst = (u8 *)0x06800000 + (tex ? VRAM_TEX + s * 8192 : VRAM_L4 + s * 2048);
        u16 *pal = (u16 *)0x06890000 + ((tex ? PAL_TEX : PAL_L4) + s) * 16;
        DC_FlushRange(j->data, size);
        dmaCopyWords(3, j->data, dst, size);
        for (int k = 0; k < 16; k++) pal[k] = j->pal[k];
        if (tex) {
            dropTex(s);
            texSlot[s].region = j->slot;
            texSlot[s].node = j->node;
            texSlot[s].used = texSlot[s].wanted = g_frame;  // safe from eviction until it has been drawn once
            nodeTex[j->slot][j->node] = s;
        } else {
            if (l4id[s] >= 0 && l4map[l4id[s]] == s) l4map[l4id[s]] = 0xFF;
            l4id[s] = j->id;
            l4map[j->id] = s;
            l4used[s] = g_frame;
        }
    }
    VRAM_A_CR = VRAM_ENABLE | VRAM_A_TEXTURE_SLOT0;
    VRAM_B_CR = VRAM_ENABLE | VRAM_B_TEXTURE_SLOT1;
    VRAM_C_CR = VRAM_ENABLE | VRAM_C_TEXTURE_SLOT2;
    VRAM_D_CR = VRAM_ENABLE | VRAM_D_TEXTURE_SLOT3;
    VRAM_F_CR = VRAM_ENABLE | VRAM_F_TEX_PALETTE_SLOT0;
}

// ---------------------------------------------------------------- queries
float groundHeight(float x, float z, vec3 *n)
{
    float lim = WORLD_HALF - 1.0f;
    x = CLAMP(x, -lim, lim) + WORLD_HALF;
    z = CLAMP(z, -lim, lim) + WORLD_HALF;
    int ix = (int)x, iz = (int)z;
    int s = regMap[(iz >> 12) * REGIONS + (ix >> 12)];
    int gx, gz, shift;
    s32 h;
    if (s != 0xFF) {
        const Mesh *m = &reg[s].mesh[NODE_L0((ix >> 9) & 7, (iz >> 9) & 7)];
        s32 u = (s32)((x - (ix & ~511)) * 32.0f), v = (s32)((z - (iz & ~511)) * 32.0f);
        h = meshHeight(m, u, v, &gx, &gz);
        shift = 0;
    } else {
        const Mesh *m = &l4mesh[(iz >> 13) * 20 + (ix >> 13)];
        s32 u = (s32)((x - (ix & ~8191)) * 2.0f), v = (s32)((z - (iz & ~8191)) * 2.0f);
        h = meshHeight(m, u, v, &gx, &gz);
        shift = 4;
    }
    if (n) {
        float k = 1.0f / (32.0f * (128 << shift));
        n->x = -gx * k; n->y = 1.0f; n->z = -gz * k;
        float l = n->x * n->x + n->z * n->z;
        l = 1.0f - 0.5f * l + 0.375f * l * l;               // 1/sqrt(1+l) series; slopes are gentle
        n->x *= l; n->y = l; n->z *= l;
    }
    return FX2F(h);
}
