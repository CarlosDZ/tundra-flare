#include "field.c"
#include "test.h"

int main(void) {
	struct field f;
	memset(&f, 0, sizeof(f));
	CHECK(field_type(&f, INPUT_TEXT, "pa", 2) == 0 &&
	          field_type(&f, INPUT_TEXT, "\xc3\xb1", 2) == 0 && f.len == 4 &&
	          !strcmp(f.text, "pa\xc3\xb1") && field_chars(&f) == 3,
	      "what is typed goes in, a character at a time");
	CHECK(field_erase(&f) == 0 && !strcmp(f.text, "pa") &&
	          field_erase(&f) == 0 && !strcmp(f.text, "p"),
	      "and Backspace takes a whole character back");
	CHECK(field_type(&f, INPUT_TEXT, "\t", 1) < 0 &&
	          field_type(&f, INPUT_TEXT, "a\nb", 3) < 0 &&
	          field_type(&f, INPUT_TEXT, "\x7f", 1) < 0 && !strcmp(f.text, "p"),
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
	CHECK(field_type(&f, INPUT_TEXT, full, FIELD_MAX) == 0 &&
	          field_type(&f, INPUT_TEXT, "y", 1) < 0 && f.len == FIELD_MAX,
	      "up to what sudo and ssh read");

	static const struct {
		enum field_input in;
		const char *before, *typed;
		int ok;
		const char *after, *what;
	} rows[] = {
	    {INPUT_DIGITS, "", "0", 1, "0", "a PIN takes a digit"},
	    {INPUT_DIGITS, "12", "34", 1, "1234", "and more of them"},
	    {INPUT_DIGITS, "1", "a", 0, "1", "never a letter"},
	    {INPUT_DIGITS, "1", " ", 0, "1", "nor a space"},
	    {INPUT_DIGITS, "1", "\xd9\xa3", 0, "1",
	     "nor a digit of another script"},
	    {INPUT_WORDS, "", "abacus", 1, "abacus", "a code takes words"},
	    {INPUT_WORDS, "abacus", " ", 1, "abacus ", "a space after a word"},
	    {INPUT_WORDS, "", " ", 0, "", "never before the first"},
	    {INPUT_WORDS, "abacus ", " ", 0, "abacus ", "nor after another space"},
	    {INPUT_WORDS, "", "T-Shirt", 1, "t-shirt",
	     "capitals go in small, the hyphen as it is"},
	    {INPUT_WORDS, "x", "7", 0, "x", "never a digit"},
	    {INPUT_WORDS, "x", "\xc3\xb1", 0, "x", "nor a letter outside a to z"},
	    {INPUT_TEXT, "", "p \xc3\xb1", 1, "p \xc3\xb1",
	     "a password takes anything"},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		field_wipe(&f);
		field_type(&f, INPUT_TEXT, rows[i].before, strlen(rows[i].before));
		int r =
		    field_type(&f, rows[i].in, rows[i].typed, strlen(rows[i].typed));
		CHECK((r == 0) == rows[i].ok && !strcmp(f.text, rows[i].after),
		      rows[i].what);
	}
	return test_summary();
}
