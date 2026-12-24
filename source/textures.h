#pragma once
#include "common.h"

enum {
    TEX_TREE_BROAD, TEX_TREE_CONIFER, TEX_BUSH, TEX_HOUSE_WALL, TEX_HOUSE_WHITE, TEX_ROOF, TEX_BARN,
    TEX_HANGAR_WALL, TEX_HANGAR_DOOR, TEX_TOWER, TEX_CHURCH, TEX_RUNWAY, TEX_GRASS, TEX_DIGITS, TEX_CLOUD, TEX_OFFICE, TEX_SHED, TEX_OVERCAST,
    TEX_COUNT, TEX_NONE = TEX_COUNT
};
typedef struct { u32 fmt; u16 pal, w, h; } TexInfo;
extern TexInfo texInfo[TEX_COUNT + 1];      // last entry = untextured

// 16-colour texture, repeat in both directions, colour 0 transparency added per texture
#define TEXFMT(addr, w, h) (((addr) >> 3) | (__builtin_ctz(w) - 3) << 20 | (__builtin_ctz(h) - 3) << 23 | GL_RGB16 << 26)

bool texturesInit(void);
void objReset(void);                     // forget the cached texture binding
void setObjTex(int id);
// Town buildings: colours for the current light, worked out once by skySelect()
typedef struct { u8 tex; u16 lit[4], plain[4]; } WallCol;   // lit: over the texture, plain: without it; 0 = shaded side .. 3 = sunlit
typedef struct { u8 tex; u16 lit[2], plain[2]; } RoofCol;
extern WallCol wallCol[16];
extern RoofCol roofCol[10];
extern u16 leafCol[4];
extern u8 dirShade[32];                  // light on a wall that faces this way (32 = full circle from east through south)
