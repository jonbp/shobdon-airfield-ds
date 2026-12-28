#pragma once
#include "scene.h"

enum { M_FREE, M_CIRCUIT, M_FINAL, M_TOUR, M_SOAR, M_FIGHT, M_DEFEND, M_ESCORT, M_RAIDS, M_PHOTO, M_ENGINE, M_RACE, M_SHIP, NUM_MISSION };
typedef struct { const char *name, *brief; } Mission;
extern const Mission missions[NUM_MISSION];

typedef struct {
    int mission, ac, field, end;        // end = runway * 2 + (0: lo, 1: hi)
    int sky, wx, assist, invert;
    int now;                            // the time of day goes by the console's clock: `sky` follows it
} Setup;
extern Setup setup;

#define TOUCH_ZONE (fl.ac->jets ? 600 : 350)               // m from the threshold
typedef struct {
    bool landed;
    int stars, points, sinkFpm, offCentre, fromThreshold, seconds, gates;
    bool onRunway;
    const char *line;
    int bounces, hoops;                 // hoops = how many the mission has
    bool gearUp;                        // slid in on its belly
    bool fight;                         // a dogfight: the score is in `fight` (combat.h)
    int photos;                         // sightseeing: pictures taken, and the best of each place this time (10 per star)
    u8 shot[12];
    const Airfield *stamp;              // an airfield we have never landed at before
    bool race;                          // across the finishing line: the rest is in race.h
    bool best;                          // more stars than ever before in this mission, with this much help
} Result;

extern Flight fl;
extern Controls ct;
extern Result result;
extern bool g_started, g_over;          // airborne at least once / flight finished
extern float g_time;

typedef struct { float x, z, ft; const char *name; } Gate;      // height above Shobdon, ft
#define NUM_CIRCUIT 6
extern const Gate circuit[NUM_CIRCUIT]; // the circuit at Shobdon, for runway 26

extern bool optFail;                    // the engine may stop at any time
int gameSkyNow(void);                   // the time of day at Shobdon, going by the console's clock
void gameStart(void);                   // place the aircraft for the current setup
void gameStep(int vblanks);             // advance the simulation
void gameFly(int vblanks);              // only the flight in it: no mission and no sounds
void gameTrigger(bool on);              // the guns, in a dogfight
void gameSkip(void);                    // seen enough of the parachute
void gameDrawGates(void);
void gameContinue(void);                // carry on flying after a landing
const char *gameMessage(int *pal);      // message to show now, or NULL (tone: 0 plain, 1 amber, 2 green, 3 red)
int gameAutoEnd(void);                  // into-wind runway end for the current field
bool gameFieldOk(int field);            // usable by the selected mission
bool gameLong(int ac, const Runway *r); // it can use this runway
bool gameFits(int ac, int field);       // there is a runway long enough for it, and hard enough
bool gameAcOk(int ac);                  // usable by the selected mission
int gameBase(int ac);                   // the airfield it flies from when the chosen one will not do
void gameSay(const char *s, float secs, int pal);
void gameToast(const char *s);          // one-second answer to a button press; messages wait for it
bool gameGate(int i, float *x, float *y, float *z, const char **name);      // i = 0: the next hoop, 1: the one after...
float gameGain(void);                   // height above the start, m
float gameBestGain(void);               // the most reached so far
bool gameGoalDone(void);
float gameHoopSize(void);               // as it is drawn: half its width, m
int gameHoops(int *through);             // how many the mission has, and how many have been flown through
extern const Airfield *nearField;       // nearest airfield and how far away it is, refreshed every frame
extern float nearDist;

// guidance (coach.c)
typedef struct { bool on, hoop, field; float x, y, z; char name[24]; bool mate; } Target;     // field: a whole airfield, not a runway end; mate: somebody we fly with, or the meeting point
extern Target tgt;                      // where the player should go next
extern bool optTips;
typedef struct { float t; u32 keys; bool map, radio; } YHold;     // how long Y has been held, what is pressed with it, and whether the map or the radio page is open
extern YHold yHold;                                         // main.c
extern bool airLever;                                       // main.c: glider airbrakes locked open
void coachStart(void);
void coachStay(void);                   // the player wants to go on: no talk of landing for now
void coachStep(float dt);
const char *coachTip(int *tone);        // what to do now, or NULL
u32 coachAsks(void);                    // the D-pad key to press with Y that the tip is about, or 0
const char *coachWarning(void);         // "STALL" and friends, or NULL
int coachRunway(const Airfield *a);     // the end to land on (runway * 2 + 1 for the higher number)
bool coachFinal(int *end, float *distance);    // coming in to land, lined up
int coachSpeedTone(void);               // colour cue for the airspeed

// what lasts from one flight to the next (logbook.c)
#define LOG_CRAFT 24
#define LOG_FIELD 48
typedef struct { u32 secs; u16 landings; u8 best, spare; } LogCraft;        // best: marks out of 100 for the landing itself
typedef struct { u16 id, landings; u8 best, spare; } LogField;              // id: made from its name, so that the list of airfields can change
typedef struct { LogCraft craft[LOG_CRAFT]; LogField field[LOG_FIELD]; } Logbook;       // part of the file on the card: see save.c
extern Logbook logbook;
u16 fieldId(const Airfield *a);
const LogField *logAt(const Airfield *a);                   // NULL: never landed there
int logStamps(void);                                        // how many of the airfields we have landed at
void logFly(float dt);
bool logLanding(const Airfield *a, int points);             // a: NULL if it was not on a runway.  True: the first time there
#define MEDALS 24
extern u8 medals[MEDALS];                                   // the most stars in every mission: two bits for each kind of handling
int medalStars(int mission, int assist);
bool medalWon(int stars);                                   // in the current mission.  True: more than ever before

// top-screen text (hud.c)
void hudFlight(bool marker);
void hudMenu(void);
void hudDemo(const char *name, const char *what);

void camLook(fvec eye, fvec target);    // main.c

extern const char buildDate[], buildId[], buildTools[], buildCompiler[];     // version.c

// menus
bool menuFrame(u32 down, u32 rep, const touchPosition *t);  // true when FLY is chosen
extern bool menuBack;                                       // the player has asked for the title screen
void menuEnter(void);
void planCheck(void);                                       // make sense of a setup that comes from the card
const char *planTime(char *b, int n);                       // "Dusk", or "Now (dusk)"
void planClock(void);                                       // often, while there is a plan on show: keeps up with the clock
void pauseEnter(void);
int pauseFrame(u32 down, u32 rep, const touchPosition *t);  // 0 nothing, 1 resume, 2 restart, 3 menu
void resultEnter(void);
int resultFrame(u32 down, u32 rep, const touchPosition *t); // 0 nothing, 2 again, 3 menu, 4 carry on
extern bool menuTogether;                                   // the player has asked for a flight with others: lobby.c takes over from the flight plan
void lobbyEnter(void);                                      // in place of menuEnter, while mpOn or to begin with
bool lobbyFrame(u32 down, u32 rep, const touchPosition *t); // true when the host says go
// for lobby.c: parts of the flight plan's pages
void backdrop(const char *title, const char *right);
bool pageFrame(u32 down, u32 rep, const touchPosition *t);
void pageHangar(void);
void pageField(void);
void planStep(int what, int d);
