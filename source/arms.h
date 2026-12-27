// Weapons.  Any of them can hang under any aircraft, two by two, as far as there are places for them and it can carry the weight.
#pragma once
#include "combat.h"

enum { ARM_NONE, ARM_GUNS, ARM_CANNON, ARM_ROCKET, ARM_HOMING, ARM_SWARM, ARM_BOMB, ARM_MINE, ARM_LASER, ARM_PLASMA, ARM_TESLA, ARM_FREEZE, ARM_HOLE, NUM_ARM };
#define RACKS 4                         // places under each wing, at most
typedef struct {
    const char *name, *tag, *what;      // for the page; for the top screen; what it does
    u8 kg, rounds;                      // each; 0 rounds: it runs on power, which comes back by itself
    u8 cool;                            // sixtieths of a second between two shots; from FRESH up, every shot takes a press of its own
    u8 hurt, blast;                     // damage (or damage per second), and how far from the bang, m
    u8 drain;                           // power per shot, or per second, percent
    u16 reach, speed;                   // m, m/s (0: at once)
} Arm;
extern const Arm arms[NUM_ARM];

// ---- on the ground: the plan
extern u8 racks[NUM_AIRCRAFT][RACKS];   // what hangs in each pair of places, from the inside out
int rackPairs(int ac);
int rackCarry(int ac);                  // kg
int rackLoad(int ac, int except);       // kg, without one of the pairs (-1: all of it)
bool rackFits(int ac, int pair, int arm);
void rackCheck(void);                   // after loading: nothing that does not exist or is too heavy
void rackText(int ac, char *b, int n);  // "Rockets, Laser"

// ---- in flight
void armsStart(bool all);               // all: with what hangs under the wings
void armsRefill(void);                  // half of what it had, between raids
void armsNext(int d);                   // another weapon
int armsNow(void);
int armsCount(void);                    // how many different ones there are
int armsGuns(int k, float *x);          // the k-th pair of machine guns: how far out; returns how many pairs there are
bool armsStep(float dt, bool trigger);  // true: it is for the machine guns to fire
float armsCone(float bear);             // cosine of the angle within which the one chosen will find its target
bool armsTag(char *b, int n, int *tone);        // for the top screen; false: nothing to say.  tone as for messages
int armsTip(char *b, int n, float range, float ahead, bool on);      // the same for the tips; -1: nothing special
void armsDraw(bool outside);            // what is on its way, and (outside) what still hangs there
