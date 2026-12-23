#include <stdio.h>
#include <string.h>
#include <tundra/safetext.h>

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

static struct item *find_client(struct state *st, unsigned client) {
	struct item *it = find_src(st, ORIGIN_ASK, client);
	return it ? it : find_src(st, ORIGIN_BAR, client);
}

const struct item *state_item(const struct state *st, unsigned id) {
	return find((struct state *)st, id);
}

static void drop(struct state *st, unsigned id) {
	struct item *it = find(st, id);
	if (st->field.owner == id)
		field_wipe(&st->field);
	st->reveal = 0;
	queue_remove(&st->queue, id);
	if (it)
		*it = st->item[--st->nitems];
	if (st->focus == id)
		st->focus = 0;
}

static void settle(struct state *st) {
	if (st->field.owner && st->field.owner != st->focus)
		field_wipe(&st->field);
	if (st->field.owner != st->focus || !st->focus)
		st->reveal = 0;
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

static void cancel(struct state *st, struct item *it, struct acts *out) {
	push(out, ACT_ASK_CANCEL, it, 0, NULL);
	if (st->focus == it->id)
		push(out, ACT_UNFOCUS, NULL, 0, NULL);
	drop(st, it->id);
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

static int attempt(struct state *st, const struct ask *a) {
	struct try *t = NULL, *old = &st->tries[0];
	for (int i = 0; i < STATE_TRIES; i++) {
		struct try *e = &st->tries[i];
		if (e->count && e->pid == a->asker && e->start == a->asker_start &&
		    e->kind == a->kind && !strcmp(e->what, a->what))
			t = e;
		if (e->seq < old->seq)
			old = e;
	}
	if (!t) {
		t = old;
		memset(t, 0, sizeof(*t));
		t->pid = a->asker;
		t->start = a->asker_start;
		t->kind = a->kind;
		snprintf(t->what, sizeof(t->what), "%s", a->what);
	}
	t->seq = ++st->tryseq;
	return ++t->count;
}

static void set(char *out, size_t size, const char *s) {
	size_t n = strlen(s), room = size - sizeof(STATE_ELLIPSIS);
	if (n < size) {
		memcpy(out, s, n + 1);
		return;
	}
	while (room && ((unsigned char)s[room] & 0xC0) == 0x80)
		room--;
	memcpy(out, s, room);
	memcpy(out + room, STATE_ELLIPSIS, sizeof(STATE_ELLIPSIS));
}

static int marked(unsigned marks, char *out, size_t size) {
	size_t len = 0;
	out[0] = '\0';
	for (unsigned m = 1; m && len < size; m <<= 1) {
		const char *name = (marks & m) ? tsafetext_mark_name(m) : NULL;
		if (!name)
			continue;
		int k = snprintf(out + len, size - len, "%s%s", len ? ", " : "", name);
		if (k < 0)
			return -1;
		len += (size_t)k;
	}
	return len < size ? (int)len : -1;
}

static void ask_texts(struct item *it) {
	const struct ask *a = &it->ask;
	char t[STATE_ASK_TEXT], first[96] = "", marks[80];
	if (a->marks && marked(a->marks, marks, sizeof(marks)) > 0)
		snprintf(first, sizeof(first), "marked: %s\n", marks);
	if (a->attempts)
		snprintf(first + strlen(first), sizeof(first) - strlen(first),
		         "attempt %d of %d\n", a->attempt,
		         a->attempt > a->attempts ? a->attempt : a->attempts);
	switch (a->kind) {
	case ASK_ROOT:
		snprintf(t, sizeof(t), "confirm as %s", a->what);
		break;
	case ASK_KEY:
		snprintf(t, sizeof(t), "the passphrase of key %s", a->what);
		break;
	case ASK_PASSWORD:
		snprintf(t, sizeof(t), "the password of %s", a->what);
		break;
	case ASK_PIN:
		snprintf(t, sizeof(t), "the PIN of %s key %s", a->detail, a->what);
		break;
	case ASK_HOST:
		snprintf(t, sizeof(t), "a new server: %s", a->what);
		break;
	case ASK_DECLARED:
		snprintf(t, sizeof(t), "declared by %s", a->who);
		break;
	case ASK_BRANCH:
		snprintf(t, sizeof(t), "the password of branch %s", a->what);
		break;
	case ASK_BRANCH_PIN:
		snprintf(t, sizeof(t), "the PIN of branch %s", a->what);
		break;
	case ASK_PREVIOUS:
		snprintf(t, sizeof(t), "the previous password of branch %s", a->what);
		break;
	case ASK_RECOVERY:
		snprintf(t, sizeof(t), "the recovery code of branch %s", a->what);
		break;
	case ASK_USB:
		snprintf(t, sizeof(t), "mount the USB of branch %s", a->what);
		break;
	}
	set(it->title, sizeof(it->title), t);
	if (a->kind >= ASK_BRANCH) {
		snprintf(t, sizeof(t), "%s%s%s%s%s", first,
		         a->kind == ASK_PREVIOUS ? "the login password has changed\n"
		                                 : "",
		         a->who, *a->order ? " for " : "", a->order);
	} else if (a->kind == ASK_HOST) {
		int type = (int)strcspn(a->detail, " ");
		const char *print = a->detail[type] ? a->detail + type + 1 : "";
		snprintf(t, sizeof(t), "%s%s %.*s\n%s: %s", first, print, type,
		         a->detail, a->who, a->order);
	} else if (a->kind == ASK_DECLARED)
		snprintf(t, sizeof(t), "%s%s\n%s", first, a->what, a->order);
	else
		snprintf(t, sizeof(t), "%s%s: %s", first, a->who, a->order);
	set(it->body, sizeof(it->body), t);
}

void state_window(struct state *st, int pid) { st->window = pid > 0 ? pid : 0; }

static int takes(const struct state *st, const struct ask *a) {
	if (st->locked || st->focus || a->answer == ANSWER_NONE)
		return 0;
	if (a->picked)
		return 1;
	for (int i = 0; st->window && i < a->npids; i++)
		if (a->pids[i] == st->window)
			return 1;
	return 0;
}

void state_textless(struct state *st, int on, struct acts *out) {
	st->textless = on != 0;
	for (int i = st->nitems - 1; on && i >= 0; i--)
		if (st->item[i].origin == ORIGIN_ASK ||
		    st->item[i].origin == ORIGIN_BAR)
			cancel(st, &st->item[i], out);
}

unsigned state_ask(struct state *st, unsigned client, const struct ask *a,
                   struct acts *out) {
	struct notice n;
	if (st->textless)
		return 0;
	memset(&n, 0, sizeof(n));
	n.top = 1;
	n.urgent = 1;
	n.weight = POLICY_WEIGHT_MAX;
	n.noptions = a->answer == ANSWER_OPTIONS ? 2
	             : a->answer == ANSWER_NONE  ? 0
	                                         : 1;
	n.life_ms = NOTICE_NEVER;
	n.expires = NOTICE_NEVER;
	snprintf(n.color, sizeof(n.color), "%s",
	         a->marks ? STATE_ASK_MARKED : STATE_ASK_COLOR);
	struct item *it = add(st, &n);
	if (!it)
		return 0;
	it->origin = ORIGIN_ASK;
	it->src = client;
	it->ask = *a;
	if (a->attempts && !a->attempt)
		it->ask.attempt = attempt(st, a);
	if (a->answer == ANSWER_OPTIONS) {
		it->noptions = 2;
		snprintf(it->key[0], sizeof(it->key[0]), "yes");
		snprintf(it->key[1], sizeof(it->key[1]), "no");
		memcpy(it->label, it->key, sizeof(it->label));
	}
	ask_texts(it);
	if (takes(st, a)) {
		st->focus = it->id;
		settle(st);
		push(out, ACT_FOCUS, NULL, 0, NULL);
	}
	return it->id;
}

void state_ask_gone(struct state *st, unsigned client, struct acts *out) {
	struct item *it = find_client(st, client);
	if (!it)
		return;
	if (st->focus == it->id)
		push(out, ACT_UNFOCUS, NULL, 0, NULL);
	drop(st, it->id);
}

static struct item *focused(const struct state *st) {
	struct item *it = st->focus ? find((struct state *)st, st->focus) : NULL;
	return it && !st->locked ? it : NULL;
}

static struct item *typed_into(const struct state *st) {
	struct item *it = focused(st);
	if (!it || it->origin != ORIGIN_ASK || it->ask.answer != ANSWER_FIELD)
		return NULL;
	return it;
}

static struct item *bar_in(const struct state *st) {
	struct item *it = focused(st);
	return it && it->origin == ORIGIN_BAR ? it : NULL;
}

static void query(struct item *it, struct acts *out) {
	it->bar.waiting++;
	push(out, ACT_BAR_QUERY, it, 0, NULL);
}

static void picked(struct state *st, struct item *it, int copy,
                   struct acts *out) {
	push(out, ACT_BAR_PICK, it, it->bar.pick, copy ? "copy" : "type");
	if (st->focus == it->id)
		push(out, ACT_UNFOCUS, NULL, 0, NULL);
	drop(st, it->id);
}

static int choose(struct state *st, struct item *it, int copy,
                  struct acts *out) {
	if (it->bar.waiting) {
		it->bar.want = copy ? WANT_COPY : WANT_TYPE;
		return 0;
	}
	if (!it->bar.n)
		return -1;
	picked(st, it, copy, out);
	return 0;
}

unsigned state_bar(struct state *st, unsigned client, struct acts *out) {
	struct notice n;
	if (st->textless)
		return 0;
	for (int i = 0; i < st->nitems; i++)
		if (st->item[i].origin == ORIGIN_BAR)
			return 0;
	memset(&n, 0, sizeof(n));
	n.top = 1;
	n.urgent = 1;
	n.weight = POLICY_WEIGHT_MAX;
	n.noptions = 1;
	n.life_ms = NOTICE_NEVER;
	n.expires = NOTICE_NEVER;
	snprintf(n.color, sizeof(n.color), "%s", STATE_ASK_COLOR);
	struct item *it = add(st, &n);
	if (!it)
		return 0;
	it->origin = ORIGIN_BAR;
	it->src = client;
	snprintf(it->title, sizeof(it->title), "%s", ASK_COOLBOX);
	if (!st->locked && !st->focus) {
		st->focus = it->id;
		settle(st);
		push(out, ACT_FOCUS, NULL, 0, NULL);
	}
	query(it, out);
	return it->id;
}

static unsigned formed(const char *raw, size_t n, char *out, size_t size) {
	unsigned marks = 0;
	size_t room = size - (sizeof(STATE_ELLIPSIS) - 1);
	ssize_t k = tsafetext_form(TSAFETEXT_COMMAND, raw, n, out, room, &marks);
	if (k < 0)
		out[0] = '\0';
	else if ((size_t)k >= room)
		strcat(out, STATE_ELLIPSIS);
	return marks;
}

static void labels(struct bar *b, const struct wire_list *l) {
	struct tsafetext_text texts[WIRE_LABELS];
	unsigned marks[WIRE_LABELS];
	b->n = l->n;
	b->pick = 0;
	for (int i = 0; i < l->n; i++) {
		texts[i] = (struct tsafetext_text){l->label[i], strlen(l->label[i])};
		b->marks[i] =
		    formed(texts[i].s, texts[i].len, b->label[i], sizeof(b->label[i]));
	}
	if (tsafetext_marks(TSAFETEXT_COMMAND, texts, (size_t)l->n, marks) == 0)
		for (int i = 0; i < l->n; i++)
			b->marks[i] |= marks[i];
}

int state_bar_list(struct state *st, unsigned client, const struct wire_list *l,
                   struct acts *out) {
	struct item *it = find_src(st, ORIGIN_BAR, client);
	if (!it)
		return -1;
	if (!it->bar.waiting) {
		cancel(st, it, out);
		return -1;
	}
	it->bar.waiting--;
	labels(&it->bar, l);
	enum bar_want want = it->bar.want;
	if (it->bar.waiting || !want)
		return 0;
	it->bar.want = WANT_NONE;
	if (it->bar.n)
		picked(st, it, want == WANT_COPY, out);
	return 0;
}

const char *state_bar_query(const struct state *st, unsigned client,
                            size_t *n) {
	struct item *it = find_src((struct state *)st, ORIGIN_BAR, client);
	*n = it ? it->bar.qlen : 0;
	return it ? it->bar.query : NULL;
}

unsigned state_note(struct state *st, const char *exe, const char *text) {
	struct rule r;
	struct notice n;
	char body[ITEM_BODY], marks[80];
	size_t at = 0;
	unsigned seen = 0;
	policy_program(&st->policy, exe, &r);
	if (notice_dbus(&r, 0, -1, NULL, -1, 0, &n) < 0)
		return 0;
	struct item *it = add(st, &n);
	if (!it)
		return 0;
	it->origin = ORIGIN_NOTE;
	it->src = it->id;
	snprintf(it->title, sizeof(it->title), "%s", ASK_COOLBOX);
	body[0] = '\0';
	for (const char *p = text; sizeof(body) - at > 8;) {
		size_t line = strcspn(p, "\n");
		if (at)
			body[at++] = '\n';
		seen |= formed(p, line, body + at, sizeof(body) - at);
		at += strlen(body + at);
		if (!p[line])
			break;
		p += line + 1;
	}
	if (seen && marked(seen, marks, sizeof(marks)) > 0)
		snprintf(it->body, sizeof(it->body), "marked: %s\n%s", marks, body);
	else
		snprintf(it->body, sizeof(it->body), "%s", body);
	return it->id;
}

int state_typing(const struct state *st) {
	return typed_into(st) || bar_in(st);
}

static int bar_type(struct item *it, const char *s, size_t n,
                    struct acts *out) {
	struct bar *b = &it->bar;
	if (b->qlen + n > WIRE_QUERY_MAX)
		return -1;
	for (size_t i = 0; i < n; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f)
			return -1;
	memcpy(b->query + b->qlen, s, n);
	b->qlen += n;
	b->query[b->qlen] = '\0';
	query(it, out);
	return 0;
}

int state_type(struct state *st, const char *s, size_t n, struct acts *out) {
	struct item *it = bar_in(st);
	if (it)
		return bar_type(it, s, n, out);
	it = typed_into(st);
	if (!it)
		return -1;
	if (st->field.owner != it->id) {
		field_wipe(&st->field);
		st->field.owner = it->id;
	}
	return field_type(&st->field, it->ask.input, s, n);
}

int state_erase(struct state *st, struct acts *out) {
	struct item *it = bar_in(st);
	if (it) {
		struct bar *b = &it->bar;
		if (!b->qlen)
			return -1;
		do
			b->qlen--;
		while (b->qlen && ((unsigned char)b->query[b->qlen] & 0xc0) == 0x80);
		b->query[b->qlen] = '\0';
		query(it, out);
		return 0;
	}
	it = typed_into(st);
	if (!it || st->field.owner != it->id)
		return -1;
	return field_erase(&st->field);
}

int state_tab(struct state *st, struct acts *out) {
	struct item *it = bar_in(st);
	return it ? choose(st, it, 1, out) : -1;
}

int state_move(struct state *st, int by) {
	struct item *it = bar_in(st);
	if (!it || !it->bar.n)
		return 0;
	int was = it->bar.pick, to = was + by;
	it->bar.pick = to < 0 ? 0 : to >= it->bar.n ? it->bar.n - 1 : to;
	return it->bar.pick != was;
}

int state_enter(struct state *st, struct acts *out) {
	struct item *bar = bar_in(st);
	if (bar)
		return choose(st, bar, 0, out);
	struct item *it = typed_into(st);
	if (!it)
		return -1;
	if (st->field.owner != it->id)
		field_wipe(&st->field);
	if (it->ask.input == INPUT_WORDS && st->field.len &&
	    st->field.text[st->field.len - 1] == ' ')
		st->field.text[--st->field.len] = '\0';
	st->field.owner = 0;
	push(out, ACT_ASK_SECRET, it, 0, NULL);
	push(out, ACT_UNFOCUS, NULL, 0, NULL);
	drop(st, it->id);
	return 0;
}

int state_reveal(struct state *st, int on) {
	struct item *it = typed_into(st);
	int was = st->reveal;
	st->reveal = on && it;
	return st->reveal != was;
}

const struct field *state_field(const struct state *st, unsigned id,
                                int *shown) {
	*shown = 0;
	if (!id || st->field.owner != id)
		return NULL;
	*shown = st->reveal && st->focus == id && !st->locked;
	return &st->field;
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
		settle(st);
		push(out, ACT_FOCUS, NULL, 0, NULL);
		return;
	}
	if (it->origin == ORIGIN_ASK || it->origin == ORIGIN_BAR)
		push(out, ACT_ASK_CANCEL, it, 0, NULL);
	if (it->origin == ORIGIN_DBUS)
		push(out, ACT_DBUS_CLOSED, it, DBUS_DISMISSED, NULL);
	drop(st, id);
}

int state_answer(struct state *st, int n, struct acts *out) {
	struct item *it = st->focus ? find(st, st->focus) : NULL;
	if (it && !st->locked && it->origin == ORIGIN_BAR) {
		if (it->bar.waiting || n < 1 || n > it->bar.n)
			return -1;
		it->bar.pick = n - 1;
		picked(st, it, 0, out);
		return 0;
	}
	if (!it || st->locked || n < 1 || n > it->noptions)
		return -1;
	if (it->origin == ORIGIN_ASK) {
		if (it->ask.answer != ANSWER_OPTIONS)
			return -1;
		push(out, n == 1 ? ACT_ASK_ANSWER : ACT_ASK_CANCEL, it, 0,
		     n == 1 ? it->key[0] : NULL);
	} else if (it->origin == ORIGIN_NETWORKD) {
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
	settle(st);
	return 0;
}

void state_escape(struct state *st, struct acts *out) {
	struct item *it = st->focus ? find(st, st->focus) : NULL;
	if (!st->focus)
		return;
	if (it && (it->origin == ORIGIN_ASK || it->origin == ORIGIN_BAR)) {
		cancel(st, it, out);
		return;
	}
	st->focus = 0;
	settle(st);
	push(out, ACT_UNFOCUS, NULL, 0, NULL);
}

void state_lock(struct state *st, int locked, int64_t now, struct acts *out) {
	st->locked = locked;
	for (int i = 0; locked && i < st->nitems; i++)
		st->item[i].bar.want = WANT_NONE;
	if (locked && st->focus) {
		st->focus = 0;
		push(out, ACT_UNFOCUS, NULL, 0, NULL);
	}
	settle(st);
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
