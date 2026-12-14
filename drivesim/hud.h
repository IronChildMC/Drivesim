#ifndef HUD_H
#define HUD_H

#include "track.h"
#include "gfx.h"

#define HUD_MAX_DOTS 8

typedef struct {
    float speed; const char *unit;
    float rpm, rpmMax, redline; int limiter;
    int gear, automatic;
    int lap, laps;
    float curTime, lastTime, bestTime, delta; int hasDelta;
    int pos, total;
    int absAct, tcAct, escAct, absOn, tcOn, escOn;
    float throttle, brake, steer;
    float damage;
    float gx, gy;                       /* g-forces: lateral, longitudinal */
    char msg[48]; float msgTime;
    int countdown;                      /* 3,2,1 shown big, 0 = none */
    int fps;
    int showMap;
    int nDots; float dotX[HUD_MAX_DOTS], dotZ[HUD_MAX_DOTS]; uint32_t dotCol[HUD_MAX_DOTS];
    float sector[3]; int nSector;       /* completed sector times of the current lap */
    float surfaceWarn;                  /* 0..1 off-track flash */
    int driftMode, driftScore; float driftAngle;
} HudData;

void hud_init(const Track *t);
void hud_draw(const HudData *h);
void hud_cockpit(float steerAngle, float lockRad);
void fmt_time(char *out, float sec);       /* m:ss.mmm */

#endif
