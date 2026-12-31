#ifdef _WIN32

#include "input/input_backend.h"
#include "render/render.h"
#include <windows.h>
#include <xinput.h>

static HWND  s_window;
static bool  s_captured;
static POINT s_anchor;

static const struct { int code, vk; } SPECIAL[] = {
    { CODE_BACKSPACE, VK_BACK }, { CODE_TAB, VK_TAB }, { CODE_ENTER, VK_RETURN },
    { CODE_ESCAPE, VK_ESCAPE }, { CODE_SPACE, VK_SPACE }, { CODE_SHIFT, VK_SHIFT },
    { CODE_CTRL, VK_CONTROL }, { CODE_ALT, VK_MENU }, { CODE_UP, VK_UP },
    { CODE_DOWN, VK_DOWN }, { CODE_LEFT, VK_LEFT }, { CODE_RIGHT, VK_RIGHT },
    { MOUSE_LEFT, VK_LBUTTON }, { MOUSE_RIGHT, VK_RBUTTON }, { MOUSE_MIDDLE, VK_MBUTTON },
};

static const struct { int code; WORD mask; } BUTTONS[] = {
    { PAD_A, XINPUT_GAMEPAD_A }, { PAD_B, XINPUT_GAMEPAD_B },
    { PAD_X, XINPUT_GAMEPAD_X }, { PAD_Y, XINPUT_GAMEPAD_Y },
    { PAD_LB, XINPUT_GAMEPAD_LEFT_SHOULDER }, { PAD_RB, XINPUT_GAMEPAD_RIGHT_SHOULDER },
    { PAD_BACK, XINPUT_GAMEPAD_BACK }, { PAD_START, XINPUT_GAMEPAD_START },
    { PAD_LS, XINPUT_GAMEPAD_LEFT_THUMB }, { PAD_RS, XINPUT_GAMEPAD_RIGHT_THUMB },
    { PAD_UP, XINPUT_GAMEPAD_DPAD_UP }, { PAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN },
    { PAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT }, { PAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT },
};

static bool down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

void input_backend_init(void* platform_context) { s_window = (HWND)platform_context; }

/* Cursor position mapped into the letterboxed framebuffer */
static void cursor_position(RawInput* raw)
{
    POINT p;
    RECT r;
    if (!GetCursorPos(&p) || !s_window || !GetClientRect(s_window, &r)) return;
    ScreenToClient(s_window, &p);
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    int vw = w, vh = h;
    if ((float)w / h > (float)FB_WIDTH / FB_HEIGHT) vw = h * FB_WIDTH / FB_HEIGHT;
    else                                            vh = w * FB_HEIGHT / FB_WIDTH;

    int x = (int)((float)(p.x - (w - vw) / 2) / vw * FB_WIDTH);
    int y = (int)((float)(p.y - (h - vh) / 2) / vh * FB_HEIGHT);
    raw->mouse_x = x < 0 ? 0 : x >= FB_WIDTH ? FB_WIDTH - 1 : x;
    raw->mouse_y = y < 0 ? 0 : y >= FB_HEIGHT ? FB_HEIGHT - 1 : y;
}

void input_backend_poll(RawInput* raw, bool capture)
{
    bool focused = GetForegroundWindow() == s_window;
    capture = capture && focused;

    if (capture && !s_captured) {
        GetCursorPos(&s_anchor);
        ShowCursor(FALSE);
    } else if (!capture && s_captured) {
        ShowCursor(TRUE);
    } else if (capture) {
        POINT now;
        GetCursorPos(&now);
        raw->mouse_dx = (float)(now.x - s_anchor.x);
        raw->mouse_dy = (float)(now.y - s_anchor.y);
        SetCursorPos(s_anchor.x, s_anchor.y);
    }
    s_captured = capture;
    if (!capture) cursor_position(raw);
    if (!focused) return;

    for (int c = 'A'; c <= 'Z'; c++) raw->down[c] = down(c);
    for (int c = '0'; c <= '9'; c++) raw->down[c] = down(c);
    for (int i = 0; i < 12; i++)     raw->down[CODE_F1 + i] = down(VK_F1 + i);
    for (size_t i = 0; i < sizeof(SPECIAL) / sizeof(SPECIAL[0]); i++)
        raw->down[SPECIAL[i].code] = down(SPECIAL[i].vk);

    XINPUT_STATE s;
    if (XInputGetState(0, &s) != ERROR_SUCCESS) return;
    const XINPUT_GAMEPAD* g = &s.Gamepad;
    for (size_t i = 0; i < sizeof(BUTTONS) / sizeof(BUTTONS[0]); i++)
        raw->down[BUTTONS[i].code] = (g->wButtons & BUTTONS[i].mask) != 0;
    raw->down[PAD_LT] = g->bLeftTrigger > 60;
    raw->down[PAD_RT] = g->bRightTrigger > 60;
    raw->lx = g->sThumbLX / 32767.0f;
    raw->ly = g->sThumbLY / 32767.0f;
    raw->rx = g->sThumbRX / 32767.0f;
    raw->ry = g->sThumbRY / 32767.0f;
}

#endif