/*
 * Procedural circuit: a closed Catmull-Rom spline through hand placed control points,
 * resampled every ~4 m, with a smooth elevation profile, kerbs on the inside of
 * corners, run-off areas, barriers and trackside scenery.
 */
#include "track.h"
#include <string.h>
#include <stdlib.h>

static const float CTRL[][2] = {
    {0, -100}, {0, 150}, {0, 420}, {70, 620}, {210, 720}, {370, 700}, {465, 610}, {455, 480},
    {350, 410}, {320, 310}, {400, 215}, {500, 130}, {545, 10}, {515, -120}, {410, -195},
    {310, -180}, {250, -290}, {160, -400}, {30, -448}, {-100, -447}, {-200, -445}, {-271, -416},
    {-300, -345}, {-271, -274}, {-200, -245}, {-110, -248}, {-50, -230}, {-8, -185},
};
#define NCTRL ((int)(sizeof(CTRL) / sizeof(CTRL[0])))
#define DENSE_PER_SEG 48

static uint32_t rng_state = 0x1234ABCDu;
static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}
static float rndf(void) { return (rnd() & 0xFFFF) / 65535.0f; }

static void catmull(const float *p0, const float *p1, const float *p2, const float *p3, float t, float *out)
{
    float t2 = t * t, t3 = t2 * t;
    for (int i = 0; i < 2; i++)
        out[i] = 0.5f * ((2.0f * p1[i]) + (-p0[i] + p2[i]) * t +
                         (2.0f * p0[i] - 5.0f * p1[i] + 4.0f * p2[i] - p3[i]) * t2 +
                         (-p0[i] + 3.0f * p1[i] - 3.0f * p2[i] + p3[i]) * t3);
}

static float elevation(float s, float L)
{
    float u = TWO_PI_F * s / L;
    return 6.0f * sinf(2.0f * u + 0.6f) + 3.5f * sinf(5.0f * u + 1.9f) + 1.8f * sinf(9.0f * u + 0.3f);
}

static uint32_t rgb(int r, int g, int b) { return 0xFF000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r; }

static void add_prop(Track *t, int type, int idx, float x, float y, float z, float yaw,
                     float sx, float sy, float sz, uint32_t c1, uint32_t c2)
{
    if (t->nprops >= TRACK_MAX_PROPS) return;
    Prop *p = &t->props[t->nprops++];
    p->type = type; p->idx = idx;
    p->x = x; p->y = y; p->z = z; p->yaw = yaw;
    p->sx = sx; p->sy = sy; p->sz = sz;
    p->color = c1; p->color2 = c2;
}

static void sort_props(Track *t);

void track_build(Track *t)
{
    static float dense[NCTRL * DENSE_PER_SEG][2];
    static float cum[NCTRL * DENSE_PER_SEG + 1];
    memset(t, 0, sizeof(*t));
    rng_state = 0x1234ABCDu;

    int nd = 0;
    for (int i = 0; i < NCTRL; i++) {
        const float *p0 = CTRL[(i + NCTRL - 1) % NCTRL], *p1 = CTRL[i];
        const float *p2 = CTRL[(i + 1) % NCTRL], *p3 = CTRL[(i + 2) % NCTRL];
        for (int k = 0; k < DENSE_PER_SEG; k++) catmull(p0, p1, p2, p3, (float)k / DENSE_PER_SEG, dense[nd++]);
    }
    cum[0] = 0.0f;
    for (int i = 0; i < nd; i++) {
        const float *a = dense[i], *b = dense[(i + 1) % nd];
        cum[i + 1] = cum[i] + sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]));
    }
    float total = cum[nd];
    int n = (int)(total / 4.0f + 0.5f);
    if (n > TRACK_MAX_PTS) n = TRACK_MAX_PTS;
    t->n = n;
    t->length = total;
    float ds = total / n;

    /* uniform resampling */
    int j = 0;
    for (int i = 0; i < n; i++) {
        float target = i * ds;
        while (j < nd - 1 && cum[j + 1] < target) j++;
        float seg = cum[j + 1] - cum[j];
        float u = seg > 1e-6f ? (target - cum[j]) / seg : 0.0f;
        const float *a = dense[j], *b = dense[(j + 1) % nd];
        TrackPt *p = &t->p[i];
        p->x = lerpf(a[0], b[0], u);
        p->z = lerpf(a[1], b[1], u);
        p->s = target;
        p->width = ROAD_WIDTH;
    }

    float minY = 1e9f;
    for (int i = 0; i < n; i++) {
        TrackPt *p = &t->p[i];
        const TrackPt *a = &t->p[(i + n - 1) % n], *b = &t->p[(i + 1) % n];
        float dx = b->x - a->x, dz = b->z - a->z;
        float len = sqrtf(dx * dx + dz * dz);
        p->tx = dx / len; p->tz = dz / len;
        p->nx = p->tz; p->nz = -p->tx;               /* left of the forward direction */
        p->y = elevation(p->s, total);
        if (p->y < minY) minY = p->y;
    }
    t->baseY = minY - 7.0f;

    /* curvature (left turn positive) */
    for (int i = 0; i < n; i++) {
        const TrackPt *a = &t->p[(i + n - 1) % n], *b = &t->p[(i + 1) % n];
        float h0 = atan2f(a->tx, a->tz), h1 = atan2f(b->tx, b->tz);
        t->p[i].curv = wrap_pi(h1 - h0) / (2.0f * ds);
    }
    /* kerbs on the inside of corners (R < 170 m), widened a little */
    for (int i = 0; i < n; i++) {
        if (absf(t->p[i].curv) > 1.0f / 170.0f) {
            for (int k = -3; k <= 3; k++) {
                TrackPt *q = &t->p[(i + k + n) % n];
                if (t->p[i].curv > 0.0f) q->kerbL = 1; else q->kerbR = 1;
            }
        }
    }

    t->sector1 = n / 3;
    t->sector2 = (2 * n) / 3;

    /* ---------- scenery ---------- */
    int lastBoard = -1000;
    for (int i = 0; i < n; i++) {
        const TrackPt *p = &t->p[i];
        float yaw = atan2f(p->tx, p->tz);
        float half = p->width * 0.5f;

        /* braking boards before the corners */
        int prev = (i + n - 1) % n;
        if (absf(t->p[i].curv) > 1.0f / 100.0f && absf(t->p[prev].curv) <= 1.0f / 100.0f && i - lastBoard > 60) {
            lastBoard = i;
            for (int k = 0; k < 3; k++) {
                int bi = (i - 38 + k * 13 + n) % n;
                const TrackPt *b = &t->p[bi];
                float off = half + 2.2f;
                float side = (t->p[i].curv > 0.0f) ? -1.0f : 1.0f;   /* outside of the corner */
                add_prop(t, PROP_BOARD, bi, b->x + b->nx * off * side, b->y, b->z + b->nz * off * side,
                         atan2f(b->tx, b->tz), 3 - k, 0, 0, rgb(250, 250, 250), rgb(210, 30, 30));
            }
        }

        if ((i & 1) == 0) {
            for (int side = -1; side <= 1; side += 2) {
                float r = rndf();
                float eA = WALL_DIST + 2.0f + rndf() * (APRON_WIDTH - 3.0f);
                float off = half + eA;
                float x = p->x + p->nx * off * side, z = p->z + p->nz * off * side;
                if (r < 0.40f) {
                    add_prop(t, PROP_BUSH, i, x, p->y, z, yaw, 0.9f + rndf(), 0.8f + rndf() * 0.6f, 0.0f,
                             rgb(30 + (int)(rndf() * 30), 90 + (int)(rndf() * 40), 30), 0);
                } else if (r < 0.55f) {
                    add_prop(t, PROP_POLE, i, x, p->y, z, yaw, 0.18f, 9.0f, 0.0f, rgb(90, 90, 95), rgb(255, 250, 200));
                }
            }
        }
        if ((i % 3) == 0) {
            for (int side = -1; side <= 1; side += 2) {
                float eB = WALL_DIST + APRON_WIDTH + SKIRT_WIDTH + 6.0f + rndf() * 70.0f;
                float off = half + eB;
                float x = p->x + p->nx * off * side, z = p->z + p->nz * off * side;
                float h = 7.0f + rndf() * 9.0f;
                if (rndf() < 0.78f) {
                    add_prop(t, PROP_TREE, i, x, t->baseY, z, rndf() * 6.28f, 2.2f + rndf() * 1.8f, h, 0.0f,
                             rgb(25 + (int)(rndf() * 25), 80 + (int)(rndf() * 50), 25 + (int)(rndf() * 20)),
                             rgb(80, 55, 30));
                } else {
                    float bh = 8.0f + rndf() * 22.0f;
                    add_prop(t, PROP_BUILDING, i, x, t->baseY, z, yaw, 6.0f + rndf() * 8.0f, bh, 6.0f + rndf() * 8.0f,
                             rgb(150 + (int)(rndf() * 80), 140 + (int)(rndf() * 70), 130 + (int)(rndf() * 60)),
                             rgb(60, 70, 90));
                }
            }
        }
    }

    /* grandstands along the main straight (both sides) */
    for (int k = 0; k < 8; k++) {
        int i = (n - 30 + k * 10 + n) % n;
        const TrackPt *p = &t->p[i];
        float yaw = atan2f(p->tx, p->tz);
        for (int side = -1; side <= 1; side += 2) {
            float off = p->width * 0.5f + WALL_DIST + 9.0f;
            uint32_t c = (k & 1) ? rgb(70, 90, 170) : rgb(170, 70, 70);
            add_prop(t, PROP_STAND, i, p->x + p->nx * off * side, p->y, p->z + p->nz * off * side, yaw,
                     20.0f, 7.0f, 6.0f, c, rgb(200, 200, 205));
        }
    }
    /* start / finish gantry */
    add_prop(t, PROP_GANTRY, 0, t->p[0].x, t->p[0].y, t->p[0].z, atan2f(t->p[0].tx, t->p[0].tz),
             t->p[0].width * 0.5f + 2.5f, 7.0f, 0.0f, rgb(40, 40, 45), rgb(240, 240, 240));
    sort_props(t);
}

static int prop_cmp(const void *a, const void *b)
{
    return ((const Prop *)a)->idx - ((const Prop *)b)->idx;
}

static void sort_props(Track *t)
{
    qsort(t->props, t->nprops, sizeof(Prop), prop_cmp);
    int k = 0;
    for (int i = 0; i <= t->n; i++) {
        while (k < t->nprops && t->props[k].idx < i) k++;
        t->propFirst[i] = k;
    }
}

float track_height_at_s(const Track *t, float s)
{
    float u = s / (t->length / t->n);
    int i = (int)floorf(u);
    float f = u - i;
    i = ((i % t->n) + t->n) % t->n;
    return lerpf(t->p[i].y, t->p[(i + 1) % t->n].y, f);
}

static float seg_dist2(const Track *t, int i, float x, float z, float *tt)
{
    const TrackPt *a = &t->p[i], *b = &t->p[(i + 1) % t->n];
    float ex = b->x - a->x, ez = b->z - a->z;
    float den = ex * ex + ez * ez;
    float u = den > 1e-6f ? ((x - a->x) * ex + (z - a->z) * ez) / den : 0.0f;
    u = clampf(u, 0.0f, 1.0f);
    float cx = a->x + u * ex - x, cz = a->z + u * ez - z;
    *tt = u;
    return cx * cx + cz * cz;
}

int track_query(const Track *t, float x, float z, int hint, TrackQuery *q)
{
    int n = t->n;
    int best = -1;
    float bestD = 1e30f, bestT = 0.0f;

    for (int pass = 0; pass < 2; pass++) {
        int lo, count;
        if (pass == 0 && hint >= 0) { lo = hint - 8; count = 18; }
        else { lo = 0; count = n; }
        for (int k = 0; k < count; k++) {
            int i = ((lo + k) % n + n) % n;
            float u;
            float d = seg_dist2(t, i, x, z, &u);
            if (d < bestD) { bestD = d; best = i; bestT = u; }
        }
        if (best >= 0 && bestD < 40.0f * 40.0f) break;
    }

    const TrackPt *a = &t->p[best], *b = &t->p[(best + 1) % n];
    float u = bestT;
    float cx = lerpf(a->x, b->x, u), cz = lerpf(a->z, b->z, u);
    float nx = lerpf(a->nx, b->nx, u), nz = lerpf(a->nz, b->nz, u);
    float nl = sqrtf(nx * nx + nz * nz); if (nl < 1e-6f) nl = 1.0f;
    nx /= nl; nz /= nl;
    float tx = lerpf(a->tx, b->tx, u), tz = lerpf(a->tz, b->tz, u);
    float seg = t->length / n;

    q->idx = best;
    q->t = u;
    q->s = a->s + u * seg;
    q->lateral = (x - cx) * nx + (z - cz) * nz;
    q->halfWidth = a->width * 0.5f;
    q->y = lerpf(a->y, b->y, u);
    q->dyds = (b->y - a->y) / seg;
    q->tangentYaw = atan2f(tx, tz);
    q->curv = lerpf(a->curv, b->curv, u);
    q->distToCenter = sqrtf(bestD);

    float side = q->lateral >= 0.0f ? 1.0f : -1.0f;
    float e = absf(q->lateral) - q->halfWidth;          /* metres beyond the road edge */
    int kerb = side > 0.0f ? (a->kerbL || b->kerbL) : (a->kerbR || b->kerbR);
    if (e <= 0.0f) q->surface = SURF_ASPHALT;
    else if (e <= KERB_WIDTH && kerb) q->surface = SURF_KERB;
    else if (e < GRAVEL_START) q->surface = SURF_GRASS;
    else q->surface = SURF_GRAVEL;

    q->wall = 0; q->penetration = 0.0f; q->wallNx = q->wallNz = 0.0f;
    float wallAt = WALL_DIST - 1.0f;                    /* car half width */
    if (e > wallAt) {
        q->wall = 1;
        q->penetration = e - wallAt;
        q->wallNx = -side * nx;
        q->wallNz = -side * nz;
    }
    return best;
}

void track_pose_at(const Track *t, int idx, float lateral, float *x, float *z, float *yaw)
{
    const TrackPt *p = &t->p[((idx % t->n) + t->n) % t->n];
    *x = p->x + p->nx * lateral;
    *z = p->z + p->nz * lateral;
    *yaw = atan2f(p->tx, p->tz);
}
