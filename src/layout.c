#include <string.h>

#include "layout.h"

void layout_look(int line, int title_h, int body_h, struct layout_look *l) {
	l->line = line > 0 ? line : 1;
	l->k = l->line / LAYOUT_ROWS > 0 ? l->line / LAYOUT_ROWS : 1;
	l->title_h = title_h;
	l->body_h = body_h;
	l->button_h = (LAYOUT_ROWS + 4) * l->k;
}

static size_t next_char(const char *s, size_t i, size_t n) {
	do
		i++;
	while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80);
	return i;
}

void layout_wrap(const char *s, int room, int max, layout_measure m, void *ctx,
                 struct wrapped *w) {
	size_t n = strlen(s), at = 0;
	memset(w, 0, sizeof(*w));
	if (max > LAYOUT_BODY)
		max = LAYOUT_BODY;
	while (at < n && s[at] == ' ')
		at++;
	while (at < n && w->n < max) {
		size_t end = at, fits = at, space = 0;
		while (end < n && s[end] != '\n') {
			size_t next = next_char(s, end, n);
			if (m(ctx, s + at, next - at) > room)
				break;
			end = next;
			if (end < n && s[end] == ' ')
				space = end;
			fits = end;
		}
		if (fits == at)
			fits = next_char(s, at, n);
		else if (fits < n && s[fits] != '\n' && s[fits] != ' ' && space > at)
			fits = space;
		w->start[w->n] = at;
		w->len[w->n] = fits - at;
		w->n++;
		at = fits;
		while (at < n && (s[at] == ' ' || s[at] == '\n'))
			at++;
	}
	w->cut = at < n;
}

void layout_card(const struct layout_look *l, int nbody, int answers,
                 struct card_box *c) {
	int k = l->k;
	c->w = LAYOUT_WIDTH * l->line;
	c->inset = LAYOUT_BORDER + 2 * k;
	c->stripe_x = c->inset;
	c->stripe_w = LAYOUT_STRIPE * k;
	c->text_x = c->stripe_x + c->stripe_w + 3 * k;
	c->text_room = c->w - c->text_x - c->inset;
	c->title_y = c->inset;
	c->body_y = c->title_y + l->title_h;
	c->answers_y = c->body_y + nbody * l->body_h + (answers ? 2 * k : 0);
	c->h = c->answers_y + (answers ? l->button_h : 0) + c->inset;
	c->number_h = (LAYOUT_ROWS + 2) * k;
	if (c->h < 2 * c->inset + c->number_h + 2 * k)
		c->h = 2 * c->inset + c->number_h + 2 * k;
	c->stripe_y = c->inset;
	c->stripe_h = c->h - 2 * c->inset;
	c->list_y = c->h;
	c->row_h = 0;
}

void layout_bar(const struct layout_look *l, int rows, struct card_box *c) {
	int k = l->k;
	layout_card(l, 0, 1, c);
	c->row_h = l->body_h + 2 * k;
	c->list_y = c->answers_y + l->button_h + (rows > 0 ? 2 * k : 0);
	if (rows > 0)
		c->h = c->list_y + rows * c->row_h + c->inset;
	c->stripe_h = c->h - 2 * c->inset;
}

int layout_stack(const int *heights, int n, int more_h, int *ys) {
	int y = 0, shown = n < LAYOUT_SHOWN ? n : LAYOUT_SHOWN;
	for (int i = 0; i < shown; i++) {
		ys[i] = y;
		y += heights[i] + LAYOUT_GAP;
	}
	if (n > shown)
		return y + more_h;
	return shown ? y - LAYOUT_GAP : 0;
}
