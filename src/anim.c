#include "anim.h"

double anim_ease_out(double t) {
	double u = t < 0 ? 1 : t > 1 ? 0 : 1 - t;
	return 1 - u * u * u;
}

void anim_set(struct anim *a, double value) {
	a->from = a->to = value;
	a->start = 0;
	a->ms = 0;
}

double anim_value(const struct anim *a, uint64_t now) {
	if (!a->ms || now >= a->start + a->ms)
		return a->to;
	if (now <= a->start)
		return a->from;
	double t = (double)(now - a->start) / (double)a->ms;
	return a->from + (a->to - a->from) * anim_ease_out(t);
}

void anim_to(struct anim *a, double to, uint64_t now, uint64_t ms) {
	double v = anim_value(a, now);
	if (to == a->to)
		return;
	a->from = v;
	a->to = to;
	a->start = now;
	a->ms = ms;
}

int anim_running(const struct anim *a, uint64_t now) {
	return a->ms && now < a->start + a->ms;
}
