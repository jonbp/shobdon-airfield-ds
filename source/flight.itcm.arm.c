#pragma GCC optimize("Os")                                 // nearly all calls into the float library: small beats unrolled
#include <math.h>
#include <string.h>
#include "flight.h"

#define G 9.81f
#define RHO0 1.225f
#define KTS_WINCH 31.0f      // cable speed the winch driver aims for, m/s
#define CL(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
#ifndef M_PI
#define M_PI 3.14159265358979f
#endif

// ---- small fast float helpers (single precision; the DS has no FPU) ----
__attribute__((noinline)) float fSin(float a)
{
    const float tp = 6.2831853f;
    int k = (int)(a / tp + (a >= 0 ? 0.5f : -0.5f));
    a -= k * tp;                                    // -pi..pi
    if (a > 1.5707963f) a = 3.1415927f - a;
    else if (a < -1.5707963f) a = -3.1415927f - a;
    float s = a * a;
    return a * (1 - s * (0.16666667f - s * (0.0083333310f - s * 0.00019840874f)));
}
__attribute__((noinline)) float fCos(float a) { return fSin(a + 1.5707963f); }
float fSqrt(float a) { return a > 0 ? sqrtf(a) : 0; }
__attribute__((noinline)) float fAtan2(float y, float x)
{
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax + ay < 1e-9f) return 0;
    bool sw = ay > ax;
    float t = sw ? ax / ay : ay / ax, s = t * t;
    float r = t * (0.9998660f + s * (-0.3302995f + s * (0.1801410f + s * (-0.0851330f + s * 0.0208351f))));
    if (sw) r = 1.5707963f - r;
    if (x < 0) r = 3.1415927f - r;
    return y < 0 ? -r : r;
}
static inline float dot(fvec a, fvec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline fvec cross(fvec a, fvec b)
{
    return (fvec){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static inline void addScaled(fvec *a, fvec b, float s) { a->x += b.x * s; a->y += b.y * s; a->z += b.z * s; }
static void normalise(fvec *a)
{
    float l = 1.0f / fSqrt(dot(*a, *a));
    a->x *= l; a->y *= l; a->z *= l;
}

float flightHeading(const Flight *f)
{
    float h = fAtan2(f->fwd.x, -f->fwd.z);
    return h < 0 ? h + 6.2831853f : h;
}
float flightPitch(const Flight *f) { return fAtan2(f->fwd.y, fSqrt(f->fwd.x * f->fwd.x + f->fwd.z * f->fwd.z)); }
float flightBank(const Flight *f) { return fAtan2(-f->right.y, f->up.y); }

void flightStep(Flight *f, const Controls *c, float dt)
{
    const Aircraft *a = f->ac;
    const float mass = a->mass + f->load;
    if (f->crash) return;

    // --- slow systems
    float flapT = a->flapSteps ? (float)c->flaps / a->flapSteps : 0;
    float flapD = CL(flapT - f->flapPos, -0.35f * dt, 0.35f * dt);
    f->flapPos += flapD;
    float gearT = (!a->retract || c->gearDown) ? 1 : 0;
    f->gearPos += CL(gearT - f->gearPos, -0.22f * dt, 0.22f * dt);

    // --- air data
    float sigma = 1.0f - 2.2558e-5f * (float)f->y;          // ISA density ratio ~ sigma^4.256
    sigma = CL(sigma, 0.6f, 1.0f);
    sigma = sigma * sigma * sigma * sigma * (0.744f + 0.256f * sigma);
    fvec va = {f->v.x - f->wind.x, f->v.y - f->wind.y - f->lift, f->v.z - f->wind.z};
    float u = dot(va, f->fwd), vr = dot(va, f->right), vu = dot(va, f->up);
    float V2 = dot(va, va), V = fSqrt(V2);
    f->tas = V;
    f->ias = u > 0 ? u * fSqrt(sigma) : 0;
    float iv = 1.0f / (V + 1.5f);                           // softened: no singularities when parked
    float alpha = V > 0.5f ? fAtan2(-vu, u > 0.1f ? u : 0.1f) : 0;
    float beta = CL(vr * iv, -0.8f, 0.8f);
    f->alpha = alpha; f->beta = beta;
    float qd = 0.5f * RHO0 * sigma * V2;                    // dynamic pressure
    float qS = qd * a->S;

    // --- propulsion
    float thr = a->glider || engineOff(f) ? 0 : c->throttle;
    if (a->jets) f->thrust = jetThrust(f, c, sigma, dt);
    float ve = u > 0 ? u : 0;
    if (!a->glider && !a->jets) {
        float P = a->power * a->eta * thr * (1.132f * sigma - 0.132f), vref = a->power * a->eta / a->tstatic;
        f->thrust = P / fSqrt(ve * ve + vref * vref);
        if (thr < 0.05f) f->thrust -= qS * 0.006f;          // windmilling prop drag
        float rt = a->rpmIdle + (a->rpmMax - a->rpmIdle) * fSqrt(thr) * (0.86f + 0.14f * CL(ve / a->vcruise, 0, 1.15f));
        if (engineOff(f)) rt = ve * 12;
        f->rpm += (rt - f->rpm) * CL(3.0f * dt, 0, 1);
        f->fuel -= thr * dt * (1.0f / 14400.0f);            // four hours at full chat
        if (f->fuel < 0) f->fuel = 0;
    }
    float slip = f->thrust > 0 && a->tstatic > 0 ? a->slip * f->thrust / a->tstatic : 0;   // slipstream over the tail
    float qTail = qS + slip * a->S * 260.0f;

    // --- lift curve with stall
    float clmax = a->clmax + a->clFlap * f->flapPos;
    float ge = 1;                                           // ground effect: less induced drag near the surface
    if (f->agl < a->span) { float h = f->agl / a->span; ge = 0.45f + 0.55f * h; if (ge > 1) ge = 1; }
    float cl = a->cl0 + a->cla * alpha + a->clFlap * f->flapPos * 0.85f;
    float over = cl > clmax ? cl - clmax : cl < -0.75f * a->clmax ? cl + 0.75f * a->clmax : 0;
    float sep = 0;                                          // 0 attached .. 1 fully separated
    if (over != 0) {
        float o = over > 0 ? over : -over;
        sep = CL(o * 1.25f, 0, 1);
        float flat = 1.1f * fSin(2 * alpha);                // flat-plate lift past the stall
        float edge = over > 0 ? clmax : -0.75f * a->clmax;
        cl = edge * (1 - sep) + flat * sep * 0.75f;
    }
    f->stalled = sep > 0.12f && V > 5 && !f->onGround && !f->winch;
    float sa = fSin(alpha);
    float cd = a->cd0 + a->k * cl * cl * ge + a->cdFlap * f->flapPos + a->cdGear * f->gearPos + 0.35f * beta * beta +
               sep * 1.4f * sa * sa + (a->jets ? jetDrag(f, c) : c->airbrake ? a->cdBrake : 0);
    if (c->airbrake && a->glider) cl -= 0.18f;
    if (a->jets && c->brake && f->onGround) cl *= 0.3f;     // spoilers up

    // --- body forces (wind axes -> body)
    float ca = fCos(alpha);
    float L = qS * cl, D = qS * cd;
    float Fx = f->thrust - D * ca + L * sa;
    float Fu = L * ca + D * sa;
    float Fy = qS * a->cyb * beta;

    // --- stability augmentation (depends on aircraft character and the assist setting)
    float as = a->assist * (c->assist == 2 ? 1.0f : c->assist == 1 ? 0.5f : 0.0f);
    if (c->assist == 2 && as < 0.45f) as = 0.45f;
    if (c->fight && c->assist == 1) as = 0.4f;
    float bank = flightBank(f), pit = c->pitch, rol = c->roll, yaw = c->yaw;
    bool steep = c->fight || a->agile;
    if (f->winch && !f->onGround) {
        // Winch launch: rotate progressively into the climb, never past about 40 degrees
        float full = CL(0.08f + f->agl * 0.016f, 0.08f, 0.68f), top = CL((f->ias - a->vs1 * 1.15f) * 0.13f, -0.1f, 0.70f);
        if (c->assist == 2) {
            float want = pit > 0.02f ? full : pit < -0.02f ? 0 : full * 0.55f;
            if (want > top) want = top;
            pit = (want - f->fwd.y) * 6 - f->q * 1.6f;
            rol = CL(rol - bank * 1.2f - f->p * 0.3f, -1, 1);
            yaw += beta * 2;
        } else if (f->fwd.y > full + 0.10f && pit > 0) pit *= 0.2f;
        f->hold = CL(f->fwd.y, -0.05f, 0.10f);
        f->easyI = 0;
    } else if (!f->onGround && c->assist == 2 && (c->stunt || f->stunt)) easyStunt(f, c, (clmax * 0.86f - a->cl0) / a->cla, qS, dt, &pit, &rol, &yaw);
    else if (!f->onGround && c->assist == 2) {
        // "Easy": attitude protection on every type.  Full stick can never stall, overbank or loop (that takes L + R: easyStunt).
        float ab = bank < 0 ? -bank : bank, ar = rol < 0 ? -rol : rol;
        float ph = f->ac->span * f->p * 0.04f;
        if (ar < 0.05f) rol = CL(-bank * 1.1f - ph, -0.6f, 0.6f);
        else if (ab > (steep ? 0.8f : 0.62f) && bank * rol > 0) { float top = (steep ? CL(0.96f + V * 0.0026f, 1.0f, 1.32f) : 0.80f); if (a->agile) top = jetBank(f, top); top -= ab; rol = CL((bank > 0 ? top : -top) * 3.0f - ph, -0.6f, 0.6f); }
        yaw += beta * 2.5f - f->r * 0.1f;
        float nz = 1.0f / CL(f->up.y, steep ? 0.24f : 0.5f, 1.0f);                       // load factor of a level turn
        float vs = (a->vs1 + (a->vs0 - a->vs1) * f->flapPos) * fSqrt(nz);
        float pitch = f->fwd.y;                                         // sine is close enough
        if (a->jets) f->hold -= flapD * a->clFlap * 0.85f / a->cla;     // no sinking when big flaps go up, no ballooning when they come down
        float want;                                                     // stick commands a pitch attitude
        if (pit > 0.04f || pit < -0.04f) { want = f->hold + pit * 0.45f * dt * 3; }
        else {                                                          // hands off: ease steep attitudes back
            want = f->hold;
            if (want > 0.16f) want += (0.16f - want) * dt * 0.7f;
            else if (want < -0.05f) want += (-0.03f - want) * dt * 0.7f;
        }
        f->hold = steep ? CL(want, -0.60f, 0.50f) : CL(want, -0.35f, 0.30f);
        float target = f->hold, slow = (f->ias - vs * 1.22f) / vs;
        if (slow < 0.25f) {                                             // running out of speed: lower the nose
            float lim = 0.14f + slow * 0.9f;
            if (target > lim) { target = lim; if (f->hold > lim + 0.05f) f->hold = lim + 0.05f; }
        }
        float fast = f->ias - a->vne * 0.86f;                           // overspeed: raise it
        if (fast > 0) { float lim = -0.10f + fast * 0.03f; if (target < lim) target = lim; }
        float sink = -f->vs - (0.5f + 0.22f * f->agl);                  // too fast for this height: help the flare
        if (f->agl < 16 && sink > 0 && !c->airbrake) target += CL(sink * 0.07f, 0, 0.14f);
        float hi = (clmax * 0.86f - a->cl0 - a->clFlap * f->flapPos * 0.85f) / a->cla;
        f->easyI = CL(f->easyI + (target - pitch) * dt * 1.6f, -0.8f, 0.8f);
        float q2 = a->vapp * a->vapp * 1.6f / (V2 + 1);                 // gain falls as dynamic pressure rises
        pit = ((target - pitch) * 8.0f - f->q * (1.5f + a->damp)) * CL(q2, 0.12f, 1.0f) + f->easyI * CL(q2, 0.25f, 1.0f) + (nz - 1) * 0.35f * CL(q2, 0.2f, 1);
        if (steep) {                                                    // fly the lift the turn needs, plus what corrects the attitude
            float n = CL(nz * (1 + (target - pitch) * V * 0.16f), -1, 5.5f);
            float aw = CL((n * mass * G / (qS + 1) - a->cl0) / a->cla, -0.1f, hi);
            pit = 0.02f + (-a->cma / a->cmde) * (aw - 0.02f) + ((aw - alpha) * 2.0f - (f->q - (n - f->up.y) * G / (V + 1)) * 0.36f) * CL(9600 / (V2 + 1), 0.3f, 2.5f);
        }
        if (alpha > hi) pit -= (alpha - hi) * 20;
        f->trim = 0;
    } else if (f->onGround && c->assist == 2 && !a->glider) {
        // Easy on the ground: gentle steering at any speed, wings level, automatic tail-up and rotation
        float rate = 2.0f / (ve + 3);
        yaw = CL((yaw * rate - f->r) * 3.5f + beta * 0.4f, -1, 1);
        rol = CL(-bank * 2 - f->p * 0.3f, -1, 1);
        bool go = f->ias > a->vrot;
        if (go && pit > 0.04f) pit = ((a->agile ? 0.20f : 0.125f) - f->fwd.y) * 4 - f->q * (1.2f + a->damp);
        else if (a->tailwheel) pit = f->ias > a->vrot * 0.6f && thr > 0.5f ? (0.045f - f->fwd.y) * 3 - f->q * 1.2f : 0.35f;
        else pit = CL(pit, -0.1f, 0.05f);
        f->trim = 0;
    } else if (!f->onGround && as > 0) {
        float ap = pit < 0 ? -pit : pit, ar = rol < 0 ? -rol : rol;
        if (ap < 0.08f && !f->stalled) f->trim = CL(f->trim - f->q * as * 1.6f * dt * 3, -0.6f, 0.6f);
        pit -= f->q * as * 0.55f;                           // pitch damper
        if (ar < 0.05f) {
            rol -= f->p * as * 0.35f;
            if (bank < 0.6f && bank > -0.6f) rol -= bank * as * 0.35f;      // gentle wing leveller
        } else if (!steep && ((bank > 0.96f && rol > 0) || (bank < -0.96f && rol < 0))) rol *= 1 - 0.8f * as;  // bank limiter
        yaw += beta * as * 2.2f;                            // keep the ball centred
        if (c->pitch <= 0.35f) {                            // stall protection
            float lim = (clmax - a->cl0 - a->clFlap * f->flapPos * 0.85f) / a->cla;
            if (alpha > lim * 0.88f) pit -= (alpha - lim * 0.88f) * as * 7;
        }
    }
    if (a->agile && c->assist == 1 && !f->onGround) pit = jetGuard(f, pit);
    if (f->onGround) { f->hold = CL(f->fwd.y, -0.05f, 0.12f); f->easyI = 0; }
    pit = CL(pit + f->trim, -1, 1); rol = CL(rol, -1, 1); yaw = CL(yaw, -1, 1);
    float rud = yaw;                                        // (the wheels steer with the pedals, whatever the rudder does)
    bool real = c->assist == 0;
    if (real) realHands(f, c, clmax, qS, qTail, dt, &pit, &rol, &rud);

    // --- moments
    float b2v = a->span * 0.5f * iv, c2v = a->chord * 0.5f * iv;
    float roughEff = 1 - 0.65f * sep;
    float Cl = a->clp * f->p * b2v + a->clda * rol * roughEff + a->clbeta * beta + (0.10f + 0.12f * cl) * f->r * b2v;
    float acrit = (clmax - a->cl0) / a->cla;
    float Cm = a->cma * (alpha - f->neutral) * (1 - 0.35f * sep) + a->cmq * f->q * c2v - a->clFlap * f->flapPos * 0.06f - sep * 0.10f * acrit;
    float Cn = a->cnbeta * beta + a->cnr * f->r * b2v + a->cnda * rol * (1 + 2 * cl);
    // asymmetric stall: a wing drops if there is yaw or slip, more so in the lively types
    if (sep > 0) Cl += sep * CL(f->r * 0.35f + beta * 0.5f + (1 - a->assist) * 0.02f, -0.08f, 0.08f);
    float qSb = qS * a->span, qSc = qS * a->chord;
    float Mr = qSb * Cl, Mp = qSc * Cm + qTail * a->chord * a->cmde * pit * (1 - (real ? 0.1f : 0.4f) * sep);
    float My = qSb * Cn + qTail * a->span * a->cndr * rud;
    // engine torque (roll left), slipstream swirl and P-factor (yaw left)
    float pw = a->torque * f->thrust * CL(1.0f - ve / (a->vcruise * 1.3f), 0.05f, 1.0f);
    if (real) pw = (pw - f->rig * qS) * (f->onGround && !a->tailwheel ? 0.6f : 1);     // (a nosewheel holds it straighter)
    float tqAssist = 1 - 0.7f * (c->assist == 2) - 0.35f * (c->assist == 1);
    Mr -= pw * 0.55f * tqAssist * (f->onGround ? 0.2f : 1);
    My -= pw * (0.55f + 2.0f * CL(alpha, 0, 0.3f)) * tqAssist;
    // turbulence
    Mr += f->gustP * qSb * 0.02f;
    Mp += f->gustQ * qSc * 0.05f;

    if (real) realMoments(f, cl, sep, b2v, qSb, &Mr, &Mp, &My);

    // --- world force
    fvec F = {0, -mass * G, 0};
    addScaled(&F, f->fwd, Fx);
    addScaled(&F, f->up, Fu);
    addScaled(&F, f->right, Fy);

    // --- winch launch
    if (f->winch) {
        fvec d = {f->winchPos.x - (float)f->x, f->winchPos.y - (float)f->y, f->winchPos.z - (float)f->z};
        float dl = fSqrt(dot(d, d));
        float hor = fSqrt(d.x * d.x + d.z * d.z);
        if (hor < 60 || -d.y > hor * 2.4f || (f->agl > 60 && f->vs < 0.4f)) f->winch = false;     // back-release: overhead, or climb finished
        else {
            float t = a->mass * G * CL((KTS_WINCH - V) * 0.09f + 0.25f, 0, 0.95f);
            addScaled(&F, d, t / dl);
        }
    }

    // --- ground contact
    bool wasGround = f->onGround;
    f->onGround = false;
    float aglCG = (float)(f->y - f->groundY);
    f->agl = aglCG + (a->tailwheel ? a->gear[0].z : a->gear[1].z);
    if (f->agl < 0) f->agl = 0;
    fvec gn = f->groundN;
    if (aglCG < a->span) {
        float vn0 = dot(f->v, gn);
        fvec omega = {f->fwd.x * f->p + f->right.x * f->q - f->up.x * f->r,
                      f->fwd.y * f->p + f->right.y * f->q - f->up.y * f->r,
                      f->fwd.z * f->p + f->right.z * f->q - f->up.z * f->r};
        float ks = a->mass * G / 0.055f, kd = 2 * 0.42f * fSqrt(ks * a->mass);
        ks *= 0.45f; kd *= 0.42f;
        for (int i = 0; i < 3; i++) {
            fvec g = a->gear[i], w = {0, 0, 0};
            if (a->retract && f->gearPos < 0.9f) g.z = !a->tailwheel ? -a->belly : i < 2 ? -0.6f : g.z;     // belly landing
            addScaled(&w, f->fwd, g.x);
            addScaled(&w, f->right, g.y);
            addScaled(&w, f->up, g.z);
            float pen = -(aglCG * gn.y + dot(w, gn));
            f->wheel[i] = pen > 0;
            if (pen <= 0) continue;
            f->onGround = true;
            fvec vc = cross(omega, w);
            vc.x += f->v.x; vc.y += f->v.y; vc.z += f->v.z;
            float vn = dot(vc, gn);
            float light = (a->glider && i != 1) || (!a->glider && i == (a->tailwheel ? 2 : 0)) ? 0.30f : 1.0f;
            float N = (ks * pen - kd * vn) * light;
            if (N < 0) N = 0;
            float nmax = a->mass * G * 6;
            if (N > nmax) N = nmax;
            // tyre friction in the ground plane, split along / across the wheel
            fvec fw = f->fwd;
            float steer = 0;
            if (i == (a->tailwheel ? 2 : 0) && !a->glider) {
                // steering angle limited so that full pedal corners at about 0.25 g, whatever the speed
                float base = a->gear[0].x - a->gear[2].x, lim = base * 2.5f / (ve * ve + 1);
                steer = yaw * CL(lim, 0, 0.45f);
                if (a->tailwheel) steer = -steer;
            }
            addScaled(&fw, gn, -dot(fw, gn));
            addScaled(&fw, f->right, steer);
            normalise(&fw);
            fvec sd = cross(fw, gn);
            float vl = dot(vc, fw), vs = dot(vc, sd);
            bool main = a->glider ? i == 1 : a->tailwheel ? i < 2 : i > 0;
            float mu = f->surface == SURF_RUNWAY ? 0.018f : 0.050f;
            if (c->brake && main) mu += c->wet ? 0.19f : 0.32f;
            if (a->retract && f->gearPos < 0.9f) mu = 0.45f;
            float side = f->surface == SURF_RUNWAY ? 0.75f : 0.55f;
            float fl = -CL(vl * 4.0f, -1, 1) * mu * N, fs = -CL(vs * 1.4f / (1 + (vl < 0 ? -vl : vl) * 0.14f), -1, 1) * side * N;   // grip follows slip angle
            fvec Fc = {0, 0, 0};
            addScaled(&Fc, gn, N);
            addScaled(&Fc, fw, fl);
            addScaled(&Fc, sd, fs);
            addScaled(&F, Fc, 1);
            fvec M = cross(w, Fc);
            Mr += dot(M, f->fwd);
            Mp += dot(M, f->right);
            My -= dot(M, f->up);
        }
        if (f->onGround && !wasGround) {
            f->touchSink = -vn0;
            f->touched = true;
            if (f->surface == SURF_WATER) f->crash = CRASH_WATER;
            else if (-vn0 > a->sinkLimit) f->crash = CRASH_SINK;
        }
        // structure strikes: wing tips and nose
        float tip = a->span * 0.5f;
        float hr = aglCG + f->right.y * tip, hl = aglCG - f->right.y * tip;
        float wingUp = a->glider ? 0.75f : 0.35f;           // dihedral allowance
        if ((hr < -wingUp || hl < -wingUp) && !a->glider) { if (V > (c->assist == 2 ? 24 : 6)) f->crash = CRASH_WING; }
        else if ((hr < -wingUp || hl < -wingUp) && V > 14) f->crash = CRASH_WING;
        float nose = aglCG + f->fwd.y * (a->tailwheel ? a->gear[0].x + 1.7f : a->jets ? a->noseF * 0.7f : 2.0f);
        if (nose < -0.15f && V > 4) f->crash = CRASH_NOSE;
        if (aglCG < -1.0f) f->crash = CRASH_TERRAIN;
        // glider wing resting on the ground keeps it from falling over
        if (c->assist == 2 && f->onGround && !a->glider) Mr -= bank * a->mass * 14 + f->p * a->ix * 2;     // Easy: planted on its wheels
        if (a->glider && f->onGround && ve < 12) { Mr -= bank * a->mass * 25 + f->p * a->ix * 3; }
    }

    // --- integrate (semi-implicit Euler)
    float im = 1.0f / mass;
    float ax = F.x * im, ay = F.y * im, az = F.z * im;
    fvec sf = {ax, ay + G, az};
    float gl = dot(sf, f->up) / G;
    f->g += (gl - f->g) * CL(8 * dt, 0, 1);
    if (!f->onGround && (f->g > a->gpos * 1.5f || f->g < a->gneg * 1.5f)) f->crash = CRASH_OVERSTRESS;
    if (f->ias > a->vne * 1.15f) f->crash = CRASH_OVERSTRESS;
    f->v.x += ax * dt; f->v.y += ay * dt; f->v.z += az * dt;
    f->x += f->v.x * dt; f->y += f->v.y * dt; f->z += f->v.z * dt;
    f->vs = f->v.y;
    f->p += Mr / a->ix * dt;
    f->q += Mp / a->iy * dt;
    f->r += My / a->iz * dt;
    if (V < 12) {                                           // aerodynamic damping vanishes: stop numerical creep
        float k = 1 - (12 - V) * 0.12f * dt;
        f->p *= k; f->q *= k; f->r *= k;
    }
    if (f->onGround && ve < 0.25f && (thr < 0.12f || c->brake)) { f->v.x *= 0.90f; f->v.z *= 0.90f; f->r *= 0.85f; }
    f->p = CL(f->p, -6, 6); f->q = CL(f->q, -3, 3); f->r = CL(f->r, -3, 3);

    // rotate the body axes
    fvec fw = f->fwd, ri = f->right, upv = f->up;
    addScaled(&fw, f->up, f->q * dt); addScaled(&fw, f->right, f->r * dt);
    addScaled(&ri, f->fwd, -f->r * dt); addScaled(&ri, upv, -f->p * dt);
    normalise(&fw);
    addScaled(&ri, fw, -dot(ri, fw));
    normalise(&ri);
    f->fwd = fw; f->right = ri;
    f->up = cross(ri, fw);
}
