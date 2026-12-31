#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "discord/discord_ipc_platform.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

static HANDLE g_pipe = INVALID_HANDLE_VALUE;

bool discord_plat_connect(void) {
	for (int i = 0; i < 10; i++) {
		char path[64];
		snprintf(path, sizeof(path), "\\\\?\\pipe\\discord-ipc-%d", i);

		HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (h == INVALID_HANDLE_VALUE) continue;

		/* PIPE_NOWAIT: ReadFile/WriteFile return immediately */
		DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
		if (!SetNamedPipeHandleState(h, &mode, NULL, NULL)) {
			CloseHandle(h);
			continue;
		}
		g_pipe = h;
		return true;
	}
	return false;
}

ptrdiff_t discord_plat_read(void *buf, size_t cap) {
	if (cap == 0) return 0;
	DWORD got = 0;
	if (ReadFile(g_pipe, buf, (DWORD)cap, &got, NULL)) return (ptrdiff_t)got;
	return GetLastError() == ERROR_NO_DATA ? 0 : -1;  /* NO_DATA = empty */
}

ptrdiff_t discord_plat_write(const void *buf, size_t len) {
	DWORD written = 0;
	if (!WriteFile(g_pipe, buf, (DWORD)len, &written, NULL)) return -1;
	return (ptrdiff_t)written;
}

void discord_plat_close(void) {
	if (g_pipe != INVALID_HANDLE_VALUE) CloseHandle(g_pipe);
	g_pipe = INVALID_HANDLE_VALUE;
}

uint32_t discord_plat_pid(void)    { return GetCurrentProcessId(); }
uint64_t discord_plat_millis(void) { return GetTickCount64(); }

static bool set_value(const char *subkey, const char *name, const void *data, DWORD bytes, bool wide) {
	HKEY key;
	if (RegCreateKeyExA(HKEY_CURRENT_USER, subkey, 0, NULL, 0, KEY_SET_VALUE,
	                    NULL, &key, NULL) != ERROR_SUCCESS) return false;

	LSTATUS st = wide
		? RegSetValueExW(key, NULL, 0, REG_SZ, data, bytes)
		: RegSetValueExA(key, name, 0, REG_SZ, data, bytes);
	RegCloseKey(key);
	return st == ERROR_SUCCESS;
}

bool discord_plat_register(const char *client_id, const char *app_name) {
	wchar_t command[MAX_PATH + 3] = L"\"";
	DWORD n = GetModuleFileNameW(NULL, command + 1, MAX_PATH);
	if (n == 0 || n >= MAX_PATH) return false;
	wcscat(command, L"\"");

	char root[96], shell[128], title[160];
	snprintf(root, sizeof(root), "Software\\Classes\\discord-%s", client_id);
	snprintf(shell, sizeof(shell), "%s\\shell\\open\\command", root);
	snprintf(title, sizeof(title), "URL:%s", app_name);

	return set_value(root, NULL, title, (DWORD)strlen(title) + 1, false)
	    && set_value(root, "URL Protocol", "", 1, false)
	    && set_value(shell, NULL, command, (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)), true);
}
