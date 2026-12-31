#ifdef __linux__
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 199309L
#endif
#include <time.h>
#endif

#include "game/game.h"
#include "input/input.h"
#include "render/camera.h"
#include "render/test_cube.h"
#include "audio/audio.h"
#include "ui/ui_skin.h"
#include "ui/ui.h"
#include "achievements/achievements.h"
#include "world/terrain.h"

#define TERRAIN_TEST 1 /* 0 restores the tile world */
#include "lighting/directional_light.h"
#include "generated/Audio.h"
#include "generated/Animations.h"
#include "generated/Meshs.h"
#include "generated/Skeletons.h"
#include "generated/Materials.h"
#include "generated/DialogueTable.h"
#include "generated/Locales.h"
#include "generated/LocaleBindings.h"
#include "dialogue/locale.h"
#include "generated/LocaleIndex.h"

#include "models/skeleton.h"
#include "models/mesh.h"
#include "models/animation.h"

#include "render/entity_render_gl.h"
#include "render/skinned_gpu_mesh.h"

#include "dialogue/dialogue.h"
#include "items/items_registry.h"

#include "platform/platform.h"

#include "scripting/xeno_runtime.h"

#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ── Game states (flat — no push/pop stack) ─────────────────────────── */

typedef enum {
	GAME_STATE_TITLE,
	GAME_STATE_SETTINGS,
	GAME_STATE_MODS,
	GAME_STATE_PLAY,
} GameState;

static GameState s_state = GAME_STATE_TITLE;

/* ── Shared / PLAY resources ────────────────────────────────────────── */

Camera main_camera = {0};
Mat4 view;
Mat4 projection;

static CameraFacing current_facing = CAM_FACE_NORTH;

static GbSkeleton *test_skel = NULL;
static GbMesh *test_mesh = NULL;
static GbAnimation *test_anim = NULL;
static GbMaterial *test_material = NULL;
static Mat4 *test_palette = NULL;
static float test_frame = 0.0f;
static float test_fps = 60.0f;
static SkinnedGPUMesh test_gpu_mesh = {0};

DirectionalLight sun;

static bool activate = false;
static int32_t nav_dx = 0, nav_dy = 0;
static bool showUI = false;
static bool showUVs = false;
static float sun_angle = 1.5708f;
static float season = 0.0f;
static Vec3 camera_focus = {0.0f, 0.0f, 0.0f};

/* SETTINGS scroll state */
static float locale_scroll = 0.0f;
static float skin_scroll = 0.0f;
static float palette_scroll = 0.0f;
static float mods_scroll = 0.0f;

static uint32_t active_skin_index = 0;
static DVec3 character_position;

/* ── Helpers ────────────────────────────────────────────────────────── */

static void systems_init(void)
{
	Meshs_init();
	Animations_init();
	Skeletons_init();
	Materials_init();
	DialogueTable_init();
	Locales_init();
}

static void registry_init(void)
{
	items_registry_init();
	deferred_manager_finalize_all();
	items_registry_build_dense_table();

	fprintf(stderr, "[items] g_items count=%d\n", items_registry_count());
	for (ItemId id = 1; id <= items_registry_count(); id++)
	{
		Item *it = item_from_id(id);
		if (!it)
			continue;
		fprintf(stderr, "\tid=%u  %s  \"%s\"\n",
				(unsigned)id,
				it->id ? it->id : "?",
				it->display_name ? it->display_name : "?");
	}
}

static void draw_test_pattern_ui(void)
{
	for (int32_t y = 200; y < FB_HEIGHT - 16; ++y)
	{
		for (int32_t x = 16; x < FB_WIDTH - 16; ++x)
		{
			bool is_light = ((x / 16) + (y / 16)) % 2 == 0;
			uint32_t color = is_light ? 0x88FFFFFF : 0x88000000;
			framebuffer_ui[y * FB_WIDTH + x] = color;
		}
	}
}

static void game_set_state(GameState next)
{
	s_state = next;
}

/* ── TITLE ──────────────────────────────────────────────────────────── */

static void title_update(float delta_time)
{
	(void)delta_time;
}

static void title_render_ui(void)
{
	const int32_t bw = 200;
	const int32_t bh = 36;
	const int32_t bx = (FB_WIDTH - bw) / 2;
	int32_t by = FB_HEIGHT / 2 - 90;

	uint32_t glyphborn_width = ui_text_width("Glyphborn");

	ui_draw_text_colored(bx + (bw - glyphborn_width) / 2, by - 40, "Glyphborn", 0xFFFFFFFF);

	if (ui_button(bx, by, bw, bh, locale_get_string_terminated(UI_MENU_START_GAME), 0xFFFFFFFF))
	{
		if (!xeno_mods_load_enabled() || !xeno_mods_run_enabled()) {
			ui_draw_text_colored(10, 10, "Error loading mods!", 0xFFFF8888);
		    return;
		}
		registry_init();
		game_set_state(GAME_STATE_PLAY);
	}
	by += 44;

	if (ui_button(bx, by, bw, bh, locale_get_string_terminated(UI_MENU_SETTINGS), 0xFFFFFFFF))
		game_set_state(GAME_STATE_SETTINGS);
	by += 44;

	if (ui_button(bx, by, bw, bh, locale_get_string_terminated(UI_MENU_MODS), 0xFFFFFFFF))
		game_set_state(GAME_STATE_MODS);
	by += 44;

	if (ui_button(bx, by, bw, bh, locale_get_string_terminated(UI_MENU_EXIT), 0xFFFFFFFF))
	{
		platform_exit();
	}
}

/* ── SETTINGS (locale + palette from old always-on UI) ──────────────── */

static void settings_update(float delta_time)
{
	(void)delta_time;
	if (input_button_down(BUTTON_B))
		game_set_state(GAME_STATE_TITLE);
}

static void settings_render_ui(void)
{
	if (ui_button(FB_WIDTH - 110, FB_HEIGHT - 38, 100, 28, locale_get_string_terminated(UI_MENU_BACK), 0xFFFFFFFF))
		game_set_state(GAME_STATE_TITLE);

	ui_panel(10, 10, 192, 256);

	uint32_t localization_label_width = ui_text_width(locale_get_string_terminated(UI_SETTINGS_LANGUAGE));

	ui_draw_text_colored(10 + (192 - localization_label_width) / 2, 16, locale_get_string_terminated(UI_SETTINGS_LANGUAGE), 0xFFFFFFFF);

	{
		int32_t menu_x = 16;
		int32_t menu_y = 36;
		int32_t menu_w = 160;
		int32_t menu_h = 220;
		int32_t button_h = 32;
		int32_t button_spacing = 34;
		int32_t total_content_h = LOCALE_COUNT * button_spacing;

		int32_t scroll_offset = ui_begin_vertical_scroll(
			menu_x, menu_y, menu_w, menu_h, total_content_h, &locale_scroll);

		for (int32_t i = 0; i < LOCALE_COUNT; i++)
		{
			int32_t btn_y = menu_y + (button_spacing * i) - scroll_offset;
			if (btn_y + button_h < menu_y || btn_y > menu_y + menu_h)
				continue;

			if (ui_button(menu_x, btn_y, menu_w, button_h,
						  locale_get_string_terminated(LOCALES_CS_CZ + i),
						  0xFFFFFFFF))
			{
				ui_set_locale(i);
				locale_set_active(i);
			}
		}
		ui_end_scroll();
	}

	ui_panel(224, 10, 192, 256);

	uint32_t skin_label_width = ui_text_width(locale_get_string_terminated(UI_SETTINGS_SKIN));

	ui_draw_text_colored(224 + (192 - skin_label_width) / 2, 16, locale_get_string_terminated(UI_SETTINGS_SKIN), 0xFFFFFFFF);

	{
		int32_t skin_x = 230;
		int32_t skin_y = 36;
		int32_t skin_w = 160;
		int32_t skin_h = 220;
		int32_t button_height = 32;
		int32_t button_space = 34;
		int32_t total_height = (int32_t)SKIN_COUNT * button_space;

		int32_t skin_offset = ui_begin_vertical_scroll(
			skin_x, skin_y, skin_w, skin_h, total_height, &skin_scroll);

		for (uint32_t i = 0; i < SKIN_COUNT; i++)
		{
			int32_t btn_y = skin_y + (button_space * (int32_t)i) - skin_offset;
			if (btn_y + button_height < skin_y || btn_y > skin_y + skin_h)
				continue;

			if (ui_button(skin_x, btn_y, skin_w, button_height, locale_get_string_terminated(g_Skins_Index[i]), 0xFFFFFFFF))
			{
				active_skin_index = i;
				ui_set_skin((Skin)i);
			}
		}
		ui_end_scroll();
	}

	ui_panel(448, 10, 192, 256);

	uint32_t palette_label_width = ui_text_width(locale_get_string_terminated(UI_SETTINGS_PALETTE));

	ui_draw_text_colored(448 + (192 - palette_label_width) / 2, 16, locale_get_string_terminated(UI_SETTINGS_PALETTE), 0xFFFFFFFF);

	{
		int32_t palette_x = 454;
		int32_t palette_y = 36;
		int32_t palette_w = 160;
		int32_t palette_h = 220;
		int32_t button_height = 32;
		int32_t button_space = 34;
		const UISkin *active_skin = ui_get_skin();
		int32_t total_height = (int32_t)active_skin->palette_count * button_space;

		int32_t palette_offset = ui_begin_vertical_scroll(
			palette_x, palette_y, palette_w, palette_h, total_height, &palette_scroll);

		for (uint32_t i = 0; i < active_skin->palette_count; i++)
		{
			int32_t btn_y = palette_y + (button_space * (int32_t)i) - palette_offset;
			if (btn_y + button_height < palette_y || btn_y > palette_y + palette_h)
				continue;

			if (ui_button(palette_x, btn_y, palette_w, button_height, locale_get_string_terminated(g_Skins_Index[active_skin_index] + 1 + i), 0xFFFFFFFF))
				ui_set_palette(i);
		}
		ui_end_scroll();
	}

	ui_panel(10, 288, 352, 96);

	uint32_t audio_label_width = ui_text_width(locale_get_string_terminated(UI_SETTINGS_AUDIO));

	ui_draw_text_colored(10 + (192 - audio_label_width) / 2, 294, locale_get_string_terminated(UI_SETTINGS_AUDIO), 0xFFFFFFFF);

	{
		static float master_vol = 0.35f;
		static float music_vol = 1.f;
		static float sfx_vol = 1.f;

		char master_buffer[16];
		snprintf(master_buffer, sizeof(master_buffer), "%s: %d%%", locale_get_string_terminated(UI_SETTINGS_MASTER_VOLUME), (int)(master_vol * 100));

		ui_draw_text_colored(16, 314, master_buffer, 0xFFFFFFFF);
		master_vol = ui_slider_horizontal(120, 314, 236, 16, master_vol);
		audio_set_master_volume(master_vol);

		char music_buffer[16];
		snprintf(music_buffer, sizeof(music_buffer), "%s: %d%%", locale_get_string_terminated(UI_SETTINGS_MUSIC_VOLUME), (int)(music_vol * 100));

		ui_draw_text_colored(16, 334, music_buffer, 0xFFFFFFFF);
		music_vol = ui_slider_horizontal(120, 334, 236, 16, music_vol);
		audio_set_music_volume(music_vol);

		char sfx_buffer[16];
		snprintf(sfx_buffer, sizeof(sfx_buffer), "%s: %d%%", locale_get_string_terminated(UI_SETTINGS_SFX_VOLUME), (int)(sfx_vol * 100));

		ui_draw_text_colored(16, 354, sfx_buffer, 0xFFFFFFFF);
		sfx_vol = ui_slider_horizontal(120, 354, 236, 16, sfx_vol);
		audio_set_sfx_volume(sfx_vol);
	}
}

/* ── MODS (placeholder list — hook runtime API later) ───────────────── */

static void mods_update(float delta_time)
{
	(void)delta_time;
	if (input_button_down(BUTTON_B))
		game_set_state(GAME_STATE_TITLE);
}

static void mods_render_ui(void)
{
	static int selected_mod = 0;
	static int loaded_for = -1;
	static int shot_count = 0;
	static XenoModImage icon;
	static XenoModImage logo;
	static XenoModImage shots[XENO_MOD_MAX_SCREENSHOTS];
	static float shots_scroll = 0.f;

	if (ui_button(FB_WIDTH - 110, FB_HEIGHT - 38, 100, 28,
				  locale_get_string_terminated(UI_MENU_BACK), 0xFFFFFFFF))
		game_set_state(GAME_STATE_TITLE);

	const int count = xeno_mod_count();
	if (selected_mod >= count)
		selected_mod = count > 0 ? 0 : -1;

	/* ── left rail ─────────────────────────────────────────────── */
	const int left_x = 10, left_y = 10, left_w = 128;
	const int left_h = FB_HEIGHT - 50;
	ui_tooltip(left_x, left_y, left_w, left_h, "");
	ui_draw_text_colored(left_x + 6, left_y + 6,
						 locale_get_string_terminated(UI_MENU_MODS), 0xFFFFFFFF);

	const int list_x = left_x + 4;
	const int list_y = left_y + 28;
	const int list_w = left_w - 24;
	const int list_h = left_h - 36;
	const int row_h = 24;

	int content_h = count * row_h;
	if (content_h < list_h)
		content_h = list_h;

	int32_t scroll_px = ui_begin_vertical_scroll(
		list_x, list_y, list_w, list_h, content_h, &mods_scroll);

	for (int i = 0; i < count; i++) {
		const XenoModInfo *mi = xeno_mod_at(i);
		if (!mi)
			continue;

		int y = list_y + i * row_h - scroll_px;
		uint32_t col = (i == selected_mod) ? 0xFFFFFF88u : 0xFFFFFFFFu;
		if (ui_button(list_x, y, list_w, row_h - 2, mi->name, col))
			selected_mod = i;
	}
	ui_end_scroll();

	/* ── right panel ───────────────────────────────────────────── */
	const int panel_x = 148;
	const int panel_y = 10;
	const int panel_w = FB_WIDTH - 158;
	const int panel_h = FB_HEIGHT - 50;
	ui_panel(panel_x, panel_y, panel_w, panel_h);

	if (selected_mod < 0 || count == 0) {
		if (loaded_for >= 0) {
			xeno_mod_image_free(&icon);
			xeno_mod_image_free(&logo);
			for (int i = 0; i < shot_count; i++)
				xeno_mod_image_free(&shots[i]);
			shot_count = 0;
			loaded_for = -1;
		}
		ui_draw_text_colored(panel_x + 16, panel_y + 16,
							 count ? "Select a mod" : "No mods found",
							 0xFFAAAAAAu);
		return;
	}

	const XenoModInfo *m = xeno_mod_at(selected_mod);
	if (!m)
		return;

	/* load assets once per selection */
	if (loaded_for != selected_mod) {
		xeno_mod_image_free(&icon);
		xeno_mod_image_free(&logo);
		for (int i = 0; i < shot_count; i++)
			xeno_mod_image_free(&shots[i]);
		shot_count = 0;
		shots_scroll = 0.f;

		loaded_for = selected_mod;
		(void)xeno_mod_load_icon(selected_mod, &icon);
		(void)xeno_mod_load_logo(selected_mod, &logo);

		shot_count = m->screenshot_count;
		if (shot_count > XENO_MOD_MAX_SCREENSHOTS)
			shot_count = XENO_MOD_MAX_SCREENSHOTS;
		for (int i = 0; i < shot_count; i++)
			(void)xeno_mod_load_screenshot(selected_mod, i, &shots[i]);
	}

	/* ── layout bands ──────────────────────────────────────────── */
	const int pad = 12;
	const int gap = 10;
	const int icon_slot = 64;
	const int top_h = 88;
	const int shot_h = 160;
	const int meta_w = 140;

	const int header_y = panel_y + pad;
	const int header_bottom = header_y + top_h;

	const int icon_x = panel_x + panel_w - pad - icon_slot;
	const int logo_x = panel_x + pad + meta_w + gap;
	const int logo_w = icon_x - gap - logo_x;
	const int logo_h = top_h;

	const int shot_x = panel_x + pad;
	const int shot_y = header_bottom + gap;
	const int shot_w = panel_w - 2 * pad;

	const int desc_y = shot_y + shot_h + gap;
	const int desc_h = (panel_y + panel_h) - pad - desc_y;
	const int desc_w = shot_w;

	/* ── header: meta | logo | icon+checkbox ───────────────────── */
	{
		int ty = header_y;
		const int text_x = panel_x + pad;

		ui_draw_text_colored(text_x, ty, m->name, 0xFFFFFFFFu);
		ty += 18;

		if (m->version[0]) {
			char ver[64];
			snprintf(ver, sizeof(ver), "Version %s", m->version);
			ui_draw_text_colored(text_x, ty, ver, 0xFFCCCCCCu);
			ty += 16;
		}
		if (m->author[0]) {
			char by[96];
			snprintf(by, sizeof(by), "By %s", m->author);
			ui_draw_text_colored(text_x, ty, by, 0xFFCCCCCCu);
			ty += 16;
		}
	}

	/* logo — middle of header, letterboxed into logo slot */
	if (logo.pixels && logo_w > 0 && logo_h > 0) {
		int lw = (int)logo.width;
		int lh = (int)logo.height;
		/* clip to slot if oversized */
		if (lw > logo_w) lw = logo_w;
		if (lh > logo_h) lh = logo_h;
		int lx = logo_x + (logo_w - lw) / 2;
		ui_draw_texture(lx, header_y, (int)logo.width, (int)logo.height, logo.pixels);
	}

	/* icon top-right + Enabled under it */
	{
		int iy = header_y;
		if (icon.pixels) {
			int iw = (int)icon.width;
			int ih = (int)icon.height;
			if (iw > icon_slot || ih > icon_slot) {
				if (iw > ih) {
					ih = ih * icon_slot / iw;
					iw = icon_slot;
				} else {
					iw = iw * icon_slot / ih;
					ih = icon_slot;
				}
			}
			int ix = icon_x + (icon_slot - iw) / 2;
			ui_draw_texture(ix, iy, iw, ih, icon.pixels);
		}

		bool on = m->enabled;
		bool next = ui_checkbox(icon_x, iy + icon_slot + 6, 18, on);
		ui_draw_text_colored(icon_x + 22, iy + icon_slot + 8, "Enabled", 0xFFFFFFFFu);
		if (next != on)
			xeno_mod_set_enabled(selected_mod, next);
	}

	/* ── screenshot strip (horizontal scroll) ──────────────────── */
	{
		const int gap_s = 8;
		const int pad_y = 8;
		const int th = shot_h - pad_y * 2; /* fits inside strip under scrollbar if any */
		if (th < 1) { /* nothing to draw */ }

		int content_w = 0;
		for (int i = 0; i < shot_count; i++) {
			if (!shots[i].pixels)
				continue;
			int sw = (int)shots[i].width;
			int sh = (int)shots[i].height;
			int tw = (sh > 0) ? (sw * th / sh) : th;
			if (tw < 1)
				tw = 1;
			content_w += tw + gap_s;
		}
		if (content_w < shot_w)
			content_w = shot_w;

		int32_t hscroll = ui_begin_horizontal_scroll(
			shot_x, shot_y, shot_w, shot_h, content_w, &shots_scroll);

		int x = shot_x - hscroll;
		for (int i = 0; i < shot_count; i++) {
			if (!shots[i].pixels)
				continue;
			int sw = (int)shots[i].width;
			int sh = (int)shots[i].height;
			int tw = (sh > 0) ? (sw * th / sh) : th;
			if (tw < 1)
				tw = 1;
			ui_draw_texture_scaled(x, shot_y + pad_y, tw, th, sw, sh, shots[i].pixels);
			x += tw + gap_s;
		}

		ui_end_scroll();
	}

	/* ── description band ──────────────────────────────────────── */
	if (m->description[0] && desc_h > 24) {
		ui_draw_text_wrapped(shot_x, desc_y + 16, desc_w,
							 m->description, 0xFFAAAAAAu);
	}
}

/* ── PLAY (previous sandbox) ────────────────────────────────────────── */

static void play_update(float delta_time)
{
	nav_dx = 0;
	nav_dy = 0;
	if (input_button_down(BUTTON_UP))
		nav_dy += -1;
	if (input_button_down(BUTTON_DOWN))
		nav_dy += 1;
	activate = input_button_down(BUTTON_A);

	if (input_button_down(BUTTON_SELECT))
		showUVs = !showUVs;

	#if !TERRAIN_TEST
		/* Optional: B back to title while prototyping menus */
		if (input_button_down(BUTTON_B))
			game_set_state(GAME_STATE_TITLE);
	#endif

	if (input_button_down(BUTTON_LEFT_BUMPER))
		camera_cycle_facing(&current_facing, -1);
	else if (input_button_down(BUTTON_RIGHT_BUMPER))
		camera_cycle_facing(&current_facing, 1);

	float move_speed = 5.0f;
	Vec3 move_dir = {0};

	if (input_get_button(BUTTON_UP))
		move_dir.z -= 1.0f;
	if (input_get_button(BUTTON_DOWN))
		move_dir.z += 1.0f;
	if (input_get_button(BUTTON_LEFT))
		move_dir.x -= 1.0f;
	if (input_get_button(BUTTON_RIGHT))
		move_dir.x += 1.0f;

	switch (current_facing)
	{
	case CAM_FACE_NORTH:
		camera_focus.x += move_dir.x * move_speed * delta_time;
		camera_focus.z += move_dir.z * move_speed * delta_time;
		break;
	case CAM_FACE_EAST:
		camera_focus.z += move_dir.x * move_speed * delta_time;
		camera_focus.x -= move_dir.z * move_speed * delta_time;
		break;
	case CAM_FACE_SOUTH:
		camera_focus.x -= move_dir.x * move_speed * delta_time;
		camera_focus.z -= move_dir.z * move_speed * delta_time;
		break;
	case CAM_FACE_WEST:
		camera_focus.z -= move_dir.x * move_speed * delta_time;
		camera_focus.x += move_dir.z * move_speed * delta_time;
		break;
	}

	terrain_update(&main_camera, delta_time);
	view = camera_get_view_matrix(&main_camera);

	sun_angle += delta_time * 0.25f;
	if (sun_angle > 6.28318f)
		sun_angle -= 6.28318f;

	float y = sinf(sun_angle);
	float horizontal = cosf(sun_angle);
	float season_height = 0.6f + season * 0.4f;
	y *= season_height;
	float tilt = season * 0.3f;
	float z = horizontal * sinf(tilt);
	float x = horizontal * cosf(tilt);
	sun.dir = vec3_normalize((Vec3){x, y, z});
	sun.ambient = 0.25f + season * 0.15f;

	if (test_anim && test_skel && test_palette)
	{
		const GbClip *clip = &test_anim->clips[0];
		test_frame += delta_time * test_fps;
		if (clip->loop)
		{
			while (test_frame >= clip->frame_count)
				test_frame -= clip->frame_count;
		}
		else if (test_frame >= clip->frame_count)
		{
			test_frame = (float)(clip->frame_count - 1);
		}
		gb_animation_evaluate(clip, test_frame, test_skel->bones,
							  test_skel->bone_count, test_palette);
	}
}

static void play_render(void)
{
	view = camera_get_view_matrix(&main_camera);
	terrain_render(&main_camera, view, projection);

	if (test_gpu_mesh.vao && test_gpu_mesh.index_count > 0 && test_skel)
	{
		Mat4 mat = camera_model_at(&main_camera, character_position);
		entity_gl_begin_pass();
		entity_gl_draw(&test_gpu_mesh, mat, view, projection,
					   test_palette, test_skel->bone_count, &sun, test_material);
	}
}

static void play_render_ui(void)
{
	if (nav_dx || nav_dy)
	{
		g_ui.nav_mode = true;
		g_ui.focused_id += nav_dy;
		if (g_ui.focused_id < 1)
			g_ui.focused_id = 1;
	}

	if (showUI)
		draw_test_pattern_ui();

	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%f, %f, %f",
			 main_camera.position.x, main_camera.position.y, main_camera.position.z);
	ui_draw_text_colored(200, 10, buffer, 0xFFFFFFFF);

	float yaw = fmodf(main_camera.current_yaw, 360.0f);
	if (yaw < 0.0f)
		yaw += 360.0f;

	const char *facing_dir;

	if (yaw < 45.0f || yaw >= 315.0f)
		facing_dir = "north";
	else if (yaw < 135.0f)
		facing_dir = "east";
	else if (yaw < 225.0f)
		facing_dir = "south";
	else
		facing_dir = "west";

	snprintf(buffer, sizeof(buffer), "facing: %s", facing_dir);
	ui_draw_text_colored(500, 10, buffer, 0xFFFFFFFF);

	{
		const char *dot = ".";
		int32_t dot_w = ui_text_width(dot);
		int32_t dot_h = ui_text_height(dot, 8);
		ui_draw_text_colored((FB_WIDTH - dot_w) / 2, (FB_HEIGHT - dot_h) / 2,
							 dot, 0xFFFF00FF);
	}

	terrain_ui();
}

/* ── Lifecycle ──────────────────────────────────────────────────────── */

void game_init(void)
{
	systems_init();

	test_skel = gb_skeleton_load(g_Skeletons[0].data);
	test_mesh = gb_mesh_load(g_Meshs[0].data);
	test_anim = gb_animation_load(0);
	test_material = gb_material_load(g_Materials[0].data);

	entity_gl_init();

	if (test_mesh && test_mesh->surface_count > 0)
	{
		if (!skinned_gpu_mesh_upload(&test_gpu_mesh, &test_mesh->surfaces[0]))
		{
			fprintf(stderr, "Failed to upload skinned mesh: surface 0 verts=%d faces=%d\n",
					test_mesh->surfaces[0].vert_count,
					test_mesh->surfaces[0].face_count);
		}
	}

	if (test_skel)
		test_palette = malloc(sizeof(Mat4) * test_skel->bone_count);

	entity_gl_upload_material(test_material);

	dialogue_load();
	locale_set_active(LOCALE_EN_US);

	ui_skins_init();
	ui_set_skin(SKIN_GLYPHBORN);
	ui_set_palette(0);

	main_camera.position = (DVec3){0.0f, 10.0f, -10.0f};
	main_camera.target = (Vec3){main_camera.position.x, 0, main_camera.position.z + 10.0f};
	main_camera.up = (Vec3){0.0f, 1.0f, 0.0f};
	view = camera_get_view_matrix(&main_camera);
	projection = mat4_perspective(3.14159f / 4.0f, (float)FB_WIDTH / (float)FB_HEIGHT, 0.1f, 2000.0f);

	terrain_init(&main_camera);

	character_position = main_camera.position;
	character_position.z -= 30.0;
	character_position.y = terrain_ground_height(character_position.x, character_position.z);

	view = camera_get_view_matrix(&main_camera);

	sun = (DirectionalLight){
		.dir = vec3_normalize((Vec3){-0.4f, -1.0f, 0.2f}),
		.ambient = 0.35f,
		.intensity = 0.75f};

	audio_play_music(MUSIC_MUSIC_THE_LONGEST_JOURNEY, true);

	s_state = GAME_STATE_TITLE;
}

void game_update(float delta_time)
{
	input_update();

	nav_dx = 0;
	nav_dy = 0;
	if (input_button_down(BUTTON_UP))
		nav_dy += -1;
	if (input_button_down(BUTTON_DOWN))
		nav_dy += 1;
	activate = input_button_down(BUTTON_A);

	switch (s_state)
	{
	case GAME_STATE_TITLE:    title_update(delta_time);    break;
	case GAME_STATE_SETTINGS: settings_update(delta_time); break;
	case GAME_STATE_MODS:     mods_update(delta_time);     break;
	case GAME_STATE_PLAY:     play_update(delta_time);     break;
	}
}

void game_render(void)
{
	switch (s_state)
	{
	case GAME_STATE_TITLE:    break;
	case GAME_STATE_SETTINGS: break;
	case GAME_STATE_MODS:     break;
	case GAME_STATE_PLAY:     play_render();     break;
	}
}

void game_render_ui(void)
{
	ui_begin_frame(input_get_mouse_x(), input_get_mouse_y(),
				   input_get_mouse_button(), activate);

	if (nav_dx || nav_dy)
	{
		g_ui.nav_mode = true;
		g_ui.focused_id += nav_dy;
		if (g_ui.focused_id < 1)
			g_ui.focused_id = 1;
	}

	switch (s_state)
	{
	case GAME_STATE_TITLE:    title_render_ui();    break;
	case GAME_STATE_SETTINGS: settings_render_ui(); break;
	case GAME_STATE_MODS:     mods_render_ui();     break;
	case GAME_STATE_PLAY:     play_render_ui();     break;
	}

	ui_end_frame();
}

void game_shutdown(void)
{
	locale_free_active();
	dialogue_free();
	achievements_shutdown();
	terrain_free();
	free(test_palette);
	gb_skeleton_free(test_skel);
	gb_mesh_free(test_mesh);
	gb_animation_free(test_anim);
	entity_gl_shutdown();
	skinned_gpu_mesh_free(&test_gpu_mesh);
}