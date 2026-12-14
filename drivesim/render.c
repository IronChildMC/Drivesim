/*
 * Rendering core: environment, batching, sky, particles, skid marks, rain overlay.
 */
#include <string.h>
#include "render_int.h"

SceneView g_view;
float g_camF[3], g_camR[3], g_camU[3];
int g_weather = 0;
int g_startLights = 0;

static EnvParams s_env;
static int s_tod = TOD_DAY;

const EnvParams *render_env(void) { return &s_env; }

void render_init(void)
{
    render_set_env(0, TOD_DAY);
    render_skid_clear();
}

void render_set_env(int weather, int tod)
{
    g_weather = weather;
    s_tod = tod;
    EnvParams e;
    memset(&e, 0, sizeof(e));
    switch (tod) {
    default:
    case TOD_DAY:
        e.amb = 1.0f; e.tint[0] = 1.0f; e.tint[1] = 1.0f; e.tint[2] = 1.0f;
        e.zenith = COL(70, 130, 215, 255); e.horizon = COL(190, 215, 240, 255); e.fog = COL(178, 205, 235, 255);
        e.fogNear = 130.0f; e.fogFar = 540.0f;
        e.sunDir[0] = 0.45f; e.sunDir[1] = 0.42f; e.sunDir[2] = 0.78f; e.sunColor = COL(255, 250, 220, 255);
        break;
    case TOD_SUNSET:
        e.amb = 0.84f; e.tint[0] = 1.0f; e.tint[1] = 0.80f; e.tint[2] = 0.64f;
        e.zenith = COL(46, 62, 128, 255); e.horizon = COL(252, 150, 78, 255); e.fog = COL(222, 150, 105, 255);
        e.fogNear = 90.0f; e.fogFar = 470.0f;
        e.sunDir[0] = 0.5f; e.sunDir[1] = 0.07f; e.sunDir[2] = 0.86f; e.sunColor = COL(255, 170, 90, 255);
        break;
    case TOD_NIGHT:
        e.amb = 0.19f; e.tint[0] = 0.62f; e.tint[1] = 0.74f; e.tint[2] = 1.15f;
        e.zenith = COL(3, 6, 20, 255); e.horizon = COL(16, 26, 52, 255); e.fog = COL(9, 14, 30, 255);
        e.fogNear = 50.0f; e.fogFar = 330.0f; e.night = 1;
        e.sunDir[0] = -0.35f; e.sunDir[1] = 0.45f; e.sunDir[2] = 0.82f; e.sunColor = COL(190, 205, 255, 255);
        break;
    }
    if (weather == WEATHER_RAIN) {
        e.zenith = COL_MIX(e.zenith, COL(95, 102, 112, 255), 0.72f);
        e.horizon = COL_MIX(e.horizon, COL(140, 148, 158, 255), 0.72f);
        e.fog = COL_MIX(e.fog, COL(135, 142, 152, 255), 0.7f);
        if (tod == TOD_NIGHT) { e.fog = COL(12, 16, 26, 255); e.horizon = COL(18, 24, 38, 255); }
        e.fogNear *= 0.25f; e.fogFar *= 0.5f;
        e.amb *= 0.78f;
        e.sunColor = COL_ALPHA(e.sunColor, 0);
    }
    s_env = e;
}

/* ------------------------------------------------------------------ frames */
void frame_make(Frame *F, float x, float y, float z, float yaw, float pitch, float roll)
{
    float cr = cosf(roll), sr = sinf(roll), cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw);
    /* start with l=(1,0,0) u=(0,1,0) f=(0,0,1), roll about f, pitch about l, yaw about world Y */
    float l[3] = { cr, sr, 0.0f };
    float u1[3] = { -sr, cr, 0.0f };
    float f[3] = { 0.0f, 0.0f, 1.0f };
    float f2[3], u2[3];
    for (int i = 0; i < 3; i++) {
        f2[i] = f[i] * cp + u1[i] * sp;
        u2[i] = u1[i] * cp - f[i] * sp;
    }
#define YAWROT(v, out) { (out)[0] = (v)[0] * cy + (v)[2] * sy; (out)[1] = (v)[1]; (out)[2] = -(v)[0] * sy + (v)[2] * cy; }
    YAWROT(l, F->l); YAWROT(u2, F->u); YAWROT(f2, F->f);
#undef YAWROT
    F->o[0] = x; F->o[1] = y; F->o[2] = z;
}

void frame_pt(const Frame *F, float lx, float ly, float lz, float out[3])
{
    for (int i = 0; i < 3; i++) out[i] = F->o[i] + F->l[i] * lx + F->u[i] * ly + F->f[i] * lz;
}

/* ------------------------------------------------------------------ batching */
#define BATCH_MAX 3072
static Vtx s_b[BATCH_MAX];
static int s_nb = 0;
static int s_btex = -99;

void b_flush(void)
{
    if (s_nb > 0) {
        gfx_tex(s_btex);
        gfx_draw3d(GU_TRIANGLES, s_b, s_nb);
        s_nb = 0;
    }
}

void b_begin(int tex)
{
    if (tex != s_btex) { b_flush(); s_btex = tex; }
}

void b_tri(Vtx a, Vtx b, Vtx c)
{
    if (s_nb + 3 > BATCH_MAX) b_flush();
    s_b[s_nb++] = a; s_b[s_nb++] = b; s_b[s_nb++] = c;
}

void b_quad(Vtx a, Vtx b, Vtx c, Vtx d)
{
    b_tri(a, b, c);
    b_tri(a, c, d);
}

uint32_t shade_col(uint32_t c, float f)
{
    float k = f * s_env.amb;
    int r = (int)((c & 255) * k * s_env.tint[0]);
    int g = (int)(((c >> 8) & 255) * k * s_env.tint[1]);
    int b = (int)(((c >> 16) & 255) * k * s_env.tint[2]);
    return COL(r, g, b, (int)(c >> 24));
}

static float s_hsy = 0.0f, s_hcy = 1.0f;

float render_light_at(float x, float z)
{
    if (!s_env.night || !g_view.headlightsOn) return 0.0f;
    float sy = s_hsy, cy = s_hcy;
    float dx = x - g_view.carPos[0], dz = z - g_view.carPos[2];
    float d = dx * sy + dz * cy;                       /* along the car */
    if (d < 1.0f || d > 85.0f) return 0.0f;
    float l = dx * cy - dz * sy;                       /* to the left */
    float width = 0.30f * d + 3.0f;
    float lat = 1.0f - absf(l) / width;
    if (lat <= 0.0f) return 0.0f;
    float fall = 1.0f - d / 85.0f;
    return lat * fall * fall * 0.85f;
}

uint32_t lit_col_a(uint32_t base, float f, float add)
{
    float wet = (g_weather == WEATHER_RAIN) ? 0.82f : 1.0f;
    float k = f * s_env.amb * wet;
    int r = (int)((base & 255) * (k * s_env.tint[0] + add));
    int g = (int)(((base >> 8) & 255) * (k * s_env.tint[1] + add * 0.95f));
    int b = (int)(((base >> 16) & 255) * (k * s_env.tint[2] + add * 0.78f));
    return COL(r, g, b, (int)(base >> 24));
}

uint32_t lit_col(uint32_t base, float f, float x, float z)
{
    return lit_col_a(base, f, render_light_at(x, z));
}

void b_box(const Frame *F, float cx, float cy, float cz, float hx, float hy, float hz, uint32_t col)
{
    Vtx cc[8];
    float ox[3];
    frame_pt(F, cx, cy, cz, ox);
    Frame G = *F;
    G.o[0] = ox[0]; G.o[1] = ox[1]; G.o[2] = ox[2];
    {
        const Frame *F2 = &G; (void)F2;
        for (int i = 0; i < 8; i++) {
            float p[3];
            frame_pt(&G, (i & 1) ? hx : -hx, (i & 2) ? hy : -hy, (i & 4) ? hz : -hz, p);
            cc[i] = VX(p[0], p[1], p[2], 0, 0, 0);
        }
    }
    uint32_t top = shade_col(col, 1.00f), front = shade_col(col, 0.84f), back = shade_col(col, 0.68f);
    uint32_t left = shade_col(col, 0.78f), right = shade_col(col, 0.74f), bot = shade_col(col, 0.42f);
#define FACE(colr, ia, ib, ic, id) { Vtx A = cc[ia], B = cc[ib], C = cc[ic], D = cc[id]; A.c = B.c = C.c = D.c = (colr); b_quad(A, B, C, D); }
    FACE(top, 2, 3, 7, 6)
    FACE(bot, 0, 4, 5, 1)
    FACE(front, 4, 5, 7, 6)
    FACE(back, 0, 2, 3, 1)
    FACE(left, 1, 3, 7, 5)
    FACE(right, 0, 4, 6, 2)
#undef FACE
}

void b_frustum(const Frame *F, float cx, float zc, float y0, float y1, float bx, float bz, float tx, float tz,
               float topShift, uint32_t colTop, uint32_t colSide)
{
    float P[8][3];
    float ex[4] = { -1, 1, 1, -1 }, ez[4] = { -1, -1, 1, 1 };
    for (int i = 0; i < 4; i++) {
        frame_pt(F, cx + ex[i] * bx, y0, zc + ez[i] * bz, P[i]);
        frame_pt(F, cx + ex[i] * tx, y1, zc + topShift + ez[i] * tz, P[4 + i]);
    }
    uint32_t top = shade_col(colTop, 1.0f);
    uint32_t sidesC[4] = { shade_col(colSide, 0.74f), shade_col(colSide, 0.80f), shade_col(colSide, 0.88f), shade_col(colSide, 0.66f) };
    /* sides: 0:back(-z) 1:+x(left)... order around: (0,1) back, (1,2) left, (2,3) front, (3,0) right */
    for (int i = 0; i < 4; i++) {
        int j = (i + 1) & 3;
        uint32_t c = sidesC[i];
        b_quad(VX(P[i][0], P[i][1], P[i][2], c, 0, 0), VX(P[j][0], P[j][1], P[j][2], c, 0, 0),
               VX(P[4 + j][0], P[4 + j][1], P[4 + j][2], c, 0, 0), VX(P[4 + i][0], P[4 + i][1], P[4 + i][2], c, 0, 0));
    }
    b_quad(VX(P[4][0], P[4][1], P[4][2], top, 0, 0), VX(P[5][0], P[5][1], P[5][2], top, 0, 0),
           VX(P[6][0], P[6][1], P[6][2], top, 0, 0), VX(P[7][0], P[7][1], P[7][2], top, 0, 0));
}

/* ------------------------------------------------------------------ sky */
static float s_focal;

static int project(const float d[3], float *sx, float *sy)
{
    float z = d[0] * g_camF[0] + d[1] * g_camF[1] + d[2] * g_camF[2];
    if (z < 0.02f) return 0;
    float x = d[0] * g_camR[0] + d[1] * g_camR[1] + d[2] * g_camR[2];
    float y = d[0] * g_camU[0] + d[1] * g_camU[1] + d[2] * g_camU[2];
    *sx = SCR_W * 0.5f + x / z * s_focal;
    *sy = SCR_H * 0.5f - y / z * s_focal;
    return 1;
}

static void soft_blob(float x, float y, float rx, float ry, uint32_t c)
{
    gfx_tex(TEX_SOFT);
    Vtx v[4] = { VX(x - rx, y - ry, 0, c, 0, 0), VX(x + rx, y - ry, 0, c, 32, 0),
                 VX(x - rx, y + ry, 0, c, 0, 32), VX(x + rx, y + ry, 0, c, 32, 32) };
    gfx_draw2d(GU_TRIANGLE_STRIP, v, 4);
}

/* nubes de dia y al atardecer, estrellas de noche */
static void draw_sky_detail(void)
{
    int night = (s_tod == TOD_NIGHT);
    int n = night ? 90 : 14;
    gfx_blend(1);
    for (int i = 0; i < n; i++) {
        float a = i * 2.39996f;
        float h = night ? 0.06f + (i * 37 % 90) * 0.008f : 0.14f + (i * 5 % 7) * 0.035f;
        float d[3] = { sinf(a) * cosf(h), sinf(h), cosf(a) * cosf(h) };
        float x, y;
        if (!project(d, &x, &y) || x < -90 || x > SCR_W + 90 || y < -30 || y > SCR_H) continue;
        if (night) {
            float z = (i % 7 == 0) ? 2.0f : 1.0f;
            gfx_rect(x, y, z, z, COL(230, 235, 255, 110 + i * 13 % 140));
        } else {
            uint32_t c = (s_tod == TOD_DAY) ? COL(255, 255, 255, 170) : COL(255, 190, 160, 150);
            float w = 34.0f + (i * 11 % 30);
            soft_blob(x, y, w, w * 0.30f, c);
            soft_blob(x - w * 0.5f, y + 4, w * 0.7f, w * 0.22f, c);
            soft_blob(x + w * 0.45f, y - 3, w * 0.6f, w * 0.25f, c);
        }
    }
}

static void draw_sky(void)
{
    gfx_2d();
    gfx_blend(0);
    float pitch = asinf(clampf(g_camF[1], -1.0f, 1.0f));
    float hy = SCR_H * 0.5f + tanf(pitch) * s_focal;
    hy = clampf(hy, -40.0f, SCR_H + 40.0f);
    if (hy > 0.0f) gfx_rect_v(0, 0, SCR_W, hy, s_env.zenith, s_env.horizon);
    /* below the horizon: dark grass tone (so a missing ground triangle can never flash a bright sky colour) */
    if (hy < SCR_H) gfx_rect_v(0, hy < 0 ? 0 : hy, SCR_W, SCR_H - (hy < 0 ? 0 : hy), s_env.fog,
                               COL_MIX(s_env.fog, shade_col(COL(70, 105, 50, 255), 1.0f), 0.75f));

    if ((s_env.sunColor >> 24) > 0) draw_sky_detail();   /* solo con cielo despejado */

    /* sun / moon */
    if ((s_env.sunColor >> 24) > 0) {
        float sx, sy;
        if (project(s_env.sunDir, &sx, &sy)) {
            gfx_blend(2);
            gfx_tex(TEX_SOFT);
            float r = (s_tod == TOD_NIGHT) ? 16.0f : 46.0f;
            Vtx v[4] = { VX(sx - r * 3, sy - r * 3, 0, COL_ALPHA(s_env.sunColor, 150), 0, 0), VX(sx + r * 3, sy - r * 3, 0, COL_ALPHA(s_env.sunColor, 150), 32, 0),
                         VX(sx - r * 3, sy + r * 3, 0, COL_ALPHA(s_env.sunColor, 150), 0, 32), VX(sx + r * 3, sy + r * 3, 0, COL_ALPHA(s_env.sunColor, 150), 32, 32) };
            gfx_draw2d(GU_TRIANGLE_STRIP, v, 4);
            gfx_blend(1);
        }
    }
}

static void draw_hills(void)
{
    uint32_t base = shade_col(COL(78, 104, 92, 255), 1.0f);
    uint32_t topC = COL_MIX(base, s_env.fog, 0.40f);
    uint32_t botC = s_env.fog;
    const int N = 56;
    float pt[2], pb[2];
    int prevOk = 0;
    for (int k = 0; k <= N; k++) {
        float a = TWO_PI_F * k / N;
        float h = 0.030f + 0.050f * (0.5f + 0.5f * sinf(a * 3.0f + 1.0f)) + 0.028f * (0.5f + 0.5f * sinf(a * 7.0f + 2.0f))
                  + 0.012f * (0.5f + 0.5f * sinf(a * 17.0f));
        float dt[3] = { sinf(a) * cosf(h), sinf(h), cosf(a) * cosf(h) };
        float db[3] = { sinf(a), -0.03f, cosf(a) };
        float tt[2], bb[2];
        int ok = project(dt, &tt[0], &tt[1]) && project(db, &bb[0], &bb[1]);
        if (ok && prevOk) {
            Vtx v[4] = { VX(pt[0], pt[1], 0, topC, 0, 0), VX(tt[0], tt[1], 0, topC, 0, 0),
                         VX(pb[0], pb[1], 0, botC, 0, 0), VX(bb[0], bb[1], 0, botC, 0, 0) };
            gfx_tex(TEX_NONE);
            gfx_draw2d(GU_TRIANGLE_STRIP, v, 4);
        }
        prevOk = ok;
        pt[0] = tt[0]; pt[1] = tt[1]; pb[0] = bb[0]; pb[1] = bb[1];
    }
}

void render_scene_begin(const SceneView *v)
{
    g_view = *v;
    s_hsy = sinf(v->carYaw); s_hcy = cosf(v->carYaw);
    float f[3] = { v->target[0] - v->eye[0], v->target[1] - v->eye[1], v->target[2] - v->eye[2] };
    float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 1e-5f) { f[0] = 0; f[1] = 0; f[2] = 1; fl = 1; }
    for (int i = 0; i < 3; i++) g_camF[i] = f[i] / fl;
    float rx = -g_camF[2], rz = g_camF[0];
    float rl = sqrtf(rx * rx + rz * rz);
    if (rl < 1e-5f) { rx = 1.0f; rz = 0.0f; rl = 1.0f; }
    g_camR[0] = rx / rl; g_camR[1] = 0.0f; g_camR[2] = rz / rl;
    /* up = right x forward */
    g_camU[0] = g_camR[1] * g_camF[2] - g_camR[2] * g_camF[1];
    g_camU[1] = g_camR[2] * g_camF[0] - g_camR[0] * g_camF[2];
    g_camU[2] = g_camR[0] * g_camF[1] - g_camR[1] * g_camF[0];
    s_focal = (SCR_H * 0.5f) / tanf(v->fov * 0.5f * PI_F / 180.0f);

    s_nb = 0; s_btex = -99;
    gfx_clear(s_env.fog);
    draw_sky();
    draw_hills();
    gfx_camera(v->eye, v->target, v->fov, v->hideCar ? 0.6f : 1.0f, s_env.fogFar + 140.0f);
    gfx_fog(s_env.fogNear, s_env.fogFar, s_env.fog);
    gfx_blend(0);
    gfx_depth(1, 1);
}

void render_scene_end(const Track *t)
{
    (void)t;
    b_flush();
    draw_skids();
    draw_particles();
    b_flush();
    gfx_blend(0);
    gfx_depth(1, 1);
    gfx_fog(0, 0, 0);
    /* vineta suave en los bordes */
    gfx_2d();
    gfx_rect_v(0, 0, SCR_W, 46, COL(0, 0, 0, 70), COL(0, 0, 0, 0));
    gfx_rect_v(0, SCR_H - 46, SCR_W, 46, COL(0, 0, 0, 0), COL(0, 0, 0, 80));
    gfx_rect_h(0, 0, 70, SCR_H, COL(0, 0, 0, 70), COL(0, 0, 0, 0));
    gfx_rect_h(SCR_W - 70, 0, 70, SCR_H, COL(0, 0, 0, 0), COL(0, 0, 0, 70));
}

void render_set_start_lights(int n) { g_startLights = n; }

/* ------------------------------------------------------------------ particles */
typedef struct { float p[3], v[3], life, maxLife, size; uint32_t col; int type; } Part;
#define MAX_PART 220
static Part s_part[MAX_PART];
static int s_partNext = 0;

void render_emit(int type, float x, float y, float z, float vx, float vy, float vz, float life, float size, uint32_t col)
{
    Part *p = NULL;
    for (int i = 0; i < MAX_PART; i++) {
        int k = (s_partNext + i) % MAX_PART;
        if (s_part[k].life <= 0.0f) { p = &s_part[k]; s_partNext = (k + 1) % MAX_PART; break; }
    }
    if (!p) { p = &s_part[s_partNext]; s_partNext = (s_partNext + 1) % MAX_PART; }
    p->type = type; p->p[0] = x; p->p[1] = y; p->p[2] = z; p->v[0] = vx; p->v[1] = vy; p->v[2] = vz;
    p->life = p->maxLife = life; p->size = size; p->col = col;
}

void render_update_particles(float dt)
{
    for (int i = 0; i < MAX_PART; i++) {
        Part *p = &s_part[i];
        if (p->life <= 0.0f) continue;
        p->life -= dt;
        switch (p->type) {
        case PT_SMOKE: { float d = 1.0f - 1.6f * dt; p->v[0] *= d; p->v[2] *= d; p->v[1] += 0.9f * dt; p->size += 2.2f * dt; break; }
        case PT_DUST:  { float d = 1.0f - 2.2f * dt; p->v[0] *= d; p->v[2] *= d; p->v[1] += 0.5f * dt; p->size += 1.8f * dt; break; }
        case PT_SPARK: p->v[1] -= 9.8f * dt; break;
        case PT_SPRAY: { float d = 1.0f - 1.2f * dt; p->v[0] *= d; p->v[2] *= d; p->v[1] -= 3.0f * dt; p->size += 1.0f * dt; break; }
        }
        for (int k = 0; k < 3; k++) p->p[k] += p->v[k] * dt;
    }
}

void draw_particles(void)
{
    b_flush();
    gfx_depth(1, 0);
    for (int pass = 0; pass < 2; pass++) {
        gfx_blend(pass == 0 ? 1 : 2);
        b_begin(TEX_SOFT);
        for (int i = 0; i < MAX_PART; i++) {
            const Part *p = &s_part[i];
            if (p->life <= 0.0f) continue;
            if ((p->type == PT_SPARK) != (pass == 1)) continue;
            float t = p->life / p->maxLife;
            int a = (int)((p->col >> 24) * (p->type == PT_SPARK ? 1.0f : t * (0.4f + 0.6f * t)));
            uint32_t c = COL_ALPHA(p->col, a);
            float s = p->size;
            float rx = g_camR[0] * s, ry = 0.0f, rz = g_camR[2] * s;
            float ux = g_camU[0] * s, uy = g_camU[1] * s, uz = g_camU[2] * s;
            float x = p->p[0], y = p->p[1], z = p->p[2];
            b_quad(VX(x - rx - ux, y - ry - uy, z - rz - uz, c, 0, 1), VX(x + rx - ux, y + ry - uy, z + rz - uz, c, 1, 1),
                   VX(x + rx + ux, y + ry + uy, z + rz + uz, c, 1, 0), VX(x - rx + ux, y - ry + uy, z - rz + uz, c, 0, 0));
        }
        b_flush();
    }
    gfx_blend(0);
    gfx_depth(1, 1);
}

/* ------------------------------------------------------------------ skid marks */
typedef struct { float p[4][3]; uint8_t a; } SkidQuad;
#define MAX_SKID 520
static SkidQuad s_skid[MAX_SKID];
static int s_skidNext = 0, s_skidCount = 0;
static struct { float l[3], r[3]; int valid; } s_chain[4];

void render_skid_clear(void)
{
    s_skidNext = s_skidCount = 0;
    for (int i = 0; i < 4; i++) s_chain[i].valid = 0;
    memset(s_part, 0, sizeof(s_part));
}

void render_skid(int wheel, float x, float y, float z, float yaw, float intensity)
{
    if (wheel < 0 || wheel > 3) return;
    if (intensity < 0.12f) { s_chain[wheel].valid = 0; return; }
    float cy = cosf(yaw), sy = sinf(yaw);
    float hw = 0.11f;
    float L[3] = { x + cy * hw, y + 0.04f, z - sy * hw };
    float R[3] = { x - cy * hw, y + 0.04f, z - (-sy) * hw };
    R[2] = z + sy * hw;
    if (s_chain[wheel].valid) {
        float dx = x - (s_chain[wheel].l[0] + s_chain[wheel].r[0]) * 0.5f;
        float dz = z - (s_chain[wheel].l[2] + s_chain[wheel].r[2]) * 0.5f;
        float d2 = dx * dx + dz * dz;
        if (d2 < 0.35f * 0.35f) return;
        if (d2 > 4.0f * 4.0f) { s_chain[wheel].valid = 0; }
    }
    if (s_chain[wheel].valid) {
        SkidQuad *q = &s_skid[s_skidNext];
        memcpy(q->p[0], s_chain[wheel].l, sizeof(float) * 3);
        memcpy(q->p[1], L, sizeof(float) * 3);
        memcpy(q->p[2], R, sizeof(float) * 3);
        memcpy(q->p[3], s_chain[wheel].r, sizeof(float) * 3);
        q->a = (uint8_t)clampf(intensity * 150.0f, 20.0f, 150.0f);
        s_skidNext = (s_skidNext + 1) % MAX_SKID;
        if (s_skidCount < MAX_SKID) s_skidCount++;
    }
    memcpy(s_chain[wheel].l, L, sizeof(L));
    memcpy(s_chain[wheel].r, R, sizeof(R));
    s_chain[wheel].valid = 1;
}

void draw_skids(void)
{
    if (s_skidCount == 0) return;
    b_flush();
    gfx_blend(1);
    gfx_depth(1, 0);
    b_begin(TEX_NONE);
    float maxd2 = 55.0f * 55.0f;
    for (int i = 0; i < s_skidCount; i++) {
        const SkidQuad *q = &s_skid[i];
        float dx = q->p[0][0] - g_view.eye[0], dz = q->p[0][2] - g_view.eye[2];
        if (dx * dx + dz * dz > maxd2) continue;
        uint32_t c = COL(8, 8, 8, q->a);
        b_quad(VX(q->p[0][0], q->p[0][1], q->p[0][2], c, 0, 0), VX(q->p[1][0], q->p[1][1], q->p[1][2], c, 0, 0),
               VX(q->p[2][0], q->p[2][1], q->p[2][2], c, 0, 0), VX(q->p[3][0], q->p[3][1], q->p[3][2], c, 0, 0));
    }
    b_flush();
    gfx_blend(0);
    gfx_depth(1, 1);
}

/* ------------------------------------------------------------------ rain overlay */
void render_rain_overlay(float intensity, float speedKmh, float time)
{
    int n = (int)(110.0f * intensity);
    if (n <= 0) return;
    gfx_2d();
    gfx_tex(TEX_NONE);
    Vtx *v = gfx_alloc(n * 6);
    float slant = 5.0f + speedKmh * 0.12f;
    int k = 0;
    for (int i = 0; i < n; i++) {
        uint32_t h1 = (uint32_t)(i * 2654435761u), h2 = (uint32_t)(i * 40503u + 977u);
        float rx = (h1 >> 8 & 0xFFFF) / 65535.0f, ry = (h2 >> 4 & 0xFFFF) / 65535.0f;
        float spd = 520.0f + (h1 & 255) * 2.0f;
        float y = fmodf(ry * (SCR_H + 40.0f) + time * spd, SCR_H + 40.0f) - 20.0f;
        float x = fmodf(rx * (SCR_W + 80.0f) - y * slant / 40.0f + 80.0f, SCR_W + 80.0f) - 40.0f;
        float len = 9.0f + (h2 & 15);
        float x1 = x - slant * len / 40.0f, y1 = y + len;
        uint32_t c = COL(210, 220, 240, 70);
        v[k++] = VX(x, y, 0, c, 0, 0); v[k++] = VX(x + 1.2f, y, 0, c, 0, 0); v[k++] = VX(x1, y1, 0, c, 0, 0);
        v[k++] = VX(x + 1.2f, y, 0, c, 0, 0); v[k++] = VX(x1 + 1.2f, y1, 0, c, 0, 0); v[k++] = VX(x1, y1, 0, c, 0, 0);
    }
    sceGuDrawArray(GU_TRIANGLES, VTX_FMT | GU_TRANSFORM_2D, k, 0, v);
}
