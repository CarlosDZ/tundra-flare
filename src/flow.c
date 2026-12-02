#include <math.h>
#include <string.h>

#include "flow.h"

void flow_init(struct flow *f, uint64_t ms) {
	memset(f, 0, sizeof(*f));
	f->ms = ms ? ms : FLOW_MS;
}

int flow_find(const struct flow *f, unsigned id) {
	for (int i = 0; i < f->n; i++)
		if (f->c[i].id == id)
			return i;
	return -1;
}

void flow_target(struct flow *f, const unsigned *ids, const int *ys,
                 const int *hs, int n, int away, uint64_t now) {
	for (int i = 0; i < f->n; i++) {
		struct flow_card *c = &f->c[i];
		int wanted = 0;
		for (int j = 0; j < n && !wanted; j++)
			wanted = ids[j] == c->id;
		if (!wanted && !c->leaving) {
			c->leaving = 1;
			anim_to(&c->x, away, now, f->ms);
		}
	}
	for (int j = 0; j < n; j++) {
		int i = flow_find(f, ids[j]);
		if (i < 0) {
			if (f->n == FLOW_MAX)
				continue;
			struct flow_card *c = &f->c[f->n++];
			memset(c, 0, sizeof(*c));
			c->id = ids[j];
			anim_set(&c->x, away);
			anim_to(&c->x, 0, now, f->ms);
			anim_set(&c->y, ys[j]);
			c->h = hs[j];
			continue;
		}
		struct flow_card *c = &f->c[i];
		if (c->leaving) {
			c->leaving = 0;
			anim_to(&c->x, 0, now, f->ms);
		}
		anim_to(&c->y, ys[j], now, f->ms);
		c->h = hs[j];
	}
}

int flow_step(struct flow *f, uint64_t now) {
	int busy = 0;
	for (int i = 0; i < f->n;) {
		struct flow_card *c = &f->c[i];
		int moving = anim_running(&c->x, now) || anim_running(&c->y, now);
		if (c->leaving && !moving) {
			memmove(c, c + 1, (size_t)(f->n - i - 1) * sizeof(*c));
			f->n--;
			continue;
		}
		busy |= moving;
		i++;
	}
	return busy;
}

void flow_at(const struct flow *f, int i, uint64_t now, int *x, int *y) {
	*x = (int)lround(anim_value(&f->c[i].x, now));
	*y = (int)lround(anim_value(&f->c[i].y, now));
}

int flow_bottom(const struct flow *f, uint64_t now) {
	int bottom = 0, x, y;
	for (int i = 0; i < f->n; i++) {
		flow_at(f, i, now, &x, &y);
		if (y + f->c[i].h > bottom)
			bottom = y + f->c[i].h;
	}
	return bottom;
}
