#include <string.h>

#include "field.h"

void field_wipe(struct field *f) {
	explicit_bzero(f->text, sizeof(f->text));
	f->len = 0;
	f->owner = 0;
}

static int allowed(enum field_input in, char c, char before) {
	switch (in) {
	case INPUT_DIGITS:
		return c >= '0' && c <= '9';
	case INPUT_WORDS:
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' ||
		       (c == ' ' && before && before != ' ');
	case INPUT_TEXT:
		break;
	}
	return (unsigned char)c >= 0x20 && c != 0x7f;
}

int field_type(struct field *f, enum field_input in, const char *s, size_t n) {
	if (f->len + n > FIELD_MAX)
		return -1;
	for (size_t i = 0; i < n; i++)
		if (!allowed(in, s[i], i ? s[i - 1] : f->len ? f->text[f->len - 1] : 0))
			return -1;
	for (size_t i = 0; i < n; i++)
		f->text[f->len++] =
		    in == INPUT_WORDS && s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i];
	return 0;
}

int field_erase(struct field *f) {
	if (!f->len)
		return -1;
	while (f->len > 1 && ((unsigned char)f->text[f->len - 1] & 0xc0) == 0x80)
		f->text[--f->len] = '\0';
	f->text[--f->len] = '\0';
	return 0;
}

size_t field_chars(const struct field *f) {
	size_t n = 0;
	for (size_t i = 0; i < f->len; i++)
		n += ((unsigned char)f->text[i] & 0xc0) != 0x80;
	return n;
}
