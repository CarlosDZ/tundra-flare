#include "field.c"
#include "test.h"

int main(void) {
	struct field f;
	memset(&f, 0, sizeof(f));
	CHECK(field_type(&f, "pa", 2) == 0 && field_type(&f, "\xc3\xb1", 2) == 0 &&
	          f.len == 4 && !strcmp(f.text, "pa\xc3\xb1") &&
	          field_chars(&f) == 3,
	      "what is typed goes in, a character at a time");
	CHECK(field_erase(&f) == 0 && !strcmp(f.text, "pa") &&
	          field_erase(&f) == 0 && !strcmp(f.text, "p"),
	      "and Backspace takes a whole character back");
	CHECK(field_type(&f, "\t", 1) < 0 && field_type(&f, "a\nb", 3) < 0 &&
	          field_type(&f, "\x7f", 1) < 0 && !strcmp(f.text, "p"),
	      "control characters never go in");
	f.owner = 4;
	field_wipe(&f);
	int clean = !f.len && !f.owner;
	for (size_t i = 0; i < sizeof(f.text); i++)
		clean = clean && !f.text[i];
	CHECK(clean, "wiping leaves nothing behind");
	CHECK(field_erase(&f) < 0, "and nothing to erase");
	char full[FIELD_MAX + 1];
	memset(full, 'x', FIELD_MAX);
	CHECK(field_type(&f, full, FIELD_MAX) == 0 && field_type(&f, "y", 1) < 0 &&
	          f.len == FIELD_MAX,
	      "up to what sudo and ssh read");
	return test_summary();
}
