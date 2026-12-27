// The four fighting missions: raiders, guns, damage.
#pragma once
#include "game.h"

typedef struct {
    int down, total;                    // raiders shot down / in the whole mission
    int wave, waves;
    int shots, hits;                    // rounds fired and how many of them struck
    float hurt;                         // damage to our own aircraft, percent
    float heat;                         // guns, 0..1
    bool jam;                           // too hot to fire
    bool won;
    float dying;                        // seconds since we were shot down, 0 = still flying
    u8 wreck;                           // what has become of our aircraft: WRECK_
    float left;                         // seconds until the result page once the sky is clear
    bool lost;                          // `won` only says that it is over: the hangars or the Dakota are gone
    int standing;                       // defending: hangars left
    float pal;                          // escort: damage to the Dakota, percent
    int score, best;                    // endless raids; the best ever (save.c).  Against the airship score counts the fighters
    bool record;
} Fight;
extern Fight fight;
enum { WRECK_NONE, WRECK_FIRE, WRECK_DUST };               // ablaze; without fuel, or too slow for more than a bump

static inline bool isFight(int m) { return (m >= M_FIGHT && m <= M_RAIDS) || m == M_SHIP; }
static inline float combatPace(const Aircraft *a) { return CLAMP(a->vcruise * 0.0105f, 0.5f, 1); }      // how fast the others fly: from a Cessna nobody would ever catch a real Messerschmitt
static inline bool combatOn(void) { return isFight(setup.mission); }
#define NUM_HANGAR 4
void combatStart(void);
#define COMBAT_ROOM 5200
#define ROUND_ROOM 2640                 // the first part of it, which a crash leaves alone
void *combatRoom(void);                 // so many bytes, for as long as nobody fires, smokes or sends up a flare
void combatStep(float dt, int vb, bool trigger);        // once per frame, after the flight model
void combatWreck(fvec v);                               // our aircraft has hit something at this speed, whatever the mission: fire or dust
void combatAfter(float dt, int vb);                     // lets it burn on behind the result page
void combatDraw(void);                                  // raiders, tracers, smoke
void combatSight(bool cross);                           // where to aim; cross: also show where the guns point
bool combatTarget(Target *t);                           // the raider being followed
void combatNext(void);                                  // follow another one
float combatPower(void);                                // the throttle setting that suits the moment (Easy flies the power itself)
bool combatWatched(void);                               // one of them is on our tail
bool combatBlip(int i, float *x, float *z, float *heading, bool *chosen);    // for the map; false = no such raider
bool combatFriend(float *x, float *z, float *heading);  // the Dakota, for the map
void combatPlace(fvec at, float heading);               // where the escort begins, before combatStart
int combatTip(char *b, int n);
int combatPoints(void);                                 // 0..100
// scenes for the title screen (demo.c): the same aircraft and guns, but no raids, no messages, and nothing can happen to us or the Dakota
enum { CAST_109, CAST_HEINKEL, CAST_DAKOTA };
typedef struct {
    int who;
    fvec at;                            // from our own aircraft: to the right, up, ahead (m)
    float turn, speed;                  // its heading compared with ours, m/s
    float weave;                        // a fighter swings this far to either side (radians); a Heinkel with bombs: 0
    float hp;
    bool hunts;                         // a fighter that shoots at the Dakota; a Heinkel that goes for a hangar, low
} Cast;
typedef struct { fvec at, v; float hdg; bool dying; } Actor;
void combatStage(const Cast *c, int n);                 // after gameStart, with a fighting mission set, and once our own aircraft is in its place
bool combatActor(int i, Actor *a);                      // the i-th raider, -1: the Dakota.  False once it is gone.
bool combatGoal(int i, fvec *at);                       // the hangar that it is after; true once the bombs are falling
bool combatAim(fvec *dir, float *range, bool *on);      // where to point the nose to hit; on: the guns bear
// flying together (mp.c): there the raiders' slots are everybody else's, players and CPU pilots
void combatStruck(int slot, int by, float n);           // us, or a CPU pilot of ours
void combatLost(int slot);                              // somebody else has been shot down
void combatOver(bool won);
bool combatFiring(void);
bool combatLooming(void);                               // about to fly into the airship
// for the weapons (arms.c): the raiders by number
int combatFoes(void);
int combatChosen(void);                                 // the one being followed
bool foeAt(int i, fvec *at, fvec *v);                   // false: there is nobody to shoot at in that place
bool foeBig(int i);                                     // part of the airship
float foeGap(int i, fvec p);                            // from p to its skin, m
void foeHit(int i, float n, fvec at, bool counts);      // counts: as a hit, for the accuracy
void foeCold(int i, float secs);                        // slow and helpless for so long
void foePull(int i, fvec to, float step);
void combatShoot(fvec from, fvec dir, int punch);
void combatBlast(fvec p, float size);
void combatPuff(fvec p, fvec v, bool fire, float size, float life);
void billboard(int x, int y, int z, int s, bool tex);   // a square that faces the camera; s: half its size, in the units of the matrix
void combatFlare(fvec at, int player);                  // a signal in the player's colour
void combatTrail(int slot, fvec at, int player, float dt);      // coloured smoke
