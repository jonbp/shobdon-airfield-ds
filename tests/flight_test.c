// Host-side checks of the flight model against published performance figures.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../source/flight.h"

static const float KT = 1.943844f;
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("   FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

typedef struct { float vmax, roc, ld, vs; } Target;     // kt, fpm (or 0), glide ratio, clean stall kt
static const Target tgt[NUM_AIRCRAFT] = {
    {95, 900, 0, 38}, {109, 715, 0, 48}, {126, 700, 0, 54}, {0, 0, 33, 36}, {120, 850, 0, 50}, {150, 2200, 0, 54}, {295, 4000, 0, 77},
    // jets: limited by their maximum speed; climb is what full take-off thrust gives at this weight, more than the brochures say for climb power
    {300, 5600, 0, 95}, {290, 4400, 0, 123}, {345, 4600, 0, 142}, {360, 6000, 0, 143}, {785, 38000, 0, 108},
    {168, 1250, 0, 64}, {320, 3200, 0, 89}, {300, 2850, 0, 94}};

static void step(Flight *f, Controls *c, float dt) { flightStep(f, c, dt); }

// Hold a target airspeed (pitch) or altitude with a simple autopilot
static void hold(Flight *f, Controls *c, int mode, float target, float secs)
{
    static float in;
    in = 0;
    for (float t = 0; t < secs; t += 1 / 120.0f) {
        float err = mode == 0 ? (f->ias - target) * 0.020f                                 // speed on elevator
                              : (float)((target - f->y) * 0.006f - f->vs * 0.035f);        // altitude
        float pt = fmaxf(-0.35f, fminf(f->ac->agile && mode == 0 ? 1.2f : 0.42f, err));
        if (f->ac->jets && mode == 1) pt = fmaxf(-0.2f, fminf(0.2f, err * 60 / (f->tas + 1)));       // the same climb needs less pitch at speed
        float pe = pt - flightPitch(f);
        in += pe * 1.5f / 120;
        in = fmaxf(-0.9f, fminf(0.9f, in));
        c->pitch = fmaxf(-1, fminf(1, pe * 6 + in - f->q * 1.5f));
        c->roll = fmaxf(-1, fminf(1, -flightBank(f) * 3 - f->p * 0.6f));
        c->yaw = fmaxf(-1, fminf(1, f->beta * 5 - f->r * 0.5f));
        step(f, c, 1 / 120.0f);
        if (f->crash) return;
    }
}

// Rolls and loops on Easy: every type gets round from any speed, and nothing the player does with L and R held can end badly.
static void stunts(const Aircraft *a)
{
    float slow = fmaxf(a->vapp, a->vs1 * 1.35f), room = easyRoom(a);
    for (int k = 0; k < 4; k++) {
        Flight f;
        Controls c = {.assist = 2, .throttle = 0.8f};
        flightInit(&f, a, 0, 2000, 0, 0, k & 2 ? a->vcruise : slow, false);
        f.gearPos = a->retract ? 0 : 1;
        step(&f, &c, 1 / 120.0f);                           // (it has to know its height first)
        c.stunt = true; c.pitch = !(k & 1); c.roll = k & 1;
        float round = 0, t = 0;
        for (; round < 6.283f && t < 60 && !f.crash; t += 1 / 120.0f) { step(&f, &c, 1 / 120.0f); round += (k & 1 ? f.p : f.q) / 120; }
        printf("  easy: a %s from %.0f kt takes %.0f s and ends %+.0f m, crash %d\n", k & 1 ? "roll" : "loop", (k & 2 ? a->vcruise : slow) * KT, t, f.y - 2000, f.crash);
        CHECK(round >= 6.283f && !f.crash && f.y - 2000 > -room, "%s", k & 1 ? "roll" : "loop");
    }
    static const float way[5][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 0}, {-1, -1}};
    int bad = 0, lw = 0;
    float low = 1e9f, lh = 0;
    for (int fight = 0; fight < 2; fight++) for (int w = 0; w < 5; w++) for (float hold = 0.4f; hold < 60; hold *= 1.22f) {
        Flight f;
        Controls c = {.assist = 2, .throttle = 0.8f, .fight = fight};
        flightInit(&f, a, 0, room, 0, 0, w & 1 ? a->vcruise : slow, false);
        f.gearPos = a->retract ? 0 : 1;
        for (int k = 0; k < 120 * (hold + 25) && !f.crash; k++) {
            c.stunt = k && k < 120 * hold;
            c.pitch = c.stunt ? way[w][0] : 0; c.roll = c.stunt ? way[w][1] : 0;
            step(&f, &c, 1 / 120.0f);
            if (f.y < low) { low = f.y; lw = w; lh = hold; }
        }
        if (f.crash || f.stunt || fabsf(flightBank(&f)) > 0.2f || fabsf(flightPitch(&f)) > 0.35f) { bad++; printf("   stick %.0f,%.0f for %.1f s: crash %d, bank %.0f, pitch %.0f\n", way[w][0], way[w][1], hold, f.crash, flightBank(&f) * 57.3f, flightPitch(&f) * 57.3f); }
    }
    printf("  easy: begun at %.0f m, let go after any time: never below %.0f m (stick %.0f,%.0f for %.1f s)\n", room, low, way[lw][0], way[lw][1], lh);
    CHECK(!bad && low > room * 0.1f, "stunts near the ground");
}

// How "Realistic" handles: nothing helps, so the bare aircraft has to behave like one.
static void fly(Flight *f, float pitch, float roll, float yaw, float secs, float throttle)
{
    Controls c = {.pitch = pitch, .roll = roll, .yaw = yaw, .throttle = f->ac->glider ? 0 : throttle};
    for (int k = 0; k < 120 * secs && !f->crash; k++) step(f, &c, 1 / 120.0f);
}
static void begin(Flight *f, const Aircraft *a, float v, float trim)
{
    flightInit(f, a, 0, 1500, 0, 0, v, false);
    f->gearPos = a->retract ? 0 : 1;
    flightTrimFor(f, trim);
}
static void realistic(const Aircraft *a, const Aircraft *plain)
{
    Flight f;
    float slow = fmaxf(a->vapp, a->vs1 * 1.3f), fast = a->vcruise * 0.9f, top = (a->clmax - a->cl0) / a->cla;
    // the trim holds the speed it was set for, at the approach as in the cruise (it used to dive at whatever speed the cruise needs)
    for (int k = 0; k < 2; k++) {
        float v = k ? fast : slow, lo = 0, hi = 0;
        begin(&f, a, v, v);
        for (int t = 0; t < 300; t++) { fly(&f, 0, a->fbw ? 0 : fmaxf(-1, fminf(1, -flightBank(&f) * 2)), 0, 0.1f, k ? 0.6f : 0.4f); lo = fminf(lo, flightPitch(&f)); hi = fmaxf(hi, flightPitch(&f)); }
        printf("  real: trimmed for %.0f kt, 30 s with the stick left alone in pitch: %.0f kt, nose %.0f to %.0f deg, bank %.0f\n", v * KT, f.ias * KT, lo * 57.3f, hi * 57.3f, flightBank(&f) * 57.3f);
        CHECK(!f.crash && lo > -0.24f && hi < 0.42f && fabsf(flightBank(&f)) < 0.75f && (a->fbw || fabsf(f.ias / v - 1) < 0.25f), "hands off at %.0f kt", v * KT);
    }
    // the trim wheel: nose up is slower, within its limits; fly-by-wire has none
    begin(&f, a, fast, fast);
    float was = flightTrimSpeed(&f);
    bool wheel = flightTrim(&f, 1);
    float up = flightTrimSpeed(&f);
    for (int k = 0; k < 100; k++) flightTrim(&f, 0.2f);
    CHECK(fabsf(was / fast - 1) < 0.02f && wheel == !a->fbw && (a->fbw || (up < was - 0.5f && f.neutral < top)), "trim wheel (%.0f, %.0f kt)", was * KT, up * KT);
    // full back stick stalls the wing, but does not turn the aircraft across the airflow; at speed nobody pulls the wings off
    float am = 0, gm = 0;
    begin(&f, a, a->vs1 * 1.35f, a->vs1 * 1.35f);
    bool st = false;
    for (int k = 0; k < 20; k++) { fly(&f, 1, 0, 0, 0.1f, 0.5f); am = fmaxf(am, f.alpha); st |= f.stalled; }
    begin(&f, a, a->vcruise, a->vcruise);
    for (int k = 0; k < 20; k++) { fly(&f, 1, 0, 0, 0.1f, 0.6f); gm = fmaxf(gm, f.g); }
    printf("  real: full back stick: %.0f deg of alpha (stall at %.0f), %.1f g in the cruise (limit %.1f)\n", am * 57.3f, top * 57.3f, gm, a->gpos);
    CHECK(!f.crash && st == !a->fbw && am < top + (a->fbw ? 0.03f : 0.33f) && gm < a->gpos * 1.12f, "full back stick");
    // full rudder: a sideslip, not a somersault
    float bm = 0;
    begin(&f, a, a->vapp * 1.2f, a->vapp * 1.2f);
    for (int k = 0; k < 40; k++) { fly(&f, 0, 0, 1, 0.1f, 0.5f); bm = fmaxf(bm, fabsf(f.beta)); }
    printf("  real: full rudder: %.0f deg of slip, bank %.0f after 4 s\n", bm * 57.3f, flightBank(&f) * 57.3f);
    CHECK(!f.crash && bm > (a->fbw ? 0.02f : 0.07f) && bm < 0.53f && fabsf(flightBank(&f)) < 1.6f, "full rudder");
    // full aileron rolls it at the rate it is known for
    float pm = 0;
    begin(&f, a, a->rollV, a->rollV);
    for (int k = 0; k < 20; k++) { fly(&f, 0, 1, 0, 0.1f, 0.7f); pm = fmaxf(pm, f.p); }
    printf("  real: rolls at %.0f deg/s (known for %.0f)\n", pm * 57.3f, a->rollRate);
    CHECK(pm * 57.3f > a->rollRate * 0.75f && pm * 57.3f < a->rollRate * 1.15f, "roll rate");
    // a stall can be recovered: stick forward, then level
    begin(&f, plain, a->vs1 * 1.1f, a->vs1 * 1.1f);
    fly(&f, 1, 0, 0, 2.5f, 0);
    double y0 = f.y;
    float t = 0;
    for (; t < 15 && !f.crash && (f.stalled || f.ias < a->vs1 * 1.2f); t += 0.1f) fly(&f, f.ias < a->vs1 * 1.15f ? -0.7f : 0, fmaxf(-1, fminf(1, -flightBank(&f) * 2)), 0, 0.1f, 1);
    printf("  real: out of the stall in %.1f s and %.0f m\n", t, y0 - f.y);
    CHECK(!f.crash && t < 12, "stall recovery");
}

int main(void)
{
    for (int i = 0; i < NUM_AIRCRAFT; i++) {
        const Aircraft *a = &aircraft[i];
        Flight f;
        Controls c = {0};
        Aircraft plain = *a;                                // the bare airframe, without the computers that would not let us stall it
        plain.fbw = 0;
        printf("== %s\n", a->name);
        // --- top speed in level flight
        if (!a->glider) {
            flightInit(&f, a, 0, 300, 0, 0, a->vcruise, false);
            c = (Controls){.throttle = 1, .gearDown = false};
            f.gearPos = a->retract ? 0 : 1;
            hold(&f, &c, 1, 300, 90);
            float vm = f.tas * KT;
            printf("  Vmax %.0f kt (target %.0f)  alt err %.0f m\n", vm, tgt[i].vmax, f.y - 300);
            CHECK(!f.crash && fabsf(vm / tgt[i].vmax - 1) < 0.08f, "vmax (crash %d)", f.crash);
            // --- best rate of climb over a speed sweep
            float best = 0, bv = 0;
            for (float v = a->vs1 * 1.2f; v < a->vcruise; v *= 1.10f) {
                flightInit(&f, a, 0, 100, 0, 0, v, false);
                f.gearPos = a->retract ? 0 : 1;
                hold(&f, &c, 0, v, 25);
                double y0 = f.y;
                hold(&f, &c, 0, v, 8);
                float roc = (f.y - y0) / 8 * 196.85f;
                if (!f.crash && roc > best) best = roc, bv = v;
            }
            printf("  climb %.0f fpm at %.0f kt (target %.0f)\n", best, bv * KT, tgt[i].roc);
            CHECK(fabsf(best / tgt[i].roc - 1) < 0.22f, "climb");
        }
        // --- glide
        float bl = 0, bv = 0;
        for (float v = a->vs1 * 1.12f; v < a->vs1 * 2.3f; v *= 1.08f) {
            flightInit(&f, a, 0, 1000, 0, 0, v, false);
            c = (Controls){0};
            f.gearPos = a->retract ? 0 : 1;
            hold(&f, &c, 0, v, 25);
            double y0 = f.y, z0 = f.z;
            hold(&f, &c, 0, v, 10);
            float ld = (z0 - f.z) / (y0 - f.y);
            if (!f.crash && ld > bl && ld < 80) bl = ld, bv = v;
        }
        printf("  glide %.1f:1 at %.0f kt\n", bl, bv * KT);
        if (a->glider) CHECK(fabsf(bl / tgt[i].ld - 1) < 0.12f, "glide ratio");
        else CHECK(bl > (a->jets ? 7 : 5) && bl < (a->jets ? 20 : 16), "glide ratio");
        CHECK(fabsf(glideRatio(a) / bl - 1) < 0.15f, "glideRatio() says %.1f", glideRatio(a));
        printf("  best glide by the book: %.1f:1 at %.0f kt\n", glideRatio(a), glideSpeed(a) * KT);
        CHECK(glideSpeed(a) > a->vs1 * 1.05f && fabsf(glideSpeed(a) / bv - 1) < 0.17f, "glideSpeed()");
        if (!a->glider) {                                   // a failed engine is no help, wherever the lever is
            flightInit(&f, a, 0, 1000, 0, 0, bv, false);
            c = (Controls){.throttle = 1};
            f.gearPos = a->retract ? 0 : 1; f.rpm = a->rpmMax; f.dead = true;
            hold(&f, &c, 0, bv, 25);
            double y0 = f.y, z0 = f.z;
            hold(&f, &c, 0, bv, 10);
            float ld = (z0 - f.z) / (y0 - f.y);
            printf("  engine failed, full power: %.1f:1, %.0f rpm\n", ld, f.rpm);
            CHECK(!f.crash && y0 > f.y && fabsf(ld / bl - 1) < 0.08f, "glide with a failed engine");
        }
        // --- stall: decelerate slowly in level flight, no assists
        for (int fl = 0; fl <= (a->flapSteps ? 1 : 0); fl++) {
            flightInit(&f, &plain, 0, 1000, 0, 0, a->vs1 * 1.5f, false);
            c = (Controls){.flaps = fl ? a->flapSteps : 0, .gearDown = fl};
            f.flapPos = fl; f.gearPos = a->retract ? fl : 1;
            flightTrimFor(&f, a->vs1 * 1.5f);
            float vs = 0;
            bool heavy = a->mass > 3800;
            for (float t = 0; t < 120 && !vs; t += 1 / 120.0f) {
                float pe = (float)((1000 - f.y) * 0.02f - f.vs * 0.08f);
                pe = fmaxf(-0.3f, fminf(0.6f, pe)) - flightPitch(&f);
                c.pitch = fmaxf(-1, fminf(1, pe * 5 - f.q * 1.5f + 0.2f));
                if (heavy) {                                // too heavy for that: raise the angle of attack slowly instead
                    static float in;
                    if (t == 0) in = 0;
                    float e = ((a->clmax + a->clFlap * fl) * 0.55f - a->cl0 - a->clFlap * fl * 0.85f) / a->cla + t * 0.003f - f.alpha;
                    in += e / 120;
                    c.pitch = fmaxf(-1, fminf(1, e * 10 + in * 5 - f.q * 4));
                }
                c.roll = fmaxf(-1, fminf(1, -flightBank(&f) * 1.5f));
                c.yaw = fmaxf(-1, fminf(1, f.beta * 5));
                step(&f, &c, 1 / 120.0f);
                if (f.stalled) vs = f.ias * KT / sqrtf(fmaxf(f.g, 0.5f));                // (at 1 g)
            }
            float want = (fl ? a->vs0 : a->vs1) * KT;
            printf("  stall %s %.0f kt (target %.0f)\n", fl ? "flaps" : "clean", vs, want);
            CHECK(fabsf(vs / want - 1) < 0.12f, "stall");
        }
        // --- take-off roll with no assists, holding the nose with elevator and tracking with rudder
        if (!a->glider) {
            flightInit(&f, a, 0, 0, 0, 0, 0, true);
            f.surface = SURF_RUNWAY;
            c = (Controls){.gearDown = true, .assist = 0, .flaps = a->jets ? (a->flapSteps + 1) / 2 : a->flapSteps ? 1 : 0};
            flightTrimFor(&f, a->vapp * 1.2f);
            float t = 0, maxoff = 0;
            for (; t < 60; t += 1 / 120.0f) {
                c.throttle = fminf(1, t / 4);
                float pt = f.ias > a->vrot ? 0.14f : a->tailwheel && f.ias > a->vrot * 0.55f ? 0.03f : flightPitch(&f);
                c.pitch = fmaxf(-1, fminf(1, (pt - flightPitch(&f)) * 10 - f.q * 2));
                float h = flightHeading(&f);
                if (h > 3.14159f) h -= 6.28318f;
                c.yaw = fmaxf(-1, fminf(1, -h * 6 - f.r * 2.5f - (float)f.x * 0.04f));
                c.roll = fmaxf(-1, fminf(1, -flightBank(&f) * 2 - f.p * 0.3f));
                step(&f, &c, 1 / 120.0f);
                if (fabs(f.x) > maxoff) maxoff = fabs(f.x);
                if (f.crash || f.agl > 3) break;
            }
            printf("  take-off roll %.0f m in %.1f s, wander %.1f m, crash %d\n", -f.z, t, maxoff, f.crash);
            CHECK(!f.crash && f.agl > 3 && -f.z < (a->jets ? a->runway * 0.80f : 700) && maxoff < 10, "take-off");
        }
        // --- jets: touch down at the approach speed and stop within the runway they are said to need
        if (a->jets) {
            flightInit(&f, a, 0, 0, 0, 0, a->vapp * 0.97f, true);
            f.surface = SURF_RUNWAY;
            f.flapPos = 1;
            c = (Controls){.gearDown = true, .brake = true, .flaps = a->flapSteps, .assist = 2};
            float t = 0;
            for (; t < 90 && (t < 1 || f.tas > 1); t += 1 / 120.0f) step(&f, &c, 1 / 120.0f);
            printf("  landing roll %.0f m in %.0f s, crash %d\n", -f.z, t, f.crash);
            CHECK(!f.crash && -f.z < a->runway * 0.75f, "landing roll");
        }
        // --- parked aircraft stays put
        flightInit(&f, a, 0, 0, 0, 1.0f, 0, true);
        f.surface = SURF_GRASS;
        c = (Controls){.gearDown = true, .brake = true};
        for (int k = 0; k < 1200; k++) step(&f, &c, 1 / 120.0f);
        printf("  parked drift %.2f m, pitch %.1f bank %.1f deg, crash %d\n", hypot(f.x, f.z), flightPitch(&f) * 57.3f, flightBank(&f) * 57.3f, f.crash);
        CHECK(!f.crash && hypot(f.x, f.z) < 0.5f && fabsf(flightBank(&f)) < 0.2f, "parked");
        // --- hands off with full assist from a 25 degree bank: should not diverge
        flightInit(&f, a, 0, 800, 0, 0, a->vcruise * 0.9f, false);
        f.gearPos = a->retract ? 0 : 1;
        c = (Controls){.throttle = 0.65f, .assist = 2};
        for (int k = 0; k < 120 * 40; k++) step(&f, &c, 1 / 120.0f);
        printf("  hands-off 40 s: bank %.0f pitch %.0f ias %.0f alt %.0f\n", flightBank(&f) * 57.3f, flightPitch(&f) * 57.3f, f.ias * KT, f.y);
        CHECK(!f.crash && fabsf(flightBank(&f)) < 0.7f && f.y > 300, "hands-off stability");
        // --- "Easy" must survive clumsy full-stick inputs without stalling, overbanking or diving in
        static const struct { const char *n; float p, r; } bad[] = {{"full back", 1, 0}, {"full right", 0, 1}, {"back+left", 1, -1}, {"push then free", -1, 0}};
        for (int b = 0; b < 4; b++) {
            flightInit(&f, a, 0, 600, 0, 0, a->jets ? fmaxf(a->vapp * 1.25f, a->vs1 * 1.5f) : a->vapp * 1.25f, false);
            f.gearPos = a->retract ? 0 : 1;
            c = (Controls){.throttle = 0.9f, .assist = 2, .gearDown = false};
            float mb = 0, mina = 600, minv = 999, ma = 0;
            int st = 0;
            for (int k = 0; k < 120 * 45 && !f.crash; k++) {
                bool on = k < 120 * (b == 3 ? 4 : 30);
                c.pitch = on ? bad[b].p * 0.75f : 0;
                c.roll = on ? bad[b].r * 0.7f : 0;
                step(&f, &c, 1 / 120.0f);
                float bk = fabsf(flightBank(&f));
                if (bk > mb) mb = bk;
                if (f.y < mina) mina = f.y;
                if (f.ias * KT < minv) minv = f.ias * KT;
                if (f.alpha > ma) ma = f.alpha;
                st += f.stalled;
            }
            printf("  easy %-15s max bank %2.0f, min alt %4.0f, min ias %3.0f, end bank %3.0f pitch %3.0f, stalled %d\n", bad[b].n, mb * 57.3f, mina,
                   minv, flightBank(&f) * 57.3f, flightPitch(&f) * 57.3f, st);
            CHECK(!f.crash && st < 30 && mb < (a->agile ? 1.4f : 1.1f) && fabsf(flightBank(&f)) < 0.15f && (b == 3 ? flightPitch(&f) > -0.09f && f.ias < a->vne : mina > 330), "easy handling: %s (crash %d)", bad[b].n, f.crash);
        }
        stunts(a);
        realistic(a, &plain);
    }
    // --- winch launches: stick fully back, Easy and Realistic, plus a hands-off one
    for (int m = 0; m < 4; m++) {
        Flight f;
        Controls c = {.pitch = m == 2 ? 0 : m == 1 ? 1 : 0.7f, .assist = m == 1 ? 0 : 2, .gearDown = true};
        flightInit(&f, &aircraft[3], 0, 0, 0, 0, 0, true);
        f.winch = true;
        f.winchPos = (fvec){0, 0, -930};
        if (m == 3) f.wind = (fvec){-1.5f, 0, 5};           // headwind with a little cross
        float top = 0, vmin = 99, pm = 0, t = 0;
        if (m == 1) flightTrimFor(&f, aircraft[3].vapp);
        for (; t < 90 && f.winch && !f.crash; t += 1 / 120.0f) {
            c.roll = m == 1 ? fmaxf(-1, fminf(1, -flightBank(&f) * 2)) : 0;
            step(&f, &c, 1 / 120.0f);
            if (f.agl > 30 && f.ias * KT < vmin) vmin = f.ias * KT;
            if (flightPitch(&f) > pm) pm = flightPitch(&f);
            top = f.agl;
        }
        printf("== winch launch %d: released at %.0f ft after %.0f s, min %.0f kt, max pitch %.0f deg, crash %d\n", m, top * 3.281f, t, vmin, pm * 57.3f, f.crash);
        CHECK(!f.crash && !f.winch && top > (m == 2 ? 120 : 230) && vmin > 38 && pm < 0.95f, "winch launch %d", m);
    }
    printf(fails ? "\n%d check(s) FAILED\n" : "\nall flight checks passed\n", fails);
    return fails != 0;
}
