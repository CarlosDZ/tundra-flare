#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "paint.h"

#define ELLIPSIS "\xe2\x80\xa6"

static uint32_t pick(const struct tdraw_theme *t, const char *name,
                     uint32_t fallback) {
	char own[48];
	if (!t)
		return fallback;
	snprintf(own, sizeof(own), "flare.%s", name);
	return tdraw_theme_color(t, own, tdraw_theme_color(t, name, fallback));
}

uint32_t look_color(const struct look *l, const char *name) {
	return pick(l->theme, name, l->focus);
}

int look_red(const char *color) { return color && !strcmp(color, "alert"); }

static const char *art_dir(const char *env, const char *fallback) {
#ifdef FLARE_TEST
	const char *d = getenv(env);
	if (d && *d)
		return d;
#else
	(void)env;
#endif
	return fallback;
}

static int art_read(struct art_file *a, const char *path,
                    const struct tdraw_theme *t) {
	const char *err;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	a->data = malloc(PAINT_ART_MAX);
	ssize_t n = a->data ? read(fd, a->data, PAINT_ART_MAX) : -1;
	close(fd);
	if (n <= 0 || n >= PAINT_ART_MAX) {
		free(a->data);
		a->data = NULL;
		fprintf(stderr, "tundra-flare: %s: cannot read it\n", path);
		return -1;
	}
	a->len = (size_t)n;
	a->art = tdraw_art_open(a->data, a->len, t, &err);
	if (!a->art) {
		fprintf(stderr, "tundra-flare: %s: %s\n", path, err);
		free(a->data);
		a->data = NULL;
		return -1;
	}
	return 0;
}

static void art_load(struct art_file *a, const char *program, const char *env,
                     const char *name, const struct tdraw_theme *t) {
	const char *base = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
	char path[4200];
	memset(a, 0, sizeof(*a));
	if (base && *base)
		snprintf(path, sizeof(path), "%s/tundra/%s/art/%s.toa", base, program,
		         name);
	else
		snprintf(path, sizeof(path), "%s/.config/tundra/%s/art/%s.toa",
		         home ? home : "", program, name);
	if (art_read(a, path, t) == 0)
		return;
	snprintf(path, sizeof(path), "%s/%s.toa",
	         art_dir(env, !strcmp(program, "flare") ? TUNDRA_FLARE_ART
	                                                : TUNDRA_BOREALIS_ART),
	         name);
	art_read(a, path, t);
}

static void art_free(struct art_file *a) {
	tdraw_art_free(a->art);
	free(a->data);
	memset(a, 0, sizeof(*a));
}

static int text_w(struct tdraw_font *f, const char *s, size_t n) {
	int w = f ? tdraw_text_width(f, s, n) : 0;
	return w > 0 ? w : 0;
}

static int text_h(const struct tdraw_font *f) {
	struct tdraw_font_metrics m;
	if (!f)
		return 0;
	tdraw_font_metrics(f, &m);
	return m.height;
}

int look_line(struct look *l, int line) {
	const char *err;
	int title = line * 5 / 6, body = line * 3 / 4;
	struct tdraw_font *t = tdraw_font_open("ui.bold", title, &err);
	if (!t)
		t = tdraw_font_open("ui", title, &err);
	struct tdraw_font *b = tdraw_font_open("ui", body, &err);
	if (!t || !b) {
		tdraw_font_free(t);
		tdraw_font_free(b);
		if (l->title && l->body)
			return -1;
		if (!l->told)
			fprintf(stderr, "tundra-flare: no ui font, no text: %s\n", err);
		l->told = 1;
		tdraw_font_free(l->title);
		tdraw_font_free(l->body);
		l->title = l->body = NULL;
		layout_look(line, title, body, &l->lay);
		return 0;
	}
	tdraw_font_free(l->title);
	tdraw_font_free(l->body);
	l->title = t;
	l->body = b;
	layout_look(line, text_h(t), text_h(b), &l->lay);
	return 0;
}

int look_load(struct look *l, int line) {
	const char *err;
	memset(l, 0, sizeof(*l));
	l->theme = tdraw_theme_open();
	if (l->theme && tdraw_theme_load(l->theme, &err) < 0) {
		tdraw_theme_free(l->theme);
		l->theme = NULL;
	}
	l->surface = pick(l->theme, "surface", 0xff1f2529);
	l->text = pick(l->theme, "text", 0xffccd2d6);
	l->dim = pick(l->theme, "dim", 0xff889196);
	l->focus = pick(l->theme, "focus", 0xff5c96ff);
	l->red = pick(l->theme, "alert", 0xffff1712);
	l->warn = pick(l->theme, "warn", 0xffd2a408);
	l->black = 0xff000000u;
	art_load(&l->font, "borealis", "TUNDRA_BOREALIS_ART", "font", l->theme);
	art_load(&l->answers, "flare", "TUNDRA_FLARE_ART", "answers", l->theme);
	glyphs_build(&l->digits, l->font.art);
	return look_line(l, line);
}

void look_free(struct look *l) {
	tdraw_font_free(l->title);
	tdraw_font_free(l->body);
	glyphs_free(&l->digits);
	art_free(&l->font);
	art_free(&l->answers);
	tdraw_theme_free(l->theme);
}

static int measure(void *ctx, const char *s, size_t n) {
	return text_w(ctx, s, n);
}

static void wrap(const struct look *l, const struct item *it,
                 struct wrapped *w) {
	struct card_box c;
	layout_card(&l->lay, 0, 0, &c);
	layout_wrap(it->body, c.text_room, LAYOUT_BODY, measure, l->body, w);
}

static int has_field(const struct item *it) {
	return (it->origin == ORIGIN_ASK && it->ask.answer == ANSWER_FIELD) ||
	       it->origin == ORIGIN_BAR;
}

static int has_row(const struct item *it) {
	return it->noptions > 0 || has_field(it);
}

int card_height(const struct look *l, const struct item *it) {
	struct wrapped w;
	struct card_box c;
	if (it->origin == ORIGIN_BAR) {
		layout_bar(&l->lay, it->bar.n, &c);
		return c.h;
	}
	wrap(l, it, &w);
	layout_card(&l->lay, w.n, has_row(it), &c);
	return c.h;
}

static void fit(struct tdraw_font *f, const char *s, size_t n, int room,
                int cut, char *out, size_t size) {
	int dots = text_w(f, ELLIPSIS, strlen(ELLIPSIS));
	if (!cut && text_w(f, s, n) <= room) {
		snprintf(out, size, "%.*s", (int)n, s);
		return;
	}
	while (n > 0) {
		do
			n--;
		while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80);
		if (text_w(f, s, n) + dots <= room)
			break;
	}
	while (n > 0 && s[n - 1] == ' ')
		n--;
	snprintf(out, size, "%.*s%s", (int)n, s, ELLIPSIS);
}

static void words(struct tdraw_canvas *c, struct tdraw_font *f, int x, int y,
                  int room, const char *s, size_t n, int cut, uint32_t color) {
	char buf[ITEM_BODY + 8];
	fit(f, s, n, room, cut, buf, sizeof(buf));
	tdraw_text(c, f, x, y, buf, strlen(buf), color);
}

static void frame(struct tdraw_canvas *c, int x, int y, int w, int h, int k,
                  uint32_t color) {
	tdraw_fill(c, x + k, y, w - 2 * k, k, color);
	tdraw_fill(c, x + k, y + h - k, w - 2 * k, k, color);
	tdraw_fill(c, x, y + k, k, h - 2 * k, color);
	tdraw_fill(c, x + w - k, y + k, k, h - 2 * k, color);
}

static int ink_width(struct tdraw_art *a) {
	int w, h, ink = 0;
	tdraw_art_size(a, &w, &h);
	uint32_t *px = calloc((size_t)w * (size_t)h, sizeof(*px));
	struct tdraw_canvas *t = px ? tdraw_canvas_new(px, w, h, w * 4) : NULL;
	if (t) {
		tdraw_art(t, a, 0, 0, 1, 0);
		for (int j = 0; j < h; j++)
			for (int i = ink; i < w; i++)
				if (px[j * w + i] >> 24)
					ink = i + 1;
	}
	tdraw_canvas_free(t);
	free(px);
	return ink;
}

static int answer_art(const struct look *l, const struct item *it, int i,
                      int *aw, int *ah) {
	if (it->origin != ORIGIN_NETWORKD || !l->answers.art)
		return 0;
	for (int a = 0; tdraw_art_anim(l->answers.art, a); a++)
		if (!strcmp(tdraw_art_anim(l->answers.art, a), it->key[i])) {
			int w;
			tdraw_art_size(l->answers.art, &w, ah);
			tdraw_art_play(l->answers.art, it->key[i], 0);
			tdraw_art_advance(l->answers.art, 0, NULL);
			*aw = ink_width(l->answers.art);
			return *aw > 0;
		}
	return 0;
}

static void tinted(struct tdraw_canvas *c, struct tdraw_art *a, int x, int y,
                   int k, uint32_t color) {
	int w, h;
	tdraw_art_size(a, &w, &h);
	uint32_t *px = calloc((size_t)w * (size_t)h, sizeof(*px));
	struct tdraw_canvas *t = px ? tdraw_canvas_new(px, w, h, w * 4) : NULL;
	if (t) {
		tdraw_art(t, a, 0, 0, 1, 0);
		for (int j = 0; j < h; j++)
			for (int i = 0; i < w; i++)
				if (px[j * w + i] >> 24 > 0x80)
					tdraw_fill(c, x + i * k, y + j * k, k, k, color);
	}
	tdraw_canvas_free(t);
	free(px);
}

static int answers(struct tdraw_canvas *c, int x, int y, int right,
                   const struct look *l, const struct card_view *v, int red,
                   struct hit *hits, int max) {
	const struct item *it = v->it;
	int k = l->lay.k, h = l->lay.button_h, n = 0;
	uint32_t ink = v->locked ? l->dim : red ? l->black : l->text;
	uint32_t number = v->locked    ? l->dim
	                  : red        ? l->black
	                  : v->focused ? l->focus
	                               : l->text;
	for (int i = 0; i < it->noptions; i++) {
		char digit[2] = {(char)('1' + i), 0};
		int dw = l->digits.mask ? glyphs_width(&l->digits, 1, k) : 0;
		int aw = 0, ah = 0, art = answer_art(l, it, i, &aw, &ah);
		int lw =
		    art ? aw * k : text_w(l->body, it->label[i], strlen(it->label[i]));
		int w = 2 * k + 2 * k + dw + 2 * k + (lw > 0 ? lw : 0) + 2 * k + k;
		if (x + w > right)
			break;
		frame(c, x, y, w, h, k, ink);
		int cx = x + 3 * k, cy = y + 2 * k;
		if (l->digits.mask)
			glyphs_draw(&l->digits, c, cx, cy, k, digit, 1, number);
		cx += dw + 2 * k;
		if (art) {
			if (v->locked || red)
				tinted(c, l->answers.art, cx, y + (h - ah * k) / 2, k, ink);
			else
				tdraw_art(c, l->answers.art, cx, y + (h - ah * k) / 2, k, 0);
		} else {
			tdraw_text(c, l->body, cx, y + (h - text_h(l->body)) / 2,
			           it->label[i], strlen(it->label[i]), ink);
		}
		if (n < max)
			hits[n++] = (struct hit){it->id, i + 1, x, y, w, h};
		x += w + 2 * k;
	}
	return n;
}

static size_t tail(struct tdraw_font *f, const char *s, size_t n, int room) {
	size_t at = 0;
	while (at < n && text_w(f, s + at, n - at) > room) {
		do
			at++;
		while (at < n && ((unsigned char)s[at] & 0xC0) == 0x80);
	}
	return at;
}

struct typed {
	const char *s;
	size_t len;
	int dots, words;
};

static size_t chars(const char *s, size_t len) {
	size_t n = 0;
	for (size_t i = 0; i < len; i++)
		n += ((unsigned char)s[i] & 0xc0) != 0x80;
	return n;
}

static int dotted(struct tdraw_canvas *c, int in, int y, int h, int room,
                  const struct look *l, const struct typed *t) {
	int k = l->lay.k, pitch = 3 * k, most = room / pitch, i = 0;
	size_t n = chars(t->s, t->len);
	size_t skip = n > (size_t)most ? n - (size_t)most : 0;
	for (size_t at = 0; at < t->len; at++) {
		if (((unsigned char)t->s[at] & 0xc0) == 0x80)
			continue;
		if (skip) {
			skip--;
			continue;
		}
		if (!(t->words && t->s[at] == ' '))
			tdraw_fill(c, in + i * pitch, y + (h - 2 * k) / 2, 2 * k, 2 * k,
			           l->text);
		i++;
	}
	return in + i * pitch;
}

static void field_paint(struct tdraw_canvas *c, int x, int y, int right,
                        const struct look *l, int focused,
                        const struct typed *t) {
	int k = l->lay.k, h = l->lay.button_h, w = right - x;
	int in = x + 3 * k, room = w - 7 * k, end = in;
	frame(c, x, y, w, h, k, focused ? l->focus : l->dim);
	if (t->len && !t->dots) {
		size_t at = tail(l->body, t->s, t->len, room);
		tdraw_text(c, l->body, in, y + (h - text_h(l->body)) / 2, t->s + at,
		           t->len - at, l->text);
		end = in + text_w(l->body, t->s + at, t->len - at);
	} else if (t->len) {
		end = dotted(c, in, y, h, room, l, t);
	}
	if (focused)
		tdraw_fill(c, end, y + 3 * k, k, h - 6 * k, l->focus);
}

static int bar_paint(struct tdraw_canvas *c, int x, int y, const struct look *l,
                     const struct card_view *v, const struct card_box *b,
                     struct hit *hits, int max) {
	const struct bar *bar = &v->it->bar;
	struct typed q = {bar->query, bar->qlen, 0, 0};
	int k = l->lay.k, left = x + b->text_x, room = b->text_room, n = 0;
	field_paint(c, left, y + b->answers_y, x + b->w - b->inset, l, v->focused,
	            &q);
	for (int i = 0; i < bar->n; i++) {
		int ry = y + b->list_y + i * b->row_h, on = i == bar->pick;
		uint32_t ink = bar->marks[i] ? l->warn : on ? l->text : l->dim;
		if (on)
			frame(c, left, ry, room, b->row_h, k,
			      v->focused ? l->focus : l->dim);
		words(c, l->body, left + 3 * k, ry + (b->row_h - text_h(l->body)) / 2,
		      room - 6 * k, bar->label[i], strlen(bar->label[i]), 0, ink);
		if (n < max)
			hits[n++] =
			    (struct hit){v->it->id, i + 1, left, ry, room, b->row_h};
	}
	return n;
}

int card_paint(struct tdraw_canvas *c, int x, int y, const struct look *l,
               const struct card_view *v, struct hit *hits, int max) {
	const struct item *it = v->it;
	int red = look_red(v->color), k = l->lay.k;
	struct wrapped w;
	struct card_box b;
	wrap(l, it, &w);
	if (it->origin == ORIGIN_BAR)
		layout_bar(&l->lay, it->bar.n, &b);
	else
		layout_card(&l->lay, w.n, has_row(it), &b);
	struct tdraw_pen fill = {red ? l->red : l->surface, 0, 1};
	tdraw_rect(c, (float)x, (float)y, (float)b.w, (float)b.h, 8, &fill);
	uint32_t stripe = red ? l->black : look_color(l, v->color);
	uint32_t title = red ? l->black : l->text, body = red ? l->black : l->dim;
	int sy = y + b.stripe_y, sh = b.stripe_h;
	if (it->level > 0 && l->digits.mask) {
		char n[12];
		snprintf(n, sizeof(n), "%d", it->level);
		int nw = glyphs_width(&l->digits, strlen(n), k) - k;
		glyphs_draw(&l->digits, c, x + b.stripe_x + (b.stripe_w - nw) / 2, sy,
		            k, n, strlen(n), stripe);
		sy += b.number_h;
		sh -= b.number_h;
	}
	double life = v->life < 0 ? 0 : v->life > 1 ? 1 : v->life;
	int full = sh > 0 ? (int)(sh * life + 0.5) : 0;
	full -= full % k;
	if (full > 0)
		tdraw_fill(c, x + b.stripe_x, sy + sh - full, b.stripe_w, full, stripe);
	words(c, l->title, x + b.text_x, y + b.title_y, b.text_room, it->title,
	      strlen(it->title), 0, title);
	for (int i = 0; i < w.n; i++)
		words(c, l->body, x + b.text_x, y + b.body_y + i * l->lay.body_h,
		      b.text_room, it->body + w.start[i],
		      i == w.n - 1 && w.cut ? strcspn(it->body + w.start[i], "\n")
		                            : w.len[i],
		      i == w.n - 1 && w.cut, body);
	if (it->origin == ORIGIN_BAR)
		return bar_paint(c, x, y, l, v, &b, hits, max);
	if (has_field(it)) {
		const struct field *f = v->field;
		struct typed t = {f ? f->text : "", f ? f->len : 0, !v->shown,
		                  it->ask.input == INPUT_WORDS};
		field_paint(c, x + b.text_x, y + b.answers_y, x + b.w - b.inset, l,
		            v->focused, &t);
		return 0;
	}
	if (!it->noptions)
		return 0;
	return answers(c, x + b.text_x, y + b.answers_y, x + b.w - b.inset, l, v,
	               red, hits, max);
}

int more_height(const struct look *l) { return l->lay.body_h + 4 * l->lay.k; }

void more_paint(struct tdraw_canvas *c, int x, int y, int w,
                const struct look *l, int more) {
	char t[16];
	struct tdraw_pen fill = {l->surface, 0, 1};
	int h = more_height(l);
	snprintf(t, sizeof(t), "+%d", more);
	tdraw_rect(c, (float)x, (float)y, (float)w, (float)h, 8, &fill);
	int tw = text_w(l->body, t, strlen(t));
	tdraw_text(c, l->body, x + w - tw - 4 * l->lay.k, y + 2 * l->lay.k, t,
	           strlen(t), l->dim);
}
