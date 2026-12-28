// The file on the card.  It holds two copies and writes them in turn, so that switching off half way through costs the last few
// minutes at most.  The scenery's loader does the writing (worldErrand), and nobody has to wait for the card.
//
// New things go at the end of Save: older files have zeros there, and an older ROM leaves alone what it does not know.
#include <fat.h>
#include <fcntl.h>
#include <nds/cothread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "arms.h"
#include "audio.h"
#include "combat.h"
#include "game.h"
#include "mp.h"
#include "photo.h"
#include "race.h"
#include "save.h"
#include "season.h"
#include "traffic.h"
#include "world.h"

#define SAVE_FILE "ShobdonAirfieldDS.sav"
#define MAGIC 0x31424853                                    // "SHB1"
#define SLOT 1024                                           // bytes per copy
typedef struct {
    u32 magic, seq, sum;                                    // seq: the higher of the two is the later one; sum: of everything below and seq
    u16 field;                                              // fieldId(): the list may be another one next time
    u8 mission, ac, end, sky, now, wx, assist, invert;
    u8 view, music, tips, radio, fail, spare;
    u8 album[16];
    s32 raids;
    Logbook log;
    RaceBook race;
    u8 armed, racks[23][RACKS];                             // armed: the racks have been saved; room for more types
    u8 medals[MEDALS], season;
} Save;
#define HEAD 12                                             // magic, seq and sum
typedef union { Save s; u32 w[SLOT / 4]; } Copy;
_Static_assert(sizeof(Save) <= SLOT && NUM_SIGHT <= 16, "the save file");

static Copy page_, out ALIGN(32);                           // as things are; and what is being written
static char *saveFile;                                      // NULL: there is no card
static int *eye;
static u32 kept;                                            // the sum of what is on the card
static bool soon, failed;
enum { S_IDLE, S_BUSY, S_GOOD, S_BAD };
static volatile u8 saveJob;

static u32 sumOf(const Copy *c) { u32 h = 2166136261u; for (int i = HEAD / 4; i < SLOT / 4; i++) h = (h ^ c->w[i]) * 16777619u; return h; }
static u32 seal(u32 sum, u32 seq) { return sum ^ seq * 2654435761u; }

static u32 gather(void)
{
    Save *s = &page_.s;
    if (!mpOn) {                                            // (flying together, the plan is somebody else's)
        s->field = fieldId(&airfields[setup.field]);
        s->mission = setup.mission; s->ac = setup.ac; s->end = setup.end; s->sky = setup.sky; s->now = setup.now; s->wx = setup.wx;
    }
    s->assist = setup.assist; s->invert = setup.invert;
    s->view = *eye; s->music = optMusic; s->tips = optTips; s->radio = optRadio; s->fail = optFail;
    memcpy(s->album, album, NUM_SIGHT);
    s->raids = fight.best;
    s->log = logbook;
    s->race = raceBook;
    s->armed = 1; memcpy(s->racks, racks, sizeof racks);
    memcpy(s->medals, medals, MEDALS);
    s->season = optSeason;
    return sumOf(&page_);
}

static void spread(void)                                    // the other way round; nothing in the file is taken on trust
{
    const Save *s = &page_.s;
    #define TAKE(to, from, n) do { if ((from) < (n)) to = from; } while (0)
    TAKE(setup.mission, s->mission, NUM_MISSION); TAKE(setup.ac, s->ac, NUM_AIRCRAFT); TAKE(setup.end, s->end, 6);
    TAKE(setup.sky, s->sky, NUM_SKY); TAKE(setup.wx, s->wx, NUM_WEATHER); TAKE(setup.assist, s->assist, 3); TAKE(*eye, s->view, 4);
    setup.now = s->now != 0; setup.invert = s->invert != 0;
    optMusic = s->music; optTips = s->tips; optRadio = s->radio; optFail = s->fail;
    for (int i = 0; i < numAirfields; i++) if (fieldId(&airfields[i]) == s->field) setup.field = i;
    for (int i = 0; i < NUM_SIGHT; i++) album[i] = CLAMP(s->album[i], 0, 3);
    fight.best = s->raids > 0 ? s->raids : 0;
    logbook = s->log;
    raceBook = s->race;
    raceCheck();
    if (s->armed) memcpy(racks, s->racks, sizeof racks);
    rackCheck();
    memcpy(medals, s->medals, MEDALS);
    TAKE(optSeason, s->season, NUM_SEASON + 1);
    planCheck();
}

void saveOpen(int *view)
{
    eye = view;
    if (!fatInitDefault()) return;                          // (done already, if the ROM itself is read from the card)
    char *dir = fatGetDefaultCwd();
    if (!dir) return;
    saveFile = malloc(strlen(dir) + sizeof SAVE_FILE + 1);
    if (saveFile) sprintf(saveFile, "%s%s" SAVE_FILE, dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/");
    free(dir);
    int fd = saveFile ? open(saveFile, O_RDONLY) : -1;
    if (fd < 0) return;                                     // the first time
    for (int i = 0; i < 2; i++) {
        if (lseek(fd, i * SLOT, SEEK_SET) < 0 || read(fd, &out, SLOT) != SLOT || out.s.magic != MAGIC) continue;
        u32 sum = sumOf(&out);
        if (out.s.sum != seal(sum, out.s.seq) || (page_.s.magic && out.s.seq < page_.s.seq)) continue;
        page_ = out;
        kept = sum;
    }
    close(fd);
    if (page_.s.magic) spread();
}

static void writeOut(void)                                  // by the loader
{
    int fd = open(saveFile, O_RDWR | O_CREAT, 0666);
    bool ok = fd >= 0 && lseek(fd, (out.s.seq & 1) * SLOT, SEEK_SET) >= 0 && write(fd, &out, SLOT) == SLOT;
    if (fd >= 0 && close(fd)) ok = false;
    saveJob = ok ? S_GOOD : S_BAD;
}

static bool post(u32 sum)
{
    if (saveJob != S_IDLE) return false;
    out = page_;
    out.s.magic = MAGIC;
    out.s.seq = page_.s.seq ? page_.s.seq + 1 : 2;          // (the first copy goes to the start of the file)
    out.s.sum = seal(sum, out.s.seq);
    saveJob = S_BUSY;
    if (!worldErrand(writeOut)) { saveJob = S_IDLE; return false; }
    return true;
}

static u32 at, seen, delay = 30;
static void settled(void)                                   // has the last one been dealt with?
{
    if (saveJob == S_GOOD) { page_.s.magic = MAGIC; page_.s.seq = out.s.seq; kept = sumOf(&out); failed = false; delay = 30; saveJob = S_IDLE; }
    else if (saveJob == S_BAD) { failed = true; delay = 600; at = g_vblanks; saveJob = S_IDLE; }        // no hurry to try again
}

void saveStep(bool idle)
{
    if (!saveFile) return;
    settled();
    if (saveJob != S_IDLE || g_vblanks - at < delay || !(idle || soon)) return;
    at = g_vblanks;
    u32 sum = gather();
    if (sum == kept) { soon = false; return; }
    if (!soon && sum != seen) { seen = sum; return; }       // the player is still choosing: once it stays the same for a moment
    if (post(sum)) soon = false;
}

void saveSoon(void) { soon = true; }
void saveFlush(void)
{
    if (!saveFile) return;
    for (int i = 0; i < 60 && saveJob == S_BUSY; i++) cothread_yield_irq(IRQ_VBLANK);
    settled();
    u32 sum = gather();
    if (sum != kept) post(sum);
}
void saveEnd(bool last)                                     // the game is being left: see that everything is on the card
{
    if (last) saveFlush();
    for (int i = 0; i < 240 && saveJob == S_BUSY; i++) cothread_yield_irq(IRQ_VBLANK);
}

const char *saveTrouble(void) { return !saveFile ? "no SD card" : failed ? "card error" : NULL; }
