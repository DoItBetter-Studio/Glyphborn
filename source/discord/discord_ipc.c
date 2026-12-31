#include "discord/discord_ipc.h"
#include "discord/discord_ipc_platform.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { OP_HANDSHAKE, OP_FRAME, OP_CLOSE, OP_PING, OP_PONG };
enum { ST_OFF, ST_DISCONNECTED, ST_HANDSHAKING, ST_READY };

#define RX_CAP        (64 * 1024)
#define TX_CAP        (16 * 1024)
#define ACTIVITY_CAP  4096
#define EVENT_CAP     16
#define FIELD_MAX     128
#define RETRY_MS      5000
#define HANDSHAKE_MS  10000
#define PRESENCE_MS   4000   /* Discord allows about 5 updates per 20 s */

static struct {
	int      state;
	char     client_id[32];
	uint8_t  rx[RX_CAP + 1];
	size_t   rx_len;
	uint8_t  tx[TX_CAP];
	size_t   tx_len;
	char     activity[ACTIVITY_CAP];  /* empty = no presence */
	bool     dirty;
	uint64_t next_connect, handshake_deadline, next_presence;
	uint32_t nonce;
	DiscordEvent events[EVENT_CAP];
	int      ev_head, ev_count;
} d;

/* ---------- JSON writing ---------- */

typedef struct { char *buf; size_t cap, len; bool ok; } Str;

static void add(Str *s, const char *fmt, ...) {
	if (!s->ok) return;
	va_list args;
	va_start(args, fmt);
	int n = vsnprintf(s->buf + s->len, s->cap - s->len, fmt, args);
	va_end(args);
	if (n < 0 || (size_t)n >= s->cap - s->len) s->ok = false;
	else s->len += (size_t)n;
}

static void add_quoted(Str *s, const char *text) {
	size_t n = strlen(text);
	if (n > FIELD_MAX) {
		n = FIELD_MAX;
		while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) n--; /* keep UTF-8 whole */
	}
	add(s, "\"");
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)text[i];
		if (c == '"' || c == '\\') add(s, "\\%c", c);
		else if (c < 0x20)         add(s, "\\u%04x", c);
		else                       add(s, "%c", c);
	}
	add(s, "\"");
}

static void comma(Str *s) {
	if (s->len && s->buf[s->len - 1] != '{') add(s, ",");
}

/* Discord rejects strings shorter than 2, so those are left out */
static bool usable(const char *v) { return v && v[0] && v[1]; }

static void field(Str *s, const char *key, const char *value) {
	if (!usable(value)) return;
	comma(s);
	add(s, "\"%s\":", key);
	add_quoted(s, value);
}

static bool build_activity(const DiscordPresence *p, char *out, size_t cap) {
	Str s = { out, cap, 0, true };
	add(&s, "{");
	field(&s, "details", p->details);
	field(&s, "state", p->state);

	if (p->start_timestamp > 0) {
		comma(&s);
		add(&s, "\"timestamps\":{\"start\":%lld}", (long long)p->start_timestamp);
	}
	if (usable(p->large_image) || usable(p->small_image)) {
		comma(&s);
		add(&s, "\"assets\":{");
		field(&s, "large_image", p->large_image);
		field(&s, "large_text", p->large_text);
		field(&s, "small_image", p->small_image);
		field(&s, "small_text", p->small_text);
		add(&s, "}");
	}
	if (usable(p->party_id)) {
		comma(&s);
		add(&s, "\"party\":{");
		field(&s, "id", p->party_id);
		comma(&s);
		add(&s, "\"privacy\":%d", p->party_public ? 1 : 0);
		if (p->party_current > 0 && p->party_max > 0) {
			int max = p->party_max < p->party_current ? p->party_current : p->party_max;
			add(&s, ",\"size\":[%d,%d]", p->party_current, max);
		}
		add(&s, "}");

		if (usable(p->join_secret)) {
			comma(&s);
			add(&s, "\"secrets\":{");
			field(&s, "join", p->join_secret);
			add(&s, "}");
		}
	}
	comma(&s);
	add(&s, "\"instance\":true}");
	return s.ok;
}

/* ---------- JSON reading (just enough) ---------- */

static const char *skip_ws(const char *p) {
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
	return p;
}

static const char *skip_string(const char *p) {
	for (p++; *p; p++) {
		if (*p == '\\' && p[1]) p++;
		else if (*p == '"') return p + 1;
	}
	return p;
}

static const char *skip_value(const char *p) {
	int depth = 0;
	while (*p) {
		if (*p == '"') {
			p = skip_string(p);
			if (!depth) return p;
			continue;
		}
		if (*p == '{' || *p == '[') depth++;
		else if (*p == '}' || *p == ']') {
			if (!depth) return p;
			if (!--depth) return p + 1;
		} else if (*p == ',' && !depth) return p;
		p++;
	}
	return p;
}

/* Direct member lookup in an object, so nested keys can't be confused */
static const char *json_get(const char *obj, const char *key) {
	if (!obj) return NULL;
	obj = skip_ws(obj);
	if (*obj != '{') return NULL;

	size_t klen = strlen(key);
	const char *p = skip_ws(obj + 1);
	while (*p == '"') {
		const char *name = p + 1;
		const char *end = skip_string(p);
		p = skip_ws(end);
		if (*p != ':') return NULL;
		p = skip_ws(p + 1);
		if ((size_t)(end - name) == klen + 1 && memcmp(name, key, klen) == 0) return p;
		p = skip_ws(skip_value(p));
		if (*p != ',') break;
		p = skip_ws(p + 1);
	}
	return NULL;
}

static bool hex4(const char *p, uint32_t *out) {
	uint32_t v = 0;
	for (int i = 0; i < 4; i++) {
		char c = p[i];
		if      (c >= '0' && c <= '9') v = v * 16 + (uint32_t)(c - '0');
		else if (c >= 'a' && c <= 'f') v = v * 16 + (uint32_t)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F') v = v * 16 + (uint32_t)(c - 'A' + 10);
		else return false;
	}
	*out = v;
	return true;
}

static void json_string(const char *v, char *out, size_t cap) {
	size_t n = 0;
	out[0] = '\0';
	if (!v || *v != '"') return;

	for (v++; *v && *v != '"'; v++) {
		uint32_t cp = (unsigned char)*v;
		bool raw = true;

		if (cp == '\\' && v[1]) {
			char e = *++v;
			raw = false;
			if (e == 'n') cp = '\n';
			else if (e == 't') cp = '\t';
			else if (e == 'r') cp = '\r';
			else if (e == 'b') cp = '\b';
			else if (e == 'f') cp = '\f';
			else if (e == 'u') {
				uint32_t lo;
				if (!hex4(v + 1, &cp)) break;
				v += 4;
				if (cp >= 0xD800 && cp < 0xDC00 && v[1] == '\\' && v[2] == 'u' &&
				    hex4(v + 3, &lo) && lo >= 0xDC00 && lo < 0xE000) {
					cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
					v += 6;
				}
			} else cp = (unsigned char)e;
		}

		char u[4];
		size_t len;
		if (raw || cp < 0x80) { u[0] = (char)cp; len = 1; }
		else if (cp < 0x800) {
			u[0] = (char)(0xC0 | (cp >> 6));
			u[1] = (char)(0x80 | (cp & 0x3F)); len = 2;
		} else if (cp < 0x10000) {
			u[0] = (char)(0xE0 | (cp >> 12));
			u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
			u[2] = (char)(0x80 | (cp & 0x3F)); len = 3;
		} else {
			u[0] = (char)(0xF0 | (cp >> 18));
			u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
			u[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
			u[3] = (char)(0x80 | (cp & 0x3F)); len = 4;
		}
		if (n + len >= cap) break;
		memcpy(out + n, u, len);
		n += len;
	}
	out[n] = '\0';
}

/* ---------- framing ---------- */

static void put_le32(uint8_t *p, uint32_t v) {
	for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get_le32(const uint8_t *p) {
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool queue_frame(uint32_t op, const char *json, size_t len) {
	if (d.tx_len + 8 > TX_CAP || len > TX_CAP - d.tx_len - 8) return false;
	put_le32(d.tx + d.tx_len, op);
	put_le32(d.tx + d.tx_len + 4, (uint32_t)len);
	memcpy(d.tx + d.tx_len + 8, json, len);
	d.tx_len += 8 + len;
	return true;
}

static void disconnect(void) {
	discord_plat_close();
	d.state = ST_DISCONNECTED;
	d.rx_len = d.tx_len = 0;
	d.next_connect = discord_plat_millis() + RETRY_MS;
}

static bool flush(void) {
	while (d.tx_len > 0) {
		ptrdiff_t n = discord_plat_write(d.tx, d.tx_len);
		if (n < 0) return false;
		if (n == 0) break;  /* pipe full, try next frame */
		d.tx_len -= (size_t)n;
		memmove(d.tx, d.tx + n, d.tx_len);
	}
	return true;
}

/* ---------- incoming ---------- */

static DiscordEvent *push_event(DiscordEventType type) {
	if (d.ev_count == EVENT_CAP) return NULL;  /* full: drop the newest */
	DiscordEvent *e = &d.events[(d.ev_head + d.ev_count++) % EVENT_CAP];
	memset(e, 0, sizeof(*e));
	e->type = type;
	return e;
}

static void subscribe(const char *event) {
	char json[128];
	int n = snprintf(json, sizeof(json), "{\"cmd\":\"SUBSCRIBE\",\"evt\":\"%s\",\"nonce\":\"%u\"}",
	                 event, (unsigned)++d.nonce);
	queue_frame(OP_FRAME, json, (size_t)n);
}

static void handle_frame(uint32_t op, const char *json, size_t len) {
	DiscordEvent *e;

	if (op == OP_PING) { queue_frame(OP_PONG, json, len); return; }
	if (op == OP_CLOSE) {
		if ((e = push_event(DISCORD_EVENT_ERROR)))
			json_string(json_get(json, "message"), e->text, sizeof(e->text));
		disconnect();
		return;
	}
	if (op != OP_FRAME) return;

	char cmd[48], evt[48];
	json_string(json_get(json, "cmd"), cmd, sizeof(cmd));
	json_string(json_get(json, "evt"), evt, sizeof(evt));
	const char *data = json_get(json, "data");

	if (strcmp(evt, "ERROR") == 0) {
		if ((e = push_event(DISCORD_EVENT_ERROR)))
			json_string(json_get(data, "message"), e->text, sizeof(e->text));
		return;
	}
	if (strcmp(cmd, "DISPATCH") != 0) return;

	if (strcmp(evt, "READY") == 0) {
		d.state = ST_READY;
		subscribe("ACTIVITY_JOIN");
		subscribe("ACTIVITY_JOIN_REQUEST");
		d.dirty = d.activity[0] != '\0';  /* restore after reconnect */
		push_event(DISCORD_EVENT_READY);
	} else if (strcmp(evt, "ACTIVITY_JOIN") == 0) {
		if ((e = push_event(DISCORD_EVENT_JOIN)))
			json_string(json_get(data, "secret"), e->text, sizeof(e->text));
	} else if (strcmp(evt, "ACTIVITY_JOIN_REQUEST") == 0) {
		const char *user = json_get(data, "user");
		if ((e = push_event(DISCORD_EVENT_JOIN_REQUEST))) {
			json_string(json_get(user, "id"), e->user_id, sizeof(e->user_id));
			json_string(json_get(user, "username"), e->username, sizeof(e->username));
		}
	}
}

static void parse_frames(void) {
	while (d.rx_len >= 8) {
		uint32_t op  = get_le32(d.rx);
		uint32_t len = get_le32(d.rx + 4);
		if (len > RX_CAP - 8) { disconnect(); return; }
		size_t total = 8 + (size_t)len;
		if (d.rx_len < total) return;

		uint8_t saved = d.rx[total];
		d.rx[total] = '\0';
		handle_frame(op, (const char *)d.rx + 8, len);
		if (d.state == ST_DISCONNECTED) return;
		d.rx[total] = saved;

		d.rx_len -= total;
		memmove(d.rx, d.rx + total, d.rx_len);
	}
}

/* ---------- public API ---------- */

bool discord_ipc_init(const char *client_id) {
	if (!client_id || !*client_id || strlen(client_id) >= sizeof(d.client_id)) return false;
	for (const char *c = client_id; *c; c++)
		if (*c < '0' || *c > '9') return false;

	discord_ipc_shutdown();
	memset(&d, 0, sizeof(d));
	strcpy(d.client_id, client_id);
	d.state = ST_DISCONNECTED;
	return true;
}

bool discord_ipc_register(const char *client_id, const char *app_name) {
	if (!client_id || !*client_id || strlen(client_id) >= 32 || !app_name) return false;
	for (const char *c = client_id; *c; c++)
		if (*c < '0' || *c > '9') return false;
	return discord_plat_register(client_id, app_name);
}

void discord_ipc_set_presence(const DiscordPresence *presence) {
	if (d.state == ST_OFF || !presence) return;
	char next[ACTIVITY_CAP];
	if (!build_activity(presence, next, sizeof(next))) return;
	if (strcmp(next, d.activity) == 0) return;
	strcpy(d.activity, next);
	d.dirty = true;
}

void discord_ipc_update_presence(const char *details, const char *icon, const char *icon_text, int64_t start_timestamp) {
	discord_ipc_set_presence(&(DiscordPresence){
		.details = details,
		.large_image = "glyphborn",
		.large_text = "Glyphborn",
		.small_image = icon,
		.small_text = icon_text,
	    .start_timestamp = start_timestamp,
	});
}

void discord_ipc_clear_presence(void) {
	if (d.state == ST_OFF || !d.activity[0]) return;
	d.activity[0] = '\0';
	d.dirty = true;
}

void discord_ipc_update(void) {
	if (d.state == ST_OFF) return;
	uint64_t now = discord_plat_millis();

	if (d.state == ST_DISCONNECTED) {
		if (now < d.next_connect) return;
		if (!discord_plat_connect()) { d.next_connect = now + RETRY_MS; return; }

		char hello[96];
		int n = snprintf(hello, sizeof(hello), "{\"v\":1,\"client_id\":\"%s\"}", d.client_id);
		queue_frame(OP_HANDSHAKE, hello, (size_t)n);
		d.state = ST_HANDSHAKING;
		d.handshake_deadline = now + HANDSHAKE_MS;
		if (!flush()) { disconnect(); return; }
	}

	/* bounded, so a chatty pipe can't stall a frame */
	for (int i = 0; i < 8; i++) {
		ptrdiff_t n = discord_plat_read(d.rx + d.rx_len, RX_CAP - d.rx_len);
		if (n < 0) { disconnect(); return; }
		if (n == 0) break;
		d.rx_len += (size_t)n;
		parse_frames();
		if (d.state == ST_DISCONNECTED) return;
	}

	if (d.state == ST_HANDSHAKING && now >= d.handshake_deadline) { disconnect(); return; }

	if (d.state == ST_READY && d.dirty && now >= d.next_presence) {
		char json[ACTIVITY_CAP + 160];
		int n = snprintf(json, sizeof(json),
		                 "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%u,\"activity\":%s},\"nonce\":\"%u\"}",
		                 (unsigned)discord_plat_pid(), d.activity[0] ? d.activity : "null",
		                 (unsigned)++d.nonce);
		if (queue_frame(OP_FRAME, json, (size_t)n)) {
			d.dirty = false;
			d.next_presence = now + PRESENCE_MS;
		}
	}

	if (!flush()) disconnect();
}

bool discord_ipc_poll(DiscordEvent *out) {
	if (!out || d.ev_count == 0) return false;
	*out = d.events[d.ev_head];
	d.ev_head = (d.ev_head + 1) % EVENT_CAP;
	d.ev_count--;
	return true;
}

void discord_ipc_reply(const char *user_id, bool accept) {
	if (d.state != ST_READY || !usable(user_id)) return;
	char json[512];
	Str s = { json, sizeof(json), 0, true };
	add(&s, "{\"cmd\":\"%s\",\"args\":{\"user_id\":",
	    accept ? "SEND_ACTIVITY_JOIN_INVITE" : "CLOSE_ACTIVITY_REQUEST");
	add_quoted(&s, user_id);
	add(&s, "},\"nonce\":\"%u\"}", (unsigned)++d.nonce);
	if (s.ok) queue_frame(OP_FRAME, json, s.len);
}

void discord_ipc_shutdown(void) {
	if (d.state == ST_OFF) return;
	discord_plat_close();  /* Discord drops the presence when the pipe closes */
	d.state = ST_OFF;
}