#include "test.h"
#include "wire.c"

int main(void) {
	char m[WIRE_MAX];
	struct wire_ask a;
	const char *s;
	size_t n;
	int k = wire_ask_encode(NULL, "[sudo] password for u: ", m, sizeof(m));
	CHECK(k == 27 && !memcmp(m, "ASK\n[sudo] password for u: ", 27),
	      "a request is ASK and what is asked");
	CHECK(wire_ask_decode(m, (size_t)k, &a) == 0 && !*a.hint &&
	          !strcmp(a.prompt, "[sudo] password for u: "),
	      "and read back");
	k = wire_ask_encode("confirm", "Allow?\nyes or no", m, sizeof(m));
	CHECK(wire_ask_decode(m, (size_t)k, &a) == 0 &&
	          !strcmp(a.hint, "confirm") &&
	          !strcmp(a.prompt, "Allow?\nyes or no"),
	      "with the hint of ssh, and lines in what is asked");
	CHECK(wire_ask_encode("Confirm", "x", m, sizeof(m)) < 0 &&
	          wire_ask_encode("a b", "x", m, sizeof(m)) < 0 &&
	          !wire_hint_ok("abcdefghijklmnopq") && wire_hint_ok(NULL),
	      "a hint is a short word in lowercase, or none");
	CHECK(wire_ask_decode("ASK", 3, &a) < 0 &&
	          wire_ask_decode("ASKx\nhi", 7, &a) < 0 &&
	          wire_ask_decode("ASK \nhi", 7, &a) < 0 &&
	          wire_ask_decode("ASK\nh\0i", 7, &a) < 0 &&
	          wire_ask_decode("TELL\nhi", 7, &a) < 0,
	      "a broken request is refused");
	CHECK(wire_ask_decode("ASK\n", 4, &a) == 0 && !*a.prompt,
	      "and an empty one is not broken");
	char big[WIRE_PROMPT_MAX + 2];
	memset(big, 'a', sizeof(big) - 1);
	big[sizeof(big) - 1] = '\0';
	CHECK(wire_ask_encode(NULL, big, m, sizeof(m)) < 0,
	      "nor is one too long sent");
	k = wire_reply_encode("hunter2", 7, m, sizeof(m));
	CHECK(k == 10 && wire_reply_decode(m, (size_t)k, &s, &n) == 1 && n == 7 &&
	          !memcmp(s, "hunter2", 7),
	      "an answer is OK and the secret");
	k = wire_reply_encode(NULL, 0, m, sizeof(m));
	CHECK(k == 3 && wire_reply_decode(m, (size_t)k, &s, &n) == 0 && !s,
	      "a refusal is NO");
	k = wire_reply_encode("", 0, m, sizeof(m));
	CHECK(wire_reply_decode(m, (size_t)k, &s, &n) == 1 && n == 0,
	      "an empty secret is still an answer");
	CHECK(wire_reply_encode("a\nb", 3, m, sizeof(m)) < 0 &&
	          wire_reply_decode("OK\na\nb", 6, &s, &n) < 0 &&
	          wire_reply_decode("YES", 3, &s, &n) < 0,
	      "a secret has no new line, and a bad answer is refused");

#define MSG(s) s, sizeof(s) - 1
	static const struct {
		const char *m;
		size_t n;
		enum wire_kind kind;
		const char *what;
	} kinds[] = {
	    {MSG("ASK\nthe key"), WIRE_ASK, "a request of tundra-askpass"},
	    {MSG("ASK branch\nwork\n1 3"), WIRE_ASK,
	     "one of coolbox, with its hint"},
	    {MSG("BAR\n"), WIRE_BAR, "the bar"},
	    {MSG("BAR"), WIRE_BAD, "only with its new line"},
	    {MSG("BAR\nx"), WIRE_BAD, "and nothing after it"},
	    {MSG("NOTE\nthe last copy is old"), WIRE_NOTE, "a notice"},
	    {MSG("LIST\ngit\nmail"), WIRE_LIST, "a list"},
	    {MSG("LIST\n"), WIRE_LIST, "an empty one too"},
	    {MSG("DONE\n"), WIRE_DONE, "the USB found"},
	    {MSG("DONE\nx"), WIRE_BAD, "with nothing after it"},
	    {MSG("PICK 1 type\n"), WIRE_BAD, "what flare sends is never read"},
	    {MSG("NOTE\na\0b"), WIRE_BAD, "nor a message with a zero byte"},
	    {"", 0, WIRE_BAD, "nor an empty one"},
	};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
		CHECK(wire_kind(kinds[i].m, kinds[i].n) == kinds[i].kind,
		      kinds[i].what);

	struct wire_list l;
	static const struct {
		const char *m;
		size_t n;
		int count;
		const char *first, *last, *what;
	} lists[] = {
	    {MSG("LIST\ndevel/git\nmail"), 2, "devel/git", "mail",
	     "one label a line, in order"},
	    {MSG("LIST\ndevel/git\nmail\n"), 2, "devel/git", "mail",
	     "with a new line at the end or not"},
	    {MSG("LIST\n"), 0, NULL, NULL, "a list may be empty"},
	    {MSG("LIST\n1\n2\n3\n4\n5\n6\n7\n8"), 8, "1", "8", "up to 8"},
	    {MSG("LIST\n1\n2\n3\n4\n5\n6\n7\n8\n9"), -1, NULL, NULL, "never 9"},
	    {MSG("LIST\ngit\n\nmail"), -1, NULL, NULL, "nor an empty label"},
	    {MSG("LIST\ngit\n\n"), -1, NULL, NULL, "not even the last"},
	    {MSG("LIST git"), -1, NULL, NULL, "nor what is not a list"},
	};
	for (size_t i = 0; i < sizeof(lists) / sizeof(lists[0]); i++) {
		int r = wire_list_decode(lists[i].m, lists[i].n, &l);
		CHECK(r == lists[i].count &&
		          (r <= 0 || (!strcmp(l.label[0], lists[i].first) &&
		                      !strcmp(l.label[r - 1], lists[i].last))) &&
		          (r >= 0 || !l.n),
		      lists[i].what);
	}
	char label[WIRE_LABEL_MAX + 7] = "LIST\n";
	memset(label + 5, 'a', WIRE_LABEL_MAX + 1);
	CHECK(wire_list_decode(label, 5 + WIRE_LABEL_MAX, &l) == 1 &&
	          wire_list_decode(label, 6 + WIRE_LABEL_MAX, &l) < 0,
	      "a label is at most 255 bytes");

	char text[WIRE_NOTE_MAX + 1];
	CHECK(wire_note_decode(MSG("NOTE\nthe last copy is 31 days old\n"), text,
	                       sizeof(text)) == 28 &&
	          !strcmp(text, "the last copy is 31 days old"),
	      "a notice is its text, without the new line that ends it");
	CHECK(wire_note_decode(MSG("NOTE\none\ntwo"), text, sizeof(text)) == 7 &&
	          !strcmp(text, "one\ntwo"),
	      "and it may have lines");
	CHECK(wire_note_decode(MSG("NOTE\n"), text, sizeof(text)) < 0 &&
	          wire_note_decode(MSG("NOTE\n\n"), text, sizeof(text)) < 0,
	      "but not be empty");

	k = wire_query_encode("git", 3, m, sizeof(m));
	CHECK(k == 9 && !memcmp(m, "QUERY\ngit", 9),
	      "flare asks for the names that match what is typed");
	CHECK(wire_query_encode("", 0, m, sizeof(m)) == 6 &&
	          wire_query_encode("a\nb", 3, m, sizeof(m)) < 0,
	      "even nothing, never a new line");
	k = wire_pick_encode(0, 0, m, sizeof(m));
	CHECK(k == 12 && !memcmp(m, "PICK 1 type\n", 12),
	      "Enter on the first label types it");
	k = wire_pick_encode(7, 1, m, sizeof(m));
	CHECK(k == 12 && !memcmp(m, "PICK 8 copy\n", 12),
	      "Tab on the eighth copies it");
	CHECK(wire_pick_encode(8, 0, m, sizeof(m)) < 0 &&
	          wire_pick_encode(-1, 0, m, sizeof(m)) < 0,
	      "and there is no ninth");
	return test_summary();
}
