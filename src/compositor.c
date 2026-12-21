#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/fsuid.h>
#include <sys/pidfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "compositor.h"

#define TEXT_MAX 8192

static int slurp(int dir, const char *name, char *buf, size_t size) {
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

static int proc_dir(pid_t pid) {
	char path[32];
	snprintf(path, sizeof(path), "/proc/%d", (int)pid);
	return pid > 0 ? open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
}

static int status_of(int dir, struct peer_proc *p) {
	char buf[TEXT_MAX];
	if (slurp(dir, "status", buf, sizeof(buf)) < 0)
		return -1;
	return peer_status(buf, p);
}

static pid_t pid_of(int pidfd) {
	char path[64], buf[TEXT_MAX];
	long long v;
	snprintf(path, sizeof(path), "/proc/self/fdinfo/%d", pidfd);
	if (slurp(AT_FDCWD, path, buf, sizeof(buf)) < 0 ||
	    peer_field(buf, "Pid", &v) < 0 || v <= 0 || v > INT_MAX)
		return -1;
	return (pid_t)v;
}

static int exe_of(int dir, char *buf, size_t size) {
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

static int alive(int pidfd) {
	return pidfd_send_signal(pidfd, 0, NULL, 0) == 0;
}

int compositor_inspect(int fd, struct peer_seen *s) {
	struct ucred cred;
	struct stat st;
	struct peer_proc again;
	socklen_t clen = sizeof(cred), ilen = sizeof(int);
	int domain = 0, pidfd = -1, dir = -1, up = -1, r = -1;
	memset(s, 0, sizeof(*s));
	s->self = getuid();
	if (fstat(fd, &st) < 0 || !S_ISSOCK(st.st_mode) ||
	    getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &ilen) < 0 ||
	    domain != AF_UNIX)
		return -1;
	if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &clen) < 0 ||
	    getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &ilen) < 0) {
		perror("tundra-flare: getsockopt error");
		return -1;
	}
	s->cred_uid = cred.uid;
	dir = proc_dir(pid_of(pidfd));
	if (dir < 0 || !alive(pidfd) || exe_of(dir, s->exe, sizeof(s->exe)) < 0 ||
	    status_of(dir, &s->compositor) < 0)
		goto out;
	up = proc_dir(s->compositor.ppid);
	if (up < 0 || status_of(up, &s->session) < 0 || status_of(dir, &again) < 0)
		goto out;
	s->ppid_after = again.ppid;
	s->alive = alive(pidfd);
	r = 0;
out:
	if (up >= 0)
		close(up);
	if (dir >= 0)
		close(dir);
	close(pidfd);
	return r;
}
