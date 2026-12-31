#include "render/view.h"
#include "render/render.h"

View g_view = { 960, 540, 0, 0, 960, 540 };

/* The UI keeps its shape. Outside its limits, the world shows around it. */
void view_update(int win_w, int win_h)
{
    if (win_w <= 0 || win_h <= 0) return;

    int w = win_w, h = win_h;

    if (win_w * FB_HEIGHT < win_h * FB_MIN_WIDTH)
        h = win_w * FB_HEIGHT / FB_MIN_WIDTH;
    else if (win_w * FB_HEIGHT > win_h * FB_MAX_WIDTH)
        w = win_h * FB_MAX_WIDTH / FB_HEIGHT;

    g_view = (View){ win_w, win_h, (win_w - w) / 2, (win_h - h) / 2, w, h };
}