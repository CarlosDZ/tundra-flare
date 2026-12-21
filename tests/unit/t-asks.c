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
static unsigned asked, gone;
static char sock[64];

static void on_ask(void *d, unsigned client, const struct ask *a) {
	(void)d;
	asked = client;
	got = *a;
}

static void on_gone(void *d, unsigned client) {
	(void)d;
	gone = client;
}

static const struct asks_events ev = {on_ask, on_gone, NULL};

static void turn(int ms) {
	struct pollfd pf[ASKS_FDS];
	asks_poll(&q, pf);
	if (poll(pf, ASKS_FDS, ms) > 0)
		asks_process(&q, pf, &ev);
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
	CHECK(asks_open(&q, sock, self) == 0 && stat(sock, &st) == 0 &&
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
	CHECK(asks_open(&q, sock, "/usr/bin/tundra-askpass") == 0,
	      "the socket is taken again after flare ends");
	asked = 0;
	c = client(msg, (size_t)len, p[1], 1);
	CHECK(until(&asked) && got.asker == c && got.pids[0] == c,
	      "a client that is not tundra-askpass asks for itself");
	asks_answer(&q, asked, NULL, 0);
	ended(c);

	asked = gone = 0;
	c = client("TELL\nme", 7, p[1], 1);
	for (int i = 0; i < 10; i++)
		turn(50);
	CHECK(ended(c) == 1 && !asked && !gone,
	      "a broken request is closed with no card");
	asks_close(&q);
	CHECK(stat(sock, &st) < 0, "and the socket goes with flare");
	rmdir(dir);
	return test_summary();
}
