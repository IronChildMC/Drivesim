#ifndef COMMON_H
#define COMMON_H

#include <math.h>
#include <stdint.h>

#define PI_F 3.14159265f
#define TWO_PI_F 6.28318531f
#define GRAV 9.81f
#define RHO_AIR 1.2f

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float signf(float v) { return v < 0.0f ? -1.0f : 1.0f; }
static inline float absf(float v) { return v < 0.0f ? -v : v; }
static inline float smoothstepf(float e0, float e1, float x)
{
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
static inline float wrap_pi(float a)
{
    while (a > PI_F) a -= TWO_PI_F;
    while (a < -PI_F) a += TWO_PI_F;
    return a;
}

/* Surfaces */
enum { SURF_ASPHALT = 0, SURF_KERB, SURF_GRASS, SURF_GRAVEL, SURF_COUNT };

/* Weather */
enum { WEATHER_CLEAR = 0, WEATHER_RAIN = 1 };

/* Driver inputs, already mapped from the PSP pad (see main.c) */
typedef struct {
    float steer;      /* -1..1, positive = left */
    float throttle;   /* 0..1 */
    float brake;      /* 0..1 */
    float handbrake;  /* 0..1 */
    int shiftUp;      /* edge-triggered, manual gearbox */
    int shiftDown;
} Controls;

#endif
