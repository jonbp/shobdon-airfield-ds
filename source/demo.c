// Scenes for the title screen, one after the other, as arcade games had them.  Nothing in them is animated: the flight model flies our aircraft,
// on Easy, combat.c flies the others, and a scene is only who starts where, what is done with the stick, and where the camera is.
#include <string.h>
#include <time.h>
#include "audio.h"
#include "combat.h"
#include "demo.h"
#include "ui.h"
#include "world.h"

typedef struct { float t, pitch, roll; bool stunt; } Move;      // the stick from this second on; stunt: L and R held, for rolls and loops
enum { PASS, SPOT, ROUND, WITH, RAID };
enum { US, RAIDER, DAKOTA };
typedef struct {
    int ac;                             // -1: just the scenery
    float secs;
    float x, high, z, heading, speed;   // m, m above the airfield (0 = rolling on the runway), degrees, m/s
    bool land;                          // wheels and flaps down, little power
    Move move[4];
    int cam;                            // PASS: from a to b, looking at c.  SPOT: stands at a and follows it, closer from b.x metres on.
    int on;                             // ROUND: goes round this one: a = angle at the start, degrees a second, distance; b.y = height above it
    fvec a, b, c;                       // WITH: flies with this one, a to its right, above and ahead, and looks past it to the other: b.x of the way there; b.z = zoom
                                        // RAID: stands at a, follows the first raider and then its bombs down to the hangar, closer from b.x metres on
    const char *name, *what;            // NULL: those of the aircraft
    Cast cast[3];                       // a fight, if there is anybody in it
    float hunt, fire, keep;             // from these seconds on we go after the raider, and shoot; how far behind it we stay
} Scene;

#define RW26 262.7f                     // the threshold is at (404, -48); the hangars are on the north side, at z = -220 to -250
static const Scene scenes[] = {
    {.ac = -1, .secs = 11, .cam = PASS, .a = {1000, 150, 230}, .b = {190, 32, 10}, .c = {20, 0, -120}, .name = "Shobdon Airfield", .what = "Herefordshire"},
    {.ac = AC_CHIPMUNK, .secs = 9, .x = 290, .high = 34, .z = -290, .heading = RW26, .speed = 46,
     .cam = PASS, .a = {30, 3, -148}, .b = {84, 6, -146}, .c = {62, 6, -178}, .name = "Control tower", .what = "Shobdon Information"},
    {.ac = AC_CESSNA, .secs = 10, .x = 262, .z = -29, .heading = RW26, .speed = 23, .move = {{1.5f, 0.6f}, {5, 0.25f}},
     .cam = SPOT, .a = {40, 2.5f, 24}, .b = {28}},
    {.ac = -1, .secs = 8, .cam = PASS, .a = {-62, 4, -250}, .b = {-34, 13, -176}, .c = {34, 6, -218}, .name = "Main hangar", .what = "Built in the war"},
    {.ac = AC_SPITFIRE, .secs = 13, .x = 1200, .high = 520, .z = 700, .heading = 290, .speed = 100,
     .cam = WITH, .on = RAIDER, .a = {7, 3.5f, 24}, .b = {0.35f, 0, 1.2f}, .name = "Dogfight", .what = "Spitfire and Bf 109",
     .cast = {{CAST_109, {0, 3, 100}, 0, 100, 0.45f, 22}}, .hunt = 0.01f, .fire = 2.5f, .keep = 95},
    {.ac = -1, .secs = 8, .cam = PASS, .a = {12, 3, -160}, .b = {66, 4, -158}, .c = {42, 2, -188}, .name = "Clubhouse and cafe", .what = "A wartime hut"},
    {.ac = AC_PITTS, .secs = 15, .x = 700, .high = 330, .z = 420, .heading = 300, .speed = 58, .move = {{0.8f, 1, 0, true}, {14}},
     .cam = ROUND, .a = {60, 5, 15}, .b = {0, 2.5f}},
    {.ac = -1, .secs = 10, .cam = PASS, .a = {640, 75, -60}, .b = {-60, 40, 20}, .c = {-420, 0, 57}, .name = "Runway 26", .what = "On wartime concrete"},
    {.ac = AC_SPITFIRE, .secs = 15, .x = 997, .high = 180, .z = -341, .heading = RW26, .speed = 80,
     .cam = RAID, .a = {-250, 8, -160}, .b = {190}, .name = "Air raid", .what = "Heinkels over Shobdon",
     .cast = {{CAST_HEINKEL, {0, -30, 260}, 0, 66, 0, 32, true}, {CAST_HEINKEL, {30, -16, 200}, 0, 66, 0, 16, true}}, .hunt = 0.01f, .fire = 8, .keep = 200},
    {.ac = AC_TYPHOON, .secs = 10, .x = 1500, .high = 420, .z = 300, .heading = 280, .speed = 190, .move = {{2.5f, 0, 1, true}, {7.6f}},
     .cam = ROUND, .a = {215, 9, 27}, .b = {0, 5}},
    {.ac = AC_GLIDER, .secs = 10, .x = 500, .high = 46, .z = -300, .heading = RW26, .speed = 27,
     .cam = PASS, .a = {395, 4, -150}, .b = {330, 9, -140}, .c = {346, 4, -205}, .name = "Gliding club", .what = "Hangar and trailers"},
    {.ac = AC_GLIDER, .secs = 13, .x = 520, .high = 260, .z = 420, .heading = 285, .speed = 27, .move = {{0, 0, 0.35f}, {6, 0, 0}},
     .cam = ROUND, .a = {120, 11, 22}, .b = {0, 4}},
    {.ac = AC_SPITFIRE, .secs = 14, .x = 3600, .high = 480, .z = 1500, .heading = 290, .speed = 71,
     .cam = ROUND, .on = DAKOTA, .a = {30, 9, 40}, .b = {0, 7}, .name = "Escort", .what = "A Dakota on its way home",
     .cast = {{CAST_109, {51, 2, -165}, 0, 96, 0, 12, true}, {CAST_DAKOTA, {32, -3, 14}, 0, 70, 0, 100}}, .hunt = 7.4f, .fire = 8, .keep = 90},
    {.ac = -1, .secs = 8, .cam = PASS, .a = {112, 10, -148}, .b = {172, 5, -194}, .c = {224, 3, -236}, .name = "Helicopter hangar", .what = "East apron"},
    {.ac = AC_747, .secs = 11, .x = 1500, .high = 620, .z = 900, .heading = 300, .speed = 105, .move = {{3, 0, 0.3f}, {7}},
     .cam = ROUND, .a = {40, 9, 95}, .b = {0, 14}},
    {.ac = AC_MUSTANG, .secs = 10.5f, .x = 900, .high = 460, .z = 900, .heading = 250, .speed = 100,
     .cam = WITH, .on = US, .a = {4, 4, -19}, .b = {0.5f, 0, 1.5f}, .name = "Interception", .what = "Mustang and Heinkel",
     .cast = {{CAST_HEINKEL, {25, 12, 300}, 0.15f, 66, 0, 26}}, .hunt = 0.01f, .fire = 2, .keep = 170},
    {.ac = AC_TWIN, .secs = 10, .x = 650, .high = 27, .z = -80, .heading = RW26, .speed = 37, .land = true,
     .cam = SPOT, .a = {285, 3, 6}, .b = {32}},
    {.ac = AC_SPITFIRE, .secs = 9, .x = 760, .high = 17, .z = -93, .heading = RW26, .speed = 125, .move = {{5.9f, 0.8f}, {7.2f, 0.5f, -0.8f}},
     .cam = SPOT, .a = {60, 13, 42}, .b = {30}},
};

static int scene = -1;                  // the one on show
static int turn;                        // and the one after it
static float at;                        // seconds into it
static Setup plan;                      // the player's, while a scene is on

// Every scene has its own light and weather, drawn by lot, and never those of the scene before
static u32 luck;
static u8 lastSky = 255, lastWx = 255;
static int draw(int n) { luck = luck * 1664525u + 1013904223u; return (luck >> 16) % n; }
static void drawLots(void)
{
    static const u8 light[8] = {0, 0, 1, 1, 1, 2, 2, 3};    // night less often: there is least to see
    if (!luck) luck = (u32)time(NULL) * 2654435761u ^ g_vblanks;
    int s, w;
    do s = light[draw(8)]; while (s == lastSky);
    do w = draw(NUM_WEATHER); while (w == lastWx || (s == 3 && weathers[w].vis));      // (and in the clear: rain at night is all black)
    setup.sky = lastSky = s; setup.wx = lastWx = w;
}

static float since;                      // seconds since the raider was hit for the last time, or since its bombs began to fall
static Actor prey, ours, hit;            // the raider, and whoever the camera is with; the raider when `since` began
static fvec eye;

static float smooth(float t) { t = CLAMP(t, 0, 1); return t * t * (3 - 2 * t); }
static fvec blend(fvec a, fvec b, float k) { return (fvec){a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k}; }
static float apart(fvec a, fvec b) { a = (fvec){a.x - b.x, a.y - b.y, a.z - b.z}; return fSqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

static void place(float dt)
{
    const Scene *s = &scenes[scene];
    const float base = airfields[0].p0;
    fvec P = {(float)fl.x, (float)fl.y, (float)fl.z}, goal, l = P;
    float zoom = 1;
    ours = (Actor){P, fl.v, flightHeading(&fl), false};
    if (s->cast[0].hp) {
        combatActor(0, &prey);           // (once it has hit the ground: where it was)
        if (!since) hit = prey;
        if (s->cam == RAID ? combatGoal(0, &goal) : prey.dying) since += dt;
        if (s->on == DAKOTA) combatActor(-1, &ours);
    }
    if (s->cam == PASS) {
        float k = at / s->secs;
        eye = (fvec){s->a.x + (s->b.x - s->a.x) * k, base + s->a.y + (s->b.y - s->a.y) * k, s->a.z + (s->b.z - s->a.z) * k};
        l = (fvec){s->c.x, base + s->c.y, s->c.z};
        worldAhead((s->b.x - s->a.x) / s->secs, (s->b.z - s->a.z) / s->secs);
    } else if (s->cam == SPOT || s->cam == RAID) {
        eye = (fvec){s->a.x, base + s->a.y, s->a.z};
        if (s->cam == RAID) {           // the bombs fall as in combat.c
            fvec b = {hit.at.x + hit.v.x * since, hit.at.y - 4.905f * since * since, hit.at.z + hit.v.z * since};
            if (b.y < goal.y) b = goal;
            l = since ? blend(prey.at, blend(b, goal, smooth(since * 0.18f)), smooth(since * 0.7f)) : prey.at;
        }
        zoom = CLAMP(apart(l, eye) / s->b.x, 1.0f, 9.0f);
        worldAhead(0, 0);
    } else if (s->cam == ROUND) {
        float h = (s->heading + s->a.x + s->a.y * at) * (3.1415927f / 180);
        l = ours.at;
        eye = (fvec){l.x + fSin(h) * s->a.z, l.y + s->b.y, l.z - fCos(h) * s->a.z};
        worldAhead(ours.v.x, ours.v.z);
    } else {
        const Actor *with = s->on == RAIDER ? &prey : &ours;
        float sn = fSin(with->hdg), cs = fCos(with->hdg), look = s->b.x;
        if (with->dying) {              // it falls: the camera drops back a little and goes down with it
            float v = dt * (1 - 0.6f * smooth(since * 0.5f)), d;
            eye = (fvec){eye.x + hit.v.x * v, eye.y, eye.z + hit.v.z * v};
            fvec e = {eye.x, CLAMP(eye.y, prey.at.y - 5, prey.at.y + 14), eye.z};
            if ((d = apart(e, prey.at)) > 42) e = blend(prey.at, e, 42 / d);
            eye = e;
            look *= 1 - smooth(since * 0.8f);
        } else {
            eye = (fvec){with->at.x + cs * s->a.x + sn * s->a.z, with->at.y + s->a.y, with->at.z + sn * s->a.x - cs * s->a.z};
            if (s->on == US) look += (0.92f - look) * smooth(since * 0.5f);
        }
        l = blend(with->at, s->on == RAIDER ? P : prey.at, look);
        zoom = s->b.z;
        worldAhead(with->v.x, with->v.z);
    }
    float g = groundHeight(eye.x, eye.z, NULL) + 1.5f;
    if (eye.y < g) eye.y = g;
    cam.fovScale = 4096 * zoom;
    camLook(eye, l);
}

static bool hunt(const Scene *s)        // after the raider, as somebody with a D-pad would; true: fire
{
    fvec d;
    float range, turn, v = fSqrt(fl.v.x * fl.v.x + fl.v.y * fl.v.y + fl.v.z * fl.v.z);
    bool on;
    if (!combatAim(&d, &range, &on)) {                      // that was that
        ct.pitch = CLAMP((0.12f - fl.hold) * 6, -1, 1);
        ct.roll = CLAMP((0.35f + fl.right.y) * 2, -1, 1);
        return false;
    }
    turn = fAtan2(d.x, -d.z) - flightHeading(&fl);
    if (turn > 3.1415927f) turn -= 6.2831853f; else if (turn < -3.1415927f) turn += 6.2831853f;
    ct.roll = CLAMP((CLAMP(turn * 3.5f, -0.95f, 0.95f) + fl.right.y) * 2.5f, -1, 1);
    ct.pitch = CLAMP((d.y - fl.hold) * 8, -1, 1);
    ct.throttle = CLAMP(0.62f + (fSqrt(prey.v.x * prey.v.x + prey.v.z * prey.v.z) + CLAMP((range - s->keep) * 0.2f, -12, 25) - v) * 0.06f, 0, 1);
    return on && at >= s->fire && range < 480;
}

void demoNext(void)
{
    if (scene < 0) plan = setup;
    scene = turn;
    turn = (turn + 1) % (int)(sizeof scenes / sizeof *scenes);
    const Scene *s = &scenes[scene];
    int cast = 0;
    while (cast < 3 && s->cast[cast].hp) cast++;
    setup = (Setup){.mission = !cast ? M_FREE : s->cam == RAID ? M_DEFEND : M_FIGHT, .ac = s->ac < 0 ? AC_CESSNA : s->ac, .end = 1, .assist = 2};
    drawLots();
    skySelect(setup.sky, setup.wx);
    gameStart();
    if (s->ac >= 0) {
        const Aircraft *a = &aircraft[s->ac];
        float y = s->high ? airfields[0].p0 + s->high : airfields[0].p0 + airfields[0].p1 * (s->x - airfields[0].x) + airfields[0].p2 * (s->z - airfields[0].z);
        flightInit(&fl, a, s->x, y, s->z, s->heading * (3.1415927f / 180), s->speed, !s->high);
        fl.rpm = a->rpmMax * 0.9f;
        ct.throttle = a->glider ? 0 : s->land ? 0.35f : a->jets && !a->agile ? 0.6f : 1;
        ct.brake = false;
        ct.flaps = s->land && a->flapSteps;
        fl.flapPos = s->land && a->flapSteps ? 1.0f / a->flapSteps : 0;
        if (s->high && a->retract && !s->land) { ct.gearDown = false; fl.gearPos = 0; }
    }
    float low = (s->ac < 0 ? airfields[0].p0 : (float)fl.y) + 330;       // solid cloud stays above what we have come to see
    if (wx.base && wx.base < low) { wx.top += low - wx.base; wx.base = low; }
    if (cast) combatStage(s->cast, cast);
    at = since = 0;
    hudDemo(s->name ? s->name : aircraft[s->ac].name, s->what ? s->what : aircraft[s->ac].role);
    place(0);
}

bool demoStep(int vb)
{
    const Scene *s = &scenes[scene];
    float dt = vb / 60.0f;
    at += dt;
    weatherStep(&fl, dt);
    fl.wind = (fvec){0, 0, 0}; fl.gustP = fl.gustQ = fl.lift = 0;       // for the eye only: a flight has to go where the camera is
    if (s->ac >= 0) {
        bool fire = false;
        ct.pitch = ct.roll = 0;
        ct.stunt = false;
        for (int i = 0; i < 4; i++) if (at >= s->move[i].t && (i == 0 || s->move[i].t > 0)) { ct.pitch = s->move[i].pitch; ct.roll = s->move[i].roll; ct.stunt = s->move[i].stunt; }
        if (s->hunt && at >= s->hunt) fire = hunt(s);
        else if (s->on == DAKOTA) {                         // keep it company
            float along = (ours.at.x - (float)fl.x) * fl.fwd.x + (ours.at.z - (float)fl.z) * fl.fwd.z - s->cast[1].at.z;
            ct.throttle = CLAMP(0.45f + along * 0.04f + (70 - fl.ias) * 0.06f, 0, 1);
        }
        if (s->cam == RAID && since) {                      // too far away for anybody to see how it flies, and there is much else to draw
            fl.v.y -= fl.v.y * dt;
            fl.x += fl.v.x * dt; fl.y += fl.v.y * dt; fl.z += fl.v.z * dt;
        } else {
            gameFly(vb);
        }
        audioMuted = true;                                  // (there is music)
        combatStep(dt, vb, fire);
        audioMuted = false;
    }
    place(dt);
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
