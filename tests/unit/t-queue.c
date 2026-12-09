#include "policy.c"
#include "queue.c"
#include "test.h"

static struct policy p;
static struct queue q;

static unsigned add_dbus(int critical, int weight, int64_t ms, int options) {
	struct notice n;
	if (notice_dbus(&p.dbus, critical, weight, NULL, ms, options, &n) < 0)
		return 0;
	return queue_add(&q, &n);
}

static unsigned add_alert(int level, int options) {
	struct notice n;
	notice_alert(&p.networkd, level, options, &n);
	return queue_add(&q, &n);
}

int main(void) {
	const char *t =
	    "dbus {\n\tweight = 0 100\n\tcritical = 90\n\tlife = 10\n}\n"
	    "networkd {\n\tcolors = warn alert\n\tweight = 0 140\n}\n";
	policy_parse(t, strlen(t), &p, NULL, 0);
	struct notice n;
	notice_alert(&p.networkd, 1, 2, &n);
	CHECK(n.urgent && n.weight == 0 && !strcmp(n.color, "warn") &&
	          n.life_ms == NOTICE_NEVER && n.locked,
	      "an alert of level 1: urgent, the least weight, the first color");
	notice_alert(&p.networkd, 10, 0, &n);
	CHECK(n.weight == 140 && !strcmp(n.color, "alert"),
	      "of level 10: the most, the last color");
	notice_alert(&p.networkd, 6, 0, &n);
	CHECK(!strcmp(n.color, "alert") && notice_alert(&p.networkd, 0, 0, &n) < 0,
	      "from 6 the second color; levels 1 to 10");
	notice_dbus(&p.dbus, 0, 300, NULL, 30000, 0, &n);
	CHECK(!n.urgent && n.weight == 100 && n.life_ms == 10000 && !n.locked,
	      "D-Bus: a weight out of range goes to the most, the life to the "
	      "policy, and it waits for the lock");
	notice_dbus(&p.dbus, 1, -1, NULL, -1, 0, &n);
	CHECK(n.urgent && n.weight == 90, "a critical one, with its weight");
	notice_dbus(&p.dbus, 1, 0, NULL, -1, 0, &n);
	CHECK(n.urgent && n.weight == 0, "a critical one may ask for less");
	notice_dbus(&p.dbus, 1, 95, NULL, -1, 0, &n);
	CHECK(n.weight == 90, "but never for more than its weight");
	notice_dbus(&p.dbus, 1, POLICY_WEIGHT_MAX + 1, NULL, -1, 0, &n);
	CHECK(n.weight == 90, "nor out of range");

	queue_init(&q);
	unsigned a = add_dbus(0, -1, -1, 0), b = add_alert(2, 1),
	         c = add_dbus(0, -1, -1, 2), d = add_alert(8, 0),
	         e = add_dbus(1, -1, 0, 0);
	unsigned ids[QUEUE_MAX];
	int k = queue_order(&q, 0, ids);
	CHECK(k == 5 && ids[0] == d && ids[1] == e && ids[2] == b && ids[3] == a &&
	          ids[4] == c,
	      "the urgent first by weight, then the rest by arrival");
	unsigned f = add_dbus(1, 0, 0, 0);
	k = queue_order(&q, 0, ids);
	CHECK(k == 6 && ids[2] == b && ids[3] == f && ids[4] == a,
	      "a critical one that asks for the least: after the alerts, before "
	      "the rest");
	queue_remove(&q, f);
	k = queue_order(&q, 1, ids);
	CHECK(k == 2 && ids[0] == d && ids[1] == b,
	      "with the lock, only those that show");
	unsigned id;
	CHECK(queue_attend(&q, &id) == ATTEND_CLOSE && id == d,
	      "Super + A closes the first if it only informs");
	queue_remove(&q, d);
	CHECK(queue_attend(&q, &id) == ATTEND_CLOSE && id == e &&
	          !queue_remove(&q, e) && queue_attend(&q, &id) == ATTEND_FOCUS &&
	          id == b,
	      "and takes the focus to one with options");

	queue_shown(&q, 1, 1000);
	CHECK(queue_find(&q, a)->expires == NOTICE_NEVER &&
	          queue_next_expiry(&q) == NOTICE_NEVER,
	      "while locked, a hidden one does not spend its life");
	queue_shown(&q, 0, 5000);
	CHECK(queue_find(&q, a)->expires == 15000 && queue_next_expiry(&q) == 15000,
	      "it starts when it shows");
	CHECK(queue_expire(&q, 14999, ids) == 0 &&
	          queue_expire(&q, 15000, ids) == 2 && q.count == 1 &&
	          queue_find(&q, b),
	      "and goes when it ends; an alert stays until attended");
	queue_init(&q);
	for (int i = 0; i < QUEUE_MAX; i++)
		add_dbus(0, -1, -1, 0);
	CHECK(!add_dbus(0, -1, -1, 0), "a full queue takes no more");
	return test_summary();
}
