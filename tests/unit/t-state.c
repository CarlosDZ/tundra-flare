#include "alerts.c"
#include "field.c"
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

static struct ask root(pid_t asker) {
	struct ask a;
	memset(&a, 0, sizeof(a));
	a.kind = ASK_ROOT;
	a.answer = ANSWER_FIELD;
	snprintf(a.what, sizeof(a.what), "root");
	snprintf(a.who, sizeof(a.who), "icelink");
	snprintf(a.order, sizeof(a.order), "icelink rule add allow tcp 22");
	a.asker = asker;
	a.asker_start = 77;
	a.attempts = 3;
	return a;
}

static const struct act *act_of(enum act_kind k) {
	for (int i = 0; i < acts.n; i++)
		if (acts.a[i].kind == k)
			return &acts.a[i];
	return NULL;
}

static void asks(void) {
	struct policy p;
	struct alert_msg m;
	unsigned ids[QUEUE_MAX];
	policy_default(&p);
	state_init(&st, &p);
	alerts_line("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on enp8s0 "
	            "ts 1.0 reply force,disconnect info case D -- gateway",
	            &m);
	state_alert(&st, &m);
	struct ask r = root(500);
	unsigned id = state_ask(&st, 31, &r, NULL);
	const struct item *it = state_item(&st, id);
	CHECK(id && it->origin == ORIGIN_ASK && it->src == 31 &&
	          it->ask.attempt == 1 && !it->noptions,
	      "a card of credentials, at its first attempt and with a field");
	CHECK(!strcmp(it->title, "confirm as root") &&
	          !strcmp(it->body, "attempt 1 of 3\n"
	                            "icelink: icelink rule add allow tcp 22"),
	      "saying what, who, the order and the attempt");
	CHECK(state_visible(&st, ids) == 2 && ids[0] == id,
	      "before even the urgent alerts");
	CHECK(state_type(&st, "x", 1) < 0 && !state_typing(&st),
	      "nothing is typed while it waits for Super + A");
	acts.n = 0;
	state_attend(&st, &acts);
	CHECK(st.focus == id && has(ACT_FOCUS, NULL) && state_typing(&st),
	      "Super + A takes the keyboard to it");
	CHECK(state_answer(&st, 1, &acts) < 0, "where digits are no answers");
	CHECK(state_type(&st, "hunter", 6) == 0 && state_type(&st, "22", 2) == 0 &&
	          state_erase(&st) == 0 && !strcmp(st.field.text, "hunter2"),
	      "what is typed goes to its field");
	acts.n = 0;
	CHECK(state_enter(&st, &acts) == 0 && act_of(ACT_ASK_SECRET) &&
	          act_of(ACT_ASK_SECRET)->src == 31 && has(ACT_UNFOCUS, NULL) &&
	          !state_item(&st, id) && !st.focus,
	      "Enter delivers it to its client, and the card goes");
	CHECK(!strcmp(st.field.text, "hunter2") && !st.field.owner,
	      "the field is left for the delivery alone");
	field_wipe(&st.field);

	id = state_ask(&st, 32, &r, NULL);
	CHECK(state_item(&st, id)->ask.attempt == 2 &&
	          strstr(state_item(&st, id)->body, "attempt 2 of 3"),
	      "the same sudo asking again is the second attempt");
	struct ask other = root(501);
	unsigned id2 = state_ask(&st, 33, &other, NULL);
	CHECK(state_item(&st, id2)->ask.attempt == 1, "another sudo, its first");
	acts.n = 0;
	state_ask_gone(&st, 33, &acts);
	CHECK(!state_item(&st, id2), "a client that goes takes its card");
	state_attend(&st, &acts);
	state_type(&st, "abc", 3);
	acts.n = 0;
	state_escape(&st, &acts);
	CHECK(act_of(ACT_ASK_CANCEL) && act_of(ACT_ASK_CANCEL)->src == 32 &&
	          !state_item(&st, id) && !st.field.len && !st.field.text[0],
	      "Esc cancels it, and what was typed is wiped");

	id = state_ask(&st, 34, &r, NULL);
	state_attend(&st, &acts);
	state_type(&st, "abc", 3);
	acts.n = 0;
	state_lock(&st, 1, 0, &acts);
	CHECK(!act_of(ACT_ASK_CANCEL) && has(ACT_UNFOCUS, NULL) && !st.field.len &&
	          state_item(&st, id) && state_visible(&st, ids) == 1 &&
	          ids[0] != id,
	      "the lock hides it without cancelling, and wipes the field");
	acts.n = 0;
	state_attend(&st, &acts);
	CHECK(!st.focus, "nor is it attended over the lock");
	state_lock(&st, 0, 0, &acts);
	CHECK(state_visible(&st, ids) == 2 && ids[0] == id, "it is back unlocked");
	state_attend(&st, &acts);
	state_type(&st, "abc", 3);
	acts.n = 0;
	state_ask_gone(&st, 34, &acts);
	CHECK(!st.field.len && has(ACT_UNFOCUS, NULL),
	      "its client going wipes the field too");

	struct ask host;
	memset(&host, 0, sizeof(host));
	host.kind = ASK_HOST;
	host.answer = ANSWER_OPTIONS;
	snprintf(host.what, sizeof(host.what), "localhost (::1)");
	snprintf(host.detail, sizeof(host.detail), "ED25519 SHA256:x");
	snprintf(host.who, sizeof(host.who), "git");
	id = state_ask(&st, 40, &host, NULL);
	it = state_item(&st, id);
	CHECK(it->noptions == 2 && !strcmp(it->label[0], "yes") &&
	          !strcmp(it->label[1], "no") && !it->ask.attempt &&
	          !strcmp(it->title, "a new server: localhost (::1)"),
	      "a new server has its options, and no attempts");
	state_attend(&st, &acts);
	CHECK(state_type(&st, "y", 1) < 0, "and no field");
	acts.n = 0;
	CHECK(state_answer(&st, 1, &acts) == 0 && has(ACT_ASK_ANSWER, "yes") &&
	          act_of(ACT_ASK_ANSWER)->src == 40,
	      "1 answers yes");
	id = state_ask(&st, 41, &host, NULL);
	acts.n = 0;
	CHECK(state_click(&st, id, 2, &acts) == 0 && act_of(ACT_ASK_CANCEL) &&
	          !act_of(ACT_ASK_ANSWER),
	      "and 2, or its click, says no");

	host.kind = ASK_DECLARED;
	host.answer = ANSWER_NONE;
	snprintf(host.who, sizeof(host.who), "ssh");
	id = state_ask(&st, 42, &host, NULL);
	CHECK(!strcmp(state_item(&st, id)->title, "declared by ssh"),
	      "what an unknown program asks says who declares it");
	acts.n = 0;
	state_attend(&st, &acts);
	CHECK(!state_item(&st, id) && act_of(ACT_ASK_CANCEL),
	      "a notice of ssh is closed with Super + A");

	struct ask r2 = root(700);
	r2.marks = TSAFETEXT_MIXED | TSAFETEXT_BIDI;
	id = state_ask(&st, 43, &r2, NULL);
	CHECK(!strcmp(queue_find(&st.queue, id)->color, STATE_ASK_MARKED) &&
	          !strncmp(state_item(&st, id)->body,
	                   "marked: bidi, mixed\nattempt 1 of 3\n", 35),
	      "a card with text that looks like something else says so, in warn");
	snprintf(r2.order, sizeof(r2.order), "%0500d", 7);
	r2.marks = 0;
	id = state_ask(&st, 44, &r2, NULL);
	const char *body = state_item(&st, id)->body;
	CHECK(strlen(body) < ITEM_BODY &&
	          !strcmp(body + strlen(body) - 3, STATE_ELLIPSIS),
	      "and an order too long for the card ends in an ellipsis");
}

static void windows(void) {
	struct policy p;
	struct ask r = root(600);
	int shown;
	policy_default(&p);
	state_init(&st, &p);
	r.npids = 4;
	r.pids[0] = 601;
	r.pids[1] = 600;
	r.pids[2] = 602;
	r.pids[3] = 603;

	static const struct {
		int window, locked, busy;
		enum ask_answer answer;
		int takes;
		const char *what;
	} rows[] = {
	    {602, 0, 0, ANSWER_FIELD, 1, "the shell of the window in the chain"},
	    {603, 0, 0, ANSWER_FIELD, 1, "the window itself in the chain"},
	    {700, 0, 0, ANSWER_FIELD, 0, "another window waits for Super + A"},
	    {0, 0, 0, ANSWER_FIELD, 0, "no window with the focus, too"},
	    {603, 1, 0, ANSWER_FIELD, 0, "over the lock it never takes it"},
	    {603, 0, 1, ANSWER_FIELD, 0, "nor from a notice being answered"},
	    {603, 0, 0, ANSWER_OPTIONS, 1, "a new server takes it for its options"},
	    {603, 0, 0, ANSWER_NONE, 0, "one that only informs, never"},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		struct alert_msg m;
		state_init(&st, &p);
		alerts_line("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on "
		            "enp8s0 ts 1.0 reply force,disconnect info case D -- x",
		            &m);
		state_alert(&st, &m);
		acts.n = 0;
		if (rows[i].busy)
			state_attend(&st, &acts);
		state_lock(&st, rows[i].locked, 0, &acts);
		state_window(&st, rows[i].window);
		r.answer = rows[i].answer;
		acts.n = 0;
		unsigned id = state_ask(&st, 50, &r, &acts);
		int took = st.focus == id && has(ACT_FOCUS, NULL);
		CHECK(id && took == rows[i].takes, rows[i].what);
	}

	state_init(&st, &p);
	state_window(&st, 603);
	r.answer = ANSWER_FIELD;
	unsigned id = state_ask(&st, 51, &r, &acts);
	CHECK(state_field(&st, id, &shown) == NULL && !shown,
	      "the field is empty until something is typed");
	CHECK(state_reveal(&st, 1) == 1 && st.reveal, "Ctrl+R shows it");
	state_type(&st, "secret", 6);
	CHECK(state_field(&st, id, &shown) == &st.field && shown &&
	          field_chars(&st.field) == 6,
	      "what is typed, while it is held");
	CHECK(state_reveal(&st, 0) == 1 && state_field(&st, id, &shown) && !shown,
	      "and dots again when it is let go");
	state_reveal(&st, 1);
	acts.n = 0;
	state_enter(&st, &acts);
	field_wipe(&st.field);
	unsigned next = state_ask(&st, 52, &r, &acts);
	state_type(&st, "x", 1);
	CHECK(st.focus == next && state_field(&st, next, &shown) && !shown,
	      "the next card starts hidden");
	acts.n = 0;
	state_escape(&st, &acts);
	CHECK(state_reveal(&st, 1) == 0 && !st.reveal,
	      "and with no field to type in, Ctrl+R shows nothing");
}

static void textless(void) {
	struct policy p;
	struct alert_msg m;
	struct ask r = root(600);
	policy_default(&p);
	state_init(&st, &p);
	r.npids = 1;
	r.pids[0] = 600;
	state_window(&st, 600);
	acts.n = 0;
	unsigned id = state_ask(&st, 60, &r, &acts);
	alerts_line("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on "
	            "enp8s0 ts 1.0 reply force,disconnect info case D -- x",
	            &m);
	state_alert(&st, &m);
	acts.n = 0;
	state_textless(&st, 1, &acts);
	CHECK(id && !state_item(&st, id) && act_of(ACT_ASK_CANCEL) &&
	          act_of(ACT_ASK_CANCEL)->src == 60 && has(ACT_UNFOCUS, NULL) &&
	          !st.focus && st.nitems == 1,
	      "without text, a card that asks is cancelled, the notices stay");
	acts.n = 0;
	CHECK(state_ask(&st, 61, &r, &acts) == 0 && st.nitems == 1 && !acts.n,
	      "and the next asks are not shown");
	state_textless(&st, 0, &acts);
	CHECK(state_ask(&st, 62, &r, &acts) != 0 && st.nitems == 2,
	      "with text again, they are");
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
	asks();
	windows();
	textless();
	return test_summary();
}
