#ifndef FLARE_PEER_H
#define FLARE_PEER_H

#include <limits.h>
#include <stddef.h>
#include <sys/types.h>

#define PEER_NAME_MAX 64
#define PEER_UIDS 4

enum peer_verdict {
	PEER_OK,
	PEER_NO_SOCKET,
	PEER_UNREADABLE,
	PEER_OTHER_USER,
	PEER_NOT_BOREALIS,
	PEER_NOT_SESSION,
	PEER_MOVED,
};

struct peer_proc {
	pid_t ppid;
	uid_t uid[PEER_UIDS];
	char name[PEER_NAME_MAX];
};

struct peer_want {
	const char *exe;
	const char *session;
	uid_t session_uid;
};

struct peer_seen {
	uid_t self, cred_uid;
	char exe[PATH_MAX];
	struct peer_proc compositor, session;
	pid_t ppid_after;
	int alive;
};

int peer_socket(const char *env);
int peer_field(const char *text, const char *key, long long *value);
int peer_status(const char *text, struct peer_proc *p);
int peer_exe_is(const char *link, const char *want);
enum peer_verdict peer_judge(const struct peer_seen *s,
                             const struct peer_want *w);
const char *peer_why(enum peer_verdict v);

#endif
