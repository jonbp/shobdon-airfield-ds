// Sky, clouds, airfields, aircraft.
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "scene.h"
#include "season.h"
#include "terrain.h"
#include "textures.h"
#include "world.h"

#define C(r, g, b) RGB15(r, g, b)
const SkyDef skies[NUM_SKY] = {
    {C(28, 23, 20), C(10, 16, 25), C(23, 21, 23), C(31, 26, 20), C(11, 11, 15), {-3400, -1300, 1800}, 25, 0, "Dawn"},
    {C(22, 26, 29), C(6, 14, 26), C(14, 21, 29), C(31, 31, 29), C(12, 13, 16), {1700, -3000, -2200}, 45, 0, "Midday"},
    {C(29, 20, 13), C(8, 9, 20), C(23, 14, 17), C(31, 22, 13), C(9, 8, 13), {3500, -1000, -1700}, 30, 1, "Dusk"},
    {C(3, 4, 8), C(0, 1, 4), C(1, 2, 6), C(9, 10, 15), C(4, 4, 8), {1500, -3400, -1700}, 20, 2, "Night"},
};
static SkyDef under, over;                                  // the sky below and above a solid cloud layer
const SkyDef *sky = &under;
u16 lightLut[32], objTint;
#define ONCE __attribute__((cold))                          // called once a frame at most: better small than fast, as every kilobyte counts (see the Makefile)
Camera cam;
int polyCount;
Airfield *airfields;
int numAirfields;
static Struct *structs;
Place *places;
int numPlaces;
static const u16 *litBlock;                                 // where there are houses: see tools/map/build_lights.py
static u32 *modelData;
typedef struct { u32 ofs, faces; s16 propY, propZ, propR; u16 scale; u32 len; } ModelHdr;       // scale: how many times larger it is to be drawn
static const ModelHdr *models;
#define NUM_CRAFT (NUM_AIRCRAFT - AC_CITATION)
static ModelHdr craftHdr[NUM_CRAFT * 2];
static u8 *craftData;
static int craftIn = -1;                                      // whose model it holds

TexInfo texInfo[TEX_COUNT + 1];
static u16 texMean[TEX_COUNT + 1];                          // average colour, for walls too far away to show a pattern
WallCol wallCol[16];
RoofCol roofCol[10];
u16 leafCol[4];
u8 dirShade[32];
static const struct { u8 tex; u16 tint; } wallDef[16] = {
    {TEX_HOUSE_WALL, C(31, 31, 31)}, {TEX_HOUSE_WALL, C(28, 25, 24)}, {TEX_HOUSE_WALL, C(31, 28, 26)}, {TEX_HOUSE_WHITE, C(31, 31, 31)},
    {TEX_HOUSE_WHITE, C(31, 29, 25)}, {TEX_HOUSE_WALL, C(29, 30, 31)}, {TEX_HOUSE_WALL, C(31, 31, 26)}, {TEX_HOUSE_WHITE, C(29, 30, 31)},
    {TEX_BARN, C(31, 31, 31)}, {TEX_SHED, C(31, 31, 31)}, {TEX_SHED, C(23, 27, 31)},
    {TEX_OFFICE, C(31, 31, 30)}, {TEX_OFFICE, C(30, 23, 19)}, {TEX_OFFICE, C(25, 27, 29)}, {TEX_OFFICE, C(29, 27, 21)}, {TEX_CHURCH, C(31, 31, 31)}},
    roofDef[10] = {
    {TEX_ROOF, C(31, 23, 18)}, {TEX_ROOF, C(25, 25, 27)}, {TEX_ROOF, C(31, 22, 16)}, {TEX_ROOF, C(28, 27, 27)},
    {TEX_BARN, C(26, 27, 28)}, {TEX_BARN, C(31, 22, 18)}, {TEX_SHED, C(26, 27, 28)}, {TEX_SHED, C(20, 24, 27)}, {TEX_NONE, C(17, 17, 18)}, {TEX_NONE, C(21, 20, 19)}};

u16 mulColour(u16 a, u16 b)
{
    int r = ((a & 31) * ((b & 31) + 1)) >> 5, g = ((a >> 5 & 31) * ((b >> 5 & 31) + 1)) >> 5,
        l = ((a >> 10 & 31) * ((b >> 10 & 31) + 1)) >> 5;
    return r | g << 5 | l << 10;
}

static void *loadFile(const char *path, u32 *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    u32 n = ftell(f);
    rewind(f);
    void *p = memalign(32, (n + 31) & ~31);
    if (p && fread(p, 1, n, f) != n) { free(p); p = NULL; }
    fclose(f);
    if (p) DC_FlushRange(p, n);
    if (size) *size = n;
    return p;
}

ONCE bool texturesInit(void)
{
    u8 *d = loadFile("nitro:/gfx/textures.bin", NULL);
    if (!d) return false;
    int n = *(u32 *)d;
    if (n != TEX_COUNT) return false;
    typedef struct { u16 w, h; u32 clear, ofs; u16 pal[16]; } Hdr;
    const Hdr *h = (const Hdr *)(d + 4);
    const u8 *body = d + 4 + n * sizeof(Hdr);
    VRAM_A_CR = VRAM_ENABLE | VRAM_A_LCD;
    VRAM_F_CR = VRAM_ENABLE | VRAM_F_LCD;
    u32 at = VRAM_STATIC;
    for (int i = 0; i < n; i++) {
        u32 size = h[i].w * h[i].h / 2;
        const u16 *s = (const u16 *)(body + h[i].ofs);
        u16 *v = (u16 *)(0x06800000 + at);
        for (u32 k = 0; k < size / 2; k++) v[k] = s[k];
        for (int k = 0; k < 16; k++) ((u16 *)0x06890000)[(PAL_STATIC + i) * 16 + k] = ((u16 *)0x06890000)[(PAL_RAW + PAL_STATIC + i) * 16 + k] = h[i].pal[k];
        texInfo[i].fmt = TEXFMT(at, h[i].w, h[i].h) | (h[i].clear ? BIT(29) : BIT(16) | BIT(17));
        texInfo[i].pal = (PAL_STATIC + i) * 2;
        texInfo[i].w = h[i].w; texInfo[i].h = h[i].h;
        int sum[3] = {0};
        for (u32 k = 0; k < size; k++) for (int c = 0; c < 3; c++) sum[c] += (h[i].pal[body[h[i].ofs + k] & 15] >> (c * 5) & 31) + (h[i].pal[body[h[i].ofs + k] >> 4] >> (c * 5) & 31);
        texMean[i] = RGB15(sum[0] / (2 * size), sum[1] / (2 * size), sum[2] / (2 * size));
        at += size;
    }
    texInfo[TEX_NONE] = (TexInfo){0, 0, 1, 1};
    texMean[TEX_NONE] = 0x7FFF;
    // numerals carry their own patch of tarmac (indices 3-7); a second palette turns it into mown grass
    static const u16 grassBits[5] = {RGB15(11, 17, 7), RGB15(14, 20, 9), RGB15(8, 13, 6), RGB15(16, 22, 10), RGB15(12, 18, 8)};
    for (int k = 0; k < 16; k++) {
        u16 c = h[TEX_DIGITS].pal[k];
        ((u16 *)0x06890000)[PAL_DIGIT_TAR * 16 + k] = k >= 3 && k < 8 ? mulColour(c, RGB15(27, 27, 28)) : c;
        ((u16 *)0x06890000)[PAL_DIGIT_GRASS * 16 + k] = ((u16 *)0x06890000)[(PAL_RAW + PAL_DIGIT_GRASS) * 16 + k] = k >= 3 && k < 8 ? grassBits[k - 3] : c;
    }
    free(d);
    return at <= VRAM_L4;
}

ONCE bool sceneInit(void)
{
    u8 *d = loadFile("nitro:/airfields.bin", NULL);
    if (!d) return false;
    _Static_assert(sizeof(Airfield) == 120 && sizeof(Struct) == 20 && sizeof(Place) == 24, "file records");
    numAirfields = ((u16 *)d)[0];
    airfields = (Airfield *)(d + 4);
    structs = (Struct *)(airfields + numAirfields);
    d = loadFile("nitro:/places.bin", NULL);
    if (!d) return false;
    numPlaces = *(u32 *)d;
    places = (Place *)(d + 4);
    litBlock = loadFile("nitro:/lights.bin", NULL);
    if (!litBlock) return false;
    modelData = loadFile("nitro:/models.bin", NULL);
    if (!modelData) return false;
    models = (const ModelHdr *)(modelData + 1);
    FILE *f = fopen("nitro:/craft.bin", "rb");               // from the Citation on they come from the card when they are chosen; room for the largest, wheels up and down
    u32 n, big = 0;
    if (!f || fread(&n, 4, 1, f) != 1 || n != NUM_CRAFT * 2 || fread(craftHdr, sizeof *craftHdr, n, f) != n) return false;
    fclose(f);
    for (int i = 0; i < NUM_CRAFT * 2; i += 2) if (craftHdr[i].len + craftHdr[i + 1].len > big) big = craftHdr[i].len + craftHdr[i + 1].len;
    craftData = memalign(32, (big + 31) & ~31);
    if (!craftData) return false;
    return texturesInit();
}

// ---------------------------------------------------------------- light and camera
static u16 mixCol(u16 a, u16 b, int t)                      // t 0..16
{
    int v = 0;
    for (int s = 0; s < 15; s += 5) v |= ((((a >> s) & 31) * (16 - t) + ((b >> s) & 31) * t) >> 4) << s;
    return v;
}

static u8 fogBase[32];
static int cloudIn;                                         // how deep in a cloud the camera is: 0 = clear .. 32 = nothing to be seen
static u16 cloudShade;                                      // and the colour all around it
static void cloudFog(void);
static u16 inCloud(u16 c);                                  // colour of something that takes no part in the fog, seen through the cloud
float cloudDepth;
static bool above;                                          // the camera is over the solid layer
static u32 lampFog;                                         // POLY_FOG in poor visibility: lights and hoops fade too, instead of shining through it
static int grey(u16 c) { return ((c & 31) * 5 + (c >> 5 & 31) * 9 + (c >> 10 & 31) * 2) >> 4; }
static u16 shadeOf(int l, float k) { int v = (int)(l * k + 0.5f); return RGB15(CLAMP(v, 0, 31), CLAMP(v, 0, 31), CLAMP(v + (v > 2), 0, 31)); }

#define SNOW RGB15(29, 30, 31)                              // on every roof
ONCE void skySelect(int idx, int weather)
{
    const Weather *w = weatherAt(weather);
    under = over = skies[idx];
    if (w->base) {                                          // the sun is behind the clouds: grey, flat light
        float k = (under.night == 1 ? 0.72f : 0.9f) * (w->rain && under.night < 2 ? 0.88f : 1);
        int s = grey(under.sun), f = grey(under.fog);
        under.fog = shadeOf(f, k); under.mid = shadeOf(f, k * 0.9f); under.zenith = shadeOf(f, k * 0.8f);
        under.ambient = mixCol(under.ambient, shadeOf(grey(under.ambient) + s / 8, k), 11);
        under.sun = shadeOf(s, 0.33f * k);
        over.fog = mixCol(over.fog, mixCol(over.sun, over.night == 2 ? RGB15(6, 7, 11) : RGB15(31, 31, 31), 9), over.night == 2 ? 4 : 9);
    } else if (w->vis) {                                    // mist: the sun gets through, but everything is pale
        u16 pale = mixCol(under.fog, shadeOf(grey(under.fog), under.night ? 0.9f : 1), 10);
        under.fog = pale;
        under.mid = mixCol(under.mid, pale, 11); under.zenith = mixCol(under.zenith, pale, 5);
        under.sun = mixCol(under.sun, shadeOf(grey(under.sun), 0.6f), 9);
    }
    if (w->vis && w->vis < 6000 && !under.night) under.night = 1;       // the runway lights are switched on
    lampFog = w->vis ? POLY_FOG : 0;
    for (int i = 0; i < 32; i++) {
        int k = i > 5 ? i - 5 : 0, v = 0;                   // 0..26
        for (int s = 0; s < 15; s += 5) {
            int c = ((sky->ambient >> s) & 31) + ((((sky->sun >> s) & 31) * k * 21) >> 9);
            v |= (c > 31 ? 31 : c) << s;
        }
        lightLut[i] = v;
    }
    objTint = lightLut[25];
    static const u8 shade[4] = {17, 22, 27, 31};
    for (int i = 0; i < 16; i++) for (int k = 0; k < 4; k++) {
        u16 c = mulColour(mulColour(wallDef[i].tint, objTint), RGB15(shade[k], shade[k], shade[k] + (31 - shade[k]) / 6));
        wallCol[i].tex = wallDef[i].tex; wallCol[i].lit[k] = c; wallCol[i].plain[k] = mulColour(texMean[wallDef[i].tex], c);
    }
    for (int i = 0; i < 10; i++) for (int k = 0; k < 2; k++) {
        u16 c = mulColour(mulColour(roofDef[i].tint, objTint), k ? RGB15(31, 31, 31) : RGB15(24, 24, 25));
        roofCol[i].tex = roofDef[i].tex; roofCol[i].lit[k] = c; roofCol[i].plain[k] = mulColour(texMean[roofDef[i].tex], c);
        if (season == WINTER) roofCol[i].tex = TEX_NONE, roofCol[i].lit[k] = roofCol[i].plain[k] = mulColour(mulColour(SNOW, objTint), k ? RGB15(31, 31, 31) : RGB15(26, 26, 28));
    }
    static const u16 leaf[4] = {C(31, 31, 31), C(26, 29, 26), C(31, 30, 24), C(27, 31, 27)};
    for (int i = 0; i < 4; i++) leafCol[i] = mulColour(leaf[i], objTint);
    for (int i = 0; i < 32; i++) {
        int d = -(cosLerp(i * 1024) * sky->sunDir[0] + sinLerp(i * 1024) * sky->sunDir[2]) >> 12;
        dirShade[i] = d <= 0 ? 0 : d < 1100 ? 1 : d < 2200 ? 2 : 3;
    }
    GFX_FOG_OFFSET = 0;
    cloudIn = -1;                                           // have cameraBegin() set the fog
}

static const SkyDef *view(void) { return above ? &over : &under; }

// The haze: how much of it lies between the eye and something m metres away.
static void fogTable(int vis)
{
    if (!vis) {
        glFogShift(2);                                      // one table step = 512 m
        int a = sky->fogStart * 100;
        for (int i = 0; i < 32; i++) {
            int m = (i + 1) * 512, d = m <= a ? 0 : (m - a) * 140 / (15200 - a);
            d = d * (60 + d / 2) / 128;                     // ease in: near haze stays light
            fogBase[i] = d > 127 ? 127 : d;
        }
        return;
    }
    int step = vis <= 4000 ? 128 : 256;
    glFogShift(step == 128 ? 4 : 3);
    // each metre swallows the same share of what is left, until nothing remains at `vis`; the first 200 m stay clear
    float left = 1, k = expf(-4.2f * step / (vis - 200));
    for (int i = 0; i < 32; i++) {
        int m = (i + 1) * step;
        if (m - step >= 200) left *= k; else if (m > 200) left *= 1 - (1 - k) * (m - 200) / step;
        int d = m >= vis ? 127 : (int)(129 * (1 - left));
        fogBase[i] = d > 127 ? 127 : d;
    }
}

// Depth is the clip-space w, so scaling the whole matrix by k/64 leaves every pixel where it is but makes it count as
// nearer.  Things that lie flat on the ground use this to win against it.  (The lens is rounded to a multiple of 64 so
// that every k gives exactly the same picture.)
static void projection(int k)
{
    int px = ((5851 * cam.fovScale >> 12) + 32) >> 6, py = ((7802 * cam.fovScale >> 12) + 32) >> 6;
    const s32 p[16] = {px * k, 0, 0, 0, 0, py * k, 0, 0, 0, 0, -64 * k, -64 * k, 0, 0, -4 * k, 0};
    MATRIX_CONTROL = GL_PROJECTION;
    for (int i = 0; i < 16; i++) MATRIX_LOAD4x4 = p[i];
    MATRIX_CONTROL = GL_MODELVIEW;
}

// How much nearer?  The DS snaps corners to whole pixels, so two surfaces in one plane can disagree by about a row of the
// picture.  Seen from h metres up, ground d metres away is 183 h / d rows below the horizon; this returns the k that moves
// it `rows` sixteenths of a row closer.  Nothing standing in front can lose more than that sliver of its foot.
static int depthK(int h, int d, int rows)
{
    int r = (183 * 16 * h >> 4) * (cam.fovScale >> 4) >> 8;  // h in 1/16 m
    if (r < 16) r = 16;
    int k = div32(64 * r, r + rows * d), far = d > 250 ? 64 - div32(64 * 250, d) : 0;
    if (k > 63) k = 63;
    if (k < 16) k = 16;
    return k < far ? far : k;
}

void cameraBegin(void)
{
    cam.mx = cam.pos.x >> 12; cam.my = cam.pos.y >> 12; cam.mz = cam.pos.z >> 12;
    polyCount = 0;
    cloudFog();
    // frustum with tan(h/2) = 0.70, tan(v/2) = 0.525, near = 0.5 m, far = infinity
    projection(64);
    for (int i = 0; i < 3; i++) { MATRIX_LOAD4x3 = cam.r[i]; MATRIX_LOAD4x3 = cam.u[i]; MATRIX_LOAD4x3 = cam.b[i]; }
    MATRIX_LOAD4x3 = 0; MATRIX_LOAD4x3 = 0; MATRIX_LOAD4x3 = 0;
    // (NORMAL_PACK does not mask z: a negative one would select light 3)
    GFX_LIGHT_VECTOR = NORMAL_PACK(sky->sunDir[0] >> 3, sky->sunDir[1] >> 3, (sky->sunDir[2] >> 3) & 0x3FF);
    GFX_LIGHT_COLOR = view()->sun;
    GFX_SPECULAR_EMISSION = 0;
}

void sceneSun(u16 colour) { GFX_LIGHT_COLOR = colour ? colour : view()->sun; }
static inline void v3(int x, int y, int z) { GFX_VERTEX16 = (u16)x | (u32)y << 16; GFX_VERTEX16 = (u16)z; }


void skyDraw(void)
{
    MATRIX_PUSH = 0;
    s32 sc = inttof32(1550);                                // 24.8 km: always behind the terrain
    MATRIX_SCALE = sc; MATRIX_SCALE = sc; MATRIX_SCALE = sc;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(0));
    GFX_TEX_FORMAT = 0;
    static const s16 ringY[5] = {-2200, -60, 420, 1500, 3900}, ringR[5] = {3500, 4090, 4070, 3800, 1100};
    const SkyDef *v = view();
    u16 col[5] = {v->fog, v->fog, mixCol(v->fog, v->mid, 9), mixCol(v->mid, v->zenith, 5), v->zenith};
    for (int i = 0; i < 5; i++) col[i] = inCloud(col[i]);
    for (int b = 0; b < 4; b++) {
        GFX_BEGIN = GL_QUAD_STRIP;
        for (int i = 0; i <= 12; i++) {
            int a = i * 2731, s = sinLerp(a), c = cosLerp(a);
            GFX_COLOR = col[b + 1];
            v3((s * ringR[b + 1]) >> 12, ringY[b + 1], (c * ringR[b + 1]) >> 12);
            GFX_COLOR = col[b];
            v3((s * ringR[b]) >> 12, ringY[b], (c * ringR[b]) >> 12);
        }
    }
    GFX_COLOR = col[4];
    GFX_BEGIN = GL_QUADS;
    v3(-1300, 3890, -1300); v3(-1300, 3890, 1300); v3(1300, 3890, 1300); v3(1300, 3890, -1300);
    polyCount += 24;
    if (wx.base && !above) { MATRIX_POP = 1; return; }
    // sun or moon
    int sx = -sky->sunDir[0], sy = -sky->sunDir[1], sz = -sky->sunDir[2];
    int R = sky->night == 2 ? 90 : 130;
    GFX_COLOR = inCloud(mixCol(sky->night == 2 ? RGB15(28, 28, 24) : RGB15(31, 30, 25), v->mid, lampFog && !above ? 7 : 0));
    GFX_BEGIN = GL_TRIANGLES;
    for (int i = 0; i < 8; i++) {
        int a0 = i * 4096, a1 = a0 + 4096;
        int c0 = (cosLerp(a0) * R) >> 12, s0 = (sinLerp(a0) * R) >> 12, c1 = (cosLerp(a1) * R) >> 12, s1 = (sinLerp(a1) * R) >> 12;
        #define P(c, s, k) (((sx * 4000) >> 12) + (((cam.r[k] * (c)) + (cam.u[k] * (s))) >> 12))
        v3((sx * 4000) >> 12, (sy * 4000) >> 12, (sz * 4000) >> 12);
        v3(((sx * 4000) >> 12) + ((cam.r[0] * c0 + cam.u[0] * s0) >> 12), ((sy * 4000) >> 12) + ((cam.r[1] * c0 + cam.u[1] * s0) >> 12),
           ((sz * 4000) >> 12) + ((cam.r[2] * c0 + cam.u[2] * s0) >> 12));
        v3(((sx * 4000) >> 12) + ((cam.r[0] * c1 + cam.u[0] * s1) >> 12), ((sy * 4000) >> 12) + ((cam.r[1] * c1 + cam.u[1] * s1) >> 12),
           ((sz * 4000) >> 12) + ((cam.r[2] * c1 + cam.u[2] * s1) >> 12));
        #undef P
    }
    if (sky->night == 2 && !(lampFog && !above)) {          // a handful of stars
        GFX_COLOR = inCloud(RGB15(24, 24, 28));
        u32 h = 12345;
        for (int i = 0; i < 40; i++) {
            h = h * 1103515245 + 12345;
            int a = h >> 16, y = 700 + ((h >> 8) & 2047), r = sqrt32(4000 * 4000 - y * y), x = (sinLerp(a) * r) >> 12, z = (cosLerp(a) * r) >> 12;
            v3(x, y, z); v3(x + 8, y, z + 8); v3(x, y + 9, z);
        }
        polyCount += 14;
    }
    MATRIX_POP = 1;
}

// ---------------------------------------------------------------- clouds and weather
const Weather weathers[NUM_WEATHER + 1] = {
    {"Calm and clear", 2, 0, 0, 3, 1.0f, -1, 0, 0, 0, "Smooth air."},
    {"Gentle breeze", 8, 2, 2, 6, 2.2f, -1, 0, 0, 0, "Smooth air."},
    {"Soaring day", 10, 3, 3, 9, 4.2f, 290, 0, 0, 0, "Strong rising air under the clouds, good for gliders."},
    {"Crosswind", 14, 4, 4, 7, 1.0f, -2, 0, 0, 0, "It blows across the runway, so expect to drift."},
    {"Blustery", 20, 9, 9, 11, 1.5f, 250, 0, 0, 0, "Expect a rough ride."},
    {"Mist", 3, 0, 0, 0, 0.3f, -1, 2600, 0, 0, "You can see about a mile. It thins out as you climb."},
    {"Low cloud", 9, 2, 3, 0, 0.0f, -1, 8000, 460, 0, "Solid cloud from 1500 ft hides the hills. There is sunshine above it."},
    {"Rain", 14, 6, 5, 0, 0.0f, 250, 5200, 720, 2, "Dark clouds, a poor view and wet runways, which make braking slower."},
    {"Snow", 14, 6, 5, 0, 0.0f, 250, 5200, 720, 2, "Dark clouds, thick flakes and slippery runways, which make braking slower."},     // (the last one in winter)
};
const Weather *weatherAt(int idx) { return &weathers[idx + (idx == WX_RAIN && season == WINTER)]; }
WeatherState wx;
#define CELL 2600
#define CLOUD_BASE (above ? wx.top - 150 : 1150.0f)         // over the solid layer, billows stand out of it
#define COVER (above ? 7 : wx.w->cover)

static u32 cellHash(int i, int j)
{
    u32 h = i * 374761393u + j * 668265263u + 77;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// Cloud in cell (i, j) in the drifting air mass; false if the cell is clear.
static bool cloudAt(int i, int j, float *x, float *z, float *size)
{
    u32 h = cellHash(i, j);
    if ((h & 15) >= COVER) return false;
    *x = (i + 0.2f + ((h >> 4) & 255) * (0.6f / 256)) * CELL + wx.driftX;
    *z = (j + 0.2f + ((h >> 12) & 255) * (0.6f / 256)) * CELL + wx.driftZ;
    *size = 420 + ((h >> 20) & 255) * 2.2f;
    return true;
}

bool cloudNear(float x, float z, float *cx, float *cz, float *size)
{
    int ci = (int)floorf((x - wx.driftX) / CELL), cj = (int)floorf((z - wx.driftZ) / CELL);
    float best = 1e12f;
    for (int j = cj - 2; j <= cj + 2; j++) for (int i = ci - 2; i <= ci + 2; i++) {
        float a, b, s;
        if (!cloudAt(i, j, &a, &b, &s) || (a - x) * (a - x) + (b - z) * (b - z) >= best) continue;
        best = (a - x) * (a - x) + (b - z) * (b - z);
        *cx = a; *cz = b; *size = s;
    }
    return best < 1e12f;
}

ONCE void weatherInit(int idx, float rh, float lowest)
{
    memset(&wx, 0, sizeof wx);
    wx.w = weatherAt(idx);
    float d = wx.w->windFrom >= 0 ? wx.w->windFrom / DEG : wx.w->windFrom == -1 ? rh + 0.15f : rh + 1.25f;
    wx.dir = d;
    float s = wx.w->windKt * 0.5144f;
    wx.vx = -fSin(d) * s;                                   // wind blows from `dir`
    wx.vz = fCos(d) * s;
    if (wx.w->base) {
        wx.base = wx.w->base > lowest ? wx.w->base : lowest;
        wx.top = wx.base + 420;
    }
    above = false;
    cloudIn = -1;
}
bool aboveCloud(void) { return above; }

ONCE void weatherStep(Flight *f, float dt)
{
    static float g1, g2, g3;
    static u32 rng = 1;
    wx.t += dt;
    wx.driftX += wx.vx * dt; wx.driftZ += wx.vz * dt;
    float agl = (float)f->y - f->groundY;
    // first-order filtered noise
    #define RND ((float)(s32)((rng = rng * 1664525u + 1013904223u) >> 8 & 0xFFFF) * (1.0f / 32768) - 1.0f)
    float k = dt * 1.8f, a = 5.5f;
    g1 += (RND * a - g1) * k; g2 += (RND * a - g2) * k; g3 += (RND * a - g3) * k * 0.6f;
    float shear = agl < 60 ? 0.62f + agl * 0.0063f : 1;     // wind falls off near the ground
    float gust = wx.w->gustKt * 0.5144f * g1 * 0.8f;
    float len = wx.w->windKt ? 1.0f / (wx.w->windKt * 0.5144f) : 0;
    f->wind.x = wx.vx * shear + wx.vx * len * gust;
    f->wind.z = wx.vz * shear + wx.vz * len * gust;
    f->wind.y = 0;
    float tb = wx.w->turb * (agl < 400 ? 1.0f : 0.5f) + cloudDepth * 1.5f;     // bumpier in cloud
    f->gustP = g2 * tb * 0.22f;
    f->gustQ = g3 * tb * 0.12f;
    // thermals: a column of rising air under every cloud, gentle sink elsewhere
    float lift = -0.12f * wx.w->thermal;
    int ci = (int)floorf(((float)f->x - wx.driftX) / CELL), cj = (int)floorf(((float)f->z - wx.driftZ) / CELL);
    float x, z, size;
    if (cloudAt(ci, cj, &x, &z, &size)) {
        float dx = (float)f->x - x, dz = (float)f->z - z, r = size * 0.55f, q = (dx * dx + dz * dz) / (r * r);
        if (q < 1.4f) lift += wx.w->thermal * 1.35f * (1.4f - q) * 0.72f;
    }
    float top = CLOUD_BASE + 60 - (float)f->y;
    lift *= CLAMP(agl * 0.006f, 0, 1) * CLAMP(top * 0.008f, 0, 1);
    // ridge lift: air pushed up windward slopes, fading with height
    if (agl < 400) {
        float g = -(wx.vx * f->groundN.x + wx.vz * f->groundN.z) / (f->groundN.y > 0.3f ? f->groundN.y : 0.3f);
        lift += g * 0.95f * (1 - agl * (1.0f / 400));
    }
    f->lift = lift;
}

static void cloudColours(u16 *top, u16 *base)
{
    const SkyDef *v = view();
    *top = v->night == 2 ? RGB15(7, 8, 12) : mixCol(v->sun, RGB15(31, 31, 31), 9);
    *base = mixCol(*top, v->mid, 6);
}

// Where a point is in a cloud: 0 = in the middle, 1 = at its edge.  Flat underneath, domed on top.
static float cloudReach(float dx, float dy, float dz, float s)
{
    dy -= s * 0.30f;
    float v = dy < 0 ? dy * 2.4f : dy * 1.9f;
    return fSqrt(dx * dx + dz * dz + v * v) / s;
}

// Inside a cloud the haze closes in from all sides, so that it swallows the view bit by bit on the way in and gives it back
// on the way out.
static void cloudFog(void)
{
    static int was;                                         // what the haze was last set up for
    float fx = FX2F(cam.pos.x), fy = FX2F(cam.pos.y), fz = FX2F(cam.pos.z), w = 0, deck = 0;
    if (!wx.w) return;
    if (wx.base) {                                          // the solid layer: full by its lower face, clear again a little above its top
        above = fy > (wx.base + wx.top) * 0.5f;             // (changes over in the thick of it, where nobody can tell)
        deck = CLAMP(above ? (wx.top + 70 - fy) * (1 / 70.0f) : (fy - wx.base + 70) * (1 / 70.0f), 0, 1);
    }
    if (fy > CLOUD_BASE - 250 && fy < CLOUD_BASE + 1100) {
        int ci = (int)floorf((fx - wx.driftX) / CELL), cj = (int)floorf((fz - wx.driftZ) / CELL);
        for (int j = cj - 1; j <= cj + 1; j++)
            for (int i = ci - 1; i <= ci + 1; i++) {
                float x, z, s;
                if (!cloudAt(i, j, &x, &z, &s)) continue;
                float q = (1.02f - cloudReach(fx - x, fy - CLOUD_BASE, fz - z, s)) * 2.6f;
                if (q > w) w = q;
            }
    }
    w = CLAMP(w, 0, 1);
    if (deck > w) w = deck;
    w = w * w * (3 - 2 * w);
    cloudDepth = w;
    int n = (int)(w * 32 + 0.5f), vis = wx.w->vis;
    if (above) vis = 8000;
    else if (vis && !wx.base) vis += (int)(CLAMP((fy - 260) * (1 / 520.0f), 0, 1) * (8000 - vis));      // mist lies in the valleys
    vis &= ~63;
    if (cloudIn < 0 || was != vis + above) { fogTable(vis); was = vis + above; }
    else if (!n && !cloudIn) return;
    cloudIn = n;
    u16 top, base;
    cloudColours(&top, &base);
    int d = (int)(1.6f * fSin(wx.t * 0.7f + fx * 0.009f) * fSin(fz * 0.011f + fy * 0.02f));      // thicker and thinner patches
    u16 m = mixCol(top, base, 8);
    if (deck > 0) m = mixCol(under.fog, over.fog, (int)(CLAMP((fy - wx.base) / (wx.top - wx.base), 0, 1) * 16));     // brighter towards the top
    cloudShade = 0;
    for (int i = 0; i < 15; i += 5) cloudShade |= CLAMP((m >> i & 31) + d, 0, 31) << i;
    u16 c = inCloud(view()->fog);
    glFogColor(c & 31, c >> 5 & 31, c >> 10 & 31, 31);
    glClearColor(c & 31, c >> 5 & 31, c >> 10 & 31, 31);
    for (int i = 0; i < 32; i++) GFX_FOG_TABLE[i] = fogBase[i] + (((i ? 127 : 122) - fogBase[i]) * n >> 5);
}

static u16 inCloud(u16 c) { return cloudIn > 0 ? mixCol(c, cloudShade, cloudIn >> 1) : c; }

// The solid layer, seen from below or from above: a sheet of large tiles that drifts with the wind and ends in the haze.
static void deckDraw(void)
{
    float y = above ? wx.top : wx.base, fy = FX2F(cam.pos.y);
    if (above ? fy < y + 3 : fy > y - 3) return;
    float px = FX2F(cam.pos.x) - wx.driftX, pz = FX2F(cam.pos.z) - wx.driftZ;
    int ci = (int)floorf(px / 2048), cj = (int)floorf(pz / 2048);
    u16 top, base, tint[4];
    cloudColours(&top, &base);
    for (int k = 0; k < 4; k++) tint[k] = inCloud(above ? mixCol(top, base, k * 4) : mixCol(under.fog, under.zenith, 4 + k * 6));
    objReset();
    setObjTex(TEX_OVERCAST);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(1));
    MATRIX_PUSH = 0;
    MATRIX_TRANSLATE = (s32)((ci * 2048 - px) * 256); MATRIX_TRANSLATE = (s32)((y - fy) * 256); MATRIX_TRANSLATE = (s32)((cj * 2048 - pz) * 256);
    MATRIX_SCALE = inttof32(128); MATRIX_SCALE = inttof32(128); MATRIX_SCALE = inttof32(128);        // 1.0 = one tile; twice, as a vertex only reaches 8
    for (int j = -4; j <= 4; j++) {
        GFX_BEGIN = GL_QUAD_STRIP;
        for (int i = -4; i <= 5; i++)
            for (int e = 0; e < 2; e++) {
                GFX_COLOR = tint[cellHash(ci + i, cj + j + e) >> 5 & 3];
                GFX_TEX_COORD = TEXTURE_PACK(i * 256 * 16, (j + e) * 256 * 16);
                v3(i * 4096, 0, (j + e) * 4096);
            }
    }
    MATRIX_POP = 1;
    polyCount += 40;
}

// Rain: streaks in a block of air that travels with the camera, drawn along the way they pass it, so that they come from
// ahead at speed and straight down when standing still.
#define NDROP 110                                           // for each step of `rain`
u32 sceneClock;
ONCE void rainDraw(float vx, float vy, float vz)
{
    static s32 ox, oy, oz;                                  // how far the rain has moved, 20.12 m, free to wrap round
    static u32 last;
    if (!wx.w->rain || above || cloudDepth > 0.6f) return;
    const int zoom = CLAMP(cam.fovScale, 4096, 9 * 4096);   // a long lens would make boulders of the drops: it looks at some that are as much further away
    int vb = CLAMP((int)(sceneClock - last), 0, 6);
    last = sceneClock;
    const bool snow = season == WINTER;
    float rv[3] = {wx.vx, snow ? -1.8f : -9.0f, wx.vz};
    ox += (s32)(rv[0] * vb * 68.27f); oy += (s32)(rv[1] * vb * 68.27f); oz += (s32)(rv[2] * vb * 68.27f);
    float rel[3] = {(rv[0] - vx) * 0.028f, (rv[1] - vy) * 0.028f, (rv[2] - vz) * 0.028f};        // travelled while the eye takes it in, m
    float l = fSqrt(rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]), k = l > 1.7f ? 1.7f / l : 1;
    if (snow) k = l > 0.13f ? (0.1f + l * 0.25f) / l : 1;   // flakes, and streaks only at speed
    if (zoom > 6000) k *= 1.9f;                             // from the tower they fall straight down, past a pale sky: longer and brighter, or nobody sees them
    int d[3], e[3];
    for (int i = 0; i < 3; i++) d[i] = (int)(rel[i] * k * 4096);
    e[0] = (d[0] * cam.r[0] + d[1] * cam.r[1] + d[2] * cam.r[2]) >> 16;                          // the same, as the camera sees it, 1/256 m
    e[1] = (d[0] * cam.u[0] + d[1] * cam.u[1] + d[2] * cam.u[2]) >> 16;
    e[2] = (d[0] * cam.b[0] + d[1] * cam.b[1] + d[2] * cam.b[2]) >> 16;
    MATRIX_PUSH = 0;
    MATRIX_IDENTITY = 0;
    GFX_TEX_FORMAT = 0;
    // Solid, not see-through: the hardware hazes finished pixels, and a translucent streak would switch that off for whatever
    // lies behind it.  The anti-aliasing softens them.
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(36));
    GFX_COLOR = mixCol(sky->fog, RGB15(31, 31, 31), (sky->night == 2 ? 2 : 5) * (zoom > 6000 || snow ? 2 : 1));
    GFX_BEGIN = GL_TRIANGLES;
    static s16 drop[NDROP * 9];                          // where they are in the block, 1/256 m
    if (!drop[0]) { u32 h = 99; for (int i = 0; i < NDROP * 9; i++) drop[i] = (h = h * 1664525u + 1013904223u) >> 13 | 1; }
    // positions repeat every 16 m, in a block centred 7 m ahead
    const int r0 = cam.r[0], r1 = cam.r[1], r2 = cam.r[2], u0 = cam.u[0], u1 = cam.u[1], u2 = cam.u[2], b0 = cam.b[0], b1 = cam.b[1], b2 = cam.b[2];
    const int hx = b0 * 7 >> 4, hy = b1 * 7 >> 4, hz = b2 * 7 >> 4;
    const int bx = ((ox - cam.pos.x) >> 4) + hx, by = ((oy - cam.pos.y) >> 4) + hy, bz = ((oz - cam.pos.z) >> 4) + hz;
    for (const s16 *p = drop, *end = drop + NDROP * 3 * wx.w->rain; p < end; p += 3) {
        int x = ((p[0] + bx) & 4095) - 2048 - hx, y = ((p[1] + by) & 4095) - 2048 - hy, z = ((p[2] + bz) & 4095) - 2048 - hz;
        int dep = -((x * b0 + y * b1 + z * b2) >> 12);
        if (dep < 400 || dep > 3400) continue;              // from 1.6 m to 13 m ahead
        int cx = (x * r0 + y * r1 + z * r2) >> 12, side = (dep * 3 >> 2) + 60;
        if (cx > side || cx < -side) continue;
        int cy = (x * u0 + y * u1 + z * u2) >> 12, high = (dep * 9 >> 4) + 60;
        if (cy > high || cy < -high) continue;
        int sx = (e[0] * dep + cx * e[2]) >> 8, sy = (e[1] * dep + cy * e[2]) >> 8;             // its direction on the screen
        int ax = sx < 0 ? -sx : sx, ay = sy < 0 ? -sy : sy, len = ax > ay ? ax + (ay * 3 >> 3) : ay + (ax * 3 >> 3);
        if (len < 4) continue;
        int k = div32((4096 + dep * (snow ? 34 : 12)), len), px = -sy * k >> 12, py = sx * k >> 12;            // about a pixel wide at any distance
        int near = (dep - e[2]) * zoom >> 12, far = dep * zoom >> 12;
        v3(cx - px, cy - py, -far); v3(cx + px, cy + py, -far); v3(cx + e[0], cy + e[1], -near);
        polyCount++;
    }
    MATRIX_POP = 1;
}

void cloudsDraw(void)
{
    if (wx.base) { deckDraw(); if (!above) return; }
    objReset();
    setObjTex(TEX_CLOUD);
    u16 cT, cB;
    cloudColours(&cT, &cB);
    float fx = FX2F(cam.pos.x), fz = FX2F(cam.pos.z), fy = FX2F(cam.pos.y);
    int ci = (int)floorf((fx - wx.driftX) / CELL), cj = (int)floorf((fz - wx.driftZ) / CELL);
    int n = 0, ey = (int)(CLOUD_BASE - fy), ox = CELL / 2 + (int)(wx.driftX - fx), oz = CELL / 2 + (int)(wx.driftZ - fz);
    for (int j = cj - 4; j <= cj + 4; j++) {
        for (int i = ci - 4; i <= ci + 4 && n < 24; i++) {
            int ex = i * CELL + ox, ez = j * CELL + oz;     // the middle of the cell; the cloud is within 1103 m of it, and at most 981 m in size
            int ahead = -(ex * cam.b[0] + ey * cam.b[1] + ez * cam.b[2]) >> 12, off = (ex * cam.r[0] + ey * cam.r[1] + ez * cam.r[2]) >> 12;
            if (ahead < -2100 || (off < 0 ? -off : off) > (ahead * 3 >> 2) + 3420) continue;      // surely out of the picture
            float x, z, s;
            if (!cloudAt(i, j, &x, &z, &s)) continue;
            float dx = x - fx, dz = z - fz;
            float depth = -(dx * cam.b[0] + ey * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096);
            if (depth < -s) continue;
            float side = (dx * cam.r[0] + ey * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096);
            if ((side < 0 ? -side : side) > depth * 0.75f + s * 1.5f) continue;
            // The picture of the cloud melts away as the camera reaches its edge, where the haze takes over; and far away
            // it fades in instead of appearing.
            float a = 28, m = fabsf(dx) > fabsf(dz) ? fabsf(dx) : fabsf(dz);
            if (m > 8400) a = (10400 - m) * (28.0f / 2000);
            else if (m < s * 1.5f) { float q = (cloudReach(-dx, fy - CLOUD_BASE, -dz, s) - 0.62f) * (28 / 0.62f); if (q < a) a = q; }
            int alpha = (int)(a * (1 - cloudDepth));
            if (alpha < 1) continue;
            n++;
            glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_FOG | POLY_ID(alpha == 28 ? 20 : 21));
            MATRIX_PUSH = 0;
            MATRIX_TRANSLATE = (s32)(dx * 256); MATRIX_TRANSLATE = (s32)((CLOUD_BASE - fy) * 256); MATRIX_TRANSLATE = (s32)(dz * 256);
            s32 sc = (s32)(s * 256);
            MATRIX_SCALE = sc; MATRIX_SCALE = sc; MATRIX_SCALE = sc;
            float l = 4096 / (fSqrt(dx * dx + dz * dz) + 1);        // it faces us, whichever way we look or bank
            int rx = (int)(-dz * l), rz = (int)(dx * l);
            GFX_BEGIN = GL_QUADS;
            for (int q = 0; q < 2; q++) {                   // a big puff and a smaller one offset to the side
                int w = q ? 2600 : 4096, ox = q ? ((cellHash(i, j) >> 9 & 1) ? 3300 : -3300) : 0, y0 = q ? -250 : -500, y1 = q ? 2100 : 3300;
                int x0 = (rx * (ox - w)) >> 12, z0 = (rz * (ox - w)) >> 12, x1 = (rx * (ox + w)) >> 12, z1 = (rz * (ox + w)) >> 12;
                GFX_COLOR = cT;
                GFX_TEX_COORD = TEXTURE_PACK(0, 0); v3(x0, y1, z0);
                GFX_COLOR = cB;
                GFX_TEX_COORD = TEXTURE_PACK(0, 1023); v3(x0, y0, z0);
                GFX_TEX_COORD = TEXTURE_PACK(1023, 1023); v3(x1, y0, z1);
                GFX_COLOR = cT;
                GFX_TEX_COORD = TEXTURE_PACK(1023, 0); v3(x1, y1, z1);
            }
            MATRIX_POP = 1;
            polyCount += 2;
        }
    }
}

// ---------------------------------------------------------------- beyond the map
ONCE void worldEdgeDraw(void)
{
    const int far = 24576, step = 4096;
    int m[2] = {cam.mx, cam.mz};
    for (int side = 0; side < 4; side++) {                  // west, east, north, south
        int ax = side >> 1, sg = side & 1 ? 1 : -1, d = WORLD_HALF - sg * m[ax];
        if (d > 20000) continue;
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(1));
        GFX_TEX_FORMAT = 0;
        MATRIX_PUSH = 0;
        MATRIX_SCALE = inttof32(512); MATRIX_SCALE = inttof32(512); MATRIX_SCALE = inttof32(512);     // 8192 m per unit
        GFX_BEGIN = GL_QUAD_STRIP;
        int along = m[!ax], a0 = ((along - far) & ~(step - 1));
        for (int a = a0; a <= a0 + 2 * far + step; a += step) {
            float gx = ax ? a : sg * (WORLD_HALF - 2), gz = ax ? sg * (WORLD_HALF - 2) : a;
            int y = ((int)groundHeight(gx, gz, NULL) - 12 - cam.my) >> 1, e = (sg * WORLD_HALF - m[ax]) >> 1, o = e + sg * (far >> 1), t = (a - along) >> 1;
            int ci = CLAMP(((int)gx + WORLD_HALF + 1024) >> 11, 0, FARCOL - 1), cj = CLAMP(((int)gz + WORLD_HALF + 1024) >> 11, 0, FARCOL - 1);
            GFX_COLOR = mulColour(lightLut[23], seasonal(farCol[cj * FARCOL + ci]));
            if (ax) { v3(t, y, e); v3(t, y, o); } else { v3(e, y, t); v3(o, y, t); }
        }
        MATRIX_POP = 1;
        polyCount += 13;
    }
}

// ---------------------------------------------------------------- airfields
#pragma GCC push_options
#pragma GCC optimize("O2")                                 // (the rest of this file is built for size)
float runwayHeading(const Runway *r)
{
    float h = fAtan2(r->bx - r->ax, -(r->bz - r->az));
    return h < 0 ? h + 6.2831853f : h;
}

const Airfield *nearestAirfield(float x, float z, float *dist)
{
    const Airfield *b = airfields;
    float bd = 1e12f;
    for (int i = 0; i < numAirfields; i++) {
        float dx = airfields[i].x - x, dz = airfields[i].z - z, d = dx * dx + dz * dz;
        if (d < bd) bd = d, b = &airfields[i];
    }
    if (dist) *dist = sqrtf(bd);
    return b;
}

int runwayAt(const Airfield *a, float x, float z, float margin)
{
    for (int i = 0; i < a->nrw; i++) {
        const Runway *r = &a->rw[i];
        float dx = r->bx - r->ax, dz = r->bz - r->az, L = sqrtf(dx * dx + dz * dz);
        dx /= L; dz /= L;
        float t = (x - r->ax) * dx + (z - r->az) * dz, s = (x - r->ax) * dz - (z - r->az) * dx;
        if (t > -margin && t < L + margin && fabsf(s) < r->width10 * 0.05f + margin) return i;
    }
    return -1;
}

static void light(int x, int y, int z, int s, u16 col)
{
    int rx = (cam.r[0] * s) >> 12, ry = (cam.r[1] * s) >> 12, rz = (cam.r[2] * s) >> 12;
    int ux = (cam.u[0] * s) >> 12, uy = (cam.u[1] * s) >> 12, uz = (cam.u[2] * s) >> 12;
    GFX_COLOR = inCloud(col);
    v3(x - rx + ux, y - ry + uy, z - rz + uz); v3(x - rx - ux, y - ry - uy, z - rz - uz);
    v3(x + rx - ux, y + ry - uy, z + rz - uz); v3(x + rx + ux, y + ry + uy, z + rz + uz);
    polyCount++;
}

// ---------------------------------------------------------------- town lights
// Lamps stand in three grids: one in every 128 m among the houses, one in 512 m and one in 2 km, each seen four times as far as the one
// before.  They are prepared in parts of 8 x 8 squares.  A lamp never moves, and its rank in its part says how far it is seen, so towns
// grow out of the dark a light at a time, and of a part far away only the first few need to be looked at.
#define LAMPS 900                                           // sent to the hardware for one picture, about; half of them are in it
// The country around the camera, wrapped round.  A lamp is x, height / 2 m and z from the middle of its part, as the hardware wants them; how
// bright it is, 0..7, fits into bits 31, 30 and 19, which are free.
static u32 lampAt[64 * 64 * 2 + 16 * 64];
static u16 lampOwn[3][64];                                  // which part each of them holds
static u32 lampOn[3][64];                                   // and how finely the ground was drawn when they were put on it
static u8 lampNum[3][64], lampLit[3][64];                   // how many there are, and up to which any can be seen
static u32 lampSeen[3][64];                                 // when that was worked out
static int lampReach = 256;
int statLamps;

ONCE static int litQuarters(int i, int j)                   // of a square of 512 m: which of its 2 x 2 parts have houses
{
    if ((unsigned)i >= 320 || (unsigned)j >= 320) return 0;
    int b = (j >> 2) * 80 + (i >> 2), k = (j & 3) * 4 + (i & 3), m = litBlock[b];
    if (!(m >> k & 1)) return 0;
    int n = litBlock[6400 + (b >> 3)] + __builtin_popcount(m & ((1 << k) - 1));
    for (int c = b & ~7; c < b; c++) n += __builtin_popcount(litBlock[c]);
    return ((const u8 *)(litBlock + 7200))[n >> 1] >> (n & 1) * 4 & 15;
}

static void lampStand(int g, int slot, int cx, int cz)      // puts a part on the ground as it is drawn just now; its middle, m from the NW corner
{
    for (u32 *p = &lampAt[g * 4096 + slot * 64], *end = p + lampNum[g][slot]; p < end; p++) {
        int px = cx + (((s32)(*p << 22) >> 22) << (g * 2 + 1)), pz = cz + (((s32)(*p << 2) >> 22) << (g * 2 + 1)), i = (px >> 9) - lmx, j = (pz >> 9) - lmz;
        int y = groundOn(px, pz, (unsigned)i < LM && (unsigned)j < LM ? lmap[j][i] : 4);
        *p = (*p & 0xFFF803FF) | CLAMP((y + 8) >> 1, 0, 511) << 10;
    }
}

static u32 lampGround(int g, int bx, int bz)                // changes with the detail of the ground there (the two finer grids only)
{
    int n = 2 << g * 2, i = bx * n - lmx, j = bz * n - lmz;
    if (i < 0 || j < 0 || i + n > LM || j + n > LM) return 0;
    const u8 *p = &lmap[j][i];
    if (!g) return 1 + (*(const u16 *)p | (u32)*(const u16 *)(p + LM) << 16);
    u32 v = 1;
    for (; n > 0; n--, p += LM) v = (v << 5 | v >> 27) ^ ((const u32 *)p)[0] ^ ((const u32 *)p)[1] << 3;
    return v;
}

ONCE static int lampFill(int g, int bx, int bz, u32 *to)
{
    int sh = 7 + g * 2, half = 512 << g * 2, n = 0;
    float d;
    const Airfield *a = nearestAirfield((bx * 2 + 1) * half - WORLD_HALF, (bz * 2 + 1) * half - WORLD_HALF, &d);
    if (d > half * 1.5f + 1500) a = NULL;
    for (int j = bz * 8; j < bz * 8 + 8; j++) for (int i = bx * 8; i < bx * 8 + 8; i++) {
        u32 h = (u32)i * 0x9E3779B1u ^ (u32)(j + g * 1000) * 0x85EBCA77u;
        h = (h ^ h >> 15) * 0x2C1B3C6Du;
        h ^= h >> 13;
        int sub = h >> 18 & 15;                             // which sixteenth of the square
        if (g == 0) { if (!(litQuarters(i >> 2, j >> 2) >> ((j & 2) | (i >> 1 & 1)) & 1)) continue; }
        else if (g == 1) {
            int q = litQuarters(i, j), t = (sub >> 2 & 2) | (sub >> 1 & 1);
            if (!q) continue;
            while (!(q >> t & 1)) t = (t + 1) & 3;
            sub = (sub & 5) | (t & 2) << 2 | (t & 1) << 1;
        } else {                                            // only towns are seen from so far
            int m = (unsigned)i < 80 && (unsigned)j < 80 ? litBlock[j * 80 + i] : 0;
            if (__builtin_popcount(m) < 3 + (int)(h >> 28 & 7)) continue;
            while (!(m >> sub & 1)) sub = (sub + 1) & 15;
        }
        u32 x = (i & 7) * 64 + (sub & 3) * 16 + (h & 15), z = (j & 7) * 64 + (sub >> 2) * 16 + (h >> 4 & 15);
        if (a && runwayAt(a, (int)(bx * 2 * half + (x << (sh - 6))) - WORLD_HALF, (int)(bz * 2 * half + (z << (sh - 6))) - WORLD_HALF, 90) >= 0) continue;     // no street lamps on a runway
        int k = (h >> 22) % (n + 1);                        // in any order
        to[n++] = to[k];
        to[k] = ((z - 256) & 1023) << 20 | ((x - 256) & 1023);
    }
    return n;
}

#define LAMP_ARM __attribute__((target("arm"), noinline))
LAMP_ARM static void lampGlow(int g, int slot, int ox, int oz, int far)      // how bright each is from here; its middle, m from the camera
{
    const int up = g * 2 + 1, step = far * 11 >> 10;        // the first is seen from `far`, the last from a third of that
    int reach = far, last = 0, i = 0;
    for (u32 *p = &lampAt[g * 4096 + slot * 64], *end = p + lampNum[g][slot]; p < end; p++, reach -= step) {
        u32 e = *p & 0x3FF7FFFF;
        int dx = abs(ox + ((s32)(e << 22) >> 22 << up)), dz = abs(oz + ((s32)(e << 2) >> 22 << up)), d = dx > dz ? dx + (dz * 3 >> 3) : dz + (dx * 3 >> 3);
        i++;
        if (d < reach) {
            u32 glow = ((reach - d) >> (up + 5)) + 1, haze = 7 - (d >> 13);
            if (glow > haze) glow = haze;
            e |= glow >> 1 << 30 | (glow & 1) << 19;
            last = i;
        }
        *p = e;
    }
    lampLit[g][slot] = last;
}

LAMP_ARM static int lampSend(const u32 *p, const u32 *end, u32 dash, const u16 *shade)
{
    const u32 low = dash & 0x1FF7FDFF, high = dash & 0x20080200;
    int n = 0;
    GFX_BEGIN = GL_TRIANGLES;
    for (; p < end; p++) {
        u32 e = *p, glow = e >> 30 << 1 | (e >> 19 & 1);
        if (!glow) continue;
        GFX_COLOR = shade[(e & 1) << 4 | (e >> 17 & 8) | glow];
        e &= 0x3FF7FFFF;
        GFX_VERTEX10 = e; GFX_VERTEX10 = e;                 // one pixel, at any distance; or two
        GFX_VERTEX10 = ((e & 0x1FF7FDFF) + low) ^ (e & 0x20000200) ^ high;       // (three sums in one)
        n++;
    }
    return n;
}

void nightLights(void)
{
    static const u16 lampTint[4] = {RGB15(31, 22, 9), RGB15(31, 27, 17), RGB15(31, 20, 7), RGB15(30, 30, 26)};
    static u16 lampCol[32];
    static int lampCloud = -9;
    static bool lampsDone;                                  // everything in view is there: time to see to the rest
    static struct { s16 x, y, z; u16 col, d; } lampNear[56];
    statLamps = 0;
    if (sky->night != 2) { lampCloud = -9; return; }
    if (lampCloud != cloudIn) {
        lampCloud = cloudIn;
        for (int i = 0; i < 32; i++) lampCol[i] = inCloud(mixCol(sky->fog, lampTint[i >> 3], (i & 7) * 2 + 2));
    }
    const int mx = cam.mx + WORLD_HALF, mz = cam.mz + WORLD_HALF, ground = (int)groundHeight(cam.mx, cam.mz, NULL), high = cam.my - ground;
    const int zoom = 4096 * 4096 / cam.fovScale, tx = 2867 * zoom >> 12, row = 183 * (high < 30 ? 30 : high);
    int n = 0, nc = 0, fills = 2, k = 0;
    bool missing = false;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(5) | BIT(13) | lampFog);
    GFX_TEX_FORMAT = 0;
    for (int g = 0; g < 3; g++) {
        const int nb = g < 2 ? 8 : 4, S = 1024 << g * 2, up = g * 2 + 1, bx0 = ((mx + S / 2) >> (10 + g * 2)) - nb / 2, bz0 = ((mz + S / 2) >> (10 + g * 2)) - nb / 2;
        const int far = g == 2 ? 22000 : (3500 << g * 2) * lampReach >> 8;
        for (int bz = bz0; bz < bz0 + nb; bz++) for (int bx = bx0; bx < bx0 + nb; bx++) {
            const int slot = (bz & (nb - 1)) * nb + (bx & (nb - 1)), own = (bz + 20) * 256 + bx + 20;
            const bool here = lampOwn[g][slot] == own;
            if (here && !lampNum[g][slot]) continue;
            const int cx = bx * S + S / 2, cz = bz * S + S / 2, ox = cx - mx, oz = cz - mz;
            const int away = (abs(ox) > abs(oz) ? abs(ox) : abs(oz)) - S / 2, least = away < 0 ? 0 : away;
            const bool seen = least < far && visible(cx - WORLD_HALF, ground, cz - WORLD_HALF, (S * 181 >> 8) + 200);
            u32 *part = &lampAt[g * 4096 + slot * 64];
            if (!here) {
                missing |= seen;
                if (!fills || !(seen || lampsDone)) continue;
                fills--;
                lampNum[g][slot] = lampFill(g, bx, bz, part);
                lampOwn[g][slot] = own;
                if (g < 2) lampOn[g][slot] = 0;
                lampSeen[g][slot] = g_frame - 99;
            }
            if (!seen) continue;
            if (g_frame - lampSeen[g][slot] >= 8 + (slot & 1)) {    // the camera has moved on a little, and the ground may have changed its shape
                u32 on = g < 2 ? lampGround(g, bx, bz) : g_frame >> 6;
                if (!on || on != lampOn[g][slot]) lampOn[g][slot] = on, lampStand(g, slot, cx, cz);
                lampGlow(g, slot, ox, oz, far);
                lampSeen[g][slot] = g_frame;
            }
            if (!lampLit[g][slot]) continue;
            // The corners of the ground are drawn on whole pixels, and so are these: they count as a row nearer than they are, or they
            // would come and go.
            const int mid = least + S / 4;
            int kn = div32(64 * row, row + mid * 5 / 4);
            kn = kn < 52 ? 52 : kn & ~3;
            if (kn != k) projection(k = kn);
            MATRIX_PUSH = 0;
            MATRIX_TRANSLATE = (cx - WORLD_HALF) * 256 - (cam.pos.x >> 4); MATRIX_TRANSLATE = -(cam.pos.y >> 4);
            MATRIX_TRANSLATE = (cz - WORLD_HALF) * 256 - (cam.pos.z >> 4);
            MATRIX_SCALE = inttof32(8 << g * 2); MATRIX_SCALE = inttof32(8); MATRIX_SCALE = inttof32(8 << g * 2);
            // far away each stands for many, and is two pixels wide
            const int w = g ? (mid * 45 >> 13) * zoom >> 12 : 0;
            const u32 dash = ((cam.r[0] * w >> (12 + up)) & 1023) | ((cam.r[1] * w >> 13) & 1023) << 10 | ((cam.r[2] * w >> (12 + up)) & 1023) << 20;
            const u32 *p = part, *end = part + lampLit[g][slot];
            if (g || least >= 900 || high >= 900) n += lampSend(p, end, dash, lampCol);
            else for (; p < end; p++) {                     // some of these are close enough to have a size
                int x = ox + ((s32)(*p << 22) >> 22 << up), y = (int)(*p >> 10 & 511) * 2 - cam.my, z = oz + ((s32)(*p << 2) >> 22 << up);
                int deep = -(x * cam.b[0] + y * cam.b[1] + z * cam.b[2]) >> 12, glow = *p >> 30 << 1 | (*p >> 19 & 1);
                if (deep < 1 || !glow || abs(x * cam.r[0] + y * cam.r[1] + z * cam.r[2]) >> 12 > (deep * tx >> 12) + 4) continue;
                if (deep >= 900 || nc == 56) { n += lampSend(p, p + 1, dash, lampCol); continue; }
                lampNear[nc].x = x * 16; lampNear[nc].y = (y + cam.my) * 16 - (cam.pos.y >> 8); lampNear[nc].z = z * 16;
                lampNear[nc].d = deep; lampNear[nc++].col = lampCol[(*p & 1) << 4 | (*p >> 17 & 8) | glow];
            }
            MATRIX_POP = 1;
        }
    }
    lampsDone = !missing;
    if (nc) {
        projection(60);
        MATRIX_PUSH = 0;
        MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16);
        GFX_BEGIN = GL_QUADS;
        for (int i = 0; i < nc; i++) {
            int s = 1 + ((6 + (lampNear[i].d * 45 >> 10)) * zoom >> 12), x = lampNear[i].x, y = lampNear[i].y, z = lampNear[i].z;
            int ax = (cam.r[0] + cam.u[0]) * s >> 12, ay = (cam.r[1] + cam.u[1]) * s >> 12, az = (cam.r[2] + cam.u[2]) * s >> 12;
            int bx = (cam.r[0] - cam.u[0]) * s >> 12, by = (cam.r[1] - cam.u[1]) * s >> 12, bz = (cam.r[2] - cam.u[2]) * s >> 12;
            GFX_COLOR = lampNear[i].col;
            v3(x + ax, y + ay, z + az); v3(x + bx, y + by, z + bz); v3(x - ax, y - ay, z - az); v3(x - bx, y - by, z - bz);
        }
        MATRIX_POP = 1;
    }
    projection(64);
    n += nc;
    polyCount += n >> 1;
    statLamps = n;
    lampReach = CLAMP(lampReach + (n > LAMPS + 20 ? -2 : n < LAMPS - 20), 128, 256);     // over a city they start a little nearer
}

// The surface is one layer of tiles - tarmac, lines, keys and numerals side by side.  Paint laid over tarmac as a second
// layer tears: at a grazing angle one pixel of height is many metres of depth, far more than any sensible offset.
enum { T_SURFACE, T_PAINT, T_FAINT, T_DIGIT, T_KINDS };
typedef struct { int t0, t1; s16 s0, s1; u8 kind, glyph, end, k; } Tile;     // 1/64 m along and across
#define MAX_TILE 460
static Tile tile[MAX_TILE];
static int ntile;
#define RW_UNDER 16                                         // depth advantage over the ground, 1/16 rows
#define RW_ROWS 30
static int rwH, rwT, rwSide, rwRows, rwMax;                        // camera: height over the runway plane (1/16 m), place along it, distance to the side
static void addTile(int kind, int t0, int t1, int s0, int s1, int glyph, int end)
{
    static int lt0, lt1, lk;
    if (s1 <= s0 || t1 <= t0 || ntile >= MAX_TILE) return;
    if (t0 != lt0 || t1 != lt1 || !ntile) {
        int a = abs((t0 >> 6) - rwT), b = abs((t1 >> 6) - rwT), d = a > b ? a : b;      // the far end needs the most
        lt0 = t0; lt1 = t1; lk = depthK(rwH, d > rwSide ? d : rwSide, rwRows);
        if (lk > rwMax) lk = rwMax;
    }
    tile[ntile++] = (Tile){t0, t1, s0, s1, kind, glyph, end, lk};
}

static void drawRunway(const Airfield *a, int j, float camDist)
{
    const Runway *r = &a->rw[j];
    // local unit: 1/16 m; matrix scale 16 GL units = 256 m per 1.0
    float ax = r->ax - a->x, az = r->az - a->z, dx = r->bx - r->ax, dz = r->bz - r->az;
    float L = sqrtf(dx * dx + dz * dz), ux = dx / L, uz = dz / L, w = r->width10 * 0.05f;
    float cx = FX2F(cam.pos.x) - a->x, cz = FX2F(cam.pos.z) - a->z, cy = FX2F(cam.pos.y) - a->p0;
    float ct = (cx - ax) * ux + (cz - az) * uz;             // camera position along the runway
    float cs = (cx - ax) * uz - (cz - az) * ux;
    float lift = 0.12f + camDist * 0.0012f;
    // fixed point: distances along / across in 1/64 m, corners in 1/16 m.  The direction has 13 fractional
    // bits so that a 4 km runway still fits a 32-bit product.
    int iax = (int)(ax * 16), iaz = (int)(az * 16), iux = (int)(ux * 8192), iuz = (int)(uz * 8192);
    int ip1 = (int)(a->p1 * 65536), ip2 = (int)(a->p2 * 65536);
    #define I6(v) ((int)((v) * 64))
    int iw = I6(w), iL = I6(L), il = (int)(lift * 16 + 0.5f), ict = (int)ct;
    // depth along the view axis of a point t on the centreline: d0 + t * dd (metres)
    float d0 = -((ax - cx) * cam.b[0] + (az - cz) * cam.b[2]) * (1.0f / 4096), dd = -(ux * cam.b[0] + uz * cam.b[2]) * (1.0f / 4096);
    int id0 = (int)d0, idd = (int)(dd * 1024), behind = -(20 + (int)w + (cy > 0 ? (int)cy : 0));
    #define SEEN(t0, t1) (id0 + ((((t0) >> 6) * idd) >> 10) > behind || id0 + ((((t1) >> 6) * idd) >> 10) > behind)
    float hgt = cy - a->p1 * cx - a->p2 * cz, side = fabsf(cs) > hgt ? fabsf(cs) : hgt;
    float near = ct < 0 ? -ct : ct > L ? ct - L : 0;
    if (side > near) near = side;
    bool shob = a == &airfields[0], big = r->width10 >= 280 && !r->grass;
    ntile = 0;
    if (hgt <= 0) return;                                   // cannot be seen from below
    rwH = (int)(hgt * 16); rwT = ict; rwSide = (int)fabsf(cs) - (int)w; rwRows = RW_ROWS; rwMax = 61;
    if (near > 2600) {                                      // too far to make out any markings
        for (int i = 0; i < 8; i++)
            if (SEEN(iL * i / 8, iL * (i + 1) / 8)) addTile(T_SURFACE, iL * i / 8, iL * (i + 1) / 8, -iw, iw, 0, 0);
    } else {
        int ez = I6(big ? 50 : 20);                         // painted zone at each end
        for (int e = 0; e < 2; e++) {
            int t0, t1;
            #define ROW(o0, o1) (t0 = e ? iL - I6(o1) : I6(o0), t1 = e ? iL - I6(o0) : I6(o1), SEEN(t0, t1))
            if (r->grass) {                                 // white L at each corner
                int leg = I6(1.2f), arm = I6(5);
                if (ROW(0, 1.2f)) {
                    addTile(T_PAINT, t0, t1, -iw, arm - iw, 0, 0); addTile(T_SURFACE, t0, t1, arm - iw, iw - arm, 0, 0); addTile(T_PAINT, t0, t1, iw - arm, iw, 0, 0);
                }
                if (ROW(1.2f, 5)) {
                    addTile(T_PAINT, t0, t1, -iw, leg - iw, 0, 0); addTile(T_SURFACE, t0, t1, leg - iw, iw - leg, 0, 0); addTile(T_PAINT, t0, t1, iw - leg, iw, 0, 0);
                }
                if (ROW(5, 11)) addTile(T_SURFACE, t0, t1, -iw, iw, 0, 0);
            } else {
                if (ROW(0, 1.6f)) addTile(T_PAINT, t0, t1, -iw, iw, 0, 0);
                if (big) {
                    if (ROW(1.6f, 6)) addTile(T_SURFACE, t0, t1, -iw, iw, 0, 0);
                    if (ROW(6, 30)) {                       // piano keys
                        int k = iw / 8, s = -(k * 15 >> 1);     // eight, four each side of the centreline
                        addTile(T_SURFACE, t0, t1, -iw, s, 0, 0);
                        for (int i = 0; i < 8; i++, s += k * 2) {
                            addTile(T_PAINT, t0, t1, s, s + k, 0, 0);
                            addTile(T_SURFACE, t0, t1, s + k, i == 7 ? iw : s + 2 * k, 0, 0);
                        }
                    }
                    if (ROW(30, 36)) addTile(T_SURFACE, t0, t1, -iw, iw, 0, 0);
                } else if (ROW(1.6f, 11)) addTile(T_SURFACE, t0, t1, -iw, iw, 0, 0);
            }
            if (big ? ROW(36, 50) : ROW(11, 20)) {          // numerals, read when landing over this end
                int num = e ? r->hi : r->lo, dw = I6(big ? 4.2f : 3), in = dw / 8, out = in + dw;
                addTile(T_SURFACE, t0, t1, -iw, -out, 0, 0);
                addTile(T_DIGIT, t0, t1, -out, -in, e ? num / 10 : num % 10, e);
                addTile(T_SURFACE, t0, t1, -in, in, 0, 0);
                addTile(T_DIGIT, t0, t1, in, out, e ? num % 10 : num / 10, e);
                addTile(T_SURFACE, t0, t1, out, iw, 0, 0);
            }
            #undef ROW
        }
        int stop = iL - ez;
        for (int t = ez; t < stop;) {
            int d = (t >> 6) - ict, n;
            if (d < 0) d = -d;
            if (side > d) d = (int)side;
            bool fine = d < 420;
            if (r->grass) n = d < 60 ? (t / 1280 + 1) * 1280 : d < 200 ? (t / 2560 + 1) * 2560 : (t / 5120 + 1) * 5120;
            else if (fine) n = (t / 1920 + 1) * 1920;       // 30 m of line, 30 m of gap
            else {                                          // longer rows further away
                int len = d < 800 ? 3840 : d < 1600 ? 7680 : 15360;
                n = (t / len + 1) * len;
                if (n - t < len / 2) n += len;
            }
            if (stop - n < 640) n = stop;
            if (SEEN(t, n)) {
                int hw = shob ? 22 : 29, el = 22;
                if (d > 150) hw += hw / 2, el = 38;
                if (d > 500) hw = 64, el = 64;
                bool dash = fine ? !((t / 1920) & 1) : true;
                if (r->grass) addTile(T_SURFACE, t, n, -iw, iw, 0, 0);
                else {
                    if (d > 1300) el = 0;
                    addTile(fine ? T_PAINT : T_FAINT, t, n, -iw, el - iw, 0, 0);
                    if (dash) {
                        addTile(T_SURFACE, t, n, el - iw, -hw, 0, 0);
                        addTile(fine ? T_PAINT : T_FAINT, t, n, -hw, hw, 0, 0);
                        addTile(T_SURFACE, t, n, hw, iw - el, 0, 0);
                    } else addTile(T_SURFACE, t, n, el - iw, iw - el, 0, 0);
                    addTile(fine ? T_PAINT : T_FAINT, t, n, iw - el, iw, 0, 0);
                }
            }
            t = n;
        }
    }
    int top = ntile;
    if (near <= 2600) {                                     // a plain strip beneath, jointed elsewhere, so that hairline gaps show tarmac
        int unit = I6(r->grass ? 80 : 60), off = I6(15);
        rwRows = RW_UNDER; rwMax = 63;
        for (int t = 0; t < iL;) {
            int d = (t >> 6) - ict, u = d > -90 && d < 90 ? unit / 2 : d > 700 || d < -760 ? unit * 4 : unit, n = ((t - off + u) / u) * u + off;
            if (n > iL - I6(12)) n = iL;
            if (SEEN(t, n)) addTile(T_SURFACE, t, n, -iw, iw, 0, 0);
            t = n;
        }
    }
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(3));
    objReset();
    int lastK = 64, t0 = -1, t1 = -1, x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    for (int kind = 0; kind < T_KINDS; kind++) {
        static const u16 tar[T_KINDS] = {RGB15(26, 26, 27), RGB15(30, 30, 29), RGB15(24, 24, 24), RGB15(30, 30, 29)};
        static const u16 grs[T_KINDS] = {RGB15(29, 31, 27), RGB15(28, 30, 26), RGB15(28, 30, 26), RGB15(29, 31, 27)};
        setObjTex(kind == T_SURFACE ? (r->grass ? TEX_GRASS : TEX_RUNWAY) : kind == T_DIGIT ? TEX_DIGITS : TEX_NONE);
        if (kind == T_DIGIT) GFX_PAL_FORMAT = (r->grass ? PAL_DIGIT_GRASS : PAL_DIGIT_TAR) * 2;
        GFX_COLOR = mulColour(objTint, r->grass ? grs[kind] : tar[kind]);
        GFX_BEGIN = GL_QUADS;
        for (int i = 0; i < ntile; i++) {
            const Tile *q = &tile[i];
            int h = i < top ? il + 1 : il - 1;
            if (q->kind != kind) continue;
            if (q->k != lastK) projection(lastK = q->k);
            int u0 = q->s0 + iw, u1 = q->s1 + iw, v0 = q->t0 & 2047, v1 = v0 + q->t1 - q->t0;    // 4 texels per metre
            if (kind == T_DIGIT) {
                int u = (q->glyph & 7) * 256, v = (q->glyph >> 3) * 512;
                u0 = q->end ? u : u + 255; u1 = q->end ? u + 255 : u; v0 = q->end ? v : v + 511; v1 = q->end ? v + 511 : v;
            }
            if (q->t0 != t0) t0 = q->t0, x0 = iax + ((iux * t0) >> 15), z0 = iaz + ((iuz * t0) >> 15);      // (rows of tiles share these)
            if (q->t1 != t1) t1 = q->t1, x1 = iax + ((iux * t1) >> 15), z1 = iaz + ((iuz * t1) >> 15);
            int ax0 = (iuz * q->s0) >> 15, az0 = (iux * q->s0) >> 15, ax1 = (iuz * q->s1) >> 15, az1 = (iux * q->s1) >> 15;
            #define CORNER(u, v, x, z) do { int _x = (x), _z = (z); GFX_TEX_COORD = TEXTURE_PACK(u, v); v3(_x, ((ip1 * _x + ip2 * _z) >> 16) + h, _z); } while (0)
            CORNER(u0, v0, x0 + ax0, z0 - az0); CORNER(u1, v0, x0 + ax1, z0 - az1);
            CORNER(u1, v1, x1 + ax1, z1 - az1); CORNER(u0, v1, x1 + ax0, z1 - az0);
        }
    }
    polyCount += ntile;
    objReset();
    projection(64);
    if (r->grass) return;
    float zoom = 4096.0f / cam.fovScale;                    // keep points of light small through a long lens
    // lights: edge, threshold, and a PAPI (Shobdon has its two-light APAPI on 26 only)
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(4) | BIT(13) | lampFog);
    GFX_TEX_FORMAT = 0;
    GFX_BEGIN = GL_QUADS;
    #define LT(t, s, h, col) do { float _x = ax + ux * (t) + uz * (s), _z = az + uz * (t) - ux * (s); \
        float _d = fabsf(_x - cx) + fabsf(_z - cz); int _s = 1 + (int)((3 + _d * 0.030f) * zoom); \
        light((int)(_x * 16), (int)((a->p1 * _x + a->p2 * _z + (h)) * 16), (int)(_z * 16), _s, col); } while (0)
    if (sky->night) {
        int m = CLAMP((int)(L / 60), 6, 30), icx = (int)(cx * 16), icz = (int)(cz * 16), izoom = (int)(zoom * 256);
        for (int i = 0; i <= m; i++) {
            int t = iL * i / m;
            if (!SEEN(t, t)) continue;
            for (int e = -1; e <= 1; e += 2) {
                int s = e * (iw + I6(2)), x = iax + ((iux * t) >> 15) + ((iuz * s) >> 15), z = iaz + ((iuz * t) >> 15) - ((iux * s) >> 15);
                int d = (abs(x - icx) + abs(z - icz)) >> 4;
                light(x, ((ip1 * x + ip2 * z) >> 16) + 8, z, 1 + (((768 + (d * 123 >> 4)) * izoom) >> 16), RGB15(31, 30, 22));
            }
        }
        bool fromA = ct < L / 2;
        for (float s = -w; s <= w + 0.1f; s += w / 2) {
            LT(-2.0f, s, 0.4f, fromA ? RGB15(4, 31, 8) : RGB15(31, 4, 2));
            LT(L + 2.0f, s, 0.4f, fromA ? RGB15(31, 4, 2) : RGB15(4, 31, 8));
        }
    }
    for (int e = 0; e < 2; e++) {
        if (shob ? !e : L < 900) continue;
        float t0 = shob ? 130 : 280, dist = e ? ct - (L - t0) : t0 - ct;   // distance out from the unit
        if (dist < 40 || dist > 7000) continue;
        float s = e ? 1.0f : -1.0f;                         // left-hand side as seen on approach
        float px = ax + ux * (e ? L - t0 : t0), pz = az + uz * (e ? L - t0 : t0);
        float ang = (cy - a->p1 * px - a->p2 * pz) / dist * DEG;
        int cnt = shob ? 2 : 4;
        float mid = shob ? 3.5f : 3.0f;
        for (int k = 0; k < cnt; k++) {
            float lim = mid + (shob ? (k ? -0.25f : 0.25f) : (1.5f - k) * 0.33f);
            float off = w + 9 + k * (shob ? 6 : 9);
            LT(e ? L - t0 : t0, s * off, 0.8f, ang > lim ? RGB15(31, 31, 31) : RGB15(31, 3, 3));
        }
    }
}

#define V16(x, y, z) v3(x, y, z)
#define TC(u, v) (GFX_TEX_COORD = (u32)(u) << 4 | (u32)(v) << 20)
static int eyeX, eyeY, eyeZ;                                // the camera, in the units of the buildings
static void drawBuilding(int x, int y, int z, int cs, int sn, int hl, int hw, int eave, int rise, int wall, int gable, int roof,
                  u16 wallCol, u16 roofCol)
{
    // corners: +-hl along (cs, sn), +-hw along (-sn, cs); all in chunk units (32 per metre)
    int ax = (hl * cs) >> 12, az = (hl * sn) >> 12, bx = (-hw * sn) >> 12, bz = (hw * cs) >> 12;
    int cx[4] = {x - ax - bx, x + ax - bx, x + ax + bx, x - ax + bx};
    int cz[4] = {z - az - bz, z + az - bz, z + az + bz, z - az + bz};
    int y1 = y + eave, y2 = y1 + rise;
    int y0 = y - 48;                                        // sink foundations into slopes
    u16 dark = mulColour(wallCol, RGB15(24, 24, 25));
    int us = (hl >> 6) + 1, vs = (hw >> 6) + 1;             // one 32-texel tile per ~4 m
    if (us > 12) us = 12;
    if (vs > 8) vs = 8;
    if (wall == TEX_SHED) { us = (us + 1) >> 1; vs = (vs + 1) >> 1; }     // broad ribs: narrow ones shimmer
    int eu = ((eyeX - x) * cs + (eyeZ - z) * sn) >> 12, ev = ((eyeZ - z) * cs - (eyeX - x) * sn) >> 12;
    bool seen[4] = {ev < -hw, eu > hl, ev > hw, eu < -hl};
    if (!seen[0] && !seen[1] && !seen[2] && !seen[3]) seen[0] = seen[1] = seen[2] = seen[3] = true;      // from inside or above
    setObjTex(wall);
    GFX_BEGIN = GL_QUADS;
    int uw = texInfo[wall].w, vh = texInfo[wall].h;
    for (int s = 0; s < 4; s++) {
        if (!seen[s]) continue;
        if ((s & 1) && gable != wall) { setObjTex(gable); uw = texInfo[gable].w; vh = texInfo[gable].h; }
        else if (!(s & 1)) { setObjTex(wall); uw = texInfo[wall].w; vh = texInfo[wall].h; }
        int e = (s + 1) & 3, rep = (s & 1) ? (gable != wall ? 1 : vs) : us;
        GFX_COLOR = (s == 0 || s == 1) ? dark : wallCol;
        TC(rep * uw, 0); V16(cx[s], y1, cz[s]);
        TC(0, 0); V16(cx[e], y1, cz[e]);
        TC(0, vh); V16(cx[e], y0, cz[e]);
        TC(rep * uw, vh); V16(cx[s], y0, cz[s]);
    }
    polyCount += 3;
    setObjTex(roof);
    if (rise <= 0) {
        GFX_COLOR = roofCol;
        for (int s = 3; s >= 0; s--) { TC((s & 1) * 32, (s >> 1) * 32); V16(cx[s], y1, cz[s]); }
        polyCount++;
        return;
    }
    int rx0 = x - ax, rz0 = z - az, rx1 = x + ax, rz1 = z + az;
    GFX_COLOR = roofCol;
    TC(0, 32); V16(cx[3], y1, cz[3]); TC(us * 32, 32); V16(cx[2], y1, cz[2]);
    TC(us * 32, 0); V16(rx1, y2, rz1); TC(0, 0); V16(rx0, y2, rz0);
    GFX_COLOR = mulColour(roofCol, RGB15(25, 25, 26));
    TC(0, 32); V16(cx[1], y1, cz[1]); TC(us * 32, 32); V16(cx[0], y1, cz[0]);
    TC(us * 32, 0); V16(rx0, y2, rz0); TC(0, 0); V16(rx1, y2, rz1);
    // gable ends
    polyCount += 3;
    if (!seen[1] && !seen[3]) return;
    setObjTex(gable == wall ? wall : roof);
    GFX_BEGIN = GL_TRIANGLES;
    if (seen[3]) { GFX_COLOR = wallCol;
    TC(0, 8); V16(cx[0], y1, cz[0]); TC(16, 8); V16(cx[3], y1, cz[3]); TC(8, 0); V16(rx0, y2, rz0); }
    if (seen[1]) { GFX_COLOR = dark;
    TC(0, 8); V16(cx[2], y1, cz[2]); TC(16, 8); V16(cx[1], y1, cz[1]); TC(8, 0); V16(rx1, y2, rz1); }
    GFX_BEGIN = GL_QUADS;
}

static void windsock(int x, int y, int z)
{
    GFX_TEX_FORMAT = 0;
    objReset();
    int h = 7 * 32;
    GFX_BEGIN = GL_QUADS;
    GFX_COLOR = mulColour(objTint, RGB15(28, 28, 28));
    int rx = cam.side[0] >> 9, rz = cam.side[2] >> 9;
    v3(x - rx, y + h, z - rz); v3(x - rx, y, z - rz); v3(x + rx, y, z + rz); v3(x + rx, y + h, z + rz);
    v3(x - rx * 14, y + h + 6, z - rz * 14); v3(x - rx * 14, y + h, z - rz * 14); v3(x + rx * 14, y + h, z + rz * 14); v3(x + rx * 14, y + h + 6, z + rz * 14);     // the crossbar with its lamps
    float s = wx.w ? wx.w->windKt / 22.0f : 0;
    float dx = -fSin(wx.dir), dz = fCos(wx.dir), droop = 1 - CLAMP(s, 0, 1);
    float L = 3.6f * 32, hx = dx * L * (1 - 0.75f * droop), hz = dz * L * (1 - 0.75f * droop), hy = -L * 0.85f * droop;
    for (int i = 0; i < 4; i++) {
        float a = i / 4.0f, b = (i + 1) / 4.0f, ra = 20 - 10 * a, rb = 20 - 10 * b;
        GFX_COLOR = mulColour(objTint, i & 1 ? RGB15(31, 31, 31) : RGB15(31, 12, 2));
        int ax = x + (int)(hx * a), ay = y + h + (int)(hy * a), az = z + (int)(hz * a);
        int bx = x + (int)(hx * b), by = y + h + (int)(hy * b), bz = z + (int)(hz * b);
        v3(ax, ay + ra, az); v3(ax, ay - ra, az); v3(bx, by - rb, bz); v3(bx, by + rb, bz);
        int sx = (int)(-dz * ra), sz = (int)(dx * ra), tx = (int)(-dz * rb), tz = (int)(dx * rb);
        v3(ax + sx, ay, az + sz); v3(ax - sx, ay, az - sz); v3(bx - tx, by, bz - tz); v3(bx + tx, by, bz + tz);
    }
    polyCount += 9;
}

static void nissen(const Struct *s, int y)
{
    int cs = cosLerp(s->ang), sn = sinLerp(s->ang);
    int ax = (s->hl * cs) >> 12, az = (s->hl * sn) >> 12;
    setObjTex(TEX_SHED);                                    // black corrugated iron
    int px[2] = {0, 0}, pz[2] = {0, 0}, py = 0;
    for (int i = 0; i <= 6; i++) {
        int a = i * 2731, c = (cosLerp(a) * s->hw) >> 12, h = (sinLerp(a) * s->h) >> 12;
        int ox = (-c * sn) >> 12, oz = (c * cs) >> 12;
        int x0 = s->x - ax + ox, z0 = s->z - az + oz, x1 = s->x + ax + ox, z1 = s->z + az + oz;
        if (i) {
            GFX_BEGIN = GL_QUADS;
            GFX_COLOR = mulColour(mulColour(objTint, i > 1 && i < 6 ? RGB15(8, 8, 9) : RGB15(6, 6, 7)), RGB15(31, 31, 31));
            GFX_TEX_COORD = TEXTURE_PACK(0, 0); v3(px[0], py, pz[0]);
            GFX_TEX_COORD = TEXTURE_PACK(2048, 0); v3(px[1], py, pz[1]);
            GFX_TEX_COORD = TEXTURE_PACK(2048, 256); v3(x1, y + h, z1);
            GFX_TEX_COORD = TEXTURE_PACK(0, 256); v3(x0, y + h, z0);
        }
        px[0] = x0; pz[0] = z0; px[1] = x1; pz[1] = z1; py = y + h;
    }
    setObjTex(TEX_NONE);
    GFX_COLOR = mulColour(objTint, RGB15(29, 29, 30));      // white end walls
    for (int e = -1; e <= 1; e += 2) {
        int cx = s->x + e * ax, cz = s->z + e * az, wx_ = (-s->hw * sn) >> 12, wz = (s->hw * cs) >> 12;
        GFX_BEGIN = GL_QUADS;
        v3(cx + wx_, y, cz + wz); v3(cx + wx_ * 7 / 10, y + s->h * 7 / 10, cz + wz * 7 / 10);
        v3(cx - wx_ * 7 / 10, y + s->h * 7 / 10, cz - wz * 7 / 10); v3(cx - wx_, y, cz - wz);
        GFX_BEGIN = GL_TRIANGLES;
        v3(cx + wx_ * 7 / 10, y + s->h * 7 / 10, cz + wz * 7 / 10); v3(cx, y + s->h, cz); v3(cx - wx_ * 7 / 10, y + s->h * 7 / 10, cz - wz * 7 / 10);
    }
    polyCount += 10;
}

static void part(int x, int y, int z, int cs, int sn, int hl, int hw, int h, u16 wall, u16 top)      // a box, and only those of its sides that can be seen
{
    int ax = (hl * cs) >> 12, az = (hl * sn) >> 12, bx = (-hw * sn) >> 12, bz = (hw * cs) >> 12, y1 = y + h;
    int cx[4] = {x - ax - bx, x + ax - bx, x + ax + bx, x - ax + bx}, cz[4] = {z - az - bz, z + az - bz, z + az + bz, z - az + bz};
    int u = ((eyeX - x) * cs + (eyeZ - z) * sn) >> 12, v = ((eyeZ - z) * cs - (eyeX - x) * sn) >> 12;
    const bool seen[4] = {v < -hw, u > hl, v > hw, u < -hl};
    for (int s = 0; s < 4; s++) {
        if (!seen[s]) continue;
        int e = (s + 1) & 3;
        GFX_COLOR = s < 2 ? mulColour(wall, RGB15(24, 24, 25)) : wall;
        v3(cx[s], y1, cz[s]); v3(cx[e], y1, cz[e]); v3(cx[e], y, cz[e]); v3(cx[s], y, cz[s]);
        polyCount++;
    }
    if (eyeY <= y1) return;
    GFX_COLOR = top;
    for (int s = 3; s >= 0; s--) v3(cx[s], y1, cz[s]);
    polyCount++;
}

// Shobdon's tower: a thin black base, a balcony all round, and a teal cab that leans outwards under a roof rising to the south
static void tower(const Struct *s, int y, int cs, int sn, int depth, u16 wall, u16 roof)
{
    static const s16 wide[4] = {256, 276, 328, 350}, north[4] = {130, 164, 204, 222}, south[4] = {130, 164, 226, 250};
    const u16 rail = mulColour(objTint, RGB15(22, 25, 25)), dark = mulColour(objTint, RGB15(5, 5, 6));
    setObjTex(TEX_NONE);
    GFX_BEGIN = GL_QUADS;
    part(s->x, y - 48, s->z, cs, sn, s->hl * 7 / 8, s->hw * 7 / 8, 48 + 125, dark, dark);
    part(s->x, y + 124, s->z, cs, sn, s->hl + 36, s->hw + 36, 6, rail, rail);
    int px[4], py[4], pz[4];
    for (int k = 0; k < 4; k++) {
        int hl = s->hl * wide[k] >> 8, hw = s->hw * wide[k] >> 8, ax = (hl * cs) >> 12, az = (hl * sn) >> 12, bx = (-hw * sn) >> 12, bz = (hw * cs) >> 12;
        int x[4] = {s->x - ax - bx, s->x + ax - bx, s->x + ax + bx, s->x - ax + bx}, z[4] = {s->z - az - bz, s->z + az - bz, s->z + az + bz, s->z - az + bz};
        int h[4] = {y + north[k], y + north[k], y + south[k], y + south[k]};
        for (int q = 0; q < 4 && k; q++) {
            int e = (q + 1) & 3;
            u16 c = k == 2 ? mulColour(objTint, RGB15(9, 14, 17)) : wall;
            GFX_COLOR = q < 2 ? mulColour(c, RGB15(24, 24, 25)) : c;
            v3(x[q], h[q], z[q]); v3(x[e], h[e], z[e]); v3(px[e], py[e], pz[e]); v3(px[q], py[q], pz[q]);
        }
        memcpy(px, x, sizeof px); memcpy(py, h, sizeof py); memcpy(pz, z, sizeof pz);
    }
    GFX_COLOR = roof;
    for (int q = 3; q >= 0; q--) v3(px[q], py[q], pz[q]);
    polyCount += 13;
    if (depth > 160) return;
    #define ON(u, v) s->x + (((u) * cs - (v) * sn) >> 12), y, s->z + (((u) * sn + (v) * cs) >> 12)
    #define AT(u, v, up, l, w, h, c) do { int q_[3] = {ON(u, v)}; part(q_[0], q_[1] + (up), q_[2], cs, sn, l, w, h, c, c); } while (0)
    for (int e = -1; e <= 1; e += 2) {                      // the rail
        AT(0, e * (s->hw + 34), 158, s->hl + 36, 1, 3, rail);
        AT(e * (s->hl + 34), 0, 158, 1, s->hw + 36, 3, rail);
    }
    AT(18, s->hw + 38, 134, 26, 2, 22, mulColour(objTint, RGB15(30, 25, 4)));      // the board with the runway in use
    for (int e = -1; e <= 1; e++) AT(e * 40, e * 12 - 20, 215, 1, 1, 96 - e * 22, dark);      // aerials
    #undef AT
    #undef ON
}

// Aircraft based at Shobdon, on the grass and the apron: the model from close by, and further away a few pixels in its shape
static const s16 park[7][3] = {{75, -122, 700}, {118, -127, 1400}, {160, -133, 300}, {205, -138, 1000}, {262, -146, 500}, {6, -178, -9000}, {-8, -196, -5200}};
static void parked(const Airfield *a, bool model)           // (the shapes in the units of the buildings)
{
    for (int i = 0; i < 7; i++) {
        int x = park[i][0], z = park[i][1], ex = x - (eyeX >> 5), ey = -(eyeY >> 5), ez = z - (eyeZ >> 5);
        int ahead = -(ex * cam.b[0] + ey * cam.b[1] + ez * cam.b[2]) >> 12, side = (ex * cam.r[0] + ey * cam.r[1] + ez * cam.r[2]) >> 12;
        if (ahead < -10 || ahead > 900 || (side < 0 ? -side : side) > ahead + 15 || (ahead < 180) != model) continue;      // out of the picture
        float y = a->p1 * x + a->p2 * z, hdg = 2.9f + park[i][2] * 0.0002f;
        if (model) { modelDraw(8 + (i & 1), a->x + x, a->p0 + y + 1.1f, a->z + z, hdg); continue; }
        int fx = (int)(fSin(hdg) * 32), fz = (int)(-fCos(hdg) * 32), h = (int)(y * 32);
        x *= 32; z *= 32;
        setObjTex(TEX_NONE);
        GFX_BEGIN = GL_QUADS;
        GFX_COLOR = mulColour(objTint, RGB15(30, 30, 30));
        #define AT(ahead, right, up) v3(x + (fx * (ahead) - fz * (right)) / 8, h + (up) * 4, z + (fz * (ahead) + fx * (right)) / 8)
        AT(7, -43, 9); AT(7, 43, 9); AT(-6, 43, 9); AT(-6, -43, 9);                      // wing, body, fin (1/8 m)
        AT(18, 0, 5); AT(18, 0, 12); AT(-36, 0, 12); AT(-36, 0, 8);
        AT(-28, 0, 12); AT(-34, 0, 21); AT(-40, 0, 21); AT(-38, 0, 10);
        #undef AT
        polyCount += 3;
    }
}

static void drawStructures(const Airfield *a, float camDist)
{
    objReset();
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(6));
    int cxu = (int)((FX2F(cam.pos.x) - a->x) * 32), czu = (int)((FX2F(cam.pos.z) - a->z) * 32);
    int ip1 = (int)(a->p1 * 65536), ip2 = (int)(a->p2 * 65536);
    eyeX = cxu; eyeY = (int)((FX2F(cam.pos.y) - a->p0) * 32); eyeZ = czu;
    for (int i = 0; i < a->nst; i++) {
        const Struct *s = &structs[a->first + i];
        if (s->kind == 7 && camDist > 900) continue;
        int dx = (s->x - cxu) >> 5, dz = (s->z - czu) >> 5, depth = -(dx * cam.b[0] + dz * cam.b[2]) >> 12;
        if (s->kind == 7) {                                 // details: as long as they are more than a pixel
            int size = s->hl > s->hw ? s->hl : s->hw;
            if (s->h > size * 2) size = s->h >> 1;
            if (depth > size * 9 || depth > 300 || depth < -8) continue;
        }
        if (depth < -70 && cam.b[1] < 2500 && cam.b[1] > -2500) continue;
        int side = (dx * cam.r[0] + dz * cam.r[2]) >> 12;
        if ((side < 0 ? -side : side) > (depth < 0 ? 0 : depth) + 110) continue;
        int big = s->hl + s->h * 2;
        if (depth > 500 && big < depth) continue;           // drop small things at a distance
        int y = (ip1 * s->x + ip2 * s->z) >> 16;
        int cs = cosLerp(s->ang), sn = sinLerp(s->ang);
        u16 wc = mulColour(s->wall, objTint), rc = mulColour(season == WINTER && s->kind < 3 ? SNOW : s->roof, objTint);
        switch (s->kind) {
        case 0: drawBuilding(s->x, y, s->z, cs, sn, s->hl, s->hw, s->h, s->rise, TEX_NONE, TEX_NONE, TEX_NONE, wc, rc); break;
        case 1:
            if (s->var) {                                   // Shobdon's: ribbed walls, but not too far off, and plain roofs (their ribs would shimmer)
                const u16 mean = RGB15(24, 25, 25);
                int wall = depth > 130 ? TEX_NONE : TEX_SHED;
                drawBuilding(s->x, y, s->z, cs, sn, s->hl, s->hw, s->h, s->rise, wall, wall, TEX_NONE, wall == TEX_NONE ? mulColour(wc, mean) : wc, season == WINTER ? rc : mulColour(rc, mean));
            } else drawBuilding(s->x, y, s->z, cs, sn, s->hl, s->hw, s->h, s->rise, TEX_HANGAR_WALL, TEX_HANGAR_DOOR, season == WINTER ? TEX_NONE : TEX_BARN, mulColour(objTint, RGB15(31, 31, 31)), rc);
            break;
        case 2:                                             // tower: narrow dark base, glazed cab leaning out over it
            if (s->var) { tower(s, y, cs, sn, depth, wc, rc); break; }
            drawBuilding(s->x, y, s->z, cs, sn, s->hl, s->hw, s->h * 5 / 9, 0, TEX_NONE, TEX_NONE, TEX_NONE, mulColour(RGB15(7, 7, 8), objTint), rc);
            drawBuilding(s->x, y + s->h * 5 / 9 + 48, s->z, cs, sn, s->hl * 5 / 4, s->hw * 5 / 4, s->h * 4 / 9, 0, TEX_TOWER, TEX_TOWER, TEX_NONE,
                         mulColour(RGB15(31, 31, 31), objTint), rc);
            break;
        case 3: nissen(s, y); break;
        case 4:
            setObjTex(TEX_NONE);
            GFX_BEGIN = GL_QUADS;
            part(s->x, y - 48, s->z, cs, sn, s->hl, s->hw, s->h + 48, wc, rc);      // (its foot sunk into the slope)
            break;
        case 5: if (depth < 900) windsock(s->x, y, s->z); objReset(); break;
        case 6:
            if (depth > 500) break;
            drawBuilding(s->x, y, s->z, 4096, 0, 5, 5, s->h, 0, TEX_NONE, TEX_NONE, TEX_NONE, wc, rc);
            break;
        case 7:
            setObjTex(TEX_NONE);
            GFX_BEGIN = GL_QUADS;
            part(s->x, y + s->var * 4, s->z, cs, sn, s->hl, s->hw, s->h, wc, rc);
            break;
        }
    }
    if (a == &airfields[0]) parked(a, false);
}

void airfieldsDraw(void)
{
    float cx = FX2F(cam.pos.x), cz = FX2F(cam.pos.z);
    for (int i = 0; i < numAirfields; i++) {
        const Airfield *a = &airfields[i];
        int ix = (int)a->x - (cam.pos.x >> 12), iz = (int)a->z - (cam.pos.z >> 12), far = sky->night ? 9000 : 6500;
        if (ix > far || ix < -far || iz > far || iz < -far) continue;       // (most of them: no arithmetic wasted)
        float dx = a->x - cx, dz = a->z - cz, d = sqrtf(dx * dx + dz * dz);
        if (d > far) continue;
        if (-(dx * cam.b[0] + dz * cam.b[2]) < -4096.0f * 1900) continue;
        for (int j = a->nrw - 1; j >= 0; j--) {
            const Runway *r = &a->rw[j];
            float mx = (r->ax + r->bx) * 0.5f - cx, mz = (r->az + r->bz) * 0.5f - cz, rd = sqrtf(mx * mx + mz * mz);
            if (rd > 3500 && r->grass) continue;
            MATRIX_PUSH = 0;
            MATRIX_TRANSLATE = (s32)(dx * 256); MATRIX_TRANSLATE = (s32)(a->p0 * 256) - (cam.pos.y >> 4); MATRIX_TRANSLATE = (s32)(dz * 256);
            MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16);
            float hl = 0.5f * sqrtf((r->bx - r->ax) * (r->bx - r->ax) + (r->bz - r->az) * (r->bz - r->az));
            drawRunway(a, j, rd > hl ? rd - hl : 0);
            MATRIX_POP = 1;
        }
        if (d < 3200) {
            MATRIX_PUSH = 0;
            MATRIX_TRANSLATE = (s32)(dx * 256); MATRIX_TRANSLATE = (s32)(a->p0 * 256) - (cam.pos.y >> 4); MATRIX_TRANSLATE = (s32)(dz * 256);
            MATRIX_SCALE = inttof32(8); MATRIX_SCALE = inttof32(8); MATRIX_SCALE = inttof32(8);
            drawStructures(a, d);
            MATRIX_POP = 1;
            if (i == 0) parked(a, true);
        }
    }
}

#pragma GCC pop_options
bool obstacleHit(float x, float y, float z, float rad)
{
    int ix = (int)(x + WORLD_HALF), iz = (int)(z + WORLD_HALF);
    for (int q = 0; q < 4; q++) {                           // trees and houses of the chunks around the aircraft
        int ci = (ix + (q & 1 ? 64 : -64)) >> 9, cj = (iz + (q & 2 ? 64 : -64)) >> 9;
        if (((q & 1) && (ix - 64) >> 9 == ci) || ((q & 2) && (iz - 64) >> 9 == cj)) continue;
        const ObjSlot *s = objectsAt(ci, cj);
        if (!s) continue;
        float lx = (x + WORLD_HALF - ci * CHUNK_M) * 32, lz = (z + WORLD_HALF - cj * CHUNK_M) * 32, low = (y - rad * 0.5f) * 32, R = rad * 32;
        if (low > s->top + 1000) continue;
        for (int k = 0; k < s->nb; k++) {
            const Bld *b = &s->b[k];
            if (low > b->y[0] + b->ridge) continue;
            float dx = lx - b->x, dz = lz - b->z, aa = (float)(b->ax * b->ax + b->az * b->az), bb = (float)(b->bx * b->bx + b->bz * b->bz);
            float u = fabsf(dx * b->ax + dz * b->az), v = fabsf(dx * b->bx + dz * b->bz);       // distance along each side, times its half length
            if (u < aa + R * fSqrt(aa) && v < bb + R * fSqrt(bb)) return true;
        }
        for (int k = 0; k < s->nt; k++) {
            const Tree *t = &s->t[k];
            float dx = lx - t->x, dz = lz - t->z, r = R + t->h * 2;
            if (t->type != OBJ_BUSH && low < t->y[0] + t->h * 8 && dx * dx + dz * dz < r * r) return true;
        }
    }
    const Airfield *a = nearestAirfield(x, z, NULL);
    for (int i = 0; i < a->nst; i++) {
        const Struct *s = &structs[a->first + i];
        if (s->kind >= 5) continue;
        float dx = x - a->x - s->x * 0.03125f, dz = z - a->z - s->z * 0.03125f;
        float reach = (s->hl + s->hw) * 0.03125f + rad;
        if (dx * dx + dz * dz > reach * reach) continue;
        float c = cosLerp(s->ang) / 4096.0f, n = sinLerp(s->ang) / 4096.0f;
        float u = dx * c + dz * n, v = -dx * n + dz * c;
        float g = a->p0 + a->p1 * s->x * 0.03125f + a->p2 * s->z * 0.03125f;
        if (fabsf(u) < s->hl * 0.03125f + rad && fabsf(v) < s->hw * 0.03125f + rad && y - rad * 0.4f < g + (s->h + s->rise) * 0.03125f)
            return true;
    }
    if (a == &airfields[0] && y < a->p0 + 12)               // the parked aircraft
        for (int i = 0; i < 7; i++) {
            float dx = x - a->x - park[i][0], dz = z - a->z - park[i][1];
            if (dx * dx + dz * dz < (rad + 3) * (rad + 3) && y - rad * 0.4f < a->p0 + a->p1 * park[i][0] + a->p2 * park[i][1] + 2.5f) return true;
        }
    return false;
}

ONCE int airfieldHangars(const Airfield *a, fvec *at, int max)
{
    int n = 0;
    s32 last = 1 << 30;
    while (n < max) {
        const Struct *b = NULL;
        s32 size = 0;
        for (int i = 0; i < a->nst; i++) {
            const Struct *s = &structs[a->first + i];
            s32 area = (s->hl * s->hw >> 4) * 64 + i;       // (no two alike)
            bool apart = true;                              // one stick of bombs should not take two
            for (int j = 0; j < n; j++) { float dx = at[j].x - a->x - s->x * 0.03125f, dz = at[j].z - a->z - s->z * 0.03125f; apart &= dx * dx + dz * dz > 70.0f * 70.0f; }
            if (s->kind == 1 && apart && area < last && area > size) size = area, b = s;
        }
        if (!b) break;
        last = size;
        float x = b->x * 0.03125f, z = b->z * 0.03125f;
        at[n++] = (fvec){a->x + x, a->p0 + a->p1 * x + a->p2 * z + b->h * 0.03125f, a->z + z};
    }
    return n;
}

// ---------------------------------------------------------------- aircraft
void loadModelMatrix(float x, float y, float z, fvec r, fvec u, fvec f)
{
    MATRIX_TRANSLATE = (s32)((x - FX2F(cam.pos.x)) * 256); MATRIX_TRANSLATE = (s32)((y - FX2F(cam.pos.y)) * 256);
    MATRIX_TRANSLATE = (s32)((z - FX2F(cam.pos.z)) * 256);
    const float m[9] = {r.x, r.y, r.z, u.x, u.y, u.z, -f.x, -f.y, -f.z};
    for (int i = 0; i < 9; i++) MATRIX_MULT3x3 = (s32)(m[i] * 4096);
    MATRIX_SCALE = 1024; MATRIX_SCALE = 1024; MATRIX_SCALE = 1024;      // 1.0 = 4 m = 1/4 GL unit
}

static u32 modelFog;                                        // our own aircraft fades in the haze only when seen from far away
static void callModel(int i)
{
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FORMAT_LIGHT0 | POLY_ID(8) | modelFog);
    glCallList((u32 *)((u8 *)modelData + models[i].ofs));
    polyCount += models[i].faces * 6 / 10;
}

static void callCraft(int n, bool up)
{
    const ModelHdr *h = &craftHdr[n * 2];
    if (craftIn != n) {
        FILE *f = fopen("nitro:/craft.bin", "rb");
        u32 size = h[0].len + h[1].len;
        craftIn = f && !fseek(f, h[0].ofs, SEEK_SET) && fread(craftData, 1, size, f) == size ? n : -1;
        if (f) fclose(f);
        DC_FlushRange(craftData, size);
        if (craftIn < 0) return;
    }
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FORMAT_LIGHT0 | POLY_ID(8) | modelFog);
    if (h[up].scale > 1) { MATRIX_PUSH = 0; for (int k = 0; k < 3; k++) MATRIX_SCALE = inttof32(h[up].scale); }
    glCallList((u32 *)(craftData + (up ? h[0].len : 0)));
    if (h[up].scale > 1) MATRIX_POP = 1;
    polyCount += h[up].faces * 6 / 10;
}

void modelDraw(int model, float x, float y, float z, float hdg)
{
    fvec f = {fSin(hdg), 0, -fCos(hdg)}, r = {-f.z, 0, f.x}, u = {0, 1, 0};
    MATRIX_PUSH = 0;
    loadModelMatrix(x, y, z, r, u, f);
    callModel(model);
    MATRIX_POP = 1;
}

ONCE void landmarkDraw(int model, float x, float y, float z, float heading)
{
    float s = fSin(heading), c = fCos(heading);
    MATRIX_PUSH = 0;
    loadModelMatrix(x, y, z, (fvec){c, 0, s}, (fvec){0, 1, 0}, (fvec){s, 0, -c});
    MATRIX_SCALE = inttof32(4); MATRIX_SCALE = inttof32(4); MATRIX_SCALE = inttof32(4);
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_FORMAT_LIGHT0 | POLY_ID(9));
    glCallList((u32 *)((u8 *)modelData + models[model].ofs));
    polyCount += models[model].faces * 6 / 10;
    MATRIX_POP = 1;
}

void foeDraw(int model, float x, float y, float z, fvec r, fvec u, fvec f, bool props, int alpha)
{
    bool craft = model < 0;
    if (craft && craftIn != -1 - model) return;
    const ModelHdr *h = craft ? &craftHdr[craftIn * 2] : &models[model];
    MATRIX_PUSH = 0;
    loadModelMatrix(x, y, z, r, u, f);
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_BACK | POLY_FOG | POLY_FORMAT_LIGHT0 | POLY_ID(alpha < 31 ? 27 : 9));      // fades in the haze, and hides in clouds
    int big = craft ? h[1].scale : 1;                       // (wheels up)
    if (big > 1) { MATRIX_PUSH = 0; for (int k = 0; k < 3; k++) MATRIX_SCALE = inttof32(big); }
    glCallList(craft ? (u32 *)(craftData + h[0].len) : (u32 *)((u8 *)modelData + h->ofs));
    if (big > 1) MATRIX_POP = 1;
    polyCount += h[craft].faces * 6 / 10;
    if (props && !craft) {
        glPolyFmt(POLY_ALPHA(8) | POLY_CULL_NONE | POLY_FOG | POLY_ID(31));
        GFX_COLOR = RGB15(20, 20, 22);
        GFX_BEGIN = GL_TRIANGLES;
        int R = h->propR, py = h->propY, pz = h->propZ;
        for (int e = model == 11 || model == 15 ? -1 : 0; e <= 1; e += 2) {
            int px = e * 2816;                              // the bomber has one on each wing
            for (int i = 0; i < 6; i++) {
                int a0 = i * 5461, a1 = a0 + 5461;
                v3(px, py, pz); v3(px + ((cosLerp(a0) * R) >> 12), py + ((sinLerp(a0) * R) >> 12), pz); v3(px + ((cosLerp(a1) * R) >> 12), py + ((sinLerp(a1) * R) >> 12), pz);
            }
        }
    }
    MATRIX_POP = 1;
}

// The other players' aircraft.  Those that are not in `models` each get memory of their own while the link is open.
static struct { u8 *data; u8 ac; bool failed; } heldCraft[4];
ONCE bool craftHold(int slot, int ac)
{
    if (ac < AC_CITATION) return true;
    if (heldCraft[slot].ac == ac) return !heldCraft[slot].failed;
    const ModelHdr *h = &craftHdr[(ac - AC_CITATION) * 2];
    u32 size = h[0].len + h[1].len;
    free(heldCraft[slot].data);
    heldCraft[slot].ac = ac;
    heldCraft[slot].data = memalign(32, (size + 31) & ~31);
    FILE *f = heldCraft[slot].data ? fopen("nitro:/craft.bin", "rb") : NULL;
    heldCraft[slot].failed = !f || fseek(f, h[0].ofs, SEEK_SET) || fread(heldCraft[slot].data, 1, size, f) != size;
    if (f) fclose(f);
    if (!heldCraft[slot].failed) DC_FlushRange(heldCraft[slot].data, size);
    return !heldCraft[slot].failed;
}
void craftDrop(void)
{
    for (int i = 0; i < 4; i++) free(heldCraft[i].data);
    memset(heldCraft, 0, sizeof heldCraft);
}

ONCE void shipDraw(int slot, int ac, bool up, float x, float y, float z, fvec r, fvec u, fvec f, bool props, float ground)
{
    bool ours = ac >= AC_CITATION && heldCraft[slot].ac == ac && !heldCraft[slot].failed;
    int m = ac >= AC_CITATION ? AC_CESSNA : ac == AC_SPITFIRE && up ? 7 : ac;        // (no memory for it: better a Cessna than nothing)
    const Aircraft *a = &aircraft[ac];
    const ModelHdr *h = ours ? &craftHdr[(ac - AC_CITATION) * 2] : &models[m];
    const u32 *list = ours ? (u32 *)(heldCraft[slot].data + (up ? h[0].len : 0)) : (u32 *)((u8 *)modelData + h->ofs);
    int big = ours ? h[up].scale : 1;
    bool low = ground < 1e8f;
    if (low) {                                              // over the runway, as in aircraftDraw
        float dx = fabsf(x - FX2F(cam.pos.x)), dz = fabsf(z - FX2F(cam.pos.z)), high = y - ground;
        projection(depthK((int)((FX2F(cam.pos.y) - ground) * 16), (int)(dx > dz ? dx + dz * 0.4f : dz + dx * 0.4f) + 40, RW_ROWS + 8) - 1);
        if (high < 45 && !sky->night) {                     // and its shadow
            float w = a->span * 0.5f, k = a->chord * 0.5f, L = a->jets ? a->len * 0.5f : 3.4f, b = a->jets ? a->belly : 0.45f, l = 1 / fSqrt(f.x * f.x + f.z * f.z + 0.01f), s = f.x * l, c = -f.z * l;
            const float q[2][4][2] = {{{-w, k}, {-w, -k}, {w, -k}, {w, k}}, {{-b, L * 0.7f}, {-b, -L * 1.3f}, {b, -L * 1.3f}, {b, L * 0.7f}}};
            MATRIX_PUSH = 0;
            MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64);
            GFX_TEX_FORMAT = 0;
            glPolyFmt(POLY_ALPHA(wx.base ? 6 : 12 - (int)(high * 0.2f)) | POLY_CULL_NONE | POLY_ID(30));
            GFX_COLOR = RGB15(2, 3, 2);
            GFX_BEGIN = GL_QUADS;
            for (int j = 0; j < 2; j++) for (int e = 0; e < 4; e++)
                v3((int)((x - FX2F(cam.pos.x) + c * q[j][e][0] + s * q[j][e][1]) * 4), (int)((ground + 0.25f + high * 0.004f - FX2F(cam.pos.y)) * 4), (int)((z - FX2F(cam.pos.z) + s * q[j][e][0] - c * q[j][e][1]) * 4));
            polyCount += 2;
            MATRIX_POP = 1;
        }
    }
    MATRIX_PUSH = 0;
    loadModelMatrix(x, y, z, r, u, f);
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_FORMAT_LIGHT0 | POLY_ID(12 + slot));
    if (big > 1) { MATRIX_PUSH = 0; for (int k = 0; k < 3; k++) MATRIX_SCALE = inttof32(big); }
    glCallList(list);
    if (big > 1) MATRIX_POP = 1;
    polyCount += (ours ? h[up].faces : h->faces) * 6 / 10;
    if (props && h->propR) {
        glPolyFmt(POLY_ALPHA(8) | POLY_CULL_NONE | POLY_FOG | POLY_ID(31));
        GFX_COLOR = RGB15(20, 20, 22);
        GFX_BEGIN = GL_TRIANGLES;
        for (int e = ours && a->propX ? -1 : 0; e <= 1; e += 2) {
            int R = h->propR, px = ours ? (int)(e * a->propX * 1024) : 0;
            for (int i = 0; i < 6; i++) {
                int a0 = i * 5461, a1 = a0 + 5461;
                v3(px, h->propY, h->propZ); v3(px + ((cosLerp(a0) * R) >> 12), h->propY + ((sinLerp(a0) * R) >> 12), h->propZ); v3(px + ((cosLerp(a1) * R) >> 12), h->propY + ((sinLerp(a1) * R) >> 12), h->propZ);
            }
            polyCount += 6;
        }
    }
    MATRIX_POP = 1;
    if (low) projection(64);
}

ONCE void airmanDraw(int part, float x, float y, float z, fvec r, fvec u, fvec f, float wide, float tall)
{
    MATRIX_PUSH = 0;
    loadModelMatrix(x, y, z, r, u, f);
    MATRIX_SCALE = (s32)(wide * 4096); MATRIX_SCALE = (s32)(tall * 4096); MATRIX_SCALE = (s32)(wide * 4096);
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_FOG | POLY_FORMAT_LIGHT0 | POLY_ID(part == 2 ? 10 : 11));
    if (part == 2) GFX_SPECULAR_EMISSION = (u32)mixCol(0, sky->ambient, 6) << 16;       // daylight comes through the silk
    glCallList((u32 *)((u8 *)modelData + models[12 + part].ofs));
    GFX_SPECULAR_EMISSION = 0;
    polyCount += models[12 + part].faces * 6 / 10;
    MATRIX_POP = 1;
}

// The shadow of a swept wing, a long body and a tail, in units of 1/512 m
static void jetShadow(const Flight *f)
{
    const Aircraft *a = f->ac;
    const float hb = a->span * 256, c = a->chord * 512, N = a->noseF * 512, T = N - a->len * 512, w = a->belly * 440, b = hb * a->sweep * 2, tip = c * 0.35f, k = a->agile ? 0 : a->span * 90, le = a->agile ? 0.6f : 1.4f, te = a->agile ? 1.0f : 0.6f;
    const float q[4][4][2] = {{{0, c * le}, {0, -c * te}, {-hb * 2, c * le - b - tip}, {-hb * 2, c * le - b}}, {{0, c * le}, {0, -c * te}, {hb * 2, c * le - b - tip}, {hb * 2, c * le - b}},
                              {{-w, N * 0.9f}, {-w, T * 0.8f}, {w, T * 0.8f}, {w, N * 0.9f}}, {{-k, T * 0.98f}, {0, T * 0.72f}, {k, T * 0.98f}, {0, T * 0.94f}}};
    GFX_BEGIN = GL_QUADS;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            float x = f->right.x * q[i][j][0] + f->fwd.x * q[i][j][1], z = f->right.z * q[i][j][0] + f->fwd.z * q[i][j][1];
            v3((int)CLAMP(x, -32000, 32000), (int)-(x * f->groundN.x + z * f->groundN.z), (int)CLAMP(z, -32000, 32000));
        }
    polyCount += 4;
}

// Afterburners: a long orange flame around a short white one, never quite still
static void burners(const Flight *f)
{
    float n = (f->rpm - 86) * (1 / 14.0f);
    if (n <= 0) return;
    static const u16 col[2] = {RGB15(31, 15, 4), RGB15(31, 28, 20)};
    GFX_TEX_FORMAT = 0;
    for (int e = -1; e <= 1; e += 2)
        for (int k = 0; k < 2; k++) {
            int L = (int)((k ? 1500 : 3900) * n * (0.86f + 0.14f * sinLerp((int)(sceneClock * (k ? 9000 : 7000) + e * 8000)) * (1 / 4096.0f))), r = k ? 190 : 300, x = e * 502, y = 82, z = 7800;
            glPolyFmt(POLY_ALPHA(k ? 22 : 13) | POLY_CULL_NONE | POLY_ID(k ? 33 : 32));
            GFX_COLOR = col[k];
            GFX_BEGIN = GL_TRIANGLES;
            for (int i = 0; i < 5; i++) {
                int a0 = i * 6554, a1 = a0 + 6554;
                v3(x + (sinLerp(a0) * r >> 12), y + (cosLerp(a0) * r >> 12), z); v3(x + (sinLerp(a1) * r >> 12), y + (cosLerp(a1) * r >> 12), z); v3(x, y, z + L);
            }
            polyCount += 5;
        }
}

ONCE void aircraftDraw(const Flight *f, int type, bool shadow)
{
    const Aircraft *a = f->ac;
    bool low = f->agl < 160;
    if (low) {                                              // over any runway, however that was drawn
        float dx = (float)f->x - FX2F(cam.pos.x), dz = (float)f->z - FX2F(cam.pos.z);
        projection(depthK((int)((FX2F(cam.pos.y) - f->groundY) * 16), (int)(fabsf(dx) > fabsf(dz) ? fabsf(dx) + fabsf(dz) * 0.4f : fabsf(dz) + fabsf(dx) * 0.4f) + 40, RW_ROWS + 8) - 1);
    }
    if (shadow && low) {                           // flat projection onto the ground plane
        float gy = f->groundY + 0.18f + f->agl * 0.004f;
        MATRIX_PUSH = 0;
        MATRIX_TRANSLATE = (s32)(((float)f->x - FX2F(cam.pos.x)) * 256); MATRIX_TRANSLATE = (s32)((gy - FX2F(cam.pos.y)) * 256);
        MATRIX_TRANSLATE = (s32)(((float)f->z - FX2F(cam.pos.z)) * 256);
        MATRIX_SCALE = 1024; MATRIX_SCALE = 1024; MATRIX_SCALE = 1024;
        glPolyFmt(POLY_ALPHA(sky->night == 2 || wx.base ? 6 - (int)(f->agl * 0.02f) : 13 - (int)(f->agl * 0.05f)) | POLY_CULL_NONE | POLY_ID(30));
        GFX_TEX_FORMAT = 0;
        GFX_COLOR = RGB15(2, 3, 2);
        if (a->jets) { MATRIX_SCALE = inttof32(2); MATRIX_SCALE = inttof32(2); MATRIX_SCALE = inttof32(2); jetShadow(f); }
        else {
        float hb = a->span * 0.5f * 1024, c = a->chord * 512, L = a->span < 7 ? 2600 : a->propX ? a->len * 540 : 3600;
        const float q[3][4][2] = {{{-hb, c}, {-hb, -c}, {hb, -c}, {hb, c}}, {{-420, L * 0.6f}, {-420, -L * 1.3f}, {420, -L * 1.3f}, {420, L * 0.6f}},
                                  {{-1500, -L * 1.1f}, {-1500, -L * 1.35f}, {1500, -L * 1.35f}, {1500, -L * 1.1f}}};
        GFX_BEGIN = GL_QUADS;
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 4; k++) {
                float x = f->right.x * q[i][k][0] + f->fwd.x * q[i][k][1], z = f->right.z * q[i][k][0] + f->fwd.z * q[i][k][1];
                float y = -(x * f->groundN.x + z * f->groundN.z);
                v3((int)x, (int)y, (int)z);
            }
        polyCount += 3;
        }
        MATRIX_POP = 1;
    }
    bool up = f->gearPos < 0.5f;
    int m = type == AC_SPITFIRE && up ? 7 : type;
    const ModelHdr *h = type >= AC_CITATION ? &craftHdr[(type - AC_CITATION) * 2] : &models[m];
    float ax = fabsf((float)f->x - FX2F(cam.pos.x)) + fabsf((float)f->z - FX2F(cam.pos.z)) + fabsf((float)f->y - FX2F(cam.pos.y));
    modelFog = lampFog && ax > 160 ? POLY_FOG : 0;
    MATRIX_PUSH = 0;
    loadModelMatrix((float)f->x, (float)f->y, (float)f->z, f->right, f->up, f->fwd);
    if (type >= AC_CITATION) callCraft(type - AC_CITATION, up); else callModel(m);
    if (a->agile) burners(f);
    static u16 spin;
    static u32 last;
    if (sceneClock != last) spin += (int)(f->rpm * 7.3f);
    last = sceneClock;
    if (h->propR) for (int e = a->propX ? -1 : 0; e <= 1; e += 2) {
        int R = h->propR, x = (int)(e * a->propX * 1024), y = h->propY, z = h->propZ;
        GFX_TEX_FORMAT = 0;
        if (f->rpm > 400) {
            glPolyFmt(POLY_ALPHA(7) | POLY_CULL_NONE | POLY_FOG | POLY_ID(31));
            GFX_COLOR = RGB15(20, 20, 22);
            GFX_BEGIN = GL_TRIANGLES;
            for (int i = 0; i < 8; i++) {
                int a0 = i * 4096, a1 = a0 + 4096;
                v3(x, y, z); v3(x + ((cosLerp(a0) * R) >> 12), y + ((sinLerp(a0) * R) >> 12), z); v3(x + ((cosLerp(a1) * R) >> 12), y + ((sinLerp(a1) * R) >> 12), z);
            }
            polyCount += 8;
        }
        glPolyFmt(POLY_ALPHA(f->rpm > 400 ? 16 : 31) | POLY_CULL_NONE | POLY_ID(32));
        GFX_COLOR = RGB15(6, 6, 7);
        GFX_BEGIN = GL_QUADS;
        int bl = a->blades ? a->blades : 2;
        for (int i = 0; i < bl; i++) {
            int an = spin + e * 3000 + i * (32768 / bl), c = cosLerp(an), s = sinLerp(an), w = 70;
            v3(x + ((-s * w) >> 12), y + ((c * w) >> 12), z - 10); v3(x + ((s * w) >> 12), y - ((c * w) >> 12), z - 10);
            v3(x + ((c * R + s * w / 2) >> 12), y + ((s * R - c * w / 2) >> 12), z - 10); v3(x + ((c * R - s * w / 2) >> 12), y + ((s * R + c * w / 2) >> 12), z - 10);
        }
        polyCount += bl;
    }
    MATRIX_POP = 1;
    if (low) projection(64);
}

ONCE void gateDraw(float x, float y, float z, float hdg, float radius, bool active)
{
    MATRIX_PUSH = 0;
    fvec f = {fSin(hdg), 0, -fCos(hdg)}, r = {-f.z, 0, f.x}, u = {0, 1, 0};
    MATRIX_TRANSLATE = (s32)((x - FX2F(cam.pos.x)) * 256); MATRIX_TRANSLATE = (s32)((y - FX2F(cam.pos.y)) * 256);
    MATRIX_TRANSLATE = (s32)((z - FX2F(cam.pos.z)) * 256);
    const float m[9] = {r.x, r.y, r.z, u.x, u.y, u.z, -f.x, -f.y, -f.z};
    for (int i = 0; i < 9; i++) MATRIX_MULT3x3 = (s32)(m[i] * 4096);
    s32 sc = (s32)(radius * 256);
    MATRIX_SCALE = sc; MATRIX_SCALE = sc; MATRIX_SCALE = sc;
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(lampFog ? 31 : active ? 24 : 12) | POLY_CULL_NONE | POLY_ID(33) | lampFog);
    GFX_BEGIN = GL_QUAD_STRIP;
    for (int i = 0; i <= 16; i++) {
        int a = i * 2048, c = cosLerp(a), s = sinLerp(a);
        GFX_COLOR = active ? ((i & 1) ? RGB15(31, 10, 2) : RGB15(31, 28, 6)) : lampFog ? mixCol(sky->fog, RGB15(20, 24, 28), 8) : RGB15(20, 24, 28);
        v3(c, s, 0); v3((c * 7) >> 3, (s * 7) >> 3, 0);
    }
    polyCount += 16;
    MATRIX_POP = 1;
}

// The fighter's head-up display: where the nose points, where the aircraft is really going, the horizon and a ladder of pitch
// angles.  Drawn 4 m in front of the eye, so that the ladder stays level with the world.
static void hudLine(fvec c, fvec a, float a0, float a1, fvec b, float w)      // a line along a, w thick along b; 1.0 = 4 m
{
    static const u8 k[4] = {0, 1, 3, 2};
    for (int i = 0; i < 4; i++) {
        float s = k[i] & 1 ? a1 : a0, t = k[i] & 2 ? w : -w;
        v3((int)((c.x + a.x * s + b.x * t) * 1024), (int)((c.y + a.y * s + b.y * t) * 1024), (int)((c.z + a.z * s + b.z * t) * 1024));
    }
    polyCount++;
}
ONCE void headupDraw(const Flight *f)
{
    if (!f->ac->agile) return;
    const float P = 1 / 183.0f, T = 0.45f / 183;            // a pixel, and half the thickness of a line
    MATRIX_PUSH = 0;
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(26) | POLY_CULL_NONE | POLY_ID(27));
    GFX_COLOR = RGB15(8, 31, 11);
    GFX_BEGIN = GL_QUADS;
    for (int e = -1; e <= 1; e += 2) hudLine(f->fwd, f->right, e * 3 * P, e * 9 * P, f->up, T);
    float V = f->tas;
    if (V > 25) {                                           // a small aircraft from behind: it flies towards this point
        fvec d = {f->v.x / V, f->v.y / V, f->v.z / V};
        float x = d.x * f->right.x + d.y * f->right.y + d.z * f->right.z, y = d.x * f->up.x + d.y * f->up.y + d.z * f->up.z;
        x = CLAMP(x, -40 * P, 40 * P); y = CLAMP(y, -44 * P, 40 * P);      // stays on the glass
        d = (fvec){f->fwd.x + f->right.x * x + f->up.x * y, f->fwd.y + f->right.y * x + f->up.y * y, f->fwd.z + f->right.z * x + f->up.z * y};
        for (int e = -1; e <= 1; e += 2) {
            hudLine(d, f->right, e * 4 * P, e * 10 * P, f->up, T);
            fvec s = {d.x + f->right.x * e * 3.5f * P, d.y + f->right.y * e * 3.5f * P, d.z + f->right.z * e * 3.5f * P}, u = {d.x + f->up.x * e * 3.5f * P, d.y + f->up.y * e * 3.5f * P, d.z + f->up.z * e * 3.5f * P};
            hudLine(s, f->up, -3 * P, 3 * P, f->right, T);
            hudLine(u, f->right, -3 * P, 3 * P, f->up, T);
        }
        hudLine(d, f->up, 4 * P, 8 * P, f->right, T);
    }
    float h = fSqrt(f->fwd.x * f->fwd.x + f->fwd.z * f->fwd.z);
    if (h > 0.12f) {                                        // (straight up or down there is no level)
        fvec l = {f->fwd.x / h, 0, f->fwd.z / h}, r = {-l.z, 0, l.x};
        int mid = (int)(flightPitch(f) * DEG / 10 + 100.5f) - 100;
        for (int k = mid - 1; k <= mid + 1; k++) {
            if (k < -8 || k > 8) continue;
            float a = k * (10 / DEG), c = fCos(a), s = fSin(a);
            fvec d = {l.x * c, s, l.z * c}, u = {-l.x * s, c, -l.z * s};
            if (d.x * f->fwd.x + d.y * f->fwd.y + d.z * f->fwd.z < 0.974f) continue;
            for (int e = -1; e <= 1; e += 2) {
                if (k < 0) { hudLine(d, r, e * 13 * P, e * 18 * P, u, T); hudLine(d, r, e * 21 * P, e * 26 * P, u, T); }      // broken below the horizon
                else hudLine(d, r, e * 13 * P, e * (k ? 26 : 38) * P, u, T);
                if (k) { fvec q = {d.x + r.x * e * 26 * P, d.y + r.y * e * 26 * P, d.z + r.z * e * 26 * P}; hudLine(q, u, 0, k > 0 ? -4 * P : 4 * P, r, T); }        // the ends point to the horizon
            }
        }
    }
    MATRIX_POP = 1;
}

ONCE void winchDraw(const Flight *f)
{
    MATRIX_PUSH = 0;
    MATRIX_TRANSLATE = (s32)(((float)f->x - FX2F(cam.pos.x)) * 256); MATRIX_TRANSLATE = (s32)(((float)f->y - 0.5f - FX2F(cam.pos.y)) * 256);
    MATRIX_TRANSLATE = (s32)(((float)f->z - FX2F(cam.pos.z)) * 256);
    MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16);
    GFX_TEX_FORMAT = 0;
    GFX_COLOR = RGB15(8, 8, 8);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(34) | BIT(13));
    GFX_BEGIN = GL_TRIANGLES;
    int x = (int)((f->winchPos.x - (float)f->x) * 16), y = (int)((f->winchPos.y - (float)f->y) * 16), z = (int)((f->winchPos.z - (float)f->z) * 16);
    v3(0, 0, 0); v3(x, y, z); v3(x, y + 1, z);
    polyCount++;
    MATRIX_POP = 1;
}
