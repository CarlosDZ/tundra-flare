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

int asks_open(struct asks *a, const char *path, const char *askpass) {
	struct sockaddr_un addr = {.sun_family = AF_UNIX};
	struct stat st;
	asks_init(a);
	a->askpass = askpass;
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
	c->asked = 0;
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
		c->asked = 0;
		if (!++a->next)
			a->next = 1;
		c->id = a->next;
	}
}

static int request(struct asks *a, struct asks_client *c, const char *msg,
                   size_t len, struct ask *out) {
	static struct chain chain;
	struct wire_ask w;
	socklen_t ilen = sizeof(int);
	int pidfd = -1;
	if (wire_ask_decode(msg, len, &w) < 0 ||
	    getsockopt(c->fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &ilen) < 0)
		return -1;
	int r = proc_chain(pidfd, a->askpass, &chain);
	close(pidfd);
	return r < 0 ? -1 : chain_ask(&chain, &w, out);
}

static void serve(struct asks *a, struct asks_client *c,
                  const struct asks_events *ev) {
	char msg[WIRE_MAX];
	struct ask ask;
	ssize_t n = recv(c->fd, msg, sizeof(msg), MSG_TRUNC);
	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return;
	if (n > 0 && !c->asked && (size_t)n <= sizeof(msg) &&
	    request(a, c, msg, (size_t)n, &ask) == 0) {
		c->asked = 1;
		ev->ask(ev->data, c->id, &ask);
		return;
	}
	if (c->asked)
		ev->gone(ev->data, c->id);
	drop(c);
}

void asks_process(struct asks *a, const struct pollfd *pf,
                  const struct asks_events *ev) {
	if (a->fd >= 0 && pf[0].revents & POLLIN)
		take(a);
	for (int i = 0; i < ASKS_MAX; i++)
		if (a->c[i].fd >= 0 && pf[1 + i].fd == a->c[i].fd && pf[1 + i].revents)
			serve(a, &a->c[i], ev);
}

int asks_answer(struct asks *a, unsigned client, const char *secret, size_t n) {
	char msg[WIRE_MAX];
	for (int i = 0; i < ASKS_MAX; i++) {
		struct asks_client *c = &a->c[i];
		if (c->fd < 0 || c->id != client)
			continue;
		int len = wire_reply_encode(secret, n, msg, sizeof(msg));
		ssize_t k = len < 0 ? -1 : send(c->fd, msg, (size_t)len, MSG_NOSIGNAL);
		explicit_bzero(msg, sizeof(msg));
		drop(c);
		return k == len ? 0 : -1;
	}
	return -1;
}
