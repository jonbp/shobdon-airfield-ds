// The flights that the top screen shows while nobody presses START.
#pragma once
#include "game.h"

void demoNext(void);                    // set up the next scene, with the screen dark
bool demoStep(int vb);                  // fly it and place the camera; false once it has been shown
void demoEnd(void);                     // leave at once, with the setup as it was; does nothing if there is no scene
