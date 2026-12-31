#ifndef VIEW_H
#define VIEW_H

/* The window size, and the box inside it that the UI is drawn in. */
typedef struct
{
    int win_w, win_h;
    int x, y, w, h;
} View;

extern View g_view;

/* Call once per frame with the window's client size. */
void view_update(int win_w, int win_h);

#endif