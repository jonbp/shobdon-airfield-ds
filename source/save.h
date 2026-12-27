// Settings, the logbook, the album and the best scores, in a small file next to the ROM.
#pragma once
#include "common.h"

void saveOpen(int *view);               // reads what there is.  Once, when the airfields are known; view: the camera the player likes, kept as well
void saveStep(bool idle);               // every frame.  idle: nobody is flying, so whatever has changed can be written
void saveSoon(void);                    // write in the middle of a flight: something has happened that would be a pity to lose
void saveEnd(bool last);                // the game is being left: wait until nothing is being written, with `last` after saving once more
void saveFlush(void);                   // now, if there is anything new, without waiting for the player to make up their mind
const char *saveTrouble(void);          // why nothing is being kept, or NULL
