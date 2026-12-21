#include <sys/socket.h>

#include "chain.c"
#include "compositor.c"
#include "peer.c"
#include "proc.c"
#include "test.h"

static const char status[] = "Name:\ttundra-icegate\n"
                             "Umask:\t0022\n"
                             "State:\tS (sleeping)\n"
                             "Tgid:\t812\n"
                             "Pid:\t812\n"
                             "PPid:\t640\n"
                             "TracerPid:\t0\n"
                             "Uid:\t0\t0\t0\t0\n"
                             "Gid:\t0\t0\t0\t0\n";

static struct peer_seen session(void) {
	struct peer_seen s = {.self = 1000, .cred_uid = 1000, .alive = 1};
	snprintf(s.exe, sizeof(s.exe), "/usr/bin/tundra-borealis");
	s.compositor = (struct peer_proc){812, {1000, 1000, 1000, 1000}, ""};
	snprintf(s.compositor.name, PEER_NAME_MAX, "tundra-borealis");
	s.session = (struct peer_proc){640, {0, 0, 0, 0}, ""};
	snprintf(s.session.name, PEER_NAME_MAX, "tundra-icegate");
	s.ppid_after = 812;
	return s;
}

static void parsing(void) {
	struct peer_proc p;
	long long v;
	CHECK(peer_socket("3") == 3 && peer_socket("0") == 0,
	      "WAYLAND_SOCKET is a number of fd");
	CHECK(peer_socket(NULL) < 0 && peer_socket("") < 0 &&
	          peer_socket("-1") < 0 && peer_socket(" 3") < 0 &&
	          peer_socket("3x") < 0 && peer_socket("99999999999") < 0,
	      "and nothing else");
	CHECK(peer_status(status, &p) == 0 && p.ppid == 640 &&
	          !strcmp(p.name, "tundra-icegate") && p.uid[0] == 0 &&
	          p.uid[3] == 0,
	      "the name, parent and uids of a status");
	CHECK(peer_status("Name:\t tundra-icegate\nPPid:\t1\nUid:\t0\t0\t0\t0\n",
	                  &p) == 0 &&
	          !strcmp(p.name, " tundra-icegate"),
	      "the name kept as it is");
	CHECK(peer_status("Name:\tx\nPPid:\t1\nUid:\t1000\t0\t0\n", &p) < 0,
	      "a status with three uids is refused");
	CHECK(peer_status("Name:\tx\nUid:\t0\t0\t0\t0\n", &p) < 0,
	      "and one with no parent");
	CHECK(peer_field("NSpid:\t7\nPid:\t4242\n", "Pid", &v) == 0 && v == 4242,
	      "the Pid of a pidfd, not its NSpid");
	CHECK(peer_field("Pid:\t-1\n", "Pid", &v) == 0 && v == -1,
	      "and -1 once it ended");
	CHECK(peer_field("Pid:\t12x\n", "Pid", &v) < 0 &&
	          peer_field("flags:\t0\n", "Pid", &v) < 0,
	      "a field that is no number, or missing");
}

static void exe(void) {
	const char *b = "/usr/bin/tundra-borealis";
	CHECK(peer_exe_is(b, b), "the program of borealis");
	CHECK(peer_exe_is("/usr/bin/tundra-borealis (deleted)", b),
	      "and the one updated while it runs");
	CHECK(!peer_exe_is("/usr/bin/tundra-borealis2", b) &&
	          !peer_exe_is("/usr/bin/tundra-borealis (old)", b) &&
	          !peer_exe_is("/home/u/tundra-borealis", b),
	      "not another");
	CHECK(!peer_exe_is("tundra-borealis", "tundra-borealis"),
	      "and only a full path is wanted");
}

static void judge(void) {
	struct peer_want w = {"/usr/bin/tundra-borealis", "tundra-icegate", 0};
	struct peer_seen s = session();
	CHECK(peer_judge(&s, &w) == PEER_OK,
	      "borealis started by icegate is the compositor of the session");
	s = session();
	snprintf(s.exe, sizeof(s.exe), "/home/u/.local/bin/fake");
	CHECK(peer_judge(&s, &w) == PEER_NOT_BOREALIS,
	      "a compositor of the user is refused");
	s = session();
	s.session = (struct peer_proc){900, {1000, 1000, 1000, 1000}, "fake"};
	CHECK(peer_judge(&s, &w) == PEER_NOT_SESSION,
	      "and the real borealis nested in it");
	s = session();
	s.session = (struct peer_proc){900, {1000, 1000, 1000, 1000}, "zsh"};
	CHECK(peer_judge(&s, &w) == PEER_NOT_SESSION,
	      "and borealis run from a shell, LD_PRELOAD or not");
	s = session();
	s.session.uid[0] = 1000;
	CHECK(peer_judge(&s, &w) == PEER_NOT_SESSION,
	      "and a setuid program named tundra-icegate");
	s = session();
	snprintf(s.session.name, PEER_NAME_MAX, "tundra-sudo");
	CHECK(peer_judge(&s, &w) == PEER_NOT_SESSION, "and another of root");
	s = session();
	s.cred_uid = 0;
	CHECK(peer_judge(&s, &w) == PEER_OTHER_USER,
	      "a compositor of another user is refused");
	s = session();
	s.compositor.uid[1] = 0;
	CHECK(peer_judge(&s, &w) == PEER_OTHER_USER, "and one gone setuid");
	s = session();
	s.ppid_after = 1;
	CHECK(peer_judge(&s, &w) == PEER_MOVED,
	      "borealis losing its parent while checked is refused");
	s = session();
	s.alive = 0;
	CHECK(peer_judge(&s, &w) == PEER_MOVED, "and borealis ending");
}

static void inspect(void) {
	int sv[2], p[2];
	struct peer_seen s;
	struct peer_proc up;
	char self[PATH_MAX], path[32], text[TEXT_MAX];
	ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
	self[n > 0 ? n : 0] = '\0';
	snprintf(path, sizeof(path), "/proc/%d", (int)getppid());
	int dir = open(path, O_RDONLY | O_DIRECTORY);
	int read_up = dir >= 0 &&
	              proc_slurp(dir, "status", text, sizeof(text)) == 0 &&
	              peer_status(text, &up) == 0;
	if (dir >= 0)
		close(dir);
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0 || pipe(p) < 0) {
		CHECK(0, "a socketpair and a pipe");
		return;
	}
	CHECK(compositor_inspect(sv[0], &s) == 0 && read_up,
	      "the other end of a socketpair is read");
	CHECK(!strcmp(s.exe, self) && s.cred_uid == getuid() &&
	          s.compositor.ppid == getppid() &&
	          s.ppid_after == s.compositor.ppid && s.alive,
	      "it is this program, with its parent");
	CHECK(!strcmp(s.session.name, up.name) && s.session.uid[0] == up.uid[0],
	      "and the parent is read too");
	struct peer_want w = {self, up.name, up.uid[0]};
	CHECK(peer_judge(&s, &w) == PEER_OK, "and judged");
	CHECK(compositor_inspect(p[0], &s) < 0, "a pipe is no compositor");
	close(sv[0]);
	close(sv[1]);
	close(p[0]);
	close(p[1]);
}

int main(void) {
	parsing();
	exe();
	judge();
	inspect();
	return test_summary();
}
