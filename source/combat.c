// The fighting missions.  Raiders fly a simple model (heading, pitch and bank with limited rates) with a few habits; bullets are
// real projectiles that have to meet their target.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "airship.h"
#include "arms.h"
#include "audio.h"
#include "bail.h"
#include "combat.h"
#include "mp.h"
#include "textures.h"
#include "traffic.h"
#include "world.h"

enum { FIGHTER, BOMBER, TRANSPORT, CELL, BAY, ENGINE, TURRET };       // from CELL on: parts of the airship
enum { HUNT, BREAK, EVADE, WAIT, HOME };                    // HOME: a bomber that has dropped its load
typedef struct {
    bool on, dying;
    u8 type, mode;
    float x, y, z, hdg, pit, bank, speed;
    fvec f, r, u, v;
    float hp, skill, floor;
    float t;                            // time left in this mode
    union { float fear, pace; };        // how long it has been under our guns; on the title screen: its speed
    float turn;                         // which way it dodges
    union { float dive, base; };        // on the title screen: the heading it swings about
    float burst, rest, smoke;           // guns: seconds of firing left, seconds until the next go
    u8 crew;                            // still on board on the way down
    bool pal;                           // a fighter after the Dakota, not us
    u8 goal, load;                      // a bomber's hangar, and bombs still to drop
    float stale;                        // how long it has been attacking without a break
    float cold;                         // iced up for so long
} Foe;
#define MAXFOE MP_SLOTS
static Foe foe[MAXFOE];
static int nfoe = 4;                                        // the raiders; flying together, a slot for everyone (our own stays empty)
static struct { s8 prey; float think, wait, lit; bool out; } duo[MAXFOE];     // flying together: whom it is after, for how long; until it is back; its guns
static int shooter;                                         // whose rounds shoot() fires
static bool firing;
static float brisk = 1;                                     // combatPace
static bool staged;                                         // a scene on the title screen: combatStage()
static Foe pal;                                             // the Dakota we escort
static fvec palAt;
static float palHdg;
static int sel;                                             // the one the sight and the arrow follow
Fight fight;

typedef struct { u8 fighters, bombers; float skill; } Wave;
static const Wave duel[] = {{0, 1, 0.0f}, {1, 0, 0.1f}, {1, 2, 0.3f}, {2, 0, 0.55f}, {3, 0, 0.85f}},
    defend[] = {{0, 1, 0.0f}, {0, 2, 0.2f}, {1, 2, 0.35f}, {1, 3, 0.6f}},
    escort[] = {{1, 0, 0.0f}, {1, 0, 0.3f}, {2, 0, 0.4f}, {2, 0, 0.7f}},
    endless[] = {{0, 1, 0}, {1, 0, 0}, {1, 1, 0}, {2, 0, 0}, {1, 2, 0}, {3, 0, 0}, {2, 2, 0}, {3, 1, 0}, {4, 0, 0}};      // the last three over and over, ever more skilled
static const Wave *wave;
static float nextWave;
static const char *const foeName[] = {"Bf 109", "Heinkel", "Dakota", "Gas cell", "Hangar", "Engine", "Gun"};
#define PART0 4                                             // the airship's parts come after its fighters
_Static_assert(PART0 + SHIP_PARTS <= MAXFOE, "places for the airship");
static void partGone(int part);

static struct { fvec at; bool hit; } hangar[NUM_HANGAR];
typedef struct { fvec p, v; bool on; } Bomb;
#define MAXBOMB 12
static Bomb bomb[MAXBOMB];
static int bestBefore;                                      // endless raids: the score to beat

typedef struct { s32 x, y, z; s16 vx, vy, vz; u8 life, kind; bool heard, live; u8 by, punch; } Round;      // 1/256 m, per sixtieth of a second; live: it is for us to say whom it hits
enum { OURS = 1, THEIRS, GUNNER };
#define MAXROUND 110
static int nrnd;

typedef struct { s32 x, y, z; s16 vx, vy, vz; u8 age, life, size, kind; } Puff;     // 1/256 m; size in 1/4 m
enum { SMOKE, FIRE, SPARK, DYE, DUST = DYE + NET_PLAYERS };      // DYE + 0..3: smoke in a player's colour
#define MAXPUFF 110
static int npuff;
static struct { Round r[MAXROUND]; Puff p[MAXPUFF]; } store;        // neither is needed when nobody has guns, flares or smoke: see combatRoom
#define rnd store.r
#define puff store.p
_Static_assert(sizeof store >= COMBAT_ROOM && sizeof store.r >= ROUND_ROOM, "traffic.c and race.c count on that");
void *combatRoom(void) { nrnd = npuff = 0; return &store; }

static u32 seed = 77;
static float rand1(void) { seed = seed * 1664525u + 1013904223u; return (float)(s32)(seed >> 8 & 0xFFFF) * (1.0f / 32768) - 1; }     // -1..1
static float wrap(float a) { while (a > 3.1415927f) a -= 6.2831853f; while (a < -3.1415927f) a += 6.2831853f; return a; }
static float dot(fvec a, fvec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static fvec cross(fvec a, fvec b) { return (fvec){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static float len(fvec a) { return fSqrt(dot(a, a)); }
static bool runs(int i) { return !mpOn || (mpHost() && i >= MP_CPU); }          // it is flown here
static bool enemy(int i) { return foe[i].on && !foe[i].dying && (!mpOn || !mpFriend(i)); }
static fvec me(void) { return (fvec){(float)fl.x, (float)fl.y, (float)fl.z}; }
static fvec sub3(fvec a, fvec b) { return (fvec){a.x - b.x, a.y - b.y, a.z - b.z}; }
static fvec along(fvec a, fvec d, float s) { return (fvec){a.x + d.x * s, a.y + d.y * s, a.z + d.z * s}; }

// ---------------------------------------------------------------- smoke and sparks
static void addPuff(fvec p, fvec v, int kind, float size, float life)
{
    int i = npuff;
    if (npuff < MAXPUFF) npuff++;
    else {                                                  // replace the one nearest its end
        i = 0;
        for (int k = 1; k < npuff; k++) if (puff[k].life - puff[k].age < puff[i].life - puff[i].age) i = k;
    }
    puff[i] = (Puff){(s32)(p.x * 256), (s32)(p.y * 256), (s32)(p.z * 256), (s16)(v.x * 4.27f), (s16)(v.y * 4.27f), (s16)(v.z * 4.27f),
                     0, (u8)(life * 60), (u8)CLAMP(size * 4, 1, 255), kind};
}

static void explode(fvec p, fvec v, float size)
{
    for (int i = 0; i < 9; i++) {
        fvec w = {v.x * 0.4f + rand1() * 9 * size, v.y * 0.4f + rand1() * 9 * size, v.z * 0.4f + rand1() * 9 * size};
        addPuff(p, w, i < 5 ? FIRE : SMOKE, (i < 5 ? 3.0f : 3.8f) * size, i < 5 ? 0.6f + rand1() * 0.15f : 1.8f + rand1() * 0.5f);
    }
    for (int i = 0; i < 6; i++) addPuff(p, (fvec){v.x * 0.5f + rand1() * 45, v.y * 0.5f + rand1() * 45, v.z * 0.5f + rand1() * 45}, SPARK, 0.6f, 0.8f);
}

static void boom(fvec p, float size)
{
    float d = len(sub3(p, me()));
    explode(p, (fvec){0, 0, 0}, size);
    audioPlay(SND_BOOM, (int)CLAMP(115 - d * 0.05f, 20, 115));
}

// ---------------------------------------------------------------- guns
#define SPEED 800.0f                                        // m/s
static void shoot(fvec p, fvec dir, fvec carrier, float spread, int kind, int punch)
{
    if (nrnd >= MAXROUND) return;
    dir.x += rand1() * spread; dir.y += rand1() * spread; dir.z += rand1() * spread;
    fvec v = along(carrier, dir, SPEED);
    rnd[nrnd++] = (Round){(s32)(p.x * 256), (s32)(p.y * 256), (s32)(p.z * 256), (s16)(v.x * 4.2667f), (s16)(v.y * 4.2667f), (s16)(v.z * 4.2667f), 54, kind, false, !mpOn || shooter == netMe || (mpHost() && shooter >= MP_CPU), shooter, punch};
}

static int side(fvec p)                                     // from which side it is heard
{
    fvec d = sub3(p, me());
    return 64 + (int)(52 * dot(d, fl.right) / (len(d) + 1));
}

// Direction in which to point the guns so that the rounds and the target arrive together
static fvec leadBy(fvec from, fvec vel, fvec at, fvec v, float *range, float slow)       // slow: 1 / the speed of what is fired
{
    fvec r = sub3(at, from), w = sub3(v, vel);
    float d = len(r);
    *range = d;
    r = along(r, w, d * slow);
    r = along(sub3(at, from), w, len(r) * slow);
    d = 1 / (len(r) + 0.01f);
    return (fvec){r.x * d, r.y * d, r.z * d};
}

static fvec lead(fvec from, fvec vel, fvec at, fvec v, float *range) { return leadBy(from, vel, at, v, range, 1 / SPEED); }

static fvec aimDir;
static float aimRange;
static bool aimOk, aimIn;                                   // a target to aim at / and the guns bear on it
static const float bear[3] = {0.99980f, 0.99905f, 0.99780f};    // cosine of the angle within which the gunsight does the rest: 1.1, 2.5, 3.8 degrees
int dbgAim[4];                                              // for the test pilot: right, up, ahead (4.12) and metres

static void damageFoe(Foe *e, float n, fvec at)
{
    if (!e->on || e->dying) return;
    static u32 last;                                        // not every one of them, and no two alike
    if (g_vblanks - last > 3) { last = g_vblanks; audioPlayAt(SND_STRIKE, 92 - (int)(aimRange * 0.09f), 100 + (int)(rand1() * 14), side(at)); }
    e->hp -= n;
    if (e->mode == HUNT && e->type == FIGHTER) e->fear += 0.25f;
    if (e->hp > 0) return;
    if (e->type >= CELL) { partGone(e - foe - PART0); return; }
    e->dying = true;
    e->t = 12;
    e->crew = e->type == BOMBER ? 3 : 1;
    e->turn = rand1() > 0 ? 1 : -1;
    if (setup.mission == M_SHIP) fight.score++; else fight.down++;
    explode((fvec){e->x, e->y, e->z}, e->v, e->type == BOMBER ? 1.0f : 0.7f);
    audioPlay(SND_BOOM, (int)CLAMP(110 - aimRange * 0.06f, 30, 110));
    char b[64];
    if (setup.mission == M_RAIDS) {
        int n = (e->type == BOMBER ? 100 : 150) + fight.wave * 10;
        fight.score += n;
        if (fight.score > fight.best) { fight.record = bestBefore > 0; fight.best = fight.score; }
        snprintf(b, sizeof b, "%s shot down! *%d points*", foeName[e->type], n);
    } else if (setup.mission == M_SHIP) snprintf(b, sizeof b, "%s shot down!", foeName[e->type]);
    else snprintf(b, sizeof b, "%s shot down! *%d of %d*", foeName[e->type], fight.down, fight.total);
    gameSay(b, 3, 2);
}

static void damageUs(float n, bool gunner)
{
    static const float scale[3] = {6.0f, 4.0f, 2.4f};
    if (staged || fight.dying > 0 || fight.won || fl.crash) return;
    bool first = fight.hurt == 0;
    fight.hurt += n * scale[setup.assist] / (fl.ac->guns > 0 ? 1 : 1 + fl.ac->mass * (1 / 30000.0f));      // (it takes more to bring down an airliner)
    audioPlayAt(SND_THUD, 100, 100 + (int)(rand1() * 13), 64 + (int)(rand1() * 30));
    if (fight.hurt >= 100) {
        fight.hurt = 100;
        fight.dying = 0.01f;
        audioGuns(false);
        explode(me(), fl.v, 0.7f);
        audioPlay(SND_BOOM, 115);
        gameSay("That was one hit too many. Bail out!", 4, 3);
        if (mpOn) mpDown(netMe, MP_NONE);
    } else if (first) gameSay(gunner && setup.mission == M_SHIP ? "Its guns are hitting you! Come in from the side, or knock them out." : gunner ? "The rear gunner is hitting you! Come at it from below or from the side." : "You are being hit! Turn hard to shake it off.", 3, 3);
}

static void damagePal(float n)
{
    static const float scale[3] = {2.6f, 2.0f, 1.4f};
    if (staged || !pal.on || pal.dying || fight.won || fight.dying > 0) return;
    float was = fight.pal;
    fight.pal += n * scale[setup.assist];
    if (fight.pal >= 100) {
        fight.pal = 100;
        pal.dying = true; pal.t = 12; pal.crew = 3; pal.turn = 1;
        fight.won = fight.lost = true; fight.left = 9;
        explode((fvec){pal.x, pal.y, pal.z}, pal.v, 1.0f);
        audioPlay(SND_BOOM, 100);
        gameSay("The Dakota is going down! The crew are jumping.", 5, 3);
    } else if (was == 0) gameSay("They are shooting at the Dakota! Drive them off.", 3, 1);
    else if (was < 60 && fight.pal >= 60) gameSay("The Dakota is badly hit. Hurry!", 3, 3);
}

static void stepRounds(int vb)
{
    s32 tx = (s32)(pal.x * 256), ty = (s32)(pal.y * 256), tz = (s32)(pal.z * 256);
    s32 fx[MAXFOE], fy[MAXFOE], fz[MAXFOE];
    for (int k = 0; k < nfoe; k++) { fx[k] = (s32)(foe[k].x * 256); fy[k] = (s32)(foe[k].y * 256); fz[k] = (s32)(foe[k].z * 256); }
    s32 px = (s32)(fl.x * 256), py = (s32)(fl.y * 256), pz = (s32)(fl.z * 256);
    int ease = setup.assist * 180;                          // a little generosity: 0.7 m per step of help
    int big = fl.ac->span > 20 ? (int)(fl.ac->span * 60) : 900;
    for (int i = 0; i < nrnd; i++) {
        Round *b = &rnd[i];
        bool gone = b->life <= vb;
        for (int s = 0; s < vb && !gone; s++) {
            b->x += b->vx; b->y += b->vy; b->z += b->vz;
            b->life--;
            for (int k = 0; k < nfoe && !gone; k++) {     // theirs may hit us (0) or the Dakota (1)
                if (b->kind == OURS ? !foe[k].on || foe[k].type >= CELL : k > pal.on) continue;
                int dx = b->x - (b->kind == OURS ? fx[k] : k ? tx : px), dy = b->y - (b->kind == OURS ? fy[k] : k ? ty : py), dz = b->z - (b->kind == OURS ? fz[k] : k ? tz : pz);
                if (dx > 6400 || dx < -6400 || dy > 6400 || dy < -6400 || dz > 6400 || dz < -6400) continue;
                int R = b->kind != OURS ? (k ? 1900 : big) : (foe[k].type == BOMBER ? 1750 : 950) + ease;
                for (int q = 0; q < 4; q++) {               // four points along the way it came since the last picture
                    int ex = dx - b->vx * q / 4, ey = dy - b->vy * q / 4, ez = dz - b->vz * q / 4;
                    if ((ex >> 2) * (ex >> 2) + (ey >> 2) * (ey >> 2) + (ez >> 2) * (ez >> 2) > (R >> 2) * (R >> 2)) continue;
                    gone = true;
                    fvec at = {(b->x - dx + ex) / 256.0f, (b->y - dy + ey) / 256.0f, (b->z - dz + ez) / 256.0f};
                    if (b->kind == OURS) { fight.hits++; addPuff(at, foe[k].v, SPARK, 0.8f, 0.25f); damageFoe(&foe[k], b->punch, at); }
                    else if (k) { addPuff(at, pal.v, SPARK, 0.8f, 0.25f); damagePal(1); }
                    else { addPuff(at, fl.v, SPARK, 0.5f, 0.2f); damageUs(b->kind == GUNNER ? 0.5f : 1, b->kind == GUNNER); }
                    break;
                }
            }
        }
        if (!gone && b->kind == OURS && giant.on) {          // the airship
            const int reach = 130 * 256;
            if (abs(b->x - (int)(giant.x * 256)) < reach && abs(b->y - (int)(giant.y * 256)) < reach && abs(b->z - (int)(giant.z * 256)) < reach) {
                fvec at = {b->x / 256.0f, b->y / 256.0f, b->z / 256.0f};
                int k = giantHit(at);
                if (k >= 0) { gone = true; fight.hits++; addPuff(at, giant.v, SPARK, 1.0f, 0.25f); damageFoe(&foe[PART0 + k], b->punch, at); }
            }
        }
        if (!gone && b->kind != OURS && !b->heard) {        // a near miss
            int dx = (b->x - px) >> 4, dy = (b->y - py) >> 4, dz = (b->z - pz) >> 4;
            static u32 last;
            if (dx < 500 && dx > -500 && dy < 500 && dy > -500 && dz < 500 && dz > -500 && g_vblanks - last > 4) {
                b->heard = true;
                last = g_vblanks;
                audioPlayAt(SND_PASS, 88, 100 + (int)(rand1() * 16), side((fvec){b->x / 256.0f, b->y / 256.0f, b->z / 256.0f}));
            }
        }
        if (gone) rnd[i--] = rnd[--nrnd];
    }
}

// Flying together there are two sides, and the rounds of the others are only for show: their own consoles say what they hit.
static void stepDuel(int vb)
{
    s32 at[MAXFOE][3];
    bool on[MAXFOE];
    const s32 px = (s32)(fl.x * 256), py = (s32)(fl.y * 256), pz = (s32)(fl.z * 256);
    for (int k = 0; k < MAXFOE; k++) {
        on[k] = k == netMe ? fight.dying <= 0 && !fl.crash : foe[k].on && !foe[k].dying;
        at[k][0] = k == netMe ? px : (s32)(foe[k].x * 256); at[k][1] = k == netMe ? py : (s32)(foe[k].y * 256); at[k][2] = k == netMe ? pz : (s32)(foe[k].z * 256);
    }
    for (int i = 0; i < nrnd; i++) {
        Round *b = &rnd[i];
        bool gone = b->life <= vb;
        int side_ = mpTeam(b->by), R = 950 + (b->by == netMe ? setup.assist * 180 : 0);
        for (int s = 0; s < vb && !gone; s++) {
            b->x += b->vx; b->y += b->vy; b->z += b->vz;
            b->life--;
            for (int k = 0; k < MAXFOE && !gone && b->live; k++) {
                if (!on[k]) continue;
                int dx = b->x - at[k][0], dy = b->y - at[k][1], dz = b->z - at[k][2];
                if (dx > 6400 || dx < -6400 || dy > 6400 || dy < -6400 || dz > 6400 || dz < -6400 || mpTeam(k) == side_) continue;
                for (int q = 0; q < 4; q++) {
                    int ex = dx - b->vx * q / 4, ey = dy - b->vy * q / 4, ez = dz - b->vz * q / 4;
                    if ((ex >> 2) * (ex >> 2) + (ey >> 2) * (ey >> 2) + (ez >> 2) * (ez >> 2) > (R >> 2) * (R >> 2)) continue;
                    gone = true;
                    fvec hit = {(b->x - dx + ex) / 256.0f, (b->y - dy + ey) / 256.0f, (b->z - dz + ez) / 256.0f};
                    addPuff(hit, k == netMe ? fl.v : foe[k].v, SPARK, 0.8f, 0.25f);
                    if (b->by == netMe) {
                        static u32 last;
                        fight.hits++;
                        if (g_vblanks - last > 3) { last = g_vblanks; audioPlayAt(SND_STRIKE, 92 - (int)CLAMP(aimRange * 0.09f, 0, 60), 100 + (int)(rand1() * 14), side(hit)); }
                    }
                    mpHit(k, b->by, b->by < MP_CPU ? fl.ac->punch : k >= MP_CPU ? 4 : 1);       // (between CPU pilots it must not take all day)
                    break;
                }
            }
        }
        if (!gone && !b->heard && side_ != mpTeam(netMe)) {
            int dx = (b->x - px) >> 4, dy = (b->y - py) >> 4, dz = (b->z - pz) >> 4;
            static u32 last;
            if (dx < 500 && dx > -500 && dy < 500 && dy > -500 && dz < 500 && dz > -500 && g_vblanks - last > 4) {
                b->heard = true;
                last = g_vblanks;
                audioPlayAt(SND_PASS, 88, 100 + (int)(rand1() * 16), side((fvec){b->x / 256.0f, b->y / 256.0f, b->z / 256.0f}));
            }
        }
        if (gone) rnd[i--] = rnd[--nrnd];
    }
}

// ---------------------------------------------------------------- raiders
static void axes(Foe *e)
{
    float s = fSin(e->hdg), c = fCos(e->hdg), sp = fSin(e->pit), cp = fCos(e->pit), sb = fSin(e->bank), cb = fCos(e->bank);
    fvec f = {s * cp, sp, -c * cp}, r = {c, 0, s}, u = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
    e->f = f;
    e->r = (fvec){r.x * cb - u.x * sb, r.y * cb - u.y * sb, r.z * cb - u.z * sb};
    e->u = (fvec){u.x * cb + r.x * sb, u.y * cb + r.y * sb, u.z * cb + r.z * sb};
    e->v = (fvec){f.x * e->speed, f.y * e->speed, f.z * e->speed};
}

static int aimHangar(void)                                  // one that still stands and that nobody else is after, if possible
{
    int best = 0, bs = -1;
    for (int i = 0; i < NUM_HANGAR; i++) {
        int s = hangar[i].hit ? 0 : 10;
        for (int k = 0; k < nfoe; k++) if (foe[k].on && !foe[k].dying && foe[k].type == BOMBER && foe[k].load && foe[k].goal == i) s -= 3;
        if (s > bs) bs = s, best = i;
    }
    return best;
}

static void spawn(int type, float skill, int n)
{
    static float from;                                      // a raid arrives together
    Foe *e = NULL;
    for (int i = 0; i < nfoe && !e; i++) if (!foe[i].on) e = &foe[i];
    if (!e) return;
    memset(e, 0, sizeof *e);
    float h = flightHeading(&fl) + (nextWave < 0 ? 0.35f : 0.8f) * rand1(), d = 2300 + n * 120;     // somewhere ahead
    const float lim = WORLD_HALF - 4000;
    e->on = true;
    e->type = type;
    e->skill = skill * (setup.assist == 2 ? 0.6f : setup.assist == 1 ? 0.9f : 1.2f);
    e->x = CLAMP((float)fl.x + fSin(h) * d + n * 90, -lim, lim);
    e->z = CLAMP((float)fl.z - fCos(h) * d + n * 60, -lim, lim);
    if (!n) from = palHdg + 1.1f * rand1();
    if (setup.mission == M_DEFEND) {                        // a few miles out, on their way to the hangars
        const Airfield *a = airfields;
        static const float out[3] = {6200, 7200, 8600};     // with more help there is more time
        float r = out[setup.assist] - (type == FIGHTER ? 400 : 0) + n * 130, s = (n - 1) * 130;
        h = from;
        e->x = a->x + fSin(h) * r + fCos(h) * s; e->z = a->z - fCos(h) * r + fSin(h) * s;
        e->load = type == BOMBER ? 4 : 0;
        e->goal = aimHangar();
    } else if (pal.on) {                                    // ahead of the Dakota
        h = from; d = 2500 + n * 150;
        e->x = pal.x + fSin(h) * d; e->z = pal.z - fCos(h) * d;
        e->pal = true;
    }
    e->floor = groundHeight(e->x, e->z, NULL) + 220;
    e->y = CLAMP((float)fl.y + 60 + n * 45, e->floor + 250, 2000);
    if (setup.mission == M_DEFEND) e->y = airfields[0].p0 + (type == BOMBER ? 480 : 640) + n * 25;
    if (pal.on) e->y = pal.y + 180 + n * 40;
    e->hdg = type == BOMBER && !e->load ? h + 1.9f : h + 3.1415927f;    // bombers cross in front, fighters come straight on
    e->speed = (type == BOMBER ? 66 : 88) * brisk;
    e->hp = type == BOMBER ? (e->load && setup.assist ? 25 : 32) : 15;
    e->turn = n & 1 ? 1 : -1;
    e->rest = 2;
    e->mode = type == FIGHTER ? WAIT : HUNT;                // (its first thought is whether it may attack)
    axes(e);
}

static void steer(Foe *e, float h, float p, float rate, float dt)
{
    float top = e->type != FIGHTER ? 0.55f : 1.25f, b = CLAMP(wrap(h - e->hdg) * 2.4f, -top, top), roll = (e->type != FIGHTER ? 0.5f : 2.4f) * dt;
    e->bank += CLAMP(b - e->bank, -roll, roll);
    e->hdg = wrap(e->hdg + rate * e->bank / top * dt);
    e->pit += CLAMP(p - e->pit, -rate * 0.8f * dt, rate * 0.8f * dt);
}

static bool bombRun(Foe *e, float *h, float *pit)           // false: it has nothing left to do here
{
    if (!e->load) return false;
    const fvec t = hangar[e->goal].at;
    float dx = t.x - e->x, dz = t.z - e->z, d = fSqrt(dx * dx + dz * dz), high = e->y - t.y, fallT = fSqrt(high > 1 ? high * 0.2039f : 0);
    bool hurt = e->hp < 18;                                 // a bomber in trouble does not aim well
    *h = fAtan2(dx, -dz) + (hurt ? 0.10f * e->turn : 0);
    *pit = CLAMP((airfields[0].p0 + (staged ? 150 : 480) - e->y) * 0.002f, -0.1f, 0.1f);
    float reach = fallT * e->speed + 45 - (4 - e->load) * 15;
    if (d > reach || dot((fvec){dx, 0, dz}, e->f) < d * 0.8f) return true;
    for (int i = 0; i < MAXBOMB; i++) if (!bomb[i].on) {
        bomb[i] = (Bomb){along((fvec){e->x, e->y, e->z}, e->u, -1.5f), e->v, true};
        break;
    }
    if (e->load == 4) gameSay("Bombs away! Look out below.", 2, 1);
    e->load--;
    return true;
}

static bool alive(int k) { return k == netMe ? fight.dying <= 0 && !fl.crash : foe[k].on && !foe[k].dying; }
// Whom to go for.  A raider has only us; a CPU pilot takes whoever of the other side is near and not yet spoken for.
static bool quarry(int i, float dt, fvec *p, fvec *v, fvec *f)
{
    *p = me(); *v = fl.v; *f = fl.fwd;
    if (!mpOn) return true;
    int k = duo[i].prey;
    if ((duo[i].think -= dt) <= 0 || k < 0 || !alive(k)) {
        float best = 1e9f;
        duo[i].think = 4 + rand1();
        k = -1;
        for (int j = 0; j < MAXFOE; j++) {
            if (!alive(j) || mpTeam(j) == mpTeam(i)) continue;
            fvec to = sub3(j == netMe ? me() : (fvec){foe[j].x, foe[j].y, foe[j].z}, (fvec){foe[i].x, foe[i].y, foe[i].z});
            float s = len(to) * (j == duo[i].prey ? 0.7f : 1);
            for (int o = MP_CPU; o < MAXFOE; o++) if (o != i && foe[o].on && duo[o].prey == j) s += 700;
            if (s < best) best = s, k = j;
        }
        duo[i].prey = k;
    }
    if (k == netMe) return true;
    if (k >= 0) { const Foe *o = &foe[k]; *p = (fvec){o->x, o->y, o->z}; *v = o->v; *f = o->f; return true; }
    *p = palAt; p->y += 350; *v = (fvec){0, 0, 0}; *f = (fvec){1, 0, 0};       // nobody: wait over the airfield
    return false;
}
static float chasedBy(const Foe *e, int i)                  // anybody of the other side behind it?  A CPU pilot worries it less than a person: they would never hit each other
{
    float worry = 0;
    for (int k = 0; k < MAXFOE; k++) {
        if (!alive(k) || mpTeam(k) == mpTeam(i)) continue;
        fvec r = sub3((fvec){e->x, e->y, e->z}, k == netMe ? me() : (fvec){foe[k].x, foe[k].y, foe[k].z});
        float d = len(r) + 0.1f;
        if (d < 600 && dot(r, k == netMe ? fl.fwd : foe[k].f) > d * 0.95f && dot(r, e->f) > d * -0.3f) { if (k < MP_CPU) return 1; worry = 0.3f; }
    }
    return worry;
}

static void think(Foe *e, int i, float dt)
{
    fvec p, pv, pf, at = {e->x, e->y, e->z};
    bool any = quarry(i, dt, &p, &pv, &pf) && !fight.won;
    fvec r = sub3(p, at);
    float near = len(r) + 0.1f, threat = -dot(r, pf) / near, from = dot(r, e->f) / near;       // 1 = it is dead ahead of us / we are dead ahead of it
    if (e->pal) {                                           // the Dakota is what it wants
        if (!pal.on || pal.dying) e->pal = false;
        else { p = (fvec){pal.x, pal.y, pal.z}; pv = pal.v; r = sub3(p, at); }
    }
    float d = len(r) + 0.1f, ahead = dot(r, e->f) / d;
    float h = e->hdg, pit = 0, rate, want, range;
    e->t -= dt; e->rest -= dt;
    if (e->type == BOMBER) {                                // plods along; the gunner looks after himself
        const Airfield *a = &airfields[setup.field];
        float dx = a->x - e->x, dz = a->z - e->z;
        if (setup.mission == M_DEFEND) {
            if (!bombRun(e, &h, &pit)) { h = fAtan2(-dx, dz); if (dx * dx + dz * dz > 4200.0f * 4200.0f && d > 1200) { e->on = false; return; } }
        } else if (dx * dx + dz * dz > 6500.0f * 6500.0f) h = fAtan2(dx, -dz);
        else if (e->hp < 14) h = e->hdg + e->turn * 0.12f;
        if (e->load) ;
        else if (e->y < e->floor + 150) pit = 0.1f; else if (e->hp < 14) pit = -0.05f;
        rate = 0.12f; want = (e->hp < 14 ? 60 : 66) * brisk;
        if (e->rest <= 0 && d < 520 && (ahead < 0.35f || e->u.x * r.x + e->u.y * r.y + e->u.z * r.z > d * 0.3f)) { e->burst = 0.8f; e->rest = 3.6f - e->skill; audioPlayAt(SND_FOEGUNS, 88 - (int)(d * 0.1f), 122, side((fvec){e->x, e->y, e->z})); }
    } else if (staged) {                                    // does as it is told
        h = e->base + e->turn * fSin(e->stale * 1.3f); pit = 0.12f * e->turn * fSin(e->stale * 0.9f);
        e->stale += dt;
        rate = 0.5f; want = e->pace;
        if (e->pal && e->rest <= 0 && d < 420 && ahead > 0.96f) { e->burst = 0.9f; e->rest = 1.4f; }
    } else {
        rate = 0.17f + 0.10f * e->skill;
        want = (88 + 9 * e->skill) * brisk;
        if ((e->mode == HUNT || e->mode == WAIT) && ahead > 0.5f) {              // as fast as a Spitfire when it has to be: nobody gets away in a straight line
            float chase = len(pv) + CLAMP((d - 230) * 0.06f, -8, 40);
            if (chase > want) want = chase < 155 ? chase : 155;
        }
        fvec aim = lead(at, e->v, p, pv, &range);
        bool among = mpOn && duo[i].prey >= MP_CPU;          // CPU pilots among themselves: all turn equally well, and without some help nobody would ever get a shot
        if (among && e->mode == HUNT) rate *= 1.9f;
        int hunters = 0;
        for (int k = 0; k < nfoe; k++) {                  // others attacking, unless they have fallen so far behind that this one had better do it
            const Foe *o = &foe[k];
            if (k == i || !o->on || o->dying || o->type != FIGHTER || o->mode != HUNT || o->pal != e->pal || (mpOn && (k < MP_CPU || duo[k].prey != duo[i].prey))) continue;
            hunters += len(sub3(p, (fvec){o->x, o->y, o->z})) < (d > 500 ? d * 1.5f : 750);
        }
        bool full = hunters > (setup.assist == 2 ? 0 : 1);
        float chased = mpOn ? chasedBy(e, i) : threat > 0.95f && near < 600 && from < 0.3f;
        if (!any) { e->mode = WAIT; e->t = 1; e->rest = 1; }
        e->fear = chased > 0 ? e->fear + dt * chased : e->fear > dt ? e->fear - dt * 0.5f : 0;
        if (e->mode == HUNT && full && d > 900) { e->mode = WAIT; e->t = 1.5f; }
        if (e->mode != EVADE && e->fear > 2.2f - e->skill * 1.3f) {
            if (e->pal && rand1() > 0.2f) e->pal = false;    // stung: now it is after us
            e->mode = EVADE; e->t = 2.2f + rand1() * 0.8f; e->turn = rand1() > 0 ? 1 : -1; e->dive = rand1() * 0.4f;
        } else if (e->mode == HUNT && (e->stale += dt) > (setup.assist == 2 ? 13 : 22) + 4 * e->skill) {        // two aircraft can circle each other for ever: this one loses patience and flies off straight
            e->stale = 0; e->mode = BREAK; e->t = 4.5f + rand1(); e->turn = rand1() * 0.25f; e->dive = 0.03f;
        } else if (e->mode == HUNT && d < 190) { e->mode = BREAK; e->t = 3.2f + rand1(); e->turn = rand1() > 0 ? 1 : -1; e->dive = rand1() * 0.2f + 0.05f; }
        else if (e->t <= 0 && e->mode != HUNT) {
            if (e->mode == EVADE && chased == 1) { e->t = 1.8f + rand1() * 0.7f; e->turn = -e->turn; e->dive = rand1() * 0.4f; }
            else if (full) { if (e->mode != WAIT) e->turn = rand1() > 0 ? 1 : -1; e->mode = WAIT; e->t = 1.5f; }      // one at a time (two without Easy)
            else { e->mode = HUNT; e->fear = 0; if (pal.on && !e->pal) e->pal = rand1() > -0.4f; }
        }
        switch (e->mode) {
        case HUNT: h = fAtan2(aim.x, -aim.z); pit = CLAMP(aim.y, -0.6f, 0.6f); break;
        case BREAK: h = e->hdg + e->turn * 0.5f; pit = e->dive; want += 8; break;
        case EVADE: h = e->hdg + e->turn * 1.2f; pit = e->dive; rate *= 1.15f; break;
        case WAIT: {                                        // circle off to one side and a little above until it is its turn
            float sx = p.x + e->turn * 850 - e->x, sz = p.z + 500 - e->z;
            h = fAtan2(sx, -sz); pit = CLAMP((p.y + 170 - e->y) * 0.0015f, -0.3f, 0.3f);
            break;
        }
        }
        if (e->mode == HUNT && e->rest <= 0 && range < (among ? 520 : 420) && dot(aim, e->f) > (among ? 0.975f : 0.9965f)) { e->burst = 0.9f; e->rest = 2.8f - e->skill; audioPlayAt(SND_FOEGUNS, 112 - (int)(range * 0.09f), 100, side((fvec){e->x, e->y, e->z})); }
    }
    if (e->y < e->floor - (staged ? 130 : 0)) pit = pit > 0.35f ? pit : 0.35f;       // never into a hill
    else if (e->y > 2300 && pit > 0) pit = -0.1f;
    const float lim = WORLD_HALF - 2500;
    if (fabsf(e->x) > lim || fabsf(e->z) > lim) h = fAtan2(-e->x, e->z);
    if (e->cold > 0) {                                      // iced up
        e->cold -= dt; e->burst = 0; e->rest = 1.5f;
        rate *= 0.15f; want *= 0.45f;
        if (!(g_frame & 7)) addPuff(at, (fvec){0, -1, 0}, SMOKE, 1.4f, 0.8f);
    }
    steer(e, h, pit, rate, dt);
    want -= e->pit * 32;
    e->speed += (want - e->speed) * CLAMP(dt * 0.5f, 0, 1);

    if (e->burst > 0) {
        static const float wild[3] = {0.011f, 0.016f, 0.024f};
        e->burst -= dt;
        if (g_frame % 6 == (u32)i) {
            fvec dir = lead(at, e->v, p, pv, &range);
            shooter = i;
            shoot(along(at, e->type == BOMBER ? e->u : e->f, 2.5f), dir, e->v, (e->type == BOMBER ? 1.5f : mpOn && duo[i].prey >= MP_CPU ? 0.6f : 1.15f) * wild[setup.assist] * (1.2f - e->skill * 0.4f),
                  e->type == BOMBER ? GUNNER : THEIRS, 1);
            if (e->type == FIGHTER) addPuff(along(at, e->f, 3), e->v, SPARK, 0.7f, 0.08f);
        }
    }
    float worn = e->type == BOMBER ? 14 : 7;                 // trailing smoke once it is badly hit
    if (e->hp <= worn && (e->smoke -= dt) <= 0) { e->smoke = 0.13f; addPuff(along(at, e->f, -3), (fvec){0, 1, 0}, SMOKE, 1.1f, 1.3f); }
    if (near < 9 && fight.dying == 0 && !mpOn) { damageFoe(e, 100, at); damageUs(12, false); }        // collision
}

static int flying(void);
static void choose(bool other);
static void fall(Foe *e, float dt)                          // burning, on the way down
{
    bool big = e->type != FIGHTER;
    float d = big ? 0.35f : 0.6f;
    e->t -= dt;
    e->bank = wrap(e->bank + e->turn * (big ? 0.5f : 2.1f) * dt);
    e->pit += CLAMP(-1.0f - e->pit, -d * dt, d * dt);
    e->hdg = wrap(e->hdg + e->turn * 0.25f * dt);
    e->speed += (125 - e->speed) * CLAMP(dt * 0.3f, 0, 1);
    fvec at = {e->x, e->y, e->z};
    if ((e->smoke -= dt) <= 0) {
        e->smoke = 0.10f;
        addPuff(along(at, e->f, -2), (fvec){0, 2, 0}, SMOKE, 1.7f, 1.9f);
        addPuff(at, e->v, FIRE, 1.4f, 0.22f);
    }
    if (e->crew && e->t < (big ? 10.45f + e->crew * 0.4f : 11.6f) && e->y > e->floor - 130) {     // out they go, one after the other
        e->crew--;
        bailJump(at, e->v, e->u.y > -0.2f ? e->u : (fvec){0, -1, 0}, 0.7f + 0.25f * e->crew, false);
        static u8 told;
        if (told < 2 && !staged && !flying() && !fight.won && !mpOn) { told++; gameSay(big ? "The crew have jumped. Hold *B* to see their parachutes." : "The pilot has jumped. Hold *B* to see the parachute.", 4, 0); }
    }
    if (e->y < e->floor - 215 || e->t <= 0) { boom(at, 1.6f); e->on = false; }
}

// ---------------------------------------------------------------- the airship
// It comes slowly towards the airfield, then circles it, and lets fighters go as long as it has a hangar.  Three gas cells keep it up.
static float launch, blaze;
static int launched;
static bool looming;                                        // we are about to fly into it
static void giantBegin(void)
{
    static const struct { u8 type, hp; } part[SHIP_PARTS] = {{CELL, 90}, {CELL, 90}, {CELL, 90}, {BAY, 45}, {ENGINE, 22}, {ENGINE, 22}, {TURRET, 16}, {TURRET, 16}};
    const Airfield *a = &airfields[setup.field];
    const float lim = WORLD_HALF - 4000;
    float h = flightHeading(&fl) + 0.12f, d = 3000 + 1300 * brisk;
    memset(&giant, 0, sizeof giant);
    looming = false;
    giant.on = true;
    giant.x = CLAMP((float)fl.x + fSin(h) * d, -lim, lim); giant.z = CLAMP((float)fl.z - fCos(h) * d, -lim, lim);
    giant.y = groundHeight(giant.x, giant.z, NULL) + 450;
    if (giant.y < fl.y + 20) giant.y = fl.y + 20;
    giant.hdg = fAtan2(a->x - giant.x, giant.z - a->z) + 0.6f;
    giant.speed = 24;
    nfoe = PART0 + SHIP_PARTS;
    for (int i = 0; i < SHIP_PARTS; i++) foe[PART0 + i] = (Foe){.on = true, .type = part[i].type, .hp = part[i].hp, .rest = 2 + i * 0.3f};
    giantAxes();
    fight.wave = 1; fight.total = 3;
    launch = 7; launched = 0;
    sel = PART0 + SHIP_MID;
}

static void partGone(int i)
{
    static const char *const say[SHIP_PARTS] = {[SHIP_BAY] = "The hangar is wrecked. *No more fighters!*", [SHIP_LEFT] = "One engine out. It is slowing down.", [SHIP_RIGHT] = "One engine out. It is slowing down.",
                                                [SHIP_TOP] = "The gun on top is silent.", [SHIP_BELLY] = "The gun below is silent."};
    fvec at = giantPart(i);
    char b[64];
    foe[PART0 + i].on = false;
    giant.gone |= 1 << i;
    explode(at, giant.v, i <= SHIP_FORE ? 3.5f : 1.2f);
    audioPlay(SND_BOOM, (int)CLAMP(118 - aimRange * 0.04f, 50, 118));
    if (i > SHIP_FORE) { gameSay((giant.gone >> SHIP_LEFT & 3) == 3 && (i == SHIP_LEFT || i == SHIP_RIGHT) ? "Both engines out. It can only drift now." : say[i], 3, 2); return; }
    if (++fight.down < fight.total) { snprintf(b, sizeof b, "A gas cell is on fire! *%d to go*", fight.total - fight.down); gameSay(b, 3, 2); return; }
    giant.falling = true;                                    // that was the last thing that kept it up
    for (int k = 0; k < SHIP_PARTS; k++) foe[PART0 + k].on = false;
    fight.won = true; fight.left = 60;                       // (until it has come down)
    gameSay("The airship is going down! Well flown!", 6, 2);
    audioPlay(SND_CHIME, 100);
}

static void letGo(void)                                     // a fighter drops off its hook
{
    Foe *e = NULL;
    int out = 0;
    for (int i = 0; i < PART0; i++) if (foe[i].on) out += !foe[i].dying; else if (!e) e = &foe[i];
    if (!e || out >= (setup.assist ? 2 : 3)) { launch = 2; return; }
    fvec at = giantAt(0, -26, -4);
    memset(e, 0, sizeof *e);
    e->on = true;
    e->type = FIGHTER;
    e->skill = CLAMP(launched * 0.13f, 0, 1) * (setup.assist == 2 ? 0.6f : setup.assist == 1 ? 0.9f : 1.2f);
    e->x = at.x; e->y = at.y; e->z = at.z;
    e->hdg = giant.hdg; e->pit = -0.3f; e->speed = 45;
    e->hp = 15;
    e->floor = groundHeight(at.x, at.z, NULL) + 220;
    e->mode = BREAK; e->t = 3.5f; e->turn = launched & 1 ? 0.35f : -0.35f; e->dive = -0.22f;
    axes(e);
    launch = setup.assist == 2 ? 24 : setup.assist ? 18 : 12;
    if (!launched++) gameSay("It is letting go of a *fighter*! Shoot up the hangar to stop them.", 4, 1);
    else gameSay("Another *fighter* is on its way.", 3, 1);
    audioPlay(SND_MOTOR, 70);
}

bool combatLooming(void) { return giant.on && looming && !fl.crash && fight.dying <= 0; }

static void giantStep(float dt)
{
    if (!giant.on) return;
    static const float wild[3] = {0.013f, 0.019f, 0.029f};
    const Airfield *a = &airfields[setup.field];
    int engines = !(giant.gone >> SHIP_LEFT & 1) + !(giant.gone >> SHIP_RIGHT & 1);
    float dx = a->x - giant.x, dz = a->z - giant.z, g = groundHeight(giant.x, giant.z, NULL), turn = 0;
    giant.t += dt;
    if (giant.down) giant.speed = 0;
    else if (giant.falling) {                                // nose down, slowly at first
        giant.sink += (30 - giant.sink) * CLAMP(dt * 0.2f, 0, 1);
        giant.pit += (-0.4f - giant.pit) * CLAMP(dt * 0.16f, 0, 1);
        giant.speed += (14 - giant.speed) * CLAMP(dt * 0.1f, 0, 1);
        if (giant.y - 22 < g) {
            giant.down = true; giant.sink = 0;
            for (int k = -1; k <= 1; k++) boom(giantAt(0, 0, k * 60), 5);
            fight.left = 6;
        }
    } else {
        float want = dx * dx + dz * dz > 2600.0f * 2600.0f ? fAtan2(dx, -dz) : giant.hdg + 0.5f, up = CLAMP((g + 420 - giant.y) * 0.05f, 0, 4);
        turn = CLAMP(wrap(want - giant.hdg) * 0.2f, -0.02f, 0.02f) * engines;
        giant.speed += ((engines == 2 ? 24 : engines ? 15 : 5) - giant.speed) * CLAMP(dt * 0.15f, 0, 1);
        giant.sink += (fight.down * 0.4f - up - giant.sink) * CLAMP(dt * 0.3f, 0, 1);
    }
    giant.hdg = wrap(giant.hdg + turn * dt);
    if (giant.down) giant.pit *= 1 - CLAMP(dt, 0, 1);
    giantAxes();
    giant.v = (fvec){giant.f.x * giant.speed, -giant.sink, giant.f.z * giant.speed};
    giant.x += giant.v.x * dt; giant.y += giant.v.y * dt; giant.z += giant.v.z * dt;
    // --- what is burning
    if ((giant.gone & 7) && (blaze -= dt) <= 0) {
        blaze = giant.falling ? 0.05f : 0.11f;
        int c = (int)(rand1() * 1.5f + 1.5f);
        if (giant.falling || (giant.gone >> CLAMP(c, 0, 2) & 1)) {
            float z = (CLAMP(c, 0, 2) - 1) * 66 + rand1() * 34, w = rand1() * 2, r = 21 * fSqrt(1 - z * z * (1 / 13225.0f));       // on the skin, more of it above than below
            fvec at = giantAt(fSin(w) * r, fCos(w) * r, z);
            bool fire = rand1() > -0.2f;
            float big = giant.falling ? 1.9f : 1;
            addPuff(at, (fvec){giant.v.x * 0.6f, giant.falling && !giant.down ? -giant.sink * 0.5f : 5, giant.v.z * 0.6f}, fire ? FIRE : SMOKE, (fire ? 6 : 7) * big, fire ? 0.9f : 2.6f);
            if (giant.falling && !giant.down && rand1() > 0.93f) boom(at, 2.2f);
        }
    }
    if (giant.falling && !giant.down && launched < 100 && giant.t > 0) {       // the crew leave by the cabin
        static float next;
        if (launched >= 0) launched = -1, next = 1.5f;
        if (launched > -6 && (next -= dt) <= 0) { next = 0.8f; launched--; bailJump(giantAt(0, -24, 50 + launched * 9), giant.v, (fvec){0, -1, 0}, 0.8f, false); }
    }
    // --- flying into it
    fvec p = me();
    if (!fl.crash && fight.dying <= 0 && giantGap(p) < 1.5f + fl.ac->span * 0.12f) { fl.crash = CRASH_TRAFFIC; return; }
    looming = false;                                        // two and a half seconds away
    for (int k = 1; k <= 3 && !looming; k++) looming = giantGap(along(p, fl.v, 0.85f * k)) < 6 + fl.ac->span * 0.3f;
    if (giant.falling) return;
    // --- its parts, and what they do
    for (int i = 0; i < SHIP_PARTS; i++) {
        Foe *e = &foe[PART0 + i];
        fvec at = giantPart(i), r = sub3(p, at);
        e->x = at.x; e->y = at.y; e->z = at.z; e->v = giant.v; e->hdg = giant.hdg; e->speed = giant.speed;
        if (!e->on || e->type != TURRET) continue;
        if (e->cold > 0) { e->cold -= dt; e->burst = 0; continue; }
        float d = len(r), above = dot(r, giant.u) * (i == SHIP_TOP ? 1 : -1), range;
        if ((e->rest -= dt) <= 0 && d < 620 && above > -0.05f * d && fight.dying <= 0) {
            e->burst = 0.8f; e->rest = 3.4f + rand1() * 0.6f;
            audioPlayAt(SND_FOEGUNS, 92 - (int)(d * 0.09f), 118, side(at));
        }
        if (e->burst <= 0) continue;
        e->burst -= dt;
        if (g_frame % 6 == (u32)(i & 3)) shoot(along(at, r, 6 / (d + 1)), lead(at, giant.v, p, fl.v, &range), giant.v, wild[setup.assist], GUNNER, 1);
    }
    if (!(giant.gone >> SHIP_BAY & 1) && (launch -= dt) <= 0) letGo();
}

// ---------------------------------------------------------------- the mission
void combatStart(void)
{
    int best = bestBefore = fight.best;
    memset(&fight, 0, sizeof fight);
    fight.best = best;
    memset(foe, 0, sizeof foe);
    memset(&pal, 0, sizeof pal);
    memset(bomb, 0, sizeof bomb);
    memset(hangar, 0, sizeof hangar);
    memset(duo, 0, sizeof duo);
    nrnd = npuff = 0;
    if (combatOn() || mpOn) trafficForget();
    brisk = mpOn ? 1 : combatPace(fl.ac);
    armsStart(combatOn() && !mpOn);
    nfoe = mpOn ? MAXFOE : 4;
    shooter = netMe;
    firing = staged = false;
    bailClear();
    sel = 0;
    aimOk = aimIn = false;
    giant.on = false;
    if (!combatOn()) return;
    if (mpOn) {
        for (int i = MP_CPU; i < MAXFOE; i++) duo[i].wait = 0.5f + 0.4f * (i - MP_CPU), duo[i].prey = -1;
        seed += g_vblanks;
        return;
    }
    #define USE(w) (wave = w, fight.waves = sizeof w / sizeof *w)
    switch (setup.mission) {
    case M_DEFEND: {
        fvec at[NUM_HANGAR];
        USE(defend);
        fight.standing = airfieldHangars(airfields, at, NUM_HANGAR);
        for (int i = 0; i < NUM_HANGAR; i++) if (i < fight.standing) hangar[i].at = at[i]; else hangar[i].hit = true;
        break;
    }
    case M_ESCORT:
        USE(escort);
        pal.on = true;
        pal.type = TRANSPORT;
        pal.x = palAt.x; pal.y = palAt.y; pal.z = palAt.z; pal.hdg = palHdg; pal.speed = 70 * brisk;
        pal.floor = groundHeight(pal.x, pal.z, NULL) + 220;
        axes(&pal);
        break;
    case M_RAIDS: USE(endless); break;
    case M_SHIP: giantBegin(); return;
    default: USE(duel);
    }
    if (setup.mission != M_RAIDS) for (int i = 0; i < fight.waves; i++) fight.total += wave[i].fighters + wave[i].bombers;
    nextWave = setup.mission == M_ESCORT ? 9 : 3;
    seed += g_vblanks;
}
void combatPlace(fvec at, float heading) { palAt = at; palHdg = heading; }

void combatStage(const Cast *c, int n)
{
    float h = flightHeading(&fl), s = fSin(h), k = fCos(h);
    staged = true;
    armsStart(false);
    seed = 77;                                              // the same every time
    for (int i = 0, slot = 0; i < n; i++, c++) {
        Foe *e = c->who == CAST_DAKOTA ? &pal : &foe[slot++];
        memset(e, 0, sizeof *e);
        e->on = true;
        e->type = c->who == CAST_DAKOTA ? TRANSPORT : c->who == CAST_HEINKEL ? BOMBER : FIGHTER;
        e->x = (float)fl.x + k * c->at.x + s * c->at.z; e->y = (float)fl.y + c->at.y; e->z = (float)fl.z + s * c->at.x - k * c->at.z;
        e->hdg = e->base = wrap(h + c->turn);
        e->speed = e->pace = c->speed;
        e->turn = c->weave;
        e->mode = WAIT;                                     // (being hit does not frighten it)
        e->hp = c->hp;
        e->floor = groundHeight(e->x, e->z, NULL) + 220;
        e->rest = 1;
        e->pal = e->type == FIGHTER && c->hunts;
        if (e->type == BOMBER && c->hunts) { e->goal = aimHangar(); e->load = 4; }
        axes(e);
    }
    choose(false);
}
bool combatActor(int i, Actor *a)
{
    const Foe *e = i < 0 ? &pal : &foe[i];
    if (!e->on) return false;
    *a = (Actor){{e->x, e->y, e->z}, e->v, e->hdg, e->dying};
    return true;
}
bool combatGoal(int i, fvec *at) { *at = hangar[foe[i].goal].at; return foe[i].load < 4; }
bool combatAim(fvec *dir, float *range, bool *on) { *dir = aimDir; *range = aimRange; *on = aimIn; return aimOk; }

static void announce(const Wave *w)
{
    static const char *const num[5] = {"", "one", "two", "three", "four"};
    char b[128], who[48];
    int n = 0;
    if (w->bombers) n = snprintf(who, sizeof who, "%s Heinkel%s", num[w->bombers], w->bombers > 1 ? "s" : "");
    if (w->fighters) snprintf(who + n, sizeof who - n, "%s%s Messerschmitt%s", n ? " and " : "", num[w->fighters], w->fighters > 1 ? "s" : "");
    if (setup.mission == M_RAIDS) snprintf(b, sizeof b, "Raid %d: *%s*. Follow the arrow.", fight.wave, who);
    else snprintf(b, sizeof b, "Raid %d of %d: *%s*. %s", fight.wave, fight.waves, who, setup.mission == M_DEFEND && w->bombers ? "Stop them!" : "Follow the arrow.");
    gameSay(b, 4, 1);
    audioPlay(SND_CHIME, 80);
}

static void bombsStep(float dt)
{
    for (int i = 0; i < MAXBOMB; i++) {
        Bomb *b = &bomb[i];
        if (!b->on) continue;
        b->v.y -= 9.81f * dt;
        b->p = along(b->p, b->v, dt);
        const Airfield *a = airfields;
        float g = a->p0 + a->p1 * (b->p.x - a->x) + a->p2 * (b->p.z - a->z);
        if (b->p.y > g + 4) continue;
        b->on = false;
        b->p.y = g + 3;
        boom(b->p, 2.2f);
        for (int k = 0; k < NUM_HANGAR; k++) {
            float dx = b->p.x - hangar[k].at.x, dz = b->p.z - hangar[k].at.z;
            if (hangar[k].hit || dx * dx + dz * dz > 28 * 28) continue;
            hangar[k].hit = true;
            fight.standing--;
            if (fight.won || fight.dying > 0) continue;
            char t[64];
            if (fight.standing) snprintf(t, sizeof t, "A hangar has been hit! %d left.", fight.standing);
            else { fight.won = fight.lost = true; fight.left = 6; snprintf(t, sizeof t, "The last hangar has gone. They got through."); }
            gameSay(t, 4, 3);
        }
    }
}

static void palStep(float dt)
{
    static u8 look;
    const Airfield *a = airfields;
    float dx = a->x - pal.x, dz = a->z - pal.z, d2 = dx * dx + dz * dz;
    if (!(++look & 7)) pal.floor = groundHeight(pal.x + pal.v.x * 6, pal.z + pal.v.z * 6, NULL) + 220;
    if (pal.dying) fall(&pal, dt);
    else {
        steer(&pal, d2 > 900.0f * 900.0f ? fAtan2(dx, -dz) : pal.hdg, staged ? 0 : CLAMP((pal.floor + 230 - pal.y) * 0.002f, -0.10f, 0.12f), 0.12f, dt);
        if (fight.pal > 50 && (pal.smoke -= dt) <= 0) { pal.smoke = 0.15f; addPuff(along((fvec){pal.x, pal.y, pal.z}, pal.r, 2.8f), (fvec){0, 1, 0}, SMOKE, 1.1f, 1.4f); }
        if (d2 < 2200.0f * 2200.0f && !staged && !fight.won && fight.dying == 0) {
            fight.won = true; fight.left = 7;
            gameSay("Shobdon ahead! The Dakota is home. Thank you!", 6, 2);
            audioPlay(SND_CHIME, 100);
        }
    }
    axes(&pal);
    pal.x += pal.v.x * dt; pal.y += pal.v.y * dt; pal.z += pal.v.z * dt;
}

static int flying(void)                                     // raiders still to be dealt with
{
    int n = 0;
    for (int i = 0; i < nfoe; i++) n += enemy(i);
    return n;
}

static void choose(bool other)
{
    int best = -1;
    float bs = 1e9f;
    fvec p = me();
    for (int i = 0; i < nfoe; i++) {
        if (!enemy(i) || (other && i == sel)) continue;
        fvec r = sub3((fvec){foe[i].x, foe[i].y, foe[i].z}, p);
        float d = len(r), s = d * (1.6f - dot(r, fl.fwd) / (d + 1)) * (i == sel ? 0.6f : 1) * (foe[i].load ? 0.5f : foe[i].type > CELL ? 3 : 1);      // near, ahead, bombs on board, and no hopping about
        if (s < bs) bs = s, best = i;
    }
    if (best >= 0) sel = best;
}
void combatNext(void)
{
    if (setup.mission != M_SHIP || mpOn) { choose(true); return; }
    for (int k = 1; k < nfoe; k++) if (enemy((sel + k) % nfoe)) { sel = (sel + k) % nfoe; return; }      // one part after the other
}

// ---------------------------------------------------------------- flying together
static float redHdg(int team) { return team ? palHdg + 3.1415927f : palHdg; }       // the way each side faces at the start
static void enlist(int i)                                   // a CPU pilot takes off, so to speak: he appears behind his own lines
{
    Foe *e = &foe[i];
    int team = mpTeam(i), n = (i - MP_CPU) / (mpGame.rivals ? 2 : 1);
    float h = redHdg(team), out = 1900 + rand1() * 200, s = (n - 1.5f) * 130;
    static const float skill[3] = {0.9f, 0.5f, 0.2f};
    memset(e, 0, sizeof *e);
    e->on = true;
    e->type = FIGHTER;
    e->skill = skill[setup.assist] + rand1() * 0.1f;
    const Airfield *a = &airfields[setup.field];
    e->x = a->x - fSin(h) * out + fCos(h) * s; e->z = a->z + fCos(h) * out + fSin(h) * s;
    e->floor = groundHeight(e->x, e->z, NULL) + 220;
    e->y = CLAMP(a->p0 + 860 + n * 40, e->floor + 250, 2000);
    e->hdg = wrap(h);
    e->speed = 92;
    e->hp = 15;
    e->turn = n & 1 ? 1 : -1;
    e->rest = 2; e->mode = WAIT; e->t = 1.5f;
    duo[i].prey = -1; duo[i].think = 0;
    axes(e);
}

static void follow(int i, float dt)                         // somebody else's aircraft, as mp.c has it
{
    const Ship *s = &ship[i];
    Foe *e = &foe[i];
    fvec at = {e->x, e->y, e->z};
    if (!(s->flags & SF_ON)) {
        if (e->on && e->dying) boom(at, 1.6f);
        e->on = false;
        return;
    }
    if (!e->on) memset(e, 0, sizeof *e), duo[i].out = false;
    e->on = true; e->type = FIGHTER; e->mode = HUNT;
    e->x = s->x; e->y = s->y; e->z = s->z; e->hdg = s->hdg; e->pit = s->pit; e->bank = s->bank;
    e->f = s->f; e->r = s->r; e->u = s->u; e->v = s->v; e->speed = len(s->v);
    if ((s->flags & SF_DYING) && !e->dying) e->t = 12;
    e->dying = s->flags & SF_DYING;
    e->hp = 15 - s->hurt * 0.15f;
    at = (fvec){e->x, e->y, e->z};
    e->t -= dt;
    if (e->dying && !duo[i].out && e->t < 11.2f) { duo[i].out = true; bailJump(at, e->v, e->u.y > -0.2f ? e->u : (fvec){0, -1, 0}, 0.9f, false); }
    if ((e->dying || s->hurt > 60) && (e->smoke -= dt) <= 0) {
        e->smoke = 0.12f;
        addPuff(along(at, e->f, -3), (fvec){0, 1, 0}, SMOKE, e->dying ? 1.7f : 1.0f, 1.5f);
        if (e->dying) addPuff(at, e->v, FIRE, 1.4f, 0.22f);
    }
    if (!(s->flags & SF_FIRE) || e->dying) { duo[i].lit = 0; return; }
    if (duo[i].lit <= 0) audioPlayAt(SND_FOEGUNS, (int)CLAMP(112 - len(sub3(at, me())) * 0.07f, 20, 112), 100, side(at));
    float was = duo[i].lit;
    if ((duo[i].lit += dt) > 0.9f) duo[i].lit = 0;
    if ((int)(was * 14) == (int)(duo[i].lit * 14)) return;
    float g = i < MP_CPU ? aircraft[s->ac].guns * ((int)(was * 14) & 1 ? 1 : -1) : 0;
    shooter = i;
    shoot(along(along(at, e->r, g), e->f, 2.5f), e->f, e->v, 0.004f, mpFriend(i) ? OURS : THEIRS, 1);
}

static void duelStep(float dt)
{
    int cpus = mpGame.cpus * (mpGame.rivals ? 2 : 1);
    for (int i = 0; i < MAXFOE; i++) {
        Foe *e = &foe[i];
        if (i == netMe) { e->on = false; continue; }
        if (!runs(i)) follow(i, dt);
        else {
            if (i - MP_CPU >= cpus) { e->on = false; continue; }
            if (!e->on && !fight.won && (duo[i].wait -= dt) <= 0) enlist(i);
        }
        if (!enemy(i) || fight.dying > 0 || fl.crash) continue;
        fvec d = sub3((fvec){e->x, e->y, e->z}, me());
        if (dot(d, d) < 8 * 8) { mpHit(i, netMe, 31); mpHit(netMe, i, 100); }       // a collision: neither gets away with it
    }
}
static void report(void)                                    // where the CPU pilots are, for the others
{
    for (int i = MP_CPU; i < MAXFOE; i++) {
        const Foe *e = &foe[i];
        Ship *s = &ship[i];
        s->flags = !e->on ? 0 : SF_ON | (e->dying ? SF_DYING : 0) | (e->burst > 0 && !e->dying ? SF_FIRE : 0);
        s->x = e->x; s->y = e->y; s->z = e->z; s->hdg = e->hdg; s->pit = e->pit; s->bank = e->bank; s->v = e->v;
        s->hurt = CLAMP(100 - e->hp * (100 / 15.0f), 0, 100);
    }
}

void combatStruck(int k, int by, float n)
{
    if (k == netMe) { damageUs(n * (by < MP_CPU ? 1.6f : 1), false); return; }
    Foe *e = &foe[k];
    if (!e->on || e->dying || fight.won) return;
    e->hp -= n;
    if (e->mode == HUNT) e->fear += 0.25f;
    if (by < MAXFOE && rand1() > 0.6f) duo[k].prey = by, duo[k].think = 6;       // stung: now it is after him
    if (e->hp > 0) return;
    e->dying = true;
    e->t = 12; e->crew = 1; e->turn = rand1() > 0 ? 1 : -1;
    duo[k].wait = 9;
    combatLost(k);
    mpDown(k, by);
}
void combatLost(int k)
{
    if (k == netMe || !foe[k].on) return;
    fvec at = {foe[k].x, foe[k].y, foe[k].z};
    explode(at, foe[k].v, 0.7f);
    audioPlay(SND_BOOM, (int)CLAMP(110 - len(sub3(at, me())) * 0.06f, 25, 110));
}
void combatOver(bool won)
{
    if (fight.won) return;
    fight.won = true; fight.lost = !won; fight.left = 4.5f;
    gameSay(won ? "Your side has won!" : "The other side has won.", 5, won ? 2 : 1);
    audioPlay(SND_CHIME, 100);
}
bool combatFiring(void) { return firing; }

// ---------------------------------------------------------------- for the weapons
int combatFoes(void) { return nfoe; }
int combatChosen(void) { return sel; }
bool foeAt(int i, fvec *at, fvec *v) { const Foe *e = &foe[i]; *at = (fvec){e->x, e->y, e->z}; *v = e->v; return enemy(i); }
bool foeBig(int i) { return foe[i].type >= CELL; }
float foeGap(int i, fvec p) { return foe[i].type >= CELL ? giantPartGap(i - PART0, p) : len(sub3((fvec){foe[i].x, foe[i].y, foe[i].z}, p)) - (foe[i].type == BOMBER ? 6.8f : 3.7f); }
void foeHit(int i, float n, fvec at, bool counts)
{
    fight.hits += counts;
    if (counts || !(g_frame & 3)) addPuff(at, foe[i].v, SPARK, 0.8f, 0.25f);
    damageFoe(&foe[i], n, at);
}
void foeCold(int i, float secs) { if (foe[i].cold < secs) foe[i].cold = secs; }
void foePull(int i, fvec to, float step)
{
    Foe *e = &foe[i];
    if (e->type >= CELL) return;                            // (too heavy)
    fvec d = sub3(to, (fvec){e->x, e->y, e->z});
    float l = len(d) + 0.1f, k = step < l ? step / l : 1;
    e->x += d.x * k; e->y += d.y * k; e->z += d.z * k;
}
void combatShoot(fvec from, fvec dir, int punch) { shooter = netMe; shoot(from, dir, fl.v, 0.003f, OURS, punch); fight.shots++; }
void combatBlast(fvec p, float size) { boom(p, size); }
void combatPuff(fvec p, fvec v, bool fire, float size, float life) { addPuff(p, v, fire ? FIRE : SMOKE, size, life); }

static struct { fvec p; float t, vy; } flare[NET_PLAYERS];
void combatFlare(fvec at, int player) { flare[player].p = at; flare[player].t = 10; flare[player].vy = 45; }
void combatTrail(int slot, fvec at, int player, float dt)
{
    static float due[NET_PLAYERS];
    if (slot >= NET_PLAYERS || (due[slot] -= dt) > 0) return;
    due[slot] = 0.2f;
    addPuff(at, (fvec){wx.vx, 0.3f, wx.vz}, DYE + player, 3.0f, 4.0f);
}

static void puffStep(int vb)
{
    float dt = vb / 60.0f;
    for (int i = 0; i < npuff; i++) {
        Puff *q = &puff[i];
        q->x += q->vx * vb; q->y += q->vy * vb; q->z += q->vz * vb;
        if ((q->age += vb) >= q->life || q->age > 240) puff[i--] = puff[--npuff];
    }
    for (int i = 0; i < NET_PLAYERS; i++) {                 // up it goes, and slowly down again
        if (flare[i].t <= 0) continue;
        flare[i].t -= dt;
        flare[i].vy += (-4 - flare[i].vy) * CLAMP(dt * 0.9f, 0, 1);
        flare[i].p.x += wx.vx * dt; flare[i].p.y += flare[i].vy * dt; flare[i].p.z += wx.vz * dt;
        if (flare[i].vy > 6 && !(g_frame & 3)) addPuff(flare[i].p, (fvec){wx.vx, 0, wx.vz}, SMOKE, 0.8f, 1.4f);
    }
}

// ---------------------------------------------------------------- our own wreck
#define SHARDS 10
static struct { fvec p, v; s16 turn, rate; int size; } shard[SHARDS];       // pieces that fly off; size in 1/16 m
static struct { float big, due, trail; int blasts; bool falls; } pyre;
static fvec anyway(float s, float up) { return (fvec){rand1() * s, up, rand1() * s}; }
static fvec aboard(fvec p) { return along(along(p, fl.fwd, rand1() * fl.ac->len * 0.3f), fl.right, rand1() * fl.ac->span * 0.22f); }
static void burst(fvec p, float size, int smoke)            // like explode, but there is ground below: everything goes up
{
    for (int i = 0; i < 24; i++) {
        bool dark = i < smoke, hot = i > 14;
        fvec v = hot ? anyway(32, 16 + rand1() * 13) : anyway(10 * size, (dark ? 8 : 5) * size * (1 + 0.8f * rand1()));
        addPuff(along(p, v, 0.08f), v, dark ? SMOKE : hot ? SPARK : FIRE, hot ? 0.7f : 5 * size, (dark ? 2.6f : 0.8f) + rand1() * 0.25f);
    }
}

void combatWreck(fvec v)
{
    const Aircraft *a = fl.ac;
    float V = len(v), size = pyre.big = 0.7f + (a->jets ? a->len : a->span) * 0.055f;
    bool slow = V < 9;
    if (!combatOn() && !mpOn) trafficForget();              // the smoke goes where the recorded circuit was (the racers are in the other half)
    fight.wreck = slow || (a->glider && !combatOn()) ? WRECK_DUST : WRECK_FIRE;
    fl.rpm = 0;
    pyre.trail = 0;
    fl.v = (fvec){0, 0, 0};
    pyre.falls = fl.agl > 1.5f;
    if (pyre.falls) { if (!slow) fl.v = (fvec){v.x * -7 / V, 0, v.z * -7 / V}; }     // off the wall and down, not into it
    else if (!slow) {                                       // the wheels are gone, and it lies on one wing
        fl.gearPos = 0;
        fl.y += a->gear[1].z * 0.7f;
        fvec r = fl.right;
        fl.right = along(r, fl.up, -0.16f); fl.up = along(fl.up, r, 0.16f);
    }
    fvec p = me();
    for (int i = 0; i < SHARDS; i++) {
        shard[i].p = p;
        shard[i].v = along(anyway(9, 8 + 7 * rand1()), v, 0.3f);
        shard[i].rate = (s16)(rand1() * 1500);
        shard[i].size = slow ? 0 : (int)((9 + 5 * rand1()) * size);
    }
    pyre.blasts = pyre.due = 0;
    if (fight.wreck == WRECK_FIRE) {
        burst(p, size, 0);
        pyre.blasts = 3; pyre.due = 0.2f;
        audioPlayAt(SND_BOOM, 127, 72, 64);
    } else for (int i = 0; i < 14; i++) {
        float s = slow ? 0.5f * size : size;
        fvec w = anyway(7 * s, 2 * s);
        addPuff(along(p, w, 0.06f), w, DUST, 3.4f * s, 1.9f + rand1() * 0.4f);
    }
}

static void burn(float dt)
{
    bool fire = fight.wreck == WRECK_FIRE;
    if (pyre.falls) {
        float g = groundHeight((float)fl.x, (float)fl.z, NULL) + 0.7f;
        fl.v.y -= 9.8f * dt;
        fl.x += fl.v.x * dt; fl.y += fl.v.y * dt; fl.z += fl.v.z * dt;
        if ((float)fl.y <= g) { fl.y = g; fl.v = (fvec){0, 0, 0}; pyre.falls = false; if (fire) pyre.blasts++, pyre.due = 0; }
        fl.agl = (float)fl.y - g;
    }
    fvec p = me();
    if (pyre.blasts && (pyre.due -= dt) <= 0) {             // the rest of the fuel, and what hangs under the wings
        pyre.blasts--;
        pyre.due = 0.35f + 0.25f * rand1();
        burst(aboard(p), pyre.big * 0.65f, 6);
        audioPlayAt(SND_BOOM, 105, 95 + (int)(rand1() * 15), 64 + (int)(rand1() * 25));
    }
    if (fire && (pyre.trail -= dt) <= 0) {
        pyre.trail = 0.15f;
        addPuff(p, (fvec){wx.vx * 0.5f + rand1(), 5, wx.vz * 0.5f + rand1()}, SMOKE, 3.6f * pyre.big, 4.0f);
        addPuff(aboard(p), (fvec){0, 3, 0}, FIRE, 2.4f * pyre.big, 0.5f);
    }
    for (int i = 0; i < SHARDS; i++) {
        fvec *q = &shard[i].p, *v = &shard[i].v;
        float g = fl.groundY - (q->x - p.x) * fl.groundN.x - (q->z - p.z) * fl.groundN.z + 0.15f;       // (near enough on any slope)
        v->y -= 9.8f * dt;
        *q = along(*q, *v, dt);
        shard[i].turn += (int)(shard[i].rate * 60 * dt);
        if (q->y > g) { if (fire && i < 4 && !(g_frame & 3)) addPuff(*q, (fvec){0, 1, 0}, SMOKE, 1.0f, 0.9f); continue; }
        q->y = g;
        *v = v->y < -3 ? (fvec){v->x * 0.5f, v->y * -0.3f, v->z * 0.5f} : (fvec){0, 0, 0};
        shard[i].rate = v->y > 0 ? shard[i].rate / 2 : 0;
    }
}
void combatAfter(float dt, int vb) { if (fight.wreck) { burn(dt); puffStep(vb); } }

void combatStep(float dt, int vb, bool trigger)
{
    static float sinceShot;
    static u8 look;
    if (!combatOn()) { if (fight.wreck) combatAfter(dt, vb); else if (mpOn) puffStep(vb); return; }
    fvec p = me();
    // --- raids
    if (mpOn) duelStep(dt);
    else if (setup.mission == M_SHIP && !staged) giantStep(dt);
    else if (!staged && !flying() && !fight.won && fight.dying == 0) {
        bool bombs = false;                                 // still falling?
        for (int i = 0; i < MAXBOMB; i++) bombs |= bomb[i].on;
        if (setup.mission != M_RAIDS && fight.wave == fight.waves) {
            if (!bombs) {
                fight.won = true; fight.left = 5;
                gameSay(setup.mission == M_DEFEND ? "The sky is clear. Shobdon is safe!" : setup.mission == M_ESCORT ? "They have had enough. The Dakota is safe!" : "The sky is clear. Well flown!", 5, 2);
                audioPlay(SND_CHIME, 100);
            }
        } else if ((nextWave -= dt) <= 0) {
            int w = fight.wave++;
            Wave now = wave[w < fight.waves ? w : fight.waves - 3 + (w - fight.waves) % 3];
            if (setup.mission == M_RAIDS) now.skill = w < 14 ? w * 0.09f : 1.25f;
            for (int i = 0; i < now.bombers; i++) spawn(BOMBER, now.skill, i);
            for (int i = 0; i < now.fighters; i++) spawn(FIGHTER, now.skill, i + now.bombers);
            announce(&now);
            nextWave = setup.mission == M_ESCORT ? 14 : 5.5f;
            fight.hurt = fight.hurt > 25 ? fight.hurt - 25 : 0;     // the ground crew are very quick
            if (w) armsRefill();
            choose(false);
        }
    }
    if (fight.won && fight.left > 0) fight.left -= dt;
    for (int i = 0; i < nfoe; i++) {
        Foe *e = &foe[i];
        if (!e->on || !runs(i) || e->type >= CELL) continue;
        if (((look + i) & 7) == 0) e->floor = groundHeight(e->x + e->v.x * 2, e->z + e->v.z * 2, NULL) + 220;
        if (e->dying) fall(e, dt); else think(e, i, dt);
        if (!e->on) continue;
        axes(e);
        e->x += e->v.x * dt; e->y += e->v.y * dt; e->z += e->v.z * dt;
    }
    look++;
    bombsStep(dt);
    if (pal.on) palStep(dt);
    if (mpOn && mpHost()) report();
    if (!enemy(sel)) choose(false);
    // --- our guns
    const Foe *e = &foe[sel];
    aimOk = enemy(sel);
    aimIn = false;
    if (aimOk) {
        const Arm *a = &arms[armsNow()];
        aimDir = leadBy(p, fl.v, (fvec){e->x, e->y, e->z}, e->v, &aimRange, a->speed ? 1.0f / a->speed : 0);
        aimIn = aimRange < a->reach && dot(aimDir, fl.fwd) > armsCone(bear[setup.assist]);
        dbgAim[0] = (int)(dot(aimDir, fl.right) * 4096); dbgAim[1] = (int)(dot(aimDir, fl.up) * 4096); dbgAim[2] = (int)(dot(aimDir, fl.fwd) * 4096);
    }
    dbgAim[3] = aimOk ? (int)aimRange : -1;
    if (aimOk && setup.assist && !combatLooming() && aimRange < 900 && fight.dying == 0 && !fl.crash && dot(aimDir, fl.fwd) > 0.985f) {
        // a D-pad is a blunt tool: within ten degrees the nose settles on the ring by itself, a few degrees a second at most
        fvec w = cross(fl.fwd, aimDir);
        float l = len(w), k = setup.assist == 2 ? 1.3f : 0.8f, top = setup.assist == 2 ? 0.075f : 0.04f;
        if (l * k > top) k = top / l;
        k *= dt;
        w = (fvec){w.x * k, w.y * k, w.z * k};
        float was = fl.fwd.y;
        fl.fwd = along(fl.fwd, cross(w, fl.fwd), 1); fl.up = along(fl.up, cross(w, fl.up), 1);
        fl.right = along(fl.right, cross(w, fl.right), 1); fl.v = along(fl.v, cross(w, fl.v), 1);
        fl.hold += fl.fwd.y - was;
    }
    if (fight.dying > 0 || fl.crash || fight.won) trigger = false;
    trigger = armsStep(dt, trigger);
    if (fight.jam) { trigger = false; if (fight.heat < 0.35f) fight.jam = false; }
    audioGuns(trigger);
    fight.heat = CLAMP(fight.heat + (trigger ? dt * (1 / 5.0f) : -dt * (1 / 3.0f)), 0, 1);
    if (fight.heat >= 1 && !fight.jam) { fight.jam = true; gameToast("Guns too hot"); }
    sinceShot += dt;
    firing = trigger;
    if (trigger && sinceShot >= 0.064f) {
        sinceShot = 0;
        shooter = netMe;
        fvec dir = aimIn ? aimDir : fl.fwd;
        static u8 turn_;                                    // two pairs at a time: with more on board they take turns, and hit harder
        float x = 0;
        int n = armsGuns(0, &x), shown = n > 2 ? 2 : n, punch = (fl.ac->punch ? fl.ac->punch : 1) * n / (shown ? shown : 1);
        for (int k = 0; k < shown; k++) {
            armsGuns(turn_++ % n, &x);
            for (int s = -1; s <= 1; s += 2) {
                fvec g = along(along(p, fl.right, s * x), fl.up, -0.4f);
                float t = s * x / (aimIn ? aimRange + 1 : 250);       // both streams meet at the target
                shoot(along(g, fl.fwd, 2.5f), along(dir, fl.right, -t), fl.v, 0.0035f, OURS, punch);
                fight.shots++;
            }
        }
    }
    if (mpOn) stepDuel(vb); else stepRounds(vb);
    puffStep(vb);
    bailStep(dt);
    static float trail;
    if (fight.wreck) burn(dt);
    else if ((fight.hurt > 60 || fight.dying > 0) && (trail -= dt) <= 0) {
        trail = 0.12f;
        addPuff(along(p, fl.fwd, -2), (fvec){0, 1, 0}, SMOKE, fight.dying > 0 ? 1.8f : 0.9f, 1.4f);
        if (fight.dying > 0) addPuff(along(p, fl.fwd, 2), fl.v, FIRE, 1.3f, 0.2f);
    }
}

bool combatTarget(Target *t)
{
    const Foe *e = &foe[sel];
    memset(t, 0, sizeof *t);
    if ((!e->on || e->dying) && pal.on && !pal.dying) {     // nobody about: stay with the Dakota
        t->on = true;
        t->x = pal.x; t->y = pal.y; t->z = pal.z;
        strcpy(t->name, "Dakota");
        return true;
    }
    if (!enemy(sel)) return false;
    t->on = true;
    t->x = e->x; t->y = e->y; t->z = e->z;
    strcpy(t->name, mpOn ? mpName(sel) : foeName[e->type]);
    return true;
}

float combatPower(void)
{
    const Foe *e = &foe[sel];
    float want = 104;                                       // fast enough to fight, slow enough to turn
    if (aimOk && aimRange < 800 && dot(aimDir, fl.fwd) > 0.75f) want = CLAMP(e->speed + (aimRange - 200) * 0.10f, 72, 125);
    else if (aimOk && aimRange > 1800) want = 125;
    else if (!aimOk && pal.on && !pal.dying) {              // keep the Dakota company
        fvec r = sub3((fvec){pal.x, pal.y, pal.z}, me());
        want = CLAMP(pal.speed + (dot(r, pal.f) - 60) * 0.05f, 62, 120);
    }
    if (want < fl.ac->vs1 * 1.3f) want = fl.ac->vs1 * 1.3f;
    float v = len(fl.v);
    return CLAMP(0.62f + (want - v) * 0.06f, 0, 1);
}

bool combatWatched(void)
{
    fvec p = me();
    for (int i = 0; i < nfoe; i++) {
        const Foe *e = &foe[i];
        if (!enemy(i) || e->type != FIGHTER || e->mode != HUNT || e->pal || (mpOn && runs(i) && duo[i].prey != netMe)) continue;
        fvec r = sub3(p, (fvec){e->x, e->y, e->z});
        float d = len(r);
        if (d < 520 && dot(r, e->f) > d * 0.94f && dot(r, fl.fwd) > d * 0.3f) return true;
    }
    return false;
}

bool combatBlip(int i, float *x, float *z, float *h, bool *chosen)
{
    if (!combatOn() || i >= nfoe) return false;
    const Foe *e = &foe[i];
    if (i >= PART0 && giant.on && !mpOn) { *x = i == PART0 ? giant.x : 1e9f; *z = giant.z; *h = giant.hdg; *chosen = sel >= PART0; return true; }        // one mark for all of the airship
    *x = enemy(i) ? e->x : 1e9f; *z = e->z; *h = e->hdg; *chosen = i == sel;
    return true;
}

bool combatFriend(float *x, float *z, float *h)
{
    *x = pal.x; *z = pal.z; *h = pal.hdg;
    return pal.on && !pal.dying;
}

int combatPoints(void)
{
    int acc = fight.shots ? fight.hits * 100 / fight.shots : 0;
    float part = fight.total ? (float)fight.down / fight.total : 0;
    bool home = fight.won && !fight.lost;
    if (setup.mission == M_DEFEND) return CLAMP((int)(part * 45 + (home ? fight.standing * 10 + (100 - fight.hurt) * 0.15f : 0)), 0, home ? 100 : 24);
    if (setup.mission == M_ESCORT) return CLAMP((int)(part * 30 + (home ? (100 - fight.pal) * 0.6f + (100 - fight.hurt) * 0.1f : 0)), 0, home ? 100 : 24);
    if (setup.mission == M_RAIDS) return fight.score;
    return CLAMP(60 * fight.down / (fight.total ? fight.total : 1) + CLAMP(acc, 0, 20) * fight.down / (fight.total ? fight.total : 1) + (fight.won ? (int)((100 - fight.hurt) * 0.2f) : 0), 0, 100);
}

int combatTip(char *b, int n)                               // returns the tone
{
    #define SAY(t, ...) do { snprintf(b, n, __VA_ARGS__); return t; } while (0)
    if (fight.dying > 0 || fight.won) return 0;
    if (!flying()) {
        if (armsCount() > 1 && !mpOn && fight.wave < 2) SAY(0, "Hold *Y* and press *A* or *B* to change weapons.");
        if (pal.on) SAY(0, "Stay close to the Dakota. The arrow shows where it is.");
        return 0;
    }
    const char *back = setup.invert ? "Up" : "Down";
    if (combatWatched()) SAY(1, "One is behind you! Hold *Left* or *Right*, then *%s*, to turn hard.", back);
    int w = mpOn ? -1 : armsTip(b, n, aimRange, aimOk ? dot(aimDir, fl.fwd) : 0, aimIn);
    if (w > 0) return w;                                    // (0: only if there is nothing better to say)
    if (fight.jam && armsNow() == ARM_GUNS) SAY(1, "The guns are too hot. Let go of *A* for a moment.");
    if (!aimOk) return 0;
    float ahead = dot(aimDir, fl.fwd);
    if (aimRange > 900 || ahead < 0.8f) {
        if (ahead < 0.8f) SAY(0, "Turn the way the arrow points. Hold *B* to see where it is.");
        SAY(0, "Fly towards the arrow.");
    }
    if (!w) return 0;
    if (aimIn) SAY(2, "On target! Hold *A* to fire.");
    if (aimRange > 750 && armsNow() == ARM_GUNS) SAY(0, "Get closer: the guns reach about 800 yards.");
    SAY(0, "Steer until the small ring sits on your gunsight.");
    #undef SAY
}

// ---------------------------------------------------------------- drawing
static inline void v3(int x, int y, int z) { GFX_VERTEX16 = (u16)x | (u32)y << 16; GFX_VERTEX16 = (u16)z; }

static bool inView(fvec p, float r, float *depth)
{
    float dx = p.x - FX2F(cam.pos.x), dy = p.y - FX2F(cam.pos.y), dz = p.z - FX2F(cam.pos.z);
    float d = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096), s = fabsf(dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096);
    *depth = d;
    return d > -r && s < d * 0.72f * 4096 / cam.fovScale + r * 1.3f;
}

void billboard(int x, int y, int z, int s, bool tex)
{
    int rx = cam.side[0] * s >> 12, ry = cam.side[1] * s >> 12, rz = cam.side[2] * s >> 12, ux = cam.top[0] * s >> 12, uy = cam.top[1] * s >> 12, uz = cam.top[2] * s >> 12;
    if (tex) GFX_TEX_COORD = TEXTURE_PACK(0, 0);
    v3(x - rx + ux, y - ry + uy, z - rz + uz);
    if (tex) GFX_TEX_COORD = TEXTURE_PACK(0, 1023);
    v3(x - rx - ux, y - ry - uy, z - rz - uz);
    if (tex) GFX_TEX_COORD = TEXTURE_PACK(1023, 1023);
    v3(x + rx - ux, y + ry - uy, z + rz - uz);
    if (tex) GFX_TEX_COORD = TEXTURE_PACK(1023, 0);
    v3(x + rx + ux, y + ry + uy, z + rz + uz);
}

void combatDraw(void)
{
    if (!combatOn() && !mpOn && !fight.wreck) return;
    float depth;
    for (int i = mpOn ? MP_CPU : 0; i < nfoe; i++) {        // (mp.c draws the other players)
        const Foe *e = &foe[i];
        if (e->on && e->type < CELL && inView((fvec){e->x, e->y, e->z}, 14, &depth) && depth < 2600) foeDraw(e->type == BOMBER ? 11 : mpOn && !mpTeam(i) ? 7 : 10, e->x, e->y, e->z, e->r, e->u, e->f, depth < 700, 31);
    }
    if (pal.on && inView((fvec){pal.x, pal.y, pal.z}, 18, &depth) && depth < 3200) foeDraw(15, pal.x, pal.y, pal.z, pal.r, pal.u, pal.f, depth < 800, 31);
    if (giant.on && !mpOn && inView((fvec){giant.x, giant.y, giant.z}, 125, &depth) && depth < 8000) giantDraw(depth);
    bailDraw();
    // everything else in units of 1/16 m from the camera
    s32 cx = cam.pos.x >> 4, cy = cam.pos.y >> 4, cz = cam.pos.z >> 4;      // 1/256 m
    MATRIX_PUSH = 0;
    MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16);
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(24) | BIT(13));
    GFX_BEGIN = GL_TRIANGLES;                               // tracers: triangles without width come out as lines
    for (int i = 0; i < nrnd; i++) {
        const Round *b = &rnd[i];
        int x = (b->x - cx) >> 4, y = (b->y - cy) >> 4, z = (b->z - cz) >> 4;
        if (x > 28000 || x < -28000 || y > 28000 || y < -28000 || z > 28000 || z < -28000) continue;
        GFX_COLOR = b->kind == OURS ? RGB15(31, 30, 18) : RGB15(31, 17, 6);
        int tx = (b->vx * 3) >> 6, ty = (b->vy * 3) >> 6, tz = (b->vz * 3) >> 6;       // about 10 m long
        v3(x, y, z); v3(x - tx, y - ty, z - tz); v3(x - tx, y - ty, z - tz);
    }
    objReset();
    setObjTex(TEX_CLOUD);
    for (int i = 0; i < npuff; i++) {
        const Puff *q = &puff[i];
        int x = (q->x - cx) >> 4, y = (q->y - cy) >> 4, z = (q->z - cz) >> 4;
        if (x > 28000 || x < -28000 || y > 28000 || y < -28000 || z > 28000 || z < -28000) continue;
        int k = q->age * 256 / q->life, near = -((x >> 4) * cam.b[0] + (y >> 4) * cam.b[1] + (z >> 4) * cam.b[2]) >> 12;       // metres in front
        if (near < 2) continue;
        int s = q->size * 2, a;
        if (q->kind >= DYE) {
            s += s * k >> 7;
            a = 24 - (k * 23 >> 8);
            GFX_COLOR = mulColour(objTint, q->kind == DUST ? RGB15(20, 17, 12) : mpColour[q->kind - DYE]);
        } else if (q->kind == SMOKE) {
            s += s * k >> 7;
            a = 25 - (k * 24 >> 8);
            GFX_COLOR = mulColour(objTint, k < 40 ? RGB15(8, 8, 8) : k < 130 ? RGB15(12, 12, 13) : RGB15(16, 16, 17));
        } else if (q->kind == FIRE) {
            s += s * k >> 8;
            a = 31 - (k * k * 26 >> 16);
            GFX_COLOR = k < 60 ? RGB15(31, 29, 14) : k < 140 ? RGB15(31, 21, 5) : RGB15(26, 10, 3);
        } else { a = 31; s -= s * k >> 9; GFX_COLOR = RGB15(31, 28, 12); }
        if (near < 14 && q->kind != SPARK) a = a * near / 14;       // do not fill the windscreen
        if (a < 1) continue;
        glPolyFmt(POLY_ALPHA(a) | POLY_CULL_NONE | POLY_FOG | POLY_ID(q->kind == SMOKE || q->kind >= DYE ? 22 : 23));
        GFX_BEGIN = GL_QUADS;
        billboard(x, y, z, s, true);
    }
    if (fight.wreck) {                                      // plates that tumble
        static const u16 col[4] = {RGB15(26, 26, 27), RGB15(6, 6, 6), RGB15(15, 15, 16), RGB15(10, 9, 8)};
        objReset();
        GFX_TEX_FORMAT = 0;
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25));
        for (int i = 0; i < SHARDS; i++) {
            int x = ((s32)(shard[i].p.x * 256) - cx) >> 4, y = ((s32)(shard[i].p.y * 256) - cy) >> 4, z = ((s32)(shard[i].p.z * 256) - cz) >> 4;
            if (!shard[i].size || x > 28000 || x < -28000 || y > 28000 || y < -28000 || z > 28000 || z < -28000) continue;
            int t = shard[i].turn, c = cosLerp(t), s = sinLerp(t), c2 = cosLerp(t * 2 + i * 5000), s2 = sinLerp(t * 2 + i * 5000), w = shard[i].size, h = i & 1 ? w / 3 : w * 2 / 3;
            int ax = c * w >> 12, az = s * w >> 12, bx = (-s * s2 >> 12) * h >> 12, by = c2 * h >> 12, bz = (c * s2 >> 12) * h >> 12;
            GFX_COLOR = mulColour(objTint, col[i & 3]);
            GFX_BEGIN = GL_QUADS;
            v3(x - ax - bx, y - by, z - az - bz); v3(x + ax - bx, y - by, z + az - bz); v3(x + ax + bx, y + by, z + az + bz); v3(x - ax + bx, y + by, z - az + bz);
            polyCount++;
        }
    }
    for (int i = 0; i < NET_PLAYERS && mpOn; i++) {         // signal flares: never smaller than a few pixels
        if (flare[i].t <= 0 || !inView(flare[i].p, 20, &depth) || depth > 9000 || depth < 2) continue;
        float k = depth > 1600 ? 1600 / depth : 1;          // (as far as the units go)
        int x = (int)((flare[i].p.x - FX2F(cam.pos.x)) * 16 * k), y = (int)((flare[i].p.y - FX2F(cam.pos.y)) * 16 * k), z = (int)((flare[i].p.z - FX2F(cam.pos.z)) * 16 * k);
        int s = (int)((2.0f + depth * 0.034f) * 16 * k) + (int)(sceneClock * 5 & 7);
        int a = flare[i].t < 2 ? 1 + (int)(flare[i].t * 14) : 29;
        objReset();
        setObjTex(TEX_CLOUD);
        glPolyFmt(POLY_ALPHA((a >> 1) + 2) | POLY_CULL_NONE | POLY_ID(22));
        GFX_COLOR = mpColour[i];
        GFX_BEGIN = GL_QUADS;
        billboard(x, y, z, s, true);
        GFX_TEX_FORMAT = 0;                                 // a star with four points
        for (int q = 0; q < 2; q++) {
            int l = q ? s * 5 >> 3 : s * 5 >> 2, w = q ? s >> 2 : s * 3 >> 3;
            glPolyFmt(POLY_ALPHA(a) | POLY_CULL_NONE | POLY_ID(23 + q));
            GFX_COLOR = q ? RGB15(31, 31, 29) : mpColour[i];
            GFX_BEGIN = GL_QUADS;
            #define TIP(a_, b_) v3(x + ((cam.r[0] * (a_) + cam.u[0] * (b_)) >> 12), y + ((cam.r[1] * (a_) + cam.u[1] * (b_)) >> 12), z + ((cam.r[2] * (a_) + cam.u[2] * (b_)) >> 12))
            TIP(0, l); TIP(-w, 0); TIP(0, -l); TIP(w, 0);
            TIP(-l, 0); TIP(0, -w); TIP(l, 0); TIP(0, w);
            #undef TIP
        }
        polyCount += 5;
    }
    objReset();
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25) | BIT(13));
    GFX_COLOR = mulColour(objTint, RGB15(5, 6, 5));
    GFX_BEGIN = GL_QUADS;
    for (int i = 0; i < MAXBOMB; i++) {
        if (!bomb[i].on || !inView(bomb[i].p, 2, &depth) || depth > 1700) continue;
        billboard((int)((bomb[i].p.x - FX2F(cam.pos.x)) * 16), (int)((bomb[i].p.y - FX2F(cam.pos.y)) * 16), (int)((bomb[i].p.z - FX2F(cam.pos.z)) * 16), 7 + (int)(depth * 0.05f), false);
    }
    MATRIX_POP = 1;
    // distant raiders are smaller than a pixel: keep them in sight as dark specks, with a mark above the ones the arrow does not follow
    objReset();
    GFX_TEX_FORMAT = 0;
    MATRIX_PUSH = 0;
    MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64);     // 1/4 m units
    // burning hangars: columns of smoke that lean with the wind
    setObjTex(TEX_CLOUD);
    static const u8 grey[4] = {4, 7, 10, 13};
    for (int i = 0; i < NUM_HANGAR; i++) {
        const fvec q = hangar[i].at;
        if (!hangar[i].hit || !q.y || !inView((fvec){q.x, q.y + 60, q.z}, 110, &depth) || depth > 7000) continue;
        for (int k = 0; k < 10; k++) {
            int age = (sceneClock + k * 77 + i * 19) % 770;
            float a = age * (1 / 770.0f), up = a * (190 - a * 60);
            int x = (int)((q.x + wx.vx * a * 12 - FX2F(cam.pos.x)) * 4), y = (int)((q.y + up - FX2F(cam.pos.y)) * 4), z = (int)((q.z + wx.vz * a * 12 - FX2F(cam.pos.z)) * 4);
            int c = grey[(int)(a * 3.99f)], al = age < 60 ? 10 + age / 3 : 30 - (int)(a * 29);
            GFX_COLOR = mulColour(objTint, RGB15(c, c, c));
            glPolyFmt(POLY_ALPHA(al < 1 ? 1 : al) | POLY_CULL_NONE | POLY_FOG | POLY_ID(22));
            GFX_BEGIN = GL_QUADS;
            billboard(x, y, z, 34 + (int)(a * 70), true);
        }
        for (int k = 0; k < 3 && depth < 3000; k++) {       // flames through the roof
            int t = (sceneClock * 5 + k * 85) & 255;
            int x = (int)((q.x + (k - 1) * 6 - FX2F(cam.pos.x)) * 4), y = (int)((q.y + t * 0.03f - FX2F(cam.pos.y)) * 4), z = (int)((q.z + (k & 1) * 5 - FX2F(cam.pos.z)) * 4);
            GFX_COLOR = t < 90 ? RGB15(31, 27, 10) : RGB15(31, 17, 4);
            glPolyFmt(POLY_ALPHA(30 - (t * 22 >> 8)) | POLY_CULL_NONE | POLY_FOG | POLY_ID(23));
            GFX_BEGIN = GL_QUADS;
            billboard(x, y, z, 26 - (t >> 5), true);
        }
    }
    objReset();
    GFX_TEX_FORMAT = 0;
    for (int i = mpOn ? MP_CPU : 0; i <= nfoe; i++) {       // (the last one is the Dakota)
        const Foe *e = i < nfoe ? &foe[i] : &pal;
        if (!e->on || !inView((fvec){e->x, e->y, e->z}, 5, &depth) || depth > 7000 || depth < 60) continue;
        int x = ((s32)(e->x * 256) - cx) >> 6, y = ((s32)(e->y * 256) - cy) >> 6, z = ((s32)(e->z * 256) - cz) >> 6, px = (int)(depth * (4 / 183.0f) * 4096 / cam.fovScale * 16);
        if (depth > 900) {
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25) | BIT(13));
            GFX_COLOR = mulColour(objTint, RGB15(6, 7, 8));
            GFX_BEGIN = GL_QUADS;
            billboard(x, y, z, 1 + (px * (e->type != FIGHTER ? 18 : 12) >> 8), false);
        }
        if (i == sel || e->dying || staged) continue;
        glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(26) | BIT(13));
        GFX_COLOR = i == nfoe || !enemy(i) ? RGB15(8, 24, 31) : RGB15(31, 10, 6);
        GFX_BEGIN = GL_TRIANGLES;
        int w = 1 + (px * 3 >> 4), up = (px * 6 >> 4) + 16;
        #define AT(a_, b_) v3(x + ((cam.r[0] * (a_) + cam.u[0] * (b_)) >> 12), y + ((cam.r[1] * (a_) + cam.u[1] * (b_)) >> 12), z + ((cam.r[2] * (a_) + cam.u[2] * (b_)) >> 12))
        AT(0, up); AT(w, up + w * 2); AT(-w, up + w * 2);
        #undef AT
    }
    MATRIX_POP = 1;
}

// The gyro gunsight: a small ring where the guns have to point to hit the target, and (outside the cockpit, which has its own) a
// cross where they do point.  Both sit at a fixed small distance from the eye.
void combatSight(bool cross)
{
    if (!combatOn() || fight.dying > 0 || fight.won || fl.crash) return;
    MATRIX_PUSH = 0;
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(27));
    #define UNIT 1024                                       // vertex units to the sight, 4 m; one screen pixel is 5.6 of them
    #define SPOT(dir) int ox = (int)((dir).x * UNIT), oy = (int)((dir).y * UNIT), oz = (int)((dir).z * UNIT)
    #define PT(a_, b_) v3(ox + ((cam.r[0] * (a_) + cam.u[0] * (b_)) >> 12), oy + ((cam.r[1] * (a_) + cam.u[1] * (b_)) >> 12), oz + ((cam.r[2] * (a_) + cam.u[2] * (b_)) >> 12))
    if (aimOk && aimRange < 1100 && dot(aimDir, fl.fwd) > 0.2f) {
        SPOT(aimDir);
        GFX_COLOR = aimIn ? RGB15(8, 31, 8) : RGB15(31, 24, 5);
        GFX_BEGIN = GL_QUAD_STRIP;
        for (int i = 0; i <= 10; i++) {
            int a = i * 3277, s = sinLerp(a), k = cosLerp(a);
            PT(s * 31 >> 12, k * 31 >> 12); PT(s * 22 >> 12, k * 22 >> 12);
        }
        GFX_BEGIN = GL_QUADS;
        PT(-5, 5); PT(-5, -5); PT(5, -5); PT(5, 5);
    }
    if (cross) {
        SPOT(fl.fwd);
        GFX_COLOR = RGB15(31, 31, 31);
        GFX_BEGIN = GL_QUADS;
        PT(-34, 3); PT(-34, -3); PT(-12, -3); PT(-12, 3);
        PT(12, 3); PT(12, -3); PT(34, -3); PT(34, 3);
        PT(-3, -12); PT(-3, -34); PT(3, -34); PT(3, -12);
    }
    MATRIX_POP = 1;
}
