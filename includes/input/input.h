#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>

/* What the game asks about. Keys are bound to these, and can be rebound. */
typedef enum {
    ACTION_FORWARD, ACTION_BACK, ACTION_LEFT, ACTION_RIGHT,
    ACTION_ASCEND, ACTION_DESCEND, ACTION_SPRINT,
    ACTION_PRIMARY, ACTION_SECONDARY, ACTION_LOOK,
    ACTION_CONFIRM, ACTION_CANCEL, ACTION_INTERACT, ACTION_ALT,
    ACTION_MENU, ACTION_EDITOR,
    ACTION_COUNT
} InputAction;

/* Physical inputs. Letters and digits are their ASCII codes ('W', '1'). */
typedef enum {
    CODE_NONE = 0, CODE_BACKSPACE = 8, CODE_TAB = 9, CODE_ENTER = 13,
    CODE_ESCAPE = 27, CODE_SPACE = 32,
    CODE_SHIFT = 128, CODE_CTRL, CODE_ALT, CODE_UP, CODE_DOWN, CODE_LEFT, CODE_RIGHT,
    CODE_F1, CODE_F2, CODE_F3, CODE_F4, CODE_F5, CODE_F6,
    CODE_F7, CODE_F8, CODE_F9, CODE_F10, CODE_F11, CODE_F12,
    CODE_COUNT = 256,

    MOUSE_LEFT = 256, MOUSE_RIGHT, MOUSE_MIDDLE,

    PAD_A = 272, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB, PAD_LT, PAD_RT,
    PAD_BACK, PAD_START, PAD_LS, PAD_RS, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,

    INPUT_CODE_COUNT
} InputCode;

#define BINDINGS_PER_ACTION 3

/* Older names, so existing code keeps working */
typedef InputAction InputKey;
#define BUTTON_UP           ACTION_FORWARD
#define BUTTON_DOWN         ACTION_BACK
#define BUTTON_LEFT         ACTION_LEFT
#define BUTTON_RIGHT        ACTION_RIGHT
#define BUTTON_A            ACTION_CONFIRM
#define BUTTON_B            ACTION_CANCEL
#define BUTTON_X            ACTION_INTERACT
#define BUTTON_Y            ACTION_ALT
#define BUTTON_LEFT_BUMPER  ACTION_DESCEND
#define BUTTON_RIGHT_BUMPER ACTION_ASCEND
#define BUTTON_START        ACTION_MENU
#define BUTTON_SELECT       ACTION_EDITOR

void input_init(void* platform_context);
void input_update(void);

bool input_get_button(InputAction action);     /* held */
bool input_button_down(InputAction action);    /* pressed this frame */
bool input_button_up(InputAction action);      /* released this frame */

/* Movement from keys and left stick, each -1 .. 1; y is forward */
void input_move(float* x, float* y);
/* Right stick, -1 .. 1; y is up */
void input_stick_look(float* x, float* y);
/* Pixels moved while mouse look is on */
void input_mouse_delta(float* x, float* y);
/* Hides and holds the cursor, for looking around */
void input_set_mouse_look(bool enabled);
/* True if a gamepad was used more recently than keyboard or mouse */
bool input_using_pad(void);

int32_t input_get_mouse_x(void);               /* framebuffer pixels */
int32_t input_get_mouse_y(void);
bool input_get_mouse_button(void);             /* left button */
bool input_mouse_button_down(void);
bool input_mouse_button_up(void);
bool input_get_right_mouse(void);

/* Text entry. While capturing, keyboard keys don't trigger actions. */
void     input_set_text_capture(bool enabled);
void     input_text_push(uint32_t codepoint);  /* called by the platform */
void     input_text_clear(void);               /* platform, before polling */
int      input_text_count(void);               /* characters this frame */
uint32_t input_text_at(int index);
/* True when first pressed, then repeating while held */
bool     input_key_pressed_backspace(void);
bool     input_key_pressed_enter(void);
bool     input_key_pressed_left(void);
bool     input_key_pressed_right(void);
bool     input_key_pressed_up(void);
bool     input_key_pressed_down(void);

/* For a controls menu */
void        input_bind(InputAction action, int slot, InputCode code);
InputCode   input_binding(InputAction action, int slot);
void        input_reset_bindings(void);
InputCode   input_pressed_code(void);          /* "press a key to bind" */
const char* input_code_name(InputCode code);
const char* input_action_name(InputAction action);
bool        input_save_bindings(const char* path);
bool        input_load_bindings(const char* path);

#endif