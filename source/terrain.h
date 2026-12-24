#pragma once
#include "common.h"
void terrainPlan(void);                 // only ask for the scenery this camera needs; draws nothing
void terrainDraw(void);                 // also fills the list used by terrainObjects()
void terrainObjects(void);              // draw this last: it takes what the rest of the picture has left over
void terrainBudget(int total, int obj); // after each frame: microseconds spent on all of it, and on terrainObjects()
extern int objRange;                    // how far out buildings stand, 256 = full distance
extern int lodScale;                    // 256 = default detail
extern int statLeaves, statVisible;
