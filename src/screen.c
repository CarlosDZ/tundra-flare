#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "cursor-shape-v1-client-protocol.h"
#include "flow.h"
#include "paint.h"
#include "screen.h"
#include "tundra-flare-v1-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

static struct {
	struct state *st;
	void (*apply)(const struct acts *);
	struct wl_display *dpy;
	struct wl_compositor *comp;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_keyboard *kbd;
	struct wl_pointer *ptr;
	struct zwlr_layer_shell_v1 *shell;
	struct tundra_flare_v1 *flare;
	struct wl_surface *surface;
	struct zwlr_layer_surface_v1 *layer;
	int w, h, want_w, want_h, ready, exclusive;
	double px, py;
	struct xkb_context *xkb;
	struct xkb_keymap *keymap;
	struct xkb_state *xs;
	struct look look;
	struct hit hits[PAINT_HITS];
	int nhits;
	struct wp_cursor_shape_manager_v1 *shape_mgr;
	struct wp_cursor_shape_device_v1 *shape_dev;
	uint32_t ptr_serial;
	int over, more;
	struct flow flow;
	struct snap {
		unsigned id;
		struct item it;
		char color[POLICY_NAME_MAX];
		int64_t life_ms, expires;
	} snap[FLOW_MAX];
	struct wl_callback *frame;
	xkb_keycode_t held;
} s;

static int64_t mono(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int card_w(void) { return LAYOUT_WIDTH * s.look.lay.line; }

static int away(void) { return card_w() + LAYOUT_GAP + LAYOUT_BORDER; }

static struct snap *snap_of(unsigned id) {
	for (int i = 0; i < FLOW_MAX; i++)
		if (s.snap[i].id == id)
			return &s.snap[i];
	return NULL;
}

static void keep(unsigned id) {
	const struct item *it = state_item(s.st, id);
	const struct notice *q = queue_find(&s.st->queue, id);
	struct snap *sn = snap_of(id);
	if (!it || !q)
		return;
	for (int i = 0; !sn && i < FLOW_MAX; i++)
		if (!s.snap[i].id || flow_find(&s.flow, s.snap[i].id) < 0)
			sn = &s.snap[i];
	if (!sn)
		return;
	sn->id = id;
	sn->it = *it;
	snprintf(sn->color, sizeof(sn->color), "%s", q->color);
	sn->life_ms = q->life_ms;
	sn->expires = q->expires;
}

static double life_of(const struct snap *sn, int64_t now) {
	if (sn->life_ms == NOTICE_NEVER || sn->expires == NOTICE_NEVER ||
	    sn->life_ms <= 0)
		return 1;
	return (double)(sn->expires - now) / (double)sn->life_ms;
}

static void arrange_stack(int64_t now) {
	unsigned ids[QUEUE_MAX];
	int n = state_visible(s.st, ids),
	    shown = n < LAYOUT_SHOWN ? n : LAYOUT_SHOWN;
	int hs[LAYOUT_SHOWN], ys[LAYOUT_SHOWN];
	for (int i = 0; i < shown; i++) {
		keep(ids[i]);
		hs[i] = card_height(&s.look, state_item(s.st, ids[i]));
	}
	layout_stack(hs, n, 0, ys);
	s.more = n - shown;
	flow_target(&s.flow, ids, ys, hs, shown, away(), (uint64_t)now);
}

static int stack_h(int64_t now) {
	int h = flow_bottom(&s.flow, (uint64_t)now);
	if (s.more > 0)
		h += LAYOUT_GAP + more_height(&s.look);
	return h;
}

static void act(void (*f)(struct state *, struct acts *)) {
	struct acts acts = {.n = 0};
	f(s.st, &acts);
	s.apply(&acts);
}

static void buffer_release(void *d, struct wl_buffer *b) {
	(void)d;
	wl_buffer_destroy(b);
}

static const struct wl_buffer_listener buffer_listener = {buffer_release};

static void frame_done(void *d, struct wl_callback *cb, uint32_t t);
static const struct wl_callback_listener frame_listener = {frame_done};

static void send_cards(int64_t now) {
	if (!s.flare || wl_proxy_get_version((struct wl_proxy *)s.flare) < 2)
		return;
	for (int i = 0; i < s.flow.n; i++) {
		const struct flow_card *fc = &s.flow.c[i];
		const struct snap *sn = snap_of(fc->id);
		int x, y;
		uint32_t flags = 0;
		if (!sn)
			continue;
		flow_at(&s.flow, i, (uint64_t)now, &x, &y);
		int focused = s.st->focus == fc->id && !s.st->locked;
		if (focused)
			flags |= TUNDRA_FLARE_V1_CARD_FLAGS_FOCUSED;
		else if (look_red(sn->color))
			flags |= TUNDRA_FLARE_V1_CARD_FLAGS_BLINK;
		tundra_flare_v1_card(s.flare, x, y, card_w(), fc->h, flags);
	}
	tundra_flare_v1_cards_done(s.flare);
}

static void input_region(int64_t now) {
	struct wl_region *r = wl_compositor_create_region(s.comp);
	for (int i = 0; i < s.flow.n; i++) {
		int x, y;
		if (s.flow.c[i].leaving)
			continue;
		flow_at(&s.flow, i, (uint64_t)now, &x, &y);
		wl_region_add(r, x, y, card_w(), s.flow.c[i].h);
	}
	if (s.more > 0)
		wl_region_add(r, 0, flow_bottom(&s.flow, (uint64_t)now) + LAYOUT_GAP,
		              card_w(), more_height(&s.look));
	wl_surface_set_input_region(s.surface, r);
	wl_region_destroy(r);
}

static void draw(void) {
	if (!s.ready || s.w <= 0 || s.h <= 0)
		return;
	int64_t now = mono();
	int busy = flow_step(&s.flow, (uint64_t)now);
	int stride = s.w * 4, size = stride * s.h;
	int fd = memfd_create("flare", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, size) < 0) {
		if (fd >= 0)
			close(fd);
		return;
	}
	uint32_t *px =
	    mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (px == MAP_FAILED) {
		close(fd);
		return;
	}
	struct tdraw_canvas *c = tdraw_canvas_new(px, s.w, s.h, stride);
	s.nhits = 0;
	if (c) {
		tdraw_fill(c, 0, 0, s.w, s.h, 0);
		for (int i = 0; i < s.flow.n; i++) {
			const struct flow_card *fc = &s.flow.c[i];
			const struct snap *sn = snap_of(fc->id);
			int x, y;
			if (!sn)
				continue;
			flow_at(&s.flow, i, (uint64_t)now, &x, &y);
			struct card_view v = {&sn->it,
			                      sn->color,
			                      life_of(sn, now),
			                      s.st->focus == fc->id && !s.st->locked,
			                      s.st->locked,
			                      NULL,
			                      0};
			v.field = state_field(s.st, fc->id, &v.shown);
			int n = card_paint(c, x, y, &s.look, &v,
			                   fc->leaving ? NULL : s.hits + s.nhits,
			                   fc->leaving ? 0 : PAINT_HITS - s.nhits);
			s.nhits += n;
		}
		if (s.more > 0)
			more_paint(c, 0, flow_bottom(&s.flow, (uint64_t)now) + LAYOUT_GAP,
			           card_w(), &s.look, s.more);
	}
	tdraw_canvas_free(c);
	munmap(px, (size_t)size);
	struct wl_shm_pool *pool = wl_shm_create_pool(s.shm, fd, size);
	struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, s.w, s.h, stride,
	                                                WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	wl_buffer_add_listener(b, &buffer_listener, NULL);
	wl_surface_attach(s.surface, b, 0, 0);
	wl_surface_damage_buffer(s.surface, 0, 0, s.w, s.h);
	input_region(now);
	send_cards(now);
	if (busy && !s.frame) {
		s.frame = wl_surface_frame(s.surface);
		wl_callback_add_listener(s.frame, &frame_listener, NULL);
	}
	wl_surface_commit(s.surface);
}

static void frame_done(void *d, struct wl_callback *cb, uint32_t t) {
	(void)d, (void)t;
	wl_callback_destroy(cb);
	s.frame = NULL;
	if (!flow_step(&s.flow, (uint64_t)mono())) {
		screen_update();
		return;
	}
	draw();
}

static void layer_configure(void *d, struct zwlr_layer_surface_v1 *l,
                            uint32_t serial, uint32_t w, uint32_t h) {
	(void)d;
	zwlr_layer_surface_v1_ack_configure(l, serial);
	s.w = w ? (int)w : s.want_w;
	s.h = h ? (int)h : s.want_h;
	s.ready = 1;
	draw();
}

static void drop_surface(void) {
	if (s.surface)
		wl_surface_attach(s.surface, NULL, 0, 0);
	if (s.layer)
		zwlr_layer_surface_v1_destroy(s.layer);
	if (s.surface)
		wl_surface_destroy(s.surface);
	s.layer = NULL;
	s.surface = NULL;
	s.ready = 0;
	s.w = s.h = 0;
	s.nhits = 0;
}

static void layer_closed(void *d, struct zwlr_layer_surface_v1 *l) {
	(void)d, (void)l;
	drop_surface();
	screen_update();
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    layer_configure, layer_closed};

static void make_surface(void) {
	s.surface = wl_compositor_create_surface(s.comp);
	s.layer = zwlr_layer_shell_v1_get_layer_surface(
	    s.shell, s.surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "flare");
	zwlr_layer_surface_v1_add_listener(s.layer, &layer_listener, NULL);
	zwlr_layer_surface_v1_set_anchor(s.layer,
	                                 ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
	                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
	s.exclusive = -1;
}

void screen_update(void) {
	int64_t now = mono();
	if (!s.shell)
		return;
	arrange_stack(now);
	flow_step(&s.flow, (uint64_t)now);
	if (!s.flow.n) {
		if (s.frame)
			wl_callback_destroy(s.frame);
		s.frame = NULL;
		drop_surface();
		wl_display_flush(s.dpy);
		return;
	}
	int w = card_w() + LAYOUT_GAP, h = stack_h(now);
	int exclusive = s.st->focus && !s.st->locked;
	if (!s.surface)
		make_surface();
	int resize = w != s.want_w || h != s.want_h || !s.ready;
	if (exclusive != s.exclusive) {
		zwlr_layer_surface_v1_set_keyboard_interactivity(
		    s.layer,
		    exclusive ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
		              : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
		s.exclusive = exclusive;
	}
	if (resize) {
		s.want_w = w;
		s.want_h = h;
		zwlr_layer_surface_v1_set_size(s.layer, (uint32_t)w, (uint32_t)h);
		if (!s.ready) {
			wl_surface_commit(s.surface);
		} else {
			s.w = w;
			s.h = h;
			draw();
		}
	} else {
		draw();
	}
	wl_display_flush(s.dpy);
}

int screen_wait_ms(void) {
	int64_t now = mono(), best = -1;
	if (!s.ready || s.st->locked)
		return -1;
	for (int i = 0; i < s.flow.n; i++) {
		const struct snap *sn = snap_of(s.flow.c[i].id);
		if (!sn || sn->expires == NOTICE_NEVER || sn->life_ms == NOTICE_NEVER)
			continue;
		int64_t step = sn->life_ms * s.look.lay.k /
		               (s.flow.c[i].h > 0 ? s.flow.c[i].h : 1);
		if (step < 50)
			step = 50;
		if (best < 0 || step < best)
			best = step;
	}
	(void)now;
	return (int)best;
}

void screen_tick(void) {
	if (s.ready && !s.frame)
		draw();
}

static void on_attend(void *d, struct tundra_flare_v1 *f) {
	(void)d, (void)f;
	act(state_attend);
}

static void on_line(void *d, struct tundra_flare_v1 *f, int32_t line) {
	struct acts acts = {.n = 0};
	(void)d, (void)f;
	if (line <= 0 || line == s.look.lay.line || look_line(&s.look, line) < 0)
		return;
	state_textless(s.st, !s.look.title, &acts);
	s.apply(&acts);
	screen_update();
}

static void on_locked(void *d, struct tundra_flare_v1 *f, uint32_t locked) {
	struct acts acts = {.n = 0};
	struct timespec t;
	(void)d, (void)f;
	clock_gettime(CLOCK_MONOTONIC, &t);
	state_lock(s.st, locked != 0,
	           (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000, &acts);
	s.apply(&acts);
}

static void on_focus(void *d, struct tundra_flare_v1 *f, int32_t pid) {
	(void)d, (void)f;
	state_window(s.st, pid);
}

static const struct tundra_flare_v1_listener flare_listener = {
    on_attend, on_locked, on_line, on_focus};

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t format,
                      int32_t fd, uint32_t size) {
	(void)d, (void)k;
	if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		close(fd);
		return;
	}
	char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (map == MAP_FAILED)
		return;
	struct xkb_keymap *km = xkb_keymap_new_from_string(
	    s.xkb, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
	munmap(map, size);
	if (!km)
		return;
	xkb_state_unref(s.xs);
	xkb_keymap_unref(s.keymap);
	s.keymap = km;
	s.xs = xkb_state_new(km);
}

static void kb_enter(void *d, struct wl_keyboard *k, uint32_t serial,
                     struct wl_surface *sf, struct wl_array *keys) {
	(void)d, (void)k, (void)serial, (void)sf, (void)keys;
}

static void hide(void) {
	s.held = 0;
	if (state_reveal(s.st, 0))
		screen_update();
}

static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial,
                     struct wl_surface *sf) {
	(void)d, (void)k, (void)serial, (void)sf;
	hide();
}

static int ctrl(void) {
	return xkb_state_mod_name_is_active(s.xs, XKB_MOD_NAME_CTRL,
	                                    XKB_STATE_MODS_EFFECTIVE) > 0;
}

static int reveals(xkb_keysym_t sym) {
	return (sym == XKB_KEY_r || sym == XKB_KEY_R) && ctrl();
}

static int moves(xkb_keysym_t sym) {
	if (sym == XKB_KEY_Up || (ctrl() && (sym == XKB_KEY_p || sym == XKB_KEY_P)))
		return -1;
	if (sym == XKB_KEY_Down ||
	    (ctrl() && (sym == XKB_KEY_n || sym == XKB_KEY_N)))
		return 1;
	return 0;
}

static void typed(xkb_keysym_t sym, xkb_keycode_t code, struct acts *acts) {
	char text[8];
	if (sym == XKB_KEY_Escape)
		state_escape(s.st, acts);
	else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter)
		state_enter(s.st, acts);
	else if (sym == XKB_KEY_Tab)
		state_tab(s.st, acts);
	else if (sym == XKB_KEY_BackSpace)
		state_erase(s.st, acts);
	else if (moves(sym))
		state_move(s.st, moves(sym));
	else {
		int n = xkb_state_key_get_utf8(s.xs, code, text, sizeof(text));
		if (n > 0 && (size_t)n < sizeof(text))
			state_type(s.st, text, (size_t)n, acts);
		explicit_bzero(text, sizeof(text));
	}
}

static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial,
                   uint32_t time, uint32_t key, uint32_t state) {
	(void)d, (void)k, (void)serial, (void)time;
	if (state != WL_KEYBOARD_KEY_STATE_PRESSED) {
		if (s.held && s.held == key + 8)
			hide();
		return;
	}
	if (!s.xs)
		return;
	xkb_keysym_t sym = xkb_state_key_get_one_sym(s.xs, key + 8);
	struct acts acts = {.n = 0};
	if (state_typing(s.st)) {
		if (reveals(sym)) {
			s.held = key + 8;
			if (state_reveal(s.st, 1))
				screen_update();
			return;
		}
		typed(sym, key + 8, &acts);
		s.apply(&acts);
		screen_update();
		return;
	}
	if (sym == XKB_KEY_Escape)
		state_escape(s.st, &acts);
	else if (sym >= XKB_KEY_1 && sym <= XKB_KEY_9)
		state_answer(s.st, (int)(sym - XKB_KEY_0), &acts);
	else if (sym >= XKB_KEY_KP_1 && sym <= XKB_KEY_KP_9)
		state_answer(s.st, (int)(sym - XKB_KEY_KP_0), &acts);
	s.apply(&acts);
}

static void kb_mods(void *d, struct wl_keyboard *k, uint32_t serial,
                    uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) {
	(void)d, (void)k, (void)serial;
	if (!s.xs)
		return;
	xkb_state_update_mask(s.xs, dep, lat, lock, 0, 0, group);
	if (s.held && xkb_state_mod_name_is_active(s.xs, XKB_MOD_NAME_CTRL,
	                                           XKB_STATE_MODS_EFFECTIVE) <= 0)
		hide();
}

static void kb_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t de) {
	(void)d, (void)k, (void)r, (void)de;
}

static const struct wl_keyboard_listener kb_listener = {
    kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, kb_repeat};

static void shape(void) {
	int over = 0;
	for (int i = 0; i < s.nhits && !over; i++) {
		const struct hit *h = &s.hits[i];
		over = s.px >= h->x && s.px < h->x + h->w && s.py >= h->y &&
		       s.py < h->y + h->h;
	}
	if (s.shape_mgr && !s.shape_dev && s.ptr)
		s.shape_dev =
		    wp_cursor_shape_manager_v1_get_pointer(s.shape_mgr, s.ptr);
	if (!s.shape_dev || !s.ptr_serial || over + 1 == s.over)
		return;
	s.over = over + 1;
	wp_cursor_shape_device_v1_set_shape(
	    s.shape_dev, s.ptr_serial,
	    over ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER
	         : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
}

static void pt_enter(void *d, struct wl_pointer *p, uint32_t serial,
                     struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
	(void)d, (void)p, (void)sf;
	s.px = wl_fixed_to_double(x);
	s.py = wl_fixed_to_double(y);
	s.ptr_serial = serial;
	s.over = 0;
	shape();
}

static void pt_leave(void *d, struct wl_pointer *p, uint32_t serial,
                     struct wl_surface *sf) {
	(void)d, (void)p, (void)serial, (void)sf;
	s.ptr_serial = 0;
}

static void pt_motion(void *d, struct wl_pointer *p, uint32_t time,
                      wl_fixed_t x, wl_fixed_t y) {
	(void)d, (void)p, (void)time;
	s.px = wl_fixed_to_double(x);
	s.py = wl_fixed_to_double(y);
	shape();
}

static void pt_button(void *d, struct wl_pointer *p, uint32_t serial,
                      uint32_t time, uint32_t button, uint32_t state) {
	(void)d, (void)p, (void)serial, (void)time;
	if (button != BTN_LEFT || state != WL_POINTER_BUTTON_STATE_PRESSED)
		return;
	for (int i = 0; i < s.nhits; i++) {
		const struct hit *h = &s.hits[i];
		if (s.px >= h->x && s.px < h->x + h->w && s.py >= h->y &&
		    s.py < h->y + h->h) {
			struct acts acts = {.n = 0};
			state_click(s.st, h->id, h->option, &acts);
			s.apply(&acts);
			return;
		}
	}
}

static void pt_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis,
                    wl_fixed_t v) {
	(void)d, (void)p, (void)time, (void)axis, (void)v;
}

static void pt_frame(void *d, struct wl_pointer *p) { (void)d, (void)p; }

static void pt_source(void *d, struct wl_pointer *p, uint32_t source) {
	(void)d, (void)p, (void)source;
}

static void pt_stop(void *d, struct wl_pointer *p, uint32_t time,
                    uint32_t axis) {
	(void)d, (void)p, (void)time, (void)axis;
}

static void pt_discrete(void *d, struct wl_pointer *p, uint32_t axis,
                        int32_t discrete) {
	(void)d, (void)p, (void)axis, (void)discrete;
}

static const struct wl_pointer_listener pt_listener = {.enter = pt_enter,
                                                       .leave = pt_leave,
                                                       .motion = pt_motion,
                                                       .button = pt_button,
                                                       .axis = pt_axis,
                                                       .frame = pt_frame,
                                                       .axis_source = pt_source,
                                                       .axis_stop = pt_stop,
                                                       .axis_discrete =
                                                           pt_discrete};

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
	(void)d;
	if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !s.kbd) {
		s.kbd = wl_seat_get_keyboard(seat);
		wl_keyboard_add_listener(s.kbd, &kb_listener, NULL);
	}
	if ((caps & WL_SEAT_CAPABILITY_POINTER) && !s.ptr) {
		s.ptr = wl_seat_get_pointer(seat);
		wl_pointer_add_listener(s.ptr, &pt_listener, NULL);
	}
}

static void seat_name(void *d, struct wl_seat *seat, const char *name) {
	(void)d, (void)seat, (void)name;
}

static const struct wl_seat_listener seat_listener = {seat_caps, seat_name};

static void global(void *d, struct wl_registry *r, uint32_t name,
                   const char *iface, uint32_t version) {
	(void)d;
	if (!strcmp(iface, wl_compositor_interface.name))
		s.comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
	else if (!strcmp(iface, wl_shm_interface.name))
		s.shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(iface, wl_seat_interface.name) && !s.seat) {
		s.seat = wl_registry_bind(r, name, &wl_seat_interface, 5);
		wl_seat_add_listener(s.seat, &seat_listener, NULL);
	} else if (!strcmp(iface, wp_cursor_shape_manager_v1_interface.name))
		s.shape_mgr =
		    wl_registry_bind(r, name, &wp_cursor_shape_manager_v1_interface, 1);
	else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
		s.shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 4);
	else if (!strcmp(iface, tundra_flare_v1_interface.name)) {
		s.flare = wl_registry_bind(r, name, &tundra_flare_v1_interface,
		                           version < 3 ? version : 3);
		tundra_flare_v1_add_listener(s.flare, &flare_listener, NULL);
	}
}

static void global_remove(void *d, struct wl_registry *r, uint32_t name) {
	(void)d, (void)r, (void)name;
}

static const struct wl_registry_listener registry_listener = {global,
                                                              global_remove};

int screen_open(struct state *st, void (*apply)(const struct acts *), int fd) {
	s.st = st;
	s.apply = apply;
	if (look_load(&s.look, PAINT_LINE) < 0)
		return -1;
	state_textless(st, !s.look.title, NULL);
	flow_init(&s.flow, FLOW_MS);
	s.xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	s.dpy = wl_display_connect_to_fd(fd);
	if (!s.dpy || !s.xkb) {
		fprintf(stderr,
		        "tundra-flare: cannot connect to the Wayland display\n");
		return -1;
	}
	struct wl_registry *reg = wl_display_get_registry(s.dpy);
	wl_registry_add_listener(reg, &registry_listener, NULL);
	wl_display_roundtrip(s.dpy);
	if (!s.comp || !s.shm || !s.shell || !s.flare) {
		fprintf(stderr, "tundra-flare: borealis does not let it draw above\n");
		return -1;
	}
	return 0;
}

int screen_fd(void) { return wl_display_get_fd(s.dpy); }

int screen_prepare(void) {
	while (wl_display_prepare_read(s.dpy) != 0)
		if (wl_display_dispatch_pending(s.dpy) < 0)
			return -1;
	return wl_display_flush(s.dpy) < 0 ? -1 : 0;
}

int screen_dispatch(int readable) {
	if (readable) {
		if (wl_display_read_events(s.dpy) < 0)
			return -1;
	} else {
		wl_display_cancel_read(s.dpy);
	}
	return wl_display_dispatch_pending(s.dpy) < 0 ? -1 : 0;
}

void screen_close(void) {
	if (s.frame)
		wl_callback_destroy(s.frame);
	if (s.shape_dev)
		wp_cursor_shape_device_v1_destroy(s.shape_dev);
	drop_surface();
	if (s.dpy)
		wl_display_disconnect(s.dpy);
	look_free(&s.look);
}
