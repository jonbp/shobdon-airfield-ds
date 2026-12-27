// Text over the 3D view: flight data, the way to go, warnings and messages.  One box is refreshed per frame.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arms.h"
#include "combat.h"
#include "game.h"
#include "mp.h"
#include "photo.h"
#include "race.h"
#include "ui.h"

static int kt(float v) { return (int)(KT(v) + 0.5f); }

static void strip(int x, int w)
{
    hudRect(x, 0, w, 19, H_PANEL);
    hudRect(x, 19, w, 1, H_GOLD);
}

// A bar with a frame, 6 high.  Its key is the pixels filled: never none while there is something left, and full only when it is.
static int meterFill(float part, int w) { return part <= 0 ? 0 : part >= 1 ? w - 2 : 1 + (int)(part * (w - 3)); }
static void meter(int x, int y, int w, int fill, int ink)
{
    hudRect(x, y, w, 6, H_DIM);
    hudRect(x + 1, y + 1, w - 2, 4, H_EDGE);
    hudRect(x + 1, y + 1, fill, 4, ink);
}

#define POWER_W 24
static void speedBox(void)
{
    char k[32], b[16];
    int v = kt(fl.ias), tone = coachSpeedTone(), p = engineOff(&fl) ? -1 : meterFill(ct.throttle, POWER_W);
    snprintf(k, sizeof k, "%d %d %d", v, tone, p);
    if (!hudBegin(HB_SPEED, k)) return;
    strip(0, 72);
    snprintf(b, sizeof b, "%d", v);
    hudStr(25 - uiWidthBig(b), 1, b, tone, true, false);
    hudStr(27, 1, "kt", H_DIM, false, false);
    if (fl.ac->glider) return;
    hudStr(27, 10, "Pwr", p < 0 ? H_RED : H_DIM, false, false);
    meter(70 - POWER_W, 11, POWER_W, p < 0 ? 0 : p, H_WHITE);
}

static void altBox(void)
{
    char k[32], b[16];
    int ft = (int)FT((float)fl.y), vs = (int)(fl.vs * 196.85f) / 50 * 50;
    if (fl.onGround) vs = 0;
    snprintf(k, sizeof k, "%d %d", ft, vs);
    if (!hudBegin(HB_ALT, k)) return;
    strip(184, 72);
    snprintf(b, sizeof b, "%d", ft);
    hudStr(220 - uiWidthBig(b), 1, b, H_WHITE, true, false);
    hudStr(222, 1, "ft", H_DIM, false, false);
    if (vs <= -10000 || vs >= 10000) snprintf(b, sizeof b, "%c%dk", vs > 0 ? '^' : '~', abs(vs) / 1000);        // (a fighter going straight up)
    else if (vs) snprintf(b, sizeof b, "%c%d", vs > 0 ? '^' : '~', vs > 0 ? vs : -vs);
    else strcpy(b, "level");
    hudStr(222, 10, b, !vs ? H_DIM : vs < -900 && fl.agl < 300 ? H_AMBER : H_GREEN, false, false);
}

static void headBox(void)
{
    static const char *const pt[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    char b[16];
    int h = (int)(flightHeading(&fl) * DEG + 0.5f) % 360;
    snprintf(b, sizeof b, "%03d\x7f", h);
    if (!hudBegin(HB_HEAD, b)) return;
    strip(96, 48);
    hudStr(98, 1, b, H_WHITE, true, false);
    hudStr(128, 6, pt[((h + 22) / 45) & 7], H_DIM, false, false);
}

static void navBox(bool marked)                             // marked: the marker shows the way, so the name needs no arrow
{
    if (!tgt.on) { hudHide(HB_NAV); return; }
    float dx = tgt.x - (float)fl.x, dz = tgt.z - (float)fl.z, d = fSqrt(dx * dx + dz * dz);
    int dir = ((int)((fAtan2(dx, -dz) - flightHeading(&fl)) * (8 / 6.2831853f) + 16.5f) & 7);
    char t[64], k[80];
    bool here = tgt.field && d < 800;                       // on top of the airfield: an arrow would only spin
    int n = here ? snprintf(t, sizeof t, "Over %s", tgt.name)
                 : snprintf(t, sizeof t, "%s  %d.%d nm", tgt.name, (int)(d / 1852), (int)(d / 185.2f) % 10), tone = 0;
    if (combatOn() && !fl.onGround) {                       // yards, and whether it is above or below
        float up = tgt.y - (float)fl.y;
        if (d < 1800) n = snprintf(t, sizeof t, "%s  %d yd", tgt.name, (int)(d * 1.0936f) / 20 * 20);
        if (fabsf(up) > 60) snprintf(t + n, sizeof t - n, "  *%c%d ft*", up > 0 ? '^' : '~', (int)(FT(fabsf(up)) / 100 + 0.5f) * 100);
        int l = strlen(t);
        if (uiWidth(t) + (marked ? 7 : 18) > 141 && l > 4) strcpy(t + l - 4, "*");                                    // (without "ft" there is room for the weapon)
    } else if (tgt.hoop || (tgt.mate && !fl.onGround)) {
        float up = tgt.y - (float)fl.y;
        tone = up > 30 ? 1 : up < -30 ? -1 : 0;
        if (tone) snprintf(t + n, sizeof t - n, "  *%c%d ft*", tone > 0 ? '^' : '~', (int)(FT(tgt.mate ? fabsf(up) : tgt.y) / 10 + 0.5f) * 10);       // (nothing to say while the height is right)
    } else if (setup.mission == M_SOAR && !gameGoalDone() && !fl.winch)
        snprintf(t + n, sizeof t - n, "  +%d of 2500 ft", (int)CLAMP(FT(gameGain()), 0, 2500) / 10 * 10);
    marked |= here;
    snprintf(k, sizeof k, "%d%s", marked ? 9 : dir, t);
    if (!hudBegin(HB_NAV, k)) return;
    int gap = marked ? 4 : 15, w = uiWidth(t) + gap + 3, x = 128 - w / 2;
    if (combatOn() && x + w > 190) x = 190 - w;
    if (x < 49) x = 49;                                     // (left of that is the tag, and in a fight the weapon is on the right)
    hudRect(x, 24, w, 11, H_PANEL);
    if (!marked) hudArrow(x + 3, 25, dir, H_AMBER);
    hudStr(x + gap, 26, t, H_WHITE, false, false);
}

// Two rows of little pictures either side of the heading.  On the left the aircraft: wheels and brakes, flaps and how far they are down.
static void stateBox(void)
{
    const Aircraft *a = fl.ac;
    bool moving = fl.gearPos > 0.02f && fl.gearPos < 0.98f, blink = moving && (g_frame & 16);
    int gear = !a->retract ? 0 : blink ? 1 : moving ? 2 : ct.gearDown ? 3 : 4, stop = ct.airbrake ? 2 : ct.brake ? 1 : 0;
    bool fighting = combatOn() && !fl.onGround;             // there wheels and flaps should be up: a reason to say so in amber
    char k[24], b[8];
    snprintf(k, sizeof k, "%d%d%d%d%d%d", gear, stop, ct.flaps, a->flapSteps, fight.jam && combatOn(), fighting);
    if (!hudBegin(HB_STATE, k)) return;
    strip(72, 24);
    if (gear > 1) hudIcon(73, 1, ct.gearDown ? I_GEAR_DOWN : I_GEAR_UP, gear == 2 ? H_AMBER : gear == 4 ? H_DIM : fighting ? H_AMBER : H_GREEN);
    if (stop) hudIcon(73, 10, stop == 2 ? I_AIRBRAKE : I_BRAKE, H_AMBER);
    else if (combatOn() && fight.jam) hudIcon(74, 10, I_HOT, H_RED);
    if (a->flapSteps) hudIcon(85, 1, ct.flaps ? I_FLAPS_DOWN : I_FLAPS_UP, !ct.flaps ? H_DIM : fighting ? H_AMBER : H_GREEN);
    if (ct.flaps) { snprintf(b, sizeof b, "%d", ct.flaps); hudStr(88, 10, b, fighting ? H_AMBER : H_GREEN, false, false); }
}

// On the right the mission: your health and raiders, hangars or the Dakota; pictures taken; hoops.
static void tallyRow(int y, int icon, int ink, const char *f, ...)
{
    char b[16];
    va_list v;
    va_start(v, f);
    vsnprintf(b, sizeof b, f, v);
    va_end(v);
    hudIcon(145 + (9 - iconWidth(icon)) / 2, y, icon, ink);
    hudStr(156, y, b, ink, false, false);
}
#define HEALTH_W 26
static int healthInk(int left) { return left <= 40 ? H_RED : left <= 70 ? H_AMBER : H_GREEN; }
static void healthRow(int y, int icon, int left)            // green, amber, then red as it runs down
{
    int ink = healthInk(left);
    hudIcon(145 + (9 - iconWidth(icon)) / 2, y, icon, ink);
    meter(156, y + 1, HEALTH_W, meterFill(left * 0.01f, HEALTH_W), ink);
}
// In a race: your place, the clock, and a strip that fills up with the turning points, lap by lap.  Not a pixel of its 40 is spare.
static void raceTally(void)
{
    char k[24], b[16];
    int t = raceTime() > 0 ? (int)raceTime() : 0, n = raceRank(), through;
    bool big = t < 600;                                     // (from ten minutes on the clock needs the room)
    const char *place = raceOrdinal(n);
    gameHoops(&through);
    snprintf(k, sizeof k, "r%d %d %d", n, through, t);
    if (!hudBegin(HB_TALLY, k)) return;
    strip(144, 40);
    hudStr(big ? 154 - uiWidthBig(place) / 2 : 144, big ? 1 : 5, place, n == 1 ? H_GREEN : H_WHITE, big, false);
    snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60);
    hudStr(185 - uiWidth(b), 5, b, raceDone() ? H_GREEN : raceLap() == 1 ? H_WHITE : H_AMBER, false, false);        // amber: the last lap
    for (int i = 0; i < RACE_TURNS; i++) hudRect(144 + i * 5 + i / RACE_LAP, 15, 4, 3, i < through ? H_GREEN : i == through ? H_AMBER : H_DIM);
}
static void tallyBox(void)
{
    if (raceOn()) { raceTally(); return; }
    char k[48];
    int through = 0, hoops = gameHoops(&through), well = 100 - (int)(fight.hurt + 0.5f), pal = 100 - (int)(fight.pal + 0.5f);
    int side = mpTeam(netMe < 0 ? 0 : netMe);               // flying together: our side's score and theirs
    if (mpOn) snprintf(k, sizeof k, "m%d %d %d", well, mpGame.score[side], combatOn() ? mpGame.score[!side] : -1);
    else if (combatOn()) snprintf(k, sizeof k, "c%d %d %d %d %d", well, fight.standing, pal, fight.score, fight.down * 100 + fight.total);
    else if (photoOn()) snprintf(k, sizeof k, "p%d", photoCount());
    else snprintf(k, sizeof k, "h%d %d", hoops, through);
    if (!hudBegin(HB_TALLY, k)) return;
    strip(144, 40);
    if (combatOn()) {
        healthRow(1, I_HEALTH, well);
        if (setup.mission == M_DEFEND) tallyRow(10, I_HANGAR, fight.standing < 2 ? H_RED : fight.standing < NUM_HANGAR ? H_AMBER : H_WHITE, "%d/%d", fight.standing, NUM_HANGAR);
        else if (setup.mission == M_ESCORT) healthRow(10, I_DAKOTA, pal);
        else if (setup.mission == M_RAIDS) tallyRow(10, I_SCORE, H_WHITE, "%d", fight.score);
        else if (mpOn) tallyRow(10, I_DOWN, mpGame.score[side] < mpGame.score[!side] ? H_AMBER : H_WHITE, "%d-%d", mpGame.score[side], mpGame.score[!side]);
        else tallyRow(10, I_DOWN, H_WHITE, "%d/%d", fight.down, fight.total);
    } else if (photoOn()) tallyRow(6, I_CAMERA, H_WHITE, "%d/%d", photoCount(), NUM_SIGHT);
    else if (hoops) tallyRow(6, I_HOOP, H_WHITE, "%d/%d", through, hoops);
}

static void tagBox(void)                                    // the one thing there is no room for in the bar
{
    if (setup.mission != M_DEFEND && setup.mission != M_ESCORT) { hudHide(HB_TAGS); return; }
    char b[24];
    snprintf(b, sizeof b, "%d/%d", fight.down, fight.total);
    if (!hudBegin(HB_TAGS, b)) return;
    hudRect(0, 24, uiWidth(b) + 16, 11, H_PANEL);
    hudIcon(3, 25, I_DOWN, H_WHITE);
    hudStr(14, 26, b, H_WHITE, false, false);
}

static void armsBox(void)                                   // the weapon that A fires, and what is left of it
{
    char b[24];
    int tone;
    bool on = combatOn() && !fl.onGround && armsTag(b, sizeof b, &tone);
    hudWide(!on);
    if (!on) { hudHide(HB_ARMS); return; }
    if (!hudBegin(HB_ARMS, b)) return;
    int w = uiWidth(b) + 7;
    hudRect(256 - w, 24, w, 11, H_PANEL);
    hudStr(260 - w, 26, b, tone == 3 ? H_RED : tone ? H_AMBER : H_WHITE, false, false);
}

static void warnBox(void)
{
    const char *w = coachWarning();
    if (!w || (g_frame & 63) > 47) { hudHide(HB_WARN); return; }
    if (!hudBegin(HB_WARN, w)) return;
    int n = uiWidthBig(w) + 16, x = 128 - n / 2;
    hudRect(x, 58, n, 20, H_RED);
    hudRect(x, 58, n, 1, H_WHITE); hudRect(x, 77, n, 1, H_WHITE);
    hudStr(x + 8, 60, w, H_WHITE, true, false);
}

// Two lines of about the same length, rather than a long one with a lonely word below it.
static int evenly(const char *m, int w, char line[3][64])
{
    int n = uiSplit(m, w, line, 3);
    if (n != 2) return n > 2 ? 2 : n;
    for (int t = uiWidth(m) / 2 + 2; t < w; t += 8) if (uiSplit(m, t, line, 3) == 2) return 2;
    return uiSplit(m, w, line, 2);
}

static void messageBox(void)
{
    static const u8 bar[4] = {H_GOLD, H_AMBER, H_GREEN, H_RED};
    int tone;
    const char *m = gameMessage(&tone);
    if (!m) { hudHide(HB_MSG); return; }
    char k[96];
    snprintf(k, sizeof k, "%d%s", tone, m);
    if (!hudBegin(HB_MSG, k)) return;
    char line[3][64] = {"", "", ""};
    int n = evenly(m, 224, line), w = 0;
    for (int i = 0; i < n; i++) if (uiWidth(line[i]) > w) w = uiWidth(line[i]);
    int h = n * 10 + 6, y = 190 - h, x = 128 - (w + 16) / 2;
    hudRect(x, y, w + 16, h, H_PANEL);
    hudRect(x, y, w + 16, 1, H_GOLD); hudRect(x, y + h - 1, w + 16, 1, H_GOLD);
    hudRect(x, y, 3, h, bar[tone]); hudRect(x + w + 13, y, 3, h, bar[tone]);
    for (int i = 0; i < n; i++) hudStr(128 - uiWidth(line[i]) / 2, y + 4 + i * 10, line[i], H_WHITE, false, false);
}

// ---------------------------------------------------------------- what the other buttons do while Y is held
static void badge(int x, int y, const char *c, int fill)    // a round button, 13 x 13
{
    static const u8 half[13] = {2, 4, 5, 5, 6, 6, 6, 6, 6, 5, 5, 4, 2};
    for (int j = 0; j < 13; j++) hudRect(x + 6 - half[j], y + j, half[j] * 2 + 1, 1, fill);
    hudStr(x + 4, y + 3, c, H_EDGE, false, false);
}

static void lensBox(void)                                   // looking through the camera: the message below says how good the picture would be
{
    if (!hudBegin(HB_RADIO, "\1lens")) return;
    hudRect(34, 141, 180, 17, H_PANEL);
    badge(38, 143, "A", H_GOLD);
    int x = hudStr(55, 146, "Take the picture", H_WHITE, false, false);
    hudStr(x + 9, 146, "*D-pad*  Steer", H_WHITE, false, false);
}

// The words follow what controls() in main.c does with each key: change both together.
#define KEYS_WAIT 0.2f                                      // someone who knows the combination is done before this
static bool keysBox(void)
{
    enum { UP, DOWN, LEFT, RIGHT };
    static const u16 key[4] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT};
    static const char *const arrow[4] = {"^", "~", "{", "}"};
    if (yHold.t < KEYS_WAIT || fl.crash || photoLens()) { hudHide(HB_KEYS); return false; }
    const Aircraft *a = fl.ac;
    bool fighting = combatOn() && !fl.onGround, on[4] = {false}, air = a->glider || (a->jets && !fl.onGround);
    u32 asks = coachAsks(), hit = yHold.keys;
    bool l = hit & KEY_LEFT, r = hit & KEY_RIGHT;           // while pressed, a switch says what it has just done; after that, what it would do next
    const char *what[4] = {NULL}, *when[4] = {NULL};        // when: why it does nothing just now
    if (fighting) { what[UP] = "More power"; what[DOWN] = "Less power"; on[UP] = on[DOWN] = true; }
    else if (a->flapSteps) {
        what[UP] = "Raise flaps"; on[UP] = ct.flaps > 0;
        what[DOWN] = "Lower flaps"; on[DOWN] = ct.flaps < a->flapSteps;
    }
    if (a->retract) { what[RIGHT] = r && !fl.onGround ? (ct.gearDown ? "Gear going down" : "Gear coming up") : ct.gearDown ? "Raise gear" : "Lower gear"; on[RIGHT] = !fl.onGround; when[RIGHT] = "once flying"; }
    else if (photoOn()) { what[RIGHT] = "Next place"; on[RIGHT] = true; }
    if (air) { what[LEFT] = l ? (airLever ? "Airbrakes open" : "Airbrakes shut") : airLever ? "Shut airbrakes" : "Open airbrakes"; on[LEFT] = true; }
    else if (!fighting) { what[LEFT] = fl.onGround && l ? (ct.brake ? "Brakes on" : "Brakes off") : fl.onGround && ct.brake ? "Release brakes" : "Set brakes"; on[LEFT] = fl.onGround; when[LEFT] = "once landed"; }
    const char *onA = yHold.map ? "Zoom in" : !mpOn ? fighting && armsCount() > 1 ? "Next weapon" : NULL : yHold.radio ? "Say it" : "Flare", *onB = yHold.map ? "Zoom out" : !mpOn ? "Last one" : yHold.radio ? "Flare" : mpSmoke ? "Smoke off" : "Smoke";
    if (yHold.radio) {
        what[UP] = "Line above"; what[DOWN] = "Line below"; what[LEFT] = mpSmoke ? "Smoke off" : "Smoke"; what[RIGHT] = "Next arrow";
        on[UP] = on[DOWN] = on[LEFT] = on[RIGHT] = true;
    }
    bool wheel = !setup.assist && !a->fbw && !onA && (!fl.onGround || fl.tas < 2);
    char k[64], b[24];
    int n = snprintf(k, sizeof k, "%d %d%d%d%d%d%d%d", wheel ? kt(flightTrimSpeed(&fl)) * 4 + (hit & KEY_L ? 1 : 0) + (hit & KEY_R ? 2 : 0) : -1, fighting, ct.flaps, ct.gearDown, airLever, yHold.map + yHold.radio * 2 + mpOn * 4, fl.onGround && ct.brake, mpSmoke);
    for (int i = 0; i < 4; i++) k[n++] = 'a' + on[i] + ((asks & key[i]) ? 2 : 0) + ((hit & key[i]) ? 4 : 0);
    k[n++] = '0' + (onA ? (hit & KEY_A ? 1 : 0) + (hit & KEY_B ? 2 : 0) : 0);
    k[n] = 0;
    hudHide(HB_MSG); hudHide(HB_RADIO);                     // it is drawn over their tiles
    if (!hudBegin(HB_KEYS, k)) return true;
    hudRect(24, 136, 208, 56, H_PANEL);
    hudRect(24, 136, 208, 1, H_GOLD); hudRect(24, 191, 208, 1, H_GOLD);
    badge(30, 141, "Y", H_GOLD);
    hudStr(46, 144, "+", H_WHITE, false, false);
    if (!fighting && ct.flaps) {
        snprintf(b, sizeof b, "Flaps %d of %d", ct.flaps, a->flapSteps);
        hudStr(228 - uiWidth(b), wheel ? 139 : 144, b, H_GREEN, false, false);
    }
    hudRect(123, 148, 11, 29, H_EDGE); hudRect(114, 157, 29, 11, H_EDGE);       // the D-pad, with what each side of it does
    hudRect(124, 158, 9, 9, H_BAR);
    for (int i = 0; i < 4; i++) {
        int x = 124 + (i == LEFT ? -9 : i == RIGHT ? 9 : 0), y = 158 + (i == UP ? -9 : i == DOWN ? 9 : 0);
        bool live = what[i] && on[i], lit = live && (hit & key[i]), wanted = live && (asks & key[i]);
        hudRect(x, y, 9, 9, lit ? H_GREEN : wanted ? H_GOLD : live ? H_BAR : H_PANEL);
        hudStr(x + (i < LEFT ? 1 : i == LEFT ? 2 : 3), y + 1, arrow[i], lit || wanted ? H_EDGE : live ? H_WHITE : H_BAR, false, false);
        if (!what[i]) continue;
        int ink = lit ? H_GREEN : wanted ? H_AMBER : live ? H_WHITE : H_DIM, w = uiWidth(what[i]);
        const char *why = live ? NULL : when[i];
        if (i < LEFT) { hudStr(128 - w / 2, i == UP ? 139 : 179, what[i], ink, false, false); continue; }
        hudStr(i == LEFT ? 111 - w : 147, why ? 154 : 159, what[i], ink, false, false);
        if (why) hudStr(i == LEFT ? 111 - uiWidth(why) : 147, 164, why, ink, false, false);
    }
    if (wheel) {
        snprintf(b, sizeof b, "Trim %d kt", kt(flightTrimSpeed(&fl)));
        hudStr(228 - uiWidth(b), !fighting && ct.flaps ? 148 : 144, b, H_AMBER, false, false);
        badge(30, 175, "L", hit & KEY_L ? H_GREEN : H_GOLD);
        hudStr(46, 178, "Nose ~", hit & KEY_L ? H_GREEN : H_WHITE, false, false);
        badge(213, 175, "R", hit & KEY_R ? H_GREEN : H_GOLD);
        hudStr(210 - uiWidth("Nose ^"), 178, "Nose ^", hit & KEY_R ? H_GREEN : H_WHITE, false, false);
    }
    if (onA) {
        badge(30, 175, "A", hit & KEY_A ? H_GREEN : H_GOLD);
        hudStr(46, 178, onA, hit & KEY_A ? H_GREEN : H_WHITE, false, false);
        int x = 228 - uiWidth(onB);
        badge(x - 16, 175, "B", hit & KEY_B ? H_GREEN : H_GOLD);
        hudStr(x, 178, onB, hit & KEY_B ? H_GREEN : H_WHITE, false, false);
    }
    return true;
}

static void radioBox(void)
{
    const char *m = mpOn ? mpShown() : NULL;                // the others come before the airfield
    if (!m) m = radioText();
    if (photoLens()) { lensBox(); return; }
    if (!m) { hudHide(HB_RADIO); return; }
    if (!hudBegin(HB_RADIO, m)) return;
    char line[3][64] = {"", "", ""};
    int n = evenly(m, 166, line), w = 0;
    for (int i = 0; i < n; i++) if (uiWidth(line[i]) > w) w = uiWidth(line[i]);
    int h = n * 10 + 3, y = 160 - h, x = 124 - (w + 10) / 2;
    hudRect(x, y, w + 10, h, H_PANEL);
    for (int i = 0; i < n; i++) hudStr(x + 5, y + 2 + i * 10, line[i], H_WHITE, false, false);
}

// The way to go.  In view: a chevron over the next hoop, the runway or the raider, which are hard to pick out from a mile away.  Out of
// view: an arrow against the edge of the screen on the side to turn to, as high as the target would be, with the degrees still to turn.
static void marker(void)
{
    static int side;                                        // straight behind, both ways are as good: stay with the one it showed
    float dx = tgt.x - FX2F(cam.pos.x), dy = tgt.y - FX2F(cam.pos.y), dz = tgt.z - FX2F(cam.pos.z), d = fSqrt(dx * dx + dz * dz) + 0.1f;
    float fx = -cam.b[0], fz = -cam.b[2], l = 1 / (fSqrt(fx * fx + fz * fz) + 1);
    if (!tgt.on || (tgt.field && d < 800)) { hudMark(MARK_NONE, 0, 0, ""); return; }
    fx *= l; fz *= l;
    float along = dx * fx + dz * fz, across = dz * fx - dx * fz;
    if (along > d * -0.95f || !side) side = across < 0 ? -1 : 1;
    if (along < d * 0.17f) {                                // beyond 80 degrees: as if it were just there, so that it has a place on the screen
        along = d * 0.17f; across = side * d * 0.985f;
        dx = along * fx - across * fz; dz = along * fz + across * fx;
    }
    float f = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]), least = 4096 * 0.05f * d, s = 183.0f / (f > least ? f : least);
    float x = (dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * s, y = (dx * cam.u[0] + dy * cam.u[1] + dz * cam.u[2]) * s;
    if (fabsf(x) > 118) {
        char b[8];
        float turn = fabsf(fAtan2(tgt.x - (float)fl.x, -(tgt.z - (float)fl.z)) - flightHeading(&fl)) * DEG;
        if (turn > 180) turn = 360 - turn;
        snprintf(b, sizeof b, "%d\x7f", (int)(fabsf(turn) / 5 + 0.5f) * 5);
        hudMark(x < 0 ? MARK_LEFT : MARK_RIGHT, 0, CLAMP(96 - (int)(y * 118 / fabsf(x)), 62, yHold.t > 0 ? 122 : 138), b);
        return;
    }
    if (d < (combatOn() ? 80 : 350) && y > -54 && y < 44) { hudMark(MARK_NONE, 0, 0, ""); return; }      // too close to miss
    y += tgt.hoop ? gameHoopSize() * 4096 * s + 3 : combatOn() ? 7 * 4096 * s + 6 : 4;
    if (y > 44) hudMark(MARK_UP, 128 + (int)x, 42, "");
    else hudMark(MARK_HERE, 128 + (int)x, y < -54 ? 150 : 96 - (int)y, "");
}

void hudFlight(bool mark)
{
    if (fight.dying > 0) {                                  // no longer flying: a clear view
        for (int b = HB_SPEED; b <= HB_WARN; b++) hudHide(b);
        hudHide(HB_RADIO); hudHide(HB_KEYS);
        hudMark(MARK_NONE, 0, 0, "");
        messageBox();
        return;
    }
    bool keys = keysBox();
    mark = mark && !fl.crash && !photoLens();               // (from the tower or through the camera, its edges say nothing about where to turn)
    switch (g_frame & 3) {
    case 0: speedBox(); stateBox(); warnBox(); break;
    case 1: altBox(); tagBox(); armsBox(); break;
    case 2: headBox(); tallyBox(); if (!keys) messageBox(); break;
    case 3: navBox(mark); if (!keys) radioBox(); break;
    }
    if (mark) marker(); else hudMark(MARK_NONE, 0, 0, "");
}

void hudDemo(const char *name, const char *what)            // below, as the name of the game is at the top
{
    char k[96];
    snprintf(k, sizeof k, "%s %s", name, what);
    if (!hudBegin(HB_FOOT, k)) return;
    int x = 128 - (uiWidthBig(name) + 8 + uiWidth(what)) / 2;
    hudStr(x, 171, name, H_WHITE, true, true);
    hudStr(x + uiWidthBig(name) + 8, 177, what, H_WHITE, false, true);
}

void hudMenu(void)
{
    static const char *const level[6] = {"", "easy to fly", "a step up", "tricky", "hard", "expert only"};
    const Aircraft *a = &aircraft[setup.ac];
    char k[96], b[64];
    snprintf(b, sizeof b, "%s, %s", a->role, level[a->stars]);
    snprintf(k, sizeof k, "%s %s", a->name, b);
    if (hudBegin(HB_NAME, k)) {
        hudStr(128 - uiWidthBig(a->name) / 2, 8, a->name, H_WHITE, true, true);
        hudStr(128 - uiWidth(b) / 2, 28, b, H_WHITE, false, true);
    }
    const Airfield *f = &airfields[setup.field];
    const Runway *r = &f->rw[setup.end >> 1];
    snprintf(b, sizeof b, "%s, runway %02d", f->name, setup.end & 1 ? r->hi : r->lo);
    if (hudBegin(HB_FOOT, b)) hudStr(128 - uiWidth(b) / 2, 176, b, H_WHITE, false, true);
}
