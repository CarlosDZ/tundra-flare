CC = gcc
VERSION = $(shell grep '^version=' metapkg | cut -d= -f2)

TUNDRA_STD  = -std=c11
TUNDRA_DEFS = -D_GNU_SOURCE -DTUNDRA_FLARE_VERSION=\"$(VERSION)\" \
              -DTUNDRA_FLARE_ART=\"$(PREFIX)/share/tundra/flare/art\" \
              -DTUNDRA_BOREALIS_ART=\"$(PREFIX)/share/tundra/borealis/art\"
TUNDRA_INC  = -Isrc

PKG_CONFIG ?= pkg-config
WAYLAND_SCANNER ?= wayland-scanner
TUNDRA_WL_PKGS = wayland-client xkbcommon libsystemd libseccomp

CONF_DEV ?= $(wildcard ../tundra-libconf)
BLUEICE_DEV ?= $(wildcard ../tundra-libblueice)
DRAW_DEV ?= $(wildcard ../tundra-libdraw)
TOA_DEV ?= $(wildcard ../tundra-libtoa)
SAFETEXT_DEV ?= $(wildcard ../tundra-libsafetext)
DEV_BUILDS = $(foreach d,$(CONF_DEV) $(BLUEICE_DEV) $(DRAW_DEV) $(TOA_DEV) $(SAFETEXT_DEV),$(abspath $(d))/build)
TUNDRA_INC += $(foreach d,$(CONF_DEV) $(BLUEICE_DEV) $(DRAW_DEV) $(SAFETEXT_DEV),-I$(d)/include)
TUNDRA_INC += -I$(PROTO) $(shell $(PKG_CONFIG) --cflags $(TUNDRA_WL_PKGS))
TUNDRA_LIBS = $(DEV_BUILDS:%=-L%) $(DEV_BUILDS:%=-Wl,-rpath-link,%) \
              -ltundra-draw -ltundra-conf -ltundra-blueice -ltundra-safetext \
              $(shell $(PKG_CONFIG) --libs $(TUNDRA_WL_PKGS)) -lm
TEST_RPATH = $(DEV_BUILDS:%=-Wl,-rpath,%)
empty :=
TEST_ENV = $(if $(DEV_BUILDS),LD_LIBRARY_PATH=$(subst $(empty) ,:,$(strip $(DEV_BUILDS))))

CFLAGS ?= -Wall -Wextra -O2

TOA ?= toa
ifneq ($(TOA_DEV),)
TOA = $(TEST_ENV) $(abspath $(TOA_DEV))/build/toa
endif

TARGET = tundra-flare
ASKPASS = tundra-askpass

BUILD = build
PROTO = $(BUILD)/protocols
XDG_SHELL_XML = $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols)/stable/xdg-shell/xdg-shell.xml
WL_PROTOCOLS = $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols)
SHAPE_XML = $(WL_PROTOCOLS)/staging/cursor-shape/cursor-shape-v1.xml
TABLET_XML = $(WL_PROTOCOLS)/stable/tablet/tablet-v2.xml
PROTO_NAMES = tundra-flare-v1 wlr-layer-shell-unstable-v1
PROTO_HDRS = $(PROTO_NAMES:%=$(PROTO)/%-client-protocol.h) \
             $(PROTO)/cursor-shape-v1-client-protocol.h
PROTO_SRCS = $(PROTO_NAMES:%=$(PROTO)/%-protocol.c) $(PROTO)/xdg-shell-protocol.c \
             $(PROTO)/cursor-shape-v1-protocol.c $(PROTO)/tablet-v2-protocol.c
PROTO_OBJS = $(PROTO_SRCS:.c=.o)
SRCS = $(wildcard src/*.c)
HDRS = $(wildcard src/*.h)
OBJS = $(SRCS:src/%.c=$(BUILD)/%.o)
ASKPASS_SRCS = $(wildcard askpass/*.c)
ASKPASS_OBJS = $(ASKPASS_SRCS:askpass/%.c=$(BUILD)/askpass/%.o) \
               $(BUILD)/cli.o $(BUILD)/wire.o
DEPS = $(OBJS:.o=.d) $(ASKPASS_SRCS:askpass/%.c=$(BUILD)/askpass/%.d)

ART = $(patsubst data/art/%.toas,$(BUILD)/art/%.toa,$(wildcard data/art/*.toas))

all: $(TARGET) $(ASKPASS) $(ART)

$(BUILD)/art/%.toa: data/art/%.toas
	@mkdir -p $(dir $@)
	$(TOA) build $< -o $@

$(TARGET): $(OBJS) $(PROTO_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(TUNDRA_LIBS)

$(ASKPASS): $(ASKPASS_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

$(PROTO)/%-client-protocol.h: protocols/%.xml
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(PROTO)/%-protocol.c: protocols/%.xml
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(PROTO)/cursor-shape-v1-client-protocol.h: $(SHAPE_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(PROTO)/cursor-shape-v1-protocol.c: $(SHAPE_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(PROTO)/tablet-v2-protocol.c: $(TABLET_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(PROTO)/xdg-shell-protocol.c:
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $(XDG_SHELL_XML) $@

$(PROTO)/%-protocol.o: $(PROTO)/%-protocol.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(shell $(PKG_CONFIG) --cflags wayland-client) -c $< -o $@

$(BUILD)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CPPFLAGS) $(CFLAGS) $(TUNDRA_INC) $(TUNDRA_DEFS) \
		-MMD -MP -c $< -o $@

$(BUILD)/askpass/%.o: askpass/%.c
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CPPFLAGS) $(CFLAGS) -Isrc $(TUNDRA_DEFS) \
		-MMD -MP -c $< -o $@

-include $(DEPS)

$(OBJS) $(ASKPASS_OBJS): Makefile metapkg | $(PROTO_HDRS)

clean:
	rm -rf $(BUILD) $(TARGET) $(ASKPASS)

TEST_BUILD = $(BUILD)/test
UNIT_FLAGS = -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
             -fno-omit-frame-pointer
UNIT_TESTS = $(patsubst tests/unit/%.c,$(TEST_BUILD)/unit/%,$(wildcard tests/unit/*.c))

TEST_ART = $(TEST_BUILD)/art/font.toa

$(TEST_ART): tests/data/font.toas
	@mkdir -p $(dir $@)
	$(TOA) build $< -o $@

$(TEST_BUILD)/unit/%: tests/unit/%.c $(wildcard tests/unit/*.h) $(SRCS) $(HDRS) \
		$(PROTO_HDRS) $(ART) $(TEST_ART)
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CFLAGS) $(UNIT_FLAGS) $(TUNDRA_INC) -Itests/unit \
		$(TUNDRA_DEFS) -DFLARE_TEST -o $@ $< $(TUNDRA_LIBS) $(TEST_RPATH)

check-unit: $(UNIT_TESTS)
	@rc=0; for t in $(UNIT_TESTS); do echo "# $$t"; $(TEST_ENV) \
		TUNDRA_FLARE_ART=$(BUILD)/art TUNDRA_BOREALIS_ART=$(TEST_BUILD)/art \
		$$t || rc=1; done; \
		exit $$rc

BOREALIS_DEV ?= $(wildcard ../tundra-borealis)
TEST_FLARE = $(TEST_BUILD)/tundra-flare
TEST_ASKPASS = $(TEST_BUILD)/tundra-askpass
SUDO_DEV ?= $(wildcard ../tundra-sudo)

$(TEST_FLARE): $(SRCS) $(HDRS) $(PROTO_HDRS) $(PROTO_SRCS)
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CFLAGS) $(UNIT_FLAGS) $(TUNDRA_INC) $(TUNDRA_DEFS) \
		-DFLARE_TEST -o $@ $(SRCS) $(PROTO_SRCS) $(TUNDRA_LIBS) $(TEST_RPATH)

$(TEST_ASKPASS): $(ASKPASS_SRCS) src/cli.c src/wire.c $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CFLAGS) $(UNIT_FLAGS) -Isrc $(TUNDRA_DEFS) \
		-DFLARE_TEST -o $@ $(ASKPASS_SRCS) src/cli.c src/wire.c

check: check-unit all $(TEST_FLARE) $(TEST_ASKPASS)
	@$(TEST_ENV) ./$(TARGET) --version | grep -qx "tundra-flare $(VERSION)" && \
		echo "ok - tundra-flare --version" || \
		{ echo "not ok - tundra-flare --version"; exit 1; }
	@./$(ASKPASS) --version | grep -qx "tundra-askpass $(VERSION)" && \
		echo "ok - tundra-askpass --version" || \
		{ echo "not ok - tundra-askpass --version"; exit 1; }
	@$(TEST_ENV) BOREALIS_DEV=$(abspath $(BOREALIS_DEV)) \
		SUDO_DEV=$(abspath $(SUDO_DEV)) sh tests/sys/run.sh

.PHONY: all install uninstall clean check check-unit

PREFIX ?= /usr
DESTDIR ?=

SYSCONFDIR ?= /etc

install: $(TARGET) $(ASKPASS) $(ART)
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	install -Dm755 $(ASKPASS) $(DESTDIR)$(PREFIX)/bin/$(ASKPASS)
	for f in $(ART); do \
		install -Dm644 $$f $(DESTDIR)$(PREFIX)/share/tundra/flare/art/$${f#$(BUILD)/art/} || exit 1; \
	done
	[ -e $(DESTDIR)$(SYSCONFDIR)/tundra/flare ] || \
		install -Dm644 data/flare $(DESTDIR)$(SYSCONFDIR)/tundra/flare
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/$(TARGET)/LICENSE

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	rm -f $(DESTDIR)$(PREFIX)/bin/$(ASKPASS)
	rm -f $(DESTDIR)$(PREFIX)/share/licenses/$(TARGET)/LICENSE
	rm -f $(DESTDIR)$(PREFIX)/share/tundra/flare/art/answers.toa

