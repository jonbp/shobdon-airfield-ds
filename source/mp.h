// Flying together: up to four players over local wireless (net.h), and in a fight up to eight CPU pilots, whom the host flies.
//
// Everybody flies their own aircraft and tells the others where it is.  A round counts where it was fired: the console of whoever fired
// it decides that it struck, and tells the victim, who decides what that did.  The score is the host's.
#pragma once
#include "game.h"
#include "net.h"

#define MP_CPU 4                        // slots: 0..3 the players, from here on the CPU pilots
#define MP_SLOTS 12
#define MP_MAXCPU (MP_SLOTS - MP_CPU)
#define MP_NONE 255
enum { SF_ON = 1, SF_FIRE = 2, SF_GEAR = 4, SF_GROUND = 8, SF_DYING = 16, SF_SMOKE = 32, SF_AWAY = 64 };      // AWAY: in a menu, or loading

typedef struct {
    u8 flags, ac, team;
    float x, y, z, hdg, pit, bank;      // where to draw it
    float gx, gy, gz, ex, ey, ez;       // where it was last said to be, carried on from there; and what is left of the last correction
    float th, tp, tb;                   // the attitude it is turning to
    fvec v, f, r, u;
    float hurt;                         // percent
    u32 heard;
    char name[12];
    u8 kills, losses;
} Ship;
extern Ship ship[MP_SLOTS];             // our own slot only has the name, the side and the score

enum { MP_LOBBY, MP_FLYING, MP_OVER };
typedef struct {                        // decided by the host, sent with every packet
    u8 phase, round;
    u8 fight, rivals;                   // free flight or a fight; everybody together, or two sides
    u8 cpus, goal;                      // CPU pilots (against rivals: on each side); aircraft to shoot down
    u8 field, end, sky, wx;
    u8 score[2], winner;                // of the blue and of the red side
    u16 clock;                          // seconds since the start
} MpGame;
extern MpGame mpGame;
extern bool mpOn;                       // connected, or waiting for others to connect
extern const u16 mpColour[NET_PLAYERS]; // smoke, marks on the map
extern const char *mpTrouble;           // why the link was given up, for the menu

bool mpOpen(bool host);                 // starts the link
void mpClose(void);                     // leaves; the flight plan is as it was
void mpStart(void);                     // host: off we go, or once more
void mpLobby(void);                     // host: back to the lobby, everybody
static inline bool mpHost(void) { return netState == NET_HOST; }
void mpCopyPlan(void);                  // host: the flight plan becomes the game; the others: the game becomes the flight plan
void mpFrame(float dt);                 // every frame, whatever is on the screen
enum { MP_STAY, MP_GO, MP_BACK, MP_GONE };      // begin or begin again / to the lobby / the link has gone
int mpWants(void);                      // asked once a frame; the answer is forgotten after that
void mpAgain(void);                     // we need a new aircraft

int mpPlayers(void);
const char *mpName(int slot);           // "Ben", "Red 2"
int mpTeam(int slot);
bool mpFriend(int slot);                // on our side
void mpPlace(float *along, float *across, bool *turn);      // where to start, m from the usual place
void mpFlags(bool away);                // for the others: we are not at the controls

void mpText(const char *text, int tone);    // on the top screen, where the radio calls are
const char *mpShown(void);
void mpHit(int victim, int by, float n);    // one of ours, or of our CPU pilots, has struck
void mpDown(int victim, int by);            // an aircraft we decide about is lost; by: MP_NONE for the ground
void mpLanded(const Airfield *a, int points);
void mpCrashed(void);
void mpJoinIn(void);                    // the others are flying already: so do we

// signals
#define MP_PHRASES 10
const char *mpPhrase(int i);
void mpSay(int i);
void mpFlare(void);                     // "here I am"
extern bool mpSmoke;                    // coloured smoke
void mpMark(float x, float z);          // a place for everybody to meet at
void mpFollow(void);                    // the arrow: airfields, one of the others, the meeting point
const char *mpFollowed(void);
bool mpTarget(Target *t);               // false: the usual
bool mpBlip(int i, float *x, float *z, float *heading, const char **name, bool *flash);     // friends, for the map; false = no more
bool mpSpot(float *x, float *z);        // the meeting point
void mpDraw(void);
