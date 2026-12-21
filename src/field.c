#include <string.h>

#include "field.h"

void field_wipe(struct field *f) {
	explicit_bzero(f->text, sizeof(f->text));
	f->len = 0;
	f->owner = 0;
}

int field_type(struct field *f, const char *s, size_t n) {
	if (f->len + n > FIELD_MAX)
		return -1;
	for (size_t i = 0; i < n; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f)
			return -1;
	memcpy(f->text + f->len, s, n);
	f->len += n;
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
