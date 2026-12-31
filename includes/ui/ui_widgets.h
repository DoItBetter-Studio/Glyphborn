#ifndef UI_WIDGETS_H
#define UI_WIDGETS_H

#include "ui/ui_types.h"
#include <stdbool.h>
#include <stdint.h>

bool ui_button(int x, int y, int width, int height, const char* label, uint32_t text_color);
void ui_label(int x, int y, const char* text);
void ui_label_colored(int x, int y, const char* text, uint32_t color);
void ui_bar(int x, int y, int width, int height, float value);
void ui_dialogue_box(int x, int y, int width, int height, const char* text, const uint32_t* portrait);

float ui_scrollbar_vertical(int32_t x, int32_t y, int32_t width, int32_t height, float value, int32_t content_h, int32_t view_h);
float ui_scrollbar_horizontal(int32_t x, int32_t y, int32_t width, int32_t height, float value, int32_t content_w, int32_t view_w);
UIScrollValue ui_scrollbar_both(int32_t x, int32_t y, int32_t width, int32_t height, UIScrollValue value, int32_t content_w, int32_t content_h, int32_t view_w, int32_t view_h);

int32_t ui_begin_vertical_scroll(int32_t x, int32_t y, int32_t width, int32_t height, int32_t content_height, float* value);
int32_t ui_begin_horizontal_scroll(int32_t x, int32_t y, int32_t width, int32_t height, int32_t content_width, float* value);
UIScrollOffset ui_begin_scroll(int32_t x, int32_t y, int32_t width, int32_t height, int32_t content_width, int32_t content_height, UIScrollValue* value);
void ui_end_scroll(void);

float ui_slider_vertical(int32_t x, int32_t y, int32_t width, int32_t height, float value);
float ui_slider_horizontal(int32_t x, int32_t y, int32_t width, int32_t height, float value);

bool ui_item_slot(int x, int y, int size, const uint32_t* item_pixels, int item_width, int item_height);
bool ui_checkbox(int x, int y, int size, bool checked);

void ui_row_highlight(int x, int y, int width, int height);
void ui_panel(int x, int y, int width, int height);
void ui_window(int x, int y, int width, int height, const char* title);
void ui_tooltip(int x, int y, int width, int height, const char* text);
void ui_notification(int x, int y, int width, int height, const char* text);
void ui_cursor(int x, int y);

bool ui_text_field(int32_t x, int32_t y, int32_t width, int32_t height, char *buf, int cap);
void ui_text_area(int32_t x, int32_t y, int32_t width, int32_t height, char *buf, int cap);

void ui_draw_texture(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t *pixels);
void ui_draw_texture_scaled(int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sw, int32_t sh, const uint32_t *pixels);
void ui_draw_texture_scaled_opaque(int32_t dx, int32_t dy,int32_t dw, int32_t dh,int32_t sw, int32_t sh,const uint32_t *pixels);
#endif // !UI_WIDGETS_H