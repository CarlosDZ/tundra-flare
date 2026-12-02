#ifndef FLARE_GLYPHS_H
#define FLARE_GLYPHS_H

#include <stddef.h>
#include <stdint.h>

#define GLYPHS_MAX 128

struct tdraw_art;
struct tdraw_canvas;

struct glyphs {
	int w, h;
	uint8_t *mask;
	unsigned char have[GLYPHS_MAX];
};

const char *glyphs_name(char c, char buf[2]);

int glyphs_build(struct glyphs *g, struct tdraw_art *font);
void glyphs_free(struct glyphs *g);

int glyphs_width(const struct glyphs *g, size_t n, int k);
void glyphs_draw(const struct glyphs *g, struct tdraw_canvas *c, int x, int y,
                 int k, const char *s, size_t n, uint32_t color);

#endif
