#ifndef RENDER_INT_H
#define RENDER_INT_H

#include "render.h"

/* shared between render.c, world.c and carmodel.c */
extern SceneView g_view;
extern float g_camF[3], g_camR[3], g_camU[3];     /* camera basis (forward, right, up) */
extern int g_weather;
extern int g_startLights;

/* colour with ambient, tint, wetness and (at night) headlight illumination at a world position */
uint32_t lit_col(uint32_t base, float f, float x, float z);
uint32_t lit_col_a(uint32_t base, float f, float add);
void draw_particles(void);
void draw_skids(void);

#endif
