// The pilot's logbook: hours and landings in every type, and the airfields landed at.  It lives in memory; save.c keeps it on the card.
#include <string.h>
#include "game.h"

Logbook logbook;
_Static_assert(NUM_AIRCRAFT <= LOG_CRAFT && NUM_MISSION <= MEDALS, "make room in the logbook, at the end of the file (save.c)");

u16 fieldId(const Airfield *a)
{
    u32 h = 2166136261u;
    for (int i = 0; i < (int)sizeof a->name && a->name[i]; i++) h = (h ^ (u8)a->name[i]) * 16777619u;
    h ^= h >> 16;
    return (u16)h ? (u16)h : 1;                             // (0: an empty line)
}

static LogField *line(u16 id)                               // of that airfield; or an empty one, or NULL if there is none left
{
    for (int i = 0; i < LOG_FIELD; i++) if (logbook.field[i].id == id || !logbook.field[i].id) return &logbook.field[i];
    return NULL;
}
const LogField *logAt(const Airfield *a) { const LogField *f = line(fieldId(a)); return f && f->id ? f : NULL; }
int logStamps(void) { int n = 0; for (int i = 0; i < numAirfields; i++) n += logAt(&airfields[i]) != NULL; return n; }

void logFly(float dt)
{
    static float part;
    if ((part += dt) < 1) return;
    part -= 1;
    logbook.craft[setup.ac].secs++;
}

static void enter(u16 *landings, u8 *best, int points)
{
    if (*landings < 65535) ++*landings;
    if (points > *best) *best = points;
}
bool logLanding(const Airfield *a, int points)
{
    LogCraft *c = &logbook.craft[setup.ac];
    enter(&c->landings, &c->best, points);
    LogField *f = a ? line(fieldId(a)) : NULL;
    if (!f) return false;
    bool first = !f->id;
    f->id = fieldId(a);
    enter(&f->landings, &f->best, points);
    return first;
}

u8 medals[MEDALS];
int medalStars(int m, int assist) { return medals[m] >> assist * 2 & 3; }
bool medalWon(int n)
{
    if (n <= medalStars(setup.mission, setup.assist)) return false;
    medals[setup.mission] = (medals[setup.mission] & ~(3 << setup.assist * 2)) | n << setup.assist * 2;
    return true;
}
