#ifndef FLARE_STATE_H
#define FLARE_STATE_H

#include <stdint.h>

#include "alerts.h"
#include "policy.h"
#include "queue.h"

#define ITEM_TITLE 160
#define ITEM_BODY 512
#define ITEM_SENDER 64
#define STATE_ACTS 8

enum origin { ORIGIN_NETWORKD, ORIGIN_DBUS };

struct item {
	unsigned id, src;
	enum origin origin;
	char sender[ITEM_SENDER];
	char title[ITEM_TITLE], body[ITEM_BODY];
	char key[ALERT_OPTIONS][ALERT_TOKEN + 1];
	char label[ALERT_OPTIONS][ALERT_TOKEN + 1];
	int noptions, level;
};

enum act_kind {
	ACT_NETD_REPLY,
	ACT_DBUS_CLOSED,
	ACT_DBUS_ACTION,
	ACT_FOCUS,
	ACT_UNFOCUS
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

struct state {
	struct policy policy;
	struct queue queue;
	struct item item[QUEUE_MAX];
	int nitems;
	int locked;
	unsigned focus;
};

void state_init(struct state *st, const struct policy *p);
int state_alert(struct state *st, const struct alert_msg *m);
void state_alert_closed(struct state *st, unsigned nid);
unsigned state_dbus(struct state *st, const struct dbus_notice *d);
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
