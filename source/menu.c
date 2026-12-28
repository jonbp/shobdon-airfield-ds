// Touch-screen pages: flight plan, airfield map, controls, options, pause and result.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "arms.h"
#include "audio.h"
#include "combat.h"
#include "traffic.h"
#include "game.h"
#include "mp.h"
#include "photo.h"
#include "race.h"
#include "save.h"
#include "season.h"
#include "ui.h"
#include "world.h"

enum { R_MISSION, R_AC, R_FIELD, R_RWY, R_SKY, R_WX, R_ASSIST, R_BUTTONS, NROW };
enum { B_CONTROLS, B_FLY, B_LOG, B_OPTIONS };
enum { PAGE_NONE, PAGE_CONTROLS, PAGE_OPTIONS, PAGE_FIELD, PAGE_HANGAR, PAGE_ICONS, PAGE_CREDITS, PAGE_LOG, PAGE_STAMPS, PAGE_STARS, PAGE_RACK };        // opened on top of the flight plan or the pause page
static int sel = R_BUTTONS, bsel = B_FLY, page;
static bool redraw, inMenu;
static const char *const rowName[NROW - 1] = {"Mission", "Aircraft", "Airfield", "Runway", "Time", "Weather", "Handling"};
static const char *const assistName[3] = {"Realistic", "Some help", "Easy"};
#define ROW_Y 21
#define ROW_H 16

static int wantField, gaveField = -1;                       // the airfield the player chose; the one that stands in for it, if a mission or an aircraft needs another
static void syncField(void) { if (setup.field != gaveField) { wantField = setup.field; gaveField = -1; } }
static void tick(void) { audioPlay(SND_TICK, 60); }

void backdrop(const char *title, const char *right)
{
    uiRect(0, 0, 256, 192, K_DARK);
    uiRect(0, 0, 256, 18, K_BAR);
    uiRect(0, 18, 256, 1, K_GOLD);
    uiTextBig(8, 1, title, K_GOLD);
    if (right) uiText(248 - uiWidth(right), 6, right, K_WHITE);
}

static void stars(int x, int y, int n, int max)
{
    for (int i = 0; i < max; i++) {
        int c = i < n ? K_AMBER : K_SHADE, sx = x + i * 11;
        uiRect(sx + 4, y, 1, 9, c); uiRect(sx + 3, y + 2, 3, 6, c); uiRect(sx, y + 3, 9, 2, c); uiRect(sx + 1, y + 5, 7, 1, c);
        uiRect(sx + 1, y + 7, 2, 2, c); uiRect(sx + 6, y + 7, 2, 2, c); uiRect(sx + 2, y + 6, 5, 1, c);
    }
}

// ---------------------------------------------------------------- facts about the current plan
static bool from26(void) { return setup.mission == M_CIRCUIT || raceOn(); }      // whatever the wind
static bool locked(int r)                                   // fixed by the mission
{
    return (r == R_AC && setup.mission == M_SOAR) || (r == R_FIELD && !gameFieldOk(1)) || (r == R_RWY && from26());
}

static int runwayText(char *b, int n, const Airfield *a, int end)
{
    const Runway *w = &a->rw[end >> 1];
    float dx = w->bx - w->ax, dz = w->bz - w->az;
    return snprintf(b, n, "%02d, %s, %d m", end & 1 ? w->hi : w->lo, w->grass ? "grass" : "tarmac", (int)fSqrt(dx * dx + dz * dz));
}

const char *planTime(char *b, int n)
{
    if (setup.now && (!mpOn || mpHost())) {
        static const char *const word[NUM_SKY] = {"dawn", "day", "dusk", "night"};
        snprintf(b, n, "Now (%s)", word[setup.sky]);
    } else snprintf(b, n, "%s", skies[setup.sky].name);
    return b;
}

static void rowValue(int r, char *b, int n)
{
    const Airfield *a = &airfields[setup.field];
    switch (r) {
    case R_MISSION: snprintf(b, n, "%s", missions[setup.mission].name); break;
    case R_AC: snprintf(b, n, "%s", aircraft[setup.ac].name); break;
    case R_FIELD: snprintf(b, n, "%s", a->name); break;
    case R_RWY: if (combatOn()) rackText(setup.ac, b, n); else runwayText(b, n, a, setup.end); break;
    case R_SKY: planTime(b, n); break;
    case R_WX: snprintf(b, n, "%s", weatherAt(setup.wx)->name); break;
    case R_ASSIST: snprintf(b, n, "%s", assistName[setup.assist]); break;
    }
}

static const char *fromShobdon(const Airfield *a, char *b, int n)     // "25 nm north-west"
{
    static const char *const pt[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    float dx = a->x - airfields[0].x, dz = a->z - airfields[0].z;
    if (a == airfields) return "home";
    snprintf(b, n, "%d nm %s", (int)(fSqrt(dx * dx + dz * dz) / 1852 + 0.5f), pt[(int)(fAtan2(dx, -dz) * (8 / 6.2831853f) + 8.5f) & 7]);
    return b;
}

static void runwayWind(char *b, int n)
{
    const Weather *w = &weathers[setup.wx];
    const Runway *r = &airfields[setup.field].rw[setup.end >> 1];
    float rel = w->windFrom == -1 ? 0 : w->windFrom == -2 ? 1.25f : w->windFrom / DEG - runwayHeading(r) - (setup.end & 1 ? 3.1415927f : 0);
    float head = fCos(rel) * w->windKt, cross = fSin(rel) * w->windKt;
    if (w->windKt < 4) snprintf(b, n, "Hardly any wind, so either end will do.");
    else if (head < -3) snprintf(b, n, "%d kt from behind. The other end is better: aircraft take off and land into the wind.", (int)(-head + 0.5f));
    else if (fabsf(cross) > w->windKt * 0.7f) snprintf(b, n, "Wind across the runway from the %s: %d kt. Expect to drift.", cross > 0 ? "right" : "left", (int)(fabsf(cross) + 0.5f));
    else snprintf(b, n, "Into the wind: %d kt. A good choice.", (int)(head + 0.5f));
}

static const char *help(char *h, int n)
{
    static const char *const skyHelp[4] = {"Soft early light, with some haze in the distance.", "Clear light. The easiest time to find your way.",
                                           "Low sun, and the lights are on along tarmac runways.", "Town and runway lights show the way. Hard to judge your height."};
    static const char *const assist[3] = {"Like the real thing. Trim it with *Y* and *L* / *R*, use the rudder, and mind the stall: it can spin.",
                                          "Smooths out the bumps, but the aircraft can still stall.",
                                          "It levels itself, resists stalling and helps you land. For rolls and loops, hold *L* + *R*."};
    const Aircraft *a = &aircraft[setup.ac];
    const Airfield *f = &airfields[setup.field];
    const Weather *w = weatherAt(setup.wx);
    char t[32], t2[48];
    switch (sel) {
    case R_AC:
        if (locked(sel)) return "Soaring is always flown in the ASK 21 glider.";
        if (combatOn()) return setup.ac == AC_TYPHOON ? "A Typhoon against Messerschmitts. Not very fair, but great fun." : setup.ac == AC_MUSTANG ? "Faster than the raiders, but they turn tighter. Dive, shoot and climb away." :
                                setup.ac == AC_MOSQUITO ? "Four cannon in the nose: every hit counts double. Slow to turn, so aim early." : a->guns > 0 ? "What this mission was made for. Press *A* to see all the others." :
                                a->glider ? "No engine, and yet it goes to war. Stay high, and let the weapons do the work." : a->mass > 20000 ? "It turns like a house, but it can carry anything, and take a lot of damage." :
                                "It was never meant to fight, but anything can carry weapons. The raiders fly slower for it.";
        if (setup.field == gaveField && !gameFits(setup.ac, wantField)) snprintf(h, n, "It needs %d m of tarmac, so it flies from %s. Press *A* to see the whole hangar.", (int)a->runway, f->name);
        else snprintf(h, n, "%s Press *A* to see the whole hangar.", a->blurb);
        return h;
    case R_FIELD:
        if (locked(sel)) return setup.mission == M_ESCORT ? "The Dakota is on its way home to Shobdon." : "This mission is always flown from Shobdon.";
        if (setup.field) snprintf(t2, sizeof t2, "%s of Shobdon. ", fromShobdon(f, t, sizeof t));
        else t2[0] = 0;
        snprintf(h, n, "%sPress *A* to choose from %d airfields on a map.", t2, numAirfields);
        return h;
    case R_RWY:
        if (locked(sel)) return raceOn() ? "The race starts from runway 26, whatever the wind." : "The circuit at Shobdon is flown from runway 26.";
        if (combatOn()) { snprintf(h, n, "%d of %d kg. Press *A* to choose what hangs under the wings.", rackLoad(setup.ac, -1), rackCarry(setup.ac)); return h; }
        if (setup.sky == 3 && f->rw[setup.end >> 1].grass) return "Grass runways have no lights. Choose tarmac to see the runway at night.";
        runwayWind(h, n);
        return h;
    case R_SKY:
        if (setup.now) {
            time_t now = time(NULL);
            const struct tm *c = localtime(&now);
            snprintf(h, n, "It is %d:%02d by the clock in your console, so this is how light it is at Shobdon today.", c->tm_hour, c->tm_min);
            return h;
        }
        return skyHelp[setup.sky];
    case R_WX:
        if (setup.mission == M_SOAR && w->thermal < 4) return "Not much rising air. Choose Soaring day for the best chance of staying up.";
        snprintf(h, n, "%d kt of wind%s. %s", w->windKt, w->gustKt > 3 ? " with gusts" : "", w->note);
        return h;
    case R_ASSIST:
        if (combatOn()) return setup.assist == 2 ? "Easy to fly: the power looks after itself, the gunsight helps you aim and the raiders are less skilled."
                                            : setup.assist == 1 ? "You fly the turns yourself, the raiders are better pilots and the gunsight helps less." : "No help at all, not even with the power, against pilots who know their business.";
        return assist[setup.assist];
    case R_BUTTONS:
        if (bsel == B_CONTROLS) return "See what every button does.";
        if (bsel == B_LOG) return "Your hours and landings, your stars, and a passport with a stamp for every airfield. *X* opens it too.";
        if (bsel == B_OPTIONS) return "Music, flying tips, radio calls, the seasons, the D-pad, engine failures and the credits.";
    }
    if (raceOn() && raceBest(setup.ac)) {
        snprintf(h, n, "Two laps, all turns to the left. Your best in this aircraft: %s. Cups won: %d.", raceClock(t, sizeof t, raceBest(setup.ac)), raceBook.cups);
        return h;
    }
    return missions[setup.mission].brief;
}

// ---------------------------------------------------------------- controls and options pages
enum { O_MUSIC, O_TIPS, O_RADIO, O_SEASON, O_DPAD, O_FAIL, NOPT };
#define OPT_H 20
static int osel;
static int cy, cstep;
static void key(const char *k, const char *does) { uiText(8, cy, k, K_WHITE); uiText(92, cy, does, K_WHITE); cy += cstep; }
static void controlsDraw(void)                              // only what this aircraft has, in this mission; first the plain buttons, then those that go with Y
{
    const Aircraft *a = &aircraft[setup.ac];
    bool guns = combatOn(), lens = photoOn();
    backdrop("Controls", guns ? missions[setup.mission].name : a->name);
    cy = 23;
    bool wheel = !setup.assist && !a->fbw;
    cstep = lens || wheel || setup.assist == 2 || (guns && a->jets) ? 10 : 11;   // (the longest lists)
    key("*D-pad*", setup.invert ? "Up: nose up. Down: nose down." : "Down: nose up. Up: nose down.");
    if (guns) { key("*A*", "Hold to fire"); key("*B*", "Hold to look at the raider"); key("Tap *B*", "Follow another raider"); }
    else if (a->glider) { key("*A*", "Let go of the winch cable"); key("*B*", "Hold for airbrakes and brake"); }
    else { key("*A* / *B*", "More / less power"); key("*B*", "On the ground: brake"); }
    key("*L* / *R*", guns ? "Rudder: fine aiming" : a->glider ? "Rudder. Use it in every turn." : "Rudder. Steers on the ground.");
    if (setup.assist == 2) key("*L* + *R*", "With the D-pad: rolls, loops");
    key("*X*", "Change the view");
    key("*SELECT*", mpOn ? "Instruments / map / radio" : "Instruments / map");
    key("*START*", "Pause");
    uiRect(8, cy + 1, 240, 1, K_BAR);
    cy += 5;
    uiText(8, cy, "Hold *Y* and press:", K_WHITE);
    uiText(248 - uiWidth("also shown as you fly"), cy, "also shown as you fly", K_DIM);
    cy += cstep;
    if (lens) key("*A*", "Picture, when a place is near");
    if (guns) key("*Up* / *Down*", "More / less power");
    else if (a->flapSteps) key("*Up* / *Down*", "Flaps up / down");
    if (a->retract) key("*Right*", "Landing gear up / down");
    else if (lens) key("*Right*", "Arrow to the next place");
    if (a->glider) key("*Left*", "Lock the airbrakes open / shut");
    else if (guns ? a->jets : true) key("*Left*", guns ? "Airbrakes open / shut" : a->jets ? "Brake. In the air: airbrakes" : "Parking brake on / off");
    if (wheel) key("*L* / *R*", "Trim: nose down / up");
    key("*A* / *B*", mpOn ? "Flare / smoke. On the map: zoom" : guns ? "Next / last weapon. Map: zoom" : "With the map open: zoom");
    if (cy < 157) uiText(8, 158, "The panel's keys and lever work by touch.", K_DIM);
    uiButton(78, 169, 100, 22, "*B* Back", true);
    uiButton(184, 169, 68, 22, "*A* Icons", false);
}

static void iconsDraw(void)                                 // the key to the bar at the top of the screen
{
    static const struct { u8 icon, c; const char *is; } key[14] = {
        {I_GEAR_DOWN, K_GREEN, "Gear down"}, {I_GEAR_UP, K_DIM, "Gear up"}, {I_FLAPS_DOWN, K_GREEN, "Flaps, and how far"}, {I_FLAPS_UP, K_DIM, "Flaps up"},
        {I_BRAKE, K_AMBER, "Brakes on"}, {I_AIRBRAKE, K_AMBER, "Airbrakes open"}, {I_HOT, K_RED, "Guns too hot"},
        {I_CAMERA, K_WHITE, "Places pictured"}, {I_HOOP, K_WHITE, "Hoops flown"}, {I_HEALTH, K_GREEN, "Your health"}, {I_DOWN, K_WHITE, "Raiders down"},
        {I_HANGAR, K_WHITE, "Hangars standing"}, {I_DAKOTA, K_GREEN, "Dakota's health"}, {I_SCORE, K_WHITE, "Score"}};
    backdrop("Icons", "in the bar at the top");
    for (int i = 0; i < 14; i++) {
        int x = 10 + i / 7 * 128, y = 27 + i % 7 * 17;
        uiIcon(x + (11 - iconWidth(key[i].icon)) / 2, y, key[i].icon, key[i].c);
        uiText(x + 18, y, key[i].is, K_WHITE);
    }
    uiRect(8, 146, 240, 1, K_BAR);
    uiText(8, 152, raceOn() ? "Race: place, time and a square for every hoop." : "Amber: something to remember. Red: danger.", K_DIM);
    uiButton(78, 169, 100, 22, "*B* Back", true);
}

static void optionsDraw(void)
{
    const char *const name[NOPT] = {"Music", "Flying tips", "Radio calls", "Season", "D-pad Down", "Engine failures"};
    const char *const val[NOPT] = {optMusic ? "On" : "Off", optTips ? "On" : "Off", optRadio ? "On" : "Off", seasonName[optSeason], setup.invert ? "Nose down" : "Nose up", optFail ? "Now and then" : "Never"};
    const char *const text[NOPT] = {"Plays on the title screen and the flight plan.", "Tell you what to do next while you fly.", "What you and the others say near an airfield.", "What the countryside looks like. By the date: it follows the clock in your console.", "Nose up is like pulling back on a real stick.", "Yours may stop at any time, from your next flight on."};
    char b[48];
    if (saveTrouble()) snprintf(b, sizeof b, "Not saved: %s", saveTrouble());
    backdrop("Options", saveTrouble() ? b : NULL);
    for (int i = 0; i < NOPT; i++) {
        int y = 23 + i * OPT_H;
        bool on = i == osel;
        uiRect(6, y, 244, OPT_H - 2, on ? K_BAR : K_DARK);
        uiFrame(6, y, 244, OPT_H - 2, on ? K_GOLD : K_BAR);
        uiTextBig(14, y, name[i], on ? K_GOLD : K_WHITE);
        uiTextBig(190 - uiWidthBig(val[i]) / 2, y, val[i], K_WHITE);
        uiText(138, y + 5, "{", on ? K_AMBER : K_DIM); uiText(238, y + 5, "}", on ? K_AMBER : K_DIM);
    }
    if (osel < NOPT) uiWrap(10, 146, 238, text[osel], K_WHITE);
    uiButton(78, 169, 100, 22, "*B* Back", osel == NOPT);
    uiButton(182, 169, 72, 22, "*X* Credits", osel == NOPT + 1);
}

static void credit(const char *what, const char *who) { uiText(8, cy, what, K_DIM); uiText(70, cy, who, K_WHITE); cy += 10; }
static void creditsDraw(void)                               // the licences of the map data ask for the first part: keep it
{
    char b[48];
    backdrop("Credits", "Shobdon Airfield DS");
    cy = 23;
    credit("Map data", "(c) OpenStreetMap contributors");
    credit("", "openstreetmap.org/copyright, ODbL");
    credit("Map tiles", "OpenFreeMap, (c) OpenMapTiles");
    credit("Heights", "Terrain Tiles on AWS, by Mapzen");
    credit("", "UK: (c) Environment Agency 2015");
    credit("", "EU-DEM (Copernicus), USGS");
    uiRect(8, cy + 1, 240, 1, K_BAR);
    cy += 6;
    credit("Game", "(c) 2026 Jon Beaumont-Pike");
    credit("Licence", "MIT");
    snprintf(b, sizeof b, "%d %.3s %s%s%s", atoi(buildDate + 4), buildDate, buildDate + 7, buildId[0] ? ", " : "", buildId);
    credit("Built", b);
    credit("With", buildTools);
    credit("Compiler", buildCompiler);
    credit("Running in", isDSiMode() ? "DSi mode, 134 MHz" : "DS mode, 67 MHz");
    uiText(8, 158, "Not connected with the airfield or Nintendo.", K_DIM);
    uiButton(78, 169, 100, 22, "*B* Back", true);
}

// ---------------------------------------------------------------- choosing weapons
// The wings from the front with a box for each place.  Both wings are always loaded alike: Left and Right choose the pair, Up and Down what hangs there.
static int rsel;
static const u8 armInk[NUM_ARM] = {K_SHADE, K_DIM, K_DIM, K_DIM, K_WHITE, K_WHITE, K_DIM, K_DIM, K_RED, K_GREEN, K_AMBER, K_SKY, K_ROUTE};
static const char armBox[NUM_ARM][5] = {"", "Gun", "Can", "Rkt", "Hom", "Swm", "Bmb", "Min", "Las", "Pla", "Tes", "Ice", "Hole"};
static int rackX(int k, int side) { return 128 + side * (30 + k * 27) - 12; }
static void rackDraw(void)
{
    char b[48];
    int ac = setup.ac, n = rackPairs(ac), load = rackLoad(ac, -1), carry = rackCarry(ac), now = racks[ac][rsel];
    snprintf(b, sizeof b, "%s", aircraft[ac].name);
    backdrop("Weapons", b);
    uiRect(rackX(n - 1, -1) - 4, 36, rackX(n - 1, 1) - rackX(n - 1, -1) + 33, 3, K_LINE);      // the wings
    for (int r = -9; r <= 9; r++) { int w = (int)fSqrt(90 - r * r); uiRect(128 - w, 37 + r, w * 2, 1, r < -3 ? K_SKY : K_LINE); }
    for (int k = 0; k < n; k++) for (int s = -1; s <= 1; s += 2) {
        int a = racks[ac][k], x = rackX(k, s);
        uiRect(x + 11, 39, 2, 4, K_LINE);
        uiRect(x, 43, 25, 15, k == rsel ? K_BAR : K_DARK);
        if (a) { uiRect(x + 3, 45, 19, 2, armInk[a]); uiText(x + 13 - uiWidth(armBox[a]) / 2, 49, armBox[a], K_WHITE); }
        uiFrame(x, 43, 25, 15, k == rsel ? K_GOLD : K_SHADE);
    }
    uiRect(8, 63, 152, 5, K_SHADE);
    uiRect(9, 64, 150 * load / carry, 3, load > carry * 9 / 10 ? K_AMBER : K_GREEN);
    snprintf(b, sizeof b, "%d of %d kg", load, carry);
    uiText(248 - uiWidth(b), 62, b, K_WHITE);
    for (int a = 0; a < NUM_ARM; a++) {
        int x = a < 7 ? 6 : 130, y = 72 + a % 7 * 11;
        bool ok = rackFits(ac, rsel, a);
        if (a == now) uiRect(x - 2, y - 2, 122, 11, K_BAR);
        uiRect(x + 1, y + 1, 4, 5, armInk[a]);
        uiText(x + 9, y, arms[a].name, a == now ? K_GOLD : ok ? K_WHITE : K_DIM);
        if (a) { snprintf(b, sizeof b, "%d", arms[a].kg * 2); uiText(x + 116 - uiWidth(b), y, b, ok ? K_DIM : K_RED); }
    }
    uiWrap(8, 150, 240, arms[now].what, K_WHITE);
    uiButton(78, 171, 100, 20, "*B* Done", true);
    uiFlush(0, 0, 256, 192);
}
static void rackOpen(void) { page = PAGE_RACK; rsel = 0; uiSubPalette(); rackDraw(); }
static void rackFrame(u32 down, u32 rep, const touchPosition *t)
{
    int ac = setup.ac, n = rackPairs(ac), old = rsel, was = racks[ac][rsel], d = (rep & KEY_DOWN) ? 1 : (rep & KEY_UP) ? -1 : 0;
    bool back = down & (KEY_A | KEY_B | KEY_START);
    if (rep & KEY_RIGHT) rsel = (rsel + 1) % n;
    if (rep & KEY_LEFT) rsel = (rsel + n - 1) % n;
    if (d) { int a = was; do a = (a + d + NUM_ARM) % NUM_ARM; while (!rackFits(ac, rsel, a)); racks[ac][rsel] = a; }
    if (down & KEY_TOUCH) {
        if (t->py >= 169) back = true;
        else if (t->py < 61) { for (int k = 0; k < n; k++) for (int s = -1; s <= 1; s += 2) if (t->px >= rackX(k, s) && t->px < rackX(k, s) + 27) rsel = k; }
        else if (t->py >= 70 && t->py < 147) {
            int a = (t->py - 70) / 11 + (t->px >= 127 ? 7 : 0);
            if (a < NUM_ARM && rackFits(ac, rsel, a)) racks[ac][rsel] = a; else audioPlay(SND_THUD, 50);
        }
    }
    if (back) { page = PAGE_NONE; redraw = true; tick(); }
    else if (rsel != old || racks[ac][rsel] != was) { tick(); rackDraw(); }
}

// ---------------------------------------------------------------- choosing an airfield on the map
static int fsel;
static u8 under[17 * 17];                                   // picture behind the cursor
static int ux0 = -1, uy0;
static int fieldX(int i) { return CLAMP((int)((airfields[i].x + WORLD_HALF) * (192.0f / (2 * WORLD_HALF))), 3, 188); }
static int fieldY(int i) { return CLAMP((int)((airfields[i].z + WORLD_HALF) * (192.0f / (2 * WORLD_HALF))), 3, 174); }

static bool fieldFits(int f) { return combatOn() || gameFits(setup.ac, f); }
static void fieldCursor(void)
{
    if (ux0 >= 0) {
        for (int j = 0; j < 17; j++) memcpy(sub + (uy0 + j) * 256 + ux0, under + j * 17, 17);
        uiFlush(ux0, uy0, 17, 17);
    }
    const Airfield *a = &airfields[fsel];
    ux0 = CLAMP(fieldX(fsel) - 8, 0, 175); uy0 = CLAMP(fieldY(fsel) - 8, 0, 161);
    for (int j = 0; j < 17; j++) memcpy(under + j * 17, sub + (uy0 + j) * 256 + ux0, 17);
    int x = fieldX(fsel), y = fieldY(fsel);
    x = CLAMP(x, ux0 + 6, ux0 + 10); y = CLAMP(y, uy0 + 6, uy0 + 10);
    for (int d = 0; d < 3; d++) uiFrame(x - 6 + d, y - 6 + d, 13 - d * 2, 13 - d * 2, d == 1 ? K_AMBER : K_BLACK);
    uiFlush(ux0, uy0, 17, 17);
    // what is there
    char b[64], t[32];
    uiRect(0, 179, 192, 13, K_DARK); uiRect(0, 178, 192, 1, K_GOLD);
    snprintf(b, sizeof b, "*%s*  %s", a->name, fromShobdon(a, t, sizeof t));
    uiText(4, 182, b, K_WHITE);
    uiFlush(0, 178, 192, 14);
    uiRect(193, 0, 63, 144, K_DARK);
    uiText(197, 5, "Runways", K_DIM);
    for (int i = 0; i < a->nrw; i++) {
        const Runway *r = &a->rw[i];
        float dx = r->bx - r->ax, dz = r->bz - r->az;
        snprintf(t, sizeof t, "%02d / %02d", r->lo, r->hi); uiText(197, 19 + i * 36, t, K_GOLD);
        snprintf(t, sizeof t, "%d m", (int)fSqrt(dx * dx + dz * dz)); uiText(197, 30 + i * 36, t, K_WHITE);
        uiText(197, 41 + i * 36, r->grass ? "grass" : "tarmac", K_WHITE);
    }
    if (!fieldFits(fsel)) { uiRect(194, 121, 61, 23, K_RED); uiText(199, 124, "Too short", K_WHITE); snprintf(t, sizeof t, "min %d m", (int)aircraft[setup.ac].runway); uiText(199, 134, t, K_WHITE); }
    uiFlush(192, 0, 64, 192);
}

static void fieldOpen(void)
{
    FILE *f = fopen("nitro:/gfx/overview.bin", "rb");
    static u16 pal[256];
    page = PAGE_FIELD;
    fsel = setup.field;
    ux0 = -1;
    uiRect(0, 0, 256, 192, K_DARK);
    uiFlush(0, 0, 256, 192);
    if (f && fread(pal, 2, 256, f) == 256) {
        for (int y = 0; y < 192; y++) if (fread(sub + y * 256, 1, 192, f) != 192) break;
        for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = seasonal(pal[i]);
    }
    if (f) fclose(f);
    for (int i = numAirfields - 1; i >= 0; i--) {
        uiRect(fieldX(i) - 2, fieldY(i) - 2, 5, 5, K_BLACK);
        uiRect(fieldX(i) - 1, fieldY(i) - 1, 3, 3, !fieldFits(i) ? K_SHADE : i ? K_WHITE : K_RED);
    }
    uiRect(192, 0, 1, 192, K_GOLD);
    uiButton(195, 145, 60, 22, "*A* OK", true);
    uiButton(195, 169, 60, 22, "*B* Back", false);
    uiFlush(0, 0, 256, 192);
    fieldCursor();
}

static void setField(int f)
{
    wantField = f; gaveField = -1;
    if (f == setup.field) return;
    setup.field = f;
    setup.end = gameAutoEnd();
}

static void fieldFrame(u32 down, u32 rep, const touchPosition *t)
{
    int old = fsel, best = -1, bd = 1 << 30, dx = (rep & KEY_RIGHT) ? 1 : (rep & KEY_LEFT) ? -1 : 0, dy = (rep & KEY_DOWN) ? 1 : (rep & KEY_UP) ? -1 : 0;
    bool ok = down & (KEY_A | KEY_START), back = down & KEY_B;
    if (dx || dy)                                           // nearest one that way
        for (int i = 0; i < numAirfields; i++) {
            int x = fieldX(i) - fieldX(fsel), y = fieldY(i) - fieldY(fsel), along = x * dx + y * dy, side = dx && dy ? 0 : dx ? y : x;
            if (side < 0) side = -side;
            if (i == fsel || along < 1 || side > along * 2) continue;
            int d = along + side * 2;
            if (d < bd) bd = d, best = i;
        }
    if (down & KEY_TOUCH) {
        if (t->px >= 193) { ok |= t->py >= 143 && t->py < 168; back |= t->py >= 168; }
        else for (int i = 0; i < numAirfields; i++) {
            int x = fieldX(i) - t->px, y = fieldY(i) - t->py, d = x * x + y * y;
            if (d < bd && d < 30 * 30) bd = d, best = i;
        }
    }
    if (best >= 0 && best != old) { fsel = best; tick(); fieldCursor(); }
    if (ok && !fieldFits(fsel)) { ok = false; audioPlay(SND_THUD, 50); }
    if (ok || back) {
        if (ok) setField(fsel);
        page = PAGE_NONE;
        redraw = true;
        tick();
    }
}

// ---------------------------------------------------------------- choosing an aircraft: the hangar
#define ICON_W 48
#define ICON_H 27
#define CELL_W 50
#define CELL_H 37
static u8 *icons;                                           // pictures of all of them, only while the page is open
static int hwas;                                            // the one to go back to
static const char *const shortName[NUM_AIRCRAFT] = {"C42", "Cessna", "Warrior", "ASK 21", "Chipmunk", "Pitts", "Spitfire", "Citation", "BAe 146", "A320", "747", "Typhoon", "Twin Star", "Mustang", "Mosquito"};
static const char *const groupName[NUM_GROUP] = {"Light aircraft", "Classics", "Jets"};

static int column(int ac) { int n = 0; for (int i = 0; i < ac; i++) n += aircraft[i].group == aircraft[ac].group; return n; }
static int hangarAt(int row, int col)                       // -1: that space is empty
{
    for (int i = 0; i < NUM_AIRCRAFT; i++) if (aircraft[i].group == row && !col--) return i;
    return -1;
}

static int acNext(int ac, int d)                            // the next one along, shelf by shelf; -1 past the last
{
    int n = aircraft[ac].group * 5 + column(ac);
    for (n += d; n >= 0 && n < NUM_GROUP * 5; n += d) { int i = hangarAt(n / 5, n % 5); if (i >= 0 && gameAcOk(i)) return i; }
    return -1;
}

static void hangarCell(int ac)
{
    int x = 3 + column(ac) * CELL_W, y = 20 + aircraft[ac].group * CELL_H;
    bool on = ac == setup.ac, ok = gameAcOk(ac);
    uiRect(x, y, CELL_W, CELL_H, on ? K_BAR : K_DARK);
    if (icons)
        for (int j = 0; j < ICON_H; j++) {
            const u8 *s = icons + (ac * ICON_H + j) * ICON_W;
            u8 *d = sub + (y + 1 + j) * 256 + x + 1;
            for (int i = 0; i < ICON_W; i++) if (s[i] && (ok || ((i ^ j) & 1))) d[i] = s[i];
        }
    uiText(x + CELL_W / 2 - uiWidth(shortName[ac]) / 2, y + 28, shortName[ac], on ? K_GOLD : ok ? K_WHITE : K_SHADE);
    if (on) uiFrame(x, y, CELL_W, CELL_H, K_GOLD);
}

static int fact(int x, const char *name, int v, const char *unit, int c)       // "Top speed 109 kt"
{
    char b[16];
    snprintf(b, sizeof b, "%d %s", v, unit);
    x = uiText(x, 157, name, K_DIM) + 4;
    return uiText(x, 157, b, c) + 9;
}

static const char *hangarNo;                                // why the one just touched cannot be had
static void hangarFacts(void)
{
    const Aircraft *a = &aircraft[setup.ac];
    char b[64];
    bool move = !combatOn() && !gameFits(setup.ac, wantField);
    uiRect(0, 0, 256, 18, K_BAR); uiRect(0, 18, 256, 1, K_GOLD);
    uiTextBig(8, 1, "Hangar", K_GOLD);
    if (hangarNo) snprintf(b, sizeof b, "%s", hangarNo);
    else if (move) snprintf(b, sizeof b, "flies from %s", airfields[gameBase(setup.ac)].name);
    else snprintf(b, sizeof b, "%s", combatOn() && mpOn ? "Fighters only" : raceOn() ? "Propellers only" : groupName[a->group]);
    uiText(248 - uiWidth(b), 6, b, hangarNo || move ? K_AMBER : K_WHITE);
    uiRect(0, 132, 256, 60, K_DARK); uiRect(0, 132, 256, 1, K_GOLD);
    uiWrap(8, 136, 240, a->blurb, K_WHITE);
    int x = fact(8, "Max", (int)(KT(a->vne) + 0.5f), "kt", K_WHITE);
    x = fact(x, "Lands", (int)(KT(a->vapp) + 0.5f), "kt", K_WHITE);
    if (a->runway) fact(x, "Runway", (int)a->runway, "m", move ? K_AMBER : K_WHITE);
    uiButton(4, 169, 78, 22, "*A* OK", true);
    uiButton(86, 169, 78, 22, "*B* Back", false);
    stars(194, 176, a->stars, 5);
}

static void hangarClose(void) { free(icons); icons = NULL; page = PAGE_NONE; redraw = true; tick(); }

static void hangarOpen(void)
{
    static u16 pal[256];
    FILE *f = fopen("nitro:/gfx/hangar.bin", "rb");
    page = PAGE_HANGAR;
    hwas = setup.ac;
    hangarNo = NULL;
    syncField();
    uiRect(0, 0, 256, 192, K_DARK);
    uiFlush(0, 0, 256, 192);
    icons = malloc(NUM_AIRCRAFT * ICON_W * ICON_H);
    if (!f || !icons || fread(pal, 2, 256, f) != 256 || fread(icons, ICON_W * ICON_H, NUM_AIRCRAFT, f) != NUM_AIRCRAFT) { free(icons); icons = NULL; }      // (names alone will do)
    else for (int i = 0; i < 224; i++) BG_PALETTE_SUB[i] = pal[i];
    if (f) fclose(f);
    for (int i = 0; i < NUM_AIRCRAFT; i++) hangarCell(i);
    hangarFacts();
    uiFlush(0, 0, 256, 192);
}

static void changeAc(int ac);
static void hangarFrame(u32 down, u32 rep, const touchPosition *t)
{
    int old = setup.ac, to = -1, dx = (rep & KEY_RIGHT) ? 1 : (rep & KEY_LEFT) ? -1 : 0, dy = (rep & KEY_DOWN) ? 1 : (rep & KEY_UP) ? -1 : 0;
    int row = aircraft[old].group, col = column(old);
    bool ok = down & (KEY_A | KEY_START), back = down & KEY_B;
    if (dx) to = acNext(old, dx);
    if (dy)
        for (int r = row + dy; r >= 0 && r < NUM_GROUP && to < 0; r += dy)
            for (int d = 0; d < 5 && to < 0; d++)           // straight up or down, or else the nearest to that
                for (int e = -1; e <= 1 && to < 0; e += 2) { int i = col + d * e < 0 ? -1 : hangarAt(r, col + d * e); if (i >= 0 && gameAcOk(i)) to = i; }
    if (down & KEY_TOUCH) {
        if (t->py >= 167) { ok |= t->px < 84; back |= t->px >= 84 && t->px < 168; }
        else if (t->py >= 20 && t->py < 20 + NUM_GROUP * CELL_H) {
            int i = hangarAt((t->py - 20) / CELL_H, CLAMP((t->px - 3) / CELL_W, 0, 4));
            if (i >= 0 && !gameAcOk(i)) {
                hangarNo = combatOn() ? "Together: fighters only" : raceOn() ? "Propellers only" : aircraft[i].glider ? "Not in a glider" : "The runway is too short for it";
                audioPlay(SND_THUD, 50);
                hangarFacts();
                uiFlush(0, 0, 256, 20);
            }
            else if (i == old) ok = true;                   // a second touch takes it
            else to = i;
        }
    }
    if (to >= 0 && to != old) {                             // the top screen shows it at once; the airfield changes only when it is taken
        setup.ac = to;
        hangarNo = NULL;
        tick();
        hangarCell(old); hangarCell(to); hangarFacts();
        uiFlush(0, 0, 256, 192);
    }
    if (ok || back) {
        if (back) setup.ac = hwas; else if (setup.ac != hwas) changeAc(setup.ac);
        hangarClose();
    }
}

static void pageOpen(int p);

// ---------------------------------------------------------------- the logbook, and the passport with a stamp for every airfield
static void logDraw(void)
{
    char b[48];
    u32 secs = 0, n = 0;
    for (int i = 0; i < NUM_AIRCRAFT; i++) secs += logbook.craft[i].secs, n += logbook.craft[i].landings;
    if (saveTrouble()) snprintf(b, sizeof b, "Not saved: %s", saveTrouble());
    else snprintf(b, sizeof b, "%lu h %lu min, %lu landing%s", secs / 3600, secs / 60 % 60, n, n == 1 ? "" : "s");
    backdrop("Logbook", b);
    uiText(8, 21, "Aircraft", K_GOLD); uiText(120, 21, "Hours", K_GOLD); uiText(162, 21, "Landings", K_GOLD); uiText(220, 21, "Best", K_GOLD);
    for (int i = 0; i < NUM_AIRCRAFT; i++) {
        const LogCraft *c = &logbook.craft[i];
        int y = 31 + i * 9, k = c->secs || c->landings ? K_WHITE : K_DIM;
        uiText(8, y, aircraft[i].name, k);
        if (k == K_DIM) { uiText(140, y, "-", K_DIM); continue; }
        snprintf(b, sizeof b, "%lu:%02lu", c->secs / 3600, c->secs / 60 % 60); uiText(145 - uiWidth(b), y, b, k);
        snprintf(b, sizeof b, "%d", c->landings); uiText(200 - uiWidth(b), y, b, k);
        if (c->landings) { snprintf(b, sizeof b, "%d", c->best); uiText(241 - uiWidth(b), y, b, c->best >= 85 ? K_AMBER : k); }
    }
    uiButton(2, 169, 72, 22, "*X* Stars", false);
    uiButton(78, 169, 100, 22, "*B* Back", false);
    uiButton(182, 169, 72, 22, "*A* Stamps", true);
}

static void starsDraw(void)                                 // the best result in every mission, for each kind of handling
{
    char b[32];
    int n = 0;
    for (int m = 0; m < NUM_MISSION; m++) for (int k = 0; k < 3; k++) n += medalStars(m, k);
    snprintf(b, sizeof b, "%d of %d", n, NUM_MISSION * 9);
    backdrop("Stars", b);
    for (int k = 0; k < 3; k++) uiText(125 + k * 49 - uiWidth(assistName[2 - k]) / 2, 22, assistName[2 - k], K_GOLD);
    for (int m = 0; m < NUM_MISSION; m++) {
        int y = 33 + m * 10;
        if (m == setup.mission) uiRect(4, y - 1, 248, 10, K_BAR);
        uiText(8, y, missions[m].name, K_WHITE);
        for (int k = 0; k < 3; k++) stars(109 + k * 49, y, medalStars(m, 2 - k), 3);
    }
    uiButton(78, 169, 100, 22, "*B* Back", true);
}

enum { INK_PAPER = 1, INK_FAINT, INK_CURSOR, INK_1, INKS = 5 };
static int ssel;
#define STAMP_COL 7
#define STAMP_W 36
#define STAMP_H 28
static void stamp(int x, int y, const Airfield *a, int c)   // 32 x 22, one of three shapes
{
    static const s8 cut[8][2] = {{5, 0}, {26, 0}, {31, 5}, {31, 16}, {26, 21}, {5, 21}, {0, 16}, {0, 5}};
    int shape = fieldId(a) % 3;
    if (shape == 0) { uiFrame(x, y, 32, 22, c); uiFrame(x + 2, y + 2, 28, 18, c); }
    else if (shape == 1) for (int i = 0; i < 8; i++) uiLine(x + cut[i][0], y + cut[i][1], x + cut[(i + 1) & 7][0], y + cut[(i + 1) & 7][1], c);
    else {
        int ox = 31, oy = 11;
        for (int i = 1; i <= 24; i++) {
            int nx = (int)(16 + 15.5f * fCos(i * 0.2618f)), ny = (int)(11 + 10.5f * fSin(i * 0.2618f));
            uiLine(x + ox, y + oy, x + nx, y + ny, c);
            ox = nx; oy = ny;
        }
    }
    uiText(x + 16 - uiWidth(a->code) / 2, y + 7, a->code, c);
}

static void stampsDraw(void)
{
    static const u16 pal[8] = {RGB15(29, 28, 24), RGB15(23, 22, 18), RGB15(31, 15, 0), RGB15(4, 7, 20), RGB15(22, 4, 5), RGB15(3, 14, 7), RGB15(15, 4, 17), RGB15(18, 9, 2)};
    const Airfield *a = &airfields[ssel];
    const LogField *f = logAt(a);
    char b[64], t[32];
    for (int i = 0; i < 8; i++) BG_PALETTE_SUB[INK_PAPER + i] = pal[i];
    snprintf(b, sizeof b, "%d of %d airfields", logStamps(), numAirfields);
    backdrop("Passport", b);
    uiRect(0, 19, 256, 117, INK_PAPER);
    for (int i = 0; i < numAirfields; i++) {
        int x = 2 + i % STAMP_COL * STAMP_W, y = 21 + i / STAMP_COL * STAMP_H;
        const Airfield *p = &airfields[i];
        if (logAt(p)) stamp(x + 2, y + 3, p, INK_1 + (fieldId(p) >> 4) % INKS);
        else uiText(x + 18 - uiWidth(p->code) / 2, y + 10, p->code, INK_FAINT);
        if (i == ssel) { uiFrame(x, y, STAMP_W, STAMP_H, INK_CURSOR); uiFrame(x + 1, y + 1, STAMP_W - 2, STAMP_H - 2, INK_CURSOR); }
    }
    uiRect(0, 136, 256, 1, K_GOLD);
    uiTextBig(8, 138, a->name, K_WHITE);
    snprintf(b, sizeof b, "%s", fromShobdon(a, t, sizeof t));
    uiText(248 - uiWidth(b), 143, b, K_DIM);
    if (f) snprintf(b, sizeof b, "%d landing%s, the best one %d out of 100.", f->landings, f->landings == 1 ? "" : "s", f->best);
    else snprintf(b, sizeof b, "Land here to get its stamp.");
    uiText(8, 156, b, f ? K_WHITE : K_DIM);
    uiButton(78, 169, 100, 22, "*B* Back", true);
}

static void stampsFrame(u32 down, u32 rep, const touchPosition *t, bool back)
{
    int to = ssel, dx = (rep & KEY_RIGHT) ? 1 : (rep & KEY_LEFT) ? -1 : 0, dy = (rep & KEY_DOWN) ? STAMP_COL : (rep & KEY_UP) ? -STAMP_COL : 0;
    if (back || (down & KEY_A)) { pageOpen(PAGE_LOG); return; }
    if (dx || dy) to += dx + dy;
    if ((down & KEY_TOUCH) && t->py >= 21 && t->py < 136) to = (t->py - 21) / STAMP_H * STAMP_COL + CLAMP((t->px - 2) / STAMP_W, 0, STAMP_COL - 1);
    if (to < 0 || to >= numAirfields || to == ssel) return;
    ssel = to;
    stampsDraw();
    uiFlush(0, 0, 256, 192);
    tick();
}

// Runs a page opened from the flight plan or the pause menu; false when there is none.
bool pageFrame(u32 down, u32 rep, const touchPosition *t)
{
    if (!page) return false;
    if (page == PAGE_FIELD) { fieldFrame(down, rep, t); return true; }
    if (page == PAGE_HANGAR) { hangarFrame(down, rep, t); return true; }
    if (page == PAGE_RACK) { rackFrame(down, rep, t); return true; }
    bool back = down & (KEY_B | KEY_START), draw_ = false;
    if ((down & KEY_TOUCH) && t->py >= 167 && t->px > 70 && t->px < 180) back = true;
    bool more = (down & KEY_TOUCH) && t->py >= 167 && t->px >= 180;         // the button on the right, if there is one
    if (page == PAGE_ICONS || page == PAGE_CREDITS) {
        if (back || (down & KEY_A)) pageOpen(page == PAGE_ICONS ? PAGE_CONTROLS : PAGE_OPTIONS);
        return true;
    }
    if (page == PAGE_STAMPS) { stampsFrame(down, rep, t, back); return true; }
    if (page == PAGE_STARS) { if (back || (down & KEY_A)) pageOpen(PAGE_LOG); return true; }
    if (page == PAGE_LOG && ((down & KEY_X) || ((down & KEY_TOUCH) && t->py >= 167 && t->px <= 70))) { pageOpen(PAGE_STARS); return true; }
    if (page == PAGE_LOG && (more || (down & KEY_A))) { pageOpen(PAGE_STAMPS); return true; }
    if (page == PAGE_CONTROLS && (more || (down & KEY_A))) { pageOpen(PAGE_ICONS); return true; }
    if (page == PAGE_OPTIONS) {
        int old = osel, flip = -1;                          // NOPT is Back, and beside it Credits
        if (rep & KEY_DOWN) osel = old >= NOPT ? 0 : old + 1;
        if (rep & KEY_UP) osel = old >= NOPT ? NOPT - 1 : old ? old - 1 : NOPT;
        if (old >= NOPT && (down & (KEY_LEFT | KEY_RIGHT))) osel = down & KEY_RIGHT ? NOPT + 1 : NOPT;
        if (more || (down & KEY_X) || ((down & KEY_A) && osel == NOPT + 1)) { pageOpen(PAGE_CREDITS); return true; }
        if (down & KEY_A) { if (osel == NOPT) back = true; else flip = osel; }
        if (down & (KEY_LEFT | KEY_RIGHT) && osel < NOPT) flip = osel;
        if ((down & KEY_TOUCH) && t->py >= 23 && t->py < 23 + NOPT * OPT_H) flip = osel = (t->py - 23) / OPT_H;
        if (flip == O_MUSIC) { optMusic ^= 1; if (!optMusic) musicStop(); else if (inMenu) musicStart(); }
        if (flip == O_TIPS) optTips ^= 1;
        if (flip == O_RADIO) optRadio ^= 1;
        if (flip == O_SEASON) {
            int d = (down & KEY_LEFT) || ((down & KEY_TOUCH) && t->px < 164) ? NUM_SEASON : 1;
            optSeason = (optSeason + d) % (NUM_SEASON + 1);
            if (worldSeason()) skySelect(setup.sky, setup.wx);
        }
        if (flip == O_DPAD) setup.invert ^= 1;
        if (flip == O_FAIL) optFail ^= 1;
        if (flip >= 0 || old != osel) { draw_ = true; tick(); }
    }
    if (back) { page = PAGE_NONE; redraw = true; tick(); }
    else if (draw_) { optionsDraw(); uiFlush(0, 0, 256, 192); }
    return true;
}

static void pageOpen(int p)
{
    if (page == PAGE_NONE) osel = 0;                        // coming back from Credits keeps the place
    page = p;
    if (p == PAGE_CONTROLS) controlsDraw(); else if (p == PAGE_ICONS) iconsDraw(); else if (p == PAGE_CREDITS) creditsDraw();
    else if (p == PAGE_LOG) logDraw(); else if (p == PAGE_STAMPS) stampsDraw(); else if (p == PAGE_STARS) starsDraw(); else optionsDraw();
    uiFlush(0, 0, 256, 192);
    tick();
}

// ---------------------------------------------------------------- flight plan
static void draw(void)
{
    backdrop("Flight plan", "*B* Title  *SELECT* Fly together");
    char b[128];
    for (int r = 0; r < R_BUTTONS; r++) {
        int y = ROW_Y + r * ROW_H;
        bool on = r == sel, fix = locked(r);
        if (on) uiRect(4, y, 248, ROW_H - 1, K_BAR);
        uiText(10, y + 4, r == R_RWY && combatOn() ? "Weapons" : rowName[r], on ? K_GOLD : K_DIM);
        rowValue(r, b, sizeof b);
        uiText(88, y + 4, b, fix ? K_DIM : K_WHITE);
        if (fix) uiText(246 - uiWidth("fixed"), y + 4, "fixed", K_DIM);
        else { uiText(74, y + 4, "{", on ? K_AMBER : K_DIM); uiText(240, y + 4, "}", on ? K_AMBER : K_DIM); }
        if (r == R_MISSION) stars(200, y + 3, medalStars(setup.mission, setup.assist), 3);      // the best so far, with this much help
        if (r == R_AC && !fix) stars(178, y + 3, aircraft[setup.ac].stars, 5);
    }
    uiRect(0, 134, 256, 1, K_GOLD);
    uiWrap(10, 137, 238, help(b, sizeof b), K_WHITE);
    static const struct { u8 x, w; const char *s; } button[4] = {{4, 50, "Controls"}, {58, 92, "*START* FLY"}, {154, 48, "Logbook"}, {206, 46, "Options"}};
    for (int i = 0; i < 4; i++) {
        bool hot = sel == R_BUTTONS && bsel == i;
        uiButton(button[i].x, 169, button[i].w, 22, i == B_FLY ? button[i].s : "", hot);
        if (i != B_FLY) uiText(button[i].x + (button[i].w - uiWidth(button[i].s)) / 2, 176, button[i].s, hot ? K_BLACK : K_WHITE);
    }
    uiFlush(0, 0, 256, 192);
}

static void settle(void)                                    // an airfield with a runway for this aircraft: the player's own choice whenever that will do
{
    syncField();
    int f = gameFieldOk(wantField) ? wantField : 0;
    if (!combatOn() && !gameFits(setup.ac, f)) f = gameBase(setup.ac);
    gaveField = f == wantField ? -1 : f;
    setup.field = f;
    setup.end = from26() ? 1 : gameAutoEnd();
}
static int keepAc = -1, keepWx = -1;                        // what the player had chosen before a mission that could not have it took over
static void changeAc(int ac) { setup.ac = ac; keepAc = -1; settle(); }
static void change(int r, int d)
{
    int was = setup.mission;
    switch (r) {
    case R_MISSION:
        setup.mission = (setup.mission + d + NUM_MISSION) % NUM_MISSION;
        if (keepAc >= 0) setup.ac = keepAc, keepAc = -1;
        if (keepWx >= 0 && (was == M_SOAR || isFight(was))) setup.wx = keepWx, keepWx = -1;
        if (setup.mission == M_SOAR || combatOn()) keepWx = setup.wx;
        if (setup.mission == M_SOAR) setup.wx = 2;
        if (!gameAcOk(setup.ac)) { keepAc = setup.ac; setup.ac = setup.mission == M_SOAR ? AC_GLIDER : combatOn() ? AC_SPITFIRE : AC_CESSNA; }
        settle();
        break;
    case R_AC:
        int i = acNext(setup.ac, d);
        if (i < 0) for (int j = setup.ac; j >= 0; j = acNext(j, -d)) i = j;      // round to the other end
        changeAc(i);
        break;
    case R_FIELD: {
        int f = setup.field;
        do f = (f + d + numAirfields) % numAirfields; while (!fieldFits(f));
        setField(f);
        break;
    }
    case R_RWY: {                                           // (a jet only gets the ones it can use)
        const Airfield *a = &airfields[setup.field];
        int n = a->nrw * 2, e = setup.end;
        do e = (e + d + n) % n; while (e != setup.end && !combatOn() && !gameLong(setup.ac, &a->rw[e >> 1]));
        setup.end = e;
        break;
    }
    case R_SKY: {                                           // the four of them, and then the real one
        int s = ((setup.now ? NUM_SKY : setup.sky) + d + NUM_SKY + 1) % (NUM_SKY + 1);
        setup.now = s == NUM_SKY;
        setup.sky = setup.now ? gameSkyNow() : s;
        break;
    }
    case R_WX: setup.wx = (setup.wx + d + NUM_WEATHER) % NUM_WEATHER; if (!from26()) setup.end = gameAutoEnd(); break;
    case R_ASSIST: setup.assist = (setup.assist + d + 3) % 3; break;
    }
}

void planClock(void)
{
    static time_t was;
    time_t t = time(NULL);
    if (t == was || !setup.now || (mpOn && !mpHost())) return;
    was = t;
    setup.sky = gameSkyNow();
}

void planCheck(void)                                        // every number is within bounds, but they may not go together: the airfields can be others than last time
{
    int end = setup.end;
    if (!gameAcOk(setup.ac)) setup.ac = setup.mission == M_SOAR ? AC_GLIDER : combatOn() ? AC_SPITFIRE : AC_CESSNA;
    wantField = setup.field; gaveField = -1;
    settle();
    const Airfield *a = &airfields[setup.field];
    if (!from26() && end < a->nrw * 2 && (combatOn() || gameLong(setup.ac, &a->rw[end >> 1]))) setup.end = end;
    if (setup.now) setup.sky = gameSkyNow();
}

bool menuTogether;
void pageHangar(void) { hangarOpen(); }
void pageField(void) { fieldOpen(); }
void planStep(int what, int d)                              // for the lobby: 0 the aircraft, 1 the airfield, 2 the time of day, 3 the weather
{
    static const u8 row[4] = {R_AC, R_FIELD, R_SKY, R_WX};
    change(row[what], d);
}

void menuEnter(void) { uiSubPalette(); page = PAGE_NONE; inMenu = redraw = true; }

bool menuBack;
bool menuFrame(u32 down, u32 rep, const touchPosition *t)
{
    planClock();
    if (pageFrame(down, rep, t)) return false;
    if (down & KEY_X) { pageOpen(PAGE_LOG); return false; }
    if ((down & KEY_B) || ((down & KEY_TOUCH) && t->py < 19 && t->px < 134)) { menuBack = true; inMenu = false; tick(); return false; }
    int old = sel, oldB = bsel, d = 0, press = -1;
    bool pick = false;
    if (rep & KEY_DOWN) sel = (sel + 1) % NROW;
    if (rep & KEY_UP) sel = (sel + NROW - 1) % NROW;
    if (old != sel) bsel = B_FLY;
    if (rep & (KEY_LEFT | KEY_RIGHT)) {
        d = (rep & KEY_RIGHT) ? 1 : -1;
        if (sel == R_BUTTONS) { bsel = CLAMP(bsel + d, 0, 3); d = 0; }
    }
    if (down & KEY_A) { if (sel == R_BUTTONS) press = bsel; else pick = true; }
    if (down & KEY_TOUCH) {
        int r = (t->py - ROW_Y) / ROW_H;
        if (t->py >= 166) press = t->px < 56 ? B_CONTROLS : t->px < 152 ? B_FLY : t->px < 204 ? B_LOG : B_OPTIONS;
        else if (t->py >= ROW_Y && r < R_BUTTONS) {         // arrows change it; the middle selects first, then opens or steps on
            sel = r;
            if (t->px >= 60 && t->px < 88) d = -1;
            else if (t->px >= 224) d = 1;
            else if (old == r) pick = true;
        }
    }
    if (down & KEY_START) press = B_FLY;
    if ((down & KEY_SELECT) || ((down & KEY_TOUCH) && t->py < 19)) { menuTogether = true; tick(); lobbyEnter(); return false; }
    if (press >= 0) {
        sel = R_BUTTONS; bsel = press;
        if (press == B_FLY) { audioPlay(SND_CHIME, 70); inMenu = false; draw(); return true; }
        pageOpen(press == B_CONTROLS ? PAGE_CONTROLS : press == B_LOG ? PAGE_LOG : PAGE_OPTIONS);
        return false;
    }
    if ((pick || d) && sel == R_RWY && combatOn()) { tick(); rackOpen(); return false; }
    if (pick && sel == R_FIELD && !locked(sel)) { tick(); fieldOpen(); return false; }
    if (pick && sel == R_AC && !locked(sel)) { tick(); hangarOpen(); return false; }
    if (pick) d = 1;
    if (d && sel < R_BUTTONS && !locked(sel)) { change(sel, d); redraw = true; tick(); }
    if (old != sel || oldB != bsel) { redraw = true; tick(); }
    if (redraw) { redraw = false; uiSubPalette(); draw(); }
    return false;
}

// ---------------------------------------------------------------- pause and result pages
enum { P_RESUME, P_CONTROLS, P_OPTIONS, P_RESTART, P_PLAN, NPAUSE };
static int psel;
static bool armed;                                          // Restart and Flight plan throw the flight away, so they ask twice
#define PAUSE_Y(i) (43 + (i) * 30)

static void pauseDraw(void)
{
    const char *const item[NPAUSE] = {"*B* Resume", "Controls", "Options", mpOn ? "Start again" : "Restart this flight", !mpOn ? "Back to flight plan" : mpHost() ? "All to the lobby" : "Leave the others"};
    char b[64];
    backdrop(mpOn ? "Hands off" : "Paused", mpOn ? combatOn() ? "Fight" : "Flying together" : missions[setup.mission].name);
    if (mpOn && combatOn()) snprintf(b, sizeof b, "Blue %d, Red %d. The first to %d wins.", mpGame.score[0], mpGame.score[1], mpGame.goal);
    else if (mpOn) snprintf(b, sizeof b, "The others fly on, and so does your aircraft.");
    else if (fl.winch) snprintf(b, sizeof b, "Now: climbing on the winch");
    else if (combatOn() && !fight.wave) snprintf(b, sizeof b, "The raiders are on their way");
    else if (setup.mission == M_SHIP) snprintf(b, sizeof b, "%d of %d gas cells on fire", fight.down, fight.total);
    else if (setup.mission == M_RAIDS) snprintf(b, sizeof b, "Raid %d, %d points, best so far %d", fight.wave, fight.score, fight.best);
    else if (setup.mission == M_DEFEND) snprintf(b, sizeof b, "Raid %d of %d, %d hangars left", fight.wave, fight.waves, fight.standing);
    else if (setup.mission == M_ESCORT) snprintf(b, sizeof b, "Raid %d of %d, Dakota %d%%", fight.wave, fight.waves, 100 - (int)(fight.pal + 0.5f));
    else if (photoOn()) snprintf(b, sizeof b, "%d of %d places in your album", photoCount(), NUM_SIGHT);
    else if (combatOn()) snprintf(b, sizeof b, "Raid %d of %d, %d of %d shot down", fight.wave, fight.waves, fight.down, fight.total);
    else if (raceOn() && !raceDone() && raceTime() > 0) snprintf(b, sizeof b, "Lap %d of 2, and you are number %d of %d", raceLap(), raceRank(), RACE_FIELD);
    else if (tgt.on) {
        float dx = tgt.x - (float)fl.x, dz = tgt.z - (float)fl.z, d = fSqrt(dx * dx + dz * dz) / 185.2f;
        snprintf(b, sizeof b, "Next: %s, %d.%d nm away", tgt.name, (int)d / 10, (int)d % 10);
    } else snprintf(b, sizeof b, fl.onGround ? "On the ground at %s" : "Near %s", nearField ? nearField->name : "");
    uiCentre(27, b, K_WHITE, false);
    for (int i = 0; i < NPAUSE; i++) {
        bool ask = armed && i == psel;
        uiButton(38, PAUSE_Y(i), 180, 25, ask ? "Sure? Press again" : item[i], i == psel);
        if (ask) {
            uiRect(39, PAUSE_Y(i) + 1, 178, 23, K_RED);
            uiTextBig(128 - uiWidthBig("Sure? Press again") / 2, PAUSE_Y(i) + 4, "Sure? Press again", K_WHITE);
        }
    }
    uiFlush(0, 0, 256, 192);
}
void pauseEnter(void) { psel = page = 0; armed = redraw = false; uiSubPalette(); pauseDraw(); tick(); }
int pauseFrame(u32 down, u32 rep, const touchPosition *t)
{
    if (pageFrame(down, rep, t)) return 0;
    int old = psel, act = -1;
    bool was = armed;
    if (redraw) { redraw = false; pauseDraw(); }
    if (rep & KEY_DOWN) psel = (psel + 1) % NPAUSE;
    if (rep & KEY_UP) psel = (psel + NPAUSE - 1) % NPAUSE;
    if ((down & KEY_TOUCH) && t->px > 30 && t->px < 226 && t->py >= PAUSE_Y(0) - 2)
        act = psel = CLAMP((t->py - PAUSE_Y(0) + 2) / 30, 0, NPAUSE - 1);
    if (old != psel) armed = false;
    if (down & KEY_A) act = psel;
    if (down & KEY_B) { if (armed) armed = false; else act = P_RESUME; }
    if (down & KEY_START) act = P_RESUME;
    if (act == P_CONTROLS || act == P_OPTIONS) { pageOpen(act == P_CONTROLS ? PAGE_CONTROLS : PAGE_OPTIONS); return 0; }
    if (act >= P_RESTART && !armed) { armed = true; act = -1; }
    if (old != psel || was != armed) { tick(); pauseDraw(); }
    if (act >= 0) tick();
    return act == P_RESUME ? 1 : act == P_RESTART ? 2 : act == P_PLAN ? 3 : 0;
}

static int rsel, rn, rwait, ract[3];
static const char *rname[3];
static void resultButtons(void)
{
    int w = (252 - rn * 4) / rn;
    for (int i = 0; i < rn; i++) uiButton(4 + i * (w + 4), 165, w, 25, rname[i], i == rsel);
    uiFlush(0, 160, 256, 32);
}

static const char *crashAdvice(char *b, int n)
{
    switch (fl.crash) {
    case CRASH_SINK: return "You came down too fast. Near the ground, raise the nose a little so that you sink slowly.";
    case CRASH_WING: return "Keep the wings level close to the ground. Use short taps on the D-pad.";
    case CRASH_NOSE: return "The nose hit first. Raise it gently just before the wheels touch.";
    case CRASH_TERRAIN: return "The hills here rise to over 2000 ft. Watch your height, at the top right of the screen.";
    case CRASH_WATER: return "Water is no place for wheels. Keep some height in hand over lakes and the sea.";
    case CRASH_OBSTACLE: return "Fly the approach over open ground, and stay above the buildings until the runway is in front of you.";
    case CRASH_OVERSTRESS:
        snprintf(b, n, "Too fast, or pulled too hard. Stay below %d kt and use small movements when you are fast.", (int)KT(fl.ac->vne));
        return b;
    case CRASH_TRAFFIC: return "Keep a good lookout near an airfield. The map shows the other aircraft as blue squares.";
    case CRASH_SHOT: return "You bailed out, and your parachute opened. When someone is behind you, turn hard and keep turning.";
    }
    return "";
}

static const char *fightAdvice(void)
{
    int acc = fight.shots ? fight.hits * 100 / fight.shots : 0;
    if (setup.mission == M_SHIP && fl.crash == CRASH_TRAFFIC) return "It is even bigger than it looks. Turn away in good time.";
    if (setup.mission == M_SHIP && !fight.won) return "Shoot up its hangar first, and no more fighters will come. Bombs and rockets are best against the gas cells.";
    if (!result.landed && fl.crash != CRASH_SHOT) return "Watch your height: it is easy to forget the ground when you are chasing someone.";
    if (!result.landed) return "You bailed out safely. When someone is behind you, turn hard and keep turning.";
    if (fight.lost) return setup.mission == M_ESCORT ? "Stay near the Dakota and go for whoever is attacking it. A few hits are enough to make them turn on you instead." : "Meet the bombers early. Even a damaged one misses its target.";
    if (acc < 12) return "To hit more often, get within 300 yards and fire short bursts.";
    if (fight.hurt > 50) return "To take less damage, turn away as soon as you see *BEHIND YOU*.";
    return setup.assist == 2 ? "Ready for more? Set Handling to *Some help* for better pilots." : setup.assist == 1 ? "Ready for more? Set Handling to *Realistic*." : "An ace! Try it at dusk, or in blustery weather.";
}

static const char *landingAdvice(char *b, int n)            // the thing that cost most
{
    const Result *r = &result;
    if (r->gearUp) return "Next time, hold *Y* and press *Right* to lower the gear before you land.";
    if (!r->onRunway) return "To score more, land on a runway. The arrow at the edge of the screen shows the way.";
    if (r->hoops && r->gates < r->hoops) { snprintf(b, n, "You missed %d of the %d hoops. The arrow at the edge shows the way to the next.", r->hoops - r->gates, r->hoops); return b; }
    int sink = CLAMP((r->sinkFpm - 90) / 8, 0, 50), off = CLAMP(r->offCentre * 4, 0, 30), zone = r->fromThreshold > 0 && r->fromThreshold < TOUCH_ZONE ? 0 : 12, hop = r->bounces * 6;
    if (r->points >= 85) return setup.assist == 2 ? "Ready for more? Try a crosswind, or set Handling to Some help." : "Ready for more? Try a crosswind, or a trickier aircraft.";
    if (hop >= sink && hop >= off && hop >= zone) return "It bounced. Keep the nose up after the wheels touch and let the speed drop.";
    if (sink >= off && sink >= zone && fl.dead) return "For a softer landing without an engine, keep some speed in hand until you raise the nose over the runway.";
    if (sink >= off && sink >= zone) return "For a softer landing, close the throttle over the runway and raise the nose a little.";
    if (off >= zone) return "To land nearer the middle, line up early and make small corrections.";
    snprintf(b, n, "Aim to touch down in the first %d m. Cross the end of the runway low, at %d kt.", TOUCH_ZONE, (int)(KT(fl.ac->vapp) + 0.5f));
    return b;
}

static int lineY;
static void resultLine(const char *name, const char *verdict, bool good, const char *value, ...)
{
    char b[24];
    va_list v;
    va_start(v, value);
    vsnprintf(b, sizeof b, value, v);
    va_end(v);
    uiText(12, lineY, name, K_DIM);
    uiText(112, lineY, b, K_WHITE);
    if (verdict) uiText(174, lineY, verdict, good ? K_WHITE : K_AMBER);
    lineY += 13;
}

static void sharedResult(void)                              // the score of a fight with others
{
    int me = netMe < 0 ? 0 : netMe, side = mpTeam(me);
    char b[96];
    armed = false;
    backdrop(mpGame.winner == side ? "Victory!" : "Defeat", "Fight");
    snprintf(b, sizeof b, mpGame.rivals ? "Blue %d : %d Red" : "%d : %d", mpGame.score[0], mpGame.score[1]);
    uiCentre(24, b, K_WHITE, true);
    uiText(20, 47, "Pilot", K_DIM); uiText(128, 47, "Shot down", K_DIM); uiText(200, 47, "Lost", K_DIM);
    int y = 60;
    for (int i = 0; i < NET_PLAYERS; i++) {
        if (!(netMask >> i & 1)) continue;
        if (i == me) uiRect(8, y - 3, 240, 14, K_BAR);
        uiRect(12, y, 5, 8, mpGame.rivals ? mpTeam(i) ? K_RED : K_SKY : K_PLAYER + i);
        uiText(22, y, mpName(i), K_WHITE);
        snprintf(b, sizeof b, "%d", ship[i].kills); uiText(148, y, b, K_WHITE);
        snprintf(b, sizeof b, "%d", ship[i].losses); uiText(208, y, b, K_WHITE);
        y += 15;
    }
    if (mpGame.rivals) {                                    // what the table does not account for
        int rest[2] = {mpGame.score[0], mpGame.score[1]};
        for (int i = 0; i < NET_PLAYERS; i++) if (netMask >> i & 1) rest[mpTeam(i)] -= ship[i].kills;
        if (rest[0] > 0 || rest[1] > 0) {
            snprintf(b, sizeof b, "CPU pilots and crashes: Blue %d, Red %d", rest[0] > 0 ? rest[0] : 0, rest[1] > 0 ? rest[1] : 0);
            uiText(12, 119, b, K_DIM);
        }
    }
    int acc = fight.shots ? fight.hits * 100 / fight.shots : 0;
    uiRect(0, 131, 256, 1, K_BAR);
    snprintf(b, sizeof b, "%d%% of your rounds were on target.", acc);
    uiText(12, 136, b, K_WHITE);
    if (mpHost()) snprintf(b, sizeof b, "Once more, or to the lobby to change sides?"); else snprintf(b, sizeof b, "*%s* decides what comes next.", mpName(0));
    uiText(12, 149, b, K_WHITE);
    rn = 0;
    if (mpHost()) { rname[rn] = "Fly again"; ract[rn++] = 2; rname[rn] = "To the lobby"; ract[rn++] = 3; }
    else { rname[rn] = "Leave"; ract[rn++] = 3; }
    rsel = 0;
    rwait = 40;
    uiFlush(0, 0, 256, 192);
    resultButtons();
}

static void raceResult(void)
{
    char b[96], t[16];
    const char *who;
    int time, behind, me = 0, y = 53;
    uiCentre(20, result.line, K_WHITE, true);
    uiText(30, 41, "Aircraft", K_GOLD); uiText(118, 41, "Time", K_GOLD); uiText(178, 41, "At the finish", K_GOLD);
    for (int i = 0; i < RACE_FIELD; i++, y += 11) {
        bool mine = raceRow(i, &who, &time, &behind);
        int k = mine ? K_AMBER : K_WHITE;
        if (mine) { me = i; uiRect(8, y - 2, 240, 11, K_BAR); }
        snprintf(b, sizeof b, "%d", i + 1); uiText(14, y, b, k);
        if (mine) snprintf(b, sizeof b, "You, %s", kindOf[setup.ac]); else snprintf(b, sizeof b, "%s", who);
        uiText(30, y, b, k);
        uiText(118, y, raceClock(t, sizeof t, time), k);
        if (behind) snprintf(b, sizeof b, "+%d.%d s", behind / 10, behind % 10); else snprintf(b, sizeof b, "first");
        uiText(178, y, b, k);
    }
    uiRect(0, 120, 256, 1, K_BAR);
    snprintf(b, sizeof b, raceRecord ? "*Your best time in this aircraft!*" : "Your best in this aircraft: %s", raceClock(t, sizeof t, raceBest(setup.ac)));
    uiText(12, 124, b, K_WHITE);
    if (raceBook.cups) { snprintf(b, sizeof b, "Cups won: %d", raceBook.cups); uiText(244 - uiWidth(b), 124, b, K_AMBER); }
    uiWrap(12, 137, 234, me == 0 ? setup.assist ? "Ready for more? Try another aircraft, or Handling with less help." : "Ready for more? Try another aircraft: everyone gets a fair start." :
           me < 3 ? "So close! Begin each turn early, to leave the hoop already facing the next one." : "Keep full power on, hold your height, and begin each turn before you reach the hoop.", K_WHITE);
}

void resultEnter(void)
{
    uiSubPalette();
    if (mpOn) { sharedResult(); return; }
    const Result *r = &result;
    char b[112];
    bool lost = r->fight && fight.lost;
    backdrop(r->landed && !lost ? "Flight complete" : "Flight over", missions[setup.mission].name);
    if (r->landed && (r->race || photoOn())) stars(136, 5, r->stars, 3);        // (these pages are full)
    if (r->fight) {
        int acc = fight.shots ? fight.hits * 100 / fight.shots : 0;
        uiCentre(23, r->line, r->landed && !lost ? K_WHITE : K_RED, true);
        stars(76, 44, r->stars, 3);
        if (r->best) uiText(70 - uiWidth("New best"), 45, "New best", K_GREEN);
        bool raids = setup.mission == M_RAIDS;
        snprintf(b, sizeof b, raids ? "%d points" : "%d out of 100", r->points);
        uiText(116, 45, b, K_AMBER);
        lineY = 60;
        if (raids) {
            resultLine("Best so far", fight.record ? "a new best!" : NULL, true, "%d", fight.best);
            resultLine("Raiders down", NULL, true, "%d in %d raid%s", fight.down, fight.wave, fight.wave == 1 ? "" : "s");
        } else if (setup.mission == M_SHIP) {
            resultLine("Gas cells on fire", NULL, true, "%d of %d", fight.down, fight.total);
            resultLine("Fighters down", NULL, true, "%d", fight.score);
        } else resultLine("Raiders down", fight.down == fight.total ? "all of them" : NULL, true, "%d of %d", fight.down, fight.total);
        if (setup.mission == M_DEFEND) resultLine("Hangars standing", fight.standing == NUM_HANGAR ? "all of them" : NULL, true, "%d of %d", fight.standing, NUM_HANGAR);
        if (setup.mission == M_ESCORT) resultLine("Dakota", fight.pal < 1 ? "not a scratch" : fight.lost ? "lost" : NULL, !fight.lost, "%d%%", 100 - (int)(fight.pal + 0.5f));
        resultLine("Rounds on target", !fight.shots ? NULL : acc >= 20 ? "sharp shooting" : acc >= 10 ? "good" : "get closer", acc >= 10, "%d%%", acc);
        resultLine("Damage taken", fight.hurt < 1 ? "not a scratch" : NULL, true, "%d%%", (int)(fight.hurt + 0.5f));
        resultLine("Flight time", NULL, true, "%d:%02d", r->seconds / 60, r->seconds % 60);
        uiRect(0, 127, 256, 1, K_BAR);
        uiWrap(12, 131, 234, fightAdvice(), K_WHITE);
    } else if (r->race) raceResult();
    else if (r->landed && photoOn()) {                      // the album
        uiCentre(20, r->line, K_WHITE, true);
        for (int i = 0; i < NUM_SIGHT; i++) {
            int y = 38 + i * 10;
            uiText(24, y, sightName(i), album[i] ? K_WHITE : K_DIM);
            if (r->shot[i]) uiText(152, y, "today", K_AMBER);
            if (album[i]) stars(196, y - 1, album[i], 3); else uiText(196, y, "not yet", K_DIM);
        }
    } else if (r->landed) {
        uiCentre(23, r->line, K_WHITE, true);
        stars(76, 44, r->stars, 3);
        if (r->best) uiText(70 - uiWidth("New best"), 45, "New best", K_GREEN);
        snprintf(b, sizeof b, "%d out of 100", r->points);
        uiText(116, 45, b, K_AMBER);
        lineY = 60;
        const char *soft = r->sinkFpm < 130 ? "very smooth" : r->sinkFpm < 250 ? "smooth" : r->sinkFpm < 420 ? "firm" : "hard";
        resultLine("Touchdown", r->bounces ? "bounced" : soft, r->sinkFpm < 250 && !r->bounces, "%d ft/min", r->sinkFpm);
        if (r->onRunway) {
            resultLine("From the middle", r->offCentre < 3 ? "spot on" : r->offCentre < 6 ? "close" : "wide", r->offCentre < 6, "%d m", r->offCentre);
            resultLine("Along the runway", r->fromThreshold > 0 && r->fromThreshold < TOUCH_ZONE ? "good" : "long", r->fromThreshold < TOUCH_ZONE, "%d m", r->fromThreshold);
        }
        if (r->hoops) resultLine("Hoops", r->gates == r->hoops ? "all of them" : NULL, true, "%d of %d", r->gates, r->hoops);
        if (setup.mission == M_SOAR) resultLine("Height gained", gameGoalDone() ? "goal reached" : "goal: 2500 ft", gameGoalDone(), "%d ft", (int)FT(gameBestGain()));
        resultLine("Flight time", NULL, true, "%d:%02d", r->seconds / 60, r->seconds % 60);
        uiRect(0, 128, 256, 1, K_BAR);
        int y = 133;
        if (r->stamp) {
            stamp(214, 38, r->stamp, K_GOLD);
            snprintf(b, sizeof b, "*A new stamp in your passport:* %d of %d.", logStamps(), numAirfields);
            y = uiWrap(12, 131, 234, b, K_WHITE) + 1;
        }
        uiWrap(12, y, 234, landingAdvice(b, sizeof b), K_WHITE);
    } else {
        uiCentre(34, r->line, K_RED, true);
        int y = uiWrap(24, 62, 208, crashAdvice(b, sizeof b), K_WHITE) + 8;
        if (setup.assist < 2) y = uiWrap(24, y, 208, "Set Handling to *Easy* in the flight plan for more help.", K_WHITE) + 8;
        uiWrap(24, y, 208, "Nobody was hurt. Have another go.", K_DIM);
    }
    rn = 0;
    if (r->landed && setup.mission == M_FREE && !fl.ac->glider) { rname[rn] = "Carry on"; ract[rn++] = 4; }
    rname[rn] = rn ? "Restart" : "Fly again"; ract[rn++] = 2;
    rname[rn] = "Flight plan"; ract[rn++] = 3;
    rsel = 0;
    rwait = 40;                                             // the player may still be pressing B to brake
    uiFlush(0, 0, 256, 192);
    resultButtons();
}
int resultFrame(u32 down, u32 rep, const touchPosition *t)
{
    if (rwait > 0) { rwait--; return 0; }
    int old = rsel, act = 0;
    if (rep & KEY_RIGHT) rsel = (rsel + 1) % rn;
    if (rep & KEY_LEFT) rsel = (rsel + rn - 1) % rn;
    if ((down & KEY_TOUCH) && t->py >= 160) { rsel = CLAMP(t->px * rn / 256, 0, rn - 1); act = ract[rsel]; }
    if (down & (KEY_A | KEY_START)) act = ract[rsel];
    if (down & KEY_B) { rsel = rn - 1; act = 3; }
    if (act && mpOn && !mpHost() && !armed) { armed = true; act = 0; rname[0] = "Sure? Press again"; resultButtons(); tick(); return 0; }       // (the trigger may still be busy)
    if (old != rsel) resultButtons();
    if (act || old != rsel) tick();
    return act;
}
