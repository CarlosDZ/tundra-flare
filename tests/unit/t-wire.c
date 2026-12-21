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
	return test_summary();
}
