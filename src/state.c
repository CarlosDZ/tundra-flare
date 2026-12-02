#include <stdio.h>
#include <string.h>

#include "state.h"

void state_init(struct state *st, const struct policy *p) {
	memset(st, 0, sizeof(*st));
	st->policy = *p;
	queue_init(&st->queue);
}

static struct item *find(struct state *st, unsigned id) {
	for (int i = 0; i < st->nitems; i++)
		if (st->item[i].id == id)
			return &st->item[i];
	return NULL;
}

static struct item *find_src(struct state *st, enum origin o, unsigned src) {
	for (int i = 0; i < st->nitems; i++)
		if (st->item[i].origin == o && st->item[i].src == src)
			return &st->item[i];
	return NULL;
}

const struct item *state_item(const struct state *st, unsigned id) {
	return find((struct state *)st, id);
}

static void drop(struct state *st, unsigned id) {
	struct item *it = find(st, id);
	queue_remove(&st->queue, id);
	if (it)
		*it = st->item[--st->nitems];
	if (st->focus == id)
		st->focus = 0;
}

static void push(struct acts *out, enum act_kind k, const struct item *it,
                 int reason, const char *key) {
	if (!out || out->n == STATE_ACTS)
		return;
	struct act *a = &out->a[out->n++];
	memset(a, 0, sizeof(*a));
	a->kind = k;
	a->reason = reason;
	if (it) {
		a->src = it->src;
		snprintf(a->sender, sizeof(a->sender), "%s", it->sender);
	}
	if (key)
		snprintf(a->key, sizeof(a->key), "%s", key);
}

static struct item *add(struct state *st, const struct notice *n) {
	if (st->nitems == QUEUE_MAX)
		return NULL;
	unsigned id = queue_add(&st->queue, n);
	if (!id)
		return NULL;
	struct item *it = &st->item[st->nitems++];
	memset(it, 0, sizeof(*it));
	it->id = id;
	return it;
}

int state_alert(struct state *st, const struct alert_msg *m) {
	struct notice n;
	struct item *old = find_src(st, ORIGIN_NETWORKD, m->id);
	if (old)
		drop(st, old->id);
	if (notice_alert(&st->policy.networkd, m->level, m->noptions, &n) < 0)
		return -1;
	struct item *it = add(st, &n);
	if (!it)
		return -1;
	it->origin = ORIGIN_NETWORKD;
	it->src = m->id;
	snprintf(it->title, sizeof(it->title), "%s on %s", m->by, m->on);
	snprintf(it->body, sizeof(it->body), "%s", m->text);
	it->level = m->level;
	it->noptions = n.noptions;
	for (int i = 0; i < it->noptions; i++) {
		memcpy(it->key[i], m->option[i], sizeof(it->key[i]));
		memcpy(it->label[i], m->option[i], sizeof(it->label[i]));
	}
	return 0;
}

void state_alert_closed(struct state *st, unsigned nid) {
	struct item *it = find_src(st, ORIGIN_NETWORKD, nid);
	if (it)
		drop(st, it->id);
}

unsigned state_dbus(struct state *st, const struct dbus_notice *d) {
	struct rule r;
	struct notice n;
	int nopts = d->nactions / 2;
	if (nopts > ALERT_OPTIONS)
		nopts = ALERT_OPTIONS;
	policy_program(&st->policy, d->exe, &r);
	struct item *old =
	    d->replaces ? find_src(st, ORIGIN_DBUS, d->replaces) : NULL;
	if (old && strcmp(old->sender, d->sender ? d->sender : ""))
		old = NULL;
	if (notice_dbus(&r, d->critical, d->weight, d->color, d->expire_ms, nopts,
	                &n) < 0)
		return 0;
	if (old) {
		n.id = old->id;
		drop(st, old->id);
	}
	struct item *it = add(st, &n);
	if (!it)
		return 0;
	it->origin = ORIGIN_DBUS;
	it->src = it->id;
	snprintf(it->sender, sizeof(it->sender), "%s", d->sender ? d->sender : "");
	snprintf(it->title, sizeof(it->title), "%s", d->summary ? d->summary : "");
	snprintf(it->body, sizeof(it->body), "%s", d->body ? d->body : "");
	it->noptions = n.noptions;
	for (int i = 0; i < it->noptions; i++) {
		snprintf(it->key[i], sizeof(it->key[i]), "%s", d->actions[2 * i]);
		snprintf(it->label[i], sizeof(it->label[i]), "%s",
		         d->actions[2 * i + 1]);
	}
	return it->id;
}

int state_close(struct state *st, unsigned id, struct acts *out) {
	struct item *it = find_src(st, ORIGIN_DBUS, id);
	if (!it)
		return -1;
	push(out, ACT_DBUS_CLOSED, it, DBUS_CLOSED, NULL);
	if (st->focus == it->id)
		push(out, ACT_UNFOCUS, NULL, 0, NULL);
	drop(st, it->id);
	return 0;
}

void state_attend(struct state *st, struct acts *out) {
	unsigned id;
	if (st->locked)
		return;
	enum attend a = queue_attend(&st->queue, &id);
	struct item *it = find(st, id);
	if (a == ATTEND_NONE || !it)
		return;
	if (a == ATTEND_FOCUS) {
		st->focus = id;
		push(out, ACT_FOCUS, NULL, 0, NULL);
		return;
	}
	if (it->origin == ORIGIN_DBUS)
		push(out, ACT_DBUS_CLOSED, it, DBUS_DISMISSED, NULL);
	drop(st, id);
}

int state_answer(struct state *st, int n, struct acts *out) {
	struct item *it = st->focus ? find(st, st->focus) : NULL;
	if (!it || st->locked || n < 1 || n > it->noptions)
		return -1;
	if (it->origin == ORIGIN_NETWORKD) {
		push(out, ACT_NETD_REPLY, it, 0, it->key[n - 1]);
	} else {
		push(out, ACT_DBUS_ACTION, it, 0, it->key[n - 1]);
		push(out, ACT_DBUS_CLOSED, it, DBUS_DISMISSED, NULL);
	}
	push(out, ACT_UNFOCUS, NULL, 0, NULL);
	drop(st, it->id);
	return 0;
}

int state_click(struct state *st, unsigned id, int n, struct acts *out) {
	unsigned was = st->focus;
	if (st->locked || !find(st, id))
		return -1;
	st->focus = id;
	if (state_answer(st, n, out) < 0) {
		st->focus = was;
		return -1;
	}
	return 0;
}

void state_escape(struct state *st, struct acts *out) {
	if (!st->focus)
		return;
	st->focus = 0;
	push(out, ACT_UNFOCUS, NULL, 0, NULL);
}

void state_lock(struct state *st, int locked, int64_t now, struct acts *out) {
	st->locked = locked;
	if (locked)
		state_escape(st, out);
	queue_shown(&st->queue, locked, now);
}

void state_shown(struct state *st, int64_t now) {
	queue_shown(&st->queue, st->locked, now);
}

void state_expire(struct state *st, int64_t now, struct acts *out) {
	unsigned ids[QUEUE_MAX];
	int n = queue_expire(&st->queue, now, ids);
	for (int i = 0; i < n; i++) {
		struct item *it = find(st, ids[i]);
		if (!it)
			continue;
		if (it->origin == ORIGIN_DBUS)
			push(out, ACT_DBUS_CLOSED, it, DBUS_EXPIRED, NULL);
		if (st->focus == it->id)
			push(out, ACT_UNFOCUS, NULL, 0, NULL);
		*it = st->item[--st->nitems];
		if (st->focus == ids[i])
			st->focus = 0;
	}
}

int state_visible(const struct state *st, unsigned *ids) {
	return queue_order(&st->queue, st->locked, ids);
}
