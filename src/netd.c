#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "netd.h"

void netd_init(struct netd *n, const char *path) {
	memset(n, 0, sizeof(*n));
	n->path = path;
	n->fd = -1;
}

void netd_close(struct netd *n) {
	if (n->fd >= 0)
		close(n->fd);
	n->fd = -1;
	n->len = 0;
}

int netd_connect(struct netd *n, int64_t now) {
	struct sockaddr_un a = {.sun_family = AF_UNIX};
	static const char hello[] = "SUBSCRIBE\nALERTS\n";
	if (n->fd >= 0 || now < n->retry_at)
		return n->fd >= 0 ? 0 : -1;
	n->retry_at = now + NETD_RETRY_MS;
	if (strlen(n->path) >= sizeof(a.sun_path))
		return -1;
	snprintf(a.sun_path, sizeof(a.sun_path), "%s", n->path);
	n->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (n->fd < 0)
		return -1;
	if (connect(n->fd, (struct sockaddr *)&a, sizeof(a)) < 0 ||
	    write(n->fd, hello, sizeof(hello) - 1) !=
	        (ssize_t)(sizeof(hello) - 1)) {
		netd_close(n);
		return -1;
	}
	return 0;
}

int netd_read(struct netd *n, int64_t now,
              void (*line)(void *data, const char *line), void *data) {
	for (;;) {
		ssize_t k = read(n->fd, n->buf + n->len, sizeof(n->buf) - 1 - n->len);
		if (k < 0 && errno == EINTR)
			continue;
		if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return 0;
		if (k <= 0) {
			netd_close(n);
			n->retry_at = now + NETD_RETRY_MS;
			return -1;
		}
		n->len += (size_t)k;
		char *start = n->buf, *nl;
		while ((nl = memchr(start, '\n', n->len - (size_t)(start - n->buf)))) {
			*nl = '\0';
			line(data, start);
			start = nl + 1;
		}
		n->len -= (size_t)(start - n->buf);
		memmove(n->buf, start, n->len);
		if (n->len == sizeof(n->buf) - 1)
			n->len = 0;
	}
}

int netd_reply(struct netd *n, unsigned id, const char *option) {
	if (n->fd < 0)
		return -1;
	return dprintf(n->fd, "ALERT-REPLY %u %s\n", id, option) > 0 ? 0 : -1;
}
