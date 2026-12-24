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
        in += pe * 0.6f / 120;
        in = fmaxf(-0.7f, fminf(0.7f, in));
        c->pitch = fmaxf(-1, fminf(1, pe * 2.5f + in - f->q * 0.6f));
        c->roll = fmaxf(-1, fminf(1, -flightBank(f) * 1.5f - f->p * 0.3f));
        c->yaw = fmaxf(-1, fminf(1, f->beta * 5 - f->r * 0.5f));
        step(f, c, 1 / 120.0f);
        if (f->crash) return;
    }
}

int main(void)
{
    for (int i = 0; i < NUM_AIRCRAFT; i++) {
        const Aircraft *a = &aircraft[i];
        Flight f;
        Controls c = {0};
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
        // --- stall: decelerate slowly in level flight, no assists
        for (int fl = 0; fl <= (a->flapSteps ? 1 : 0); fl++) {
            flightInit(&f, a, 0, 1000, 0, 0, a->vs1 * 1.5f, false);
            c = (Controls){.flaps = fl ? a->flapSteps : 0, .gearDown = fl};
            f.flapPos = fl; f.gearPos = a->retract ? fl : 1;
            float vs = 0;
            bool heavy = a->mass > 3800;
            for (float t = 0; t < 120 && !vs; t += 1 / 120.0f) {
                float pe = (float)((1000 - f.y) * 0.02f - f.vs * 0.08f);
                pe = fmaxf(-0.3f, fminf(0.6f, pe)) - flightPitch(&f);
                c.pitch = fmaxf(-1, fminf(1, pe * 4 - f.q * 0.8f + 0.2f));
                if (heavy) {                                // too heavy for that: raise the angle of attack slowly instead
                    static float in;
                    if (t == 0) in = 0;
                    float e = ((a->clmax + a->clFlap * fl) * 0.55f - a->cl0 - a->clFlap * fl * 0.85f) / a->cla + t * 0.003f - f.alpha;
                    in += e / 120;
                    c.pitch = fmaxf(-1, fminf(1, e * 4 + in * 2 - f.q * 1.5f));
                }
                c.roll = fmaxf(-1, fminf(1, -flightBank(&f) * 1.5f));
                c.yaw = fmaxf(-1, fminf(1, f.beta * 5));
                step(&f, &c, 1 / 120.0f);
                if (f.stalled) vs = f.ias * KT / (heavy ? sqrtf(fmaxf(f.g, 0.5f)) : 1);      // (at 1 g)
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
            float t = 0, maxoff = 0;
            for (; t < 60; t += 1 / 120.0f) {
                c.throttle = fminf(1, t / 4);
                float pt = f.ias > a->vrot ? 0.14f : a->tailwheel && f.ias > a->vrot * 0.55f ? 0.03f : flightPitch(&f);
                c.pitch = fmaxf(-1, fminf(1, (pt - flightPitch(&f)) * 4 - f.q * 0.8f));
                float h = flightHeading(&f);
                if (h > 3.14159f) h -= 6.28318f;
                c.yaw = fmaxf(-1, fminf(1, -h * 6 - f.r * 2.5f - (float)f.x * 0.04f));
                c.roll = fmaxf(-1, fminf(1, -flightBank(&f) * 2 - f.p * 0.3f));
                step(&f, &c, 1 / 120.0f);
                if (fabs(f.x) > maxoff) maxoff = fabs(f.x);
                if (f.crash || f.agl > 3) break;
            }
            printf("  take-off roll %.0f m in %.1f s, wander %.1f m, crash %d\n", -f.z, t, maxoff, f.crash);
            CHECK(!f.crash && f.agl > 3 && -f.z < (a->jets ? a->runway * 0.80f : 700) && maxoff < 9, "take-off");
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
        // --- roll rate with full aileron
        flightInit(&f, a, 0, 1500, 0, 0, a->vcruise, false);
        c = (Controls){.throttle = 0.7f, .roll = 1};
        float pm = 0;
        for (int k = 0; k < 120 * 2; k++) { step(&f, &c, 1 / 120.0f); if (f.p > pm) pm = f.p; }
        printf("  roll rate %.0f deg/s\n", pm * 57.3f);
        CHECK(pm > (a->glider ? 0.38f : a->agile ? 2.5f : a->jets ? 0.28f : 0.7f) && pm < 4.6f, "roll rate");
    }
    // --- winch launches: stick fully back, Easy and Realistic, plus a hands-off one
    for (int m = 0; m < 4; m++) {
        Flight f;
        Controls c = {.pitch = m == 2 ? 0 : m ? 0.3f : 0.7f, .assist = m == 1 ? 0 : 2, .gearDown = true};
        flightInit(&f, &aircraft[3], 0, 0, 0, 0, 0, true);
        f.winch = true;
        f.winchPos = (fvec){0, 0, -930};
        if (m == 3) f.wind = (fvec){-1.5f, 0, 5};           // headwind with a little cross
        float top = 0, vmin = 99, pm = 0, t = 0;
        for (; t < 90 && f.winch && !f.crash; t += 1 / 120.0f) {
            if (m == 1) c.pitch = fmaxf(-0.3f, fminf(0.5f, (fminf(0.6f, 0.05f + f.agl * 0.015f) - flightPitch(&f)) * 2 - f.q * 0.8f));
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
