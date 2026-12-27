// The King's Cup, as flown at Shobdon in 2005, 2006 and 2012: a handicap race.  The slowest aircraft starts first and the fastest
// last, by just so much that all of them would cross the line together if everybody flew a perfect race.
//
// The others follow one smooth curve through the turning points, each at the speed its engine gives it.  So does the ghost of the
// player's best run, but it passes every turning point exactly when the player did: eight numbers are all there is to keep.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "combat.h"
#include "race.h"
#include "world.h"

#define COURSE 1                                            // count this up whenever the course changes: the old times mean nothing then
const Gate raceCourse[RACE_TURNS] = {
    {-1900, 700, 400, "Rowe Ditch"}, {-804, 2564, 500, "Pembridge"}, {2056, 2088, 500, "Eardisland"}, {0, 0, 350, "Shobdon"},
    {-1900, 700, 400, "Rowe Ditch"}, {-804, 2564, 500, "Pembridge"}, {2056, 2088, 500, "Eardisland"}, {0, 0, 350, "Finish"}};
#define LINE (RACE_TURNS + 1)                               // nodes of the curve: 0 and 1 are the ends of the runway, then come the turning points, for ever
#define GHOST (RACE_FIELD - 1)
enum { RIVAL = 3, GHOSTLY };                                // Plane.kind

RaceBook raceBook = {.course = COURSE};
bool raceRecord;
typedef struct {
    Plane p;
    float cx[4], cz[4], y0, y1;                             // the leg it is on: a cubic in u
    float u, v, top;                                        // 0..1 along the leg; airspeed, and the most it does
    float start, finish, home;                              // on the player's clock; finish: 0 while it is still racing; home: when it will have finished, once the player has
    float owed;                                             // far away they move in larger steps
    u8 leg;
    bool grass;                                             // starts on the strip beside the runway, out of the player's way
    s8 side, up;                                            // nobody flies quite the same line, m
} Racer;
_Static_assert(sizeof(Racer) * RACE_FIELD <= ROUND_ROOM, "the racers");
static Racer *racer;                                        // [RACE_FIELD]: the last one is the ghost.  They borrow the memory of the recorded circuit, which nobody flies meanwhile
static float raceT, doneT;                                  // the player's clock: negative until the flag drops
static int passed, rank, told, toldN;
static bool taken;                                          // somebody has won
static u16 mine[RACE_TURNS];
static float ghostV;                                        // along the ground, to be at the next turning point in time

// How fast each type gets round, kt along the curve: from races flown by the test pilot (`race` in tests/headless), who cuts the
// corners and never lets go of the power.  The handicap allows everybody a little more time than that.
static const u8 pace[] = {105, 116, 129, 123, 169, 227, 166, 214, 216};        // C42, Cessna, Warrior, Chipmunk, Pitts, Spitfire, Twin Star, Mustang, Mosquito
static int slotOf(int ac) { int n = 0; for (int i = 0; i < ac; i++) n += raceEntry(i); return n; }       // (new types go at the end of the list)
int raceBest(int ac) { int s = slotOf(ac); return raceEntry(ac) && s < RACE_SLOTS ? raceBook.best[s][RACE_TURNS - 1] : 0; }
void raceCheck(void)
{
    bool good = raceBook.course == COURSE;
    for (int s = 0; s < RACE_SLOTS && good; s++) for (int i = 1; i < RACE_TURNS; i++) if (raceBook.best[s][i] && raceBook.best[s][i] <= raceBook.best[s][i - 1]) good = false;
    if (!good) memset(&raceBook, 0, sizeof raceBook);
    raceBook.course = COURSE;
}
const char *raceClock(char *b, int n, int t) { snprintf(b, n, "%d:%02d.%d", t / 600, t / 10 % 60, t % 10); return b; }
float raceTime(void) { return raceDone() ? doneT : raceT; }
bool raceHeld(void) { return raceOn() && raceT < 0; }
bool raceDone(void) { return passed == RACE_TURNS; }
int raceRank(void) { return rank; }
int raceLap(void) { return passed < RACE_LAP ? 1 : 2; }

// ---------------------------------------------------------------- the curve
static void node(bool grass, int i, float *x, float *z)
{
    const Runway *r = &airfields[0].rw[grass];
    if (i < 2) { *x = i > 0 ? r->ax : r->bx; *z = i > 0 ? r->az : r->bz; }
    else { const Gate *g = &raceCourse[(i - 2) % RACE_LAP]; *x = g->x; *z = g->z; }
}
static float unit(bool grass, int i, float *x, float *z)    // the direction from node i to the next; returns how far that is
{
    float x0, z0;
    node(grass, i, &x0, &z0); node(grass, i + 1, x, z);
    *x -= x0; *z -= z0;
    float d = fSqrt(*x * *x + *z * *z);
    *x /= d; *z /= d;
    return d;
}
static void heading(bool grass, int i, float *x, float *z)  // at node i: half way between the leg before and the leg after
{
    float ax, az;
    unit(grass, i < 2 ? 0 : i, x, z);
    if (i < 2) return;
    unit(grass, i - 1, &ax, &az);
    ax += *x; az += *z;
    float d = fSqrt(ax * ax + az * az);
    *x = ax / d; *z = az / d;
}
static float nodeY(int i) { return airfields[0].p0 + (i < 2 ? i * 20 : raceCourse[(i - 2) % RACE_LAP].ft * 0.3048f); }
static void setLeg(Racer *r, int leg)
{
    bool grass = r->grass;
    float ax, az, bx, bz, mx, mz, nx, nz, ux, uz, d = unit(grass, leg, &ux, &uz) * (leg ? 1.12f : 1);       // (1.12: about what makes an even curve of it)
    node(grass, leg, &ax, &az); node(grass, leg + 1, &bx, &bz);
    heading(grass, leg, &mx, &mz); heading(grass, leg + 1, &nx, &nz);
    mx *= d; mz *= d; nx *= d; nz *= d;
    r->leg = leg;
    r->cx[0] = ax; r->cx[1] = mx; r->cx[2] = 3 * (bx - ax) - 2 * mx - nx; r->cx[3] = 2 * (ax - bx) + mx + nx;
    r->cz[0] = az; r->cz[1] = mz; r->cz[2] = 3 * (bz - az) - 2 * mz - nz; r->cz[3] = 2 * (az - bz) + mz + nz;
    r->y0 = nodeY(leg); r->y1 = nodeY(leg + 1);
}
static void slope(const Racer *r, float u, float *x, float *z)      // along the curve, m per unit of u
{
    *x = r->cx[1] + u * (2 * r->cx[2] + u * 3 * r->cx[3]); *z = r->cz[1] + u * (2 * r->cz[2] + u * 3 * r->cz[3]);
}
static float legLeft(const Racer *r)                        // m to the end of the leg
{
    float s = 0, x, z, h = (1 - r->u) / 8;
    for (int i = 0; i < 8; i++) { slope(r, r->u + (i + 0.5f) * h, &x, &z); s += fSqrt(x * x + z * z) * h; }
    return s;
}

// How it moves on in dt seconds, `now` being the player's clock at the end of them.  Returns its speed over the ground.
static float fly(Racer *r, float dt, float now)
{
    float x, z, gs;
    slope(r, r->u, &x, &z);
    float d = fSqrt(x * x + z * z);
    if (r->p.kind == GHOSTLY) gs = ghostV * (r->leg ? 1 : CLAMP(raceT * 0.1f, 0.05f, 1));
    else {
        r->v += (r->top - r->v) * (2.8f / r->top) * dt;     // it pulls away well and then takes its time
        gs = r->v + (r->leg ? (wx.vx * x + wx.vz * z) / d : 0);
    }
    r->u += gs * dt / d;
    if (r->p.kind == GHOSTLY && r->leg && r->u > 0.9999f) r->u = 0.9999f;      // (its clock says when it is there)
    if (r->u >= 1) {
        float over = (r->u - 1) * d;
        setLeg(r, r->leg + 1);
        slope(r, 0, &x, &z);
        r->u = over / fSqrt(x * x + z * z);
        if (r->leg == LINE && r->finish == 0) r->finish = now - over / gs;
    }
    return gs;
}

static void pose(Racer *r, float gs, float dt)              // where that puts it
{
    Plane *p = &r->p;
    const Aircraft *a = &aircraft[p->type];
    float u = r->u, x, z;
    slope(r, u, &x, &z);
    float d2 = x * x + z * z, d = fSqrt(d2), xx = 2 * r->cx[2] + 6 * u * r->cx[3], zz = 2 * r->cz[2] + 6 * u * r->cz[3];
    float out = CLAMP(r->leg ? r->leg - 1 + u : 0, 0, 1), k = CLAMP(r->leg ? u : (u - 0.45f) / 0.55f, 0, 1);
    p->x = r->cx[0] + u * (r->cx[1] + u * (r->cx[2] + u * r->cx[3])) - z / d * r->side * out;
    p->z = r->cz[0] + u * (r->cz[1] + u * (r->cz[2] + u * r->cz[3])) + x / d * r->side * out;
    k *= k * (3 - 2 * k);
    float g = trafficGround(p->x, p->z), y = (r->leg ? r->y0 : g) + (r->y1 - (r->leg ? r->y0 : g)) * k + r->up * out;
    bool ground = !r->leg && k <= 0;
    if (y < g && !r->leg) y = g;
    p->pit = ground ? a->tailwheel ? CLAMP((18 - r->v) * 0.02f, 0, 0.2f) : 0 : p->pit + CLAMP((r->y1 - r->y0) / d * 0.8f + 0.02f - p->pit, -0.1f * dt, 0.1f * dt);
    p->y = y - a->gear[1].z;
    p->hdg = fAtan2(x, -z);
    float bank = ground ? 0 : CLAMP(fAtan2(gs * gs * (x * zz - z * xx), d2 * d * 9.81f), -1.35f, 1.35f);
    p->bank += CLAMP(bank - p->bank, -1.1f * dt, 1.1f * dt);
}

static float timeFor(Racer *r, float dt)                    // from here to the finishing line
{
    float t = 0;
    r->finish = 0;
    while (r->finish == 0 && t < 1500) { t += dt; fly(r, dt, t); }
    return r->finish;
}

// ---------------------------------------------------------------- the race
void raceStart(void)
{
    static const u8 types[6] = {AC_SPITFIRE, AC_PITTS, AC_WARRIOR, AC_CHIPMUNK, AC_CESSNA, AC_C42};       // the others: the first five that the player does not fly, the fastest first
    static u32 dice;
    dice += g_vblanks;
    racer = trafficRoom(RACE_FIELD * sizeof *racer);
    raceT = -6; doneT = 0; passed = 0; toldN = 0; raceRecord = false;
    taken = false;
    float ease = setup.assist == 2 ? 0.49f : 0.495f;        // m/s for a knot (0.514), less the allowance
    Racer me = {.top = pace[slotOf(setup.ac)] * ease, .u = 12 / 835.0f}, *g = &racer[GHOST];
    setLeg(&me, 0);
    *g = me;
    float par = timeFor(&me, 0.5f);                         // when everybody ought to cross the line
    for (int i = 0, n = 0; i < 6 && n < GHOST; i++) {
        if (types[i] == setup.ac) continue;
        Racer *r = &racer[n];
        r->p.on = r->grass = true; r->p.kind = RIVAL; r->p.type = types[i];
        dice = dice * 1664525u + 1013904223u;
        float form = 0.965f + (dice >> 16) * (0.035f / 65536);
        r->side = n * 20 - 40; r->up = (n * 2 % 5 - 2) * 9;
        r->u = (70 + n * 24) / 809.0f;                      // on the strip, the first to go at the front, where the player can see them
        float u = r->u;
        setLeg(r, 0);
        r->top = pace[slotOf(types[i])] * ease;
        r->start = par - timeFor(r, 0.5f);                  // by the handicapper's book ...
        r->top *= form;                                     // ... which is not quite how it will go
        r->finish = r->v = 0; r->u = u;
        setLeg(r, 0);
        n++;
    }
    for (int i = 0; i < GHOST; i++) {                       // those who are off already
        Racer *r = &racer[i];
        float gs = 0;
        for (float t = r->start; t < raceT; t += 0.5f) gs = fly(r, 0.5f, t + 0.5f);
        pose(r, gs, 10);
    }
    rank = told = RACE_FIELD;
    if (raceBest(setup.ac)) {
        g->p.on = true; g->p.kind = GHOSTLY; g->p.type = setup.ac;
        pose(g, 0, 10);
    }
    trafficSay("*Shobdon:* Racers, the flag is up. All turns are to the left.");
}

static void ghostStep(float dt)
{
    Racer *g = &racer[GHOST];
    const u16 *best = raceBook.best[slotOf(setup.ac)];
    if (!g->p.on || raceT < 0) return;
    int n = 0;                                              // the turning point it is making for
    while (n < RACE_TURNS && best[n] <= raceT * 10) n++;
    if (n == RACE_TURNS) { g->p.on = false; return; }
    if (n && g->leg != n + 1) { setLeg(g, n + 1); g->u = 0; }
    float left = legLeft(g), t = best[n] * 0.1f - raceT;
    if (!g->leg) left += 1713;                              // (the length of the next)
    ghostV = left / (t > 0.1f ? t : 0.1f);
    pose(g, fly(g, dt, raceT), dt);
}

static float toGo(int next, float x, float z)               // counts down along the course: what matters is who has the smaller number
{
    const Gate *g = &raceCourse[(next - 2) % RACE_LAP];
    float dx = g->x - x, dz = g->z - z;
    return (LINE + 1 - next) * 50000.0f + fSqrt(dx * dx + dz * dz);
}
static int placeNow(void)
{
    int n = 1;
    float my = toGo(passed + 2, (float)fl.x, (float)fl.z);
    for (int i = 0; i < GHOST; i++) {
        const Racer *r = &racer[i];
        n += r->finish > 0 || (raceT > r->start && !raceDone() && toGo(r->leg < 1 ? 2 : r->leg + 1, r->p.x, r->p.z) < my);
    }
    return n;
}
const char *raceOrdinal(int n) { static const char *const t[RACE_FIELD] = {"1st", "2nd", "3rd", "4th", "5th", "6th"}; return t[CLAMP(n, 1, RACE_FIELD) - 1]; }

static const Racer *leader(void)
{
    const Racer *b = racer;
    float best = 1e9f;
    for (int i = 0; i < GHOST; i++) {
        float d = racer[i].finish > 0 ? racer[i].finish - 1e6f : raceT < racer[i].start ? 1e8f : toGo(racer[i].leg < 1 ? 2 : racer[i].leg + 1, racer[i].p.x, racer[i].p.z);
        if (d < best) best = d, b = &racer[i];
    }
    return b;
}

bool raceStep(float dt)
{
    static const char *const count[3] = {"1", "2", "3"};
    float was = raceT;
    char b[96];
    raceT += dt;
    if (raceT < 0) {
        ct.brake = true;
        int s = (int)-raceT;
        if (s < 3 && (int)-was != s) { gameToast(count[s]); audioPlay(SND_TICK, 110); }
    } else if (was < 0) { ct.brake = false; gameToast("Go!"); audioPlay(SND_CHIME, 100); }
    for (int i = 0; i < GHOST; i++) {
        Racer *r = &racer[i];
        Plane *p = &r->p;
        if (raceT < r->start) continue;
        float dx = p->x - (float)fl.x, dz = p->z - (float)fl.z, dy = p->y - (float)fl.y, d2 = dx * dx + dz * dz, want = 0;
        r->owed += dt;
        if (d2 > 2500.0f * 2500.0f && (g_frame + i) & 3) continue;
        bool first = r->finish == 0;
        float gs = fly(r, r->owed, raceT);
        if (first && r->finish > 0 && !taken && !raceDone()) {
            taken = true;
            snprintf(b, sizeof b, "*Shobdon:* The %s crosses the line and takes the King's Cup!", kindOf[p->type]);
            trafficSay(b);
        }
        pose(r, gs, r->owed);
        if (r->leg && !fl.onGround && d2 < 300.0f * 300.0f && fabsf(dy) < 40) want = dy > -5 || p->y < trafficGround(p->x, p->z) + 70 ? 45 : -35;       // room for the player
        p->dodge += CLAMP(want - p->dodge, -14 * r->owed, 14 * r->owed);
        p->y += p->dodge;
        r->owed = 0;
    }
    ghostStep(dt);
    if (raceDone()) return raceT > doneT + 5;
    if (!(g_frame & 15) && raceT > 12) {
        rank = placeNow();
        toldN = rank == told ? 0 : toldN + 1;
        if (toldN > 3) { snprintf(b, sizeof b, rank < told ? "Up to %s" : "Down to %s", raceOrdinal(rank)); gameToast(b); told = rank; toldN = 0; }
    } else if (raceT <= 12) rank = told = placeNow();
    return false;
}

void racePassed(int n)
{
    char b[96], c[16];
    u16 *best = raceBook.best[slotOf(setup.ac)];
    bool had = best[RACE_TURNS - 1];
    int d = (mine[n] = (u16)CLAMP(raceT * 10 + 0.5f, 1, 65000)) - best[n];
    if (n && mine[n] <= mine[n - 1]) mine[n] = mine[n - 1] + 1;
    passed = n + 1;
    if (passed < RACE_TURNS) {
        snprintf(c, sizeof c, "%d.%d s", abs(d) / 10, abs(d) % 10);
        const char *at = n == RACE_LAP - 1 ? "Last lap" : raceCourse[n].name;
        if (had && !d) snprintf(b, sizeof b, "%s: level with your best run.", at);
        else if (had) snprintf(b, sizeof b, "%s: %s %s your best run.", at, c, d < 0 ? "ahead of" : "behind");
        else snprintf(b, sizeof b, "%s. Next: %s.", at, raceCourse[n + 1].name);
        gameSay(b, 3, had && d > 0 ? 1 : 2);
        if (n != RACE_LAP - 1) return;
        if (placeNow() == 1) snprintf(b, sizeof b, "*Shobdon:* " MY_REG ", last lap, and you are in the lead.");
        else snprintf(b, sizeof b, "*Shobdon:* " MY_REG ", last lap. The %s is in the lead.", kindOf[leader()->p.type]);
        trafficSay(b);
        return;
    }
    doneT = raceT;
    rank = 1;
    for (int i = 0; i < GHOST; i++) {                       // the rest of the result: nobody waits to see them all come home
        Racer r = racer[i];
        float now = raceT > r.start ? raceT - r.owed : r.start;
        racer[i].home = r.finish > 0 ? r.finish : now + timeFor(&r, 0.5f);
        rank += racer[i].home < doneT;
    }
    raceRecord = !had || mine[n] < best[n];
    if (raceRecord) memcpy(best, mine, sizeof mine);
    if (rank == 1) { if (raceBook.cups < 255) raceBook.cups++; trafficSay("*Shobdon:* " MY_REG " crosses the line and wins the King's Cup!"); }
    raceClock(c, sizeof c, mine[n]);
    snprintf(b, sizeof b, rank == 1 ? "You have won the King's Cup, in %s!" : "Across the line in %s: you are %s.", c, raceOrdinal(rank));
    gameSay(b, 6, rank == 1 ? 2 : 0);
}

static float homeAt(int i) { return i == GHOST ? doneT : racer[i].home; }
bool raceRow(int place, const char **name, int *time, int *behind)
{
    float first = 1e9f;
    int at = 0;
    for (int i = 0; i < RACE_FIELD; i++) {
        int n = 0;
        float t = homeAt(i);
        for (int k = 0; k < RACE_FIELD; k++) n += homeAt(k) < t || (homeAt(k) == t && k < i);
        if (n == place) at = i;
        if (t < first) first = t;
    }
    bool me = at == GHOST;
    *name = me ? NULL : kindOf[racer[at].p.type];
    *time = (int)((homeAt(at) - (me ? 0 : racer[at].start)) * 10 + 0.5f);
    *behind = (int)((homeAt(at) - first) * 10 + 0.5f);
    return me;
}

void raceDraw(void) { for (int i = 0; racer && i < RACE_FIELD; i++) if (racer[i].p.on) planeDraw(&racer[i].p, i); }
bool raceBlip(int i, float *x, float *z, float *h, const char **name)
{
    if (i >= RACE_FIELD || !racer) return false;
    const Plane *p = &racer[i].p;
    *x = p->on ? p->x : 1e9f; *z = p->z; *h = p->hdg; *name = i == GHOST ? "ghost" : kindOf[p->type];
    return true;
}
