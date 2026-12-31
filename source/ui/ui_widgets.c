#include "ui/ui_widgets.h"
#include "ui/ui_core.h"
#include "ui/ui_render.h"
#include "ui/ui_skin.h"
#include "render/render.h"
#include "input/input.h"
#include <string.h>

bool ui_button(int32_t x, int32_t y, int32_t width, int32_t height, const char* label, uint32_t text_color)
{
    int32_t id = ui_gen_id();
    bool inside = (g_ui.mouse_x >= x && g_ui.mouse_x < x + width &&
                   g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

    if (inside) g_ui.hot_item = id;

    if (inside && g_ui.mouse_down && g_ui.active_item == 0)
    {
        g_ui.active_item = id;
        g_ui.nav_mode = false;
    }

    bool focused = (g_ui.nav_mode && g_ui.focused_id == id);
    if ((inside && g_ui.mouse_down && g_ui.active_item == 0) || (focused && g_ui.nav_activate))
    {
        g_ui.active_item = id;
    }

    bool clicked = false;
    if ((!g_ui.mouse_down && g_ui.active_item == id && inside) || (focused && g_ui.nav_activate))
    {
        clicked = true;
    }

    int32_t label_w = ui_text_width(label);
    int32_t label_h = ui_text_height(label, width - 32);

    int32_t text_x = x + (width - label_w) / 2;
    int32_t text_y = y + (height - label_h) / 2;

    const UISkin* skin = ui_get_skin();
    const Element* slot_elem = &skin->button;
    if (g_ui.active_item == id && skin->button_active.pixels) slot_elem = &skin->button_active;
    else if ((g_ui.hot_item == id || focused) && skin->button_hot.pixels) slot_elem = &skin->button_hot;

    if (slot_elem->pixels)
    {
        ui_draw_nineslice(x, y, width, height, slot_elem->pixels, slot_elem->width, slot_elem->height, 16, 16, 16, 16);
        ui_draw_text_colored(text_x, text_y, label, text_color);
    }

    return clicked;
}

void ui_label(int32_t x, int32_t y, const char* text)
{
    ui_draw_text_colored(x, y, text, UI_COLOR_BLACK);
}

void ui_label_colored(int32_t x, int32_t y, const char* text, uint32_t color)
{
    ui_draw_text_colored(x, y, text, color);
}

void ui_bar(int32_t x, int32_t y, int32_t width, int32_t height, float value)
{
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;

    const UISkin* skin = ui_get_skin();
    if (skin->bar_track.pixels)
        ui_draw_nineslice(x, y, width, height, skin->bar_track.pixels, skin->bar_track.width, skin->bar_track.height, 4, 4, 4, 4);
    
    int32_t fill_width = (int32_t)(width * value);
    if (fill_width > 0 && skin->bar_fill.pixels)
        ui_draw_nineslice(x, y, fill_width, height, skin->bar_fill.pixels, skin->bar_fill.width, skin->bar_fill.height, 4, 4, 4, 4);
}

void ui_dialogue_box(int32_t x, int32_t y, int32_t width, int32_t height, const char* text, const uint32_t* portrait)
{
    const UISkin* skin = ui_get_skin();
    if (skin->dialogue_box.pixels)
        ui_draw_nineslice(x, y, width, height, skin->dialogue_box.pixels, skin->dialogue_box.width, skin->dialogue_box.height, 16, 16, 16, 16);

    int32_t text_x = x + 8;
    int32_t text_y = y + 8;
    int32_t text_w = width - 16;

    if (portrait && skin->portrait_frame.pixels)
    {
        int32_t portrait_outer = height - 16;
        int32_t border = 8;
        int32_t portrait_inner = portrait_outer - border * 2;

        ui_draw_nineslice(x + 8, y + 8, portrait_outer, portrait_outer, skin->portrait_frame.pixels, skin->portrait_frame.width, skin->portrait_frame.height, border, border, border, border);

        int32_t dst_x = x + 8 + border;
        int32_t dst_y = y + 8 + border;

        for (int32_t py = 0; py < portrait_inner && (dst_y + py) < FB_HEIGHT; py++)
        {
            for (int32_t px = 0; px < portrait_inner && (dst_x + px) < FB_WIDTH; px++)
            {
                uint32_t pixel = portrait[py * portrait_inner + px];
                if ((pixel >> 24) == 0) continue;
                framebuffer_ui[(dst_y + py) * FB_WIDTH + (dst_x + px)] = pixel;
            }
        }
        text_x = x + portrait_outer + 16;
        text_w = width - portrait_outer - 24;
    }

    if (text)
        ui_draw_text_wrapped(text_x, text_y, text_w, text, 0xFF000000);
}

float ui_scrollbar_vertical(int32_t x, int32_t y, int32_t width, int32_t height, float value, int32_t content_h, int32_t view_h)
{
	if (value < 0.0f) value = 0.0f;
	if (value > 1.0f) value = 1.0f;

	/* Nothing to scroll — hide track + thumb, force value to 0 */
	if (content_h <= view_h || height <= 0) {
		return 0.0f;
	}

	int32_t id = ui_gen_id();
	const UISkin *skin = ui_get_skin();

	if (skin->scrollbar_track.pixels)
		ui_draw_nineslice(x, y, width, height,
		                  skin->scrollbar_track.pixels,
		                  skin->scrollbar_track.width,
		                  skin->scrollbar_track.height, 4, 4, 4, 4);

	/* Thumb proportional to visible fraction */
	int32_t thumb_h = (int32_t)((int64_t)height * view_h / content_h);
	if (thumb_h < 16) thumb_h = 16;
	if (thumb_h > height) thumb_h = height;

	int32_t thumb_travel = height - thumb_h;
	int32_t thumb_y = y + (int32_t)(thumb_travel * value);

	bool inside_thumb =
		(g_ui.mouse_x >= x && g_ui.mouse_x < x + width &&
		 g_ui.mouse_y >= thumb_y && g_ui.mouse_y < thumb_y + thumb_h);
	bool inside_track =
		(g_ui.mouse_x >= x && g_ui.mouse_x < x + width &&
		 g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

	if (inside_thumb) g_ui.hot_item = id;
	if (inside_thumb && g_ui.mouse_down && g_ui.active_item == 0)
		g_ui.active_item = id;

	if (g_ui.active_item == id && g_ui.mouse_down) {
		int32_t relative_y = g_ui.mouse_y - y - thumb_h / 2;
		if (relative_y < 0) relative_y = 0;
		if (relative_y > thumb_travel) relative_y = thumb_travel;
		value = (thumb_travel > 0) ? (float)relative_y / (float)thumb_travel : 0.0f;
		thumb_y = y + (int32_t)(thumb_travel * value);
	}

	if (inside_track && !inside_thumb && g_ui.mouse_down && g_ui.active_item == 0) {
		int32_t relative_y = g_ui.mouse_y - y - thumb_h / 2;
		if (relative_y < 0) relative_y = 0;
		if (relative_y > thumb_travel) relative_y = thumb_travel;
		value = (thumb_travel > 0) ? (float)relative_y / (float)thumb_travel : 0.0f;
		thumb_y = y + (int32_t)(thumb_travel * value);
		g_ui.active_item = id;
	}

	const Element *thumb_elem = &skin->scrollbar_thumb;
	if (g_ui.active_item == id && skin->scrollbar_thumb_hot.pixels)
		thumb_elem = &skin->scrollbar_thumb_hot;
	else if (g_ui.hot_item == id && skin->scrollbar_thumb_hot.pixels)
		thumb_elem = &skin->scrollbar_thumb_hot;

	ui_set_clip(x, y, width, height);
	if (thumb_elem->pixels)
		ui_draw_nineslice(x + 3, thumb_y + 3, width - 6, thumb_h - 6,
		                  thumb_elem->pixels, thumb_elem->width, thumb_elem->height,
		                  4, 4, 4, 4);
	ui_reset_clip();

	return value;
}

float ui_scrollbar_horizontal(int32_t x, int32_t y, int32_t width, int32_t height, float value, int32_t content_w, int32_t view_w)
{
	if (value < 0.0f) value = 0.0f;
	if (value > 1.0f) value = 1.0f;

	if (content_w <= view_w || width <= 0)
		return 0.0f;

	int32_t id = ui_gen_id();
	const UISkin *skin = ui_get_skin();

	if (skin->scrollbar_track.pixels)
		ui_draw_nineslice(x, y, width, height,
		                  skin->scrollbar_track.pixels,
		                  skin->scrollbar_track.width,
		                  skin->scrollbar_track.height, 4, 4, 4, 4);

	int32_t thumb_w = (int32_t)((int64_t)width * view_w / content_w);
	if (thumb_w < 16) thumb_w = 16;
	if (thumb_w > width) thumb_w = width;

	int32_t thumb_travel = width - thumb_w;
	int32_t thumb_x = x + (int32_t)(thumb_travel * value);

	bool inside_thumb =
		(g_ui.mouse_x >= thumb_x && g_ui.mouse_x < thumb_x + thumb_w &&
		 g_ui.mouse_y >= y && g_ui.mouse_y < y + height);
	bool inside_track =
		(g_ui.mouse_x >= x && g_ui.mouse_x < x + width &&
		 g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

	if (inside_thumb) g_ui.hot_item = id;
	if (inside_thumb && g_ui.mouse_down && g_ui.active_item == 0)
		g_ui.active_item = id;

	if (g_ui.active_item == id && g_ui.mouse_down) {
		int32_t relative_x = g_ui.mouse_x - x - thumb_w / 2;
		if (relative_x < 0) relative_x = 0;
		if (relative_x > thumb_travel) relative_x = thumb_travel;
		value = (thumb_travel > 0) ? (float)relative_x / (float)thumb_travel : 0.0f;
		thumb_x = x + (int32_t)(thumb_travel * value);
	}

	if (inside_track && !inside_thumb && g_ui.mouse_down && g_ui.active_item == 0) {
		int32_t relative_x = g_ui.mouse_x - x - thumb_w / 2;
		if (relative_x < 0) relative_x = 0;
		if (relative_x > thumb_travel) relative_x = thumb_travel;
		value = (thumb_travel > 0) ? (float)relative_x / (float)thumb_travel : 0.0f;
		thumb_x = x + (int32_t)(thumb_travel * value);
		g_ui.active_item = id;
	}

	const Element *thumb_elem = &skin->scrollbar_thumb;
	if (g_ui.active_item == id && skin->scrollbar_thumb_hot.pixels)
		thumb_elem = &skin->scrollbar_thumb_hot;
	else if (g_ui.hot_item == id && skin->scrollbar_thumb_hot.pixels)
		thumb_elem = &skin->scrollbar_thumb_hot;

	ui_set_clip(x, y, width, height);
	if (thumb_elem->pixels)
		ui_draw_nineslice(thumb_x + 3, y + 3, thumb_w - 6, height - 6,
		                  thumb_elem->pixels, thumb_elem->width, thumb_elem->height,
		                  4, 4, 4, 4);
	ui_reset_clip();

	return value;
}

UIScrollValue ui_scrollbar_both(int32_t x, int32_t y, int32_t width, int32_t height, UIScrollValue value, int32_t content_w, int32_t content_h, int32_t view_w, int32_t view_h)
{
	bool need_v = content_h > view_h;
	bool need_h = content_w > view_w;

	int32_t vbar_w = need_v ? 12 : 0;
	int32_t hbar_h = need_h ? 12 : 0;

	if (need_v)
		value.y = ui_scrollbar_vertical(x + width - vbar_w, y, vbar_w, height - hbar_h,
		                                value.y, content_h, view_h);
	else
		value.y = 0.0f;

	if (need_h)
		value.x = ui_scrollbar_horizontal(x, y + height - hbar_h, width - vbar_w, hbar_h,
		                                  value.x, content_w, view_w);
	else
		value.x = 0.0f;

	/* corner only when both bars show */
	if (need_v && need_h) {
		const UISkin *skin = ui_get_skin();
		if (skin->scrollbar_track.pixels)
			ui_draw_nineslice(x + width - vbar_w, y + height - hbar_h, vbar_w, hbar_h,
			                  skin->scrollbar_track.pixels,
			                  skin->scrollbar_track.width,
			                  skin->scrollbar_track.height, 4, 4, 4, 4);
	}

	return value;
}

int32_t ui_begin_vertical_scroll(int32_t x, int32_t y, int32_t width, int32_t height, int32_t content_height, float *value)
{
	int32_t max_scroll_pixels = content_height - height;
	if (max_scroll_pixels < 0)
		max_scroll_pixels = 0;

	if (value) {
		*value = ui_scrollbar_vertical(x + width + 4, y, 16, height,
		                               *value, content_height, height);
	}

	ui_set_clip(x, y, width, height);
	return value ? (int32_t)(*value * max_scroll_pixels) : 0;
}

int32_t ui_begin_horizontal_scroll(int32_t x, int32_t y, int32_t width, int32_t height, int32_t content_width, float *value)
{
	int32_t max_scroll_pixels = content_width - width;
	if (max_scroll_pixels < 0)
		max_scroll_pixels = 0;

	if (value) {
		*value = ui_scrollbar_horizontal(x, y + height + 4, width, 16,
		                                 *value, content_width, width);
	}

	ui_set_clip(x, y, width, height);
	return value ? (int32_t)(*value * max_scroll_pixels) : 0;
}

UIScrollOffset ui_begin_scroll(int32_t x, int32_t y, int32_t width, int32_t height, int32_t content_width, int32_t content_height, UIScrollValue *value)
{
	UIScrollOffset offset = {0, 0};
	if (!value)
		return offset;

	int32_t max_scroll_x = content_width - width;
	int32_t max_scroll_y = content_height - height;
	if (max_scroll_x < 0) max_scroll_x = 0;
	if (max_scroll_y < 0) max_scroll_y = 0;

	value->x = ui_scrollbar_horizontal(x, y + height + 4, width, 16,
	                                   value->x, content_width, width);
	value->y = ui_scrollbar_vertical(x + width + 4, y, 16, height,
	                                 value->y, content_height, height);

	offset.x = (int32_t)(value->x * max_scroll_x);
	offset.y = (int32_t)(value->y * max_scroll_y);

	ui_set_clip(x, y, width, height);
	return offset;
}

float ui_slider_vertical(int32_t x, int32_t y, int32_t width, int32_t height, float value)
{
	int32_t id = ui_gen_id();
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;

    const UISkin* skin = ui_get_skin();
    if (skin->scrollbar_track.pixels)
        ui_draw_nineslice(x, y, width, height, skin->scrollbar_track.pixels, skin->scrollbar_track.width, skin->scrollbar_track.height, 4, 4, 4, 4);

    int32_t thumb_h = height / 4;
    if (thumb_h < 16) thumb_h = 16;

    int32_t thumb_travel = height - thumb_h;
    int32_t thumb_y = y + (int32_t)(thumb_travel * value);

    bool inside_thumb = (g_ui.mouse_x >= x && g_ui.mouse_x < x + width && g_ui.mouse_y >= thumb_y && g_ui.mouse_y < thumb_y + thumb_h);
    bool inside_track = (g_ui.mouse_x >= x && g_ui.mouse_x < x + width && g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

    if (inside_thumb) g_ui.hot_item = id;
    if (inside_thumb && g_ui.mouse_down && g_ui.active_item == 0) g_ui.active_item = id;

    if (g_ui.active_item == id && g_ui.mouse_down)
    {
        int32_t relative_y = g_ui.mouse_y - y - thumb_h / 2;
        if (relative_y < 0) relative_y = 0;
        if (relative_y > thumb_travel) relative_y = thumb_travel;
        value = (thumb_travel > 0) ? (float)relative_y / (float)thumb_travel : 0.0f;
        thumb_y = y + (int32_t)(thumb_travel * value);
    }

    if (inside_track && !inside_thumb && g_ui.mouse_down && g_ui.active_item == 0)
    {
        int32_t relative_y = g_ui.mouse_y - y - thumb_h / 2;
        if (relative_y < 0) relative_y = 0;
        if (relative_y > thumb_travel) relative_y = thumb_travel;
        value = (thumb_travel > 0) ? (float)relative_y / (float)thumb_travel : 0.0f;
        thumb_y = y + (int32_t)(thumb_travel * value);
        g_ui.active_item = id;
    }

    const Element* thumb_elem = &skin->scrollbar_thumb;
    if (g_ui.active_item == id && skin->scrollbar_thumb_hot.pixels) thumb_elem = &skin->scrollbar_thumb_hot;
    else if (g_ui.hot_item == id && skin->scrollbar_thumb_hot.pixels) thumb_elem = &skin->scrollbar_thumb_hot;

    ui_set_clip(x, y, width, height);
    if (thumb_elem->pixels)
        ui_draw_nineslice(x + 3, thumb_y + 3, width - 6, thumb_h - 6, thumb_elem->pixels, thumb_elem->width, thumb_elem->height, 4, 4, 4, 4);
    ui_reset_clip();

    return value;
}

float ui_slider_horizontal(int32_t x, int32_t y, int32_t width, int32_t height, float value)
{
	int32_t id = ui_gen_id();
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;

    const UISkin* skin = ui_get_skin();
    if (skin->scrollbar_track.pixels)
        ui_draw_nineslice(x, y, width, height, skin->scrollbar_track.pixels, skin->scrollbar_track.width, skin->scrollbar_track.height, 4, 4, 4, 4);

    int32_t thumb_w = width / 4;
    if (thumb_w < 16) thumb_w = 16;

    int32_t thumb_travel = width - thumb_w;
    int32_t thumb_x = x + (int32_t)(thumb_travel * value);

    bool inside_thumb = (g_ui.mouse_x >= thumb_x && g_ui.mouse_x < thumb_x + thumb_w && g_ui.mouse_y >= y && g_ui.mouse_y < y + height);
    bool inside_track = (g_ui.mouse_x >= x && g_ui.mouse_x < x + width && g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

    if (inside_thumb) g_ui.hot_item = id;
    if (inside_thumb && g_ui.mouse_down && g_ui.active_item == 0) g_ui.active_item = id;

    if (g_ui.active_item == id && g_ui.mouse_down)
    {
        int32_t relative_x = g_ui.mouse_x - x - thumb_w / 2;
        if (relative_x < 0) relative_x = 0;
        if (relative_x > thumb_travel) relative_x = thumb_travel;
        value = (thumb_travel > 0) ? (float)relative_x / (float)thumb_travel : 0.0f;
        thumb_x = x + (int32_t)(thumb_travel * value);
    }

    if (inside_track && !inside_thumb && g_ui.mouse_down && g_ui.active_item == 0)
    {
        int32_t relative_x = g_ui.mouse_x - x - thumb_w / 2;
        if (relative_x < 0) relative_x = 0;
        if (relative_x > thumb_travel) relative_x = thumb_travel;
        value = (thumb_travel > 0) ? (float)relative_x / (float)thumb_travel : 0.0f;
        thumb_x = x + (int32_t)(thumb_travel * value);
        g_ui.active_item = id;
    }

    const Element* thumb_elem = &skin->scrollbar_thumb;
    if (g_ui.active_item == id && skin->scrollbar_thumb_hot.pixels) thumb_elem = &skin->scrollbar_thumb_hot;
    else if (g_ui.hot_item == id && skin->scrollbar_thumb_hot.pixels) thumb_elem = &skin->scrollbar_thumb_hot;

    ui_set_clip(x, y, width, height);
    if (thumb_elem->pixels)
        ui_draw_nineslice(thumb_x + 3, y + 3, thumb_w - 6, height - 6, thumb_elem->pixels, thumb_elem->width, thumb_elem->height, 4, 4, 4, 4);
    ui_reset_clip();

    return value;
}

void ui_end_scroll(void)
{
    ui_reset_clip();
}

bool ui_item_slot(int32_t x, int32_t y, int32_t size, const uint32_t* item_pixels, int32_t item_width, int32_t item_height)
{
    int32_t id = ui_gen_id();
    bool inside = (g_ui.mouse_x >= x && g_ui.mouse_x < x + size && g_ui.mouse_y >= y && g_ui.mouse_y < y + size);

    if (inside) g_ui.hot_item = id;
    if (inside && g_ui.mouse_down && g_ui.active_item == 0)
    {
        g_ui.active_item = id;
        g_ui.nav_mode = false;
    }

    bool focused = (g_ui.nav_mode && g_ui.focused_id == id);
    if ((inside && g_ui.mouse_down && g_ui.active_item == 0) || (focused && g_ui.nav_activate))
        g_ui.active_item = id;

    bool clicked = false;
    if ((!g_ui.mouse_down && g_ui.active_item == id && inside) || (focused && g_ui.nav_activate))
        clicked = true;

    const UISkin* skin = ui_get_skin();
    const Element* slot_elem = &skin->item_slot;
    if (g_ui.active_item == id && skin->item_slot_active.pixels) slot_elem = &skin->item_slot_active;
    else if ((g_ui.hot_item == id || focused) && skin->item_slot_hot.pixels) slot_elem = &skin->item_slot_hot;

    if (slot_elem->pixels)
        ui_draw_nineslice(x, y, size, size, slot_elem->pixels, slot_elem->width, slot_elem->height, 8, 8, 8, 8);

    if (item_pixels)
    {
        int32_t padding = 4;
        int32_t inner = size - padding * 2;
        int32_t dst_x = x + padding;
        int32_t dst_y = y + padding;

        int32_t clip_x2 = g_ui.clip_x + g_ui.clip_w;
        int32_t clip_y2 = g_ui.clip_y + g_ui.clip_h;

        for (int32_t py = 0; py < inner && (dst_y + py) < FB_HEIGHT; py++)
        {
            if ((dst_y + py) < g_ui.clip_y || (dst_y + py) >= clip_y2) continue;

            for (int32_t px = 0; px < inner && (dst_x + px) < FB_WIDTH; px++)
            {
                if ((dst_x + px) < g_ui.clip_x || (dst_x + px) >= clip_x2) continue;

                int32_t src_x = px * item_width / inner;
                int32_t src_y = py * item_height / inner;

                uint32_t pixel = item_pixels[src_y * item_width + src_x];
                if ((pixel >> 24) == 0) continue;

                framebuffer_ui[(dst_y + py) * FB_WIDTH + (dst_x + px)] = pixel;
            }
        }
    }
    return clicked;
}

bool ui_checkbox(int32_t x, int32_t y, int32_t size, bool checked)
{
    int32_t id = ui_gen_id();
    bool inside = (g_ui.mouse_x >= x && g_ui.mouse_x < x + size && g_ui.mouse_y >= y && g_ui.mouse_y < y + size);

    if (inside) g_ui.hot_item = id;
    if (inside && g_ui.mouse_down && g_ui.active_item == 0)
    {
        g_ui.active_item = id;
        g_ui.nav_mode = false;
    }

    bool focused = (g_ui.nav_mode && g_ui.focused_id == id);
    if ((inside && g_ui.mouse_down && g_ui.active_item == 0) || (focused && g_ui.nav_activate))
        g_ui.active_item = id;

    if ((!g_ui.mouse_down && g_ui.active_item == id && inside) || (focused && g_ui.nav_activate))
        checked = !checked;

    const UISkin* skin = ui_get_skin();
    const Element* elem = checked ? &skin->checkbox_checked : &skin->checkbox;

    if (!elem->pixels)
        elem = checked ? &skin->checkbox : &skin->checkbox_checked;

    if (elem->pixels)
        ui_draw_nineslice(x, y, size, size, elem->pixels, elem->width, elem->height, 4, 4, 4, 4);

    return checked;
}

void ui_row_highlight(int32_t x, int32_t y, int32_t width, int32_t height)
{
    const UISkin* skin = ui_get_skin();
    if (skin->row_highlight.pixels)
        ui_draw_nineslice(x, y, width, height, skin->row_highlight.pixels, skin->row_highlight.width, skin->row_highlight.height, 4, 4, 4, 4);
}

void ui_panel(int32_t x, int32_t y, int32_t width, int32_t height)
{
    const UISkin* skin = ui_get_skin();
    if (skin->panel.pixels)
        ui_draw_nineslice(x, y, width, height, skin->panel.pixels, skin->panel.width, skin->panel.height, 16, 16, 16, 16);
}

void ui_window(int32_t x, int32_t y, int32_t width, int32_t height, const char* title)
{
    const UISkin* skin = ui_get_skin();
    if (skin->window.pixels)
        ui_draw_nineslice(x, y, width, height, skin->window.pixels, skin->window.width, skin->window.height, 16, 16, 16, 16);

    if (title)
    {
        int32_t title_w = ui_text_width(title);
        int32_t title_x = x + (width - title_w) / 2;
        ui_draw_text_colored(title_x, y + 4, title, UI_COLOR_BLACK);
    }
}

void ui_tooltip(int32_t x, int32_t y, int32_t width, int32_t height, const char* text)
{
    const UISkin* skin = ui_get_skin();
    if (skin->tooltip.pixels)
        ui_draw_nineslice(x, y, width, height, skin->tooltip.pixels, skin->tooltip.width, skin->tooltip.height, 8, 8, 8, 8);

    if (text)
        ui_draw_text_wrapped(x + 6, y + 6, width - 12, text, UI_COLOR_BLACK);
}

void ui_notification(int32_t x, int32_t y, int32_t width, int32_t height, const char* text)
{
    const UISkin* skin = ui_get_skin();
    if (skin->notification.pixels)
        ui_draw_nineslice(x, y, width, height, skin->notification.pixels, skin->notification.width, skin->notification.height, 8, 8, 8, 8);

    if (text)
    {
        int32_t text_w = ui_text_width(text);
        int32_t text_x = x + (width - text_w) / 2;
        int32_t text_y = y + (height - ui_text_height(text, width)) / 2;
        ui_draw_text_colored(text_x, text_y, text, UI_COLOR_BLACK);
    }
}

void ui_cursor(int32_t x, int32_t y)
{
    const UISkin* skin = ui_get_skin();
    if (skin->cursor.pixels)
        ui_draw_nineslice(x, y, skin->cursor.width, skin->cursor.height, skin->cursor.pixels, skin->cursor.width, skin->cursor.height, 0, 0, 0, 0);
}

static void text_insert_ascii(char *buf, int cap, int *caret, char ch)
{
	int len = (int)strlen(buf);
	if (*caret < 0) *caret = 0;
	if (*caret > len) *caret = len;
	if (len + 1 >= cap) return;
	memmove(buf + *caret + 1, buf + *caret, (size_t)(len - *caret) + 1);
	buf[(*caret)++] = ch;
}

static void text_backspace(char *buf, int *caret)
{
	int len = (int)strlen(buf);
	if (*caret <= 0) return;
	memmove(buf + *caret - 1, buf + *caret, (size_t)(len - *caret) + 1);
	(*caret)--;
}

static int line_beg_at(const char *buf, int pos)
{
    while (pos > 0 && buf[pos - 1] != '\n') pos--;
    return pos;
}

static int line_end_at(const char *buf, int pos)
{
    int len = (int)strlen(buf);
    while (pos < len && buf[pos] != '\n') pos++;
    return pos;
}

/* call from text_apply when focused; works for single- and multiline */
static void text_move_vertical(char *buf, int *caret, int dir /* -1 up, +1 down */)
{
    int len = (int)strlen(buf);
    if (*caret < 0) *caret = 0;
    if (*caret > len) *caret = len;

    int beg = line_beg_at(buf, *caret);
    int end = line_end_at(buf, *caret);
    int col = *caret - beg;

    if (dir < 0) {
        if (beg == 0) { *caret = 0; return; }
        int prev_end = beg - 1;           /* index of \n */
        int prev_beg = line_beg_at(buf, prev_end);
        int prev_len = prev_end - prev_beg;
        *caret = prev_beg + (col < prev_len ? col : prev_len);
    } else {
        if (end >= len) { *caret = len; return; }
        int next_beg = end + 1;
        int next_end = line_end_at(buf, next_beg);
        int next_len = next_end - next_beg;
        *caret = next_beg + (col < next_len ? col : next_len);
    }
}

static int s_caret_blink_restart = 0;

static bool caret_visible(void)
{
    int age = g_ui.frame - s_caret_blink_restart;
    if (age < 0) age = 0;
    /* solid for ~1s after activity, then blink */
    if (age < 60) return true;
    return (((age - 60) / 32) % 2) == 0;
}

static void caret_bump(void)
{
	s_caret_blink_restart = g_ui.frame;
}

static void text_apply(char *buf, int cap, int *caret, bool multiline, bool *submitted)
{
	int before = *caret;
	int len0 = (int)strlen(buf);
	if (submitted) *submitted = false;

	for (int i = 0; i < input_text_count(); i++)
	{
		uint32_t cp = input_text_at(i);
		if (cp >= 32 && cp < 127)
			text_insert_ascii(buf, cap, caret, (char)cp);
	}
	if (input_key_pressed_backspace())
        text_backspace(buf, caret);
    if (input_key_pressed_left() && *caret > 0)
        (*caret)--;
    
	if (input_key_pressed_right() && *caret < (int)strlen(buf))
        (*caret)++;
	
	if (input_key_pressed_up())
    	text_move_vertical(buf, caret, -1);
	if (input_key_pressed_down())
    	text_move_vertical(buf, caret, +1);
    if (input_key_pressed_enter()) {
        if (multiline)
            text_insert_ascii(buf, cap, caret, '\n');
        else if (submitted)
            *submitted = true;
	}

	if (*caret != before || (int)strlen(buf) != len0)
		caret_bump();
}

static void text_draw_caret(int32_t x, int32_t y, const char *buf, int caret, int line_height)
{
	int cx = x;
	int cy = y;
	for (int i = 0; i < caret && buf[i]; i++) {
		if (buf[i] == '\n') {
			cx = x;
			cy += line_height;
		} else {
			char ch[2] = { buf[i], '\0' };
			cx += ui_text_width(ch); /* or advance by glyph metrics */
		}
	}
	ui_draw_text_colored(cx, cy, "|", 0xFF888888);
}

bool ui_text_field(int32_t x, int32_t y, int32_t width, int32_t height, char *buf, int cap)
{
    int32_t id = ui_gen_id();
    static int s_caret = 0;
    static int32_t s_caret_for = 0;
    static int s_scroll_x;
    static int32_t s_scroll_for;

    const int pad = 6;
    const int lh  = 16;
    const uint32_t color = 0xFF888888;

    bool inside = (g_ui.mouse_x >= x && g_ui.mouse_x < x + width &&
                   g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

    if (inside) g_ui.hot_item = id;

    if (inside && g_ui.mouse_down && g_ui.active_item == 0) {
	    g_ui.active_item = id;
	    g_ui.nav_mode = false;
	    g_ui.text_focus_id = id;
	    s_caret_for = id;
	    caret_bump();

	    int local_x = g_ui.mouse_x - (x + pad) + s_scroll_x;
	    if (local_x < 0) local_x = 0;
	    /* walk glyphs until width exceeds local_x */
	    int cx = 0, best = 0;
	    for (int i = 0; buf[i]; i++) {
	        char ch[2] = { buf[i], 0 };
	        int w = ui_text_width(ch);
	        if (cx + w / 2 >= local_x) break;
	        cx += w;
	        best = i + 1;
	    }
	    s_caret = best;
	}

    if (g_ui.text_focus_id == id && s_caret_for != id) {
        s_caret = (int)strlen(buf);
        s_caret_for = id;
		caret_bump();
    }

    bool submitted = false;
    if (g_ui.text_focus_id == id)
        text_apply(buf, cap, &s_caret, false, &submitted);

    int cx = 0;
    for (int i = 0; i < s_caret && buf[i]; i++) {
        char ch[2] = { buf[i], 0 };
        cx += ui_text_width(ch);
    }

    int view_w = width - 2 * pad;
    if (s_scroll_for != id) { s_scroll_x = 0; s_scroll_for = id; }
    if (cx - s_scroll_x < 0)         s_scroll_x = cx;
    if (cx - s_scroll_x > view_w - 2) s_scroll_x = cx - (view_w - 2);
    if (s_scroll_x < 0) s_scroll_x = 0;

    const UISkin *skin = ui_get_skin();
    if (skin->textbox.pixels)
        ui_draw_nineslice(x, y, width, height, skin->textbox.pixels,
                          skin->textbox.width, skin->textbox.height, 8, 8, 8, 8);

    int tx = x + pad - s_scroll_x;
    int ty = y + pad;
    ui_set_clip(x + 2, y + 2, width - 4, height - 4);
    ui_draw_text_colored(tx, ty, buf, color);
    if (g_ui.text_focus_id == id && caret_visible())
        text_draw_caret(tx, ty, buf, s_caret, lh);
    ui_reset_clip();

    return submitted;
}

static void text_layout_to(const char *buf, int end_index, int wrap_width, int lh, int *out_x, int *out_y)
{
    int x = 0, y = 0;
    int i = 0;
    while (buf[i] && i < end_index) {
        if (buf[i] == '\n') {
            x = 0;
            y += lh;
            i++;
            continue;
        }
        char ch[2] = { buf[i], 0 };
        int w = ui_text_width(ch);
        if (wrap_width > 0 && x > 0 && x + w > wrap_width) {
            x = 0;
            y += lh;
        }
        x += w;
        i++;
    }
    if (out_x) *out_x = x;
    if (out_y) *out_y = y;
}

static void text_draw_caret_wrapped(int32_t x, int32_t y, const char *buf, int caret, int wrap_width, int lh)
{
    int cx, cy;
    text_layout_to(buf, caret, wrap_width, lh, &cx, &cy);
    ui_draw_text_colored(x + cx, y + cy, "|", 0xFF888888);
}

void ui_text_area(int32_t x, int32_t y, int32_t width, int32_t height, char *buf, int cap)
{
    int32_t id = ui_gen_id();
    static int s_caret = 0;
    static int32_t s_caret_for = 0;
    static int s_scroll_y;
    static int32_t s_scroll_for;

    const int pad = 6;
    const int lh  = 16;
    const uint32_t color = 0xFF888888;
    const int view_w = width - 2 * pad;
    const int view_h = height - 2 * pad;

    bool inside = (g_ui.mouse_x >= x && g_ui.mouse_x < x + width &&
                   g_ui.mouse_y >= y && g_ui.mouse_y < y + height);

    if (inside)
        g_ui.hot_item = id;

    if (inside && g_ui.mouse_down && g_ui.active_item == 0) {
	    g_ui.active_item = id;
	    g_ui.nav_mode = false;
	    g_ui.text_focus_id = id;
	    s_caret_for = id;

	    int local_x = g_ui.mouse_x - (x + pad);
		int local_y = g_ui.mouse_y - (y + pad) + s_scroll_y;
		if (local_x < 0) local_x = 0;
		if (local_y < 0) local_y = 0;

		int best = 0;
		int n = (int)strlen(buf);
		for (int i = 0; i <= n; i++) {
		    int gx, gy;
		    text_layout_to(buf, i, view_w, lh, &gx, &gy);
		    /* pick closest; prefer same visual line */
		    if (gy + lh <= local_y) { best = i; continue; }
		    if (gy > local_y) break;
		    best = i;
		    if (gx + 2 >= local_x) break;
		}
		s_caret = best;
		caret_bump();
	}

    if (g_ui.text_focus_id == id && s_caret_for != id) {
        s_caret = (int)strlen(buf);
        s_caret_for = id;
		caret_bump();
    }

    if (g_ui.text_focus_id == id)
        text_apply(buf, cap, &s_caret, true, NULL);

    int cx, cy;
    text_layout_to(buf, s_caret, view_w, lh, &cx, &cy);

    if (s_scroll_for != id) {
        s_scroll_y = 0;
        s_scroll_for = id;
    }
    if (cy - s_scroll_y < 0)
        s_scroll_y = cy;
    if (cy + lh - s_scroll_y > view_h)
        s_scroll_y = cy + lh - view_h;
    if (s_scroll_y < 0)
        s_scroll_y = 0;

    const UISkin *skin = ui_get_skin();
    if (skin->textbox.pixels)
        ui_draw_nineslice(x, y, width, height, skin->textbox.pixels,
                          skin->textbox.width, skin->textbox.height, 8, 8, 8, 8);

    int tx = x + pad;
    int ty = y + pad - s_scroll_y;
    ui_set_clip(x + 2, y + 2, width - 4, height - 4);
    ui_draw_text_wrapped(tx, ty, view_w, buf, color);
    if (g_ui.text_focus_id == id && caret_visible())
        text_draw_caret_wrapped(tx, ty, buf, s_caret, view_w, lh);
    ui_reset_clip();
}

void ui_draw_texture(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t *pixels)
{
	for (int32_t py = 0; py < height && (y + py) < FB_HEIGHT; py++)
    {
        for (int32_t px = 0; px < width && (x + px) < FB_WIDTH; px++)
        {
            uint32_t pixel = pixels[py * width + px];
            if ((pixel >> 24) == 0) continue;
            framebuffer_ui[(y + py) * FB_WIDTH + (x + px)] = pixel;
        }
    }
}

void ui_draw_texture_scaled(int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sw, int32_t sh, const uint32_t *pixels)
{
	if (!pixels || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0)
		return;
	int32_t clip_x2 = g_ui.clip_x + g_ui.clip_w;
	int32_t clip_y2 = g_ui.clip_y + g_ui.clip_h;
	for (int32_t y = 0; y < dh; y++) {
		int32_t sy = y * sh / dh;
		int32_t py = dy + y;
		if (py < g_ui.clip_y || py >= clip_y2 || py < 0 || py >= FB_HEIGHT)
			continue;
		for (int32_t x = 0; x < dw; x++) {
			int32_t sx = x * sw / dw;
			int32_t px = dx + x;
			if (px < g_ui.clip_x || px >= clip_x2 || px < 0 || px >= FB_WIDTH)
				continue;
			uint32_t p = pixels[sy * sw + sx];
			if ((p >> 24) == 0)
				continue;
			framebuffer_ui[py * FB_WIDTH + px] = p;
		}
	}
}

void ui_draw_texture_scaled_opaque(int32_t dx, int32_t dy,int32_t dw, int32_t dh,int32_t sw, int32_t sh,const uint32_t *pixels)
{
	if (!pixels || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0)
        return;

    int32_t clip_x1 = dx > g_ui.clip_x ? dx : g_ui.clip_x;
    int32_t clip_y1 = dy > g_ui.clip_y ? dy : g_ui.clip_y;

    int32_t clip_x2 = dx + dw;
    int32_t clip_y2 = dy + dh;

    int32_t ui_x2 = g_ui.clip_x + g_ui.clip_w;
    int32_t ui_y2 = g_ui.clip_y + g_ui.clip_h;

    if (clip_x2 > ui_x2) clip_x2 = ui_x2;
    if (clip_y2 > ui_y2) clip_y2 = ui_y2;
    if (clip_x1 < 0) clip_x1 = 0;
    if (clip_y1 < 0) clip_y1 = 0;
    if (clip_x2 > FB_WIDTH) clip_x2 = FB_WIDTH;
    if (clip_y2 > FB_HEIGHT) clip_y2 = FB_HEIGHT;

    if (clip_x1 >= clip_x2 || clip_y1 >= clip_y2)
        return;

    int32_t start_x = clip_x1 - dx;
    int32_t start_y = clip_y1 - dy;

    int32_t sx = start_x * sw / dw;
    int32_t sy = start_y * sh / dh;

    int32_t step_x = (sw << 16) / dw;
    int32_t step_y = (sh << 16) / dh;

    int32_t frac_y = (start_y * step_y) & 0xFFFF;

    for (int32_t y = clip_y1; y < clip_y2; y++) {
        int32_t src_y = sy + (frac_y >> 16);
        const uint32_t *src = pixels + src_y * sw;
        uint32_t *dst = framebuffer_ui + y * FB_WIDTH + clip_x1;

        int32_t frac_x = (start_x * step_x) & 0xFFFF;
        int32_t src_x = sx;

        for (int32_t x = clip_x1; x < clip_x2; x++) {
            *dst++ = src[src_x];
            frac_x += step_x;

            if (frac_x >= 65536) {
                src_x += frac_x >> 16;
                frac_x &= 0xFFFF;
            }
        }

        sy += step_y >> 16;
        frac_y += step_y & 0xFFFF;

        if (frac_y >= 65536) {
            sy++;
            frac_y &= 0xFFFF;
        }
    }
}