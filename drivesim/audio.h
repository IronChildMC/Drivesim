#ifndef AUDIO_H
#define AUDIO_H

/* Written by the main thread, read by the audio thread. Floats are updated without locks on purpose
 * (single writer / single reader, worst case is one slightly stale sample block). */
typedef struct {
    float rpm, throttle, load;
    int cylinders, style;           /* style 0 hatch, 1 coupe, 2 hypercar */
    int limiter;
    float speed;                    /* m/s */
    float skid;                     /* 0..1 tyre scrub */
    int surface;                    /* SURF_* */
    float wheelHz;
    float rain;                     /* 0..1 */
    float crash;                    /* impact speed, set by the game, cleared by the mixer */
    float pop, shift;               /* triggers */
    float otherRpm, otherVol, otherDoppler, otherPan;
    int otherCyl;
    float master;                   /* 0..1 */
    int engineOn;
    int paused;
    float absRattle;                /* 0..1 */
} AudioState;

extern volatile AudioState g_audio;

void audio_init(void);
void audio_shutdown(void);
void audio_beep(float hz, float seconds, float volume);

#endif
