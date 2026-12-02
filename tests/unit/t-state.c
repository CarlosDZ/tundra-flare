#include "alerts.c"
#include "policy.c"
#include "queue.c"
#include "state.c"
#include "test.h"

static struct state st;
static struct acts acts;

static int has(enum act_kind k, const char *key) {
	for (int i = 0; i < acts.n; i++)
		if (acts.a[i].kind == k && (!key || !strcmp(acts.a[i].key, key)))
			return 1;
	return 0;
}

static int reason(int r) {
	for (int i = 0; i < acts.n; i++)
		if (acts.a[i].kind == ACT_DBUS_CLOSED && acts.a[i].reason == r)
			return 1;
	return 0;
}

int main(void) {
	struct policy p;
	policy_default(&p);
	state_init(&st, &p);
	struct alert_msg m;
	alerts_line(
	    "ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on enp8s0 "
	    "ts 1.0 reply force,disconnect info case D -- gateway impersonation",
	    &m);
	CHECK(state_alert(&st, &m) == 0 && st.nitems == 1, "an alert of networkd");
	const char *const acts2[] = {"yes", "Accept", "no", "Decline"};
	struct dbus_notice d = {"/usr/bin/notify-send",
	                        ":1.5",
	                        "Hello",
	                        "there",
	                        NULL,
	                        0,
	                        0,
	                        -1,
	                        -1,
	                        NULL,
	                        0};
	unsigned a = state_dbus(&st, &d);
	d.actions = acts2;
	d.nactions = 4;
	d.summary = "Call";
	unsigned b = state_dbus(&st, &d);
	CHECK(a && b && a != b && st.nitems == 3, "two of D-Bus, one with options");
	unsigned ids[QUEUE_MAX];
	int n = state_visible(&st, ids);
	CHECK(n == 3 && !strcmp(state_item(&st, ids[0])->title,
	                        "tundra-blueice-arp on enp8s0"),
	      "the alert first, being urgent");

	acts.n = 0;
	state_attend(&st, &acts);
	CHECK(has(ACT_FOCUS, NULL) && st.focus == ids[0],
	      "Super + A takes the focus to the alert, which has options");
	acts.n = 0;
	CHECK(state_answer(&st, 3, &acts) < 0 && state_answer(&st, 1, &acts) == 0 &&
	          has(ACT_NETD_REPLY, "force") && acts.a[0].src == 7 &&
	          has(ACT_UNFOCUS, NULL) && st.nitems == 2,
	      "1 answers force to networkd, for its id");
	acts.n = 0;
	state_attend(&st, &acts);
	CHECK(reason(DBUS_DISMISSED) && acts.a[0].src == a && st.nitems == 1,
	      "the next only informs: closed, and its program told");
	acts.n = 0;
	state_attend(&st, &acts);
	state_escape(&st, &acts);
	CHECK(has(ACT_FOCUS, NULL) && has(ACT_UNFOCUS, NULL) && !st.focus &&
	          st.nitems == 1,
	      "Esc goes back without answering");
	acts.n = 0;
	state_attend(&st, &acts);
	state_answer(&st, 2, &acts);
	CHECK(has(ACT_DBUS_ACTION, "no") && reason(DBUS_DISMISSED) && !st.nitems,
	      "2 invokes the second action of D-Bus");

	d.actions = NULL;
	d.nactions = 0;
	unsigned c = state_dbus(&st, &d);
	d.replaces = c;
	d.summary = "Again";
	CHECK(state_dbus(&st, &d) == c && st.nitems == 1 &&
	          !strcmp(state_item(&st, c)->title, "Again"),
	      "replaces_id keeps the id");
	d.sender = ":1.9";
	CHECK(state_dbus(&st, &d) != c && st.nitems == 2,
	      "but not that of another sender");
	acts.n = 0;
	CHECK(state_close(&st, c, &acts) == 0 && reason(DBUS_CLOSED),
	      "CloseNotification");

	state_init(&st, &p);
	alerts_line("ALERT 9 casa alert 111/2 warn by tundra-networkd on enp8s0 ts "
	            "1.0 reply ack,disconnect info case static-taken -- in use",
	            &m);
	state_alert(&st, &m);
	d = (struct dbus_notice){"/usr/bin/x", ":1.2", "Mail", "", NULL, 0, 0,
	                         -1,           -1,     NULL,   0};
	state_dbus(&st, &d);
	acts.n = 0;
	state_lock(&st, 1, 1000, &acts);
	n = state_visible(&st, ids);
	CHECK(n == 1 && state_item(&st, ids[0])->origin == ORIGIN_NETWORKD,
	      "locked: the alert shows, the mail waits");
	state_attend(&st, &acts);
	CHECK(!st.focus && state_answer(&st, 1, &acts) < 0,
	      "and none is answered over the lock");
	state_expire(&st, 100000, &acts);
	CHECK(st.nitems == 2, "the mail does not spend its life while hidden");
	state_lock(&st, 0, 200000, &acts);
	acts.n = 0;
	state_expire(&st, 209999, &acts);
	CHECK(st.nitems == 2, "after unlocking it lives its 10 s");
	state_expire(&st, 210000, &acts);
	CHECK(st.nitems == 1 && reason(DBUS_EXPIRED), "and then goes");
	state_alert_closed(&st, 9);
	CHECK(!st.nitems, "networkd closes its alert");
	d = (struct dbus_notice){"/usr/bin/x", ":1.2", "Pick", "", NULL, 0, 0,
	                         -1,           -1,     acts2,  4};
	unsigned k = state_dbus(&st, &d);
	acts.n = 0;
	CHECK(state_click(&st, k, 3, &acts) < 0 &&
	          state_click(&st, k, 1, &acts) == 0 &&
	          has(ACT_DBUS_ACTION, "yes") && !st.nitems,
	      "a click on an option answers it, without Super + A");
	return test_summary();
}
