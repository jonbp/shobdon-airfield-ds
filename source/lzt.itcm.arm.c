// LZT decoder (see tools/map/lzt.c for the format)
#include "common.h"

int lztDecompress(const u8 *in, u8 *out, int n)
{
    const u8 *s = in;
    u8 *o = out, *e = out + n;
    while (o < e) {
        int t = *s++, l = t >> 4, m = t & 15;
        if (l == 15) { int b; do { b = *s++; l += b; } while (b == 255); }
        while (l > 0) { *o++ = *s++; l--; }
        if (o >= e) break;
        int d = *s++;
        if (d < 0xE0) d++;
        else { d = ((d & 31) << 8 | *s) + 225; s++; }
        if (m == 15) { int b; do { b = *s++; m += b; } while (b == 255); }
        m += 3;
        const u8 *c = o - d;
        if (d >= 4 && m >= 12) {                    // word copy when both ends can be aligned alike
            while (((u32)o & 3) && m) { *o++ = *c++; m--; }
            if (!((u32)c & 3)) {
                while (m >= 4) { *(u32 *)o = *(const u32 *)c; o += 4; c += 4; m -= 4; }
            } else if (!((u32)c & 1)) {
                while (m >= 2) { *(u16 *)o = *(const u16 *)c; o += 2; c += 2; m -= 2; }
            }
        }
        while (m > 0) { *o++ = *c++; m--; }
    }
    return s - in;
}
