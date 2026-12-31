#ifndef DISCORD_IPC_PLATFORM_H
#define DISCORD_IPC_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool      discord_plat_connect(void);
ptrdiff_t discord_plat_read(void *buf, size_t cap);        /* bytes, 0 = none yet, -1 = dead */
ptrdiff_t discord_plat_write(const void *buf, size_t len); /* bytes taken, -1 = dead */
void      discord_plat_close(void);
uint32_t  discord_plat_pid(void);
uint64_t  discord_plat_millis(void);                       /* monotonic */
bool      discord_plat_register(const char *client_id, const char *app_name);

#endif /* DISCORD_IPC_PLATFORM_H */