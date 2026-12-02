#include "anim.c"
#include "flow.c"
#include "test.h"

int main(void) {
	struct flow f;
	int x, y;
	unsigned a[] = {1, 2}, b[] = {2}, c[] = {3, 2};
	int ys2[] = {0, 60}, ys1[] = {0}, hs[] = {50, 50};

	flow_init(&f, 150);
	flow_target(&f, a, ys2, hs, 2, 488, 1000);
	flow_at(&f, flow_find(&f, 1), 1000, &x, &y);
	CHECK(f.n == 2 && x == 488 && y == 0,
	      "a new notice starts beside its place, out on the right");
	flow_at(&f, flow_find(&f, 2), 1150, &x, &y);
	CHECK(x == 0 && y == 60 && !flow_step(&f, 1150),
	      "and slides in, in 150 ms");

	flow_target(&f, b, ys1, hs, 1, 488, 2000);
	flow_at(&f, flow_find(&f, 1), 2075, &x, &y);
	CHECK(f.c[flow_find(&f, 1)].leaving && x > 0 && x < 488,
	      "one that goes slides out to the right");
	flow_at(&f, flow_find(&f, 2), 2075, &x, &y);
	CHECK(y > 0 && y < 60, "and the next one moves up to its place");
	CHECK(flow_step(&f, 2100) && flow_find(&f, 1) >= 0,
	      "it is still drawn while it leaves");
	CHECK(!flow_step(&f, 2150) && flow_find(&f, 1) < 0 && f.n == 1,
	      "and gone when it is out");

	flow_target(&f, c, ys2, hs, 2, 488, 3000);
	flow_at(&f, flow_find(&f, 2), 3150, &x, &y);
	CHECK(y == 60 && flow_find(&f, 3) >= 0,
	      "an urgent one comes first and pushes the others down");
	CHECK(flow_bottom(&f, 3150) == 110, "the bottom of the stack as it is");

	flow_target(&f, b, ys1, hs, 1, 488, 4000);
	flow_target(&f, c, ys2, hs, 2, 488, 4050);
	CHECK(!f.c[flow_find(&f, 3)].leaving,
	      "one called back while leaving comes back in");
	return test_summary();
}
