#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include <time.h>
#include <unistd.h>

#include "notify.h"

#define NOTIFY_NAME "org.freedesktop.Notifications"
#define NOTIFY_PATH "/org/freedesktop/Notifications"
#define NOTIFY_ACTIONS 16

struct notify {
	sd_bus *bus;
	sd_bus_slot *slot;
	struct state *st;
	void (*changed)(void *);
	void *data;
};

static int sender_exe(sd_bus_message *m, char *exe, size_t size) {
	sd_bus_creds *c = NULL;
	pid_t pid;
	char path[64];
	exe[0] = '\0';
	if (sd_bus_query_sender_creds(m, SD_BUS_CREDS_PID, &c) < 0 ||
	    sd_bus_creds_get_pid(c, &pid) < 0) {
		sd_bus_creds_unref(c);
		return -1;
	}
	sd_bus_creds_unref(c);
	snprintf(path, sizeof(path), "/proc/%d/exe", (int)pid);
	ssize_t n = readlink(path, exe, size - 1);
	if (n < 0) {
		exe[0] = '\0';
		return -1;
	}
	exe[n] = '\0';
	return 0;
}

static int read_hints(sd_bus_message *m, int *critical, int *weight,
                      char *color, size_t csize) {
	int r = sd_bus_message_enter_container(m, 'a', "{sv}");
	if (r < 0)
		return r;
	while ((r = sd_bus_message_enter_container(m, 'e', "sv")) > 0) {
		const char *key, *contents;
		char type;
		if ((r = sd_bus_message_read(m, "s", &key)) < 0 ||
		    (r = sd_bus_message_peek_type(m, &type, &contents)) < 0)
			return r;
		if ((r = sd_bus_message_enter_container(m, 'v', contents)) < 0)
			return r;
		if (!strcmp(key, "urgency") && !strcmp(contents, "y")) {
			uint8_t u;
			if ((r = sd_bus_message_read(m, "y", &u)) < 0)
				return r;
			*critical = u >= 2;
		} else if (!strcmp(key, "x-tundra-weight") && !strcmp(contents, "i")) {
			int32_t w;
			if ((r = sd_bus_message_read(m, "i", &w)) < 0)
				return r;
			*weight = w < 0                   ? 0
			          : w > POLICY_WEIGHT_MAX ? POLICY_WEIGHT_MAX + 1
			                                  : w;
		} else if (!strcmp(key, "x-tundra-color") && !strcmp(contents, "s")) {
			const char *s;
			if ((r = sd_bus_message_read(m, "s", &s)) < 0)
				return r;
			snprintf(color, csize, "%s", s);
		} else if ((r = sd_bus_message_skip(m, contents)) < 0) {
			return r;
		}
		if ((r = sd_bus_message_exit_container(m)) < 0 ||
		    (r = sd_bus_message_exit_container(m)) < 0)
			return r;
	}
	if (r < 0)
		return r;
	return sd_bus_message_exit_container(m);
}

static int on_notify(sd_bus_message *m, void *data, sd_bus_error *e) {
	struct notify *n = data;
	const char *app, *icon, *summary, *body;
	const char *actions[NOTIFY_ACTIONS];
	char exe[PATH_MAX], color[POLICY_NAME_MAX] = "";
	uint32_t replaces;
	int32_t expire;
	int critical = 0, weight = -1, nactions = 0, r;
	(void)e;
	if ((r = sd_bus_message_read(m, "susss", &app, &replaces, &icon, &summary,
	                             &body)) < 0 ||
	    (r = sd_bus_message_enter_container(m, 'a', "s")) < 0)
		return r;
	const char *s;
	while ((r = sd_bus_message_read(m, "s", &s)) > 0)
		if (nactions < NOTIFY_ACTIONS)
			actions[nactions++] = s;
	if (r < 0 || (r = sd_bus_message_exit_container(m)) < 0 ||
	    (r = read_hints(m, &critical, &weight, color, sizeof(color))) < 0 ||
	    (r = sd_bus_message_read(m, "i", &expire)) < 0)
		return r;
	sender_exe(m, exe, sizeof(exe));
	struct dbus_notice d = {exe[0] ? exe : NULL,
	                        sd_bus_message_get_sender(m),
	                        summary,
	                        body,
	                        color[0] ? color : NULL,
	                        replaces,
	                        critical,
	                        weight,
	                        expire,
	                        actions,
	                        nactions & ~1};
	unsigned id = state_dbus(n->st, &d);
	if (id)
		n->changed(n->data);
	return sd_bus_reply_method_return(m, "u", id);
}

static int on_close(sd_bus_message *m, void *data, sd_bus_error *e) {
	struct notify *n = data;
	struct acts acts = {.n = 0};
	uint32_t id;
	int r;
	(void)e;
	if ((r = sd_bus_message_read(m, "u", &id)) < 0)
		return r;
	if (state_close(n->st, id, &acts) == 0) {
		for (int i = 0; i < acts.n; i++)
			notify_emit(n, &acts.a[i]);
		n->changed(n->data);
	}
	return sd_bus_reply_method_return(m, "");
}

static int on_caps(sd_bus_message *m, void *data, sd_bus_error *e) {
	sd_bus_message *reply = NULL;
	int r;
	(void)data, (void)e;
	if ((r = sd_bus_message_new_method_return(m, &reply)) < 0)
		return r;
	r = sd_bus_message_append(reply, "as", 2, "body", "actions");
	if (r >= 0)
		r = sd_bus_send(NULL, reply, NULL);
	sd_bus_message_unref(reply);
	return r;
}

static int on_info(sd_bus_message *m, void *data, sd_bus_error *e) {
	(void)data, (void)e;
	return sd_bus_reply_method_return(m, "ssss", "tundra-flare", "Tundra OS",
	                                  TUNDRA_FLARE_VERSION, "1.2");
}

static const sd_bus_vtable vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", on_notify,
                  SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("CloseNotification", "u", "", on_close,
                  SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetCapabilities", "", "as", on_caps,
                  SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetServerInformation", "", "ssss", on_info,
                  SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
    SD_BUS_SIGNAL("ActionInvoked", "us", 0),
    SD_BUS_VTABLE_END};

struct notify *notify_open(struct state *st, void (*changed)(void *),
                           void *data) {
	struct notify *n = calloc(1, sizeof(*n));
	if (!n)
		return NULL;
	n->st = st;
	n->changed = changed;
	n->data = data;
	char address[512];
	const char *env = getenv("DBUS_SESSION_BUS_ADDRESS");
	const char *run = getenv("XDG_RUNTIME_DIR");
	if (env && *env)
		snprintf(address, sizeof(address), "%s", env);
	else
		snprintf(address, sizeof(address), "unix:path=%s/bus", run ? run : "");
	if (sd_bus_new(&n->bus) < 0 || sd_bus_set_address(n->bus, address) < 0 ||
	    sd_bus_set_bus_client(n->bus, 1) < 0 || sd_bus_start(n->bus) < 0 ||
	    sd_bus_add_object_vtable(n->bus, &n->slot, NOTIFY_PATH, NOTIFY_NAME,
	                             vtable, n) < 0 ||
	    sd_bus_request_name(n->bus, NOTIFY_NAME, 0) < 0) {
		fprintf(stderr, "tundra-flare: cannot serve %s\n", NOTIFY_NAME);
		notify_free(n);
		return NULL;
	}
	return n;
}

void notify_free(struct notify *n) {
	if (!n)
		return;
	sd_bus_slot_unref(n->slot);
	sd_bus_flush_close_unref(n->bus);
	free(n);
}

int notify_fd(struct notify *n) { return sd_bus_get_fd(n->bus); }

int notify_wait_ms(struct notify *n) {
	uint64_t usec;
	struct timespec t;
	if (sd_bus_get_timeout(n->bus, &usec) < 0 || usec == UINT64_MAX)
		return -1;
	clock_gettime(CLOCK_MONOTONIC, &t);
	uint64_t now = (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
	return usec <= now ? 0 : (int)((usec - now) / 1000) + 1;
}

void notify_process(struct notify *n) {
	while (sd_bus_process(n->bus, NULL) > 0)
		;
}

void notify_emit(struct notify *n, const struct act *a) {
	if (a->kind == ACT_DBUS_CLOSED)
		sd_bus_emit_signal(n->bus, NOTIFY_PATH, NOTIFY_NAME,
		                   "NotificationClosed", "uu", a->src, a->reason);
	else if (a->kind == ACT_DBUS_ACTION)
		sd_bus_emit_signal(n->bus, NOTIFY_PATH, NOTIFY_NAME, "ActionInvoked",
		                   "us", a->src, a->key);
}
