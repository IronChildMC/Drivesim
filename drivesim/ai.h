#ifndef AI_H
#define AI_H

#include "vehicle.h"
#include "track.h"

typedef struct {
    float v[TRACK_MAX_PTS];         /* target speed per track sample, m/s */
} AiProfile;

/* gripScale: 1 dry, lower in the rain. skill 0.85..1.0 scales how close to the limit the driver goes. */
void ai_build_profile(AiProfile *p, const Track *t, const CarSpec *spec, float gripScale, float skill);
void ai_drive(const AiProfile *p, const Track *t, const Car *c, int idx, float lane, float vscale, Controls *out);

#endif
