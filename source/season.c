// Seasons: see season.h.  There is one set of pictures, 425 MB of it.  What changes is the sixteen colours that go with each: what
// grows can be told from its colour, so grass, crops, woods and bare earth each turn into what they are at that time of the year.
#include <time.h>
#include "season.h"
#define COLD __attribute__((cold))

int season = SUMMER;
uint8_t optSeason;
const char *const seasonName[NUM_SEASON + 1] = {"By the date", "Spring", "Summer", "Autumn", "Winter"};

COLD bool seasonNew(void)
{
    int s = optSeason - 1;
    if (s < 0 || s >= NUM_SEASON) {
        time_t t = time(NULL);
        s = (localtime(&t)->tm_mon + 10) % 12 / 3;          // from the first of March, June, September and December
    }
    if (s == season) return false;
    season = s;
    return true;
}

enum { WOOD, GRASS, CROP, EARTH, GREY, KINDS };
// What each of them turns into: red, green and blue as sixteenths of how bright it is, something on top, and how far to go that way (sixteenths)
typedef struct { uint8_t r, g, b, add, mix; } Tone;
static const Tone tone[NUM_SEASON][KINDS] = {
    [SPRING] = {{18, 25, 7, 0, 12}, {12, 20, 7, 0, 9}, {10, 18, 7, 0, 11}},                                        // fresh leaves, and the corn still green
    [AUTUMN] = {{33, 19, 6, 0, 14}, {16, 17, 8, 0, 6}, {18, 16, 9, 0, 9}},                                        // woods and hedges turn, the harvest is in
    [WINTER] = {{11, 12, 12, 3, 14}, {4, 5, 6, 25, 14}, {4, 5, 6, 24, 14}, {5, 6, 7, 19, 11}, {9, 10, 11, 3, 8}},   // bare trees and dark lanes in the snow
};

static int toward(int v, int to, int mix) { v += ((to > 31 ? 31 : to) - v) * mix / 16; return v; }

uint16_t seasonal(uint16_t c)
{
    if (season == SUMMER) return c;
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, y = (r * 5 + g * 9 + b * 2) >> 4, k;
    if (b > r + 3 && b > g - 1) return c;                   // water
    if (g - r >= 2 && g - b >= 2) k = GRASS;
    else if (g - b < 3) k = GREY;
    else k = r - g >= 3 ? EARTH : CROP;
    Tone t = tone[season][k];
    if (k == GRASS) {                                       // the darker, the more of it is trees and hedges
        const Tone *w = &tone[season][WOOD];
        int f = y < 8 ? 0 : y > 12 ? 4 : y - 8;
        #define MIX(m) t.m = (t.m * f + w->m * (4 - f)) / 4
        MIX(r); MIX(g); MIX(b); MIX(add); MIX(mix);
        if (b >= r) t.mix = season == WINTER ? 5 : 0;       // evergreens
    }
    r = toward(r, (y * t.r >> 4) + t.add, t.mix);
    g = toward(g, (y * t.g >> 4) + t.add, t.mix);
    b = toward(b, (y * t.b >> 4) + t.add, t.mix);
    return r | g << 5 | b << 10;
}
