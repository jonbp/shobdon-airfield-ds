// Weapons: what hangs under the wings, and what becomes of it.  Machine guns and their rounds stay in combat.c.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arms.h"
#include "audio.h"
#include "mp.h"
#include "textures.h"
#include "world.h"

#define FRESH 20
#define MAX(a, b) ((a) > (b) ? (a) : (b))
const Arm arms[NUM_ARM] = {
    {"Nothing", "None", "An empty place weighs nothing."},
    {"Machine guns", "Guns", "They never run out, but they get hot. More pods hit harder.", 35, 0, 4, 1, 0, 0, 750, 800},
    {"Cannon", "Cannon", "Heavy shells: each does four times the damage of a bullet.", 90, 40, 10, 4, 0, 0, 800, 800},
    {"Rockets", "Rockets", "They fly straight and explode. Fire a little ahead of the target.", 60, 6, 14, 20, 11, 0, 900, 420},
    {"Homing missiles", "Homing", "Point at a raider until the ring is green, fire, and turn away.", 85, 2, 40, 26, 11, 0, 2200, 300},
    {"Swarm missiles", "Swarm", "Hold A for a cloud of tiny missiles. Each finds its own way.", 70, 12, 6, 5, 7, 0, 1500, 240},
    {"Bombs", "Bombs", "Fly over the target and let go. An enormous bang.", 115, 1, 24, 95, 48, 0, 0, 0},
    {"Air mines", "Mines", "They hang behind you on a parachute and drift towards raiders.", 45, 3, 30, 40, 45, 0, 0, 0},
    {"Laser", "Laser", "Hits at once, so there is no need to aim ahead. Recharges itself.", 100, 0, 0, 26, 0, 26, 900, 0},
    {"Plasma", "Plasma", "Slow green fireballs that burn everything near them.", 120, 0, 16, 11, 14, 9, 900, 330},
    {"Tesla coil", "Tesla", "Lightning that jumps to raiders close by. No aiming at all.", 140, 0, 0, 15, 0, 24, 380, 0},
    {"Freeze ray", "Freeze", "An iced-up raider is slow, cannot turn and cannot shoot.", 90, 0, 0, 5, 0, 20, 800, 0},
    {"Black hole", "Hole", "Opens in front of you and swallows whatever comes near.", 200, 1, 60, 45, 45, 0, 1200, 260}};

static const struct { u8 pairs, carry; s8 low; } frame[NUM_AIRCRAFT] = {       // places under each wing; what it can carry, 10 kg; how far the wing is below the middle, 1/10 m
    [AC_C42] = {1, 12, -9}, [AC_CESSNA] = {2, 20, -9}, [AC_WARRIOR] = {2, 26, 4}, [AC_GLIDER] = {1, 18, -3}, [AC_CHIPMUNK] = {2, 20, 5}, [AC_PITTS] = {1, 18, 6},
    [AC_SPITFIRE] = {3, 46, 5}, [AC_CITATION] = {3, 70, 7}, [AC_146] = {4, 140, -14}, [AC_A320] = {4, 160, 12}, [AC_747] = {4, 160, 20}, [AC_TYPHOON] = {4, 160, 3},
    [AC_TWIN] = {3, 40, 4}, [AC_MUSTANG] = {3, 60, 6}, [AC_MOSQUITO] = {4, 90, 1}};
u8 racks[NUM_AIRCRAFT][RACKS] = {
    {ARM_GUNS}, {ARM_GUNS, ARM_ROCKET}, {ARM_GUNS, ARM_ROCKET}, {ARM_HOMING}, {ARM_GUNS, ARM_ROCKET}, {ARM_GUNS}, {ARM_ROCKET}, {ARM_GUNS, ARM_HOMING}, {ARM_HOMING, ARM_SWARM, ARM_GUNS}, {ARM_HOMING, ARM_LASER, ARM_GUNS},
    {ARM_HOMING, ARM_HOMING, ARM_TESLA, ARM_GUNS}, {ARM_HOMING}, {ARM_GUNS, ARM_ROCKET}, {ARM_ROCKET}, {ARM_ROCKET}};

// ---------------------------------------------------------------- on the ground
int rackPairs(int ac) { return frame[ac].pairs; }
int rackCarry(int ac) { return frame[ac].carry * 10; }
int rackLoad(int ac, int except) { int kg = 0; for (int k = 0; k < rackPairs(ac); k++) if (k != except) kg += arms[racks[ac][k]].kg * 2; return kg; }
bool rackFits(int ac, int pair, int arm) { return rackLoad(ac, pair) + arms[arm].kg * 2 <= rackCarry(ac); }
void rackCheck(void)
{
    for (int a = 0; a < NUM_AIRCRAFT; a++) for (int k = 0; k < RACKS; k++) if (racks[a][k] >= NUM_ARM || k >= rackPairs(a)) racks[a][k] = 0;
    for (int a = 0; a < NUM_AIRCRAFT; a++) for (int k = RACKS - 1; k >= 0 && rackLoad(a, -1) > rackCarry(a); k--) racks[a][k] = 0;
}
void rackText(int ac, char *b, int n)
{
    int l = 0;
    u32 seen = aircraft[ac].guns > 0 ? 0 : 1;               // (built-in guns are no news, unless there is nothing else)
    b[0] = 0;
    for (int k = 0; k < rackPairs(ac) && l < n - 12; k++) {
        int a = racks[ac][k];
        if (!a || (seen >> a & 1)) continue;
        seen |= 1u << a;
        l += snprintf(b + l, n - l, "%s%s", l ? ", " : "", arms[a].tag);
    }
    if (!l) snprintf(b, n, "%s", aircraft[ac].guns > 0 ? "Guns only" : "None!");
}

// ---------------------------------------------------------------- in flight
typedef struct { fvec p, v; float t; u8 kind; s8 prey; bool on; } Shell;
#define MAXSHELL 18
static Shell shell[MAXSHELL];
static struct { fvec a, b; u8 kind; } ray[4];               // what the beams touch just now
static int nray;
static u8 own[RACKS + 1], nown, at_, mount[NUM_ARM];        // the kinds on board, the one chosen, and how many pairs of each
static float left_[NUM_ARM];                                // rounds, or percent of power
static float cool, crackle, dry;                            // dry: for how long there has been nothing at all left
static bool held, wait_, flat;                              // wait_: not before A has been let go; flat: run down, and not to be used until there is a little again
static s8 wing = 1;                                         // from which side the next one goes

static float dot(fvec a, fvec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static fvec along(fvec a, fvec d, float s) { return (fvec){a.x + d.x * s, a.y + d.y * s, a.z + d.z * s}; }
static fvec sub3(fvec a, fvec b) { return (fvec){a.x - b.x, a.y - b.y, a.z - b.z}; }
static float overRoot(float a)                              // 1 / sqrt(a), to a five-hundredth: the real thing takes ten times as long
{
    union { float f; u32 u; } v = {a + 1e-6f};
    v.u = 0x5F3759DF - (v.u >> 1);
    return v.f * (1.5f - 0.5f * a * v.f * v.f);
}
static fvec unit(fvec a) { float d = overRoot(dot(a, a)); return (fvec){a.x * d, a.y * d, a.z * d}; }
static float dist(fvec a, fvec b) { a = sub3(a, b); float d = dot(a, a); return d * overRoot(d); }
static float chance(void) { static u32 s = 7; s = s * 1664525u + 1013904223u; return (float)(s32)(s >> 8 & 0xFFFF) * (1.0f / 32768) - 1; }      // -1..1
static fvec place(int pair, int side)                       // under which bit of the wing
{
    float x = fl.ac->span * (0.15f + 0.08f * pair) * side;
    return along(along((fvec){(float)fl.x, (float)fl.y, (float)fl.z}, fl.right, x), fl.up, -0.1f * frame[setup.ac].low - 0.25f);
}
static int first(int arm) { for (int k = 0; k < RACKS; k++) if (racks[setup.ac][k] == arm) return k; return 0; }
static int full(int a) { return arms[a].rounds ? arms[a].rounds * mount[a] * 2 : 100; }
int armsNow(void) { return nown ? own[at_] : ARM_NONE; }
int armsCount(void) { return nown; }

static void weigh(void)                                     // what has been fired weighs nothing any more
{
    float kg = 0;
    for (int a = 1; a < NUM_ARM; a++) if (mount[a]) kg += mount[a] * 2 * arms[a].kg * (arms[a].rounds ? 0.3f + 0.7f * left_[a] / full(a) : 1);
    fl.load = kg;
}

void armsStart(bool all)
{
    memset(shell, 0, sizeof shell); memset(mount, 0, sizeof mount); memset(left_, 0, sizeof left_);
    nown = at_ = nray = 0; cool = dry = 0; wait_ = flat = false; held = true;
    if (all) for (int k = 0; k < rackPairs(setup.ac); k++) mount[racks[setup.ac][k]]++;
    if (fl.ac->guns > 0) own[nown++] = ARM_GUNS;            // (without any of its own it starts with what hangs in the first place)
    if (all) for (int k = 0; k < rackPairs(setup.ac); k++) {
        int a = racks[setup.ac][k];
        if (!a || memchr(own, a, nown)) continue;
        own[nown++] = a;
        left_[a] = full(a);
    }
    mount[ARM_NONE] = 0;
    weigh();
}
void armsRefill(void)
{
    for (int a = 0; a < NUM_ARM; a++) if (mount[a] && arms[a].rounds) left_[a] = CLAMP(left_[a] + (arms[a].rounds + 1) / 2 * mount[a] * 2, 0, full(a));
    weigh();
}

static void amount(int a, char *b, int n) { if (a == ARM_GUNS) b[0] = 0; else snprintf(b, n, arms[a].rounds ? " %d" : " %d%%", (int)left_[a]); }
void armsNext(int d)
{
    char b[48], c[8];
    if (nown < 2) { gameToast(nown ? "There is no other weapon on board" : "There are no weapons on board"); return; }
    at_ = (at_ + d + nown) % nown;
    cool = 0.15f; flat = false;
    amount(armsNow(), c, sizeof c);
    snprintf(b, sizeof b, "%s%s%s", arms[armsNow()].name, c[0] ? ":" : "", c);
    gameToast(b);
    audioPlay(SND_MOTOR, 45);
}

int armsGuns(int k, float *x)
{
    bool in = fl.ac->guns > 0;
    if (in && !k) *x = fl.ac->guns;
    else {
        int n = k - in;
        for (int i = 0; i < RACKS; i++) if (racks[setup.ac][i] == ARM_GUNS && !n--) *x = fl.ac->span * (0.15f + 0.08f * i);
    }
    return in + mount[ARM_GUNS];
}
float armsCone(float bear) { int a = armsNow(); return a == ARM_HOMING || a == ARM_SWARM ? 0.90f : a == ARM_HOLE ? 0.97f : a == ARM_TESLA ? -1 : a == ARM_BOMB || a == ARM_MINE ? 2 : bear; }

static void bang(Shell *s)                                  // everybody near enough feels it
{
    const Arm *a = &arms[s->kind];
    static const float size[NUM_ARM] = {[ARM_ROCKET] = 0.8f, [ARM_HOMING] = 0.9f, [ARM_SWARM] = 0.35f, [ARM_BOMB] = 2.4f, [ARM_MINE] = 1.6f, [ARM_PLASMA] = 0.5f, [ARM_HOLE] = 2.6f};
    bool count = true;
    fvec p, v;
    s->on = false;
    combatBlast(s->p, size[s->kind]);
    for (int i = 0; i < combatFoes(); i++) {
        if (!foeAt(i, &p, &v)) continue;
        float gap = foeGap(i, s->p);
        if (gap > a->blast) continue;
        foeHit(i, a->hurt * (1 - 0.6f * (gap > 0 ? gap : 0) / a->blast), s->p, count);
        count = false;
    }
}

static int seek(fvec p, fvec dir, float cone, float reach)  // the raider that is easiest to reach from there; the one we follow first
{
    int best = -1;
    float bs = 1e9f;
    fvec q, v;
    for (int i = 0; i < combatFoes(); i++) {
        if (!foeAt(i, &q, &v)) continue;
        fvec r = sub3(q, p);
        float rr = dot(r, r) + 0.1f, d = rr * overRoot(rr), k = dot(r, dir) / d;
        if (d > reach || k < cone) continue;
        d *= (2 - k) * (i == combatChosen() ? 0.4f : 1);
        if (d < bs) bs = d, best = i;
    }
    return best;
}

static void launch(int kind, fvec dir)
{
    Shell *s = shell;
    for (int i = 0; i < MAXSHELL; i++) if (!shell[i].on) { s = &shell[i]; break; } else if (shell[i].t > s->t) s = &shell[i];     // (or in place of the oldest)
    wing = -wing;
    *s = (Shell){.on = true, .kind = kind, .p = place(first(kind), wing), .v = along(fl.v, dir, arms[kind].speed * (kind == ARM_PLASMA || kind == ARM_HOLE ? 1 : 0.3f)), .prey = -1};
    if (kind == ARM_HOMING || kind == ARM_SWARM) s->prey = seek(s->p, fl.fwd, 0.6f, arms[kind].reach * 1.2f);
    if (kind == ARM_SWARM) s->v = along(along(s->v, fl.right, 30 * chance() + 25 * wing), fl.up, 35 * chance());
    if (kind == ARM_MINE) s->v = along(fl.v, fl.fwd, -40);
    fight.shots++;
    if (kind == ARM_PLASMA) audioPlayAt(SND_THUD, 90, 210, 64 + 20 * wing);
    else if (kind == ARM_BOMB || kind == ARM_MINE) audioPlayAt(SND_MOTOR, 80, 160, 64);
    else audioPlayAt(SND_PASS, kind == ARM_SWARM ? 80 : 115, kind == ARM_SWARM ? 90 : 52, 64 + 20 * wing);
}

static void shellStep(Shell *s, int i, float dt)
{
    const Arm *a = &arms[s->kind];
    fvec q, v, was = s->p;
    const float step = dt;
    float sp = dist(s->v, (fvec){0, 0, 0}), fuse = s->kind == ARM_MINE ? 28 : s->kind == ARM_BOMB ? 24 : s->kind == ARM_PLASMA ? 4 : s->kind == ARM_HOMING || s->kind == ARM_SWARM ? 3 : 1.5f, life = 3.2f;
    s->t += dt;
    switch (s->kind) {
    case ARM_HOMING: case ARM_SWARM: {
        life = s->kind == ARM_HOMING ? 9 : 6;
        if ((s->prey < 0 || !foeAt(s->prey, &q, &v)) && !((g_frame + i) & 7)) s->prey = seek(s->p, unit(s->v), 0.5f, 1500);
        if ((g_frame + i) & 1) break;                       // (every other frame is enough)
        dt *= 2;
        fvec n = unit(s->v);
        if (s->t > 0.25f && s->prey >= 0 && foeAt(s->prey, &q, &v)) n = unit(along(n, unit(sub3(along(q, v, CLAMP(dist(q, s->p) / (sp + 1), 0, 2)), s->p)), (s->kind == ARM_HOMING ? 2.2f : 3.2f) * dt));
        if (sp < a->speed) sp += 160 * dt; else sp -= 30 * dt;
        s->v = (fvec){n.x * sp, n.y * sp, n.z * sp};
        break;
    }
    case ARM_ROCKET: if (s->t < 1) s->v = along(s->v, unit(s->v), a->speed * dt); s->v.y -= 3 * dt; break;
    case ARM_BOMB: s->v.y -= 9.81f * dt; life = 40; break;
    case ARM_MINE: s->v = along(s->v, (fvec){s->v.x - wx.vx, s->v.y + 3, s->v.z - wx.vz}, -CLAMP(1.6f * dt, 0, 1)); life = 25; if (s->t < 0.8f) fuse = -1;
        else if ((s->prey = seek(s->p, (fvec){0, 1, 0}, -1, 200)) >= 0 && foeAt(s->prey, &q, &v)) s->p = along(s->p, unit(sub3(q, s->p)), 15 * dt);
        break;
    case ARM_HOLE:
        life = 7;
        if (s->t < 1.2f) break;
        s->v = (fvec){0, 0, 0};
        if (s->t - dt < 1.2f) audioPlayAt(SND_BOOM, 110, 45, 64);
        fuse = -1;
        for (int k = 0; k < combatFoes(); k++) {
            if (!foeAt(k, &q, &v)) continue;
            float d = foeGap(k, s->p);
            if (d > 700) continue;
            foeCold(k, 0.3f);
            foePull(k, s->p, (15 + 130 * (1 - d / 700)) * dt);
            if (d < a->blast) foeHit(k, a->hurt * dt, q, false);
        }
        break;
    }
    s->p = along(s->p, s->v, step);
    if (s->kind == ARM_ROCKET || s->kind == ARM_HOMING ? s->t < 1.6f || (g_frame + i) & 1 : s->kind == ARM_SWARM && !((g_frame + i) & 7)) combatPuff(s->p, (fvec){0, 0.5f, 0}, false, s->kind == ARM_SWARM ? 0.5f : 0.9f, s->kind == ARM_SWARM ? 0.5f : 1.2f);
    int n = 1 + (int)(sp * step * 0.2f);                      // (it must not jump over anybody)
    for (int k = 0; k < combatFoes() && fuse > 0 && s->on; k++) {
        if (!foeAt(k, &q, &v) || fabsf(q.x - s->p.x) > 60 || fabsf(q.z - s->p.z) > 60 || fabsf(q.y - s->p.y) > 60) continue;
        for (int j = 1; j <= n && s->on; j++) {
            fvec p = along(was, sub3(s->p, was), (float)j / n);
            if (foeGap(k, p) < (foeBig(k) && fuse > 2 ? 2 : fuse)) { s->p = p; bang(s); }       // (nothing goes off early against the airship)
        }
    }
    if (s->on && !((g_frame + i) & 3) && s->p.y < groundHeight(s->p.x, s->p.z, NULL) + 1) bang(s);
    if (s->on && s->t > life) bang(s);
}

static void beam(int kind, fvec from, fvec dir, float dt)   // the first one in its way
{
    const Arm *a = &arms[kind];
    float reach = a->reach;
    int who = -1;
    fvec q, v;
    for (int i = 0; i < combatFoes(); i++) {
        if (!foeAt(i, &q, &v)) continue;
        float s = dot(sub3(q, from), dir);
        if (s > 0 && s < reach && foeGap(i, along(from, dir, s)) < 1.5f) reach = s, who = i;
    }
    ray[nray].a = from; ray[nray].b = along(from, dir, reach); ray[nray++].kind = kind;
    if (!(g_frame & 7) && from.x != ray[0].a.x) fight.shots++, fight.hits += who >= 0;      // (for the accuracy: a round now and then)
    if (who < 0) return;
    if (kind == ARM_FREEZE) foeCold(who, 5);
    foeHit(who, a->hurt * dt * mount[kind], ray[nray - 1].b, false);
}

bool armsStep(float dt, bool trigger)
{
    int kind = armsNow();
    const Arm *a = &arms[kind];
    if (!trigger) wait_ = false;
    trigger = trigger && !wait_;
    bool press = trigger && !held, power = kind > ARM_GUNS && !a->rounds, fire = trigger && kind > ARM_GUNS;
    fvec dir = fl.fwd, q, v;
    float range;
    bool on, going = false;
    held = trigger;
    nray = 0;
    cool -= dt;
    if (combatAim(&dir, &range, &on), !on || armsCone(0) != 0) dir = fl.fwd;
    if (power) {
        if (left_[kind] < 1) flat = true; else if (left_[kind] > 25 || !trigger) flat = false;
        fire = fire && !flat;
    }
    if (fire && power && !a->cool) {                        // beams and lightning
        going = true;
        left_[kind] -= a->drain * dt / mount[kind] * (mount[kind] > 1 ? 1.4f : 1);
        if (kind == ARM_TESLA) {
            for (int k = 0; k < combatFoes() && nray < 3; k++) {       // the one we follow first, then its neighbours
                int i = (combatChosen() + k) % combatFoes();
                if (!foeAt(i, &q, &v) || foeGap(i, place(0, 0)) > a->reach) continue;
                ray[nray].a = place(first(kind), nray & 1 ? 1 : -1); ray[nray].b = q; ray[nray++].kind = kind;
                foeHit(i, a->hurt * dt * mount[kind], q, false);
                if (!(g_frame & 7)) fight.shots++, fight.hits++;
            }
            if (!nray) ray[0].a = place(first(kind), 1), ray[0].b = place(first(kind), -1), ray[0].kind = kind, nray = 1;
        } else for (int s = -1; s <= 1; s += 2) {
            fvec from = place(first(kind), s);
            beam(kind, from, unit(sub3(along(place(0, 0), dir, on ? range : a->reach), from)), dt * 0.5f);
        }
        if ((crackle -= dt) <= 0) {
            crackle = kind == ARM_TESLA ? 0.09f : 0.16f;
            if (kind == ARM_TESLA) audioPlayAt(SND_RADIO, 100, 70 + (int)(50 * chance()), 64); else audioPlayAt(SND_STRIKE, 75, kind == ARM_LASER ? 260 : 190, 64);
        }
    } else if (fire && cool <= 0 && (a->cool < FRESH || press) && left_[kind] >= (power ? a->drain : 1)) {
        cool = a->cool * (1 / 60.0f);
        if (kind == ARM_CANNON) {
            for (int s = -1; s <= 1; s += 2) { fvec from = place(first(kind), s); combatShoot(from, unit(sub3(along(place(0, 0), dir, on ? range : 300), from)), a->hurt); }
            left_[kind] -= 2;
            audioPlayAt(SND_THUD, 110, 90, 64);
        } else { launch(kind, dir); left_[kind] -= power ? a->drain / (float)mount[kind] : 1; }
        going = true;
        weigh();
    }
    for (int i = 1; i < NUM_ARM; i++) if (mount[i] && !arms[i].rounds && !(going && i == kind)) left_[i] = CLAMP(left_[i] + 13 * dt, 0, 100);
    for (int i = 0; i < MAXSHELL; i++) if (shell[i].on) shellStep(&shell[i], i, dt);
    bool any = !nown;                                       // nobody is left without a weapon for long
    for (int i = 0; i < nown; i++) any |= own[i] == ARM_GUNS || !arms[own[i]].rounds || left_[own[i]] >= 1;
    if (any) dry = 0;
    else if ((dry += dt) > 8) { armsRefill(); gameToast("The ground crew have sent up more"); audioPlay(SND_MOTOR, 60); }
    if (going && a->rounds && left_[kind] < 1 && any && nown > 1) {
        char b[48];
        do armsNext(1); while (arms[armsNow()].rounds && left_[armsNow()] < 1);
        snprintf(b, sizeof b, "That was the last. Now: %s", arms[armsNow()].name);
        gameToast(b);
        wait_ = true;                                       // (the next one does not go off as well)
    }
    return trigger && kind == ARM_GUNS;
}

bool armsTag(char *b, int n, int *tone)
{
    int a = armsNow();
    char c[8];
    if (mpOn || (a == ARM_GUNS && nown < 2)) return false;
    if (a && !arms[a].rounds && left_[a] > 99.5f) c[0] = 0; else amount(a, c, sizeof c);       // (fully charged: no figure)
    snprintf(b, n, "%s%s", arms[a].tag, a ? c : "");
    *tone = a == ARM_GUNS ? 0 : flat || left_[a] < 1 ? 3 : left_[a] <= full(a) * 0.26f ? 1 : 0;
    return true;
}

int armsTip(char *b, int n, float range, float ahead, bool on)
{
    int a = armsNow();
    #define SAY(t, ...) do { snprintf(b, n, __VA_ARGS__); return t; } while (0)
    if (a == ARM_NONE) SAY(1, "There is nothing to shoot with. Choose weapons in the flight plan.");
    if (a == ARM_GUNS) return -1;
    if (left_[a] < 1 && arms[a].rounds) SAY(1, dry > 0 ? "None left. The ground crew are sending up more." : "None left. Hold *Y* and press *A* for another weapon.");
    if (flat) SAY(1, "It has run down. Let go of *A* while it recharges.");
    if (a == ARM_MINE) SAY(0, "Let a raider follow you, then press *A* to drop a mine.");
    if (a == ARM_BOMB) SAY(0, "Fly over the raider and press *A* to drop a bomb.");
    if (on) SAY(2, a == ARM_HOMING ? "Locked on! Press *A*." : a == ARM_HOLE ? "In reach! Press *A*, and keep away from it." : a == ARM_TESLA ? "Close enough! Hold *A*." : "On target! Hold *A* to fire.");
    if (range > arms[a].reach && ahead > 0.8f) SAY(0, "Get closer: this reaches about %d yards.", (int)(arms[a].reach * 1.0936f) / 50 * 50);
    return -1;
    #undef SAY
}

// ---------------------------------------------------------------- drawing: units of 1/16 m from the camera, as in combatDraw.  Whole numbers: there may be a lot to draw
typedef struct { int x, y, z; } ivec;
static ivec iv(fvec p) { return (ivec){((int)(p.x * 4096) - cam.pos.x) >> 8, ((int)(p.y * 4096) - cam.pos.y) >> 8, ((int)(p.z * 4096) - cam.pos.z) >> 8}; }
static void v3(int x, int y, int z) { x = CLAMP(x, -32000, 32000); y = CLAMP(y, -32000, 32000); z = CLAMP(z, -32000, 32000); GFX_VERTEX16 = (u16)x | (u32)(u16)y << 16; GFX_VERTEX16 = (u16)z; }
static int far_(ivec p) { return MAX(abs(p.x), MAX(abs(p.y), abs(p.z))); }
static int looks(ivec p) { return far_(p) * 4096 / cam.fovScale; }                      // how far away it seems to be: the tower has a long lens
static int dot_(ivec p) { return looks(p) * 358 >> 12; }                                // the size of a pixel there, 1/256 m
static ivec nearer(ivec p) { return (ivec){p.x - p.x / 64, p.y - p.y / 64, p.z - p.z / 64}; }      // in the same place in the picture, but in front
static void taper(ivec a, ivec b, int wa, int wb)           // flat, always facing the camera; wa, wb: half its width at the ends, 1/256 m
{
    int dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
    s64 cx = (s64)dy * a.z - (s64)dz * a.y, cy = (s64)dz * a.x - (s64)dx * a.z, cz = (s64)dx * a.y - (s64)dy * a.x, top = MAX(llabs(cx), MAX(llabs(cy), llabs(cz)));
    int sh = 0;
    while (top >> sh > 16000) sh++;
    int x = cx >> sh, y = cy >> sh, z = cz >> sh, l = sqrt32(x * x + y * y + z * z) + 1;
    #define CORNER(p, w) v3(p.x + ((x * (w) / l + 8) >> 4), p.y + ((y * (w) / l + 8) >> 4), p.z + ((z * (w) / l + 8) >> 4))
    CORNER(a, wa); CORNER(a, -wa); CORNER(b, -wb); CORNER(b, wb);
    #undef CORNER
}
static void strip(ivec a, ivec b, int w) { taper(a, b, w, w); }
static void ball(ivec p, int r, int colour, int alpha)      // r: 1/16 m
{
    if (far_(p) > 30000 || -(((p.x >> 4) * cam.b[0] + (p.y >> 4) * cam.b[1] + (p.z >> 4) * cam.b[2]) >> 12) < 2) return;
    objReset();
    setObjTex(TEX_CLOUD);
    glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(23));
    GFX_COLOR = colour;
    GFX_BEGIN = GL_QUADS;
    billboard(p.x, p.y, p.z, r, true);
}
static void disc(ivec c, const int *a, const int *b, int in, int out, int colour, int alpha)       // a, b: across and up, 4.12; in > 0: a ring
{
    objReset();
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(23));
    GFX_COLOR = colour;
    GFX_BEGIN = GL_QUADS;
    int x = a[0], y = a[1], z = a[2];
    for (int i = 1; i <= 14; i++) {
        int co = cosLerp(i * 32768 / 14), si = sinLerp(i * 32768 / 14), u = (a[0] * co + b[0] * si) >> 12, v = (a[1] * co + b[1] * si) >> 12, w = (a[2] * co + b[2] * si) >> 12;
        v3(c.x + (x * in >> 12), c.y + (y * in >> 12), c.z + (z * in >> 12)); v3(c.x + (x * out >> 12), c.y + (y * out >> 12), c.z + (z * out >> 12));
        v3(c.x + (u * out >> 12), c.y + (v * out >> 12), c.z + (w * out >> 12)); v3(c.x + (u * in >> 12), c.y + (v * in >> 12), c.z + (w * in >> 12));
        x = u; y = v; z = w;
    }
}
static void strips(int alpha)
{
    objReset();
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(24 + (alpha < 31)) | BIT(13));
    GFX_BEGIN = GL_QUADS;
}
static ivec by(ivec p, fvec d, float s) { return (ivec){p.x + (int)(d.x * s), p.y + (int)(d.y * s), p.z + (int)(d.z * s)}; }

void armsDraw(bool outside)
{
    static const u16 paint[NUM_ARM] = {0, RGB15(8, 9, 10), RGB15(7, 8, 9), RGB15(14, 15, 9), RGB15(28, 28, 28), RGB15(27, 14, 5), RGB15(8, 11, 6), RGB15(9, 9, 9),
                                       RGB15(27, 5, 5), RGB15(8, 24, 8), RGB15(20, 14, 28), RGB15(12, 24, 30), RGB15(4, 2, 8)};
    if (!combatOn() || mpOn) return;
    MATRIX_PUSH = 0;
    MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16); MATRIX_SCALE = inttof32(16);
    if (outside && fight.dying <= 0 && !fight.wreck) {
        u8 seen[NUM_ARM] = {0};
        strips(31);
        for (int k = 0; k < rackPairs(setup.ac); k++) {
            int a = racks[setup.ac][k];
            if (!a) continue;
            for (int s = -1; s <= 1; s += 2) {
                if (arms[a].rounds && left_[a] <= seen[a]++ * arms[a].rounds) continue;
                ivec p = iv(place(k, s));
                bool fat = a == ARM_HOLE || a == ARM_BOMB;
                if (looks(p) > 60 * 16) continue;
                GFX_COLOR = mulColour(objTint, paint[a]);
                strip(by(p, fl.fwd, fat ? 13 : 18), by(p, fl.fwd, fat ? -13 : -18), fat ? 61 : 33);
            }
        }
    }
    for (int i = 0; i < MAXSHELL; i++) {
        const Shell *s = &shell[i];
        if (!s->on) continue;
        ivec p = iv(s->p);
        int pulse = sceneClock * 9 & 31, d = far_(p);
        if (d > 30000) continue;
        switch (s->kind) {
        case ARM_PLASMA: {                                  // (small at first, or it would fill the windscreen)
            int r = CLAMP((int)(s->t * 40), 4, 16);
            ball(p, 42 * r >> 4, RGB15(6, 26, 8), 16); ball(p, 19 * r >> 4, RGB15(24, 31, 20), 30);
            break;
        }
        case ARM_HOLE: {
            if (s->t < 1.2f) { ball(p, 24, RGB15(20, 8, 31), 28); break; }
            int r = 256 * CLAMP((s->t - 1.2f) * 2, 0.1f, 1) * CLAMP((7 - s->t) * 2, 0.1f, 1), rim = (24 * 8 - pulse) * 2 * r >> 8;       // it opens, and closes again
            if (d > 30 * 16) {
                fvec n = unit((fvec){p.x, p.y, p.z}), f = unit((fvec){-n.z, 0, n.x});
                int a[3] = {f.x * 4096, 0, f.z * 4096}, b[3] = {-f.z * n.y * 4096, (f.z * n.x - f.x * n.z) * 4096, f.x * n.y * 4096};
                disc(p, a, b, 0, 14 * r >> 4, RGB15(0, 0, 0), 31);
                disc(p, a, b, 14 * r >> 4, 16 * r >> 4, RGB15(31, 26, 31), 31);
                disc(p, a, b, 16 * r >> 4, rim, RGB15(22, 10, 31), 17);
                disc(p, a, b, rim, (40 * 8 - pulse * 3) * 2 * r >> 8, RGB15(11, 4, 24), 9);
            }
            for (int k = 0; k < 5; k++) {                   // sparks spiralling in
                int u = 127 - ((sceneClock * 2 + k * 26) & 127), w = k * 6554 + u * 285, l = 192 + u * 15 / 2;
                ball((ivec){p.x + (sinLerp(w) * l >> 12), p.y + (sinLerp(w * 2) * l >> 14), p.z + (cosLerp(w) * l >> 12)}, 24 + u / 4, RGB15(26, 18, 31), 24);
            }
            break;
        }
        case ARM_MINE: ball((ivec){p.x, p.y + 38, p.z}, 24, RGB15(26, 25, 21), 31); ball(p, 11, RGB15(5, 5, 6), 31); break;
        default: {
            bool body = looks(p) < 150 * 16;
            fvec n = body ? unit(s->v) : (fvec){0, 0, 0};
            if (body) {                             // (further away there is only the flame to be seen)
                strips(31);
                GFX_COLOR = mulColour(objTint, paint[s->kind]);
                strip(by(p, n, 16), by(p, n, -14), s->kind == ARM_BOMB ? 77 : s->kind == ARM_SWARM ? 23 : 36);
            }
            if (s->kind != ARM_BOMB) ball(by(p, n, -22), s->kind == ARM_SWARM ? 6 : 11 + (pulse >> 3), RGB15(31, 25, 10), 28);
        }
        }
    }
    for (int i = 0; i < nray; i++) {
        ivec a = iv(ray[i].a), b = iv(ray[i].b);
        int k = ray[i].kind, glow = far_(a) > 100 * 16 ? 31 : 12;        // (see-through, it would wipe the haze off the hills behind it)
        if (k == ARM_TESLA) {
            ivec p[7];                                      // (another path every frame)
            int w = far_((ivec){b.x - a.x, b.y - a.y, b.z - a.z}) * 0.045f;
            for (int j = 0; j < 7; j++) {
                int u = j % 6 ? w : 0;
                p[j] = (ivec){a.x + (b.x - a.x) * j / 6 + (int)(u * chance()), a.y + (b.y - a.y) * j / 6 + (int)(u * chance()), a.z + (b.z - a.z) * j / 6 + (int)(u * chance())};
            }
            for (int q = 0; q < 2; q++) {
                strips(q ? 31 : glow);
                GFX_COLOR = q ? RGB15(29, 29, 31) : RGB15(17, 13, 31);
                for (int j = 0; j < 6; j++) { int t = CLAMP(looks(p[j]) / 12, 8, 128), d = dot_(p[j]); if (q) strip(nearer(p[j]), nearer(p[j + 1]), MAX(t / 3, d * 5 >> 3)); else strip(p[j], p[j + 1], MAX(t, d * 5 >> 2)); }
            }
        } else for (int q = 0; q < 2; q++) {
            strips(q ? 31 : glow);
            GFX_COLOR = k == ARM_LASER ? (q ? RGB15(31, 25, 22) : RGB15(31, 4, 3)) : q ? RGB15(28, 31, 31) : RGB15(8, 24, 31);
            if (q) taper(nearer(a), nearer(b), MAX(13, dot_(a) * 5 >> 3), MAX(13, dot_(b) * 5 >> 3)); else taper(a, b, MAX(56, dot_(a) * 5 >> 2), MAX(56, dot_(b) * 5 >> 2));     // never thinner than a pixel, or it breaks up
        }
        if (k != ARM_TESLA) ball(b, 19, k == ARM_LASER ? RGB15(31, 14, 8) : RGB15(18, 29, 31), 20);
    }
    MATRIX_POP = 1;
}
