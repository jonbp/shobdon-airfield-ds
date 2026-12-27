#pragma once
#include "flight.h"
#include "common.h"
bool panelInit(void);
void panelEnter(const Flight *f, const Controls *c);    // show the instruments
void panelDraw(const Flight *f, const Controls *c);
void panelPress(int key);                               // light a key up briefly: 0..5 on the panel, 8..11 under the map
void mapEnter(void);
void mapKeep(const Flight *f);                          // while the map is closed: keeps its surroundings loaded
void mapDraw(const Flight *f, int zoomDelta);
bool mapPoint(int px, int py, float *x, float *z);      // the place under the stylus; false: not on the map
void radioEnter(void);                                  // flying together: what to say to the others
void radioDraw(void);
void radioPick(int d);
int radioChosen(void);
int radioTouch(int px, int py);
