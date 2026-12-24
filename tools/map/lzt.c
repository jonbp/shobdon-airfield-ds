// LZT: byte-oriented LZ codec tuned for 4bpp tiles (64-byte rows), optimal parse.
//
// stream := { token [litlen ext] literals [offset] [matchlen ext] }
// token  := LLLL MMMM   L = literal count (15 -> add following bytes, 255 continues)
//                       M = match length - 3 (15 -> extended the same way)
// offset := o < 0xE0 : distance o + 1        else ((o & 31) << 8 | next) + 225
// The stream ends once the known output size has been produced.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MINM 3
#define INF 0x3fffffff
static int ext(int n) { return n < 15 ? 0 : 1 + (n - 15) / 255; }

int lzt_compress(const uint8_t *in, int n, uint8_t *out)
{
    int *head = malloc(65536 * sizeof(int)), *prev = malloc(n * sizeof(int));
    // cost[i]: cheapest encoding of in[i..] starting at a token boundary
    int *cost = malloc((n + 1) * sizeof(int)), *nlit = malloc((n + 1) * sizeof(int));
    int *mlen = malloc((n + 1) * sizeof(int)), *mdist = malloc((n + 1) * sizeof(int));
    int *bestn = malloc((n + 1) * sizeof(int)), *bestf = malloc((n + 1) * sizeof(int));
    // best match lists: longest near (1-byte offset) and longest far match
    memset(head, 0xff, 65536 * sizeof(int));
    int *nd = calloc(n + 1, sizeof(int)), *fd = calloc(n + 1, sizeof(int));
    for (int i = 0; i < n; i++) {
        bestn[i] = bestf[i] = 0;
        if (i + MINM <= n) {
            unsigned h = (in[i] | in[i + 1] << 8) * 40503u ^ in[i + 2] * 2654435u;
            h &= 65535;
            int chain = 0;
            for (int j = head[h]; j >= 0 && chain < 160; j = prev[j], chain++) {
                int d = i - j, l = 0;
                if (d > 8416) break;
                while (i + l < n && in[j + l] == in[i + l]) l++;
                if (l < MINM) continue;
                if (d <= 224) { if (l > bestn[i]) bestn[i] = l, nd[i] = d; }
                else if (l > bestf[i]) bestf[i] = l, fd[i] = d;
                if (i + l == n) break;
            }
            prev[i] = head[h];
            head[h] = i;
        }
    }
    // backward DP: mc[i] = best cost of "match starting at i, then the rest"
    int *mc = malloc((n + 1) * sizeof(int));
    cost[n] = 0; mc[n] = 0; mlen[n] = 0; nlit[n] = 0;
    for (int i = n - 1; i >= 0; i--) {
        mc[i] = INF; mlen[i] = 0;
        for (int k = 0; k < 2; k++) {
            int L = k ? bestf[i] : bestn[i], oc = k ? 2 : 1;
            int lo = L > 60 ? L - 20 : MINM;                 // long matches: only try near-full or short cuts
            for (int l = L; l >= MINM; l--) {
                if (l < lo && l > 34) l = 34;
                int c = oc + ext(l - MINM) + cost[i + l];
                if (c < mc[i]) mc[i] = c, mlen[i] = l, mdist[i] = k ? fd[i] : nd[i];
            }
        }
        cost[i] = INF;
        for (int l = 0; i + l <= n && (l < 48 || cost[i] >= INF); l++) {
            if (i + l < n && mc[i + l] >= INF) continue;
            int c = 1 + ext(l) + l + (i + l < n ? mc[i + l] : 0);
            if (c < cost[i]) cost[i] = c, nlit[i] = l;
        }
    }
    int o = 0, i = 0;
    while (i < n) {
        int l = nlit[i], t = o++, j = i + l;
        int m = j < n ? mlen[j] - MINM : 0;
        out[t] = (l < 15 ? l : 15) << 4 | (m < 15 ? m : 15);
        if (l >= 15) { int r = l - 15; while (r >= 255) out[o++] = 255, r -= 255; out[o++] = r; }
        memcpy(out + o, in + i, l); o += l; i = j;
        if (i < n) {
            int d = mdist[i];
            if (d <= 224) out[o++] = d - 1;
            else { d -= 225; out[o++] = 0xE0 | d >> 8; out[o++] = d; }
            if (m >= 15) { int r = m - 15; while (r >= 255) out[o++] = 255, r -= 255; out[o++] = r; }
            i += m + MINM;
        }
    }
    free(head); free(prev); free(cost); free(nlit); free(mlen); free(mdist); free(bestn); free(bestf); free(nd); free(fd); free(mc);
    return o;
}

int lzt_decompress(const uint8_t *in, uint8_t *out, int n)
{
    const uint8_t *s = in; uint8_t *o = out, *e = out + n;
    while (o < e) {
        int t = *s++, l = t >> 4, m = t & 15;
        if (l == 15) { int b; do { b = *s++; l += b; } while (b == 255); }
        while (l--) *o++ = *s++;
        if (o >= e) break;
        int d = *s++;
        if (d < 0xE0) d++; else d = ((d & 31) << 8 | *s++) + 225;
        if (m == 15) { int b; do { b = *s++; m += b; } while (b == 255); }
        m += MINM;
        const uint8_t *c = o - d;
        while (m--) *o++ = *c++;
    }
    return s - in;
}
