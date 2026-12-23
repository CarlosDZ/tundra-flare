#ifndef FLARE_WIRE_H
#define FLARE_WIRE_H

#include <stddef.h>

#define WIRE_MAX 4096
#define WIRE_HINT_MAX 16
#define WIRE_PROMPT_MAX 2048
#define WIRE_SECRET_MAX 1023
#define WIRE_LABELS 8
#define WIRE_LABEL_MAX 255
#define WIRE_NOTE_MAX 511
#define WIRE_QUERY_MAX 255
#define WIRE_PICK_BASE 1

enum wire_kind {
	WIRE_BAD,
	WIRE_ASK,
	WIRE_BAR,
	WIRE_NOTE,
	WIRE_LIST,
	WIRE_DONE
};

struct wire_ask {
	char hint[WIRE_HINT_MAX + 1];
	char prompt[WIRE_PROMPT_MAX + 1];
};

struct wire_list {
	int n;
	char label[WIRE_LABELS][WIRE_LABEL_MAX + 1];
};

int wire_hint_ok(const char *hint);
int wire_ask_encode(const char *hint, const char *prompt, char *out,
                    size_t size);
int wire_ask_decode(const char *msg, size_t len, struct wire_ask *a);
int wire_reply_encode(const char *secret, size_t n, char *out, size_t size);
int wire_reply_decode(const char *msg, size_t len, const char **secret,
                      size_t *n);
enum wire_kind wire_kind(const char *msg, size_t len);
int wire_list_decode(const char *msg, size_t len, struct wire_list *l);
int wire_note_decode(const char *msg, size_t len, char *text, size_t size);
int wire_query_encode(const char *text, size_t n, char *out, size_t size);
int wire_pick_encode(int n, int copy, char *out, size_t size);

#endif
