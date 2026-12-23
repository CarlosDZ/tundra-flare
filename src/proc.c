#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/fsuid.h>
#include <sys/pidfd.h>
#include <unistd.h>

#include "proc.h"

#define TEXT_MAX 8192

int proc_slurp(int dir, const char *name, char *buf, size_t size) {
	int fd = openat(dir, name, O_RDONLY | O_CLOEXEC);
	size_t n = 0;
	ssize_t k = 0;
	if (fd < 0)
		return -1;
	while (n < size - 1 && (k = read(fd, buf + n, size - 1 - n)) > 0)
		n += (size_t)k;
	close(fd);
	buf[n] = '\0';
	return k < 0 || n == 0 ? -1 : 0;
}

int proc_dir(pid_t pid) {
	char path[32];
	snprintf(path, sizeof(path), "/proc/%d", (int)pid);
	return pid > 0 ? open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
}

int proc_status(int dir, struct peer_proc *p) {
	char buf[TEXT_MAX];
	if (proc_slurp(dir, "status", buf, sizeof(buf)) < 0)
		return -1;
	return peer_status(buf, p);
}

pid_t proc_pid_of(int pidfd) {
	char path[64], buf[TEXT_MAX];
	long long v;
	snprintf(path, sizeof(path), "/proc/self/fdinfo/%d", pidfd);
	if (proc_slurp(AT_FDCWD, path, buf, sizeof(buf)) < 0 ||
	    peer_field(buf, "Pid", &v) < 0 || v <= 0 || v > INT_MAX)
		return -1;
	return (pid_t)v;
}

int proc_exe(int dir, char *buf, size_t size) {
	int was = setfsgid(getgid());
	ssize_t n = readlinkat(dir, "exe", buf, size);
	int e = errno;
	setfsgid((gid_t)was);
	if (setfsgid((gid_t)-1) != was)
		return -1;
	errno = e;
	if (n < 0 || (size_t)n >= size)
		return -1;
	buf[n] = '\0';
	return 0;
}

int proc_alive(int pidfd) { return pidfd_send_signal(pidfd, 0, NULL, 0) == 0; }

static void cmdline_of(int dir, struct link *l) {
	int fd = openat(dir, "cmdline", O_RDONLY | O_CLOEXEC);
	size_t n = 0;
	ssize_t k;
	char more;
	memset(l->cmdline, 0, sizeof(l->cmdline));
	if (fd >= 0) {
		while (n < CHAIN_CMDLINE - 1 &&
		       (k = read(fd, l->cmdline + n, CHAIN_CMDLINE - 1 - n)) > 0)
			n += (size_t)k;
		l->cmdcut = n == CHAIN_CMDLINE - 1 && read(fd, &more, 1) == 1;
		close(fd);
	}
	l->cmdlen = n;
}

static int link_of(pid_t pid, struct link *l, int dir) {
	char buf[TEXT_MAX];
	struct peer_proc st;
	if (proc_slurp(dir, "stat", buf, sizeof(buf)) < 0 ||
	    chain_stat(buf, l) < 0 || l->pid != pid || proc_status(dir, &st) < 0)
		return -1;
	memcpy(l->uid, st.uid, sizeof(l->uid));
	return 0;
}

static void exe_of(int dir, int i, const struct chain_exes *x,
                   struct chain *c) {
	char exe[PATH_MAX];
	if (i > 1 || proc_exe(dir, exe, sizeof(exe)) < 0)
		return;
	if (i) {
		c->borealis = x->borealis && peer_exe_is(exe, x->borealis);
		return;
	}
	c->askpass = x->askpass && peer_exe_is(exe, x->askpass);
	c->coolbox = x->coolbox && peer_exe_is(exe, x->coolbox);
}

int proc_chain(int pidfd, const struct chain_exes *x, struct chain *c) {
	struct link again;
	pid_t pid = proc_pid_of(pidfd);
	memset(c, 0, sizeof(*c));
	c->self = getuid();
	for (int i = 0; i < CHAIN_MAX && pid > 0; i++) {
		struct link *l = &c->l[i];
		int dir = proc_dir(pid), ok = dir >= 0 && link_of(pid, l, dir) == 0;
		if (ok && l->uid[0] != c->self)
			ok = 0;
		if (ok) {
			cmdline_of(dir, l);
			exe_of(dir, i, x, c);
			c->n++;
			pid = l->ppid;
		}
		if (dir >= 0)
			close(dir);
		if (!ok)
			break;
	}
	if (!c->n || !proc_alive(pidfd))
		return -1;
	int dir = proc_dir(c->l[0].pid);
	int same = dir >= 0 && link_of(c->l[0].pid, &again, dir) == 0 &&
	           again.ppid == c->l[0].ppid && again.start == c->l[0].start;
	if (dir >= 0)
		close(dir);
	return same && proc_alive(pidfd) ? 0 : -1;
}

int proc_chain_pid(pid_t pid, const struct chain_exes *x, struct chain *c) {
	int pidfd = pid > 0 ? (int)pidfd_open(pid, 0) : -1;
	if (pidfd < 0)
		return -1;
	int r = proc_chain(pidfd, x, c);
	close(pidfd);
	return r;
}
