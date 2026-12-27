// Other aircraft around Shobdon, and the radio.
#pragma once
#include "game.h"

extern bool optRadio;
void trafficStart(void);                                    // for the current setup; call while the screen is dark
void trafficStep(float dt);
void trafficDraw(void);
bool trafficBlip(int i, float *x, float *z, float *heading, const char **name);      // for the map; false = no more. x > 1e8: not flying today
void trafficHoop(int n);                                    // the player has just passed hoop n of the first circuit
void trafficMayday(void);                                   // the player's engine has failed
const char *radioText(void);                                // the call to show now, or NULL
