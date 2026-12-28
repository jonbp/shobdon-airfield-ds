// Flying together: finding each other, and agreeing on what to do.  Comes in place of the flight plan.
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "mp.h"
#include "ui.h"

enum { G_START, G_SCAN, G_ROOM };
static int page_, sel;
static bool stale;
static char drawn[256];                                     // what is on show, to know when something has changed
static NetGame found[6];
static int nfound;

enum { L_GAME, L_SIDES, L_CPUS, L_GOAL, L_FIELD, L_SKY, L_WX, L_AC, L_TEAM, L_GO };
static u8 row[8];
static int nrow;
#define LINE_Y(i) (21 + (i) * 15)

static void tick(void) { audioPlay(SND_TICK, 60); }
static bool flying(void) { return mpGame.phase != MP_LOBBY; }
static bool mine(int r) { return mpHost() || r == L_AC || r == L_TEAM || r == L_GO; }

void lobbyEnter(void)
{
    uiSubPalette();
    page_ = mpOn ? netState == NET_SCAN || netState == NET_JOIN ? G_SCAN : G_ROOM : G_START;
    sel = 0;
    stale = true;
}

static void leave(void)
{
    if (mpOn) mpClose();
    mpTrouble = NULL;
    tick();
    if (page_ != G_START) { page_ = G_START; sel = 0; stale = true; return; }
    menuTogether = false;
    menuEnter();
}

// ---------------------------------------------------------------- host or join
static void startDraw(void)
{
    backdrop("Fly together", "2 to 4 consoles");
    uiWrap(12, 25, 232, "Fly with friends in the same room. Every console needs its own copy of this game.", K_WHITE);
    uiButton(38, 54, 180, 30, "Host a flight", sel == 0);
    uiCentre(88, "You choose the game. The others join you.", K_DIM, false);
    uiButton(38, 104, 180, 30, "Join a flight", sel == 1);
    uiCentre(138, "Look for somebody who is hosting.", K_DIM, false);
    if (mpTrouble) { uiRect(0, 151, 256, 14, K_RED); uiCentre(154, mpTrouble, K_WHITE, false); }
    uiButton(78, 169, 100, 22, "*B* Back", sel == 2);
}
static void startFrame(u32 down, u32 rep, const touchPosition *t)
{
    int old = sel, act = -1;
    if (rep & KEY_DOWN) sel = (sel + 1) % 3;
    if (rep & KEY_UP) sel = (sel + 2) % 3;
    if (down & KEY_TOUCH) act = t->py >= 50 && t->py < 88 ? 0 : t->py >= 100 && t->py < 138 ? 1 : t->py >= 167 && t->px > 70 && t->px < 186 ? 2 : -1;
    if (down & KEY_A) act = sel;
    if ((down & KEY_B) || act == 2) { leave(); return; }
    if (act >= 0) {
        sel = act;
        tick();
        startDraw();
        uiCentre(154, "Switching the wireless on...", K_AMBER, false);
        uiFlush(0, 0, 256, 192);
        nfound = 0;
        if (mpOpen(act == 0)) { page_ = act == 0 ? G_ROOM : G_SCAN; sel = 0; }
        stale = true;
        return;
    }
    if (old != sel) { tick(); stale = true; }
    if (stale) { stale = false; startDraw(); uiFlush(0, 0, 256, 192); }
}

// ---------------------------------------------------------------- looking for a host
static void scanDraw(void)
{
    char b[48];
    backdrop("Join a flight", NULL);
    if (netState == NET_JOIN || netState == NET_CLIENT) uiCentre(80, "Joining...", K_WHITE, true);
    else if (!nfound) {
        uiCentre(66, "Looking for a host...", K_WHITE, true);
        uiWrap(24, 94, 208, "Ask a friend to choose *Host a flight*, and stay within a few metres of each other.", K_DIM);
    } else for (int i = 0; i < nfound; i++) {
        const NetGame *g = &found[i];
        int y = 24 + i * 23;
        bool can = g->open && g->same;
        uiRect(6, y, 244, 21, i == sel ? K_BAR : K_DARK);
        uiFrame(6, y, 244, 21, i == sel ? K_GOLD : K_BAR);
        snprintf(b, sizeof b, "%.12s's flight", g->name[0] ? g->name : "Somebody");
        uiText(14, y + 7, b, can ? K_WHITE : K_DIM);
        if (!g->same) snprintf(b, sizeof b, "other version"); else snprintf(b, sizeof b, g->open ? "%d of %d here" : "full", g->players, g->max);
        uiText(214 - uiWidth(b), y + 7, b, can ? K_WHITE : K_DIM);
        for (int k = 0; k < 3; k++) uiRect(224 + k * 6, y + 13 - k * 4, 4, 4 + k * 4, k < g->bars ? K_GREEN : K_SHADE);
    }
    if (nfound && netState == NET_SCAN) uiButton(4, 169, 70, 22, "*A* Join", true);
    uiButton(78, 169, 100, 22, "*B* Back", false);
}
static void scanFrame(u32 down, u32 rep, const touchPosition *t)
{
    static int calm;
    if (netState == NET_CLIENT && netMe > 0) { page_ = G_ROOM; sel = 4;      // (the aircraft: the first thing they may choose)
        stale = true; audioPlay(SND_CHIME, 70); return; }
    if ((down & KEY_B) || ((down & KEY_TOUCH) && t->py >= 167 && t->px > 74 && t->px < 186)) { leave(); return; }
    if (netState == NET_SCAN) {
        NetGame g[6];
        memset(g, 0, sizeof g);
        int n = netGames(g, 6);
        calm = n || !nfound ? 0 : calm + 1;                 // a host that was not heard for a moment stays in the list
        if ((n || calm > 90) && (n != nfound || memcmp(g, found, sizeof g))) { memcpy(found, g, sizeof g); nfound = n; stale = true; }
        if (sel >= nfound) sel = nfound ? nfound - 1 : 0;
        int old = sel, act = -1;
        if (nfound && (rep & KEY_DOWN)) sel = (sel + 1) % nfound;
        if (nfound && (rep & KEY_UP)) sel = (sel + nfound - 1) % nfound;
        if ((down & KEY_TOUCH) && t->py >= 24 && (t->py - 24) / 23 < nfound) act = sel = (t->py - 24) / 23;
        if ((down & (KEY_A | KEY_START)) || ((down & KEY_TOUCH) && t->py >= 167 && t->px <= 74)) act = sel;
        if (act >= 0 && act < nfound) {
            if (found[act].open && found[act].same && netJoin(act)) tick(); else audioPlay(SND_THUD, 50);
            stale = true;
        }
        if (old != sel) { tick(); stale = true; }
    }
    if (stale) { stale = false; scanDraw(); uiFlush(0, 0, 256, 192); }
}

// ---------------------------------------------------------------- everybody is here
static void rows(void)
{
    nrow = 0;
    row[nrow++] = L_GAME;
    if (mpGame.fight) {
        row[nrow++] = L_SIDES; row[nrow++] = L_CPUS; row[nrow++] = L_GOAL; row[nrow++] = L_AC;
        if (mpGame.rivals) row[nrow++] = L_TEAM;
    } else { row[nrow++] = L_FIELD; row[nrow++] = L_SKY; row[nrow++] = L_WX; row[nrow++] = L_AC; }
}

static const char *what(int r, char *b, int n)
{
    static const char *const name[] = {"Game", "Sides", "CPU pilots", "To win", "Airfield", "Time", "Weather", "Your aircraft", "Your side"};
    int me = netMe < 0 ? 0 : netMe;
    switch (r) {
    case L_GAME: snprintf(b, n, "%s", mpGame.fight ? "Fight" : "Free flight"); break;
    case L_SIDES: snprintf(b, n, "%s", mpGame.rivals ? "Blue against Red" : "All against the CPU"); break;
    case L_CPUS: if (mpGame.rivals && !mpGame.cpus) snprintf(b, n, "none"); else snprintf(b, n, mpGame.rivals ? "%d on each side" : "a squadron of %d", mpGame.cpus); break;
    case L_GOAL: snprintf(b, n, "shoot down %d", mpGame.goal); break;
    case L_FIELD: snprintf(b, n, "%s", airfields[setup.field].name); break;
    case L_SKY: planTime(b, n); break;
    case L_WX: snprintf(b, n, "%s", weatherAt(setup.wx)->name); break;
    case L_AC: snprintf(b, n, "%s", aircraft[setup.ac].name); break;
    case L_TEAM: snprintf(b, n, "%s", ship[me].team ? "Red" : "Blue"); break;
    }
    return name[r];
}

static const char *goText(void) { return mpHost() ? "*START* FLY" : flying() ? "*START* JOIN IN" : "Wait..."; }
static bool canGo(void) { return mpHost() || mpGame.phase == MP_FLYING; }

static void roomDraw(void)
{
    char b[64];
    int me = netMe < 0 ? 0 : netMe, y;
    snprintf(b, sizeof b, "%.12s's flight", mpName(0));
    backdrop(mpHost() ? "Your flight" : b, flying() ? "in the air" : mpGame.fight ? skies[setup.sky].name : NULL);
    for (int i = 0; i < nrow; i++) {
        int r = row[i];
        bool on = i == sel, can = mine(r);
        const char *name = what(r, b, sizeof b);
        y = LINE_Y(i);
        if (on) uiRect(4, y, 248, 14, K_BAR);
        uiText(10, y + 3, name, on ? K_GOLD : K_DIM);
        uiText(104, y + 3, b, can ? K_WHITE : K_DIM);
        if (r == L_TEAM) uiRect(134, y + 3, 24, 8, ship[me].team ? K_RED : K_SKY);
        if (can) { uiText(90, y + 3, "{", on ? K_AMBER : K_DIM); uiText(240, y + 3, "}", on ? K_AMBER : K_DIM); }
    }
    uiRect(0, 113, 256, 1, K_GOLD);
    y = 117;
    for (int i = 0; i < NET_PLAYERS; i++) {
        if (!(netMask >> i & 1)) continue;
        int ac = i == me ? setup.ac : ship[i].ac;
        uiRect(10, y, 6, 8, mpGame.fight ? mpTeam(i) ? K_RED : K_SKY : K_PLAYER + i);
        uiText(22, y, i == me ? "You" : mpName(i), K_WHITE);
        uiText(104, y, aircraft[ac].name, K_DIM);
        y += 12;
    }
    int n = NET_PLAYERS - mpPlayers();
    if (mpPlayers() == 1) uiText(22, y, "Waiting for the others to join you...", K_AMBER);
    else if (n && mpHost()) { snprintf(b, sizeof b, "Room for %d more", n); uiText(22, y, b, K_DIM); }
    else if (!mpHost() && y < 154) { snprintf(b, sizeof b, flying() ? "They are flying already." : "*%s* starts the flight.", mpName(0)); uiText(22, y, b, K_WHITE); }
    uiButton(4, 169, 70, 22, "*B* Leave", false);
    uiButton(78, 169, 172, 22, goText(), canGo() && sel == nrow);
}

static void step(int r, int d)
{
    static const u8 plan[] = {[L_FIELD] = 1, [L_SKY] = 2, [L_WX] = 3, [L_AC] = 0};
    int me = netMe < 0 ? 0 : netMe, low = mpGame.rivals ? 0 : 1, most = mpGame.rivals ? MP_MAXCPU / 2 : MP_MAXCPU;
    switch (r) {
    case L_GAME: mpGame.fight ^= 1; break;
    case L_SIDES:
        mpGame.rivals ^= 1;
        mpGame.cpus = mpGame.rivals ? mpGame.cpus / 2 : CLAMP(mpGame.cpus * 2, 1, MP_MAXCPU);
        break;
    case L_CPUS: mpGame.cpus = mpGame.cpus + d < low ? most : mpGame.cpus + d > most ? low : mpGame.cpus + d; break;
    case L_GOAL: mpGame.goal = mpGame.goal + d * 5 < 5 ? 30 : mpGame.goal + d * 5 > 30 ? 5 : mpGame.goal + d * 5; break;
    case L_TEAM: ship[me].team ^= 1; break;
    default: planStep(plan[r], d);
    }
}

static bool roomFrame(u32 down, u32 rep, const touchPosition *t)
{
    static bool was;
    if (pageFrame(down, rep, t)) { was = true; return false; }
    if (was) { was = false; stale = true; uiSubPalette(); }
    int d = 0;
    bool go = down & KEY_START, pick = false;
    planClock();
    mpCopyPlan();
    rows();
    if (sel > nrow) sel = nrow;
    if (rep & KEY_DOWN) sel = (sel + 1) % (nrow + 1);
    if (rep & KEY_UP) sel = (sel + nrow) % (nrow + 1);
    if (rep & (KEY_LEFT | KEY_RIGHT)) d = rep & KEY_RIGHT ? 1 : -1;
    if (down & KEY_A) { if (sel == nrow) go = true; else pick = true; }
    if (down & KEY_B) { leave(); return false; }
    if (down & KEY_TOUCH) {
        int i = (t->py - LINE_Y(0)) / 15;
        if (t->py >= 167) { if (t->px < 76) { leave(); return false; } go = true; sel = nrow; }
        else if (t->py >= LINE_Y(0) && i < nrow) {
            bool same = i == sel;
            sel = i;
            if (t->px >= 80 && t->px < 103) d = -1; else if (t->px >= 224) d = 1; else pick = same;
        }
    }
    if (sel < nrow && mine(row[sel])) {
        if (pick && row[sel] == L_AC) { tick(); pageHangar(); return false; }
        if (pick && row[sel] == L_FIELD) { tick(); pageField(); return false; }
        if (pick) d = 1;
        if (d) { step(row[sel], d); mpCopyPlan(); rows(); tick(); }
    } else if (sel < nrow && (d || pick)) audioPlay(SND_THUD, 50);
    if (go && !canGo()) { go = false; audioPlay(SND_THUD, 50); }
    if (go) {
        audioPlay(SND_CHIME, 70);
        if (mpHost()) return true;
        mpJoinIn();
        return false;
    }
    char now[sizeof drawn];                                 // draw it again when anything on it has changed
    int n = snprintf(now, sizeof now, "%d %d %d%d %d %d %d %d%d %d %d %x", sel, mpGame.phase, mpGame.fight, mpGame.rivals, mpGame.cpus, mpGame.goal, setup.field, setup.sky, setup.now, setup.wx, setup.ac, netMask);
    for (int i = 0; i < NET_PLAYERS; i++) n += snprintf(now + n, sizeof now - n, "|%s %d %d", ship[i].name, ship[i].ac, ship[i].team);
    if (strcmp(now, drawn) || stale) { stale = false; strcpy(drawn, now); roomDraw(); uiFlush(0, 0, 256, 192); }
    return false;
}

bool lobbyFrame(u32 down, u32 rep, const touchPosition *t)
{
    if (page_ != G_START && !mpOn) lobbyEnter();
    if (page_ == G_START) startFrame(down, rep, t);
    else if (page_ == G_SCAN) scanFrame(down, rep, t);
    else return roomFrame(down, rep, t);
    return false;
}
