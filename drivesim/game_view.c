/*
 * Camera, effects, scene drawing, HUD data and the menu backdrop.
 */
#include <string.h>
#include <stdio.h>
#include "game_int.h"

static int s_camMode = 0;                  /* 0 chase, 1 far chase, 2 bumper, 3 cockpit */
static float s_camYaw = 0.0f, s_camY = 0.0f;
static SceneView s_view;
static int s_camHint = -1;
static float s_warn = 0.0f;
static uint32_t s_rng = 12345u;

static int onTarmacAudio(const Car *c) { return c->surface == SURF_ASPHALT || c->surface == SURF_KERB; }
extern float g_camR[3];
static float g_camR_x(void) { return g_camR[0]; }
static float g_camR_z(void) { return g_camR[2]; }

static float frnd(void)
{
    s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5;
    return ((s_rng & 0xFFFF) / 32768.0f) - 1.0f;
}

void view_reset(void)
{
    Racer *p = &g_r[0];
    s_camYaw = p->car.yaw;
    s_camY = p->q.y + 2.0f;
    s_camHint = -1;
}

void spawn_impact_fx(float x, float y, float z, float impact)
{
    int n = (int)clampf(impact * 1.6f, 4.0f, 26.0f);
    for (int i = 0; i < n; i++)
        render_emit(PT_SPARK, x, y, z, frnd() * 5.0f, 1.5f + (frnd() + 1.0f) * 2.5f, frnd() * 5.0f, 0.5f + (frnd() + 1.0f) * 0.3f,
                    0.10f, COL(255, 200 + (int)(frnd() * 40), 90, 255));
    for (int i = 0; i < 4; i++)
        render_emit(PT_SMOKE, x, y, z, frnd() * 1.2f, 0.6f, frnd() * 1.2f, 1.2f, 0.7f, COL(150, 150, 150, 120));
}

/* ------------------------------------------------------------------ camera */
void view_update(float dt, const PlayerInput *pin)
{
    if (pin->camPressed) s_camMode = (s_camMode + 1) % 4;
    Racer *p = &g_r[0];
    Car *c = &p->car;
    const CarSpec *sp = c->spec;
    float speed = absf(c->vx), kmh = speed * 3.6f;
    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    float vwx = c->vx * sy + c->vy * cy, vwz = c->vx * cy - c->vy * sy;
    float velYaw = (c->vx > 4.0f) ? atan2f(vwx, vwz) : c->yaw;
    float tgtYaw = c->yaw + wrap_pi(velYaw - c->yaw) * 0.5f;
    s_camYaw += wrap_pi(tgtYaw - s_camYaw) * clampf(dt * 6.0f, 0.0f, 1.0f);

    float fov = 58.0f + clampf(kmh / 10.0f, 0.0f, 16.0f);
    float eye[3], tg[3];
    float ground = p->q.y;
    Frame F;
    frame_make(&F, c->x, ground, c->z, c->yaw, p->pitch, p->roll);
    switch (s_camMode) {
    default:
    case 0:
    case 1: {
        float dist = s_camMode ? 9.5f : 6.2f, hgt = s_camMode ? 3.3f : 1.8f;
        float fx = sinf(s_camYaw), fz = cosf(s_camYaw);
        eye[0] = c->x - fx * dist; eye[2] = c->z - fz * dist;
        float wantY = ground + hgt;
        s_camY += (wantY - s_camY) * clampf(dt * 7.0f, 0.0f, 1.0f);
        if (s_camY < ground + 0.9f) s_camY = ground + 0.9f;
        eye[1] = s_camY;
        tg[0] = c->x + fx * 9.0f; tg[1] = ground + 1.1f; tg[2] = c->z + fz * 9.0f;
        if (s_camMode) fov -= 4.0f;
        break; }
    case 2:
        frame_pt(&F, 0.0f, 0.60f, sp->length * 0.5f - 0.35f, eye);
        frame_pt(&F, c->steer * -1.5f, 0.75f, sp->length * 0.5f + 30.0f, tg);
        fov += 6.0f;
        break;
    case 3: {
        float head[3];
        frame_pt(&F, 0.34f - c->ay * 0.004f, sp->height * 0.80f, 0.05f - c->ax * 0.003f, head);
        eye[0] = head[0]; eye[1] = head[1]; eye[2] = head[2];
        frame_pt(&F, 0.34f - c->steer * 2.5f, sp->height * 0.78f, 30.0f, tg);
        fov += 8.0f;
        break; }
    }
    /* shake: rough surfaces and impacts */
    float rough = (c->surface == SURF_GRASS || c->surface == SURF_GRAVEL) ? 0.05f : (c->surface == SURF_KERB ? 0.035f : 0.0f);
    float amp = rough * clampf(speed / 30.0f, 0.0f, 1.0f) + g_shake * 0.35f;
    {
        /* low-pass filtered noise: a smooth wobble instead of per-frame random jitter (flicker-free) */
        static float sh[3];
        float k = clampf(dt * 9.0f, 0.0f, 1.0f);
        if (amp > 0.25f) amp = 0.25f;
        for (int i = 0; i < 3; i++) {
            sh[i] += (frnd() * amp - sh[i]) * k;
            eye[i] += sh[i]; tg[i] += sh[i] * 0.7f;
        }
    }

    TrackQuery q;
    s_camHint = track_query(&g_track, eye[0], eye[2], s_camHint, &q);

    memset(&s_view, 0, sizeof(s_view));
    for (int i = 0; i < 3; i++) { s_view.eye[i] = eye[i]; s_view.target[i] = tg[i]; }
    s_view.fov = fov;
    s_view.camIdx = q.idx;
    s_view.hideCar = (s_camMode == 3);
    s_view.speedKmh = kmh;
    s_view.rainIntensity = (g_set.weather == WEATHER_RAIN) ? 1.0f : 0.0f;
    s_view.carPos[0] = c->x; s_view.carPos[1] = ground; s_view.carPos[2] = c->z; s_view.carYaw = c->yaw;
    s_view.headlightsOn = (g_set.tod == TOD_NIGHT) || (g_set.weather == WEATHER_RAIN && g_set.tod != TOD_DAY);
}

/* ------------------------------------------------------------------ effects + audio */
static void wheel_pos(const Car *c, int rear, int right, float *x, float *z)
{
    const CarSpec *s = c->spec;
    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    float along = rear ? -(s->wheelbase - s->cgToFront) : s->cgToFront;
    float lat = (right ? -1.0f : 1.0f) * (s->width * 0.5f - 0.12f);
    *x = c->x + sy * along + cy * lat;
    *z = c->z + cy * along - sy * lat;
}

void view_fx(float dt)
{
    render_update_particles(dt);
    Racer *pl = &g_r[0];
    float eyeX = pl->car.x, eyeZ = pl->car.z;
    int rain = (g_set.weather == WEATHER_RAIN);

    for (int i = 0; i < g_nr; i++) {
        Racer *r = &g_r[i];
        Car *c = &r->car;
        float dx = c->x - eyeX, dz = c->z - eyeZ;
        if (i > 0 && dx * dx + dz * dz > 70.0f * 70.0f) continue;
        float speed = absf(c->vx);
        float y = r->q.y;
        int onTarmac = (c->surface == SURF_ASPHALT || c->surface == SURF_KERB);
        float sy = sinf(c->yaw), cy = cosf(c->yaw);
        float vwx = c->vx * sy + c->vy * cy, vwz = c->vx * cy - c->vy * sy;
        for (int rr = 0; rr < 2; rr++)
            for (int side = 0; side < 2; side++) {
                float x, z;
                wheel_pos(c, rr, side, &x, &z);
                if (c->skid > 0.22f && onTarmac && speed > 4.0f) {
                    if (i == 0) render_skid(rr * 2 + side, x, y, z, c->yaw + c->slipAngleR * (rr ? 0.0f : 0.0f), clampf(c->skid * 1.1f, 0.0f, 1.0f));
                    if (frnd() > -0.1f)
                        render_emit(PT_SMOKE, x, y + 0.2f, z, vwx * 0.15f + frnd() * 0.6f, 0.5f, vwz * 0.15f + frnd() * 0.6f,
                                    0.9f + frnd() * 0.2f, 0.45f, COL(235, 235, 238, (int)(50 + 90 * c->skid)));
                } else if (i == 0) render_skid(rr * 2 + side, 0, 0, 0, 0, 0.0f);
                if (speed > 7.0f && !onTarmac && frnd() > -0.35f) {
                    uint32_t dc = (c->surface == SURF_GRAVEL) ? COL(176, 156, 124, 120) : COL(110, 128, 70, 100);
                    if (rr == 1) render_emit(PT_DUST, x, y + 0.15f, z, -vwx * 0.1f + frnd(), 0.9f, -vwz * 0.1f + frnd(), 1.0f, 0.5f, dc);
                }
                if (rain && rr == 1 && speed > 18.0f && onTarmac && frnd() > -0.2f)
                    render_emit(PT_SPRAY, x, y + 0.15f, z, -vwx * 0.06f + frnd() * 0.5f, 1.6f + (frnd() + 1.0f), -vwz * 0.06f + frnd() * 0.5f,
                                0.7f, 0.55f, COL(225, 232, 245, 70));
            }
        if (c->damage > 0.55f && frnd() > 0.0f) {
            float fx = c->x + sy * c->spec->length * 0.3f, fz = c->z + cy * c->spec->length * 0.3f;
            render_emit(PT_SMOKE, fx, y + 0.9f, fz, frnd() * 0.3f, 1.2f, frnd() * 0.3f, 1.4f, 0.4f, COL(70, 70, 70, 130));
        }
    }

    /* audio: player + closest opponent */
    Car *c = &pl->car;
    static int lastGear = 1;
    static float lastThr = 0.0f;
    int st = (c->spec == &g_cars[1]) ? 1 : (c->spec == &g_cars[2] ? 2 : 0);
    g_audio.rpm = c->rpm; g_audio.throttle = c->throttle;
    g_audio.load = c->limiter ? 0.2f : clampf(c->throttle * (0.5f + 0.5f * (c->rpm / c->spec->redlineRpm)), 0.0f, 1.0f);
    g_audio.cylinders = c->spec->cylinders; g_audio.style = st; g_audio.limiter = c->limiter;
    g_audio.speed = absf(c->vx); g_audio.skid = onTarmacAudio(c) ? c->skid : (c->skid * 0.5f);
    g_audio.surface = c->surface;
    g_audio.wheelHz = absf(c->wr) / TWO_PI_F;
    g_audio.rain = rain ? 0.8f : 0.0f;
    g_audio.absRattle = (c->absActive && c->brake > 0.3f) ? 1.0f : 0.0f;
    if (c->gear != lastGear) { g_audio.shift = 1.0f; lastGear = c->gear; }
    if (lastThr > 0.6f && c->throttle < 0.1f && c->rpm > 0.6f * c->spec->redlineRpm && st > 0) g_audio.pop = 0.6f;
    lastThr = c->throttle;

    float bestD2 = 1e9f; int bj = -1;
    for (int j = 1; j < g_nr; j++) {
        float dx = g_r[j].car.x - c->x, dz = g_r[j].car.z - c->z, d2 = dx * dx + dz * dz;
        if (d2 < bestD2) { bestD2 = d2; bj = j; }
    }
    if (bj > 0) {
        Car *o = &g_r[bj].car;
        float d = sqrtf(bestD2) + 0.01f;
        float dx = o->x - c->x, dz = o->z - c->z;
        float ovx = o->vx * sinf(o->yaw) + o->vy * cosf(o->yaw), ovz = o->vx * cosf(o->yaw) - o->vy * sinf(o->yaw);
        float pvx = c->vx * sinf(c->yaw) + c->vy * cosf(c->yaw), pvz = c->vx * cosf(c->yaw) - c->vy * sinf(c->yaw);
        float closing = -(((ovx - pvx) * dx + (ovz - pvz) * dz) / d);
        g_audio.otherVol = clampf(1.0f - d / 110.0f, 0.0f, 1.0f); g_audio.otherVol *= g_audio.otherVol;
        g_audio.otherRpm = o->rpm; g_audio.otherCyl = o->spec->cylinders;
        g_audio.otherDoppler = 340.0f / clampf(340.0f - closing, 200.0f, 480.0f);
        g_audio.otherPan = clampf((dx * -g_camR_x() + dz * -g_camR_z()) / d, -1.0f, 1.0f);
    } else g_audio.otherVol = 0.0f;

    /* off-track warning */
    float tgt = (c->surface >= SURF_GRASS) ? 1.0f : 0.0f;
    s_warn += (tgt - s_warn) * clampf(dt * 6.0f, 0.0f, 1.0f);
}

/* ------------------------------------------------------------------ scene */
static void ghost_pose(float t, float *x, float *z, float *yaw, int *ok)
{
    *ok = 0;
    if (g_ghostBest.n < 2 || t < 0.0f) return;
    float f = t / GHOST_DT;
    int k = (int)f;
    if (k >= g_ghostBest.n - 1) return;
    float u = f - k;
    *x = lerpf(g_ghostBest.x[k], g_ghostBest.x[k + 1], u);
    *z = lerpf(g_ghostBest.z[k], g_ghostBest.z[k + 1], u);
    *yaw = g_ghostBest.yaw[k] + wrap_pi(g_ghostBest.yaw[k + 1] - g_ghostBest.yaw[k]) * u;
    *ok = 1;
}

void view_draw_scene(void)
{
    render_scene_begin(&s_view);
    render_scene_track(&g_track);
    int night = (g_set.tod == TOD_NIGHT);
    for (int i = g_nr - 1; i >= 0; i--) {
        Racer *r = &g_r[i];
        if (i == 0 && s_view.hideCar) continue;
        float dx = r->car.x - s_view.eye[0], dz = r->car.z - s_view.eye[2];
        float d2 = dx * dx + dz * dz;
        float lim = render_env()->fogFar;
        if (d2 > lim * lim) continue;
        DrawCar d;
        memset(&d, 0, sizeof(d));
        d.car = &r->car; d.steer = r->car.steerAngle; d.brakeLights = r->brakeLight; d.headlights = night;
        d.color = r->color; d.alpha = 255; d.y = r->q.y; d.pitch = r->pitch; d.roll = r->roll; d.lod = d2 > 150.0f * 150.0f;
        render_car(&d);
    }
    /* ghost car in time trial */
    if (g_mode == MODE_TT && g_state == SESSION_RACING && g_r[0].lapNum >= 1 && g_ghostBest.n > 1) {
        static Car gc; static TrackQuery gq; static int gh = -1;
        float x, z, yaw; int ok;
        ghost_pose(g_time - g_r[0].lapStart, &x, &z, &yaw, &ok);
        if (ok) {
            if (gc.spec != g_r[0].spec) car_init(&gc, g_r[0].spec, x, z, yaw);
            gc.x = x; gc.z = z; gc.yaw = yaw; gc.steerAngle = 0.0f;
            gc.wheelRot[0] = gc.wheelRot[1] = g_time * 40.0f; gc.damage = 0.0f;
            gh = track_query(&g_track, x, z, gh, &gq);
            DrawCar d;
            memset(&d, 0, sizeof(d));
            d.car = &gc; d.color = COL(120, 200, 255, 255); d.alpha = 110; d.y = gq.y; d.headlights = night;
            render_car(&d);
        }
    }
    render_scene_end(&g_track);
    if (g_set.weather == WEATHER_RAIN) render_rain_overlay(1.0f, s_view.speedKmh, g_time);
    if (s_camMode == 3) {
        const Car *c = &g_r[0].car;
        float lock = c->spec->maxSteer;
        hud_cockpit(c->steerAngle, lock);
    }
}

/* ------------------------------------------------------------------ HUD */
void view_hud(void)
{
    static HudData h;
    memset(&h, 0, sizeof(h));
    Racer *p = &g_r[0];
    Car *c = &p->car;
    const CarSpec *s = c->spec;
    float mph = 2.23694f, kmh = 3.6f;
    h.speed = absf(c->vx) * (g_set.units ? mph : kmh);
    h.unit = g_set.units ? "MPH" : "KM/H";
    h.rpm = c->rpm; h.redline = s->redlineRpm;
    h.rpmMax = (float)((int)(s->limiterRpm / 1000.0f) + 1) * 1000.0f;
    h.limiter = c->limiter; h.gear = c->gear; h.automatic = c->automatic;
    h.lap = p->lapNum < 1 ? 1 : p->lapNum;
    h.laps = (g_mode == MODE_RACE) ? g_set.laps : 0;
    h.driftMode = (g_mode == MODE_DRIFT); h.driftScore = g_driftScore; h.driftAngle = g_driftAngle;
    if (g_mode == MODE_FREE) h.laps = 0;
    h.curTime = (g_state == SESSION_COUNTDOWN || p->lapNum < 1) ? 0.0f : g_time - p->lapStart;
    h.lastTime = p->lastLap; h.bestTime = p->bestLap;
    if (g_hasBestTrace && p->lapNum >= 1) {
        int bkt = (int)(p->s / g_track.length * TRACE_N);
        if (bkt >= 0 && bkt < TRACE_N && g_bestTrace[bkt] > 0.0f) {
            float cur = g_time - p->lapStart;
            h.delta = cur - g_bestTrace[bkt]; h.hasDelta = 1;
        }
    }
    if (g_mode == MODE_RACE) { h.pos = p->pos; h.total = g_nr; }
    h.absAct = c->absActive; h.tcAct = c->tcActive; h.escAct = c->escActive;
    h.absOn = c->absEnabled; h.tcOn = c->tcEnabled; h.escOn = c->escEnabled;
    h.throttle = c->throttle; h.brake = c->brake; h.steer = c->steer;
    h.damage = c->damage;
    h.gx = c->ay / GRAV; h.gy = c->ax / GRAV;
    snprintf(h.msg, sizeof h.msg, "%s", g_msg); h.msgTime = g_msgTime;
    if (g_state == SESSION_COUNTDOWN && g_cd >= 1.0f && g_cd < 4.0f) h.countdown = (int)(4.0f - g_cd) + 1 - 0;
    if (h.countdown > 3) h.countdown = 3;
    h.fps = g_set.showFps ? g_fps : 0;
    h.showMap = g_set.showMap;
    h.nDots = g_nr > HUD_MAX_DOTS ? HUD_MAX_DOTS : g_nr;
    for (int i = 0; i < h.nDots; i++) { h.dotX[i] = g_r[i].car.x; h.dotZ[i] = g_r[i].car.z; h.dotCol[i] = g_r[i].color; }
    h.surfaceWarn = s_warn;

    /* wrong way */
    float diff = absf(wrap_pi(c->yaw - p->q.tangentYaw));
    if (diff > 2.0f && c->vx > 3.0f && g_state == SESSION_RACING) snprintf(h.msg, sizeof h.msg, "CONTRASENTIDO"), h.msgTime = 1.0f;

    if (g_impactFlash > 0.02f) {
        gfx_2d();
        gfx_rect(0, 0, SCR_W, SCR_H, COL(255, 40, 30, (int)(g_impactFlash * 60)));
    }
    hud_draw(&h);
}

/* ------------------------------------------------------------------ menu backdrop */
void game_draw_attract(float t, int car, uint32_t color)
{
    static Car ac;
    static int init = 0, lastCar = -1;
    if (!init || lastCar != car) { car_init(&ac, &g_cars[car % g_numCars], 0, 0, 0); init = 1; lastCar = car; }
    int n = g_track.n;
    int idx = (n - 3) % n;
    float x, z, yaw;
    track_pose_at(&g_track, idx, 0.0f, &x, &z, &yaw);
    ac.x = x; ac.z = z; ac.yaw = yaw; ac.steerAngle = 0.0f;
    ac.wheelRot[0] = ac.wheelRot[1] = t * 2.0f;
    float y = g_track.p[idx].y;

    float ang = t * 0.35f + 0.8f;
    float rad = 6.0f + 1.4f * g_cars[car % g_numCars].length * 0.2f;
    float eye[3] = { x + sinf(ang) * rad, y + 1.5f + 0.5f * sinf(t * 0.5f), z + cosf(ang) * rad };
    float tg[3] = { x, y + 0.6f, z };
    TrackQuery q;
    static int hint = -1;
    hint = track_query(&g_track, eye[0], eye[2], hint, &q);
    memset(&s_view, 0, sizeof(s_view));
    for (int i = 0; i < 3; i++) { s_view.eye[i] = eye[i]; s_view.target[i] = tg[i]; }
    s_view.fov = 50.0f; s_view.camIdx = q.idx;
    s_view.carPos[0] = x; s_view.carPos[2] = z; s_view.carYaw = yaw;
    s_view.headlightsOn = (g_set.tod == TOD_NIGHT);
    render_scene_begin(&s_view);
    render_scene_track(&g_track);
    DrawCar d;
    memset(&d, 0, sizeof(d));
    d.car = &ac; d.color = color; d.alpha = 255; d.y = y; d.headlights = (g_set.tod == TOD_NIGHT);
    render_car(&d);
    render_scene_end(&g_track);
    if (g_set.weather == WEATHER_RAIN) render_rain_overlay(1.0f, 0.0f, t);
}
