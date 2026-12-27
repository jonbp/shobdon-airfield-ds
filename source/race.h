// The King's Cup: a handicap air race, two laps round four turning points.
#pragma once
#include "traffic.h"

#define RACE_LAP 4                                          // turning points in a lap; the last one is the finishing line, above the airfield
#define RACE_TURNS (2 * RACE_LAP)
#define RACE_FIELD 6                                        // starters, with the player
extern const Gate raceCourse[RACE_TURNS];
static inline bool raceOn(void) { return setup.mission == M_RACE; }
static inline bool raceEntry(int ac) { return !aircraft[ac].glider && !aircraft[ac].jets; }

#define RACE_SLOTS 12
typedef struct { u8 course, cups; u16 best[RACE_SLOTS][RACE_TURNS]; } RaceBook;        // part of the file on the card (save.c): for every type that may enter, when each turning point was passed on the best run, 1/10 s
extern RaceBook raceBook;
void raceCheck(void);                                       // the book may be about another course, or another card's nonsense
int raceBest(int ac);                                       // the best time, 1/10 s; 0: none yet
const char *raceClock(char *b, int n, int tenths);          // "5:07.3"

void raceStart(void);                                       // slow: call while the screen is dark
bool raceStep(float dt);                                    // true: it is over, and has been for a moment
bool raceHeld(void);                                        // the flag is still up
void racePassed(int n);                                     // the player has passed turning point n
float raceTime(void);                                       // since the player's flag, s
int raceRank(void);                                         // the player's place just now, 1..
const char *raceOrdinal(int n);                             // "2nd"
int raceLap(void);                                          // 1 or 2
bool raceDone(void);                                        // the player has crossed the finishing line
bool raceRow(int place, const char **name, int *time, int *behind);        // the result, 1/10 s; name: NULL for the player.  True: this is the player
extern bool raceRecord;                                     // a new best time
void raceDraw(void);
bool raceBlip(int i, float *x, float *z, float *heading, const char **name);
