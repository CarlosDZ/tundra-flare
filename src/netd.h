#ifndef FLARE_NETD_H
#define FLARE_NETD_H

#include <stddef.h>
#include <stdint.h>

#define NETD_BUF 8192
#define NETD_RETRY_MS 5000

struct netd {
	const char *path;
	int fd;
	char buf[NETD_BUF];
	size_t len;
	int64_t retry_at;
};

void netd_init(struct netd *n, const char *path);
int netd_connect(struct netd *n, int64_t now);
int netd_read(struct netd *n, int64_t now,
              void (*line)(void *data, const char *line), void *data);
int netd_reply(struct netd *n, unsigned id, const char *option);
void netd_close(struct netd *n);

#endif
