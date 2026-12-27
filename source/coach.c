// Guidance: what to do next, where to go, and what is going wrong.  Reads the flight, never changes it.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "combat.h"
#include "mp.h"
#include "game.h"
#include "photo.h"
#include "race.h"

bool optTips = true;
Target tgt;

static struct {                                             // how we sit relative to the nearest airfield's runways
    bool cone, lined;                                       // inside the approach funnel / and pointing down it
    int end;
    float d, c, len, ang, turn;                             // to the threshold, right of the centreline, m; glide angle, deg
} ap;
static char cand[96], tip[96];                              // a tip must hold for a moment before it is shown
static int candTone, tipTone, candN, slot;
static bool climbing, landing;                              // landing: coming down for long enough to mean it
static float climbT, downT;
static const char *warn;
static const Airfield *endField;
static const Airfield *haven;                               // where to go without an engine; it does not change on the way down
static int endBest;
static float overT;                                         // the same for the first look at the clouds from above, per flight
static float intro[5];                                      // seconds each one-off tip has been up, for the whole session

static float wrapPi(float a) { while (a > 3.1415927f) a -= 6.2831853f; while (a < -3.1415927f) a += 6.2831853f; return a; }
static int kt(float v) { return (int)(KT(v) + 0.5f); }
static bool soaring(void) { return fl.ac->glider || engineOff(&fl); }       // by choice or not

static void endInfo(const Airfield *a, int e, float *x, float *z, float *ux, float *uz, float *len)
{
    const Runway *r = &a->rw[e >> 1];
    float s = e & 1 ? -1 : 1, dx = (r->bx - r->ax) * s, dz = (r->bz - r->az) * s, L = fSqrt(dx * dx + dz * dz);
    *x = e & 1 ? r->bx : r->ax; *z = e & 1 ? r->bz : r->az;
    *ux = dx / L; *uz = dz / L; *len = L;
}

static int bestEnd(const Airfield *a)                       // the runway to aim for: the planned one, else into wind
{
    if (a == &airfields[setup.field]) return setup.end;
    if (a == endField) return endBest;
    float bs = -1e9f;
    endField = a;
    for (int e = 0; e < a->nrw * 2; e++) {
        float x, z, ux, uz, L;
        endInfo(a, e, &x, &z, &ux, &uz, &L);
        float s = L * 0.25f - (ux * wx.vx + uz * wx.vz) * 20 - (a->rw[e >> 1].grass && !fl.ac->glider ? 200 : 0) - (L < fl.ac->runway || (fl.ac->jets && a->rw[e >> 1].grass) ? 5000 : 0);
        if (s > bs) bs = s, endBest = e;
    }
    return endBest;
}

static float groundAt(const Airfield *a, float x, float z) { return a->p0 + a->p1 * (x - a->x) + a->p2 * (z - a->z); }

static void findApproach(void)
{
    const Airfield *a = nearField;
    ap.cone = ap.lined = false;
    if (!a || nearDist > 9000) return;
    float x = (float)fl.x, z = (float)fl.z, hd = flightHeading(&fl), best = 1e9f;
    for (int e = 0; e < a->nrw * 2; e++) {
        float ax, az, ux, uz, L;
        endInfo(a, e, &ax, &az, &ux, &uz, &L);
        float d = -((x - ax) * ux + (z - az) * uz), c = (z - az) * ux - (x - ax) * uz;
        if (d < -L || d > 8000 || fabsf(c) > 100 + (d > 0 ? d * 0.6f : 0)) continue;
        float turn = wrapPi(fAtan2(ux, -uz) - hd);
        float s = fabsf(c) + fabsf(turn) * 300 - (a == &airfields[setup.field] && e == setup.end ? 60 : 0);
        if (s > best) continue;
        best = s;
        ap.cone = true;
        ap.lined = fabsf(turn) < 0.6f;
        ap.end = e; ap.d = d; ap.c = c; ap.len = L; ap.turn = turn;
        ap.ang = fAtan2((float)fl.y - (fl.ac->jets ? -fl.ac->gear[1].z : 1.2f) - groundAt(a, ax, az), d > 0 ? d + 130 : 130) * DEG;     // aim 130 m in, like the PAPI
    }
}

static const Airfield *nearestHaven(void)                   // with a runway that is long enough
{
    const Airfield *best = NULL;
    float bd = 1e18f;
    for (int i = 0; i < numAirfields; i++) {
        float dx = airfields[i].x - (float)fl.x, dz = airfields[i].z - (float)fl.z, d = dx * dx + dz * dz;
        if (d < bd && gameFits(setup.ac, i)) bd = d, best = &airfields[i];
    }
    return best;
}

static void findTarget(void)
{
    const char *n;
    bool dead = engineOff(&fl) && !combatOn();
    if (dead && !haven) haven = setup.mission == M_ENGINE ? &airfields[setup.field] : nearestHaven();
    tgt.on = g_started && !fl.onGround && !fl.crash;
    tgt.hoop = tgt.field = tgt.mate = false;
    if (tgt.on && !landing && mpTarget(&tgt)) return;       // flying together: the player has asked for a friend, or the meeting point
    if (combatOn() && !fl.onGround) { if (!fl.crash) combatTarget(&tgt); else tgt.on = false; return; }
    if (!dead && gameGate(0, &tgt.x, &tgt.y, &tgt.z, &n)) {
        tgt.hoop = true;
        tgt.on = !fl.crash;
        snprintf(tgt.name, sizeof tgt.name, "%s", n);
        return;
    }
    if (!dead && !landing && !fl.onGround && photoTarget(&tgt)) { tgt.on = !fl.crash; return; }
    const Airfield *a = dead ? haven : setup.mission == M_FREE || photoOn() ? nearField : &airfields[setup.field];
    if (!a) { tgt.on = false; return; }
    if (landing && ap.lined && ap.d < 250 && fl.agl < 40) { tgt.on = false; return; }     // over the runway: nothing left to point at
    float dx = a->x - (float)fl.x, dz = a->z - (float)fl.z, ax, az, ux, uz, L;
    int e = bestEnd(a);
    bool cone = landing && ap.cone && a == nearField && ap.d > -60 && (ap.lined || ap.end == e);
    if (cone) e = ap.end;
    const Runway *r = &a->rw[e >> 1];
    endInfo(a, e, &ax, &az, &ux, &uz, &L);
    if (cone) snprintf(tgt.name, sizeof tgt.name, "Runway %02d", e & 1 ? r->hi : r->lo);
    else if (!landing || soaring() || dx * dx + dz * dz > (fl.ac->jets ? 9500.0f * 9500.0f : 6000.0f * 6000.0f)) {
        if (climbing) { tgt.on = false; return; }
        ax = a->x; az = a->z;
        tgt.field = true;
        snprintf(tgt.name, sizeof tgt.name, "%s", a->name);
    } else {                                                // close, but not lined up: go to the start of the final approach
        float out = fl.ac->jets ? 6000 : 2200;
        ax -= ux * out; az -= uz * out;
        snprintf(tgt.name, sizeof tgt.name, "Line up for %02d", e & 1 ? r->hi : r->lo);
    }
    tgt.x = ax; tgt.z = az;
    tgt.y = groundAt(a, cone ? ax : a->x, cone ? az : a->z);
}

static const char *back(void) { return setup.invert ? "Up" : "Down"; }
static const char *push(void) { return setup.invert ? "Down" : "Up"; }
static const char *shut(void) { return airLever ? "Shut the airbrakes: hold *Y*, press *Left*." : "Let go of *B* to shut the airbrakes."; }
#define SAY(t, ...) do { snprintf(b, n, __VA_ARGS__); return t; } while (0)

static int approachTip(char *b, int n)
{
    const Aircraft *a = fl.ac;
    bool glide = soaring(), dead = engineOff(&fl);
    float V = fl.ias, va = a->vapp, slope = DEG / (glideRatio(a) * 0.9f);       // slope: how steeply it comes down by itself, deg
    if (fl.agl < 7 && ap.d < 200) {
        if (ct.throttle > 0.12f && !dead) SAY(0, "Over the runway. Hold *B* to close the throttle.");
        SAY(0, "Tap *%s* to raise the nose, and let it settle.", back());
    }
    if (ap.d < -ap.len * 0.55f) SAY(1, glide ? "Hold *B* and get down: the runway is running out." : "Running out of runway. Hold *A*, climb and go round again.");
    if (a->retract && !ct.gearDown && (!dead || ap.d < 900 || ap.ang > slope + 3)) SAY(3, "Gear down: hold *Y*, press *Right*.");      // (the wheels cost height)
    if (a->jets && ap.d > 0 && ap.len < a->runway * 0.8f) SAY(1, "This runway is short for you: %d m. You need %d m.", (int)ap.len, (int)a->runway);
    if (ap.d > (a->jets ? 7000 : 4500) && !dead) SAY(0, "Fly towards the runway and slow to %d kt.", kt(va * 1.15f));
    if (V < va * 0.88f) {
        if (glide) SAY(1, "Too slow. Tap *%s* to lower the nose.", push());
        SAY(1, "Too slow. Hold *A* for more power.");
    }
    if (ap.ang < 7 && fl.vs < -(1.5f + V * 0.11f) && ct.airbrake && fl.agl > 15) SAY(1, "Coming down too fast. %s", shut());
    if (ap.ang < 7 && fl.vs < -(1.5f + V * 0.11f)) SAY(1, "Coming down too fast. Tap *%s* to raise the nose.", back());
    if (ap.ang < (dead ? slope * 0.9f : 2.5f) && ap.d > 150) {
        if (glide && ct.airbrake) SAY(1, "Getting low. %s", shut());
        if (glide) SAY(1, "Getting low. Head straight for the runway.");
        SAY(1, "Too low. Hold *A* for more power.");
    }
    if (dead) {                                             // flaps, when there is no doubt that it will get there; then all the ways to lose the rest
        if (ap.ang > slope + 1.5f && a->flapSteps && ct.flaps < a->flapSteps) SAY(1, "High enough. Flaps down: hold *Y*, press *Down*.");
        if (ap.ang > slope + 5 && ap.d > 500) SAY(1, "Too high. Swing left and right on the way in to lose height.");
    } else if (a->glider ? ap.ang > 7 && !ct.airbrake : ap.ang > 5.2f) SAY(1, a->glider ? "High enough. Hold *B* for the airbrakes." : "Too high. Hold *B* for less power.");
    if (fabsf(ap.c) > 18 + ap.d * 0.05f && ap.d > 200) SAY(1, "Steer *%s* to line up with the runway.", ap.c > 0 ? "left" : "right");
    if (V > va * (dead ? 1.5f : 1.28f)) SAY(1, glide ? "Too fast. Aim for %d kt." : "Too fast. Hold *B* until you reach %d kt.", kt(va));
    if (!dead && a->flapSteps && ct.flaps < (a->jets ? a->flapSteps : 1) && ap.d < (a->jets ? 6000 : 3500)) SAY(0, "Flaps down to fly slower: hold *Y*, press *Down*.");
    SAY(2, "Good approach. Hold %d kt.", kt(va));
}

static int deadTip(char *b, int n)                          // no engine: first the speed, then whether the runway is within reach
{
    const Aircraft *a = fl.ac;
    const Airfield *h = haven;
    if (!h) return 0;
    float dx = h->x - (float)fl.x, dz = h->z - (float)fl.z, d = fSqrt(dx * dx + dz * dz), high = (float)fl.y - h->p0, best = glideSpeed(a), far = glideRatio(a) * 0.75f;
    if (best < a->vapp) best = a->vapp;
    if (fl.ias < a->vapp * 0.9f) SAY(1, "Too slow. Tap *%s* to lower the nose.", push());
    if (landing && ap.lined && ap.d > -ap.len * 0.9f && ap.d < 5 * high + 400) return approachTip(b, n);
    if (a->retract && ct.gearDown && d > 2500) SAY(1, "The wheels cost height. Raise them: hold *Y*, press *Right*.");
    if (ct.flaps && d > 2500) SAY(1, "Flaps cost height. Raise them: hold *Y*, press *Up*.");
    if (d > high * far) {
        if (fl.agl < 150) SAY(1, "Land straight ahead, in the biggest field you can see.");
        SAY(1, "%s is out of reach. Look for a big, flat field.", h->name);
    }
    if (fl.ias > best * 1.3f) SAY(0, "Tap *%s* to raise the nose. At %d kt you glide furthest.", back(), kt(best));
    if (d < high * far * 0.35f) SAY(0, "Height to spare. Circle near the runway, then turn in.");
    SAY(0, "Glide at %d kt towards %s.", kt(best), h->name);
}

static int chooseTip(char *b, int n)                        // returns the tone; empty text = nothing to say
{
    const Aircraft *a = fl.ac;
    float V = fl.ias;
    b[0] = 0;
    if (fl.crash || fight.dying > 0) return 0;
    if (fl.stalled) SAY(3, soaring() || combatOn() ? "Hold *%s* to lower the nose and pick up speed." : "Hold *%s* to lower the nose, and *A* for power.", push());
    if (warn && !strcmp(warn, "GEAR UP")) SAY(3, "Gear down: hold *Y*, press *Right*.");
    if (warn && !strcmp(warn, "PULL UP")) SAY(3, "Hold *%s* to raise the nose.", back());
    if (engineOff(&fl) && !fl.onGround && (!optTips || combatOn())) SAY(3, fl.dead ? "The engine has stopped. Glide down and land." : "Out of fuel. Glide down and land.");
    if (!optTips) return 0;
    if (combatOn() && !fl.onGround) return combatTip(b, n);

    if (!g_started) {
        if (a->glider) {
            if (fl.winch) SAY(0, "The winch is pulling you. Hold *%s* on the D-pad to climb.", back());
            return 0;
        }
        if (raceHeld()) SAY(0, "Hold *A* for full power. The brakes let go when the flag drops.");
        if (ct.throttle < 0.85f) SAY(0, "Hold *A* for full power to take off.");
        if (V < a->vrot) SAY(0, "Keep straight with *L* and *R*. Lift off at %d kt.", kt(a->vrot));
        SAY(2, "Now hold *%s* on the D-pad to lift off.", back());
    }
    if (fl.winch) SAY(0, "Keep holding *%s*. The cable lets go at the top.", back());
    if (fl.onGround) {
        if (setup.mission == M_FREE && !soaring() && V > a->vrot * 0.5f) SAY(0, "Down! Hold *B* to stop, or *A* to take off again.");
        SAY(0, "Hold *B* to brake to a stop.");
    }
    if (engineOff(&fl)) return deadTip(b, n);
    if (climbing) {
        if (a->retract && ct.gearDown) SAY(0, "Gear up: hold *Y*, press *Right*.");
        if (ct.flaps && fl.agl > 40) SAY(0, "Flaps up: hold *Y*, press *Up*.");
        if (V < a->vapp * 0.95f) SAY(1, "Tap *%s*: the nose is a little high.", push());
        if (!a->jets || V < a->vapp * 1.7f) SAY(2, "Flying! Keep climbing at about %d kt.", kt(a->vapp * 1.2f));
        SAY(1, "Flying! Less power, *B*, keeps the speed down.");
    }
    if (V > a->vne * 0.92f) SAY(3, a->glider ? "Too fast. Hold *%s* to raise the nose." : "Too fast. Hold *%s* gently, and *B* for less power.", back());

    if (ct.stunt) {
        if (fabsf(ct.pitch) + fabsf(ct.roll) < 0.1f) SAY(0, "Hold *Left* or *Right* to roll, or *%s* to loop.", back());
        SAY(0, "Let go of *L* and *R* to fly level again.");
    }
    if (fl.stunt) return 0;
    static float trimT;                                     // Realistic: once, for as long as it takes to read
    if (!setup.assist && !a->fbw && !fl.onGround && trimT < 7) { trimT += 8 / 60.0f; SAY(0, "Trim it to fly by itself: hold *Y*, then *L* for nose down or *R* for nose up."); }

    float x, y, z;
    const char *name;
    if (gameGate(0, &x, &y, &z, &name)) {
        float dx = x - (float)fl.x, dz = z - (float)fl.z, d2 = dx * dx + dz * dz;
        float rel = wrapPi(fAtan2(dx, -dz) - flightHeading(&fl)), up = y - (float)fl.y;
        const char *side = rel < 0 ? "left" : "right";
        if (fabsf(rel) > 2.1f) SAY(1, "The hoop is behind you. Turn round to the *%s*.", side);
        if (fabsf(rel) > 0.35f) SAY(0, "Turn *%s* towards the hoop.", side);
        if (d2 > 5000.0f * 5000.0f) return 0;
        if (up > 30) SAY(0, "Climb to %d ft.", (int)(FT(y) / 10 + 0.5f) * 10);
        if (up < -30) SAY(0, "Go down to %d ft: hold *B* for less power.", (int)(FT(y) / 10 + 0.5f) * 10);
        return 0;
    }
    if (landing && ap.lined && ap.d > -ap.len * 0.9f && ap.ang < 12) return approachTip(b, n);
    if (a->glider) {
        const Airfield *h = setup.mission == M_FREE && nearField ? nearField : &airfields[setup.field];
        float dx = h->x - (float)fl.x, dz = h->z - (float)fl.z, d = fSqrt(dx * dx + dz * dz), high = (float)fl.y - h->p0;
        if (gameGoalDone() || high < 90 + d / 18) SAY(1, "Time to land. Follow the arrow to %s.", h->name);
        if (ct.airbrake) SAY(1, "%s", shut());
        if (fl.vs > 0.7f) SAY(2, "Rising air! Hold *Left* or *Right* to circle in it.");
        if (fl.vs < -1.6f) SAY(0, "Sinking air. Fly on towards another cloud.");
        SAY(0, "Fly under a cloud, or along a hill that faces the wind.");
    }
    if (photoOn() && !landing) {
        int t = photoTip(b, n);
        if (t >= 0) return t;
        SAY(0, "Follow the arrow, or come down and land at any airfield.");
    }
    if (setup.mission != M_FREE) {
        if (ap.cone) SAY(0, "Turn to face the runway.");
        SAY(0, "Follow the arrow, then turn to face the runway.");
    }
    if (wx.base && (float)fl.y > wx.base - 20 && (float)fl.y < wx.top + 40) SAY(1, "In the cloud. Go below %d ft to see the ground, or climb on through.", (int)(FT(wx.base) / 100) * 100);
    if (wx.base && (float)fl.y >= wx.top + 40 && overT < 8) { overT += 8 / 60.0f; SAY(2, "Out on top! The map shows what is below: *SELECT*."); }
    if (mpOn) {
        static const char *const how[4] = {"*SELECT* swaps the instruments for a map, and once more for the radio.", "Touch the map to choose a place where everybody can meet.",
                                           "To show the others where you are, hold *Y* and press *A* for a flare.", "To trail coloured smoke, hold *Y* and press *B*."};
        for (int i = 0; i < 4; i++) if (intro[i] < 6) { intro[i] += 8 / 60.0f; SAY(0, "%s", how[i]); }
        return 0;
    }
    static const char *const once[5] = {"*SELECT* swaps the instruments for a map.", "*X* changes the view.",
                                        "The arrow at the edge of the screen points to the nearest airfield.", "To land, come down near an airfield. Tips will help.", "Rolls and loops: hold *L* and *R* together, and use the D-pad."};
    for (int i = 0; i < (setup.assist == 2 ? 5 : 4); i++) if (intro[i] < 6) { intro[i] += 8 / 60.0f; SAY(0, "%s", once[i]); }
    return 0;
}

void coachStart(void)
{
    cand[0] = tip[0] = 0;
    candN = 0;
    warn = NULL;
    climbing = false;
    landing = setup.mission == M_FINAL;
    climbT = downT = overT = 0;
    endField = haven = NULL;
    memset(&ap, 0, sizeof ap);
    memset(&tgt, 0, sizeof tgt);
}

void coachStep(float dt)
{
    static bool was;
    if (g_started && !was && !fl.onGround && setup.mission != M_FINAL && !fl.winch) climbing = true, climbT = 0;
    was = g_started;
    if (climbing && ((climbT += dt) > 50 || fl.agl > (fl.ac->jets ? 450 : 110) || (fl.onGround && climbT > 1))) climbing = false;
    if (combatOn()) climbing = landing = false;
    else if (engineOff(&fl)) climbing = false, landing = true;      // there is only one way to go
    else if ((setup.mission == M_FREE || photoOn()) && !fl.onGround) {
        if (climbing || fl.vs > 2) downT -= dt; else if (fl.vs < -1.2f) downT += dt;
        downT = CLAMP(downT, 0, 8);
        if (downT > 3 && !photoWants() && (!photoOn() || (nearDist < 6000 && fl.agl < 280))) landing = true;
        if (photoWants()) landing = false;
        if (downT <= 0) landing = false;
    } else landing = true;                                  // missions only ask for a landing once the rest is done
    if (combatOn() && !fl.onGround) findTarget();           // raiders do not wait their turn
    switch (++slot & 7) {                                   // a little each frame
    case 0: findApproach(); break;
    case 2: findTarget(); break;
    case 4: {
        const Aircraft *a = fl.ac;
        bool low = !fl.onGround && !fl.crash && g_started;
        bool runway = ap.lined && ap.d < 1500;
        warn = fight.dying > 0 ? NULL : combatLooming() ? "TURN AWAY" : fl.stalled ? "STALL"
             : low && a->retract && !ct.gearDown && !climbing && fl.agl < 120 && fl.vs < -0.5f && fl.ias < a->vapp * (combatOn() ? 1.1f : 1.6f) ? "GEAR UP"
             : combatOn() && combatWatched() ? "BEHIND YOU"
             : low && !fl.stunt && fl.vs < -7 && fl.agl < -fl.vs * 7 && !(runway && fl.vs > -9) ? "PULL UP"
             : low && fl.ias > a->vne * 0.97f ? "TOO FAST" : NULL;
        break;
    }
    case 6: {
        char b[96];
        int t = chooseTip(b, sizeof b);
        if (strcmp(b, cand)) { strcpy(cand, b); candTone = t; candN = 0; }
        else candN++;
        if (candN >= (t == 3 || photoLens() ? 0 : 3)) { strcpy(tip, cand); tipTone = candTone; }
        break;
    }
    }
}

void coachStay(void) { landing = false; downT = 0; }
int coachRunway(const Airfield *a) { return bestEnd(a); }
bool coachFinal(int *end, float *d) { *end = ap.end; *d = ap.d; return landing && ap.lined && ap.cone && ap.ang < 9 && fl.agl < 400; }

const char *coachTip(int *tone) { *tone = tipTone; return tip[0] ? tip : NULL; }
u32 coachAsks(void)
{
    const char *p = tip[0] && strstr(tip, "*Y*") ? strstr(tip, "press *") : NULL;
    if (!p) return 0;
    switch (p[7]) { case 'U': return KEY_UP; case 'D': return KEY_DOWN; case 'L': return KEY_LEFT; case 'R': return KEY_RIGHT; }
    return 0;
}
const char *coachWarning(void) { return warn; }

int coachSpeedTone(void)                                    // H_ ink: 1 white, 2 amber, 3 green
{
    if (fl.onGround || fl.crash) return 1;
    float V = fl.ias, va = fl.ac->vapp;
    if (V < fl.ac->vs1 * 1.08f || V > fl.ac->vne * 0.92f) return 2;
    return ap.lined && ap.d > 0 && ap.d < 5000 && V > va * 0.9f && V < va * 1.15f ? 3 : 1;
}
