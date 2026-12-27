// Flying together: see mp.h.
#include <math.h>
#include <nds/cothread.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "combat.h"
#include "mp.h"
#include "traffic.h"
#include "world.h"

bool mpOn, mpSmoke;
MpGame mpGame = {.fight = 0, .cpus = 3, .goal = 10};
Ship ship[MP_SLOTS];
const u16 mpColour[NET_PLAYERS] = {RGB15(31, 25, 6), RGB15(10, 22, 31), RGB15(31, 13, 25), RGB15(12, 30, 12)};
const char *mpTrouble;
static Setup keep;                                          // the flight plan from before
static bool again, mustGo, mustBack, away, known;             // known: we have heard what the host is doing
static u8 wasRound, wasPhase;
static float clockT;
enum { EV_PHRASE = EV_GAME, EV_FLARE, EV_MARK, EV_HIT, EV_DOWN, EV_LANDED, EV_CRASHED };

static float wrap(float a) { while (a > 3.1415927f) a -= 6.2831853f; while (a < -3.1415927f) a += 6.2831853f; return a; }
static float dist(float x, float z) { x -= (float)fl.x; z -= (float)fl.z; return fSqrt(x * x + z * z); }

// ---------------------------------------------------------------- who is who
int mpPlayers(void) { int n = 0; for (int i = 0; i < NET_PLAYERS; i++) n += netMask >> i & 1; return n; }
int mpTeam(int i)                                           // 0 blue, 1 red
{
    if (!mpGame.fight) return 0;
    if (i >= MP_CPU) return mpGame.rivals ? (i - MP_CPU) & 1 : 1;
    return mpGame.rivals ? ship[i].team & 1 : 0;
}
bool mpFriend(int i) { return netMe < 0 || mpTeam(i) == mpTeam(netMe); }
const char *mpName(int i)
{
    static char b[2][16];
    static u8 k;
    if (i == MP_NONE) return "The ground";
    if (i < NET_PLAYERS) return ship[i].name[0] ? ship[i].name : "Somebody";
    k ^= 1;
    snprintf(b[k], sizeof b[k], "%s %d", mpTeam(i) ? "Red" : "Blue", mpGame.rivals ? (i - MP_CPU) / 2 + 1 : i - MP_CPU + 1);
    return b[k];
}

static void myName(char *to)
{
    const PERSONAL_DATA *p = PersonalData;
    int n = p->nameLen > 10 ? 10 : p->nameLen;
    for (int i = 0; i < n; i++) to[i] = p->name[i] < 32 || p->name[i] > 126 || p->name[i] == '*' ? '?' : p->name[i];
    to[n] = 0;
    if (!n) strcpy(to, "Pilot");
}

// ---------------------------------------------------------------- text on the top screen
static struct { char s[72]; float t; } said[3];
static int nsaid;
void mpText(const char *s, int tone)
{
    static const u8 vol[2] = {46, 80};
    if (nsaid == 3) { memmove(said, said + 1, sizeof said[0] * 2); nsaid--; }
    snprintf(said[nsaid].s, sizeof said[0].s, "%s", s);
    said[nsaid++].t = 2.6f + strlen(s) * 0.035f;
    audioPlayAt(tone ? SND_CHIME : SND_RADIO, vol[tone > 0], 100, 64);
}
const char *mpShown(void) { return nsaid ? said[0].s : NULL; }

// ---------------------------------------------------------------- signals
static struct { float x, z, t; bool on; } spot;             // the meeting point
static float flash[NET_PLAYERS];                            // seconds for which somebody's mark on the map still blinks
static int follow = -1;                                     // -1 the usual, 0..3 a player, 4 the meeting point
static float phraseT;

static const char *const phrase[2][MP_PHRASES] = {
    {"Hello!", "Follow me", "Form up on me", "Look at that!", "Let's land", "Wait for me", "Well flown!", "Thank you", "Yes", "No"},
    {"Attack my target", "Cover me", "Look behind you!", "I need help!", "Regroup on me", "On my way", "Good shot!", "Sorry!", "Yes", "No"}};
#define OPEN_FROM 6                                         // in a fight, the other side only hears from here on
const char *mpPhrase(int i) { return phrase[mpGame.fight][i]; }

static void heardPhrase(int who, int i)
{
    char b[72];
    if (i >= MP_PHRASES || (mpGame.fight && i < OPEN_FROM && !mpFriend(who))) return;
    snprintf(b, sizeof b, "*%s:* %s", who == netMe ? "You" : mpName(who), phrase[mpGame.fight][i]);
    mpText(b, 0);
    if (who != netMe && mpGame.fight ? i == 3 || i == 4 : i == 1 || i == 2) flash[who] = 8;       // and where that is
}
void mpSay(int i)
{
    if (phraseT > 0 || !mpOn) return;                       // no more than one a second or so
    phraseT = 0.9f;
    netSend(EV_PHRASE, netMe, i, 0, 0, 0);
    heardPhrase(netMe, i);
}

static void flareAt(int who, float x, float y, float z)
{
    char b[72];
    combatFlare((fvec){x, y, z}, who);
    flash[who] = 12;
    if (who == netMe) { mpText("*You:* flare away", 0); return; }
    if (!mpFriend(who)) return;
    int d = (int)(dist(x, z) / 185.2f);
    if (d < 2) snprintf(b, sizeof b, "*%s:* Here I am, right beside you!", mpName(who));
    else snprintf(b, sizeof b, "*%s:* Here I am! %d.%d nm away.", mpName(who), d / 10, d % 10);
    mpText(b, 0);
}
void mpFlare(void)
{
    static u32 last;
    if (g_vblanks - last < 180 && last) { gameToast("Loading another flare"); return; }
    last = g_vblanks;
    netSend(EV_FLARE, netMe, 0, 0, 0, 0);
    flareAt(netMe, (float)fl.x, (float)fl.y + 2, (float)fl.z);
}

static void marked(int who, float x, float z)
{
    char b[72];
    if (!mpFriend(who)) return;
    spot.on = true; spot.x = x; spot.z = z; spot.t = 0;
    if (who != netMe) follow = 4;
    const char *n = NULL;                                   // what is there?
    float best = 1700.0f * 1700.0f;
    for (int i = 0; i < numPlaces; i++) {
        float dx = places[i].x * 4.0f - WORLD_HALF - x, dz = places[i].z * 4.0f - WORLD_HALF - z;
        if (dx * dx + dz * dz < best) best = dx * dx + dz * dz, n = places[i].name;
    }
    snprintf(b, sizeof b, n ? "*%s:* Meet near %s" : "*%s:* Meet at the mark on the map", who == netMe ? "You" : mpName(who), n);
    mpText(b, 0);
}
void mpMark(float x, float z)
{
    if (phraseT > 0) return;
    phraseT = 0.9f;
    netSend(EV_MARK, netMe, 0, 0, (s16)(x / 4), (s16)(z / 4));
    marked(netMe, x, z);
}
bool mpSpot(float *x, float *z) { *x = spot.x; *z = spot.z; return mpOn && spot.on; }

static bool there(int i) { return i != netMe && (netMask >> i & 1) && (ship[i].flags & SF_ON); }
void mpFollow(void)
{
    for (int k = 0; k < 6; k++) {
        if (++follow > 4) follow = -1;
        if (follow < 0 || (follow < 4 ? there(follow) && mpFriend(follow) : spot.on)) return;
    }
}
const char *mpFollowed(void) { return follow < 0 ? mpGame.fight ? "The enemy" : "Airfields" : follow < 4 ? mpName(follow) : "Meeting point"; }
bool mpTarget(Target *t)
{
    if (!mpOn || follow < 0) return false;
    if (follow < 4 ? !there(follow) || !mpFriend(follow) : !spot.on) { follow = -1; return false; }
    memset(t, 0, sizeof *t);
    t->on = t->mate = true;
    if (follow == 4) {
        t->x = spot.x; t->z = spot.z; t->y = groundHeight(spot.x, spot.z, NULL) + 60;
        strcpy(t->name, "Meeting point");
    } else {
        const Ship *s = &ship[follow];
        t->x = s->x; t->y = s->y; t->z = s->z;
        snprintf(t->name, sizeof t->name, "%s", s->name);
    }
    return true;
}

bool mpBlip(int i, float *x, float *z, float *h, const char **name, bool *fl_)
{
    if (i >= MP_SLOTS) return false;
    const Ship *s = &ship[i];
    bool show = i < NET_PLAYERS ? there(i) && !(s->flags & SF_DYING) : combatOn() && (s->flags & SF_ON);
    *x = show && mpFriend(i) ? s->x : 1e9f; *z = s->z; *h = s->hdg;
    *name = i < NET_PLAYERS ? s->name : "";
    *fl_ = i < NET_PLAYERS && flash[i] > 0 && (g_vblanks & 16);
    return true;
}

// ---------------------------------------------------------------- hits and losses
static float owed[MP_SLOTS];                                // damage done and not yet reported
static float owedT;
static int lastBy = MP_NONE;                                // who last struck us, and how long ago
static float lastT;

void mpHit(int victim, int by, float n)
{
    if (mpHost() && victim >= MP_CPU) { combatStruck(victim, by, n); return; }
    if (victim == netMe) { lastBy = by; lastT = 0; combatStruck(victim, by, n); return; }
    if (by >= MP_CPU) netSend(EV_HIT, by, victim, (u8)CLAMP(n * 8, 1, 255), 0, 0);
    else owed[victim] += n;                                 // our own guns hit often: a few hits go into one report
}
static void report(float dt)
{
    if ((owedT += dt) < 0.12f) return;
    owedT = 0;
    for (int i = 0; i < MP_SLOTS; i++) {
        if (owed[i] <= 0) continue;
        if (netSend(EV_HIT, netMe, i, (u8)CLAMP(owed[i] * 8, 1, 255), 0, 0)) owed[i] = 0;
    }
}

static void lost(int victim, int by)                        // the news, on every console
{
    char b[96];
    if (victim < NET_PLAYERS) ship[victim].losses++;
    if (by < NET_PLAYERS) ship[by].kills++;
    if (by == netMe) fight.down++;
    if (mpHost() && mpGame.phase == MP_FLYING) {
        int side = !mpTeam(victim);
        if (mpGame.score[side] < 255) mpGame.score[side]++;
        if (mpGame.score[side] >= mpGame.goal) { mpGame.phase = MP_OVER; mpGame.winner = side; }
    }
    if (victim == netMe && by == MP_NONE) return;           // (the message about the crash is on show)
    bool good = !mpFriend(victim);
    if (victim == netMe) snprintf(b, sizeof b, "*%s* shot you down", mpName(by));
    else if (by == MP_NONE) snprintf(b, sizeof b, "*%s* hit the ground", mpName(victim));
    else if (by == netMe) snprintf(b, sizeof b, "*You* shot down %s!", mpName(victim));
    else snprintf(b, sizeof b, "*%s* shot down %s", mpName(by), mpName(victim));
    mpText(b, good);
}
void mpDown(int victim, int by)
{
    if (victim == netMe && by == MP_NONE && lastT < 8) by = lastBy;     // he had help
    netSend(EV_DOWN, victim == netMe ? netMe : victim, victim, by, 0, 0);
    lost(victim, by);
}

void mpLanded(const Airfield *a, int points)
{
    netSend(EV_LANDED, netMe, (u8)(a - airfields), points, 0, 0);
}
void mpCrashed(void) { netSend(EV_CRASHED, netMe, fight.wreck, 0, 0, 0); }

static void event(const NetEvent *e)
{
    char b[96];
    int w = e->who;
    if (w >= MP_SLOTS) return;
    switch (e->type) {
    case EV_JOINED:
        memset(&ship[w], 0, sizeof ship[w]);
        break;                                              // (named once the name is here: see mpRead)
    case EV_LEFT:
        snprintf(b, sizeof b, "*%s* has left", mpName(w));
        mpText(b, 0);
        memset(&ship[w], 0, sizeof ship[w]);
        break;
    case EV_PHRASE: heardPhrase(w, e->a); break;
    case EV_FLARE: if (w < NET_PLAYERS) flareAt(w, ship[w].x, ship[w].y + 2, ship[w].z); break;
    case EV_MARK: if (w < NET_PLAYERS) marked(w, e->x * 4.0f, e->z * 4.0f); break;
    case EV_HIT:
        if (e->a == netMe || (mpHost() && e->a >= MP_CPU && e->a < MP_SLOTS)) mpHit(e->a, w, e->b / 8.0f);
        break;
    case EV_DOWN: if (e->a < MP_SLOTS) { combatLost(e->a); lost(e->a, e->b < MP_SLOTS ? e->b : MP_NONE); } break;
    case EV_LANDED:
        if (e->a >= numAirfields) break;
        snprintf(b, sizeof b, "*%s* has landed at %s: %d out of 100", mpName(w), airfields[e->a].name, e->b);
        mpText(b, 0);
        break;
    case EV_CRASHED:
        if (e->a == WRECK_FIRE && w < NET_PLAYERS) combatBlast((fvec){ship[w].x, ship[w].y + 2, ship[w].z}, 1.8f);
        snprintf(b, sizeof b, "*%s* has crashed, but is unhurt", mpName(w));
        mpText(b, 0);
        break;
    }
}

// ---------------------------------------------------------------- what goes with every packet
#define SHIP 23
#define CPU 16
static u8 *put24(u8 *b, float v) { s32 q = (s32)(v * 64); b[0] = q; b[1] = q >> 8; b[2] = q >> 16; return b + 3; }
static u8 *put16(u8 *b, float v, float k) { s32 q = (s32)(v * k); q = CLAMP(q, -32767, 32767); b[0] = q; b[1] = q >> 8; return b + 2; }
static float get24(const u8 *b) { return (s32)((u32)b[0] << 8 | (u32)b[1] << 16 | (u32)b[2] << 24) * (1 / 16384.0f); }
static float get16(const u8 *b, float k) { return (s16)(b[0] | b[1] << 8) * k; }
#define TURN (32767 / 3.1415927f)

static u8 *putMe(u8 *b)
{
    u8 f = 0;
    if (mpGame.phase != MP_LOBBY) {
        f = away ? SF_AWAY : SF_ON;
        if (ct.gearDown) f |= SF_GEAR;
        if (fl.onGround) f |= SF_GROUND;
        if (mpSmoke) f |= SF_SMOKE;
        if (combatFiring()) f |= SF_FIRE;
        if (fight.dying > 0 || fl.crash) f |= SF_DYING;
        if (fight.wreck || (fl.crash && fl.crash != CRASH_SHOT && fight.dying <= 0 && !fl.onGround)) f &= ~SF_ON;
    }
    *b++ = f;
    b = put24(put24(put24(b, (float)fl.x), (float)fl.y), (float)fl.z);
    b = put16(put16(put16(b, fl.v.x, 64), fl.v.y, 64), fl.v.z, 64);
    b = put16(put16(put16(b, wrap(flightHeading(&fl)), TURN), flightPitch(&fl), TURN), flightBank(&fl), TURN);
    *b++ = (u8)fight.hurt;
    return b;
}

static void arrive(Ship *s, float x, float y, float z, float late)     // a correction: carry on from there, and hide the jump
{
    float px = s->x, py = s->y, pz = s->z;
    x += s->v.x * late; y += s->v.y * late; z += s->v.z * late;
    float ex = px - x, ey = py - y, ez = pz - z;
    if (ex * ex + ey * ey + ez * ez > 80.0f * 80.0f || g_vblanks - s->heard > 120) ex = ey = ez = 0;
    s->gx = x; s->gy = y; s->gz = z;
    s->ex = ex; s->ey = ey; s->ez = ez;
    s->x = x + ex; s->y = y + ey; s->z = z + ez;
}
static void axes(Ship *s)
{
    float sh = fSin(s->hdg), c = fCos(s->hdg), sp = fSin(s->pit), cp = fCos(s->pit), sb = fSin(s->bank), cb = fCos(s->bank);
    fvec f = {sh * cp, sp, -c * cp}, r = {c, 0, sh}, u = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
    s->f = f;
    s->r = (fvec){r.x * cb - u.x * sb, r.y * cb - u.y * sb, r.z * cb - u.z * sb};
    s->u = (fvec){u.x * cb + r.x * sb, u.y * cb + r.y * sb, u.z * cb + r.z * sb};
}

static void getShip(int i, const u8 *b, float late)
{
    Ship *s = &ship[i];
    if (i == netMe) return;
    bool was = s->flags & (SF_ON | SF_AWAY);
    s->flags = b[0];
    if (!(b[0] & SF_ON)) { s->heard = g_vblanks; return; }
    s->v = (fvec){get16(b + 10, 1 / 64.0f), get16(b + 12, 1 / 64.0f), get16(b + 14, 1 / 64.0f)};
    s->th = get16(b + 16, 1 / TURN); s->tp = get16(b + 18, 1 / TURN); s->tb = get16(b + 20, 1 / TURN);
    s->hurt = b[22];
    if (!was) { s->heard = 0; s->hdg = s->th; s->pit = s->tp; s->bank = s->tb; }
    arrive(s, get24(b + 1), get24(b + 4), get24(b + 7), late);
    s->heard = g_vblanks;
    if (!was) axes(s);
}

#define INFO 15                                             // slot, aircraft, side, kills, losses, name
static u8 *putInfo(u8 *b, int i)
{
    const Ship *s = &ship[i];
    b[0] = i; b[1] = i == netMe ? setup.ac : s->ac; b[2] = s->team; b[3] = s->kills; b[4] = s->losses;
    memcpy(b + 5, s->name, 10);
    return b + INFO;
}
static void getInfo(int i, const u8 *b, bool mine)
{
    Ship *s = &ship[i];
    char t[72];
    bool fresh = !s->name[0];
    if (i == netMe) { if (!mine) s->kills = b[3], s->losses = b[4]; return; }
    s->ac = b[1] < NUM_AIRCRAFT ? b[1] : AC_CESSNA;
    s->team = b[2] & 1;
    if (!mpHost()) s->kills = b[3], s->losses = b[4];
    memcpy(s->name, b + 5, 10);
    s->name[10] = 0;
    for (int k = 0; s->name[k]; k++) if (s->name[k] < 32 || s->name[k] > 126 || s->name[k] == '*') s->name[k] = '?';
    if (fresh && s->name[0]) { snprintf(t, sizeof t, "*%s* has joined", s->name); mpText(t, 0); }
}

int mpWrite(u8 *b)
{
    u8 *b0 = b;
    if (!mpHost()) { b = putInfo(putMe(b), netMe < 0 ? 0 : netMe); if (netMe < 0) myName((char *)b - 10); return b - b0; }
    static u8 turn;
    turn++;
    mpGame.clock = (u16)clockT;
    memcpy(b, &mpGame, sizeof mpGame); b += sizeof mpGame;
    int who = turn % NET_PLAYERS;                           // one name and score a packet: they hardly ever change
    b = putInfo(b, who);
    *b++ = netMask;
    for (int i = 0; i < NET_PLAYERS; i++) {
        if (!(netMask >> i & 1)) continue;
        if (!i) { b = putMe(b); continue; }
        const Ship *s = &ship[i];
        *b++ = s->flags;                                    // passed on as it came
        b = put24(put24(put24(b, s->gx), s->gy), s->gz);
        b = put16(put16(put16(b, s->v.x, 64), s->v.y, 64), s->v.z, 64);
        b = put16(put16(put16(b, s->th, TURN), s->tp, TURN), s->tb, TURN);
        *b++ = (u8)s->hurt;
    }
    u8 *n = b++;                                            // half of the CPU pilots, the others next time
    *n = 0;
    if (mpGame.fight && mpGame.phase != MP_LOBBY)
        for (int i = MP_CPU + (turn & 1); i < MP_SLOTS; i += 2) {
            const Ship *s = &ship[i];
            if (!(s->flags & SF_ON)) continue;
            b[0] = i | (s->flags & SF_FIRE ? 32 : 0) | (s->flags & SF_DYING ? 64 : 0);
            put16(put24(put24(put24(b + 1, s->x), s->y), s->z), wrap(s->hdg), TURN);
            b[12] = (s8)CLAMP(s->pit * 80, -127, 127); b[13] = (s8)CLAMP(s->bank * 40, -127, 127);
            b[14] = (u8)CLAMP(fSqrt(s->v.x * s->v.x + s->v.y * s->v.y + s->v.z * s->v.z), 0, 255); b[15] = (u8)s->hurt;
            b += CPU; ++*n;
        }
    return b - b0;
}

void mpRead(int from, const u8 *b, int n)
{
    const u8 *end = b + n;
    if (mpHost()) {
        if (n < SHIP + INFO) return;
        getShip(from, b, 0.03f);
        getInfo(from, b + SHIP, false);
        return;
    }
    if (n < (int)sizeof mpGame + INFO + 1) return;
    memcpy(&mpGame, b, sizeof mpGame); b += sizeof mpGame;
    mpGame.fight = !!mpGame.fight; mpGame.rivals = !!mpGame.rivals; mpGame.winner &= 1;
    if (mpGame.field >= numAirfields) mpGame.field = 0;
    if (b[0] < NET_PLAYERS) getInfo(b[0], b, false);
    b += INFO;
    u8 mask = *b++;
    for (int i = 0; i < NET_PLAYERS && b + SHIP <= end; i++) if (mask >> i & 1) { getShip(i, b, i ? 0.07f : 0.03f); b += SHIP; }
    if (b >= end) return;
    for (int k = *b++; k > 0 && b + CPU <= end; k--, b += CPU) {
        int i = b[0] & 31;
        if (i < MP_CPU || i >= MP_SLOTS) continue;
        Ship *s = &ship[i];
        bool was = s->flags & SF_ON;
        s->flags = SF_ON | (b[0] & 32 ? SF_FIRE : 0) | (b[0] & 64 ? SF_DYING : 0);
        s->th = get16(b + 10, 1 / TURN); s->tp = (s8)b[12] * (1 / 80.0f); s->tb = (s8)b[13] * (1 / 40.0f);
        float cp = fCos(s->tp) * b[14];
        s->v = (fvec){fSin(s->th) * cp, fSin(s->tp) * b[14], -fCos(s->th) * cp};
        s->hurt = b[15];
        if (!was) { s->heard = 0; s->hdg = s->th; s->pit = s->tp; s->bank = s->tb; }
        arrive(s, get24(b + 1), get24(b + 4), get24(b + 7), 0.03f);
        s->heard = g_vblanks;
        if (!was) axes(s);
    }
}

// ---------------------------------------------------------------- every frame
void mpFrame(float dt)
{
    if (!mpOn) return;
    NetEvent e;
    while (netNext(&e)) event(&e);
    if (phraseT > 0) phraseT -= dt;
    lastT += dt;
    if (nsaid && (said[0].t -= dt) <= 0) { memmove(said, said + 1, sizeof said[0] * 2); nsaid--; }
    for (int i = 0; i < NET_PLAYERS; i++) if (flash[i] > 0) flash[i] -= dt;
    if (netState == NET_CLIENT && netMe > 0 && !ship[netMe].name[0]) myName(ship[netMe].name);
    if (mpGame.phase == MP_FLYING) clockT += dt;
    report(dt);
    float k = CLAMP(1 - dt * 7, 0, 1), q = CLAMP(dt * 11, 0, 1);
    for (int i = 0; i < MP_SLOTS; i++) {
        Ship *s = &ship[i];
        if (i == netMe || !(s->flags & SF_ON) || (mpHost() && i >= MP_CPU)) continue;       // (the host's CPU pilots move in combat.c)
        if (g_vblanks - s->heard > (i < MP_CPU ? 240 : 90)) { s->flags = 0; continue; }
        s->gx += s->v.x * dt; s->gy += s->v.y * dt; s->gz += s->v.z * dt;
        s->ex *= k; s->ey *= k; s->ez *= k;
        s->x = s->gx + s->ex; s->y = s->gy + s->ey; s->z = s->gz + s->ez;
        s->hdg = wrap(s->hdg + wrap(s->th - s->hdg) * q); s->pit += (s->tp - s->pit) * q; s->bank = wrap(s->bank + wrap(s->tb - s->bank) * q);
        axes(s);
        if (i < NET_PLAYERS) craftHold(i, s->ac);
        if ((s->flags & SF_SMOKE) && !(s->flags & SF_DYING)) combatTrail(i, (fvec){s->x - s->f.x * 4, s->y - s->f.y * 4, s->z - s->f.z * 4}, i, dt);
    }
    if (mpSmoke && !fl.crash && fight.dying <= 0 && !away) combatTrail(netMe < 0 ? 0 : netMe, (fvec){(float)fl.x - fl.fwd.x * 4, (float)fl.y - fl.fwd.y * 4, (float)fl.z - fl.fwd.z * 4}, netMe < 0 ? 0 : netMe, dt);
    if (netState == NET_LOST) { mpTrouble = netMe > 0 ? "The link with the host has gone." : "Could not join that game. Try again."; mustBack = false; }
    if (mpGame.phase == MP_OVER && combatOn()) combatOver(mpGame.winner == mpTeam(netMe < 0 ? 0 : netMe));
    if (netState == NET_CLIENT && netMe > 0) {              // the host decides when we go and when we come back
        if (!known) known = true, wasPhase = mpGame.phase, wasRound = mpGame.round;     // (who comes late may choose an aircraft first)
        if (mpGame.phase == MP_FLYING && (wasPhase == MP_LOBBY || mpGame.round != wasRound)) mustGo = true, clockT = mpGame.clock;
        if (mpGame.phase == MP_LOBBY && wasPhase != MP_LOBBY) mustBack = true, mustGo = false;
        wasPhase = mpGame.phase; wasRound = mpGame.round;
    }
}

static void wipe(void);
int mpWants(void)
{
    if (!mpOn) return MP_STAY;
    if (netState == NET_LOST) return MP_GONE;
    if (mustBack) { mustBack = false; return MP_BACK; }
    if (mustGo || again) { bool fresh = mustGo; mustGo = again = false; if (fresh) { mpCopyPlan(); wipe(); nsaid = 0; } return MP_GO; }
    return MP_STAY;
}
void mpAgain(void) { again = true; }
void mpJoinIn(void) { if (mpGame.phase == MP_FLYING) mustGo = true, clockT = mpGame.clock; }
void mpFlags(bool a) { away = a; }

// ---------------------------------------------------------------- beginning and ending
static void wipe(void)                                      // everything that belongs to one round
{
    for (int i = 0; i < MP_SLOTS; i++) { ship[i].kills = ship[i].losses = 0; owed[i] = 0; if (i >= MP_CPU) ship[i].flags = 0; }
    lastT = 99; lastBy = MP_NONE;
}

bool mpOpen(bool host)
{
    u8 f = mpGame.fight, r = mpGame.rivals, c = mpGame.cpus, g = mpGame.goal;
    if (mpOn) mpClose();
    keep = setup;
    mpTrouble = NULL;
    worldShare(true);
    if (!netOpen(host)) { worldShare(false); mpTrouble = "The wireless could not be started."; return false; }
    memset(ship, 0, sizeof ship); memset(&mpGame, 0, sizeof mpGame); memset(flash, 0, sizeof flash);
    mpGame.fight = f; mpGame.rivals = r; mpGame.cpus = c; mpGame.goal = g;
    again = mustGo = mustBack = away = known = mpSmoke = spot.on = false;
    wasPhase = MP_LOBBY; wasRound = 0;
    nsaid = 0; follow = -1; clockT = 0;
    wipe();
    mpOn = true;
    if (host) { myName(ship[0].name); mpCopyPlan(); }
    return true;
}

void mpClose(void)
{
    if (!mpOn) return;
    if (mpHost()) for (int i = 0; i < 20; i++) cothread_yield_irq(IRQ_VBLANK);     // let the last word get out
    netClose();
    craftDrop();
    worldShare(false);
    int inv = setup.invert, as = setup.assist;
    setup = keep;
    setup.invert = inv; setup.assist = as;
    mpOn = mpSmoke = false;
    memset(ship, 0, sizeof ship);
}

void mpCopyPlan(void)
{
    if (mpHost()) {
        if (mpGame.fight) setup.mission = M_FIGHT; else setup.mission = M_FREE;
        mpGame.field = setup.field; mpGame.end = setup.end; mpGame.sky = setup.sky; mpGame.wx = setup.wx;
    } else {
        setup.mission = mpGame.fight ? M_FIGHT : M_FREE;
        setup.field = mpGame.field; setup.end = mpGame.end;
        setup.sky = mpGame.sky % NUM_SKY; setup.wx = mpGame.wx % NUM_WEATHER;
    }
    if (!gameAcOk(setup.ac)) setup.ac = mpGame.fight ? AC_SPITFIRE : AC_CESSNA;
    if (!mpGame.fight && !gameFits(setup.ac, setup.field)) setup.ac = AC_CESSNA;
}

void mpStart(void)
{
    mpCopyPlan();
    wipe();
    mpGame.score[0] = mpGame.score[1] = 0;
    mpGame.round++;
    nsaid = 0;
    clockT = 0;
    mpGame.phase = MP_FLYING;
}
void mpLobby(void) { mpGame.phase = MP_LOBBY; }

void mpPlace(float *along, float *across, bool *turn)
{
    int me = netMe < 0 ? 0 : netMe;
    *turn = false; *along = *across = 0;
    if (!mpOn) return;
    wx.driftX = wx.vx * clockT; wx.driftZ = wx.vz * clockT;     // the same clouds for everybody
    if (mpGame.fight) { *turn = mpTeam(me); *along = -1500; *across = (me - 1.5f) * 90; }
    else *along = me * 38;                                  // one behind the other on the runway
    lastT = 99;
}

// ---------------------------------------------------------------- the other players' aircraft
static float below(const Ship *s)                           // the ground under it, or 1e9 if that is far down
{
    float g = groundHeight(s->x, s->z, NULL);
    if (s->y - g > 160) return 1e9f;
    float d;
    const Airfield *a = nearestAirfield(s->x, s->z, &d);
    return d < 2500 && runwayAt(a, s->x, s->z, 25) >= 0 ? a->p0 + a->p1 * (s->x - a->x) + a->p2 * (s->z - a->z) : g;
}

static inline void v3(int x, int y, int z) { GFX_VERTEX16 = (u16)x | (u32)y << 16; GFX_VERTEX16 = (u16)z; }
void mpDraw(void)
{
    if (!mpOn || mpGame.phase == MP_LOBBY) return;
    float zoom = cam.fovScale * (1 / 4096.0f);
    for (int i = 0; i < NET_PLAYERS; i++) {
        const Ship *s = &ship[i];
        if (i == netMe || !(s->flags & SF_ON)) continue;
        float dx = s->x - FX2F(cam.pos.x), dy = s->y - FX2F(cam.pos.y), dz = s->z - FX2F(cam.pos.z);
        float depth = -(dx * cam.b[0] + dy * cam.b[1] + dz * cam.b[2]) * (1.0f / 4096), side = fabsf(dx * cam.r[0] + dy * cam.r[1] + dz * cam.r[2]) * (1.0f / 4096);
        if (depth < 1 || depth > 7500 || side * zoom > depth * 0.72f + 25) continue;
        const Aircraft *a = &aircraft[s->ac];
        float big = a->jets ? a->len : a->span;
        if (depth < 260 * zoom * big) shipDraw(i, s->ac, !(s->flags & SF_GEAR) && a->retract, s->x, s->y, s->z, s->r, s->u, s->f, depth < 700 * zoom, depth < 900 * zoom ? below(s) : 1e9f);
        MATRIX_PUSH = 0;
        MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64); MATRIX_SCALE = inttof32(64);     // 1/4 m units
        GFX_TEX_FORMAT = 0;
        int x = (int)(dx * 4), y = (int)(dy * 4), z = (int)(dz * 4), px = (int)(depth * (4 / 183.0f) * 16 / zoom);      // a pixel at that distance, 1/16 units
        #define AT(a_, b_) v3(x + ((cam.r[0] * (a_) + cam.u[0] * (b_)) >> 12), y + ((cam.r[1] * (a_) + cam.u[1] * (b_)) >> 12), z + ((cam.r[2] * (a_) + cam.u[2] * (b_)) >> 12))
        if (depth > 160 * zoom * big) {                     // smaller than a few pixels: a speck, with a strobe
            int h = 1 + (px * 13 >> 8);
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25) | BIT(13));
            GFX_COLOR = ((g_vblanks + i * 23) & 63) < 4 ? RGB15(31, 31, 31) : mulColour(objTint, RGB15(7, 8, 9));
            GFX_BEGIN = GL_QUADS;
            AT(-h, h); AT(-h, -h); AT(h, -h); AT(h, h);
            polyCount++;
        }
        if (sky->night) {                                   // red on its left, green on its right, white behind
            static const u16 col[3] = {RGB15(31, 3, 3), RGB15(3, 31, 6), RGB15(31, 31, 29)};
            int l = 1 + (px * 12 >> 8), xm = x, ym = y, zm = z;
            float half = a->span * 0.5f;
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_FOG | POLY_ID(25) | BIT(13));
            GFX_BEGIN = GL_QUADS;
            for (int k = 0; k < 3; k++) {
                fvec o = k < 2 ? s->r : s->f;
                float w = k == 0 ? -half : k == 1 ? half : -3;
                x = xm + (int)(o.x * w * 4); y = ym + (int)(o.y * w * 4); z = zm + (int)(o.z * w * 4);
                GFX_COLOR = col[k];
                AT(-l, l); AT(-l, -l); AT(l, -l); AT(l, l);
            }
            x = xm; y = ym; z = zm;
            polyCount += 3;
        }
        if (depth > 55 && !(s->flags & SF_DYING)) {         // a mark in the player's colour above it; red for the other side
            int w = 1 + (px * 4 >> 4), up = (px * 6 >> 4) + (int)(big * 1.4f);
            glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(26) | BIT(13));
            GFX_COLOR = mpFriend(i) ? mpColour[i] : RGB15(31, 8, 5);
            GFX_BEGIN = GL_TRIANGLES;
            AT(0, up); AT(w, up + w * 2); AT(-w, up + w * 2);
            polyCount++;
        }
        #undef AT
        MATRIX_POP = 1;
    }
}
