/*
 * DriveSim PSP - entry point: input, menus, main loop, persistence.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include "game_int.h"

PSP_MODULE_INFO("DriveSim", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

int g_fps = 0;
static volatile int s_running = 1;

enum { ST_MAIN, ST_MODES, ST_CARS, ST_OPTIONS, ST_HELP, ST_PLAY, ST_PAUSE, ST_RESULTS, ST_EXIT };
static float s_selT = 0.0f; /* ventana para el segundo SELECT */
static int s_state = ST_MAIN, s_sel = 0, s_scroll = 0;
static int s_inGameOptions = 0, s_showTelem = 0, s_helpFromPause = 0;
static float s_menuT = 0.0f, s_finT = 0.0f;
static char s_saveDir[256] = "";

/* ------------------------------------------------------------------ callbacks / persistence */
static int exit_callback(int a, int b, void *c) { (void)a; (void)b; (void)c; s_running = 0; return 0; }
static int callback_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int id = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void)
{
    int th = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);
}

typedef struct { uint32_t magic; float best[3][2]; Settings set;     int lang;
} SaveData;
#define SAVE_MAGIC 0x44535031u

static void save_path(char *out, size_t n) { snprintf(out, n, "%srecords.dat", s_saveDir); }

static void save_records(void)
{
    SaveData d;
    memset(&d, 0, sizeof d);
    d.magic = SAVE_MAGIC;
    for (int c = 0; c < 3; c++) for (int w = 0; w < 2; w++) d.best[c][w] = game_best_lap(c, w);
    d.set = g_set;
    d.lang = g_lang;
    char p[300]; save_path(p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(&d, sizeof d, 1, f); fclose(f); }
}

static void load_records(void)
{
    char p[300]; save_path(p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    SaveData d;
    if ((memset(&d, 0, sizeof d), fread(&d, 1, sizeof d, f) >= sizeof d - sizeof d.lang) && d.magic == SAVE_MAGIC) {
        for (int c = 0; c < 3; c++) for (int w = 0; w < 2; w++) game_set_best_lap(c, w, d.best[c][w]);
        g_set = d.set;
        g_lang = d.lang == 1;
        if (g_set.car < 0 || g_set.car > 2) g_set.car = 0;
        if (g_set.weather < 0 || g_set.weather > 1) g_set.weather = 0;
        if (g_set.tod < 0 || g_set.tod > 2) g_set.tod = 0;
        if (g_set.numAI < 1 || g_set.numAI > 5) g_set.numAI = 3;
        if (g_set.laps < 1 || g_set.laps > 10) g_set.laps = 3;
    }
    fclose(f);
}

/* ------------------------------------------------------------------ input */
static SceCtrlData s_pad;
static unsigned s_prevButtons = 0, s_pressed = 0;
static float s_holdT = 0.0f;
static float s_dig = 0.0f;

static float deadzone(float v, float dz)
{
    float a = absf(v);
    if (a < dz) return 0.0f;
    return (v < 0 ? -1.0f : 1.0f) * (a - dz) / (1.0f - dz);
}

static void read_pad(float dt)
{
    sceCtrlPeekBufferPositive(&s_pad, 1);
    s_pressed = s_pad.Buttons & ~s_prevButtons;
    /* auto-repeat for held directions */
    unsigned dirs = PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT;
    if (s_pad.Buttons & dirs & s_prevButtons) {
        s_holdT += dt;
        if (s_holdT > 0.38f) { s_pressed |= (s_pad.Buttons & dirs); s_holdT = 0.30f; }
    } else s_holdT = 0.0f;
    s_prevButtons = s_pad.Buttons;
}

static PlayerInput make_input(float dt)
{
    PlayerInput pi;
    memset(&pi, 0, sizeof pi);
    float lx = (s_pad.Lx - 128.0f) / 127.0f, ly = (s_pad.Ly - 128.0f) / 127.0f;
    lx = deadzone(lx, 0.12f); ly = deadzone(ly, 0.12f);
    float analog = -(0.40f * absf(lx) + 0.60f * lx * lx) * (lx < 0 ? -1.0f : 1.0f);
    float dig = 0.0f;
    if (s_pad.Buttons & PSP_CTRL_LEFT) dig += 1.0f;
    if (s_pad.Buttons & PSP_CTRL_RIGHT) dig -= 1.0f;
    s_dig += clampf(dig - s_dig, -dt * 4.0f, dt * 4.0f);
    pi.in.steer = (absf(analog) > 0.01f) ? analog : s_dig;
    pi.in.throttle = (s_pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER)) ? 1.0f : 0.0f;
    pi.in.brake = (s_pad.Buttons & (PSP_CTRL_SQUARE | PSP_CTRL_LTRIGGER)) ? 1.0f : 0.0f;
    if (g_set.scheme == SCHEME_ANALOG) {
        if (ly < 0.0f) pi.in.throttle = fmaxf(pi.in.throttle, -ly);
        else pi.in.brake = fmaxf(pi.in.brake, ly);
    }
    pi.in.handbrake = (s_pad.Buttons & PSP_CTRL_CIRCLE) ? 1.0f : 0.0f;
    pi.in.shiftUp = (s_pressed & PSP_CTRL_UP) ? 1 : 0;
    pi.in.shiftDown = (s_pressed & PSP_CTRL_DOWN) ? 1 : 0;
    pi.camPressed = (s_pressed & PSP_CTRL_TRIANGLE) ? 1 : 0;
    pi.resetPressed = 0;
    return pi;
}

/* ------------------------------------------------------------------ menu widgets */
static const char *T_LANG[] = { "ESPAÑOL", "ENGLISH" };
static const char *T_ONOFF[] = { "NO", "SI" };
static const char *T_TRANS[] = { "MANUAL", "AUTOMATICO" };
static const char *T_WEATHER[] = { "DESPEJADO", "LLUVIA" };
static const char *T_TOD[] = { "DIA", "ATARDECER", "NOCHE" };
static const char *T_SCHEME[] = { "STICK + BOTONES", "PEDALES ANALOGICOS" };
static const char *T_UNITS[] = { "KM/H", "MPH" };
static const char *T_DIFF[] = { "FACIL", "NORMAL", "DIFICIL" };

typedef struct { const char *name; int *v; int lo, hi; const char *const *txt; } Opt;
static Opt s_opts[] = {
    { "IDIOMA", &g_lang, 0, 1, T_LANG },
    { "TRANSMISION", &g_set.automatic, 0, 1, T_TRANS },
    { "ABS", &g_set.abs, 0, 1, T_ONOFF },
    { "CONTROL DE TRACCION", &g_set.tc, 0, 1, T_ONOFF },
    { "CONTROL DE ESTABILIDAD", &g_set.esc, 0, 1, T_ONOFF },
    { "AYUDA AL VOLANTE", &g_set.steerAssist, 0, 1, T_ONOFF },
    { "CLIMA", &g_set.weather, 0, 1, T_WEATHER },
    { "HORA DEL DIA", &g_set.tod, 0, 2, T_TOD },
    { "ESQUEMA DE CONTROL", &g_set.scheme, 0, 1, T_SCHEME },
    { "UNIDADES", &g_set.units, 0, 1, T_UNITS },
    { "VOLUMEN", &g_set.volume, 0, 10, NULL },
    { "VUELTAS DE CARRERA", &g_set.laps, 1, 10, NULL },
    { "RIVALES", &g_set.numAI, 1, 5, NULL },
    { "DIFICULTAD", &g_set.difficulty, 0, 2, T_DIFF },
    { "MINIMAPA", &g_set.showMap, 0, 1, T_ONOFF },
    { "CONTADOR DE FPS", &g_set.showFps, 0, 1, T_ONOFF },
};
#define N_OPTS ((int)(sizeof(s_opts) / sizeof(s_opts[0])))

static void beep_move(void) { audio_beep(660.0f, 0.04f, 0.5f); }
static void beep_ok(void) { audio_beep(990.0f, 0.07f, 0.6f); }

static void dim_screen(int a) { gfx_2d(); gfx_rect(0, 0, SCR_W, SCR_H, COL(0, 0, 0, a)); }

static void title_bar(const char *t)
{
    gfx_2d();
    gfx_rect_v(0, 0, SCR_W, 34, COL(10, 12, 20, 220), COL(10, 12, 20, 120));
    gfx_rect(0, 33, SCR_W, 2, COL(255, 90, 40, 255));
    gfx_text(14, 5, 0.85f, COL(255, 255, 255, 255), t);
}

static void hint_bar(const char *t)
{
    gfx_rect_v(0, SCR_H - 22, SCR_W, 22, COL(10, 12, 20, 120), COL(10, 12, 20, 220));
    gfx_text_c(SCR_W / 2, SCR_H - 19, 0.4f, COL(190, 198, 210, 255), t);
}

static void draw_list(const char *const *items, int n, int sel, float x, float y0, float step, float scale)
{
    for (int i = 0; i < n; i++) {
        int on = (i == sel);
        float y = y0 + i * step;
        gfx_rect_h(x - 10, y - 1, 255, step - 3, COL(20, 26, 42, on ? 0 : 170), COL(20, 26, 42, 0));
        if (on) {
            gfx_rect_h(x - 10, y - 1, 275, step - 3, COL(255, 90, 40, 220), COL(255, 170, 40, 0));
            gfx_rect(x - 14, y - 1, 4, step - 3, COL(255, 235, 120, 255));
        }
        gfx_text(x, y, scale, on ? COL(255, 255, 255, 255) : COL(200, 205, 215, 255), items[i]);
    }
}

static int opts_change(Opt *o, int dir)
{
    int v = *o->v + dir;
    if (v < o->lo) v = o->hi;
    if (v > o->hi) v = o->lo;
    *o->v = v;
    return v;
}

/* ------------------------------------------------------------------ screens */
static void draw_options(void)
{
    gfx_2d();
    dim_screen(140);
    title_bar("OPCIONES");
    const int rows = 8;
    if (s_sel < s_scroll) s_scroll = s_sel;
    if (s_sel >= s_scroll + rows) s_scroll = s_sel - rows + 1;
    for (int r = 0; r < rows && s_scroll + r < N_OPTS; r++) {
        int i = s_scroll + r;
        float y = 44.0f + r * 24.0f;
        int on = (i == s_sel);
        if (on) gfx_rect_h(20, y - 2, 440, 22, COL(255, 90, 40, 170), COL(255, 90, 40, 0));
        gfx_text(30, y, 0.58f, on ? COL(255, 255, 255, 255) : COL(205, 210, 220, 255), s_opts[i].name);
        char b[24];
        const char *v;
        if (s_opts[i].txt) v = s_opts[i].txt[*s_opts[i].v];
        else { snprintf(b, sizeof b, "%d", *s_opts[i].v); v = b; }
        gfx_text_r(450, y, 0.58f, on ? COL(255, 220, 90, 255) : COL(170, 200, 255, 255), v);
    }
    if (s_scroll > 0) gfx_text_c(SCR_W / 2, 36, 0.4f, COL(255, 255, 255, 200), "^");
    if (s_scroll + rows < N_OPTS) gfx_text_c(SCR_W / 2, SCR_H - 40, 0.4f, COL(255, 255, 255, 200), "v");
    hint_bar("ARRIBA/ABAJO ELEGIR   IZQ/DER CAMBIAR   O VOLVER");
}

static void draw_bar(float x, float y, float w, float f, uint32_t c)
{
    gfx_rect(x, y, w, 6, COL(0, 0, 0, 150));
    gfx_rect(x, y, w * clampf(f, 0.0f, 1.0f), 6, c);
}

static float peak_hp(const CarSpec *s)
{
    float best = 0.0f;
    for (int i = 0; i < s->nTorque; i++) {
        float p = s->torqueNm[i] * s->torqueRpm[i] * TWO_PI_F / 60.0f / 745.7f;
        if (p > best) best = p;
    }
    return best;
}

static void draw_cars(float t)
{
    game_draw_attract(t, g_set.car, g_carColors[g_set.color & 7]);
    gfx_2d();
    title_bar("ELEGIR COCHE");
    const CarSpec *s = &g_cars[g_set.car];
    static const char *accel[3] = { "8.7 S", "5.7 S", "3.7 S" };
    static const int top[3] = { 217, 289, 350 };
    gfx_rect_v(14, 44, 200, 190, COL(10, 12, 20, 200), COL(10, 12, 20, 160));
    gfx_text(22, 48, 0.78f, COL(255, 255, 255, 255), s->name);
    char b[48];
    snprintf(b, sizeof b, tr("%s  %d CYL"), s->drive, s->cylinders);
    gfx_text(22, 70, 0.45f, COL(255, 170, 90, 255), b);
    float hp = peak_hp(s);
    snprintf(b, sizeof b, tr("POTENCIA  %d CV"), (int)hp); gfx_text(22, 88, 0.42f, COL(210, 215, 225, 255), b);
    draw_bar(22, 102, 170, hp / 650.0f, COL(255, 120, 60, 255));
    snprintf(b, sizeof b, tr("PESO  %d KG"), (int)s->mass); gfx_text(22, 112, 0.42f, COL(210, 215, 225, 255), b);
    draw_bar(22, 126, 170, s->mass / 1800.0f, COL(120, 170, 255, 255));
    snprintf(b, sizeof b, tr("0-100  %s   MAX %d"), accel[g_set.car], top[g_set.car]); gfx_text(22, 136, 0.42f, COL(210, 215, 225, 255), b);
    draw_bar(22, 150, 170, top[g_set.car] / 360.0f, COL(90, 220, 130, 255));
    snprintf(b, sizeof b, tr("AGARRE  %.2f"), s->mu); gfx_text(22, 160, 0.42f, COL(210, 215, 225, 255), b);
    draw_bar(22, 174, 170, s->mu / 1.6f, COL(255, 210, 70, 255));
    float best = game_best_lap(g_set.car, g_set.weather);
    char tb[16]; fmt_time(tb, best);
    snprintf(b, sizeof b, tr("MEJOR  %s"), tb);
    gfx_text(22, 200, 0.6f, COL(150, 235, 170, 255), b);
    snprintf(b, sizeof b, tr("COLOR  %s"), tr(g_carColorNames[g_set.color & 7]));
    gfx_text(22, 216, 0.6f, COL(255, 255, 255, 255), b);
    hint_bar("IZQ/DER COCHE   ARRIBA/ABAJO COLOR   X OK   O VOLVER");
}

static void draw_help(void)
{
    gfx_2d();
    dim_screen(200);
    title_bar("CONTROLES");
    static const char *K[] = { "STICK / CRUCETA IZQ-DER", "X  o  R", "CUADRADO  o  L", "CIRCULO", "CRUCETA ARRIBA / ABAJO",
                               "TRIANGULO", "SELECT", "START" };
    static const char *A[] = { "GIRAR", "ACELERAR", "FRENAR", "FRENO DE MANO", "SUBIR / BAJAR MARCHA",
                               "CAMBIAR CAMARA", "RECOLOCAR (x2: SALIR)", "PAUSA Y OPCIONES" };
    for (int i = 0; i < 8; i++) {
        float y = 40.0f + i * 20.0f;
        gfx_rect(16, y - 2, 448, 19, COL(255, 255, 255, i & 1 ? 10 : 22));
        gfx_text(24, y, 0.6f, COL(255, 160, 80, 255), K[i]);
        gfx_text(250, y, 0.6f, COL(240, 243, 250, 255), A[i]);
    }
    gfx_text(24, 206, 0.6f, COL(170, 210, 255, 255), "MARCHAS: SOLO EN CAMBIO MANUAL (OPCIONES).");
    gfx_text(24, 222, 0.6f, COL(170, 210, 255, 255), "PEDALES ANALOGICOS: STICK ARRIBA/ABAJO.");
    gfx_text(24, 238, 0.6f, COL(255, 200, 120, 255), "ABS, TRACCION Y ESTABILIDAD AYUDAN.");
    hint_bar("O  VOLVER");
}

static void draw_main(float t)
{
    game_draw_attract(t, g_set.car, g_carColors[g_set.color & 7]);
    gfx_2d();
    gfx_rect_h(0, 0, 290, SCR_H, COL(8, 10, 16, 235), COL(8, 10, 16, 0));
    gfx_text(18, 14, 1.3f, COL(255, 255, 255, 255), "DRIVESIM");
    gfx_text(20, 50, 0.55f, COL(255, 110, 50, 255), "PSP  -  CONDUCCION REALISTA");
    static const char *items[] = { "JUGAR", "ELEGIR COCHE", "OPCIONES", "CONTROLES" };
    draw_list(items, 4, s_sel, 28, 94, 31, 0.82f);
    char b[48];
    snprintf(b, sizeof b, "%s  -  %s  -  %s", g_cars[g_set.car].name, tr(T_WEATHER[g_set.weather]), tr(T_TOD[g_set.tod]));
    gfx_text(20, SCR_H - 42, 0.6f, COL(190, 198, 210, 255), b);
    hint_bar("ARRIBA/ABAJO ELEGIR   X ACEPTAR");
}

static void draw_modes(float t)
{
    game_draw_attract(t, g_set.car, g_carColors[g_set.color & 7]);
    gfx_2d();
    gfx_rect_h(0, 0, 290, SCR_H, COL(8, 10, 16, 235), COL(8, 10, 16, 0));
    title_bar("SELECCIONAR MODO");
    static const char *items[] = { "CONTRARRELOJ", "CARRERA", "CONDUCCION LIBRE", "DRIFT - CONSIGUE PUNTOS" };
    draw_list(items, 4, s_sel, 28, 72, 34, 0.72f);
    hint_bar("ARRIBA/ABAJO ELEGIR   X JUGAR   O VOLVER");
}

static void draw_results(void)
{
    dim_screen(190);
    title_bar(g_mode == MODE_RACE ? "RESULTADOS" : "SESION");
    ResultRow rows[MAX_RACERS];
    int n = game_results(rows, MAX_RACERS);
    for (int i = 0; i < n; i++) {
        float y = 48.0f + i * 26.0f;
        int you = (strcmp(rows[i].name, "YOU") == 0);
        if (you) gfx_rect_h(20, y - 2, 440, 24, COL(255, 90, 40, 170), COL(255, 90, 40, 0));
        char b[40], tb[16];
        snprintf(b, sizeof b, "%d.", rows[i].pos);
        gfx_text(28, y, 0.7f, COL(255, 255, 255, 255), b);
        gfx_text(70, y, 0.7f, you ? COL(255, 235, 120, 255) : COL(220, 225, 235, 255), rows[i].name);
        fmt_time(tb, rows[i].time);
        gfx_text_r(310, y, 0.62f, COL(255, 255, 255, 255), rows[i].time >= 0 ? tb : "-");
        fmt_time(tb, rows[i].bestLap);
        snprintf(b, sizeof b, tr("MEJOR %s"), tb);
        gfx_text_r(452, y + 3, 0.42f, COL(150, 235, 170, 255), b);
    }
    hint_bar("X CONTINUAR");
}

static void draw_pause(void)
{
    dim_screen(190);
    title_bar("PAUSA");
    static const char *items[] = { "CONTINUAR", "REINICIAR", "OPCIONES", "CONTROLES", "TELEMETRIA", "SALIR AL MENU" };
    draw_list(items, 6, s_sel, 30, 48, 25, 0.72f);
    if (s_showTelem) {
        char lines[10][40]; int n = 0;
        game_telemetry_text(lines, 10, &n);
        gfx_rect(206, 46, 262, 14 + n * 16, COL(10, 12, 20, 200));
        for (int i = 0; i < n; i++) gfx_text(214, 50 + i * 16, 0.42f, COL(200, 235, 255, 255), lines[i]);
    }
    hint_bar("ARRIBA/ABAJO ELEGIR   X ACEPTAR   START CONTINUAR");
}

/* ------------------------------------------------------------------ state handling */
static void to_state(int st) { s_state = st; s_sel = 0; s_scroll = 0; }

static void start_session(int mode)
{
    game_start(mode);
    to_state(ST_PLAY);
    s_finT = 0.0f;
}

static void nav(int *sel, int n)
{
    if (s_pressed & PSP_CTRL_UP) { *sel = (*sel + n - 1) % n; beep_move(); }
    if (s_pressed & PSP_CTRL_DOWN) { *sel = (*sel + 1) % n; beep_move(); }
}

static void handle_options(int inGame)
{
    nav(&s_sel, N_OPTS);
    int dir = 0;
    if (s_pressed & PSP_CTRL_LEFT) dir = -1;
    if (s_pressed & PSP_CTRL_RIGHT) dir = 1;
    if (dir) {
        opts_change(&s_opts[s_sel], dir);
        beep_move();
        if (inGame) game_apply_live(); else game_apply_settings();
    }
    if (s_pressed & PSP_CTRL_CIRCLE) {
        beep_ok(); save_records();
        if (inGame) { s_inGameOptions = 0; s_sel = 2; } else to_state(ST_MAIN);
    }
}

int main(int argc, char **argv)
{
    setup_callbacks();
    scePowerSetClockFrequency(333, 333, 166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    if (argc > 0 && argv && argv[0]) {
        snprintf(s_saveDir, sizeof s_saveDir, "%s", argv[0]);
        char *sl = strrchr(s_saveDir, '/');
        if (sl) sl[1] = '\0'; else s_saveDir[0] = '\0';
    }

    gfx_init();
    game_init();
    load_records();
    game_apply_settings();

    unsigned long long last = sceKernelGetSystemTimeWide();
    float fpsAcc = 0.0f; int fpsCount = 0;
    float bestSeen = game_best_lap(g_set.car, g_set.weather);

    while (s_running) {
        unsigned long long now = sceKernelGetSystemTimeWide();
        float dt = (float)(now - last) * 1e-6f;
        last = now;
        if (dt > 0.1f) dt = 0.1f;
        fpsAcc += dt; fpsCount++;
        if (fpsAcc >= 0.5f) { g_fps = (int)(fpsCount / fpsAcc + 0.5f); fpsAcc = 0.0f; fpsCount = 0; }
        s_menuT += dt;
        read_pad(dt);

        gfx_begin_frame();
        switch (s_state) {
        case ST_MAIN: {
            nav(&s_sel, 4);
            if (s_pressed & PSP_CTRL_CROSS) {
                beep_ok();
                switch (s_sel) {
                case 0: s_sel = 0; to_state(ST_MODES); break;
                case 1: to_state(ST_CARS); break;
                case 2: s_inGameOptions = 0; to_state(ST_OPTIONS); break;
                case 3: to_state(ST_HELP); break;
                }
            }
            if (s_state == ST_MAIN) draw_main(s_menuT);
            break; }
        case ST_MODES: {
            nav(&s_sel, 4);
            if (s_pressed & PSP_CTRL_CIRCLE) { beep_ok(); to_state(ST_MAIN); s_sel = 0; }
            if (s_pressed & PSP_CTRL_CROSS) {
                beep_ok();
                switch (s_sel) {
                case 0: start_session(MODE_TT); break;
                case 1: start_session(MODE_RACE); break;
                case 2: start_session(MODE_FREE); break;
                case 3: start_session(MODE_DRIFT); break;
                }
            }
            if (s_state == ST_MODES) draw_modes(s_menuT);
            break; }
        case ST_CARS:
            if (s_pressed & PSP_CTRL_LEFT) { g_set.car = (g_set.car + g_numCars - 1) % g_numCars; beep_move(); }
            if (s_pressed & PSP_CTRL_RIGHT) { g_set.car = (g_set.car + 1) % g_numCars; beep_move(); }
            if (s_pressed & PSP_CTRL_UP) { g_set.color = (g_set.color + 7) & 7; beep_move(); }
            if (s_pressed & PSP_CTRL_DOWN) { g_set.color = (g_set.color + 1) & 7; beep_move(); }
            if (s_pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) { beep_ok(); save_records(); to_state(ST_MAIN); s_sel = 1; }
            if (s_state == ST_CARS) draw_cars(s_menuT);
            break;
        case ST_OPTIONS:
            handle_options(0);
            game_draw_attract(s_menuT, g_set.car, g_carColors[g_set.color & 7]);
            if (s_state == ST_OPTIONS) draw_options();
            break;
        case ST_HELP:
            if (s_pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) {
                beep_ok();
                if (s_helpFromPause) { s_helpFromPause = 0; s_state = ST_PAUSE; s_sel = 3; }
                else { to_state(ST_MAIN); s_sel = 3; }
            }
            if (s_helpFromPause) game_draw(); else game_draw_attract(s_menuT, g_set.car, g_carColors[g_set.color & 7]);
            if (s_state == ST_HELP) draw_help();
            break;
        case ST_PLAY: {
            PlayerInput pi = make_input(dt);
            int salir = 0;
            if (s_pressed & PSP_CTRL_SELECT) {
                if (s_selT > 0.0f) { salir = 1; s_selT = 0.0f; } else s_selT = 0.4f;
            } else if (s_selT > 0.0f) {
                s_selT -= dt;
                if (s_selT <= 0.0f) pi.resetPressed = 1;   /* una sola pulsacion: recolocar */
            }
            game_update(dt, &pi, 0);
            game_draw();
            if (salir) { s_state = ST_EXIT; s_sel = 0; g_audio.paused = 1; beep_ok(); break; }
            if (s_pressed & PSP_CTRL_START) { s_selT = 0.0f; s_state = ST_PAUSE; s_sel = 0; g_audio.paused = 1; }
            if (game_state() == SESSION_FINISHED) {
                s_finT += dt;
                if (s_finT > 4.5f) { s_state = ST_RESULTS; s_sel = 0; }
            }
            float b = game_best_lap(g_set.car, g_set.weather);
            if (b != bestSeen) { bestSeen = b; save_records(); }
            break; }
        case ST_PAUSE:
            game_update(dt, NULL, 1);
            game_draw();
            if (s_inGameOptions) {
                handle_options(1);
                if (s_inGameOptions) draw_options(); else draw_pause();
            } else {
                nav(&s_sel, 6);
                if (s_pressed & PSP_CTRL_START) { s_state = ST_PLAY; g_audio.paused = 0; }
                if (s_pressed & PSP_CTRL_CROSS) {
                    beep_ok();
                    switch (s_sel) {
                    case 0: s_state = ST_PLAY; g_audio.paused = 0; break;
                    case 1: start_session(g_mode); break;
                    case 2: s_inGameOptions = 1; s_sel = 0; s_scroll = 0; break;
                    case 3: s_helpFromPause = 1; s_state = ST_HELP; s_sel = 0; break;
                    case 4: s_showTelem = !s_showTelem; break;
                    case 5: save_records(); g_audio.engineOn = 0; game_apply_settings(); s_inGameOptions = 0; to_state(ST_MAIN); break;
                    }
                }
                if (s_state == ST_PAUSE) { if (s_inGameOptions) draw_options(); else draw_pause(); }
            }
            break;
        case ST_EXIT: {
            static const char *const items[] = { "SEGUIR JUGANDO", "SALIR AL MENU" };
            game_update(dt, NULL, 1);
            game_draw();
            nav(&s_sel, 2);
            dim_screen(170);
            title_bar("SALIR DE LA PARTIDA");
            draw_list(items, 2, s_sel, 130, 100, 36, 0.85f);
            hint_bar("X ACEPTAR   O CANCELAR");
            if ((s_pressed & PSP_CTRL_CIRCLE) || ((s_pressed & PSP_CTRL_CROSS) && s_sel == 0)) { s_state = ST_PLAY; g_audio.paused = 0; }
            else if (s_pressed & PSP_CTRL_CROSS) { beep_ok(); save_records(); g_audio.engineOn = 0; game_apply_settings(); to_state(ST_MAIN); }
            break; }
        case ST_RESULTS:
            game_update(dt, NULL, 1);
            game_draw();
            draw_results();
            if (s_pressed & PSP_CTRL_CROSS) { beep_ok(); save_records(); g_audio.engineOn = 0; to_state(ST_MAIN); }
            break;
        }
        gfx_end_frame();
    }

    save_records();
    audio_shutdown();
    gfx_shutdown();
    sceKernelExitGame();
    return 0;
}
