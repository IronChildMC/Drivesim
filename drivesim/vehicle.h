#ifndef VEHICLE_H
#define VEHICLE_H

#include "common.h"

#define MAX_GEARS 7
#define MAX_TORQUE_PTS 10

typedef struct {
    const char *name;
    const char *drive;          /* "FWD" / "RWD" / "AWD" */
    float mass;                 /* kg */
    float wheelbase;            /* m */
    float cgToFront;            /* m, CG -> front axle */
    float cgHeight;             /* m */
    float yawInertia;           /* kg m^2 */
    float wheelRadius;          /* m */
    float axleInertia;          /* kg m^2, per axle (wheels + driveline) */
    float engineInertia;        /* kg m^2 */

    int nTorque;
    float torqueRpm[MAX_TORQUE_PTS];
    float torqueNm[MAX_TORQUE_PTS];
    float idleRpm, redlineRpm, limiterRpm;
    float engineBrakeNm;        /* closed-throttle drag torque at redline */
    int cylinders;

    int numGears;
    float gear[MAX_GEARS];
    float reverse;
    float finalDrive;
    float driveFront;           /* share of torque to the front axle, 0..1 */

    float cdA;                  /* drag coefficient * frontal area, m^2 */
    float clA;                  /* downforce coefficient * area, m^2 */
    float downforceFront;       /* share of downforce on the front axle */

    float mu;                   /* peak tyre friction on dry asphalt */
    float latB, latC;           /* lateral Pacejka-like shape */
    float lonB, lonC;           /* longitudinal shape */
    float loadSens;             /* grip loss with extra load */
    float rollFront, rollRear;  /* lateral load transfer grip penalty */

    float brakeTorque;          /* total brake torque at the wheels, Nm */
    float brakeFront;           /* brake bias to the front */
    float maxSteer;             /* rad at standstill */
    float steerSpeed;           /* m/s where steering lock halves-ish */

    float length, width, height;
    uint32_t color;
} CarSpec;

typedef struct {
    float mu[SURF_COUNT];       /* grip multiplier, already weather-adjusted */
    float rr[SURF_COUNT];       /* extra rolling resistance coefficient */
    float ambient;              /* air temperature, deg C */
} SurfaceTable;

typedef struct {
    int surface;                /* SURF_* under the car */
    float slopeForward;         /* dy/dl along the car heading (rise/run) */
} GroundInfo;

typedef struct {
    const CarSpec *spec;

    /* World pose */
    float x, z, yaw;
    float y, pitch, roll;       /* y/pitch/roll are filled by the caller (terrain) */

    /* Body-frame velocities */
    float vx, vy, yawRate;

    /* Drivetrain */
    float wf, wr;               /* front/rear axle angular speed, rad/s */
    float rpm;
    int gear;                   /* -1 R, 0 N, 1..n */
    float shiftTimer, shiftHoldoff;
    int automatic;
    int absEnabled, tcEnabled, escEnabled, steerAssist;

    /* Smoothed inputs */
    float throttle, brake, steer, handbrake;
    float steerAngle;

    /* Telemetry */
    float ax, ay;               /* m/s^2, body frame */
    float slipAngleF, slipAngleR;
    float relaxF, relaxR;       /* tyre-relaxed slip angles used for the lateral forces */
    float slipRatioF, slipRatioR;
    float loadF, loadR;         /* N */
    float speed;                /* m/s, signed forward */
    int absActive, tcActive, escActive, limiter;
    float damage;               /* 0..1 */
    float tyreTemp[2];          /* front / rear axle, deg C */
    float tyreWear[2];          /* 0 new .. 1 worn out */
    float fuel;                 /* kg in the tank (adds to the mass) */
    float wheelRot[2];          /* visual rotation, front/rear */
    float skid;                 /* 0..1, tyre noise/smoke amount */
    int surface;
    float distance;             /* m driven */
} Car;

extern const CarSpec g_cars[];
extern const int g_numCars;

void car_init(Car *c, const CarSpec *spec, float x, float z, float yaw);
void car_update(Car *c, const Controls *in, const GroundInfo *g, const SurfaceTable *st, float dt);
float car_engine_torque(const CarSpec *s, float rpm);
/* Wall impact: n = unit normal pointing from the wall into the track (world x,z).
 * Returns the impact speed in m/s (0 if the car was already moving away). */
float car_collide(Car *c, float nx, float nz);

#endif
