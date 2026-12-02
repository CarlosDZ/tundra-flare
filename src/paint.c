#include <stdio.h>
#include <string.h>

#include "paint.h"

#define WIDTH_LINES 16
#define ELLIPSIS "\xe2\x80\xa6"

static uint32_t pick(const struct tdraw_theme *t, const char *name,
                     uint32_t fallback) {
	char own[48];
	if (!t)
		return fallback;
	snprintf(own, sizeof(own), "flare.%s", name);
	return tdraw_theme_color(t, own, tdraw_theme_color(t, name, fallback));
}

int look_load(struct look *l, int size) {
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
	l->font = tdraw_font_open("ui", size, &err);
	if (!l->font) {
		fprintf(stderr, "tundra-flare: no ui font: %s\n", err);
		return -1;
	}
	struct tdraw_font_metrics m;
	tdraw_font_metrics(l->font, &m);
	l->line = m.height;
	return 0;
}

void look_free(struct look *l) {
	tdraw_font_free(l->font);
	tdraw_theme_free(l->theme);
}

static int pad(const struct look *l) { return l->line / 2; }

static int notice_h(const struct look *l, const struct item *it) {
	int lines = 1 + (it->body[0] != '\0') + (it->noptions > 0);
	return lines * l->line + 2 * pad(l);
}

void paint_size(const struct look *l, const struct state *st, int *w, int *h) {
	unsigned ids[QUEUE_MAX];
	int n = state_visible(st, ids);
	*w = WIDTH_LINES * l->line;
	*h = 0;
	for (int i = 0; i < n; i++)
		*h += notice_h(l, state_item(st, ids[i])) + (i ? pad(l) : 0);
}

static void fit(const struct look *l, const char *s, int room, char *out,
                size_t size) {
	size_t n = strlen(s);
	snprintf(out, size, "%s", s);
	if (tdraw_text_width(l->font, out, strlen(out)) <= room)
		return;
	int dots = tdraw_text_width(l->font, ELLIPSIS, strlen(ELLIPSIS));
	while (n > 0) {
		do
			n--;
		while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80);
		if (tdraw_text_width(l->font, s, n) + dots <= room)
			break;
	}
	snprintf(out, size, "%.*s%s", (int)n, s, ELLIPSIS);
}

static void text(struct tdraw_canvas *c, const struct look *l, int x, int y,
                 int room, const char *s, uint32_t color) {
	char buf[ITEM_BODY + 8];
	fit(l, s, room, buf, sizeof(buf));
	tdraw_text(c, l->font, x, y, buf, strlen(buf), color);
}

int paint(struct tdraw_canvas *c, int w, int h, const struct look *l,
          const struct state *st, struct hit *hits) {
	unsigned ids[QUEUE_MAX];
	int n = state_visible(st, ids), nhits = 0, y = 0, p = pad(l);
	tdraw_fill(c, 0, 0, w, h, 0);
	for (int i = 0; i < n; i++) {
		const struct item *it = state_item(st, ids[i]);
		const struct notice *q = queue_find(&st->queue, ids[i]);
		uint32_t color = pick(l->theme, q->color, l->focus);
		int nh = notice_h(l, it), focused = st->focus == it->id;
		struct tdraw_pen fill = {l->surface, 0, 1};
		struct tdraw_pen line = {focused ? l->focus : color, focused ? 2 : 1,
		                         1};
		tdraw_rect(c, 0.5f, (float)y + 0.5f, (float)w - 1, (float)nh - 1,
		           (float)p / 2, &fill);
		tdraw_rect(c, 0.5f, (float)y + 0.5f, (float)w - 1, (float)nh - 1,
		           (float)p / 2, &line);
		tdraw_fill(c, 0, y + p / 2, p / 3 > 2 ? p / 3 : 2, nh - p, color);
		int x = p + p / 2, room = w - x - p, ty = y + p;
		text(c, l, x, ty, room, it->title, l->text);
		ty += l->line;
		if (it->body[0]) {
			text(c, l, x, ty, room, it->body, l->dim);
			ty += l->line;
		}
		int ox = x;
		for (int k = 0; k < it->noptions; k++) {
			char opt[ALERT_TOKEN + 8];
			snprintf(opt, sizeof(opt), "%d %s", k + 1, it->label[k]);
			int ow = tdraw_text_width(l->font, opt, strlen(opt));
			if (ow < 0 || ox + ow > w - p)
				break;
			tdraw_text(c, l->font, ox, ty, opt, strlen(opt),
			           focused ? l->focus : l->text);
			if (nhits < PAINT_HITS)
				hits[nhits++] =
				    (struct hit){it->id, k + 1, ox, ty, ow, l->line};
			ox += ow + l->line;
		}
		y += nh + p;
	}
	return nhits;
}
