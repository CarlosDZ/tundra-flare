#ifndef FLARE_STATE_H
#define FLARE_STATE_H

#include <stdint.h>

#include "alerts.h"
#include "chain.h"
#include "field.h"
#include "policy.h"
#include "queue.h"

#define ITEM_TITLE 160
#define ITEM_BODY 512
#define ITEM_SENDER 64
#define STATE_ACTS 8
#define STATE_TRIES 8
#define STATE_ASK_COLOR "accent"
#define STATE_ASK_MARKED "warn"
#define STATE_ASK_TEXT 1400
#define STATE_ELLIPSIS "\xe2\x80\xa6"
#define BAR_LABEL 160

enum origin {
	ORIGIN_NETWORKD,
	ORIGIN_DBUS,
	ORIGIN_ASK,
	ORIGIN_BAR,
	ORIGIN_NOTE
};

enum bar_want { WANT_NONE, WANT_TYPE, WANT_COPY };

struct bar {
	char query[WIRE_QUERY_MAX + 1];
	size_t qlen;
	char label[WIRE_LABELS][BAR_LABEL];
	unsigned marks[WIRE_LABELS];
	int n, pick, waiting;
	enum bar_want want;
};

struct item {
	unsigned id, src;
	enum origin origin;
	char sender[ITEM_SENDER];
	char title[ITEM_TITLE], body[ITEM_BODY];
	char key[ALERT_OPTIONS][ALERT_TOKEN + 1];
	char label[ALERT_OPTIONS][ALERT_TOKEN + 1];
	int noptions, level;
	struct ask ask;
	struct bar bar;
};

enum act_kind {
	ACT_NETD_REPLY,
	ACT_DBUS_CLOSED,
	ACT_DBUS_ACTION,
	ACT_FOCUS,
	ACT_UNFOCUS,
	ACT_ASK_SECRET,
	ACT_ASK_ANSWER,
	ACT_ASK_CANCEL,
	ACT_BAR_QUERY,
	ACT_BAR_PICK
};

enum dbus_reason { DBUS_EXPIRED = 1, DBUS_DISMISSED = 2, DBUS_CLOSED = 3 };

struct act {
	enum act_kind kind;
	unsigned src;
	int reason;
	char sender[ITEM_SENDER];
	char key[ALERT_TOKEN + 1];
};

struct acts {
	struct act a[STATE_ACTS];
	int n;
};

struct dbus_notice {
	const char *exe, *sender, *summary, *body, *color;
	unsigned replaces;
	int critical, weight;
	int64_t expire_ms;
	const char *const *actions;
	int nactions;
};

struct try {
	pid_t pid;
	unsigned long long start;
	enum ask_kind kind;
	char what[ASK_TEXT];
	int count;
	uint64_t seq;
};

struct state {
	struct policy policy;
	struct queue queue;
	struct item item[QUEUE_MAX];
	int nitems;
	int locked;
	unsigned focus;
	int window, reveal, textless;
	struct field field;
	struct try tries[STATE_TRIES];
	uint64_t tryseq;
};

void state_init(struct state *st, const struct policy *p);
int state_alert(struct state *st, const struct alert_msg *m);
void state_alert_closed(struct state *st, unsigned nid);
unsigned state_dbus(struct state *st, const struct dbus_notice *d);
void state_window(struct state *st, int pid);
void state_textless(struct state *st, int on, struct acts *out);
unsigned state_ask(struct state *st, unsigned client, const struct ask *a,
                   struct acts *out);
void state_ask_gone(struct state *st, unsigned client, struct acts *out);
unsigned state_bar(struct state *st, unsigned client, struct acts *out);
int state_bar_list(struct state *st, unsigned client, const struct wire_list *l,
                   struct acts *out);
const char *state_bar_query(const struct state *st, unsigned client, size_t *n);
unsigned state_note(struct state *st, const char *exe, const char *text);
int state_typing(const struct state *st);
int state_type(struct state *st, const char *s, size_t n, struct acts *out);
int state_erase(struct state *st, struct acts *out);
int state_enter(struct state *st, struct acts *out);
int state_tab(struct state *st, struct acts *out);
int state_move(struct state *st, int by);
int state_reveal(struct state *st, int on);
const struct field *state_field(const struct state *st, unsigned id,
                                int *shown);
int state_close(struct state *st, unsigned id, struct acts *out);
void state_attend(struct state *st, struct acts *out);
int state_answer(struct state *st, int n, struct acts *out);
int state_click(struct state *st, unsigned id, int n, struct acts *out);
void state_escape(struct state *st, struct acts *out);
void state_lock(struct state *st, int locked, int64_t now, struct acts *out);
void state_shown(struct state *st, int64_t now);
void state_expire(struct state *st, int64_t now, struct acts *out);
const struct item *state_item(const struct state *st, unsigned id);
int state_visible(const struct state *st, unsigned *ids);

#endif
