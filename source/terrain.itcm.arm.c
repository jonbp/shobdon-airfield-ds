// Quadtree terrain: chooses chunk levels by distance, culls, and feeds the geometry engine.
#include <string.h>
#include "terrain.h"
#include "textures.h"
#include "world.h"

typedef struct { const Mesh *m; s16 ci, cj, slot; u8 L, node, vis; u16 dist; } Leaf;
#define MAX_LEAF 220
static Leaf leaf[MAX_LEAF];
static int nleaf;
int lodScale = 256, statLeaves, statVisible, statNoTex, statNoTexNear;     // how many chunks lack a picture, and the nearest (m)

// Level of the leaf covering each L0 chunk around the camera, for skirt decisions.
#define LM 96
static u8 lmap[LM][LM];
static int lmx, lmz;                    // L0 chunk coordinate of lmap[0][0]

static s32 planeX, planeXs, planeY, planeYs;    // frustum side planes (cos/sin of half angles)

static bool visible(s32 cx, s32 cy, s32 cz, s32 rad)
{
    cx -= cam.mx; cy -= cam.my; cz -= cam.mz;
    s32 d = -(cx * (cam.b[0] >> 2) + cy * (cam.b[1] >> 2) + cz * (cam.b[2] >> 2)) >> 10;
    if (d < -rad) return false;
    s32 x = (cx * (cam.r[0] >> 2) + cy * (cam.r[1] >> 2) + cz * (cam.r[2] >> 2)) >> 10;
    if (x < 0) x = -x;
    if (((x * planeX - d * planeXs) >> 12) > rad) return false;
    s32 y = (cx * (cam.u[0] >> 2) + cy * (cam.u[1] >> 2) + cz * (cam.u[2] >> 2)) >> 10;
    if (y < 0) y = -y;
    return ((y * planeY - d * planeYs) >> 12) <= rad;
}

static void addLeaf(int L, int ci, int cj, int slot, int node, const Mesh *m, int dist)
{
    if (nleaf >= MAX_LEAF) return;
    Leaf *f = &leaf[nleaf++];
    int S = CHUNK_M << L;
    f->m = m; f->ci = ci; f->cj = cj; f->slot = slot; f->L = L; f->node = node;
    f->dist = dist > 65535 ? 65535 : dist;
    int lo = m->hmin >> 5, hi = m->hmax >> 5;
    f->vis = visible(ci * S - WORLD_HALF + S / 2, (lo + hi) >> 1, cj * S - WORLD_HALF + S / 2,
                     ((S * 181) >> 8) + ((hi - lo) >> 1));
    int n = 1 << L, x = (ci << L) - lmx, z = (cj << L) - lmz;
    for (int j = z < 0 ? 0 : z; j < z + n && j < LM; j++)
        for (int i = x < 0 ? 0 : x; i < x + n && i < LM; i++) lmap[j][i] = L;
}

static void visit(int L, int ci, int cj, int slot)
{
    int S = CHUNK_M << L, x0 = ci * S - WORLD_HALF, z0 = cj * S - WORLD_HALF;
    int dx = cam.mx < x0 ? x0 - cam.mx : cam.mx > x0 + S ? cam.mx - x0 - S : 0;
    int dz = cam.mz < z0 ? z0 - cam.mz : cam.mz > z0 + S ? cam.mz - z0 - S : 0;
    const Mesh *m;
    int node = 0;
    if (L == 4) m = &l4mesh[cj * 20 + ci];
    else {
        int sh = 3 - L, k = (1 << sh) - 1;
        node = L == 3 ? NODE_L3 : L == 2 ? NODE_L2(ci & k, cj & k) : L == 1 ? NODE_L1(ci & k, cj & k) : NODE_L0(ci & k, cj & k);
        m = regionMesh(slot, node);
    }
    int dy = cam.my - (m->hmax >> 5);
    int d = dx > dz ? dx + (dz * 3 >> 3) : dz + (dx * 3 >> 3);
    if (dy > 0) d = d > dy ? d + (dy * 3 >> 3) : dy + (d * 3 >> 3);
    if (L > 0) {
        int lim = (S * lodScale) >> 8;
        if ((m->flags & 1) && lim < 4200) lim = L == 1 ? 3000 : 4200;
        if (d < lim) {
            if (L == 4) {
                int s[4];
                bool ok = true;
                for (int q = 0; q < 4; q++) ok &= (s[q] = regionSlot(ci * 2 + (q & 1), cj * 2 + (q >> 1), d >> 3)) >= 0;
                if (ok) {
                    for (int q = 0; q < 4; q++) visit(3, ci * 2 + (q & 1), cj * 2 + (q >> 1), s[q]);
                    return;
                }
            } else {
                for (int q = 0; q < 4; q++) visit(L - 1, ci * 2 + (q & 1), cj * 2 + (q >> 1), slot);
                return;
            }
        }
    }
    addLeaf(L, ci, cj, slot, node, m, d);
}

static inline int levelAt(int i, int j)
{
    i -= lmx; j -= lmz;
    return ((unsigned)i < LM && (unsigned)j < LM) ? lmap[j][i] : 4;
}

static inline void vtx(const Mesh *m, int k, int L, u32 tc, int drop)
{
    int i = k % 5, j = k / 5;
    GFX_COLOR = lightLut[m->light[k]];
    GFX_TEX_COORD = tc;
    GFX_VERTEX16 = (u16)(i << 12) | (u32)((m->h[k] >> L) - drop) << 16;
    GFX_VERTEX16 = j << 12;
}

static void drawLeaf(Leaf *f, bool draw)
{
    const Mesh *m = f->m;
    int L = f->L, S = CHUNK_M << L;

    // --- texture: own chunk if resident, otherwise the nearest resident ancestor
    int up = 0, t = -1, u0 = 0, v0 = 0, step = 512;
    u32 fmt = 0, pal = 0;
    if (L < 4) {
        int ci = f->ci, cj = f->cj;
        for (int l = L; l < 4; l++, up++) {
            int sh = 3 - l, k = (1 << sh) - 1, i = f->ci >> up, j = f->cj >> up;
            int node = l == 3 ? NODE_L3 : l == 2 ? NODE_L2(i & k, j & k) : l == 1 ? NODE_L1(i & k, j & k) : NODE_L0(i & k, j & k);
            t = nodeTexture(f->slot, node);
            if (t >= 0) break;
        }
        if (t >= 0) {
            texSlot[t].used = g_frame;
            fmt = TEXFMT(VRAM_TEX + t * 8192, 128, 128);
            pal = (PAL_TEX + t) * 2;
            int k = (1 << up) - 1;
            step = 512 >> up;
            u0 = (ci & k) * (2048 >> up);
            v0 = (cj & k) * (2048 >> up);
        }
        if (up) requestTex(f->slot, f->node, (f->dist >> 3) >> L);
    }
    if (t < 0) {
        int sh = 4 - L, k = (1 << sh) - 1, i = f->ci >> sh, j = f->cj >> sh;
        t = l4Texture(j * 20 + i);
        if (t < 0) {                                        // no picture yet: shade it with colours from the whole-map overview
            if (draw) { statNoTex++; if (f->dist < statNoTexNear) statNoTexNear = f->dist; }       // (those out of view harm nobody)
            requestL4(j * 20 + i, draw ? f->dist >> 5 : PRIO_IDLE - 1);     // before any reading ahead, or it might never get its turn
            step = 0;
        } else {
            fmt = TEXFMT(VRAM_L4 + t * 2048, 64, 64);
            pal = (PAL_L4 + t) * 2;
            step = 256 >> sh;
            u0 = (f->ci & k) * (1024 >> sh);
            v0 = (f->cj & k) * (1024 >> sh);
        }
    }
    if (!draw) return;
    GFX_TEX_FORMAT = fmt;
    GFX_PAL_FORMAT = pal;

    MATRIX_PUSH = 0;
    MATRIX_TRANSLATE = ((f->ci * S - WORLD_HALF) * 256) - (cam.pos.x >> 4);
    MATRIX_TRANSLATE = -(cam.pos.y >> 4);
    MATRIX_TRANSLATE = ((f->cj * S - WORLD_HALF) * 256) - (cam.pos.z >> 4);
    s32 sc = inttof32(8 << L);
    MATRIX_SCALE = sc; MATRIX_SCALE = sc; MATRIX_SCALE = sc;

    for (int j = 0; j < 4; j++) {
        GFX_BEGIN = GL_TRIANGLE_STRIP;
        u32 va = (u32)(v0 + j * step) << 16, vb = (u32)(v0 + (j + 1) * step) << 16;
        const s16 *h = &m->h[j * 5];
        const u8 *li = &m->light[j * 5];
        for (int i = 0; i < 5; i++) {
            u32 u = u0 + i * step;
            GFX_COLOR = t < 0 ? farShade((f->ci * 4 + i) << L, (f->cj * 4 + j) << L, li[i]) : lightLut[li[i]];
            GFX_TEX_COORD = u | va;
            GFX_VERTEX16 = (i << 12) | (u32)(h[i] >> L) << 16;
            GFX_VERTEX16 = j << 12;
            GFX_COLOR = t < 0 ? farShade((f->ci * 4 + i) << L, (f->cj * 4 + j + 1) << L, li[i + 5]) : lightLut[li[i + 5]];
            GFX_TEX_COORD = u | vb;
            GFX_VERTEX16 = (i << 12) | (u32)(h[i + 5] >> L) << 16;
            GFX_VERTEX16 = (j + 1) << 12;
        }
    }
    polyCount += 32;

    // --- skirts where the neighbour is drawn at another level
    int bi = f->ci << L, bj = f->cj << L, n = 1 << L;
    static const s8 edge[4][3] = {{0, 1, 0}, {24, -1, 0}, {20, -5, 0}, {4, 5, 0}};  // N, S, W, E start/step
    for (int e = 0; e < 4; e++) {
        int nl = e == 0 ? levelAt(bi, bj - 1) : e == 1 ? levelAt(bi, bj + n) : e == 2 ? levelAt(bi - 1, bj) : levelAt(bi + n, bj);
        if (nl == L || t < 0) continue;
        int drop = nl > L + 1 ? 2240 : 560;                 // a big jump in detail (just after a teleport) leaves bigger gaps
        GFX_BEGIN = GL_QUAD_STRIP;
        for (int q = 0; q < 5; q++) {
            int k = edge[e][0] + edge[e][1] * q;
            u32 tc = (u32)(u0 + (k % 5) * step) | (u32)(v0 + (k / 5) * step) << 16;
            vtx(m, k, L, tc, drop);                         // bottom first: the skirt must face outwards or it is culled
            vtx(m, k, L, tc, 0);
        }
        polyCount += 4;
    }
    MATRIX_POP = 1;
}

static void terrain(bool draw)
{
    nleaf = 0;
    // half-angle planes: tan(h/2) = 0.70, tan(v/2) = 0.525 scaled by zoom
    s32 tx = (2867 * 4096) / cam.fovScale, ty = (2150 * 4096) / cam.fovScale;
    s32 l = sqrtf32(4096 + mulf32(tx, tx));
    planeX = divf32(4096, l); planeXs = divf32(tx, l);
    l = sqrtf32(4096 + mulf32(ty, ty));
    planeY = divf32(4096, l); planeYs = divf32(ty, l);

    int ci = (cam.mx + WORLD_HALF) >> 13, cj = (cam.mz + WORLD_HALF) >> 13;
    lmx = (ci - 2) * 16 - 8; lmz = (cj - 2) * 16 - 8;
    memset(lmap, 4, sizeof lmap);
    for (int j = cj - 2; j <= cj + 2; j++)
        for (int i = ci - 2; i <= ci + 2; i++)
            if ((unsigned)i < 20 && (unsigned)j < 20) visit(4, i, j, -1);

    if (draw) glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(1));
    statLeaves = nleaf; statVisible = statNoTex = 0; statNoTexNear = 1 << 30;
    for (int i = 0; i < nleaf; i++) {
        Leaf *f = &leaf[i];
        if (f->vis) { drawLeaf(f, draw); statVisible++; }
        else if (f->L < 4) {                                // keep the surroundings warm
            int t = nodeTexture(f->slot, f->node);
            if (t >= 0) texSlot[t].wanted = g_frame;
            else {
                requestTex(f->slot, f->node, 4096 + ((f->dist >> 3) >> f->L));
                int sh = 4 - f->L, id = (f->cj >> sh) * 20 + (f->ci >> sh);     // and a coarse picture to fall back on
                if (l4Texture(id) < 0) requestL4(id, 20000 + f->dist);
            }
        } else if (l4Texture(f->cj * 20 + f->ci) < 0) requestL4(f->cj * 20 + f->ci, 20000 + f->dist);
    }
}

void terrainDraw(void) { terrain(true); }
void terrainPlan(void) { terrain(false); }

// ---------------------------------------------------------------- trees and buildings
static u32 curTex;
static inline void setTex(int id)
{
    if (curTex != id) {
        curTex = id;
        GFX_TEX_FORMAT = texInfo[id].fmt;
        GFX_PAL_FORMAT = texInfo[id].pal;
    }
}
void objReset(void) { curTex = 0xFFFF; }
void setObjTex(int id) { setTex(id); }
#define V16(x, y, z) do { GFX_VERTEX16 = (u16)(x) | (u32)(y) << 16; GFX_VERTEX16 = (u16)(z); } while (0)
#define TC(u, v) (GFX_TEX_COORD = (u32)(u) << 4 | (u32)(v) << 20)


int objRange = 256, statObj, statTree, statTry;                                // share of their full distance at which buildings and trees appear
static bool objCut;
#define FULL (GFX_POLYGON_RAM_USAGE > 1970 || GFX_VERTEX_RAM_USAGE > 5900)

void terrainBudget(int total, int obj)                      // once per frame, with the microseconds the frame and its objects took
{
    static int slow;                                        // some pictures need two refreshes even without objects
    bool under = GFX_CONTROL & (BIT(12) | BIT(13));         // the picture tore for want of time, or its lists overflowed
    if (under) GFX_CONTROL = GFX_CONTROL;                   // (writing the bits back clears them)
    int rest = total - obj;
    slow = rest > 14300 ? slow + 1 : rest < 12800 ? slow - 2 : slow;
    slow = CLAMP(slow, 0, 60);
    int spare = (slow > 30 ? 30500 : 15300) - total, n = GFX_POLYGON_RAM_USAGE;
    int d = under ? -10 : spare < 0 ? -1 + spare / 300 : objCut ? -5 : n > 1880 ? -2 : n < 1750 && spare > 700 ? 1 : 0;
    objRange = CLAMP(objRange + CLAMP(d, -12, 1), 90, 256);
}

// One building, y at its foot.  Only the walls that face the camera are sent; the roofs are left to the hardware.
static void building(const Bld *b, int y, int grow, bool plain, int lx, int lz)
{
    int x = b->x, z = b->z, ax = b->ax, az = b->az, bx = b->bx, bz = b->bz;
    int cx[4] = {x - ax - bx, x + ax - bx, x + ax + bx, x - ax + bx};
    int cz[4] = {z - az - bz, z + az - bz, z + az + bz, z - az + bz};
    int y0 = y - b->sink, y1 = y + (b->eave * grow >> 8), y2 = y + (b->ridge * grow >> 8);
    int da = lx * ax + lz * az, db = lx * bx + lz * bz, aa = ax * ax + az * az, bb = bx * bx + bz * bz;
    const WallCol *w = &wallCol[b->wall];
    int face = (db > bb) | (-da > aa) << 1 | (-db > bb) << 2 | (da > aa) << 3;      // -b, +a, +b, -a
    static const u8 turn[4] = {24, 0, 8, 16};
    if (face) {
        setTex(plain ? TEX_NONE : w->tex);
        GFX_BEGIN = GL_QUADS;
        for (int s = 0; s < 4; s++) {
            if (!(face >> s & 1)) continue;
            int e = (s + 1) & 3, sh = dirShade[(b->ori + turn[s]) & 31];
            GFX_COLOR = plain ? w->plain[sh] : w->lit[sh];
            if (plain) { V16(cx[s], y1, cz[s]); V16(cx[e], y1, cz[e]); V16(cx[e], y0, cz[e]); V16(cx[s], y0, cz[s]); }
            else {
                int u = (s & 1 ? b->vs : b->us) * 32;
                TC(u, 0); V16(cx[s], y1, cz[s]);
                TC(0, 0); V16(cx[e], y1, cz[e]);
                TC(0, b->vbase); V16(cx[e], y0, cz[e]);
                TC(u, b->vbase); V16(cx[s], y0, cz[s]);
            }
        }
    }
    const RoofCol *r = &roofCol[b->roof];
    if (r->tex == TEX_NONE) plain = true;
    const u16 *rc = plain ? r->plain : r->lit;
    int lit = dirShade[(b->ori + 8) & 31] > 1, rx0 = x - ax, rz0 = z - az, rx1 = x + ax, rz1 = z + az;
    setTex(plain ? TEX_NONE : r->tex);
    GFX_BEGIN = GL_QUADS;
    int u = b->us * 32;
    if (plain) {
        GFX_COLOR = rc[y2 <= y1 || lit];
        V16(cx[3], y1, cz[3]); V16(cx[2], y1, cz[2]);
        if (y2 <= y1) { V16(cx[1], y1, cz[1]); V16(cx[0], y1, cz[0]); return; }
        V16(rx1, y2, rz1); V16(rx0, y2, rz0);
        GFX_COLOR = rc[!lit];
        V16(cx[1], y1, cz[1]); V16(cx[0], y1, cz[0]); V16(rx0, y2, rz0); V16(rx1, y2, rz1);
    } else if (y2 <= y1) {
        GFX_COLOR = rc[1];
        TC(0, 32); V16(cx[3], y1, cz[3]); TC(u, 32); V16(cx[2], y1, cz[2]); TC(u, 0); V16(cx[1], y1, cz[1]); TC(0, 0); V16(cx[0], y1, cz[0]);
        return;
    } else {
    GFX_COLOR = rc[lit];
    TC(0, 32); V16(cx[3], y1, cz[3]); TC(u, 32); V16(cx[2], y1, cz[2]); TC(u, 0); V16(rx1, y2, rz1); TC(0, 0); V16(rx0, y2, rz0);
    GFX_COLOR = rc[!lit];
    TC(0, 32); V16(cx[1], y1, cz[1]); TC(u, 32); V16(cx[0], y1, cz[0]); TC(u, 0); V16(rx0, y2, rz0); TC(0, 0); V16(rx1, y2, rz1);
    }
    if (!(face & 10)) return;
    int e = face >> 1 & 1, p = e ? 2 : 0, q = e ? 1 : 3;     // the gable on the end that shows
    setTex(TEX_NONE);
    GFX_BEGIN = GL_TRIANGLES;
    GFX_COLOR = w->plain[dirShade[(b->ori + (e ? 0 : 16)) & 31]];
    V16(cx[p], y1, cz[p]); V16(cx[q], y1, cz[q]);
    if (e) V16(rx1, y2, rz1); else V16(rx0, y2, rz0);
}

void terrainObjects(void)
{
    // Billboards rotate about the vertical axis only, so trees stay upright when the aircraft banks.
    int rx = -cam.b[2], rz = cam.b[0];                      // horizontal right = up x back
    int l = sqrtf32(mulf32(rx, rx) + mulf32(rz, rz));
    if (l < 200) { rx = cam.r[0]; rz = cam.r[2]; l = sqrtf32(mulf32(rx, rx) + mulf32(rz, rz)); if (!l) l = 1; }
    rx = -divf32(rx, l); rz = -divf32(rz, l);

    // the chunks in view, nearest first, so that whatever has to be left out is far away
    static struct { const ObjSlot *s; s16 ci, cj; int d, L; } near[48];
    int n = 0, i0 = (cam.mx + WORLD_HALF) >> 9, j0 = (cam.mz + WORLD_HALF) >> 9;
    for (int j = j0 - 5; j <= j0 + 5; j++)
        for (int i = i0 - 5; i <= i0 + 5; i++) {
            const ObjSlot *s = objectsAt(i, j);
            int L = levelAt(i, j);
            if (!s || L > 1 || !(s->nb | s->nt)) continue;
            int x0 = i * CHUNK_M - WORLD_HALF, z0 = j * CHUNK_M - WORLD_HALF;
            int dx = cam.mx < x0 ? x0 - cam.mx : cam.mx > x0 + CHUNK_M ? cam.mx - x0 - CHUNK_M : 0;
            int dz = cam.mz < z0 ? z0 - cam.mz : cam.mz > z0 + CHUNK_M ? cam.mz - z0 - CHUNK_M : 0;
            int d = dx > dz ? dx + (dz * 3 >> 3) : dz + (dx * 3 >> 3), k = n;
            if (d > 2300 * objRange >> 8 || !visible(x0 + CHUNK_M / 2, (s->top >> 5) - 60, z0 + CHUNK_M / 2, 430)) continue;
            if (n == 48) { if (near[47].d <= d) continue; k = 47; } else n++;
            for (; k > 0 && near[k - 1].d > d; k--) near[k] = near[k - 1];
            near[k].s = s; near[k].ci = i; near[k].cj = j; near[k].d = d; near[k].L = L;
        }

    curTex = 0xFFFF;
    objCut = false;
    statObj = statTree = statTry = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_ID(2));
    for (int c = 0; c < n && !objCut; c++) {
        const ObjSlot *s = near[c].s;
        int L = near[c].L, x0 = near[c].ci * CHUNK_M - WORLD_HALF, z0 = near[c].cj * CHUNK_M - WORLD_HALF;
        MATRIX_PUSH = 0;
        MATRIX_TRANSLATE = x0 * 256 - (cam.pos.x >> 4); MATRIX_TRANSLATE = -(cam.pos.y >> 4); MATRIX_TRANSLATE = z0 * 256 - (cam.pos.z >> 4);
        MATRIX_SCALE = inttof32(8); MATRIX_SCALE = inttof32(8); MATRIX_SCALE = inttof32(8);
        int cxu = (cam.pos.x >> 7) - x0 * 32, czu = (cam.pos.z >> 7) - z0 * 32, cyu = cam.pos.y >> 7;     // camera in chunk units (32/m)
        for (int k = 0; k < s->nb; k++) {
            const Bld *b = &s->b[k];
            if (b->far * objRange >> 4 <= near[c].d) break; // nor do the rest reach this far
            statTry++;
            int lx = b->x - cxu, lz = b->z - czu, px = lx < 0 ? -lx : lx, pz = lz < 0 ? -lz : lz;
            int dist = (px > pz ? px + (pz * 3 >> 3) : pz + (px * 3 >> 3)) >> 5, far = b->far * objRange >> 4;
            if (dist >= far) continue;
            int r = (b->ax < 0 ? -b->ax : b->ax) + (b->az < 0 ? -b->az : b->az) + (b->bx < 0 ? -b->bx : b->bx) + (b->bz < 0 ? -b->bz : b->bz) + b->ridge;
            int ly = b->y[L] - cyu, depth = -((lx * cam.b[0] + ly * cam.b[1] + lz * cam.b[2]) >> 12), side = (lx * cam.r[0] + ly * cam.r[1] + lz * cam.r[2]) >> 12;
            if (depth < -r || (((side < 0 ? -side : side) * planeX - depth * planeXs) >> 12) > r) continue;
            int left = far - dist, edge = far >> 3, grow = left >= edge ? 256 : (left << 8) / edge;      // rises out of the ground as it comes into range
            building(b, b->y[L], grow, dist > 330, lx, lz);
            statObj++;
            if (!(k & 7) && FULL) { objCut = true; break; }
        }
        GFX_BEGIN = GL_QUADS;
        for (int k = 0; k < s->nt && !objCut; k++) {
            const Tree *t = &s->t[k];
            if (t->far * objRange >> 4 <= near[c].d) break;
            int lx = t->x - cxu, lz = t->z - czu, px = lx < 0 ? -lx : lx, pz = lz < 0 ? -lz : lz;
            int dist = (px > pz ? px + (pz * 3 >> 3) : pz + (px * 3 >> 3)) >> 5, far = t->far * objRange >> 4;
            if (dist >= far) continue;
            int ly = t->y[L] - cyu, depth = -((lx * cam.b[0] + ly * cam.b[1] + lz * cam.b[2]) >> 12), side = (lx * cam.r[0] + ly * cam.r[1] + lz * cam.r[2]) >> 12;
            if (depth < -640 || (((side < 0 ? -side : side) * planeX - depth * planeXs) >> 12) > 640) continue;
            int left = far - dist, edge = far >> 3, h = t->h << 3;
            if (left < edge) h = h * left / edge;
            int w = t->type == OBJ_CONIFER ? h * 5 >> 4 : t->type == OBJ_BUSH ? h * 3 >> 2 : h * 7 >> 4;
            int wx = (rx * w) >> 12, wz = (rz * w) >> 12, y = t->y[L];
            int id = t->type == OBJ_BROAD ? TEX_TREE_BROAD : t->type == OBJ_CONIFER ? TEX_TREE_CONIFER : TEX_BUSH;
            int tw = texInfo[id].w, th = texInfo[id].h;
            setTex(id);
            GFX_COLOR = leafCol[t->var & 3];
            TC(0, 0); V16(t->x - wx, y + h, t->z - wz);
            TC(0, th); V16(t->x - wx, y - 8, t->z - wz);
            TC(tw, th); V16(t->x + wx, y - 8, t->z + wz);
            TC(tw, 0); V16(t->x + wx, y + h, t->z + wz);
            statTree++;
            if (!(k & 15) && FULL) objCut = true;
        }
        MATRIX_POP = 1;
    }
}
