#ifndef RENDER_H
#define RENDER_H

#include "gfx.h"
#include "track.h"
#include "vehicle.h"

/* ---------------------------------------------------------------- environment */
enum { TOD_DAY = 0, TOD_SUNSET, TOD_NIGHT, TOD_COUNT };

typedef struct {
    float amb;                 /* ambient brightness multiplier */
    float tint[3];             /* colour tint multiplier */
    uint32_t zenith, horizon, fog;
    float fogNear, fogFar;
    float sunDir[3];
    uint32_t sunColor;
    int night;
} EnvParams;

void render_init(void);
void render_set_env(int weather, int tod);
const EnvParams *render_env(void);
float render_light_at(float x, float z);       /* extra headlight contribution, 0..1 */

/* ---------------------------------------------------------------- batching */
typedef struct { float o[3], l[3], u[3], f[3]; } Frame;
void frame_make(Frame *F, float x, float y, float z, float yaw, float pitch, float roll);
void frame_pt(const Frame *F, float lx, float ly, float lz, float out[3]);

void b_begin(int tex);
void b_tri(Vtx a, Vtx b, Vtx c);
void b_quad(Vtx a, Vtx b, Vtx c, Vtx d);       /* a,b,c,d go around the quad */
void b_flush(void);
/* box in a frame: centre (cx,cy,cz), half sizes; face shading is built in */
void b_box(const Frame *F, float cx, float cy, float cz, float hx, float hy, float hz, uint32_t col);
/* frustum-like box: bottom half-size (bx,bz) and top half-size (tx,tz), heights y0..y1 */
void b_frustum(const Frame *F, float cx, float zc, float y0, float y1, float bx, float bz, float tx, float tz,
               float topShift, uint32_t colTop, uint32_t colSide);
uint32_t shade_col(uint32_t c, float f);       /* applies environment ambient/tint as well */

/* ---------------------------------------------------------------- scene */
typedef struct {
    const Car *car;
    float steer;               /* front wheel angle, rad */
    int brakeLights;
    int headlights;
    uint32_t color;
    int alpha;                 /* 255 solid, <255 ghost */
    float y, pitch, roll;      /* ground height / body attitude */
    int lod;                   /* 0 full, 1 simple */
} DrawCar;

typedef struct {
    float eye[3], target[3], fov;
    int camIdx;                /* track sample nearest to the camera */
    int hideCar;               /* cockpit view */
    float speedKmh;
    float rainIntensity;
    float carPos[3], carYaw;   /* player pose, for headlight illumination */
    int headlightsOn;
} SceneView;

void render_scene_begin(const SceneView *v);
void render_scene_track(const Track *t);
void render_car(const DrawCar *d);
void render_scene_end(const Track *t);            /* particles, skid marks, fog off */

/* particles / decals */
enum { PT_SMOKE = 0, PT_DUST, PT_SPARK, PT_SPRAY };
void render_emit(int type, float x, float y, float z, float vx, float vy, float vz, float life, float size, uint32_t col);
void render_update_particles(float dt);
void render_skid(int wheelId, float x, float y, float z, float yaw, float intensity);
void render_skid_clear(void);

void render_set_start_lights(int n);              /* 0..5 red lights on, 6 = green */
void render_rain_overlay(float intensity, float speedKmh, float time);

#endif
