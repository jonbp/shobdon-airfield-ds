#pragma once
#include "common.h"
#include "flight.h"

// ---------------------------------------------------------------- airfields
typedef struct { float ax, az, bx, bz; u16 width10; u8 lo, hi, grass, pad; u16 pad2; } Runway;
typedef struct {
    char name[16], code[6];
    u8 nrw, nst;
    float x, z, p0, p1, p2;             // centre and ground plane
    s16 elev;                           // ft
    u16 first;                          // first structure
    Runway rw[3];
} Airfield;
typedef struct { s16 x, z, hl, hw, ang, h, rise; u16 wall, roof; u8 kind, var; } Struct;       // var: see add() in tools/assets/build_assets.py
int airfieldHangars(const Airfield *a, fvec *at, int max);     // the middle of each roof, largest first
extern Airfield *airfields;
extern int numAirfields;

typedef struct { u16 x, z; u8 rank; char name[19]; } Place;    // 4 m units from the NW corner
extern Place *places;
extern int numPlaces;

// ---------------------------------------------------------------- weather
typedef struct {
    const char *name;
    u8 windKt, gustKt, turb, cover;     // cover: cloud density 0..15
    float thermal;                      // peak lift, m/s
    s16 windFrom;                       // degrees; -1 = straight down the runway, -2 = across it
    u16 vis, base;                      // how far you can see, m (0 = as far as the time of day allows); height of a solid cloud layer, m
    u8 rain;                            // 0 none .. 3 heavy
    const char *note;                   // for the flight plan
} Weather;
extern const Weather weathers[];
#define NUM_WEATHER 8
const Weather *weatherAt(int idx);      // as it is at this time of year: rain falls as snow in winter
enum { WX_MIST = 5, WX_LOW, WX_RAIN };
#define NUM_SKY 4
typedef struct { const Weather *w; float dir, vx, vz, driftX, driftZ, t, base, top; } WeatherState;      // base, top: the solid cloud layer (0 = none)
extern WeatherState wx;
void weatherInit(int idx, float runwayHeading, float lowest);     // lowest: the solid layer must stay above this, m
void weatherStep(Flight *f, float dt);  // wind, gusts, thermals, ridge lift

// ---------------------------------------------------------------- drawing
bool sceneInit(void);
void skySelect(int idx, int weather);
extern float cloudDepth;                // 0 = in the clear .. 1 = the camera sees nothing but cloud
bool aboveCloud(void);                  // the camera is over the solid layer: nothing of the ground to be seen
extern u32 sceneClock;                              // counts screen refreshes like g_vblanks, but stops while the game is paused
void rainDraw(float vx, float vy, float vz);        // velocity of the camera
void cameraBegin(void);                 // matrices, light, fog registers
void skyDraw(void);
void worldEdgeDraw(void);               // plain country beyond the edge of the map
void cloudsDraw(void);
bool cloudNear(float x, float z, float *cx, float *cz, float *size);         // the closest cloud, if there is one within a few miles
void airfieldsDraw(void);
void nightLights(void);                 // towns and villages after dark
void sceneSun(u16 colour);              // the light on the models; 0: as it should be
void aircraftDraw(const Flight *f, int type, bool shadow);
void landmarkDraw(int model, float x, float y, float z, float heading);        // buildings: four times the scale of the aircraft
void loadModelMatrix(float x, float y, float z, fvec r, fvec u, fvec f);      // 1.0 = 4 m
void foeDraw(int model, float x, float y, float z, fvec r, fvec u, fvec f, bool props, int alpha);      // somebody else's aircraft; -1 and down: the types that come from the card, if it is the one the player has; alpha: 31 = solid
bool craftHold(int slot, int ac);        // flying together: keeps the model of another player's aircraft in memory; slot 0..3
void craftDrop(void);
void shipDraw(int slot, int ac, bool up, float x, float y, float z, fvec r, fvec u, fvec f, bool props, float ground);        // ground: its height below, or 1e9 when that is far down
void airmanDraw(int part, float x, float y, float z, fvec r, fvec u, fvec f, float wide, float tall);      // 0 tumbling, 1 in the harness, 2 the parachute
void modelDraw(int model, float x, float y, float z, float heading);
void gateDraw(float x, float y, float z, float heading, float radius, bool active);
void winchDraw(const Flight *f);
void headupDraw(const Flight *f);       // the fighter's head-up display, seen from its cockpit

const Airfield *nearestAirfield(float x, float z, float *dist);
// Runway test: returns the runway index at (x, z) on airfield a, or -1; margin in metres.
int runwayAt(const Airfield *a, float x, float z, float margin);
bool obstacleHit(float x, float y, float z, float radius);
float runwayHeading(const Runway *r);   // heading when landing on the `lo` end, radians
