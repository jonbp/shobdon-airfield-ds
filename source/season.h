// The four seasons: the map was drawn in summer, and every colour of the landscape goes through seasonal() on its way to the screen.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { SPRING, SUMMER, AUTUMN, WINTER, NUM_SEASON };
extern int season;                      // the one on show
extern uint8_t optSeason;               // the player's choice: 0 = by the calendar, 1 + SPRING ..
extern const char *const seasonName[NUM_SEASON + 1];        // of optSeason
bool seasonNew(void);                   // looks at the calendar; true if it is another one from now on, and the scenery has to be coloured again
uint16_t seasonal(uint16_t c);          // a colour of the summer landscape as it is now
