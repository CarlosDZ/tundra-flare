#ifndef FLARE_WIRE_H
#define FLARE_WIRE_H

#include <stddef.h>

#define WIRE_MAX 4096
#define WIRE_HINT_MAX 16
#define WIRE_PROMPT_MAX 2048
#define WIRE_SECRET_MAX 1023

struct wire_ask {
	char hint[WIRE_HINT_MAX + 1];
	char prompt[WIRE_PROMPT_MAX + 1];
};

int wire_hint_ok(const char *hint);
int wire_ask_encode(const char *hint, const char *prompt, char *out,
                    size_t size);
int wire_ask_decode(const char *msg, size_t len, struct wire_ask *a);
int wire_reply_encode(const char *secret, size_t n, char *out, size_t size);
int wire_reply_decode(const char *msg, size_t len, const char **secret,
                      size_t *n);

#endif
