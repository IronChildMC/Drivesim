#include <stdio.h>
#include <string.h>
#include "hud.h"

static float s_map[TRACK_MAX_PTS / 4 * 2 + 8];
static int s_mapN = 0;
static float s_minX, s_minZ, s_scale;

void fmt_time(char *out, float sec)
{
    if (sec < 0.0f) { strcpy(out, "-:--.---"); return; }
    int ms = (int)(sec * 1000.0f + 0.5f);
    int m = ms / 60000;
    ms -= m * 60000;
    snprintf(out, 16, "%d:%02d.%03d", m, ms / 1000, ms % 1000);
}

void hud_init(const Track *t)
{
    float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
    for (int i = 0; i < t->n; i++) {
        if (t->p[i].x < minx) minx = t->p[i].x;
        if (t->p[i].x > maxx) maxx = t->p[i].x;
        if (t->p[i].z < minz) minz = t->p[i].z;
        if (t->p[i].z > maxz) maxz = t->p[i].z;
    }
    float sx = 78.0f / (maxx - minx), sz = 78.0f / (maxz - minz);
    s_scale = sx < sz ? sx : sz;
    s_minX = minx - (78.0f / s_scale - (maxx - minx)) * 0.5f;
    s_minZ = minz - (78.0f / s_scale - (maxz - minz)) * 0.5f;
    s_mapN = 0;
    for (int i = 0; i < t->n; i += 4) {
        s_map[s_mapN * 2] = (t->p[i].x - s_minX) * s_scale;
        s_map[s_mapN * 2 + 1] = 78.0f - (t->p[i].z - s_minZ) * s_scale;      /* z up on the map */
        s_mapN++;
    }
}

static void panel(float x, float y, float w, float h)
{
    gfx_rect_v(x, y, w, h, COL(10, 12, 18, 170), COL(10, 12, 18, 120));
    gfx_rect(x, y, 2, h, COL(255, 90, 40, 220));
}

static void gauge(const HudData *h, float cx, float cy)
{
    const float R1 = 56.0f, R0 = 47.0f;
    float a0 = 0.75f * PI_F, sweep = 1.5f * PI_F;
    gfx_circle(cx, cy, R1 + 4.0f, COL(8, 10, 14, 170), 36);
    gfx_arc(cx, cy, R0, R1, a0, a0 + sweep, COL(40, 44, 54, 230), 40);
    float f = clampf(h->rpm / h->rpmMax, 0.0f, 1.0f);
    float fr = h->redline / h->rpmMax;
    int segs = (int)(40 * f) + 1;
    uint32_t c = (h->rpm >= h->redline * 0.97f) ? COL(255, 50, 40, 255) : (f > fr - 0.12f ? COL(255, 190, 40, 255) : COL(70, 215, 120, 255));
    if (h->limiter) c = COL(255, 90, 60, 255);          /* steady colour, never strobes */
    gfx_arc(cx, cy, R0, R1, a0, a0 + sweep * f, c, segs);
    gfx_arc(cx, cy, R0 - 3.0f, R0 - 1.0f, a0 + sweep * fr, a0 + sweep, COL(255, 60, 50, 200), 8);
    for (int k = 0; k * 1000 <= (int)h->rpmMax; k++) {
        float a = a0 + sweep * (k * 1000.0f / h->rpmMax);
        float ca = cosf(a), sa = sinf(a);
        gfx_line(cx + ca * (R1 + 1), cy + sa * (R1 + 1), cx + ca * (R1 + 5), cy + sa * (R1 + 5), 1.5f, COL(220, 225, 235, 220));
        char b[16]; snprintf(b, sizeof b, "%d", k);
        gfx_text_c(cx + ca * (R1 + 12) , cy + sa * (R1 + 12) - 6.0f, 0.6f, COL(210, 215, 225, 220), b);
    }
    char sp[12]; snprintf(sp, sizeof sp, "%d", (int)(h->speed + 0.5f));
    gfx_text_c(cx, cy - 20.0f, 1.2f, COL(255, 255, 255, 255), sp);
    gfx_text_c(cx, cy + 8.0f, 0.6f, COL(170, 180, 195, 255), h->unit);
    char g[16];
    if (h->gear < 0) strcpy(g, "R"); else if (h->gear == 0) strcpy(g, "N"); else snprintf(g, sizeof g, "%d", h->gear);
    gfx_text_c(cx, cy + 21.0f, 0.78f, COL(255, 200, 60, 255), g);
    gfx_text_c(cx, cy + 40.0f, 0.6f, COL(170, 180, 195, 255), h->automatic ? "AUTO" : "MAN");
}

void hud_draw(const HudData *h)
{
    char b[48], b2[24];
    gfx_2d();

    /* ---- lap / drift score panel */
    panel(6, 6, 150, 74);
    if (h->driftMode) {
        gfx_text(14, 8, 0.6f, COL(255, 150, 70, 255), "MODO DRIFT");
        snprintf(b, sizeof b, "%d PUNTOS", h->driftScore);
        gfx_text(14, 25, 0.9f, COL(255, 255, 255, 255), b);
        snprintf(b, sizeof b, "ANGULO  %.0f GRADOS", h->driftAngle);
        gfx_text(14, 49, 0.55f, COL(150, 235, 170, 255), b);
    } else {
        if (h->laps > 0) snprintf(b, sizeof b, tr("VUELTA %d/%d"), h->lap > h->laps ? h->laps : h->lap, h->laps);
        else snprintf(b, sizeof b, tr("MODO LIBRE"));
        gfx_text(14, 8, 0.6f, COL(255, 150, 70, 255), b);
        fmt_time(b2, h->curTime);
        gfx_text(14, 22, 0.8f, COL(255, 255, 255, 255), b2);
        fmt_time(b2, h->bestTime); snprintf(b, sizeof b, tr("MEJOR %s"), b2);
        gfx_text(14, 42, 0.6f, COL(150, 235, 170, 255), b);
        fmt_time(b2, h->lastTime); snprintf(b, sizeof b, tr("ULTIMA %s"), b2);
        gfx_text(14, 57, 0.6f, COL(200, 205, 215, 255), b);
    }
    if (h->hasDelta) {
        snprintf(b, sizeof b, "%+.2f", h->delta);
        gfx_text_r(150, 24, 0.65f, h->delta <= 0.0f ? COL(90, 235, 120, 255) : COL(255, 90, 80, 255), b);
    }
    if (h->pos > 0) {
        panel(6, 84, 76, 24);
        snprintf(b, sizeof b, "P %d/%d", h->pos, h->total);
        gfx_text(14, 86, 0.75f, COL(255, 255, 255, 255), b);
    }

    /* ---- tach + speed */
    gauge(h, 398.0f, 210.0f);

    /* ---- minimap */
    if (h->showMap && s_mapN > 1) {
        float mx = 8.0f, my = 186.0f;
        gfx_rect(mx - 3, my - 3, 84, 84, COL(8, 10, 14, 150));
        float pts[TRACK_MAX_PTS / 4 * 2 + 8];
        for (int i = 0; i < s_mapN; i++) { pts[i * 2] = mx + s_map[i * 2]; pts[i * 2 + 1] = my + s_map[i * 2 + 1]; }
        gfx_polyline(pts, s_mapN, 1, 3.0f, COL(230, 232, 240, 210));
        gfx_circle(pts[0], pts[1], 2.4f, COL(255, 255, 255, 255), 8);
        for (int i = h->nDots - 1; i >= 0; i--) {
            float x = mx + (h->dotX[i] - s_minX) * s_scale, y = my + 78.0f - (h->dotZ[i] - s_minZ) * s_scale;
            gfx_circle(x, y, i == 0 ? 3.6f : 2.6f, i == 0 ? COL(255, 70, 60, 255) : h->dotCol[i], 10);
        }
    }

    /* ---- driver aids, pedals, G meter */
    {
        float x = 96.0f, y = 224.0f;
        gfx_rect(x, y - 42, 6, 44, COL(0, 0, 0, 120));
        gfx_rect(x, y + 2 - 44 * h->throttle, 6, 44 * h->throttle, COL(80, 225, 120, 230));
        gfx_rect(x + 9, y - 42, 6, 44, COL(0, 0, 0, 120));
        gfx_rect(x + 9, y + 2 - 44 * h->brake, 6, 44 * h->brake, COL(255, 80, 70, 230));
        const char *n[3] = { "ABS", "TC", "ESC" };
        int on[3] = { h->absOn, h->tcOn, h->escOn }, act[3] = { h->absAct, h->tcAct, h->escAct };
        for (int i = 0; i < 3; i++) {
            uint32_t c = act[i] ? COL(255, 190, 30, 255) : (on[i] ? COL(110, 125, 140, 200) : COL(70, 70, 76, 120));
            gfx_text(x + 22, y - 44 + i * 15, 0.6f, c, n[i]);
        }
        /* g-meter */
        float gx = x + 70, gy = y - 20;
        gfx_circle(gx, gy, 17, COL(0, 0, 0, 120), 20);
        gfx_line(gx - 17, gy, gx + 17, gy, 1, COL(120, 130, 145, 120));
        gfx_line(gx, gy - 17, gx, gy + 17, 1, COL(120, 130, 145, 120));
        gfx_circle(gx + clampf(-h->gx / 1.6f, -1, 1) * 15.0f, gy + clampf(-h->gy / 1.6f, -1, 1) * 15.0f, 3.2f, COL(255, 210, 60, 255), 8);
        /* damage */
        if (h->damage > 0.01f) {
            float dx = SCR_W - 120.0f;
            gfx_text(dx, 4, 0.6f, COL(200, 205, 215, 255), "DANOS");
            gfx_rect(dx, 20, 110, 6, COL(0, 0, 0, 140));
            gfx_rect(dx, 20, 110 * h->damage, 6, h->damage > 0.6f ? COL(255, 70, 60, 255) : COL(255, 190, 50, 255));
        }
    }

    /* ---- off-track warning vignette */
    if (h->surfaceWarn > 0.01f) {
        int a = (int)(110 * h->surfaceWarn);
        gfx_rect_v(0, 0, SCR_W, 18, COL(200, 40, 20, a), COL(200, 40, 20, 0));
        gfx_rect_v(0, SCR_H - 18, SCR_W, 18, COL(200, 40, 20, 0), COL(200, 40, 20, a));
    }

    /* ---- countdown / messages */
    if (h->countdown > 0) {
        snprintf(b, sizeof b, "%d", h->countdown);
        gfx_text_c(SCR_W / 2, 70, 2.6f, COL(255, 255, 255, 255), b);
    }
    if (h->msgTime > 0.0f && h->msg[0]) {
        int a = (int)(255 * clampf(h->msgTime * 2.0f, 0.0f, 1.0f));
        gfx_text_c(SCR_W / 2, 36, 0.95f, COL(255, 235, 120, a), h->msg);
    }
    if (h->fps > 0) {
        snprintf(b, sizeof b, "%d FPS", h->fps);
        gfx_text_r(SCR_W - 6, 30, 0.6f, COL(140, 150, 165, 180), b);
    }
}

void hud_cockpit(float steerAngle, float lockRad)
{
    gfx_2d();
    /* dashboard */
    gfx_rect_v(0, SCR_H - 78, SCR_W, 78, COL(14, 14, 18, 0), COL(8, 8, 10, 245));
    gfx_rect_v(0, SCR_H - 40, SCR_W, 40, COL(18, 18, 22, 255), COL(5, 5, 7, 255));
    /* pillars */
    gfx_quad(0, 0, 36, 0, 12, 150, 0, 160, COL(8, 8, 10, 235));
    gfx_quad(SCR_W, 0, SCR_W - 36, 0, SCR_W - 12, 150, SCR_W, 160, COL(8, 8, 10, 235));
    gfx_rect(0, 0, SCR_W, 10, COL(8, 8, 10, 235));
    /* steering wheel */
    float cx = SCR_W * 0.5f - 74.0f, cy = SCR_H + 18.0f;
    float a = -steerAngle / (lockRad > 0.01f ? lockRad : 0.5f) * 1.7f;
    gfx_arc(cx, cy, 58, 66, -PI_F * 0.5f - 1.1f + a, -PI_F * 0.5f + 1.1f + a, COL(26, 26, 30, 255), 24);
    gfx_line(cx + sinf(a) * -58 * 0.0f, cy, cx + cosf(a) * 58, cy + sinf(a) * 58, 6, COL(30, 30, 34, 255));
    gfx_line(cx, cy, cx - cosf(a) * 58, cy - sinf(a) * 58, 6, COL(30, 30, 34, 255));
}
