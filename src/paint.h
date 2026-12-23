#ifndef FLARE_PAINT_H
#define FLARE_PAINT_H

#include <stdint.h>
#include <tundra/draw.h>

#include "glyphs.h"
#include "layout.h"
#include "state.h"

#define PAINT_LINE 24
#define PAINT_HITS (LAYOUT_SHOWN * WIRE_LABELS)
#define PAINT_ART_MAX (1 << 20)

struct art_file {
	void *data;
	size_t len;
	struct tdraw_art *art;
};

struct look {
	struct tdraw_theme *theme;
	struct tdraw_font *title, *body;
	struct layout_look lay;
	struct glyphs digits;
	struct art_file font, answers;
	uint32_t surface, text, dim, focus, red, black, warn;
	int told;
};

struct hit {
	unsigned id;
	int option;
	int x, y, w, h;
};

struct card_view {
	const struct item *it;
	const char *color;
	double life;
	int focused, locked;
	const struct field *field;
	int shown;
};

int look_load(struct look *l, int line);
int look_line(struct look *l, int line);
void look_free(struct look *l);
int look_red(const char *color);
uint32_t look_color(const struct look *l, const char *name);
int card_height(const struct look *l, const struct item *it);
int card_paint(struct tdraw_canvas *c, int x, int y, const struct look *l,
               const struct card_view *v, struct hit *hits, int max);
int more_height(const struct look *l);
void more_paint(struct tdraw_canvas *c, int x, int y, int w,
                const struct look *l, int more);

#endif
