#ifndef FLARE_FLOW_H
#define FLARE_FLOW_H

#include <stdint.h>

#include "anim.h"
#include "layout.h"

#define FLOW_MAX (LAYOUT_SHOWN + 4)
#define FLOW_MS 150

struct flow_card {
	unsigned id;
	int h, leaving;
	struct anim x, y;
};

struct flow {
	struct flow_card c[FLOW_MAX];
	int n;
	uint64_t ms;
};

void flow_init(struct flow *f, uint64_t ms);
void flow_target(struct flow *f, const unsigned *ids, const int *ys,
                 const int *hs, int n, int away, uint64_t now);
int flow_step(struct flow *f, uint64_t now);
int flow_find(const struct flow *f, unsigned id);
void flow_at(const struct flow *f, int i, uint64_t now, int *x, int *y);
int flow_bottom(const struct flow *f, uint64_t now);

#endif
