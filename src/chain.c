#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tundra/safetext.h>

#include "chain.h"

#define ELLIPSIS "\xe2\x80\xa6"
#define CHAIN_USE TSAFETEXT_COMMAND
#define ARGS_MAX 256
#define STAT_FIELDS 20

int chain_stat(const char *text, struct link *l) {
	const char *open = strchr(text, '('), *close = strrchr(text, ')');
	long long v[STAT_FIELDS];
	char *end;
	if (!open || !close || close < open ||
	    (size_t)(close - open - 1) >= sizeof(l->comm))
		return -1;
	errno = 0;
	v[0] = strtoll(text, &end, 10);
	if (errno || end == text || *end != ' ' || end + 1 != open || v[0] <= 0 ||
	    v[0] > INT_MAX)
		return -1;
	const char *p = close + 1;
	if (p[0] != ' ' || !p[1] || p[1] == ' ')
		return -1;
	p += 2;
	for (int i = 1; i < STAT_FIELDS; i++) {
		if (*p != ' ')
			return -1;
		p++;
		errno = 0;
		v[i] = strtoll(p, &end, 10);
		if (errno || end == p)
			return -1;
		p = end;
	}
	if (v[1] < 0 || v[1] > INT_MAX || v[19] < 0)
		return -1;
	memcpy(l->comm, open + 1, (size_t)(close - open - 1));
	l->comm[close - open - 1] = '\0';
	l->pid = (pid_t)v[0];
	l->ppid = (pid_t)v[1];
	l->start = (unsigned long long)v[19];
	return 0;
}

struct out {
	char *s;
	size_t size, len;
	int full;
};

static void put(struct out *o, const char *s, size_t n) {
	size_t room = o->size - 1 - (sizeof(ELLIPSIS) - 1);
	if (o->full)
		return;
	if (o->len + n > room) {
		n = room > o->len ? room - o->len : 0;
		while (n && (s[n] & 0xc0) == 0x80)
			n--;
		o->full = 1;
	}
	memcpy(o->s + o->len, s, n);
	o->len += n;
	if (o->full) {
		memcpy(o->s + o->len, ELLIPSIS, sizeof(ELLIPSIS) - 1);
		o->len += sizeof(ELLIPSIS) - 1;
	}
	o->s[o->len] = '\0';
}

static int plain(const char *a) {
	if (!*a)
		return 0;
	for (const unsigned char *p = (const unsigned char *)a; *p; p++)
		if (!(*p >= 0x80 || (*p >= 'a' && *p <= 'z') ||
		      (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
		      strchr("_@%+=:,./-", *p)))
			return 0;
	return 1;
}

static void quoted(struct out *o, const char *a) {
	if (plain(a)) {
		put(o, a, strlen(a));
		return;
	}
	if (strchr(a, '\'') && !strpbrk(a, "\"$`\\!")) {
		put(o, "\"", 1);
		put(o, a, strlen(a));
		put(o, "\"", 1);
		return;
	}
	put(o, "'", 1);
	for (const char *q; (q = strchr(a, '\'')); a = q + 1) {
		put(o, a, (size_t)(q - a));
		put(o, "'\\''", 4);
	}
	put(o, a, strlen(a));
	put(o, "'", 1);
}

static int split(const char *s, size_t len, const char **v) {
	int n = 0;
	for (size_t i = 0; i < len && n < ARGS_MAX; i += strlen(s + i) + 1)
		v[n++] = s + i;
	return n;
}

static int join(const char *const *v, int n, int cut, char *out, size_t size) {
	struct out o = {out, size, 0, 0};
	if (size < sizeof(ELLIPSIS) + 1)
		return -1;
	out[0] = '\0';
	for (int i = 0; i < n; i++) {
		if (i)
			put(&o, " ", 1);
		quoted(&o, v[i]);
	}
	if (cut && !o.full)
		put(&o, ELLIPSIS, sizeof(ELLIPSIS) - 1);
	return n;
}

int chain_join(const char *args, size_t len, int cut, char *out, size_t size) {
	const char *v[ARGS_MAX];
	int n = split(args, len, v);
	return join(v, n, cut || n == ARGS_MAX, out, size);
}

static const struct {
	const char *name;
	char opt;
	int value;
} sudo_long[] = {
    {"background", 'b', 0},
    {"preserve-env", 'E', 2},
    {"edit", 'e', 0},
    {"set-home", 'H', 0},
    {"login", 'i', 0},
    {"remove-timestamp", 'K', 0},
    {"list", 'l', 0},
    {"preserve-groups", 'P', 0},
    {"shell", 's', 0},
    {"other-user", 'U', 1},
    {"validate", 'v', 0},
    {"askpass", 'A', 0},
    {"auth-type", 'a', 1},
    {"bell", 'B', 0},
    {"close-from", 'C', 1},
    {"login-class", 'c', 1},
    {"chdir", 'D', 1},
    {"group", 'g', 1},
    {"help", 'h', 0},
    {"reset-timestamp", 'k', 0},
    {"no-update", 'N', 0},
    {"non-interactive", 'n', 0},
    {"prompt", 'p', 1},
    {"stdin", 'S', 0},
    {"command-timeout", 'T', 1},
    {"user", 'u', 1},
    {"version", 'V', 0},
};

static int long_opt(const char *name, size_t n) {
	int found = -1;
	for (size_t i = 0; i < sizeof(sudo_long) / sizeof(sudo_long[0]); i++) {
		if (strncmp(sudo_long[i].name, name, n))
			continue;
		if (!sudo_long[i].name[n])
			return (int)i;
		found = found == -1 ? (int)i : -2;
	}
	return found;
}

static const char *base(const char *path) {
	const char *s = strrchr(path, '/');
	return s ? s + 1 : path;
}

int chain_sudo(const char *args, size_t len, int cut, char *user, size_t usize,
               char *order, size_t osize) {
	const char *v[ARGS_MAX], *who = "root";
	int n = split(args, len, v), i = 1;
	if (n < 1 || n == ARGS_MAX)
		return -1;
	int edit = !strcmp(base(v[0]), "sudoedit");
	for (; i < n; i++) {
		const char *a = v[i];
		if (!strcmp(a, "--")) {
			i++;
			break;
		}
		if (a[0] != '-' || !a[1])
			break;
		if (a[1] == '-') {
			const char *eq = strchr(a + 2, '=');
			size_t k = eq ? (size_t)(eq - a - 2) : strlen(a + 2);
			int o = k ? long_opt(a + 2, k) : -1;
			if (o < 0 || (eq && !sudo_long[o].value))
				return -1;
			const char *val = eq ? eq + 1 : NULL;
			if (sudo_long[o].value == 1 && !val) {
				if (i + 1 >= n)
					return -1;
				val = v[++i];
			}
			if (sudo_long[o].opt == 'u')
				who = val;
			if (sudo_long[o].opt == 'e')
				edit = 1;
			continue;
		}
		for (int j = 1; a[j]; j++) {
			if (strchr("aCcDgpTUu", a[j])) {
				const char *val = a[j + 1] ? a + j + 1 : NULL;
				if (!val) {
					if (i + 1 >= n)
						return -1;
					val = v[++i];
				}
				if (a[j] == 'u')
					who = val;
				break;
			}
			if (!strchr("ABbEeHhiKklNnPSsVv", a[j]))
				return -1;
			if (a[j] == 'e')
				edit = 1;
		}
	}
	if (!*who || strlen(who) >= usize)
		return -1;
	strcpy(user, who);
	if (i >= n)
		return join(v, n, cut, order, osize) < 0 ? -1 : 0;
	if (!edit)
		return join(v + i, n - i, cut, order, osize) < 0 ? -1 : 0;
	const char *w[ARGS_MAX];
	w[0] = "sudoedit";
	for (int k = i; k < n; k++)
		w[k - i + 1] = v[k];
	return join(w, n - i + 1, cut, order, osize) < 0 ? -1 : 0;
}

static int line_ok(const char *s, size_t n) {
	return n > 0 && !memchr(s, '\n', n);
}

static int copy(char *out, size_t size, const char *s, size_t n) {
	if (n >= size)
		return -1;
	memcpy(out, s, n);
	out[n] = '\0';
	return 0;
}

static int framed(const char *s, const char *pre, const char *suf,
                  const char **mid, size_t *n) {
	size_t ls = strlen(s), lp = strlen(pre), lf = strlen(suf);
	if (ls < lp + lf || strncmp(s, pre, lp) || strcmp(s + ls - lf, suf))
		return -1;
	*mid = s + lp;
	*n = ls - lp - lf;
	return line_ok(*mid, *n) ? 0 : -1;
}

static int host_prompt(const char *s, struct ask *a) {
	static const char pre[] = "The authenticity of host '";
	static const char end[] = "' can't be established";
	static const char fp[] = " key fingerprint is: ";
	static const char last[] = "\nAre you sure you want to continue connecting "
	                           "(yes/no/[fingerprint])? ";
	size_t ls = strlen(s), ll = sizeof(last) - 1;
	if (strncmp(s, pre, sizeof(pre) - 1) || ls < ll ||
	    strcmp(s + ls - ll, last))
		return -1;
	const char *host = s + sizeof(pre) - 1, *q = strstr(host, end);
	if (!q || !line_ok(host, (size_t)(q - host)) ||
	    copy(a->what, sizeof(a->what), host, (size_t)(q - host)) < 0)
		return -1;
	const char *f = strstr(q, fp);
	if (!f)
		return -1;
	const char *type = f;
	while (type > q && type[-1] != '\n')
		type--;
	const char *val = f + sizeof(fp) - 1;
	size_t tn = (size_t)(f - type), vn = strcspn(val, "\n");
	if (type == q || !line_ok(type, tn) || !line_ok(val, vn) ||
	    strchr(type, ' ') < f || tn + 1 + vn >= sizeof(a->detail))
		return -1;
	memcpy(a->detail, type, tn);
	a->detail[tn] = ' ';
	memcpy(a->detail + tn + 1, val, vn);
	a->detail[tn + 1 + vn] = '\0';
	a->kind = ASK_HOST;
	a->answer = ANSWER_OPTIONS;
	return 0;
}

int chain_ssh(const char *prompt, struct ask *a) {
	const char *m;
	size_t n;
	if (framed(prompt, "Enter passphrase for key '", "': ", &m, &n) == 0) {
		a->kind = ASK_KEY;
		a->answer = ANSWER_FIELD;
		return copy(a->what, sizeof(a->what), m, n);
	}
	if (framed(prompt, "Enter PIN for ", ": ", &m, &n) == 0) {
		const char *k = memmem(m, n, " key ", 5);
		if (!k || k == m || k + 5 >= m + n || memchr(m, ' ', (size_t)(k - m)))
			return -1;
		a->kind = ASK_PIN;
		a->answer = ANSWER_FIELD;
		if (copy(a->detail, sizeof(a->detail), m, (size_t)(k - m)) < 0)
			return -1;
		return copy(a->what, sizeof(a->what), k + 5, (size_t)(m + n - k - 5));
	}
	if (framed(prompt, "", "'s password: ", &m, &n) == 0 && memchr(m, '@', n) &&
	    !memchr(m, ' ', n)) {
		a->kind = ASK_PASSWORD;
		a->answer = ANSWER_FIELD;
		return copy(a->what, sizeof(a->what), m, n);
	}
	return host_prompt(prompt, a);
}

static const struct {
	const char *hint;
	enum ask_kind kind;
	enum ask_answer answer;
	enum field_input input;
	int tries;
} coolbox_asks[] = {
    {"branch", ASK_BRANCH, ANSWER_FIELD, INPUT_TEXT, 1},
    {"pin", ASK_BRANCH_PIN, ANSWER_FIELD, INPUT_DIGITS, 1},
    {"previous", ASK_PREVIOUS, ANSWER_FIELD, INPUT_TEXT, 1},
    {"recovery", ASK_RECOVERY, ANSWER_FIELD, INPUT_WORDS, 0},
    {"usb", ASK_USB, ANSWER_WAIT, INPUT_TEXT, 0},
};

static int count(const char *s, size_t n, int *v) {
	*v = 0;
	if (!n || n > 2 || s[0] == '0')
		return -1;
	for (size_t i = 0; i < n; i++) {
		if (s[i] < '0' || s[i] > '9')
			return -1;
		*v = *v * 10 + s[i] - '0';
	}
	return 0;
}

static int tries(const char *s, size_t n, struct ask *a) {
	const char *sp = memchr(s, ' ', n);
	if (!sp || count(s, (size_t)(sp - s), &a->attempt) < 0 ||
	    count(sp + 1, (size_t)(s + n - sp - 1), &a->attempts) < 0 ||
	    a->attempt > a->attempts || a->attempts > ASK_TRIES_MAX)
		return -1;
	return 0;
}

static size_t behalf_line(const char *p, size_t n, pid_t *pid) {
	const char *nl = memrchr(p, '\n', n);
	size_t at = nl ? (size_t)(nl - p) : n, k = n - at;
	long long v = 0;
	*pid = 0;
	if (!nl || k < 6 || k > 15 || memcmp(nl + 1, "for ", 4) || nl[5] == '0')
		return n;
	for (size_t i = 5; i < k; i++) {
		if (nl[i] < '0' || nl[i] > '9')
			return n;
		v = v * 10 + nl[i] - '0';
	}
	if (v > INT_MAX)
		return n;
	*pid = (pid_t)v;
	return at;
}

pid_t chain_for(const struct wire_ask *w) {
	size_t n = strlen(w->prompt);
	pid_t pid;
	if (n && w->prompt[n - 1] == '\n')
		n--;
	behalf_line(w->prompt, n, &pid);
	return pid;
}

int chain_coolbox(const struct wire_ask *w, struct ask *a) {
	size_t i = 0, n = strlen(w->prompt),
	       kinds = sizeof(coolbox_asks) / sizeof(coolbox_asks[0]);
	const char *p = w->prompt;
	while (i < kinds && strcmp(w->hint, coolbox_asks[i].hint))
		i++;
	if (i == kinds)
		return -1;
	if (n && p[n - 1] == '\n')
		n--;
	n = behalf_line(p, n, &a->behalf);
	const char *nl = memchr(p, '\n', n);
	size_t branch = nl ? (size_t)(nl - p) : n;
	if (!branch || (nl != NULL) != coolbox_asks[i].tries ||
	    (nl && tries(nl + 1, n - branch - 1, a) < 0) ||
	    copy(a->what, sizeof(a->what), p, branch) < 0)
		return -1;
	a->kind = coolbox_asks[i].kind;
	a->answer = coolbox_asks[i].answer;
	a->input = coolbox_asks[i].input;
	return 0;
}

static int is_sudo(const struct chain *c, const struct link *l) {
	return (!strcmp(l->comm, "sudo") || !strcmp(l->comm, "sudoedit")) &&
	       l->uid[0] == c->self && (l->uid[1] == 0 || l->uid[2] == 0);
}

static void clip(char *out, size_t size, const char *s) {
	struct out o = {out, size, 0, 0};
	size_t n = strlen(s);
	while (n && s[n - 1] == ' ')
		n--;
	out[0] = '\0';
	put(&o, s, n);
}

static unsigned safe(char *text, size_t size) {
	char raw[ASK_TEXT];
	unsigned marks = 0;
	size_t room = size - (sizeof(ELLIPSIS) - 1);
	snprintf(raw, sizeof(raw), "%s", text);
	ssize_t n = tsafetext_form(CHAIN_USE, raw, strlen(raw), text, room, &marks);
	if (n < 0)
		text[0] = '\0';
	else if ((size_t)n >= room)
		strcat(text, ELLIPSIS);
	return marks;
}

static void safe_all(struct ask *a) {
	a->marks = safe(a->what, sizeof(a->what)) |
	           safe(a->detail, sizeof(a->detail)) |
	           safe(a->who, sizeof(a->who)) | safe(a->order, sizeof(a->order));
}

static int ask_of(const struct chain *c, const struct chain *behalf,
                  const struct wire_ask *w, struct ask *a);

int chain_ask(const struct chain *c, const struct chain *behalf,
              const struct wire_ask *w, struct ask *a) {
	if (ask_of(c, behalf, w, a) < 0)
		return -1;
	safe_all(a);
	return 0;
}

static void for_whom(const struct chain *behalf, struct ask *a) {
	if (!behalf || !behalf->n || behalf->l[0].pid != a->behalf) {
		a->behalf = 0;
		return;
	}
	const struct link *l = &behalf->l[0];
	a->behalf_start = l->start;
	for (int i = 0; i < behalf->n; i++)
		a->pids[a->npids++] = behalf->l[i].pid;
	chain_join(l->cmdline, l->cmdlen, l->cmdcut, a->order, sizeof(a->order));
}

static int ask_of(const struct chain *c, const struct chain *behalf,
                  const struct wire_ask *w, struct ask *a) {
	memset(a, 0, sizeof(*a));
	if (c->n < 1)
		return -1;
	int k = c->askpass && c->n > 1 ? 1 : 0;
	const struct link *asker = &c->l[k];
	const struct link *up = k + 1 < c->n ? &c->l[k + 1] : NULL;
	a->asker = asker->pid;
	a->asker_start = asker->start;
	if (c->coolbox) {
		snprintf(a->who, sizeof(a->who), "%s", ASK_COOLBOX);
		if (chain_coolbox(w, a) < 0)
			return -1;
		for_whom(behalf, a);
		return 0;
	}
	for (int i = 0; i < c->n; i++)
		a->pids[a->npids++] = c->l[i].pid;
	a->answer = !strcmp(w->hint, "none")      ? ANSWER_NONE
	            : !strcmp(w->hint, "confirm") ? ANSWER_OPTIONS
	                                          : ANSWER_FIELD;
	snprintf(a->who, sizeof(a->who), "%s", up ? up->comm : asker->comm);
	if (is_sudo(c, asker)) {
		a->kind = ASK_ROOT;
		a->answer = ANSWER_FIELD;
		a->attempts = ASK_TRIES;
		if (chain_sudo(asker->cmdline, asker->cmdlen, asker->cmdcut, a->what,
		               sizeof(a->what), a->order, sizeof(a->order)) < 0) {
			snprintf(a->what, sizeof(a->what), "root");
			chain_join(asker->cmdline, asker->cmdlen, asker->cmdcut, a->order,
			           sizeof(a->order));
		}
		return 0;
	}
	chain_join(asker->cmdline, asker->cmdlen, asker->cmdcut, a->order,
	           sizeof(a->order));
	if (!strcmp(asker->comm, "ssh") && asker->uid[0] == c->self) {
		struct ask s = *a;
		if (chain_ssh(w->prompt, &s) == 0) {
			*a = s;
			a->attempts = a->kind == ASK_HOST ? 0 : ASK_TRIES;
			return 0;
		}
	}
	a->kind = ASK_DECLARED;
	snprintf(a->who, sizeof(a->who), "%s", asker->comm);
	clip(a->what, sizeof(a->what), w->prompt);
	return 0;
}

const char *chain_kind(enum ask_kind k) {
	switch (k) {
	case ASK_ROOT:
		return "root";
	case ASK_KEY:
		return "key";
	case ASK_PASSWORD:
		return "password";
	case ASK_PIN:
		return "pin";
	case ASK_HOST:
		return "host";
	case ASK_DECLARED:
		return "declared";
	case ASK_BRANCH:
		return "branch";
	case ASK_BRANCH_PIN:
		return "branch-pin";
	case ASK_PREVIOUS:
		return "previous";
	case ASK_RECOVERY:
		return "recovery";
	case ASK_USB:
		return "usb";
	}
	return "unknown";
}
