// Baling out: airmen who tumble clear, open their parachutes and drift down on the wind.
#pragma once
#include "flight.h"

void bailClear(void);
void bailJump(fvec at, fvec v, fvec up, float freeFall, bool ours);     // freeFall: seconds before the parachute; ours: the camera goes with this one
void bailStep(float dt);
void bailDraw(void);
bool bailCamera(float dt, fvec wreck, fvec *eye, fvec *look);            // follows our own pilot, with the wreck beyond; false while still in the aircraft
bool bailWatch(float dt, fvec *eye, fvec *look);                        // a look at the latest of the others; false if there is nobody
int bailStage(void);                                                    // of our own pilot: 0 not out yet, 1 falling, 2 parachute open, 3 on the ground for a moment
