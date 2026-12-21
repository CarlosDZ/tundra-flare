#ifndef FLARE_QUEUE_H
#define FLARE_QUEUE_H

#include <stdint.h>

#include "policy.h"

#define QUEUE_MAX 64
#define NOTICE_NEVER INT64_MAX

struct notice {
	unsigned id;
	int top, urgent, weight, noptions, locked;
	int64_t life_ms, expires;
	uint64_t seq;
	char color[POLICY_NAME_MAX];
};

struct queue {
	struct notice n[QUEUE_MAX];
	int count;
	uint64_t seq;
	unsigned next_id;
};

enum attend { ATTEND_NONE, ATTEND_CLOSE, ATTEND_FOCUS };

int notice_alert(const struct rule *r, int level, int noptions,
                 struct notice *n);
int notice_dbus(const struct rule *r, int critical, int weight,
                const char *color, int64_t expire_ms, int noptions,
                struct notice *n);

void queue_init(struct queue *q);
unsigned queue_add(struct queue *q, const struct notice *n);
int queue_remove(struct queue *q, unsigned id);
const struct notice *queue_find(const struct queue *q, unsigned id);
int queue_order(const struct queue *q, int locked, unsigned *ids);
void queue_shown(struct queue *q, int locked, int64_t now);
int queue_expire(struct queue *q, int64_t now, unsigned *ids);
int64_t queue_next_expiry(const struct queue *q);
enum attend queue_attend(const struct queue *q, unsigned *id);

#endif
