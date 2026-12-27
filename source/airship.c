// The airship.  A hull like a long egg, and everything that hangs on it.
#include <math.h>
#include "airship.h"
#include "scene.h"

#define HALF 115.0f                     // m: half its length, and its greatest radius
#define GIRTH 19.0f
Airship giant;
static const s8 berth[SHIP_PARTS][4] = {{0, 0, -66, 0}, {0, 0, 0, 0}, {0, 0, 66, 0}, {0, -19, -4, 9}, {-23, -8, -32, 5}, {23, -8, -32, 5}, {0, 20, 22, 4}, {0, -21, 58, 5}};      // right, up, ahead, how big

void giantAxes(void)
{
    float s = fSin(giant.hdg), c = fCos(giant.hdg), q = fSin(giant.pit), k = fCos(giant.pit);
    giant.f = (fvec){s * k, q, -c * k};
    giant.r = (fvec){c, 0, s};
    giant.u = (fvec){-s * q, k, c * q};
}
fvec giantAt(float right, float up, float ahead)
{
    return (fvec){giant.x + giant.r.x * right + giant.u.x * up + giant.f.x * ahead, giant.y + giant.u.y * up + giant.f.y * ahead, giant.z + giant.r.z * right + giant.u.z * up + giant.f.z * ahead};
}
fvec giantPart(int part) { return giantAt(berth[part][0], berth[part][1], berth[part][2]); }
static fvec aboard(fvec p)
{
    p = (fvec){p.x - giant.x, p.y - giant.y, p.z - giant.z};
    return (fvec){p.x * giant.r.x + p.z * giant.r.z, p.x * giant.u.x + p.y * giant.u.y + p.z * giant.u.z, p.x * giant.f.x + p.y * giant.f.y + p.z * giant.f.z};
}
static float skin(fvec l)
{
    float r = fSqrt(l.x * l.x + l.y * l.y), z = l.z * (1 / HALF);
    if (z > 0.98f || z < -0.98f) { float d = fabsf(l.z) - HALF; return fSqrt(r * r + d * d); }
    return r - GIRTH * fSqrt(1 - z * z);
}
float giantGap(fvec p) { return skin(aboard(p)); }
static float partGap(int part, fvec l)
{
    if (part <= SHIP_FORE) { float d = skin(l), e = fabsf(l.z - berth[part][2]) - (part == SHIP_MID ? 33 : 50); return d > e ? d : e; }
    float x = l.x - berth[part][0], y = l.y - berth[part][1], z = l.z - berth[part][2];
    return fSqrt(x * x + y * y + z * z) - berth[part][3];
}
float giantPartGap(int part, fvec p) { return partGap(part, aboard(p)); }
int giantHit(fvec p)
{
    fvec l = aboard(p);
    for (int i = SHIP_BAY; i < SHIP_PARTS; i++) if (!(giant.gone >> i & 1) && partGap(i, l) < 1) return i;
    if (skin(l) > 0) return -1;
    int at = l.z < -33 ? SHIP_AFT : l.z > 33 ? SHIP_FORE : SHIP_MID;
    if (!(giant.gone >> at & 1)) return at;
    if (at != SHIP_MID) return giant.gone >> SHIP_MID & 1 ? SHIP_AFT + SHIP_FORE - at : SHIP_MID;        // it goes right through a burnt-out cell, into the next one
    return giant.gone >> SHIP_AFT & 1 ? SHIP_FORE : SHIP_AFT;
}

// ---------------------------------------------------------------- drawing: 1/256 m
static void paint(int c)
{
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    GFX_DIFFUSE_AMBIENT = c | (u32)RGB15(r * 5 >> 3, g * 5 >> 3, b * 11 >> 4) << 16;
}
static void v3(int x, int y, int z) { GFX_VERTEX16 = (u16)x | (u32)(u16)y << 16; GFX_VERTEX16 = (u16)-z; }
static void normal(int x, int y, int z) { GFX_NORMAL = NORMAL_PACK(x & 1023, y & 1023, -z & 1023); }       // -511..511
static void box(int x, int y, int z, int a, int b, int c)  // the middle, and half the size; 1/8 m
{
    x *= 32; y *= 32; z *= 32; a *= 32; b *= 32; c *= 32;
    GFX_BEGIN = GL_QUADS;
    for (int s = -1; s <= 1; s += 2) {
        normal(s * 511, 0, 0); v3(x + s * a, y - b, z - c); v3(x + s * a, y + b, z - c); v3(x + s * a, y + b, z + c); v3(x + s * a, y - b, z + c);
        normal(0, s * 511, 0); v3(x - a, y + s * b, z - c); v3(x + a, y + s * b, z - c); v3(x + a, y + s * b, z + c); v3(x - a, y + s * b, z + c);
        normal(0, 0, s * 511); v3(x - a, y - b, z + s * c); v3(x + a, y - b, z + s * c); v3(x + a, y + b, z + s * c); v3(x - a, y + b, z + s * c);
    }
}

void giantDraw(float depth)
{
    static s16 ring[13][2];                                 // a circle in twelve steps
    if (!ring[0][0]) for (int j = 0; j <= 12; j++) ring[j][0] = cosLerp(j * 32768 / 12), ring[j][1] = sinLerp(j * 32768 / 12);
    const int step = depth > 1100 ? 2 : 1;
    u16 glow = g_frame >> 3;
    static const int at[10] = {-29440, -26880, -21760, -14080, -5120, 5120, 14080, 21760, 26880, 29440}, wide[10] = {0, 1984, 3276, 4271, 4790, 4790, 4271, 3276, 1984, 0};
    static const int out[10] = {200, 480, 502, 509, 511, 511, 509, 502, 480, 200}, end[10] = {-470, -176, -90, -46, -15, 15, 46, 90, 176, 470};      // which way the skin faces
    const bool burnt = giant.down;
    #define GONE(p) (giant.gone >> (p) & 1)
    MATRIX_PUSH = 0;
    loadModelMatrix(giant.x, giant.y, giant.z, giant.r, giant.u, giant.f);
    MATRIX_SCALE = inttof32(4); MATRIX_SCALE = inttof32(4); MATRIX_SCALE = inttof32(4);
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_FORMAT_LIGHT0 | POLY_ID(9));
    for (int i = 0; i < 9; i++) {
        int cell = i < 4 ? SHIP_AFT : i == 4 ? SHIP_MID : SHIP_FORE;
        GFX_BEGIN = GL_QUAD_STRIP;
        const bool gone = burnt || GONE(cell);
        const int *o = &out[i], *w = &wide[i];
        u16 last = 0;
        for (int j = 0; j <= 12; j += step) {
            int c = ring[j][0], s = ring[j][1];
            u16 colour = gone ? !burnt && (i * 5 + j * 3 + glow) % 7 < 2 ? RGB15(31, 17, 4) : (i + j) & 1 ? RGB15(6, 5, 5) : RGB15(11, 8, 6) : i == 8 || i == 1 ? RGB15(24, 6, 5) : s < -2500 ? RGB15(15, 16, 18) : j & 1 ? RGB15(24, 25, 26) : RGB15(27, 28, 28);
            if (colour != last) paint(last = colour);
            normal(c * o[0] >> 12, s * o[0] >> 12, end[i]); v3(c * w[0] >> 12, s * w[0] >> 12, at[i]);
            normal(c * o[1] >> 12, s * o[1] >> 12, end[i + 1]); v3(c * w[1] >> 12, s * w[1] >> 12, at[i + 1]);
        }
    }
    paint(burnt ? RGB15(8, 6, 5) : RGB15(24, 6, 5));       // the fins
    GFX_BEGIN = GL_QUADS;
    for (int k = 0; k < 4; k++) {
        int x = k == 0 ? 1 : k == 1 ? -1 : 0, y = k == 2 ? 1 : k == 3 ? -1 : 0;
        normal(y ? 511 : 0, x ? 511 : 0, 0);
        #define FIN(r, z) v3(x * (r) * 256, y * (r) * 256, (z) * 256)
        FIN(12, -70); FIN(29, -90); FIN(29, -110); FIN(5, -112);
        #undef FIN
    }
    // the hangar, with a fighter on its hook; the cabin and its gun; the gun on top; the engines
    paint(burnt || GONE(SHIP_BAY) ? RGB15(3, 3, 3) : RGB15(12, 13, 15)); box(0, -154, -32, 56, 12, 104);
    if (!burnt && !GONE(SHIP_BAY)) {
        paint(RGB15(31, 25, 9)); box(0, -167, -32, 36, 1, 84);
        paint(RGB15(9, 12, 9)); box(0, -190, -32, 40, 2, 8); box(0, -190, -32, 5, 6, 34); box(0, -178, -20, 1, 10, 1);
    }
    paint(burnt ? RGB15(5, 5, 5) : RGB15(17, 18, 19)); box(0, -144, 452, 22, 18, 76);
    if (!burnt) { paint(RGB15(6, 9, 13)); box(0, -140, 508, 23, 7, 22); }
    paint(GONE(SHIP_BELLY) ? RGB15(4, 4, 4) : RGB15(10, 11, 12)); box(0, -168, 464, 12, 8, 12);
    paint(GONE(SHIP_TOP) ? RGB15(4, 4, 4) : RGB15(10, 11, 12)); box(0, 156, 176, 14, 9, 16);
    for (int s = -1; s <= 1; s += 2) {
        bool dead = burnt || GONE(s < 0 ? SHIP_LEFT : SHIP_RIGHT);
        paint(RGB15(12, 12, 13)); box(s * 160, -60, -256, 26, 3, 6);
        paint(dead ? RGB15(4, 4, 4) : RGB15(19, 9, 6)); box(s * 184, -64, -256, 15, 15, 38);
    }
    glPolyFmt(POLY_ALPHA(9) | POLY_CULL_NONE | POLY_FOG | POLY_ID(31));
    GFX_COLOR = RGB15(20, 20, 22);
    for (int s = 0; s < 2 && !burnt; s++) {
        if (GONE(SHIP_LEFT + s)) continue;
        int x = s ? 5888 : -5888;
        GFX_BEGIN = GL_TRIANGLES;
        for (int j = 0; j < 8; j++) {
            v3(x, -2048, -9600); v3(x + (cosLerp(j * 4096) * 1150 >> 12), -2048 + (sinLerp(j * 4096) * 1150 >> 12), -9600);
            v3(x + (cosLerp(j * 4096 + 4096) * 1150 >> 12), -2048 + (sinLerp(j * 4096 + 4096) * 1150 >> 12), -9600);
        }
    }
    polyCount += 190;
    MATRIX_POP = 1;
    #undef GONE
}
