/*
 * Session logic: grid, countdown, physics stepping, AI, collisions, lap timing, positions, ghost, records.
 */
#include <string.h>
#include <stdio.h>
#include "game_int.h"

Settings g_set = { 0, 0, 1, 1, 1, 1, 0, 0, TOD_DAY, SCHEME_BUTTONS, 0, 8, 3, 3, 1, 1, 0 };

const uint32_t g_carColors[8] = {
    0xFF2828D7u, 0xFFE16428u, 0xFF1EC8F0u, 0xFF50B428u, 0xFFF0EBEBu, 0xFF28232Bu, 0xFF1E78F0u, 0xFFC83C8Cu
};
const char *g_carColorNames[8] = { "ROJO", "AZUL", "AMARILLO", "VERDE", "BLANCO", "NEGRO", "NARANJA", "MORADO" };

Track g_track;
Racer g_r[MAX_RACERS];
int g_nr = 1;
int g_mode = MODE_TT;
int g_driftScore = 0;
float g_driftAngle = 0.0f;
SessionState g_state = SESSION_COUNTDOWN;
float g_time = 0.0f, g_cd = 0.0f;
SurfaceTable g_st;
float g_bestTrace[TRACE_N], g_curTrace[TRACE_N];
int g_hasBestTrace = 0;
Ghost g_ghostBest, g_ghostCur;
char g_msg[48]; float g_msgTime = 0.0f;
float g_shake = 0.0f, g_impactFlash = 0.0f;
int g_lastPlayerSurface = 0;

static AiProfile s_prof[MAX_RACERS];
static float s_best[3][2] = { { -1, -1 }, { -1, -1 }, { -1, -1 } };
static float s_acc = 0.0f;
static float s_ghostT = 0.0f;
static float s_finishTimer = 0.0f;
static const char *AI_NAMES[5] = { "ROSSI", "TANAKA", "MULLER", "SILVA", "NOVAK" };

void set_msg(const char *m, float t)
{
    snprintf(g_msg, sizeof g_msg, "%s", m);
    g_msgTime = t;
}

SessionState game_state(void) { return g_state; }
int game_mode(void) { return g_mode; }
const Car *game_player(void) { return &g_r[0].car; }

float game_best_lap(int car, int weather) { return s_best[car % 3][weather & 1]; }
void game_set_best_lap(int car, int weather, float t) { s_best[car % 3][weather & 1] = t; }

static void build_surface(void)
{
    float m[4] = { 1.0f, 0.92f, 0.45f, 0.55f };
    float r[4] = { 0.0f, 0.003f, 0.08f, 0.05f };
    if (g_set.weather == WEATHER_RAIN) { m[0] = 0.74f; m[1] = 0.58f; m[2] = 0.30f; m[3] = 0.38f; }
    for (int i = 0; i < SURF_COUNT; i++) { g_st.mu[i] = m[i]; g_st.rr[i] = r[i]; }
}

void game_apply_settings(void)
{
    render_set_env(g_set.weather, g_set.tod);
    g_audio.master = g_set.volume / 10.0f;
}

void game_apply_live(void)
{
    build_surface();
    game_apply_settings();
    Car *c = &g_r[0].car;
    c->automatic = g_set.automatic; c->absEnabled = g_set.abs; c->tcEnabled = g_set.tc;
    c->escEnabled = g_set.esc; c->steerAssist = g_set.steerAssist;
    if (c->automatic && c->gear == 0) c->gear = 1;
}

void game_init(void)
{
    track_build(&g_track);
    render_init();
    hud_init(&g_track);
    audio_init();
    game_apply_settings();
    memset(&g_r, 0, sizeof(g_r));
}

static void grid_pose(int slot, float *x, float *z, float *yaw)
{
    int n = g_track.n;
    int idx = (n - 3 - (slot / 2) * 2 + n * 4) % n;
    float lat = (slot & 1) ? -2.8f : 2.8f;
    if (g_mode != MODE_RACE) lat = 0.0f;
    track_pose_at(&g_track, idx, lat, x, z, yaw);
}

static void query_racer(Racer *r)
{
    r->idx = track_query(&g_track, r->car.x, r->car.z, r->idx, &r->q);
    float diff = r->car.yaw - r->q.tangentYaw;
    r->gi.surface = r->q.surface;
    r->gi.slopeForward = r->q.dyds * cosf(diff);
}

void game_start(int mode)
{
    g_mode = mode;
    build_surface();
    game_apply_settings();
    render_skid_clear();
    memset(g_r, 0, sizeof(g_r));
    g_nr = (mode == MODE_RACE) ? 1 + g_set.numAI : 1;
    if (g_nr > MAX_RACERS) g_nr = MAX_RACERS;

    int playerSlot = (mode == MODE_RACE) ? (g_nr - 1 < 3 ? g_nr - 1 : 3) : 0;
    const CarSpec *spec = &g_cars[g_set.car % g_numCars];
    float base = 0.86f + 0.05f * g_set.difficulty;
    float grip = (g_set.weather == WEATHER_RAIN) ? 0.76f : 1.0f;
    int ai = 0;
    for (int i = 0; i < g_nr; i++) {
        Racer *r = &g_r[i];
        r->isAI = (i != 0);
        r->spec = spec;
        int slot = (i == 0) ? playerSlot : -1;
        if (i > 0) { slot = ai; if (slot >= playerSlot) slot++; ai++; }
        float x, z, yaw;
        grid_pose(slot, &x, &z, &yaw);
        car_init(&r->car, spec, x, z, yaw);
        r->car.automatic = r->isAI ? 1 : g_set.automatic;
        r->car.absEnabled = r->isAI ? 1 : g_set.abs;
        r->car.tcEnabled = r->isAI ? 1 : g_set.tc;
        r->car.escEnabled = r->isAI ? 1 : g_set.esc;
        r->car.steerAssist = r->isAI ? 1 : g_set.steerAssist;
        r->idx = -1;
        query_racer(r);
        r->car.y = r->q.y;
        r->bestLap = -1.0f; r->lastLap = -1.0f; r->lapValid = 1; r->pos = i + 1;
        r->prevS = r->q.s; r->s = r->q.s; r->progress = r->q.s;
        if (i == 0) { r->color = g_carColors[g_set.color & 7]; strcpy(r->name, "YOU"); }
        else {
            r->color = g_carColors[(g_set.color + i * 3 + 1) & 7];
            if (r->color == g_carColors[g_set.color & 7]) r->color = g_carColors[(g_set.color + 4) & 7];
            strcpy(r->name, AI_NAMES[(i - 1) % 5]);
            r->skill = base + 0.035f * (float)((i * 5) % 4) / 3.0f - 0.01f;
            r->vscale = 1.0f;
            r->laneTarget = r->lane = ((i & 1) ? -2.2f : 2.2f) * (0.4f + 0.6f * (float)(i % 3) / 2.0f);
            r->prof = &s_prof[i];
            ai_build_profile(r->prof, &g_track, spec, grip, r->skill);
        }
    }
    g_state = SESSION_COUNTDOWN;
    g_cd = 0.0f; g_time = 0.0f; s_acc = 0.0f; s_ghostT = 0.0f; s_finishTimer = 0.0f;
    render_set_start_lights(0);
    g_msgTime = 0.0f; g_shake = 0.0f; g_impactFlash = 0.0f;
    g_ghostCur.n = 0;
    memset(g_curTrace, 0, sizeof(g_curTrace));
    float b = game_best_lap(g_set.car, g_set.weather);
    g_hasBestTrace = (b > 0.0f && g_ghostBest.n > 0 && g_ghostBest.car == g_set.car && g_ghostBest.weather == g_set.weather);
    if (!g_hasBestTrace) g_ghostBest.n = 0;
    g_r[0].bestLap = b;
    g_audio.engineOn = 1;
    view_reset();
}

/* ------------------------------------------------------------------ collisions */
static void world_vel(const Car *c, float *vx, float *vz)
{
    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    *vx = c->vx * sy + c->vy * cy;
    *vz = c->vx * cy - c->vy * sy;
}

static void set_world_vel(Car *c, float vx, float vz)
{
    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    float old = c->vx;
    c->vx = vx * sy + vz * cy;
    c->vy = vx * cy - vz * sy;
    if (absf(old) > 0.5f) { float k = c->vx / old; c->wf *= k; c->wr *= k; }
}

static void car_car_collisions(void)
{
    for (int i = 0; i < g_nr; i++)
        for (int j = i + 1; j < g_nr; j++) {
            Car *a = &g_r[i].car, *b = &g_r[j].car;
            float dx = a->x - b->x, dz = a->z - b->z;
            if (dx * dx + dz * dz > 36.0f) continue;
            const CarSpec *sa = a->spec, *sb = b->spec;
            float ra = sa->width * 0.47f, rb = sb->width * 0.47f;
            float offA = sa->length * 0.27f, offB = sb->length * 0.27f;
            for (int ca = -1; ca <= 1; ca += 2)
                for (int cb = -1; cb <= 1; cb += 2) {
                    float ax = a->x + sinf(a->yaw) * offA * ca, az = a->z + cosf(a->yaw) * offA * ca;
                    float bx = b->x + sinf(b->yaw) * offB * cb, bz = b->z + cosf(b->yaw) * offB * cb;
                    float nx = ax - bx, nz = az - bz;
                    float d = sqrtf(nx * nx + nz * nz);
                    float pen = ra + rb - d;
                    if (pen <= 0.0f || d < 1e-4f) continue;
                    nx /= d; nz /= d;
                    float avx, avz, bvx, bvz;
                    world_vel(a, &avx, &avz); world_vel(b, &bvx, &bvz);
                    float vn = (avx - bvx) * nx + (avz - bvz) * nz;
                    /* positional correction */
                    a->x += nx * pen * 0.5f; a->z += nz * pen * 0.5f;
                    b->x -= nx * pen * 0.5f; b->z -= nz * pen * 0.5f;
                    if (vn >= 0.0f) continue;
                    float ma = sa->mass, mb = sb->mass;
                    float j2 = -(1.0f + 0.22f) * vn / (1.0f / ma + 1.0f / mb);
                    avx += nx * j2 / ma; avz += nz * j2 / ma;
                    bvx -= nx * j2 / mb; bvz -= nz * j2 / mb;
                    set_world_vel(a, avx, avz); set_world_vel(b, bvx, bvz);
                    /* yaw kick from the contact offset */
                    float rax = (ax + bx) * 0.5f - a->x, raz = (az + bz) * 0.5f - a->z;
                    float rbx = (ax + bx) * 0.5f - b->x, rbz = (az + bz) * 0.5f - b->z;
                    a->yawRate += (raz * nx - rax * nz) * j2 / sa->yawInertia;
                    b->yawRate -= (rbz * nx - rbx * nz) * j2 / sb->yawInertia;
                    float imp = -vn;
                    if (imp > 2.0f) {
                        a->damage = clampf(a->damage + (imp - 2.0f) / 90.0f, 0.0f, 1.0f);
                        b->damage = clampf(b->damage + (imp - 2.0f) / 90.0f, 0.0f, 1.0f);
                        if (i == 0 || j == 0) {
                            spawn_impact_fx((ax + bx) * 0.5f, g_r[0].q.y + 0.5f, (az + bz) * 0.5f, imp);
                            g_audio.crash = imp;
                            g_shake = clampf(imp / 14.0f, g_shake, 1.0f);
                        }
                    }
                }
        }
}

static void wall_collision(Racer *r, int isPlayer)
{
    if (!r->q.wall) return;
    float imp = car_collide(&r->car, r->q.wallNx, r->q.wallNz);
    r->car.x += r->q.wallNx * (r->q.penetration + 0.02f);
    r->car.z += r->q.wallNz * (r->q.penetration + 0.02f);
    if (isPlayer && imp > 1.5f) {
        spawn_impact_fx(r->car.x - r->q.wallNx * 1.0f, r->q.y + 0.6f, r->car.z - r->q.wallNz * 1.0f, imp);
        g_audio.crash = imp;
        g_shake = clampf(imp / 16.0f, g_shake, 1.0f);
        g_impactFlash = clampf(imp / 20.0f, 0.0f, 0.7f);
    }
}

/* ------------------------------------------------------------------ laps */
static void ghost_commit(float lapTime)
{
    g_ghostBest = g_ghostCur;
    g_ghostBest.car = g_set.car; g_ghostBest.weather = g_set.weather; g_ghostBest.lapTime = lapTime;
    memcpy(g_bestTrace, g_curTrace, sizeof(g_bestTrace));
    g_hasBestTrace = 1;
}

static void on_lap_cross(Racer *r, int isPlayer)
{
    if (g_mode == MODE_DRIFT) return;
    if (r->lapNum == 1) {                       /* first crossing: the clock for lap 1 starts here */
        r->lapStart = g_time;
        if (isPlayer) { g_ghostCur.n = 0; s_ghostT = 0.0f; memset(g_curTrace, 0, sizeof(g_curTrace)); r->lapValid = 1; }
        return;
    }
    if (r->lapNum < 1) return;
    float lt = g_time - r->lapStart;
    r->lastLap = lt;
    char b[16], m[48];
    if (isPlayer) {
        fmt_time(b, lt);
        if (r->lapValid && (r->bestLap < 0.0f || lt < r->bestLap)) {
            r->bestLap = lt;
            game_set_best_lap(g_set.car, g_set.weather, lt);
            ghost_commit(lt);
            snprintf(m, sizeof m, tr("NEW BEST %s"), b);
            audio_beep(1320.0f, 0.18f, 0.8f);
        } else if (!r->lapValid) snprintf(m, sizeof m, tr("VUELTA NO VALIDA %s"), b);
        else snprintf(m, sizeof m, tr("VUELTA %s"), b);
        set_msg(m, 3.0f);
        r->lapValid = 1;
        g_ghostCur.n = 0; s_ghostT = 0.0f;
        memset(g_curTrace, 0, sizeof(g_curTrace));
    } else if (r->bestLap < 0.0f || lt < r->bestLap) r->bestLap = lt;
    r->lapStart = g_time;
    if (g_mode == MODE_RACE && r->lapNum > g_set.laps) {
        r->finished = 1; r->finishTime = g_time;
        if (isPlayer) { g_state = SESSION_FINISHED; s_finishTimer = 0.0f; set_msg("META!", 4.0f); }
    }
}

static void update_positions(void)
{
    for (int i = 0; i < g_nr; i++) {
        int ahead = 0;
        for (int j = 0; j < g_nr; j++) {
            if (i == j) continue;
            const Racer *a = &g_r[i], *b = &g_r[j];
            int bBetter;
            if (a->finished && b->finished) bBetter = b->finishTime < a->finishTime;
            else if (b->finished) bBetter = 1;
            else if (a->finished) bBetter = 0;
            else bBetter = b->progress > a->progress;
            ahead += bBetter;
        }
        g_r[i].pos = ahead + 1;
    }
}

int game_results(ResultRow *rows, int max)
{
    int n = 0;
    for (int p = 1; p <= g_nr && n < max; p++)
        for (int i = 0; i < g_nr; i++)
            if (g_r[i].pos == p) {
                rows[n].pos = p; rows[n].total = g_nr; rows[n].time = g_r[i].finished ? g_r[i].finishTime : -1.0f;
                rows[n].bestLap = g_r[i].bestLap;
                snprintf(rows[n].name, sizeof rows[n].name, "%s", g_r[i].name);
                n++;
            }
    return n;
}

/* ------------------------------------------------------------------ update */
static void reset_player(void)
{
    Racer *p = &g_r[0];
    TrackQuery q;
    track_query(&g_track, p->car.x, p->car.z, p->idx, &q);
    float lat = clampf(q.lateral, -3.0f, 3.0f), x, z, yaw;
    track_pose_at(&g_track, q.idx, lat, &x, &z, &yaw);
    Car *c = &p->car;
    c->x = x; c->z = z; c->yaw = yaw;
    c->vx = c->vy = c->yawRate = 0.0f; c->wf = c->wr = 0.0f; c->gear = 1; c->rpm = c->spec->idleRpm;
    c->ax = c->ay = 0.0f; c->relaxF = c->relaxR = 0.0f; c->steerAngle = 0.0f;
    p->lapValid = 0;
    set_msg("REINICIO - VUELTA NO VALIDA", 2.5f);
}

static void ai_step_controls(Racer *r, int self)
{
    /* look for traffic ahead on a similar line */
    float L = g_track.length;
    float gap = 1e9f, otherLane = 0.0f, otherV = 0.0f;
    for (int j = 0; j < g_nr; j++) {
        if (j == self) continue;
        float d = g_r[j].progress - r->progress;
        if (d > 1.0f && d < gap) { gap = d; otherLane = g_r[j].q.lateral; otherV = g_r[j].car.vx; }
    }
    (void)L;
    float myLat = r->q.lateral;
    if (gap < 22.0f && absf(otherLane - myLat) < 2.4f) {
        float side = (myLat > otherLane) ? 1.0f : -1.0f;
        float tgt = otherLane + side * 3.4f;
        r->laneTarget = clampf(tgt, -4.0f, 4.0f);
    } else if (gap > 40.0f) {
        r->laneTarget = r->laneTarget * 0.995f;
    }
    r->lane += clampf(r->laneTarget - r->lane, -0.05f, 0.05f);

    /* rubber band relative to the player */
    float pd = g_r[0].progress - r->progress;
    r->vscale = 1.0f + clampf(pd / 4000.0f, -0.04f, 0.05f);
    ai_drive(r->prof, &g_track, &r->car, r->idx, r->lane, r->vscale, &r->in);
    if (gap < 12.0f && r->car.vx > otherV + 1.0f) {
        r->in.throttle *= 0.2f;
        r->in.brake = fmaxf(r->in.brake, clampf((r->car.vx - otherV) * 0.08f, 0.1f, 0.6f));
    }
    if (g_state == SESSION_COUNTDOWN) { r->in.throttle = 0.0f; r->in.brake = 1.0f; r->in.steer = 0.0f; }
}

void game_update(float dt, const PlayerInput *pin, int paused)
{
    g_audio.paused = paused;
    if (paused) return;
    if (dt > 0.05f) dt = 0.05f;
    if (g_msgTime > 0.0f) g_msgTime -= dt;
    g_shake *= 1.0f - clampf(dt * 5.0f, 0.0f, 1.0f);
    g_impactFlash *= 1.0f - clampf(dt * 4.0f, 0.0f, 1.0f);

    /* countdown */
    if (g_state == SESSION_COUNTDOWN) {
        float prev = g_cd;
        g_cd += dt;
        int lights = 1 + (int)(g_cd / 0.8f);
        if (lights > 5) lights = 5;
        if (g_cd >= 4.4f) {
            g_state = SESSION_RACING; g_time = 0.0f;
            render_set_start_lights(6);
            set_msg("YA!", 1.5f);
            audio_beep(1760.0f, 0.4f, 1.0f);
        } else {
            render_set_start_lights(lights);
            if ((int)(prev / 0.8f) != (int)(g_cd / 0.8f) && g_cd < 4.0f) audio_beep(880.0f, 0.12f, 0.7f);
        }
    } else {
        g_time += dt;
        if (g_cd < 7.0f) { g_cd += dt; if (g_cd > 6.0f) render_set_start_lights(0); }
    }

    /* player controls */
    Racer *p = &g_r[0];
    p->in = pin->in;
    if (g_state == SESSION_COUNTDOWN) { p->in.brake = 1.0f; p->in.shiftUp = p->in.shiftDown = 0; }
    if (g_state == SESSION_FINISHED) {              /* auto-pilot rolls the car after the finish */
        p->in.throttle = 0.0f; p->in.brake = 0.3f; p->in.steer *= 0.5f;
        s_finishTimer += dt;
    }
    if (pin->resetPressed && g_state == SESSION_RACING) reset_player();

    for (int i = 1; i < g_nr; i++) ai_step_controls(&g_r[i], i);
    if (g_state == SESSION_FINISHED) for (int i = 1; i < g_nr; i++) if (g_r[i].finished) { g_r[i].in.throttle *= 0.3f; }

    /* fixed-step physics */
    const float h = 1.0f / 240.0f;
    s_acc += dt;
    int steps = 0;
    while (s_acc >= h && steps < 12) {
        for (int i = 0; i < g_nr; i++) {
            Racer *r = &g_r[i];
            car_update(&r->car, &r->in, &r->gi, &g_st, h);
            if (i == 0) { query_racer(r); wall_collision(r, 1); }
        }
        for (int i = 0; i < g_nr; i++) { g_r[i].in.shiftUp = 0; g_r[i].in.shiftDown = 0; }
        s_acc -= h; steps++;
    }
    if (steps == 12) s_acc = 0.0f;

    for (int i = 1; i < g_nr; i++) { query_racer(&g_r[i]); wall_collision(&g_r[i], 0); }
    car_car_collisions();

    float L = g_track.length;
    for (int i = 0; i < g_nr; i++) {
        Racer *r = &g_r[i];
        if (i != 0) query_racer(r);
        r->s = r->q.s;
        if (r->prevS > 0.75f * L && r->s < 0.25f * L) { r->lapNum++; on_lap_cross(r, i == 0); }
        else if (r->prevS < 0.25f * L && r->s > 0.75f * L) r->lapNum--;
        r->prevS = r->s;
        r->progress = r->lapNum * L + r->s;
        r->brakeLight = (r->car.brake > 0.1f) || (r->car.gear == -1 && r->car.throttle > 0.1f);
        /* body attitude for rendering */
        float slope = atanf(r->gi.slopeForward);
        r->pitch += (clampf(slope + 0.0045f * r->car.ax, -0.12f, 0.12f) - r->pitch) * clampf(dt * 12.0f, 0.0f, 1.0f);
        r->roll += (clampf(0.0042f * r->car.ay, -0.07f, 0.07f) - r->roll) * clampf(dt * 12.0f, 0.0f, 1.0f);
    }
    update_positions();

    /* player timing helpers */
    if (g_state != SESSION_COUNTDOWN && p->lapNum >= 1) {
        int bkt = (int)(p->s / L * TRACE_N);
        if (bkt >= 0 && bkt < TRACE_N && g_curTrace[bkt] == 0.0f) g_curTrace[bkt] = g_time - p->lapStart + 0.0001f;
        s_ghostT += dt;
        while (s_ghostT >= GHOST_DT && g_ghostCur.n < GHOST_MAX) {
            s_ghostT -= GHOST_DT;
            int k = g_ghostCur.n++;
            g_ghostCur.x[k] = p->car.x; g_ghostCur.z[k] = p->car.z; g_ghostCur.yaw[k] = p->car.yaw;
        }
    }
    if (g_mode == MODE_DRIFT && g_state == SESSION_RACING) {
        float speed = sqrtf(p->car.vx * p->car.vx + p->car.vy * p->car.vy);
        float angle = fabsf(atan2f(p->car.vy, fabsf(p->car.vx) + 0.001f)) * 57.29578f;
        g_driftAngle = angle;
        if (speed > 7.0f && angle > 8.0f) {
            float angleFactor = clampf((angle - 6.0f) / 28.0f, 0.0f, 1.8f);
            float speedFactor = clampf(speed / 22.0f, 0.35f, 2.2f);
            g_driftScore += (int)(angleFactor * speedFactor * dt * 120.0f);
        }
    } else {
        g_driftAngle = 0.0f;
    }
    g_lastPlayerSurface = p->q.surface;

    /* race end for the player's session after a few seconds */
    if (g_state == SESSION_FINISHED && s_finishTimer > 4.0f) { /* main loop shows the results */ }
    view_update(dt, pin);
    view_fx(dt);
}

void game_draw(void)
{
    view_draw_scene();
    view_hud();
}

void game_telemetry_text(char lines[][40], int max, int *n)
{
    const Car *c = &g_r[0].car;
    int k = 0;
    if (k < max) snprintf(lines[k++], 40, tr("SPEED   %5.1f km/h"), c->vx * 3.6f);
    if (k < max) snprintf(lines[k++], 40, tr("RPM     %5.0f  GEAR %d"), c->rpm, c->gear);
    if (k < max) snprintf(lines[k++], 40, "G LAT %+4.2f  LONG %+4.2f", c->ay / GRAV, c->ax / GRAV);
    if (k < max) snprintf(lines[k++], 40, tr("LOAD F %5.0f  R %5.0f N"), c->loadF, c->loadR);
    if (k < max) snprintf(lines[k++], 40, tr("SLIP ANG F %+5.1f R %+5.1f"), c->slipAngleF * 57.3f, c->slipAngleR * 57.3f);
    if (k < max) snprintf(lines[k++], 40, tr("SLIP RAT F %+5.2f R %+5.2f"), c->slipRatioF, c->slipRatioR);
    if (k < max) snprintf(lines[k++], 40, tr("YAW RATE %+5.2f rad/s"), c->yawRate);
    if (k < max) snprintf(lines[k++], 40, tr("DAMAGE  %3d %%"), (int)(c->damage * 100.0f));
    *n = k;
}
