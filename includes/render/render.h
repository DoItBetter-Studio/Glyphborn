#ifndef RENDER_H
#define RENDER_H

#include <stdint.h>
#include <stdbool.h>

#define FB_HEIGHT		540
#define FB_MIN_WIDTH  	720     // narrower windows keep 720 and letterbox the quad
#define FB_MAX_WIDTH  	2880    // 16:3 triple monitor; wider windows pillarbox

extern int32_t   g_fb_width;       // live width, updated once per frame
extern uint32_t* framebuffer_ui;   // FB_MAX_WIDTH * FB_HEIGHT, row stride = g_fb_width
#define FB_WIDTH (g_fb_width)      // all 18 existing uses keep compiling

/**
 * Framebuffers used by the renderer.
 * - `framebuffer` is the final composed framebuffer (UI blended over game)
 * - `framebuffer_game` is the game layer framebuffer
 * - `framebuffer_ui` is the UI layer framebuffer
 *
 * Note: These arrays are declared `extern` here and defined in platform-specific
 * implementations (`render_windows.c` / `render_linux.c`).
 */
extern uint32_t* framebuffer_ui;

/**
 * render_init - Initialize rendering backend
 * @platform_context: Platform-specific window/context handle (type depends on platform).
 *
 * Prepares platform resources and sets up any native device/context required for
 * presenting the final framebuffer.
 */
void render_init(void* platform_context);

/**
 * render_clear - Fill a buffer with a color
 * @buffer: destination buffer to clear
 * @color: 32-bit ARGB color
 */
void render_clear(uint32_t* buffer, uint32_t color);

void render_begin_frame(void);

/**
 * render_blend_ui_over_game - Composite the UI layer over the game layer into `framebuffer`
 *
 * Performs per-pixel alpha blending and writes the result into `framebuffer`.
 */
void render_blend_ui_over_game();

/**
 * render_present - Present the final framebuffer to the platform window
 */
void render_present(void);

/**
 * render_shutdown - Release renderer resources
 */
void render_shutdown(void);

// 3D rendering functions

#endif // !RENDER_H
