#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "asks.h"
#include "proc.h"
#include "wire.h"

void asks_init(struct asks *a) {
	memset(a, 0, sizeof(*a));
	a->fd = -1;
	for (int i = 0; i < ASKS_MAX; i++)
		a->c[i].fd = -1;
}

int asks_open(struct asks *a, const char *path, const struct chain_exes *x) {
	struct sockaddr_un addr = {.sun_family = AF_UNIX};
	struct stat st;
	asks_init(a);
	a->exes = *x;
	if (strlen(path) >= sizeof(addr.sun_path))
		return -1;
	snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
	a->fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (a->fd < 0) {
		perror("tundra-flare: socket error");
		return -1;
	}
	if (lstat(path, &st) == 0 && S_ISSOCK(st.st_mode))
		unlink(path);
	mode_t was = umask(0177);
	int r = bind(a->fd, (struct sockaddr *)&addr, sizeof(addr));
	umask(was);
	if (r < 0 || listen(a->fd, ASKS_MAX) < 0) {
		fprintf(stderr, "tundra-flare: %s: %s\n", path, strerror(errno));
		close(a->fd);
		a->fd = -1;
		return -1;
	}
	snprintf(a->path, sizeof(a->path), "%s", path);
	return 0;
}

static void drop(struct asks_client *c) {
	if (c->fd >= 0)
		close(c->fd);
	c->fd = -1;
	c->id = 0;
	c->mode = CLIENT_NEW;
	c->pid = 0;
	c->start = 0;
	c->borealis = 0;
}

void asks_close(struct asks *a) {
	for (int i = 0; i < ASKS_MAX; i++)
		drop(&a->c[i]);
	if (a->fd >= 0) {
		close(a->fd);
		unlink(a->path);
	}
	a->fd = -1;
}

void asks_poll(const struct asks *a, struct pollfd *pf) {
	pf[0] = (struct pollfd){a->fd, POLLIN, 0};
	for (int i = 0; i < ASKS_MAX; i++)
		pf[1 + i] = (struct pollfd){a->c[i].fd, POLLIN, 0};
}

static void take(struct asks *a) {
	for (;;) {
		struct ucred cred;
		socklen_t len = sizeof(cred);
		int fd = accept4(a->fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
		if (fd < 0)
			return;
		if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) < 0 ||
		    cred.uid != getuid()) {
			fprintf(stderr, "tundra-flare: a client of uid %u refused\n",
			        (unsigned)cred.uid);
			close(fd);
			continue;
		}
		struct asks_client *c = NULL;
		for (int i = 0; i < ASKS_MAX && !c; i++)
			if (a->c[i].fd < 0)
				c = &a->c[i];
		if (!c) {
			close(fd);
			continue;
		}
		c->fd = fd;
		c->mode = CLIENT_NEW;
		if (!++a->next)
			a->next = 1;
		c->id = a->next;
	}
}

enum asks_step asks_step(enum asks_mode mode, enum wire_kind kind,
                         int coolbox) {
	switch (mode) {
	case CLIENT_NEW:
		if (kind == WIRE_ASK)
			return STEP_ASK;
		if (kind == WIRE_BAR && coolbox)
			return STEP_BAR;
		if (kind == WIRE_NOTE && coolbox)
			return STEP_NOTE;
		return STEP_END;
	case CLIENT_BAR:
		return kind == WIRE_LIST ? STEP_LIST : STEP_END;
	case CLIENT_CARD:
	case CLIENT_USB:
		break;
	}
	return STEP_END;
}

static int chain_of(struct asks *a, struct asks_client *c,
                    struct chain *chain) {
	socklen_t ilen = sizeof(int);
	int pidfd = -1;
	if (getsockopt(c->fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &ilen) < 0)
		return -1;
	int r = proc_chain(pidfd, &a->exes, chain);
	close(pidfd);
	return r;
}

int asks_fresh(const struct asks_pick *p, pid_t pid, unsigned long long start,
               int64_t now) {
	return p->pid > 0 && p->pid == pid && p->start == start && now >= p->at &&
	       now - p->at < ASKS_PICKED_MS;
}

static int first(struct asks *a, struct asks_client *c, const char *msg,
                 size_t len, int64_t now, const struct asks_events *ev) {
	static struct chain chain, behalf;
	const struct chain *by;
	char text[WIRE_NOTE_MAX + 1];
	struct wire_ask w;
	struct ask ask;
	enum wire_kind kind = wire_kind(msg, len);
	if (kind == WIRE_BAD || chain_of(a, c, &chain) < 0)
		return -1;
	switch (asks_step(c->mode, kind, chain.coolbox)) {
	case STEP_ASK:
		if (wire_ask_decode(msg, len, &w) < 0)
			return -1;
		by = chain.coolbox &&
		             proc_chain_pid(chain_for(&w), &a->exes, &behalf) == 0
		         ? &behalf
		         : NULL;
		if (chain_ask(&chain, by, &w, &ask) < 0)
			return -1;
		ask.picked = ask.behalf &&
		             asks_fresh(&a->picked, ask.behalf, ask.behalf_start, now);
		c->mode = ask.kind == ASK_USB ? CLIENT_USB : CLIENT_CARD;
		ev->ask(ev->data, c->id, &ask);
		return 0;
	case STEP_BAR:
		c->mode = CLIENT_BAR;
		c->pid = chain.l[0].pid;
		c->start = chain.l[0].start;
		c->borealis = chain.borealis;
		ev->bar(ev->data, c->id);
		return 0;
	case STEP_NOTE:
		if (wire_note_decode(msg, len, text, sizeof(text)) < 0)
			return -1;
		ev->note(ev->data, text);
		return -1;
	case STEP_LIST:
	case STEP_END:
		break;
	}
	return -1;
}

static int later(struct asks_client *c, const char *msg, size_t len,
                 const struct asks_events *ev) {
	static struct wire_list list;
	if (asks_step(c->mode, wire_kind(msg, len), 1) != STEP_LIST ||
	    wire_list_decode(msg, len, &list) < 0)
		return -1;
	ev->list(ev->data, c->id, &list);
	return 0;
}

static void serve(struct asks *a, struct asks_client *c, int64_t now,
                  const struct asks_events *ev) {
	char msg[WIRE_MAX];
	ssize_t n = recv(c->fd, msg, sizeof(msg), MSG_TRUNC);
	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return;
	int ok = n > 0 && (size_t)n <= sizeof(msg);
	if (ok && c->mode == CLIENT_NEW &&
	    first(a, c, msg, (size_t)n, now, ev) == 0)
		return;
	if (ok && c->mode != CLIENT_NEW && later(c, msg, (size_t)n, ev) == 0)
		return;
	if (c->fd < 0)
		return;
	if (c->mode != CLIENT_NEW)
		ev->gone(ev->data, c->id);
	drop(c);
}

void asks_process(struct asks *a, const struct pollfd *pf, int64_t now,
                  const struct asks_events *ev) {
	if (a->fd >= 0 && pf[0].revents & POLLIN)
		take(a);
	for (int i = 0; i < ASKS_MAX; i++)
		if (a->c[i].fd >= 0 && pf[1 + i].fd == a->c[i].fd && pf[1 + i].revents)
			serve(a, &a->c[i], now, ev);
}

static struct asks_client *client_of(struct asks *a, unsigned client) {
	for (int i = 0; i < ASKS_MAX; i++)
		if (a->c[i].fd >= 0 && a->c[i].id == client)
			return &a->c[i];
	return NULL;
}

static int sent(struct asks_client *c, char *msg, int len, int last) {
	ssize_t k = len < 0 ? -1 : send(c->fd, msg, (size_t)len, MSG_NOSIGNAL);
	explicit_bzero(msg, WIRE_MAX);
	if (last || k != len)
		drop(c);
	return k == len ? 0 : -1;
}

int asks_answer(struct asks *a, unsigned client, const char *secret, size_t n) {
	char msg[WIRE_MAX];
	struct asks_client *c = client_of(a, client);
	if (!c)
		return -1;
	return sent(c, msg, wire_reply_encode(secret, n, msg, sizeof(msg)), 1);
}

int asks_query(struct asks *a, unsigned client, const char *text, size_t n) {
	char msg[WIRE_MAX];
	struct asks_client *c = client_of(a, client);
	if (!c || c->mode != CLIENT_BAR)
		return -1;
	return sent(c, msg, wire_query_encode(text, n, msg, sizeof(msg)), 0);
}

int asks_pick(struct asks *a, unsigned client, int n, int copy, int64_t now) {
	char msg[WIRE_MAX];
	struct asks_client *c = client_of(a, client);
	if (!c || c->mode != CLIENT_BAR)
		return -1;
	struct asks_pick p = {c->pid, c->start, now};
	int borealis = c->borealis;
	if (sent(c, msg, wire_pick_encode(n, copy, msg, sizeof(msg)), 1) < 0)
		return -1;
	if (borealis)
		a->picked = p;
	return 0;
}
