/* Opponent driver: speed profile from curvature with a braking pass, pure-pursuit steering. */
#include "ai.h"

static int car_index(const CarSpec *s) { return (int)(s - g_cars); }

void ai_build_profile(AiProfile *p, const Track *t, const CarSpec *spec, float gripScale, float skill)
{
    static const float aym[3] = { 6.2f, 7.0f, 9.5f };
    static const float dec[3] = { 4.5f, 5.5f, 8.0f };
    int ci = car_index(spec);
    if (ci < 0 || ci > 2) ci = 0;
    float a = aym[ci] * gripScale * skill, d = dec[ci] * gripScale * skill;
    float vmax = 98.0f * (0.9f + 0.1f * skill);
    int n = t->n;
    float ds = t->length / n;
    for (int i = 0; i < n; i++) {
        float cv = 0.0f;
        for (int k = -2; k <= 2; k++) cv = fmaxf(cv, absf(t->p[(i + k + n) % n].curv));   /* smoothed worst case */
        float v = sqrtf(a / fmaxf(cv, 1e-4f));
        p->v[i] = v > vmax ? vmax : v;
    }
    for (int pass = 0; pass < 2; pass++)
        for (int i = n - 1; i >= 0; i--) {
            int j = (i + 1) % n;
            float vv = sqrtf(p->v[j] * p->v[j] + 2.0f * d * 0.8f * ds);
            if (vv < p->v[i]) p->v[i] = vv;
        }
}

void ai_drive(const AiProfile *p, const Track *t, const Car *c, int idx, float lane, float vscale, Controls *out)
{
    const CarSpec *s = c->spec;
    int n = t->n;
    float v = c->vx;
    float vt = p->v[idx];
    for (int k = 1; k < 8; k++) { float vv = p->v[(idx + k) % n]; if (vv < vt) vt = vv; }
    vt *= vscale;

    float Ld = 6.0f + 0.45f * absf(v);
    int la = (int)(Ld / (t->length / n)) + 1;
    const TrackPt *tp = &t->p[(idx + la) % n];
    float tx = tp->x + tp->nx * lane, tz = tp->z + tp->nz * lane;
    float dx = tx - c->x, dz = tz - c->z;
    float fx = sinf(c->yaw), fz = cosf(c->yaw), lx = cosf(c->yaw), lz = -sinf(c->yaw);
    float xl = dx * fx + dz * fz, yl = dx * lx + dz * lz;
    float ld2 = fmaxf(xl * xl + yl * yl, 1.0f);
    float delta = atanf(2.0f * yl / ld2 * s->wheelbase);
    float lock = s->maxSteer / (1.0f + (absf(v) / s->steerSpeed) * (absf(v) / s->steerSpeed));

    out->steer = clampf(delta / lock, -1.0f, 1.0f);
    float e = vt - v;
    float use = clampf(absf(tp->curv) * v * v / 8.0f, 0.0f, 1.0f);
    out->throttle = clampf(e * 0.35f, 0.0f, 1.0f);
    out->brake = clampf(-e * 0.25f, 0.0f, 1.0f) * (1.0f - 0.75f * use);
    out->handbrake = 0.0f;
    out->shiftUp = out->shiftDown = 0;
}
