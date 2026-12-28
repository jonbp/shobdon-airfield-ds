// Touch-screen instruments and moving map.
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "combat.h"
#include "traffic.h"
#include "game.h"
#include "mp.h"
#include "photo.h"
#include "panel.h"
#include "season.h"
#include "ui.h"
#include "world.h"

static u8 *cell;                                        // composed backgrounds, 8 x 64x64
static u16 aiOver[288], diOver[192];                    // attitude and heading overlays: offset, and the colour in the top four bits.  (245 and 146 are in use)
static int aiCount, diCount;
static int overlay(const u8 *face, u16 *to, int max) { int n = 0; for (int i = 0; i < 4096 && n < max; i++) if (face[i]) to[n++] = i | face[i] << 12; return n; }
static void lay(const u16 *o, int n);
static u8 row[64 * 64] ALIGN(4);
static u8 *clean;                                       // the panel without needles or lettering, kept so the map can close instantly
static u16 cleanPal[224];
static int cleanAsi = -1;                               // which set of dials it holds
static u32 keyState;                                    // what the keys show at the moment
static int lit, litT;                                   // key being acknowledged, and for how many more frames
#define MSLOT 14                                        // moving map: 14 tiles of 128 x 128 with 16 colours each
static u8 *mtile;
static struct { s16 ci, cj; u8 lvl; bool busy; u32 used; } mt[MSLOT];
static u16 mpal[MSLOT][16];
static bool mapOn;
enum { F_ASI120, F_ASI200, F_ASI400, F_ASI800, F_ALT, F_VSI, F_RPM, F_G, F_AI, F_DI, F_TC, F_VSI6, F_N1, NFACE };

static bool loadFace(FILE *f, int n, u8 *to) { return f && !fseek(f, n * 4096, SEEK_SET) && fread(to, 1, 4096, f) == 4096; }
bool panelInit(void)
{
    u8 *face = malloc(4096);                            // one at a time: the faces stay on the card
    cell = memalign(32, 8 * 4096);
    clean = memalign(32, 256 * 192);
    FILE *f = fopen("nitro:/gfx/gauges.bin", "rb");
    if (!face || !cell || !clean || !f) return false;
    bool ok = loadFace(f, F_AI, face);
    aiCount = overlay(face, aiOver, 288);
    ok = ok && loadFace(f, F_DI, face);
    diCount = overlay(face, diOver, 192);
    fclose(f);
    free(face);
    mtile = memalign(32, MSLOT * 8192);
    for (int i = 0; i < MSLOT; i++) mt[i].lvl = 0xFF;
    return ok && mtile;
}

static void lay(const u16 *o, int n) { for (; n--; o++) row[*o & 4095] = *o >> 12; }
static inline void px(int x, int y, int c) { if ((unsigned)x < 64 && (unsigned)y < 64) row[y * 64 + x] = c; }

static void needle(int angle, int len, int tail, int c)    // angle: 32768 = full circle, clockwise from 12 o'clock
{
    int s = sinLerp(angle), k = cosLerp(angle);
    int ox = (k < 0 ? -k : k) > 2896 ? 1 : 0, oy = !ox;
    for (int r = -tail; r <= len; r++) {
        int x = 32 + ((s * r + 2048) >> 12), y = 32 - ((k * r + 2048) >> 12);
        px(x, y, c);
        if (r < len - 5) px(x + ox, y + oy, c);
    }
}

static void put(int g)
{
    u32 *d = (u32 *)(0x06200000 + (g >> 2) * 64 * 256 + (g & 3) * 64), *s = (u32 *)row;
    for (int j = 0; j < 64; j++, d += 64 - 16) for (int i = 0; i < 16; i++) *d++ = *s++;
}

#define ANG(deg) ((int)((deg) * (32768.0f / 360.0f)))

ARM_CODE static void drawAttitude(const Flight *f)
{
    memcpy(row, cell + 4096, 4096);
    float b = flightBank(f), p = flightPitch(f);
    int cb = (int)(fCos(b) * 4096), sb = (int)(fSin(b) * 4096), off = (int)(CLAMP(p * 45.0f, -24, 24) * 4096);
    for (int y = -28, w = 0; y <= 28; y++) {
        while (w * w + y * y <= 806) w++;                   // half-width of the disc on this line
        while (w * w + y * y > 806) w--;
        u8 *o = row + (y + 32) * 64 + 32 - w;
        int d = -y * cb - w * sb + off;                     // height above the horizon line in the instrument
        for (int n = 2 * w + 1; n > 0; n--, d += sb) *o++ = d > 2600 ? K_SKY : d < -2600 ? K_GROUND : K_LINE;
    }
    for (int i = -1; i <= 1; i += 2) {                      // 10-degree pitch bars
        int q = off + i * 7 * 4096 + i * 3400;
        for (int x = -6; x <= 6; x++) {
            int xx = (x * cb - (q >> 12) * sb * -1) >> 12, yy = (x * sb + (q >> 12) * cb) >> 12;
            if (xx * xx + yy * yy < 520) px(32 + xx, 32 + yy, K_LINE);
        }
    }
    lay(aiOver, aiCount);
    put(1);
}

static void tiny(int cx, int cy, char ch)                   // 3x5 letters for the compass rose
{
    static const struct { char c; u16 b; } g[] = {{'N', 0x5FFD}, {'E', 0x79E7}, {'S', 0x79CF}, {'W', 0x5BFD}, {'3', 0x79EF}, {'6', 0x7BC9}};
    static const u8 pat[][5] = {{5, 7, 7, 5, 5}, {7, 1, 3, 1, 7}, {6, 1, 2, 4, 3}, {5, 5, 7, 7, 5}, {7, 4, 6, 4, 7}, {7, 1, 7, 5, 7}};
    for (int i = 0; i < 6; i++)
        if (g[i].c == ch)
            for (int y = 0; y < 5; y++) for (int x = 0; x < 3; x++) if (pat[i][y] >> x & 1) px(cx - 1 + x, cy - 2 + y, 2);
}

static void drawGauge(int g, const Flight *f)
{
    const Aircraft *a = f->ac;
    memcpy(row, cell + g * 4096, 4096);
    switch (g) {
    case 0: {
        float mx = a->asi == 0 ? 120 : a->asi == 1 ? 200 : a->asi == 2 ? 400 : 800;
        needle(ANG(320 * CLAMP(KT(f->ias), 0, mx) / mx), 22, 5, 6);
        break;
    }
    case 2: {
        float ft = FT((float)f->y);
        if (ft < 0) ft = 0;
        needle(ANG(ft * 0.036f), 13, 3, 8);                  // thousands
        int h = (int)ft % 1000;
        needle(ANG(h * 0.36f), 23, 5, 2);
        break;
    }
    case 3: if (a->jets) { needle(ANG(-130 + 260 * CLAMP(f->rpm, 0, 110) / 110), 22, 5, 6); break; }
        needle(ANG(-130 + 260 * CLAMP(f->rpm * (a->glider ? 0 : 0.01f), 0, 35) / 35), 22, 5, 6); break;
    case 4: {
        int s = (int)(CLAMP(f->r * 7.0f, -1.6f, 1.6f) * 22 * (32768.0f / 360)), k = cosLerp(s), n = sinLerp(s);
        for (int r = -20; r <= 20; r++) {
            int x = 32 + ((k * r) >> 12), y = 30 + ((n * r) >> 12);
            px(x, y, 2);
            if (r > -6 && r < 6) px(x, y + 1, 2);
        }
        for (int r = 1; r < 6; r++) px(32 + ((n * r) >> 12), 30 - ((k * r) >> 12), 2);
        int bx = 32 + (int)(CLAMP(f->beta * 45, -11, 11));
        for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) if (x * x + y * y < 7) px(bx + x, 48 + y, 10);
        break;
    }
    case 5: {
        int h = (int)(flightHeading(f) * (32768.0f / 6.2831853f));
        for (int i = 0; i < 36; i++) {
            int an = i * 910 + (i >> 2) - h, s = sinLerp(an), k = cosLerp(an), r0 = i % 3 ? 25 : 23;
            for (int r = r0; r <= 27; r++) px(32 + ((s * r + 2048) >> 12), 32 - ((k * r + 2048) >> 12), i % 3 ? 3 : 2);
        }
        static const char l[] = "N36E..S..W..";
        for (int i = 0; i < 12; i++) {
            int an = i * 2731 - h;
            if (l[i] != '.') tiny(32 + ((sinLerp(an) * 18) >> 12), 32 - ((cosLerp(an) * 18) >> 12), l[i]);
        }
        lay(diOver, diCount);
        break;
    }
    case 6: { float top = a->jets ? 6000 : 2000; needle(ANG(270 + 160 * CLAMP(f->vs * 196.85f, -top, top) / top), 22, 5, 6); break; }
    case 7: needle(ANG(-135 + 270 * (CLAMP(f->g, -4, 8) + 4) / 12), 22, 5, 6); break;
    }
    put(g);
}

// ---------------------------------------------------------------- keys, readout and lever
enum { P_FACE = 1, P_WHITE, P_DIM, P_FAINT, P_CREAM = 8, P_AMBER = 11, P_GREEN, P_RED = 7, P_SHADOW = 10 };       // panel artwork colours
static void restore(int x, int y, int w, int h) { for (int j = y; j < y + h; j++) memcpy(sub + j * 256 + x, clean + j * 256 + x, w); }
static void engrave(int cx, int y, const char *s, int c)
{
    int x = cx - uiWidth(s) / 2;
    uiText(x + 1, y + 1, s, P_SHADOW);
    uiText(x, y, s, c);
}

static void drawKeys(const Flight *f, const Controls *c)
{
    const Aircraft *a = f->ac;
    bool arms = combatOn() && !mpOn && !f->onGround, g = a->glider && !arms, moving = f->gearPos > 0.02f && f->gearPos < 0.98f;
    u32 st = 1 | c->flaps << 1 | c->gearDown << 4 | moving << 5 | c->brake << 6 | c->airbrake << 7 | f->winch << 8 | (litT ? lit + 1 : 0) << 9 | arms << 13;
    if (st == keyState) return;
    keyState = st;
    const struct { const char *s; int ink, lamp; } k[6] = {
        {"MAP", P_CREAM, 0}, {"VIEW", P_CREAM, 0},
        {arms ? "ARMS ^" : g ? "CABLE" : "FLAP ^", arms ? P_CREAM : g ? (f->winch ? P_CREAM : P_FAINT) : a->flapSteps ? P_CREAM : P_FAINT, g && f->winch ? P_GREEN : 0},
        {arms ? "ARMS ~" : g ? "" : "FLAP ~", arms || a->flapSteps ? P_CREAM : P_FAINT, c->flaps && !arms ? P_AMBER : 0},
        {"GEAR", a->retract ? P_CREAM : P_FAINT, !a->retract ? 0 : moving ? P_AMBER : c->gearDown ? P_GREEN : 0},
        {"BRAKE", P_CREAM, c->brake || c->airbrake ? P_RED : 0}};
    for (int i = 0; i < 6; i++) {
        int x = 4 + (i >> 1) * 52, y = 132 + (i & 1) * 30;
        restore(x, y, 48, 26);
        engrave(x + 24, y + 8, k[i].s, k[i].ink);
        if (k[i].s[0] && i > 1) { uiRect(x + 9, y + 19, 30, 3, P_SHADOW); if (k[i].lamp) uiRect(x + 9, y + 19, 30, 2, k[i].lamp); }
        if (litT && lit == i) { uiFrame(x + 1, y + 1, 46, 24, K_GOLD); uiFrame(x + 2, y + 2, 44, 22, K_GOLD); }
    }
    uiFlush(4, 132, 152, 56);
}
void panelPress(int key) { lit = key; litT = 10; }

static void drawReadout(const Flight *f, const Controls *c)
{
    char b[16];
    bool wheel = !c->assist && !f->ac->fbw;                 // Realistic: the speed it is trimmed for (flaps and brake have their lamps)
    uiRect(161, 133, 31, 54, P_FACE);
    if (f->ac->glider) {
        int gain = FT(gameGain());
        uiText(163, 136, "Gain", K_DIM);
        snprintf(b, sizeof b, "%d", gain > 0 ? gain : 0); uiText(163, 146, b, K_LINE);
        if (!wheel) uiText(163, 161, "Brake", K_DIM);
        if (!wheel) uiText(163, 171, c->airbrake ? "open" : "shut", c->airbrake ? K_AMBER : K_LINE);
    } else {
        uiText(163, 136, "Pwr", K_DIM);
        snprintf(b, sizeof b, "%d%%", (int)(c->throttle * 100 + 0.5f)); uiText(163, 146, b, K_LINE);
        if (!wheel) uiText(163, 161, f->ac->agile ? "Mach" : "Flap", K_DIM);
        if (wheel) b[0] = 0;
        else if (f->ac->agile) snprintf(b, sizeof b, "%d.%02d", (int)f->mach, (int)(f->mach * 100) % 100);
        else if (!f->ac->flapSteps) strcpy(b, "none");
        else if (!c->flaps) strcpy(b, "up");
        else snprintf(b, sizeof b, "%d/%d", c->flaps, f->ac->flapSteps);
        uiText(163, 171, b, c->flaps ? K_AMBER : K_LINE);
    }
    if (wheel) {
        uiText(163, 161, "Trim", K_DIM);
        int v = KT(flightTrimSpeed(f)) + 0.5f;
        snprintf(b, sizeof b, v < 100 ? "%d kt" : "%d", v); uiText(163, 171, b, K_LINE);
    }
    uiFlush(160, 132, 33, 56);
    uiRect(227, 133, 18, 54, P_FACE);                       // throttle, or the glider's airbrake lever
    uiRect(235, 135, 2, 50, P_FAINT);
    int ty = 178 - (int)((f->ac->glider ? !c->airbrake : c->throttle) * 44);
    uiRect(228, ty - 1, 16, 9, P_SHADOW);
    uiRect(228, ty, 16, 7, f->ac->glider ? P_DIM : P_RED);
    uiRect(229, ty + 3, 14, 1, P_CREAM);
    uiFlush(224, 132, 24, 56);
}

void panelEnter(const Flight *f, const Controls *c)
{
    mapOn = false;
    const Aircraft *a = f->ac;
    if (cleanAsi != (a->asi | (a->jets > 0) << 2)) {
        cleanAsi = a->asi | (a->jets > 0) << 2;
        uiLoadSub("nitro:/gfx/panel.bin");
        for (int i = 0; i < 224; i++) cleanPal[i] = BG_PALETTE_SUB[i];
        const int ov[8] = {F_ASI120 + a->asi, -1, F_ALT, a->jets ? F_N1 : F_RPM, F_TC, F_DI, a->jets ? F_VSI6 : F_VSI, F_G};
        FILE *fp = fopen("nitro:/gfx/gauges.bin", "rb");
        for (int g = 0; g < 8; g++) {
            int x = (g & 3) * 64, y = (g >> 2) * 64;
            u8 *c = cell + g * 4096;
            if (ov[g] < 0 || ov[g] == F_DI || !loadFace(fp, ov[g], c)) memset(c, 0, 4096);
            for (int j = 0; j < 64; j++) for (int i = 0; i < 64; i++) if (!c[j * 64 + i]) c[j * 64 + i] = sub[(y + j) * 256 + x + i];       // (see-through where it is 0)
        }
        if (fp) fclose(fp);
        memcpy(clean, sub, 256 * 192);
    }
    memcpy(sub, clean, 256 * 192);
    const char *const lab[2][3] = {{"MAX", "PWR", "MIN"}, {"SHUT", "", "OPEN"}};
    for (int i = 0; i < 3; i++) engrave(206, 133 + i * 23, lab[a->glider][i], P_CREAM);
    for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = 0;    // blank while the picture changes over
    uiFlush(0, 0, 256, 192);
    keyState = 0;
    drawKeys(f, c);
    drawReadout(f, c);
    drawAttitude(f);                                        // every dial shows its reading from the first moment
    for (int g = 0; g < 8; g++) if (g != 1) drawGauge(g, f);
    for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = cleanPal[i];
    uiSubPalette();
}

void panelDraw(const Flight *f, const Controls *c)
{
    static int rr;
    static const u8 order[7] = {0, 5, 2, 4, 6, 3, 7};
    if (g_frame & 1) drawAttitude(f);                       // one instrument per frame keeps the cost flat
    else { drawGauge(order[rr], f); rr = (rr + 1) % 7; }
    if (litT) litT--;
    if ((g_frame & 7) == 2) drawKeys(f, c);
    if ((g_frame & 7) == 6) drawReadout(f, c);
}

// ---------------------------------------------------------------- moving map
static int phase, x0, y0;                                   // redraw progress and the view it was started with
static int mapZoom = 2;                                     // chunk level: 1..4
static int held;                                            // frames spent waiting for tiles

void mapEnter(void)
{
    memset(sub, K_DARK, 256 * 192);
    for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = 0;
    uiFlush(0, 0, 256, 192);
    for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = seasonal(mpal[i >> 4][i & 15]);
    uiSubPalette();
    mapOn = true;
    phase = held = 0;
}

static void label(int x, int y, const char *s, int c)
{
    int w = uiWidth(s);
    x -= w / 2;
    if (x < 1 || x + w > 255 || y < 12 || y > 165) return;
    for (int d = 0; d < 4; d++) uiText(x + (d == 0) - (d == 1), y + (d == 2) - (d == 3), s, K_BLACK);
    uiText(x, y, s, c);
}

static int tileSlot(int i, int j)
{
    for (int k = 0; k < MSLOT; k++) if (mt[k].lvl == mapZoom && mt[k].ci == i && mt[k].cj == j) { mt[k].used = g_frame; return k; }
    return -1;
}

void mapTileDone(int b, int level, int ci, int cj, const u16 *pal, bool ok)     // called from worldFrame()
{
    mt[b].busy = false;
    if (!ok) return;                                        // it will be asked for again
    mt[b].lvl = level; mt[b].ci = ci; mt[b].cj = cj;
    for (int k = 0; k < 16; k++) mpal[b][k] = pal[k];
    if (mapOn) for (int k = 0; k < 16; k++) BG_PALETTE_SUB[b * 16 + k] = seasonal(pal[k]);
}

// Keeps the tiles around the aircraft in memory, and those it is about to need.  True if everything on show is there.
static bool fetchTiles(const Flight *f)
{
    int sh = mapZoom + 2, n = (REGIONS * 8) >> mapZoom;
    for (int a = 0; a < 2; a++) {
        int X = (((int)f->x + WORLD_HALF) >> sh) - 128, Y = (((int)f->z + WORLD_HALF) >> sh) - 80;
        if (a) { X += CLAMP((int)(f->v.x * 25) >> sh, -100, 100); Y += CLAMP((int)(f->v.z * 25) >> sh, -100, 100); }
        int bi = -1, bj = 0, bd = 1 << 30;
        for (int j = Y >> 7; j <= (Y + 159) >> 7; j++)      // up to three rows and three columns
            for (int i = X >> 7; i <= (X + 255) >> 7; i++) {
                if ((unsigned)i >= (unsigned)n || (unsigned)j >= (unsigned)n || tileSlot(i, j) >= 0) continue;
                int dx = i * 128 + 64 - X - 128, dy = j * 128 + 64 - Y - 80, d = dx * dx + dy * dy;
                if (d < bd) bd = d, bi = i, bj = j;
            }
        if (bi < 0) continue;
        int b = -1;
        for (int k = 0; k < MSLOT; k++) {
            if (mt[k].busy) return a;                       // one at a time
            if (mt[k].lvl != 0xFF && mt[k].used == g_frame) continue;
            if (b < 0 || (mt[b].lvl != 0xFF && (mt[k].lvl == 0xFF || mt[k].used < mt[b].used))) b = k;
        }
        if (b >= 0 && worldMapTile(b, mapZoom, bi, bj, mtile + b * 8192)) { mt[b].busy = true; mt[b].lvl = 0xFF; }
        return a;
    }
    return true;
}
void mapKeep(const Flight *f) { fetchTiles(f); }            // while the instruments are showing: ready to open at once

ARM_CODE static void mapBand(int ya, int yb)
{
    for (int y = ya; y < yb; y++) {
        int wy = y0 + y, v = wy & 127, x = 0;
        u8 *d = sub + y * 256;
        static int slot[3], row_ = 1 << 30, zm = -1;
        if (y == ya || !v || row_ != wy >> 7 || zm != mapZoom) {
            row_ = wy >> 7; zm = mapZoom;
            for (int i = 0; i < 3; i++) slot[i] = tileSlot((x0 >> 7) + i, wy >> 7);
        }
        while (x < 256) {
            int wx_ = x0 + x, i = (wx_ >> 7) - (x0 >> 7), u = wx_ & 127, run = 128 - u;
            if (run > 256 - x) run = 256 - x;
            int s = slot[i];
            if (s < 0) memset(d + x, K_DARK, run);
            else {
                const u8 *p = mtile + s * 8192 + v * 64 + (u >> 1);
                u8 *o = d + x;
                int base = s * 16, k = run;
                if (u & 1) { *o++ = base + (*p++ >> 4); k--; }
                for (; k > 1; k -= 2) { int q = *p++; *o++ = base + (q & 15); *o++ = base + (q >> 4); }
                if (k) *o = base + (*p & 15);
            }
            x += run;
        }
    }
}

bool mapPoint(int px, int py, float *x, float *z)           // the place under the stylus
{
    int sh = mapZoom + 2;
    *x = (float)CLAMP(((x0 + px) << sh) - WORLD_HALF, -WORLD_HALF, WORLD_HALF); *z = (float)CLAMP(((y0 + py) << sh) - WORLD_HALF, -WORLD_HALF, WORLD_HALF);
    return py >= 12 && py < 170;
}

// ---------------------------------------------------------------- flying together: the radio
static int pick;
static bool radioStale;
void radioEnter(void)
{
    mapOn = false;
    radioStale = true;
}
void radioPick(int d) { pick = (pick + d + MP_PHRASES) % MP_PHRASES; radioStale = true; }
int radioChosen(void) { return pick; }
int radioTouch(int px, int py)                              // the phrase under the stylus, or -1
{
    if (py < 16 || py >= 166) return -1;
    pick = CLAMP((py - 16) / 30, 0, 4) + (px >= 128 ? 5 : 0);
    lit = 32 + pick; litT = 12;
    radioStale = true;
    return pick;
}
void radioDraw(void)
{
    static u32 was;
    static char arrow[24];
    u32 now = netMask | mpSmoke << 4 | (litT > 0 ? lit + 1 : 0) << 8;
    if (litT) litT--;
    if (!radioStale && was == now && !strcmp(arrow, mpFollowed())) return;
    if (radioStale) uiSubPalette();
    radioStale = false;
    was = now;
    snprintf(arrow, sizeof arrow, "%s", mpFollowed());
    char b[64];
    int n = 0, c = K_WHITE;
    memset(sub, K_DARK, 256 * 192);
    uiRect(0, 0, 256, 13, K_BAR); uiRect(0, 13, 256, 1, K_GOLD);
    b[0] = 0;
    for (int i = 0; i < NET_PLAYERS; i++) if (i != netMe && (netMask >> i & 1)) n += snprintf(b + n, sizeof b - n, "%s%s", n ? ", " : "", mpName(i));
    uiText(6, 3, n ? "To" : "Nobody else is here yet", K_DIM);
    if (n) uiText(22, 3, b, K_WHITE);
    snprintf(b, sizeof b, "Arrow: %s", arrow);
    if (n < 24) uiText(250 - uiWidth(b), 3, b, K_AMBER);
    for (int i = 0; i < MP_PHRASES; i++) {
        int x = 4 + (i / 5) * 126, y = 17 + (i % 5) * 30;
        bool on = i == pick, now_ = litT && lit == 32 + i;
        c = now_ ? K_BLACK : K_WHITE;
        uiRect(x, y, 122, 27, now_ ? K_GOLD : on ? K_BAR : K_SHADE);
        uiFrame(x, y, 122, 27, on ? K_GOLD : K_BAR);
        uiText(x + 61 - uiWidth(mpPhrase(i)) / 2, y + 10, mpPhrase(i), c);
    }
    const char *const bt[4] = {"PANEL", "FLARE", "SMOKE", "ARROW"};
    for (int i = 0; i < 4; i++) {
        bool on = (litT && lit == 8 + i) || (i == 2 && mpSmoke);
        uiRect(3 + i * 63, 170, 60, 20, on ? K_GOLD : K_BAR); uiFrame(3 + i * 63, 170, 60, 20, on ? K_WHITE : K_GOLD);
        uiText(33 + i * 63 - uiWidth(bt[i]) / 2, 176, bt[i], on ? K_BLACK : K_WHITE);
    }
    uiFlush(0, 0, 256, 192);
}

// Redraws the map in ten slices so that it never costs a frame.
enum { MAP_NAMES = 4, MAP_OVER = 5, MAP_SHOW = 6, MAP_END = 10 };
void mapDraw(const Flight *f, int dz)
{
    if (dz) {
        int z = CLAMP(mapZoom + dz, 1, 4);
        if (z != mapZoom) { mapZoom = z; phase = held = 0; }
    }
    int sh = mapZoom + 2;                                   // metres per pixel = 1 << sh
    bool ready = fetchTiles(f);
    if (!phase) {
        if (!ready && ++held < 90) return;                  // the old picture stays up until the new one is complete
        held = 0;
        x0 = (((int)f->x + WORLD_HALF) >> sh) - 128;
        y0 = (((int)f->z + WORLD_HALF) >> sh) - 92;
    }
    if (phase < MAP_NAMES) { mapBand(12 + phase * 40, 52 + phase * 40); phase++; return; }
    if (phase >= MAP_SHOW) {
        static const u8 cut[5] = {0, 60, 110, 150, 192};    // the aircraft in the middle is never split
        int k = phase - MAP_SHOW;
        uiFlush(0, cut[k], 256, cut[k + 1] - cut[k]);
        phase = (phase + 1) % MAP_END;
        return;
    }
    #define SX(wx_) ((((int)(wx_) + WORLD_HALF) >> sh) - x0)
    #define SY(wz_) ((((int)(wz_) + WORLD_HALF) >> sh) - y0)
    if (phase == MAP_NAMES) {
    // place names: fewer as we zoom out
    int shown = 0;
    for (int i = 0; i < numPlaces && shown < 14; i++) {
        const Place *p = &places[i];
        if ((mapZoom == 4 && p->rank == 2) || (p->rank == 3 && mapZoom > 3)) continue;
        int x = ((p->x * 4) >> sh) - x0, y = ((p->z * 4) >> sh) - y0;
        if (x < 0 || x > 255 || y < 14 || y > 168) continue;
        label(x, y, p->name, p->rank == 3 ? K_AMBER : K_WHITE);
        shown++;
    }
    phase = MAP_OVER;
    return;
    }
    for (int i = 0; i < numAirfields; i++) {
        const Airfield *a = &airfields[i];
        int x = SX(a->x), y = SY(a->z);
        if (x < -40 || x > 295 || y < -20 || y > 210) continue;
        for (int r = 0; r < a->nrw; r++) uiLine(SX(a->rw[r].ax), SY(a->rw[r].az), SX(a->rw[r].bx), SY(a->rw[r].bz), K_ROUTE);
        uiFrame(x - 3, y - 3, 7, 7, K_ROUTE);
        label(x, y + 6, a->name, K_GOLD);
    }
    if (tgt.on) {                                           // the way to go: a line to the next stop, then on through the hoops
        float gx, gy, gz;
        const char *gn;
        int px_ = SX(tgt.x), py_ = SY(tgt.z);
        for (int o = 0; o < 2; o++) uiLine(128, 92 + o, px_, py_ + o, K_AMBER);
        for (int i = 1; tgt.hoop && gameGate(i, &gx, &gy, &gz, &gn); i++) {
            uiLine(px_, py_, SX(gx), SY(gz), K_WHITE);
            px_ = SX(gx); py_ = SY(gz);
            uiRect(px_ - 2, py_ - 2, 5, 5, K_BLACK); uiRect(px_ - 1, py_ - 1, 3, 3, K_WHITE);
        }
        int qx = SX(tgt.x), qy = SY(tgt.z);
        uiFrame(qx - 5, qy - 5, 11, 11, K_BLACK); uiFrame(qx - 4, qy - 4, 9, 9, K_AMBER); uiFrame(qx - 3, qy - 3, 7, 7, K_AMBER);
    }
    float ex, ez, eh;
    bool chosen;
    for (int i = 0; combatBlip(i, &ex, &ez, &eh, &chosen); i++) {      // raiders, with a line the way they are going
        if (ex > 1e8f) continue;
        int bx_ = SX(ex), by_ = SY(ez), lx = bx_ + (int)(fSin(eh) * 11), ly = by_ - (int)(fCos(eh) * 11);
        if (bx_ < 2 || bx_ > 253 || by_ < 14 || by_ > 169) continue;
        uiLine(bx_, by_, lx, ly, K_BLACK); uiLine(bx_ + 1, by_, lx + 1, ly, K_RED);
        uiRect(bx_ - 4, by_ - 4, 9, 9, chosen ? K_AMBER : K_BLACK); uiRect(bx_ - 3, by_ - 3, 7, 7, K_RED);
    }
    int got;
    for (int i = 0; sightBlip(i, &ex, &ez, &got); i++) {    // landmarks: amber until they are in the album
        int bx_ = SX(ex), by_ = SY(ez);
        if (bx_ < -40 || bx_ > 295 || by_ < 10 || by_ > 168) continue;
        uiRect(bx_ - 4, by_ - 3, 9, 7, K_BLACK); uiRect(bx_ - 1, by_ - 4, 3, 1, K_BLACK);      // a little camera
        uiRect(bx_ - 3, by_ - 2, 7, 5, got ? K_GREEN : K_AMBER); uiRect(bx_ - 1, by_ - 1, 3, 3, K_BLACK);
        label(bx_, by_ + 6, sightName(i), got ? K_GREEN : K_AMBER);
    }
    const char *who;
    for (int i = 0; trafficBlip(i, &ex, &ez, &eh, &who); i++) {         // other aircraft
        if (ex > 1e8f) continue;
        int bx_ = SX(ex), by_ = SY(ez), lx = bx_ + (int)(fSin(eh) * 9), ly = by_ - (int)(fCos(eh) * 9);
        if (bx_ < 2 || bx_ > 253 || by_ < 14 || by_ > 165) continue;
        uiLine(bx_ + 1, by_, lx + 1, ly, K_BLACK); uiLine(bx_, by_, lx, ly, K_WHITE);
        uiRect(bx_ - 3, by_ - 3, 7, 7, K_BLACK); uiRect(bx_ - 2, by_ - 2, 5, 5, K_SKY);
        if (mapZoom < 3) label(bx_, by_ + 5, who, K_WHITE);
    }
    bool lit_;
    for (int i = 0; mpOn && mpBlip(i, &ex, &ez, &eh, &who, &lit_); i++) {     // flying together: friends, each in their own colour
        if (ex > 1e8f) continue;
        int bx_ = SX(ex), by_ = SY(ez), lx = bx_ + (int)(fSin(eh) * 11), ly = by_ - (int)(fCos(eh) * 11);
        if (bx_ < 2 || bx_ > 253 || by_ < 14 || by_ > 165) continue;
        uiLine(bx_ + 1, by_, lx + 1, ly, K_BLACK); uiLine(bx_, by_, lx, ly, K_WHITE);
        uiRect(bx_ - 4, by_ - 4, 9, 9, lit_ ? K_AMBER : K_BLACK); uiRect(bx_ - 3, by_ - 3, 7, 7, i < NET_PLAYERS ? K_PLAYER + i : K_SKY);
        if (*who) label(bx_, by_ + 6, who, lit_ ? K_AMBER : K_WHITE);
    }
    if (mpSpot(&ex, &ez)) {                                 // where to meet
        int bx_ = SX(ex), by_ = SY(ez);
        if (bx_ >= 6 && bx_ <= 249 && by_ >= 18 && by_ <= 160) {
            static const u8 order[5] = {0, 4, 1, 2, 3};     // a thick cross with a dark edge
            for (int q = 0; q < 5; q++) { int o = order[q] - 2, c = q < 2 ? K_BLACK : K_AMBER; uiLine(bx_ - 5 + o, by_ - 5, bx_ + 5 + o, by_ + 5, c); uiLine(bx_ + 5 + o, by_ - 5, bx_ - 5 + o, by_ + 5, c); }
            label(bx_, by_ + 7, "Meet here", K_AMBER);
        }
    }
    float h = flightHeading(f);                             // own aircraft
    int s = (int)(fSin(h) * 256), k = (int)(fCos(h) * 256);
    #define RX(a, b) (128 + (((a) * k + (b) * s) >> 8))
    #define RY(a, b) (92 + (((a) * s - (b) * k) >> 8))
    for (int o = 0; o < 2; o++) {
        int c = o ? K_PLANE : K_BLACK, q = o ? 0 : 1;
        uiLine(RX(0, 8) + q, RY(0, 8) + q, RX(0, -6) + q, RY(0, -6) + q, c);
        uiLine(RX(-8, 1) + q, RY(-8, 1) + q, RX(8, 1) + q, RY(8, 1) + q, c);
        uiLine(RX(-8, 0) + q, RY(-8, 0) + q, RX(8, 0) + q, RY(8, 0) + q, c);
        uiLine(RX(-3, -6) + q, RY(-3, -6) + q, RX(3, -6) + q, RY(3, -6) + q, c);
    }
    // header and buttons
    char b[48];
    const Airfield *a = nearField;
    uiRect(0, 0, 256, 12, K_DARK);
    if (photoOn() && tgt.on && !tgt.field) {
        float dx = tgt.x - (float)f->x, dz = tgt.z - (float)f->z;
        int d10 = (int)(fSqrt(dx * dx + dz * dz) / 185.2f);
        snprintf(b, sizeof b, "%s, %d.%d nm", tgt.name, d10 / 10, d10 % 10);
        uiText(4, 2, b, K_WHITE);
        uiText(252 - uiWidth("touch: next place"), 2, "touch: next place", K_GOLD);
    } else if (a) {
        static const char *const pt[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
        int d10 = (int)(nearDist / 185.2f);
        int br = (int)(fAtan2(a->x - (float)f->x, (float)f->z - a->z) * (8 / 6.2831853f) + 8.5f) & 7;
        if (nearDist < 900) snprintf(b, sizeof b, f->onGround ? "At %s" : "Over %s", a->name);
        else snprintf(b, sizeof b, "%s is %d.%d nm %s", a->name, d10 / 10, d10 % 10, pt[br]);
        uiText(4, 2, b, K_WHITE);
    }
    int bar = 1852 >> sh, half = bar > 120;                 // scale, in the same miles as every other distance
    if (half) bar >>= 1;
    uiRect(5, 163, bar + 2, 4, K_BLACK); uiRect(6, 164, bar, 2, K_WHITE);
    label(6 + bar / 2 + (bar < 40 ? 8 : 0), 153, half ? "half a nm" : "1 nm", K_WHITE);
    uiRect(0, 172, 256, 20, K_DARK);
    static const char *const bt[4] = {"PANEL", "ZOOM +", "ZOOM -", "VIEW"};
    for (int i = 0; i < 4; i++) {
        bool off = (i == 1 && mapZoom == 1) || (i == 2 && mapZoom == 4), on = litT && lit == 8 + i;
        uiRect(3 + i * 63, 173, 60, 18, off ? K_DARK : on ? K_GOLD : K_BAR); uiFrame(3 + i * 63, 173, 60, 18, off ? K_BAR : on ? K_WHITE : K_GOLD);
        uiText(33 + i * 63 - uiWidth(bt[i]) / 2, 178, bt[i], off ? K_DIM : on ? K_BLACK : K_WHITE);
    }
    litT = 0;
    phase = MAP_SHOW;
}
