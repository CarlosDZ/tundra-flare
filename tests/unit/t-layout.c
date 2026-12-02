#include "layout.c"
#include "test.h"

static int mono(void *ctx, const char *s, size_t n) {
	int w = 0;
	(void)ctx;
	for (size_t i = 0; i < n; i++)
		w += ((unsigned char)s[i] & 0xC0) != 0x80;
	return w * 10;
}

static int line_is(const char *s, const struct wrapped *w, int i,
                   const char *want) {
	return w->len[i] == strlen(want) &&
	       !strncmp(s + w->start[i], want, w->len[i]);
}

int main(void) {
	struct layout_look l;
	struct card_box c;
	struct wrapped w;
	const char *s =
	    "debian-12.iso esta en Descargas, pulsa para abrir la carpeta";

	layout_look(24, 22, 18, &l);
	CHECK(l.k == 3 && l.button_h == 33,
	      "a pixel of the notices is a seventh of the line, as in the header");
	layout_wrap(s, 200, 3, mono, NULL, &w);
	CHECK(w.n == 3 && line_is(s, &w, 0, "debian-12.iso esta") &&
	          line_is(s, &w, 1, "en Descargas, pulsa") &&
	          line_is(s, &w, 2, "para abrir la") && w.cut,
	      "the body goes by words into three lines, and says it was cut");
	layout_wrap("corto", 200, 3, mono, NULL, &w);
	CHECK(w.n == 1 && !w.cut, "a short one takes one line");
	layout_wrap("unapalabramuylargaquenocabeniaunquesepartaentres", 100, 3,
	            mono, NULL, &w);
	CHECK(w.n == 3 && w.len[0] == 10 && w.cut,
	      "a word longer than the line breaks where it must");
	layout_wrap("dos\nlíneas", 200, 3, mono, NULL, &w);
	CHECK(w.n == 2 && line_is("dos\nlíneas", &w, 1, "líneas"),
	      "a new line starts a line");
	layout_wrap("ñññ ñññ", 40, 3, mono, NULL, &w);
	CHECK(w.n == 2 && w.len[0] == 6, "UTF-8 is never split");

	layout_card(&l, 1, 0, &c);
	CHECK(c.w == 480 && c.inset == 8 && c.stripe_w == 36 && c.text_x == 53 &&
	          c.text_room == 419,
	      "20 lines wide; the stripe, then the text");
	CHECK(c.h == 2 * 8 + 22 + 18 && c.stripe_h == c.h - 16,
	      "title and a line of body, the stripe as tall as the card inside");
	layout_card(&l, 3, 1, &c);
	CHECK(c.answers_y == 8 + 22 + 54 + 6 && c.h == c.answers_y + 33 + 8,
	      "three lines and the answers under them");
	layout_card(&l, 0, 0, &c);
	CHECK(c.h == 16 + 27 + 6, "never shorter than the number of the level");

	int hs[7] = {50, 60, 50, 50, 50, 50, 50}, ys[7];
	CHECK(layout_stack(hs, 2, 20, ys) == 118 && ys[1] == 58,
	      "the cards one under the other, 8 px apart");
	CHECK(layout_stack(hs, 7, 20, ys) == 5 * 8 + 260 + 20 && ys[4] == 242,
	      "five at most, and the strip of the rest under them");
	CHECK(layout_stack(hs, 0, 20, ys) == 0, "none, nothing");
	return test_summary();
}
