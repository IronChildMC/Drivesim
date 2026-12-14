#ifndef GAME_INT_H
#define GAME_INT_H

#include "game.h"
#include "render.h"
#include "ai.h"
#include "hud.h"
#include "audio.h"

#define MAX_RACERS 6
#define TRACE_N 450
#define GHOST_MAX 4400
#define GHOST_DT 0.05f

typedef struct {
    Car car;
    Controls in;
    int isAI;
    const CarSpec *spec;
    uint32_t color;
    char name[16];
    int idx;                          /* nearest track sample (query hint) */
    TrackQuery q;
    GroundInfo gi;
    float lane, laneTarget, skill, vscale;
    AiProfile *prof;
    int lapNum;                       /* 0 = before the first crossing */
    float prevS, s, progress, lapStart, bestLap, lastLap;
    int finished; float finishTime;
    int pos, lapValid;
    float vy_, pitch, roll;           /* visual body attitude */
    int brakeLight;
} Racer;

typedef struct { float x[GHOST_MAX], z[GHOST_MAX], yaw[GHOST_MAX]; int n; int car, weather; float lapTime; } Ghost;

extern Track g_track;
extern Racer g_r[MAX_RACERS];
extern int g_nr;
extern int g_mode;
extern int g_driftScore;
extern float g_driftAngle;
extern SessionState g_state;
extern float g_time, g_cd;
extern SurfaceTable g_st;
extern float g_bestTrace[TRACE_N], g_curTrace[TRACE_N];
extern int g_hasBestTrace;
extern Ghost g_ghostBest, g_ghostCur;
extern char g_msg[48]; extern float g_msgTime;
extern float g_shake;                   /* camera shake from impacts */
extern float g_impactFlash;
extern int g_lastPlayerSurface;
extern int g_fps;

void set_msg(const char *m, float t);
void view_update(float dt, const PlayerInput *pin);
void view_draw_scene(void);
void view_fx(float dt);
void view_hud(void);
void view_attract_cam(float t, float eye[3], float target[3]);
void view_reset(void);
void spawn_impact_fx(float x, float y, float z, float impact);

#endif
