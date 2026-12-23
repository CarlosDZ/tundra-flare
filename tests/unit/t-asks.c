#include <signal.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "asks.c"
#include "chain.c"
#include "peer.c"
#include "proc.c"
#include "test.h"
#include "wire.c"

static struct asks q;
static struct ask got;
static struct wire_list listed;
static unsigned asked, gone, barred, lists;
static char sock[64], noted[WIRE_NOTE_MAX + 1];
static int64_t now = 1000;

static int opened(const char *askpass, const char *coolbox,
                  const char *borealis) {
	struct chain_exes x = {askpass, coolbox, borealis};
	return asks_open(&q, sock, &x);
}

static void on_ask(void *d, unsigned client, const struct ask *a) {
	(void)d;
	asked = client;
	got = *a;
}

static void on_gone(void *d, unsigned client) {
	(void)d;
	gone = client;
}

static void on_bar(void *d, unsigned client) {
	(void)d;
	barred = client;
}

static void on_list(void *d, unsigned client, const struct wire_list *l) {
	(void)d;
	lists = client;
	listed = *l;
}

static void on_note(void *d, const char *text) {
	(void)d;
	snprintf(noted, sizeof(noted), "%s", text);
}

static const struct asks_events ev = {on_ask,  on_gone, on_bar,
                                      on_list, on_note, NULL};

static void turn(int ms) {
	struct pollfd pf[ASKS_FDS];
	asks_poll(&q, pf);
	if (poll(pf, ASKS_FDS, ms) > 0)
		asks_process(&q, pf, now, &ev);
}

static int until(unsigned *what) {
	for (int i = 0; i < 40 && !*what; i++)
		turn(50);
	return *what != 0;
}

static pid_t client(const char *msg, size_t len, int out, int wait) {
	pid_t pid = fork();
	if (pid)
		return pid;
	struct sockaddr_un a = {.sun_family = AF_UNIX};
	char buf[WIRE_MAX];
	snprintf(a.sun_path, sizeof(a.sun_path), "%s", sock);
	int fd = socket(AF_UNIX, SOCK_SEQPACKET, 0);
	if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0 ||
	    send(fd, msg, len, 0) != (ssize_t)len)
		_exit(3);
	if (!wait)
		pause();
	ssize_t n = recv(fd, buf, sizeof(buf), 0);
	if (n > 0 && write(out, buf, (size_t)n) != n)
		_exit(4);
	_exit(n > 0 ? 0 : 1);
}

static pid_t speaks(const char *const *lines, int out) {
	pid_t pid = fork();
	if (pid)
		return pid;
	struct sockaddr_un a = {.sun_family = AF_UNIX};
	char buf[WIRE_MAX];
	snprintf(a.sun_path, sizeof(a.sun_path), "%s", sock);
	int fd = socket(AF_UNIX, SOCK_SEQPACKET, 0);
	if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0)
		_exit(3);
	for (; *lines; lines++) {
		if (**lines == '~')
			pause();
		if (**lines == '>') {
			size_t n = strlen(*lines + 1);
			if (send(fd, *lines + 1, n, 0) != (ssize_t)n)
				_exit(3);
			continue;
		}
		ssize_t n = recv(fd, buf, sizeof(buf), 0);
		if (n < 0 || write(out, n ? buf : "EOF", n ? (size_t)n : 3) < 0 ||
		    write(out, "|", 1) != 1)
			_exit(4);
	}
	_exit(0);
}

static const char *heard(int fd) {
	static char buf[WIRE_MAX + 1];
	ssize_t n = read(fd, buf, sizeof(buf) - 1);
	buf[n > 0 ? n : 0] = '\0';
	return buf;
}

static int ended(pid_t pid) {
	int status;
	return waitpid(pid, &status, 0) == pid && WIFEXITED(status)
	           ? WEXITSTATUS(status)
	           : -1;
}

int main(void) {
	char dir[] = "/tmp/flare-asks.XXXXXX", self[PATH_MAX], msg[WIRE_MAX];
	char reply[WIRE_MAX + 1];
	struct stat st;
	int p[2];
	ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
	self[n > 0 ? n : 0] = '\0';
	if (!mkdtemp(dir) || pipe(p) < 0) {
		CHECK(0, "a directory and a pipe");
		return test_summary();
	}
	snprintf(sock, sizeof(sock), "%s/tundra-flare.socket", dir);
	CHECK(opened(self, NULL, NULL) == 0 && stat(sock, &st) == 0 &&
	          S_ISSOCK(st.st_mode) && (st.st_mode & 0777) == 0600,
	      "flare listens on a socket of its user alone");

	int len = wire_ask_encode(NULL, "the key of my store", msg, sizeof(msg));
	pid_t c = client(msg, (size_t)len, p[1], 1);
	CHECK(until(&asked), "a request makes a card");
	CHECK(got.kind == ASK_DECLARED &&
	          !strcmp(got.what, "the key of my store") &&
	          got.asker == getpid() && got.npids >= 2 && got.pids[0] == c &&
	          got.pids[1] == getpid(),
	      "declared by who started tundra-askpass, seen by its chain");
	CHECK(asks_answer(&q, asked, "s3cret", 6) == 0 && ended(c) == 0,
	      "the answer reaches the client");
	n = read(p[0], reply, sizeof(reply) - 1);
	reply[n > 0 ? n : 0] = '\0';
	CHECK(!strcmp(reply, "OK\ns3cret"), "and it is the secret");
	CHECK(asks_answer(&q, asked, "again", 5) < 0,
	      "a client is answered only once");

	asked = 0;
	c = client(msg, (size_t)len, p[1], 1);
	until(&asked);
	CHECK(asks_answer(&q, asked, NULL, 0) == 0 && ended(c) == 0 &&
	          read(p[0], reply, sizeof(reply) - 1) == 3 &&
	          !memcmp(reply, "NO\n", 3),
	      "a cancel is a refusal");

	asked = 0;
	c = client(msg, (size_t)len, p[1], 0);
	int waiting = until(&asked);
	kill(c, SIGTERM);
	CHECK(waiting && ended(c) < 0 && until(&gone) && gone == asked,
	      "a client that goes before its answer is gone");

	asks_close(&q);
	CHECK(opened("/usr/bin/tundra-askpass", NULL, NULL) == 0,
	      "the socket is taken again after flare ends");
	asked = 0;
	c = client(msg, (size_t)len, p[1], 1);
	CHECK(until(&asked) && got.asker == c && got.pids[0] == c,
	      "a client that is not tundra-askpass asks for itself");
	asks_answer(&q, asked, NULL, 0);
	ended(c);
	heard(p[0]);

	asked = gone = 0;
	c = client("TELL\nme", 7, p[1], 1);
	for (int i = 0; i < 10; i++)
		turn(50);
	CHECK(ended(c) == 1 && !asked && !gone,
	      "a broken request is closed with no card");
	asks_close(&q);
	CHECK(opened("/usr/bin/tundra-askpass", self, self) == 0,
	      "flare knows coolbox by its program");
	static const char *const bar[] = {">BAR\n", "<", ">LIST\ngit\nmail",
	                                  "<",      "<", NULL};
	c = speaks(bar, p[1]);
	CHECK(until(&barred), "coolbox asks for the bar");
	CHECK(asks_query(&q, barred, "", 0) == 0 && until(&lists) &&
	          lists == barred && listed.n == 2 &&
	          !strcmp(listed.label[1], "mail"),
	      "and answers what flare queries with its list");
	CHECK(asks_query(&q, 999, "x", 1) < 0 && asks_pick(&q, 999, 0, 0, now) < 0,
	      "only to a bar that is there");
	CHECK(asks_pick(&q, barred, 1, 0, now) == 0 && ended(c) == 0,
	      "the pick goes and the bar ends");
	CHECK(!strcmp(heard(p[0]), "QUERY\n|PICK 2 type\n|EOF|"),
	      "the query, the pick and nothing else");
	CHECK(!gone, "a bar picked is not gone");

	char ask[WIRE_MAX];
	barred = lists = 0;
	static const char *const stays[] = {">BAR\n", "<", ">LIST\ngit",
	                                    "<",      "~", NULL};
	pid_t b = speaks(stays, p[1]);
	until(&barred);
	asks_query(&q, barred, "", 0);
	until(&lists);
	CHECK(asks_pick(&q, barred, 1, 0, now) == 0 && q.picked.pid == b,
	      "a bar that borealis started is picked");
	asked = 0;
	snprintf(ask, sizeof(ask), "ASK branch\ndevel\n1 3\nfor %d", (int)b);
	char said[WIRE_MAX + 1];
	snprintf(said, sizeof(said), ">%s", ask);
	const char *const speak[] = {said, "<", NULL};
	c = speaks(speak, p[1]);
	CHECK(until(&asked) && got.behalf == b && got.picked && got.npids >= 2 &&
	          got.pids[0] == b && got.pids[1] == getpid() && *got.order,
	      "what coolbox asks for it, then, takes the keyboard");
	asks_answer(&q, asked, NULL, 0);
	ended(c);
	asked = 0;
	now += ASKS_PICKED_MS;
	c = speaks(speak, p[1]);
	CHECK(until(&asked) && got.behalf == b && !got.picked && got.npids >= 2,
	      "but not 5 s after the pick");
	asks_answer(&q, asked, NULL, 0);
	ended(c);
	kill(b, SIGTERM);
	ended(b);
	heard(p[0]);

	asked = 0;
	static const char *const nobody[] = {
	    ">ASK branch\ndevel\n1 3\nfor 2147483647", "<", NULL};
	c = speaks(nobody, p[1]);
	CHECK(until(&asked) && got.kind == ASK_BRANCH && !got.behalf &&
	          !got.npids && !*got.order && !got.picked,
	      "a pid of nobody is no for");
	asks_answer(&q, asked, NULL, 0);
	ended(c);
	heard(p[0]);
	if (stat("/proc/1", &st) == 0 && st.st_uid != getuid()) {
		asked = 0;
		static const char *const root[] = {">ASK branch\ndevel\n1 3\nfor 1",
		                                   "<", NULL};
		c = speaks(root, p[1]);
		CHECK(until(&asked) && !got.behalf && !got.npids,
		      "nor one of another user");
		asks_answer(&q, asked, NULL, 0);
		ended(c);
		heard(p[0]);
	}

	barred = lists = 0;
	static const char *const unasked[] = {">BAR\n", ">TELL\n", "<", NULL};
	c = speaks(unasked, p[1]);
	until(&barred);
	CHECK(until(&gone) && gone == barred && ended(c) == 0,
	      "what is not a list ends the bar");
	heard(p[0]);

	static const char *const note[] = {">NOTE\nthe last copy is old", "<",
	                                   NULL};
	gone = 0;
	c = speaks(note, p[1]);
	for (int i = 0; i < 40 && !*noted; i++)
		turn(50);
	CHECK(!strcmp(noted, "the last copy is old") && ended(c) == 0 &&
	          !strcmp(heard(p[0]), "EOF|") && !gone,
	      "a notice of coolbox is shown, and flare hangs up");

	asked = gone = 0;
	static const char *const usb[] = {">ASK usb\nwork", ">DONE\n", "<", NULL};
	c = speaks(usb, p[1]);
	CHECK(until(&asked) && got.kind == ASK_USB && !strcmp(got.who, "coolbox") &&
	          !strcmp(got.what, "work"),
	      "coolbox asks for its USB");
	CHECK(until(&gone) && gone == asked && ended(c) == 0,
	      "and DONE takes its card");
	heard(p[0]);

	asked = gone = 0;
	static const char *const pin[] = {">ASK pin\ncrypto\n2 3", "<", NULL};
	c = speaks(pin, p[1]);
	CHECK(until(&asked) && got.kind == ASK_BRANCH_PIN && got.attempt == 2,
	      "and its PIN");
	CHECK(asks_answer(&q, asked, "1234", 4) == 0 && ended(c) == 0,
	      "answered as tundra-askpass is");
	CHECK(!strcmp(heard(p[0]), "OK\n1234|"), "with OK and what was typed");

	asked = barred = 0;
	*noted = '\0';
	static const char *const odd[] = {">LIST\ngit", "<", NULL};
	c = speaks(odd, p[1]);
	for (int i = 0; i < 10; i++)
		turn(50);
	CHECK(ended(c) == 0 && !lists && !barred,
	      "a list nobody asked for is closed");
	heard(p[0]);

	asks_close(&q);
	CHECK(opened("/usr/bin/tundra-askpass", "/usr/bin/coolbox", self) == 0,
	      "with another program");
	static const char *const fake[] = {">BAR\n", "<", NULL};
	c = speaks(fake, p[1]);
	for (int i = 0; i < 10; i++)
		turn(50);
	CHECK(ended(c) == 0 && !barred, "the bar is refused");
	asks_close(&q);
	opened("/usr/bin/tundra-askpass", self, "/usr/bin/tundra-borealis");
	barred = lists = 0;
	b = speaks(stays, p[1]);
	until(&barred);
	asks_query(&q, barred, "", 0);
	until(&lists);
	asks_pick(&q, barred, 1, 0, now);
	asked = 0;
	snprintf(ask, sizeof(ask), "ASK branch\ndevel\n1 3\nfor %d", (int)b);
	snprintf(said, sizeof(said), ">%s", ask);
	c = speaks(speak, p[1]);
	CHECK(until(&asked) && got.behalf == b && !got.picked && !q.picked.pid,
	      "a bar not started by borealis never takes the keyboard");
	asks_answer(&q, asked, NULL, 0);
	ended(c);
	kill(b, SIGTERM);
	ended(b);
	heard(p[0]);
	asks_close(&q);
	opened("/usr/bin/tundra-askpass", "/usr/bin/coolbox", self);
	c = speaks(note, p[1]);
	for (int i = 0; i < 10; i++)
		turn(50);
	CHECK(ended(c) == 0 && !*noted, "and so is the notice");
	asked = 0;
	static const char *const card[] = {">ASK branch\ndevel\n1 3", "<", NULL};
	c = speaks(card, p[1]);
	CHECK(until(&asked) && got.kind == ASK_DECLARED,
	      "and a card of a branch is only declared");
	asks_answer(&q, asked, NULL, 0);
	ended(c);
	heard(p[0]);

	static const struct {
		enum asks_mode mode;
		enum wire_kind kind;
		int coolbox;
		enum asks_step step;
		const char *what;
	} steps[] = {
	    {CLIENT_NEW, WIRE_ASK, 0, STEP_ASK, "anyone asks for a card"},
	    {CLIENT_NEW, WIRE_BAR, 1, STEP_BAR, "coolbox for the bar"},
	    {CLIENT_NEW, WIRE_BAR, 0, STEP_END, "nobody else"},
	    {CLIENT_NEW, WIRE_NOTE, 1, STEP_NOTE, "coolbox shows a notice"},
	    {CLIENT_NEW, WIRE_NOTE, 0, STEP_END, "nobody else"},
	    {CLIENT_NEW, WIRE_LIST, 1, STEP_END, "a list comes only to a bar"},
	    {CLIENT_NEW, WIRE_DONE, 1, STEP_END, "DONE only to a USB"},
	    {CLIENT_BAR, WIRE_LIST, 1, STEP_LIST, "a bar takes lists"},
	    {CLIENT_BAR, WIRE_BAR, 1, STEP_END, "and nothing else"},
	    {CLIENT_USB, WIRE_DONE, 1, STEP_END, "DONE ends the card of a USB"},
	    {CLIENT_CARD, WIRE_ASK, 1, STEP_END, "a card is asked once"},
	    {CLIENT_CARD, WIRE_LIST, 1, STEP_END, "and has no list"},
	};
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
		CHECK(asks_step(steps[i].mode, steps[i].kind, steps[i].coolbox) ==
		          steps[i].step,
		      steps[i].what);

	static const struct asks_pick none, pick = {100, 7, 1000};
	static const struct {
		const struct asks_pick *p;
		pid_t pid;
		unsigned long long start;
		int64_t now;
		int fresh;
		const char *what;
	} fresh[] = {
	    {&pick, 100, 7, 1000, 1, "a pick is fresh when made"},
	    {&pick, 100, 7, 5999, 1, "and for 5 s"},
	    {&pick, 100, 7, 6000, 0, "not after"},
	    {&pick, 100, 7, 999, 0, "nor before it"},
	    {&pick, 100, 8, 1000, 0, "nor for another process with its pid"},
	    {&pick, 101, 7, 1000, 0, "nor another pid"},
	    {&none, 0, 0, 0, 0, "and there is none at first"},
	};
	for (size_t i = 0; i < sizeof(fresh) / sizeof(fresh[0]); i++)
		CHECK(asks_fresh(fresh[i].p, fresh[i].pid, fresh[i].start,
		                 fresh[i].now) == fresh[i].fresh,
		      fresh[i].what);

	asks_close(&q);
	CHECK(stat(sock, &st) < 0, "and the socket goes with flare");
	rmdir(dir);
	return test_summary();
}
