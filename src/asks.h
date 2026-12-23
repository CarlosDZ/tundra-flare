#ifndef FLARE_ASKS_H
#define FLARE_ASKS_H

#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/un.h>

#include "chain.h"

#define ASKS_MAX 8
#define ASKS_FDS (1 + ASKS_MAX)
#define ASKS_PICKED_MS 5000

enum asks_mode { CLIENT_NEW, CLIENT_CARD, CLIENT_USB, CLIENT_BAR };

enum asks_step { STEP_END, STEP_ASK, STEP_BAR, STEP_NOTE, STEP_LIST };

struct asks_client {
	int fd;
	unsigned id;
	enum asks_mode mode;
	pid_t pid;
	unsigned long long start;
	int borealis;
};

struct asks_pick {
	pid_t pid;
	unsigned long long start;
	int64_t at;
};

struct asks {
	int fd;
	char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
	struct chain_exes exes;
	struct asks_client c[ASKS_MAX];
	struct asks_pick picked;
	unsigned next;
};

struct asks_events {
	void (*ask)(void *data, unsigned client, const struct ask *a);
	void (*gone)(void *data, unsigned client);
	void (*bar)(void *data, unsigned client);
	void (*list)(void *data, unsigned client, const struct wire_list *l);
	void (*note)(void *data, const char *text);
	void *data;
};

void asks_init(struct asks *a);
int asks_open(struct asks *a, const char *path, const struct chain_exes *x);
void asks_close(struct asks *a);
void asks_poll(const struct asks *a, struct pollfd *pf);
void asks_process(struct asks *a, const struct pollfd *pf, int64_t now,
                  const struct asks_events *ev);
enum asks_step asks_step(enum asks_mode mode, enum wire_kind kind, int coolbox);
int asks_answer(struct asks *a, unsigned client, const char *secret, size_t n);
int asks_query(struct asks *a, unsigned client, const char *text, size_t n);
int asks_pick(struct asks *a, unsigned client, int n, int copy, int64_t now);
int asks_fresh(const struct asks_pick *p, pid_t pid, unsigned long long start,
               int64_t now);

#endif
