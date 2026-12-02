#ifndef TUNDRA_ANIM_H
#define TUNDRA_ANIM_H

#include <stdint.h>

struct anim {
	double from, to;
	uint64_t start, ms;
};

void anim_set(struct anim *a, double value);
void anim_to(struct anim *a, double to, uint64_t now, uint64_t ms);
double anim_value(const struct anim *a, uint64_t now);
int anim_running(const struct anim *a, uint64_t now);
double anim_ease_out(double t);

#endif
