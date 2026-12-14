/*
 * Vehicle model: planar "bicycle" model with
 *  - separate front/rear axle wheel speeds (real slip ratio, wheelspin, lock-up)
 *  - Pacejka-style tyres with friction circle, load sensitivity and weight transfer
 *  - engine torque curve, rev limiter, clutch slip at launch, gearbox (auto / manual)
 *  - ABS, traction control, handbrake, aero drag + downforce, rolling resistance
 *  - surface grip (asphalt, kerb, grass, gravel, wet)
 * Axes (body): +x forward, +y left, yaw positive = turning left.
 * World: x, z on the ground plane, y up, forward = (sin yaw, cos yaw), left = (cos yaw, -sin yaw).
 */
#include "vehicle.h"
#include <string.h>

#ifndef RELAX_LEN
#define RELAX_LEN 0.9f   /* tyre relaxation length in metres */
#endif

const CarSpec g_cars[] = {
    {
        .name = "COMPACT GTI", .drive = "FWD",
        .mass = 1150, .wheelbase = 2.60f, .cgToFront = 1.00f, .cgHeight = 0.50f, .yawInertia = 1850,
        .wheelRadius = 0.315f, .axleInertia = 2.2f, .engineInertia = 0.16f,
        .nTorque = 8,
        .torqueRpm = {900, 1500, 2500, 3500, 4500, 5500, 6500, 7200},
        .torqueNm = {106, 140, 174, 196, 207, 190, 162, 112},
        .idleRpm = 900, .redlineRpm = 6800, .limiterRpm = 7000, .engineBrakeNm = 45, .cylinders = 4,
        .numGears = 6, .gear = {3.54f, 2.05f, 1.40f, 1.10f, 0.92f, 0.76f}, .reverse = 3.40f,
        .finalDrive = 4.10f, .driveFront = 1.0f,
        .cdA = 0.64f, .clA = 0.0f, .downforceFront = 0.5f,
        .mu = 1.05f, .latB = 10.5f, .latC = 1.45f, .lonB = 12.0f, .lonC = 1.65f,
        .loadSens = 0.12f, .rollFront = 0.11f, .rollRear = 0.05f,
        .brakeTorque = 4300, .brakeFront = 0.68f, .maxSteer = 0.58f, .steerSpeed = 26.0f,
        .length = 3.95f, .width = 1.74f, .height = 1.45f, .color = 0xFF2828D8,
    },
    {
        .name = "GT COUPE", .drive = "RWD",
        .mass = 1400, .wheelbase = 2.70f, .cgToFront = 1.30f, .cgHeight = 0.46f, .yawInertia = 2700,
        .wheelRadius = 0.335f, .axleInertia = 3.0f, .engineInertia = 0.22f,
        .nTorque = 8,
        .torqueRpm = {1000, 2000, 3000, 4000, 5000, 6000, 7000, 7600},
        .torqueNm = {248, 324, 389, 421, 432, 421, 378, 324},
        .idleRpm = 850, .redlineRpm = 7200, .limiterRpm = 7400, .engineBrakeNm = 70, .cylinders = 6,
        .numGears = 6, .gear = {4.11f, 2.32f, 1.54f, 1.18f, 1.00f, 0.85f}, .reverse = 3.90f,
        .finalDrive = 3.73f, .driveFront = 0.0f,
        .cdA = 0.70f, .clA = 0.10f, .downforceFront = 0.45f,
        .mu = 1.15f, .latB = 11.0f, .latC = 1.40f, .lonB = 12.0f, .lonC = 1.65f,
        .loadSens = 0.10f, .rollFront = 0.11f, .rollRear = 0.07f,
        .brakeTorque = 5400, .brakeFront = 0.64f, .maxSteer = 0.55f, .steerSpeed = 28.0f,
        .length = 4.55f, .width = 1.85f, .height = 1.30f, .color = 0xFFE0A020,
    },
    {
        .name = "HYPERCAR", .drive = "AWD",
        .mass = 1550, .wheelbase = 2.75f, .cgToFront = 1.58f, .cgHeight = 0.39f, .yawInertia = 2900,
        .wheelRadius = 0.340f, .axleInertia = 3.4f, .engineInertia = 0.26f,
        .nTorque = 8,
        .torqueRpm = {1000, 2000, 3000, 4000, 5000, 6000, 7000, 7800},
        .torqueNm = {220, 420, 650, 760, 760, 720, 620, 500},
        .idleRpm = 900, .redlineRpm = 7600, .limiterRpm = 7800, .engineBrakeNm = 90, .cylinders = 8,
        .numGears = 7, .gear = {3.90f, 2.45f, 1.74f, 1.34f, 1.08f, 0.90f, 0.76f}, .reverse = 3.50f,
        .finalDrive = 3.35f, .driveFront = 0.38f,
        .cdA = 0.70f, .clA = 1.60f, .downforceFront = 0.42f,
        .mu = 1.45f, .latB = 12.0f, .latC = 1.35f, .lonB = 12.0f, .lonC = 1.65f,
        .loadSens = 0.08f, .rollFront = 0.08f, .rollRear = 0.06f,
        .brakeTorque = 8800, .brakeFront = 0.60f, .maxSteer = 0.50f, .steerSpeed = 34.0f,
        .length = 4.50f, .width = 2.00f, .height = 1.12f, .color = 0xFF30C030,
    },
};
const int g_numCars = 3;

float car_engine_torque(const CarSpec *s, float rpm)
{
    if (rpm <= s->torqueRpm[0]) return s->torqueNm[0];
    for (int i = 1; i < s->nTorque; i++) {
        if (rpm <= s->torqueRpm[i]) {
            float t = (rpm - s->torqueRpm[i - 1]) / (s->torqueRpm[i] - s->torqueRpm[i - 1]);
            return lerpf(s->torqueNm[i - 1], s->torqueNm[i], t);
        }
    }
    return s->torqueNm[s->nTorque - 1];
}

void car_init(Car *c, const CarSpec *spec, float x, float z, float yaw)
{
    memset(c, 0, sizeof(*c));
    c->spec = spec;
    c->x = x; c->z = z; c->yaw = yaw;
    c->gear = 1;
    c->rpm = spec->idleRpm;
    c->automatic = 1;
    c->absEnabled = 1;
    c->tcEnabled = 1;
    c->escEnabled = 1;
    c->surface = SURF_ASPHALT;
    c->tyreTemp[0] = c->tyreTemp[1] = 70.0f;      /* pre-warmed on the grid */
    c->fuel = 40.0f;
}

static float tyre_grip(float temp, float wear)
{
    float d = (temp - 88.0f) / 60.0f;
    float g = clampf(1.0f - 0.18f * d * d, 0.78f, 1.0f);
    return g * (1.0f - 0.15f * clampf(wear, 0.0f, 1.0f));
}

static float gear_ratio(const Car *c, int gear)
{
    const CarSpec *s = c->spec;
    if (gear > 0) return s->gear[gear - 1] * s->finalDrive;
    if (gear < 0) return -s->reverse * s->finalDrive;
    return 0.0f;
}

static void do_shift(Car *c, int newGear)
{
    if (newGear == c->gear) return;
    c->gear = newGear;
    c->shiftTimer = 0.22f;
}

static void gearbox_logic(Car *c, const Controls *in, float thr, float brk, float dt)
{
    const CarSpec *s = c->spec;
    c->shiftHoldoff -= dt;                 /* minimum time between auto shifts */
    if (c->shiftTimer > 0.0f) return;

    if (!c->automatic) {
        if (in->shiftUp) {
            if (c->gear == -1) do_shift(c, 0);
            else if (c->gear < s->numGears) do_shift(c, c->gear + 1);
        } else if (in->shiftDown) {
            if (c->gear > 1) do_shift(c, c->gear - 1);
            else if (c->gear == 1 && c->vx < 3.0f) do_shift(c, 0);
            else if (c->gear == 0 && c->vx < 1.0f) do_shift(c, -1);
        }
        return;
    }

    /* Automatic: reverse / drive selection when (almost) stopped */
    if (c->gear == -1) {
        if (c->throttle > 0.1f && c->vx > -1.5f) do_shift(c, 1);
        return;
    }
    if (c->vx < 0.8f && c->gear <= 1 && c->brake > 0.15f && c->throttle < 0.05f) {
        do_shift(c, -1);
        return;
    }
    if (c->gear <= 0) { do_shift(c, 1); return; }

    if (c->shiftHoldoff > 0.0f) return;

    float redline = s->redlineRpm;
    float upRpm = redline * (0.62f + 0.33f * thr);
    float downRpm = redline * (0.27f + 0.10f * thr);
    float ratioNow = gear_ratio(c, c->gear);
    float rpmWheel = absf(0.5f * (c->wf + c->wr) * ratioNow) * 9.5493f;

    if (c->gear < s->numGears && c->rpm > upRpm && (thr > 0.15f || c->rpm > 0.9f * redline)) {
        float rpmAfter = rpmWheel * gear_ratio(c, c->gear + 1) / ratioNow;
        if (rpmAfter > downRpm * 1.25f) { do_shift(c, c->gear + 1); c->shiftHoldoff = 0.7f; return; }
    }
    if (c->gear > 1) {
        int down = rpmWheel < downRpm;
        /* engine-braking downshift under hard braking, kick-down on full throttle */
        float rpmAfter = rpmWheel * gear_ratio(c, c->gear - 1) / ratioNow;
        if (brk > 0.35f && rpmAfter < 0.88f * redline && rpmWheel < 0.55f * redline) down = 1;
        if (thr > 0.92f && rpmAfter < 0.82f * redline && c->rpm < 0.45f * redline) down = 1;
        if (down && rpmAfter < 0.95f * redline) { do_shift(c, c->gear - 1); c->shiftHoldoff = 0.5f; }
    }
}

void car_update(Car *c, const Controls *in, const GroundInfo *gnd, const SurfaceTable *st, float dt)
{
    const CarSpec *s = c->spec;
    const float m = s->mass + c->fuel;
    const float L = s->wheelbase;
    const float a = s->cgToFront;
    const float b = L - a;
    const float R = s->wheelRadius;

    /* ---- driver input smoothing (pedals have travel, steering has a rate) ---- */
    float dthr = in->throttle - c->throttle;
    c->throttle += clampf(dthr, -dt * 9.0f, dt * 5.0f);
    float dbrk = in->brake - c->brake;
    c->brake += clampf(dbrk, -dt * 12.0f, dt * 7.0f);
    c->handbrake = in->handbrake;
    {
        float d = in->steer - c->steer;
        float rate = (absf(in->steer) > absf(c->steer) && in->steer * c->steer >= 0.0f) ? 4.5f : 7.0f;
        c->steer += clampf(d, -dt * rate, dt * rate);
    }

    int surf = gnd->surface;
    c->surface = surf;
    float surfMu = st->mu[surf];

    /* ---- steering lock decreases with speed; optional slip-angle assist ---- */
    float vAbs = absf(c->vx);
    float lock = s->maxSteer / (1.0f + (vAbs / s->steerSpeed) * (vAbs / s->steerSpeed));
    float target = c->steer * lock;
    if (c->steerAssist && vAbs > 4.0f) {
        float betaF = atan2f(c->vy + a * c->yawRate, vAbs);
        float peak = tanf(PI_F / (2.0f * s->latC)) / s->latB;   /* slip angle of peak grip */
        float lim = peak * 1.15f;
        target = clampf(target, betaF - lim, betaF + lim);
    }
    c->steerAngle += clampf(target - c->steerAngle, -dt * 5.0f, dt * 5.0f);
    float delta = c->steerAngle;
    float cd = cosf(delta), sd = sinf(delta);

    /* ---- effective pedals (automatic reverse swaps throttle / brake) ---- */
    float thr = c->throttle, brk = c->brake;
    if (c->automatic && c->gear == -1) { thr = c->brake; brk = c->throttle; }

    gearbox_logic(c, in, c->throttle, brk, dt);
    if (c->shiftTimer > 0.0f) c->shiftTimer -= dt;

    /* ---- engine / clutch ---- */
    float ratio = gear_ratio(c, c->gear);
    float wd = s->driveFront * c->wf + (1.0f - s->driveFront) * c->wr;
    float rpmWheel = absf(wd * ratio) * 9.5493f;
    float engage = 0.0f;
    if (ratio != 0.0f && c->shiftTimer <= 0.0f)
        engage = smoothstepf(s->idleRpm * 0.85f, s->idleRpm * 1.7f, rpmWheel);

    float rpmTarget;
    if (ratio == 0.0f) {
        rpmTarget = s->idleRpm + thr * (s->redlineRpm - s->idleRpm) * 0.95f;
    } else if (c->shiftTimer > 0.0f) {
        rpmTarget = fmaxf(s->idleRpm, rpmWheel);
    } else {
        float launch = s->idleRpm + thr * 0.42f * (s->redlineRpm - s->idleRpm);
        rpmTarget = lerpf(launch, fmaxf(s->idleRpm, rpmWheel), engage);
    }
    c->rpm += (rpmTarget - c->rpm) * clampf(dt * 30.0f, 0.0f, 1.0f);
    if (c->rpm < s->idleRpm * 0.8f) c->rpm = s->idleRpm * 0.8f;

    if (c->rpm >= s->limiterRpm) c->limiter = 1;
    else if (c->rpm < s->limiterRpm - 200.0f) c->limiter = 0;

    /* traction control cuts throttle when the driven axle spins */
    float thrEff = thr;
    c->tcActive = 0;
    if (c->tcEnabled && c->vx > -50.0f) {
        float kd = fmaxf(s->driveFront > 0.0f ? c->slipRatioF : -9.0f,
                         s->driveFront < 1.0f ? c->slipRatioR : -9.0f);
        if (kd > 0.10f) {
            float f = 1.0f - clampf((kd - 0.10f) * 7.0f, 0.0f, 0.85f);
            thrEff *= f;
            c->tcActive = f < 0.97f;
        }
    }

    /* reverse speed limiter (~25 km/h) */
    if (c->gear == -1) thrEff *= clampf(1.0f + (c->vx + 6.5f) / 1.5f, 0.0f, 1.0f);

    float eb = s->engineBrakeNm * clampf((c->rpm - s->idleRpm) / (s->redlineRpm - s->idleRpm), 0.0f, 1.3f);
    float full = car_engine_torque(s, c->rpm) * (1.0f - 0.25f * c->damage);
    float clutchFrac = lerpf(0.55f, 1.0f, engage);
    float Te = (c->limiter || c->fuel <= 0.0f) ? 0.0f : full * thrEff * clutchFrac;
    float Tdrag = eb * (1.0f - thrEff) * engage;
    float Twheel = (Te - Tdrag) * ratio * 0.92f;
    if (ratio == 0.0f || c->shiftTimer > 0.0f) Twheel = 0.0f;

    float Tf = Twheel * s->driveFront;
    float Tr = Twheel * (1.0f - s->driveFront);
    float reflected = engage * s->engineInertia * ratio * ratio;
    float If = s->axleInertia + reflected * s->driveFront;
    float Ir = s->axleInertia + reflected * (1.0f - s->driveFront);

    /* ---- tyre loads with longitudinal weight transfer and aero ---- */
    float v2 = c->vx * c->vx + c->vy * c->vy;
    float down = 0.5f * RHO_AIR * s->clA * v2;
    float Wf = m * GRAV * b / L, Wr = m * GRAV * a / L;
    float dT = m * c->ax * s->cgHeight / L;
    float Fzf = Wf - dT + down * s->downforceFront;
    float Fzr = Wr + dT + down * (1.0f - s->downforceFront);
    Fzf = fmaxf(Fzf, 0.15f * Wf);
    Fzr = fmaxf(Fzr, 0.15f * Wr);
    c->loadF = Fzf; c->loadR = Fzr;

    float latG = clampf(absf(c->ay) / GRAV, 0.0f, 2.5f);
    float tgF = tyre_grip(c->tyreTemp[0], c->tyreWear[0]), tgR = tyre_grip(c->tyreTemp[1], c->tyreWear[1]);
    float muF = s->mu * surfMu * tgF * clampf(1.0f - s->loadSens * (Fzf / Wf - 1.0f), 0.6f, 1.25f)
                * clampf(1.0f - s->rollFront * latG, 0.7f, 1.0f);
    float muR = s->mu * surfMu * tgR * clampf(1.0f - s->loadSens * (Fzr / Wr - 1.0f), 0.6f, 1.25f)
                * clampf(1.0f - s->rollRear * latG, 0.7f, 1.0f);

    /* ---- slip quantities ---- */
    float vyF = c->vy + a * c->yawRate;
    float vyR = c->vy - b * c->yawRate;
    float uF = c->vx * cd + vyF * sd;          /* velocity along front tyre heading */
    float sF = -c->vx * sd + vyF * cd;         /* lateral in front tyre frame */
    float uR = c->vx, sR = vyR;

    float denF = fmaxf(absf(uF), 2.0f), denR = fmaxf(absf(uR), 2.0f);
    float kF = clampf((c->wf * R - uF) / denF, -1.5f, 1.5f);
    float kR = clampf((c->wr * R - uR) / denR, -1.5f, 1.5f);
    float alF = atan2f(sF, fmaxf(absf(uF), 1.0f));
    float alR = atan2f(sR, fmaxf(absf(uR), 1.0f));
    c->slipRatioF = kF; c->slipRatioR = kR;
    c->slipAngleF = alF; c->slipAngleR = alR;
    /* tyre relaxation length (~0.9 m): lateral force builds up with distance rolled */
    {
        float kf = clampf(dt * fmaxf(absf(uF), 2.0f) / RELAX_LEN, 0.0f, 1.0f);
        float kr = clampf(dt * fmaxf(absf(uR), 2.0f) / RELAX_LEN, 0.0f, 1.0f);
        c->relaxF += (alF - c->relaxF) * kf;
        c->relaxR += (alR - c->relaxR) * kr;
        alF = c->relaxF; alR = c->relaxR;
    }

    /* ---- tyre forces (per axle) with friction circle ---- */
    float lonF = sinf(s->lonC * atanf(s->lonB * kF));
    float latF = sinf(s->latC * atanf(s->latB * alF));
    float lonR = sinf(s->lonC * atanf(s->lonB * kR));
    float latR = sinf(s->latC * atanf(s->latB * alR));
    float latUseF = clampf(absf(latF), 0.0f, 1.0f), latUseR = clampf(absf(latR), 0.0f, 1.0f);
    float magF = sqrtf(lonF * lonF + latF * latF); if (magF > 1.0f) { lonF /= magF; latF /= magF; }
    float magR = sqrtf(lonR * lonR + latR * latR); if (magR > 1.0f) { lonR /= magR; latR /= magR; }

    float FmaxF = muF * Fzf, FmaxR = muR * Fzr;
    float FxF_t = lonF * FmaxF, FyF_t = -latF * FmaxF;
    float FxR_t = lonR * FmaxR, FyR_t = -latR * FmaxR;

    /* tyre frame -> body frame (front steered) */
    float FxF = FxF_t * cd - FyF_t * sd;
    float FyF = FxF_t * sd + FyF_t * cd;
    float FxR = FxR_t, FyR = FyR_t;

    /* parking-stability damping: kills lateral creep at very low speed */
    float lowSpeed = 1.0f - smoothstepf(0.4f, 3.0f, absf(c->vx));
    float Fdamp = -m * c->vy * 6.0f * lowSpeed * (1.0f - 0.8f * clampf(absf(c->yawRate), 0.0f, 1.0f));

    /* ---- tyre thermal / wear model, fuel burn ---- */
    {
        float spd = absf(c->vx), k30 = spd / 30.0f;
        float wearF = (absf(alF) * latUseF + 0.8f * absf(kF) * clampf(absf(lonF), 0.0f, 1.0f)) * k30;
        float wearR = (absf(alR) * latUseR + 0.8f * absf(kR) * clampf(absf(lonR), 0.0f, 1.0f)) * k30;
        float amb = st->ambient;
        float cool = (1.0f + spd / 25.0f) * 0.022f;
        c->tyreTemp[0] += (60.0f * wearF + 0.9f * k30 - cool * (c->tyreTemp[0] - amb)) * dt;
        c->tyreTemp[1] += (60.0f * wearR + 0.9f * k30 - cool * (c->tyreTemp[1] - amb)) * dt;
        c->tyreWear[0] = clampf(c->tyreWear[0] + 4.0e-4f * wearF * 30.0f * dt, 0.0f, 1.0f);
        c->tyreWear[1] = clampf(c->tyreWear[1] + 4.0e-4f * wearR * 30.0f * dt, 0.0f, 1.0f);
        float burn = 0.002f + 0.030f * thrEff * clampf(c->rpm / s->redlineRpm, 0.0f, 1.0f);
        c->fuel = fmaxf(0.0f, c->fuel - burn * dt);
    }

    /* ---- resistances ---- */
    float speed = sqrtf(v2);
    float kDrag = 0.5f * RHO_AIR * s->cdA;
    float Fdx = -kDrag * speed * c->vx;
    float Fdy = -kDrag * speed * c->vy * 3.0f;
    float crr = 0.012f + st->rr[surf];
    float Frr = -crr * m * GRAV * clampf(c->vx / 0.6f, -1.0f, 1.0f);
    float Fslope = -m * GRAV * gnd->slopeForward;

    /* ---- ESC: brake-based yaw stabiliser (moment = brake force * half track) ---- */
    float Mesc = 0.0f, escBrakeTq = 0.0f;
    c->escActive = 0;
    if (c->escEnabled && c->vx > 8.0f && in->handbrake < 0.1f) {
        float vch = 90.0f;
        float ydes = c->vx * delta / (L * (1.0f + (c->vx / vch) * (c->vx / vch)));
        float ylim = 0.92f * s->mu * surfMu * GRAV / fmaxf(c->vx, 5.0f);
        ydes = clampf(ydes, -ylim, ylim);
        float over = c->yawRate - ydes;
        float thresh = 0.07f + 0.18f * absf(ydes);
        if (absf(over) > thresh) {
            float halfTrack = 0.42f * s->width;
            float Mmax = 0.28f * m * GRAV * surfMu * halfTrack;
            float mag = clampf((absf(over) - thresh) * 7.0f * s->yawInertia, 0.0f, Mmax);
            Mesc = -signf(over) * mag;
            escBrakeTq = mag / halfTrack * R;           /* applied through the front brakes */
            c->escActive = 1;
        }
    }

    float Fx = FxF + FxR + Fdx + Frr + Fslope;
    float Fy = FyF + FyR + Fdy + Fdamp;
    float Mz = a * FyF - b * FyR + Mesc;

    /* ---- axle rotation: implicit in the tyre force for stability ---- */
    float slopeF = FmaxF * s->lonB * s->lonC * fmaxf(cosf(s->lonC * atanf(s->lonB * kF)) /
                   (1.0f + s->lonB * s->lonB * kF * kF), 0.03f);
    float slopeR = FmaxR * s->lonB * s->lonC * fmaxf(cosf(s->lonC * atanf(s->lonB * kR)) /
                   (1.0f + s->lonB * s->lonB * kR * kR), 0.03f);
    /* the longitudinal tyre force acts on the wheel through the steering angle projection */
    float dwF = (Tf - R * FxF_t) / (If / dt + R * R * slopeF / denF);
    float dwR = (Tr - R * FxR_t) / (Ir / dt + R * R * slopeR / denR);
    float wf = c->wf + dwF;
    float wr = c->wr + dwR;

    /* ---- brakes (with ABS) ---- */
    float brkTorque = s->brakeTorque * brk;
    float TbF = brkTorque * s->brakeFront;
    float TbR = brkTorque * (1.0f - s->brakeFront);
    c->absActive = 0;
    if (c->absEnabled && brk > 0.05f && absf(c->vx) > 3.0f) {
        /* allowed slip shrinks as the tyre is also needed for cornering */
        float thF = 0.035f + 0.085f * (1.0f - latUseF);
        float thR = 0.035f + 0.085f * (1.0f - latUseR);
        float fF = clampf(1.0f - (-kF - thF) * 14.0f, 0.10f, 1.0f);
        float fR = clampf(1.0f - (-kR - thR) * 14.0f, 0.10f, 1.0f);
        if (c->vx < 0.0f) { fF = 1.0f; fR = 1.0f; }
        TbF *= fF; TbR *= fR;
        c->absActive = (fF < 0.95f || fR < 0.95f);
    }
    TbF += escBrakeTq;
    TbR += in->handbrake * s->brakeTorque * 0.9f;

    float dbF = dt * TbF / s->axleInertia;
    float dbR = dt * TbR / s->axleInertia;
    if (absf(wf) <= dbF) wf = 0.0f; else wf -= signf(wf) * dbF;
    if (absf(wr) <= dbR) wr = 0.0f; else wr -= signf(wr) * dbR;
    c->wf = wf; c->wr = wr;

    /* ---- integrate body ---- */
    float axb = Fx / m + c->yawRate * c->vy;
    float ayb = Fy / m - c->yawRate * c->vx;
    c->vx += axb * dt;
    c->vy += ayb * dt;
    c->yawRate += (Mz / s->yawInertia) * dt;
    c->yaw += c->yawRate * dt;
    c->yaw = wrap_pi(c->yaw);

    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    c->x += (c->vx * sy + c->vy * cy) * dt;
    c->z += (c->vx * cy - c->vy * sy) * dt;
    c->distance += absf(c->vx) * dt;

    /* filtered body accelerations used for load transfer, HUD and camera */
    float k = clampf(dt * 14.0f, 0.0f, 1.0f);
    c->ax += ((Fx - Fslope) / m - c->ax) * k;
    c->ay += (Fy / m - c->ay) * k;
    c->speed = c->vx;

    c->wheelRot[0] += c->wf * dt;
    c->wheelRot[1] += c->wr * dt;

    float sk = fmaxf(fmaxf(absf(alR) - 0.12f, absf(alF) - 0.14f) * 4.0f,
                     fmaxf(absf(kR) - 0.18f, absf(kF) - 0.18f) * 2.5f);
    c->skid = (speed > 2.0f) ? clampf(sk, 0.0f, 1.0f) : 0.0f;
}

float car_collide(Car *c, float nx, float nz)
{
    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    float vwx = c->vx * sy + c->vy * cy;
    float vwz = c->vx * cy - c->vy * sy;
    float vn = vwx * nx + vwz * nz;
    if (vn >= 0.0f) return 0.0f;

    float impact = -vn;
    float tx = -nz, tz = nx;
    float vt = vwx * tx + vwz * tz;
    float oldVx = c->vx;
    vn = impact * 0.18f;
    vt *= 0.86f;
    vwx = nx * vn + tx * vt;
    vwz = nz * vn + tz * vt;
    c->vx = vwx * sy + vwz * cy;
    c->vy = vwx * cy - vwz * sy;
    c->yawRate *= 0.55f;
    if (absf(oldVx) > 0.5f) {
        float r = c->vx / oldVx;
        c->wf *= r; c->wr *= r;
    }
    if (impact > 3.0f) c->damage = clampf(c->damage + (impact - 3.0f) / 70.0f, 0.0f, 1.0f);
    return impact;
}
