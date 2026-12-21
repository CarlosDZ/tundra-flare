#ifndef FLARE_ASKS_H
#define FLARE_ASKS_H

#include <poll.h>
#include <stddef.h>
#include <sys/un.h>

#include "chain.h"

#define ASKS_MAX 8
#define ASKS_FDS (1 + ASKS_MAX)

struct asks_client {
	int fd;
	unsigned id;
	int asked;
};

struct asks {
	int fd;
	char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
	const char *askpass;
	struct asks_client c[ASKS_MAX];
	unsigned next;
};

struct asks_events {
	void (*ask)(void *data, unsigned client, const struct ask *a);
	void (*gone)(void *data, unsigned client);
	void *data;
};

void asks_init(struct asks *a);
int asks_open(struct asks *a, const char *path, const char *askpass);
void asks_close(struct asks *a);
void asks_poll(const struct asks *a, struct pollfd *pf);
void asks_process(struct asks *a, const struct pollfd *pf,
                  const struct asks_events *ev);
int asks_answer(struct asks *a, unsigned client, const char *secret, size_t n);

#endif
