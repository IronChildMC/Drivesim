#ifndef GFX_H
#define GFX_H

#include <pspgu.h>
#include <stdint.h>
#include "common.h"
#include "font_data.h"

#define SCR_W 480
#define SCR_H 272

/* One vertex layout for everything: uv + ABGR colour + position (24 bytes). */
typedef struct { float u, v; uint32_t c; float x, y, z; } Vtx;
#define VTX_FMT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF)

extern int g_lang;
const char *tr(const char *s);

enum { TEX_NONE = -1, TEX_ROAD = 0, TEX_GRASS, TEX_GRAVEL, TEX_SOFT, TEX_FONT /* .. TEX_FONT+FONT_COUNT-1 */, TEX_COUNT = TEX_FONT + FONT_COUNT };

static inline uint32_t COL(int r, int g, int b, int a)
{
    r = r < 0 ? 0 : (r > 255 ? 255 : r);
    g = g < 0 ? 0 : (g > 255 ? 255 : g);
    b = b < 0 ? 0 : (b > 255 ? 255 : b);
    a = a < 0 ? 0 : (a > 255 ? 255 : a);
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}
static inline uint32_t COL_SCALE(uint32_t c, float f)
{
    int r = (int)((c & 255) * f), g = (int)(((c >> 8) & 255) * f), b = (int)(((c >> 16) & 255) * f);
    return COL(r, g, b, (int)(c >> 24));
}
static inline uint32_t COL_MIX(uint32_t a, uint32_t b, float t)
{
    int ar = a & 255, ag = (a >> 8) & 255, ab = (a >> 16) & 255, aa = a >> 24;
    int br = b & 255, bg = (b >> 8) & 255, bb = (b >> 16) & 255, ba = b >> 24;
    return COL((int)(ar + (br - ar) * t), (int)(ag + (bg - ag) * t), (int)(ab + (bb - ab) * t), (int)(aa + (ba - aa) * t));
}
static inline uint32_t COL_ALPHA(uint32_t c, int a) { return (c & 0x00FFFFFFu) | ((uint32_t)(a < 0 ? 0 : (a > 255 ? 255 : a)) << 24); }
static inline Vtx VX(float x, float y, float z, uint32_t c, float u, float v)
{
    Vtx t; t.u = u; t.v = v; t.c = c; t.x = x; t.y = y; t.z = z; return t;
}

void gfx_init(void);
void gfx_shutdown(void);
void gfx_begin_frame(void);
void gfx_end_frame(void);                 /* finish list, sync, vsync, swap */
void gfx_clear(uint32_t color);

/* 3D */
void gfx_camera(const float eye[3], const float target[3], float fovDeg, float nearZ, float farZ);
void gfx_fog(float nearD, float farD, uint32_t color);   /* farD <= 0 turns fog off */
void gfx_tex(int id);
void gfx_depth(int test, int write);
void gfx_blend(int mode);                 /* 0 off, 1 alpha, 2 additive */
void gfx_cull(int on);
void gfx_draw3d(int prim, const Vtx *v, int n);
Vtx *gfx_alloc(int n);                    /* vertex memory taken from the display list */
void gfx_submit3d(int prim, const Vtx *v, int n);

/* 2D (pixels, origin top-left) */
void gfx_2d(void);
void gfx_draw2d(int prim, const Vtx *v, int n);
void gfx_rect(float x, float y, float w, float h, uint32_t c);
void gfx_rect_v(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
void gfx_rect_h(float x, float y, float w, float h, uint32_t left, uint32_t right);
void gfx_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c);
void gfx_line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void gfx_arc(float cx, float cy, float r0, float r1, float a0, float a1, uint32_t c, int segs);
void gfx_circle(float cx, float cy, float r, uint32_t c, int segs);
void gfx_polyline(const float *xy, int n, int closed, float w, uint32_t c);
/* scale 1.0 == 20 px font; anything below 12 px is bumped up so text stays legible */
void gfx_text(float x, float y, float scale, uint32_t c, const char *s);
void gfx_text_c(float cx, float y, float scale, uint32_t c, const char *s);   /* centred */
void gfx_text_r(float rx, float y, float scale, uint32_t c, const char *s);   /* right aligned */
float gfx_text_w(float scale, const char *s);

/* misc */
void gfx_screenshot_hint(void);

#endif
