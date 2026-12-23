#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "alerts.h"
#include "asks.h"
#include "cli.h"
#include "compositor.h"
#include "netd.h"
#include "notify.h"
#include "sandbox.h"
#include "screen.h"
#include "state.h"

#define POLICY_PATH "/etc/tundra/flare"
#define NETD_PATH "/run/tundra/network.socket"
#define BOREALIS_PATH "/usr/bin/tundra-borealis"
#define SESSION_NAME "tundra-icegate"
#define ASKPASS_PATH "/usr/bin/tundra-askpass"
#define COOLBOX_PATH "/usr/bin/coolbox"
#define ASKS_NAME "tundra-flare.socket"
#define FILE_MAX (1 << 16)

static struct {
	struct state st;
	struct netd netd;
	struct asks asks;
	struct notify *notify;
	int headless, dirty;
} f;

static const char *setting(const char *name, const char *fallback) {
#ifdef FLARE_TEST
	const char *v = getenv(name);
	if (v)
		return v;
#else
	(void)name;
#endif
	return fallback;
}

static int64_t now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void load_policy(struct policy *p) {
	const char *path = setting("FLARE_POLICY", POLICY_PATH);
	char *buf = malloc(FILE_MAX), err[128];
	FILE *in = buf ? fopen(path, "re") : NULL;
	size_t n = in ? fread(buf, 1, FILE_MAX, in) : 0;
	if (in)
		fclose(in);
	policy_default(p);
	if (buf && in && policy_parse(buf, n, p, err, sizeof(err)) < 0) {
		fprintf(stderr, "tundra-flare: %s: %s; the default policy instead\n",
		        path, err);
		policy_default(p);
	}
	free(buf);
}

static int admit(void) {
	struct peer_seen seen;
	struct peer_want want = {setting("FLARE_BOREALIS", BOREALIS_PATH),
	                         setting("FLARE_SESSION", SESSION_NAME), 0};
	const char *uid = setting("FLARE_SESSION_UID", NULL);
	int fd = peer_socket(getenv("WAYLAND_SOCKET"));
	enum peer_verdict v = PEER_NO_SOCKET;
	if (uid)
		want.session_uid = (uid_t)strtoul(uid, NULL, 10);
	if (fd >= 0)
		v = compositor_inspect(fd, &seen) < 0 ? PEER_UNREADABLE
		                                      : peer_judge(&seen, &want);
	if (v != PEER_OK) {
		fprintf(stderr, "tundra-flare: %s, refused\n", peer_why(v));
		return -1;
	}
	unsetenv("WAYLAND_SOCKET");
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	return fd;
}

static void changed(void *data) {
	(void)data;
	f.dirty = 1;
}

static void on_line(void *data, const char *line) {
	struct alert_msg m;
	(void)data;
	if (alerts_line(line, &m) < 0)
		return;
	if (m.kind == ALERT_NEW)
		state_alert(&f.st, &m);
	else
		state_alert_closed(&f.st, m.id);
	f.dirty = 1;
}

static void apply(const struct acts *acts);

static void on_ask(void *data, unsigned client, const struct ask *a) {
	struct acts acts = {.n = 0};
	(void)data;
	if (!state_ask(&f.st, client, a, &acts))
		asks_answer(&f.asks, client, NULL, 0);
	if (f.st.textless)
		fprintf(stderr,
		        "tundra-flare: no text to show what %s asks, cancelled\n",
		        a->who);
	apply(&acts);
	f.dirty = 1;
}

static void on_bar(void *data, unsigned client) {
	struct acts acts = {.n = 0};
	(void)data;
	if (!state_bar(&f.st, client, &acts))
		asks_answer(&f.asks, client, NULL, 0);
	apply(&acts);
	f.dirty = 1;
}

static void on_list(void *data, unsigned client, const struct wire_list *l) {
	struct acts acts = {.n = 0};
	(void)data;
	state_bar_list(&f.st, client, l, &acts);
	apply(&acts);
	f.dirty = 1;
}

static void on_note(void *data, const char *text) {
	(void)data;
	state_note(&f.st, f.asks.exes.coolbox, text);
	f.dirty = 1;
}

static void on_gone(void *data, unsigned client) {
	struct acts acts = {.n = 0};
	(void)data;
	state_ask_gone(&f.st, client, &acts);
	apply(&acts);
	f.dirty = 1;
}

static void apply(const struct acts *acts) {
	for (int i = 0; i < acts->n; i++) {
		const struct act *a = &acts->a[i];
		if (a->kind == ACT_NETD_REPLY)
			netd_reply(&f.netd, a->src, a->key);
		else if (a->kind == ACT_ASK_SECRET) {
			asks_answer(&f.asks, a->src, f.st.field.text, f.st.field.len);
			field_wipe(&f.st.field);
		} else if (a->kind == ACT_ASK_ANSWER)
			asks_answer(&f.asks, a->src, a->key, strlen(a->key));
		else if (a->kind == ACT_ASK_CANCEL)
			asks_answer(&f.asks, a->src, NULL, 0);
		else if (a->kind == ACT_BAR_QUERY) {
			size_t n;
			const char *q = state_bar_query(&f.st, a->src, &n);
			if (q)
				asks_query(&f.asks, a->src, q, n);
		} else if (a->kind == ACT_BAR_PICK)
			asks_pick(&f.asks, a->src, a->reason, !strcmp(a->key, "copy"),
			          now_ms());
		else if (a->kind == ACT_DBUS_CLOSED || a->kind == ACT_DBUS_ACTION) {
			if (f.notify)
				notify_emit(f.notify, a);
		}
	}
	if (acts->n)
		f.dirty = 1;
}

static void show(void) {
	unsigned ids[QUEUE_MAX];
	int n = state_visible(&f.st, ids);
	if (!f.headless)
		return;
	printf("notices %d focus %u\n", n, f.st.focus);
	for (int i = 0; i < n; i++) {
		const struct item *it = state_item(&f.st, ids[i]);
		const struct notice *q = queue_find(&f.st.queue, ids[i]);
		if (it->origin == ORIGIN_ASK) {
			const struct ask *a = &it->ask;
			int shown;
			const struct field *fl = state_field(&f.st, it->id, &shown);
			printf("ask %u %s %s %d/%d %s|%s|%s|", it->id, chain_kind(a->kind),
			       a->who, a->attempt, a->attempts, a->what, a->detail,
			       a->order);
			if (a->answer == ANSWER_FIELD)
				printf("field %zu%s%s\n", fl ? field_chars(fl) : 0,
				       shown ? " shown" : "",
				       a->input == INPUT_DIGITS  ? " digits"
				       : a->input == INPUT_WORDS ? " words"
				                                 : "");
			else
				printf("%s\n", a->answer == ANSWER_OPTIONS ? "yes,no"
				               : a->answer == ANSWER_WAIT  ? "wait"
				                                           : "none");
			continue;
		}
		if (it->origin == ORIGIN_BAR) {
			const struct bar *b = &it->bar;
			printf("bar %u waiting %d pick %d %s|", it->id, b->waiting,
			       b->pick + 1, b->query);
			for (int k = 0; k < b->n; k++)
				printf("%s%s%s", k ? "," : "", b->label[k],
				       b->marks[k] ? "!" : "");
			printf("\n");
			continue;
		}
		printf("notice %u %s %d %s %s|%s|", it->id,
		       it->origin == ORIGIN_NETWORKD ? "networkd"
		       : it->origin == ORIGIN_NOTE   ? "note"
		                                     : "dbus",
		       q->weight, q->color, it->title, it->body);
		for (int k = 0; k < it->noptions; k++)
			printf("%s%s", k ? "," : "", it->label[k]);
		printf("\n");
	}
	fflush(stdout);
}

static void command(const char *line) {
	struct acts acts = {.n = 0};
	int n;
	if (!strcmp(line, "attend"))
		state_attend(&f.st, &acts);
	else if (sscanf(line, "answer %d", &n) == 1)
		state_answer(&f.st, n, &acts);
	else if (!strcmp(line, "escape"))
		state_escape(&f.st, &acts);
	else if (!strncmp(line, "type ", 5))
		state_type(&f.st, line + 5, strlen(line + 5), &acts);
	else if (!strcmp(line, "erase"))
		state_erase(&f.st, &acts);
	else if (!strcmp(line, "enter"))
		state_enter(&f.st, &acts);
	else if (!strcmp(line, "tab"))
		state_tab(&f.st, &acts);
	else if (!strcmp(line, "up") || !strcmp(line, "down"))
		state_move(&f.st, line[0] == 'u' ? -1 : 1);
	else if (!strcmp(line, "reveal") || !strcmp(line, "hide"))
		state_reveal(&f.st, line[0] == 'r');
	else if (sscanf(line, "window %d", &n) == 1)
		state_window(&f.st, n);
	else if (sscanf(line, "textless %d", &n) == 1)
		state_textless(&f.st, n, &acts);
	else if (!strcmp(line, "lock") || !strcmp(line, "unlock"))
		state_lock(&f.st, line[0] == 'l', now_ms(), &acts);
	apply(&acts);
	f.dirty = 1;
}

static int read_commands(void) {
	static char buf[512];
	static size_t len;
	ssize_t k = read(0, buf + len, sizeof(buf) - 1 - len);
	if (k <= 0)
		return k < 0 && errno == EINTR ? 0 : -1;
	len += (size_t)k;
	char *start = buf, *nl;
	while ((nl = memchr(start, '\n', len - (size_t)(start - buf)))) {
		*nl = '\0';
		command(start);
		start = nl + 1;
	}
	len -= (size_t)(start - buf);
	memmove(buf, start, len);
	if (len == sizeof(buf) - 1)
		len = 0;
	return 0;
}

static int sooner(int a, int b) {
	return a < 0 ? b : b < 0 ? a : a < b ? a : b;
}

static void open_asks(void) {
	char path[sizeof(f.asks.path)];
	snprintf(path, sizeof(path), "/run/user/%u/%s", (unsigned)getuid(),
	         ASKS_NAME);
	struct chain_exes x = {setting("FLARE_ASKPASS_EXE", ASKPASS_PATH),
	                       setting("FLARE_COOLBOX_EXE", COOLBOX_PATH),
	                       setting("FLARE_BOREALIS", BOREALIS_PATH)};
	if (asks_open(&f.asks, setting("FLARE_ASKPASS", path), &x) < 0)
		fprintf(stderr, "tundra-flare: no credentials window\n");
}

static int run(void) {
	struct policy p;
	struct asks_events ev = {on_ask, on_gone, on_bar, on_list, on_note, NULL};
	int wl = -1;
#ifdef FLARE_TEST
	f.headless = getenv("FLARE_HEADLESS") != NULL;
#endif
	if (!f.headless && (wl = admit()) < 0)
		return 1;
	load_policy(&p);
	state_init(&f.st, &p);
	if (!f.headless && screen_open(&f.st, apply, wl) < 0)
		return 1;
	netd_init(&f.netd, setting("FLARE_NETD", NETD_PATH));
	netd_connect(&f.netd, now_ms());
	f.notify = notify_open(&f.st, changed, NULL);
	open_asks();
	if (sandbox_enter() < 0) {
		fprintf(stderr, "tundra-flare: cannot confine itself\n");
		return 1;
	}
#ifdef FLARE_TEST
	const char *probe = getenv("FLARE_PROBE");
	if (probe) {
		int fd = socket(AF_INET, SOCK_STREAM, 0);
		fprintf(stderr, "probe inet %s\n", fd < 0 ? "refused" : "allowed");
		if (!strcmp(probe, "exec"))
			execl("/bin/true", "true", (char *)NULL);
	}
#endif
	f.dirty = 1;
	for (;;) {
		int64_t now = now_ms();
		struct acts acts = {.n = 0};
		netd_connect(&f.netd, now);
		state_shown(&f.st, now);
		state_expire(&f.st, now, &acts);
		apply(&acts);
		if (f.dirty) {
			f.dirty = 0;
			state_shown(&f.st, now);
			if (f.headless)
				show();
			else
				screen_update();
		}
		int64_t due = queue_next_expiry(&f.st.queue);
		int wait = due == NOTICE_NEVER ? -1 : (int)(due > now ? due - now : 0);
		if (f.netd.fd < 0)
			wait = sooner(wait, (int)(f.netd.retry_at - now));
		if (f.notify)
			wait = sooner(wait, notify_wait_ms(f.notify));
		if (!f.headless)
			wait = sooner(wait, screen_wait_ms());
		if (!f.headless && screen_prepare() < 0)
			break;
		struct pollfd pf[3 + ASKS_FDS] = {
		    {f.netd.fd, POLLIN, 0},
		    {f.notify ? notify_fd(f.notify) : -1, POLLIN, 0},
		    {f.headless ? 0 : screen_fd(), POLLIN, 0}};
		asks_poll(&f.asks, pf + 3);
		int r = poll(pf, 3 + ASKS_FDS, wait);
		if (r < 0 && errno != EINTR)
			break;
		if (!f.headless &&
		    screen_dispatch(r > 0 && (pf[2].revents & POLLIN)) < 0)
			break;
		if (pf[0].revents)
			netd_read(&f.netd, now_ms(), on_line, NULL);
		if (f.notify)
			notify_process(f.notify);
		if (r > 0)
			asks_process(&f.asks, pf + 3, now_ms(), &ev);
		if (f.headless && pf[2].revents && read_commands() < 0)
			break;
		if (!f.headless && r == 0)
			screen_tick();
	}
	netd_close(&f.netd);
	asks_close(&f.asks);
	notify_free(f.notify);
	if (!f.headless)
		screen_close();
	return 0;
}

int main(int argc, char **argv) {
	switch (cli_parse(argc, argv)) {
	case CLI_VERSION:
		printf("tundra-flare %s\n", TUNDRA_FLARE_VERSION);
		return 0;
	case CLI_HELP:
		cli_usage(stdout);
		return 0;
	case CLI_RUN:
		return run();
	default:
		cli_usage(stderr);
		return 2;
	}
}
