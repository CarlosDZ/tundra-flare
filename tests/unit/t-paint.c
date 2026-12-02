#include "alerts.c"
#include "paint.c"
#include "policy.c"
#include "queue.c"
#include "state.c"
#include "test.h"

#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static uint32_t px[800 * 600];

static void dump(int w, int h) {
	const char *dir = getenv("FLARE_DUMP");
	char path[256];
	if (!dir)
		return;
	snprintf(path, sizeof(path), "%s/notices.ppm", dir);
	FILE *f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n%d %d\n255\n", w, h);
	for (int i = 0; i < w * h; i++) {
		uint32_t a = px[i] >> 24, r = px[i] >> 16 & 0xff, g = px[i] >> 8 & 0xff,
		         b = px[i] & 0xff;
		unsigned char rgb[3] = {(unsigned char)(r + (0x30 * (255 - a)) / 255),
		                        (unsigned char)(g + (0x30 * (255 - a)) / 255),
		                        (unsigned char)(b + (0x30 * (255 - a)) / 255)};
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

int main(void) {
	const char *tmp = getenv("TMPDIR");
	char home[128], p[256];
	snprintf(home, sizeof(home), "%s/flare-paint-XXXXXX", tmp ? tmp : "/tmp");
	if (!mkdtemp(home))
		return 1;
	snprintf(p, sizeof(p), "%s/.config", home);
	mkdir(p, 0700);
	snprintf(p, sizeof(p), "%s/.config/tundra", home);
	mkdir(p, 0700);
	snprintf(p, sizeof(p), "%s/.config/tundra/fonts", home);
	FILE *f = fopen(p, "w");
	fputs("ui = /usr/share/fonts/TTF/DejaVuSansMono.ttf\n", f);
	fclose(f);
	setenv("HOME", home, 1);

	struct look l;
	CHECK(look_load(&l, PAINT_SIZE) == 0 && l.line > 0, "the ui font");
	struct policy pol;
	policy_default(&pol);
	struct state st;
	state_init(&st, &pol);
	struct alert_msg m;
	alerts_line("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on enp8s0 "
	            "ts 1.0 reply force,disconnect info case D -- someone answers "
	            "for your gateway with another hardware address",
	            &m);
	state_alert(&st, &m);
	const char *const acts[] = {"ok", "Open", "later", "Later"};
	struct dbus_notice d = {"/usr/bin/x", ":1.2", "Mail", "Three new messages",
	                        NULL,         0,      0,      -1,
	                        -1,           acts,   4};
	state_dbus(&st, &d);
	d = (struct dbus_notice){"/usr/bin/x", ":1.2", "Battery", "", NULL, 0, 0,
	                         -1,           -1,     NULL,      0};
	state_dbus(&st, &d);
	struct acts a = {.n = 0};
	state_attend(&st, &a);
	int w, h;
	paint_size(&l, &st, &w, &h);
	CHECK(w == 16 * l.line && h > 0 && h <= 600, "the size of three notices");
	struct tdraw_canvas *c = tdraw_canvas_new(px, w, h, w * 4);
	struct hit hits[PAINT_HITS];
	int n = paint(c, w, h, &l, &st, hits);
	dump(w, h);
	CHECK(n == 4 && hits[0].option == 1 && hits[1].option == 2 &&
	          hits[0].id == hits[1].id && hits[2].id != hits[0].id,
	      "an option is a place to click, two for each notice that has them");
	CHECK(px[0] == 0, "the corners clear");
	tdraw_canvas_free(c);
	look_free(&l);
	unlink(p);
	snprintf(p, sizeof(p), "%s/.config/tundra", home);
	rmdir(p);
	snprintf(p, sizeof(p), "%s/.config", home);
	rmdir(p);
	rmdir(home);
	return test_summary();
}
