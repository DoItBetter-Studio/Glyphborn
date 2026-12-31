#if defined(__linux__) && !defined(__YGGDRASIL__)

#include "input/input_backend.h"
#include "render/render.h"
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/joystick.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    Display* display;
    Window   window;
    GC       gc;
} X11Context;

static Display* s_display;
static Window   s_window;
static Cursor   s_blank;
static int      s_pad = -1;
static float    s_axis[8] = { 0, 0, -1, 0, 0, -1, 0, 0 };   /* triggers rest at -1 */
static bool     s_button[16];
static bool     s_captured;
static int      s_anchor_x, s_anchor_y;

static const struct { int code; KeySym sym; } SPECIAL[] = {
    { CODE_BACKSPACE, XK_BackSpace }, { CODE_TAB, XK_Tab }, { CODE_ENTER, XK_Return },
    { CODE_ESCAPE, XK_Escape }, { CODE_SPACE, XK_space }, { CODE_SHIFT, XK_Shift_L },
    { CODE_CTRL, XK_Control_L }, { CODE_ALT, XK_Alt_L }, { CODE_UP, XK_Up },
    { CODE_DOWN, XK_Down }, { CODE_LEFT, XK_Left }, { CODE_RIGHT, XK_Right },
};

/* Button numbers as the xpad driver reports them */
static const int PAD_MAP[11] = { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB,
                                 PAD_BACK, PAD_START, CODE_NONE, PAD_LS, PAD_RS };

void input_backend_init(void* platform_context)
{
    if (platform_context) {
        X11Context* ctx = platform_context;
        s_display = ctx->display;
        s_window  = ctx->window;

        char empty = 0;
        XColor black = {0};
        Pixmap pixmap = XCreateBitmapFromData(s_display, s_window, &empty, 1, 1);
        s_blank = XCreatePixmapCursor(s_display, pixmap, pixmap, &black, &black, 0, 0);
        XFreePixmap(s_display, pixmap);
    }
    s_pad = open("/dev/input/js0", O_RDONLY | O_NONBLOCK);
    if (s_pad < 0) printf("No joystick: %s\n", strerror(errno));
}

static bool key(const char keys[32], KeySym sym)
{
    KeyCode code = XKeysymToKeycode(s_display, sym);
    return code && ((keys[code / 8] >> (code % 8)) & 1);
}

static void poll_desk(RawInput* raw, bool capture)
{
    char keys[32];
    XQueryKeymap(s_display, keys);
    for (int c = 'A'; c <= 'Z'; c++) raw->down[c] = key(keys, XK_a + (c - 'A'));
    for (int c = '0'; c <= '9'; c++) raw->down[c] = key(keys, XK_0 + (c - '0'));
    for (int i = 0; i < 12; i++)     raw->down[CODE_F1 + i] = key(keys, XK_F1 + i);
    for (size_t i = 0; i < sizeof(SPECIAL) / sizeof(SPECIAL[0]); i++)
        raw->down[SPECIAL[i].code] = key(keys, SPECIAL[i].sym);

    Window root, child;
    int rx, ry, x, y;
    unsigned int mask;
    XWindowAttributes wa;
    if (!XQueryPointer(s_display, s_window, &root, &child, &rx, &ry, &x, &y, &mask) ||
        !XGetWindowAttributes(s_display, s_window, &wa))
        return;
    raw->down[MOUSE_LEFT]   = (mask & Button1Mask) != 0;
    raw->down[MOUSE_MIDDLE] = (mask & Button2Mask) != 0;
    raw->down[MOUSE_RIGHT]  = (mask & Button3Mask) != 0;

    if (capture && !s_captured) {
        s_anchor_x = x;
        s_anchor_y = y;
        XDefineCursor(s_display, s_window, s_blank);
    } else if (!capture && s_captured) {
        XUndefineCursor(s_display, s_window);
    } else if (capture) {
        raw->mouse_dx = (float)(x - s_anchor_x);
        raw->mouse_dy = (float)(y - s_anchor_y);
        XWarpPointer(s_display, None, s_window, 0, 0, 0, 0, s_anchor_x, s_anchor_y);
    }
    s_captured = capture;
    if (capture || wa.width <= 0 || wa.height <= 0) return;

    int vw = wa.width, vh = wa.height;
    if ((float)vw / vh > (float)FB_WIDTH / FB_HEIGHT) vw = vh * FB_WIDTH / FB_HEIGHT;
    else                                              vh = vw * FB_HEIGHT / FB_WIDTH;
    int mx = (int)((float)(x - (wa.width - vw) / 2) / vw * FB_WIDTH);
    int my = (int)((float)(y - (wa.height - vh) / 2) / vh * FB_HEIGHT);
    raw->mouse_x = mx < 0 ? 0 : mx >= FB_WIDTH ? FB_WIDTH - 1 : mx;
    raw->mouse_y = my < 0 ? 0 : my >= FB_HEIGHT ? FB_HEIGHT - 1 : my;
}

void input_backend_poll(RawInput* raw, bool capture)
{
    if (s_display && s_window) poll_desk(raw, capture);
    if (s_pad < 0) return;

    struct js_event e;
    while (read(s_pad, &e, sizeof(e)) == sizeof(e)) {
        int type = e.type & ~JS_EVENT_INIT;
        if (type == JS_EVENT_AXIS && e.number < 8)    s_axis[e.number] = e.value / 32767.0f;
        if (type == JS_EVENT_BUTTON && e.number < 16) s_button[e.number] = e.value != 0;
    }
    for (int i = 0; i < 11; i++)
        if (PAD_MAP[i] != CODE_NONE) raw->down[PAD_MAP[i]] = s_button[i];
    raw->lx = s_axis[0];
    raw->ly = -s_axis[1];
    raw->rx = s_axis[3];
    raw->ry = -s_axis[4];
    raw->down[PAD_LT]    = s_axis[2] > -0.5f;
    raw->down[PAD_RT]    = s_axis[5] > -0.5f;
    raw->down[PAD_LEFT]  = s_axis[6] < -0.5f;
    raw->down[PAD_RIGHT] = s_axis[6] > 0.5f;
    raw->down[PAD_UP]    = s_axis[7] < -0.5f;
    raw->down[PAD_DOWN]  = s_axis[7] > 0.5f;
}

#endif