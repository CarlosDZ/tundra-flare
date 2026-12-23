#include "alerts.c"
#include "anim.c"
#include "field.c"
#include "glyphs.c"
#include "layout.c"
#include "paint.c"
#include "policy.c"
#include "queue.c"
#include "state.c"
#include "test.h"

#include <sys/stat.h>

#define W 520
#define H 2400

static uint32_t px[W * H];

static void dump(void) {
	const char *dir = getenv("FLARE_DUMP");
	char path[256];
	if (!dir)
		return;
	snprintf(path, sizeof(path), "%s/notices.ppm", dir);
	FILE *f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n%d %d\n255\n", W, H);
	for (int i = 0; i < W * H; i++) {
		uint32_t a = px[i] >> 24, r = px[i] >> 16 & 0xff, g = px[i] >> 8 & 0xff,
		         b = px[i] & 0xff;
		unsigned char rgb[3] = {(unsigned char)(r + (0x30 * (255 - a)) / 255),
		                        (unsigned char)(g + (0x30 * (255 - a)) / 255),
		                        (unsigned char)(b + (0x30 * (255 - a)) / 255)};
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

static int seen(uint32_t color, int x0, int y0, int x1, int y1) {
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			if (px[y * W + x] == color)
				return 1;
	return 0;
}

static int near(uint32_t color, int x0, int y0, int x1, int y1) {
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++) {
			int ok = 1;
			for (int sh = 0; sh < 24; sh += 8) {
				int d = (int)(px[y * W + x] >> sh & 0xff) -
				        (int)(color >> sh & 0xff);
				ok &= d > -0x18 && d < 0x18;
			}
			if (ok)
				return 1;
		}
	return 0;
}

static int runs(uint32_t color, int x0, int x1, int y) {
	int n = 0;
	for (int x = x0; x < x1; x++)
		n += px[y * W + x] == color && (x == x0 || px[y * W + x - 1] != color);
	return n;
}

static int same(int ya, int yb, int x0, int x1, int h) {
	for (int j = 0; j < h; j++)
		if (memcmp(px + (ya + j) * W + x0, px + (yb + j) * W + x0,
		           (size_t)(x1 - x0) * sizeof(*px)))
			return 0;
	return 1;
}

static const struct item *last(struct state *st, unsigned id,
                               const char **color) {
	*color = queue_find(&st->queue, id)->color;
	return state_item(st, id);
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
	fputs("ui = /usr/share/fonts/TTF/DejaVuSansMono.ttf\n"
	      "ui.bold = /usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf\n",
	      f);
	fclose(f);
	char theme[256];
	snprintf(theme, sizeof(theme), "%s/.config/tundra/theme", home);
	f = fopen(theme, "w");
	fputs("warn = d2a408\nalert = ff1712\naccent = 66dc5c\n", f);
	fclose(f);
	setenv("HOME", home, 1);
	unsetenv("XDG_CONFIG_HOME");

	struct look l;
	CHECK(
	    look_load(&l, 24) == 0 && l.lay.k == 3 && l.digits.mask &&
	        l.answers.art,
	    "the fonts, the digits of the header and the drawings of the answers");
	struct item probe = {.origin = ORIGIN_NETWORKD, .noptions = 3};
	static const char *const daemon[] = {"force", "disconnect", "ack"};
	int every = 1, aw, ah;
	for (int i = 0; i < 3; i++) {
		snprintf(probe.key[i], sizeof(probe.key[i]), "%s", daemon[i]);
		every &= answer_art(&l, &probe, i, &aw, &ah) && ah == LAYOUT_ROWS;
	}
	CHECK(every, "every answer a daemon may offer is drawn, all of one size: "
	             "force, disconnect and ack");
	struct policy pol;
	char why[128];
	static const char rules[] = "networkd {\n\tcolors = warn alert\n"
	                            "\tlife = attended\n\toptions = yes\n}\n";
	CHECK(policy_parse(rules, sizeof(rules) - 1, &pol, why, sizeof(why)) == 0,
	      "a policy with the colors of Tundra");
	struct state st;
	state_init(&st, &pol);
	struct alert_msg m;
	alerts_line("ALERT 3 casa alert 111/3 stop by tundra-blueice-arp on enp8s0 "
	            "ts 1.0 reply force,disconnect info case D -- the address is "
	            "taken by another machine",
	            &m);
	state_alert(&st, &m);
	unsigned warn = st.item[st.nitems - 1].id;
	alerts_line("ALERT 9 casa alert 111/8 stop by tundra-blueice-arp on enp8s0 "
	            "ts 1.0 reply force,disconnect info case D -- someone answers "
	            "for your gateway with another hardware address",
	            &m);
	state_alert(&st, &m);
	unsigned red = st.item[st.nitems - 1].id;
	const char *const acts[] = {"open", "Abrir", "later", "Luego"};
	struct dbus_notice d = {
	    "/usr/bin/x",
	    ":1.2",
	    "Descarga terminada",
	    "debian-12.iso (3,9 GB) esta en ~/Descargas. Pulsa "
	    "para abrir la carpeta o arrastralo a donde quieras",
	    NULL,
	    0,
	    0,
	    -1,
	    5000,
	    acts,
	    4};
	unsigned mail = state_dbus(&st, &d);
	struct tdraw_canvas *c = tdraw_canvas_new(px, W, H, W * 4);
	struct hit hits[PAINT_HITS];
	const char *color;
	int y = 0, n;

	const struct item *it = last(&st, warn, &color);
	f = fopen(p, "w");
	fprintf(f, "ui = %s/none.ttf\nui.bold = %s/none.ttf\n", home, home);
	fclose(f);
	struct look bare;
	int bare_ok = look_load(&bare, 24) == 0 && !bare.title && !bare.body &&
	              bare.lay.k == 3 && bare.told;
	struct card_view bv = {it, color, 1, 0, 0, NULL, 0};
	n = card_paint(c, 0, 0, &bare, &bv, hits, PAINT_HITS);
	CHECK(bare_ok && n == 2 &&
	          seen(look_color(&bare, color), 0, 0, W, card_height(&bare, it)),
	      "without its font, flare still draws the card and its buttons");
	CHECK(look_line(&bare, 36) == 0 && bare.lay.k == 5 && !bare.title,
	      "and a new line is taken, still without text");
	look_free(&bare);
	memset(px, 0, sizeof(px));
	f = fopen(p, "w");
	fputs("ui = /usr/share/fonts/TTF/DejaVuSansMono.ttf\n"
	      "ui.bold = /usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf\n",
	      f);
	fclose(f);
	if (!l.title) {
		printf("# no /usr/share/fonts/TTF/DejaVuSansMono.ttf: the text is "
		       "not checked\n");
		return test_summary();
	}

	it = last(&st, mail, &color);
	int h0 = card_height(&l, it);
	struct card_view v = {it, color, 0.5, 0, 0, NULL, 0};
	n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	struct card_box b;
	layout_card(&l.lay, 3, 1, &b);
	CHECK(h0 == b.h, "a notice of D-Bus, three lines of body and its answers");
	CHECK(n == 2 && hits[0].option == 1 && hits[1].option == 2,
	      "each answer is a place to click");
	uint32_t ink = look_color(&l, color);
	CHECK(!seen(ink, 8, y + 10, 44, y + b.h / 2 - 8) &&
	          seen(ink, 8, y + b.h / 2 + 8, 44, y + b.h - 10),
	      "half its life gone: the stripe emptied from the top");
	y += h0 + 8;

	it = last(&st, warn, &color);
	v = (struct card_view){it, color, 1, 0, 0, NULL, 0};
	n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	ink = look_color(&l, color);
	CHECK(seen(ink, 8, y + 8, 44, y + 30),
	      "the level at the top of the stripe");
	CHECK(n == 2 && hits[0].w < hits[1].w,
	      "the answers of networkd drawn, each as wide as its word");
	y += card_height(&l, it) + 8;

	v.focused = 1;
	card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(seen(l.focus, hits[0].x, hits[0].y, hits[0].x + hits[0].w,
	           hits[0].y + hits[0].h),
	      "with the keyboard, the numbers of the answers lit");
	y += card_height(&l, it) + 8;

	v.focused = 0;
	v.locked = 1;
	card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(seen(l.dim, hits[0].x, hits[0].y, hits[0].x + hits[0].w,
	           hits[0].y + hits[0].h) &&
	          !seen(l.text, hits[0].x, hits[0].y, hits[0].x + hits[0].w,
	                hits[0].y + hits[0].h),
	      "over the lock, the answers dim");
	y += card_height(&l, it) + 8;

	it = last(&st, red, &color);
	v = (struct card_view){it, color, 1, 0, 0, NULL, 0};
	card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(look_red(color) && seen(l.red, 200, y + 20, 300, y + 30) &&
	          seen(l.black, 60, y + 8, 400, y + 30),
	      "a red one: bright red, written in black");
	y += card_height(&l, it) + 8;

	more_paint(c, 0, y, 480, &l, 2);
	CHECK(seen(l.dim, 380, y, 480, y + more_height(&l)),
	      "the strip of the rest says how many wait");
	y += more_height(&l) + 8;

	struct ask a;
	memset(&a, 0, sizeof(a));
	a.kind = ASK_ROOT;
	a.answer = ANSWER_FIELD;
	a.attempts = 3;
	snprintf(a.what, sizeof(a.what), "root");
	snprintf(a.who, sizeof(a.who), "icelink");
	snprintf(a.order, sizeof(a.order), "icelink rule add allow tcp 22");
	unsigned ask = state_ask(&st, 9, &a, NULL);
	struct acts acts2 = {.n = 0};
	state_attend(&st, &acts2);
	state_type(&st, "secret", 6, &acts2);
	it = last(&st, ask, &color);
	v = (struct card_view){it, color, 1, 0, 0, NULL, 0};
	v.field = state_field(&st, ask, &v.shown);
	layout_card(&l.lay, 2, 1, &b);
	int k = l.lay.k, fy = y + b.answers_y, fx = b.text_x,
	    fw = b.w - b.inset - b.text_x;
	CHECK(card_height(&l, it) == b.h && st.focus == ask,
	      "a card of credentials: the attempt, who and the order, and a field");
	n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(n == 0 && runs(l.text, fx, fx + fw, fy + l.lay.button_h / 2) == 6,
	      "a dot for each character, and nothing to click");
	CHECK(!seen(l.focus, fx, fy, fx + fw, fy + l.lay.button_h),
	      "without the keyboard, a dim frame and no cursor");
	y += b.h + 8;

	v.focused = 1;
	card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	fy = y + b.answers_y;
	CHECK(seen(l.focus, fx, fy, fx + k, fy + l.lay.button_h) &&
	          seen(l.focus, fx + 3 * k + 18 * k, fy + 3 * k,
	               fx + 3 * k + 19 * k, fy + 4 * k),
	      "with it, a lit frame and the cursor after the dots");
	y += b.h + 8;

	CHECK(state_reveal(&st, 1) == 1, "Ctrl+R held");
	v.field = state_field(&st, ask, &v.shown);
	card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(v.shown &&
	          seen(l.text, fx, y + b.answers_y, fx + fw,
	               y + b.answers_y + l.lay.button_h) &&
	          !same(fy, y + b.answers_y, fx, fx + fw, l.lay.button_h),
	      "shows what is typed instead of the dots");
	y += b.h + 8;
	state_reveal(&st, 0);

	memset(&a, 0, sizeof(a));
	a.kind = ASK_HOST;
	a.answer = ANSWER_OPTIONS;
	snprintf(a.what, sizeof(a.what), "localhost (::1)");
	snprintf(a.detail, sizeof(a.detail),
	         "ED25519 SHA256:47DEQpj8HBSa+/TImW+5JCeuQeRkm5NMpJWZG3hSuFU");
	snprintf(a.who, sizeof(a.who), "git");
	snprintf(a.order, sizeof(a.order),
	         "ssh git@localhost git-receive-pack '/srv/repo.git'");
	unsigned host = state_ask(&st, 10, &a, NULL);
	it = last(&st, host, &color);
	v = (struct card_view){it, color, 1, 0, 0, NULL, 0};
	n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	struct wrapped hw;
	wrap(&l, it, &hw);
	CHECK(n == 2 && hits[0].option == 1 && hits[1].option == 2 && hw.n == 3 &&
	          !strncmp(it->body + hw.start[0], "SHA256:", 7) &&
	          hw.start[2] == (size_t)(strchr(it->body, '\n') - it->body) + 1 &&
	          !strncmp(it->body + hw.start[2], "git: ssh", 8),
	      "a new server: its fingerprint whole, who and the order, and the "
	      "options yes and no");
	y += card_height(&l, it) + 8;

	static struct item bi;
	struct wire_list wl = {3, {"devel/github", "devel/g\xd1\x96thub", "mail"}};
	bi.id = 900;
	bi.origin = ORIGIN_BAR;
	snprintf(bi.title, sizeof(bi.title), "coolbox");
	snprintf(bi.bar.query, sizeof(bi.bar.query), "git");
	bi.bar.qlen = 3;
	labels(&bi.bar, &wl);
	bi.bar.pick = 2;
	layout_bar(&l.lay, 3, &b);
	v = (struct card_view){&bi, "accent", 1, 1, 0, NULL, 0};
	n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	fy = y + b.answers_y;
	CHECK(card_height(&l, &bi) == b.h && n == 3 && hits[2].option == 3 &&
	          hits[2].y == y + b.list_y + 2 * b.row_h,
	      "the bar: its field and a row for each name, each a place to click");
	CHECK(
	    near(l.text, fx, fy, fx + fw, fy + l.lay.button_h) &&
	        seen(l.focus, fx + 3 * k + 3 * k, fy + 3 * k, fx + fw, fy + 4 * k),
	    "what is typed in the field is seen, the cursor after it");
	int ry = y + b.list_y;
	CHECK(bi.bar.marks[0] & TSAFETEXT_CONFUSABLE &&
	          bi.bar.marks[1] & TSAFETEXT_CONFUSABLE &&
	          near(l.warn, fx, ry, fx + fw, ry + 2 * b.row_h) &&
	          !near(l.warn, fx, ry + 2 * b.row_h, fx + fw, ry + 3 * b.row_h),
	      "two names that look alike, both in warn");
	CHECK(seen(l.focus, fx, ry + 2 * b.row_h, fx + k, ry + 3 * b.row_h) &&
	          near(l.text, fx + 3 * k, ry + 2 * b.row_h, fx + fw,
	               ry + 3 * b.row_h) &&
	          !seen(l.focus, fx, ry, fx + k, ry + 2 * b.row_h),
	      "the name chosen framed, lit with the keyboard");
	y += b.h + 8;

	v.focused = 0;
	card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(!seen(l.focus, 0, y, W, y + b.h) &&
	          seen(l.dim, fx, y + b.list_y + 2 * b.row_h, fx + k,
	               y + b.list_y + 3 * b.row_h),
	      "and dim without it");
	y += b.h + 8;

	bi.bar.n = 0;
	bi.bar.qlen = 0;
	bi.bar.query[0] = '\0';
	layout_bar(&l.lay, 0, &b);
	struct card_box e;
	layout_card(&l.lay, 0, 1, &e);
	v.focused = 1;
	n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
	CHECK(card_height(&l, &bi) == b.h && n == 0 && b.h == e.h,
	      "with no names, only its field");
	y += b.h + 8;

	state_init(&st, &pol);
	static const struct {
		enum ask_kind kind;
		enum ask_answer answer;
		enum field_input input;
		const char *typed;
		int dots;
		const char *what;
	} cards[] = {
	    {ASK_BRANCH_PIN, ANSWER_FIELD, INPUT_DIGITS, "1234", 4,
	     "the PIN of a branch: its attempt and a field"},
	    {ASK_RECOVERY, ANSWER_FIELD, INPUT_WORDS, "ab cd", 4,
	     "its recovery code: a field"},
	    {ASK_USB, ANSWER_WAIT, INPUT_TEXT, NULL, 0, "its USB: no field"},
	    {ASK_PREVIOUS, ANSWER_FIELD, INPUT_TEXT, "old", 3,
	     "its previous password: why, its attempt and a field"},
	};
	for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
		memset(&a, 0, sizeof(a));
		a.kind = cards[i].kind;
		a.answer = cards[i].answer;
		a.input = cards[i].input;
		a.attempt = a.kind == ASK_BRANCH_PIN || a.kind == ASK_PREVIOUS ? 2 : 0;
		a.attempts = a.attempt ? 3 : 0;
		snprintf(a.what, sizeof(a.what), "crypto");
		snprintf(a.who, sizeof(a.who), "coolbox");
		state_escape(&st, &acts2);
		unsigned cid = state_ask(&st, 20 + (unsigned)i, &a, NULL);
		state_attend(&st, &acts2);
		if (cards[i].typed)
			state_type(&st, cards[i].typed, strlen(cards[i].typed), &acts2);
		it = last(&st, cid, &color);
		v = (struct card_view){it, color, 1, 1, 0, NULL, 0};
		v.field = state_field(&st, cid, &v.shown);
		n = card_paint(c, 0, y, &l, &v, hits, PAINT_HITS);
		int lines = a.kind == ASK_PREVIOUS ? 3 : a.attempts ? 2 : 1;
		layout_card(&l.lay, lines, cards[i].typed != NULL, &b);
		int mid = y + b.answers_y + l.lay.button_h / 2;
		CHECK(st.focus == cid && card_height(&l, it) == b.h && n == 0,
		      cards[i].what);
		if (a.kind == ASK_USB) {
			CHECK(!seen(l.focus, 0, y, W, y + b.h),
			      "the card of a USB has no field and no cursor");
		} else if (a.input == INPUT_WORDS) {
			CHECK(runs(l.text, fx, fx + fw, mid) == 4 &&
			          !seen(l.text, fx + 3 * k + 6 * k, mid - k,
			                fx + 3 * k + 8 * k, mid + k),
			      "a field of words leaves a gap for each space");
		} else {
			CHECK(runs(l.text, fx, fx + fw, mid) == cards[i].dots,
			      a.input == INPUT_DIGITS ? "a field of digits, a dot for each"
			                              : "a field of a password, the same");
		}
		y += b.h + 8;
	}
	CHECK(y <= H, "all of them fit the picture");
	dump();
	tdraw_canvas_free(c);
	look_free(&l);
	unlink(theme);
	unlink(p);
	snprintf(p, sizeof(p), "%s/.config/tundra", home);
	rmdir(p);
	snprintf(p, sizeof(p), "%s/.config", home);
	rmdir(p);
	rmdir(home);
	return test_summary();
}
