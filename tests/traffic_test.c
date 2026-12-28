// The other aircraft, without a console: half an hour at every airfield, and then a player who travels from one to the next.
//     cc -O2 -Itests/host -o build/traffic_test tests/traffic_test.c source/aircraft_data.c source/flight.itcm.arm.c -lm && build/traffic_test [-v]
#include <math.h>
#include <stdlib.h>
#include "../source/traffic.c"

// ---------------------------------------------------------------- what the rest of the game would do
volatile u32 hardware;
Camera cam;
int polyCount;
u16 objTint;
const SkyDef *sky;
WeatherState wx;
Setup setup;
Flight fl;
bool g_started = true, mpOn;
Airfield *airfields;
int numAirfields;
static Struct *structs;
const Airfield *nearField;
float nearDist;
volatile u32 g_vblanks;
const Gate circuit[NUM_CIRCUIT] = {{-1500, 160, 420, ""}, {-2180, 1500, 850, ""}, {-1200, 3165, 1000, ""}, {1500, 2830, 1000, ""}, {2560, 1300, 750, ""}, {1750, -215, 330, ""}};     // as in game.c
u16 mulColour(u16 a, u16 b) { return a + b; }
void *combatRoom(void) { return NULL; }
void raceStart(void) {}
void raceDraw(void) {}
bool raceBlip(int i, float *x, float *z, float *h, const char **n) { return false; }
bool combatFriend(float *x, float *z, float *h) { return false; }
bool coachFinal(int *e, float *d) { return false; }
void audioPlayAt(int a, int b, int c, int d) {}
void foeDraw(int m, float x, float y, float z, fvec r, fvec u, fvec f, bool p, int a) {}
void shipDraw(int s, int ac, bool up, float x, float y, float z, fvec r, fvec u, fvec f, bool p, float g) {}
bool craftHold(int s, int ac) { return true; }
void craftDrop(void) {}
bool worldErrand(void (*f)(void)) { f(); return true; }
bool cloudNear(float x, float z, float *cx, float *cz, float *s) { return false; }
float runwayHeading(const Runway *r) { float h = fAtan2(r->bx - r->ax, -(r->bz - r->az)); return h < 0 ? h + 6.2831853f : h; }
static float lengthOf(const Runway *r) { return hypotf(r->bx - r->ax, r->bz - r->az); }
bool gameLong(int ac, const Runway *r) { return !aircraft[ac].runway || (!r->grass && lengthOf(r) >= aircraft[ac].runway); }
bool gameFits(int ac, int f) { for (int i = 0; i < airfields[f].nrw; i++) if (gameLong(ac, &airfields[f].rw[i])) return true; return false; }
int coachRunway(const Airfield *a)
{
    int best = 0;
    float bs = -1e9f;
    for (int e = 0; e < a->nrw * 2; e++) {
        float L = lengthOf(&a->rw[e >> 1]), h = runwayHeading(&a->rw[e >> 1]) + (e & 1 ? 3.1415927f : 0), s = L * 0.25f - (sinf(h) * wx.vx - cosf(h) * wx.vz) * 20 - (a->rw[e >> 1].grass ? 200 : 0);
        if (s > bs) bs = s, best = e;
    }
    return best;
}
int airfieldHangars(const Airfield *a, fvec *at, int max)
{
    int big = 0;
    for (int i = 0; i < a->nst; i++) {
        const Struct *s = &structs[a->first + i];
        if (s->kind == 1 && s->hl * s->hw > big) big = s->hl * s->hw, *at = (fvec){a->x + s->x / 32.0f, 0, a->z + s->z / 32.0f};
    }
    return big > 0;
}

static s16 *post;                                           // the terrain every 128 m
#define POSTS 1281
static void *whole(const char *name, size_t *n)
{
    FILE *f = fopen(name, "rb");
    if (!f) { printf("%s is missing\n", name); exit(2); }
    fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    void *p = malloc(*n);
    if (fread(p, 1, *n, f) != *n) exit(2);
    fclose(f);
    return p;
}
static void load(void)
{
    size_t n;
    u8 *d = whole("nitrofs/airfields.bin", &n);
    numAirfields = ((u16 *)d)[0];
    airfields = (Airfield *)(d + 4);
    structs = (Struct *)(airfields + numAirfields);
    FILE *f = fopen("nitrofs/world.bin", "rb");
    u32 hdr[6], ofs[REGIONS * REGIONS + 1];
    if (!f || fread(hdr, 4, 6, f) != 6 || fseek(f, hdr[5], SEEK_SET) || fread(ofs, 4, REGIONS * REGIONS + 1, f) != REGIONS * REGIONS + 1) exit(2);
    post = malloc(POSTS * POSTS * 2);
    for (int r = 0; r < REGIONS * REGIONS; r++) for (int c = 0; c < 64; c++) {
        s16 h[25];
        if (fseek(f, ofs[r] + c * 80, SEEK_SET) || fread(h, 2, 25, f) != 25) exit(2);
        for (int k = 0; k < 25; k++) post[((r / REGIONS * 8 + c / 8) * 4 + k / 5) * POSTS + (r % REGIONS * 8 + c % 8) * 4 + k % 5] = h[k];
    }
    fclose(f);
}
float groundHeight(float x, float z, vec3 *n)
{
    x = CLAMP((x + WORLD_HALF) / 128, 0, POSTS - 1.01f); z = CLAMP((z + WORLD_HALF) / 128, 0, POSTS - 1.01f);
    int i = (int)x, j = (int)z;
    const s16 *p = &post[j * POSTS + i];
    x -= i; z -= j;
    return ((p[0] * (1 - x) + p[1] * x) * (1 - z) + (p[POSTS] * (1 - x) + p[POSTS + 1] * x) * z) / 32;
}

// ---------------------------------------------------------------- the checks
static int fails, verbose;
#define CHECK(c, ...) do { if (!(c) && fails++ < 40) { printf("   FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static struct { int land, touch, off, over, trips, calls, met; float low, nearest; } n;
static const char *const doing[] = {"hold", "line up", "roll", "climb", "cruise", "circuit", "final", "down", "vacate", "taxi"};

static void player(float x, float y, float z) { fl.x = x; fl.y = y; fl.z = z; fl.agl = y - groundHeight(x, z, NULL); fl.onGround = fl.agl < 2; nearField = airfields; nearDist = 1e9f;
    for (int i = 0; i < numAirfields; i++) { float d = hypotf(airfields[i].x - x, airfields[i].z - z); if (d < nearDist) nearDist = d, nearField = &airfields[i]; } }

static void run(const char *name, float secs, float vx, float vz)
{
    static u8 was[NPILOT];
    static bool on[NPILOT];
    static float since[NPILOT];
    static bool told[NPILOT];                               // one complaint for each phase is enough
    memset(&n, 0, sizeof n);
    n.low = n.nearest = 1e9f;
    trafficStart();
    for (int i = 0; i < NPILOT; i++) on[i] = pilot[i].p.on, was[i] = pilot[i].phase, since[i] = 0;
    int nqWas = 0;
    for (int k = 0; k < secs * 60; k++) {
        g_vblanks++;
        if (vx || vz) player((float)fl.x + vx / 60, (float)fl.y, (float)fl.z + vz / 60);
        trafficStep(1 / 60.0f);
        if (nq > nqWas) { n.calls++; if (verbose > 1) printf("      %5.0f  %s\n", k / 60.0f, queue[nq - 1]); }
        nqWas = nq;
        CHECK(!fl.crash, "%s: hit the player", name);
        fl.crash = 0;
        for (int i = 0; i < NPILOT; i++) {
            const Pilot *q = &pilot[i];
            const Plane *p = &q->p;
            if (p->on && !on[i]) {
                n.trips++;
                CHECK(away(p->x, p->z) > 2400, "%s: %s turns up %.0f m away", name, p->name, away(p->x, p->z));
            }
            if (!p->on && on[i]) CHECK(away(p->x, p->z) > 7000, "%s: %s vanishes %.0f m away", name, p->name, away(p->x, p->z));
            if (p->on && on[i] && q->phase != was[i]) {
                float t, c;
                along(&q->s, p->x, p->z, &t, &c);
                if (verbose > 2) printf("      %5.0f  %s: %s -> %s after %.0f s at %s, t %.0f c %.0f y %.0f v %.0f\n", k / 60.0f, p->name, doing[was[i]], doing[q->phase], since[i], q->s.a->name, t, c, q->y - q->s.a->p0, q->v);
                if (q->phase == DOWN) {
                    n.land++;
                    CHECK(fabsf(c) < 4 && t > 0 && t < fmaxf(big(p) ? 950 : 420, q->s.len * 0.33f) && t < q->s.len * 0.75f, "%s: %s touches down at %.0f, %.1f of %s", name, p->name, t, c, q->s.a->name);
                    CHECK(q->vs > -1.6f, "%s: %s comes down at %.1f m/s", name, p->name, q->vs);
                }
                if (q->phase == ROLL && was[i] == DOWN) n.touch++;
                if (was[i] == ROLL) { n.off++; CHECK(t < q->s.len + 5, "%s: %s needs %.0f of %.0f m at %s", name, p->name, t, q->s.len, q->s.a->name); }
                if (was[i] == FINAL && q->phase == CIRCUIT) n.over++;
                if (q->phase == VACATE) CHECK(t < q->s.len, "%s: %s rolls out to %.0f of %.0f m at %s", name, p->name, t, q->s.len, q->s.a->name);
                since[i] = 0; told[i] = false;
            }
            on[i] = p->on; was[i] = q->phase;
            if (!p->on) { since[i] = 0; continue; }
            since[i] += 1 / 60.0f;
            CHECK(since[i] < (q->phase == CRUISE ? 2500 : 900), "%s: %s, %s for %.0f s at %s", name, p->name, doing[q->phase], since[i], q->s.a->name);
            if (since[i] > 900 && q->phase != CRUISE) since[i] = 0;
            float t, c;
            along(&q->s, p->x, p->z, &t, &c);
            bool field = t > -700 && t < q->s.len + 400 && fabsf(c) < 350;
            float above = p->y - groundHeight(p->x, p->z, NULL);
            if (!field && above < n.low) n.low = above;
            if (field || above > 8 || told[i]) goto fine;
            told[i] = true;
            CHECK(false, "%s: %s is %.0f m above the hills, %s for %s, t %.0f c %.0f", name, p->name, above, doing[q->phase], q->s.a->name, t, c);
            fine:
            for (int j = 0; j < i; j++) {
                const Plane *o = &pilot[j].p;
                if (!o->on) continue;
                float d = sqrtf((o->x - p->x) * (o->x - p->x) + (o->z - p->z) * (o->z - p->z) + (o->y - p->y) * (o->y - p->y));
                if (d < n.nearest) n.nearest = d;
static bool close[NPILOT][NPILOT];
                if (d < 9 && !close[i][j]) {
                    n.met++;
                    if (verbose) { float t2, c2; along(&q->s, o->x, o->z, &t2, &c2); printf("      %5.0f  %s (%s, t %.0f c %.0f v %.1f) and %s (%s, t %.0f c %.0f v %.1f) meet at %s, lane %.0f\n", k / 60.0f, p->name, doing[q->phase], t, c, q->v, o->name, doing[pilot[j].phase], t2, c2, pilot[j].v, q->s.a->name, q->s.lane); }
                }
                close[i][j] = d < (close[i][j] ? 40 : 9);
            }
        }
    }
    printf("%-18s %3d landings, %3d of them touch and go, %3d take-offs, %2d go round, %3d new flights, %3d calls; lowest over the hills %4.0f m, nearest to each other %5.0f m, %d meetings\n", name, n.land, n.touch, n.off, n.over, n.trips, n.calls, n.low, n.nearest, n.met);
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && argv[1][0] == '-' ? (int)strlen(argv[1]) - 1 : 0;
    const char *only = argc > 1 + (verbose > 0) ? argv[1 + (verbose > 0)] : NULL;      // part of a name; or 2/4 for the second quarter of everything
    int part = 0, parts = 1;
    if (only && sscanf(only, "%d/%d", &part, &parts) == 2) only = NULL, part--;
    static const SkyDef light[2] = {{.night = 0}, {.night = 2}};
    static const Weather fine = {.name = "", .windKt = 8, .thermal = 1}, grey = {.name = "", .windKt = 9, .vis = 8000, .base = 460};
    setup.ac = AC_CESSNA;
    fl.ac = &aircraft[AC_CESSNA];
    load();
    int land = 0;
    for (int k = 0; k < numAirfields * 3; k++) {            // watching from three kilometres away: on a fine day, under low cloud, at night
        const int f = k % numAirfields, when = k / numAirfields;
        const Airfield *a = &airfields[f];
        sky = &light[when == 2]; wx.w = when == 1 ? &grey : &fine; wx.base = wx.w->base; wx.vx = when == 1 ? -3 : 3.5f; wx.vz = when == 1 ? -3.5f : 1;
        if (!only && !verbose && when && f == 0) printf(when == 1 ? "Low cloud\n" : "Night\n");
        if (f % parts != part || (only && !strstr(a->name, only))) continue;
        setup.field = f; setup.end = coachRunway(a);
        player(a->x + 2100, a->p0 + 1500, a->z - 2100);
        run(a->name, 1800, 0, 0);
        land += n.land;
        CHECK(when || (n.land >= 5 && n.off >= 4), "%s: nothing much happens", a->name);
    }
    sky = &light[0]; wx.w = &fine; wx.base = 0; wx.vx = 3.5f; wx.vz = 1;
    if (!only) for (int k = 0; k < 8; k++) {                // on the way somewhere, at 55 m/s
        static const u8 from[8] = {0, 0, 0, 8, 1, 10, 3, 15}, to[8] = {1, 8, 10, 12, 26, 0, 23, 25};
        if (k % parts != part) continue;
        const Airfield *a = &airfields[from[k]], *b = &airfields[to[k]];
        float d = hypotf(b->x - a->x, b->z - a->z);
        char name[48];
        setup.field = from[k]; setup.end = coachRunway(a);
        player(a->x, 900, a->z);
        snprintf(name, sizeof name, "%.8s-%.8s", a->name, b->name);
        run(name, d / 55, (b->x - a->x) / d * 55, (b->z - a->z) / d * 55);
    }
    printf("%d landings, %d failures\n", land, fails);
    return fails > 0;
}
