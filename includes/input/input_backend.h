/* The only thing each platform implements: report what is physically down */
#ifndef INPUT_BACKEND_H
#define INPUT_BACKEND_H

#include "input/input.h"

typedef struct {
    bool  down[INPUT_CODE_COUNT];   /* keys, mouse and pad buttons */
    int   mouse_x, mouse_y;         /* framebuffer pixels */
    float mouse_dx, mouse_dy;       /* only while captured */
    float lx, ly, rx, ry;           /* sticks, up is positive */
} RawInput;

void input_backend_init(void* platform_context);
void input_backend_poll(RawInput* raw, bool capture_mouse);

#endif