/*
 * Thin layer over sceGu/sceGum: frame management, procedural textures, 2D/3D primitives, text.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <string.h>
#include "gfx.h"

#define BUF_W 512
#define LIST_WORDS (1 << 20)          /* 4 MB command list + dynamic vertex memory */

static unsigned int __attribute__((aligned(16))) s_list[LIST_WORDS];

static uint32_t __attribute__((aligned(16))) s_texRoad[128 * 64];
static uint32_t __attribute__((aligned(16))) s_texGrass[64 * 64];
static uint32_t __attribute__((aligned(16))) s_texGravel[64 * 64];
static uint32_t __attribute__((aligned(16))) s_texSoft[32 * 32];
/* all font atlases expanded to RGBA8888 (white + alpha) at start-up: no CLUT needed */
#define FONT_TEX_PIXELS (256 * 128 + 256 * 256 + 512 * 256 + 512 * 512)
static uint32_t __attribute__((aligned(16))) s_fontTex[FONT_TEX_PIXELS];
static uint32_t *s_fontPtr[FONT_COUNT];

static int s_curTex = -2;
static int s_mode2d = 0;

/* ------------------------------------------------------------------ textures */
static uint32_t hash2(int x, int y, int seed)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float rnd2(int x, int y, int seed) { return (hash2(x, y, seed) & 0xFFFF) / 65535.0f; }

static void gen_road(void)
{
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 128; x++) {
            float n = rnd2(x, y, 1);
            float base = 64.0f + (n - 0.5f) * 14.0f;
            if (rnd2(x, y, 7) > 0.97f) base += 22.0f;                  /* bright aggregate */
            if (rnd2(x, y, 9) < 0.02f) base -= 18.0f;                  /* dark pits */
            float u = (x + 0.5f) / 128.0f;
            float lane = expf(-(u - 0.27f) * (u - 0.27f) * 120.0f) + expf(-(u - 0.73f) * (u - 0.73f) * 120.0f);
            base -= 7.0f * lane;                                       /* worn rubber lines */
            float r = base, g = base, b = base + 2.0f;
            int edge = (x >= 4 && x <= 6) || (x >= 121 && x <= 123);
            int dash = (x >= 63 && x <= 64) && (y < 32);
            if (edge || dash) {
                float w = 215.0f + (n - 0.5f) * 30.0f;
                if (rnd2(x, y, 3) < 0.10f) w = base + 30.0f;           /* chipped paint */
                r = g = b = w;
            }
            s_texRoad[y * 128 + x] = COL((int)r, (int)g, (int)b, 255);
        }
    }
}

static void gen_grass(void)
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            float n = rnd2(x, y, 11), s = rnd2(x, 0, 13);     /* column streaks */
            float k = 0.78f + 0.25f * n + 0.20f * (s - 0.5f);
            if (rnd2(x, y, 17) > 0.94f) k += 0.22f;
            s_texGrass[y * 64 + x] = COL((int)(58 * k), (int)(108 * k), (int)(38 * k), 255);
        }
}

static void gen_gravel(void)
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            float n = rnd2(x, y, 21);
            float k = 0.62f + 0.55f * n;
            if (rnd2(x, y, 23) > 0.9f) k *= 0.6f;
            s_texGravel[y * 64 + x] = COL((int)(158 * k), (int)(140 * k), (int)(112 * k), 255);
        }
}

static void gen_soft(void)
{
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            float dx = (x - 15.5f) / 15.5f, dy = (y - 15.5f) / 15.5f;
            float d = 1.0f - sqrtf(dx * dx + dy * dy);
            if (d < 0.0f) d = 0.0f;
            d = d * d * (3.0f - 2.0f * d);
            s_texSoft[y * 32 + x] = COL(255, 255, 255, (int)(d * 255.0f));
        }
}

/* ------------------------------------------------------------------ init */
void gfx_init(void)
{
    gen_road(); gen_grass(); gen_gravel(); gen_soft();
    {
        uint32_t *p = s_fontTex;
        for (int f = 0; f < FONT_COUNT; f++) {
            s_fontPtr[f] = p;
            int n = g_fonts[f].tw * g_fonts[f].th;
            for (int i = 0; i < n; i++) p[i] = COL(255, 255, 255, g_fonts[f].atlas[i]);
            p += n;
        }
    }
    sceKernelDcacheWritebackAll();

    sceGuInit();
    sceGuStart(GU_DIRECT, s_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)0x88000, BUF_W);
    sceGuDepthBuffer((void *)0x110000, BUF_W);
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CLIP_PLANES);          /* clip against near/far instead of dropping whole triangles */
    sceGuFrontFace(GU_CW);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuDisable(GU_LIGHTING);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

void gfx_shutdown(void)
{
    sceGuTerm();
}

void gfx_begin_frame(void)
{
    sceGuStart(GU_DIRECT, s_list);
    s_curTex = -2;
    s_mode2d = 0;
    sceGuDisable(GU_BLEND);
    sceGuDepthMask(0);
}

void gfx_end_frame(void)
{
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

void gfx_clear(uint32_t color)
{
    sceGuClearColor(color);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
}

/* ------------------------------------------------------------------ state */
void gfx_tex(int id)
{
    if (id == s_curTex) return;
    s_curTex = id;
    switch (id) {
    case TEX_NONE:
        sceGuDisable(GU_TEXTURE_2D);
        return;
    case TEX_ROAD:
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, 128, 64, 128, s_texRoad);
        sceGuTexWrap(GU_CLAMP, GU_REPEAT);
        break;
    case TEX_GRASS:
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, 64, 64, 64, s_texGrass);
        sceGuTexWrap(GU_REPEAT, GU_REPEAT);
        break;
    case TEX_GRAVEL:
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, 64, 64, 64, s_texGravel);
        sceGuTexWrap(GU_REPEAT, GU_REPEAT);
        break;
    case TEX_SOFT:
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, 32, 32, 32, s_texSoft);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        break;
    default: {
        int f = id - TEX_FONT;
        if (f < 0 || f >= FONT_COUNT) break;
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, g_fonts[f].tw, g_fonts[f].th, g_fonts[f].tw, s_fontPtr[f]);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        break; }
    }
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
}

void gfx_depth(int test, int write)
{
    if (test) sceGuEnable(GU_DEPTH_TEST); else sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(write ? 0 : 0xffff);
}

void gfx_blend(int mode)
{
    if (mode == 0) { sceGuDisable(GU_BLEND); return; }
    sceGuEnable(GU_BLEND);
    if (mode == 1) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    else sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
}

void gfx_cull(int on)
{
    if (on) sceGuEnable(GU_CULL_FACE); else sceGuDisable(GU_CULL_FACE);
}

void gfx_fog(float nearD, float farD, uint32_t color)
{
    if (farD <= 0.0f) { sceGuDisable(GU_FOG); return; }
    sceGuFog(nearD, farD, color);
    sceGuEnable(GU_FOG);
}

void gfx_camera(const float eye[3], const float target[3], float fovDeg, float nearZ, float farZ)
{
    s_mode2d = 0;
    sceGuEnable(GU_DEPTH_TEST);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(fovDeg, (float)SCR_W / (float)SCR_H, nearZ, farZ);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    ScePspFVector3 e = { eye[0], eye[1], eye[2] };
    ScePspFVector3 t = { target[0], target[1], target[2] };
    ScePspFVector3 up = { 0.0f, 1.0f, 0.0f };
    sceGumLookAt(&e, &t, &up);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();
}

/* ------------------------------------------------------------------ drawing */
Vtx *gfx_alloc(int n)
{
    return (Vtx *)sceGuGetMemory(n * (int)sizeof(Vtx));
}

void gfx_submit3d(int prim, const Vtx *v, int n)
{
    sceGuDrawArray(prim, VTX_FMT | GU_TRANSFORM_3D, n, 0, v);
}

void gfx_draw3d(int prim, const Vtx *v, int n)
{
    Vtx *d = gfx_alloc(n);
    memcpy(d, v, n * sizeof(Vtx));
    sceGuDrawArray(prim, VTX_FMT | GU_TRANSFORM_3D, n, 0, d);
}

void gfx_2d(void)
{
    s_mode2d = 1;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_FOG);
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    sceGumUpdateMatrix();
    gfx_blend(1);
}

void gfx_draw2d(int prim, const Vtx *v, int n)
{
    Vtx *d = gfx_alloc(n);
    memcpy(d, v, n * sizeof(Vtx));
    sceGuDrawArray(prim, VTX_FMT | GU_TRANSFORM_2D, n, 0, d);
}

void gfx_rect(float x, float y, float w, float h, uint32_t c)
{
    gfx_rect_v(x, y, w, h, c, c);
}

void gfx_rect_v(float x, float y, float w, float h, uint32_t top, uint32_t bottom)
{
    gfx_tex(TEX_NONE);
    Vtx v[4] = { VX(x, y, 0, top, 0, 0), VX(x + w, y, 0, top, 0, 0), VX(x, y + h, 0, bottom, 0, 0), VX(x + w, y + h, 0, bottom, 0, 0) };
    gfx_draw2d(GU_TRIANGLE_STRIP, v, 4);
}

void gfx_rect_h(float x, float y, float w, float h, uint32_t left, uint32_t right)
{
    gfx_tex(TEX_NONE);
    Vtx v[4] = { VX(x, y, 0, left, 0, 0), VX(x + w, y, 0, right, 0, 0), VX(x, y + h, 0, left, 0, 0), VX(x + w, y + h, 0, right, 0, 0) };
    gfx_draw2d(GU_TRIANGLE_STRIP, v, 4);
}

void gfx_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c)
{
    gfx_tex(TEX_NONE);
    Vtx v[4] = { VX(x0, y0, 0, c, 0, 0), VX(x1, y1, 0, c, 0, 0), VX(x3, y3, 0, c, 0, 0), VX(x2, y2, 0, c, 0, 0) };
    gfx_draw2d(GU_TRIANGLE_STRIP, v, 4);
}

void gfx_line(float x0, float y0, float x1, float y1, float w, uint32_t c)
{
    float dx = x1 - x0, dy = y1 - y0;
    float l = sqrtf(dx * dx + dy * dy);
    if (l < 1e-4f) return;
    float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
    gfx_quad(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}

void gfx_arc(float cx, float cy, float r0, float r1, float a0, float a1, uint32_t c, int segs)
{
    if (segs < 1) segs = 1;
    gfx_tex(TEX_NONE);
    Vtx *v = gfx_alloc((segs + 1) * 2);
    for (int i = 0; i <= segs; i++) {
        float a = a0 + (a1 - a0) * i / segs;
        float ca = cosf(a), sa = sinf(a);
        v[i * 2]     = VX(cx + ca * r0, cy + sa * r0, 0, c, 0, 0);
        v[i * 2 + 1] = VX(cx + ca * r1, cy + sa * r1, 0, c, 0, 0);
    }
    sceGuDrawArray(GU_TRIANGLE_STRIP, VTX_FMT | GU_TRANSFORM_2D, (segs + 1) * 2, 0, v);
}

void gfx_circle(float cx, float cy, float r, uint32_t c, int segs)
{
    gfx_tex(TEX_NONE);
    Vtx *v = gfx_alloc(segs + 2);
    v[0] = VX(cx, cy, 0, c, 0, 0);
    for (int i = 0; i <= segs; i++) {
        float a = TWO_PI_F * i / segs;
        v[i + 1] = VX(cx + cosf(a) * r, cy + sinf(a) * r, 0, c, 0, 0);
    }
    sceGuDrawArray(GU_TRIANGLE_FAN, VTX_FMT | GU_TRANSFORM_2D, segs + 2, 0, v);
}

void gfx_polyline(const float *xy, int n, int closed, float w, uint32_t c)
{
    int segs = closed ? n : n - 1;
    for (int i = 0; i < segs; i++) {
        int j = (i + 1) % n;
        gfx_line(xy[i * 2], xy[i * 2 + 1], xy[j * 2], xy[j * 2 + 1], w, c);
    }
}

/* ------------------------------------------------------------------ text */
#define MIN_FONT_PX 12.0f

static int next_glyph(const char **s)
{
    static const unsigned short ex[16] = { 0xC1,0xC9,0xCD,0xD3,0xDA,0xDC,0xD1,0xBF,0xA1,0xE1,0xE9,0xED,0xF3,0xFA,0xFC,0xF1 };
    unsigned c = (unsigned char)*(*s)++;
    if (c >= 32 && c < 127) return (int)c - 32;
    if ((c == 0xC2 || c == 0xC3) && **s) {
        c = ((c & 0x1F) << 6) | ((unsigned char)*(*s)++ & 0x3F);
        for (int i = 0; i < 16; i++) if (ex[i] == c) return 96 + i;
    }
    return '?' - 32;
}

/* pick the pre-rendered size closest to the requested pixel size; returns the index and draw factor */
static int pick_font(float scale, float *factor)
{
    float px = scale * 20.0f;
    if (px < MIN_FONT_PX) px = MIN_FONT_PX;
    int best = 0;
    float bestErr = 1e9f;
    for (int i = 0; i < FONT_COUNT; i++) {
        float r = px / g_fonts[i].size;
        float err = r > 1.0f ? r : 1.0f / r;
        if (err < bestErr) { bestErr = err; best = i; }
    }
    *factor = px / g_fonts[best].size;
    return best;
}

float gfx_text_w(float scale, const char *s)
{
    s = tr(s);
    float f;
    const FontDef *fd = &g_fonts[pick_font(scale, &f)];
    float w = 0.0f;
    while (*s) w += fd->adv[next_glyph(&s)] * f;
    return w;
}

static void text_pass(float x, float y, float scale, uint32_t c, const char *s)
{
    int n = (int)strlen(s);
    if (n <= 0) return;
    if (n > 96) n = 96;
    float f;
    int fi = pick_font(scale, &f);
    const FontDef *fd = &g_fonts[fi];
    gfx_tex(TEX_FONT + fi);
    Vtx *v = gfx_alloc(n * 2);
    int k = 0;
    float cw = fd->cw * f, ch = fd->ch * f;
    float pen = 0.0f;
    float y0 = floorf(y + 0.5f);
    for (int i = 0; i < n && *s; i++) {
        int g = next_glyph(&s);
        if (g != 0) {
            float gx = floorf(x + pen + 0.5f);              /* whole pixels keep the glyphs crisp */
            /* GU_TRANSFORM_2D: texture coordinates are in texels, not 0..1 */
            float u0 = (float)((g % fd->cols) * fd->cw);
            float v0 = (float)((g / fd->cols) * fd->ch);
            float u1 = u0 + (float)fd->cw, v1 = v0 + (float)fd->ch;
            v[k++] = VX(gx, y0, 0, c, u0, v0);
            v[k++] = VX(gx + cw, y0 + ch, 0, c, u1, v1);
        }
        pen += fd->adv[g] * f;
    }
    if (k > 0) sceGuDrawArray(GU_SPRITES, VTX_FMT | GU_TRANSFORM_2D, k, 0, v);
}

void gfx_text(float x, float y, float scale, uint32_t c, const char *s)
{
    s = tr(s);
    float o = scale > 0.8f ? 2.0f : 1.0f;
    text_pass(x + o, y + o, scale, COL(0, 0, 0, (int)((c >> 24) * 0.85f)), s);
    text_pass(x, y, scale, c, s);
}

void gfx_text_c(float cx, float y, float scale, uint32_t c, const char *s)
{
    gfx_text(cx - gfx_text_w(scale, s) * 0.5f, y, scale, c, s);
}

void gfx_text_r(float rx, float y, float scale, uint32_t c, const char *s)
{
    gfx_text(rx - gfx_text_w(scale, s), y, scale, c, s);
}

void gfx_screenshot_hint(void) {}
