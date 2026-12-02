#ifndef FLARE_PAINT_H
#define FLARE_PAINT_H

#include <stdint.h>
#include <tundra/draw.h>

#include "state.h"

#define PAINT_SIZE 20
#define PAINT_HITS (QUEUE_MAX * ALERT_OPTIONS)

struct look {
	struct tdraw_theme *theme;
	struct tdraw_font *font;
	int line;
	uint32_t surface, text, dim, focus;
};

struct hit {
	unsigned id;
	int option;
	int x, y, w, h;
};

int look_load(struct look *l, int size);
void look_free(struct look *l);
void paint_size(const struct look *l, const struct state *st, int *w, int *h);
int paint(struct tdraw_canvas *c, int w, int h, const struct look *l,
          const struct state *st, struct hit *hits);

#endif
