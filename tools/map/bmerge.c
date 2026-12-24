// Turns the building footprints of one 512 m chunk into a limited number of boxes.
//
// A town chunk holds 200-550 separate footprints, far more than the DS can draw.  Neighbours that stand in line are joined
// into rows (semis along a street become one terrace), cheapest join first, so nearly every footprint keeps a building on it.
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, hu, hv, ang, area, h, fixed; } Box;        // metres; area = footprint inside; fixed: never joined

static float fit(const Box *a, const Box *b, float ang, Box *o)        // bounding box of both at a given angle; returns its area
{
    float c = cosf(ang), s = sinf(ang), lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (int k = 0; k < 2; k++) {
        const Box *q = k ? b : a;
        float qc = cosf(q->ang), qs = sinf(q->ang);
        for (int i = 0; i < 4; i++) {
            float u = i & 1 ? q->hu : -q->hu, v = i & 2 ? q->hv : -q->hv;
            float x = q->x + u * qc - v * qs, y = q->y + u * qs + v * qc, p = x * c + y * s, r = -x * s + y * c;
            if (p < lo[0]) lo[0] = p;
            if (p > hi[0]) hi[0] = p;
            if (r < lo[1]) lo[1] = r;
            if (r > hi[1]) hi[1] = r;
        }
    }
    float cu = (lo[0] + hi[0]) / 2, cv = (lo[1] + hi[1]) / 2;
    o->x = cu * c - cv * s; o->y = cu * s + cv * c;
    o->hu = (hi[0] - lo[0]) / 2; o->hv = (hi[1] - lo[1]) / 2; o->ang = ang;
    return 4 * o->hu * o->hv;
}

static float join(const Box *a, const Box *b, Box *o)                  // wasted ground per square metre of building; large = no
{
    float dx = a->x - b->x, dy = a->y - b->y, far = 130;
    if (a->fixed || b->fixed || dx * dx + dy * dy > far * far || fabsf(a->h - b->h) > 4) return 1e9f;
    Box p, q;
    float A = fit(a, b, a->ang, &p), B = fit(a, b, b->ang, &q), sum = a->area + b->area;
    *o = A < B ? p : q;
    if (B < A) A = B;
    if (o->hv > o->hu) { float t = o->hu; o->hu = o->hv; o->hv = t; o->ang += 1.5707963f; }
    float deep = 2 * o->hv, was = 2 * fmaxf(fminf(a->hu, a->hv), fminf(b->hu, b->hv));
    if (2 * o->hu > 96 && a->hu < 48 && b->hu < 48) return 1e9f;       // keep rows to the length of a street block
    if (deep > 17 && deep > was * 1.25f) return 1e9f;                  // never bridge a road or the back gardens
    o->area = sum;
    o->h = (a->h * a->area + b->h * b->area) / sum;
    o->fixed = 0;
    return deep > 17 && A - sum > 0.25f * sum ? 1e9f : (A - sum) / sum;       // wide ones only if they really touch
}

// tight: always join below this waste (attached or overlapping parts); loose: the most waste accepted to get down to `cap`.
int bmerge(Box *b, int n, int cap, float tight, float loose)
{
    int *best = malloc(n * sizeof(int));
    float *cost = malloc(n * sizeof(float));
    Box o;
    #define SCAN(i) do { cost[i] = 1e9f; best[i] = -1; for (int j = 0; j < n; j++) if (j != (i)) { \
        float c = join(&b[i], &b[j], &o); if (c < cost[i]) cost[i] = c, best[i] = j; } } while (0)
    for (int i = 0; i < n; i++) SCAN(i);
    while (n > 1) {
        int m = 0;
        for (int i = 1; i < n; i++) if (cost[i] < cost[m]) m = i;
        if (cost[m] > (n > cap ? loose : tight)) break;
        int j = best[m], lo = m < j ? m : j, hi = m < j ? j : m;
        join(&b[m], &b[j], &o);
        b[lo] = o;
        n--;
        b[hi] = b[n]; cost[hi] = cost[n]; best[hi] = best[n];
        for (int i = 0; i < n; i++) {
            if (best[i] == lo || best[i] == hi || best[i] == n || i == lo) { SCAN(i); continue; }
            float c = join(&b[i], &b[lo], &o);
            if (c < cost[i]) cost[i] = c, best[i] = lo;
        }
    }
    free(best); free(cost);
    return n;
}
