#include <stdlib.h>
#include <string.h>
#include <tundra/draw.h>

#include "glyphs.h"

const char *glyphs_name(char c, char buf[2]) {
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	    (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-') {
		buf[0] = c;
		buf[1] = '\0';
		return buf;
	}
	return c == ':'   ? "colon"
	       : c == '%' ? "percent"
	       : c == ',' ? "comma"
	                  : NULL;
}

void glyphs_free(struct glyphs *g) {
	free(g->mask);
	memset(g, 0, sizeof(*g));
}

int glyphs_build(struct glyphs *g, struct tdraw_art *font) {
	int w = 0, h = 0;
	glyphs_free(g);
	if (!font)
		return -1;
	tdraw_art_size(font, &w, &h);
	if (w < 1 || h < 1)
		return -1;
	size_t cell = (size_t)w * (size_t)h;
	uint32_t *px = malloc(cell * sizeof(*px));
	uint8_t *mask = calloc(GLYPHS_MAX, cell);
	struct tdraw_canvas *c = px ? tdraw_canvas_new(px, w, h, w * 4) : NULL;
	if (!c || !mask) {
		tdraw_canvas_free(c);
		free(px);
		free(mask);
		return -1;
	}
	for (int ch = 32; ch < GLYPHS_MAX; ch++) {
		char buf[2];
		const char *name = glyphs_name((char)ch, buf);
		if (!name || tdraw_art_play(font, name, 0) < 0)
			continue;
		tdraw_art_advance(font, 0, NULL);
		memset(px, 0, cell * sizeof(*px));
		tdraw_art(c, font, 0, 0, 1, 0);
		for (size_t i = 0; i < cell; i++)
			mask[(size_t)ch * cell + i] = px[i] >> 24 > 0x80;
		g->have[ch] = 1;
	}
	tdraw_canvas_free(c);
	free(px);
	g->w = w;
	g->h = h;
	g->mask = mask;
	return 0;
}

int glyphs_width(const struct glyphs *g, size_t n, int k) {
	return (int)n * g->w * k;
}

void glyphs_draw(const struct glyphs *g, struct tdraw_canvas *c, int x, int y,
                 int k, const char *s, size_t n, uint32_t color) {
	size_t cell = (size_t)g->w * (size_t)g->h;
	for (size_t i = 0; i < n; i++, x += g->w * k) {
		unsigned char ch = (unsigned char)s[i];
		if (ch >= GLYPHS_MAX || !g->have[ch])
			continue;
		const uint8_t *m = g->mask + ch * cell;
		for (int r = 0; r < g->h; r++) {
			for (int col = 0; col < g->w;) {
				if (!m[r * g->w + col]) {
					col++;
					continue;
				}
				int run = col;
				while (run < g->w && m[r * g->w + run])
					run++;
				tdraw_fill(c, x + col * k, y + r * k, (run - col) * k, k,
				           color);
				col = run;
			}
		}
	}
}
