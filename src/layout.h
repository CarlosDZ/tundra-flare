#ifndef FLARE_LAYOUT_H
#define FLARE_LAYOUT_H

#include <stddef.h>

#define LAYOUT_SHOWN 5
#define LAYOUT_BODY 3
#define LAYOUT_WIDTH 20
#define LAYOUT_GAP 8
#define LAYOUT_BORDER 2
#define LAYOUT_ROWS 7
#define LAYOUT_STRIPE 12

struct layout_look {
	int line, k, title_h, body_h, button_h;
};

struct wrapped {
	int n, cut;
	size_t start[LAYOUT_BODY], len[LAYOUT_BODY];
};

struct card_box {
	int w, h, inset, stripe_x, stripe_w, stripe_y, stripe_h, number_h;
	int text_x, text_room, title_y, body_y, answers_y, list_y, row_h;
};

typedef int (*layout_measure)(void *ctx, const char *s, size_t n);

void layout_look(int line, int title_h, int body_h, struct layout_look *l);
void layout_wrap(const char *s, int room, int max, layout_measure m, void *ctx,
                 struct wrapped *w);
void layout_card(const struct layout_look *l, int nbody, int answers,
                 struct card_box *c);
void layout_bar(const struct layout_look *l, int rows, struct card_box *c);
int layout_stack(const int *heights, int n, int more_h, int *ys);

#endif
