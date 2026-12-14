/*
 * World rendering: ground, circuit mesh (kerbs, run-off, barriers, embankments) and trackside props.
 */
#include <string.h>
#include "render_int.h"

static int wrapi(int i, int n) { i %= n; return i < 0 ? i + n : i; }

enum { R_SKIRT, R_APRON, R_GRAVEL, R_GRASS, R_KERB, R_ROAD };
static const struct { int k0, k1, tex, type; } REG[11] = {
    { 0, 1, TEX_GRASS, R_SKIRT },  { 1, 2, TEX_GRASS, R_APRON }, { 2, 3, TEX_GRAVEL, R_GRAVEL }, { 3, 4, TEX_GRASS, R_GRASS },
    { 4, 5, TEX_NONE, R_KERB },    { 5, 6, TEX_ROAD, R_ROAD },   { 6, 7, TEX_NONE, R_KERB },     { 7, 8, TEX_GRASS, R_GRASS },
    { 8, 9, TEX_GRAVEL, R_GRAVEL }, { 9, 10, TEX_GRASS, R_APRON }, { 10, 11, TEX_GRASS, R_SKIRT },
};

#define MAXS 120
typedef struct {
    float x[12], y[12], z[12];
    float la[12];                      /* headlight light per vertex */
    float u16, v16, v6;
    int idx, near_;
} Sec;
static Sec s_sec[MAXS];

static uint32_t region_col(int type, int near_, int idx, const Sec *s, int k)
{
    float add = s->la[k];
    switch (type) {
    case R_ROAD:   return lit_col_a(near_ ? COL(255, 255, 255, 255) : COL(70, 70, 74, 255), 1.0f, add);
    case R_KERB:   return lit_col_a(((idx >> 1) & 1) ? COL(205, 40, 40, 255) : COL(236, 236, 236, 255), 1.0f, add);
    case R_GRASS:  return lit_col_a(near_ ? COL(255, 255, 255, 255) : COL(66, 112, 44, 255), 1.0f, add);
    case R_APRON:  return lit_col_a(near_ ? COL(240, 245, 235, 255) : COL(62, 106, 42, 255), 1.0f, add);
    case R_GRAVEL: return lit_col_a(near_ ? COL(255, 255, 255, 255) : COL(150, 136, 112, 255), 1.0f, add);
    default:       return lit_col_a(near_ ? COL(215, 200, 175, 255) : COL(80, 82, 56, 255), 0.85f, add);
    }
}

static uint32_t hashu(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}

/* ------------------------------------------------------------------ props */
static void cone(float cx, float cy, float cz, float r, float h, int segs, uint32_t col, float rot)
{
    float ax = cx, ay = cy + h, az = cz;
    for (int k = 0; k < segs; k++) {
        float a0 = rot + TWO_PI_F * k / segs, a1 = rot + TWO_PI_F * (k + 1) / segs;
        float f = 0.62f + 0.38f * (0.5f + 0.5f * cosf((a0 + a1) * 0.5f - 0.9f));
        uint32_t c = shade_col(col, f);
        uint32_t ct = shade_col(col, f * 1.1f);
        b_tri(VX(ax, ay, az, ct, 0, 0), VX(cx + cosf(a0) * r, cy, cz + sinf(a0) * r, c, 0, 0), VX(cx + cosf(a1) * r, cy, cz + sinf(a1) * r, c, 0, 0));
    }
}

typedef struct { float x, y, z, s; } Glow;
static Glow s_glow[48];
static int s_nglow;

static void add_glow(float x, float y, float z, float s)
{
    if (s_nglow < 48) { s_glow[s_nglow].x = x; s_glow[s_nglow].y = y; s_glow[s_nglow].z = z; s_glow[s_nglow].s = s; s_nglow++; }
}

static void draw_prop(const Track *t, const Prop *p, float d2)
{
    float lx = render_light_at(p->x, p->z);
    uint32_t base = p->color, c2 = p->color2;
    (void)lx;
    Frame F;
    switch (p->type) {
    case PROP_TREE: {
        float r = p->sx, h = p->sy;
        uint32_t fol = lit_col(base, 1.0f, p->x, p->z), trunk = lit_col(c2, 0.9f, p->x, p->z);
        if (d2 > 150.0f * 150.0f) {
            b_begin(TEX_NONE);
            float w = r * 1.15f;
            for (int k = 0; k < 2; k++) {
                float ca = k ? 0.7071f : 1.0f, sa = k ? 0.7071f : 0.0f;
                b_quad(VX(p->x - ca * w, p->y + h * 0.18f, p->z - sa * w, fol, 0, 0), VX(p->x + ca * w, p->y + h * 0.18f, p->z + sa * w, fol, 0, 0),
                       VX(p->x + ca * w * 0.12f, p->y + h, p->z + sa * w * 0.12f, shade_col(base, 1.15f), 0, 0), VX(p->x - ca * w * 0.12f, p->y + h, p->z - sa * w * 0.12f, shade_col(base, 1.15f), 0, 0));
            }
        } else {
            b_begin(TEX_NONE);
            frame_make(&F, p->x, p->y, p->z, p->yaw, 0, 0);
            b_box(&F, 0, h * 0.14f, 0, 0.22f, h * 0.14f, 0.22f, c2);
            cone(p->x, p->y + h * 0.18f, p->z, r, h * 0.55f, 7, base, p->yaw);
            cone(p->x, p->y + h * 0.50f, p->z, r * 0.68f, h * 0.50f, 7, base, p->yaw + 0.4f);
            (void)trunk;
        }
        break; }
    case PROP_BUSH:
        b_begin(TEX_NONE);
        cone(p->x, p->y, p->z, p->sx * 0.9f, p->sy * 1.1f, 5, base, p->yaw);
        break;
    case PROP_BUILDING: {
        b_begin(TEX_NONE);
        frame_make(&F, p->x, p->y, p->z, p->yaw, 0, 0);
        b_box(&F, 0, p->sy * 0.5f, 0, p->sx, p->sy * 0.5f, p->sz, base);
        if (d2 < 240.0f * 240.0f) {
            int floors = (int)(p->sy / 3.4f);
            uint32_t win = lit_col(p->color2, 0.9f, p->x, p->z);
            if (render_env()->night) win = COL(255, 220, 140, 255);
            for (int fl = 1; fl < floors; fl++) {
                float y = fl * 3.4f;
                float hx = p->sx + 0.05f, hz = p->sz + 0.05f, y0 = y, y1 = y + 1.3f;
                float P4[4][2] = { { -hx, -hz }, { hx, -hz }, { hx, hz }, { -hx, hz } };
                for (int e = 0; e < 4; e++) {
                    int e2 = (e + 1) & 3;
                    float a[3], b[3], c[3], d[3];
                    frame_pt(&F, P4[e][0], y0, P4[e][1], a); frame_pt(&F, P4[e2][0], y0, P4[e2][1], b);
                    frame_pt(&F, P4[e2][0], y1, P4[e2][1], c); frame_pt(&F, P4[e][0], y1, P4[e][1], d);
                    uint32_t wc = win;
                    if (render_env()->night && ((hashu(fl * 31 + e * 7 + (int)(p->x)) & 3) == 0)) wc = COL(20, 24, 34, 255);
                    b_quad(VX(a[0], a[1], a[2], wc, 0, 0), VX(b[0], b[1], b[2], wc, 0, 0), VX(c[0], c[1], c[2], wc, 0, 0), VX(d[0], d[1], d[2], wc, 0, 0));
                }
            }
        }
        break; }
    case PROP_STAND: {
        b_begin(TEX_NONE);
        const TrackPt *tp = &t->p[wrapi(p->idx, t->n)];
        float side = ((p->x - tp->x) * tp->nx + (p->z - tp->z) * tp->nz) >= 0.0f ? 1.0f : -1.0f;
        frame_make(&F, p->x, p->y, p->z, p->yaw, 0, 0);
        float hl = p->sx, hw = p->sz;                       /* half length along the track, half depth */
        int steps = 4;
        float stepH = p->sy / steps;
        uint32_t concrete = lit_col(COL(150, 150, 156, 255), 1.0f, p->x, p->z);
        /* scaffold down to the ground */
        b_box(&F, side * (hw * 0.2f), (p->y - t->baseY) * -0.5f, 0, hw * 0.8f, (p->y - t->baseY) * 0.5f, hl * 0.97f, COL(90, 90, 96, 255));
        for (int s = 0; s < steps; s++) {
            float lat = side * (-hw + (s + 0.5f) * (2.0f * hw / steps));
            lat = -lat;                                       /* rises away from the track */
            float yTop = (s + 1) * stepH;
            b_box(&F, lat, yTop * 0.5f, 0, hw / steps, yTop * 0.5f, hl, concrete);
            /* crowd on the front face of each step */
            int segs = 18;
            for (int k = 0; k < segs; k++) {
                const uint32_t pal[6] = { COL(215, 60, 60, 255), COL(60, 85, 205, 255), COL(240, 220, 70, 255), COL(232, 232, 232, 255), COL(60, 165, 90, 255), COL(235, 140, 40, 255) };
                uint32_t cc = lit_col(pal[hashu(k * 17 + s * 131 + p->idx * 7) % 6], 0.9f, p->x, p->z);
                float z0 = -hl + (2.0f * hl) * k / segs, z1 = -hl + (2.0f * hl) * (k + 1) / segs;
                float xf = lat + (side > 0 ? -hw / steps : hw / steps) * 1.001f;
                float a[3], b[3], c[3], d[3];
                frame_pt(&F, xf, yTop - stepH * 0.95f, z0, a); frame_pt(&F, xf, yTop - stepH * 0.95f, z1, b);
                frame_pt(&F, xf, yTop + 0.55f, z1, c);          frame_pt(&F, xf, yTop + 0.55f, z0, d);
                b_quad(VX(a[0], a[1], a[2], cc, 0, 0), VX(b[0], b[1], b[2], cc, 0, 0), VX(c[0], c[1], c[2], cc, 0, 0), VX(d[0], d[1], d[2], cc, 0, 0));
            }
        }
        b_box(&F, 0, p->sy + 3.6f, 0, hw + 0.8f, 0.18f, hl + 0.5f, lit_col(c2, 1.0f, p->x, p->z));
        for (int k = 0; k < 3; k++)
            b_box(&F, side * (-hw + 0.4f), (p->sy + 3.6f) * 0.5f, -hl + k * hl, 0.15f, (p->sy + 3.6f) * 0.5f, 0.15f, COL(110, 110, 116, 255));
        break; }
    case PROP_POLE: {
        b_begin(TEX_NONE);
        frame_make(&F, p->x, p->y, p->z, p->yaw, 0, 0);
        b_box(&F, 0, p->sy * 0.5f, 0, p->sx, p->sy * 0.5f, p->sx, lit_col(base, 1.0f, p->x, p->z));
        b_box(&F, 0, p->sy + 0.1f, 0, 0.55f, 0.1f, 0.25f, lit_col(base, 1.0f, p->x, p->z));
        if (render_env()->night) add_glow(p->x, p->y + p->sy, p->z, 4.5f);
        break; }
    case PROP_BOARD: {
        b_begin(TEX_NONE);
        frame_make(&F, p->x, p->y, p->z, p->yaw, 0, 0);
        b_box(&F, 0, 0.55f, 0, 0.05f, 0.55f, 0.05f, COL(80, 80, 84, 255));
        b_box(&F, 0, 1.55f, 0, 0.9f, 0.62f, 0.04f, lit_col(base, 1.0f, p->x, p->z));
        int cnt = (int)p->sx;
        for (int q = 0; q < cnt; q++)
            b_box(&F, -0.5f + q * 0.5f, 1.55f, 0.0f, 0.12f, 0.5f, 0.055f, lit_col(c2, 1.0f, p->x, p->z));
        break; }
    case PROP_GANTRY: {
        b_begin(TEX_NONE);
        frame_make(&F, p->x, p->y, p->z, p->yaw, 0, 0);
        float W = p->sx, H = p->sy;
        uint32_t steel = lit_col(base, 1.0f, p->x, p->z);
        b_box(&F, W, H * 0.5f, 0, 0.4f, H * 0.5f, 0.4f, steel);
        b_box(&F, -W, H * 0.5f, 0, 0.4f, H * 0.5f, 0.4f, steel);
        b_box(&F, 0, H, 0, W + 0.5f, 0.55f, 0.45f, steel);
        int cols = 14;
        for (int side2 = 0; side2 < 2; side2++) {
            float zf = side2 ? -0.47f : 0.47f;
            for (int r = 0; r < 2; r++)
                for (int k = 0; k < cols; k++) {
                    uint32_t cc = ((k + r) & 1) ? COL(15, 15, 15, 255) : COL(240, 240, 240, 255);
                    cc = lit_col(cc, 1.0f, p->x, p->z);
                    float x0 = -W + (2.0f * W) * k / cols, x1 = -W + (2.0f * W) * (k + 1) / cols;
                    float y0 = H - 0.5f - r * 0.5f, y1 = y0 - 0.5f;
                    float a[3], b[3], c[3], d[3];
                    frame_pt(&F, x0, y1, zf, a); frame_pt(&F, x1, y1, zf, b); frame_pt(&F, x1, y0, zf, c); frame_pt(&F, x0, y0, zf, d);
                    b_quad(VX(a[0], a[1], a[2], cc, 0, 0), VX(b[0], b[1], b[2], cc, 0, 0), VX(c[0], c[1], c[2], cc, 0, 0), VX(d[0], d[1], d[2], cc, 0, 0));
                }
        }
        for (int i = 0; i < 5; i++) {
            int on = (g_startLights >= 6) || (i < g_startLights);
            uint32_t lc = on ? (g_startLights >= 6 ? COL(40, 255, 60, 255) : COL(255, 30, 20, 255)) : COL(45, 12, 12, 255);
            float lxp = (i - 2) * 1.1f;
            b_box(&F, lxp, H - 1.35f, 0.5f, 0.35f, 0.35f, 0.08f, lc);
            if (on) { float g[3]; frame_pt(&F, lxp, H - 1.35f, 0.7f, g); add_glow(g[0], g[1], g[2], 2.6f); }
        }
        break; }
    }
}

/* ------------------------------------------------------------------ circuit */
void render_scene_track(const Track *t)
{
    const EnvParams *env = render_env();
    int n = t->n;
    int ci = wrapi(g_view.camIdx, n);
    float L = t->length;
    float kv16 = floorf(L / 16.0f + 0.5f) / L, kv6 = floorf(L / 6.0f + 0.5f) / L;

    /* ground plane: tiled so that no triangle is ever huge. One giant quad spanning the whole
     * view gets dropped by the GPU whenever the camera is inside it (flickering ground). */
    {
        const float C_FINE = 32.0f, C_COARSE = 128.0f;
        float reach = env->fogFar + 160.0f;
        int coarseN = (int)ceilf(reach / C_COARSE) + 1;
        float cx = floorf(g_view.eye[0] / C_COARSE) * C_COARSE, cz = floorf(g_view.eye[2] / C_COARSE) * C_COARSE;
        uint32_t gc = shade_col(COL(225, 232, 215, 255), 1.0f);
        float y = t->baseY;
        b_begin(TEX_GRASS);
        /* under-layer: one big quad slightly lower, only visible if a seam between tiles opens up */
        {
            float h = reach + 2.0f * C_COARSE, yl = y - 0.35f;
            b_quad(VX(cx - h, yl, cz - h, gc, (cx - h) / 8, (cz - h) / 8), VX(cx + h, yl, cz - h, gc, (cx + h) / 8, (cz - h) / 8),
                   VX(cx + h, yl, cz + h, gc, (cx + h) / 8, (cz + h) / 8), VX(cx - h, yl, cz + h, gc, (cx - h) / 8, (cz + h) / 8));
        }
        float fx = g_camF[0], fz = g_camF[2];
        for (int j = -coarseN; j <= coarseN; j++)
            for (int i = -coarseN; i <= coarseN; i++) {
                float x0 = cx + i * C_COARSE, z0 = cz + j * C_COARSE;
                /* skip cells that are fully behind the camera and far away */
                float mx = x0 + C_COARSE * 0.5f - g_view.eye[0], mz = z0 + C_COARSE * 0.5f - g_view.eye[2];
                float md = sqrtf(mx * mx + mz * mz);
                if (md > reach + C_COARSE) continue;
                if (md > C_COARSE * 1.6f && mx * fx + mz * fz < -C_COARSE * 0.9f) continue;
                /* fine cells replace the 3x3 coarse cells around the camera */
                int nearCell = (i >= -1 && i <= 1 && j >= -1 && j <= 1);
                if (!nearCell) {
                    b_quad(VX(x0, y, z0, gc, x0 / 8, z0 / 8), VX(x0 + C_COARSE, y, z0, gc, (x0 + C_COARSE) / 8, z0 / 8),
                           VX(x0 + C_COARSE, y, z0 + C_COARSE, gc, (x0 + C_COARSE) / 8, (z0 + C_COARSE) / 8),
                           VX(x0, y, z0 + C_COARSE, gc, x0 / 8, (z0 + C_COARSE) / 8));
                } else {
                    int sub = (int)(C_COARSE / C_FINE);
                    for (int b = 0; b < sub; b++)
                        for (int a = 0; a < sub; a++) {
                            float xa = x0 + a * C_FINE, za = z0 + b * C_FINE, xb = xa + C_FINE, zb = za + C_FINE;
                            b_quad(VX(xa, y, za, gc, xa / 8, za / 8), VX(xb, y, za, gc, xb / 8, za / 8),
                                   VX(xb, y, zb, gc, xb / 8, zb / 8), VX(xa, y, zb, gc, xa / 8, zb / 8));
                        }
                }
            }
        b_flush();
    }

    /* choose the visible samples */
    int back = 8, ahead = (int)clampf(env->fogFar / 3.9f, 40.0f, 135.0f);
    int m = 0;
    for (int off = -back; off <= ahead && m < MAXS; ) {
        Sec *s = &s_sec[m++];
        s->idx = wrapi(ci + off, n);
        s->near_ = (off >= -back && off <= 26);
        off += (off < 40) ? 1 : 2;
    }
    float v16 = 0.0f, v6 = 0.0f;
    for (int j = 0; j < m; j++) {
        Sec *s = &s_sec[j];
        const TrackPt *p = &t->p[s->idx];
        if (j == 0) { v16 = p->s * kv16; v6 = p->s * kv6; }
        else {
            int d = wrapi(s->idx - s_sec[j - 1].idx, n);
            float dist = d * (L / n);
            v16 += dist * kv16; v6 += dist * kv6;
        }
        s->v16 = v16; s->v6 = v6;
        float h = p->width * 0.5f;
        float kl = p->kerbL ? KERB_WIDTH : 0.0f, kr = p->kerbR ? KERB_WIDTH : 0.0f;
        float off[12] = { h + 32, h + 20, h + 13, h + 7, h + kl, h, -h, -(h + kr), -(h + 7), -(h + 13), -(h + 20), -(h + 32) };
        for (int k = 0; k < 12; k++) {
            s->x[k] = p->x + p->nx * off[k];
            s->z[k] = p->z + p->nz * off[k];
            s->y[k] = (k == 0 || k == 11) ? t->baseY : p->y;
            s->la[k] = env->night ? render_light_at(s->x[k], s->z[k]) : 0.0f;
        }
    }

    /* surfaces, one region at a time so each texture is bound once per near/far group */
    for (int r = 0; r < 11; r++) {
        int k0 = REG[r].k0, k1 = REG[r].k1, type = REG[r].type;
        for (int pass = 0; pass < 2; pass++) {
            int near_ = (pass == 0);
            int tex = near_ ? REG[r].tex : TEX_NONE;
            for (int j = 0; j + 1 < m; j++) {
                const Sec *a = &s_sec[j], *b = &s_sec[j + 1];
                if ((a->near_ != 0) != near_) continue;
                b_begin(tex);
                float ua0, ua1;
                float off0, off1;
                (void)off0; (void)off1;
                if (type == R_ROAD) { ua0 = 0.0f; ua1 = 1.0f; }
                else { ua0 = (float)k0 * 2.1f; ua1 = (float)k1 * 2.1f; }
                float va = (type == R_ROAD) ? a->v16 : a->v6, vb = (type == R_ROAD) ? b->v16 : b->v6;
                uint32_t c00 = region_col(type, near_, a->idx, a, k0), c01 = region_col(type, near_, a->idx, a, k1);
                uint32_t c10 = region_col(type, near_, a->idx, b, k0), c11 = region_col(type, near_, a->idx, b, k1);
                b_quad(VX(a->x[k0], a->y[k0], a->z[k0], c00, ua0, va), VX(a->x[k1], a->y[k1], a->z[k1], c01, ua1, va),
                       VX(b->x[k1], b->y[k1], b->z[k1], c11, ua1, vb), VX(b->x[k0], b->y[k0], b->z[k0], c10, ua0, vb));
            }
        }
    }

    /* barriers */
    b_begin(TEX_NONE);
    for (int side = 0; side < 2; side++) {
        int k = side ? 9 : 2;
        float dir = side ? -1.0f : 1.0f;
        for (int j = 0; j + 1 < m; j++) {
            const Sec *a = &s_sec[j], *b = &s_sec[j + 1];
            const TrackPt *pa = &t->p[a->idx], *pb = &t->p[b->idx];
            int stripe = (a->idx >> 1) & 1;
            uint32_t wc = stripe ? COL(206, 44, 44, 255) : COL(224, 224, 228, 255);
            uint32_t c0 = lit_col_a(wc, 0.95f, a->la[k]), c1 = lit_col_a(wc, 0.95f, b->la[k]);
            uint32_t cap = lit_col_a(COL(190, 190, 196, 255), 1.0f, a->la[k]);
            float hgt = 1.1f;
            b_quad(VX(a->x[k], a->y[k], a->z[k], c0, 0, 0), VX(b->x[k], b->y[k], b->z[k], c1, 0, 0),
                   VX(b->x[k], b->y[k] + hgt, b->z[k], c1, 0, 0), VX(a->x[k], a->y[k] + hgt, a->z[k], c0, 0, 0));
            float oa = 0.45f * dir;
            b_quad(VX(a->x[k], a->y[k] + hgt, a->z[k], cap, 0, 0), VX(b->x[k], b->y[k] + hgt, b->z[k], cap, 0, 0),
                   VX(b->x[k] + pb->nx * oa, b->y[k] + hgt, b->z[k] + pb->nz * oa, cap, 0, 0),
                   VX(a->x[k] + pa->nx * oa, a->y[k] + hgt, a->z[k] + pa->nz * oa, cap, 0, 0));
        }
    }
    b_flush();

    /* props */
    s_nglow = 0;
    b_begin(TEX_NONE);
    float fx = g_camF[0], fz = g_camF[2];
    for (int off = -back; off <= ahead; off++) {
        int idx = wrapi(ci + off, n);
        for (int k = t->propFirst[idx]; k < t->propFirst[idx + 1]; k++) {
            const Prop *p = &t->props[k];
            float dx = p->x - g_view.eye[0], dz = p->z - g_view.eye[2];
            float d2 = dx * dx + dz * dz;
            if (dx * fx + dz * fz < -8.0f) continue;
            float lim = env->fogFar * 0.95f;
            switch (p->type) {
            case PROP_BOARD: lim = 140.0f; break;
            case PROP_BUSH: lim = 150.0f; break;
            case PROP_POLE: lim = 260.0f; break;
            case PROP_TREE: lim = 300.0f; break;
            }
            if (lim > env->fogFar) lim = env->fogFar;
            if (d2 > lim * lim) continue;
            draw_prop(t, p, d2);
        }
    }
    b_flush();

    /* additive glows (street lights at night, start lights) */
    if (s_nglow) {
        gfx_blend(2);
        gfx_depth(1, 0);
        b_begin(TEX_SOFT);
        for (int i = 0; i < s_nglow; i++) {
            float s = s_glow[i].s;
            float rx = g_camR[0] * s, rz = g_camR[2] * s, uy = g_camU[1] * s, ux = g_camU[0] * s, uz = g_camU[2] * s;
            float x = s_glow[i].x, y = s_glow[i].y, z = s_glow[i].z;
            uint32_t c = COL(255, 236, 180, 110);
            b_quad(VX(x - rx - ux, y - uy, z - rz - uz, c, 0, 1), VX(x + rx - ux, y - uy, z + rz - uz, c, 1, 1),
                   VX(x + rx + ux, y + uy, z + rz + uz, c, 1, 0), VX(x - rx + ux, y + uy, z - rz + uz, c, 0, 0));
        }
        b_flush();
        gfx_blend(0);
        gfx_depth(1, 1);
    }
}
