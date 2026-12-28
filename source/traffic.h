// Other aircraft, at every airfield and on their way from one to another, and the radio.
#pragma once
#include "game.h"

extern bool optRadio;
typedef struct {
    bool on;
    u8 type, kind;                                          // kind: 0 with a pilot (traffic.c), 2 glider in a thermal; 3 and 4: race.c
    char name[16];
    float t;                                                // its own clock
    float dodge;                                            // keeping clear of the player
    float x, y, z, hdg, bank, pit;
    float cx, cz;                                           // glider: middle of the thermal, relative to the drifting air
} Plane;
#define MY_REG "G-DS"
extern const char *const kindOf[NUM_AIRCRAFT];              // "Cessna"
void planeDraw(const Plane *p, int i);                      // i: any number, so that they do not all flash at once
float trafficGround(float x, float z);                      // height of the airfield at Shobdon there
void trafficSay(const char *s);                             // on the radio
void *trafficRoom(int bytes);                               // for a mission without fights: memory, all zero, until the next flight
void trafficStart(void);                                    // for the current setup; call while the screen is dark
void trafficEnd(void);                                      // back to the flight plan: gives back what memory it has
void trafficStep(float dt);
void trafficDraw(void);
bool trafficBlip(int i, float *x, float *z, float *heading, const char **name);      // for the map; false = no more. x > 1e8: not flying today
void trafficHoop(int n);                                    // the player has just passed hoop n of the first circuit
void trafficMayday(void);                                   // the player's engine has failed
const char *radioText(void);                                // the call to show now, or NULL
