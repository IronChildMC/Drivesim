/*
 * Procedural car models built from boxes, a tapered cabin and 8-sided wheels.
 */
#include <string.h>
#include "render_int.h"

static int car_style(const CarSpec *s)
{
    if (s->clA > 1.0f) return 2;           /* hypercar */
    if (s->driveFront < 0.5f) return 1;    /* coupe */
    return 0;                              /* hatch */
}

static void wheel(const Frame *F, float cx, float cy, float cz, float R, float w, float rot, float steer, int side,
                  uint32_t tyre, uint32_t rim, int alpha)
{
    /* wheel axes inside the car frame: lateral (l) and forward (f) rotated by the steering angle */
    float cs = cosf(steer), sn = sinf(steer);
    const int N = 8;
    float ring[8][2][3];
    for (int k = 0; k < N; k++) {
        float th = rot + TWO_PI_F * k / N;
        float up = R * sinf(th), fw = R * cosf(th);
        /* local position: centre + u*up + (f cs + l sn)*fw  [+- (l cs - f sn)*w/2 for the two faces] */
        for (int e = 0; e < 2; e++) {
            float ws = (e ? -1.0f : 1.0f) * w * 0.5f;
            float lx = cx + (sn * fw) + (cs * ws);
            float ly = cy + up;
            float lz = cz + (cs * fw) - (sn * ws);
            frame_pt(F, lx, ly, lz, ring[k][e]);
        }
    }
    (void)side;
    float oc[3];
    frame_pt(F, cx + (side ? 1.0f : -1.0f) * 0.0f, cy, cz, oc);
    for (int k = 0; k < N; k++) {
        int k2 = (k + 1) % N;
        float f = (k & 1) ? 0.78f : 1.0f;
        uint32_t c = shade_col(COL_ALPHA(tyre, alpha), f);
        b_quad(VX(ring[k][0][0], ring[k][0][1], ring[k][0][2], c, 0, 0), VX(ring[k2][0][0], ring[k2][0][1], ring[k2][0][2], c, 0, 0),
               VX(ring[k2][1][0], ring[k2][1][1], ring[k2][1][2], c, 0, 0), VX(ring[k][1][0], ring[k][1][1], ring[k][1][2], c, 0, 0));
    }
    /* outer rim disc (shrunk), alternating shade so the spin is visible */
    int e = side ? 1 : 0;
    float hub[3] = { 0, 0, 0 };
    for (int k = 0; k < N; k++) { for (int i = 0; i < 3; i++) hub[i] += ring[k][e][i] / N; }
    for (int k = 0; k < N; k++) {
        int k2 = (k + 1) % N;
        float f = (k & 1) ? 0.62f : 1.0f;
        uint32_t c = shade_col(COL_ALPHA(rim, alpha), f);
        float a[3], b[3];
        for (int i = 0; i < 3; i++) {
            a[i] = hub[i] + (ring[k][e][i] - hub[i]) * 0.66f;
            b[i] = hub[i] + (ring[k2][e][i] - hub[i]) * 0.66f;
        }
        b_tri(VX(hub[0], hub[1], hub[2], c, 0, 0), VX(a[0], a[1], a[2], c, 0, 0), VX(b[0], b[1], b[2], c, 0, 0));
    }
}

static void glow_quad(const Frame *F, float lx, float ly, float lz, float size, uint32_t col)
{
    float p[3];
    frame_pt(F, lx, ly, lz, p);
    float rx = g_camR[0] * size, rz = g_camR[2] * size, ux = g_camU[0] * size, uy = g_camU[1] * size, uz = g_camU[2] * size;
    b_quad(VX(p[0] - rx - ux, p[1] - uy, p[2] - rz - uz, col, 0, 1), VX(p[0] + rx - ux, p[1] - uy, p[2] + rz - uz, col, 1, 1),
           VX(p[0] + rx + ux, p[1] + uy, p[2] + rz + uz, col, 1, 0), VX(p[0] - rx + ux, p[1] + uy, p[2] - rz + uz, col, 0, 0));
}

void render_car(const DrawCar *d)
{
    const Car *c = d->car;
    const CarSpec *s = c->spec;
    int style = car_style(s);
    int alpha = d->alpha;
    float L = s->length, W = s->width, H = s->height;
    float gc = 0.13f;
    float hb = H * (style == 2 ? 0.50f : 0.46f);

    Frame F, G;
    frame_make(&F, c->x, d->y, c->z, c->yaw, d->pitch, d->roll);
    frame_make(&G, c->x, d->y, c->z, c->yaw, 0, 0);

    /* ---- soft shadow */
    b_flush();
    gfx_blend(1);
    gfx_depth(1, 0);
    b_begin(TEX_SOFT);
    {
        uint32_t sc = COL(0, 0, 0, (int)(alpha * 0.55f));
        float p0[3], p1[3], p2[3], p3[3];
        frame_pt(&G, -W * 0.72f, 0.06f, -L * 0.62f, p0); frame_pt(&G, W * 0.72f, 0.06f, -L * 0.62f, p1);
        frame_pt(&G, W * 0.72f, 0.06f, L * 0.62f, p2);   frame_pt(&G, -W * 0.72f, 0.06f, L * 0.62f, p3);
        b_quad(VX(p0[0], p0[1], p0[2], sc, 0, 0), VX(p1[0], p1[1], p1[2], sc, 1, 0), VX(p2[0], p2[1], p2[2], sc, 1, 1), VX(p3[0], p3[1], p3[2], sc, 0, 1));
    }
    b_flush();
    if (alpha >= 255) { gfx_blend(0); }
    gfx_depth(1, 1);
    b_begin(TEX_NONE);

    float dmg = c->damage;
    uint32_t body = COL_ALPHA(COL_MIX(d->color, COL(40, 40, 40, 255), 0.35f * dmg), alpha);
    uint32_t glass = COL(26, 36, 50, alpha);
    uint32_t dark = COL(24, 24, 26, alpha);

    /* ---- body */
    float zs = (style == 2) ? 0.0f : 0.0f;
    b_box(&F, 0, (gc + hb) * 0.5f, zs, W * 0.5f, (hb - gc) * 0.5f, L * 0.5f, body);
    b_box(&F, 0, gc + 0.06f, zs, W * 0.46f, 0.07f, L * 0.47f, dark);                         /* underbody / skirts */
    /* cabin */
    switch (style) {
    case 0: b_frustum(&F, 0, -0.04f * L, hb, H, W * 0.45f, L * 0.30f, W * 0.38f, L * 0.22f, -0.05f * L, body, glass); break;
    case 1: b_frustum(&F, 0, -0.10f * L, hb, H, W * 0.44f, L * 0.26f, W * 0.37f, L * 0.16f, -0.05f * L, body, glass); break;
    default: b_frustum(&F, 0, 0.00f * L, hb, H, W * 0.44f, L * 0.24f, W * 0.34f, L * 0.13f, -0.02f * L, body, glass); break;
    }
    /* intakes / grille */
    b_box(&F, 0, gc + (hb - gc) * 0.35f, L * 0.5f + 0.005f, W * 0.30f, (hb - gc) * 0.16f, 0.02f, dark);
    /* aero */
    if (style == 2) {
        b_box(&F, 0, H * 1.02f, -L * 0.47f, W * 0.47f, 0.025f, L * 0.06f, dark);
        b_box(&F, W * 0.33f, H * 0.78f, -L * 0.47f, 0.025f, H * 0.12f, 0.05f, dark);
        b_box(&F, -W * 0.33f, H * 0.78f, -L * 0.47f, 0.025f, H * 0.12f, 0.05f, dark);
        b_box(&F, 0, gc + 0.03f, L * 0.5f + 0.1f, W * 0.52f, 0.03f, 0.14f, dark);
    } else if (style == 1) {
        b_box(&F, 0, hb + 0.03f, -L * 0.455f, W * 0.40f, 0.03f, 0.10f, body);
    }
    /* lights */
    int night = render_env()->night;
    uint32_t tail = d->brakeLights ? COL(255, 28, 20, alpha) : COL(120, 10, 10, alpha);
    b_box(&F, W * 0.33f, hb * 0.80f, -L * 0.5f - 0.005f, W * 0.13f, hb * 0.07f, 0.015f, tail);
    b_box(&F, -W * 0.33f, hb * 0.80f, -L * 0.5f - 0.005f, W * 0.13f, hb * 0.07f, 0.015f, tail);
    uint32_t head = (night || d->headlights) ? COL(255, 250, 215, alpha) : COL(205, 210, 205, alpha);
    b_box(&F, W * 0.33f, hb * 0.78f, L * 0.5f + 0.005f, W * 0.12f, hb * 0.065f, 0.015f, head);
    b_box(&F, -W * 0.33f, hb * 0.78f, L * 0.5f + 0.005f, W * 0.12f, hb * 0.065f, 0.015f, head);

    /* ---- wheels */
    float a = s->cgToFront, b = s->wheelbase - s->cgToFront;
    float R = s->wheelRadius, ww = (style == 2 ? 0.30f : 0.22f);
    float tx = W * 0.5f - ww * 0.5f + 0.02f;
    uint32_t tyre = COL(26, 26, 28, 255), rim = (style == 2) ? COL(150, 150, 160, 255) : COL(185, 185, 195, 255);
    float rotF = c->wheelRot[0], rotR = c->wheelRot[1];
    wheel(&F, tx, R, a, R, ww, rotF, d->steer, 0, tyre, rim, alpha);
    wheel(&F, -tx, R, a, R, ww, rotF, d->steer, 1, tyre, rim, alpha);
    wheel(&F, tx, R, -b, R, ww, rotR, 0.0f, 0, tyre, rim, alpha);
    wheel(&F, -tx, R, -b, R, ww, rotR, 0.0f, 1, tyre, rim, alpha);
    b_flush();

    /* ---- light glows */
    if (alpha >= 255 && (d->brakeLights || night)) {
        gfx_blend(2);
        gfx_depth(1, 0);
        b_begin(TEX_SOFT);
        if (d->brakeLights) {
            glow_quad(&F, W * 0.33f, hb * 0.80f, -L * 0.5f - 0.05f, night ? 0.75f : 0.5f, COL(255, 40, 30, 200));
            glow_quad(&F, -W * 0.33f, hb * 0.80f, -L * 0.5f - 0.05f, night ? 0.75f : 0.5f, COL(255, 40, 30, 200));
        } else if (night) {
            glow_quad(&F, W * 0.33f, hb * 0.80f, -L * 0.5f - 0.05f, 0.35f, COL(255, 30, 20, 110));
            glow_quad(&F, -W * 0.33f, hb * 0.80f, -L * 0.5f - 0.05f, 0.35f, COL(255, 30, 20, 110));
        }
        if (night || d->headlights) {
            glow_quad(&F, W * 0.33f, hb * 0.78f, L * 0.5f + 0.05f, 0.9f, COL(255, 245, 200, 190));
            glow_quad(&F, -W * 0.33f, hb * 0.78f, L * 0.5f + 0.05f, 0.9f, COL(255, 245, 200, 190));
        }
        b_flush();
        gfx_blend(0);
        gfx_depth(1, 1);
    }
    if (alpha < 255) gfx_blend(0);
}
