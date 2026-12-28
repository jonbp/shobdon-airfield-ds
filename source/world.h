#pragma once
#include "common.h"

typedef struct {
    s16 h[25];                          // 1/32 m
    u8 light[25];
    u8 flags;                           // bit 0: airfield nearby -> refine early
    s16 hmin, hmax;
} Mesh;

// ---------------------------------------------------------------- trees and buildings
// They have their own stream, separate from the ground pictures: a building stands as soon as its chunk is near, whether
// or not the picture beneath it has arrived.
enum { OBJ_BROAD, OBJ_CONIFER, OBJ_BUSH, OBJ_HOUSE, OBJ_BARN, OBJ_CHURCH, OBJ_BLOCK, OBJ_SHED };
#define MAX_BLD  88                     // same limits as tools/map/build_world.py
#define MAX_TREE 34
typedef struct {                        // lengths in 1/32 m, positions from the chunk's NW corner
    s16 x, z, y[2];                     // y: ground height on the 512 m and on the 1024 m mesh
    s16 ax, az, bx, bz;                 // half the length and half the width, as vectors
    s16 eave, ridge, sink;              // heights above y (ridge = eave: flat roof); depth of the foundations
    u8 far;                             // drawn up to this distance, 16 m units
    u8 us, vs, tv;                      // texture repeats along the sides, the ends and up the walls
    u8 wall, roof;                      // rows of the colour tables in textures.h
    u8 ori;                             // direction of the length, 32 = full circle
    u16 vbase;                          // texel at the bottom of the foundations
} Bld;
typedef struct { s16 x, z, y[2]; u8 type, h, var, far; } Tree;
typedef struct {
    Bld b[MAX_BLD];                     // furthest visible first; one cache line each
    Tree t[MAX_TREE];
    s32 id;                             // chunk j * 320 + i, or -1 while empty or loading
    u8 nb, nt;
    s16 top;                            // highest point, 1/32 m
} ObjSlot;
#define OWIN 10                         // a window of 10 x 10 chunks that follows the camera
const ObjSlot *objectsAt(int ci, int cj);       // the chunk's objects, or NULL if they are not loaded

typedef struct {
    s16 region;                         // region slot, -1 = free
    u8 node;                            // 0..84 inside the region
    u32 used, wanted;                   // frame stamps
} TexSlot;

#define NODE_L0(i, j) ((j) * 8 + (i))
#define NODE_L1(i, j) (64 + (j) * 4 + (i))
#define NODE_L2(i, j) (80 + (j) * 2 + (i))
#define NODE_L3       84

#define NTEX   51                       // 128x128x4bpp slots
#define NTEX4  28                       // 64x64x4bpp slots for level 4
#define VRAM_STATIC 0x00000             // 48 KiB of object textures
#define VRAM_L4     0x0C000
#define VRAM_TEX    0x1A000
#define PAL_STATIC  0                   // palette index (x32 bytes): 0..63 objects
#define PAL_DIGIT_TAR   62              // runway numerals on tarmac / on grass
#define PAL_DIGIT_GRASS 63
#define PAL_L4      64
#define PAL_TEX     96
#define PAL_RAW     256                 // the same again as they come from the card, in the colours of summer: see worldSeason()

extern TexSlot texSlot[NTEX];
extern Mesh *l4mesh;                    // 400 entries
#define FARCOL 81
extern u16 farCol[FARCOL * FARCOL];     // map colour every 2048 m, for ground whose picture has not arrived
u16 farShade(int x, int z, int light);  // the same, lit; x and z in 128 m steps from the NW corner

bool worldInit(void);
bool worldStart(void);                  // after everything else has been set up: starts the loader with the memory that is left
void worldAhead(float vx, float vz);    // how the camera is moving, m/s: scenery is read ahead along this line
void worldFrame(void);                  // start of frame: take in what the loader has finished and give it new work
void worldVBlank(bool hidden);          // upload finished pictures: right after the vblank, or any time if nothing is on show
bool worldSettled(void);                // everything the last picture asked for is here
void worldHurry(bool on);               // loading screen: let the loader have the processor first
void worldStop(void);                   // the game is being left: nothing more is read from the card
void worldShare(bool lend);             // give up half of the memory for scenery, for the wireless link and the others' aircraft; and take it back
bool worldSeason(void);                 // is it another season by now?  Then everything takes on its colours in the next few frames
void worldRest(void);                   // give way to the loader for a moment (while hurrying)
bool worldErrand(void (*what)(void));   // the loader does this between two reads, so that nobody else waits for the card; false: it still has another to do

int regionSlot(int ri, int rj, int dist);       // loaded region slot or -1 (and asks for it)
const Mesh *regionMesh(int slot, int node);
int nodeTexture(int slot, int node);    // resident texture slot or -1
int l4Texture(int idx);
// prio: smaller is more urgent; from PRIO_IDLE up it only keeps the surroundings ready and displaces nothing in view
#define PRIO_IDLE 4096
void requestTex(int slot, int node, int prio);
void requestL4(int idx, int prio);

// Height of the finest loaded terrain mesh; also returns the surface slope if n != NULL.
float groundHeight(float x, float z, vec3 *n);
int groundOn(int x, int z, int level);  // the same on the mesh of one level, as it is drawn far away; whole metres, x and z from the NW corner

// Moving map: fetches a chunk's 128x128 4bpp picture into `out`.  False if the loader is busy: ask again next frame.
// mapTileDone() (panel.c) is called when it has arrived.
bool worldMapTile(int tag, int level, int ci, int cj, u8 *out8k);
void mapTileDone(int tag, int level, int ci, int cj, const u16 *pal, bool ok);

int lztDecompress(const u8 *in, u8 *out, int n);
