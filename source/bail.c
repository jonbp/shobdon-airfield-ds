// Baling out: airmen who tumble clear, open their parachutes and drift down on the wind.
#include <math.h>
#include <string.h>
#include "bail.h"
#include "scene.h"
#include "world.h"

typedef struct {
    bool on, ours, down;
    float x, y, z, ground;
    fvec v;
    float t, wait, open;                                    // time out of the aircraft, until the ripcord; how far the canopy has filled, 0..1
    float a, b, spin;                                       // tumbling
    float landed;                                           // seconds on the ground
    fvec up;                                                // the way the lines pull
} Airman;
#define MAXMEN 6
static Airman man[MAXMEN];
static u32 seed = 5;
static float rand1(void) { seed = seed * 1664525u + 1013904223u; return (float)(s32)(seed >> 8 & 0xFFFF) * (1.0f / 32768) - 1; }     // -1..1
static float len(fvec a) { return fSqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

static fvec eye;                                            // camera, relative to the man it follows
static float orbit;
static bool eyeSet;

void bailClear(void) { memset(man, 0, sizeof man); eyeSet = false; }

void bailJump(fvec at, fvec v, fvec up, float freeFall, bool ours)
{
    Airman *m = &man[0];
    for (int i = 0; i < MAXMEN; i++) {                      // a free place, or that of whoever has been out longest
        if (!man[i].on) { m = &man[i]; break; }
        if (!man[i].ours && (m->ours || man[i].t > m->t)) m = &man[i];
    }
    memset(m, 0, sizeof *m);
    m->on = true; m->ours = ours;
    m->x = at.x + up.x * 1.6f; m->y = at.y + up.y * 1.6f; m->z = at.z + up.z * 1.6f;
    m->v = (fvec){v.x * 0.92f + up.x * 8 + rand1() * 2, v.y * 0.92f + up.y * 8, v.z * 0.92f + up.z * 8 + rand1() * 2};
    m->wait = freeFall;
    m->spin = 3.4f + rand1();
    m->b = rand1() * 3;
    m->up = up;
    m->ground = groundHeight(m->x, m->z, NULL);
    if (m->y - m->ground < 260) m->wait *= 0.4f;            // no time to lose
}

void bailStep(float dt)
{
    static u8 turn;
    turn++;
    for (int i = 0; i < MAXMEN; i++) {
        Airman *m = &man[i];
        if (!m->on) continue;
        m->t += dt;
        if (((turn + i) & 7) == 0) m->ground = groundHeight(m->x, m->z, NULL);
        if (m->down) {
            if ((m->landed += dt) > 30) m->on = false;
            continue;
        }
        fvec air = {m->v.x - wx.vx, m->v.y, m->v.z - wx.vz};        // how the air rushes past
        float s = len(air) + 0.01f;
        if (m->t < m->wait) {
            float k = 9.81f / (52 * 52) * s * dt;           // falls at 52 m/s in the end
            m->v.x -= air.x * k; m->v.y -= air.y * k + 9.81f * dt; m->v.z -= air.z * k;
            m->a += m->spin * dt; m->b += 0.9f * dt;
        } else {
            if (m->open < 1) { m->open += dt * 1.15f; if (m->open > 1) m->open = 1; }
            float k = CLAMP(dt * (0.5f + 2.6f * m->open * m->open), 0, 1);
            m->v.x -= air.x * k; m->v.y -= (air.y + 5.5f) * k; m->v.z -= air.z * k;
            m->b += 0.12f * dt;
            // the canopy trails behind him, then swings overhead
            float since = m->t - m->wait, sway = 0.06f + 0.5f * (since > 0.9f ? 1 / (1 + (since - 0.9f) * 0.8f) : 0), w = since * 2.1f + i;
            fvec u = {-air.x / s + fSin(w) * sway, -air.y / s, -air.z / s + fSin(w * 0.83f + 1) * sway};
            k = CLAMP(dt * 5, 0, 1);
            m->up.x += (u.x - m->up.x) * k; m->up.y += (u.y - m->up.y) * k; m->up.z += (u.z - m->up.z) * k;
            s = len(m->up);
            if (s < 0.1f) m->up = (fvec){0, 1, 0}; else { m->up.x /= s; m->up.y /= s; m->up.z /= s; }
        }
        m->x += m->v.x * dt; m->y += m->v.y * dt; m->z += m->v.z * dt;
        if (m->y < m->ground + 1.4f) { m->y = m->ground + 1.4f; m->down = true; if (m->open < 1) m->on = m->ours; }
    }
}

void bailDraw(void)
{
    for (int i = 0; i < MAXMEN; i++) {
        const Airman *m = &man[i];
        if (!m->on) continue;
        float dx = m->x - FX2F(cam.pos.x), dy = m->y - FX2F(cam.pos.y), dz = m->z - FX2F(cam.pos.z);
        float depth = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096), side = fabsf(dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096);
        if (depth < -8 || side > depth + 12 || depth > 2200) continue;
        fvec u, r, f;
        float cb = fCos(m->b), sb = fSin(m->b);
        if (m->t < m->wait) {                               // head over heels
            float ca = fCos(m->a), sa = fSin(m->a);
            r = (fvec){cb, 0, sb}; u = (fvec){sb * sa, ca, -cb * sa}; f = (fvec){sb * ca, -sa, -cb * ca};
        } else {
            u = m->down ? (fvec){0, 1, 0} : m->up;
            fvec h = {sb, 0, -cb};                          // the way he faces, square to the lines
            r = (fvec){h.y * u.z - h.z * u.y, h.z * u.x - h.x * u.z, h.x * u.y - h.y * u.x};
            float l = len(r);
            if (l < 0.05f) r = (fvec){1, 0, 0}; else { r.x /= l; r.y /= l; r.z /= l; }
            f = (fvec){u.y * r.z - u.z * r.y, u.z * r.x - u.x * r.z, u.x * r.y - u.y * r.x};
        }
        if (depth < 420) airmanDraw(m->t >= m->wait, m->x, m->y, m->z, r, u, f, 1, 1);
        if (m->open <= 0) continue;
        float o = m->open, wide = 0.10f + 0.90f * o * o * (3 - 2 * o) + 0.14f * fSin(o * 3.1416f) * o, tall = 1.12f - 0.12f * o;
        if (m->down) {                                      // it falls in on itself, downwind
            float q = CLAMP(m->landed / 2.2f, 0, 1), c = fCos(q * 1.45f), s = fSin(q * 1.45f), l = fSqrt(wx.vx * wx.vx + wx.vz * wx.vz) + 0.01f;
            fvec d = {wx.vx / l, 0, wx.vz / l};
            u = (fvec){d.x * s, c, d.z * s}; r = (fvec){-d.z, 0, d.x};
            f = (fvec){u.y * r.z - u.z * r.y, u.z * r.x - u.x * r.z, u.x * r.y - u.y * r.x};
            wide *= 1 - 0.75f * q; tall *= 1 - 0.25f * q;
        }
        airmanDraw(2, m->x, m->y - (m->down ? 0.8f : 0), m->z, r, u, f, wide, tall);
    }
}

static const Airman *ours(void)
{
    for (int i = 0; i < MAXMEN; i++) if (man[i].on && man[i].ours) return &man[i];
    return NULL;
}

int bailStage(void)
{
    const Airman *m = ours();
    return !m ? 0 : m->down ? (m->landed > 2.5f ? 3 : 2) : m->t < m->wait ? 1 : 2;
}

static void film(const Airman *m, float R, float H, float k, fvec *at, fvec *look)
{
    eye.x += (fSin(orbit) * R - eye.x) * k; eye.y += (H - eye.y) * k; eye.z += (fCos(orbit) * R - eye.z) * k;
    *at = (fvec){m->x + eye.x, m->y + eye.y, m->z + eye.z};
    float g = groundHeight(at->x, at->z, NULL) + 1.2f;
    if (at->y < g) at->y = g;
    *look = (fvec){m->x + m->up.x * 3.4f * m->open, m->y - 0.3f + m->up.y * 2.6f * m->open, m->z + m->up.z * 3.4f * m->open};
}

bool bailCamera(float dt, fvec wreck, fvec *at, fvec *look)
{
    const Airman *m = ours();
    if (!m) return false;
    float want = fAtan2(m->x - wreck.x, m->z - wreck.z), since = m->t - m->wait;     // from the far side, so that the wreck is behind him
    want += since < 1.6f ? 1.35f : 0.30f + 1.05f / (since - 0.6f) + since * 0.03f;     // but from the side while the canopy streams out towards us
    if (!eyeSet) {                                          // start from wherever the camera was
        eyeSet = true;
        eye = (fvec){FX2F(cam.pos.x) - m->x, FX2F(cam.pos.y) - m->y, FX2F(cam.pos.z) - m->z};
        orbit = want;
    }
    float d = want - orbit;
    while (d > 3.1415927f) d -= 6.2831853f;
    while (d < -3.1415927f) d += 6.2831853f;
    orbit += CLAMP(d, -0.7f * dt, 0.7f * dt);
    film(m, 6.5f + 9.5f * m->open, 1.2f + 2.0f * m->open, CLAMP(dt * 2.4f, 0, 1), at, look);
    return true;
}

bool bailWatch(float dt, fvec *at, fvec *look)
{
    static const Airman *who;
    static u32 seen;
    if (!who || g_vblanks - seen > 20 || !who->on) {        // a fresh look: whoever jumped last
        who = NULL;
        for (int i = 0; i < MAXMEN; i++) if (man[i].on && !man[i].ours && man[i].landed < 6 && (!who || man[i].t < who->t)) who = &man[i];
        if (!who) return false;
        orbit = fAtan2(FX2F(cam.pos.x) - who->x, FX2F(cam.pos.z) - who->z) + 0.5f;       // seen from our side
        eye = (fvec){fSin(orbit) * 18, 3, fCos(orbit) * 18};
    }
    seen = g_vblanks;
    orbit += dt * 0.15f;
    film(who, 18, 3, CLAMP(dt * 3, 0, 1), at, look);
    return true;
}
