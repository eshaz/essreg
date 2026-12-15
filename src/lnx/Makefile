# Builds ess3d for Linux: the 3-D effect's panel in an X11 window or on the
# console's framebuffer, and ess3d's commands, on the snd-es1869 driver.
#
# Usage:
#   `make -C src/lnx [BUILD=DIR] [NO_X11=1]`
#   `make -C src/lnx install [PREFIX=/usr/local] [DESTDIR=DIR]`
#   `make -C src/lnx uninstall [PREFIX=/usr/local] [DESTDIR=DIR]`
#   `make -C src/lnx dist [VERSION=YYYYMMDD]`
#
# Notes:
#
# The objects and ess3d go in BUILD, out/lnx by default (out/lnx-fb with
# NO_X11=1), which git ignores. NO_X11=1 leaves X11 out, for the
# framebuffer alone. The core is built as for the host tests (-DESS_HOST):
# no port I/O of its own, the chip only through the driver. install puts
# ess3d in PREFIX/bin, its man page, ess3d.1, which tools/ess3dman.py
# makes from docs/ESS3D.md, in PREFIX/share/man/man1, and its entry in the
# desktop's menu: ess3d.desktop in PREFIX/share/applications, with the
# icon of tools/ess3dico.py at 16, 32 and 48 pixels in the hicolor theme
# and at 48 in PREFIX/share/pixmaps, for menus that look only there. Then
# it refreshes the desktop's and the icons' caches where their tools are,
# unless DESTDIR says a package is being made.
#
# dist makes $(BUILD)/ess3d-VERSION.tar.gz, the sources that build and
# install the panel, laid out as in essreg, for a package: unpacked, `make
# -C src/lnx` and `make -C src/lnx install` work in it. VERSION is the
# date of the last commit.
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0

ROOT := ../..
PREFIX ?= /usr/local
CC ?= gcc
CFLAGS ?= -O2
# the panel's own flags, kept apart from CFLAGS, which a package's build may
# give on the command line
ESS_FLAGS := -std=gnu99 -Wall -Wextra -DESS_HOST -MMD -MP \
	-I. -I$(ROOT)/src -I$(ROOT)/src/ui
LIBS := -lasound -lm

LNX := ess3dl.c lnxchip.c lnxpix.c fbdev.c
UI := gfx.c font.c fontdat.c artdat.c theme.c widget.c graph.c layout.c \
	panel.c
CORE := s3dmodel.c s3dsim.c s3dstrm.c s3dauto.c esscat.c essio.c esshw.c simhw.c \
	ess3d.c

ifeq ($(NO_X11),)
BUILD ?= $(ROOT)/out/lnx
LNX += xwin.c
LIBS += -lX11 -lXext
else
BUILD ?= $(ROOT)/out/lnx-fb
ESS_FLAGS += -DNO_X11
endif

vpath %.c . $(ROOT)/src/ui $(ROOT)/src

OBJS := $(addprefix $(BUILD)/,$(LNX:.c=.o) $(UI:.c=.o) $(CORE:.c=.o))

$(BUILD)/ess3d: $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) $(ESS_FLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $@

SHARE := $(DESTDIR)$(PREFIX)/share
ICONS := $(SHARE)/icons/hicolor

install: $(BUILD)/ess3d
	install -D -m 755 $(BUILD)/ess3d $(DESTDIR)$(PREFIX)/bin/ess3d
	install -D -m 644 ess3d.1 $(SHARE)/man/man1/ess3d.1
	install -D -m 644 ess3d.desktop $(SHARE)/applications/ess3d.desktop
	for s in 16 32 48; do \
		install -D -m 644 icons/ess3d-$$s.png \
			$(ICONS)/$${s}x$${s}/apps/ess3d.png || exit 1; \
	done
	install -D -m 644 icons/ess3d-48.png $(SHARE)/pixmaps/ess3d.png
	if [ -z "$(DESTDIR)" ]; then \
		command -v update-desktop-database >/dev/null && \
			update-desktop-database -q $(SHARE)/applications; \
		command -v gtk-update-icon-cache >/dev/null && \
			gtk-update-icon-cache -q -t $(ICONS); \
	fi; true

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/ess3d $(SHARE)/man/man1/ess3d.1 \
		$(SHARE)/applications/ess3d.desktop $(SHARE)/pixmaps/ess3d.png \
		$(ICONS)/16x16/apps/ess3d.png $(ICONS)/32x32/apps/ess3d.png \
		$(ICONS)/48x48/apps/ess3d.png

clean:
	rm -rf $(BUILD)

VERSION ?= $(shell git log -1 --format=%cd --date=format:%Y%m%d 2>/dev/null)
DIST := ess3d-$(or $(VERSION),0)
DIST_FILES := LICENSE docs/ESS3D.md \
	$(addprefix src/lnx/,Makefile ess3d.1 ess3d.desktop \
		icons/ess3d-16.png icons/ess3d-32.png icons/ess3d-48.png \
		ess3dl.c fbdev.c fbdev.h lnxchip.c lnxchip.h lnxpanel.h \
		lnxpix.c lnxpix.h xwin.c xwin.h) \
	$(addprefix src/ui/,$(UI) $(UI:.c=.h) uievt.h) \
	$(addprefix src/,$(CORE) $(CORE:.c=.h) esscat.tbl esstypes.h \
		s3dmeas.h)

dist: | $(BUILD)
	tar -C $(ROOT) --transform 's,^,$(DIST)/,' -czf $(BUILD)/$(DIST).tar.gz \
		$(filter-out src/ui/fontdat.h,$(DIST_FILES))

.PHONY: install uninstall dist clean

-include $(OBJS:.o=.d)
