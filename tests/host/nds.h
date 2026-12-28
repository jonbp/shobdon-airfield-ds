// Just enough of libnds to build parts of the game on this computer: see tests/traffic_test.c
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;
typedef struct { u16 px, py; } touchPosition;
#define BIT(n) (1 << (n))
#define RGB15(r, g, b) ((r) | (g) << 5 | (b) << 10)
#define ALIGN(n) __attribute__((aligned(n)))
#define inttof32(n) ((n) << 12)
extern volatile u32 hardware;                               // whatever is sent to the 3D engine
#define GFX_COLOR hardware
#define GFX_BEGIN hardware
#define GFX_VERTEX16 hardware
#define GFX_TEX_FORMAT hardware
#define MATRIX_PUSH hardware
#define MATRIX_POP hardware
#define MATRIX_SCALE hardware
#define glPolyFmt(x) (hardware = (x))
#define GL_QUADS 1
#define GL_RGB16 3
#define POLY_ALPHA(n) (n)
#define POLY_ID(n) (n)
#define POLY_CULL_NONE 0
#define POLY_FOG 0
