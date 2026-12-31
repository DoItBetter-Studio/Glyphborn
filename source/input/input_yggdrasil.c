#ifdef __YGGDRASIL__

#include "input/input_backend.h"
#include <stddef.h>
#include <yggdrasil.h>

static const struct { int code; uint16_t mask; } BUTTONS[] = {
    { PAD_UP, YGG_BTN_UP }, { PAD_DOWN, YGG_BTN_DOWN },
    { PAD_LEFT, YGG_BTN_LEFT }, { PAD_RIGHT, YGG_BTN_RIGHT },
    { PAD_A, YGG_BTN_A }, { PAD_B, YGG_BTN_B }, { PAD_X, YGG_BTN_X }, { PAD_Y, YGG_BTN_Y },
    { PAD_LB, YGG_BTN_LEFT_BUMPER }, { PAD_RB, YGG_BTN_RIGHT_BUMPER },
    { PAD_START, YGG_BTN_START }, { PAD_BACK, YGG_BTN_SELECT },
};

void input_backend_init(void* platform_context) { (void)platform_context; }

void input_backend_poll(RawInput* raw, bool capture)
{
    (void)capture;
    ps2_update();
    uint16_t buttons = ps2_get_buttons();
    for (size_t i = 0; i < sizeof(BUTTONS) / sizeof(BUTTONS[0]); i++)
        raw->down[BUTTONS[i].code] = (buttons & BUTTONS[i].mask) != 0;
}

#endif