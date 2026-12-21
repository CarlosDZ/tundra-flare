#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "peer.h"

int peer_socket(const char *env) {
	long long v = 0;
	if (!env || !*env || strlen(env) > 10)
		return -1;
	for (const char *p = env; *p; p++) {
		if (*p < '0' || *p > '9')
			return -1;
		v = v * 10 + (*p - '0');
	}
	return v > INT_MAX ? -1 : (int)v;
}

static const char *value_of(const char *text, const char *key) {
	size_t n = strlen(key);
	const char *l = text;
	while (l && *l) {
		if (!strncmp(l, key, n) && l[n] == ':')
			return l + n + 1;
		l = strchr(l, '\n');
		if (l)
			l++;
	}
	return NULL;
}

static int number(const char **p, long long *v) {
	*p += strspn(*p, " \t");
	const char *digits = *p + (**p == '-');
	char *end;
	if (*digits < '0' || *digits > '9')
		return -1;
	errno = 0;
	*v = strtoll(*p, &end, 10);
	if (errno || (*end && !strchr(" \t\n", *end)))
		return -1;
	*p = end;
	return 0;
}

int peer_field(const char *text, const char *key, long long *value) {
	const char *p = value_of(text, key);
	return p ? number(&p, value) : -1;
}

int peer_status(const char *text, struct peer_proc *p) {
	const char *name = value_of(text, "Name");
	const char *uid = value_of(text, "Uid");
	long long v;
	size_t n = name && *name == '\t' ? strcspn(++name, "\n") : 0;
	if (!n || !uid || n >= sizeof(p->name))
		return -1;
	memcpy(p->name, name, n);
	p->name[n] = '\0';
	if (peer_field(text, "PPid", &v) < 0 || v < 0)
		return -1;
	p->ppid = (pid_t)v;
	for (int i = 0; i < PEER_UIDS; i++) {
		if (number(&uid, &v) < 0 || v < 0 || v > UINT32_MAX)
			return -1;
		p->uid[i] = (uid_t)v;
	}
	return 0;
}

int peer_exe_is(const char *link, const char *want) {
	size_t n = strlen(want);
	return *want == '/' && !strncmp(link, want, n) &&
	       (!link[n] || !strcmp(link + n, " (deleted)"));
}

static int all(const uid_t *uid, uid_t want) {
	for (int i = 0; i < PEER_UIDS; i++)
		if (uid[i] != want)
			return 0;
	return 1;
}

enum peer_verdict peer_judge(const struct peer_seen *s,
                             const struct peer_want *w) {
	if (!s->alive || s->ppid_after != s->compositor.ppid)
		return PEER_MOVED;
	if (s->cred_uid != s->self || !all(s->compositor.uid, s->self))
		return PEER_OTHER_USER;
	if (!peer_exe_is(s->exe, w->exe))
		return PEER_NOT_BOREALIS;
	if (!all(s->session.uid, w->session_uid) ||
	    strcmp(s->session.name, w->session))
		return PEER_NOT_SESSION;
	return PEER_OK;
}

const char *peer_why(enum peer_verdict v) {
	switch (v) {
	case PEER_OK:
		return "the compositor is the borealis of the session";
	case PEER_NO_SOCKET:
		return "no WAYLAND_SOCKET of borealis";
	case PEER_UNREADABLE:
		return "cannot tell who is at the other end of WAYLAND_SOCKET";
	case PEER_OTHER_USER:
		return "the compositor runs as another user";
	case PEER_NOT_BOREALIS:
		return "the compositor is not tundra-borealis";
	case PEER_NOT_SESSION:
		return "borealis was not started by tundra-icegate";
	case PEER_MOVED:
		return "the compositor changed while checked";
	}
	return "unknown";
}
