#ifndef GAME_H
#define GAME_H

#include "vehicle.h"

enum { MODE_TT = 0, MODE_RACE, MODE_FREE, MODE_DRIFT };
enum { SCHEME_BUTTONS = 0, SCHEME_ANALOG, SCHEME_COUNT };

typedef struct {
    int car, color;
    int automatic, abs, tc, esc, steerAssist;
    int weather, tod;
    int scheme, units, volume;          /* units: 0 km/h, 1 mph; volume 0..10 */
    int laps, numAI, difficulty;        /* difficulty 0..2 */
    int showMap, showFps;
} Settings;

extern Settings g_set;

typedef struct {
    Controls in;
    int camPressed, resetPressed;
} PlayerInput;

typedef enum { SESSION_COUNTDOWN = 0, SESSION_RACING, SESSION_FINISHED } SessionState;

typedef struct {
    int pos, total;
    float time, bestLap;
    char name[16];
} ResultRow;

void game_init(void);
void game_apply_settings(void);              /* weather, tod, volume ... */
void game_apply_live(void);                  /* settings changed during a session (assists, weather) */
void game_start(int mode);
void game_update(float dt, const PlayerInput *pin, int paused);
void game_draw(void);
void game_draw_attract(float t, int car, uint32_t color);   /* menu backdrop with the selected car */
SessionState game_state(void);
int game_mode(void);
float game_best_lap(int car, int weather);
void game_set_best_lap(int car, int weather, float t);
int game_results(ResultRow *rows, int max);
void game_telemetry_text(char lines[][40], int max, int *n);
const Car *game_player(void);

extern const uint32_t g_carColors[8];
extern const char *g_carColorNames[8];

#endif
