// Other aircraft, and the radio.  Each has a simple autopilot: it flies circuits at the airfield nearest to the player, or goes from one airfield
// to another, lands there, taxis back beside the runway and leaves again for somewhere else.  They decide eight times a second, and those far away
// move as seldom.  One that is out of sight for good turns up elsewhere, as another flight that will come past the player.
#include <math.h>
#include <stdarg.h>
#include <nds/cothread.h>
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

static float wrap(float a) { while (a > 3.1415927f) a -= 6.2831853f; while (a < -3.1415927f) a += 6.2831853f; return a; }
static float planeY(const Airfield *a, float x, float z) { return a->p0 + a->p1 * (x - a->x) + a->p2 * (z - a->z); }
float trafficGround(float x, float z) { return planeY(airfields, x, z); }
void *trafficRoom(int bytes) { return memset(combatRoom(), 0, bytes); }

// ---------------------------------------------------------------- who is flying
typedef struct {                                            // the runway it uses, seen from the end it lands on: t metres along it, c to the right of it
    const Airfield *a;
    const Runway *r;
    float ox, oz, ux, uz, len, hdg, lane;                   // lane: where they taxi back
    u8 end;
    s8 round;                                               // the side of the circuit, 1 = right
} Strip;
enum { HOLD, LINEUP, ROLL, CLIMB, CRUISE, CIRCUIT, FINAL, DOWN, VACATE, TAXI };      // in the order of a flight
typedef struct {
    Plane p;
    Strip s;
    u8 phase, wp, laps, to;                                 // wp: next gate of the circuit; laps: landings still to come here, all but the last a touch and go; to: airfield it makes for
    bool said;
    float v, y, level;                                      // speed; height without the dodging; cruising height
    float speed, turn, vs, pitch;                           // what the autopilot asks for.  turn: the bank, or on the ground the heading
    float timer, owed;                                      // owed: time it has not moved for yet
} Pilot;
#define NPILOT 5                                            // two for the circuit, three on their way somewhere
static Pilot pilot[NPILOT];
static Plane soar;                                          // a glider under a cloud
static int home;                                            // the airfield where things happen
static bool unseen;                                         // nobody is watching: they can appear anywhere
static u32 rnd(void) { static u32 h; h = (h + g_vblanks) * 1664525u + 1013904223u; return h >> 12; }
const char *const kindOf[NUM_AIRCRAFT] = {"C42", "Cessna", "Piper", "Glider", "Chipmunk", "Pitts", "Spitfire", "Citation", "146", "Airbus", "Jumbo", "Typhoon", "Diamond", "Mustang", "Mosquito"};
static const char reg[][5] = {"G-LW", "G-AV", "G-CF", "G-BC", "G-ZZ"};      // [NPILOT]
#define ME MY_REG
static const char *const point[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};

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
    for (int i = 0; i < NPILOT; i++) {
        const Pilot *q = &pilot[i];
        if (q->p.on && q->s.a == nearField && (q->phase == FINAL || q->phase == DOWN || (q->phase == CIRCUIT && q->wp > 3))) return &q->p;
    }
    return NULL;
}

static void myCalls(float dt)
{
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
        say("*You:* %s, " ME " is %d mile%s %s of you.", a->name, miles, miles == 1 ? "" : "s", point[(int)(fAtan2((float)fl.x - a->x, a->z - (float)fl.z) * (8 / 6.2831853f) + 8.5f) & 7]);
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

// ---------------------------------------------------------------- runways and circuits
static void along(const Strip *s, float x, float z, float *t, float *c) { x -= s->ox; z -= s->oz; *t = x * s->ux + z * s->uz; *c = z * s->ux - x * s->uz; }
static bool big(const Plane *p) { return p->type >= AC_CITATION; }
static float slow(const Plane *p) { return big(p) ? aircraft[p->type].vapp : 31; }     // (the light ones all fly alike, and keep their distance)
static float gearOf(const Plane *p) { return -aircraft[p->type].gear[1].z; }

static void stripFor(Strip *s, int f, int ac)               // the same way as the player, if there is a runway like that for it
{
    const Airfield *a = &airfields[f];
    int pe = coachRunway(a);
    float ph = runwayHeading(&a->rw[pe >> 1]) + (pe & 1 ? 3.1415927f : 0), best = -1e9f, t, c, l, r;
    s->a = a;
    for (int e = 0; e < a->nrw * 2; e++) {
        const Runway *w = &a->rw[e >> 1];
        float k = e & 1 ? -1 : 1, dx = (w->bx - w->ax) * k, dz = (w->bz - w->az) * k, L = fSqrt(dx * dx + dz * dz), h = fAtan2(dx, -dz);
        float good = L * 0.25f + 300 * fCos(h - ph) - (w->grass ? 200 : 0) - (gameLong(ac, w) ? 0 : 5000);
        if (good <= best) continue;
        best = good;
        s->r = w; s->end = e; s->len = L; s->hdg = wrap(h);
        s->ux = dx / L; s->uz = dz / L;
        s->ox = e & 1 ? w->bx : w->ax; s->oz = e & 1 ? w->bz : w->az;
    }
    fvec at;
    c = 1;
    if (airfieldHangars(a, &at, 1)) along(s, at.x, at.z, &t, &c);
    s->lane = (s->r->width10 * 0.05f + 9 + aircraft[ac].span * 0.5f) * (c < 0 ? -1 : 1);
    #define SIDE(k) groundHeight(s->ox + s->ux * s->len * 0.5f - s->uz * (k), s->oz + s->uz * s->len * 0.5f + s->ux * (k), NULL)
    r = SIDE(1900) + SIDE(1000); l = SIDE(-1900) + SIDE(-1000);
    s->round = f ? r < l - 60 ? 1 : -1 : s->end & 1 ? -1 : 1;       // over the lower ground; at Shobdon always south of the runway
}

static void gateAt(const Pilot *q, int k, float *x, float *z, float *y)
{
    static const s16 leg[NUM_CIRCUIT][3] = {{900, 0, 420}, {1100, 1100, 850}, {0, 1900, 1000}, {-1100, 1900, 1000}, {-2100, 950, 750}, {-1900, 0, 330}};      // beyond the end, to the side, ft
    const Strip *s = &q->s;
    float m = big(&q->p) ? 2.6f : 1, ft = leg[k][2] * m;
    if (s->a == airfields && s->end < 2) {                  // the real one; runway 08 has it the other way round
        const Gate *g = &circuit[s->end ? k : NUM_CIRCUIT - 1 - k];
        *x = g->x; *z = g->z;
    } else {
        float t = leg[k][0] * m + (k < 2 ? s->len : k == 2 ? s->len * 0.5f : 0), c = leg[k][1] * m * s->round;
        *x = s->ox + s->ux * t - s->uz * c; *z = s->oz + s->uz * t + s->ux * c;
    }
    *y = s->a->p0 + (ft > 1800 ? 1800 : ft) * 0.3048f;
    if (wx.base && *y > wx.base - 60) *y = wx.base - 60;
}

// Is there somebody in the way of a landing (go = false) or a take-off?
static bool taken(const Pilot *q, bool go)
{
    const Strip *s = &q->s;
    float t, c, mt;
    along(s, q->p.x, q->p.z, &mt, &c);
    if (s->a == nearField) {
        if (fl.dead && !fl.onGround) return true;           // Mayday: the runway is kept clear
        along(s, (float)fl.x, (float)fl.z, &t, &c);
        c = fabsf(c);
        if (go ? t > -3000 && t < s->len + 30 && c < 45 + (t < 0 ? -t * 0.15f : 0) && fl.agl < (t < 0 ? 70 - t * 0.12f : 30)
               : t > mt && t < s->len + 30 && c < 45 + (t < 0 ? -t * 0.08f : 0) && fl.agl < (t < -100 ? 90 : 30)) return true;
    }
    for (int i = 0; i < NPILOT; i++) {
        const Pilot *o = &pilot[i];
        if (o == q || !o->p.on || o->s.a != s->a) continue;
        along(s, o->p.x, o->p.z, &t, &c);
        if (o->phase == LINEUP || o->phase == ROLL || o->phase == DOWN || (o->phase == VACATE && fabsf(c) < fabsf(s->lane) - 9)) return true;
        if (go && (o->phase == FINAL || (o->phase == CIRCUIT && o->wp == NUM_CIRCUIT - 1))) return true;
    }
    return false;
}

static bool blocked(const Pilot *q)                         // taxiing: somebody right in front
{
    const Plane *p = &q->p;
    float s = fSin(p->hdg), c = fCos(p->hdg);
    for (int i = -1; i < (q->phase == LINEUP ? 0 : NPILOT); i++) {      // (the others wait for whoever lines up)
        const Pilot *o = &pilot[i < 0 ? 0 : i];
        if (i < 0 ? !fl.onGround : o == q || !o->p.on || o->phase == CRUISE) continue;
        float dx = (i < 0 ? (float)fl.x : o->p.x) - p->x, dz = (i < 0 ? (float)fl.z : o->p.z) - p->z, f = dx * s - dz * c, w = fabsf(dx * c + dz * s);
        float room = (aircraft[p->type].span + (i < 0 ? fl.ac : &aircraft[o->p.type])->span) * 0.5f;
        if (f > 0 && f < room + 12 && w < room && (i < 0 || o < q || fCos(o->p.hdg - p->hdg) > -0.5f)) return true;     // (nose to nose, one of them goes on)
    }
    return false;
}

// ---------------------------------------------------------------- where to
static bool lit(int f) { bool y = sky->night != 2; for (int i = 0; i < airfields[f].nrw; i++) y |= !airfields[f].rw[i].grass; return y; }      // grass has no lights
static bool suits(const Plane *p, int f) { return gameFits(p->type, f) && lit(f); }
static int pick(const Plane *p) { int f = rnd() % numAirfields; for (int n = 0; n < numAirfields && !suits(p, f); n++) f = (f + 1) % numAirfields; return f; }       // any that suits it

static float levelFor(const Plane *p, int a, int b)         // clear of the hills on the way, and of the clouds; 0: not today
{
    const Airfield *A = &airfields[a], *B = &airfields[b];
    float top = A->p0 > B->p0 ? A->p0 : B->p0, most = wx.base ? wx.base - 90 : 1e9f;
    for (int i = 1; i < 20; i++) { float g = groundHeight(A->x + (B->x - A->x) * i * 0.05f, A->z + (B->z - A->z) * i * 0.05f, NULL); if (g > top) top = g; }
    if (top + 170 > most) return 0;
    top += 330 + (rnd() & 3) * 60 + (big(p) ? 600 : 0);
    return top < most ? top : most;
}

static void next(Pilot *q, int here)                        // on the ground: what now?
{
    q->timer = 15 + (rnd() & 31);
    q->to = here; q->laps = 0; q->level = 0;
    if (q < &pilot[2] && !big(&q->p)) {                     // circuits, wherever the player is
        if (here == home) { q->laps = 2 + rnd() % 3; return; }
        if (suits(&q->p, home)) q->to = home, q->level = levelFor(&q->p, here, home);
    }
    for (int k = 0; k < 6 && q->level <= 0; k++) {
        int f = pick(&q->p);
        if (f != here && suits(&q->p, f)) q->to = f, q->level = levelFor(&q->p, here, f);
    }
    if (q->level <= 0) q->to = here, q->laps = 1;           // nowhere to go in this weather: once round
}

static u8 jetWanted, jetHere;                               // the airliner's model comes from the card, while everybody flies on
static volatile bool jetBusy;
static void jetFetch(void) { if (craftHold(0, jetWanted)) jetHere = jetWanted; jetBusy = false; }

static bool dress(int i)                                    // an aircraft like none of the others
{
    Plane *p = &pilot[i].p;
    if (!i && gameFits(AC_A320, home)) {
        if (!jetWanted) { jetWanted = rnd() & 1 ? AC_A320 : AC_146; if (jetWanted == setup.ac) jetWanted ^= AC_A320 ^ AC_146; }
        if (unseen) jetFetch();
        else if (jetHere != jetWanted) { if (!jetBusy) { jetBusy = true; if (!worldErrand(jetFetch)) jetBusy = false; } return false; }      // (it can come next time)
        if (jetHere != jetWanted) return false;
        p->type = jetHere;
    } else {
        static const u8 kinds[6] = {AC_C42, AC_CESSNA, AC_WARRIOR, AC_CHIPMUNK, AC_PITTS, AC_SPITFIRE};
        for (int k = rnd() % 6, n = 0; ; k = (k + 1) % 6, n++) {
            bool used = kinds[k] == setup.ac || (kinds[k] == AC_SPITFIRE && (i < 2 || rnd() & 3));      // (a rare sight)
            for (int j = 0; j < NPILOT && n < 6; j++) used |= j != i && pilot[j].p.on && pilot[j].p.type == kinds[k];
            if (!used) { p->type = kinds[k]; break; }
        }
    }
    snprintf(p->name, sizeof p->name, "%s %s", kindOf[p->type], reg[i]);
    return true;
}

static float away(float x, float z) { x -= (float)fl.x; z -= (float)fl.z; return fSqrt(x * x + z * z); }

static bool park(Pilot *q, int f)                           // beside the runway, ready to go; false: the player would see it appear
{
    Plane *p = &q->p;
    stripFor(&q->s, f, p->type);
    const Strip *s = &q->s;
    float t = 60, x, c;
    for (int i = 0; i < NPILOT; i++) {                      // the first free place
        const Pilot *o = &pilot[i];
        if (o == q || !o->p.on || o->s.a != s->a || (o->phase >= CLIMB && o->phase <= FINAL)) continue;
        along(s, o->p.x, o->p.z, &x, &c);
        if (x > t - 45 && x < t + 45 && c * s->lane > 0) t += 45, i = -1;
    }
    p->x = s->ox + s->ux * t - s->uz * s->lane; p->z = s->oz + s->uz * t + s->ux * s->lane;
    p->hdg = q->turn = wrap(s->hdg + 3.1415927f);
    q->phase = HOLD; q->v = q->speed = 0;
    q->y = planeY(s->a, p->x, p->z) + gearOf(p);
    next(q, f);
    float far = away(p->x, p->z);
    return unseen || (far > 2500 && far < 13500);
}

static bool trip(Pilot *q, int i)                           // a flight that comes past the player
{
    Plane *p = &q->p;
    for (int k = unseen ? 0 : 8; k < 10; k++) {             // (in flight it has all the time in the world)
        int a = pick(p), b = pick(p);
        if (unseen && i == 2) a = home;                     // to begin with, one is about to leave and one on its way here
        else if (unseen && i == 3) b = home;
        else if (big(p) || (rnd() & 1)) { if (rnd() & 1) a = home; else b = home; }
        if (a == b || !suits(p, a) || !suits(p, b)) continue;
        const Airfield *A = &airfields[a], *B = &airfields[b];
        float dx = B->x - A->x, dz = B->z - A->z, D = fSqrt(dx * dx + dz * dz), R = unseen ? 8000 : 11000;
        dx /= D; dz /= D;
        float px = (float)fl.x - A->x, pz = (float)fl.z - A->z, t = px * dx + pz * dz, off = fabsf(px * dz - pz * dx);
        if (off > (a == home || b == home ? 9000 : 5000)) continue;
        t -= fSqrt(R * R - off * off);
        if (unseen && i == 2) t = 0;
        if (t > D - 4000 || (unseen && i != 2 && t < 1500)) continue;      // (one that waits beside the runway is enough to draw)
        float level = levelFor(p, a, b);
        k += 4;                                             // (that takes a while)
        if (level <= 0) continue;
        if (t < 1500) { if (!park(q, a)) continue; q->laps = 0; if (unseen) q->timer = 10; }
        else {
            stripFor(&q->s, b, p->type);
            q->phase = CRUISE; q->laps = 1;
            p->x = A->x + dx * t; p->z = A->z + dz * t; p->hdg = fAtan2(dx, -dz);
            q->v = q->speed = aircraft[p->type].vcruise * 0.9f; q->y = level;
        }
        q->to = b; q->level = level;
        return true;
    }
    return false;
}

static bool behind(const Pilot *q);
static void place(int i)                                    // somewhere the player does not see it come from
{
    Pilot *q = &pilot[i];
    Plane *p = &q->p;
    float far = away(airfields[home].x, airfields[home].z);
    bool poor = wx.w->vis && wx.w->vis < 6000, night = sky->night == 2;
    if ((i == 1 && (poor || (night && wx.w->vis))) || (i > 1 && poor) || (i == 4 && night)) return;       // few people fly at night or in bad weather
    if (i < 2 && !lit(home)) return;
    memset(q, 0, sizeof *q);
    if (!dress(i)) return;
    if (i > 1 || big(p)) { p->on = trip(q, i); p->y = q->y; return; }
    if (!unseen && (far < 8000 || far > 13000)) { p->on = park(q, home); p->y = q->y; return; }
    p->on = true;
    stripFor(&q->s, home, p->type);
    q->to = home; q->laps = 2 + rnd() % 3;
    int k = unseen ? i ? 3 : 1 : 1 + rnd() % 4;             // somewhere in the circuit; to begin with, one has just left and the other has yet to come round
    float x, z, y, x1, z1, y1;
    gateAt(q, k - 1, &x, &z, &y); gateAt(q, k, &x1, &z1, &y1);
    p->x = (x + x1) * 0.5f; p->z = (z + z1) * 0.5f; q->y = (y + y1) * 0.5f;
    p->hdg = fAtan2(x1 - x, z - z1);
    q->phase = CIRCUIT; q->wp = k; q->turn = 0;
    q->v = q->speed = 36;
    p->y = q->y;
    if (behind(q)) p->on = false;                           // no room there just now
}

// ---------------------------------------------------------------- flying
static void call(const Pilot *q, const char *f, ...)        // on the radio, if the player can hear it
{
    char b[72];
    if (q->s.a != nearField || nearDist > 12000 || !answers(q->s.a) || nq > 1) return;
    va_list v;
    va_start(v, f);
    vsnprintf(b, sizeof b, f, v);
    va_end(v);
    say("*%s:* %s", q->p.name, b);
}
static int number(const Strip *s) { return s->end & 1 ? s->r->hi : s->r->lo; }

static float steer(Pilot *q, float x, float z)              // bank towards that point; how far it is
{
    float dx = x - q->p.x, dz = z - q->p.z;
    q->turn = CLAMP(wrap(fAtan2(dx, -dz) - q->p.hdg) * 1.6f, -0.45f, 0.45f);
    return fSqrt(dx * dx + dz * dz);
}
static void rise(Pilot *q, float h, float clear)            // up or down to that height, but over any hill in front
{
    const Plane *p = &q->p;
    float b = slow(p), g = groundHeight(p->x, p->z, NULL), n = groundHeight(p->x + fSin(p->hdg) * q->v * 14, p->z - fCos(p->hdg) * q->v * 14, NULL);
    if ((q->phase == CRUISE || q->wp) && q->y < g + 15) q->y = g + 15;
    if (n > g) g = n;
    if (h < g + clear) h = g + clear;
    q->vs = CLAMP((h - q->y) * 0.12f, b * -0.09f, b * 0.106f);
    q->pitch = q->vs / b + 0.02f;
}
static void turnFinal(Pilot *q) { q->phase = FINAL; call(q, "Final %02d.", number(&q->s)); }

static int joins(const Pilot *q)                            // the gate where it joins the circuit: downwind, or straight in if it lies that way
{
    float t, c, m = big(&q->p) ? 2.6f : 1;
    along(&q->s, q->p.x, q->p.z, &t, &c);
    return t > -800 * m ? 2 : c * q->s.round > 900 * m ? 4 : 5;
}
static float toGo(const Pilot *q)                           // how far it still has to fly before it lands
{
    float x = q->p.x, z = q->p.z, gx, gz, y, d = 0;
    for (int k = q->phase == FINAL ? NUM_CIRCUIT : q->phase == CRUISE ? joins(q) : q->wp; k < NUM_CIRCUIT; k++, x = gx, z = gz) {
        gateAt(q, k, &gx, &gz, &y);
        d += fSqrt((gx - x) * (gx - x) + (gz - z) * (gz - z));
    }
    along(&q->s, x, z, &gx, &gz);
    return d - gx;
}
static bool behind(const Pilot *q)                          // too close to somebody who lands first?
{
    float mine = toGo(q);
    for (int i = 0; i < NPILOT; i++) {
        const Pilot *o = &pilot[i];
        if (o == q || !o->p.on || o->s.a != q->s.a || o->phase < CRUISE || o->phase > FINAL) continue;
        float dx = o->p.x - q->p.x, dz = o->p.z - q->p.z;
        if (dx * dx + dz * dz > 800.0f * 800.0f || fabsf(o->y - q->y) > 120) continue;
        float his = toGo(o);
        if (his < mine || (his == mine && o < q)) return true;
    }
    return false;
}

static void think(Pilot *q)                                 // what to do for the next eighth of a second
{
    Plane *p = &q->p;
    Strip *s = &q->s;
    const float b = slow(p), m = big(p) ? 2.6f : 1, near = q->v * q->v * 0.25f > 330 ? q->v * q->v * 0.25f : 330;
    float t, c, x, z, y, d;
    for (int was = -1; was != q->phase; ) {                 // (once more if that is something new)
        was = q->phase;
        along(s, p->x, p->z, &t, &c);
        switch (q->phase) {
        case HOLD:
            q->speed = 0;
            if (q->timer > 0 || taken(q, true)) break;
            q->phase = LINEUP;
            if (q->laps) call(q, "Lining up %02d, for the circuit.", number(s));
            else call(q, "Lining up %02d, for %s.", number(s), airfields[q->to].name);
            break;
        case LINEUP:
            q->speed = blocked(q) ? 0 : 6;
            q->turn = s->hdg + fAtan2(-c, 12);
            if (fabsf(c) < 1.5f && fabsf(wrap(p->hdg - s->hdg)) < 0.08f) q->phase = ROLL;
            break;
        case ROLL:
            q->speed = b * 1.2f; q->turn = s->hdg - c * 0.02f; q->pitch = 0;
            if (q->v > b * 0.93f) q->phase = q->laps ? CIRCUIT : CLIMB, q->wp = 0;
            break;
        case CLIMB:                                         // straight ahead, and then on course
            q->speed = b * 1.16f; q->vs = b * 0.106f; q->pitch = 0.126f;
            q->turn = CLAMP(wrap(s->hdg - p->hdg) * 1.6f, -0.45f, 0.45f);
            if (q->y < s->a->p0 + (big(p) ? 260 : 150)) break;
            stripFor(s, q->to, p->type);
            q->phase = CRUISE; q->laps = 1; q->said = false;
            break;
        case CRUISE: {
            int k = joins(q);
            gateAt(q, k, &x, &z, &y);
            d = steer(q, x, z);
            if (d > 500 * m) y += (d - 500 * m) * 0.06f;
            rise(q, y < q->level ? y : q->level, 150);
            q->speed = d < 1200 * m + q->v * q->v * 0.45f ? b * (k == 2 ? 1.35f : 1.1f) : aircraft[p->type].vcruise * 0.9f;
            if (!q->said && d < 7500) {
                float ax = p->x - s->a->x, az = p->z - s->a->z;
                int miles = (int)(fSqrt(ax * ax + az * az) / 1852 + 0.5f);
                q->said = true;
                call(q, "%d mile%s %s, to land.", miles, miles == 1 ? "" : "s", point[(int)(fAtan2(ax, -az) * (8 / 6.2831853f) + 8.5f) & 7]);
            }
            if (d < near) { if (k == 5) turnFinal(q); else q->phase = CIRCUIT, q->wp = k + 1; }
            break;
        }
        case CIRCUIT:
            gateAt(q, q->wp, &x, &z, &y);
            d = steer(q, x, z);
            rise(q, y, 60);
            q->speed = b * (q->wp == 2 || q->wp == 3 ? 1.35f : 1.16f);
            if (d > near) break;
            if (++q->wp == 3) call(q, q->laps > 1 ? "Downwind, touch and go." : "Downwind, to land.");
            if (q->wp == NUM_CIRCUIT) turnFinal(q);
            break;
        case FINAL: {
            float g = planeY(s->a, p->x, p->z) + gearOf(p), h = q->y - g;
            d = (big(p) ? 300 : 130) - t;
            q->turn = CLAMP(wrap(s->hdg - CLAMP(c / (b * 8), -0.7f, 0.7f) - p->hdg) * 1.6f, -0.45f, 0.45f);
            q->vs = CLAMP((g + (d > 0 ? d * 0.056f : 0) - q->y) * 0.6f, b * -0.116f, 0);
            q->pitch = big(p) ? 0.04f : -0.01f;
            if (h < 7) q->vs = -0.5f - h * 0.3f, q->pitch = 0.09f;
            q->speed = b * (d < 200 * m ? 0.935f : 1.03f);
            if (d > 700) { float low = groundHeight(p->x, p->z, NULL) + 12; if (q->y < low) q->y = low; }
            bool high = t > s->len * 0.3f && h > 3;
            if (!high && (t < -900 * m || t > 60 || h < 1 || !taken(q, false))) break;
            q->phase = CIRCUIT; q->wp = 0;
            call(q, high ? "Too high, going round again." : "Runway is taken, going round again.");
            break;
        }
        case DOWN:
            if (q->laps > 1 && q->v > b * 0.78f && t > s->len - 260 * m) q->laps = 1;       // too little runway left: a full stop
            q->turn = s->hdg - c * 0.02f; q->pitch = 0;
            q->speed = q->laps > 1 ? b * 0.7f : 7;
            if (q->laps > 1 && q->v < b * 0.78f) q->laps--, q->phase = ROLL;
            else if (q->v < 8) q->phase = VACATE;
            break;
        case VACATE:
            q->speed = blocked(q) ? 0 : 6;
            q->turn = s->hdg + (s->lane < 0 ? -1.1f : 1.1f);
            if (fabsf(c) > fabsf(s->lane) - 9) q->phase = TAXI;
            break;
        case TAXI:                                          // back to the start
            q->speed = blocked(q) ? 0 : t > 300 ? 11 : 6;
            q->turn = s->hdg + fAtan2(s->lane - c, -12);
            if (t < 60) q->phase = HOLD, next(q, s->a - airfields);
            break;
        }
    }
    if (q->phase >= CRUISE && q->phase <= FINAL && behind(q)) {     // keeps its distance: slower, and a little higher until final
        if (q->speed > b) q->speed = b;
        if (q->phase != FINAL && q->vs > b * -0.04f) q->vs = CLAMP(q->vs + 0.8f, 0, b * 0.106f);
    }
    if ((q->phase < CLIMB || q->phase > FINAL) && q->v < 14) q->pitch = aircraft[p->type].tailwheel ? 0.17f : 0;
}

static void move(Pilot *q, float dt)
{
    Plane *p = &q->p;
    bool air = q->phase >= CLIMB && q->phase <= FINAL;
    q->v += CLAMP(q->speed - q->v, (air ? -1.2f : -2.4f) * dt, (air ? 1.2f : 1.9f) * dt);
    if (air) {
        p->bank += CLAMP(q->turn - p->bank, -0.6f * dt, 0.6f * dt);
        p->hdg = wrap(p->hdg + 9.81f * p->bank * (1 + p->bank * p->bank * 0.33f) / q->v * dt);
        q->y += q->vs * dt;
    } else {
        p->bank -= CLAMP(p->bank, -0.2f * dt, 0.2f * dt);
        if (q->v > 0.5f) p->hdg = wrap(p->hdg + CLAMP(wrap(q->turn - p->hdg), -0.6f * dt, 0.6f * dt));
    }
    p->pit += CLAMP(q->pitch - p->pit, -0.12f * dt, 0.12f * dt);
    p->x += fSin(p->hdg) * q->v * dt; p->z -= fCos(p->hdg) * q->v * dt;
    float g = planeY(q->s.a, p->x, p->z) + gearOf(p);
    if (q->phase == FINAL && q->y <= g) q->phase = DOWN, q->turn = q->s.hdg, air = false;
    if (!air) q->y = g;
}

static void meet(Plane *p, float high, bool flies, float dt)        // high: where it would be by itself
{
    float dx = p->x - (float)fl.x, dz = p->z - (float)fl.z, dy = high + p->dodge - (float)fl.y, d2 = dx * dx + dz * dz, want = 0;
    if (flies && !fl.onGround && d2 < 280.0f * 280.0f && fabsf(dy) < 55) want = dy > -8 || high < groundHeight(p->x, p->z, NULL) + 200 ? 60 : -45;      // keeps clear of the player
    p->dodge += CLAMP(want - p->dodge, -6 * dt, 6 * dt);
    p->y = high + p->dodge;
    dy = p->y - (float)fl.y;
    float R = (aircraft[p->type].span + fl.ac->span) * 0.36f;
    if (d2 + dy * dy * 4 < R * R && !fl.crash && (!fl.onGround || fl.v.x * fl.v.x + fl.v.z * fl.v.z > 25)) fl.crash = CRASH_TRAFFIC;
}

static void glider(float dt)                                // shows where the rising air is
{
    Plane *p = &soar;
    if (dt == 0) {                                          // time for another one?
        float cx, cz, s;
        const Airfield *a = &airfields[home];
        if ((p->on && away(p->x, p->z) < 12000) || wx.w->thermal <= 2 || sky->night || !cloudNear(a->x + 600, a->z - 900, &cx, &cz, &s) || (!unseen && away(cx, cz) < 5000)) return;
        p->on = true; p->kind = 2; p->type = AC_GLIDER;
        p->cx = cx - wx.driftX; p->cz = cz - wx.driftZ;
        strcpy(p->name, "Glider");
    }
    if (!p->on) return;
    p->t += dt;
    float a = p->t * 0.21f, R = 125;
    p->x = p->cx + wx.driftX + fSin(a) * R; p->z = p->cz + wx.driftZ - fCos(a) * R;
    p->hdg = wrap(a + 1.5708f); p->bank = 0.55f; p->pit = -0.02f;
    meet(p, 760 + 160 * fSin(p->t * 0.012f), true, dt);
}

void trafficEnd(void)                                       // gives back the memory for the airliner
{
    while (jetBusy) cothread_yield_irq(IRQ_VBLANK);
    if (!mpOn) craftDrop();
    jetWanted = jetHere = 0;
}

void trafficStart(void)
{
    trafficEnd();
    memset(pilot, 0, sizeof pilot);
    memset(&soar, 0, sizeof soar);
    memset(&me, 0, sizeof me);
    nq = 0; quiet = 0.5f;
    if (raceOn()) { raceStart(); return; }
    if (combatOn() || mpOn) return;                         // (every console would have others)
    home = setup.field;
    unseen = true;
    for (int i = 0; i < NPILOT; i++) place(i);
    glider(0);
    unseen = false;
}

void trafficStep(float dt)
{
    static u32 beat;
    if (combatOn()) return;
    if (raceOn()) { radioStep(dt); return; }                // (game.c moves the racers)
    if (nearField && nearDist < 13000) home = nearField - airfields;
    beat++;
    for (int i = 0; i < NPILOT && !mpOn; i++) {
        Pilot *q = &pilot[i];
        Plane *p = &q->p;
        bool second = !((beat + i * 13) & 63), step = !((beat + i) & 7);
        if (!p->on) { if (second) place(i); continue; }
        float far = away(p->x, p->z);
        if (second && far > (i < 2 && !big(p) && q->s.a != &airfields[home] ? 7500 : 15000)) { p->on = false; continue; }
        q->timer -= dt; q->owed += dt;
        if (step) think(q);
        if (!step && (q->phase == HOLD || far > 350.0f * cam.fovScale / 4096)) continue;        // (drawn where it is by now, all the same)
        move(q, q->owed);
        meet(p, q->y, q->phase >= CLIMB && q->phase <= FINAL && q->y > planeY(q->s.a, p->x, p->z) + 25, q->owed);
        q->owed = 0;
    }
    if (!mpOn) { if (!(beat & 63)) glider(0); glider(dt); }
    myCalls(dt);
    radioStep(dt);
}

bool trafficBlip(int i, float *x, float *z, float *h, const char **name)
{
    *name = "Dakota";
    if (combatOn()) return !i && combatFriend(x, z, h);
    if (raceOn()) return raceBlip(i, x, z, h, name);
    if (i > NPILOT) return false;
    const Plane *p = i < NPILOT ? &pilot[i].p : &soar;
    *x = p->on ? p->x : 1e9f; *z = p->z; *h = p->hdg; *name = i < NPILOT ? reg[i] : p->name;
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

static void speck(const Plane *p, int x, int y, int z, fvec f, fvec R, fvec U)       // a few pixels wide: wings, a body and a fin are enough, and ten times as quick as the model
{
    static const u16 paint[AC_CITATION] = {RGB15(24, 26, 27), RGB15(28, 25, 25), RGB15(25, 27, 28), RGB15(28, 27, 27), RGB15(27, 25, 25), RGB15(28, 17, 17), RGB15(15, 16, 16)};
    const Aircraft *a = &aircraft[p->type];
    float w = a->span * 2, k = a->chord * 2, L = a->jets ? a->len * 2 : a->span * 1.5f, h = a->span * 0.55f;       // 1/4 m
    #define VEC(n, v, l) const int n##x = (int)(v.x * (l)), n##y = (int)(v.y * (l)), n##z = (int)(v.z * (l))
    VEC(w, R, w); VEC(k, f, k); VEC(l, f, L); VEC(u, U, h); VEC(b, R, h * 0.4f);
    const u16 lit = mulColour(objTint, big(p) ? RGB15(28, 28, 29) : paint[p->type]), dull = mulColour(lit, RGB15(11, 11, 12));      // (its shady side, or it would be lost in the sky)
    GFX_COLOR = U.x * x + U.y * y + U.z * z < -60 ? lit : dull;       // looking down on the wings?
    v3(x - wx - kx, y - wy - ky, z - wz - kz); v3(x + wx - kx, y + wy - ky, z + wz - kz); v3(x + wx + kx, y + wy + ky, z + wz + kz); v3(x - wx + kx, y - wy + ky, z - wz + kz);
    GFX_COLOR = dull;
    v3(x - bx - lx, y - by - ly, z - bz - lz); v3(x + bx - lx, y + by - ly, z + bz - lz); v3(x + bx + lx, y + by + ly, z + bz + lz); v3(x - bx + lx, y - by + ly, z - bz + lz);
    v3(x + lx, y + ly, z + lz); v3(x - lx, y - ly, z - lz); v3(x - lx + ux, y - ly + uy, z - lz + uz); v3(x - (lx >> 1), y - (ly >> 1), z - (lz >> 1));      // (the body from the side as well)
    polyCount += 3;
}

static float dx, dy, dz, depth, zoom;                       // from the camera to the one that is being drawn
static bool seen(const Plane *p)
{
    dx = p->x - FX2F(cam.pos.x); dy = p->y - FX2F(cam.pos.y); dz = p->z - FX2F(cam.pos.z);
    depth = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096);
    zoom = cam.fovScale * (1 / 4096.0f);
    return depth > 1 && depth < 7000 && fabsf(dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096) * zoom < depth * 0.72f + 20;
}
static void show(const Plane *p, int i, float ground, bool up, bool lamp, float run)       // ground: under it, or 1e9 if it is not over an airfield; up: the wheels; run: so far on by now
{
    static struct { float hdg, pit, bank; fvec f, R, U; } way[NPILOT + 1];      // most of them seldom turn
    __typeof__(way[0]) *w = &way[i > NPILOT ? NPILOT : i];
    if (w->hdg != p->hdg || w->pit != p->pit || w->bank != p->bank || !w->U.y) {
        float s = fSin(p->hdg), c = fCos(p->hdg), sp = fSin(p->pit), cp = fCos(p->pit), sb = fSin(p->bank), cb = fCos(p->bank);
        fvec u = {-s * sp, cp, c * sp};
        w->hdg = p->hdg; w->pit = p->pit; w->bank = p->bank;
        w->f = (fvec){s * cp, sp, -c * cp};
        w->R = (fvec){c * cb - u.x * sb, -u.y * sb, s * cb - u.z * sb}; w->U = (fvec){u.x * cb + c * sb, u.y * cb, u.z * cb + s * sb};
    }
    const fvec f = w->f, R = w->R, U = w->U;
    if (run) dx += f.x * run, dy += f.y * run, dz += f.z * run;
    bool race = p->kind > 2, ghost = p->kind == 4;          // ghost: the player's own aircraft, some other day: not all there
    float high = p->y - ground, far = 110 * aircraft[p->type].span * zoom;
    int model = p->type >= AC_CITATION ? AC_CITATION - 1 - p->type : p->type == AC_SPITFIRE && high > 25 ? 7 : p->type;       // (7: with its wheels up; -1 and down: from the hangar)
    if (race) { if (depth < 2600 * zoom && (!ghost || depth > 12)) foeDraw(model, p->x, p->y, p->z, R, U, f, depth < 600 * zoom, ghost ? 11 : 31); }
    else if (depth < far * 0.28f) shipDraw(i, p->type, up, p->x + f.x * run, p->y + f.y * run, p->z + f.z * run, R, U, f, depth < 600 * zoom, depth < 900 * zoom ? ground : 1e9f);
    MATRIX_PUSH = 0;
    MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64);     // 1/4 m units
    GFX_TEX_FORMAT = 0;
    #define AT(v, w) (int)((dx + f.x * (v) + R.x * (w)) * 4), (int)((dy + f.y * (v) + R.y * (w)) * 4), (int)((dz + f.z * (v) + R.z * (w)) * 4)
    int px = (int)(depth * (4 / 183.0f) * 16 / zoom);   // a pixel at that distance, 1/16 units
    bool flash = p->type != 3 && !ghost && ((g_vblanks + i * 23) & 63) < 4;       // the strobe catches the eye long before the aircraft does
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25) | BIT(13));
    GFX_BEGIN = GL_QUADS;
    if (!race && depth >= far * 0.28f && depth < far) speck(p, AT(0, 0), f, R, U);
    if (depth > (race ? 800 * zoom : far * 0.8f)) dot(AT(0, 0), 1 + (px * 13 >> 8), flash ? RGB15(31, 31, 31) : mulColour(objTint, p->type == 3 || ghost ? RGB15(24, 24, 25) : RGB15(8, 9, 10)));
    else if (flash) dot(AT(0, 0), 2 + (px * 20 >> 8), RGB15(31, 31, 31));
    if (sky->night && p->type != 3 && !ghost) {                   // red on its left, green on its right, white behind; and a landing light
        float half = aircraft[p->type].span * 0.5f;
        int l = 1 + (px * 12 >> 8);
        dot(AT(0, -half), l, RGB15(31, 3, 3)); dot(AT(0, half), l, RGB15(3, 31, 6)); dot(AT(-3, 0), l, RGB15(31, 31, 29));
        if (lamp && f.x * dx + f.z * dz < 0) dot(AT(2, 0), l + (px * 8 >> 8), RGB15(31, 31, 24));
    }
    if (p->kind == 3 && fabsf(p->x) < 600 && fabsf(p->z) < 200 && high < 45 && depth < 700 * zoom) {      // a racer's shadow on the runway (shipDraw has its own)
        float w = aircraft[p->type].span * 0.5f, k = aircraft[p->type].chord * 0.5f;
        float s = fSin(p->hdg), c = fCos(p->hdg);
        const float q[2][4][2] = {{{-w, k}, {-w, -k}, {w, -k}, {w, k}}, {{-0.45f, 2.4f}, {-0.45f, -4.4f}, {0.45f, -4.4f}, {0.45f, 2.4f}}};
        float gy = (ground + 0.25f + high * 0.004f) - FX2F(cam.pos.y);
        glPolyFmt(POLY_ALPHA(wx.base ? 6 : 12 - (int)(high * 0.2f)) | POLY_CULL_NONE | POLY_ID(30));
        GFX_COLOR = RGB15(2, 3, 2);
        GFX_BEGIN = GL_QUADS;
        for (int j = 0; j < 2; j++) for (int e = 0; e < 4; e++)
            v3((int)((dx + c * q[j][e][0] + s * q[j][e][1]) * 4), (int)(gy * 4), (int)((dz + s * q[j][e][0] - c * q[j][e][1]) * 4));
        polyCount += 2;
    }
    MATRIX_POP = 1;
}

void planeDraw(const Plane *p, int i) { if (seen(p)) show(p, i, trafficGround(p->x, p->z), false, false, 0); }

void trafficDraw(void)
{
    if (raceOn()) { raceDraw(); return; }
    if (combatOn()) return;
    for (int i = 0; i < NPILOT; i++) {
        const Pilot *q = &pilot[i];
        const Plane *p = &q->p;
        if (!p->on || !seen(p)) continue;
        float t, c, g = planeY(q->s.a, p->x, p->z);
        bool gate = q->phase == FINAL || (q->phase == CIRCUIT && q->wp > 3);
        along(&q->s, p->x, p->z, &t, &c);
        show(p, i, t > -350 && t < q->s.len + 350 && fabsf(c) < 300 ? g : 1e9f, q->phase >= CLIMB && !gate && q->phase < DOWN && p->y > g + 30, gate, q->v * q->owed);
    }
    if (soar.on && seen(&soar)) show(&soar, NPILOT, 1e9f, false, false, 0);
}
