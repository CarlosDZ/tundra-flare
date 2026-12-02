#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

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
} s;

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

static void draw(void) {
	if (!s.ready || s.w <= 0 || s.h <= 0)
		return;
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
	if (c)
		s.nhits = paint(c, s.w, s.h, &s.look, s.st, s.hits);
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
	wl_surface_commit(s.surface);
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
	int m = s.look.line;
	s.surface = wl_compositor_create_surface(s.comp);
	s.layer = zwlr_layer_shell_v1_get_layer_surface(
	    s.shell, s.surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "flare");
	zwlr_layer_surface_v1_add_listener(s.layer, &layer_listener, NULL);
	zwlr_layer_surface_v1_set_anchor(s.layer,
	                                 ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
	                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
	zwlr_layer_surface_v1_set_margin(s.layer, 2 * m, m, 0, 0);
	s.exclusive = -1;
}

void screen_update(void) {
	unsigned ids[QUEUE_MAX];
	int n = state_visible(s.st, ids), w, h;
	if (!s.shell)
		return;
	if (!n) {
		drop_surface();
		wl_display_flush(s.dpy);
		return;
	}
	paint_size(&s.look, s.st, &w, &h);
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

static void on_attend(void *d, struct tundra_flare_v1 *f) {
	(void)d, (void)f;
	act(state_attend);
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

static const struct tundra_flare_v1_listener flare_listener = {on_attend,
                                                               on_locked};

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

static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial,
                     struct wl_surface *sf) {
	(void)d, (void)k, (void)serial, (void)sf;
}

static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial,
                   uint32_t time, uint32_t key, uint32_t state) {
	(void)d, (void)k, (void)serial, (void)time;
	if (state != WL_KEYBOARD_KEY_STATE_PRESSED || !s.xs)
		return;
	xkb_keysym_t sym = xkb_state_key_get_one_sym(s.xs, key + 8);
	struct acts acts = {.n = 0};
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
	if (s.xs)
		xkb_state_update_mask(s.xs, dep, lat, lock, 0, 0, group);
}

static void kb_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t de) {
	(void)d, (void)k, (void)r, (void)de;
}

static const struct wl_keyboard_listener kb_listener = {
    kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, kb_repeat};

static void pt_enter(void *d, struct wl_pointer *p, uint32_t serial,
                     struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
	(void)d, (void)p, (void)serial, (void)sf;
	s.px = wl_fixed_to_double(x);
	s.py = wl_fixed_to_double(y);
}

static void pt_leave(void *d, struct wl_pointer *p, uint32_t serial,
                     struct wl_surface *sf) {
	(void)d, (void)p, (void)serial, (void)sf;
}

static void pt_motion(void *d, struct wl_pointer *p, uint32_t time,
                      wl_fixed_t x, wl_fixed_t y) {
	(void)d, (void)p, (void)time;
	s.px = wl_fixed_to_double(x);
	s.py = wl_fixed_to_double(y);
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
	(void)d, (void)version;
	if (!strcmp(iface, wl_compositor_interface.name))
		s.comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
	else if (!strcmp(iface, wl_shm_interface.name))
		s.shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(iface, wl_seat_interface.name) && !s.seat) {
		s.seat = wl_registry_bind(r, name, &wl_seat_interface, 5);
		wl_seat_add_listener(s.seat, &seat_listener, NULL);
	} else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
		s.shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 4);
	else if (!strcmp(iface, tundra_flare_v1_interface.name)) {
		s.flare = wl_registry_bind(r, name, &tundra_flare_v1_interface, 1);
		tundra_flare_v1_add_listener(s.flare, &flare_listener, NULL);
	}
}

static void global_remove(void *d, struct wl_registry *r, uint32_t name) {
	(void)d, (void)r, (void)name;
}

static const struct wl_registry_listener registry_listener = {global,
                                                              global_remove};

int screen_open(struct state *st, void (*apply)(const struct acts *)) {
	s.st = st;
	s.apply = apply;
	if (look_load(&s.look, PAINT_SIZE) < 0)
		return -1;
	s.xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	s.dpy = wl_display_connect(NULL);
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
	drop_surface();
	if (s.dpy)
		wl_display_disconnect(s.dpy);
	look_free(&s.look);
}
