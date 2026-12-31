#ifndef XENO_RUNTIME_H
#define XENO_RUNTIME_H

#include <stdbool.h>
#include <stdint.h>

#define XENO_MOD_MAX_SCREENSHOTS	8

bool xeno_runtime_init(void);
void xeno_runtime_shutdown(void);

typedef struct XenoModImageInfo {      /* metadata only, filled by rescan */
    bool     present;
    uint32_t width, height;
} XenoModImageInfo;

typedef struct XenoModImage {          /* pixels, you own them */
    uint32_t  width, height;
    uint32_t *pixels;                  /* RGBA8, row-major, top-left origin */
} XenoModImage;

typedef struct XenoModInfo {
    char filename[256];
    char path[1024];
    char name[256];
    char version[32];
    char author[128];
	char description[1024];
    bool enabled;
    bool loaded;
	XenoModImageInfo icon;
	XenoModImageInfo logo;
	XenoModImageInfo screenshots[XENO_MOD_MAX_SCREENSHOTS];
	int screenshot_count;
} XenoModInfo;

int                	xeno_mod_count(void);
const XenoModInfo  *xeno_mod_at(int i);
bool               	xeno_mod_set_enabled(int i, bool on);
bool               	xeno_mods_rescan(void);
bool               	xeno_mods_load_enabled(void);
bool               	xeno_mods_run_enabled(void);
bool				xeno_mod_load_icon(int i, XenoModImage *out);
bool				xeno_mod_load_logo(int i, XenoModImage *out);
bool				xeno_mod_load_screenshot(int i, int n, XenoModImage *out);   /* n is 0-based */
void				xeno_mod_image_free(XenoModImage *img);
#endif