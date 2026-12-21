#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "compositor.h"
#include "proc.h"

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
	dir = proc_dir(proc_pid_of(pidfd));
	if (dir < 0 || !proc_alive(pidfd) ||
	    proc_exe(dir, s->exe, sizeof(s->exe)) < 0 ||
	    proc_status(dir, &s->compositor) < 0)
		goto out;
	up = proc_dir(s->compositor.ppid);
	if (up < 0 || proc_status(up, &s->session) < 0 ||
	    proc_status(dir, &again) < 0)
		goto out;
	s->ppid_after = again.ppid;
	s->alive = proc_alive(pidfd);
	r = 0;
out:
	if (up >= 0)
		close(up);
	if (dir >= 0)
		close(dir);
	close(pidfd);
	return r;
}
