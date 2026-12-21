#include <string.h>

#include "queue.h"

int notice_alert(const struct rule *r, int level, int noptions,
                 struct notice *n) {
	memset(n, 0, sizeof(*n));
	if (!r->pass || level < 1 || level > 10)
		return -1;
	n->urgent = 1;
	n->weight = r->wmin + (r->wmax - r->wmin) * (level - 1) / 9;
	n->noptions = r->options ? noptions : 0;
	n->locked = r->locked;
	n->life_ms = r->life == POLICY_ATTENDED ? NOTICE_NEVER : r->life * 1000LL;
	n->expires = NOTICE_NEVER;
	memcpy(n->color, r->colors[(level - 1) * r->ncolors / 10], POLICY_NAME_MAX);
	return 0;
}

int notice_dbus(const struct rule *r, int critical, int weight,
                const char *color, int64_t expire_ms, int noptions,
                struct notice *n) {
	memset(n, 0, sizeof(*n));
	if (!r->pass)
		return -1;
	n->urgent = critical;
	if (critical)
		n->weight = weight < 0 || weight > r->critical ? r->critical
		            : weight < r->wmin                 ? r->wmin
		                                               : weight;
	else
		n->weight = weight < 0                             ? r->wmin
		            : weight < r->wmin || weight > r->wmax ? r->wmax
		                                                   : weight;
	n->noptions = r->options ? noptions : 0;
	n->locked = r->locked;
	int64_t most = r->life == POLICY_ATTENDED ? NOTICE_NEVER : r->life * 1000LL;
	n->life_ms = expire_ms < 0      ? most
	             : expire_ms == 0   ? most
	             : expire_ms < most ? expire_ms
	                                : most;
	n->expires = NOTICE_NEVER;
	memcpy(n->color, policy_color(r, color), POLICY_NAME_MAX);
	return 0;
}

void queue_init(struct queue *q) {
	memset(q, 0, sizeof(*q));
	q->next_id = 1;
}

unsigned queue_add(struct queue *q, const struct notice *n) {
	if (q->count == QUEUE_MAX)
		return 0;
	struct notice *e = &q->n[q->count++];
	*e = *n;
	if (!e->id) {
		e->id = q->next_id++;
		if (!q->next_id)
			q->next_id = 1;
	}
	e->seq = ++q->seq;
	return e->id;
}

int queue_remove(struct queue *q, unsigned id) {
	for (int i = 0; i < q->count; i++) {
		if (q->n[i].id == id) {
			q->n[i] = q->n[--q->count];
			return 0;
		}
	}
	return -1;
}

const struct notice *queue_find(const struct queue *q, unsigned id) {
	for (int i = 0; i < q->count; i++)
		if (q->n[i].id == id)
			return &q->n[i];
	return NULL;
}

static int before(const struct notice *a, const struct notice *b) {
	if (a->top != b->top)
		return a->top;
	if (a->urgent != b->urgent)
		return a->urgent;
	if (a->urgent && a->weight != b->weight)
		return a->weight > b->weight;
	return a->seq < b->seq;
}

int queue_order(const struct queue *q, int locked, unsigned *ids) {
	const struct notice *s[QUEUE_MAX];
	int n = 0;
	for (int i = 0; i < q->count; i++)
		if (!locked || q->n[i].locked)
			s[n++] = &q->n[i];
	for (int i = 1; i < n; i++)
		for (int j = i; j > 0 && before(s[j], s[j - 1]); j--) {
			const struct notice *t = s[j];
			s[j] = s[j - 1];
			s[j - 1] = t;
		}
	for (int i = 0; i < n; i++)
		ids[i] = s[i]->id;
	return n;
}

void queue_shown(struct queue *q, int locked, int64_t now) {
	for (int i = 0; i < q->count; i++) {
		struct notice *e = &q->n[i];
		if (e->expires == NOTICE_NEVER && e->life_ms != NOTICE_NEVER &&
		    (!locked || e->locked))
			e->expires = now + e->life_ms;
	}
}

int queue_expire(struct queue *q, int64_t now, unsigned *ids) {
	int n = 0;
	for (int i = 0; i < q->count;) {
		if (q->n[i].expires <= now) {
			ids[n++] = q->n[i].id;
			q->n[i] = q->n[--q->count];
		} else {
			i++;
		}
	}
	return n;
}

int64_t queue_next_expiry(const struct queue *q) {
	int64_t t = NOTICE_NEVER;
	for (int i = 0; i < q->count; i++)
		if (q->n[i].expires < t)
			t = q->n[i].expires;
	return t;
}

enum attend queue_attend(const struct queue *q, unsigned *id) {
	unsigned ids[QUEUE_MAX];
	if (!queue_order(q, 0, ids))
		return ATTEND_NONE;
	*id = ids[0];
	return queue_find(q, ids[0])->noptions ? ATTEND_FOCUS : ATTEND_CLOSE;
}
