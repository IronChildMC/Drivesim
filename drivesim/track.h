#ifndef TRACK_H
#define TRACK_H

#include "common.h"

#define TRACK_MAX_PTS 1200
#define TRACK_MAX_PROPS 1600

#define ROAD_WIDTH 12.0f
#define KERB_WIDTH 1.4f
#define GRAVEL_START 7.0f      /* metres beyond the road edge */
#define WALL_DIST 13.0f        /* barrier distance beyond the road edge */
#define APRON_WIDTH 7.0f       /* flat grass behind the barrier */
#define SKIRT_WIDTH 12.0f      /* embankment sloping down to the base ground */

typedef struct {
    float x, z, y;
    float tx, tz;              /* unit tangent in the ground plane */
    float nx, nz;              /* unit left normal */
    float s;                   /* distance along the lap, m */
    float curv;                /* signed curvature, 1/m (left = +) */
    float width;               /* road width */
    uint8_t kerbL, kerbR;
} TrackPt;

enum { PROP_TREE = 0, PROP_BUILDING, PROP_STAND, PROP_POLE, PROP_BOARD, PROP_GANTRY, PROP_BUSH };

typedef struct {
    float x, y, z, yaw;
    float sx, sy, sz;          /* half sizes / dimensions depending on type */
    int type, idx;
    uint32_t color, color2;
} Prop;

typedef struct {
    TrackPt p[TRACK_MAX_PTS];
    int n;
    float length;
    float baseY;               /* flat ground level far from the road */
    Prop props[TRACK_MAX_PROPS];
    int nprops;
    int sector1, sector2;      /* sample indices of the two split points */
    int propFirst[TRACK_MAX_PTS + 1];   /* props are sorted by idx: [propFirst[i], propFirst[i+1]) */
} Track;

typedef struct {
    int idx;                   /* segment start index */
    float t;                   /* 0..1 inside the segment */
    float s;                   /* distance along the lap */
    float lateral;             /* + left of the centreline, m */
    float halfWidth;
    float y;                   /* road height at this point */
    float dyds;
    float tangentYaw;          /* heading of the track, rad (same convention as car yaw) */
    float curv;
    int surface;
    int wall;                  /* 1 if beyond the barrier */
    float wallNx, wallNz;      /* normal into the track */
    float penetration;
    float distToCenter;
} TrackQuery;

void track_build(Track *t);
/* hint: previous idx (or -1 for a full search). Returns the segment index. */
int track_query(const Track *t, float x, float z, int hint, TrackQuery *q);
void track_pose_at(const Track *t, int idx, float lateral, float *x, float *z, float *yaw);
float track_height_at_s(const Track *t, float s);

#endif
