// The airship: 230 m of it, slow, with guns and a hangar of its own.  Shape and drawing are here; combat.c flies it, and treats its parts as raiders.
#pragma once
#include "common.h"
#include "flight.h"

enum { SHIP_AFT, SHIP_MID, SHIP_FORE, SHIP_BAY, SHIP_LEFT, SHIP_RIGHT, SHIP_TOP, SHIP_BELLY, SHIP_PARTS };     // three gas cells, the hangar, two engines, two guns
typedef struct {
    bool on, falling, down;             // down: on the ground, burnt out
    u8 gone;                            // a bit for every part that has been shot to pieces
    float x, y, z, hdg, pit, speed, sink, t;
    fvec f, r, u, v;
} Airship;
extern Airship giant;

void giantAxes(void);                    // after moving it
fvec giantAt(float right, float up, float ahead);        // from metres on board to the world
fvec giantPart(int part);
float giantGap(fvec p);                  // from p to its skin, m
float giantPartGap(int part, fvec p);
int giantHit(fvec p);                    // which part is hit there; -1: outside
void giantDraw(float depth);
