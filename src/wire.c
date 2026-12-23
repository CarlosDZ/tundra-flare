#include <stdio.h>
#include <string.h>

#include "wire.h"

int wire_hint_ok(const char *hint) {
	size_t n = hint ? strlen(hint) : 0;
	if (n > WIRE_HINT_MAX)
		return 0;
	for (size_t i = 0; i < n; i++)
		if (hint[i] < 'a' || hint[i] > 'z')
			return 0;
	return 1;
}

int wire_ask_encode(const char *hint, const char *prompt, char *out,
                    size_t size) {
	size_t h = hint ? strlen(hint) : 0, p = strlen(prompt);
	size_t n = 3 + (h ? 1 + h : 0) + 1 + p;
	if (!wire_hint_ok(hint) || p > WIRE_PROMPT_MAX || n > size)
		return -1;
	memcpy(out, "ASK", 3);
	size_t at = 3;
	if (h) {
		out[at++] = ' ';
		memcpy(out + at, hint, h);
		at += h;
	}
	out[at++] = '\n';
	memcpy(out + at, prompt, p);
	return (int)n;
}

int wire_ask_decode(const char *msg, size_t len, struct wire_ask *a) {
	const char *nl = memchr(msg, '\n', len);
	memset(a, 0, sizeof(*a));
	if (!nl || len < 4 || memcmp(msg, "ASK", 3) || memchr(msg, '\0', len))
		return -1;
	size_t head = (size_t)(nl - msg), p = len - head - 1;
	if (head > 3) {
		size_t h = head - 4;
		if (msg[3] != ' ' || !h || h > WIRE_HINT_MAX)
			return -1;
		memcpy(a->hint, msg + 4, h);
		if (!wire_hint_ok(a->hint))
			return -1;
	}
	if (p > WIRE_PROMPT_MAX)
		return -1;
	memcpy(a->prompt, nl + 1, p);
	return 0;
}

int wire_reply_encode(const char *secret, size_t n, char *out, size_t size) {
	if (!secret) {
		if (size < 3)
			return -1;
		memcpy(out, "NO\n", 3);
		return 3;
	}
	if (n > WIRE_SECRET_MAX || 3 + n > size || memchr(secret, '\n', n) ||
	    memchr(secret, '\0', n))
		return -1;
	memcpy(out, "OK\n", 3);
	memcpy(out + 3, secret, n);
	return (int)(3 + n);
}

int wire_reply_decode(const char *msg, size_t len, const char **secret,
                      size_t *n) {
	*secret = NULL;
	*n = 0;
	if (len == 3 && !memcmp(msg, "NO\n", 3))
		return 0;
	if (len < 3 || memcmp(msg, "OK\n", 3) || len - 3 > WIRE_SECRET_MAX ||
	    memchr(msg + 3, '\n', len - 3) || memchr(msg + 3, '\0', len - 3))
		return -1;
	*secret = msg + 3;
	*n = len - 3;
	return 1;
}

static int starts(const char *msg, size_t len, const char *head) {
	size_t n = strlen(head);
	return len >= n && !memcmp(msg, head, n);
}

static int exactly(const char *msg, size_t len, const char *s) {
	return len == strlen(s) && !memcmp(msg, s, len);
}

enum wire_kind wire_kind(const char *msg, size_t len) {
	if (!len || memchr(msg, '\0', len))
		return WIRE_BAD;
	if (starts(msg, len, "ASK\n") || starts(msg, len, "ASK "))
		return WIRE_ASK;
	if (exactly(msg, len, "BAR\n"))
		return WIRE_BAR;
	if (exactly(msg, len, "DONE\n"))
		return WIRE_DONE;
	if (starts(msg, len, "NOTE\n"))
		return WIRE_NOTE;
	if (starts(msg, len, "LIST\n"))
		return WIRE_LIST;
	return WIRE_BAD;
}

int wire_list_decode(const char *msg, size_t len, struct wire_list *l) {
	memset(l, 0, sizeof(*l));
	if (wire_kind(msg, len) != WIRE_LIST)
		return -1;
	const char *p = msg + 5, *end = msg + len;
	if (end > p && end[-1] == '\n')
		end--;
	while (p < end) {
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		size_t n = (size_t)((nl ? nl : end) - p);
		if (!n || n > WIRE_LABEL_MAX || l->n == WIRE_LABELS) {
			memset(l, 0, sizeof(*l));
			return -1;
		}
		memcpy(l->label[l->n++], p, n);
		p += n + (nl ? 1 : 0);
		if (nl && p == end) {
			memset(l, 0, sizeof(*l));
			return -1;
		}
	}
	return l->n;
}

int wire_note_decode(const char *msg, size_t len, char *text, size_t size) {
	if (wire_kind(msg, len) != WIRE_NOTE)
		return -1;
	size_t n = len - 5;
	if (n && msg[len - 1] == '\n')
		n--;
	if (!n || n > WIRE_NOTE_MAX || n >= size)
		return -1;
	memcpy(text, msg + 5, n);
	text[n] = '\0';
	return (int)n;
}

int wire_query_encode(const char *text, size_t n, char *out, size_t size) {
	if (n > WIRE_QUERY_MAX || 6 + n > size || memchr(text, '\n', n) ||
	    memchr(text, '\0', n))
		return -1;
	memcpy(out, "QUERY\n", 6);
	memcpy(out + 6, text, n);
	return (int)(6 + n);
}

int wire_pick_encode(int n, int copy, char *out, size_t size) {
	if (n < 0 || n >= WIRE_LABELS)
		return -1;
	int k = snprintf(out, size, "PICK %d %s\n", n + WIRE_PICK_BASE,
	                 copy ? "copy" : "type");
	return k > 0 && (size_t)k < size ? k : -1;
}
