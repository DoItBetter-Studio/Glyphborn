#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 199309L
#endif
#if defined(_WIN32)
#include <windows.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "input/input_backend.h"

#define DEADZONE      0.22f
#define TEXT_MAX      64
#define REPEAT_DELAY  0.40     /* seconds before a held key repeats */
#define REPEAT_EVERY  0.04

static const InputCode DEFAULTS[ACTION_COUNT][BINDINGS_PER_ACTION] = {
    [ACTION_FORWARD]   = { 'W', CODE_UP, PAD_UP },
    [ACTION_BACK]      = { 'S', CODE_DOWN, PAD_DOWN },
    [ACTION_LEFT]      = { 'A', CODE_LEFT, PAD_LEFT },
    [ACTION_RIGHT]     = { 'D', CODE_RIGHT, PAD_RIGHT },
    [ACTION_ASCEND]    = { CODE_SPACE, PAD_RB },
    [ACTION_DESCEND]   = { 'C', PAD_LB },
    [ACTION_SPRINT]    = { CODE_SHIFT, PAD_LS },
    [ACTION_PRIMARY]   = { MOUSE_LEFT, PAD_RT },
    [ACTION_SECONDARY] = { MOUSE_MIDDLE, PAD_LT },
    [ACTION_LOOK]      = { MOUSE_RIGHT },
    [ACTION_CONFIRM]   = { CODE_ENTER, PAD_A },
    [ACTION_CANCEL]    = { CODE_BACKSPACE, PAD_B },
    [ACTION_INTERACT]  = { 'E', PAD_X },
    [ACTION_ALT]       = { 'Q', PAD_Y },
    [ACTION_MENU]      = { CODE_ESCAPE, PAD_START },
    [ACTION_EDITOR]    = { CODE_TAB, PAD_BACK },
};

static const char* ACTION_NAMES[ACTION_COUNT] = {
    "forward", "back", "left", "right", "ascend", "descend", "sprint",
    "primary", "secondary", "look", "confirm", "cancel", "interact", "alt",
    "menu", "editor"
};

static InputCode s_bindings[ACTION_COUNT][BINDINGS_PER_ACTION];
static RawInput  s_now, s_before;
static bool      s_mouse_look, s_using_pad;

/* Typed characters wait in s_pending until the next input_update */
static uint32_t s_pending[TEXT_MAX], s_text[TEXT_MAX];
static int      s_pending_count, s_text_count;
static bool     s_text_capture;

enum { EDIT_BACKSPACE, EDIT_ENTER, EDIT_LEFT, EDIT_RIGHT, EDIT_UP, EDIT_DOWN, EDIT_COUNT };
static const InputCode EDIT_CODES[EDIT_COUNT] = {
    CODE_BACKSPACE, CODE_ENTER, CODE_LEFT, CODE_RIGHT, CODE_UP, CODE_DOWN
};
static bool   s_edit[EDIT_COUNT];
static double s_next_repeat[EDIT_COUNT];

static double seconds(void)
{
#if defined(_WIN32)
    return (double)GetTickCount64() * 0.001;
#elif defined(__YGGDRASIL__)
    return 0.0;                            /* no keyboard, so nothing repeats */
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}

static void stick(float* x, float* y)
{
    float length = sqrtf(*x * *x + *y * *y);
    float scale = length > DEADZONE
        ? (fminf(length, 1.0f) - DEADZONE) / (1.0f - DEADZONE) / length : 0.0f;
    *x *= scale;
    *y *= scale;
}

static bool held(const RawInput* raw, InputAction a)
{
    for (int i = 0; i < BINDINGS_PER_ACTION; i++) {
        InputCode code = s_bindings[a][i];
        if (s_text_capture && code < MOUSE_LEFT) continue;     /* typing */
        if (code != CODE_NONE && raw->down[code]) return true;
    }
    return false;
}

void input_init(void* platform_context)
{
    memset(&s_now, 0, sizeof(s_now));
    memset(&s_before, 0, sizeof(s_before));
    input_reset_bindings();
    input_load_bindings("bindings.cfg");       /* optional */
    input_backend_init(platform_context);
}

void input_update(void)
{
    s_before = s_now;
    memset(&s_now, 0, sizeof(s_now));
    s_now.mouse_x = s_before.mouse_x;
    s_now.mouse_y = s_before.mouse_y;
    input_backend_poll(&s_now, s_mouse_look);
    stick(&s_now.lx, &s_now.ly);
    stick(&s_now.rx, &s_now.ry);

    bool pad = s_now.lx != 0.0f || s_now.ly != 0.0f || s_now.rx != 0.0f || s_now.ry != 0.0f;
    bool desk = s_now.mouse_x != s_before.mouse_x || s_now.mouse_y != s_before.mouse_y;
    for (int c = 1; c < INPUT_CODE_COUNT; c++)
        if (s_now.down[c]) *(c >= PAD_A ? &pad : &desk) = true;
    if (pad) s_using_pad = true;
    else if (desk) s_using_pad = false;

    memcpy(s_text, s_pending, sizeof(s_text));
    s_text_count = s_pending_count;
    s_pending_count = 0;

    double now = seconds();
    for (int i = 0; i < EDIT_COUNT; i++) {
        InputCode c = EDIT_CODES[i];
        s_edit[i] = false;
        if (!s_now.down[c]) continue;
        if (!s_before.down[c]) {
            s_edit[i] = true;
            s_next_repeat[i] = now + REPEAT_DELAY;
        } else if (now >= s_next_repeat[i]) {
            s_edit[i] = true;
            s_next_repeat[i] = now + REPEAT_EVERY;
        }
    }
}

/* -- Text entry ---------------------------------------------------------- */

void input_set_text_capture(bool enabled)
{
    if (enabled && !s_text_capture) s_text_count = s_pending_count = 0;
    s_text_capture = enabled;
}

void input_text_push(uint32_t codepoint)
{
    if (s_text_capture && s_pending_count < TEXT_MAX) s_pending[s_pending_count++] = codepoint;
}

void     input_text_clear(void)    { s_pending_count = 0; }
int      input_text_count(void)    { return s_text_count; }
uint32_t input_text_at(int i)      { return i >= 0 && i < s_text_count ? s_text[i] : 0; }

bool input_key_pressed_backspace(void) { return s_edit[EDIT_BACKSPACE]; }
bool input_key_pressed_enter(void)     { return s_edit[EDIT_ENTER]; }
bool input_key_pressed_left(void)      { return s_edit[EDIT_LEFT]; }
bool input_key_pressed_right(void)     { return s_edit[EDIT_RIGHT]; }
bool input_key_pressed_up(void)        { return s_edit[EDIT_UP]; }
bool input_key_pressed_down(void)      { return s_edit[EDIT_DOWN]; }

bool input_get_button(InputAction a)  { return held(&s_now, a); }
bool input_button_down(InputAction a) { return held(&s_now, a) && !held(&s_before, a); }
bool input_button_up(InputAction a)   { return !held(&s_now, a) && held(&s_before, a); }

void input_move(float* x, float* y)
{
    *x = s_now.lx + (float)held(&s_now, ACTION_RIGHT) - (float)held(&s_now, ACTION_LEFT);
    *y = s_now.ly + (float)held(&s_now, ACTION_FORWARD) - (float)held(&s_now, ACTION_BACK);
    float length = sqrtf(*x * *x + *y * *y);
    if (length > 1.0f) { *x /= length; *y /= length; }   /* no faster diagonals */
}

void input_stick_look(float* x, float* y)  { *x = s_now.rx; *y = s_now.ry; }
void input_mouse_delta(float* x, float* y) { *x = s_now.mouse_dx; *y = s_now.mouse_dy; }
void input_set_mouse_look(bool enabled)    { s_mouse_look = enabled; }
bool input_using_pad(void)                 { return s_using_pad; }

int32_t input_get_mouse_x(void)      { return s_now.mouse_x; }
int32_t input_get_mouse_y(void)      { return s_now.mouse_y; }
bool input_get_mouse_button(void)    { return s_now.down[MOUSE_LEFT]; }
bool input_mouse_button_down(void)   { return s_now.down[MOUSE_LEFT] && !s_before.down[MOUSE_LEFT]; }
bool input_mouse_button_up(void)     { return !s_now.down[MOUSE_LEFT] && s_before.down[MOUSE_LEFT]; }
bool input_get_right_mouse(void)     { return s_now.down[MOUSE_RIGHT]; }

/* -- Bindings ------------------------------------------------------------ */

void input_bind(InputAction a, int slot, InputCode code)
{
    if (a >= 0 && a < ACTION_COUNT && slot >= 0 && slot < BINDINGS_PER_ACTION &&
        code >= 0 && code < INPUT_CODE_COUNT)
        s_bindings[a][slot] = code;
}

InputCode input_binding(InputAction a, int slot) { return s_bindings[a][slot]; }
void input_reset_bindings(void) { memcpy(s_bindings, DEFAULTS, sizeof(s_bindings)); }

InputCode input_pressed_code(void)
{
    for (int c = 1; c < INPUT_CODE_COUNT; c++)
        if (s_now.down[c] && !s_before.down[c]) return (InputCode)c;
    return CODE_NONE;
}

const char* input_action_name(InputAction a) { return ACTION_NAMES[a]; }

const char* input_code_name(InputCode code)
{
    static const char* keys[] = { "Shift", "Ctrl", "Alt", "Up", "Down", "Left", "Right",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12" };
    static const char* mouse[] = { "Mouse Left", "Mouse Right", "Mouse Middle" };
    static const char* pad[] = { "Pad A", "Pad B", "Pad X", "Pad Y", "Pad LB", "Pad RB",
        "Pad LT", "Pad RT", "Pad Back", "Pad Start", "Pad LS", "Pad RS",
        "Pad Up", "Pad Down", "Pad Left", "Pad Right" };
    static char single[2];

    if (code >= PAD_A && code <= PAD_RIGHT)          return pad[code - PAD_A];
    if (code >= MOUSE_LEFT && code <= MOUSE_MIDDLE)  return mouse[code - MOUSE_LEFT];
    if (code >= CODE_SHIFT && code <= CODE_F12)        return keys[code - CODE_SHIFT];
    switch (code) {
    case CODE_SPACE:     return "Space";
    case CODE_ENTER:     return "Enter";
    case CODE_TAB:       return "Tab";
    case CODE_ESCAPE:    return "Escape";
    case CODE_BACKSPACE: return "Backspace";
    default:
        single[0] = (code > 32 && code < 127) ? (char)code : '-';
        return single;
    }
}

/* One line per action: name then up to three code numbers */
bool input_save_bindings(const char* path)
{
    FILE* f = fopen(path, "w");
    if (!f) return false;
    for (int a = 0; a < ACTION_COUNT; a++)
        fprintf(f, "%s %d %d %d\n", ACTION_NAMES[a],
                s_bindings[a][0], s_bindings[a][1], s_bindings[a][2]);
    return fclose(f) == 0;
}

bool input_load_bindings(const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f) return false;
    char name[32];
    int c[3];
    while (fscanf(f, "%31s %d %d %d", name, &c[0], &c[1], &c[2]) == 4)
        for (int a = 0; a < ACTION_COUNT; a++)
            if (strcmp(name, ACTION_NAMES[a]) == 0)
                for (int i = 0; i < BINDINGS_PER_ACTION; i++)
                    input_bind((InputAction)a, i, (InputCode)c[i]);
    fclose(f);
    return true;
}