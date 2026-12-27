#pragma once
#include "common.h"
// 256x192 8bpp back buffer for the touch screen, plus boxes of text on the top screen.
// In every string, *stars* switch to the highlight colour; round the name of a button (*A*, *START*) they draw the button itself.
// The 8 px font has solid arrows at ^ (up), ~ (down), { (left) and } (right); \x7f is the degree sign.
extern u8 *sub;
enum { K_WHITE = 224, K_DIM, K_BAR, K_AMBER, K_SKY, K_GROUND, K_LINE, K_GREEN, K_RED, K_BLACK, K_DARK, K_PLANE, K_GOLD, K_ROUTE, K_WATER, K_SHADE, K_PLAYER };         // K_PLAYER + 0..3: the players' colours when flying together

bool uiInit(void);
bool uiLoadSub(const char *file);               // full-screen picture + palette into `sub`
bool uiLoadTop(const char *file);               // picture into the top overlay layer
void uiPictureFade(int dark);            // the title picture without the name of the game: 0 .. 16 = gone
#define LOGO_STEPS 10                   // STEPS in tools/gfx/make_title.py
void uiLogo(int k);                     // the name over the 3D picture: 0 = as on the title picture (which must be dark) .. LOGO_STEPS, one after the other; -1 = none
void uiTopLayer(bool overlay, bool show3d);
void uiHudPalette(void);
void uiSubPalette(void);                        // (re)install the engine's reserved colours
void uiFlush(int x, int y, int w, int h);
void uiRect(int x, int y, int w, int h, int c);
void uiFrame(int x, int y, int w, int h, int c);
void uiLine(int x0, int y0, int x1, int y1, int c);         // clipped to the screen
int uiText(int x, int y, const char *s, int c);             // 8 px font, proportional; returns end x
int uiTextBig(int x, int y, const char *s, int c);          // 16 px font
int uiWidth(const char *s);
int uiWidthBig(const char *s);
void uiCentre(int y, const char *s, int c, bool big);
int uiWrap(int x, int y, int w, const char *s, int c);      // returns the y below the last line
int uiSplit(const char *s, int w, char line[][64], int max);  // same wrapping, into separate lines
void uiButton(int x, int y, int w, int h, const char *s, bool hot);

// Top screen.  Each box owns a fixed block of tiles and is redrawn only when its key text changes.
enum { HB_SPEED, HB_STATE, HB_HEAD, HB_TALLY, HB_ALT, HB_NAV, HB_TAGS, HB_ARMS, HB_WARN, HB_MSG, HB_RADIO, HB_KEYS, HB_NAME, HB_FOOT, HB_MARK, HB_COUNT };
enum { H_WHITE = 1, H_AMBER, H_GREEN, H_RED, H_GOLD, H_PANEL, H_BAR, H_DIM, H_EDGE };
bool hudBegin(int box, const char *key);                    // false if the box already shows this
void hudHide(int box);
void hudWide(bool on);                                      // HB_NAV may have the room of HB_ARMS
void hudClear(void);
void hudRect(int x, int y, int w, int h, int ink);          // screen pixels, clipped to the box
int hudStr(int x, int y, const char *s, int ink, bool big, bool outline);
enum { I_GEAR_DOWN, I_GEAR_UP, I_FLAPS_DOWN, I_FLAPS_UP, I_BRAKE, I_AIRBRAKE, I_HOT, I_HEALTH, I_DOWN, I_HANGAR, I_DAKOTA, I_SCORE, I_CAMERA, I_HOOP, NICON };
void hudIcon(int x, int y, int icon, int ink);              // 8 high, up to 11 wide
void uiIcon(int x, int y, int icon, int c);                 // the same on the touch screen
int iconWidth(int icon);
void hudArrow(int x, int y, int dir, int ink);              // 9 x 9; dir 0..7 clockwise, 0 = straight ahead
enum { MARK_NONE, MARK_HERE, MARK_UP, MARK_LEFT, MARK_RIGHT };
void hudMark(int kind, int x, int y, const char *s);        // the way to go: a chevron with its tip at (x, y), or an arrow against the left or right edge at height y, with a few letters
void hudCommit(void);
