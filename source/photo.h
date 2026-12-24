// Real landmarks, and the Sightseeing mission: find them and photograph them.
#pragma once
#include "game.h"

#define NUM_SIGHT 12
extern u8 album[NUM_SIGHT];                 // best picture of each since the DS was switched on: 0 none, else 1..3 stars
static inline bool photoOn(void) { return setup.mission == M_PHOTO; }
int photoCount(void);                       // places in the album
void photoStart(void);
void photoStep(float dt);
bool photoTarget(Target *t);                // where the arrow points
bool photoWants(void);                      // still busy with a place: do not talk about landing
void photoNext(void);                       // choose another place
bool photoRaise(bool up, bool other, float dt);    // camera to the eye while Y is held on its own; false if there is nothing near enough
bool photoLens(void);                       // it is there now
bool photoView(float dt, fvec *eye, fvec *look);
void photoShoot(void);
int photoTip(char *b, int n);               // returns the tone, -1 = nothing to say
void photoFrame(void);                      // the viewfinder
void sightsDraw(void);                      // the landmarks themselves, in every mission
int sightClear(int x, int z, int size);
bool sightCovers(int i, int x, int z);
bool sightHit(float x, float y, float z);
const char *sightName(int i);
bool sightBlip(int i, float *x, float *z, int *stars);
