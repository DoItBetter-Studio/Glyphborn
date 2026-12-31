#ifndef DISCORD_IPC_H
#define DISCORD_IPC_H

#include <stdint.h>
#include <stdbool.h>

/* Every function is non-blocking. Call all of them from the same thread. */

typedef struct {
	const char *details;          /* 2..128 bytes, NULL to omit */
	const char *state;
	const char *large_image;      /* asset key from the developer portal */
	const char *large_text;
	const char *small_image;
	const char *small_text;
	int64_t     start_timestamp;  /* unix seconds, 0 to omit */

	/* Party: everyone in the same party/server must send the same id */
	const char *party_id;
	int         party_current;
	int         party_max;        /* <= 0 omits the size (and likely invites) */
	bool        party_public;     /* false = "Ask to Join" */

	/* Needs party_id, and must differ from it. Shared with joiners. */
	const char *join_secret;
} DiscordPresence;

typedef enum {
	DISCORD_EVENT_READY,
	DISCORD_EVENT_JOIN,           /* text = join secret */
	DISCORD_EVENT_JOIN_REQUEST,   /* user_id, username */
	DISCORD_EVENT_ERROR           /* text = message from Discord */
} DiscordEventType;

typedef struct {
	DiscordEventType type;
	char user_id[32];
	char username[128];
	char text[256];
} DiscordEvent;

/* Succeeds even if Discord is closed; it keeps retrying in update(). */
bool discord_ipc_init(const char *client_id);

/* Registers discord-<client_id>:// so invites can launch the game.
 * Optional, call once at startup. */
bool discord_ipc_register(const char *client_id, const char *app_name);

/* Cheap enough to call every frame: only changes are sent, rate limited. */
void discord_ipc_set_presence(const DiscordPresence *presence);
void discord_ipc_update_presence(const char *details, const char *icon, const char *icon_text, int64_t start_timestamp);  /* like set, but doesn't clear */
void discord_ipc_clear_presence(void);

/* Call once per frame. */
void discord_ipc_update(void);

/* Returns false when there are no more events. */
bool discord_ipc_poll(DiscordEvent *out);

/* Answer a DISCORD_EVENT_JOIN_REQUEST. */
void discord_ipc_reply(const char *user_id, bool accept);

void discord_ipc_shutdown(void);

#endif /* DISCORD_IPC_H */