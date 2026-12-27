// Other aircraft around Shobdon, and the radio.  The circuit is flown once by a simple autopilot while the screen is dark, and
// recorded; every aircraft in it plays the same recording at a different time, so they keep their distance and cost next to nothing.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "combat.h"
#include "mp.h"
#include "race.h"
#include "textures.h"
#include "traffic.h"
#include "world.h"

bool optRadio = true;

// ---------------------------------------------------------------- the recorded circuit
typedef struct { s16 x, z, y, hdg; s8 bank, pit; } Rec;     // 1/4 m from the threshold, 1/16 m above the sea (wheels), 32768 = half a turn, degrees * 2
#define MAXREC 520
static Rec *rec;                                            // borrowed from combat.c: there is never a circuit and a fight at the same time
_Static_assert(MAXREC * sizeof(Rec) <= COMBAT_ROOM, "the circuit");
static int nrec, tDown, tFinal, tTouch, tLift;              // one record a second; when the calls are due
static int madeFor = -1;
static float ox, oz, ux, uz, rwLen;                         // landing threshold and direction

static float wrap(float a) { while (a > 3.1415927f) a -= 6.2831853f; while (a < -3.1415927f) a += 6.2831853f; return a; }
static float planeY(float x, float z) { const Airfield *a = airfields; return a->p0 + a->p1 * (x - a->x) + a->p2 * (z - a->z); }

float trafficGround(float x, float z) { return planeY(x, z); }
void trafficForget(void) { madeFor = -1; }                  // the circuit has to be flown again after that
void *trafficRoom(int bytes)
{
    trafficForget();
    return memset(combatRoom(), 0, bytes);
}

static void makeCircuit(int end)
{
    static const s16 ft[NUM_CIRCUIT] = {420, 850, 1000, 1000, 750, 330};
    const Runway *r = &airfields[0].rw[0];
    ox = end ? r->bx : r->ax; oz = end ? r->bz : r->az;
    ux = (end ? r->ax : r->bx) - ox; uz = (end ? r->az : r->bz) - oz;
    rwLen = fSqrt(ux * ux + uz * uz);
    ux /= rwLen; uz /= rwLen;
    madeFor = end;
    rec = combatRoom();
    const float dt = 0.25f, rh = fAtan2(ux, -uz);
    float x = ox + ux * 320, z = oz + uz * 320, h = rh, b = 0, v = 24, y = planeY(x, z), p = 0;
    enum { ROLL, AIR, FINAL, DOWN };
    for (int lap = 0; lap < 2; lap++) {                     // the first lap finds where it touches down, the second starts from there
        int phase = ROLL, wp = 0;
        nrec = 0;
        for (int k = 0; nrec < MAXREC - 1; k++) {
            if (!(k & 3)) rec[nrec++] = (Rec){(s16)((x - ox) * 4), (s16)((z - oz) * 4), (s16)(y * 16), (s16)(wrap(h) * (32768 / 3.1415927f)), (s8)(b * 2 * DEG), (s8)(p * 2 * DEG)};
            float g = planeY(x, z), want = rh, vs = 0, speed = v, pit = 0;
            if (phase == ROLL) { v += 1.9f * dt; if (v >= 29) { phase = AIR; tLift = nrec; } }
            else if (phase == AIR) {
                const Gate *q = &circuit[end ? wp : NUM_CIRCUIT - 1 - wp];     // runway 08 has the same circuit the other way round
                float dx = q->x - x, dz = q->z - z;
                want = fAtan2(dx, -dz);
                vs = CLAMP((airfields[0].p0 + ft[wp] * 0.3048f - y) * 0.12f, -2.7f, 3.3f);
                speed = wp < 2 ? 36 : wp < 4 ? 42 : 36;
                pit = vs * 0.035f + 0.02f;
                if (dx * dx + dz * dz < 330.0f * 330.0f) { wp++; if (wp == 2) tDown = nrec + 4; if (wp == NUM_CIRCUIT) { phase = FINAL; tFinal = nrec; } }
            } else if (phase == FINAL) {
                float d = 130 - ((x - ox) * ux + (z - oz) * uz), c = (z - oz) * ux - (x - ox) * uz;
                want = rh - CLAMP(c / 260, -0.7f, 0.7f);
                vs = CLAMP((g + (d > 0 ? d * 0.056f : 0) - y) * 0.6f, -3.6f, 0);
                if (y - g < 7) { vs = -0.5f - (y - g) * 0.3f; pit = 0.09f; } else pit = -0.01f;
                speed = d < 200 ? 29 : 32;
                if (y <= g + 0.05f) { phase = DOWN; tTouch = nrec; }
            } else { v -= 2.4f * dt; if (v <= 24) break; }
            if (phase == AIR || phase == FINAL) {
                float t = CLAMP(wrap(want - h) * 1.6f, -0.45f, 0.45f);
                b += CLAMP(t - b, -0.6f * dt, 0.6f * dt);
                h = wrap(h + 9.81f * b * (1 + b * b * 0.33f) / v * dt);
                v += CLAMP(speed - v, -1.2f * dt, 1.2f * dt);
                y += vs * dt;
            } else { b = 0; h = rh; y = g; }
            p += CLAMP(pit - p, -0.12f * dt, 0.12f * dt);
            x += fSin(h) * v * dt; z -= fCos(h) * v * dt;
        }
    }
    rec[nrec] = rec[0];                                     // (the lap ends as it began)
}

// ---------------------------------------------------------------- who is flying
#define MAXPLANE 3
static Plane plane[MAXPLANE];
const char *const kindOf[NUM_AIRCRAFT] = {"C42", "Cessna", "Piper", "Glider", "Chipmunk", "Pitts", "Spitfire", "Citation", "146", "Airbus", "Jumbo", "Typhoon", "Diamond", "Mustang", "Mosquito"};
static const char *const reg[NUM_AIRCRAFT] = {"G-CF", "G-LW", "G-AV", "", "G-BC", "G-ZZ", "", "G-CJ", "G-JE", "G-EU", "G-BN", "", "G-DA", "", ""};
#define ME MY_REG

// ---------------------------------------------------------------- the radio
static char queue[4][96];
static int nq;
static float callT, quiet;
static void say(const char *f, ...)
{
    if (nq == 4 || !optRadio) return;
    va_list v;
    va_start(v, f);
    vsnprintf(queue[nq++], sizeof queue[0], f, v);
    va_end(v);
}
void trafficSay(const char *s) { say("%s", s); }
const char *radioText(void) { return nq && quiet <= 0 && optRadio ? queue[0] : NULL; }
static void radioStep(float dt)
{
    if (!nq) { quiet = 0.5f; return; }
    if (quiet > 0) {
        if ((quiet -= dt) > 0) return;
        audioPlayAt(SND_RADIO, 46, 100, 64);
        callT = 2.0f + strlen(queue[0]) * 0.045f;
    }
    if ((callT -= dt) > 0) return;
    memmove(queue[0], queue[1], sizeof queue - sizeof queue[0]);
    nq--;
    quiet = 0.5f;
}

static struct { const Airfield *field; bool called, final, hello; float wait; } me;       // the player's own calls
static void wind(char *b, int n)
{
    int d = (int)(wx.dir * DEG / 10 + 0.5f) * 10 % 360;
    if (wx.w->windKt < 4) snprintf(b, n, "wind calm"); else snprintf(b, n, "wind %03d at %d", d ? d : 360, wx.w->windKt);
}
static bool answers(const Airfield *a) { return a->code[0] == 'E' && a->code[1] == 'G'; }       // farm strips have nobody listening

// the aircraft the player should follow: on final, base or the runway while the player is coming in
static const Plane *ahead(void)
{
    if (nearField != airfields) return NULL;
    for (int i = 0; i < MAXPLANE; i++) if (plane[i].on && !plane[i].kind && plane[i].t > tFinal - 25 && plane[i].t < tTouch + 6 && !plane[i].over) return &plane[i];
    return NULL;
}

static void myCalls(float dt)
{
    static const char *const pt[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    char w[24];
    const Airfield *a = nearField;
    if (!a || fl.crash) return;
    if (a != me.field) { me.field = a; me.called = me.final = false; }
    if (nearDist > 10500) me.called = false;
    wind(w, sizeof w);
    if (!me.hello && !g_started) {                          // on the ground, ready to go
        if ((me.wait += dt) < 1.5f) return;
        me.hello = me.called = true;
        if (!answers(a) || fl.ac->glider) return;
        const Runway *r = &a->rw[setup.end >> 1];
        say("*%s:* " ME ", runway %02d, %s. Take off when ready.", a->name, setup.end & 1 ? r->hi : r->lo, w);
        return;
    }
    if (!g_started || fl.onGround || !answers(a)) return;
    if (!me.called && nearDist < 7400 && nearDist > 2500 && setup.mission != M_FINAL && setup.mission != M_ENGINE) {
        me.called = true;
        int e = coachRunway(a);
        const Runway *r = &a->rw[e >> 1];
        int miles = (int)(nearDist / 1852 + 0.5f);
        say("*You:* %s, " ME " is %d mile%s %s of you.", a->name, miles, miles == 1 ? "" : "s", pt[(int)(fAtan2((float)fl.x - a->x, a->z - (float)fl.z) * (8 / 6.2831853f) + 8.5f) & 7]);
        say("*%s:* " ME ", runway %02d, %s. Call final.", a->name, e & 1 ? r->hi : r->lo, w);
    }
    int e;
    float d;
    bool in = coachFinal(&e, &d);
    if (in && !me.final && d < 3300 && d > 500) {
        const Runway *r = &a->rw[e >> 1];
        const Plane *q = ahead();
        me.final = true;
        say("*You:* " ME ", final %02d.", e & 1 ? r->hi : r->lo);
        if (q) say("*%s:* " ME ", number two, behind the %s.", a->name, kindOf[q->type]);
        else say("*%s:* " ME ", land when ready, %s.", a->name, w);
    }
    if (me.final && !in && fl.agl > 150 && fl.vs > 0) me.final = false;     // gone round
}

void trafficHoop(int n)
{
    if (n != 3) return;
    const Plane *q = ahead();
    say("*You:* " ME ", downwind.");
    if (q) say("*Shobdon:* " ME ", number two, behind the %s.", kindOf[q->type]);
    else say("*Shobdon:* " ME ", number one. Call final.");
}

void trafficMayday(void)
{
    const Airfield *a = nearField;
    if (combatOn() || mpOn || !a || !answers(a) || nearDist > 18000) return;
    char w[24];
    nq = 0; quiet = 1.5f;                                   // everybody else falls silent
    say("*You:* Mayday, Mayday, Mayday. " ME ", engine failure.");
    wind(w, sizeof w);
    say("*%s:* " ME ", Mayday. Any runway, %s.", a->name, w);
    me.field = a;
    me.called = me.final = true;                            // and there is nothing more to ask
}

// ---------------------------------------------------------------- flying
void trafficStart(void)
{
    memset(plane, 0, sizeof plane);
    memset(&me, 0, sizeof me);
    nq = 0; quiet = 0.5f;
    if (raceOn()) { raceStart(); return; }
    if (combatOn() || mpOn) return;                         // (every console would have others)
    const Runway *r = &airfields[0].rw[0];
    int end = (r->bx - r->ax) * wx.vx + (r->bz - r->az) * wx.vz > 0;        // into the wind ...
    if (wx.w->windKt < 4) end = 1;
    if (!setup.field && setup.end < 2) end = setup.end;     // ... or whichever way the player goes
    if (end != madeFor) makeCircuit(end);
    static const u8 who[NUM_AIRCRAFT][2] = {{1, 4}, {2, 0}, {1, 4}, {1, 0}, {1, 2}, {2, 4}, {4, 1}, {2, 1}, {2, 1}, {2, 1}, {2, 1}, {4, 1}, {1, 2}, {4, 1}, {4, 1}};        // not the same as ours
    int n = sky->night == 2 && !wx.w->vis ? 1 : wx.w->vis && wx.w->vis < 6000 ? 1 : 2;       // few people fly at night or in bad weather
    for (int i = 0; i < n; i++) {
        Plane *p = &plane[i];
        p->on = true;
        p->type = who[setup.ac][i];
        p->t = nrec * (i ? 0.58f : 0.20f);                  // one has just left, the other has yet to come round
        snprintf(p->name, sizeof p->name, "%s %s", kindOf[p->type], reg[p->type]);
    }
    Plane *p = &plane[2];
    float s;
    if (wx.w->thermal > 2 && sky->night < 1 && cloudNear(airfields[0].x + 600, airfields[0].z - 900, &p->cx, &p->cz, &s)) {
        p->on = true; p->kind = 2; p->type = 3;             // a glider shows where the rising air is
        p->cx -= wx.driftX; p->cz -= wx.driftZ;
        strcpy(p->name, "Glider");
    } else if (!wx.base && !wx.w->vis) {
        p->on = true; p->kind = 1; p->type = setup.ac == 5 ? 2 : 5;
        p->t = 150;
        snprintf(p->name, sizeof p->name, "%s %s", kindOf[p->type], reg[p->type]);
    }
}

static bool runwayTaken(const Plane *p)                     // by the player, standing on it or about to land in front of p
{
    float dx = (float)fl.x - ox, dz = (float)fl.z - oz, t = dx * ux + dz * uz, s = fabsf(dx * uz - dz * ux), mine = (p->x - ox) * ux + (p->z - oz) * uz;
    return s < 45 + (t < 0 ? -t * 0.08f : 0) && t < rwLen + 30 && t > mine && fl.agl < (t < -100 ? 90 : 30);
}

void trafficStep(float dt)
{
    if (combatOn()) return;
    if (raceOn()) { radioStep(dt); return; }                // (game.c moves the racers)
    float far = fabsf((float)fl.x - airfields[0].x) + fabsf((float)fl.z - airfields[0].z);
    bool hear = far < 16000;
    for (int i = 0; i < MAXPLANE; i++) {
        Plane *p = &plane[i];
        if (!p->on) continue;
        float was = p->t, gear = -aircraft[p->type].gear[1].z;
        p->t += dt;
        if (p->kind == 0) {
            if (p->t >= nrec) { p->t -= nrec; was -= nrec; }
            int k = (int)p->t;
            float q = p->t - k;
            const Rec *a = &rec[k], *b = &rec[k + 1];
            p->x = ox + (a->x + (b->x - a->x) * q) * 0.25f; p->z = oz + (a->z + (b->z - a->z) * q) * 0.25f;
            p->y = (a->y + (b->y - a->y) * q) * (1 / 16.0f) + gear;
            p->hdg = (a->hdg + (s16)(b->hdg - a->hdg) * q) * (3.1415927f / 32768);
            p->bank = (a->bank + (b->bank - a->bank) * q) * (0.5f / DEG); p->pit = (a->pit + (b->pit - a->pit) * q) * (0.5f / DEG);
            if (hear && was < tDown && p->t >= tDown) say("*%s:* Downwind, touch and go.", p->name);
            if (hear && was < tFinal && p->t >= tFinal) say("*%s:* Final %02d.", p->name, madeFor ? airfields[0].rw[0].hi : airfields[0].rw[0].lo);
            if (!p->over && p->t > tTouch - 30 && p->t < tTouch + 3 && runwayTaken(p)) {
                p->over = p->y + 0.1f;
                if (hear) say("*%s:* Runway is taken, going round again.", p->name);
            }
            if (p->over) {
                if (p->over < airfields[0].p0 + 300) p->over += 3.0f * dt;
                if (p->y >= p->over && (p->t > tLift + 5 && p->t < tFinal)) p->over = 0;
                else if (p->y < p->over) { p->y = p->over; p->pit = 0.10f; }
            }
        } else if (p->kind == 1) {                          // north-west to south-east and back; it turns where nobody sees it
            float d = p->t * 52, L = 26000;
            int leg = (int)(d / L);
            d = d - leg * L - L / 2;
            float h = leg & 1 ? 5.4f : 5.4f - 3.1415927f;
            p->x = airfields[0].x + 700 + fSin(h) * d; p->z = airfields[0].z - fCos(h) * d;
            p->y = 1010; p->hdg = wrap(h); p->bank = 0.02f * fSin(p->t * 0.7f); p->pit = 0.01f;
            if (hear && (was * 52 - leg * L - L / 2) < -5000 && d >= -5000) say("*%s:* 3300 ft, passing over from the %s.", p->name, leg & 1 ? "south-east" : "north-west");
        } else {
            float a = p->t * 0.21f, R = 125;
            p->x = p->cx + wx.driftX + fSin(a) * R; p->z = p->cz + wx.driftZ - fCos(a) * R;
            p->y = 760 + 160 * fSin(p->t * 0.012f);
            p->hdg = wrap(a + 1.5708f); p->bank = 0.55f; p->pit = -0.02f;
        }
        // keep clear of the player, and no bumping into each other by accident
        float dx = p->x - (float)fl.x, dz = p->z - (float)fl.z, dy = p->y + p->dodge - (float)fl.y, d2 = dx * dx + dz * dz, want = 0;
        bool flies = p->kind || p->over || (p->t > tLift + 8 && p->t < tTouch - 12);
        if (flies && !fl.onGround && d2 < 280.0f * 280.0f && fabsf(dy) < 55) want = dy > -8 || p->y < airfields[0].p0 + 200 ? 60 : -45;
        p->dodge += CLAMP(want - p->dodge, -6 * dt, 6 * dt);
        p->y += p->dodge;
        dy = p->y - (float)fl.y;
        float R = (aircraft[p->type].span + fl.ac->span) * 0.36f;
        if (d2 + dy * dy * 4 < R * R && !fl.crash && (!fl.onGround || fl.v.x * fl.v.x + fl.v.z * fl.v.z > 25)) fl.crash = CRASH_TRAFFIC;
    }
    myCalls(dt);
    radioStep(dt);
}

bool trafficBlip(int i, float *x, float *z, float *h, const char **name)
{
    *name = "Dakota";
    if (combatOn()) return !i && combatFriend(x, z, h);
    if (raceOn()) return raceBlip(i, x, z, h, name);
    if (i >= MAXPLANE) return false;
    const Plane *p = &plane[i];
    *x = p->on ? p->x : 1e9f; *z = p->z; *h = p->hdg; *name = p->kind == 2 ? p->name : reg[p->type];
    return true;
}

// ---------------------------------------------------------------- drawing
static inline void v3(int x, int y, int z) { GFX_VERTEX16 = (u16)x | (u32)y << 16; GFX_VERTEX16 = (u16)z; }

static void dot(int x, int y, int z, int s, u16 col)        // a square that faces the camera, 1/4 m units
{
    int rx = cam.r[0] * s >> 12, ry = cam.r[1] * s >> 12, rz = cam.r[2] * s >> 12, vx = cam.u[0] * s >> 12, vy = cam.u[1] * s >> 12, vz = cam.u[2] * s >> 12;
    GFX_COLOR = col;
    v3(x - rx + vx, y - ry + vy, z - rz + vz); v3(x - rx - vx, y - ry - vy, z - rz - vz);
    v3(x + rx - vx, y + ry - vy, z + rz - vz); v3(x + rx + vx, y + ry + vy, z + rz + vz);
    polyCount++;
}

void planeDraw(const Plane *p, int i)
{
    float dx = p->x - FX2F(cam.pos.x), dy = p->y - FX2F(cam.pos.y), dz = p->z - FX2F(cam.pos.z);
    float depth = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096), side = fabsf(dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096);
    float zoom = cam.fovScale * (1 / 4096.0f);
    if (depth < 1 || depth > 7000 || side * zoom > depth * 0.72f + 20) return;
    float s = fSin(p->hdg), c = fCos(p->hdg), sp = fSin(p->pit), cp = fCos(p->pit), sb = fSin(p->bank), cb = fCos(p->bank);
    fvec f = {s * cp, sp, -c * cp}, r = {c, 0, s}, u = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
    fvec R = {r.x * cb - u.x * sb, r.y * cb - u.y * sb, r.z * cb - u.z * sb}, U = {u.x * cb + r.x * sb, u.y * cb + r.y * sb, u.z * cb + r.z * sb};
    bool ghost = p->kind == 4;                              // the player's own aircraft, some other day: not all there
    float g = planeY(p->x, p->z), high = p->y - g;
    int model = p->type >= AC_CITATION ? AC_CITATION - 1 - p->type : p->type == AC_SPITFIRE && high > 25 ? 7 : p->type;       // (7: with its wheels up; -1 and down: from the hangar)
    if (depth < 2600 * zoom && (!ghost || depth > 12)) foeDraw(model, p->x, p->y, p->z, R, U, f, depth < 600 * zoom && p->type != 3, ghost ? 11 : 31);
    MATRIX_PUSH = 0;
    MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64);     // 1/4 m units
    GFX_TEX_FORMAT = 0;
    #define AT(v, w) (int)((dx + f.x * (v) + R.x * (w)) * 4), (int)((dy + f.y * (v) + R.y * (w)) * 4), (int)((dz + f.z * (v) + R.z * (w)) * 4)
    int px = (int)(depth * (4 / 183.0f) * 16 / zoom);   // a pixel at that distance, 1/16 units
    bool flash = p->type != 3 && !ghost && ((g_vblanks + i * 23) & 63) < 4;       // the strobe catches the eye long before the aircraft does
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25) | BIT(13));
    GFX_BEGIN = GL_QUADS;
    if (depth > 800 * zoom) dot(AT(0, 0), 1 + (px * 13 >> 8), flash ? RGB15(31, 31, 31) : mulColour(objTint, p->type == 3 || ghost ? RGB15(24, 24, 25) : RGB15(8, 9, 10)));
    else if (flash) dot(AT(0, 0), 2 + (px * 20 >> 8), RGB15(31, 31, 31));
    if (sky->night && p->type != 3 && !ghost) {                   // red on its left, green on its right, white behind; and a landing light
        float half = aircraft[p->type].span * 0.5f;
        int l = 1 + (px * 12 >> 8);
        dot(AT(0, -half), l, RGB15(31, 3, 3)); dot(AT(0, half), l, RGB15(3, 31, 6)); dot(AT(-3, 0), l, RGB15(31, 31, 29));
        if (!p->kind && p->t > tFinal - 40 && f.x * dx + f.z * dz < 0) dot(AT(2, 0), l + (px * 8 >> 8), RGB15(31, 31, 24));
    }
    bool level = p->kind == 3 ? fabsf(p->x) < 600 && fabsf(p->z) < 200 : !p->kind && fabsf((p->x - ox) * uz - (p->z - oz) * ux) < 40;
    if (level && high < 45 && depth < 700 * zoom) {         // its shadow on the runway
        float w = aircraft[p->type].span * 0.5f, k = aircraft[p->type].chord * 0.5f;
        const float q[2][4][2] = {{{-w, k}, {-w, -k}, {w, -k}, {w, k}}, {{-0.45f, 2.4f}, {-0.45f, -4.4f}, {0.45f, -4.4f}, {0.45f, 2.4f}}};
        float gy = (g + 0.25f + high * 0.004f) - FX2F(cam.pos.y);
        glPolyFmt(POLY_ALPHA(wx.base ? 6 : 12 - (int)(high * 0.2f)) | POLY_CULL_NONE | POLY_ID(30));
        GFX_COLOR = RGB15(2, 3, 2);
        GFX_BEGIN = GL_QUADS;
        for (int j = 0; j < 2; j++) for (int e = 0; e < 4; e++)
            v3((int)((dx + c * q[j][e][0] + s * q[j][e][1]) * 4), (int)(gy * 4), (int)((dz + s * q[j][e][0] - c * q[j][e][1]) * 4));
        polyCount += 2;
    }
    MATRIX_POP = 1;
}

void trafficDraw(void)
{
    if (raceOn()) raceDraw();
    else if (!combatOn()) for (int i = 0; i < MAXPLANE; i++) if (plane[i].on) planeDraw(&plane[i], i);
}
