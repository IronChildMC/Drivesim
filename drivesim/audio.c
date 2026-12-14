/*
 * Procedural audio: engine (wavetable harmonics + intake noise + limiter), gear whine, tyres, wind, rain,
 * kerbs/gravel, impacts, UI beeps and one extra engine voice for the closest opponent.
 */
#include <pspkernel.h>
#include <pspaudio.h>
#include <string.h>
#include "audio.h"
#include "common.h"

#define SR 44100
#define BLOCK 1024
#define TABN 1024

volatile AudioState g_audio;

static int s_chan = -1;
static SceUID s_thread = -1;
static volatile int s_run = 0;
static short __attribute__((aligned(64))) s_buf[BLOCK * 2];
static float s_tab[3][2][TABN];            /* [style][low/high load] */

static const float HARM_LOW[3][8]  = { { 1.0f, 0.35f, 0.18f, 0.10f, 0.06f, 0.03f, 0.02f, 0.01f },
                                       { 1.0f, 0.40f, 0.15f, 0.08f, 0.04f, 0.02f, 0.01f, 0.01f },
                                       { 1.0f, 0.60f, 0.25f, 0.15f, 0.08f, 0.05f, 0.03f, 0.02f } };
static const float HARM_HIGH[3][8] = { { 1.0f, 0.55f, 0.60f, 0.35f, 0.40f, 0.22f, 0.25f, 0.12f },
                                       { 1.0f, 0.50f, 0.45f, 0.30f, 0.28f, 0.18f, 0.14f, 0.10f },
                                       { 1.0f, 0.80f, 0.55f, 0.50f, 0.32f, 0.30f, 0.20f, 0.18f } };

/* beep queue */
static volatile float s_beepHz = 0.0f, s_beepLeft = 0.0f, s_beepVol = 0.0f;

static uint32_t s_rng = 0x9E3779B9u;
static inline float noise(void)
{
    s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5;
    return ((s_rng & 0xFFFF) / 32768.0f) - 1.0f;
}

static void build_tables(void)
{
    for (int st = 0; st < 3; st++)
        for (int ld = 0; ld < 2; ld++) {
            const float *h = ld ? HARM_HIGH[st] : HARM_LOW[st];
            float mx = 0.0f;
            for (int i = 0; i < TABN; i++) {
                float ph = TWO_PI_F * i / TABN, v = 0.0f;
                for (int k = 0; k < 8; k++) v += h[k] * sinf(ph * (k + 1) + 0.6f * k * k * 0.1f);
                s_tab[st][ld][i] = v;
                if (absf(v) > mx) mx = absf(v);
            }
            for (int i = 0; i < TABN; i++) s_tab[st][ld][i] /= mx;
        }
}

static inline float tab_read(int st, int ld, float phase)
{
    float x = phase * TABN;
    int i = (int)x;
    float f = x - i;
    i &= TABN - 1;
    return s_tab[st][ld][i] * (1.0f - f) + s_tab[st][ld][(i + 1) & (TABN - 1)] * f;
}

static int audio_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    float ph = 0, ph2 = 0, phOther = 0, phWhine = 0, phSquel = 0, phLim = 0, phRum = 0, phAbs = 0;
    float rpm = 900, load = 0, fOther = 0;
    float lpIntake = 0, lpWind = 0, lpGravel = 0, bpLow = 0, bpBand = 0, hpRain = 0, rainPrev = 0;
    float crashEnv = 0, popEnv = 0, shiftEnv = 0, crashPh = 0, crashTone = 0;
    float skidSm = 0, windSm = 0, otherSm = 0, beepPh = 0, beepEnv = 0;

    while (s_run) {
        AudioState a = g_audio;                           /* snapshot */
        if (a.crash > 0.0f) { crashEnv = clampf(a.crash / 18.0f, 0.15f, 1.0f); g_audio.crash = 0.0f; crashTone = 55.0f + a.crash * 2.0f; crashPh = 0; }
        if (a.pop > 0.0f) { popEnv = a.pop; g_audio.pop = 0.0f; }
        if (a.shift > 0.0f) { shiftEnv = 1.0f; g_audio.shift = 0.0f; }
        int st = a.style < 0 ? 0 : (a.style > 2 ? 2 : a.style);
        float cyl = a.cylinders > 0 ? (float)a.cylinders : 4.0f;
        float master = clampf(a.master, 0.0f, 1.0f) * (a.paused ? 0.25f : 1.0f);
        float rpmT = a.engineOn ? a.rpm : 0.0f;
        float loadT = a.load;
        float surfLoose = (a.surface == SURF_GRASS) ? 1.0f : (a.surface == SURF_GRAVEL ? 1.0f : 0.0f);
        float kerb = (a.surface == SURF_KERB) ? 1.0f : 0.0f;
        float spd = clampf(a.speed, 0.0f, 120.0f);
        float windT = (spd / 70.0f) * (spd / 70.0f);
        float skidT = a.skid;
        float otherT = a.otherVol;
        float otherF = a.otherRpm / 60.0f * (a.otherCyl > 0 ? a.otherCyl : 6) * 0.5f * a.otherDoppler;
        float wheelHz = a.wheelHz;

        for (int i = 0; i < BLOCK; i++) {
            rpm += (rpmT - rpm) * 0.0016f;
            load += (loadT - load) * 0.0020f;
            skidSm += (skidT - skidSm) * 0.004f;
            windSm += (windT - windSm) * 0.0006f;
            otherSm += (otherT - otherSm) * 0.002f;
            fOther += (otherF - fOther) * 0.0015f;

            float f0 = rpm / 60.0f * cyl * 0.5f;
            ph += f0 / SR; if (ph >= 1.0f) ph -= 1.0f;
            ph2 += f0 * 0.5f / SR; if (ph2 >= 1.0f) ph2 -= 1.0f;
            float rn = clampf((rpm - 800.0f) / 6500.0f, 0.0f, 1.0f);
            float nz = noise();
            lpIntake += (nz - lpIntake) * (0.06f + 0.2f * rn);
            float w = tab_read(st, 0, ph) * (1.0f - load) + tab_read(st, 1, ph) * load;
            float sub = tab_read(st, 0, ph2) * (st == 2 ? 0.30f : (st == 1 ? 0.16f : 0.10f)) * (1.0f - load * 0.6f);
            float eng = (w * (0.16f + 0.42f * load) + sub) + lpIntake * (0.03f + 0.20f * load * rn);
            eng *= clampf(rpm / 500.0f, 0.0f, 1.0f);
            if (a.limiter) {
                phLim += 15.0f / SR; if (phLim >= 1.0f) phLim -= 1.0f;
                eng *= (phLim < 0.45f) ? 1.0f : 0.08f;
            }
            /* transmission whine, grows with speed */
            phWhine += (spd * 22.0f + 80.0f) / SR; if (phWhine >= 1.0f) phWhine -= 1.0f;
            float whine = sinf(phWhine * TWO_PI_F) * clampf(spd / 90.0f, 0.0f, 1.0f) * 0.020f;

            /* tyres on tarmac: band-passed noise + squeal tone */
            float sq = 0.0f;
            if (skidSm > 0.02f && !surfLoose) {
                float cutoff = 0.12f + 0.04f * clampf(spd / 60.0f, 0.0f, 1.0f);
                float hp = nz - bpLow; bpLow += hp * 0.05f;
                bpBand += (hp - bpBand) * cutoff;
                phSquel += (820.0f + spd * 6.0f + noise() * 25.0f) / SR; if (phSquel >= 1.0f) phSquel -= 1.0f;
                sq = (bpBand * 0.55f + sinf(phSquel * TWO_PI_F) * 0.16f) * skidSm * skidSm * 0.55f;
            }
            /* loose surface: rumbly noise */
            lpGravel += (nz - lpGravel) * 0.12f;
            float loose = surfLoose * lpGravel * (0.08f + 0.38f * clampf(spd / 40.0f, 0.0f, 1.0f)) * (a.surface == SURF_GRAVEL ? 1.25f : 0.8f);
            /* kerbs: low periodic thump scaled by wheel rotation */
            phRum += (wheelHz * 4.0f + 8.0f) / SR; if (phRum >= 1.0f) phRum -= 1.0f;
            float rum = kerb * (sinf(phRum * TWO_PI_F) * 0.30f + lpGravel * 0.18f) * clampf(spd / 20.0f, 0.0f, 1.0f);
            /* wind */
            lpWind += (nz - lpWind) * 0.035f;
            float wind = lpWind * windSm * 0.55f;
            /* rain */
            float rain = 0.0f;
            if (a.rain > 0.01f) {
                hpRain = nz - rainPrev; rainPrev = nz;
                rain = hpRain * a.rain * 0.045f * (0.7f + 0.5f * clampf(spd / 60.0f, 0.0f, 1.0f));
            }
            /* ABS rattle */
            float absn = 0.0f;
            if (a.absRattle > 0.01f) {
                phAbs += 24.0f / SR; if (phAbs >= 1.0f) phAbs -= 1.0f;
                absn = (phAbs < 0.5f ? 1.0f : -1.0f) * 0.045f * a.absRattle;
            }
            /* impact, pops, shifts */
            float crash = 0.0f;
            if (crashEnv > 0.001f) {
                crashPh += crashTone / SR; if (crashPh >= 1.0f) crashPh -= 1.0f;
                crash = (sinf(crashPh * TWO_PI_F) * 0.7f + nz * 0.8f) * crashEnv;
                crashEnv *= 0.99985f - 0.0004f;
            }
            float pop = 0.0f;
            if (popEnv > 0.001f) { pop = nz * popEnv * 0.5f; popEnv *= 0.9962f; }
            float shf = 0.0f;
            if (shiftEnv > 0.001f) { shf = nz * shiftEnv * 0.10f; shiftEnv *= 0.9985f; }

            /* opponent engine */
            float oth = 0.0f;
            if (otherSm > 0.002f) {
                phOther += fOther / SR; if (phOther >= 1.0f) phOther -= 1.0f;
                oth = (tab_read(1, 1, phOther) * 0.30f + tab_read(1, 0, phOther * 0.5f) * 0.08f) * otherSm * 0.8f;
            }

            /* beeps */
            float beep = 0.0f;
            if (s_beepLeft > 0.0f) {
                beepPh += s_beepHz / SR; if (beepPh >= 1.0f) beepPh -= 1.0f;
                beepEnv += (1.0f - beepEnv) * 0.05f;
                beep = sinf(beepPh * TWO_PI_F) * 0.22f * s_beepVol * beepEnv;
                s_beepLeft -= 1.0f / SR;
            } else beepEnv = 0.0f;

            float mix = eng + whine + sq + loose + rum + wind + rain + absn + crash + pop + shf;
            float L = mix + oth * (1.0f - a.otherPan) * 0.8f;
            float R = mix + oth * (1.0f + a.otherPan) * 0.8f;
            L = (L + beep) * master * 0.75f; R = (R + beep) * master * 0.75f;
            /* soft clip */
            L = L / (1.0f + absf(L)); R = R / (1.0f + absf(R));
            s_buf[i * 2] = (short)(L * 30000.0f);
            s_buf[i * 2 + 1] = (short)(R * 30000.0f);
        }
        sceAudioOutputBlocking(s_chan, PSP_AUDIO_VOLUME_MAX, s_buf);
    }
    return 0;
}

void audio_init(void)
{
    memset((void *)&g_audio, 0, sizeof(g_audio));
    g_audio.master = 0.8f; g_audio.cylinders = 4; g_audio.rpm = 900; g_audio.otherCyl = 6; g_audio.otherDoppler = 1.0f;
    build_tables();
    s_chan = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, BLOCK, PSP_AUDIO_FORMAT_STEREO);
    if (s_chan < 0) return;
    s_run = 1;
    s_thread = sceKernelCreateThread("audio", audio_thread, 0x11, 0x10000, PSP_THREAD_ATTR_USER, NULL);
    if (s_thread >= 0) sceKernelStartThread(s_thread, 0, NULL);
}

void audio_shutdown(void)
{
    s_run = 0;
    if (s_thread >= 0) { sceKernelWaitThreadEnd(s_thread, NULL); sceKernelDeleteThread(s_thread); s_thread = -1; }
    if (s_chan >= 0) { sceAudioChRelease(s_chan); s_chan = -1; }
}

void audio_beep(float hz, float seconds, float volume)
{
    s_beepHz = hz; s_beepVol = volume; s_beepLeft = seconds;
}
