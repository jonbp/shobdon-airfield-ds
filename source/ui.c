#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mp.h"
#include "ui.h"

u8 *sub;
static u8 font8[96][8], font16[96][16], w8[96], w16[96];
static bool hmapDirty;
#define SUBVRAM ((u16 *)0x06200000)
#define TOPBMP  ((u16 *)0x06000000)
#define TOPTILE ((u16 *)0x0600C000)
#define TOPMAP  ((u16 *)0x0600F800)

static int glyphWidth(const u8 *g, int h)
{
    int m = 0, w = 0;
    for (int i = 0; i < h; i++) m |= g[i];
    while (m >> w) w++;
    return w ? w + 1 : 4;
}

void uiHudPalette(void)                                     // bank 15: the title picture stays clear of it
{
    static const u16 ink[10] = {0, RGB15(31, 31, 31), RGB15(31, 25, 6), RGB15(15, 31, 15), RGB15(27, 4, 3), RGB15(29, 23, 12),
                                RGB15(2, 5, 6), RGB15(4, 13, 11), RGB15(19, 23, 23), RGB15(1, 2, 3)};
    for (int i = 0; i < 10; i++) BG_PALETTE[240 + i] = ink[i];
}

bool uiInit(void)
{
    sub = memalign(32, 256 * 192);
    FILE *f = fopen("nitro:/gfx/fonts.bin", "rb");
    if (!sub || !f) return false;
    bool ok = fread(font8, 1, sizeof font8, f) == sizeof font8 && fread(font16, 1, sizeof font16, f) == sizeof font16;
    fclose(f);
    for (int i = 0; i < 96; i++) { w8[i] = glyphWidth(font8[i], 8); w16[i] = glyphWidth(font16[i], 16); }
    w8['*' - 32] = w16['*' - 32] = 0;                       // stars are markup

    videoSetMode(MODE_5_3D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankE(VRAM_E_MAIN_BG);
    vramSetBankH(VRAM_H_SUB_BG);
    vramSetBankI(VRAM_I_SUB_BG_0x06208000);
    vramSetBankG(VRAM_G_LCD);
    bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    bgInit(1, BgType_Text4bpp, BgSize_T_256x256, 31, 3);
    bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    bgSetPriority(1, 0); bgSetPriority(3, 1); bgSetPriority(0, 2);
    uiHudPalette();
    for (int i = 0; i < 16; i++) TOPTILE[i] = 0;            // tile 0 stays empty
    hmapDirty = true;
    hudCommit();
    return ok;
}

void uiSubPalette(void)
{
    static const u16 c[16] = {
        RGB15(31, 31, 30), RGB15(17, 20, 20), RGB15(4, 13, 11), RGB15(31, 24, 5), RGB15(8, 18, 28), RGB15(17, 11, 5), RGB15(31, 31, 31), RGB15(10, 28, 12),
        RGB15(29, 6, 4), RGB15(0, 0, 0), RGB15(3, 6, 7), RGB15(31, 8, 2), RGB15(28, 22, 11), RGB15(30, 6, 24), RGB15(7, 13, 18), RGB15(8, 9, 10)};
    for (int i = 0; i < 16; i++) BG_PALETTE_SUB[224 + i] = c[i];
    for (int i = 0; i < NET_PLAYERS; i++) BG_PALETTE_SUB[K_PLAYER + i] = mpColour[i];
}

bool uiLoadSub(const char *file)
{
    FILE *f = fopen(file, "rb");
    if (!f) return false;
    u16 pal[256];
    bool ok = fread(pal, 2, 256, f) == 256 && fread(sub, 1, 256 * 192, f) == 256 * 192;
    fclose(f);
    for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = pal[i];
    uiSubPalette();
    return ok;
}

// The title picture: colours 1 to INKS - 1 are those of the game's name, so that the rest can fade without it.
#define INKS 64
static u16 land[224 - INKS];
static int landDark;
static void landShow(void)
{
    for (int i = INKS; i < 224; i++) {
        int c = land[i - INKS], k = 16 - landDark;
        BG_PALETTE[i] = RGB15((c & 31) * k >> 4, (c >> 5 & 31) * k >> 4, (c >> 10 & 31) * k >> 4);
    }
}

void uiPictureFade(int d) { if (d != landDark) { landDark = d; landShow(); } }        // 0 .. 16: gone

bool uiLoadTop(const char *file)
{
    FILE *f = fopen(file, "rb");
    if (!f) return false;
    static u16 buf[256] ALIGN(32);
    bool ok = fread(buf, 2, 256, f) == 256;
    if (landDark) { memcpy(land, buf + INKS, sizeof land); landShow(); }
    for (int i = 1; i < (landDark ? INKS : 192); i++) BG_PALETTE[i] = buf[i];       // HUD banks 12-15 stay intact
    u16 extra[32];
    memcpy(extra, buf + 192, 64);                           // colours 192-223 only used by the title picture
    if (!landDark && (extra[31] | extra[20])) for (int i = 0; i < 32; i++) BG_PALETTE[192 + i] = extra[i];
    if (!landDark) for (int i = INKS; i < 224; i++) land[i - INKS] = BG_PALETTE[i];
    for (int y = 0; y < 192; y++) {
        ok &= fread(buf, 1, 256, f) == 256;
        for (int x = 0; x < 128; x++) TOPBMP[y * 128 + x] = buf[x];
    }
    fclose(f);
    return ok;
}

void uiTopLayer(bool overlay, bool show3d)
{
    REG_DISPCNT = (REG_DISPCNT & ~(DISPLAY_BG0_ACTIVE | DISPLAY_BG3_ACTIVE)) | (show3d ? DISPLAY_BG0_ACTIVE : 0) | (overlay ? DISPLAY_BG3_ACTIVE : 0);
}

// The name of the game over the 3D picture: a drawing for each size, from title_logo (tools/gfx/make_title.py).  Two places in the layer take
// turns, so that nobody sees one being drawn, and a window hides the other.
#define ROW0 5                                              // ROWS in make_title.py: 64 rows from here on
static struct { u8 *data; int y; bool on, dirty; } logo;
static void logoDraw(int k, int y)
{
    static u8 row[256] ALIGN(4);
    const u8 *p = logo.data + ((const u16 *)logo.data)[k];
    memset(row, 0, sizeof row);
    for (int j = 0; j < 64; j++) {
        for (int x = 0; x < 256;) {                         // see title_logo() in tools/assets/build_assets.py
            int c = *p++;
            if (c < 0x80) x += c + 1;
            else if (c >= 0xC0) row[x++] = c & 63;
            else { memset(row + x, *p++, (c & 63) + 1); x += (c & 63) + 1; }
        }
        for (int x = 0; x < 128; x++) TOPBMP[(y + j) * 128 + x] = ((u16 *)row)[x];
    }
}
void uiLogo(int k)
{
    if (k == 0) {                                           // the picture around it, black by now, goes
        FILE *f = fopen("nitro:/gfx/title_logo.bin", "rb");
        if (!f) return;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        rewind(f);
        free(logo.data);
        logo.data = malloc(n);
        if (logo.data && fread(logo.data, 1, n, f) != (size_t)n) { free(logo.data); logo.data = NULL; }
        fclose(f);
        if (!logo.data) return;
        logo.y = 0;
        logoDraw(0, ROW0);
        for (int i = 0; i < 192 * 128; i++) if (i < ROW0 * 128 || i >= (ROW0 + 64) * 128) TOPBMP[i] = 0;
    } else if (k > 0) {
        if (!logo.data) return;
        logo.y = 64 - logo.y;
        logoDraw(k, ROW0 + logo.y);
    } else logo.y = 0;
    if (k < 0 || k == LOGO_STEPS) { free(logo.data); logo.data = NULL; }        // it is not going to change again
    logo.on = k >= 0;
    logo.dirty = true;
}
static void logoCommit(void)
{
    if (!logo.dirty) return;
    logo.dirty = false;
    REG_BG3Y = logo.y << 8;
    WIN0_X0 = 0; WIN0_X1 = 255; WIN0_Y0 = ROW0; WIN0_Y1 = ROW0 + 64;
    WIN_IN = 0x3F; WIN_OUT = 0x3F & ~BIT(3);
    if (logo.on) REG_DISPCNT |= DISPLAY_WIN0_ON; else REG_DISPCNT &= ~DISPLAY_WIN0_ON;
}

void uiFlush(int x, int y, int w, int h)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    int x1 = (x + w + 3) & ~3, y1 = y + h;
    x &= ~3;
    if (x1 > 256) x1 = 256;
    if (y1 > 192) y1 = 192;
    if (!x && x1 == 256 && y1 > y) {                        // whole rows: let the DMA do it
        DC_FlushRange(sub + y * 256, (y1 - y) * 256);
        dmaCopyWords(3, sub + y * 256, (u8 *)SUBVRAM + y * 256, (y1 - y) * 256);
        return;
    }
    for (; y < y1; y++) {
        const u32 *s = (const u32 *)(sub + y * 256 + x);
        u32 *d = (u32 *)((u8 *)SUBVRAM + y * 256 + x);
        for (int n = (x1 - x) >> 2; n > 0; n--) *d++ = *s++;
    }
}

void uiRect(int x, int y, int w, int h, int c)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > 256) w = 256 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0) return;
    for (int j = 0; j < h; j++) memset(sub + (y + j) * 256 + x, c, w);
}

void uiFrame(int x, int y, int w, int h, int c)
{
    uiRect(x, y, w, 1, c); uiRect(x, y + h - 1, w, 1, c);
    uiRect(x, y, 1, h, c); uiRect(x + w - 1, y, 1, h, c);
}

static inline void plot(int x, int y, int c) { if ((unsigned)x < 256 && (unsigned)y < 192) sub[y * 256 + x] = c; }

static int outcode(int x, int y) { return (x < 0) | (x > 255) << 1 | (y < 0) << 2 | (y > 191) << 3; }
void uiLine(int x0, int y0, int x1, int y1, int c)
{
    for (int a = outcode(x0, y0), b = outcode(x1, y1); a | b;) {        // Cohen-Sutherland
        if (a & b) return;
        int o = a ? a : b, x, y;
        if (o & 12) { y = o & 4 ? 0 : 191; x = x0 + (s64)(x1 - x0) * (y - y0) / (y1 - y0); }
        else { x = o & 1 ? 0 : 255; y = y0 + (s64)(y1 - y0) * (x - x0) / (x1 - x0); }
        if (a) x0 = x, y0 = y, a = outcode(x, y); else x1 = x, y1 = y, b = outcode(x, y);
    }
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (int n = 0; n < 2000; n++) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

// ---------------------------------------------------------------- the console's buttons, drawn in the text: *A* in a string is a round A
static const char *const button[8] = {"A", "B", "X", "Y", "L", "R", "START", "SELECT"};
static int buttonAt(const char *s, int *len)                // the one named at s, and the length of its name with the stars; or -1
{
    if (*s == '*') for (int i = 0; i < 8; i++) {
        int n = strlen(button[i]);
        if (!strncmp(s + 1, button[i], n) && s[n + 1] == '*') { *len = n + 2; return i; }
    }
    return -1;
}
static int letters(int i) { int n = -1; for (const char *p = button[i]; *p; p++) n += w8[*p - 32]; return n; }
static int buttonWide(int i, int d) { return i < 4 ? d : i < 6 ? d + 3 : letters(i) + (d > 9 ? 8 : 6); }       // d: the height, 9 or 13
#define BUTTON_D(h) ((h) > 8 ? 13 : 9)                      // for a font h high; it starts one pixel above the small one, one below the top of the big one
#define BUTTON_Y(h) ((h) > 8 ? 1 : -1)
static u64 buttonRow(int i, int d, int j)                   // row j, with the letters left out so that the background shows through
{
    static const u8 round9[9] = {2, 1, 0, 0, 0, 0, 0, 1, 2}, side9[9] = {4, 2, 1, 1, 0, 0, 0, 0, 1}, round13[13] = {4, 2, 1, 1, 0, 0, 0, 0, 0, 1, 1, 2, 4};
    int w = buttonWide(i, d), e = j < d - 1 - j ? j : d - 1 - j;
    int in = i > 5 ? (e < 2 ? 2 - e : 0) : d > 9 ? round13[j] : i < 4 ? round9[j] : side9[j];
    int l0 = i == 5 ? 0 : in, r0 = i == 4 ? 0 : in;         // the shoulder buttons: round at the top on the outside, flat on the inside
    u64 b = ((1ull << (w - l0 - r0)) - 1) << l0;
    int l = j - (d - 7) / 2, x = (w - letters(i)) / 2;
    if (l >= 0 && l < 7) for (const char *p = button[i]; *p; x += w8[*p++ - 32]) b &= ~((u64)font8[*p - 32][l] << x);
    return b;
}

static int text(int x, int y, const char *s, int c, const u8 *font, const u8 *w, int h)
{
    int ink = c;
    for (; *s; s++) {
        int len, k = buttonAt(s, &len), d = BUTTON_D(h);
        if (k >= 0) {
            for (int j = 0; j < d; j++) { u64 b = buttonRow(k, d, j); for (int i = 0; b; b >>= 1, i++) if (b & 1) plot(x + i, y + BUTTON_Y(h) + j, h > 8 ? c : K_AMBER); }
            x += buttonWide(k, d) + 1;
            s += len - 1;
            continue;
        }
        if (*s == '*') { ink = ink == c ? K_AMBER : c; continue; }
        int g = (u8)*s - 32;
        if (g < 0 || g > 95) g = 0;
        const u8 *p = font + g * h;
        for (int j = 0; j < h; j++)
            for (int b = p[j], i = 0; b; b >>= 1, i++) if (b & 1) plot(x + i, y + j, ink);
        x += w[g];
    }
    return x;
}
int uiText(int x, int y, const char *s, int c) { return text(x, y, s, c, font8[0], w8, 8); }
int uiTextBig(int x, int y, const char *s, int c) { return text(x, y, s, c, font16[0], w16, 16); }
static int width(const char *s, const u8 *w, int h)
{
    int n = 0;
    for (; *s; s++) {
        int g = (u8)*s - 32, len, k = buttonAt(s, &len);
        if (k >= 0) { n += buttonWide(k, BUTTON_D(h)) + 1; s += len - 1; }
        else n += w[g < 0 || g > 95 ? 0 : g];
    }
    return n;
}
int uiWidth(const char *s) { return width(s, w8, 8); }
int uiWidthBig(const char *s) { return width(s, w16, 16); }
void uiCentre(int y, const char *s, int c, bool big)
{
    if (big) uiTextBig(128 - uiWidthBig(s) / 2, y, s, c);
    else uiText(128 - uiWidth(s) / 2, y, s, c);
}

// Copies the next line of *s that fits in w pixels; highlighting carries on across the break.
static bool wrapLine(const char **s, char *line, int w, bool *star)
{
    const char *p = *s;
    int n = 0, brk = 0, take = 0, wide = 0;
    if (!*p) return false;
    if (*star) line[n++] = '*';
    for (int i = 0; p[i] && n < 62; i++) {
        int g = (u8)p[i] - 32, len = 1, k = buttonAt(p + i, &len);
        wide += k >= 0 ? buttonWide(k, 9) + 1 : w8[g < 0 || g > 95 ? 0 : g];
        if (wide > w || n + len > 62) break;
        memcpy(line + n, p + i, len);
        n += len; i += len - 1;
        if (!p[i + 1] || p[i + 1] == ' ') brk = n, take = i + 1;
    }
    if (!brk) brk = n, take = n - *star;
    if (!take) return false;
    line[brk] = 0;
    for (int i = 0; i < take; i++) if (p[i] == '*') *star ^= 1;
    p += take;
    while (*p == ' ') p++;
    *s = p;
    return true;
}

int uiWrap(int x, int y, int w, const char *s, int c)
{
    char line[64];
    bool star = false;
    for (; wrapLine(&s, line, w, &star); y += 10) uiText(x, y, line, c);
    return y;
}

int uiSplit(const char *s, int w, char line[][64], int max)
{
    bool star = false;
    int n = 0;
    while (n < max && wrapLine(&s, line[n], w, &star)) n++;
    return n;
}

void uiButton(int x, int y, int w, int h, const char *s, bool hot)
{
    uiRect(x, y, w, h, hot ? K_GOLD : K_BAR);
    uiFrame(x, y, w, h, hot ? K_WHITE : K_GOLD);
    uiTextBig(x + (w - uiWidthBig(s)) / 2, y + (h - 16) / 2, s, hot ? K_BLACK : K_WHITE);
}

// ---------------------------------------------------------------- top-screen boxes
#define HTILES 406                                          // (there is room for 448 between the picture and the map)
// Boxes that can show at the same time must not share a cell: there is one map, and even the empty part of a box hides what is under it.
static struct { u8 x, y, w, h; u16 tile; } hbox[HB_COUNT] = {           // in 8 px cells
    {0, 0, 9, 3, 1}, {9, 0, 3, 3, 28}, {12, 0, 6, 3, 37}, {18, 0, 5, 3, 55}, {23, 0, 9, 3, 70}, {6, 3, 18, 2, 97}, {0, 3, 6, 2, 149}, {24, 3, 8, 2, 133}, {10, 7, 12, 3, 181}, {1, 20, 30, 4, 217}, {4, 17, 23, 3, 337},
    {3, 17, 26, 7, 217},                                    // what Y does: it stands in for the message and the radio, and has their tiles
    {2, 0, 28, 6, 1}, {4, 21, 24, 3, 169},                  // the menu's boxes reuse the flight tiles
    {0, 3, 5, 4, 161}};                                     // the marker, which moves about: it gives way to all the others
// They are drawn in a bank of video memory that nothing else uses, 16 KB, and copied to the screen's own when dirty.  No bytes: only 16 or 32 bits at a time.
#define htile ((u32 (*)[8])0x06894000)                      // 4bpp tiles
#define hmap ((u16 *)(htile + HTILES))
_Static_assert(HTILES * 32 + 32 * 24 * 2 <= 16384, "bank G");
static char hkey[HB_COUNT][100];
static bool hshown[HB_COUNT], hdirty[HB_COUNT];
static int hb;                                              // box being drawn

bool hudBegin(int box, const char *key)
{
    if (hshown[box] && !strncmp(hkey[box], key, sizeof hkey[box] - 1)) return false;
    strncpy(hkey[box], key, sizeof hkey[box] - 1);
    if (!hshown[box]) hmapDirty = true;
    hshown[box] = hdirty[box] = true;
    dmaFillWords(0, htile[hbox[box].tile], hbox[box].w * hbox[box].h * 32);
    hb = box;
    return true;
}
void hudWide(bool on)
{
    int w = on ? 26 : 18;                                   // (its tiles go on into those of HB_ARMS)
    if (hbox[HB_NAV].w == w) return;
    hudHide(HB_NAV); hudHide(HB_ARMS);
    hbox[HB_NAV].w = w;
}
void hudHide(int box) { if (hshown[box]) { hshown[box] = false; hmapDirty = true; } }
void hudClear(void)
{
    for (int i = 0; i < HB_COUNT; i++) hudHide(i);
}

// Sets up to 25 pixels of one row; tiles w across from tile t, clipped to w x h cells.
static inline __attribute__((always_inline)) void bitsRow(int t, int w, int h, int x, int y, u32 bits, int ink)
{
    static const u16 nib[16] = {0x0000, 0x0001, 0x0010, 0x0011, 0x0100, 0x0101, 0x0110, 0x0111, 0x1000, 0x1001, 0x1010, 0x1011, 0x1100, 0x1101, 0x1110, 0x1111};
    if ((unsigned)y >= (unsigned)h * 8) return;
    int c = x >> 3;
    u32 (*row)[8] = &htile[t + (y >> 3) * w];
    for (bits <<= x & 7; bits; bits >>= 8, c++) {
        if ((unsigned)c >= (unsigned)w || !(bits & 255)) continue;
        u32 m = nib[bits & 15] | (u32)nib[bits >> 4 & 15] << 16, *d = &row[c][y & 7];
        *d = (*d & ~(m * 15)) | m * ink;
    }
}
#define ROW(px, py, bits, ink) bitsRow(hbox[hb].tile, hbox[hb].w, hbox[hb].h, (px) - hbox[hb].x * 8, (py) - hbox[hb].y * 8, bits, ink)

void hudRect(int x, int y, int w, int h, int ink)
{
    int bw = hbox[hb].w, bh = hbox[hb].h * 8, x1 = x + w - hbox[hb].x * 8, y1 = y + h - hbox[hb].y * 8;
    x -= hbox[hb].x * 8; y -= hbox[hb].y * 8;
    x = CLAMP(x, 0, bw * 8); x1 = CLAMP(x1, 0, bw * 8); y = CLAMP(y, 0, bh); y1 = CLAMP(y1, 0, bh);
    for (int c = x >> 3; c * 8 < x1; c++) {
        int l = x - c * 8, r = c * 8 + 8 - x1;
        u32 m = 0xFFFFFFFF;
        if (l > 0) m &= 0xFFFFFFFF << (l * 4);
        if (r > 0) m &= 0xFFFFFFFF >> (r * 4);
        u32 v = (ink * 0x11111111u) & m;
        for (int j = y; j < y1; j++) {
            u32 *d = &htile[hbox[hb].tile + (j >> 3) * bw + c][j & 7];
            *d = (*d & ~m) | v;
        }
    }
}

ARM_CODE int hudStr(int x, int y, const char *s, int ink, bool big, bool outline)
{
    const u8 *font = big ? font16[0] : font8[0], *w = big ? w16 : w8;
    int h = big ? 16 : 8, end = x;
    for (int pass = outline ? 0 : 1; pass < 2; pass++) {
        int cx = x, c = ink;
        for (const char *p = s; *p; p++) {
            int len, k = buttonAt(p, &len), d = BUTTON_D(h);
            if (k >= 0) {
                int wide = buttonWide(k, d);
                if (pass) for (int j = 0; j < d; j++) {
                    u64 b = buttonRow(k, d, j);
                    for (int i = 0; i < wide; i += 24) ROW(cx + i, y + BUTTON_Y(h) + j, (u32)(b >> i) & 0xFFFFFF, big ? c : H_AMBER);
                }
                cx += wide + 1;
                p += len - 1;
                continue;
            }
            if (*p == '*') { c = c == ink ? H_AMBER : ink; continue; }
            int g = (u8)*p - 32;
            if (g < 0 || g > 95) g = 0;
            const u8 *f = font + g * h;
            if (pass) { for (int j = 0; j < h; j++) if (f[j]) ROW(cx, y + j, f[j], c); }
            else for (int j = -1; j <= h; j++) {            // the glyph grown by a pixel all round
                u32 b = (j > 0 ? f[j - 1] : 0) | (j >= 0 && j < h ? f[j] : 0) | (j < h - 1 ? f[j + 1] : 0);
                if (b) ROW(cx - 1, y + j, b | b << 1 | b << 2, H_EDGE);
            }
            cx += w[g];
        }
        end = cx;
    }
    return end;
}

// ---------------------------------------------------------------- little pictures for the bar at the top
static const char *const icon[NICON][8] = {
    [I_GEAR_DOWN] =  {"....##....", "....##....", "....##....", "...####...", "..##..##..", "..#....#..", "..##..##..", "...####..."},
    [I_GEAR_UP] =    {"", "...####...", "..##..##..", "..#....#..", "##########", "##########", "", ""},
    [I_FLAPS_DOWN] = {"", ".####.....", "#######...", "########..", ".......##.", "........##", ".........#", ""},
    [I_FLAPS_UP] =   {"", "", ".####.....", "########..", "##########", "", "", ""},
    [I_BRAKE] =      {".#..###..#.", "#..#...#..#", "#.#..#..#.#", "#.#..#..#.#", "#.#.....#.#", "#..#.#.#..#", ".#..###..#.", ""},
    [I_AIRBRAKE] =   {"..#....#..", "...#...#..", "...##..##.", "....#...#.", "##########", ".########.", "", ""},
    [I_HOT] =        {"...#....", "...##...", "..###.#.", ".####.##", "###.####", "##...###", "##...##.", ".#####.."},
    [I_HEALTH] =     {"########", "########", "########", "########", "########", ".######.", "..####..", "...##..."},
    [I_DOWN] =       {"...##...", ".######.", ".#.##.#.", "########", "########", ".#.##.#.", ".######.", "...##..."},
    [I_HANGAR] =     {"..####..", ".######.", "########", "##....##", "#......#", "#......#", "#......#", ""},
    [I_DAKOTA] =     {"...##...", "...##...", "########", "########", "...##...", "...##...", "..####..", ""},
    [I_SCORE] =      {"...#...", "...#...", "#######", ".#####.", "..###..", ".##.##.", ".#...#.", ""},
    [I_CAMERA] =     {"..###....", "#########", "###...###", "##..#..##", "##.###.##", "##..#..##", "###...###", "#########"},
    [I_HOOP] =       {"..####..", ".##..##.", "##....##", "#......#", "#......#", "##....##", ".##..##.", "..####.."}};
int iconWidth(int i) { int w = 0; for (int j = 0; j < 8; j++) { int n = strlen(icon[i][j]); if (n > w) w = n; } return w; }
static u32 iconRow(int i, int j) { u32 b = 0; for (int x = 0; icon[i][j][x]; x++) if (icon[i][j][x] == '#') b |= 1u << x; return b; }
void uiIcon(int x, int y, int i, int c) { for (int j = 0; j < 8; j++) for (u32 b = iconRow(i, j), k = 0; b; b >>= 1, k++) if (b & 1) uiRect(x + k, y + j, 1, 1, c); }
void hudIcon(int x, int y, int i, int ink) { for (int j = 0; j < 8; j++) { u32 b = iconRow(i, j); if (b) ROW(x, y + j, b, ink); } }

void hudArrow(int x, int y, int dir, int ink)               // drawn for up and up-right, turned for the rest
{
    static const u16 up[9] = {0x010, 0x038, 0x07C, 0x0FE, 0x1FF, 0x038, 0x038, 0x038, 0x038};
    static const u16 diag[9] = {0x1FC, 0x1F8, 0x1F0, 0x1F8, 0x1DC, 0x18E, 0x107, 0x002, 0x000};
    const u16 *g = dir & 1 ? diag : up;
    for (int j = 0; j < 9; j++) {
        u32 b = 0;
        for (int i = 0; i < 9; i++) {
            int u = i, v = j;
            for (int k = dir >> 1 & 3; k; k--) { int t = u; u = v; v = 8 - t; }     // a quarter turn back into the drawing
            if (g[v] >> u & 1) b |= 1u << i;
        }
        if (b) ROW(x, y + j, b, ink);
    }
}

void hudMark(int kind, int x, int y, const char *s)
{
    char k[40];
    if (kind == MARK_NONE) { hudHide(HB_MARK); return; }
    snprintf(k, sizeof k, "%d %d %d %s", kind, x, y, s);
    int cx = CLAMP((kind == MARK_LEFT ? 0 : kind == MARK_RIGHT ? 216 : x - 8) >> 3, 0, 27), cy = CLAMP((y - 10) >> 3, 3, 20);
    if (!hudBegin(HB_MARK, k)) return;
    if (cx != hbox[HB_MARK].x || cy != hbox[HB_MARK].y) { hbox[HB_MARK].x = cx; hbox[HB_MARK].y = cy; hmapDirty = true; }
    if (kind < MARK_LEFT) {
        int d = kind == MARK_UP ? 1 : -1;
        for (int j = 0; j < 9; j++) {                       // grows from the tip at y
            int half = j - 1;
            if (half >= 0) hudRect(x - half, y + d * j, half * 2 + 1, 1, H_EDGE);
            if (half > 1 && j < 8) hudRect(x - half + 2, y + d * j, half * 2 - 3, 1, H_AMBER);
        }
        return;
    }
    int w = uiWidth(s) + 5, l = kind == MARK_LEFT;
    hudRect(l ? 9 : 247 - w, y - 6, w, 13, H_PANEL);
    for (int j = -8; j <= 8; j++) {
        int n = 10 - abs(j), m = 8 - abs(j);
        hudRect(l ? 10 - n : 246, y + j, n, 1, H_EDGE);
        if (m > 1) hudRect(l ? 9 - m + 1 : 246, y + j, m - 1, 1, H_AMBER);
    }
    hudStr(l ? 12 : 250 - w, y - 3, s, H_WHITE, false, false);
}

void hudCommit(void)                                        // in the vertical blank
{
    logoCommit();
    if (hmapDirty) {
        hmapDirty = false;
        dmaFillWords(0, hmap, 32 * 24 * 2);
        for (int b = 0; b < HB_COUNT; b++) if (hshown[b])
            for (int j = 0; j < hbox[b].h; j++) for (int i = 0; i < hbox[b].w; i++) {
                u16 *m = &hmap[(hbox[b].y + j) * 32 + hbox[b].x + i];
                if (b < HB_MARK || !*m) *m = (hbox[b].tile + j * hbox[b].w + i) | 15 << 12;
            }
        dmaCopyWords(3, hmap, TOPMAP, 32 * 24 * 2);
    }
    for (int b = 0; b < HB_COUNT; b++) {
        if (!hdirty[b]) continue;
        hdirty[b] = false;
        int t = hbox[b].tile, n = hbox[b].w * hbox[b].h;
        const u32 *s = htile[t];
        u32 *d = (u32 *)TOPTILE + t * 8;
        for (int i = n * 8; i > 0; i -= 4) { *d++ = *s++; *d++ = *s++; *d++ = *s++; *d++ = *s++; }
    }
}
