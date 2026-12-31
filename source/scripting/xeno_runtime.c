#include "scripting/xeno_runtime.h"
#include "stddef.h"
#include <string.h>

#if (defined(__linux__) && !defined(__YGGDRASIL__)) || defined(_WIN64)

#include "platform/platform.h"
#include "vm.h"
#include "stdlib_register.h"
#include "scripting/glyphborn_host_register.h"
#include "items/items_registry.h"

#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

#ifdef _WIN64
#include <io.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#define XENO_RUNTIME_PATH_MAX 1024
#define XENO_RUNTIME_MOD_MAX  64

static XenoVM s_vm;
static bool   s_vm_initialized;

static XenoModInfo s_mods[XENO_RUNTIME_MOD_MAX];
static int         s_mod_count;
static char        s_mods_dir[XENO_RUNTIME_PATH_MAX];

static XenoResult xeno_host_print(XenoVM *vm, int argc, Value *argv,
								  Value *out)
{
	(void)vm;
	(void)out;
	if (argc != 1)
	{
		xeno_vm_error(vm, "print host function expects one argument");
		return XENO_RUNTIME_ERROR;
	}

	printf("[XenoScript] %s\n",
		   argv[0].is_null || !argv[0].s ? "null" : argv[0].s);
	return XENO_OK;
}

static bool mod_is_loaded(const char *name)
{
	for (int i = 0; i < s_vm.stdlib_module_count; i++)
		if (strcmp(s_vm.stdlib_loaded_names[i], name) == 0)
			return true;
	return false;
}

static bool valid_mod_name(const char *name)
{
	if (!name[0] || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
		return false;
	for (const unsigned char *p = (const unsigned char *)name; *p; p++)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
			  (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' ||
			  *p == '.'))
			return false;
	return true;
}

static bool load_mod_archive(const char *mods_directory, const char *path,
							 char loading[XENO_RUNTIME_MOD_MAX][XAR_MAX_NAME],
							 int depth)
{
	if (depth >= XENO_RUNTIME_MOD_MAX)
	{
		fprintf(stderr, "[XenoScript] mod dependency chain exceeds %d archives\n",
				XENO_RUNTIME_MOD_MAX);
		return false;
	}

	XarArchive archive;
	XarResult read_result = xar_read(&archive, path);
	if (read_result != XAR_OK)
	{
		fprintf(stderr, "[XenoScript] failed to read mod '%s': %s\n",
				path, xar_result_str(read_result));
		return false;
	}
	if (!valid_mod_name(archive.manifest.name))
	{
		fprintf(stderr, "[XenoScript] mod archive '%s' has an invalid manifest name\n",
				path);
		xar_archive_free(&archive);
		return false;
	}

	const char *name = archive.manifest.name;
	if (mod_is_loaded(name))
	{
		xar_archive_free(&archive);
		return true;
	}
	for (int i = 0; i < depth; i++)
	{
		if (strcmp(loading[i], name) == 0)
		{
			fprintf(stderr, "[XenoScript] cyclic mod dependency involving '%s'\n",
					name);
			xar_archive_free(&archive);
			return false;
		}
	}
	memcpy(loading[depth], name, strlen(name) + 1);

	for (int i = 0; i < archive.manifest.dep_count; i++)
	{
		if (!valid_mod_name(archive.manifest.dependencies[i]))
		{
			fprintf(stderr, "[XenoScript] mod '%s' has an invalid dependency name\n",
					name);
			xar_archive_free(&archive);
			return false;
		}
		char dependency_path[XENO_RUNTIME_PATH_MAX];
		int length = snprintf(dependency_path, sizeof(dependency_path),
							  "%s/%s.xar", mods_directory,
							  archive.manifest.dependencies[i]);
		if (length < 0 || (size_t)length >= sizeof(dependency_path))
		{
			fprintf(stderr, "[XenoScript] path for dependency '%s' is too long\n",
					archive.manifest.dependencies[i]);
			xar_archive_free(&archive);
			return false;
		}
		if (!load_mod_archive(mods_directory, dependency_path, loading, depth + 1))
		{
			xar_archive_free(&archive);
			return false;
		}
	}

	if (!xeno_vm_load_xar(&s_vm, &archive))
	{
		fprintf(stderr, "[XenoScript] failed to load mod '%s' from '%s'\n",
				name, path);
		xar_archive_free(&archive);
		return false;
	}

	int idx = s_vm.stdlib_module_count - 1;
	Module *m = s_vm.stdlib_modules[idx];
	fprintf(stderr, "[XenoScript] loaded '%s' has_mod=%d entry='%s'\n",
	        s_vm.stdlib_loaded_names[idx],
	        m->metadata.has_mod ? 1 : 0,
	        m->metadata.entry_class);

	fprintf(stderr, "[XenoScript] loaded mod '%s'\n", name);
	xar_archive_free(&archive);
	return true;
}

/* ── enabled.cfg ───────────────────────────────────────────────── */

static void enabled_cfg_path(char *out, size_t out_sz)
{
    snprintf(out, out_sz, "%s/enabled.cfg", s_mods_dir);
}

static void mods_apply_enabled_file(void)
{
    char path[XENO_RUNTIME_PATH_MAX];
    enabled_cfg_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) return; /* first run: all stay default-enabled */

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *name = line;
        int on = atoi(eq + 1);
        for (int i = 0; i < s_mod_count; i++) {
            if (strcmp(s_mods[i].name, name) == 0) {
                s_mods[i].enabled = (on != 0);
                break;
            }
        }
    }
    fclose(f);
}

static void mods_write_enabled_file(void)
{
    char path[XENO_RUNTIME_PATH_MAX];
    enabled_cfg_path(path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < s_mod_count; i++)
        fprintf(f, "%s=%d\n", s_mods[i].name, s_mods[i].enabled ? 1 : 0);
    fclose(f);
}

/* ── public query / toggle ─────────────────────────────────────── */

int xeno_mod_count(void)
{
    return s_mod_count;
}

const XenoModInfo *xeno_mod_at(int i)
{
    if (i < 0 || i >= s_mod_count) return NULL;
    return &s_mods[i];
}

bool xeno_mod_set_enabled(int i, bool on)
{
    if (i < 0 || i >= s_mod_count) return false;
    s_mods[i].enabled = on;
    mods_write_enabled_file();
    return true;
}

/* ── rescan: directory + manifest only ─────────────────────────── */

static int compare_mod_names(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;
    return strcmp(*a, *b);
}

static bool mod_image_probe(const XarArchive *ar, const char *key, XenoModImageInfo *out)
{
	uint32_t w = 0, h = 0;
	const uint32_t *px = NULL;
	memset(out, 0, sizeof(*out));
	if (!xar_rodata_image(ar, key, &w, &h, &px))
		return false;
	out->present = true;
	out->width = w;
	out->height = h;
	return true;
}

static void mod_images_prode_all(const XarArchive *ar, XenoModInfo *m)
{
	mod_image_probe(ar, XAR_RODATA_KEY_ICON, &m->icon);
	mod_image_probe(ar, XAR_RODATA_KEY_LOGO, &m->logo);

	memset(m->screenshots, 0, sizeof(m->screenshots));
	m->screenshot_count = 0;

	for (int s = 0; s < XENO_MOD_MAX_SCREENSHOTS; s++)
	{
		char key[XAR_RODATA_KEY];
		snprintf(key, sizeof(key), XAR_RODATA_KEY_SCREENSHOT_FMT, s + 1);
		if (!mod_image_probe(ar, key, &m->screenshots[s]))
			break;
		m->screenshot_count++;
	}
}

static bool mod_image_load(const char *path, const char *key, XenoModImage *out)
{
	if (!out)
		return false;
	memset(out, 0, sizeof(*out));

	XarArchive *ar = calloc(1, sizeof(*ar));
	if (!ar)
		return false;

	bool ok = false;
	if (xar_read(ar, path) == XAR_OK)
	{
		uint32_t w = 0, h = 0;
		const uint32_t *px = NULL;
		if (xar_rodata_image(ar, key, &w, &h, &px) && w > 0 && h > 0)
		{
			size_t n = (size_t)w * (size_t)h;
			uint32_t *copy = malloc(n * sizeof(uint32_t));
			if (copy)
			{
				const uint8_t *src = (const uint8_t *)px; /* R,G,B,A in .rodata */
				for (size_t i = 0; i < n; i++) {
					uint8_t r = src[i * 4 + 0];
					uint8_t g = src[i * 4 + 1];
					uint8_t b = src[i * 4 + 2];
					uint8_t a = src[i * 4 + 3];
					/* UI framebuffer: 0xAARRGGBB */
					copy[i] = ((uint32_t)a << 24) | ((uint32_t)r << 16) |
					          ((uint32_t)g << 8)  | (uint32_t)b;
				}
				out->width  = w;
				out->height = h;
				out->pixels = copy;
				ok = true;
			}
		}
		xar_archive_free(ar);
	}
	free(ar);
	return ok;
}

bool xeno_mods_rescan(void)
{
    s_mod_count = 0;

    char mod_names[XENO_RUNTIME_MOD_MAX][XENO_RUNTIME_PATH_MAX];
    int  file_count = 0;

#ifdef _WIN64
    char pattern[XENO_RUNTIME_PATH_MAX];
    int pattern_length = snprintf(pattern, sizeof(pattern), "%s\\*.xar", s_mods_dir);
    if (pattern_length < 0 || (size_t)pattern_length >= sizeof(pattern))
        return false;

    struct _finddata_t entry;
    intptr_t search = _findfirst(pattern, &entry);
    if (search == -1)
        return (errno == ENOENT);

    do {
        if (entry.attrib & _A_SUBDIR) continue;
        if (file_count >= XENO_RUNTIME_MOD_MAX) {
            _findclose(search);
            return false;
        }
        snprintf(mod_names[file_count++], XENO_RUNTIME_PATH_MAX, "%s", entry.name);
        errno = 0;
    } while (_findnext(search, &entry) == 0);
    int search_error = errno;
    _findclose(search);
    if (search_error != 0 && search_error != ENOENT)
        return false;
#else
    DIR *directory = opendir(s_mods_dir);
    if (!directory)
        return (errno == ENOENT);

    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        size_t name_length = strlen(entry->d_name);
        if (name_length <= 4 ||
            strcmp(entry->d_name + name_length - 4, ".xar") != 0)
            continue;

        char full_path[XENO_RUNTIME_PATH_MAX];
        int path_length = snprintf(full_path, sizeof(full_path), "%s/%s",
                                   s_mods_dir, entry->d_name);
        if (path_length < 0 || (size_t)path_length >= sizeof(full_path)) {
            closedir(directory);
            return false;
        }
        struct stat status;
        if (stat(full_path, &status) != 0 || !S_ISREG(status.st_mode))
            continue;
        if (file_count >= XENO_RUNTIME_MOD_MAX) {
            closedir(directory);
            return false;
        }
        snprintf(mod_names[file_count++], XENO_RUNTIME_PATH_MAX, "%s",
                 entry->d_name);
    }
    closedir(directory);
#endif

    char *sorted_names[XENO_RUNTIME_MOD_MAX];
    for (int i = 0; i < file_count; i++)
        sorted_names[i] = mod_names[i];
    qsort(sorted_names, (size_t)file_count, sizeof(sorted_names[0]),
          compare_mod_names);

    for (int i = 0; i < file_count; i++) {
        char path[XENO_RUNTIME_PATH_MAX];
        int path_length = snprintf(path, sizeof(path), "%s/%s",
                                   s_mods_dir, sorted_names[i]);
        if (path_length < 0 || (size_t)path_length >= sizeof(path))
            continue;

        XarArchive ar;
        if (xar_read(&ar, path) != XAR_OK)
            continue;
        if (!valid_mod_name(ar.manifest.name)) {
            xar_archive_free(&ar);
            continue;
        }

        XenoModInfo *m = &s_mods[s_mod_count++];
        memset(m, 0, sizeof(*m));
        snprintf(m->filename, sizeof(m->filename), "%s", sorted_names[i]);
        snprintf(m->path, sizeof(m->path), "%s", path);
        snprintf(m->name, sizeof(m->name), "%s", ar.manifest.name);
        snprintf(m->version, sizeof(m->version), "%s",
                 ar.manifest.version[0] ? ar.manifest.version : "");
        snprintf(m->author, sizeof(m->author), "%s", ar.manifest.author);
		snprintf(m->description, sizeof(m->description), "%s", ar.manifest.description);
		mod_images_prode_all(&ar, m);

        m->enabled = true;
        m->loaded  = false;
        xar_archive_free(&ar);
    }

    mods_apply_enabled_file();
    return true;
}

/* ── load / run enabled ────────────────────────────────────────── */

bool xeno_mods_load_enabled(void)
{
    for (int i = 0; i < s_mod_count; i++) {
        if (!s_mods[i].enabled)
            continue;
        if (mod_is_loaded(s_mods[i].name)) {
            s_mods[i].loaded = true;
            continue;
        }
        char loading[XENO_RUNTIME_MOD_MAX][XAR_MAX_NAME] = {{0}};
        if (!load_mod_archive(s_mods_dir, s_mods[i].path, loading, 0))
            return false;
        s_mods[i].loaded = true;
    }
    return true;
}

bool xeno_mods_run_enabled(void)
{
    for (int i = 0; i < s_mod_count; i++) {
        if (!s_mods[i].enabled || !s_mods[i].loaded)
            continue;
        if (!mod_is_loaded(s_mods[i].name))
            continue;

        /* Skip pure libraries if your run_mod errors without @Mod:
         * look up module metadata.has_mod if you expose it. */
        fprintf(stderr, "[XenoScript] running mod '%s'\n", s_mods[i].name);
        XenoResult r = xeno_vm_run_mod(&s_vm, s_mods[i].name);
        fprintf(stderr, "[XenoScript] run_mod '%s' -> %d\n",
                s_mods[i].name, (int)r);
        if (r != XENO_OK) {
            fprintf(stderr, "[XenoScript] mod '%s' failed: ", s_mods[i].name);
            xeno_vm_print_error(&s_vm);
            return false;
        }
    }
    return true;
}


bool xeno_mod_load_icon(int i, XenoModImage *out)
{
	if (out) memset(out, 0, sizeof(*out));
	if (i < 0 || i >= s_mod_count || !s_mods[i].icon.present)
		return false;
	return mod_image_load(s_mods[i].path, XAR_RODATA_KEY_ICON, out);
}

bool xeno_mod_load_logo(int i, XenoModImage *out)
{
	if (out) memset(out, 0, sizeof(*out));
	if (i < 0 || i >= s_mod_count || !s_mods[i].logo.present)
		return false;
	return mod_image_load(s_mods[i].path, XAR_RODATA_KEY_LOGO, out);
}

/* n is 0-based, 0 <= n < screenshot_count */
bool xeno_mod_load_screenshot(int i, int n, XenoModImage *out)
{
    if (out) memset(out, 0, sizeof(*out));
    if (i < 0 || i >= s_mod_count || n < 0 || n >= s_mods[i].screenshot_count)
        return false;
    char key[XAR_RODATA_KEY];
    snprintf(key, sizeof(key), XAR_RODATA_KEY_SCREENSHOT_FMT, n + 1);
    return mod_image_load(s_mods[i].path, key, out);
}

void xeno_mod_image_free(XenoModImage *img)
{
    if (!img) return;
    free(img->pixels);
    memset(img, 0, sizeof(*img));
}

bool xeno_runtime_init(void)
{
    xeno_vm_init(&s_vm);
    s_vm_initialized = true;

    items_registry_init();

    int print_param_kind[] = { TYPE_ANY };
    if (xeno_register_fn_typed(&s_vm, "print", xeno_host_print,
                               TYPE_VOID, 1, print_param_kind) < 0) {
        xeno_runtime_shutdown();
        return false;
    }
    stdlib_register_host_fns(&s_vm);
    glyphborn_register_host_fns(&s_vm);
    xeno_vm_load_stdlib(&s_vm);

    char executable_dir[XENO_RUNTIME_PATH_MAX];
    if (!platform_get_executable_directory(executable_dir, sizeof(executable_dir))) {
        xeno_runtime_shutdown();
        return false;
    }

    int n = snprintf(s_mods_dir, sizeof(s_mods_dir), "%s/mods", executable_dir);
    if (n < 0 || (size_t)n >= sizeof(s_mods_dir)) {
        xeno_runtime_shutdown();
        return false;
    }

    char mods_search_path[XENO_RUNTIME_PATH_MAX];
    snprintf(mods_search_path, sizeof(mods_search_path), "%s/", s_mods_dir);
    xeno_vm_set_mod_path(&s_vm, mods_search_path);

    /* List for menus; no bytecode in the VM yet */
    if (!xeno_mods_rescan()) {
        fprintf(stderr, "[XenoScript] mod rescan failed\n");
        /* non-fatal if you prefer: still boot with empty list */
    }
    return true;
}

void xeno_runtime_shutdown(void)
{
    if (s_vm_initialized) {
        xeno_vm_free(&s_vm);
        s_vm_initialized = false;
    }
    s_mod_count = 0;
}

#else

int xeno_mod_count(void) { return 0; }
const XenoModInfo *xeno_mod_at(int i) { (void)i; return NULL; }
bool xeno_mod_set_enabled(int i, bool on) { (void)i; (void)on; return false; }
bool xeno_mods_rescan(void) { return true; }
bool xeno_mods_load_enabled(void) { return true; }
bool xeno_mods_run_enabled(void) { return true; }
bool xeno_mod_load_icon(int i, XenoModImage *out) { (void)i; if (out) memset(out, 0, sizeof(*out)); return false; }
bool xeno_mod_load_logo(int i, XenoModImage *out) { (void)i; if (out) memset(out, 0, sizeof(*out)); return false; }
bool xeno_mod_load_screenshot(int i, int n, XenoModImage *out) { (void)i; (void)n; if (out) memset(out, 0, sizeof(*out)); return false; }
void xeno_mod_image_free(XenoModImage *img) { (void)img; }
bool xeno_runtime_init(void) { return true; }
void xeno_runtime_shutdown(void) { }

#endif