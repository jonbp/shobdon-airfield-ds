// Real landmarks, and the Sightseeing mission: find them and photograph them.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "photo.h"
#include "save.h"
#include "textures.h"
#include "world.h"

// Positions from published coordinates (castles, cathedrals, dam) and from the summits on the map, in metres from Shobdon.
typedef struct { const char *name, *fact; s32 x, z; s16 heading, top, close, solid, wide, clear; s8 model; } Sight;     // model < 0: the hill itself.  close: a perfect picture from here
static const Sight sight[NUM_SIGHT] = {
    {"Croft Castle", "The Croft family gave it its name.", 4949, -4744, 10, 14, 600, 20, 60, 44, 16},
    {"Wigmore Castle", "Once the seat of the mighty Mortimers.", 804, -8490, 0, 16, 600, 12, 75, 44, 17},
    {"Berrington Hall", "Capability Brown laid out the park.", 10947, -3029, 70, 15, 600, 18, 70, 50, 18},
    {"Ludlow Castle", "A Norman fortress, begun around 1085.", 10777, -13990, 0, 24, 800, 9, 130, 82, 19},
    {"Stokesay Castle", "A fortified manor house, 700 years old.", 3395, -21028, 0, 20, 500, 10, 70, 46, 20},
    {"Titterstone Clee", "The white domes hide radar dishes.", 19034, -17434, 0, 22, 1500, 12, 70, 50, 21},
    {"Hereford Cathedral", "Home of the Mappa Mundi, drawn about 1300.", 11254, 20817, 0, 50, 900, 14, 110, 62, 22},
    {"Hay Bluff", "677 m, the edge of the Black Mountains.", -15108, 24296, 0, 4, 2500, 0, 1300, 0, -1},
    {"British Camp", "An Iron Age hill fort on the Malverns.", 36072, 20379, 0, 4, 2000, 0, 900, 0, -1},
    {"Worcestershire Beacon", "425 m, the top of the Malvern Hills.", 36955, 15212, 0, 4, 2300, 0, 1100, 0, -1},
    {"Worcester Cathedral", "King John is buried here.", 45009, 5885, 0, 62, 1000, 16, 140, 76, 23},
    {"Caban Coch Dam", "Its water flows all the way to Birmingham.", -47385, -2920, 0, 22, 1100, 0, 200, 110, 24},
};
u8 album[NUM_SIGHT];
static int want = -1;                                       // the place the arrow points to
static bool raised, blocked;                                // blocked: Y belongs to some other combination until it is let go
static float heldT;
static int before = -1;                                     // where the arrow pointed before the camera came up
static float flashT, factT;
static int fact = -1;
static fvec eyeDir;
static float zoom = 1;
static struct { int stars; const char *why; float d; } view;      // what a picture would be worth now
static float judgeT;

const char *sightName(int i) { return sight[i].name; }
int photoCount(void) { int n = 0; for (int i = 0; i < NUM_SIGHT; i++) n += album[i] > 0; return n; }

int sightClear(int x, int z, int size)                      // which landmark has its ground inside this square; -1 = none
{
    for (int i = 0; i < NUM_SIGHT; i++) {
        const Sight *s = &sight[i];
        if (s->clear && s->x + s->clear > x && s->x - s->clear < x + size && s->z + s->clear > z && s->z - s->clear < z + size) return i;
    }
    return -1;
}
bool sightCovers(int i, int x, int z)                       // the model stands here: leave out the map's own buildings and trees
{
    int dx = x - sight[i].x, dz = z - sight[i].z;
    return dx * dx + dz * dz < sight[i].clear * sight[i].clear;
}

static float groundOf(int i)
{
    static float y[NUM_SIGHT];
    static u32 when[NUM_SIGHT];
    if (!when[i] || g_vblanks - when[i] > 90) { y[i] = groundHeight(sight[i].x, sight[i].z, NULL); when[i] = g_vblanks | 1; }
    return y[i];
}
static float distTo(int i) { float dx = sight[i].x - (float)fl.x, dz = sight[i].z - (float)fl.z; return fSqrt(dx * dx + dz * dz); }

static int nearest(bool fresh)                              // fresh: not in the album yet
{
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < NUM_SIGHT; i++) {
        float d = distTo(i);
        if ((!fresh || !album[i]) && d < bd) bd = d, best = i;
    }
    return best;
}

void photoStart(void)
{
    raised = false;
    if (flashT > 0) setBrightness(1, 0);
    flashT = factT = 0;
    fact = -1;
    view.stars = 0; view.why = NULL;
    want = nearest(true);
}

bool photoWants(void) { return photoOn() && want >= 0 && distTo(want) < sight[want].close * 5.0f; }

bool photoTarget(Target *t)
{
    if (!photoOn() || want < 0) return false;
    t->on = true; t->hoop = t->field = false;
    t->x = sight[want].x; t->z = sight[want].z; t->y = groundOf(want) + sight[want].top;
    snprintf(t->name, sizeof t->name, "%s", sight[want].name);
    return true;
}

void photoNext(void)                                        // round by distance: the next one further out, then from the nearest again
{
    float d0 = want < 0 ? -1 : distTo(want), bd = 1e9f;
    int best = -1;
    coachStay();
    for (int i = 0; i < NUM_SIGHT; i++) {
        float d = distTo(i);
        if (i != want && d > d0 && d < bd) bd = d, best = i;
    }
    want = best >= 0 ? best : nearest(false);
    char b[48];
    snprintf(b, sizeof b, "Next: *%s*", sight[want].name);
    gameToast(b);
}

static void judge(void)
{
    const Sight *s = &sight[want];
    fvec p = {(float)fl.x, (float)fl.y, (float)fl.z}, q = {s->x, groundOf(want) + s->top * 0.6f, s->z};
    float dx = q.x - p.x, dy = q.y - p.y, dz = q.z - p.z, h = fSqrt(dx * dx + dz * dz), d = fSqrt(h * h + dy * dy);
    view.d = d;
    view.why = NULL;
    view.stars = d < s->close ? 3 : d < s->close * 2 ? 2 : d < s->close * 4 ? 1 : 0;
    if (!view.stars) { view.why = "Too far away. Fly closer."; return; }
    if (view.stars < 3) view.why = "Closer would be better.";
    for (int i = 1; i < 10; i++) {                          // is there a hill in the way?
        float k = i * 0.1f;
        if (groundHeight(p.x + dx * k, p.z + dz * k, NULL) > p.y + dy * k + 4) { view.stars = 0; view.why = "A hill is in the way. Climb a little."; return; }
    }
    if (wx.base && p.y > wx.base - 10) { view.stars = 0; view.why = "Nothing but cloud. Go lower."; return; }
    #define SPOILT(c, t) if (view.stars > 1 && (c)) { view.stars--; view.why = t; }
    SPOILT(-dy > h * 1.5f, "Too steep. Look from further to the side.");
    SPOILT(fabsf(flightBank(&fl)) > 0.55f, "Hold the wings level.");
    SPOILT(sky->night == 2, "The dark costs a star.");
    SPOILT(wx.w->vis && d > wx.w->vis * 0.35f, "The mist costs a star. Get closer.");
}

bool photoRaise(bool up, bool other, float dt)
{
    if (!up || !photoOn() || fl.onGround || fl.crash) {
        if (raised && before >= 0) want = before;           // no picture taken: carry on as before
        raised = blocked = false;
        heldT = 0;
        return false;
    }
    if (!raised) {
        if (other) blocked = true;
        if (blocked || (heldT += dt) < 0.17f) return false;
        int i = nearest(false);                             // whatever is closest, even if the arrow points elsewhere
        if (i < 0 || distTo(i) > sight[i].close * 6.0f) return false;
        before = want;
        want = i;
        raised = true;
        eyeDir = fl.fwd;
        judgeT = 0;
    }
    return true;
}

bool photoLens(void) { return raised; }

bool photoView(float dt, fvec *eye, fvec *look)
{
    if (!raised) { zoom = 1; return false; }
    const Sight *s = &sight[want];
    const Aircraft *a = fl.ac;
    fvec p = {(float)fl.x + fl.up.x * a->eyeU, (float)fl.y + fl.up.y * a->eyeU, (float)fl.z + fl.up.z * a->eyeU};
    fvec d = {s->x - p.x, groundOf(want) + s->top * 0.45f - p.y, s->z - p.z};
    float l = fSqrt(d.x * d.x + d.y * d.y + d.z * d.z) + 0.1f, k = CLAMP(dt * 8, 0, 1);
    eyeDir.x += (d.x / l - eyeDir.x) * k; eyeDir.y += (d.y / l - eyeDir.y) * k; eyeDir.z += (d.z / l - eyeDir.z) * k;
    float w = CLAMP(l * 0.75f / s->wide, 1.0f, 4.5f);       // the zoom lens fills the frame with it
    zoom += (w - zoom) * CLAMP(dt * 5, 0, 1);
    cam.fovScale = (int)(4096 * zoom);
    *eye = p;
    *look = (fvec){p.x + eyeDir.x * 100, p.y + eyeDir.y * 100, p.z + eyeDir.z * 100};
    return true;
}

void photoShoot(void)
{
    if (!raised) return;
    judge();
    const Sight *s = &sight[want];
    char b[80];
    audioPlayAt(SND_SHUTTER, 110, 100, 64);
    flashT = 0.35f;
    if (!view.stars) { gameSay(view.why, 2.5f, 1); return; }
    static const char *const word[4] = {"", "A start", "A good picture", "Perfect"};
    before = -1;
    bool first = !album[want], better = view.stars > album[want];
    if (better) album[want] = view.stars, saveSoon();
    result.photos++;
    if (view.stars * 10 > result.shot[want]) result.shot[want] = view.stars * 10;
    int n = photoCount();
    if (n == NUM_SIGHT && first) snprintf(b, sizeof b, "*%s!* That was the last one: the album is full.", word[view.stars]);
    else if (first) snprintf(b, sizeof b, "*%s!* %s, %d of %d.", word[view.stars], s->name, n, NUM_SIGHT);
    else snprintf(b, sizeof b, "*%s!* %s.", word[view.stars], better ? "The best one of it so far" : "You already have one as good");
    gameSay(b, 3, 2);
    if (first) { fact = want; factT = 3.4f; }
    if (view.stars == 3 || better) audioPlay(SND_CHIME, 70);
}

void photoStep(float dt)
{
    if (flashT > 0) {                                       // a blink of white
        flashT -= dt;
        setBrightness(1, flashT > 0 ? (int)(flashT * 40) : 0);
    }
    if (!photoOn()) return;
    if (factT > 0 && (factT -= dt) <= 0) {
        gameSay(sight[fact].fact, 4, 0);
        if (album[want]) want = nearest(true);
    }
    if (want < 0 && photoCount() < NUM_SIGHT) want = nearest(true);
    if (raised && (judgeT -= dt) <= 0) { judgeT = 0.2f; judge(); }
}

int photoTip(char *b, int n)
{
    if (want < 0) return -1;
    const Sight *s = &sight[want];
    if (raised) {
        snprintf(b, n, view.stars == 3 ? "Perfect! Press *A* to take the picture." : view.stars ? "%s *A* takes the picture." : "%s", view.why ? view.why : "");
        return view.stars == 3 ? 2 : view.stars ? 0 : 1;
    }
    float d = distTo(want);
    if (album[want] == 3) return -1;
    if (d < s->close * 2) { snprintf(b, n, "Hold *Y* to raise the camera, then press *A*."); return 0; }
    if (d < s->close * 5) { snprintf(b, n, "There it is, under the marker. Fly closer."); return 0; }
    snprintf(b, n, fl.ac->retract ? "Follow the arrow to %s." : "Follow the arrow to %s. For another, hold *Y* and press *Right*.", s->name);
    return 0;
}

bool sightBlip(int i, float *x, float *z, int *stars)
{
    if (!photoOn() || i >= NUM_SIGHT) return false;
    *x = sight[i].x; *z = sight[i].z; *stars = album[i];
    return true;
}

// ---------------------------------------------------------------- drawing
void sightsDraw(void)
{
    for (int i = 0; i < NUM_SIGHT; i++) {
        const Sight *s = &sight[i];
        if (s->model < 0) continue;
        float dx = s->x - FX2F(cam.pos.x), dz = s->z - FX2F(cam.pos.z), far = 5500 + s->top * 40;
        if (dx > far || dx < -far || dz > far || dz < -far) continue;
        float g = groundOf(i), dy = g - FX2F(cam.pos.y);
        float depth = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096), side = fabsf(dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096);
        if (depth < -110 || side > depth * 0.72f * 4096 / cam.fovScale + 150) continue;
        landmarkDraw(s->model, s->x, g, s->z, s->heading * (3.1415927f / 180));
    }
}

bool sightHit(float x, float y, float z)
{
    for (int i = 0; i < NUM_SIGHT; i++) {
        const Sight *s = &sight[i];
        float dx = x - s->x, dz = z - s->z;
        if (s->solid && dx * dx + dz * dz < (float)(s->solid * s->solid) && y < groundOf(i) + s->top) return true;
    }
    return false;
}

static inline void v3(int x, int y, int z) { GFX_VERTEX16 = (u16)x | (u32)y << 16; GFX_VERTEX16 = (u16)z; }
void photoFrame(void)                                       // four corners and a cross; the colour says how good it would be
{
    if (!raised) return;
    MATRIX_PUSH = 0;
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(27));
    GFX_COLOR = view.stars == 3 ? RGB15(8, 31, 8) : view.stars ? RGB15(31, 31, 31) : RGB15(31, 20, 5);
    // on a plane 4 m ahead; the lens changes how large it looks
    int k = 4096 * 4096 / cam.fovScale;
    #define PT(a_, b_) v3(-(cam.b[0] >> 2) + ((cam.r[0] * (((a_) * k * 45) >> 15) + cam.u[0] * (((b_) * k * 45) >> 15)) >> 12), \
                          -(cam.b[1] >> 2) + ((cam.r[1] * (((a_) * k * 45) >> 15) + cam.u[1] * (((b_) * k * 45) >> 15)) >> 12), \
                          -(cam.b[2] >> 2) + ((cam.r[2] * (((a_) * k * 45) >> 15) + cam.u[2] * (((b_) * k * 45) >> 15)) >> 12))      // screen pixels
    #define BAR(x0, y0, x1, y1) PT(x0, y0); PT(x0, y1); PT(x1, y1); PT(x1, y0)
    GFX_BEGIN = GL_QUADS;
    for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) {
        BAR(sx * 78, sy * 52, sx * 60, sy * 50);
        BAR(sx * 78, sy * 52, sx * 76, sy * 38);
    }
    polyCount += 8;
    MATRIX_POP = 1;
}
