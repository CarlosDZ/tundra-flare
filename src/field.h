#ifndef FLARE_FIELD_H
#define FLARE_FIELD_H

#include <stddef.h>

#include "wire.h"

#define FIELD_MAX WIRE_SECRET_MAX

struct field {
	char text[FIELD_MAX + 1];
	size_t len;
	unsigned owner;
};

void field_wipe(struct field *f);
int field_type(struct field *f, const char *s, size_t n);
int field_erase(struct field *f);
size_t field_chars(const struct field *f);

#endif
