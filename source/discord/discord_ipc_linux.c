#define _POSIX_C_SOURCE 200809L  /* -std=c17 hides POSIX without this */

#include "discord/discord_ipc_platform.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int g_fd = -1;

static bool try_path(const char *path) {
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	if (strlen(path) >= sizeof(addr.sun_path)) return false;
	strcpy(addr.sun_path, path);

	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) return false;

	int flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
		connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
			close(fd);
			return false;
		}
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	g_fd = fd;
	return true;
}

bool discord_plat_connect(void) {
	const char *bases[] = {
		getenv("XDG_RUNTIME_DIR"), getenv("TMPDIR"), getenv("TMP"), getenv("TEMP"), "/tmp"
	};
	/* native, Flatpak, Flatpak Canary, Snap */
	const char *subs[] = {
		"", "app/com.discordapp.Discord/", "app/com.discordapp.DiscordCanary/", "snap.discord/"
	};

	for (size_t b = 0; b < sizeof(bases) / sizeof(bases[0]); b++) {
		if (!bases[b]) continue;
		for (size_t s = 0; s < sizeof(subs) / sizeof(subs[0]); s++) {
			for (int i = 0; i < 10; i++) {
				char path[512];
				snprintf(path, sizeof(path), "%s/%sdiscord-ipc-%d", bases[b], subs[s], i);
				if (try_path(path)) return true;
			}
		}
	}
	return false;
}

ptrdiff_t discord_plat_read(void *buf, size_t cap) {
	if (cap == 0) return 0;
	ssize_t n = recv(g_fd, buf, cap, 0);
	if (n > 0) return n;
	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
	return -1;
}

ptrdiff_t discord_plat_write(const void *buf, size_t len) {
	/* MSG_NOSIGNAL: a closed Discord must not SIGPIPE the game */
	ssize_t n = send(g_fd, buf, len, MSG_NOSIGNAL);
	if (n >= 0) return n;
	if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
	return -1;
}

void discord_plat_close(void) {
	if (g_fd >= 0) close(g_fd);
	g_fd = -1;
}

uint32_t discord_plat_pid(void) { return (uint32_t)getpid(); }

uint64_t discord_plat_millis(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void make_dirs(char *path) {
	for (char *p = path + 1; *p; p++) {
		if (*p != '/') continue;
		*p = '\0';
		mkdir(path, 0700);
		*p = '/';
	}
	mkdir(path, 0700);
}

bool discord_plat_register(const char *client_id, const char *app_name) {
	char exe[1024];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n <= 0) return false;
	exe[n] = '\0';

	const char *data = getenv("XDG_DATA_HOME");
	const char *home = getenv("HOME");
	char dir[1024];
	if (data && *data)  snprintf(dir, sizeof(dir), "%s/applications", data);
	else if (home)      snprintf(dir, sizeof(dir), "%s/.local/share/applications", home);
	else return false;
	make_dirs(dir);

	char name[64], scheme[64], path[1100];
	snprintf(name, sizeof(name), "discord-%s.desktop", client_id);
	snprintf(scheme, sizeof(scheme), "x-scheme-handler/discord-%s", client_id);
	snprintf(path, sizeof(path), "%s/%s", dir, name);

	FILE *f = fopen(path, "w");
	if (!f) return false;
	fprintf(f, "[Desktop Entry]\nType=Application\nName=%s\nExec=\"%s\"\n"
	           "NoDisplay=true\nMimeType=%s;\n", app_name, exe, scheme);
	if (fclose(f) != 0) return false;

	/* double fork: don't wait on xdg-mime and don't leave a zombie */
	pid_t pid = fork();
	if (pid == 0) {
		if (fork() == 0) {
			execlp("xdg-mime", "xdg-mime", "default", name, scheme, (char *)NULL);
			_exit(127);
		}
		_exit(0);
	}
	if (pid > 0) waitpid(pid, NULL, 0);
	return pid > 0;
}