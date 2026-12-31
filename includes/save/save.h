#ifndef SAVE_H
#define SAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ============================================================
 *  Glyphborn Save System — Platform + Serialization Foundation
 *  -----------------------------------------------------------
 *  Three-file layout:
 *    save.h            (this file)
 *    linux_save.c
 *    windows_save.c
 *
 *  Higher-level modules (world_save.c, npc_save.c, etc.)
 *  should only ever call the functions declared here.
 * ============================================================ */

#define SAVE_MAX_PATH 512

bool save_get_base_directory(char *out, size_t capacity);
bool save_create_directory(const char *path);
bool save_path_exists(const char *path);
bool save_is_directory(const char *path);

static inline void save_path_join(char *out, size_t capacity, const char *a, const char *b)
{
	if (!out || capacity == 0) return;
	
	out[0] = '\0';
	if (!a || !b) return;

	size_t len_a = strlen(a);

	if (len_a >= capacity)
	{
		strncpy(out, a, capacity - 1);
		out[capacity - 1] = '\0';
		return;
	}
	memcpy(out, a, len_a) + 1;

	bool needs_sep = (len_a > 0 && a[len_a - 1] != '/' && a[len_a - 1] != '\\');

	if (needs_sep)
	{
		if (len_a + 1 >= capacity) return;
#ifdef _WIN32
		out[len_a] = '\\';
#else
		out[len_a] = '/';
#endif
		out[len_a + 1] = '\0';
		len_a++;
	}

	while (*b == '/' || *b == '\\') b++;

	size_t remaining = capacity - len_a - 1;
	strncpy(out + len_a, b, remaining);
	out[capacity - 1] = '\0';
}

static inline bool save_ensure_directory(const char *path)
{
	if (!path || path[0] == '\0') return false;
	if (save_is_directory(path)) return true;
}

#endif // !SAVE_H