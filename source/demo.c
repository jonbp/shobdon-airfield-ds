// Scenes for the title screen, as arcade games had them: two, then the picture with the name of the game again, then the next two.  Nothing in them is animated: the flight model flies the aircraft, on Easy, and
// a scene is only where it starts, what is done with the stick, and where the camera is.
#include <string.h>
#include "demo.h"
#include "ui.h"
#include "world.h"

typedef struct { float t, pitch, roll; bool stunt; } Move;      // the stick from this second on; stunt: L and R held, for rolls and loops
enum { PASS, SPOT, ROUND };
typedef struct {
    int ac;                             // -1: just the scenery
    int sky;
    float secs;
    float x, high, z, heading, speed;   // m, m above the airfield (0 = rolling on the runway), degrees, m/s
    Move move[4];
    int cam;                            // PASS: from a to b, looking at c.  SPOT: stands at a and follows it, closer from b.x metres on.
    fvec a, b, c;                       // ROUND: goes round it: a = angle at the start, degrees a second, distance; b.y = height above it
    const char *name, *what;            // NULL: those of the aircraft
} Scene;

#define RW26 262.7f                     // the threshold is at (404, -48); the hangars are on the north side, at negative z
static const Scene scenes[] = {
    {.ac = -1, .sky = 1, .secs = 11, .cam = PASS, .a = {1000, 150, 230}, .b = {190, 32, 10}, .c = {20, 0, -120}, .name = "Shobdon Airfield", .what = "Herefordshire"},
    {.ac = AC_CESSNA, .sky = 1, .secs = 10, .x = 262, .z = -29, .heading = RW26, .speed = 23, .move = {{1.5f, 0.6f}, {5, 0.25f}},
     .cam = SPOT, .a = {40, 2.5f, 24}, .b = {28}},
    {.ac = AC_SPITFIRE, .sky = 1, .secs = 9, .x = 760, .high = 17, .z = -93, .heading = RW26, .speed = 125, .move = {{5.9f, 0.8f}, {7.2f, 0.5f, -0.8f}},
     .cam = SPOT, .a = {60, 13, 42}, .b = {30}},
    {.ac = AC_PITTS, .sky = 1, .secs = 15, .x = 700, .high = 330, .z = 420, .heading = 300, .speed = 58, .move = {{0.8f, 1, 0, true}, {14}},
     .cam = ROUND, .a = {60, 5, 15}, .b = {0, 2.5f}},
    {.ac = AC_TYPHOON, .sky = 2, .secs = 10, .x = 1500, .high = 420, .z = 300, .heading = 280, .speed = 190, .move = {{2.5f, 0, 1, true}, {7.6f}},
     .cam = ROUND, .a = {215, 9, 27}, .b = {0, 5}},
    {.ac = AC_GLIDER, .sky = 2, .secs = 13, .x = 520, .high = 260, .z = 420, .heading = 285, .speed = 27, .move = {{0, 0, 0.35f}, {6, 0, 0}},
     .cam = ROUND, .a = {120, 11, 22}, .b = {0, 4}},
};

static int scene = -1;                  // the one on show
static int turn;                        // and the one after it
static float at;                        // seconds into it
static Setup plan;                      // the player's, while a scene is on

static void place(void)
{
    const Scene *s = &scenes[scene];
    fvec P = {(float)fl.x, (float)fl.y, (float)fl.z}, e, l = P;
    float base = airfields[0].p0;
    cam.fovScale = 4096;
    if (s->cam == PASS) {
        float k = at / s->secs;
        e = (fvec){s->a.x + (s->b.x - s->a.x) * k, base + s->a.y + (s->b.y - s->a.y) * k, s->a.z + (s->b.z - s->a.z) * k};
        l = (fvec){s->c.x, base + s->c.y, s->c.z};
        worldAhead((s->b.x - s->a.x) / s->secs, (s->b.z - s->a.z) / s->secs);
    } else if (s->cam == SPOT) {
        e = (fvec){s->a.x, base + s->a.y, s->a.z};
        float dx = P.x - e.x, dy = P.y - e.y, dz = P.z - e.z;
        cam.fovScale = 4096 * CLAMP(fSqrt(dx * dx + dy * dy + dz * dz) / s->b.x, 1.0f, 9.0f);
        worldAhead(0, 0);
    } else {
        float h = (s->heading + s->a.x + s->a.y * at) * (3.1415927f / 180);
        e = (fvec){P.x + fSin(h) * s->a.z, P.y + s->b.y, P.z - fCos(h) * s->a.z};
        worldAhead(fl.v.x, fl.v.z);
    }
    float g = groundHeight(e.x, e.z, NULL) + 1.5f;
    if (e.y < g) e.y = g;
    camLook(e, l);
}

void demoNext(void)
{
    if (scene < 0) plan = setup;
    scene = turn;
    turn = (turn + 1) % (int)(sizeof scenes / sizeof *scenes);
    const Scene *s = &scenes[scene];
    setup = (Setup){.mission = M_FREE, .ac = s->ac < 0 ? AC_CESSNA : s->ac, .end = 1, .sky = s->sky, .assist = 2};
    skySelect(setup.sky, setup.wx);
    gameStart();
    if (s->ac >= 0) {
        const Aircraft *a = &aircraft[s->ac];
        float y = s->high ? airfields[0].p0 + s->high : airfields[0].p0 + airfields[0].p1 * (s->x - airfields[0].x) + airfields[0].p2 * (s->z - airfields[0].z);
        flightInit(&fl, a, s->x, y, s->z, s->heading * (3.1415927f / 180), s->speed, !s->high);
        fl.rpm = a->rpmMax * 0.9f;
        ct.throttle = a->glider ? 0 : 1;
        ct.brake = false;
        ct.flaps = 0;
        if (s->high && a->retract) { ct.gearDown = false; fl.gearPos = 0; }
    }
    at = 0;
    hudDemo(s->name ? s->name : aircraft[s->ac].name, s->what ? s->what : aircraft[s->ac].role);
    place();
}

bool demoStep(int vb)
{
    const Scene *s = &scenes[scene];
    at += vb / 60.0f;
    if (s->ac >= 0) {
        ct.pitch = ct.roll = 0;
        ct.stunt = false;
        for (int i = 0; i < 4; i++) if (at >= s->move[i].t && (i == 0 || s->move[i].t > 0)) { ct.pitch = s->move[i].pitch; ct.roll = s->move[i].roll; ct.stunt = s->move[i].stunt; }
        weatherStep(&fl, vb / 60.0f);
        gameFly(vb);
    }
    place();
    return at < s->secs && !fl.crash;
}

void demoEnd(void)
{
    if (scene < 0) return;
    scene = -1;
    setup = plan;
    skySelect(setup.sky, setup.wx);
    gameStart();
    hudClear();
}
