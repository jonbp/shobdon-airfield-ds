#pragma once
#include "common.h"
void terrainPlan(void);                 // only ask for the scenery this camera needs; draws nothing
void terrainDraw(void);                 // also fills the list used by terrainObjects()
void terrainObjects(void);              // draw this last: it takes what the rest of the picture has left over
void terrainBudget(int total, int obj); // after each frame: microseconds spent on all of it, and on terrainObjects()
extern int objRange;                    // how far out buildings stand, 256 = full distance
extern int lodScale;                    // 256 = default detail
extern int statLeaves, statVisible;
bool visible(s32 x, s32 y, s32 z, s32 radius);      // is any of this ball in the picture?  Metres; after terrainDraw()
#define LM 96
extern u8 lmap[LM][LM];                 // how coarsely each square of 512 m has been drawn, 0..4; 4 beyond this window
extern int lmx, lmz;                    // the square of lmap[0][0], from the NW corner
