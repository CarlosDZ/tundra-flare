CC = gcc
VERSION = $(shell grep '^version=' metapkg | cut -d= -f2)

TUNDRA_STD  = -std=c11
TUNDRA_DEFS = -D_GNU_SOURCE -DTUNDRA_FLARE_VERSION=\"$(VERSION)\"
TUNDRA_INC  = -Isrc

PKG_CONFIG ?= pkg-config
WAYLAND_SCANNER ?= wayland-scanner
TUNDRA_WL_PKGS = wayland-client xkbcommon libsystemd libseccomp

CONF_DEV ?= $(wildcard ../tundra-libconf)
BLUEICE_DEV ?= $(wildcard ../tundra-libblueice)
DRAW_DEV ?= $(wildcard ../tundra-libdraw)
TOA_DEV ?= $(wildcard ../tundra-libtoa)
DEV_BUILDS = $(foreach d,$(CONF_DEV) $(BLUEICE_DEV) $(DRAW_DEV) $(TOA_DEV),$(abspath $(d))/build)
TUNDRA_INC += $(foreach d,$(CONF_DEV) $(BLUEICE_DEV) $(DRAW_DEV),-I$(d)/include)
TUNDRA_INC += -I$(PROTO) $(shell $(PKG_CONFIG) --cflags $(TUNDRA_WL_PKGS))
TUNDRA_LIBS = $(DEV_BUILDS:%=-L%) $(DEV_BUILDS:%=-Wl,-rpath-link,%) \
              -ltundra-draw -ltundra-conf -ltundra-blueice \
              $(shell $(PKG_CONFIG) --libs $(TUNDRA_WL_PKGS))
TEST_RPATH = $(DEV_BUILDS:%=-Wl,-rpath,%)
empty :=
TEST_ENV = $(if $(DEV_BUILDS),LD_LIBRARY_PATH=$(subst $(empty) ,:,$(strip $(DEV_BUILDS))))

CFLAGS ?= -Wall -Wextra -O2

TARGET = tundra-flare

BUILD = build
PROTO = $(BUILD)/protocols
XDG_SHELL_XML = $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols)/stable/xdg-shell/xdg-shell.xml
PROTO_NAMES = tundra-flare-v1 wlr-layer-shell-unstable-v1
PROTO_HDRS = $(PROTO_NAMES:%=$(PROTO)/%-client-protocol.h)
PROTO_SRCS = $(PROTO_NAMES:%=$(PROTO)/%-protocol.c) $(PROTO)/xdg-shell-protocol.c
PROTO_OBJS = $(PROTO_SRCS:.c=.o)
SRCS = $(wildcard src/*.c)
HDRS = $(wildcard src/*.h)
OBJS = $(SRCS:src/%.c=$(BUILD)/%.o)
DEPS = $(OBJS:.o=.d)

all: $(TARGET)

$(TARGET): $(OBJS) $(PROTO_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(TUNDRA_LIBS)

$(PROTO)/%-client-protocol.h: protocols/%.xml
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(PROTO)/%-protocol.c: protocols/%.xml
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

-include $(DEPS)

$(OBJS): Makefile metapkg | $(PROTO_HDRS)

clean:
	rm -rf $(BUILD) $(TARGET)

TEST_BUILD = $(BUILD)/test
UNIT_FLAGS = -g -fsanitize=address,undefined -fno-omit-frame-pointer
UNIT_TESTS = $(patsubst tests/unit/%.c,$(TEST_BUILD)/unit/%,$(wildcard tests/unit/*.c))

$(TEST_BUILD)/unit/%: tests/unit/%.c $(wildcard tests/unit/*.h) $(SRCS) $(HDRS) \
		$(PROTO_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CFLAGS) $(UNIT_FLAGS) $(TUNDRA_INC) -Itests/unit \
		$(TUNDRA_DEFS) -o $@ $< $(TUNDRA_LIBS) $(TEST_RPATH)

check-unit: $(UNIT_TESTS)
	@rc=0; for t in $(UNIT_TESTS); do echo "# $$t"; $(TEST_ENV) $$t || rc=1; done; \
		exit $$rc

BOREALIS_DEV ?= $(wildcard ../tundra-borealis)
TEST_FLARE = $(TEST_BUILD)/tundra-flare

$(TEST_FLARE): $(SRCS) $(HDRS) $(PROTO_HDRS) $(PROTO_SRCS)
	@mkdir -p $(dir $@)
	$(CC) $(TUNDRA_STD) $(CFLAGS) $(UNIT_FLAGS) $(TUNDRA_INC) $(TUNDRA_DEFS) \
		-DFLARE_TEST -o $@ $(SRCS) $(PROTO_SRCS) $(TUNDRA_LIBS) $(TEST_RPATH)

check: check-unit all $(TEST_FLARE)
	@$(TEST_ENV) ./$(TARGET) --version | grep -qx "tundra-flare $(VERSION)" && \
		echo "ok - tundra-flare --version" || \
		{ echo "not ok - tundra-flare --version"; exit 1; }
	@$(TEST_ENV) BOREALIS_DEV=$(abspath $(BOREALIS_DEV)) sh tests/sys/run.sh

.PHONY: all install uninstall clean check check-unit

PREFIX ?= /usr
DESTDIR ?=

SYSCONFDIR ?= /etc

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	[ -e $(DESTDIR)$(SYSCONFDIR)/tundra/flare ] || \
		install -Dm644 data/flare $(DESTDIR)$(SYSCONFDIR)/tundra/flare
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/$(TARGET)/LICENSE

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	rm -f $(DESTDIR)$(PREFIX)/share/licenses/$(TARGET)/LICENSE

