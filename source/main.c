// Shobdon Airfield DS - start-up, main loop, cameras and controls.
#include <filesystem.h>
#include <math.h>
#include <nds/cothread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arms.h"
#include "audio.h"
#include "bail.h"
#include "combat.h"
#include "demo.h"
#include "game.h"
#include "mp.h"
#include "photo.h"
#include "save.h"
#include "season.h"
#include "panel.h"
#include "terrain.h"
#include "traffic.h"
#include "ui.h"
#include "world.h"

u32 g_frame;
volatile u32 g_vblanks;
enum { S_TITLE, S_MENU, S_FLY, S_PAUSE, S_RESULT };
int g_state;
enum { V_COCKPIT, V_NOSE, V_CHASE, V_TOWER, NVIEW };
static int view = V_COCKPIT;
static bool showMap, showRadio;                             // on the touch screen, in place of the instruments
static float stickP, stickR, rudder;
int dbgPoly, dbgVtx, dbgMs, dbgFps;                         // read by the test harness
volatile int dbgHold;                                       // set by it: stand still between two frames while it moves things about
enum { T_SIM, T_STREAM, T_AIRCRAFT, T_SKY, T_TERRAIN, T_FIELD, T_CLOUD, T_OBJ, T_SUB, T_TOTAL, NT };
int dbgT[NT];                                               // microseconds per section, last frame
static u32 tMark;
static inline void mark(int id) { u32 t = cpuGetTiming(); dbgT[id] = (t - tMark) >> 5; tMark = t; }

static void onVBlank(void) { g_vblanks++; }

// The ARM7 asks us to leave the game (see there), once a second until we have gone.
static volatile bool leaving;
static __attribute__((noreturn)) void off(void) { REG_IME = 0; exit(0); }       // to the launcher; without one, the console switches off
static void onLeave(u32 times, void *x) { (void)x; leaving = true; if (times > 10) off(); }         // (ten seconds: the game must be stuck)

static void fatal(const char *s)
{
    consoleDemoInit();
    printf("\n Shobdon Airfield DS\n\n %s\n\n The game reads its scenery from\n the .nds file, so the loader must\n support NitroFS (argv / DLDI).\n", s);
    while (!leaving) swiWaitForVBlank();
    off();
}

// ---------------------------------------------------------------- cameras
static void camAxes(fvec r, fvec u, fvec b)
{
    cam.r[0] = r.x * 4096; cam.r[1] = r.y * 4096; cam.r[2] = r.z * 4096;
    cam.u[0] = u.x * 4096; cam.u[1] = u.y * 4096; cam.u[2] = u.z * 4096;
    cam.b[0] = b.x * 4096; cam.b[1] = b.y * 4096; cam.b[2] = b.z * 4096;
    float h = fSqrt(b.x * b.x + b.z * b.z);
    if (h > 0.05f) {                                        // (straight up or down there is no such thing)
        r = (fvec){b.z / h, 0, -b.x / h};
        u = (fvec){-b.y * b.x / h, h, -b.y * b.z / h};
    }
    cam.side[0] = r.x * 4096; cam.side[1] = r.y * 4096; cam.side[2] = r.z * 4096;
    cam.top[0] = u.x * 4096; cam.top[1] = u.y * 4096; cam.top[2] = u.z * 4096;
}
void camLook(fvec p, fvec t)
{
    float dx = t.x - p.x, dy = t.y - p.y, dz = t.z - p.z, h = fSqrt(dx * dx + dz * dz);
    if (h < 0.05f) h = 0.05f;
    float l = 1.0f / fSqrt(h * h + dy * dy);
    fvec f = {dx * l, dy * l, dz * l}, r = {-dz / h, 0, dx / h};
    fvec u = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
    camAxes(r, u, (fvec){-f.x, -f.y, -f.z});
    cam.pos.x = FX(p.x); cam.pos.y = FX(p.y); cam.pos.z = FX(p.z);
}

static fvec chase;
static bool chaseReset = true;
static fvec tower;
static float towerAge = 1e9f;

static bool looking;                                        // dogfight: B held to watch the raider
static bool outside(void) { return fl.crash || fight.dying > 0; }       // no longer in the cockpit, whatever the view was
static bool wreckView(float dt, fvec P)                     // after a crash: stand back, and move slowly round it
{
    static bool was;
    static float turn, far, up, t;
    bool on = fight.wreck && fight.dying <= 0;
    if (!on) { was = false; return false; }
    float big = fl.ac->jets ? fl.ac->len : fl.ac->span, R = 21 + big, k = CLAMP(dt * 2.2f, 0, 1);
    if (!was) {                                             // from where we were looking, or from behind
        fvec d = {FX2F(cam.pos.x) - P.x, FX2F(cam.pos.y) - P.y, FX2F(cam.pos.z) - P.z};
        far = fSqrt(d.x * d.x + d.z * d.z);
        if (far < 8 || far > R * 2) d = (fvec){-fl.fwd.x, 0.3f, -fl.fwd.z}, far = 9 + big * 0.75f, d.y *= far;
        turn = fAtan2(d.x, d.z); up = d.y; t = 0;
        was = true;
    }
    t += dt;
    far += (R - far) * k; up += (R * 0.36f - up) * k;
    if (t < 7) turn += dt * 0.07f;
    fvec e = {P.x + fSin(turn) * far, P.y + up, P.z + fCos(turn) * far};
    float g = groundHeight(e.x, e.z, NULL) + 2, jolt = t < 0.6f && fight.wreck == WRECK_FIRE ? (0.6f - t) * 1.6f * fSin(t * 75) : 0;
    if (e.y < g) e.y = g;
    camLook(e, (fvec){P.x, P.y + 2 + big * 0.06f + jolt, P.z});
    chaseReset = true;
    return true;
}
static void cameraFly(float dt, u32 held)
{
    fvec P = {(float)fl.x, (float)fl.y, (float)fl.z};
    int v = outside() ? V_CHASE : view;
    if (v != V_TOWER || looking) cam.fovScale = 4096;       // (the tower's zoom is set once, below: tests/headless may read it at any moment)
    fvec e, l;
    if (fight.dying > 0 && bailCamera(dt, P, &e, &l)) { camLook(e, l); return; }        // with the pilot, not the aircraft
    if (wreckView(dt, P)) return;
    static fvec eye;                                        // direction of the look, swings round smoothly
    static bool was;
    Target t;
    if (looking && !outside() && combatTarget(&t)) {        // from behind our own aircraft, with the raider beyond it
        fvec d = {t.x - P.x, t.y - P.y, t.z - P.z};
        float l = 1 / (fSqrt(d.x * d.x + d.y * d.y + d.z * d.z) + 0.1f), k = CLAMP(dt * 7, 0, 1);
        if (!was) eye = fl.fwd;
        was = true;
        eye.x += (d.x * l - eye.x) * k; eye.y += (d.y * l - eye.y) * k; eye.z += (d.z * l - eye.z) * k;
        l = fSqrt(eye.x * eye.x + eye.y * eye.y + eye.z * eye.z);
        if (l > 0.2f) {                                     // (half way through a turn-about it has no direction)
            l = 1 / l;
            fvec p = {P.x - eye.x * l * 17, P.y - eye.y * l * 17 + 4.2f, P.z - eye.z * l * 17};
            float g = groundHeight(p.x, p.z, NULL) + 1.5f;
            if (p.y < g) p.y = g;
            camLook(p, (fvec){p.x + eye.x * l * 100, p.y + eye.y * l * 100 - 5, p.z + eye.z * l * 100});
            chaseReset = true;
            return;
        }
    } else was = false;
    if (looking && !outside() && bailWatch(dt, &e, &l)) { camLook(e, l); chaseReset = true; return; }      // nobody left to follow: see how the last one got out
    if (looking && !outside() && photoView(dt, &e, &l)) { camLook(e, l); chaseReset = true; return; }
    if (v == V_COCKPIT || v == V_NOSE) {
        const Aircraft *a = fl.ac;
        float ef = v == V_NOSE ? a->jets ? a->noseF : 0.4f : a->eyeF;
        cam.pos.x = FX(P.x + fl.fwd.x * ef + fl.up.x * a->eyeU);
        cam.pos.y = FX(P.y + fl.fwd.y * ef + fl.up.y * a->eyeU);
        cam.pos.z = FX(P.z + fl.fwd.z * ef + fl.up.z * a->eyeU);
        fvec f = fl.fwd, r = fl.right;
        camAxes(r, fl.up, (fvec){-f.x, -f.y, -f.z});
        chaseReset = true;
        return;
    }
    if (v == V_CHASE) {
        float D = 9 + fl.ac->span * 0.75f, H = 2.2f + fl.ac->span * 0.12f;
        if (fl.ac->jets) D = 8 + fl.ac->len * 0.95f, H = 2 + fl.ac->len * 0.18f;       // they are longer than they are wide
        fvec d = fl.fwd;                                    // follow the flight path once moving
        float V = fSqrt(fl.v.x * fl.v.x + fl.v.y * fl.v.y + fl.v.z * fl.v.z);
        if (V > 12) { d.x = d.x * 0.5f + fl.v.x / V * 0.5f; d.y = d.y * 0.5f + fl.v.y / V * 0.5f; d.z = d.z * 0.5f + fl.v.z / V * 0.5f; }
        fvec w = {P.x - d.x * D, P.y - d.y * D * 0.8f + H, P.z - d.z * D};
        static fvec off;
        fvec o = {w.x - P.x, w.y - P.y, w.z - P.z};
        if (chaseReset) { off = o; chaseReset = false; }
        float k = CLAMP(dt * 4.0f, 0, 1);
        off.x += (o.x - off.x) * k; off.y += (o.y - off.y) * k; off.z += (o.z - off.z) * k;
        chase = (fvec){P.x + off.x, P.y + off.y, P.z + off.z};
        float g = groundHeight(chase.x, chase.z, NULL) + 1.3f;
        if (chase.y < g) chase.y = g;
        camLook(chase, (fvec){P.x + fl.fwd.x * 6, P.y + 0.9f + fl.fwd.y * 6, P.z + fl.fwd.z * 6});
        return;
    }
    // tower: Shobdon's visual control room when close, otherwise a roaming spotter
    chaseReset = true;
    float ox = P.x - airfields[0].x, oz = P.z - airfields[0].z;
    towerAge += dt;
    if (ox * ox + oz * oz < 2600.0f * 2600.0f) {
        tower = (fvec){62, airfields[0].p0 + 9.0f, -166};
        towerAge = 1e9f;
    } else {
        float dx = P.x - tower.x, dy = P.y - tower.y, dz = P.z - tower.z, d = dx * dx + dy * dy + dz * dz;
        if (towerAge > 14 || d > 900.0f * 900.0f) {
            towerAge = 0;
            tower = (fvec){P.x + fl.v.x * 6 + fl.right.x * 45, 0, P.z + fl.v.z * 6 + fl.right.z * 45};
            tower.y = P.y + fl.v.y * 6 - 12;
            float g = groundHeight(tower.x, tower.z, NULL) + 7;
            if (tower.y < g) tower.y = g;
        }
    }
    float dx = P.x - tower.x, dy = P.y - tower.y, dz = P.z - tower.z, d = fSqrt(dx * dx + dy * dy + dz * dz);
    cam.fovScale = 4096 * CLAMP(d / 50.0f, 1.0f, 9.0f);
    camLook(tower, P);
    (void)held;
}

static float orbit;
static void cameraMenu(float dt, bool title)
{
    orbit += dt * (title ? 0.10f : 0.22f);
    cam.fovScale = 4096;
    fvec P = {(float)fl.x, (float)fl.y, (float)fl.z};
    float big = fl.ac->jets && fl.ac->len > fl.ac->span ? fl.ac->len : fl.ac->span, R = title ? 420 : fl.ac->jets ? 6 + big * 0.92f : 5.5f + big * 0.72f, H = title ? 105 : 1.1f + big * 0.13f;
    if (title) P = (fvec){40, airfields[0].p0, -110};
    fvec p = {P.x + fSin(orbit) * R, P.y + H, P.z + fCos(orbit) * R};
    float g = groundHeight(p.x, p.z, NULL) + 1.0f;
    if (p.y < g) p.y = g;
    camLook(p, (fvec){P.x, P.y + (title ? 0 : 0.2f), P.z});
}

// ---------------------------------------------------------------- rendering
static u32 lastFlip;
static void render(bool own)
{
    tMark = cpuGetTiming();
    cameraBegin();
    static u32 last;
    if (g_state != S_PAUSE || mpOn) sceneClock += g_vblanks - last;
    last = g_vblanks;
    bool lens = looking && photoOn();
    if (own && !lens) {
        if (fight.wreck == WRECK_FIRE) sceneSun(RGB15(6, 5, 5));       // charred
        aircraftDraw(&fl, setup.ac, true);
        sceneSun(0);
    }
    if (fl.winch) winchDraw(&fl);
    if (g_state >= S_FLY) { gameDrawGates(); trafficDraw(); mpDraw(); combatDraw(); armsDraw(view != V_COCKPIT || looking); if (lens) photoFrame(); if (!looking && view != V_TOWER) combatSight(view != V_COCKPIT); if (!looking && view == V_COCKPIT && !outside()) headupDraw(&fl); }
    else if (g_state == S_TITLE) combatDraw();
    if (g_state >= S_FLY && view != V_TOWER) rainDraw(fl.v.x, fl.v.y, fl.v.z); else rainDraw(0, 0, 0);
    mark(T_AIRCRAFT);
    skyDraw();
    mark(T_SKY);
    bool land = !aboveCloud();
    if (land) worldEdgeDraw(), terrainDraw(); else terrainPlan();       // (goes on loading what lies under the clouds)
    mark(T_TERRAIN);
    if (land) { airfieldsDraw(); if (g_state != S_TITLE) sightsDraw(); }
    mark(T_FIELD);
    cloudsDraw();
    mark(T_CLOUD);
    if (land) { nightLights(); terrainObjects(); }
    mark(T_OBJ);
}

// Nothing may be under way when the launcher takes over: no sound, no wireless, and above all nothing half written to the card.
static __attribute__((noreturn, cold)) void goHome(void)
{
    setBrightness(3, -16);
    for (int i = 0; i < 16; i++) soundKill(i);
    if (mpOn) mpClose();
    saveEnd(g_state != S_TITLE);                            // (the scenes on the title screen borrow the plan)
    worldStop();
    videoSetMode(MODE_0_2D);                                // black, but not by the brightness: not every launcher sets that
    videoSetModeSub(MODE_0_2D);
    BG_PALETTE[0] = BG_PALETTE_SUB[0] = 0;
    setBrightness(3, 0);
    off();
}

static void nextVBlank(void)                                // the loader gets the time until then
{
    if (leaving) goHome();
    for (u32 v = g_vblanks; g_vblanks == v;) cothread_yield_irq(IRQ_VBLANK);
}

static void present(bool hidden)
{
    static u32 fpsT, fpsN;
    dbgPoly = GFX_POLYGON_RAM_USAGE; dbgVtx = GFX_VERTEX_RAM_USAGE;
    glFlush(GL_WBUFFERING);
    dbgMs = g_vblanks - lastFlip;                           // whole vblanks consumed by this frame
    nextVBlank();
    worldVBlank(hidden);
    hudCommit();
    musicTick();
    lastFlip = g_vblanks;
    g_frame++;
    fpsN++;
    if (g_vblanks - fpsT >= 60) { dbgFps = fpsN * 60 / (g_vblanks - fpsT); fpsN = 0; fpsT = g_vblanks; }
}

static bool toMenu = true;
static int veil, veilT;                                         // menu: 0 = picture on show, else steps of hide, load, fade in
// One frame of loading with nothing on show.  True when all is sharp.
static bool streamHidden(void)
{
    u32 t0 = cpuGetTiming();
    bool done;
    worldHurry(true);
    do { terrainPlan(); worldVBlank(true); worldFrame(); done = worldSettled(); worldRest(); } while (!done && (cpuGetTiming() - t0) >> 5 < 14000);
    present(true);
    worldHurry(false);
    return done;
}

static void loadScenery(int maxFrames)                      // stream until everything in view is sharp
{
    cameraBegin();
    for (int i = 0, calm = 0; i < maxFrames && calm < 2; i++) calm = streamHidden() ? calm + 1 : 0;
    for (int i = 0; i < 2; i++) { render(g_state <= S_MENU ? toMenu : view >= V_CHASE); present(true); }     // have a full picture ready
}

static void fade(int from, int to)
{
    int s = to > from ? 2 : -2;
    for (int i = from; i != to + s; i += s) { setBrightness(3, i); nextVBlank(); musicTick(); }
    setBrightness(3, to);
}

// The title: its picture for a while, then two of the scenes of demo.c, and round again.  The name of the game never goes: the picture and
// the scenes fade behind it, and while there is something to see it is smaller.  The touch screen has no part in this.
#define PICTURE (3 * 60)                                        // vblanks
enum { T_SHOW, T_OUT, T_LOAD, T_FILL, T_IN };
static int titleAt, titleT, dark, small;                        // dark: 0..16, what is behind the name; small: 0..LOGO_STEPS, the name
static bool titleScene;                                         // the picture has gone: from now on it is one scene after the other
static bool titleFrame(int vb, float dt)                        // true: this frame has been dealt with
{
    titleT += vb;
    bool more = true;
    if (titleScene && titleAt != T_LOAD && titleAt != T_FILL) more = demoStep(vb);
    else if (!titleScene) cameraMenu(dt, true);
    switch (titleAt) {
    case T_SHOW:
        if (titleScene ? !more : titleT > PICTURE) titleAt = T_OUT;
        else if (titleScene && small < LOGO_STEPS && titleT > 45 + small * 3) uiLogo(++small);      // the name makes room, once, and stays like that
        break;
    case T_OUT:
        dark = CLAMP(dark + vb, 0, 16);
        if (dark < 16) break;
        if (!titleScene) {
            uiPictureFade(16);
            uiLogo(0);
            REG_BLDCNT = BLEND_FADE_BLACK | BLEND_SRC_BG0 | BLEND_SRC_BG1;
            REG_BLDY = 16;
            uiTopLayer(true, true);
            titleScene = true;
        }
        REG_BLDY = 16;
        demoNext();
        titleAt = T_LOAD;
        titleT = 0;
        break;
    case T_LOAD:                                                // (gives up after 3 s)
        cameraBegin();
        if (streamHidden() || titleT > 180) { titleAt = T_FILL; titleT = 0; }
        return true;
    case T_FILL:                                                // a full picture in both buffers
        render(true);
        present(true);
        if (titleT > 2) titleAt = T_IN;
        return true;
    case T_IN:
        dark = CLAMP(dark - vb, 0, 16);
        if (!dark) { titleAt = T_SHOW; titleT = 0; }
        break;
    }
    if (titleScene) REG_BLDY = dark;
    else uiPictureFade(dark);
    return false;
}
static void titleEnter(void)                                    // with the screen dark
{
    uiLoadTop("nitro:/gfx/title_top.bin");
    uiLoadSub("nitro:/gfx/title_bottom.bin");
    uiCentre(84, "Touch or press START", K_WHITE, true);        // (the logo and address below are in the picture; the credits for the map are in Options: creditsDraw() in menu.c)
    uiFlush(0, 0, 256, 192);
    uiTopLayer(true, false);
    hudClear();
    titleAt = T_SHOW;
    titleT = dark = small = 0;
    titleScene = false;
    fade(-16, 0);
    musicPlay(MUS_TITLE);
    g_state = S_TITLE;
}
static void titleLeave(void)                                    // with the screen dark
{
    demoEnd();
    uiLogo(-1);
    uiPictureFade(0);
    REG_BLDCNT = 0;
}

// ---------------------------------------------------------------- flying controls
static void approach(float *v, float t, float up, float down, float dt)
{
    float r = (t == 0 ? down : (t > 0) != (*v > 0) ? up + down : up) * dt;
    float d = t - *v;
    *v += CLAMP(d, -r, r);
}

static bool in(const touchPosition *t, int x0, int y0, int x1, int y1) { return t->px >= x0 && t->px <= x1 && t->py >= y0 && t->py <= y1; }

static void setView(int v)
{
    static const char *const cock[7] = {"highwing", "canopy", "biplane", "glider", "warbird", "airliner", "fastjet"};
    static int loaded = -1;
    if (v < 0) { loaded = -1; return; }                     // overlay picture was overwritten
    view = v;
    if (v == V_COCKPIT) {
        int c = fl.ac->cockpit;
        if (loaded != c) {
            char b[48];
            snprintf(b, sizeof b, "nitro:/gfx/cockpit_%s.bin", cock[c]);
            uiLoadTop(b);
            loaded = c;
        }
    }
    uiTopLayer(v == V_COCKPIT, true);
    towerAge = 1e9f;
}
static void enterSub(void) { if (showMap) mapEnter(); else if (showRadio) radioEnter(); else panelEnter(&fl, &ct); }

static int mapDz;
bool airLever;                                              // airbrakes locked open from the panel or Y + Left
YHold yHold;
static void nextView(void)
{
    static const char *const name[NVIEW] = {"Cockpit view", "Nose view", "Chase view", "Tower view"};
    setView((view + 1) % NVIEW);
    gameToast(name[view]);
}

static void smoke(void) { mpSmoke ^= 1; gameToast(mpSmoke ? "Smoke on" : "Smoke off"); }
static void nextArrow(void)
{
    char b[48];
    mpFollow();
    snprintf(b, sizeof b, "Arrow: %s", mpFollowed());
    gameToast(b);
}

static void controls(float dt, u32 held, u32 down, const touchPosition *t)
{
    const Aircraft *a = fl.ac;
    bool y = held & KEY_Y;
    if (photoOn()) {                                        // Y raises the camera, A is the shutter
        bool up = photoRaise(y, held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT), dt);
        if (up != looking) { looking = up; uiTopLayer(view == V_COCKPIT && !looking, true); }
        if (up && (down & KEY_A)) photoShoot();
    }
    bool lens = photoOn() && looking;                       // the D-pad goes on flying the aircraft then
    bool zoomKeys = y && (showMap || lens || mpOn);         // Y + A / B zoom the map while it is open; flying together they are signals
    // Y arrives a frame after the other keys (it is read by the ARM7), and fingers are no better:
    // a key pressed up to a tenth of a second before Y still counts as part of the combination.
    static u32 early;
    static float earlyT;
    u32 chord = down;
    if (!y) {
        u32 k = down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_A | KEY_B);
        if (k) early = k, earlyT = 0.1f;
        else if (earlyT > 0) earlyT -= dt;
    } else if (down & KEY_Y) { if (earlyT > 0) chord |= early & held; earlyT = 0; }
    if (lens) chord = 0;
    static u32 tapped;                                      // a quick tap stays lit long enough to be seen
    static float tapLit;
    if (y && (chord & ~KEY_Y)) tapped = chord, tapLit = 0.18f;
    else if (tapLit > 0) tapLit -= dt;
    yHold.t = y ? yHold.t + dt : 0;
    yHold.keys = (held & ~KEY_Y) | (tapLit > 0 ? tapped : 0);
    yHold.map = showMap; yHold.radio = showRadio;
    float tp = 0, tr = 0, ty = 0;
    bool tick0 = false;
    if (mpOn && y && !showMap) {
        if (showRadio) {
            if (chord & KEY_A) mpSay(radioChosen());
            if (chord & KEY_B) mpFlare();
            if (chord & KEY_UP) radioPick(-1);
            if (chord & KEY_DOWN) radioPick(1);
            if (chord & KEY_LEFT) smoke();
            if (chord & KEY_RIGHT) nextArrow();
            tick0 = chord & (KEY_A | KEY_B | KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
            chord = 0;
        } else {
            if (chord & KEY_A) { mpFlare(); tick0 = true; }
            if (chord & KEY_B) { smoke(); tick0 = true; }
        }
    }
    bool lever = y && !showRadio;                           // (there Up and Down choose what to say)
    if (!y || lens) {
        tp = (held & KEY_DOWN) ? 1 : (held & KEY_UP) ? -1 : 0;
        tr = (held & KEY_RIGHT) ? 1 : (held & KEY_LEFT) ? -1 : 0;
        if (setup.invert) tp = -tp;
    }
    ty = (held & KEY_R) ? 1 : (held & KEY_L) ? -1 : 0;
    bool real = !setup.assist;                              // Realistic: Y with L or R turns the trim wheel
    if (real && y && !lens && !a->fbw && (!fl.onGround || fl.tas < 2)) { flightTrim(&fl, ty * dt); ty = 0; }
    static float both;                                      // Easy: L and R together let the D-pad roll and loop the aircraft
    if (setup.assist == 2 && (held & KEY_L) && (held & KEY_R)) {
        bool now = both < 0.1f && both + dt >= 0.1f, able = !fl.onGround && !fl.winch && !lens;
        both += dt; ty = 0;
        if (now && able && fl.agl < easyRoom(a)) {
            char b[64];
            snprintf(b, sizeof b, "Climb %d ft higher for rolls and loops.", ((int)((easyRoom(a) - fl.agl) * 3.281f) / 100 + 1) * 100);
            gameSay(b, 3, 1);
        }
        ct.stunt = able && (ct.stunt || (now && fl.agl >= easyRoom(a)));
    } else { both = 0; ct.stunt = false; }
    if (fl.stunt) coachStay();                              // the way down from a loop is not an approach
    approach(&stickP, tp, 1.9f, 4.0f, dt);
    approach(&stickR, tr, 2.6f, 5.0f, dt);
    approach(&rudder, ty, 2.4f, 4.0f, dt);
    // full deflection is only useful at low speed: scale it down as the airspeed builds
    float q = fl.ias / (a->vapp * 1.25f), s = q > 1 ? 1 / (q * q) : 1;
    if (s < 0.22f) s = 0.22f;
    float lim = setup.assist == 2 ? 0.75f : setup.assist == 1 ? 0.9f : 1;
    float pc = stickP * stickP * stickP * 0.35f + stickP * 0.65f;
    ct.pitch = real ? pc : pc * s * lim;                    // (what the controls can do on Realistic is up to realHands)
    if (!real && fl.winch) ct.pitch = stickP * 0.7f;
    if (setup.assist && !ct.stunt && fl.g > a->gpos * 0.8f && ct.pitch > 0) ct.pitch *= 0.3f;
    ct.roll = real ? stickR : stickR * (0.35f + 0.65f * (s > 0.5f ? 1 : s * 2)) * (setup.assist == 2 ? 0.7f : 1);
    if (ct.stunt) { ct.pitch = pc; ct.roll = stickR; }
    ct.yaw = rudder * (real || fl.onGround ? 1.0f : CLAMP(s * 1.4f, 0.3f, 1));

    if (a->glider && (!combatOn() || fl.onGround)) {
        ct.airbrake = airLever || (held & KEY_B);
        ct.brake = fl.onGround && ct.airbrake;
        if (!zoomKeys && (down & KEY_A) && fl.winch && fl.agl > 5) fl.winch = false;
    } else if (combatOn() && !fl.onGround) {                // A is the trigger; power moves to Y + Up / Down
        if (a->glider) ct.airbrake = airLever;
        static float tapT;
        static int handT;                                   // with help on, the power sets itself, unless the player has just done so
        static float was;
        if (ct.throttle != was) handT = 480;                // the lever on the touch screen
        static bool swap;                                   // A has just changed the weapon: it does not fire until it is pressed again
        if (y && (held & KEY_A)) swap = true; else if (!(held & KEY_A)) swap = false;
        gameTrigger((held & KEY_A) && !y && !swap);
        bool b = (held & KEY_B) && !y;
        if (b != looking) {
            if (!b && tapT < 0.22f) { combatNext(); tick0 = true; }
            tapT = 0;
            looking = b;
            uiTopLayer(view == V_COCKPIT && !looking, true);
        } else if (b) tapT += dt;
        if (lever && (held & KEY_UP)) ct.throttle += 0.55f * dt;
        if (lever && (held & KEY_DOWN)) ct.throttle -= 0.75f * dt;
        if (lever && (held & (KEY_UP | KEY_DOWN))) handT = 480;
        else if (handT > 0) handT -= (int)(dt * 60 + 0.5f);
        else if (setup.assist && fight.dying == 0) approach(&ct.throttle, combatPower(), 0.8f, 0.8f, dt);
        ct.throttle = was = CLAMP(ct.throttle, 0, 1);
    } else if (!zoomKeys) {
        if (held & KEY_A) { ct.throttle += 0.55f * dt; if (fl.onGround && ct.throttle > 0.3f) ct.brake = false; }
        if (held & KEY_B) {
            ct.throttle -= 0.75f * dt;
            if (fl.onGround && ct.throttle <= 0 && fl.ias < (a->jets ? a->vapp * 1.2f : a->vs0 * 0.95f)) ct.brake = true;
        }
        if (fl.onGround && !(held & KEY_B) && ct.brake && ct.throttle > 0.3f) ct.brake = false;
        ct.throttle = CLAMP(ct.throttle, 0, 1);
    }
    if (a->jets) {                                          // airbrakes: locked with the key, or by holding B with the power right off
        if (fl.onGround || (held & KEY_A)) airLever = false;
        ct.airbrake = !fl.onGround && (airLever || (!combatOn() && !zoomKeys && (held & KEY_B) && ct.throttle <= 0 && fl.ias > a->vapp * 1.05f));
    }
    bool fighting = combatOn() && !fl.onGround;
    if (y && !showMap && !mpOn && fighting && (chord & (KEY_A | KEY_B))) armsNext(chord & KEY_A ? 1 : -1);
    if (y && showMap && (chord & KEY_A)) mapDz = -1, panelPress(9), audioPlay(SND_TICK, 60);
    if (y && showMap && (chord & KEY_B)) mapDz = 1, panelPress(10), audioPlay(SND_TICK, 60);
    int flap = 0;
    if (y && !fighting && (chord & KEY_DOWN)) flap = 1;
    if (y && !fighting && (chord & KEY_UP)) flap = -1;
    bool gear = y && (chord & KEY_RIGHT), brk = y && (chord & KEY_LEFT);
    bool tick = tick0;
    if (gear && photoOn() && !a->retract) { gear = false; photoNext(); tick = true; }
    if (down & KEY_TOUCH) {
        if (showMap) {
            float mx, mz;
            if (t->py < 16 && photoOn()) { photoNext(); tick = true; }
            else if (mpOn && t->py >= 14 && t->py < 170 && mapPoint(t->px, t->py, &mx, &mz)) { mpMark(mx, mz); tick = true; }      // let us meet there
            if (t->py >= 170) {
                int b = t->px / 64;
                tick = true;
                panelPress(8 + b);
                if (b == 0) { showMap = false; enterSub(); }
                else if (b == 1) mapDz = -1;
                else if (b == 2) mapDz = 1;
                else nextView();
            }
        } else if (showRadio) {
            int b = t->px / 64, what = radioTouch(t->px, t->py);
            tick = true;
            if (what >= 0) mpSay(what);
            else if (t->py >= 166) {
                panelPress(8 + b);
                if (b == 0) { showRadio = false; enterSub(); }
                else if (b == 1) mpFlare();
                else if (b == 2) smoke();
                else nextArrow();
            }
        } else if (t->py >= 130 && t->px < 158) {           // the six keys, with no dead strips between them
            int key = CLAMP(t->px / 53, 0, 2) * 2 + (t->py >= 160);
            tick = true;
            panelPress(key);
            if (key == 0) { showMap = true; enterSub(); }
            else if (key == 1) nextView();
            else if ((key == 2 || key == 3) && fighting && !mpOn) armsNext(key == 2 ? 1 : -1);
            else if (key == 2 && a->glider) { if (fl.winch && fl.agl > 5) fl.winch = false; else gameToast(fl.winch ? "Wait until you are in the air" : "The cable has gone"); }
            else if (key == 2) flap = -1;
            else if (key == 3) flap = 1;
            else if (key == 4) gear = true;
            else brk = true;
        }
    }
    if ((held & KEY_TOUCH) && !showMap && !showRadio && in(t, 214, 126, 255, 191)) {
        if (a->glider) airLever = t->py > 160;              // the lever opens the airbrakes instead
        else {
            ct.throttle = CLAMP((181 - t->py) / 44.0f, 0, 1);
            if (ct.throttle > 0.3f) ct.brake = false;
        }
    }
    char b[48];
    if (flap && a->flapSteps) {
        int n = CLAMP(ct.flaps + flap, 0, a->flapSteps);
        if (n != ct.flaps) { ct.flaps = n; audioPlay(SND_MOTOR, 60); }
        if (n) snprintf(b, sizeof b, n == a->flapSteps ? "Flaps fully down" : "Flaps %d of %d", n, a->flapSteps);
        else snprintf(b, sizeof b, "Flaps up");
        gameToast(b);
    } else if (flap) { snprintf(b, sizeof b, "The %s has no flaps", a->name); gameToast(b); tick = true; }
    if (gear) {
        if (!a->retract) { snprintf(b, sizeof b, a->glider ? "The %s has a fixed wheel" : "The %s has fixed gear", a->name); tick = true; }
        else if (fl.onGround) { snprintf(b, sizeof b, "The gear stays down on the ground"); tick = true; }
        else { ct.gearDown ^= 1; audioPlay(SND_MOTOR, 90); snprintf(b, sizeof b, ct.gearDown ? "Gear going down" : "Gear coming up"); }
        gameToast(b);
    }
    if (brk) {
        tick = true;
        if (a->glider || (a->jets && !fl.onGround)) { airLever ^= 1; gameToast(airLever ? "Airbrakes open" : "Airbrakes shut"); }
        else if (fl.onGround) { ct.brake ^= 1; gameToast(ct.brake ? "Brakes on" : "Brakes off"); }
        else gameToast("The brakes only work on the ground");
    }
    if (down & KEY_X) { nextView(); tick = true; }
    if (down & KEY_SELECT) {
        if (showMap) showMap = false, showRadio = mpOn; else if (showRadio) showRadio = false; else showMap = true;
        enterSub();
        tick = true;
    }
    if (tick) audioPlay(SND_TICK, 60);
}

static void startFlight(void)
{
    if (setup.now && !mpOn) setup.sky = gameSkyNow();
    worldSeason();
    skySelect(setup.sky, setup.wx);
    gameStart();
    trafficStart();
    stickP = stickR = rudder = 0;
    chaseReset = true;
    showMap = showRadio = airLever = looking = false;
    gameTrigger(false);
    setView(view);
    panelEnter(&fl, &ct);
}

int main(void)
{
    defaultExceptionHandler();
    irqSet(IRQ_VBLANK, onVBlank);
    fifoSetValue32Handler(FIFO_USER_01, onLeave, NULL);
    if (isDSiMode()) setCpuClock(true);                     // twice the speed
    if (!nitroFSInit(NULL)) fatal("NitroFS could not be opened.");
    if (!uiInit()) fatal("Fonts missing.");
    setBrightness(3, -16);
    glInit();
    glEnable(GL_TEXTURE_2D | GL_BLEND | GL_ANTIALIAS | GL_FOG);
    glClearDepth(GL_MAX_DEPTH);
    glClearPolyID(63);
    glViewport(0, 0, 255, 191);
    if (!worldInit()) fatal("Scenery file missing.");
    if (!sceneInit()) fatal("Artwork missing.");
    if (!panelInit()) fatal("Not enough memory.");
    audioInit();
    cpuStartTiming(0);
    if (!worldStart()) fatal("Not enough memory.");
    keysSetRepeat(20, 6);

    setup.ac = 1;
    setup.end = 1;
    saveOpen(&view);
    worldSeason();
    skySelect(setup.sky, setup.wx);
    gameStart();
    titleEnter();
    lastFlip = g_vblanks;
    u32 last = g_vblanks, stale = 0;
    touchPosition t = {0};

    while (1) {
        while (dbgHold) nextVBlank();
        scanKeys();
        u32 held = keysHeld(), down = keysDown(), rep = keysDownRepeat();
        if (held & KEY_TOUCH) touchRead(&t);
        int vb = g_vblanks - last;
        last += vb;
        float dt = CLAMP(vb, 1, 5) / 60.0f;
        int act = 0;
        u32 t0 = tMark = cpuGetTiming();
        worldFrame();
        if (g_state != S_TITLE) saveStep(g_state == S_MENU || g_state == S_RESULT || (g_state == S_PAUSE && !mpOn));
        mark(T_STREAM);

        bool told = false;                                  // flying together: somebody else has decided what happens next
        if (mpOn) {
            mpFlags(g_state < S_FLY);
            mpFrame(dt);
            switch (mpWants()) {
            case MP_GO: act = 2; told = true; break;
            case MP_BACK: if (g_state >= S_FLY) act = 3; told = true; break;
            case MP_GONE: mpClose(); if (g_state >= S_FLY) act = 3; else lobbyEnter(); told = true; break;
            }
        }
        switch (told && act ? -1 : g_state) {
        case S_TITLE:
            if (down & (KEY_START | KEY_A | KEY_TOUCH)) {
                audioPlay(SND_CHIME, 80);
                musicPlay(MUS_MENU);
                fade(0, -16);
                titleLeave();
                uiHudPalette();
                setView(-1);
                uiTopLayer(false, true);
                menuEnter();
                gameStart();
                toMenu = true;
                menuFrame(0, 0, &t);
                cameraMenu(0, false);
                loadScenery(160);
                fade(-16, 0);
                g_state = S_MENU;
                last = g_vblanks;
                continue;
            }
            if (titleFrame(vb, dt)) continue;
            break;
        case S_MENU: {
            Setup old = setup;
            menuBack = false;
            bool go = menuTogether ? lobbyFrame(down, rep, &t) : menuFrame(down, rep, &t);
            if (menuBack) {
                saveFlush();                                // (the scenes on the title screen borrow the plan)
                fade(0, -16);
                veil = 0;
                REG_BLDCNT = 0;
                titleEnter();
                last = g_vblanks;
                continue;
            }
            if (memcmp(&old, &setup, sizeof old)) {
                double ox = fl.x, oz = fl.z;
                skySelect(setup.sky, setup.wx);
                gameStart();
                // somewhere else: hide the 3D picture, not the text, until the scenery there has loaded
                if (fabs(fl.x - ox) + fabs(fl.z - oz) > 300) { veil = 1; veilT = 0; uiTopLayer(false, false); BG_PALETTE[0] = RGB15(2, 5, 5); }
            }
            weatherStep(&fl, dt);
            hudMenu();
            cameraMenu(dt, false);
            worldAhead(0, 0);
            if (go && mpOn) { act = 2; break; }
            if (go) {
                musicStop();
                fade(0, -16);                               // (if the scenery was still loading, the 3D layer stays off until setView)
                veil = 0;
                REG_BLDCNT = 0;
                hudClear();
                startFlight();
                cameraFly(0, 0);
                toMenu = view >= V_CHASE;
                loadScenery(160);
                fade(-16, 0);
                g_state = S_FLY;
                last = g_vblanks;
                continue;
            }
            break;
        }
        case S_FLY:
            stale &= held;
            controls(dt, held & ~stale, down, &t);
            if ((fight.dying > 0 || fl.crash) && (down & (KEY_A | KEY_B | KEY_TOUCH))) gameSkip();
            tMark = cpuGetTiming();
            gameStep(vb);
            mark(T_SIM);
            audioFlight(&fl, ct.throttle, view == V_COCKPIT);
            if (outside()) { if (fl.crash) audioStop(); uiTopLayer(false, true); }
            cameraFly(dt, held);
            worldAhead(fl.v.x, fl.v.z);
            coachStep(dt);
            hudFlight(view != V_TOWER || looking);
            if (g_over) { g_state = S_RESULT; audioStop(); hudClear(); resultEnter(); musicPlay(result.landed && result.stars ? MUS_GOOD : MUS_POOR); }
            else if (down & KEY_START) { g_state = S_PAUSE; audioStop(); hudHide(HB_KEYS); yHold.t = 0; pauseEnter(); }
            break;
        case S_PAUSE:
            act = pauseFrame(down, rep, &t);
            if (!mpOn) break;                               // the others do not stop: it flies on with nobody at the controls
            ct.pitch = ct.roll = ct.yaw = 0;
            gameTrigger(false);
            gameStep(vb);
            cameraFly(dt, 0);
            worldAhead(fl.v.x, fl.v.z);
            coachStep(dt);
            if (g_over && !act) { g_state = S_RESULT; hudClear(); resultEnter(); }
            break;
        case S_RESULT:
            act = resultFrame(down, rep, &t);
            combatAfter(dt, vb);
            cameraFly(dt, 0);
            break;
        }
        if (mpOn && !told) {                                // our own wish: tell the others, or go
            if (act == 2 && mpHost() && g_state != S_PAUSE) mpStart();
            else if (act == 2 && combatOn() && fight.dying <= 0 && !fl.crash) mpDown(netMe, MP_NONE);
            if (act == 3) { if (mpHost()) mpLobby(); else mpClose(); }
        }
        if (act == 4) gameContinue();
        if (act == 1) stale = held & (KEY_A | KEY_B);       // the press that chose Resume is not for the throttle or the guns
        if (act == 1 || act == 4) { g_state = S_FLY; enterSub(); setView(view); }
        if (act == 2) {
            musicStop();
            audioStop();
            fade(0, -16);
            if (mpOn) { mpFlags(true); veil = 0; REG_BLDCNT = 0; hudClear(); g_state = S_FLY; }     // (it may be the lobby we come from)
            startFlight();
            cameraFly(0, 0);
            loadScenery(160);
            fade(-16, 0);
            g_state = S_FLY;
            last = g_vblanks;
            continue;
        }
        if (act == 3) {
            musicStop();
            fade(0, -16);
            setView(-1);
            uiTopLayer(false, true);
            hudClear();
            audioStop();
            trafficEnd();
            skySelect(setup.sky, setup.wx);
            gameStart();
            if (menuTogether) { lobbyEnter(); lobbyFrame(0, 0, &t); } else { menuEnter(); menuFrame(0, 0, &t); }
            cameraMenu(0, false);
            g_state = S_MENU;
            toMenu = true;
            loadScenery(160);
            fade(-16, 0);
            musicPlay(MUS_MENU);
            last = g_vblanks;
            continue;
        }
        if (g_state == S_MENU && veil) {
            if (veil <= 3) {                                // loading (gives up after 3 s), then two frames to fill the buffers
                if (veil == 1) {
                    cameraBegin();
                    if (streamHidden() || ++veilT > 180) veil = 2;
                    continue;
                }
                veil++;
                render(true);
            } else {
                if (veil == 4) { uiTopLayer(false, true); REG_BLDCNT = BLEND_FADE_BLACK | BLEND_SRC_BG0; }
                REG_BLDY = CLAMP(16 - (veil - 4) * 2, 0, 16);
                render(true);
                if (++veil > 13) { veil = 0; REG_BLDCNT = 0; }
            }
            present(veil == 2 || veil == 3);
            continue;
        }
        if (g_state == S_TITLE && !titleScene) { cameraBegin(); terrainDraw(); }   // warm the scenery up behind the title
        else render(g_state <= S_MENU || outside() || looking || view >= V_CHASE);
        if (g_state == S_FLY) {
            if (showMap) { mapDraw(&fl, mapDz); mapDz = 0; }
            else { if (showRadio) radioDraw(); else panelDraw(&fl, &ct); mapKeep(&fl); }
        }
        mark(T_SUB);
        dbgT[T_TOTAL] = (cpuGetTiming() - t0) >> 5;
        present(false);
        terrainBudget(dbgT[T_TOTAL], dbgT[T_OBJ]);
    }
}
