// Shobdon Airfield DS - shared definitions
#pragma once
#include <nds.h>
#include <stdbool.h>
#include <stdint.h>

// World space: x = east, y = up, z = south.  Positions are s32 with 12 fractional
// bits, in metres (+-524 km).  One GL unit is 16 m, so GL 20.12 = position >> 4.
typedef struct { s32 x, y, z; } posfx;
typedef struct { float x, y, z; } vec3;

#define FX(m)        ((s32)((m) * 4096.0f))
#define FX2F(v)      ((float)(v) * (1.0f / 4096.0f))
#define WORLD_HALF   81920              // metres
#define REGIONS      40
#define CHUNK_M      512
#define CLAMP(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
#define KT(ms)       ((ms) * 1.943844f)
#define FT(m)        ((m) * 3.280840f)
#define DEG          57.29578f

extern u32 g_frame;                     // rendered frames
extern volatile u32 g_vblanks;

// ---------------------------------------------------------------- camera
typedef struct {
    posfx pos;
    s32 r[3], u[3], b[3];               // right / up / back in world space, 4.12
    s32 mx, my, mz;                     // position in whole metres
    int fovScale;                       // 4096 = normal lens
    s32 side[3], top[3];                // right and up without the bank: for pictures that stand in the world
} Camera;
extern Camera cam;

// ---------------------------------------------------------------- lighting / time of day
typedef struct {
    u16 fog, zenith, mid;               // sky colours
    u16 sun, ambient;                   // light colours
    s16 sunDir[3];                      // direction the light travels, 4.12 world space
    u8 fogStart;                        // km * 10
    u8 night;                           // lights on
    const char *name;
} SkyDef;
extern const SkyDef skies[];
extern const SkyDef *sky;               // the chosen one, toned down to suit the weather
extern u16 lightLut[32];                // terrain vertex light -> BGR555
extern u16 objTint;                     // tint for unlit billboards / walls
u16 mulColour(u16 a, u16 b);

// ---------------------------------------------------------------- polygon budget
extern int polyCount;                   // running estimate for the current frame
#define POLY_LIMIT 1980
