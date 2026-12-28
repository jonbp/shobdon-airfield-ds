// Missions, simulation step, landing assessment.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "audio.h"
#include "save.h"
#include "bail.h"
#include "combat.h"
#include "game.h"
#include "mp.h"
#include "photo.h"
#include "race.h"
#include "traffic.h"
#include "world.h"

const Mission missions[NUM_MISSION] = {
    {"Free flight", "Go where you like, then land at any airfield. Tips on the top screen show you how."},
    {"First circuit", "Learn the real circuit at Shobdon: take off, follow six hoops round to the left at 1300 ft, then land."},
    {"Landing practice", "You start in the air, lined up with the runway. Slow down, glide in and touch down gently."},
    {"Marches tour", "A sightseeing trip through six big hoops: Mortimer's Cross, Wigmore Castle, Presteigne, Kington and home."},
    {"Soaring", "A winch pulls your glider up. Circle in rising air under the clouds, gain 2500 ft, then land back."},
    {"Dogfight", "You against the raiders: five waves of Heinkels and Messerschmitts over the airfield. Hold *A* to fire."},
    {"Defend Shobdon", "Heinkels are coming to bomb the four hangars. Shoot them down, or at least spoil their aim, before they get there."},
    {"Escort", "Bring a Dakota home to Shobdon. Messerschmitts will try to shoot it down, so stay close and drive them off."},
    {"Endless raids", "They keep coming, more of them and better every time. How many points can you get before they get you?"},
    {"Sightseeing", "Find twelve real landmarks around the Marches, and photograph them for your album. Any aircraft but the glider."},
    {"Engine failure", "Your engine is about to stop. Glide to the runway, or land in a field if you cannot reach it."},
    {"King's Cup", "The famous air race, held at Shobdon three times. Two laps against five others, and the slowest start first."},
    {"Airship", "A giant airship is on its way, with a hangar full of fighters. Set its three gas cells on fire to bring it down!"},
};
Setup setup = {.sky = 1, .wx = 1, .assist = 2, .end = 1};
Flight fl;
Controls ct;
Result result;
bool g_started, g_over;
float g_time;

const Gate circuit[NUM_CIRCUIT] = {
    {-1500, 160, 420, "Upwind"}, {-2180, 1500, 850, "Crosswind"}, {-1200, 3165, 1000, "Pembridge"},
    {1500, 2830, 1000, "Eardisland"}, {2560, 1300, 750, "Base leg"}, {1750, -215, 330, "Final 26"}};
static const Gate tour[] = {
    {2521, -2905, 1100, "Mortimer's Cross"}, {4425, -6110, 1500, "Croft Ambrey"}, {811, -8529, 1500, "Wigmore Castle"},
    {-8512, -3421, 1500, "Presteigne"}, {-10073, 4316, 1500, "Kington"}, {-803, 2567, 1000, "Pembridge"}};
static const Gate *gates;
static int ngates, gate;
static float field0;                    // elevation used for gate heights, m
static float prevSide;
static float stopT, crashT, maxAlt, startAlt;
static char msg[80], toast[48];
static float msgT, toastT;
static int msgPal;
static bool goalDone, scoredTouch;
static float tdSink, tdOff, tdDist;
bool optFail;
static float failT;                     // seconds in the air until the engine stops; 0 = it will not
static u32 dice, lot;                   // lot: where the engine fails in M_ENGINE, drawn again after every flight
static float chance(void) { dice = (dice + g_vblanks) * 1664525u + 1013904223u; return (dice >> 16) * (1 / 65536.0f); }        // 0 .. 1
static bool tdRunway;
static int bounces, missed;

void gameSay(const char *s, float secs, int pal) { snprintf(msg, sizeof msg, "%s", s); msgT = secs; msgPal = pal; }
void gameToast(const char *s) { snprintf(toast, sizeof toast, "%s", s); toastT = 1.2f; }
const char *gameMessage(int *pal)
{
    const char *tip = coachTip(pal);
    if (tip && *pal == 3 && !fl.crash) return tip;          // danger comes first
    if (toastT > 0) { *pal = 0; return toast; }
    if (msgT > 0) { *pal = msgPal; return msg; }
    return tip;
}
bool gameGoalDone(void) { return goalDone; }
int gameHoops(int *through) { *through = gate - missed; return ngates; }
float gameGain(void) { return (float)fl.y - startAlt; }
float gameBestGain(void) { return maxAlt - startAlt; }

static float planeY(const Airfield *a, float x, float z) { return a->p0 + a->p1 * (x - a->x) + a->p2 * (z - a->z); }

bool gameFieldOk(int f)
{
    if (setup.mission == M_CIRCUIT || setup.mission == M_TOUR || setup.mission == M_DEFEND || setup.mission == M_ESCORT || raceOn()) return f == 0;
    return true;
}

static float runwayLen(const Runway *r) { float dx = r->bx - r->ax, dz = r->bz - r->az; return fSqrt(dx * dx + dz * dz); }
bool gameLong(int ac, const Runway *r) { return !aircraft[ac].runway || (!r->grass && runwayLen(r) >= aircraft[ac].runway); }
bool gameFits(int ac, int f)
{
    const Airfield *a = &airfields[f];
    for (int i = 0; i < a->nrw; i++) if (gameLong(ac, &a->rw[i])) return true;
    return false;
}
bool gameAcOk(int ac)
{
    if (combatOn()) return !mpOn || aircraft[ac].guns > 0;          // (alone, there are weapons to hang under anything)
    if (raceOn()) return raceEntry(ac);
    if (mpOn && !mpHost()) return gameFits(ac, mpGame.field);       // the airfield is not ours to choose
    if (setup.mission == M_SOAR) return aircraft[ac].glider;
    if (aircraft[ac].glider) return setup.mission != M_CIRCUIT && setup.mission != M_TOUR && setup.mission != M_PHOTO && setup.mission != M_ENGINE;
    return gameFieldOk(1) || gameFits(ac, 0);               // tied to Shobdon: nothing that needs more runway than there is
}
int gameBase(int ac)
{
    const char *c = aircraft[ac].base;
    for (int i = 0; c && i < numAirfields; i++) if (!strncmp(airfields[i].code, c, 4) && gameFits(ac, i)) return i;
    for (int i = 0; i < numAirfields; i++) if (gameFits(ac, i)) return i;
    return 0;
}

int gameAutoEnd(void)
{
    const Airfield *a = &airfields[setup.field];
    const Weather *w = &weathers[setup.wx];
    const Aircraft *ac = &aircraft[setup.ac];
    int best = 1;
    float bs = -1e9f;
    for (int i = 0; i < a->nrw * 2; i++) {
        const Runway *r = &a->rw[i / 2];
        float dx = r->bx - r->ax, dz = r->bz - r->az, L = fSqrt(dx * dx + dz * dz), s = 0;
        if (w->windFrom >= 0) {
            float h = runwayHeading(r) + ((i & 1) ? 3.14159265f : 0);
            s = fCos(h - w->windFrom / DEG) * w->windKt * 12;
        }
        s += L * 0.25f * (ac->glider ? 0.1f : 1);
        if (r->grass != ac->glider) s -= ac->glider ? 60 : 350;     // gliders like grass, others prefer tarmac
        if (ac->runway && (r->grass || L < ac->runway)) s -= 5000;
        if (i & 1) s += 8;
        if (s > bs) bs = s, best = i;
    }
    return best;
}

static void runwayEnd(int end, float *x, float *z, float *hdg, float *len, float *ux, float *uz)
{
    const Runway *r = &airfields[setup.field].rw[end >> 1];
    bool hi = end & 1;
    float ax = hi ? r->bx : r->ax, az = hi ? r->bz : r->az, bx = hi ? r->ax : r->bx, bz = hi ? r->az : r->bz;
    float dx = bx - ax, dz = bz - az, L = fSqrt(dx * dx + dz * dz);
    *x = ax; *z = az; *len = L; *ux = dx / L; *uz = dz / L;
    *hdg = fAtan2(dx, -dz);
    if (*hdg < 0) *hdg += 6.2831853f;
}

const Airfield *nearField;              // refreshed once per frame
float nearDist;
static void surfaceUnder(bool first)
{
    if (!first && fl.agl > 60) return;                      // high up: once per frame is plenty
    float x = (float)fl.x, z = (float)fl.z;
    vec3 n;
    if (first) nearField = nearestAirfield(x, z, &nearDist);
    fl.groundY = groundHeight(x, z, &n);
    fl.groundN = (fvec){n.x, n.y, n.z};
    fl.surface = SURF_GRASS;
    const Airfield *a = nearField;
    if (nearDist < 2500 && fl.agl < 120) {
        int r = runwayAt(a, x, z, 3);
        if (r >= 0) {
            fl.groundY = planeY(a, x, z);
            float k = 1 - 0.5f * (a->p1 * a->p1 + a->p2 * a->p2);
            fl.groundN = (fvec){-a->p1 * k, k, -a->p2 * k};
            if (!a->rw[r].grass) fl.surface = SURF_RUNWAY;
        }
    }
}
void gameFly(int vb)
{
    for (int i = 0; i < vb * 2 && !fl.crash; i++) { surfaceUnder(i == 0); flightStep(&fl, &ct, 1.0f / 120); }
}

// The height of the sun over Shobdon.  The clock is taken to show British time, with summer time from the last Sunday in March to the last in October.
int gameSkyNow(void)
{
    time_t t = time(NULL);
    const struct tm *c = localtime(&t);
    int sunday = c->tm_mday - c->tm_wday;                   // the date of the last one
    bool summer = c->tm_mon > 2 && c->tm_mon < 9 ? true : c->tm_mon == 2 ? sunday >= 25 : c->tm_mon == 9 && sunday < 25;
    float year = (c->tm_yday - 81) * (6.2831853f / 365), late = (9.87f * fSin(2 * year) - 7.53f * fCos(year) - 1.5f * fSin(year)) / 60 - 2.88f / 15;      // the sun against the clock, hours
    float decl = 0.4091f * fSin(year), hour = (c->tm_hour - summer + c->tm_min / 60.0f + late - 12) * (3.1415927f / 12);
    float up = 0.7906f * fSin(decl) + 0.6123f * fCos(decl) * fCos(hour);        // the sine of its height; 52.24 degrees north
    return up > 0.1045f ? 1 : up < -0.1045f ? 3 : hour < 0 ? 0 : 2;     // six degrees up or down: the sun is low, or has just set
}

// Somewhere from which the runway can be reached without an engine: well within its glide, with no hill in the way.
static void glideFrom(const Airfield *a, const Aircraft *ac, float *x, float *y, float *z, float *h)
{
    float high = ac->jets ? 1300 : 600, d = high * glideRatio(ac) * 0.4f;
    if (!lot) lot = (u32)time(NULL) * 2654435761u | 1;
    u32 r = lot;                                            // the same place while the player looks through the flight plan, or tries again from the pause menu
    for (int i = 0; i < 16; i++) {
        r = r * 1664525u + 1013904223u;
        float b = (r >> 16) * (6.2831853f / 65536), sn = fSin(b), cs = fCos(b);
        *x = a->x + sn * d; *y = a->p0 + high; *z = a->z - cs * d;
        *h = b + 3.1415927f + ((r >> 8 & 255) - 128) * 0.007f;      // more or less towards it
        bool clear = fabsf(*x) < WORLD_HALF - 3000 && fabsf(*z) < WORLD_HALF - 3000;
        for (int k = 1; k <= 8 && clear; k++) clear = groundHeight(a->x + sn * d * k / 8, a->z - cs * d * k / 8, NULL) + 90 < a->p0 + high * (0.6f + 0.05f * k);
        if (clear) return;
    }
}

static void failStart(void)                                 // when, if at all
{
    failT = 0;
    if (setup.mission == M_ENGINE) failT = 4;
    else if (optFail && !mpOn && !combatOn() && !raceOn() && setup.mission != M_FINAL && !fl.ac->glider) failT = 30 + chance() * 870;
}

static void engineFails(void)
{
    fl.dead = true;
    failT = 0;
    audioPlay(SND_THUD, 100);
    gameSay(fl.ac->jets > 1 || fl.ac->propX > 0 ? "The engines have stopped!" : "The engine has stopped!", 3, 3);
    trafficMayday();
}

void gameStart(void)
{
    if (!gameAcOk(setup.ac) && combatOn()) setup.ac = AC_SPITFIRE;
    const Aircraft *ac = &aircraft[setup.ac];
    const Airfield *a = &airfields[setup.field];
    float x, z, h, L, ux, uz;
    if (setup.end >= a->nrw * 2) setup.end = 1;
    runwayEnd(setup.end, &x, &z, &h, &L, &ux, &uz);
    // a solid cloud layer must leave room for the mission
    float along, across;                                    // flying together: not all in the same place
    bool turn;
    weatherInit(setup.wx, h, setup.mission == M_TOUR || setup.mission == M_PHOTO ? 660 : combatOn() ? 1500 : setup.mission == M_ENGINE ? ac->jets ? 1500 : 800 : 0);
    mpPlace(&along, &across, &turn);
    memset(&ct, 0, sizeof ct);
    memset(&result, 0, sizeof result);
    ct.gearDown = true;
    ct.wet = wx.w->rain;
    ct.assist = setup.assist;
    ct.fight = combatOn() || raceOn();                      // (steep turns)
    gates = NULL; ngates = 0; gate = 0;
    g_started = g_over = goalDone = scoredTouch = tdRunway = false;
    g_time = stopT = crashT = maxAlt = prevSide = 0;
    bounces = missed = 0;
    msgT = toastT = 0;
    field0 = airfields[0].p0;
    if (setup.mission == M_FINAL) {
        float d = ac->glider ? 1500 : ac->jets ? 6500 : 3000, hgt = ac->glider ? 170 : ac->jets ? 365 : 175, v = ac->vapp * 1.08f;
        flightInit(&fl, ac, x - ux * d, planeY(a, x, z) + hgt, z - uz * d, h, v, false);
        fl.v.x += wx.vx; fl.v.z += wx.vz;
        fl.v.y = ac->glider ? -0.8f : -2.0f;
        ct.throttle = ac->glider ? 0 : ac->jets ? 0.25f : 0.38f;
        fl.rpm = ac->jets ? ac->rpmIdle + (ac->rpmMax - ac->rpmIdle) * 0.25f : ac->rpmMax * 0.7f;
        ct.flaps = ac->jets ? ac->flapSteps : ac->flapSteps ? 1 : 0;
        fl.flapPos = ac->flapSteps ? (float)ct.flaps / ac->flapSteps : 0;
        if (!setup.assist) flightTrimFor(&fl, v);
        g_started = true;
        gameSay("You are in the air and lined up to land.", 4, 2);
    } else if (setup.mission == M_ENGINE) {
        float y, v = glideSpeed(ac) * 1.1f;
        if (v < ac->vapp * 1.1f) v = ac->vapp * 1.1f;
        glideFrom(a, ac, &x, &y, &z, &h);
        flightInit(&fl, ac, x, y, z, h, v, false);
        fl.v.x += wx.vx; fl.v.z += wx.vz;
        ct.throttle = 0.6f;
        fl.rpm = ac->rpmIdle + (ac->rpmMax - ac->rpmIdle) * (ac->jets ? 0.6f : 0.8f);
        if (ac->retract) ct.gearDown = false, fl.gearPos = 0;
        if (!setup.assist) flightTrimFor(&fl, v);
        g_started = true;
    } else if (combatOn()) {                                // on patrol above the airfield, wheels up
        float cx = a->x, cz = a->z, high = ac->glider ? 1500 : 820, g;
        if (setup.mission == M_ESCORT) {                    // twelve miles out, behind and above the Dakota
            float far = 22000 * combatPace(ac);             // (it flies slower for a slow aircraft: about five minutes for everybody)
            cx -= ux * far; cz -= uz * far;
            high = 500;
        }
        g = groundHeight(cx, cz, NULL);
        if (g < a->p0) g = a->p0;
        combatPlace((fvec){cx + ux * 380 + uz * 70, g + 470, cz + uz * 380 - ux * 70}, h);
        if (turn) h += h < 3.1415927f ? 3.1415927f : -3.1415927f, ux = -ux, uz = -uz;       // the other side comes the other way
        cx += ux * along - uz * across; cz += uz * along + ux * across;
        float v = CLAMP(98, ac->vs1 * 1.35f, ac->vcruise * 1.1f);
        if (setup.mission == M_ESCORT && v > 84 && ac->vs1 < 62) v = 84;
        flightInit(&fl, ac, cx, g + high, cz, h, v, false);
        fl.v.x += wx.vx; fl.v.z += wx.vz;
        ct.throttle = 1;
        ct.gearDown = false;
        fl.gearPos = 0;
        if (!setup.assist) flightTrimFor(&fl, v);
        fl.rpm = ac->rpmMax * 0.9f;
        g_started = true;
        gameSay(mpOn ? "Here they come! Hold *A* to fire the guns." : setup.mission == M_DEFEND ? "Bombers are heading for the hangars. Hold *A* to fire." :
                setup.mission == M_SHIP ? "A giant airship ahead! Set its three gas cells on fire." :
                setup.mission == M_ESCORT ? "The Dakota ahead is on its way to Shobdon. Look after it!" : "Raiders are on their way. Hold *A* to fire.", 3, 0);
    } else {
        float in = ac->jets ? ac->len - ac->noseF + 5 : 12;     // the tail over the tarmac too
        in += CLAMP(along, 0, L * 0.4f);
        flightInit(&fl, ac, x + ux * in, planeY(a, x + ux * in, z + uz * in), z + uz * in, h, 0, true);
        ct.brake = !ac->glider;
        if (ac->jets && ac->flapSteps) { ct.flaps = (ac->flapSteps + 1) / 2; fl.flapPos = (float)ct.flaps / ac->flapSteps; }        // set for take-off
        if (!setup.assist) flightTrimFor(&fl, ac->vapp * (ac->glider ? 1 : 1.2f));      // for the climb
        if (ac->glider) {
            fl.winch = true;
            float far = L + 120;
            fl.winchPos = (fvec){x + ux * far, planeY(a, x, z) + 0.5f, z + uz * far};
            if (!optTips) gameSay(setup.invert ? "Winch launch: hold *Up* to climb." : "Winch launch: hold *Down* to climb.", 5, 0);
        } else if (!optTips) gameSay("Brakes on. Hold *A* for power.", 5, 0);
    }
    surfaceUnder(true);
    startAlt = (float)fl.y;
    if (setup.mission == M_CIRCUIT) gates = circuit, ngates = sizeof circuit / sizeof *circuit;
    if (setup.mission == M_TOUR) gates = tour, ngates = sizeof tour / sizeof *tour;
    if (raceOn()) gates = raceCourse, ngates = RACE_TURNS;
    combatStart();
    photoStart();
    coachStart();
    failStart();
}

void gameContinue(void)
{
    g_over = g_started = scoredTouch = tdRunway = false;
    g_time = stopT = msgT = toastT = 0;
    bounces = 0;
    ct.brake = true;
    ct.throttle = 0;
    coachStart();
    if (fl.dead) { fl.dead = false; gameSay("The engine has been mended. Off you go again!", 5, 2); }
    failStart();
}

static const char *crashText(int c)
{
    static const char *const t[] = {"", "Hit the ground too hard", "Wing tip caught the ground", "Nose struck the ground",
                                    "Flew into the ground", "Ditched", "Hit an obstacle", "Airframe overstressed", "Shot down", "Hit another aircraft"};
    return t[c];
}

static int touchPoints(const Result *r)                     // the landing itself, out of 100
{
    if (!tdRunway) return fl.dead ? CLAMP(60 - r->sinkFpm / 16, 40, 60) : CLAMP(30 - r->sinkFpm / 20, 5, 30);      // (without an engine a field is as good a place as any)
    return CLAMP(50 - (r->sinkFpm - 90) / 8, 0, 50)         // smoothness
         + CLAMP(30 - r->offCentre * 4, 0, 30)              // centreline
         + (tdDist > 0 && tdDist < TOUCH_ZONE ? 20 : 8);    // touchdown zone
}

static void judge(bool landed)
{
    Result *r = &result;
    r->stars = 0;
    r->landed = landed;
    r->seconds = (int)g_time;
    r->gates = gate - missed;
    r->hoops = ngates;
    r->bounces = bounces;
    r->gearUp = fl.ac->retract && fl.gearPos < 0.9f;
    r->onRunway = tdRunway;
    r->sinkFpm = (int)(tdSink * 196.85f);
    r->offCentre = (int)(tdOff + 0.5f);
    r->fromThreshold = (int)tdDist;
    lot = 0;
    int p = touchPoints(r) - bounces * 6;
    bool first = landed && fl.onGround && logLanding(tdRunway ? nearField : NULL, CLAMP(p, 0, r->gearUp ? 39 : 100));      // (a fight can be won in the air)
    r->stamp = first ? nearField : NULL;
    if ((r->fight = combatOn())) {
        r->points = combatPoints();
        int k = setup.mission == M_RAIDS ? 40 : 1;          // 1000, 2200 and 3200 points
        r->stars = r->points >= 80 * k ? 3 : r->points >= 55 * k ? 2 : r->points >= 25 * k ? 1 : 0;
        r->line = !landed ? crashText(fl.crash) : fight.lost ? (setup.mission == M_ESCORT ? "The Dakota was lost" : "The hangars are gone") :
                  !fight.won ? "Back on the ground" : setup.mission == M_DEFEND ? "Shobdon is safe!" : setup.mission == M_ESCORT ? "The Dakota is home!" : setup.mission == M_SHIP ? "The airship is down!" : "All raiders shot down!";
        return;
    }
    if (!landed) { r->line = crashText(fl.crash); return; }
    if ((r->race = raceOn() && raceDone())) {
        static const char *const line[RACE_FIELD] = {"You won the King's Cup!", "Second place", "Third place", "Fourth place", "Fifth place", "Last, but home"};
        int n = raceRank();
        r->line = line[n - 1];
        r->stars = n == 1 ? 3 : n < 4 ? 2 : 1;
        return;
    }
    if (photoOn()) {
        int n = 0;
        p = 0;
        for (int i = 0; i < NUM_SIGHT; i++) p += r->shot[i], n += r->shot[i] > 0;
        r->points = p;
        r->stars = p >= 80 ? 3 : p >= 40 ? 2 : p > 0 ? 1 : 0;
        r->line = photoCount() == NUM_SIGHT ? "The album is full!" : n > 1 ? "Home with the pictures" : n ? "Home with a picture" : "No pictures this time";
        return;
    }
    if (ngates) p = p / 2 + 50 * r->gates / ngates;
    if (setup.mission == M_SOAR) p = p / 2 + (goalDone ? 50 : (int)CLAMP((maxAlt - startAlt) * 0.055f, 0, 45));
    p = CLAMP(p, 0, r->gearUp ? 39 : 100);
    r->points = p;
    r->stars = p >= 85 ? 3 : p >= 65 ? 2 : p >= 40 ? 1 : 0;
    r->line = r->gearUp ? "Landed with the gear up" : !tdRunway && fl.dead ? "Safely down in a field" : !tdRunway ? "Down safely, but off the runway" : p >= 85 ? "A beautiful landing!" : p >= 65 ? "Nice landing" : p >= 40 ? "Safely down" : "Down in one piece";
}

static void finish(bool landed)
{
    g_over = true;
    judge(landed);
    result.best = !mpOn && medalWon(result.stars);
}

// Flying together nobody waits for anybody: after a landing or a crash we simply go on.
static void over(bool landed)
{
    finish(landed);
    if (!mpOn || mpGame.phase == MP_OVER) return;
    g_over = false;
    if (!landed) { mpAgain(); return; }
    char b[80];
    if (combatOn()) { fight.hurt = 0; snprintf(b, sizeof b, "Patched up and rearmed. Off you go again!"); }
    else { snprintf(b, sizeof b, "%s: %d out of 100", result.line, result.points); mpLanded(nearField, result.points); }
    if (fl.ac->glider) mpAgain();                           // back on the cable
    if (result.stamp) snprintf(b + strlen(b), sizeof b - strlen(b), ". Your first landing here!");
    if (landed) saveSoon();
    gameContinue();
    gameSay(b, 5, 2);
}

static void touchdown(void)
{
    float x = (float)fl.x, z = (float)fl.z;
    const Airfield *a = nearestAirfield(x, z, NULL);
    int r = runwayAt(a, x, z, 6);
    float sink = fl.touchSink > 0 ? fl.touchSink : 0;
    if (scoredTouch) { if (sink > 0.5f) bounces++; if (sink > tdSink) tdSink = sink; return; }
    scoredTouch = true;
    tdSink = sink;
    tdRunway = r >= 0;
    if (r >= 0) {
        const Runway *w = &a->rw[r];
        float dx = w->bx - w->ax, dz = w->bz - w->az, L = fSqrt(dx * dx + dz * dz);
        dx /= L; dz /= L;
        float t = (x - w->ax) * dx + (z - w->az) * dz, s = (x - w->ax) * dz - (z - w->az) * dx;
        tdOff = fabsf(s);
        tdDist = fl.v.x * dx + fl.v.z * dz > 0 ? t : L - t;
    }
}

static void checkGates(void)
{
    if (!gates) return;
    for (int i = gate; i < ngates && i < gate + (raceOn() ? 1 : 2); i++) {      // flying on through the next hoop counts the first as missed; in a race there is no way round it
        const Gate *g = &gates[i];
        float dx = (float)fl.x - g->x, dz = (float)fl.z - g->z, dy = (float)fl.y - (field0 + g->ft * 0.3048f);
        float R = setup.mission == M_TOUR ? 260 : raceOn() ? 200 : 130;
        if (dx * dx + dz * dz + dy * dy * 0.6f >= R * R) continue;
        missed += i - gate;
        gate = i + 1;
        audioPlay(SND_CHIME, 90);
        if (raceOn()) { racePassed(i); return; }
        if (setup.mission == M_CIRCUIT) trafficHoop(gate);
        char b[80];
        if (gate < ngates) snprintf(b, sizeof b, "%s. Next: %s.", g->name, gates[gate].name);
        else snprintf(b, sizeof b, "Last hoop! Now land at Shobdon.");
        gameSay(b, 3, 2);
        return;
    }
}

bool gameGate(int i, float *x, float *y, float *z, const char **name)
{
    i += gate;
    if (!gates || i >= ngates) return false;
    *x = gates[i].x; *y = field0 + gates[i].ft * 0.3048f; *z = gates[i].z; *name = gates[i].name;
    return true;
}

float gameHoopSize(void) { return setup.mission == M_TOUR || raceOn() ? 90 : 60; }
void gameDrawGates(void)
{
    if (!gates) return;
    for (int i = gate; i < ngates && i < gate + 2; i++) {
        const Gate *g = &gates[i];
        float dx = g->x - (float)fl.x, dz = g->z - (float)fl.z;
        if (dx * dx + dz * dz > 12000.0f * 12000.0f) continue;
        float h = i == gate ? fAtan2(dx, -dz) : fAtan2(g->x - gates[i - 1].x, -(g->z - gates[i - 1].z));
        gateDraw(g->x, field0 + g->ft * 0.3048f, g->z, h, gameHoopSize(), i == gate);
    }
}

static bool trigger, enough;
void gameTrigger(bool on) { trigger = on; }
void gameSkip(void) { enough = true; }

// Shot down: the aircraft rolls over and goes down without us, while the pilot jumps, falls and opens the parachute.
static void shotDown(float dt, int vb)
{
    float was = fight.dying;
    fight.dying += dt;
    if (!fight.wreck) {
        ct.pitch = -1; ct.roll = 0.5f; ct.yaw = 0; ct.throttle = 0; ct.assist = 0; ct.fight = false;
        gameFly(vb);
        if (fl.crash || fl.agl < 2) {
            fl.crash = CRASH_NONE;
            combatWreck(fl.v);
            fl.v = (fvec){0, 0, 0}; fl.ias = 14; fl.fuel = 0;       // from here on only the wind is heard
        }
    }
    combatStep(dt, vb, false);
    if (!bailStage()) {
        if (was < 1.0f && (fight.dying >= 1.0f || (fl.agl < 160 && fight.dying > 0.35f) || fight.wreck)) {
            bailJump((fvec){(float)fl.x, (float)fl.y, (float)fl.z}, fl.v, fl.up.y > 0 ? fl.up : (fvec){0, 1, 0}, 1.7f, true);
            enough = false;
        }
        return;
    }
    static int stage;
    if (stage == 1 && bailStage() == 2) gameSay("Your parachute is open. You will be home in time for tea.", 5, 2);
    stage = bailStage();
    if (fight.dying > 13 || stage == 3 || (enough && fight.dying > 2.5f)) { fl.crash = CRASH_SHOT; crashT = 9; audioStop(); }
}

void gameStep(int vb)
{
    if (vb < 1) vb = 1;
    if (vb > 5) vb = 5;
    float dt = vb / 60.0f;
    if (toastT > 0) toastT -= dt;
    else if (msgT > 0) msgT -= dt;
    if (fl.crash) {
        crashT += dt;
        combatStep(dt, vb, false);
        if (crashT < 1) enough = false;                     // (a press after that skips the rest)
        if ((crashT > (fight.wreck == WRECK_FIRE ? 4.5f : 2.5f) || enough) && !g_over) over(false);
        return;
    }
    g_time += dt;
    weatherStep(&fl, dt);
    if (fight.dying > 0) { shotDown(dt, vb); return; }
    if (raceOn() && raceStep(dt)) { over(true); return; }
    Flight was = fl;
    gameFly(vb);
    if (raceHeld()) { was.rpm = fl.rpm; fl = was; }         // no brakes would hold it against full power: chocks do
    float x = (float)fl.x, z = (float)fl.z;
    if (fl.agl < 45 && !fl.crash && obstacleHit(x, (float)fl.y, z, fl.ac->span * 0.22f)) fl.crash = CRASH_OBSTACLE;
    if (fl.agl < 90 && !fl.crash && sightHit(x, (float)fl.y, z)) fl.crash = CRASH_OBSTACLE;
    trafficStep(dt);
    photoStep(dt);
    combatStep(dt, vb, trigger);
    if (fight.won && fight.left <= 0 && !fl.crash && !g_over) { over(true); return; }
    if (fl.crash) {
        audioStop();
        audioPlay(SND_CRASH, 127);
        toastT = 0;
        gameSay(crashText(fl.crash), 6, 3);
        if (fl.crash == CRASH_OBSTACLE || fl.agl < 8) combatWreck(was.v);
        if (mpOn && combatOn()) mpDown(netMe, MP_NONE); else if (mpOn) mpCrashed();
        return;
    }
    if (!g_started && fl.agl > 6) { g_started = true; scoredTouch = false; }
    if (g_started && !fl.onGround) {
        logFly(dt);
        if (failT > 0 && (setup.mission == M_ENGINE || (optFail && fl.agl > 120)) && (failT -= dt) <= 0) engineFails();
    }
    if (fl.y > maxAlt) maxAlt = (float)fl.y;
    if (fl.touched) {
        fl.touched = false;
        if (g_started) {
            touchdown();
            if (fl.touchSink > 0.25f) audioPlay(SND_CHIRP, fl.surface == SURF_RUNWAY ? 90 : 35);
        }
    }
    if (scoredTouch && fl.agl > 15) { scoredTouch = false; bounces = 0; }   // went around: judge the next one
    checkGates();
    if (setup.mission == M_SOAR && !goalDone && (float)fl.y - startAlt > 762) {
        goalDone = true;
        audioPlay(SND_CHIME, 100);
        gameSay("2500 ft gained! Now glide back and land.", 6, 2);
    }
    static bool wasWinch;
    if (wasWinch && !fl.winch && g_started) gameSay("Cable away. You are gliding.", 3, 2);
    wasWinch = fl.winch;
    float gs = fSqrt(fl.v.x * fl.v.x + fl.v.z * fl.v.z);
    stopT = g_started && fl.onGround && gs < 1.2f ? stopT + dt : 0;
    if (stopT > 1.0f && !g_over) { over(true); audioPlay(SND_CHIME, 100); }
    const float lim = WORLD_HALF - 1500, hard = WORLD_HALF - 200;       // edge of the scenery
    if (fabsf(x) > lim || fabsf(z) > lim) gameSay("Edge of the map. Turn back.", 1, 3);
    fl.x = CLAMP(fl.x, -hard, hard); fl.z = CLAMP(fl.z, -hard, hard);
}
